#include "ui/picture.h"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <list>
#include <map>
#include <mutex>

#include "core/start.h"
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

// The two halves of an icon; there need not be a mask.
std::shared_ptr<const Pixels> FromBitmaps(HBITMAP color, HBITMAP mask) {
    BITMAP bm{};
    if (!color || !GetObjectW(color, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) return nullptr;
    auto out = std::make_shared<Pixels>();
    out->width = bm.bmWidth;
    out->height = bm.bmHeight;
    out->data.resize(static_cast<size_t>(bm.bmWidth) * bm.bmHeight);
    std::vector<uint32_t> hidden(out->data.size());
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), bm.bmWidth, -bm.bmHeight, 1, 32, BI_RGB};
    const HDC dc = GetDC(nullptr);
    GetDIBits(dc, color, 0, bm.bmHeight, out->data.data(), &bi, DIB_RGB_COLORS);
    if (mask) GetDIBits(dc, mask, 0, bm.bmHeight, hidden.data(), &bi, DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    // Icons from before Windows XP have no alpha channel: there the mask says what is transparent.
    bool alpha = false;
    for (uint32_t p : out->data) alpha = alpha || (p >> 24);
    for (size_t i = 0; i < out->data.size(); ++i) {
        const uint32_t p = out->data[i], a = alpha ? p >> 24 : (hidden[i] & 0xFFFFFF) ? 0 : 255;
        uint32_t q = a << 24;
        for (int c = 0; c < 24; c += 8) q |= (((p >> c) & 255) * a + 127) / 255 << c;
        out->data[i] = q;
    }
    return out;
}

std::shared_ptr<const Pixels> FromIcon(HICON icon) {
    ICONINFO info{};
    if (!GetIconInfo(icon, &info)) return nullptr;
    std::shared_ptr<const Pixels> out = FromBitmaps(info.hbmColor, info.hbmMask);
    if (info.hbmColor) DeleteObject(info.hbmColor);
    if (info.hbmMask) DeleteObject(info.hbmMask);
    return out;
}

// For a program that came as a package and has no icon in its file. Start has these sizes ready to hand.
std::shared_ptr<const Pixels> FromStart(const std::wstring& path, int size) {
    const std::wstring id = start::IdOf(path);
    const HBITMAP bitmap = id.empty() ? nullptr : start::PictureOf(id, BestIconSize({16, 24, 32, 48, 256}, size));
    if (!bitmap) return nullptr;
    std::shared_ptr<const Pixels> out = FromBitmaps(bitmap, nullptr);
    DeleteObject(bitmap);
    return out;
}

std::shared_ptr<const Pixels> FromFile(const std::wstring& path, int size) {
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
    return pixels;
}

std::shared_ptr<const Pixels> Read(const std::wstring& path, int size) {
    std::shared_ptr<const Pixels> pixels = FromFile(path, size);
    if (!pixels) pixels = FromStart(path, size);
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
    glyph_ = 0xE7F4;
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

void Picture::SetGlyph(wchar_t glyph) {
    if (program_.empty() && !pixels_ && known_ && glyph == glyph_) return;
    program_.clear();
    alive_.reset();
    pixels_ = nullptr;
    glyph_ = glyph;
    known_ = true;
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
    canvas.GlyphInTheMiddle(glyph_, r, std::round(r.w * 0.56f), White(0.7f * opacity));
}

// ---- Artwork

std::shared_ptr<const Pixels> Artwork::Decode(const Encoded& encoded, int size) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    UINT w = 0, h = 0;
    if (size <= 0 || encoded.empty() ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(encoded.data()), static_cast<DWORD>(encoded.size()))) ||
        FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || !w || !h)
        return nullptr;
    // A few bytes can claim to be a picture that takes gigabytes to unpack.
    if (w > 16384 || h > 16384) return nullptr;
    const UINT side = std::min(w, h), to = std::min(side, static_cast<UINT>(size));
    const WICRect middle{static_cast<INT>((w - side) / 2), static_cast<INT>((h - side) / 2), static_cast<INT>(side),
                         static_cast<INT>(side)};
    ComPtr<IWICFormatConverter> converter;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICBitmapClipper> clipper;
    auto out = std::make_shared<Pixels>();
    out->width = out->height = static_cast<int>(to);
    out->data.resize(static_cast<size_t>(to) * to);
    // Premultiplied before it is made smaller, or what is transparent bleeds into what is not.
    if (FAILED(wic->CreateBitmapClipper(&clipper)) || FAILED(clipper->Initialize(frame.Get(), &middle)) ||
        FAILED(wic->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(clipper.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                     WICBitmapPaletteTypeCustom)) ||
        FAILED(wic->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(converter.Get(), to, to, WICBitmapInterpolationModeFant)) ||
        FAILED(scaler->CopyPixels(nullptr, to * 4, static_cast<UINT>(out->data.size() * 4),
                                  reinterpret_cast<BYTE*>(out->data.data()))))
        return nullptr;
    return out;
}

void Artwork::SetSource(std::shared_ptr<const Encoded> source) {
    if (source == source_) return;
    const bool same = source && source_ && *source == *source_;  // handed over once more
    if (same) return;
    source_ = std::move(source);
    if (!source_) {
        pixels_ = before_ = nullptr;
        decoded_ = nullptr;
    }
    Invalidate();
    Ask();
}

void Artwork::Ask() {
    const int size = static_cast<int>(std::lround(std::min(Bounds().w, Bounds().h) * Scale()));
    // One at a time: while a panel is being resized, whatever size it has when this one is done is next.
    if (busy_ || !source_ || size <= 0 || (decoded_ == source_ && decodedSize_ == size)) return;
    struct Job {
        std::shared_ptr<const Encoded> source;
        int size;
        std::function<void(std::shared_ptr<const Pixels>)> done;
    };
    auto job = std::make_unique<Job>(Job{source_, size, nullptr});
    job->done = [this, source = source_, size, alive = std::weak_ptr<int>(alive_)](std::shared_ptr<const Pixels> read) {
        if (alive.expired()) return;
        busy_ = false;
        const bool another = decoded_ != source;  // and not the same one in another size
        decoded_ = source;
        decodedSize_ = size;
        if (source == source_) {
            before_ = another ? pixels_ : nullptr;
            pixels_ = std::move(read);
            if (another) {
                fade_.Set(0);
                Animate(fade_, 1, theme::kFade);
            }
            Invalidate();
        }
        Ask();
    };
    const auto work = [](PTP_CALLBACK_INSTANCE, void* context) {
        const std::unique_ptr<Job> j(static_cast<Job*>(context));
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        std::shared_ptr<const Pixels> read = Decode(*j->source, j->size);
        if (SUCCEEDED(com)) CoUninitialize();
        ui_thread::Post([done = std::move(j->done), read = std::move(read)] { done(read); });
    };
    busy_ = TrySubmitThreadpoolCallback(work, job.get(), nullptr);
    if (busy_) job.release();
}

void Artwork::OnFrame(double now) {
    Invalidate();
    if (fade_.Moving(now)) RequestFrame();
    else before_ = nullptr;
}

void Artwork::Paint(Canvas& canvas) {
    const Rect r = LocalBounds();
    const float shown = pixels_ ? fade_.At(Now()) : 0;
    if (shown < 1) {
        if (before_) {
            canvas.Image(before_, r, 1, radius_);
        } else {
            canvas.Fill(r, radius_, White(0.07f));
            canvas.GlyphInTheMiddle(glyph_, r, std::max(16.0f, std::round(r.w * 0.36f / 4) * 4), White(0.34f));
        }
    }
    if (pixels_) canvas.Image(pixels_, r, shown, radius_);
    canvas.Border(r, radius_, White(0.09f));  // a black cover still has an edge
}

}  // namespace mixbar::ui
