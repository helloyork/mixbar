// The `output` sector: releasing on it makes the next playback device the default one; the mouse wheel
// goes through the devices first.
//
// settings.json: output.skip is a list of device ids (OutputDevice::id) that are left out of both.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "audio/devices.h"
#include "features/feature.h"

namespace mixbar {

void RegisterOutput(Services& services, Actions& actions);

// Which device the sector is about to switch to. It decides and words everything and does nothing, so
// that it can be tested without devices. Devices may come and go between any two calls.
class OutputChoice {
public:
    explicit OutputChoice(std::vector<std::wstring> skip = {}) : skip_(std::move(skip)) {}

    // The devices as they are now, in the order of audio::ComesBefore. Until this has been called once,
    // Scroll only counts; what it counted is applied then.
    void SetDevices(audio::OutputList devices);
    bool Known() const { return known_; }

    // Moves the pick, beginning at the current device and wrapping around at the ends. Positive steps (the
    // mouse wheel away from the user) go up the list, as in any list on screen.
    void Scroll(int steps);

    // What the wheel's centre shows instead of the volume; false while nothing has been scrolled. An empty
    // centre means that the devices are not known yet.
    bool Center(wheel::Center* center) const;

    struct Decision {
        enum class Kind {
            Switch,      // to `device`
            NoDevices,
            OnlyOne,     // `device` is the only one
            AllSkipped,  // the user has excluded every device but `device`
            Already,     // the pick, `device`, is the current one
            Gone,        // the pick, `device`, is not there any more
        } kind = Kind::NoDevices;
        audio::OutputDevice device;
    };
    // What releasing does: switch to the pick, or without one to the device after the current one. It never
    // switches to anything but the pick once there is one, even if the pick has gone.
    Decision Release() const;

private:
    // The devices to go through: those not skipped, and the current one in any case.
    audio::OutputList Rotation() const;
    bool Skipped(const std::wstring& id) const;

    std::vector<std::wstring> skip_;
    audio::OutputList devices_;
    bool known_ = false;
    bool scrolled_ = false;
    int waiting_ = 0;  // steps scrolled before the devices were known
    std::optional<audio::OutputDevice> pick_;
};

// The card that says what came of a decision. `result` is for Kind::Switch.
ui::Notice OutputNotice(const OutputChoice::Decision& decision, const audio::SwitchResult& result);

}  // namespace mixbar
