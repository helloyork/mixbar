// The widgets the user has: which, how they are set up, where they are, and whether they are hidden. Kept in
// state.json under "widgets":
//
//   "hidden": false,
//   "all": [
//     { "id": 1, "type": "waveform",
//       "look": { "opacity": 1, "background": false, "hideOverFullScreen": false, "hideFromCapture": false },
//       "settings": { ... the type's own ... } }, ...
//   ],
//   "arrangements": [
//     { "monitors": [ { "x": 0, "y": 0, "width": 2560, "height": 1440, "dpi": 144 }, ... ],
//       "places": [ { "id": 1, "monitor": 0, "x": 980, "y": 1236, "w": 600, "h": 144 }, ... ] }, ...
//   ]
//
// Places are kept for each arrangement of monitors, in pixels of the widget's monitor from its top left: a laptop
// that goes to its dock and back finds both as they were left. In an arrangement that is new, a widget is where it
// was in the one changed last, carried over; that is only written down when the user moves something there.
//
// Whatever in the file makes no sense is passed over, and widgets of a type this Mixbar does not have are kept as
// they are. UI thread only.
#pragma once

#include <string>
#include <vector>

#include "core/json.h"
#include "core/store.h"
#include "widgets/places.h"

namespace mixbar::widgets {

// What every widget has, whatever its type.
struct WidgetLook {
    float opacity = 1;                // 0.1 to 1: one that cannot be seen at all could not be found again
    bool background = false;
    bool hideOverFullScreen = false;  // while a full-screen program is in front on its monitor
    bool hideFromCapture = false;     // not in screenshots, recordings and shared screens
    bool operator==(const WidgetLook&) const = default;
};
WidgetLook LoadLook(const json::Value& look);
json::Value SaveLook(const WidgetLook& look);

struct KeptWidget {
    int id = 0;  // of this one widget, from 1
    std::wstring type;
    WidgetLook look;
    json::Value settings = json::Value::Object();
};

class KeptWidgets {
public:
    explicit KeptWidgets(Store& state);  // which outlives it and has been loaded

    const std::vector<KeptWidget>& All() const { return all_; }  // in the order they were added
    const KeptWidget* Find(int id) const;
    bool Hidden() const { return hidden_; }

    // Each of these has the change written to the disk in a moment. Update with `done` false only remembers it,
    // for a slider that is still being dragged.
    void SetHidden(bool hidden);
    int Add(const std::wstring& type, json::Value settings, const WidgetLook& look, const Monitors& monitors, const Place& place);
    void Remove(int id);
    void Update(int id, const WidgetLook& look, json::Value settings, bool done = true);

    // Where it is in this arrangement, always inside a monitor. `size` is for one that has no place anywhere.
    Place PlaceOf(int id, const Monitors& monitors, ui::Size size) const;
    // Writes down this one's place, and with it where the others are in an arrangement that is new.
    void SetPlace(int id, const Monitors& monitors, const Place& place);

private:
    struct Entry {
        int id = 0;
        Place place;
    };
    struct Arrangement {
        Monitors monitors;
        std::vector<Entry> places;
        const Place* Find(int id) const;
    };

    void Load();
    void Save();
    Arrangement& ArrangementFor(const Monitors& monitors);  // it is the one changed last from now on

    Store& state_;
    bool hidden_ = false;
    std::vector<KeptWidget> all_;
    std::vector<Arrangement> arrangements_;  // the one changed last comes first
};

}  // namespace mixbar::widgets
