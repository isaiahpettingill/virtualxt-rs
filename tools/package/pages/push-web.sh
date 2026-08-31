#!/bin/bash
#
# Push the web package to the Codeberg Pages branch.
# Assumes the web-pkg/ directory is already populated.
#

set -euo pipefail

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT_DIR=$(CDPATH= cd -- "$SCRIPT_DIR/../../.." && pwd)
WEB_PKG="${ROOT_DIR}/web-pkg"
OWNER="virtualxt"
REPO="virtualxt"

cd "${CI_WORKSPACE:-$ROOT_DIR}"

if [ ! -d "$WEB_PKG" ]; then
    echo "Error: web-pkg directory not found at $WEB_PKG"
    exit 1
fi

git config user.email "ci@virtualxt" || true
git config user.name "Woodpecker CI" || true

# Set up authenticated remote URL for pushing.
# CODEBERG_TOKEN must be set as a Woodpecker secret.
if [ -n "${CODEBERG_TOKEN:-}" ]; then
    git remote set-url origin "https://oauth2:${CODEBERG_TOKEN}@codeberg.org/${OWNER}/${REPO}.git"
else
    echo "Error: CODEBERG_TOKEN secret is not set."
    echo "Please add a Codeberg access token as a Woodpecker secret named 'CODEBERG_TOKEN'."
    echo "Generate one at: https://codeberg.org/user/settings/applications"
    exit 1
fi

# Ensure the pages branch exists locally.
if ! git show-ref --verify --quiet refs/remotes/origin/pages; then
    git fetch origin pages || true
fi

# Stash web-pkg so we can switch branches.
TMP_DIR=$(mktemp -d)
cp -r "$WEB_PKG"/. "$TMP_DIR/"

# Check out the pages branch, creating an orphan if it does not exist.
if git show-ref --verify --quiet refs/remotes/origin/pages; then
    git checkout -B pages origin/pages
else
    git checkout --orphan pages
fi

# Remove everything from the current branch so we start fresh.
git rm -rf . >/dev/null 2>&1 || true

# Copy only the web assets we need into the branch root.
cp -r "$TMP_DIR"/. .
rm -rf "$TMP_DIR"

# Remove any build artifacts or intermediate files that should not be in the pages branch.
rm -rf tools/web/build
rm -rf web-pkg
rm -f tools/web/virtualxt.js tools/web/virtualxt.wasm

# Only add the specific files we want deployed.
git add icon.svg index.html script.js virtualxt.js virtualxt.wasm

if git diff --cached --quiet; then
    echo "No changes to deploy to pages branch."
    exit 0
fi

git commit -m "Deploy web build from ${CI_COMMIT_BRANCH:-unknown} (${CI_COMMIT_SHA:-unknown})"
git push origin pages
