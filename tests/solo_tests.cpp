#include <windows.h>

#include <fstream>
#include <iterator>

#include "check.h"
#include "fake_sessions.h"
#include "features/solo.h"

using namespace mixbar;

namespace {

constexpr wchar_t kGame[] = L"C:\\game.exe", kMusic[] = L"C:\\music.exe", kChat[] = L"C:\\chat.exe";
const HWND kWindow = reinterpret_cast<HWND>(0x1234);

// A Mixbar with nothing in it but Solo, and a state.json of its own. Kill and Restart are a crash and
// the next start; leaving the scope is an orderly exit.
struct Bench {
    Bench() {
        wchar_t dir[MAX_PATH], file[MAX_PATH];
        GetTempPathW(MAX_PATH, dir);
        GetTempFileNameW(dir, L"mxb", 0, file);
        path = file;
        DeleteFileW(file);
        Restart();
    }
    ~Bench() {
        actions.reset();
        DeleteFileW(path.c_str());
    }
    void Restart() {
        actions.reset();
        state = std::make_unique<Store>();
        state->Load(path);
        services = std::make_unique<Services>(Services{settings, *state, notices, shell});
        services->sectorsChanged = [this] { ++sectorsChanged; };
        actions = std::make_unique<Actions>();
        status = RegisterSolo(*services, *actions, sessions, [this](const std::wstring& p) { return p != uninstalled; });
        sessions->Pump();
    }
    // The process is gone from one moment to the next: nothing it would do on exit happens.
    void Kill() {
        const bool was = sessions->dead;
        sessions->dead = true;  // what the destructor tries comes to nothing
        const std::string file = File();
        actions.reset();
        std::ofstream(path, std::ios::binary) << file;
        sessions->dead = was;
    }
    void Press(DWORD pid, const wchar_t* program) {
        sessions->front = {pid, program, program};
        Solo().Run(kWindow);
        sessions->Pump();
    }
    // From here on, every mute must be in the file by the time it is carried out. Counts them in `mutes`.
    void CheckRecords() {
        sessions->beforeApply = [this](const std::vector<audio::Change>& changes) {
            const auto saved = json::Parse(File());
            for (const audio::Change& c : changes) {
                if (!*c.muted) continue;
                ++mutes;
                bool found = false;
                if (saved)
                    for (const json::Value& v : (*saved)[L"solo"][L"muted"].Items()) found |= v[L"instance"].AsString() == c.instance;
                CHECK(found);
            }
        };
    }
    SectorAction& Solo() { return *actions->Find(L"solo"); }
    bool On() { return Solo().Describe(kWindow).on; }
    std::string File() const {
        std::ifstream f(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(f), {}};
    }
    bool OwesNothing() const { return File().find("\"session\"") == std::string::npos; }

    std::wstring path, uninstalled;
    Store settings;
    std::unique_ptr<Store> state;
    FakeNotices notices;
    FakeShell shell;
    std::unique_ptr<Services> services;
    std::shared_ptr<FakeSessions> sessions = std::make_shared<FakeSessions>();
    std::shared_ptr<SoloStatus> status;
    std::unique_ptr<Actions> actions;
    int sectorsChanged = 0;
    int mutes = 0;
};

}  // namespace

TEST(SoloMutesEverybodyElseAndGivesItBack) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.sessions->Play(kMusic, 2, L"headset");
    b.sessions->PlaySystemSounds();
    b.Press(1, kGame);
    CHECK(b.On());
    CHECK(!b.sessions->Muted(1) && b.sessions->world[1].muted && b.sessions->world[2].muted);
    CHECK(b.sessions->world[3].muted);  // the system sounds are one of the others
    b.Press(1, kGame);
    CHECK(!b.On());
    for (const audio::Session& s : b.sessions->world) CHECK(!s.muted);
    CHECK(b.OwesNothing());
}

TEST(TheSectorShowsWhoseSoloItIs) {
    Bench b;
    b.sessions->Play(kGame, 1);
    wheel::Item item = b.Solo().Describe(kWindow);
    // Solo is written S, as on mixing desks, and not with the headphones, which are a kind of device.
    CHECK(!item.on && item.detail.empty() && item.iconText == kSoloIcon && !item.glyph);
    b.Press(1, kGame);
    item = b.Solo().Describe(nullptr);
    CHECK(item.on && item.detail == kGame && item.iconText == kSoloIcon && !item.glyph);
    CHECK(b.sectorsChanged == 1);
    // The card shows the program's picture, and Solo's letter where there is none.
    const ui::Notice& card = b.notices.shown.back();
    CHECK(card.text == L"Solo" && card.iconPath == kGame && card.iconText == kSoloIcon && !card.glyph);
}

TEST(WhatWasMutedBeforeSoloStaysMuted) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.sessions->Play(kChat, 3);
    b.sessions->MuteByHand(3, true);
    b.Press(1, kGame);
    b.Press(1, kGame);
    CHECK(!b.sessions->Muted(2));
    CHECK(b.sessions->Muted(3));
}

// Two windows of one player share an identifier, and only one of them was muted by us.
TEST(TheMutedOneOfTwoWindowsStaysMuted) {
    for (const bool mutedFirst : {true, false}) {
        Bench b;
        b.sessions->Play(kGame, 1);
        b.sessions->Play(kMusic, 2);
        b.sessions->Play(kMusic, 3);
        const DWORD muted = mutedFirst ? 2 : 3, heard = mutedFirst ? 3 : 2;
        b.sessions->MuteByHand(muted, true);
        b.Press(1, kGame);
        CHECK(b.sessions->Muted(heard));
        b.Press(1, kGame);
        CHECK(b.sessions->Muted(muted) && !b.sessions->Muted(heard));
        CHECK(b.OwesNothing());
    }
}

TEST(WhatTheUserUnmutesDuringSoloIsLeftAsTheyPutIt) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.sessions->Play(kChat, 3);
    b.Press(1, kGame);
    b.sessions->MuteByHand(2, false);
    b.sessions->Tell();
    b.sessions->Pump();
    CHECK(!b.sessions->Muted(2));  // not muted again
    // The program opens a second session: the user wants to hear it, so that one is left alone as well.
    b.sessions->Play(kMusic, 2, L"headset");
    b.sessions->Tell();
    b.sessions->Pump();
    CHECK(!b.sessions->world.back().muted);
    // They mute it again, and that too is their doing: it outlasts Solo.
    b.sessions->MuteByHand(2, true);
    b.sessions->Tell();
    b.Press(1, kGame);
    CHECK(b.sessions->Muted(2));
    CHECK(!b.sessions->Muted(3));
    CHECK(b.OwesNothing());
}

TEST(ANewcomerIsMutedAndRestoredWithTheRest) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.Press(1, kGame);
    b.sessions->Play(kMusic, 2);
    b.sessions->Tell();
    b.sessions->Pump();
    CHECK(b.sessions->Muted(2));
    b.Press(1, kGame);
    CHECK(!b.sessions->Muted(2));
}

// A second process of a program we muted starts with that mute. It is ours, not the user's.
TEST(ANewcomerThatInheritsOurMuteIsRestoredToo) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);
    CHECK(b.sessions->Play(kMusic, 3).muted);
    b.sessions->Tell();
    b.sessions->Pump();
    b.Press(1, kGame);
    CHECK(!b.sessions->Muted(2) && !b.sessions->Muted(3));
    // Also when it starts in the very moment Solo ends.
    b.Press(1, kGame);
    b.sessions->Play(kMusic, 4);
    b.Press(1, kGame);
    CHECK(!b.sessions->Muted(4));
}

TEST(ANewSessionOfTheTargetIsHeard) {
    Bench b;
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);  // it has no sound yet
    CHECK(b.On() && b.sessions->Muted(2));
    b.sessions->Play(kGame, 1);
    b.sessions->Play(L"C:\\webview.exe", 9).helperOf = {1};
    b.sessions->Tell();
    b.sessions->Pump();
    CHECK(!b.sessions->Muted(1) && !b.sessions->Muted(9));
}

TEST(SoloEndsFromAnyProgram) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);
    b.Press(2, kMusic);
    CHECK(!b.On());
    CHECK(!b.sessions->Muted(1) && !b.sessions->Muted(2));
}

// Ended and started again for the other program at once, before the first one's mutes were undone.
TEST(TheNextTargetIsFreedOfTheLastSolosMute) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);
    b.sessions->front = {2, kMusic, kMusic};
    b.Solo().Run(kWindow);
    b.Solo().Run(kWindow);
    b.sessions->Pump();
    CHECK(b.On() && b.sessions->Muted(1) && !b.sessions->Muted(2));
    b.Press(2, kMusic);
    CHECK(!b.sessions->Muted(1) && !b.sessions->Muted(2));
    CHECK(b.OwesNothing());
}

// A program that still has a mute of ours on file starts, silent, and is the one to be heard.
TEST(ATargetThatComesBackSilentIsHeard) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);
    b.sessions->Quit(2);
    b.Press(1, kGame);
    CHECK(b.sessions->Play(kMusic, 7).muted);
    b.Press(7, kMusic);
    CHECK(b.On() && !b.sessions->Muted(7) && b.sessions->Muted(1));
    b.Press(7, kMusic);
    CHECK(!b.sessions->Muted(7) && !b.sessions->Muted(1));
    CHECK(b.OwesNothing());
}

TEST(SoloEndsWhenItsTargetExits) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);
    b.sessions->Quit(1);
    b.sessions->Pump();
    CHECK(!b.On());
    CHECK(!b.sessions->Muted(2));
    CHECK(b.sessions->Subscribers() == 0);
}

TEST(SoloGoesOnWithAnotherWindowOfItsTarget) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kGame, 5);
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);
    b.sessions->Quit(1);
    b.sessions->Pump();
    CHECK(b.On() && b.sessions->Muted(2) && !b.sessions->Muted(5));
    b.sessions->Quit(5);
    b.sessions->Pump();
    CHECK(!b.On() && !b.sessions->Muted(2));
}

TEST(WhatToRestoreIsInTheFileBeforeAnythingIsMuted) {
    Bench b;
    b.CheckRecords();
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);
    b.sessions->Play(kChat, 3);  // and the same for a newcomer
    b.sessions->Tell();
    b.sessions->Pump();
    CHECK(b.mutes == 2);
}

TEST(SoloDoesNotStartWhenItCannotBeRecorded) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    CreateDirectoryW((b.path + L".tmp").c_str(), nullptr);  // the store cannot write its temporary file
    b.Press(1, kGame);
    RemoveDirectoryW((b.path + L".tmp").c_str());
    CHECK(!b.On() && !b.sessions->Muted(2) && b.sessions->applies == 0);
    CHECK(b.notices.shown.size() == 1 && b.notices.shown[0].tone == ui::Notice::Tone::Quiet);
    b.Press(1, kGame);
    CHECK(b.On() && b.sessions->Muted(2));
}

// The disk became full while Solo was on. Who comes now cannot be written down, so a crash would leave them silent.
TEST(ANewcomerThatCannotBeRecordedIsHeard) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);
    CreateDirectoryW((b.path + L".tmp").c_str(), nullptr);
    b.sessions->Play(kChat, 3);
    b.sessions->Pump();
    CHECK(b.On() && b.sessions->Muted(2) && !b.sessions->Muted(3));
    b.Kill();
    b.Restart();
    CHECK(!b.sessions->Muted(2) && !b.sessions->Muted(3));

    // With room again, the next news about the sessions has them muted.
    b.Press(1, kGame);
    CHECK(!b.On());
    RemoveDirectoryW((b.path + L".tmp").c_str());
    b.Press(1, kGame);
    CreateDirectoryW((b.path + L".tmp").c_str(), nullptr);
    b.sessions->Play(L"C:\\late.exe", 4);
    b.sessions->Pump();
    CHECK(b.On() && b.sessions->Muted(3) && !b.sessions->Muted(4));
    RemoveDirectoryW((b.path + L".tmp").c_str());
    b.sessions->Tell();
    b.sessions->Pump();
    CHECK(b.sessions->Muted(4));
    b.Press(1, kGame);
    CHECK(!b.sessions->Muted(2) && !b.sessions->Muted(3) && !b.sessions->Muted(4) && b.OwesNothing());
}

// Cut off in the middle of a record: those before it are there, and so is as much of it as is needed.
TEST(AFileThatWasCutOffStillRestores) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.sessions->Play(kChat, 3);
    b.Press(1, kGame);
    CHECK(b.sessions->Muted(2) && b.sessions->Muted(3));
    b.Kill();
    const std::string file = b.File();
    const size_t last = file.rfind("\"instance\"");
    CHECK(last != std::string::npos);
    std::ofstream(b.path, std::ios::binary) << file.substr(0, last + 14);
    b.Restart();
    CHECK(!b.sessions->Muted(2) && !b.sessions->Muted(3) && b.OwesNothing());
    DeleteFileW((b.path + L".bak").c_str());
}

TEST(AfterACrashTheNextStartRestores) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.sessions->Play(kChat, 3);
    b.sessions->MuteByHand(3, true);
    b.Press(1, kGame);
    b.Kill();
    CHECK(b.sessions->Muted(2));
    b.Restart();
    CHECK(!b.On());
    CHECK(!b.sessions->Muted(2) && b.sessions->Muted(3));
    CHECK(b.OwesNothing());
    CHECK(b.sessions->Subscribers() == 0);
}

TEST(AfterACrashTheMutedOneOfTwoWindowsStaysMuted) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.sessions->Play(kMusic, 3);
    b.sessions->MuteByHand(3, true);
    b.Press(1, kGame);
    b.Kill();
    b.Restart();
    CHECK(!b.sessions->Muted(2) && b.sessions->Muted(3));
}

// Windows would let the program start silent, weeks later perhaps.
TEST(AProgramThatIsNotRunningIsRestoredWhenItPlaysAgain) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);
    b.sessions->Quit(2);
    b.Press(1, kGame);
    CHECK(!b.On());
    CHECK(!b.OwesNothing());
    // Mixbar starts again in between, twice, once after a crash.
    b.Restart();
    b.Kill();
    b.Restart();
    CHECK(!b.OwesNothing());
    CHECK(b.sessions->Play(kMusic, 7).muted);
    b.sessions->Tell();
    b.sessions->Pump();
    CHECK(!b.sessions->Muted(7));
    CHECK(b.OwesNothing());
    CHECK(b.sessions->Subscribers() == 0);
}

TEST(AProgramThatRestartsDuringSoloIsRestoredOnce) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);
    b.sessions->Quit(2);
    b.sessions->Tell();
    b.sessions->Pump();
    b.sessions->Play(kMusic, 3);
    b.sessions->Tell();
    b.sessions->Pump();
    CHECK(b.sessions->Muted(3));
    b.Press(1, kGame);
    CHECK(!b.sessions->Muted(3));
    CHECK(b.OwesNothing());
}

TEST(UnmutingARestartedProgramByHandSettlesItsOldRecord) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);
    b.sessions->Quit(2);
    b.sessions->Play(kMusic, 3);
    b.sessions->Tell();
    b.sessions->Pump();
    b.sessions->MuteByHand(3, false);
    b.sessions->Tell();
    b.Press(1, kGame);
    CHECK(!b.sessions->Muted(3));
    CHECK(b.OwesNothing() && b.sessions->Subscribers() == 0);
}

TEST(AnUnpluggedDeviceIsRestoredWhenItComesBack) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2, L"headset");
    b.Press(1, kGame);
    b.sessions->Quit(2);  // its session went with the headset
    b.Press(1, kGame);
    b.sessions->Play(kMusic, 2, L"speakers");  // another device has its own volume and mute
    b.sessions->Tell();
    b.sessions->Pump();
    CHECK(!b.OwesNothing());
    b.sessions->Play(kMusic, 2, L"headset");
    b.sessions->Tell();
    b.sessions->Pump();
    CHECK(!b.sessions->world.back().muted && b.OwesNothing());
}

TEST(AnUninstalledProgramIsOwedNothing) {
    Bench b;
    b.sessions->Play(kGame, 1);
    // What counts is the executable that plays, because Windows files the mute under that one. It may be
    // a helper of a program that is still there: the WebView2 runtime moves with every update.
    b.sessions->Play(kMusic, 2).ownerPath = kChat;
    b.Press(1, kGame);
    b.sessions->Quit(2);
    b.Press(1, kGame);
    b.uninstalled = kMusic;
    b.Restart();
    CHECK(b.OwesNothing() && b.sessions->Subscribers() == 0);
}

TEST(ExitingMixbarEndsSolo) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);
    b.actions.reset();  // without another Pump: nothing comes back to the UI thread any more
    CHECK(!b.sessions->Muted(2));
    CHECK(b.OwesNothing());
}

TEST(WhenWindowsLogsOffMixbarComesBeforeWhomItHasMuted) {
    const auto level = [] {
        DWORD now = 0, flags = 0;
        return GetProcessShutdownParameters(&now, &flags) ? now : 0;
    };
    Bench b;
    b.sessions->Play(L"game", 1);
    b.sessions->Play(L"music", 2);
    const DWORD others = level();  // what every program has that does not ask for another
    b.Press(1, L"game");
    CHECK(b.On() && level() > others);
    b.Press(1, L"game");
    CHECK(!b.On() && level() == others);
    b.Press(1, L"game");
    b.actions.reset();
    CHECK(level() == others);
}

TEST(ExitingWhileTheAudioServiceHangsLeavesTheRecord) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.Press(1, kGame);
    b.sessions->dead = true;
    b.actions.reset();
    CHECK(b.sessions->Muted(2) && !b.OwesNothing());
    b.sessions->dead = false;
    b.Restart();
    CHECK(!b.sessions->Muted(2) && b.OwesNothing());
}

TEST(SoloListensOnlyWhileItIsOn) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    CHECK(b.sessions->Subscribers() == 0);
    b.Press(1, kGame);
    CHECK(b.sessions->Subscribers() == 1 && b.sessions->ends.size() == 1);
    b.Press(1, kGame);
    CHECK(b.sessions->Subscribers() == 0 && b.sessions->ends.empty());
}

// A list that was read before our mutes were carried out shows everybody unmuted. That is not the user.
TEST(AListFromBeforeOurChangeIsNotTheUsersDoing) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    const audio::Listing old = b.sessions->List();
    b.Press(1, kGame);
    b.sessions->Tell(old);
    b.Press(1, kGame);
    CHECK(!b.sessions->Muted(2));
}

TEST(SoloNeedsAProgramInFront) {
    Bench b;
    b.sessions->Play(kMusic, 2);
    b.sessions->front = {};
    b.Solo().Run(nullptr);
    b.sessions->Pump();
    CHECK(!b.On() && !b.sessions->Muted(2));
    CHECK(b.notices.shown.size() == 1 && b.notices.shown[0].tone == ui::Notice::Tone::Quiet);
    CHECK(b.sessions->Subscribers() == 0);
}

TEST(SoloWorksWithoutAnySession) {
    Bench b;
    b.Press(1, kGame);
    CHECK(b.On());
    b.sessions->Play(kMusic, 2);  // a device was plugged in, and somebody plays
    b.sessions->Tell();
    b.sessions->Pump();
    CHECK(b.sessions->Muted(2));
    b.Press(1, kGame);
    CHECK(!b.sessions->Muted(2));
}

TEST(SoloHoldsWithManySessions) {
    Bench b;
    b.sessions->Play(kGame, 1);
    for (DWORD i = 0; i < 30; ++i) b.sessions->Play(L"C:\\app" + std::to_wstring(i) + L".exe", 100 + i);
    for (DWORD i = 0; i < 30; i += 3) b.sessions->MuteByHand(100 + i, true);
    b.Press(1, kGame);
    for (DWORD i = 0; i < 30; ++i) CHECK(b.sessions->Muted(100 + i));
    b.Press(1, kGame);
    for (DWORD i = 0; i < 30; ++i) CHECK(b.sessions->Muted(100 + i) == (i % 3 == 0));
}

TEST(ADamagedRecordIsHarmless) {
    Bench b;
    b.Kill();
    std::ofstream(b.path, std::ios::binary) << R"({"solo":{"muted":[1,{"session":""},{"name":"x"}],"left":"no"}})";
    b.Restart();
    CHECK(!b.On() && b.sessions->Subscribers() == 0);
}

// ---- what others are told about it

TEST(SoloTellsWhoeverWatchesAndCanBeEndedFromThere) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    int told = 0;
    auto watch = b.status->Watch([&] { ++told; });
    CHECK(!b.status->On());
    b.status->End(kWindow);  // nothing to end
    CHECK(told == 0 && b.notices.shown.empty());

    b.Press(1, kGame);
    CHECK(told == 1 && b.status->On() && b.status->Target().pid == 1 && b.status->Target().path == kGame);
    b.status->End(kWindow);
    b.sessions->Pump();
    CHECK(told == 2 && !b.status->On() && !b.On() && !b.sessions->Muted(2) && b.OwesNothing());
    CHECK(b.notices.shown.size() == 2 && b.notices.shown[1].window == kWindow);

    // Its program exits.
    b.Press(1, kGame);
    b.sessions->Quit(1);
    b.sessions->Pump();
    CHECK(told == 4 && !b.status->On());

    watch.reset();
    b.sessions->Play(kGame, 3);
    b.Press(3, kGame);
    CHECK(told == 4 && b.status->On());
    // Windows shuts down: the sector goes first.
    const std::shared_ptr<SoloStatus> status = b.status;
    b.actions.reset();
    CHECK(!status->On());
    status->End(kWindow);
}

// ---- started for a program by name, as a strip of the volume panel does

TEST(SoloStartsAndEndsFromElsewhere) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.sessions->Play(kChat, 3);
    b.sessions->MuteByHand(3, true);
    b.sessions->PlaySystemSounds();
    int told = 0;
    const auto watch = b.status->Watch([&] { ++told; });
    b.status->Start(kMusic, kWindow);
    CHECK(!b.status->On());  // not before there is a list from now
    b.sessions->Pump();
    CHECK(b.On() && b.status->On() && told == 1 && b.sectorsChanged == 1);
    CHECK(b.status->Target().pid == 2 && b.status->Target().path == kMusic && b.status->Target().name == L"music.exe");
    CHECK(b.sessions->Muted(1) && !b.sessions->Muted(2) && b.sessions->Muted(3) && b.sessions->Muted(0));
    CHECK(b.notices.shown.size() == 1 && b.notices.shown[0].title == L"music.exe" && b.notices.shown[0].text == L"Solo" &&
          b.notices.shown[0].window == kWindow);
    // Who is silent because of it, and who because of the user.
    const std::vector<audio::Session>& w = b.sessions->world;
    CHECK(b.status->Silenced(w[0]) && !b.status->Silenced(w[1]) && !b.status->Silenced(w[2]) && b.status->Silenced(w[3]));
    CHECK(!b.status->Heard(w[0]) && b.status->Heard(w[1]) && !b.status->Heard(w[2]) && !b.status->Heard(w[3]));

    b.status->End(kWindow);
    b.sessions->Pump();
    CHECK(!b.On() && told == 2 && b.OwesNothing() && b.sessions->Subscribers() == 0);
    CHECK(!b.sessions->Muted(1) && !b.sessions->Muted(2) && b.sessions->Muted(3) && !b.sessions->Muted(0));
    CHECK(!b.status->Heard(w[1]) && !b.status->Silenced(w[2]));
    CHECK(b.notices.shown.size() == 2 && b.notices.shown[1].text == L"Solo 已关闭");
}

TEST(SoloGoesOverToAnotherProgram) {
    for (const bool fromTheWheel : {true, false}) {
        Bench b;
        b.sessions->Play(kGame, 1);
        b.sessions->Play(kMusic, 2);
        b.sessions->Play(kChat, 3);
        b.CheckRecords();
        if (fromTheWheel) {
            b.Press(1, kGame);
        } else {
            b.status->Start(kGame, kWindow);
            b.sessions->Pump();
        }
        CHECK(b.On() && !b.sessions->Muted(1) && b.sessions->Muted(2) && b.sessions->Muted(3));
        int told = 0;
        const auto watch = b.status->Watch([&] { ++told; });
        b.status->Start(kMusic, kWindow);
        b.sessions->Pump();
        CHECK(b.On() && told == 1 && b.status->Target().pid == 2);
        CHECK(b.sessions->Muted(1) && !b.sessions->Muted(2) && b.sessions->Muted(3) && b.mutes == 3);
        CHECK(b.sessions->ends.size() == 1 && b.sessions->ends.count(2));
        // The first one's exit is nobody's business any more.
        b.sessions->Quit(1);
        b.sessions->Pump();
        CHECK(b.On());
        b.sessions->Play(kGame, 4);
        b.sessions->Pump();
        CHECK(b.sessions->Muted(4));
        // And the wheel ends what a strip has started.
        b.Press(3, kChat);
        CHECK(!b.On() && !b.sessions->Muted(2) && !b.sessions->Muted(3) && !b.sessions->Muted(4));
        CHECK(b.OwesNothing() && b.sessions->Subscribers() == 0);
    }
}

// What the user did by hand under the first Solo is theirs under the second, and after it.
TEST(SoloThatGoesOverLeavesTheUsersMutesAlone) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.sessions->Play(kChat, 3);
    b.Press(1, kGame);
    b.sessions->MuteByHand(3, false);
    b.sessions->Pump();
    b.sessions->MuteByHand(3, true);
    b.sessions->Pump();
    CHECK(!b.status->Silenced(b.sessions->world[2]));
    b.status->Start(kMusic, kWindow);
    b.sessions->Pump();
    b.status->End(kWindow);
    b.sessions->Pump();
    CHECK(!b.sessions->Muted(1) && !b.sessions->Muted(2) && b.sessions->Muted(3) && b.OwesNothing());
}

// Two windows of an app that plays from a runtime all apps share: one strip, and neither window knows the other's helper.
TEST(SoloForAProgramIsForAllOfItsSessions) {
    constexpr wchar_t kApp[] = L"C:\\app.exe", kRuntime[] = L"C:\\webview.exe";
    Bench b;
    const auto helper = [&](DWORD pid, DWORD owner, const wchar_t* app) {
        audio::Session& s = b.sessions->Play(kRuntime, pid);
        s.owner = owner;
        s.helperOf = {owner};
        s.ownerPath = s.program = app;
    };
    helper(11, 1, kApp);
    helper(12, 2, kApp);
    helper(13, 3, kChat);  // the same executable plays, for somebody else
    b.sessions->Play(kApp, 1, L"headset");
    b.sessions->Play(kMusic, 4);
    b.status->Start(kApp, kWindow);
    b.sessions->Pump();
    CHECK(b.On() && !b.sessions->Muted(11) && !b.sessions->Muted(12) && !b.sessions->Muted(1));
    CHECK(b.sessions->Muted(13) && b.sessions->Muted(4));
    // It plays from yet another process.
    helper(14, 2, kApp);
    b.sessions->world.back().muted = false;
    b.sessions->Pump();
    CHECK(!b.sessions->Muted(14));
    // One window is closed, with what worked for it: the other goes on. Then that one too.
    b.sessions->Quit(11);
    b.sessions->Quit(1);
    b.sessions->Pump();
    CHECK(b.On() && b.status->Target().pid == 2 && !b.sessions->Muted(12) && b.sessions->Muted(4));
    b.sessions->Quit(12);
    b.sessions->Quit(14);
    b.sessions->Quit(2);
    b.sessions->Pump();
    CHECK(!b.On() && !b.sessions->Muted(4) && !b.sessions->Muted(13));
}

// The same executable plays for two apps, so Windows files their mutes under one identifier. What is heard of the one says
// nothing about the other.
TEST(TwoAppsThatPlayFromTheSameExecutableAreToldApart) {
    constexpr wchar_t kRuntime[] = L"C:\\webview.exe";
    for (const bool mutedByHand : {false, true}) {
        Bench b;
        b.CheckRecords();
        b.sessions->Play(kRuntime, 11).helperOf = {1};
        b.sessions->Play(kRuntime, 12).helperOf = {2};
        if (mutedByHand) b.sessions->MuteByHand(11, true);
        b.Press(1, kGame);
        CHECK(b.On() && b.sessions->Muted(11) == mutedByHand && b.sessions->Muted(12));
        b.sessions->Pump();
        CHECK(!b.OwesNothing() && b.sessions->Muted(11) == mutedByHand);
        b.Press(1, kGame);
        CHECK(!b.On() && b.sessions->Muted(11) == mutedByHand && !b.sessions->Muted(12) && b.OwesNothing());
    }
}

TEST(SoloForTheSystemSounds) {
    Bench b;
    b.sessions->Play(kMusic, 2);
    b.sessions->PlaySystemSounds();
    b.status->Start(L"system", kWindow);
    b.sessions->Pump();
    CHECK(b.On() && b.sessions->Muted(2) && !b.sessions->Muted(0) && b.sessions->ends.empty());
    b.status->End(kWindow);
    b.sessions->Pump();
    CHECK(!b.On() && !b.sessions->Muted(2));
}

TEST(SoloForAProgramThatHasJustGoneDoesNothing) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.status->Start(kChat, kWindow);
    b.sessions->Pump();
    CHECK(!b.On() && !b.sessions->Muted(1) && !b.sessions->Muted(2));
    CHECK(b.notices.shown.empty() && b.sessions->Subscribers() == 0);
    b.Press(1, kGame);
    b.status->Start(kChat, kWindow);  // and leaves the one there is alone
    b.sessions->Pump();
    CHECK(b.On() && b.status->Target().pid == 1 && !b.sessions->Muted(1) && b.sessions->Muted(2));
}

TEST(OfTwoStartsTheLastCounts) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.status->Start(kGame, kWindow);
    b.status->Start(kMusic, kWindow);
    b.sessions->Pump();
    CHECK(b.On() && b.sessions->Muted(1) && !b.sessions->Muted(2) && b.notices.shown.size() == 1);
    // Pressed on a strip, and released on the sector before that came to anything: off.
    b.status->Start(kGame, kWindow);
    b.Solo().Run(kWindow);
    b.sessions->Pump();
    CHECK(!b.On() && !b.sessions->Muted(1) && !b.sessions->Muted(2) && b.OwesNothing());
}

TEST(SoloFromElsewhereNeedsItsRecordToo) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.sessions->Play(kChat, 3);
    CreateDirectoryW((b.path + L".tmp").c_str(), nullptr);  // the store cannot write its temporary file
    b.status->Start(kGame, kWindow);
    b.sessions->Pump();
    CHECK(!b.On() && b.sessions->applies == 0 && b.notices.shown.back().text == L"Solo 开启失败");
    RemoveDirectoryW((b.path + L".tmp").c_str());
    b.status->Start(kGame, kWindow);
    b.sessions->Pump();
    CHECK(b.On() && b.sessions->Muted(2) && b.sessions->Muted(3));

    // It cannot go over to another without writing down who is silent now. Then nobody is.
    CreateDirectoryW((b.path + L".tmp").c_str(), nullptr);
    bool muted = false;
    b.sessions->beforeApply = [&](const std::vector<audio::Change>& changes) {
        for (const audio::Change& c : changes) muted |= *c.muted;
    };
    int told = 0;
    const auto watch = b.status->Watch([&] { ++told; });
    b.status->Start(kMusic, kWindow);
    b.sessions->Pump();
    CHECK(!muted && !b.On() && !b.status->On() && told == 1 && b.sessions->ends.empty());
    CHECK(!b.sessions->Muted(1) && !b.sessions->Muted(2) && !b.sessions->Muted(3));
    CHECK(b.notices.shown.back().text == L"Solo 开启失败" && b.notices.shown.back().title == L"music.exe");
    RemoveDirectoryW((b.path + L".tmp").c_str());
    b.Restart();
    CHECK(b.OwesNothing() && b.sessions->Subscribers() == 0);
}

TEST(ACrashDuringASoloThatWentOverIsRestored) {
    Bench b;
    b.sessions->Play(kGame, 1);
    b.sessions->Play(kMusic, 2);
    b.sessions->Play(kChat, 3);
    b.Press(1, kGame);
    b.status->Start(kMusic, kWindow);
    b.sessions->Pump();
    b.Kill();
    CHECK(b.sessions->Muted(1) && b.sessions->Muted(3));
    b.Restart();
    CHECK(!b.On() && !b.sessions->Muted(1) && !b.sessions->Muted(2) && !b.sessions->Muted(3) && b.OwesNothing());
}
