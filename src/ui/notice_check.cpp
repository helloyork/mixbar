#include "ui/notice_check.h"

#include <windows.h>

#include <psapi.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "core/log.h"
#include "ui/device.h"

namespace mixbar::ui {

namespace {

double Milliseconds() {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return c.QuadPart * 1000.0 / f.QuadPart;
}

double CpuMilliseconds() {
    FILETIME created, ended, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user);
    const auto ms = [](const FILETIME& t) { return ((static_cast<ULONGLONG>(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 1e4; };
    return ms(kernel) + ms(user);
}

// How many cycles a running thread counts in a millisecond. The most of a few tries: another thread may
// get in between.
double CyclesPerMillisecond() {
    double most = 0;
    for (int i = 0; i < 5; ++i) {
        ULONG64 from = 0, to = 0;
        QueryThreadCycleTime(GetCurrentThread(), &from);
        const double start = Milliseconds();
        double now = start;
        while (now - start < 2) now = Milliseconds();
        QueryThreadCycleTime(GetCurrentThread(), &to);
        most = std::max(most, (to - from) / (now - start));
    }
    return most;
}

void LogHeld(const wchar_t* when) {
    PROCESS_MEMORY_COUNTERS_EX m{};
    m.cb = sizeof(m);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof(m));
    DWORD handles = 0;
    GetProcessHandleCount(GetCurrentProcess(), &handles);
    Log(L"check: %ls: private %.2f MB, %u handles, %u GDI, %u USER", when, m.PrivateUsage / 1048576.0, handles,
        GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS), GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS));
}

void LogTimes(const wchar_t* what, std::vector<double>& ms) {
    if (ms.empty()) return;
    std::sort(ms.begin(), ms.end());
    Log(L"check: %ls: %zu times, median %.2f ms, 95%% %.2f ms, worst %.2f ms", what, ms.size(), ms[ms.size() / 2],
        ms[ms.size() * 95 / 100], ms.back());
}

struct Check {
    NoticeCard* card = nullptr;
    int count = 0, shown = 0;
    double first = 0, lost = 0;  // how long Show took, in milliseconds
    std::vector<double> again, replaced;
    struct Slow {
        int number;
        double ms;
        ULONG64 cycles;  // of this thread
    };
    std::vector<Slow> slow;  // the later ones that took more than 5 ms
    bool loggedFirst = false;
    double idleCpu = 0;
    enum class Step { Show, Gone, Idle } step = Step::Show;
};
Check g_check;

void CALLBACK Next(HWND, UINT, UINT_PTR id, DWORD);

void In(UINT ms) {
    SetTimer(nullptr, 0, ms, Next);
}

void CALLBACK Next(HWND, UINT, UINT_PTR id, DWORD) {
    KillTimer(nullptr, id);
    Check& c = g_check;
    const bool visible = c.card->Visible();
    if (c.step == Check::Step::Show && c.shown < c.count) {
        // Every tenth waits until the last has gone.
        if (c.shown % 10 == 1 && visible) return In(50);
        if (c.shown == 1 && !std::exchange(c.loggedFirst, true)) {
            LogHeld(L"after the first notice has gone");
            return In(500);  // not right after a line in the log: the next would wait for the last
        }
        if (c.shown == c.count / 2) Device::Get(Renderer::Software)->Lose();
        wchar_t windows[MAX_PATH] = L"";
        GetWindowsDirectoryW(windows, MAX_PATH);
        const wchar_t* const programs[] = {L"\\explorer.exe", L"\\System32\\mmc.exe", L"\\regedit.exe", L""};
        const wchar_t* const names[] = {L"资源管理器", L"Microsoft Management Console", L"名字特别长的一个程序，长到放不下也要好好显示出来", L"没有聚焦的程序"};
        const int i = c.shown % 4;
        const Notice n{names[i], c.shown % 2 ? L"已静音" : L"已取消静音", *programs[i] ? windows + std::wstring(programs[i]) : L"",
                       static_cast<wchar_t>(c.shown % 2 ? 0xE74F : 0xE767), static_cast<Notice::Tone>(c.shown % 3)};
        ULONG64 ran = 0, ranBefore = 0;
        QueryThreadCycleTime(GetCurrentThread(), &ranBefore);
        const double before = Milliseconds();
        c.card->Show(n);
        const double took = Milliseconds() - before;
        QueryThreadCycleTime(GetCurrentThread(), &ran);
        if (c.shown == 0) c.first = took;
        else if (c.shown == c.count / 2) c.lost = took;
        else (visible ? c.replaced : c.again).push_back(took);
        if (c.shown > 0 && took > 5) c.slow.push_back({c.shown + 1, took, ran - ranBefore});
        ++c.shown;
        return In(30);
    }
    if (c.step == Check::Step::Show) {
        Log(L"check: the first Show: %.2f ms; with the device lost: %.2f ms", c.first, c.lost);
        LogTimes(L"Show in place of another", c.replaced);
        LogTimes(L"Show after the last has gone", c.again);
        // On a busy machine the thread mostly waits: for a processor, or in Commit for the software renderer.
        const double perMs = CyclesPerMillisecond();
        for (const Check::Slow& s : c.slow)
            Log(L"check: number %d took %.2f ms; the thread ran for %.2f ms of it", s.number, s.ms, s.cycles / perMs);
        c.step = Check::Step::Gone;
    }
    if (c.step == Check::Step::Gone) {
        if (visible) return In(100);
        LogHeld(L"after the last notice has gone");
        c.step = Check::Step::Idle;
        c.idleCpu = -1;
        return In(1000);
    }
    if (c.idleCpu < 0) {
        c.idleCpu = CpuMilliseconds();
        return In(10000);
    }
    Log(L"check: CPU time in 10 s without a notice: %.1f ms", CpuMilliseconds() - c.idleCpu);
    LogHeld(L"at the end");
    Log(L"check: done");
}

}  // namespace

void StartNoticeCheck(NoticeCard& card, int count) {
    g_check = {};
    g_check.card = &card;
    g_check.count = count;
    LogHeld(L"before the first notice");
    In(1000);
}

}  // namespace mixbar::ui
