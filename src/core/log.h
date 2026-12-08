// Logging and the places Mixbar keeps its files.
#pragma once

#include <string>

namespace mixbar {

// %LOCALAPPDATA%\Mixbar, created on first use. Everything Mixbar writes for itself lives here.
std::wstring DataDir();
// Uses another directory instead, so a test run has files of its own. Call before DataDir.
void SetDataDir(const std::wstring& dir);

// The log file, which is added to. One that has grown beyond `most` bytes becomes <path>.old first, in place of the
// one before. Before this, Log only goes to the debugger.
void LogInit(const std::wstring& path, unsigned long long most = 1024 * 1024);

// A timestamped line in the log, also sent to the debugger. printf-style, wide. From any thread, and quick
// enough for the UI thread: 0.06 ms, and less than half a millisecond on a busy machine. The line is in the
// file when this returns.
void Log(const wchar_t* fmt, ...);

std::wstring Fmt(const wchar_t* fmt, ...);

// "[class "title" pid 1234 C:\path\app.exe]", for logs.
std::wstring DescribeWindow(void* hwnd);

}  // namespace mixbar
