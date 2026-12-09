// How Mixbar looks: one dark set of colours, sizes and timings. Flat near-black bodies with a hairline
// round them. Colour is a message and never decoration: the system accent for sound itself, for what is
// on, and for the one thing a panel is for; a warning for what has been silenced; grey for the rest.
//
// Controls and panels take everything from here. A number that only one control needs stays in it.
#pragma once

#include <cstdint>

#include "ui/geometry.h"

namespace mixbar::ui {

// Straight (not premultiplied) sRGB.
struct Color {
    float r = 0, g = 0, b = 0, a = 1;
    constexpr Color Alpha(float alpha) const { return {r, g, b, alpha}; }
    constexpr bool operator==(const Color&) const = default;
};
constexpr Color White(float alpha) { return {1, 1, 1, alpha}; }
constexpr Color Black(float alpha) { return {0, 0, 0, alpha}; }
constexpr Color Rgb(uint32_t hex, float alpha = 1) {
    return {((hex >> 16) & 255) / 255.0f, ((hex >> 8) & 255) / 255.0f, (hex & 255) / 255.0f, alpha};
}
constexpr Color Mix(Color a, Color b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
// WCAG contrast of two opaque colours, from 1 (the same) to 21 (black on white).
float Contrast(Color a, Color b);
// The same hue, lighter by so much of the way from black to white as the eye sees it (OKLab), and as
// vivid as the screen can show it there. Mixing in white instead would wash it out.
Color Lighten(Color c, float by);

// The shadow under a body: a Gaussian blur of its shape, moved down by `drop`.
struct Shadow {
    float blur = 0;  // the standard deviation, in DIPs
    float drop = 0;
    float alpha = 0;
    // How far it reaches beyond the body. Beyond this it is too faint to see.
    float Extent() const { return std::ceil(2.6f * blur + drop); }
};

namespace theme {

// Bodies.
inline constexpr Color kBody = Rgb(0x16171B);        // panels, the rail, the notice card
inline constexpr Color kBodyRaised = Rgb(0x23252B);  // what opens over a panel: a list, a tip
inline constexpr Color kEdge = White(0.11f);         // the hairline round them
inline constexpr Color kDivider = White(0.07f);
inline constexpr Shadow kPanelShadow{14, 8, 0.50f};
inline constexpr Shadow kPopupShadow{10, 5, 0.50f};
inline constexpr Shadow kNoticeShadow{11, 5, 0.46f};

// Text and icons.
inline constexpr Color kText = White(0.96f);
inline constexpr Color kTextDim = White(0.62f);
inline constexpr Color kTextFaint = White(0.40f);

// What sits on a body. Hover lightens, press goes back down: the surface gives under the finger.
inline constexpr Color kControl = White(0.07f);
inline constexpr Color kControlHover = White(0.125f);
inline constexpr Color kControlPress = White(0.05f);
inline constexpr Color kHover = White(0.08f);  // for what has no fill at rest: icon buttons, rows
inline constexpr Color kPress = White(0.04f);
inline constexpr Color kRowHover = White(0.045f);
inline constexpr Color kCurrent = White(0.075f);  // the one among several that is meant: the program in front
inline constexpr Color kTrack = White(0.12f);
inline constexpr Color kOff = Rgb(0xFF8A94);  // silenced; also the only other colour than the accent
inline constexpr float kDisabled = 0.38f;     // opacity of anything that cannot be used now

// Corners.
inline constexpr float kRadiusPanel = 10;
inline constexpr float kRadiusControl = 8;
inline constexpr float kRadiusSmall = 5;

// Spacing.
inline constexpr float kGap = 8;        // between things that belong together
inline constexpr float kPadding = 14;   // a panel's content to its edge
inline constexpr float kControlHeight = 32;
inline constexpr float kMainHeight = 48;  // the button a panel is for
inline constexpr float kIcon = 16;      // glyphs in controls

// Timings, in seconds. Whatever answers the user is there in the first frame; only what follows
// (a highlight fading, a knob arriving) takes time, and never long enough to wait for.
inline constexpr float kFade = 0.12f;
inline constexpr float kMove = 0.16f;
inline constexpr float kOpen = 0.12f;
inline constexpr float kClose = 0.09f;
// The same, or 0 when the user has turned animations off in Windows.
float Seconds(float seconds);

// The system accent, in the three shades it is used in.
struct AccentColors {
    Color fill;    // a large area: the chosen button, a switch that is on
    Color onFill;  // text and icons on it
    Color bright;  // thin things on a dark body, where `fill` would be hard to see
};
AccentColors MakeAccent(Color accent);
const AccentColors& Accent();
// Reads the accent again, and whether animations are on. True when something changed. Windows call
// this when the system says its colours changed.
bool Refresh();
void SetAccent(Color accent);   // another one, until the next Refresh
void SetAnimations(bool on);    // the same for animations: previews and tests do not depend on the machine

}  // namespace theme

}  // namespace mixbar::ui
