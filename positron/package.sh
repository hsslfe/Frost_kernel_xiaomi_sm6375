#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
ak=$(realpath "${1:?Pass a clean AnyKernel3 checkout}")
rev=41f04bdb4ee30a44e429c2c1131d5e8bb32b15f1
test "$(git -C "$ak" rev-parse HEAD)" = "$rev"
mkdir -p dist
zipfile="$PWD/dist/Positron-KSUNext-veux-r4.zip"
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
git -C "$ak" archive "$rev" META-INF tools LICENSE | tar -x -C "$stage"
install -m 0755 positron/anykernel.sh "$stage/anykernel.sh"
install -m 0644 out/arch/arm64/boot/Image "$stage/Image"
bash -n "$stage/anykernel.sh"
python3 - "$stage/Image" <<'PY'
from pathlib import Path
import sys
image = Path(sys.argv[1])
with image.open("rb") as stream:
    header = stream.read(64)
if header[56:60] != b"ARM\x64" or not 1_048_576 < image.stat().st_size < 134_217_728:
    raise SystemExit("Invalid arm64 Image or too large for veux boot")
PY
(
  cd "$stage"
  for f in META-INF/com/google/android/{update-binary,updater-script} tools/{ak3-core.sh,magiskboot,busybox}; do
    test -s "$f"
  done
  sha256sum Image > Image.sha256
  rm -f "$zipfile"
  zip -q -r -9 "$zipfile" META-INF tools LICENSE anykernel.sh Image Image.sha256
)
unzip -tq "$zipfile"
unzip -p "$zipfile" Image | cmp - out/arch/arm64/boot/Image
echo "AnyKernel3 $rev" >> dist/versions.txt
(cd dist && sha256sum Positron-KSUNext-veux-r4.zip | tee Positron-KSUNext-veux-r4.zip.sha256)
