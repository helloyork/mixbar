// Runs every TEST, or only those whose name contains the first argument.
#include <cstring>

#include "check.h"

int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int run = 0, failed = 0;
    for (const check::Case& c : check::Cases()) {
        if (filter && !std::strstr(c.name, filter)) continue;
        const int before = check::Failures();
        c.run();
        ++run;
        const bool ok = check::Failures() == before;
        if (!ok) ++failed;
        std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", c.name);
    }
    std::printf("%d tests, %d failed\n", run, failed);
    return failed ? 1 : 0;
}
