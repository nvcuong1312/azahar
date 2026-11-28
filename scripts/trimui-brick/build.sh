#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "$0")/../.." && pwd)"
cd "$root"
: "${CC:?Activate the aarch64 conda-forge cross compiler first}"
: "${CXX:?Activate the aarch64 conda-forge cross compiler first}"
build="${BUILD_DIR:-$root/build-trimui-brick}"
out="${OUT_DIR:-$root/dist-trimui-brick}"
jobs="${BUILD_JOBS:-2}"
mkdir -p "$build" "$out/emulators/3ds" "$out/scripts"
"$CC" -dumpmachine | grep -q '^aarch64'
# Keep host package discovery out of the target build.
export PKG_CONFIG_LIBDIR="$("$CC" -print-sysroot)/usr/lib/pkgconfig:$("$CC" -print-sysroot)/usr/share/pkgconfig"
unset PKG_CONFIG_PATH
cmake -S "$root" -B "$build" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$root/scripts/trimui-brick/aarch64.cmake" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_FLAGS="-mcpu=cortex-a53 -DUSING_GLES" \
  -DENABLE_JM_AOT=ON -DENABLE_LIBRETRO=ON -DENABLE_QT=OFF -DENABLE_SDL2=OFF \
  -DENABLE_WEB_SERVICE=OFF -DENABLE_SCRIPTING=OFF -DENABLE_GDBSTUB=OFF \
  -DENABLE_ROOM=OFF -DENABLE_ROOM_STANDALONE=OFF -DENABLE_TESTS=OFF \
  -DENABLE_CUBEB=OFF -DENABLE_OPENAL=OFF -DENABLE_LIBUSB=OFF \
  -DENABLE_FFMPEG=OFF -DENABLE_OPENGL=ON -DENABLE_VULKAN=ON \
  -DENABLE_SOFTWARE_RENDERER=ON -DENABLE_LTO=OFF \
  -DCITRA_WARNINGS_AS_ERRORS=OFF -DCITRA_USE_PRECOMPILED_HEADERS=OFF
cmake --build "$build" --target citra_libretro --parallel "$jobs"
target="$out/emulators/3ds"
install -m 755 "$build/bin/Release/azahar_libretro.so" "$target/azahar_libretro.so"
"$CC" -std=gnu11 -O2 -mcpu=cortex-a53 -Wall -Wextra \
  -I"$root/externals/libretro-common/libretro-common/include" \
  -I"$root/externals/sdl2/SDL/include" \
  -I"$root/externals/glad/include" -I"$root/externals/vulkan-headers/include" \
  "$root/scripts/trimui-brick/azahar_jm.c" -ldl -lm -pthread \
  -o "$target/azahar_jm"
install -m 755 scripts/trimui-brick/azahar-runtime.sh "$out/scripts/azahar-runtime.sh"
for f in "$target/azahar_jm" "$target/azahar_libretro.so"; do
  readelf -h "$f" | grep -Eq 'Machine: *AArch64'
  readelf -d "$f" > "$f.needed.txt"
  readelf --version-info "$f" > "$f.abi.txt"
  python - "$f.abi.txt" <<'PY'
import re, sys
versions = [tuple(map(int, x.split('.'))) for x in re.findall(r'\bGLIBC_(\d+(?:\.\d+)+)\b', open(sys.argv[1]).read())]
if any(v > (2, 27) for v in versions):
    raise SystemExit(f"Incompatible glibc requirements: {max(versions)} > 2.27")
PY
done
mkdir -p "$target/azahar_licenses"
cp LICENSE.txt AI-POLICY.md "$target/azahar_licenses/"
# Include notices of the exact checked-out bundled dependencies.
while IFS= read -r -d '' notice; do
  install -D -m 644 "$notice" "$target/azahar_licenses/$notice"
done < <(find externals misc/licenses -type f \( -iname 'license*' -o -iname 'copying*' -o -iname 'notice*' \) -print0)
git rev-parse HEAD > "$target/azahar_licenses/SOURCE-SHA.txt"
(cd "$out" && sha256sum emulators/3ds/azahar_jm emulators/3ds/azahar_libretro.so scripts/azahar-runtime.sh > SHA256SUMS)
tar -czf "$build/azahar_jm-arm64.tar.gz" -C "$out" .
