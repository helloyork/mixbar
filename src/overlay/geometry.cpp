#include "overlay/geometry.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace mixbar::overlay {

namespace {

using ui::kBottom;
using ui::kLeft;
using ui::kRight;
using ui::kTop;

// Another line takes over from the one that holds the panel only when it is nearer by this much.
constexpr float kLoyalty = 3;
// The speed is taken over this long.
constexpr double kSpeedOver = 0.04;
// A press that moves the pointer by no more than this, and is this short, was a click.
constexpr float kClickMoves = 3;
constexpr double kClickTakes = 0.4;
// How far apart panels are stacked when there is no room left.
constexpr float kCascade = 32;

// Panels that reach into each other by no more than this still count as one above or beside the other: the hand
// has not arrived yet.
constexpr float kOverlap = 24;

constexpr float kHair = 0.5f;

// A rectangle seen along one axis: where it begins and ends on it, and across it.
struct Span {
    float lo, hi, acrossLo, acrossHi;
    Span(const Rect& r, bool horizontal)
        : lo(horizontal ? r.x : r.y),
          hi(horizontal ? r.Right() : r.Bottom()),
          acrossLo(horizontal ? r.y : r.x),
          acrossHi(horizontal ? r.Bottom() : r.Right()) {}
};

float ClampTo(float v, float lo, float hi) { return std::max(lo, std::min(v, hi)); }

}  // namespace

Rect RoomOn(Size screen) {
    const float left = kMargin + kRailWidth + kGap;
    return {left, kMargin, std::max(1.0f, screen.w - left - kMargin), std::max(1.0f, screen.h - 2 * kMargin)};
}

Rect Fit(Rect r, const Rect& room) {
    r.w = std::min(r.w, room.w);
    r.h = std::min(r.h, room.h);
    r.x = ClampTo(r.x, room.x, room.Right() - r.w);
    r.y = ClampTo(r.y, room.y, room.Bottom() - r.h);
    return r;
}

bool RightOnTop(const Rect& r, const std::vector<Rect>& others) {
    return std::any_of(others.begin(), others.end(), [&](const Rect& o) {
        return std::fabs(o.x - r.x) < kCascade / 2 && std::fabs(o.y - r.y) < kCascade / 2;
    });
}

Rect FindPlace(Size size, const std::vector<Rect>& others, const Rect& room) {
    const Rect first = Fit({room.x, room.y, size.w, size.h}, room);
    std::vector<float> xs{first.x, room.Right() - first.w}, ys{first.y, room.Bottom() - first.h};
    for (const Rect& o : others) {
        xs.push_back(o.Right() + kGap);
        ys.push_back(o.Bottom() + kGap);
    }
    std::sort(xs.begin(), xs.end());
    std::sort(ys.begin(), ys.end());

    Rect best = first;
    float least = Covered(first, others);
    for (const float y : ys) {
        for (const float x : xs) {
            const Rect r{x, y, first.w, first.h};
            if (x < room.x || y < room.y || r.Right() > room.Right() + kHair || r.Bottom() > room.Bottom() + kHair) continue;
            // Room for it is room for the gaps round it as well.
            const bool free = std::all_of(others.begin(), others.end(),
                                          [&](const Rect& o) { return Intersect(r.Outset(kGap - kHair), o).Empty(); });
            if (free) return r;
            if (const float share = Covered(r, others); share < least - 0.001f) best = r, least = share;
        }
    }
    // Every title bar can be reached: step aside until no other begins here.
    for (size_t i = 0; i < others.size() && RightOnTop(best, others); ++i) {
        best.x += kCascade;
        best.y += kCascade;
        if (best.Bottom() > room.Bottom()) best.y = room.y;
        if (best.Right() > room.Right()) best.x = room.x;
    }
    return best;
}

Rect Transfer(const Rect& r, const Rect& from, const Rect& to) {
    const auto along = [](float lo, float size, float fromLo, float fromHi, float toLo, float toHi) {
        const float before = lo - fromLo, after = fromHi - (lo + size), free = toHi - toLo - size;
        const float at = before <= after ? before : free - after;
        if (at >= 0 && at <= free) return toLo + at;
        return toLo + free * (before + after > 0 ? before / (before + after) : 0);
    };
    return Fit({along(r.x, r.w, from.x, from.Right(), to.x, to.Right()),
                along(r.y, r.h, from.y, from.Bottom(), to.y, to.Bottom()), r.w, r.h},
               to);
}

float Covered(const Rect& r, const std::vector<Rect>& by) {
    float area = 0;
    for (const Rect& o : by) area += Intersect(r, o).Area();
    return r.Empty() ? 0 : area / r.Area();
}

// ---- Drag

Drag::Drag(const Rect& panel, unsigned sides, Point pointer, double now, Surroundings around)
    : start_(panel), sides_(sides), grabbed_(pointer), began_(now), around_(std::move(around)), bounds_(panel) {
    const Rect& room = around_.room;
    const float w = std::min(around_.least.w, room.w), h = std::min(around_.least.h, room.h);
    const auto set = [&](Axis& a, bool moves, bool low, float lo, float hi, float least, float roomLo, float roomHi) {
        a.moves = moves;
        if (!moves) return;
        a.start = a.raw = low ? lo : hi;
        // A panel that is smaller than it may be, or not inside the room, can stay so but not become more so.
        a.lo = low ? std::min(roomLo, lo) : std::min(lo + least, hi);
        a.hi = low ? std::max(hi - least, lo) : std::max(roomHi, hi);
        a.way.push_back({now, a.raw});
    };
    set(x_, !sides || (sides & (kLeft | kRight)), !(sides & kRight), panel.x, panel.Right(), w, room.x, room.Right());
    set(y_, !sides || (sides & (kTop | kBottom)), !(sides & kBottom), panel.y, panel.Bottom(), h, room.y, room.Bottom());
}

// `horizontal`: for x. What there is to line up with, as the panel is now.
std::vector<Drag::Line> Drag::Lines(bool horizontal) const {
    const Span me(bounds_, horizontal), room(around_.room, horizontal);
    const bool whole = !sides_;
    const bool low = whole || (sides_ & (horizontal ? kLeft : kTop));    // its left or top edge moves
    const bool high = whole || (sides_ & (horizontal ? kRight : kBottom));
    const float size = whole ? me.hi - me.lo : 0;  // from the edge that counts to the other one that moves with it
    std::vector<Line> lines;
    const auto add = [&](float edge, bool isHigh, float at, float from, float to) {
        lines.push_back({isHigh ? edge - size : edge, {horizontal, at, from, to}});
    };
    // Between two things that keep a distance, the guide runs in the middle of it.
    if (low) add(room.lo, false, room.lo - around_.margin / 2, me.acrossLo, me.acrossHi);
    if (high) add(room.hi, true, room.hi + around_.margin / 2, me.acrossLo, me.acrossHi);
    for (const Rect& r : around_.within) {
        const Span w(r, horizontal);
        if (low) add(w.lo, false, w.lo, me.acrossLo, me.acrossHi);
        if (high) add(w.hi, true, w.hi, me.acrossLo, me.acrossHi);
    }
    if (around_.middle && whole) {
        const Span screen({0, 0, around_.screen.w, around_.screen.h}, horizontal);
        const float middle = screen.hi / 2;
        lines.push_back({middle - size / 2, {horizontal, middle, screen.acrossLo, screen.acrossHi}});
    }
    for (const Rect& other : around_.others) {
        const Span o(other, horizontal);
        const float from = std::max(me.acrossLo, o.acrossLo), to = std::min(me.acrossHi, o.acrossHi);
        if (from < to) {  // side by side
            if (low) add(o.hi + kGap, false, o.hi + kGap / 2, from, to);
            if (high) add(o.lo - kGap, true, o.lo - kGap / 2, from, to);
        }
        // Edges in line, however far away the other is. Not when that would put one on top of the other.
        if (to - from > kOverlap) continue;
        const float first = std::min(me.acrossLo, o.acrossLo), last = std::max(me.acrossHi, o.acrossHi);
        if (low) add(o.lo, false, o.lo, first, last);
        if (high) add(o.hi, true, o.hi, first, last);
    }
    // Only lines where the panel could stay.
    const Axis& axis = horizontal ? x_ : y_;
    const float lo = whole ? room.lo : axis.lo, hi = whole ? room.hi - size : axis.hi;
    std::erase_if(lines, [&](const Line& l) { return l.at < lo - kHair || l.at > hi + kHair; });
    return lines;
}

void Drag::Follow(Axis& axis, bool horizontal, bool anySpeed) {
    if (!axis.moves) return;
    if (std::fabs(axis.raw - axis.start) > kHold) axis.been = true;
    if (axis.held && std::fabs(axis.raw - *axis.held) > kHold) axis.held.reset();

    std::optional<float> nearest;
    float distance = axis.held ? std::fabs(axis.raw - *axis.held) - kLoyalty : kCatch + kHair / 2;
    for (const Line& l : Lines(horizontal)) {
        // A panel that is lined up already moves from the first pixel on, and can be put down a little beside.
        if (!axis.been && std::fabs(l.at - axis.start) < kHair) continue;
        const float d = std::fabs(axis.raw - l.at);
        if (d > kCatch || d >= distance) continue;
        nearest = l.at;
        distance = d;
    }
    if (!nearest || nearest == axis.held) return;
    const auto [then, from] = axis.way.front();
    const auto [now, to] = axis.way.back();
    // A pointer that was still and then jumps has taken at least one frame for it.
    const double speed = std::fabs(to - from) / std::max(now - then, 0.008);
    if (!anySpeed && speed > kFast) passed_ = true;
    else axis.held = nearest;
}

void Drag::Place() {
    const float x = x_.Value(), y = y_.Value();
    if (!sides_) {
        bounds_ = {x, y, start_.w, start_.h};
        return;
    }
    // The opposite edges stay exactly where they were.
    bounds_ = start_;
    if (sides_ & kLeft) bounds_.x = x, bounds_.w = start_.Right() - x;
    if (sides_ & kRight) bounds_.w = x - start_.x;
    if (sides_ & kTop) bounds_.y = y, bounds_.h = start_.Bottom() - y;
    if (sides_ & kBottom) bounds_.h = y - start_.y;
}

const Rect& Drag::To(Point pointer, double now) {
    // With the button down, the pointer is reported on other monitors too. The panel stays on this one.
    pointer = {ClampTo(pointer.x, 0, around_.screen.w), ClampTo(pointer.y, 0, around_.screen.h)};
    const Point by = pointer - grabbed_;
    travelled_ = std::max({travelled_, std::fabs(by.x), std::fabs(by.y)});
    for (const auto& [axis, d] : {std::pair<Axis&, float>{x_, by.x}, {y_, by.y}}) {
        if (!axis.moves) continue;
        axis.raw = sides_ ? ClampTo(axis.start + d, axis.lo, axis.hi) : axis.start + d;
        axis.way.push_back({now, axis.raw});
        while (axis.way.size() > 2 && axis.way[1].first <= now - kSpeedOver) axis.way.erase(axis.way.begin());
    }
    passed_ = false;
    Place();  // what there is to line up with depends on where it is
    Follow(x_, true, false);
    Place();
    Follow(y_, false, false);
    Place();
    return bounds_;
}

const Rect& Drag::Rest() {
    passed_ = false;
    Follow(x_, true, true);
    Place();
    Follow(y_, false, true);
    Place();
    return bounds_;
}

Rect Drag::Drop(double now) {
    if (travelled_ <= kClickMoves && now - began_ <= kClickTakes) bounds_ = start_;
    else Rest();
    return sides_ ? bounds_ : Fit(bounds_, around_.room);
}

std::vector<Guide> Drag::Guides() const {
    std::vector<Guide> guides;
    for (const bool horizontal : {true, false}) {
        const Axis& axis = horizontal ? x_ : y_;
        if (!axis.held) continue;
        for (const Line& l : Lines(horizontal)) {
            if (std::fabs(l.at - *axis.held) >= kHair) continue;
            // In line with several: one guide along all of them.
            const auto same = std::find_if(guides.begin(), guides.end(), [&](const Guide& g) {
                return g.vertical == l.guide.vertical && std::fabs(g.at - l.guide.at) < kHair;
            });
            if (same == guides.end()) {
                guides.push_back(l.guide);
            } else {
                same->from = std::min(same->from, l.guide.from);
                same->to = std::max(same->to, l.guide.to);
            }
        }
    }
    return guides;
}

}  // namespace mixbar::overlay
