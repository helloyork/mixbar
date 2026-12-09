#include "check.h"
#include "features/panels/time_words.h"

using namespace mixbar;

TEST(LastedSpeaksOfTenthsWhileTheyMatter) {
    CHECK(Lasted(0) == L"0.1 秒");  // whoever was heard was heard for some time
    CHECK(Lasted(80) == L"0.1 秒");
    CHECK(Lasted(320) == L"0.3 秒");
    CHECK(Lasted(1000) == L"1 秒");
    CHECK(Lasted(1960) == L"2 秒");
    CHECK(Lasted(9940) == L"9.9 秒");
    CHECK(Lasted(9960) == L"10 秒");
    CHECK(Lasted(12400) == L"12 秒");
}

TEST(LastedLeavesOutWhatSaysNothing) {
    CHECK(Lasted(59'600) == L"1 分钟");
    CHECK(Lasted(80'000) == L"1 分 20 秒");
    CHECK(Lasted(12 * 60'000 + 34'000) == L"12 分钟");
    CHECK(Lasted(3'600'000) == L"1 小时");
    CHECK(Lasted(3'600'000 * 3.0 + 5 * 60'000) == L"3 小时 5 分");
    CHECK(Lasted(3'600'000 * 24.0) == L"1 天");
    CHECK(Lasted(3'600'000 * 51.0 + 60'000) == L"2 天 3 小时");
}

TEST(WhatStillGoesOnCountsWholeSecondsThatHavePassed) {
    CHECK(LastedSoFar(-5) == L"0 秒");
    CHECK(LastedSoFar(999) == L"0 秒");
    CHECK(LastedSoFar(8999) == L"8 秒");
    CHECK(LastedSoFar(59'999) == L"59 秒");
    CHECK(LastedSoFar(60'000) == L"1 分钟");
    CHECK(LastedSoFar(61'000) == L"1 分 1 秒");
}

TEST(ANumberForAGlanceHasNoSecondsAfterTheFirstMinute) {
    CHECK(LastedRoughly(-5) == L"0 秒");
    CHECK(LastedRoughly(36'900) == L"36 秒");
    CHECK(LastedRoughly(59'999) == L"59 秒");
    CHECK(LastedRoughly(80'000) == L"1 分钟");
    CHECK(LastedRoughly(12 * 60'000 + 34'000) == L"12 分钟");
    CHECK(LastedRoughly(65 * 60'000 + 34'000) == L"1 小时 5 分");
    CHECK(LastedRoughly(3'600'000 * 51.0 + 60'000) == L"2 天 3 小时");
}

TEST(AgoCountsWhatHasPassed) {
    CHECK(Ago(0) == L"刚刚");
    CHECK(Ago(999) == L"刚刚");
    CHECK(Ago(1000) == L"1 秒前");
    CHECK(Ago(12'900) == L"12 秒前");
    CHECK(Ago(59'999) == L"59 秒前");
    CHECK(Ago(60'000) == L"1 分钟前");
}

TEST(TheClockHasADateOnOtherDays) {
    const SYSTEMTIME now{2026, 12, 1, 7, 14, 3, 22, 0};
    CHECK(OnTheClock({2026, 12, 1, 7, 9, 5, 7, 0}, now, false) == L"9:05");
    CHECK(OnTheClock({2026, 12, 1, 7, 9, 5, 7, 0}, now, true) == L"9:05:07");
    CHECK(OnTheClock({2026, 12, 0, 6, 23, 59, 0, 0}, now, false) == L"12 月 6 日 23:59");
    CHECK(OnTheClock({2026, 11, 6, 7, 14, 3, 0, 0}, now, false) == L"11 月 7 日 14:03");
}

TEST(TheClockGoesBackByWhatItIsTold) {
    const auto seconds = [](const SYSTEMTIME& t) {
        FILETIME ft{};
        SystemTimeToFileTime(&t, &ft);
        return (static_cast<double>(ft.dwHighDateTime) * 4294967296.0 + ft.dwLowDateTime) / 1e7;
    };
    const ClockTimes t = ClockAgo(90'000);
    CHECK(seconds(t.now) - seconds(t.then) > 89.9 && seconds(t.now) - seconds(t.then) < 90.1);
    const double day = seconds(ClockAt(1'796'000'000 + 86'400)) - seconds(ClockAt(1'796'000'000));
    CHECK(day >= 82'800 && day <= 90'000);  // give or take an hour where summer time begins or ends
    CHECK(ClockAt(1'796'000'000).wYear == 2026);
}
