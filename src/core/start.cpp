#include "core/start.h"

#include <appmodel.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <cwctype>
#include <vector>

namespace mixbar::start {

namespace {

using Microsoft::WRL::ComPtr;

// COM for as long as this lives, on a thread that may have it already.
class Com {
public:
    Com() : started_(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {}
    ~Com() {
        if (started_) CoUninitialize();
    }
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;

private:
    bool started_;
};

ComPtr<IShellItem> ItemOf(const std::wstring& id) {
    ComPtr<IShellItem> item;
    // The shell would take an id with a separator in it for a path, and look outside the folder.
    if (id.empty() || id.find_first_of(L"\\/") != std::wstring::npos) return item;
    SHCreateItemFromParsingName((L"shell:AppsFolder\\" + id).c_str(), nullptr, IID_PPV_ARGS(&item));
    return item;
}

}  // namespace

std::wstring PackageOf(const std::wstring& path) {
    // Packages are in a folder of this name on every drive that has any, each in one named after it.
    static constexpr std::wstring_view kPackages = L"\\windowsapps\\";
    std::wstring lower = path;
    for (wchar_t& c : lower) c = static_cast<wchar_t>(std::towlower(c));
    const size_t at = lower.find(kPackages);
    if (at == std::wstring::npos) return {};
    const size_t begin = at + kPackages.size(), end = path.find(L'\\', begin);
    if (end == std::wstring::npos) return {};  // a file next to the packages
    // The same folder in the user's profile has the commands that start packaged programs, in folders by family.
    std::wstring name = path.substr(begin, end - begin);
    int parts = 1;
    for (wchar_t c : name) parts += c == L'_';
    return parts == 5 ? name : std::wstring();  // name_version_architecture_resource_publisher
}

std::wstring IdOf(const std::wstring& path) {
    const std::wstring package = PackageOf(path);
    PACKAGE_INFO_REFERENCE info = nullptr;
    if (package.empty() || OpenPackageInfoByFullName(package.c_str(), 0, &info) != ERROR_SUCCESS) return {};
    std::wstring id;
    UINT32 bytes = 0, count = 0;
    if (GetPackageApplicationIds(info, &bytes, nullptr, &count) == ERROR_INSUFFICIENT_BUFFER) {
        std::vector<PCWSTR> ids(bytes / sizeof(PCWSTR) + 1);
        if (GetPackageApplicationIds(info, &bytes, reinterpret_cast<BYTE*>(ids.data()), &count) == ERROR_SUCCESS && count == 1)
            id = ids[0];
    }
    ClosePackageInfo(info);
    return id;
}

std::wstring NameOf(const std::wstring& id) {
    const Com com;
    const ComPtr<IShellItem> item = ItemOf(id);
    PWSTR name = nullptr;
    std::wstring s;
    if (item && SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) && name) s = name;
    CoTaskMemFree(name);
    return s;
}

HBITMAP PictureOf(const std::wstring& id, int size) {
    const Com com;
    const ComPtr<IShellItem> item = ItemOf(id);
    ComPtr<IShellItemImageFactory> pictures;
    HBITMAP bitmap = nullptr;
    if (!item || FAILED(item.As(&pictures)) || FAILED(pictures->GetImage({size, size}, SIIGBF_ICONONLY, &bitmap))) return nullptr;
    return bitmap;
}

}  // namespace mixbar::start
