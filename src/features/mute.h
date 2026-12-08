// The sector that mutes the program in front, and unmutes it: `mute.foreground`.
//
// It sets the same switch as the system's volume mixer, so the state shows there as well and Windows
// remembers it by program.
#pragma once

#include <memory>

#include "audio/sessions.h"
#include "features/feature.h"

namespace mixbar {

void RegisterMute(Services& services, Actions& actions, std::shared_ptr<audio::Sessions> sessions);

}  // namespace mixbar
