// sessions: what plays on this computer, and how fast Mixbar is with it.
//
// Only reads:
//   sessions                     every session with its volume and mute, read without any of Mixbar's code
//   sessions --programs          the same, as Mixbar groups it
//   sessions --watch <seconds>   the same again each time something changes
//   sessions --cycles <n>        subscribes and unsubscribes n times; what that costs in handles and memory
//   sessions --describe <n>      how long the sectors take to answer, n times
//   sessions --recording <seconds>  takes the sound of the default output, as Mixbar does when it records, and throws
//                                it away. Windows then has a session of this very process; Mixbar must not.
//
// Changes the sound, and only that of programs inside the folder given with --under:
//   sessions --under <folder> --set <pid> mute|unmute|<volume>     as if by hand in the volume mixer
//   sessions --under <folder> --run <n> <window>                   how long muting the program of this
//                                                                  window and its Solo take, n times each

#include <windows.h>

#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <wrl/client.h>

#include <fcntl.h>
#include <io.h>

#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "audio/sessions.h"
#include "core/log.h"
#include "core/ui_thread.h"
#include "features/mute.h"
#include "features/solo.h"

using Microsoft::WRL::ComPtr;
using namespace mixbar;

namespace {

double Ms() {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return t.QuadPart * 1000.0 / f.QuadPart;
}

double g_longestMs = 0;  // the longest a message took: how long the UI thread was not there for anything else

// Runs the message loop until `done` or for `ms`.
template <typename F>
bool PumpUntil(F&& done, DWORD ms) {
    const ULONGLONG end = GetTickCount64() + ms;
    while (!done()) {
        const ULONGLONG now = GetTickCount64();
        if (now >= end) return false;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(end - now), QS_ALLINPUT);
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            const double t = Ms();
            DispatchMessageW(&msg);
            g_longestMs = std::max(g_longestMs, Ms() - t);
        }
    }
    return true;
}

std::wstring PathOf(DWORD pid) {
    wchar_t path[1024] = L"";
    DWORD n = ARRAYSIZE(path);
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        if (!QueryFullProcessImageNameW(p, 0, path, &n)) path[0] = 0;
        CloseHandle(p);
    }
    return path;
}

int PrintRaw() {
    ComPtr<IMMDeviceEnumerator> all;
    ComPtr<IMMDeviceCollection> devices;
    UINT count = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&all))) ||
        FAILED(all->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices)) || FAILED(devices->GetCount(&count)))
        return 1;
    for (UINT d = 0; d < count; ++d) {
        ComPtr<IMMDevice> device;
        ComPtr<IAudioSessionManager2> manager;
        ComPtr<IAudioSessionEnumerator> sessions;
        int n = 0;
        LPWSTR id = nullptr;
        if (FAILED(devices->Item(d, &device)) || FAILED(device->GetId(&id))) continue;
        const std::wstring shortId = std::wstring(id).substr(std::wstring(id).find_last_of(L'{') + 1, 8);
        CoTaskMemFree(id);
        if (FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**>(manager.GetAddressOf()))) ||
            FAILED(manager->GetSessionEnumerator(&sessions)) || FAILED(sessions->GetCount(&n)))
            continue;
        for (int i = 0; i < n; ++i) {
            ComPtr<IAudioSessionControl> control;
            ComPtr<IAudioSessionControl2> control2;
            ComPtr<ISimpleAudioVolume> volume;
            ComPtr<IAudioMeterInformation> meter;
            if (FAILED(sessions->GetSession(i, &control)) || FAILED(control.As(&control2)) || FAILED(control.As(&volume)) || FAILED(control.As(&meter)))
                continue;
            AudioSessionState state = AudioSessionStateInactive;
            DWORD pid = 0;
            BOOL muted = FALSE;
            float level = 0, peak = 0;
            control->GetState(&state);
            if (state == AudioSessionStateExpired) continue;
            control2->GetProcessId(&pid);
            volume->GetMute(&muted);
            volume->GetMasterVolume(&level);
            meter->GetPeakValue(&peak);
            const bool system = control2->IsSystemSoundsSession() == S_OK;
            wprintf(L"%ls  pid %-6u  %-5ls  volume %.3f  %-7ls  peak %.6f  %ls\n", shortId.c_str(), pid, muted ? L"MUTED" : L"-", level,
                    state == AudioSessionStateActive ? L"playing" : L"-", peak, system ? L"(system sounds)" : PathOf(pid).c_str());
        }
    }
    return 0;
}

void Print(const audio::Listing& l) {
    for (const audio::Program& p : l.programs) {
        wprintf(L"%-32ls pid %-6u  %-5ls  volume %.3f  %-7ls  peak %.6f  %ls\n", p.name.c_str(), p.pid, p.muted ? L"MUTED" : L"-", p.volume,
                p.active ? L"playing" : L"-", p.peak, p.path.c_str());
        for (size_t i : p.sessions) {
            const audio::Session& s = l.sessions[i];
            std::wstring helper;
            for (DWORD h : s.helperOf) helper += L" " + std::to_wstring(h);
            wprintf(L"    %.8ls  pid %-6u  %-5ls  %.3f%ls%ls\n", s.device.substr(s.device.find_last_of(L'{') + 1).c_str(), s.pid,
                    s.muted ? L"MUTED" : L"-", s.volume, helper.empty() ? L"" : L"  works for", helper.c_str());
        }
    }
    wprintf(L"%zu programs, %zu sessions\n", l.programs.size(), l.sessions.size());
    fflush(stdout);
}

struct Usage {
    DWORD handles = 0, threads = 0;
    SIZE_T privateBytes = 0;
};

Usage Now() {
    Usage u;
    GetProcessHandleCount(GetCurrentProcess(), &u.handles);
    PROCESS_MEMORY_COUNTERS_EX m{sizeof(m)};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof(m));
    u.privateBytes = m.PrivateUsage;

    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 t{sizeof(t)};
    for (BOOL ok = Thread32First(snap, &t); ok; ok = Thread32Next(snap, &t)) u.threads += t.th32OwnerProcessID == GetCurrentProcessId();
    CloseHandle(snap);
    return u;
}

void PrintUsage(const wchar_t* when) {
    const Usage u = Now();
    wprintf(L"%-22ls handles %4u  threads %3u  private %7.2f MB\n", when, u.handles, u.threads, u.privateBytes / 1048576.0);
    fflush(stdout);
}

// Does nothing for a while, and says what this process used the processor for meanwhile. In cycles: the
// clock behind GetProcessTimes ticks every 15.6 ms and misses anything shorter.
void Idle(const wchar_t* how, DWORD ms) {
    ULONG64 before = 0, after = 0;
    QueryProcessCycleTime(GetCurrentProcess(), &before);
    PumpUntil([] { return false; }, ms);
    QueryProcessCycleTime(GetCurrentProcess(), &after);
    wprintf(L"%ls for %u s: %.3f million cycles\n", how, ms / 1000, (after - before) / 1e6);
}

int Cycles(int n) {
    const auto sessions = audio::OpenSessions();
    PrintUsage(L"before");
    for (int i = 1; i <= n; ++i) {
        bool told = false;
        auto watch = sessions->Subscribe([&](const audio::Listing&) { told = true; });
        if (!PumpUntil([&] { return told; }, 5000)) {
            wprintf(L"no list in cycle %d\n", i);
            return 1;
        }
        watch.reset();
        if (i == 1 || i == n / 10 || i == n / 2 || i == n) PrintUsage((L"after " + std::to_wstring(i)).c_str());
    }
    // And some that end before the first list has come.
    for (int i = 0; i < 100; ++i) sessions->Subscribe([](const audio::Listing&) {}).reset();
    PumpUntil([] { return false; }, 1000);
    PrintUsage(L"after 100 broken off");
    Idle(L"nobody subscribed", 10000);
    PrintUsage(L"afterwards");
    int lists = 0;
    auto watch = sessions->Subscribe([&](const audio::Listing&) { ++lists; });
    PumpUntil([&] { return lists > 0; }, 5000);
    PrintUsage(L"subscribed");
    Idle(L"subscribed", 10000);
    wprintf(L"lists in those 10 s: %d\n", lists - 1);
    PrintUsage(L"afterwards");
    return 0;
}

void PrintTimes(const wchar_t* what, std::vector<double> ms) {
    std::sort(ms.begin(), ms.end());
    wprintf(L"%-44ls median %8.3f ms  worst %8.3f ms  (%zu)\n", what, ms[ms.size() / 2], ms.back(), ms.size());
    fflush(stdout);
}

class CountNotices : public ui::Notices {
public:
    void Show(const ui::Notice& n) override {
        ++count;
        last = n.text;
    }
    int count = 0;
    std::wstring last;
};

class NoShell : public Shell {
public:
    void ToggleOverlay() override {}
    void ShowPanel(const std::wstring&) override {}
    void ToggleWidgets() override {}
    bool WidgetsShown() const override { return true; }
};

struct Features {
    explicit Features(const std::wstring& stateFile) {
        state.Load(stateFile);
        const auto sessions = audio::OpenSessions();
        RegisterMute(services, actions, sessions);
        RegisterSolo(services, actions, sessions);
    }
    Store settings, state;
    CountNotices notices;
    NoShell shell;
    Services services{settings, state, notices, shell};
    Actions actions;
};

std::wstring StateFile() {
    wchar_t dir[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    return std::wstring(dir) + L"mixbar-sessions-" + std::to_wstring(GetCurrentProcessId()) + L".json";
}

// The window of the foreground is only read: whether its program is muted, and what Solo shows.
int Describe(int n) {
    Features f(StateFile());
    const HWND window = GetForegroundWindow() ? GetForegroundWindow() : GetDesktopWindow();
    for (const wchar_t* id : {L"mute.foreground", L"solo"}) {
        std::vector<double> times;
        for (int i = 0; i < n; ++i) {
            SectorAction* a = f.actions.Find(id);
            const double t = Ms();
            a->Describe(window);
            times.push_back(Ms() - t);
            PumpUntil([] { return false; }, 30);
            a->Dismiss();
        }
        PrintTimes((std::wstring(L"Describe ") + id).c_str(), times);
    }
    // The answer that comes after it.
    const auto sessions = audio::OpenSessions();
    std::vector<double> times;
    size_t count = 0;
    for (int i = 0; i < n; ++i) {
        bool told = false;
        const double t = Ms();
        sessions->Read(window, [&](const audio::Listing& l) {
            told = true;
            count = l.sessions.size();
        });
        PumpUntil([&] { return told; }, 5000);
        times.push_back(Ms() - t);
        PumpUntil([] { return false; }, 20);
    }
    wprintf(L"first answer of the process: %.1f ms\n", times[0]);
    PrintTimes((L"the answer, with " + std::to_wstring(count) + L" sessions").c_str(), times);
    return 0;
}

int RunActions(int n, HWND window) {
    const std::wstring file = StateFile();
    LogInit(file + L".log");  // writing the log is part of what it costs
    {
        Features f(file);
        for (const wchar_t* id : {L"mute.foreground", L"solo"}) {
            std::vector<double> call, effect, busy;
            for (int i = 0; i < 2 * n; ++i) {  // on and off, so that it ends as it began
                const int before = f.notices.count;
                g_longestMs = 0;
                const double t = Ms();
                f.actions.Find(id)->Run(window);
                call.push_back(Ms() - t);
                if (!PumpUntil([&] { return f.notices.count > before; }, 5000)) return 1;
                effect.push_back(Ms() - t);
                PumpUntil([] { return false; }, 100);
                busy.push_back(g_longestMs);
            }
            PrintTimes((std::wstring(L"Run ") + id).c_str(), call);
            PrintTimes(L"  until the notice", effect);
            PrintTimes(L"  longest stretch of the UI thread", busy);
            wprintf(L"  last notice: %ls\n", f.notices.last.c_str());
        }
    }
    DeleteFileW(file.c_str());
    DeleteFileW((file + L".log").c_str());
    return 0;
}

// The loudest the sessions of this process on this device are now, as Windows tells it; -1 if there are none.
float OwnPeak(IAudioSessionManager2* manager) {
    ComPtr<IAudioSessionEnumerator> all;
    int n = 0;
    float loudest = -1;
    if (FAILED(manager->GetSessionEnumerator(&all)) || FAILED(all->GetCount(&n))) return loudest;
    for (int i = 0; i < n; ++i) {
        ComPtr<IAudioSessionControl> control;
        ComPtr<IAudioSessionControl2> control2;
        ComPtr<IAudioMeterInformation> meter;
        DWORD pid = 0;
        float peak = 0;
        if (FAILED(all->GetSession(i, &control)) || FAILED(control.As(&control2)) || FAILED(control.As(&meter))) continue;
        control2->GetProcessId(&pid);
        if (pid != GetCurrentProcessId()) continue;
        meter->GetPeakValue(&peak);
        loudest = std::max(loudest, peak);
    }
    return loudest;
}

int Recording(int seconds) {
    ComPtr<IMMDeviceEnumerator> all;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioSessionManager2> manager;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    WAVEFORMATEX* format = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&all))) ||
        FAILED(all->GetDefaultAudioEndpoint(eRender, eConsole, &device)) ||
        FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**>(manager.GetAddressOf()))) ||
        FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**>(client.GetAddressOf()))) ||
        FAILED(client->GetMixFormat(&format)))
        return 1;

    // Watching first, so that the session is announced as well as listed.
    const auto sessions = audio::OpenSessions();
    audio::Listing last;
    std::map<std::wstring, float> heard;  // by path
    const auto watch = sessions->Subscribe([&](const audio::Listing& l) { last = l; });
    const auto levels = sessions->SubscribeLevels([&](const audio::Levels& ls) {
        for (const audio::Track& t : ls) {
            float& loudest = heard[t.source->system ? t.source->name : t.source->path];
            for (const audio::Level& l : t.levels) loudest = std::max(loudest, l.heard);
        }
    });
    PumpUntil([&] { return !last.sessions.empty(); }, 1000);

    const HRESULT hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 2000000, 0, format, nullptr);
    CoTaskMemFree(format);
    if (FAILED(hr) || FAILED(client->GetService(IID_PPV_ARGS(&capture))) || FAILED(client->Start())) return 1;
    float own = -1;
    const ULONGLONG end = GetTickCount64() + seconds * 1000;
    while (GetTickCount64() < end) {
        PumpUntil([] { return false; }, 50);
        BYTE* data = nullptr;
        UINT32 frames = 0;
        DWORD flags = 0;
        while (capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr) == S_OK) capture->ReleaseBuffer(frames);
        own = std::max(own, OwnPeak(manager.Get()));
    }
    const bool listed = std::any_of(last.sessions.begin(), last.sessions.end(), [](const audio::Session& s) { return s.pid == GetCurrentProcessId(); });
    const bool followed = heard.count(PathOf(GetCurrentProcessId())) != 0;
    client->Stop();
    if (own < 0) wprintf(L"Windows has no session of this process (%u): nothing to check\n", GetCurrentProcessId());
    else wprintf(L"Windows has a session of this process (%u), peak %.6f\n", GetCurrentProcessId(), own);
    wprintf(L"Mixbar lists it: %ls\nMixbar hears it: %ls\nMixbar hears:\n", listed ? L"YES, WRONG" : L"no", followed ? L"YES, WRONG" : L"no");
    for (const auto& [who, loudest] : heard) wprintf(L"  %.6f  %ls\n", loudest, who.c_str());
    return own >= 0 && !listed && !followed ? 0 : 1;
}

int Set(DWORD pid, const std::wstring& what) {
    const auto sessions = audio::OpenSessions();
    int changed = -1;
    sessions->Read(nullptr, [&](const audio::Listing& l) {
        std::vector<audio::Change> changes;
        for (const audio::Session& s : l.sessions) {
            if (s.pid != pid) continue;
            audio::Change c{s.instance, {}, {}};
            if (what == L"mute" || what == L"unmute") c.muted = what == L"mute";
            else c.volume = static_cast<float>(_wtof(what.c_str()));
            changes.push_back(c);
        }
        const int n = static_cast<int>(changes.size());
        sessions->Apply(std::move(changes), [&changed, n](const audio::Listing&) { changed = n; });
    });
    PumpUntil([&] { return changed >= 0; }, 5000);
    wprintf(L"%ls: %d sessions of pid %u\n", what.c_str(), changed, pid);
    return changed > 0 ? 0 : 1;
}

int Main(std::vector<std::wstring> args) {
    bool limited = false;
    if (args.size() >= 2 && args[0] == L"--under") {
        audio::LimitSessionsTo(args[1]);
        limited = args[1].size() > 3;  // a whole drive is no limit
        args.erase(args.begin(), args.begin() + 2);
    }
    if (args.empty()) return PrintRaw();
    const int n = args.size() > 1 ? _wtoi(args[1].c_str()) : 0;
    if (args[0] == L"--programs") {
        const auto sessions = audio::OpenSessions();
        bool done = false;
        sessions->Read(nullptr, [&](const audio::Listing& l) {
            Print(l);
            done = true;
        });
        return PumpUntil([&] { return done; }, 5000) ? 0 : 1;
    }
    if (args[0] == L"--watch" && n > 0) {
        const auto sessions = audio::OpenSessions();
        const double start = Ms();
        const auto watch = sessions->Subscribe([&](const audio::Listing& l) {
            wprintf(L"---- %.1f ms\n", Ms() - start);
            Print(l);
        });
        PumpUntil([] { return false; }, n * 1000);
        return 0;
    }
    if (args[0] == L"--cycles" && n > 0) return Cycles(n);
    if (args[0] == L"--describe" && n > 0) return Describe(n);
    if (args[0] == L"--recording" && n > 0) return Recording(n);
    if (args[0] == L"--set" && args.size() == 3 && limited) return Set(n, args[2]);
    if (args[0] == L"--run" && args.size() == 3 && n > 0 && limited)
        return RunActions(n, reinterpret_cast<HWND>(static_cast<ULONG_PTR>(_wcstoui64(args[2].c_str(), nullptr, 0))));
    fwprintf(stderr, L"sessions: see the top of tools\\sessions\\sessions.cpp; --set and --run need --under <folder>\n");
    return 2;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_U8TEXT);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ui_thread::Init();
    const int rc = Main(std::vector<std::wstring>(argv + 1, argv + argc));
    ui_thread::Shutdown();
    CoUninitialize();
    return rc;
}
