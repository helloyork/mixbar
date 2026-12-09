#include <windows.h>

#include "check.h"
#include "fake_sessions.h"
#include "features/mute.h"

using namespace mixbar;

namespace {

constexpr wchar_t kMusic[] = L"C:\\music.exe", kChat[] = L"C:\\chat.exe";
const HWND kOne = reinterpret_cast<HWND>(0x1111), kOther = reinterpret_cast<HWND>(0x2222);

struct Bench {
    Bench() {
        services.sectorsChanged = [this] { ++sectorsChanged; };
        RegisterMute(services, actions, sessions);
    }
    SectorAction& Mute() { return *actions.Find(L"mute.foreground"); }
    void Press(const audio::Target& front) {
        sessions->front = front;
        Mute().Run(kOne);
        sessions->Pump();
    }
    ui::Notice::Tone LastTone() const { return notices.shown.back().tone; }

    Store settings, state;
    FakeNotices notices;
    FakeShell shell;
    Services services{settings, state, notices, shell};
    std::shared_ptr<FakeSessions> sessions = std::make_shared<FakeSessions>();
    Actions actions;
    int sectorsChanged = 0;
};

const audio::Target kMusicInFront{2, kMusic, L"Music"};

}  // namespace

TEST(MuteTogglesTheProgramInFront) {
    Bench b;
    b.sessions->Play(kMusic, 2);
    b.sessions->Play(kMusic, 3);  // its helper, or a second window
    b.sessions->Play(kChat, 4);
    b.Press(kMusicInFront);
    CHECK(b.sessions->Muted(2) && b.sessions->Muted(3) && !b.sessions->Muted(4));
    CHECK(b.LastTone() == ui::Notice::Tone::Off && b.notices.shown.back().title == L"Music");
    CHECK(b.notices.shown.back().text == L"已静音");
    b.Press(kMusicInFront);
    CHECK(!b.sessions->Muted(2) && !b.sessions->Muted(3));
    CHECK(b.LastTone() == ui::Notice::Tone::Plain && b.notices.shown.back().text == L"已取消静音");
}

TEST(AProgramThatIsPartlyMutedIsMutedFirst) {
    Bench b;
    b.sessions->Play(kMusic, 2);
    b.sessions->Play(kMusic, 3);
    b.sessions->MuteByHand(3, true);
    b.Press(kMusicInFront);
    CHECK(b.sessions->Muted(2) && b.sessions->Muted(3));
}

TEST(MuteSaysWhenThereIsNothingToMute) {
    Bench b;
    b.sessions->Play(kChat, 4);
    b.Press(kMusicInFront);
    CHECK(b.notices.shown.size() == 1 && b.LastTone() == ui::Notice::Tone::Quiet);
    CHECK(b.notices.shown.back().title == L"Music" && b.notices.shown.back().text == L"未使用音频");
    b.Press({});
    CHECK(b.notices.shown.size() == 2 && b.LastTone() == ui::Notice::Tone::Quiet);
    CHECK(b.notices.shown.back().title == L"无前台应用" && b.notices.shown.back().text.empty());
    CHECK(b.sessions->applies == 0);
}

TEST(MuteNeverTouchesTheSystemSounds) {
    Bench b;
    b.sessions->PlaySystemSounds();
    b.Press(kMusicInFront);
    CHECK(!b.sessions->world[0].muted && b.sessions->applies == 0);
}

TEST(TheMuteSectorShowsWhetherTheProgramIsMuted) {
    Bench b;
    b.sessions->Play(kMusic, 2);
    b.sessions->MuteByHand(2, true);
    b.sessions->front = kMusicInFront;
    CHECK(!b.Mute().Describe(kOne).on);  // nothing is known yet
    b.sessions->Pump();
    CHECK(b.sectorsChanged == 1);
    CHECK(b.Mute().Describe(kOne).on);
    // Asking again, for whatever reason, looks nothing up.
    CHECK(b.sessions->reads == 1);
}

TEST(AnAnswerForAnotherWindowIsNotShown) {
    Bench b;
    b.sessions->Play(kMusic, 2);
    b.sessions->Play(kChat, 4);
    b.sessions->MuteByHand(2, true);
    b.sessions->fronts[kOne] = kMusicInFront;
    b.sessions->fronts[kOther] = {4, kChat, L"Chat"};
    b.Mute().Describe(kOne);
    b.Mute().Dismiss();  // the wheel closes before the answer is there
    b.sessions->Pump();
    CHECK(b.sectorsChanged == 0);
    // It opens over another program while the answer about the first is still on its way, with and
    // without word that it had closed in between.
    for (const bool dismissed : {true, false}) {
        b.Mute().Describe(kOne);
        if (dismissed) b.Mute().Dismiss();
        CHECK(!b.Mute().Describe(kOther).on);
        b.sessions->Pump();
        CHECK(!b.Mute().Describe(kOther).on);
        CHECK(b.sectorsChanged == 0);
        b.Mute().Dismiss();
    }
}

TEST(WhatWasKnownIsForgottenWhenTheWheelCloses) {
    Bench b;
    b.sessions->Play(kMusic, 2);
    b.sessions->MuteByHand(2, true);
    b.sessions->front = kMusicInFront;
    b.Mute().Describe(kOne);
    b.sessions->Pump();
    CHECK(b.Mute().Describe(kOne).on);
    b.Mute().Dismiss();
    b.sessions->MuteByHand(2, false);
    CHECK(!b.Mute().Describe(kOne).on);
    b.sessions->Pump();
    CHECK(!b.Mute().Describe(kOne).on);
}
