#include "features/panels/settings_panel.h"

#include <cmath>
#include <fstream>
#include <sstream>

#include "check.h"
#include "fake_replay.h"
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
        replay = std::make_shared<FakeReplay>(around.settings);
        SettingsOutside outside;
        outside.hasDiscreteGpu = [this, discrete] {
            ++asked;
            return discrete;
        };
        outside.displayLanguage = [this] { return display; };
        panel = MakeSettingsPanel(around.services, background, replay, outside);
        told = 0;  // what it read from the file is not a change the overlay has to follow
    }
    ~Bench() {
        stage = nullptr;
        around.settings.Finish();
        DeleteFileW(path.c_str());
    }
    void Open(float scale = 1) {
        stage = nullptr;  // the view that was, before the next is made
        stage = std::make_unique<PanelStage>(*panel, scale);
    }

    ui::Segmented& Choice() { return *FindView<ui::Segmented>(*stage->content); }
    // 变暗 is the left half, 模糊 the right.
    void Choose(Background b) {
        const ui::Rect r = Choice().WindowBounds();
        stage->Click({r.x + r.w * (b == Background::Blur ? 0.75f : 0.25f), r.Center().y});
        stage->Run(0.3);
    }
    bool Asking() { return Says(*stage->content, Tr(Str::NoDiscreteGpu)); }
    // 使用模糊, then 取消: they are there only while it asks.
    std::vector<ui::Button*> Answers() { return FindViews<ui::Button>(*stage->content); }
    void Answer(bool yes) {
        stage->Click(*Answers()[yes ? 0 : 1]);
        stage->Run(0.3);
    }
    ui::DropDown& Length() { return *FindView<ui::DropDown>(*stage->content); }
    // How many lengths the list offers, after opening it; it is closed again.
    size_t Lengths() {
        size_t n = 0;
        stage->Click(Length());
        stage->Run(0.3);
        if (const ui::Layer* popup = stage->scene.Popup())
            if (const auto* list = FindView<ui::ScrollView>(popup->Root())) n = list->Content().Children().size();
        stage->scene.ClosePopup();
        stage->Run(0.3);
        return n;
    }
    // Chooses the n-th length from the list.
    void ChooseLength(size_t n) {
        stage->Click(Length());
        stage->Run(0.3);
        const ui::Layer* popup = stage->scene.Popup();
        CHECK(popup != nullptr);
        if (!popup) return;
        const auto* list = FindView<ui::ScrollView>(popup->Root());
        CHECK(list && n < list->Content().Children().size());
        if (list && n < list->Content().Children().size()) stage->Click(*list->Content().Children()[n]);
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
    std::shared_ptr<FakeReplay> replay;
    std::unique_ptr<Panel> panel;
    std::unique_ptr<PanelStage> stage;
    std::wstring path;
    std::wstring display = L"zh-CN";  // the language Windows is displayed in, as the panel is told
    int told = 0, asked = 0;
};

}  // namespace

TEST(SettingsPanelIsTheGearAtTheBottomOfTheRail) {
    Bench b;
    CHECK(b.panel->Info().id == L"settings" && b.panel->Info().title == Str::Settings && Tr(b.panel->Info().title) == L"设置");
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

// ---- 回放缓冲时长

// The second line: the four lengths the replay panel offered, and 30 秒 without a word about it in the file.
TEST(SettingsPanelHasTheLengthOfTheReplayBuffer) {
    for (const float scale : {1.0f, 1.5f, 2.0f}) {
        Bench b;
        b.stage = std::make_unique<PanelStage>(*b.panel, b.panel->Info().least, scale);
        CHECK(Says(*b.stage->content, L"回放缓冲时长") && b.Length().Text() == L"30 秒");
        // Both lines fit the least size, the names lined up and the choices at the right edge.
        const ui::Rect panel = b.stage->content->WindowBounds(), length = b.Length().WindowBounds(), choice = b.Choice().WindowBounds();
        CHECK(length.Bottom() <= panel.Bottom() - ui::theme::kPadding + 0.5f && length.y >= choice.Bottom());
        CHECK(std::abs(length.Right() - (panel.Right() - ui::theme::kPadding)) < 0.5f && std::abs(choice.Right() - length.Right()) < 0.5f);
        std::vector<ui::Rect> names;
        for (ui::Label* l : FindViews<ui::Label>(*b.stage->content))
            if (l->Text() == L"叠层背景" || l->Text() == L"回放缓冲时长") names.push_back(l->WindowBounds());
        CHECK(names.size() == 2 && names[0].x == names[1].x && names[0].w == names[1].w && names[1].w + 12 + length.w <= panel.w);
    }
    Bench b;
    b.Open();
    CHECK(b.Lengths() == 4);
    const std::vector<std::wstring> words{L"15 秒", L"30 秒", L"1 分钟", L"2 分钟"};
    for (size_t i = 0; i < words.size(); ++i) {
        b.ChooseLength(i);
        CHECK(b.Length().Text() == words[i] && b.Length().Selected() == static_cast<int>(i));
    }
    CHECK(b.around.settings.Root()[L"replay"][L"seconds"].AsInt() == 120 && b.File().find("\"seconds\": 120") != std::string::npos);
}

// A length written into settings.json that is none of them is shown as it is, among them, until another is chosen.
TEST(SettingsPanelShowsALengthFromTheFileThatIsNoneOfTheChoices) {
    Bench b(false, R"({"replay": {"seconds": 45}})");
    b.Open();
    CHECK(b.Length().Text() == L"45 秒" && b.Length().Selected() == 2 && b.Lengths() == 5);
    CHECK(b.replay->starts.empty());  // nothing is recorded because of a look at the settings
    b.ChooseLength(0);
    CHECK(b.Length().Text() == L"15 秒" && b.Lengths() == 4);
    CHECK(b.File().find("\"seconds\": 15") != std::string::npos);
    // Beyond what the buffer can keep, it is what the buffer keeps.
    Bench most(false, R"({"replay": {"seconds": 1000}})");
    most.Open();
    CHECK(most.Length().Text() == L"5 分钟");
}

// A buffer that records follows the new length at once and keeps what it holds; one that waits for its program too.
TEST(SettingsPanelANewLengthIsFollowedByTheReplay) {
    Bench b;
    b.replay->Start({audio::CaptureSource::Kind::Program, {}, 7}, L"game", false);
    b.replay->Hold(30, [](double) { return 0.1f; });
    b.Open();
    b.ChooseLength(2);  // 1 分钟
    CHECK(b.replay->starts.size() == 2 && b.replay->stops == 0);
    const FakeReplay::Started& last = b.replay->starts.back();
    CHECK(last.seconds == 60 && last.source.pid == 7 && last.program == L"game" && !last.sameProgram);
    CHECK(b.replay->state.held == 30);
    b.ChooseLength(2);  // the same again: nothing happens
    CHECK(b.replay->starts.size() == 2);
    b.ChooseLength(0);
    CHECK(b.replay->state.seconds == 15 && b.replay->state.held == 15);
    b.replay->Wait(L"game");
    b.ChooseLength(1);
    CHECK(b.replay->state.waiting && b.replay->state.seconds == 30 && b.replay->starts.size() == 3);
    // And one that is off stays off: it reads the length when its panel starts it.
    b.replay->Stop();
    b.ChooseLength(3);
    CHECK(!b.replay->state.running && !b.replay->state.waiting && b.replay->starts.size() == 3);
    CHECK(b.around.settings.Root()[L"replay"][L"seconds"].AsInt() == 120);
}

// ---- Language / 语言

namespace {

// The third line, and the n-th of its choices: Auto, English, 中文.
ui::DropDown& LanguageLine(Bench& b) {
    return *FindViews<ui::DropDown>(*b.stage->content).back();
}
void ChooseLanguage(Bench& b, size_t n) {
    b.stage->Click(LanguageLine(b));
    b.stage->Run(0.3);
    const ui::Layer* popup = b.stage->scene.Popup();
    CHECK(popup != nullptr);
    if (!popup) return;
    const auto* list = FindView<ui::ScrollView>(popup->Root());
    CHECK(list && n < list->Content().Children().size());
    if (list && n < list->Content().Children().size()) b.stage->Click(*list->Content().Children()[n]);
    b.stage->Run(0.3);
}

}  // namespace

// Named in both languages, so that it is found in the one that is not understood; the languages in their own words.
TEST(SettingsPanelHasTheLanguageInBothLanguages) {
    for (const Language language : {Language::Chinese, Language::English}) {
        SpeakingIn speaking(language);
        Bench b;
        b.Open();
        CHECK(Says(*b.stage->content, L"Language / 语言") && FindViews<ui::DropDown>(*b.stage->content).size() == 2);
        CHECK(LanguageLine(b).Text() == (language == Language::Chinese ? L"自动" : L"Auto") && LanguageLine(b).Selected() == 0);
        b.stage->Click(LanguageLine(b));
        b.stage->Run(0.3);
        const ui::Layer* popup = b.stage->scene.Popup();
        const auto* list = popup ? FindView<ui::ScrollView>(popup->Root()) : nullptr;
        CHECK(list && list->Content().Children().size() == 3);
        b.stage->scene.ClosePopup();
        b.stage->Run(0.3);
        // English and 中文 are the same in either language.
        ChooseLanguage(b, 1);
        CHECK(LanguageLine(b).Text() == L"English");
        ChooseLanguage(b, 2);
        CHECK(LanguageLine(b).Text() == L"中文");
    }
    Bench en(false, R"({"language": "en"})");
    en.Open();
    CHECK(LanguageLine(en).Text() == L"English" && LanguageLine(en).Selected() == 1);
    Bench zh(false, R"({"language": "zh-CN"})");
    zh.Open();
    CHECK(LanguageLine(zh).Text() == L"中文" && LanguageLine(zh).Selected() == 2);
}

// A choice is written into settings.json and spoken at once: whatever can be seen is told to say it again.
TEST(SettingsPanelALanguageChosenIsSpokenAtOnce) {
    Bench b;
    int told = 0;
    b.around.services.languageChanged = [&] { ++told; };
    b.display = L"zh-CN";
    b.Open();
    ChooseLanguage(b, 1);  // English
    CHECK(CurrentLanguage() == Language::English && told == 1);
    CHECK(b.File().find("\"language\": \"en\"") != std::string::npos);
    // Auto on a computer displayed in Chinese: Chinese again.
    b.Open();
    ChooseLanguage(b, 0);
    CHECK(CurrentLanguage() == Language::Chinese && told == 2 && b.File().find("\"language\": \"auto\"") != std::string::npos);
    // 中文 is what auto said already: written down, and nothing on the screen has to change.
    b.Open();
    ChooseLanguage(b, 2);
    CHECK(CurrentLanguage() == Language::Chinese && told == 2 && b.File().find("\"language\": \"zh-CN\"") != std::string::npos);
    CHECK(LanguageLine(b).Selected() == 2);
}

// Auto on a computer displayed in English is English; and a language that this version does not know stays in the file
// until another is chosen.
TEST(SettingsPanelAutoFollowsWindowsAndAnUnknownLanguageIsKept) {
    Bench b(false, R"({"language": "fr"})");
    int told = 0;
    b.around.services.languageChanged = [&] { ++told; };
    b.display = L"en-US";
    SetLanguage(Language::English);  // as Mixbar started on this computer
    b.Open();
    CHECK(LanguageLine(b).Selected() == 0);
    ChooseLanguage(b, 0);  // the same: nothing is written
    CHECK(told == 0 && b.File().find("\"fr\"") != std::string::npos);
    b.Open();
    ChooseLanguage(b, 2);
    CHECK(CurrentLanguage() == Language::Chinese && told == 1 && b.File().find("\"zh-CN\"") != std::string::npos);
    b.Open();
    ChooseLanguage(b, 0);
    CHECK(CurrentLanguage() == Language::English && told == 2);
}

// All three lines and the question, with its line wrapped, fit the least size in either language and at any scale: the
// names lined up and whole, the choices at the right edge.
TEST(SettingsPanelEverythingFitsTheLeastSizeInBothLanguages) {
    for (const Language language : {Language::Chinese, Language::English}) {
        SpeakingIn speaking(language);
        for (const float scale : {1.0f, 1.5f, 2.0f}) {
            for (const bool asking : {false, true}) {
                Bench b(false);
                b.stage = std::make_unique<PanelStage>(*b.panel, b.panel->Info().least, scale);
                if (asking) b.Choose(Background::Blur);
                CHECK(b.Asking() == asking);
                const ui::Rect panel = b.stage->content->WindowBounds();
                const float right = panel.Right() - ui::theme::kPadding, bottom = panel.Bottom() - ui::theme::kPadding;
                const ui::Rect last = LanguageLine(b).WindowBounds();
                const bool fits = last.Bottom() <= bottom + 0.5f && std::abs(last.Right() - right) < 0.5f;
                if (!fits)
                    std::printf("    language %d, scale %.1f, asking %d: the last line ends at %.1f of %.1f\n", static_cast<int>(language), scale,
                                static_cast<int>(asking), last.Bottom(), bottom);
                CHECK(fits);
                for (ui::Button* answer : b.Answers()) CHECK(answer->WindowBounds().Right() <= right + 0.5f);
                for (ui::Label* l : FindViews<ui::Label>(*b.stage->content)) {
                    if (l->Trimmed()) std::printf("    cut short: %ls\n", l->Text().c_str());
                    CHECK(!l->Trimmed());
                }
                std::vector<ui::Rect> names;
                for (ui::Label* l : FindViews<ui::Label>(*b.stage->content))
                    if (l->Text() == Tr(Str::OverlayBackground) || l->Text() == Tr(Str::ReplayBufferLength) || l->Text() == Tr(Str::LanguageBoth))
                        names.push_back(l->WindowBounds());
                CHECK(names.size() == 3 && names[0].x == names[2].x && names[0].w == names[2].w);
                for (ui::DropDown* d : FindViews<ui::DropDown>(*b.stage->content))
                    CHECK(names.size() == 3 && d->WindowBounds().x >= names[0].Right() + 11.5f);
            }
        }
    }
}

// At the size it opens with, there is room for all of it without scrolling, the question too.
TEST(SettingsPanelOpensLargeEnoughForEverything) {
    for (const Language language : {Language::Chinese, Language::English}) {
        SpeakingIn speaking(language);
        Bench b(false);
        b.Open();
        b.Choose(Background::Blur);
        const ui::Rect panel = b.stage->content->WindowBounds();
        CHECK(b.Asking() && LanguageLine(b).WindowBounds().Bottom() <= panel.Bottom() - ui::theme::kPadding + 0.5f);
    }
}
