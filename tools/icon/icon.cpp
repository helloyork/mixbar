// Writes res/mixbar.ico: Mixbar's mark, a violet rounded square with a white speaker, drawn at each size an icon is
// asked for, so that it is sharp at every scale. Run it after changing the mark; the file is checked in.
//
//   icon.exe <path of the .ico>
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

struct Picture {
    int size = 0;
    std::vector<BYTE> bgra;  // straight alpha, top row first
};

bool Draw(IWICImagingFactory* wic, ID2D1Factory* d2d, IDWriteFactory* dw, int n, Picture* out) {
    ComPtr<IWICBitmap> bitmap;
    if (FAILED(wic->CreateBitmap(n, n, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap))) return false;
    ComPtr<ID2D1RenderTarget> rt;
    const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    if (FAILED(d2d->CreateWicBitmapRenderTarget(bitmap.Get(), props, &rt))) return false;
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    ComPtr<ID2D1SolidColorBrush> brush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0x6D5DFC), &brush);
    const float f = static_cast<float>(n);
    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, f - 0.5f, f - 0.5f), f * 0.24f, f * 0.24f), brush.Get());
    ComPtr<IDWriteTextFormat> tf;
    // Segoe MDL2 Assets has the glyph on Windows 10 and 11 alike.
    dw->CreateTextFormat(L"Segoe MDL2 Assets", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                         DWRITE_FONT_STRETCH_NORMAL, f * 0.62f, L"", &tf);
    if (!tf) return false;
    tf->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    tf->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    brush->SetColor(D2D1::ColorF(1, 1, 1, 1));
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    const wchar_t glyph = 0xE767;  // Volume
    rt->DrawTextW(&glyph, 1, tf.Get(), D2D1::RectF(0, 0, f, f), brush.Get());
    if (FAILED(rt->EndDraw())) return false;

    out->size = n;
    out->bgra.resize(static_cast<size_t>(n) * n * 4);
    if (FAILED(bitmap->CopyPixels(nullptr, n * 4, static_cast<UINT>(out->bgra.size()), out->bgra.data()))) return false;
    // Icons want straight alpha; Direct2D drew premultiplied.
    for (size_t i = 0; i < out->bgra.size(); i += 4) {
        const BYTE a = out->bgra[i + 3];
        if (a && a < 255)
            for (int c = 0; c < 3; ++c) out->bgra[i + c] = static_cast<BYTE>(std::min(255, out->bgra[i + c] * 255 / a));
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

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::fwprintf(stderr, L"icon.exe <path of the .ico>\n");
        return 2;
    }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dw;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf())) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dw.GetAddressOf()))))
        return 3;
    // The small icon at 100 % to 300 %, the large one, and what Explorer and Start show big.
    const int sizes[] = {16, 20, 24, 32, 40, 48, 64, 96, 128, 256};
    std::vector<std::vector<BYTE>> images;
    for (const int n : sizes) {
        Picture p;
        if (!Draw(wic.Get(), d2d.Get(), dw.Get(), n, &p)) return 4;
        images.push_back(n >= 64 ? Png(wic.Get(), p) : Dib(p));  // compressed where it is large
        if (images.back().empty()) return 5;
    }
    std::vector<BYTE> ico(6 + 16 * std::size(sizes));
    const WORD header[3] = {0, 1, static_cast<WORD>(std::size(sizes))};
    memcpy(ico.data(), header, sizeof(header));
    DWORD offset = static_cast<DWORD>(ico.size());
    for (size_t i = 0; i < std::size(sizes); ++i) {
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
    if (_wfopen_s(&f, argv[1], L"wb") || !f) return 6;
    fwrite(ico.data(), 1, ico.size(), f);
    fclose(f);
    std::wprintf(L"%ls: %zu sizes, %zu bytes\n", argv[1], std::size(sizes), ico.size());
    return 0;
}
