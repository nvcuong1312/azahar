# JM recompiled-title integration

Goal: boot the exact same PC-exported game.3ds + title.so package as
pocket_native_jm using Azahar HLE, DSP and GLES/Vulkan. No format changes.

Reference: nvcuong1312/3ds Vulkan tree f8ec227938678b8eef814a0185e42b3aa037c48e,
recompiler/docs/interface.md, recompiler/abi/recomp.h, engine/core/src/recompiled.rs.
ABI 7. Downstream-only AI-assisted development.

- [x] A1: session-owned ELF dynamic loader, ABI check, sorted table validation,
  fastmem marker and startup metadata.
- [x] A2: main executable binary-search lookup with Thumb bit preserved.
- [x] A3a: CPU register/CPSR/VFP/FPSCR/TLS bridge scaffold, not yet invoked.
- [ ] A3b: verify ARM/Thumb, FPCR, FPEXC and all context transitions.
- [ ] A4: memory callbacks, guarded page tables, GPU cache coherency, MMIO.
- [ ] A5: fastmem address-space mapping, permissions, aliases, fault recovery;
  inspect actual PC export compiler flags before enabling.
- [ ] A6: SVC exit/dispatch and single-instruction interpreter callback;
  respect scheduler and avoid reentrant native frames across process changes.
- [ ] A7: instruction budget vs Azahar cycle timing, reschedule, no-progress
  fallback, per-core/per-process state and invalidation.
- [ ] A8: CRO loader placement/unplacement, relocation and unload.
- [ ] A9: exclusive monitor integration across native/JIT/thread/core boundaries.
- [ ] A10: native dispatch behind explicit opt-in only after correctness gates;
  compare against Dynarmic and report native execution/fallback counters.
- [ ] A11: inspect PICA shader and vertex export compatibility independently.
- [ ] A12: boot exported titles on Brick with both renderers, compare behavior.

The library probe is not AOT execution. No generated function is called
until the memory, scheduler, exception and exclusive-monitor contracts are
implemented. Existing Dynarmic execution is explicitly logged during this
phase. ABI 7 does not embed an authenticated ROM identity; adjacency is not
proof of a matching library. Native execution must additionally bind the
loaded title/process and validate export identity. Do not ship AOT as working
based only on successful dlopen or build.
