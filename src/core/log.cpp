#include "core/log.h"

#include <windows.h>
#include <shlobj.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace mixbar {

namespace {

std::mutex g_lock;
std::wstring g_path;
std::wstring g_dataDir;

std::wstring VFmt(const wchar_t* fmt, va_list ap) {
    wchar_t buf[2048];
    _vsnwprintf_s(buf, _TRUNCATE, fmt, ap);
    return buf;
}

}  // namespace

void SetDataDir(const std::wstring& dir) {
    g_dataDir = dir;
}

std::wstring DataDir() {
    static std::wstring dir = [] {
        std::wstring d = g_dataDir;
        if (!d.empty()) {
            SHCreateDirectoryExW(nullptr, d.c_str(), nullptr);
            return d;
        }
        PWSTR base = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &base))) {
            d = std::wstring(base) + L"\\Mixbar";
            CoTaskMemFree(base);
            CreateDirectoryW(d.c_str(), nullptr);
        }
        return d;
    }();
    return dir;
}

void LogInit(const std::wstring& path) {
    std::lock_guard<std::mutex> hold(g_lock);
    g_path = path;
}

void Log(const wchar_t* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    const std::wstring msg = VFmt(fmt, ap);
    va_end(ap);

    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t stamp[32];
    swprintf_s(stamp, L"%04u-%02u-%02u %02u:%02u:%02u.%03u  ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
               st.wSecond, st.wMilliseconds);
    const std::wstring line = stamp + msg + L"\n";
    OutputDebugStringW(line.c_str());

    std::lock_guard<std::mutex> hold(g_lock);
    if (g_path.empty()) return;
    FILE* f = nullptr;
    if (_wfopen_s(&f, g_path.c_str(), L"a, ccs=UTF-8") != 0 || !f) return;
    fputws(line.c_str(), f);
    fclose(f);
}

std::wstring Fmt(const wchar_t* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::wstring s = VFmt(fmt, ap);
    va_end(ap);
    return s;
}

std::wstring DescribeWindow(void* handle) {
    const HWND h = static_cast<HWND>(handle);
    if (!h) return L"(none)";
    wchar_t cls[128] = {}, title[128] = {}, exe[MAX_PATH] = L"?";
    GetClassNameW(h, cls, 128);
    GetWindowTextW(h, title, 128);
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        DWORD n = MAX_PATH;
        QueryFullProcessImageNameW(p, 0, exe, &n);
        CloseHandle(p);
    }
    return Fmt(L"[%ls \"%ls\" pid %u %ls]", cls, title, pid, exe);
}

}  // namespace mixbar
