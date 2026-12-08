#include "audio/background.h"

#include <windows.h>
#include <objbase.h>

#include <memory>

namespace mixbar::audio {

namespace {

using Work = std::function<void()>;

// Work leaves COM objects behind for later work to use or let go of: a registration with the audio
// service, say. They are only good for as long as the multithreaded apartment they belong to, and a
// thread that leaves it as the last one ends it and unloads their code. So it is kept from the first
// piece of work until the process ends.
void KeepApartment() {
    [[maybe_unused]] static const HRESULT kept = [] {
        CO_MTA_USAGE_COOKIE cookie;
        return CoIncrementMTAUsage(&cookie);
    }();
}

void Run(std::unique_ptr<Work> work) {
    KeepApartment();
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    (*work)();
    work.reset();  // what it captured may be COM objects: let go of them while COM is still there
    if (SUCCEEDED(com)) CoUninitialize();
}

void CALLBACK OnPoolThread(PTP_CALLBACK_INSTANCE instance, void* context) {
    CallbackMayRunLong(instance);  // so that the pool does not keep other work waiting behind this
    Run(std::unique_ptr<Work>(static_cast<Work*>(context)));
}

}  // namespace

void RunInBackground(std::function<void()> work) {
    auto owned = std::make_unique<Work>(std::move(work));
    if (TrySubmitThreadpoolCallback(OnPoolThread, owned.get(), nullptr)) {
        (void)owned.release();
        return;
    }
    Run(std::move(owned));  // no memory for a work item: late is better than never
}

}  // namespace mixbar::audio
