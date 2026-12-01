// The default playback device's master volume, as the system volume flyout shows it.
//
// Bound only while something is looking at it (the wheel's centre while the wheel is open) and
// released afterwards, so nothing is held between uses and a change of default device is picked
// up on the next Acquire.
#pragma once

#include <endpointvolume.h>
#include <wrl/client.h>

#include <string>

namespace mixbar::audio {

class MasterVolume {
public:
    bool Acquire();  // binds to the current default output device; false if there is none
    void Release();
    bool Ok() const { return volume_ != nullptr; }

    const std::wstring& DeviceName() const { return name_; }
    int Percent() const;  // 0-100, or -1 when unbound
    bool Muted() const;

    // Moves the volume by whole percents (the scale the system flyout shows), clamped to 0-100.
    // Turning it up from mute unmutes, as the flyout does.
    bool Step(int percents);

private:
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> volume_;
    std::wstring name_;
};

}  // namespace mixbar::audio
