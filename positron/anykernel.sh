# AnyKernel3 installer for Xiaomi veux/peux (A/B, boot header v3).
properties() { '
kernel.string=Positron 5.4 R4 | KernelSU Next manual 465490a | veux / peux
do.devicecheck=1
do.modules=0
do.systemless=0
do.cleanup=1
do.cleanuponabort=1
device.name1=veux
device.name2=peux
supported.versions=
supported.patchlevels=
supported.vendorpatchlevels=
'; }

BLOCK=boot
IS_SLOT_DEVICE=1
SLOT_SELECT=active
RAMDISK_COMPRESSION=auto
PATCH_VBMETA_FLAG=0
NO_VBMETA_PARTITION_PATCH=1
. tools/ak3-core.sh
type flash_boot >/dev/null 2>&1 || exit 1

case "$SLOT:$BLOCK" in
  _a:*/boot_a|_b:*/boot_b) ;;
  *) abort "Cannot confirm the active boot partition" ;;
esac
[ -b "$BLOCK" ] || abort "Boot partition is unavailable"
[ -s "$AKHOME/Image" ] || abort "Missing kernel image"
(cd "$AKHOME" && sha256sum -c Image.sha256) || abort "Kernel checksum failed"
split_boot
[ "$(head -c 8 "$BOOTIMG")" = "ANDROID!" ] || abort "Unexpected boot image"
[ "$(od -An -tu4 -j40 -N4 "$BOOTIMG" | tr -d '[:space:]')" = 3 ] || abort "Requires boot header v3"
flash_boot
