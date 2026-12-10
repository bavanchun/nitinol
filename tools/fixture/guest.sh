#!/usr/bin/env bash
# guest.sh: runs inside the VM guest (staged by tools/fixture/apply.sh). up|down|status.
# State lives in /tmp/nitinol-fixture; the live ~/.config files are only changed key by key and restored by `down`.
set -euo pipefail

FX=/tmp/nitinol-fixture
II=$HOME/.config/quickshell/ii
CFG=$HOME/.config/illogical-impulse/config.json
II_COPY=$FX/ii
GENERATED=$HOME/.local/state/quickshell/user/generated
WALLPAPER=$HOME/.local/share/nitinol-fixture/wallpaper.png
WALLPAPER_SHA=7ca63d4f4f1fcc5a5ad842ceb826b461707c7dbcc8bc189cafd52e7589ec2ab2
UNIT_UPOWER=nitinol-fixture-upower
UNIT_MPRIS=nitinol-fixture-mpris
DBUS_POLICY=/usr/share/dbus-1/system.d/nitinol-fixture.conf

# (class, title, workspace) of the fake windows. Each runs `sleep infinity` in kitty so the title never changes.
WINDOWS=(
  "fixture-terminal|Fixture Terminal|1"
  "fixture-editor|Fixture Editor|2"
  "fixture-notes|Fixture Notes|2"
  "fixture-browser|Fixture Browser|3"
)

die() { echo "fixture: $*" >&2; exit 1; }
log() { echo "fixture: $*"; }

export XDG_RUNTIME_DIR=/run/user/$(id -u)
WAYLAND_DISPLAY=$(basename "$(ls "$XDG_RUNTIME_DIR"/wayland-* 2>/dev/null | grep -v lock | head -1)")
HYPRLAND_INSTANCE_SIGNATURE=$(ls "$XDG_RUNTIME_DIR/hypr" 2>/dev/null | head -1)
export WAYLAND_DISPLAY HYPRLAND_INSTANCE_SIGNATURE
export DBUS_SESSION_BUS_ADDRESS=unix:path=$XDG_RUNTIME_DIR/bus
[ -n "$HYPRLAND_INSTANCE_SIGNATURE" ] || die "no Hyprland instance in the guest"

# Load the live shell's environment (ILLOGICAL_IMPULSE_VIRTUAL_ENV and friends, which switchwall.sh needs) into
# LIVE_ENV; a half-applied state may not have saved it yet, so fall back to the current environment.
load_live_env() {
  local kv
  LIVE_ENV=()
  if [ -s "$FX/live.environ" ]; then
    while IFS= read -r -d '' kv; do LIVE_ENV+=("$kv"); done <"$FX/live.environ"
  else
    while IFS= read -r -d '' kv; do LIVE_ENV+=("$kv"); done < <(env -0)
  fi
}

# Detached run in the live shell's environment: run_in_env PIDFILE LOG [VAR=val...] -- cmd...
run_in_env() {
  local pidfile=$1 log=$2; shift 2
  load_live_env
  local envs=("${LIVE_ENV[@]}")
  while [ "$1" != -- ]; do envs+=("$1"); shift; done
  shift
  setsid -f bash -c 'echo $$ >"$0"; exec env -i "$@"' "$pidfile" "${envs[@]}" "$@" >"$log" 2>&1 </dev/null
}

# Wallpaper script run synchronously in the live shell's environment.
switchwall() {
  load_live_env
  env -i "${LIVE_ENV[@]}" "$II/scripts/colors/switchwall.sh" "$@"
}

stop_pidfile() {
  local f=$1 p i
  [ -f "$f" ] || return 0
  p=$(<"$f")
  kill "$p" 2>/dev/null || true
  for i in $(seq 1 20); do kill -0 "$p" 2>/dev/null || break; sleep 0.3; done
  kill -9 "$p" 2>/dev/null || true
  rm -f "$f"
}

# jq_set JSON_PATH_FILTER VALUE_JSON: set a key in the live config atomically.
cfg_get() { jq -c "$1" "$CFG"; }
cfg_set() { jq --argjson v "$2" "$1 = \$v" "$CFG" >"$CFG.tmp" && mv "$CFG.tmp" "$CFG"; }

up_idle() {
  if pgrep -x hypridle >/dev/null; then
    echo 1 >"$FX/hypridle.was-running"
    pkill -x hypridle || true
  fi
  pkill -USR1 hyprlock 2>/dev/null || true
  hyprctl dispatch 'hl.dsp.dpms({ action = "enable" })' >/dev/null || true
}

up_wallpaper() {
  [ "$(sha256sum "$FX/wallpaper.png" | cut -d' ' -f1)" = "$WALLPAPER_SHA" ] || die "wallpaper copy does not match the end-4 default"
  mkdir -p "$(dirname "$WALLPAPER")"
  cp "$FX/wallpaper.png" "$WALLPAPER"
  cfg_get '.background.wallpaperPath' >"$FX/wallpaper.was"
  # The way end-4 applies a wallpaper: switchwall.sh stores the path in config.json and regenerates the palette.
  switchwall --image "$WALLPAPER" >"$FX/switchwall.log" 2>&1 \
    || { tail -5 "$FX/switchwall.log" >&2; die "switchwall.sh failed"; }
  [ "$(cfg_get '.background.wallpaperPath')" = "\"$WALLPAPER\"" ] || die "wallpaperPath was not updated"
  # switchwall.sh exits 0 even when palette generation fails; the template placeholders then stay unexpanded.
  jq -e . "$GENERATED/colors.json" >/dev/null || die "generated colors.json is invalid"
  # The terminal theme is written by a background job of switchwall.sh; wait for it to finish.
  local i
  for i in $(seq 1 40); do
    grep -q '^color15 ' "$GENERATED/terminal/kitty-theme.conf" && ! grep -q '\$' "$GENERATED/terminal/kitty-theme.conf" && break
    sleep 0.5
  done
  [ "$i" -lt 40 ] || die "palette generation failed (see $FX/switchwall.log)"
  log "wallpaper applied (sha256 ${WALLPAPER_SHA:0:12})"
}

up_windows() {
  local spec class title ws n=0
  for spec in "${WINDOWS[@]}"; do
    IFS='|' read -r class title ws <<<"$spec"
    hyprctl dispatch "hl.dsp.exec_cmd(\"kitty --class $class --title '$title' -o confirm_os_window_close=0 sleep infinity\", { workspace = \"$ws silent\" })" >/dev/null
    n=$((n + 1))
  done
  local i got
  for i in $(seq 1 40); do
    got=$(hyprctl clients -j | jq '[.[] | select(.class | startswith("fixture-"))] | length')
    [ "$got" -ge "$n" ] && break
    sleep 0.5
  done
  [ "$got" -ge "$n" ] || die "only $got of $n fixture windows appeared"
  # Remember the pids so `down` closes exactly these.
  hyprctl clients -j | jq -r '.[] | select(.class | startswith("fixture-")) | .pid' >"$FX/windows.pids"
  hyprctl dispatch 'hl.dsp.focus({ workspace = "1" })' >/dev/null
  log "$n fixture windows on workspaces 1 to 3, workspace 1 focused"
}

up_battery() {
  # The stock UPower bus policy rejects the mock's configuration interface; allow root to call it.
  sudo tee "$DBUS_POLICY" >/dev/null <<'POLICY'
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-BUS Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <policy user="root">
    <allow send_destination="org.freedesktop.UPower" send_interface="org.freedesktop.DBus.Mock"/>
  </policy>
</busconfig>
POLICY
  sudo systemctl reload dbus-broker.service
  sudo systemctl stop upower.service
  sudo systemd-run --quiet --unit="$UNIT_UPOWER" --collect python3 -m dbusmock --system -t upower
  local i
  for i in $(seq 1 30); do
    sudo busctl --system introspect org.freedesktop.UPower /org/freedesktop/UPower 2>/dev/null | grep -q SetupDisplayDevice && break
    sleep 0.5
  done
  [ "$i" -lt 30 ] || die "UPower mock did not appear on the system bus"
  # 73 % discharging, 3 h 20 min left.
  sudo busctl --system call org.freedesktop.UPower /org/freedesktop/UPower org.freedesktop.DBus.Mock \
    AddDischargingBattery ssdx mock_BAT0 "Fixture Battery" 73 12000 >/dev/null
  sudo busctl --system call org.freedesktop.UPower /org/freedesktop/UPower org.freedesktop.DBus.Mock \
    SetupDisplayDevice uuddddxxbsu 2 2 73 73 100 10 12000 0 true battery-good-symbolic 1 >/dev/null
  # Quickshell's UPower client treats a display device without PowerSupply as "not a laptop battery".
  sudo busctl --system call org.freedesktop.UPower /org/freedesktop/UPower/devices/DisplayDevice \
    org.freedesktop.DBus.Mock AddProperty ssv org.freedesktop.UPower.Device PowerSupply b true >/dev/null
  log "fake battery: 73 % discharging, 12000 s to empty"
}

up_mpris() {
  systemd-run --user --quiet --unit="$UNIT_MPRIS" --collect -E DBUS_SESSION_BUS_ADDRESS \
    python3 -m dbusmock -t "$FX/mpris-player.py"
  local i
  for i in $(seq 1 30); do
    busctl --user status org.mpris.MediaPlayer2.nitinol_fixture >/dev/null 2>&1 && break
    sleep 0.5
  done
  [ "$i" -lt 30 ] || die "MPRIS fixture did not appear on the session bus"
  log "fake media player: Fixture Song / Fixture Artist, playing"
}

# Weather and the other qs-side data need a patched qs: run it from a copy of the live ii config.
up_qs() {
  rm -rf "$II_COPY"
  cp -a "$II" "$II_COPY"
  patch -d "$II_COPY" -p1 --forward --fuzz=0 --batch --quiet --no-backup-if-mismatch <"$FX/weather.patch" \
    || die "weather patch does not apply to the guest's ii config"
  # end-4 reads these keys: show weather in the bar for a fixed city (no GPS lookup).
  cfg_get '.bar.weather' >"$FX/weather-config.was"
  cfg_set '.bar.weather' '{"enable":true,"enableGPS":false,"city":"Fixtureville","useUSCS":false,"fetchInterval":10}'
  pkill -fx 'qs -c ii' || true
  sleep 1
  run_in_env "$FX/qs.pid" "$FX/qs.log" "NITINOL_FIXTURE_WEATHER=$FX/weather.json" -- qs -p "$II_COPY"
  sleep 4
  kill -0 "$(<"$FX/qs.pid")" 2>/dev/null || { tail -5 "$FX/qs.log" >&2; die "patched qs exited"; }
  log "qs running from the patched copy (weather: $FX/weather.json)"
}

do_up() {
  [ ! -f "$FX/state" ] || die "fixture is already up; run down first"
  [ -f "$FX/guest.sh" ] || die "run through tools/fixture/apply.sh"
  local live_pid
  live_pid=$(pgrep -fx 'qs -c ii' | head -1 || true)
  [ -n "$live_pid" ] || die "no live qs -c ii to copy the session environment from; start it first"
  echo partial >"$FX/state"
  cp "/proc/$live_pid/environ" "$FX/live.environ"
  up_idle
  up_wallpaper
  up_battery
  up_mpris
  up_qs
  up_windows
  echo up >"$FX/state"
  log "up"
}

do_down() {
  # Best effort and idempotent: every step tolerates a half-applied state.
  stop_pidfile "$FX/qs.pid"
  if [ -f "$FX/weather-config.was" ]; then
    cfg_set '.bar.weather' "$(cat "$FX/weather-config.was")" || true
  fi
  if [ -f "$FX/windows.pids" ]; then
    while read -r p; do kill "$p" 2>/dev/null || true; done <"$FX/windows.pids"
  fi
  systemctl --user stop "$UNIT_MPRIS.service" 2>/dev/null || true
  sudo systemctl stop "$UNIT_UPOWER.service" 2>/dev/null || true
  if [ -e "$DBUS_POLICY" ]; then
    sudo rm -f "$DBUS_POLICY"
    sudo systemctl reload dbus-broker.service || true
  fi
  sudo systemctl start upower.service 2>/dev/null || true
  if [ -f "$FX/wallpaper.was" ]; then
    local was
    was=$(jq -r . "$FX/wallpaper.was")
    if [ -n "$was" ] && [ -f "$was" ] && [ "$was" != "$WALLPAPER" ]; then
      switchwall --image "$was" >/dev/null 2>&1 || true
    else
      cfg_set '.background.wallpaperPath' "$(cat "$FX/wallpaper.was")" || true
    fi
  fi
  rm -rf "$HOME/.local/share/nitinol-fixture"
  if [ -s "$FX/live.environ" ] && ! pgrep -fx 'qs -c ii' >/dev/null; then
    run_in_env /dev/null /tmp/qs-live.log -- qs -c ii
  fi
  if [ -f "$FX/hypridle.was-running" ] && ! pgrep -x hypridle >/dev/null; then
    run_in_env /dev/null /tmp/hypridle.log -- hypridle
  fi
  rm -rf "$FX"
  mkdir -p "$FX"
  log "down"
}

do_status() {
  echo "state: $(cat "$FX/state" 2>/dev/null || echo down)"
  echo "windows: $(hyprctl clients -j | jq -c '[.[] | select(.class | startswith("fixture-")) | .title]')"
  echo "upower mock: $(systemctl is-active "$UNIT_UPOWER.service" 2>/dev/null || true)"
  echo "mpris mock: $(systemctl --user is-active "$UNIT_MPRIS.service" 2>/dev/null || true)"
  echo "qs: $(pgrep -a qs | cut -d' ' -f2- | tr '\n' ';')"
  echo "hypridle: $(pgrep -x hypridle >/dev/null && echo running || echo stopped)"
  echo "wallpaper: $(cfg_get '.background.wallpaperPath')"
}

case ${1:-} in
  up) do_up ;;
  down) do_down ;;
  status) do_status ;;
  *) die "usage: guest.sh up|down|status" ;;
esac
