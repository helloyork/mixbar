#include "widgets/host.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/log.h"
#include "ui/theme.h"

namespace mixbar::widgets {

namespace {

using overlay::kMargin;
using ui::KeepRemoved;
namespace theme = ui::theme;

constexpr float kAppear = 0.15f;  // seconds, when there is sound again
// DWM begins a fade with its next frame, and what fades has to stay until the last one.
constexpr float kSlack = 0.05f;

RECT InPixels(const Place& place, const Monitor& monitor) {
    const float scale = monitor.Scale();
    const auto px = [scale](float dips) { return static_cast<LONG>(std::lround(dips * scale)); };
    const ui::Rect& b = place.bounds;
    return {monitor.x + px(b.x), monitor.y + px(b.y), monitor.x + px(b.Right()), monitor.y + px(b.Bottom())};
}

}  // namespace

Host::Host(Store& state, const WidgetTypes& types, Outside outside) : types_(types), outside_(std::move(outside)), kept_(state) {
    Update();
}

Host::~Host() {
    onChanged = nullptr;
    Stop();
}

void Host::Start() {
    if (std::exchange(running_, true)) return;
    Log(L"%zu widgets%ls", items_.size(), Shown() || items_.empty() ? L"" : L", hidden");
    Update();
}

void Host::Stop() {
    if (!std::exchange(running_, false)) return;
    Update();
}

Host::Item* Host::Find(int id) const {
    for (const auto& item : items_)
        if (item->id == id) return item.get();
    return nullptr;
}

// ---------------------------------------------------------------- what belongs where

void Host::Update() {
    KeepRemoved keep;
    monitors_ = outside_.monitors();
    here_.reset();
    for (size_t i = 0; scene_ && i < monitors_.size(); ++i)
        if (monitors_[i].x == origin_.x && monitors_[i].y == origin_.y) here_ = i;

    std::erase_if(items_, [this](const std::unique_ptr<Item>& item) {
        if (kept_.Find(item->id)) return false;
        StopItem(*item);
        return true;
    });
    for (const KeptWidget& w : kept_.All()) {
        WidgetType* type = types_.Find(w.type);
        if (!type || Find(w.id)) continue;
        items_.push_back(std::make_unique<Item>());
        items_.back()->id = w.id;
        items_.back()->type = type;
    }

    const bool shown = running_ && Shown() && !monitors_.empty();
    const bool minds = shown && std::ranges::any_of(items_, [this](const auto& item) { return LookOf(*item).hideOverFullScreen; });
    if (!minds) fullScreen_.reset();
    else if (!fullScreen_) fullScreen_ = outside_.watch([this] { Update(); });

    for (const auto& item : items_) {
        item->place = kept_.PlaceOf(item->id, monitors_, item->type->Info().size);
        const bool onOverlay = here_ && item->place.monitor == *here_;
        const bool covered = minds && !onOverlay && LookOf(*item).hideOverFullScreen && fullScreen_->Fills(monitors_[item->place.monitor]);
        if (!shown || covered) {
            StopItem(*item);
            continue;
        }
        if (!item->widget) StartItem(*item);
        if (onOverlay) PutOnOverlay(*item);
        else PutInWindow(*item);
    }

    const Item* selected = Find(selected_);
    if (selected_ && (!selected || !selected->layer)) Select(0);
    PlaceCard();
    Tell();
}

void Host::StartItem(Item& item) {
    const KeptWidget& kept = *kept_.Find(item.id);
    Log(L"widget %d, %ls, starts", item.id, kept.type.c_str());
    item.widget = item.type->Start(item.type->Complete(kept.settings), kept.look.background);
    item.widget->onChanged = [this, &item] {
        if (item.body) Fade(item, theme::Seconds(item.widget->WantsToFade() ? kFadeAway : kAppear));
        if (card_ && selected_ == item.id) card_->SetStatus(item.widget->GetStatus());
    };
    item.window = outside_.open();
    item.window->onMonitorsChanged = [this] { Update(); };
}

void Host::StopItem(Item& item) {
    if (!item.widget) return;
    Log(L"widget %d stops", item.id);
    TakeOffOverlay(item);
    ClearWindow(item);
    item.window.reset();
    item.widget.reset();
}

// ---------------------------------------------------------------- in a window

void Host::PutInWindow(Item& item) {
    TakeOffOverlay(item);
    const Monitor& monitor = monitors_[item.place.monitor];
    const RECT pixels = InPixels(item.place, monitor);
    item.window->SetBounds(pixels, monitor.Scale());
    const bool fresh = !item.body;
    if (fresh) {
        ClearWindow(item);
        item.floating = &item.window->GetScene().AddLayer();
        item.body = &item.floating->SetRoot<WidgetBody>();
        item.body->SetContent(item.widget->CreateView(true));
        item.floating->FadeTo(0, 0);
        Log(L"widget %d in a window at %ld,%ld, %ldx%ld", item.id, pixels.left, pixels.top, pixels.right - pixels.left, pixels.bottom - pixels.top);
    }
    const ui::Size size = item.window->GetScene().GetSize();
    item.floating->SetBounds({0, 0, size.w, size.h});
    ShowLook(item);
    if (!fresh) return;
    Fade(item, 0);
    if (!item.visible) item.window->Hide();  // the picture it had before the overlay came
}

// Shows the window, or lets it fade away, as the widget wants it now. Once it has faded nothing is drawn.
void Host::Fade(Item& item, float seconds) {
    const bool visible = !item.widget->WantsToFade();
    if (visible == item.visible) return;
    item.visible = visible;
    ui::Scene& scene = item.window->GetScene();
    scene.Cancel(std::exchange(item.hiding, 0));
    item.floating->FadeTo(visible ? LookOf(item).opacity : 0, seconds);
    if (visible) {
        if (!item.window->Shown()) item.window->Show();
    } else {
        item.hiding = scene.After(seconds > 0 ? seconds + kSlack : 0, [&item] {
            item.hiding = 0;
            item.window->Hide();
        });
    }
}

// What is in the window is of no use any more. It is not hidden by this.
void Host::ClearWindow(Item& item) {
    if (item.body) item.widget->DestroyView();
    item.body = nullptr;
    item.floating = nullptr;
    item.visible = false;
    ui::Scene& scene = item.window->GetScene();
    scene.Cancel(std::exchange(item.hiding, 0));
    while (!scene.Layers().empty()) scene.RemoveLayer(*scene.Layers().back());
}

void Host::ShowLook(Item& item) {
    const WidgetLook& look = LookOf(item);
    if (item.body) {
        item.body->SetBackground(look.background);
        item.window->SetHiddenFromCapture(look.hideFromCapture);
        if (item.visible) item.floating->FadeTo(look.opacity, 0);
    }
    if (item.frame) {
        item.frame->Body().SetBackground(look.background);
        item.frame->Body().SetOpacity(look.opacity);
    }
}

// ---------------------------------------------------------------- on the overlay

void Host::PutOnOverlay(Item& item) {
    if (!item.layer) {
        if (item.body) {
            // Its picture stays in the window until the overlay is on the screen. Then nobody sees it go.
            item.widget->DestroyView();
            item.body = nullptr;
            item.visible = false;
            ui::Scene& scene = item.window->GetScene();
            scene.Cancel(item.hiding);
            item.hiding = scene.After(kSlack, [this, &item] {
                item.hiding = 0;
                item.window->Hide();
                ClearWindow(item);
            });
        }
        item.layer = &scene_->AddLayer();
        item.frame = &item.layer->SetRoot<WidgetFrame>();
        item.frame->Body().SetContent(item.widget->CreateView(false));
        item.frame->onGrab = [this, &item](unsigned sides, ui::Point pointer) { Grab(item, sides, pointer); };
        item.frame->onDrag = [this, &item](ui::Point pointer) {
            if (dragger_->Holds(item.layer)) dragger_->To(pointer);
        };
        item.frame->onDrop = [this, &item] {
            if (dragger_->Holds(item.layer)) Drop(item);
        };
        Log(L"widget %d on the overlay", item.id);
    }
    ShowLook(item);
    if (!dragger_->Holds(item.layer)) item.layer->SetBounds(SnapToPixel(item.place.bounds, screen_.Scale()));
}

void Host::TakeOffOverlay(Item& item) {
    if (!item.layer) return;
    if (dragger_->Holds(item.layer)) dragger_->End();
    item.widget->DestroyView();
    scene_->RemoveLayer(*item.layer);
    item.layer = nullptr;
    item.frame = nullptr;
}

void Host::Come(ui::Scene& scene, const overlay::Screen& screen, POINT origin) {
    scene_ = &scene;
    screen_ = screen;
    origin_ = origin;
    dragger_.emplace(scene);
    Update();
}

void Host::Move(const overlay::Screen& screen, POINT origin) {
    BreakOff();
    screen_ = screen;
    origin_ = origin;
    Update();
}

// The layers fade now, and belong to nobody. The windows come back over them at once.
void Host::Go() {
    KeepRemoved keep;
    BreakOff();
    for (const auto& item : items_) {
        if (!item->layer) continue;
        item->widget->DestroyView();
        item->frame->Retire();
        item->layer = nullptr;
        item->frame = nullptr;
    }
    if (cardLayer_) cardLayer_->SetTakesPointer(false);
    if (card_) card_->onChange = nullptr, card_->onRemove = nullptr, card_->onClose = nullptr;
    cardLayer_ = nullptr;
    card_ = nullptr;
    selected_ = 0;
    dragger_.reset();
    scene_ = nullptr;
    Update();
}

bool Host::Dismiss() {
    if (dragger_ && dragger_->Busy()) {
        BreakOff();
        return true;
    }
    if (!selected_) return false;
    Select(0);
    return true;
}

// ---------------------------------------------------------------- in the hand

std::vector<ui::Rect> Host::Others(const Item& item) const {
    std::vector<ui::Rect> others;
    for (const auto& other : items_)
        if (other.get() != &item && other->place.monitor == item.place.monitor) others.push_back(other->place.bounds);
    return others;
}

void Host::Grab(Item& item, unsigned sides, ui::Point pointer) {
    CloseCard();  // it comes back where the widget is put down
    scene_->BringToFront(*item.layer);
    const Monitor& monitor = monitors_[item.place.monitor];
    const ui::Rect room = monitor.Room(), work = outside_.work(monitor);
    dragger_->Take(*item.layer, sides, pointer,
                   {.screen = {room.w, room.h},
                    .room = room,
                    .others = Others(item),
                    .least = item.type->Info().least,
                    .margin = 0,
                    .within = {work, work.Inset(kMargin), room.Inset(kMargin)},
                    .middle = true});
}

void Host::Drop(Item& item) {
    const overlay::Dragger::Way way = dragger_->Drop();
    // Only its place can be another one than where the hand had it: what is resized stays inside all the way.
    if (way.to.w == item.layer->Bounds().w && way.to.h == item.layer->Bounds().h) item.layer->MoveTo(way.to.Origin(), theme::Seconds(theme::kMove));
    else item.layer->SetBounds(way.to);
    if (way.Moved()) {
        item.place.bounds = way.to;
        kept_.SetPlace(item.id, monitors_, item.place);
        Log(L"widget %d put down at %.0f,%.0f, %.0fx%.0f", item.id, way.to.x, way.to.y, way.to.w, way.to.h);
    }
    Select(item.id);
}

void Host::BreakOff() {
    if (!dragger_ || !dragger_->Busy()) return;
    for (const auto& item : items_) {
        if (!dragger_->Holds(item->layer)) continue;
        item->layer->SetBounds(dragger_->BreakOff().to);
        Select(item->id);
        return;
    }
}

// ---------------------------------------------------------------- the one that is selected

void Host::Select(int id) {
    KeepRemoved keep;
    Item* item = Find(id);
    if (item && !item->layer) item = nullptr;
    const int before = std::exchange(selected_, item ? id : 0);
    for (const auto& other : items_)
        if (other->frame) other->frame->SetSelected(other->id == selected_);
    if (!item || before != selected_) CloseCard();
    if (item && !card_) {
        scene_->BringToFront(*item->layer);
        OpenCard();
    }
    if (before != selected_) Tell();
}

void Host::OpenCard() {
    Item& item = *Find(selected_);
    const KeptWidget& kept = *kept_.Find(item.id);
    cardLayer_ = &scene_->AddLayer();
    card_ = &cardLayer_->SetRoot<SettingsCard>(*item.type, kept.look, item.type->Complete(kept.settings));
    cardLayer_->SetOutset(card_->GetShadow().Extent());
    card_->SetStatus(item.widget->GetStatus());
    card_->onChange = [this, &item](const WidgetLook& look, const json::Value& settings, bool done) {
        const bool minded = LookOf(item).hideOverFullScreen;
        kept_.Update(item.id, look, settings, done);
        item.widget->Apply(settings, look.background);
        ShowLook(item);
        if (look.hideOverFullScreen != minded) Update();
        else Tell();
    };
    card_->onRemove = [this, id = item.id] { Remove(id); };
    card_->onClose = [this] { Select(0); };
    PlaceCard();
    cardLayer_->FadeTo(0, 0);
    cardLayer_->FadeTo(1, theme::Seconds(theme::kOpen));
}

void Host::CloseCard() {
    if (!cardLayer_) return;
    scene_->ClosePopup();  // a list of one of its controls
    scene_->RemoveLayer(*cardLayer_);
    cardLayer_ = nullptr;
    card_ = nullptr;
}

void Host::PlaceCard() {
    if (!card_) return;
    const ui::Rect room = overlay::RoomOn(screen_.InDips());
    const ui::Size size{SettingsCard::kWidth, std::ceil(cardLayer_->Measure({SettingsCard::kWidth, ui::kUnbounded}).h)};
    cardLayer_->SetBounds(SnapToPixel(PlaceBeside(size, Find(selected_)->place.bounds, room), screen_.Scale()));
}

// ---------------------------------------------------------------- what the panel and the wheel ask for

void Host::SetShown(bool shown) {
    if (shown == Shown()) return;
    Log(shown ? L"widgets shown" : L"widgets hidden");
    kept_.SetHidden(!shown);
    Update();
}

std::vector<Host::Entry> Host::Entries() const {
    std::vector<Entry> entries;
    for (const auto& item : items_) {
        json::Value settings = item->type->Complete(kept_.Find(item->id)->settings);
        std::wstring summary = item->type->Summary(settings);
        entries.push_back({item->id, item->type, std::move(summary), std::move(settings), here_ && item->place.monitor == *here_,
                           item->id == selected_});
    }
    return entries;
}

void Host::Add(const WidgetType& type) {
    if (monitors_.empty()) return;
    const size_t on = here_.value_or(0);
    std::vector<ui::Rect> others;
    for (const auto& item : items_)
        if (item->place.monitor == on) others.push_back(item->place.bounds);
    const Place place{on, PlaceNew(type.Info().size, others, outside_.work(monitors_[on]))};
    const int id = kept_.Add(type.Info().id, type.Complete(json::Value::Object()), {}, monitors_, place);
    Log(L"widget %d, %ls, added", id, type.Info().id.c_str());
    kept_.SetHidden(false);
    Update();
    Select(id);
}

void Host::Remove(int id) {
    if (!Find(id)) return;
    Log(L"widget %d removed", id);
    if (selected_ == id) Select(0);
    kept_.Remove(id);
    Update();
}

void Host::BringHere(int id) {
    Item* item = Find(id);
    if (!item || !here_ || item->place.monitor == *here_) return;
    const Place place{*here_, overlay::Transfer(item->place.bounds, monitors_[item->place.monitor].Room(), monitors_[*here_].Room())};
    kept_.SetPlace(id, monitors_, place);
    Update();
    Select(id);
}

}  // namespace mixbar::widgets
