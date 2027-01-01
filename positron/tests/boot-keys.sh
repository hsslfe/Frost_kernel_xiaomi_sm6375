#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
src=KernelSU-Next/kernel
sed -n '/^static DEFINE_SPINLOCK(boot_key_lock)/,/^bool ksu_is_safe_mode(void)/p;
        /^bool ksu_is_safe_mode(void)/,/^}/ { /^bool ksu_is_safe_mode(void)/!p; }
        /^void ksu_stop_input_hook_runtime()$/,/^}/p' \
    "$src/runtime/ksud_integration.c" > "$tmp/keys.inc"
sed -n '/^static int do_check_fastbootd(/,/^}/p' "$src/supercall/dispatch.c" >> "$tmp/keys.inc"
sed -n '/\.cmd = KSU_IOCTL_CHECK_FASTBOOTD,/,/},/p' "$src/supercall/dispatch.c" > "$tmp/policy"
grep -q '\.perm_check = only_root$' "$tmp/policy"
grep -q '\.handler = do_check_fastbootd,' "$tmp/policy"
! grep -q 'allow_su_session' "$tmp/policy" || exit 1
gcc -std=gnu11 -Wall -Wextra -Werror -g -O1 -no-pie -pthread \
  -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
  -I"$tmp" -IKernelSU-Next positron/tests/boot-keys.c -o "$tmp/test"
"$tmp/test"
