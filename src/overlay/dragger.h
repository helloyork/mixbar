// What the user has in hand on the overlay: one layer at a time that goes with the pointer, the lines that show what
// it is lined up with, and the moment it takes a line to catch it once the pointer rests. Where it may go and what
// catches it is the Drag's; what becomes of it afterwards is the owner's. Panels and widgets are moved with the same.
//
// UI thread only.
#pragma once

#include <optional>
#include <vector>

#include "overlay/geometry.h"
#include "ui/scene.h"

namespace mixbar::overlay {

class Dragger {
public:
    explicit Dragger(ui::Scene& scene) : scene_(scene) {}  // which outlives it
    Dragger(const Dragger&) = delete;
    Dragger& operator=(const Dragger&) = delete;

    // `sides` as in ui::Side, or 0 for all of it. Whatever was in hand before is let go of, where it is.
    void Take(ui::Layer& layer, unsigned sides, Point pointer, Drag::Surroundings around);
    bool Busy() const { return layer_ != nullptr; }
    bool Holds(const ui::Layer* layer) const { return layer && layer == layer_; }

    void To(Point pointer);

    // The hand opens. The layer is still where the hand had it, and is now for the owner to bring to `to`: a place
    // inside the room and on whole pixels, or where it came from if this was a click.
    struct Way {
        Rect from, to;
        bool Moved() const { return !(to == from); }
    };
    Way Drop();
    // It is to go back where it came from.
    Way BreakOff();

    // Lets go without a word. Call this before the layer in hand is removed.
    void End();

private:
    void Follow(const Rect& bounds);
    void ShowGuides(const std::vector<Guide>& guides);

    ui::Scene& scene_;
    std::optional<Drag> drag_;
    ui::Layer* layer_ = nullptr;
    ui::Scene::Timer rest_ = 0;
    std::vector<ui::Layer*> guides_;
};

}  // namespace mixbar::overlay
