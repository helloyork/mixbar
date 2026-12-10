// The panel 「设置」 (`settings`): how Mixbar itself is set up, one line for each thing. The gear at the bottom of the rail
// opens it. Its lines are kept in settings.json:
//   「叠层背景」      变暗 or 模糊 (overlay/background.h)
//   「回放缓冲时长」  how many seconds the replay buffer keeps (replay.seconds)
//
// On a computer without a discrete GPU (core/gpu.h), 模糊 is not taken at once: the line asks first, because the blur
// keeps the GPU busy for as long as the overlay is shown. With one, it is taken at once, like everything else here. The
// overlay follows each choice at once, also while it is shown, and so does a replay buffer that is recording.
//
// It is a panel like the others, and nothing in it runs: there is no Start and nothing is held without a view.
#pragma once

#include <functional>
#include <memory>

#include "features/replay.h"
#include "overlay/background.h"
#include "overlay/panel.h"

namespace mixbar {

// `background` is Panels::ChosenBackground(); the panel sets it from settings.json right away. `replay` is the buffer
// that 「回放缓冲」 runs. `hasDiscreteGpu` asks the question the warning depends on, when 模糊 is chosen; by default DXGI
// is asked.
std::unique_ptr<Panel> MakeSettingsPanel(Services& services, overlay::BackgroundChoice& background, std::shared_ptr<Replay> replay,
                                         std::function<bool()> hasDiscreteGpu = {});

}  // namespace mixbar
