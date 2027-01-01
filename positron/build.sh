#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
out="$PWD/out"
mkdir -p dist
exec 9>dist/.build.lock
flock -n 9 || { echo "Build or packaging already in progress" >&2; exit 1; }
# Invalidate the previous output before any operation that can fail.
rm -f dist/verified-image.sha256
head=$(git rev-parse HEAD)
test -f drivers/kernelsu/Kbuild
# The non-GKI legacy pin includes the previous stability backports and UAPI 7.
base=aff55cb161b41be6668079b32db9b8609c7640fa
test "$(git rev-parse HEAD:KernelSU-Next)" = "$base"
test "$(git -C KernelSU-Next rev-parse HEAD)" = "$base"
bash positron/prepare-legacy.sh --revert
git -C KernelSU-Next diff --exit-code "$base" -- uapi
bash positron/prepare-uapi.sh --revert
bash positron/prepare-susfs.sh --revert
bash positron/tests/apk-scan.sh | tee dist/apk-scan.txt
bash positron/prepare-observer.sh
bash positron/check-snapshot.sh | tee dist/snapshot.txt
bash positron/prepare-susfs.sh
bash positron/prepare-uapi.sh
bash positron/prepare-legacy.sh
bash positron/tests/boot-keys.sh | tee dist/boot-keys.txt
bash positron/tests/profiles.sh | tee dist/profiles.txt
bash positron/tests/dispatch.sh | tee dist/dispatch.txt
gcc -std=gnu11 -Wall -Werror -fsyntax-only -IKernelSU-Next positron/tests/uapi.c
bash positron/tests/observer.sh | tee dist/observer.txt
bash positron/tests/status.sh | tee dist/status.txt
bash positron/tests/guardrails.sh | tee dist/guardrails.txt
export KBUILD_BUILD_USER=Positron KBUILD_BUILD_HOST=veux
export KBUILD_BUILD_TIMESTAMP="$(git log -1 --format=%cD)"
{
  git rev-parse HEAD
  git -C KernelSU-Next log -1 --format='%H %D'
  echo "KernelSU Next legacy $base / UAPI 7 / Manager v3.5.0"
  clang --version
  ld.lld --version
} | tee dist/versions.txt
args=(O="$out" ARCH=arm64 LLVM=1 LLVM_IAS=1 CROSS_COMPILE=aarch64-linux-gnu-
      CROSS_COMPILE_ARM32=arm-linux-gnueabi- CROSS_COMPILE_COMPAT=arm-linux-gnueabi-)
make "${args[@]}" veux_defconfig
cp "$out/.config" dist/config.txt
for option in ARM64 ARCH_HOLI COMPAT INPUT THINLTO SECCOMP SECCOMP_FILTER KSU KSU_MANUAL_HOOK KSU_SUSFS KSU_SUSFS_SUS_PATH KSU_SUSFS_SUS_MOUNT KSU_SUSFS_SUS_KSTAT KALLSYMS KALLSYMS_ALL FSNOTIFY EXT4_FS SECURITY_SELINUX IKCONFIG; do
  grep -qx "CONFIG_$option=y" "$out/.config" || { echo "Missing CONFIG_$option" >&2; exit 1; }
done
if grep -Eq '^CONFIG_(KSU_(SYSCALL_TABLE_HOOK|KPROBES_HOOK|DEBUG|DISABLE_POLICY|DISABLE_MANAGER)|SECURITY_SELINUX_DISABLE|SECURITY_SELINUX_BOOTPARAM)=y$' "$out/.config"; then
  echo "Unexpected KernelSU configuration" >&2
  exit 1
fi
# Generate SELinux headers and finish any upstream legacy compatibility
# edits to the source before parallel compilation of the rest of the kernel.
make "${args[@]}" -j"$(nproc)" headers
# Check native and compat layouts against the exported kernel headers.
for target in aarch64-linux-gnu armv7a-linux-gnueabi; do
  clang --target="$target" -std=gnu11 -ffreestanding -nostdinc -fsyntax-only \
    -isystem "$(clang -print-resource-dir)/include" -isystem "$out/usr/include" \
    -IKernelSU-Next positron/tests/uapi.c
done
make "${args[@]}" -j"$(nproc)" security/selinux/
make "${args[@]}" -j"$(nproc)" drivers/kernelsu/
# Fail if the legacy build silently disabled preinit or omitted UID policy.
for obj in preinit/runner.elf preinit/blob.o preinit/preinit.o policy/uid_policy.o; do
  test -s "$out/drivers/kernelsu/$obj" || { echo "Missing $obj" >&2; exit 1; }
done
readelf -h "$out/drivers/kernelsu/preinit/runner.elf" | grep -E 'Machine: +AArch64'
grep -q '^int path_umount(' fs/namespace.c
# Fail early on wrong prototypes or missing calls before doing a full link.
make "${args[@]}" -j"$(nproc)" fs/{exec,open,stat,read_write}.o kernel/reboot.o drivers/input/input.o
bash positron/verify-hooks.sh "$out" | tee dist/manual-hooks.txt
git diff --stat
git diff --submodule=diff > dist/compatibility-diff.txt
free -h
make "${args[@]}" -j"$(nproc)" Image
test -s "$out/arch/arm64/boot/Image"
test -s "$out/drivers/kernelsu/built-in.a"
test -s "$out/fs/susfs.o"
grep -Eq ' [tT] susfs_init$' "$out/System.map"
test -s "$out/kernel/seccomp.o"
test -s "$out/drivers/kernelsu/manager/pkg_observer.o"
test "$(git -C KernelSU-Next hash-object kernel/manager/pkg_observer.c)" = dd8d701d088dd03fc466f5ac5cd717f71e831051
bash positron/prepare-legacy.sh --verify
git -C KernelSU-Next diff --full-index "$base" -- uapi | \
  cmp - <(sed -n '/^diff --git a\/uapi\//,$p' positron/legacy-compat.patch)
git -C KernelSU-Next diff --check "$base" -- kernel uapi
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
test "$head" = "$(git rev-parse HEAD)"
sha256sum out/arch/arm64/boot/Image positron/anykernel.sh | cut -c1-64 > dist/verified-image.sha256.tmp
mv dist/verified-image.sha256.tmp dist/verified-image.sha256
