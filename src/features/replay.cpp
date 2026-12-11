#include "features/replay.h"

#include <knownfolders.h>
#include <objbase.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <mutex>

#include "audio/background.h"
#include "audio/wav.h"
#include "core/log.h"
#include "core/tr.h"
#include "core/ui_thread.h"
#include "features/panels/time_words.h"

namespace mixbar {

using audio::Frame;
using audio::kRate;
using Outcome = SavedReplay::Outcome;

namespace {

// Segoe Fluent Icons.
constexpr wchar_t kRecord = 0xE7C8, kSaved = 0xE74E;  // Record, Save

constexpr int kDefaultSeconds = 30, kLeastSeconds = 5, kMostSeconds = 300;
constexpr int64_t kTooLittle = kRate / 10;  // frames not worth a file

constexpr DWORD kExitWaitMs = 5000;

std::optional<audio::CaptureSource> g_startWith;  // see StartReplayWithMixbar

std::wstring MusicFolder() {
    PWSTR path = nullptr;
    std::wstring folder;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Music, KF_FLAG_CREATE, nullptr, &path))) folder = path;
    CoTaskMemFree(path);
    return folder;
}

std::wstring Reason(DWORD error) {
    switch (error) {
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL: return Tr(Str::DiskFull);
    case ERROR_ACCESS_DENIED:
    case ERROR_WRITE_PROTECT: return Tr(Str::CannotWriteToFolder);
    case ERROR_PATH_NOT_FOUND:
    case ERROR_FILE_NOT_FOUND:
    case ERROR_INVALID_NAME:
    case ERROR_BAD_PATHNAME:
    case ERROR_BAD_NETPATH:
    case ERROR_NOT_READY: return Tr(Str::FolderNotThere);
    default: return Tr(Str::WriteError, error);
    }
}

}  // namespace

double ReplaySeconds(const Store& settings) {
    return std::clamp(settings.Root()[L"replay"][L"seconds"].AsInt(kDefaultSeconds), kLeastSeconds, kMostSeconds);
}

std::wstring ReplayFolder(const std::wstring& chosen, const std::wstring& music) {
    wchar_t path[1024];
    const DWORD n = ExpandEnvironmentStringsW(chosen.empty() ? L"Mixbar" : chosen.c_str(), path, ARRAYSIZE(path));
    if (!n || n > ARRAYSIZE(path)) return {};
    const bool absolute = (path[0] && path[1] == L':' && path[2] == L'\\') || (path[0] == L'\\' && path[1] == L'\\');
    if (absolute) return path;
    return music.empty() ? std::wstring() : music + L"\\" + path;
}

SavedReplay SaveReplay(const audio::Ring& sound, audio::Ticks when, double seconds, const std::wstring& folder,
                       const std::wstring& what, const SYSTEMTIME& at) {
    SavedReplay saved;
    const int64_t to = sound.PositionAt(when);
    // The sound of a moment arrives some 10 ms after it. If nothing comes for longer, nothing is playing.
    for (int i = 0; i < 6 && sound.End() < to; ++i) Sleep(10);

    int64_t from = std::max<int64_t>(to - std::llround(seconds * kRate), 0);
    std::vector<uint8_t> pcm(static_cast<size_t>(std::max<int64_t>(to - from, 0)) * audio::kWavFrameBytes);
    Frame part[4096];
    size_t filled = 0;
    float peak = 0;
    for (int64_t position = from; position < to;) {
        const size_t n = static_cast<size_t>(std::min<int64_t>(to - position, std::size(part)));
        if (const size_t lost = sound.Read(position, part, n)) {
            // It took us so long to get here that the beginning has been overwritten. The file begins later.
            position += static_cast<int64_t>(lost);
            from = position;
            filled = 0;
            continue;
        }
        for (size_t i = 0; i < n; ++i) peak = std::max({peak, std::abs(part[i].left), std::abs(part[i].right)});
        audio::ToPcm24(part, n, pcm.data() + filled);
        filled += n * audio::kWavFrameBytes;
        position += static_cast<int64_t>(n);
    }
    saved.folder = folder;
    if (to - from < kTooLittle) {
        saved.outcome = Outcome::Nothing;
        return saved;
    }
    pcm.resize(filled);

    const audio::WavFile file = folder.empty() ? audio::WavFile{{}, ERROR_PATH_NOT_FOUND} : audio::WriteWav(folder, what, at, pcm);
    saved.outcome = file.path.empty() ? Outcome::Failed : Outcome::Done;
    saved.path = file.path;
    saved.error = file.error;
    saved.seconds = static_cast<double>(to - from) / kRate;
    saved.silent = peak == 0;
    return saved;
}

std::wstring ReplayLength(double seconds) {
    return seconds < 1 ? Tr(Str::LessThanASecond) : LastedSoFar((seconds + 0.05) * 1000);
}

wheel::Item ReplaySector(const Replay::State& state) {
    wheel::Item item{Tr(Str::SaveReplay), kRecord};
    if (!state.running) {
        item.label = Tr(Str::ReplayBuffer);
        item.detail = Tr(state.waiting ? Str::Waiting : Str::Off);
    } else {
        item.detail = state.held < 1 ? Tr(Str::Empty) : ReplayLength(state.held);
    }
    return item;
}

ui::Notice ReplayNotice(const SavedReplay& saved) {
    ui::Notice n;
    n.glyph = kRecord;
    n.tone = ui::Notice::Tone::Quiet;
    switch (saved.outcome) {
    case Outcome::Done:
        n.title = Tr(Str::ReplaySaved);
        n.text = saved.silent ? Tr(Str::LengthSilent, ReplayLength(saved.seconds)) : ReplayLength(saved.seconds);
        n.glyph = kSaved;
        n.tone = ui::Notice::Tone::Plain;
        break;
    case Outcome::NotRunning: n.title = Tr(Str::ReplayBufferOff); break;
    case Outcome::Nothing: n.title = Tr(Str::ReplayBufferEmpty); break;
    case Outcome::Failed:
        n.title = Tr(Str::CouldNotSave);
        n.text = Reason(saved.error);
        break;
    }
    return n;
}

// ---------------------------------------------------------------- the buffer

// The files being written now. Outlives the Replay if the disk takes longer than anybody can wait.
struct Replay::Writing {
    std::mutex lock;
    std::condition_variable ended;
    int files = 0;

    void Begin() {
        std::lock_guard<std::mutex> hold(lock);
        ++files;
    }
    void End() {
        std::lock_guard<std::mutex> hold(lock);
        --files;
        ended.notify_all();
    }
};

Replay::Replay(Store& settings) : settings_(settings), writing_(std::make_shared<Writing>()) {}

Replay::~Replay() {
    capture_.reset();
    {
        std::unique_lock<std::mutex> hold(writing_->lock);
        writing_->ended.wait_for(hold, std::chrono::milliseconds(kExitWaitMs), [&] { return writing_->files == 0; });
    }
    audio::WaitForCapturesToEnd(1000);
}

void Replay::Start(const audio::CaptureSource& source, const std::wstring& program, bool sameProgram) {
    const double seconds = ReplaySeconds(settings_);
    if (capture_ && state_.source == source && state_.seconds == seconds) return;
    const bool goesOn = capture_ && (sameProgram || state_.source == source);
    state_.running = true;
    state_.waiting = false;
    if (!goesOn) {
        Leave();
        state_.since = std::chrono::system_clock::now();
    }
    state_.seconds = seconds;
    state_.source = source;
    state_.program = program;
    // The new one first: if it is the same source, its thread goes on.
    auto capture = std::make_unique<audio::Capture>(source, seconds, [this] { Changed(); }, goesOn ? capture_.get() : nullptr);
    capture_ = std::move(capture);
    Log(L"replay: keeping the last %.0f s of %ls%ls", seconds, program.empty() ? L"what plays" : program.c_str(),
        goesOn ? L", with what there was" : L"");
    Changed();
}

void Replay::Wait(const std::wstring& program) {
    if (state_.waiting && state_.program == program && state_.seconds == ReplaySeconds(settings_)) return;
    Leave();
    capture_.reset();
    state_.running = false;
    state_.waiting = true;
    state_.seconds = ReplaySeconds(settings_);
    state_.source = {};
    state_.program = program;
    Log(L"replay: waiting for %ls", program.c_str());
    Changed();
}

void Replay::Stop() {
    if (!capture_ && !state_.waiting) return;
    capture_.reset();
    left_.reset();
    state_.leftover.reset();
    state_.running = state_.waiting = false;
    Log(L"replay: stopped");
    Changed();
}

Replay::State Replay::Now() const {
    State state = state_;
    if (capture_) {
        state.capture = capture_->State();
        const double since = static_cast<double>(capture_->Sound()->PositionAt(audio::Now())) / kRate;
        state.held = std::clamp(since, 0.0, state.seconds);
    }
    return state;
}

void Replay::Save(std::function<void(const SavedReplay&)> done) {
    if (!capture_) {
        ui_thread::Post([alive = std::weak_ptr<int>(alive_), done = std::move(done)] {
            if (done && !alive.expired()) done({});
        });
        return;
    }
    Write(Held(), std::move(done));
}

Replay::Stretch Replay::Held() const {
    Stretch held{capture_->Sound(), audio::Now(), state_.seconds, state_.program};
    GetLocalTime(&held.at);
    return held;
}

void Replay::Leave() {
    if (!capture_) return;
    Stretch held = Held();
    // What was played in the last 10 ms or so has not arrived, and no longer will: the file ends before that. If nothing
    // has come for longer, nothing was playing.
    if (const int64_t missing = held.sound->PositionAt(held.until) - held.sound->End(); missing > 0 && missing < kRate / 10)
        held.until -= missing * audio::kSecond / kRate + 1;
    std::vector<audio::Column> columns(64);
    held.sound->Envelope(held.until, held.seconds, columns.data(), columns.size());
    const double seconds = Now().held;
    if (seconds < 1 || std::ranges::all_of(columns, [](const audio::Column& c) { return c == audio::Column{}; })) return;
    left_ = held;
    state_.leftover = {held.program, seconds};
}

void Replay::SaveLeftover() {
    if (!left_) return;
    const std::optional<Stretch> left = std::exchange(left_, std::nullopt);
    const std::optional<Leftover> about = std::exchange(state_.leftover, std::nullopt);
    Write(*left, [this, left, about](const SavedReplay& saved) {
        // Unless another has taken its place, or all is over.
        if (saved.outcome != Outcome::Failed || left_ || !(state_.running || state_.waiting)) return;
        left_ = left;
        state_.leftover = about;
    });
}

void Replay::DropLeftover() {
    if (!left_) return;
    left_.reset();
    state_.leftover.reset();
    Changed();
}

void Replay::Write(Stretch what, std::function<void(const SavedReplay&)> done) {
    ++state_.saving;
    writing_->Begin();
    audio::RunInBackground([this, alive = std::weak_ptr<int>(alive_), writing = writing_, what = std::move(what),
                            chosen = settings_.Root()[L"replay"][L"folder"].AsString(), done = std::move(done)]() mutable {
        SavedReplay saved = SaveReplay(*what.sound, what.until, what.seconds, ReplayFolder(chosen, MusicFolder()),
                                       what.program.empty() ? Tr(Str::ReplayFile) : Tr(Str::ReplayFileOf, what.program), what.at);
        saved.program = what.program;
        what.sound.reset();
        writing->End();
        Log(L"replay: %.2f s to %ls (%u)", saved.seconds, saved.path.empty() ? L"nowhere" : saved.path.c_str(), saved.error);
        ui_thread::Post([this, alive, saved, done = std::move(done)] {
            if (alive.expired()) return;
            --state_.saving;
            state_.last = saved;
            if (done) done(saved);
            if (!alive.expired()) Changed();
        });
    });
    Changed();
}

namespace {

class Watch : public audio::Subscription {
public:
    explicit Watch(std::shared_ptr<std::function<void()>> call) : call_(std::move(call)) {}

private:
    const std::shared_ptr<std::function<void()>> call_;
};

}  // namespace

std::unique_ptr<audio::Subscription> Replay::Subscribe(std::function<void()> changed) {
    auto call = std::make_shared<std::function<void()>>(std::move(changed));
    watchers_.push_back(call);
    return std::make_unique<Watch>(std::move(call));
}

void Replay::Changed() {
    std::erase_if(watchers_, [](const auto& w) { return w.expired(); });
    // Any of the calls may end any subscription, begin one, or destroy this.
    const auto now = watchers_;
    for (const auto& watcher : now)
        if (const auto call = watcher.lock()) (*call)();
}

// ---------------------------------------------------------------- the sector

namespace {

class SaveSector : public SectorAction {
public:
    SaveSector(Services& services, std::shared_ptr<Replay> replay) : services_(services), replay_(std::move(replay)) {}

    wheel::Item Describe(HWND) override { return ReplaySector(replay_->Now()); }

    void Run(HWND foreground) override {
        if (!replay_->Running()) {
            services_.shell.ShowPanel(L"replay");
            return;
        }
        replay_->Save([notices = &services_.notices, foreground](const SavedReplay& saved) {
            ui::Notice notice = ReplayNotice(saved);
            notice.window = foreground;
            notices->Show(notice);
        });
    }

private:
    Services& services_;
    const std::shared_ptr<Replay> replay_;
};

}  // namespace

void StartReplayWithMixbar(const audio::CaptureSource& source) {
    g_startWith = source;
}

void RegisterReplay(Services& services, Actions& actions, std::shared_ptr<Replay> replay) {
    if (g_startWith) replay->Start(*g_startWith);
    actions.Add(L"replay.save", std::make_unique<SaveSector>(services, std::move(replay)));
}

}  // namespace mixbar
