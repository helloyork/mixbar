// The list of features. Each has a Register function in its own file that adds its actions; what
// they share between them, they share through objects created here.
#pragma once

#include "features/feature.h"

namespace mixbar {

void RegisterFeatures(Services& services, Actions& actions);

}  // namespace mixbar
