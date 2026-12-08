#include "audio/policy_config.h"

#include <wrl/client.h>

#include "core/reach.h"

namespace mixbar::audio {

namespace {

// CPolicyConfigClient, in AudioSes.dll: the object Windows' own sound settings set defaults through.
// Neither the class nor the interface is in any SDK header. The layout below is the one that has been
// passed around since Windows 7; EarTrumpet (IPolicyConfigWin7 in its sources) and SoundSwitch switch
// devices with it on Windows 10 and 11. Some builds of Windows 10 from 2015 and 2016 are said to have
// answered to other IIDs; they are older than anything Mixbar runs on, and fail here like any Windows
// without the interface.
constexpr CLSID kPolicyConfigClient = {0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}};

// Only SetDefaultEndpoint is ever called. The methods before it are here to put it in its place in
// the table; their parameters are left out, because nothing may call them through this declaration.
struct __declspec(uuid("f8679f50-850a-41cf-9c72-430f290290c8")) __declspec(novtable) IPolicyConfig : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR deviceId, ERole role) = 0;
};

// A Windows that kept the IID and changed what is behind it would break COM's own rules, but nobody
// promised anything about this one. If the call runs into memory that is not there, that is a failure
// to switch and not the end of Mixbar. Apart from its caller because a function with __try cannot
// hold objects that need destroying.
HRESULT CallGuarded(IPolicyConfig* policy, PCWSTR deviceId, ERole role) {
    __try {
        return policy->SetDefaultEndpoint(deviceId, role);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return HRESULT_FROM_WIN32(ERROR_INVALID_FUNCTION);
    }
}

}  // namespace

HRESULT SetDefaultEndpoint(const std::wstring& deviceId, ERole role, const std::function<HRESULT(PCWSTR, ERole)>& call) {
    if (!MayChangeOutput(L"the default output device")) return E_ACCESSDENIED;
    if (call) return call(deviceId.c_str(), role);
    Microsoft::WRL::ComPtr<IPolicyConfig> policy;
    const HRESULT hr = CoCreateInstance(kPolicyConfigClient, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&policy));
    if (FAILED(hr)) return hr;  // this Windows has no such class, or the class no such interface
    return CallGuarded(policy.Get(), deviceId.c_str(), role);
}

}  // namespace mixbar::audio
