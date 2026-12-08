#include "features/panels/noise_panel.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <utility>

#include "core/log.h"
#include "features/panels/panel_parts.h"

namespace mixbar {

using namespace ui;

namespace {

constexpr wchar_t kLoud = 0xE995, kQuiet = 0xE992, kSpeakers = 0xE7F5;  // Volume3, Volume0, Speakers

// How long one that has fallen silent keeps its place, after the two seconds it takes to count as silent.
constexpr double kStay = 6000;

// One that is unmuted sounds again at once, but the meters and the record are up to this far behind.
constexpr double kMetersBehind = 500;

constexpr double kFromTheStart = 1000;  // began this soon after recording did: it was there before

}  // namespace

// ---------------------------------------------------------------- the words

std::wstring HowLongItSounds(const audio::ProgramActivity& p, double now, double recordingSince,
                             const std::function<std::wstring(double)>& clock) {
    const std::wstring lasted = LastedSoFar(now - p.since);
    if (!p.steady) return now - p.since < 1000 ? L"刚开始响" : L"响了 " + lasted;
    if (p.since - recordingSince < kFromTheStart) return L"至少从 " + clock(p.since) + L" 起一直在响，已 " + lasted;
    return clock(p.since) + L" 起一直在响，已 " + lasted;
}

std::wstring Decibels(float heard) {
    return heard > 0 ? Fmt(L"%d dB", static_cast<int>(std::lround(20 * std::log10(heard)))) : std::wstring();
}

NoteWords NothingSounds(bool anyOutput) {
    if (!anyOutput) return {L"没有输出设备", L"接上耳机或音箱后，这里会列出正在出声的程序。"};
    return {L"现在没有程序出声", L"出声的程序按响度排在这里，连续响 10 秒以上的会标出从几点开始。独占输出设备的程序看不到。"};
}

NoteWords NoiseRecords(const std::wstring& began, bool shared, bool anyOutput) {
    NoteWords words{anyOutput ? L"正在记录，" + began + L" 开始" : std::wstring(kNoOutputNow), L"只记各程序的响度，不录声音内容。收起叠层后继续记录，"};
    words.text += shared ? L"关闭面板后，「刚才是谁」仍在使用这份记录。" : L"关闭面板就停止，再打开时从头计时。";
    return words;
}

// ---------------------------------------------------------------- the views

namespace {

// How loud, as a bar. What it is given has been smoothed already.
class Meter : public View {
public:
    void Set(float share, bool strong) {
        if (std::fabs(share - share_) * Bounds().w * Scale() < 0.5f && strong == strong_ && (share > 0) == (share_ > 0)) return;
        share_ = share;
        strong_ = strong;
        Invalidate();
    }

protected:
    Size OnMeasure(Size) override { return {80, 6}; }
    void Paint(Canvas& canvas) override {
        const Rect r = LocalBounds();
        canvas.Fill(r, r.h / 2, theme::kTrack);
        if (share_ <= 0) return;
        const theme::AccentColors& accent = theme::Accent();
        const Rect lit{0, 0, std::max(r.h, canvas.Snap(r.w * share_)), r.h};
        if (strong_) canvas.FillHorizontal(lit, r.h / 2, accent.fill, accent.bright, 0, r.w);
        else canvas.Fill(lit, r.h / 2, accent.fill.Alpha(0.72f));
    }

private:
    float share_ = 0;
    bool strong_ = false;
};

class NoiseRow : public HeardRow {
public:
    NoiseRow() {
        level_ = &NameLine().Add<Label>(L"", TextStyle::Caption);
        meter_ = &Middle().Add<Meter>();
        meter_->SetMargin({0, 4, 0, 5});
        words_ = &Middle().Add<Label>(L"", TextStyle::Caption);
    }
    void Bind(const audio::Source& who, ProgramMutes::State mute, const audio::ProgramActivity* sounding, const std::wstring& words) {
        HeardRow::Bind(who, mute);
        const bool steady = sounding && sounding->steady;
        meter_->Set(sounding ? std::max(LoudnessShare(sounding->loudness), 0.01f) : 0, steady);
        // A number that changes ten times a second cannot be read. Less than 1 dB is nothing anybody hears.
        const float level = sounding ? sounding->loudness : 0;
        if (level <= 0 || said_ <= 0 || std::fabs(20 * std::log10(level / said_)) >= 1) {
            said_ = level;
            level_->SetText(Decibels(level));
        }
        words_->SetText(words);
        words_->SetColor(steady ? theme::Accent().bright : theme::kTextDim);
        SetCurrent(steady);
    }

private:
    float said_ = 0;
    Label* level_;
    Meter* meter_;
    Label* words_;
};

class NoisePanel : public Panel {
public:
    NoisePanel(Services& services, std::shared_ptr<Listening> listening)
        : Panel(services, {.id = L"noise",
                           .title = L"持续噪音源",
                           .glyph = kLoud,
                           .intent = Intent::Diagnose,
                           .size = {380, 400},
                           .least = {300, 260}}),
          listening_(std::move(listening)) {}

    void Start() override {
        mutes_.emplace(listening_->Sessions(), services_.notices);
        // While something sounds the panel looks ten times a second anyway.
        record_ = listening_->Record([this] {
            if (view_.ticker && !view_.list->Visible()) view_.ticker->Soon();
        });
    }
    void Stop() override {
        record_.reset();
        mutes_.reset();
        rows_ = CalmRows(kStay);
        muted_.clear();
    }

    std::unique_ptr<View> CreateView() override {
        auto root = std::make_unique<Column>();
        view_.ticker = &root->Add<Ticker>([this] {
            if (!view_.list) return 1.0;
            Refresh();
            return view_.list->Visible() ? 0.1 : 1.0;
        });
        view_.list = &root->Add<CalmList>();
        view_.list->SetGrow(1);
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
        std::vector<CalmRows::Who> ranked;
        for (size_t i : heard.loudest) ranked.push_back(heard.programs[i].source);
        const auto& rows = rows_.Arrange(ranked, mutes_->MutedHere(), heard.now, view_.list->InUse());

        view_.list->SetVisible(!rows.empty());
        view_.empty->SetVisible(rows.empty());
        const auto clock = [&](bool seconds) {
            return [&, seconds](double at) {
                const ClockTimes t = listening_->Clock(heard.now - at);
                return OnTheClock(t.then, t.now, seconds);
            };
        };
        view_.list->Sync<NoiseRow>(rows, [](const CalmRows::Row& r) { return r.who->program; }, [&](NoiseRow& row, const CalmRows::Row& r) {
            const audio::ProgramActivity* sounding = nullptr;
            for (size_t i : heard.loudest)
                if (heard.programs[i].source->program == r.who->program) sounding = &heard.programs[i];
            const ProgramMutes::State mute = mutes_->Of(r.who->program);
            if (mute == ProgramMutes::State::Muted) {
                sounding = nullptr;  // the meters are a moment behind the click
                muted_[r.who->program] = heard.now;
            }
            const auto muted = muted_.find(r.who->program);
            const bool unmuted = muted != muted_.end() && heard.now - muted->second < kMetersBehind;
            row.Bind(*r.who, mute, sounding,
                     mute == ProgramMutes::State::Muted ? std::wstring(L"已静音")
                     : sounding                         ? HowLongItSounds(*sounding, heard.now, heard.recordingSince, clock(false))
                     : unmuted                          ? std::wstring()
                                                        : std::wstring(L"已停止"));
            row.onMute = [this, who = r.who] { mutes_->Toggle(who); };
        });
        if (rows.empty()) {
            const NoteWords nothing = NothingSounds(anyOutput_);
            view_.empty->Set(anyOutput_ ? kQuiet : kSpeakers, nothing.title, nothing.text);
        }
        const NoteWords words = NoiseRecords(clock(true)(heard.recordingSince), listening_->Shared(), anyOutput_);
        view_.note->Set(words.title, words.text, anyOutput_);
    }

private:
    const std::shared_ptr<Listening> listening_;
    std::unique_ptr<audio::Subscription> record_, outputs_;
    std::optional<ProgramMutes> mutes_;
    CalmRows rows_{kStay};
    std::map<std::wstring, double> muted_;  // when each program was last seen muted
    bool anyOutput_ = true;
    struct {
        Ticker* ticker = nullptr;
        CalmList* list = nullptr;
        Placeholder* empty = nullptr;
        RecordingNote* note = nullptr;
    } view_;
};

}  // namespace

std::unique_ptr<Panel> MakeNoisePanel(Services& services, std::shared_ptr<Listening> listening) {
    return std::make_unique<NoisePanel>(services, std::move(listening));
}

void RegisterNoise(Services& services, Panels& panels, std::shared_ptr<Listening> listening) {
    panels.Add(MakeNoisePanel(services, std::move(listening)));
}

}  // namespace mixbar
