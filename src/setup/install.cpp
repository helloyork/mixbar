#include "setup/install.h"

#include <algorithm>

#include "core/log.h"

namespace mixbar::setup {

namespace {

constexpr wchar_t kElevated[] = L"--elevated";

constexpr DWORD kRunningBit = 1u << 23;

// A SID as text: S-1- and then digits and dashes.
bool LooksLikeSid(const std::wstring& s) {
    return s.size() > 4 && s.starts_with(L"S-1-") &&
           std::all_of(s.begin() + 4, s.end(), [](wchar_t c) { return (c >= L'0' && c <= L'9') || c == L'-'; });
}

const wchar_t* StepName(Outcome::Step step) {
    switch (step) {
    case Outcome::Step::None: return L"nothing";
    case Outcome::Step::EndMixbar: return L"ending the running Mixbar";
    case Outcome::Step::Folder: return L"the install folder";
    case Outcome::Step::Files: return L"the files";
    case Outcome::Step::Task: return L"the task";
    case Outcome::Step::Shortcut: return L"the Start menu entry";
    case Outcome::Step::Entry: return L"the entry in Apps";
    case Outcome::Step::Remove: return L"removing the install folder";
    case Outcome::Step::UserData: return L"removing the settings and the layout";
    case Outcome::Step::Other: return L"the elevated part";
    }
    return L"?";
}

Outcome Failed(Outcome outcome, Outcome::Step step, HRESULT error) {
    outcome.failed = step;
    outcome.error = FAILED(error) ? error : E_FAIL;
    Log(L"setup: %ls failed (0x%08X)", StepName(step), static_cast<unsigned>(outcome.error));
    return outcome;
}

}  // namespace

std::wstring CommandLine(const Request& r) {
    return std::wstring(kElevated) + (r.what == Request::What::Install ? L" install" : L" uninstall") + L" --user " + r.user +
           L" --at-logon " + (r.atLogon ? L"1" : L"0");
}

std::optional<Request> ParseRequest(const std::vector<std::wstring>& args) {
    if (args.size() < 2 || args[0] != kElevated) return std::nullopt;
    Request r;
    if (args[1] == L"install") r.what = Request::What::Install;
    else if (args[1] == L"uninstall") r.what = Request::What::Uninstall;
    else return std::nullopt;
    for (size_t i = 2; i + 1 < args.size(); i += 2) {
        if (args[i] == L"--user") r.user = args[i + 1];
        else if (args[i] == L"--at-logon") r.atLogon = args[i + 1] != L"0";
        else return std::nullopt;
    }
    if (!LooksLikeSid(r.user)) return std::nullopt;
    return r;
}

DWORD ExitCode(const Outcome& o) {
    DWORD code = o.wasRunning ? kRunningBit : 0;
    if (o.Ok()) return code;
    const HRESULT hr = FAILED(o.error) ? o.error : E_FAIL;
    // The step, then the facility in seven bits and the code in sixteen: enough for Win32 errors and for Task
    // Scheduler's own, and never 259 (STILL_ACTIVE), since the step is never 0 here.
    return code | static_cast<DWORD>(o.failed) << 24 | (static_cast<DWORD>(HRESULT_FACILITY(hr)) & 0x7F) << 16 |
           static_cast<DWORD>(HRESULT_CODE(hr));
}

Outcome FromExitCode(DWORD code) {
    Outcome o;
    o.wasRunning = (code & kRunningBit) != 0;
    const DWORD step = code >> 24;
    if ((code & ~kRunningBit) == 0) return o;
    if (step == 0 || step >= static_cast<DWORD>(Outcome::Step::Other)) {
        o.wasRunning = false;
        o.failed = Outcome::Step::Other;
        o.error = (code & 0x80000000u) ? static_cast<HRESULT>(code) : E_UNEXPECTED;
        return o;
    }
    o.failed = static_cast<Outcome::Step>(step);
    o.error = static_cast<HRESULT>(0x80000000u | (code & 0x7F0000) | (code & 0xFFFF));
    if ((code & 0x7FFFFF) == 0) o.error = E_FAIL;
    return o;
}

Outcome Install(Machine& m, logon_task::Scheduler& tasks, const Places& p, const Request& r, const std::wstring& version) {
    Outcome o;
    const bool fresh = !m.ReadEntry() && !m.Exists(p.Exe());
    Log(L"setup: %ls %ls for %ls, %ls at sign-in", fresh ? L"installing" : L"updating to", version.c_str(), r.user.c_str(),
        r.atLogon ? L"starting" : L"not starting");
    // Whatever goes wrong from here on in a fresh install, nothing of it stays.
    const auto undo = [&](Outcome failed) {
        if (fresh) {
            tasks.Remove();
            m.RemoveFile(p.shortcut);
            m.RemoveEntry();
            m.RemoveFolder(p.folder);
        }
        return failed;
    };

    if (!m.EndMixbar(p.Exe(), &o.wasRunning)) return Failed(o, Outcome::Step::EndMixbar, E_FAIL);
    if (HRESULT hr = m.MakeFolder(p.folder); FAILED(hr)) return undo(Failed(o, Outcome::Step::Folder, hr));
    for (const auto& [path, what] : {std::pair{p.Exe(), Payload::Mixbar}, std::pair{p.Setup(), Payload::Setup}})
        if (HRESULT hr = m.PutFile(path, what); FAILED(hr)) return undo(Failed(o, Outcome::Step::Files, hr));
    if (HRESULT hr = tasks.Register({r.user, p.Exe(), p.folder, r.atLogon}); FAILED(hr))
        return undo(Failed(o, Outcome::Step::Task, hr));
    if (HRESULT hr = m.MakeShortcut(p.shortcut, p.Exe()); FAILED(hr)) return undo(Failed(o, Outcome::Step::Shortcut, hr));
    AppsEntry entry;
    entry.name = L"Mixbar";
    entry.version = version;
    entry.icon = p.Exe() + L",0";
    entry.uninstall = L"\"" + p.Setup() + L"\" --uninstall";
    entry.folder = p.folder;
    entry.sizeKb = static_cast<uint32_t>((m.SizeOf(p.Exe()) + m.SizeOf(p.Setup()) + 1023) / 1024);
    if (HRESULT hr = m.WriteEntry(entry); FAILED(hr)) return undo(Failed(o, Outcome::Step::Entry, hr));
    Log(L"setup: installed%ls", o.wasRunning ? L"; Mixbar was running and is to be started again" : L"");
    return o;
}

Outcome Uninstall(Machine& m, logon_task::Scheduler& tasks, const Places& p) {
    Outcome o, first;
    Log(L"setup: uninstalling");
    if (!m.EndMixbar(p.Exe(), &o.wasRunning)) return Failed(o, Outcome::Step::EndMixbar, E_FAIL);
    o.wasRunning = false;  // never started again
    const auto attempt = [&](Outcome::Step step, HRESULT hr) {
        if (FAILED(hr) && first.Ok()) first = Failed(o, step, hr);
    };
    attempt(Outcome::Step::Task, tasks.Remove());
    attempt(Outcome::Step::Shortcut, m.RemoveFile(p.shortcut));
    attempt(Outcome::Step::Entry, m.RemoveEntry());
    attempt(Outcome::Step::Remove, m.RemoveFolder(p.folder));
    if (first.Ok()) Log(L"setup: uninstalled");
    return first;
}

HRESULT RemoveUserData(Machine& m, const std::wstring& localAppData) {
    if (localAppData.empty()) return E_INVALIDARG;
    return m.RemoveFolder(localAppData + L"\\Mixbar");
}

Present Look(Machine& m, logon_task::Scheduler& tasks, const std::wstring& user) {
    Present present;
    if (const auto entry = m.ReadEntry()) present.installed = entry->version;
    if (const auto task = tasks.Read(); task && _wcsicmp(task->user.c_str(), user.c_str()) == 0) present.atLogon = task->atLogon;
    return present;
}

}  // namespace mixbar::setup
