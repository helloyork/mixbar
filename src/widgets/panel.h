// Widgets: the panel where widgets are added and found again, each as a tile that looks like it. A click on one puts its
// settings beside it (card.h), where it can be deleted as well.
#pragma once

#include <memory>

#include "overlay/panel.h"
#include "widgets/host.h"

namespace mixbar::widgets {

inline constexpr wchar_t kPanelId[] = L"widgets";

// `host` outlives it, and its onChanged is the panel's while the panel has a view.
std::unique_ptr<Panel> MakeWidgetsPanel(Services& services, Host& host);

}  // namespace mixbar::widgets
