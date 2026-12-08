// Whose sound is it: from a window or a process to the program a person would name.
//
// Windows mixes sound per process, and the process that plays is often not the one with the window.
// Browsers and Electron apps play from a helper with the same executable; apps built on WebView2 play
// from Microsoft's runtime; store apps draw inside a frame that belongs to another process. The rules
// that sort this out work on plain facts about processes, so they are tested with made-up ones.
#pragma once

#include <windows.h>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace mixbar::audio {

// The program behind a window. `pid` is 0 when there is none: no window, the desktop, the taskbar, or
// a window of our own.
struct Target {
    DWORD pid = 0;
    std::wstring path;  // its executable; empty if Windows would not say
    std::wstring name;  // "Google Chrome"

    explicit operator bool() const { return pid != 0; }
};

// Reads the executable's version resource the first time it meets a program, so not for the UI thread.
Target ProgramOfWindow(HWND window);

// "Google Chrome" for C:\...\chrome.exe: what Start calls it if it came as a package, else the file's own
// description, else its name without ".exe".
// Remembered per path. From any thread; reads the file the first time.
std::wstring FriendlyName(const std::wstring& path);

bool SamePath(const std::wstring& a, const std::wstring& b);  // false for two empty ones
bool IsExplorer(const std::wstring& path);

struct Process {
    DWORD parent = 0;
    ULONGLONG start = 0;  // when it started; 0 if unknown
    std::wstring path;
    bool window = false;  // it has a visible top-level window
};

// What the rules below ask about processes.
class ProcessFacts {
public:
    virtual ~ProcessFacts() = default;
    virtual std::optional<Process> Find(DWORD pid) = 0;  // nothing when it is not running
};

// The processes as they are now. Each is looked at once and then remembered, so an object serves one
// pass over the sessions and is thrown away.
class RunningProcesses : public ProcessFacts {
public:
    std::optional<Process> Find(DWORD pid) override;

private:
    std::map<DWORD, std::optional<Process>> known_;
    std::set<DWORD> windowed_;
    bool windowsRead_ = false;
};

// The processes `pid` works for: the one that started it, the one that started that, and so on, up to
// and including the first with a window. Empty for a process that has a window, which is a program in
// its own right (a game and its launcher). Explorer starts everything the user starts and is never in
// the list.
std::vector<DWORD> HelperOf(ProcessFacts& processes, DWORD pid);

// The process that answers for the sound of `pid`, which is `pid` itself for most. A helper counts as
// part of the program that started it only when it plainly is one: the same executable, something from
// inside that program's folder, or the WebView2 runtime. A player started from a terminal stays a
// program of its own.
DWORD OwnerOf(ProcessFacts& processes, DWORD pid);

}  // namespace mixbar::audio
