// What recording decides without a sound card: when to try again, and when to give in.
#include "audio/capture.h"
#include "check.h"

using namespace mixbar::audio;

TEST(CaptureTriesAgainLessAndLessOften) {
    CHECK(RetryDelay(0) == 0 && RetryDelay(1) == 0);
    DWORD before = 0;
    for (int failures = 2; failures < 100; ++failures) {
        const DWORD delay = RetryDelay(failures);
        CHECK(delay >= 100 && delay <= 2000 && delay >= before);
        before = delay;
    }
    CHECK(before == 2000);
}

TEST(CaptureGivesInToWhoeverInsists) {
    Patience patience;
    Ticks now = 5 * kSecond;
    int times = 0;
    while (times < 100 && patience.Take(now)) ++times, now += kSecond / 1000;
    CHECK(times == 5);
    CHECK(!patience.Take(now + kSecond));
    // After a while it tries once more, and not five times.
    now += 11 * kSecond;
    CHECK(patience.Take(now));
    CHECK(!patience.Take(now));
    // Somebody who keeps at it for an hour is answered every ten seconds at most.
    times = 0;
    for (int i = 0; i < 3600 * 10; ++i) times += patience.Take(now += kSecond / 10);
    CHECK(times <= 361);
    // Left in peace for long enough, it is as patient as before.
    now += 3600 * kSecond;
    times = 0;
    while (times < 100 && patience.Take(now)) ++times;
    CHECK(times == 5);
}