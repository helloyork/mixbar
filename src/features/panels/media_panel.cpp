#include "features/panels/media_panel.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

#include "core/tr.h"
#include "ui/canvas.h"
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/picture.h"
#include "ui/scene.h"

namespace mixbar {

namespace {

using namespace ui;
using media::Command;
using media::Milliseconds;

constexpr wchar_t kPrevious = 0xE892, kNext = 0xE893, kPlay = 0xE768, kPause = 0xE769, kNote = 0xE8D6;

// ---- views

// The cover. Whose piece it is a cover of is its tip.
class Cover : public View {
public:
    Cover() { art_ = &Add<Artwork>(kNote, theme::kRadiusControl); }
    void Set(std::shared_ptr<const media::Cover> source) { art_->SetSource(std::move(source)); }

protected:
    bool TakesPointer() const override { return true; }

private:
    Artwork* art_;
};

// Where things go. The seek bar is along the bottom. Over it are the cover and, beside it, what is playing with the
// buttons under that; with height to spare, the cover is above them, as large as it can be. In a narrow panel the cover
// is smaller, and then there is none: the buttons always have their size.
class MediaView : public View {
public:
    MediaView() {
        cover = &Add<Cover>();
        title = &Add<Label>(L"", TextStyle::Title);
        title->SetWrap(true, 2);
        artist = &Add<Label>(L"", TextStyle::Body);
        artist->SetColor(theme::kTextDim);
        for (Label* l : {title, artist}) l->SetTipWhenTrimmed(true);

        buttons = &Add<Row>(kGap);
        previous = &buttons->Add<IconButton>(kPrevious, 20.0f);
        play = &buttons->Add<IconButton>(kPlay, 24.0f);
        next = &buttons->Add<IconButton>(kNext, 20.0f);
        for (IconButton* b : {previous, play, next}) b->SetRound(true);
        for (IconButton* b : {previous, next}) b->SetSize(kButton, kButton);
        play->SetSize(kPlayButton, kPlayButton);
        play->SetFilled(true);
        previous->SetTip(Tr(Str::Previous));
        next->SetTip(Tr(Str::Next));

        line = &Add<Row>(12.0f);
        position = &line->Add<Label>(L"", TextStyle::Caption);
        seek = &line->Add<Slider>();
        seek->SetGrow(1);
        seek->SetHeight(kLine);
        duration = &line->Add<Label>(L"", TextStyle::Caption);
        duration->SetTextAlign(TextAlign::Far);

        nothing = &Add<Placeholder>(Tr(Str::NothingPlaying));
    }

    // Everything about a piece, or that there is none. Neither, until something is known.
    void Show(bool piece, bool none) {
        for (View* v : std::initializer_list<View*>{cover, title, artist, line, buttons}) v->SetVisible(piece);
        nothing->SetVisible(none);
    }

    std::function<void()> onAttached;

    Cover* cover;
    Label* title;
    Label* artist;
    Row* buttons;
    IconButton* previous;
    IconButton* play;
    IconButton* next;
    Row* line;
    Label* position;
    Slider* seek;
    Label* duration;
    Placeholder* nothing;

    static constexpr float kGap = 8, kButton = 44, kPlayButton = 56, kButtons = 2 * kButton + kPlayButton + 2 * kGap;
    static constexpr float kPad = theme::kPadding;
    static constexpr float kCover = 116, kBeside = 16;  // the cover at the usual size, and from there to the words
    static constexpr float kLine = 24, kOverLine = 8;
    static constexpr float kBottom = kPad - 4;  // the line is higher than what is drawn in it

protected:
    void OnAttached() override { Call(onAttached); }

    void OnLayout() override {
        constexpr float kOverButtons = 14;
        constexpr float kLeastCover = 64;    // a smaller one is none
        constexpr float kLeastWords = 176;   // beside a cover that is larger than usual
        constexpr float kLargeFrom = 160;    // the least cover that is worth being above the words
        const Size size = GetSize();
        const float w = std::max(0.0f, size.w - 2 * kPad);
        nothing->Arrange(LocalBounds());
        line->Arrange({kPad, size.h - kBottom - kLine, w, kLine});
        const float room = std::max(0.0f, size.h - kBottom - kLine - kOverLine);

        const float titleLine = LineHeight(TextStyle::Title), artistLine = LineHeight(TextStyle::Body);
        // What is playing, and the buttons, in the middle of a box.
        const auto place = [&](const Rect& box, TextAlign align) {
            const float below = (artist->Text().empty() ? 0 : artistLine) + kOverButtons + kPlayButton;
            const float most = std::max(titleLine, std::floor((box.h - below) / titleLine) * titleLine);
            const float h = std::min(most, title->Measure({box.w, kUnbounded}).h);
            float y = box.y + std::max(0.0f, std::floor((box.h - h - below) / 2));
            for (Label* l : {title, artist}) l->SetTextAlign(align);
            title->Arrange({box.x, y, box.w, h});
            artist->Arrange({box.x, y + h, box.w, artistLine});
            y += h + below - kPlayButton;
            // The first of the buttons has its glyph, not its edge, where the words begin.
            const float x = align == TextAlign::Center ? box.x + std::floor((box.w - kButtons) / 2) : box.x - (kButton - 20) / 2;
            buttons->Arrange({x, y, kButtons, kPlayButton});
        };

        // Two lines for the title whether it needs them or not: the cover must not change its size with each piece.
        const float words = 2 * titleLine + artistLine + kOverButtons + kPlayButton;
        const float above = std::floor(std::min(w, room - kBeside - words));
        const float beside = std::floor(std::min(room, std::max(std::min(kCover, w - kBeside - kButtons), w - kBeside - kLeastWords)));
        if (above >= kLargeFrom && above > beside) {
            const float y = std::floor((room - above - kBeside - words) / 2);
            cover->Arrange({kPad + std::floor((w - above) / 2), y, above, above});
            place({kPad, y + above + kBeside, w, words}, TextAlign::Center);
        } else if (beside >= kLeastCover) {
            cover->Arrange({kPad, std::floor((room - beside) / 2), beside, beside});
            const float x = beside + kBeside;
            place({kPad + x, 0, w - x, room}, TextAlign::Near);
        } else {
            cover->Arrange({});
            place({kPad, 0, w, room}, TextAlign::Center);
        }
    }
};

// ---- the panel

// The piece a hand on the slider means.
struct Piece {
    media::PlayerRef ref;
    std::wstring title, artist;
    Milliseconds duration{0};
    explicit Piece(const media::Player& p) : ref(p.ref), title(p.title), artist(p.artist), duration(p.duration) {}
    bool operator==(const Piece&) const = default;
};

class MediaPanel : public Panel {
public:
    MediaPanel(Services& services, std::shared_ptr<PlayerControl> players,
               std::function<media::Clock::time_point()> clock)
        : Panel(services, {.id = L"media",
                           .title = Str::Media,
                           .glyph = kNote,
                           .intent = Intent::Control,
                           .size = {380, 199},
                           .least = {216, 199},
                           .openAtFirst = true}),
          players_(std::move(players)),
          clock_(std::move(clock)) {}

    std::unique_ptr<View> CreateView() override {
        auto view = std::make_unique<MediaView>();
        view_ = view.get();
        view_->Show(false, false);
        view_->onAttached = [this] { Wait(); };
        view_->previous->onClick = [this] { Tell(Command::Previous); };
        view_->next->onClick = [this] { Tell(Command::Next); };
        view_->play->onClick = [this] { players_->PlayPause(services_.shell.Foreground()); };
        view_->seek->onChange = [this](float) { ShowPosition(); };
        view_->seek->onCommit = [this](float value) { Seek(value); };
        alive_ = std::make_shared<int>(0);
        // The covers are read from the players, so they are only asked for while there is something to show them.
        subscription_ = players_->Subscribe(media::Detail::Covers, [this](const media::State&) { Refresh(); });
        return view;
    }

    std::unique_ptr<View> CreateBar() override {
        auto choice = std::make_unique<DropDown>();
        choice_ = choice.get();
        choice_->SetCompact(true);
        choice_->SetMaxWidth(180);
        choice_->SetVisible(false);
        choice_->onSelect = [this](int index) {
            if (index < 0 || index >= static_cast<int>(ids_.size())) return;
            players_->Choose(ids_[index]);
            Refresh();
        };
        return choice;
    }

    void DestroyView() override {
        subscription_.reset();
        alive_.reset();
        if (Scene* scene = view_->GetScene()) scene->Cancel(timer_);
        timer_ = 0;
        piece_.reset();
        sought_.reset();
        view_ = nullptr;
        choice_ = nullptr;
    }

    void Refresh() override {
        if (!view_) return;
        ShowChoices();
        if (!players_->Now().known) return;
        const media::Player* player = players_->Current();
        view_->Show(player != nullptr, player == nullptr);
        if (player) ShowPiece(*player);
        else ShowNothing();
    }

private:
    // ---- what is playing

    void ShowPiece(const media::Player& p) {
        if (const Piece now(p); piece_ != now) {
            piece_ = now;
            sought_.reset();
            // Another piece has begun under the hand that was choosing a place in the last one.
            if (view_->seek->Pressed()) view_->seek->SetEnabled(false);
        }
        // It has said something since: from now on it is right again, wherever it went.
        if (sought_ && (p.asOf != sought_->asOf || p.position != sought_->position)) sought_.reset();

        view_->title->SetText(!p.title.empty() ? p.title : !p.artist.empty() ? p.artist : p.name);
        view_->artist->SetText(!p.title.empty() ? p.artist : L"");
        view_->cover->Set(p.cover);
        view_->cover->SetTip(p.name);

        const media::PlayPause will = media::PlayPauseFor(&p);
        view_->play->SetGlyph(will == media::PlayPause::Pause ? kPause : kPlay);
        view_->play->SetTip(Tr(will == media::PlayPause::Pause ? Str::Pause : Str::Play));
        view_->play->SetEnabled(will != media::PlayPause::Nothing);
        view_->previous->SetEnabled(media::Accepts(p, Command::Previous));
        view_->next->SetEnabled(media::Accepts(p, Command::Next));
        // Without an end there is no bar. Its room stays: many players know the end a moment later than the title.
        const bool timed = p.duration.count() > 0;
        view_->seek->SetVisible(timed);
        view_->duration->SetVisible(timed);
        view_->seek->SetEnabled(timed && p.can.seek);
        view_->duration->SetText(timed ? media::FormatTime(p.duration) : L"");
        // As wide as the end is: the bar must not move with the digits of the position.
        TextBlock end(view_->duration->Text(), TextStyle::Caption);
        const float width = std::max(p.duration >= std::chrono::hours(1) ? 42.0f : 28.0f, std::ceil(end.Measure(kUnbounded).w));
        view_->duration->SetWidth(width);
        view_->position->SetWidth(timed ? width : 100.0f);
        ShowPosition();
        Wait();
    }

    Milliseconds Position(const media::Player& p) const {
        if (!sought_) return media::PositionAt(p, clock_());
        media::Player there = p;  // where it was sent, until it says where it is
        there.position = sought_->to;
        there.asOf = sought_->at;
        return media::PositionAt(there, clock_());
    }

    void ShowPosition() {
        const media::Player* p = players_->Current();
        if (!p) return;
        const bool timed = p->duration.count() > 0;
        if (!view_->seek->Pressed())
            view_->seek->SetValue(timed ? static_cast<float>(static_cast<double>(Position(*p).count()) / p->duration.count()) : 0);
        const bool said = timed || p->position.count() > 0 || p->asOf != media::Clock::time_point{};
        // Held, the slider says where letting go of it would lead.
        view_->position->SetText(!said ? L""
                                       : media::FormatTime(view_->seek->Pressed() ? At(view_->seek->Value(), *p) : Position(*p)));
    }

    static Milliseconds At(float value, const media::Player& p) {
        return Milliseconds(std::llround(static_cast<double>(value) * p.duration.count()));
    }

    void Seek(float value) {
        const media::Player* p = players_->Current();
        if (!p || p->duration.count() <= 0 || piece_ != Piece(*p)) return;
        sought_ = Sought{At(value, *p), clock_(), p->position, p->asOf, ++seeks_};
        const media::PlayerRef ref = p->ref;
        players_->SendTo(&ref, Command::Seek, services_.shell.Foreground(), sought_->to,
                         [this, turn = seeks_, alive = std::weak_ptr<int>(alive_)](bool worked) {
                             if (worked || alive.expired() || !sought_ || sought_->turn != turn) return;
                             sought_.reset();
                             ShowPosition();
                         });
        ShowPosition();
        Wait();
    }

    void Tell(Command command) {
        const media::Player* p = players_->Current();
        if (!p) return;
        const media::PlayerRef ref = p->ref;
        players_->SendTo(&ref, command, services_.shell.Foreground());
    }

    // Until the next whole second of the piece: a fixed beat would now and then show one second twice and leave out
    // the next.
    void Wait() {
        Scene* scene = view_->GetScene();
        if (!scene) return;  // the view has yet to get there, and says so when it does
        scene->Cancel(timer_);
        timer_ = 0;
        const media::Player* p = players_->Current();
        if (!p || p->playback != media::Playback::Playing) return;
        const double rest = static_cast<double>(1000 - Position(*p).count() % 1000) / 1000 / (p->rate > 0 ? p->rate : 1);
        timer_ = scene->After(std::max(rest + 0.01, 0.4), [this, alive = std::weak_ptr<int>(alive_)] {
            if (alive.expired()) return;
            ShowPosition();
            Wait();
        });
    }

    void ShowNothing() {
        piece_.reset();
        sought_.reset();
        Wait();
    }

    // ---- which player

    // Auto, then every program that plays something; and the chosen one, also when it does not run. Not there at all
    // when it would make no difference.
    void ShowChoices() {
        if (!choice_) return;
        std::vector<std::pair<std::wstring, std::wstring>> programs;  // name, id
        const std::wstring& chosen = players_->Chosen();
        bool running = chosen.empty();
        for (const media::Player& p : players_->Now().players) {
            if (std::any_of(programs.begin(), programs.end(), [&](const auto& q) { return q.second == p.ref.id; })) continue;
            programs.emplace_back(p.name, p.ref.id);
            names_[p.ref.id] = p.name;
            running |= p.ref.id == chosen;
        }
        if (!running) programs.emplace_back(NameOf(chosen), chosen);
        std::sort(programs.begin(), programs.end());
        ids_ = {L""};
        std::vector<Choice> choices{{Tr(Str::Auto)}};
        int selected = 0;
        for (const auto& [name, id] : programs) {
            if (id == chosen) selected = static_cast<int>(ids_.size());
            ids_.push_back(id);
            choices.push_back({name});
        }
        choice_->SetVisible(programs.size() > 1 || !chosen.empty());
        choice_->SetChoices(std::move(choices));
        choice_->SetSelected(selected);
    }

    // The id without ".exe" until the real name has been found.
    std::wstring NameOf(const std::wstring& id) {
        const auto [it, asked] = names_.try_emplace(id, id.ends_with(L".exe") ? id.substr(0, id.size() - 4) : id);
        if (asked)
            players_->FindName(id, [this, id, self = std::weak_ptr<int>(self_)](const std::wstring& name) {
                if (self.expired() || name.empty()) return;
                names_[id] = name;
                Refresh();
            });
        return it->second;
    }

    const std::shared_ptr<PlayerControl> players_;
    const std::function<media::Clock::time_point()> clock_;
    std::map<std::wstring, std::wstring> names_;  // of programs, by id
    const std::shared_ptr<int> self_ = std::make_shared<int>(0);  // as long as the panel is there

    // Only with a view.
    MediaView* view_ = nullptr;
    DropDown* choice_ = nullptr;  // on the title bar
    std::shared_ptr<int> alive_;
    std::shared_ptr<void> subscription_;
    std::vector<std::wstring> ids_;  // what the choices stand for; the first is Auto
    std::optional<Piece> piece_;
    struct Sought {
        Milliseconds to;
        media::Clock::time_point at;
        // What the player had last said at that moment.
        Milliseconds position;
        media::Clock::time_point asOf;
        int turn;
    };
    std::optional<Sought> sought_;
    int seeks_ = 0;
    Scene::Timer timer_ = 0;
};

}  // namespace

std::unique_ptr<Panel> MakeMediaPanel(Services& services, std::shared_ptr<PlayerControl> players,
                                      std::function<media::Clock::time_point()> clock) {
    return std::make_unique<MediaPanel>(services, std::move(players), std::move(clock));
}

}  // namespace mixbar
