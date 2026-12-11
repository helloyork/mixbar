// The overlay's background: what lies over the screen behind the rail and the panels, so that it is plain that the
// overlay is up. The user chooses it in Settings, and settings.json keeps it:
//
//   "overlay": { "background": "dim" }      // or "blur"
//
// More kinds can follow (a colour, a picture): each is a name in the file and a BackgroundLook.
//
// Header only: the settings panel, which is a feature, uses it as well as the overlay.
#pragma once

#include <functional>

#include "core/json.h"

namespace mixbar::overlay {

enum class Background {
    Dim,   // a dark veil: one colour, which DWM stretches over the screen, so there is nothing to draw. The default
    Blur,  // the screen behind blurred by DWM, under a lighter veil, so that the panels stand out from it
};

// What a background is made of.
struct BackgroundLook {
    float veil = 0;          // the opacity of the black over the screen
    bool blur = false;       // DWM blurs what is behind the overlay's window
    bool busiesGpu = false;  // DWM works on it for every frame the overlay is shown, not only when something changes
};

inline BackgroundLook LookOf(Background background) {
    switch (background) {
    case Background::Blur: return {.veil = 0.30f, .blur = true, .busiesGpu = true};
    case Background::Dim: break;
    }
    return {.veil = 0.45f};
}

// Its name in settings.json.
inline const wchar_t* NameOf(Background background) {
    return background == Background::Blur ? L"blur" : L"dim";
}

// From the root of settings.json. Missing, not a string, or a name this Mixbar does not know (a newer one wrote it):
// Dim. What is in the file stays as it is until the user chooses something else.
inline Background ReadBackground(const json::Value& settings) {
    return settings[L"overlay"][L"background"].AsString() == NameOf(Background::Blur) ? Background::Blur : Background::Dim;
}
// Into the object "overlay" of settings.json.
inline void WriteBackground(json::Value& overlay, Background background) {
    overlay.Set(L"background", NameOf(background));
}

// Whether choosing it has to be confirmed first: it keeps the GPU busy, and there is no discrete GPU to take that.
inline bool AskBeforeChoosing(Background background, bool discreteGpu) {
    return LookOf(background).busiesGpu && !discreteGpu;
}

// The background the user has chosen, between the settings panel, which reads and writes settings.json, and the
// overlay, which follows a change at once, also while it is shown. UI thread only.
class BackgroundChoice {
public:
    Background Get() const { return chosen_; }
    // Tells onChanged when it is another than before.
    void Set(Background background) {
        if (background == chosen_) return;
        chosen_ = background;
        if (onChanged) onChanged();
    }
    std::function<void()> onChanged;

private:
    Background chosen_ = Background::Dim;
};

}  // namespace mixbar::overlay
