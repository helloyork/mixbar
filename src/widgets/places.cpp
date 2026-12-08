#include "widgets/places.h"

#include <algorithm>
#include <cmath>

namespace mixbar::widgets {

namespace {

constexpr float kHair = 0.5f;

}  // namespace

size_t Counterpart(const Monitors& from, size_t index, const Monitors& to) {
    if (index == 0 || index >= from.size() || to.size() < 2) return 0;
    const Monitor& m = from[index];
    // Being the same kind of monitor counts for more than any distance.
    const auto unlike = [&](const Monitor& o) {
        const double distance = std::fabs(static_cast<double>(o.x) - m.x) + std::fabs(static_cast<double>(o.y) - m.y);
        return distance + (o.width == m.width && o.height == m.height ? 0 : 1e7) + (o.dpi == m.dpi ? 0 : 1e6);
    };
    size_t best = 1;
    for (size_t i = 2; i < to.size(); ++i)
        if (unlike(to[i]) < unlike(to[best])) best = i;
    return best;
}

Place Transfer(const Place& place, const Monitors& from, const Monitors& to) {
    if (to.empty()) return place;
    Place next{Counterpart(from, place.monitor, to), place.bounds};
    const ui::Rect room = to[next.monitor].Room();
    const ui::Rect was = place.monitor < from.size() ? from[place.monitor].Room() : room;
    next.bounds = overlay::Transfer(place.bounds, was, room);
    return next;
}

ui::Rect PlaceNew(ui::Size size, const std::vector<ui::Rect>& others, const ui::Rect& work) {
    const ui::Rect room = work.Inset(overlay::kMargin);
    ui::Rect r = overlay::Fit({room.Center().x - size.w / 2, room.Bottom() - size.h, size.w, size.h}, room);
    // Each step goes above one of the others, so there are at most as many steps as others.
    for (size_t step = 0; step <= others.size(); ++step) {
        const auto inTheWay = std::find_if(others.begin(), others.end(), [&](const ui::Rect& o) {
            return !Intersect(r.Outset(overlay::kGap - kHair), o).Empty();
        });
        if (inTheWay == others.end()) return r;
        r.y = inTheWay->y - overlay::kGap - r.h;
        if (r.y < room.y) break;
    }
    return overlay::FindPlace({r.w, r.h}, others, room);
}

ui::Rect PlaceBeside(ui::Size card, const ui::Rect& widget, const ui::Rect& room) {
    const ui::Point middle{widget.Center().x - card.w / 2, widget.Center().y - card.h / 2};
    const ui::Point tries[] = {{widget.Right() + overlay::kGap, middle.y},
                               {widget.x - overlay::kGap - card.w, middle.y},
                               {middle.x, widget.y - overlay::kGap - card.h},
                               {middle.x, widget.Bottom() + overlay::kGap}};
    ui::Rect best;
    float least = 0;
    for (const ui::Point& at : tries) {
        const ui::Rect r = overlay::Fit({at.x, at.y, card.w, card.h}, room);
        const ui::Rect covered = Intersect(r, widget);
        const float area = covered.Empty() ? 0 : covered.w * covered.h;
        if (best.Empty() || area < least) {
            best = r;
            least = area;
        }
    }
    return best;
}

}  // namespace mixbar::widgets
