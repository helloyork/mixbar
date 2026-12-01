#include <cmath>

#include "check.h"
#include "wheel/geometry.h"

using namespace wheel;

namespace {
bool Near(float a, float b) { return std::fabs(a - b) < 0.01f; }
}  // namespace

TEST(KeysSpellDirections) {
    CHECK(DirectionFromKeys(false, false, false, false) == Direction::None);
    CHECK(DirectionFromKeys(true, false, false, false) == Direction::Up);
    CHECK(DirectionFromKeys(false, true, false, false) == Direction::Left);
    CHECK(DirectionFromKeys(false, false, true, false) == Direction::Down);
    CHECK(DirectionFromKeys(false, false, false, true) == Direction::Right);
    // Two perpendicular keys: the diagonal (the design's J+K is down-left).
    CHECK(DirectionFromKeys(false, true, true, false) == Direction::DownLeft);
    CHECK(DirectionFromKeys(true, false, false, true) == Direction::UpRight);
    CHECK(DirectionFromKeys(true, true, false, false) == Direction::UpLeft);
    CHECK(DirectionFromKeys(false, false, true, true) == Direction::DownRight);
    // Opposites cancel; a third key then decides.
    CHECK(DirectionFromKeys(true, false, true, false) == Direction::None);
    CHECK(DirectionFromKeys(false, true, false, true) == Direction::None);
    CHECK(DirectionFromKeys(false, true, true, true) == Direction::Down);
    CHECK(DirectionFromKeys(true, true, true, true) == Direction::None);
}

TEST(AnglesReadLikeAClock) {
    CHECK(Near(AngleOf(0, -1), 0));
    CHECK(Near(AngleOf(1, 0), 90));
    CHECK(Near(AngleOf(0, 1), 180));
    CHECK(Near(AngleOf(-1, 0), 270));
    CHECK(Near(AngleOf(1, -1), 45));
    CHECK(Near(DirectionAngle(Direction::UpLeft), 315));
}

TEST(SectorsAreCentredClockwiseFromTop) {
    CHECK(SectorFromAngle(0, 8) == 0);
    CHECK(SectorFromAngle(22.4f, 8) == 0);
    CHECK(SectorFromAngle(22.6f, 8) == 1);
    CHECK(SectorFromAngle(359, 8) == 0);
    CHECK(SectorFromAngle(337.4f, 8) == 7);
    CHECK(SectorFromAngle(-10, 8) == 0);
    CHECK(SectorFromAngle(720 + 90, 8) == 2);
    CHECK(SectorFromAngle(90, 4) == 1);
    CHECK(SectorFromAngle(200, 1) == 0);
    CHECK(SectorFromAngle(10, 0) == -1);
}

TEST(KeyboardDirectionsPickTheNearestSector) {
    for (int d = 0; d < 8; ++d) CHECK(SectorFromDirection(static_cast<Direction>(d), 8) == d);
    CHECK(SectorFromDirection(Direction::Right, 4) == 1);
    CHECK(SectorFromDirection(Direction::Left, 4) == 3);
    CHECK(SectorFromDirection(Direction::Down, 6) == 3);
    CHECK(SectorFromDirection(Direction::None, 8) == -1);
}

TEST(HysteresisHoldsTheCurrentSectorNearItsEdge) {
    // Sector 0 spans [-22.5, 22.5) on an 8-sector wheel.
    CHECK(SectorWithHysteresis(25, 8, 0, 8) == 0);
    CHECK(SectorWithHysteresis(31, 8, 0, 8) == 1);
    CHECK(SectorWithHysteresis(25, 8, -1, 8) == 1);
    CHECK(SectorWithHysteresis(340, 8, 0, 8) == 0);
    CHECK(SectorWithHysteresis(328, 8, 0, 8) == 7);
}

TEST(PointerFollowingTheCursorIsExactAndUncapped) {
    // What the user sees is what is selected: no cap, no smoothing, however far the cursor goes.
    Pointer p;
    p.MoveTo(400, -30);
    CHECK(Near(p.X(), 400) && Near(p.Y(), -30));
    CHECK(SectorFromAngle(p.Angle(), 8) == 2);
    p.MoveTo(-5, -300);
    CHECK(SectorFromAngle(p.Angle(), 8) == 0);
    CHECK(Near(p.Distance(), std::sqrt(25.0f + 90000.0f)));
}

TEST(PointerIntegratingRawMovementRidesTheRim) {
    Pointer p;
    p.MoveBy(10, 0, 100);
    CHECK(Near(p.X(), 10));
    p.MoveBy(500, 0, 100);  // a long push right stops at the rim
    CHECK(Near(p.X(), 100) && Near(p.Y(), 0));
    CHECK(SectorFromAngle(p.Angle(), 8) == 2);
    // A flick up turns it at once; nothing of the overshoot has to be undone first.
    p.MoveBy(0, -250, 100);
    CHECK(Near(p.Distance(), 100));
    CHECK(SectorFromAngle(p.Angle(), 8) == 0);
}

TEST(PointerSpeedMatchesTheWindowsTable) {
    CHECK(Near(PointerSpeedFactor(10), 1.0f));
    CHECK(Near(PointerSpeedFactor(1), 0.03125f));
    CHECK(Near(PointerSpeedFactor(3), 0.125f));
    CHECK(Near(PointerSpeedFactor(6), 0.5f));
    CHECK(Near(PointerSpeedFactor(11), 1.25f));
    CHECK(Near(PointerSpeedFactor(20), 3.5f));
    CHECK(Near(PointerSpeedFactor(0), 0.03125f));
    CHECK(Near(PointerSpeedFactor(99), 3.5f));
}
