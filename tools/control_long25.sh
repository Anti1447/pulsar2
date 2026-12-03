#!/usr/bin/env bash
# Comparison run for the 25% long goal critic (user-approved "auto start at 22.6B", 2026-11-30, docs/EXPERIMENT_LONG_CRITIC_CONTROL.md).
#   tools/control_long25.sh check          # read only
#   tools/control_long25.sh start          # at >= 22.6B: park the 25% lineage, train the previous mix from the saved 21.615B copy
#   tools/control_long25.sh finish keep25  # ONLY on the user's decision: park the control lineage, resume the 25% lineage
# Full folders are moved or copied; nothing is deleted. Run with no timeout (start/finish stop and rebuild).
set -uo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
B="$REPO/build"; LIVE="$B/checkpoints_pulsar3"; FORK="$B/checkpoints_pulsar3_fork_long25"; F=21614731346
ARM="$B/checkpoints_pulsar3_arm_long25"; CTRL="$B/checkpoints_pulsar3_arm_control25"; H="$B/h2h_long25"; SRC="$REPO/src/ExampleMain.cpp"
die() { echo "error: $*" >&2; exit 1; }
running() { for p in /proc/[0-9]*/exe; do case "$(readlink "$p" 2>/dev/null)" in "$B/GigaLearnBot"*) return 0;; esac; done; return 1; }
newest() { ls -1 "$1" | grep -E '^[0-9]+$' | sort -n | tail -n1; }
start_trainer() { (cd "$B" && ../tools/run_trainer.sh --detach -- ./GigaLearnBot --pulsar3); }
FN='/^static void ConfigurePulsar3(LearnerConfig& cfg) {/,/^}/'   # only this function: other configs also set goalCritic.beta
has() { grep -q -F -- "$1" <<<"$(sed -n "${FN}p" "$SRC")"; }   # no pipe: grep -q would trip pipefail
set_mix() { # old | new
	local scale beta; if [ "$1" = old ]; then scale=0.742f; beta=0.25f; else scale=0.6695f; beta=0.3225f; fi
	sed -i -E "/^static void ConfigurePulsar3\(LearnerConfig& cfg\) \{/,/^\}/ { s/^(\tcfg\.ppo\.goalCriticShort\.mainScale = )[0-9.]+f;/\1$scale;/; s/^(\tcfg\.ppo\.goalCritic\.beta = )[0-9.]+f;/\1$beta;/; }" "$SRC"
	has "cfg.ppo.goalCriticShort.mainScale = $scale;" && has "cfg.ppo.goalCritic.beta = $beta;" && has "cfg.ppo.goalCriticShort.beta = 0.258f;"
}
backup() { n=26; while [ -e "$REPO/build-uneven/switch/old$n" ]; do n=$((n+1)); done; OLD="$REPO/build-uneven/switch/old$n"
	mkdir -p "$OLD" && cp "$B/GigaLearnBot" "$B/libGigaLearnCPP.so" "$B/GigaLearnRLBot" "$OLD/" && cp "$SRC" "$OLD/ExampleMain.cpp"; }
restore_build() { cp "$OLD/ExampleMain.cpp" "$SRC"; for f in GigaLearnBot libGigaLearnCPP.so GigaLearnRLBot; do cp "$OLD/$f" "$B/$f"; done; }
confirm() { # $1 = steps the log must pass, $2 = main scale, $3 = lt|gt for the long/short injected ratio against 1.08
	for i in $(seq 1 "${CONFIRM_TRIES:-90}"); do
		sleep 5; L="$(readlink -f "$REPO/run_logs/latest.log")"
		grep -q 'CRASH: exit' "$L" && return 1
		running && [ "$(grep -c 'Total Timesteps' "$L")" -ge 12 ] && python3 -I -c "
import json,sys
m=json.load(open('$LIVE/metrics_latest.json'))['m']
s=m.get('GoalCriticShort/Injected Abs Mean',0); r=m.get('GoalCritic/Injected Abs Mean',0)/s if s else 0
ok=m.get('Total Timesteps',0)>$1 and abs(m.get('GoalCriticShort/Main Scale',0)-$2)<1e-3 and (0<r<1.08 if '$3'=='lt' else r>1.08)
sys.exit(0 if ok else 1)" && return 0
	done; return 1
}
case "${1:-}" in
check)
	echo "fork copy newest : $(newest "$FORK") (expected $F)"; echo "live newest      : $(newest "$LIVE")"
	echo "25% parked       : $([ -e "$ARM" ] && echo yes || echo no)    control parked: $([ -e "$CTRL" ] && echo yes || echo no)"
	sed -n "${FN}p" "$SRC" | grep -E "cfg\.ppo\.(goalCriticShort\.(beta|mainScale)|goalCritic\.beta) ="
	running && echo "trainer          : running" || echo "trainer          : stopped"; df -h "$B" | tail -1 ;;
start)
	[ "$(newest "$FORK")" = "$F" ] || die "fork copy is not at $F"
	[ ! -e "$ARM" ] && [ ! -e "$CTRL" ] || die "an arm folder already exists"
	[ "$(newest "$LIVE")" -ge 22575000000 ] || die "the 25% arm is not at about 22.6B yet (newest $(newest "$LIVE"))"
	has "cfg.ppo.goalCriticShort.mainScale = 0.6695f;" && has "cfg.ppo.goalCritic.beta = 0.3225f;" || die "config is not at the 25% mix"
	running || die "trainer is not running (stopped by the user?); not starting the comparison"
	"$REPO/tools/trainerctl" stop; running && die "trainer did not stop"
	E="$(newest "$LIVE")"
	[ "$E" -ge 22600000000 ] || { start_trainer; die "stopped at $E, short of 22.6B; trainer restarted unchanged, try again later"; }
	backup || { start_trainer; die "backup failed; trainer restarted unchanged"; }
	mkdir -p "$H" && cp -a "$LIVE/$E" "$H/mix_$E" && echo "$E" > "$H/END" || { start_trainer; die "could not save the end checkpoint; trainer restarted unchanged"; }
	mv "$LIVE" "$ARM" || { start_trainer; die "could not park the 25% lineage; trainer restarted unchanged"; }
	rollback() { echo "rolling back: $1"; if running; then "$REPO/tools/trainerctl" stop; fi
		[ -e "$LIVE" ] && mv "$LIVE" "${CTRL}_failed_$(date +%Y%m%d%H%M%S)"; mv "$ARM" "$LIVE"; restore_build; start_trainer; exit 1; }
	cp -a "$FORK" "$LIVE" || rollback "could not copy the fork"
	# the control gets its own wandb run (the fork's run already holds later steps): drop only the run id
	python3 -I - "$LIVE/$F/RUNNING_STATS.json" <<'PY' || rollback "could not edit the run id"
import json, sys
p = sys.argv[1]; j = json.load(open(p)); j.pop('run_id', None); json.dump(j, open(p, 'w'), indent=4)
PY
	set_mix old || rollback "config edit failed"
	nice cmake --build "$B" -j8 > "$OLD/build.log" 2>&1 || rollback "build failed (see $OLD/build.log)"
	start_trainer || rollback "start failed"
	confirm 21616000000 0.742 lt || rollback "the previous mix was not confirmed in the control run"
	systemd-run --user --unit=pulsar3-control25-watch --collect "$REPO/tools/control_long25_watch.sh" || echo "WARNING: watcher not started; run tools/control_long25_watch.sh by hand"
	echo "STARTED: control run (previous mix) from $F; it ends at $E; 25% lineage parked in $ARM; previous binaries $OLD" ;;
finish)
	[ "${2:-}" = keep25 ] || die "only 'finish keep25' is needed (to keep the previous mix, leave the control run training)"
	[ -e "$ARM" ] && [ ! -e "$CTRL" ] || die "expected a parked 25% lineage and no parked control lineage"
	[ -e "$H/END" ] && ls -d "$H"/control_* >/dev/null 2>&1 || die "the control end checkpoint has not been saved yet"
	if running; then "$REPO/tools/trainerctl" stop; fi; running && die "trainer did not stop"
	backup || { start_trainer; die "backup failed"; }
	mv "$LIVE" "$CTRL" && mv "$ARM" "$LIVE" || die "could not swap the folders; check $LIVE, $ARM, $CTRL"
	rollback() { echo "rolling back: $1"; if running; then "$REPO/tools/trainerctl" stop; fi; mv "$LIVE" "$ARM"; mv "$CTRL" "$LIVE"; restore_build; start_trainer; exit 1; }
	set_mix new || rollback "config edit failed"
	nice cmake --build "$B" -j8 > "$OLD/build.log" 2>&1 || rollback "build failed (see $OLD/build.log)"
	start_trainer || rollback "start failed"
	confirm "$(cat "$H/END")" 0.6695 gt || rollback "the 25% mix was not confirmed"
	echo "RESUMED: 25% lineage; control lineage parked in $CTRL" ;;
*) sed -n '2,6p' "$0"; exit 2 ;;
esac
