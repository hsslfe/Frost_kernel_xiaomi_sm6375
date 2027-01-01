#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
patch="$PWD/positron/observer.patch"
cd KernelSU-Next
file=kernel/manager/pkg_observer.c
base=f0d01b29e787379953a8333368636a8c243ff728
fixed=dd8d701d088dd03fc466f5ac5cd717f71e831051
test "$(git rev-parse "HEAD:$file")" = "$base"
if test "$(git hash-object "$file")" = "$base"; then
  git apply --check "$patch"
  git apply "$patch"
fi
if test "$(git hash-object "$file")" != "$fixed"; then
  echo "Unexpected package observer contents" >&2
  exit 1
fi
