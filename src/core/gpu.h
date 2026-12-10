// What graphics hardware the computer has, as far as Mixbar's choices depend on it: whether there is a discrete GPU.
//
// A blurred background is drawn by DWM for every frame while it is on screen. With a GPU of its own that is next to
// nothing; on the integrated graphics of a laptop it is work the GPU and the battery feel, so Mixbar asks before it
// turns one on there.
//
// The answer comes from DXGI's list of adapters, which needs no driver loaded into the process. DXGI does not say
// which adapter is integrated, so the rule is about memory: integrated graphics report a slice of the system's memory
// as their own (Intel 128 MB, AMD 512 MB unless the firmware is set to more), and discrete GPUs have more than 2 GB
// nearly without exception. What the rule gets wrong: an AMD processor whose firmware gives its graphics more than
// 2 GB counts as discrete, and a discrete GPU with 2 GB or less does not.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mixbar::gpu {

// One entry of DXGI's list.
struct Adapter {
    std::wstring name;
    uint32_t vendor = 0, device = 0;  // PCI ids
    bool software = false;            // DXGI_ADAPTER_FLAG_SOFTWARE: WARP, the Basic Render Driver
    uint64_t dedicated = 0;           // DedicatedVideoMemory, in bytes
};

// The PCI vendors of graphics adapters that a virtual machine or Windows itself provides. They are drawn by the host's
// GPU or by the processor, never by one of this computer's own, so they are not discrete whatever memory they report.
bool IsVirtual(uint32_t vendor);

// Whether it is a discrete GPU: hardware, not virtual, with more than 2 GB of memory of its own.
bool IsDiscrete(const Adapter& adapter);
// Whether any of them is. False for none.
bool HasDiscrete(const std::vector<Adapter>& adapters);

// "NVIDIA GeForce RTX 4080 (10de:2704, 16303 MB)", for the log.
std::wstring Describe(const Adapter& adapter);

// The adapters as DXGI lists them now, the one that drives the main display first. Empty when DXGI cannot be asked.
// Takes a few milliseconds; from any thread.
std::vector<Adapter> ListAdapters();

}  // namespace mixbar::gpu
