#include "screens.h"

#include <windows.h>

#include <cmath>
#include <functional>
#include <utility>
#include <vector>

#include "core/language.h"
#include "core/log.h"
#include "core/tr.h"
#include "fake_sessions.h"
#include "overlay/desk.h"
#include "ui/offscreen.h"
#include "ui/panel_frame.h"
#include "widgets/host.h"
#include "widgets/panel.h"
#include "widgets/wave_settings.h"
#include "widgets/waveform.h"

using namespace mixbar;
using namespace mixbar::widgets;
using ui::Point;
using ui::Rect;

namespace {

constexpr float kScales[] = {1, 1.5f, 2};

// Everybody listens to the same sound, and the time stands still.
struct OneEar : Ear {
    explicit OneEar(std::shared_ptr<const audio::Ring> sound) : ring(std::move(sound)) { state.kind = audio::CaptureState::Kind::Recording; }
    const audio::CaptureState& State() const override { return state; }
    std::shared_ptr<const audio::Ring> Sound() const override { return ring; }
    const std::shared_ptr<const audio::Ring> ring;
    audio::CaptureState state;
};

struct NothingFullScreen : FullScreen {
    bool Fills(const Monitor&) override { return false; }
};

// One scene after the other, with a clock of their own.
struct Clock {
    double time = 100;
    void Step(ui::Scene& s) {
        s.RunTimers();
        if (s.WantsFrame()) s.Frame();
        s.Layout();
    }
    void Wait(double seconds, const std::function<std::vector<ui::Scene*>()>& scenes) {
        for (const double end = time + seconds; time < end;) {
            time += 0.01;
            for (ui::Scene* s : scenes()) Step(*s);
        }
    }
};

Hearing HearingOf(const std::shared_ptr<const audio::Ring>& sound, audio::Ticks now) {
    return {[sound](const audio::CaptureSource&, std::function<void()>) { return std::make_unique<OneEar>(sound); }, [now] { return now; }};
}

// A screen with the overlay and the windows of the widgets, a hand, and a clock.
struct Screen : Clock {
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

    const overlay::Screen screen;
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
        types.Add(MakeWaveform(std::make_shared<FakeSessions>(), HearingOf(sound, now)));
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
        Clock::Wait(seconds, [this] {
            std::vector<ui::Scene*> all{&scene};
            for (Window* w : windows) all.push_back(&w->scene);
            return all;
        });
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

// ---------------------------------------------------------------- the panel and the card by themselves

struct Waveform {
    WaveSettings wave;
    int monitor = 0;
};

WaveSettings From(const wchar_t* program, WaveSettings wave) {
    wave.program = wave.programName = program;
    return wave;
}

// The panel with these widgets, in a frame as the overlay gives it, and nothing else of the overlay.
struct PanelAlone : Clock {
    struct NoWindow : Float {
        ui::Scene scene;
        bool shown = false;
        ui::Scene& GetScene() override { return scene; }
        void SetBounds(const RECT& pixels, float scale) override {
            scene.Resize({(pixels.right - pixels.left) / scale, (pixels.bottom - pixels.top) / scale}, scale);
        }
        void SetHiddenFromCapture(bool) override {}
        void Show() override { shown = true; }
        void Hide() override { shown = false; }
        bool Shown() const override { return shown; }
    };

    Store settings, state;
    FakeNotices notices;
    FakeShell shell;
    Services services{settings, state, notices, shell};
    WidgetTypes types;
    std::unique_ptr<Host> host;
    std::unique_ptr<Panel> panel;
    ui::Scene overlay, scene;
    ui::PanelFrame* frame = nullptr;

    PanelAlone(const std::vector<Waveform>& all, ui::Size size, ui::Size canvas, Point at, float scale,
               const std::shared_ptr<const audio::Ring>& sound, audio::Ticks now) {
        const Monitors monitors{{0, 0, 1920, 1080, 96}, {1920, 0, 1920, 1080, 96}};
        {
            KeptWidgets kept(state);
            for (const Waveform& w : all)
                kept.Add(L"waveform", SaveWave(w.wave), {}, monitors, {static_cast<size_t>(w.monitor), {300, 300, 360, 96}});
        }
        types.Add(MakeWaveform(std::make_shared<FakeSessions>(), HearingOf(sound, now)));
        host = std::make_unique<Host>(state, types, Outside{
            .open = [] { return std::make_unique<NoWindow>(); },
            .monitors = [monitors] { return monitors; },
            .work = [](const Monitor& m) { return m.Room(); },
            .watch = [](std::function<void()>) { return std::make_unique<NothingFullScreen>(); }});
        for (ui::Scene* s : {&overlay, &scene}) s->clock = [this] { return time; };
        overlay.Resize({1920, 1080}, 1);
        scene.Resize(canvas, scale);
        host->Start();
        host->Come(overlay, {1920, 1080, 96}, {0, 0});
        panel = MakeWidgetsPanel(services, *host);
        if (!size.w) size = panel->Info().size;
        ui::Layer& layer = scene.AddLayer();
        frame = &layer.SetRoot<ui::PanelFrame>(Tr(panel->Info().title));
        frame->SetContent(panel->CreateView());
        frame->SetBar(panel->CreateBar());
        panel->Refresh();
        layer.SetBounds({at.x, at.y, size.w, size.h});
        Settle(0.5);
    }
    ~PanelAlone() {
        panel->DestroyView();
        host->Go();
        host->Stop();
    }
    void Settle(double seconds) {
        Wait(seconds, [this] { return std::vector<ui::Scene*>{&overlay, &scene}; });
    }
};

}  // namespace

bool DrawScreens(const std::wstring& folder, const std::shared_ptr<const audio::Ring>& sound, audio::Ticks now) {
    bool good = true;
    for (const overlay::Screen& kind : {overlay::Screen{1366, 768, 96}, {1920, 1080, 96}, {2560, 1440, 144}, {3840, 2160, 192}}) {
        const std::wstring name = Fmt(L"-%d-%d.png", kind.width, kind.dpi);
        const ui::Size size = kind.InDips();
        Screen s(kind, sound, now);
        // On the light half of the backdrop and on the dark one, one of them with a background.
        s.host->Add(*s.types.All()[0]);
        s.Wait(0.5);
        json::Value other = s.types.All()[0]->Complete(json::Value::Object());
        other.Set(L"style", L"filled");
        s.Find<SettingsCard>()->onChange({.opacity = 0.9f, .background = true}, other, true);
        const Point first{std::round(size.w * 0.45f), std::round(size.h * 0.22f)};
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

bool DrawPanels(const std::wstring& folder, const std::shared_ptr<const audio::Ring>& sound, audio::Ticks now) {
    const std::wstring kLongName = Sample(L"A Game with a Very Long Name: Ultimate Deluxe Edition of the Year", L"名字很长的一个游戏：终极豪华年度完整版 (Ultimate Edition)");
    const WaveSettings bars, filled{.style = WaveStyle::Filled, .lineWidth = 1.5f}, line{.style = WaveStyle::Line, .lineWidth = 2};
    const std::vector<Waveform> one{{filled}};
    const std::vector<Waveform> five{{filled},
                                     {From(L"Spotify", bars)},
                                     {From(L"Microsoft Edge", line)},
                                     {From(kLongName.c_str(), {.style = WaveStyle::Bars, .accent = false, .lineWidth = 4, .mirrored = false})},
                                     {From(L"Windows Media Player", {.style = WaveStyle::Filled, .accent = false, .lineWidth = 1, .mirrored = false})}};
    const std::vector<Waveform> apart{{filled}, {From(kLongName.c_str(), bars), 1}, {From(L"Spotify", line), 1}};

    struct State {
        const std::vector<Waveform>& widgets;
        ui::Size size;                            // none: the usual one
        std::function<void(PanelAlone&)> then = [](PanelAlone&) {};
    };
    const auto pointAt = [](float x, float y) {
        return [x, y](PanelAlone& p) {
            const Rect r = p.frame->GetLayer()->Bounds();
            p.scene.PointerMove({r.x + x, r.y + y});
            p.Settle(1);
        };
    };
    const std::vector<Waveform> none;
    const std::vector<std::vector<State>> lines{
        {{none, {}}, {none, {}, pointAt(90, 80)}, {one, {}, [](PanelAlone& p) { p.host->Select(1); }}, {five, {}, [](PanelAlone& p) { p.host->Select(2); }}},
        {{five, {340, 324}}, {five, {520, 324}, pointAt(420, 80)}, {one, {180, 139}}, {five, {180, 260}}},
        {{five, {340, 324}, [](PanelAlone& p) { p.host->SetShown(false), p.Settle(1); }}, {apart, {}}, {apart, {}, pointAt(308, 110)}},
    };

    bool good = true;
    for (const float scale : kScales) {
        constexpr ui::Size kSheet{1500, 1010};
        constexpr float kAround = 24;
        ui::Offscreen out(kSheet, scale);
        if (!out.Ok()) return false;
        out.Backdrop();
        float y = kAround;
        for (const std::vector<State>& in : lines) {
            float x = kAround, below = 0;
            for (const State& state : in) {
                PanelAlone p(state.widgets, state.size, kSheet, {x, y}, scale, sound, now);
                state.then(p);
                out.Draw(p.scene, {0, 0});
                const Rect r = p.frame->GetLayer()->Bounds();
                x = r.Right() + kAround;
                below = std::max(below, r.Bottom());
            }
            y = below + kAround;
        }
        good &= out.Save(folder + Fmt(L"\\panels-%d.png", static_cast<int>(scale * 96)));
    }
    return good;
}

bool DrawCards(const std::wstring& folder) {
    const auto type = MakeWaveform(std::make_shared<FakeSessions>(), {});
    struct State {
        WaveSettings wave;
        WidgetLook look;
        Widget::Status status;
        uint32_t accent = 0;  // another one than the system's
        float height = 0;     // less than it needs
        Point pointer{-1, -1};
    };
    const std::vector<State> states{
        {{}, {}, {}},
        {From(L"Spotify", {.style = WaveStyle::Line, .accent = false, .lineWidth = 6, .mirrored = false, .fade = false}),
         {.opacity = 0.4f, .background = true, .hideOverFullScreen = true, .hideFromCapture = true}, {Tr(Str::WaitingForPlayback)}, 0, 0, {60, 456}},
        {{.style = WaveStyle::Filled}, {}, {Tr(Str::CannotCaptureOneApp)}, 0xFFB900},
        {{}, {}, {Tr(Str::NoOutputDevices)}, 0x0B1F5C, 0, {150, 238}},
        {{}, {}, {Tr(Str::CouldNotGetAudio), Tr(Str::ErrorNumber, L"0x88890004")}, 0x000000, 320, {240, 20}},
    };
    bool good = true;
    for (const float scale : kScales) {
        constexpr float kAround = 24;
        const ui::Size sheet{kAround + states.size() * (SettingsCard::kWidth + kAround), 620};
        ui::Offscreen out(sheet, scale);
        if (!out.Ok()) return false;
        out.Backdrop();
        float x = kAround;
        for (const State& state : states) {
            if (state.accent || &state == &states[4]) ui::theme::SetAccent(ui::Rgb(state.accent));
            Clock clock;
            ui::Scene scene;
            scene.clock = [&clock] { return clock.time; };
            scene.Resize(sheet, scale);
            ui::Layer& layer = scene.AddLayer();
            auto& card = layer.SetRoot<SettingsCard>(*type, state.look, SaveWave(state.wave));
            layer.SetOutset(card.GetShadow().Extent());
            card.SetStatus(state.status);
            const float height = state.height ? state.height : std::ceil(layer.Measure({SettingsCard::kWidth, ui::kUnbounded}).h);
            layer.SetBounds({x, kAround, SettingsCard::kWidth, height});
            scene.Layout();
            if (state.pointer.x >= 0) scene.PointerMove({x + state.pointer.x, kAround + state.pointer.y});
            clock.Wait(1, [&scene] { return std::vector{&scene}; });
            out.Draw(scene, {0, 0});
            x += SettingsCard::kWidth + kAround;
            ui::theme::Refresh();
        }
        good &= out.Save(folder + Fmt(L"\\cards-%d.png", static_cast<int>(scale * 96)));
    }
    return good;
}
