#include "overlay/layouts.h"

#include <algorithm>
#include <cmath>

#include "ui/panel_frame.h"

namespace mixbar::overlay {

namespace {

constexpr size_t kMostScreens = 12;  // the ones changed longest ago go

Screen ScreenOf(const json::Value& entry) {
    return {entry[L"width"].AsInt(), entry[L"height"].AsInt(), entry[L"dpi"].AsInt()};
}

bool Sensible(const Screen& s) { return s.width > 0 && s.height > 0 && s.dpi >= 48 && s.dpi <= 960; }

std::vector<Placed> PlacesOf(const json::Value& entry) {
    const float scale = ScreenOf(entry).Scale();
    std::vector<Placed> places;
    for (const json::Value& p : entry[L"panels"].Items()) {
        Placed placed{p[L"id"].AsString(), {}, p[L"collapsed"].AsBool()};
        placed.bounds = {p[L"x"].AsInt() / scale, p[L"y"].AsInt() / scale, p[L"w"].AsInt() / scale, p[L"h"].AsInt() / scale};
        const bool twice = std::any_of(places.begin(), places.end(), [&](const Placed& q) { return q.id == placed.id; });
        if (!placed.id.empty() && !placed.bounds.Empty() && !twice) places.push_back(std::move(placed));
    }
    return places;
}

// Sizes and places belong to the shapes the panels have. When those become others, so does this name: what was kept for
// the old ones is of no use, and every panel gets its first place again.
constexpr wchar_t kScreens[] = L"places";

const json::Value* EntryFor(const json::Value& overlay, const Screen& screen) {
    for (const json::Value& entry : overlay[kScreens].Items())
        if (ScreenOf(entry) == screen) return &entry;
    return nullptr;
}

}  // namespace

std::optional<std::vector<std::wstring>> LoadOpen(const json::Value& overlay) {
    const json::Value& open = overlay[L"open"];
    if (!open.IsArray()) return std::nullopt;
    std::vector<std::wstring> ids;
    for (const json::Value& id : open.Items())
        if (!id.AsString().empty()) ids.push_back(id.AsString());
    return ids;
}

void SaveOpen(json::Value& overlay, const std::vector<std::wstring>& open) {
    json::Value ids = json::Value::Array();
    for (const std::wstring& id : open) ids.Append(id);
    overlay.Set(L"open", std::move(ids));
}

std::vector<Placed> LoadPlaces(const json::Value& overlay, const Screen& screen) {
    if (const json::Value* entry = EntryFor(overlay, screen)) return PlacesOf(*entry);
    for (const json::Value& entry : overlay[kScreens].Items()) {
        const Screen from = ScreenOf(entry);
        if (!Sensible(from)) continue;
        const Rect room = RoomOn(from.InDips()), next = RoomOn(screen.InDips());
        const auto open = LoadOpen(overlay);
        std::vector<Placed> places = PlacesOf(entry);
        std::vector<Rect> were, are;  // the open ones in front of it, there and here
        for (size_t i = places.size(); i-- > 0;) {
            Placed& p = places[i];
            // Of a panel that is folded up, the bar is what has a place.
            const float height = p.bounds.h;
            if (p.collapsed) p.bounds.h = ui::PanelFrame::kTitleHeight;
            const Rect was = p.bounds;
            p.bounds = Transfer(was, room, next);
            if (!open || std::find(open->begin(), open->end(), p.id) != open->end()) {
                // On a smaller screen panels come to lie on each other. One that could be seen before goes
                // where it can be seen here.
                if (Covered(p.bounds, are) > Covered(was, were) + 0.1f) p.bounds = FindPlace({p.bounds.w, p.bounds.h}, are, next);
                were.push_back(was);
                are.push_back(p.bounds);
            }
            if (p.collapsed) p.bounds.h = height;
        }
        return places;
    }
    return {};
}

void SavePlaces(json::Value& overlay, const Screen& screen, const std::vector<Placed>& places) {
    const auto px = [&](float dips) { return static_cast<int>(std::lround(dips * screen.Scale())); };
    json::Value panels = json::Value::Array();
    const auto add = [&](const Placed& p) {
        json::Value v = json::Value::Object();
        v.Set(L"id", p.id);
        v.Set(L"x", px(p.bounds.x));
        v.Set(L"y", px(p.bounds.y));
        v.Set(L"w", px(p.bounds.w));
        v.Set(L"h", px(p.bounds.h));
        v.Set(L"collapsed", p.collapsed);
        panels.Append(std::move(v));
    };
    for (const Placed& old : LoadPlaces(overlay, screen)) {
        const bool written = std::any_of(places.begin(), places.end(), [&](const Placed& p) { return p.id == old.id; });
        if (!written) add(old);
    }
    for (const Placed& p : places) add(p);
    json::Value entry = json::Value::Object();
    entry.Set(L"width", screen.width);
    entry.Set(L"height", screen.height);
    entry.Set(L"dpi", screen.dpi);
    entry.Set(L"panels", std::move(panels));

    // The one changed last comes first.
    json::Value screens = json::Value::Array();
    screens.Append(std::move(entry));
    for (const json::Value& other : overlay[kScreens].Items())
        if (Sensible(ScreenOf(other)) && !(ScreenOf(other) == screen) && screens.Items().size() < kMostScreens) screens.Append(other);
    overlay.Set(kScreens, std::move(screens));
}

}  // namespace mixbar::overlay
