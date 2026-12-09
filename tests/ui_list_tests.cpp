#include "check.h"
#include "ui/controls.h"
#include "ui/scroll.h"
#include "ui_stage.h"

using namespace mixbar::ui;

namespace {

struct Program {
    std::wstring key;
    float volume = 0.5f;
};

class ProgramRow : public ListRow {
public:
    ProgramRow() {
        SetHeight(40);
        name = &Add<Label>();
        name->SetGrow(1);
        volume = &Add<LevelSlider>();
        volume->SetWidth(100);
        close = &Add<IconButton>(wchar_t(0xE8BB));
        ++made;
        ++alive;
    }
    ~ProgramRow() override { --alive; }
    void Bind(const Program& p) {
        name->SetText(p.key);
        volume->SetValue(p.volume);
        volume->SetLevel(p.volume / 2);
    }
    Label* name;
    LevelSlider* volume;
    IconButton* close;
    static int made, alive;
};
int ProgramRow::made = 0;
int ProgramRow::alive = 0;

struct Panel : Stage {
    std::vector<Program> programs;
    List* list;
    explicit Panel(int count, float height = 200) {
        ProgramRow::made = 0;
        for (int i = 0; i < count; ++i) programs.push_back({L"程序 " + std::to_wstring(i)});
        list = &Add({0, 0, 300, height}).SetRoot<List>();
        Refresh();
        scene.Layout();
    }
    void Refresh() {
        list->Sync<ProgramRow>(programs, [](const Program& p) { return p.key; },
                               [this](ProgramRow& row, const Program& p) {
                                   row.Bind(p);
                                   row.close->onClick = [this, key = p.key] {
                                       std::erase_if(programs, [&](const Program& q) { return q.key == key; });
                                       Refresh();
                                   };
                               });
    }
    ProgramRow& Row(const wchar_t* key) { return static_cast<ProgramRow&>(*list->RowFor(key)); }
};

}  // namespace

TEST(UiListKeepsADragThroughRefreshes) {
    Panel p(5);
    ProgramRow& row = p.Row(L"程序 2");
    std::vector<float> told;
    int commits = 0;
    row.volume->onChange = [&](float v) {
        told.push_back(v);
        p.programs[0].volume = 0.1f;  // and from inside the drag's own callback
        p.Refresh();
    };
    row.volume->onCommit = [&](float) { ++commits; };
    const Rect slider = row.volume->WindowBounds();
    const float y = slider.Center().y;
    p.scene.PointerDown({slider.x + 20, y});
    for (int i = 0; i < 30; ++i) {
        // What ten refreshes a second bring: stale values, another order, new programs, lost ones.
        for (Program& q : p.programs) q.volume = 0.9f;
        std::rotate(p.programs.begin(), p.programs.begin() + 1, p.programs.end());
        if (i == 5) p.programs.insert(p.programs.begin(), {L"新的"});
        if (i == 9) std::erase_if(p.programs, [](const Program& q) { return q.key == L"程序 4"; });
        p.Refresh();
        p.Run(0.1);
        const float x = slider.x + 20 + i;
        p.scene.PointerMove({x, y});
        CHECK(&p.Row(L"程序 2") == &row && row.volume->Pressed());
        CHECK(Near(row.volume->Value(), row.volume->Track().ValueAt(x - slider.x)));
    }
    CHECK(told.size() == 30 && commits == 0);
    p.scene.PointerUp({slider.x + 50, y});
    CHECK(commits == 1);
    p.Refresh();
    CHECK(row.volume->Value() == 0.9f);  // out of the hand, it listens again
    CHECK(ProgramRow::made == 6);
}

TEST(UiListRowsStayLitWhereThePointerIs) {
    Panel p(5);
    ProgramRow& second = p.Row(L"程序 1");
    const Point at{20, 60};
    p.scene.PointerMove(at);
    CHECK(second.Hovered());
    for (int i = 0; i < 10; ++i) {
        p.programs[1].volume = i / 10.0f;
        p.Refresh();
        p.scene.Layout();
        CHECK(second.Hovered());
    }
    // Something new above pushes it down: now the pointer is on the one before it.
    p.programs.insert(p.programs.begin(), {L"新的"});
    p.Refresh();
    p.scene.Layout();
    CHECK(!second.Hovered() && p.Row(L"程序 0").Hovered());
}

TEST(UiListLosesTheRowThatIsDragged) {
    Panel p(3);
    ProgramRow& row = p.Row(L"程序 1");
    int commits = 0;
    row.volume->onCommit = [&](float) { ++commits; };
    const Point at = row.volume->WindowBounds().Center();
    p.scene.PointerDown(at);
    p.programs.erase(p.programs.begin() + 1);
    p.Refresh();
    CHECK(!p.scene.Captured() && commits == 0);
    p.scene.PointerMove({at.x + 5, at.y});
    p.scene.PointerUp({at.x + 5, at.y});
    CHECK(p.list->Count() == 2 && ProgramRow::alive == 2);
    p.Run(2);
    CHECK(p.Still());
}

TEST(UiListRowMayRemoveItself) {
    Panel p(5);
    while (p.list->Count()) {
        const size_t before = p.list->Count();
        ProgramRow& first = static_cast<ProgramRow&>(*p.list->Content().Children().front());
        p.Click(first.close->WindowBounds().Center());
        p.scene.Layout();
        CHECK(p.list->Count() == before - 1 && ProgramRow::alive == static_cast<int>(before) - 1);
    }
    p.Run(2);
    CHECK(p.Still());
}

TEST(UiListFollowsTheItems) {
    Panel p(4);
    const auto order = [&] {
        std::wstring s;
        for (auto& c : p.list->Content().Children()) s += static_cast<ProgramRow&>(*c).name->Text().back();
        return s;
    };
    CHECK(order() == L"0123");
    std::reverse(p.programs.begin(), p.programs.end());
    p.Refresh();
    CHECK(order() == L"3210" && ProgramRow::made == 4);
    p.programs = {{L"b5"}, {L"程序 1"}, {L"b6"}, {L"b6"}};  // two of the same are two rows
    p.Refresh();
    CHECK(order() == L"5166" && p.list->Count() == 4 && ProgramRow::made == 7);
    p.Refresh();
    CHECK(ProgramRow::made == 7);
    p.programs.clear();
    p.Refresh();
    CHECK(p.list->Count() == 0 && ProgramRow::alive == 0);
}

TEST(UiListThatGetsShorterScrollsBack) {
    Panel p(10);  // 400 high, 200 shown
    p.list->ScrollTo(200);
    p.scene.Layout();
    CHECK(p.list->Offset() == 200);
    p.programs.resize(6);
    p.Refresh();
    p.scene.Layout();
    CHECK(p.list->Offset() == 40);
    p.programs.resize(2);
    p.Refresh();
    p.scene.Layout();
    CHECK(p.list->Offset() == 0 && p.list->MaxOffset() == 0);
    CHECK(Near(p.Row(L"程序 0").WindowBounds().y, 0));
}

TEST(UiScrollBarFollowsTheHand) {
    Panel p(20);  // 800 high, 200 shown
    p.scene.PointerMove({100, 100});
    p.scene.PointerDown({295, 10});  // on the thumb, which is at the top
    CHECK(p.list->Offset() == 0);
    p.scene.PointerMove({295, 60});
    const float part = p.list->Offset();
    CHECK(part > 150 && part < 250);
    p.scene.PointerMove({20, 5000});  // far out, and still held
    CHECK(p.list->Offset() == p.list->MaxOffset());
    p.scene.PointerUp({20, 5000});
    p.scene.PointerMove({295, 100});
    p.Run(1);
    CHECK(p.list->Offset() == p.list->MaxOffset() && p.Still());
}

TEST(UiScrollingShowsARow) {
    Panel p(20);
    p.list->ScrollIntoView(p.Row(L"程序 10"));
    CHECK(p.list->Offset() == 11 * 40 - 200);
    p.list->ScrollIntoView(p.Row(L"程序 9"));  // it is there already
    CHECK(p.list->Offset() == 11 * 40 - 200);
    p.list->ScrollIntoView(p.Row(L"程序 0"), true);
    CHECK(p.list->Offset() > 0);
    p.Run(1);
    CHECK(p.list->Offset() == 0 && p.Still());
}

TEST(UiListRowIsPressedLikeAButtonAndItsControlsAreNot) {
    Panel p(3);
    ProgramRow& row = p.Row(L"程序 1");
    int clicks = 0;
    const Rect r = row.WindowBounds();
    p.Click({r.x + 10, r.Center().y});
    CHECK(clicks == 0);  // only with something to do
    row.onClick = [&] { ++clicks; };
    p.Click({r.x + 10, r.Center().y});
    CHECK(clicks == 1);
    // Dragged off it, and back on.
    p.scene.PointerDown({r.x + 10, r.Center().y});
    p.scene.PointerMove({r.x + 10, r.Bottom() + 5});
    p.scene.PointerUp({r.x + 10, r.Bottom() + 5});
    CHECK(clicks == 1);
    p.scene.PointerDown({r.x + 10, r.Center().y});
    p.scene.PointerMove({r.x + 10, r.Bottom() + 5});
    p.scene.PointerMove({r.x + 20, r.Center().y});
    p.scene.PointerUp({r.x + 20, r.Center().y});
    CHECK(clicks == 2);
    // The slider in it keeps its presses.
    const Rect slider = row.volume->WindowBounds();
    p.Click(slider.Center());
    CHECK(clicks == 2);
    // Gone in the middle of a press.
    p.scene.PointerDown({r.x + 10, r.Center().y});
    std::erase_if(p.programs, [](const Program& q) { return q.key == L"程序 1"; });
    p.Refresh();
    p.scene.PointerUp({r.x + 10, r.Center().y});
    CHECK(clicks == 2);
}

// ---- to the side

namespace {

// Strips 100 wide with a fader in each, in a list that shows three of them.
class Strip : public Column {
public:
    Strip() {
        SetWidth(100);
        SetAlign(Align::Stretch);
        fader = &Add<Fader>(0.5f);
        fader->SetGrow(1);
        fader->SetAlign(Align::Center);
    }
    Fader* fader;
};

struct Desk : Stage {
    SideList* list;
    std::vector<std::wstring> names;
    explicit Desk(int count) {
        for (int i = 0; i < count; ++i) names.push_back(std::to_wstring(i));
        list = &Add({0, 0, 300, 200}).SetRoot<SideList>();
        list->Content().SetPadding({0, 0, 0, 20});
        Refresh();
    }
    void Refresh() {
        list->Sync<Strip>(names, [](const std::wstring& n) { return n; }, [](Strip&, const std::wstring&) {});
        scene.Layout();
    }
    Strip& At(const wchar_t* name) { return static_cast<Strip&>(*list->RowFor(name)); }
};

}  // namespace

TEST(UiSideListPutsItsColumnsSideBySideInAllTheHeight) {
    Desk d(2);
    CHECK(d.At(L"0").WindowBounds() == (Rect{0, 0, 100, 180}) && d.At(L"1").WindowBounds() == (Rect{100, 0, 100, 180}));
    CHECK(d.list->MaxOffset() == 0);
    d.scene.PointerWheel({250, 100}, -1);
    d.scene.PointerWheel({50, 100}, -1, true);
    d.Run(1);
    CHECK(d.list->Offset() == 0);  // everything is to be seen
}

TEST(UiSideListScrollsByShiftAndTheWheelOverAnything) {
    Desk d(10);  // 1000 wide, 300 shown
    CHECK(d.list->MaxOffset() == 700);
    const Point onFader = d.At(L"1").fader->WindowBounds().Center();
    d.scene.PointerWheel(onFader, 1);
    d.Run(1);
    CHECK(Near(d.At(L"1").fader->Value(), 0.51f) && d.list->Offset() == 0);  // without Shift it is the fader's
    d.scene.PointerWheel(onFader, -1, true);
    d.Run(1);
    const float notch = d.list->Offset();
    CHECK(notch > 50 && notch < 120 && Near(d.At(L"1").fader->Value(), 0.51f));
    d.scene.PointerWheel(onFader, -0.25f, true);  // a touchpad is followed at once
    CHECK(Near(d.list->Offset(), notch * 1.25f));
    d.scene.PointerWheel(onFader, 50, true);
    d.Run(1);
    CHECK(d.list->Offset() == 0);
    d.scene.PointerWheel(onFader, -50, true);
    d.Run(1);
    CHECK(d.list->Offset() == 700 && Near(d.At(L"9").WindowBounds().Right(), 300) && d.Still());
}

TEST(UiSideListTakesThePlainWheelWhereNobodyElseDoes) {
    Desk d(10);
    d.scene.PointerWheel({150, 183}, -1);  // below the strips
    d.Run(1);
    const float notch = d.list->Offset();
    CHECK(notch > 0);
    d.scene.PointerWheel({150, 183}, -1);
    d.Run(1);
    CHECK(d.list->Offset() == 2 * notch);
    for (const std::wstring& name : d.names) CHECK(d.At(name.c_str()).fader->Value() == 0.5f);
}

TEST(UiSideBarFollowsTheHand) {
    Desk d(20);  // 2000 wide, 300 shown
    d.scene.PointerMove({100, 100});
    d.scene.PointerDown({10, 195});  // on the thumb, which is at the left
    CHECK(d.list->Offset() == 0);
    d.scene.PointerMove({85, 195});
    const float part = d.list->Offset();
    CHECK(part > 400 && part < 600);
    d.scene.PointerMove({5000, 20});  // far out, and still held
    CHECK(d.list->Offset() == d.list->MaxOffset());
    d.scene.PointerUp({5000, 20});
    d.scene.PointerDown({150, 195});  // beside it: its middle comes there
    CHECK(Near(d.list->Offset(), d.list->MaxOffset() / 2, 1));
    d.scene.PointerUp({150, 195});
    d.scene.PointerMove({150, 100});
    d.Run(1);
    CHECK(d.Still());
}

TEST(UiSideListShowsAColumnAndComesBackWhenThereAreFewer) {
    Desk d(10);
    d.list->ScrollIntoView(d.At(L"6"));
    CHECK(d.list->Offset() == 400);
    d.list->ScrollIntoView(d.At(L"5"));  // it is there already
    CHECK(d.list->Offset() == 400);
    d.names.resize(5);
    d.Refresh();
    CHECK(d.list->Offset() == 200);
    d.names.resize(2);
    d.Refresh();
    CHECK(d.list->Offset() == 0 && d.list->MaxOffset() == 0);
}

TEST(UiListLeavesTheSidewaysWheelAlone) {
    Panel p(20);
    p.scene.PointerWheel({20, 60}, -1, true);
    p.Run(1);
    CHECK(p.list->Offset() == 0);
    p.scene.PointerWheel({20, 60}, -1);
    p.Run(1);
    CHECK(p.list->Offset() > 0);
}
