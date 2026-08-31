// SPDX-License-Identifier: 0BSD

use std::time::Duration;

use egui_macroquad::egui;
use macroquad::prelude::*;
use virtualxt::{
    Config, Cpu, Machine, Video, ENABLE_EMS, ENABLE_HOSTFS, ENABLE_JOYSTICK, ENABLE_MOUSE,
    ENABLE_RTC, ENABLE_UART, MAX_PIXELS,
};

#[derive(Clone, Copy, PartialEq, Eq)]
enum FloppyDrive {
    A,
    B,
}

impl FloppyDrive {
    fn number(self) -> u8 {
        match self {
            Self::A => 0,
            Self::B => 1,
        }
    }

    fn label(self) -> &'static str {
        match self {
            Self::A => "A:",
            Self::B => "B:",
        }
    }
}

struct Settings {
    cpu: Cpu,
    video: Video,
    turbo: bool,
    ems: bool,
    rtc: bool,
    uart: bool,
    hostfs: bool,
    mouse: bool,
    joystick: bool,
    floppy_path: String,
    floppy_drive: FloppyDrive,
    hard_drive_path: String,
    frequency_mhz: f32,
    show_setup: bool,
    message: String,
}

impl Default for Settings {
    fn default() -> Self {
        Self {
            cpu: Cpu::I8088,
            video: Video::Cga,
            turbo: false,
            ems: true,
            rtc: true,
            uart: false,
            hostfs: false,
            mouse: false,
            joystick: false,
            floppy_path: String::new(),
            floppy_drive: FloppyDrive::A,
            hard_drive_path: String::new(),
            frequency_mhz: 4.77,
            show_setup: true,
            message: String::new(),
        }
    }
}

struct UiState {
    show_machine: bool,
    show_media: bool,
    show_devices: bool,
}

impl Default for UiState {
    fn default() -> Self {
        Self {
            show_machine: true,
            show_media: false,
            show_devices: false,
        }
    }
}

const XT_KEYMAP: &[(KeyCode, u8)] = &[
    (KeyCode::Escape, 0x01),
    (KeyCode::Key1, 0x02),
    (KeyCode::Key2, 0x03),
    (KeyCode::Key3, 0x04),
    (KeyCode::Key4, 0x05),
    (KeyCode::Key5, 0x06),
    (KeyCode::Key6, 0x07),
    (KeyCode::Key7, 0x08),
    (KeyCode::Key8, 0x09),
    (KeyCode::Key9, 0x0A),
    (KeyCode::Key0, 0x0B),
    (KeyCode::Minus, 0x0C),
    (KeyCode::Equal, 0x0D),
    (KeyCode::Backspace, 0x0E),
    (KeyCode::Tab, 0x0F),
    (KeyCode::Q, 0x10),
    (KeyCode::W, 0x11),
    (KeyCode::E, 0x12),
    (KeyCode::R, 0x13),
    (KeyCode::T, 0x14),
    (KeyCode::Y, 0x15),
    (KeyCode::U, 0x16),
    (KeyCode::I, 0x17),
    (KeyCode::O, 0x18),
    (KeyCode::P, 0x19),
    (KeyCode::LeftBracket, 0x1A),
    (KeyCode::RightBracket, 0x1B),
    (KeyCode::Enter, 0x1C),
    (KeyCode::LeftControl, 0x1D),
    (KeyCode::A, 0x1E),
    (KeyCode::S, 0x1F),
    (KeyCode::D, 0x20),
    (KeyCode::F, 0x21),
    (KeyCode::G, 0x22),
    (KeyCode::H, 0x23),
    (KeyCode::J, 0x24),
    (KeyCode::K, 0x25),
    (KeyCode::L, 0x26),
    (KeyCode::Semicolon, 0x27),
    (KeyCode::Apostrophe, 0x28),
    (KeyCode::GraveAccent, 0x29),
    (KeyCode::LeftShift, 0x2A),
    (KeyCode::Backslash, 0x2B),
    (KeyCode::Z, 0x2C),
    (KeyCode::X, 0x2D),
    (KeyCode::C, 0x2E),
    (KeyCode::V, 0x2F),
    (KeyCode::B, 0x30),
    (KeyCode::N, 0x31),
    (KeyCode::M, 0x32),
    (KeyCode::Comma, 0x33),
    (KeyCode::Period, 0x34),
    (KeyCode::Slash, 0x35),
    (KeyCode::RightShift, 0x36),
    (KeyCode::RightControl, 0x1D),
    (KeyCode::LeftAlt, 0x38),
    (KeyCode::RightAlt, 0x38),
    (KeyCode::Space, 0x39),
    (KeyCode::CapsLock, 0x3A),
    (KeyCode::F1, 0x3B),
    (KeyCode::F2, 0x3C),
    (KeyCode::F3, 0x3D),
    (KeyCode::F4, 0x3E),
    (KeyCode::F5, 0x3F),
    (KeyCode::F6, 0x40),
    (KeyCode::F7, 0x41),
    (KeyCode::F8, 0x42),
    (KeyCode::F9, 0x43),
    (KeyCode::F10, 0x44),
    (KeyCode::F11, 0x57),
    (KeyCode::F12, 0x58),
    (KeyCode::NumLock, 0x45),
    (KeyCode::ScrollLock, 0x46),
    (KeyCode::PrintScreen, 0x37),
    (KeyCode::Pause, 0x45),
    (KeyCode::Kp7, 0x47),
    (KeyCode::Home, 0x47),
    (KeyCode::Kp8, 0x48),
    (KeyCode::Up, 0x48),
    (KeyCode::Kp9, 0x49),
    (KeyCode::PageUp, 0x49),
    (KeyCode::KpSubtract, 0x4A),
    (KeyCode::Kp4, 0x4B),
    (KeyCode::Left, 0x4B),
    (KeyCode::Kp5, 0x4C),
    (KeyCode::Kp6, 0x4D),
    (KeyCode::Right, 0x4D),
    (KeyCode::KpAdd, 0x4E),
    (KeyCode::Kp1, 0x4F),
    (KeyCode::End, 0x4F),
    (KeyCode::Kp2, 0x50),
    (KeyCode::Down, 0x50),
    (KeyCode::Kp3, 0x51),
    (KeyCode::PageDown, 0x51),
    (KeyCode::Kp0, 0x52),
    (KeyCode::Insert, 0x52),
    (KeyCode::KpDecimal, 0x53),
    (KeyCode::Delete, 0x53),
    (KeyCode::KpEnter, 0x1C),
    (KeyCode::KpDivide, 0x35),
    (KeyCode::KpMultiply, 0x37),
];

fn draw_startup_settings(settings: &mut Settings) -> bool {
    let mut start = false;
    egui_macroquad::ui(|ctx| {
        egui::TopBottomPanel::bottom("startup_status_bar").show(ctx, |ui| {
            ui.horizontal(|ui| {
                ui.label("VirtualXT");
                if ui.button("Setup").clicked() {
                    settings.show_setup = true;
                }
                if ui.button("Start machine").clicked() {
                    start = true;
                }
            });
        });

        if settings.show_setup {
            egui::Window::new("VirtualXT setup")
                .open(&mut settings.show_setup)
                .resizable(false)
                .show(ctx, |ui| {
                    ui.heading("Turbo PC/XT");
                    ui.separator();

                    egui::ComboBox::from_label("CPU")
                        .selected_text(match settings.cpu {
                            Cpu::I8088 => "8088",
                            Cpu::V20 => "NEC V20",
                        })
                        .show_ui(ui, |ui| {
                            ui.selectable_value(&mut settings.cpu, Cpu::I8088, "8088");
                            ui.selectable_value(&mut settings.cpu, Cpu::V20, "NEC V20");
                        });

                    egui::ComboBox::from_label("Video")
                        .selected_text(match settings.video {
                            Video::Cga => "CGA",
                            Video::Ega => "EGA",
                            Video::Hgc => "Hercules",
                        })
                        .show_ui(ui, |ui| {
                            ui.selectable_value(&mut settings.video, Video::Cga, "CGA");
                            ui.selectable_value(&mut settings.video, Video::Ega, "EGA");
                            ui.selectable_value(&mut settings.video, Video::Hgc, "Hercules");
                        });

                    if ui
                        .checkbox(&mut settings.turbo, "Turbo CPU (10 MHz)")
                        .changed()
                    {
                        settings.frequency_mhz = if settings.turbo { 10.0 } else { 4.77 };
                    }
                    ui.collapsing("Devices", |ui| {
                        ui.checkbox(&mut settings.ems, "EMS memory");
                        ui.checkbox(&mut settings.rtc, "RTC");
                        ui.checkbox(&mut settings.uart, "COM1 UART");
                        ui.checkbox(&mut settings.hostfs, "HostFS");
                        ui.checkbox(&mut settings.mouse, "Serial mouse");
                        ui.checkbox(&mut settings.joystick, "Joystick");
                    });

                    ui.label("Optional floppy image:");
                    ui.horizontal(|ui| {
                        ui.text_edit_singleline(&mut settings.floppy_path);
                        ui.selectable_value(&mut settings.floppy_drive, FloppyDrive::A, "A:");
                        ui.selectable_value(&mut settings.floppy_drive, FloppyDrive::B, "B:");
                    });

                    ui.label("Optional hard-drive image:");
                    ui.text_edit_singleline(&mut settings.hard_drive_path);

                    if !settings.message.is_empty() {
                        ui.colored_label(egui::Color32::LIGHT_RED, &settings.message);
                    }
                });
        }
    });
    start
}

fn pump_keyboard(machine: &mut Machine<'_>, ui_wants_keyboard: bool) {
    for &(key, scancode) in XT_KEYMAP {
        if !ui_wants_keyboard && is_key_pressed(key) {
            machine.push_key(scancode, true);
        }
        // Always forward releases for keys that may have been pressed before
        // an egui text field gained focus.
        if is_key_released(key) {
            machine.push_key(scancode, false);
        }
    }
}

fn draw_machine_controls(
    settings: &mut Settings,
    ui_state: &mut UiState,
    machine: &mut Machine<'_>,
) -> bool {
    let mut wants_keyboard = false;
    egui_macroquad::ui(|ctx| {
        egui::TopBottomPanel::bottom("status_bar").show(ctx, |ui| {
            ui.horizontal(|ui| {
                let (_, width, height) = machine.framebuffer();
                ui.label(format!("{width} x {height}"));
                ui.separator();
                if ui.button("Machine").clicked() {
                    ui_state.show_machine = true;
                }
                if ui.button("Media").clicked() {
                    ui_state.show_media = true;
                }
                if ui.button("Devices").clicked() {
                    ui_state.show_devices = true;
                }
                if ui.button("Reset").clicked() {
                    machine.reset();
                }
                if !settings.message.is_empty() {
                    ui.separator();
                    ui.label(&settings.message);
                }
            });
        });

        if ui_state.show_machine {
            egui::Window::new("Machine")
                .open(&mut ui_state.show_machine)
                .resizable(false)
                .show(ctx, |ui| {
                    ui.label("Processor speed");
                    if ui
                        .add(
                            egui::Slider::new(&mut settings.frequency_mhz, 1.0..=20.0)
                                .suffix(" MHz"),
                        )
                        .changed()
                    {
                        settings.turbo = settings.frequency_mhz >= 9.0;
                    }
                    if ui.button("Apply processor speed").clicked() {
                        let frequency = (settings.frequency_mhz * 1_000_000.0) as u32;
                        match machine.configure("machine", "cpu_frequency", &frequency.to_string())
                        {
                            Ok(_) => {
                                settings.message =
                                    format!("CPU set to {:.2} MHz", settings.frequency_mhz)
                            }
                            Err(error) => {
                                settings.message = format!("Could not set CPU speed: {error:?}")
                            }
                        }
                    }
                    ui.label("CPU model and video adapter require restart.");
                });
        }

        if ui_state.show_media {
            egui::Window::new("Disk manager")
                .open(&mut ui_state.show_media)
                .resizable(false)
                .show(ctx, |ui| {
                    ui.heading("Floppy drives");
                    ui.horizontal(|ui| {
                        ui.selectable_value(&mut settings.floppy_drive, FloppyDrive::A, "A:");
                        ui.selectable_value(&mut settings.floppy_drive, FloppyDrive::B, "B:");
                        ui.text_edit_singleline(&mut settings.floppy_path);
                    });
                    ui.horizontal(|ui| {
                        if ui.button("Insert floppy").clicked() {
                            let path = settings.floppy_path.trim().to_string();
                            if path.is_empty() {
                                settings.message = "Enter a floppy image path first".to_string();
                            } else {
                                match machine.mount_disk_path(settings.floppy_drive.number(), &path)
                                {
                                    Ok(()) => {
                                        settings.message = format!(
                                            "Inserted {path} in {}",
                                            settings.floppy_drive.label()
                                        );
                                    }
                                    Err(error) => {
                                        settings.message =
                                            format!("Could not insert floppy: {error:?}");
                                    }
                                }
                            }
                        }
                        if ui.button("Eject floppy").clicked() {
                            machine.unmount_disk(settings.floppy_drive.number());
                        }
                    });

                    ui.separator();
                    ui.heading("Hard drive");
                    ui.text_edit_singleline(&mut settings.hard_drive_path);
                    ui.horizontal(|ui| {
                        if ui.button("Mount C:").clicked() {
                            let path = settings.hard_drive_path.trim().to_string();
                            if path.is_empty() {
                                settings.message =
                                    "Enter a hard-drive image path first".to_string();
                            } else {
                                match machine.mount_disk_path(0x80, &path) {
                                    Ok(()) => settings.message = format!("Mounted {path} as C:"),
                                    Err(error) => {
                                        settings.message =
                                            format!("Could not mount hard drive: {error:?}");
                                    }
                                }
                            }
                        }
                        if ui.button("Eject C:").clicked() {
                            machine.unmount_disk(0x80);
                        }
                    });
                });
        }

        if ui_state.show_devices {
            egui::Window::new("Devices")
                .open(&mut ui_state.show_devices)
                .resizable(false)
                .show(ctx, |ui| {
                    ui.label("Device selection is applied at startup.");
                    ui.label(format!(
                        "EMS: {}",
                        if settings.ems { "enabled" } else { "disabled" }
                    ));
                    ui.label(format!(
                        "RTC: {}",
                        if settings.rtc { "enabled" } else { "disabled" }
                    ));
                    ui.label(format!(
                        "COM1 UART: {}",
                        if settings.uart { "enabled" } else { "disabled" }
                    ));
                    ui.label(format!(
                        "HostFS: {}",
                        if settings.hostfs {
                            "enabled"
                        } else {
                            "disabled"
                        }
                    ));
                    ui.label(format!(
                        "Serial mouse: {}",
                        if settings.mouse {
                            "enabled"
                        } else {
                            "disabled"
                        }
                    ));
                    ui.label(format!(
                        "Joystick: {}",
                        if settings.joystick {
                            "enabled"
                        } else {
                            "disabled"
                        }
                    ));
                });
        }

        wants_keyboard = ctx.wants_keyboard_input();
    });
    wants_keyboard
}

#[macroquad::main("VirtualXT")]
async fn main() {
    let mut framebuffer = vec![0u32; MAX_PIXELS];
    let mut settings = Settings::default();
    if let Some(path) = std::env::args().nth(1) {
        settings.floppy_path = path;
    }
    if let Some(path) = std::env::args().nth(2) {
        settings.hard_drive_path = path;
    }
    let mut texture: Option<Texture2D> = None;
    let mut rgba = Vec::new();
    let mut ui_state = UiState::default();

    loop {
        clear_background(BLACK);
        let start = draw_startup_settings(&mut settings);
        // egui requires one draw call for every ui call, including the frame
        // in which the setup window closes.
        egui_macroquad::draw();
        if start {
            break;
        }
        next_frame().await;
    }

    let frequency = (settings.frequency_mhz * 1_000_000.0) as u32;
    let config = Config::new(&mut framebuffer)
        .cpu(settings.cpu)
        .video(settings.video)
        .frequency(frequency);
    let config = [
        (ENABLE_EMS, settings.ems),
        (ENABLE_RTC, settings.rtc),
        (ENABLE_UART, settings.uart),
        (ENABLE_HOSTFS, settings.hostfs),
        (ENABLE_MOUSE, settings.mouse),
        (ENABLE_JOYSTICK, settings.joystick),
    ]
    .into_iter()
    .fold(config, |config, (device, enabled)| {
        if enabled {
            config.enable(device)
        } else {
            config.disable(device)
        }
    });
    let mut machine = Machine::new(config).unwrap_or_else(|error| {
        panic!("Could not start VirtualXT: {error:?}");
    });

    let path = settings.floppy_path.trim().to_string();
    if !path.is_empty() {
        if let Err(error) = machine.mount_disk_path(settings.floppy_drive.number(), &path) {
            settings.message = format!("Could not insert image: {error:?}");
        }
    }
    let hard_drive_path = settings.hard_drive_path.trim().to_string();
    if !hard_drive_path.is_empty() {
        if let Err(error) = machine.mount_disk_path(0x80, &hard_drive_path) {
            settings.message = format!("Could not mount hard drive: {error:?}");
        }
    }

    loop {
        machine.run_for(Duration::from_secs_f32(get_frame_time()));
        let ui_wants_keyboard = draw_machine_controls(&mut settings, &mut ui_state, &mut machine);
        pump_keyboard(&mut machine, ui_wants_keyboard);

        let (pixels, width, height) = machine.framebuffer();
        rgba.resize(pixels.len() * 4, 0);
        for (index, pixel) in pixels.iter().copied().enumerate() {
            rgba[index * 4] = (pixel >> 16) as u8;
            rgba[index * 4 + 1] = (pixel >> 8) as u8;
            rgba[index * 4 + 2] = pixel as u8;
            rgba[index * 4 + 3] = 0xFF;
        }

        if texture.as_ref().map(Texture2D::width) != Some(width as f32)
            || texture.as_ref().map(Texture2D::height) != Some(height as f32)
        {
            texture = Some(Texture2D::from_rgba8(width as u16, height as u16, &rgba));
            if let Some(texture) = texture.as_ref() {
                texture.set_filter(FilterMode::Nearest);
            }
        } else if let Some(texture) = texture.as_ref() {
            texture.update_from_bytes(width as u32, height as u32, &rgba);
        }

        clear_background(BLACK);
        if let Some(texture) = texture.as_ref() {
            draw_texture_ex(
                texture,
                0.0,
                0.0,
                WHITE,
                DrawTextureParams {
                    dest_size: Some(vec2(screen_width(), screen_height())),
                    ..Default::default()
                },
            );
        }

        egui_macroquad::draw();
        next_frame().await;
    }
}
