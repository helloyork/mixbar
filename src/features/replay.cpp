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
#include "core/ui_thread.h"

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

std::wstring Length(double seconds) {
    const int whole = static_cast<int>(std::floor(seconds + 0.05));
    return whole < 1 ? L"不到 1 秒" : Fmt(L" %d 秒", whole);
}

// A notice has one line for the path and cuts it off at the end, where the name of the file is. So of a long
// one only the last folder is shown, or not even that. Chinese characters are twice as wide as letters.
std::wstring Shown(const std::wstring& path) {
    constexpr size_t kFits = 60;
    const auto width = [](const std::wstring& s) {
        return s.size() + static_cast<size_t>(std::count_if(s.begin(), s.end(), [](wchar_t c) { return c >= 0x2E80; }));
    };
    const size_t name = path.rfind(L'\\');
    if (width(path) <= kFits || name == std::wstring::npos || !name) return path;
    const size_t folder = path.rfind(L'\\', name - 1);
    if (folder != std::wstring::npos && width(path.substr(folder)) < kFits) return L"…" + path.substr(folder);
    return path.substr(name + 1);
}

std::wstring Reason(DWORD error) {
    switch (error) {
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL: return L"磁盘空间不足";
    case ERROR_ACCESS_DENIED:
    case ERROR_WRITE_PROTECT: return L"没有写入保存文件夹的权限";
    case ERROR_PATH_NOT_FOUND:
    case ERROR_FILE_NOT_FOUND:
    case ERROR_INVALID_NAME:
    case ERROR_BAD_PATHNAME:
    case ERROR_BAD_NETPATH:
    case ERROR_NOT_READY: return L"找不到保存文件夹";
    default: return Fmt(L"写入文件时出错（错误 %u）", error);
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

wheel::Item ReplaySector(const Replay::State& state) {
    wheel::Item item{L"存下回放", kRecord};
    if (!state.running) {
        item.label = L"回放缓冲";
        item.detail = state.waiting ? L"等待出声" : L"未开启";
    } else {
        item.detail = state.held < 1 ? L"刚开始录" : L"最近" + Length(state.held);
    }
    return item;
}

ui::Notice ReplayNotice(const SavedReplay& saved) {
    ui::Notice n;
    n.glyph = kRecord;
    n.tone = ui::Notice::Tone::Quiet;
    switch (saved.outcome) {
    case Outcome::Done:
        n.title = L"已存下" + Length(saved.seconds);
        if (saved.silent) n.title += L"（没有声音）";
        n.text = Shown(saved.path);
        n.glyph = kSaved;
        n.tone = ui::Notice::Tone::Plain;
        break;
    case Outcome::NotRunning:
        n.title = L"回放缓冲未开启";
        n.text = L"打开它的面板后才开始录";
        break;
    case Outcome::Nothing:
        n.title = L"没有可存的回放";
        n.text = L"回放缓冲刚刚开启";
        break;
    case Outcome::Failed:
        n.title = L"没能存下回放";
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
    if (!goesOn) state_.since = std::chrono::system_clock::now();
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
    SYSTEMTIME at;
    GetLocalTime(&at);
    const std::wstring what = state_.program.empty() ? L"回放" : L"回放 " + state_.program;
    ++state_.saving;
    writing_->Begin();
    audio::RunInBackground([this, alive = std::weak_ptr<int>(alive_), writing = writing_, sound = capture_->Sound(), when = audio::Now(),
                            seconds = state_.seconds, chosen = settings_.Root()[L"replay"][L"folder"].AsString(), what, at,
                            done = std::move(done)]() mutable {
        const SavedReplay saved = SaveReplay(*sound, when, seconds, ReplayFolder(chosen, MusicFolder()), what, at);
        sound.reset();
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
