#include <cmath>
#include <utility>
#include <vector>

#include "check.h"
#include "overlay/geometry.h"

using namespace mixbar::overlay;
using mixbar::ui::kBottom;
using mixbar::ui::kLeft;
using mixbar::ui::kRight;
using mixbar::ui::kTop;

namespace {

constexpr Size kScreen{1920, 1080};
constexpr Rect kRoom{76, 12, 1832, 1056};  // beside something at the left, with a margin of 12 all round

bool Same(const Rect& a, const Rect& b) {
    return std::fabs(a.x - b.x) < 0.01f && std::fabs(a.y - b.y) < 0.01f && std::fabs(a.w - b.w) < 0.01f && std::fabs(a.h - b.h) < 0.01f;
}

// A hand: takes hold of a panel and moves in small steps, as a mouse reports them.
struct Hand {
    Point at, from;
    double time = 10;
    Drag drag;

    Hand(const Rect& panel, unsigned sides, Point grab, std::vector<Rect> others = {}, Size least = {240, 140})
        : at(grab), from(grab), drag(panel, sides, grab, 10, {kScreen, kRoom, std::move(others), least}) {}

    // Moves by this much at so many DIPs a second, one report every 4 ms.
    const Rect& Move(float dx, float dy, float speed = 200) {
        const Point start = at;
        const float length = std::max(std::fabs(dx), std::fabs(dy));
        const int steps = std::max(1, static_cast<int>(std::ceil(length / (speed * 0.004f))));
        for (int i = 1; i <= steps; ++i) {
            at = {start.x + dx * i / steps, start.y + dy * i / steps};
            time += 0.004;
            drag.To(at, time);
        }
        return drag.Bounds();
    }
    Rect Drop() { return drag.Drop(time); }
    // Where the panel would be if nothing held it.
    Rect Free() const { return drag.Start().Offset(at - from); }
};

}  // namespace

// ---- what else there is to line up with

// For a widget the room is all of the screen, and there is the screen without the taskbar within it.
TEST(OverlayEdgesLineUpWithWhatIsAroundThem) {
    const Rect screen{0, 0, kScreen.w, kScreen.h}, work{0, 0, 1920, 1032};
    Drag drag({800, 700, 360, 96}, 0, {900, 750}, 10, {.screen = kScreen, .room = screen, .least = {80, 32}, .margin = 0, .within = {work}});
    double time = 10;
    const auto to = [&](float x, float y) { return drag.To({x, y}, time += 1); };
    CHECK(Same(to(700, 990), {600, 936, 360, 96}));  // its bottom at 1036, caught by 1032
    CHECK(drag.Guides() == std::vector<Guide>{(Guide{false, 1032, 600, 960})});
    CHECK(Same(to(700, 1035), {600, 984, 360, 96}));  // its bottom at 1081, caught by the edge of the screen
    CHECK(drag.Guides() == std::vector<Guide>{(Guide{false, 1080, 600, 960})});
}

TEST(OverlayTheMiddleOfTheScreenCatchesWhatIsMovedAndNotWhatIsResized) {
    const Rect screen{0, 0, kScreen.w, kScreen.h};
    const Drag::Surroundings around{.screen = kScreen, .room = screen, .least = {80, 32}, .margin = 0, .middle = true};
    Drag moved({300, 700, 360, 96}, 0, {400, 750}, 10, around);
    CHECK(Same(moved.To({885, 760}, 11), {780, 710, 360, 96}));  // 5 from the middle, and 10 further down
    CHECK(moved.Guides() == std::vector<Guide>{(Guide{true, 960, 0, 1080})});
    CHECK(Same(moved.To({885, 540}, 12), {780, 492, 360, 96}));  // and now in both directions
    CHECK(moved.Guides().size() == 2);
    CHECK(Same(moved.Drop(13), {780, 492, 360, 96}));
    Drag resized({300, 700, 360, 96}, kRight, {660, 750}, 10, around);
    CHECK(Same(resized.To({957, 750}, 11), {300, 700, 657, 96}));
    CHECK(resized.Guides().empty());
}

// ---- moving

TEST(OverlayAPanelGoesExactlyWithThePointer) {
    Hand hand({700, 300, 360, 400}, 0, {800, 320});
    CHECK(Same(hand.Move(1, 0), {701, 300, 360, 400}));
    for (int i = 0; i < 100; ++i) {
        hand.Move(2.5f, 1.25f, 300);
        CHECK(Same(hand.drag.Bounds(), hand.Free()));
        CHECK(hand.drag.Guides().empty());
    }
    CHECK(Same(hand.Drop(), hand.Free()));
}

TEST(OverlayEdgesCatchAndLetGoAtTwoDistances) {
    Hand hand({400, 300, 360, 400}, 0, {500, 320});
    // Towards the left edge of the room, at 76. Free until it is 7 away.
    hand.Move(-316, 0);  // at 84
    CHECK(Same(hand.drag.Bounds(), {84, 300, 360, 400}));
    hand.Move(-1.5f, 0);
    CHECK(Same(hand.drag.Bounds(), {76, 300, 360, 400}));
    const std::vector<Guide> guides = hand.drag.Guides();
    CHECK(guides.size() == 1 && guides[0] == (Guide{true, 70, 300, 700}));
    // Held on either side, up to 11.
    hand.Move(-17, 0);
    CHECK(hand.drag.Bounds().x == 76);
    hand.Move(21, 0);
    CHECK(hand.drag.Bounds().x == 76);
    // The other direction is free all the time.
    hand.Move(0, 30);
    CHECK(Same(hand.drag.Bounds(), {76, 330, 360, 400}));
    // Then it is under the pointer again, at once and all the way.
    hand.Move(2, 0);
    CHECK(Same(hand.drag.Bounds(), hand.Free()));
    CHECK(hand.drag.Guides().empty());
}

// Nowhere on a slow way across a crowded screen does a panel that goes one way ever go the other, beyond the one
// step of being caught; and a pointer that trembles at any place does not make it jump to and fro.
TEST(OverlaySnappingNeverGoesBackAndForth) {
    const std::vector<Rect> others{{76, 12, 360, 400}, {448, 12, 300, 240}, {452, 300, 420, 300}, {1200, 100, 300, 500}};
    Hand hand({80, 640, 333, 217}, 0, {100, 660}, others);
    float before = hand.drag.Bounds().x;
    int caught = 0;
    bool held = false;
    const auto step = [&](float by) {
        const float x = hand.Move(by, 0).x;
        CHECK(std::fabs(x - hand.Free().x) <= Drag::kHold + 0.01f);
        const bool now = std::fabs(x - hand.Free().x) > 0.01f;
        caught += now && !held;
        held = now;
        return x;
    };
    for (int i = 0; i < 1500; ++i) {
        const float x = step(1);
        CHECK(x >= before - Drag::kCatch);
        // Trembling by a pixel and a half: at most one change, not one each time.
        int changes = 0;
        float last = x;
        for (int j = 0; j < 8; ++j) {
            const float then = std::exchange(last, step(j % 2 ? -1.5f : 1.5f));
            changes += std::fabs(last - then) > 2;
        }
        CHECK(changes <= 1);
        before = last;
    }
    CHECK(caught > 3);
}

TEST(OverlayPanelsMeetWithAGapBetweenThem) {
    const Rect other{800, 200, 300, 300};
    // Beside it, to the left: the right edge comes to 788.
    Hand left({300, 250, 360, 400}, 0, {400, 270}, {other});
    left.Move(123, 0);
    CHECK(Same(left.drag.Bounds(), {428, 250, 360, 400}));
    const std::vector<Guide> guides = left.drag.Guides();
    CHECK(guides.size() == 1 && guides[0] == (Guide{true, 794, 250, 500}));  // in the gap, where both are
    // Below it: 12 under its bottom, and lined up with its left edge.
    Hand below({830, 700, 360, 300}, 0, {900, 720}, {other});
    below.Move(-27, -193);
    CHECK(Same(below.drag.Bounds(), {800, 512, 360, 300}));
    CHECK(below.drag.Guides().size() == 2);
    // Nothing lines up with what it lies on top of.
    Hand over({1200, 250, 360, 240}, 0, {1300, 270}, {other});
    over.Move(-397, 0);
    CHECK(Same(over.drag.Bounds(), {803, 250, 360, 240}));
}

TEST(OverlayAGuideRunsAlongEverythingInLine) {
    const std::vector<Rect> others{{500, 20, 300, 100}, {500, 800, 240, 200}};
    Hand hand({540, 400, 360, 200}, 0, {600, 410}, others);
    hand.Move(-35, 0);
    CHECK(hand.drag.Bounds().x == 500);
    const std::vector<Guide> guides = hand.drag.Guides();
    CHECK(guides.size() == 1 && guides[0] == (Guide{true, 500, 20, 1000}));
}

// Two lines three apart: whichever has it keeps it until the other is clearly nearer.
TEST(OverlayTheLineThatHoldsIsPreferred) {
    const std::vector<Rect> others{{500, 20, 300, 100}, {504, 800, 240, 200}};
    Hand hand({460, 400, 360, 200}, 0, {600, 410}, others);
    hand.Move(34, 0);  // 494: six from the first, ten from the second
    CHECK(hand.drag.Bounds().x == 500);
    hand.Move(9, 0);  // 503: one from the second, three from the first
    CHECK(hand.drag.Bounds().x == 500);
    hand.Move(2, 0);  // 505
    CHECK(hand.drag.Bounds().x == 504);
    hand.Move(-3, 0);  // 502
    CHECK(hand.drag.Bounds().x == 504);
    hand.Move(-3, 0);  // 499
    CHECK(hand.drag.Bounds().x == 500);
}

TEST(OverlayAPanelInLineMovesFromTheFirstPixel) {
    Hand hand({76, 12, 360, 400}, 0, {200, 30});
    hand.Move(1, 0);
    CHECK(Same(hand.drag.Bounds(), {77, 12, 360, 400}));
    hand.Move(4, 5);
    CHECK(Same(hand.drag.Bounds(), {81, 17, 360, 400}));
    // And can be put down there: a little beside is what the hand wanted.
    hand.time += 1;
    CHECK(Same(hand.Drop(), {81, 17, 360, 400}));
    // Once it has been away, the edge catches it again.
    Hand back({76, 12, 360, 400}, 0, {200, 30});
    back.Move(40, 0);
    back.Move(-36, 0);
    CHECK(back.drag.Bounds().x == 76);
}

TEST(OverlayWhatPassesQuicklyIsNotCaughtUntilItStops) {
    const Rect other{800, 700, 300, 300};
    Hand hand({300, 250, 360, 300}, 0, {400, 270}, {other});
    // Past the line at 800 at 2000 DIPs a second.
    for (int i = 0; i < 80; ++i) {
        hand.Move(8, 0, 2000);
        CHECK(Same(hand.drag.Bounds(), hand.Free()));
    }
    // The same way back, and it stops four from the line.
    hand.Move(-136, 0, 2000);
    CHECK(Same(hand.drag.Bounds(), {804, 250, 360, 300}));
    CHECK(hand.drag.Passed());
    CHECK(hand.drag.Rest().x == 800);
    CHECK(!hand.drag.Passed());
    // Let go in full flight, near a line: it was meant.
    Hand thrown({300, 250, 360, 300}, 0, {400, 270}, {other});
    thrown.Move(496, 0, 2000);
    CHECK(thrown.drag.Bounds().x == 796);
    CHECK(thrown.Drop().x == 800);
}

TEST(OverlayAClickOnTheTitleBarMovesNothing) {
    Hand hand({500, 300, 360, 400}, 0, {600, 320});
    hand.Move(2, 1);
    CHECK(Same(hand.Drop(), {500, 300, 360, 400}));
    // Slowly and by as little, it was meant.
    Hand nudge({500, 300, 360, 400}, 0, {600, 320});
    nudge.Move(2, 1);
    nudge.time += 0.5;
    CHECK(Same(nudge.Drop(), {502, 301, 360, 400}));
}

// The panel goes off the screen with the pointer, never further, and comes back inside when it is let go.
TEST(OverlayNothingIsLostOffTheScreen) {
    for (const Point way : {Point{3000, 0}, Point{-3000, 0}, Point{0, 3000}, Point{0, -3000}, Point{2500, 2500}, Point{-2500, -2500}}) {
        Hand hand({500, 300, 360, 400}, 0, {600, 320});
        hand.Move(way.x, way.y, 3000);
        // The place it was taken by is still on the screen.
        const Rect r = hand.drag.Bounds();
        const Point grip{r.x + 100, r.y + 20};
        CHECK(grip.x >= -Drag::kHold && grip.x <= kScreen.w + Drag::kHold && grip.y >= -Drag::kHold && grip.y <= kScreen.h + Drag::kHold);
        CHECK(kRoom.Contains(hand.Drop()));
    }
}

// ---- resizing

TEST(OverlayTheOppositeEdgesNeverMove) {
    const Rect panel{600, 300, 400, 400};
    for (const unsigned sides : {unsigned(kLeft), unsigned(kRight), unsigned(kTop), unsigned(kBottom), kLeft | kTop, kRight | kTop, kLeft | kBottom, kRight | kBottom}) {
        for (const Point way : {Point{900, 700}, Point{-900, -700}, Point{60, -50}}) {
            Hand hand(panel, sides, {600, 300}, {{100, 100, 300, 300}, {1200, 500, 300, 300}});
            for (int i = 0; i < 50; ++i) {
                const Rect r = hand.Move(way.x / 50, way.y / 50, 400);
                CHECK((sides & kLeft) || r.x == panel.x);
                CHECK((sides & kRight) || std::fabs(r.Right() - panel.Right()) < 0.01f);
                CHECK((sides & kTop) || r.y == panel.y);
                CHECK((sides & kBottom) || std::fabs(r.Bottom() - panel.Bottom()) < 0.01f);
                CHECK(r.w >= 239.99f && r.h >= 139.99f);
                CHECK(kRoom.Outset(0.01f).Contains(r));
            }
            CHECK(Same(hand.Drop(), hand.drag.Bounds()));
        }
    }
}

TEST(OverlayResizingStopsAtTheSmallestSizeAndComesBackWithThePointer) {
    Hand hand({600, 300, 400, 400}, kLeft | kTop, {600, 300}, {}, {260, 180});
    hand.Move(300, 300);
    CHECK(Same(hand.drag.Bounds(), {740, 520, 260, 180}));
    // The pointer is 160 and 80 past the edges. They wait until it is back with them.
    hand.Move(-100, -60);
    CHECK(Same(hand.drag.Bounds(), {740, 520, 260, 180}));
    hand.Move(-100, -60);
    CHECK(Same(hand.drag.Bounds(), {700, 480, 300, 220}));
}

TEST(OverlayEdgesSnapWhileResizing) {
    const Rect other{1100, 200, 300, 300};
    Hand hand({600, 300, 400, 400}, kRight, {1000, 400}, {other});
    hand.Move(84, 0);  // 1084: a gap before the other begins at 1088
    CHECK(Same(hand.drag.Bounds(), {600, 300, 488, 400}));
    CHECK(hand.drag.Guides().size() == 1 && hand.drag.Guides()[0].at == 1094);
    Hand bottom({600, 300, 400, 160}, kBottom, {700, 460}, {other});
    bottom.Move(0, 36);  // 496, and the other ends at 500
    CHECK(Same(bottom.drag.Bounds(), {600, 300, 400, 200}));
    Hand edge({600, 300, 400, 400}, kRight | kBottom, {1000, 700});
    edge.Move(0, 365);
    CHECK(edge.drag.Bounds().Bottom() == kRoom.Bottom());
}

// On a screen that has no room for the smallest size, the panel is as small as the room.
TEST(OverlayASmallScreenMakesPanelsSmallerThanTheirLeast) {
    const Size screen{300, 160};
    const Rect room = RoomOn(screen);
    const Rect r = Fit({500, 500, 360, 400}, room);
    CHECK(Same(r, room));
    Drag drag(r, kRight | kBottom, {280, 140}, 0, {screen, room, {}, {240, 140}});
    for (int i = 0; i < 50; ++i) drag.To({280.0f - i * 5, 140.0f - i * 5}, i * 0.01);
    CHECK(room.Contains(drag.Bounds()));
    CHECK(drag.Bounds().w > 0 && drag.Bounds().h > 0);
}

// ---- finding a place

TEST(OverlayNewPanelsFillTheTopRowFirst) {
    std::vector<Rect> panels;
    for (int i = 0; i < 4; ++i) panels.push_back(FindPlace({360, 400}, panels, kRoom));
    for (int i = 0; i < 4; ++i) CHECK(Same(panels[i], {76.0f + 372 * i, 12, 360, 400}));
    // A fifth is too wide for the rest of the row: below.
    panels.push_back(FindPlace({400, 300}, panels, kRoom));
    CHECK(Same(panels[4], {76, 424, 400, 300}));
    // But a narrow one is not.
    panels.push_back(FindPlace({240, 300}, panels, kRoom));
    CHECK(Same(panels[5], {1564, 12, 240, 300}));
}

TEST(OverlayNewPanelsGoAroundWhatIsThere) {
    const Rect middle{500, 300, 800, 500};
    const Rect r = FindPlace({360, 400}, {middle}, kRoom);
    CHECK(Intersect(r.Outset(kGap - 1), middle).Empty() && kRoom.Contains(r));
}

TEST(OverlayWithoutRoomPanelsCascade) {
    const Rect room = RoomOn({800, 600});
    std::vector<Rect> panels;
    for (int i = 0; i < 12; ++i) {
        const Rect r = FindPlace({500, 450}, panels, room);
        CHECK(room.Contains(r));
        for (const Rect& other : panels) CHECK(i > 5 || std::fabs(other.x - r.x) + std::fabs(other.y - r.y) > 10);
        panels.push_back(r);
    }
}

// ---- another screen

TEST(OverlayPanelsKeepTheirDistanceToTheNearerEdge) {
    const Rect from = RoomOn({2560, 1440}), to = RoomOn({1536, 864});
    // In the bottom right corner.
    const Rect corner{from.Right() - 360, from.Bottom() - 300, 360, 300};
    CHECK(Same(Transfer(corner, from, to), {to.Right() - 360, to.Bottom() - 300, 360, 300}));
    // 20 from the left, 30 from the top.
    CHECK(Same(Transfer({from.x + 20, from.y + 30, 360, 300}, from, to), {to.x + 20, to.y + 30, 360, 300}));
    // Larger than the other screen has room for.
    CHECK(Same(Transfer(from, from, to), to));
    // There and back, what fits is where it was.
    const Rect panel{from.x + 400, from.Bottom() - 500, 420, 380};
    CHECK(Same(Transfer(Transfer(panel, from, to), to, from), panel));
}
