#!/usr/bin/env bash
# Raises the short goal critic to a 20% share (user-approved 2026-11-29, only after tools/gate_short_critic_20.py says RAISE).
# beta 0.1935 -> 0.258, main critic 0.8065 -> 0.742 (long goal 0.25 and seek 0.04 unchanged: 57.5 / 20 / 19.4 / 3.1 %).
# Saves a copy first; if the build or the restart check fails, puts the previous binaries and config back and restarts.
set -uo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
B="$REPO/build"; LIVE="$B/checkpoints_pulsar3"; FORK="$B/checkpoints_pulsar3_fork_mix20"; SRC="$REPO/src/ExampleMain.cpp"
die() { echo "error: $*" >&2; exit 1; }
running() { for p in /proc/[0-9]*/exe; do case "$(readlink "$p" 2>/dev/null)" in "$B/GigaLearnBot"*) return 0;; esac; done; return 1; }
start() { (cd "$B" && ../tools/run_trainer.sh --detach -- ./GigaLearnBot --pulsar3); }
[ ! -e "$FORK" ] || die "$FORK already exists"
grep -q -F "cfg.ppo.goalCriticShort.beta = 0.1935f;" "$SRC" && grep -q -F "cfg.ppo.goalCriticShort.mainScale = 0.8065f;" "$SRC" || die "config is not at the 15% mix"
running || die "trainer is not running (stopped by the user?); not switching"
"$REPO/tools/trainerctl" stop; running && die "trainer did not stop"
cp -a "$LIVE" "$FORK" || { start; die "could not save the copy; trainer restarted unchanged"; }
n=24; while [ -e "$REPO/build-uneven/switch/old$n" ]; do n=$((n+1)); done; OLD="$REPO/build-uneven/switch/old$n"
mkdir -p "$OLD" && cp "$B/GigaLearnBot" "$B/libGigaLearnCPP.so" "$B/GigaLearnRLBot" "$OLD/" && cp "$SRC" "$OLD/ExampleMain.cpp" || { start; die "backup failed; trainer restarted unchanged"; }
rollback() {
	echo "rolling back: $1"; if running; then "$REPO/tools/trainerctl" stop; fi
	cp "$OLD/ExampleMain.cpp" "$SRC"; for f in GigaLearnBot libGigaLearnCPP.so GigaLearnRLBot; do cp "$OLD/$f" "$B/$f"; done
	start; exit 1
}
sed -i -E "s/^(\tcfg\.ppo\.goalCriticShort\.beta = )0\.1935f;/\10.258f;/; s/^(\tcfg\.ppo\.goalCriticShort\.mainScale = )0\.8065f;/\10.742f;/" "$SRC"
grep -q -F "cfg.ppo.goalCriticShort.beta = 0.258f;" "$SRC" && grep -q -F "cfg.ppo.goalCriticShort.mainScale = 0.742f;" "$SRC" || rollback "config edit failed"
nice cmake --build "$B" -j8 > "$OLD/build.log" 2>&1 || rollback "build failed (see $OLD/build.log)"
start || rollback "start failed"
for i in $(seq 1 60); do
	sleep 5; L="$(readlink -f "$REPO/run_logs/latest.log")"
	grep -q 'CRASH: exit' "$L" && rollback "crash after the switch"
	if running && [ "$(grep -c 'Total Timesteps' "$L")" -ge 12 ] && python3 -I -c "
import json,sys
m=json.load(open('$LIVE/metrics_latest.json'))['m']
sys.exit(0 if abs(m.get('GoalCriticShort/Main Scale',0)-0.742)<1e-3 and m.get('GoalCriticShort/Blend BetaEff',0)>0 else 1)"; then
		echo "SWITCHED: short goal critic at 20% (log $L); copy before the switch: $FORK; previous binaries: $OLD"; exit 0
	fi
done
rollback "the new mix was not confirmed within 5 minutes"
