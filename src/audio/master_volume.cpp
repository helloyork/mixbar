#include "audio/master_volume.h"

#include <mmdeviceapi.h>
#include <propidl.h>

#include <algorithm>
#include <cmath>

namespace mixbar::audio {

using Microsoft::WRL::ComPtr;

namespace {

// PKEY_Device_FriendlyName, spelled out so no GUID library or INITGUID dance is needed.
const PROPERTYKEY kFriendlyName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

// Identifies our own volume changes in IAudioEndpointVolumeCallback notifications, once something
// listens to them.
const GUID kEventContext = {0x6d1f0a8e, 0x3b7c, 0x4c52, {0x9a, 0x61, 0x2e, 0x0d, 0x4b, 0x8f, 0x71, 0x15}};

}  // namespace

bool MasterVolume::Acquire() {
    Release();
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&devices))) ||
        FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &device)) ||
        FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
                                reinterpret_cast<void**>(volume_.GetAddressOf()))))
        return false;

    ComPtr<IPropertyStore> props;
    if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props))) {
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(props->GetValue(kFriendlyName, &v)) && v.vt == VT_LPWSTR) name_ = v.pwszVal;
        PropVariantClear(&v);
    }
    return true;
}

void MasterVolume::Release() {
    volume_.Reset();
    name_.clear();
}

int MasterVolume::Percent() const {
    float level = 0;
    if (!volume_ || FAILED(volume_->GetMasterVolumeLevelScalar(&level))) return -1;
    return static_cast<int>(std::lround(level * 100.0f));
}

bool MasterVolume::Muted() const {
    BOOL muted = FALSE;
    return volume_ && SUCCEEDED(volume_->GetMute(&muted)) && muted;
}

bool MasterVolume::Step(int percents) {
    const int now = Percent();
    if (now < 0) return false;
    const int next = std::clamp(now + percents, 0, 100);
    if (percents > 0 && Muted()) volume_->SetMute(FALSE, &kEventContext);
    return SUCCEEDED(volume_->SetMasterVolumeLevelScalar(next / 100.0f, &kEventContext));
}

}  // namespace mixbar::audio
