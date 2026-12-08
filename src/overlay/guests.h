// What else there is on the overlay than panels: the widgets, which are moved and set up there. They bring layers of
// their own and see to everything that happens on those. The desk tells them when it comes and goes, and asks them
// before it acts on something that may be meant for them.
#pragma once

#include <windows.h>

#include "overlay/layouts.h"
#include "ui/scene.h"

namespace mixbar::overlay {

class Guests {
public:
    virtual ~Guests() = default;

    // The overlay comes up on this screen, which has its top left corner at `origin` among all monitors. Layers that
    // are added now lie under the rail and the panels.
    virtual void Come(ui::Scene& scene, const Screen& screen, POINT origin) = 0;
    // The screen is another one, or somewhere else.
    virtual void Move(const Screen& screen, POINT origin) = 0;
    // The overlay is put away. The desk lets every layer fade and then removes it, so these are not to be touched
    // after this call.
    virtual void Go() = 0;
    // Esc, or a click beside everything: something of theirs may have to close before the overlay does. True if
    // something did.
    virtual bool Dismiss() = 0;
};

}  // namespace mixbar::overlay
