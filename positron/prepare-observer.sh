#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
patch="$PWD/positron/observer.patch"
cd KernelSU-Next
file=kernel/manager/pkg_observer.c
base=ac385a49fd3497650e1cc2bb1560523578d286d9
fixed=3a22e1b8f4cae68f0c59592d22810aa6b5992604
test "$(git rev-parse "HEAD:$file")" = "$base"
if test "$(git hash-object "$file")" = "$base"; then
  git apply --check "$patch"
  git apply "$patch"
fi
if test "$(git hash-object "$file")" != "$fixed"; then
  echo "Unexpected package observer contents" >&2
  exit 1
fi
