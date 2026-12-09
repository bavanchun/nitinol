#!/usr/bin/env bash
# deploy.sh: install a release build under a per-version prefix and switch a `current` symlink.
#
# Usage:
#   tools/deploy.sh deploy     build release, install, switch `current`
#   tools/deploy.sh rollback   swap `current` with `previous`
#   tools/deploy.sh status     show current, previous and installed versions
#
# Layout (DEPLOY_ROOT defaults to ~/.local/opt/nitinol; nothing here needs root):
#   <root>/<version>/bin/nitinol, bin/nitinol-launch, libexec/nitinol/nitinol-pam-helper, share/...
#   <root>/current  -> <version>      <root>/previous -> <older version>
#
# Each version is configured with its own prefix, so the PAM helper path compiled into the shell
# (<prefix>/libexec/nitinol/nitinol-pam-helper) always points inside the same version directory and
# a rollback restores a matching shell/helper pair.
#
# The systemd user unit is generated into UNIT_DIR (default $XDG_CONFIG_HOME/systemd/user) and runs
# <root>/current/bin/nitinol. This script never reloads, enables or starts it.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
DEPLOY_ROOT="${DEPLOY_ROOT:-${HOME:?HOME is not set}/.local/opt/nitinol}"
UNIT_DIR="${UNIT_DIR:-${XDG_CONFIG_HOME:-${HOME:?HOME is not set}/.config}/systemd/user}"
MODE=release

die() { echo "deploy: error: $*" >&2; exit 1; }
log() { echo "deploy: $*" >&2; }

# Atomically (re)point <root>/<link> at <target> (a directory name inside the root).
switch_link() {
  local link="$1" target="$2"
  ln -sfn "$target" "$DEPLOY_ROOT/.$link.tmp"
  mv -T "$DEPLOY_ROOT/.$link.tmp" "$DEPLOY_ROOT/$link"
}

link_target() {
  local t
  t="$(readlink "$DEPLOY_ROOT/$1" 2>/dev/null || true)"
  [[ -n "$t" ]] || return 1
  basename "$t"
}

version_name() {
  local v
  v="$(git -C "$REPO_ROOT" describe --tags --always 2>/dev/null)" || v="$(cat "$REPO_ROOT/VERSION")"
  if [[ -n "$(git -C "$REPO_ROOT" status --porcelain --untracked-files=no 2>/dev/null)" ]]; then
    v+="-dirty-$(date +%Y%m%d%H%M%S)"
  fi
  # The name becomes a directory and is baked into the install prefix.
  [[ "$v" =~ ^[A-Za-z0-9._+-]+$ ]] || die "unusable version name '$v'"
  printf '%s' "$v"
}

install_unit() {
  mkdir -p "$UNIT_DIR"
  sed "s|@NITINOL_EXECUTABLE@|$DEPLOY_ROOT/current/bin/nitinol|" "$REPO_ROOT/assets/nitinol.service.in" \
    >"$UNIT_DIR/nitinol.service.tmp"
  mv -f "$UNIT_DIR/nitinol.service.tmp" "$UNIT_DIR/nitinol.service"
  log "unit written to $UNIT_DIR/nitinol.service (not reloaded, enabled or started)"
}

cmd_deploy() {
  cd "$REPO_ROOT"
  [[ "$DEPLOY_ROOT" = /* ]] || die "DEPLOY_ROOT must be absolute"
  local version prefix
  version="$(version_name)"
  prefix="$DEPLOY_ROOT/$version"
  mkdir -p "$DEPLOY_ROOT"

  just configure "$MODE" "$prefix"
  just build "$MODE"

  # Replace only this version's directory; `current` keeps pointing at the old tree until the
  # install is complete and verified.
  local old
  old="$(link_target current || true)"
  if [[ "$old" == "$version" ]]; then
    die "$version is the active version; commit or change something first (or roll back and redeploy)"
  fi
  rm -rf "$prefix"
  meson install --no-rebuild -C "build-$MODE" >/dev/null
  install -Dm755 "$SCRIPT_DIR/nitinol-launch.sh" "$prefix/bin/nitinol-launch"
  [[ -x "$prefix/bin/nitinol" ]] || die "install did not produce $prefix/bin/nitinol"
  [[ -x "$prefix/libexec/nitinol/nitinol-pam-helper" ]] || die "install did not produce the PAM helper under $prefix/libexec"

  if [[ -n "$old" ]]; then
    switch_link previous "$old"
  fi
  switch_link current "$version"
  install_unit
  log "current -> $version${old:+ (previous -> $old)}"
}

cmd_rollback() {
  local cur prev
  cur="$(link_target current || true)"
  prev="$(link_target previous || true)"
  [[ -n "$prev" ]] || die "no previous version recorded in $DEPLOY_ROOT"
  [[ -x "$DEPLOY_ROOT/$prev/bin/nitinol" ]] || die "previous version $prev is missing or incomplete"
  switch_link current "$prev"
  if [[ -n "$cur" ]]; then
    switch_link previous "$cur"
  fi
  log "current -> $prev (previous -> ${cur:-none}); apply with: systemctl --user restart nitinol.service"
}

cmd_status() {
  echo "root:     $DEPLOY_ROOT"
  echo "current:  $(link_target current || echo none)"
  echo "previous: $(link_target previous || echo none)"
  echo "installed:"
  local d
  for d in "$DEPLOY_ROOT"/*/; do
    if [[ -d "$d" && ! -L "${d%/}" ]]; then
      echo "  $(basename "$d")"
    fi
  done
  return 0
}

case "${1:-}" in
  deploy) cmd_deploy ;;
  rollback) cmd_rollback ;;
  status) cmd_status ;;
  *) die "usage: tools/deploy.sh deploy|rollback|status" ;;
esac
