// Runs every TEST, or only those whose name contains the first argument.
//
// Each test begins in Chinese: most of them were written when Mixbar spoke nothing else, and compare what it says with
// Chinese text. Those about English say so with a SpeakingIn of their own.
#include <cstring>

#include "check.h"
#include "core/language.h"

int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int run = 0, failed = 0;
    for (const check::Case& c : check::Cases()) {
        if (filter && !std::strstr(c.name, filter)) continue;
        const int before = check::Failures();
        mixbar::SetLanguage(mixbar::Language::Chinese);
        c.run();
        ++run;
        const bool ok = check::Failures() == before;
        if (!ok) ++failed;
        std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", c.name);
    }
    std::printf("%d tests, %d failed\n", run, failed);
    return failed ? 1 : 0;
}
