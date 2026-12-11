// Writes Mixbar's icons into res/. The mark is five capsule bars of a waveform, symmetric about the middle row, with
// the middle and tallest one lit. In colour the lit bar is in the accent and the others are grey; in one colour the
// lit bar is solid and the others are at 42 % opacity. There is no plate: the background is transparent. The colours
// are fixed, so the mark does not follow the user's Windows accent colour.
//
// Each size has bars placed for it, not a large picture scaled down, so that the bars' straight sides land on whole
// pixels at every scale; Direct2D draws them. Run it after changing the mark; the files are checked in, and they are
// exactly what it writes.
//
//   icon.exe <res folder>
//
//   mixbar.ico      the program icon, in colour, 16 to 256 px: the exe in Explorer, Start, Settings > Apps, the setup
//   tray-white.ico  one colour, white, for a dark taskbar   } 16, 20, 24, 28 and 32 px: the notification area at
//   tray-black.ico  one colour, black, for a light taskbar  } 100 %, 125 %, 150 %, 175 % and 200 %
#include <windows.h>
#include <d2d1.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

constexpr int kBars = 5;
constexpr int kLit = 2;  // the middle bar, which is also the tallest

struct Bar {
    float x0, y0, x1, y1;
};
using Bars = std::array<Bar, kBars>;

// 16 and 24 px are drawn on their own pixel grid rather than scaled down: two-pixel bars one pixel apart at 16, three-
// pixel bars two apart at 24, every height even so that each bar is centred on the middle row. 32 and 48 px are these
// grids doubled.
struct Grid {
    int size, x0, width, gap;
    int heights[kBars];
};
constexpr Grid k16{16, 1, 2, 1, {6, 10, 14, 8, 4}};
constexpr Grid k24{24, 1, 3, 2, {8, 14, 22, 12, 6}};

Bars FromGrid(const Grid& g, int scale) {
    Bars bars{};
    const int middle = g.size / 2;
    for (int i = 0; i < kBars; ++i) {
        const int x = g.x0 + i * (g.width + g.gap);
        bars[i] = {static_cast<float>(x * scale), static_cast<float>((middle - g.heights[i] / 2) * scale),
                   static_cast<float>((x + g.width) * scale), static_cast<float>((middle + g.heights[i] / 2) * scale)};
    }
    return bars;
}

// The drawing for every other size, in a 256-unit square: bars 32 wide and 16 apart, centred, of these heights.
constexpr float kWidth = 32, kGap = 16;
constexpr float kHeights[kBars] = {92, 160, 232, 128, 68};

// The drawing scaled to n px with the bar width, the gap and each bar's top rounded to whole pixels, so that all bars
// have one width and one pitch and the straight sides stay sharp; each bar is mirrored about the middle row. An odd
// pixel left over across goes to the left, as on the 24 px grid. n / 256 is a binary fraction, so the products are
// exact and the halves round the same way every time.
Bars FromDrawing(int n) {
    const float k = n / 256.0f;
    const auto round = [](float v) { return std::floor(v + 0.5f); };
    const float w = round(kWidth * k), gap = round(kGap * k);
    const float x0 = std::ceil((n - (kBars * w + (kBars - 1) * gap)) / 2);
    Bars bars{};
    for (int i = 0; i < kBars; ++i) {
        const float x = x0 + i * (w + gap);
        const float top = round((128 - kHeights[i] / 2) * k);
        bars[i] = {x, top, x + w, n - top};
    }
    return bars;
}

Bars Layout(int n) {
    switch (n) {
        case 16: return FromGrid(k16, 1);
        case 32: return FromGrid(k16, 2);
        case 24: return FromGrid(k24, 1);
        case 48: return FromGrid(k24, 2);
        default: return FromDrawing(n);
    }
}

struct Style {
    D2D1_COLOR_F lit, rest;
    float restOpacity;
};
const Style kColour{D2D1::ColorF(0xC4624A), D2D1::ColorF(0x8E9099), 1.0f};
const Style kWhite{D2D1::ColorF(0xFFFFFF), D2D1::ColorF(0xFFFFFF), 0.42f};
const Style kBlack{D2D1::ColorF(0x000000), D2D1::ColorF(0x000000), 0.42f};

struct Picture {
    int size = 0;
    std::vector<BYTE> bgra;  // straight alpha, top row first
};

// Direct2D's own antialiasing is coarse on curves a pixel or two across: the round ends of the 16 and 24 px bars came
// out a fifth lighter than the area they cover, and not the same at the top and the bottom. So the mark is drawn this
// many times larger in each direction and each block of samples averaged into one pixel, which gives every edge pixel
// the share of it the shape really covers. The straight sides lie on whole pixels and stay exact.
constexpr int kSamples = 8;

bool Draw(IWICImagingFactory* wic, ID2D1Factory* d2d, int n, const Style& style, Picture* out) {
    const int big = n * kSamples;
    ComPtr<IWICBitmap> bitmap;
    if (FAILED(wic->CreateBitmap(big, big, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap))) return false;
    ComPtr<ID2D1RenderTarget> rt;
    const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    if (FAILED(d2d->CreateWicBitmapRenderTarget(bitmap.Get(), props, &rt))) return false;
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(style.rest, &brush))) return false;
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    rt->SetTransform(D2D1::Matrix3x2F::Scale(static_cast<float>(kSamples), static_cast<float>(kSamples)));
    const Bars bars = Layout(n);
    for (int i = 0; i < kBars; ++i) {
        const Bar& b = bars[i];
        brush->SetColor(i == kLit ? style.lit : style.rest);
        brush->SetOpacity(i == kLit ? 1.0f : style.restOpacity);
        // Fully rounded ends: the corner radius is half the bar's width.
        const float r = (b.x1 - b.x0) / 2;
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(b.x0, b.y0, b.x1, b.y1), r, r), brush.Get());
    }
    if (FAILED(rt->EndDraw())) return false;

    std::vector<BYTE> samples(static_cast<size_t>(big) * big * 4);
    if (FAILED(bitmap->CopyPixels(nullptr, big * 4, static_cast<UINT>(samples.size()), samples.data()))) return false;
    out->size = n;
    out->bgra.assign(static_cast<size_t>(n) * n * 4, 0);
    constexpr int kPerPixel = kSamples * kSamples;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            // Premultiplied samples average correctly; the sum is rounded to the nearest level.
            int sum[4] = {};
            for (int sy = 0; sy < kSamples; ++sy) {
                const BYTE* row = samples.data() + (static_cast<size_t>(y * kSamples + sy) * big + x * kSamples) * 4;
                for (int sx = 0; sx < kSamples; ++sx)
                    for (int c = 0; c < 4; ++c) sum[c] += row[sx * 4 + c];
            }
            BYTE* p = out->bgra.data() + (static_cast<size_t>(y) * n + x) * 4;
            const int a = (sum[3] + kPerPixel / 2) / kPerPixel;
            p[3] = static_cast<BYTE>(a);
            // Icons want straight alpha: the colour is the sum of premultiplied colour over the sum of alpha.
            if (a)
                for (int c = 0; c < 3; ++c) p[c] = static_cast<BYTE>(std::min(255, (sum[c] * 255 + sum[3] / 2) / sum[3]));
        }
    }
    return true;
}

// A 32-bit DIB as an icon wants it: the header says twice the height, the rows go bottom up, and a mask follows.
std::vector<BYTE> Dib(const Picture& p) {
    const int n = p.size;
    BITMAPINFOHEADER h{sizeof(h), n, n * 2, 1, 32, BI_RGB};
    const int maskRow = ((n + 31) / 32) * 4;
    std::vector<BYTE> out(sizeof(h));
    memcpy(out.data(), &h, sizeof(h));
    for (int y = n - 1; y >= 0; --y) out.insert(out.end(), p.bgra.begin() + y * n * 4, p.bgra.begin() + (y + 1) * n * 4);
    out.insert(out.end(), static_cast<size_t>(maskRow) * n, 0);  // all shown: the alpha decides
    return out;
}

std::vector<BYTE> Png(IWICImagingFactory* wic, const Picture& p) {
    std::vector<BYTE> out;
    ComPtr<IStream> stream;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) return out;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) || FAILED(encoder->CreateNewFrame(&frame, nullptr)) ||
        FAILED(frame->Initialize(nullptr)))
        return out;
    frame->SetSize(p.size, p.size);
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    frame->SetPixelFormat(&format);
    frame->WritePixels(p.size, p.size * 4, static_cast<UINT>(p.bgra.size()), const_cast<BYTE*>(p.bgra.data()));
    frame->Commit();
    encoder->Commit();
    STATSTG stat{};
    stream->Stat(&stat, STATFLAG_NONAME);
    out.resize(static_cast<size_t>(stat.cbSize.QuadPart));
    LARGE_INTEGER zero{};
    stream->Seek(zero, STREAM_SEEK_SET, nullptr);
    ULONG read = 0;
    stream->Read(out.data(), static_cast<ULONG>(out.size()), &read);
    return out;
}

// Draws the mark at each size and writes the .ico; returns 0, or the exit code that says what failed.
int WriteIcon(IWICImagingFactory* wic, ID2D1Factory* d2d, const std::wstring& path, const std::vector<int>& sizes,
              const Style& style) {
    std::vector<std::vector<BYTE>> images;
    for (const int n : sizes) {
        Picture p;
        if (!Draw(wic, d2d, n, style, &p)) return 4;
        images.push_back(n >= 64 ? Png(wic, p) : Dib(p));  // compressed where it is large
        if (images.back().empty()) return 5;
    }
    std::vector<BYTE> ico(6 + 16 * sizes.size());
    const WORD header[3] = {0, 1, static_cast<WORD>(sizes.size())};
    memcpy(ico.data(), header, sizeof(header));
    DWORD offset = static_cast<DWORD>(ico.size());
    for (size_t i = 0; i < sizes.size(); ++i) {
        BYTE* e = ico.data() + 6 + 16 * i;
        e[0] = static_cast<BYTE>(sizes[i] >= 256 ? 0 : sizes[i]);
        e[1] = e[0];
        const WORD planes = 1, bits = 32;
        const DWORD bytes = static_cast<DWORD>(images[i].size());
        memcpy(e + 4, &planes, 2);
        memcpy(e + 6, &bits, 2);
        memcpy(e + 8, &bytes, 4);
        memcpy(e + 12, &offset, 4);
        offset += bytes;
    }
    for (const auto& image : images) ico.insert(ico.end(), image.begin(), image.end());
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") || !f) return 6;
    const bool written = fwrite(ico.data(), 1, ico.size(), f) == ico.size();
    fclose(f);
    if (!written) return 6;
    std::wprintf(L"%ls: %zu sizes, %zu bytes\n", path.c_str(), sizes.size(), ico.size());
    return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::fwprintf(stderr, L"icon.exe <res folder>\n");
        return 2;
    }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID2D1Factory> d2d;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf())))
        return 3;
    const std::wstring folder = std::wstring(argv[1]) + L"\\";
    // The small icon at 100 % to 300 %, the large one, and what Explorer and Start show big.
    const std::vector<int> program = {16, 20, 24, 32, 40, 48, 64, 96, 128, 256};
    // The notification area's icon at 100 %, 125 %, 150 %, 175 % and 200 %.
    const std::vector<int> tray = {16, 20, 24, 28, 32};
    int failed = WriteIcon(wic.Get(), d2d.Get(), folder + L"mixbar.ico", program, kColour);
    if (!failed) failed = WriteIcon(wic.Get(), d2d.Get(), folder + L"tray-white.ico", tray, kWhite);
    if (!failed) failed = WriteIcon(wic.Get(), d2d.Get(), folder + L"tray-black.ico", tray, kBlack);
    return failed;
}
