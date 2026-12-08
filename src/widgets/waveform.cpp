#include "widgets/waveform.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "core/log.h"
#include "features/panels/replay_panel.h"  // ProcessOf: which process of a program to listen to
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/theme.h"
#include "widgets/setting_lines.h"
#include "widgets/wave_settings.h"
#include "widgets/wave_view.h"

namespace mixbar::widgets {

namespace {

constexpr wchar_t kGlyph = 0xE9D9;  // Diagnostic: a line that beats

// The view reads a little at a time. This is for when it was held up.
constexpr double kHeld = 2;

class RealEar : public Ear {
public:
    RealEar(const audio::CaptureSource& source, std::function<void()> changed) : capture_(source, kHeld, std::move(changed)) {}
    const audio::CaptureState& State() const override { return capture_.State(); }
    std::shared_ptr<const audio::Ring> Sound() const override { return capture_.Sound(); }

private:
    audio::Capture capture_;
};

std::wstring Quoted(const std::wstring& name) { return L"「" + name + L"」"; }

// ---------------------------------------------------------------- one that runs

class Waveform : public Widget {
public:
    Waveform(std::shared_ptr<audio::Sessions> sessions, Hearing hearing, const json::Value& settings, bool onBackground)
        : sessions_(std::move(sessions)),
          hearing_(std::move(hearing)),
          sound_(std::make_shared<WaveSound>(hearing_.now)),
          settings_(LoadWave(settings)),
          onBackground_(onBackground) {
        sound_->wave.SetSmoothing(settings_.smoothing);
        Listen();
    }

    std::unique_ptr<ui::View> CreateView(bool fades) override {
        auto view = std::make_unique<WaveView>(sound_);
        view_ = view.get();
        fades_ = fades;
        quiet_ = view_->Quiet();
        view_->onQuietChanged = [this] {
            quiet_ = view_->Quiet();
            if (settings_.fade) ui::Call(onChanged);
        };
        ShowLook();
        return view;
    }
    void DestroyView() override {
        if (view_) view_->onQuietChanged = nullptr;
        view_ = nullptr;
    }

    void Apply(const json::Value& settings, bool onBackground) override {
        const WaveSettings before = std::exchange(settings_, LoadWave(settings));
        onBackground_ = onBackground;
        if (settings_.smoothing != before.smoothing) {
            sound_->wave.SetSmoothing(settings_.smoothing);
            if (view_) view_->SoundChanged();
        }
        ShowLook();
        if (settings_.program != before.program) Listen();
        if (settings_.fade != before.fade) ui::Call(onChanged);
    }

    bool WantsToFade() const override { return settings_.fade && quiet_; }

    std::wstring Status() const override {
        const bool all = settings_.program.empty();
        if (!ear_ || (!all && ear_->State().ended))
            return Quoted(settings_.programName) + L"没有在运行，或者还没出过声。它一出声就开始画。";
        const audio::CaptureState& state = ear_->State();
        switch (state.kind) {
        case audio::CaptureState::Kind::NoDevice: return L"没有输出设备，听不到声音。接上耳机或音箱后自动继续。";
        case audio::CaptureState::Kind::InUse: return L"有程序独占了输出设备，听不到声音。它放开后自动继续。";
        case audio::CaptureState::Kind::Unsupported:
            return L"这个版本的 Windows 不能只听一个程序，需要 Windows 10 2004 或更新的版本。请把来源改为整台电脑。";
        case audio::CaptureState::Kind::Failed:
            return Fmt(L"听不到声音，正在重试。Windows 报告错误 0x%08X。", static_cast<unsigned>(state.error));
        case audio::CaptureState::Kind::Starting:
        case audio::CaptureState::Kind::Recording: break;
        }
        if (state.silenced) return L"有别的程序不断把 Mixbar 的录音调低或静音，波形可能很矮，或者没有。";
        return (all ? std::wstring(L"声音来自默认输出设备正在放的全部内容") : L"声音来自" + Quoted(settings_.programName)) +
               L"，只用来画波形，不保存。";
    }

private:
    void ShowLook() {
        if (!view_) return;
        view_->SetLook({.style = settings_.style,
                        .lineWidth = settings_.lineWidth,
                        .mirrored = settings_.mirrored,
                        .seam = onBackground_ ? 0.0f : WaveLook{}.seam},
                       settings_.accent);
        view_->SetGone(fades_ && settings_.fade ? WaveView::kQuiet + kFadeAway + 0.1 : 1e9);
    }

    void Listen() {
        listing_.reset();
        ear_.reset();
        pid_ = 0;
        if (settings_.program.empty()) return Hear({});
        sound_->ring = nullptr;
        Again();
        Find(0);
    }

    void Hear(const audio::CaptureSource& source) {
        pid_ = source.pid;
        ear_ = hearing_.listen(source, [this] { Heard(); });
        sound_->ring = ear_->Sound();
        Again();
    }
    // The sound is another one.
    void Again() {
        sound_->wave.Restart();
        if (view_) view_->SoundChanged();
        ui::Call(onChanged);
    }

    // The state of the recording has changed. When the process has exited, what it started may still play, so that is
    // listened to until the program is found again.
    void Heard() {
        if (pid_ && ear_->State().ended && !listing_) Find(pid_);
        ui::Call(onChanged);
    }

    // Follows the sessions until the program has a process that can be listened to.
    void Find(DWORD exited) {
        listing_ = sessions_->Subscribe([this, exited](const audio::Listing& list) {
            const DWORD pid = ProcessOf(list, settings_.program, exited);
            if (!pid) return;
            listing_.reset();
            Hear({audio::CaptureSource::Kind::Program, {}, pid});
        });
    }

    const std::shared_ptr<audio::Sessions> sessions_;
    const Hearing hearing_;
    const std::shared_ptr<WaveSound> sound_;
    WaveSettings settings_;
    bool onBackground_;

    std::unique_ptr<audio::Subscription> listing_;  // while a process is being looked for
    std::unique_ptr<Ear> ear_;
    DWORD pid_ = 0;  // of the program being listened to

    WaveView* view_ = nullptr;
    bool fades_ = false;
    bool quiet_ = false;
};

// ---------------------------------------------------------------- its settings

// Everything, or one of the programs that have a session now.
class SourceList : public ui::DropDown {
public:
    SourceList(audio::Sessions& sessions, std::wstring program, std::wstring name)
        : chosen_{std::move(program), std::move(name)} {
        Show();
        listing_ = sessions.Subscribe([this](const audio::Listing& list) {
            list_ = list;
            known_ = true;
            Show();
        });
        onSelect = [this](int i) {
            chosen_ = sources_[static_cast<size_t>(i)];
            ui::Call(onSource, chosen_.key, chosen_.name);
            Show();
        };
    }
    std::function<void(const std::wstring& program, const std::wstring& name)> onSource;

private:
    struct Source {
        std::wstring key, name;
        bool operator==(const Source&) const = default;
    };

    void Show() {
        if (IsOpen()) return;  // another list would close it under the pointer
        std::vector<Source> sources;
        for (const audio::Program& p : list_.programs)
            if (!p.system && p.pid) sources.push_back({p.key, p.name});
        std::ranges::stable_sort(sources, [](const Source& a, const Source& b) {
            return CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE, a.name.c_str(), -1, b.name.c_str(), -1, nullptr,
                                   nullptr, 0) == CSTR_LESS_THAN;
        });
        sources.insert(sources.begin(), Source{});
        std::vector<ui::Choice> choices{{L"整台电脑（默认输出设备）"}};
        for (size_t i = 1; i < sources.size(); ++i) choices.push_back({sources[i].name});
        auto at = std::ranges::find(sources, chosen_.key, &Source::key);
        if (at == sources.end()) {
            choices.push_back({chosen_.name + (known_ ? L"（等待出声）" : L"")});
            at = sources.insert(at, chosen_);
        }
        const int selected = static_cast<int>(at - sources.begin());
        sources_ = std::move(sources);
        SetChoices(std::move(choices));
        SetSelected(selected);
    }

    Source chosen_;
    audio::Listing list_;
    bool known_ = false;
    std::vector<Source> sources_;  // in the order of the choices
    std::unique_ptr<audio::Subscription> listing_;
};

class WaveformType : public WidgetType {
public:
    WaveformType(std::shared_ptr<audio::Sessions> sessions, Hearing hearing)
        : WidgetType({.id = L"waveform", .name = L"波形", .glyph = kGlyph, .size = {360, 96}, .least = {80, 32}}),
          sessions_(std::move(sessions)),
          hearing_(std::move(hearing)) {}

    json::Value Complete(const json::Value& settings) const override {
        return SaveWave(LoadWave(settings), settings.IsObject() ? settings : json::Value::Object());
    }
    std::wstring Summary(const json::Value& settings) const override {
        const WaveSettings wave = LoadWave(settings);
        return wave.program.empty() ? L"整台电脑" : wave.programName;
    }
    std::unique_ptr<Widget> Start(const json::Value& settings, bool onBackground) override {
        return std::make_unique<Waveform>(sessions_, hearing_, settings, onBackground);
    }

    std::unique_ptr<ui::View> CreateControls(const json::Value& settings, Changed changed) override {
        // What the controls show, shared by all of them.
        struct Now {
            json::Value all;
            WaveSettings wave;
            Changed changed;
            void Report(bool done) const { changed(SaveWave(wave, all), done); }
        };
        const auto now = std::make_shared<Now>(Now{settings, LoadWave(settings), std::move(changed)});
        auto column = std::make_unique<ui::Column>(4.0f);

        auto& source = AddLine(*column, L"来源").Add<SourceList>(*sessions_, now->wave.program, now->wave.programName);
        source.SetGrow(1);
        source.onSource = [now](const std::wstring& program, const std::wstring& name) {
            now->wave.program = program;
            now->wave.programName = name;
            now->Report(true);
        };
        AddNote(*column, L"没出过声的程序不在列表里。");

        constexpr WaveStyle kStyles[] = {WaveStyle::Line, WaveStyle::Filled, WaveStyle::Bars};
        const int style = static_cast<int>(std::ranges::find(kStyles, now->wave.style) - std::begin(kStyles));
        AddChoice(*column, L"样式", {{L"线条"}, {L"填充"}, {L"柱条"}}, style, [now, kStyles](int i) {
            now->wave.style = kStyles[i];
            now->Report(true);
        });
        AddChoice(*column, L"颜色", {{L"强调色"}, {L"白色"}}, now->wave.accent ? 0 : 1, [now](int i) {
            now->wave.accent = i == 0;
            now->Report(true);
        });
        AddSlider(*column, L"粗细",
                  {WaveSettings::kLeastLine, WaveSettings::kMostLine, 0.5f, [](float v) { return Fmt(L"%.1f", v); }},
                  now->wave.lineWidth, [now](float v, bool done) {
                      now->wave.lineWidth = v;
                      now->Report(done);
                  });
        AddSlider(*column, L"平滑", {0, 1, 0.01f, [](float v) { return Fmt(L"%d%%", static_cast<int>(std::lround(v * 100))); }},
                  now->wave.smoothing, [now](float v, bool done) {
                      now->wave.smoothing = v;
                      now->Report(done);
                  });
        AddSwitch(*column, L"上下对称", now->wave.mirrored, [now](bool on) {
            now->wave.mirrored = on;
            now->Report(true);
        });
        AddSwitch(*column, L"没有声音时淡出", now->wave.fade, [now](bool on) {
            now->wave.fade = on;
            now->Report(true);
        });
        return column;
    }

private:
    const std::shared_ptr<audio::Sessions> sessions_;
    const Hearing hearing_;
};

}  // namespace

Hearing Hearing::Real() {
    return {[](const audio::CaptureSource& source, std::function<void()> changed) -> std::unique_ptr<Ear> {
                return std::make_unique<RealEar>(source, std::move(changed));
            },
            audio::Now};
}

std::unique_ptr<WidgetType> MakeWaveform(std::shared_ptr<audio::Sessions> sessions, Hearing hearing) {
    return std::make_unique<WaveformType>(std::move(sessions), std::move(hearing));
}

}  // namespace mixbar::widgets
