#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed -n '/^static int do_report_event(/,/^}/p;
        /^static int do_get_feature(/,/^}/p;
        /^static int do_new_get_allow_list_common(/,/^}/p' \
  KernelSU-Next/kernel/supercall/dispatch.c > "$tmp/handlers.inc"
sed -n '/^int ksu_uid_policy_get_snapshot(/,/^}/p' \
  KernelSU-Next/kernel/policy/uid_policy.c >> "$tmp/handlers.inc"
gcc -std=gnu11 -Wall -Wextra -Werror -O1 -g -pthread -no-pie \
  -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
  -I"$tmp" -IKernelSU-Next positron/tests/dispatch.c -o "$tmp/test"
"$tmp/test"
"$tmp/test" late
