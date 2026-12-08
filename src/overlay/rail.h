// The bar at the left edge of the overlay: a button for each panel, grouped by what the user is after. An open
// panel's button is in the accent colour with a mark beside it; its name shows while the pointer is there.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "overlay/panel.h"
#include "ui/layout.h"

namespace mixbar::overlay {

class Rail : public ui::Card {
public:
    explicit Rail(const Panels& panels);

    void SetOpen(const Panel& panel, bool open);
    std::function<void(Panel& panel)> onClick;

protected:
    void OnReset() override;

private:
    class Button;

    void ShowName(const Button& button);
    void HideName();

    std::vector<Button*> buttons_;
    uint64_t name_ = 0;  // the layer with the name in it, or 0
};

}  // namespace mixbar::overlay
