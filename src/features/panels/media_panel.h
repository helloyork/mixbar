// The panel Media (`media`): what is playing, where in it, and the buttons for it; and which player the panel and
// the sectors control (media.player, see features/media.h).
//
// Nothing is held while the panel cannot be seen. With a view, it is subscribed to the players, covers included.
// The position moves on by itself each time another second of the piece is reached, and only while it plays.
#pragma once

#include <functional>
#include <memory>

#include "features/media.h"
#include "overlay/panel.h"

namespace mixbar {

// `clock` is what positions are reckoned by; tests give their own.
std::unique_ptr<Panel> MakeMediaPanel(Services& services, std::shared_ptr<PlayerControl> players,
                                      std::function<media::Clock::time_point()> clock = media::Clock::now);

}  // namespace mixbar
