// The default playback device's master volume, as the system volume flyout shows it.
//
// Bound only while something is looking at it (the wheel's centre while the wheel is open, the volume panel
// while it can be seen) and released afterwards, so nothing is held between uses.
#pragma once

#include <endpointvolume.h>
#include <wrl/client.h>

#include <functional>
#include <memory>
#include <string>

#include "audio/devices.h"

namespace mixbar::audio {

// A playback device as its volume is concerned. No volume: there is no device.
struct VolumeEndpoint {
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> volume;
    std::wstring name;
    DeviceForm form = DeviceForm::Other;
    std::wstring shortName;  // see OutputName in devices.h; empty: the same
};

// The default one. Takes milliseconds; COM must be initialised.
VolumeEndpoint DefaultVolumeEndpoint();

// UI thread only. A Mixbar that runs for a check cannot change it (core/reach.h).
class MasterVolume {
public:
    // `find` is where the endpoint comes from; tests give their own.
    explicit MasterVolume(std::function<VolumeEndpoint()> find = DefaultVolumeEndpoint) : find_(std::move(find)) {}
    ~MasterVolume() { Release(); }
    MasterVolume(const MasterVolume&) = delete;
    MasterVolume& operator=(const MasterVolume&) = delete;

    // Starts following the default device and returns at once. `changed` is called on the UI thread when
    // the device has been found (or found missing), and from then on whenever its volume or mute is
    // changed by anyone else, another MasterVolume included, or another device becomes the default; until
    // Release.
    void Watch(std::function<void()> changed);
    // Binds to the default device here and now and does not follow it. False if there is none.
    bool Acquire();
    void Release();

    bool Known() const { return known_; }  // whether the answers below mean anything yet
    bool Ok() const { return endpoint_.volume != nullptr; }

    const std::wstring& DeviceName() const { return endpoint_.name; }
    const std::wstring& ShortDeviceName() const { return endpoint_.shortName.empty() ? endpoint_.name : endpoint_.shortName; }
    DeviceForm Form() const { return endpoint_.form; }
    int Percent() const;  // 0-100, or -1 when unbound
    bool Muted() const;

    // Moves the volume by whole percents (the scale the system flyout shows), clamped to 0-100.
    // Turning it up from mute unmutes, as the flyout does.
    bool Step(int percents);
    // The same, to a percentage.
    bool Set(int percent);
    bool SetMuted(bool muted);

private:
    struct Follower;
    static GUID NewContext();
    void Bind(VolumeEndpoint endpoint);

    std::function<VolumeEndpoint()> find_;
    const GUID context_ = NewContext();  // marks our own changes in the notifications that every change causes
    std::shared_ptr<Follower> follower_;
    VolumeEndpoint endpoint_;
    bool known_ = false;
};

}  // namespace mixbar::audio
