#!/usr/bin/env bash
# apply.sh: put the disposable VM guest into a fixed, reproducible state for golden captures, or undo it.
# Host side; stages tools/fixture/ into the guest and runs guest.sh there through tools/vm.sh ssh.
#
# Usage: tools/fixture/apply.sh up|down|status
#
# up      fixed fake windows, the end-4 default wallpaper, a fake battery (UPower), a fake MPRIS player and fake
#         weather for qs; stops hypridle and runs qs from a patched copy of the guest's ii config
# down    reverses all of it: real upowerd, live `qs -c ii`, hypridle, original config values
# status  prints what is currently applied
#
# Details: docs/VM.md ("Fixture state").
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
VM="$SCRIPT_DIR/../vm.sh"
FX=/tmp/nitinol-fixture   # guest staging dir

die() { echo "fixture: $*" >&2; exit 1; }
[ $# -eq 1 ] || die "usage: apply.sh up|down|status"
case $1 in up|down|status) ;; *) die "usage: apply.sh up|down|status" ;; esac

[[ "$("$VM" status 2>/dev/null)" == *"State:"*running* ]] || die "VM is not running (tools/vm.sh up)"

# Copy a host file into the guest staging dir (mode $3, default 644).
put() { "$VM" ssh "cat > '$FX/$2' && chmod ${3:-644} '$FX/$2'" <"$1"; }

"$VM" ssh "mkdir -p $FX" || die "cannot reach the guest over ssh"
put "$SCRIPT_DIR/guest.sh" guest.sh 755
put "$SCRIPT_DIR/mpris-player.py" mpris-player.py
put "$SCRIPT_DIR/weather.json" weather.json
put "$SCRIPT_DIR/../legacy-patches/golden-weather-fixture.patch" weather.patch
put "$SCRIPT_DIR/../../reference/end4/assets/images/default_wallpaper.png" wallpaper.png

"$VM" ssh "$FX/guest.sh $1"
