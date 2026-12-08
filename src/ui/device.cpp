#include "ui/device.h"

#include <dxgi1_6.h>

#include "core/log.h"
#include "core/ui_thread.h"

namespace mixbar::ui {

namespace {

// Shared by every chain and never released, like the fonts (see text.cpp).
ID2D1Factory1* Factory() {
    static ID2D1Factory1* factory = [] {
        ID2D1Factory1* f = nullptr;
        const D2D1_FACTORY_OPTIONS options{};
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &options, reinterpret_cast<void**>(&f));
        return f;
    }();
    return factory;
}

ComPtr<ID2D1Bitmap1> MakeBitmap(ID2D1DeviceContext* dc, int width, int height, const uint32_t* data) {
    ComPtr<ID2D1Bitmap1> b;
    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                                               D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    dc->CreateBitmap(D2D1::SizeU(width, height), data, width * 4, props, &b);
    return b;
}

}  // namespace

std::shared_ptr<Device> Device::Get(Renderer renderer) {
    static std::weak_ptr<Device> shared[2];
    std::weak_ptr<Device>& slot = shared[renderer == Renderer::Hardware];
    std::shared_ptr<Device> device = slot.lock();
    if (!device) slot = device = std::make_shared<Device>(renderer);
    return device;
}

Device::~Device() {
    Lose();
}

bool Device::Ready() {
    if (d3d_ && d3d_->GetDeviceRemovedReason() == S_OK) return true;
    if (d3d_) Lose();
    if (Build()) return true;
    Lose();
    return false;
}

bool Device::Build() {
    if (!Factory()) return false;
    HRESULT hr = E_FAIL;
    if (renderer_ == Renderer::Hardware) {
        ComPtr<IDXGIFactory6> dxgi;
        ComPtr<IDXGIAdapter1> adapter;
        if (SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&dxgi))))
            dxgi->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_MINIMUM_POWER, IID_PPV_ARGS(&adapter));
        hr = D3D11CreateDevice(adapter.Get(), adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr,
                               D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d3d_, nullptr, nullptr);
    }
    if (FAILED(hr)) {
        // Without worker threads of its own, WARP draws these small surfaces as fast, and an idle chain
        // keeps 2 MB instead of 5.
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
                               D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS,
                               nullptr, 0, D3D11_SDK_VERSION, &d3d_, nullptr, nullptr);
    }
    ComPtr<IDXGIDevice> dxgiDevice;
    if (SUCCEEDED(hr)) hr = d3d_.As(&dxgiDevice);
    if (SUCCEEDED(hr)) hr = Factory()->CreateDevice(dxgiDevice.Get(), &d2d_);
    if (SUCCEEDED(hr)) hr = DCompositionCreateDevice2(d2d_.Get(), IID_PPV_ARGS(&dcomp_));
    if (FAILED(hr)) {
        Log(L"ui: no graphics device (0x%08X)", static_cast<unsigned>(hr));
        return false;
    }
    if (renderer_ == Renderer::Hardware) WatchForRemoval();
    return true;
}

void Device::WatchForRemoval() {
    ComPtr<ID3D11Device4> d4;
    removed_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!removed_ || FAILED(d3d_.As(&d4)) || FAILED(d4->RegisterDeviceRemovedEvent(removed_, &removedCookie_))) return;
    waiter_ = std::make_unique<Waiter>(Waiter{weak_from_this(), generation_});
    // The system's thread pool waits; none of our threads does, and nothing polls.
    const auto gone = [](void* context, BOOLEAN) {
        ui_thread::Post([w = *static_cast<const Waiter*>(context)] {
            const std::shared_ptr<Device> device = w.device.lock();
            if (!device || device->generation_ != w.generation) return;
            Log(L"ui: the GPU was lost; drawing again");
            device->Lose();
            const auto watchers = device->watchers_;
            for (const auto& [token, lost] : watchers) lost();
        });
    };
    RegisterWaitForSingleObject(&wait_, removed_, gone, waiter_.get(), INFINITE, WT_EXECUTEONLYONCE);
}

void Device::Lose() {
    if (wait_) UnregisterWaitEx(wait_, INVALID_HANDLE_VALUE);  // returns once the callback, if it runs, is over
    wait_ = nullptr;
    waiter_.reset();
    ComPtr<ID3D11Device4> d4;
    if (removedCookie_ && d3d_ && SUCCEEDED(d3d_.As(&d4))) d4->UnregisterDeviceRemoved(removedCookie_);
    removedCookie_ = 0;
    if (removed_) CloseHandle(removed_);
    removed_ = nullptr;
    brush_.Reset();
    gradients_.clear();
    bitmaps_.clear();
    for (auto& [shape, tile] : shadows_) tile.bitmap.Reset();
    dcomp_.Reset();
    d2d_.Reset();
    d3d_.Reset();
    ++generation_;
}

void Device::Trim() {
    if (!d3d_) return;
    bitmaps_.clear();
    for (auto& [shape, tile] : shadows_) tile.bitmap.Reset();
    d2d_->ClearResources(0);
    ComPtr<ID3D11DeviceContext> context;
    d3d_->GetImmediateContext(&context);
    context->ClearState();
    context->Flush();
    ComPtr<IDXGIDevice3> dxgi;
    if (SUCCEEDED(d3d_.As(&dxgi))) dxgi->Trim();
}

void Device::Watch(const void* token, std::function<void()> lost) {
    std::erase_if(watchers_, [&](const auto& w) { return w.first == token; });
    if (lost) watchers_.emplace_back(token, std::move(lost));
}

ID2D1SolidColorBrush* Device::Brush(ID2D1DeviceContext* dc) {
    if (!brush_) dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush_);
    return brush_.Get();
}

ID2D1LinearGradientBrush* Device::Gradient(ID2D1DeviceContext* dc, Color from, Color to) {
    if (gradients_.size() > 64) gradients_.clear();
    auto& brush = gradients_[{from.r, from.g, from.b, from.a, to.r, to.g, to.b, to.a}];
    if (!brush) {
        const D2D1_GRADIENT_STOP stops[] = {{0, {from.r, from.g, from.b, from.a}}, {1, {to.r, to.g, to.b, to.a}}};
        ComPtr<ID2D1GradientStopCollection> collection;
        if (SUCCEEDED(dc->CreateGradientStopCollection(stops, 2, &collection)))
            dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, 1}), collection.Get(), &brush);
    }
    return brush.Get();
}

ID2D1Bitmap1* Device::Bitmap(ID2D1DeviceContext* dc, const std::shared_ptr<const Pixels>& pixels) {
    if (!pixels || pixels->data.empty()) return nullptr;
    auto it = bitmaps_.find(pixels.get());
    if (it != bitmaps_.end() && !it->second.source.expired()) return it->second.bitmap.Get();
    std::erase_if(bitmaps_, [](const auto& b) { return b.second.source.expired(); });
    Copy& copy = bitmaps_[pixels.get()];
    copy = {pixels, MakeBitmap(dc, pixels->width, pixels->height, pixels->data.data())};
    return copy.bitmap.Get();
}

ID2D1Bitmap1* Device::ShadowTile(ID2D1DeviceContext* dc, int radius, float sigma, int margin, int insideX, int insideY) {
    // A panel being resized below its natural size asks for a new one each time.
    if (shadows_.size() > 16) shadows_.clear();
    Tile& tile = shadows_[{radius, sigma, margin, insideX, insideY}];
    if (tile.bitmap) return tile.bitmap.Get();
    const int nx = margin + insideX, ny = margin + insideY, w = 2 * nx + 1, h = 2 * ny + 1;
    if (tile.quarter.empty()) {
        tile.quarter.reserve(static_cast<size_t>(nx + 1) * (ny + 1));
        for (int y = 0; y <= ny; ++y)
            for (int x = 0; x <= nx; ++x)
                tile.quarter.push_back(static_cast<uint8_t>(
                    255 * BoxShadow(static_cast<float>(nx - x), static_cast<float>(ny - y), insideX + 0.5f, insideY + 0.5f,
                                    static_cast<float>(radius), sigma) + 0.5f));
    }
    std::vector<uint32_t> data(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        const uint8_t* row = &tile.quarter[static_cast<size_t>(std::min(y, h - 1 - y)) * (nx + 1)];
        for (int x = 0; x < w; ++x)
            data[static_cast<size_t>(y) * w + x] = static_cast<uint32_t>(row[std::min(x, w - 1 - x)]) << 24;  // black, premultiplied
    }
    tile.bitmap = MakeBitmap(dc, w, h, data.data());
    return tile.bitmap.Get();
}

}  // namespace mixbar::ui
