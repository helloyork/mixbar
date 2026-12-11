#include "features/panels/who_panel.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include "features/panels/panel_parts.h"

namespace mixbar {

using namespace ui;

namespace {

constexpr wchar_t kId[] = L"who";
constexpr wchar_t kHistory = 0xE81C;

// A sound that began this soon after recording did was there before, for all we know.
constexpr double kFromTheStart = 250;

}  // namespace

// ---------------------------------------------------------------- the words

std::wstring WhenHeard(const audio::Sound& last, double now) {
    return last.going ? Tr(Str::PlayingNow) : Ago(now - last.to);
}

std::wstring AboutSound(const audio::Sound& sound, double recordingSince, const std::function<std::wstring(double)>& clock) {
    const bool cutOff = sound.from - recordingSince < kFromTheStart;  // nobody knows when it really began
    // For one that goes on no length: a tip that is another every second cannot be read.
    if (sound.going) return Tr(cutOff ? Str::SinceOrEarlier : Str::Since, clock(sound.from));
    const std::wstring lasted = Lasted(sound.to - sound.from);
    return cutOff ? Tr(Str::EndedLastedAtLeast, clock(sound.to), lasted) : Tr(Str::AtLasted, clock(sound.from), lasted);
}

wheel::Item WhoSector(bool recording, const audio::ActivitySnapshot& heard) {
    wheel::Item item{Tr(Str::SoundHistory), kHistory};
    const audio::Source* last = heard.programs.empty() ? nullptr : heard.programs.front().source.get();
    item.detail = !recording ? Tr(Str::Off) : !last ? Tr(Str::NothingYet) : last->system ? Tr(Str::SystemShort) : ShownName(*last);
    return item;
}

// ---------------------------------------------------------------- the strip

int MinuteStrip::X(double at, double now) const {
    const double columns = std::floor(now / PerPixel()) - std::floor(at / PerPixel());
    return static_cast<int>(pixels - std::clamp(columns, -1e6, 1e6));
}

double MinuteStrip::UntilItMoves(double now) const {
    return (std::floor(now / PerPixel()) + 1) * PerPixel() - now;
}

int MinuteStrip::Unknown(double recordingSince, double now) const {
    return std::clamp(X(recordingSince, now), 0, pixels);
}

std::vector<MinuteStrip::Mark> MinuteStrip::Marks(const std::vector<audio::Sound>& sounds, double now, int least) const {
    std::vector<Mark> marks;
    for (size_t i = 0; i < sounds.size(); ++i) {
        const audio::Sound& s = sounds[i];
        const int from = std::max(0, X(s.from, now)), to = s.going ? pixels : std::min(pixels, X(s.to, now) + 1);
        if (to <= 0) continue;
        Mark m;
        m.w = std::min(std::max(to - from, least), pixels);
        m.x = std::min(from, pixels - m.w);
        m.sound = i;
        if (!marks.empty()) marks.back().w = std::clamp(m.x - 1 - marks.back().x, 1, marks.back().w);
        marks.push_back(m);
    }
    return marks;
}

const audio::Sound* LatestSound(const audio::ActivitySnapshot& heard) {
    return heard.programs.empty() || heard.programs.front().sounds.empty() ? nullptr : &heard.programs.front().sounds.back();
}

// ---------------------------------------------------------------- the views

namespace {

constexpr float kAxis = 22, kTrack = 48;
constexpr float kIconAt = 14, kNameAt = kIconAt + 24 + 10, kButtonRight = 10;

// Where the minute is across a panel: the same for the axis, the lines through all tracks, and the tracks. On whole
// pixels. With no tracks there is nothing beside it.
Rect MinuteAt(float width, float scale, bool tracks) {
    if (!tracks) return SnapToPixel(Rect{theme::kPadding, 0, width - 2 * theme::kPadding, 0}, scale);
    const float left = kNameAt + std::clamp(width * 0.25f, 92.0f, 190.0f) + 10;
    const float right = width - kButtonRight - theme::kControlHeight - 8;
    return SnapToPixel(Rect{left, 0, std::max(0.0f, right - left), 0}, scale);
}

int Pixels(float width, float scale) {
    return static_cast<int>(std::lround(width * scale));
}

// What one program was heard to do in the last minute.
class Lane : public View {
public:
    Lane() {
        spot_ = &Add<Spot>();
        spot_->SetVisible(false);
    }

    // `latest`: its last sound is the last of all. `about` gives the tip of a sound.
    void Set(const std::vector<audio::Sound>& sounds, double now, bool latest, std::function<std::wstring(const audio::Sound&)> about) {
        sounds_ = sounds;
        now_ = now;
        latest_ = latest;
        about_ = std::move(about);
        Update();
    }

protected:
    void OnLayout() override { Update(); }
    bool TakesPointer() const override { return true; }
    void OnHoverChanged() override { Aim(); }
    void OnMove(const PointerEvent& e) override {
        pointer_ = e.at.x;
        Aim();
    }

    void Paint(Canvas& canvas) override {
        const float px = canvas.Pixel(), top = canvas.Snap(kAround), h = canvas.Snap(Bounds().h - kAround) - top;
        for (const MinuteStrip::Mark& m : marks_) {
            // Nothing shines through: the lines of the quarters would cut a long sound into pieces.
            Color color = latest_ && m.sound + 1 == sounds_.size() ? theme::Accent().bright : Mix(theme::kBody, White(1), 0.3f);
            if (m.sound == aimed_) color = Mix(color, White(1), 0.25f);
            canvas.Fill({m.x * px, top, m.w * px, h}, std::min(3.0f, m.w * px / 2), color);
        }
    }

private:
    static constexpr float kAround = 8, kNarrowest = 4, kEasyToHit = 14;
    static constexpr size_t kNone = static_cast<size_t>(-1);

    // Lies on the sound under the pointer, so that the tip comes up there.
    class Spot : public View {
    protected:
        bool TakesPointer() const override { return true; }
    };

    // Time goes by several times as often as anything here changes: draw only then.
    void Update() {
        const MinuteStrip strip{Pixels(Bounds().w, Scale())};
        if (strip.pixels <= 0) return;
        std::vector<MinuteStrip::Mark> marks = strip.Marks(sounds_, now_, Pixels(kNarrowest, Scale()));
        if (marks != marks_ || latest_ != drawnLatest_) {
            marks_ = std::move(marks);
            drawnLatest_ = latest_;
            Invalidate();
        }
        Aim();
    }

    void Aim() {
        const float px = 1 / Scale();
        const MinuteStrip::Mark* at = nullptr;
        float nearest = kUnbounded;
        for (const MinuteStrip::Mark& m : marks_) {
            const float left = m.x * px, right = left + m.w * px, middle = (left + right) / 2;
            const float away = std::max({0.0f, left - pointer_, pointer_ - right});
            if (!Hovered() || std::fabs(pointer_ - middle) > std::max(m.w * px, kEasyToHit) / 2 || away >= nearest) continue;
            nearest = away;
            at = &m;
        }
        if (const size_t aimed = at ? at->sound : kNone; aimed != aimed_) {
            aimed_ = aimed;
            Invalidate();
        }
        spot_->SetVisible(at != nullptr);
        if (!at) return;
        const float w = std::max(at->w * px, kEasyToHit);
        spot_->Arrange({at->x * px + (at->w * px - w) / 2, 0, w, Bounds().h});
        spot_->SetTip(about_(sounds_[at->sound]));
        if (Scene* scene = GetScene()) scene->HoverMayHaveChanged();
    }

    std::vector<audio::Sound> sounds_;
    std::function<std::wstring(const audio::Sound&)> about_;
    double now_ = 0;
    bool latest_ = false, drawnLatest_ = false;
    std::vector<MinuteStrip::Mark> marks_;
    Spot* spot_;
    float pointer_ = 0;
    size_t aimed_ = kNone;  // the sound under the pointer
};

// One program: who, when it was last heard, its minute, and a button that mutes it.
class TrackRow : public ListRow {
public:
    TrackRow() {
        icon_ = &Add<SourceIcon>();
        words_ = &Add<Column>();
        name_ = &words_->Add<NameLabel>();
        when_ = &words_->Add<Label>(L"", TextStyle::Caption);
        lane_ = &Add<Lane>();
        mute_ = &Add<MuteButton>();
        mute_->onClick = [this] { Call(onMute); };
    }
    std::function<void()> onMute;

    // `heard` is null for one that has not been in the last minute and is still shown.
    void Bind(const audio::Source& who, const audio::ProgramActivity* heard, const audio::ActivitySnapshot& all, ProgramMutes::State mute,
              std::function<std::wstring(const audio::Sound&)> about) {
        const bool latest = heard && &heard->sounds.back() == LatestSound(all);
        icon_->Set(who);
        name_->Set(ShownName(who));
        name_->SetStyle(latest ? TextStyle::Strong : TextStyle::Body);
        when_->SetText(heard                                  ? WhenHeard(heard->sounds.back(), all.now)
                       : mute == ProgramMutes::State::Muted ? Tr(Str::Muted)
                                                              : Ago(MinuteStrip::kSpan));
        when_->SetColor(latest ? theme::Accent().bright : theme::kTextDim);
        lane_->Set(heard ? heard->sounds : std::vector<audio::Sound>(), all.now, latest, std::move(about));
        mute_->Set(mute);
    }

protected:
    Size OnMeasure(Size available) override { return {available.w, kTrack}; }
    void OnLayout() override {
        const float w = Bounds().w, h = Bounds().h;
        const Rect minute = MinuteAt(w, Scale(), true);
        const float nameWidth = std::max(0.0f, minute.x - 10 - kNameAt);
        const float nameHeight = words_->Measure({nameWidth, kUnbounded}).h;
        icon_->Arrange({kIconAt, (h - 24) / 2, 24, 24});
        words_->Arrange({kNameAt, (h - nameHeight) / 2, nameWidth, nameHeight});
        lane_->Arrange({minute.x, 0, minute.w, h});
        mute_->Arrange({w - kButtonRight - theme::kControlHeight, (h - theme::kControlHeight) / 2, theme::kControlHeight, theme::kControlHeight});
    }
    void OnHoverChanged() override { Invalidate(); }
    void Paint(Canvas& canvas) override {
        const Rect r = LocalBounds();
        const float line = canvas.Hairline();
        if (Hovered()) canvas.Fill({0, 0, r.w, r.h - line}, 0, White(0.03f));
        canvas.Fill({0, r.h - line, r.w, line}, 0, theme::kDivider);
    }

private:
    SourceIcon* icon_;
    Column* words_;
    NameLabel* name_;
    Label* when_;
    Lane* lane_;
    MuteButton* mute_;
};

// The minute itself: the axis, lines every 15 seconds and the part nobody has listened to, behind all tracks and where
// there are none.
class Timeline : public View {
public:
    Timeline() {
        marks_[0].SetText(Tr(Str::Seconds, L"\u221260"));
        marks_[1].SetText(Tr(Str::Seconds, L"\u221230"));
        marks_[2].SetText(Tr(Str::Now));
        for (TextBlock& t : marks_) t.SetStyle(TextStyle::Caption);
        list_ = &Add<CalmList>();
        words_ = &Add<StateWords>();
    }
    CalmList& Tracks() { return *list_; }

    // `nothing` is what to say when there are no tracks.
    void Set(double now, double recordingSince, bool tracks, const std::wstring& nothing) {
        now_ = now;
        since_ = recordingSince;
        words_->Set(tracks ? std::wstring() : nothing);
        list_->SetVisible(tracks);
        if (tracks != tracks_) {
            tracks_ = tracks;
            Invalidate();
            InvalidateLayout();
        }
        Update();
    }
    // Seconds until there is something else to see.
    double UntilItMoves() const {
        const MinuteStrip strip{Pixels(Minute().w, Scale())};
        if (strip.pixels <= 0) return 0.1;
        return tracks_ || unknown_ > 0 ? std::max(strip.UntilItMoves(now_) / 1000, 1 / 30.0) : 1.0;
    }

protected:
    void OnLayout() override {
        const Rect minute = Minute();
        list_->Arrange({0, kAxis, Bounds().w, std::max(0.0f, Bounds().h - kAxis)});
        words_->Arrange(minute);
        Update();
    }

    void Paint(Canvas& canvas) override {
        const Rect minute = Minute();
        const float line = canvas.Hairline();
        for (int i = 0; i < 3; ++i) {
            const float w = marks_[i].Measure(kUnbounded).w;
            canvas.Text(marks_[i], {canvas.Snap(minute.x + (minute.w - w) * i / 2), 1}, w, theme::kTextFaint);
        }
        if (tracks_) canvas.Fill({0, minute.y - line, Bounds().w, line}, 0, theme::kDivider);
        PaintUnknown(canvas, {minute.x, minute.y, unknown_ * canvas.Pixel(), minute.h});
        for (int quarter = 0; quarter <= 4; ++quarter)
            canvas.Fill({std::min(canvas.Snap(minute.x + minute.w * quarter / 4), minute.Right() - line), minute.y, line, minute.h}, 0,
                        White(0.06f));
    }

private:
    Rect Minute() const {
        Rect r = MinuteAt(Bounds().w, Scale(), tracks_);
        r.y = kAxis;
        r.h = std::max(0.0f, Bounds().h - kAxis - (tracks_ ? 0 : theme::kPadding));
        return r;
    }
    void Update() {
        const MinuteStrip strip{Pixels(Minute().w, Scale())};
        const int unknown = strip.pixels > 0 ? strip.Unknown(since_, now_) : 0;
        if (unknown == unknown_) return;
        unknown_ = unknown;
        Invalidate(Minute());
    }

    TextBlock marks_[3];
    CalmList* list_;
    StateWords* words_;
    double now_ = 0, since_ = 0;
    bool tracks_ = false;
    int unknown_ = 0;  // pixels
};

class WhoPanel : public Panel {
public:
    WhoPanel(Services& services, std::shared_ptr<Listening> listening)
        : Panel(services, {.id = kId,
                           .title = Str::SoundHistory,
                           .railName = Str::RailSoundHistory,
                           .glyph = kHistory,
                           .intent = Intent::Diagnose,
                           .size = {560, 317},
                           .least = {340, 173}}),
          listening_(std::move(listening)) {}

    void Start() override {
        mutes_.emplace(listening_->Sessions(), services_.notices);
        // What was just heard is there at once, and not when the tracks move next.
        record_ = listening_->Record([this] {
            if (ticker_) ticker_->Soon();
        });
    }
    void Stop() override {
        record_.reset();
        mutes_.reset();
        rows_ = CalmRows(0);
    }

    std::unique_ptr<View> CreateView() override {
        auto root = std::make_unique<Column>();
        ticker_ = &root->Add<Ticker>([this] {
            if (!timeline_) return 1.0;
            Refresh();
            return timeline_->UntilItMoves();
        });
        timeline_ = &root->Add<Timeline>();
        timeline_->SetGrow(1);
        const auto news = [this] {
            if (ticker_) ticker_->Soon();
        };
        mutes_->Watch(news);
        outputs_ = listening_->WatchOutputs([this, news](bool any) {
            anyOutput_ = any;
            news();
        });
        return root;
    }
    void DestroyView() override {
        outputs_.reset();
        mutes_->Unwatch();
        ticker_ = nullptr;
        timeline_ = nullptr;
    }

    void Refresh() override {
        const audio::ActivitySnapshot heard = listening_->Look();
        std::vector<CalmRows::Who> ranked;
        for (const audio::ProgramActivity& p : heard.programs) ranked.push_back(p.source);
        CalmList& list = timeline_->Tracks();
        const auto& rows = rows_.Arrange(ranked, mutes_->MutedHere(), heard.now, list.InUse());
        const auto about = [this, now = heard.now, since = heard.recordingSince](const audio::Sound& sound) {
            return AboutSound(sound, since, [&](double at) {
                const ClockTimes t = listening_->Clock(now - at);
                return OnTheClock(t.then, t.now, true);
            });
        };
        list.Sync<TrackRow>(rows, [](const CalmRows::Row& r) { return r.who->program; }, [&](TrackRow& row, const CalmRows::Row& r) {
            const auto at = std::find_if(heard.programs.begin(), heard.programs.end(),
                                         [&](const audio::ProgramActivity& p) { return p.source->program == r.who->program; });
            row.Bind(*r.who, at == heard.programs.end() ? nullptr : &*at, heard, mutes_->Of(r.who->program), about);
            row.onMute = [this, who = r.who] { mutes_->Toggle(who); };
        });
        timeline_->Set(heard.now, heard.recordingSince, !rows.empty(), Tr(anyOutput_ ? Str::NothingYet : Str::NoOutputDevices));
    }

private:
    const std::shared_ptr<Listening> listening_;
    std::unique_ptr<audio::Subscription> record_, outputs_;
    std::optional<ProgramMutes> mutes_;
    CalmRows rows_{0};
    bool anyOutput_ = true;
    Ticker* ticker_ = nullptr;
    Timeline* timeline_ = nullptr;
};

// Says who it was without anybody having to open anything, if there is a record. It never starts one: what is
// recorded can be seen on a panel.
class WhoAction : public SectorAction {
public:
    WhoAction(Shell& shell, std::shared_ptr<Listening> listening) : shell_(shell), listening_(std::move(listening)) {}
    wheel::Item Describe(HWND) override { return WhoSector(listening_->Recording(), listening_->Look()); }
    void Run(HWND) override { shell_.ShowPanel(kId); }

private:
    Shell& shell_;
    const std::shared_ptr<Listening> listening_;
};

}  // namespace

std::unique_ptr<Panel> MakeWhoPanel(Services& services, std::shared_ptr<Listening> listening) {
    return std::make_unique<WhoPanel>(services, std::move(listening));
}

void RegisterWho(Services& services, Actions& actions, Panels& panels, std::shared_ptr<Listening> listening) {
    actions.Add(kId, std::make_unique<WhoAction>(services.shell, listening));
    panels.Add(MakeWhoPanel(services, std::move(listening)));
}

}  // namespace mixbar
