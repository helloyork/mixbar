// A minimal test harness: TEST(name) { CHECK(cond); }. No dependencies, one executable.
#pragma once

#include <cstdio>
#include <vector>

namespace check {

struct Case {
    const char* name;
    void (*run)();
};

inline std::vector<Case>& Cases() {
    static std::vector<Case> cases;
    return cases;
}

inline int& Failures() {
    static int failures = 0;
    return failures;
}

struct Register {
    Register(const char* name, void (*run)()) { Cases().push_back({name, run}); }
};

}  // namespace check

#define TEST(name)                                                   \
    static void test_##name();                                       \
    static const check::Register register_##name(#name, test_##name); \
    static void test_##name()

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            ++check::Failures();                                                         \
            std::printf("    FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
        }                                                                                \
    } while (0)
