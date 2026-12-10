#include "check.h"
#include "core/gpu.h"

using mixbar::gpu::Adapter;
using mixbar::gpu::HasDiscrete;
using mixbar::gpu::IsDiscrete;

namespace {

constexpr unsigned long long kMb = 1ull << 20, kGb = 1ull << 30;

// As DXGI describes some that are out there.
const Adapter kRtx4080{L"NVIDIA GeForce RTX 4080", 0x10DE, 0x2704, false, 16303 * kMb};
const Adapter kGt1030{L"NVIDIA GeForce GT 1030", 0x10DE, 0x1D01, false, 2007 * kMb};
const Adapter kRx6600{L"AMD Radeon RX 6600", 0x1002, 0x73FF, false, 8176 * kMb};
const Adapter kArcA750{L"Intel(R) Arc(TM) A750 Graphics", 0x8086, 0x56A1, false, 8096 * kMb};
const Adapter kUhd770{L"Intel(R) UHD Graphics 770", 0x8086, 0x4680, false, 128 * kMb};
const Adapter kIrisXe{L"Intel(R) Iris(R) Xe Graphics", 0x8086, 0x9A49, false, 128 * kMb};
const Adapter kRadeon780m{L"AMD Radeon 780M Graphics", 0x1002, 0x15BF, false, 512 * kMb};
const Adapter kRadeon680mTwoGb{L"AMD Radeon(TM) 680M", 0x1002, 0x1681, false, 2 * kGb};  // firmware set to 2 GB
const Adapter kBasicRender{L"Microsoft Basic Render Driver", 0x1414, 0x008C, true, 0};
const Adapter kBasicDisplay{L"Microsoft Basic Display Adapter", 0x1414, 0x008D, false, 0};
const Adapter kVmware{L"VMware SVGA 3D", 0x15AD, 0x0405, false, 8 * kGb};
const Adapter kVirtualBox{L"VirtualBox Graphics Adapter (WDDM)", 0x80EE, 0xBEEF, false, 256 * kMb};

}  // namespace

TEST(GpuDiscreteCardsAreDiscrete) {
    CHECK(IsDiscrete(kRtx4080));
    CHECK(IsDiscrete(kRx6600));
    CHECK(IsDiscrete(kArcA750));
}

// They have a little memory of their own too: a slice of the system's, set aside by the firmware.
TEST(GpuIntegratedGraphicsAreNot) {
    CHECK(!IsDiscrete(kUhd770));
    CHECK(!IsDiscrete(kIrisXe));
    CHECK(!IsDiscrete(kRadeon780m));
    CHECK(!IsDiscrete(kRadeon680mTwoGb));
}

// What the rule gets wrong on purpose: a small discrete card is asked about like integrated graphics. Asking once too
// often costs a click; not asking costs the battery.
TEST(GpuASmallDiscreteCardCountsAsIntegrated) {
    CHECK(!IsDiscrete(kGt1030));
    CHECK(IsDiscrete({L"just over", 0x10DE, 1, false, 2 * kGb + 1}));
}

TEST(GpuSoftwareAndVirtualAdaptersAreNot) {
    CHECK(!IsDiscrete(kBasicRender));
    CHECK(!IsDiscrete(kBasicDisplay));
    CHECK(!IsDiscrete(kVmware));  // whatever memory it is given
    CHECK(!IsDiscrete(kVirtualBox));
    // Hardware that says it is software is taken at its word.
    Adapter odd = kRtx4080;
    odd.software = true;
    CHECK(!IsDiscrete(odd));
    CHECK(mixbar::gpu::IsVirtual(0x15AD) && mixbar::gpu::IsVirtual(0x1414) && !mixbar::gpu::IsVirtual(0x10DE));
}

TEST(GpuAnyDiscreteOneInTheListCounts) {
    CHECK(!HasDiscrete({}));
    CHECK(!HasDiscrete({kBasicRender}));
    CHECK(!HasDiscrete({kUhd770, kBasicRender}));
    CHECK(!HasDiscrete({kVmware, kBasicRender}));  // a virtual machine
    CHECK(HasDiscrete({kIrisXe, kRtx4080, kBasicRender}));  // a laptop with both: the discrete one is listed second
    CHECK(HasDiscrete({kRtx4080, kRadeon780m, kBasicRender}));
}

TEST(GpuDescribesAnAdapterForTheLog) {
    CHECK(mixbar::gpu::Describe(kRtx4080) == L"NVIDIA GeForce RTX 4080 (10de:2704, 16303 MB)");
    CHECK(mixbar::gpu::Describe(kBasicRender) == L"Microsoft Basic Render Driver (1414:008c, 0 MB, software)");
}
