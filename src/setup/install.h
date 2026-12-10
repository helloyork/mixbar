// Installing, updating and removing Mixbar: what goes where, in which order, and what is never touched.
//
// MixbarSetup.exe runs in two parts. The window runs as the user who started it, without elevation. Its main button
// starts the program again elevated (UAC), with a Request on the command line that names that user by SID: the
// task is theirs even when somebody else's credentials were typed into the prompt. The elevated part does the work
// below and ends; its exit code is the Outcome. The window shows it and starts Mixbar afterwards, as the user.
//
// Files go to %ProgramFiles%\Mixbar and nowhere the user can write: the task runs mixbar.exe with administrator
// rights, so whoever can replace that file has them. %LOCALAPPDATA%\Mixbar (settings, layout, log) is the user's
// and only the user's own process removes it, when asked to on uninstalling. Saved replays are never touched.
//
// Everything that changes the computer is behind Machine and logon_task::Scheduler, so the tests give fakes.
#pragma once

#include <windows.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/logon_task.h"

namespace mixbar::setup {

// Where everything goes.
struct Places {
    std::wstring folder;    // %ProgramFiles%\Mixbar
    std::wstring shortcut;  // the Start menu entry, for all users
    std::wstring Exe() const { return folder + L"\\mixbar.exe"; }
    std::wstring Setup() const { return folder + L"\\MixbarSetup.exe"; }  // the uninstaller
};
Places RealPlaces();

// The entry in Settings > Apps. Modify and repair are never offered.
struct AppsEntry {
    std::wstring name, version, icon, uninstall, folder;
    uint32_t sizeKb = 0;
};

// The two files an install puts down.
enum class Payload {
    Mixbar,  // mixbar.exe, which MixbarSetup.exe carries inside
    Setup,   // MixbarSetup.exe itself, which stays as the uninstaller
};

// Everything an install changes on the computer.
class Machine {
public:
    virtual ~Machine() = default;

    virtual bool Exists(const std::wstring& path) = 0;
    virtual uint64_t SizeOf(const std::wstring& path) = 0;  // 0 for none
    virtual HRESULT MakeFolder(const std::wstring& path) = 0;
    // Writes the file next to its place and moves it there only when all of it is written.
    virtual HRESULT PutFile(const std::wstring& path, Payload what) = 0;
    virtual HRESULT RemoveFile(const std::wstring& path) = 0;    // S_OK when there was none
    virtual HRESULT RemoveFolder(const std::wstring& path) = 0;  // with all that is in it; S_OK when there was none
    virtual HRESULT MakeShortcut(const std::wstring& link, const std::wstring& target) = 0;

    virtual std::optional<AppsEntry> ReadEntry() = 0;
    virtual HRESULT WriteEntry(const AppsEntry& entry) = 0;
    virtual HRESULT RemoveEntry() = 0;  // S_OK when there was none

    // Ends every Mixbar that runs from `exe`, or anywhere in this session, as --quit does, and waits for them.
    // `ended`: one was running. False when one would not end.
    virtual bool EndMixbar(const std::wstring& exe, bool* ended) = 0;
};

// What the window asks of the elevated part.
struct Request {
    enum class What { Install, Uninstall };
    What what = What::Install;
    std::wstring user;     // SID of the user who started the window
    bool atLogon = true;   // install: whether signing in starts Mixbar
    bool operator==(const Request&) const = default;
};
// The arguments that carry it, and back. Nothing when they are not one, or the user is not a SID.
std::wstring CommandLine(const Request& request);
std::optional<Request> ParseRequest(const std::vector<std::wstring>& args);

// What came of it.
struct Outcome {
    enum class Step {
        None,       // it worked
        EndMixbar,  // a running Mixbar would not end
        Folder,     // the install folder could not be made
        Files,
        Task,
        Shortcut,
        Entry,
        Remove,     // the install folder could not be removed
        UserData,   // the user's settings and layout could not be removed
        Other,      // the elevated part ended in a way it never does by itself
    };
    Step failed = Step::None;
    HRESULT error = S_OK;
    bool wasRunning = false;  // a Mixbar was ended, and is to be started again
    bool Ok() const { return failed == Step::None; }
};
// As the elevated part's exit code, which never reads as STILL_ACTIVE; and back.
DWORD ExitCode(const Outcome& outcome);
Outcome FromExitCode(DWORD code);

// Puts Mixbar in place, or over what is there. A fresh install that fails takes back what it did; an update that
// fails leaves what was there, file by file.
Outcome Install(Machine& machine, logon_task::Scheduler& tasks, const Places& places, const Request& request,
                const std::wstring& version);
// Takes away everything Install put down, and goes on after a failure to take away the rest; the first failure is
// the one reported.
Outcome Uninstall(Machine& machine, logon_task::Scheduler& tasks, const Places& places);
// The user's settings, layout and log, %LOCALAPPDATA%\Mixbar. Only for the user's own process.
HRESULT RemoveUserData(Machine& machine, const std::wstring& localAppData);

// What is there before anything is done, for the window.
struct Present {
    std::optional<std::wstring> installed;  // the version that is installed
    bool atLogon = true;                    // what signing in does now for this user; on for a fresh install
};
Present Look(Machine& machine, logon_task::Scheduler& tasks, const std::wstring& user);

}  // namespace mixbar::setup
