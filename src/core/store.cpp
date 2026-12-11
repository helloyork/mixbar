#include "core/store.h"

#include <windows.h>

#include <mutex>
#include <optional>
#include <utility>

#include "core/log.h"
#include "core/ui_thread.h"

namespace mixbar {

namespace {

// How long SaveSoon waits for more changes.
constexpr int kSoonMs = 150;

// Replacing the file fails for as long as somebody has it open, and virus scanners look at each file that was
// written. They are done in a moment.
constexpr int kTries = 6;
constexpr DWORD kBetweenTriesMs = 20;

constexpr int kMostAside = 99;

// On failure GetLastError says why.
bool ReadAll(const std::wstring& path, std::string* out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, 0, nullptr);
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
    const DWORD error = ok ? ERROR_DISK_FULL : GetLastError();
    CloseHandle(f);
    if (ok && wrote == data.size()) return true;
    SetLastError(error);
    return false;
}

bool Replace(const std::wstring& from, const std::wstring& to) {
    for (int i = 1;; ++i) {
        if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        const DWORD error = GetLastError();
        if (i == kTries || (error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION)) return false;
        Sleep(kBetweenTriesMs);
    }
}

}  // namespace

// The file, shared between the UI thread and the thread pool's timer.
struct Store::Writer {
    std::wstring path;
    bool unreadable = false;  // there is a file we never saw the contents of

    std::mutex file;      // whoever writes holds it, so that writes come one after the other
    std::string written;  // what the file holds, if nobody else has changed it; under `file`
    bool told = false;    // that changes were lost; under `file`
    std::shared_ptr<std::function<void(unsigned long)>> lost;

    std::mutex waiting;               // held for a moment only: SaveSoon must not wait for the disk
    std::optional<std::string> next;  // what the timer is to write; under `waiting`
    bool coming = false;              // the timer has yet to look at it; under `waiting`
    PTP_TIMER timer = nullptr;

    // With `file` held. What the file holds is not from here: it is kept under another name, one that is free. As a
    // copy, so that there is a file under its own name at every moment.
    bool PutAside() {
        for (int i = 1; i <= kMostAside; ++i) {
            const std::wstring aside = path + L".bak" + (i > 1 ? std::to_wstring(i) : L"");
            if (CopyFileW(path.c_str(), aside.c_str(), TRUE)) {
                Log(L"%ls holds what Mixbar has not written; kept as %ls", path.c_str(), aside.c_str());
                return true;
            }
            if (const DWORD error = GetLastError(); error != ERROR_ALREADY_EXISTS && error != ERROR_FILE_EXISTS) return false;
        }
        return false;
    }

    // With `file` held. On failure GetLastError says why.
    bool Write(const std::string& text) {
        if (unreadable || path.empty()) {
            SetLastError(ERROR_ACCESS_DENIED);
            return false;
        }
        if (text == written) return true;
        const std::wstring temp = path + L".tmp";
        std::string there;
        // The new file is complete before the other one goes.
        if (!WriteAll(temp, text) || (ReadAll(path, &there) && there != written && !PutAside()) || !Replace(temp, path)) {
            const DWORD error = GetLastError();
            Log(L"could not write %ls (%u)", path.c_str(), error);
            DeleteFileW(temp.c_str());
            SetLastError(error);
            return false;
        }
        written = text;
        told = false;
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
        const DWORD error = GetLastError();
        if (lost && !std::exchange(told, true))
            ui_thread::Post([weak = std::weak_ptr(lost), error] {
                if (const auto call = weak.lock()) (*call)(error);
            });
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

bool Store::Load(const std::wstring& path, unsigned patience) {
    Finish();
    Writer& w = *writer_;
    w.path = path;
    root_ = json::Value::Object();
    w.written.clear();
    std::string text;
    w.unreadable = false;
    found_ = Trouble::None;
    brokenLine_ = 0;
    for (unsigned waited = 0; !ReadAll(path, &text); waited += kBetweenTriesMs) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return true;
        if ((error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION) && waited < patience) {
            Sleep(kBetweenTriesMs);
            continue;
        }
        w.unreadable = true;
        found_ = Trouble::Locked;
        Log(L"could not read %ls (%u); changes will not be saved", path.c_str(), error);
        return false;
    }
    json::Failure failure;
    auto v = json::Parse(text, &failure);
    if (v && v->IsObject()) {
        root_ = std::move(*v);
        w.written = std::move(text);
        return true;
    }
    // `written` stays empty, so the file is put aside before another takes its place.
    if (v) failure = {1, L"it is not an object", {}};
    if (failure.before.IsObject()) root_ = std::move(failure.before);
    found_ = Trouble::Broken;
    brokenLine_ = failure.line;
    Log(L"%ls makes no sense from line %d on (%ls); what comes before that is used", path.c_str(), failure.line, failure.why.c_str());
    return false;
}

void Store::OnLost(std::function<void(unsigned long)> lost) {
    std::lock_guard<std::mutex> hold(writer_->file);
    writer_->lost = std::make_shared<std::function<void(unsigned long)>>(std::move(lost));
}

json::Value& Store::Section(std::wstring_view name) {
    json::Value& v = root_.At(name);
    if (!v.IsObject()) v = json::Value::Object();
    return v;
}

void Store::Set(std::wstring_view name, json::Value value) {
    root_.Set(name, std::move(value));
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
