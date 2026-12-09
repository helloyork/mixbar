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
#include "core/ui_thread.h"
#include "features/panels/panel_parts.h"

namespace mixbar {

using namespace ui;
using audio::CaptureState;
using Outcome = SavedReplay::Outcome;

namespace {

constexpr wchar_t kRecord = 0xE7C8, kSave = 0xE74E, kFolder = 0xE838;  // Record, Save, FolderOpen

constexpr wchar_t kEverything[] = L"系统音频";
// What state.json calls it. Not shown, and not to be changed: files from before would be those of a program of that name.
constexpr wchar_t kEverythingStored[] = L"整台电脑";

constexpr size_t kFiles = 5;      // how many of those saved are listed
constexpr double kHighlight = 6;  // seconds for which a new one is
constexpr double kSlow = 0.4;     // seconds after which saving is worth a word
constexpr double kLeftover = 60;  // seconds at least for which what another source left over can be saved

constexpr float kFileRow = 36;

// The name of a program inside a Chinese sentence: spaces go between Chinese and Latin letters only.
std::wstring Within(const std::wstring& name) {
    const auto latin = [](wchar_t c) { return c < 0x2E80; };
    if (name.empty()) return name;
    return (latin(name.front()) ? L" " : L"") + name + (latin(name.back()) ? L" " : L"");
}

}  // namespace

// ---------------------------------------------------------------- the words

ReplayStatus WhatReplayDoes(const Replay::State& state, const audio::Program* program, bool silent) {
    const std::wstring name = Within(state.program), first = name.substr(name.find_first_not_of(L' ') == 1);
    if (state.waiting) return {false, L"等待" + name + L"播放"};
    if (!state.running) return {false, L"未开启"};
    switch (state.capture.kind) {
    case CaptureState::Kind::Starting: return {};
    case CaptureState::Kind::NoDevice: return {false, kNoOutput};
    case CaptureState::Kind::InUse: return {false, L"输出设备被独占"};
    case CaptureState::Kind::Unsupported: return {false, L"此版本 Windows 不支持录制单个应用"};
    case CaptureState::Kind::Failed: return {false, L"录制出错", Fmt(L"错误 0x%08X", static_cast<unsigned>(state.capture.error))};
    case CaptureState::Kind::Recording: break;
    }
    if (state.capture.ended) return {false, first + L"已退出"};
    // As long as there is something to hear, what is wrong can be seen from the wave.
    if (silent && state.capture.silenced) return {true, L"录制被其他应用静音"};
    if (silent && program && program->muted) return {true, first + L"已静音"};
    return {true};
}

SaveOffer WhatCanBeSaved(const Replay::State& state, bool silent) {
    const bool recording = state.capture.kind == CaptureState::Kind::Recording && !state.capture.ended;
    // Silence is worth a file only if it is what was played.
    if (!state.running || state.held < 1 || (silent && !recording)) return {false, L"保存"};
    return {true, L"保存最近 " + LastedSoFar(state.held * 1000)};
}

std::vector<int> ReplayLengths(int now) {
    std::vector<int> all{15, 30, 60, 120};
    if (const auto at = std::ranges::lower_bound(all, now); at == all.end() || *at != now) all.insert(at, now);
    return all;
}

ReplayPlaces PlaceReplay(float height, int files) {
    constexpr float kWave = 104, kLeast = 48;  // the height of the wave before the list gets more than one row
    constexpr float kAbove = 12, kBelow = 8;   // the button
    const float room = height - kAbove - theme::kMainHeight - 2 * kBelow;
    ReplayPlaces p;
    p.rows = std::clamp(static_cast<int>((room - kWave) / kFileRow), 1, std::clamp(files + 1, 1, static_cast<int>(kFiles)));
    p.wave = std::max(room - p.rows * kFileRow, kLeast);
    p.button = p.wave + kAbove;
    p.list = p.button + theme::kMainHeight + kBelow;
    return p;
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

// What is held, as a waveform: as wide as the buffer is long, the newest at the right.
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
            for (Bar& b : bars) {
                peak_ = std::max(peak_, b.peak);
                // Heights are whole pixels, so that nothing is drawn again for less.
                b.half = b.peak > 0 ? std::max(1, static_cast<int>(std::lround(Bounds().h / 2 * Scale() * MeterLength(b.peak)))) : 0;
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
    // Seconds until there is something new to see. Silence does not move, but a sound that begins is to show at once.
    double UntilItMoves() const {
        const float pixels = Bounds().w * Scale();
        return peak_ > 0 && pixels > 0 ? std::max(seconds_ / pixels, 1 / 30.0) : 0.1;
    }

protected:
    Size OnMeasure(Size available) override { return available; }
    bool TakesPointer() const override { return true; }  // for its tip

    void Paint(Canvas& canvas) override {
        const float px = canvas.Pixel(), w = Bounds().w, start = w - std::max(known_, 0) * px, middle = canvas.Snap(Bounds().h / 2);
        PaintUnknown(canvas, {0, 0, start, Bounds().h});
        if (known_ <= 0) return;
        canvas.Fill({start, middle - px, w - start, 2 * px}, 0, White(0.16f));
        const int width = Pitch() - std::max(1, Pitch() / 3);
        // What is only what is left of a recording is not what the panel is at.
        const Color color = recording_ ? theme::Accent().bright : White(0.34f);
        canvas.PushClip({start, 0, w - start, Bounds().h});
        for (const Bar& b : bars_)
            canvas.Fill({b.from * px, middle - b.half * px, std::min(width, b.to - b.from) * px, 2 * b.half * px}, width * px / 2, color);
        canvas.PopClip();
    }

private:
    struct Bar {
        int from = 0, to = 0;  // pixels
        float peak = 0;
        int half = 0;  // half its height, in pixels
        bool operator==(const Bar&) const = default;
    };
    // Pixels from one bar to the next.
    int Pitch() const { return std::max(3, static_cast<int>(std::lround(3 * Scale()))); }

    double seconds_ = 30;
    std::vector<audio::Column> columns_;
    std::vector<Bar> bars_;
    int known_ = -1;  // how many pixels, from the right, have been recorded
    bool recording_ = false;
    float peak_ = 0;
};

// The wave with what is to be said about it, the button, and the list.
class Recorder : public View {
public:
    Recorder() {
        wave = &Add<Wave>();
        words = &Add<StateWords>();
        dot = &Add<RecordingDot>();
        save = &Add<SayingButton>(L"保存", Button::Kind::Main, kSave);
        list = &Add<List>();
        list->Content().SetPadding({8, 0, 8, 8});
    }
    void SetFiles(int files) {
        if (files == files_) return;
        files_ = files;
        Settle();
    }

    Wave* wave;
    StateWords* words;
    RecordingDot* dot;
    SayingButton* save;
    List* list;

protected:
    Size OnMeasure(Size available) override { return available; }
    bool TakesPointer() const override { return true; }
    void OnHoverChanged() override { Settle(); }
    void OnLayout() override {
        const float w = Bounds().w, h = Bounds().h;
        const ReplayPlaces p = PlaceReplay(h, room_);
        const Size sign = dot->Measure({w, h});
        wave->Arrange({1, 0, std::max(0.0f, w - 2), p.wave});  // not over the edge of the panel
        words->Arrange({0, 0, w, p.wave});
        dot->Arrange({w - theme::kPadding - sign.w + 3, 3, sign.w, sign.h});
        save->Arrange({theme::kPadding, p.button, w - 2 * theme::kPadding, theme::kMainHeight});
        list->Arrange({0, p.list, w, std::max(0.0f, h - p.list)});
    }

private:
    // Makes room for the files there are. Not while the pointer is here: the button would move away from under it.
    void Settle() {
        if (Hovered() || room_ == files_) return;
        room_ = files_;
        InvalidateLayout();
    }
    int files_ = 0, room_ = 0;
};

// One that was saved.
struct File {
    std::wstring path;
    std::wstring what;   // whose sound it is
    double seconds = 0;  // how long
    double at = 0;       // when, in seconds since 1970
    bool silent = false;
    bool missing = false;  // was looked for and not found

    bool operator==(const File&) const = default;
};

// A line below the button.
struct Entry {
    enum class Kind {
        Saved,
        Leftover,  // can still be saved
        Failure,   // could not be
    } kind = Kind::Saved;
    std::wstring key, first, length, about, tip;
    bool current = false, missing = false;

    bool operator==(const Entry&) const = default;
};

class EntryRow : public ListRow {
public:
    EntryRow() : ListRow(12) {
        SetHeight(kFileRow);
        SetPadding({theme::kPadding - 8, 0, 4, 0});
        first_ = &Add<Label>();
        length_ = &Add<Label>();
        length_->SetColor(theme::kTextDim);
        about_ = &Add<Label>();
        about_->SetColor(theme::kTextDim);
        about_->SetGrow(1);
        button_ = &Add<IconButton>(kFolder);
        button_->SetQuiet(true);
        button_->onClick = [this] { Call(onClick); };
    }

    // The columns of all rows are as wide as these.
    void Bind(const Entry& e, float firstWidth, float lengthWidth, std::function<void()> act) {
        const bool leftover = e.kind == Entry::Kind::Leftover;
        first_->SetText(e.first);
        first_->SetColor(e.missing ? theme::kTextDim : theme::kText);
        first_->SetWidth(firstWidth);
        length_->SetText(e.length);
        length_->SetWidth(lengthWidth);
        length_->SetVisible(e.kind != Entry::Kind::Failure);
        about_->SetText(e.about);
        button_->SetGlyph(leftover ? kSave : kFolder);
        button_->SetTip(leftover ? L"保存" : L"打开文件夹");
        button_->SetEnabled(!e.missing);
        button_->SetVisible(e.kind != Entry::Kind::Failure);
        SetTip(e.tip);
        SetCurrent(e.current);
        onClick = e.missing ? nullptr : std::move(act);
    }

private:
    Label* first_;
    Label* length_;
    Label* about_;
    IconButton* button_;
};

float WidthOf(const std::wstring& text) {
    Label label(text);
    return std::ceil(label.Measure({kUnbounded, kUnbounded}).w);
}

// ---------------------------------------------------------------- the panel

class ReplayPanel : public Panel {
public:
    ReplayPanel(Services& services, std::shared_ptr<Replay> replay, std::shared_ptr<audio::Sessions> sessions, ReplayOutside outside)
        : Panel(services, {.id = L"replay",
                           .title = L"回放缓冲",
                           .glyph = kRecord,
                           .intent = Intent::Capture,
                           .size = {380, 329},
                           .least = {310, 209}}),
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
        lengths_.clear();
        sources_.clear();
        choices_.clear();
        entries_.reset();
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
        view_.length = &bar->Add<DropDown>();
        view_.length->SetCompact(true);
        view_.length->SetTip(L"缓冲时长");
        view_.length->onSelect = [this](int i) { ChooseLength(lengths_[static_cast<size_t>(i)]); };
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
        r.dot->SetVisible(does.recording);

        if (!state.saving) savingSince_ = SceneTime();
        const bool slow = state.saving && SceneTime() - savingSince_ > kSlow;
        const SaveOffer offer = WhatCanBeSaved(state, r.wave->Silent());
        r.save->Say(slow ? L"正在保存" : offer.text);
        r.save->SetEnabled(offer.possible && !slow);

        ShowLengths(static_cast<int>(std::lround(state.seconds)));
        ShowSources();
        ShowEntries(state);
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

    void ChooseLength(int seconds) {
        services_.settings.Section(L"replay").Set(L"seconds", seconds);
        services_.settings.SaveSoon();
        const Replay::State state = replay_->Now();
        if (state.waiting) replay_->Wait(state.program);
        else if (state.running) replay_->Start(state.source, state.program);
        Show();
    }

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
        std::vector<File> files = Files();
        files.insert(files.begin(), {saved.path, saved.program.empty() ? kEverythingStored : saved.program, saved.seconds, outside_.clock(), saved.silent});
        if (files.size() > kFiles) files.resize(kFiles);
        json::Value all = json::Value::Array();
        for (const File& f : files) {
            json::Value file = json::Value::Object();
            file.Set(L"path", f.path);
            file.Set(L"what", f.what);
            file.Set(L"seconds", f.seconds);
            file.Set(L"at", f.at);
            if (f.silent) file.Set(L"silent", true);
            all.Append(std::move(file));
        }
        Settings().Set(L"files", std::move(all));
        SaveSettings();
    }

    std::vector<File> Files() {
        std::vector<File> files;
        for (const json::Value& f : Settings()[L"files"].Items()) {
            const std::wstring path = f[L"path"].AsString();
            if (path.empty() || files.size() == kFiles) continue;
            files.push_back({path, f[L"what"].AsString(kEverythingStored), f[L"seconds"].AsNumber(), f[L"at"].AsNumber(), f[L"silent"].AsBool(),
                             std::ranges::find(missing_, path) != missing_.end()});
        }
        return files;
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

    void ShowLengths(int now) {
        if (std::vector<int> lengths = ReplayLengths(now); lengths != lengths_) {
            lengths_ = std::move(lengths);
            std::vector<Choice> choices;
            for (int s : lengths_) choices.push_back({LastedSoFar(s * 1000.0)});
            view_.length->SetChoices(std::move(choices));
        }
        view_.length->SetSelected(static_cast<int>(std::ranges::find(lengths_, now) - lengths_.begin()));
    }

    void ShowSources() {
        if (view_.source->IsOpen()) return;  // another list would close it under the pointer
        std::vector<Source> sources{{}};
        std::vector<Choice> choices{{kEverything}};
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
        view_.source->SetTip(L"来源：" + choices_[static_cast<size_t>(selected)].text);
    }

    void ShowEntries(const Replay::State& state) {
        std::vector<Entry> entries;
        if (failed_) entries.push_back({Entry::Kind::Failure, L"failure", L"保存失败", L"", ReplayNotice(*failed_).text, failed_->folder, true});
        if (state.leftover)
            entries.push_back({Entry::Kind::Leftover, L"leftover", L"未保存", ReplayLength(state.leftover->seconds),
                               state.leftover->program.empty() ? kEverything : state.leftover->program});
        const std::vector<File> files = Files();
        const SYSTEMTIME now = ClockAt(outside_.clock());
        for (const File& f : files) {
            const SYSTEMTIME at = ClockAt(f.at);
            const bool today = at.wDay == now.wDay && at.wMonth == now.wMonth && at.wYear == now.wYear;
            entries.push_back({Entry::Kind::Saved, f.path, today ? OnTheClock(at, now, true) : Fmt(L"%d 月 %d 日", at.wMonth, at.wDay),
                               ReplayLength(f.seconds),
                               f.missing                        ? L"文件不存在"
                               : f.silent                       ? L"无声"
                               : f.what == kEverythingStored ? kEverything
                                                                : f.what,
                               f.path, &f == &files.front() && SceneTime() < highlightUntil_, f.missing});
        }
        if (entries == entries_) return;
        float first = 0, length = 0;
        for (const Entry& e : entries) {
            first = std::max(first, WidthOf(e.first));
            length = std::max(length, WidthOf(e.length));
        }
        view_.recorder->SetFiles(static_cast<int>(entries.size()));
        view_.recorder->list->Sync<EntryRow>(entries, [](const Entry& e) { return e.key; }, [&](EntryRow& row, const Entry& e) {
            std::function<void()> act;
            if (e.kind == Entry::Kind::Saved) act = [this, path = e.key] { Open(path); };
            if (e.kind == Entry::Kind::Leftover)
                act = [this] {
                    failed_.reset();
                    replay_->SaveLeftover();
                };
            row.Bind(e, first, length, std::move(act));
        });
        entries_ = std::move(entries);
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
        DropDown* length = nullptr;
    } view_;
    double highlightUntil_ = 0, savingSince_ = 0;  // on the scene's clock
    std::vector<int> lengths_;                     // what view_.length offers
    std::vector<Source> sources_;                  // and view_.source
    std::vector<Choice> choices_;
    std::optional<std::vector<Entry>> entries_;  // what is in the list
};

}  // namespace

std::unique_ptr<Panel> MakeReplayPanel(Services& services, std::shared_ptr<Replay> replay, std::shared_ptr<audio::Sessions> sessions,
                                       ReplayOutside outside) {
    return std::make_unique<ReplayPanel>(services, std::move(replay), std::move(sessions), std::move(outside));
}

void RegisterReplayPanel(Services& services, Panels& panels, std::shared_ptr<Replay> replay, std::shared_ptr<audio::Sessions> sessions) {
    panels.Add(MakeReplayPanel(services, std::move(replay), std::move(sessions)));
}

}  // namespace mixbar
