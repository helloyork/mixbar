#include "ui/picture.h"

#include <windows.h>

#include <list>
#include <map>
#include <mutex>

#include "core/ui_thread.h"
#include "ui/canvas.h"

namespace mixbar::ui {

namespace program_icons {

namespace {

constexpr size_t kMost = 64;  // icons kept: at 48 pixels, half a megabyte

struct Key {
    std::wstring path;  // lower case
    int size;
    bool operator<(const Key& o) const { return size != o.size ? size < o.size : path < o.path; }
    bool operator==(const Key&) const = default;
};

// The sizes of the first icon in an executable, which is the one Windows shows for it.
std::vector<int> IconSizes(const std::wstring& path) {
    std::vector<int> sizes;
    const HMODULE file = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!file) return sizes;
    EnumResourceNamesW(
        file, RT_GROUP_ICON,
        [](HMODULE m, LPCWSTR, LPWSTR name, LONG_PTR out) -> BOOL {
            const HRSRC res = FindResourceW(m, name, RT_GROUP_ICON);
            const HGLOBAL data = res ? LoadResource(m, res) : nullptr;
            const auto* p = static_cast<const BYTE*>(data ? LockResource(data) : nullptr);
            const DWORD size = res ? SizeofResource(m, res) : 0;
            // GRPICONDIR: three words, the last the count, then 14 bytes for each, the width first (0 is 256).
            if (!p || size < 6) return FALSE;
            const int count = p[4] | p[5] << 8;
            for (int i = 0; i < count && 6 + (i + 1) * 14u <= size; ++i)
                reinterpret_cast<std::vector<int>*>(out)->push_back(p[6 + i * 14] ? p[6 + i * 14] : 256);
            return FALSE;  // the first is enough
        },
        reinterpret_cast<LONG_PTR>(&sizes));
    FreeLibrary(file);
    return sizes;
}

std::shared_ptr<const Pixels> FromIcon(HICON icon) {
    ICONINFO info{};
    if (!GetIconInfo(icon, &info)) return nullptr;
    std::shared_ptr<Pixels> out;
    BITMAP bm{};
    if (info.hbmColor && GetObjectW(info.hbmColor, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight > 0) {
        out = std::make_shared<Pixels>();
        out->width = bm.bmWidth;
        out->height = bm.bmHeight;
        out->data.resize(static_cast<size_t>(bm.bmWidth) * bm.bmHeight);
        std::vector<uint32_t> mask(out->data.size());
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), bm.bmWidth, -bm.bmHeight, 1, 32, BI_RGB};
        const HDC dc = GetDC(nullptr);
        GetDIBits(dc, info.hbmColor, 0, bm.bmHeight, out->data.data(), &bi, DIB_RGB_COLORS);
        GetDIBits(dc, info.hbmMask, 0, bm.bmHeight, mask.data(), &bi, DIB_RGB_COLORS);
        ReleaseDC(nullptr, dc);
        // Icons from before Windows XP have no alpha channel: there the mask says what is transparent.
        bool alpha = false;
        for (uint32_t p : out->data) alpha = alpha || (p >> 24);
        for (size_t i = 0; i < out->data.size(); ++i) {
            const uint32_t p = out->data[i], a = alpha ? p >> 24 : (mask[i] & 0xFFFFFF) ? 0 : 255;
            uint32_t q = a << 24;
            for (int c = 0; c < 24; c += 8) q |= (((p >> c) & 255) * a + 127) / 255 << c;
            out->data[i] = q;
        }
    }
    if (info.hbmColor) DeleteObject(info.hbmColor);
    if (info.hbmMask) DeleteObject(info.hbmMask);
    return out;
}

std::shared_ptr<const Pixels> Read(const std::wstring& path, int size) {
    // Ask for a size the program has, so that Windows hands it over as it is, and make it smaller here:
    // left to Windows, a 256-pixel icon at 36 comes out jagged.
    const int best = BestIconSize(IconSizes(path), size);
    HICON icon = nullptr;
    UINT id = 0;
    const int take = best ? best : size;
    const UINT n = PrivateExtractIconsW(path.c_str(), 0, take, take, &icon, &id, 1, LR_DEFAULTCOLOR);
    if (n == 0 || n == 0xFFFFFFFF || !icon) return nullptr;
    std::shared_ptr<const Pixels> pixels = FromIcon(icon);
    DestroyIcon(icon);
    if (!pixels || (pixels->width <= size && pixels->height <= size)) return pixels;
    return std::make_shared<Pixels>(Shrink(*pixels, size, size));
}

// Touched on the UI thread only, and never destroyed: an icon may still be on its way at exit.
struct Cache {
    std::list<std::pair<Key, std::shared_ptr<const Pixels>>> icons;  // the last used first
    std::map<Key, std::vector<Ready>> waiting;
};

Cache& GetCache() {
    static Cache* cache = new Cache;
    return *cache;
}

Key MakeKey(const std::wstring& path, int size) {
    Key key{path, size};
    if (!key.path.empty()) CharLowerBuffW(key.path.data(), static_cast<DWORD>(key.path.size()));
    return key;
}

bool Find(const Key& key, std::shared_ptr<const Pixels>* icon) {
    auto& icons = GetCache().icons;
    for (auto it = icons.begin(); it != icons.end(); ++it) {
        if (!(it->first == key)) continue;
        icons.splice(icons.begin(), icons, it);
        *icon = icons.front().second;
        return true;
    }
    return false;
}

void Keep(const Key& key, std::shared_ptr<const Pixels> icon) {
    auto& icons = GetCache().icons;
    icons.emplace_front(key, std::move(icon));
    if (icons.size() > kMost) icons.pop_back();
}

}  // namespace

bool Get(const std::wstring& path, int size, std::shared_ptr<const Pixels>* icon, Ready ready) {
    const Key key = MakeKey(path, size);
    if (path.empty() || size <= 0) {
        *icon = nullptr;
        return true;
    }
    if (Find(key, icon)) return true;
    std::vector<Ready>& waiting = GetCache().waiting[key];
    waiting.push_back(std::move(ready));
    if (waiting.size() > 1) return false;
    struct Job {
        Key key;
        std::wstring path;
    };
    auto job = std::make_unique<Job>(Job{key, path});
    const auto work = [](PTP_CALLBACK_INSTANCE, void* context) {
        const std::unique_ptr<Job> j(static_cast<Job*>(context));
        std::shared_ptr<const Pixels> read = Read(j->path, j->key.size);
        ui_thread::Post([key = j->key, read = std::move(read)] {
            Keep(key, read);
            std::vector<Ready> waiters;
            waiters.swap(GetCache().waiting[key]);
            GetCache().waiting.erase(key);
            for (const Ready& r : waiters) r(read);
        });
    };
    if (TrySubmitThreadpoolCallback(work, job.get(), nullptr)) {
        job.release();
        return false;
    }
    GetCache().waiting.erase(key);
    *icon = nullptr;
    return true;
}

std::shared_ptr<const Pixels> Load(const std::wstring& path, int size) {
    const Key key = MakeKey(path, size);
    std::shared_ptr<const Pixels> icon;
    if (Find(key, &icon)) return icon;
    icon = Read(path, size);
    Keep(key, icon);
    return icon;
}

}  // namespace program_icons

void Picture::SetProgram(std::wstring path) {
    if (path == program_) return;
    program_ = std::move(path);
    pixels_ = nullptr;
    known_ = false;
    asked_ = 0;
    alive_.reset();
    Invalidate();
    if (Bounds().w > 0) Ask();
}

void Picture::SetImage(std::shared_ptr<const Pixels> pixels) {
    if (program_.empty() && pixels == pixels_) return;
    program_.clear();
    alive_.reset();
    pixels_ = std::move(pixels);
    known_ = pixels_ != nullptr;
    fade_.Set(1);
    Invalidate();
}

void Picture::SetOpacity(float opacity) {
    if (opacity == opacity_) return;
    opacity_ = opacity;
    Invalidate();
}

void Picture::OnLayout() {
    Ask();
}

void Picture::Ask() {
    const int size = static_cast<int>(std::lround(std::min(Bounds().w, Bounds().h) * Scale()));
    if (program_.empty() || size <= 0 || size == asked_) return;
    asked_ = size;
    alive_ = std::make_shared<int>(0);
    const auto show = [this](std::shared_ptr<const Pixels> pixels) {
        pixels_ = std::move(pixels);
        known_ = true;
        Invalidate();
    };
    std::shared_ptr<const Pixels> now;
    const bool first = !known_;
    if (program_icons::Get(program_, size, &now, [this, show, first, alive = std::weak_ptr<int>(alive_)](auto pixels) {
            if (alive.expired()) return;
            show(std::move(pixels));
            if (!first) return;  // the same icon in another size: nothing to notice
            fade_.Set(0);
            Animate(fade_, 1, theme::kFade);
        })) {
        fade_.Set(1);
        show(std::move(now));
    }
}

void Picture::OnFrame(double now) {
    Invalidate();
    if (fade_.Moving(now)) RequestFrame();
}

void Picture::Paint(Canvas& canvas) {
    if (!known_) return;
    const Rect r = LocalBounds();
    const float opacity = opacity_ * fade_.At(Now());
    if (pixels_) {
        canvas.Image(pixels_, r, opacity);
        return;
    }
    canvas.Fill(r, r.w * 0.24f, White(0.10f * opacity));
    canvas.Glyph(0xE7F4, r, std::round(r.w * 0.56f), White(0.7f * opacity));  // TVMonitor: some program
}

}  // namespace mixbar::ui
