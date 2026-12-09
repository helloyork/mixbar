// The playback devices as Mixbar switches between them, for the `output` sector and the panel alike.
//
// The sector: releasing on it makes the next playback device the default one; the mouse wheel goes through
// the devices first. The panel (panels/output_panel.h) lists them all, and a click takes one.
//
// settings.json: output.skip is a list of device ids (OutputDevice::id) that the sector leaves out of both.
#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "audio/devices.h"
#include "features/feature.h"

namespace mixbar {

// What a device is called, in two parts. Where Windows writes 「扬声器 (Realtek(R) Audio)」, what people know it by is in
// the brackets.
struct OutputLabel {
    std::wstring name;  // what it is plugged into; for a display, the display's own name
    std::wstring kind;  // what Windows calls the connection, or 「显示器」; empty when there is nothing more to say
    bool operator==(const OutputLabel&) const = default;
};
// Without the number Windows puts before a device it has met at another socket (「3- Gaming Headset」) and whatever else can be
// done without; but no two devices in `all` get the same label. `device` need not be in it.
OutputLabel LabelOutput(const audio::OutputDevice& device, const audio::OutputList& all);
// The same in one line: the name, or whatever tells it from the others when another one has that name too.
std::wstring OutputName(const audio::OutputDevice& device, const audio::OutputList& all);

// Which device is about to be switched to. It decides and words everything and does nothing, so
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

    // Takes this one, skipped or not: it was pointed at in a list.
    void Pick(audio::OutputDevice device);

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

// The card that says what came of a decision among these devices. `result` is for Kind::Switch.
ui::Notice OutputNotice(const OutputChoice::Decision& decision, const audio::SwitchResult& result,
                        const audio::OutputList& all);

// Where the devices are, and where a switch happens. An interface, so that what is shown and decided can be
// tested on devices made up for the purpose.
class OutputSystem {
public:
    virtual ~OutputSystem() = default;
    // See audio::OutputWatch; the watch lasts as long as what is returned. UI thread.
    virtual std::shared_ptr<void> Watch(std::function<void(const audio::OutputList&)> changed) = 0;
    // See audio::ListOutputs and audio::SetDefaultOutput. Both block, and are called from Run's work only.
    virtual audio::OutputList List() = 0;
    virtual audio::SwitchResult MakeDefault(const std::wstring& id) = 0;
    // Runs the work where it may block.
    virtual void Run(std::function<void()> work) = 0;
};
std::shared_ptr<OutputSystem> WindowsOutputs();

// The one way Mixbar switches the output device, with what it says about it, and the devices it skips.
// Shared by the sector and the panel. UI thread only.
class Outputs {
public:
    explicit Outputs(Services& services, std::shared_ptr<OutputSystem> system = WindowsOutputs())
        : services_(services), system_(std::move(system)) {}

    // The list, now and whenever it changes, for as long as the result is kept.
    [[nodiscard]] std::shared_ptr<void> Watch(std::function<void(const audio::OutputList&)> changed) {
        return system_->Watch(std::move(changed));
    }

    // Does what `choice` comes to with the devices there are at that moment, and shows a card about it on the
    // monitor of `window`. Returns at once. `done` is called on the UI thread when it is over, with the roles the device
    // is the default for then: none if nothing came of it.
    void Switch(OutputChoice choice, HWND window, std::function<void(unsigned roles)> done = {});

    // output.skip. Whoever goes through the devices next goes by what it is then.
    std::vector<std::wstring> Skipped() const;
    bool IsSkipped(const std::wstring& id) const;
    void SetSkipped(const std::wstring& id, bool skipped);

private:
    Services& services_;
    const std::shared_ptr<OutputSystem> system_;
    // Switches take turns: the second has to find the device that the first one switched to.
    const std::shared_ptr<std::mutex> turn_ = std::make_shared<std::mutex>();
};

void RegisterOutput(Services& services, Actions& actions, std::shared_ptr<Outputs> outputs);

}  // namespace mixbar
