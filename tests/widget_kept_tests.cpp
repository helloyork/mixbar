// Where widgets go, and what is left of them after a restart. A restart is another KeptWidgets on a store that has
// been through the text of the file.
#include <string>
#include <vector>

#include "check.h"
#include "core/json.h"
#include "core/store.h"
#include "widgets/kept.h"
#include "widgets/places.h"

using namespace mixbar;
using namespace mixbar::widgets;
using ui::Rect;

namespace {

constexpr Monitor kMain{0, 0, 2560, 1440, 144};
constexpr Monitor kSide{2560, 200, 1920, 1080, 96};
constexpr Monitor kLaptop{0, 0, 1920, 1200, 120};
constexpr ui::Size kSize{360, 96};

bool Inside(const Place& p, const Monitors& monitors) {
    return p.monitor < monitors.size() && monitors[p.monitor].Room().Outset(0.01f).Contains(p.bounds);
}

bool Same(const Rect& a, const Rect& b, float by = 0.01f) {
    return std::fabs(a.x - b.x) <= by && std::fabs(a.y - b.y) <= by && std::fabs(a.w - b.w) <= by && std::fabs(a.h - b.h) <= by;
}

void Put(Store& store, const char* widgets) {
    store.Section(L"widgets") = json::Parse(widgets).value_or(json::Value::Object());
}

// What the file would hold, read again.
void Restart(const Store& from, Store& to) {
    to.Section(L"widgets") = *json::Parse(json::Dump(from.Root()[L"widgets"]));
}

}  // namespace

TEST(WidgetANewOneGoesToTheBottomInTheMiddle) {
    const Rect work{0, 0, 1920, 1040};
    const Rect first = PlaceNew(kSize, {}, work);
    CHECK(first == (Rect{780, 932, 360, 96}));
    const Rect second = PlaceNew(kSize, {first}, work);
    CHECK(second == (Rect{780, 824, 360, 96}));
    // Until there is no room above, and then wherever there is.
    std::vector<Rect> others;
    for (int i = 0; i < 30; ++i) {
        const Rect r = PlaceNew(kSize, others, work);
        CHECK(work.Contains(r));
        for (const Rect& o : others) CHECK(Intersect(r, o).Empty());
        others.push_back(r);
    }
}

TEST(WidgetLargerThanTheMonitorIsMadeToFit) {
    const Rect work{0, 0, 300, 80};
    CHECK(work.Contains(PlaceNew(kSize, {}, work)));
    const Place p = Transfer({0, {0, 0, 1700, 900}}, {kMain}, {{0, 0, 800, 600, 96}});
    CHECK(Inside(p, {{0, 0, 800, 600, 96}}));
}

TEST(WidgetTheMainMonitorStandsForTheMainMonitor) {
    CHECK(Counterpart({kLaptop}, 0, {kMain, kSide}) == 0);
    CHECK(Counterpart({kMain, kSide}, 1, {kLaptop}) == 0);
    // The same monitor somewhere else, rather than another one where it was.
    const Monitor moved{-1920, 0, 1920, 1080, 96}, other{2560, 200, 3840, 2160, 192};
    CHECK(Counterpart({kMain, kSide}, 1, {kMain, moved, other}) == 1);
    CHECK(Counterpart({kMain, kSide}, 1, {kMain, other, moved}) == 2);
    CHECK(Counterpart({kMain, kSide}, 7, {kMain, kSide}) == 0);
}

TEST(WidgetInACornerStaysInThatCorner) {
    const Rect room = kMain.Room(), next = kLaptop.Room();
    const Place p = Transfer({0, {room.w - 372, room.h - 108, 360, 96}}, {kMain}, {kLaptop});
    CHECK(Same(p.bounds, {next.w - 372, next.h - 108, 360, 96}));
}

TEST(WidgetsComeBackAfterARestart) {
    Store state, again;
    KeptWidgets kept(state);
    CHECK(kept.All().empty() && !kept.Hidden());
    json::Value settings = json::Value::Object();
    settings.Set(L"style", L"bars");
    const WidgetLook look{0.65f, true, true, true};
    const Monitors monitors{kMain, kSide};
    const int a = kept.Add(L"waveform", settings, look, monitors, {1, {100, 50, 360, 96}});
    const int b = kept.Add(L"waveform", json::Value::Object(), {}, monitors, {0, {10, 20, 300, 80}});
    CHECK(a == 1 && b == 2);
    kept.SetHidden(true);

    Restart(state, again);
    KeptWidgets next(again);
    CHECK(next.Hidden() && next.All().size() == 2);
    const KeptWidget* w = next.Find(a);
    CHECK(w && w->type == L"waveform" && w->look == look && w->settings[L"style"].AsString() == L"bars");
    CHECK(next.Find(b) && next.Find(b)->look == WidgetLook{});
    const Place at = next.PlaceOf(a, monitors, kSize);
    CHECK(at.monitor == 1 && Same(at.bounds, {100, 50, 360, 96}));
    CHECK(Same(next.PlaceOf(b, monitors, kSize).bounds, {10, 20, 300, 80}, 0.34f));  // a whole pixel at 150 %
    next.SetHidden(false);
    Store third;
    Restart(again, third);
    CHECK(!KeptWidgets(third).Hidden());
}

TEST(WidgetsHiddenAndShownAreWhatTheyWere) {
    Store state;
    KeptWidgets kept(state);
    const int id = kept.Add(L"waveform", json::Value::Object(), {}, {kMain}, {0, {200, 300, 360, 96}});
    const std::string before = json::Dump(state.Root());
    kept.SetHidden(true);
    CHECK(json::Dump(state.Root()) != before);
    kept.SetHidden(false);
    CHECK(json::Dump(state.Root()) == before);
    CHECK(kept.PlaceOf(id, {kMain}, kSize) == (Place{0, {200, 300, 360, 96}}));
}

TEST(WidgetPlacesAreKeptForEachArrangement) {
    Store state;
    KeptWidgets kept(state);
    const Monitors desk{kMain, kSide}, away{kLaptop};
    const int a = kept.Add(L"waveform", json::Value::Object(), {}, desk, {1, {1548, 12, 360, 96}});
    const int b = kept.Add(L"waveform", json::Value::Object(), {}, desk, {0, {12, 12, 360, 96}});

    // Looking at another arrangement writes nothing.
    const std::string before = json::Dump(state.Root());
    const Place carried = kept.PlaceOf(a, away, kSize);
    CHECK(carried.monitor == 0 && Inside(carried, away));
    CHECK(Same(carried.bounds, {kLaptop.Room().w - 372, 12, 360, 96}));
    CHECK(json::Dump(state.Root()) == before);

    // Moved there, it is still where it was at the desk, and the other one has its place in both.
    kept.SetPlace(a, away, {0, {400, 400, 360, 96}});
    CHECK(kept.PlaceOf(a, away, kSize) == (Place{0, {400, 400, 360, 96}}));
    CHECK(kept.PlaceOf(a, desk, kSize) == (Place{1, {1548, 12, 360, 96}}));
    kept.SetPlace(b, desk, {0, {700, 500, 360, 96}});
    CHECK(Same(kept.PlaceOf(b, away, kSize).bounds, {12, 12, 360, 96}));

    // An arrangement nobody has seen starts from the one changed last: the desk.
    const Monitors third{kMain};
    CHECK(Same(kept.PlaceOf(b, third, kSize).bounds, {700, 500, 360, 96}));
}

TEST(WidgetOneAddedElsewhereHasAPlaceHereToo) {
    Store state;
    KeptWidgets kept(state);
    kept.Add(L"waveform", json::Value::Object(), {}, {kMain, kSide}, {0, {12, 12, 360, 96}});
    const int b = kept.Add(L"waveform", json::Value::Object(), {}, {kLaptop}, {0, {600, 300, 360, 96}});
    CHECK(Inside(kept.PlaceOf(b, {kMain, kSide}, kSize), {kMain, kSide}));
}

TEST(WidgetRemovedLeavesNothingBehind) {
    Store state;
    KeptWidgets kept(state);
    const int a = kept.Add(L"waveform", json::Value::Object(), {0.3f}, {kMain}, {0, {12, 12, 100, 50}});
    kept.SetPlace(a, {kLaptop}, {0, {50, 50, 100, 50}});
    kept.Remove(a);
    kept.Remove(a);
    CHECK(kept.All().empty());
    const int b = kept.Add(L"waveform", json::Value::Object(), {}, {kMain}, {0, {500, 500, 200, 60}});
    CHECK(b == a);
    CHECK(Same(kept.PlaceOf(b, {kLaptop}, kSize).bounds, Transfer({0, {500, 500, 200, 60}}, {kMain}, {kLaptop}).bounds));
}

TEST(WidgetSettingsAreWrittenWhenTheChangeIsDone) {
    Store state;
    KeptWidgets kept(state);
    const int id = kept.Add(L"waveform", json::Value::Object(), {}, {kMain}, {0, {12, 12, 360, 96}});
    const std::string before = json::Dump(state.Root());
    kept.Update(id, {0.5f}, json::Value::Object(), false);
    CHECK(kept.Find(id)->look.opacity == 0.5f && json::Dump(state.Root()) == before);
    kept.Update(id, {0.4f}, json::Value::Object(), true);
    CHECK(std::fabs(state.Root()[L"widgets"][L"all"].Items()[0][L"look"][L"opacity"].AsNumber() - 0.4) < 0.001);
}

TEST(WidgetsReadWhatMakesSenseInTheFile) {
    Store state;
    Put(state, R"({ "hidden": "yes", "all": [ 5, { "id": 0, "type": "waveform" }, { "id": 2 },
        { "id": 3, "type": "waveform", "look": { "opacity": 0, "background": 1 }, "settings": [] },
        { "id": 3, "type": "again" }, { "id": 4, "type": "from the future", "settings": { "x": 1 } } ],
        "arrangements": [ 1, { "monitors": [], "places": [ { "id": 3 } ] },
          { "monitors": [ { "width": 0, "height": 5, "dpi": 96 } ], "places": [] },
          { "monitors": [ { "x": 0, "y": 0, "width": 1920, "height": 1200, "dpi": 120 } ],
            "places": [ { "id": 3, "monitor": 4, "x": 1, "y": 1, "w": 9, "h": 9 }, { "id": 9, "monitor": 0, "w": 5, "h": 5 },
                        { "id": 3, "monitor": 0, "x": 99999, "y": -500, "w": 450, "h": 120 } ] } ] })");
    KeptWidgets kept(state);
    CHECK(!kept.Hidden() && kept.All().size() == 2);
    const KeptWidget* w = kept.Find(3);
    CHECK(w && w->type == L"waveform" && w->look.opacity == 0.1f && !w->look.background && w->settings.IsObject());
    // Far outside in the file, inside on the screen.
    CHECK(Inside(kept.PlaceOf(3, {kLaptop}, kSize), {kLaptop}));
    // One without any place gets one.
    CHECK(Inside(kept.PlaceOf(4, {kMain}, kSize), {kMain}));
    // What this Mixbar does not know is still there after it has written.
    kept.SetHidden(true);
    Store again;
    Restart(state, again);
    const KeptWidgets next(again);
    CHECK(next.Find(4) && next.Find(4)->type == L"from the future" && next.Find(4)->settings[L"x"].AsInt() == 1);
}

TEST(WidgetsWithoutAMonitorDoNotFall) {
    Store state;
    KeptWidgets kept(state);
    const int id = kept.Add(L"waveform", json::Value::Object(), {}, {}, {0, {12, 12, 360, 96}});
    CHECK(kept.PlaceOf(id, {}, kSize).bounds == (Rect{0, 0, 360, 96}));
    CHECK(Inside(kept.PlaceOf(id, {kMain}, kSize), {kMain}));
}
