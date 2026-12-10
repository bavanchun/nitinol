#!/usr/bin/env bash
# unlock-test.sh: lock nitinol's own lock screen in the disposable VM and unlock it by typing the guest user's
# password, through nitinol-pam-helper. Checks that a wrong password is rejected first. Host side; drives the
# guest through tools/vm.sh.
#
# Usage: tools/unlock-test.sh [--build-dir DIR] [--password-file FILE] [--out DIR]
#
#   --build-dir      host path of the nitinol build tree (default <repo>/build-debug); it must be visible inside
#                    the guest under the main checkout's /mnt/nitinol mount
#   --password-file  guest user's password (default ~/VMs/nitinol/credentials.txt). It is only ever fed to
#                    `vm.sh type -` and `grep -f` on stdin; it is never printed, logged or placed in argv.
#   --out            host dir for the lock-screen screenshot and the guest logs (default a temp dir)
#
# The checkout is bind-mounted onto the host path inside the guest so the adjacent nitinol-pam-helper is used
# (see tools/vm-guest-lib.sh and docs/BASELINE.md).
#
# Stops the guest's hypridle for the run (restored on exit). The end-4 `qs -c ii` is left running: its own lock
# is a separate mechanism and is never triggered.
#
# Exit status: 0 when all checks pass, 1 when a check fails, 2 on a setup error.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
GD=/tmp/nitinol-unlock   # guest staging dir

BUILD_DIR="$REPO_ROOT/build-debug" PASSWORD_FILE="$HOME/VMs/nitinol/credentials.txt" OUT=""
while [ $# -gt 0 ]; do
  case $1 in
    --build-dir) BUILD_DIR=${2:?}; shift 2 ;;
    --password-file) PASSWORD_FILE=${2:?}; shift 2 ;;
    --out) OUT=${2:?}; shift 2 ;;
    -h|--help) sed -n '2,20p' "$0"; exit 0 ;;
    *) echo "unlock-test: unknown option $1" >&2; exit 2 ;;
  esac
done

# shellcheck source=tools/vm-guest-lib.sh
. "$SCRIPT_DIR/vm-guest-lib.sh"

[ -r "$PASSWORD_FILE" ] || die "cannot read the password file"
OUT=${OUT:-$(mktemp -d "${TMPDIR:-/tmp}/nitinol-unlock.XXXXXX")}
mkdir -p "$OUT"

trap guest_cleanup EXIT
log "staging the guest"
guest_setup
# The config directory is <NITINOL_CONFIG_HOME>/nitinol.
g "mkdir -p $GD/config/nitinol && printf '[lockscreen]\nenabled = true\n' > $GD/config/nitinol/config.toml"

log "starting nitinol (lock screen enabled, debug log)"
guest_start_nitinol
ready=1
if guest_wait_ipc; then ready=0; nitinol_msg status >"$OUT/status-0.txt"; fi
check "nitinol started and answers IPC" "[ $ready -eq 0 ]"
[ "$ready" -eq 0 ] || { g "tail -20 $GD/nitinol.log" >&2; exit 1; }
check "starts unlocked" "grep -q '\"locked\": false' '$OUT/status-0.txt'"

# Record every exec the nitinol process tree makes, to attribute authentication to the helper.
g "sudo setsid -f strace -f -qq -e trace=execve -o $GD/strace.log -p \$(pgrep -fo '$REPO_ROOT/$BUILD_REL/[n]itinol') >/dev/null 2>&1 </dev/null"
sleep 2

out=$(nitinol_msg session lock 2>&1 || true)
check "session lock via IPC returns ok" '[ "$out" = ok ]'
sleep 3
check "status reports locked" "nitinol_msg status | grep -q '\"locked\": true'"
"$VM" shot "$OUT/locked.png" || true

# 1. A wrong password must be rejected and leave the session locked.
printf 'not-the-password\n' | "$VM" type -
sleep 4
check "wrong password: still locked" "nitinol_msg status | grep -q '\"locked\": true'"
check "wrong password: helper reported failure in the log" "g \"grep -a -c 'authentication failed' $GD/nitinol.log\" | grep -qv '^0\$'"

# 2. The right one (stdin only) must unlock.
"$VM" type - <"$PASSWORD_FILE"
unlocked=1
for _ in $(seq 1 15); do
  if nitinol_msg status | grep -q '"locked": false'; then unlocked=0; break; fi
  sleep 1
done
check "right password: unlocked" "[ $unlocked -eq 0 ]"
check "right password: helper reported success in the log" "g \"grep -a -c 'authentication succeeded' $GD/nitinol.log\" | grep -qv '^0\$'"
check "right password: session unlock requested in the log" "g \"grep -a -c 'session unlock requested' $GD/nitinol.log\" | grep -qv '^0\$'"
check "authentication ran through the adjacent nitinol-pam-helper (execve in strace)" \
  "g \"grep -c 'execve(\\\"$REPO_ROOT/$BUILD_REL/nitinol-pam-helper\\\"' $GD/strace.log\" | grep -qv '^0\$'"

# The password must not appear in the nitinol log (the helper receives it on a pipe, never in argv).
check "password is absent from the nitinol log" "! g \"grep -a -q -F -f /dev/stdin $GD/nitinol.log\" <\"\$PASSWORD_FILE\""

g "cat $GD/nitinol.log" >"$OUT/nitinol.log" 2>/dev/null || true
g "cat $GD/strace.log" >"$OUT/strace.log" 2>/dev/null || true
log "artifacts in $OUT"
[ "$FAILS" -eq 0 ] && { echo "unlock-test: ALL PASS"; exit 0; }
echo "unlock-test: $FAILS check(s) failed" >&2
exit 1
