// The list of features. Each has a Register function in its own file that adds its actions and its
// panel; what they share between them, they share through objects created here.
#pragma once

#include "features/feature.h"
#include "overlay/panel.h"

namespace mixbar {

void RegisterFeatures(Services& services, Actions& actions, Panels& panels);

}  // namespace mixbar
