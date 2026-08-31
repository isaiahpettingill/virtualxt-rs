//! SPDX-License-Identifier: 0BSD
//! Safe Rust bindings for the VirtualXT Turbo PC/XT emulator.
//!
//! The emulator writes native XRGB8888 pixels directly into a caller-owned
//! framebuffer. Allocate [`MAX_PIXELS`] pixels, run the machine, and pass the
//! active slice from [`Machine::framebuffer`] to SDL, Bevy, Macroquad, an image
//! encoder, or another renderer. The low-level C ABI is available as [`ffi`].

pub mod ffi;

pub use ffi::{Registers, MAX_HEIGHT, MAX_PIXELS, MAX_WIDTH};
pub use ffi::{ENABLE_EMS, ENABLE_HOSTFS, ENABLE_JOYSTICK, ENABLE_MOUSE, ENABLE_RTC, ENABLE_UART};

use std::ffi::{c_int, c_void, CString, NulError};
use std::fs::File;
use std::io::{Read, Seek, SeekFrom, Write};
use std::marker::PhantomData;
use std::path::Path;
use std::rc::Rc;
use std::time::Duration;

/// CPU model selected when a machine is created.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Cpu {
    I8088,
    V20,
}

impl From<Cpu> for ffi::CpuType {
    fn from(cpu: Cpu) -> Self {
        match cpu {
            Cpu::I8088 => ffi::CpuType::I8088,
            Cpu::V20 => ffi::CpuType::V20,
        }
    }
}

/// Video adapter selected when a machine is created.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Video {
    Cga,
    Ega,
    Hgc,
}

impl From<Video> for ffi::VideoType {
    fn from(video: Video) -> Self {
        match video {
            Video::Cga => ffi::VideoType::Cga,
            Video::Ega => ffi::VideoType::Ega,
            Video::Hgc => ffi::VideoType::Hgc,
        }
    }
}

/// Configuration for a new machine.
pub struct Config<'a> {
    framebuffer: &'a mut [u32],
    cpu: Cpu,
    video: Video,
    frequency: u32,
    enabled_devices: u32,
}

impl<'a> Config<'a> {
    /// Create a default 8088/CGA configuration.
    pub fn new(framebuffer: &'a mut [u32]) -> Self {
        Self {
            framebuffer,
            cpu: Cpu::I8088,
            video: Video::Cga,
            frequency: 0,
            enabled_devices: ffi::ENABLE_EMS | ffi::ENABLE_RTC,
        }
    }

    pub fn cpu(mut self, cpu: Cpu) -> Self {
        self.cpu = cpu;
        self
    }

    pub fn video(mut self, video: Video) -> Self {
        self.video = video;
        self
    }

    /// Set the emulated CPU frequency in Hz. Zero uses the 4.77 MHz XT clock.
    pub fn frequency(mut self, frequency: u32) -> Self {
        self.frequency = frequency;
        self
    }

    /// Enable an optional core device using one of the `ffi::ENABLE_*` flags.
    pub fn enable(mut self, device: u32) -> Self {
        self.enabled_devices |= device;
        self
    }

    /// Disable an optional core device using one of the `ffi::ENABLE_*` flags.
    pub fn disable(mut self, device: u32) -> Self {
        self.enabled_devices &= !device;
        self
    }
}

/// Errors returned by the safe wrapper.
#[derive(Debug)]
pub enum Error {
    FramebufferTooSmall { supplied: usize, required: usize },
    MachineUnavailable,
    DiskMountFailed,
    ConfigurationContainsNul(NulError),
    ConfigurationRejected,
    Io(std::io::Error),
}

impl From<std::io::Error> for Error {
    fn from(error: std::io::Error) -> Self {
        Self::Io(error)
    }
}

impl From<NulError> for Error {
    fn from(error: NulError) -> Self {
        Self::ConfigurationContainsNul(error)
    }
}

/// Result flags from an emulation run.
#[derive(Clone, Copy, Debug, Default)]
pub struct Step {
    pub cycles: u32,
    pub repeat: bool,
    pub div_zero: bool,
    pub undocumented: bool,
    pub invalid: bool,
}

impl From<ffi::Step> for Step {
    fn from(step: ffi::Step) -> Self {
        Self {
            cycles: step.cycles,
            repeat: step.repeat,
            div_zero: step.div_zero,
            undocumented: step.undocumented,
            invalid: step.invalid,
        }
    }
}

/// A running VirtualXT machine.
pub struct Machine<'a> {
    framebuffer: *mut u32,
    framebuffer_len: usize,
    _framebuffer: PhantomData<&'a mut [u32]>,
    // The C core is a process-wide singleton, so a Machine cannot be moved to
    // another thread or shared concurrently.
    _not_send_or_sync: PhantomData<Rc<()>>,
}

impl<'a> Machine<'a> {
    pub fn new(config: Config<'a>) -> Result<Self, Error> {
        let framebuffer = config.framebuffer;
        if framebuffer.len() < MAX_PIXELS {
            return Err(Error::FramebufferTooSmall {
                supplied: framebuffer.len(),
                required: MAX_PIXELS,
            });
        }

        let ptr = framebuffer.as_mut_ptr();
        let len = framebuffer.len();
        let file_api = ffi::FileApi {
            read: Some(read_file),
            write: Some(write_file),
            seek: Some(seek_file),
            tell: Some(tell_file),
            size: Some(size_file),
            close: Some(close_file),
            flush: Some(flush_file),
            set_sound_event: None,
            userdata: std::ptr::null_mut(),
        };
        let c_config = ffi::CoreConfig {
            cpu_type: config.cpu.into(),
            cpu_frequency: config.frequency,
            video: config.video.into(),
            frame_buffer: ptr,
            frame_buffer_len: len,
            enabled_devices: config.enabled_devices,
            file_api: &file_api,
        };

        let created = unsafe { ffi::vxt_core_create(&c_config) };
        if !created {
            return Err(Error::MachineUnavailable);
        }

        Ok(Self {
            framebuffer: ptr,
            framebuffer_len: len,
            _framebuffer: PhantomData,
            _not_send_or_sync: PhantomData,
        })
    }

    pub fn reset(&mut self) -> bool {
        unsafe { ffi::vxt_core_reset() }
    }

    pub fn run_cycles(&mut self, cycles: u32) -> Step {
        unsafe { ffi::vxt_core_run_cycles(cycles).into() }
    }

    pub fn run_for(&mut self, duration: Duration) -> Step {
        let micros = duration.as_micros().min(u64::MAX as u128) as u64;
        unsafe { ffi::vxt_core_run_for(micros).into() }
    }

    /// Return the current native video dimensions and an XRGB8888 pixel slice.
    pub fn framebuffer(&self) -> (&[u32], usize, usize) {
        let width = unsafe { ffi::vxt_core_video_width() as usize };
        let height = unsafe { ffi::vxt_core_video_height() as usize };
        let pixels = width.saturating_mul(height).min(self.framebuffer_len);
        let slice = unsafe { std::slice::from_raw_parts(self.framebuffer, pixels) };
        (slice, width, height)
    }

    pub fn push_key(&mut self, scancode: u8, pressed: bool) -> bool {
        let code = if pressed {
            scancode & 0x7F
        } else {
            scancode | 0x80
        };
        unsafe { ffi::vxt_core_push_key(code) }
    }

    /// Update the emulated RTC from a Unix timestamp.
    pub fn set_time(&mut self, epoch_seconds: i64) -> bool {
        unsafe { ffi::vxt_core_set_time(epoch_seconds) }
    }

    pub fn mount_disk(&mut self, drive: u8, file: File) -> Result<(), Error> {
        let handle = Box::into_raw(Box::new(file)) as *mut c_void;
        let mounted = unsafe { ffi::vxt_core_mount_disk(drive as c_int, handle) };
        if mounted {
            Ok(())
        } else {
            unsafe {
                drop(Box::from_raw(handle as *mut File));
            }
            Err(Error::DiskMountFailed)
        }
    }

    pub fn mount_disk_path(&mut self, drive: u8, path: impl AsRef<Path>) -> Result<(), Error> {
        let file = std::fs::OpenOptions::new()
            .read(true)
            .write(true)
            .open(path)?;
        self.mount_disk(drive, file)
    }

    pub fn unmount_disk(&mut self, drive: u8) -> bool {
        unsafe { ffi::vxt_core_unmount_disk(drive as c_int) }
    }

    pub fn read_memory(&self, address: u32) -> u8 {
        unsafe { ffi::vxt_core_read_memory(address) }
    }

    pub fn write_memory(&mut self, address: u32, value: u8) {
        unsafe { ffi::vxt_core_write_memory(address, value) }
    }

    pub fn registers(&mut self) -> &mut Registers {
        unsafe { &mut *ffi::vxt_core_registers() }
    }

    pub fn audio_sample(&mut self) -> i16 {
        unsafe { ffi::vxt_core_generate_audio_sample() }
    }

    pub fn configure(&mut self, section: &str, key: &str, value: &str) -> Result<bool, Error> {
        let section = CString::new(section)?;
        let key = CString::new(key)?;
        let value = CString::new(value)?;
        let accepted =
            unsafe { ffi::vxt_core_configure(section.as_ptr(), key.as_ptr(), value.as_ptr()) };
        if accepted {
            Ok(true)
        } else {
            Err(Error::ConfigurationRejected)
        }
    }
}

impl Drop for Machine<'_> {
    fn drop(&mut self) {
        unsafe {
            ffi::vxt_core_destroy();
        }
    }
}

unsafe extern "C" fn read_file(
    handle: *mut c_void,
    buffer: *mut c_void,
    size: c_int,
    _userdata: *mut c_void,
) -> c_int {
    if handle.is_null() || buffer.is_null() || size < 0 {
        return -1;
    }
    let file = &mut *(handle as *mut File);
    let output = std::slice::from_raw_parts_mut(buffer as *mut u8, size as usize);
    file.read(output).map(|n| n as c_int).unwrap_or(-1)
}

unsafe extern "C" fn write_file(
    handle: *mut c_void,
    buffer: *const c_void,
    size: c_int,
    _userdata: *mut c_void,
) -> c_int {
    if handle.is_null() || buffer.is_null() || size < 0 {
        return -1;
    }
    let file = &mut *(handle as *mut File);
    let input = std::slice::from_raw_parts(buffer as *const u8, size as usize);
    file.write(input).map(|n| n as c_int).unwrap_or(-1)
}

unsafe extern "C" fn seek_file(
    handle: *mut c_void,
    offset: i64,
    whence: c_int,
    _userdata: *mut c_void,
) -> c_int {
    if handle.is_null() {
        return -1;
    }
    let from = match whence {
        0 if offset >= 0 => SeekFrom::Start(offset as u64),
        1 => SeekFrom::Current(offset),
        2 => SeekFrom::End(offset),
        _ => return -1,
    };
    (&mut *(handle as *mut File))
        .seek(from)
        .map(|_| 0)
        .unwrap_or(-1)
}

unsafe extern "C" fn tell_file(handle: *mut c_void, _userdata: *mut c_void) -> i64 {
    if handle.is_null() {
        return -1;
    }
    (&mut *(handle as *mut File))
        .stream_position()
        .map(|n| n as i64)
        .unwrap_or(-1)
}

unsafe extern "C" fn size_file(handle: *mut c_void, _userdata: *mut c_void) -> i64 {
    if handle.is_null() {
        return -1;
    }
    (&*(handle as *mut File))
        .metadata()
        .map(|m| m.len() as i64)
        .unwrap_or(-1)
}

unsafe extern "C" fn close_file(handle: *mut c_void, _userdata: *mut c_void) {
    if !handle.is_null() {
        drop(Box::from_raw(handle as *mut File));
    }
}

unsafe extern "C" fn flush_file(handle: *mut c_void, _userdata: *mut c_void) {
    if !handle.is_null() {
        let _ = (&mut *(handle as *mut File)).flush();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn creates_and_runs_a_machine_in_a_caller_buffer() {
        let mut framebuffer = vec![0u32; MAX_PIXELS];
        let mut machine = Machine::new(Config::new(&mut framebuffer)).unwrap();
        let step = machine.run_cycles(1000);
        let (pixels, width, height) = machine.framebuffer();

        assert!(step.cycles >= 1000);
        assert!(width > 0 && width <= MAX_WIDTH);
        assert!(height > 0 && height <= MAX_HEIGHT);
        assert_eq!(pixels.len(), width * height);
    }
}
