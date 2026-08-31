#!/usr/bin/env python3
"""Generate C header files from binary ROM/disk image files.

Usage: python3 gen_bios_data.py

Reads binary files from bios/ and boot/ and writes corresponding C headers
into src/frontend/generated/.  Each header contains a static const uint8_t
array with the file contents and a size constant.
"""

import os, sys, pathlib

ROOT_DIR = pathlib.Path(__file__).resolve().parent.parent.parent
BIOS_DIR = ROOT_DIR / "bios"
BOOT_DIR = ROOT_DIR / "boot"
OUT_DIR  = ROOT_DIR / "src" / "frontend" / "generated"

# (source_dir, filename, var_name)
FILES = [
    (BIOS_DIR, "vxtbios.bin",    "vxtbios_bin"),
    (BIOS_DIR, "vxtx.bin",       "vxtx_bin"),
    (BIOS_DIR, "egabios.bin",    "egabios_rom"),
    (BOOT_DIR, "freedos_hd.img", "freedos_hd_img"),
]

def bin_to_c_array(data: bytes, var_name: str) -> str:
    """Convert binary data to a C static const uint8_t array."""
    lines = []
    lines.append(f"// Auto-generated -- do not edit.")
    lines.append(f"// Source: bios/{var_name}")
    lines.append(f"#ifndef GENERATED_{var_name.upper()}_H")
    lines.append(f"#define GENERATED_{var_name.upper()}_H")
    lines.append(f"")
    lines.append(f"#include <stdint.h>")
    lines.append(f"")
    lines.append(f"static const uint32_t {var_name}_size = {len(data)};")
    lines.append(f"")
    lines.append(f"static const uint8_t {var_name}_data[] = {{")

    # Write 16 bytes per line.
    for i in range(0, len(data), 16):
        chunk = data[i:i+16]
        hex_vals = ", ".join(f"0x{b:02X}" for b in chunk)
        lines.append(f"    {hex_vals},")

    lines.append(f"}};")
    lines.append(f"")
    lines.append(f"#endif // GENERATED_{var_name.upper()}_H")
    lines.append(f"")
    return "\n".join(lines)


def main():
    for d in (BIOS_DIR, BOOT_DIR):
        if not d.exists():
            print(f"Error: directory not found at {d}", file=sys.stderr)
            sys.exit(1)

    OUT_DIR.mkdir(parents=True, exist_ok=True)

    for src_dir, filename, var_name in FILES:
        src = src_dir / filename
        if not src.exists():
            print(f"Warning: {src} not found, skipping.", file=sys.stderr)
            continue

        data = src.read_bytes()
        header = bin_to_c_array(data, var_name)
        out_path = OUT_DIR / f"{var_name}.h"
        out_path.write_text(header)
        print(f"  {filename} -> {out_path.relative_to(ROOT_DIR)} ({len(data)} bytes)")

    print("Done.")


if __name__ == "__main__":
    main()
