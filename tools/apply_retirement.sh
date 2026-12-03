#!/usr/bin/env bash
# Applies RETIRED_SERVES.json (written by tools/gate_retire_bots.py --apply): stop, free the file cache, wait for memory, rebuild, start.
# The retire list is read at start only. Same stop/cache/build pattern as tools/apply_anneal_stage.sh; never run it while the user wants training paused.
set -uo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"; B="$REPO/build"
running() { for p in /proc/[0-9]*/exe; do case "$(readlink "$p" 2>/dev/null)" in "$B/GigaLearnBot"*) return 0;; esac; done; return 1; }
running || { echo "trainer not running; not touching it" >&2; exit 1; }
"$REPO/tools/trainerctl" stop; running && { echo "trainer did not stop" >&2; exit 1; }
python3 - "$REPO" <<'PY'
import glob, os, sys
for pat in ('build/checkpoints_pulsar3/**/*', 'build-uneven/**/*.lt', 'run_logs/*', 'build/*.so', 'GigaLearnCPP/libtorch/lib/*.so*', 'rlbot-run/*/*.lt', 'rlbot-run/*/*.pt'):
    for f in glob.glob(os.path.join(sys.argv[1], pat), recursive=True):
        if os.path.isfile(f):
            try:
                fd = os.open(f, os.O_RDONLY); os.posix_fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED); os.close(fd)
            except OSError: pass
PY
for i in $(seq 1 18); do
	FREE="$(/mnt/c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe -NoProfile -Command "[math]::Round((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB,1)" 2>/dev/null | tr -d '\r')"
	python3 -c "import sys; sys.exit(0 if float('${FREE:-0}') > 4 else 1)" && break; sleep 10
done
nice cmake --build "$B" -j6 > /tmp/retire_build.log 2>&1 || { echo "build failed, restarting the old binary" >&2; (cd "$B" && ../tools/run_trainer.sh --detach -- ./GigaLearnBot --pulsar3); exit 1; }
(cd "$B" && ../tools/run_trainer.sh --detach -- ./GigaLearnBot --pulsar3)
sleep 60; grep -h "Retired from training serves\|CRASH" "$(readlink -f "$REPO/run_logs/latest.log")" || echo "(no retirements listed in the log)"
