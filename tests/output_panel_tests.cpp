#include "features/panels/output_panel.h"

#include "check.h"
#include "fake_outputs.h"
#include "panel_stage.h"
#include "posted.h"

using namespace mixbar;
using audio::DeviceForm;
using audio::OutputDevice;

namespace {

const OutputDevice kSpeakers{L"s", L"扬声器", L"Realtek(R) Audio", DeviceForm::Speakers};
const OutputDevice kHeadphones{L"h", L"头戴式耳机", L"WH-1000XM5", DeviceForm::Headphones};
const OutputDevice kMonitor{L"m", L"UHD Monitor", L"NVIDIA High Definition Audio", DeviceForm::Display};

struct Bench {
    Bench() {
        RegisterOutput(around.services, actions, outputs);
        around.shell.front = reinterpret_cast<HWND>(0x30);
    }
    ~Bench() { stage = nullptr; }
    void Open() {
        stage = nullptr;
        if (!panel) panel = MakeOutputPanel(around.services, outputs);
        stage = std::make_unique<PanelStage>(*panel);
        system->Tell();
        stage->scene.Layout();
    }
    ui::ListRow& Row(const std::wstring& id) {
        return *static_cast<ui::ListRow*>(FindView<ui::List>(*stage->content)->RowFor(id));
    }
    void Press(const std::wstring& id) {
        const ui::Rect r = Row(id).WindowBounds();
        stage->Click(ui::Point{r.x + 60, r.Center().y});
    }
    // Releases on the sector, and returns the device it has switched to.
    std::wstring Release() {
        system->switchedTo.clear();
        actions.Find(L"output")->Run(nullptr);
        HandlePosted();
        return system->switchedTo.empty() ? L"" : system->switchedTo.back();
    }

    const UiThread ui;
    Surroundings around;
    std::shared_ptr<FakeOutputs> system = std::make_shared<FakeOutputs>();
    std::shared_ptr<Outputs> outputs = std::make_shared<Outputs>(around.services, system);
    Actions actions;
    std::unique_ptr<Panel> panel;
    std::unique_ptr<PanelStage> stage;
};

}  // namespace

TEST(OutputPanelSaysWhichDeviceIsForWhat) {
    OutputDevice d = kSpeakers;
    CHECK(OutputStatus(d).empty());
    d.roles = audio::kAllRoles;
    CHECK(OutputStatus(d) == L"当前输出");
    d.roles = audio::kConsole | audio::kMultimedia;
    CHECK(OutputStatus(d) == L"当前输出，通话除外");
    d.roles = audio::kCommunications;
    CHECK(OutputStatus(d) == L"通话使用此设备");

    Bench b;
    b.system->Set({kSpeakers, kHeadphones, {L"x", L"", L"USB Audio"}, {L"y", L"CABLE", L"CABLE"}}, L"s", L"h");
    b.Open();
    CHECK(b.Row(L"s").Current() && Says(b.Row(L"s"), L"通话除外"));
    CHECK(!b.Row(L"h").Current() && Says(b.Row(L"h"), L"通话使用此设备"));
    CHECK(Texts(b.Row(L"x")) == std::vector<std::wstring>{L"USB Audio"});  // no name of its own
    CHECK(Texts(b.Row(L"y")) == std::vector<std::wstring>{L"CABLE"});      // the same twice
}

TEST(OutputPanelSwitchesToTheRowThatIsPressed) {
    Bench b;
    b.system->Set({kSpeakers, kHeadphones, kMonitor}, L"s");
    b.outputs->SetSkipped(L"h", true);  // that is for the sector only
    b.Open();
    b.Press(L"h");
    HandlePosted();
    CHECK(b.system->switchedTo == std::vector<std::wstring>{L"h"});
    CHECK(b.around.notices.shown.size() == 1 && b.around.notices.shown[0].text == L"已设为输出设备");
    CHECK(b.around.notices.shown[0].window == reinterpret_cast<HWND>(0x30));
    b.system->Tell();
    CHECK(b.Row(L"h").Current() && !b.Row(L"s").Current());

    // The one it is already, and one the system refuses.
    b.Press(L"h");
    HandlePosted();
    CHECK(b.system->switchedTo.size() == 1 && b.around.notices.shown.back().text == L"已经是当前输出设备");
    b.system->refuse = true;
    b.Press(L"m");
    HandlePosted();
    CHECK(b.around.notices.shown.back().text == L"未能设为输出设备");
    b.system->Tell();
    b.stage->Run(1);
    CHECK(b.Row(L"h").Current() && !Says(*b.stage->content, L"正在切换"));
}

TEST(OutputPanelRotationIsObeyedByTheSectorAtOnce) {
    Bench b;
    b.system->Set({kSpeakers, kHeadphones, kMonitor}, L"s");
    b.Open();
    CHECK(b.Release() == L"m" && b.Release() == L"h" && b.Release() == L"s");
    ui::Toggle& toggle = *FindView<ui::Toggle>(b.Row(L"m"));
    CHECK(toggle.On());
    b.system->switchedTo.clear();
    b.stage->Click(toggle);
    HandlePosted();
    CHECK(!toggle.On() && b.system->switchedTo.empty());  // it is not a press on the row
    CHECK(b.outputs->Skipped() == std::vector<std::wstring>{L"m"});
    CHECK(b.Release() == L"h" && b.Release() == L"s");
    b.stage->Click(toggle);
    CHECK(toggle.On() && b.outputs->Skipped().empty() && b.Release() == L"m");

    // What the file says is what the switches show.
    b.outputs->SetSkipped(L"h", true);
    b.Open();
    CHECK(!FindView<ui::Toggle>(b.Row(L"h"))->On() && FindView<ui::Toggle>(b.Row(L"s"))->On());
}

TEST(OutputPanelSaysWhenASwitchTakesLong) {
    Bench b;
    b.system->Set({kSpeakers, kHeadphones, kMonitor}, L"s");
    b.system->wait = true;
    b.Open();
    b.Press(L"h");
    b.stage->Run(0.1);
    CHECK(!Says(*b.stage->content, L"正在切换"));
    b.stage->Run(0.3);
    CHECK(Says(b.Row(L"h"), L"正在切换"));
    b.Press(L"m");  // changed their mind
    b.stage->Run(0.4);
    CHECK(Says(b.Row(L"m"), L"正在切换") && !Says(b.Row(L"h"), L"正在切换"));
    b.system->Finish();
    HandlePosted();
    CHECK(!Says(*b.stage->content, L"正在切换"));
    CHECK(b.system->switchedTo == (std::vector<std::wstring>{L"h", L"m"}));

    // Put away before it is done.
    b.Press(L"s");
    b.stage->Hide();
    b.system->Finish();
    HandlePosted();
    b.stage->Run(0.5);
    CHECK(b.system->switchedTo.back() == L"s");
}

TEST(OutputPanelWithoutDevicesSaysSoAndFollowsThem) {
    Bench b;
    b.Open();
    b.system->Set({}, L"");
    b.stage->scene.Layout();
    CHECK(Says(*b.stage->content, L"没有可用的输出设备") && !Says(*b.stage->content, L"参与轮换"));
    b.system->Set({kSpeakers}, L"s");
    b.stage->scene.Layout();
    CHECK(!Says(*b.stage->content, L"没有可用") && b.Row(L"s").Current());
    b.system->Set({kSpeakers, kHeadphones}, L"h");
    CHECK(b.Row(L"h").Current());
}

TEST(OutputPanelWatchesTheDevicesOnlyWhileItIsSeen) {
    Bench b;
    b.system->Set({kSpeakers}, L"s");
    b.panel = MakeOutputPanel(b.around.services, b.outputs);
    b.panel->Start();
    CHECK(b.system->Watchers() == 0);
    b.panel->Stop();
    b.Open();
    CHECK(b.system->Watchers() == 1);
    b.stage->Run(1);
    CHECK(!b.stage->scene.WantsFrame() && b.stage->scene.NextTimer() < 0);
    b.stage->Hide();
    CHECK(b.system->Watchers() == 0);
}
