#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
src=KernelSU-Next/kernel/policy/allowlist.c
sed -n '/^static void migrate_profile(/,/^}/p; /^void ksu_load_allow_list(/,/^}/p' "$src" > "$tmp/loader.inc"
gcc -std=gnu11 -g -O1 -no-pie -Wall -Wextra -Werror -Wno-sign-compare \
    -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$tmp" -IKernelSU-Next positron/tests/profiles.c -o "$tmp/test"
"$tmp/test"
sed -n '/^static atomic_t save_pending/,/^void ksu_persistent_allow_list(void)/p;
        /^void ksu_persistent_allow_list(void)$/,/^}/ { /^void ksu_persistent_allow_list(void)/!p; }' "$src" > "$tmp/saver.inc"
gcc -std=gnu11 -g -O1 -no-pie -Wall -Wextra -Werror -Wno-unused-parameter -Wno-sign-compare \
    -pthread -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$tmp" -IKernelSU-Next positron/tests/profile-saves.c -o "$tmp/save"
"$tmp/save"
