// SPDX-License-Identifier: 0BSD

use std::path::PathBuf;

fn main() {
    let root = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../..");
    let sources = [
        "src/utils/utils.c",
        "src/vxt/peripheral.c",
        "src/vxt/cpu.c",
        "src/vxt/alu.c",
        "src/vxt/div.c",
        "src/vxt/cpu_remap.c",
        "src/vxt/cpu_v20.c",
        "src/vxt/cpu_cycles.c",
        "src/vxt/machine.c",
        "src/vxt/api.c",
        "src/modules/module_table.c",
        "src/modules/rom/rom.c",
        "src/modules/disk/disk.c",
        "src/modules/chipset/chipset.c",
        "src/modules/chipset/pic.c",
        "src/modules/chipset/pit.c",
        "src/modules/chipset/dma.c",
        "src/modules/chipset/ppi.c",
        "src/modules/cga/cga.c",
        "src/modules/ega/ega.c",
        "src/modules/hgc/hgc.c",
        "src/modules/uart/uart.c",
        "src/modules/mouse/mouse.c",
        "src/modules/joystick/joystick.c",
        "src/modules/hostfs/hostfs.c",
        "src/modules/ems/ems.c",
        "src/modules/rtc/rtc.c",
    ];

    let mut build = cc::Build::new();
    build.include(root.join("src"));
    build.include(root.join("src/frontend/generated"));
    build.warnings(false);
    build.define("VXT_CONTEXT_THREADS", None);
    println!(
        "cargo:rerun-if-changed={}",
        root.join("src/vxt/context.h").display()
    );
    println!(
        "cargo:rerun-if-changed={}",
        root.join("src/vxt/cpu_internal.h").display()
    );
    // The core uses C11 features such as _Alignas. MSVC's C compiler does not
    // implement those features, while clang is available on Windows and can
    // still link against the MSVC Rust target.
    if std::env::var("TARGET").is_ok_and(|target| target.ends_with("-msvc")) {
        build.compiler("clang");
        build.flag("-std=c11");
        // Do not let an unrelated Watcom INCLUDE environment variable inject
        // incompatible headers into this Clang build.
        std::env::remove_var("INCLUDE");
    }
    for source in sources {
        build.file(root.join(source));
        println!("cargo:rerun-if-changed={}", root.join(source).display());
    }
    println!(
        "cargo:rerun-if-changed={}",
        root.join("src/vxt/api.h").display()
    );
    build.compile("virtualxt_core");
}
