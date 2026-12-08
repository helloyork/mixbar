#include "ui/offscreen.h"

#include <wincodec.h>

#include "core/log.h"

namespace mixbar::ui {

namespace {

constexpr D2D1_PIXEL_FORMAT kFormat{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};

}  // namespace

Offscreen::Offscreen(Size size, float scale)
    : width_(static_cast<int>(std::lround(size.w * scale))),
      height_(static_cast<int>(std::lround(size.h * scale))),
      device_(Device::Get(Renderer::Software)) {
    if (!device_->Ready() || FAILED(device_->D2D()->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc_)) ||
        FAILED(dc_->CreateBitmap(D2D1::SizeU(width_, height_), nullptr, 0,
                                 D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, kFormat), &bitmap_)))
        return;
    dc_->SetTarget(bitmap_.Get());
    dc_->BeginDraw();
    dc_->Clear(D2D1::ColorF(0, 0, 0, 0));
    canvas_ = std::make_unique<Canvas>(dc_.Get(), *device_, scale, Point{0, 0});
}

Offscreen::~Offscreen() = default;

void Offscreen::Backdrop() {
    const float w = width_ / canvas_->Scale(), h = height_ / canvas_->Scale();
    canvas_->FillVertical({0, 0, w, h}, 0, Rgb(0x24435C), Rgb(0xC98A5E));
    canvas_->Circle({w * 0.78f, h * 0.60f}, 0.34f * std::min(w, h), Rgb(0xF6D9A8, 0.9f));
    canvas_->Circle({w * 0.10f, h * 0.22f}, 0.22f * std::min(w, h), Rgb(0x6FA8B8, 0.8f));
    canvas_->FillVertical({0, h * 0.72f, w, h * 0.28f}, 0, Rgb(0x2B3A35), Rgb(0x10160F));
}

void Offscreen::Draw(Scene& scene, Point at) {
    scene.Layout();
    for (const auto& layer : scene.Layers()) {
        const float opacity = layer->Opacity().Target();
        if (opacity <= 0) continue;
        const Point origin = at + layer->Bounds().Origin();
        const Rect all = Rect{0, 0, layer->Bounds().w, layer->Bounds().h}.Outset(layer->Outset());
        canvas_->PushOrigin(origin);
        canvas_->PushOpacity(opacity);
        canvas_->PushClip(all);
        if (layer->Fill()) canvas_->Fill(all, 0, *layer->Fill());
        else layer->Paint(*canvas_, all);
        canvas_->PopClip();
        canvas_->PopOpacity();
        canvas_->PopOrigin();
    }
}

bool Offscreen::Save(const std::wstring& path) {
    const auto failed = [&](const wchar_t* what, HRESULT hr) {
        Log(L"%ls: %ls failed (0x%08X)", path.c_str(), what, static_cast<unsigned>(hr));
        return false;
    };
    canvas_.reset();
    HRESULT hr = dc_->EndDraw();
    if (FAILED(hr)) return failed(L"drawing", hr);

    ComPtr<ID2D1Bitmap1> readable;
    D2D1_MAPPED_RECT pixels{};
    if (FAILED(hr = dc_->CreateBitmap(
                   D2D1::SizeU(width_, height_), nullptr, 0,
                   D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, kFormat), &readable)) ||
        FAILED(hr = readable->CopyFromBitmap(nullptr, bitmap_.Get(), nullptr)) ||
        FAILED(hr = readable->Map(D2D1_MAP_OPTIONS_READ, &pixels)))
        return failed(L"reading back", hr);

    // PNG stores straight alpha; the bitmap holds premultiplied.
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> source;
    ComPtr<IWICFormatConverter> straight;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(hr = wic->CreateBitmapFromMemory(width_, height_, GUID_WICPixelFormat32bppPBGRA, pixels.pitch,
                                                pixels.pitch * height_, pixels.bits, &source)) ||
        FAILED(hr = wic->CreateFormatConverter(&straight)) ||
        FAILED(hr = straight->Initialize(source.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                         WICBitmapPaletteTypeCustom)) ||
        FAILED(hr = wic->CreateStream(&stream)) || FAILED(hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) ||
        FAILED(hr = wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(hr = encoder->CreateNewFrame(&frame, nullptr)) || FAILED(hr = frame->Initialize(nullptr)) ||
        FAILED(hr = frame->SetSize(width_, height_)) || FAILED(hr = frame->SetPixelFormat(&format)) ||
        FAILED(hr = frame->WriteSource(straight.Get(), nullptr)) || FAILED(hr = frame->Commit()) ||
        FAILED(hr = encoder->Commit()))
        return failed(L"writing the PNG", hr);
    readable->Unmap();
    return true;
}

}  // namespace mixbar::ui
