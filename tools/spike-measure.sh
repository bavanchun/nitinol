#!/usr/bin/env bash
# Spike gate measurements (run inside the VM guest or on any host with the process).
#   tools/spike-measure.sh g4 FRAME_LOG [--period-ms T] [--idle-log LOG] [--surface REGEX]
#   tools/spike-measure.sh g5 [--proc nitinol] [--samples 3] [--interval 10] [--limit-mib 117.75] [--breakdown]
# g4: frame-delta statistics from NITINOL_II_FRAME_LOG (tools/frame_stats.py).
# g5: PSS of the nitinol process via tools/mem-measure.sh, max of N samples, plus qs PSS and the ratio.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
die() { echo "spike-measure: $*" >&2; exit 2; }
[ $# -ge 1 ] || die "usage: $0 {g4|g5} ..."
mode=$1; shift

case $mode in
  g4)
    [ $# -ge 1 ] || die "g4 needs FRAME_LOG"
    log=$1; shift
    [ -r "$log" ] || die "cannot read $log"
    exec python3 -I "$here/frame_stats.py" "$log" "$@"
    ;;
  g5)
    proc=nitinol samples=3 interval=10 limit=117.75 breakdown=0
    while [ $# -gt 0 ]; do
      case $1 in
        --proc) proc=${2:?}; shift 2 ;;
        --samples) samples=${2:?}; shift 2 ;;
        --interval) interval=${2:?}; shift 2 ;;
        --limit-mib) limit=${2:?}; shift 2 ;;
        --breakdown) breakdown=1; shift ;;
        *) die "unknown option $1" ;;
      esac
    done
    pss_total() { "$here/mem-measure.sh" "$@" 2>/dev/null | awk '$2=="TOTAL"{print $4}'; }
    max=0
    for ((i = 1; i <= samples; i++)); do
      v=$(pss_total "$proc")
      [ -n "$v" ] || die "no process named $proc"
      echo "sample $i: $proc PSS ${v} MiB"
      max=$(awk -v a="$max" -v b="$v" 'BEGIN{print (b > a) ? b : a}')
      [ "$i" -eq "$samples" ] || sleep "$interval"
    done
    echo "max PSS: $max MiB (limit < $limit MiB)"
    if awk -v m="$max" -v l="$limit" 'BEGIN{exit !(m < l)}'; then echo "G5: PASS"; else echo "G5: FAIL"; fi
    qs=$(pss_total qs || true)
    if [ -n "$qs" ]; then
      echo "qs PSS: $qs MiB, ratio $proc/qs = $(awk -v a="$max" -v b="$qs" 'BEGIN{printf "%.2f", a / b}')"
    else
      echo "qs not running; ratio unavailable"
    fi
    if [ "$breakdown" -eq 1 ]; then
      for pid in $(pgrep -x -- "$proc"); do
        echo "PSS by mapping, pid $pid (top 12, MiB):"
        awk '/^[0-9a-f]+-[0-9a-f]+ /{name=($6=="")?"[anon]":$6} /^Pss:/{pss[name]+=$2} END{for(n in pss) printf "%10.1f  %s\n", pss[n]/1024, n}' "/proc/$pid/smaps" | sort -rn | head -12
      done
    fi
    ;;
  *) die "unknown mode $mode" ;;
esac
