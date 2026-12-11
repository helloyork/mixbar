#include "features/panels/noise_panel.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "features/panels/panel_parts.h"

namespace mixbar {

using namespace ui;

namespace {

constexpr wchar_t kLoud = 0xE995;  // Volume3

// How long one that has fallen silent keeps its place, after the two seconds it takes to count as silent.
constexpr double kStay = 6000;

constexpr double kFromTheStart = 1000;  // began this soon after recording did: it was there before

}  // namespace

std::wstring SoundingSince(double since, double recordingSince, const std::function<std::wstring(double)>& clock) {
    return Tr(since - recordingSince < kFromTheStart ? Str::SinceOrEarlier : Str::Since, clock(since));
}

namespace {

class NoiseRow : public BarRow {
public:
    NoiseRow() : BarRow(10, 8 + theme::kControlHeight + 4) {
        SetHeight(44);
        SetPadding({10, 0, 8, 0});
        icon_ = &Add<SourceIcon>();
        name_ = &Add<NameLabel>();
        name_->SetGrow(1);
        lasting_ = &Add<Label>(L"", TextStyle::Strong);
        mute_ = &Add<MuteButton>();
        mute_->onClick = [this] { Call(onMute); };
    }
    std::function<void()> onMute;

    // `sounding` is null for one that cannot be heard and is still shown.
    void Bind(const audio::Source& who, const audio::ProgramActivity* sounding, double now, ProgramMutes::State mute) {
        const bool steady = sounding && sounding->steady;
        // However faint, there is something to see.
        SetBar(sounding ? std::max(LoudnessShare(sounding->loudness), 0.02f) : 0, steady);
        icon_->Set(who, !sounding);
        name_->Set(ShownName(who));
        name_->SetStyle(steady ? TextStyle::Strong : TextStyle::Body);
        name_->SetColor(sounding ? theme::kText : theme::kTextDim);
        lasting_->SetText(steady ? LastedRoughly(now - sounding->since) : std::wstring());
        lasting_->SetVisible(steady);
        mute_->Set(mute);
    }

private:
    SourceIcon* icon_;
    NameLabel* name_;
    Label* lasting_;
    MuteButton* mute_;
};

class NoisePanel : public Panel {
public:
    NoisePanel(Services& services, std::shared_ptr<Listening> listening)
        : Panel(services, {.id = L"noise",
                           .title = Str::LiveSources,
                           .railName = Str::RailLiveSources,
                           .glyph = kLoud,
                           .intent = Intent::Diagnose,
                           .size = {380, 285},
                           .least = {260, 141}}),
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
        view_.list->Content().SetPadding({8, 0, 8, 8});
        view_.list->Content().SetGap(4);
        view_.empty = &root->Add<Placeholder>();
        view_.empty->SetGrow(1);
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
        view_.empty->Set(Tr(anyOutput_ ? Str::NoAppsPlaying : Str::NoOutputDevices));
        const auto clock = [&](double at) {
            const ClockTimes t = listening_->Clock(heard.now - at);
            return OnTheClock(t.then, t.now, false);
        };
        view_.list->Sync<NoiseRow>(rows, [](const CalmRows::Row& r) { return r.who->program; }, [&](NoiseRow& row, const CalmRows::Row& r) {
            const audio::ProgramActivity* sounding = nullptr;
            for (size_t i : heard.loudest)
                if (heard.programs[i].source->program == r.who->program) sounding = &heard.programs[i];
            const ProgramMutes::State mute = mutes_->Of(r.who->program);
            if (mute == ProgramMutes::State::Muted) sounding = nullptr;  // the meters are a moment behind the click
            row.Bind(*r.who, sounding, heard.now, mute);
            row.SetTip(sounding && sounding->steady ? SoundingSince(sounding->since, heard.recordingSince, clock) : std::wstring());
            row.onMute = [this, who = r.who] { mutes_->Toggle(who); };
        });
    }

private:
    const std::shared_ptr<Listening> listening_;
    std::unique_ptr<audio::Subscription> record_, outputs_;
    std::optional<ProgramMutes> mutes_;
    CalmRows rows_{kStay};
    bool anyOutput_ = true;
    struct {
        Ticker* ticker = nullptr;
        CalmList* list = nullptr;
        Placeholder* empty = nullptr;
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
