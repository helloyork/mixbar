// 「持续噪音源」: who can be heard now, the loudest first, and which of them have been sounding without a break and
// since when. For finding what hums.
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

// ---- What it says. Pure.

// About one that is sounding: 「响了 4 秒」, and once it is steady 「14:03 起一直在响，已 12 分钟」, or 「至少从
// 14:03 起…」 if it was when recording began. `clock` says what time on the clock a moment was.
std::wstring HowLongItSounds(const audio::ProgramActivity& p, double now, double recordingSince,
                             const std::function<std::wstring(double at)>& clock);

// 「-32 dB」, of full scale.
std::wstring Decibels(float heard);

// In place of the rows when there are none, and at the foot.
NoteWords NothingSounds(bool anyOutput);
NoteWords NoiseRecords(const std::wstring& began, bool shared, bool anyOutput);

}  // namespace mixbar
