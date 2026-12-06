#!/usr/bin/env bash
# Builds the nitinol-core staticlib for Meson (see core/meson.build).
# Cargo tracks its own inputs, so Meson runs this on every build; the archive is
# copied to Meson's output path only when it changed, so a no-op cargo build
# does not force a relink.
# Usage: cargo-staticlib.sh <cargo> <Cargo.toml> <dev|release> <target-dir> <output.a>
set -euo pipefail

cargo="$1"
manifest="$2"
profile="$3"
target_dir="$4"
output="$5"

"$cargo" build --locked --quiet \
  --manifest-path "$manifest" \
  --package nitinol-core --lib \
  --profile "$profile" \
  --target-dir "$target_dir"

case "$profile" in
  dev) profile_dir=debug ;;
  *) profile_dir="$profile" ;;
esac
built="$target_dir/$profile_dir/libnitinol_core.a"

if ! cmp -s "$built" "$output"; then
  cp "$built" "$output.tmp"
  mv "$output.tmp" "$output"
fi
