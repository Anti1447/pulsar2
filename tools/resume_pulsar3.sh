#!/usr/bin/env bash
# Starts Pulsar3 unless it is already running (used by the one-off 05:00 systemd timer "pulsar3-resume", 2026-11-29).
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
LOG="$REPO/run_logs/pulsar3_resume.log"
for p in /proc/[0-9]*/exe; do
	case "$(readlink "$p" 2>/dev/null)" in "$REPO/build/GigaLearnBot"*) echo "$(date '+%F %T') already running" >> "$LOG"; exit 0;; esac
done
cd "$REPO/build" || exit 1
{ echo "$(date '+%F %T') starting"; ../tools/run_trainer.sh --detach -- ./GigaLearnBot --pulsar3; echo "exit $?"; } >> "$LOG" 2>&1
