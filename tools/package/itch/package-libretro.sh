#!/bin/bash

set -euo pipefail

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT_DIR=$(CDPATH= cd -- "$SCRIPT_DIR/../../.." && pwd)
WORK_DIR=${CI_WORKSPACE:-$ROOT_DIR}
DIST_DIR=${DIST_DIR:-$WORK_DIR/dist/libretro}
PACKAGE_DIR="$WORK_DIR/package/virtualxt"

log() {
    printf '%s\n' "$*"
}

prepare_package() {
    rm -rf "$PACKAGE_DIR"
    mkdir -p "$PACKAGE_DIR"
    cp "$ROOT_DIR/virtualxt_libretro.info" "$PACKAGE_DIR/"
}

stage_artifact() {
    local target src dest_name

    target=$1
    src=$2
    dest_name=$3

    mkdir -p "$PACKAGE_DIR/$target"
    cp "$src" "$PACKAGE_DIR/$target/$dest_name"
}

stage_prebuilt_artifacts() {
    local artifact_found=0
    local target_dir target artifact

    if [ ! -d "$DIST_DIR" ]; then
        log "Missing dist directory: $DIST_DIR"
        exit 1
    fi

    shopt -s nullglob

    for target_dir in "$DIST_DIR"/*; do
        [ -d "$target_dir" ] || continue
        target=$(basename "$target_dir")

        for artifact in \
            "$target_dir"/virtualxt_libretro.so \
            "$target_dir"/virtualxt_libretro.dll \
            "$target_dir"/virtualxt_libretro.dylib \
            "$target_dir"/virtualxt_libretro.wasm; do
            [ -f "$artifact" ] || continue
            artifact_found=1
            stage_artifact "$target" "$artifact" "$(basename "$artifact")"
        done
    done

    shopt -u nullglob

    if [ "$artifact_found" -eq 0 ]; then
        log "No prebuilt libretro artifacts found in $DIST_DIR"
        exit 1
    fi
}

prepare_package
stage_prebuilt_artifacts
