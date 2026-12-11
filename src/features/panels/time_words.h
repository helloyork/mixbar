// Times in the words of the interface, in the language of the moment, for the panels that tell when something was heard.
// Pure, but for the clock and the time zone in ClockAgo and ClockAt.
#pragma once

#include <windows.h>

#include <string>

namespace mixbar {

// How long something took: "0.3 s", "12 s", "1 min 20 s", "12 min", "3 h 5 min", "2 d 3 h"; in Chinese 「0.3 秒」
// 「1 分 20 秒」「12 分钟」「3 小时 5 分」.
std::wstring Lasted(double ms);
// The same in whole seconds that have passed: for the lengths of recordings.
std::wstring LastedSoFar(double ms);
// And without the seconds after the first minute, for a number to be read at a glance: "36 s", "1 min", "12 min".
std::wstring LastedRoughly(double ms);
// How long ago, for something in the last minute: "Just now" within the last second, then "12 s ago", and "1 min ago".
std::wstring Ago(double ms);

// The time on the clock, with the date if that was another day: "14:03", "14:03:22" with seconds, "Dec 6, 14:03"
// (「12 月 6 日 14:03」). Both are local times.
std::wstring OnTheClock(const SYSTEMTIME& then, const SYSTEMTIME& now, bool seconds);
// The day alone: "Dec 6", 「12 月 6 日」.
std::wstring OnTheDay(const SYSTEMTIME& then);
// "Jan" to "Dec", 「1 月」 to 「12 月」, for 1 to 12.
std::wstring MonthName(int month);

// The local time now, and so many milliseconds before it.
struct ClockTimes {
    SYSTEMTIME now{}, then{};
};
ClockTimes ClockAgo(double ms);
// The local time at a moment given in seconds since 1970.
SYSTEMTIME ClockAt(double seconds);

}  // namespace mixbar
