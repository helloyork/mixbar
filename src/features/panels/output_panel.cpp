#include "features/panels/output_panel.h"

#include <algorithm>

#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/picture.h"
#include "ui/scene.h"
#include "ui/scroll.h"

namespace mixbar {

std::wstring OutputStatus(const audio::OutputDevice& device) {
    const bool calls = (device.roles & audio::kCommunications) != 0;
    if (device.IsDefault()) return calls ? L"当前输出" : L"当前输出，通话除外";
    return calls ? L"通话使用此设备" : L"";
}

namespace {

using namespace ui;

constexpr wchar_t kSpeakers = 0xE7F5;

// Most switches are over before anybody could read that they are going on.
constexpr double kPatience = 0.25;

class DeviceRow : public ListRow {
public:
    DeviceRow() : ListRow(12) {
        SetPadding({10, 0, 12, 0});
        SetHeight(52);
        icon_ = &Add<Picture>();
        icon_->SetSize(28, 28);
        auto& words = Add<Column>();
        words.SetGrow(1);
        name_ = &words.Add<Label>(L"", TextStyle::Body);
        auto& line = words.Add<Row>(8.0f);
        status_ = &line.Add<Label>(L"", TextStyle::Caption);
        adapter_ = &line.Add<Label>(L"", TextStyle::Caption);
        adapter_->SetGrow(1);
        rotates_ = &Add<Toggle>();
        rotates_->onChange = [this](bool on) { Call(onRotates, on); };
    }
    std::function<void(bool on)> onRotates;

    void Bind(const audio::OutputDevice& d, bool rotates, bool switching) {
        icon_->SetGlyph(audio::Glyph(d.form));
        // Either part may be missing, and many drivers say the same in both.
        name_->SetText(d.name.empty() ? d.adapter : d.name);
        adapter_->SetText(d.name.empty() || d.adapter == d.name ? L"" : d.adapter);
        adapter_->SetVisible(!adapter_->Text().empty());
        status_->SetText(switching ? L"正在切换…" : OutputStatus(d));
        status_->SetVisible(!status_->Text().empty());
        status_->SetColor(switching ? theme::kText : theme::Accent().bright);
        rotates_->SetOn(rotates);
        SetCurrent(d.IsDefault());
    }

private:
    Picture* icon_;
    Label* name_;
    Label* status_;
    Label* adapter_;
    Toggle* rotates_;
};

class OutputPanel : public Panel {
public:
    OutputPanel(Services& services, std::shared_ptr<Outputs> outputs)
        : Panel(services, {.id = L"output",
                           .title = L"输出设备",
                           .glyph = kSpeakers,
                           .intent = Intent::Control,
                           .size = {360, 344},   // four devices
                           .least = {280, 242},  // two
                           .openAtFirst = true}),
          outputs_(std::move(outputs)) {}

    std::unique_ptr<View> CreateView() override {
        auto content = std::make_unique<Column>();
        head_ = &content->Add<Row>(8.0f);
        head_->SetPadding({18, 10, 20, 0});
        auto& what = head_->Add<Label>(L"选择播放声音的位置", TextStyle::Caption);
        what.SetGrow(1);
        head_->Add<Label>(L"参与轮换", TextStyle::Caption);
        list_ = &content->Add<List>();
        list_->SetGrow(1);
        list_->Content().SetPadding({8, 6, 8, 8});
        list_->Content().SetGap(2);
        nothing_ = &content->Add<Placeholder>(kSpeakers, L"没有可用的输出设备", L"连接扬声器或耳机后会出现在这里。");
        nothing_->SetGrow(1);
        foot_ = &content->Add<Column>();
        foot_->Add<Divider>();
        auto& note = foot_->Add<Label>(L"轮盘上的「输出设备」只在参与轮换的设备之间切换。", TextStyle::Caption);
        note.SetWrap(true);
        note.SetMargin({18, 9, 18, 11});

        alive_ = std::make_shared<int>(0);
        watch_ = outputs_->Watch([this](const audio::OutputList& devices) {
            devices_ = devices;
            known_ = true;
            Refresh();
        });
        return content;
    }

    void DestroyView() override {
        watch_.reset();
        alive_.reset();
        switching_ = {};
        head_ = nullptr;
        list_ = nullptr;
        nothing_ = nullptr;
        foot_ = nullptr;
    }

    void Refresh() override {
        if (!list_) return;
        const bool none = devices_.empty();
        head_->SetVisible(!none);
        list_->SetVisible(!none);
        foot_->SetVisible(!none);
        nothing_->SetVisible(none && known_);  // until then, nothing is better than a guess
        const std::vector<std::wstring> skipped = outputs_->Skipped();
        list_->Sync<DeviceRow>(devices_, [](const audio::OutputDevice& d) { return d.id; },
                               [&](DeviceRow& row, const audio::OutputDevice& d) {
                                   row.Bind(d, std::find(skipped.begin(), skipped.end(), d.id) == skipped.end(),
                                            switching_.late && switching_.id == d.id);
                                   row.onClick = [this, d] { Choose(d); };
                                   row.onRotates = [this, id = d.id](bool on) { outputs_->SetSkipped(id, !on); };
                               });
    }

private:
    void Choose(const audio::OutputDevice& device) {
        OutputChoice choice;
        choice.Pick(device);
        switching_ = {device.id, ++switches_, false};
        const auto mine = [this, turn = switches_, alive = std::weak_ptr<int>(alive_)] {
            return !alive.expired() && switching_.turn == turn;
        };
        outputs_->Switch(std::move(choice), services_.shell.Foreground(), [this, mine] {
            if (!mine()) return;
            switching_ = {};
            Refresh();
        });
        if (Scene* scene = list_->GetScene())
            scene->After(kPatience, [this, mine] {
                if (!mine()) return;
                switching_.late = true;
                Refresh();
            });
    }

    const std::shared_ptr<Outputs> outputs_;

    // What was last known stays from one view to the next, and is corrected a moment after it is shown.
    audio::OutputList devices_;
    bool known_ = false;

    // Only with a view.
    struct Switching {
        std::wstring id;  // the device that was clicked last, until that is done
        int turn = 0;
        bool late = false;  // it takes long enough to say so
    } switching_;
    int switches_ = 0;
    Row* head_ = nullptr;
    List* list_ = nullptr;
    Placeholder* nothing_ = nullptr;
    Column* foot_ = nullptr;
    std::shared_ptr<int> alive_;
    std::shared_ptr<void> watch_;
};

}  // namespace

std::unique_ptr<Panel> MakeOutputPanel(Services& services, std::shared_ptr<Outputs> outputs) {
    return std::make_unique<OutputPanel>(services, std::move(outputs));
}

}  // namespace mixbar
