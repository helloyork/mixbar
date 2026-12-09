// 「实时声源」: who can be heard now, as bars, the loudest first, and which of them have been sounding without a
// break and for how long. For finding what hums.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "audio/activity.h"
#include "features/feature.h"
#include "features/panels/listening.h"
#include "overlay/panel.h"

namespace mixbar {

void RegisterNoise(Services& services, Panels& panels, std::shared_ptr<Listening> listening);

// The panel by itself, for pictures and tests.
std::unique_ptr<Panel> MakeNoisePanel(Services& services, std::shared_ptr<Listening> listening);

// The tip of one that has been sounding for long: 「自 14:15 起」, or 「至少自 14:15 起」 if it was already when
// recording began. `clock` says what time on the clock a moment was. Pure.
std::wstring SoundingSince(double since, double recordingSince, const std::function<std::wstring(double at)>& clock);

}  // namespace mixbar
