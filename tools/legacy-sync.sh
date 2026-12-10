#!/usr/bin/env bash
# legacy-sync.sh: build the stripped end-4 copy ("ii-legacy") that runs beside
# nitinol during the migration (plan step 0.11).
#
# Usage:
#   tools/legacy-sync.sh [options] <source-dir> <output-dir>
#   tools/legacy-sync.sh --check [--manifest F] <source-dir>
#   tools/legacy-sync.sh --self-test
#
# <source-dir> is an end-4 `ii` Quickshell config (read only). <output-dir>
# receives a copy in which:
#   (a) every panel marked `ported` in the manifest (src/ii/panels.tsv) loses its
#       PanelLoader line in panelFamilies/IllogicalImpulseFamily.qml (exact
#       component-name match). If the panel owns IpcHandler targets, the line is
#       pointed at a generated stub panelFamilies/NitinolStub<Name>.qml instead,
#       keeping the original extraCondition. The stub keeps every IpcHandler
#       target and function and forwards each call to
#       `nitinol msg <target> <function> [args...]` via Quickshell.execDetached
#       with an argv array (no shell). GlobalShortcuts are NOT kept: nitinol
#       registers them itself.
#   (b) every patch switched `on` in tools/legacy-patches/series.tsv, plus each
#       `--patch <name>`, is applied (unified diff, -p1, no fuzz).
#
# The result is built in a temporary directory first. The output directory is
# only touched when the result differs from it, so a repeated run is a no-op
# (Quickshell live-reloads on file changes). The tool refuses to write into the
# source, into a live `ii` config, or into a non-empty directory it did not
# create (marker file .nitinol-legacy-sync).
#
# Options:
#   --manifest <file>   panel manifest (default: src/ii/panels.tsv)
#   --series <file>     patch series (default: tools/legacy-patches/series.tsv);
#                       patch files are looked up next to it
#   --patch <name>      also apply this patch from the series (repeatable)
#   --check             verify manifest IPC/shortcut columns against the source
#   --self-test         run the self-test against reference/end4 in a temp dir
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
FAMILY_REL="panelFamilies/IllogicalImpulseFamily.qml"
MARKER=".nitinol-legacy-sync"
STUB_PREFIX="NitinolStub"
NITINOL_BIN="nitinol"

MANIFEST="$REPO_ROOT/src/ii/panels.tsv"
SERIES="$SCRIPT_DIR/legacy-patches/series.tsv"
EXTRA_PATCHES=()

die() { echo "legacy-sync: error: $*" >&2; exit 1; }
log() { echo "legacy-sync: $*" >&2; }

# ---------------------------------------------------------------------------
# QML scanner. Prints tab-separated records for one file:
#   ROOT <type>                          root object type
#   IPCT <target>                        an IpcHandler block
#   IPCF <target> <fn> <ret> <params>    one function of that handler
#   GS <name>                            a GlobalShortcut block
#   ERR <message>
# Braces inside strings and comments are ignored when tracking depth. Only
# direct children of IpcHandler/GlobalShortcut blocks are read.
qml_scan() {
  awk '
    function delta(line,   i, c, n, d) {
      d = 0; n = length(line)
      for (i = 1; i <= n; i++) {
        c = substr(line, i, 1)
        if (in_bc) { if (c == "*" && substr(line, i + 1, 1) == "/") { in_bc = 0; i++ } ; continue }
        if (in_str != "") { if (c == "\\") { i++; continue } ; if (c == in_str) in_str = ""; continue }
        if (c == "/" && substr(line, i + 1, 1) == "/") break
        if (c == "/" && substr(line, i + 1, 1) == "*") { in_bc = 1; i++; continue }
        if (c == "\"" || c == "\047" || c == "`") { in_str = c; continue }
        if (c == "{") d++
        else if (c == "}") d--
      }
      return d
    }
    function literal(line) {
      if (match(line, /"[^"]*"/)) return substr(line, RSTART + 1, RLENGTH - 2)
      printf "ERR\t%s:%d: non-literal value\n", FILENAME, FNR
      return ""
    }
    {
      line = $0
      if (!in_bc && in_str == "") {
        if (root == "" && depth == 0 && line ~ /^[ \t]*[A-Z][A-Za-z0-9_.]*[ \t]*\{/) {
          root = line; sub(/^[ \t]*/, "", root); sub(/[ \t]*\{.*$/, "", root)
          printf "ROOT\t%s\n", root
        }
        if (mode == "" && line ~ /^[ \t]*IpcHandler[ \t]*\{/) {
          mode = "ipc"; bdepth = depth; tgt = ""; nfn = 0
        } else if (mode == "" && line ~ /^[ \t]*GlobalShortcut[ \t]*\{/) {
          mode = "gs"; bdepth = depth; gname = ""
        } else if (mode == "ipc" && depth == bdepth + 1) {
          if (line ~ /^[ \t]*target[ \t]*:/) tgt = literal(line)
          else if (line ~ /^[ \t]*function[ \t]/) {
            f = line; sub(/^[ \t]*function[ \t]+/, "", f)
            fname = f; sub(/[ \t]*\(.*$/, "", fname)
            params = f; sub(/^[^(]*\(/, "", params); sub(/\).*$/, "", params)
            rest = f; sub(/^[^)]*\)/, "", rest)
            ret = "void"
            if (match(rest, /^[ \t]*:[ \t]*[A-Za-z_][A-Za-z0-9_<>]*/)) {
              ret = substr(rest, RSTART, RLENGTH); sub(/^[ \t]*:[ \t]*/, "", ret)
            }
            fn[++nfn] = fname "\t" ret "\t" params
          }
        } else if (mode == "gs" && depth == bdepth + 1 && line ~ /^[ \t]*name[ \t]*:/) {
          gname = literal(line)
        }
      }
      depth += delta(line)
      if (in_str != "`") in_str = ""
      if (mode != "" && depth <= bdepth) {
        if (mode == "ipc") {
          if (tgt == "") printf "ERR\t%s:%d: IpcHandler without literal target\n", FILENAME, FNR
          else {
            printf "IPCT\t%s\n", tgt
            for (k = 1; k <= nfn; k++) printf "IPCF\t%s\t%s\n", tgt, fn[k]
          }
        } else {
          if (gname == "") printf "ERR\t%s:%d: GlobalShortcut without literal name\n", FILENAME, FNR
          else printf "GS\t%s\n", gname
        }
        mode = ""
      }
    }
  ' "$1"
}

# Files that make up a panel: every .qml in its directory under modules/ii,
# plus the files of its root-type chain (e.g. Lock -> LockScreen).
panel_files() {
  local src="$1" name="$2" main dir type base found
  mapfile -t found < <(find "$src/modules/ii" -mindepth 2 -maxdepth 2 -type f -name "$name.qml")
  [ "${#found[@]}" -eq 1 ] || die "panel $name: expected one modules/ii/*/$name.qml in source, found ${#found[@]}"
  main="${found[0]}"
  dir="$(dirname "$main")"
  find "$dir" -type f -name '*.qml' | LC_ALL=C sort
  base="$main"
  for _ in 1 2 3 4; do
    type="$(qml_scan "$base" | awk -F'\t' '$1 == "ROOT" { print $2; exit }')"
    [ -n "$type" ] || break
    [[ "$type" =~ ^[A-Z][A-Za-z0-9_]*$ ]] || break
    mapfile -t found < <(find "$src" -path "$src/.git" -prune -o -type f -name "$type.qml" -print)
    [ "${#found[@]}" -le 1 ] || die "panel $name: root type $type is ambiguous (${#found[@]} files)"
    [ "${#found[@]}" -eq 1 ] || break   # Quickshell/Qt type, end of chain
    base="${found[0]}"
    [[ "$base" == "$dir"/* ]] || echo "$base"
  done
}

panel_records() {
  local f out files
  files="$(panel_files "$1" "$2")"
  while IFS= read -r f; do
    out="$(qml_scan "$f")"
    if grep -q '^ERR' <<<"$out"; then
      grep '^ERR' <<<"$out" | sed 's/^ERR\t/legacy-sync: error: /' >&2
      exit 1
    fi
    [ -z "$out" ] || printf '%s\n' "$out"
  done <<<"$files"
}

# Sorted, comma-joined list or "-".
join_set() { local s; s="$(LC_ALL=C sort -u | paste -sd, -)"; echo "${s:--}"; }
norm_set() { if [ "$1" = "-" ]; then echo "-"; else tr ',' '\n' <<<"$1" | join_set; fi; }

# ---------------------------------------------------------------------------
# Manifest: fills PANEL_NAMES, PANEL_STATUS[name], PANEL_IPC[name], PANEL_GS[name]
declare -a PANEL_NAMES=()
declare -A PANEL_STATUS=() PANEL_IPC=() PANEL_GS=()
read_manifest() {
  local file="$1" name status ipc gs ns rest n=0
  [ -f "$file" ] || die "manifest not found: $file"
  while IFS=$'\t' read -r name status ipc gs ns rest || [ -n "$name" ]; do
    n=$((n + 1))
    [[ -z "$name" || "$name" == \#* ]] && continue
    [[ "$name" =~ ^[A-Z][A-Za-z0-9_]*$ ]] || die "$file:$n: bad panel name '$name'"
    [[ "$status" == legacy || "$status" == ported ]] || die "$file:$n: status must be legacy or ported, got '$status'"
    [ -n "$ipc" ] && [ -n "$gs" ] && [ -n "$ns" ] || die "$file:$n: expected at least 5 tab-separated columns"
    [ -z "${PANEL_STATUS[$name]:-}" ] || die "$file:$n: duplicate panel $name"
    PANEL_NAMES+=("$name")
    PANEL_STATUS[$name]="$status"
    PANEL_IPC[$name]="$(norm_set "$ipc")"
    PANEL_GS[$name]="$(norm_set "$gs")"
  done <"$file"
  [ "${#PANEL_NAMES[@]}" -gt 0 ] || die "manifest $file has no panels"
}

# Components loaded by the family file, in order.
family_components() {
  sed -nE 's/^[[:space:]]*PanelLoader[[:space:]]*\{.*component:[[:space:]]*([A-Za-z0-9_]+)[[:space:]]*\{[[:space:]]*\}[[:space:]]*\}[[:space:]]*$/\1/p' "$1/$FAMILY_REL"
}

check_manifest() {
  local src="$1" name recs ipc gs bad=0
  local -A seen=()
  while IFS= read -r name; do
    seen[$name]=1
    [ -n "${PANEL_STATUS[$name]:-}" ] || { log "family loads $name, which is missing from the manifest"; bad=1; }
  done < <(family_components "$src")
  for name in "${PANEL_NAMES[@]}"; do
    [ -n "${seen[$name]:-}" ] || { log "manifest lists $name, which the family file does not load"; bad=1; continue; }
    recs="$(panel_records "$src" "$name")"
    ipc="$(awk -F'\t' '$1 == "IPCT" { print $2 }' <<<"$recs" | join_set)"
    gs="$(awk -F'\t' '$1 == "GS" { print $2 }' <<<"$recs" | join_set)"
    [ "$ipc" = "${PANEL_IPC[$name]}" ] || { log "$name: manifest ipc '${PANEL_IPC[$name]}', source has '$ipc'"; bad=1; }
    [ "$gs" = "${PANEL_GS[$name]}" ] || { log "$name: manifest shortcuts '${PANEL_GS[$name]}', source has '$gs'"; bad=1; }
  done
  return "$bad"
}

# ---------------------------------------------------------------------------
# Stub generation. Prints the stub QML for one panel, or nothing if the panel
# owns no IpcHandler.
generate_stub() {
  local src="$1" name="$2" recs ipc tgt fn ret params p pname ptype args sig
  recs="$(panel_records "$src" "$name")"
  ipc="$(awk -F'\t' '$1 == "IPCT" { print $2 }' <<<"$recs" | join_set)"
  [ "$ipc" = "${PANEL_IPC[$name]}" ] ||
    die "$name: manifest lists IPC targets '${PANEL_IPC[$name]}' but the source has '$ipc'; update src/ii/panels.tsv"
  [ "$ipc" != "-" ] || return 0
  cat <<EOF
// Generated by tools/legacy-sync.sh. Do not edit: rerun the tool instead.
// Panel "$name" is drawn by nitinol. This stub keeps its IpcHandler targets
// alive in ii-legacy so \`qs -c <config> ipc call <target> <function>\` keeps
// working, and forwards every call to \`$NITINOL_BIN msg <target> <function> [args]\`
// as an argv array (no shell). Global shortcuts are registered by nitinol.
import QtQuick
import Quickshell
import Quickshell.Io

Scope {
EOF
  while IFS= read -r tgt; do
    [[ "$tgt" =~ ^[A-Za-z0-9_.-]+$ ]] || die "$name: unsupported IPC target name '$tgt'"
    printf '    IpcHandler {\n        target: "%s"\n' "$tgt"
    while IFS=$'\t' read -r _ _ fn ret params; do
      [[ "$fn" =~ ^[A-Za-z_][A-Za-z0-9_]*$ ]] || die "$name: unsupported IPC function name '$fn'"
      [ "$ret" = "void" ] || die "$name: $tgt.$fn returns '$ret'; a forwarding stub cannot return values"
      sig="" args=""
      if [[ "$params" =~ [^[:space:]] ]]; then
        IFS=',' read -ra plist <<<"$params"
        for p in "${plist[@]}"; do
          pname="$(sed -E 's/^[[:space:]]*([A-Za-z_][A-Za-z0-9_]*)[[:space:]]*:.*$/\1/' <<<"$p")"
          ptype="$(sed -E 's/^[^:]*:[[:space:]]*([A-Za-z_][A-Za-z0-9_]*)[[:space:]]*$/\1/' <<<"$p")"
          [[ "$pname" =~ ^[A-Za-z_][A-Za-z0-9_]*$ && "$ptype" =~ ^[A-Za-z_][A-Za-z0-9_]*$ && "$p" == *:* ]] ||
            die "$name: $tgt.$fn has an untyped or unsupported parameter '$p'"
          sig+="${sig:+, }$pname: $ptype"
          args+=", String($pname)"
        done
      fi
      printf '\n        function %s(%s): void {\n' "$fn" "$sig"
      printf '            Quickshell.execDetached(["%s", "msg", "%s", "%s"%s]);\n        }\n' "$NITINOL_BIN" "$tgt" "$fn" "$args"
    done < <(awk -F'\t' -v t="$tgt" '$1 == "IPCF" && $2 == t' <<<"$recs")
    printf '    }\n'
  done < <(awk -F'\t' '$1 == "IPCT" { print $2 }' <<<"$recs" | awk '!seen[$0]++')
  printf '}\n'
}

# Rewrites the PanelLoader line of <name> in the family file. Exactly one line
# must match `component: <name> {}` as a whole name.
edit_family() {
  local stage="$1" name="$2" stub="$3" file tmp rc=0
  file="$stage/$FAMILY_REL"
  tmp="$(mktemp "$stage/.family.XXXXXX")"
  awk -v name="$name" -v stub="$stub" '
    BEGIN {
      re = "^[ \t]*PanelLoader[ \t]*\\{.*component:[ \t]*" name "[ \t]*\\{[ \t]*\\}[ \t]*\\}[ \t]*$"
      cre = "component:[ \t]*" name "[ \t]*\\{[ \t]*\\}"
    }
    $0 ~ re {
      n++
      if (stub != "") {
        l = $0; sub(cre, "component: " stub " {}", l)
        print l " // nitinol: " name " ported, IPC forwarding stub"
      } else {
        match($0, /^[ \t]*/)
        print substr($0, 1, RLENGTH) "// nitinol: " name " ported, PanelLoader removed"
      }
      next
    }
    { print }
    END { if (n != 1) { printf "%d", n > "/dev/stderr"; exit 3 } }
  ' "$file" >"$tmp" 2>"$tmp.err" || rc=$?
  if [ "$rc" -ne 0 ]; then
    local count; count="$(cat "$tmp.err")"; rm -f "$tmp" "$tmp.err"
    die "$name: expected exactly one PanelLoader line for component $name in $FAMILY_REL, found ${count:-?}"
  fi
  cat "$tmp" >"$file"
  rm -f "$tmp" "$tmp.err"
}

# ---------------------------------------------------------------------------
# Patches: prints the names to apply, in series order.
selected_patches() {
  local name state rest n=0 p found
  local -a order=()
  local -A on=()
  [ -f "$SERIES" ] || die "patch series not found: $SERIES"
  while IFS=$'\t' read -r name state rest || [ -n "$name" ]; do
    n=$((n + 1))
    [[ -z "$name" || "$name" == \#* ]] && continue
    [[ "$name" =~ ^[A-Za-z0-9_.-]+$ ]] || die "$SERIES:$n: bad patch name '$name'"
    [[ "$state" == on || "$state" == off ]] || die "$SERIES:$n: state must be on or off"
    order+=("$name")
    [ "$state" = off ] || on[$name]=1
  done <"$SERIES"
  for p in "${EXTRA_PATCHES[@]+"${EXTRA_PATCHES[@]}"}"; do
    found=0
    for name in "${order[@]+"${order[@]}"}"; do [ "$name" = "$p" ] && found=1; done
    [ "$found" -eq 1 ] || die "--patch $p: not listed in $SERIES"
    on[$p]=1
  done
  for name in notifications-push hyprsunset-gamma-push; do
    if [ -n "${on[$name]:-}" ] && [ -z "${on[globalstates-push]:-}" ]; then
      die "$name requires globalstates-push"
    fi
  done
  for name in "${order[@]+"${order[@]}"}"; do
    [ -z "${on[$name]:-}" ] || echo "$name"
  done
}

apply_patch() {
  local stage="$1" name="$2" file
  file="$(dirname "$SERIES")/$name.patch"
  [ -f "$file" ] || die "patch file missing: $file"
  if ! patch -d "$stage" -p1 --forward --fuzz=0 --batch --dry-run --quiet <"$file" >/dev/null 2>&1; then
    patch -d "$stage" -p1 --forward --fuzz=0 --batch --dry-run <"$file" >&2 || true
    die "patch $name no longer applies to the source; refresh tools/legacy-patches/$name.patch"
  fi
  patch -d "$stage" -p1 --forward --fuzz=0 --batch --quiet --no-backup-if-mismatch <"$file" >/dev/null ||
    die "patch $name failed after a clean dry run"
}

# ---------------------------------------------------------------------------
# Safety checks on the source and output paths.
is_within() { [ "$1" = "$2" ] || [[ "$1" == "$2"/* ]]; }

check_paths() {
  local src="$1" out="$2" live
  [ -d "$src" ] || die "source is not a directory: $src"
  [ -f "$src/shell.qml" ] && [ -f "$src/$FAMILY_REL" ] ||
    die "source does not look like an end-4 ii config (needs shell.qml and $FAMILY_REL)"
  [ -f "$src/$MARKER" ] && die "source is itself a legacy-sync output; use the pristine ii config"
  is_within "$out" "$src" && die "refusing to write into the source directory"
  is_within "$src" "$out" && die "refusing: the source lies inside the output directory"
  for live in "${XDG_CONFIG_HOME:-${HOME:-/nonexistent}/.config}/quickshell/ii" "${HOME:-/nonexistent}/.config/quickshell/ii"; do
    live="$(realpath -m -- "$live")"
    is_within "$out" "$live" && die "refusing to write into the live ii config"
  done
  [ "$(basename "$out")" = "ii" ] && die "refusing to write into a directory named 'ii' (live end-4 config name)"
  if [ -e "$out" ] || [ -L "$out" ]; then
    [ -d "$out" ] || die "output exists and is not a directory: $out"
    if [ -n "$(ls -A -- "$out")" ] && [ ! -f "$out/$MARKER" ]; then
      die "output directory is not empty and was not created by legacy-sync (no $MARKER): $out"
    fi
  fi
}

# ---------------------------------------------------------------------------
build() {
  local src="$1" out="$2" stage="$3" name stub stubfile content
  local -a ported=() patches=()
  rsync -a --exclude=/.git --exclude=/.qmlls.ini --exclude="/$MARKER" "$src/" "$stage/"
  for name in "${PANEL_NAMES[@]}"; do
    [ "${PANEL_STATUS[$name]}" = ported ] || continue
    ported+=("$name")
    stubfile="$stage/panelFamilies/$STUB_PREFIX$name.qml"
    [ ! -e "$stubfile" ] || die "$name: $STUB_PREFIX$name.qml already exists in the source"
    content="$(generate_stub "$src" "$name")"
    stub=""
    if [ -n "$content" ]; then
      printf '%s\n' "$content" >"$stubfile"
      stub="$STUB_PREFIX$name"
    fi
    edit_family "$stage" "$name" "$stub"
    log "ported $name${stub:+ (stub $stub.qml)}"
  done
  local sel
  sel="$(selected_patches)"
  [ -z "$sel" ] || mapfile -t patches <<<"$sel"
  for name in "${patches[@]+"${patches[@]}"}"; do
    apply_patch "$stage" "$name"
    log "applied patch $name"
  done
  {
    echo "# Generated by tools/legacy-sync.sh from an end-4 ii config. Rerun the tool instead of editing."
    echo "ported: ${ported[*]:-}"
    echo "patches: ${patches[*]:-}"
  } >"$stage/$MARKER"
}

sync_dirs() {
  local src out stage rc=0
  src="$(realpath -e -- "$1")" || die "source not found: $1"
  out="$(realpath -m -- "$2")"
  check_paths "$src" "$out"
  read_manifest "$MANIFEST"
  command -v rsync >/dev/null || die "rsync is required"
  command -v patch >/dev/null || die "patch is required"
  stage="$(mktemp -d "${TMPDIR:-/tmp}/legacy-sync.XXXXXX")"
  # shellcheck disable=SC2064
  trap "rm -rf -- '$stage'" EXIT
  build "$src" "$out" "$stage/tree"
  if [ -d "$out" ] && diff -r -q --no-dereference -x .qmlls.ini "$stage/tree" "$out" >/dev/null 2>&1; then
    log "output is up to date, nothing written: $out"
    return 0
  fi
  mkdir -p -- "$out"
  rsync -a --delete --checksum --exclude=/.qmlls.ini "$stage/tree/" "$out/" || rc=$?
  [ "$rc" -eq 0 ] || die "rsync into $out failed ($rc)"
  log "wrote $out"
}

# ---------------------------------------------------------------------------
# shellcheck disable=SC2015  # ok/bad always succeed, so A && ok || bad is safe here
self_test() {
  local ref="$REPO_ROOT/reference/end4" t fails=0 out out2 snap1 snap2 f rel qmllint="" v
  [ -f "$ref/$FAMILY_REL" ] || die "self-test needs $ref"
  t="$(mktemp -d "${TMPDIR:-/tmp}/legacy-sync-test.XXXXXX")"
  # shellcheck disable=SC2064
  trap "rm -rf -- '$t'" EXIT
  # Point XDG_CONFIG_HOME into the temp dir so the live-config guard is
  # exercised without going near the real config directory.
  export XDG_CONFIG_HOME="$t/xdg"
  local self="$SCRIPT_DIR/legacy-sync.sh"
  ok() { echo "ok   - $*"; }
  bad() { echo "FAIL - $*"; fails=$((fails + 1)); }
  check() { local d="$1"; shift; if "$@" >/dev/null 2>&1; then ok "$d"; else bad "$d"; fi; }
  # refuses <description> <expected error substring> <command...>
  refuses() {
    local d="$1" want="$2"; shift 2
    if "$@" >"$t/err" 2>&1; then bad "$d (exit 0)"
    elif grep -Fq -- "$want" "$t/err"; then ok "$d"
    else bad "$d (wrong error: $(tail -1 "$t/err"))"; fi
  }
  snapshot() { (cd "$1" && find . -printf '%p %y %s %T@ %i\n' | LC_ALL=C sort); }
  bar_re='^[[:space:]]*PanelLoader[[:space:]]*\{.*component:[[:space:]]*Bar[[:space:]]*\{[[:space:]]*\}[[:space:]]*\}[[:space:]]*$'
  vbar_re='^[[:space:]]*PanelLoader[[:space:]]*\{.*component:[[:space:]]*VerticalBar[[:space:]]*\{[[:space:]]*\}[[:space:]]*\}[[:space:]]*$'

  for f in notifications-push hyprsunset-gamma-push; do
    refuses "$f requires globalstates-push" "$f requires globalstates-push" \
      "$self" --patch "$f" "$ref" "$t/out/missing-dependency"
  done

  echo "# manifest check against reference/end4"
  check "real manifest matches reference IPC targets and shortcuts" "$self" --check "$ref"

  sed -E 's/^Bar\tlegacy\t/Bar\tported\t/' "$MANIFEST" >"$t/bar.tsv"
  sed -E 's/^VerticalBar\tlegacy\t/VerticalBar\tported\t/' "$MANIFEST" >"$t/vbar.tsv"
  sed -E 's/^(Bar|Background)\tlegacy\t/\1\tported\t/' "$MANIFEST" >"$t/bar-bg.tsv"
  printf '# name\tstate\n' >"$t/none.tsv"

  echo "# sync with Bar ported, no patches"
  out="$t/out/ii-legacy"
  check "first run succeeds" "$self" --manifest "$t/bar.tsv" --series "$t/none.tsv" "$ref" "$out"
  local fam="$out/$FAMILY_REL"
  if grep -Eq "$bar_re" "$fam"; then bad "Bar PanelLoader line removed"; else ok "Bar PanelLoader line removed"; fi
  check "VerticalBar PanelLoader line still present" grep -Eq "$vbar_re" "$fam"
  check "family loads the stub with Bar's extraCondition" \
    grep -Fq 'PanelLoader { extraCondition: !Config.options.bar.vertical; component: NitinolStubBar {} }' "$fam"
  check "stub file present" test -f "$out/panelFamilies/NitinolStubBar.qml"
  check "stub keeps IpcHandler target bar" grep -Fq 'target: "bar"' "$out/panelFamilies/NitinolStubBar.qml"
  for f in toggle close open; do
    check "stub forwards bar.$f via argv" \
      grep -Fq "Quickshell.execDetached([\"nitinol\", \"msg\", \"bar\", \"$f\"]);" "$out/panelFamilies/NitinolStubBar.qml"
  done
  if grep -q 'GlobalShortcut' "$out/panelFamilies/NitinolStubBar.qml"; then bad "stub has no GlobalShortcut"; else ok "stub has no GlobalShortcut"; fi
  # Every other file byte-identical, nothing extra besides stub and marker.
  local diffs=0
  while IFS= read -r -d '' rel; do
    rel="${rel#./}"
    [ "$rel" = "$FAMILY_REL" ] && continue
    if [ -L "$ref/$rel" ]; then
      [ -L "$out/$rel" ] && [ "$(readlink "$ref/$rel")" = "$(readlink "$out/$rel")" ] || { diffs=$((diffs + 1)); echo "  differs: $rel"; }
    else
      cmp -s "$ref/$rel" "$out/$rel" || { diffs=$((diffs + 1)); echo "  differs: $rel"; }
    fi
  done < <(cd "$ref" && find . \( -type f -o -type l \) -print0)
  [ "$diffs" -eq 0 ] && ok "every other file byte-identical" || bad "every other file byte-identical ($diffs differ)"
  local extra
  extra="$(diff <(cd "$ref" && find . \( -type f -o -type l \) | LC_ALL=C sort) \
                <(cd "$out" && find . \( -type f -o -type l \) | LC_ALL=C sort) | grep "^>" | LC_ALL=C sort | paste -sd" " - || true)"
  [ "$extra" = "> ./$MARKER > ./panelFamilies/NitinolStubBar.qml" ] && ok "only stub and marker added" || bad "only stub and marker added (got: $extra)"
  local fdiff
  fdiff="$(diff "$ref/$FAMILY_REL" "$fam" | grep -c '^[<>]' || true)"
  [ "$fdiff" -eq 2 ] && ok "family file differs by exactly the Bar line" || bad "family file differs by exactly the Bar line ($fdiff lines)"

  snap1="$(snapshot "$out")"
  check "second run succeeds" "$self" --manifest "$t/bar.tsv" --series "$t/none.tsv" "$ref" "$out"
  snap2="$(snapshot "$out")"
  [ "$snap1" = "$snap2" ] && ok "second run is a no-op (names, sizes, mtimes, inodes unchanged)" || bad "second run is a no-op"

  echo "# exact name matching and panels without IPC"
  out2="$t/out/vbar"
  check "sync with only VerticalBar ported" "$self" --manifest "$t/vbar.tsv" --series "$t/none.tsv" "$ref" "$out2"
  check "Bar line untouched when VerticalBar is ported" grep -Eq "$bar_re" "$out2/$FAMILY_REL"
  if grep -Eq "$vbar_re" "$out2/$FAMILY_REL"; then bad "VerticalBar line removed"; else ok "VerticalBar line removed"; fi
  out2="$t/out/bar-bg"
  check "sync with Bar and Background ported" "$self" --manifest "$t/bar-bg.tsv" --series "$t/none.tsv" "$ref" "$out2"
  check "Background line replaced by a comment" grep -Fq '// nitinol: Background ported, PanelLoader removed' "$out2/$FAMILY_REL"
  check "no stub for a panel without IPC" test ! -e "$out2/panelFamilies/NitinolStubBackground.qml"
  out2="$t/out/lock"
  sed -E 's/^Lock\tlegacy\t/Lock\tported\t/' "$MANIFEST" >"$t/lock.tsv"
  check "sync with Lock ported (IPC inherited from LockScreen)" "$self" --manifest "$t/lock.tsv" --series "$t/none.tsv" "$ref" "$out2"
  check "Lock stub forwards lock.activate" grep -Fq '"lock", "activate"' "$out2/panelFamilies/NitinolStubLock.qml"
  # Typed IPC arguments (none of the ii panels has one today; services/Wallpapers.qml
  # shows the shape): forwarded as strings, after target and function.
  rsync -a "$ref/" "$t/argsrc/"
  sed -i 's/^\(        function toggle(): void {\)$/        function apply(path: string, count: int): void {}\n\1/' "$t/argsrc/modules/ii/bar/Bar.qml"
  check "sync of a source with a typed-argument IPC function" "$self" --manifest "$t/bar.tsv" --series "$t/none.tsv" "$t/argsrc" "$t/out/args"
  check "stub keeps typed parameters" grep -Fq 'function apply(path: string, count: int): void {' "$t/out/args/panelFamilies/NitinolStubBar.qml"
  check "stub forwards arguments as strings in argv" \
    grep -Fq 'Quickshell.execDetached(["nitinol", "msg", "bar", "apply", String(path), String(count)]);' "$t/out/args/panelFamilies/NitinolStubBar.qml"
  sed -E 's/^Bar\tlegacy\tbar\t/Bar\tported\tbar,extra\t/' "$MANIFEST" >"$t/stale.tsv"
  refuses "stale manifest IPC column is rejected" "update src/ii/panels.tsv" "$self" --manifest "$t/stale.tsv" --series "$t/none.tsv" "$ref" "$t/out/stale"

  echo "# singleton patches"
  out2="$t/out/patched"
  check "sync with all bridge patches" "$self" --manifest "$t/bar.tsv" \
    --patch notifications-no-server --patch globalstates-push --patch notifications-push \
    --patch hyprsunset-gamma-push --patch mediacontrols-ipc-state "$ref" "$out2"
  if grep -q 'NotificationServer[[:space:]]*{' "$out2/services/Notifications.qml"; then bad "NotificationServer block removed"; else ok "NotificationServer block removed"; fi
  check "notifServer placeholder keeps API references valid" grep -Fq 'readonly property var trackedNotifications: ({ "values": [] })' "$out2/services/Notifications.qml"
  check "public API functions still present" grep -q 'function discardAllNotifications()' "$out2/services/Notifications.qml"
  check "GlobalStates pushes state via an argv array" grep -Fq '["nitinol", "msg", "state", "set", key, value]' "$out2/GlobalStates.qml"
  check "GlobalStates pushes through one async Process, never a shell" grep -Fq 'nitinolPushProcess.running = true' "$out2/GlobalStates.qml"
  if grep -Eq 'bash|sh -c|execDetached\(\[?"?(sh|bash)' "$out2/GlobalStates.qml"; then bad "GlobalStates push uses no shell"; else ok "GlobalStates push uses no shell"; fi
  for v in screenLocked sidebarLeftOpen sidebarRightOpen overviewOpen mediaControlsOpen oskOpen superDown superReleaseMightTrigger; do
    check "GlobalStates pushes $v on change and at startup" \
      test "$(grep -Fc "root.nitinolPushState(\"$v\", root.$v)" "$out2/GlobalStates.qml")" = 2
  done
  check "Notifications pushes notifUnread and notifSilent" \
    test "$(grep -Ec 'nitinolPushState\("notif(Unread|Silent)"' "$out2/services/Notifications.qml")" = 4
  check "Hyprsunset pushes hyprsunsetGamma" \
    test "$(grep -Fc 'nitinolPushState("hyprsunsetGamma", root.gamma)' "$out2/services/Hyprsunset.qml")" = 2
  check "MediaControls IPC goes through GlobalStates" \
    test "$(grep -c 'mediaControlsLoader.active = ' "$out2/modules/ii/mediaControls/MediaControls.qml")" = 0
  check "marker records ported panels and patches" grep -Fxq 'patches: notifications-no-server globalstates-push notifications-push hyprsunset-gamma-push mediacontrols-ipc-state' "$out2/$MARKER"
  snap1="$(snapshot "$out2")"
  check "second patched run succeeds" "$self" --manifest "$t/bar.tsv" \
    --patch notifications-no-server --patch globalstates-push --patch notifications-push \
    --patch hyprsunset-gamma-push --patch mediacontrols-ipc-state "$ref" "$out2"
  [ "$snap1" = "$(snapshot "$out2")" ] && ok "second patched run is a no-op" || bad "second patched run is a no-op"
  check "default series applies no patch" "$self" --manifest "$t/bar.tsv" "$ref" "$t/out/default"
  check "default run leaves Notifications.qml pristine" cmp -s "$ref/services/Notifications.qml" "$t/out/default/services/Notifications.qml"
  check "switching patches off restores the file" "$self" --manifest "$t/bar.tsv" "$ref" "$out2"
  check "Notifications.qml pristine after patch switched off" cmp -s "$ref/services/Notifications.qml" "$out2/services/Notifications.qml"

  mkdir -p "$t/badseries"
  printf 'broken\ton\t-\tdoes not apply\n' >"$t/badseries/series.tsv"
  sed 's/^ \(        id: notifServer\)$/ \1-not-there/' "$SCRIPT_DIR/legacy-patches/notifications-no-server.patch" >"$t/badseries/broken.patch"
  snap1="$(snapshot "$out")"
  refuses "a patch that no longer applies fails the sync" "patch broken no longer applies" "$self" --manifest "$t/bar.tsv" --series "$t/badseries/series.tsv" "$ref" "$out"
  [ "$snap1" = "$(snapshot "$out")" ] && ok "failed sync left the output untouched" || bad "failed sync left the output untouched"
  refuses "unknown --patch name is rejected" "not listed in" "$self" --manifest "$t/bar.tsv" --patch nope "$ref" "$t/out/nope"

  echo "# safety guards"
  refuses "refuses output == source" "into the source directory" "$self" --manifest "$t/bar.tsv" "$ref" "$ref"
  refuses "refuses output inside source" "into the source directory" "$self" --manifest "$t/bar.tsv" "$ref" "$ref/sub"
  refuses "refuses output named ii" "named 'ii'" "$self" --manifest "$t/bar.tsv" "$ref" "$t/elsewhere/ii"
  mkdir -p "$XDG_CONFIG_HOME/quickshell/ii"
  refuses "refuses a path inside the live ii config" "live ii config" "$self" --manifest "$t/bar.tsv" "$ref" "$XDG_CONFIG_HOME/quickshell/ii/x"
  ln -s "$XDG_CONFIG_HOME/quickshell/ii" "$t/link-to-live"
  refuses "refuses a symlink to the live ii config" "live ii config" "$self" --manifest "$t/bar.tsv" "$ref" "$t/link-to-live"
  mkdir -p "$t/foreign" && echo keep >"$t/foreign/file"
  refuses "refuses a non-empty directory without marker" "not created by legacy-sync" "$self" --manifest "$t/bar.tsv" "$ref" "$t/foreign"
  check "foreign directory untouched" grep -qx keep "$t/foreign/file"
  refuses "refuses a legacy-sync output as source" "itself a legacy-sync output" "$self" --manifest "$t/bar.tsv" "$out" "$t/out/second"

  echo "# QML syntax check"
  for v in qmllint6 /usr/lib/qt6/bin/qmllint qmllint; do
    if command -v "$v" >/dev/null 2>&1 && "$v" --version 2>/dev/null | grep -Eq '^qmllint 6\.'; then qmllint="$v"; break; fi
  done
  if [ -n "$qmllint" ]; then
    local lf lint_out
    for lf in "$out/$FAMILY_REL" "$out/panelFamilies/NitinolStubBar.qml" "$t/out/lock/panelFamilies/NitinolStubLock.qml" \
      "$t/out/args/panelFamilies/NitinolStubBar.qml"; do
      [ -f "$lf" ] || continue
      if lint_out="$("$qmllint" "$lf" 2>&1)" && ! grep -q '\[syntax\]' <<<"$lint_out"; then
        ok "qmllint (Qt 6) parses ${lf#"$t"/out/}"
      else
        bad "qmllint (Qt 6) parses ${lf#"$t"/out/}"; printf '%s\n' "$lint_out" | grep -E '\[syntax\]|Error' | head -5
      fi
    done
    # Re-sync with the bridge patches for syntax checks (the earlier run switched them off).
    "$self" --manifest "$t/bar.tsv" --patch notifications-no-server --patch globalstates-push --patch notifications-push --patch hyprsunset-gamma-push "$ref" "$t/out/patched" 2>/dev/null
    for lf in "$t/out/patched/GlobalStates.qml" "$t/out/patched/services/Notifications.qml" "$t/out/patched/services/Hyprsunset.qml"; do
      if lint_out="$("$qmllint" "$lf" 2>&1)" && ! grep -q '\[syntax\]' <<<"$lint_out"; then
        ok "qmllint (Qt 6) parses patched ${lf#"$t"/out/patched/}"
      else
        bad "qmllint (Qt 6) parses patched ${lf#"$t"/out/patched/}"
      fi
    done
    # The stub imports only Qt and Quickshell modules, so with Quickshell's QML
    # module installed it must lint without a single warning (types resolved).
    lint_out="$("$qmllint" "$t/out/args/panelFamilies/NitinolStubBar.qml" 2>&1 || true)"
    if [ -z "$lint_out" ]; then
      ok "stub lints clean against installed Quickshell types (IpcHandler, execDetached)"
    else
      bad "stub lints clean against installed Quickshell types"; printf '%s\n' "$lint_out" | head -5
    fi
  else
    echo "skip - no Qt 6 qmllint found; QML not syntax-checked"
  fi
  echo "note - qs has no lint or dry-run mode; it is never started by this test"

  echo
  if [ "$fails" -eq 0 ]; then echo "self-test: all checks passed"; else echo "self-test: $fails check(s) failed"; fi
  [ "$fails" -eq 0 ]
}

# ---------------------------------------------------------------------------
main() {
  local mode=sync
  local -a pos=()
  while [ "$#" -gt 0 ]; do
    case "$1" in
      --manifest) MANIFEST="${2:?--manifest needs a file}"; shift 2 ;;
      --series) SERIES="${2:?--series needs a file}"; shift 2 ;;
      --patch) EXTRA_PATCHES+=("${2:?--patch needs a name}"); shift 2 ;;
      --check) mode=check; shift ;;
      --self-test) mode="self-test"; shift ;;
      -h | --help) sed -n '2,/^set -euo/p' "${BASH_SOURCE[0]}" | sed '$d; s/^# \{0,1\}//'; exit 0 ;;
      --) shift; pos+=("$@"); break ;;
      -*) die "unknown option $1 (see --help)" ;;
      *) pos+=("$1"); shift ;;
    esac
  done
  case "$mode" in
    self-test) [ "${#pos[@]}" -eq 0 ] || die "--self-test takes no arguments"; self_test ;;
    check)
      [ "${#pos[@]}" -eq 1 ] || die "usage: legacy-sync.sh --check <source-dir>"
      read_manifest "$MANIFEST"
      if check_manifest "$(realpath -e -- "${pos[0]}")"; then log "manifest matches the source"; else die "manifest does not match the source"; fi
      ;;
    sync)
      [ "${#pos[@]}" -eq 2 ] || die "usage: legacy-sync.sh [options] <source-dir> <output-dir> (see --help)"
      sync_dirs "${pos[0]}" "${pos[1]}"
      ;;
  esac
}

main "$@"
