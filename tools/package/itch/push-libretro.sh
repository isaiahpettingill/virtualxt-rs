#!/bin/bash

set -euo pipefail

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT_DIR=$(CDPATH= cd -- "$SCRIPT_DIR/../../.." && pwd)

cd "$ROOT_DIR"

. ./tools/getversion/export.sh >/dev/null
butler login
butler push package/virtualxt "phix/virtualxt:libretro-${CI_COMMIT_BRANCH}" --userversion "${VXT_VERSION}.${CI_PIPELINE_NUMBER}"
