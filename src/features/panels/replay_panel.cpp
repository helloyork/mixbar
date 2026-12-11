#include "features/panels/replay_panel.h"

#include <shlobj.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <thread>
#include <utility>

#include "audio/background.h"
#include "core/log.h"
#include "core/tr.h"
#include "core/ui_thread.h"
#include "features/panels/panel_parts.h"

namespace mixbar {

using namespace ui;
using audio::CaptureState;
using Outcome = SavedReplay::Outcome;

namespace {

constexpr wchar_t kRecord = 0xE7C8, kSave = 0xE74E, kFolder = 0xE838;  // Record, Save, FolderOpen

// What state.json calls the source that is everything played. Not shown, and not to be changed: files from before would be
// those of a program of that name. Whatever the language, the file has these words.
constexpr wchar_t kEverythingStored[] = L"整台电脑";

constexpr double kHighlight = 6;  // seconds for which the line of a file just saved is lit
constexpr double kSlow = 0.4;     // seconds after which saving is worth a word
constexpr double kLeftover = 60;  // seconds at least for which what another source left over can be saved

constexpr float kLine = 36;  // the height of the line under the button

}  // namespace

// ---------------------------------------------------------------- the words

ReplayStatus WhatReplayDoes(const Replay::State& state, const audio::Program* program, bool silent) {
    if (state.waiting) return {false, Tr(Str::WaitingFor, state.program)};
    if (!state.running) return {false, Tr(Str::Off)};
    switch (state.capture.kind) {
    case CaptureState::Kind::Starting: return {};
    case CaptureState::Kind::NoDevice: return {false, Tr(Str::NoOutputDevices)};
    case CaptureState::Kind::InUse: return {false, Tr(Str::DeviceInExclusiveUse)};
    case CaptureState::Kind::Unsupported: return {false, Tr(Str::CannotRecordOneApp)};
    case CaptureState::Kind::Failed:
        return {false, Tr(Str::CouldNotRecord), Tr(Str::ErrorNumber, Fmt(L"0x%08X", static_cast<unsigned>(state.capture.error)))};
    case CaptureState::Kind::Recording: break;
    }
    // The program has gone, but it is recorded on: what it started may go on playing, and when it plays again the
    // panel goes on with the same buffer. Only once nothing but silence is held does it stop and wait.
    if (state.capture.ended) return {true, Tr(Str::AppClosed, state.program)};
    // As long as there is something to hear, what is wrong can be seen from the wave.
    if (silent && state.capture.silenced) return {true, Tr(Str::RecordingMutedByAnotherApp)};
    if (silent && program && program->muted) return {true, Tr(Str::AppMuted, state.program)};
    return {true};
}

SaveOffer WhatCanBeSaved(const Replay::State& state, bool silent) {
    // While nothing can be recorded the button is grey, also if something was held before: the wave, grey too, says why.
    if (!state.running || state.capture.kind != CaptureState::Kind::Recording || state.held < 1) return {false, Tr(Str::Save)};
    // Silence is worth a file only if it is what was played, not what came after the program had gone.
    if (silent && state.capture.ended) return {false, Tr(Str::Save)};
    return {true, Tr(Str::SaveLast, LastedSoFar(state.held * 1000))};
}

std::vector<int> ReplayLengths(int now) {
    std::vector<int> all{15, 30, 60, 120};
    if (const auto at = std::ranges::lower_bound(all, now); at == all.end() || *at != now) all.insert(at, now);
    return all;
}

void SetReplayLength(Store& settings, Replay& replay, int seconds) {
    settings.Section(L"replay").Set(L"seconds", seconds);
    settings.SaveSoon();
    // Started again with the same source, the buffer keeps what it holds, as much of it as fits.
    const Replay::State state = replay.Now();
    if (state.waiting) replay.Wait(state.program);
    else if (state.running) replay.Start(state.source, state.program);
}

// ---------------------------------------------------------------- Windows

namespace {

class Timeout : public audio::Subscription {
public:
    Timeout(double seconds, std::function<void()> then) : then_(std::make_shared<std::function<void()>>(std::move(then))) {
        timer_ = CreateThreadpoolTimer(OnTimer, this, nullptr);
        if (!timer_) return;
        ULARGE_INTEGER due;
        due.QuadPart = static_cast<ULONGLONG>(-static_cast<LONGLONG>(seconds * 1e7));  // negative: from now
        FILETIME when{due.LowPart, due.HighPart};
        SetThreadpoolTimer(timer_, &when, 0, 500);
    }
    ~Timeout() override {
        if (!timer_) return;
        SetThreadpoolTimer(timer_, nullptr, 0, 0);
        WaitForThreadpoolTimerCallbacks(timer_, TRUE);
        CloseThreadpoolTimer(timer_);
    }

private:
    static void CALLBACK OnTimer(PTP_CALLBACK_INSTANCE, void* self, PTP_TIMER) {
        ui_thread::Post([then = std::weak_ptr<std::function<void()>>(static_cast<Timeout*>(self)->then_)] {
            if (const auto call = then.lock()) (*call)();
        });
    }

    const std::shared_ptr<std::function<void()>> then_;
    PTP_TIMER timer_ = nullptr;
};

void FindFile(const std::wstring& path, std::function<void(bool)> done) {
    // A disk that sleeps or a network share takes seconds.
    audio::RunInBackground([path, done = std::move(done)] {
        const bool there = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
        ui_thread::Post([done, there] { done(there); });
    });
}

void RevealFile(const std::wstring& path) {
    AllowSetForegroundWindow(ASFW_ANY);  // Explorer is to come to the front: the user asked for it
    // The shell wants a single-threaded apartment, which those of the thread pool are not, and takes its time.
    std::thread([path] {
        if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return;
        PIDLIST_ABSOLUTE item = nullptr;
        HRESULT hr = SHParseDisplayName(path.c_str(), nullptr, &item, 0, nullptr);
        if (SUCCEEDED(hr)) hr = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
        if (FAILED(hr)) Log(L"replay: could not show %ls (0x%08X)", path.c_str(), static_cast<unsigned>(hr));
        CoTaskMemFree(item);
        CoUninitialize();
    }).detach();
}

}  // namespace

ReplayOutside ReplayOutside::Real() {
    return {FindFile, RevealFile,
            [](double seconds, std::function<void()> then) { return std::make_unique<Timeout>(seconds, std::move(then)); },
            [] { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }};
}

// ---------------------------------------------------------------- the views

namespace {

// What is held, as a waveform: as wide as the buffer is long, the newest at the right. A thin line every few pixels,
// no higher than it has to be to be read, and nothing where nothing has been recorded yet. While it records, the line
// along the middle has the accent colour: that is the sign that it records, also in silence.
class Wave : public View {
public:
    // `sound` is null when nothing is held.
    void Set(const audio::Ring* sound, double seconds, double held, bool recording) {
        const int pixels = static_cast<int>(std::lround(Bounds().w * Scale()));
        if (pixels <= 0) return;
        seconds_ = seconds;
        peak_ = 0;
        std::vector<Bar> bars;
        const int known = sound ? static_cast<int>(std::lround(pixels * std::clamp(held / seconds, 0.0, 1.0))) : 0;
        if (known > 0) {
            // A column for each pixel, and a bar for every few of them, always the same ones: so bars move on by whole
            // pixels and keep their height.
            const int64_t width = std::max<int64_t>(std::llround(seconds * audio::kRate / pixels), 1);
            columns_.resize(static_cast<size_t>(pixels));
            const audio::Ticks now = audio::Now();
            int64_t end = 0;  // the number of the column after the last, counted from the beginning of the sound
            for (int tries = 0; tries < 3; ++tries) {
                end = std::max<int64_t>(sound->EdgeAt(now), 0) / width;
                sound->Envelope(now, static_cast<double>(width * pixels) / audio::kRate, columns_.data(), columns_.size());
                if (std::max<int64_t>(sound->EdgeAt(now), 0) / width == end) break;  // else more has arrived in between
            }
            const int pitch = Pitch();
            for (int i = pixels - known; i < pixels; ++i) {
                const int64_t number = end - pixels + i;
                if (number < 0) continue;
                const int in = static_cast<int>(number % pitch);
                if (bars.empty() || !in) bars.push_back({i - in, i, 0});
                const audio::Column& c = columns_[static_cast<size_t>(i)];
                bars.back().peak = std::max({bars.back().peak, -c.low.left, -c.low.right, c.high.left, c.high.right});
                bars.back().to = i + 1;
            }
            // On a large panel the wave does not become a wall of colour.
            const float most = std::max(std::min(Bounds().h / 2 - kClear, std::max(kHalf, Bounds().h * 0.2f)), 1.0f);
            for (Bar& b : bars) {
                peak_ = std::max(peak_, b.peak);
                // Heights are whole pixels, so that nothing is drawn again for less.
                b.half = b.peak > 0 ? std::max(1, static_cast<int>(std::lround(most * Scale() * MeterLength(b.peak)))) : 0;
                b.peak = 0;
            }
            std::erase_if(bars, [](const Bar& b) { return !b.half; });
        }
        if (known == known_ && recording == recording_ && bars == bars_) return;
        known_ = known;
        recording_ = recording;
        bars_ = std::move(bars);
        Invalidate();
    }

    bool Silent() const { return peak_ <= 0; }
    // The line along the middle is drawn, in the accent colour.
    bool ShowsRecording() const { return recording_ && known_ > 0; }
    // Seconds until there is something new to see. Silence does not move, but a sound that begins is to show at once.
    double UntilItMoves() const {
        const float pixels = Bounds().w * Scale();
        return peak_ > 0 && pixels > 0 ? std::max(seconds_ / pixels, 1 / 30.0) : 0.1;
    }

protected:
    Size OnMeasure(Size available) override { return available; }
    bool TakesPointer() const override { return true; }  // for its tip

    void Paint(Canvas& canvas) override {
        if (known_ <= 0) return;
        const float px = canvas.Pixel(), w = Bounds().w, start = w - known_ * px, middle = canvas.Snap(Bounds().h / 2);
        // What is only what is left of a recording is not what the panel is at.
        const Color line = recording_ ? theme::Accent().bright.Alpha(0.6f) : White(0.16f);
        const Color color = recording_ ? theme::Accent().bright : White(0.30f);
        canvas.Fill({start, middle - px, w - start, 2 * px}, 0, line);
        // Thin lines with more room between them than they take: a third of the area at most is coloured.
        const int thin = Thin();
        canvas.PushClip({start, 0, w - start, Bounds().h});
        for (const Bar& b : bars_)
            canvas.Fill({b.from * px, middle - b.half * px, std::min(thin, b.to - b.from) * px, 2 * b.half * px}, thin * px / 2, color);
        canvas.PopClip();
    }

private:
    struct Bar {
        int from = 0, to = 0;  // pixels
        float peak = 0;
        int half = 0;  // half its height, in pixels
        bool operator==(const Bar&) const = default;
    };
    static constexpr float kHalf = 44;  // DIPs: the most the wave reaches from its middle, unless the panel is large
    static constexpr float kClear = 6;  // DIPs it keeps from the top and the bottom
    // Pixels from one bar to the next, and the width of one.
    int Pitch() const { return std::max(3, static_cast<int>(std::lround(3 * Scale()))); }
    int Thin() const { return std::max(1, static_cast<int>(std::lround(Scale()))); }

    double seconds_ = 30;
    std::vector<audio::Column> columns_;
    std::vector<Bar> bars_;
    int known_ = -1;  // how many pixels, from the right, have been recorded
    bool recording_ = false;
    float peak_ = 0;
};

// What the line under the button says: the latest thing that happened, and what can be done about it.
struct Line {
    enum class Kind {
        None,      // nothing has happened yet
        Failure,   // a file could not be saved
        Leftover,  // what the source before this one left over can still be saved
        Saved,     // the file saved last
    } kind = Kind::None;
    std::wstring first;          // in the colour of text
    std::wstring second, third;  // dimmer; the second only if there is one, the third takes the rest of the line
    std::wstring tip;
    std::wstring path;  // of the file
    bool lit = false, missing = false;

    bool operator==(const Line&) const = default;
};

class LastLine : public ListRow {
public:
    LastLine() : ListRow(12) {
        SetPadding({theme::kPadding - 8, 0, 4, 0});
        first_ = &Add<Label>();
        second_ = &Add<Label>();
        second_->SetColor(theme::kTextDim);
        third_ = &Add<Label>();
        third_->SetColor(theme::kTextDim);
        third_->SetGrow(1);
        button_ = &Add<IconButton>(kFolder);
        button_->SetQuiet(true);
        button_->onClick = [this] { Call(onClick); };
        SetVisible(false);
    }

    void Bind(const Line& line, std::function<void()> act) {
        const bool leftover = line.kind == Line::Kind::Leftover;
        SetVisible(line.kind != Line::Kind::None);
        first_->SetText(line.first);
        first_->SetColor(line.missing ? theme::kTextDim : theme::kText);
        second_->SetText(line.second);
        second_->SetVisible(!line.second.empty());
        third_->SetText(line.third);
        button_->SetGlyph(leftover ? kSave : kFolder);
        button_->SetTip(Tr(leftover ? Str::Save : Str::OpenFolder));
        button_->SetEnabled(!line.missing);
        button_->SetVisible(line.kind == Line::Kind::Leftover || line.kind == Line::Kind::Saved);
        SetTip(line.tip);
        SetCurrent(line.lit);
        onClick = line.missing ? nullptr : std::move(act);
    }

private:
    Label* first_;
    Label* second_;
    Label* third_;
    IconButton* button_;
};

// The wave with what is to be said about it, the button, and the line under the button. The button never moves: the
// line has its room also while there is nothing to say.
class Recorder : public View {
public:
    Recorder() {
        wave = &Add<Wave>();
        words = &Add<StateWords>();
        save = &Add<SayingButton>(Tr(Str::Save), Button::Kind::Main, kSave);
        last = &Add<LastLine>();
    }

    Wave* wave;
    StateWords* words;
    SayingButton* save;
    LastLine* last;

protected:
    Size OnMeasure(Size available) override { return available; }
    void OnLayout() override {
        constexpr float kAbove = 12, kBelow = 8;  // round the button
        const float w = Bounds().w, h = Bounds().h;
        const float line = h - kBelow - kLine, button = line - kBelow - theme::kMainHeight, room = std::max(0.0f, button - kAbove);
        wave->Arrange({1, 0, std::max(0.0f, w - 2), room});  // not over the edge of the panel
        words->Arrange({0, 0, w, room});
        save->Arrange({theme::kPadding, button, w - 2 * theme::kPadding, theme::kMainHeight});
        last->Arrange({8, line, std::max(0.0f, w - 16), kLine});
    }
};

// The file saved last.
struct File {
    std::wstring path;
    std::wstring what;   // whose sound it is
    double seconds = 0;  // how long
    double at = 0;       // when, in seconds since 1970
    bool silent = false;
    bool missing = false;  // was looked for and not found
};

// ---------------------------------------------------------------- the panel

class ReplayPanel : public Panel {
public:
    ReplayPanel(Services& services, std::shared_ptr<Replay> replay, std::shared_ptr<audio::Sessions> sessions, ReplayOutside outside)
        : Panel(services, {.id = L"replay",
                           .title = Str::ReplayBuffer,
                           .railName = Str::RailReplayBuffer,
                           .glyph = kRecord,
                           .intent = Intent::Capture,
                           .size = {380, 300},
                           .least = {304, 200}}),  // the title and "System audio" beside it, whole in English too
          replay_(std::move(replay)),
          sessions_(std::move(sessions)),
          outside_(std::move(outside)) {}

    void Start() override {
        alive_ = std::make_shared<int>();
        saving_ = replay_->Now().saving;
        watch_ = replay_->Subscribe([this] { OnReplay(); });
        const json::Value& chosen = Settings()[L"program"];
        Record({chosen[L"key"].AsString(), chosen[L"name"].AsString(), chosen[L"path"].AsString()});
    }
    void Stop() override {
        alive_.reset();
        watch_.reset();
        silence_.reset();
        leftover_.reset();
        Forget();
        failed_.reset();
        missing_.clear();
        replay_->Stop();
    }

    std::unique_ptr<View> CreateView() override {
        auto root = std::make_unique<Column>();
        view_.ticker = &root->Add<Ticker>([this] {
            if (!view_.wave) return 1.0;
            Refresh();
            return view_.wave->UntilItMoves();
        });
        view_.recorder = &root->Add<Recorder>();
        view_.recorder->SetGrow(1);
        view_.wave = view_.recorder->wave;
        view_.recorder->save->onClick = [this] {
            failed_.reset();
            replay_->Save();
        };
        sources_.clear();
        choices_.clear();
        line_.reset();
        Follow();
        return root;
    }
    std::unique_ptr<View> CreateBar() override {
        auto bar = std::make_unique<Row>(4.0f);
        view_.source = &bar->Add<DropDown>();
        view_.source->SetCompact(true);
        view_.source->SetMaxWidth(160);
        view_.source->SetGrow(1);  // where there is little room, it is the one that gives way
        view_.source->onSelect = [this](int i) { ChooseSource(sources_[static_cast<size_t>(i)]); };
        return bar;
    }
    void DestroyView() override {
        view_ = {};
        highlightUntil_ = savingSince_ = 0;
        failed_.reset();  // it has been seen
        Follow();
    }

    void Refresh() override {
        const Replay::State state = replay_->Now();
        Recorder& r = *view_.recorder;
        const std::shared_ptr<const audio::Ring> sound = replay_->Sound();
        bool recording = WhatReplayDoes(state, nullptr, false).recording;
        r.wave->Set(sound.get(), state.seconds, state.held, recording);
        // Nothing was recorded for as long as nothing could be: that is not silence.
        if (r.wave->Silent() && !recording) r.wave->Set(nullptr, state.seconds, 0, false);

        const ReplayStatus does = WhatReplayDoes(state, Chosen(), r.wave->Silent());
        r.words->Set(does.text);
        r.wave->SetTip(does.tip);

        if (!state.saving) savingSince_ = SceneTime();
        const bool slow = state.saving && SceneTime() - savingSince_ > kSlow;
        const SaveOffer offer = WhatCanBeSaved(state, r.wave->Silent());
        r.save->Say(slow ? Tr(Str::Saving) : offer.text);
        r.save->SetEnabled(offer.possible && !slow);

        ShowSources();
        ShowLine(state);
    }

private:
    // A program as the user chose it, whether or not it is there now. Without a key: everything that plays.
    struct Source {
        std::wstring key, name, path;
        bool operator==(const Source&) const = default;
    };

    // ---- What is recorded

    void Record(const Source& source) {
        source_ = source;
        silence_.reset();
        if (source.key.empty()) {
            replay_->Start();
        } else if (const DWORD pid = audio::ProcessOf(list_, source.key, 0)) {
            replay_->Start({audio::CaptureSource::Kind::Program, {}, pid}, source.name);
        } else {
            replay_->Wait(source.name);
        }
        Follow();
    }

    // Looks after the program being recorded: finds its process when there is none, or no longer.
    void Follow() {
        if (!alive_) return;
        const Replay::State state = replay_->Now();
        const bool lost = !source_.key.empty() && (state.waiting || state.capture.ended);
        // The sessions are followed only while there is something to learn from them: where the program is, or, for
        // somebody who looks, what can be chosen and how loud that is set.
        if (!lost && !view_.wave) {
            Forget();
            return;
        }
        if (!listing_) {
            listing_ = sessions_->Subscribe([this](const audio::Listing& list) {
                list_ = list;
                known_ = true;
                Follow();
                Show();
            });
            return;
        }
        if (!lost || !known_) return;
        if (const DWORD pid = audio::ProcessOf(list_, source_.key, state.capture.ended ? state.source.pid : 0)) {
            silence_.reset();
            replay_->Start({audio::CaptureSource::Kind::Program, {}, pid}, source_.name, state.capture.ended);
            if (!view_.wave) Forget();
        } else if (state.running && !silence_) {
            silence_ = outside_.after(state.seconds, [this] { OnceSilent(); });
        }
    }
    void Forget() {
        listing_.reset();
        list_ = {};
        known_ = false;
    }

    // A program that has exited is recorded on, because of what is held, and because processes it started may go on
    // playing. That costs a little all the time, so it ends when nothing but silence is left.
    void OnceSilent() {
        silence_.reset();
        const Replay::State state = replay_->Now();
        const std::shared_ptr<const audio::Ring> sound = replay_->Sound();
        if (!state.running || !state.capture.ended || !sound) return;
        std::vector<audio::Column> columns(64);
        sound->Envelope(audio::Now(), state.seconds, columns.data(), columns.size());
        if (std::ranges::all_of(columns, [](const audio::Column& c) { return c == audio::Column{}; })) replay_->Wait(source_.name);
        else Follow();
    }

    void OnReplay() {
        const Replay::State state = replay_->Now();
        if (state.saving < saving_ && state.last) OnSaved(*state.last);
        saving_ = state.saving;
        if (!state.leftover) {
            leftover_.reset();
        } else if (!leftover_) {
            leftover_ = outside_.after(std::max(state.seconds, kLeftover), [this] { replay_->DropLeftover(); });
        }
        if (state.waiting || state.capture.ended) Follow();
        Show();
    }

    // The program being recorded, as the volume mixer has it.
    const audio::Program* Chosen() const {
        const auto at = std::ranges::find(list_.programs, source_.key, &audio::Program::key);
        return source_.key.empty() || at == list_.programs.end() ? nullptr : &*at;
    }

    // ---- What the user does

    void ChooseSource(const Source& source) {
        if (source == source_) return;
        if (source.key.empty()) {
            Settings().Remove(L"program");
        } else {
            json::Value program = json::Value::Object();
            program.Set(L"key", source.key);
            program.Set(L"name", source.name);
            program.Set(L"path", source.path);
            Settings().Set(L"program", std::move(program));
        }
        SaveSettings();
        leftover_.reset();  // what is left over from now on has its own time
        Record(source);
        Show();
    }

    void OnSaved(const SavedReplay& saved) {
        failed_.reset();
        if (saved.outcome == Outcome::Failed) failed_ = saved;
        highlightUntil_ = 0;
        if (saved.outcome != Outcome::Done) return;
        if (view_.wave) highlightUntil_ = SceneTime() + kHighlight;
        // Only the newest is shown; those before it are next to it in its folder. A list of one, as it always was.
        json::Value file = json::Value::Object();
        file.Set(L"path", saved.path);
        file.Set(L"what", saved.program.empty() ? kEverythingStored : saved.program);
        file.Set(L"seconds", saved.seconds);
        file.Set(L"at", outside_.clock());
        if (saved.silent) file.Set(L"silent", true);
        json::Value files = json::Value::Array();
        files.Append(std::move(file));
        Settings().Set(L"files", std::move(files));
        SaveSettings();
    }

    // The file saved last, if any.
    std::optional<File> Newest() {
        for (const json::Value& f : Settings()[L"files"].Items()) {
            const std::wstring path = f[L"path"].AsString();
            if (path.empty()) continue;
            return File{path, f[L"what"].AsString(kEverythingStored), f[L"seconds"].AsNumber(), f[L"at"].AsNumber(), f[L"silent"].AsBool(),
                        std::ranges::find(missing_, path) != missing_.end()};
        }
        return std::nullopt;
    }

    void Open(const std::wstring& path) {
        outside_.find(path, [this, alive = std::weak_ptr<int>(alive_), path](bool there) {
            if (alive.expired() || !view_.wave) return;
            if (there) {
                // The folder would open behind the overlay.
                services_.shell.ToggleOverlay();
                outside_.reveal(path);
            } else {
                missing_.push_back(path);
                Show();
            }
        });
    }

    // ---- What is shown

    double SceneTime() const {
        const Scene* scene = view_.ticker ? view_.ticker->GetScene() : nullptr;
        return scene ? scene->Now() : 0;
    }
    void Show() {
        if (view_.ticker) view_.ticker->Soon();
    }

    void ShowSources() {
        if (view_.source->IsOpen()) return;  // another list would close it under the pointer
        std::vector<Source> sources{{}};
        std::vector<Choice> choices{{Tr(Str::SystemAudio)}};
        std::vector<const audio::Program*> programs;
        for (const audio::Program& p : list_.programs)
            if (!p.system && p.pid) programs.push_back(&p);
        std::ranges::stable_sort(programs, [](const audio::Program* a, const audio::Program* b) {
            return CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE, a->name.c_str(), -1, b->name.c_str(), -1, nullptr,
                                   nullptr, 0) == CSTR_LESS_THAN;
        });
        int selected = 0;
        for (const audio::Program* p : programs) {
            if (p->key == source_.key) selected = static_cast<int>(sources.size());
            sources.push_back({p->key, p->name, p->path});
            choices.push_back({p->name});
        }
        if (!source_.key.empty() && !selected) {
            selected = static_cast<int>(sources.size());
            sources.push_back(source_);
            choices.push_back({source_.name});
        }
        if (sources != sources_ || choices != choices_) {
            sources_ = std::move(sources);
            choices_ = choices;
            view_.source->SetChoices(std::move(choices));
        }
        view_.source->SetSelected(selected);
        view_.source->SetTip(Tr(Str::SourceIs, choices_[static_cast<size_t>(selected)].text));
    }

    // The line under the button: what could not be saved, else what the source before left over while it can still be
    // saved, else the file saved last. Before any of that, nothing.
    Line WhatHappenedLast(const Replay::State& state) {
        Line line;
        if (failed_) {
            line = {Line::Kind::Failure, Tr(Str::CouldNotSave), L"", ReplayNotice(*failed_).text, failed_->folder};
            line.lit = true;
            return line;
        }
        if (state.leftover) {
            const std::wstring whose = state.leftover->program.empty() ? Tr(Str::SystemAudio) : state.leftover->program;
            return {Line::Kind::Leftover, Tr(Str::BeforeSwitching, ReplayLength(state.leftover->seconds)), L"", whose};
        }
        const std::optional<File> f = Newest();
        if (!f) return line;
        const SYSTEMTIME at = ClockAt(f->at), now = ClockAt(outside_.clock());
        const bool today = at.wDay == now.wDay && at.wMonth == now.wMonth && at.wYear == now.wYear;
        // Whose it is only if that is not what is being recorded now.
        const std::wstring everything = Tr(Str::SystemAudio);
        const std::wstring whose = f->what == kEverythingStored ? everything : f->what;
        const std::wstring about = f->missing ? Tr(Str::FileNotThere)
                                   : f->silent ? Tr(Str::Silent)
                                   : whose != (state.program.empty() ? everything : state.program) ? whose
                                                                                                    : L"";
        line = {Line::Kind::Saved, Tr(Str::Saved), today ? OnTheClock(at, now, true) : OnTheDay(at),
                ReplayLength(f->seconds) + (about.empty() ? L"" : L" · " + about), f->path, f->path};
        line.lit = SceneTime() < highlightUntil_;
        line.missing = f->missing;
        return line;
    }

    void ShowLine(const Replay::State& state) {
        Line line = WhatHappenedLast(state);
        if (line == line_) return;
        std::function<void()> act;
        if (line.kind == Line::Kind::Saved) act = [this, path = line.path] { Open(path); };
        if (line.kind == Line::Kind::Leftover)
            act = [this] {
                failed_.reset();
                replay_->SaveLeftover();
            };
        view_.recorder->last->Bind(line, std::move(act));
        line_ = std::move(line);
    }

    const std::shared_ptr<Replay> replay_;
    const std::shared_ptr<audio::Sessions> sessions_;
    const ReplayOutside outside_;

    std::shared_ptr<int> alive_;  // from Start to Stop
    Source source_;
    std::unique_ptr<audio::Subscription> watch_, listing_, silence_, leftover_;
    audio::Listing list_;
    bool known_ = false;  // list_ is
    int saving_ = 0;
    std::optional<SavedReplay> failed_;  // the last one, until it was seen or another was saved
    std::vector<std::wstring> missing_;

    struct {
        Ticker* ticker = nullptr;
        Recorder* recorder = nullptr;
        Wave* wave = nullptr;  // in it; null while there is nothing to be seen
        DropDown* source = nullptr;
    } view_;
    double highlightUntil_ = 0, savingSince_ = 0;  // on the scene's clock
    std::vector<Source> sources_;                  // what view_.source offers
    std::vector<Choice> choices_;
    std::optional<Line> line_;  // what the line under the button says
};

}  // namespace

bool ShowsRecording(View& view) {
    if (const auto* wave = dynamic_cast<const Wave*>(&view)) return view.Visible() && wave->ShowsRecording();
    for (const auto& child : view.Children())
        if (child->Visible() && ShowsRecording(*child)) return true;
    return false;
}

std::unique_ptr<Panel> MakeReplayPanel(Services& services, std::shared_ptr<Replay> replay, std::shared_ptr<audio::Sessions> sessions,
                                       ReplayOutside outside) {
    return std::make_unique<ReplayPanel>(services, std::move(replay), std::move(sessions), std::move(outside));
}

void RegisterReplayPanel(Services& services, Panels& panels, std::shared_ptr<Replay> replay, std::shared_ptr<audio::Sessions> sessions) {
    panels.Add(MakeReplayPanel(services, std::move(replay), std::move(sessions)));
}

}  // namespace mixbar
