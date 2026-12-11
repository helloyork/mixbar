// The panel Output devices (`output`): a tile for each playback device, the default one filled. A click makes another one the
// default; a button in the tile's corner says whether the sector goes through it (output.skip, see features/output.h).
//
// Nothing is held while the panel cannot be seen. With a view, it watches the devices; nothing in it polls.
#pragma once

#include <memory>

#include "features/output.h"
#include "overlay/panel.h"

namespace mixbar {

std::unique_ptr<Panel> MakeOutputPanel(Services& services, std::shared_ptr<Outputs> outputs);

}  // namespace mixbar
