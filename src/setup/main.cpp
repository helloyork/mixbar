// MixbarSetup.exe: installs Mixbar for the user who starts it, updates it, and removes it again.
//
//   MixbarSetup.exe                       the window that installs (or updates), as the user, not elevated
//   MixbarSetup.exe --uninstall           the window that removes it; Settings > Apps starts it so
//   MixbarSetup.exe --elevated ...        the part that does the work, started by the window through UAC (install.h)
//   MixbarSetup.exe --render <folder>     the window in every state, as PNGs, with nothing shown and nothing changed;
//                                         --lang zh-CN for the Chinese (English without it)
//
// The window is in the language Windows is displayed in: Chinese for Chinese of any kind, English otherwise. There is no
// settings file to ask, before Mixbar is installed or after it is gone. --lang en|zh-CN puts the window in that language
// instead, to look at it in the other one.
//
// The window waits for the elevated part, shows what came of it, and is the one that starts Mixbar afterwards, so
// that Mixbar is started as the user. UAC declined: the window stays, and says so in one line.
//
// Settings > Apps asks for administrator rights itself before it starts an uninstaller of the whole machine, so the
// uninstalling window is often elevated already. Elevated, the window writes nothing into the user's folders with its
// own rights: no log, its copy in a folder only administrators can write to, and the user's settings removed with the
// user's own token.

#include <windows.h>
#include <objbase.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cmath>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "core/log.h"
#include "core/logon_task.h"
#include "core/ui_thread.h"
#include "mixbar/version.h"
#include "setup/install.h"
#include "setup/machine.h"
#include "setup/setup_view.h"
#include "ui/offscreen.h"
#include "ui/window.h"

namespace mixbar::setup {

namespace {

const std::wstring kVersion = []{
    const char* v = MIXBAR_VERSION;
    return std::wstring(v, v + strlen(v));
}();

bool Flag(const std::vector<std::wstring>& args, const wchar_t* name) {
    for (const std::wstring& a : args)
        if (a == name) return true;
    return false;
}

const std::wstring* Arg(const std::vector<std::wstring>& args, const wchar_t* name) {
    for (size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == name) return &args[i + 1];
    return nullptr;
}

std::wstring TempFolder() {
    wchar_t temp[MAX_PATH + 1];
    const DWORD n = GetTempPathW(MAX_PATH + 1, temp);
    return n ? std::wstring(temp, n) : std::wstring();
}

std::wstring LocalAppData() {
    PWSTR path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path))) out = path;
    CoTaskMemFree(path);
    return out;
}

bool Inside(const std::wstring& path, const std::wstring& folder) {
    const size_t cut = path.find_last_of(L'\\');
    return cut != std::wstring::npos && logon_task::SamePath(path.substr(0, cut), folder);
}

// A copy that the uninstalling window runs from, so that nothing in the install folder is in use while it goes.
bool IsUninstallCopy(const std::wstring& path) {
    const std::wstring name = path.substr(path.find_last_of(L'\\') + 1);
    return name.starts_with(L"MixbarSetup-") && name.ends_with(L".exe");
}

bool Elevated() { return logon_task::OwnToken() == logon_task::Token::Elevated; }

std::wstring WindowsTemp() {
    wchar_t windows[MAX_PATH];
    const UINT n = GetWindowsDirectoryW(windows, MAX_PATH);
    return n && n < MAX_PATH ? std::wstring(windows, n) + L"\\Temp" : std::wstring();
}

// Where an elevated uninstalling window puts its copy: a new folder in Windows' own temp folder that only SYSTEM and
// administrators can write to. In the user's temp folder, something running as the user could swap the copy before
// it is started elevated.
std::wstring NewAdminFolder() {
    const std::wstring temp = WindowsTemp();
    GUID id;
    wchar_t name[40];
    if (temp.empty() || FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, name, 40)) return {};
    const std::wstring folder = temp + L"\\Mixbar-" + name;
    SECURITY_ATTRIBUTES sa{sizeof(sa)};
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)",
                                                              SDDL_REVISION_1, &sa.lpSecurityDescriptor, nullptr))
        return {};
    const bool made = CreateDirectoryW(folder.c_str(), &sa) != 0;  // fails if anything has that name already
    LocalFree(sa.lpSecurityDescriptor);
    return made ? folder : std::wstring();
}

bool IsAdminFolder(const std::wstring& folder) {
    const std::wstring name = folder.substr(folder.find_last_of(L'\\') + 1);
    return name.starts_with(L"Mixbar-{") && Inside(folder, WindowsTemp());
}

// The string form of the user a token is for.
std::wstring SidOf(HANDLE token) {
    BYTE buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD size = 0;
    std::wstring out;
    PWSTR text = nullptr;
    if (GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size) &&
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid, &text)) {
        out = text;
        LocalFree(text);
    }
    return out;
}

// The user's own token without elevation, for this thread to act with: that of the shell on this desktop, if it runs
// as the same user and is not elevated. Null when there is none.
HANDLE ShellToken() {
    DWORD pid = 0;
    const HWND shell = GetShellWindow();
    if (!shell || !GetWindowThreadProcessId(shell, &pid) || !pid) return nullptr;
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return nullptr;
    HANDLE token = nullptr, out = nullptr;
    if (OpenProcessToken(process, TOKEN_QUERY | TOKEN_DUPLICATE, &token)) {
        TOKEN_ELEVATION elevation{};
        DWORD size = 0;
        const bool plain = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size) && !elevation.TokenIsElevated;
        if (plain && SidOf(token) == logon_task::OwnSid())
            DuplicateTokenEx(token, TOKEN_IMPERSONATE | TOKEN_QUERY, nullptr, SecurityImpersonation, TokenImpersonation, &out);
        CloseHandle(token);
    }
    CloseHandle(process);
    return out;
}

// ---- the elevated part

int RunElevated(const Request& request) {
    Outcome outcome;
    if (logon_task::OwnToken() != logon_task::Token::Elevated) {
        outcome.failed = request.what == Request::What::Install ? Outcome::Step::Folder : Outcome::Step::Remove;
        outcome.error = E_ACCESSDENIED;
        return static_cast<int>(ExitCode(outcome));
    }
    const std::unique_ptr<Machine> machine = RealMachine();
    const std::unique_ptr<logon_task::Scheduler> tasks = logon_task::OpenScheduler();
    const Places places = RealPlaces();
    outcome = request.what == Request::What::Install ? Install(*machine, *tasks, places, request, kVersion)
                                                     : Uninstall(*machine, *tasks, places);
    // The copy this runs from is gone at the next restart, and the folder only administrators could write to with it;
    // while the window that started it is open it cannot go.
    const std::wstring self = logon_task::OwnPath();
    if (request.what == Request::What::Uninstall && IsUninstallCopy(self) && !Inside(self, places.folder)) {
        MoveFileExW(self.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        const std::wstring parent = self.substr(0, self.find_last_of(L'\\'));
        if (IsAdminFolder(parent)) MoveFileExW(parent.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
    }
    return static_cast<int>(ExitCode(outcome));
}

// The uninstaller in the install folder hands over to a copy of itself elsewhere, and ends.
bool HandOverToCopy() {
    const std::wstring self = logon_task::OwnPath();
    const bool elevated = Elevated();
    std::wstring folder = elevated ? NewAdminFolder() : TempFolder();
    if (!folder.empty() && folder.back() == L'\\') folder.pop_back();
    if (folder.empty()) {
        Log(L"setup: no folder for a copy of itself");
        return false;
    }
    const std::wstring copy = folder + L"\\MixbarSetup-" + std::to_wstring(GetCurrentProcessId()) + L".exe";
    // In the user's temp folder a copy left from before the last restart may have the name.
    if (!CopyFileW(self.c_str(), copy.c_str(), elevated)) {
        Log(L"setup: could not copy itself to %ls (%u)", copy.c_str(), GetLastError());
        if (elevated) RemoveDirectoryW(folder.c_str());
        return false;
    }
    std::wstring line = L"\"" + copy + L"\" --uninstall";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(copy.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        Log(L"setup: could not start %ls (%u)", copy.c_str(), GetLastError());
        DeleteFileW(copy.c_str());
        if (elevated) RemoveDirectoryW(folder.c_str());
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

// ---- the window

class SetupWindow {
public:
    explicit SetupWindow(bool uninstall) : machine_(RealMachine()), tasks_(logon_task::OpenScheduler()), places_(RealPlaces()) {
        user_ = logon_task::OwnSid();
        const Present present = Look(*machine_, *tasks_, user_);
        state_.uninstall = uninstall;
        state_.installed = present.installed;
        state_.version = uninstall && present.installed ? *present.installed : kVersion;
        state_.choice = uninstall ? false : present.atLogon;
        state_.folder = places_.folder;
        Log(L"setup %ls: %ls window; installed %ls; %ls", kVersion.c_str(), uninstall ? L"uninstall" : L"install",
            present.installed ? present.installed->c_str() : L"nothing", user_.c_str());
    }

    bool Open() {
        if (!window_.Create({.standalone = true, .title = L"Mixbar"})) return false;
        layer_ = &window_.GetScene().AddLayer();
        card_ = &layer_->SetRoot<SetupCard>();
        layer_->SetOutset(card_->GetShadow().Extent());
        card_->Set(state_);
        card_->onMain = [this] { Main(); };
        card_->onChoice = [this](bool on) { state_.choice = on; };
        card_->onClose = [this] { Close(); };
        window_.captionAt = [this](ui::Point p) { return card_->CaptionAt(p); };
        window_.onKey = [this](UINT vk) {
            if (vk == VK_ESCAPE) Close();
            else if (vk == VK_RETURN && state_.phase != Phase::Working) Main();
        };
        window_.onCloseAsked = [this] { Close(); };
        window_.onMonitorsChanged = [this] { Place(false); };
        const HICON bigIcon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kIconId), IMAGE_ICON,
                                                        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
        const HICON smallIcon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kIconId), IMAGE_ICON,
                                                          GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
        SendMessageW(window_.Handle(), WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(bigIcon));
        SendMessageW(window_.Handle(), WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(smallIcon));
        Place(true);
        window_.Show();
        SetForegroundWindow(window_.Handle());
        return true;
    }

private:
    // The window round the card and its shadow: in the middle of the screen with the pointer the first time, and
    // from then on where it is, as large as the card now is.
    void Place(bool first) {
        RECT now{};
        GetWindowRect(window_.Handle(), &now);
        HMONITOR monitor;
        if (first) {
            POINT cursor;
            GetCursorPos(&cursor);
            monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
        } else {
            monitor = MonitorFromWindow(window_.Handle(), MONITOR_DEFAULTTONEAREST);
        }
        const float scale = ui::MonitorScale(monitor);
        const float outset = layer_->Outset();
        const ui::Size card = layer_->Measure({SetupCard::kWidth, ui::kUnbounded});
        layer_->SetBounds({outset, outset, SetupCard::kWidth, card.h});
        const LONG w = static_cast<LONG>(std::ceil((SetupCard::kWidth + 2 * outset) * scale));
        const LONG h = static_cast<LONG>(std::ceil((card.h + 2 * outset) * scale));
        LONG x = now.left, y = now.top;
        if (first) {
            MONITORINFO mi{sizeof(mi)};
            GetMonitorInfoW(monitor, &mi);
            x = (mi.rcWork.left + mi.rcWork.right - w) / 2;
            y = (mi.rcWork.top + mi.rcWork.bottom - h) / 2 - static_cast<LONG>(40 * scale);
        }
        window_.SetBounds({x, y, x + w, y + h}, scale);
    }

    void Show(Phase phase) {
        state_.phase = phase;
        card_->Set(state_);
        Place(false);
    }

    void Close() {
        if (state_.phase == Phase::Working) return;
        PostQuitMessage(0);
    }

    void Main() {
        switch (state_.phase) {
        case Phase::Working:
            return;
        case Phase::Done:
            if (!state_.uninstall && !state_.restarted) StartMixbar();
            PostQuitMessage(0);
            return;
        default:
            break;
        }
        Request request;
        request.what = state_.uninstall ? Request::What::Uninstall : Request::What::Install;
        request.user = user_;
        request.atLogon = state_.uninstall || state_.choice;
        Show(Phase::Working);

        // The prompt is asked for, and the elevated part waited for, on another thread: this one keeps drawing and
        // answering, so that the window is never "not responding" while the prompt is up. The answer is handed back.
        const HWND owner = window_.Handle();
        const std::wstring arguments = CommandLine(request);
        Log(L"setup: asking for administrator rights: %ls", arguments.c_str());
        std::thread([this, owner, arguments] {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            const std::wstring self = logon_task::OwnPath();
            SHELLEXECUTEINFOW info{sizeof(info)};
            info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
            info.hwnd = owner;
            info.lpVerb = L"runas";
            info.lpFile = self.c_str();
            info.lpParameters = arguments.c_str();
            info.nShow = SW_HIDE;
            const bool started = ShellExecuteExW(&info) && info.hProcess;
            const DWORD error = started ? 0 : GetLastError();
            DWORD code = 0;
            if (started) {
                WaitForSingleObject(info.hProcess, INFINITE);
                GetExitCodeProcess(info.hProcess, &code);
                CloseHandle(info.hProcess);
            }
            CoUninitialize();
            ui_thread::Post([this, started, error, code] { started ? Finished(code) : NotStarted(error); });
        }).detach();
    }

    // When the prompt has gone, Windows may give the front to another window: the answer is shown in this one.
    void ToFront() {
        const bool front = SetForegroundWindow(window_.Handle()) != 0;
        Log(L"setup: the window %ls", front ? L"is in front again" : L"could not take the front back");
    }

    void NotStarted(DWORD error) {
        Log(L"setup: %ls (%u)", error == ERROR_CANCELLED ? L"the prompt was declined" : L"the elevated part did not start", error);
        ToFront();
        if (error == ERROR_CANCELLED) return Show(Phase::Declined);
        state_.outcome = {};
        state_.outcome.failed = Outcome::Step::None;
        state_.outcome.error = HRESULT_FROM_WIN32(error ? error : ERROR_GEN_FAILURE);
        Show(Phase::Failed);
    }

    // As the user who runs the window. Elevated, with the user's own token: the user could have made something in the
    // folder a link to a place only administrators may change.
    HRESULT RemoveUserDataAsUser() {
        if (!Elevated()) return RemoveUserData(*machine_, LocalAppData());
        const HANDLE token = ShellToken();
        if (!token) return E_ACCESSDENIED;
        HRESULT hr = E_ACCESSDENIED;
        if (SetThreadToken(nullptr, token)) {
            hr = RemoveUserData(*machine_, LocalAppData());
            RevertToSelf();
        }
        CloseHandle(token);
        return hr;
    }

    void Finished(DWORD code) {
        Outcome outcome = FromExitCode(code);
        Log(L"setup: the elevated part ended with 0x%08X", code);
        ToFront();
        if (state_.uninstall && outcome.Ok() && state_.choice) {
            const HRESULT hr = RemoveUserDataAsUser();
            Log(L"setup: removing the settings and the layout: 0x%08X", static_cast<unsigned>(hr));
            if (FAILED(hr)) outcome.failed = Outcome::Step::UserData, outcome.error = hr;
        }
        // An update ended the Mixbar that ran: it runs again, whatever else happened.
        if (!state_.uninstall && outcome.wasRunning && machine_->Exists(places_.Exe())) state_.restarted = StartMixbar();
        state_.outcome = outcome;
        Show(outcome.Ok() ? Phase::Done : Phase::Failed);
    }

    // As the user, without arguments: it goes on to the task by itself and comes up elevated.
    bool StartMixbar() {
        const std::wstring exe = places_.Exe();
        std::wstring line = L"\"" + exe + L"\"";
        STARTUPINFOW si{sizeof(si)};
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, places_.folder.c_str(), &si, &pi)) {
            Log(L"setup: could not start %ls (%u)", exe.c_str(), GetLastError());
            return false;
        }
        Log(L"setup: started %ls, pid %u", exe.c_str(), pi.dwProcessId);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }

    std::unique_ptr<Machine> machine_;
    std::unique_ptr<logon_task::Scheduler> tasks_;
    Places places_;
    std::wstring user_;
    SetupState state_;
    ui::Window window_;
    ui::Layer* layer_ = nullptr;
    SetupCard* card_ = nullptr;
};

// ---- --render

bool RenderState(const std::wstring& folder, const wchar_t* name, const SetupState& state, int dpi) {
    const float scale = dpi / 96.0f;
    ui::Scene scene;
    double now = 1;
    scene.clock = [&now] { return now; };
    scene.Resize({600, 600}, scale);
    ui::Layer& layer = scene.AddLayer();
    auto& card = layer.SetRoot<SetupCard>();
    const float outset = card.GetShadow().Extent();
    layer.SetOutset(outset);
    card.Set(state);
    const ui::Size size = layer.Measure({SetupCard::kWidth, ui::kUnbounded});
    layer.SetBounds({outset, outset, SetupCard::kWidth, size.h});
    // Until what moves (the switch's knob) has arrived.
    for (int i = 0; i < 50; ++i) {
        now += 0.05;
        scene.RunTimers();
        scene.Frame();
        scene.Layout();
    }
    ui::Offscreen out({SetupCard::kWidth + 2 * outset, size.h + 2 * outset}, scale);
    if (!out.Ok()) return false;
    out.Backdrop();
    out.Draw(scene, {0, 0});
    return out.Save(Fmt(L"%ls\\setup-%ls-%d.png", folder.c_str(), name, dpi));
}

int Render(const std::wstring& to) {
    wchar_t full[MAX_PATH];
    if (!GetFullPathNameW(to.c_str(), MAX_PATH, full, nullptr)) return 2;
    SHCreateDirectoryExW(nullptr, full, nullptr);
    SetupState s;
    s.version = kVersion;
    s.folder = L"C:\\Program Files\\Mixbar";
    struct Named {
        const wchar_t* name;
        SetupState state;
    };
    std::vector<Named> all;
    const auto add = [&](const wchar_t* name, auto change) {
        SetupState t = s;
        change(t);
        all.push_back({name, t});
    };
    add(L"fresh", [](SetupState&) {});
    add(L"installed-older", [](SetupState& t) { t.installed = L"0.0.9"; t.choice = false; });
    add(L"installed-same", [&](SetupState& t) { t.installed = kVersion; });
    add(L"installing", [](SetupState& t) { t.phase = Phase::Working; });
    add(L"done", [](SetupState& t) { t.phase = Phase::Done; });
    add(L"done-updated-restarted", [](SetupState& t) { t.installed = L"0.0.9"; t.phase = Phase::Done; t.restarted = true; });
    add(L"declined", [](SetupState& t) { t.phase = Phase::Declined; });
    add(L"failed", [](SetupState& t) {
        t.phase = Phase::Failed;
        t.outcome.failed = Outcome::Step::Files;
        t.outcome.error = HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED);
    });
    add(L"failed-task", [](SetupState& t) {
        t.installed = L"0.0.9";
        t.phase = Phase::Failed;
        t.outcome.failed = Outcome::Step::Task;
        t.outcome.error = static_cast<HRESULT>(0x80041318);
    });
    add(L"uninstall", [](SetupState& t) { t.uninstall = true; t.choice = false; });
    add(L"uninstalling", [](SetupState& t) { t.uninstall = true; t.choice = true; t.phase = Phase::Working; });
    add(L"uninstalled", [](SetupState& t) { t.uninstall = true; t.phase = Phase::Done; });
    add(L"uninstall-declined", [](SetupState& t) { t.uninstall = true; t.choice = false; t.phase = Phase::Declined; });
    add(L"uninstall-failed", [](SetupState& t) {
        t.uninstall = true;
        t.phase = Phase::Failed;
        t.outcome.failed = Outcome::Step::EndMixbar;
    });
    bool ok = true;
    for (const int dpi : {96, 144, 192})
        for (const Named& n : all) ok = RenderState(full, n.name, n.state, dpi) && ok;
    return ok ? 0 : 3;
}

}  // namespace

}  // namespace mixbar::setup

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    using namespace mixbar;
    using namespace mixbar::setup;
    // Elevated, this runs from wherever it was downloaded to: no DLL is ever taken from there.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
    LocalFree(argv);

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int rc = 0;
    if (const auto request = ParseRequest(args)) {
        // No file of its own: an elevated program that writes into a folder of the user's can be made to write
        // elsewhere. What came of it is the exit code.
        rc = RunElevated(*request);
    } else if (const std::wstring* folder = Arg(args, L"--render")) {
        // --lang en|zh-CN, English unless it says otherwise.
        SetLanguage(LanguageArgument(args));
        rc = Render(*folder);
    } else {
        // Elevated, no log: the user's temp folder is the user's to point elsewhere.
        if (!Elevated()) LogInit(TempFolder() + L"MixbarSetup.log");
        // There are no settings yet, or none any more: it speaks the language Windows is displayed in, unless --lang says.
        const std::wstring display = DisplayLanguage();
        SetLanguage(Arg(args, L"--lang") ? LanguageArgument(args) : Resolve(LanguageChoice::Auto, display));
        Log(L"setup: Windows is displayed in %ls; the window is in %ls", display.empty() ? L"a language it does not say" : display.c_str(),
            CurrentLanguage() == Language::Chinese ? L"Chinese" : L"English");
        const bool uninstall = Flag(args, L"--uninstall");
        if (uninstall && Inside(logon_task::OwnPath(), RealPlaces().folder) && HandOverToCopy()) {
            rc = 0;
        } else {
            ui_thread::Init();
            SetupWindow window(uninstall);
            if (window.Open()) {
                MSG msg;
                while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
            } else {
                rc = 1;
            }
            ui_thread::Shutdown();
        }
    }
    CoUninitialize();
    return rc;
}
