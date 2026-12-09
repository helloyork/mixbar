#include "audio/master_volume.h"

#include <mmdeviceapi.h>
#include <propidl.h>
#include <wrl/implements.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

#include "audio/background.h"
#include "core/reach.h"
#include "core/ui_thread.h"

namespace mixbar::audio {

using Microsoft::WRL::ComPtr;

namespace {

// PKEY_Device_FriendlyName, spelled out so no GUID library or INITGUID dance is needed.
const PROPERTYKEY kFriendlyName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

class VolumeCallback
    : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                          IAudioEndpointVolumeCallback> {
public:
    VolumeCallback(const GUID& own, std::function<void()> changed) : own_(own), changed_(std::move(changed)) {}
    STDMETHODIMP OnNotify(AUDIO_VOLUME_NOTIFICATION_DATA* data) override {
        if (data && data->guidEventContext != own_) changed_();
        return S_OK;
    }

private:
    const GUID own_;
    const std::function<void()> changed_;
};

}  // namespace

VolumeEndpoint DefaultVolumeEndpoint() {
    VolumeEndpoint found;
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&devices))) ||
        FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &device)) ||
        FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
                                reinterpret_cast<void**>(found.volume.ReleaseAndGetAddressOf()))))
        return {};

    ComPtr<IPropertyStore> props;
    if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props))) {
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(props->GetValue(kFriendlyName, &v)) && v.vt == VT_LPWSTR) found.name = v.pwszVal;
        PropVariantClear(&v);
        found.form = ReadForm(props.Get());
    }
    PWSTR id = nullptr;
    if (SUCCEEDED(device->GetId(&id)) && id) {
        const OutputList all = ListOutputs();
        for (const OutputDevice& d : all)
            if (d.id == id) found.shortName = OutputName(d, all);
    }
    CoTaskMemFree(id);
    return found;
}

// What goes on behind Watch. It is shared with the work it has in the background and with the system's
// callbacks, which may all still be running when the owner lets go of it.
struct MasterVolume::Follower : std::enable_shared_from_this<Follower> {
    // UI thread only; both are empty once the owner has let go.
    MasterVolume* owner = nullptr;
    std::function<void()> changed;

    // Background. One search for the default device at a time, so that the last one posted is also the
    // last one made. The UI thread never takes the lock.
    std::mutex binding;
    std::function<VolumeEndpoint()> find;
    GUID own{};
    std::unique_ptr<DeviceEvents> events;
    ComPtr<IAudioEndpointVolume> volume;
    ComPtr<IAudioEndpointVolumeCallback> callback;

    std::atomic<bool> ended = false;
    std::atomic<bool> searching = false;  // a search is queued that has not begun to look yet
    std::atomic<bool> telling = false;    // a change is on its way to the UI thread

    void Search() {
        if (searching.exchange(true)) return;
        RunInBackground([self = shared_from_this()] {
            std::lock_guard<std::mutex> hold(self->binding);
            self->searching = false;
            if (self->ended) return;
            // Listen first and look afterwards, for the default device and for its volume alike, so that
            // no change falls in between. The UI thread reads the volume itself when it gets there.
            if (!self->events)
                self->events = DeviceEvents::Register([weak = self->weak_from_this()](DeviceEvents::What what) {
                    if (what != DeviceEvents::What::Default) return;
                    if (const auto f = weak.lock()) f->Search();
                });
            self->LetGo();
            const VolumeEndpoint endpoint = self->find();
            if (endpoint.volume) {
                auto listener = Microsoft::WRL::Make<VolumeCallback>(self->own, [weak = self->weak_from_this()] {
                    if (const auto f = weak.lock()) f->Tell();
                });
                if (listener && SUCCEEDED(endpoint.volume->RegisterControlChangeNotify(listener.Get()))) {
                    self->volume = endpoint.volume;
                    self->callback = listener;
                }
            }
            ui_thread::Post([self, endpoint] {
                if (!self->owner) return;
                self->owner->Bind(endpoint);
                const auto call = self->changed;  // the call may release the owner
                call();
            });
        });
    }

    // Someone dragging the volume in another program causes a hundred of these a second. The UI thread
    // reads the volume when it gets there, so one message stands for all that arrived meanwhile.
    void Tell() {
        if (telling.exchange(true)) return;
        ui_thread::Post([self = shared_from_this()] {
            self->telling = false;
            if (!self->owner || !self->owner->Known()) return;
            const auto call = self->changed;
            call();
        });
    }

    void LetGo() {
        if (volume) volume->UnregisterControlChangeNotify(callback.Get());
        volume.Reset();
        callback.Reset();
    }

    void End() {
        owner = nullptr;
        changed = nullptr;
        ended = true;
        RunInBackground([self = shared_from_this()] {
            std::lock_guard<std::mutex> hold(self->binding);
            self->LetGo();
            self->events.reset();
        });
    }
};

GUID MasterVolume::NewContext() {
    static std::atomic<unsigned long> last = 0x6d1f0a8e;
    return {++last, 0x3b7c, 0x4c52, {0x9a, 0x61, 0x2e, 0x0d, 0x4b, 0x8f, 0x71, 0x15}};
}

void MasterVolume::Watch(std::function<void()> changed) {
    Release();
    follower_ = std::make_shared<Follower>();
    follower_->owner = this;
    follower_->changed = std::move(changed);
    follower_->find = find_;
    follower_->own = context_;
    follower_->Search();
}

bool MasterVolume::Acquire() {
    Release();
    Bind(find_());
    return Ok();
}

void MasterVolume::Bind(VolumeEndpoint endpoint) {
    endpoint_ = std::move(endpoint);
    known_ = true;
}

void MasterVolume::Release() {
    if (follower_) follower_->End();
    follower_.reset();
    endpoint_ = {};
    known_ = false;
}

int MasterVolume::Percent() const {
    float level = 0;
    if (!endpoint_.volume || FAILED(endpoint_.volume->GetMasterVolumeLevelScalar(&level))) return -1;
    return static_cast<int>(std::lround(level * 100.0f));
}

bool MasterVolume::Muted() const {
    BOOL muted = FALSE;
    return endpoint_.volume && SUCCEEDED(endpoint_.volume->GetMute(&muted)) && muted;
}

bool MasterVolume::Step(int percents) {
    const int now = Percent();
    if (now < 0 || !MayChangeOutput(L"the master volume")) return false;
    const int next = std::clamp(now + percents, 0, 100);
    if (percents > 0 && Muted()) SetMuted(false);
    return SUCCEEDED(endpoint_.volume->SetMasterVolumeLevelScalar(next / 100.0f, &context_));
}

bool MasterVolume::Set(int percent) {
    const int now = Percent();
    return now >= 0 && (percent == now || Step(percent - now));
}

bool MasterVolume::SetMuted(bool muted) {
    return endpoint_.volume && MayChangeOutput(L"the mute of the output device") &&
           SUCCEEDED(endpoint_.volume->SetMute(muted, &context_));
}

}  // namespace mixbar::audio
