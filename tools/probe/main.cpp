// Runs Mixbar's device and media engines from the command line, so that they can be checked against a
// real Windows without Mixbar itself. Prints UTF-8.
//
//   probe outputs                        the playback devices, in the order the wheel goes through them
//   probe outputs watch <seconds>        the list, and again each time it changes
//   probe outputs reapply                makes each default device the default once more: changes nothing
//   probe outputs switch <id> [<roles>]  makes the device the default. CHANGES where sound comes out. <roles>
//                                        as printed, "console+multimedia"; all three without it
//   probe volume watch <seconds>         the master volume, and again each time somebody changes it
//   probe media [watch <seconds>]        the players Windows knows, once or each time they change
//   probe media send <command> [<ms>]    play_pause, play, pause, next, previous, seek
//   probe media name <id>                what a player with that application user model id is called
//   probe outputs|media cycle <n>        follows them n times over; threads, handles and memory
//
// For media: --only <prefix> hides every player whose id does not begin with it, and send refuses to
// run without it, so that it cannot reach the players of whoever owns the computer. --player <id> names
// the one to send to, --choose <id> chooses it as the settings would, --covers also reads the covers.

#include <windows.h>
#include <objbase.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "audio/devices.h"
#include "audio/master_volume.h"
#include "core/log.h"
#include "core/ui_thread.h"
#include "media/app_name.h"
#include "media/players.h"

using namespace mixbar;

namespace {

std::vector<std::wstring> g_args;

const std::wstring& Arg(size_t i) {
    static const std::wstring none;
    return i < g_args.size() ? g_args[i] : none;
}

std::wstring Option(const wchar_t* name) {
    for (size_t i = 0; i + 1 < g_args.size(); ++i)
        if (g_args[i] == name) return g_args[i + 1];
    return {};
}

bool Flag(const wchar_t* name) {
    for (const std::wstring& a : g_args)
        if (a == name) return true;
    return false;
}

void Print(const std::wstring& line) {
    std::string utf8(line.size() * 3 + 1, '\0');
    const int n = WideCharToMultiByte(CP_UTF8, 0, line.c_str(), static_cast<int>(line.size()), utf8.data(),
                                      static_cast<int>(utf8.size()), nullptr, nullptr);
    utf8.resize(n);
    std::printf("%s\n", utf8.c_str());
    std::fflush(stdout);
}

double Now() {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) * 1000.0 / static_cast<double>(f.QuadPart);
}

// Runs the message loop until `done` or for `ms`. Returns whether `done` came true.
template <typename F>
bool PumpUntil(double ms, F done) {
    const double end = Now() + ms;
    for (;;) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        if (done()) return true;
        const double left = end - Now();
        if (left <= 0) return false;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(left) + 1, QS_ALLINPUT);
    }
}

void PumpFor(const std::wstring& seconds) {
    PumpUntil(_wtof(seconds.c_str()) * 1000, [] { return false; });
}

// ---- what it costs ----

struct Usage {
    int threads = 0;
    DWORD handles = 0;
    double megabytes = 0;
    int modules = 0;
    bool mediaLoaded = false;
};

Usage Measure() {
    Usage u;
    const DWORD pid = GetCurrentProcessId();
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 t{sizeof(t)};
    for (BOOL more = Thread32First(all, &t); more; more = Thread32Next(all, &t)) u.threads += t.th32OwnerProcessID == pid;
    CloseHandle(all);
    GetProcessHandleCount(GetCurrentProcess(), &u.handles);
    PROCESS_MEMORY_COUNTERS_EX m{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof(m));
    u.megabytes = static_cast<double>(m.PrivateUsage) / (1024 * 1024);
    HMODULE modules[1024];
    DWORD bytes = 0;
    if (EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &bytes)) u.modules = bytes / sizeof(HMODULE);
    u.mediaLoaded = GetModuleHandleW(L"Windows.Media.MediaControl.dll") != nullptr;
    return u;
}

void PrintUsage(const wchar_t* when) {
    const Usage u = Measure();
    Print(Fmt(L"%-28ls %2d threads  %4u handles  %6.2f MB private  %3d modules  media runtime %ls", when, u.threads,
              u.handles, u.megabytes, u.modules, u.mediaLoaded ? L"loaded" : L"not loaded"));
}

// Subscribes, waits for the first answer, unsubscribes, n times over, as a wheel that opens and closes does.
// `subscribe` takes what to call with the answer and returns what keeps the subscription.
template <typename F>
int Cycle(int n, F subscribe) {
    const auto never = [] { return false; };
    PrintUsage(L"before the first use");
    std::vector<double> took, calls;
    for (int i = 0; i < n; ++i) {
        bool told = false;
        const double start = Now();
        auto subscription = subscribe([&] { told = true; });
        const double subscribed = Now();
        PumpUntil(5000, [&] { return told; });
        took.push_back(Now() - start);
        if (i == 0) PrintUsage(L"subscribed for the first time");
        if (i == n / 2) PrintUsage(L"subscribed, half way");
        const double ending = Now();
        subscription = {};
        calls.push_back(subscribed - start + Now() - ending);
        PumpUntil(30, never);  // long enough for what is in the background to end, so that each time is a fresh start
    }
    const double first = took.front(), firstCalls = calls.front();
    std::sort(took.begin(), took.end());
    std::sort(calls.begin(), calls.end());
    Print(Fmt(L"first answer after: first %.1f ms, median %.1f ms, worst %.1f ms", first, took[n / 2], took.back()));
    Print(Fmt(L"spent in subscribing and unsubscribing: first %.3f ms, median %.3f ms, worst %.3f ms", firstCalls, calls[n / 2],
              calls.back()));
    int at = 0;
    for (int s : {0, 10, 60, 120}) {
        PumpUntil((s - at) * 1000.0, never);
        at = s;
        PrintUsage(Fmt(L"%d s after the last", s).c_str());
    }
    return 0;
}

// ---- outputs ----

constexpr std::pair<audio::Role, const wchar_t*> kRoles[] = {
    {audio::kConsole, L"console"}, {audio::kMultimedia, L"multimedia"}, {audio::kCommunications, L"communications"}};

std::wstring Roles(unsigned roles) {
    std::wstring s;
    for (const auto& [bit, name] : kRoles)
        if (roles & bit) s += (s.empty() ? L"" : L"+") + std::wstring(name);
    return s.empty() ? L"-" : s;
}

unsigned ParseRoles(const std::wstring& text) {
    unsigned roles = 0;
    for (const auto& [bit, name] : kRoles)
        if (text.find(name) != std::wstring::npos) roles |= bit;
    return roles ? roles : audio::kAllRoles;
}

void PrintOutputs(const audio::OutputList& list) {
    static const wchar_t* const kForms[] = {L"speakers", L"headphones", L"headset", L"display", L"digital", L"other"};
    Print(Fmt(L"%zu outputs", list.size()));
    for (const audio::OutputDevice& d : list)
        Print(audio::FullName(d) + L" | short: " + audio::OutputName(d, list) + L" | " + kForms[static_cast<int>(d.form)] +
              L" | default for: " + Roles(d.roles) + L" | " + d.id);
}

int Report(const wchar_t* what, const audio::OutputDevice& d, unsigned wanted, const audio::SwitchResult& r) {
    const bool ok = (r.roles & wanted) == wanted;
    Print(Fmt(L"%ls %ls for %ls: 0x%08X; read back: default for %ls: %ls", what, audio::FullName(d).c_str(),
              Roles(wanted).c_str(), static_cast<unsigned>(r.error), Roles(r.roles).c_str(), ok ? L"ok" : L"FAILED"));
    return ok ? 0 : 1;
}

int Outputs() {
    if (Arg(1) == L"watch") {
        const audio::OutputWatch watch([](const audio::OutputList& list) { PrintOutputs(list); });
        PumpFor(Arg(2));
        return 0;
    }
    if (Arg(1) == L"cycle")
        return Cycle((std::max)(_wtoi(Arg(2).c_str()), 1), [](std::function<void()> told) {
            return std::make_unique<audio::OutputWatch>([told](const audio::OutputList&) { told(); });
        });
    const audio::OutputList list = audio::ListOutputs();
    if (Arg(1) == L"reapply") {
        int rc = 0;
        for (const audio::OutputDevice& d : list)
            if (d.roles) rc |= Report(L"reapplied", d, d.roles, audio::SetDefaultOutput(d.id, d.roles));
        return rc | (audio::ListOutputs() == list ? 0 : 2);
    }
    if (Arg(1) == L"switch") {
        // An id that is not in the list is tried all the same: what comes of it is part of the check.
        audio::OutputDevice device;
        device.name = L"(not listed)";
        device.id = Arg(2);
        for (const audio::OutputDevice& d : list)
            if (d.id == device.id) device = d;
        if (device.id.empty()) return 2;
        const unsigned roles = ParseRoles(Arg(3));
        return Report(L"switched to", device, roles, audio::SetDefaultOutput(device.id, roles));
    }
    PrintOutputs(list);
    return 0;
}

int Volume() {
    audio::MasterVolume volume;
    const double start = Now();
    volume.Watch([&] {
        Print(Fmt(L"%8.1f ms  %ls %d%%%ls", Now() - start, volume.DeviceName().c_str(), volume.Percent(),
                  volume.Muted() ? L" muted" : L""));
    });
    PumpFor(Arg(2));
    return 0;
}

// ---- media ----

void PrintPlayers(const media::Players& players, const media::State& state) {
    static const wchar_t* const kPlayback[] = {L"stopped", L"paused", L"playing", L"changing"};
    const media::Player* target = media::Target(state, players.Chosen());
    Print(Fmt(L"%zu players", state.players.size()));
    for (const media::Player& p : state.players) {
        std::wstring can;
        for (const auto& [yes, name] : {std::pair{p.can.play, L"play"}, {p.can.pause, L"pause"}, {p.can.toggle, L"toggle"},
                                        {p.can.next, L"next"}, {p.can.previous, L"previous"}, {p.can.seek, L"seek"}})
            if (yes) can += (can.empty() ? L"" : L",") + std::wstring(name);
        unsigned sum = 0;
        if (p.cover)
            for (uint8_t b : *p.cover) sum = sum * 31 + b;
        static const wchar_t* const kWill[] = {L"nothing", L"play", L"pause"};
        Print(Fmt(L"%ls%ls#%d | name: %ls | title: %ls | artist: %ls | album: %ls | cover: %zu bytes %08x | %ls | %ls of %ls"
                  L" | can: %ls | play/pause would: %ls",
                  &p == target ? L"* " : L"  ", p.ref.id.c_str(), p.ref.nth, p.name.c_str(), p.title.c_str(),
                  p.artist.c_str(), p.album.c_str(), p.cover ? p.cover->size() : 0, sum,
                  kPlayback[static_cast<int>(p.playback)],
                  media::FormatTime(media::PositionAt(p, media::Clock::now())).c_str(),
                  media::FormatTime(p.duration).c_str(), can.c_str(), kWill[static_cast<int>(media::PlayPauseFor(&p))]));
    }
}

int Send(media::Players& players) {
    static const std::pair<const wchar_t*, media::Command> kCommands[] = {
        {L"play_pause", media::Command::PlayPause}, {L"play", media::Command::Play},
        {L"pause", media::Command::Pause},          {L"next", media::Command::Next},
        {L"previous", media::Command::Previous},    {L"seek", media::Command::Seek}};
    static const wchar_t* const kOutcomes[] = {L"done", L"no player", L"not possible", L"refused"};
    if (Option(L"--only").empty()) {
        Print(L"send needs --only <prefix>: without it, it could reach players that are not part of the check");
        return 2;
    }
    for (const auto& [name, command] : kCommands) {
        if (Arg(2) != name) continue;
        bool ended = false;
        int rc = 1;
        const double start = Now();
        const auto done = [&](const media::Outcome& o) {
            Print(Fmt(L"%ls: %ls (%ls) after %.1f ms", Arg(2).c_str(), kOutcomes[static_cast<int>(o.kind)],
                      o.player.c_str(), Now() - start));
            rc = o.kind == media::Outcome::Kind::Done ? 0 : 1;
            ended = true;
        };
        const media::Milliseconds position(_wtoi64(Arg(3).c_str()));
        if (const std::wstring id = Option(L"--player"); !id.empty()) players.SendTo({id, 0}, command, done, position);
        else players.Send(command, done, position);
        if (!PumpUntil(10000, [&] { return ended; })) Print(L"no answer in 10 s");
        return rc;
    }
    Print(L"unknown command");
    return 2;
}

int Media() {
    if (Arg(1) == L"name") {
        Print(media::AppName(Arg(2)));
        return 0;
    }
    const std::wstring only = Option(L"--only");
    media::Players players([only](const std::wstring& id) { return id.compare(0, only.size(), only) == 0; });
    players.Choose(Option(L"--choose"));
    if (Arg(1) == L"send") return Send(players);
    if (Arg(1) == L"cycle")
        return Cycle((std::max)(_wtoi(Arg(2).c_str()), 1), [&](std::function<void()> told) {
            return players.Subscribe(media::Detail::Basic, [told](const media::State&) { told(); });
        });
    const bool watch = Arg(1) == L"watch";
    const double start = Now();
    bool told = false;
    const auto subscription =
        players.Subscribe(Flag(L"--covers") ? media::Detail::Covers : media::Detail::Basic, [&](const media::State& state) {
            Print(Fmt(L"[%.1f ms]", Now() - start));
            PrintPlayers(players, state);
            told = true;
        });
    if (watch) PumpFor(Arg(2));
    else PumpUntil(5000, [&] { return told; });
    return told ? 0 : 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    g_args.assign(argv + 1, argv + argc);
    SetConsoleOutputCP(CP_UTF8);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ui_thread::Init();
    int rc = 2;
    if (Arg(0) == L"outputs") rc = Outputs();
    else if (Arg(0) == L"volume") rc = Volume();
    else if (Arg(0) == L"media") rc = Media();
    else Print(L"probe outputs|volume|media ...: see the top of tools/probe/main.cpp");
    ui_thread::Shutdown();
    CoUninitialize();
    return rc;
}
