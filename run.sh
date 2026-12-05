#!/usr/bin/env bash
# UFC: Octagon Championship - Linux launcher
#
#   ./run.sh              build on first use, then start the game
#   ./run.sh --rebuild    force a clean rebuild, then start the game
#   ./run.sh --build-only build without starting
#   any other arguments are passed to the game (e.g. --demo)
set -euo pipefail

cd "$(dirname "$(readlink -f "$0")")"
BUILD_DIR="build-linux"
BIN="$BUILD_DIR/UFC_Championship"

red()   { printf '\033[1;31m%s\033[0m\n' "$*"; }
green() { printf '\033[1;32m%s\033[0m\n' "$*"; }
info()  { printf '\033[1;37m==>\033[0m %s\n' "$*"; }

REBUILD=0
BUILD_ONLY=0
GAME_ARGS=()
for arg in "$@"; do
    case "$arg" in
        --rebuild) REBUILD=1 ;;
        --build-only) BUILD_ONLY=1 ;;
        -h|--help) sed -n '2,8p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) GAME_ARGS+=("$arg") ;;
    esac
done

# ------------------------------------------------------------------ dependencies
check_deps() {
    local missing=()
    command -v cmake >/dev/null 2>&1 || missing+=(cmake)
    command -v c++ >/dev/null 2>&1 || missing+=(build-essential)
    command -v pkg-config >/dev/null 2>&1 || missing+=(pkg-config)
    if command -v pkg-config >/dev/null 2>&1; then
        local -A pc=(
            [x11]=libx11-dev [xrandr]=libxrandr-dev [xinerama]=libxinerama-dev
            [xcursor]=libxcursor-dev [xi]=libxi-dev [gl]=libgl1-mesa-dev [alsa]=libasound2-dev
            [wayland-client]=libwayland-dev [xkbcommon]=libxkbcommon-dev
        )
        for mod in "${!pc[@]}"; do
            pkg-config --exists "$mod" 2>/dev/null || missing+=("${pc[$mod]}")
        done
    fi
    if command -v cmake >/dev/null 2>&1; then
        local ver
        ver="$(cmake --version | head -1 | grep -oE '[0-9]+\.[0-9]+' | head -1)"
        if [ "$(printf '%s\n3.20\n' "$ver" | sort -V | head -1)" != "3.20" ]; then
            red "CMake $ver is too old (3.20 or newer is required)."
            exit 1
        fi
    fi
    if [ ${#missing[@]} -gt 0 ]; then
        local cmd="sudo apt-get install -y ${missing[*]}"
        red "Missing build dependencies: ${missing[*]}"
        echo "    $cmd"
        if [ -t 0 ] && command -v apt-get >/dev/null 2>&1; then
            read -r -p "Install them now? [y/N] " answer
            if [[ "$answer" =~ ^[Yy]$ ]]; then
                sudo apt-get update && eval "$cmd"
                return
            fi
        fi
        exit 1
    fi
}

# ------------------------------------------------------------------ build
build() {
    check_deps
    if [ "$REBUILD" -eq 1 ]; then
        info "Removing previous build"
        rm -rf "$BUILD_DIR"
    fi
    info "Configuring (first build downloads raylib unless third_party/raylib is present)"
    cmake -S . -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release >"$BUILD_DIR.log" 2>&1 \
        || { red "Configure failed - see $BUILD_DIR.log"; tail -20 "$BUILD_DIR.log"; exit 1; }
    info "Building with $(nproc) jobs"
    cmake --build "$BUILD_DIR" -j"$(nproc)" >>"$BUILD_DIR.log" 2>&1 \
        || { red "Build failed - see $BUILD_DIR.log"; tail -30 "$BUILD_DIR.log"; exit 1; }
    green "Build finished: $BIN"
}

if [ "$REBUILD" -eq 1 ] || [ ! -x "$BIN" ]; then
    build
fi

[ "$BUILD_ONLY" -eq 1 ] && exit 0

if [ -z "${DISPLAY:-}" ] && [ -z "${WAYLAND_DISPLAY:-}" ]; then
    red "No display found (DISPLAY / WAYLAND_DISPLAY are empty). Run this from a desktop session."
    exit 1
fi

info "Starting UFC: Octagon Championship"
exec "$BIN" "${GAME_ARGS[@]}"
