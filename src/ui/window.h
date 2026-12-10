// A window that shows a Scene on top of everything: the overlay, a widget, the notice card.
//
// It has no frame and no background; what shows is what the scene's layers paint, with per-pixel alpha,
// composed by DWM. It never takes the focus unless it is told to, so the program the user is in stays
// "the current program".
//
// It draws only when the scene says that something changed, at once when the last drawing is a few
// milliseconds past, and otherwise with DWM's next frame. There are frames only while something asks for
// them and a timer only while one is set; a window that stands still costs nothing.
//
//   Window window;
//   window.Create({.renderer = Renderer::Hardware});
//   window.SetBounds(monitorRect);
//   Layer& panel = window.GetScene().AddLayer();
//   panel.SetRoot<Card>()...
//   window.Show();
//
// UI thread only. A Window may be destroyed at any time, also from a callback of something in it.
#pragma once

#include <windows.h>

#include <functional>
#include <memory>

#include "ui/device.h"
#include "ui/scene.h"

namespace mixbar::ui {

struct WindowOptions {
    Renderer renderer = Renderer::Software;
    bool mouseThrough = false;  // the mouse goes to the windows below, as if this one were not there
    bool activates = false;     // takes the focus when shown or clicked
    // A program's own window rather than something over everything: in the taskbar and Alt+Tab, among the other
    // windows instead of above them, and taking the focus. Dragged by what `captionAt` says (MixbarSetup.exe).
    bool standalone = false;
    const wchar_t* title = L"Mixbar";
};

class Window {
public:
    Window();
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    bool Create(const WindowOptions& options = {});
    HWND Handle() const;
    Scene& GetScene() const;  // also before Create

    // In physical pixels on the virtual screen. The scene takes its scale from the monitor most of it is
    // on, so ask for the scale of that monitor (MonitorScale) to turn DIPs into these. Another `scale` than
    // the monitor's is for trying out a screen that is not there.
    void SetBounds(const RECT& bounds, float scale = 0);

    // Draws everything, so that Show only has to show it. Not needed for small scenes.
    void Prepare();
    // Draws what is missing and shows the window, in front of the other topmost ones.
    void Show();
    // Hides the window and gives its surfaces back, and the GPU with them, if this was the last to use
    // it. `keep` holds on to them: for something large that has to be there at once the next time. With
    // Renderer::Hardware that is also for what comes and goes often: on an NVIDIA GPU, every Direct2D device
    // ever made left two handles and 0.1 MB behind.
    void Hide(bool keep = false);
    bool Shown() const;

    void SetMouseThrough(bool through);

    // The monitors, their scales or the taskbar have changed. The window is where Windows left it:
    // call SetBounds again. The scene has been laid out for the new scale already.
    std::function<void()> onMonitorsChanged;

    // ---- For a window that takes the focus.

    // A key went down, as a virtual-key code; not while Alt is held.
    std::function<void(UINT vk)> onKey;
    // A click is about to give it the focus. GetForegroundWindow is still the window that has it now.
    std::function<void()> onActivating;
    // Alt+F4, or somebody else asks it to close. It stays: hide it, or do not.
    std::function<void()> onCloseAsked;
    // For a standalone window: whether the window is moved by pressing here, in DIPs from its top left.
    std::function<bool(Point at)> captionAt;

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

// Pixels per DIP on a monitor.
float MonitorScale(HMONITOR monitor);

}  // namespace mixbar::ui
