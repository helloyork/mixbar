#include "features/panels/time_words.h"

#include <algorithm>
#include <cmath>

#include "core/log.h"
#include "core/tr.h"

namespace mixbar {

namespace {

// From whole seconds up. The smaller unit is left out where it says nothing.
std::wstring Whole(long long seconds) {
    if (seconds < 60) return Tr(Str::Seconds, seconds);
    const long long minutes = seconds / 60, hours = minutes / 60, days = hours / 24;
    if (minutes < 10) return seconds % 60 ? Tr(Str::MinutesAndSeconds, minutes, seconds % 60) : Tr(Str::Minutes, minutes);
    if (hours < 1) return Tr(Str::Minutes, minutes);
    if (days < 1) return minutes % 60 ? Tr(Str::HoursAndMinutes, hours, minutes % 60) : Tr(Str::Hours, hours);
    return hours % 24 ? Tr(Str::DaysAndHours, days, hours % 24) : Tr(Str::Days, days);
}

SYSTEMTIME Local(ULONGLONG fileTime) {
    const FILETIME ft{static_cast<DWORD>(fileTime), static_cast<DWORD>(fileTime >> 32)};
    SYSTEMTIME utc{}, local{};
    FileTimeToSystemTime(&ft, &utc);
    SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local);
    return local;
}

}  // namespace

std::wstring Lasted(double ms) {
    const long long tenths = std::max(1LL, std::llround(ms / 100));
    if (tenths < 100) return tenths % 10 ? Tr(Str::Seconds, Fmt(L"%lld.%lld", tenths / 10, tenths % 10)) : Tr(Str::Seconds, tenths / 10);
    return Whole(std::llround(ms / 1000));
}

std::wstring LastedSoFar(double ms) {
    return Whole(std::max(0LL, static_cast<long long>(std::floor(ms / 1000))));
}

std::wstring LastedRoughly(double ms) {
    const long long seconds = std::max(0LL, static_cast<long long>(std::floor(ms / 1000)));
    return Whole(seconds < 60 ? seconds : seconds / 60 * 60);
}

std::wstring Ago(double ms) {
    const long long seconds = static_cast<long long>(std::floor(ms / 1000));
    if (seconds < 1) return Tr(Str::JustNow);
    return seconds < 60 ? Tr(Str::SecondsAgo, seconds) : Tr(Str::MinuteAgo);
}

std::wstring MonthName(int month) {
    static constexpr Str kMonths[] = {Str::January, Str::February, Str::March,     Str::April,   Str::May,      Str::June,
                                      Str::July,    Str::August,   Str::September, Str::October, Str::November, Str::December};
    return Tr(kMonths[std::clamp(month, 1, 12) - 1]);
}

std::wstring OnTheDay(const SYSTEMTIME& then) {
    return Tr(Str::MonthDay, MonthName(then.wMonth), then.wDay);
}

std::wstring OnTheClock(const SYSTEMTIME& then, const SYSTEMTIME& now, bool seconds) {
    const bool today = then.wYear == now.wYear && then.wMonth == now.wMonth && then.wDay == now.wDay;
    const std::wstring time = seconds ? Fmt(L"%u:%02u:%02u", then.wHour, then.wMinute, then.wSecond)
                                      : Fmt(L"%u:%02u", then.wHour, then.wMinute);
    return today ? time : Tr(Str::MonthDayTime, MonthName(then.wMonth), then.wDay, time);
}

ClockTimes ClockAgo(double ms) {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    const ULONGLONG now = static_cast<ULONGLONG>(ft.dwHighDateTime) << 32 | ft.dwLowDateTime;
    return {Local(now), Local(now - static_cast<ULONGLONG>(std::max(0.0, ms) * 10000))};
}

SYSTEMTIME ClockAt(double seconds) {
    constexpr double kFrom1601 = 11644473600;
    return Local(static_cast<ULONGLONG>((std::max(0.0, seconds) + kFrom1601) * 1e7));
}

}  // namespace mixbar
