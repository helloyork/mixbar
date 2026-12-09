#include "check.h"
#include "ui/controls.h"
#include "ui/scroll.h"
#include "ui_stage.h"

using namespace mixbar::ui;

// ---- what the pointer is on

TEST(UiPointerFindsTheFrontmostView) {
    Stage s;
    Layer& back = s.Add({0, 0, 200, 200});
    Layer& front = s.Add({100, 100, 200, 100});
    auto& a = back.SetRoot<Probe>();
    auto& b = front.SetRoot<Probe>();
    s.scene.PointerMove({50, 50});
    CHECK(s.scene.HoveredView() == &a);
    s.scene.PointerMove({150, 150});
    CHECK(s.scene.HoveredView() == &b);
    CHECK((b.last == Point{50, 50}));
    CHECK((b.lastWindow == Point{150, 150}));
    CHECK(a.log.back() == "leave");
    s.scene.BringToFront(back);
    s.scene.Layout();  // nothing moved but the layers
    CHECK(s.scene.HoveredView() == &a);

    // A layer that has faded, or lets the pointer through, is not there for it.
    back.FadeTo(0, 0.2f);
    s.scene.Layout();
    CHECK(s.scene.HoveredView() == &b);
    front.SetTakesPointer(false);
    s.scene.PointerMove({151, 150});
    CHECK(s.scene.HoveredView() == nullptr);
    // The colour behind an overlay is no more than that.
    s.Add({0, 0, 400, 300}).SetFill(Black(0.5f));
    s.scene.PointerMove({10, 250});
    CHECK(s.scene.HoveredView() == nullptr);
}

TEST(UiTextLetsThePointerThroughToWhatItIsOn) {
    Stage s;
    auto& card = s.Add({0, 0, 200, 100}).SetRoot<Card>();
    card.Add<Label>(L"标题");
    auto& b = card.Add<Button>(L"好");
    s.scene.PointerMove({5, 5});
    CHECK(s.scene.HoveredView() == &card);
    s.scene.Layout();
    s.scene.PointerMove(b.WindowBounds().Center());
    CHECK(s.scene.HoveredView() == &b);
    CHECK(card.Hovered());  // also when the pointer is on something in it
}

TEST(UiPointerFindsRowsThroughScrollingAndClipping) {
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
        Stage s(scale);
        Layer& layer = s.Add({10, 20, 200, 180});
        auto& column = layer.SetRoot<Column>();
        auto& scroll = column.Add<ScrollView>();
        scroll.SetHeight(100);
        auto& below = column.Add<Probe>(-1.0f, 40.0f);
        std::vector<Probe*> rows;
        for (int i = 0; i < 6; ++i) rows.push_back(&scroll.Content().Add<Probe>(-1.0f, 40.0f));
        s.scene.Layout();
        CHECK(Near(scroll.MaxOffset(), 140));

        s.scene.PointerMove({50, 20 + 10});
        CHECK(s.scene.HoveredView() == rows[0]);
        scroll.ScrollTo(60);
        // The row has gone from under a pointer that did not move.
        s.scene.Layout();
        CHECK(s.scene.HoveredView() == rows[1]);
        CHECK(rows[0]->log.back() == "leave");
        s.scene.PointerMove({50, 20 + 11});
        CHECK(Near(rows[1]->last.y, 31, 0.5f));
        CHECK(Near(rows[1]->last.x, 40, 0.5f));
        CHECK(Near(rows[1]->WindowBounds().y, 20 - 20, 0.5f));

        // The fourth row is at 60 to 100 now and the fifth at 100 to 140, cut off: there is `below`.
        s.scene.PointerMove({50, 20 + 99});
        CHECK(s.scene.HoveredView() == rows[3]);
        s.scene.PointerMove({50, 20 + 110});
        CHECK(s.scene.HoveredView() == &below);
        s.scene.PointerMove({50, 20 + 150});
        CHECK(s.scene.HoveredView() == nullptr);

        // As far as it goes, and no further.
        scroll.ScrollTo(1000);
        s.scene.PointerMove({50, 20 + 99});
        CHECK(s.scene.HoveredView() == rows[5]);
        CHECK(Near(scroll.Offset(), 140));
    }
}

TEST(UiPointerFindsWhatIsInAScrollViewInAScrollView) {
    Stage s;
    auto& outer = s.Add({0, 0, 200, 100}).SetRoot<ScrollView>();
    outer.Content().Add<Probe>(-1.0f, 80.0f);
    auto& inner = outer.Content().Add<ScrollView>();
    inner.SetHeight(60);
    auto& first = inner.Content().Add<Probe>(-1.0f, 50.0f);
    auto& second = inner.Content().Add<Probe>(-1.0f, 50.0f);
    outer.Content().Add<Probe>(-1.0f, 200.0f);
    s.scene.Layout();
    outer.ScrollTo(60);  // the inner one is at 20 to 80
    inner.ScrollTo(30);  // `first` ends 20 into it
    s.scene.PointerMove({50, 39});
    CHECK(s.scene.HoveredView() == &first);
    s.scene.PointerMove({50, 41});
    CHECK(s.scene.HoveredView() == &second);
    CHECK(Near(second.last.y, 1));
    s.scene.PointerMove({50, 81});
    CHECK(s.scene.HoveredView() != &second);
    // A turn goes to the inner one, and to the outer one when the inner one does not scroll.
    s.scene.PointerWheel({50, 41}, -0.25f);
    CHECK(inner.Offset() > 30 && outer.Offset() == 60);
}

// ---- a press holds on to the pointer

TEST(UiPressKeepsThePointerWhereverItGoes) {
    Stage s;
    auto& row = s.Add({100, 100, 200, 40}).SetRoot<Row>();
    auto& a = row.Add<Probe>(100.0f, 40.0f);
    auto& b = row.Add<Probe>(100.0f, 40.0f);
    s.scene.PointerDown({110, 110});
    CHECK(a.Pressed() && s.scene.Captured());
    for (const Point p : {Point{250, 120}, Point{-500, -300}, Point{4000, 120}}) {
        s.scene.PointerMove(p);
        CHECK((a.last == p - Point{100, 100}));
        CHECK(a.log.back() == "drag");
    }
    CHECK(b.log.empty());  // passed over, and not lit
    s.scene.PointerLeave();
    CHECK(a.Pressed() && a.Hovered());
    s.scene.PointerMove({250, 120});
    s.scene.PointerUp({250, 120});
    CHECK(a.log[a.log.size() - 2] == "release");
    CHECK(!a.Pressed() && !a.Hovered() && a.log.back() == "leave");
    CHECK(s.scene.HoveredView() == &b);  // without another move
}

TEST(UiPressBrokenOffBySystemIsNotARelease) {
    Stage s;
    auto& a = s.Add({0, 0, 100, 100}).SetRoot<Probe>();
    auto& button = s.Add({200, 0, 100, 40}).SetRoot<Button>(L"好");
    int clicks = 0;
    button.onClick = [&] { ++clicks; };
    s.scene.PointerDown({50, 50});
    s.scene.PointerLost();
    CHECK(a.log.back() == "cancel" && !a.Pressed());
    s.scene.PointerUp({50, 50});
    CHECK(!a.Did("release") && !a.Did("drop"));
    s.scene.PointerDown({250, 20});
    s.scene.PointerLost();
    s.scene.PointerUp({250, 20});
    CHECK(clicks == 0);
}

TEST(UiClickIsTakenBackByLeaving) {
    Stage s;
    auto& button = s.Add({0, 0, 100, 40}).SetRoot<Button>(L"好");
    int clicks = 0;
    button.onClick = [&] { ++clicks; };
    s.Click({50, 20});
    CHECK(clicks == 1);
    s.scene.PointerDown({50, 20});
    s.scene.PointerMove({50, 90});
    s.scene.PointerUp({50, 90});
    CHECK(clicks == 1);
    s.scene.PointerDown({50, 20});
    s.scene.PointerMove({50, 90});
    s.scene.PointerMove({50, 30});  // and back on it
    s.scene.PointerUp({50, 30});
    CHECK(clicks == 2);
}

TEST(UiClicksAreCounted) {
    Stage s;
    auto& a = s.Add({0, 0, 100, 100}).SetRoot<Probe>();
    s.Click({50, 50});
    CHECK(a.clicks == 1);
    s.time += 0.2;
    s.Click({52, 49});
    CHECK(a.clicks == 2);
    s.time += 0.2;
    s.Click({80, 50});  // somewhere else
    CHECK(a.clicks == 1);
    s.time += 1;
    s.Click({80, 50});  // too late
    CHECK(a.clicks == 1);
}

TEST(UiDisabledViewsDoNotAnswer) {
    Stage s;
    auto& card = s.Add({0, 0, 200, 100}).SetRoot<Card>();
    auto& a = card.Add<Probe>(-1.0f, 40.0f);
    a.SetEnabled(false);
    s.scene.PointerMove({50, 20});
    CHECK(a.log.back() == "reset" && s.scene.HoveredView() == &card);
    s.scene.PointerDown({50, 20});
    CHECK(!a.Pressed() && !a.Did("press") && !card.Pressed());  // and the press does not go to what is behind it
    s.scene.PointerUp({50, 20});

    a.SetEnabled(true);
    s.scene.PointerDown({50, 20});
    CHECK(a.Pressed());
    card.SetEnabled(false);  // in the middle of it, from further up
    CHECK(!a.Pressed() && !s.scene.Captured() && a.log.back() == "reset");
    s.scene.PointerUp({50, 20});
    CHECK(!a.Did("release") && !a.Did("cancel"));
}

TEST(UiPressSaysWhichLayerFirst) {
    Stage s;
    Layer& a = s.Add({0, 0, 100, 100});
    Layer& b = s.Add({50, 0, 100, 100});
    auto& inA = a.SetRoot<Probe>();
    auto& inB = b.SetRoot<Probe>();
    std::vector<Layer*> pressed;
    s.scene.onPress = [&](Layer* l) {
        pressed.push_back(l);
        if (l) s.scene.BringToFront(*l);
    };
    s.Click({20, 50});
    CHECK(inA.Did("press") && s.scene.Layers().back().get() == &a);
    s.Click({80, 50});  // both are here; the one brought to the front has it now
    CHECK(inA.clicks == 1 && !inB.Did("press"));
    s.Click({300, 200});
    CHECK((pressed == std::vector<Layer*>{&a, &a, nullptr}));
}

// ---- the wheel

TEST(UiWheelGoesUpToWhoTakesItAndStaysThere) {
    Stage s;
    auto& list = s.Add({0, 0, 200, 100}).SetRoot<ScrollView>();
    list.Content().Add<Probe>(-1.0f, 60.0f);  // does not take it
    auto& greedy = list.Content().Add<Probe>(-1.0f, 400.0f);
    greedy.takesWheel = true;
    s.scene.Layout();
    s.scene.PointerWheel({50, 50}, -1);
    s.Run(0.3);
    CHECK(Near(list.Offset(), 56));
    // The greedy one is under the pointer now. The list is being scrolled, so it goes on scrolling.
    s.scene.PointerWheel({50, 50}, -1);
    CHECK(greedy.wheel == 0);
    s.Run(0.3);
    CHECK(Near(list.Offset(), 112));
    // After a pause, or somewhere else, it is meant for what is there.
    s.time += 1;
    s.scene.PointerWheel({50, 50}, -1);
    CHECK(greedy.wheel == -1);
    CHECK(Near(list.Offset(), 112));
    s.scene.PointerWheel({50, 80}, -1);
    CHECK(greedy.wheel == -2);
}

// ---- frames, timers and drawing

TEST(UiNothingRunsOnceNothingMoves) {
    Stage s;
    auto& row = s.Add({0, 0, 400, 60}).SetRoot<Row>(10.0f);
    auto& button = row.Add<Button>(L"好");
    auto& toggle = row.Add<Toggle>();
    auto& slider = row.Add<LevelSlider>(0.5f);
    auto& choice = row.Add<Segmented>(std::vector<Choice>{{L"一"}, {L"二"}}, 0);
    s.Drawn();
    CHECK(s.Still());
    const Point at[] = {button.WindowBounds().Center(), toggle.WindowBounds().Center(), slider.WindowBounds().Center(),
                        choice.WindowBounds().Center()};
    for (const Point p : at) {
        s.Click(p);
        s.Run(0.05);
        s.scene.PointerLeave();
        CHECK(!s.Still());  // something fades or arrives
        CHECK(s.Run(1) < 40);
        CHECK(s.Still());
    }
    slider.SetLevel(0.8f);
    s.Run(2);
    slider.SetLevel(0);
    s.Run(3);
    CHECK(s.Still());
    s.Drawn();
    const int before = s.changes;
    s.Run(5);
    CHECK(s.changes == before);
}

TEST(UiTheSameAgainChangesNothing) {
    Stage s;
    auto& row = s.Add({0, 0, 400, 60}).SetRoot<Row>();
    auto& label = row.Add<Label>(L"名字");
    auto& slider = row.Add<LevelSlider>(0.5f);
    auto& toggle = row.Add<Toggle>(true);
    auto& button = row.Add<IconButton>(wchar_t(0xE767));
    s.Drawn();
    const int before = s.changes;
    label.SetText(L"名字");
    label.SetColor(theme::kText);
    label.SetColor(theme::kText);
    slider.SetValue(0.5f);
    slider.SetLevel(0);
    slider.SetMuted(false);
    toggle.SetOn(true);
    button.SetGlyph(0xE767);
    button.SetTint(std::nullopt);
    button.SetVisible(true);
    button.SetEnabled(true);
    CHECK(s.changes <= before + 1);  // the colour, once
}

TEST(UiOnlyWhatChangedIsDrawnAgain) {
    Stage s;
    Layer& layer = s.Add({0, 0, 400, 200});
    auto& column = layer.SetRoot<Column>();
    std::vector<Label*> labels;
    for (int i = 0; i < 5; ++i) labels.push_back(&column.Add<Label>(L"一行"));
    auto& hidden = column.Add<Probe>(50.0f, 20.0f);
    s.Drawn();
    labels[2]->SetColor(theme::kOff);
    CHECK(layer.Dirty().Rects().size() == 1);
    CHECK(layer.Dirty().Rects()[0] == labels[2]->Bounds());
    s.Drawn();
    // Moving the layer draws nothing.
    layer.SetPosition({30, 30});
    layer.MoveTo({60, 30}, 0.2f);
    layer.FadeTo(0.5f, 0.2f);
    CHECK(layer.Dirty().Empty());
    // Where something was, it has to go.
    const Rect was = hidden.Bounds();
    hidden.SetVisible(false);
    s.scene.Layout();
    CHECK(layer.Dirty().Rects().size() == 1 && layer.Dirty().Rects()[0] == was);
    s.Drawn();
    hidden.Invalidate();
    CHECK(layer.Dirty().Empty());
}

TEST(UiScrolledAwayIsNotDrawn) {
    Stage s;
    Layer& layer = s.Add({0, 0, 200, 100});
    auto& scroll = layer.SetRoot<ScrollView>();
    std::vector<Probe*> rows;
    for (int i = 0; i < 10; ++i) rows.push_back(&scroll.Content().Add<Probe>(-1.0f, 40.0f));
    s.scene.Layout();
    scroll.ScrollTo(20);
    s.Drawn();
    rows[7]->Invalidate();
    CHECK(layer.Dirty().Empty());
    rows[0]->Invalidate();  // half of it shows
    CHECK(layer.Dirty().Rects().size() == 1 && (layer.Dirty().Rects()[0] == Rect{0, 0, 200, 20}));
}

TEST(UiTimersRunOnceInOrderAndCanBeCancelled) {
    Stage s;
    std::string ran;
    s.scene.After(0.3, [&] { ran += 'c'; });
    s.scene.After(0.1, [&] {
        ran += 'a';
        s.scene.After(0, [&] { ran += 'b'; });
    });
    const Scene::Timer no = s.scene.After(0.2, [&] { ran += 'x'; });
    s.scene.Cancel(no);
    s.scene.Cancel(no);
    CHECK(Near(static_cast<float>(s.scene.NextTimer()), 0.1f));
    s.Run(1);
    CHECK(ran == "abc");
    CHECK(s.scene.NextTimer() < 0);
}

// ---- popups

TEST(UiPopupsStayInsideTheWindow) {
    const Size window{400, 300};
    // Below what it belongs to, with its left edge.
    Rect r = PlacePopup({150, 100}, {50, 50, 100, 30}, window);
    CHECK(r.x == 50 && r.y > 80 && r.y < 90 && r.w == 150 && r.h == 100);
    // Too far right: moved left. Too low: above.
    r = PlacePopup({150, 100}, {330, 250, 60, 30}, window);
    CHECK(r.Right() < 400 && r.Bottom() < 250 && r.h == 100);
    // Too high for either: cut to the larger one.
    r = PlacePopup({150, 900}, {50, 100, 100, 30}, window);
    CHECK(r.y > 130 && r.Bottom() < 300 && r.h > 100);
    r = PlacePopup({150, 900}, {50, 200, 100, 30}, window);
    CHECK(r.y > 0 && r.Bottom() < 200 && r.h > 150);
    r = PlacePopup({900, 100}, {50, 50, 100, 30}, window);
    CHECK(r.x > 0 && r.Right() < 400);
}

TEST(UiPopupHasThePointerToItself) {
    Stage s;
    auto& behind = s.Add({0, 0, 400, 300}).SetRoot<Probe>();
    int closed = 0;
    auto content = std::make_unique<Probe>(100.0f, 60.0f);
    Probe& inside = *content;
    Layer& popup = s.scene.OpenPopup(std::move(content), {20, 20, 100, 30}, theme::kPopupShadow, [&] { ++closed; });
    s.Add({200, 0, 100, 100});  // whatever comes later, it stays in front
    CHECK(s.scene.Layers().back().get() == &popup);
    s.scene.PointerMove({300, 200});
    CHECK(behind.log.empty());
    s.Click(inside.WindowBounds().Center());
    CHECK(inside.Did("release") && closed == 0);
    // A press beside it closes it and does nothing else.
    s.Click({300, 200});
    CHECK(closed == 1 && !s.scene.Popup() && !behind.Did("press"));
    s.Click({300, 200});
    CHECK(behind.Did("press"));
    s.Run(1);
    CHECK(s.scene.Layers().size() == 2 && s.Still());
}

// ---- removal, from everywhere (run these with /fsanitize=address after touching view.cpp or scene.cpp)

TEST(UiATipComesWhenThePointerRestsAndGoesWithIt) {
    Stage s;
    Layer& layer = s.Add({0, 0, 400, 300});
    auto& root = layer.SetRoot<Column>();
    auto& first = root.Add<Probe>(100.0f, 40.0f);
    auto& second = root.Add<Probe>(100.0f, 40.0f);
    auto& plain = root.Add<Probe>(100.0f, 40.0f);
    first.SetTip(L"静音");
    second.SetTip(L"独奏");
    s.scene.Layout();
    const auto tips = [&] { return s.scene.Layers().size() - 1; };

    s.scene.PointerMove({50, 20});
    s.Run(0.3);
    s.scene.PointerMove({52, 22});  // still on it
    CHECK(tips() == 0);
    s.Run(0.3);
    CHECK(tips() == 1 && s.Still());
    // It is below what it belongs to, and the pointer does not meet it.
    const Rect tip = s.scene.Layers().back()->Bounds();
    CHECK(tip.y >= 40 && tip.x >= 0 && s.scene.HoveredView() == &first);
    // The next one comes at once: somebody is reading them.
    s.scene.PointerMove({50, 60});
    CHECK(tips() == 0);
    s.Run(0.1);
    CHECK(tips() == 1);
    s.scene.PointerMove({50, 100});
    s.Run(1);
    CHECK(tips() == 0 && s.Still() && s.scene.HoveredView() == &plain);

    // Whoever presses knows what it is.
    s.scene.PointerMove({50, 20});
    s.Run(1);
    CHECK(tips() == 1);
    s.Click({50, 20});
    s.Run(1);
    CHECK(tips() == 0);
    s.scene.PointerMove({50, 60});
    s.Run(0.2);
    s.Click({50, 60});
    s.Run(1);
    CHECK(tips() == 0 && s.Still());
    s.scene.PointerMove({50, 100});
    s.scene.PointerMove({50, 60});
    s.Run(1);
    CHECK(tips() == 1);

    // Other words while it is shown, none, and the view itself going.
    second.SetTip(L"取消独奏，恢复其他应用的声音");
    CHECK(tips() == 1 && s.scene.Layers().back()->Bounds().w > tip.w);
    second.SetTip(L"");
    CHECK(tips() == 0);
    second.SetTip(L"独奏");
    s.Run(1);
    CHECK(tips() == 1);
    root.Remove(second);
    s.Run(1);
    CHECK(tips() == 0 && s.Still());
    // At the bottom of the window it is above.
    layer.SetBounds({0, 260, 400, 40});
    s.scene.PointerMove({50, 280});
    s.Run(1);
    CHECK(tips() == 1 && s.scene.Layers().back()->Bounds().Bottom() <= 260);
    s.scene.HideTip();
    CHECK(tips() == 0);
}

// A name in a row has no view of its own for the pointer: the row has the tip, and the button on it another.
TEST(UiTheInnermostTipIsMeant) {
    Stage s;
    auto& row = s.Add({0, 0, 300, 40}).SetRoot<ListRow>();
    row.SetTip(L"名称");
    row.Add<Label>(L"名").SetGrow(1);
    auto& button = row.Add<IconButton>(wchar_t(0xE767));
    button.SetTip(L"静音");
    s.scene.Layout();
    s.scene.PointerMove({20, 20});
    s.Run(1);
    CHECK(s.scene.Layers().size() == 2);
    const float first = s.scene.Layers().back()->Bounds().Center().x;
    s.scene.PointerMove(button.WindowBounds().Center());
    s.Run(1);
    CHECK(s.scene.Layers().size() == 2 && s.scene.Layers().back()->Bounds().Center().x > first);
}

TEST(UiButtonMayRemoveItself) {
    Stage s;
    auto& row = s.Add({0, 0, 200, 40}).SetRoot<Row>();
    auto& button = row.Add<Button>(L"关");
    auto after = std::make_shared<int>(0);
    button.onClick = [&row, &button, after] {
        row.Remove(button);
        ++*after;  // the callback itself is still there
        button.SetText(L"这时它已经不在了");
        button.Invalidate();
        button.RequestFrame();
    };
    s.Click({10, 20});
    CHECK(*after == 1 && row.Children().empty());
    CHECK(after.use_count() == 1);  // and is gone now, with the button
    s.Click({10, 20});
    s.Run(1);
    CHECK(*after == 1 && s.Still());
}

TEST(UiButtonMayRemoveWhatItIsIn) {
    for (int how = 0; how < 4; ++how) {
        Stage s;
        Layer& layer = s.Add({0, 0, 200, 100});
        auto& card = layer.SetRoot<Card>();
        auto& row = card.Add<Row>();
        auto& button = row.Add<Button>(L"关");
        int clicks = 0;
        button.onClick = [&] {
            ++clicks;
            if (how == 0) card.Remove(row);
            if (how == 1) card.RemoveAll();
            if (how == 2) layer.SetRoot<Card>();
            if (how == 3) s.scene.RemoveLayer(layer);
        };
        s.scene.Layout();
        const Point at = button.WindowBounds().Center();
        s.Click(at);
        s.Click(at);
        s.Run(1);
        CHECK(clicks == 1 && s.Still());
    }
}

TEST(UiSliderMayGoInTheMiddleOfItsDrag) {
    Stage s;
    auto& row = s.Add({0, 0, 200, 40}).SetRoot<Row>();
    auto& slider = row.Add<LevelSlider>(0.5f);
    int changes = 0, commits = 0;
    slider.onCommit = [&](float) { ++commits; };
    slider.onChange = [&](float) {
        if (++changes == 3) row.Remove(slider);
    };
    slider.SetLevel(0.5f);
    s.scene.PointerDown({60, 20});
    for (int x = 61; x < 90; ++x) s.scene.PointerMove({static_cast<float>(x), 20});
    s.scene.PointerUp({90, 20});
    s.Run(1);
    CHECK(changes == 3 && commits == 0);
    CHECK(!s.scene.Captured() && s.Still());
}

TEST(UiViewsMayGoWhenThePointerComesOrAFrameIsDue) {
    // Removes everything, itself included, when it lights up, or in its second frame.
    class Shy : public View {
    public:
        Shy(View& from, bool frame) : from_(from), frame_(frame) { SetSize(50, 20); }

    protected:
        bool TakesPointer() const override { return true; }
        void OnHoverChanged() override { frame_ ? RequestFrame() : from_.RemoveAll(); }
        void OnFrame(double) override {
            if (frames_++) from_.RemoveAll();
            RequestFrame();
        }

    private:
        View& from_;
        const bool frame_;
        int frames_ = 0;
    };
    for (const bool frame : {false, true}) {
        Stage s;
        auto& column = s.Add({0, 0, 200, 100}).SetRoot<Column>();
        column.Add<Shy>(column, frame);
        column.Add<Shy>(column, frame);
        column.Add<Probe>(50.0f, 20.0f);
        s.scene.PointerMove({10, 10});
        s.scene.PointerMove({10, 30});
        s.scene.PointerDown({10, 30});
        s.Run(0.1);
        s.scene.PointerUp({10, 50});
        CHECK(column.Children().empty() && s.Still());
    }
}

TEST(UiTimerMayRemoveWhatSetIt) {
    Stage s;
    Layer& layer = s.Add({0, 0, 200, 100});
    s.scene.After(0.1, [&] { s.scene.RemoveLayer(layer); });
    s.scene.PointerDown({10, 10});
    s.Run(0.3);
    s.scene.PointerUp({10, 10});
    CHECK(s.scene.Layers().empty() && s.Still());
}

TEST(UiCallbackMayReplaceItself) {
    Stage s;
    auto& button = s.Add({0, 0, 100, 40}).SetRoot<Button>(L"好");
    std::string ran;
    const std::string kept = "long enough to be on the heap, so that a dead callback would show";
    button.onClick = [&, kept] {
        button.onClick = [&] { ran += "2"; };
        ran += kept.size() > 10 ? "1" : "?";
    };
    s.Click({50, 20});
    s.Click({50, 20});
    CHECK(ran == "12");
}
