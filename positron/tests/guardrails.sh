#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/../.."
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
src=KernelSU-Next/kernel
sed -n '/^bool only_manager(void)/,$p' "$src/supercall/perm.c" > "$dir/access.inc"
sed -n '/^static void ksu_track_throne_tw_func(/,/^}/p;
        /^static void ksu_defer_track_throne(/,/^}/p' "$src/manager/pkg_observer.c" > "$dir/events.inc"
sed -n '/^static int susfs_watch_storage(/,/^}/p' fs/susfs.c > "$dir/storage.inc"
sed -n '/^long ksu_supercall_handle_ioctl(/,/^}/p' "$src/supercall/dispatch.c" > "$dir/dispatch.inc"
grep -A2 'if (magic2 == SUSFS_MAGIC)' "$src/supercall/supercall.c" | grep -Fq 'if (only_root())'
gcc -std=gnu11 -Wall -Wextra -Werror -O1 -g -no-pie \
  -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
  -I"$dir" positron/tests/guardrails.c -o "$dir/test"
"$dir/test"
