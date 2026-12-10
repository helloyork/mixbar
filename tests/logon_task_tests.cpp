// The task that starts Mixbar elevated at sign-in: what it says, who may do what with it, and when a mixbar.exe started
// by hand hands over to it. Task Scheduler is made up (fake_task.h); nothing here registers or runs a task.
#include <string>

#include "check.h"
#include "core/logon_task.h"
#include "fake_task.h"

using namespace mixbar;
using namespace mixbar::logon_task;

namespace {

constexpr wchar_t kUser[] = L"S-1-5-21-1111111111-2222222222-3333333333-1001";
constexpr wchar_t kOther[] = L"S-1-5-21-1111111111-2222222222-3333333333-1002";
constexpr wchar_t kExe[] = L"C:\\Program Files\\Mixbar\\mixbar.exe";
constexpr wchar_t kFolder[] = L"C:\\Program Files\\Mixbar";

bool Has(const std::wstring& text, const std::wstring& part) { return text.find(part) != std::wstring::npos; }

size_t Count(const std::wstring& text, const std::wstring& part) {
    size_t n = 0;
    for (size_t at = text.find(part); at != std::wstring::npos; at = text.find(part, at + 1)) ++n;
    return n;
}

Situation Plain() {
    Situation s;
    s.token = Token::Limited;
    s.task = Found{kUser, kExe, kFolder, true};
    s.user = kUser;
    s.self = kExe;
    return s;
}

}  // namespace

TEST(LogonTaskSaysEverythingItMust) {
    const std::wstring xml = Xml({kUser, kExe, kFolder, true});
    // For this user, as this user, with their highest rights, in their session.
    CHECK(Count(xml, std::wstring(L"<UserId>") + kUser + L"</UserId>") == 2);  // the principal and the trigger
    CHECK(Has(xml, L"<LogonType>InteractiveToken</LogonType>"));
    CHECK(Has(xml, L"<RunLevel>HighestAvailable</RunLevel>"));
    // When that user signs in.
    CHECK(Has(xml, L"<LogonTrigger>") && Has(xml, L"<Enabled>true</Enabled>\r\n      <UserId>"));
    // A normal process (Mixbar raises itself one step from there), for as long as it likes, once.
    CHECK(Has(xml, L"<Priority>4</Priority>"));
    CHECK(Has(xml, L"<ExecutionTimeLimit>PT0S</ExecutionTimeLimit>"));
    CHECK(Has(xml, L"<MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>"));
    CHECK(Has(xml, L"<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"));
    CHECK(Has(xml, L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>"));
    CHECK(Has(xml, L"<StopOnIdleEnd>false</StopOnIdleEnd>"));
    // The installed mixbar.exe in its folder, and no arguments: any would make a Mixbar for a check (reach.h).
    CHECK(Has(xml, std::wstring(L"<Command>") + kExe + L"</Command>"));
    CHECK(Has(xml, std::wstring(L"<WorkingDirectory>") + kFolder + L"</WorkingDirectory>"));
    CHECK(!Has(xml, L"<Arguments"));
    // The choice only switches the trigger: the task is the same otherwise.
    const std::wstring off = Xml({kUser, kExe, kFolder, false});
    CHECK(Has(off, L"<LogonTrigger>\r\n      <Enabled>false</Enabled>"));
    CHECK(Has(off, L"<Settings>") && Has(off, L"    <Enabled>true</Enabled>\r\n    <IdleSettings>"));  // the task itself stays on
}

TEST(LogonTaskIsTheUsersToRunAndNotToChange) {
    const std::wstring sddl = Access(kUser);
    CHECK(sddl == std::wstring(L"D:(A;;FA;;;BA)(A;;FA;;;SY)(A;;FRFX;;;") + kUser + L")");
    // Nothing for anybody else, and no write for the user: a task they could change would run what they put in it elevated.
    CHECK(Count(sddl, L"(A;") == 3 && !Has(sddl, L"FW") && !Has(sddl, L"GA") && !Has(sddl, L"GW") && !Has(sddl, L"WD"));
}

TEST(LogonTaskIsReadBackAsItWasWritten) {
    for (const bool on : {true, false}) {
        const auto found = Parse(Xml({kUser, kExe, kFolder, on}));
        CHECK(found && found->user == kUser && found->command == kExe && found->folder == kFolder && found->atLogon == on);
    }
    // What has to be written differently in XML comes back as it was.
    const auto odd = Parse(Xml({kUser, L"D:\\A & B <x>\\mixbar.exe", L"D:\\A & B <x>", true}));
    CHECK(odd && odd->command == L"D:\\A & B <x>\\mixbar.exe" && odd->folder == L"D:\\A & B <x>");
    // As Task Scheduler writes it: names instead of SIDs, quotes round the command, a trigger with nothing said.
    const auto theirs = Parse(
        L"<Task><Principals><Principal id=\"Author\"><UserId>PC\\user</UserId></Principal></Principals>"
        L"<Triggers><LogonTrigger><UserId>PC\\user</UserId></LogonTrigger></Triggers>"
        L"<Actions Context=\"Author\"><Exec><Command>\"C:\\Program Files\\Mixbar\\mixbar.exe\"</Command></Exec></Actions></Task>");
    CHECK(theirs && theirs->user == L"PC\\user" && theirs->command == kExe && theirs->atLogon && theirs->folder.empty());
    // No logon trigger at all: signing in does not start it.
    const auto none = Parse(L"<Task><Principals><Principal><UserId>x</UserId></Principal></Principals><Actions><Exec><Command>a.exe</Command></Exec></Actions></Task>");
    CHECK(none && !none->atLogon);
    CHECK(!Parse(L"") && !Parse(L"<Task></Task>") && !Parse(L"not xml at all"));
}

TEST(LogonTaskChoiceOnlyTurnsTheTrigger) {
    fake::Scheduler tasks;
    CHECK(FAILED(SetAtLogon(tasks, true)));  // there is none to change
    tasks.task = Definition{kUser, kExe, kFolder, true};
    CHECK(SUCCEEDED(SetAtLogon(tasks, false)));
    CHECK(tasks.task->user == kUser && tasks.task->command == kExe && tasks.task->folder == kFolder && !tasks.task->atLogon);
    CHECK(SUCCEEDED(SetAtLogon(tasks, true)) && tasks.task->atLogon && tasks.registered == 2);
    tasks.failRegister = E_ACCESSDENIED;  // a Mixbar that is not elevated
    CHECK(SetAtLogon(tasks, false) == E_ACCESSDENIED && tasks.task->atLogon);
}

TEST(LogonTaskStartsMixbarWhenItBringsSomething) {
    std::wstring why;
    CHECK(Decide(Plain(), &why) == Start::ThroughTask && !why.empty());
    // The same file under another spelling.
    Situation s = Plain();
    s.self = L"c:\\program files\\MIXBAR\\Mixbar.exe";
    CHECK(Decide(s) == Start::ThroughTask);
}

TEST(LogonTaskIsLeftAloneWhenItWouldNot) {
    const auto here = [](void (*change)(Situation&)) {
        Situation s = Plain();
        change(s);
        std::wstring why;
        return Decide(s, &why) == Start::Here && !why.empty();
    };
    CHECK(here([](Situation& s) { s.arguments = true; }));          // for a check: it must stay what it was started as
    CHECK(here([](Situation& s) { s.token = Token::Elevated; }));   // has it all already: the task started this one
    CHECK(here([](Situation& s) { s.token = Token::Plain; }));      // a standard user: the task would start the same again
    CHECK(here([](Situation& s) { s.othersRunning = true; }));      // running: nothing new
    CHECK(here([](Situation& s) { s.task.reset(); }));              // not installed
    CHECK(here([](Situation& s) { s.task->user = kOther; }));       // installed by somebody else, for them
    CHECK(here([](Situation& s) { s.task->user = L""; }));
    CHECK(here([](Situation& s) { s.self = L"D:\\Dev\\mixbar\\build\\mixbar.exe"; }));  // another mixbar.exe than the installed one
}
