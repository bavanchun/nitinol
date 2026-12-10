# shellcheck shell=bash
# vm-guest-lib.sh: helpers shared by the VM test scripts (tools/unlock-test.sh, tools/net-audit.sh). Source it; do
# not run it. Host side; every guest action goes through tools/vm.sh.
#
# The caller sets GD (a guest scratch dir) and BUILD_DIR (the host path of the build tree) before calling
# guest_setup, and installs `trap guest_cleanup EXIT`.
#
# Why a bind mount: a non-installed build only uses its adjacent nitinol-pam-helper when the executable runs from
# the build directory it was configured in (compiled-in path, see docs/BASELINE.md), and it finds its assets
# next to the checkout. The guest sees the checkout at /mnt/nitinol (a worktree under it), so the checkout is
# bind-mounted read-only onto the host's absolute path inside the guest and unmounted on exit.

VM="$SCRIPT_DIR/vm.sh"

die() { echo "$(basename "$0"): $*" >&2; exit 2; }
log() { echo "$(basename "$0"): $*"; }

# Run a command in the guest with the live Wayland/D-Bus session environment.
g() {
  "$VM" ssh "export XDG_RUNTIME_DIR=/run/user/\$(id -u)
    export WAYLAND_DISPLAY=\$(basename \"\$(ls \$XDG_RUNTIME_DIR/wayland-* | grep -v lock | head -1)\")
    export HYPRLAND_INSTANCE_SIGNATURE=\$(ls \$XDG_RUNTIME_DIR/hypr | head -1)
    export DBUS_SESSION_BUS_ADDRESS=unix:path=\$XDG_RUNTIME_DIR/bus
    $1"
}

# Environment that isolates a nitinol run from the guest's real state.
nitinol_env() { echo "NITINOL_CONFIG_HOME=$GD/config XDG_STATE_HOME=$GD/state XDG_CACHE_HOME=$GD/cache"; }
nitinol_msg() { g "$(nitinol_env) $REPO_ROOT/$BUILD_REL/nitinol msg $*"; }

GUEST_IDLE_STOPPED=0 GUEST_MOUNTED=0 GUEST_CREATED=""

# guest_setup: check the VM and the build, stop hypridle, bind-mount the checkout, create $GD.
guest_setup() {
  [ -x "$BUILD_DIR/nitinol" ] && [ -x "$BUILD_DIR/nitinol-pam-helper" ] \
    || die "no nitinol and nitinol-pam-helper in $BUILD_DIR (just build debug)"
  [[ "$("$VM" status 2>/dev/null)" == *"State:"*running* ]] || die "VM is not running (tools/vm.sh up)"
  local main_root
  main_root="$(cd "$(git -C "$REPO_ROOT" rev-parse --git-common-dir)/.." && pwd)"
  GUEST_CHECKOUT=/mnt/nitinol${REPO_ROOT#"$main_root"}
  BUILD_REL=${BUILD_DIR#"$REPO_ROOT"/}
  [ "$BUILD_REL" != "$BUILD_DIR" ] || die "--build-dir must be inside the checkout"

  g "rm -rf $GD; mkdir -p $GD/config $GD/state $GD/cache" || die "cannot reach the guest"
  # hypridle locks the session after 5 minutes and blanks the display after 10.
  if g "pgrep -x hypridle >/dev/null"; then GUEST_IDLE_STOPPED=1; g "pkill -x hypridle"; fi
  # Unlock a hyprlock that already fired and wake a display that hypridle already blanked.
  g "pkill -USR1 hyprlock || true; hyprctl dispatch 'hl.dsp.dpms({ action = \"enable\" })' >/dev/null"
  # The first missing ancestor of the checkout path, so cleanup removes exactly what it created.
  GUEST_CREATED=$(g "d='$REPO_ROOT'; m=''; while [ ! -e \"\$d\" ]; do m=\$d; d=\$(dirname \"\$d\"); done; echo \"\$m\"")
  g "sudo mkdir -p '$REPO_ROOT' && sudo mount --bind -o ro '$GUEST_CHECKOUT' '$REPO_ROOT'" || die "bind mount failed"
  GUEST_MOUNTED=1
  g "test -x '$REPO_ROOT/$BUILD_REL/nitinol'" || die "the build is not visible in the guest at $GUEST_CHECKOUT/$BUILD_REL"
}

# guest_start_nitinol [VAR=val ...]: start nitinol detached with the isolated environment and a debug log.
guest_start_nitinol() {
  g "$(nitinol_env) NITINOL_LOG_LEVEL=debug $* setsid -f '$REPO_ROOT/$BUILD_REL/nitinol' >$GD/nitinol.log 2>&1 </dev/null"
}

# guest_wait_ipc: wait up to 30 s for `nitinol msg status` to answer.
guest_wait_ipc() {
  local _
  for _ in $(seq 1 30); do
    nitinol_msg status >/dev/null 2>&1 && return 0
    sleep 1
  done
  return 1
}

# guest_cleanup: stop what the scripts started and undo the mount, directories and hypridle stop.
guest_cleanup() {
  set +e
  # The [x] in each pattern keeps pkill from matching the shell that runs it.
  g "sudo pkill -f '[s]trace .*$GD'; pkill -f '$REPO_ROOT/$BUILD_REL/[n]itinol'; sleep 1" >/dev/null 2>&1
  g "pkill -USR1 hyprlock" >/dev/null 2>&1
  if [ "$GUEST_MOUNTED" -eq 1 ]; then
    if g "sudo umount '$REPO_ROOT'" >/dev/null 2>&1; then
      GUEST_MOUNTED=0
    else
      log "warning: could not unmount $REPO_ROOT in the guest"
    fi
  fi
  if [ "$GUEST_MOUNTED" -eq 0 ] && [ -n "$GUEST_CREATED" ]; then
    # Remove only the directories this run created, deepest first.
    g "d='$REPO_ROOT'; while [ \"\$d\" != '$GUEST_CREATED' ]; do sudo rmdir \"\$d\"; d=\$(dirname \"\$d\"); done; sudo rmdir '$GUEST_CREATED'" >/dev/null 2>&1
  fi
  if [ "$GUEST_IDLE_STOPPED" -eq 1 ]; then
    g "pgrep -x hypridle >/dev/null || setsid -f hypridle >/tmp/hypridle.log 2>&1 </dev/null" >/dev/null 2>&1
  fi
  g "rm -rf $GD" >/dev/null 2>&1
}

FAILS=0
# check DESCRIPTION "shell expression": passes when the expression succeeds.
check() {
  if eval "$2"; then echo "PASS  $1"; else echo "FAIL  $1"; FAILS=$((FAILS + 1)); fi
}
