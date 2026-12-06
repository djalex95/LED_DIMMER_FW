#!/usr/bin/env bash
# Downloads the ST packs listed in tools/ci/packs.txt and unpacks them in the
# layout STM32CubeMX2 uses under %LOCALAPPDATA%\stm32cube\packs:
#   <root>/STMicroelectronics/<name>/<version>/...
# Usage: bash tools/ci/fetch_packs.sh <root>      (e.g. "$LOCALAPPDATA/stm32cube/packs")
# Packs are public CMSIS packs; the server is the <url> of their .pdsc files.
set -euo pipefail
root="${1:?usage: fetch_packs.sh <pack root>}"
list="$(dirname "$0")/packs.txt"
server="https://developer.st.com/st-pack-server/api/v1/pack"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
grep -v '^\s*#' "$list" | while read -r name version; do
  [ -n "${name:-}" ] || continue
  dest="$root/STMicroelectronics/$name/$version"
  if [ -f "$dest/STMicroelectronics.$name.pdsc" ]; then
    echo "present: $name $version"
    continue
  fi
  file="STMicroelectronics.$name.$version.pack"
  echo "download: $file"
  curl -fsSL --retry 3 -o "$tmp/$file" "$server/$file"
  mkdir -p "$dest"
  unzip -q -o "$tmp/$file" -d "$dest"
  [ -f "$dest/STMicroelectronics.$name.pdsc" ] || { echo "unexpected pack layout: $file" >&2; exit 1; }
done
