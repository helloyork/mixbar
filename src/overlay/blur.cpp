#include "overlay/blur.h"

#include "core/log.h"

namespace mixbar::overlay {

namespace {

// As user32 has them; the names are those used wherever this is written about.
enum AccentState : int {
    ACCENT_DISABLED = 0,
    ACCENT_ENABLE_BLURBEHIND = 3,  // a plain blur. 4 (acrylic) adds a tint and noise, and lags while windows move on 10
};
struct AccentPolicy {
    int state = ACCENT_DISABLED;
    int flags = 0;
    DWORD gradient = 0;  // AABBGGRR, only for the kinds with a tint
    int animation = 0;
};
constexpr int WCA_ACCENT_POLICY = 19;
struct CompositionData {
    int attribute;
    void* data;
    SIZE_T size;
};
using CompositionCall = BOOL(WINAPI*)(HWND, CompositionData*);

CompositionCall Find(const char* name) {
    return reinterpret_cast<CompositionCall>(GetProcAddress(GetModuleHandleW(L"user32.dll"), name));
}

}  // namespace

bool SetBlurBehind(HWND window, bool on, std::wstring* why) {
    static const CompositionCall set = Find("SetWindowCompositionAttribute");
    static const CompositionCall get = Find("GetWindowCompositionAttribute");
    if (!set) {
        *why = L"user32 has no SetWindowCompositionAttribute";
        return false;
    }
    if (!window) {
        *why = L"there is no window";
        return false;
    }
    AccentPolicy policy{.state = on ? ACCENT_ENABLE_BLURBEHIND : ACCENT_DISABLED};
    CompositionData data{WCA_ACCENT_POLICY, &policy, sizeof(policy)};
    if (!set(window, &data)) {
        *why = Fmt(L"SetWindowCompositionAttribute failed (%lu)", GetLastError());
        return false;
    }
    // What Windows keeps is what it will draw. A system that took the call but kept something else has changed it.
    AccentPolicy kept{.state = -1};
    CompositionData back{WCA_ACCENT_POLICY, &kept, sizeof(kept)};
    if (get && get(window, &back) && kept.state != policy.state) {
        *why = Fmt(L"Windows kept accent state %d instead of %d", kept.state, policy.state);
        return false;
    }
    return true;
}

}  // namespace mixbar::overlay
