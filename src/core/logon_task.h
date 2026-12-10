// The scheduled task that starts Mixbar with its user's highest rights when that user signs in.
//
// A keyboard hook in a process that is not elevated gets no keys while an elevated window is in front, and many games
// and their launchers are elevated. So the installer, which runs elevated once, registers a task for the user who
// installed it: it runs mixbar.exe from the install folder, without arguments, with the user's full token. Starting
// that task needs no prompt, so a mixbar.exe started by hand (from Start) hands over to it (Decide below).
//
// The task is for one user, by SID. That user may read and run it, never change it: a task that the user could change
// would run whatever they put in it with administrator rights, and so would any program they run. Administrators (an
// elevated Mixbar, the installer) change it.
//
// Both mixbar.exe and MixbarSetup.exe use this. Everything that talks to Task Scheduler is behind Scheduler, so the
// tests give a fake one; the definition and the decision are pure.
#pragma once

#include <windows.h>

#include <memory>
#include <optional>
#include <string>

namespace mixbar::logon_task {

inline constexpr wchar_t kName[] = L"Mixbar";  // in the root folder of Task Scheduler

struct Definition {
    std::wstring user;     // SID of the user it is for: it runs as them, and their signing in starts it
    std::wstring command;  // the full path of mixbar.exe; no arguments ever (src/core/reach.h)
    std::wstring folder;   // where it runs: the install folder
    bool atLogon = true;   // whether signing in starts it. The task is there either way, to be started from Start
};

// The task as Task Scheduler takes it: interactive token, highest available rights, a logon trigger for the user,
// priority 4 (a normal process, which Mixbar raises one step itself), no time limit, a second start while it runs
// ignored, and kept going on battery.
std::wstring Xml(const Definition& definition);

// Who may do what with it, in SDDL: administrators and the system everything, the user reading and running it.
std::wstring Access(const std::wstring& user);

// What a registered task says, read from its XML. `user` is as Task Scheduler wrote it: a SID or an account name.
struct Found {
    std::wstring user, command, folder;
    bool atLogon = false;
};
std::optional<Found> Parse(const std::wstring& xml);

class Scheduler {
public:
    virtual ~Scheduler() = default;
    // The task, with its user as a SID; nothing when there is none, or it cannot be read.
    virtual std::optional<Found> Read() = 0;
    // Creates it, or replaces what is there.
    virtual HRESULT Register(const Definition& definition) = 0;
    virtual HRESULT Remove() = 0;  // S_OK also when there was none
    virtual HRESULT Run() = 0;     // starts it now, as it is
};

// Task Scheduler itself. COM must be initialised on the calling thread.
std::unique_ptr<Scheduler> OpenScheduler();

// Signing in starts it, or no longer: the task is registered again as it was, but for that.
HRESULT SetAtLogon(Scheduler& scheduler, bool on);

// ---- mixbar.exe started by hand: here, or through the task?

enum class Token {
    Elevated,  // full rights already
    Limited,   // an administrator's filtered token: the task would give the full one
    Plain,     // a standard user, or no UAC: the task would give the same token again
};

struct Situation {
    bool arguments = false;      // anything at all on the command line
    Token token = Token::Plain;
    bool othersRunning = false;  // another Mixbar of this user, elevated or not
    std::optional<Found> task;   // with its user as a SID
    std::wstring user;           // our own SID
    std::wstring self;           // the full path of this mixbar.exe
};

enum class Start { Here, ThroughTask };

// Through the task only when that brings something and is what the user meant: no arguments, not elevated but able
// to be, nobody running, and the task there for this user and for this very file. `why` says which it was, for the
// log.
Start Decide(const Situation& situation, std::wstring* why = nullptr);

// ---- About this process.

Token OwnToken();
std::wstring OwnSid();
std::wstring OwnPath();
// Whether two paths name the same file: case and the long or short form of each folder aside.
bool SamePath(const std::wstring& a, const std::wstring& b);

}  // namespace mixbar::logon_task
