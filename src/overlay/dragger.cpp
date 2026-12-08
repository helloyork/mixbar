#include "overlay/dragger.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "ui/theme.h"

namespace mixbar::overlay {

namespace {

constexpr float kGuideWidth = 1.5f;

}  // namespace

void Dragger::Take(ui::Layer& layer, unsigned sides, Point pointer, Drag::Surroundings around) {
    End();
    // It may still be on its way to where it was dropped: it is taken where it is seen.
    const double now = scene_.Now();
    layer.SetPosition({layer.X().At(now), layer.Y().At(now)});
    drag_.emplace(layer.Bounds(), sides, pointer, now, std::move(around));
    layer_ = &layer;
}

void Dragger::To(Point pointer) {
    if (Busy()) Follow(drag_->To(pointer, scene_.Now()));
}

void Dragger::Follow(const Rect& bounds) {
    layer_->SetBounds(bounds);
    ShowGuides(drag_->Guides());
    scene_.Cancel(std::exchange(rest_, 0));
    if (drag_->Passed())
        rest_ = scene_.After(Drag::kRest, [this] {
            rest_ = 0;
            Follow(drag_->Rest());
        });
}

Dragger::Way Dragger::Drop() {
    if (!Busy()) return {};
    const Way way{drag_->Start(), SnapToPixel(drag_->Drop(scene_.Now()), scene_.Scale())};
    End();
    return way;
}

Dragger::Way Dragger::BreakOff() {
    if (!Busy()) return {};
    const Way way{drag_->Start(), drag_->Start()};
    End();
    return way;
}

void Dragger::End() {
    scene_.Cancel(std::exchange(rest_, 0));
    ShowGuides({});
    drag_.reset();
    layer_ = nullptr;
}

void Dragger::ShowGuides(const std::vector<Guide>& guides) {
    while (guides_.size() > guides.size()) {
        scene_.RemoveLayer(*guides_.back());
        guides_.pop_back();
    }
    const Size screen = scene_.GetSize();
    for (size_t i = 0; i < guides.size(); ++i) {
        if (i == guides_.size()) {
            guides_.push_back(&scene_.AddLayer());
            guides_[i]->SetFill(ui::theme::Accent().bright);
        }
        const Guide& g = guides[i];
        const float width = std::max(1.0f, std::round(kGuideWidth * scene_.Scale())) / scene_.Scale();
        // All of it can be seen, also along the edge of the screen.
        const float at = std::clamp(g.at - width / 2, 0.0f, std::max(0.0f, (g.vertical ? screen.w : screen.h) - width));
        const float length = g.to - g.from;
        guides_[i]->SetBounds(g.vertical ? Rect{at, g.from, width, length} : Rect{g.from, at, length, width});
    }
}

}  // namespace mixbar::overlay
