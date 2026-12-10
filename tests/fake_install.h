// A computer made up for the installer: files by path, a Start menu entry, the entry in Apps and a Mixbar that may be
// running. Nothing here touches the real one.
#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "fake_task.h"
#include "setup/install.h"

namespace fake {

inline std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) c = towlower(c);
    return s;
}

class Machine : public mixbar::setup::Machine {
public:
    std::map<std::wstring, std::wstring> files;  // lower-case path: what is in it
    std::set<std::wstring> folders;              // lower-case
    std::map<std::wstring, std::wstring> links;  // lower-case link: target
    std::optional<mixbar::setup::AppsEntry> entry;
    bool running = false;    // a Mixbar runs
    bool stubborn = false;   // and will not end
    std::wstring failPut;    // a path that cannot be written
    bool failLink = false, failEntry = false, failFolder = false;
    std::vector<std::wstring> log;  // what was done, in order

    bool Exists(const std::wstring& path) override {
        const std::wstring p = Lower(path);
        return files.count(p) || folders.count(p);
    }
    uint64_t SizeOf(const std::wstring& path) override {
        const auto f = files.find(Lower(path));
        return f == files.end() ? 0 : f->second.size() * 1000;
    }
    HRESULT MakeFolder(const std::wstring& path) override {
        if (failFolder) return E_ACCESSDENIED;
        folders.insert(Lower(path));
        log.push_back(L"folder " + path);
        return S_OK;
    }
    HRESULT PutFile(const std::wstring& path, mixbar::setup::Payload what) override {
        if (!failPut.empty() && Lower(path) == Lower(failPut)) return HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED);
        if (running) return HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION);  // it runs from there
        files[Lower(path)] = what == mixbar::setup::Payload::Mixbar ? L"new mixbar" : L"new setup";
        log.push_back(L"put " + path);
        return S_OK;
    }
    HRESULT RemoveFile(const std::wstring& path) override {
        files.erase(Lower(path));
        links.erase(Lower(path));
        log.push_back(L"remove " + path);
        return S_OK;
    }
    HRESULT RemoveFolder(const std::wstring& path) override {
        const std::wstring p = Lower(path);
        for (auto it = files.begin(); it != files.end();) it = it->first.starts_with(p + L"\\") ? files.erase(it) : ++it;
        for (auto it = folders.begin(); it != folders.end();) it = (*it == p || it->starts_with(p + L"\\")) ? folders.erase(it) : ++it;
        log.push_back(L"remove folder " + path);
        return S_OK;
    }
    HRESULT MakeShortcut(const std::wstring& link, const std::wstring& target) override {
        if (failLink) return E_FAIL;
        links[Lower(link)] = target;
        log.push_back(L"link " + link);
        return S_OK;
    }
    std::optional<mixbar::setup::AppsEntry> ReadEntry() override { return entry; }
    HRESULT WriteEntry(const mixbar::setup::AppsEntry& e) override {
        if (failEntry) return HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED);
        entry = e;
        log.push_back(L"entry");
        return S_OK;
    }
    HRESULT RemoveEntry() override {
        entry.reset();
        log.push_back(L"remove entry");
        return S_OK;
    }
    bool EndMixbar(const std::wstring&, bool* ended) override {
        *ended = running;
        if (running && stubborn) return false;
        if (running) log.push_back(L"end mixbar");
        running = false;
        return true;
    }
};

}  // namespace fake
