#!/usr/bin/env bash
# Print RSS and PSS (MiB) of one or more processes, by PID or exact name.
# Usage: tools/mem-measure.sh <pid|name>...
set -euo pipefail
[ "$#" -gt 0 ] || { echo "usage: $0 <pid|name>..." >&2; exit 2; }

total_rss=0 total_pss=0
printf '%-8s %-20s %10s %10s\n' PID NAME RSS_MiB PSS_MiB
for arg in "$@"; do
  if [[ "$arg" =~ ^[0-9]+$ ]]; then pids=("$arg"); else mapfile -t pids < <(pgrep -x -- "$arg" || true); fi
  [ "${#pids[@]}" -gt 0 ] || { echo "no process: $arg" >&2; continue; }
  for pid in "${pids[@]}"; do
    f="/proc/$pid/smaps_rollup"
    [ -r "$f" ] || { echo "cannot read $f" >&2; continue; }
    rss=$(awk '/^Rss:/{print $2}' "$f"); pss=$(awk '/^Pss:/{print $2}' "$f")
    printf '%-8s %-20s %10.1f %10.1f\n' "$pid" "$(cat "/proc/$pid/comm")" \
      "$(bc -l <<<"$rss/1024")" "$(bc -l <<<"$pss/1024")"
    total_rss=$((total_rss + rss)); total_pss=$((total_pss + pss))
  done
done
printf '%-8s %-20s %10.1f %10.1f\n' - TOTAL "$(bc -l <<<"$total_rss/1024")" "$(bc -l <<<"$total_pss/1024")"
