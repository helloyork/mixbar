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

constexpr wchar_t kComputer[] = L"整台电脑";

constexpr size_t kFiles = 5;          // how many of those saved are listed
constexpr double kShowSaved = 6;      // seconds
constexpr float kLow = 0.25f;         // a volume in the mixer that makes a recording too quiet to be of much use
constexpr float kFaint = 0.01f;       // the loudest sample of one that is: -40 dBFS
constexpr double kEnoughToJudge = 5;  // seconds

// Lengths of files are measured in frames: 29.99 s are 30.
std::wstring FileLength(double seconds) {
    return seconds < 1 ? std::wstring(L"不到 1 秒") : LastedSoFar((seconds + 0.05) * 1000);
}

// The name of a program inside a Chinese sentence: spaces go between Chinese and Latin letters only.
std::wstring Within(const std::wstring& name) {
    const auto latin = [](wchar_t c) { return c < 0x2E80; };
    if (name.empty()) return name;
    return (latin(name.front()) ? L" " : L"") + name + (latin(name.back()) ? L" " : L"");
}

}  // namespace

// ---------------------------------------------------------------- the words

std::wstring HeldWords(double held, double seconds) {
    const std::wstring all = LastedSoFar(seconds * 1000);
    if (held >= seconds) return L"始终保留最近 " + all;
    return (held < 1 ? std::wstring(L"刚开始录") : L"已录下 " + LastedSoFar(held * 1000)) + L"，满 " + all + L"后只留最新的";
}

ReplayDoes WhatReplayDoes(const Replay::State& state) {
    const std::wstring name = Within(state.program), first = name.substr(name.find_first_not_of(L' ') == 1);
    if (state.waiting) return {false, L"等待" + name + L"出声", L"它没有在运行，或者还没出过声。一出声就自动开始录，现在没有录任何声音。"};
    if (!state.running) return {false, L"没有在录", L""};
    switch (state.capture.kind) {
    case CaptureState::Kind::Starting: return {false, L"正在开始录…", HeldWords(state.held, state.seconds)};
    case CaptureState::Kind::NoDevice: return {false, L"没有输出设备，录不到声音", L"接上耳机或音箱后自动接着录。"};
    case CaptureState::Kind::InUse:
        return {false, L"输出设备被独占，录不到声音", L"有程序独占了输出设备。它放开后自动接着录，也可以在那个程序里关闭独占模式。"};
    case CaptureState::Kind::Unsupported:
        return {false, L"这个版本的 Windows 不能只录一个程序", L"需要 Windows 10 2004 或更新的版本。请把来源改为整台电脑。"};
    case CaptureState::Kind::Failed:
        return {false, L"录音出错，正在重试",
                Fmt(L"Windows 报告错误 0x%08X。如果一直不恢复，请换一个输出设备，或者关闭面板再打开。",
                    static_cast<unsigned>(state.capture.error))};
    case CaptureState::Kind::Recording: break;
    }
    if (state.capture.ended) return {false, first + L"已退出", L"它再次出声时自动接着录。退出前录下的现在还能存。"};
    return {true, name.empty() ? std::wstring(L"正在录整台电脑的声音") : L"正在录" + name + L"的声音", HeldWords(state.held, state.seconds)};
}

std::wstring ReplayWarning(const Replay::State& state, const audio::Program* program, float peak) {
    if (!state.running || state.capture.kind != CaptureState::Kind::Recording || state.capture.ended) return {};
    if (state.capture.silenced) return L"有别的程序不断把 Mixbar 的录音调低或静音，录下来的可能很轻，或者没有声音。";
    if (program && program->muted) return L"这个程序已静音，录下来的也没有声音。";
    if (program && program->volume <= kLow)
        return Fmt(L"这个程序的音量只有 %d%%，录下来的也这么轻。", static_cast<int>(std::lround(program->volume * 100)));
    if (state.held >= kEnoughToJudge && peak > 0 && peak < kFaint) return L"录到的声音很轻。程序或系统的音量调得低时，录下来的也会轻。";
    return {};
}

std::wstring SaveHint(const Replay::State& state) {
    if (state.saving > 0) return L"正在存…";
    if (!state.running || state.held < 1) return L"还没有可存的声音";
    return L"存下最近 " + LastedSoFar(state.held * 1000) + (WhatReplayDoes(state).recording ? L"，录音不中断" : L"");
}

std::wstring SavedWords(const SavedReplay& saved) {
    switch (saved.outcome) {
    case Outcome::Done: return L"已存下 " + FileLength(saved.seconds) + (saved.silent ? L"，其中没有声音" : L"");
    case Outcome::Failed: return L"没能存下";
    default: return L"还没有可存的声音";
    }
}

std::wstring SaveFailure(const SavedReplay& saved, double seconds) {
    if (saved.outcome != Outcome::Failed) return {};
    std::wstring words = L"没能存下：" + ReplayNotice(saved).text + L"。";
    if (!saved.folder.empty()) words += L"保存位置是 " + saved.folder + L"。";
    return words + L"这段声音会在 " + LastedSoFar(seconds * 1000) + L"内被新的替换，请解决后尽快再存。";
}

std::vector<int> ReplayLengths(int now) {
    std::vector<int> all{15, 30, 60, 120};
    if (const auto at = std::ranges::lower_bound(all, now); at == all.end() || *at != now) all.insert(at, now);
    return all;
}

DWORD ProcessOf(const audio::Listing& list, const std::wstring& program, DWORD exited) {
    DWORD any = 0;
    for (const audio::Session& s : list.sessions) {
        if (s.program != program || !s.owner || s.owner == exited) continue;
        if (s.active) return s.owner;
        if (!any) any = s.owner;
    }
    return any;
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

// What is held, as a waveform: as wide as the buffer is long, the newest at the right. Below it, what its ends
// stand for.
class Wave : public View {
public:
    Wave() {
        for (TextBlock* t : {&then_, &now_}) t->SetStyle(TextStyle::Caption);
        now_.SetText(L"现在");
    }

    // `sound` is null when nothing is held.
    void Set(const audio::Ring* sound, double seconds, double held) {
        const int pixels = static_cast<int>(std::lround(Bounds().w * Scale()));
        if (pixels <= 0) return;
        seconds_ = seconds;
        // A column for each pixel: they move on by whole pixels and keep their shape.
        columns_.resize(static_cast<size_t>(pixels));
        if (sound) sound->Envelope(audio::Now(), seconds, columns_.data(), columns_.size());
        std::vector<int> halves(columns_.size());
        const float most = kWave / 2 * Scale();
        peak_ = 0;
        for (size_t i = 0; sound && i < columns_.size(); ++i) {
            const audio::Column& c = columns_[i];
            const float peak = std::max({-c.low.left, -c.low.right, c.high.left, c.high.right, 0.0f});
            peak_ = std::max(peak_, peak);
            if (peak > 0) halves[i] = std::max(1, static_cast<int>(std::lround(most * MeterLength(peak))));
        }
        const int known = sound ? static_cast<int>(std::lround(pixels * std::clamp(held / seconds, 0.0, 1.0))) : 0;
        const bool words = then_.SetText(Ago(seconds * 1000));
        if (!words && known == known_ && halves == halves_) return;
        known_ = known;
        halves_ = std::move(halves);
        Invalidate();
    }

    float Peak() const { return peak_; }  // the loudest sample held
    // Seconds until there is something new to see. Silence does not move, but a sound that begins is to show at once.
    double UntilItMoves() const {
        const float pixels = Bounds().w * Scale();
        return peak_ > 0 && pixels > 0 ? std::max(seconds_ / pixels, 1 / 30.0) : 0.1;
    }

protected:
    Size OnMeasure(Size) override { return {120, kWave + kGap + LineHeight(TextStyle::Caption)}; }

    void Paint(Canvas& canvas) override {
        const float px = canvas.Pixel(), w = Bounds().w, start = w - known_ * px, middle = canvas.Snap(kWave / 2);
        PaintUnknown(canvas, {0, 0, start, kWave});
        if (known_ > 0) {
            canvas.Fill({start, 0, w - start, kWave}, 3, White(0.05f));
            canvas.Fill({start, middle - px, w - start, 2 * px}, 0, White(0.22f));
        }
        const Color color = theme::Accent().bright;
        for (size_t i = 0; i < halves_.size();) {
            size_t end = i + 1;
            while (end < halves_.size() && halves_[end] == halves_[i]) ++end;
            if (const float h = halves_[i] * px; h > 0) canvas.Fill({i * px, middle - h, (end - i) * px, 2 * h}, 0, color);
            i = end;
        }
        const float top = kWave + kGap, right = now_.Measure(kUnbounded).w;
        canvas.Text(then_, {0, top}, then_.Measure(kUnbounded).w, theme::kTextFaint);
        canvas.Text(now_, {canvas.Snap(w - right), top}, right, theme::kTextDim);
    }

private:
    static constexpr float kWave = 56, kGap = 3;

    TextBlock then_, now_;
    double seconds_ = 30;
    std::vector<audio::Column> columns_;
    std::vector<int> halves_;  // half the height of each, in pixels; 0 for silence
    int known_ = -1;           // how many of them, from the right, have been recorded
    float peak_ = 0;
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

class FileRow : public ListRow {
public:
    FileRow(const File& file, const std::wstring& when, bool current) : ListRow(10) {
        SetPadding({10, 2, 4, 2});
        Add<Label>(when);
        std::wstring about = L"找不到了，可能已移走或删除";
        if (!file.missing) about = FileLength(file.seconds) + L"，" + (file.silent ? L"没有声音" : file.what);
        Add<Label>(about, TextStyle::Caption).SetGrow(1);
        auto& open = Add<IconButton>(kFolder);
        open.SetEnabled(!file.missing);
        open.onClick = [this] { Call(onOpen); };
        SetCurrent(current);
    }
    std::function<void()> onOpen;
};

// ---------------------------------------------------------------- the panel

class ReplayPanel : public Panel {
public:
    ReplayPanel(Services& services, std::shared_ptr<Replay> replay, std::shared_ptr<audio::Sessions> sessions, ReplayOutside outside)
        : Panel(services, {.id = L"replay",
                           .title = L"回放缓冲",
                           .glyph = kRecord,
                           .intent = Intent::Capture,
                           .size = {380, 540},
                           .least = {320, 400}}),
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
        MakeRecorder(root->Add<Column>());
        root->Add<Divider>();
        auto& scroll = root->Add<ScrollView>();
        scroll.SetGrow(1);
        MakeSettings(scroll.Content());
        root->Add<Divider>();
        auto& foot = root->Add<Label>(L"面板开着就一直录，收起叠层、重启 Mixbar 后也会继续。关闭面板就停止，没存下的声音随即清除。", TextStyle::Caption);
        foot.SetWrap(true);
        foot.SetMargin({theme::kPadding, 9, theme::kPadding, 11});

        lengths_.clear();
        sources_.clear();
        choices_.clear();
        shownFiles_.reset();
        Follow();
        return root;
    }
    void DestroyView() override {
        view_ = {};
        showSavedUntil_ = 0;
        failed_.reset();  // it has been seen
        Follow();
    }

    void Refresh() override {
        const Replay::State state = replay_->Now();
        const ReplayDoes does = WhatReplayDoes(state);
        view_.sign->SetOn(does.recording);
        view_.title->SetText(does.title);
        view_.text->SetText(does.text);
        view_.wave->Set(replay_->Sound().get(), state.seconds, state.held);

        const std::wstring warning = failed_ ? SaveFailure(*failed_, state.seconds) : ReplayWarning(state, Chosen(), view_.wave->Peak());
        view_.warning->SetText(warning);
        view_.warning->SetColor(failed_ ? theme::kOff : theme::kText);
        view_.warning->SetVisible(!warning.empty());

        const bool justSaved = state.last && !state.saving && SceneTime() < showSavedUntil_;
        view_.save->SetEnabled(state.running && state.held >= 1);
        view_.saved->SetText(justSaved ? SavedWords(*state.last) : SaveHint(state));
        view_.saved->SetColor(!justSaved ? theme::kTextDim : failed_ ? theme::kOff : theme::kText);

        ShowLengths(static_cast<int>(std::lround(state.seconds)));
        ShowSources();
        ShowFiles(justSaved && state.last->outcome == Outcome::Done);
    }

private:
    // A program as the user chose it, whether or not it is there now. Without a key: the whole computer.
    struct Source {
        std::wstring key, name, path;
        bool operator==(const Source&) const = default;
    };

    void MakeRecorder(Column& top) {
        top.SetPadding({theme::kPadding, 12, theme::kPadding, 12});
        auto& status = top.Add<Row>(8.0f);
        view_.sign = &status.Add<RecordingSign>();
        view_.title = &status.Add<Label>(L"", TextStyle::Strong);
        view_.title->SetGrow(1);
        view_.text = &top.Add<Label>(L"", TextStyle::Caption);
        view_.text->SetWrap(true);
        view_.text->SetMargin({0, 2, 0, 0});
        view_.wave = &top.Add<Wave>();
        view_.wave->SetMargin({0, 10, 0, 0});
        auto& save = top.Add<Row>(12.0f);
        save.SetMargin({0, 10, 0, 0});
        view_.save = &save.Add<Button>(L"存下来", Button::Kind::Primary, kSave);
        view_.save->onClick = [this] {
            failed_.reset();
            replay_->Save();
        };
        view_.saved = &save.Add<Label>(L"", TextStyle::Caption);
        view_.saved->SetGrow(1);
        // Below the button, which is not to move away from under the pointer when this comes or goes.
        view_.warning = &top.Add<Label>(L"", TextStyle::Caption);
        view_.warning->SetWrap(true);
        view_.warning->SetMargin({0, 10, 0, 0});
    }

    void MakeSettings(Column& more) {
        constexpr float kSide = 4, kInset = theme::kPadding - kSide;  // rows of files reach further out than the rest
        more.SetPadding({kSide, 12, kSide, 8});
        const auto setting = [&](const wchar_t* name, float above) -> Row& {
            auto& row = more.Add<Row>(12.0f);
            row.SetMargin({kInset, above, kInset, 0});
            row.Add<Label>(name);
            return row;
        };
        view_.length = &setting(L"保留", 0).Add<Segmented>();
        view_.length->SetGrow(1);
        view_.length->onSelect = [this](int i) { ChooseLength(lengths_[static_cast<size_t>(i)]); };
        view_.source = &setting(L"来源", 8).Add<DropDown>();
        view_.source->SetGrow(1);
        view_.source->onSelect = [this](int i) { ChooseSource(sources_[static_cast<size_t>(i)]); };
        auto& hint = more.Add<Label>(L"换来源会从头录，已录下的不保留。没出过声的程序不在列表里。", TextStyle::Caption);
        hint.SetWrap(true);
        hint.SetMargin({kInset, 6, kInset, 0});
        more.Add<Label>(L"最近存下的").SetMargin({kInset, 14, kInset, 2});
        view_.files = &more.Add<Column>();
    }

    // ---- What is recorded

    void Record(const Source& source) {
        source_ = source;
        silence_.reset();
        if (source.key.empty()) {
            replay_->Start();
        } else if (const DWORD pid = ProcessOf(list_, source.key, 0)) {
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
        if (const DWORD pid = ProcessOf(list_, source_.key, state.capture.ended ? state.source.pid : 0)) {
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
        if (state.saving < saving_ && state.last) OnSaved(*state.last, state.program);
        saving_ = state.saving;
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
        Record(source);
        Show();
    }

    void OnSaved(const SavedReplay& saved, const std::wstring& program) {
        failed_.reset();
        if (saved.outcome == Outcome::Failed) failed_ = saved;
        if (view_.wave) showSavedUntil_ = SceneTime() + kShowSaved;
        if (saved.outcome != Outcome::Done) return;
        std::vector<File> files = Files();
        files.insert(files.begin(), {saved.path, program.empty() ? kComputer : program, saved.seconds, outside_.clock(), saved.silent});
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
            files.push_back({path, f[L"what"].AsString(kComputer), f[L"seconds"].AsNumber(), f[L"at"].AsNumber(), f[L"silent"].AsBool(),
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
        std::vector<Choice> choices{{L"整台电脑（默认输出设备）"}};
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
            choices.push_back({source_.name + (known_ ? L"（等待出声）" : L"")});
        }
        if (sources != sources_ || choices != choices_) {
            sources_ = std::move(sources);
            choices_ = choices;
            view_.source->SetChoices(std::move(choices));
        }
        view_.source->SetSelected(selected);
    }

    void ShowFiles(bool justSaved) {
        const SYSTEMTIME now = ClockAt(outside_.clock());
        ShownFiles shown{Files(), justSaved, now.wDay};
        if (shown == shownFiles_) return;
        view_.files->RemoveAll();
        for (size_t i = 0; i < shown.files.size(); ++i) {
            const File& f = shown.files[i];
            const SYSTEMTIME at = ClockAt(f.at);
            const bool today = at.wDay == now.wDay && at.wMonth == now.wMonth && at.wYear == now.wYear;
            auto& row = view_.files->Add<FileRow>(f, OnTheClock(at, now, today), !i && justSaved);
            row.onOpen = [this, path = f.path] { Open(path); };
        }
        if (shown.files.empty()) {
            const std::wstring folder = services_.settings.Root()[L"replay"][L"folder"].AsString();
            auto& none = view_.files->Add<Label>(folder.empty() ? std::wstring(L"还没有。WAV 文件会放在「音乐」文件夹的 Mixbar 里。")
                                                                : L"还没有。WAV 文件会放在 " + folder + L"。",
                                                 TextStyle::Caption);
            none.SetWrap(true);
            none.SetMargin({10, 0, 10, 4});
        }
        shownFiles_ = std::move(shown);
    }

    struct ShownFiles {
        std::vector<File> files;
        bool justSaved = false;  // the first of them was
        int day = 0;             // the one of today; those of others have a date
        bool operator==(const ShownFiles&) const = default;
    };

    const std::shared_ptr<Replay> replay_;
    const std::shared_ptr<audio::Sessions> sessions_;
    const ReplayOutside outside_;

    std::shared_ptr<int> alive_;  // from Start to Stop
    Source source_;
    std::unique_ptr<audio::Subscription> watch_, listing_, silence_;
    audio::Listing list_;
    bool known_ = false;  // list_ is
    int saving_ = 0;
    std::optional<SavedReplay> failed_;  // the last one, until it was seen or another was saved
    std::vector<std::wstring> missing_;

    struct {
        Ticker* ticker = nullptr;
        RecordingSign* sign = nullptr;
        Label* title = nullptr;
        Label* text = nullptr;
        Wave* wave = nullptr;
        Label* warning = nullptr;
        Button* save = nullptr;
        Label* saved = nullptr;
        Segmented* length = nullptr;
        DropDown* source = nullptr;
        Column* files = nullptr;
    } view_;
    double showSavedUntil_ = 0;  // on the scene's clock
    std::vector<int> lengths_;   // what view_.length offers
    std::vector<Source> sources_;  // and view_.source
    std::vector<Choice> choices_;
    std::optional<ShownFiles> shownFiles_;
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
