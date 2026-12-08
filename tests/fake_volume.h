// The volume of a playback device made up for a test.
#pragma once

#include <windows.h>
#include <endpointvolume.h>
#include <wrl/implements.h>

#include <atomic>
#include <mutex>
#include <set>
#include <thread>

class FakeVolume : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                       IAudioEndpointVolume> {
public:
    std::atomic<float> level = 0.5f;
    std::atomic<bool> muted = false;

    // Somebody, marked by `context`, sets the volume; everybody registered hears of it, on another thread.
    void Change(float to, const GUID& context) {
        level = to;
        std::thread([&] { Tell(context); }).join();
    }
    void Tell(const GUID& context) {
        AUDIO_VOLUME_NOTIFICATION_DATA data{};
        data.guidEventContext = context;
        data.fMasterVolume = level;
        std::lock_guard<std::mutex> hold(lock_);
        for (IAudioEndpointVolumeCallback* c : callbacks_) c->OnNotify(&data);
    }
    size_t Listeners() {
        std::lock_guard<std::mutex> hold(lock_);
        return callbacks_.size();
    }

    STDMETHODIMP RegisterControlChangeNotify(IAudioEndpointVolumeCallback* c) override {
        std::lock_guard<std::mutex> hold(lock_);
        callbacks_.insert(c);
        return S_OK;
    }
    STDMETHODIMP UnregisterControlChangeNotify(IAudioEndpointVolumeCallback* c) override {
        std::lock_guard<std::mutex> hold(lock_);
        callbacks_.erase(c);
        return S_OK;
    }
    STDMETHODIMP SetMasterVolumeLevelScalar(float to, LPCGUID context) override {
        level = to;
        Tell(context ? *context : GUID{});
        return S_OK;
    }
    STDMETHODIMP GetMasterVolumeLevelScalar(float* out) override { return *out = level, S_OK; }
    STDMETHODIMP SetMute(BOOL to, LPCGUID context) override {
        muted = to != FALSE;
        Tell(context ? *context : GUID{});
        return S_OK;
    }
    STDMETHODIMP GetMute(BOOL* out) override { return *out = muted, S_OK; }

    STDMETHODIMP GetChannelCount(UINT*) override { return E_NOTIMPL; }
    STDMETHODIMP SetMasterVolumeLevel(float, LPCGUID) override { return E_NOTIMPL; }
    STDMETHODIMP GetMasterVolumeLevel(float*) override { return E_NOTIMPL; }
    STDMETHODIMP SetChannelVolumeLevel(UINT, float, LPCGUID) override { return E_NOTIMPL; }
    STDMETHODIMP SetChannelVolumeLevelScalar(UINT, float, LPCGUID) override { return E_NOTIMPL; }
    STDMETHODIMP GetChannelVolumeLevel(UINT, float*) override { return E_NOTIMPL; }
    STDMETHODIMP GetChannelVolumeLevelScalar(UINT, float*) override { return E_NOTIMPL; }
    STDMETHODIMP GetVolumeStepInfo(UINT*, UINT*) override { return E_NOTIMPL; }
    STDMETHODIMP VolumeStepUp(LPCGUID) override { return E_NOTIMPL; }
    STDMETHODIMP VolumeStepDown(LPCGUID) override { return E_NOTIMPL; }
    STDMETHODIMP QueryHardwareSupport(DWORD*) override { return E_NOTIMPL; }
    STDMETHODIMP GetVolumeRange(float*, float*, float*) override { return E_NOTIMPL; }

private:
    std::mutex lock_;
    std::set<IAudioEndpointVolumeCallback*> callbacks_;
};
