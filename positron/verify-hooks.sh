#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Inspect the actual call sites before ThinLTO can inline the driver.
set -euo pipefail
out=${1:?Pass the kernel output directory}
ksu="$out/drivers/kernelsu"
for obj in patch_memory syscall_table_hook; do
  if [[ -e "$ksu/hook/$obj.o" ]]; then
    echo "Unexpected dynamic hook object $obj.o, use a clean output directory" >&2
    exit 1
  fi
done
check_call() {
  local from="$1" fn="$2" to="$3" ir
  ir=$(llvm-dis -o - "$out/$from.o")
  if ! grep -Eq "call .*@${fn}\\(" <<< "$ir"; then
    echo "Missing call to $fn from $from" >&2
    exit 1
  fi
  if ! llvm-nm --defined-only "$ksu/$to.o" | grep -E " [Tt] ${fn}$" > /dev/null; then
    echo "Missing implementation $fn in $to" >&2
    exit 1
  fi
  printf '%s.o -> %s (%s.o)\n' "$from" "$fn" "$to"
}
check_call fs/exec       ksu_handle_execveat            core/init
check_call fs/open       ksu_handle_faccessat           feature/sucompat
check_call fs/stat       ksu_handle_stat                feature/sucompat
check_call fs/read_write ksu_handle_sys_read            runtime/ksud_integration
check_call kernel/reboot ksu_handle_sys_reboot          supercall/supercall
check_call drivers/input/input ksu_handle_input_handle_event runtime/ksud_integration
