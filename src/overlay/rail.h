// The bar at the left edge of the overlay: a button for each panel, with its icon and its name, those for the same purpose
// together, and the gear of the settings at the bottom. The button of an open panel is filled.
#pragma once

#include <functional>
#include <vector>

#include "overlay/panel.h"
#include "ui/layout.h"

namespace mixbar::overlay {

class Rail : public ui::Card {
public:
    explicit Rail(const Panels& panels);

    void SetOpen(const Panel& panel, bool open);
    // Where the screen is too low for all of them with their names, the buttons are lower and have the names as tips.
    void SetNames(bool names);
    std::function<void(Panel& panel)> onClick;

private:
    class Button;

    std::vector<Button*> buttons_;
};

}  // namespace mixbar::overlay
