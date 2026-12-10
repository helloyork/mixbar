#include "features/panels/settings_panel.h"

#include <fstream>
#include <sstream>

#include "check.h"
#include "panel_stage.h"

using namespace mixbar;
using overlay::Background;

namespace {

struct Bench {
    explicit Bench(bool discrete = false, const char* settings = nullptr) {
        wchar_t folder[MAX_PATH] = L"", file[MAX_PATH] = L"";
        GetTempPathW(MAX_PATH, folder);
        GetTempFileNameW(folder, L"mxs", 0, file);
        path = file;
        if (settings) std::ofstream(path, std::ios::binary) << settings;
        else DeleteFileW(file);
        around.settings.Load(path);
        background.onChanged = [this] { ++told; };
        panel = MakeSettingsPanel(around.services, background, [this, discrete] {
            ++asked;
            return discrete;
        });
        told = 0;  // what it read from the file is not a change the overlay has to follow
    }
    ~Bench() {
        stage = nullptr;
        around.settings.Finish();
        DeleteFileW(path.c_str());
    }
    void Open(float scale = 1) { stage = std::make_unique<PanelStage>(*panel, scale); }

    ui::Segmented& Choice() { return *FindView<ui::Segmented>(*stage->content); }
    // 变暗 is the left half, 模糊 the right.
    void Choose(Background b) {
        const ui::Rect r = Choice().WindowBounds();
        stage->Click({r.x + r.w * (b == Background::Blur ? 0.75f : 0.25f), r.Center().y});
        stage->Run(0.3);
    }
    bool Asking() { return Says(*stage->content, L"未检测到独立显卡"); }
    // 使用模糊, then 取消: they are there only while it asks.
    std::vector<ui::Button*> Answers() { return FindViews<ui::Button>(*stage->content); }
    void Answer(bool yes) {
        stage->Click(*Answers()[yes ? 0 : 1]);
        stage->Run(0.3);
    }
    std::string File() {
        around.settings.Finish();
        std::ifstream in(path, std::ios::binary);
        std::stringstream all;
        all << in.rdbuf();
        return all.str();
    }

    Surroundings around;
    overlay::BackgroundChoice background;
    std::unique_ptr<Panel> panel;
    std::unique_ptr<PanelStage> stage;
    std::wstring path;
    int told = 0, asked = 0;
};

}  // namespace

TEST(SettingsPanelIsTheGearAtTheBottomOfTheRail) {
    Bench b;
    CHECK(b.panel->Info().id == L"settings" && b.panel->Info().title == L"设置");
    CHECK(b.panel->Info().intent == Intent::Settings && b.panel->Info().glyph == 0xE713);
    CHECK(!b.panel->Info().openAtFirst);
}

TEST(SettingsPanelShowsWhatTheFileSays) {
    Bench dim;
    CHECK(dim.background.Get() == Background::Dim);
    dim.Open();
    CHECK(Says(*dim.stage->content, L"叠层背景") && dim.Choice().Selected() == 0 && !dim.Asking());

    Bench blur(false, R"({"overlay": {"background": "blur"}})");
    CHECK(blur.background.Get() == Background::Blur);
    blur.Open();
    CHECK(blur.Choice().Selected() == 1 && !blur.Asking());

    Bench strange(false, R"({"overlay": {"background": "frosted"}})");
    CHECK(strange.background.Get() == Background::Dim);
    strange.Open();
    CHECK(strange.Choice().Selected() == 0);
    strange.stage = nullptr;
    CHECK(strange.File().find("frosted") != std::string::npos);  // left as it was: nobody chose anything
}

TEST(SettingsPanelWithADiscreteGpuTheBlurIsTakenAtOnce) {
    Bench b(true);
    b.Open();
    b.Choose(Background::Blur);
    CHECK(b.asked == 1 && !b.Asking());
    CHECK(b.background.Get() == Background::Blur && b.told == 1);
    CHECK(b.Choice().Selected() == 1);
    CHECK(b.File().find("\"background\": \"blur\"") != std::string::npos);
    b.Choose(Background::Dim);
    CHECK(b.background.Get() == Background::Dim && b.told == 2 && b.asked == 1);  // nothing to ask about the veil
    CHECK(b.File().find("\"background\": \"dim\"") != std::string::npos);
}

TEST(SettingsPanelWithoutOneItAsksFirst) {
    Bench b(false);
    b.Open();
    CHECK(b.Answers().empty());
    b.Choose(Background::Blur);
    CHECK(b.asked == 1 && b.Asking());
    CHECK(b.Choice().Selected() == 1);                       // what was pressed, while it asks
    CHECK(b.background.Get() == Background::Dim && b.told == 0);  // but the overlay is as it was
    CHECK(b.Answers().size() == 2);
    b.Answer(true);
    CHECK(!b.Asking() && b.Answers().empty());
    CHECK(b.background.Get() == Background::Blur && b.told == 1);
    CHECK(b.File().find("\"background\": \"blur\"") != std::string::npos);
    // Back to the veil is not asked about.
    b.Choose(Background::Dim);
    CHECK(!b.Asking() && b.background.Get() == Background::Dim && b.told == 2);
}

TEST(SettingsPanelCancelLeavesTheVeil) {
    Bench b(false);
    b.Open();
    b.Choose(Background::Blur);
    b.Answer(false);
    CHECK(!b.Asking() && b.Choice().Selected() == 0);
    CHECK(b.background.Get() == Background::Dim && b.told == 0);
    CHECK(b.File().find("blur") == std::string::npos);
    // 变暗 instead of an answer is the same.
    b.Choose(Background::Blur);
    CHECK(b.Asking());
    b.Choose(Background::Dim);
    CHECK(!b.Asking() && b.Choice().Selected() == 0 && b.background.Get() == Background::Dim && b.told == 0);
}

// A question nobody answered before the overlay went away was not asked: the panel shows what is chosen.
TEST(SettingsPanelForgetsAnUnansweredQuestion) {
    Bench b(false);
    b.Open();
    b.Choose(Background::Blur);
    CHECK(b.Asking());
    b.stage->Hide();
    b.stage = nullptr;
    b.Open();
    CHECK(!b.Asking() && b.Choice().Selected() == 0 && b.background.Get() == Background::Dim);
}

// The question with its line wrapped fits the least size, at any scale.
TEST(SettingsPanelTheQuestionFitsTheLeastSize) {
    for (const float scale : {1.0f, 1.5f, 2.0f}) {
        Bench b(false);
        b.stage = std::make_unique<PanelStage>(*b.panel, b.panel->Info().least, scale);
        b.Choose(Background::Blur);
        const std::vector<ui::Button*> answers = b.Answers();
        CHECK(answers.size() == 2);
        if (answers.size() != 2) continue;
        const ui::Rect panel = b.stage->content->WindowBounds();
        CHECK(answers[0]->WindowBounds().Bottom() <= panel.Bottom() - ui::theme::kPadding + 0.5f);
        CHECK(answers[1]->WindowBounds().Right() <= panel.Right() - ui::theme::kPadding + 0.5f);
    }
}
