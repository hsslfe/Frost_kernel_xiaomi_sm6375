#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
{
  grep '^#define SUSFS_ENABLED_FEATURES_SIZE ' include/linux/susfs_def.h
  sed -n '/^struct st_susfs_\(enabled_features\|variant\|version\) {/,/^};/p' include/linux/susfs.h
  sed -n '/^static int __maybe_unused copy_config_to_buf(/,/^}/p;
          /^void susfs_\(get_enabled_features\|show_variant\|show_version\|start_sdcard_monitor_fn\)(/,/^}/p' fs/susfs.c
} > "$tmp/status.inc"
gcc -std=gnu11 -O1 -g -Wall -Wextra -Werror -no-pie -pthread \
  -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$tmp" positron/tests/status.c -o "$tmp/status"
"$tmp/status"
"$tmp/status" fail
