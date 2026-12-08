#include <string>

#include "check.h"
#include "fake_sessions.h"
#include "features/panels/listening.h"

using namespace mixbar;
using State = ProgramMutes::State;
using Who = std::shared_ptr<const audio::Source>;

namespace {

Who Named(const std::wstring& program) {
    return std::make_shared<audio::Source>(audio::Source{program, program, program});
}

// The rows, as 「ab(c)」: c has dropped out.
std::wstring Order(const std::vector<CalmRows::Row>& rows) {
    std::wstring all;
    for (const CalmRows::Row& r : rows) all += r.left < 0 ? r.who->program : L"(" + r.who->program + L")";
    return all;
}

std::vector<Who> These(const std::wstring& names) {
    std::vector<Who> all;
    for (wchar_t c : names) all.push_back(Named(std::wstring(1, c)));
    return all;
}

struct Bench {
    std::shared_ptr<FakeSessions> sessions = std::make_shared<FakeSessions>();
    FakeNotices notices;
    ProgramMutes mutes{sessions, notices};
    int changes = 0;
    void Watch() {
        mutes.Watch([this] { ++changes; });
    }
};

}  // namespace

TEST(LoudnessIsShownInEvenSteps) {
    CHECK(LoudnessShare(0) == 0);
    CHECK(LoudnessShare(1) == 1);
    CHECK(LoudnessShare(2) == 1);
    // Every 10 dB are as long as every other.
    const float step = LoudnessShare(1) - LoudnessShare(0.3162278f);
    CHECK(step > 0.1f);
    CHECK(std::abs(LoudnessShare(0.1f) - LoudnessShare(0.03162278f) - step) < 0.001f);
    // The softest that counts as a sound can still be told from silence.
    CHECK(LoudnessShare(audio::kAudible * 1.1f) > 0);
}

TEST(TwoPanelsShareOneRecord) {
    const auto sessions = std::make_shared<FakeSessions>();
    Listening listening(sessions);
    CHECK(!listening.Recording() && !listening.Shared());
    auto one = listening.Record({});
    CHECK(listening.Recording() && !listening.Shared());
    auto two = listening.Record({});
    CHECK(listening.Shared());
    CHECK(sessions->LevelSubscribers() == 1);
    one.reset();
    CHECK(listening.Recording() && !listening.Shared());
    two.reset();
    CHECK(!listening.Recording());
    CHECK(sessions->LevelSubscribers() == 0);
}

// ---------------------------------------------------------------- muting

TEST(MuteIsShownAtOnceAndComesTrue) {
    Bench b;
    b.sessions->Play(L"a", 1);
    b.sessions->Play(L"a", 2);
    b.sessions->Play(L"b", 3);
    b.Watch();
    CHECK(b.mutes.Of(L"a") == State::Unknown);
    b.sessions->Pump();
    CHECK(b.mutes.Of(L"a") == State::Heard && b.mutes.Of(L"none") == State::Gone);

    b.mutes.Toggle(Named(L"a"));
    CHECK(b.mutes.Of(L"a") == State::Muted && !b.sessions->Muted(1));
    b.sessions->Tell();  // a list from before the change
    CHECK(b.mutes.Of(L"a") == State::Muted);
    b.sessions->Pump();
    CHECK(b.mutes.Of(L"a") == State::Muted);
    CHECK(b.sessions->Muted(1) && b.sessions->Muted(2) && !b.sessions->Muted(3));

    b.mutes.Toggle(Named(L"a"));
    CHECK(b.mutes.Of(L"a") == State::Heard);
    b.sessions->Pump();
    CHECK(!b.sessions->Muted(1) && !b.sessions->Muted(2));
    CHECK(b.notices.shown.empty());
}

TEST(WhatIsMutedHereIsRememberedUntilItIsNot) {
    Bench b;
    b.sessions->Play(L"a", 1);
    b.sessions->Play(L"b", 2);
    b.sessions->MuteByHand(2, true);
    b.Watch();
    b.sessions->Pump();
    CHECK(b.mutes.MutedHere().empty());  // b was muted elsewhere: nobody here has to be able to take that back
    b.mutes.Toggle(Named(L"a"));
    b.sessions->Pump();
    CHECK(b.mutes.MutedHere().size() == 1 && b.mutes.MutedHere()[0]->program == L"a");

    // Out of sight and back: it is still muted, known before the first list.
    b.mutes.Unwatch();
    CHECK(b.sessions->Subscribers() == 0);
    b.Watch();
    CHECK(b.mutes.Of(L"a") == State::Muted && b.mutes.MutedHere().size() == 1);
    b.sessions->Pump();
    CHECK(b.mutes.MutedHere().size() == 1);

    // Somebody turns it on again in the volume mixer.
    b.sessions->MuteByHand(1, false);
    b.sessions->Pump();
    CHECK(b.mutes.Of(L"a") == State::Heard && b.mutes.MutedHere().empty());
}

TEST(AProgramThatExitedCannotBeMuted) {
    Bench b;
    b.sessions->Play(L"a", 1);
    b.Watch();
    b.sessions->Pump();
    b.sessions->Quit(1);
    b.sessions->Pump();
    CHECK(b.mutes.Of(L"a") == State::Gone);
    const int before = b.sessions->applies;
    b.mutes.Toggle(Named(L"a"));
    b.sessions->Pump();
    CHECK(b.sessions->applies == before && b.mutes.MutedHere().empty());
}

TEST(AMuteThatDoesNotWorkIsTakenBackAndTold) {
    Bench b;
    b.sessions->Play(L"a", 1);
    b.Watch();
    b.sessions->Pump();
    // Somebody turns it on again in the same instant.
    b.mutes.Toggle(Named(L"a"));
    b.sessions->beforeApply = [&](const auto&) { b.sessions->world[0].instance = L"another"; };
    b.sessions->Pump();
    CHECK(b.mutes.Of(L"a") == State::Heard);
    CHECK(b.notices.shown.size() == 1 && b.notices.shown[0].text == L"没能静音");
}

// ---------------------------------------------------------------- the order

TEST(RowsFollowTheRanking) {
    CalmRows rows(6000);
    CHECK(Order(rows.Arrange(These(L"ab"), {}, 0, false)) == L"ab");
    CHECK(Order(rows.Arrange(These(L"cba"), {}, 100, false)) == L"cba");
}

TEST(ARowThatDropsOutStaysInItsPlaceForAWhile) {
    CalmRows rows(6000);
    rows.Arrange(These(L"abc"), {}, 0, false);
    CHECK(Order(rows.Arrange(These(L"ac"), {}, 1000, false)) == L"a(b)c");
    CHECK(Order(rows.Arrange(These(L"ca"), {}, 2000, false)) == L"ca(b)");  // after the one it came after
    CHECK(Order(rows.Arrange(These(L"cab"), {}, 3000, false)) == L"cab");   // back: it counts from the start
    CHECK(Order(rows.Arrange(These(L"ca"), {}, 8000, false)) == L"ca(b)");
    CHECK(Order(rows.Arrange(These(L"ca"), {}, 13'999, false)) == L"ca(b)");
    CHECK(Order(rows.Arrange(These(L"ca"), {}, 14'000, false)) == L"ca");
}

TEST(NothingMovesUnderTheHand) {
    CalmRows rows(6000);
    rows.Arrange(These(L"abc"), {}, 0, false);
    CHECK(Order(rows.Arrange(These(L"dcb"), {}, 1000, true)) == L"(a)bcd");
    CHECK(Order(rows.Arrange(These(L"d"), {}, 60'000, true)) == L"(a)(b)(c)d");  // nor goes, for as long as it takes
    CHECK(Order(rows.Arrange(These(L"d"), {}, 60'100, false)) == L"(b)(c)d");
    CHECK(Order(rows.Arrange(These(L"d"), {}, 70'000, false)) == L"d");
}

TEST(MutedOnesStayAtTheEnd) {
    CalmRows rows(6000);
    const std::vector<Who> muted = These(L"a");
    rows.Arrange(These(L"abc"), {}, 0, false);
    CHECK(Order(rows.Arrange(These(L"bc"), muted, 1000, false)) == L"(a)bc");  // under the pointer, to be taken back
    CHECK(Order(rows.Arrange(These(L"bc"), muted, 10'000, false)) == L"bc(a)");
    CHECK(Order(rows.Arrange(These(L"bc"), muted, 1'000'000, false)) == L"bc(a)");
    CHECK(Order(rows.Arrange(These(L"bc"), {}, 1'000'100, false)) == L"bc");
}
