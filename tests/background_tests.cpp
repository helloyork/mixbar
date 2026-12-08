// What audio work in the background may rely on from one piece of work to the next.
#include <windows.h>
#include <objbase.h>

#include <thread>

#include "audio/background.h"
#include "check.h"

using namespace mixbar;

// A thread that has not initialised COM is in the multithreaded apartment exactly while there is one.
TEST(ComObjectsOutliveTheBackgroundWorkThatMadeThem) {
    const HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    audio::RunInBackground([done] { SetEvent(done); });
    CHECK(WaitForSingleObject(done, 5000) == WAIT_OBJECT_0);
    CloseHandle(done);
    Sleep(50);  // for the work's thread to leave COM

    HRESULT found = E_FAIL;
    APTTYPE type = APTTYPE_CURRENT;
    std::thread([&] {
        APTTYPEQUALIFIER qualifier;
        found = CoGetApartmentType(&type, &qualifier);
    }).join();
    CHECK(found == S_OK);
    CHECK(type == APTTYPE_MTA);
}
