// The panel 「设置」 (`settings`): how Mixbar itself is set up, one line for each thing. The gear at the bottom of the rail
// opens it. Its one line now is 「叠层背景」: 变暗 or 模糊 (overlay/background.h), kept in settings.json.
//
// On a computer without a discrete GPU (core/gpu.h), 模糊 is not taken at once: the line asks first, because the blur
// keeps the GPU busy for as long as the overlay is shown. With one, it is taken at once, like everything else here. The
// overlay follows each choice at once, also while it is shown.
//
// It is a panel like the others, and nothing in it runs: there is no Start and nothing is held without a view.
#pragma once

#include <functional>
#include <memory>

#include "overlay/background.h"
#include "overlay/panel.h"

namespace mixbar {

// `background` is Panels::ChosenBackground(); the panel sets it from settings.json right away. `hasDiscreteGpu` asks the
// question the warning depends on, when 模糊 is chosen; by default DXGI is asked.
std::unique_ptr<Panel> MakeSettingsPanel(Services& services, overlay::BackgroundChoice& background,
                                         std::function<bool()> hasDiscreteGpu = {});

}  // namespace mixbar
