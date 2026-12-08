// Taking hold of something by its edges, to resize it: panels, and widgets on the overlay.
#pragma once

#include "ui/geometry.h"
#include "ui/view.h"

namespace mixbar::ui {

// How far outside its bounds an edge can still be grabbed. As much as leaves two panels side by side half of the gap
// each. What is grabbed is the root of a layer, which has to reach as far (Layer::SetReach).
inline constexpr float kGripOutside = 6;

// The sides of something this large that a press at `p` takes hold of, in its own coordinates; 0 for none. Near the
// end of an edge that is two of them, unless it is to have no `corners`.
unsigned SidesAt(Size size, Point p, bool corners = true);

// The pointer that says so; `otherwise` when there are none.
Cursor CursorFor(unsigned sides, Cursor otherwise);

}  // namespace mixbar::ui
