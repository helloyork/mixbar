// Three panels that do nothing for the user, to check the overlay with and to start from when writing a real
// one. They exist only when Mixbar is started with --sample-panels.
#pragma once

#include "overlay/panel.h"

namespace mixbar {

// The ids of all of them begin with this, and no other panel's does.
inline constexpr wchar_t kSamplePrefix[] = L"sample.";

// "sample.settings": controls whose values are kept in state.json.
// "sample.levels":   a list of made-up programs that is refreshed ten times a second and changes its order.
// "sample.recorder": something that runs on a thread of its own from Start to Stop, seen or not.
void RegisterSamplePanels(Services& services, Panels& panels);

}  // namespace mixbar
