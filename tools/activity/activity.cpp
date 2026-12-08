// activity: which programs are heard, and when, as Mixbar sees it. Only reads meters; records no sound.
//
//   activity [--under <folder>] [--busy <ms>] watch <seconds>
//       Prints each sound as it ends, and at the end all of them, in a form for scripts:
//         sound <from> <to> <dBFS> <name>          times in ms of QueryPerformanceCounter
//         loudest <dBFS> <since> steady|- <name>   who is sounding at the end, loudest first
//       --under  only programs inside this folder
//       --busy   keeps the UI thread busy for this long at a time, as slow work in Mixbar would
//   activity cost <seconds>
//       What recording costs when a panel looks ten times a second, and what is left when it is closed.

#include <windows.h>

#include <objbase.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <fcntl.h>
#include <io.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <new>
#include <string>
#include <vector>

#include "audio/activity.h"
#include "core/ui_thread.h"

using namespace mixbar;

namespace {

std::atomic<unsigned long long> g_allocations{0};

}  // namespace

void* operator new(size_t n) {
    ++g_allocations;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }

namespace {

double Db(float level) { return level > 0 ? 20 * std::log10(level) : -999; }

// Runs the message loop for `ms`, calling `then` every `every` ms.
template <typename F>
void Pump(double ms, double every, F&& then) {
    const double end = audio::MeterClock() + ms;
    double next = audio::MeterClock() + every;
    for (double now = audio::MeterClock(); now < end; now = audio::MeterClock()) {
        if (now >= next) {
            then();
            next += every;
            continue;
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(std::ceil(std::min(end, next) - now)), QS_ALLINPUT);
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
}
void Pump(double ms) {
    Pump(ms, ms + 1000, [] {});
}

int Watch(double seconds, double busy) {
    audio::Activity activity(audio::OpenSessions());
    const double start = audio::MeterClock();
    std::map<std::wstring, double> told;  // by program, up to when its sounds were printed
    const auto tell = [&] {
        const audio::ActivitySnapshot now = activity.Look();
        for (const audio::ProgramActivity& p : now.programs)
            for (const audio::Sound& s : p.sounds) {
                // One that could still be joined with the next is not over yet.
                if (s.going || s.from <= told[p.source->program] || now.now - s.to < 600) continue;
                told[p.source->program] = s.from;
                wprintf(L"%8.2f s  %6.0f ms  %6.1f dBFS  %ls\n", (s.from - start) / 1000, s.to - s.from, Db(s.loudest), p.source->name.c_str());
                fflush(stdout);
            }
    };
    const auto user = activity.Record(tell);
    wprintf(L"recording\n");
    fflush(stdout);
    Pump(seconds * 1000, busy > 0 ? busy * 1.1 : 1000, [&] {
        Sleep(static_cast<DWORD>(busy));
        tell();
    });
    const audio::ActivitySnapshot s = activity.Look();
    for (const audio::ProgramActivity& p : s.programs)
        for (const audio::Sound& one : p.sounds)
            wprintf(L"sound %.1f %.1f %.1f %ls\n", one.from, one.to, Db(one.loudest), p.source->name.c_str());
    for (size_t i : s.loudest) {
        const audio::ProgramActivity& p = s.programs[i];
        wprintf(L"loudest %.1f %.1f %ls %ls\n", Db(p.loudness), p.since, p.steady ? L"steady" : L"-", p.source->name.c_str());
    }
    return 0;
}

// The threads of this process that have a name, which ours have.
std::wstring NamedThreads(int* count) {
    std::wstring names;
    *count = 0;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 t{sizeof(t)};
    for (BOOL ok = Thread32First(snap, &t); ok; ok = Thread32Next(snap, &t)) {
        if (t.th32OwnerProcessID != GetCurrentProcessId()) continue;
        ++*count;
        const HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, t.th32ThreadID);
        PWSTR name = nullptr;
        if (thread && SUCCEEDED(GetThreadDescription(thread, &name)) && *name) names += std::wstring(L" [") + name + L"]";
        LocalFree(name);
        if (thread) CloseHandle(thread);
    }
    CloseHandle(snap);
    return names.empty() ? L" -" : names;
}

void PrintUsage(const wchar_t* when) {
    DWORD handles = 0;
    int threads = 0;
    const std::wstring names = NamedThreads(&threads);
    GetProcessHandleCount(GetCurrentProcess(), &handles);
    PROCESS_MEMORY_COUNTERS_EX m{sizeof(m)};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof(m));
    wprintf(L"%-24ls handles %4u  threads %3d  private %6.2f MB  ours:%ls\n", when, handles, threads, m.PrivateUsage / 1048576.0, names.c_str());
    fflush(stdout);
}

// What this process does with the processor in that time. In cycles, because the clock behind
// GetProcessTimes misses whatever is shorter than 15.6 ms.
template <typename F>
void Measure(const wchar_t* what, double seconds, F&& run) {
    ULONG64 before = 0, after = 0;
    const unsigned long long allocations = g_allocations;
    QueryProcessCycleTime(GetCurrentProcess(), &before);
    const double start = audio::MeterClock();
    run();
    const double took = (audio::MeterClock() - start) / 1000;
    QueryProcessCycleTime(GetCurrentProcess(), &after);
    // How many there are to a second: the most that fit into a few milliseconds of doing nothing else.
    double perSecond = 0;
    for (int i = 0; i < 20; ++i) {
        ULONG64 c0 = 0, c1 = 0;
        QueryThreadCycleTime(GetCurrentThread(), &c0);
        const double t = audio::MeterClock();
        while (audio::MeterClock() - t < 2) {}
        const double spun = audio::MeterClock() - t;
        QueryThreadCycleTime(GetCurrentThread(), &c1);
        perSecond = std::max(perSecond, (c1 - c0) / spun * 1000);
    }
    wprintf(L"%ls, %.0f s: %.3f million cycles a second, %.4f%% of one processor; %.1f allocations a second\n", what, seconds,
            (after - before) / 1e6 / took, 100 * (after - before) / took / perSecond, (g_allocations - allocations) / took);
    fflush(stdout);
}

int Cost(double seconds) {
    const auto sessions = audio::OpenSessions();
    audio::Activity activity(sessions);
    size_t all = 0, active = 0;
    bool told = false;
    sessions->Read(nullptr, [&](const audio::Listing& l) {
        told = true;
        all = l.sessions.size();
        active = std::count_if(l.sessions.begin(), l.sessions.end(), [](const audio::Session& s) { return s.active; });
    });
    for (int i = 0; i < 50 && !told; ++i) Pump(100);
    Pump(1000);
    wprintf(L"%zu sessions, %zu with a stream running\n", all, active);
    PrintUsage(L"before");
    Measure(L"before", 10, [] { Pump(10000); });

    int changes = 0;
    auto user = activity.Record([&] { ++changes; });
    Pump(1000);
    PrintUsage(L"recording");
    Measure(L"recording, nobody looks", seconds, [&] { Pump(seconds * 1000); });
    wprintf(L"deliveries of levels so far: %d\n", changes);
    double worst = 0;
    size_t programs = 0;
    Measure(L"recording, ten looks a second", seconds, [&] {
        Pump(seconds * 1000, 100, [&] {
            const double t = audio::MeterClock();
            programs = std::max(programs, activity.Look().programs.size());
            worst = std::max(worst, audio::MeterClock() - t);
        });
    });
    wprintf(L"most programs in a look: %zu; the slowest look: %.3f ms\n", programs, worst);
    PrintUsage(L"recording");
    user.reset();
    Pump(1000);
    PrintUsage(L"closed");
    Measure(L"closed", 10, [] { Pump(10000); });

    for (int i = 0; i < 100; ++i) {
        user = activity.Record();
        Pump(i % 2 ? 60 : 0);  // every other one is gone before it has begun
        user.reset();
    }
    Pump(1000);
    PrintUsage(L"opened 100 more times");
    return 0;
}

int Main(std::vector<std::wstring> args) {
    double busy = 0;
    while (args.size() >= 2 && (args[0] == L"--under" || args[0] == L"--busy")) {
        if (args[0] == L"--under") audio::LimitSessionsTo(args[1]);
        else busy = _wtof(args[1].c_str());
        args.erase(args.begin(), args.begin() + 2);
    }
    const double seconds = args.size() == 2 ? _wtof(args[1].c_str()) : 0;
    if (seconds > 0 && args[0] == L"watch") return Watch(seconds, busy);
    if (seconds > 0 && args[0] == L"cost") return Cost(seconds);
    fwprintf(stderr, L"usage: activity [--under folder] [--busy ms] watch <seconds>\n       activity cost <seconds>\n");
    return 2;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_U8TEXT);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    ui_thread::Init();
    const int rc = Main(std::vector<std::wstring>(argv + 1, argv + argc));
    ui_thread::Shutdown();
    CoUninitialize();
    return rc;
}
