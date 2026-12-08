// Where widgets are: on which monitor, and where on it. Pure.
//
// Widgets are there while the user works, not only on the overlay, so they may be anywhere on a monitor, right up to
// its edges. The room for one is the whole monitor; the panels' room (overlay::RoomOn) leaves space for the rail.
#pragma once

#include <cstddef>
#include <vector>

#include "overlay/geometry.h"

namespace mixbar::widgets {

// In pixels on the virtual screen.
struct Monitor {
    int x = 0, y = 0, width = 0, height = 0, dpi = 96;
    float Scale() const { return dpi / 96.0f; }
    ui::Rect Room() const { return {0, 0, width / Scale(), height / Scale()}; }  // in DIPs from its top left
    bool operator==(const Monitor&) const = default;
};

// An arrangement: the main monitor first, the others from left to right and from top to bottom.
using Monitors = std::vector<Monitor>;

struct Place {
    size_t monitor = 0;  // index into the arrangement
    ui::Rect bounds;     // in DIPs from that monitor's top left
    bool operator==(const Place&) const = default;
};

// The monitor in `to` that stands for `from[index]`. The main one stands for the main one: that is where the user
// looks. For another, the one most like it, and the main one when that is all there is. `to` is not empty.
size_t Counterpart(const Monitors& from, size_t index, const Monitors& to);

// The same place in another arrangement: on the counterpart, as far from the nearer edges as it was, and inside.
Place Transfer(const Place& place, const Monitors& from, const Monitors& to);

// Where a new widget goes: at the bottom in the middle of `work`, the monitor without its taskbar, or above those
// that are there already.
ui::Rect PlaceNew(ui::Size size, const std::vector<ui::Rect>& others, const ui::Rect& work);

// Where a card that belongs to a widget goes: to its right, or else to its left, above or below it, whichever leaves it
// uncovered. Inside the room in any case, and where the widget leaves no such place, where the card covers least of it.
ui::Rect PlaceBeside(ui::Size card, const ui::Rect& widget, const ui::Rect& room);

}  // namespace mixbar::widgets
