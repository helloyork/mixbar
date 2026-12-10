#include "features/panels/settings_panel.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "core/gpu.h"
#include "core/log.h"
#include "features/panels/replay_panel.h"
#include "features/panels/time_words.h"
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/scroll.h"

namespace mixbar {

namespace {

using namespace ui;
using overlay::Background;

constexpr wchar_t kGear = 0xE713;  // Settings

constexpr wchar_t kBackgroundName[] = L"叠层背景", kLengthName[] = L"回放缓冲时长";

// The names line up: as wide as the longest of them.
float NameWidth() {
    float widest = 0;
    for (const wchar_t* name : {kBackgroundName, kLengthName}) {
        Label label(name);
        widest = std::max(widest, std::ceil(label.Measure({kUnbounded, kUnbounded}).w));
    }
    return widest;
}

// A line: the name on the left, in grey, and what is chosen on the right.
template <class Choosing>
Choosing& AddLine(Column& lines, const wchar_t* text, float names) {
    auto& line = lines.Add<Row>(12.0f);
    line.SetHeight(theme::kControlHeight);
    auto& name = line.Add<Label>(text);
    name.SetColor(theme::kTextDim);
    name.SetWidth(names);
    line.Add<Spacer>();
    return line.Add<Choosing>();
}

// Asks DXGI, and says in the log what it found. A few milliseconds, once for each time 模糊 is chosen.
bool AskDxgi() {
    LARGE_INTEGER from, to, frequency;
    QueryPerformanceCounter(&from);
    const std::vector<gpu::Adapter> adapters = gpu::ListAdapters();
    QueryPerformanceCounter(&to);
    QueryPerformanceFrequency(&frequency);
    std::wstring list;
    for (const gpu::Adapter& a : adapters) list += (list.empty() ? L"" : L"; ") + gpu::Describe(a);
    const bool discrete = gpu::HasDiscrete(adapters);
    Log(L"gpu: %ls; %ls a discrete one (%.1f ms)", list.empty() ? L"DXGI lists nothing" : list.c_str(), discrete ? L"there is" : L"there is not",
        (to.QuadPart - from.QuadPart) * 1000.0 / frequency.QuadPart);
    return discrete;
}

class SettingsPanel : public Panel {
public:
    SettingsPanel(Services& services, overlay::BackgroundChoice& background, std::shared_ptr<Replay> replay,
                  std::function<bool()> hasDiscreteGpu)
        : Panel(services, {.id = L"settings",
                           .title = L"设置",
                           .glyph = kGear,
                           .intent = Intent::Settings,
                           .size = {380, 240},    // a few lines, for when there are more
                           .least = {280, 196}}),  // the question, with its line wrapped
          background_(background),
          replay_(std::move(replay)),
          hasDiscreteGpu_(hasDiscreteGpu ? std::move(hasDiscreteGpu) : std::function<bool()>(AskDxgi)) {
        background_.Set(overlay::ReadBackground(services.settings.Root()));
    }

    std::unique_ptr<View> CreateView() override {
        auto scroll = std::make_unique<ScrollView>();
        Column& lines = scroll->Content();
        lines.SetPadding({theme::kPadding, 0, theme::kPadding, theme::kPadding});
        lines.SetGap(theme::kGap);
        const float names = NameWidth();

        choice_ = &AddLine<Segmented>(lines, kBackgroundName, names);
        choice_->SetChoices({{L"变暗"}, {L"模糊"}});
        choice_->onSelect = [this](int selected) { Choose(selected == 1 ? Background::Blur : Background::Dim); };

        // Asked in the line itself, under it, only while it is asked.
        question_ = &lines.Add<Column>(theme::kGap);
        auto& why = question_->Add<Label>(L"未检测到独立显卡　模糊背景在叠层显示期间持续占用显卡");
        why.SetWrap(true);
        auto& answers = question_->Add<Row>(theme::kGap);
        auto& yes = answers.Add<Button>(L"使用模糊", Button::Kind::Main);
        yes.SetGrow(1);
        yes.onClick = [this] { Take(Background::Blur); };
        auto& no = answers.Add<Button>(L"取消");
        no.SetHeight(theme::kMainHeight);  // beside the other, as high as it
        no.onClick = [this] {
            asking_ = false;
            Refresh();
        };

        length_ = &AddLine<DropDown>(lines, kLengthName, names);
        length_->onSelect = [this](int selected) { ChooseLength(lengths_[static_cast<size_t>(selected)]); };
        lengths_.clear();
        return scroll;
    }

    void DestroyView() override {
        // A question that was not answered was not asked: the next time, the line shows what is chosen.
        asking_ = false;
        choice_ = nullptr;
        question_ = nullptr;
        length_ = nullptr;
    }

    void Refresh() override {
        if (!choice_) return;
        choice_->SetSelected(asking_ || background_.Get() == Background::Blur ? 1 : 0);
        question_->SetVisible(asking_);
        ShowLength();
    }

private:
    // What the buffer keeps, also when settings.json says something none of the choices is: that is one of them then.
    void ShowLength() {
        const int now = static_cast<int>(std::lround(ReplaySeconds(services_.settings)));
        if (std::vector<int> lengths = ReplayLengths(now); lengths != lengths_) {
            lengths_ = std::move(lengths);
            std::vector<Choice> choices;
            for (int s : lengths_) choices.push_back({LastedSoFar(s * 1000.0)});
            length_->SetChoices(std::move(choices));
        }
        length_->SetSelected(static_cast<int>(std::ranges::find(lengths_, now) - lengths_.begin()));
    }

    void ChooseLength(int seconds) {
        if (seconds != static_cast<int>(std::lround(ReplaySeconds(services_.settings)))) {
            SetReplayLength(services_.settings, *replay_, seconds);
            Log(L"settings: the replay buffer keeps %d s", seconds);
        }
        Refresh();
    }

    void Choose(Background background) {
        asking_ = false;
        // DXGI is asked only about a background that needs the GPU.
        if (background != background_.Get() && overlay::LookOf(background).busiesGpu &&
            overlay::AskBeforeChoosing(background, hasDiscreteGpu_())) {
            asking_ = true;
            return Refresh();
        }
        Take(background);
    }

    void Take(Background background) {
        asking_ = false;
        if (background != background_.Get()) {
            background_.Set(background);
            overlay::WriteBackground(services_.settings.Section(L"overlay"), background);
            services_.settings.SaveSoon();
            Log(L"settings: the overlay's background is %ls", overlay::NameOf(background));
        }
        Refresh();
    }

    overlay::BackgroundChoice& background_;
    const std::shared_ptr<Replay> replay_;
    const std::function<bool()> hasDiscreteGpu_;

    // Only with a view.
    bool asking_ = false;  // whether 模糊 may keep the GPU busy
    Segmented* choice_ = nullptr;
    Column* question_ = nullptr;
    DropDown* length_ = nullptr;
    std::vector<int> lengths_;  // what length_ offers, in seconds
};

}  // namespace

std::unique_ptr<Panel> MakeSettingsPanel(Services& services, overlay::BackgroundChoice& background, std::shared_ptr<Replay> replay,
                                         std::function<bool()> hasDiscreteGpu) {
    return std::make_unique<SettingsPanel>(services, background, std::move(replay), std::move(hasDiscreteGpu));
}

}  // namespace mixbar
