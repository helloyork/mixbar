// The wheel itself: a ring of sectors that appears on top of everything without taking focus.
//
// Everything it needs (the window, the graphics device, the composition surface) is created once,
// up front, so opening it never waits. It never activates, so the program that was in front stays
// in front; that is what keeps "the current program" meaning the user's program and not the wheel.
//
// Selection comes from two places. Steer() takes a direction from the keyboard. The mouse selects
// by direction alone, as in game wheels and pie menus: the sector highlighted is the one lying in
// the direction from the wheel's centre to where the mouse points, and an indicator on the centre
// disc shows that direction continuously. Where the mouse "points" is the cursor itself while the
// cursor is visible, and a virtual pointer moved by raw input while a game hides or pins the
// cursor (see Pointer in geometry.h). A keyboard choice holds until the mouse moves on purpose.
#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "wheel/geometry.h"

namespace wheel {

struct Item {
    std::wstring label;
    wchar_t glyph = 0;  // a code point in Segoe Fluent Icons (Segoe MDL2 Assets on Windows 10); 0 for none
    bool on = false;    // the sector is a switch, and what it switches is on
    std::wstring detail;  // a smaller second line: what the label is about right now; empty for none
    // A letter or two drawn as the icon in place of the glyph, as mixing desks write S on the solo button. It is set in
    // Segoe UI Semibold and sized to look as large as the glyphs of the other sectors. Empty for the glyph.
    std::wstring iconText;
};

// What the middle of the wheel shows: a large value with a caption under it.
struct Center {
    std::wstring value;
    std::wstring caption;
};

// Where the wheel is drawn. Software (WARP) is the default: the wheel redraws only when it opens
// and when the selection moves, which takes well under a millisecond either way, and a software
// device keeps the GPU driver out of a process that otherwise sits idle all day. Measured on an
// NVIDIA machine: 10 MB private and 16 threads with WARP, against 60 MB and 88 threads with the
// GPU, mostly the driver's. The open and close animations run in DWM either way.
enum class Renderer { Software, Hardware };

class Wheel {
public:
    Wheel();
    ~Wheel();
    Wheel(const Wheel&) = delete;
    Wheel& operator=(const Wheel&) = delete;

    bool Create(HINSTANCE instance, Renderer renderer = Renderer::Software);

    // Sector 0 is at the top and the rest follow clockwise. Eight at most is the sensible limit:
    // beyond that a flick no longer lands reliably.
    void SetItems(std::vector<Item> items);
    void SetCenter(Center center);
    // Draws in this colour (0xRRGGBB) from now on, in place of the system's accent colour, which the wheel otherwise
    // follows. For pictures that have to look the same on every computer.
    void SetAccent(uint32_t rgb);

    // Shows the wheel centred on a screen point, kept wholly on that point's monitor. If a screen
    // edge pushes the wheel away from the point and the cursor is in use, the cursor is moved to
    // the wheel's centre, so that it starts out pointing at nothing.
    void Open(POINT anchor);
    void Steer(Direction d);
    // Points the wheel as the mouse would, with an offset from its centre in DIPs; (0, 0) points
    // nowhere. For a gamepad stick, and for checking the indicator without touching the mouse.
    void Aim(float dx, float dy);
    // Hides the wheel. With `commit`, the selected sector (if any) is reported through onCommit,
    // after the wheel has begun to fade.
    void Close(bool commit);
    bool IsOpen() const;
    int Selected() const;
    // Whether the latest opening reads raw movement because the cursor was hidden or pinned.
    bool MouseLocked() const;

    std::function<void(int sector)> onCommit;
    // The selection moved while the wheel is open, to this sector or to none (-1). Setting the items or the
    // centre from here is fine.
    std::function<void(int sector)> onSelect;
    std::function<void(int delta)> onScroll;  // mouse wheel while open; WHEEL_DELTA (120) per notch

    // Paints the wheel into a PNG without showing anything, for checking its look. `aim` is the
    // indicator's angle in degrees, or negative for none. `backdrop` puts a plain background behind
    // the wheel so the shadow and edges are visible.
    bool RenderPng(const std::wstring& path, UINT dpi, int selected, float aim, bool backdrop, std::wstring* error);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace wheel
