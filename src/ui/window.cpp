#include "ui/window.h"

#include <dwmapi.h>
#include <shellscalingapi.h>
#include <windowsx.h>

#include <mutex>
#include <thread>

#include "core/log.h"
#include "ui/canvas.h"

namespace mixbar::ui {

namespace {

constexpr wchar_t kClassName[] = L"Mixbar.Ui";
constexpr UINT kMsgUpdate = WM_APP + 1;  // the scene changed outside of input
constexpr UINT kMsgFrame = WM_APP + 2;   // DWM has begun a new frame
constexpr UINT_PTR kTimer = 1;

// A mouse reports up to a thousand moves a second. The first is drawn at once, and then no more often
// than this; what comes in between is drawn with DWM's next frame. Commits that DWM has not taken yet pile
// up, each with buffers of its own.
constexpr double kShortestUpdate = 0.004;

constexpr int kFillPx = 4;  // a layer of one colour is this many pixels, stretched

// Surfaces grow in steps of this many pixels once a layer has been resized, so that dragging the edge of
// a panel does not make a new one for each pixel.
constexpr int kSurfaceStep = 128;

// Tells windows when DWM begins a frame, for as long as any of them asks. The thread that waits for DWM
// exists only then.
class FrameClock {
public:
    void Set(HWND window, bool on) {
        std::lock_guard<std::mutex> hold(lock_);
        std::erase_if(windows_, [&](const Entry& e) { return e.window == window; });
        if (!on) return;
        windows_.push_back({window, false});
        if (running_) return;
        running_ = true;
        std::thread([this] { Run(); }).detach();
    }

    // The window has dealt with the last frame it was told about. Until then it is not told again: a slow
    // window drops frames instead of queueing them.
    void Done(HWND window) {
        std::lock_guard<std::mutex> hold(lock_);
        for (Entry& e : windows_)
            if (e.window == window) e.told = false;
    }

private:
    struct Entry {
        HWND window;
        bool told;
    };

    void Run() {
        for (;;) {
            LARGE_INTEGER before, after, frequency;
            QueryPerformanceCounter(&before);
            const HRESULT hr = DwmFlush();
            QueryPerformanceCounter(&after);
            QueryPerformanceFrequency(&frequency);
            // It can return without waiting (no monitor, a remote session being set up). Never spin.
            if (FAILED(hr) || (after.QuadPart - before.QuadPart) * 2000 < frequency.QuadPart) Sleep(8);
            std::lock_guard<std::mutex> hold(lock_);
            if (windows_.empty()) {
                running_ = false;
                return;
            }
            for (Entry& e : windows_)
                if (!e.told) e.told = PostMessageW(e.window, kMsgFrame, 0, 0) != FALSE;
        }
    }

    std::mutex lock_;
    std::vector<Entry> windows_;
    bool running_ = false;
};

// Never destroyed: its thread may be in its last wait when the process ends.
FrameClock& Clock() {
    static FrameClock* clock = new FrameClock;
    return *clock;
}

HCURSOR SystemCursor(Cursor c) {
    const wchar_t* id = IDC_ARROW;
    switch (c) {
    case Cursor::Arrow: id = IDC_ARROW; break;
    case Cursor::Hand: id = IDC_HAND; break;
    case Cursor::Move: id = IDC_SIZEALL; break;
    case Cursor::SizeWE: id = IDC_SIZEWE; break;
    case Cursor::SizeNS: id = IDC_SIZENS; break;
    case Cursor::SizeNWSE: id = IDC_SIZENWSE; break;
    case Cursor::SizeNESW: id = IDC_SIZENESW; break;
    }
    return LoadCursorW(nullptr, id);
}

int RoundUp(int v, int step) { return (v + step - 1) / step * step; }

// How many windows are on screen with each device, to know when one is resting.
std::map<Device*, int> g_shown;

}  // namespace

float MonitorScale(HMONITOR monitor) {
    UINT x = 96, y = 96;
    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &x, &y);
    return x / 96.0f;
}

struct Window::Impl : std::enable_shared_from_this<Impl> {
    Window* owner = nullptr;  // null once that is gone
    HWND hwnd = nullptr;
    WindowOptions options;
    Scene scene;
    RECT bounds{};
    bool shown = false;

    // ---- when to draw
    int busy = 0;          // inside a message: changes are looked at when it is done
    bool stale = false;    // something may need drawing
    bool posted = false;   // kMsgUpdate is on its way
    bool ticking = false;  // the clock has us
    bool tracking = false;  // WM_MOUSELEAVE will come
    double timerAt = -1;   // when the system timer goes off; negative for none
    double drawn = -1;     // when we last committed

    // ---- what DWM has of the scene
    struct Node {
        uint64_t layer = 0;
        ComPtr<IDCompositionVisual2> visual;
        ComPtr<IDCompositionEffectGroup> effect;
        ComPtr<IDCompositionScaleTransform> grow;
        ComPtr<IDCompositionSurface> surface;
        SIZE capacity{}, used{};  // the surface's size, and how much of it the layer needs
        int outset = 0;
        float scale = 0;
        unsigned x = 0, y = 0, opacity = 0, factor = 0, origin = 0;  // revisions
    };
    std::shared_ptr<Device> device;
    unsigned generation = 0;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual2> root;
    std::vector<Node> nodes;  // back to front, as they are under `root`

    void Changed();
    void Settle();
    void ArmTimer();
    bool Update();
    bool Rebuild();
    bool Commit();
    bool SyncNodes(bool* changed);
    bool DrawLayer(Node& n, Layer& layer, bool* changed);
    bool DrawFill(Node& n, Layer& layer, bool* changed);
    bool Place(Node& n, Layer& layer);
    void Release(bool everything);
    void InvalidateAll();
    void Close();
    void ApplyMouseThrough();
    Point ToDips(LPARAM lp) const { return {GET_X_LPARAM(lp) / scene.Scale(), GET_Y_LPARAM(lp) / scene.Scale()}; }

    bool Handle(UINT msg, WPARAM wp, LPARAM lp, LRESULT* result);
    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
};

// ---- when to draw

void Window::Impl::Changed() {
    stale = true;
    if (busy || posted || !hwnd) return;
    posted = PostMessageW(hwnd, kMsgUpdate, 0, 0) != FALSE;
}

void Window::Impl::ArmTimer() {
    const double wait = scene.NextTimer();
    if (wait < 0) {
        if (timerAt >= 0) KillTimer(hwnd, kTimer);
        timerAt = -1;
        return;
    }
    const double at = scene.Now() + wait;
    if (timerAt >= 0 && std::fabs(at - timerAt) < 0.001) return;
    // Nor is one set again that is due. It would be put off with every message: no timer takes less than 10 ms, and
    // while something moves there is a frame every 6 on a fast display.
    if (timerAt >= 0 && wait <= 0 && timerAt <= at) return;
    SetTimer(hwnd, kTimer, static_cast<UINT>(std::ceil(wait * 1000)), nullptr);
    timerAt = at;
}

// After anything that may have changed the scene: draws, or sees to it that drawing follows.
void Window::Impl::Settle() {
    if (!hwnd) return;
    ArmTimer();
    if (shown && stale && scene.Now() - drawn >= kShortestUpdate) Update();
    const bool tick = shown && (stale || scene.WantsFrame());
    if (tick != ticking) Clock().Set(hwnd, tick);
    ticking = tick;
}

bool Window::Impl::Update() {
    if (!hwnd) return false;
    ++busy;
    if (!device) {
        device = Device::Get(options.renderer);
        device->Watch(this, [this] {
            InvalidateAll();
            Changed();
        });
    }
    // Something new under the pointer may light up, and that may change the layout once more.
    for (int i = 0; i == 0 || (stale && i < 3); ++i) {
        stale = false;
        scene.Layout();
    }
    stale = false;
    bool ok = false;
    // Twice: if the device is lost while drawing, everything is made again and drawn again.
    for (int attempt = 0; attempt < 2 && !ok; ++attempt) {
        if (!device->Ready()) break;
        if (generation != device->Generation() && !Rebuild()) break;
        ok = Commit();
        if (!ok) device->Lose();
    }
    if (!ok) Log(L"ui: a window could not be drawn");
    drawn = scene.Now();
    --busy;
    return ok;
}

void Window::Impl::InvalidateAll() {
    for (auto& layer : scene.Layers()) layer->InvalidateAll();
}

// ---- composition

bool Window::Impl::Rebuild() {
    Release(true);
    IDCompositionDesktopDevice* dcomp = device->Compositor();
    if (FAILED(dcomp->CreateTargetForHwnd(hwnd, TRUE, &target)) || FAILED(dcomp->CreateVisual(&root))) return false;
    // While a layer is between pixels or between sizes. At rest everything is on whole pixels.
    root->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR);
    root->SetBorderMode(DCOMPOSITION_BORDER_MODE_SOFT);
    target->SetRoot(root.Get());
    generation = device->Generation();
    return true;
}

void Window::Impl::Release(bool everything) {
    if (root) root->RemoveAllVisuals();
    nodes.clear();
    if (!everything) return;
    root.Reset();
    target.Reset();
    generation = 0;
}

// Brings DWM's copy up to date with the scene. False: the device did not take it.
bool Window::Impl::Commit() {
    bool changed = false;
    if (!SyncNodes(&changed)) return false;
    for (size_t i = 0; i < nodes.size(); ++i) {
        Layer& layer = *scene.Layers()[i];
        if (!(layer.Fill() ? DrawFill(nodes[i], layer, &changed) : DrawLayer(nodes[i], layer, &changed))) return false;
        if (Place(nodes[i], layer)) changed = true;
    }
    return !changed || SUCCEEDED(device->Compositor()->Commit());
}

// One node for each layer, in the same order.
bool Window::Impl::SyncNodes(bool* changed) {
    const auto& layers = scene.Layers();
    bool same = layers.size() == nodes.size();
    for (size_t i = 0; same && i < nodes.size(); ++i) same = nodes[i].layer == layers[i]->Id();
    if (same) return true;

    std::vector<Node> next;
    for (const auto& layer : layers) {
        Node n;
        for (Node& old : nodes)
            if (old.layer == layer->Id()) n = std::move(old);
        if (!n.visual) {
            IDCompositionDesktopDevice* dcomp = device->Compositor();
            if (FAILED(dcomp->CreateVisual(&n.visual)) || FAILED(dcomp->CreateEffectGroup(&n.effect)) ||
                FAILED(dcomp->CreateScaleTransform(&n.grow)))
                return false;
            n.layer = layer->Id();
            n.visual->SetEffect(n.effect.Get());
            if (!layer->Fill()) n.visual->SetTransform(n.grow.Get());
        }
        next.push_back(std::move(n));
    }
    root->RemoveAllVisuals();
    nodes = std::move(next);
    // Each above the one before it. With no reference visual, insertAbove reads the other way round from
    // what its name suggests.
    for (size_t i = 0; i < nodes.size(); ++i)
        root->AddVisual(nodes[i].visual.Get(), i ? TRUE : FALSE, i ? nodes[i - 1].visual.Get() : nullptr);
    *changed = true;
    return true;
}

bool Window::Impl::DrawLayer(Node& n, Layer& layer, bool* changed) {
    const float scale = scene.Scale();
    const int outset = static_cast<int>(std::ceil(layer.Outset() * scale));
    const SIZE need{std::lround(layer.Bounds().w * scale) + 2 * outset, std::lround(layer.Bounds().h * scale) + 2 * outset};
    if (layer.Bounds().Empty()) {
        if (n.surface) n.visual->SetContent(nullptr), *changed = true;
        n.surface.Reset();
        n.used = n.capacity = {};
        layer.ClearDirty();
        return true;
    }

    bool all = false;
    const bool fits = need.cx <= n.capacity.cx && need.cy <= n.capacity.cy;
    const bool wasteful = n.capacity.cx > need.cx + 4 * kSurfaceStep || n.capacity.cy > need.cy + 4 * kSurfaceStep;
    if (!n.surface || !fits || wasteful) {
        const bool resized = n.surface != nullptr;
        n.capacity = resized ? SIZE{RoundUp(need.cx, kSurfaceStep), RoundUp(need.cy, kSurfaceStep)} : need;
        n.surface.Reset();
        if (FAILED(device->Compositor()->CreateSurface(n.capacity.cx, n.capacity.cy, DXGI_FORMAT_B8G8R8A8_UNORM,
                                                       DXGI_ALPHA_MODE_PREMULTIPLIED, &n.surface)))
            return false;
        n.visual->SetContent(n.surface.Get());
        all = true;
    }
    // Another size, outset or scale: nothing is where it was, and what is no longer used has to be cleared.
    all = all || n.used.cx != need.cx || n.used.cy != need.cy || n.outset != outset || n.scale != scale;
    n.used = need;
    if (n.outset != outset || n.scale != scale) n.x = n.y = n.origin = 0;  // placed by these as well
    n.outset = outset;
    n.scale = scale;

    std::vector<RECT> areas;
    if (all) areas.push_back({0, 0, n.capacity.cx, n.capacity.cy});
    else
        for (const Rect& r : layer.Dirty().Rects()) {
            // Whole pixels, outwards. A hair of tolerance, or an edge that is on a pixel takes the next one too.
            RECT px{static_cast<LONG>(std::floor(r.x * scale + 0.01f)) + outset,
                    static_cast<LONG>(std::floor(r.y * scale + 0.01f)) + outset,
                    static_cast<LONG>(std::ceil(r.Right() * scale - 0.01f)) + outset,
                    static_cast<LONG>(std::ceil(r.Bottom() * scale - 0.01f)) + outset};
            const RECT whole{0, 0, need.cx, need.cy};
            if (IntersectRect(&px, &px, &whole)) areas.push_back(px);
        }
    layer.ClearDirty();

    for (const RECT& area : areas) {
        ComPtr<ID2D1DeviceContext> dc;
        POINT at{};
        if (FAILED(n.surface->BeginDraw(&area, IID_PPV_ARGS(&dc), &at))) return false;
        {
            // `at` is where the area's corner is on the target, which may be a larger one shared with others.
            Canvas canvas(dc.Get(), *device, scale,
                          {static_cast<float>(at.x - area.left + outset), static_cast<float>(at.y - area.top + outset)});
            const Rect clip{(area.left - outset) / scale, (area.top - outset) / scale, (area.right - area.left) / scale,
                            (area.bottom - area.top) / scale};
            canvas.PushClip(clip);
            dc->Clear(D2D1::ColorF(0, 0, 0, 0));
            layer.Paint(canvas, clip);
            canvas.PopClip();
        }
        if (FAILED(n.surface->EndDraw())) return false;
        *changed = true;
    }
    return true;
}

bool Window::Impl::DrawFill(Node& n, Layer& layer, bool* changed) {
    const float scale = scene.Scale();
    const bool again = !layer.Dirty().Empty() || n.scale != scale;
    layer.ClearDirty();
    if (n.surface && !again) return true;
    if (!n.surface) {
        if (FAILED(device->Compositor()->CreateSurface(kFillPx, kFillPx, DXGI_FORMAT_B8G8R8A8_UNORM,
                                                       DXGI_ALPHA_MODE_PREMULTIPLIED, &n.surface)))
            return false;
        n.visual->SetContent(n.surface.Get());
        n.visual->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        n.visual->SetBorderMode(DCOMPOSITION_BORDER_MODE_HARD);
    }
    if (n.scale != scale) n.x = n.y = 0;
    n.scale = scale;
    n.outset = 0;
    ComPtr<ID2D1DeviceContext> dc;
    POINT at{};
    if (FAILED(n.surface->BeginDraw(nullptr, IID_PPV_ARGS(&dc), &at))) return false;
    const Color c = *layer.Fill();
    dc->SetDpi(96, 96);
    dc->SetTransform(D2D1::Matrix3x2F::Translation(static_cast<float>(at.x), static_cast<float>(at.y)));
    dc->PushAxisAlignedClip(D2D1::RectF(0, 0, kFillPx, kFillPx), D2D1_ANTIALIAS_MODE_ALIASED);
    dc->Clear(D2D1::ColorF(c.r, c.g, c.b, c.a));
    dc->PopAxisAlignedClip();
    if (FAILED(n.surface->EndDraw())) return false;
    n.visual->SetTransform(D2D1::Matrix3x2F::Scale(layer.Bounds().w * scale / kFillPx, layer.Bounds().h * scale / kFillPx));
    *changed = true;
    return true;
}

// Position, opacity and scale: handed to DWM as they are, or as a curve that it runs by itself.
bool Window::Impl::Place(Node& n, Layer& layer) {
    const double now = scene.Now();
    const float scale = scene.Scale();
    bool changed = false;
    const auto apply = [&](const Transition& t, unsigned& revision, float factor, float offset, const auto& set) {
        if (revision == t.Revision()) return;
        revision = t.Revision();
        changed = true;
        const Cubic c = t.Rest(now);
        ComPtr<IDCompositionAnimation> a;
        if (c.seconds <= 0 || FAILED(device->Compositor()->CreateAnimation(&a))) {
            set(t.Target() * factor + offset);
            return;
        }
        a->AddCubic(0, c.c0 * factor + offset, c.c1 * factor, c.c2 * factor, c.c3 * factor);
        a->End(c.seconds, t.Target() * factor + offset);
        set(a.Get());
    };
    const float outset = static_cast<float>(n.outset);
    apply(layer.X(), n.x, scale, -outset, [&](auto v) { n.visual->SetOffsetX(v); });
    apply(layer.Y(), n.y, scale, -outset, [&](auto v) { n.visual->SetOffsetY(v); });
    apply(layer.Opacity(), n.opacity, 1, 0, [&](auto v) { n.effect->SetOpacity(v); });
    if (layer.Fill()) return changed;
    apply(layer.ScaleFactor(), n.factor, 1, 0, [&](auto v) {
        n.grow->SetScaleX(v);
        n.grow->SetScaleY(v);
    });
    if (n.origin != layer.ScaleOriginRevision()) {
        n.origin = layer.ScaleOriginRevision();
        n.grow->SetCenterX(layer.ScaleOrigin().x * scale + outset);
        n.grow->SetCenterY(layer.ScaleOrigin().y * scale + outset);
        changed = true;
    }
    return changed;
}

// ---- the window

bool Window::Impl::Handle(UINT msg, WPARAM wp, LPARAM lp, LRESULT* result) {
    *result = 0;
    switch (msg) {
    case WM_MOUSEACTIVATE:
        if (options.activates && GetForegroundWindow() != hwnd && owner) Call(owner->onActivating);
        *result = options.activates ? MA_ACTIVATE : MA_NOACTIVATE;
        return true;
    case WM_KEYDOWN:
        if (owner) Call(owner->onKey, static_cast<UINT>(wp));
        return true;
    case WM_CLOSE:
        if (owner) Call(owner->onCloseAsked);
        return true;
    case WM_NCHITTEST: {
        if (!options.standalone || !owner || !owner->captionAt) return false;
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &p);
        if (!owner->captionAt({p.x / scene.Scale(), p.y / scene.Scale()})) return false;
        *result = HTCAPTION;  // Windows moves it, as it moves any window by its title bar
        return true;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) != HTCLIENT) return false;
        SetCursor(SystemCursor(scene.CurrentCursor()));
        *result = TRUE;
        return true;
    case WM_MOUSEMOVE:
        if (!tracking) {
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
            tracking = TrackMouseEvent(&t) != FALSE;
        }
        scene.PointerMove(ToDips(lp));
        return true;
    case WM_MOUSELEAVE:
        tracking = false;
        scene.PointerLeave();
        return true;
    case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        scene.PointerDown(ToDips(lp));
        return true;
    case WM_LBUTTONUP:
        // The scene first: to it, losing the capture before the release is a drag broken off.
        scene.PointerUp(ToDips(lp));
        if (GetCapture() == hwnd) ReleaseCapture();
        return true;
    case WM_CAPTURECHANGED:
        if (reinterpret_cast<HWND>(lp) != hwnd) scene.PointerLost();
        return true;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &p);
        // The second wheel counts to the right; the first counts upwards, which with Shift is to the left.
        const bool second = msg == WM_MOUSEHWHEEL;
        const float notches = GET_WHEEL_DELTA_WPARAM(wp) / static_cast<float>(WHEEL_DELTA) * (second ? -1 : 1);
        scene.PointerWheel({p.x / scene.Scale(), p.y / scene.Scale()}, notches,
                           second || (GET_KEYSTATE_WPARAM(wp) & MK_SHIFT));
        return true;
    }
    case WM_TIMER:
        if (wp != kTimer) return false;
        KillTimer(hwnd, kTimer);
        timerAt = -1;
        scene.RunTimers();
        return true;
    case kMsgUpdate:
        posted = false;
        return true;  // Settle does the rest
    case kMsgFrame:
        if (ticking) {
            scene.Frame();
            drawn = -1;  // DWM has taken the last one: draw now
        }
        if (hwnd) Clock().Done(hwnd);
        return true;
    case WM_DPICHANGED: {
        const float scale = LOWORD(wp) / 96.0f;
        scene.Resize({(bounds.right - bounds.left) / scale, (bounds.bottom - bounds.top) / scale}, scale);
        if (owner) Call(owner->onMonitorsChanged);
        return true;
    }
    case WM_DISPLAYCHANGE:
        if (owner) Call(owner->onMonitorsChanged);
        return true;
    case WM_SETTINGCHANGE:
    case WM_DWMCOLORIZATIONCOLORCHANGED:
        if (theme::Refresh()) InvalidateAll();
        if (msg == WM_SETTINGCHANGE && wp == SPI_SETWORKAREA && owner) Call(owner->onMonitorsChanged);
        return true;
    }
    return false;
}

LRESULT CALLBACK Window::Impl::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
    auto* raw = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!raw || !raw->hwnd) return DefWindowProcW(hwnd, msg, wp, lp);
    // Held until the message is done: what it runs may destroy the Window.
    const std::shared_ptr<Impl> self = raw->shared_from_this();
    LRESULT result = 0;
    ++self->busy;
    const bool handled = self->Handle(msg, wp, lp, &result);
    if (--self->busy == 0 && (handled || self->stale)) self->Settle();
    return handled ? result : DefWindowProcW(hwnd, msg, wp, lp);
}

void Window::Impl::ApplyMouseThrough() {
    // To other programs' windows the mouse goes through only with both of these, and a layered window is
    // not shown before it has been told how opaque it is.
    constexpr LONG_PTR kThrough = WS_EX_LAYERED | WS_EX_TRANSPARENT;
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, options.mouseThrough ? style | kThrough : style & ~kThrough);
    if (options.mouseThrough) SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
}

void Window::Impl::Close() {
    owner = nullptr;
    const HWND h = std::exchange(hwnd, nullptr);
    scene.onChanged = nullptr;
    if (ticking && h) Clock().Set(h, false);
    ticking = false;
    if (device) {
        device->Watch(this, nullptr);
        if (shown && --g_shown[device.get()] == 0) g_shown.erase(device.get());
    }
    shown = false;
    Release(true);
    device.reset();
    if (h) DestroyWindow(h);
}

Window::Window() : impl_(std::make_shared<Impl>()) {
    impl_->owner = this;
}

Window::~Window() {
    impl_->Close();
}

bool Window::Create(const WindowOptions& options) {
    Impl& w = *impl_;
    if (w.hwnd) return true;
    w.options = options;
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = Impl::Proc;
    wc.hInstance = instance;
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);  // fails from the second window on, and that is fine
    if (options.standalone) w.options.activates = true;
    const DWORD ex = WS_EX_NOREDIRECTIONBITMAP | (options.standalone ? WS_EX_APPWINDOW
                                                                      : WS_EX_TOPMOST | WS_EX_TOOLWINDOW |
                                                                            (options.activates ? 0 : WS_EX_NOACTIVATE));
    // The system menu and the minimise box give it what the taskbar offers any window: minimise, restore, close.
    const DWORD style = WS_POPUP | (options.standalone ? WS_SYSMENU | WS_MINIMIZEBOX : 0);
    w.hwnd = CreateWindowExW(ex, kClassName, options.title, style, 0, 0, 0, 0, nullptr, nullptr, instance, &w);
    if (!w.hwnd) {
        Log(L"ui: no window (%u)", GetLastError());
        return false;
    }
    if (options.mouseThrough) w.ApplyMouseThrough();
    const RECT& b = w.bounds;  // set before there was a window
    if (!IsRectEmpty(&b)) SetWindowPos(w.hwnd, nullptr, b.left, b.top, b.right - b.left, b.bottom - b.top, SWP_NOACTIVATE | SWP_NOZORDER);
    w.scene.onChanged = [&w] { w.Changed(); };
    if (w.stale) w.Changed();
    return true;
}

HWND Window::Handle() const {
    return impl_->hwnd;
}

Scene& Window::GetScene() const {
    return impl_->scene;
}

void Window::SetBounds(const RECT& bounds, float scale) {
    Impl& w = *impl_;
    if (scale <= 0) scale = MonitorScale(MonitorFromRect(&bounds, MONITOR_DEFAULTTONEAREST));
    const int cx = bounds.right - bounds.left, cy = bounds.bottom - bounds.top;
    w.bounds = bounds;
    w.scene.Resize({cx / scale, cy / scale}, scale);
    // Compared with where it is, not with where it was put: Windows moves windows when the monitors change.
    RECT now{};
    if (w.hwnd && (!GetWindowRect(w.hwnd, &now) || !EqualRect(&bounds, &now)))
        SetWindowPos(w.hwnd, nullptr, bounds.left, bounds.top, cx, cy, SWP_NOACTIVATE | SWP_NOZORDER);
}

void Window::Prepare() {
    impl_->Update();
}

void Window::Show() {
    Impl& w = *impl_;
    if (!w.hwnd) return;
    // Colours may have changed while there was no window to be told. Everything is drawn now anyway.
    if (!w.shown && theme::Refresh()) w.InvalidateAll();
    const bool ok = w.Update();
    if (!w.shown && w.device) ++g_shown[w.device.get()];
    w.shown = w.device != nullptr;
    if (ok)
        SetWindowPos(w.hwnd, w.options.standalone ? HWND_TOP : HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | (w.options.activates ? 0 : SWP_NOACTIVATE));
    w.Settle();
}

void Window::Hide(bool keep) {
    Impl& w = *impl_;
    if (!w.shown) return;
    w.shown = false;
    ShowWindow(w.hwnd, SW_HIDE);
    if (GetCapture() == w.hwnd) ReleaseCapture();
    w.tracking = false;
    w.scene.PointerLeave();
    const bool last = --g_shown[w.device.get()] == 0;
    if (last) g_shown.erase(w.device.get());
    if (!keep) {
        w.Release(w.options.renderer == Renderer::Hardware);
        if (IDCompositionDesktopDevice* dcomp = w.device->Compositor()) dcomp->Commit();
        if (w.options.renderer == Renderer::Hardware) {
            // The last one out takes the GPU's driver and its memory with it.
            w.device->Watch(&w, nullptr);
            w.device.reset();
        } else if (last) {
            w.device->Trim();
        }
    }
    w.Settle();
}

bool Window::Shown() const {
    return impl_->shown;
}

void Window::SetMouseThrough(bool through) {
    Impl& w = *impl_;
    if (through == w.options.mouseThrough) return;
    w.options.mouseThrough = through;
    if (w.hwnd) w.ApplyMouseThrough();
}

}  // namespace mixbar::ui
