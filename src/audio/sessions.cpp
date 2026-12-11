#include "audio/sessions.h"

#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <future>
#include <mutex>
#include <utility>

#include "core/log.h"
#include "core/reach.h"
#include "core/tr.h"
#include "core/ui_thread.h"

namespace mixbar::audio {

using Microsoft::WRL::ComPtr;

namespace {

// Tells our own changes from other programs' in session events.
const GUID kEventContext = {0x0f6b7a52, 0x91c4, 0x4d0e, {0xb3, 0x2a, 0x7c, 0x15, 0xe8, 0x40, 0x9d, 0x36}};

// A device that has just come, or the audio service starting again, may refuse at first. Asked again
// this often, this many times, and only while somebody is subscribed.
constexpr DWORD kRetryMs = 1000;
constexpr int kRetries = 30;

// Whoever reads the sessions mostly changes some of them right after. What was opened for the reading is
// kept for this long, because opening it takes nearly all of the time.
constexpr DWORD kLingerMs = 100;

// How often the meters are read for SubscribeLevels. They hold a peak for 100 ms, so a program that stays
// would not need more than that. But the meter of a program that exits is gone with it: one that plays for
// 50 ms and exits can be read for about 67. Waits end with the system's clock, which ticks every 15.6 ms, so
// this comes out as 31.
constexpr double kMeterMs = 30;
constexpr double kDeliverMs = 100;  // and how often what they showed goes to the UI thread

std::wstring g_onlyUnder;  // see LimitSessionsTo

std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

std::wstring TakeString(LPWSTR s) {
    std::wstring out = s ? s : L"";
    CoTaskMemFree(s);
    return out;
}

// The executable in the name Windows files a session under, which is still there when the process is not:
// "{device}|\Device\HarddiskVolume5\apps\player.exe%b{number}". Empty for the system sounds and for store
// apps, which go by another kind of name.
std::wstring ExecutableIn(const std::wstring& identifier) {
    const size_t bar = identifier.find(L'|'), end = identifier.rfind(L"%b");
    if (bar == std::wstring::npos || end == std::wstring::npos || end <= bar) return {};
    const std::wstring path = identifier.substr(bar + 1, end - bar - 1);
    if (path.rfind(L"\\Device\\", 0) != 0) return {};
    wchar_t drive[] = L"A:", volume[MAX_PATH];
    for (; drive[0] <= L'Z'; ++drive[0]) {
        if (!QueryDosDeviceW(drive, volume, MAX_PATH)) continue;
        const size_t n = wcslen(volume);
        if (path.size() > n && path[n] == L'\\' && _wcsnicmp(path.c_str(), volume, n) == 0) return drive + path.substr(n);
    }
    return {};
}

// ---------------------------------------------------------------- what Windows tells us

enum Stale : unsigned {
    kValues = 1,    // a volume or a mute
    kSessions = 2,  // which sessions there are, or which are playing
    kDevices = 4,   // the devices, or the audio service itself
    kMutes = 8,     // whether a device is muted
};

// Set from Windows' threads, read by ours. Shared, because Windows may let go of a listener late.
struct Signal {
    std::atomic<unsigned> stale{0};
    HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    Signal() = default;
    Signal(const Signal&) = delete;
    ~Signal() { CloseHandle(wake); }
    void Mark(unsigned what) {
        stale.fetch_or(what);
        SetEvent(wake);
    }

    // New sessions as Windows announces them, kept only while somebody cannot wait for them to turn up in
    // the next list of all sessions.
    void KeepAnnounced(bool keep) {
        std::vector<ComPtr<IAudioSessionControl>> dropped;  // let go of after the lock
        std::lock_guard<std::mutex> hold(lock_);
        keep_ = keep;
        if (!keep) dropped.swap(announced_);
    }
    void Announce(IAudioSessionControl* session) {
        std::lock_guard<std::mutex> hold(lock_);
        if (keep_) announced_.emplace_back(session);
    }
    std::vector<ComPtr<IAudioSessionControl>> TakeAnnounced() {
        std::lock_guard<std::mutex> hold(lock_);
        return std::exchange(announced_, std::vector<ComPtr<IAudioSessionControl>>());
    }

private:
    std::mutex lock_;
    bool keep_ = false;
    std::vector<ComPtr<IAudioSessionControl>> announced_;
};

// One object listens to everything. It only notes what has to be read again: the callbacks run on
// Windows' threads, where calling back into Core Audio can deadlock.
class Listener : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                     IMMNotificationClient, IAudioSessionNotification, IAudioSessionEvents,
                                                     IAudioEndpointVolumeCallback> {
public:
    explicit Listener(std::shared_ptr<Signal> signal) : signal_(std::move(signal)) {}

    // IMMNotificationClient
    IFACEMETHODIMP OnDeviceStateChanged(LPCWSTR, DWORD) override { return Mark(kDevices); }
    IFACEMETHODIMP OnDeviceAdded(LPCWSTR) override { return Mark(kDevices); }
    IFACEMETHODIMP OnDeviceRemoved(LPCWSTR) override { return Mark(kDevices); }
    IFACEMETHODIMP OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

    // IAudioSessionNotification
    IFACEMETHODIMP OnSessionCreated(IAudioSessionControl* session) override {
        signal_->Announce(session);
        return Mark(kSessions);
    }

    // IAudioSessionEvents
    IFACEMETHODIMP OnDisplayNameChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    IFACEMETHODIMP OnIconPathChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    IFACEMETHODIMP OnSimpleVolumeChanged(float, BOOL, LPCGUID) override { return Mark(kValues); }
    IFACEMETHODIMP OnChannelVolumeChanged(DWORD, float*, DWORD, LPCGUID) override { return S_OK; }
    IFACEMETHODIMP OnGroupingParamChanged(LPCGUID, LPCGUID) override { return S_OK; }
    IFACEMETHODIMP OnStateChanged(AudioSessionState) override { return Mark(kSessions); }
    IFACEMETHODIMP OnSessionDisconnected(AudioSessionDisconnectReason reason) override {
        return Mark(reason == DisconnectReasonDeviceRemoval || reason == DisconnectReasonServerShutdown ? kDevices : kSessions);
    }

    // IAudioEndpointVolumeCallback
    IFACEMETHODIMP OnNotify(AUDIO_VOLUME_NOTIFICATION_DATA*) override { return Mark(kMutes); }

private:
    HRESULT Mark(unsigned what) {
        signal_->Mark(what);
        return S_OK;
    }
    std::shared_ptr<Signal> signal_;
};

// ---------------------------------------------------------------- what we hold of Core Audio

// The devices and sessions, as long as they are open. On the sessions' own thread only.
class Mixer {
public:
    explicit Mixer(std::shared_ptr<Signal> signal) : signal_(std::move(signal)) {}
    ~Mixer() { Close(); }

    bool IsOpen() const { return devices_ != nullptr; }
    bool Listening() const { return listener_ != nullptr; }
    bool Incomplete() const { return incomplete_; }  // a device did not open

    // With `listen`, what changes is marked in the signal from here on.
    void Open(bool listen);
    void Close();
    void ReadAgain(unsigned stale);
    void ReadPeaks();
    void Apply(const std::vector<Change>& changes);
    std::vector<Session> Sessions() const;

    // ---- for SubscribeLevels: reading the meters, between Meter(true) and Meter(false)

    void Meter(bool on);
    // Takes on the sessions that have just been announced, without going through all the others.
    void TakeAnnounced();
    // Reads the meters of the sessions that are playing. With `all` those of the others too: a stream has
    // started or stopped, and which one has not been found out yet.
    void ReadMeters(bool all);
    bool Playing() const;  // there is a meter worth reading
    double LastRead() const { return lastRead_; }
    bool HasLevels() const { return !levels_.empty(); }
    double FirstLevel() const { return levels_.front().levels.front().at; }
    Levels TakeLevels() { return std::exchange(levels_, Levels()); }

private:
    struct Held {
        Session info;
        ComPtr<IAudioSessionManager2> manager;  // the one it was listed by, if that is not its device's
        ComPtr<IAudioSessionControl2> control;
        ComPtr<ISimpleAudioVolume> volume;
        ComPtr<IAudioMeterInformation> meter;
        uint32_t number = 0;  // Track::session
        bool deviceMuted = false;  // this and the rest only while metering
        MeterFollower follower;
        std::shared_ptr<const Source> source;

        bool CanBeHeard() const { return meter && !info.muted && !deviceMuted; }
    };
    struct Device {
        std::wstring id;
        ComPtr<IMMDevice> device;
        ComPtr<IAudioSessionManager2> manager;  // announces new sessions; see ReadSessions for listing them
        bool listed = false;
        ComPtr<IAudioEndpointVolume> volume;  // this and the mute only while metering
        bool muted = false;
    };

    static bool Begin(IAudioSessionControl* session, Held& h);
    bool Take(Held& h, const Device& d, RunningProcesses& processes);
    void ReadSessions();
    void ListenToMute(Device& d);
    void ReadMutes();
    void Follow(Held& h, double at, float heard, bool running);
    static void ReadValues(Held& h);
    static void ReadPeak(Held& h);
    static void Identify(Session& s, RunningProcesses& processes);
    void LetGo(Held& h);

    std::shared_ptr<Signal> signal_;
    ComPtr<IMMDeviceEnumerator> devices_;
    ComPtr<Listener> listener_;
    std::vector<Device> open_;
    std::vector<Held> held_;
    bool incomplete_ = false;
    uint32_t numbers_ = 0;
    bool metering_ = false;
    double lastRead_ = 0;
    Levels levels_;             // not delivered yet
    std::vector<Level> found_;  // what a follower has just found
};

void Mixer::Open(bool listen) {
    Close();
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&devices_)))) {
        incomplete_ = true;
        return;
    }
    if (listen) {
        // Everywhere below, listening starts before reading, so that no change falls in between.
        listener_ = Microsoft::WRL::Make<Listener>(signal_);
        devices_->RegisterEndpointNotificationCallback(listener_.Get());
    }
    ComPtr<IMMDeviceCollection> active;
    UINT count = 0;
    if (FAILED(devices_->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &active)) || FAILED(active->GetCount(&count)))
        incomplete_ = true;
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        Device d;
        LPWSTR id = nullptr;
        if (FAILED(active->Item(i, &device)) || FAILED(device->GetId(&id))) continue;
        d.id = TakeString(id);
        const HRESULT hr = device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr,
                                            reinterpret_cast<void**>(d.manager.GetAddressOf()));
        if (FAILED(hr)) {
            incomplete_ = true;
            continue;
        }
        d.device = device;
        if (listener_) d.manager->RegisterSessionNotification(listener_.Get());
        if (metering_) ListenToMute(d);
        open_.push_back(std::move(d));
    }
    ReadSessions();
}

void Mixer::Close() {
    for (Held& h : held_) LetGo(h);
    held_.clear();
    if (listener_) {
        for (Device& d : open_) {
            d.manager->UnregisterSessionNotification(listener_.Get());
            if (d.volume) d.volume->UnregisterControlChangeNotify(listener_.Get());
        }
        devices_->UnregisterEndpointNotificationCallback(listener_.Get());
    }
    open_.clear();
    listener_.Reset();
    devices_.Reset();
    incomplete_ = false;
}

void Mixer::LetGo(Held& h) {
    if (h.follower.Audible()) Follow(h, MeterClock(), 0, false);
    if (listener_) h.control->UnregisterAudioSessionNotification(listener_.Get());
}

void Mixer::ReadAgain(unsigned stale) {
    // A device that went and came back has the same id but none of what we hold of it still works, so
    // a change of devices starts from nothing. It is rare.
    if (stale & kDevices) Open(Listening());
    else if (stale & kSessions) ReadSessions();
    else if (stale & kValues)
        for (Held& h : held_) ReadValues(h);
    if (stale & kMutes) ReadMutes();
}

// What tells a session from the others. False for one that has ended.
bool Mixer::Begin(IAudioSessionControl* session, Held& h) {
    AudioSessionState state = AudioSessionStateInactive;
    LPWSTR id = nullptr;
    if (FAILED(session->QueryInterface(IID_PPV_ARGS(&h.control))) || FAILED(h.control->GetState(&state)) ||
        state == AudioSessionStateExpired || FAILED(h.control->GetSessionInstanceIdentifier(&id)))
        return false;
    h.info.instance = TakeString(id);
    return true;
}

// The rest, for one we did not know. False if it is none of our business.
bool Mixer::Take(Held& h, const Device& d, RunningProcesses& processes) {
    LPWSTR id = nullptr;
    h.info.device = d.id;
    h.info.system = h.control->IsSystemSoundsSession() == S_OK;
    // A session shared by several processes answers with a success code of its own and one of them.
    if (!h.info.system && (FAILED(h.control->GetProcessId(&h.info.pid)) || !h.info.pid)) return false;
    // While we record what a device plays, Windows has a session of ours on it whose meter shows everything the
    // device plays: we would look like the program that is always the loudest. And muting it, as Solo would,
    // silences the recording.
    if (h.info.pid == GetCurrentProcessId()) return false;
    if (SUCCEEDED(h.control->GetSessionIdentifier(&id))) h.info.identifier = TakeString(id);
    if (FAILED(h.control.As(&h.volume))) return false;
    h.control.As(&h.meter);
    if (!h.info.system) {
        // A program that only plays one short sound can be gone before we get to look at its process.
        const std::optional<Process> p = processes.Find(h.info.pid);
        h.info.path = p ? p->path : ExecutableIn(h.info.identifier);
    }
    if (!g_onlyUnder.empty() && _wcsnicmp(h.info.path.c_str(), g_onlyUnder.c_str(), g_onlyUnder.size()) != 0) return false;
    h.number = ++numbers_;
    if (listener_) h.control->RegisterAudioSessionNotification(listener_.Get());
    return true;
}

void Mixer::ReadSessions() {
    std::vector<Held> before;
    before.swap(held_);
    RunningProcesses processes;
    for (Device& d : open_) {
        // A manager that lists its sessions while we hold some of them from before loses some 0.7 KB for each of those, for
        // good (Windows 11 26300): with 45 sessions and programs that start and stop playing every second, 100 MB an
        // hour. So each lists them once, and the next time it is another one.
        ComPtr<IAudioSessionManager2> manager;
        if (!std::exchange(d.listed, true)) manager = d.manager;
        else d.device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**>(manager.GetAddressOf()));
        ComPtr<IAudioSessionEnumerator> sessions;
        int count = 0;
        // Reading the count is also what makes Windows start reporting new sessions.
        if (!manager || FAILED(manager->GetSessionEnumerator(&sessions)) || FAILED(sessions->GetCount(&count))) {
            incomplete_ = true;
            continue;
        }
        for (int i = 0; i < count; ++i) {
            ComPtr<IAudioSessionControl> control;
            Held h;
            if (FAILED(sessions->GetSession(i, &control)) || !Begin(control.Get(), h)) continue;

            // Keep the object we have of a session we know: it is the one the listener hangs on.
            const auto known = std::find_if(before.begin(), before.end(), [&](const Held& b) {
                AudioSessionState now = AudioSessionStateExpired;
                return b.control && b.info.instance == h.info.instance && SUCCEEDED(b.control->GetState(&now)) &&
                       now != AudioSessionStateExpired;
            });
            if (known != before.end()) {
                h = std::move(*known);
                before.erase(known);
            } else if (!Take(h, d, processes)) {
                continue;
            } else if (manager != d.manager) {
                h.manager = manager;
            }
            h.deviceMuted = d.muted;
            // Again for the ones we know: a window may have opened since and changed whose helper it is.
            Identify(h.info, processes);
            ReadValues(h);
            ReadPeak(h);
            held_.push_back(std::move(h));
        }
    }
    for (Held& h : before) LetGo(h);
}

void Mixer::Identify(Session& s, RunningProcesses& processes) {
    if (s.system) {
        s.program = L"system";
        s.name = Tr(Str::SystemSounds);
        return;
    }
    if (const std::optional<Process> p = processes.Find(s.pid)) s.path = p->path;
    s.helperOf = HelperOf(processes, s.pid);
    s.owner = OwnerOf(processes, s.pid);
    const std::optional<Process> owner = processes.Find(s.owner);
    s.ownerPath = owner ? owner->path : s.path;
    s.program = s.ownerPath.empty() ? Fmt(L"pid:%u", s.owner) : Lower(s.ownerPath);
    s.name = s.ownerPath.empty() ? Tr(Str::ProcessNumber, s.owner) : FriendlyName(s.ownerPath);
}

void Mixer::ReadValues(Held& h) {
    AudioSessionState state = AudioSessionStateInactive;
    BOOL muted = FALSE;
    if (SUCCEEDED(h.control->GetState(&state))) h.info.active = state == AudioSessionStateActive;
    if (SUCCEEDED(h.volume->GetMute(&muted))) h.info.muted = muted != FALSE;
    h.volume->GetMasterVolume(&h.info.volume);
}

void Mixer::ReadPeak(Held& h) {
    h.info.peak = 0;
    if (h.info.active && h.meter) h.meter->GetPeakValue(&h.info.peak);
}

void Mixer::ReadPeaks() {
    for (Held& h : held_) ReadPeak(h);
}

void Mixer::Apply(const std::vector<Change>& changes) {
    for (const Change& c : changes) {
        const auto it = std::find_if(held_.begin(), held_.end(), [&](const Held& h) { return h.info.instance == c.instance; });
        if (it == held_.end()) continue;
        const HRESULT hr = ChangeSession(*it->volume.Get(), c, it->info.name, !g_onlyUnder.empty());
        if (FAILED(hr))
            Log(L"could not change the sound of %ls (pid %u): 0x%08X", it->info.name.c_str(), it->info.pid,
                static_cast<unsigned>(hr));
        ReadValues(*it);
    }
}

void Mixer::Meter(bool on) {
    if (on == metering_) return;
    metering_ = on;
    signal_->KeepAnnounced(on);
    if (on) {
        for (Device& d : open_) ListenToMute(d);
        for (Held& h : held_)
            for (const Device& d : open_)
                if (h.info.device == d.id) h.deviceMuted = d.muted;
        return;
    }
    for (Device& d : open_) {
        if (d.volume && listener_) d.volume->UnregisterControlChangeNotify(listener_.Get());
        d.volume.Reset();
        d.muted = false;
    }
    for (Held& h : held_) {
        h.deviceMuted = false;
        h.follower = {};
        h.source.reset();
    }
    levels_.clear();
}

void Mixer::ListenToMute(Device& d) {
    BOOL muted = FALSE;
    if (!listener_ || FAILED(d.device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
                                                reinterpret_cast<void**>(d.volume.ReleaseAndGetAddressOf()))))
        return;
    d.volume->RegisterControlChangeNotify(listener_.Get());
    d.muted = SUCCEEDED(d.volume->GetMute(&muted)) && muted;
}

void Mixer::ReadMutes() {
    for (Device& d : open_) {
        BOOL muted = FALSE;
        d.muted = d.volume && SUCCEEDED(d.volume->GetMute(&muted)) && muted;
        for (Held& h : held_)
            if (h.info.device == d.id) h.deviceMuted = d.muted;
    }
}

void Mixer::TakeAnnounced() {
    if (!metering_) return;
    RunningProcesses processes;
    for (const ComPtr<IAudioSessionControl>& session : signal_->TakeAnnounced()) {
        Held h;
        if (!Begin(session.Get(), h)) continue;
        if (std::any_of(held_.begin(), held_.end(), [&](const Held& k) { return k.info.instance == h.info.instance; })) continue;
        // Nobody says which device it is on, but its name begins with the device's.
        const auto d = std::find_if(open_.begin(), open_.end(),
                                    [&](const Device& o) { return h.info.instance.rfind(o.id + L"|", 0) == 0; });
        if (d == open_.end() || !Take(h, *d, processes)) continue;
        h.deviceMuted = d->muted;
        Identify(h.info, processes);
        ReadValues(h);
        held_.push_back(std::move(h));
    }
}

void Mixer::ReadMeters(bool all) {
    if (!metering_) return;
    for (Held& h : held_) {
        const bool can = h.CanBeHeard();
        if (!h.follower.Audible() && !(can && (all || h.info.active))) continue;
        float peak = 0;
        if (can) h.meter->GetPeakValue(&peak);
        const float heard = peak * h.info.volume;
        bool running = can && h.info.active;
        // What we know of its state may be old by a moment. Ask where that makes a difference.
        if (can && (heard >= kAudible ? !h.info.active : h.follower.Audible())) {
            AudioSessionState state = AudioSessionStateExpired;
            running = SUCCEEDED(h.control->GetState(&state)) && state == AudioSessionStateActive;
        }
        Follow(h, MeterClock(), heard, running);
    }
    lastRead_ = MeterClock();
}

void Mixer::Follow(Held& h, double at, float heard, bool running) {
    found_.clear();
    h.follower.Read(at, heard, running, found_);
    if (found_.empty()) return;
    if (!h.source || h.source->program != h.info.program)
        h.source = std::make_shared<Source>(Source{h.info.program, h.info.name, h.info.ownerPath, h.info.system});
    auto track = std::find_if(levels_.begin(), levels_.end(),
                              [&](const Track& t) { return t.session == h.number && t.source == h.source; });
    if (track == levels_.end()) track = levels_.insert(track, Track{h.number, h.source, {}});
    track->levels.insert(track->levels.end(), found_.begin(), found_.end());
}

bool Mixer::Playing() const {
    return metering_ && std::any_of(held_.begin(), held_.end(), [](const Held& h) {
               return h.follower.Audible() || (h.info.active && h.CanBeHeard());
           });
}

std::vector<Session> Mixer::Sessions() const {
    std::vector<Session> out;
    out.reserve(held_.size());
    for (const Held& h : held_) out.push_back(h.info);
    return out;
}

bool SameButForPeaks(const std::vector<Session>& a, const std::vector<Session>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const Session& x, const Session& y) {
        return x.instance == y.instance && x.active == y.active && x.muted == y.muted && x.volume == y.volume &&
               x.program == y.program && x.pid == y.pid && x.owner == y.owner && x.helperOf == y.helperOf;
    });
}

// ---------------------------------------------------------------- the thread

struct Subscriber {
    Sessions::Handler handler;
    bool live = true;   // UI thread: cleared when the subscription is destroyed
    bool fresh = true;  // under the lock: has not had its first list
};

struct LevelSubscriber {
    std::function<void(const Levels&)> handler;
    bool live = true;  // as above
};

struct Job {
    std::vector<Change> changes;
    uint64_t ticket = 0;  // for a job that changes something
    HWND front = nullptr;
    Sessions::Handler done;                       // on the UI thread
    std::shared_ptr<std::promise<Listing>> wait;  // or for someone who is waiting
};

// What the UI thread and the sessions' thread share.
struct Shared {
    std::shared_ptr<Signal> signal = std::make_shared<Signal>();
    std::mutex lock;
    // Under the lock:
    std::vector<Job> jobs;
    std::vector<std::shared_ptr<Subscriber>> subscribers;
    std::vector<std::shared_ptr<LevelSubscriber>> levelSubscribers;
    bool running = false;
    bool closing = false;
    HANDLE thread = nullptr;  // the latest one
    // Only for the sessions' thread, of which there is one at a time; kept here because it ends and
    // starts again while the tickets go on counting.
    uint64_t applied = 0;
};

void PostToUi(Sessions::Handler handler, std::shared_ptr<const Listing> listing) {
    ui_thread::Post([handler = std::move(handler), listing = std::move(listing)] { handler(*listing); });
}

// Waits until `wake` is set, or for `ms`. While there are meters worth reading it reads them and delivers what
// they show. Returns whether it was woken.
bool WaitMetering(Mixer& mixer, HANDLE wake, DWORD ms, const std::vector<std::shared_ptr<LevelSubscriber>>& subscribers) {
    const ULONGLONG end = GetTickCount64() + ms;
    for (;;) {
        const bool playing = mixer.Playing();
        const double now = MeterClock();
        if (mixer.HasLevels() && (!playing || now - mixer.FirstLevel() >= kDeliverMs)) {
            const auto levels = std::make_shared<const Levels>(mixer.TakeLevels());
            for (const auto& s : subscribers)
                ui_thread::Post([s, levels] { if (s->live) s->handler(*levels); });
        }
        DWORD wait = INFINITE;
        if (ms != INFINITE) {
            const ULONGLONG ticks = GetTickCount64();
            if (ticks >= end) return false;
            wait = static_cast<DWORD>(end - ticks);
        }
        if (playing) wait = std::min(wait, static_cast<DWORD>(std::clamp(mixer.LastRead() + kMeterMs - now, 0.0, kMeterMs)));
        if (WaitForSingleObject(wake, wait) != WAIT_TIMEOUT) return true;
        if (playing) mixer.ReadMeters(false);
    }
}

// Runs until there is nothing left to do and nobody subscribed, then lets go of everything and ends.
void Work(Shared& shared) {
    Mixer mixer(shared.signal);
    std::vector<Session> reported;  // what the subscribers know
    int retries = 0;
    for (;;) {
        std::vector<Job> jobs;
        std::vector<std::shared_ptr<Subscriber>> subscribers;
        std::vector<std::shared_ptr<LevelSubscriber>> levelSubscribers;
        bool fresh = false;
        {
            std::lock_guard<std::mutex> hold(shared.lock);
            if (!shared.closing) jobs.swap(shared.jobs);
            if (!shared.closing) subscribers = shared.subscribers;
            if (!shared.closing) levelSubscribers = shared.levelSubscribers;
            for (const auto& s : subscribers) {
                fresh |= s->fresh;
                s->fresh = false;
            }
            if (jobs.empty() && subscribers.empty() && levelSubscribers.empty() && !mixer.IsOpen()) {
                shared.running = false;
                return;
            }
        }
        const bool listen = !subscribers.empty() || !levelSubscribers.empty();
        mixer.Meter(!levelSubscribers.empty());
        if (!listen && jobs.empty()) {
            if (mixer.Listening() || WaitForSingleObject(shared.signal->wake, kLingerMs) == WAIT_TIMEOUT) mixer.Close();
            continue;  // and look once more before ending
        }

        unsigned stale = shared.signal->stale.exchange(0);
        // Nobody tells us what changed since the last job. A change finds its session all the same.
        if (!listen && std::any_of(jobs.begin(), jobs.end(), [](const Job& j) { return !j.ticket || j.wait; })) stale |= kSessions;
        const bool open = !mixer.IsOpen() || listen != mixer.Listening();
        if (!open && (stale & kSessions)) {
            // Before going through all the sessions, which takes a while: a short sound may be over by then,
            // and the program that made it gone.
            mixer.TakeAnnounced();
            mixer.ReadMeters(true);
        }
        if (open) mixer.Open(listen);
        else if (stale) mixer.ReadAgain(stale);
        if (open || stale) mixer.ReadMeters(false);

        bool changed = fresh;
        const auto list = [&](HWND front) {
            auto l = std::make_shared<Listing>();
            l->sessions = mixer.Sessions();
            RetellNames(l->sessions);
            l->programs = GroupByProgram(l->sessions);
            l->applied = shared.applied;
            if (front) l->front = ProgramOfWindow(front);
            return l;
        };
        for (Job& job : jobs) {
            if (job.ticket) {
                mixer.Apply(job.changes);
                shared.applied = job.ticket;
                changed = true;
            }
            mixer.ReadPeaks();
            auto l = list(job.front);
            if (job.wait) job.wait->set_value(*l);
            if (job.done) PostToUi(std::move(job.done), std::move(l));
        }
        if (!listen) continue;

        if (!subscribers.empty() && (changed || open || stale)) {
            const auto now = list(nullptr);
            if (changed || !SameButForPeaks(reported, now->sessions)) {
                reported = now->sessions;
                for (const auto& s : subscribers)
                    PostToUi([s](const Listing& l) { if (s->live) s->handler(l); }, now);
            }
        }
        const bool retry = mixer.Incomplete() && retries < kRetries;
        if (!mixer.Incomplete()) retries = 0;
        if (!WaitMetering(mixer, shared.signal->wake, retry ? kRetryMs : INFINITE, levelSubscribers)) {
            ++retries;
            shared.signal->stale.fetch_or(kDevices);
        }
    }
}

DWORD WINAPI ThreadMain(void* param) {
    const std::unique_ptr<std::shared_ptr<Shared>> shared(static_cast<std::shared_ptr<Shared>*>(param));
    SetThreadDescription(GetCurrentThread(), L"Mixbar sessions");
    // Somebody has pressed a key and is waiting, often with a game taking every processor.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    // Windows reports new sessions only to a multithreaded apartment.
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Work(**shared);
    if (SUCCEEDED(com)) CoUninitialize();
    return 0;
}

// Call with the lock held.
void EnsureRunning(const std::shared_ptr<Shared>& shared) {
    if (shared->running) {
        SetEvent(shared->signal->wake);
        return;
    }
    auto* param = new std::shared_ptr<Shared>(shared);
    const HANDLE thread = CreateThread(nullptr, 0, ThreadMain, param, 0, nullptr);
    if (!thread) {
        delete param;
        return;
    }
    if (shared->thread) CloseHandle(shared->thread);
    shared->thread = thread;
    shared->running = true;
}

class Watch : public Subscription {
public:
    Watch(std::shared_ptr<Shared> shared, std::shared_ptr<Subscriber> subscriber)
        : shared_(std::move(shared)), subscriber_(std::move(subscriber)) {}
    ~Watch() override {
        subscriber_->live = false;
        std::lock_guard<std::mutex> hold(shared_->lock);
        auto& all = shared_->subscribers;
        all.erase(std::remove(all.begin(), all.end(), subscriber_), all.end());
        SetEvent(shared_->signal->wake);
    }

private:
    std::shared_ptr<Shared> shared_;
    std::shared_ptr<Subscriber> subscriber_;
};

class LevelWatch : public Subscription {
public:
    LevelWatch(std::shared_ptr<Shared> shared, std::shared_ptr<LevelSubscriber> subscriber)
        : shared_(std::move(shared)), subscriber_(std::move(subscriber)) {}
    ~LevelWatch() override {
        subscriber_->live = false;
        std::lock_guard<std::mutex> hold(shared_->lock);
        auto& all = shared_->levelSubscribers;
        all.erase(std::remove(all.begin(), all.end(), subscriber_), all.end());
        SetEvent(shared_->signal->wake);
    }

private:
    std::shared_ptr<Shared> shared_;
    std::shared_ptr<LevelSubscriber> subscriber_;
};

// A wait in the system's thread pool: no thread of ours stands by for it.
class ProcessEnd : public Subscription {
public:
    ProcessEnd(DWORD pid, std::function<void()> ended) : ended_(std::make_shared<std::function<void()>>(std::move(ended))) {
        process_ = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (!process_) {
            if (GetLastError() == ERROR_INVALID_PARAMETER) Report();  // there is no such process any more
            else Log(L"cannot tell when process %u ends (%u)", pid, GetLastError());
            return;
        }
        wait_ = CreateThreadpoolWait([](PTP_CALLBACK_INSTANCE, void* self, PTP_WAIT, TP_WAIT_RESULT) {
            static_cast<ProcessEnd*>(self)->Report();
        }, this, nullptr);
        if (wait_) SetThreadpoolWait(wait_, process_, nullptr);
    }
    ~ProcessEnd() override {
        if (wait_) {
            SetThreadpoolWait(wait_, nullptr, nullptr);
            WaitForThreadpoolWaitCallbacks(wait_, TRUE);
            CloseThreadpoolWait(wait_);
        }
        if (process_) CloseHandle(process_);
    }

private:
    void Report() {
        ui_thread::Post([weak = std::weak_ptr<std::function<void()>>(ended_)] {
            if (const auto ended = weak.lock()) (*ended)();
        });
    }
    std::shared_ptr<std::function<void()>> ended_;
    HANDLE process_ = nullptr;
    PTP_WAIT wait_ = nullptr;
};

class CoreAudioSessions : public Sessions {
public:
    ~CoreAudioSessions() override {
        HANDLE thread = nullptr;
        {
            std::lock_guard<std::mutex> hold(shared_->lock);
            shared_->closing = true;
            shared_->jobs.clear();
            thread = shared_->thread;
            shared_->thread = nullptr;
            SetEvent(shared_->signal->wake);
        }
        if (!thread) return;
        WaitForSingleObject(thread, 2000);
        CloseHandle(thread);
    }

    void Read(HWND front, Handler done) override {
        Job job;
        job.front = front;
        job.done = std::move(done);
        Add(std::move(job));
    }

    uint64_t Apply(std::vector<Change> changes, Handler done) override {
        Job job;
        job.changes = std::move(changes);
        job.ticket = ++tickets_;
        job.done = std::move(done);
        Add(std::move(job));
        return tickets_;
    }

    std::optional<Listing> ApplyAndWait(std::vector<Change> changes, DWORD ms) override {
        Job job;
        job.changes = std::move(changes);
        job.ticket = ++tickets_;
        job.wait = std::make_shared<std::promise<Listing>>();
        std::future<Listing> result = job.wait->get_future();
        Add(std::move(job));
        if (result.wait_for(std::chrono::milliseconds(ms)) != std::future_status::ready) return std::nullopt;
        return result.get();
    }

    std::unique_ptr<Subscription> Subscribe(Handler changed) override {
        auto subscriber = std::make_shared<Subscriber>();
        subscriber->handler = std::move(changed);
        {
            std::lock_guard<std::mutex> hold(shared_->lock);
            shared_->subscribers.push_back(subscriber);
            EnsureRunning(shared_);
        }
        return std::make_unique<Watch>(shared_, std::move(subscriber));
    }

    std::unique_ptr<Subscription> SubscribeLevels(std::function<void(const Levels&)> heard) override {
        auto subscriber = std::make_shared<LevelSubscriber>();
        subscriber->handler = std::move(heard);
        {
            std::lock_guard<std::mutex> hold(shared_->lock);
            shared_->levelSubscribers.push_back(subscriber);
            EnsureRunning(shared_);
        }
        return std::make_unique<LevelWatch>(shared_, std::move(subscriber));
    }

    std::unique_ptr<Subscription> WhenProcessEnds(DWORD pid, std::function<void()> ended) override {
        return std::make_unique<ProcessEnd>(pid, std::move(ended));
    }

private:
    void Add(Job job) {
        std::lock_guard<std::mutex> hold(shared_->lock);
        shared_->jobs.push_back(std::move(job));
        EnsureRunning(shared_);
    }

    std::shared_ptr<Shared> shared_ = std::make_shared<Shared>();
    uint64_t tickets_ = 0;
};

}  // namespace

std::shared_ptr<Sessions> OpenSessions() {
    return std::make_shared<CoreAudioSessions>();
}

HRESULT ChangeSession(ISimpleAudioVolume& session, const Change& change, const std::wstring& name, bool limited) {
    if (!MayChangeProgram(name, limited)) return E_ACCESSDENIED;
    HRESULT hr = S_OK;
    if (change.volume) hr = session.SetMasterVolume(std::clamp(*change.volume, 0.0f, 1.0f), &kEventContext);
    if (change.muted && SUCCEEDED(hr)) hr = session.SetMute(*change.muted, &kEventContext);
    return hr;
}

void LimitSessionsTo(const std::wstring& folder) {
    g_onlyUnder = folder;
    if (!g_onlyUnder.empty() && g_onlyUnder.back() != L'\\') g_onlyUnder += L'\\';
}

}  // namespace mixbar::audio
