#include "core/gpu.h"

#include <windows.h>

#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>

#include "core/log.h"

namespace mixbar::gpu {

namespace {

constexpr uint64_t kDiscreteMemory = 2ull << 30;  // more than this

}  // namespace

bool IsVirtual(uint32_t vendor) {
    switch (vendor) {
    case 0x1414:  // Microsoft: the Basic Render Driver, the Basic Display Adapter, Hyper-V's
    case 0x15AD:  // VMware
    case 0x80EE:  // VirtualBox
    case 0x1AB8:  // Parallels
    case 0x1AF4:  // virtio (QEMU)
    case 0x1B36:  // Red Hat (QEMU)
    case 0x1234:  // QEMU's standard VGA
    case 0x5853:  // Citrix, Xen
        return true;
    default:
        return false;
    }
}

bool IsDiscrete(const Adapter& adapter) {
    return !adapter.software && !IsVirtual(adapter.vendor) && adapter.dedicated > kDiscreteMemory;
}

bool HasDiscrete(const std::vector<Adapter>& adapters) {
    return std::any_of(adapters.begin(), adapters.end(), IsDiscrete);
}

std::wstring Describe(const Adapter& adapter) {
    return Fmt(L"%ls (%04x:%04x, %llu MB%ls)", adapter.name.c_str(), adapter.vendor, adapter.device, adapter.dedicated >> 20,
               adapter.software ? L", software" : L"");
}

std::vector<Adapter> ListAdapters() {
    std::vector<Adapter> adapters;
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return adapters;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc))) continue;
        adapters.push_back({.name = desc.Description,
                            .vendor = desc.VendorId,
                            .device = desc.DeviceId,
                            .software = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0,
                            .dedicated = desc.DedicatedVideoMemory});
    }
    return adapters;
}

}  // namespace mixbar::gpu
