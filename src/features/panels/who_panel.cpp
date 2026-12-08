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
constexpr wchar_t kHistory = 0xE81C, kSpeakers = 0xE7F5;

// A sound that began this soon after recording did was there before, for all we know.
constexpr double kFromTheStart = 250;
// How long a panel that was just opened says that it has only begun.
constexpr double kJustOpened = 10000;

}  // namespace

// ---------------------------------------------------------------- the words

std::wstring WhenHeard(const audio::Sound& last, double now, double recordingSince) {
    const bool cutOff = last.from - recordingSince < kFromTheStart;  // nobody knows how long it really was
    if (last.going) {
        if (cutOff) return L"一直在响";
        return now - last.from < 1000 ? L"正在响" : L"正在响，已 " + LastedSoFar(now - last.from);
    }
    return Ago(now - last.to) + (cutOff ? L"停止" : L"，响了 " + Lasted(last.to - last.from));
}

NoteWords NobodyHeard(double recordedMs, bool anyOutput) {
    if (!anyOutput) return {L"没有输出设备", L"接上耳机或音箱后，这里会显示哪个程序在什么时候出过声。"};
    const std::wstring stay = L"让面板开着（可以收起叠层），之后有程序出声，这里会显示是谁、什么时候、响了多久。";
    if (recordedMs < kJustOpened) return {L"从现在开始记录", L"打开面板之前的声音没有记录。" + stay};
    if (recordedMs < MinuteStrip::kSpan) return {L"还没有程序出声", L"已经记录了 " + LastedSoFar(recordedMs) + L"。" + stay};
    return {L"最近 1 分钟没有程序出声", L"独占输出设备的程序（部分播放器和音频软件）不经过 Windows 的混音，这里看不到。"};
}

NoteWords WhoRecords(double recordedMs, const std::wstring& began, bool shared, bool anyOutput) {
    NoteWords words;
    if (!anyOutput) words.title = kNoOutputNow;
    else if (recordedMs < MinuteStrip::kSpan) words.title = began + L" 开始记录，之前的没有记录";
    else words.title = L"正在记录，" + began + L" 开始";
    words.text = L"只记各程序的响度和时间，不录声音内容，只保留最近 1 分钟。收起叠层后继续记录，";
    words.text += shared ? L"关闭面板后，「持续噪音源」仍在使用这份记录。" : L"关闭面板就停止并清空。";
    return words;
}

wheel::Item WhoSector(bool recording, const audio::ActivitySnapshot& heard) {
    wheel::Item item{L"刚才是谁", kHistory};
    item.detail = !recording ? L"未开启" : heard.programs.empty() ? L"没有声音" : heard.programs.front().source->name;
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

std::vector<MinuteStrip::Mark> MinuteStrip::Marks(const std::vector<audio::Sound>& sounds, double now, int least) const {
    std::vector<Mark> marks;
    for (const audio::Sound& s : sounds) {
        const int from = std::max(0, X(s.from, now)), to = s.going ? pixels : std::min(pixels, X(s.to, now) + 1);
        if (to <= 0) continue;
        Mark m;
        m.w = std::min(std::max(to - from, least), pixels);
        m.x = std::min(from, pixels - m.w);
        m.loud = LoudnessShare(s.loudest);
        if (!marks.empty()) marks.back().w = std::clamp(m.x - 1 - marks.back().x, 1, marks.back().w);
        marks.push_back(m);
    }
    return marks;
}

// ---------------------------------------------------------------- the views

namespace {

// One program's last minute.
class Lane : public View {
public:
    // `latest`: its last sound is the last that anybody began.
    void Set(const std::vector<audio::Sound>& sounds, double now, double recordingSince, bool latest, bool muted) {
        sounds_ = sounds;
        now_ = now;
        since_ = recordingSince;
        latest_ = latest;
        muted_ = muted;
        Update();
    }

protected:
    Size OnMeasure(Size) override { return {120, 24}; }
    void OnLayout() override { Update(); }

    void Paint(Canvas& canvas) override {
        const float px = canvas.Pixel(), h = Bounds().h;
        const Rect known{shown_.known * px, 0, Bounds().w - shown_.known * px, h};
        PaintUnknown(canvas, {0, 0, known.x, h});
        canvas.Fill(known, 3, White(0.05f));
        for (int quarter = 1; quarter < 4; ++quarter)
            canvas.Fill({canvas.Snap(Bounds().w * quarter / 4), 0, canvas.Hairline(), h}, 0, White(0.07f));
        const theme::AccentColors& accent = theme::Accent();
        for (size_t i = 0; i < shown_.marks.size(); ++i) {
            const MinuteStrip::Mark& m = shown_.marks[i];
            const bool answer = shown_.latest && i + 1 == shown_.marks.size();
            const float top = canvas.Snap(h - std::max(kLowest, m.loud * h));
            const Color color = shown_.muted ? White(0.30f) : answer ? accent.bright : accent.fill.Alpha(0.72f);
            canvas.Fill({m.x * px, top, m.w * px, h - top}, 1.5f, color);
        }
    }

private:
    static constexpr float kLowest = 5, kNarrowest = 3;

    struct Shown {
        int known = 0;  // where it begins, in pixels
        std::vector<MinuteStrip::Mark> marks;
        bool latest = false, muted = false;
        bool operator==(const Shown&) const = default;
    };

    // Time goes by several times as often as anything here changes: draw only then.
    void Update() {
        const MinuteStrip strip{static_cast<int>(std::lround(Bounds().w * Scale()))};
        if (strip.pixels <= 0) return;
        Shown now{std::clamp(strip.X(since_, now_), 0, strip.pixels),
                  strip.Marks(sounds_, now_, static_cast<int>(std::lround(kNarrowest * Scale()))), latest_, muted_};
        if (now == shown_) return;
        shown_ = std::move(now);
        Invalidate();
    }

    std::vector<audio::Sound> sounds_;
    double now_ = 0, since_ = 0;
    bool latest_ = false, muted_ = false;
    Shown shown_;
};

// What the lanes measure time with, above them and just as wide.
class Axis : public View {
public:
    Axis() {
        ago_[0].SetText(L"1 分钟前");
        ago_[1].SetText(L"30 秒前");
        now_.SetText(L"现在");
        began_.SetText(L"开始记录");
        for (TextBlock* t : {&ago_[0], &ago_[1], &now_, &began_}) t->SetStyle(TextStyle::Caption);
    }

    void Set(double now, double recordingSince) {
        at_ = now;
        since_ = recordingSince;
        Update();
    }
    // Seconds until the lanes move.
    double UntilTheyMove() const { return pixels_ > 0 ? MinuteStrip{pixels_}.UntilItMoves(at_) / 1000 : 0.1; }

protected:
    Size OnMeasure(Size) override { return {120, 26}; }
    void OnLayout() override {
        pixels_ = static_cast<int>(std::lround(Bounds().w * Scale()));
        Update();
    }
    void Paint(Canvas& canvas) override {
        const float w = Bounds().w, h = Bounds().h, top = 5;
        // Where recording began says more than what time that was, so the other words make room for it.
        Rect taken{w, 0, 0, h};
        if (known_ > 0) {
            const float x = known_ * canvas.Pixel(), words = began_.Measure(kUnbounded).w;
            const float left = std::clamp(canvas.Snap(x - words / 2), 0.0f, w - words);
            taken = {left - 8, 0, words + 16, h};
            if (left + words < w - now_.Measure(kUnbounded).w - 6) {
                canvas.Text(began_, {left, top}, words, theme::kText);
                canvas.Fill({canvas.Snap(std::min(x, w - canvas.Hairline())), h - 4, canvas.Hairline(), 4}, 0, theme::kText);
            } else {
                taken = {w, 0, 0, h};
            }
        }
        const auto label = [&](TextBlock& text, float x, float align, Color color) {
            const float words = text.Measure(kUnbounded).w, left = canvas.Snap(x - words * align);
            if (left < taken.Right() && left + words > taken.x && taken.w > 0) return;
            canvas.Text(text, {left, top}, words, color);
            canvas.Fill({canvas.Snap(std::min(x, w - canvas.Hairline())), h - 4, canvas.Hairline(), 4}, 0, color);
        };
        label(ago_[0], 0, 0, theme::kTextFaint);
        label(ago_[1], w / 2, 0.5f, theme::kTextFaint);
        label(now_, w, 1, theme::kTextDim);
    }

private:
    void Update() {
        if (pixels_ <= 0) return;
        const int known = std::clamp(MinuteStrip{pixels_}.X(since_, at_), 0, pixels_);
        if (known == known_) return;
        known_ = known;
        Invalidate();
    }

    TextBlock ago_[2], now_, began_;
    double at_ = 0, since_ = 0;
    int pixels_ = 0;
    int known_ = 0;  // where that begins, in pixels
};

class WhoRow : public HeardRow {
public:
    WhoRow() {
        when_ = &NameLine().Add<Label>(L"", TextStyle::Caption);
        lane_ = &Middle().Add<Lane>();
        lane_->SetMargin({0, 4, 0, 0});
    }
    // `heard` is null for one that has not been in the last minute and is still shown.
    void Bind(const audio::Source& who, const audio::ProgramActivity* heard, const audio::ActivitySnapshot& all,
              ProgramMutes::State mute) {
        HeardRow::Bind(who, mute);
        const bool muted = mute == ProgramMutes::State::Muted;
        const bool latest = heard && heard == all.programs.data();
        when_->SetText(heard ? WhenHeard(heard->sounds.back(), all.now, all.recordingSince) : muted ? L"已静音" : L"超过 1 分钟前");
        when_->SetColor(latest && !muted ? theme::Accent().bright : theme::kTextDim);
        lane_->Set(heard ? heard->sounds : std::vector<audio::Sound>(), all.now, all.recordingSince, latest, muted);
        SetCurrent(latest);
    }

private:
    Label* when_;
    Lane* lane_;
};

class WhoPanel : public Panel {
public:
    WhoPanel(Services& services, std::shared_ptr<Listening> listening)
        : Panel(services, {.id = kId,
                           .title = L"刚才是谁",
                           .glyph = kHistory,
                           .intent = Intent::Diagnose,
                           .size = {440, 420},
                           .least = {340, 260}}),
          listening_(std::move(listening)) {}

    void Start() override {
        mutes_.emplace(listening_->Sessions(), services_.notices);
        // What was just heard is there at once, and not when the lanes move next.
        record_ = listening_->Record([this] {
            if (view_.ticker) view_.ticker->Soon();
        });
    }
    void Stop() override {
        record_.reset();
        mutes_.reset();
        rows_ = CalmRows(0);
    }

    std::unique_ptr<View> CreateView() override {
        auto root = std::make_unique<Column>();
        view_.ticker = &root->Add<Ticker>([this] {
            if (!view_.list) return 1.0;
            Refresh();
            return view_.list->Visible() ? std::max(view_.axis->UntilTheyMove(), 1 / 30.0) : 1.0;
        });
        view_.axis = &root->Add<Axis>();
        view_.axis->SetMargin({8 + HeardRow::kLeft, 0, 8 + HeardRow::kRight, 0});
        view_.list = &root->Add<CalmList>();
        view_.list->SetGrow(1);
        view_.list->Content().SetPadding({8, 2, 8, 8});
        view_.empty = &root->Add<Placeholder>();
        view_.empty->SetGrow(1);
        root->Add<Divider>();
        view_.note = &root->Add<RecordingNote>();
        const auto news = [this] {
            if (view_.ticker) view_.ticker->Soon();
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
        view_ = {};
    }

    void Refresh() override {
        const audio::ActivitySnapshot heard = listening_->Look();
        const double recorded = heard.now - heard.recordingSince;
        std::vector<CalmRows::Who> ranked;
        for (const audio::ProgramActivity& p : heard.programs) ranked.push_back(p.source);
        const auto& rows = rows_.Arrange(ranked, mutes_->MutedHere(), heard.now, view_.list->InUse());

        view_.axis->SetVisible(!rows.empty());
        view_.list->SetVisible(!rows.empty());
        view_.empty->SetVisible(rows.empty());
        view_.axis->Set(heard.now, heard.recordingSince);
        view_.list->Sync<WhoRow>(rows, [](const CalmRows::Row& r) { return r.who->program; }, [&](WhoRow& row, const CalmRows::Row& r) {
            const auto at = std::find_if(heard.programs.begin(), heard.programs.end(),
                                         [&](const audio::ProgramActivity& p) { return p.source->program == r.who->program; });
            row.Bind(*r.who, at == heard.programs.end() ? nullptr : &*at, heard, mutes_->Of(r.who->program));
            row.onMute = [this, who = r.who] { mutes_->Toggle(who); };
        });
        if (rows.empty()) {
            const NoteWords nobody = NobodyHeard(recorded, anyOutput_);
            view_.empty->Set(anyOutput_ ? kHistory : kSpeakers, nobody.title, nobody.text);
        }
        const ClockTimes clock = listening_->Clock(recorded);
        const NoteWords words = WhoRecords(recorded, OnTheClock(clock.then, clock.now, true), listening_->Shared(), anyOutput_);
        view_.note->Set(words.title, words.text, anyOutput_);
    }

private:
    const std::shared_ptr<Listening> listening_;
    std::unique_ptr<audio::Subscription> record_, outputs_;
    std::optional<ProgramMutes> mutes_;
    CalmRows rows_{0};
    bool anyOutput_ = true;
    struct {
        Ticker* ticker = nullptr;
        Axis* axis = nullptr;
        CalmList* list = nullptr;
        Placeholder* empty = nullptr;
        RecordingNote* note = nullptr;
    } view_;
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
