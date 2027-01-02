# Positron for Xiaomi veux and peux

This branch builds Positron 5.4.302 with the built-in KernelSU Next
[legacy driver](https://github.com/KernelSU-Next/KernelSU-Next/commit/aff55cb161b41be6668079b32db9b8609c7640fa).
It targets non-GKI kernels and uses manual hooks, Manager authentication
and app profiles. The driver reports its upstream tag and commit count
(`v3.4.0-legacy`, 33337 at this pin).

## SUSFS

SUSFS v2.4.0 is built in. The kernel side comes from the 5.4 patch in
[JackA1ltman/NonGKI_Kernel_Build_2nd](https://github.com/JackA1ltman/NonGKI_Kernel_Build_2nd)
(commit `9cf4a5c`), with the `/proc/*/fdinfo` hunk adapted to this tree.
`positron/susfs-ksu.patch` connects it to the pinned driver and keeps
the driver on UAPI 7. `positron/prepare-susfs.sh` applies it.

Control SUSFS with a userspace module whose `ksu_susfs` tool matches v2.4.0.
Hiding of root mounts from processes without root and AVC log spoofing are
on from boot. The stock Manager has no SUSFS screen. Hiding paths and files still needs rules
from the tool. A successful build does not show that hiding works on a phone.

## Package observer stability tests

The upstream observer supplies the mark cleanup callback required by
Positron 5.4. The local patch serializes setup and teardown. It publishes
a watch only after a successful registration, keeps the original error code
and retries only missing watches on repeated initialization. A failure on
either directory reports an incomplete setup. At boot completion the driver
checks the current package list once to reconcile changes missed before
the watches were registered.

The build runs `positron/tests/observer.sh` against the actual watcher functions
with simulated kernel objects. It tests a fixture without the
cleanup callback, injects lookup, memory allocation and registration failures and runs
four threads against initialization and teardown. See `observer.txt` in the
build information. These tests do not model asynchronous kernel workqueues.
On the phone, verify package list updates after installing and removing a
trusted test app. Reboot twice and check the list again.

## Manager root access

The driver's stock Linux 5.4 UID hook is used unchanged: it removes Android's
seccomp filter from the recognized Manager, as it does for apps allowed root.
R3 and early R4 kept that filter. It blocks the `reboot` call that the Manager's
`ksud` helper uses to open the driver, so the Manager reported "Failed to grant
root" and `ksud` logged `driver install syscall was blocked by seccomp`.
The Manager now reports seccomp as disabled, which is expected.

After flashing, open the Manager and check that the root warning is gone and the
module list loads. This change has not been tested on a phone.

## Manager compatibility

Use the standard [KernelSU Next v3.5.0 Manager](https://github.com/KernelSU-Next/KernelSU-Next/releases/tag/v3.5.0)
(`KernelSU_Next_v3.5.0_33808-release.apk`). Its UAPI 7 matches this
driver. Earlier UAPI 5 or 6 Managers can report a version mismatch.
The driver keeps the upstream signing key and version checks. Its new UID
policy snapshot and notification interfaces are checked on both native
and 32-bit ARM builds. Host tests cover undersized buffers and copy errors.

The manual backend has no consumer for the preinit runner and advertises
no preinit support. Positron skips staging the unused runner in memory.
Standard post-fs-data and services modules run at their usual stages.

## Profile storage

The loader only schedules migration after reading a complete older file
and accepting each record. A failed read or rejected profile cancels
that automatic rewrite. Changes queued before a save starts share a
single callback. Updates during the write schedule a follow-up.

The file format remains v4. Saves still write in place. An interrupted
write can lose stored grants. A detected short write attempts to discard
the incomplete contents of the open file. Review permissions after
storage errors. See `profiles.txt` in the build information for test results.

## Boot recovery

With the matching v3.5.0 daemon installed, press and release the phone's
Volume Up key three times within five seconds during early kernel boot,
before post-fs-data. A different key press resets a partial sequence.
Holding a key or using a USB keyboard cannot request fastbootd. Three
Volume Down presses request safe mode and take priority over rescue.

The kernel only records the gesture. At post-fs-data the root-only
`CHECK_FASTBOOTD` command returns the request. The daemon checks dynamic
partitions and asks Android init to reboot into recovery's fastbootd.
This depends on a working init, mounted data and a matching
`/data/adb/ksud`. It cannot recover a boot failure before those are ready.
It does not unlock, erase or flash partitions. Keep an independent
recovery path and a known-good boot image.

`positron/legacy-compat.patch` also records new access log events in Unix
time to match Manager v3.5.0. Existing records keep their older timestamps.
The build verifies the only UAPI addition is the fastbootd query and
exercises gesture handling with host-side tests.

## Integration retained from R2

An earlier build loaded the driver but reported zero of four dynamic hooks
installed. This branch retains the driver's [manual integration mode](https://kernelsu-next.github.io/webpage/pages/how-to-integrate-for-non-gki.html)
with the API of the pinned revision. The shared exec path handles native and
compat calls. The init read handler is limited to PID 1, the boot-key
handler to accepted early key transitions, and the driver checks its own manager requests.
Positron's ordinary reboot permissions are unchanged.

CI inspects six calls in LLVM bitcode and checks the definitions in the
driver objects before linking the kernel. It rejects dynamic hook objects,
compares the embedded config with the generated config and checks the
packaged Image byte for byte. See `manual-hooks.txt` in the build information.
These checks cannot establish that Android init or the manager ran correctly.

## Build

Push a commit to `17-ksunext-susfs` to run `.github/workflows/positron-veux.yml`.
The workflow uses LLVM 18 and `arch/arm64/configs/veux_defconfig` in a clean
checkout with an LLVM 18 compiler cache restored by GitHub Actions. A successful run has
two separate artifacts.

* `Positron-KSUNext-SUSFS-veux_DD-MM-YY.zip` is the recovery package. The date is the packaging day in Indian Standard Time (Asia/Kolkata). It contains
  `META-INF/com/google/android/update-binary`, `anykernel.sh` and `Image`
  directly at the root of the ZIP.
* `Positron-build-info` contains the log, component versions, configuration,
  build-time compatibility changes and SHA-256 checksum. It is for inspection
  only. Failed builds may have partial logs.

To reproduce the build in a clean checkout of this branch, install the
packages from the workflow, then run these commands from the repository root.

```sh
export PATH="/usr/lib/llvm-18/bin:$PATH"
git submodule update --init -- KernelSU-Next
git clone https://github.com/osm0sis/AnyKernel3.git ../AnyKernel3
git -C ../AnyKernel3 checkout --detach 41f04bdb4ee30a44e429c2c1131d5e8bb32b15f1
bash positron/build.sh
bash positron/package.sh ../AnyKernel3
```

Use the build script for local builds. A direct kernel make invocation
skips the driver preparation and host tests. The scripts use flock from
util-linux to serialize builds and packaging in a checkout. Packaging
requires a successful build at the current commit and checks both the
image and the installer against the saved hashes before publishing the ZIP.

Use a disposable checkout. Upstream legacy Kbuild can add compatibility
changes to the working tree. The build captures them in
`dist/compatibility-diff.txt`.

## Before testing

This is an unofficial kernel for an unlocked device running a compatible
LineageOS build. A successful compile cannot test your specific ROM, recovery,
boot chain, or peripherals. Keep a copy of the original boot image from your
exact installed build and a tested way to restore it. Back up your data first.
Do not install during an OTA or slot switch.

Verify the downloaded ZIP against the SHA-256 from the same run. Replace
`DD-MM-YY` in the examples below with the date in the downloaded filename. On Windows
use `Get-FileHash .\Positron-KSUNext-SUSFS-veux_DD-MM-YY.zip -Algorithm SHA256`. On Linux use
`sha256sum Positron-KSUNext-SUSFS-veux_DD-MM-YY.zip`. Stop if the digest differs. Recovery must
support third-party update ZIPs. This package is not signed by LineageOS.

In Lineage Recovery choose **Apply update** and **Apply from ADB**. From the
computer, with the verified ZIP in the current directory, run
`adb sideload Positron-KSUNext-SUSFS-veux_DD-MM-YY.zip`. The installer targets the current
slot's boot partition and requires boot header v3. It leaves the existing
ramdisk in place and does not supply a DTB, DTBO, vendor boot or vbmeta image.
If recovery rejects the package or the installer reports a failed check,
stop and save the log.

After boot, verify the kernel release, SELinux enforcing status, network,
Wi-Fi, cameras, calls and charging. Check the driver in the official
[KernelSU Next manager](https://github.com/KernelSU-Next/KernelSU-Next/releases).
Keep root access limited to trusted apps.


Use these read-only checks after reboot. Compare the release suffix with
the short commit in the Actions run and confirm `CONFIG_KSU_MANUAL_HOOK=y`.

```sh
adb shell uname -r
adb shell "zcat /proc/config.gz | grep -E '^CONFIG_(KSU|SECCOMP)'"
adb shell getenforce
```

Verify the official manager recognizes the built-in driver and can manage
a permission request from a trusted test app. Another root provider can
also answer `su`, so a successful shell command alone is inconclusive.
This installer preserves the existing ramdisk, including any Magisk changes.
Avoid running two root providers together. Keep the original backup separate
from any patched boot image.
