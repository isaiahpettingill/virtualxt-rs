# VirtualXT -- Status

## Build Infrastructure

- [x] Top-level Makefile / C11 build system
- [x] `make core` builds the standalone `libvxt.a` core library
- [x] Rust crate in `rust/virtualxt` builds the core without libretro
- [x] `make develop` / `make release` build the libretro reference frontend
- [x] `make test` runs module and CPU test suites
- [x] `make testdata` downloads 8088/V20 MOO test files
- [x] `make bios-data`, `make samples`, and BIOS assembly targets
- [x] Woodpecker CI for tests, web, libretro, and Raspberry Pi packaging
- [x] Freestanding compilation support and bare-metal size reduction flags

## Core Systems

- [x] Flat memory and I/O bus dispatch
- [x] Default 1 MB RAM peripheral and open-bus I/O
- [x] Peripheral vtable, registration, lifecycle, timers, and arena allocator
- [x] Machine create/init/reset/destroy and cycle-based stepping
- [x] Public standalone API in `src/vxt/api.h` and `include/virtualxt.h`
- [x] Embedded VirtualXT BIOS and VXTX disk extension ROM
- [x] Caller-owned XRGB8888 framebuffer with native mode dimensions
- [x] Disk file callback API suitable for Rust or another host language

## CPU (Intel 8088 / NEC V20)

- [x] Full 8088 instruction set and undocumented opcodes
- [x] NEC V20 instruction set
- [x] Decode/dispatch loop, REP handling, interrupts, and cycle accounting
- [x] 4-byte prefetch queue and ModR/M effective address calculation
- [x] DIV/IDIV hardware-accurate divide-error behavior
- [x] 8088 and V20 MOO suites pass

## Peripheral Modules

- [x] PIC, PIT, PPI, DMA, ROM, disk, CGA, EGA, HGC
- [x] UART, serial mouse, joystick, HostFS, EMS, and RTC
- [ ] Separate RAM module
- [ ] AdLib / OPL2 sound
- [ ] VGA video
- [ ] GDB stub
- [ ] COM port pass-through

## Rust API

- [x] Safe `Machine` lifecycle wrapper
- [x] Configurable CPU, video adapter, frequency, and optional devices
- [x] `run_cycles` and elapsed-time stepping
- [x] Keyboard scan-code injection
- [x] Disk mounting from `std::fs::File` or a path
- [x] Memory/register access and PC speaker sample access
- [x] Raw ABI exposed as `virtualxt::ffi`
- [x] Macroquad + egui example with device settings and floppy loading
- [x] Macroquad keyboard mapping, hard-drive mounting, runtime CPU speed, and
      closable status-bar windows
- [ ] HostFS Rust convenience wrapper
- [ ] Save-state API

## Frontends

- [x] Libretro API integration retained as a reference host
- [x] Standalone Emscripten web frontend
- [x] HTML5 Canvas, Web Audio, keyboard, mouse, disk upload, and HostFS
- [x] Raspberry Pi bare-metal frontend and USB floppy pass-through
- [x] MCP debug server in develop builds

## Tests

- [x] MOO binary parser and CLI runner
- [x] Module test framework covering bus, PIC, PIT, DMA, ROM, PPI, EMS, RTC,
      and debug server behavior
- [x] Rust smoke test creates a machine, runs cycles, and reads the framebuffer

## Known Bugs / Notes

- Raspberry Pi 3B+ package is ready for hardware testing.
- HostFS file dates show as 00/00/1980 because VFS stat returns size only.
- Each Rust `Machine` owns CPU, device, bus, and frontend state. Independent
  machines may interleave on one thread or run on parallel threads. Machines
  remain non-Send/non-Sync because host callbacks may own thread-local state.
- Legacy C calls use a default context; explicit contexts use caller-owned aligned
  storage and scoped selection. Restore selection before releasing storage.

## Recent Changes

- Added isolated machine contexts and scoped Rust raw-FFI access.
- Added interleaved and parallel machine isolation tests (including 256 KiB
  thread stacks). Rust tests, all 119 module tests, and all 635 CPU MOO files
  (315 Intel 8088, 320 NEC V20) pass.
- Only the selected-context pointer uses TLS; arenas are separately allocated.
  Legacy C builds retain a non-concurrent default context without requiring TLS.

- Added a standalone C core API and the `rust/virtualxt` safe wrapper.
- Expanded `virtualxt::ffi` with raw bus, peripheral, CPU, frontend, module,
  device, disk, HostFS, timer, callback, and utility bindings.
- Separated the Rust build source list from all libretro frontend sources.
- Made `make core` the default build while keeping libretro builds available.
