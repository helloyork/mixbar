#include "features/panels/settings_panel.h"

#include <windows.h>

#include <string>
#include <utility>

#include "core/gpu.h"
#include "core/log.h"
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/scroll.h"

namespace mixbar {

namespace {

using namespace ui;
using overlay::Background;

constexpr wchar_t kGear = 0xE713;  // Settings

// The names line up: as wide as the longest of them.
constexpr float kName = 72;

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
    SettingsPanel(Services& services, overlay::BackgroundChoice& background, std::function<bool()> hasDiscreteGpu)
        : Panel(services, {.id = L"settings",
                           .title = L"设置",
                           .glyph = kGear,
                           .intent = Intent::Settings,
                           .size = {380, 240},    // a few lines, for when there are more
                           .least = {280, 196}}),  // the question, with its line wrapped
          background_(background),
          hasDiscreteGpu_(hasDiscreteGpu ? std::move(hasDiscreteGpu) : std::function<bool()>(AskDxgi)) {
        background_.Set(overlay::ReadBackground(services.settings.Root()));
    }

    std::unique_ptr<View> CreateView() override {
        auto scroll = std::make_unique<ScrollView>();
        Column& lines = scroll->Content();
        lines.SetPadding({theme::kPadding, 0, theme::kPadding, theme::kPadding});
        lines.SetGap(theme::kGap);

        auto& line = lines.Add<Row>(12.0f);
        line.SetHeight(theme::kControlHeight);
        auto& name = line.Add<Label>(L"叠层背景");
        name.SetColor(theme::kTextDim);
        name.SetWidth(kName);
        line.Add<Spacer>();
        choice_ = &line.Add<Segmented>(std::vector<Choice>{{L"变暗"}, {L"模糊"}});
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
        return scroll;
    }

    void DestroyView() override {
        // A question that was not answered was not asked: the next time, the line shows what is chosen.
        asking_ = false;
        choice_ = nullptr;
        question_ = nullptr;
    }

    void Refresh() override {
        if (!choice_) return;
        choice_->SetSelected(asking_ || background_.Get() == Background::Blur ? 1 : 0);
        question_->SetVisible(asking_);
    }

private:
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
    const std::function<bool()> hasDiscreteGpu_;

    // Only with a view.
    bool asking_ = false;  // whether 模糊 may keep the GPU busy
    Segmented* choice_ = nullptr;
    Column* question_ = nullptr;
};

}  // namespace

std::unique_ptr<Panel> MakeSettingsPanel(Services& services, overlay::BackgroundChoice& background, std::function<bool()> hasDiscreteGpu) {
    return std::make_unique<SettingsPanel>(services, background, std::move(hasDiscreteGpu));
}

}  // namespace mixbar
