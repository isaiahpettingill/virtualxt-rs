#!/bin/bash
#
# Package VirtualXT Raspberry Pi bare-metal images.
#
# Usage:
#   ./tools/package/rpi/package-rpi.sh        # Build universal package for Pi 3, 4, 5
#   ./tools/package/rpi/package-rpi.sh 3      # Build Pi 3 only
#   ./tools/package/rpi/package-rpi.sh 3 4    # Build Pi 3 and 4
#
# Environment:
#   CIRCLEHOME   Path to Circle library (default: ../circle)
#

set -euo pipefail

ROOT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
CIRCLEHOME=${CIRCLEHOME:-$(cd "$ROOT_DIR/../circle" && pwd)}

# Allow overriding models via CLI args; default to 3, 4, 5.
if [ $# -eq 0 ]; then
    MODELS="3 4 5"
else
    MODELS="$*"
fi

log() {
    printf '%s\n' "$*"
}

die() {
    printf 'ERROR: %s\n' "$*" >&2
    exit 1
}

# Resolve cross-compiler prefix from Circle's Config.mk.
CROSS_PREFIX=$(grep '^PREFIX64' "$CIRCLEHOME/Config.mk" 2>/dev/null | sed 's/^PREFIX64[[:space:]]*=[[:space:]]*//' | sed 's/[[:space:]]*$//' || true)
if [ -z "$CROSS_PREFIX" ]; then
    CROSS_PREFIX="aarch64-none-elf-"
fi

log "Using Circle at: $CIRCLEHOME"
log "Using cross-compiler prefix: $CROSS_PREFIX"

# Ensure firmware files are available in Circle's boot directory.
ensure_firmware() {
    cd "$CIRCLEHOME/boot"

    # Common firmware files needed by all models.
    local common_files="LICENCE.broadcom COPYING.linux"
    local missing=0
    for f in $common_files; do
        [ -f "$f" ] || missing=1
    done

    if [ "$missing" -eq 1 ]; then
        log "Downloading Raspberry Pi firmware files..."
        make firmware
    fi
}

# Ensure the 64-bit ARM stub for Pi 4 is built.
ensure_armstub64() {
    cd "$CIRCLEHOME/boot"
    if [ ! -f armstub8-rpi4.bin ]; then
        log "Building armstub8-rpi4.bin for Pi 4..."
        make armstub64
    fi
}

# Single package directory for all models.
PKG_DIR="$ROOT_DIR/package/rpi"
rm -rf "$PKG_DIR"
mkdir -p "$PKG_DIR/overlays"

for MODEL in $MODELS; do
    log ""
    log "========================================"
    log "Building for Raspberry Pi $MODEL"
    log "========================================"

    # -- 1. Configure Circle for this model --
    cd "$CIRCLEHOME"
    log "Configuring Circle for Pi $MODEL..."
    ./configure -r "$MODEL" --multicore -p "$CROSS_PREFIX" -f

    # VirtualXT needs a larger KERNEL_MAX_SIZE than Circle's default 2 MB due
    # to its large static buffers. Circle silently halts in sysinit() if
    # _end > MEM_KERNEL_END, which is KERNEL_MAX_SIZE above MEM_KERNEL_START
    # (0x80000). Current _end is ~0x1342c28, so the limit must be at least
    # 0x1400000 (20 MB) on every model. Pi 3 keeps the kernel uncompressed for
    # boot debugging; Pi 4/5 still gzip the kernel image.
    case "$MODEL" in
        3)
            log "Leaving kernel uncompressed for Pi 3 debugging..."
            echo 'DEFINE += -DKERNEL_MAX_SIZE=0x1400000' >> Config.mk
            ;;
        *)
            log "Enabling kernel compression..."
            echo "GZIP_KERNEL = 1" >> Config.mk
            echo 'DEFINE += -DKERNEL_MAX_SIZE=0x1400000' >> Config.mk
            ;;
    esac

    # -- 2. Build Circle libraries --
    log "Building Circle libraries..."
    ./makeall clean
    ./makeall -j$(nproc)

    # -- 3. Build Circle addons --
    log "Building Circle addons..."
    cd "$CIRCLEHOME/addon/fatfs"
    make clean && make -j$(nproc)
    cd "$CIRCLEHOME/addon/SDCard"
    make clean && make -j$(nproc)

    # -- 4. Build VirtualXT kernel image --
    cd "$ROOT_DIR"
    log "Building VirtualXT kernel..."
    make clean
    make rpi CIRCLEHOME="$CIRCLEHOME" -j$(nproc)

    # -- 5. Copy kernel image (model-specific filename) --
    case "$MODEL" in
        3)
            cp "$ROOT_DIR/tools/circle/kernel/kernel8.img" "$PKG_DIR/"
            ;;
        4)
            cp "$ROOT_DIR/tools/circle/kernel/kernel8-rpi4.img" "$PKG_DIR/"
            ;;
        5)
            cp "$ROOT_DIR/tools/circle/kernel/kernel_2712.img" "$PKG_DIR/"
            ;;
        *)
            die "Unknown Raspberry Pi model: $MODEL"
            ;;
    esac
done

# -- 6. Copy firmware and boot files (all models) --
ensure_firmware

cd "$CIRCLEHOME/boot"
cp LICENCE.broadcom COPYING.linux "$PKG_DIR/"

# Pi 3 firmware
cp bootcode.bin start.elf fixup.dat "$PKG_DIR/"

# Pi 4 firmware
ensure_armstub64
cp start4.elf fixup4.dat armstub8-rpi4.bin "$PKG_DIR/"

# Pi 4 / Pi 400 / CM4 / Pi Zero 2 W device tree blobs.
# The [pi4] filter matches these boards on modern firmware, but older
# EEPROM bootloader revisions do not extend [pi4] to the Pi 400, leaving
# the firmware to fall back to the default 64-bit kernel (kernel8.img),
# which is built for the Pi 3 and crashes on BCM2711 hardware. Having
# the right DTB on the card is also required by some firmware paths.
cp bcm2711-rpi-4-b.dtb bcm2711-rpi-400.dtb bcm2711-rpi-cm4.dtb \
   bcm2710-rpi-zero-2-w.dtb "$PKG_DIR/"

# Pi 5 firmware
cp bcm2712-rpi-5-b.dtb "$PKG_DIR/"
cp bcm2712d0.dtbo "$PKG_DIR/overlays/"

# -- 7. Copy config.txt, machine.ini, BIOS ROMs, and default disk --
cp "$CIRCLEHOME/boot/config64.txt" "$PKG_DIR/config.txt"

# Prepend disable_splash=1 so a future boot failure is a clean black
# screen (not a rainbow test pattern that hides the kernel's own video
# output and obscures the diagnostic).
printf 'disable_splash=1\n' > "$PKG_DIR/config.txt.tmp"
cat "$PKG_DIR/config.txt" >> "$PKG_DIR/config.txt.tmp"
mv "$PKG_DIR/config.txt.tmp" "$PKG_DIR/config.txt"

# Append explicit [pi400] and [cm4] stanzas. The [pi4] filter is matched
# by the Pi 400 on modern firmware, but to support older EEPROM bootloaders
# we duplicate the Pi 4 kernel/armstub selection for the Pi 400 and CM4
# so they always get kernel8-rpi4.img regardless of filter matching.
cat >> "$PKG_DIR/config.txt" <<'EOF'

[pi400]
armstub=armstub8-rpi4.bin
kernel=kernel8-rpi4.img
max_framebuffers=2

[cm4]
armstub=armstub8-rpi4.bin
kernel=kernel8-rpi4.img
max_framebuffers=2
otg_mode=1
EOF
cp "$ROOT_DIR/tools/config/raspberrypi.ini" "$PKG_DIR/machine.ini"
cp "$ROOT_DIR/bios/vxtbios.bin"    "$PKG_DIR/vxtbios.bin"
cp "$ROOT_DIR/bios/vxtx.bin"       "$PKG_DIR/vxtx.bin"
cp "$ROOT_DIR/boot/freedos_hd.img" "$PKG_DIR/C.img"
cp "$ROOT_DIR/bios/egabios.bin"    "$PKG_DIR/egabios.bin"
cp "$ROOT_DIR/LICENSE"             "$PKG_DIR/LICENSE.virtualxt"
printf 'LOGFILE=virtualxt.log\n' > "$PKG_DIR/cmdline.txt"

log ""
log "========================================"
log "Universal package ready at: $PKG_DIR"
log "========================================"
log ""
ls -la "$PKG_DIR/"
