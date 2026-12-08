// Making a device the default one. Windows has no documented way to do this; what it uses itself is
// in policy_config.cpp and nowhere else.
#pragma once

#include <windows.h>
#include <mmdeviceapi.h>

#include <string>

namespace mixbar::audio {

// Makes the device the default for one role. Blocks; the calling thread must have COM initialised.
// A failure code means that this Windows has no such interface or that it refused. Success only means
// that the call was accepted: read the default back to know (SetDefaultOutput in devices.h does).
HRESULT SetDefaultEndpoint(const std::wstring& deviceId, ERole role);

}  // namespace mixbar::audio
