#include "core/measure.h"

#include <windows.h>

#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>

#include "core/log.h"

namespace mixbar::measure {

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

Held Now() {
    Held held;
    PROCESS_MEMORY_COUNTERS_EX m{};
    m.cb = sizeof(m);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof(m));
    held.privateMb = m.PrivateUsage / 1048576.0;
    GetProcessHandleCount(GetCurrentProcess(), &held.handles);
    held.gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    held.user = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return held;
    THREADENTRY32 thread{sizeof(thread)};
    for (BOOL more = Thread32First(snapshot, &thread); more; more = Thread32Next(snapshot, &thread))
        if (thread.th32OwnerProcessID == GetCurrentProcessId()) ++held.threads;
    CloseHandle(snapshot);
    return held;
}

void LogHeld(const wchar_t* when) {
    const Held h = Now();
    Log(L"check: %ls: private %.2f MB, %u handles, %u GDI, %u USER, %u threads", when, h.privateMb, h.handles, h.gdi, h.user, h.threads);
}

void LogTimes(const std::wstring& what, std::vector<double> ms) {
    if (ms.empty()) return;
    std::sort(ms.begin(), ms.end());
    Log(L"check: %ls: %zu times, median %.2f ms, 95%% %.2f ms, worst %.2f ms", what.c_str(), ms.size(), ms[ms.size() / 2],
        ms[ms.size() * 95 / 100], ms.back());
}

}  // namespace mixbar::measure
