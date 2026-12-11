#include "wheel/wheel.h"

#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_6.h>
#include <shellscalingapi.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <optional>

#include "paint.h"

namespace wheel {

namespace {

constexpr wchar_t kClassName[] = L"Wheel.Window";
constexpr UINT_PTR kHideTimer = 1;

// Short enough to feel instant, long enough to read as motion rather than a pop.
constexpr float kOpenSeconds = 0.12f;
constexpr float kCloseSeconds = 0.09f;
constexpr float kIndicatorSeconds = 0.07f;

// In DIPs. Inside the dead zone the mouse points at nothing; it is well inside the centre disc, so
// a short flick is enough, but a nudge while pressing the hotkey is not.
constexpr float kDeadZoneDips = 20.0f;
// How far the virtual pointer can get from the centre while a game hides the cursor.
constexpr float kLockedRadiusDips = 110.0f;
// Just enough to stop the highlight flickering while the pointer sits on a boundary.
constexpr float kHysteresisDegrees = 3.0f;
// Smallest turn of the indicator worth sending to the compositor.
constexpr float kIndicatorStepDegrees = 0.5f;

// Appends a cubic ease-out from `from` to `to` over `seconds`: f(s) = 1 - (1 - s)^3, written out as
// the polynomial in t that DirectComposition evaluates on its own clock.
void EaseOut(IDCompositionAnimation* a, float from, float to, float seconds) {
    const double d = static_cast<double>(to) - from;
    const double t = seconds;
    a->AddCubic(0.0, from, static_cast<float>(3 * d / t), static_cast<float>(-3 * d / (t * t)),
                static_cast<float>(d / (t * t * t)));
    a->End(seconds, to);
}

std::wstring HrText(const wchar_t* what, HRESULT hr) {
    wchar_t buf[128];
    swprintf_s(buf, L"%ls failed (0x%08X)", what, static_cast<unsigned>(hr));
    return buf;
}

// Pixel size of a square that holds `extent` DIPs either side of its centre. Always even, so the
// centre falls on a pixel corner and the wheel and its indicator share it exactly.
int SquarePx(float extent, UINT dpi) {
    return 2 * static_cast<int>(std::ceil(extent * dpi / 96.0f));
}

float AngleGap(float a, float b) {
    float d = std::fmod(std::fabs(a - b), 360.0f);
    return d > 180.0f ? 360.0f - d : d;
}

}  // namespace

struct Wheel::Impl {
    Wheel* owner = nullptr;
    HWND hwnd = nullptr;
    Renderer renderer = Renderer::Software;

    ComPtr<ID2D1Factory1> factory;
    ComPtr<IDWriteFactory> dwrite;
    Painter painter;

    // The device chain: Direct3D under Direct2D under DirectComposition. DirectComposition surfaces
    // drawn with Direct2D are composed by DWM on the GPU, with per-pixel alpha and no redirection
    // bitmap, and DWM runs the animations on its own clock without any frames from us.
    ComPtr<ID3D11Device> d3d;
    ComPtr<ID2D1Device> d2d;
    ComPtr<IDCompositionDesktopDevice> dcomp;
    ComPtr<IDCompositionTarget> target;
    // root carries the open/close fade and scale for everything under it.
    ComPtr<IDCompositionVisual2> root;
    ComPtr<IDCompositionEffectGroup> fade;
    ComPtr<IDCompositionScaleTransform> scale;
    // body is the wheel itself, redrawn only when the selection or the content changes.
    ComPtr<IDCompositionVisual2> body;
    ComPtr<IDCompositionSurface> bodySurface;
    int bodyPx = 0;
    // indicator is drawn once, pointing up, and turned by a rotate transform to follow the mouse.
    ComPtr<IDCompositionVisual2> indicator;
    ComPtr<IDCompositionEffectGroup> indicatorFade;
    ComPtr<IDCompositionRotateTransform> indicatorTurn;
    ComPtr<IDCompositionSurface> indicatorSurface;
    int indicatorPx = 0;
    bool indicatorShown = false;
    float indicatorAngle = 0;
    UINT dpi = 96;

    std::vector<Item> items;
    Center center;
    D2D1_COLOR_F accent = SystemAccent();
    std::optional<D2D1_COLOR_F> fixedAccent;  // SetAccent's, in place of the system's

    bool open = false;
    int selected = -1;
    enum class Source { None, Keys, Mouse } source = Source::None;

    // The mouse model for this opening (see Pointer in geometry.h).
    enum class Mouse { Cursor, Locked } mouse = Mouse::Cursor;
    POINT centerPx{};    // the wheel's centre, in screen pixels
    Pointer pointer;
    float rawScale = 1;  // raw counts to pixels, for Mouse::Locked
    // After a keyboard choice the mouse takes over again only once it has moved a dead zone's
    // worth from where it was, so a resting hand does not undo the keys.
    bool keyHold = false;
    float keyHoldX = 0, keyHoldY = 0;

    bool CreateFactories();
    bool CreateDevice();
    void ReleaseDevice();
    bool EnsureSurfaces(int px);
    template <typename F>
    bool PaintSurface(IDCompositionSurface* surface, int px, F&& paint);
    bool DrawOnce();
    void Draw();
    void Animate(float fromOpacity, float toOpacity, float fromScale, float toScale, float seconds);
    void FadeIndicator(float from, float to);
    bool ShowIndicator(float angle);
    bool HideIndicator();
    void Select(int s);
    void FollowPointer();
    void SetRawInput(bool on);
    void OnRawInput(HRAWINPUT h);
    float Px(float dips) const { return dips * dpi / 96.0f; }
    PaintState State() const { return PaintState{&items, &center, selected, accent}; }
    D2D1_COLOR_F CurrentAccent() const { return fixedAccent ? *fixedAccent : SystemAccent(); }

    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
};

bool Wheel::Impl::CreateFactories() {
    D2D1_FACTORY_OPTIONS options{};
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &options,
                                 reinterpret_cast<void**>(factory.GetAddressOf()))))
        return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite.GetAddressOf()))))
        return false;
    return painter.Init(factory.Get(), dwrite.Get());
}

bool Wheel::Impl::CreateDevice() {
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    HRESULT hr = E_FAIL;
    if (renderer == Renderer::Hardware) {
        // The integrated GPU where there is one, so a laptop's discrete GPU is not kept awake.
        ComPtr<IDXGIFactory6> dxgiFactory;
        ComPtr<IDXGIAdapter1> adapter;
        if (SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&dxgiFactory))))
            dxgiFactory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_MINIMUM_POWER, IID_PPV_ARGS(&adapter));
        hr = D3D11CreateDevice(adapter.Get(), adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr,
                               flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, nullptr);
    }
    if (FAILED(hr))
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d,
                               nullptr, nullptr);
    if (FAILED(hr)) return false;
    ComPtr<IDXGIDevice> dxgi;
    if (FAILED(d3d.As(&dxgi)) || FAILED(factory->CreateDevice(dxgi.Get(), &d2d))) return false;
    if (FAILED(DCompositionCreateDevice2(d2d.Get(), IID_PPV_ARGS(&dcomp)))) return false;
    if (FAILED(dcomp->CreateTargetForHwnd(hwnd, TRUE, &target)) || FAILED(dcomp->CreateVisual(&root)) ||
        FAILED(dcomp->CreateEffectGroup(&fade)) || FAILED(dcomp->CreateScaleTransform(&scale)) ||
        FAILED(dcomp->CreateVisual(&body)) || FAILED(dcomp->CreateVisual(&indicator)) ||
        FAILED(dcomp->CreateEffectGroup(&indicatorFade)) || FAILED(dcomp->CreateRotateTransform(&indicatorTurn)))
        return false;
    root->SetEffect(fade.Get());
    root->SetTransform(scale.Get());
    fade->SetOpacity(0.0f);
    indicator->SetEffect(indicatorFade.Get());
    indicator->SetTransform(indicatorTurn.Get());
    indicatorFade->SetOpacity(0.0f);
    indicatorShown = false;
    // Ordered against the body explicitly: with no reference visual, AddVisual's insertAbove reads
    // the other way round from what its name suggests.
    root->AddVisual(body.Get(), FALSE, nullptr);
    root->AddVisual(indicator.Get(), TRUE, body.Get());
    target->SetRoot(root.Get());
    bodySurface.Reset();
    indicatorSurface.Reset();
    bodyPx = indicatorPx = 0;
    return true;
}

void Wheel::Impl::ReleaseDevice() {
    bodySurface.Reset();
    indicatorSurface.Reset();
    bodyPx = indicatorPx = 0;
    indicatorTurn.Reset();
    indicatorFade.Reset();
    indicator.Reset();
    body.Reset();
    scale.Reset();
    fade.Reset();
    root.Reset();
    target.Reset();
    dcomp.Reset();
    d2d.Reset();
    d3d.Reset();
}

bool Wheel::Impl::EnsureSurfaces(int px) {
    if (bodySurface && bodyPx == px) return true;
    bodySurface.Reset();
    indicatorSurface.Reset();
    const int ipx = SquarePx(Painter::kPointerExtent, dpi);
    if (!dcomp ||
        FAILED(dcomp->CreateSurface(px, px, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, &bodySurface)) ||
        FAILED(dcomp->CreateSurface(ipx, ipx, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED,
                                    &indicatorSurface)))
        return false;
    body->SetContent(bodySurface.Get());
    indicator->SetContent(indicatorSurface.Get());
    // Both squares are even-sized, so this offset is whole and their centres coincide.
    indicator->SetOffsetX(static_cast<float>((px - ipx) / 2));
    indicator->SetOffsetY(static_cast<float>((px - ipx) / 2));
    indicatorTurn->SetCenterX(ipx / 2.0f);
    indicatorTurn->SetCenterY(ipx / 2.0f);
    scale->SetCenterX(px / 2.0f);
    scale->SetCenterY(px / 2.0f);
    bodyPx = px;
    indicatorPx = ipx;
    return true;
}

template <typename F>
bool Wheel::Impl::PaintSurface(IDCompositionSurface* surface, int px, F&& paint) {
    ComPtr<ID2D1DeviceContext> dc;
    POINT offset{};
    if (FAILED(surface->BeginDraw(nullptr, IID_PPV_ARGS(&dc), &offset))) return false;
    // DirectComposition surfaces live in pixels; drawing happens in DIPs. The scale is in the transform, not in the
    // context's DPI: Direct2D puts the baseline of text on whole units of the context, and unless those are
    // pixels, icons and labels are blurred by up to half a pixel at every scale but 100 %.
    const float k = 96.0f / dpi;
    const float size = px * k;
    dc->SetDpi(96, 96);
    dc->SetTransform(D2D1::Matrix3x2F::Scale(1 / k, 1 / k) *
                     D2D1::Matrix3x2F::Translation(static_cast<float>(offset.x), static_cast<float>(offset.y)));
    // The context may target a larger shared atlas: stay inside this surface's rectangle.
    dc->PushAxisAlignedClip(D2D1::RectF(0, 0, size, size), D2D1_ANTIALIAS_MODE_ALIASED);
    dc->Clear(D2D1::ColorF(0, 0, 0, 0));
    paint(dc.Get(), D2D1::Point2F(size / 2, size / 2));
    dc->PopAxisAlignedClip();
    return SUCCEEDED(surface->EndDraw());
}

bool Wheel::Impl::DrawOnce() {
    return PaintSurface(bodySurface.Get(), bodyPx,
                        [&](ID2D1DeviceContext* dc, D2D1_POINT_2F c) { painter.Paint(dc, c, State()); }) &&
           PaintSurface(indicatorSurface.Get(), indicatorPx,
                        [&](ID2D1DeviceContext* dc, D2D1_POINT_2F c) { painter.PaintPointer(dc, c, accent); });
}

void Wheel::Impl::Draw() {
    if (!bodySurface) return;
    if (DrawOnce()) return;
    // The device was lost (a driver update, a GPU reset): rebuild the chain and try once more.
    const int px = bodyPx;
    ReleaseDevice();
    if (CreateDevice() && EnsureSurfaces(px)) DrawOnce();
}

void Wheel::Impl::Animate(float fromOpacity, float toOpacity, float fromScale, float toScale, float seconds) {
    ComPtr<IDCompositionAnimation> opacity, grow;
    if (FAILED(dcomp->CreateAnimation(&opacity)) || FAILED(dcomp->CreateAnimation(&grow))) {
        fade->SetOpacity(toOpacity);
        return;
    }
    EaseOut(opacity.Get(), fromOpacity, toOpacity, seconds);
    EaseOut(grow.Get(), fromScale, toScale, seconds);
    fade->SetOpacity(opacity.Get());
    scale->SetScaleX(grow.Get());
    scale->SetScaleY(grow.Get());
}

void Wheel::Impl::FadeIndicator(float from, float to) {
    ComPtr<IDCompositionAnimation> a;
    if (FAILED(dcomp->CreateAnimation(&a))) {
        indicatorFade->SetOpacity(to);
        return;
    }
    EaseOut(a.Get(), from, to, kIndicatorSeconds);
    indicatorFade->SetOpacity(a.Get());
}

// Both return whether anything changed that needs a Commit.
bool Wheel::Impl::ShowIndicator(float angle) {
    bool changed = false;
    if (!indicatorShown) {
        indicatorTurn->SetAngle(angle);  // turn first, so it fades in already pointing the right way
        indicatorAngle = angle;
        FadeIndicator(0.0f, 1.0f);
        indicatorShown = true;
        return true;
    }
    if (AngleGap(angle, indicatorAngle) >= kIndicatorStepDegrees) {
        indicatorTurn->SetAngle(angle);
        indicatorAngle = angle;
        changed = true;
    }
    return changed;
}

bool Wheel::Impl::HideIndicator() {
    if (!indicatorShown) return false;
    FadeIndicator(1.0f, 0.0f);
    indicatorShown = false;
    return true;
}

void Wheel::Impl::Select(int s) {
    if (s == selected) return;
    selected = s;
    Draw();
    if (owner->onSelect) owner->onSelect(s);
}

// Turns the pointer's current position into the indicator and the selection.
void Wheel::Impl::FollowPointer() {
    const float dead = Px(kDeadZoneDips);
    if (keyHold) {
        const float dx = pointer.X() - keyHoldX, dy = pointer.Y() - keyHoldY;
        if (dx * dx + dy * dy < dead * dead) return;
        keyHold = false;
    }
    const int before = selected;
    bool changed;
    if (pointer.Distance() > dead) {
        source = Source::Mouse;
        changed = ShowIndicator(pointer.Angle());
        Select(SectorWithHysteresis(pointer.Angle(), static_cast<int>(items.size()), selected, kHysteresisDegrees));
    } else {
        changed = HideIndicator();
        if (source == Source::Mouse) Select(-1);
    }
    if (changed || selected != before) dcomp->Commit();
}

void Wheel::Impl::SetRawInput(bool on) {
    // Registered only while the wheel is open: when it is closed, nothing here reads the mouse.
    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;  // generic desktop
    rid.usUsage = 0x02;      // mouse
    rid.dwFlags = on ? RIDEV_INPUTSINK : RIDEV_REMOVE;
    rid.hwndTarget = on ? hwnd : nullptr;
    RegisterRawInputDevices(&rid, 1, sizeof(rid));
}

void Wheel::Impl::OnRawInput(HRAWINPUT h) {
    RAWINPUT ri;
    UINT size = sizeof(ri);
    if (GetRawInputData(h, RID_INPUT, &ri, &size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1)) return;
    if (ri.header.dwType != RIM_TYPEMOUSE) return;
    const RAWMOUSE& m = ri.data.mouse;

    if ((m.usButtonFlags & RI_MOUSE_WHEEL) && owner->onScroll) owner->onScroll(static_cast<short>(m.usButtonData));

    if (mouse == Mouse::Cursor) {
        // Raw input is only the cue that the mouse moved; where it points is where the cursor is.
        POINT c;
        GetCursorPos(&c);
        pointer.MoveTo(static_cast<float>(c.x - centerPx.x), static_cast<float>(c.y - centerPx.y));
    } else {
        // Pens and tablets report positions, which mean nothing while a game holds the cursor.
        if (m.usFlags & MOUSE_MOVE_ABSOLUTE) return;
        if (m.lLastX == 0 && m.lLastY == 0) return;
        pointer.MoveBy(m.lLastX * rawScale, m.lLastY * rawScale, Px(kLockedRadiusDips));
    }
    FollowPointer();
}

LRESULT CALLBACK Wheel::Impl::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_NCCREATE:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        break;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_SETCURSOR:
        // Over a game that hid the cursor, the wheel must not bring an arrow back.
        if (self && self->open && self->mouse == Mouse::Locked) {
            SetCursor(nullptr);
            return TRUE;
        }
        break;
    case WM_MOUSEWHEEL:
        return 0;  // counted from raw input, which sees it whichever window it was going to
    case WM_INPUT:
        if (self && self->open) self->OnRawInput(reinterpret_cast<HRAWINPUT>(lp));
        break;  // DefWindowProc still has to run for WM_INPUT
    case WM_TIMER:
        if (wp == kHideTimer) {
            KillTimer(hwnd, kHideTimer);
            if (self && !self->open) ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        break;
    case WM_SETTINGCHANGE:
    case WM_DWMCOLORIZATIONCOLORCHANGED:
        if (self) self->accent = self->CurrentAccent();
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

Wheel::Wheel() : impl_(std::make_unique<Impl>()) {
    impl_->owner = this;
}

Wheel::~Wheel() {
    if (impl_->open) impl_->SetRawInput(false);
    impl_->ReleaseDevice();
    if (impl_->hwnd) DestroyWindow(impl_->hwnd);
}

bool Wheel::Create(HINSTANCE instance, Renderer renderer) {
    Impl& w = *impl_;
    w.renderer = renderer;
    if (!w.CreateFactories()) return false;

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = Impl::Proc;
    wc.hInstance = instance;
    wc.lpszClassName = kClassName;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);
    w.hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                             kClassName, L"Wheel", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, &w);
    if (!w.hwnd || !w.CreateDevice()) return false;

    // Build the surfaces for the primary monitor and draw into them once while hidden, so the first
    // real open does not pay for creating them or for rasterizing the glyphs.
    UINT dx = 96, dy = 96;
    GetDpiForMonitor(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), MDT_EFFECTIVE_DPI, &dx, &dy);
    w.dpi = dx;
    if (w.EnsureSurfaces(SquarePx(Painter::kExtent, w.dpi))) {
        w.Draw();
        w.dcomp->Commit();
    }
    return true;
}

void Wheel::SetItems(std::vector<Item> items) {
    impl_->items = std::move(items);
    if (impl_->selected >= static_cast<int>(impl_->items.size())) impl_->selected = -1;
    if (impl_->open) {
        impl_->Draw();
        impl_->dcomp->Commit();
    }
}

void Wheel::SetCenter(Center center) {
    impl_->center = std::move(center);
    if (impl_->open) {
        impl_->Draw();
        impl_->dcomp->Commit();
    }
}

void Wheel::SetAccent(uint32_t rgb) {
    impl_->fixedAccent = impl_->accent = D2D1::ColorF(rgb);
    if (impl_->open) {
        impl_->Draw();
        impl_->dcomp->Commit();
    }
}

void Wheel::Open(POINT anchor) {
    Impl& w = *impl_;
    if (!w.hwnd) return;
    KillTimer(w.hwnd, kHideTimer);
    if (!w.d3d || w.d3d->GetDeviceRemovedReason() != S_OK) {
        w.ReleaseDevice();
        if (!w.CreateDevice()) return;
    }

    const HMONITOR monitor = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    UINT dx = 96, dy = 96;
    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dx, &dy);
    if (dx != w.dpi) {
        w.dpi = dx;
        w.bodySurface.Reset();  // the indicator's size depends on the DPI too, not only the body's
    }
    const int px = SquarePx(Painter::kExtent, w.dpi);
    if (!w.EnsureSurfaces(px)) return;

    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(monitor, &mi);
    const RECT& m = mi.rcMonitor;
    const int x = std::max<int>(m.left, std::min<int>(anchor.x - px / 2, m.right - px));
    const int y = std::max<int>(m.top, std::min<int>(anchor.y - px / 2, m.bottom - px));
    w.centerPx = POINT{x + px / 2, y + px / 2};

    // Which mouse model: the cursor itself while it is visible and free to move, raw movement while
    // a game has hidden it or pinned it inside its window. Hidden covers both ways of hiding it:
    // ShowCursor(FALSE) clears CURSOR_SHOWING, while SetCursor(NULL), which browsers and many games
    // use, leaves the flag set and the cursor handle empty.
    CURSORINFO ci{sizeof(ci)};
    GetCursorInfo(&ci);
    const bool hidden = !(ci.flags & CURSOR_SHOWING) || !ci.hCursor;
    RECT clip{};
    GetClipCursor(&clip);
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const bool pinned = clip.left > vx || clip.top > vy || clip.right < vx + GetSystemMetrics(SM_CXVIRTUALSCREEN) ||
                        clip.bottom < vy + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    w.mouse = hidden || pinned ? Impl::Mouse::Locked : Impl::Mouse::Cursor;
    if (w.mouse == Impl::Mouse::Cursor && (w.centerPx.x != anchor.x || w.centerPx.y != anchor.y)) {
        // A screen edge pushed the wheel away from the cursor. Left there, the cursor would already
        // point into a sector before the user had moved, so bring it to the centre.
        SetCursorPos(w.centerPx.x, w.centerPx.y);
    }
    int speed = 10;
    SystemParametersInfoW(SPI_GETMOUSESPEED, 0, &speed, 0);
    w.rawScale = PointerSpeedFactor(speed);

    w.pointer.MoveTo(0, 0);
    w.keyHold = false;
    w.selected = -1;
    w.source = Impl::Source::None;
    w.indicatorShown = false;
    w.indicatorFade->SetOpacity(0.0f);
    w.accent = w.CurrentAccent();
    w.Draw();
    w.Animate(0.0f, 1.0f, 0.9f, 1.0f, kOpenSeconds);
    w.dcomp->Commit();
    SetWindowPos(w.hwnd, HWND_TOPMOST, x, y, px, px, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    w.SetRawInput(true);
    w.open = true;
}

void Wheel::Steer(Direction d) {
    Impl& w = *impl_;
    if (!w.open) return;
    w.keyHold = true;
    w.keyHoldX = w.pointer.X();
    w.keyHoldY = w.pointer.Y();
    w.source = Impl::Source::Keys;
    w.HideIndicator();
    w.Select(SectorFromDirection(d, static_cast<int>(w.items.size())));
    w.dcomp->Commit();
}

void Wheel::Aim(float dx, float dy) {
    Impl& w = *impl_;
    if (!w.open) return;
    w.pointer.MoveTo(w.Px(dx), w.Px(dy));
    w.FollowPointer();
}

void Wheel::Close(bool commit) {
    Impl& w = *impl_;
    if (!w.open) return;
    w.open = false;
    w.SetRawInput(false);
    const int chosen = w.selected;
    w.Animate(1.0f, 0.0f, 1.0f, 0.96f, kCloseSeconds);
    w.dcomp->Commit();
    SetTimer(w.hwnd, kHideTimer, static_cast<UINT>(kCloseSeconds * 1000) + 20, nullptr);
    if (commit && chosen >= 0 && onCommit) onCommit(chosen);
}

bool Wheel::IsOpen() const {
    return impl_->open;
}

int Wheel::Selected() const {
    return impl_->selected;
}

bool Wheel::MouseLocked() const {
    return impl_->mouse == Impl::Mouse::Locked;
}

bool Wheel::RenderPng(const std::wstring& path, UINT dpi, int selected, float aim, bool backdrop,
                      std::wstring* error) {
    Impl& w = *impl_;
    auto fail = [&](const wchar_t* what, HRESULT hr) {
        if (error) *error = HrText(what, hr);
        return false;
    };
    if (!w.factory) return fail(L"Create", E_UNEXPECTED);

    ComPtr<IWICImagingFactory> wic;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    if (FAILED(hr)) return fail(L"CoCreateInstance(WICImagingFactory)", hr);

    const int px = SquarePx(Painter::kExtent, dpi);
    ComPtr<IWICBitmap> bitmap;
    hr = wic->CreateBitmap(px, px, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap);
    if (FAILED(hr)) return fail(L"CreateBitmap", hr);

    const auto props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        static_cast<float>(dpi), static_cast<float>(dpi));
    ComPtr<ID2D1RenderTarget> rt;
    hr = w.factory->CreateWicBitmapRenderTarget(bitmap.Get(), props, &rt);
    if (FAILED(hr)) return fail(L"CreateWicBitmapRenderTarget", hr);

    const float half = px * 96.0f / dpi / 2;
    const D2D1_POINT_2F c = D2D1::Point2F(half, half);
    PaintState state = w.State();
    state.selected = selected;
    rt->BeginDraw();
    rt->Clear(backdrop ? D2D1::ColorF(0.32f, 0.36f, 0.42f, 1.0f) : D2D1::ColorF(0, 0, 0, 0));
    w.painter.Paint(rt.Get(), c, state);
    if (aim >= 0) {
        // The same turn the live window gives the indicator with its rotate transform.
        rt->SetTransform(D2D1::Matrix3x2F::Rotation(aim, c));
        w.painter.PaintPointer(rt.Get(), c, w.accent);
        rt->SetTransform(D2D1::Matrix3x2F::Identity());
    }
    hr = rt->EndDraw();
    if (FAILED(hr)) return fail(L"EndDraw", hr);

    // PNG stores straight alpha; the bitmap holds premultiplied.
    ComPtr<IWICFormatConverter> straight;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(hr = wic->CreateFormatConverter(&straight)) ||
        FAILED(hr = straight->Initialize(bitmap.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr,
                                         0.0, WICBitmapPaletteTypeCustom)) ||
        FAILED(hr = wic->CreateStream(&stream)) ||
        FAILED(hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) ||
        FAILED(hr = wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(hr = encoder->CreateNewFrame(&frame, nullptr)) || FAILED(hr = frame->Initialize(nullptr)) ||
        FAILED(hr = frame->SetSize(px, px)) || FAILED(hr = frame->SetPixelFormat(&format)) ||
        FAILED(hr = frame->WriteSource(straight.Get(), nullptr)) || FAILED(hr = frame->Commit()) ||
        FAILED(hr = encoder->Commit()))
        return fail(L"Writing the PNG", hr);
    return true;
}

}  // namespace wheel
