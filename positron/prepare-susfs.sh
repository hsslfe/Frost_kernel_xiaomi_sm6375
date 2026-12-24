#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Add the SUSFS control glue to the pinned KernelSU Next driver. The kernel
# side of SUSFS is committed in this tree. Run after prepare-observer.sh.
# "--revert" removes the glue so the earlier prepare steps can be run again.
set -euo pipefail
cd "$(dirname "$0")/.."
patch="$PWD/positron/susfs-ksu.patch"
cd KernelSU-Next
if git apply --reverse --check "$patch" 2>/dev/null; then
  [[ "${1:-}" == --revert ]] && git apply --reverse "$patch"
  exit 0
fi
[[ "${1:-}" == --revert ]] && exit 0
git apply --check "$patch"
git apply "$patch"
