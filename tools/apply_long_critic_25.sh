#!/usr/bin/env bash
# Raises the long goal critic to a 25% share (user-approved 2026-11-30, only after tools/gate_long_critic_25.py says RAISE).
# long beta 0.25 -> 0.3225, main 0.742 -> 0.6695 (short 0.258 and seek 0.04 unchanged: 51.9 / 20 / 25 / 3.1 %).
# Saves a copy first; if the build or the restart check fails, puts the previous binaries and config back and restarts.
set -uo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
B="$REPO/build"; LIVE="$B/checkpoints_pulsar3"; FORK="$B/checkpoints_pulsar3_fork_long25"; SRC="$REPO/src/ExampleMain.cpp"
die() { echo "error: $*" >&2; exit 1; }
running() { for p in /proc/[0-9]*/exe; do case "$(readlink "$p" 2>/dev/null)" in "$B/GigaLearnBot"*) return 0;; esac; done; return 1; }
start() { (cd "$B" && ../tools/run_trainer.sh --detach -- ./GigaLearnBot --pulsar3); }
[ ! -e "$FORK" ] || die "$FORK already exists"
grep -q -F "cfg.ppo.goalCriticShort.beta = 0.258f;" "$SRC" && grep -q -F "cfg.ppo.goalCriticShort.mainScale = 0.742f;" "$SRC" || die "config is not at the 20% mix"
! grep -q -F "cfg.ppo.goalCritic.beta = 0.3225f;" "$SRC" || die "long goal critic already raised"
running || die "trainer is not running (stopped by the user?); not switching"
"$REPO/tools/trainerctl" stop; running && die "trainer did not stop"
cp -a "$LIVE" "$FORK" || { start; die "could not save the copy; trainer restarted unchanged"; }
n=25; while [ -e "$REPO/build-uneven/switch/old$n" ]; do n=$((n+1)); done; OLD="$REPO/build-uneven/switch/old$n"
mkdir -p "$OLD" && cp "$B/GigaLearnBot" "$B/libGigaLearnCPP.so" "$B/GigaLearnRLBot" "$OLD/" && cp "$SRC" "$OLD/ExampleMain.cpp" || { start; die "backup failed; trainer restarted unchanged"; }
rollback() {
	echo "rolling back: $1"; if running; then "$REPO/tools/trainerctl" stop; fi
	cp "$OLD/ExampleMain.cpp" "$SRC"; for f in GigaLearnBot libGigaLearnCPP.so GigaLearnRLBot; do cp "$OLD/$f" "$B/$f"; done
	start; exit 1
}
sed -i -E "s/^(\tcfg\.ppo\.goalCriticShort\.mainScale = )0\.742f;/\10.6695f;\n\t\/\/ Long goal critic to a 25% share (2026-11-30, docs\/LESSONS_SIM.md P14.A7): shares main 51.9 \/ short 20 \/ long 25 \/ seek 3.1%. Off: beta 0.25f, mainScale 0.742f.\n\tcfg.ppo.goalCritic.beta = 0.3225f;/" "$SRC"
grep -q -F "cfg.ppo.goalCriticShort.mainScale = 0.6695f;" "$SRC" && grep -q -F "cfg.ppo.goalCritic.beta = 0.3225f;" "$SRC" || rollback "config edit failed"
nice cmake --build "$B" -j8 > "$OLD/build.log" 2>&1 || rollback "build failed (see $OLD/build.log)"
start || rollback "start failed"
for i in $(seq 1 90); do
	sleep 5; L="$(readlink -f "$REPO/run_logs/latest.log")"
	grep -q 'CRASH: exit' "$L" && rollback "crash after the switch"
	# Main Scale shows the new main weight; the long/short injected ratio (about 0.96 before, about 1.22 after) shows the long weight is live
	if running && [ "$(grep -c 'Total Timesteps' "$L")" -ge 12 ] && python3 -I -c "
import json,sys
m=json.load(open('$LIVE/metrics_latest.json'))['m']
s=m.get('GoalCriticShort/Injected Abs Mean',0)
sys.exit(0 if abs(m.get('GoalCriticShort/Main Scale',0)-0.6695)<1e-3 and s>0 and m.get('GoalCritic/Injected Abs Mean',0)/s>1.08 else 1)"; then
		echo "SWITCHED: long goal critic at 25% (log $L); copy before the switch: $FORK; previous binaries: $OLD"; exit 0
	fi
done
rollback "the new mix was not confirmed within the time limit"
