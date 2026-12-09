#include <cmath>
#include <memory>

#include "check.h"
#include "ui/controls.h"
#include "ui/panel_frame.h"
#include "ui_stage.h"

using namespace mixbar::ui;

namespace {

// A panel at 100, 80 of 200 by 180, and what its owner was told.
struct FrameStage : Stage {
    Layer& layer = scene.AddLayer();
    PanelFrame& frame = layer.SetRoot<PanelFrame>(L"面板");
    int grabs = 0, drags = 0, drops = 0, collapses = 0, closes = 0;
    unsigned sides = 99;

    explicit FrameStage(float scale = 1) : Stage(scale) {
        layer.SetBounds({100, 80, 200, 180});
        frame.onGrab = [this](unsigned s, Point) { ++grabs, sides = s; };
        frame.onDrag = [this](Point) { ++drags; };
        frame.onDrop = [this] { ++drops; };
        frame.onCollapse = [this] { ++collapses; };
        frame.onClose = [this] { ++closes; };
        scene.Layout();
    }
};

}  // namespace

// What makes dragging a panel cheap: it is moved, not drawn. Also at scales where its size in DIPs has no exact
// value, and from any place to any other.
TEST(UiMovingALayerNeverDrawsItAgain) {
    for (const float scale : {1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.25f}) {
        Stage s(scale, {3000, 2000});
        Layer& layer = s.Add({81.3f, 40.7f, 361.1f, 433.9f});
        layer.SetOutset(37);
        s.Drawn();
        const Size size{layer.Bounds().w, layer.Bounds().h};
        for (int i = 0; i < 2000; ++i) {
            const Point at{std::fmod(i * 7.31f, 2400.0f), std::fmod(i * 3.77f, 1500.0f)};
            if (i % 2) layer.SetPosition(at);
            else layer.SetBounds({at.x, at.y, size.w, size.h});
            CHECK(layer.Dirty().Empty());
            CHECK(OnPixel(layer.Bounds().x, scale) && OnPixel(layer.Bounds().y, scale));
        }
        CHECK(layer.Bounds().w == size.w && layer.Bounds().h == size.h);
    }
}

TEST(UiALayerCanBeReachedFromOutside) {
    Stage s;
    Layer& layer = s.Add({100, 100, 100, 100});
    auto& probe = layer.SetRoot<Probe>();
    s.scene.PointerMove({95, 150});
    CHECK(!s.scene.HoveredView());
    layer.SetReach(6);
    Layer* pressed = nullptr;
    s.scene.onPress = [&](Layer* l) { pressed = l; };
    s.Click({95, 150});
    CHECK(pressed == &layer);
    CHECK(!probe.Did("press"));  // the view decides for itself what it has out there
}

TEST(UiAClickBesideEverythingIsReported) {
    Stage s;
    Layer& layer = s.Add({100, 100, 100, 100});
    auto& probe = layer.SetRoot<Probe>();
    int away = 0;
    s.scene.onClickAway = [&] { ++away; };
    s.Click({20, 20});
    CHECK(away == 1);
    s.Click({150, 150});
    CHECK(away == 1);
    // Only if it began and ended there.
    s.scene.PointerDown({20, 20});
    s.scene.PointerUp({150, 150});
    s.scene.PointerDown({150, 150});
    s.scene.PointerUp({20, 20});
    CHECK(away == 1 && probe.Did("release"));
    s.scene.PointerDown({20, 20});
    s.scene.PointerLost();
    s.scene.PointerUp({20, 20});
    CHECK(away == 1);
    // A list that is open is closed by it, and that is all.
    s.scene.OpenPopup(std::make_unique<Probe>(80.0f, 60.0f), {100, 100, 100, 20}, theme::kPopupShadow, nullptr);
    s.Click({20, 20});
    CHECK(away == 1 && !s.scene.Popup());
    s.Click({20, 20});
    CHECK(away == 2);
    s.Run(0.3);  // the list has faded
    // It may take everything away, the layer and the function itself included.
    s.scene.onClickAway = [&] {
        s.scene.RemoveLayer(layer);
        s.scene.onClickAway = nullptr;
    };
    s.Click({20, 20});
    CHECK(s.scene.Layers().empty());
}

TEST(UiAPanelIsGrabbedByItsTitleBarAndItsEdges) {
    FrameStage s;
    const auto at = [&](float x, float y) { return s.frame.SidesAt({x, y}); };
    CHECK(at(100, 24) == 0 && at(100, 100) == 0);
    CHECK(at(-5, 100) == kLeft && at(2, 100) == kLeft && at(4, 100) == 0);
    CHECK(at(203, 100) == kRight && at(100, 184) == kBottom && at(100, -3) == kTop);
    CHECK(at(-3, -3) == (kLeft | kTop) && at(204, 10) == (kRight | kTop) && at(190, 183) == (kRight | kBottom) && at(5, 185) == (kLeft | kBottom));
    CHECK(at(-7, 100) == 0 && at(207, 187) == 0);

    s.scene.PointerMove({97, 170});
    CHECK(s.scene.CurrentCursor() == Cursor::SizeWE);
    s.scene.PointerDown({97, 170});
    CHECK(s.grabs == 1 && s.sides == kLeft);
    // The edge stays in the hand, and the pointer says so, wherever it goes.
    s.scene.PointerMove({180, 190});
    CHECK(s.drags == 1 && s.scene.CurrentCursor() == Cursor::SizeWE);
    s.scene.PointerUp({180, 190});
    CHECK(s.drops == 1);

    s.time += 1;
    s.scene.PointerDown({180, 100});  // the title bar
    CHECK(s.grabs == 2 && s.sides == 0 && s.scene.CurrentCursor() == Cursor::Arrow);
    s.scene.PointerLost();
    CHECK(s.drops == 2);  // dropped where it is
    s.time += 1;
    s.Click({180, 200});  // between the controls
    CHECK(s.grabs == 2 && s.drops == 2);
}

TEST(UiAFoldedPanelChangesOnlyItsWidth) {
    FrameStage s;
    s.frame.SetCollapsed(true);
    s.layer.SetBounds({100, 80, 200, PanelFrame::kTitleHeight});
    s.scene.Layout();
    CHECK(s.frame.SidesAt({-3, 24}) == kLeft && s.frame.SidesAt({203, 38}) == kRight);
    CHECK(s.frame.SidesAt({100, -3}) == 0 && s.frame.SidesAt({100, 50}) == 0);
    // Just beside the bar is still the panel, so a click that misses by a hair does not go away.
    bool away = false;
    s.scene.onClickAway = [&] { away = true; };
    s.Click({200, 80 + PanelFrame::kTitleHeight + 3});
    CHECK(!away && s.grabs == 0);
}

TEST(UiADoubleClickOnTheTitleBarFoldsThePanel) {
    FrameStage s;
    s.Click({180, 100});
    s.Click({180, 100});
    CHECK(s.collapses == 1 && s.grabs == 1);
    s.time += 1;
    s.Click({100 + 200 - 6 - 28 - 2 - 14, 100});  // the chevron
    s.Click({100 + 200 - 6 - 14, 100});
    CHECK(s.collapses == 2 && s.closes == 1 && s.grabs == 1);
}

// Folding covers the content and unfolding uncovers it: it has its full height all the way, and is gone after.
TEST(UiFoldingDoesNotSqueezeTheContent) {
    FrameStage s;
    auto content = std::make_unique<Probe>();
    Probe* probe = content.get();
    s.frame.SetContent(std::move(content));
    s.scene.Layout();
    const float height = probe->Bounds().h;
    CHECK(Near(height, 180 - PanelFrame::kTitleHeight - 1));  // the panel's edge below

    View* body = probe->Parent();
    s.frame.RetireContent();
    s.frame.SetCollapsed(true);
    s.frame.GlideTo({100, 80, 200, PanelFrame::kTitleHeight}, 0.2f);
    float last = 181;
    for (int i = 0; i < 15; ++i) {
        s.Run(0.01);
        CHECK(s.layer.Bounds().h <= last);
        last = s.layer.Bounds().h;
        CHECK(probe->Bounds().h == height);
    }
    CHECK(last < 100 && last > PanelFrame::kTitleHeight);
    s.Run(0.2);
    CHECK(s.layer.Bounds().h == PanelFrame::kTitleHeight && body->Children().empty());
    CHECK(s.Still());

    content = std::make_unique<Probe>();
    probe = content.get();
    s.frame.SetCollapsed(false);
    s.frame.SetContent(std::move(content));
    s.frame.GlideTo({100, 80, 200, 180}, 0.2f);
    s.Run(0.03);
    CHECK(s.layer.Bounds().h < 180 && probe->Bounds().h == height);
    // Taken hold of on the way, it is where it was going.
    s.frame.EndGlide();
    s.scene.Layout();
    CHECK(s.layer.Bounds() == (Rect{100, 80, 200, 180}) && probe->Bounds().h == height);
    CHECK(s.Run(0.1) <= 1);
}

// What is on the title bar sits at its right end, gives way to the title, and goes with the content.
TEST(UiATitleBarHoldsAChoiceOfItsPanel) {
    FrameStage s;
    auto bar = std::make_unique<DropDown>(std::vector<Choice>{{L"甲"}, {L"一个名字特别特别特别长的播放器"}}, 0);
    DropDown& choice = *bar;
    choice.SetCompact(true);
    s.frame.SetContent(std::make_unique<Probe>());
    s.frame.SetBar(std::move(bar));
    s.scene.Layout();
    const Rect narrow = choice.WindowBounds();
    CHECK(narrow.h < PanelFrame::kTitleHeight && Near(narrow.Center().y, 80 + PanelFrame::kTitleHeight / 2, 0.5f));
    choice.SetSelected(1);
    s.scene.Layout();
    const Rect wide = choice.WindowBounds();
    CHECK(wide.Right() == narrow.Right() && wide.w > narrow.w && wide.x > 100 + 16 + 12);
    // The bar is still for grabbing beside it.
    s.Click({120, 100});
    CHECK(s.grabs == 1 && !choice.IsOpen());
    s.time += 1;
    s.Click(wide.Center());
    CHECK(choice.IsOpen() && s.grabs == 1);
    s.scene.ClosePopup();
    s.Run(0.3);

    View* holder = choice.Parent();
    s.frame.RetireContent();
    s.Click(wide.Center());
    CHECK(!s.scene.Popup());
    s.time += 1;
    s.frame.SetCollapsed(true);
    s.frame.GlideTo({100, 80, 200, PanelFrame::kTitleHeight}, 0.2f);
    s.Run(0.3);
    CHECK(holder->Children().empty());
}

// Once the content has been retired, nothing in it calls back: not the slider that is in the hand at that
// moment, and not a button that is clicked while the panel fades.
TEST(UiRetiredContentAnswersNobody) {
    FrameStage s;
    auto column = std::make_unique<Column>();
    auto& slider = column->Add<Slider>(0.5f);
    auto& button = column->Add<Button>(L"按钮");
    int calls = 0;
    slider.onChange = slider.onCommit = [&](float) { ++calls; };
    button.onClick = [&] { ++calls; };
    s.frame.SetContent(std::move(column));
    s.scene.Layout();
    const Point on = slider.WindowBounds().Center(), click = button.WindowBounds().Center();
    s.Click(click);
    CHECK(calls == 1);
    s.scene.PointerDown(on);
    s.scene.PointerMove({on.x + 20, on.y});
    CHECK(calls >= 2);
    const int before = calls;
    s.frame.RetireContent();
    s.scene.PointerMove({on.x + 40, on.y});
    s.scene.PointerUp({on.x + 40, on.y});
    s.Click(click);
    s.scene.PointerWheel(on, 1);
    s.Run(0.3);
    CHECK(calls == before);
}
