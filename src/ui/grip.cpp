#include "ui/grip.h"

namespace mixbar::ui {

namespace {

// Little inside, because there are lists and buttons.
constexpr float kInside = 3;
// This near to the end of an edge it is the corner.
constexpr float kCorner = 18;

}  // namespace

unsigned SidesAt(Size size, Point p, bool corners) {
    const Rect all{0, 0, size.w, size.h};
    if (!all.Outset(kGripOutside).Contains(p) || all.Inset(kInside).Contains(p)) return 0;
    const bool left = p.x < kInside, right = p.x >= all.w - kInside, top = p.y < kInside, bottom = p.y >= all.h - kInside;
    unsigned sides = (left ? kLeft : 0u) | (right ? kRight : 0u) | (top ? kTop : 0u) | (bottom ? kBottom : 0u);
    if (!corners) return sides;
    if (!top && !bottom) sides |= p.y < kCorner ? kTop : p.y >= all.h - kCorner ? kBottom : 0u;
    if (!left && !right) sides |= p.x < kCorner ? kLeft : p.x >= all.w - kCorner ? kRight : 0u;
    return sides;
}

Cursor CursorFor(unsigned sides, Cursor otherwise) {
    switch (sides) {
    case kLeft:
    case kRight: return Cursor::SizeWE;
    case kTop:
    case kBottom: return Cursor::SizeNS;
    case kLeft | kTop:
    case kRight | kBottom: return Cursor::SizeNWSE;
    case kRight | kTop:
    case kLeft | kBottom: return Cursor::SizeNESW;
    default: return otherwise;
    }
}

}  // namespace mixbar::ui
