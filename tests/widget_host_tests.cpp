// The widgets on a screen that is made up: windows without Windows, a pointer, a clock, and a type of widget that writes
// down what is done with it. A restart is another Host on a store that has been through the text of the file. The panel
// that lists them is on a scene of its own here.
#include <windows.h>

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/json.h"
#include "core/store.h"
#include "panel_bench.h"
#include "ui_stage.h"
#include "widgets/host.h"
#include "widgets/panel.h"

using namespace mixbar;
using namespace mixbar::widgets;
using ui::Point;
using ui::Rect;

namespace {

constexpr Monitor kMain{0, 0, 1920, 1080, 96};
constexpr Monitor kSide{1920, 0, 2560, 1440, 144};

// S Start, V CreateView on the overlay, W in a window, v DestroyView, A Apply, s the end. It checks the order that the
// header promises.
struct DotType : WidgetType {
    struct Dot : Widget {
        Dot(DotType& type, const json::Value& settings) : type(type), settings(settings) { type.running.push_back(this), type.log += 'S'; }
        ~Dot() override {
            CHECK(!viewed);
            std::erase(type.running, this);
            type.log += 's';
        }
        std::unique_ptr<ui::View> CreateView(bool fades) override {
            CHECK(!viewed);
            viewed = true;
            type.log += fades ? 'W' : 'V';
            return std::make_unique<ui::View>();
        }
        void DestroyView() override {
            CHECK(viewed);
            viewed = false;
            type.log += 'v';
        }
        void Apply(const json::Value& now, bool background) override { settings = now, onBackground = background, type.log += 'A'; }
        bool WantsToFade() const override { return quiet; }
        std::wstring Status() const override { return quiet ? L"安静" : L"有声音"; }
        void Become(bool q) {
            quiet = q;
            ui::Call(onChanged);
        }
        DotType& type;
        json::Value settings;
        bool viewed = false, quiet = false, onBackground = false;
    };

    DotType() : WidgetType({.id = L"dot", .name = L"点", .glyph = 0xE9D9, .size = {360, 96}, .least = {80, 32}}) {}
    json::Value Complete(const json::Value& settings) const override {
        json::Value all = settings;
        if (all[L"colour"].AsString().empty()) all.Set(L"colour", L"red");
        return all;
    }
    std::wstring Summary(const json::Value& settings) const override { return Complete(settings)[L"colour"].AsString(); }
    std::unique_ptr<Widget> Start(const json::Value& settings, bool) override { return std::make_unique<Dot>(*this, settings); }
    std::unique_ptr<ui::View> CreateControls(const json::Value&, Changed) override { return std::make_unique<ui::View>(); }

    std::vector<Dot*> running;
    std::string log;
    std::string Since() { return std::exchange(log, {}); }
};

struct Desktop {
    struct Window : Float {
        explicit Window(Desktop& on) : on(on) {
            scene.clock = [&on] { return on.stage.time; };
            on.windows.push_back(this);
        }
        ~Window() override { std::erase(on.windows, this); }
        ui::Scene& GetScene() override { return scene; }
        void SetBounds(const RECT& pixels, float scale) override {
            bounds = pixels;
            scene.Resize({(pixels.right - pixels.left) / scale, (pixels.bottom - pixels.top) / scale}, scale);
        }
        void SetHiddenFromCapture(bool h) override { secret = h; }
        void Show() override { shown = true; }
        void Hide() override { shown = false; }
        bool Shown() const override { return shown; }
        float Opacity() const { return scene.Layers().empty() ? -1 : scene.Layers()[0]->Opacity().Target(); }
        bool At(LONG x, LONG y, LONG w, LONG h) const {
            return bounds.left == x && bounds.top == y && bounds.right - bounds.left == w && bounds.bottom - bounds.top == h;
        }

        Desktop& on;
        ui::Scene scene;
        RECT bounds{};
        bool shown = false, secret = false;
    };
    struct Watch : FullScreen {
        Watch(Desktop& on, std::function<void()> changed) : on(on), changed(std::move(changed)) { on.watch = this; }
        ~Watch() override { on.watch = nullptr; }
        bool Fills(const Monitor& m) override { return std::ranges::find(on.filled, m) != on.filled.end(); }
        Desktop& on;
        const std::function<void()> changed;
    };

    Store state;
    WidgetTypes types;
    DotType& dots;
    Monitors monitors{kMain, kSide};
    std::vector<Monitor> filled;
    std::vector<Window*> windows;
    Watch* watch = nullptr;
    ui::Stage stage{1.0f, {1920, 1080}};  // the overlay's scene
    std::unique_ptr<Host> host;
    int told = 0;

    Desktop() : dots(AddDots()) { Begin(); }
    ~Desktop() { host.reset(); }

    DotType& AddDots() {
        auto type = std::make_unique<DotType>();
        DotType& added = *type;
        types.Add(std::move(type));
        return added;
    }
    void Begin() {
        host = std::make_unique<Host>(state, types, Outside{
            .open = [this]() -> std::unique_ptr<Float> { return std::make_unique<Window>(*this); },
            .monitors = [this] { return monitors; },
            .work = [](const Monitor& m) { return Rect{0, 0, m.Room().w, m.Room().h - 48}; },
            .watch = [this](std::function<void()> changed) -> std::unique_ptr<FullScreen> { return std::make_unique<Watch>(*this, std::move(changed)); }});
        host->onChanged = [this] { ++told; };
        host->Start();
    }
    // Mixbar ends and starts again: what is left is what is in the file.
    void Restart() {
        host->Stop();
        CHECK(windows.empty() && dots.running.empty() && !watch);
        host.reset();
        const std::string file = json::Dump(state.Root()[L"widgets"]);
        state.Section(L"widgets") = *json::Parse(file);
        Begin();
    }

    void Come(const Monitor& on = kMain) {
        stage.scene.Resize({on.Room().w, on.Room().h}, on.Scale());
        host->Come(stage.scene, {on.width, on.height, on.dpi}, {on.x, on.y});
        Run();
    }
    void Go() {
        host->Go();
        // What the overlay does with everything that is on it.
        while (!stage.scene.Layers().empty()) stage.scene.RemoveLayer(*stage.scene.Layers().back());
        Run();
    }
    // The time goes on for every scene.
    void Run(double seconds = 0.6) {
        for (const double end = stage.time + seconds; stage.time < end;) {
            stage.Run(0.01);
            for (Window* w : std::vector(windows)) {
                if (w->scene.NextTimer() == 0) w->scene.RunTimers();
                w->scene.Layout();
            }
        }
    }

    template <class T>
    std::vector<T*> On() const {
        std::vector<T*> all;
        for (const auto& layer : stage.scene.Layers())
            if (auto* t = dynamic_cast<T*>(&layer->Root())) all.push_back(t);
        return all;
    }
    Rect FrameBounds(size_t index = 0) const { return On<WidgetFrame>().at(index)->GetLayer()->Bounds(); }
    SettingsCard* Card() const {
        const auto cards = On<SettingsCard>();
        CHECK(cards.size() <= 1);
        return cards.empty() ? nullptr : cards[0];
    }
    void Press(Point at) {
        stage.time += 1;  // no double click with whatever was before
        stage.scene.PointerMove(at);
        stage.scene.PointerDown(at);
    }
    void DragTo(Point from, Point to) {
        for (int i = 1; i <= 40; ++i) {
            stage.time += 0.02;
            stage.scene.PointerMove({from.x + (to.x - from.x) * i / 40, from.y + (to.y - from.y) * i / 40});
        }
    }
    void Drag(Point from, Point to) {
        Press(from);
        DragTo(from, to);
        stage.scene.PointerUp(to);
        Run();
    }
    void Click(Point at) {
        Press(at);
        stage.scene.PointerUp(at);
        Run();
    }
};

}  // namespace

TEST(WidgetHostWithNoWidgetHasNothing) {
    Desktop d;
    CHECK(d.host->Empty() && d.host->Shown() && d.host->Entries().empty());
    CHECK(d.windows.empty() && !d.watch && d.dots.log.empty());
    d.Come();
    CHECK(d.stage.scene.Layers().empty() && !d.host->Dismiss());
    d.Go();
}

TEST(WidgetHostANewOneIsOnTheOverlayWithItsCardAndThenInAWindow) {
    Desktop d;
    d.Come();
    d.host->Add(d.dots);
    d.Run();
    CHECK(d.dots.Since() == "SV");
    const auto entries = d.host->Entries();
    CHECK(entries.size() == 1 && entries[0].here && entries[0].selected && entries[0].summary == L"red");
    CHECK(d.FrameBounds() == (Rect{780, 924, 360, 96}));
    CHECK(d.Card() && Intersect(d.Card()->GetLayer()->Bounds(), d.FrameBounds()).Empty());
    CHECK(d.windows.size() == 1 && !d.windows[0]->shown);

    d.Go();
    CHECK(d.dots.Since() == "vW");
    CHECK(d.windows[0]->shown && d.windows[0]->At(780, 924, 360, 96) && d.windows[0]->Opacity() == 1);
    CHECK(!d.host->Entries()[0].here && !d.host->Entries()[0].selected);
    // Standing still, it has nothing to wait for.
    CHECK(d.windows[0]->scene.NextTimer() < 0);
}

// Nobody is to see it gone for a moment: the window goes after the overlay has come, and is there before it fades.
TEST(WidgetHostChangesPlacesWithoutAGap) {
    Desktop d;
    d.host->Add(d.dots);
    d.Run();
    auto& window = *d.windows.at(0);
    CHECK(window.shown);
    d.host->Come(d.stage.scene, {1920, 1080, 96}, {0, 0});
    CHECK(d.On<WidgetFrame>().size() == 1 && window.shown && window.scene.Layers().size() == 1);
    d.Run(0.1);
    CHECK(!window.shown && window.scene.Layers().empty());
    d.host->Go();
    CHECK(window.shown && window.scene.Layers().size() == 1);
    d.stage.scene.RemoveLayer(*d.stage.scene.Layers().back());

    // There and back before the window had gone.
    d.host->Come(d.stage.scene, {1920, 1080, 96}, {0, 0});
    d.host->Go();
    d.Run();
    CHECK(window.shown && window.scene.Layers().size() == 1 && window.Opacity() == 1);
    CHECK(d.dots.running.size() == 1 && d.dots.Since() == "SWvVvWvVvW");
}

TEST(WidgetHostADragMovesItAndTheWindowIsThere) {
    Desktop d;
    d.Come();
    d.host->Add(d.dots);
    d.Run();
    d.Press({960, 970});
    CHECK(!d.Card());  // it would be in the way
    d.DragTo({960, 970}, {500, 400});
    d.stage.scene.PointerUp({500, 400});
    d.Run();
    CHECK(d.FrameBounds() == (Rect{320, 354, 360, 96}));
    CHECK(d.Card() && d.host->Entries()[0].selected);
    d.Go();
    CHECK(d.windows[0]->At(320, 354, 360, 96));

    d.Restart();
    CHECK(d.windows.size() == 1 && d.windows[0]->shown && d.windows[0]->At(320, 354, 360, 96));
}

// Right up to the edges, which panels are kept away from; and the middle holds it.
TEST(WidgetHostADragEndsAtTheEdgeOrInTheMiddle) {
    Desktop d;
    d.Come();
    d.host->Add(d.dots);
    d.Run();
    d.Drag({960, 970}, {100, 1070});
    CHECK(d.FrameBounds() == (Rect{0, 984, 360, 96}));
    d.Drag({180, 1030}, {963, 543});
    CHECK(d.FrameBounds().Center() == (Point{960, 540}));
    d.Go();
}

TEST(WidgetHostAnEdgeResizesItDownToTheLeast) {
    Desktop d;
    d.Come();
    d.host->Add(d.dots);
    d.Run();
    const Rect was = d.FrameBounds();
    d.Drag({was.Right() + 2, was.Center().y}, {was.Right() + 152, was.Center().y});
    CHECK(d.FrameBounds() == (Rect{was.x, was.y, 510, 96}));
    d.Drag({was.x - 2, was.y - 2}, {was.x + 900, was.y + 300});
    CHECK(d.FrameBounds().w == 80 && d.FrameBounds().h == 32 && d.FrameBounds().Right() == was.x + 510);
    d.Go();
    CHECK(d.windows[0]->bounds.right - d.windows[0]->bounds.left == 80);
}

TEST(WidgetHostEscapeBreaksOffADragThenClosesTheCard) {
    Desktop d;
    d.Come();
    d.host->Add(d.dots);
    d.Run();
    const Rect was = d.FrameBounds();
    d.Press(was.Center());
    d.DragTo(was.Center(), {500, 400});
    CHECK(!(d.FrameBounds() == was));
    CHECK(d.host->Dismiss());
    CHECK(d.FrameBounds() == was && d.Card());
    d.DragTo({500, 400}, {600, 500});
    d.stage.scene.PointerUp({600, 500});
    d.Run();
    CHECK(d.FrameBounds() == was);
    CHECK(d.host->Dismiss());
    CHECK(!d.Card() && !d.host->Entries()[0].selected);
    CHECK(!d.host->Dismiss());
    d.Click(was.Center());
    CHECK(d.Card() && d.FrameBounds() == was);
    d.Go();
}

TEST(WidgetHostTheOverlayGoesInTheMiddleOfADrag) {
    Desktop d;
    d.Come();
    d.host->Add(d.dots);
    d.Run();
    const Rect was = d.FrameBounds();
    d.Press(was.Center());
    d.DragTo(was.Center(), {500, 400});
    d.host->Go();
    // It fades for a moment, and the hand is still there.
    d.DragTo({500, 400}, {600, 500});
    d.stage.scene.PointerUp({600, 500});
    d.Press(was.Center());
    d.stage.scene.PointerUp(was.Center());
    CHECK(d.windows[0]->shown && d.windows[0]->At(780, 924, 360, 96));
}

TEST(WidgetHostTheCardChangesIt) {
    Desktop d;
    d.Come();
    d.host->Add(d.dots);
    d.Run();
    json::Value blue = d.dots.Complete(json::Value::Object());
    blue.Set(L"colour", L"blue");
    d.dots.Since();
    d.Card()->onChange({.opacity = 0.5f, .background = true, .hideFromCapture = true}, blue, true);
    CHECK(d.dots.Since() == "A" && d.dots.running[0]->onBackground);
    CHECK(d.dots.running[0]->settings[L"colour"].AsString() == L"blue" && d.host->Entries()[0].summary == L"blue");
    d.Go();
    CHECK(d.windows[0]->Opacity() == 0.5f && d.windows[0]->secret);

    d.Restart();
    CHECK(d.windows[0]->Opacity() == 0.5f && d.windows[0]->secret && d.host->Entries()[0].summary == L"blue");

    // And back, with the same card.
    d.Come();
    d.Click(d.FrameBounds().Center());
    d.Card()->onChange({}, blue, true);
    d.Go();
    CHECK(d.windows[0]->Opacity() == 1 && !d.windows[0]->secret);
}

TEST(WidgetHostOneCardForWhicheverIsSelected) {
    Desktop d;
    d.Come();
    d.host->Add(d.dots);
    d.host->Add(d.dots);
    d.Run();
    CHECK(d.host->Entries().size() == 2 && d.host->Entries()[1].selected && d.Card());
    CHECK(Intersect(d.FrameBounds(0), d.FrameBounds(1)).Empty());
    d.host->Select(d.host->Entries()[0].id);
    d.Run();
    CHECK(d.host->Entries()[0].selected && !d.host->Entries()[1].selected && d.Card());
    d.Card()->onClose();
    d.Run();
    CHECK(!d.Card());

    d.host->Select(d.host->Entries()[0].id);
    d.Card()->onRemove();
    d.Run();
    CHECK(d.host->Entries().size() == 1 && !d.Card() && d.On<WidgetFrame>().size() == 1 && d.dots.running.size() == 1);
    d.Go();
    CHECK(d.windows.size() == 1);
    d.Restart();
    CHECK(d.windows.size() == 1);
}

TEST(WidgetHostHiddenMeansNothingIsLeft) {
    Desktop d;
    d.host->Add(d.dots);
    d.host->Add(d.dots);
    d.Run();
    CHECK(d.windows.size() == 2 && d.dots.running.size() == 2);
    d.told = 0;
    d.host->SetShown(false);
    CHECK(d.windows.empty() && d.dots.running.empty() && !d.watch && d.told == 1);
    CHECK(d.host->Entries().size() == 2 && !d.host->Empty());

    // Also the next time, until they are shown again.
    d.Restart();
    CHECK(!d.host->Shown() && d.windows.empty() && d.dots.running.empty());
    d.host->SetShown(true);
    CHECK(d.windows.size() == 2 && d.windows[0]->shown && d.windows[1]->shown);
    CHECK(d.windows[0]->Opacity() == 1);  // at once
    d.Restart();
    CHECK(d.windows.size() == 2);
}

TEST(WidgetHostHidingOnTheOverlay) {
    Desktop d;
    d.Come();
    d.host->Add(d.dots);
    d.Run();
    d.host->SetShown(false);
    CHECK(!d.Card() && d.On<WidgetFrame>().empty() && d.dots.running.empty() && !d.host->Entries()[0].selected);
    d.host->Select(d.host->Entries()[0].id);  // there is nothing to put a card beside
    CHECK(!d.Card());
    d.host->SetShown(true);
    CHECK(d.On<WidgetFrame>().size() == 1 && !d.Card());
    // A new one is there to be seen.
    d.host->SetShown(false);
    d.host->Add(d.dots);
    CHECK(d.host->Shown() && d.On<WidgetFrame>().size() == 2 && d.Card());
    d.Go();
}

TEST(WidgetHostFadesAwayInSilenceButNotOnTheOverlay) {
    Desktop d;
    d.host->Add(d.dots);
    d.Run();
    auto& window = *d.windows[0];
    d.dots.running[0]->Become(true);
    CHECK(window.shown && window.Opacity() == 0);
    d.Run(0.3);
    CHECK(window.shown);
    d.Run(0.3);
    CHECK(!window.shown && window.scene.NextTimer() < 0 && d.dots.running.size() == 1);
    d.dots.running[0]->Become(false);
    CHECK(window.shown && window.Opacity() == 1);
    // Sound that comes back while it fades.
    d.dots.running[0]->Become(true);
    d.Run(0.2);
    d.dots.running[0]->Become(false);
    d.Run();
    CHECK(window.shown && window.Opacity() == 1);

    d.Come();
    d.dots.running[0]->Become(true);
    d.Run();
    CHECK(d.On<WidgetFrame>().size() == 1 && d.On<WidgetFrame>()[0]->GetLayer()->Opacity().Target() == 1);
    d.Go();
    CHECK(!window.shown);
    d.dots.running[0]->Become(false);
    CHECK(window.shown && window.Opacity() == 1);
}

TEST(WidgetHostStopsBehindAFullScreenProgramIfItIsMeantTo) {
    Desktop d;
    d.Come();
    d.host->Add(d.dots);
    d.host->Add(d.dots);
    d.Run();
    CHECK(!d.watch);
    const json::Value red = d.dots.Complete(json::Value::Object());
    d.Card()->onChange({.hideOverFullScreen = true}, red, true);
    CHECK(d.watch);
    d.Go();
    CHECK(d.windows.size() == 2);

    d.filled = {kMain};
    d.watch->changed();
    CHECK(d.windows.size() == 1 && d.dots.running.size() == 1);
    // On the overlay it is there all the same: somebody may want to change just this.
    d.Come();
    CHECK(d.On<WidgetFrame>().size() == 2);
    d.Go();
    CHECK(d.windows.size() == 1);
    d.filled = {kSide};
    d.watch->changed();
    CHECK(d.windows.size() == 2 && d.windows[0]->shown && d.windows[1]->shown);

    d.host->SetShown(false);
    CHECK(!d.watch);
    d.host->SetShown(true);
    CHECK(d.watch);
    d.host->Remove(d.host->Entries()[1].id);
    CHECK(!d.watch);
}

TEST(WidgetHostOnlyThoseOnItsMonitorAreOnTheOverlay) {
    Desktop d;
    d.Come(kSide);
    d.host->Add(d.dots);
    d.Run();
    const Rect there = d.FrameBounds();
    d.Go();
    auto& window = *d.windows[0];
    CHECK(window.bounds.left == 1920 + std::lround(there.x * 1.5f) && window.bounds.right - window.bounds.left == 540);

    d.Come(kMain);
    CHECK(d.On<WidgetFrame>().empty() && window.shown && !d.host->Entries()[0].here);
    d.host->Select(d.host->Entries()[0].id);
    CHECK(!d.Card());
    d.host->BringHere(d.host->Entries()[0].id);
    d.Run();
    CHECK(d.On<WidgetFrame>().size() == 1 && d.Card() && d.host->Entries()[0].here && !window.shown);
    CHECK(kMain.Room().Contains(d.FrameBounds()));

    // The overlay goes to the other monitor by itself when this one is unplugged.
    d.host->Move({2560, 1440, 144}, {1920, 0});
    d.Run();
    CHECK(d.On<WidgetFrame>().empty() && !d.Card() && window.shown);
    d.Go();
}

TEST(WidgetHostMonitorsComeAndGo) {
    Desktop d;
    d.Come(kSide);
    d.host->Add(d.dots);
    d.Run();
    d.Go();
    const RECT there = d.windows[0]->bounds;
    d.monitors = {kMain};
    d.windows[0]->onMonitorsChanged();
    const RECT& now = d.windows[0]->bounds;
    CHECK(now.left >= 0 && now.right <= 1920 && now.top >= 0 && now.bottom <= 1080 && now.right - now.left == 360);
    d.monitors = {kMain, kSide};
    d.windows[0]->onMonitorsChanged();
    CHECK(EqualRect(&d.windows[0]->bounds, &there));
    // None for a moment, as when a graphics driver is replaced.
    d.monitors = {};
    d.windows[0]->onMonitorsChanged();
    CHECK(d.windows.empty());
    d.host->Add(d.dots);
    d.monitors = {kMain, kSide};
    d.host->SetShown(false);
    d.host->SetShown(true);
    CHECK(d.windows.size() == 1 && EqualRect(&d.windows[0]->bounds, &there));
}

TEST(WidgetHostLeavesATypeItDoesNotKnowInTheFile) {
    Desktop d;
    d.host->Stop();
    d.host.reset();
    d.state.Section(L"widgets") = *json::Parse(R"({ "all": [ { "id": 4, "type": "comet", "settings": { "tail": 3 } } ] })");
    d.Begin();
    CHECK(d.host->Empty() && d.windows.empty());
    d.host->Add(d.dots);
    d.Restart();
    CHECK(d.host->Entries().size() == 1);
    CHECK(json::Dump(d.state.Root()[L"widgets"]).find("comet") != std::string::npos);
}

TEST(WidgetCardGoesBesideItsWidget) {
    const Rect room{76, 12, 1832, 1056};
    const ui::Size card{324, 600};
    CHECK(PlaceBeside(card, {300, 400, 360, 96}, room) == (Rect{672, 148, 324, 600}));
    CHECK(PlaceBeside(card, {1500, 400, 360, 96}, room) == (Rect{1164, 148, 324, 600}));
    CHECK(PlaceBeside(card, {780, 972, 360, 96}, room) == (Rect{1152, 468, 324, 600}));
    // From one side to the other: above it, or below.
    CHECK(PlaceBeside(card, {0, 900, 1920, 96}, room) == (Rect{798, 288, 324, 600}));
    CHECK(PlaceBeside(card, {0, 100, 1920, 96}, room) == (Rect{798, 208, 324, 600}));
    // Nowhere: inside the room all the same.
    CHECK(room.Contains(PlaceBeside(card, {0, 0, 1920, 1080}, room)));
}

TEST(WidgetAFullScreenProgramFillsTheMonitor) {
    const RECT monitor{1920, 0, 3840, 1080};
    CHECK(IsFullScreen(monitor, monitor, WS_POPUP, false));
    CHECK(IsFullScreen({1919, -1, 3841, 1081}, monitor, WS_POPUP, false));
    CHECK(!IsFullScreen({1920, 0, 3840, 1040}, monitor, WS_POPUP, false));
    CHECK(!IsFullScreen({0, 0, 1920, 1080}, monitor, WS_POPUP, false));
    // Maximised, with a taskbar that hides itself.
    CHECK(!IsFullScreen({1912, -8, 3848, 1088}, monitor, WS_OVERLAPPEDWINDOW | WS_MAXIMIZE, true));
    // A browser keeps the maximised state when it goes to full screen, and takes its frame off.
    CHECK(IsFullScreen(monitor, monitor, WS_POPUP | WS_MAXIMIZE, true));
}

TEST(WidgetsPanelAddsShowsAndRemoves) {
    Desktop d;
    PanelWorld world;
    const auto panel = MakeWidgetsPanel(world.services, *d.host);
    PanelBench bench(*panel);
    d.Come();
    bench.Open();
    bench.Look();
    CHECK(bench.Says(L"还没有挂件") && !bench.Get<ui::Toggle>());
    bench.Click(*bench.Get<ui::Button>());
    CHECK(d.host->Entries().size() == 1 && bench.RowNames() == L"点" && bench.Says(L"red") && !bench.Says(L"还没有挂件"));
    CHECK(bench.Get<ui::ListRow>()->Current() && d.Card());

    // The row selects it, or takes that back.
    bench.Run(1);
    bench.Click(*bench.Get<ui::Label>(1));
    CHECK(!bench.Get<ui::ListRow>()->Current() && !d.Card());
    bench.Run(1);
    bench.Click(*bench.Get<ui::Label>(1));
    CHECK(bench.Get<ui::ListRow>()->Current() && d.Card());

    bench.Run(1);
    bench.Click(*bench.Get<ui::Toggle>());
    CHECK(!d.host->Shown() && bench.Says(L"隐藏时挂件不运行") && !bench.Get<ui::ListRow>()->onClick);
    // From the wheel, while the panel is looked at.
    d.host->SetShown(true);
    CHECK(bench.Get<ui::Toggle>()->On() && bench.Get<ui::ListRow>()->onClick);

    bench.Run(1);
    bench.Click(*bench.Get<ui::IconButton>());
    CHECK(d.host->Empty() && bench.Says(L"还没有挂件"));
    bench.Away();
    d.Go();
    d.host->Add(d.dots);  // nobody is told
}

TEST(WidgetsPanelBringsOneFromAnotherMonitor) {
    Desktop d;
    PanelWorld world;
    const auto panel = MakeWidgetsPanel(world.services, *d.host);
    PanelBench bench(*panel);
    d.Come(kSide);
    d.host->Add(d.dots);
    d.Go();
    d.Come(kMain);
    bench.Open();
    bench.Look();
    CHECK(bench.Says(L"在另一个显示器上") && !bench.Get<ui::ListRow>()->onClick);
    bench.Click(*bench.Get<ui::Button>());
    CHECK(d.host->Entries()[0].here && d.Card() && !bench.Says(L"在另一个显示器上"));
    // The overlay is put away. The panel fades as it was.
    d.Go();
    CHECK(!bench.Says(L"在另一个显示器上"));
}
