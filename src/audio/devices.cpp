#include "audio/devices.h"

#include <propidl.h>
#include <wrl/implements.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <tuple>

#include "audio/background.h"
#include "audio/policy_config.h"
#include "core/log.h"
#include "core/tr.h"
#include "core/ui_thread.h"

namespace mixbar::audio {

using Microsoft::WRL::ComPtr;

namespace {

// Spelled out so that no GUID library or INITGUID dance is needed.
constexpr GUID kDeviceProps = {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}};
constexpr PROPERTYKEY kDescription = {kDeviceProps, 2};    // PKEY_Device_DeviceDesc: Speakers
constexpr PROPERTYKEY kFriendlyName = {kDeviceProps, 14};  // PKEY_Device_FriendlyName: Speakers (Realtek(R) Audio)
constexpr PROPERTYKEY kAdapterName = {  // PKEY_DeviceInterface_FriendlyName: Realtek(R) Audio
    {0x026e516e, 0xb814, 0x414b, {0x83, 0xcd, 0x85, 0x6d, 0x6f, 0xef, 0x48, 0x22}}, 2};
constexpr PROPERTYKEY kFormFactor = {  // PKEY_AudioEndpoint_FormFactor
    {0x1da5d803, 0xd492, 0x4edd, {0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e}}, 0};

constexpr std::pair<ERole, Role> kRoles[] = {
    {eConsole, kConsole}, {eMultimedia, kMultimedia}, {eCommunications, kCommunications}};

ComPtr<IMMDeviceEnumerator> Enumerator() {
    ComPtr<IMMDeviceEnumerator> devices;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&devices));
    return devices;
}

std::wstring IdOf(IMMDevice* device) {
    PWSTR id = nullptr;
    std::wstring s;
    if (SUCCEEDED(device->GetId(&id)) && id) s = id;
    CoTaskMemFree(id);
    return s;
}

std::wstring DefaultId(IMMDeviceEnumerator* devices, ERole role) {
    ComPtr<IMMDevice> device;
    return SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, role, &device)) ? IdOf(device.Get()) : std::wstring();
}

std::wstring Text(IPropertyStore* props, const PROPERTYKEY& key) {
    PROPVARIANT v;
    PropVariantInit(&v);
    std::wstring s;
    if (SUCCEEDED(props->GetValue(key, &v)) && v.vt == VT_LPWSTR && v.pwszVal) s = v.pwszVal;
    PropVariantClear(&v);
    return s;
}

}  // namespace

DeviceForm ReadForm(IPropertyStore* props) {
    PROPVARIANT v;
    PropVariantInit(&v);
    const UINT form = SUCCEEDED(props->GetValue(kFormFactor, &v)) && v.vt == VT_UI4 ? v.ulVal : UnknownFormFactor;
    PropVariantClear(&v);
    switch (form) {
    case Speakers: return DeviceForm::Speakers;
    case Headphones: return DeviceForm::Headphones;
    case Headset:
    case Handset: return DeviceForm::Headset;
    case DigitalAudioDisplayDevice: return DeviceForm::Display;
    case SPDIF:
    case UnknownDigitalPassthrough: return DeviceForm::Digital;
    default: return DeviceForm::Other;
    }
}

std::wstring FullName(const OutputDevice& d) {
    if (d.adapter.empty() || d.adapter == d.name) return d.name;
    return d.name.empty() ? d.adapter : d.name + L" (" + d.adapter + L")";
}

namespace {

// 「3- Gaming Headset」 and 「2 - UHD Monitor」 without the number.
std::wstring WithoutNumber(const std::wstring& s) {
    size_t i = 0;
    while (i < s.size() && s[i] >= L'0' && s[i] <= L'9') ++i;
    if (i == 0) return s;
    if (i < s.size() && s[i] == L' ') ++i;
    return i + 2 < s.size() && s[i] == L'-' && s[i + 1] == L' ' ? s.substr(i + 2) : s;
}

// The label with more and more in it: 0 is the shortest, kFullest has all there is.
constexpr int kFullest = 2;
OutputLabel Label(const OutputDevice& d, int detail) {
    const bool numbers = detail == kFullest;
    const std::wstring name = numbers ? d.name : WithoutNumber(d.name);
    const std::wstring adapter = numbers ? d.adapter : WithoutNumber(d.adapter);
    if (d.form == DeviceForm::Display && !name.empty())
        return {name, detail == 0 || adapter.empty() || adapter == name ? Tr(Str::Display) : adapter};
    if (name.empty() || adapter.empty() || name == adapter) return {adapter.empty() ? name : adapter, L""};
    return {adapter, name};
}

}  // namespace

OutputLabel LabelOutput(const OutputDevice& device, const OutputList& all) {
    for (int detail = 0; detail <= kFullest; ++detail) {
        const OutputLabel label = Label(device, detail);
        if (std::none_of(all.begin(), all.end(), [&](const OutputDevice& o) {
                return o.id != device.id && Label(o, detail) == label;
            }))
            return label;
    }
    // Windows itself calls them the same. What has not helped to tell them apart is left out again.
    OutputLabel label = Label(device, kFullest);
    const auto before = std::count_if(all.begin(), all.end(), [&](const OutputDevice& o) {
        return o.id < device.id && Label(o, kFullest) == label;
    });
    if (device.form == DeviceForm::Display) label.kind = Tr(Str::Display);
    if (before) label.name += Fmt(L" (%d)", static_cast<int>(before) + 1);
    return label;
}

std::wstring OutputName(const OutputDevice& device, const OutputList& all) {
    const OutputLabel label = LabelOutput(device, all);
    bool name = true, kind = !label.kind.empty();
    for (const OutputDevice& o : all) {
        if (o.id == device.id) continue;
        const OutputLabel other = LabelOutput(o, all);
        name &= other.name != label.name;
        kind &= other.kind != label.kind && other.name != label.kind;
    }
    return name ? label.name : kind ? label.kind : label.kind + L" (" + label.name + L")";
}

wchar_t Glyph(DeviceForm form) {
    switch (form) {
    case DeviceForm::Headphones: return 0xE7F6;  // Headphone
    case DeviceForm::Headset: return 0xE95B;     // Headset
    case DeviceForm::Display: return 0xE7F4;     // TVMonitor
    default: return 0xE7F5;                      // Speakers
    }
}

bool ComesBefore(const OutputDevice& a, const OutputDevice& b) {
    return std::tie(a.name, a.adapter, a.id) < std::tie(b.name, b.adapter, b.id);
}

OutputList ListOutputs() {
    OutputList list;
    const ComPtr<IMMDeviceEnumerator> devices = Enumerator();
    ComPtr<IMMDeviceCollection> active;
    UINT count = 0;
    if (!devices || FAILED(devices->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &active)) ||
        FAILED(active->GetCount(&count)))
        return list;

    std::wstring defaults[std::size(kRoles)];
    for (size_t i = 0; i < std::size(kRoles); ++i) defaults[i] = DefaultId(devices.Get(), kRoles[i].first);

    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        ComPtr<IPropertyStore> props;
        if (FAILED(active->Item(i, &device))) continue;
        OutputDevice d;
        d.id = IdOf(device.Get());
        if (d.id.empty() || FAILED(device->OpenPropertyStore(STGM_READ, &props))) continue;  // it has just gone
        d.name = Text(props.Get(), kDescription);
        d.adapter = Text(props.Get(), kAdapterName);
        if (d.name.empty() && d.adapter.empty()) d.name = Text(props.Get(), kFriendlyName);
        d.form = ReadForm(props.Get());
        for (size_t r = 0; r < std::size(kRoles); ++r)
            if (defaults[r] == d.id) d.roles |= kRoles[r].second;
        list.push_back(std::move(d));
    }
    std::sort(list.begin(), list.end(), ComesBefore);
    return list;
}

SwitchResult SetDefaultOutput(const std::wstring& id, unsigned roles) {
    SwitchResult result;
    for (const auto& [role, bit] : kRoles) {
        if (!(roles & bit)) continue;
        const HRESULT hr = SetDefaultEndpoint(id, role);
        if (FAILED(hr) && SUCCEEDED(result.error)) result.error = hr;
    }
    const ComPtr<IMMDeviceEnumerator> devices = Enumerator();
    if (!devices) return result;
    // The default has usually changed by the time the call returns. A device that has to wake up first
    // may take a little longer, and is asked after for a second before it counts as a failure.
    for (int waited = 0;; waited += 25) {
        result.roles = 0;
        for (const auto& [role, bit] : kRoles)
            if (DefaultId(devices.Get(), role) == id) result.roles |= bit;
        if ((result.roles & roles) == roles || FAILED(result.error) || waited >= 1000) return result;
        Sleep(25);
    }
}

namespace {

class EventClient : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                        IMMNotificationClient> {
public:
    explicit EventClient(std::function<void(DeviceEvents::What)> changed) : changed_(std::move(changed)) {}

    STDMETHODIMP OnDeviceStateChanged(PCWSTR, DWORD) override { return Tell(DeviceEvents::What::List); }
    STDMETHODIMP OnDeviceAdded(PCWSTR) override { return Tell(DeviceEvents::What::List); }
    STDMETHODIMP OnDeviceRemoved(PCWSTR) override { return Tell(DeviceEvents::What::List); }
    STDMETHODIMP OnDefaultDeviceChanged(EDataFlow flow, ERole role, PCWSTR) override {
        if (flow != eRender) return S_OK;
        return Tell(role == eConsole ? DeviceEvents::What::Default : DeviceEvents::What::List);
    }
    STDMETHODIMP OnPropertyValueChanged(PCWSTR, const PROPERTYKEY key) override {
        // Drivers and effects keep all sorts of things in a device's properties, and some write them
        // constantly. Only a change of name concerns anyone here.
        const bool name = (key.fmtid == kDescription.fmtid && (key.pid == kDescription.pid || key.pid == kFriendlyName.pid)) ||
                          (key.fmtid == kAdapterName.fmtid && key.pid == kAdapterName.pid);
        return name ? Tell(DeviceEvents::What::List) : S_OK;
    }

private:
    HRESULT Tell(DeviceEvents::What what) {
        changed_(what);
        return S_OK;
    }
    const std::function<void(DeviceEvents::What)> changed_;
};

}  // namespace

std::unique_ptr<DeviceEvents> DeviceEvents::Register(std::function<void(What)> changed) {
    std::unique_ptr<DeviceEvents> events(new DeviceEvents);
    events->devices_ = Enumerator();
    ComPtr<IMMNotificationClient> client = Microsoft::WRL::Make<EventClient>(std::move(changed));
    if (!events->devices_ || !client) return nullptr;
    if (const HRESULT hr = events->devices_->RegisterEndpointNotificationCallback(client.Get()); FAILED(hr)) {
        Log(L"devices: cannot listen for changes (0x%08X)", static_cast<unsigned>(hr));
        return nullptr;
    }
    events->client_ = std::move(client);
    return events;
}

DeviceEvents::~DeviceEvents() {
    if (client_) devices_->UnregisterEndpointNotificationCallback(client_.Get());
}

// Shared by the watch, the work it has running in the background and what that work has posted, so
// that each of them can end after the others.
struct OutputWatch::State : std::enable_shared_from_this<State> {
    // UI thread only.
    std::function<void(const OutputList&)> changed;  // empty once the watch has gone
    OutputList last;
    bool delivered = false;

    // Background. The lock keeps one reading of the list after the other, so that what is posted last
    // is also what was read last. The UI thread never takes it.
    std::mutex reading;
    std::unique_ptr<DeviceEvents> events;
    std::atomic<bool> ended = false;
    std::atomic<bool> queued = false;  // a reading is on its way that has not begun to look yet

    // From any thread. One change makes the system call several times: one reading answers them all.
    void Read() {
        if (queued.exchange(true)) return;
        RunInBackground([self = shared_from_this()] {
            std::lock_guard<std::mutex> hold(self->reading);
            self->queued = false;
            if (self->ended) return;
            // Listen first and read afterwards, so that no change falls between the two.
            if (!self->events)
                self->events = DeviceEvents::Register([weak = self->weak_from_this()](DeviceEvents::What) {
                    if (const auto state = weak.lock()) state->Read();
                });
            ui_thread::Post([self, list = ListOutputs()]() mutable { self->Deliver(std::move(list)); });
        });
    }

    void Deliver(OutputList list) {
        if (!changed || (delivered && list == last)) return;
        delivered = true;
        last = list;
        const auto call = changed;  // the watch may be destroyed from inside the call
        call(list);
    }

    void End() {
        changed = nullptr;
        ended = true;
        RunInBackground([self = shared_from_this()] {
            std::lock_guard<std::mutex> hold(self->reading);
            self->events.reset();
        });
    }
};

OutputWatch::OutputWatch(std::function<void(const OutputList&)> changed) : state_(std::make_shared<State>()) {
    state_->changed = std::move(changed);
    state_->Read();
}

OutputWatch::~OutputWatch() {
    state_->End();
}

}  // namespace mixbar::audio
