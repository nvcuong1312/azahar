#!/usr/bin/env bash
# Installed as JM/scripts/azahar-runtime.sh; accepts a 16-digit title ID or ROM path.
set -euo pipefail
root="$(cd -- "$(dirname -- "$0")/.." && pwd)"
dir="$root/emulators/3ds"
backend="${AZAHAR_JM_RENDERER:-OpenGL}"
case "${1:-}" in
    --gles) backend=OpenGL; shift ;;
    --vulkan) backend=Vulkan; shift ;;
    --remap) export AZAHAR_JM_REMAP=1; shift ;;
esac
export AZAHAR_JM_RENDERER="$backend"
arg="${1:-}"
if [[ "$arg" =~ ^[0-9A-Fa-f]{16}$ ]]; then
    game="$root/games/3ds/${arg^^}"
    rom="${2:-$game/game.3ds}"
    logdir="$game/data"
else
    rom="$arg"
    logdir="$dir/azahar_data/logs"
fi
[[ -r "$rom" ]] || { echo "Azahar ROM not readable: $rom" >&2; exit 2; }
[[ -x "$dir/azahar_jm" && -r "$dir/azahar_libretro.so" ]] || {
    echo "Azahar runtime not installed in $dir" >&2; exit 2;
}
export AZAHAR_JM_DATA="${AZAHAR_JM_DATA:-$dir/azahar_data}"
mkdir -p "$AZAHAR_JM_DATA" "$logdir"
rom="$(realpath -- "$rom")"
log="$logdir/azahar.log"
[[ ! -f "$log" ]] || mv -f "$log" "$log.previous"
es="$(pgrep -f '^/usr/bin/emulationstation/emulationstation( |$)' || true)"
cleanup() { if [[ -n "$es" ]]; then kill -CONT $es 2>/dev/null || true; fi; }
trap cleanup EXIT
if [[ -n "$es" ]]; then kill -STOP $es 2>/dev/null || true; fi
cd "$dir"
# Preserve firmware SDL/EGL/GLES selection. Do not override its video driver.
{
    uname -a
    grep -E '^(MemTotal|MemAvailable):' /proc/meminfo || true
    echo "ROM: $rom"
    if [[ "${AZAHAR_JM_REMAP:-0}" = 1 ]]; then
        "$dir/azahar_jm" --remap "$rom"
    else
        "$dir/azahar_jm" "$rom"
    fi
} >"$log" 2>&1
