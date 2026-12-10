#!/usr/bin/env bash
# nitinol-launch: session entry point (compositor exec-once). Starts the nitinol user unit and, if it
# cannot be brought up after repeated attempts, falls back to the legacy shell (`qs -c ii`).
#
# Environment:
#   NITINOL_LAUNCH_ATTEMPTS   start attempts before falling back (default 3)
#   NITINOL_LAUNCH_DELAY      seconds between attempts (default 2)
#   NITINOL_LAUNCH_FALLBACK   fallback command (default "qs -c ii")
set -uo pipefail

unit="nitinol.service"
attempts="${NITINOL_LAUNCH_ATTEMPTS:-3}"
delay="${NITINOL_LAUNCH_DELAY:-2}"
read -r -a fallback <<<"${NITINOL_LAUNCH_FALLBACK:-qs -c ii}"

[[ "$attempts" =~ ^[1-9][0-9]*$ ]] || { echo "nitinol-launch: invalid NITINOL_LAUNCH_ATTEMPTS" >&2; exit 2; }
[[ "$delay" =~ ^[0-9]+$ ]] || { echo "nitinol-launch: invalid NITINOL_LAUNCH_DELAY" >&2; exit 2; }
[[ ${#fallback[@]} -gt 0 ]] || { echo "nitinol-launch: empty fallback command" >&2; exit 2; }

for ((i = 1; i <= attempts; i++)); do
  # With Type=notify, `start` returns only once the shell reports ready, and fails otherwise.
  if systemctl --user start "$unit"; then
    exit 0
  fi
  echo "nitinol-launch: $unit failed to start (attempt $i/$attempts)" >&2
  systemctl --user reset-failed "$unit" >/dev/null 2>&1 || true
  if ((i < attempts)); then
    sleep "$delay"
  fi
done

echo "nitinol-launch: falling back to: ${fallback[*]}" >&2
exec "${fallback[@]}"
