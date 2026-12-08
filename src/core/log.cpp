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
HANDLE g_file = INVALID_HANDLE_VALUE;
std::wstring g_dataDir;

std::wstring VFmt(const wchar_t* fmt, va_list ap) {
    wchar_t buf[2048];
    _vsnwprintf_s(buf, _TRUNCATE, fmt, ap);
    return buf;
}

void CloseFile() {
    if (g_file != INVALID_HANDLE_VALUE) CloseHandle(g_file);
    g_file = INVALID_HANDLE_VALUE;
}

// The log stays open between lines: closing a file that was written to makes virus scanners read it, which
// took 5 to 8 ms for each line on the developer's machine, and over 100 when it was busy. Others may read it,
// add to it (a second Mixbar started for a check) or delete it in the meantime.
bool EnsureOpen() {
    // Deleted, or thrown into the recycle bin, which only moves it: start another.
    if (g_file != INVALID_HANDLE_VALUE && GetFileAttributesW(g_path.c_str()) == INVALID_FILE_ATTRIBUTES) CloseFile();
    if (g_file != INVALID_HANDLE_VALUE) return true;
    g_file = CreateFileW(g_path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (g_file == INVALID_HANDLE_VALUE) return false;
    DWORD wrote;
    if (GetLastError() != ERROR_ALREADY_EXISTS) WriteFile(g_file, "\xEF\xBB\xBF", 3, &wrote, nullptr);
    return true;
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

void LogInit(const std::wstring& path, unsigned long long most) {
    std::lock_guard<std::mutex> hold(g_lock);
    CloseFile();
    g_path = path;
    WIN32_FILE_ATTRIBUTE_DATA file;
    if (!path.empty() && GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &file) &&
        (static_cast<unsigned long long>(file.nFileSizeHigh) << 32 | file.nFileSizeLow) > most)
        MoveFileExW(path.c_str(), (path + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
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
    const std::wstring line = stamp + msg + L"\r\n";
    OutputDebugStringW(line.c_str());

    const int wide = static_cast<int>(line.size());
    std::string utf8(static_cast<size_t>(wide) * 3, '\0');
    utf8.resize(WideCharToMultiByte(CP_UTF8, 0, line.c_str(), wide, utf8.data(), static_cast<int>(utf8.size()), nullptr, nullptr));

    std::lock_guard<std::mutex> hold(g_lock);
    if (g_path.empty() || !EnsureOpen()) return;
    // In one piece and without a buffer of ours: readers see whole lines at once, and a crash loses none.
    DWORD wrote;
    if (!WriteFile(g_file, utf8.data(), static_cast<DWORD>(utf8.size()), &wrote, nullptr)) CloseFile();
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
