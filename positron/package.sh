#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
ak=$(realpath "${1:?Pass a clean AnyKernel3 checkout}")
rev=41f04bdb4ee30a44e429c2c1131d5e8bb32b15f1
test "$(git -C "$ak" rev-parse HEAD)" = "$rev"
mkdir -p dist
exec 9>dist/.build.lock
flock -n 9 || { echo "Build or packaging already in progress" >&2; exit 1; }
test "$(head -n 1 dist/versions.txt)" = "$(git rev-parse HEAD)" || {
  echo "Build revision changed. Run positron/build.sh again." >&2
  exit 1
}
build_date=$(TZ=Asia/Kolkata date +%d-%m-%y)
zipfile="$PWD/dist/Positron-KSUNext-SUSFS-veux_${build_date}.zip"
stage=$(mktemp -d "$PWD/dist/.package.XXXXXXXX")
trap 'rm -rf "$stage"' EXIT
git -C "$ak" archive "$rev" META-INF tools LICENSE | tar -x -C "$stage"
install -m 0755 positron/anykernel.sh "$stage/anykernel.sh"
install -m 0644 out/arch/arm64/boot/Image "$stage/Image"
# Compare the staged copies to the last fully checked build.
sha256sum "$stage/Image" "$stage/anykernel.sh" | cut -c1-64 | cmp - dist/verified-image.sha256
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
  zip -q -r -9 package.zip META-INF tools LICENSE anykernel.sh Image Image.sha256
)
unzip -tq "$stage/package.zip"
unzip -p "$stage/package.zip" Image | cmp - "$stage/Image"
unzip -p "$stage/package.zip" anykernel.sh | cmp - "$stage/anykernel.sh"
mv "$stage/package.zip" "$zipfile"
echo "AnyKernel3 $rev" >> dist/versions.txt
(cd dist && sha256sum "${zipfile##*/}" | tee "$zipfile.sha256")
