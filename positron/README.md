# Positron for Xiaomi veux and peux

The `17-ksunext` branch tracks Positron 5.4.302 with the official KernelSU Next
legacy driver pinned at `465490a26667ba4cf00b3be975a7e28e53978829`. The regular
v3.4.2 kernel driver targets newer kernels. See the [upstream compatibility
discussion](https://github.com/KernelSU-Next/KernelSU-Next/issues/1774).
This is a built-in driver with manager authentication and app profiles.

## SUSFS

SUSFS v2.4.0 is built in. The kernel side comes from the 5.4 patch in
[JackA1ltman/NonGKI_Kernel_Build_2nd](https://github.com/JackA1ltman/NonGKI_Kernel_Build_2nd)
(commit `9cf4a5c`), with the `/proc/*/fdinfo` hunk adapted to this tree.
`positron/susfs-ksu.patch` connects it to the pinned driver, so the driver
revision and UAPI 5 stay the same. `positron/prepare-susfs.sh` applies it.

Control SUSFS with a userspace module whose `ksu_susfs` tool matches v2.4.0.
Hiding of root mounts from processes without root and AVC log spoofing are
on from boot. The stock Manager has no SUSFS screen. Hiding paths and files still needs rules
from the tool. A successful build does not show that hiding works on a phone.

## R4 package observer stability tests

R4 is a test build based on R3 (`263466aa`). It uses the same driver revision,
Manager interface, device configuration and recovery installer. The package
observer now supplies Positron 5.4's required mark cleanup callback. It publishes
a watch only after a successful registration, keeps the original error code
and retries only missing watches on repeated initialization. A failure on
either directory reports an incomplete setup. At boot completion the driver
checks the current package list once to reconcile changes missed before
the watches were registered.

The build runs `positron/tests/observer.sh` against the actual watcher functions
with simulated kernel objects. It checks that the original code lacks the
callback, injects lookup, memory allocation and registration failures and runs
four threads against initialization and teardown. See `observer.txt` in the
build information. These tests do not model asynchronous kernel workqueues.
On the phone, verify package list updates after installing and removing a
trusted test app. Reboot twice and check the list again.

## Manager seccomp behavior inherited from R3

R3 preserves the app filter that Android installs when it starts the
recognized Manager. R2's Linux 5.4 UID hook explicitly removed that filter.
R3 removes that action and leaves the driver's Manager descriptor setup
in place. It neither adds allowed syscalls nor installs a replacement filter.
If Android supplies no filter, this change cannot create one. The Manager
APK, the kernel's seccomp implementation and the driver's handling of other
root-authorized apps and privileged sessions stay unchanged.

The patch applies to one pinned source file. CI checks its object ID,
runs the exact UID hook body with host test doubles and a process-local
seccomp filter, and checks the ARM64 LLVM control flow for direct calls that
change filtering on the Manager path. R2 must trigger the negative control.
See `manager-seccomp.txt` in the build information. This is a build-time
test. The phone still needs runtime checks.

### Device acceptance

Keep R3 (`263466aa`) and a known-good matching boot backup accessible
off the phone. Use the same official Manager 3.4.2 for comparison.

1. Boot R4, check the kernel release against the GitHub commit and verify
   SELinux remains Enforcing. Confirm that Manager detects the manual driver.
2. Check that Manager reports **Filter**. Version 3.4.2 uses
   [PR_GET_SECCOMP from its own thread](https://github.com/KernelSU-Next/KernelSU-Next/blob/v3.4.2/manager/app/src/main/java/com/rifsxd/ksunext/ui/screen/Home.kt#L1038).
   An ADB shell's own status measures a different process.
3. If existing permissions allow inspection, open Manager and use
   `adb shell pidof com.rifsxd.ksunext` followed by
   `adb shell grep '^Seccomp:' /proc/PID/status` with the actual numeric PID.
   Expect 2 for the main thread. A permission error is inconclusive.
4. Confirm that Manager can open its module list, use its normal shell
   functions and manage a test app's permissions. A helper process may inherit
   restrictions and fail even when Manager recognizes the kernel. Reopen
   Manager and repeat after a reboot. Avoid changing modules while testing.

If the phone fails to boot or Manager loses functionality, restore the prior
known-good boot backup or sideload the previously tested R3 kernel on the
same ROM and slot. Record the exact failure before making other changes.

## Manager compatibility

The stock [v3.4.2 manager](https://github.com/KernelSU-Next/KernelSU-Next/releases/tag/v3.4.2)
uses UAPI 5. The [next legacy revision](https://github.com/KernelSU-Next/KernelSU-Next/commit/0b17f24246db5c80c056b92c15bcad2b77f1276e)
changes that interface to 6. This build keeps the last UAPI 5 revision and
takes three stability fixes from legacy `e5f5ec998de88b9fc43c62cff8f7ae12d3f4800a`
for init.rc path resolution, file references and SELinux memory allocation.
The build checks the three files against the donor revision and the UAPI
against the base revision. It does not override the version or manager key.

## Integration retained from R2

An earlier build loaded the driver but reported zero of four dynamic hooks
installed. R4 retains the driver's [manual integration mode](https://kernelsu-next.github.io/webpage/pages/how-to-integrate-for-non-gki.html)
with the API of the pinned revision. The shared exec path handles native and
compat calls. The init read handler is limited to PID 1, the safe-mode
handler to volume down, and the driver checks its own manager requests.
Positron's ordinary reboot permissions are unchanged.

CI inspects six calls in LLVM bitcode and checks the definitions in the
driver objects before linking the kernel. It rejects dynamic hook objects,
compares the embedded config with the generated config and checks the
packaged Image byte for byte. See `manual-hooks.txt` in the build information.
These checks cannot establish that Android init or the manager ran correctly.

## Build

Push a commit to `17-ksunext` to run `.github/workflows/positron-veux.yml`.
The workflow uses LLVM 18 and `arch/arm64/configs/veux_defconfig` in a clean
checkout without compiler cache restoration or reuse. A successful run has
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
