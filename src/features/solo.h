// The sector that silences everybody but the program in front, and gives it all back: `solo`.
//
// What it mutes and gives back is decided in solo_rules.h. This part carries it out: it keeps what has
// to be restored in state.json (written before anything is muted), listens to the sessions while Solo is
// on, and ends Solo when its program or Mixbar does.
//
// Windows remembers a mute by program, so a program that was muted and is not running when Solo ends
// would come back silent some day. Solo goes on listening for just those, also across restarts of
// Mixbar, until the last of them has been heard again.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "audio/sessions.h"
#include "features/feature.h"

namespace mixbar {

// `exists` tells whether an executable is still there; tests have executables of their own.
void RegisterSolo(Services& services, Actions& actions, std::shared_ptr<audio::Sessions> sessions,
                  std::function<bool(const std::wstring&)> exists = {});

}  // namespace mixbar
