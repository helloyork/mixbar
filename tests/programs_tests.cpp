#include <map>

#include "audio/programs.h"
#include "audio/sessions.h"
#include "check.h"
#include "core/language.h"
#include "core/start.h"

using namespace mixbar::audio;

namespace {

struct FakeProcesses : ProcessFacts {
    std::map<DWORD, Process> all;
    std::optional<Process> Find(DWORD pid) override {
        const auto it = all.find(pid);
        return it == all.end() ? std::nullopt : std::optional<Process>(it->second);
    }
};

constexpr bool kWindow = true, kNoWindow = false;

Session Playing(DWORD pid, const std::wstring& path) {
    Session s;
    s.pid = s.owner = pid;
    s.path = s.ownerPath = s.program = path;
    s.instance = path + L"|" + std::to_wstring(pid);
    s.name = path;
    return s;
}

Session SystemSounds(const std::wstring& device) {
    Session s;
    s.instance = device;
    s.program = L"system";
    s.name = L"系统声音";
    s.system = true;
    return s;
}

}  // namespace

// Chrome: the audio service has no window and the same executable as the browser that started it.
TEST(ABrowsersHelperAnswersToTheBrowser) {
    FakeProcesses p;
    p.all[1] = {0, 10, L"C:\\Windows\\explorer.exe", kWindow};
    p.all[2] = {1, 20, L"C:\\chrome\\chrome.exe", kWindow};
    p.all[3] = {2, 30, L"C:\\chrome\\chrome.exe", kNoWindow};
    CHECK(HelperOf(p, 3) == std::vector<DWORD>{2});
    CHECK(OwnerOf(p, 3) == 2);
    CHECK(HelperOf(p, 2).empty() && OwnerOf(p, 2) == 2);
}

TEST(AWebViewAnswersToTheAppAroundIt) {
    FakeProcesses p;
    p.all[2] = {1, 20, L"C:\\Program Files\\WindowsApps\\Teams\\ms-teams.exe", kWindow};
    p.all[3] = {2, 30, L"C:\\Program Files (x86)\\Microsoft\\EdgeWebView\\msedgewebview2.exe", kNoWindow};
    p.all[4] = {3, 40, L"C:\\Program Files (x86)\\Microsoft\\EdgeWebView\\msedgewebview2.exe", kNoWindow};
    CHECK((HelperOf(p, 4) == std::vector<DWORD>{3, 2}));
    CHECK(OwnerOf(p, 4) == 2);
    p.all[2].window = kNoWindow;  // closed to the tray: still the same program
    CHECK(OwnerOf(p, 4) == 2);
}

TEST(AHelperFromTheProgramsOwnFolderIsPartOfIt) {
    FakeProcesses p;
    p.all[2] = {1, 20, L"C:\\Apps\\Player\\player.exe", kWindow};
    p.all[3] = {2, 30, L"c:\\apps\\player\\bin\\engine.exe", kNoWindow};
    CHECK(OwnerOf(p, 3) == 2);
    // A folder that only begins the same is another program's.
    p.all[4] = {2, 30, L"C:\\Apps\\PlayerTools\\engine.exe", kNoWindow};
    CHECK(OwnerOf(p, 4) == 4);
}

// It works for the terminal, so muting the terminal reaches it, but in a list it has its own name.
TEST(APlayerStartedFromATerminalIsItsOwnProgram) {
    FakeProcesses p;
    p.all[2] = {1, 20, L"C:\\Program Files\\WindowsApps\\Terminal\\WindowsTerminal.exe", kWindow};
    p.all[3] = {2, 30, L"C:\\Windows\\System32\\cmd.exe", kNoWindow};
    p.all[4] = {3, 40, L"C:\\Tools\\mpv.exe", kNoWindow};
    CHECK((HelperOf(p, 4) == std::vector<DWORD>{3, 2}));
    CHECK(OwnerOf(p, 4) == 4);
}

TEST(AGameIsNotAHelperOfItsLauncher) {
    FakeProcesses p;
    p.all[2] = {1, 20, L"C:\\Steam\\steam.exe", kWindow};
    p.all[3] = {2, 30, L"C:\\Steam\\steamapps\\common\\Game\\game.exe", kWindow};
    p.all[4] = {3, 40, L"C:\\Steam\\steamapps\\common\\Game\\sound.exe", kNoWindow};
    CHECK(HelperOf(p, 3).empty() && OwnerOf(p, 3) == 3);
    CHECK(HelperOf(p, 4) == std::vector<DWORD>{3});  // and the launcher is not reached through the game
    CHECK(OwnerOf(p, 4) == 3);
}

TEST(NothingIsAHelperOfExplorer) {
    FakeProcesses p;
    p.all[1] = {0, 10, L"C:\\Windows\\explorer.exe", kWindow};
    p.all[2] = {1, 20, L"C:\\Music\\tray.exe", kNoWindow};  // a player closed to the tray
    CHECK(HelperOf(p, 2).empty() && OwnerOf(p, 2) == 2);
}

TEST(AReusedParentIdIsNotAParent) {
    FakeProcesses p;
    p.all[2] = {1, 99, L"C:\\Other\\other.exe", kWindow};  // started after its supposed child
    p.all[3] = {2, 30, L"C:\\Other\\helper.exe", kNoWindow};
    CHECK(HelperOf(p, 3).empty() && OwnerOf(p, 3) == 3);
    // A parent that is gone, and ids that ended up in a circle.
    p.all[4] = {77, 30, L"C:\\a.exe", kNoWindow};
    CHECK(HelperOf(p, 4).empty());
    p.all[5] = {6, 0, L"C:\\b.exe", kNoWindow};
    p.all[6] = {5, 0, L"C:\\b.exe", kNoWindow};
    CHECK(HelperOf(p, 5).size() < 100);
}

TEST(SessionsAreGroupedByProgram) {
    std::vector<Session> s = {SystemSounds(L"speakers"), Playing(2, L"chrome"), Playing(5, L"music"), Playing(3, L"chrome"),
                              SystemSounds(L"headset")};
    s[1].volume = 0.5f, s[1].peak = 0.1f, s[1].muted = true;
    s[3].volume = 0.8f, s[3].peak = 0.3f, s[3].active = true;
    s[2].muted = true;
    const std::vector<Program> p = GroupByProgram(s);
    CHECK(p.size() == 3);
    CHECK(p[0].key == L"chrome" && p[0].pid == 2 && (p[0].sessions == std::vector<size_t>{1, 3}));
    CHECK(p[0].volume == 0.8f && p[0].peak == 0.3f && p[0].active);
    CHECK(!p[0].muted);  // one of its sessions can be heard
    CHECK(p[1].key == L"music" && p[1].muted && !p[1].active);
    CHECK(p[2].system && p[2].name == L"系统声音" && p[2].path.empty());  // last, one for all devices
    CHECK((p[2].sessions == std::vector<size_t>{0, 4}));
    CHECK(GroupByProgram({}).empty());
}

// A session keeps the name it got when it was found; the names Mixbar makes up follow the language chosen since.
TEST(MadeUpNamesFollowTheLanguage) {
    Session unseen = Playing(7, L"");
    unseen.name = L"进程 7";
    std::vector<Session> s = {SystemSounds(L"speakers"), Playing(2, L"chrome"), unseen};
    mixbar::SpeakingIn english(mixbar::Language::English);
    RetellNames(s);
    CHECK(s[0].name == L"System sounds");
    CHECK(s[1].name == L"chrome");  // the name of its file stays
    CHECK(s[2].name == L"Process 7");
    CHECK(GroupByProgram(s).back().name == L"System sounds");
}

TEST(AProgramsSessionsAreThoseOfItsExecutable) {
    std::vector<Session> s = {Playing(2, L"C:\\chrome.exe"), Playing(3, L"c:\\CHROME.exe"), Playing(4, L"C:\\music.exe")};
    s[2].helperOf = {9};
    const Target chrome{9, L"C:\\chrome.exe", L"Chrome"};
    // It has sessions of its own, so a helper's are left out.
    CHECK((SessionsOf(chrome, s) == std::vector<size_t>{0, 1}));
    // Without a readable path, the process alone decides.
    CHECK((SessionsOf({4, L"", L""}, s) == std::vector<size_t>{2}));
}

TEST(HelpersStandInForAProgramWithoutSessions) {
    std::vector<Session> s = {Playing(3, L"C:\\webview.exe"), Playing(4, L"C:\\music.exe")};
    s[0].helperOf = {8, 2};
    CHECK((SessionsOf({2, L"C:\\teams.exe", L"Teams"}, s) == std::vector<size_t>{0}));
    CHECK(SessionsOf({5, L"C:\\silent.exe", L"Silent"}, s).empty());
    CHECK(SessionsOf({}, s).empty());
}

TEST(SystemSoundsAreNobodysSession) {
    std::vector<Session> s = {SystemSounds(L"speakers")};
    s[0].pid = 2;  // whoever Windows may name as playing them
    CHECK(SessionsOf({2, L"", L""}, s).empty());
    CHECK(!BelongsTo({2, L"", L""}, s[0]));
}

TEST(AFileWithoutADescriptionGoesByItsName) {
    CHECK(FriendlyName(L"C:\\nowhere\\Some Player.EXE") == L"Some Player");
    CHECK(FriendlyName(L"C:\\nowhere\\tool.bin") == L"tool.bin");
}

TEST(AProgramFromAPackageIsKnownByItsFolder) {
    namespace start = mixbar::start;
    using start::PackageOf;
    CHECK(PackageOf(L"C:\\Program Files\\WindowsApps\\Some.Player_11.2510.7.0_x64__8wekyb3d8bbwe\\Some.Player.exe") == L"Some.Player_11.2510.7.0_x64__8wekyb3d8bbwe");
    CHECK(PackageOf(L"D:\\windowsapps\\Game_1.0.0.0_x86_en_abc\\bin\\game.exe") == L"Game_1.0.0.0_x86_en_abc");
    // The commands in the user's profile lie in folders by family, and beside them.
    CHECK(PackageOf(L"C:\\Users\\a\\AppData\\Local\\Microsoft\\WindowsApps\\Some.Player_8wekyb3d8bbwe\\play.exe").empty());
    CHECK(PackageOf(L"C:\\Users\\a\\AppData\\Local\\Microsoft\\WindowsApps\\play.exe").empty());
    CHECK(PackageOf(L"C:\\Program Files\\Some Player\\player.exe").empty() && PackageOf(L"").empty());
    // One that is not installed: by its file, as any other.
    const std::wstring gone = L"C:\\Program Files\\WindowsApps\\Mixbar.Nothing_1.0.0.0_x64__8wekyb3d8bbwe\\Nothing.exe";
    CHECK(start::IdOf(gone).empty() && FriendlyName(gone) == L"Nothing");
}

TEST(NoWindowIsNoProgram) {
    CHECK(!ProgramOfWindow(nullptr));
}
