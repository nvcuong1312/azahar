// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/arm/arm_interface.h"
#include "core/arm/jm_aot/cpu_context.h"

namespace Core::JmAot {
namespace {
constexpr std::uint32_t FlagMask = 0xF80F0020;
}

void CpuContext::Capture(const ARM_Interface& cpu) {
    abi = {};
    for (int i = 0; i < 15; ++i) {
        abi.r[i] = cpu.GetReg(i);
    }
    abi.r[15] = cpu.GetPC();
    const auto cpsr = cpu.GetCPSR();
    abi.n = (cpsr >> 31) & 1;
    abi.z = (cpsr >> 30) & 1;
    abi.c = (cpsr >> 29) & 1;
    abi.v = (cpsr >> 28) & 1;
    abi.q = (cpsr >> 27) & 1;
    abi.ge = (cpsr >> 16) & 15;
    abi.thumb = (cpsr >> 5) & 1;
    abi.tls = cpu.GetCP15Register(CP15_THREAD_URO);
    for (int i = 0; i < 64; ++i) {
        vfp[i] = cpu.GetVFPReg(i);
    }
    fpscr = cpu.GetVFPSystemReg(VFP_FPSCR);
    abi.vfp = vfp.data();
    abi.fpscr = &fpscr;
}

void CpuContext::Restore(ARM_Interface& cpu) const {
    for (int i = 0; i < 15; ++i) {
        cpu.SetReg(i, abi.r[i]);
    }
    const auto flags = (std::uint32_t(abi.n & 1) << 31) |
                       (std::uint32_t(abi.z & 1) << 30) |
                       (std::uint32_t(abi.c & 1) << 29) |
                       (std::uint32_t(abi.v & 1) << 28) |
                       (std::uint32_t(abi.q & 1) << 27) |
                       (std::uint32_t(abi.ge & 15) << 16) |
                       (std::uint32_t(abi.thumb & 1) << 5);
    cpu.SetCPSR((cpu.GetCPSR() & ~FlagMask) | flags);
    cpu.SetPC(abi.r[15]);
    for (int i = 0; i < 64; ++i) {
        cpu.SetVFPReg(i, vfp[i]);
    }
    cpu.SetVFPSystemReg(VFP_FPSCR, fpscr);
}

} // namespace Core::JmAot
