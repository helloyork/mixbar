#include <cmath>
#include <string>

#include "check.h"
#include "overlay/layouts.h"

using namespace mixbar;
using namespace mixbar::overlay;

namespace {

constexpr Screen kDesk{2560, 1440, 120};
constexpr Screen kLaptop{1920, 1200, 144};

Rect Px(int x, int y, int w, int h, const Screen& s) { return {x / s.Scale(), y / s.Scale(), w / s.Scale(), h / s.Scale()}; }

// As it comes back after the next start.
json::Value Reloaded(const json::Value& v) {
    const auto again = json::Parse(json::Dump(v));
    CHECK(again.has_value());
    return again.value_or(json::Value());
}

const Placed* Find(const std::vector<Placed>& places, const wchar_t* id) {
    for (const Placed& p : places)
        if (p.id == id) return &p;
    return nullptr;
}

}  // namespace

TEST(OverlayPlacesComeBackToThePixel) {
    for (const int dpi : {96, 120, 144, 168, 192, 240}) {
        const Screen screen{3840, 2160, dpi};
        const std::vector<Placed> places{{L"volume", Px(101, 33, 457, 511, screen), false},
                                         {L"who", Px(777, 1203, 399, 600, screen), true},
                                         {L"noise", Px(95, 15, 450, 500, screen), false}};
        json::Value state = json::Value::Object();
        SavePlaces(state, screen, places);
        CHECK(LoadPlaces(Reloaded(state), screen) == places);  // in this order, too
        // Saving what was loaded changes nothing, however often.
        const std::string written = json::Dump(state);
        for (int i = 0; i < 5; ++i) SavePlaces(state, screen, LoadPlaces(state, screen));
        CHECK(json::Dump(state) == written);
    }
}

TEST(OverlayRemembersWhichPanelsAreOpen) {
    json::Value state = json::Value::Object();
    CHECK(!LoadOpen(state));  // never asked, which is not the same as none
    SaveOpen(state, {});
    CHECK(LoadOpen(Reloaded(state)) && LoadOpen(Reloaded(state))->empty());
    SaveOpen(state, {L"volume", L"noise"});
    CHECK(*LoadOpen(Reloaded(state)) == (std::vector<std::wstring>{L"volume", L"noise"}));
}

// To the laptop's screen and back: both arrangements are there, whatever is done to the other.
TEST(OverlayEveryScreenKeepsItsOwnArrangement) {
    json::Value state = json::Value::Object();
    const std::vector<Placed> desk{{L"volume", Px(1900, 800, 640, 600, kDesk), false}, {L"who", Px(95, 15, 450, 500, kDesk), false}};
    SavePlaces(state, kDesk, desk);

    // First time on the laptop: carried over, all of it inside.
    const std::string before = json::Dump(state);
    std::vector<Placed> laptop = LoadPlaces(state, kLaptop);
    CHECK(json::Dump(state) == before);  // looking writes nothing
    CHECK(laptop.size() == 2);
    const Rect room = RoomOn(kLaptop.InDips());
    for (const Placed& p : laptop) CHECK(room.Outset(0.01f).Contains(p.bounds));
    CHECK(std::fabs(laptop[0].bounds.Right() - (room.Right() - (RoomOn(kDesk.InDips()).Right() - desk[0].bounds.Right()))) < 0.01f);

    laptop[0].bounds = Px(300, 300, 400, 400, kLaptop);
    SavePlaces(state, kLaptop, laptop);
    state = Reloaded(state);
    CHECK(LoadPlaces(state, kDesk) == desk);
    CHECK(LoadPlaces(state, kLaptop)[0].bounds == laptop[0].bounds);
    // The same size at another scaling is another screen. It starts from the one that was changed last.
    const std::vector<Placed> scaled = LoadPlaces(state, {1920, 1200, 96});
    CHECK(std::fabs(scaled[0].bounds.w - laptop[0].bounds.w) < 0.01f);
}

// A bar that is folded up at the bottom is at the bottom of the next screen as well, and unfolds to its height.
TEST(OverlayAFoldedPanelIsCarriedOverAsTheBarItIs) {
    json::Value state = json::Value::Object();
    const Rect from = RoomOn(kDesk.InDips()), to = RoomOn(kLaptop.InDips());
    SavePlaces(state, kDesk, {{L"volume", {from.x, from.Bottom() - 48, 360, 400}, true}});
    const std::vector<Placed> laptop = LoadPlaces(state, kLaptop);
    CHECK(std::fabs(laptop[0].bounds.y - (to.Bottom() - 48)) < 0.5f);
    CHECK(std::fabs(laptop[0].bounds.h - 400) < 0.5f);
}

// Panels that were side by side have no room for that on a small screen. Each can still be seen.
TEST(OverlayASmallerScreenHidesNoPanelBehindAnother) {
    json::Value state = json::Value::Object();
    const Screen large{2560, 1440, 96};
    SaveOpen(state, {L"a", L"b", L"c", L"d"});
    SavePlaces(state, large, {{L"closed", {1100, 500, 400, 400}, false},
                              {L"a", {1150, 520, 360, 320}, false},
                              {L"b", {76, 12, 490, 370}, false},
                              {L"c", {1150, 100, 360, 400}, false},
                              {L"d", {2248, 1416 - 48, 300, 150}, true}});
    for (const Screen& screen : {Screen{1920, 1080, 96}, Screen{1920, 1200, 144}, Screen{1366, 768, 96}, Screen{1080, 1920, 120}}) {
        std::vector<Rect> seen;
        const Rect room = RoomOn(screen.InDips());
        for (const Placed& p : LoadPlaces(state, screen)) {
            CHECK(room.Outset(0.01f).Contains(Rect{p.bounds.x, p.bounds.y, p.bounds.w, p.collapsed ? 48 : p.bounds.h}));
            if (p.id != L"closed") seen.push_back({p.bounds.x, p.bounds.y, p.bounds.w, p.collapsed ? 48 : p.bounds.h});
        }
        for (size_t i = 0; i < seen.size(); ++i)
            CHECK(Covered(seen[i], {seen.begin() + i + 1, seen.end()}) < 0.5f);
    }
}

TEST(OverlayAPanelInTheMiddleIsInTheMiddleOfASmallerScreen) {
    json::Value state = json::Value::Object();
    const Screen large{2560, 1440, 96}, little{1000, 700, 96};
    const Rect from = RoomOn(large.InDips()), to = RoomOn(little.InDips());
    SavePlaces(state, large, {{L"a", {from.Center().x - 150, from.Center().y - 150, 300, 300}, false}});
    const Rect is = LoadPlaces(state, little)[0].bounds;
    CHECK(std::fabs(is.Center().x - to.Center().x) < 1 && std::fabs(is.Center().y - to.Center().y) < 1);
}

TEST(OverlayKeepsThePlacesOfPanelsItDoesNotShow) {
    json::Value state = json::Value::Object();
    SavePlaces(state, kDesk, {{L"later.version", Px(95, 15, 400, 400, kDesk), true}, {L"volume", Px(600, 15, 400, 400, kDesk), false}});
    SavePlaces(state, kDesk, {{L"who", Px(700, 700, 400, 400, kDesk), false}});
    const std::vector<Placed> places = LoadPlaces(state, kDesk);
    CHECK(places.size() == 3 && places.back().id == L"who");
    const Placed* stranger = Find(places, L"later.version");
    CHECK(stranger && stranger->collapsed && stranger->bounds == Px(95, 15, 400, 400, kDesk));
    // Also on a screen that has none of its own yet.
    SavePlaces(state, kLaptop, {{L"who", Px(700, 700, 400, 400, kLaptop), false}});
    CHECK(Find(LoadPlaces(state, kLaptop), L"volume") && Find(LoadPlaces(state, kLaptop), L"later.version"));
}

TEST(OverlayForgetsTheScreensNotUsedForLongest) {
    json::Value state = json::Value::Object();
    for (int i = 0; i < 40; ++i) SavePlaces(state, {1000 + i, 1000, 96}, {{L"volume", {100.0f + i, 100, 300, 300}, false}});
    CHECK(state[L"screens"].Items().size() == 12);
    CHECK(LoadPlaces(state, {1039, 1000, 96})[0].bounds.x == 139);
    CHECK(LoadPlaces(state, {1028, 1000, 96})[0].bounds.x == 128);
}

// The file may have been edited by hand, or come from anywhere.
TEST(OverlayPassesOverWhatMakesNoSense) {
    const auto state = json::Parse(R"({
        "open": ["volume", 7, "", null, "who"],
        "screens": [
            "nonsense", {"width": 0, "height": -5, "dpi": 0, "panels": [{"id": "volume", "x": 1, "y": 1, "w": 9, "h": 9}]},
            {"width": 2560, "height": 1440, "dpi": 120, "panels": [
                7, {"x": 1}, {"id": "who", "x": "a", "y": 10, "w": 400, "h": 300},
                {"id": "flat", "x": 1, "y": 1, "w": 100, "h": 0}, {"id": "huge", "x": 1e300, "y": 5, "w": 400, "h": 400},
                {"id": "who", "x": 500, "y": 10, "w": 400, "h": 300}]}]})");
    CHECK(state.has_value());
    if (!state) return;
    CHECK(*LoadOpen(*state) == (std::vector<std::wstring>{L"volume", L"who"}));
    const std::vector<Placed> places = LoadPlaces(*state, kDesk);
    CHECK(places.size() == 2 && places[0].id == L"who" && places[0].bounds.x == 0);
    CHECK(LoadPlaces(*state, kLaptop).size() == 2);  // the first two entries are no screens to start from
    json::Value changed = *state;
    SavePlaces(changed, kLaptop, places);
    CHECK(changed[L"screens"].Items().size() == 2);
    CHECK(LoadPlaces(json::Value(), kDesk).empty());
}
