#include "core/store.h"

#include <windows.h>

#include <mutex>
#include <optional>
#include <utility>

#include "core/log.h"

namespace mixbar {

namespace {

// How long SaveSoon waits for more changes.
constexpr int kSoonMs = 150;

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

// The file, shared between the UI thread and the thread pool's timer.
struct Store::Writer {
    std::wstring path;
    bool unreadable = false;  // there is a file we never saw the contents of

    std::mutex file;      // whoever writes holds it, so that writes come one after the other
    std::string written;  // what the file holds; under `file`

    std::mutex waiting;               // held for a moment only: SaveSoon must not wait for the disk
    std::optional<std::string> next;  // what the timer is to write; under `waiting`
    bool coming = false;              // the timer has yet to look at it; under `waiting`
    PTP_TIMER timer = nullptr;

    // With `file` held.
    bool Write(const std::string& text) {
        if (unreadable || path.empty()) return false;
        if (text == written) return true;
        const std::wstring temp = path + L".tmp";
        if (!WriteAll(temp, text) ||
            !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            Log(L"could not write %ls (%u)", path.c_str(), GetLastError());
            DeleteFileW(temp.c_str());
            return false;
        }
        written = text;
        return true;
    }

    void WriteNext() {
        std::lock_guard<std::mutex> hold(file);
        std::optional<std::string> text;
        {
            std::lock_guard<std::mutex> take(waiting);
            text.swap(next);
            coming = false;
        }
        if (!text || Write(*text)) return;
        // Once more with Finish, unless something newer has come by then.
        std::lock_guard<std::mutex> again(waiting);
        if (!next) next = std::move(text);
    }

    static void CALLBACK OnTimer(PTP_CALLBACK_INSTANCE instance, void* self, PTP_TIMER) {
        CallbackMayRunLong(instance);
        static_cast<Writer*>(self)->WriteNext();
    }
};

Store::Store() : writer_(std::make_unique<Writer>()) {}

Store::~Store() {
    Finish();
    if (writer_->timer) CloseThreadpoolTimer(writer_->timer);
}

bool Store::Load(const std::wstring& path) {
    Finish();
    Writer& w = *writer_;
    w.path = path;
    root_ = json::Value::Object();
    w.written.clear();
    std::string text;
    w.unreadable = false;
    if (!ReadAll(path, &text)) {
        const DWORD error = GetLastError();
        w.unreadable = error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND;
        if (w.unreadable) Log(L"could not read %ls (%u); changes will not be saved", path.c_str(), error);
        return !w.unreadable;
    }
    std::wstring error;
    auto v = json::Parse(text, &error);
    if (v && v->IsObject()) {
        root_ = std::move(*v);
        w.written = std::move(text);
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
    const std::string text = json::Dump(root_);
    Writer& w = *writer_;
    std::lock_guard<std::mutex> hold(w.file);  // waits for a write that has begun
    {
        std::lock_guard<std::mutex> drop(w.waiting);
        w.next.reset();  // older than `text`
    }
    return w.Write(text);
}

void Store::SaveSoon() {
    Writer& w = *writer_;
    if (w.unreadable || w.path.empty()) return;
    std::string text = json::Dump(root_);
    {
        std::lock_guard<std::mutex> hold(w.waiting);
        w.next = std::move(text);
        // The time runs from the first change: a stream of them does not put the writing off for ever.
        if (std::exchange(w.coming, true)) return;
    }
    if (!w.timer) w.timer = CreateThreadpoolTimer(Writer::OnTimer, &w, nullptr);
    if (!w.timer) return w.WriteNext();
    ULARGE_INTEGER due;
    due.QuadPart = static_cast<ULONGLONG>(-static_cast<LONGLONG>(kSoonMs) * 10000);  // negative: from now
    FILETIME when{due.LowPart, due.HighPart};
    SetThreadpoolTimer(w.timer, &when, 0, 50);
}

void Store::Finish() {
    Writer& w = *writer_;
    if (!w.timer) return;
    SetThreadpoolTimer(w.timer, nullptr, 0, 0);
    WaitForThreadpoolTimerCallbacks(w.timer, TRUE);
    w.WriteNext();
}

}  // namespace mixbar
