#!/usr/bin/env bash
# Run a packaged Linux IRShapeDebug on a box that has no FFmpeg installed.
#
# Usage: linux-package-clean-box.sh <IRShapeDebug-linux-*.zip>
#
# Meant for a fresh ubuntu:24.04 container, as root: it installs packages. Only
# the host side of cmake/linux_system_library_allowlist.txt (GL, X11 and audio
# clients, the compiler runtimes) is installed, plus what the harness itself
# needs: Xvfb for a display and Python for scripts/package-smoke.py.
#
# Exit status: package-smoke.py's, or 1 when FFmpeg is installed after all.
set -euo pipefail

ZIP="$1"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends \
    libstdc++6 libasound2t64 \
    libgl1 libgl1-mesa-dri libglx-mesa0 libegl1 libdrm2 \
    libx11-6 libx11-xcb1 libxcursor1 libxi6 libxinerama1 libxrandr2 libxxf86vm1 \
    xvfb xauth python3 >/dev/null

unset LD_LIBRARY_PATH
if ldconfig -p | grep libavcodec; then
    echo "clean-box: FAIL libavcodec is in the loader cache" >&2
    exit 1
fi
echo "clean-box: ldconfig -p lists no libavcodec"

xvfb-run --auto-servernum -- \
    python3 "$ROOT/scripts/package-smoke.py" --target IRShapeDebug --zip "$ZIP" --frames 10
