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
    ui::Tile& Tile(const std::wstring& id) {
        return *static_cast<ui::Tile*>(FindView<ui::TileList>(*stage->content)->RowFor(id));
    }
    // A place on it that is not one of its buttons.
    ui::Point On(const std::wstring& id) {
        const ui::Rect r = Tile(id).WindowBounds();
        return {r.x + 60, r.Bottom() - 20};
    }
    void Press(const std::wstring& id) { stage->Click(On(id)); }
    void Point(const std::wstring& id) {
        stage->scene.PointerMove(On(id));
        stage->scene.Layout();
    }
    // The button in the corner, if it is there.
    ui::IconButton* Corner(const std::wstring& id) { return FindView<ui::IconButton>(Tile(id)); }
    // The one tile that is marked as in use.
    std::wstring Marked() {
        std::wstring marked;
        for (const OutputDevice& d : system->devices)
            if (Tile(d.id).GetMark() == ui::Tile::Mark::Chosen) marked += d.id;
        return marked;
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

// The tip of the innermost thing at this place that has one.
std::wstring TipAt(ui::View& in, ui::Point at) {
    std::wstring tip;
    for (ui::View* v : FindViews<ui::View>(in))
        if (!v->Tip().empty() && v->WindowBounds().Contains(at)) tip = v->Tip();
    return tip;
}

}  // namespace

TEST(OutputPanelHasATileForEachDeviceAndFillsTheCurrentOne) {
    Bench b;
    b.system->Set({kSpeakers, kHeadphones, kMonitor, {L"x", L"", L"USB Audio"}}, L"s");
    b.Open();
    using Lines = std::vector<std::wstring>;
    CHECK(Texts(b.Tile(L"s")) == (Lines{L"Realtek(R) Audio", L"扬声器"}));
    CHECK(Texts(b.Tile(L"m")) == (Lines{L"UHD Monitor", L"显示器"}));
    CHECK(Texts(b.Tile(L"x")) == (Lines{L"USB Audio"}));
    CHECK(b.Marked() == L"s");
    // Two side by side at the usual size, all in view.
    CHECK(b.Tile(L"m").Bounds().w >= 150 && FindView<ui::TileList>(*b.stage->content)->MaxOffset() == 0);
}

TEST(OutputPanelMarksTheDeviceForCallsWhenItIsAnother) {
    Bench b;
    b.system->Set({kSpeakers, kHeadphones}, L"s", L"h");
    b.Open();
    const auto calls = [&](const wchar_t* id) -> ui::View* {
        for (ui::View* v : FindViews<ui::View>(b.Tile(id)))
            if (v->Tip() == L"通话设备") return v;
        return nullptr;
    };
    CHECK(b.Marked() == L"s" && calls(L"h") && !calls(L"s"));
    // It is a part of the tile: pressing it is pressing that, which brings the calls along.
    b.stage->Click(*calls(L"h"));
    HandlePosted();
    b.stage->scene.Layout();
    CHECK(b.system->switchedTo == std::vector<std::wstring>{L"h"} && b.Marked() == L"h");
    CHECK(!calls(L"h") && !calls(L"s"));
}

TEST(OutputPanelSwitchesToTheTileThatIsPressed) {
    Bench b;
    b.system->Set({kSpeakers, kHeadphones, kMonitor}, L"s");
    b.outputs->SetSkipped(L"h", true);  // that is for the sector only
    b.Open();
    b.Press(L"h");
    HandlePosted();
    CHECK(b.system->switchedTo == std::vector<std::wstring>{L"h"});
    CHECK(b.around.notices.shown.size() == 1 && b.around.notices.shown[0].title == L"WH-1000XM5");
    CHECK(b.around.notices.shown[0].text.empty() && b.around.notices.shown[0].window == reinterpret_cast<HWND>(0x30));
    b.system->Tell();
    CHECK(b.Marked() == L"h");

    // The one it is already, and one the system refuses.
    b.Press(L"h");
    HandlePosted();
    CHECK(b.system->switchedTo.size() == 1 && b.around.notices.shown.back().text == L"当前设备" && b.Marked() == L"h");
    b.system->refuse = true;
    b.Press(L"m");
    HandlePosted();
    CHECK(b.around.notices.shown.back().text == L"切换失败" && b.Marked() == L"h");
}

TEST(OutputPanelMarksTheTileAtOnceAndTakesItBackWhenItFails) {
    Bench b;
    b.system->Set({kSpeakers, kHeadphones, kMonitor}, L"s");
    b.system->wait = true;
    b.Open();
    b.Press(L"h");
    CHECK(b.Marked() == L"h" && b.system->switchedTo.empty());
    b.system->Tell();  // about something else, before it is done
    CHECK(b.Marked() == L"h");
    b.Press(L"m");  // changed their mind
    CHECK(b.Marked() == L"m");
    b.system->Finish();
    HandlePosted();
    // Right without waiting for the system to tell.
    CHECK(b.Marked() == L"m" && b.system->switchedTo == (std::vector<std::wstring>{L"h", L"m"}));
    b.system->Tell();
    CHECK(b.Marked() == L"m");

    b.system->refuse = true;
    b.Press(L"s");
    CHECK(b.Marked() == L"s");
    b.system->Finish();
    HandlePosted();
    CHECK(b.Marked() == L"m" && b.around.notices.shown.back().text == L"切换失败");

    // Unplugged before its turn comes.
    b.system->refuse = false;
    b.Press(L"s");
    b.system->Set({kHeadphones, kMonitor}, L"m");
    CHECK(b.Marked() == L"m");
    b.system->Finish();
    HandlePosted();
    CHECK(b.Marked() == L"m" && b.around.notices.shown.back().text == L"已断开");

    // Put away before it is done.
    b.Press(L"h");
    b.stage->Hide();
    b.system->Finish();
    HandlePosted();
    b.stage->Run(0.5);
    CHECK(b.system->switchedTo.back() == L"h");
    b.Open();
    CHECK(b.Marked() == L"h");
}

TEST(OutputPanelRotationIsObeyedByTheSectorAtOnce) {
    Bench b;
    b.system->Set({kSpeakers, kHeadphones, kMonitor}, L"s");
    b.Open();
    CHECK(b.Release() == L"m" && b.Release() == L"h" && b.Release() == L"s");
    b.system->Tell();
    // The button is there for the pointer.
    CHECK(!b.Corner(L"m"));
    b.Point(L"m");
    CHECK(b.Corner(L"m") && b.Corner(L"m")->Tip() == L"从轮盘切换中排除" && !b.Corner(L"h"));
    b.system->switchedTo.clear();
    b.stage->Click(*b.Corner(L"m"));
    HandlePosted();
    CHECK(b.system->switchedTo.empty());  // it is not a press on the tile
    CHECK(b.outputs->Skipped() == std::vector<std::wstring>{L"m"});
    CHECK(b.Release() == L"h" && b.Release() == L"s");
    // Left out, it stays, wherever the pointer goes.
    b.system->Tell();
    b.Point(L"h");
    CHECK(b.Corner(L"m") && b.Corner(L"m")->Tip() == L"加入轮盘切换");
    b.stage->Click(*b.Corner(L"m"));
    CHECK(b.outputs->Skipped().empty() && b.Corner(L"m")->Tip() == L"从轮盘切换中排除" && b.Release() == L"m");
    b.Point(L"h");
    CHECK(!b.Corner(L"m"));

    // What the file says is what the tiles show.
    b.outputs->SetSkipped(L"h", true);
    b.Open();
    CHECK(b.Corner(L"h") && !b.Corner(L"s"));
}

TEST(OutputPanelHasTheFullNameForATipWhenItIsCut) {
    Bench b;
    const OutputDevice interface_{L"i", L"Line 1/2", L"Focusrite Scarlett 18i20 USB Audio Interface"};
    b.system->Set({kSpeakers, interface_}, L"s");
    b.Open();
    b.Point(L"i");
    CHECK(TipAt(*b.stage->content, b.On(L"i")) == L"Line 1/2 (Focusrite Scarlett 18i20 USB Audio Interface)");
    b.Point(L"s");
    CHECK(TipAt(*b.stage->content, b.On(L"s")).empty());
}

TEST(OutputPanelWithoutDevicesSaysSoAndFollowsThem) {
    Bench b;
    b.Open();
    b.system->Set({}, L"");
    b.stage->scene.Layout();
    CHECK(Texts(*b.stage->content) == std::vector<std::wstring>{L"无输出设备"});
    b.system->Set({kSpeakers}, L"s");
    b.stage->scene.Layout();
    CHECK(!Says(*b.stage->content, L"无输出设备") && b.Marked() == L"s");
    b.system->Set({kSpeakers, kHeadphones}, L"h");
    CHECK(b.Marked() == L"h");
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
