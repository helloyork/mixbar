#include "setup/machine.h"

#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <wrl/client.h>

#include <vector>

#include "core/log.h"
#include "core/logon_task.h"

namespace mixbar::setup {

using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kEntryKey[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Mixbar";
constexpr wchar_t kHostClass[] = L"Mixbar.Host";
constexpr DWORD kPatience = 10000;  // ms for a Mixbar to end by itself, after it was asked to

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path))) out = path;
    CoTaskMemFree(path);
    return out;
}

HRESULT LastError() {
    const DWORD e = GetLastError();
    return e ? HRESULT_FROM_WIN32(e) : E_FAIL;
}

bool ReadAll(const std::wstring& path, std::vector<uint8_t>* bytes) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart < (1ll << 30);
    if (ok) {
        bytes->resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        ok = ReadFile(f, bytes->data(), static_cast<DWORD>(bytes->size()), &read, nullptr) && read == bytes->size();
    }
    CloseHandle(f);
    return ok;
}

// The mixbar.exe this program carries.
bool Carried(std::vector<uint8_t>* bytes) {
    const HMODULE self = GetModuleHandleW(nullptr);
    const HRSRC found = FindResourceW(self, MAKEINTRESOURCEW(kMixbarId), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    const HGLOBAL loaded = found ? LoadResource(self, found) : nullptr;
    const void* data = loaded ? LockResource(loaded) : nullptr;
    if (!data) return false;
    const auto* p = static_cast<const uint8_t*>(data);
    bytes->assign(p, p + SizeofResource(self, found));
    return !bytes->empty();
}

bool WaitGone(HANDLE process, DWORD ms) { return WaitForSingleObject(process, ms) == WAIT_OBJECT_0; }

std::wstring ImageOf(HANDLE process) {
    wchar_t path[MAX_PATH * 2];
    DWORD n = static_cast<DWORD>(std::size(path));
    return QueryFullProcessImageNameW(process, 0, path, &n) ? std::wstring(path, n) : std::wstring();
}

// Asks the Mixbar that owns this host window to end, and waits for it; ends it hard when it does not. False when it
// still runs.
bool EndOne(HWND host) {
    DWORD pid = 0;
    GetWindowThreadProcessId(host, &pid);
    HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    Log(L"setup: ending Mixbar, pid %u %ls", pid, process ? ImageOf(process).c_str() : L"");
    PostMessageW(host, WM_CLOSE, 0, 0);
    bool gone;
    if (process) {
        gone = WaitGone(process, kPatience);
        if (!gone) {
            Log(L"setup: it did not end within %u ms; ending it hard", kPatience);
            TerminateProcess(process, 1);
            gone = WaitGone(process, 5000);
        }
        CloseHandle(process);
    } else {
        // Not ours to open: watch the window instead.
        const ULONGLONG end = GetTickCount64() + kPatience;
        while (IsWindow(host) && GetTickCount64() < end) Sleep(50);
        gone = !IsWindow(host);
    }
    return gone;
}

class Computer : public Machine {
public:
    bool Exists(const std::wstring& path) override { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

    uint64_t SizeOf(const std::wstring& path) override {
        WIN32_FILE_ATTRIBUTE_DATA data;
        if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
        return static_cast<uint64_t>(data.nFileSizeHigh) << 32 | data.nFileSizeLow;
    }

    HRESULT MakeFolder(const std::wstring& path) override {
        if (CreateDirectoryW(path.c_str(), nullptr)) return S_OK;
        if (GetLastError() == ERROR_ALREADY_EXISTS && (GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_DIRECTORY)) return S_OK;
        return LastError();
    }

    HRESULT PutFile(const std::wstring& path, Payload what) override {
        const std::wstring self = logon_task::OwnPath();
        // The uninstaller running from where it would be put: it is that file already.
        if (what == Payload::Setup && logon_task::SamePath(self, path)) return S_OK;
        std::vector<uint8_t> bytes;
        if (!(what == Payload::Mixbar ? Carried(&bytes) : ReadAll(self, &bytes))) return LastError();
        const std::wstring part = path + L".new";
        HANDLE f = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return LastError();
        DWORD wrote = 0;
        const bool written = WriteFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &wrote, nullptr) &&
                             wrote == bytes.size() && FlushFileBuffers(f);
        const HRESULT writeError = written ? S_OK : LastError();
        CloseHandle(f);
        if (!written) {
            DeleteFileW(part.c_str());
            return writeError;
        }
        // A program in another session may still run from it; one more try after ending those.
        for (int attempt = 0; attempt < 2; ++attempt) {
            if (MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return S_OK;
            const DWORD e = GetLastError();
            if (attempt == 0 && (e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION)) EndRunningFrom(path, nullptr);
            else SetLastError(e);
        }
        const HRESULT hr = LastError();
        DeleteFileW(part.c_str());
        return hr;
    }

    HRESULT RemoveFile(const std::wstring& path) override {
        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (DeleteFileW(path.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND)
            return S_OK;
        return LastError();
    }

    HRESULT RemoveFolder(const std::wstring& path) override {
        const DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) return S_OK;
        HRESULT first = S_OK;
        // A link to somewhere else is removed, never followed.
        if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            WIN32_FIND_DATAW item;
            HANDLE find = FindFirstFileW((path + L"\\*").c_str(), &item);
            if (find != INVALID_HANDLE_VALUE) {
                do {
                    const std::wstring name = item.cFileName;
                    if (name == L"." || name == L"..") continue;
                    const std::wstring inner = path + L"\\" + name;
                    const bool folder = (item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    const HRESULT hr = folder ? RemoveFolder(inner) : RemoveFile(inner);
                    if (FAILED(hr) && SUCCEEDED(first)) first = hr;
                } while (FindNextFileW(find, &item));
                FindClose(find);
            }
        }
        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (!RemoveDirectoryW(path.c_str()) && SUCCEEDED(first)) first = LastError();
        return first;
    }

    HRESULT MakeShortcut(const std::wstring& link, const std::wstring& target) override {
        ComPtr<IShellLinkW> shortcut;
        HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shortcut));
        if (FAILED(hr)) return hr;
        const std::wstring folder = target.substr(0, target.find_last_of(L'\\'));
        shortcut->SetPath(target.c_str());
        shortcut->SetWorkingDirectory(folder.c_str());
        shortcut->SetIconLocation(target.c_str(), 0);
        ComPtr<IPersistFile> file;
        hr = shortcut.As(&file);
        if (SUCCEEDED(hr)) hr = file->Save(link.c_str(), TRUE);
        if (SUCCEEDED(hr)) SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, link.c_str(), nullptr);
        return hr;
    }

    std::optional<AppsEntry> ReadEntry() override {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kEntryKey, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
            return std::nullopt;
        AppsEntry entry;
        const auto text = [key](const wchar_t* name) {
            wchar_t value[1024];
            DWORD size = sizeof(value);
            return RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS ? std::wstring(value)
                                                                                                      : std::wstring();
        };
        entry.name = text(L"DisplayName");
        entry.version = text(L"DisplayVersion");
        entry.icon = text(L"DisplayIcon");
        entry.uninstall = text(L"UninstallString");
        entry.folder = text(L"InstallLocation");
        DWORD size = sizeof(entry.sizeKb);
        RegGetValueW(key, nullptr, L"EstimatedSize", RRF_RT_REG_DWORD, nullptr, &entry.sizeKb, &size);
        RegCloseKey(key);
        return entry;
    }

    HRESULT WriteEntry(const AppsEntry& entry) override {
        HKEY key = nullptr;
        LSTATUS s = RegCreateKeyExW(HKEY_LOCAL_MACHINE, kEntryKey, 0, nullptr, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, nullptr, &key, nullptr);
        if (s != ERROR_SUCCESS) return HRESULT_FROM_WIN32(s);
        const auto text = [&](const wchar_t* name, const std::wstring& value) {
            if (s == ERROR_SUCCESS)
                s = RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                                   static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
        };
        const auto number = [&](const wchar_t* name, DWORD value) {
            if (s == ERROR_SUCCESS) s = RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
        };
        SYSTEMTIME now;
        GetLocalTime(&now);
        text(L"DisplayName", entry.name);
        text(L"DisplayVersion", entry.version);
        text(L"DisplayIcon", entry.icon);
        text(L"UninstallString", entry.uninstall);
        text(L"InstallLocation", entry.folder);
        text(L"InstallDate", Fmt(L"%04u%02u%02u", now.wYear, now.wMonth, now.wDay));
        number(L"EstimatedSize", entry.sizeKb);
        number(L"NoModify", 1);
        number(L"NoRepair", 1);
        RegCloseKey(key);
        return HRESULT_FROM_WIN32(s);
    }

    HRESULT RemoveEntry() override {
        const LSTATUS s = RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kEntryKey, KEY_WOW64_64KEY, 0);
        return s == ERROR_SUCCESS || s == ERROR_FILE_NOT_FOUND ? S_OK : HRESULT_FROM_WIN32(s);
    }

    bool EndMixbar(const std::wstring& exe, bool* ended) override {
        *ended = false;
        bool ok = true;
        // In this session, as --quit asks: it puts back what it changed (Solo) and saves.
        for (int i = 0; i < 8; ++i) {
            const HWND host = FindWindowW(kHostClass, nullptr);
            if (!host) break;
            *ended = true;
            if (!EndOne(host)) {
                ok = false;
                break;
            }
        }
        // In other sessions nobody can ask it; it puts back what it changed the next time it starts.
        if (!EndRunningFrom(exe, nullptr)) ok = false;
        return ok;
    }

private:
    // Ends every process that runs from this file. False when one could not be ended.
    static bool EndRunningFrom(const std::wstring& exe, bool* ended) {
        const wchar_t* name = exe.c_str() + exe.find_last_of(L'\\') + 1;
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return true;
        bool ok = true;
        PROCESSENTRY32W entry{sizeof(entry)};
        for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
            if (_wcsicmp(entry.szExeFile, name) != 0 || entry.th32ProcessID == GetCurrentProcessId()) continue;
            HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
            if (!process) continue;
            if (logon_task::SamePath(ImageOf(process), exe)) {
                Log(L"setup: ending pid %u, which runs from %ls", entry.th32ProcessID, exe.c_str());
                if (ended) *ended = true;
                TerminateProcess(process, 1);
                if (!WaitGone(process, 5000)) ok = false;
            }
            CloseHandle(process);
        }
        CloseHandle(snapshot);
        return ok;
    }
};

}  // namespace

Places RealPlaces() {
    return {KnownFolder(FOLDERID_ProgramFiles) + L"\\Mixbar", KnownFolder(FOLDERID_CommonPrograms) + L"\\Mixbar.lnk"};
}

std::unique_ptr<Machine> RealMachine() { return std::make_unique<Computer>(); }

}  // namespace mixbar::setup
