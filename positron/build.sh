#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
out="$PWD/out"
mkdir -p dist
test -f drivers/kernelsu/Kbuild
test "$(git -C KernelSU-Next rev-parse HEAD)" = "$(git rev-parse HEAD:KernelSU-Next)"
# Last legacy revision before UAPI 6. The v3.4.2 release manager uses 5.
base=465490a26667ba4cf00b3be975a7e28e53978829
fixes=e5f5ec998de88b9fc43c62cff8f7ae12d3f4800a
test "$(git -C KernelSU-Next rev-parse HEAD)" = "$base"
(
  cd KernelSU-Next
  git cat-file -e "$fixes^{commit}" 2>/dev/null || git fetch origin "$fixes"
  # Keep upstream fixes for bind-mounted init.rc, a file reference
  # leak and allocation under the policy lock. Leave the UAPI intact.
  paths=(kernel/runtime/ksud_integration.c kernel/infra/file_wrapper.c kernel/selinux/sepolicy.c)
  if ! git diff --quiet "$fixes" -- "${paths[@]}"; then
    git diff --exit-code "$base" -- "${paths[@]}"
    git diff "$base" "$fixes" -- "${paths[@]}" | git apply -
  fi
  git diff --exit-code "$fixes" -- "${paths[@]}"
  git diff --exit-code "$base" -- uapi
  grep -qx '#define KERNEL_SU_UAPI_VERSION 5' uapi/supercall.h
)
bash positron/prepare-manager.sh
bash positron/prepare-observer.sh
bash positron/check-snapshot.sh | tee dist/snapshot.txt
bash positron/tests/observer.sh | tee dist/observer.txt
bash positron/tests/manager-seccomp.sh | tee dist/manager-seccomp.txt
export KBUILD_BUILD_USER=Positron KBUILD_BUILD_HOST=veux
export KBUILD_BUILD_TIMESTAMP="$(git log -1 --format=%cD)"
{
  git rev-parse HEAD
  git -C KernelSU-Next log -1 --format='%H %D'
  echo "KernelSU Next Manager v3.4.2 / UAPI 5, stability fixes from $fixes"
  clang --version
  ld.lld --version
} | tee dist/versions.txt
args=(O="$out" ARCH=arm64 LLVM=1 LLVM_IAS=1 CROSS_COMPILE=aarch64-linux-gnu-
      CROSS_COMPILE_ARM32=arm-linux-gnueabi- CROSS_COMPILE_COMPAT=arm-linux-gnueabi-)
make "${args[@]}" veux_defconfig
cp "$out/.config" dist/config.txt
for option in ARM64 ARCH_HOLI COMPAT INPUT THINLTO SECCOMP SECCOMP_FILTER KSU KSU_MANUAL_HOOK KALLSYMS KALLSYMS_ALL FSNOTIFY EXT4_FS SECURITY_SELINUX IKCONFIG; do
  grep -qx "CONFIG_$option=y" "$out/.config" || { echo "Missing CONFIG_$option" >&2; exit 1; }
done
if grep -Eq '^CONFIG_(KSU_(SYSCALL_TABLE_HOOK|KPROBES_HOOK|DEBUG|DISABLE_POLICY|DISABLE_MANAGER)|SECURITY_SELINUX_DISABLE|SECURITY_SELINUX_BOOTPARAM)=y$' "$out/.config"; then
  echo "Unexpected KernelSU configuration" >&2
  exit 1
fi
# Generate SELinux headers and finish any upstream legacy compatibility
# edits to the source before parallel compilation of the rest of the kernel.
make "${args[@]}" -j"$(nproc)" headers
make "${args[@]}" -j"$(nproc)" security/selinux/
make "${args[@]}" -j"$(nproc)" drivers/kernelsu/
grep -q '^int path_umount(' fs/namespace.c
# Fail early on wrong prototypes or missing calls before doing a full link.
make "${args[@]}" -j"$(nproc)" fs/{exec,open,stat,read_write}.o kernel/reboot.o drivers/input/input.o
bash positron/verify-hooks.sh "$out" | tee dist/manual-hooks.txt
# Check before the full link too, so a regression fails fast.
llvm-dis -o - "$out/drivers/kernelsu/hook/setuid_hook.o" |
  python3 positron/tests/manager-ir.py
git diff --stat
git diff --submodule=diff > dist/compatibility-diff.txt
free -h
make "${args[@]}" -j"$(nproc)" Image
test -s "$out/arch/arm64/boot/Image"
test -s "$out/drivers/kernelsu/built-in.a"
# Check the objects from the final build as well as the earlier source test.
llvm-dis -o - "$out/drivers/kernelsu/hook/setuid_hook.o" |
  python3 positron/tests/manager-ir.py | tee -a dist/manager-seccomp.txt
test -s "$out/kernel/seccomp.o"
test -s "$out/drivers/kernelsu/manager/pkg_observer.o"
test "$(git -C KernelSU-Next hash-object kernel/manager/pkg_observer.c)" = 3a22e1b8f4cae68f0c59592d22810aa6b5992604
git -C KernelSU-Next diff --exit-code "$base" -- uapi
git -C KernelSU-Next diff --check -- kernel/manager/pkg_observer.c
sha256sum positron/observer.patch >> dist/observer.txt
grep -Eq ' [bBdDrRtT] ksu_[[:alnum:]_]+' "$out/System.map"
# Read a single gzip member in memory. No tail | zcat SIGPIPE on trailing sections.
python3 - "$out/arch/arm64/boot/Image" <<'CONFIG'
from pathlib import Path
import sys, zlib
raw = Path(sys.argv[1]).read_bytes()
start = raw.index(b"IKCFG_ST\x1f\x8b\x08") + 8
stream = zlib.decompressobj(wbits=31)
config = stream.decompress(raw[start:])
if not stream.eof or not stream.unused_data.startswith(b"IKCFG_ED"):
    raise SystemExit("Invalid embedded config trailer")
Path('dist/embedded-config.txt').write_bytes(config)
CONFIG
cmp "$out/.config" dist/embedded-config.txt
if LC_ALL=C grep -aFq 'syscalls hooked' "$out/arch/arm64/boot/Image"; then
  echo "Unexpected syscall table hook code in the linked kernel" >&2
  exit 1
fi
cat "$out/include/config/kernel.release" | tee -a dist/versions.txt
