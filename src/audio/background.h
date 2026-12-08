// Audio work that takes too long for the UI thread: asking the audio service for devices takes
// milliseconds, and making another one the default takes as long as its driver likes.
#pragma once

#include <functional>

namespace mixbar::audio {

// Runs `work` on a thread of the system's pool, with COM ready for use, and returns at once. Pieces
// of work may overlap and finish in any order. What they find goes back through ui_thread::Post.
void RunInBackground(std::function<void()> work);

}  // namespace mixbar::audio
