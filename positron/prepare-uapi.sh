#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
patch="$PWD/positron/dispatch.patch"
cd KernelSU-Next
file=kernel/supercall/dispatch.c
read -r before after < <(sed -n 's/^index \([a-f0-9]*\)\.\.\([a-f0-9]*\) .*/\1 \2/p' "$patch")
if [[ ${1:-} == --revert ]]; then
  if [[ $(git hash-object "$file") == "$after" ]]; then
    git apply --reverse "$patch"
    test "$(git hash-object "$file")" = "$before"
  fi
  exit 0
fi
if [[ $(git hash-object "$file") == "$before" ]]; then
  git apply "$patch"
fi
test "$(git hash-object "$file")" = "$after" || {
  echo "Unexpected UAPI dispatch source" >&2
  exit 1
}
