// How the master volume is found and followed, with a device made up here. The volume of the computer the
// tests run on is neither read nor touched.
#include "audio/master_volume.h"
#include "check.h"
#include "fake_volume.h"
#include "posted.h"

using namespace mixbar;
using audio::MasterVolume;
using Microsoft::WRL::ComPtr;

namespace {

constexpr GUID kSomebodyElse = {1, 2, 3, {4}};

}  // namespace

TEST(MasterVolumeIsUnknownUntilFoundAndFollowsOthers) {
    const UiThread ui;
    const ComPtr<FakeVolume> device = Microsoft::WRL::Make<FakeVolume>();
    MasterVolume volume([device] { return audio::VolumeEndpoint{device, L"Fake"}; });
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
    CHECK(volume.Set(45) && volume.Percent() == 45 && !volume.Muted());
    CHECK(volume.SetMuted(true) && volume.Muted());
    HandlePosted();
    CHECK(told == 3);
    // Turning it up unmutes, down does not.
    CHECK(volume.Set(40) && volume.Percent() == 40 && volume.Muted());
    CHECK(volume.Set(41) && volume.Percent() == 41 && !volume.Muted());
    // What another part of Mixbar does is news: the wheel and the panel can be open together.
    MasterVolume other([device] { return audio::VolumeEndpoint{device, L"Fake"}; });
    CHECK(other.Acquire() && other.Set(90));
    CHECK(HandleUntil([&] { return told == 4; }));
    other.Release();
    told = 3;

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
    int first = 0, second = 0;
    MasterVolume volume([device, go] {  // copies: the first search may only get here when the test is over
        WaitForSingleObject(go, 5000);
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
    MasterVolume volume([device] { return audio::VolumeEndpoint{device, L"Fake"}; });
    CHECK(volume.Acquire() && volume.Percent() == 50);
    CHECK(volume.Step(1) && volume.Percent() == 51);
    CHECK(volume.Step(200) && volume.Percent() == 100);
    device->muted = true;
    CHECK(volume.Step(-200) && volume.Percent() == 0 && volume.Muted());  // turning down leaves it muted
    CHECK(volume.Step(1) && volume.Percent() == 1 && !volume.Muted());
}
