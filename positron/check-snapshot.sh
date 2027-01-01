#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
patch="$PWD/positron/package-snapshot.patch"
(
  cd KernelSU-Next
  tracker=kernel/manager/throne_tracker.c
  boot=kernel/runtime/boot_event.c
  if git diff --quiet HEAD -- "$tracker" "$boot"; then
    git apply --check "$patch"
    git apply "$patch"
  fi
  git diff --full-index HEAD -- "$tracker" "$boot" | cmp - "$patch"
)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed -n '/^struct uid_data {/,/^};/p' KernelSU-Next/kernel/manager/throne_tracker.c > "$tmp/uid-row.inc"
sed -n '/^static bool is_uid_exist(/,/^}/p;
        /^#define PACKAGE_BUCKETS /,/^static void prune_package_snapshot(/p;
        /^static void prune_package_snapshot(/,/^}/ { /^static void prune_package_snapshot(/!p; }
        /^static int read_package_snapshot(/,/^}/p; /^static int check_package_source(/,/^}/p' KernelSU-Next/kernel/manager/throne_tracker.c > "$tmp/snapshot.inc"
gcc -std=gnu11 -g -Wall -Wextra -Werror -Wno-sign-compare -O1 -no-pie -fno-omit-frame-pointer \
  -fsanitize=address,undefined -fno-sanitize-recover=all -I"$tmp" positron/tests/snapshot.c -o "$tmp/test"
"$tmp/test"
