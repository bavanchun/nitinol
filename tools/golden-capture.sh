#!/usr/bin/env bash
# golden-capture.sh: capture the Resources widget (and its hover popup) from end-4 `qs` and from the nitinol
# spike inside the disposable VM, for tools/golden-diff.sh. Host side; drives the guest through tools/vm.sh ssh.
#
# Usage:
#   tools/golden-capture.sh [--shell qs|nitinol|both] [--surface resources|bar|widget] [--widget NAME] [--out DIR]
#                           [--fixtures "mid warn wrong"] [--repeats 2] [--build GUEST_DIR] [--no-popup] [--settle 2]
#
#   --shell      which half to capture (default both)
#   --surface    resources (default): the Resources widget with fixtures; bar: the whole bar layer
#                (quickshell:bar, live config, no fixtures) into <out>/{qs,nitinol}/bar-<n>.png;
#                widget: one bar widget by its NITINOL_GEOM name (live config, no fixtures) into
#                <out>/{qs,nitinol}/<widget>-<n>.png
#   --widget     the NITINOL_GEOM name for --surface widget (default resources). nitinol logs every bar widget
#                (NITINOL_GOLDEN_GEOM=1); the qs patch golden-resources-geometry logs only resources
#   --out        host output dir (default <repo>/reference/golden/spike, gitignored); files land in
#                <out>/{qs,nitinol}/<fixture>-<n>.png, <fixture>-popup-<n>.png, <fixture>-<n>.geom
#   --build      GUEST path of the nitinol build dir holding the `nitinol` binary
#                (default /mnt/nitinol/build-release, the read-only host checkout mount)
#
# qs half: copies the guest's ~/.config/quickshell/ii to /tmp/nitinol-golden-ii, applies
# golden-resources-fixture + golden-resources-geometry (patch --fuzz=0) and runs `qs -p` on the copy. The live
# `ii` config is never modified; the live `qs -c ii` is stopped for the run and restarted on exit with its
# original environment.
#
# nitinol half: UNTESTED until the spike binary exists. It runs <build>/nitinol with a temporary
# XDG_CONFIG_HOME/XDG_STATE_HOME/XDG_CACHE_HOME whose config.toml enables [ii.bar].
#
# The monitor must have scale 1 and be at least 1200 px wide; resolution and refresh are recorded in
# <out>/capture-info.txt.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
VM="$SCRIPT_DIR/vm.sh"
GD=/tmp/nitinol-golden          # guest staging dir
QS_COPY=/tmp/nitinol-golden-ii  # guest patched config copy

SHELLS=both OUT="$REPO_ROOT/reference/golden/spike" FIXTURES="mid warn wrong" REPEATS=2 SURFACE=resources WIDGET=resources
BUILD=/mnt/nitinol/build-release POPUP=1 SETTLE=2

die() { echo "golden-capture: $*" >&2; exit 1; }
log() { echo "golden-capture: $*" >&2; }

while [ $# -gt 0 ]; do
  case $1 in
    --shell) SHELLS=${2:?}; shift 2 ;;
    --surface) SURFACE=${2:?}; shift 2 ;;
    --widget) WIDGET=${2:?}; shift 2 ;;
    --out) OUT=${2:?}; shift 2 ;;
    --fixtures) FIXTURES=${2:?}; shift 2 ;;
    --repeats) REPEATS=${2:?}; shift 2 ;;
    --build) BUILD=${2:?}; shift 2 ;;
    --no-popup) POPUP=0; shift ;;
    --settle) SETTLE=${2:?}; shift 2 ;;
    -h|--help) sed -n '2,29p' "$0"; exit 0 ;;
    *) die "unknown option $1" ;;
  esac
done
case $SHELLS in qs|nitinol|both) ;; *) die "--shell must be qs, nitinol or both" ;; esac
case $SURFACE in resources|bar|widget) ;; *) die "--surface must be resources, bar or widget" ;; esac
[[ $WIDGET =~ ^[a-z_]+$ ]] || die "bad widget name $WIDGET"
if [ "$SURFACE" = widget ] && [ "$WIDGET" != resources ] && [ "$SHELLS" != nitinol ]; then
  die "qs logs only the resources rect (golden-resources-geometry); use --shell nitinol for $WIDGET"
fi
[[ $REPEATS =~ ^[1-9][0-9]*$ ]] || die "--repeats must be a positive integer"
for f in $FIXTURES; do
  [[ $f =~ ^[a-z0-9]+$ ]] || die "bad fixture name $f"
  [ -r "$SCRIPT_DIR/fixture/resources/$f.fixture" ] || die "missing fixture file tools/fixture/resources/$f.fixture"
done

# Run a script in the guest with the Wayland/Hyprland session variables set.
g() {
  local rc i
  for i in 1 2 3; do
    rc=0; "$VM" ssh ". $GD/genv.sh; $1" || rc=$?
    [ "$rc" -ne 255 ] && return "$rc"   # 255 is an ssh transport failure; retry those only
    sleep 2
  done
  return 255
}
# Copy stdin to a guest file.
put() { "$VM" ssh "cat > '$1' && chmod ${2:-644} '$1'"; }

stage_guest() {
  "$VM" ssh "mkdir -p $GD" || die "cannot reach the guest (is the VM up? tools/vm.sh up)"
  put "$GD/genv.sh" <<'EOF'
export XDG_RUNTIME_DIR=/run/user/$(id -u)
export WAYLAND_DISPLAY=$(basename "$(ls "$XDG_RUNTIME_DIR"/wayland-* | grep -v lock | head -1)")
export HYPRLAND_INSTANCE_SIGNATURE=$(ls "$XDG_RUNTIME_DIR/hypr" | head -1)
export DBUS_SESSION_BUS_ADDRESS=unix:path=$XDG_RUNTIME_DIR/bus
EOF
  # run-with-env.sh LOG [VAR=val ...] -- cmd args...: detached run in the live session environment + overrides.
  put "$GD/run-with-env.sh" 755 <<'EOF'
#!/usr/bin/env bash
set -eu
log=$1; shift
envs=()
while IFS= read -r -d '' kv; do envs+=("$kv"); done < /tmp/nitinol-golden/live.environ
while [ "$1" != -- ]; do envs+=("$1"); shift; done
shift
setsid -f bash -c 'echo $$ > "$0"; exec env -i "$@"' "${PIDFILE:-/tmp/nitinol-golden/proc.pid}" "${envs[@]}" "$@" >"$log" 2>&1 </dev/null
EOF
}

# Resolved once: an unexpanded $HOME reaches nitinol as a literal path and it silently uses its built-in palette.
GUEST_HOME=""
# Fail fast on anything that makes the comparison meaningless.
check_monitor() {
  local json
  json=$(g 'hyprctl monitors -j') || die "hyprctl failed in the guest"
  printf '%s' "$json" | python3 -c '
import json, sys
mons = json.load(sys.stdin)
m = mons[0]
if len(mons) != 1 or m["scale"] != 1 or m["width"] < 1200:
    sys.exit("need one monitor at scale 1 and width >= 1200, got %s" % [(x["name"], x["width"], x["scale"]) for x in mons])
line = "monitor %s %dx%d @ %.3f Hz scale %s" % (m["name"], m["width"], m["height"], m["refreshRate"], m["scale"])
print(line)
open(sys.argv[1], "w").write(line + "\n")
' "$OUT/capture-info.txt" || die "monitor check failed"
}

# hypridle locks the session after 5 minutes and blanks the display after 10; a locked or blank screen
# makes every capture empty. Stop it for the run (restored on exit) and unlock if it already fired.
IDLE_STOPPED=0
stop_idle() {
  if g "pgrep -x hypridle >/dev/null"; then
    IDLE_STOPPED=1
    g "pkill -x hypridle || true"
  fi
  g "pkill -USR1 hyprlock || true; hyprctl dispatch 'hl.dsp.dpms({ action = \"enable\" })' >/dev/null || true"
}

LIVE_RUNNING=0
restore_live() {
  g "kill \$(cat $GD/proc.pid 2>/dev/null) 2>/dev/null || true" >/dev/null 2>&1 || true
  if [ "$IDLE_STOPPED" -eq 1 ]; then
    g "pgrep -x hypridle >/dev/null || PIDFILE=/dev/null $GD/run-with-env.sh /tmp/hypridle.log -- hypridle" >/dev/null 2>&1 || true
  fi
  if [ "$LIVE_RUNNING" -eq 1 ]; then
    g "pgrep -fx 'qs -c ii' >/dev/null || PIDFILE=/dev/null $GD/run-with-env.sh /tmp/qs-live.log -- qs -c ii" >/dev/null 2>&1 || true
    log "restarted live qs -c ii"
  fi
}

stop_proc() {
  g "p=\$(cat $GD/proc.pid 2>/dev/null || true); [ -n \"\$p\" ] && kill \$p 2>/dev/null; for i in 1 2 3 4 5 6 7 8 9 10; do kill -0 \$p 2>/dev/null || exit 0; sleep 0.3; done; kill -9 \$p 2>/dev/null; rm -f $GD/proc.pid; true" || true
}

# start_shell LOG [VAR=val ...] -- cmd...
start_shell() {
  local logf=$1; shift
  g "rm -f '$logf' $GD/proc.pid; $GD/run-with-env.sh '$logf' $*"
}

# Wait for the last NITINOL_GEOM line of a widget (default resources) in the guest log; prints "x y w h".
wait_geom() {
  local logf=$1 name=${2:-resources} line i
  for i in $(seq 1 60); do
    line=$(g "grep -ao 'NITINOL_GEOM $name .*' '$logf' 2>/dev/null | tail -1" || true)
    if [ -n "$line" ]; then
      sleep "$SETTLE"
      line=$(g "grep -ao 'NITINOL_GEOM $name .*' '$logf' | tail -1")
      awk '{printf "%d %d %d %d\n", $3 + 0.5, $4 + 0.5, $5 + 0.5, $6 + 0.5}' <<<"$line"
      return 0
    fi
    sleep 1
  done
  g "tail -20 '$logf'" >&2 || true
  die "no NITINOL_GEOM $name line within 60 s ($logf)"
}

grim_crop() { # x y w h hostfile
  g "grim -g '$1,$2 $3x$4' $GD/cap.png && cat $GD/cap.png" >"$5" || die "grim failed"
  [ -s "$5" ] || die "empty capture $5"
}

move_cursor() { g "hyprctl dispatch 'hl.dsp.cursor.move({ x = $1, y = $2 })' >/dev/null"; }

# popup_rect NAMESPACE: prints "x y w h" of the layer, inset 10 px to drop the shadow.
popup_rect() {
  g "hyprctl layers -j | jq -r --arg ns '$1' '[.[].levels[][] | select(.namespace==\$ns)] | first | if . == null then empty else \"\(.x+10) \(.y+10) \(.w-20) \(.h-20)\" end'"
}

# One capture attempt. Returns non-zero when the widget capture does not show three discs.
capture_once() { # shell fixture n logfile popup_ns
  local shell=$1 fx=$2 n=$3 logf=$4 ns=$5 x y w h rect fxenv
  move_cursor 640 600
  stop_proc
  fxenv=$(<"$SCRIPT_DIR/fixture/resources/$fx.fixture")
  [[ $fxenv =~ ^NITINOL_FIXTURE_RESOURCES=[0-9.,]+$ ]] || die "bad fixture file for $fx"
  if [ "$shell" = qs ]; then
    start_shell "$logf" "$fxenv" -- qs -p "$QS_COPY"
  else
    start_shell "$logf" "$fxenv" "XDG_CONFIG_HOME=$GD/xdg-config" "XDG_STATE_HOME=$GD/xdg-state" \
      "XDG_CACHE_HOME=$GD/xdg-cache" NITINOL_GOLDEN_GEOM=1 \
      "NITINOL_II_COLORS_JSON=$GUEST_HOME/.local/state/quickshell/user/generated/colors.json" -- "$BUILD/nitinol"
  fi
  # wait_geom dies inside a command substitution: the exit must be checked here, not in a process substitution.
  geom=$(wait_geom "$logf") || die "$shell $fx #$n: no widget geometry"
  read -r x y w h <<<"$geom"
  log "$shell $fx #$n: widget rect $x,$y ${w}x$h"
  if [ "$shell" = qs ] && [ -n "${PALETTE_BEFORE:-}" ]; then
    check_palette "$PALETTE_BEFORE"
    PALETTE_BEFORE=
  fi
  mkdir -p "$OUT/$shell"
  echo "$x $y $w $h" >"$OUT/$shell/$fx-$n.geom"
  grim_crop "$x" "$y" "$w" "$h" "$OUT/$shell/$fx-$n.png"
  "$SCRIPT_DIR/golden-diff.sh" --check-discs "$OUT/$shell/$fx-$n.png" || { stop_proc; return 1; }
  if [ "$POPUP" -eq 1 ]; then
    rm -f "$OUT/$shell/$fx-popup-$n.png"
    move_cursor $((x + w / 2)) $((y + h / 2))
    sleep 1.5
    rect=$(popup_rect "$ns" || true)
    if [ -n "$rect" ]; then
      read -r x y w h <<<"$rect"
      grim_crop "$x" "$y" "$w" "$h" "$OUT/$shell/$fx-popup-$n.png"
      log "$shell $fx #$n: popup captured ($ns)"
    else
      log "$shell $fx #$n: no popup layer '$ns' after hover (non-gating)"
    fi
    move_cursor 640 600
  fi
  stop_proc
}

capture_fixture() { # shell fixture logfile popup_ns
  local n attempt
  for n in $(seq 1 "$REPEATS"); do
    for attempt in 1 2 3; do
      capture_once "$1" "$2" "$n" "$3" "$4" && continue 2
      log "$1 $2 #$n: capture did not show three discs, retrying ($attempt/3)"
    done
    die "$1 $2 #$n: no valid capture after 3 attempts"
  done
}

build_qs_copy() { # [patch names...] (default: fixture + geometry)
  local patches=${*:-golden-resources-fixture golden-resources-geometry} p
  for p in $patches; do
    put "$GD/$p.patch" <"$SCRIPT_DIR/legacy-patches/$p.patch"
  done
  g "set -e; rm -rf $QS_COPY; cp -a ~/.config/quickshell/ii $QS_COPY
     for p in $patches; do
       patch -d $QS_COPY -p1 --forward --fuzz=0 --batch --dry-run --quiet < $GD/\$p.patch >/dev/null
       patch -d $QS_COPY -p1 --forward --fuzz=0 --batch --quiet --no-backup-if-mismatch < $GD/\$p.patch >/dev/null
     done" || die "patches do not apply to the guest's ii config"
}

pixel() { g "grim -g '4,20 1x1' -t ppm - | tail -c 3 | od -An -tu1 | tr -s ' '"; }

# The patched copy must resolve the same palette as the live shell (same state dir).
check_palette() {
  local live=$1 now
  now=$(pixel)
  python3 - "$live" "$now" <<'PY' || die "patched qs bar background differs from the live bar; fix the launch, not the thresholds"
import sys
a, b = ([int(v) for v in s.split()] for s in sys.argv[1:3])
sys.exit(0 if max(abs(x - y) for x, y in zip(a, b)) <= 2 else 1)
PY
  log "palette check ok (live$live, patched$now)"
}

capture_qs() {
  build_qs_copy
  PALETTE_BEFORE=$(pixel)
  stop_proc
  g "pkill -fx 'qs -c ii' || true; sleep 1"
  for fx in $FIXTURES; do
    capture_fixture qs "$fx" /tmp/nitinol-golden-qs.log quickshell:popup
  done
}

capture_nitinol() {
  g "test -x '$BUILD/nitinol'" || die "nitinol binary not found in the guest: $BUILD/nitinol"
  g "rm -rf $GD/xdg-config $GD/xdg-state $GD/xdg-cache; mkdir -p $GD/xdg-config/nitinol $GD/xdg-state $GD/xdg-cache
     printf '[bar.default]\nenabled = false\n\n[ii.bar]\nenabled = true\n' > $GD/xdg-config/nitinol/config.toml"
  g "pkill -fx 'qs -c ii' || true; sleep 1"
  for fx in $FIXTURES; do
    capture_fixture nitinol "$fx" /tmp/nitinol-golden-nitinol.log quickshell:popup
  done
}

# Whole-surface capture of the bar layer ("quickshell:bar", the namespace both shells use). Found through
# hyprctl layers, so it needs no per-widget geometry hook. The qs half uses the live `qs -c ii`; the nitinol
# half stops it first (both bars would match the namespace) and restarts it in restore_live.
surface_rect() { # namespace -> "x y w h" or nothing
  g "hyprctl layers -j | jq -r --arg ns '$1' '[.[].levels[][] | select(.namespace==\$ns)] | first | if . == null then empty else \"\(.x) \(.y) \(.w) \(.h)\" end'"
}

capture_bar_once() { # shell n logfile
  local shell=$1 n=$2 logf=$3 i rect x y w h
  if [ "$shell" = qs ]; then
    g "pgrep -fx 'qs -c ii' >/dev/null" || die "live qs -c ii is not running"
  else
    g "rm -rf $GD/xdg-config $GD/xdg-state $GD/xdg-cache; mkdir -p $GD/xdg-config/nitinol $GD/xdg-state $GD/xdg-cache
       printf '[bar.default]\nenabled = false\n\n[ii.bar]\nenabled = true\n' > $GD/xdg-config/nitinol/config.toml"
    g "pkill -fx 'qs -c ii' || true; sleep 1"
    stop_proc
    start_shell "$logf" "XDG_CONFIG_HOME=$GD/xdg-config" "XDG_STATE_HOME=$GD/xdg-state" \
      "XDG_CACHE_HOME=$GD/xdg-cache" NITINOL_GOLDEN_GEOM=1 \
      "NITINOL_II_COLORS_JSON=$GUEST_HOME/.local/state/quickshell/user/generated/colors.json" -- "$BUILD/nitinol"
  fi
  move_cursor 640 600
  for i in $(seq 1 60); do
    rect=$(surface_rect quickshell:bar || true)
    [ -n "$rect" ] && break
    sleep 1
  done
  [ -n "$rect" ] || die "$shell: no quickshell:bar layer within 60 s"
  sleep "$SETTLE"
  read -r x y w h <<<"$(surface_rect quickshell:bar)"
  log "$shell bar #$n: layer $x,$y ${w}x$h"
  mkdir -p "$OUT/$shell"
  echo "$x $y $w $h" >"$OUT/$shell/bar-$n.geom"
  grim_crop "$x" "$y" "$w" "$h" "$OUT/$shell/bar-$n.png"
  [ "$shell" = nitinol ] && stop_proc
  return 0
}

# One bar widget by its NITINOL_GEOM rect, live data. qs runs the copy with only golden-resources-geometry
# (no fixture); nitinol runs as for the bar surface. The crop is the widget's rect in output coordinates.
capture_widget_once() { # shell n logfile
  local shell=$1 n=$2 logf=$3 geom x y w h
  move_cursor 640 600
  stop_proc
  if [ "$shell" = qs ]; then
    start_shell "$logf" -- qs -p "$QS_COPY"
  else
    start_shell "$logf" "XDG_CONFIG_HOME=$GD/xdg-config" "XDG_STATE_HOME=$GD/xdg-state" \
      "XDG_CACHE_HOME=$GD/xdg-cache" NITINOL_GOLDEN_GEOM=1 \
      "NITINOL_II_COLORS_JSON=$GUEST_HOME/.local/state/quickshell/user/generated/colors.json" -- "$BUILD/nitinol"
  fi
  geom=$(wait_geom "$logf" "$WIDGET") || die "$shell $WIDGET #$n: no widget geometry"
  read -r x y w h <<<"$geom"
  [ "$w" -gt 0 ] && [ "$h" -gt 0 ] || die "$shell $WIDGET #$n: empty rect $x,$y ${w}x$h"
  log "$shell $WIDGET #$n: widget rect $x,$y ${w}x$h"
  mkdir -p "$OUT/$shell"
  echo "$x $y $w $h" >"$OUT/$shell/$WIDGET-$n.geom"
  grim_crop "$x" "$y" "$w" "$h" "$OUT/$shell/$WIDGET-$n.png"
  stop_proc
}

capture_widget() {
  local shell n
  for shell in $(case $SHELLS in both) echo qs nitinol ;; *) echo "$SHELLS" ;; esac); do
    if [ "$shell" = qs ]; then
      build_qs_copy golden-resources-geometry
    else
      g "rm -rf $GD/xdg-config $GD/xdg-state $GD/xdg-cache; mkdir -p $GD/xdg-config/nitinol $GD/xdg-state $GD/xdg-cache
         printf '[bar.default]\nenabled = false\n\n[ii.bar]\nenabled = true\n' > $GD/xdg-config/nitinol/config.toml"
    fi
    g "pkill -fx 'qs -c ii' || true; sleep 1"
    for n in $(seq 1 "$REPEATS"); do
      capture_widget_once "$shell" "$n" "/tmp/nitinol-golden-widget-$shell.log"
    done
  done
}

capture_bar() {
  local shell n
  for shell in $(case $SHELLS in both) echo qs nitinol ;; *) echo "$SHELLS" ;; esac); do
    for n in $(seq 1 "$REPEATS"); do
      capture_bar_once "$shell" "$n" "/tmp/nitinol-golden-bar-$shell.log"
    done
  done
}

main() {
  mkdir -p "$OUT"
  [[ "$("$VM" status 2>/dev/null)" == *"State:"*running* ]] || die "VM is not running (tools/vm.sh up)"
  stage_guest
  check_monitor
  GUEST_HOME=$(g 'printf %s "$HOME"') || die "cannot read the guest home directory"
  g "test -r '$GUEST_HOME/.local/state/quickshell/user/generated/colors.json'" || die "guest colors.json missing"
  # Preserve the live shell's environment so captures run exactly as the session does.
  if g "pgrep -fx 'qs -c ii' >/dev/null"; then
    LIVE_RUNNING=1
    g "rm -f $GD/live.environ; cp /proc/\$(pgrep -fx 'qs -c ii' | head -1)/environ $GD/live.environ"
  fi
  g "test -s $GD/live.environ" || die "no live qs -c ii to copy the session environment from; start it first"
  trap restore_live EXIT
  stop_idle
  if [ "$SURFACE" = bar ]; then
    capture_bar
  elif [ "$SURFACE" = widget ]; then
    capture_widget
  else
    case $SHELLS in
      qs) capture_qs ;;
      nitinol) capture_nitinol ;;
      both) capture_qs; capture_nitinol ;;
    esac
  fi
  log "done: $OUT"
}
main
