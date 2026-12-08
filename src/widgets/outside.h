// What the widgets need of Windows: windows to float in, the monitors, and whether something fills one of them. Tests
// bring their own.
#pragma once

#include <windows.h>

#include <functional>
#include <memory>
#include <optional>

#include "overlay/layouts.h"
#include "ui/scene.h"
#include "widgets/places.h"

namespace mixbar::widgets {

// A window of its own for one widget: on top of everything, never in the focus, and the mouse goes through it.
class Float {
public:
    virtual ~Float() = default;
    virtual ui::Scene& GetScene() = 0;  // which lives as long as this, shown or not
    virtual void SetBounds(const RECT& pixels, float scale) = 0;
    virtual void SetHiddenFromCapture(bool hidden) = 0;
    virtual void Show() = 0;
    virtual void Hide() = 0;  // and gives back what was drawn
    virtual bool Shown() const = 0;
    // The monitors are others, or Windows may have moved the window.
    std::function<void()> onMonitorsChanged;
};

// Knows which monitors are filled by a program: in front at the moment, or since it was the last time that something
// came to the front there. There are system callbacks for as long as this exists.
class FullScreen {
public:
    virtual ~FullScreen() = default;
    virtual bool Fills(const Monitor& monitor) = 0;
};

struct Outside {
    std::function<std::unique_ptr<Float>()> open;
    std::function<Monitors()> monitors;
    // The part of a monitor that the taskbar leaves, in DIPs from the monitor's top left.
    std::function<ui::Rect(const Monitor&)> work;
    // `changed` is called on the UI thread when the answer for some monitor is another one.
    std::function<std::unique_ptr<FullScreen>(std::function<void()> changed)> watch;

    // `pretended`: for checks, every monitor is like this one, with a taskbar 48 DIPs high.
    static Outside Real(std::optional<overlay::Screen> pretended = {});
};

// Whether a window that is in front counts as a full-screen program on its monitor. A maximised one does not, though
// it fills the monitor too when the taskbar hides itself. Pure.
bool IsFullScreen(const RECT& window, const RECT& monitor, LONG_PTR style, bool maximised);

}  // namespace mixbar::widgets
