// The panel Settings (`settings`): how Mixbar itself is set up, one line for each thing. The gear at the bottom of the rail
// opens it. Its lines are kept in settings.json:
//   Overlay background      Dim or Blur (overlay/background.h)
//   Replay buffer length    how many seconds the replay buffer keeps (replay.seconds)
//   Language / 语言          Auto, English or 中文 (core/language.h; "language")
//
// On a computer without a discrete GPU (core/gpu.h), Blur is not taken at once: the line asks first, because the blur
// keeps the GPU busy for as long as the overlay is shown. With one, it is taken at once, like everything else here. The
// overlay follows each choice at once, also while it is shown, and so does a replay buffer that is recording. Another
// language is spoken at once too: Services::languageChanged has everything that can be seen made again.
//
// It is a panel like the others, and nothing in it runs: there is no Start and nothing is held without a view.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "features/replay.h"
#include "overlay/background.h"
#include "overlay/panel.h"

namespace mixbar {

// What the panel asks of Windows, for tests to answer instead. Empty ones ask Windows.
struct SettingsOutside {
    std::function<bool()> hasDiscreteGpu;            // when Blur is chosen; DXGI
    std::function<std::wstring()> displayLanguage;   // when Auto is chosen; core/language.h
};

// `background` is Panels::ChosenBackground(); the panel sets it from settings.json right away. `replay` is the buffer
// that the replay panel runs.
std::unique_ptr<Panel> MakeSettingsPanel(Services& services, overlay::BackgroundChoice& background, std::shared_ptr<Replay> replay,
                                         SettingsOutside outside = {});

}  // namespace mixbar
