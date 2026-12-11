#include "check.h"
#include "app/tray.h"

using namespace mixbar;

TEST(TrayMarkIsWhiteOnTheDarkTaskbar) {
    CHECK(MarkForTaskbar(0) == TrayMark::White);
    // Windows 10 before 1903 has no light taskbar and no value.
    CHECK(MarkForTaskbar(std::nullopt) == TrayMark::White);
}

TEST(TrayMarkIsBlackOnTheLightTaskbar) {
    CHECK(MarkForTaskbar(1) == TrayMark::Black);
}

TEST(OnlyTheModeChangeMakesTheTrayLookAgain) {
    CHECK(SaysModeChanged(L"ImmersiveColorSet"));
    CHECK(SaysModeChanged(L"immersivecolorset"));
    CHECK(!SaysModeChanged(nullptr));  // a SystemParametersInfo change without a name
    CHECK(!SaysModeChanged(L""));
    CHECK(!SaysModeChanged(L"WindowMetrics"));
    CHECK(!SaysModeChanged(L"Environment"));
}
