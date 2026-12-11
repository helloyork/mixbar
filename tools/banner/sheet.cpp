#include "sheet.h"

#include <wincodec.h>

#include <cmath>
#include <cstdio>

#include "ui/canvas.h"

using mixbar::ui::ComPtr;

namespace {

constexpr D2D1_PIXEL_FORMAT kFormat{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};

bool Failed(const wchar_t* what, HRESULT hr) {
    std::printf("%ls failed (0x%08X)\n", what, static_cast<unsigned>(hr));
    return false;
}

}  // namespace

Sheet::Sheet(int width, int height)
    : width_(width), height_(height), device_(mixbar::ui::Device::Get(mixbar::ui::Renderer::Software)) {
    if (!device_->Ready() || FAILED(device_->D2D()->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc_)) ||
        FAILED(dc_->CreateBitmap(D2D1::SizeU(width_, height_), nullptr, 0,
                                 D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, kFormat), &bitmap_)))
        return;
    dc_->SetTarget(bitmap_.Get());
    dc_->SetDpi(96, 96);
    dc_->BeginDraw();
    dc_->Clear(D2D1::ColorF(0, 0, 0, 0));
    ok_ = drawing_ = true;
}

Sheet::~Sheet() {
    if (drawing_) dc_->EndDraw();
}

void Sheet::Paint(mixbar::ui::Scene& scene, mixbar::ui::Point origin, float scale) {
    using namespace mixbar::ui;
    scene.Layout();
    // What Offscreen::Draw does for a picture at one scale: each layer cut off where its surface ends.
    Canvas canvas(dc_.Get(), *device_, scale, origin);
    for (const auto& layer : scene.Layers()) {
        const float opacity = layer->Opacity().Target();
        if (opacity <= 0) continue;
        const Rect all = Rect{0, 0, layer->Bounds().w, layer->Bounds().h}.Outset(layer->Outset());
        canvas.PushOrigin(layer->Bounds().Origin());
        canvas.PushOpacity(opacity);
        canvas.PushClip(all);
        if (layer->Fill()) canvas.Fill(all, 0, *layer->Fill());
        else layer->Paint(canvas, all);
        canvas.PopClip();
        canvas.PopOpacity();
        canvas.PopOrigin();
    }
}

bool Sheet::PlaceCentred(const std::wstring& png, mixbar::ui::Point center) {
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> premultiplied;
    ComPtr<IWICBitmap> pixels;
    ComPtr<ID2D1Bitmap1> bitmap;
    HRESULT hr;
    if (FAILED(hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(hr = wic->CreateDecoderFromFilename(png.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(hr = decoder->GetFrame(0, &frame)) || FAILED(hr = wic->CreateFormatConverter(&premultiplied)) ||
        FAILED(hr = premultiplied->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                              WICBitmapPaletteTypeCustom)) ||
        // Read into memory now: a bitmap made from the decoder itself keeps it, and the file, open for as long as it lives.
        FAILED(hr = wic->CreateBitmapFromSource(premultiplied.Get(), WICBitmapCacheOnLoad, &pixels)) ||
        FAILED(hr = dc_->CreateBitmapFromWicBitmap(pixels.Get(), nullptr, &bitmap)))
        return Failed(L"reading a picture", hr);
    const D2D1_SIZE_U size = bitmap->GetPixelSize();
    const int x = static_cast<int>(std::lround(center.x - size.width / 2.0f)), y = static_cast<int>(std::lround(center.y - size.height / 2.0f));
    dc_->DrawBitmap(bitmap.Get(), D2D1::RectF(static_cast<float>(x), static_cast<float>(y), static_cast<float>(x + size.width),
                                              static_cast<float>(y + size.height)),
                    1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    return true;
}

bool Sheet::Save(const std::wstring& path, float radius) {
    if (!ok_) return false;
    // The picture as drawn fills a rounded rectangle on a second one that is transparent: Direct2D's antialiasing gives
    // the corners their soft edge.
    ComPtr<ID2D1Bitmap1> cut, readable;
    ComPtr<ID2D1BitmapBrush1> brush;
    HRESULT hr = dc_->EndDraw();
    drawing_ = false;
    if (FAILED(hr)) return Failed(L"drawing", hr);
    if (FAILED(hr = dc_->CreateBitmap(D2D1::SizeU(width_, height_), nullptr, 0,
                                      D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, kFormat), &cut)) ||
        FAILED(hr = dc_->CreateBitmapBrush(bitmap_.Get(), &brush)))
        return Failed(L"cutting the corners", hr);
    brush->SetInterpolationMode1(D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    dc_->SetTarget(cut.Get());
    dc_->BeginDraw();
    dc_->SetTransform(D2D1::Matrix3x2F::Identity());
    dc_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    dc_->Clear(D2D1::ColorF(0, 0, 0, 0));
    dc_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0, 0, static_cast<float>(width_), static_cast<float>(height_)), radius, radius),
                              brush.Get());
    if (FAILED(hr = dc_->EndDraw())) return Failed(L"cutting the corners", hr);

    D2D1_MAPPED_RECT pixels{};
    if (FAILED(hr = dc_->CreateBitmap(D2D1::SizeU(width_, height_), nullptr, 0,
                                      D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, kFormat),
                                      &readable)) ||
        FAILED(hr = readable->CopyFromBitmap(nullptr, cut.Get(), nullptr)) || FAILED(hr = readable->Map(D2D1_MAP_OPTIONS_READ, &pixels)))
        return Failed(L"reading the picture back", hr);

    // PNG stores straight alpha; the bitmap holds premultiplied.
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> source;
    ComPtr<IWICFormatConverter> straight;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(hr = wic->CreateBitmapFromMemory(width_, height_, GUID_WICPixelFormat32bppPBGRA, pixels.pitch, pixels.pitch * height_,
                                                pixels.bits, &source)) ||
        FAILED(hr = wic->CreateFormatConverter(&straight)) ||
        FAILED(hr = straight->Initialize(source.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                         WICBitmapPaletteTypeCustom)) ||
        FAILED(hr = wic->CreateStream(&stream)) || FAILED(hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) ||
        FAILED(hr = wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) || FAILED(hr = encoder->CreateNewFrame(&frame, nullptr)) ||
        FAILED(hr = frame->Initialize(nullptr)) || FAILED(hr = frame->SetSize(width_, height_)) ||
        FAILED(hr = frame->SetPixelFormat(&format)) || FAILED(hr = frame->WriteSource(straight.Get(), nullptr)) ||
        FAILED(hr = frame->Commit()) || FAILED(hr = encoder->Commit())) {
        readable->Unmap();
        return Failed(L"writing the PNG", hr);
    }
    readable->Unmap();
    return true;
}
