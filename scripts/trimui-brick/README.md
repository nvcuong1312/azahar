# Azahar JM / TrimUI Brick (experimental downstream port)

This is a downstream-only, AI-assisted port for nvcuong1312's fork. It is not
an upstream Azahar contribution; do not submit this generated code upstream
as a PR. The upstream AI policy and license remain unchanged.

## Layout

Extract the workflow tarball into the JM root, not into a per-game directory.
The launcher executable is emulators/3ds/azahar_jm; the adjacent
azahar_libretro.so is the original emulator core built as a shared library.
No RetroArch executable is required. Do not replace pocket_native_jm or its
config/settings.toml. Azahar data are stored in emulators/3ds/azahar_data.
Launch with scripts/azahar-runtime.sh TITLE_ID (16 hex digits) or a ROM path.
A direct invocation of azahar_jm accepts one ROM path. ROMs must be supported
and decrypted where required by upstream Azahar.

## Build

The workflow uses a conda-forge AArch64 GCC 14 toolchain with an old target
sysroot, not the Ubuntu 18.04 GCC 8 toolchain of the Rust Pocket Native project.
Release build, Cortex-A53, no Qt, both GLES and Vulkan, no tests. The build checks ELF
architecture and glibc symbol versions (maximum 2.27, an initial conservative
target to be confirmed on the actual Brick firmware). It records DT_NEEDED
and symbol versions. No host ELF is executed on the handheld.

## Device

The frontend uses the firmware's SDL2 via dlopen, including SDL video,
game controller and queued audio. It negotiates the upstream Libretro GLES
context and renders into an FBO, then blits to the window. It requests GLES
3.2; it does not silently request a lower API. It must be tested with the
firmware's actual SDL/EGL/PowerVR combination. AZAHAR_JM_RENDERER=Software
is an explicit diagnostic path, not a performance target.
AZAHAR_JM_SDL can point to a specific device SDL2 shared library.
Escape or mapped Menu+Start exits.
Current frontend is deliberately minimal: no JMLauncher menu registration,
no power management, no direct proprietary fbdev/EGL fallback, no touch
emulation for a non-touchscreen yet (mouse pointer supported), no save-state UI.
SDL2 is not bundled to avoid replacing the firmware-specific build.
The launcher logs to game/data/azahar.log when given a title ID, otherwise
azahar_data/logs/azahar.log. It resumes EmulationStation on normal exit.

## Validation status

- Build workflow and runtime sources: initial implementation.
- CI cross-build, dynamic dependency compatibility, ROM loading, PowerVR
  GLES, gamepad mapping, audio, save persistence and return to launcher:
  not yet validated on hardware.
- No claim of full speed on Cortex-A53 or 1 GB RAM.
- The source and license notices are included for the fork; distribution
  must also provide the corresponding source as required by applicable GPL.

## Renderer selection and first-run controls

Use azahar-runtime.sh --gles TITLE_ID or azahar-runtime.sh --vulkan TITLE_ID.
Both use the same azahar_jm executable and shared azahar_data/input-map.txt.
The initial setup popup follows the Pocket Native workflow: 17 logical
buttons, release to assign, hold two seconds to skip, duplicate rejection,
atomic persistence. --remap TITLE_ID repeats setup. Menu+Start exits;
Menu+D-pad acts as Circle Pad on the Brick. SDL keyboard/joystick inputs
are captured before mapping; no JMLauncher changes are included.
Vulkan uses SDL's Vulkan WSI and the original Libretro device negotiation,
with a conservative synchronized GPU blit to the swapchain. It is an initial
compatibility implementation, not a tuned renderer. No fallback from an
explicit Vulkan selection to GLES is performed.

## Recompiled title support (in progress)

The target is the same game.3ds + title.so export as Pocket Native. See
[AOT checklist](AOT-CHECKLIST.md). The first phase loads and checks the
ABI-7 library in the Azahar core and reports metadata. It **does not execute
native title code yet**. The original Azahar CPU backend remains active for
boot diagnostics. No changes to the exporter or renderer are needed in this phase.
