// The panel 「应用音量」 (`volume`): the device's volume, and a row for each program that has sound, with its
// volume, what is heard of it, and mute. While Solo is on, it says for which program, and can end it.
//
// Nothing is held while the panel cannot be seen. With a view, it is subscribed to the sessions and follows the
// device's volume, and reads the meters some 30 times a second while a stream is running.
#pragma once

#include <functional>
#include <memory>

#include "audio/master_volume.h"
#include "audio/sessions.h"
#include "features/solo.h"
#include "overlay/panel.h"

namespace mixbar {

// `find` is where the device comes from; tests give their own.
std::unique_ptr<Panel> MakeVolumePanel(Services& services, std::shared_ptr<audio::Sessions> sessions,
                                       std::shared_ptr<SoloStatus> solo,
                                       std::function<audio::VolumeEndpoint()> find = audio::DefaultVolumeEndpoint);

}  // namespace mixbar
