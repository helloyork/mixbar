// Where panels go: what a drag makes of the pointer's way, where a new panel finds room, and what becomes of
// an arrangement on another screen. Pure: rectangles in DIPs from the screen's top left, and a clock that
// is passed in.
#pragma once

#include <optional>
#include <vector>

#include "ui/geometry.h"

namespace mixbar::overlay {

using ui::Point;
using ui::Rect;
using ui::Size;

inline constexpr float kRailWidth = 52;
inline constexpr float kMargin = 12;  // between the screen's edge and what is nearest to it
inline constexpr float kGap = 12;     // between two panels side by side, and between the rail and a panel

// Where panels can rest: the screen without its margins and the rail at the left.
Rect RoomOn(Size screen);

// The rectangle inside the room: moved as little as that takes, and smaller only if it is larger than the room.
Rect Fit(Rect r, const Rect& room);

// Where a panel that has no place yet goes: as far up as there is room for it among the others, and there as
// far to the left. When there is none, where it covers the least, and never right on top of another.
Rect FindPlace(Size size, const std::vector<Rect>& others, const Rect& room);

// Whether one of the others begins where this one does, so that one title bar hides the other.
bool RightOnTop(const Rect& r, const std::vector<Rect>& others);

// The same place in another room. It is as far from the nearer edge as it was, so a panel in the right bottom
// corner is in that corner on every screen. Where the new room is too small for that, what was in the middle
// is in the middle again.
Rect Transfer(const Rect& r, const Rect& from, const Rect& to);

// How much of it these cover, from 0 to 1 or more: where two of them lie on it, both count.
float Covered(const Rect& r, const std::vector<Rect>& by);

// A line that shows what a panel is lined up with.
struct Guide {
    bool vertical = false;
    float at = 0;            // its x, or its y when it is not vertical
    float from = 0, to = 0;  // along it
    bool operator==(const Guide&) const = default;
};

// One drag of a panel, by its title bar or by its edges; or of a widget, for which there is more to line up with.
//
// The panel goes exactly with the pointer, until one of its edges comes near a line: the edges of the room, the
// edges of other panels, and a gap's width beside them. Such a line catches the edge, and holds it until the
// pointer has gone clearly further away than it was when it was caught. The two distances differ, so
// the panel never goes back and forth between caught and free. Each direction is caught and let go by itself.
//
// What goes past a line quickly is on its way to somewhere else and is not caught. It is when it stops there:
// see Passed.
class Drag {
public:
    static constexpr float kCatch = 7, kHold = 11;  // DIPs from the line
    static constexpr float kFast = 600;             // DIPs a second
    static constexpr double kRest = 0.05;           // seconds

    struct Surroundings {
        Size screen;
        Rect room;
        std::vector<Rect> others;  // the other panels
        Size least;                // the panel's smallest size
        float margin = kMargin;    // from the room's edges to those of the screen
        // Its edges can also be lined up with these from inside: the screen without the taskbar, for instance.
        std::vector<Rect> within = {};
        bool middle = false;       // and its middle with that of the screen, if it is moved and not resized
    };

    // `sides` as in ui::Side, the edges that go with the pointer; 0 moves the whole panel.
    Drag(const Rect& panel, unsigned sides, Point pointer, double now, Surroundings around);

    // The pointer moved.
    const Rect& To(Point pointer, double now);
    // Something would have caught the panel but for its speed. Call Rest if the pointer then stands still for
    // kRest seconds.
    bool Passed() const { return passed_; }
    const Rect& Rest();
    // Let go: where it comes to rest. That is inside the room, so it may be a little way from where it was let go.
    // After a click that moved the pointer by a hair, it is where it was.
    Rect Drop(double now);

    const Rect& Bounds() const { return bounds_; }
    const Rect& Start() const { return start_; }
    unsigned Sides() const { return sides_; }
    // What it is held by at the moment.
    std::vector<Guide> Guides() const;

private:
    struct Line {
        float at = 0;  // for the edge that moves; when the whole panel does, for its left or top
        Guide guide;
    };
    struct Axis {
        bool moves = false;
        float start = 0;             // where the edge was
        float raw = 0;               // where the pointer has it
        std::optional<float> held;   // where a line has it
        bool been = false;           // has been away from where it started
        float lo = 0, hi = 0;        // it stays between these, if it is a single edge
        std::vector<std::pair<double, float>> way;  // the last moments, for its speed
        float Value() const { return held.value_or(raw); }
    };

    void Follow(Axis& axis, bool horizontal, bool anySpeed);
    void Place();
    std::vector<Line> Lines(bool horizontal) const;

    const Rect start_;
    const unsigned sides_;
    const Point grabbed_;
    const double began_;
    const Surroundings around_;
    Rect bounds_;
    Axis x_, y_;
    float travelled_ = 0;
    bool passed_ = false;
};

}  // namespace mixbar::overlay
