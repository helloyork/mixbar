// The widgets on a screen that is made up: windows without Windows, a pointer, a clock, and a type of widget that writes
// down what is done with it. A restart is another Host on a store that has been through the text of the file. The panel
// that lists them is on a scene of its own here, and so is the settings card where it is looked at by itself.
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
#include "ui/panel_frame.h"
#include "ui/scroll.h"
#include "ui_stage.h"
#include "widgets/host.h"
#include "widgets/panel.h"
#include "widgets/wave_settings.h"
#include "widgets/waveform.h"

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
        Status GetStatus() const override { return quiet ? Status{L"安静", L"很久了"} : Status{}; }
        void Become(bool q) {
            quiet = q;
            ui::Call(onChanged);
        }
        DotType& type;
        json::Value settings;
        bool viewed = false, quiet = false, onBackground = false;
    };

    struct Small : Miniature {
        void Show(const json::Value& settings) override { colour = settings[L"colour"].AsString(); }
        std::wstring colour;
    };

    DotType() : WidgetType({.id = L"dot", .name = Str::Waveform, .adding = Str::AddWaveform, .glyph = 0xE9D9, .size = {360, 96}, .least = {80, 32}}) {}
    json::Value Complete(const json::Value& settings) const override {
        json::Value all = settings;
        if (all[L"colour"].AsString().empty()) all.Set(L"colour", L"red");
        return all;
    }
    std::wstring Summary(const json::Value& settings) const override { return Complete(settings)[L"colour"].AsString(); }
    std::unique_ptr<Widget> Start(const json::Value& settings, bool) override { return std::make_unique<Dot>(*this, settings); }
    std::unique_ptr<Miniature> CreateMiniature() const override { return std::make_unique<Small>(); }
    void AddControls(const CardParts&, const json::Value&, Changed) override {}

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

// The panel as the overlay shows it, with what it has on the title bar.
struct PanelOnItsOwn {
    PanelWorld world;
    const std::unique_ptr<Panel> panel;
    ui::Stage stage;
    ui::Layer* layer = nullptr;

    explicit PanelOnItsOwn(Host& host) : panel(MakeWidgetsPanel(world.services, host)), stage(1, {600, 600}) {
        layer = &stage.scene.AddLayer();
        auto& frame = layer->SetRoot<ui::PanelFrame>(Tr(panel->Info().title));
        frame.SetContent(panel->CreateView());
        frame.SetBar(panel->CreateBar());
        panel->Refresh();
        layer->SetBounds({0, 0, panel->Info().size.w, panel->Info().size.h});
        stage.scene.Layout();
    }
    ~PanelOnItsOwn() { Away(); }
    void Away() {
        if (!layer) return;
        panel->DestroyView();
        stage.scene.RemoveLayer(*layer);
        layer = nullptr;
    }

    // All that can be seen of a kind; with a tip, those that have it.
    template <class T>
    static void Collect(ui::View& in, const wchar_t* tip, std::vector<T*>* all) {
        if (!in.Visible()) return;
        if (T* t = dynamic_cast<T*>(&in); t && (!tip || in.Tip() == tip)) all->push_back(t);
        for (const auto& c : in.Children()) Collect(*c, tip, all);
    }
    template <class T>
    std::vector<T*> All(const wchar_t* tip = nullptr) const {
        std::vector<T*> all;
        Collect(layer->Root(), tip, &all);
        return all;
    }
    std::vector<ui::Tile*> Tiles() const { return All<ui::Tile>(); }
    ui::View& Plus() const { return *All<ui::Pressable>(Tr(Str::AddWaveform).c_str()).at(0); }
    bool Says(const wchar_t* text) const {
        return std::ranges::any_of(All<ui::Label>(), [&](const ui::Label* l) { return l->Text() == text; });
    }
    void Click(const ui::View& v, Point off = {0, 0}) {
        stage.Run(1);
        const Point middle = v.WindowBounds().Center();
        stage.Click({middle.x + off.x, middle.y + off.y});
        stage.scene.Layout();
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

TEST(WidgetsPanelAddsSelectsAndHides) {
    Desktop d;
    d.Come();
    PanelOnItsOwn p(*d.host);
    // With none there is the place for the first one, and nothing else.
    CHECK(p.Tiles().empty() && p.All<ui::Toggle>().empty() && p.All<ui::Label>().size() == 1);
    p.Click(p.Plus());
    CHECK(d.host->Entries().size() == 1 && p.Tiles().size() == 1 && p.Says(L"red") && p.All<DotType::Small>()[0]->colour == L"red");
    CHECK(p.Tiles()[0]->GetMark() == ui::Tile::Mark::Selected && d.Card() && p.All<ui::Toggle>()[0]->On());
    CHECK(p.Plus().WindowBounds().x > p.Tiles()[0]->WindowBounds().Right());  // it stays the last

    // A click selects it, or takes that back.
    p.Click(*p.Tiles()[0]);
    CHECK(p.Tiles()[0]->GetMark() == ui::Tile::Mark::None && !d.Card());
    p.Click(*p.Tiles()[0]);
    CHECK(p.Tiles()[0]->GetMark() == ui::Tile::Mark::Selected && d.Card());

    // It looks like what it stands for, also while a slider of the card is being dragged.
    json::Value blue = d.dots.Complete(json::Value::Object());
    blue.Set(L"colour", L"blue");
    d.Card()->onChange({}, blue, false);
    CHECK(p.Says(L"blue") && p.All<DotType::Small>()[0]->colour == L"blue");

    p.Click(*p.All<ui::Toggle>(L"显示挂件")[0]);
    CHECK(!d.host->Shown() && !p.Tiles()[0]->onClick && !p.Tiles()[0]->Enabled() && !p.All<ui::Toggle>()[0]->On());
    // From the wheel, while the panel is looked at.
    d.host->SetShown(true);
    CHECK(p.All<ui::Toggle>()[0]->On() && p.Tiles()[0]->onClick && p.Tiles()[0]->Enabled());
    // A new one shows them all.
    p.Click(*p.All<ui::Toggle>()[0]);
    p.Click(p.Plus());
    CHECK(d.host->Shown() && p.Tiles().size() == 2 && p.Tiles()[1]->GetMark() == ui::Tile::Mark::Selected);

    // Both go by way of their cards.
    d.Card()->onRemove();
    CHECK(p.Tiles().size() == 1 && !d.Card());
    p.Click(*p.Tiles()[0]);
    d.Card()->onRemove();
    CHECK(d.host->Empty() && p.Tiles().empty() && p.All<ui::Toggle>().empty());
    p.Away();
    d.Go();
    d.host->Add(d.dots);  // nobody is told
}

TEST(WidgetsPanelBringsOneFromAnotherMonitor) {
    Desktop d;
    d.Come(kSide);
    d.host->Add(d.dots);
    d.Go();
    d.Come(kMain);
    PanelOnItsOwn p(*d.host);
    const auto bring = [&] { return p.All<ui::IconButton>(L"移到此显示器"); };
    CHECK(bring().size() == 1 && !p.Tiles()[0]->onClick);
    p.Click(*p.Tiles()[0], {0, -20});  // there is nothing here that could be set up
    CHECK(!d.Card() && !d.host->Entries()[0].here);
    // Hidden, it cannot be brought.
    d.host->SetShown(false);
    CHECK(bring().empty());
    d.host->SetShown(true);
    p.Click(*bring().at(0));
    CHECK(d.host->Entries()[0].here && d.Card() && bring().empty() && p.Tiles()[0]->onClick);
    // The overlay is put away. The panel fades as it was.
    d.Go();
    CHECK(bring().empty());
}

// The smallest screen has 768 lines, 48 of them under the taskbar, and the card keeps 12 from everything.
TEST(WidgetCardFitsASmallScreen) {
    const auto type = MakeWaveform(std::make_shared<FakeSessions>(), {});
    for (const float scale : {1.0f, 1.5f, 2.0f}) {
        ui::Stage s(scale, {600, 800});
        ui::Layer& layer = s.scene.AddLayer();
        layer.SetRoot<SettingsCard>(*type, WidgetLook{}, SaveWave({}));
        const ui::Size size = layer.Measure({SettingsCard::kWidth, ui::kUnbounded});
        CHECK(size.w == 320 && size.h <= 768 - 48 - 2 * 12);
        // With less it scrolls.
        layer.SetBounds({0, 0, SettingsCard::kWidth, 300});
        s.scene.Layout();
        std::vector<ui::ScrollView*> scrolls;
        PanelOnItsOwn::Collect<ui::ScrollView>(layer.Root(), nullptr, &scrolls);
        CHECK(scrolls.size() == 1 && scrolls[0]->Bounds().Bottom() <= 300 && scrolls[0]->Content().GetSize().h > scrolls[0]->GetSize().h);
    }
}

// What every widget has on its card, whatever its type.
TEST(WidgetCardChangesTheLook) {
    DotType type;
    ui::Stage s(1, {600, 800});
    ui::Layer& layer = s.scene.AddLayer();
    auto& card = layer.SetRoot<SettingsCard>(type, WidgetLook{}, json::Value::Object());
    layer.SetBounds({0, 0, SettingsCard::kWidth, 700});
    s.scene.Layout();
    WidgetLook look;
    bool done = false;
    int removed = 0, closed = 0;
    card.onChange = [&](const WidgetLook& now, const json::Value&, bool complete) { look = now, done = complete; };
    card.onRemove = [&] { ++removed; };
    card.onClose = [&] { ++closed; };

    std::vector<ui::Slider*> sliders;
    std::vector<ui::Toggle*> switches;
    std::vector<ui::IconButton*> buttons;
    std::vector<ui::Label*> labels;
    PanelOnItsOwn::Collect<ui::Slider>(layer.Root(), nullptr, &sliders);
    PanelOnItsOwn::Collect<ui::Toggle>(layer.Root(), nullptr, &switches);
    PanelOnItsOwn::Collect<ui::IconButton>(layer.Root(), L"关闭", &buttons);
    PanelOnItsOwn::Collect<ui::Label>(layer.Root(), nullptr, &labels);
    CHECK(sliders.size() == 1 && switches.size() == 3 && buttons.size() == 1 && labels.at(0)->Text() == Tr(Str::Waveform));
    CHECK(sliders[0]->Tip() == L"100%");
    ui::Call(sliders[0]->onChange, 0.0f);
    CHECK(ui::Near(look.opacity, 0.1f) && !done && sliders[0]->Tip() == L"10%");  // never out of sight altogether
    ui::Call(sliders[0]->onCommit, 0.5f);
    CHECK(ui::Near(look.opacity, 0.55f) && done && sliders[0]->Tip() == L"55%");
    const auto flip = [&](size_t i) {
        s.Run(1);
        s.Click(switches[i]->WindowBounds().Center());
    };
    flip(0);
    CHECK(look.background && !look.hideOverFullScreen && !look.hideFromCapture);
    flip(1);
    CHECK(look.background && look.hideOverFullScreen && !look.hideFromCapture);
    flip(2);
    flip(0);
    CHECK(!look.background && look.hideOverFullScreen && look.hideFromCapture && ui::Near(look.opacity, 0.55f));
    CHECK(switches[2]->Parent()->Tip() == L"叠层打开时不生效");

    card.SetStatus({L"安静", L"很久了"});
    CHECK(labels[1]->Text() == L"安静" && labels[1]->Tip() == L"很久了");
    card.SetStatus({});
    CHECK(labels[1]->Text().empty() && labels[1]->Tip().empty());
    s.Run(1);
    s.Click(buttons[0]->WindowBounds().Center());
    CHECK(closed == 1 && removed == 0);
    // The last thing on it, as wide as everything above.
    const ui::View& remove = *switches[2]->Parent()->Parent()->Parent()->Children().back();
    CHECK(remove.GetSize().w == SettingsCard::kWidth - 32);
    s.Run(1);
    s.Click(remove.WindowBounds().Center());
    CHECK(removed == 1);
}
