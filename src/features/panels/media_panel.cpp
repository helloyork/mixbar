#include "features/panels/media_panel.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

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

// The one button of the panel that is always meant.
class PlayButton : public Pressable {
public:
    PlayButton() { SetSize(40, 40); }
    void SetGlyph(wchar_t glyph) {
        if (glyph == glyph_) return;
        glyph_ = glyph;
        Invalidate();
    }

protected:
    void Paint(Canvas& canvas) override {
        const theme::AccentColors& accent = theme::Accent();
        const Rect r = LocalBounds();
        canvas.Fill(r, r.w / 2, Down() ? Mix(accent.fill, Black(1), 0.14f) : Lighten(accent.fill, 0.05f * Light()));
        canvas.GlyphInTheMiddle(glyph_, r, theme::kIcon, accent.onFill);
    }

private:
    wchar_t glyph_ = kPlay;
};

// Where things go. The choice of player keeps its place at the bottom, whatever is playing or not. Above it, the
// cover is beside the words; with height to spare it is as large as it can be, and the words are under it.
class MediaView : public View {
public:
    MediaView() {
        cover = &Add<Artwork>(kNote, theme::kRadiusControl);
        title = &Add<Label>(L"", TextStyle::Title);
        title->SetWrap(true, 2);
        artist = &Add<Label>(L"", TextStyle::Body);
        artist->SetColor(White(0.72f));
        player = &Add<Label>(L"", TextStyle::Caption);

        line = &Add<Row>(10.0f);
        position = &line->Add<Label>(L"", TextStyle::Caption);
        seek = &line->Add<Slider>();
        seek->SetGrow(1);
        seek->SetHeight(24);
        duration = &line->Add<Label>(L"", TextStyle::Caption);
        duration->SetTextAlign(TextAlign::Far);

        buttons = &Add<Row>(14.0f);
        previous = &buttons->Add<IconButton>(kPrevious);
        play = &buttons->Add<PlayButton>();
        next = &buttons->Add<IconButton>(kNext);
        for (IconButton* b : {previous, next}) b->SetSize(36, 36);

        nothing = &Add<Placeholder>();
        choice = &Add<Row>(12.0f);
        choice->Add<Label>(L"播放器", TextStyle::Caption);
        players = &choice->Add<DropDown>();
        players->SetGrow(1);
    }

    // Everything about a piece, and the sentence that is there without one. Neither, until something is known.
    void Show(bool piece, bool sentence) {
        for (View* v : std::initializer_list<View*>{cover, title, artist, player, line, buttons}) v->SetVisible(piece);
        nothing->SetVisible(sentence);
    }

    std::function<void()> onAttached;

    Artwork* cover;
    Label* title;
    Label* artist;
    Label* player;
    Row* line;
    Label* position;
    Slider* seek;
    Label* duration;
    Row* buttons;
    IconButton* previous;
    PlayButton* play;
    IconButton* next;
    Placeholder* nothing;
    Row* choice;
    DropDown* players;

protected:
    void OnAttached() override { Call(onAttached); }

    void OnLayout() override {
        constexpr float kPad = theme::kPadding, kLine = 24, kButtons = 40, kChoice = theme::kControlHeight;
        constexpr float kBeside = 84;        // the cover next to the words
        constexpr float kLargeFrom = 120;    // and the least that is worth putting it over them
        const Size size = GetSize();
        const float w = std::max(0.0f, size.w - 2 * kPad);
        const float bottom = size.h - kPad - kChoice;
        choice->Arrange({kPad, bottom, w, kChoice});
        nothing->Arrange({0, 0, size.w, std::max(0.0f, bottom)});

        // What is left for the cover and the words.
        const float room = bottom - 10 - kButtons - 4 - kLine - 8 - kPad;
        const bool hasArtist = !artist->Text().empty();
        const auto words = [&](float width) {
            return title->Measure({width, kUnbounded}).h + (hasArtist ? 2 + LineHeight(TextStyle::Body) : 0) + 3 +
                   LineHeight(TextStyle::Caption);
        };
        const auto place = [&](float x, float y, float width, TextAlign align) {
            for (Label* l : {title, artist, player}) l->SetTextAlign(align);
            const float h = title->Measure({width, kUnbounded}).h;
            title->Arrange({x, y, width, h});
            y += h;
            artist->Arrange(hasArtist ? Rect{x, y + 2, width, LineHeight(TextStyle::Body)} : Rect{});
            if (hasArtist) y += 2 + LineHeight(TextStyle::Body);
            player->Arrange({x, y + 3, width, LineHeight(TextStyle::Caption)});
        };
        // Two lines whether the title needs them or not: the cover must not change its size with each piece.
        const float most = 2 * LineHeight(TextStyle::Title) + 2 + LineHeight(TextStyle::Body) + 3 + LineHeight(TextStyle::Caption);
        const float large = std::floor(std::min(w, room - 12 - most));
        float y = kPad;
        if (large >= kLargeFrom) {
            y += std::floor((room - large - 12 - most) / 2);
            cover->Arrange({std::floor((size.w - large) / 2), y, large, large});
            y += large + 12;
            place(kPad, y, w, TextAlign::Center);
            y += most;
        } else {
            const float side = std::clamp(room, 40.0f, kBeside);
            y += std::max(0.0f, std::floor((room - side) / 2));
            cover->Arrange({kPad, y, side, side});
            const float x = kPad + side + 14, width = std::max(0.0f, size.w - kPad - x);
            place(x, y + std::max(0.0f, std::floor((side - words(width)) / 2)), width, TextAlign::Near);
            y += side;
        }
        line->Arrange({kPad, y + 8, w, kLine});
        const float across = buttons->Measure({w, kButtons}).w;
        buttons->Arrange({std::floor((size.w - across) / 2), y + 8 + kLine + 4, across, kButtons});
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
                           .title = L"媒体",
                           .glyph = kNote,
                           .intent = Intent::Control,
                           .size = {360, 290},
                           .least = {260, 290},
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
        view_->players->onSelect = [this](int index) {
            if (index < 0 || index >= static_cast<int>(ids_.size())) return;
            players_->Choose(ids_[index]);
            Refresh();
        };
        alive_ = std::make_shared<int>(0);
        // The covers are read from the players, so they are only asked for while there is something to show them.
        subscription_ = players_->Subscribe(media::Detail::Covers, [this](const media::State&) { Refresh(); });
        return view;
    }

    void DestroyView() override {
        subscription_.reset();
        alive_.reset();
        if (Scene* scene = view_->GetScene()) scene->Cancel(timer_);
        timer_ = 0;
        piece_.reset();
        sought_.reset();
        view_ = nullptr;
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

        const bool named = !p.title.empty() || !p.artist.empty();
        view_->title->SetText(!p.title.empty() ? p.title : named ? p.artist : L"没有曲目信息");
        view_->title->SetColor(named ? theme::kText : theme::kTextDim);
        view_->artist->SetText(!p.title.empty() ? p.artist : L"");
        view_->player->SetText(p.name);
        view_->cover->SetSource(p.cover);

        const media::PlayPause will = media::PlayPauseFor(&p);
        view_->play->SetGlyph(will == media::PlayPause::Pause ? kPause : kPlay);
        view_->play->SetEnabled(will != media::PlayPause::Nothing);
        view_->previous->SetEnabled(media::Accepts(p, Command::Previous));
        view_->next->SetEnabled(media::Accepts(p, Command::Next));
        view_->seek->SetEnabled(p.can.seek && p.duration.count() > 0);
        const float width = p.duration >= std::chrono::hours(1) ? 46.0f : 32.0f;
        view_->position->SetWidth(width);
        view_->duration->SetWidth(width);
        view_->duration->SetText(p.duration.count() > 0 ? media::FormatTime(p.duration) : L"--:--");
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
        view_->position->SetText(!said ? L"--:--"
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
        if (const std::wstring& chosen = players_->Chosen(); chosen.empty())
            view_->nothing->Set(kNote, L"没有正在播放的内容", L"播放音乐或视频后会出现在这里。");
        else
            view_->nothing->Set(kNote, NameOf(chosen) + L" 没有可播放的内容", L"打开它，或在下面改选其他播放器。");
    }

    // ---- which player

    // 「自动」, then every program that plays something; and the chosen one, also when it does not run.
    void ShowChoices() {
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
        std::vector<Choice> choices{{L"自动"}};
        int selected = 0;
        for (const auto& [name, id] : programs) {
            if (id == chosen) selected = static_cast<int>(ids_.size());
            ids_.push_back(id);
            choices.push_back({name});
        }
        view_->players->SetChoices(std::move(choices));
        view_->players->SetSelected(selected);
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
    std::shared_ptr<int> alive_;
    std::shared_ptr<void> subscription_;
    std::vector<std::wstring> ids_;  // what the choices stand for; the first is 「自动」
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
