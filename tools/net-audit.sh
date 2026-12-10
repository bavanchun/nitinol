#!/usr/bin/env bash
# net-audit.sh: prove that nitinol with its default configuration makes no outbound network connection, in the
# disposable VM. Host side; drives the guest through tools/vm.sh.
#
# Usage: tools/net-audit.sh [--build-dir DIR] [--duration SECONDS] [--out DIR]
#
#   --build-dir  host path of the nitinol build tree (default <repo>/build-debug); see tools/vm-guest-lib.sh
#   --duration   length of the observation in seconds (default 930, at least the 900 the plan asks for)
#   --out        host dir for the counters, the kernel log lines and the socket samples (default a temp dir)
#
# Method: nitinol runs inside `systemd-run --user --scope --unit=nitinol-netcheck`. An nftables output-hook table
# matches the packets of that cgroup (`socket cgroupv2`) and counts them: new connections leaving through a
# non-loopback interface (also logged to the kernel log), all packets leaving through a non-loopback interface,
# and loopback packets. The default allowlist (`shell.allowed_https_hosts`) is empty, so every count of
# non-loopback traffic must be zero. The nitinol scope is started only after the rules exist, so startup traffic
# is counted too.
#
# Positive control: a second scope (`nitinol-netcheck-control`) runs curl against a TEST-NET address (no host
# answers; the SYN still leaves the interface) and against a closed loopback port. Its counters must be above
# zero, or the audit fails: that shows the rules attribute traffic.
#
# During the run the script exercises code paths over IPC every 30 s: panel open/close (launcher, control center,
# clipboard, session), the settings window, bar show/hide, configuration get/set/reload, theme and wallpaper
# queries, Wi-Fi and Bluetooth status, OSD and notification requests, and template application.
# Unix-domain sockets (Wayland, D-Bus, the IPC socket) are not network traffic and are not counted. As a second
# check the script samples the inet sockets of the scope's processes every 15 s.
#
# Exit status: 0 when all checks pass, 1 when a check fails, 2 on a setup error.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
GD=/tmp/nitinol-netaudit   # guest scratch dir

BUILD_DIR="$REPO_ROOT/build-debug" DURATION=930 OUT=""
while [ $# -gt 0 ]; do
  case $1 in
    --build-dir) BUILD_DIR=${2:?}; shift 2 ;;
    --duration) DURATION=${2:?}; shift 2 ;;
    --out) OUT=${2:?}; shift 2 ;;
    -h|--help) sed -n '2,30p' "$0"; exit 0 ;;
    *) echo "net-audit: unknown option $1" >&2; exit 2 ;;
  esac
done
[[ $DURATION =~ ^[1-9][0-9]*$ ]] || { echo "net-audit: --duration must be a positive integer" >&2; exit 2; }

# shellcheck source=tools/vm-guest-lib.sh
. "$SCRIPT_DIR/vm-guest-lib.sh"

OUT=${OUT:-$(mktemp -d "${TMPDIR:-/tmp}/nitinol-netaudit.XXXXXX")}
mkdir -p "$OUT"

NFT_TABLE="inet nitinol_netcheck"
SCOPE=nitinol-netcheck
CONTROL=nitinol-netcheck-control

cleanup() {
  set +e
  g "systemctl --user stop $SCOPE.scope $CONTROL.scope; sudo nft delete table $NFT_TABLE" >/dev/null 2>&1
  guest_cleanup
}
trap cleanup EXIT

log "staging the guest (default configuration: empty config home)"
guest_setup

# cgroup paths as nft wants them: relative to the cgroup root, with the number of components as the level.
UM=$(g "systemctl show user@\$(id -u).service -p ControlGroup --value")
UM=${UM#/}
[ -n "$UM" ] || die "cannot find the guest's user manager cgroup"
SCOPE_PATH="$UM/app.slice/$SCOPE.scope"
CONTROL_PATH="$UM/app.slice/$CONTROL.scope"
LEVEL=$(awk -F/ '{print NF}' <<<"$SCOPE_PATH")

# Both scopes start parked on a gate file, so their cgroups exist before the rules are loaded (nft resolves the
# cgroup path at load time) and no traffic can slip through before the rules apply.
g "rm -f $GD/go $GD/go-control
   setsid -f systemd-run --user --scope --quiet --unit=$SCOPE --collect \
     bash -c 'while [ ! -e $GD/go ]; do sleep 0.05; done; exec env $(nitinol_env) NITINOL_LOG_LEVEL=debug $REPO_ROOT/$BUILD_REL/nitinol' \
     >$GD/nitinol.log 2>&1 </dev/null
   setsid -f systemd-run --user --scope --quiet --unit=$CONTROL --collect \
     bash -c 'while [ ! -e $GD/go-control ]; do sleep 0.05; done; curl -s -m 3 -o /dev/null http://192.0.2.1/; curl -s -m 3 -o /dev/null http://127.0.0.1:9/; sleep 2' \
     >$GD/control.log 2>&1 </dev/null"
for _ in $(seq 1 40); do
  g "test -d /sys/fs/cgroup/$SCOPE_PATH && test -d /sys/fs/cgroup/$CONTROL_PATH" && break
  sleep 0.25
done
g "test -d /sys/fs/cgroup/$SCOPE_PATH" || die "scope cgroup $SCOPE_PATH did not appear"

# Everything below counts packets of the scope's cgroup only.
CONTROL_LEVEL=$(awk -F/ '{print NF}' <<<"$CONTROL_PATH")
g "sudo nft -f - <<'NFT'
table $NFT_TABLE {
  counter ext_new {}
  counter ext_pkts {}
  counter lo_pkts {}
  counter ctl_ext_new {}
  counter ctl_lo_pkts {}
  chain out {
    type filter hook output priority filter; policy accept;
    socket cgroupv2 level $LEVEL \"$SCOPE_PATH\" oifname != \"lo\" ct state new log prefix \"nitinol-netcheck new: \" counter name ext_new
    socket cgroupv2 level $LEVEL \"$SCOPE_PATH\" oifname != \"lo\" counter name ext_pkts
    socket cgroupv2 level $LEVEL \"$SCOPE_PATH\" oifname \"lo\" counter name lo_pkts
    socket cgroupv2 level $CONTROL_LEVEL \"$CONTROL_PATH\" oifname != \"lo\" ct state new counter name ctl_ext_new
    socket cgroupv2 level $CONTROL_LEVEL \"$CONTROL_PATH\" oifname \"lo\" counter name ctl_lo_pkts
  }
}
NFT" || die "could not load the nftables rules"
SINCE=$(g "date '+%Y-%m-%d %H:%M:%S'")

log "rules loaded; releasing nitinol and the control for $DURATION s"
START=$(date +%s)
g "touch $GD/go $GD/go-control"
guest_wait_ipc || { g "tail -20 $GD/nitinol.log" >&2; die "nitinol did not start"; }

counter() { # name field(packets|bytes)
  g "sudo nft list counter $NFT_TABLE $1" | sed -n "s/.*$2 \([0-9][0-9]*\).*/\1/p" | head -1
}

# One round of IPC calls that touch panels, configuration and services.
exercise() {
  local round=$1 cmd
  for cmd in \
    "status" \
    "panel-open launcher" "panel-close launcher" \
    "panel-open control-center" "panel-close control-center" \
    "panel-open clipboard" "panel-close clipboard" \
    "panel-open session" "panel-close session" \
    "settings-open" "settings-close" \
    "bar-show" "bar-hide" \
    "config-get osd.enabled" "config-set osd.enabled false" "config-reload" \
    "theme-mode-get" "color-scheme-get" "wallpaper-get" \
    "wifi-status" "bluetooth-status" "notification-dnd-status" \
    "volume-osd 30" "brightness-osd 30" "notification-show audit body" "templates-apply"; do
    # shellcheck disable=SC2086
    nitinol_msg $cmd >>"$OUT/exercise.log" 2>&1 || echo "round $round: '$cmd' failed" >>"$OUT/exercise.log"
  done
}

: >"$OUT/exercise.log"
: >"$OUT/sockets.log"
round=0
while [ $(( $(date +%s) - START )) -lt "$DURATION" ]; do
  round=$((round + 1))
  exercise "$round"
  # Inet sockets of every process in the scope: a connection attempt that bypassed the counters would show here.
  g "for p in \$(cat /sys/fs/cgroup/$SCOPE_PATH/cgroup.procs); do ss -H -tuanp 2>/dev/null | grep -F \"pid=\$p,\"; done" >>"$OUT/sockets.log" 2>/dev/null || true
  sleep 15
  g "for p in \$(cat /sys/fs/cgroup/$SCOPE_PATH/cgroup.procs); do ss -H -tuanp 2>/dev/null | grep -F \"pid=\$p,\"; done" >>"$OUT/sockets.log" 2>/dev/null || true
  sleep 15
done
ELAPSED=$(( $(date +%s) - START ))

ALIVE=0; g "test -d /sys/fs/cgroup/$SCOPE_PATH && pgrep -fo '$REPO_ROOT/$BUILD_REL/[n]itinol' >/dev/null" || ALIVE=1
EXT_NEW=$(counter ext_new packets)
EXT_PKTS=$(counter ext_pkts packets)
LO_PKTS=$(counter lo_pkts packets)
CTL_EXT=$(counter ctl_ext_new packets)
CTL_LO=$(counter ctl_lo_pkts packets)
g "journalctl -k --since '$SINCE' --no-pager | grep 'nitinol-netcheck new' || true" >"$OUT/kernel-log.txt"
g "grep -a -c 'WARN\|ERROR' $GD/nitinol.log; grep -a 'WARN\|ERROR' $GD/nitinol.log | cut -c1-200 | sort | uniq -c | sort -rn | head -20" >"$OUT/nitinol-warnings.txt" 2>/dev/null || true
g "cat $GD/nitinol.log" >"$OUT/nitinol.log" 2>/dev/null || true
nitinol_msg status >"$OUT/status-final.txt" 2>&1 || true
SOCK_LINES=$(grep -c . "$OUT/sockets.log" || true)
EXT_SOCKS=$(grep -v -E '127\.0\.0\.1|\[::1\]|\*:\*|0\.0\.0\.0:\*|\[::\]:\*' "$OUT/sockets.log" | grep -c . || true)
EXERCISE_FAILS=$(grep -c ' failed$' "$OUT/exercise.log" || true)

# Rule attribution probe, after the counters above are read: move a curl into nitinol's own cgroup and check that
# the nitinol rules count its SYN. This proves the scope rules (not only the control's) match real traffic.
PROBE_BEFORE=$EXT_NEW
g "sudo sh -c 'echo \$\$ > /sys/fs/cgroup/$SCOPE_PATH/cgroup.procs && exec curl -s -m 3 -o /dev/null http://192.0.2.1/'" || true
PROBE_AFTER=$(counter ext_new packets)

{
  echo "duration_s=$ELAPSED rounds=$round"
  echo "nitinol_alive_at_end=$([ $ALIVE -eq 0 ] && echo yes || echo no)"
  echo "ext_new_connections=$EXT_NEW ext_packets=$EXT_PKTS loopback_packets=$LO_PKTS"
  echo "control_ext_new=$CTL_EXT control_loopback_packets=$CTL_LO"
  echo "inet_socket_samples=$SOCK_LINES non_loopback_socket_samples=$EXT_SOCKS"
  echo "exercise_commands_with_error_reply=$EXERCISE_FAILS (expected in the VM: no bar by default, no network manager, bluez or audio output)"
  echo "probe_ext_new_before=$PROBE_BEFORE probe_ext_new_after=$PROBE_AFTER"
} | tee "$OUT/summary.txt"

if [ "$DURATION" -ge 900 ]; then
  check "observed for at least 900 s" "[ $ELAPSED -ge 900 ]"
else
  echo "NOTE  short run ($DURATION s): not a full audit"
fi
check "nitinol still running at the end" "[ $ALIVE -eq 0 ]"
check "positive control: the rules saw the control's outbound SYN" "[ ${CTL_EXT:-0} -ge 1 ]"
check "positive control: the rules saw the control's loopback packets" "[ ${CTL_LO:-0} -ge 1 ]"
check "no new outbound connection from nitinol (non-loopback)" "[ ${EXT_NEW:-1} -eq 0 ]"
check "no packet from nitinol left through a non-loopback interface" "[ ${EXT_PKTS:-1} -eq 0 ]"
check "attribution probe: a curl placed in nitinol's cgroup is counted" "[ ${PROBE_AFTER:-0} -gt ${PROBE_BEFORE:-0} ]"
check "no non-loopback inet socket in the scope's processes" "[ ${EXT_SOCKS:-1} -eq 0 ]"
log "artifacts in $OUT"
[ "$FAILS" -eq 0 ] && { echo "net-audit: ALL PASS"; exit 0; }
echo "net-audit: $FAILS check(s) failed" >&2
exit 1
