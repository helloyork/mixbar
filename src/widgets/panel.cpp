#include "widgets/panel.h"

#include <string>
#include <vector>

#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/scroll.h"

namespace mixbar::widgets {

namespace {

using namespace ui;

constexpr wchar_t kPin = 0xE718, kAdd = 0xE710, kRemove = 0xE74D;

class WidgetRow : public ListRow {
public:
    WidgetRow() : ListRow(12) {
        SetPadding({12, 0, 8, 0});
        SetHeight(48);
        glyph_ = &Add<Icon>(L'\0', theme::kIcon, theme::kText);
        auto& words = Add<Column>();
        words.SetGrow(1);
        name_ = &words.Add<Label>(L"", TextStyle::Body);
        about_ = &words.Add<Label>(L"", TextStyle::Caption);
        bring_ = &Add<Button>(L"移到这里");
        bring_->onClick = [this] { Call(onBring); };
        Add<IconButton>(kRemove).onClick = [this] { Call(onRemove); };
    }
    std::function<void()> onBring, onRemove;

    void Bind(const Host::Entry& entry, bool shown) {
        glyph_->SetGlyph(entry.type->Info().glyph);
        name_->SetText(entry.type->Info().name);
        const bool elsewhere = shown && !entry.here;
        about_->SetText(elsewhere ? L"在另一个显示器上" : entry.summary);
        about_->SetVisible(!about_->Text().empty());
        bring_->SetVisible(elsewhere);
        SetCurrent(entry.selected);
    }

private:
    Icon* glyph_;
    Label* name_;
    Label* about_;
    Button* bring_;
};

class WidgetsPanel : public Panel {
public:
    WidgetsPanel(Services& services, Host& host)
        : Panel(services, {.id = kPanelId,
                           .title = L"挂件",
                           .glyph = kPin,
                           .intent = Intent::Watch,
                           .size = {320, 340},
                           .least = {280, 240}}),
          host_(host) {}

    std::unique_ptr<View> CreateView() override {
        auto content = std::make_unique<Column>();
        head_ = &content->Add<Row>(12.0f);
        head_->SetPadding({20, 12, 20, 6});
        head_->Add<Label>(L"显示挂件").SetGrow(1);
        shown_ = &head_->Add<Toggle>(host_.Shown());
        shown_->onChange = [this](bool on) { host_.SetShown(on); };

        list_ = &content->Add<List>();
        list_->SetGrow(1);
        list_->Content().SetPadding({8, 2, 8, 8});
        list_->Content().SetGap(2);
        nothing_ = &content->Add<Placeholder>(kPin, L"还没有挂件", L"挂件一直显示在其他窗口上面，不影响鼠标操作。");
        nothing_->SetGrow(1);

        content->Add<Divider>();
        auto& foot = content->Add<Column>(8.0f);
        foot.SetPadding({theme::kPadding, 10, theme::kPadding, 12});
        note_ = &foot.Add<Label>(L"", TextStyle::Caption);
        note_->SetWrap(true);
        for (const auto& type : host_.Types().All())
            foot.Add<Button>(L"添加" + type->Info().name, Button::Kind::Primary, kAdd).onClick = [this, &type = *type] { host_.Add(type); };

        host_.onChanged = [this] { Refresh(); };
        return content;
    }

    void DestroyView() override {
        host_.onChanged = nullptr;
        head_ = nullptr;
        shown_ = nullptr;
        list_ = nullptr;
        nothing_ = nullptr;
        note_ = nullptr;
    }

    void Refresh() override {
        // As the overlay goes, the widgets leave it first. What is said about them stays as it is while it fades.
        if (!host_.OnOverlay()) return;
        const bool shown = host_.Shown();
        const std::vector<Host::Entry> entries = host_.Entries();
        head_->SetVisible(!entries.empty());
        list_->SetVisible(!entries.empty());
        nothing_->SetVisible(entries.empty());
        note_->SetVisible(!entries.empty());
        note_->SetText(shown ? L"拖动可以移动，拖边缘改变大小，点击打开设置。" : L"隐藏时挂件不运行，显示后才能移动和设置。");
        shown_->SetOn(shown);
        list_->Sync<WidgetRow>(entries, [](const Host::Entry& e) { return std::to_wstring(e.id); },
                               [&](WidgetRow& row, const Host::Entry& e) {
                                   row.Bind(e, shown);
                                   row.onClick = nullptr;
                                   if (shown && e.here) row.onClick = [this, id = e.id, selected = e.selected] { host_.Select(selected ? 0 : id); };
                                   row.onBring = [this, id = e.id] { host_.BringHere(id); };
                                   row.onRemove = [this, id = e.id] { host_.Remove(id); };
                               });
    }

private:
    Host& host_;
    Row* head_ = nullptr;
    Toggle* shown_ = nullptr;
    List* list_ = nullptr;
    Placeholder* nothing_ = nullptr;
    Label* note_ = nullptr;
};

}  // namespace

std::unique_ptr<Panel> MakeWidgetsPanel(Services& services, Host& host) {
    return std::make_unique<WidgetsPanel>(services, host);
}

}  // namespace mixbar::widgets
