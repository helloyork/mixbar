#include "media/app_name.h"

#include <windows.h>
#include <tlhelp32.h>

#include <vector>

#include "core/start.h"

namespace mixbar::media {

namespace {

// The path of a running program by its file name.
std::wstring PathOfRunning(const std::wstring& file) {
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return {};
    std::wstring path;
    PROCESSENTRY32W entry{sizeof(entry)};
    for (BOOL more = Process32FirstW(all, &entry); more && path.empty(); more = Process32NextW(all, &entry)) {
        if (_wcsicmp(entry.szExeFile, file.c_str()) != 0) continue;
        const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process) continue;
        wchar_t buf[MAX_PATH * 4];
        DWORD n = static_cast<DWORD>(std::size(buf));
        if (QueryFullProcessImageNameW(process, 0, buf, &n)) path.assign(buf, n);
        CloseHandle(process);
    }
    CloseHandle(all);
    return path;
}

std::wstring Description(const std::wstring& path) {
    const DWORD size = path.empty() ? 0 : GetFileVersionInfoSizeW(path.c_str(), nullptr);
    if (!size) return {};
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return {};
    struct Translation {
        WORD language, codepage;
    }* translation = nullptr;
    UINT bytes = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&translation), &bytes) ||
        bytes < sizeof(*translation))
        return {};
    wchar_t key[64];
    swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\FileDescription", translation->language, translation->codepage);
    PCWSTR text = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), key, reinterpret_cast<void**>(const_cast<PWSTR*>(&text)), &length) || !length)
        return {};
    return text;
}

}  // namespace

std::wstring AppName(const std::wstring& id) {
    // Start lists programs under the id they gave themselves or, if they came as a package, were given.
    if (std::wstring name = start::NameOf(id); !name.empty()) return name;
    const bool file = id.size() > 4 && _wcsicmp(id.c_str() + id.size() - 4, L".exe") == 0;
    if (!file) return id;
    const size_t slash = id.find_last_of(L'\\');
    if (std::wstring name = Description(slash == std::wstring::npos ? PathOfRunning(id) : id); !name.empty()) return name;
    const size_t start = slash == std::wstring::npos ? 0 : slash + 1;
    return id.substr(start, id.size() - 4 - start);
}

}  // namespace mixbar::media
