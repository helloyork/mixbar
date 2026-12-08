// What the overlay remembers, in state.json under "overlay":
//
//   "open": ["volume", "noise"],
//   "screens": [
//     { "width": 2560, "height": 1440, "dpi": 120,
//       "panels": [ { "id": "volume", "x": 95, "y": 15, "w": 450, "h": 500, "collapsed": false }, ... ] },
//     ...
//   ]
//
// Which panels are open is one answer for all screens: an open panel is a feature that runs. Where they are is
// kept for each kind of screen, by its size and scaling, so a laptop that goes to its dock and back
// finds both arrangements as they were left. A screen that has none yet starts with the one changed last,
// carried over so that everything is inside and nothing is hidden behind something else; that is only
// written down once the user changes something there.
//
// Panels are listed from back to front, in pixels of that screen from its top left, unfolded even when they are
// folded up. Closed ones are kept too, so that they open where they were, and so are those of panels this
// Mixbar does not have.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/json.h"
#include "overlay/geometry.h"

namespace mixbar::overlay {

// A kind of screen: size in pixels, and scaling.
struct Screen {
    int width = 0, height = 0, dpi = 96;
    float Scale() const { return dpi / 96.0f; }
    Size InDips() const { return {width / Scale(), height / Scale()}; }
    bool operator==(const Screen&) const = default;
};

struct Placed {
    std::wstring id;
    Rect bounds;  // in DIPs, unfolded
    bool collapsed = false;
    bool operator==(const Placed&) const = default;
};

// `overlay` is the section of state.json in each of these. Whatever in it makes no sense is passed over.

// None when the user has never opened or closed a panel.
std::optional<std::vector<std::wstring>> LoadOpen(const json::Value& overlay);
void SaveOpen(json::Value& overlay, const std::vector<std::wstring>& open);

// The arrangement for this screen, from back to front.
std::vector<Placed> LoadPlaces(const json::Value& overlay, const Screen& screen);
// Writes these, and leaves what is there of other panels behind them.
void SavePlaces(json::Value& overlay, const Screen& screen, const std::vector<Placed>& places);

}  // namespace mixbar::overlay
