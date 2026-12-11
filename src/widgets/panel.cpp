#include "widgets/panel.h"

#include <d2d1_1.h>
#include <wrl/client.h>

#include <string>
#include <vector>

#include "ui/canvas.h"
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/scroll.h"

namespace mixbar::widgets {

namespace {

using namespace ui;

constexpr wchar_t kPin = 0xE718, kAdd = 0xE710, kMonitor = 0xE7F4;
constexpr float kTileWidth = 150, kTileHeight = 84;

// One widget: what it looks like, and whose sound it shows.
class WidgetTile : public Tile {
public:
    WidgetTile() {
        look_ = &Add<WidgetBody>();
        about_ = &Add<Label>(L"", TextStyle::Caption);
        bring_ = &Add<IconButton>(kMonitor);
        bring_->SetQuiet(true);
        bring_->SetTip(Tr(Str::MoveToThisDisplay));
        bring_->onClick = [this] { Call(onBring); };
    }
    std::function<void()> onBring;

    void Bind(const Host::Entry& entry, bool shown) {
        if (!miniature_) {
            auto miniature = entry.type->CreateMiniature();
            miniature_ = miniature.get();
            look_->SetContent(std::move(miniature));
        }
        miniature_->Show(entry.settings);
        about_->SetText(entry.summary);
        SetMark(entry.selected ? Mark::Selected : Mark::None);
        // On another monitor: faint, with a monitor on it that brings it here.
        const bool elsewhere = shown && !entry.here;
        SetFaint(elsewhere);
        look_->SetOpacity(elsewhere ? 0.45f : 1);
        bring_->SetVisible(elsewhere);
        // While they are hidden there is nothing on the screen that could be set up.
        SetEnabled(shown);
    }

protected:
    void OnLayout() override {
        constexpr float kSide = 10, kTop = 10, kLook = 46, kButton = 28;
        const Size size = GetSize();
        const float line = LineHeight(TextStyle::Caption), end = bring_->Visible() ? size.w - 4 - kButton : size.w - kSide;
        look_->Arrange({kSide, kTop, size.w - 2 * kSide, kLook});
        about_->Arrange({kSide, size.h - 7 - line, end - kSide, line});
        bring_->Arrange({end, size.h - 1 - kButton, kButton, kButton});
        SetTip(about_->Measure({kUnbounded, line}).w > end - kSide ? about_->Text() : L"");
    }
    void OnLook() override { about_->SetColor(InkDim()); }
    // One that cannot be clicked does not look as if it could.
    void OnHoverChanged() override {
        if (onClick || !Hovered()) Tile::OnHoverChanged();
    }
    void OnPress(const PointerEvent& e) override {
        if (onClick) Tile::OnPress(e);
    }

private:
    WidgetBody* look_;
    Miniature* miniature_ = nullptr;
    Label* about_;
    IconButton* bring_;
};

// The place among the tiles where the next one will be.
class AddTile : public Pressable {
protected:
    void Paint(Canvas& canvas) override {
        const Rect r = LocalBounds();
        canvas.Fill(r, theme::kRadiusControl, Surface(White(0), theme::kRowHover, theme::kPress));
        const float line = canvas.Hairline(), radius = theme::kRadiusControl - line / 2, dashes[] = {4 / line, 4 / line};
        const Rect path = r.Inset(line / 2);
        Microsoft::WRL::ComPtr<ID2D1Factory> factory;
        Microsoft::WRL::ComPtr<ID2D1StrokeStyle> dashed;
        canvas.D2D()->GetFactory(&factory);
        auto style = D2D1::StrokeStyleProperties();
        style.dashStyle = D2D1_DASH_STYLE_CUSTOM;
        factory->CreateStrokeStyle(style, dashes, 2, &dashed);
        if (ID2D1SolidColorBrush* brush = canvas.Brush(Mix(White(0.28f), White(0.5f), Light())))
            canvas.D2D()->DrawRoundedRectangle({{path.x, path.y, path.Right(), path.Bottom()}, radius, radius}, brush, line, dashed.Get());
        const Color ink = Mix(theme::kTextDim, theme::kText, Light());
        canvas.Glyph(kAdd, r, 24, Down() ? ink.Alpha(ink.a * 0.7f) : ink);
    }
};

class WidgetsPanel : public Panel {
public:
    WidgetsPanel(Services& services, Host& host)
        : Panel(services, {.id = kPanelId,
                           .title = Str::Widgets,
                           .glyph = kPin,
                           .intent = Intent::Watch,
                           .size = {340, 231},
                           .least = {180, 139}}),
          host_(host) {}

    std::unique_ptr<View> CreateView() override {
        auto tiles = std::make_unique<TileList>(kTileWidth, kTileHeight);
        tiles_ = tiles.get();
        tiles_->Content().SetPadding({theme::kPadding, 0, theme::kPadding, theme::kPadding});
        // There is one type. With more of them this will have to ask which.
        const WidgetType& type = *host_.Types().All().front();
        auto& add = tiles_->Tiles().Add<AddTile>();
        add.SetTip(Tr(type.Info().adding));
        add.onClick = [this, &type] { host_.Add(type); };
        host_.onChanged = [this] { Refresh(); };
        return tiles;
    }

    std::unique_ptr<View> CreateBar() override {
        auto shown = std::make_unique<Toggle>(host_.Shown());
        shown_ = shown.get();
        shown_->SetTip(Tr(Str::ShowWidgets));
        shown_->onChange = [this](bool on) { host_.SetShown(on); };
        return shown;
    }

    void DestroyView() override {
        host_.onChanged = nullptr;
        tiles_ = nullptr;
        shown_ = nullptr;
    }

    void Refresh() override {
        // As the overlay goes, the widgets leave it first. What is said about them stays as it is while it fades.
        if (!host_.OnOverlay()) return;
        const bool shown = host_.Shown();
        const std::vector<Host::Entry> entries = host_.Entries();
        shown_->SetVisible(!entries.empty());
        shown_->SetOn(shown);
        tiles_->Sync<WidgetTile>(entries, [](const Host::Entry& e) { return std::to_wstring(e.id); },
                                 [&](WidgetTile& tile, const Host::Entry& e) {
                                     tile.Bind(e, shown);
                                     tile.onClick = nullptr;
                                     if (shown && e.here) tile.onClick = [this, id = e.id, selected = e.selected] { host_.Select(selected ? 0 : id); };
                                     tile.onBring = [this, id = e.id] { host_.BringHere(id); };
                                 });
    }

private:
    Host& host_;
    TileList* tiles_ = nullptr;
    Toggle* shown_ = nullptr;
};

}  // namespace

std::unique_ptr<Panel> MakeWidgetsPanel(Services& services, Host& host) {
    return std::make_unique<WidgetsPanel>(services, host);
}

}  // namespace mixbar::widgets
