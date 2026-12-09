// Times in the words of the interface, for the panels that tell when something was heard. Pure, but for the clock and the
// time zone in ClockAgo and ClockAt.
#pragma once

#include <windows.h>

#include <string>

namespace mixbar {

// How long something took: 「0.3 秒」「12 秒」「1 分 20 秒」「12 分钟」「3 小时 5 分」「2 天 3 小时」.
std::wstring Lasted(double ms);
// The same in whole seconds that have passed: for the lengths of recordings.
std::wstring LastedSoFar(double ms);
// And without the seconds after the first minute, for a number to be read at a glance: 「36 秒」「1 分钟」「12 分钟」.
std::wstring LastedRoughly(double ms);
// How long ago, for something in the last minute: 「刚刚」 within the last second, then 「12 秒前」, and 「1 分钟前」.
std::wstring Ago(double ms);

// The time on the clock, with the date if that was another day: 「14:03」, 「14:03:22」 with seconds,
// 「12 月 6 日 14:03」. Both are local times.
std::wstring OnTheClock(const SYSTEMTIME& then, const SYSTEMTIME& now, bool seconds);

// The local time now, and so many milliseconds before it.
struct ClockTimes {
    SYSTEMTIME now{}, then{};
};
ClockTimes ClockAgo(double ms);
// The local time at a moment given in seconds since 1970.
SYSTEMTIME ClockAt(double seconds);

}  // namespace mixbar
