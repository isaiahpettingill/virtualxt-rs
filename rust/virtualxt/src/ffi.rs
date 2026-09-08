//! SPDX-License-Identifier: 0BSD
//! Low-level C ABI for the VirtualXT core.
//!
//! Most applications should use the safe [`crate::Machine`] API instead.

use std::ffi::{c_char, c_int, c_ulong, c_void};

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CpuType {
    I8088 = 0,
    V20 = 1,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum VideoType {
    Cga = 0,
    Ega = 1,
    Hgc = 2,
}

pub const MAX_WIDTH: usize = 720;
pub const MAX_HEIGHT: usize = 700;
pub const MAX_PIXELS: usize = MAX_WIDTH * MAX_HEIGHT;

pub const ENABLE_EMS: u32 = 1 << 0;
pub const ENABLE_RTC: u32 = 1 << 1;
pub const ENABLE_UART: u32 = 1 << 2;
pub const ENABLE_HOSTFS: u32 = 1 << 3;
pub const ENABLE_MOUSE: u32 = 1 << 4;
pub const ENABLE_JOYSTICK: u32 = 1 << 5;

pub type ReadFile = unsafe extern "C" fn(*mut c_void, *mut c_void, c_int, *mut c_void) -> c_int;
pub type WriteFile = unsafe extern "C" fn(*mut c_void, *const c_void, c_int, *mut c_void) -> c_int;
pub type SeekFile = unsafe extern "C" fn(*mut c_void, i64, c_int, *mut c_void) -> c_int;
pub type TellFile = unsafe extern "C" fn(*mut c_void, *mut c_void) -> i64;
pub type SizeFile = unsafe extern "C" fn(*mut c_void, *mut c_void) -> i64;
pub type CloseFile = unsafe extern "C" fn(*mut c_void, *mut c_void);
pub type FlushFile = unsafe extern "C" fn(*mut c_void, *mut c_void);
pub type SoundEvent = unsafe extern "C" fn(c_int, c_int, *mut c_void);

#[repr(C)]
#[derive(Clone, Copy)]
pub struct FileApi {
    pub read: Option<ReadFile>,
    pub write: Option<WriteFile>,
    pub seek: Option<SeekFile>,
    pub tell: Option<TellFile>,
    pub size: Option<SizeFile>,
    pub close: Option<CloseFile>,
    pub flush: Option<FlushFile>,
    pub set_sound_event: Option<SoundEvent>,
    pub userdata: *mut c_void,
}

#[repr(C)]
pub struct CoreConfig {
    pub cpu_type: CpuType,
    pub cpu_frequency: u32,
    pub video: VideoType,
    pub frame_buffer: *mut u32,
    pub frame_buffer_len: usize,
    pub enabled_devices: u32,
    pub file_api: *const FileApi,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct Step {
    pub cycles: u32,
    pub repeat: bool,
    pub div_zero: bool,
    pub undocumented: bool,
    pub invalid: bool,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct Registers {
    pub ax: u16,
    pub bx: u16,
    pub cx: u16,
    pub dx: u16,
    pub sp: u16,
    pub bp: u16,
    pub si: u16,
    pub di: u16,
    pub cs: u16,
    pub ss: u16,
    pub ds: u16,
    pub es: u16,
    pub ip: u16,
    pub flags: u16,
    pub debug: bool,
}

extern "C" {
    pub fn vxt_core_context_size() -> usize;
    pub fn vxt_core_context_alignment() -> usize;
    pub fn vxt_core_context_init(storage: *mut c_void);
    pub fn vxt_core_context_enter(context: *mut c_void) -> *mut c_void;
    pub fn vxt_core_create(config: *const CoreConfig) -> bool;
    pub fn vxt_core_destroy();
    pub fn vxt_core_reset() -> bool;
    pub fn vxt_core_run_cycles(cycles: u32) -> Step;
    pub fn vxt_core_run_for(microseconds: u64) -> Step;
    pub fn vxt_core_set_framebuffer(frame_buffer: *mut u32);
    pub fn vxt_core_video_width() -> u32;
    pub fn vxt_core_video_height() -> u32;
    pub fn vxt_core_push_key(scancode: u8) -> bool;
    pub fn vxt_core_set_time(epoch_seconds: i64) -> bool;
    pub fn vxt_core_mount_disk(drive: c_int, handle: *mut c_void) -> bool;
    pub fn vxt_core_unmount_disk(drive: c_int) -> bool;
    pub fn vxt_core_read_memory(address: u32) -> u8;
    pub fn vxt_core_write_memory(address: u32, value: u8);
    pub fn vxt_core_registers() -> *mut Registers;
    pub fn vxt_core_generate_audio_sample() -> i16;
    pub fn vxt_core_configure(
        section: *const c_char,
        key: *const c_char,
        value: *const c_char,
    ) -> bool;
}

pub type TimerId = i32;

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum LogLevel {
    Debug = 0,
    Info = 1,
    Warn = 2,
    Error = 3,
    Panic = 4,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum DebugEventType {
    Interrupt = 0,
    SegmentLoad = 1,
    IoIn = 2,
    IoOut = 3,
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct DebugEvent {
    pub type_: DebugEventType,
    pub value: u16,
    pub aux: u16,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Peripheral {
    pub class: u32,
    pub install: Option<unsafe extern "C" fn(*mut Peripheral) -> bool>,
    pub destroy: Option<unsafe extern "C" fn(*mut Peripheral)>,
    pub reset: Option<unsafe extern "C" fn(*mut Peripheral) -> bool>,
    pub config: Option<
        unsafe extern "C" fn(*mut Peripheral, *const c_char, *const c_char, *const c_char) -> bool,
    >,
    pub name: Option<unsafe extern "C" fn(*mut Peripheral) -> *const c_char>,
    pub read: Option<unsafe extern "C" fn(*mut Peripheral, u32) -> u8>,
    pub write: Option<unsafe extern "C" fn(*mut Peripheral, u32, u8)>,
    pub io_in: Option<unsafe extern "C" fn(*mut Peripheral, u16) -> u8>,
    pub io_out: Option<unsafe extern "C" fn(*mut Peripheral, u16, u8)>,
    pub timer: Option<unsafe extern "C" fn(*mut Peripheral, TimerId, u32)>,
    pub pic_next: Option<unsafe extern "C" fn(*mut Peripheral) -> c_int>,
    pub pic_irq: Option<unsafe extern "C" fn(*mut Peripheral, u32)>,
    pub dma_read: Option<unsafe extern "C" fn(*mut Peripheral, u32) -> u8>,
    pub dma_write: Option<unsafe extern "C" fn(*mut Peripheral, u32, u8)>,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct VideoConfig {
    pub frame_buffer: *mut u32,
    pub modeset_callback: Option<unsafe extern "C" fn(u32, u32)>,
}

pub type InputState = unsafe extern "C" fn(u32, u32, u32, u32) -> i16;
pub type FileLoad = unsafe extern "C" fn(*const c_char, *mut usize, *mut c_void) -> *const u8;
pub type FileRelease = unsafe extern "C" fn(*const u8, *mut c_void);

#[repr(C)]
#[derive(Clone, Copy)]
pub struct FileLoader {
    pub load: Option<FileLoad>,
    pub release: Option<FileRelease>,
    pub userdata: *mut c_void,
}

pub type LogFunc = unsafe extern "C" fn(LogLevel, *const c_char, *mut c_void);
pub type DebugEventHook = unsafe extern "C" fn(DebugEvent, *mut c_void);

#[repr(C)]
#[derive(Clone, Copy)]
pub struct ModuleEntry {
    pub name: *const c_char,
    pub create: Option<unsafe extern "C" fn(*const c_char) -> bool>,
}

pub const CLASS_GENERIC: u32 = 1 << 0;
pub const CLASS_DEBUGGER: u32 = 1 << 1;
pub const CLASS_PIC: u32 = 1 << 2;
pub const CLASS_DMA: u32 = 1 << 3;
pub const CLASS_PPI: u32 = 1 << 4;
pub const CLASS_PIT: u32 = 1 << 5;
pub const CLASS_UART: u32 = 1 << 6;
pub const CLASS_VIDEO: u32 = 1 << 7;
pub const CLASS_AUDIO: u32 = 1 << 8;

pub const FLAG_CARRY: u16 = 1 << 0;
pub const FLAG_RESERVED_0: u16 = 1 << 1;
pub const FLAG_PARITY: u16 = 1 << 2;
pub const FLAG_AUXILIARY: u16 = 1 << 4;
pub const FLAG_ZERO: u16 = 1 << 6;
pub const FLAG_SIGN: u16 = 1 << 7;
pub const FLAG_TRAP: u16 = 1 << 8;
pub const FLAG_INTERRUPT: u16 = 1 << 9;
pub const FLAG_DIRECTION: u16 = 1 << 10;
pub const FLAG_OVERFLOW: u16 = 1 << 11;
pub const VALID_LOW_FLAGS: u16 = FLAG_CARRY | FLAG_PARITY | FLAG_AUXILIARY | FLAG_ZERO | FLAG_SIGN;
pub const VALID_HIGH_FLAGS: u16 = FLAG_TRAP | FLAG_INTERRUPT | FLAG_DIRECTION | FLAG_OVERFLOW;
pub const VALID_FLAGS: u16 = VALID_LOW_FLAGS | VALID_HIGH_FLAGS;
pub const RESERVED_HIGH: u16 = 0xF000;
pub const MAIN_OSCILLATOR: u32 = 14_318_180;
pub const DEFAULT_CPU_FREQUENCY: u32 = MAIN_OSCILLATOR / 3;
pub const MAX_PERIPHERALS: usize = 64;
pub const MAX_TIMERS: usize = 256;
pub const MAIN_MEMORY_SIZE: usize = 0x100000;
pub const PREFETCH_QUEUE_SIZE: usize = 4;
pub const CYCLES_PER_FETCH: u32 = 2;
pub const PIT_FREQUENCY: u32 = MAIN_OSCILLATOR / 12;
pub const DISK_SECTOR_SIZE: usize = 512;
pub const DISK_BOOT_ADDRESS: u32 = 0x7C00;
pub const DISK_FILE_READ: u32 = 1 << 0;
pub const DISK_FILE_WRITE: u32 = 1 << 1;
pub const DISK_FILE_READ_WRITE: u32 = DISK_FILE_READ | DISK_FILE_WRITE;
pub const DISK_FILE_UPDATE_EXISTING: u32 = 1 << 2;
pub const DISK_NOT_READY: c_int = -2;
pub const PPI_DEFAULT_SWITCHES: u8 = 0x2E;
pub const PPI_TONE_VOLUME: i16 = 8192;
pub const PPI_KB_QUEUE_SIZE: usize = 16;
pub const RTC_CMOS_SIZE: usize = 64;
pub const EMS_MEMORY_SIZE: usize = 0x200000;
pub const DEBUG_PORT_DEFAULT: u16 = 12088;

pub const SOUND_FLOPPY_SEEK: c_int = 0;
pub const SOUND_FLOPPY_READ: c_int = 1;
pub const SOUND_FLOPPY_WRITE: c_int = 2;
pub const SOUND_HDD_SEEK: c_int = 3;
pub const SOUND_HDD_READ: c_int = 4;
pub const SOUND_HDD_WRITE: c_int = 5;
pub const SOUND_HOSTFS_ACCESS: c_int = 6;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct PitChannel {
    pub enabled: bool,
    pub toggle: bool,
    pub counter: u16,
    pub latch: u16,
    pub chdata: u16,
    pub mode: u8,
    pub op_mode: u8,
}

#[repr(C)]
pub struct Pic {
    pub base: Peripheral,
    pub mask_reg: u8,
    pub request_reg: u8,
    pub service_reg: u8,
    pub icw_step: u8,
    pub read_mode: u8,
    pub icw: [u8; 5],
}

#[repr(C)]
pub struct Pit {
    pub base: Peripheral,
    pub channels: [PitChannel; 3],
    pub ticker: f64,
}

#[repr(C)]
pub struct DmaChannel {
    pub masked: bool,
    pub auto_init: bool,
    pub request: bool,
    pub operation: u8,
    pub mode: u8,
    pub count: u32,
    pub reload_count: u32,
    pub addr: u32,
    pub reload_addr: u32,
    pub addr_step: u32,
    pub page: u32,
}

#[repr(C)]
pub struct Dma {
    pub base: Peripheral,
    pub flip: bool,
    pub m2m: bool,
    pub channels: [DmaChannel; 4],
}

#[repr(C)]
pub struct Ppi {
    pub base: Peripheral,
    pub data_port: u8,
    pub port_61: u8,
    pub xt_switches: u8,
    pub spk_enabled: bool,
    pub spk_sample_index: i64,
    pub audio_freq: u32,
    pub pit: *mut Pit,
    pub kb_queue: [u8; 16],
    pub kb_head: u32,
    pub kb_queue_count: u32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct CrtcCursor {
    pub blink: bool,
    pub visible: bool,
    pub start: u8,
    pub end: u8,
    pub offset: u16,
}

#[repr(C)]
pub struct Cga {
    pub base: Peripheral,
    pub mem: [u8; 0x10000],
    pub is_dirty: bool,
    pub frame_buffer: *mut u32,
    pub modeset_callback: Option<unsafe extern "C" fn(u32, u32)>,
    pub cursor: CrtcCursor,
    pub scanline_timer: TimerId,
    pub scanline: u32,
    pub retrace: u32,
    pub mode_ctrl_reg: u8,
    pub color_ctrl_reg: u8,
    pub status_reg: u8,
    pub crt_addr: u8,
    pub crt_reg: [u8; 18],
}

#[repr(C)]
pub struct EgaRegisters {
    pub feature_ctrl_reg: u8,
    pub status_reg: u8,
    pub status_reg_0: u8,
    pub flip_3c0: bool,
    pub misc_output: u8,
    pub crt_addr: u8,
    pub attr_addr: u8,
    pub seq_addr: u8,
    pub gfx_addr: u8,
    pub crt_reg: [u8; 0x100],
    pub attr_reg: [u8; 0x100],
    pub seq_reg: [u8; 0x100],
    pub gfx_reg: [u8; 0x100],
}

#[repr(C)]
pub struct Ega {
    pub base: Peripheral,
    pub mem: [u8; 0x40000],
    pub is_dirty: bool,
    pub frame_buffer: *mut u32,
    pub modeset_callback: Option<unsafe extern "C" fn(u32, u32)>,
    pub cursor: CrtcCursor,
    pub scanline_timer: TimerId,
    pub refresh_timer: TimerId,
    pub scanline: u32,
    pub vtotal: u32,
    pub retrace_phase: bool,
    pub width: u32,
    pub height: u32,
    pub bpp: u8,
    pub textmode: bool,
    pub mem_latch: [u8; 4],
    pub dip_switches: u8,
    pub regs: EgaRegisters,
}

#[repr(C)]
pub struct Hgc {
    pub base: Peripheral,
    pub mem: [u8; 0x10000],
    pub is_dirty: bool,
    pub frame_buffer: *mut u32,
    pub modeset_callback: Option<unsafe extern "C" fn(u32, u32)>,
    pub cursor: CrtcCursor,
    pub scanline_timer: TimerId,
    pub scanline: u32,
    pub retrace: u32,
    pub mode_ctrl_reg: u8,
    pub config_reg: u8,
    pub status_reg: u8,
    pub crt_addr: u8,
    pub crt_reg: [u8; 18],
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct UartRegisters {
    pub divisor: u16,
    pub ien: u8,
    pub lcr: u8,
    pub mcr: u8,
    pub lsr: u8,
    pub msr: u8,
}

pub type UartConfig =
    unsafe extern "C" fn(*mut Peripheral, *const UartRegisters, c_int, *mut c_void);
pub type UartData = unsafe extern "C" fn(*mut Peripheral, u8, *mut c_void);
pub type UartReady = unsafe extern "C" fn(*mut Peripheral, *mut c_void);

#[repr(C)]
#[derive(Clone, Copy)]
pub struct UartInterface {
    pub config: Option<UartConfig>,
    pub data: Option<UartData>,
    pub ready: Option<UartReady>,
    pub userdata: *mut c_void,
}

#[repr(C)]
pub struct Uart {
    pub base: Peripheral,
    pub regs: UartRegisters,
    pub callbacks: UartInterface,
    pub base_port: u16,
    pub irq: u32,
    pub pending: u8,
    pub prev_msr: u8,
    pub has_rx_data: bool,
    pub rx_data: u8,
    pub tx_data: u8,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct JoystickAxis {
    pub pos: f64,
    pub elapsed: f64,
    pub timing: bool,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct JoystickStick {
    pub x: JoystickAxis,
    pub y: JoystickAxis,
}

#[repr(C)]
pub struct Joystick {
    pub base: Peripheral,
    pub sticks: [JoystickStick; 2],
    pub buttons: [bool; 4],
    pub tick_timer: TimerId,
    pub poll_timer: TimerId,
}

#[repr(C)]
pub struct Mouse {
    pub base: Peripheral,
    pub uart_port: u16,
    pub uart: *mut Peripheral,
    pub buffer: [u8; 24],
    pub buf_head: u32,
    pub buf_tail: u32,
    pub buf_count: u32,
    pub button_state: u8,
    pub poll_timer: TimerId,
}

#[repr(C)]
pub struct Ems {
    pub base: Peripheral,
    pub mem: [u8; 0x200000],
    pub mem_base: u32,
    pub io_base: u16,
    pub page_selectors: [u8; 4],
}

#[repr(C)]
pub struct Rtc {
    pub base: Peripheral,
    pub io_base: u16,
    pub addr: u8,
    pub busy: u8,
    pub cmos: [u8; 64],
    pub year: c_int,
    pub month: c_int,
    pub day: c_int,
    pub hour: c_int,
    pub minute: c_int,
    pub second: c_int,
    pub weekday: c_int,
}

#[repr(C)]
pub struct Rom {
    pub base: Peripheral,
    pub rom_name: *const c_char,
    pub rom_id: *const c_char,
    pub rom_base: u32,
    pub rom_data: *const u8,
    pub rom_size: u32,
    pub owns_data: bool,
}

pub type DiskOpen = unsafe extern "C" fn(*const c_char, u32) -> *mut c_void;
pub type DiskRead = unsafe extern "C" fn(*mut c_void, *mut c_void, c_int) -> c_int;
pub type DiskWrite = unsafe extern "C" fn(*mut c_void, *const c_void, c_int) -> c_int;
pub type DiskSeek = unsafe extern "C" fn(*mut c_void, i64, c_int) -> c_int;
pub type DiskTell = unsafe extern "C" fn(*mut c_void) -> i64;
pub type DiskClose = unsafe extern "C" fn(*mut c_void);
pub type DiskSize = unsafe extern "C" fn(*mut c_void) -> i64;
pub type DiskFlush = unsafe extern "C" fn(*mut c_void);
pub type DiskSoundEvent = unsafe extern "C" fn(c_int, c_int);

#[repr(C)]
#[derive(Clone, Copy)]
pub struct DiskFileApi {
    pub open: Option<DiskOpen>,
    pub read: Option<DiskRead>,
    pub write: Option<DiskWrite>,
    pub seek: Option<DiskSeek>,
    pub tell: Option<DiskTell>,
    pub close: Option<DiskClose>,
    pub size: Option<DiskSize>,
    pub flush: Option<DiskFlush>,
    pub set_sound_event: Option<DiskSoundEvent>,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct DiskDrive {
    pub fp: *mut c_void,
    pub size: i64,
    pub is_hd: bool,
    pub cylinders: u16,
    pub sectors: u16,
    pub heads: u16,
    pub current_cylinder: u16,
    pub current_head: u16,
    pub status: u8,
    pub error: bool,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct DiskPending {
    pub active: bool,
    pub dsk: u8,
    pub read: bool,
    pub addr: u32,
    pub count: u8,
    pub completed: u8,
    pub lba: i64,
}

#[repr(C)]
pub struct Disk {
    pub base: Peripheral,
    pub boot_drive: u8,
    pub num_hd: u8,
    pub floppy_timing: bool,
    pub harddrive_timing: bool,
    pub drives: [DiskDrive; 256],
    pub file_api: DiskFileApi,
    pub pending: DiskPending,
    pub pending_buffer: [u8; 512],
}

pub type HostOpen = unsafe extern "C" fn(*const c_char, u32, u32) -> *mut c_void;
pub type HostClose = unsafe extern "C" fn(*mut c_void);
pub type HostRead = unsafe extern "C" fn(*mut c_void, *mut c_void, u64) -> i64;
pub type HostWrite = unsafe extern "C" fn(*mut c_void, *const c_void, u64) -> i64;
pub type HostSeek = unsafe extern "C" fn(*mut c_void, i64, c_int) -> i64;
pub type HostSize = unsafe extern "C" fn(*mut c_void) -> i64;
pub type HostRemove = unsafe extern "C" fn(*const c_char) -> c_int;
pub type HostRename = unsafe extern "C" fn(*const c_char, *const c_char) -> c_int;
pub type HostStat = unsafe extern "C" fn(*const c_char, *mut i32) -> c_int;
pub type HostMkdir = unsafe extern "C" fn(*const c_char) -> c_int;
pub type HostOpenDir = unsafe extern "C" fn(*const c_char, bool) -> *mut c_void;
pub type HostReadDir = unsafe extern "C" fn(*mut c_void) -> bool;
pub type HostDirName = unsafe extern "C" fn(*mut c_void) -> *const c_char;
pub type HostDirIsDir = unsafe extern "C" fn(*mut c_void) -> bool;
pub type HostCloseDir = unsafe extern "C" fn(*mut c_void) -> c_int;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct HostFsVfs {
    pub open: Option<HostOpen>,
    pub close: Option<HostClose>,
    pub read: Option<HostRead>,
    pub write: Option<HostWrite>,
    pub seek: Option<HostSeek>,
    pub size: Option<HostSize>,
    pub remove: Option<HostRemove>,
    pub rename: Option<HostRename>,
    pub stat: Option<HostStat>,
    pub mkdir: Option<HostMkdir>,
    pub opendir: Option<HostOpenDir>,
    pub readdir: Option<HostReadDir>,
    pub dirent_get_name: Option<HostDirName>,
    pub dirent_is_dir: Option<HostDirIsDir>,
    pub closedir: Option<HostCloseDir>,
    pub set_sound_event: Option<DiskSoundEvent>,
}

#[repr(C)]
pub struct HostFsProcess {
    pub process_id: u16,
    pub active: bool,
    pub volume_done: bool,
    pub attrib: u16,
    pub entry_index: u16,
    pub pattern: [u8; 12],
    pub path: [c_char; 260],
    pub dir: *mut c_void,
    pub files: [*mut c_void; 16],
}

#[repr(C)]
pub struct HostFs {
    pub base: Peripheral,
    pub root_path: [c_char; 260],
    pub launch_path: [c_char; 260],
    pub processes: [HostFsProcess; 16],
    pub vfs: HostFsVfs,
}

extern "C" {
    pub fn vxt_machine_create() -> bool;
    pub fn vxt_machine_init(cpu_type: CpuType) -> bool;
    pub fn vxt_machine_reset() -> bool;
    pub fn vxt_machine_destroy();
    pub fn vxt_machine_step(cycles: u32) -> Step;
    pub fn vxt_machine_frequency() -> u32;
    pub fn vxt_machine_set_frequency(freq: u32);
    pub fn vxt_machine_registers() -> *mut Registers;
    pub fn vxt_machine_configure(
        section: *const c_char,
        key: *const c_char,
        value: *const c_char,
    ) -> bool;

    pub fn vxt_cpu_init(cpu_type: CpuType);
    pub fn vxt_cpu_reset();
    pub fn vxt_cpu_step() -> Step;
    pub fn vxt_cpu_registers() -> *mut Registers;
    pub fn vxt_cpu_exec_cycles(cycles: u32);

    pub fn vxt_set_video_config(config: *const VideoConfig);
    pub fn vxt_get_video_config() -> *const VideoConfig;
    pub fn vxt_set_input_state_callback(callback: Option<InputState>);
    pub fn vxt_get_input_state_callback() -> Option<InputState>;
    pub fn vxt_set_file_loader(loader: *const FileLoader);
    pub fn vxt_load_file(path: *const c_char, size: *mut usize) -> *const u8;
    pub fn vxt_release_file(data: *const u8);

    pub fn vxt_set_log_func(func: Option<LogFunc>);
    pub fn vxt_log(level: LogLevel, format: *const c_char, ...);

    pub fn vxt_register_peripheral(peripheral: *mut Peripheral, name: *const c_char) -> c_int;
    pub fn vxt_peripheral_find_by_name(name: *const c_char) -> *mut Peripheral;
    pub fn vxt_register_memory_range(peripheral: *mut Peripheral, from: u32, to: u32);
    pub fn vxt_register_io_range(peripheral: *mut Peripheral, from: u16, to: u16);
    pub fn vxt_register_timer(peripheral: *mut Peripheral, interval_us: u32) -> TimerId;
    pub fn vxt_set_timer_interval(peripheral: *mut Peripheral, id: TimerId, interval_us: u32);
    pub fn vxt_bus_read(address: u32) -> u8;
    pub fn vxt_bus_write(address: u32, value: u8);
    pub fn vxt_bus_io_in(port: u16) -> u8;
    pub fn vxt_bus_io_out(port: u16, value: u8);
    pub fn vxt_set_debug_event_hook(hook: Option<DebugEventHook>, userdata: *mut c_void);
    pub fn vxt_bus_debug_event(event: DebugEvent);
    pub fn vxt_bus_interrupt(irq: u32);
    pub fn vxt_bus_pic_next() -> c_int;
    pub fn vxt_peripheral_count() -> c_int;
    pub fn vxt_peripheral_get(index: c_int) -> *mut Peripheral;
    pub fn vxt_peripheral_find_class(class_mask: u32) -> *mut Peripheral;
    pub fn vxt_update_timers(cycles: u32);
    pub fn vxt_allocate_peripheral(size: usize) -> *mut c_void;
    pub fn vxt_peripheral_zero_state(peripheral: *mut Peripheral, struct_size: usize);
    pub fn vxt_peripheral_manager_reset();
    pub fn vxt_peripheral_destroy_all();
    pub fn vxt_peripheral_install_all() -> bool;
    pub fn vxt_peripheral_reset_all() -> bool;
    pub fn vxt_peripheral_index(peripheral: *const Peripheral) -> c_int;
    pub fn vxt_bus_set_frequency(freq: u32);
    pub fn vxt_bus_frequency() -> u32;
    pub fn vxt_peripheral_print_status(cpu_type: CpuType);

    pub fn vxt_pic_create() -> *mut Pic;
    pub fn vxt_pit_create() -> *mut Pit;
    pub fn vxt_pit_get_frequency(pit: *const Pit, channel: c_int) -> f64;
    pub fn vxt_dma_create() -> *mut Dma;
    pub fn vxt_ppi_create() -> *mut Ppi;
    pub fn vxt_ppi_set_switches(ppi: *mut Ppi, switches: u8);
    pub fn vxt_ppi_get_switches(ppi: *const Ppi) -> u8;
    pub fn vxt_ppi_set_video_switches(ppi: *mut Ppi, monochrome: bool);
    pub fn vxt_ppi_set_audio_frequency(ppi: *mut Ppi, freq: u32);
    pub fn vxt_ppi_push_event(ppi: *mut Ppi, scancode: u8);
    pub fn vxt_ppi_generate_sample(ppi: *mut Ppi) -> i16;
    pub fn vxt_cga_create() -> *mut Cga;
    pub fn vxt_ega_create() -> *mut Ega;
    pub fn vxt_hgc_create() -> *mut Hgc;
    pub fn vxt_uart_create(base_port: u16, irq: u32) -> *mut Uart;
    pub fn vxt_uart_set_callbacks(peripheral: *mut Peripheral, interface: *const UartInterface);
    pub fn vxt_uart_write(peripheral: *mut Peripheral, value: u8);
    pub fn vxt_uart_ready(peripheral: *mut Peripheral) -> bool;
    pub fn vxt_uart_address(peripheral: *mut Peripheral) -> u16;
    pub fn vxt_joystick_create() -> *mut Joystick;
    pub fn vxt_mouse_create() -> *mut Mouse;
    pub fn vxt_ems_create() -> *mut Ems;
    pub fn vxt_rtc_create() -> *mut Rtc;
    pub fn vxt_rtc_set_time(rtc: *mut Rtc, epoch_seconds: i64);
    pub fn vxt_rom_create(name: *const c_char, base: u32, data: *const u8, size: u32) -> *mut Rom;
    pub fn vxt_rom_create_configurable(id: *const c_char) -> *mut Rom;
    pub fn vxt_rom_set_data(rom: *mut Rom, data: *const u8, size: u32);
    pub fn vxt_disk_create(api: *const DiskFileApi) -> *mut Disk;
    pub fn vxt_disk_set_file_api(disk: *mut Disk, api: *const DiskFileApi);
    pub fn vxt_disk_set_boot_drive(disk: *mut Disk, drive: c_int);
    pub fn vxt_disk_mount(disk: *mut Disk, drive: c_int, handle: *mut c_void) -> bool;
    pub fn vxt_disk_unmount(disk: *mut Disk, drive: c_int) -> bool;
    pub fn vxt_disk_size_is_floppy(size: i64) -> bool;
    pub fn vxt_hostfs_create(vfs: *const HostFsVfs) -> *mut HostFs;
    pub fn vxt_hostfs_set_vfs(hostfs: *mut HostFs, vfs: *const HostFsVfs);

    pub fn vxt_rom_module_create(instance: *const c_char) -> bool;
    pub fn vxt_chipset_module_create(instance: *const c_char) -> bool;
    pub fn vxt_disk_module_create(instance: *const c_char) -> bool;
    pub fn vxt_cga_module_create(instance: *const c_char) -> bool;
    pub fn vxt_ega_module_create(instance: *const c_char) -> bool;
    pub fn vxt_hgc_module_create(instance: *const c_char) -> bool;
    pub fn vxt_uart_module_create(instance: *const c_char) -> bool;
    pub fn vxt_hostfs_module_create(instance: *const c_char) -> bool;
    pub fn vxt_mouse_module_create(instance: *const c_char) -> bool;
    pub fn vxt_joystick_module_create(instance: *const c_char) -> bool;
    pub fn vxt_ems_module_create(instance: *const c_char) -> bool;
    pub fn vxt_rtc_module_create(instance: *const c_char) -> bool;
    pub static vxt_module_table: [ModuleEntry; 0];
    pub static vxt_module_table_count: u32;
    pub fn cpu_cycles_apply();
    pub fn utils_memset(dst: *mut c_void, value: c_int, size: usize) -> *mut c_void;
    pub fn utils_memcpy(dst: *mut c_void, src: *const c_void, size: usize) -> *mut c_void;
    pub fn utils_memcmp(a: *const c_void, b: *const c_void, size: usize) -> c_int;
    pub fn utils_strlen(string: *const c_char) -> usize;
    pub fn utils_strcmp(a: *const c_char, b: *const c_char) -> c_int;
    pub fn utils_strlcpy(dst: *mut c_char, src: *const c_char, size: usize) -> usize;
    pub fn utils_strlcat(dst: *mut c_char, src: *const c_char, size: usize) -> usize;
    pub fn utils_strstr(haystack: *const c_char, needle: *const c_char) -> *const c_char;
    pub fn utils_strtoul(string: *const c_char, end: *mut *const c_char, base: c_int) -> c_ulong;
    pub fn utils_parse_bool(value: *const c_char) -> bool;
    pub fn utils_fill_random(dst: *mut u8, size: usize, seed: u32);
    pub fn utils_vsnprintf(
        buffer: *mut c_char,
        size: usize,
        format: *const c_char,
        args: *mut c_void,
    ) -> c_int;
}

#[inline]
pub const fn linear_address(segment: u16, offset: u16) -> u32 {
    segment as u32 * 0x10 + offset as u32
}
