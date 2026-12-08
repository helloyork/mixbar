// Logging and the places Mixbar keeps its files.
#pragma once

#include <string>

namespace mixbar {

// %LOCALAPPDATA%\Mixbar, created on first use. Everything Mixbar writes for itself lives here.
std::wstring DataDir();
// Uses another directory instead, so a test run has files of its own. Call before DataDir.
void SetDataDir(const std::wstring& dir);

// Opens (appends to) the log file. Before this, Log only goes to the debugger.
void LogInit(const std::wstring& path);

// A timestamped line in the log, also sent to the debugger. printf-style, wide.
void Log(const wchar_t* fmt, ...);

std::wstring Fmt(const wchar_t* fmt, ...);

// "[class "title" pid 1234 C:\path\app.exe]", for logs.
std::wstring DescribeWindow(void* hwnd);

}  // namespace mixbar
