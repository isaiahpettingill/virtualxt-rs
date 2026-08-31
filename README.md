# VirtualXT

[![Build](https://ci.codeberg.org/api/badges/15480/status.svg)](https://ci.codeberg.org/repos/15480)
[![Chat](https://dcbadge.limes.pink/api/server/NxpkKg3a6e?style=flat)](https://discord.gg/NxpkKg3a6e)

VirtualXT is a Turbo PC/XT emulator library that runs on modern hardware, operating systems and bare-metal ARM SBCs. A libretro frontend is included as a reference host.
It is designed to be simple and lightweight yet still capable enough to run a large library of old application and games.

Browser version is avalible [here](https://virtualxt.org).

## Features

* 8088/V20 processor
* PC/XT chipset
* EGA/CGA/HGC graphics
* EMS memory
* Direct file share with host
* MCP and debug server
* PC/XT BIOS with extensions
* and more...

## Build

The Rust crate builds the required portable C11 core directly through Cargo.

```
git clone https://github.com/isaiahpettingill/virtualxt-rs
cd virtualxt-rs
cargo test --workspace
```

## Rust

The `virtualxt` crate builds the core library directly and does not depend on
libretro. It writes native XRGB8888 pixels into a caller-owned framebuffer, so
the pixels can be uploaded to SDL, Bevy, Macroquad, encoded as a PNG, or handled
by another renderer.

```rust
use std::time::Duration;
use virtualxt::{Config, Machine, MAX_PIXELS};

let mut pixels = vec![0u32; MAX_PIXELS];
let mut pc = Machine::new(Config::new(&mut pixels))?;
pc.mount_disk_path(0x80, "freedos.img")?;
pc.run_for(Duration::from_millis(16));
let (screen, width, height) = pc.framebuffer();
```

The buffer must contain at least `720 * 700` pixels. `Machine::framebuffer()`
returns only the active mode dimensions. Add the repository as a path
dependency with `virtualxt = { path = ".../virtualxt/rust/virtualxt" }`.

The lower-level C entry point is `include/virtualxt.h`; the Rust crate exposes
its raw ABI as `virtualxt::ffi`.

The crate also includes a Macroquad + egui example with startup device
selection and runtime A:/B: floppy insertion:

```
cargo run -p virtualxt --example macroquad -- path/to/floppy.img path/to/hard-drive.img
```

The example forwards Macroquad keyboard events as XT scan codes, renders the
machine framebuffer with nearest-neighbor scaling, and provides closable
Machine, Media, and Devices windows from the bottom status bar. Processor speed
can be changed while running; CPU model, video adapter, and device selection
are chosen before startup. Floppy images can be inserted in A:/B: and hard
drive images mounted as C: from the Media window.

## Licensing

The newly added Rust bindings and standalone C API are released under the
Zero-Clause BSD license; see `LICENSE-0BSD` and the SPDX notices in those
files. Existing VirtualXT code, dependencies, generated assets, BIOS images,
and frontend code retain their original licenses, including the BSD-2-Clause
license in `LICENSE` and the notices in individual source files.

