#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
file=kernel/manager/pkg_observer.c
# Compile the actual watch setup and teardown, substituting host functions
# for the VFS and fsnotify API. Event parsing is outside this test.
compile() {
  sed -n '/^struct watch_dir {/,/^static struct fsnotify_group \*g;/p; /^static const struct fsnotify_ops ksu_ops/,$p' "$1" > "$tmp/subset"
  # Include the free callback whether it precedes or follows ksu_ops.
  if grep -q '^static void m_free(' "$1"; then
    sed -n '/^struct watch_dir {/,/^static struct fsnotify_group \*g;/p; /^static void m_free(/,$p' "$1" > "$tmp/subset"
  fi
  gcc -std=gnu11 -g -O1 -Wall -Wextra -Werror "${@:2}" -fno-omit-frame-pointer -no-pie \
      -fsanitize=address,undefined -fno-sanitize-recover=all -pthread \
      -I"$tmp" positron/tests/observer.c -o "$tmp/test"
}
# Exercise the missing-callback regression with an explicit negative fixture.
sed '/^[[:space:]]*\.free_mark = m_free,/d' "KernelSU-Next/$file" > "$tmp/no-free.c"
compile "$tmp/no-free.c" -Wno-unused-function
ret=0
"$tmp/test" || ret=$?
test "$ret" = 42
echo "PASS missing 5.4 cleanup callback detected"
compile "KernelSU-Next/$file"
"$tmp/test"

sed -n '/^void on_boot_completed(void)/,/^}/p' \
  KernelSU-Next/kernel/runtime/boot_event.c > "$tmp/boot.inc"
gcc -std=gnu11 -Wall -Wextra -Werror -O1 -g -no-pie -pthread \
  -fsanitize=address,undefined -fno-sanitize-recover=all -I"$tmp" \
  positron/tests/boot-observer.c -o "$tmp/boot"
"$tmp/boot"
"$tmp/boot" partial
