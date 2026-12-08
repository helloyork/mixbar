// Recording what the computer plays: all of an output device, or one program.
//
// A Capture is somebody's wish to have the last seconds of a source at hand, for as long as it exists. The
// sound is in its Ring, to be read at any time from any thread. Captures of the same source share one
// thread, which waits for Windows to deliver and is gone, with everything it held, after the last of them.
//
// Whether a recording is as loud as what was heard depends on the source (measured; the numbers are in
// docs/architecture.md):
//   - The volume and the mute a program has in the volume mixer are always in it.
//   - The volume of the device is not in the recording of a program. It is in the recording of a device that
//     leaves its volume to Windows, and not in that of one that has a volume control in its hardware.
//
// Recording goes on by itself through everything that happens to devices: another default, unplugging,
// another format, a program that takes the device for itself, sleep. What could not be recorded is silence
// of the right length.
#pragma once

#include <windows.h>

#include <functional>
#include <memory>
#include <string>

#include "audio/ring.h"

namespace mixbar::audio {

struct CaptureSource {
    enum class Kind {
        DefaultOutput,  // whichever device is the default at the time
        Output,         // the one with this id; silence while it is not there
        Program,        // a process and those it started. Windows 10 2004 and later
    } kind = Kind::DefaultOutput;
    std::wstring device;  // for Output: OutputDevice::id
    DWORD pid = 0;        // for Program: the process that answers for its sound (Session::owner)

    bool operator==(const CaptureSource&) const = default;
};

struct CaptureState {
    enum class Kind {
        Starting,
        Recording,    // also while nothing plays
        NoDevice,     // there is none, or not the one asked for
        InUse,        // another program has the device for itself (exclusive mode), and nobody can record it
        Unsupported,  // a program, on a Windows that cannot do that
        Failed,       // for the reason in `error`; tried again, as with NoDevice and InUse
    } kind = Kind::Starting;
    HRESULT error = S_OK;
    std::wstring device;    // the id of the device being recorded; empty for a program
    bool silenced = false;  // somebody keeps turning Mixbar's recording down in the volume mixer (see capture.cpp)
    bool ended = false;     // the program's process has exited. What it started may go on playing, and is recorded

    bool operator==(const CaptureState&) const = default;
};

// The time now, as the sound is stamped with it.
Ticks Now();

// Make it, and destroy it, on the UI thread. Neither waits for anything.
class Capture {
public:
    // Keeps the last `seconds`. `changed` is called on the UI thread when State has changed; it may destroy
    // the Capture. With `before`, it begins with what that one holds (see Ring), and if that one records the same
    // source and goes only after this one has been made, the sound goes on without a break. Should a piece
    // arrive in the instant between copying and taking over, 10 ms are missing there.
    Capture(const CaptureSource& source, double seconds, std::function<void()> changed = {}, const Capture* before = nullptr);
    ~Capture();
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;

    const CaptureState& State() const;
    // Stays valid after the Capture has gone, with what was in it then.
    const std::shared_ptr<const Ring>& Sound() const { return ring_; }

    struct Engine;

private:
    friend struct Engine;
    std::shared_ptr<Engine> engine_;
    std::shared_ptr<const Ring> ring_;
    std::function<void()> changed_;
};

// For the way out of the program: waits until the threads of captures that have been destroyed have let go
// of the audio service. False if that took longer than `ms`.
bool WaitForCapturesToEnd(DWORD ms);

// How many times something may be put right that somebody else may keep changing: a few times at once, and
// again after a while. Without a limit, two programs that each insist would go on forever.
class Patience {
public:
    bool Take(Ticks now);

private:
    static constexpr int kTimes = 5;
    static constexpr Ticks kRegain = 10 * kSecond;  // one more after this long
    int left_ = kTimes;
    Ticks since_ = 0;  // when the first of those used up began to come back
};

// How long to wait before opening a source again that could not be opened, or broke, this many times running.
DWORD RetryDelay(int failures);

}  // namespace mixbar::audio
