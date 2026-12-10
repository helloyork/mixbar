// Installing, updating and removing Mixbar on a made-up computer (fake_install.h): what is created, kept and removed,
// and that the user's settings and saved replays are never touched by the elevated part.
#include <windows.h>
#include <shellapi.h>

#include <string>
#include <vector>

#include "check.h"
#include "fake_install.h"
#include "setup/install.h"

using namespace mixbar;
using namespace mixbar::setup;

namespace {

constexpr wchar_t kUser[] = L"S-1-5-21-1111111111-2222222222-3333333333-1001";
constexpr wchar_t kAdmin[] = L"S-1-5-21-1111111111-2222222222-3333333333-500";
constexpr wchar_t kLocal[] = L"C:\\Users\\user\\AppData\\Local";
constexpr wchar_t kSettings[] = L"C:\\Users\\user\\AppData\\Local\\Mixbar\\settings.json";
constexpr wchar_t kLayout[] = L"C:\\Users\\user\\AppData\\Local\\Mixbar\\state.json";
constexpr wchar_t kReplay[] = L"C:\\Users\\user\\Music\\Mixbar\\Mixbar 2026-12-10 08.00.00.wav";

const Places kPlaces{L"C:\\Program Files\\Mixbar", L"C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\Programs\\Mixbar.lnk"};

// A computer on which the user has used Mixbar before: settings, a layout and a saved replay.
struct World {
    fake::Machine machine;
    fake::Scheduler tasks;
    World() {
        for (const wchar_t* f : {kSettings, kLayout, kReplay}) machine.files[fake::Lower(f)] = L"the user's";
    }
    bool UsersFilesThere() {
        return machine.Exists(kSettings) && machine.Exists(kLayout) && machine.Exists(kReplay) &&
               machine.files[fake::Lower(kSettings)] == L"the user's";
    }
    Outcome Install(bool atLogon = true, const wchar_t* version = L"0.2.0") {
        return setup::Install(machine, tasks, kPlaces, {Request::What::Install, kUser, atLogon}, version);
    }
    bool NothingInstalled() {
        return !machine.Exists(kPlaces.Exe()) && !machine.Exists(kPlaces.Setup()) && !machine.Exists(kPlaces.folder) &&
               !tasks.task && !machine.links.count(fake::Lower(kPlaces.shortcut)) && !machine.entry;
    }
};

std::vector<std::wstring> Split(const std::wstring& line) {
    int n = 0;
    wchar_t** argv = CommandLineToArgvW((L"MixbarSetup.exe " + line).c_str(), &n);
    std::vector<std::wstring> out(argv + 1, argv + n);
    LocalFree(argv);
    return out;
}

}  // namespace

TEST(SetupInstallsEverythingInItsPlace) {
    World w;
    const Outcome o = w.Install();
    CHECK(o.Ok() && !o.wasRunning);
    // The two files, in Program Files.
    CHECK(w.machine.files[fake::Lower(kPlaces.Exe())] == L"new mixbar");
    CHECK(w.machine.files[fake::Lower(kPlaces.Setup())] == L"new setup");
    // The task: for the user who started the window, running the installed exe in its folder.
    CHECK(w.tasks.task && w.tasks.task->user == kUser && w.tasks.task->command == kPlaces.Exe() &&
          w.tasks.task->folder == kPlaces.folder && w.tasks.task->atLogon);
    // Start, and Settings > Apps: name, version, icon, size, the way to remove it.
    CHECK(w.machine.links[fake::Lower(kPlaces.shortcut)] == kPlaces.Exe());
    CHECK(w.machine.entry && w.machine.entry->name == L"Mixbar" && w.machine.entry->version == L"0.2.0");
    CHECK(w.machine.entry->icon == kPlaces.Exe() + L",0" && w.machine.entry->folder == kPlaces.folder);
    CHECK(w.machine.entry->uninstall == L"\"C:\\Program Files\\Mixbar\\MixbarSetup.exe\" --uninstall");
    CHECK(w.machine.entry->sizeKb == (10000 + 9000 + 1023) / 1024);  // the fake makes a file 1000 bytes a character
    CHECK(w.UsersFilesThere());
    // The order: the folder, the files, then what points at them.
    CHECK(w.machine.log.front() == L"folder C:\\Program Files\\Mixbar" && w.machine.log.back() == L"entry");
}

TEST(SetupInstallsWithoutSignInWhenTold) {
    World w;
    CHECK(w.Install(false).Ok() && w.tasks.task && !w.tasks.task->atLogon);  // the task is there anyway, for Start
}

TEST(SetupUpdatesOverARunningMixbar) {
    World w;
    CHECK(w.Install(false, L"0.1.0").Ok());
    w.machine.files[fake::Lower(kPlaces.Exe())] = L"old mixbar";
    w.machine.running = true;
    w.machine.log.clear();
    // The window shows what is there, and what the user chose before.
    const Present before = Look(w.machine, w.tasks, kUser);
    CHECK(before.installed && *before.installed == L"0.1.0" && !before.atLogon);
    const Outcome o = w.Install(before.atLogon, L"0.2.0");
    CHECK(o.Ok() && o.wasRunning);  // the window starts it again
    CHECK(w.machine.log.front() == L"end mixbar");  // ended before its file is replaced
    CHECK(w.machine.files[fake::Lower(kPlaces.Exe())] == L"new mixbar" && w.machine.entry->version == L"0.2.0");
    CHECK(w.tasks.task && !w.tasks.task->atLogon && w.tasks.task->user == kUser);  // the choice kept
    CHECK(w.UsersFilesThere());
}

TEST(SetupLooksAtTheTaskOfThisUserOnly) {
    World w;
    const Present fresh = Look(w.machine, w.tasks, kUser);
    CHECK(!fresh.installed && fresh.atLogon);  // a fresh install starts at sign-in unless told otherwise
    w.tasks.task = logon_task::Definition{kAdmin, kPlaces.Exe(), kPlaces.folder, false};
    CHECK(Look(w.machine, w.tasks, kUser).atLogon);   // somebody else's choice is not this user's
    CHECK(!Look(w.machine, w.tasks, kAdmin).atLogon);
}

TEST(SetupInstallForTheUserWhoAskedNotTheAdministrator) {
    // The window passes its own user's SID; the elevated part may run with an administrator's account.
    World w;
    const std::vector<std::wstring> args = Split(CommandLine({Request::What::Install, kUser, true}));
    const auto request = ParseRequest(args);
    CHECK(request && request->user == kUser);
    CHECK(setup::Install(w.machine, w.tasks, kPlaces, *request, L"0.2.0").Ok());
    CHECK(w.tasks.task->user == kUser);
}

TEST(SetupRequestCarriesWhatTheWindowChose) {
    for (const Request r : {Request{Request::What::Install, kUser, true}, Request{Request::What::Install, kUser, false},
                            Request{Request::What::Uninstall, kAdmin, true}}) {
        const auto back = ParseRequest(Split(CommandLine(r)));
        CHECK(back && *back == r);
    }
    // Only what the window would write.
    CHECK(!ParseRequest({}));
    CHECK(!ParseRequest({L"--uninstall"}));
    CHECK(!ParseRequest({L"--elevated", L"install"}));  // for whom?
    CHECK(!ParseRequest({L"--elevated", L"install", L"--user", L"user"}));
    CHECK(!ParseRequest({L"--elevated", L"install", L"--user", L"S-1-5-21-1 & calc"}));
    CHECK(!ParseRequest({L"--elevated", L"install", L"--user", L"S-1-"}));
    CHECK(!ParseRequest({L"--elevated", L"repair", L"--user", kUser}));
    CHECK(!ParseRequest({L"--elevated", L"install", L"--user", kUser, L"--folder", L"D:\\x"}));
}

TEST(SetupFreshInstallThatFailsLeavesNothing) {
    {
        World w;
        w.machine.failLink = true;
        const Outcome o = w.Install();
        CHECK(o.failed == Outcome::Step::Shortcut && w.NothingInstalled() && w.UsersFilesThere());
    }
    {
        World w;
        w.tasks.failRegister = HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED);
        const Outcome o = w.Install();
        CHECK(o.failed == Outcome::Step::Task && o.error == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED) && w.NothingInstalled());
    }
    {
        World w;
        w.machine.failPut = kPlaces.Setup();
        CHECK(w.Install().failed == Outcome::Step::Files && w.NothingInstalled());
    }
    {
        World w;
        w.machine.failFolder = true;
        CHECK(w.Install().failed == Outcome::Step::Folder && w.NothingInstalled());
    }
}

TEST(SetupUpdateThatFailsLeavesWhatWasThere) {
    World w;
    CHECK(w.Install(true, L"0.1.0").Ok());
    w.machine.failEntry = true;
    const Outcome o = w.Install(true, L"0.2.0");
    CHECK(o.failed == Outcome::Step::Entry);
    CHECK(w.machine.Exists(kPlaces.Exe()) && w.tasks.task && w.machine.entry && w.machine.entry->version == L"0.1.0");
    CHECK(w.machine.links.count(fake::Lower(kPlaces.shortcut)));
}

TEST(SetupStopsWhenMixbarWillNotEnd) {
    World w;
    CHECK(w.Install(true, L"0.1.0").Ok());
    w.machine.running = w.machine.stubborn = true;
    w.machine.log.clear();
    const Outcome o = w.Install(true, L"0.2.0");
    CHECK(o.failed == Outcome::Step::EndMixbar && o.wasRunning && w.machine.log.empty());
    CHECK(Uninstall(w.machine, w.tasks, kPlaces).failed == Outcome::Step::EndMixbar && w.tasks.task);
}

TEST(SetupUninstallTakesAwayAllOfIt) {
    World w;
    CHECK(w.Install().Ok());
    w.machine.running = true;
    const Outcome o = Uninstall(w.machine, w.tasks, kPlaces);
    CHECK(o.Ok() && !o.wasRunning);  // not started again
    CHECK(w.NothingInstalled() && !w.machine.running);
    // Nothing is left in the install folder, the uninstaller included.
    for (const auto& [path, what] : w.machine.files) CHECK(!path.starts_with(fake::Lower(kPlaces.folder)));
    // The user's settings, layout and replays are theirs.
    CHECK(w.UsersFilesThere());
}

TEST(SetupUninstallGoesOnAfterAFailure) {
    World w;
    CHECK(w.Install().Ok());
    w.tasks.failRemove = E_ACCESSDENIED;
    const Outcome o = Uninstall(w.machine, w.tasks, kPlaces);
    CHECK(o.failed == Outcome::Step::Task && o.error == E_ACCESSDENIED);
    CHECK(!w.machine.Exists(kPlaces.Exe()) && !w.machine.entry && !w.machine.links.count(fake::Lower(kPlaces.shortcut)));
}

TEST(SetupRemovesTheUsersDataOnlyWhenAskedAndNeverTheReplays) {
    World w;
    CHECK(SUCCEEDED(RemoveUserData(w.machine, kLocal)));
    CHECK(!w.machine.Exists(kSettings) && !w.machine.Exists(kLayout));
    CHECK(w.machine.Exists(kReplay));
    CHECK(FAILED(RemoveUserData(w.machine, L"")));  // never the root of something
}

TEST(SetupOutcomeComesBackThroughTheExitCode) {
    Outcome ok;
    CHECK(ExitCode(ok) == 0 && FromExitCode(0).Ok() && !FromExitCode(0).wasRunning);
    ok.wasRunning = true;
    CHECK(FromExitCode(ExitCode(ok)).Ok() && FromExitCode(ExitCode(ok)).wasRunning);
    const HRESULT errors[] = {HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED), static_cast<HRESULT>(0x80041318), E_FAIL,
                              HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION)};
    for (int step = 1; step <= static_cast<int>(Outcome::Step::UserData); ++step)
        for (const HRESULT hr : errors)
            for (const bool running : {false, true}) {
                Outcome o;
                o.failed = static_cast<Outcome::Step>(step);
                o.error = hr;
                o.wasRunning = running;
                const DWORD code = ExitCode(o);
                CHECK(code != STILL_ACTIVE && code != 0);
                const Outcome back = FromExitCode(code);
                CHECK(back.failed == o.failed && back.error == hr && back.wasRunning == running);
            }
    // Something the elevated part never says (it crashed): a failure, not success.
    CHECK(FromExitCode(0xC0000005).failed == Outcome::Step::Other && FromExitCode(1).failed == Outcome::Step::Other);
}
