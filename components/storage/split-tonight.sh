#!/bin/bash
# Owner-approved (R-0647, 2026-12-18): split Command OS's home folder from Pi OS, as one job.
# Run from Pi OS: sudo bash split-tonight.sh. Writes a log beside it; prints one verdict line.
here=$(cd "$(dirname "$0")" && pwd)
log=$here/split-home-$(date +%Y%m%d-%H%M).log
{
    echo "== $(date '+%F %T') start; $(uptime)"
    ! docker ps --format '{{.Names}}' 2>/dev/null | grep -q . || echo "note: containers running: $(docker ps --format '{{.Names}}' | tr '\n' ' ')"
    bash "$here/split-home" check || exit 1
    time bash "$here/split-home" apply || exit 1
    bash "$here/split-home" check
    echo "== $(date '+%F %T') end; $(vcgencmd measure_temp 2>/dev/null)"
} > "$log" 2>&1
rc=$?
if (( rc == 0 )) && grep -q '^done: ' "$log"; then echo "SPLIT PASS $(grep '^done: ' "$log") ($log)"; else echo "SPLIT FAIL rc=$rc: $(grep 'split-home:' "$log" | tail -1) ($log)"; fi
