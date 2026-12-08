#include "overlay/desk.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/log.h"
#include "overlay/rail.h"
#include "ui/controls.h"

namespace mixbar::overlay {

namespace {

using ui::KeepRemoved;
using ui::Layer;
using ui::PanelFrame;
namespace theme = ui::theme;

constexpr ui::Color kDim = ui::Black(0.45f);

}  // namespace

Desk::Desk(ui::Scene& scene, Store& state, const Panels& panels)
    : scene_(scene), state_(state), panels_(panels), dragger_(scene) {
    for (const auto& panel : panels.All()) {
        items_.push_back(std::make_unique<Item>());
        items_.back()->panel = panel.get();
    }
    scene_.onPress = [this](Layer* layer) {
        for (Item* item : order_)
            if (layer && item->layer == layer && item != order_.back()) {
                Raise(*item);
                return Save();
            }
    };
    scene_.onClickAway = [this] {
        if (!guests_ || !guests_->Dismiss()) ui::Call(onClickAway);
    };
}

Desk::~Desk() {
    StopPanels();
    scene_.onPress = nullptr;
    scene_.onClickAway = nullptr;
}

Desk::Item& Desk::ItemFor(const Panel& panel) {
    for (auto& item : items_)
        if (item->panel == &panel) return *item;
    return *items_.front();  // cannot be: every panel has one
}

bool Desk::IsOpen(const Panel& panel) const {
    return std::any_of(order_.begin(), order_.end(), [&](const Item* item) { return item->panel == &panel; });
}

// ---- the features

void Desk::StartPanels() {
    const auto start = [this](Item& item) {
        if (item.open) return;
        item.open = true;
        order_.push_back(&item);
        Log(L"panel %ls starts; it was open", item.panel->Info().id.c_str());
        item.panel->Start();
    };
    const auto open = LoadOpen(state_.Section(L"overlay"));
    if (!open) {
        for (auto& item : items_)
            if (item->panel->Info().openAtFirst) start(*item);
        return;
    }
    for (const std::wstring& id : *open) {
        if (const Panel* panel = panels_.Find(id)) start(ItemFor(*panel));
        else strangers_.push_back(id);
    }
}

void Desk::StopPanels() {
    if (shown_) Leave(0);
    Clear();
    for (Item* item : std::exchange(order_, {})) {
        item->open = false;
        Log(L"panel %ls stops; it stays open", item->panel->Info().id.c_str());
        item->panel->Stop();
    }
}

// ---- what is remembered

void Desk::SaveOpen() {
    std::vector<std::wstring> open = strangers_;
    for (const auto& item : items_)
        if (item->open) open.push_back(item->panel->Info().id);
    overlay::SaveOpen(state_.Section(L"overlay"), open);
    state_.SaveSoon();
}

void Desk::Save() {
    if (!shown_) return;
    std::vector<Placed> places;
    for (const Item* item : order_) places.push_back({item->panel->Info().id, item->place, item->collapsed});
    SavePlaces(state_.Section(L"overlay"), screen_, places);
    state_.SaveSoon();
}

// Where every panel is on this screen, and in which order.
void Desk::Load(const Screen& screen) {
    screen_ = screen;
    room_ = RoomOn(screen.InDips());
    for (auto& item : items_) item->placed = item->collapsed = false;
    std::vector<Item*> order;
    for (const Placed& p : LoadPlaces(state_.Section(L"overlay"), screen)) {
        const Panel* panel = panels_.Find(p.id);
        if (!panel) continue;
        Item& item = ItemFor(*panel);
        item.placed = true;
        item.place = p.bounds;
        item.collapsed = p.collapsed;
        if (item.open) order.push_back(&item);
    }
    for (Item* item : std::exchange(order_, {}))
        if (std::find(order.begin(), order.end(), item) == order.end()) order.push_back(item);
    order_ = std::move(order);
    for (Item* item : order_)
        if (!item->placed) FindPlaceFor(*item);
}

// ---- where a panel is

// Where a panel is seen. Its place is what the user chose; when the screen has not enough room there, because the
// panel was unfolded at the bottom or comes from a larger screen, it is seen as near as it fits, and the place stays.
Rect Desk::BoundsOf(const Item& item) const {
    const ui::Size least = item.panel->Info().least;
    Rect r = item.place;
    r.w = std::max(r.w, least.w);
    r.h = item.collapsed ? PanelFrame::kTitleHeight : std::max(r.h, least.h);
    return SnapToPixel(Fit(r, room_), screen_.Scale());
}

std::vector<Rect> Desk::Others(const Item& item) const {
    std::vector<Rect> others;
    for (const Item* other : order_)
        if (other != &item && other->placed) others.push_back(BoundsOf(*other));
    return others;
}

void Desk::FindPlaceFor(Item& item) {
    item.place = FindPlace(item.panel->Info().size, Others(item), room_);
    item.placed = true;
}

// ---- coming and going

void Desk::FadeIn(Layer& layer, float from) {
    layer.FadeTo(from, 0);
    layer.FadeTo(1, theme::Seconds(theme::kOpen));
}

void Desk::Show(const Screen& screen, POINT origin) {
    KeepRemoved keep;
    // Called back while it was still fading, it goes on from there.
    const auto& old = scene_.Layers();
    const float seen = old.empty() ? 0 : old.front()->Opacity().At(scene_.Now());
    Clear();
    Load(screen);
    shown_ = true;

    dim_ = &scene_.AddLayer();
    dim_->SetFill(kDim);
    FadeIn(*dim_, seen);
    if (guests_) guests_->Come(scene_, screen, origin);
    if (!items_.empty()) {
        railLayer_ = &scene_.AddLayer();
        rail_ = &railLayer_->SetRoot<Rail>(panels_);
        railLayer_->SetOutset(rail_->GetShadow().Extent());
        rail_->onClick = [this](Panel& panel) { Toggle(panel); };
        for (const auto& item : items_) rail_->SetOpen(*item->panel, item->open);
        FadeIn(*railLayer_, seen);
    }
    for (Item* item : order_) {
        Build(*item);
        FadeIn(*item->layer, seen);
    }
    Arrange();
}

void Desk::MoveTo(const Screen& screen, POINT origin) {
    if (!shown_) return;
    KeepRemoved keep;
    BreakOff();
    std::vector<std::pair<Item*, bool>> before;
    for (Item* item : order_) before.push_back({item, item->collapsed});
    Load(screen);
    for (auto& [item, collapsed] : before) {
        const bool now = std::exchange(item->collapsed, collapsed);
        if (now != collapsed) SetCollapsed(*item, now, 0);
    }
    for (Item* item : order_) scene_.BringToFront(*item->layer);
    Arrange();
    if (guests_) guests_->Move(screen, origin);
}

// Everything to where it belongs on this screen, at once.
void Desk::Arrange() {
    const ui::Size screen = screen_.InDips();
    dim_->SetBounds({0, 0, screen.w, screen.h});
    if (railLayer_) {
        const float height = std::min(railLayer_->Measure({kRailWidth, ui::kUnbounded}).h, screen.h - 2 * kMargin);
        railLayer_->SetBounds({kMargin, (screen.h - height) / 2, kRailWidth, height});
    }
    for (Item* item : order_) item->frame->GlideTo(BoundsOf(*item), 0);
    ShowHint();
}

void Desk::Leave(float seconds) {
    if (!shown_) return;
    KeepRemoved keep;
    BreakOff();
    scene_.ClosePopup();
    if (guests_) guests_->Go();
    for (Item* item : order_) {
        DestroyView(*item);
        item->layer = nullptr;
        item->frame = nullptr;
    }
    for (const auto& layer : scene_.Layers()) layer->FadeTo(0, seconds);
    dim_ = railLayer_ = hint_ = nullptr;
    rail_ = nullptr;
    shown_ = false;
}

void Desk::Clear() {
    if (shown_) return;
    KeepRemoved keep;
    while (!scene_.Layers().empty()) scene_.RemoveLayer(*scene_.Layers().back());
}

void Desk::ShowHint() {
    const bool wanted = order_.empty();
    if (hint_ && !wanted) {
        scene_.RemoveLayer(*std::exchange(hint_, nullptr));
        return;
    }
    if (!wanted) return;
    if (!hint_) {
        // On a card: what is behind the overlay may be white.
        hint_ = &scene_.AddLayer();
        auto& card = hint_->SetRoot<ui::Card>();
        hint_->SetOutset(card.GetShadow().Extent());
        card.SetPadding({24, 16, 24, 18});
        card.SetGap(4);
        auto& title = card.Add<ui::Label>(items_.empty() ? L"还没有可以打开的面板" : L"没有打开的面板", ui::TextStyle::Title);
        title.SetTextAlign(ui::TextAlign::Center);
        auto& how = card.Add<ui::Label>(items_.empty() ? L"按 Esc 或点空白处收起" : L"点左边的图标打开；按 Esc 或点空白处收起", ui::TextStyle::Body);
        how.SetColor(theme::kTextDim);
        how.SetTextAlign(ui::TextAlign::Center);
        FadeIn(*hint_);
    }
    const ui::Size screen = screen_.InDips(), size = hint_->Measure({screen.w, screen.h});
    hint_->SetBounds({(screen.w - size.w) / 2, (screen.h - size.h) / 2, std::ceil(size.w), size.h});
}

// ---- one panel

void Desk::Build(Item& item) {
    const PanelInfo& info = item.panel->Info();
    item.layer = &scene_.AddLayer();
    item.frame = &item.layer->SetRoot<PanelFrame>(info.title, info.glyph);
    item.frame->SetCollapsed(item.collapsed);
    item.frame->onGrab = [this, &item](unsigned sides, Point pointer) { Grab(item, sides, pointer); };
    item.frame->onDrag = [this, &item](Point pointer) {
        if (dragger_.Holds(item.layer)) dragger_.To(pointer);
    };
    item.frame->onDrop = [this, &item] {
        if (dragger_.Holds(item.layer)) Drop(item);
    };
    item.frame->onCollapse = [this, &item] { SetCollapsed(item, !item.collapsed, theme::Seconds(theme::kMove)), Save(); };
    item.frame->onClose = [this, &item] { Close(*item.panel); };
    item.layer->SetBounds(BoundsOf(item));
    if (!item.collapsed) CreateView(item);
    FadeIn(*item.layer);
}

void Desk::CreateView(Item& item) {
    item.frame->SetContent(item.panel->CreateView());
    item.viewed = true;
    item.panel->Refresh();
    RefreshLater(item);
}

void Desk::DestroyView(Item& item) {
    if (!std::exchange(item.viewed, false)) return;
    scene_.Cancel(std::exchange(item.refresh, 0));
    item.frame->RetireContent();
    item.panel->DestroyView();
}

void Desk::RefreshLater(Item& item) {
    const float seconds = item.panel->Info().refresh;
    if (seconds <= 0 || !item.viewed) return;
    item.refresh = scene_.After(seconds, [this, &item] {
        item.refresh = 0;
        item.panel->Refresh();
        if (!item.refresh) RefreshLater(item);  // unless it closed and opened itself
    });
}

void Desk::Raise(Item& item) {
    const auto it = std::find(order_.begin(), order_.end(), &item);
    if (it == order_.end()) return;
    std::rotate(it, it + 1, order_.end());
    if (item.layer) scene_.BringToFront(*item.layer);
}

void Desk::SetCollapsed(Item& item, bool collapsed, float seconds) {
    if (collapsed == item.collapsed) return;
    item.collapsed = collapsed;
    if (!item.layer) return;
    if (dragger_.Holds(item.layer)) dragger_.End();
    if (collapsed) {
        scene_.ClosePopup();
        DestroyView(item);
    } else {
        CreateView(item);
    }
    item.frame->SetCollapsed(collapsed);
    item.frame->GlideTo(BoundsOf(item), seconds);
}

void Desk::Open(Panel& panel) {
    KeepRemoved keep;
    Item& item = ItemFor(panel);
    const bool fresh = !item.open;
    if (fresh) {
        item.open = true;
        order_.push_back(&item);
        Log(L"panel %ls starts", panel.Info().id.c_str());
        panel.Start();
        SaveOpen();
    }
    if (shown_ && fresh) {
        item.collapsed = false;
        if (!item.placed) FindPlaceFor(item);
        // Each panel that is opened alone gets the same first place, so two of them may meet there later.
        else if (const std::vector<Rect> others = Others(item); RightOnTop(BoundsOf(item), others))
            item.place = FindPlace({item.place.w, item.place.h}, others, room_);
        Build(item);
        item.layer->SetScaleOrigin({item.layer->Bounds().w / 2, item.layer->Bounds().h / 2});
        item.layer->ScaleTo(0.97f, 0);
        item.layer->ScaleTo(1, theme::Seconds(theme::kOpen));
        rail_->SetOpen(panel, true);
        ShowHint();
    }
    if (!fresh) {
        Raise(item);
        SetCollapsed(item, false, theme::Seconds(theme::kMove));
    }
    Save();
}

void Desk::Close(Panel& panel) {
    KeepRemoved keep;
    Item& item = ItemFor(panel);
    if (!item.open) return;
    Save();  // where it was, for the next time it is opened
    if (dragger_.Holds(item.layer)) dragger_.End();
    std::erase(order_, &item);
    if (Layer* layer = std::exchange(item.layer, nullptr)) {
        scene_.ClosePopup();
        DestroyView(item);
        item.frame = nullptr;
        // Only its picture is left, and that fades.
        const float seconds = theme::Seconds(theme::kClose);
        layer->FadeTo(0, seconds);
        scene_.After(seconds, [&scene = scene_, id = layer->Id()] {
            for (const auto& l : scene.Layers())
                if (l->Id() == id) return scene.RemoveLayer(*l);
        });
        rail_->SetOpen(panel, false);
        ShowHint();
    }
    item.open = false;
    Log(L"panel %ls stops", panel.Info().id.c_str());
    panel.Stop();
    SaveOpen();
}

void Desk::Toggle(Panel& panel) {
    const Item& item = ItemFor(panel);
    if (!item.open || item.collapsed) return Open(panel);
    const Rect bounds = BoundsOf(item);
    const auto me = std::find(order_.begin(), order_.end(), &item);
    const bool covered = std::any_of(me + 1, order_.end(), [&](const Item* o) { return !Intersect(BoundsOf(*o), bounds).Empty(); });
    if (covered) Open(panel);
    else Close(panel);
}

bool Desk::Escape() {
    KeepRemoved keep;
    if (scene_.Popup()) {
        scene_.ClosePopup();
        return true;
    }
    if (dragger_.Busy()) {
        BreakOff();
        return true;
    }
    return guests_ && shown_ && guests_->Dismiss();
}

// ---- dragging

void Desk::Grab(Item& item, unsigned sides, Point pointer) {
    item.frame->EndGlide();
    const ui::Size least = item.panel->Info().least;
    dragger_.Take(*item.layer, sides, pointer,
                  {.screen = screen_.InDips(),
                   .room = room_,
                   .others = Others(item),
                   .least = {least.w, item.collapsed ? PanelFrame::kTitleHeight : least.h}});
}

void Desk::Drop(Item& item) {
    const Dragger::Way way = dragger_.Drop();
    item.frame->GlideTo(way.to, theme::Seconds(theme::kMove));
    if (!way.Moved()) return;
    // A panel that is seen somewhere else than its place, and is not touched there, keeps that place.
    item.place = {way.to.x, way.to.y, way.to.w, item.collapsed ? item.place.h : way.to.h};
    Save();
}

// Back to where it was taken.
void Desk::BreakOff() {
    const auto held = std::find_if(order_.begin(), order_.end(), [this](const Item* item) { return dragger_.Holds(item->layer); });
    if (held == order_.end()) return;
    (*held)->frame->GlideTo(dragger_.BreakOff().to, theme::Seconds(theme::kMove));
}

}  // namespace mixbar::overlay
