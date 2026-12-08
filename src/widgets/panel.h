// 挂件: the panel where widgets are added, found again and removed. What one of them looks like is set on the card that
// comes up beside it (card.h).
#pragma once

#include <memory>

#include "overlay/panel.h"
#include "widgets/host.h"

namespace mixbar::widgets {

inline constexpr wchar_t kPanelId[] = L"widgets";

// `host` outlives it, and its onChanged is the panel's while the panel has a view.
std::unique_ptr<Panel> MakeWidgetsPanel(Services& services, Host& host);

}  // namespace mixbar::widgets
