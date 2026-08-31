# VirtualXT Raspberry Pi SD Card Boot Files

This directory contains the Raspberry Pi firmware configuration for booting
VirtualXT baremetal.  You need the proprietary firmware files from the
Raspberry Pi Foundation, plus the Circle-generated kernel image.

## Setup Instructions

1. **Fetch firmware files** from the Circle library:
   ```bash
   cd ../../../../circle/boot
   make
   ```
   This downloads `bootcode.bin`, `start*.elf`, `fixup*.dat`, and `armstub*.bin`.

2. **Format an SD card** with a FAT32 partition.

3. **Copy firmware files** to the SD card root:
   ```bash
   cp ../../../../circle/boot/bootcode.bin     /media/sd-card/
   cp ../../../../circle/boot/start*.elf        /media/sd-card/
   cp ../../../../circle/boot/fixup*.dat        /media/sd-card/
   cp ../../../../circle/boot/armstub*.bin      /media/sd-card/   # if present
   ```

4. **Copy VirtualXT config.txt** to the SD card root:
   ```bash
   cp config.txt /media/sd-card/config.txt
   ```

5. **Copy the kernel image** from `tools/circle/kernel/`:
   ```bash
   cp ../circle/kernel/kernel8-rpi4.img   /media/sd-card/   # for Pi 4
   cp ../circle/kernel/kernel_2712.img    /media/sd-card/   # for Pi 5
   cp ../circle/kernel/kernel8.img        /media/sd-card/   # for Pi 3
   ```

6. **(Optional) Copy disk images** to the SD card root for use with the VFS.

## Building the Kernel

From the VirtualXT project root:
```bash
make rpi              # cross-compile the libretro core object
make -C tools/circle/kernel   # build the Circle kernel image
```

Make sure Circle has been built first:
```bash
cd ../circle
./configure -r 4 --multicore   # or -r 3 / -r 5
makeall
```

## Notes

- The `config.txt` in this directory is based on Circle's `boot/config64.txt`
  with VirtualXT-specific settings.
- Multi-core support is **required** (`ARM_ALLOW_MULTI_CORE=1`).
- Audio is enabled by default (`dtparam=audio=on`).
