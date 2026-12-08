#include "audio/levels.h"

#include <windows.h>

namespace mixbar::audio {

double MeterClock() {
    static const double perMs = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f.QuadPart / 1000.0;
    }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart / perMs;
}

void MeterFollower::Read(double at, float heard, bool running, std::vector<Level>& out) {
    const bool audible = heard >= kAudible;
    if (running) {
        if (audible) out.push_back({at, heard, false});
        else if (audible_) out.push_back({at, 0, false});
        audible_ = audible;
        return;
    }
    if (audible_) {
        out.push_back({at, 0, true});
    } else if (audible && at - stopped_ > 1.5 * kMeterHoldMs) {
        // The stream came and went since the last reading, and its meter is still up.
        out.push_back({at, heard, false});
        out.push_back({at, 0, true});
    } else {
        return;  // silence, or the meter of a sound that has been dealt with
    }
    audible_ = false;
    stopped_ = at;
}

}  // namespace mixbar::audio
