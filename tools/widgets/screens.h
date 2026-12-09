// The widgets on the overlay and off it, as pictures: the real overlay and the real widgets, without a window. Each of
// these returns false when a picture could not be made.
#pragma once

#include <memory>
#include <string>

#include "audio/ring.h"

// Whole screens: the panel, two waveforms that show this sound, which is complete, as it is `now`, and the settings of one.
bool DrawScreens(const std::wstring& folder, const std::shared_ptr<const mixbar::audio::Ring>& sound, mixbar::audio::Ticks now);
// The panel in all its states on one sheet, and the settings card on another.
bool DrawPanels(const std::wstring& folder, const std::shared_ptr<const mixbar::audio::Ring>& sound, mixbar::audio::Ticks now);
bool DrawCards(const std::wstring& folder);
