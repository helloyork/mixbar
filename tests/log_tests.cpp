#include <windows.h>

#include <string>

#include "check.h"
#include "core/log.h"

using namespace mixbar;

namespace {

std::wstring TempLog() {
    wchar_t dir[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    const std::wstring path = std::wstring(dir) + L"mixbar-log-test.log";
    DeleteFileW(path.c_str());
    return path;
}

HANDLE OpenToRead(const std::wstring& path) {
    return CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
}

std::string Contents(const std::wstring& path) {
    std::string text;
    const HANDLE f = OpenToRead(path);
    if (f == INVALID_HANDLE_VALUE) return text;
    char buffer[4096];
    DWORD n = 0;
    while (ReadFile(f, buffer, sizeof(buffer), &n, nullptr) && n) text.append(buffer, n);
    CloseHandle(f);
    return text;
}

bool Has(const std::string& text, const char* piece) { return text.find(piece) != std::string::npos; }

}  // namespace

TEST(LogLinesAreThereAtOnceAndForEverybody) {
    const std::wstring path = TempLog();
    LogInit(path);
    Log(L"first %d", 1);
    const HANDLE reader = OpenToRead(path);  // somebody has it open from here on
    CHECK(reader != INVALID_HANDLE_VALUE);
    Log(L"第二行");
    const std::string text = Contents(path);
    CHECK(text.rfind("\xEF\xBB\xBF", 0) == 0);
    CHECK(Has(text, "first 1\r\n"));
    CHECK(Has(text, "\xE7\xAC\xAC\xE4\xBA\x8C\xE8\xA1\x8C\r\n"));
    CloseHandle(reader);
    LogInit(L"");
    DeleteFileW(path.c_str());
}

TEST(LogGoesOnInAFileThatWasThere) {
    const std::wstring path = TempLog();
    LogInit(path);
    Log(L"one");
    LogInit(path);  // the next run
    Log(L"two");
    const std::string text = Contents(path);
    CHECK(Has(text, "one\r\n") && Has(text, "two\r\n"));
    CHECK(text.find("\xEF\xBB\xBF", 1) == std::string::npos);  // the mark is at the start only
    LogInit(L"");
    DeleteFileW(path.c_str());
}

TEST(LogMakesADeletedFileAgain) {
    const std::wstring path = TempLog(), moved = path + L".moved";
    LogInit(path);
    Log(L"before");
    CHECK(DeleteFileW(path.c_str()) != FALSE);
    Log(L"after");
    std::string text = Contents(path);
    CHECK(Has(text, "after\r\n") && !Has(text, "before"));
    // The recycle bin only moves it.
    CHECK(MoveFileExW(path.c_str(), moved.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE);
    Log(L"later");
    text = Contents(path);
    CHECK(Has(text, "later\r\n") && !Has(text, "after"));
    LogInit(L"");
    DeleteFileW(path.c_str());
    DeleteFileW(moved.c_str());
}

TEST(LogDoesNotGrowForEver) {
    const std::wstring path = TempLog();
    for (const wchar_t* line : {L"one", L"two", L"three"}) {
        LogInit(path, 10);  // any line is longer
        Log(L"%ls", line);
    }
    CHECK(Has(Contents(path), "three") && !Has(Contents(path), "two"));
    CHECK(Has(Contents(path + L".old"), "two") && !Has(Contents(path + L".old"), "one"));
    LogInit(L"");
    DeleteFileW(path.c_str());
    DeleteFileW((path + L".old").c_str());
}
