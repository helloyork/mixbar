// The panel 「输出设备」 (`output`): the playback devices, the default marked. A click makes another one the default;
// a switch on each says whether the sector goes through it (output.skip, see features/output.h).
//
// Nothing is held while the panel cannot be seen. With a view, it watches the devices; nothing in it polls.
#pragma once

#include <memory>

#include "features/output.h"
#include "overlay/panel.h"

namespace mixbar {

std::unique_ptr<Panel> MakeOutputPanel(Services& services, std::shared_ptr<Outputs> outputs);

// What a device's row says about its part in things: whether sound goes there, and whether calls do, which Windows
// can send to another device. Empty for a device that has none.
std::wstring OutputStatus(const audio::OutputDevice& device);

}  // namespace mixbar
