// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include "core/arm/jm_aot/abi.h"

namespace Core {
class ARM_Interface;
namespace JmAot {

// Register bridge for the future execution dispatcher. The ABI exposes VFP
// and FPSCR through pointers; keep their backing storage alive with Context.
// Exclusive state is intentionally not transferred until monitor integration.
struct CpuContext {
    Context abi{};
    std::array<std::uint32_t, 64> vfp{};
    std::uint32_t fpscr{};

    void Capture(const ARM_Interface& cpu);
    void Restore(ARM_Interface& cpu) const;

    CpuContext() = default;
    CpuContext(const CpuContext&) = delete;
    CpuContext& operator=(const CpuContext&) = delete;
};

} // namespace JmAot
} // namespace Core
