#include "core/logon_task.h"

#include <sddl.h>
#include <taskschd.h>
#include <wrl/client.h>

#include <vector>

#include "core/log.h"

namespace mixbar::logon_task {

using Microsoft::WRL::ComPtr;

namespace {

std::wstring Escape(const std::wstring& text) {
    std::wstring out;
    for (const wchar_t c : text) {
        switch (c) {
        case L'&': out += L"&amp;"; break;
        case L'<': out += L"&lt;"; break;
        case L'>': out += L"&gt;"; break;
        case L'"': out += L"&quot;"; break;
        case L'\'': out += L"&apos;"; break;
        default: out += c;
        }
    }
    return out;
}

std::wstring Unescape(const std::wstring& text) {
    static const std::pair<const wchar_t*, wchar_t> kEntities[] = {
        {L"&amp;", L'&'}, {L"&lt;", L'<'}, {L"&gt;", L'>'}, {L"&quot;", L'"'}, {L"&apos;", L'\''}};
    std::wstring out;
    for (size_t i = 0; i < text.size();) {
        bool replaced = false;
        if (text[i] == L'&')
            for (const auto& [entity, c] : kEntities)
                if (text.compare(i, wcslen(entity), entity) == 0) {
                    out += c;
                    i += wcslen(entity);
                    replaced = true;
                    break;
                }
        if (!replaced) out += text[i++];
    }
    return out;
}

// The part of `xml` inside the first element `name` (which may have attributes), or nothing.
std::optional<std::wstring> Inside(const std::wstring& xml, const std::wstring& name) {
    for (size_t at = xml.find(L"<" + name); at != std::wstring::npos; at = xml.find(L"<" + name, at + 1)) {
        const size_t after = at + 1 + name.size();
        if (after >= xml.size() || (xml[after] != L'>' && xml[after] != L' ' && xml[after] != L'/')) continue;
        const size_t open = xml.find(L'>', after);
        if (open == std::wstring::npos) return std::nullopt;
        if (xml[open - 1] == L'/') return std::wstring();  // <Name/>
        const size_t close = xml.find(L"</" + name + L">", open);
        if (close == std::wstring::npos) return std::nullopt;
        return xml.substr(open + 1, close - open - 1);
    }
    return std::nullopt;
}

std::wstring Trim(const std::wstring& s) {
    const size_t a = s.find_first_not_of(L" \t\r\n");
    if (a == std::wstring::npos) return {};
    return s.substr(a, s.find_last_not_of(L" \t\r\n") - a + 1);
}

std::wstring Text(const std::wstring& xml, const std::wstring& name) {
    const auto inside = Inside(xml, name);
    return inside ? Unescape(Trim(*inside)) : std::wstring();
}

bool SameSid(const std::wstring& a, const std::wstring& b) { return !a.empty() && _wcsicmp(a.c_str(), b.c_str()) == 0; }

// A SID as text for an account name that Task Scheduler wrote instead ("PC\user"); the text itself if it is one.
std::wstring SidFor(const std::wstring& user) {
    if (user.starts_with(L"S-1-") || user.empty()) return user;
    BYTE sid[SECURITY_MAX_SID_SIZE];
    DWORD size = sizeof(sid), domainSize = 256;
    wchar_t domain[256];
    SID_NAME_USE use;
    if (!LookupAccountNameW(nullptr, user.c_str(), sid, &size, domain, &domainSize, &use)) return user;
    PWSTR text = nullptr;
    if (!ConvertSidToStringSidW(sid, &text)) return user;
    std::wstring out = text;
    LocalFree(text);
    return out;
}

class Bstr {
public:
    explicit Bstr(const std::wstring& s) : b_(SysAllocString(s.c_str())) {}
    ~Bstr() { SysFreeString(b_); }
    Bstr(const Bstr&) = delete;
    Bstr& operator=(const Bstr&) = delete;
    operator BSTR() const { return b_; }

private:
    BSTR b_;
};

VARIANT Empty() {
    VARIANT v;
    VariantInit(&v);
    return v;
}

class RealScheduler : public Scheduler {
public:
    std::optional<Found> Read() override {
        ComPtr<IRegisteredTask> task;
        if (FAILED(Task(&task))) return std::nullopt;
        BSTR xml = nullptr;
        if (FAILED(task->get_Xml(&xml)) || !xml) return std::nullopt;
        std::optional<Found> found = Parse(xml);
        SysFreeString(xml);
        if (found) found->user = SidFor(found->user);
        return found;
    }

    HRESULT Register(const Definition& definition) override {
        ComPtr<ITaskFolder> root;
        HRESULT hr = Root(&root);
        if (FAILED(hr)) return hr;
        const Bstr name(kName), xml(Xml(definition)), access(Access(definition.user));
        VARIANT sddl = Empty();
        sddl.vt = VT_BSTR;
        sddl.bstrVal = access;
        ComPtr<IRegisteredTask> registered;
        hr = root->RegisterTask(name, xml, TASK_CREATE_OR_UPDATE, Empty(), Empty(), TASK_LOGON_INTERACTIVE_TOKEN, sddl,
                                &registered);
        if (FAILED(hr)) Log(L"task: could not register %ls (0x%08X)", kName, static_cast<unsigned>(hr));
        return hr;
    }

    HRESULT Remove() override {
        ComPtr<ITaskFolder> root;
        HRESULT hr = Root(&root);
        if (FAILED(hr)) return hr;
        hr = root->DeleteTask(Bstr(kName), 0);
        return hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ? S_OK : hr;
    }

    HRESULT Run() override {
        ComPtr<IRegisteredTask> task;
        HRESULT hr = Task(&task);
        if (FAILED(hr)) return hr;
        ComPtr<IRunningTask> running;
        return task->Run(Empty(), &running);
    }

private:
    HRESULT Root(ComPtr<ITaskFolder>* root) {
        if (!service_) {
            HRESULT hr = CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&service_));
            if (SUCCEEDED(hr)) hr = service_->Connect(Empty(), Empty(), Empty(), Empty());
            if (FAILED(hr)) {
                service_.Reset();
                return hr;
            }
        }
        return service_->GetFolder(Bstr(L"\\"), root->ReleaseAndGetAddressOf());
    }

    HRESULT Task(ComPtr<IRegisteredTask>* task) {
        ComPtr<ITaskFolder> root;
        const HRESULT hr = Root(&root);
        return FAILED(hr) ? hr : root->GetTask(Bstr(kName), task->ReleaseAndGetAddressOf());
    }

    ComPtr<ITaskService> service_;
};

}  // namespace

std::wstring Xml(const Definition& d) {
    const std::wstring user = Escape(d.user);
    return L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
           L"<Task version=\"1.3\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\r\n"
           L"  <RegistrationInfo>\r\n"
           L"    <Description>Mixbar</Description>\r\n"
           L"    <URI>\\Mixbar</URI>\r\n"
           L"  </RegistrationInfo>\r\n"
           L"  <Principals>\r\n"
           L"    <Principal id=\"Author\">\r\n"
           L"      <UserId>" + user + L"</UserId>\r\n"
           L"      <LogonType>InteractiveToken</LogonType>\r\n"
           L"      <RunLevel>HighestAvailable</RunLevel>\r\n"
           L"    </Principal>\r\n"
           L"  </Principals>\r\n"
           L"  <Settings>\r\n"
           L"    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>\r\n"
           L"    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>\r\n"
           L"    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>\r\n"
           L"    <AllowStartOnDemand>true</AllowStartOnDemand>\r\n"
           L"    <Enabled>true</Enabled>\r\n"
           L"    <IdleSettings>\r\n"
           L"      <StopOnIdleEnd>false</StopOnIdleEnd>\r\n"
           L"      <RestartOnIdle>false</RestartOnIdle>\r\n"
           L"    </IdleSettings>\r\n"
           L"    <ExecutionTimeLimit>PT0S</ExecutionTimeLimit>\r\n"
           L"    <Priority>4</Priority>\r\n"
           L"  </Settings>\r\n"
           L"  <Triggers>\r\n"
           L"    <LogonTrigger>\r\n"
           L"      <Enabled>" + std::wstring(d.atLogon ? L"true" : L"false") + L"</Enabled>\r\n"
           L"      <UserId>" + user + L"</UserId>\r\n"
           L"    </LogonTrigger>\r\n"
           L"  </Triggers>\r\n"
           L"  <Actions Context=\"Author\">\r\n"
           L"    <Exec>\r\n"
           L"      <Command>" + Escape(d.command) + L"</Command>\r\n"
           L"      <WorkingDirectory>" + Escape(d.folder) + L"</WorkingDirectory>\r\n"
           L"    </Exec>\r\n"
           L"  </Actions>\r\n"
           L"</Task>\r\n";
}

std::wstring Access(const std::wstring& user) {
    // FA: everything; FRFX: read it and run it.
    return L"D:(A;;FA;;;BA)(A;;FA;;;SY)(A;;FRFX;;;" + user + L")";
}

std::optional<Found> Parse(const std::wstring& xml) {
    const auto exec = Inside(xml, L"Exec");
    const auto principal = Inside(xml, L"Principal");
    if (!exec || !principal) return std::nullopt;
    Found found;
    found.user = Text(*principal, L"UserId");
    found.command = Text(*exec, L"Command");
    // Task Scheduler keeps quotes round a command if they were given.
    if (found.command.size() >= 2 && found.command.front() == L'"' && found.command.back() == L'"')
        found.command = found.command.substr(1, found.command.size() - 2);
    found.folder = Text(*exec, L"WorkingDirectory");
    if (const auto trigger = Inside(xml, L"LogonTrigger")) found.atLogon = Text(*trigger, L"Enabled") != L"false";
    if (found.command.empty()) return std::nullopt;
    return found;
}

std::unique_ptr<Scheduler> OpenScheduler() { return std::make_unique<RealScheduler>(); }

HRESULT SetAtLogon(Scheduler& scheduler, bool on) {
    const std::optional<Found> task = scheduler.Read();
    if (!task) return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    return scheduler.Register({task->user, task->command, task->folder, on});
}

Start Decide(const Situation& s, std::wstring* why) {
    const auto answer = [why](const wchar_t* reason, Start start) {
        if (why) *why = reason;
        return start;
    };
    if (s.arguments) return answer(L"it was started with arguments, for a check", Start::Here);
    if (s.token == Token::Elevated) return answer(L"it is elevated already", Start::Here);
    if (s.token == Token::Plain) return answer(L"this user has no higher rights for the task to give", Start::Here);
    if (s.othersRunning) return answer(L"another Mixbar is running", Start::Here);
    if (!s.task) return answer(L"there is no task", Start::Here);
    if (!SameSid(s.task->user, s.user)) return answer(L"the task is another user's", Start::Here);
    if (!SamePath(s.task->command, s.self)) return answer(L"the task runs another mixbar.exe", Start::Here);
    return answer(L"the task starts it with full rights", Start::ThroughTask);
}

Token OwnToken() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return Token::Plain;
    TOKEN_ELEVATION_TYPE type = TokenElevationTypeDefault;
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    GetTokenInformation(token, TokenElevationType, &type, sizeof(type), &size);
    GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    if (type == TokenElevationTypeFull || elevation.TokenIsElevated) return Token::Elevated;
    return type == TokenElevationTypeLimited ? Token::Limited : Token::Plain;
}

std::wstring OwnSid() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    std::vector<BYTE> buffer(256);
    DWORD size = 0;
    std::wstring out;
    if (!GetTokenInformation(token, TokenUser, buffer.data(), static_cast<DWORD>(buffer.size()), &size) &&
        GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        buffer.resize(size);
        if (!GetTokenInformation(token, TokenUser, buffer.data(), size, &size)) buffer.clear();
    }
    PWSTR text = nullptr;
    if (!buffer.empty() && ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &text)) {
        out = text;
        LocalFree(text);
    }
    CloseHandle(token);
    return out;
}

std::wstring OwnPath() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (n < path.size()) {
            path.resize(n);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

bool SamePath(const std::wstring& a, const std::wstring& b) {
    const auto same = [](const std::wstring& x, const std::wstring& y) {
        return CompareStringOrdinal(x.c_str(), static_cast<int>(x.size()), y.c_str(), static_cast<int>(y.size()), TRUE) == CSTR_EQUAL;
    };
    if (a.empty() || b.empty()) return false;
    if (same(a, b)) return true;
    const auto longForm = [](const std::wstring& p) {
        wchar_t out[MAX_PATH * 2];
        const DWORD n = GetLongPathNameW(p.c_str(), out, static_cast<DWORD>(std::size(out)));
        return n && n < std::size(out) ? std::wstring(out, n) : p;
    };
    return same(longForm(a), longForm(b));
}

}  // namespace mixbar::logon_task
