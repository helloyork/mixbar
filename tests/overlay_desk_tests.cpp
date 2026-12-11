// The overlay without a window: a pointer, a clock, and panels that write down what is done with them.
#include <windows.h>

#include <algorithm>
#include <memory>
#include <string>

#include "check.h"
#include "overlay/desk.h"
#include "overlay/samples.h"
#include "ui/controls.h"
#include "ui/notice.h"
#include "ui_stage.h"

using namespace mixbar;
using namespace mixbar::overlay;
using ui::Layer;
using ui::PanelFrame;
using ui::Stage;

namespace {

struct NoNotices : ui::Notices {
    void Show(const ui::Notice&) override {}
};
struct FakeShell : Shell {
    void ToggleOverlay() override {}
    void ShowPanel(const std::wstring&) override {}
    void ToggleWidgets() override {}
    bool WidgetsShown() const override { return false; }
};

// S Start, s Stop, V CreateView, v DestroyView, r Refresh. It checks the order the header promises.
class Recorder : public Panel {
public:
    Recorder(Services& services, PanelInfo info) : Panel(services, std::move(info)) {}

    void Start() override { Note('S', !running && !viewed), running = true; }
    void Stop() override { Note('s', running && !viewed), running = false; }
    std::unique_ptr<ui::View> CreateView() override {
        Note('V', running && !viewed);
        viewed = true;
        auto content = std::make_unique<ui::Column>();
        slider = &content->Add<ui::Slider>(0.5f);
        slider->onChange = [this](float) { Note('c', viewed); };
        return content;
    }
    void DestroyView() override { Note('v', viewed), viewed = false; }
    void Refresh() override { Note('r', viewed); }

    std::string log;
    bool running = false, viewed = false;
    ui::Slider* slider = nullptr;
    // What happened since the last time, without the refreshes unless asked.
    std::string Since(bool refreshes = false) {
        std::string s = std::exchange(log, {});
        if (!refreshes) std::erase(s, 'r');
        return s;
    }

private:
    void Note(char what, bool right) {
        CHECK(right);
        log += what;
    }
};

constexpr Screen kFullHd{1920, 1080, 96};

struct DeskStage {
    Store settings, state;
    NoNotices notices;
    FakeShell shell;
    Services services{settings, state, notices, shell};
    Panels panels;
    std::unique_ptr<Stage> stage;
    std::unique_ptr<Desk> desk;
    Recorder *a, *b, *c;
    int away = 0;

    DeskStage() {
        a = Add({.id = L"a", .title = Str::AppVolume, .glyph = 0xE767, .intent = Intent::Control, .size = {360, 400}, .least = {240, 140}});
        b = Add({.id = L"b", .title = Str::SoundHistory, .glyph = 0xE9D9, .intent = Intent::Diagnose, .size = {400, 300}, .least = {240, 140}, .refresh = 0.1f});
        c = Add({.id = L"c", .title = Str::ReplayBuffer, .glyph = 0xE7C8, .intent = Intent::Capture, .size = {300, 200}, .least = {200, 120}});
        Restart();
    }
    Recorder* Add(PanelInfo info) {
        auto panel = std::make_unique<Recorder>(services, std::move(info));
        Recorder* p = panel.get();
        panels.Add(std::move(panel));
        return p;
    }

    // Mixbar ends and starts again: what is left is what was written.
    void Restart() {
        desk.reset();
        stage = std::make_unique<Stage>(1.0f, ui::Size{1920, 1080});
        desk = std::make_unique<Desk>(stage->scene, state, panels);
        desk->onClickAway = [this] { ++away; };
        desk->StartPanels();
    }
    void Show(const Screen& screen = kFullHd) {
        stage->scene.Resize(screen.InDips(), screen.Scale());
        desk->Show(screen);
        Settle();
    }
    void Hide() {
        desk->Leave(0.09f);
        Settle();
        desk->Clear();
    }
    void Settle() { stage->Run(0.4); }

    // The layer of the open panel with this title, found by what is on the scene.
    Layer* LayerOf(const Recorder& p) const {
        for (const auto& layer : stage->scene.Layers())
            if (p.slider && p.viewed && p.slider->GetLayer() == layer.get()) return layer.get();
        return nullptr;
    }
    Rect Bounds(const Recorder& p) const {
        const Layer* layer = LayerOf(p);
        return layer ? layer->Bounds() : Rect{};
    }
    void Press(Point at) {
        stage->time += 1;  // no double click with whatever was before
        stage->scene.PointerDown(at);
    }
    // In steps, as a hand moves.
    void DragTo(Point from, Point to) {
        for (int i = 1; i <= 40; ++i) {
            stage->time += 0.008;
            stage->scene.PointerMove({from.x + (to.x - from.x) * i / 40, from.y + (to.y - from.y) * i / 40});
        }
    }
    void Drag(Point from, Point to) {
        Press(from);
        DragTo(from, to);
        stage->scene.PointerUp(to);
        Settle();
    }
    void Click(Point at) {
        stage->time += 1;
        stage->Click(at);
        Settle();
    }
    // The buttons of the rail, from the top.
    Point RailButton(int index) const {
        const Rect rail = stage->scene.Layers()[1]->Bounds();
        // One panel to a group here, so there is a line between any two.
        return {rail.Center().x, rail.y + 6 + 29 + index * (58 + 2 + 9 + 2)};
    }
    Point Chevron(const Recorder& p) const { return {Bounds(p).Right() - 6 - 28 - 2 - 14, Bounds(p).y + 20}; }
    Point CloseButton(const Recorder& p) const { return {Bounds(p).Right() - 6 - 14, Bounds(p).y + 20}; }
    std::vector<Placed> Places(const Screen& screen = kFullHd) { return LoadPlaces(state.Section(L"overlay"), screen); }
    Placed PlaceOf(const wchar_t* id, const Screen& screen = kFullHd) {
        for (const Placed& p : Places(screen))
            if (p.id == id) return p;
        return {};
    }
    std::vector<std::wstring> Open() { return LoadOpen(state.Section(L"overlay")).value_or(std::vector<std::wstring>{L"never"}); }
};

using Ids = std::vector<std::wstring>;

}  // namespace

TEST(DeskTheRailOpensAndClosesPanels) {
    DeskStage s;
    CHECK(s.Open() == Ids{L"never"});
    s.Show();
    s.Click(s.RailButton(0));
    CHECK(s.a->Since(true) == "SVr" && s.Bounds(*s.a) == (Rect{100, 12, 360, 400}));
    CHECK(s.Open() == Ids{L"a"});
    s.Click(s.RailButton(1));
    CHECK(s.Bounds(*s.b) == (Rect{472, 12, 400, 300}));
    CHECK((s.Open() == Ids{L"a", L"b"}));
    s.Click(s.RailButton(0));
    CHECK(s.a->Since(true) == "vs" && s.b->Since() == "SV");
    CHECK(s.Open() == Ids{L"b"});
    CHECK(s.away == 0);
    // It opens where it was.
    s.Click(s.RailButton(0));
    CHECK(s.Bounds(*s.a) == (Rect{100, 12, 360, 400}));
}

// The gear of the settings is the last button, whatever order the panels were added in.
TEST(DeskTheSettingsAreAtTheBottomOfTheRail) {
    DeskStage s;
    Recorder* gear = s.Add({.id = L"settings", .title = Str::Settings, .glyph = 0xE713, .intent = Intent::Settings, .size = {380, 300}});
    Recorder* watch = s.Add({.id = L"w", .title = Str::LiveSources, .glyph = 0xE718, .intent = Intent::Watch, .size = {300, 200}});
    s.Restart();
    s.Show();
    s.Click(s.RailButton(4));
    CHECK(s.desk->IsOpen(*gear) && !s.desk->IsOpen(*watch));
    s.Click(s.RailButton(3));
    CHECK(s.desk->IsOpen(*watch));
}

namespace {

// Every text of the labels and tips in the scene.
std::vector<std::wstring> Words(ui::Scene& scene) {
    std::vector<std::wstring> words;
    const auto walk = [&](const auto& self, ui::View& v) -> void {
        if (const auto* label = dynamic_cast<ui::Label*>(&v)) words.push_back(label->Text());
        if (!v.Tip().empty()) words.push_back(v.Tip());
        for (const auto& child : v.Children()) self(self, *child);
    };
    for (const auto& layer : scene.Layers()) walk(walk, layer->Root());
    return words;
}
size_t Count(ui::Scene& scene, const std::wstring& text) {
    const std::vector<std::wstring> words = Words(scene);
    return static_cast<size_t>(std::count(words.begin(), words.end(), text));
}

}  // namespace

// Another language from the settings: the rail and the title bars say it at once, and what was open stays open, its views
// made anew in the new words. A word for the rail where the title is too long for it, with the title as its tip.
TEST(DeskSaysItAgainInAnotherLanguage) {
    DeskStage s;
    Recorder* mixer = s.Add({.id = L"v", .title = Str::AppVolume, .railName = Str::RailAppVolume, .glyph = 0xE767, .size = {300, 300}});
    s.Restart();
    s.Show();
    s.desk->Open(*s.a);
    s.desk->Open(*mixer);
    s.Settle();
    // Two title bars; on the rail the Chinese title is the word, so no tip.
    CHECK(Count(s.stage->scene, L"应用音量") == 2 && Count(s.stage->scene, L"关闭") == 2 && !Count(s.stage->scene, L"App volume"));
    s.a->Since();
    mixer->Since();
    SetLanguage(Language::English);
    s.desk->Retell();
    s.Settle();
    CHECK(s.a->Since() == "vV" && mixer->Since() == "vV" && s.b->Since().empty());
    // Two title bars and the tip of "Volume" on the rail.
    CHECK(Count(s.stage->scene, L"App volume") == 3 && Count(s.stage->scene, L"Close") == 2 && !Count(s.stage->scene, L"应用音量"));
    CHECK(s.desk->IsOpen(*s.a) && s.desk->IsOpen(*mixer) && s.Bounds(*s.a).w == 360);
    s.desk->Open(*s.b);
    s.Settle();
    CHECK(s.desk->IsOpen(*s.b) && Count(s.stage->scene, L"Sound history") == 1);
    // While the overlay is away there is nothing to tell; the next time it comes it speaks the new language.
    s.Hide();
    SetLanguage(Language::Chinese);
    s.desk->Retell();
    s.Show();
    CHECK(Count(s.stage->scene, L"应用音量") == 2 && !Count(s.stage->scene, L"App volume"));
}

// What dims the screen is the layer at the back, and the background says how dark it is: at once, and the next time too.
TEST(DeskTheVeilIsAsDarkAsItIsTold) {
    DeskStage s;
    s.Show();
    const auto veil = [&] { return s.stage->scene.Layers().front()->Fill(); };
    CHECK(veil() == ui::Black(LookOf(Background::Dim).veil));
    s.desk->SetVeil(0.3f);
    CHECK(veil() == ui::Black(0.3f));
    s.Hide();
    s.desk->SetVeil(0.2f);
    CHECK(s.stage->scene.Layers().empty());
    s.Show();
    CHECK(veil() == ui::Black(0.2f));
}

TEST(DeskTheRailBringsACoveredPanelForward) {
    DeskStage s;
    s.Show();
    s.desk->Open(*s.a);
    s.desk->Open(*s.b);
    s.Settle();
    s.Drag({524, 30}, {224, 130});  // b over a
    s.a->Since(), s.b->Since();
    s.Click(s.RailButton(0));
    CHECK(s.a->Since().empty());
    CHECK(s.stage->scene.Layers().back().get() == s.LayerOf(*s.a));
    CHECK(s.Places().back().id == L"a");
    s.Click(s.RailButton(0));  // nothing covers it now
    CHECK(s.a->Since() == "vs");
}

TEST(DeskPanelsThatWereOpenedAloneStepAsideForEachOther) {
    DeskStage s;
    s.Show();
    for (int i : {0, 0, 1}) s.Click(s.RailButton(i));
    CHECK(s.Bounds(*s.b) == (Rect{100, 12, 400, 300}));
    s.Drag({499, 100}, {559, 100});  // wider
    s.Click(s.RailButton(0));        // its place is taken
    CHECK(s.Bounds(*s.b) == (Rect{100, 12, 460, 300}) && s.Bounds(*s.a) == (Rect{572, 12, 360, 400}));
    s.Click(s.RailButton(1));
    s.Click(s.RailButton(0));
    s.Click(s.RailButton(0));
    s.Click(s.RailButton(1));
    CHECK(s.Bounds(*s.b) == (Rect{100, 12, 460, 300}) && s.Bounds(*s.a) == (Rect{572, 12, 360, 400}));
    s.Drag({624, 30}, {624, 60});  // a little lower, so that both title bars are seen: that is the user's choice
    s.Click(s.RailButton(1));
    s.Drag({624, 60}, {182, 100});
    const Rect chosen = s.Bounds(*s.a);
    s.Click(s.RailButton(1));
    CHECK(s.Bounds(*s.a) == chosen && s.Bounds(*s.b) == (Rect{100, 12, 460, 300}));
}

TEST(DeskPanelsRunFromTheStartToTheEndWhetherSeenOrNot) {
    DeskStage s;
    s.Show();
    s.desk->Open(*s.a);
    s.desk->Open(*s.c);
    s.Hide();
    CHECK(s.a->Since() == "SVv" && s.a->running);
    CHECK(s.stage->scene.Layers().empty() && s.stage->Still());
    s.Show();
    s.Hide();
    CHECK(s.a->Since() == "Vv");
    s.Restart();
    CHECK(s.a->Since() == "sS" && s.c->running && !s.b->running);
    CHECK((s.Open() == Ids{L"a", L"c"}));
    s.desk.reset();
    CHECK(!s.a->running && !s.c->running);
    CHECK((s.Open() == Ids{L"a", L"c"}));  // Mixbar's end closes no panel
}

TEST(DeskDraggingIsFollowedAndRememberedWhenItEnds) {
    DeskStage s;
    s.Show();
    s.desk->Open(*s.a);
    s.Settle();
    const std::string before = json::Dump(s.state.Root());
    s.stage->Drawn();
    s.Press({224, 30});
    s.DragTo({224, 30}, {724, 330});
    CHECK(s.Bounds(*s.a) == (Rect{600, 312, 360, 400}));
    for (const auto& layer : s.stage->scene.Layers()) CHECK(layer->Dirty().Empty());  // moved, not drawn
    CHECK(json::Dump(s.state.Root()) == before);
    s.stage->scene.PointerUp({724, 330});
    CHECK(s.PlaceOf(L"a").bounds == (Rect{600, 312, 360, 400}));
    s.Restart();
    s.Show();
    CHECK(s.Bounds(*s.a) == (Rect{600, 312, 360, 400}));
}

TEST(DeskGuidesAreThereOnlyWhileAPanelIsHeld) {
    DeskStage s;
    s.Show();
    s.desk->Open(*s.a);
    s.desk->Open(*s.b);
    s.Settle();
    s.Drag({524, 30}, {924, 600});  // b somewhere else
    const size_t layers = s.stage->scene.Layers().size();
    s.Press({924, 600});
    s.DragTo({924, 600}, {528, 600});  // its left at 476, four from a gap beside a... which it is below
    s.DragTo({528, 600}, {156, 600});  // its left at 104: the room's edge, and in line with a
    s.stage->Run(0.1);  // it came there fast, and has stopped
    CHECK(s.Bounds(*s.b).x == 100);
    CHECK(s.stage->scene.Layers().size() == layers + 2);
    CHECK(s.stage->scene.Layers().back()->Fill().has_value());
    s.stage->scene.PointerUp({156, 600});
    CHECK(s.stage->scene.Layers().size() == layers);
}

// Past the screen's edge and let go there: it glides back inside, and that is what is remembered.
TEST(DeskADroppedPanelComesBackInside) {
    DeskStage s;
    s.Show();
    s.desk->Open(*s.a);
    s.Settle();
    s.Press({224, 30});
    s.DragTo({224, 30}, {1900, 1070});
    CHECK(s.Bounds(*s.a).x == 1776);
    s.stage->scene.PointerUp({1900, 1070});
    CHECK(s.PlaceOf(L"a").bounds == (Rect{1548, 668, 360, 400}));
    // Taken again on the way: from where it is seen.
    s.stage->time += 0.02;
    const double now = s.stage->time;
    const float seen = s.LayerOf(*s.a)->X().At(now);
    CHECK(seen > 1548 && seen < 1776);
    s.stage->scene.PointerDown({1700, 690});
    CHECK(std::fabs(s.Bounds(*s.a).x - seen) <= 1);
    s.stage->scene.PointerUp({1700, 690});
    CHECK(s.Bounds(*s.a) == (Rect{1548, 668, 360, 400}));
}

TEST(DeskResizingIsRememberedAndStopsAtTheLeast) {
    DeskStage s;
    s.Show();
    s.desk->Open(*s.a);
    s.Settle();
    s.Drag({462, 414}, {724, 600});
    CHECK(s.Bounds(*s.a) == (Rect{100, 12, 622, 586}));
    s.Drag({724, 600}, {124, 20});
    CHECK(s.Bounds(*s.a) == (Rect{100, 12, 240, 140}));
    CHECK(s.PlaceOf(L"a").bounds == (Rect{100, 12, 240, 140}));
    CHECK(s.a->Since() == "SV");  // the same view all along
}

TEST(DeskAFoldedPanelHasNoViewAndKeepsItsHeight) {
    DeskStage s;
    s.Show();
    s.desk->Open(*s.b);
    s.Settle();
    CHECK(s.b->Since(true) == "SVrrrr");  // at once, and then every tenth of a second
    Layer* layer = s.LayerOf(*s.b);
    s.Click(s.Chevron(*s.b));
    CHECK(s.b->Since() == "v" && s.b->running);
    CHECK(layer->Bounds().h == PanelFrame::kTitleHeight && layer->Bounds().w == 400);
    CHECK(s.PlaceOf(L"b").collapsed && s.PlaceOf(L"b").bounds.h == 300);
    CHECK(s.stage->Still());  // nothing to refresh
    // Moved as a bar, and made wider.
    s.Drag({224, 30}, {624, 1010});
    s.Drag({layer->Bounds().Right() + 2, layer->Bounds().y + 24}, {layer->Bounds().Right() + 52, layer->Bounds().y + 24});
    CHECK(layer->Bounds().w == 450 && s.PlaceOf(L"b").bounds.h == 300);
    const Rect bar = layer->Bounds();
    s.Restart();
    s.Show();
    CHECK(s.b->Since() == "sS");  // still folded up
    layer = s.stage->scene.Layers().back().get();
    CHECK(layer->Bounds() == bar);
    // Near the bottom there is no room to unfold downwards. It comes up, and goes back where it was.
    s.stage->time += 1;
    s.stage->Click({bar.x + 100, bar.y + 20});
    s.stage->Click({bar.x + 100, bar.y + 20});
    s.Settle();
    CHECK(s.b->Since() == "V" && s.Bounds(*s.b) == (Rect{bar.x, 1068 - 300, 450, 300}));
    s.Click(s.Chevron(*s.b));
    CHECK(layer->Bounds() == bar);
}

TEST(DeskOpeningAFoldedPanelUnfoldsIt) {
    DeskStage s;
    s.Show();
    s.desk->Open(*s.a);
    s.Settle();
    s.Click(s.Chevron(*s.a));
    CHECK(!s.a->viewed);
    s.Click(s.RailButton(0));
    CHECK(s.a->viewed && s.Bounds(*s.a).h == 400);
    s.Click(s.Chevron(*s.a));
    s.desk->Open(*s.a);
    s.Settle();
    CHECK(s.a->viewed);
}

// Quickly, again and again, with everything still on its way.
TEST(DeskFoldingInAHurryEndsWhereItShould) {
    DeskStage s;
    s.Show();
    s.desk->Open(*s.a);
    s.Settle();
    Layer* layer = s.LayerOf(*s.a);
    const Point chevron = s.Chevron(*s.a);
    for (int i = 0; i < 7; ++i) {
        s.stage->Click(chevron);
        s.stage->Run(0.03 + 0.01 * i);
    }
    s.Settle();
    CHECK(!s.a->viewed && layer->Bounds() == (Rect{100, 12, 360, PanelFrame::kTitleHeight}));
    s.stage->Click(chevron);
    s.Settle();
    CHECK(s.a->viewed && layer->Bounds() == (Rect{100, 12, 360, 400}));
}

TEST(DeskTheLastTouchedPanelIsInFront) {
    DeskStage s;
    s.Show();
    for (Recorder* p : {s.a, s.b, s.c}) s.desk->Open(*p);
    s.Settle();
    const auto front = [&] { return s.stage->scene.Layers().back().get(); };
    CHECK(front() == s.LayerOf(*s.c));
    s.Click(s.a->slider->WindowBounds().Center());  // anywhere in it
    CHECK(front() == s.LayerOf(*s.a));
    Ids order;
    for (const Placed& p : s.Places()) order.push_back(p.id);
    CHECK((order == Ids{L"b", L"c", L"a"}));
    s.Restart();
    s.Show();
    CHECK(front() == s.LayerOf(*s.a));
}

TEST(DeskEscPutsADraggedPanelBack) {
    DeskStage s;
    s.Show();
    s.desk->Open(*s.a);
    s.Settle();
    CHECK(!s.desk->Escape());
    s.Press({224, 30});
    s.DragTo({224, 30}, {724, 330});
    CHECK(s.desk->Escape());
    // The button is still down. The pointer goes on, the panel does not.
    s.DragTo({724, 330}, {924, 500});
    s.stage->scene.PointerUp({924, 500});
    s.Settle();
    CHECK(s.Bounds(*s.a) == (Rect{100, 12, 360, 400}) && s.PlaceOf(L"a").bounds == (Rect{100, 12, 360, 400}));
    CHECK(!s.desk->Escape());
}

// One layer of its own, and something open that has to close first.
struct Visitor : Guests {
    ui::Scene* scene = nullptr;
    Layer* layer = nullptr;
    Screen screen;
    POINT origin{};
    int open = 0;
    std::string log;

    void Come(ui::Scene& s, const Screen& on, POINT at) override {
        log += 'c';
        scene = &s;
        layer = &s.AddLayer();
        screen = on, origin = at;
    }
    void Move(const Screen& on, POINT at) override { log += 'm', screen = on, origin = at; }
    void Go() override { log += 'g', layer = nullptr; }
    bool Dismiss() override { return open && open--; }
};

TEST(DeskGuestsComeAndGoWithIt) {
    DeskStage s;
    Visitor guest;
    s.desk->SetGuests(&guest);
    s.desk->Open(*s.a);
    CHECK(guest.log.empty());
    s.stage->scene.Resize(kFullHd.InDips(), 1);
    s.desk->Show(kFullHd, {-1920, 0});
    CHECK(guest.log == "c" && guest.scene == &s.stage->scene && guest.screen == kFullHd && guest.origin.x == -1920);
    // Over what dims the screen, and under the rail and the panels.
    CHECK(s.stage->scene.Layers()[1].get() == guest.layer && s.stage->scene.Layers().back().get() == s.LayerOf(*s.a));
    s.desk->MoveTo({2560, 1440, 144}, {0, 0});
    CHECK(guest.log == "cm" && guest.screen.dpi == 144 && guest.origin.x == 0);
    s.Hide();
    CHECK(guest.log == "cmg" && s.stage->scene.Layers().empty());
    s.desk.reset();
}

TEST(DeskWhatAGuestHasOpenClosesBeforeTheOverlay) {
    DeskStage s;
    Visitor guest;
    s.desk->SetGuests(&guest);
    s.Show();
    guest.open = 2;
    CHECK(s.desk->Escape());
    s.Click({1000, 900});
    CHECK(s.away == 0 && guest.open == 0);
    CHECK(!s.desk->Escape());
    s.Click({1000, 900});
    CHECK(s.away == 1);
    s.desk.reset();
}

TEST(DeskAClickOnNothingAsksToLeave) {
    DeskStage s;
    s.Show();
    s.desk->Open(*s.a);
    s.Settle();
    s.Click({1000, 900});
    CHECK(s.away == 1);
    s.Click({300, 300});
    s.Click({94, 300});  // between the rail and the panel, which can be grabbed from there
    CHECK(s.away == 1);
}

// The hotkey while a slider, or a panel, is in the hand.
TEST(DeskLeavingInTheMiddleOfADrag) {
    DeskStage s;
    s.Show();
    s.desk->Open(*s.a);
    s.Settle();
    const Point on = s.a->slider->WindowBounds().Center();
    s.Press(on);
    s.DragTo(on, {on.x + 50, on.y});
    s.a->Since();
    s.desk->Leave(0.09f);
    s.DragTo({on.x + 50, on.y}, {on.x + 90, on.y});
    s.stage->scene.PointerUp({on.x + 90, on.y});
    s.Settle();
    s.desk->Clear();
    CHECK(s.a->Since() == "v");

    s.Show();
    s.Press({224, 30});
    s.DragTo({224, 30}, {724, 330});
    s.desk->Leave(0.09f);
    s.Show();  // again, before it has gone
    s.stage->scene.PointerUp({724, 330});
    CHECK(s.Bounds(*s.a) == (Rect{100, 12, 360, 400}));
    CHECK(s.a->Since() == "VvV");
}

TEST(DeskAPanelCanCloseWhileItIsHeld) {
    DeskStage s;
    s.Show();
    s.desk->Open(*s.a);
    s.Settle();
    s.Press({224, 30});
    s.DragTo({224, 30}, {424, 200});
    s.desk->Close(*s.a);
    s.DragTo({424, 200}, {624, 200});
    s.stage->scene.PointerUp({624, 200});
    s.Settle();
    CHECK(s.a->Since() == "SVvs" && s.stage->Still());
}

// Another resolution, another scaling, a small screen and back: everything inside, and the first arrangement as
// it was.
TEST(DeskAnotherScreenAndBack) {
    DeskStage s;
    s.Show();
    for (Recorder* p : {s.a, s.b, s.c}) s.desk->Open(*p);
    s.Settle();
    s.Drag({224, 30}, {1724, 800});
    s.Click(s.Chevron(*s.c));
    const std::vector<Placed> before = s.Places();
    const Rect a = s.Bounds(*s.a), b = s.Bounds(*s.b);
    for (const Screen& screen : {Screen{1366, 768, 120}, Screen{3840, 2160, 192}, Screen{1080, 1920, 96}, Screen{640, 480, 96}}) {
        s.stage->scene.Resize(screen.InDips(), screen.Scale());
        s.desk->MoveTo(screen);
        s.Settle();
        const Rect room = RoomOn(screen.InDips());
        for (const Recorder* p : {s.a, s.b}) CHECK(room.Outset(1).Contains(s.Bounds(*p)) && !s.Bounds(*p).Empty());
        CHECK(s.Places() == before);
    }
    // Changed on a small one, which then has an arrangement of its own.
    const Screen laptop{1366, 768, 96};
    s.stage->scene.Resize(laptop.InDips(), laptop.Scale());
    s.desk->MoveTo(laptop);
    s.Settle();
    const Rect was = s.Bounds(*s.b);
    s.Drag({was.x + 250, was.y + 20}, {was.x + 300, was.y + 120});  // c lies over its left half
    CHECK(s.PlaceOf(L"b", laptop).bounds == was.Offset({50, 100}));
    s.stage->scene.Resize(kFullHd.InDips(), 1);
    s.desk->MoveTo(kFullHd);
    s.Settle();
    CHECK(s.Places() == before && s.Bounds(*s.a) == a && s.Bounds(*s.b) == b && !s.c->viewed);
    CHECK(s.a->Since() == "SV");  // the panels themselves noticed nothing
}

TEST(DeskPanelsOfAnotherVersionStayOpenInTheFile) {
    DeskStage s;
    overlay::SaveOpen(s.state.Section(L"overlay"), {L"later", L"a"});
    s.Restart();
    CHECK(s.a->running);
    s.Show();
    s.desk->Open(*s.b);
    s.desk->Close(*s.a);
    CHECK((s.Open() == Ids{L"later", L"b"}));
}

TEST(DeskWithoutPanelsOnlyDimsTheScreen) {
    Store state;
    Panels none;
    Stage stage(1, {1920, 1080});
    Desk desk(stage.scene, state, none);
    desk.StartPanels();
    desk.Show(kFullHd);
    stage.Run(0.3);
    CHECK(stage.scene.Layers().size() == 1);
    desk.Leave(0);
    desk.Clear();
    CHECK(stage.scene.Layers().empty() && stage.Still());
}

// The samples, as the overlay uses them.
TEST(DeskTheSamplePanelsKeepTheirSettings) {
    Store settings, state;
    NoNotices notices;
    FakeShell shell;
    Services services{settings, state, notices, shell};
    Panels panels;
    RegisterSamplePanels(services, panels);
    Stage stage(1, {1920, 1080});
    Desk desk(stage.scene, state, panels);
    desk.StartPanels();
    desk.Show(kFullHd);
    for (const auto& p : panels.All()) desk.Open(*p);
    stage.Run(1);
    CHECK(desk.IsOpen(*panels.Find(L"sample.recorder")));
    stage.Click({100 + 14 + 150, 12 + 40 + 16});  // the middle one of three
    CHECK(state.Root()[L"panels"][L"sample.settings"][L"style"].AsInt(-1) == 1);
    desk.StopPanels();
}
