// Whole screens with widgets on them, painted by the code that paints the windows, without any.
#pragma once

#include <memory>
#include <string>

#include "audio/ring.h"

// Two waveforms that hear this sound at this moment: on the overlay with the settings of one beside it (card-<dpi>.png),
// one of them in the hand, held by guides (drag-), and after the overlay has gone (alone-). At 100, 150 and 200 %.
bool DrawScreens(const std::wstring& folder, const std::shared_ptr<const mixbar::audio::Ring>& sound, mixbar::audio::Ticks now);
