#!/usr/bin/env bash
# Moves the main-critic anneal to a stage (docs/GCO_CRITIC_ANNEAL_PLAN.md; user-approved 2026-12-02 to start automatically after the boost-curve test succeeds).
#   tools/apply_anneal_stage.sh N        # N = 0..3; works forwards (next stage) and backwards (step back)
# main weight (mainScale) / short goal critic beta: S0 0.742/0.258, S1 0.5/0.5, S2 0.25/0.75, S3 0/1. Long (0.25) and seek never change.
# Saves a copy of the newest checkpoint and the binaries first; if the build or the restart check fails it puts everything back and restarts.
set -uo pipefail
N="${1:?stage 0..3}"
case "$N" in 0) MS=0.742f; SB=0.258f;; 1) MS=0.5f; SB=0.5f;; 2) MS=0.25f; SB=0.75f;; 3) MS=0.f; SB=1.f;; *) echo "stage must be 0..3" >&2; exit 2;; esac
WANT="$(python3 -c "print({'0.742f':0.742,'0.5f':0.5,'0.25f':0.25,'0.f':0.0}['$MS'])")"
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
B="$REPO/build"; LIVE="$B/checkpoints_pulsar3"; SRC="$REPO/src/ExampleMain.cpp"; STATE="$REPO/ANNEAL_STATE.json"
die() { echo "error: $*" >&2; exit 1; }
running() { for p in /proc/[0-9]*/exe; do case "$(readlink "$p" 2>/dev/null)" in "$B/GigaLearnBot"*) return 0;; esac; done; return 1; }
start() { (cd "$B" && ../tools/run_trainer.sh --detach -- ./GigaLearnBot --pulsar3); }
CUR_MS="$(grep -oE 'cfg\.ppo\.goalCriticShort\.mainScale = [0-9.]+f;' "$SRC" | sed -E 's/.*= //; s/;//')"
CUR_SB="$(grep -oE 'cfg\.ppo\.goalCriticShort\.beta = [0-9.]+f;' "$SRC" | sed -E 's/.*= //; s/;//')"
[ -n "$CUR_MS" ] && [ -n "$CUR_SB" ] || die "could not read the current mix from $SRC"
[ "$CUR_MS" != "$MS" ] || [ "$CUR_SB" != "$SB" ] || die "already at stage $N"
running || die "trainer is not running (stopped by the user?); not switching"
"$REPO/tools/trainerctl" stop; running && die "trainer did not stop"
# Windows keeps WSL's file cache after the stop (free memory read 1.7 GB on 2026-12-02 and the build needs room): release the cache of the big files, then wait for over 4 GB free.
python3 - "$REPO" <<'PY'
import glob, os, sys
for pat in ('build/checkpoints_pulsar3/**/*', 'build/checkpoints_pulsar3_*/**/*', 'build-uneven/**/*.lt', 'run_logs/*', 'build/*.so', 'GigaLearnCPP/libtorch/lib/*.so*', 'rlbot-run/*/*.lt', 'rlbot-run/*/*.pt'):
    for f in glob.glob(os.path.join(sys.argv[1], pat), recursive=True):
        if os.path.isfile(f):
            try:
                fd = os.open(f, os.O_RDONLY); os.posix_fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED); os.close(fd)
            except OSError:
                pass
PY
for i in $(seq 1 18); do
	FREE="$(/mnt/c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe -NoProfile -Command "[math]::Round((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB,1)" 2>/dev/null | tr -d '\r')"
	python3 -c "import sys; sys.exit(0 if float('${FREE:-0}') > 4 else 1)" && break
	sleep 10
done
python3 -c "import sys; sys.exit(0 if float('${FREE:-0}') > 4 else 1)" || { start; die "Windows free memory only ${FREE:-?} GB after the stop; trainer restarted unchanged"; }
STEP="$(ls -1 "$LIVE" | grep -E '^[0-9]+$' | sort -n | tail -n1)"
FORK="$B/anneal_stage${N}_${STEP}"
cp -a "$LIVE/$STEP" "$FORK" || { start; die "could not save the checkpoint copy; trainer restarted unchanged"; }
n=30; while [ -e "$REPO/build-uneven/switch/old$n" ]; do n=$((n+1)); done; OLD="$REPO/build-uneven/switch/old$n"
mkdir -p "$OLD" && cp "$B/GigaLearnBot" "$B/libGigaLearnCPP.so" "$B/GigaLearnRLBot" "$OLD/" && cp "$SRC" "$OLD/ExampleMain.cpp" || { start; die "backup failed; trainer restarted unchanged"; }
[ -f "$STATE" ] && cp "$STATE" "$OLD/ANNEAL_STATE.json"
rollback() {
	echo "rolling back: $1"; if running; then "$REPO/tools/trainerctl" stop; fi
	cp "$OLD/ExampleMain.cpp" "$SRC"; for f in GigaLearnBot libGigaLearnCPP.so GigaLearnRLBot; do cp "$OLD/$f" "$B/$f"; done
	[ -f "$OLD/ANNEAL_STATE.json" ] && cp "$OLD/ANNEAL_STATE.json" "$STATE"
	start; exit 1
}
python3 - "$SRC" "$CUR_MS" "$CUR_SB" "$MS" "$SB" "$N" <<'PY' || rollback "config edit failed"
import sys
p, cm, cb, ms, sb, n = sys.argv[1:]
s = open(p).read()
a, b = f'cfg.ppo.goalCriticShort.mainScale = {cm};', f'cfg.ppo.goalCriticShort.beta = {cb};'
assert a in s and b in s
s = s.replace(a, f'cfg.ppo.goalCriticShort.mainScale = {ms}; // main-critic anneal stage {n} (docs/GCO_CRITIC_ANNEAL_PLAN.md, 2026-12-02); stage 0 was 0.742f', 1)
s = s.replace(b, f'cfg.ppo.goalCriticShort.beta = {sb}; // stage {n}; stage 0 was 0.258f', 1)
open(p, 'w').write(s)
PY
nice cmake --build "$B" -j6 > "$OLD/build.log" 2>&1 || rollback "build failed (see $OLD/build.log)"
(cd "$B" && GGL_CONFIG_DUMP=1 CUDA_VISIBLE_DEVICES= timeout 60 ./GigaLearnBot --pulsar3 2>&1 | grep -q CONFIG_DUMP) || rollback "config dump failed"
start || rollback "start failed"
for i in $(seq 1 90); do
	sleep 5; L="$(readlink -f "$REPO/run_logs/latest.log")"
	grep -q 'CRASH: exit' "$L" && rollback "crash after the switch"
	if running && [ "$(grep -c 'Total Timesteps' "$L")" -ge 12 ] && python3 -I -c "
import json,sys
m=json.load(open('$LIVE/metrics_latest.json'))['m']
sys.exit(0 if abs(m.get('GoalCriticShort/Main Scale',-1)-$WANT)<1e-3 else 1)"; then
		START="$(python3 -I -c "import json;print(round(json.load(open('$LIVE/metrics_latest.json'))['m'].get('Total Timesteps',0)/1e9,3))")"
		printf '{"stage": %s, "start_b": %s, "applied": "%s", "log": "%s", "copy": "%s", "old_binaries": "%s"}\n' "$N" "$START" "$(date -Is)" "$L" "$FORK" "$OLD" > "$STATE"
		echo "SWITCHED: anneal stage $N at about ${START}B (log $L); checkpoint copy $FORK; previous binaries $OLD"; exit 0
	fi
done
rollback "the new mix was not confirmed within the time limit"
