// The playback devices Windows offers: which there are, which one is the default, when that changes,
// and making another one the default.
//
// The calls that ask the audio service take milliseconds and belong in RunInBackground. For a list
// that stays right by itself, keep an OutputWatch for as long as something shows it.
#pragma once

#include <windows.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <wrl/client.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace mixbar::audio {

// What a device is, as far as its driver says: enough for a picture of it.
enum class DeviceForm { Speakers, Headphones, Headset, Display, Digital, Other };

// Windows keeps a default device for each of three roles. Its settings set the first two together
// ("default device") and the third apart ("default communication device").
enum Role : unsigned {
    kConsole = 1,
    kMultimedia = 2,
    kCommunications = 4,
    kAllRoles = kConsole | kMultimedia | kCommunications,
};

struct OutputDevice {
    std::wstring id;       // the same across restarts and replugging; what settings.json holds
    std::wstring name;     // "Speakers": the part that people can change in Windows' settings
    std::wstring adapter;  // 「Realtek(R) Audio」: what it is plugged into
    DeviceForm form = DeviceForm::Other;
    unsigned roles = 0;    // Role bits it is the default for

    // Where sound goes that no program has sent anywhere else.
    bool IsDefault() const { return (roles & kConsole) != 0; }
    bool operator==(const OutputDevice&) const = default;
};

using OutputList = std::vector<OutputDevice>;

// "Speakers (Realtek(R) Audio)", as Windows writes it.
std::wstring FullName(const OutputDevice& device);

// What a device is called, in two parts. Where Windows writes "Speakers (Realtek(R) Audio)", what people know it by is in
// the brackets.
struct OutputLabel {
    std::wstring name;  // what it is plugged into; for a display, the display's own name
    std::wstring kind;  // what Windows calls the connection, or "Display"; empty when there is nothing more to say
    bool operator==(const OutputLabel&) const = default;
};
// Without the number Windows puts before a device it has met at another socket (「3- Gaming Headset」) and whatever else can be
// done without; but no two devices in `all` get the same label. `device` need not be in it.
OutputLabel LabelOutput(const OutputDevice& device, const OutputList& all);
// The same in one line: the name, or whatever tells it from the others when another one has that name too.
std::wstring OutputName(const OutputDevice& device, const OutputList& all);

// The glyph for a device in Segoe Fluent Icons and Segoe MDL2 Assets alike.
wchar_t Glyph(DeviceForm form);
// What the properties of a playback device say it is.
DeviceForm ReadForm(IPropertyStore* props);

// The order devices are listed and gone through in: by name, then adapter, then id. It depends on
// nothing but the devices themselves, so it is the same each time, whichever is the default, and a
// device that comes or goes does not change the places of the others among themselves.
bool ComesBefore(const OutputDevice& a, const OutputDevice& b);

// The devices that are plugged in and enabled, in that order. Empty when there are none or the audio
// service does not answer. Blocks for a few milliseconds; COM must be initialised.
OutputList ListOutputs();

struct SwitchResult {
    unsigned roles = 0;  // the roles the device is the default for now, read back from the system
    HRESULT error = S_OK;  // the first failure met on the way, if any
    bool Ok() const { return roles == kAllRoles; }
};

// Makes the device the default for the roles given and reads back what came of it. Blocks: usually for
// some tens of milliseconds, for a second when the system accepts the call and then does nothing.
SwitchResult SetDefaultOutput(const std::wstring& id, unsigned roles = kAllRoles);

// The list of outputs, kept current. `changed` gets the whole list on the UI thread: first as soon as
// it has been read, then whenever a device comes or goes, is renamed, or becomes the default. Nothing
// waits for anything: making one and destroying one return at once, and nothing is called after that.
// Make it, and destroy it, on the UI thread; destroying it from inside `changed` is fine.
class OutputWatch {
public:
    explicit OutputWatch(std::function<void(const OutputList&)> changed);
    ~OutputWatch();
    OutputWatch(const OutputWatch&) = delete;
    OutputWatch& operator=(const OutputWatch&) = delete;

private:
    struct State;
    std::shared_ptr<State> state_;
};

// What the system tells about playback devices, raw, for the classes in this directory. `changed` is
// called on a thread of the system's, several times for one change, and may do nothing that waits.
// Register and destroy it in the background, and never from inside `changed`.
class DeviceEvents {
public:
    enum class What { List, Default };  // a device came, went or was renamed; the default for kConsole is another
    static std::unique_ptr<DeviceEvents> Register(std::function<void(What)> changed);
    ~DeviceEvents();

private:
    DeviceEvents() = default;
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> devices_;
    Microsoft::WRL::ComPtr<IMMNotificationClient> client_;
};

}  // namespace mixbar::audio
