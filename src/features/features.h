// The list of features. Each has a Register function in its own file that adds its actions and its
// panel; what they share between them, they share through objects created here.
#pragma once

#include <memory>

#include "audio/sessions.h"
#include "features/feature.h"
#include "overlay/panel.h"

namespace mixbar {

void RegisterFeatures(Services& services, Actions& actions, Panels& panels, const std::shared_ptr<audio::Sessions>& sessions);

}  // namespace mixbar
