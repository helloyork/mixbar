// Points, sizes and rectangles. Everything above the compositor is measured in DIPs (1/96 inch, y
// downwards); `scale` is how many physical pixels one DIP is on the monitor at hand (1.5 at 144 DPI).
#pragma once

#include <algorithm>
#include <cmath>

namespace mixbar::ui {

// "As much as you like", for measuring without a limit in one direction.
inline constexpr float kUnbounded = 1e6f;

struct Point {
    float x = 0, y = 0;
    bool operator==(const Point&) const = default;
};
inline Point operator+(Point a, Point b) { return {a.x + b.x, a.y + b.y}; }
inline Point operator-(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }

struct Size {
    float w = 0, h = 0;
    bool operator==(const Size&) const = default;
};

struct Insets {
    float left = 0, top = 0, right = 0, bottom = 0;
    constexpr Insets() = default;
    constexpr Insets(float all) : left(all), top(all), right(all), bottom(all) {}
    constexpr Insets(float horizontal, float vertical)
        : left(horizontal), top(vertical), right(horizontal), bottom(vertical) {}
    constexpr Insets(float l, float t, float r, float b) : left(l), top(t), right(r), bottom(b) {}
    float Horizontal() const { return left + right; }
    float Vertical() const { return top + bottom; }
    bool operator==(const Insets&) const = default;
};

// The sides of a rectangle, to be added up: kLeft | kTop is a corner.
enum Side : unsigned { kLeft = 1, kTop = 2, kRight = 4, kBottom = 8 };

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;

    float Right() const { return x + w; }
    float Bottom() const { return y + h; }
    Point Origin() const { return {x, y}; }
    Point Center() const { return {x + w / 2, y + h / 2}; }
    bool Empty() const { return w <= 0 || h <= 0; }
    float Area() const { return Empty() ? 0 : w * h; }
    bool Contains(Point p) const { return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h; }
    bool Contains(const Rect& r) const {
        return r.x >= x && r.y >= y && r.Right() <= Right() && r.Bottom() <= Bottom();
    }
    Rect Offset(Point by) const { return {x + by.x, y + by.y, w, h}; }
    Rect Inset(const Insets& i) const {
        return {x + i.left, y + i.top, std::max(0.0f, w - i.Horizontal()), std::max(0.0f, h - i.Vertical())};
    }
    Rect Outset(float by) const { return {x - by, y - by, w + 2 * by, h + 2 * by}; }
    bool operator==(const Rect&) const = default;
};

inline Rect Intersect(const Rect& a, const Rect& b) {
    const float x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    return {x, y, std::max(0.0f, std::min(a.Right(), b.Right()) - x), std::max(0.0f, std::min(a.Bottom(), b.Bottom()) - y)};
}

// An empty rectangle adds nothing.
inline Rect Union(const Rect& a, const Rect& b) {
    if (a.Empty()) return b;
    if (b.Empty()) return a;
    const float x = std::min(a.x, b.x), y = std::min(a.y, b.y);
    return {x, y, std::max(a.Right(), b.Right()) - x, std::max(a.Bottom(), b.Bottom()) - y};
}

// The nearest position that falls on a pixel edge. Halves go down the screen, also below zero, so
// that equal distances stay equal wherever they are.
inline float SnapToPixel(float dips, float scale) { return std::floor(dips * scale + 0.5f) / scale; }

// Both edges to pixel edges, not the origin and the size: neighbours that shared an edge still do.
inline Rect SnapToPixel(const Rect& r, float scale) {
    const float x = SnapToPixel(r.x, scale), y = SnapToPixel(r.y, scale);
    return {x, y, SnapToPixel(r.Right(), scale) - x, SnapToPixel(r.Bottom(), scale) - y};
}

}  // namespace mixbar::ui
