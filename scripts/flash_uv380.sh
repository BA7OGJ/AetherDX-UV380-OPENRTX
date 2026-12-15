#!/usr/bin/env bash
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# One-shot firmware flashing helper for the TYT MD-UV380 / MD-UV390.
#
# The radio must already be in DFU mode: power it off, then power it on while
# holding PTT and the upper side button. The display stays dark in DFU mode.
#
# Requirements: radio_tool, lsusb and root access to the DFU USB device.
# On Debian/Ubuntu: sudo apt install usbutils, and install radio_tool from
# https://github.com/v0l/radio_tool (or put its binary in PATH).

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
IMAGE="$REPO_ROOT/build_cm4/openrtx_mduv3x0_wrap"
DO_BUILD=0
DRY_RUN=0
ORIGINAL_ARGS=("$@")

usage()
{
    cat <<'EOF'
Usage:
  ./scripts/flash_uv380.sh                 flash build_cm4/openrtx_mduv3x0_wrap
  ./scripts/flash_uv380.sh --build         rebuild the image first
  ./scripts/flash_uv380.sh -f <image>      flash another UV3X0 image
  ./scripts/flash_uv380.sh --dry-run       checks only, do not write
  ./scripts/flash_uv380.sh --help          show this help
EOF
}

build_firmware()
{
    echo "[1/5] Building firmware..."
    command -v meson >/dev/null 2>&1 || {
        echo "Error: meson is not installed, so the firmware cannot be rebuilt."
        echo
        echo "Remote flashing does not need meson or the ARM toolchain: copy an"
        echo "already built image and skip --build, for example:"
        echo "  ./scripts/flash_uv380.sh -f /path/to/openrtx_mduv3x0_wrap"
        echo
        echo "To build locally on Debian install at least:"
        echo "  sudo apt install meson ninja-build build-essential"
        echo "The ARM firmware also needs the arm-miosix-eabi toolchain, see"
        echo "https://openrtx.org/#/compiling"
        exit 1
    }
    if [[ -d /opt/arm-miosix-eabi/bin ]]; then
        export PATH="/opt/arm-miosix-eabi/bin:$PATH"
    fi
    if [[ ! -d "$REPO_ROOT/build_cm4" ]]; then
        (cd "$REPO_ROOT" && meson setup build_cm4 --cross-file cross_cm4.txt)
    fi
    (cd "$REPO_ROOT" && meson compile -C build_cm4 \
        openrtx_mduv3x0_bin openrtx_mduv3x0_wrap)
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        -f|--file)
            [[ $# -ge 2 ]] || { echo "Error: $1 needs a path"; exit 2; }
            IMAGE="$2"
            shift 2
            ;;
        -b|--build)
            DO_BUILD=1
            shift
            ;;
        -n|--dry-run)
            DRY_RUN=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Error: unknown option $1"
            usage
            exit 2
            ;;
    esac
done

echo "=== AetherDX UV380 firmware flasher ==="

# Build as the invoking user, before elevating for USB access, so that the
# build directory does not end up owned by root.
if [[ $DO_BUILD -eq 1 && ${AETHERDX_FLASH_REEXEC:-0} -eq 0 ]]; then
    build_firmware
    DO_BUILD=0
elif [[ $DO_BUILD -eq 0 ]]; then
    echo "[1/5] Skipping build (use --build to rebuild)"
fi

# Flashing needs raw USB access to 0483:df11. Re-exec through sudo once rather
# than failing halfway through.
if [[ $EUID -ne 0 && $DRY_RUN -eq 0 ]]; then
    if ! command -v sudo >/dev/null 2>&1; then
        echo "Error: root access is required to flash the radio"
        exit 1
    fi
    echo "Root access is required, re-running with sudo..."
    exec sudo env AETHERDX_FLASH_REEXEC=1 \
        "$0" "${ORIGINAL_ARGS[@]}"
fi

echo "[2/5] Checking image..."
# A checked-in image keeps remote flashing possible without Meson or the ARM
# toolchain. A locally built image takes precedence when it exists.
if [[ ! -f "$IMAGE" &&
      "$IMAGE" == "$REPO_ROOT/build_cm4/openrtx_mduv3x0_wrap" ]]; then
    PREBUILT="$REPO_ROOT/firmware/openrtx_mduv3x0_wrap"
    if [[ -f "$PREBUILT" ]]; then
        IMAGE="$PREBUILT"
    fi
fi
if [[ ! -f "$IMAGE" ]]; then
    echo "Error: image not found: $IMAGE"
    echo "Build it first or pass -f <path>."
    exit 1
fi
if [[ ! -s "$IMAGE" ]]; then
    echo "Error: image is empty: $IMAGE"
    exit 1
fi
IMAGE_SIZE=$(stat -c %s "$IMAGE")
# TYT update package: bytes 0x30..0x32 hold the model magic, UV3X0 = 02 17 0C.
MAGIC=$(od -An -tx1 -j 48 -N 3 "$IMAGE" | tr -d ' \n')
echo "      file : $IMAGE"
echo "      size : $IMAGE_SIZE bytes"
echo "      magic: $MAGIC (expected 02170c)"
if [[ "$MAGIC" != "02170c" ]]; then
    echo "Error: this is not an MD-UV380 firmware package"
    exit 1
fi

echo "[3/5] Looking for radio_tool..."
RADIO_TOOL=""
if command -v radio_tool >/dev/null 2>&1; then
    RADIO_TOOL="$(command -v radio_tool)"
else
    for candidate in \
        "$REPO_ROOT/subprojects/radio_tool/radio_tool" \
        "$REPO_ROOT/build/radio_tool" \
        "/usr/local/bin/radio_tool"
    do
        if [[ -x "$candidate" ]]; then
            RADIO_TOOL="$candidate"
            break
        fi
    done
fi
if [[ -z "$RADIO_TOOL" ]]; then
    echo "Error: radio_tool not found."
    echo "Install it from https://github.com/v0l/radio_tool and retry."
    exit 1
fi
echo "      $RADIO_TOOL"

echo "[4/5] Looking for the radio in DFU mode (0483:df11)..."
FOUND=0
if command -v lsusb >/dev/null 2>&1; then
    if lsusb | grep -qi '0483:df11'; then
        FOUND=1
    fi
else
    if "$RADIO_TOOL" -l 2>/dev/null | grep -qiE '0483|df11|DFU'; then
        FOUND=1
    fi
fi
if [[ $FOUND -eq 0 ]]; then
    echo "Error: DFU device 0483:df11 not found."
    echo "  1. Connect the radio with a data USB cable."
    echo "  2. Power off, then power on while holding PTT and the upper"
    echo "     side button; the display must stay dark."
    exit 1
fi

if [[ $DRY_RUN -eq 1 ]]; then
    echo "[5/5] Dry run: image and device look good, nothing written."
    exit 0
fi

echo "[5/5] Flashing, do not unplug or power off the radio..."
"$RADIO_TOOL" -d 0 -f -i "$IMAGE"
sync
echo
echo "Done. Unplug USB, power the radio off and on again."
