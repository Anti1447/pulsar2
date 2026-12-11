# Lessons learned (SIM memory)

Started 2026-11-27. Format adapted from **Self-Improvement Memory (SIM)**, "Self-Improvement Memory Enables Continual
Recursive Self-Improvement", Yu et al., arXiv:2611.18856. In the paper SIM is a JSON memory read by an agent that edits a
harness; here it is a Markdown file about changes to this repo and its training runs. The adaptation is ours.

Each **problem** is one root-cause hypothesis plus every **attempt** made against it: what changed and why, what was predicted,
what was observed, and where it happened.

## Rules

1. **Read the whole file** before proposing a change to training, rewards, run configuration or ops.
2. **Cite a problem** (`P#`) for each proposal, or open a new one when no existing root cause explains the failure.
3. **Write the prediction before the result is known** (metric, expected range, when to look).
4. **Record every attempt that was actually applied**, including ones that failed, regressed or stayed unclear. Options that
   were only discussed do not go in.
5. **Append, never rewrite history.** Later findings go in a new attempt or a dated note. Merge two problems only if their root
   cause is the same, keeping both histories.
6. **Past entries are experience, not orders.** Retry a tested direction only with new evidence. Give a lesson less weight when
   the setting differs (other lineage, engine, tick skip or opponent mix).
7. Mark `backfilled` when the entry was written after the outcome was known. `unverified` and `confounded` are valid results.

`docs/REWARD_CHANGE_LOG.md` stays the per-change log for rewards; this file groups changes by cause.

### Template

```
## P# Short name
Root cause (hypothesis): ...
Status: open | holding | resolved | refuted

### P#.A# date, steps
- What and why:
- Predicted:
- Observed:            (fixed / missed)
- Applied: yes         Backfilled: no
- Provenance: run, engine, tick skip, evidence file
```

---

## P1 Freed models keep their GPU memory
Root cause: `Model` created an optimizer and `~Model` never deleted it; the optimizer holds the parameters.
Status: resolved for the main leak; a small rise is unexplained.

### P1.A1 2026-11-27 12:42, 9.007B
- What and why: `~Model` deletes `optim`, copying disabled. In-use memory had grown 1.66 to 6.76 GB in 11.4 h (about 49 MB per
  25M steps, matching two freed policy copies of about 24 MB); the same climb is in logs from 2026-11-20 on.
- Predicted: rise per removal cycle settles near zero after about 10 cycles.
- Observed: cycles 1-4 still rose 52-163 MB (earlier runs rose more at startup too). Cycles 5-12: 2.095 to 2.147 GB, about
  7 MB per cycle. `GPU/Peak Reserved` 18.8 GB before, about 14 GB after, with brief spikes up to 17.9 GB (cause not examined).
- Applied: yes. Backfilled: no. Test: `tests/test_model_free.cpp` failed before, passed after; 645/645; CPU smoke ran clean.
- Provenance: Pulsar3, `run_logs/train-20261127-010123.log` and `train-20261127-124239.log`.
- Lesson: chart `GPU/Allocated GB` across a long run. Growth that matches (events x object size) identifies the owner.

## P2 A bare event reward pays a motion that has no required outcome
Root cause: the wavedash detector paid every landing after an airborne flip, so a repeatable wall dash earned income without
ball play or progress.
Status: holding.

### P2.A1 RocketGPU trial `stage4`, weight 10, fresh, tick 4
- What and why: wavedash push.
- Predicted: not recorded.
- Observed: about 10% of car decisions paid; a wall-dash loop about every 0.2 s. The same policy paid 10.2% on RocketSim v3,
  so the GPU engine is not the cause. No fresh CPU run at weight 10 exists, so that CPU training would find the loop is untested.
- Applied: yes. Backfilled: yes. Provenance: `docs/reward_scenarios/WavedashReward_2026-11-26.md`.

### P2.A2 2026-11-26, 5.462B, Pulsar3 weight 10 to 12
- What and why: user wanted more wavedash use.
- Predicted: more wavedash use; watch `Wavedash/Per Episode` and the 1v1 gauntlet.
- Observed: not separable; the same restart added uneven arenas (P4).
- Applied: yes. Backfilled: no.

### P2.A3 2026-11-26, `WavedashReward` replaced by `WavedashGainReward` 20
- What and why: pay only speed gained over the best energy of the previous second, +25% toward the ball. User: wavedashes are
  worth farming when they move the bot productively.
- Predicted: reward share under 5% with speed steady or rising; suspicious over 15% or touch ratio falling.
- Observed (to 2026-11-27 15:00): share mostly 0.05-0.15%, single readings near 1.9%; car speed readings about 1,150-1,380
  against a baseline of 1,197. Touch ratio not checked. Confounded with the CarEnergy changes (P3). Offline, the farming bot's
  pay fell to about 1/30 per decision. A policy trained against the new term has not been shown unable to farm it.
- Applied: yes. Backfilled: no. Provenance: `docs/reward_scenarios/WavedashGainReward_2026-11-26.md`.

Audit 2026-11-27 22:00 (CPU replay, v3, tick 4, 921,600 sampled decisions each; 10.100B against 10.670B): the reward share rose
from about 0.2% to 1.4% over 10.2-10.7B. Gain payments per decision 0.00011 to 0.00178, mean value 0.58 to 0.87, on the floor
94% to 99%, another payment within 2 s 2% to 15%, straightness between those 0.98 to 0.99, loops (straightness under 0.5) 0.0%
to 0.1%. Ball touched within 3 s after a payment 54.7% against 46.4% after any decision (correlation, not cause). No wall-dash
loop found. Tool: `tests/test_wavedash_audit.cpp`.

Second audit 2026-11-28 00:55 (same replay, 11.100B, weight 15 since 10.73B): payments per decision 0.0041 (10.67B: 0.0018),
mean value 0.83, floor 99.5%, another payment within 2 s 25%, straightness 0.99, loops 0.0%. Ball touched within 3 s after a
payment 39.6% against 44.4% after any decision (10.67B: 54.7% against 46.4%), so the link to ball play weakened. Speed at
payment 1,705 against 1,377 overall; training car speed stayed about 1,260-1,280. `Wavedash/Total` (all wavedash landings, not
the reward) mean per iteration about 400 at 10.0-10.5B to about 3,600 at 10.9-11.1B; its earlier step (about 90 to 320) is at
iteration 13,500, about 4.97-5.19B (Phase B, 5.0B). Share readings reached 5.1% (average about 3.9%). No farming loop found.

### P2.A4 2026-11-28, about 11.14B, WavedashGain weight 15 to 10, ball bonus 25% to 40%
- What and why: user, after the 11.100B audit.
- Predicted: by 11.5B, reward share 2-3% (from 4.0%); in the same CPU replay, ball touch within 3 s after a payment at or above
  the any-moment rate (39.6% against 44.4% before). Guard: car speed 1282 and touch ratio 0.0057 not clearly down, loops stay
  near 0%.
- Observed (11.5B; training 11.15-11.50B and a CPU replay at 11.500B): share 2.8% mean, 2.4% over the last 0.1B (met); speed
  1290 and touch ratio 0.0059, last 0.1B 0.0062 (guard held); loops 0.0% (met). Ball touch within 3 s after a payment 42.3%
  against 44.3% after any decision (missed: still below, gap narrowed from 4.8 to 2.0 points). Dash frequency unchanged
  (payments per decision 0.0041, `Wavedash/Total` about 3,700 per iteration), mean value 0.83 to 0.89, floor 99.4%,
  straightness 0.99, speed at payment 1,723 against 1,379 overall.
- Applied: yes. Backfilled: no. Overlaps P3.A3, P10.A1, P11.A1.

### P2.A5 2026-11-28, about 13.318B, WavedashGain 10 to 7.5
- What and why: user. Share had been about 3.3% against the 2-3% target of P2.A4.
- Predicted: by 13.8B, share under 2% (also diluted by the higher energy weight); speed not down.
- Observed: pending.
- Applied: yes. Backfilled: no.

## P3 One shaping term dominates the reward mix
Root cause (hypothesis): `CarEnergyPotentialReward` takes most of |weight x reward|, diluting other terms.
Status: open (what share is best is unknown).

### P3.A1 2026-11-26, weight 75 to 25
- What and why: about 61% of the first reward-share reading.
- Predicted: other shares rise; watch speed, wavedash rate, gauntlet.
- Observed: car speed read about 4% lower; cause not established.
- Applied: yes. Backfilled: no.

### P3.A2 2026-11-26 23:57, about 6.402B, weight 25 to 50
- What and why: middle value (user).
- Predicted: watch shares, speed, gauntlet.
- Observed (to 2026-11-27): share about 45-55%; speed readings about 1,150-1,380. Confounded with P2.A3 and continued training.
- Applied: yes. Backfilled: no.

### P3.A3 2026-11-27, about 10.723B, weight 50 to 32
- What and why: user wants the share near 40% (was 51.8%). 32 is the weight that gives 40% if other terms' pay stays put.
- Predicted: by 11.2B, share 37-43%; `Player/Speed` (baseline 1255) down by under 5%; touch ratio (0.0058), ratings
  (1253 / 544 / 490) and gauntlet (Nexto 1v1 33.4%, 10 checks) not clearly down.
- Observed: Early read at 11.14B (0.41B in; cut before 11.2B by P2.A4): share 39.2%, speed 1282, touch ratio 0.00565, ratings
  1246 / 548 / 488, Nexto 1v1 42.7% (9 checks) against 33.4%. Within the prediction so far.
- Applied: yes. Backfilled: no. Overlaps P10.A1 (same restart).

### P3.A4 2026-11-28, about 13.318B, CarEnergy 32 to 75 (with P2.A5 and P12.A1)
- What and why: user. Back to the weight used before 2026-11-26, when its share was about 61%.
- Predicted: by 13.8B, share about 60-65% and goal share down from 12.3% to about 8%; `Player/Speed` level or up (1304).
  Guard: touch ratio 0.0067, ratings 1254 / 594 / 527, Nexto 1v1 34.1% (10 checks), all-bot 2v2 9.6% and 3v3 5.4% not clearly
  down. Risk: play drifts toward energy collection; the 61% share before was judged to dilute other terms.
- Observed: pending.
- Applied: yes. Backfilled: no.

### Attempt 2026-11-29 11:42, 17.306B (P3): car energy weight 25 to 35 (boost scale 1.5)
- What and why: user. Same restart as the spacing-penalty removal (P10), so the two are confounded.
- First reading: reward share about 53% (about 40% before). Baseline 17.285B: boost 31.0 / 27.1 / 24.2, gauntlet four bots 36.1%,
  Pulsar2 26.0%, 2v2 16.9%, 3v3 9.4%; Nexto last 8 50.7 / 42.7 / 28.3%.
- Predicted by 0.5B: speed and boost up; gauntlet not down more than 2 points; one term holding about half of the reward share is
  the P3 pattern, so watch goals and touches.
- Observed: pending. Applied: yes. Backfilled: no. Revert: 25 (`build-uneven/switch/old22`).

## P4 1v1 gauntlet fell after team play was added
Root cause (hypothesis, not isolated): training exposure moved away from 1v1 (Phase B, then 15% uneven arenas).
Status: open.

### P4.A1 2026-11-26, Phase B at 5.003B, uneven arenas at 5.462B
- What and why: team play, then 2v1 / 3v1 / 3v2 (user).
- Predicted: not recorded as a number.
- Observed: 1v1 four-bot win rate about 28.6% to 14%; team modes rose from about 0 to a few percent. By 9.0-9.5B the 4-check
  average was about 17-21%. A revert rule was proposed and the user declined it.
- Applied: yes. Backfilled: yes.

## P5 A run comparison that differs in more than the thing under test
Root cause: engine, speed and training results get mixed unless steps and the playing engine are matched.
Status: holding (method works; the cause of the gap is unknown).

### P5.A1 2026-11-26, CPU run against RocketGPU run
- What and why: head-to-head on both engines with mirror controls, then a matched-step sweep.
- Predicted: not recorded.
- Observed: at 2B the CPU bot won 762-57 (argmax, CPU engine) and 795-50 on RocketGPU, so the result is not engine bias. The
  GPU run led at 200-600M step pairs; the CPU run led from 700M. About 66k against 100k steps/s.
- Applied: yes. Backfilled: yes. Provenance: `docs/ROCKETGPU_TRIAL_STAGE4_PREP.md`.

## P6 Reporting from one noisy or misread value
Root cause: log values read without checking their format or spread.
Status: holding.

### P6.A1 2026-11-26/27, corrections made
- What happened: a car-speed slide was overstated from one reading. Uneven ratings were reported wrong: the log line
  `> 1v2 = X (delta)` shows the previous value, so current = X + delta.
- Observed fix: report averages beside single readings; `tools/pulse.py` for status.
- Applied: yes. Backfilled: yes.

## P7 Side jobs on the one GPU disturb the live trainer
Root cause: the trainer, tests, test-loaded bots and games share GPU memory.
Status: open.

### P7.A1 2026-11-26
- What happened: smoke tests slowed Pulsar3 to about 4k steps/s. A packaged-bot test load coincided with a `CUDA error: unknown
  error` crash; other such crashes happened without one. Cause unconfirmed.
- Applied since: build and test in `build-uneven/`, smoke on CPU (2026-11-27).
- Observed: no crash on 2026-11-27 through 15:00. Too short, and other things changed, to credit the practice.
- Backfilled: yes.

### P7.A2 2026-11-26, light mode for gaming
- What and why: `tools/light.sh` lowers compute share and minibatch size.
- Predicted: the game runs acceptably.
- Observed: missed; the user found GPU memory near 100%. A restart freed memory. P1 probably contributed (not proven).
- Applied: yes. Backfilled: yes. Lesson: find which resource is short before choosing the throttle.

### P7.A3 2026-11-27 15:25, WSL restart with light mode on
- What and why: WSL RAM stayed high in light mode (user). Restart WSL from a Windows script; `autoMemoryReclaim=dropCache` made
  explicit (already the documented default).
- Predicted: modest gain, a few GB, because the trainer needs its RAM again and the cache rebuilds.
- Observed: restart and trainer start worked unattended. WSL's Windows memory 16.2 GB before, 6.6 GB at boot, 15.5 GB after 5
  minutes; cache 9.0 to 4.5 GB. Lasting gain so far under 1 GB.
- Applied: yes. Backfilled: no.

### P7.A4 2026-11-27 21:50, second WSL restart (light mode on, game starting)
- What and why: same as P7.A3.
- Predicted: about 5 GB of PC RAM freed for a while, then creeping back.
- Observed at 21:55: restart and trainer start unattended. WSL's Windows memory 15.6 GB before, 15.8 GB after; PC 30 to 28 GB
  used with Rocket League (3.6 GB) now running; cache inside WSL 9.2 to 4.6 GB. First attempt would have been skipped: the
  previous run's hidden script held the shared log open (fixed with one log per run, found before the shutdown time).
- Applied: yes. Backfilled: no.

---

## P8 Bot picks up less boost than wanted
Root cause (hypothesis, not measured): the pickup term is a small part of the reward mix (about 1.4% share).
Status: open.

### P8.A1 2026-11-27, about 9.619B, GuardedPickupBoost 6 to 8
- What and why: user wants more boost pickup.
- Predicted: by 10.0B, reward share about 1.8%, `Player/Boost` level or up (baseline 20.8), speed (1203) and touch ratio
  (0.0057) not clearly down. A small effect or none is plausible.
- Observed: pending.
- Applied: yes. Backfilled: no.
- Provenance: Pulsar3, tick 4, `docs/REWARD_CHANGE_LOG.md`. Starts in light mode.

- Note 2026-11-29 (measurement, no change): the Player/Boost step down from about 30 to 21 at 5.0B is when Phase B added team
  modes to the average. CPU replay from kickoffs (`tests/test_boost_by_mode.cpp`), mean boost 1v1 / 2v2 / 3v3: v1.0.1 (4.49B)
  25.5 / 11.1 / 8.6 (never trained on teams); v1.0.12 (15.18B) 24.6 / 16.5 / 12.1. So 1v1 boost held; teams are the low ones,
  and in the 342/341/341 fleet they are about 83% of player rows. The training average (about 22) is higher than the replay
  because reset states hand out boost.

### Attempt 2026-11-29 about 01:58, 15.60B (P8): car energy boost scale 1.5
- What and why: user, target average boost above 35. Per-mode stats added the same restart.
- First reading (one iteration, before any learning effect): boost 1v1 30.6, 2v2 19.9, 3v3 15.7; under-10 share 44 / 62 / 68%.
- Predicted by 16.1B: boost 1v1 +2 to +5, teams +1 to +4; speed down 10-40; gauntlet all-mode not more than 2 down from four bots
  28.8, Pulsar2 30.2, 2v2 14.7, 3v3 7.9. 35 overall not expected. Confounded with the 23:51 changes (boost pickup 8 to 10 etc.).
- Observed at 16.1B (0.3B windows against 15.30-15.60B, first reading 2026-11-29 10:32): boost against the first 30 rows after the
  switch: 1v1 30.6 to 30.3 (predicted +2 to +5: not met), 2v2 24.0 to 24.9 and 3v3 20.3 to 21.4 (small end or just under). Speed
  +16 (predicted down: not met). Gauntlet all-mode +1.0 (guard met). At 17.24B: boost 31.4 / 27.1 / 23.6, overall 22.3 to 26.1,
  gauntlet all-mode +2.5, Nexto 1v1 +7.8, mean rating +42, speed +36. The first-30 readings already include 0.2B of learning, and
  the 23:51 changes overlap, so nothing here isolates the scale.
- Applied: yes. Backfilled: no. Revert: scale 1 (`build-uneven/switch/old20` binaries).

## P9 Bot loses most kickoffs
Root cause (hypothesis, not measured): kickoff play is under-practised (kickoffs were 20% of arena resets, and a smaller share
of training steps).
Status: open.

### P9.A1 2026-11-27, about 10.13B, KickoffState share 0.20 to 0.25
- What and why: user asked for a few more kickoff resets. Pulsar3 only; the other four reset slices go 0.20 to 0.1875 each.
- Predicted: by 10.6B, gauntlet 1v1 first touch for us up from 21.2% (8 checks, 9.78-10.11B; against Nexto 2.5%, GalactusV2 0%,
  ChronosV2 4.9%, Dice 0%, Pulsar2 98.8%) and bots' training kickoff first touch down (Nexto 68.8%, GalactusV2 65.3%,
  ChronosV2 63.9%). A small effect or none is plausible. Guard: touch ratio (0.0058), gauntlet win rates and ratings
  (1213 / 512 / 426) not clearly down.
- Observed (10.14-10.60B, 10 gauntlet checks against the 10 before): missed. Our 1v1 first touch 21.1% to 17.5% (Pulsar2 99.1
  to 79.4, ChronosV2 4.3 to 8.0, Nexto 2.0 to 0.2). Guards held: four-bot win rate 18.1 to 17.7%, touch ratio 0.0058 to
  0.0060, ratings 1209/508/423 to 1227/531/457 (not attributable; overlaps P8.A1). The training-side bot first-touch panels
  barely move (look cumulative) and were not used. User kept 25%.
- Applied: yes. Backfilled: no.
- Provenance: Pulsar3, tick 4, `EnvCreateFunc` reset mix. Overlaps P8.A1 (boost weight, about 0.5B earlier).

### P9.A2 2026-12-07, staged at 42.08B, applied at about 42.5B, KickoffState 0.25 to 0.20, RandomState 0.1875 to 0.2375
- What and why: user-approved. Kickoff play is no longer the weak spot (Nexto goals against within 5 s 0.15%), while
  random-start gauntlets ran 8-12 points under kickoff ones over 40.9-42.0B (five non-retired bots, draws half: random
  about 38-44 / 35-45 / 26-41 vs kickoff 48-53 / 41-52 / 37-48 in 1v1/2v2/3v3). P9.A1's raise missed its prediction.
- Predicted (written before the change): over the 5 random-start checks after the restart, 3v3 non-retired win share
  averages >= 3 points above the 5 checks before it (about 33%). Guards: kickoff non-retired win share not down more than
  3 points per mode, Nexto kickoff goals against within 5 s under 2%. Revert: kickoffShare 0.25f, randomExtra 0.f.
- Baseline (recorded 42.545B, before the restart; non-retired bots, i.e. all but Nexto, draws as half): random-start
  checks 42.078 / 42.173 / 42.267 / 42.361 / 42.453B, 3v3 34.4 / 31.4 / 29.7 / 32.0 / 39.1 = **33.3%** (wins only 30.2%),
  so the prediction needs >= 36.3%. 1v1 42.9%, 2v2 42.0%. Kickoff guard baseline, last 5 checks 42.314-42.498B:
  52.8 / 45.5 / 39.9 (1v1 / 2v2 / 3v3); guard = not below 49.8 / 42.5 / 36.9. Nexto goals against within 5 s 0.15%.
  Caveat: the last baseline check (39.1) is the highest of the run, so regression to the mean works against the prediction.
- Kickoff guard scored at 42.826B (5 kickoff checks after the switch, 42.591-42.781B): 50.3 / 44.9 / 39.0 vs floors
  49.8 / 42.5 / 36.9, HELD (1v1 only 0.5 clear; per check 1v1 47.8-53.1, 3v3 35.9-41.8). Nexto goals against within 5 s 0.15%.
- Observed (main prediction, scored 2026-12-07 on all 5 random-start checks after the switch, all on RocketSim 0.3.5):
  checks 42.637 / 42.733 / 42.832 / 42.924 / 43.015B, 3v3 non-retired (draws half) 32.7 / 32.5 / 34.5 / 37.2 / 39.1 =
  **35.2% vs 36.3% needed: MISSED by 1.1** (+1.9 over the 33.3 baseline, not +3). The checks rose steadily (32.5 -> 39.1),
  so the change may still be working, but the pre-registered window missed. 1v1 42.1 (baseline 42.9), 2v2 40.7 (baseline
  42.0). Guards held (kickoff 50.3 / 44.9 / 39.0 vs floors; Nexto 5 s goals 0.15%). Kept (no revert: guards held and the
  trend is up). Not re-scorable cleanly from here: the engine moved to RocketSim 0.4.0 at 43.051B.
- Lesson: a reset-mix shift of 5 points moves random-start skill slowly; five checks (~0.5B) were too short a window for a
  +3 prediction, and the baseline's top check (39.1) set a high bar. Next time pre-register the slope, not a 5-check mean.

## P10 Teammates crowd and bump each other
Root cause (hypothesis, not measured): nothing penalizes a same-team bump (the bump callback ignores teammates), and the only
related term, `TeammateSpacingPenalty`, is small.
Status: open.

### P10.A1 2026-11-27, about 10.723B, spacing penalty 2 to 3
- What and why: user wants fewer teammate bumps; +50% on the distance penalty.
- Predicted: by 11.2B, spacing penalty raw pay per decision shrinks in size (reward/decision / weight; baseline reward/decision
  -0.04212 at weight 2), 2v2 (8.1%) and 3v3 (4.5%) gauntlet not clearly down. Bumps themselves are not measured.
- Observed: Early read at 11.14B: spacing reward/decision -0.0423 at weight 3 against -0.0421 at weight 2, so pay per unit weight fell
  about a third (as predicted); 2v2 7.9% against 8.1%, 3v3 4.3% against 4.5% (9 against 10 checks), level.
- Applied: yes. Backfilled: no. Overlaps P3.A3.

### Attempt 2026-11-29, 17.306B (P10, reversed): teammate spacing penalty removed
- What and why: user saw bots stop moving on defence and suspects they avoid the penalty instead of saving. Not measured. The code
  pays up to -1 x 1.5 per step (-45 per second at full overlap) when a teammate is within 1000 uu (2v2) or 1500 uu (3v3), outside
  kickoff, including in front of goal, so the mechanism is plausible. BallProximityPotential's crowding discount stays.
- Baseline 17.285B (gauntlet last 4 / Nexto last 8): 2v2 16.9 / 42.7%, 3v3 9.4 / 28.3%, four bots 36.1%.
- Predicted by 0.5B after the restart: team gauntlet not down more than 2 points, 3v3 flat or up; speed in teams up slightly;
  demos / bumps and crowding may rise (P10's original complaint). Check saves in the viewer.
- Observed: pending. Applied: yes, from the 11:42 restart at 17.306B. Backfilled: no. Revert: `build-uneven/switch/old21`.

## P11 Reward mix does not match the behaviour wanted (air chains, demos, positioning)
Root cause (hypothesis, not measured): those terms pay too little to shape behaviour next to car energy.
Status: open.

### P11.A1 2026-11-27, about 10.73B, six weights at once
- What and why (user): ConsecutiveAirTouch 60 to 120, Demo 37.5 to 50, OffensiveDemo 75 to 100, WavedashGain 20 to 15,
  TeamPressure 0.15 to 0.2, Offside 0.1 to 0.15 (code values before the 30 Hz halving for the last two).
- Predicted: by 11.2B, shares roughly: consecutive air 0.3%, demos 0.09% and 0.16%, wavedash about 1.5% unless use changes,
  team pressure 0.7%, offside 1.8% (falling if it positions better). Guard: touch ratio 0.0058, car speed 1255, ratings
  1253 / 544 / 490, Nexto 1v1 33.4% (10 checks) not clearly down. With P3.A3 and P10.A1 in the same window, one change cannot
  be credited alone.
- Observed: Early read at 11.14B: shares consecutive air 0.61% (predicted 0.3), demos 0.12% and 0.21% (0.09, 0.16), wavedash 4.0% (1.5,
  missed: use rose), team pressure 0.77% (0.7), offside 2.03% (1.8). Guards held (see P3.A3).
- Applied: yes. Backfilled: no.

## P12 Aerial rewards weigh more than wanted
Root cause (hypothesis, not measured): the aerial scaffold weights are high next to the rest of the stack.
Status: open.

### P12.A1 2026-11-28, about 13.318B, AerialTouch 120 to 90, ConsecutiveAirTouch 120 to 90
- What and why: user.
- Predicted: by 13.8B, AerialTouch share about 3-4% (from 6.9%), consecutive air about 0.4% (0.68%); touch height (315) may
  fall a little. Guard: touch ratio and gauntlet as in P3.A4. Overlaps P3.A4 and P2.A5, so effects are not separable.
- Observed: pending.
- Applied: yes. Backfilled: no.

## P13 Bot attacks too cautiously
Root cause (hypothesis, not measured): conceding costs as much as scoring pays, so risky attacks are discouraged.
Status: open.

### P13.A1 2026-11-28, about 13.50B, goal concede scale -1 to -0.85
- What and why: user ("add it back in"); the older main stack used -0.85 from 2026-11-09. Goal weight stays 150.
- Predicted: by 14.0B, no large change; possibly more goals both ways. Guard: gauntlet win rates (Nexto 1v1 34.3%, four bots
  21.7%, 2v2 10.2%, 3v3 5.1%; 10 checks), 1v1 loss share (76.6%) and ratings (1276 / 589 / 539) not clearly worse. Not
  zero-sum, so watch for goal-trading behaviour in the viewer. Overlaps P3.A4, P2.A5 and P12.A1 (13.318B).
- Observed: pending.
- Applied: yes. Backfilled: no.

## P14 Short-term goal likelihood may not be well estimated
Root cause (hypothesis, not measured): goals are a small share of the main critic's return, so "does this lead to a goal soon"
may be estimated poorly.
Status: open.

### P14.A1 2026-11-28, from 13.798B, watch-only short goal critic (2 x 1280, goals only, gaeGamma)
- What and why: user. Detached read of the critic trunk, never blended into the advantage; `PPOLearnerConfig::goalCriticShort`.
- Predicted: by 14.3B, `GoalCriticShort/Value-Outcome Corr` above 0.4 on average and explained variance above 0.5; training
  results unchanged (it cannot influence them). Whether to give it influence is decided only after this reading.
- Observed: pending. Pre-deploy: CPU smoke and a 270 s GPU A/B on checkpoint copies; the old checkpoint loads (new head starts
  fresh), no version quarantined, update magnitude 0.25, speed 51.6k against 49.7k steps/s (game running, noise), peak
  reserved +0.65 GB (median 14.31 against 13.66, max 18.31 against 17.67).
- Applied: built into `build/`, takes effect at the next start. Backfilled: no. Revert: remove
  `cfg.ppo.goalCriticShort.enabled`, rebuild. Backup: `build/checkpoints_pulsar3_pre_shortgoal`.

- Note 2026-11-28 (P14.A1 reading): at 14.25-14.31B (12 rows) Value-Outcome Corr 0.675 and explained variance 0.956. Prediction
  met. Whether that makes goals "better estimated" than the main critic does is not measured.

### P14.A2 2026-11-28, built about 14.99B (not yet running), short goal critic given policy influence
- What and why: user. Short goal critic enters the policy advantage at std 0.161 x the dense advantage std; main critic
  weight 1 -> 0.84; long goal blend 0.25 and seek 0.04 unchanged. Nominal shares main / short / long / seek 77.5/0/19.4/3.1
  -> 65.1/12.5/19.4/3.1%. `Util/CriticMix.h`; value targets unchanged. The two goal critics see the same reward at different
  horizons, so goal-only signal rises from about 19% to 32% of the weights.
- Predicted (0.5B steps after the switch): no collapse; Nexto 1v1 last 40 tests at least 36% (baseline 38.3%, 2v2 33.7%,
  3v3 18.1% at 14.961B); mean of 20 rating readings not more than 20 below 1311 / 639 / 516; `GoalCriticShort/Blend BetaEff`
  nonzero. No claim of improvement. Watch: entropy, Player/Speed, touch ratio.
- Revert rule: Nexto 1v1 last 16 tests more than 6 points under 38%, or a rating mean 35 under baseline: set
  `goalCriticShort.beta = 0`, `mainScale = 1`, rebuild, restart. Confounders: the run was rising at the switch (1v1 rating
  1335 latest); weight changes of 16:05 still settling.
- Observed: pending. Pre-deploy: 666/666 tests, CPU smoke on a checkpoint copy (3 iterations: BetaEff 0.285, main scale 0.84,
  injected abs mean short 0.0167 against long 0.0264).
- Applied: no. The user chose to wait (2026-11-28 about 15.09B); `ExampleMain` has beta 0 and mainScale 1 so a rebuild for
  something else cannot switch it on. Backfilled: no.

### P14.A3 2026-11-28 23:12, 15.157B, mix of P14.A2 switched on as a 1B-step experiment
- What and why: user ("falsifiable hypotheses ... 1B step experiment"). Same change as P14.A2.
- Predicted: `docs/EXPERIMENT_SHORT_GOAL_CRITIC.md` (H1 gauntlet all-mode change above +3.2 points, H2 mean rating change above
  +26, with refute thresholds, secondary H3-H5 and the manipulation check). Replaces P14.A2's looser prediction.
- Control arm (added about 23:20, before any result): 1B from the same fork with the mix off, started automatically after E;
  verdict better / same / worse from head to head and gauntlet, actions pre-approved by the user (doc "Decision after both arms").
- Observed: none. Postponed by the user after about 26M steps (15.157B-15.182B), unscored; mix off again from 15.182B.
  A later run needs a new fork copy. The old one predates the reward changes of 23:51.
- Applied: yes. Backfilled: no.

## P15 Uneven arenas take training time from the symmetric modes
Root cause (hypothesis, not measured): 15% of arenas on 2v1 / 3v1 / 3v2 buys little for 1v1 / 2v2 / 3v3 strength.
Status: open. See also P4.

### P15.A1 2026-11-28 23:51, 15.182B, uneven arenas switched off
- What and why: user. `UNEVEN_ARENAS` marker moved to `build/UNEVEN_ARENAS.disabled-20261129`; all 1024 arenas split 342/341/341;
  uneven rating arenas off; bots no longer serve uneven shapes. The gauntlet never had uneven games.
- Baseline at 15.181B: gauntlet last 4: four bots 27.0%, Pulsar2 24.2%, 2v2 13.5%, 3v3 9.2%; Nexto last 40: 39.7 / 34.9 / 19.5%.
- Predicted: by 16.2B no clear loss in symmetric modes; no claim of a gain. Confounded with the reward changes below.
- Observed: pending. Applied: yes. Backfilled: no. Revert: move the marker back as `checkpoints_pulsar3/UNEVEN_ARENAS`, restart.

### Attempt 2026-11-28 23:51, 15.182B (P2, P8, P12 together): wavedash removed, aerial rewards down, boost pickup up
- What and why: user. WavedashGain 5 -> 0 and RolvWavedash 5 -> 0 (not added to the stack); AerialTouch 90 -> 60;
  ConsecutiveAirTouch 90 -> 60; AirInterceptPotential 75 -> 50; GuardedPickupBoost 8 -> 10. Goal stays 150.
- Baseline at 15.181B: gauntlet last 4: four bots 27.0%, Pulsar2 24.2%, 2v2 13.5%, 3v3 9.2%; Nexto last 40: 39.7 / 34.9 / 19.5%. Play: avg boost 23.3, touch height 321, aerial touch 0.133%, in air 61.8%, speed 1299, demos 2.7e-5.
- Predicted by 16.2B: avg boost up (above 23.5); aerial touch % and touch height down somewhat; wavedash panels fall; gauntlet
  all-mode not more than 2 points down. Six weights plus P15.A1 at once, so no single effect can be attributed.
- Observed: pending. Applied: yes. Backfilled: no. Revert: `build-uneven/switch/old19` binaries or restore the weights.

### P14.A4 2026-11-29 15:36, 18.035B, short goal critic into the policy at a 15% share
- What and why: user. beta 0.1935, main critic 1 -> 0.8065, long goal 0.25 and seek 0.04 unchanged: shares 62.5 / 15 / 19.4 / 3.1%.
  Not run as a controlled experiment; restore copy `build/checkpoints_pulsar3_fork_mix15` (18.034904994B) allows a control arm later.
- First iteration: BetaEff 0.277, Main Scale 0.8065, injected abs mean short 0.0213 against long 0.0269.
- Baseline 18.025B: gauntlet last 4: four bots 33.7%, Pulsar2 33.9%, 2v2 18.6%, 3v3 14.8%; Nexto last 40: 47.4 / 42.3 / 31.3%;
  rating means 1371 / 672 / 567.
- Predicted by 18.55B: no collapse; Nexto 1v1 last 40 at least 45%; gauntlet all-mode not more than 2 points down; ratings not
  more than 35 under baseline. No claim of a gain. Confounded with the 11:42 changes (car energy 35), still settling.
- Revert candidate (ask the user): Nexto 1v1 last 16 more than 6 under 47%, or a rating mean 35 under baseline: beta 0, mainScale 1.
- Observed (first reading, 2026-11-29 16:58, 18.30B, about 0.27B in): 1v1 up (rating 1405, mean since switch 1388 against 1371;
  Nexto 1v1 51.7% over 6 checks against 47.4%); 3v3 rating down steadily (mean since switch 536 against 567, latest 518), 2v2
  flat (674), team gauntlet last 4 below the pre-switch checks (2v2 15.7 against 18.6, 3v3 12.4 against 14.8). User decided to keep
  the mix on for the 1v1 result; the team-rating revert candidate is dropped (1v1 criteria remain). Cause of the 3v3 drop not shown.
- Applied: yes. Backfilled: no.

### P14.A5 2026-11-29 about 22:55, 19.46B, rule for raising the short goal critic from 15% to 20% at 20.0B
- What and why: user ("stay at 15% until 20.0B then re evaluate", likely asleep; "Yes, auto-apply the rule"). Long-term user aim:
  shift toward goal-only (GCO) training. One lever: short goal critic only; long goal critic, seek and rewards unchanged.
- Rule, scored once by `tools/gate_short_critic_20.py` at 20.0B (data up to 20.0B). RAISE only if all pass: Nexto 1v1 last 40
  checks >= 50.0%; four bots 1v1 last 6 >= 33.7%; mean of last 6 rating readings 2v2 >= 672 and 3v3 >= 560; over the last 0.2B
  boost >= 24.0, aerial touch >= 0.10%, goal critic accuracy (mean of both Value-Outcome Corr) >= 0.63. Any miss: stay at 15%.
  1v1 guard (Nexto last 16 < 41% or 1v1 rating mean < 1336): change nothing, report. Not judged if the mix is not at 15%.
- Reading at 19.44B: would HOLD (boost 23.47, accuracy 0.589; the other five pass).
- If raised: `tools/apply_short_critic_20.sh` (copy `build/checkpoints_pulsar3_fork_mix20`, shares 57.5 / 20 / 19.4 / 3.1%,
  rolls itself back if the build or restart check fails).
- Predicted after a raise, by +0.5B: Nexto 1v1 last 16 not more than 6 points under the level at the switch; 1v1 rating mean not
  more than 35 under it. No claim of a gain; no control arm.
- Revert candidate (ask the user): either of those broken: beta 0.1935, mainScale 0.8065.
- Observed (scored once, 2026-11-30 06:58, data up to 20.0B): **HOLD**. Pass: Nexto 1v1 last 40 53.1% (>= 50); four bots last 6
  37.1% (>= 33.7); ratings 2v2 755 (>= 672), 3v3 566 (>= 560); aerial touch 0.103% (>= 0.10). Fail: boost 22.97 (needs 24.0);
  goal critic accuracy 0.628 (needs 0.63, just short). 1v1 guard clear (Nexto last 16 56.1%, 1v1 rating 1417). Between the
  19.44B reading and 20.0B accuracy rose 0.589 -> 0.628, boost stayed about 23.
- Applied: no change, stayed at 15% (beta 0.1935, main 0.8065). Backfilled: no.

### P14.A6 2026-11-30 about 07:30, 20.575B, short goal critic 15% -> 20% (user decision)
- What and why: user: "increase the short goal critic share to .2. The boost is less important than winning gauntlet and training
  games." Overrides the HOLD of P14.A5 (misses then: boost 22.97, accuracy 0.628; accuracy since about 0.65-0.68). One lever:
  beta 0.1935 -> 0.258, main 0.8065 -> 0.742 (shares 57.5 / 20 / 19.4 / 3.1%). Copy `build/checkpoints_pulsar3_fork_mix20`.
- Baseline at 20.575B: Nexto 1v1 last 16 56.6%, last 40 55.0%; four bots 1v1 last 10 37.1%; Pulsar2 last 10 22.8%; last 0.2B
  rating means 1382 / 758 / 575; boost 23.9; short critic value-outcome corr 0.652. No control arm.
- Predicted by 21.08B (+0.5B): Nexto 1v1 last 16 >= 50.6%; 1v1 rating mean (0.2B window) >= 1347; four bots 1v1 last 10 not below
  33%. No claim of a gain. Boost and play style are reported, not criteria (user).
- Revert candidate (ask the user): either of the first two broken: beta 0.1935, mainScale 0.8065.
- Observed (scored once, 2026-11-30 10:09, data up to 21.08B): **all three met**. Nexto 1v1 last 16 57.7% (>= 50.6); 1v1 rating
  0.2B mean 1399 (>= 1347); four bots 1v1 last 10 38.3% (>= 33). 11 gauntlet checks since the switch: Nexto 59.3%, four bots 38.4%,
  Pulsar2 22.7% (22.8 at the switch). Shows no harm over 0.5B; no control arm, so no causal claim.
- Applied: yes, 2026-11-30 07:34 at 20.580752753B (log train-20261130-073432.log; copy `build/checkpoints_pulsar3_fork_mix20`,
  binaries `build-uneven/switch/old24`). First check: Main Scale 0.742, BetaEff 0.385, injected abs mean short 0.0279 against long
  0.0267, entropy 0.714, KL 0.0017, no crash. Backfilled: no.

### P14.A7 2026-11-30 about 10:00, 21.06B, rule for raising the long goal critic to 25% (user: "Save and auto apply")
- What and why: user; long-term aim is goal-only training. Next single step: long goal beta 0.25 -> 0.3225, main 0.742 -> 0.6695;
  shares 57.5 / 20 / 19.4 / 3.1 -> 51.9 / 20 / 25 / 3.1% (goal-only about 45%). Rewards, short critic and seek unchanged.
- Rule (`tools/gate_long_critic_25.py`, scored at 21.6B, i.e. 1.0B at 20%; data from the switch at 20.581B). RAISE only if all:
  Nexto 1v1 since switch >= 55%; four bots 1v1 >= 37%; 2v2 and 3v3 gauntlet (all bots) not more than 2 points under the 20 checks
  before the switch; ratings over the last 0.2B >= 1382 / 758 / 575; goal critic accuracy >= 0.58; no crash; at least 15 checks.
  1v1 guard (Nexto last 16 < 50.6% or 1v1 rating < 1347): change nothing, ask about going back. Anything else: hold and score again
  at +0.5B (22.1B, 22.6B, ...), until it passes or the user changes the rule. Boost is not a criterion (user).
- Reading at 21.06B: all value checks pass; only 10 gauntlet checks, not judgeable yet.
- If raised: `tools/apply_long_critic_25.sh` (copy `build/checkpoints_pulsar3_fork_long25`, rolls itself back on failure; live
  check Main Scale 0.6695 and long/short injected ratio > 1.08, about 0.95 now).
- Predicted after a raise, by +0.5B: Nexto 1v1 last 16 not more than 6 points under the level at the switch; 1v1 rating not more
  than 35 under it. Revert candidate (ask the user): long beta 0.25, main 0.742.
- Next after this step: a comparison run from a saved copy BEFORE goal-only passes 50%; no further automatic raise.
- Limits: shows a step did not hurt, not that it helped; one run, no control arm.
- Amendment 2026-11-30 about 11:45, 21.41B, before scoring (user: "If everything other than ratings looks good we can pass it at
  21.6B steps. Ratings can be inflated so we'll take those a bit more loosely"). Made after seeing the 2v2 rating at its bar
  (758.6 against 758). Rating checks become loose floors 35 under the original bars: 1347 / 723 / 540 (Claude's figure for "a bit
  more loosely"). Gauntlet, accuracy, crash, check-count and 1v1 guard unchanged. Applies to rechecks too.
- Observed (scored 2026-11-30 13:12, data up to 21.6B): **RAISE**, all checks passed: Nexto 1v1 since switch 61.5%; four bots
  39.0%; 2v2 / 3v3 gauntlet 20.6 / 14.3%; ratings 1390 / 768 / 640; accuracy 0.653; no crash; 22 checks.
- Applied: yes, 2026-11-30 13:13 at 21.614731346B (log train-20261130-131354.log; copy
  `build/checkpoints_pulsar3_fork_long25`, binaries `build-uneven/switch/old25`). First check: Main Scale 0.6695, injected abs mean
  long 0.0346 against short 0.0280 (ratio 1.23), entropy 0.701, KL 0.0023, no crash. Guard baseline at the switch: Nexto 1v1 last
  16 62.9%, 1v1 rating 0.2B mean 1388 (so ask before reverting below 56.9% or 1353, until 22.11B); also at the switch: last 40
  59.2%, four bots last 10 38.9%, Pulsar2 23.0%, 2v2 / 3v3 rating 770 / 638. Backfilled: no.
- Guard outcome (scored once, 2026-11-30 15:57, data up to 22.11B): **both met**. Nexto 1v1 last 16 60.0% (>= 56.9); 1v1 rating 0.2B
  mean 1400 (>= 1353). 11 gauntlet checks since the switch: Nexto 58.0% (62.9 last-16 at the switch, 59.2 last 40), four bots 37.9%
  (38.9), Pulsar2 29.0% (23.0), 2v2 20.4%, 3v3 14.9%. Nexto 1v1 somewhat lower, Pulsar2 higher; no causal reading, the comparison
  run (P14.A8) decides.

### P14.A8 2026-11-30 about 14:50, comparison run for the 25% long goal critic (auto start at 22.6B)
- What and why: user. Control arm of P14.A7 from `build/checkpoints_pulsar3_fork_long25`; full rules, steps and prediction (tie) in
  `docs/EXPERIMENT_LONG_CRITIC_CONTROL.md`. Until it is scored, no further goal-critic raise.
- Observed: (pending)
- Applied: pending. Backfilled: no.

---

## Older lessons (backfilled index, earlier lineages)

Summaries only; the source has the detail. From `CLAUDE.md` unless noted.

| ID | Root cause | What happened | Rule it left |
|---|---|---|---|
| H1 | Shared critic cannot price truncated and full episodes of the same observation | Two Elo collapses (`research/reports/STEERED_PRACTICE.md`) | Whoever changes episode boundaries lets the critic learn the new returns |
| H2 | PPO clipping keeps positive and drops negative gradient for pushed actions | Elo bleed from activation steering | Any activation-space push inherits this |
| H3 | New model heads left at learning rate 0 | Composition critic frozen since introduction, still injecting | Check the update-magnitude panel of anything new |
| H4 | Checkpoint assembled from healthy and borrowed parts | Policy ended worse than its restore point | Restore a full known-good checkpoint or start fresh |
| H5 | Pool rating moves with the agent | `Rating/1v1` overstated skill about 6x | Judge skill against fixed references and real match play |
| H6 | Opponent roll used a generator reseeded on each new thread | Served rate 8.9% against 15% configured | Use the persistent generator |
| H7 | Mechanism enabled without evidence (run 9uz761ua) | Best run decelerated 10x | Measurement, success criteria, guard and revert path first |

- 2026-11-30 P14.A9 (user): comparison verdict changed before any control result: pick the better arm by head to head over 1v1/2v2/3v3 (mean share, 51/49) with the gauntlet as check/tiebreak; rules in EXPERIMENT_LONG_CRITIC_CONTROL.md. Then WallJumpToBall 15 -> 30 (bot avoids walls, user); expected share about 2% -> 4%.
- 2026-12-01 P14.A10 (user, planned, applies after the comparison pick, one restart): AerialTouch 60 -> 30, ConsecutiveAirTouch 60 -> 30, WallJumpToBall 15 -> 30; WallTouchReward held. Baseline shares (last 100 metric rows): AerialTouch 3.1-3.2%, ConsecutiveAirTouch 0.15-0.19%, WallJumpToBall 2.4-2.5%. Predicted within 300M steps: shares about 1.6% / 0.1% / 4.8%; watch air touches and gauntlet (three weights at once, effects not separable).
- 2026-12-01 P14.A10 revised before applying (user): only AerialTouch 60 -> 30 after the comparison pick; WallJumpToBall stays 15 and ConsecutiveAirTouch 60. Predicted within 300M steps: AerialTouch share 3.2% -> about 1.6%; watch air touches and gauntlet.
- 2026-12-01 P14.A8 RESULT: previous mix (57.5/20/19.4/3.1) picked over 25% long critic. H2H 25% bot 47.10/49.23/50.07 (mean 48.80); gauntlet all-mode +0.56 toward 25% (below 1.5). Predicted tie (missed narrowly: control picked on head to head, driven by 1v1). Long critic stays at beta 0.25; no further raise.
- 2026-12-01 06:11, 22.800B: P14.A10 APPLIED (AerialTouch 60 -> 30 only). First rows: share 3.2% -> 2.1% (2 rows, too few). Check by 23.1B.
- 2026-12-01 07:14: WSL died about 3 minutes after a Fury CPU trial was started beside the live trainer with Windows near 0.7 GB free (dxg allocation failures in the journal; cause likely, not proven). Trainer paused by the user at 07:40 (checkpoint 22.950B). Ripple + Fury + boost scale 2.0 are in the source, not deployed. Rule: no training smoke beside the live trainer.
- 2026-12-01 P14.A11 (user, prediction written before the restart from 22.950B): Ripple + Fury added to training and gauntlet (Nexto kept, SeerV6 out; external 20% -> 24% of iterations, old versions 24% -> 20%) AND car energy boost scale 1.5 -> 2.0, one restart. Baseline (last 30 rows): avg boost 23.0 (1v1 29.5 / 2v2 24.3 / 3v3 20.0), CarEnergy share 54.5%, speed 55k steps/s, Nexto 1v1 last 8 checks 57.9%. Predicted within 300M steps: avg boost 24-26, CarEnergy share 55-60%, speed not below 45k, Nexto 1v1 last 8 not below 54%, win share against Ripple and Fury rising. Revert candidates (ask the user first): boost scale back to 1.5 if Nexto 1v1 or gauntlet falls clearly; opponents per docs/NEW_OPPONENTS.md. Two changes at once, effects not separable; also confounds P14.A10 (AerialTouch share).
- 2026-12-01 09:01, 22.950B: P14.A11 APPLIED. Ripple served 8 and Fury 4 training iterations in the first 10 minutes, no crashes.
- 2026-12-01 09:54, 23.100B, P14.A10 SCORED: share prediction MET (AerialTouch share 3.21% over 22.70-22.80B -> 1.53% over 22.80-23.10B, 66 rows; predicted about 1.6%). Aerial touch ratio 0.00104 -> 0.00105 overall (flat), but 0.00116 before the 22.950B restart and 0.00096 after it (36 rows). Gauntlet five bots, 8 checks before -> 6 after: 1v1 36.0 -> 38.0, 2v2 21.0 -> 20.7, 3v3 15.1 -> 14.5 (flat). Confounded from 22.950B (Ripple, Fury, boost 2.0), so the later aerial drop cannot be attributed.
- 2026-12-01 10:54, 23.265B, P14.A11 SCORED (window 22.95-23.25B, 69 rows): avg boost NOT MET (23.32 mean, 23.89 in the last 0.1B; predicted 24-26; the 22.65-22.95B window was 23.47, so no real gain). CarEnergy share MET (54.0 -> 56.6%). Speed MET (about 54k steps/s). Nexto 1v1 last 8 MET narrowly (55.2%, floor 54). Ripple/Fury PARTLY: training goal share Ripple 28.3 -> 33.8% (first vs second half), Fury 29.3 -> 28.2%; gauntlet 1v1 Fury 30 -> 44%, Ripple about 50% flat. Guard: five-bot gauntlet 8 before vs 6 after 1v1 37.6 -> 38.6, 2v2 20.8 -> 20.8, 3v3 14.3 -> 14.0 (flat), so no clear fall; weak spots Nexto 3v3 40.1 -> 34.2% and 2v2 rating 807 -> 784 (770 in the last 0.1B). Nothing reverted. Two changes at once, effects not separable.
- 2026-12-01 P14.A12 (user, prediction written before the restart at about 23.3B): CarEnergy team spirit 0.6 -> 0.2 for that term only (80% own, 20% team average; opponent average still subtracted; 1v1 unchanged). Baseline: boost 1v1 30.6 / 2v2 25.0 / 3v3 20.8, ratings 2v2 about 774 / 3v3 697, gauntlet five bots last 4 2v2 20.2 / 3v3 13.2, Nexto 3v3 last 8 34.1%, CarEnergy share 56.6%. Predicted within 300M steps: 2v2 boost 26-28 and 3v3 22-24, 1v1 within +-1.5; team gauntlet not below 19 / 12. Risk: boost grabbing off teammates, less team play. Revert (ask first): back to TEAM_SPIRIT if team gauntlet or team ratings fall clearly. Overlaps with the P14.A11 changes (new bots, boost 2.0).
- 2026-12-01 11:06, 23.300B: P14.A12 APPLIED (restart, log train-20261201-110603.log, binaries before in build-uneven/switch/old29).
- 2026-12-01 12:57, 23.616B, P14.A12 SCORED (window 23.30-23.60B, 63 rows): 2v2 boost 25.9 (target 26-28) and 3v3 21.7 (22-24) both narrowly MISSED; 1v1 31.1 MET. Against the 22.95-23.30B window (80 rows: 1v1 29.6, 2v2 24.3, 3v3 20.1) all three modes rose about 1.5, including 1v1, which the change does not touch, so the team boost gain cannot be attributed to it. Team gauntlet floors MET (five bots, 7 checks after: 2v2 20.4, 3v3 14.4; before 7: 21.0, 14.1). Team ratings 784 / 701 -> 809 / 711. Nexto 3v3 34.7 -> 37.1. Weaker: team win share vs Fury 2v2 21.4 -> 16.1 and vs Ripple 2v2 27.1 -> 24.4. No clear fall, nothing reverted.
- 2026-12-01 about 13:15, user: keep car energy team spirit 0.2 (80% own car).
- 2026-12-01 P14.A13 (user, prediction written before the restart at about 24.12B): flat DemoReward 50 -> 75 (+50%, ZeroSum; OffensiveDemo stays 100) to get more demos. Baseline (last 30 rows): flat Demo share 0.23% (150 before 0.30%), OffensiveDemo 0.40% (0.51%), demo rate x1e5 3.7 (1v1 6.0, 2v2 4.0, 3v3 2.0; 4.8 over the 150 before), ball touch 0.77%, gauntlet five bots last 4 1v1 41.0 / 2v2 21.8 / 3v3 15.2, Nexto 1v1 last 8 59.1%. Predicted within 300M steps: flat Demo share about 0.35%, demo rate 4.5-6 (a small lever, the two demo terms are about 0.6% of reward). Risk: demo chasing instead of the ball (ball touch below 0.70% or gauntlet below the baselines by 2+ points). Revert (ask first): 50.
- 2026-12-01 16:08, 24.128B: P14.A13 APPLIED (restart, log train-20261201-160841.log, binaries before in build-uneven/switch/old30).
- 2026-12-01 17:3x, 24.358B, P14.A13 SCORED EARLY (user restarted for the mix change; 230M of the 300M window, 50 rows): flat Demo share 0.23% -> 0.47% (predicted about 0.35%, exceeded); demo rate x1e5 3.6 -> 5.3 (predicted 4.5-6, MET; 1v1 5.8 -> 10.5, 2v2 3.4 -> 5.0, 3v3 2.9 -> 3.9); ball touch 0.79% -> 0.87% (no chasing). Gauntlet five bots (8 checks before -> 5 after): 1v1 37.5 -> 35.2 (-2.3, borderline on the 2-point risk, Nexto 1v1 60.0 -> 61.0), 2v2 22.4 -> 22.5, 3v3 15.2 -> 14.2. Kept; the arena-mix change that follows confounds any later reading.
- 2026-12-01 P14.A14 (user, prediction written before the restart at about 24.36B): arena mix 1/3 each -> 1v1 28.3% / 2v2 33.3% / 3v3 38.3% (about 291 / 341 / 392 arenas); "5 points" chosen. Baseline (last 30 rows): ratings 1v1 about 1412 / 2v2 about 800 / 3v3 about 710, gauntlet five bots last 4 1v1 36.4 / 2v2 22.7 / 3v3 13.7, Nexto last 8 1v1 61.1 / 2v2 54.0 / 3v3 36.5, speed about 56k steps/s, overall demo rate 5.3 (it will fall mechanically, 1v1 has the most demos). Predicted within 300M steps: 3v3 gauntlet +0.5 to +2 points, 2v2 and 3v3 ratings flat or up; 1v1 rating down 0 to 20 and four-bot 1v1 gauntlet down 0 to 2; speed not below 45k. Revert (ask first): 3v3 0.3333f if the 1v1 rating drops more than 40 or Nexto 1v1 last 8 below 54%.
- 2026-12-01 17:31, 24.360B: P14.A14 APPLIED (restart, log train-20261201-173138.log, binaries before in build-uneven/switch/old31; arenas 291/341/392).
- 2026-12-01 19:28, 24.683B, P14.A14 SCORED (window 24.36-24.66B, 66 rows; before = 24.06-24.36B): 3v3 gauntlet MET (five bots 14.2 -> 15.1, 6 checks vs 5); four-bot 1v1 gauntlet MET (36.7 -> 37.8, predicted down 0-2); 1v1 rating MET (1413 -> 1408); speed MET (about 56k); Nexto 1v1 last 8 59.8% (floor 54, not triggered). 2v2 rating MISSED (806 -> 770, predicted flat or up) and 3v3 rating about flat (705 -> 699), while the 2v2 gauntlet rose (22.5 -> 23.6) and Nexto 3v3 rose (34.6 -> 40.3), so the 2v2 rating drop looks like rating-pool noise or a one-arena change in the skill eval fleet rather than weaker play. Per-mode demo rates fell (1v1 9.0 -> 7.0, 2v2 5.0 -> 4.0, 3v3 3.0 -> 3.0 per 100k). No revert trigger hit; mix kept.
- 2026-12-01 23:05: the PC died about 20:47 (trainer log stops mid-gauntlet at 24.90B; newest checkpoint 24900452514 saved 20:45:56, all 31 files pass zip checks, nothing quarantined). Packaged Pulsar3 v1.0.17 from it (installed to the RLBot5 bots folder). Trainer NOT restarted at the user's request (resume later); 15-minute check cron cancelled. Live setup to resume with: arena mix 28.3 / 33.3 / 38.3, flat DemoReward 75, car energy 80% own car, Ripple + Fury.
- 2026-12-01 23:xx AUDIT (no change made): CarEnergyPotential flip report. docs/reward_scenarios/CarEnergyPotential_FlipAudit_2026-12-01.md, tests/test_car_energy_flip.cpp (692/692). Finding: at boost scale 2.0 spending the last 10 boost for +300 uu/s nets -13 weighted (3 s boost-all-the-way -11 to -39 vs +2 to -4 for plain throttle), while a free dodge pays +2.5 to +9.5 at the flip step (+1 over 3 s); so the boost price near empty (8x dearer than near full) makes the dodge the only cheap speed source. Self-only energy would make the flip spike 15% bigger, not smaller. Real dodge frequency not measured yet: next step is dodge telemetry (rides the next start), then a softer low-boost curve if flips are common. Dependent on a user choice.
- 2026-12-01 P14.A15 (user, prediction written before the next start): TeammateSpacingPenalty re-added (3 x stepScale) and new TeammateBumpPenalty (10) in Pulsar3, plus dodge and team-bump telemetry. Baseline unknown for the new telemetry (first reading is the baseline). Predicted within 300M steps: spacing share 2-4% (was 3.24% at this weight), TeammateBump share under 0.5%, Team Bump Rate down 30% from its first 50M steps, 2v2/3v3 gauntlet not below 19 / 12 (five bots), Nexto 3v3 last 8 not below 33%. Risk: defenders avoid joining a save (the reason spacing was removed on 2026-11-29): watch Nexto 2v2/3v3 and goals against. Dodge telemetry is for the car energy flip question: read dodges per minute by boost bucket after a couple of hours. Revert (ask first): delete the stack lines.
- 2026-12-01 23:35, 24.904B: P14.A15 APPLIED (restart, log train-20261201-233543.log; binaries before in build-uneven/switch/old32). New panels verified live. First telemetry (earliest iterations): dodges per minute about 15 / 21 / 23 (1v1 / 2v2 / 3v3); dodge rate at boost under 10 is 1.9x the rate at boost over 50 (1v1 3.4x); 66% of dodges are over 1500 uu from the ball; spacing share 5.8% (predicted 2-4%).
- 2026-12-02 about 23:48 (still 2026-12-01 local), 24.937B: PAUSED by the user (no run). P14.A15 not scored yet (due at 25.2B). Plan decided by the user: after the 25.2B score, apply the boost-curve softening (option 1 of docs/reward_scenarios/CarEnergyPotential_FlipAudit_2026-12-01.md: linear curve, scale 1.5) at a restart. First dodge reading: dodges per minute 16.5 / 20.2 / 24.1 (1v1 / 2v2 / 3v3), boost under 10 about 2x the rate at over 50.
- 2026-12-02 00:37, 24.937B: training RESUMED (log train-20261202-003734.log), same setup (arena mix 28/33/38, demo 75, car energy 80% own, spacing + bump penalties, Ripple + Fury). P14.A15 due at 25.2B, then the boost-curve softening (user plan).
- 2026-12-02 P14.A16 (user-approved plan, prediction written before the restart that follows the 25.2B score of P14.A15): car energy stored-boost curve sqrt@2.0 -> linear@1.5. Baseline = the P14.A15 window (24.90-25.2B; first readings: dodges per minute 16.5 / 20.2 / 24.1, boost under 10 about 2.0-2.8x the rate at over 50, far-from-ball share 38 / 63 / 72%). Predicted within 300M steps: the low-boost to high-boost dodge ratio falls from about 2.1 to 1.5 or below; 3v3 dodges per minute down 10% or more; average boost within 3 of baseline (boosting is cheaper near empty, hoarding less rewarded; it may fall slightly); CarEnergy reward share 57% -> 50-56%; speed to ball not lower; Nexto 1v1 last 8 not below 54%; five-bot gauntlet not more than 2 points under its baseline. Risk: average boost drops and low-boost play gets worse. Revert (ask first): scale 2.0 sqrt.
- 2026-12-02 P14.A17 (user idea, PLAN ONLY, not applied): anneal the main critic out of the policy advantage in four stages, the short goal critic taking its weight (long 19.4% and seek 3.1% fixed): docs/GCO_CRITIC_ANNEAL_PLAN.md. Start only after P14.A16 (boost curve) has read out and the user confirms. Stages are 2B steps each (user, about 9 h per stage, 8B total), read at 1B and 2B. Guards: Nexto 1v1 last 16 at least 54%, five-bot gauntlet within 2 points, aerial touch at least 0.085%, ball touch at least 0.70%; step back after misses at both reads.
- 2026-12-02 P14.A17 AUTO-START APPROVED (user: start it automatically after the boost-curve test is successful). Tools: tools/gate_boost_curve.py, tools/apply_anneal_stage.sh, tools/gate_anneal_stage.py; state files A16_STATE.json / ANNEAL_STATE.json; the 15-minute check job runs the state machine. Stages are 2B steps, read at 1B and 2B. The job asks the user on NEUTRAL/HARM or after S3.
- 2026-12-02 02:07, 25.206B, P14.A15 SCORED (window 24.904-25.20B, 68 rows, 7 gauntlet checks): spacing share MISSED (all rows 5.5%; first 50M 6.9% -> last 100M 5.0%, still falling; predicted 2-4%); TeammateBump share MET (0.06%, under 0.5%); Team Bump Rate MET (first 50M 0.27 -> last 100M 0.18 per minute, -35%; 2v2 -53%, 3v3 -25%); five-bot gauntlet 2v2/3v3 MET (23.0 / 16.0 vs floors 19 / 12; before window 22.9 / 16.6); Nexto 3v3 last 8 MET (40.6%). Kept. DODGE BASELINE for P14.A16 (mean of rows since 24.904B, per minute 1v1 / 2v2 / 3v3): all 15.9 / 19.2 / 22.4; boost under 10 22.0 / 25.0 / 27.7; 10-50 13.5 / 14.0 / 15.7; over 50 10.6 / 12.5 / 13.6; low/high ratio 2.08 / 2.00 / 2.03; far-from-ball share 37 / 64 / 74%.
- 2026-12-02 02:10, 25.207B: P14.A16 APPLIED (linear boost at scale 1.5; restart log train-20261202-021031.log, binaries before in build-uneven/switch/old33; A16_STATE.json restart_b 25.207). Scored by tools/gate_boost_curve.py 25.207 at 25.507B; SUCCESS auto-starts anneal stage 1.
- 2026-12-02 04:08, 25.546B, P14.A16 SCORED by tools/gate_boost_curve.py 25.207 (68 rows, 7 checks after vs 68 rows, 6 checks before): DECISION HARM (a guard failed). Primary effect NOT MET: low/high-boost dodge ratio 2.04 -> 2.13 (predicted 1.5 or below); 3v3 dodges per minute 22.4 -> 23.4 (predicted down 10%+). Guards: five-bot 1v1 30.4 (needs 32.9) FAIL, five-bot 3v3 12.8 (needs 13.4) FAIL, 2v2 21.7 PASS, Nexto 1v1 last 8 56.4 PASS, average boost 24.75 PASS, speed to ball 537 PASS, no crashes. CarEnergy share 48% (predicted 50-56%). The boost price near empty is therefore NOT the main driver of the low-boost dodge pull. The four-bot 1v1 gauntlet slide (about 36-37 before 25.2B, 30-33 after) overlaps the arena-mix change (24.36B) and this change; the latest check recovered (38.5) so noise is part of it. Anneal NOT started (HARM rule). Awaiting the user on the revert to sqrt@2.0 (candidate recommended).
- 2026-12-02 about 08:00, 26.2B: user decision: KEEP the linear boost curve (scale 1.5) after the P14.A16 HARM readout; no revert to sqrt@2.0. The main-critic anneal (P14.A17) stays OFF: its auto-start required SUCCESS and the gate said HARM; starting it needs a new go-ahead from the user.
- 2026-12-02 08:06, 26.246B: P14.A17 STAGE 1 APPLIED by tools/apply_anneal_stage.sh 1 (user: "Start", after the boost test read HARM and the user kept the linear curve): mainScale 0.742 -> 0.5, short goal beta 0.258 -> 0.5 (shares about 38.8 / 38.8 / 19.4 / 3.1%). Log train-20261202-080451.log; checkpoint copy build/anneal_stage1_26240592553; previous binaries build-uneven/switch/old34. Reads at 27.246B (1B) and 28.246B (2B) by tools/gate_anneal_stage.py 1 26.246 AT; baseline = the 500M before the start. The apply script now also releases the file cache and waits for Windows free memory above 4 GB.
- 2026-12-02 08:1x: user changed the Pulsar3 reports from every 15 minutes to HOURLY (cron minute :07). Stage reads still by steps (27.246B, 28.246B).
- 2026-12-02 08:47, 26.359B: PAUSED by the user (trainer stopped, hourly updates cancelled). Newest checkpoint 26358869215 (31 files pass zip checks, not packaged; latest package v1.0.17 at 24.900B). Anneal stage 1 had run 113M steps (start 26.246B); the stage reads (27.246B, 28.246B) continue by steps after a resume. Resume with: cd /home/nhafe/pulsar2/build && ../tools/run_trainer.sh --detach -- ./GigaLearnBot --pulsar3 (build/ carries stage 1: mainScale 0.5, short beta 0.5), then recreate the check job from the memory note.

### 2026-12-02: trainerctl restart starts the DEFAULT config, not --pulsar3
It ran the old checkpoints_6.1 lineage for ~1.5 min before I caught it (wrote one checkpoint there). For Pulsar3 always: cd build && ../tools/run_trainer.sh --detach -- ./GigaLearnBot --pulsar3, then check the log's 'Save/Load Dir' line says checkpoints_pulsar3 within the first minute.
- 2026-12-03: main-critic anneal stage 2 (main 0.25) regressed speed to ball steadily over 1.5B (1v1 -8%); stepped back to stage 1 mix from current weights. Recovery read at 29.304B decides whether the anneal caused it (arena shift to 3v3 landed around the same time).
- 2026-12-03: after the step back to stage 1, speed to ball recovered within ~0.1B (591/559/497 vs pre-stage-2 607/572/497) and the five-bot 1v1 held 35.9. So the main-critic weight below 0.5 (stage 2) is what slowed approach play; stage 1 is fine.
- 2026-12-03 07:46, 29.950B: PAUSED by the user, packaged Pulsar3 v1.0.18 from checkpoint 29949721491. Anneal on hold at stage 1. State at pause: Nexto 1v1 last 8 76.3%, 2v2 70.4%, 3v3 51.3%; five-bot gauntlet holding; 1v1 training speed to ball had dipped to about 566 (swings of 554-613 since 26.7B, loosely lower when 1v1 demos are higher).
- 2026-12-03 about 08:17, 29.950B: RESUMED with the serve tilt (docs/BOT_SERVE_TILT.md, user "Tilt 6/2"): GalactusV2 / ChronosV2 / Pulsar2 6% of iterations each, Nexto / Ripple / Fury 2%. Prediction: hard-three win rate up in at least 2 modes by 30.95B with no other bot down more than 3 points in any mode. Note: the test binary must run from the repo root (28 reward-lab tests fail from build/ on relative paths; 705/705 from the root).
- 2026-12-03 about 10:51, 30.339B: serve tilt (6/2) REVERTED by the user after about 350M steps: no gain vs the hard three, Nexto 1v1 guard breached (71.2 vs floor 71.8). Prediction not met so far; early stop, so not conclusive. Equal 4% split restored.

- 2026-12-03 ~14:45 (30.9B): bot retirement line 75/65 -> 80/70 (user, on recommendation). Nexto pooled 1B 72.2 / 71.5 / 52.5 kickoff, about 63 / 64 / 43 random-start; no bot had been retired.

- 2026-12-03 15:35 measurement (docs/SITUATION_DIAG.md, 30.900B): no situation is weak in two or more modes against six outside bots relative to self-play, so situation-targeted resets are not supported. One-mode leads: 1v1 low boost, 2v2 defending, 3v3 attacking. A first role-mirrored gap measure was flawed (zero-sum outcomes cannot separate attack from defence); caught on a smoke run, replaced by a self-play par.

- 2026-12-03 15:43, 31.044B, P3 attempt APPLIED: car energy weight 35 -> 25 (user, plain cut). Predictions and guards written before the restart in docs/CAR_ENERGY_TRIM.md (baseline share 48.8%, five bots 36.9 / 31.8 / 21.8, speed to ball 578 / 556 / 491, boost 31.3 / 28.1 / 23.2). Guards at 31.35B, score at 32.05B.
- 2026-12-03 17:44, 31.344B, car energy 35->25 guard read: all clear (five bots 38.7 / 32.9 / 23.6, speed to ball 99.5-100%, boost up 0.6-1.3, share 40.8%, goal 14.6%). Score at 32.05B.
- 2026-12-03 about 22:00, 31.939B: PAUSED by the user, packaged Pulsar3 v1.0.19. Car energy trim interim (0.9B, not the formal score): five-bot kickoff last 20 +0.7 / +2.4 / +3.0, random-start last 10 +1.1 / +1.3 / +3.2 vs baseline, no guard broken; aerial dip about 10% recovered by itself. Formal score still due at 32.05B.
- 2026-12-03 about 23:15, zero-boost diagnostic (docs/ZERO_BOOST_DIAG.md, ckpt 31939434415, measurement only): 'stop playing' not reproduced; at exactly 0 boost Pulsar3 jumps much more (3v3 0.55 -> 0.86/s, air 39 -> 50%; Nexto does not); 3v3 vs Nexto with all cars starting empty 26-39 vs 54-20 normal.
- 2026-12-03 about 23:55, pad pickup diagnostic (docs/PAD_PICKUP_DIAG.md): vs Nexto in 3v3 Pulsar3 empty 33% vs 11%, small pads 9.1 vs 12.7/min, big 2.6 vs 4.5/min, drive-by taken 61 vs 76%; 1v1 small pads level. Measurement only.
- 2026-12-03 about 00:00: staged pickup 15 + two user-supplied boost rewards, not yet run (docs/reward_scenarios/BoostRewards_2026-12-03.md); car energy trim formal score at 32.05B still unread.
- 2026-12-04 00:01: boost changes live from 31.939B (pickup 15, support 0.5 ZeroSum, steal 30), result pending at 32.24B; car energy trim closed on its interim read (passed).
- 2026-12-04 01:26: boost weights +50% (support 0.75, steal 45) at 32.166B before the planned 32.24B read; first weights interim: team boost +0.3/0.0, no guard broken. Read at 32.47B.
- 2026-12-04: boost rewards read at 32.50B: predictions on boost and pad pickup NOT met (1v1 time empty worse); a higher boost-pickup / hold reward stack did not raise held boost in 0.56B. Revert proposed.
- 2026-12-04: back-to-back PadPickupDiag runs on CPU (nice -n 19, torch set to 8 threads) nearly stalled the live trainer for about 10 min (about 1M steps instead of about 35M). Run one at a time, lower the thread count in the test, or wait for a pause.
- 2026-12-04: do not recommend revert/keep from a single 15-minute window or a 2-checkpoint behaviour test; the boost-change reads flipped between 32.48B and 32.82B. Fix the read points and the recommendation rule in advance.
- 2026-12-04 07:10: user kept the boost changes; at 33.0B team results at or above baseline, boost goal not met.
- 2026-12-04 08:47: zero-boost reset slice applied at 33.232B (user override of a hold recommendation; evidence it costs games is weak). Prediction: jumps/s held-at-0 / normal <=1.20 in 2v2 and 3v3 at 33.83B, start-at-0 decided win >= 63% / 50%. Team boost metric will fall partly mechanically.
- 2026-12-04 09:25: second (one-team-empty) reset slice scheduled after the 33.53B read (user). Proceed without asking only if held-0/normal jumps < 1.40 in both 2v2 and 3v3 there.
- 2026-12-04 09:55: slice 1 broke the 1v1 ball-touch guard (87.7% since restart) in a mode it does not reset; user holds to the 33.53B read, revert recommended then if still under 90%. A 0.1B-window guard with a 10% limit is close to the natural spread of that ratio (.0190-.0219 over the prior 0.8B).
- 2026-12-04 11:19: 33.53B read of slice 1: held-0/normal jumps 1.42/1.44 (from 1.49/1.50), inside checkpoint-to-checkpoint spread; second-slice gate (<1.40 both) not met. Ball-touch dip recovered without action.
- 2026-12-04 11:30: second zero-boost slice and car energy 25 -> 20 applied together at 33.629B (user override of one-lever order); effects not separable. Reads 33.93B, 34.23B (zero boost), 34.63B (energy).
- 2026-12-04 14:03: second slice reverted after 0.36B on a 3v3 five-bot breach (29.0 vs 29.4), cause not established; its targeted metric had improved (one-sided jumps ratio 1.99/2.24 -> 1.78/1.96). Judge recovery after 8 checks (about 34.37B).
- 2026-12-04 16:25: 34.23B final read of the all-empty zero-boost reset slice (about 1.0B steps, about 10% of team resets): NO effect, held-0/normal jumps 1.48/1.50 vs 1.49/1.50 before; start-at-0 win 65/49. Reading: cars regain boost within seconds, so an empty START rarely shows the policy a long stretch at 0 (hypothesis, not tested).
- 2026-12-04 16:38: the boot sanity probe (3 self-play kickoffs, 8 s) rejected healthy checkpoints after a normal restart and cascaded to a new model; killed before any save. Check the boot log line by line right after every restart; the probe is stochastic on recent policies.
- 2026-12-04 16:46: Pulsar3 restored at 34.367B with the boot probe off (user); zero-boost slice off. Fix the probe before turning it back on.
- 2026-12-04 16:50: cause of the probe cascade: 1v1 self-play kickoff standoff (argmax touch within 8 s: 100% at 33.975B, 0% at 34.367B). A health check must not depend on a behaviour the policy is free to drop.
- 2026-12-04 17:00: new boot probe (near-ball starts, 6 of 10) calibrated and tested end to end both ways; live at next restart. Kickoff re-audit: docs/reward_scenarios/KickoffRewards_2026-12-04.md (nothing changed).
- 2026-12-04 17:05: KickoffOutcome contested gate off (user). Prediction: self kickoffs touched within 3.5 s 9% -> >=25% by about 34.73B.
- 2026-12-04 17:38: the */Kickoff * % panels are cumulative since run start; judge kickoff changes on differenced interval rates (rate x count), never the panel value.
- 2026-12-04 18:40 boost census vs Nexto (docs/BOOST_CENSUS.md, 34.577B): the boost gap is income (big pads, pads passed by), with 50% air time and 2-2.5x team-mode dodges; boosting at top speed is not a material waste. Measure before building a boost fix.
- 2026-12-04 19:57: kickoff standoff measure swings widely between checkpoints 25M apart (19 s touched 71% then 99%); read it over several checkpoints, not one or two.
- 2026-12-05 about 01:30, ~35.57B: user approved an arena step to apply AFTER the motion cut score (~35.84B): 3v3 0.4333 -> 0.3833 (1v1 +5 points; ~291/341/392). Prediction/success at +1B: five-bot 1v1 >= +1, 3v3 no worse than -2, kickoff and random-start; expected effect small. Context 35.05-35.6B: five-bot kickoff 37.7/39.5/31.6, random 37.3/37.0/29.2, Nexto 78.8/80.6/71.0.
- 2026-12-05 03:15, 35.85B: motion energy cut (20 -> 15) scored by boost census: missed all three boost targets (dodges under 10 boost -8/-9% vs -15%; 3v3 empty 35.4 -> 40.0; small pads +0.67/+0.22 vs +0.7); five-bot kickoff not worse. Training panels barely moved either. Revert asked.
- 2026-12-05 03:16, 35.866B: Nexto retired from 1v1 training serves (gate: 1B pooled 80.0 >= 80), applied by restart (log train-20261205-031627.log, boot probe 10/10; RETIRED_SERVES.json; binaries before in build-uneven/switch/old51). Gauntlet still plays Nexto 1v1. Return if last-8 falls below 70.
- 2026-12-05 04:18, 36.023B: Nexto also retired from 2v2 training serves (gate: 1B pooled 80.2 >= 80), mask 6, restart log train-20261205-041855.log, boot probe 10/10. Motion revert question still open.
- 2026-12-05 13:54, 37.486B: motion weight 15 kept (user) although its boost census targets were missed, because five-bot kickoff rose (39.4/38.2/28.7 -> 40.9/42.2/34.7, not attributable to the cut alone). Arena step applied in the same restart: 3v3 fraction 0.4333 -> 0.3833 (291 1v1 / 341 2v2 / 392 3v3), log train-20261205-135409.log, boot probe 10/10, Nexto mask 6, tests 726/726. Baselines (build/pause_scripts/base_restart7.json): five-bot kickoff last 20 40.9/42.2/34.7, random-start last 10 37.4/37.9/29.7. Success at +1B: five-bot 1v1 >= +1, 3v3 no worse than -2, both gauntlets. Revert 0.4333f, binary build-uneven/switch/old52.
- 2026-12-05 16:38: Pulsar3 paused (user) at 37.898B and packaged as Pulsar3 v1.0.22. Arena step read still pending (at about 38.49B). At 37.87B, 0.38B in, five-bot wins since the step: kickoff 43.7/43.9/39.1 (baseline 40.9/42.2/34.7), random-start 40.1/42.8/33.0 (37.4/37.9/29.7).
- 2026-12-05 demo weight (prediction written before the restart at 37.898B): flat DemoReward 75 -> 112.5 (+50%, user). Baseline 37.486-37.896B: demo rate x1e5 1v1 13.4 / 2v2 8.7 / 3v3 4.0 / all 6.8 (halves 5.8, 7.7), demoed % 0.88/0.66/0.35, flat demo share 0.66%, offensive 0.80%, goal 13.2%; ball touch % 2.00/0.89/0.47, speed to ball 575/553/494; five-bot kickoff last 20 41.6/42.6/35.3, random last 10 38.3/39.7/31.2, Nexto last 8 81.5/82.0/79.9. Predict by 38.2B: demo rate all >= 8, flat share 1.1-1.5%. Tools: build/pause_scripts/demo.py, guard7.py. The arena step (read due 38.49B) is overlapped from 37.898B; its last clean view (37.87B): kickoff 43.7/43.9/39.1, random 40.1/42.8/33.0 vs 40.9/42.2/34.7 and 37.4/37.9/29.7.
- 2026-12-05 wavedash chain draft: a physics probe reporting "0 productive" was a setup bug (mirrored rotation matrix; RocketSim right = up x forward). Check the car state after setting it, and test chains by repeating inputs, not single dashes (single floor dash ~0.94 s, chained diagonal dashes ~0.27 s apart).
- 2026-12-05 19:10 demo weight result at 38.20B: prediction failed. Demo rate flat (6.8 -> 6.85 x1e5, last 0.1B 6.4); share rose about by the weight ratio alone (0.66 -> 1.02%). Early readings of 7.9-8.3 over short windows were noise: baseline halves already ranged 5.8-7.7. A +50% weight on a rare event at ~1% share did not move behaviour in 0.3B.
- 2026-12-05 19:55 boost steal result at 38.32B: prediction held (share 0.216 -> 0.341%), but a x1.5 weight alone predicts about 0.32%. Predict a behaviour measure (steals per minute) rather than a reward share when changing a weight; a share prediction mostly restates the weight.
2026-12-05 21:10 ARENA STEP READ at 38.51B (3v3 fraction 0.4333 -> 0.3833 since 37.486B; OVERLAPPED by the demo 112.5 and steal 67.5 changes). Five-bot vs baseline (40.9/42.2/34.7 kickoff, 37.4/37.9/29.7 random): kickoff since step 42.1/41.3/36.6 (+1.2/-0.9/+1.9), random 38.3/41.1/31.8 (+0.9/+3.2/+2.1). Criteria 1v1 >= +1 and 3v3 no worse than -2 on both: met on kickoff, 1v1 random +0.9 just short, 3v3 fine. Since the demo change only: kickoff +0.5/-2.8/+0.3, random -0.2/+2.2/+1.5. Verdict: no harm, small possible 1v1 gain, keep recommended; user to decide.
2026-12-05 21:48 ARENA STEP: user decided to KEEP 3v3 at 38% (PHASE_B_FRAC_3V3 0.3833). Same restart launched the wavedash chain reward (weight 5, aim 0.25 + cooldown 4 s) at 38.614B. Prediction (written before the result): productive chain share rises from about 1.0% to 2-5% per mode by about 39.1B without ball touch under 90% of baseline (2.00/0.89/0.47) or five-bot kickoff last 8 more than 3 below 41.6/42.6/35.3; chain reward share stays under 5%.

2026-12-06 | `tools/trainerctl restart` does not carry `--pulsar3`: it started the default config (checkpoints_6.1, 41.59B) for ~2 min. Caught by the timestep counter (41.6B vs 38.99B expected). The Pulsar3 dir was untouched. Restart as `trainerctl stop` then `cd build && ../tools/run_trainer.sh --detach -- ./GigaLearnBot --pulsar3`, and read Total Timesteps in the boot log every time. | learned

2026-12-06 | Wavedash telemetry at 30 Hz misses about half the dodge landings, and the ones it misses are the productive ones. Offline probe (tools/probes/wavedash_sampling_miss.cpp, real engine): a dodge pressed <= 3 ticks before landing is never seen by WavedashReward::Condition at tickSkip 4, one pressed >= 4 ticks before always is. Live check (first 0.025B of the tick-level probe, WavedashTickProbe.h, every 4th arena stepped tick by tick, physics verified identical in tests/test_wavedash_tick_probe.cpp): wavedashes per car-minute at 120 Hz 3.8 / 3.8 / 4.4 (1v1 / 2v2 / 3v3) vs 30 Hz 1.9 / 2.4 / 2.8; share seen at 30 Hz 43 / 45 / 48%; mean speed gain of the hidden landings +390 to +430 uu/s, of the seen ones about -14 to -18. Every wavedash reward and the chain reward pay only the seen half, which is the half that adds no speed. | learned (first row only; re-read at 0.1B)

2026-12-06 | Wavedash chain pre-registration scored at 39.10B: not discovered at weights 5 / 10 / 15 (productive chain share 1.2 / 1.1 / 0.6% vs target 2-5%, reward share 0.007%). Tick-level probe over 9 rows (0.04B): 120 Hz rate 3.8 / 4.2 / 4.5 per car-minute vs 30 Hz 2.0 / 2.5 / 2.6; 51 / 55 / 53% of landings seen; hidden landings add +333 to +389 uu/s, seen ones -14 to -21. Raising a reward's weight cannot make a signal the detector cannot see: fix the detector first. The probe costs no throughput (mean overall steps/s 65.0k vs 64.0-65.6k before). 1v1 speed to ball has sat under its 95% guard (90.5-92.6%) for 5 reads since the weights rose; cause not isolated. | learned

2026-12-06 | Tick-level detector scored at 39.36B: the chain share of productive dashes is rising (second half of the window 3.5 / 3.3 / 2.7% vs 2.4 / 2.8 / 2.0% over the whole window) but the chain reward share is 0.018% of total reward, so the signal is a hundred times smaller than a healthy reward term. Guard 1v1 speed to ball 93.3% (95% line) has stayed within 90.5-96.7% since 38.9B whatever the wavedash weights were, so it is probably unrelated to them. | learned

2026-12-06 | Offline kickoff check at 40.43B found no kickoff erosion behind the 1v1 slip: mean touch time flat (2.1 s Nexto, 2.3 s Pulsar2, 2.2 s ChronosV2), no-touch 0.0%, goals against 5 s near zero; five-bot 1v1 wins bounced 40.5-46.8% across 8-run blocks, with Nexto and Pulsar2 each down about 3 points. Lesson: read the kickoff panels before concluding a drop is kickoff play. Prediction for the middle-pad BoostSteal change plus WavedashGain 3 / chain 7.5: steal share 0.5-1%, chain reward share 0.04-0.05%, ball touch and speed to ball guards hold; revert the weights if touch falls under 90% or 1v1 speed to ball under 90%.

2026-12-06 | Scored the middle-pad BoostSteal and WavedashGain 3 / chain 7.5 prediction at 40.652B: MET on both numbers. BoostSteal share 0.22-0.34% -> 0.651% (predicted 0.5-1%); chain reward share 0.026% -> 0.047% (predicted 0.04-0.05%); all guards held and the five-bot 1v1 watch line is back at 43.1%. Lesson: reward share scales almost linearly with weight here (chain 5 -> 7.5 gave 0.026 -> 0.047%, about 1.8x for 1.5x weight), so the share is predictable before a change, while the behaviour (chain share of wavedashes about 2-3%) did not move with it.
- 2026-12-06 Pinch telemetry built (tests 758/758). Calibration is deliberate: the flat 1500 uu/s jump is the pinch line, with the 1000 and 2500 tail counts beside it so the line can be judged from the panels rather than guessed. Surface labels are coarse geometry (ball position), not contact normals. Read the first 2-3 hours after the next restart before trusting any rate.
- 2026-12-06 Pinch probe check: team/squeeze pair logic confirmed on the real engine (two blue cars arriving 1-3 ticks apart are credited, 0 ticks apart missed by the 2-tick rule only when contact ticks differ). Team touches read 0.0 live because teammates almost never touch within 2 ticks, not a bug. Caveat: pair counts are per touching TICK, so one 50/50 with several contact ticks counts several times (real-engine head-on: 8 touch ticks gave 12 squeeze counts). Read squeeze as relative, not as events.
- 2026-12-06 evening: the 3 / 7.5 wavedash weights gave a transient volume spike (2.1 -> 4.0-4.3/min at 17:28, easing to 2.5-2.9 by 19:58) with no measured cost; user raised them to 4 / 10. Prediction logged in REWARD_CHANGE_LOG: lasting shift above 3.0/min over two or more 0.1B windows, chain share 0.06-0.09%; a repeat of spike-then-fade would say the weight alone does not hold the behaviour.

2026-12-07 | PINCH + MEGABYTE READ at 42.545B (restart 41.923B with GroundPinch 10 / WallPinch 15, offside removed, Megabyte in training at serve 0.28, Nexto retired). Pinch, 41.6-41.923B (65 rows) vs 42.0-42.545B (116 rows), per car-minute at 120 Hz: good pinches 1.044 / 0.848 / 0.626 -> 1.234 / 0.870 / 0.678 (+18 / +3 / +8%) vs all pinches 6.46 / 4.59 / 3.46 -> 6.71 / 4.60 / 3.46 (+4 / 0 / 0%); toward-net share 0.30 / 0.29 / 0.29 -> 0.32 / 0.29 / 0.30; pinch reward share 0.87-0.94% (under 1%); goal share 11.5 -> 13.0%. Pre-registration MET on the window, BUT the gain peaked near 42.3B and faded: 1v1 good pinches fell 23% over 42.40-42.50B (1.31 -> 1.02) while all pinches held, and 1v1 speed to ball breached its 95% guard for four reads (92.4-93.2%) before clearing at 95.8%. Same spike-then-fade shape as the wavedash weights. Gauntlet, same six bots before and after (no Nexto, no Megabyte), draws as half: kickoff last 5 before 49.3 / 49.2 / 45.2 vs last 5 now 51.3 / 45.8 / 39.5 (2v2 -3.4, 3v3 -5.7); random-start 41.8 / 43.1 / 34.6 vs 42.3 / 41.2 / 32.7. Megabyte share against it since added: kickoff 61.8 / 43.6 / 41.8, random 46.7 / 46.6 / 36.4. Not attributable between pinch, offside removal, Megabyte and Nexto retirement (four changes in one restart). Lesson: a new reward's first-hour gain is not its result; score it again after it has had 0.5B, and a 3v3 kickoff slide of ~6 points arrived with this bundle. | learned (overlapped)

2026-12-07 | PINCH RE-SCORE after 0.5B more (42.546-43.051B, 107 rows, all on RocketSim 0.3.5; stopped at the engine switch so 0.4.0 rows are excluded). Per car-minute at 120 Hz, excluding squeezed pinches, vs the pre-reward baseline 41.6-41.923B: good pinches 1.044 / 0.848 / 0.626 -> 1.146 / 0.860 / 0.679 (+10 / +1 / +8%) vs all pinches 6.46 / 4.59 / 3.46 -> 6.58 / 4.59 / 3.48 (+2 / 0 / +1%). Last 0.25B only (42.8-43.051B): good 1.066 / 0.868 / 0.688 (+2 / +2 / +10%), all 6.42 / 4.52 / 3.51 (-1 / -2 / +1%). Toward-net share 0.30 / 0.29 / 0.29 -> 0.31 / 0.29 / 0.30. Pinch reward share 0.86% (under 1%), goal share 13.2% (guard 11%), ball touch 96 / 100 / 102% of baseline (guard 90%), 1v1 speed towards ball 100.4% of baseline (582.6 vs 580.3; 99.5% in the last 0.25B). Pre-registration still MET on the 0.5B window (good pinches rise faster than all pinches in every mode, no chaos pinching), but the 1v1 gain keeps fading (+18% first window, +10% over this one, +2% at its end) while 3v3 holds (+8 to +10%). Confounded with the reset-mix change at 42.546B (kickoff 0.25 -> 0.20, random up), which started with this window. Kept. Lesson: the pinch reward buys a small, durable team-mode effect and a fading 1v1 one; at weights 10/15 it shapes direction (good vs all) more than volume. | learned (overlapped with P9.A2)
