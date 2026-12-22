#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
patch="$PWD/positron/observer.patch"
cd KernelSU-Next
file=kernel/manager/pkg_observer.c
base=ac385a49fd3497650e1cc2bb1560523578d286d9
fixed=6574b56281287b228f7181fab2421fb6d5faa7a5
test "$(git rev-parse "HEAD:$file")" = "$base"
if test "$(git hash-object "$file")" = "$base"; then
  git apply --check "$patch"
  git apply "$patch"
fi
if test "$(git hash-object "$file")" != "$fixed"; then
  echo "Unexpected package observer contents" >&2
  exit 1
fi
