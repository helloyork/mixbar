#include "core/store.h"

#include <windows.h>

#include "core/log.h"

namespace mixbar {

namespace {

// On failure GetLastError says why.
bool ReadAll(const std::wstring& path, std::string* out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    GetFileSizeEx(f, &size);
    out->resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    const BOOL ok = ReadFile(f, out->data(), static_cast<DWORD>(out->size()), &read, nullptr);
    const DWORD error = ok ? ERROR_READ_FAULT : GetLastError();
    CloseHandle(f);
    if (ok && read == out->size()) return true;
    SetLastError(error);
    return false;
}

bool WriteAll(const std::wstring& path, const std::string& data) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    const BOOL ok = WriteFile(f, data.data(), static_cast<DWORD>(data.size()), &wrote, nullptr) && FlushFileBuffers(f);
    CloseHandle(f);
    return ok && wrote == data.size();
}

}  // namespace

bool Store::Load(const std::wstring& path) {
    path_ = path;
    root_ = json::Value::Object();
    written_.clear();
    std::string text;
    unreadable_ = false;
    if (!ReadAll(path, &text)) {
        const DWORD error = GetLastError();
        unreadable_ = error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND;
        if (unreadable_) Log(L"could not read %ls (%u); changes will not be saved", path.c_str(), error);
        return !unreadable_;
    }
    std::wstring error;
    auto v = json::Parse(text, &error);
    if (v && v->IsObject()) {
        root_ = std::move(*v);
        written_ = std::move(text);
        return true;
    }
    Log(L"%ls cannot be used (%ls); kept as .bad", path.c_str(), v ? L"it is not an object" : error.c_str());
    MoveFileExW(path.c_str(), (path + L".bad").c_str(), MOVEFILE_REPLACE_EXISTING);
    return false;
}

json::Value& Store::Section(std::wstring_view name) {
    json::Value& v = root_.At(name);
    if (!v.IsObject()) v = json::Value::Object();
    return v;
}

bool Store::Save() {
    if (unreadable_) return false;
    const std::string text = json::Dump(root_);
    if (text == written_) return true;
    const std::wstring temp = path_ + L".tmp";
    if (!WriteAll(temp, text) || !MoveFileExW(temp.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        Log(L"could not write %ls (%u)", path_.c_str(), GetLastError());
        DeleteFileW(temp.c_str());
        return false;
    }
    written_ = text;
    return true;
}

}  // namespace mixbar
