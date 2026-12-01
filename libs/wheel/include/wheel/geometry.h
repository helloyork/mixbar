// The geometry behind the wheel: which sector a key combination or a mouse movement points at.
// Nothing here touches the system, so all of it is tested directly.
//
// Angles are in degrees, measured clockwise from straight up, the way a clock face reads.
// Sector 0 is centred on straight up and the rest follow clockwise, so on an eight-sector wheel
// sector i is centred on i * 45 degrees.
#pragma once

namespace wheel {

// The eight compass directions, clockwise from up.
enum class Direction : int { None = -1, Up = 0, UpRight, Right, DownRight, Down, DownLeft, Left, UpLeft };

// The direction a set of held keys spells. One key is its own direction; two perpendicular keys
// are the diagonal between them; opposite keys cancel each other out.
Direction DirectionFromKeys(bool up, bool left, bool down, bool right);

float DirectionAngle(Direction d);  // Up = 0, Right = 90, ...

// Angle of a screen-space vector, whose y grows downward. (0, -1) is 0 degrees.
float AngleOf(float dx, float dy);

// The sector an angle falls in on a wheel with `count` sectors.
int SectorFromAngle(float degrees, int count);

// Like SectorFromAngle, but stays on `current` until the angle is `margin` degrees past its
// edge, so a pointer resting on a boundary does not make the highlight flicker between two sectors.
int SectorWithHysteresis(float degrees, int count, int current, float margin);

// The sector a keyboard direction selects: the one whose centre is nearest to it. On wheels with
// fewer than eight sectors two directions can land on the same sector; that is intended.
int SectorFromDirection(Direction d, int count);

// Where the mouse points on the wheel: an offset from the wheel's centre, in physical pixels.
//
// Selection is the direction of this offset and nothing else, as in game wheels and pie menus, so
// the highlighted sector is always the one the user is looking towards:
//  - while the cursor is visible, the offset is exactly the cursor's offset from the centre
//    (MoveTo), pointer acceleration and all, because the cursor is what the user is watching;
//  - while a game hides or pins the cursor, raw movement is integrated instead (MoveBy) and capped
//    at a radius, like a game's virtual pointer riding the rim, so turning to another sector
//    never means first undoing an overshoot.
class Pointer {
public:
    void MoveTo(float x, float y) {
        x_ = x;
        y_ = y;
    }
    void MoveBy(float dx, float dy, float radius);

    float X() const { return x_; }
    float Y() const { return y_; }
    float Distance() const;
    float Angle() const { return AngleOf(x_, y_); }

private:
    float x_ = 0, y_ = 0;
};

// The cursor-speed multiplier Windows applies for its pointer speed setting (1-20, default 10 = 1x),
// without "Enhance pointer precision". Turns raw mouse counts into roughly the pixels the cursor
// would have moved.
float PointerSpeedFactor(int windowsSpeed);

}  // namespace wheel
