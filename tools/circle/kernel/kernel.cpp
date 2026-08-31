// Copyright (c) 2019-2026 Andreas T Jonsson <mail@andreasjonsson.se>
//
// This software is provided 'as-is', without any express or implied
// warranty. In no event will the authors be held liable for any damages
// arising from the use of this software.
//
// Permission is granted to anyone to use this software for any purpose,
// including commercial applications, and to alter it and redistribute it
// freely, subject to the following restrictions:
//
// 1. The origin of this software must not be misrepresented; you must not
//    claim that you wrote the original software. If you use this software
//    in a product, an acknowledgment in the product documentation would be
//    appreciated but is not required.
//
// 2. Altered source versions must be plainly marked as such, and must not be
//    misrepresented as being the original software.
//
// 3. This notice may not be removed or altered from any source
//    distribution.

#include "kernel.h"
#include "emuloop.h"
#include "keymap.h"

#include <circle/string.h>
#include <circle/startup.h>
#include <circle/util.h>
#include <circle/new.h>
#include <circle/stdarg.h>
#include <circle/spinlock.h>
#include <circle/atomic.h>
#include <circle/synchronize.h>
#include <fatfs/ff.h>
#include <assert.h>

#include <libretro.h>

// Disk constants (avoid including disk.h from C++ due to 'class' keyword conflict).
#define VXT_DISK_SECTOR_SIZE 512
#define VXT_DISK_NOT_READY  (-2)

CKernel *CKernel::s_pThis = 0;

// ── Input state (shared with emulation thread) ────────────────────────────

static bool key_states_current[RETROK_LAST] = {false};
static bool key_states[RETROK_LAST] = {false};
static volatile bool keyboard_updated = false;

static int16_t mouse_x = 0, mouse_y = 0;
static bool mouse_left = false, mouse_right = false;
static volatile bool mouse_updated = false;

static int16_t gamepad_axis_x[MAX_GAMEPADS] = {0};
static int16_t gamepad_axis_y[MAX_GAMEPADS] = {0};
static bool gamepad_buttons[MAX_GAMEPADS][16] = {{false}};

// ── Logging ───────────────────────────────────────────────────────────────

static bool enable_logging = false;
static FIL log_file = {0};

extern "C" void log_printf(enum retro_log_level level, const char *fmt, ...) {
	va_list args;
	va_start(args, fmt);

	CString prefix;
	switch (level) {
		case RETRO_LOG_DEBUG:
			prefix += "[DEBUG] ";
			break;
		case RETRO_LOG_INFO:
			prefix += "[INFO] ";
			break;
		case RETRO_LOG_WARN:
			prefix += "[WARNING] ";
			break;
		case RETRO_LOG_ERROR:
			prefix += "[ERROR] ";
			break;
		default:
			break;
	}

	CString msg;
	msg.FormatV(fmt, args);
	prefix += msg;
	if (prefix.c_str()[prefix.GetLength() - 1] != '\n')
		prefix += "\n";

	f_write(&log_file, prefix, prefix.GetLength(), 0);
	f_sync(&log_file);
	va_end(args);
}

extern "C" void no_log_printf(enum retro_log_level level, const char *fmt, ...) {
	(void)level;
	(void)fmt;
}

// ── VFS (FatFS-backed + USB block device passthrough) ─────────────────────
//
// USB storage is resolved lazily on first I/O.  This means the emulator can
// boot immediately without waiting for USB enumeration (which can take 2-3s).
// During POST the USB stack enumerates in the background.  When the BIOS
// eventually tries to read the boot sector the device will (usually) be ready.
// If not, the read fails just like accessing an empty real floppy drive.

static FIL vfs_handles[0x100] = {0};

#define USB_HANDLE_TAG   0x10000
#define MAX_USB_DEVICES  8

struct USBBlockDevice {
	u64      offset;
	bool     active;
	char     prefix[8];   // "ufd" or "umsd"
	unsigned num;         // 0 = auto-detect, >0 = exact device number
};

static USBBlockDevice usb_devices[MAX_USB_DEVICES] = {{0}};
static CSpinLock      usb_spinlock;

static inline bool IsUSBHandle(struct retro_vfs_file_handle *stream) {
	return ((uintptr_t)stream >= USB_HANDLE_TAG);
}

static inline unsigned USBHandleIndex(struct retro_vfs_file_handle *stream) {
	return (unsigned)((uintptr_t)stream - USB_HANDLE_TAG);
}

static CDevice *ResolveUSBDevice(const char *prefix, unsigned num) {
	if (strcmp(prefix, "ufd") == 0) {
		if (num == 0) {
			for (unsigned i = 1; i <= MAX_USB_DEVICES; i++) {
				CDevice *dev = CDeviceNameService::Get()->GetDevice("ufd", i, TRUE);
				if (dev) return dev;
			}
		} else if (num <= MAX_USB_DEVICES) {
			return CDeviceNameService::Get()->GetDevice("ufd", num, TRUE);
		}
	} else if (strcmp(prefix, "umsd") == 0) {
		if (num == 0) {
			for (unsigned i = 1; i <= MAX_USB_DEVICES; i++) {
				CDevice *dev = CDeviceNameService::Get()->GetDevice("umsd", i, TRUE);
				if (dev) return dev;
			}
		} else if (num <= MAX_USB_DEVICES) {
			return CDeviceNameService::Get()->GetDevice("umsd", num, TRUE);
		}
	}
	return 0;
}

static bool IsUSBFloppy(const USBBlockDevice *usb) {
	return strcmp(usb->prefix, "ufd") == 0;
}

static u64 USBFallbackSize(const USBBlockDevice *usb) {
	return IsUSBFloppy(usb) ? 1474560 : (u64)-1;
}

static bool ParseUSBPath(const char *path, char *out_prefix, unsigned *out_num) {
	if (strcmp(path, "usbfd:") == 0) {
		strcpy(out_prefix, "ufd");
		*out_num = 0;
		return true;
	}
	if (strcmp(path, "usbhd:") == 0) {
		strcpy(out_prefix, "umsd");
		*out_num = 0;
		return true;
	}
	if (strncmp(path, "ufd", 3) == 0) {
		strcpy(out_prefix, "ufd");
		*out_num = (unsigned)atoi(path + 3);
		return true;
	}
	if (strncmp(path, "umsd", 4) == 0) {
		strcpy(out_prefix, "umsd");
		*out_num = (unsigned)atoi(path + 4);
		return true;
	}
	return false;
}

static struct retro_vfs_file_handle *AllocUSBHandle(const char *prefix, unsigned num) {
	usb_spinlock.Acquire();
	for (unsigned i = 0; i < MAX_USB_DEVICES; i++) {
		if (!usb_devices[i].active) {
			usb_devices[i].offset  = 0;
			usb_devices[i].active  = true;
			strcpy(usb_devices[i].prefix, prefix);
			usb_devices[i].num     = num;
			usb_spinlock.Release();
			return (struct retro_vfs_file_handle *)(uintptr_t)(USB_HANDLE_TAG + i);
		}
	}
	usb_spinlock.Release();
	return 0;
}

extern "C" struct retro_vfs_file_handle *vfs_open(const char *path, unsigned mode, unsigned hints) {
	(void)hints;
	(void)mode;

	// Try USB block device paths first (always succeeds, device resolved lazily)
	char prefix[8] = {0};
	unsigned num = 0;
	if (ParseUSBPath(path, prefix, &num))
		return AllocUSBHandle(prefix, num);

	// Fall back to FatFS file
	for (uintptr_t i = 1; i < 0x100; i++) {
		FIL *handle = &vfs_handles[i];
		FIL zero = {0};

		if (!memcmp(handle, &zero, sizeof(FIL))) {
			BYTE m = 0;
			if (mode & RETRO_VFS_FILE_ACCESS_READ)
				m |= FA_READ;
			if (mode & RETRO_VFS_FILE_ACCESS_WRITE)
				m |= FA_WRITE;
			if (mode & RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING)
				m |= FA_OPEN_EXISTING;
			else
				m |= FA_OPEN_ALWAYS;

			if (f_open(handle, path, m) != FR_OK) {
				memset(handle, 0, sizeof(FIL));
				return 0;
			}
			return (struct retro_vfs_file_handle*)i;
		}
	}
	return 0;
}

extern "C" int vfs_close(struct retro_vfs_file_handle *stream) {
	if (IsUSBHandle(stream)) {
		unsigned idx = USBHandleIndex(stream);
		if (idx < MAX_USB_DEVICES) {
			usb_spinlock.Acquire();
			usb_devices[idx].active = false;
			usb_spinlock.Release();
		}
		return 0;
	}

	FIL *handle = &vfs_handles[(uintptr_t)stream];
	f_close(handle);
	memset(handle, 0, sizeof(FIL));
	return 0;
}

extern "C" int vfs_flush(struct retro_vfs_file_handle *stream) {
	if (IsUSBHandle(stream))
		return 0;  // USB block devices: no-op

	FIL *handle = &vfs_handles[(uintptr_t)stream];
	f_sync(handle);
	return 0;
}

extern "C" int64_t vfs_size(struct retro_vfs_file_handle *stream) {
	if (IsUSBHandle(stream)) {
		unsigned idx = USBHandleIndex(stream);
		if (idx >= MAX_USB_DEVICES)
			return -1;
		usb_spinlock.Acquire();
		USBBlockDevice *usb = &usb_devices[idx];
		CDevice *dev = ResolveUSBDevice(usb->prefix, usb->num);
		u64 size = dev ? dev->GetSize() : USBFallbackSize(usb);
		usb_spinlock.Release();
		return (int64_t)size;
	}

	FIL *handle = &vfs_handles[(uintptr_t)stream];
	return f_size(handle);
}

extern "C" int64_t vfs_tell(struct retro_vfs_file_handle *stream) {
	if (IsUSBHandle(stream)) {
		unsigned idx = USBHandleIndex(stream);
		if (idx >= MAX_USB_DEVICES)
			return -1;
		usb_spinlock.Acquire();
		u64 offset = usb_devices[idx].offset;
		usb_spinlock.Release();
		return (int64_t)offset;
	}

	FIL *handle = &vfs_handles[(uintptr_t)stream];
	return f_tell(handle);
}

static int64_t vfs_read_raw(struct retro_vfs_file_handle *stream, void *s, uint64_t len) {
	if (IsUSBHandle(stream)) {
		unsigned idx = USBHandleIndex(stream);
		if (idx >= MAX_USB_DEVICES)
			return -1;

		usb_spinlock.Acquire();
		USBBlockDevice *usb = &usb_devices[idx];
		if (!usb->active) {
			usb_spinlock.Release();
			return -1;
		}
		CDevice *dev = ResolveUSBDevice(usb->prefix, usb->num);
		if (!dev) {
			usb_spinlock.Release();
			return -1;
		}
		u64 offset = usb->offset;
		usb_spinlock.Release();
		dev->Seek(offset);
		int result = dev->Read(s, (size_t)len);
		usb_spinlock.Acquire();
		if (usb->active && result > 0)
			usb->offset += (u64)result;
		usb_spinlock.Release();
		return (int64_t)result;
	}

	FIL *handle = &vfs_handles[(uintptr_t)stream];
	UINT num = 0;
	if (f_read(handle, s, len, &num) != FR_OK)
		return -1;
	return num;
}

static int64_t vfs_write_raw(struct retro_vfs_file_handle *stream, const void *s, uint64_t len) {
	if (IsUSBHandle(stream)) {
		unsigned idx = USBHandleIndex(stream);
		if (idx >= MAX_USB_DEVICES)
			return -1;

		usb_spinlock.Acquire();
		USBBlockDevice *usb = &usb_devices[idx];
		if (!usb->active) {
			usb_spinlock.Release();
			return -1;
		}
		CDevice *dev = ResolveUSBDevice(usb->prefix, usb->num);
		if (!dev) {
			usb_spinlock.Release();
			return -1;
		}
		u64 offset = usb->offset;
		usb_spinlock.Release();
		dev->Seek(offset);
		int result = dev->Write(s, (size_t)len);
		usb_spinlock.Acquire();
		if (usb->active && result > 0)
			usb->offset += (u64)result;
		usb_spinlock.Release();
		return (int64_t)result;
	}

	FIL *handle = &vfs_handles[(uintptr_t)stream];
	UINT num = 0;
	if (f_write(handle, s, len, &num) != FR_OK)
		return -1;
	return num;
}

extern "C" int64_t vfs_seek(struct retro_vfs_file_handle *stream, int64_t offset, int seek_position) {
	if (IsUSBHandle(stream)) {
		unsigned idx = USBHandleIndex(stream);
		if (idx >= MAX_USB_DEVICES)
			return -1;

		usb_spinlock.Acquire();
		USBBlockDevice *usb = &usb_devices[idx];
		if (!usb->active) {
			usb_spinlock.Release();
			return -1;
		}
		u64 size = 0;
		if (seek_position == RETRO_VFS_SEEK_POSITION_END) {
			CDevice *dev = ResolveUSBDevice(usb->prefix, usb->num);
			size = dev ? dev->GetSize() : USBFallbackSize(usb);
			if (size == (u64)-1) {
				usb_spinlock.Release();
				return -1;
			}
		}
		switch (seek_position) {
			case RETRO_VFS_SEEK_POSITION_CURRENT:
				usb->offset += (u64)offset;
				break;
			case RETRO_VFS_SEEK_POSITION_END:
				usb->offset = size + (u64)offset;
				break;
			case RETRO_VFS_SEEK_POSITION_START:
			default:
				usb->offset = (u64)offset;
				break;
		}
		u64 result = usb->offset;
		usb_spinlock.Release();
		return (int64_t)result;
	}

	FIL *handle = &vfs_handles[(uintptr_t)stream];
	FSIZE_t pos;
	switch (seek_position) {
		case RETRO_VFS_SEEK_POSITION_CURRENT:
			pos = f_tell(handle) + offset;
			break;
		case RETRO_VFS_SEEK_POSITION_END:
			pos = f_size(handle) + offset;
			break;
		case RETRO_VFS_SEEK_POSITION_START:
		default:
			pos = offset;
			break;
	}
	return (f_lseek(handle, pos) != FR_OK) ? -1 : (int64_t)pos;
}

// ── USB disk I/O bridge (processed on Core 0) ──────────────────────────────
//
// USB block reads/writes can stall inside Circle.  The emulator runs on
// Core 1, so it submits the operation here and the VXTX BIOS polls while
// Core 0 performs the blocking device call from the main loop.

static struct {
	volatile int active;
	volatile int completed;
	struct retro_vfs_file_handle *fp;
	int size;
	int64_t result;
	uint8_t internal_buffer[VXT_DISK_SECTOR_SIZE];
} g_disk_job;

static bool USBJobDeviceReady(void) {
	if (!IsUSBHandle(g_disk_job.fp))
		return true;

	unsigned idx = USBHandleIndex(g_disk_job.fp);
	if (idx >= MAX_USB_DEVICES)
		return false;

	usb_spinlock.Acquire();
	USBBlockDevice *usb = &usb_devices[idx];
	bool ready = usb->active && ResolveUSBDevice(usb->prefix, usb->num) != 0;
	usb_spinlock.Release();
	return ready;
}

static void usb_disk_process(void) {
	if (!AtomicGet(&g_disk_job.active) || AtomicGet(&g_disk_job.completed))
		return;
	if (!USBJobDeviceReady())
		return;

	bool read = g_disk_job.result >= 0;
	if (read) {
		g_disk_job.result = vfs_read_raw(g_disk_job.fp,
			g_disk_job.internal_buffer, g_disk_job.size);
	} else {
		g_disk_job.result = vfs_write_raw(g_disk_job.fp,
			g_disk_job.internal_buffer, g_disk_job.size);
	}

	DataSyncBarrier();
	AtomicSet(&g_disk_job.completed, 1);
}

static int64_t disk_queue_or_poll_job(struct retro_vfs_file_handle *stream,
	void *s, uint64_t len, bool read)
{
	if (len > VXT_DISK_SECTOR_SIZE)
		return -1;

	if (AtomicGet(&g_disk_job.active) && g_disk_job.fp == stream) {
		if (AtomicGet(&g_disk_job.completed)) {
			DataSyncBarrier();
			if (read && g_disk_job.result > 0)
				memcpy(s, g_disk_job.internal_buffer,
					(size_t)g_disk_job.result);
			int64_t result = g_disk_job.result;
			AtomicSet(&g_disk_job.active, 0);
			AtomicSet(&g_disk_job.completed, 0);
			return result;
		}
		return VXT_DISK_NOT_READY;
	}

	if (AtomicGet(&g_disk_job.active))
		return VXT_DISK_NOT_READY;

	AtomicSet(&g_disk_job.completed, 0);
	g_disk_job.fp = stream;
	g_disk_job.size = (int)len;
	g_disk_job.result = read ? 0 : -1;
	if (!read)
		memcpy(g_disk_job.internal_buffer, s, (size_t)len);
	DataSyncBarrier();
	AtomicSet(&g_disk_job.active, 1);
	return VXT_DISK_NOT_READY;
}

extern "C" int64_t vfs_read(struct retro_vfs_file_handle *stream, void *s, uint64_t len) {
	if (!IsUSBHandle(stream))
		return vfs_read_raw(stream, s, len);

	return disk_queue_or_poll_job(stream, s, len, true);
}

extern "C" int64_t vfs_write(struct retro_vfs_file_handle *stream, const void *s, uint64_t len) {
	if (!IsUSBHandle(stream))
		return vfs_write_raw(stream, s, len);

	return disk_queue_or_poll_job(stream, (void *)s, len, false);
}

// ── Libretro environment and input callbacks ──────────────────────────────

struct retro_frame_time_callback frame_time = {0};
static struct retro_vfs_interface vfs_interface = {0};
static struct retro_keyboard_callback keyboard_cb = {0};

extern "C" {
	void retro_init(void);
	void retro_deinit(void);
	void retro_set_environment(retro_environment_t cb);
	bool retro_load_game(const struct retro_game_info *info);
	void retro_unload_game(void);
	void retro_set_input_poll(retro_input_poll_t cb);
	void retro_set_input_state(retro_input_state_t cb);
	void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb);
	void retro_set_video_refresh(retro_video_refresh_t cb);

	// Forward declarations for callbacks defined in emuloop.cpp
	void video_refresh(const void *data, unsigned width, unsigned height, size_t pitch);
	size_t audio_batch(const int16_t *data, size_t frames);

	void input_poll(void) {
	}

	int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id) {
		if (port >= MAX_GAMEPADS && port != 0)
			return 0;

		switch (device) {
			case RETRO_DEVICE_KEYBOARD:
				if (id < RETROK_LAST)
					return key_states[id] ? 1 : 0;
				return 0;

			case RETRO_DEVICE_MOUSE:
				switch (id) {
					case RETRO_DEVICE_ID_MOUSE_X:
						return mouse_x;
					case RETRO_DEVICE_ID_MOUSE_Y:
						return mouse_y;
					case RETRO_DEVICE_ID_MOUSE_LEFT:
						return mouse_left ? 1 : 0;
					case RETRO_DEVICE_ID_MOUSE_RIGHT:
						return mouse_right ? 1 : 0;
					default:
						return 0;
				}

			case RETRO_DEVICE_ANALOG:
				if (port >= MAX_GAMEPADS)
					return 0;
				if (index == RETRO_DEVICE_INDEX_ANALOG_LEFT) {
					if (id == RETRO_DEVICE_ID_ANALOG_X)
						return gamepad_axis_x[port];
					if (id == RETRO_DEVICE_ID_ANALOG_Y)
						return gamepad_axis_y[port];
				}
				return 0;

			case RETRO_DEVICE_JOYPAD:
				if (port >= MAX_GAMEPADS)
					return 0;
				if (id < 16)
					return gamepad_buttons[port][id] ? 1 : 0;
				return 0;

			default:
				return 0;
		}
	}

	bool retro_environment(unsigned cmd, void *data) {
		switch (cmd) {
			case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: {
				struct retro_log_callback *ret = (struct retro_log_callback*)data;
				ret->log = enable_logging ? &log_printf : &no_log_printf;
				return true;
			}
			case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
				return true;
			case RETRO_ENVIRONMENT_SET_FRAME_TIME_CALLBACK:
				frame_time = *(struct retro_frame_time_callback*)data;
				return true;
			case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
				*((const char**)data) = DRIVE;
				return true;
			case RETRO_ENVIRONMENT_GET_VFS_INTERFACE: {
				memset(&vfs_interface, 0, sizeof(vfs_interface));
				vfs_interface.open = &vfs_open;
				vfs_interface.close = &vfs_close;
				vfs_interface.flush = &vfs_flush;
			vfs_interface.size = &vfs_size;
			vfs_interface.tell = &vfs_tell;
			vfs_interface.read = &vfs_read;
				vfs_interface.write = &vfs_write;
				vfs_interface.seek = &vfs_seek;
				((struct retro_vfs_interface_info*)data)->iface = &vfs_interface;
				return true;
			}
			case RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK:
				keyboard_cb = *(struct retro_keyboard_callback*)data;
				return true;
			case RETRO_ENVIRONMENT_SET_GEOMETRY:
				return true;
			case RETRO_ENVIRONMENT_SET_MESSAGE:
				return true;
			case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
				return true;
			case RETRO_ENVIRONMENT_GET_LED_INTERFACE:
				return false;
			case RETRO_ENVIRONMENT_GET_VARIABLE:
				return false;
			case RETRO_ENVIRONMENT_SET_VARIABLES:
				return true;
			case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
				return true;
			default:
				return false;
		}
	}
}

// ── CKernel implementation ────────────────────────────────────────────────

CKernel::CKernel(void)
:	m_ShutdownMode(ShutdownNone),
	m_CPUThrottle(
		#if RASPPI == 5
			CPUSpeedUnknown
		#else
			CPUSpeedMaximum
		#endif
	),
	m_Timer(&m_Interrupt),
	m_Logger(m_Options.GetLogLevel()),
	m_USBHCI(&m_Interrupt, &m_Timer, TRUE),
	m_EMMC(&m_Interrupt, &m_Timer, 0),
	m_pMouse(0),
	m_pKeyboard(0),
	m_pSound(0)
{
	m_pFrameBuffer = new CBcmFrameBuffer(m_Options.GetWidth(), m_Options.GetHeight(), 16);
	if (!m_pFrameBuffer || !m_pFrameBuffer->Initialize()) {
		delete m_pFrameBuffer;
		m_pFrameBuffer = 0;
		halt();
	}

	for (int i = 0; i < MAX_GAMEPADS; i++)
		m_pGamePad[i] = 0;

	memset(key_states, 0, sizeof(key_states));
	memset(key_states_current, 0, sizeof(key_states_current));

	s_pThis = this;
}

CKernel::~CKernel(void) {
	if (m_pFrameBuffer)
		delete m_pFrameBuffer;
	s_pThis = 0;
}

CKernel *CKernel::Get(void) {
	assert(s_pThis);
	return s_pThis;
}

boolean CKernel::Initialize(void) {
	if (!m_Interrupt.Initialize())
		halt();
	if (!m_Timer.Initialize())
		halt();
	if (!m_USBHCI.Initialize())
		halt();
	if (!m_EMMC.Initialize())
		halt();

	{
		#if RASPPI == 4
			if (!m_Bcm54213.Initialize())
				halt();
		#elif RASPPI == 5
			if (!m_MACB.Initialize())
				halt();
		#endif
	}

	return TRUE;
}

TShutdownMode CKernel::Run(void) {
	FATFS emmc_fs;

	if (f_mount(&emmc_fs, DRIVE, 1) != FR_OK)
		halt();

	const char *log_file_name = m_Options.GetAppOptionString("LOGFILE");
	if (log_file_name && (f_open(&log_file, log_file_name, FA_WRITE|FA_CREATE_ALWAYS) == FR_OK))
		enable_logging = true;

	LOGI("Machine: %s (%s)", CMachineInfo::Get()->GetMachineName(), CMachineInfo::Get()->GetSoCName());

	LOGI("retro_init");
	retro_init();

	LOGI("retro_set_environment");
	retro_set_environment(&retro_environment);

	LOGI("retro_set_video_refresh");
	retro_set_video_refresh(&video_refresh);

	LOGI("retro_set_audio_sample_batch");
	retro_set_audio_sample_batch(&audio_batch);

	LOGI("retro_set_input_poll");
	retro_set_input_poll(&input_poll);

	LOGI("retro_set_input_state");
	retro_set_input_state(&input_state);

	LOGI("retro_load_game");
	struct retro_game_info game_info = { "machine.ini", 0 };
	if (!retro_load_game(&game_info)) {
		LOG(RETRO_LOG_ERROR, "retro_load_game failed");
		halt();
	}

	InitializeAudio();

	CEmuLoop *emuloop = new CEmuLoop(CMemorySystem::Get(), &m_Options, m_pFrameBuffer, m_pSound, m_AudioLatency);
	if (!emuloop || !emuloop->Initialize()) {
		LOG(RETRO_LOG_ERROR, "Could not start emulation thread!");
		halt();
	}

	assert(CLOCKHZ == 1000000);
	u64 input_ticks = CTimer::GetClockTicks64();
	u64 sys_ticks = input_ticks;

	while (m_ShutdownMode == ShutdownNone) {
		u64 ticks = CTimer::GetClockTicks64();

		if ((ticks - sys_ticks) >= (CLOCKHZ * 2)) {
			sys_ticks = ticks;
			m_CPUThrottle.SetOnTemperature();

			if (m_USBHCI.UpdatePlugAndPlay()) {
				if (!m_pKeyboard) {
					m_pKeyboard = (CUSBKeyboardDevice*)m_DeviceNameService.GetDevice("ukbd1", FALSE);
					if (m_pKeyboard) {
						m_pKeyboard->RegisterRemovedHandler(KeyboardRemovedHandler);
						m_pKeyboard->RegisterKeyStatusHandlerRaw(KeyStatusHandlerRaw);
						LOGI("Keyboard connected!");
					}
				}

				if (!m_pMouse) {
					m_pMouse = (CMouseDevice*)m_DeviceNameService.GetDevice("mouse1", FALSE);
					if (m_pMouse) {
						m_pMouse->RegisterRemovedHandler(MouseRemovedHandler);
						m_pMouse->RegisterStatusHandler(MouseStatusHandlerRaw);
						LOGI("Mouse connected!");
					}
				}

				for (unsigned u = 1; u <= MAX_GAMEPADS; u++) {
					if (m_pGamePad[u - 1])
						continue;

					CUSBGamePadDevice *gp = (CUSBGamePadDevice*)m_DeviceNameService.GetDevice("upad", u, FALSE);
					if (!gp)
						continue;

					const TGamePadState *pState = gp->GetInitialState();
					assert(pState != 0);

					LOGI("Gamepad %u: %d Button(s) %d Hat(s)", u, pState->nbuttons, pState->nhats);
					for (int i = 0; i < pState->naxes; i++)
						LOGI("Gamepad %u: Axis %d: Minimum %d Maximum %d", u, i + 1, pState->axes[i].minimum, pState->axes[i].maximum);

					gp->RegisterRemovedHandler(GamePadRemovedHandler, this);
					gp->RegisterStatusHandler(GamePadStatusHandler);
					m_pGamePad[u - 1] = gp;
				}
			}
		}

		usb_disk_process();

		if ((ticks - input_ticks) >= (CLOCKHZ / 60)) {
			input_ticks = ticks;

			if (m_pKeyboard)
				m_pKeyboard->UpdateLEDs();

			CEmuLoop::Lock();
			{
				if (keyboard_updated) {
					for (int i = 0; i < RETROK_LAST; i++) {
						bool bnew = key_states[i];
						bool *bcurrent = &key_states_current[i];

						if (bnew != *bcurrent) {
							if (keyboard_cb.callback) {
								keyboard_cb.callback(bnew, (unsigned)i, 0, 0);
							}
						}
						*bcurrent = bnew;
					}
					keyboard_updated = false;
				}

				if (mouse_updated) {
					mouse_updated = false;
				}
			}
			CEmuLoop::Unlock();
		}
	}

	delete emuloop;

	retro_unload_game();
	retro_deinit();

	if (m_pSound)
		delete m_pSound;

	f_unmount(DRIVE);

	return m_ShutdownMode;
}

void CKernel::InitializeAudio(void) {
	if (m_Options.GetAppOptionDecimal("MUTE", 0)) {
		LOGI("Audio device muted!");
		return;
	}

	LOGI("Initializing audio...");

	m_AudioLatency = AUDIO_LATENCY_MS;
	const char *pSoundDevice = m_Options.GetSoundDevice();

	if (pSoundDevice) {
		if (!strcmp(pSoundDevice, "sndpwm")) {
			m_pSound = new CPWMSoundBaseDevice(&m_Interrupt, SAMPLE_RATE, CHUNK_SIZE);
		} else if (!strcmp(pSoundDevice, "sndhdmi")) {
			m_AudioLatency = HDMI_AUDIO_LATENCY_MS;
			m_pSound = new CHDMISoundBaseDevice(&m_Interrupt, SAMPLE_RATE, HDMI_CHUNK_SIZE);
		}
		#if RASPPI >= 4
			else if (!strcmp(pSoundDevice, "sndusb")) {
				m_pSound = new CUSBSoundBaseDevice(SAMPLE_RATE);
			}
		#endif
	}

	if (!m_pSound) {
		#if RASPPI <= 4
			pSoundDevice = "sndpwm";
			m_pSound = new CPWMSoundBaseDevice(&m_Interrupt, SAMPLE_RATE, CHUNK_SIZE);
		#else
			pSoundDevice = "sndhdmi";
			m_AudioLatency = HDMI_AUDIO_LATENCY_MS;
			m_pSound = new CHDMISoundBaseDevice(&m_Interrupt, SAMPLE_RATE, HDMI_CHUNK_SIZE);
		#endif
	}

	LOGI("Sound device: %s", pSoundDevice);
	m_pSound->SetWriteFormat(SoundFormatSigned16, 2);  // stereo

	if (!m_pSound->AllocateQueue(m_AudioLatency))
		LOG(RETRO_LOG_ERROR, "Cannot allocate sound queue!");

	if (!m_pSound->Start())
		LOG(RETRO_LOG_ERROR, "Cannot start sound device!");
}

void CKernel::KeyStatusHandlerRaw(unsigned char ucModifiers, const unsigned char RawKeys[6]) {
	memset(key_states, 0, sizeof(key_states));

	// USB HID reports modifier state separately from the regular key slots.
	// Translate the modifier bits into libretro keycodes so the shared core
	// can map them to XT scan codes (LSHIFT/RSHIFT -> 0x2A/0x36, etc.).
	if (ucModifiers & 0x01) key_states[RETROK_LCTRL]  = true;
	if (ucModifiers & 0x02) key_states[RETROK_LSHIFT] = true;
	if (ucModifiers & 0x04) key_states[RETROK_LALT]   = true;
	if (ucModifiers & 0x10) key_states[RETROK_RCTRL]  = true;
	if (ucModifiers & 0x20) key_states[RETROK_RSHIFT] = true;
	if (ucModifiers & 0x40) key_states[RETROK_RALT]   = true;

	for (int i = 0; i < 6; i++) {
		unsigned char raw = RawKeys[i];
		if (raw == 0)
			continue;

		// Map USB HID code to libretro keycode and store in state array.
		unsigned retrok = usbToRetroK[raw];
		if (retrok != RETROK_UNKNOWN && retrok < RETROK_LAST)
			key_states[retrok] = true;
	}

	keyboard_updated = true;
}

void CKernel::KeyboardRemovedHandler(CDevice *pDevice, void *pContext) {
	(void)pDevice;
	(void)pContext;
	assert(s_pThis);
	LOGI("Keyboard removed!");
	s_pThis->m_pKeyboard = 0;
}

void CKernel::MouseStatusHandlerRaw(unsigned nButtons, int nDisplacementX, int nDisplacementY, int nWheelMove) {
	(void)nWheelMove;
	mouse_x = (int16_t)nDisplacementX;
	mouse_y = (int16_t)nDisplacementY;
	mouse_left = (nButtons & MOUSE_BUTTON_LEFT) != 0;
	mouse_right = (nButtons & MOUSE_BUTTON_RIGHT) != 0;
	mouse_updated = true;
}

void CKernel::MouseRemovedHandler(CDevice *pDevice, void *pContext) {
	(void)pDevice;
	(void)pContext;
	assert(s_pThis);
	LOGI("Mouse removed!");
	s_pThis->m_pMouse = 0;
}

void CKernel::GamePadStatusHandler(unsigned nDeviceIndex, const TGamePadState *pState) {
	if (nDeviceIndex >= MAX_GAMEPADS || !pState)
		return;

	// Map analog axes.
	if (pState->naxes >= 2) {
		gamepad_axis_x[nDeviceIndex] = (int16_t)pState->axes[0].value;
		gamepad_axis_y[nDeviceIndex] = (int16_t)pState->axes[1].value;
	}

	// Map buttons (A=0, B=1 in our array mapping to RETRO_DEVICE_ID_JOYPAD_A=8, B=0).
	if (pState->nbuttons >= 1)
		gamepad_buttons[nDeviceIndex][RETRO_DEVICE_ID_JOYPAD_B] = (pState->buttons & 0x01) != 0;
	if (pState->nbuttons >= 2)
		gamepad_buttons[nDeviceIndex][RETRO_DEVICE_ID_JOYPAD_A] = (pState->buttons & 0x02) != 0;
}

void CKernel::GamePadRemovedHandler(CDevice *pDevice, void *pContext) {
	CKernel *pThis = (CKernel*)pContext;
	assert(pThis);

	for (int i = 0; i < MAX_GAMEPADS; i++) {
		if (pThis->m_pGamePad[i] == (CUSBGamePadDevice*)pDevice) {
			LOGI("Gamepad %d removed!", i + 1);
			pThis->m_pGamePad[i] = 0;
			gamepad_axis_x[i] = 0;
			gamepad_axis_y[i] = 0;
			memset(gamepad_buttons[i], 0, sizeof(gamepad_buttons[i]));
			return;
		}
	}
}
