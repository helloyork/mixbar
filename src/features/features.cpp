#include "features/features.h"

#include "audio/sessions.h"
#include "core/tr.h"
#include "features/media.h"
#include "features/mute.h"
#include "features/output.h"
#include "features/panels/media_panel.h"
#include "features/panels/noise_panel.h"
#include "features/panels/output_panel.h"
#include "features/panels/replay_panel.h"
#include "features/panels/settings_panel.h"
#include "features/panels/volume_panel.h"
#include "features/panels/who_panel.h"
#include "features/replay.h"
#include "features/solo.h"

namespace mixbar {

namespace {

class OpenOverlay : public SectorAction {
public:
    explicit OpenOverlay(Shell& shell) : shell_(shell) {}
    wheel::Item Describe(HWND) override { return {Tr(Str::Overlay), 0xE8A9}; }  // ViewAll
    void Run(HWND) override { shell_.ToggleOverlay(); }

private:
    Shell& shell_;
};

class ToggleWidgets : public SectorAction {
public:
    explicit ToggleWidgets(Shell& shell) : shell_(shell) {}
    wheel::Item Describe(HWND) override {
        if (!shell_.HasWidgets()) return {Tr(Str::AddWidget), 0xE710};  // Add
        return shell_.WidgetsShown() ? wheel::Item{Tr(Str::HideWidgets), 0xE77A} : wheel::Item{Tr(Str::ShowWidgets), 0xE718, true};  // Unpin, Pin
    }
    void Run(HWND) override { shell_.ToggleWidgets(); }

private:
    Shell& shell_;
};

}  // namespace

void RegisterFeatures(Services& services, Actions& actions, Panels& panels, const std::shared_ptr<audio::Sessions>& sessions) {
    actions.Add(L"overlay", std::make_unique<OpenOverlay>(services.shell));
    actions.Add(L"widgets", std::make_unique<ToggleWidgets>(services.shell));
    const auto outputs = std::make_shared<Outputs>(services);
    RegisterOutput(services, actions, outputs);
    const auto players = std::make_shared<PlayerControl>(services);
    RegisterMedia(services, actions, players);
    RegisterMute(services, actions, sessions);
    const std::shared_ptr<SoloStatus> solo = RegisterSolo(services, actions, sessions);
    panels.Add(MakeVolumePanel(services, sessions, solo));
    panels.Add(MakeOutputPanel(services, outputs));
    panels.Add(MakeMediaPanel(services, players));
    const auto replay = std::make_shared<Replay>(services.settings);
    RegisterReplay(services, actions, replay);
    const auto listening = std::make_shared<Listening>(sessions);
    RegisterWho(services, actions, panels, listening);
    RegisterNoise(services, panels, listening);
    RegisterReplayPanel(services, panels, replay, sessions);
    panels.Add(MakeSettingsPanel(services, panels.ChosenBackground(), replay));
}

}  // namespace mixbar
