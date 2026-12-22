#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/../.."
hook=kernel/hook/setuid_hook.c
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
compile() {
  sed -n '/^int ksu_handle_setresuid(/,/^}/p' "$1" > "$tmp/uid-hook.inc"
  test -s "$tmp/uid-hook.inc"
  cc -O2 -std=c11 -Wall -Wextra -Werror -I"$tmp" positron/tests/manager-seccomp.c -o "$tmp/check"
}
git -C KernelSU-Next show "HEAD:$hook" > "$tmp/r2.c"
compile "$tmp/r2.c"
rc=0
"$tmp/check" || rc=$?
if [[ "$rc" != 42 ]]; then
  echo "R2 negative control failed, status $rc" >&2
  exit 1
fi
echo "PASS R2 filter removal detected by negative control"
compile "KernelSU-Next/$hook"
"$tmp/check"
