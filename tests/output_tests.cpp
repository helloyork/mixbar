// The output sector: names, order, which device comes next, scrolling, skipping, and what it says.
#include <algorithm>

#include "check.h"
#include "fake_outputs.h"
#include "fake_sessions.h"
#include "features/output.h"
#include "posted.h"

using namespace mixbar;
using audio::DeviceForm;
using audio::OutputDevice;
using audio::OutputList;
using Kind = OutputChoice::Decision::Kind;

namespace {

OutputDevice Device(const wchar_t* id, const wchar_t* name, const wchar_t* adapter, unsigned roles = 0,
                    DeviceForm form = DeviceForm::Speakers) {
    return {id, name, adapter, form, roles};
}

const OutputDevice kMonitor = Device(L"m", L"QHD Monitor", L"NVIDIA High Definition Audio", 0, DeviceForm::Display);
const OutputDevice kHeadphones = Device(L"h", L"头戴式耳机", L"WH-1000XM4", 0, DeviceForm::Headphones);
const OutputDevice kSpeakers = Device(L"s", L"扬声器", L"Realtek(R) Audio");

// The devices in their order, with `current` as the default for every role.
OutputList With(OutputList list, const wchar_t* current) {
    for (OutputDevice& d : list) d.roles = d.id == current ? audio::kAllRoles : 0;
    std::sort(list.begin(), list.end(), audio::ComesBefore);
    return list;
}

OutputList Three(const wchar_t* current) { return With({kSpeakers, kMonitor, kHeadphones}, current); }

std::wstring Shown(const OutputChoice& c) {
    wheel::Center center;
    return c.Center(&center) ? center.value + L" " + center.caption : L"(volume)";
}

}  // namespace

TEST(OutputOrderDependsOnTheDevicesOnly) {
    // Whatever order Windows lists them in, and whichever is the default.
    OutputList a = {kSpeakers, kMonitor, kHeadphones}, b = {kHeadphones, kSpeakers, kMonitor};
    b[1].roles = audio::kAllRoles;
    std::sort(a.begin(), a.end(), audio::ComesBefore);
    std::sort(b.begin(), b.end(), audio::ComesBefore);
    CHECK(a.size() == 3 && b.size() == 3);
    for (size_t i = 0; i < a.size(); ++i) CHECK(a[i].id == b[i].id);
    // Two of a kind are told apart by their adapters, and two on one adapter by their ids.
    CHECK(audio::ComesBefore(Device(L"2", L"扬声器", L"A"), Device(L"1", L"扬声器", L"B")));
    CHECK(audio::ComesBefore(Device(L"1", L"扬声器", L"A"), Device(L"2", L"扬声器", L"A")));
    CHECK(!audio::ComesBefore(kSpeakers, kSpeakers));
}

TEST(OutputNamesReadAsInWindows) {
    CHECK(audio::FullName(kSpeakers) == L"扬声器 (Realtek(R) Audio)");
    CHECK(audio::FullName(Device(L"x", L"USB DAC", L"USB DAC")) == L"USB DAC");
    CHECK(audio::FullName(Device(L"x", L"USB DAC", L"")) == L"USB DAC");
    CHECK(audio::FullName(Device(L"x", L"", L"USB DAC")) == L"USB DAC");
    // The short name is whichever part tells the device from the others.
    const OutputDevice usb = Device(L"u", L"扬声器", L"USB Audio");
    CHECK(audio::ShortName(kSpeakers, {kSpeakers, kHeadphones}) == L"扬声器");
    CHECK(audio::ShortName(kSpeakers, {kSpeakers, usb}) == L"Realtek(R) Audio");
    CHECK(audio::ShortName(usb, {kSpeakers, usb}) == L"USB Audio");
    CHECK(audio::ShortName(Device(L"1", L"扬声器", L""), {Device(L"1", L"扬声器", L""), usb}) == L"扬声器");
}

TEST(OutputReleaseGoesRoundAllDevicesInOrder) {
    // Each release makes the device it went to the default; from anywhere, three releases come back.
    std::wstring current = L"s", visited;
    for (int i = 0; i < 6; ++i) {
        OutputChoice c;
        c.SetDevices(Three(current.c_str()));
        const auto d = c.Release();
        CHECK(d.kind == Kind::Switch);
        current = d.device.id;
        visited += current;
    }
    CHECK(visited == L"mhsmhs");
}

TEST(OutputReleaseWithOneDeviceOrNoneSaysSo) {
    OutputChoice none;
    none.SetDevices({});
    CHECK(none.Release().kind == Kind::NoDevices);
    none.Scroll(-1);
    CHECK(Shown(none) == L"— 没有输出设备");
    CHECK(none.Release().kind == Kind::NoDevices);

    OutputChoice one;
    one.SetDevices(With({kSpeakers}, L"s"));
    CHECK(one.Release().kind == Kind::OnlyOne);
    one.Scroll(3);
    CHECK(Shown(one) == L"— 没有其他设备");
    CHECK(one.Release().kind == Kind::OnlyOne);
    CHECK(one.Release().device.id == L"s");
}

TEST(OutputWithNoDefaultBeginsAtTheFirst) {
    OutputChoice c;
    c.SetDevices(With({kSpeakers, kHeadphones}, L""));
    CHECK(c.Release().kind == Kind::Switch && c.Release().device.id == L"h");
    c.Scroll(-1);
    CHECK(Shown(c) == L"1/2 头戴式耳机");
    OutputChoice up;
    up.SetDevices(With({kSpeakers, kHeadphones}, L""));
    up.Scroll(1);
    CHECK(Shown(up) == L"2/2 扬声器");
    OutputChoice single;
    single.SetDevices(With({kSpeakers}, L""));
    CHECK(single.Release().kind == Kind::Switch && single.Release().device.id == L"s");
}

TEST(OutputScrollMovesThroughTheDevices) {
    OutputChoice c;
    c.SetDevices(Three(L"h"));  // in order: the monitor, the headphones, the speakers
    CHECK(Shown(c) == L"(volume)");
    c.Scroll(0);
    CHECK(Shown(c) == L"(volume)");
    c.Scroll(-1);
    CHECK(Shown(c) == L"3/3 扬声器");
    c.Scroll(-1);
    CHECK(Shown(c) == L"1/3 QHD Monitor");  // around the end
    CHECK(c.Release().kind == Kind::Switch && c.Release().device.id == L"m");
    c.Scroll(1);
    CHECK(Shown(c) == L"3/3 扬声器");  // and back
    c.Scroll(7);  // a free-spinning wheel: twice round and one more
    CHECK(Shown(c) == L"2/3 头戴式耳机");
    CHECK(c.Release().kind == Kind::Already);  // scrolled back to where it began: nothing to do
}

TEST(OutputScrollBeforeTheDevicesAreKnownIsNotLost) {
    OutputChoice c;
    c.Scroll(-1);
    c.Scroll(-1);
    wheel::Center center{L"42%", L"x"};
    CHECK(c.Center(&center) && center.value.empty() && center.caption.empty());
    c.SetDevices(Three(L"m"));
    CHECK(Shown(c) == L"3/3 扬声器");
    c.SetDevices(Three(L"m"));  // the same list again moves nothing
    CHECK(Shown(c) == L"3/3 扬声器");
}

TEST(OutputPickStaysTheSameDeviceWhenOthersComeAndGo) {
    OutputChoice c;
    c.SetDevices(With({kSpeakers, kMonitor}, L"m"));
    c.Scroll(-1);
    CHECK(Shown(c) == L"2/2 扬声器");
    c.SetDevices(Three(L"m"));  // the headphones connect, and take the place before it
    CHECK(Shown(c) == L"3/3 扬声器");
    CHECK(c.Release().kind == Kind::Switch && c.Release().device.id == L"s");
    c.SetDevices(With({kSpeakers, kHeadphones}, L"h"));  // the monitor goes, and the default with it
    CHECK(Shown(c) == L"2/2 扬声器");
    CHECK(c.Release().device.id == L"s");
}

TEST(OutputPickThatHasGoneSwitchesNothing) {
    OutputChoice c;
    c.SetDevices(Three(L"m"));
    c.Scroll(-1);
    CHECK(Shown(c) == L"2/3 头戴式耳机");
    c.SetDevices(With({kSpeakers, kMonitor}, L"m"));
    CHECK(Shown(c) == L"— 设备已断开");
    CHECK(c.Release().kind == Kind::Gone);
    CHECK(c.Release().device.name == L"头戴式耳机");
    // It may come back before the release.
    c.SetDevices(Three(L"m"));
    CHECK(Shown(c) == L"2/3 头戴式耳机");
    CHECK(c.Release().kind == Kind::Switch);
    // Scrolling on goes from where it was: its neighbours, not the beginning.
    c.SetDevices(With({kSpeakers, kMonitor}, L"m"));
    OutputChoice back = c;
    c.Scroll(-1);
    CHECK(Shown(c) == L"2/2 扬声器");
    back.Scroll(1);
    CHECK(Shown(back) == L"1/2 QHD Monitor");
}

TEST(OutputSkippedDevicesAreLeftOut) {
    OutputChoice c({L"m", L"not-plugged-in"});
    c.SetDevices(Three(L"s"));
    CHECK(c.Release().device.id == L"h");  // the monitor would have been next
    c.Scroll(-1);
    CHECK(Shown(c) == L"1/2 头戴式耳机");
    c.Scroll(-1);
    CHECK(Shown(c) == L"2/2 扬声器");

    // Made the default elsewhere, a skipped device is where going on starts from, in its own place.
    OutputChoice on({L"h"});
    on.SetDevices(Three(L"h"));
    CHECK(on.Release().device.id == L"s");
    on.Scroll(1);
    CHECK(Shown(on) == L"1/3 QHD Monitor");

    OutputChoice all({L"m", L"h"});
    all.SetDevices(Three(L"s"));
    CHECK(all.Release().kind == Kind::AllSkipped);
    CHECK(all.Release().device.id == L"s");
}

TEST(OutputPickThatIsDefaultForSomeRolesOnlyIsStillSwitchedTo) {
    // Calls going elsewhere is a difference that choosing the device puts right.
    OutputChoice c;
    OutputList list = Three(L"h");
    for (OutputDevice& d : list) {
        if (d.id == L"h") d.roles = audio::kConsole | audio::kMultimedia;
        if (d.id == L"s") d.roles = audio::kCommunications;
    }
    c.SetDevices(list);
    c.Scroll(-1);
    c.Scroll(1);
    CHECK(c.Release().kind == Kind::Switch && c.Release().device.id == L"h");
}

TEST(OutputNoticesSayWhatHappened) {
    using Tone = ui::Notice::Tone;
    const ui::Notice ok = OutputNotice({Kind::Switch, kHeadphones}, {audio::kAllRoles, S_OK});
    CHECK(ok.title == L"头戴式耳机 (WH-1000XM4)");
    CHECK(ok.text == L"已设为输出设备");
    CHECK(ok.tone == Tone::Plain);
    CHECK(ok.glyph == audio::Glyph(DeviceForm::Headphones) && ok.glyph != audio::Glyph(DeviceForm::Speakers));

    const ui::Notice partly = OutputNotice({Kind::Switch, kHeadphones}, {audio::kConsole | audio::kMultimedia, E_FAIL});
    CHECK(partly.text.find(L"通话") != std::wstring::npos);

    // Accepted by the system and then not done, or done for one role only: not a success.
    CHECK(OutputNotice({Kind::Switch, kHeadphones}, {0, S_OK}).tone == Tone::Quiet);
    CHECK(OutputNotice({Kind::Switch, kHeadphones}, {audio::kMultimedia, S_OK}).text == L"未能设为输出设备");

    CHECK(!OutputNotice({Kind::NoDevices, {}}, {}).title.empty());
    for (Kind k : {Kind::NoDevices, Kind::OnlyOne, Kind::AllSkipped, Kind::Already, Kind::Gone}) {
        const ui::Notice n = OutputNotice({k, kSpeakers}, {});
        CHECK(!n.text.empty() && n.tone == Tone::Quiet && n.glyph);
    }
}

// ---- what the sector and the panel share

namespace {

// A settings.json of its own, and a Mixbar that reads it again when it is told to start again.
struct Switching {
    Switching() {
        wchar_t dir[MAX_PATH], file[MAX_PATH];
        GetTempPathW(MAX_PATH, dir);
        GetTempFileNameW(dir, L"mxb", 0, file);
        path = file;
        DeleteFileW(file);
        Start();
    }
    ~Switching() { DeleteFileW(path.c_str()); }
    void Start() {
        actions = nullptr;
        outputs = nullptr;
        settings = nullptr;  // finishes writing
        settings = std::make_unique<Store>();
        settings->Load(path);
        services = std::make_unique<Services>(Services{*settings, state, notices, shell});
        outputs = std::make_shared<Outputs>(*services, system);
        actions = std::make_unique<Actions>();
        RegisterOutput(*services, *actions, outputs);
    }
    // Releases on the sector, and returns the device it has switched to.
    std::wstring Release() {
        system->switchedTo.clear();
        actions->Find(L"output")->Run(nullptr);
        HandlePosted();
        return system->switchedTo.empty() ? L"(none)" : system->switchedTo.back();
    }

    const UiThread ui;
    std::wstring path;
    std::unique_ptr<Store> settings;
    Store state;
    FakeNotices notices;
    FakeShell shell;
    std::shared_ptr<FakeOutputs> system = std::make_shared<FakeOutputs>();
    std::unique_ptr<Services> services;
    std::shared_ptr<Outputs> outputs;
    std::unique_ptr<Actions> actions;
};

}  // namespace

TEST(OutputSkippingIsObeyedAtOnceAndSurvivesARestart) {
    Switching s;
    // Somebody's own entry for a device that is not plugged in.
    json::Value own = json::Value::Array();
    own.Append(L"unplugged");
    s.settings->Section(L"output").Set(L"skip", own);
    s.settings->Section(L"output").Set(L"note", L"mine");

    s.system->Set({kSpeakers, kMonitor, kHeadphones}, L"s");
    CHECK(s.Release() == L"m");  // monitor, headphones, speakers, and round again
    s.outputs->SetSkipped(L"h", true);
    CHECK(s.outputs->IsSkipped(L"h") && !s.outputs->IsSkipped(L"m"));
    CHECK(s.Release() == L"s");

    s.Start();
    CHECK(s.outputs->IsSkipped(L"h") && s.outputs->IsSkipped(L"unplugged"));
    CHECK(s.outputs->Skipped() == (std::vector<std::wstring>{L"unplugged", L"h"}));
    CHECK(s.Release() == L"m" && s.Release() == L"s");

    s.outputs->SetSkipped(L"h", false);
    s.outputs->SetSkipped(L"h", false);
    s.Start();
    CHECK(s.outputs->Skipped() == std::vector<std::wstring>{L"unplugged"});
    CHECK(s.settings->Root()[L"output"][L"note"].AsString() == L"mine");
    CHECK(s.Release() == L"m" && s.Release() == L"h");
}

TEST(OutputOneThatIsPointedAtIsTakenEvenIfSkipped) {
    OutputChoice c({L"h"});
    c.Pick(kHeadphones);
    c.SetDevices(Three(L"s"));
    CHECK(c.Release().kind == Kind::Switch && c.Release().device.id == L"h");
    c.SetDevices(Three(L"h"));
    CHECK(c.Release().kind == Kind::Already);
    c.SetDevices(With({kSpeakers, kMonitor}, L"s"));
    CHECK(c.Release().kind == Kind::Gone && c.Release().device.name == kHeadphones.name);
}

TEST(OutputSwitchesTakeTurnsAndEachIsReported) {
    Switching s;
    s.system->Set({kSpeakers, kMonitor, kHeadphones}, L"s");
    s.system->wait = true;
    std::vector<std::wstring> done;
    const auto take = [&](const OutputDevice& d) {
        OutputChoice c;
        c.Pick(d);
        s.outputs->Switch(std::move(c), nullptr, [&done, id = d.id] { done.push_back(id); });
    };
    take(kHeadphones);
    take(kHeadphones);  // pressed twice: there already when its turn comes
    take(kMonitor);
    HandlePosted();
    CHECK(done.empty() && s.notices.shown.empty());
    s.system->Finish();
    HandlePosted();
    CHECK(s.system->switchedTo == (std::vector<std::wstring>{L"h", L"m"}));
    CHECK(done == (std::vector<std::wstring>{L"h", L"h", L"m"}) && s.notices.shown.size() == 3);
    CHECK(s.notices.shown[0].text == L"已设为输出设备" && s.notices.shown[1].text == L"已经是当前输出设备");
}
