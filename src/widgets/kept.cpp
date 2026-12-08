#include "widgets/kept.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace mixbar::widgets {

namespace {

constexpr size_t kMostArrangements = 12;  // the ones changed longest ago go
constexpr float kLeastOpacity = 0.1f;

bool Sensible(const Monitor& m) { return m.width > 0 && m.height > 0 && m.dpi >= 48 && m.dpi <= 960; }

// None if any of them makes no sense: places refer to them by number.
Monitors LoadMonitors(const json::Value& v) {
    Monitors monitors;
    for (const json::Value& m : v.Items())
        monitors.push_back({m[L"x"].AsInt(), m[L"y"].AsInt(), m[L"width"].AsInt(), m[L"height"].AsInt(), m[L"dpi"].AsInt()});
    return std::all_of(monitors.begin(), monitors.end(), Sensible) ? monitors : Monitors{};
}

json::Value SaveMonitors(const Monitors& monitors) {
    json::Value all = json::Value::Array();
    for (const Monitor& m : monitors) {
        json::Value v = json::Value::Object();
        v.Set(L"x", m.x);
        v.Set(L"y", m.y);
        v.Set(L"width", m.width);
        v.Set(L"height", m.height);
        v.Set(L"dpi", m.dpi);
        all.Append(std::move(v));
    }
    return all;
}

}  // namespace

WidgetLook LoadLook(const json::Value& v) {
    WidgetLook look;
    look.opacity = std::clamp(static_cast<float>(v[L"opacity"].AsNumber(look.opacity)), kLeastOpacity, 1.0f);
    look.background = v[L"background"].AsBool(look.background);
    look.hideOverFullScreen = v[L"hideOverFullScreen"].AsBool(look.hideOverFullScreen);
    look.hideFromCapture = v[L"hideFromCapture"].AsBool(look.hideFromCapture);
    return look;
}

json::Value SaveLook(const WidgetLook& look) {
    json::Value v = json::Value::Object();
    v.Set(L"opacity", std::round(look.opacity * 1000.0) / 1000.0);
    v.Set(L"background", look.background);
    v.Set(L"hideOverFullScreen", look.hideOverFullScreen);
    v.Set(L"hideFromCapture", look.hideFromCapture);
    return v;
}

KeptWidgets::KeptWidgets(Store& state) : state_(state) {
    Load();
}

const Place* KeptWidgets::Arrangement::Find(int id) const {
    for (const Entry& e : places)
        if (e.id == id) return &e.place;
    return nullptr;
}

const KeptWidget* KeptWidgets::Find(int id) const {
    for (const KeptWidget& w : all_)
        if (w.id == id) return &w;
    return nullptr;
}

// ---- the file

void KeptWidgets::Load() {
    const json::Value& root = state_.Root()[L"widgets"];
    hidden_ = root[L"hidden"].AsBool();
    for (const json::Value& v : root[L"all"].Items()) {
        KeptWidget w{v[L"id"].AsInt(), v[L"type"].AsString(), LoadLook(v[L"look"])};
        if (v[L"settings"].IsObject()) w.settings = v[L"settings"];
        if (w.id > 0 && !w.type.empty() && !Find(w.id)) all_.push_back(std::move(w));
    }
    for (const json::Value& v : root[L"arrangements"].Items()) {
        Arrangement a{LoadMonitors(v[L"monitors"]), {}};
        if (a.monitors.empty() || arrangements_.size() == kMostArrangements) continue;
        for (const json::Value& p : v[L"places"].Items()) {
            const int id = p[L"id"].AsInt(), monitor = p[L"monitor"].AsInt(-1);
            if (!Find(id) || a.Find(id) || monitor < 0 || monitor >= static_cast<int>(a.monitors.size())) continue;
            const float scale = a.monitors[monitor].Scale();
            const ui::Rect bounds{p[L"x"].AsInt() / scale, p[L"y"].AsInt() / scale, p[L"w"].AsInt() / scale, p[L"h"].AsInt() / scale};
            if (!bounds.Empty()) a.places.push_back({id, {static_cast<size_t>(monitor), bounds}});
        }
        arrangements_.push_back(std::move(a));
    }
}

void KeptWidgets::Save() {
    json::Value& root = state_.Section(L"widgets");
    root.Set(L"hidden", hidden_);

    json::Value all = json::Value::Array();
    for (const KeptWidget& w : all_) {
        json::Value v = json::Value::Object();
        v.Set(L"id", w.id);
        v.Set(L"type", w.type);
        v.Set(L"look", SaveLook(w.look));
        v.Set(L"settings", w.settings);
        all.Append(std::move(v));
    }
    root.Set(L"all", std::move(all));

    json::Value arrangements = json::Value::Array();
    for (const Arrangement& a : arrangements_) {
        json::Value places = json::Value::Array();
        for (const Entry& e : a.places) {
            const float scale = a.monitors[e.place.monitor].Scale();
            const auto px = [scale](float dips) { return static_cast<int>(std::lround(dips * scale)); };
            json::Value v = json::Value::Object();
            v.Set(L"id", e.id);
            v.Set(L"monitor", static_cast<int>(e.place.monitor));
            v.Set(L"x", px(e.place.bounds.x));
            v.Set(L"y", px(e.place.bounds.y));
            v.Set(L"w", px(e.place.bounds.w));
            v.Set(L"h", px(e.place.bounds.h));
            places.Append(std::move(v));
        }
        json::Value v = json::Value::Object();
        v.Set(L"monitors", SaveMonitors(a.monitors));
        v.Set(L"places", std::move(places));
        arrangements.Append(std::move(v));
    }
    root.Set(L"arrangements", std::move(arrangements));
    state_.SaveSoon();
}

// ---- what the user does

void KeptWidgets::SetHidden(bool hidden) {
    if (hidden == hidden_) return;
    hidden_ = hidden;
    Save();
}

int KeptWidgets::Add(const std::wstring& type, json::Value settings, const WidgetLook& look, const Monitors& monitors,
                     const Place& place) {
    // The id of a removed widget can come again: nothing is left of that one.
    int id = 1;
    for (const KeptWidget& w : all_) id = std::max(id, w.id + 1);
    all_.push_back({id, type, look, std::move(settings)});
    SetPlace(id, monitors, place);
    return id;
}

void KeptWidgets::Remove(int id) {
    if (!std::erase_if(all_, [id](const KeptWidget& w) { return w.id == id; })) return;
    for (Arrangement& a : arrangements_) std::erase_if(a.places, [id](const Entry& e) { return e.id == id; });
    Save();
}

void KeptWidgets::Update(int id, const WidgetLook& look, json::Value settings, bool done) {
    for (KeptWidget& w : all_) {
        if (w.id != id) continue;
        w.look = look;
        w.settings = std::move(settings);
        if (done) Save();
        return;
    }
}

// ---- places

Place KeptWidgets::PlaceOf(int id, const Monitors& monitors, ui::Size size) const {
    if (monitors.empty()) return {0, {0, 0, size.w, size.h}};
    for (const Arrangement& a : arrangements_) {
        const Place* p = a.monitors == monitors ? a.Find(id) : nullptr;
        if (p) return {p->monitor, overlay::Fit(p->bounds, monitors[p->monitor].Room())};
    }
    for (const Arrangement& a : arrangements_)
        if (const Place* p = a.Find(id)) return Transfer(*p, a.monitors, monitors);
    return {0, PlaceNew(size, {}, monitors[0].Room())};
}

KeptWidgets::Arrangement& KeptWidgets::ArrangementFor(const Monitors& monitors) {
    const auto it = std::find_if(arrangements_.begin(), arrangements_.end(), [&](const Arrangement& a) { return a.monitors == monitors; });
    if (it != arrangements_.end()) {
        std::rotate(arrangements_.begin(), it, it + 1);
        return arrangements_.front();
    }
    // Where the others are seen now is where they are here from now on, whatever becomes of them elsewhere.
    Arrangement fresh{monitors, {}};
    for (const KeptWidget& w : all_) {
        const bool placed = std::any_of(arrangements_.begin(), arrangements_.end(), [&](const Arrangement& a) { return a.Find(w.id); });
        if (placed) fresh.places.push_back({w.id, PlaceOf(w.id, monitors, {})});
    }
    arrangements_.insert(arrangements_.begin(), std::move(fresh));
    if (arrangements_.size() > kMostArrangements) arrangements_.pop_back();
    return arrangements_.front();
}

void KeptWidgets::SetPlace(int id, const Monitors& monitors, const Place& place) {
    if (!Find(id) || place.monitor >= monitors.size()) return;
    Arrangement& a = ArrangementFor(monitors);
    std::erase_if(a.places, [id](const Entry& e) { return e.id == id; });
    a.places.push_back({id, place});
    Save();
}

}  // namespace mixbar::widgets
