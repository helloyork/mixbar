#include "features/panels/time_words.h"

#include <algorithm>
#include <cmath>

#include "core/log.h"

namespace mixbar {

namespace {

// From whole seconds up. The smaller unit is left out where it says nothing.
std::wstring Whole(long long seconds) {
    if (seconds < 60) return Fmt(L"%lld 秒", seconds);
    const long long minutes = seconds / 60, hours = minutes / 60, days = hours / 24;
    if (minutes < 10) return seconds % 60 ? Fmt(L"%lld 分 %lld 秒", minutes, seconds % 60) : Fmt(L"%lld 分钟", minutes);
    if (hours < 1) return Fmt(L"%lld 分钟", minutes);
    if (days < 1) return minutes % 60 ? Fmt(L"%lld 小时 %lld 分钟", hours, minutes % 60) : Fmt(L"%lld 小时", hours);
    return hours % 24 ? Fmt(L"%lld 天 %lld 小时", days, hours % 24) : Fmt(L"%lld 天", days);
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
    if (tenths < 100) return tenths % 10 ? Fmt(L"%lld.%lld 秒", tenths / 10, tenths % 10) : Fmt(L"%lld 秒", tenths / 10);
    return Whole(std::llround(ms / 1000));
}

std::wstring LastedSoFar(double ms) {
    return Whole(std::max(0LL, static_cast<long long>(std::floor(ms / 1000))));
}

std::wstring Ago(double ms) {
    const long long seconds = static_cast<long long>(std::floor(ms / 1000));
    if (seconds < 1) return L"刚刚";
    if (seconds < 60) return Fmt(L"%lld 秒前", seconds);
    if (seconds < 3600) return Fmt(L"%lld 分钟前", seconds / 60);
    return Fmt(L"%lld 小时前", seconds / 3600);
}

std::wstring OnTheClock(const SYSTEMTIME& then, const SYSTEMTIME& now, bool seconds) {
    const bool today = then.wYear == now.wYear && then.wMonth == now.wMonth && then.wDay == now.wDay;
    const std::wstring time = seconds ? Fmt(L"%u:%02u:%02u", then.wHour, then.wMinute, then.wSecond)
                                      : Fmt(L"%u:%02u", then.wHour, then.wMinute);
    return today ? time : Fmt(L"%u 月 %u 日 ", then.wMonth, then.wDay) + time;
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
