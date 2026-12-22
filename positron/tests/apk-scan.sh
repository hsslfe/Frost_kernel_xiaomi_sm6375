#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/../.."
patch="$PWD/positron/apk-scan.patch"
file=kernel/manager/apk_sign.c
(
  cd KernelSU-Next
  if git diff --quiet HEAD -- "$file"; then
    git apply --check "$patch"
    git apply "$patch"
  fi
  git diff --full-index HEAD -- "$file" | cmp - "$patch"
)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed -n '/^static bool read_exact(/,/^}/p; /^static bool find_eocd(/,/^}/p;
        /^static __always_inline bool check_v2_signature(/,/^}/p' \
  "KernelSU-Next/$file" > "$tmp/apk.inc"
gcc -std=gnu11 -Wall -Wextra -Werror -g -O1 -no-pie -fno-omit-frame-pointer \
  -fsanitize=address,undefined -fno-sanitize-recover=all -I"$tmp" \
  positron/tests/apk-scan.c -o "$tmp/test"
"$tmp/test"
