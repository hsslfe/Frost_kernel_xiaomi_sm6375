#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
patch="$PWD/positron/manager-seccomp.patch"
cd KernelSU-Next
hook=kernel/hook/setuid_hook.c
original=3dddf9374059c9338b95a0536d84c5c070dd5d7c
patched=fa766df2a176556100a3403bfe86dcfb7890ce3a
test "$(git rev-parse "HEAD:$hook")" = "$original"
if [[ "$(git hash-object "$hook")" == "$original" ]]; then
  git apply --check "$patch"
  git apply "$patch"
fi
if [[ "$(git hash-object "$hook")" != "$patched" ]]; then
  echo "Unexpected Manager UID hook contents" >&2
  exit 1
fi
