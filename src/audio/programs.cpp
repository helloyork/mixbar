#include "audio/programs.h"

#include <cwctype>
#include <mutex>

#include "core/log.h"
#include "core/start.h"
#include "core/tr.h"

namespace mixbar::audio {

namespace {

// Longer than any real chain of helpers; parent ids get reused, so a chain could even be a loop.
constexpr int kMaxGenerations = 16;

std::wstring BaseName(const std::wstring& path) {
    const size_t slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

// "C:\apps\player\" for "C:\apps\player\player.exe"; empty without a folder.
std::wstring Folder(const std::wstring& path) {
    const size_t slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash + 1);
}

bool IsUnder(const std::wstring& path, const std::wstring& folder) {
    return !folder.empty() && path.size() > folder.size() && _wcsnicmp(path.c_str(), folder.c_str(), folder.size()) == 0;
}

bool InWindowsFolder(const std::wstring& path) {
    static const std::wstring windows = [] {
        wchar_t dir[MAX_PATH] = {};
        GetSystemWindowsDirectoryW(dir, MAX_PATH);
        return std::wstring(dir) + L"\\";
    }();
    return IsUnder(path, windows);
}

// Whether `helper`, started by `owner`, is a part of it rather than a program it happened to start.
bool IsPartOf(const std::wstring& helper, const std::wstring& owner) {
    if (helper.empty() || owner.empty()) return false;
    if (SamePath(helper, owner)) return true;
    if (_wcsicmp(BaseName(helper).c_str(), L"msedgewebview2.exe") == 0) return true;
    // Half of Windows lies under the folder of a shell or a service host, so there it means nothing.
    return !InWindowsFolder(owner) && IsUnder(helper, Folder(owner));
}

std::wstring PathOf(HANDLE process) {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = ARRAYSIZE(buf);
    return QueryFullProcessImageNameW(process, 0, buf, &n) ? std::wstring(buf, n) : std::wstring();
}

// The id of the process that started this one. The alternative, a snapshot of every process on the
// machine, takes 15 ms where 600 are running; this takes microseconds.
DWORD ParentOf(HANDLE process) {
    // PROCESS_BASIC_INFORMATION as Microsoft documents it; the SDK's own leaves the last field unnamed.
    struct BasicInformation {
        LONG exitStatus;
        void* peb;
        ULONG_PTR affinity;
        LONG basePriority;
        ULONG_PTR pid, parent;
    } info{};
    using Query = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    static const Query query =
        reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess"));
    if (!query || query(process, 0 /* ProcessBasicInformation */, &info, sizeof(info), nullptr) < 0) return 0;
    return static_cast<DWORD>(info.parent);
}

std::wstring Description(const std::wstring& path) {
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!size) return {};
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return {};
    struct Language {
        WORD language, codePage;
    };
    Language* languages = nullptr;
    UINT bytes = 0;
    std::vector<std::wstring> blocks;
    if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&languages), &bytes))
        for (UINT i = 0; i < bytes / sizeof(Language); ++i)
            blocks.push_back(Fmt(L"%04x%04x", languages[i].language, languages[i].codePage));
    // Files that do not list their languages mostly have an English block.
    blocks.push_back(L"040904b0");
    blocks.push_back(L"040904e4");
    for (const std::wstring& block : blocks) {
        wchar_t* text = nullptr;
        UINT length = 0;
        if (VerQueryValueW(data.data(), (L"\\StringFileInfo\\" + block + L"\\FileDescription").c_str(),
                           reinterpret_cast<void**>(&text), &length) &&
            length > 1) {
            std::wstring name = text;
            while (!name.empty() && std::iswspace(name.back())) name.pop_back();
            return name;
        }
    }
    return {};
}

}  // namespace

bool SamePath(const std::wstring& a, const std::wstring& b) {
    return !a.empty() && _wcsicmp(a.c_str(), b.c_str()) == 0;
}

bool IsExplorer(const std::wstring& path) {
    return _wcsicmp(BaseName(path).c_str(), L"explorer.exe") == 0;
}

std::wstring FriendlyName(const std::wstring& path) {
    static std::mutex lock;
    static std::map<std::wstring, std::wstring> known;
    {
        std::lock_guard<std::mutex> hold(lock);
        if (const auto it = known.find(path); it != known.end()) return it->second;
    }
    std::wstring name = start::NameOf(start::IdOf(path));
    if (name.empty()) name = Description(path);
    if (name.empty()) {
        name = BaseName(path);
        if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0) name.resize(name.size() - 4);
    }
    std::lock_guard<std::mutex> hold(lock);
    return known.emplace(path, std::move(name)).first->second;
}

Target ProgramOfWindow(HWND window) {
    if (!window) return {};
    wchar_t cls[64] = {};
    GetClassNameW(window, cls, ARRAYSIZE(cls));
    for (const wchar_t* shell : {L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"})
        if (!wcscmp(cls, shell)) return {};  // the desktop or the taskbar
    Target t;
    GetWindowThreadProcessId(window, &t.pid);
    if (!wcscmp(cls, L"ApplicationFrameWindow")) {
        // A store app: the frame belongs to ApplicationFrameHost, and the app's own window inside it to
        // the app.
        struct Search {
            DWORD frame, app;
        } search{t.pid, 0};
        EnumChildWindows(
            window,
            [](HWND child, LPARAM lp) -> BOOL {
                auto* s = reinterpret_cast<Search*>(lp);
                DWORD pid = 0;
                GetWindowThreadProcessId(child, &pid);
                if (pid == s->frame) return TRUE;
                s->app = pid;
                return FALSE;
            },
            reinterpret_cast<LPARAM>(&search));
        if (search.app) t.pid = search.app;
    }
    if (!t.pid || t.pid == GetCurrentProcessId()) return {};
    if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, t.pid)) {
        t.path = PathOf(process);
        CloseHandle(process);
    }
    t.name = t.path.empty() ? Tr(Str::ProcessNumber, t.pid) : FriendlyName(t.path);
    return t;
}

std::optional<Process> RunningProcesses::Find(DWORD pid) {
    if (const auto it = known_.find(pid); it != known_.end()) return it->second;
    if (!windowsRead_) {
        windowsRead_ = true;
        EnumWindows(
            [](HWND h, LPARAM lp) -> BOOL {
                if (IsWindowVisible(h) && !GetWindow(h, GW_OWNER)) {
                    DWORD owner = 0;
                    GetWindowThreadProcessId(h, &owner);
                    reinterpret_cast<std::set<DWORD>*>(lp)->insert(owner);
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&windowed_));
    }
    std::optional<Process> found;
    if (HANDLE process = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr) {
        Process p;
        DWORD code = 0;
        FILETIME created{}, exited{}, kernel{}, user{};
        if (GetProcessTimes(process, &created, &exited, &kernel, &user))
            p.start = (static_cast<ULONGLONG>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
        p.parent = ParentOf(process);
        p.path = PathOf(process);
        p.window = windowed_.count(pid) != 0;
        // A process that has ended can still be opened for as long as someone holds a handle to it.
        if (!GetExitCodeProcess(process, &code) || code == STILL_ACTIVE) found = std::move(p);
        CloseHandle(process);
    }
    return known_.emplace(pid, std::move(found)).first->second;
}

std::vector<DWORD> HelperOf(ProcessFacts& processes, DWORD pid) {
    std::vector<DWORD> chain;
    std::optional<Process> p = processes.Find(pid);
    while (p && !p->window && p->parent && static_cast<int>(chain.size()) < kMaxGenerations) {
        const std::optional<Process> parent = processes.Find(p->parent);
        if (!parent || IsExplorer(parent->path)) break;
        if (p->start && parent->start && p->start < parent->start) break;  // the parent is gone and its id was reused
        chain.push_back(p->parent);
        p = parent;
    }
    return chain;
}

DWORD OwnerOf(ProcessFacts& processes, DWORD pid) {
    const std::optional<Process> self = processes.Find(pid);
    if (!self) return pid;
    DWORD owner = pid;
    std::wstring path = self->path;
    for (DWORD starter : HelperOf(processes, pid)) {
        const std::optional<Process> p = processes.Find(starter);
        if (!p || !IsPartOf(path, p->path)) break;
        owner = starter;
        path = p->path;
    }
    return owner;
}

}  // namespace mixbar::audio
