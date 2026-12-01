#include "wheel/geometry.h"

#include <cmath>

namespace wheel {

namespace {

constexpr float kPi = 3.14159265358979f;

// Folds any angle into [0, 360).
float Wrap(float degrees) {
    float a = std::fmod(degrees, 360.0f);
    if (a < 0) a += 360.0f;
    return a;
}

// Smallest absolute difference between two angles, in [0, 180].
float Distance(float a, float b) {
    const float d = Wrap(a - b);
    return d > 180.0f ? 360.0f - d : d;
}

}  // namespace

Direction DirectionFromKeys(bool up, bool left, bool down, bool right) {
    const int y = (down ? 1 : 0) - (up ? 1 : 0);
    const int x = (right ? 1 : 0) - (left ? 1 : 0);
    if (x == 0 && y == 0) return Direction::None;
    // A lookup on (x, y) in {-1, 0, 1}^2, laid out as rows of y.
    static const Direction table[3][3] = {
        {Direction::UpLeft, Direction::Up, Direction::UpRight},
        {Direction::Left, Direction::None, Direction::Right},
        {Direction::DownLeft, Direction::Down, Direction::DownRight},
    };
    return table[y + 1][x + 1];
}

float DirectionAngle(Direction d) {
    return d == Direction::None ? 0.0f : static_cast<int>(d) * 45.0f;
}

float AngleOf(float dx, float dy) {
    // atan2(x, -y) measures from up, clockwise, because screen y points down.
    return Wrap(std::atan2(dx, -dy) * 180.0f / kPi);
}

int SectorFromAngle(float degrees, int count) {
    if (count <= 0) return -1;
    const float width = 360.0f / count;
    // Shift by half a sector so sector 0 straddles 0 degrees.
    const int s = static_cast<int>(std::floor(Wrap(degrees + width / 2) / width));
    return s % count;
}

int SectorWithHysteresis(float degrees, int count, int current, float margin) {
    if (count <= 0) return -1;
    if (current >= 0 && current < count) {
        const float width = 360.0f / count;
        if (Distance(degrees, current * width) <= width / 2 + margin) return current;
    }
    return SectorFromAngle(degrees, count);
}

int SectorFromDirection(Direction d, int count) {
    if (d == Direction::None || count <= 0) return -1;
    return SectorFromAngle(DirectionAngle(d), count);
}

void Pointer::MoveBy(float dx, float dy, float radius) {
    x_ += dx;
    y_ += dy;
    const float len = Distance();
    if (len > radius && len > 0) {
        x_ *= radius / len;
        y_ *= radius / len;
    }
}

float Pointer::Distance() const {
    return std::sqrt(x_ * x_ + y_ * y_);
}

float PointerSpeedFactor(int windowsSpeed) {
    // The table Windows uses: 1/32 and 1/16 at the bottom, then steps of 1/8 from 1/8 up to 1 at
    // the default of 10, then steps of 1/4 up to 3.5 at 20.
    static const float table[20] = {0.03125f, 0.0625f, 0.125f, 0.25f, 0.375f, 0.5f,  0.625f, 0.75f, 0.875f, 1.0f,
                                    1.25f,    1.5f,    1.75f,  2.0f,  2.25f,  2.5f,  2.75f,  3.0f,  3.25f,  3.5f};
    if (windowsSpeed < 1) windowsSpeed = 1;
    if (windowsSpeed > 20) windowsSpeed = 20;
    return table[windowsSpeed - 1];
}

}  // namespace wheel
