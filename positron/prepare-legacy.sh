#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
patch="$PWD/positron/legacy-compat.patch"
cd KernelSU-Next

# Reject mixed states or unexpected edits, including a partially applied patch.
matches() {
  local file old new expected
  while read -r file old new; do
    expected=$old
    if [[ "$1" == after ]]; then expected=$new; fi
    [[ "$(git hash-object "$file")" == "$expected" ]] || return 1
  done < <(awk '/^diff --git / { path=substr($3,3) }
               /^index / { split($2,h,/\.\./); print path,h[1],h[2] }' "$patch")
}

case "${1:-}" in
  --revert)
    if matches after; then
      git apply -R "$patch"
      matches before
    elif ! git diff --quiet HEAD -- uapi; then
      echo "Unexpected changes to KernelSU Next UAPI" >&2
      exit 1
    fi ;;
  "")
    if matches before; then git apply "$patch"; fi
    matches after || { echo "Unexpected legacy compatibility sources" >&2; exit 1; } ;;
  --verify) matches after ;;
  *) exit 2 ;;
esac
