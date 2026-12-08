#include "screens.h"

#include <windows.h>

#include <cmath>
#include <utility>
#include <vector>

#include "fake_sessions.h"
#include "overlay/desk.h"
#include "ui/offscreen.h"
#include "widgets/host.h"
#include "widgets/panel.h"
#include "widgets/waveform.h"

using namespace mixbar;
using namespace mixbar::widgets;
using ui::Point;
using ui::Rect;

namespace {

// Everybody listens to the same sound, and the time stands still.
struct OneEar : Ear {
    explicit OneEar(std::shared_ptr<const audio::Ring> sound) : ring(std::move(sound)) { state.kind = audio::CaptureState::Kind::Recording; }
    const audio::CaptureState& State() const override { return state; }
    std::shared_ptr<const audio::Ring> Sound() const override { return ring; }
    const std::shared_ptr<const audio::Ring> ring;
    audio::CaptureState state;
};

// A screen with the overlay and the windows of the widgets, a hand, and a clock.
struct Screen {
    struct Window : Float {
        explicit Window(Screen& on) : on(on) {
            scene.clock = [&on] { return on.time; };
            on.windows.push_back(this);
        }
        ~Window() override { std::erase(on.windows, this); }
        ui::Scene& GetScene() override { return scene; }
        void SetBounds(const RECT& pixels, float scale) override {
            at = {pixels.left / scale, pixels.top / scale};
            scene.Resize({(pixels.right - pixels.left) / scale, (pixels.bottom - pixels.top) / scale}, scale);
        }
        void SetHiddenFromCapture(bool) override {}
        void Show() override { shown = true; }
        void Hide() override { shown = false; }
        bool Shown() const override { return shown; }
        Screen& on;
        ui::Scene scene;
        Point at;
        bool shown = false;
    };
    struct NothingFullScreen : FullScreen {
        bool Fills(const Monitor&) override { return false; }
    };

    const overlay::Screen screen;
    double time = 1;
    Store settings, state;
    FakeNotices notices;
    FakeShell shell;
    Services services{settings, state, notices, shell};
    WidgetTypes types;
    std::vector<Window*> windows;
    std::unique_ptr<Host> host;
    Panels panels;
    ui::Scene scene;
    std::unique_ptr<overlay::Desk> desk;

    Screen(const overlay::Screen& s, const std::shared_ptr<const audio::Ring>& sound, audio::Ticks now) : screen(s) {
        types.Add(MakeWaveform(std::make_shared<FakeSessions>(),
                               {[sound](const audio::CaptureSource&, std::function<void()>) { return std::make_unique<OneEar>(sound); }, [now] { return now; }}));
        host = std::make_unique<Host>(state, types, Outside{
            .open = [this] { return std::make_unique<Window>(*this); },
            .monitors = [this] { return Monitors{{0, 0, screen.width, screen.height, screen.dpi}}; },
            .work = [](const Monitor& m) { return Rect{0, 0, m.Room().w, m.Room().h - 48}; },
            .watch = [](std::function<void()>) { return std::make_unique<NothingFullScreen>(); }});
        panels.Add(MakeWidgetsPanel(services, *host));
        scene.clock = [this] { return time; };
        scene.Resize(screen.InDips(), screen.Scale());
        desk = std::make_unique<overlay::Desk>(scene, state, panels);
        desk->SetGuests(host.get());
        host->Start();
        desk->Open(*panels.All()[0]);
        desk->Show(screen);
        Wait(0.5);
    }
    ~Screen() { host->Stop(); }

    void Wait(double seconds) {
        for (const double end = time + seconds; time < end;) {
            time += 0.01;
            Step(scene);
            for (Window* w : std::vector(windows)) Step(w->scene);
        }
    }
    void Step(ui::Scene& s) {
        s.RunTimers();
        if (s.WantsFrame()) s.Frame();
        s.Layout();
    }
    void Carry(Point from, Point to, bool drop) {
        time += 1;
        scene.PointerMove(from);
        scene.PointerDown(from);
        for (int i = 1; i <= 50; ++i) {
            Wait(0.01);
            scene.PointerMove({from.x + (to.x - from.x) * i / 50, from.y + (to.y - from.y) * i / 50});
        }
        Wait(0.2);
        if (drop) scene.PointerUp(to);
        Wait(0.4);
    }
    // The middle of the widget that was added last.
    Point Last() const {
        Rect r;
        for (const auto& layer : scene.Layers())
            if (dynamic_cast<WidgetFrame*>(&layer->Root())) r = layer->Bounds();
        return r.Center();
    }
    template <class T>
    T* Find() const {
        for (const auto& layer : scene.Layers())
            if (auto* t = dynamic_cast<T*>(&layer->Root())) return t;
        return nullptr;
    }
    bool Save(const std::wstring& path) {
        ui::Offscreen out(screen.InDips(), screen.Scale());
        if (!out.Ok()) return false;
        out.Backdrop();
        for (Window* w : windows)
            if (w->shown) out.Draw(w->scene, w->at);
        out.Draw(scene, {0, 0});
        return out.Save(path);
    }
};

}  // namespace

bool DrawScreens(const std::wstring& folder, const std::shared_ptr<const audio::Ring>& sound, audio::Ticks now) {
    bool good = true;
    for (const overlay::Screen& kind : {overlay::Screen{1920, 1080, 96}, {2560, 1440, 144}, {3840, 2160, 192}}) {
        const std::wstring name = L"-" + std::to_wstring(kind.dpi) + L".png";
        const ui::Size size = kind.InDips();
        Screen s(kind, sound, now);
        // On the light half of the backdrop and on the dark one, one of them with a background.
        s.host->Add(*s.types.All()[0]);
        s.Wait(0.5);
        json::Value other = s.types.All()[0]->Complete(json::Value::Object());
        other.Set(L"style", L"filled");
        s.Find<SettingsCard>()->onChange({.opacity = 0.9f, .background = true}, other, true);
        const Point first{std::round(size.w * 0.4f), std::round(size.h * 0.22f)};
        s.Carry(s.Last(), first, true);
        s.host->Add(*s.types.All()[0]);
        s.Wait(0.5);
        good &= s.Save(folder + L"\\card" + name);
        // Below the other one, nearly in line with it and nearly in the middle of the screen.
        s.Carry(s.Last(), {first.x + 4, size.h / 2 + 3}, false);
        good &= s.Save(folder + L"\\drag" + name);
        s.scene.PointerUp({first.x + 4, size.h / 2 + 3});
        s.desk->Leave(0);
        s.desk->Clear();
        s.Wait(0.5);
        good &= s.Save(folder + L"\\alone" + name);
    }
    return good;
}
