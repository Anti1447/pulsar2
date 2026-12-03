#!/usr/bin/env bash
# Control arm of the short goal critic experiment (docs/EXPERIMENT_SHORT_GOAL_CRITIC.md, "Control arm").
#   tools/control_arm.sh check             # read only: is everything in place?
#   tools/control_arm.sh start             # park the mix lineage, run 1B steps from the fork copy with the mix OFF
#   tools/control_arm.sh finish keep       # mix better: park the control lineage, resume the mix lineage with the new mix
#   tools/control_arm.sh finish control    # mix worse or the same: the control lineage keeps training with the old mix (nothing moves)
# Full folders are moved or copied; nothing is deleted. Run each step only when the one before has finished.
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
B="$REPO/build"; LIVE="$B/checkpoints_pulsar3"; FORK="$B/checkpoints_pulsar3_fork_criticmix"
MIX="$B/checkpoints_pulsar3_arm_mix"; CTRL="$B/checkpoints_pulsar3_arm_control"; F=15156554837
die() { echo "error: $*" >&2; exit 1; }
running() { for p in /proc/[0-9]*/exe; do case "$(readlink "$p" 2>/dev/null)" in "$B/GigaLearnBot"*) return 0;; esac; done; return 1; }
newest() { ls -1 "$1" | grep -E '^[0-9]+$' | sort -n | tail -n1; }
stop_trainer() { if running; then "$REPO/tools/trainerctl" stop; fi; running && die "trainer still running"; return 0; }
set_mix() { # $1 = on | off
	local beta scale; if [ "$1" = on ]; then beta=0.161f; scale=0.84f; else beta=0.f; scale=1.f; fi
	sed -i -E "s/^(\tcfg\.ppo\.goalCriticShort\.beta = )[0-9.]+f;/\1$beta;/; s/^(\tcfg\.ppo\.goalCriticShort\.mainScale = )[0-9.]+f;/\1$scale;/" "$REPO/src/ExampleMain.cpp"
	grep -q -F "cfg.ppo.goalCriticShort.beta = $beta;" "$REPO/src/ExampleMain.cpp" || die "could not set beta"
	grep -q -F "cfg.ppo.goalCriticShort.mainScale = $scale;" "$REPO/src/ExampleMain.cpp" || die "could not set mainScale"
}
build_and_start() {
	local n=19; while [ -e "$REPO/build-uneven/switch/old$n" ]; do n=$((n+1)); done
	mkdir -p "$REPO/build-uneven/switch/old$n"; cp "$B/GigaLearnBot" "$B/libGigaLearnCPP.so" "$B/GigaLearnRLBot" "$REPO/build-uneven/switch/old$n/"
	echo "previous binaries: build-uneven/switch/old$n"
	nice cmake --build "$B" -j8
	(cd "$B" && ../tools/run_trainer.sh --detach -- ./GigaLearnBot --pulsar3)
}
case "${1:-}" in
check)
	echo "fork copy newest : $(newest "$FORK") (expected $F)"; echo "live newest      : $(newest "$LIVE")"
	echo "mix parked       : $([ -e "$MIX" ] && echo yes || echo no)    control parked: $([ -e "$CTRL" ] && echo yes || echo no)"
	grep -E "cfg\.ppo\.goalCriticShort\.(beta|mainScale) =" "$REPO/src/ExampleMain.cpp"
	running && echo "trainer          : running" || echo "trainer          : stopped"; df -h "$B" | tail -1 ;;
start)
	[ "$(newest "$FORK")" = "$F" ] || die "fork copy is not at $F"
	[ ! -e "$MIX" ] && [ ! -e "$CTRL" ] || die "an arm folder already exists"
	[ "$(newest "$LIVE")" -ge 16156554837 ] || die "the mix arm has not reached F + 1B (newest $(newest "$LIVE"))"
	stop_trainer
	mv "$LIVE" "$MIX"
	cp -a "$FORK" "$LIVE"
	# the control gets its own wandb run (the fork's run already holds later steps): drop only the run id, as on a fresh run
	python3 -I - "$LIVE/$F/RUNNING_STATS.json" <<'PY'
import json, sys
p = sys.argv[1]; j = json.load(open(p)); j.pop('run_id', None); json.dump(j, open(p, 'w'), indent=4)
PY
	set_mix off
	build_and_start
	echo "control arm started from $F with the mix OFF; it ends at 16156554837" ;;
finish)
	case "${2:-}" in keep|control) ;; *) die "finish needs keep or control";; esac
	[ -e "$MIX" ] && [ ! -e "$CTRL" ] || die "expected a parked mix arm and no parked control arm"
	[ "$(newest "$LIVE")" -ge 16156554837 ] || die "the control arm has not reached F + 1B (newest $(newest "$LIVE"))"
	if [ "$2" = control ]; then
		grep -q -F "cfg.ppo.goalCriticShort.beta = 0.f;" "$REPO/src/ExampleMain.cpp" || die "config is not on the old mix"
		running || die "the control lineage is not running; start it with: cd build && ../tools/run_trainer.sh --detach -- ./GigaLearnBot --pulsar3"
		echo "control lineage continues with the old mix; the mix lineage stays parked in $MIX"
	else
		stop_trainer
		mv "$LIVE" "$CTRL"
		mv "$MIX" "$LIVE"
		set_mix on
		build_and_start
		echo "mix lineage resumed with the new mix; the control lineage is parked in $CTRL"
	fi ;;
*) sed -n '2,8p' "$0"; exit 2 ;;
esac
