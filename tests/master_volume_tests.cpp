// How the master volume is found and followed, with a device made up here. The volume of the computer the
// tests run on is neither read nor touched.
#include <windows.h>
#include <wrl/implements.h>

#include <atomic>
#include <mutex>
#include <set>
#include <thread>

#include "audio/master_volume.h"
#include "check.h"
#include "core/ui_thread.h"

using namespace mixbar;
using audio::MasterVolume;
using Microsoft::WRL::ComPtr;

namespace {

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

// Handles what is posted to this thread until `done`. Returns false if nothing more comes for 5 s.
template <typename F>
bool HandleUntil(F done) {
    while (!done()) {
        if (MsgWaitForMultipleObjects(0, nullptr, FALSE, 5000, QS_ALLINPUT) == WAIT_TIMEOUT) return false;
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    return true;
}

// Everything posted before this has been handled once it returns.
void HandlePosted() {
    bool reached = false;
    ui_thread::Post([&] { reached = true; });
    HandleUntil([&] { return reached; });
}

struct UiThread {
    UiThread() { ui_thread::Init(); }
    ~UiThread() { ui_thread::Shutdown(); }
};

constexpr GUID kSomebodyElse = {1, 2, 3, {4}};

}  // namespace

TEST(MasterVolumeIsUnknownUntilFoundAndFollowsOthers) {
    const UiThread ui;
    const ComPtr<FakeVolume> device = Microsoft::WRL::Make<FakeVolume>();
    MasterVolume volume([&] { return audio::VolumeEndpoint{device, L"Fake"}; });
    int told = 0;
    volume.Watch([&] { ++told; });
    CHECK(!volume.Known() && !volume.Ok() && volume.Percent() == -1 && !volume.Step(1));
    CHECK(HandleUntil([&] { return told == 1; }));
    CHECK(volume.Known() && volume.Ok() && volume.DeviceName() == L"Fake" && volume.Percent() == 50);

    device->Change(0.73f, kSomebodyElse);
    CHECK(HandleUntil([&] { return told == 2; }));
    CHECK(volume.Percent() == 73);

    // A hundred changes while this thread is busy are one piece of news.
    for (int i = 0; i < 100; ++i) device->Change(i / 100.0f, kSomebodyElse);
    HandlePosted();
    CHECK(told == 3 && volume.Percent() == 99);

    // Our own steps are not news: whoever made them knows.
    CHECK(volume.Step(-9) && volume.Percent() == 90);
    HandlePosted();
    CHECK(told == 3);

    // Let go: nothing is called any more, and nothing stays registered with the device.
    device->Change(0.2f, kSomebodyElse);
    volume.Release();
    HandlePosted();
    CHECK(told == 3 && !volume.Known() && volume.Percent() == -1);
    CHECK(HandleUntil([&] {
        ui_thread::Post([] {});  // keeps the loop turning: the unregistering posts nothing itself
        return device->Listeners() == 0;
    }));
}

TEST(MasterVolumeReleasedBeforeTheAnswerStaysSilent) {
    const UiThread ui;
    const ComPtr<FakeVolume> device = Microsoft::WRL::Make<FakeVolume>();
    const HANDLE go = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::atomic<int> searches = 0;
    int first = 0, second = 0;
    MasterVolume volume([&] {
        WaitForSingleObject(go, 5000);
        ++searches;
        return audio::VolumeEndpoint{device, L"Fake"};
    });
    volume.Watch([&] { ++first; });
    volume.Watch([&] { ++second; });  // the wheel closed and opened again in the meantime
    SetEvent(go);
    CHECK(HandleUntil([&] { return second == 1; }));
    HandlePosted();
    CHECK(first == 0 && second == 1 && volume.Known());
    volume.Release();
    CHECK(HandleUntil([&] {
        ui_thread::Post([] {});
        return device->Listeners() == 0;
    }));
    CloseHandle(go);
}

TEST(MasterVolumeWithoutADeviceIsKnownToBeMissing) {
    const UiThread ui;
    MasterVolume volume([] { return audio::VolumeEndpoint{}; });
    int told = 0;
    volume.Watch([&] { ++told; });
    CHECK(HandleUntil([&] { return told == 1; }));
    CHECK(volume.Known() && !volume.Ok() && volume.Percent() == -1 && !volume.Muted() && !volume.Step(5));
    volume.Release();
}

TEST(MasterVolumeStepsClampAndUnmute) {
    const ComPtr<FakeVolume> device = Microsoft::WRL::Make<FakeVolume>();
    MasterVolume volume([&] { return audio::VolumeEndpoint{device, L"Fake"}; });
    CHECK(volume.Acquire() && volume.Percent() == 50);
    CHECK(volume.Step(1) && volume.Percent() == 51);
    CHECK(volume.Step(200) && volume.Percent() == 100);
    device->muted = true;
    CHECK(volume.Step(-200) && volume.Percent() == 0 && volume.Muted());  // turning down leaves it muted
    CHECK(volume.Step(1) && volume.Percent() == 1 && !volume.Muted());
}
