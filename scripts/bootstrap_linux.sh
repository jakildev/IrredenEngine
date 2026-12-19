#!/usr/bin/env bash
# Bootstrap a Debian/Ubuntu Linux host for building Irreden Engine.
#
# This mirrors scripts/bootstrap_macos.sh. Run once after cloning to install
# the system-level toolchain and the dev headers that FetchContent-built
# dependencies (GLFW, RtAudio, RtMidi, easy_profiler Qt GUI, FFmpeg) need.
#
# The engine itself is built from source via CMake + FetchContent, so the
# only things we install here are:
#   - gcc-13 / g++-13 for C++23 support (cmake + ninja + pkg-config)
#   - OpenGL and the X11 extensions for GLFW (built X11-only on Linux)
#   - ALSA + PulseAudio + JACK for RtAudio / RtMidi (all three are enabled
#     by rtaudio/rtmidi autodetection whenever their dev headers are present)
#   - FFmpeg dev libraries for IrredenEngineVideo
#   - patchelf for the <target>Package targets, which give each bundled library
#     an $ORIGIN runpath
#   - Qt5 (optional) for the easy_profiler GUI target
#   - clang-format + clang-tidy for the quality targets
set -euo pipefail

if ! command -v apt-get >/dev/null 2>&1; then
    cat <<'EOF'
bootstrap_linux.sh currently only supports Debian/Ubuntu-family distributions
(apt-get). On other distros, install the equivalents of the package list in
this script manually and then re-run `cmake --preset linux-debug`.
EOF
    exit 1
fi

SUDO=""
if [[ ${EUID} -ne 0 ]]; then
    SUDO="sudo"
fi

${SUDO} apt-get update

${SUDO} apt-get install -y \
    build-essential gcc-13 g++-13 \
    cmake \
    ninja-build \
    pkg-config \
    git \
    ca-certificates \
    libgl1-mesa-dev \
    libx11-dev \
    libxrandr-dev \
    libxinerama-dev \
    libxcursor-dev \
    libxi-dev \
    libxext-dev \
    libasound2-dev \
    libpulse-dev \
    libjack-jackd2-dev \
    libavcodec-dev \
    libavformat-dev \
    libavutil-dev \
    libswscale-dev \
    patchelf \
    clang-format \
    clang-tidy

# Ensure gcc-13 is registered as a default-priority alternative for g++ and gcc.
# Ubuntu 24.04 ships gcc-13 as the system default via build-essential, but on
# 22.04 (or when multiple versions coexist) this pins the C++23-capable toolchain.
if command -v g++-13 >/dev/null 2>&1; then
    ${SUDO} update-alternatives --install /usr/bin/g++ g++ /usr/bin/g++-13 100
    ${SUDO} update-alternatives --install /usr/bin/gcc gcc /usr/bin/gcc-13 100
    echo "[ok] Registered gcc-13 / g++-13 as priority-100 alternative for g++/gcc"
fi

# Qt5 is optional and only used by the easy_profiler GUI. Install on a
# best-effort basis so a missing package on newer Ubuntu (which renamed
# qtbase5-dev) does not fail the whole bootstrap.
${SUDO} apt-get install -y qtbase5-dev qttools5-dev-tools || \
    echo "[warn] qtbase5-dev not installed; easy_profiler GUI will be disabled."

# ruff lints the fleet Python surface (scripts/fleet/) — the Python analogue of
# clang-format/clang-tidy. apt has no ruff package, so install via pipx, which
# isolates it from the system Python and sidesteps PEP 668. Best-effort: a
# missing ruff only disables the local fleet Python lint, not the build.
if command -v ruff >/dev/null 2>&1; then
    echo "[ok] ruff already installed"
elif ${SUDO} apt-get install -y pipx && pipx install ruff; then
    echo "[ok] Installed ruff via pipx"
else
    echo "[warn] ruff not installed; run 'pipx install ruff' (or 'pip install" \
         "--user ruff') to enable 'ruff check scripts/fleet/' before commit."
fi

# stdlib-only, ruff-independent: the state.json st_mtime-freshness ratchet.
echo "[note] Author-side: 'python scripts/fleet/lint_state_mtime.py scripts/fleet/'" \
     "flags st_mtime freshness reads on the scout cache."

verify_tool() {
    local label="$1"
    shift
    if "$@" >/dev/null 2>&1; then
        echo "[ok] ${label}"
    else
        echo "[warn] ${label}"
    fi
}

echo
echo "Verifying toolchain..."
verify_tool "cmake available" cmake --version
verify_tool "g++ available (C++23)" g++-13 --version
verify_tool "pkg-config finds libavcodec" pkg-config --exists libavcodec
verify_tool "pkg-config finds alsa" pkg-config --exists alsa
verify_tool "pkg-config finds libpulse-simple" pkg-config --exists libpulse-simple
verify_tool "pkg-config finds jack" pkg-config --exists jack
verify_tool "pkg-config finds gl" pkg-config --exists gl
verify_tool "patchelf available (Linux packaging)" patchelf --version
verify_tool "clang-format available" clang-format --version
verify_tool "clang-tidy available" clang-tidy --version
verify_tool "ruff available (fleet Python lint)" ruff --version

echo
echo "Bootstrap complete."
echo "Configure with: cmake --preset linux-debug"
echo "Build a demo with: cmake --build build --target IRShapeDebug"
