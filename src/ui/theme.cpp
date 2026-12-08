#include "ui/theme.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace mixbar::ui {

namespace {

float Linear(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }

float Encoded(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f; }

float Luminance(Color c) { return 0.2126f * Linear(c.r) + 0.7152f * Linear(c.g) + 0.0722f * Linear(c.b); }

}  // namespace

float Contrast(Color a, Color b) {
    const float x = Luminance(a), y = Luminance(b);
    return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
}

Color Lighten(Color c, float by) {
    // To OKLab: https://bottosson.github.io/posts/oklab/
    const float r = Linear(c.r), g = Linear(c.g), b = Linear(c.b);
    const float l = std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float s = std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    const float light = std::min(1.0f, 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s + by);
    float da = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
    float db = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
    // And back, with less colour until the screen has it. Any grey can be shown.
    for (int i = 0;; ++i) {
        if (i == 40) da = db = 0;
        const float x = light + 0.3963377774f * da + 0.2158037573f * db;
        const float y = light - 0.1055613458f * da - 0.0638541728f * db;
        const float z = light - 0.0894841775f * da - 1.2914855480f * db;
        const float l3 = x * x * x, m3 = y * y * y, s3 = z * z * z;
        const float rgb[] = {4.0767416621f * l3 - 3.3077115913f * m3 + 0.2309699292f * s3,
                             -1.2684380046f * l3 + 2.6097574011f * m3 - 0.3413193965f * s3,
                             -0.0041960863f * l3 - 0.7034186147f * m3 + 1.7076147010f * s3};
        const bool shown = std::all_of(std::begin(rgb), std::end(rgb), [](float v) { return v >= -0.001f && v <= 1.001f; });
        if (shown || i >= 40) {
            const auto out = [](float v) { return Encoded(std::clamp(v, 0.0f, 1.0f)); };
            return {out(rgb[0]), out(rgb[1]), out(rgb[2]), c.a};
        }
        da *= 0.95f;
        db *= 0.95f;
    }
}

namespace theme {

namespace {

struct System {
    Color accent;
    bool animations = true;
    bool operator==(const System&) const = default;
};

System ReadSystem() {
    System s;
    // AccentPalette holds the accent's eight shades as RGBA, lightest first; the fourth is the accent
    // itself, the colour UISettings reports as Accent. DWM's AccentColor is not a substitute: it
    // follows the title-bar colour, which can be set apart from the accent.
    BYTE palette[32];
    DWORD size = sizeof(palette);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                     L"AccentPalette", RRF_RT_REG_BINARY, nullptr, palette, &size) == ERROR_SUCCESS &&
        size >= 16)
        s.accent = {palette[12] / 255.0f, palette[13] / 255.0f, palette[14] / 255.0f, 1};
    else
        s.accent = Rgb(0x0078D4);  // the Windows default blue
    BOOL on = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0)) s.animations = on != FALSE;
    return s;
}

System g_system;
AccentColors g_accent;
bool g_read = false;

}  // namespace

AccentColors MakeAccent(Color accent) {
    const Color body = kBody.Alpha(1), white = White(1);
    // People choose navy, and black, for an accent. Lift it until it can be told from a dark body.
    auto lifted = [&](float by, float contrast) {
        while (by < 1 && Contrast(Lighten(accent, by), body) < contrast) by += 0.02f;
        return by > 0 ? Lighten(accent, by) : accent;
    };
    AccentColors a;
    a.fill = lifted(0, 2.2f);
    a.bright = lifted(0.10f, 5.5f);
    // White where it can be read at all, as Windows does it: dark text only on yellows and pastels.
    a.onFill = Contrast(white, a.fill) >= 2.2f ? white : Rgb(0x15161A);
    return a;
}

const AccentColors& Accent() {
    if (!g_read) Refresh();
    return g_accent;
}

bool Refresh() {
    const System now = ReadSystem();
    const bool changed = !g_read || now != g_system;
    g_system = now;
    g_accent = MakeAccent(now.accent);
    g_read = true;
    return changed;
}

void SetAccent(Color accent) {
    if (!g_read) Refresh();
    g_system.accent = accent;
    g_accent = MakeAccent(accent);
}

void SetAnimations(bool on) {
    if (!g_read) Refresh();
    g_system.animations = on;
}

float Seconds(float seconds) {
    if (!g_read) Refresh();
    return g_system.animations ? seconds : 0;
}

}  // namespace theme

}  // namespace mixbar::ui
