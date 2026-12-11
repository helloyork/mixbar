// Waveform: what the computer plays, or one program, as a strip of sound that moves past.
//
// While it runs it listens, and keeps nothing but the last moment; its settings card says to whom. A program is
// listened to by its process, so this looks after what happens when that exits: it waits for the program to play
// again. The sessions are only followed while there is a process to be found.
#pragma once

#include <functional>
#include <memory>

#include "audio/capture.h"
#include "audio/sessions.h"
#include "widgets/widget.h"

namespace mixbar::widgets {

// Somebody who listens to a source: audio::Capture, except in tests.
class Ear {
public:
    virtual ~Ear() = default;
    virtual const audio::CaptureState& State() const = 0;
    virtual std::shared_ptr<const audio::Ring> Sound() const = 0;
};

struct Hearing {
    // `changed` is called on the UI thread when the State is another one, and may destroy the Ear.
    std::function<std::unique_ptr<Ear>(const audio::CaptureSource& source, std::function<void()> changed)> listen;
    std::function<audio::Ticks()> now;

    static Hearing Real();
};

std::unique_ptr<WidgetType> MakeWaveform(std::shared_ptr<audio::Sessions> sessions, Hearing hearing = Hearing::Real());

}  // namespace mixbar::widgets
