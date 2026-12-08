// What something costs, measured in the running program and written to the log. For the check modes of the command
// line; nothing else uses it.
#pragma once

#include <string>
#include <vector>

namespace mixbar::measure {

double Milliseconds();     // of a clock that runs on, to take differences
double CpuMilliseconds();  // that this process has used until now
// That this thread has run until now. On a busy machine a step takes longer than that: the thread waits for a
// processor, or for the software renderer. The first call takes 10 ms.
double ThreadMilliseconds();

// What the process holds: memory, handles, GDI and USER objects, threads.
struct Held {
    double privateMb = 0;
    unsigned long handles = 0, gdi = 0, user = 0, threads = 0;
};
Held Now();

// These write lines that begin with "check: ".
void LogHeld(const wchar_t* when);
void LogTimes(const std::wstring& what, std::vector<double> milliseconds);  // median, 95 % and worst

}  // namespace mixbar::measure
