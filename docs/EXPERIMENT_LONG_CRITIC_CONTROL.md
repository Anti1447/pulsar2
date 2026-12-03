# Comparison run: long goal critic at 25% against the previous mix

Pre-registered 2026-11-30 about 14:50, at about 21.9B, before the comparison starts. User: "Yes and auto start at 22.6B".

## Question
Is the bot better after about 1B steps with the long goal critic at 25% than after the same steps with the previous mix?

| Arm | Main / short / long / seek | Config (ConfigurePulsar3) |
|---|---|---|
| 25% mix (running since 21.614731346B) | 51.9 / 20 / 25 / 3.1% | mainScale 0.6695, long beta 0.3225 |
| Control (previous mix) | 57.5 / 20 / 19.4 / 3.1% | mainScale 0.742, long beta 0.25 |

Both start from `build/checkpoints_pulsar3_fork_long25` (21.614731346B). E = the checkpoint at which the 25% arm is stopped (first
check at or after 22.6B). The control runs to the same E. No other training change during either arm.

## Steps
1. At >= 22.6B: `tools/control_long25.sh start` (pre-approved; stops, saves `build/h2h_long25/mix_<E>`, parks the 25% lineage in
   `build/checkpoints_pulsar3_arm_long25`, copies the fork to the live folder with only the wandb run id removed, builds the previous
   mix, starts, verifies; undoes itself on failure). Not started if the user stopped the trainer, or if the 22.11B guard broke and
   the user has not answered.
2. A watcher (`pulsar3-control25-watch`) saves the control checkpoint closest to E as `build/h2h_long25/control_<steps>`.
3. Once that exists and the control gauntlet log reaches E: head to head (CPU, niced; about 15 minutes per 6000 goals):
   `CUDA_VISIBLE_DEVICES= OMP_NUM_THREADS=4 GGL_H2H_A=<mix dir> GGL_H2H_B=<control dir> GGL_H2H_GOALS=6000 GGL_H2H_MODES=1
   GGL_TEST_FILTER=HeadToHead nice -n 10 build-uneven/GigaLearnTests` (full paths for A and B). 2v2 / 3v3 (3000 goals each) are
   reported only. Then `tools/score_control_long25.py <25% bot's 1v1 share>`.
4. Report and ask the user. Nothing switches by itself; the control keeps training while waiting.

## Rules (windows (E-0.3B, E] in each arm)
| Measure | 25% mix better | Control better |
|---|---|---|
| Head to head 1v1, 25% bot's share of 6000 goals | >= 52% | <= 48% |
| Gauntlet all-mode (mean of 1v1, 2v2, 3v3 over all five bots), difference | >= +1.5 | <= -1.5 |

- **Passes** (further raise may be discussed; user decides): at least one measure says better and neither says worse.
- **Tie**: keep the previous mix. **Worse**: keep the previous mix. **Measures disagree**: the user decides.
- Void (ask the user): another training change during an arm, a restored checkpoint, or fewer than 5 gauntlet checks in a window.
  Crashes that auto-restart are reported.
- Keeping the 25% mix: `tools/control_long25.sh finish keep25` (only on the user's word). Keeping the previous mix: the control
  lineage simply continues. Nothing is deleted either way.

## Prediction and limits
Prediction: **tie** (a small step over about 1B steps). One run per arm and one checkpoint pair: two runs from the same start can
drift apart by chance, and one checkpoint can differ from its neighbours by more than the head-to-head standard error (about 0.65%
at 6000 goals). A pass is evidence, not proof. This tests only the long-critic step, not the goal critics as a whole.

## Tests before arming (2026-11-30)
Sandbox rehearsal with a fake trainer and build: refusal when stopped, undo after a failed build and after an unconfirmed mix, full
start, refusal of a second start, watcher choice, `finish keep25`. Scorer on identical logs: tie. Head to head on live checkpoints:
300 goals in 41 s. The real stop / build / start of this script has not run.

## Amendment 2026-11-30 about 23:55 (user; set at the start of the control arm, before any control result)
User: "After you do the control arm, can we select the better performing arm in a head to head match across all 3 modes and choose the
model with the better win results, and factor in gauntlet performance as well?" This replaces the verdict part of Steps 3-4 and Rules.
- Head to head: 6000 goals in each of 1v1, 2v2 and 3v3 (`GGL_H2H_MODES=123 GGL_H2H_GOALS=6000`). H = mean of the 25% bot's three shares.
- Gauntlet difference d: unchanged (all-mode, same window).
- H >= 51 picks the 25% mix, H <= 49 picks the control, unless the gauntlet says the opposite by 1.5 or more (then the user decides).
- H between 49 and 51: d >= 1.5 or <= -1.5 decides. Both within noise: the arm with the higher H.
- The pick is applied without asking (`tools/control_long25.sh finish keep25` if the 25% mix; otherwise the control keeps training),
  and reported. Score: `tools/score_control_long25.py <1v1> <2v2> <3v3>`.
- After the pick is in place: WallJumpToBall 15 -> 30 in the Pulsar3 stack (user-directed, same request). Not before: it would void
  the comparison. Baseline share before the change: 1.9% (25% arm end), 2.3% (first control metrics).
- Same restart (user, 2026-12-01: "hold off [on the wall-touch reward] and instead decrease aerial touch reward and consecutive air
  touch rewards to -50% after comparison"): AerialTouch 60 -> 30 and ConsecutiveAirTouch 60 -> 30, Pulsar3 stack only.
- Revised 2026-12-01 (user: "Don't increase walk to air just decrease aerial touch then"; read as wall-to-air = WallJumpToBall):
  the ONLY reward change after the pick is AerialTouch 60 -> 30. WallJumpToBall stays 15, ConsecutiveAirTouch stays 60. This
  replaces the two reward bullets above.

## Run record
- 2026-11-30 about 14:50: armed in the 15-minute checks; 25% arm running (21.90B). Start expected about 18:00.
- 2026-11-30 about 17:50: trainer paused by the user at 22.525087515B (testing); 25% arm not yet at 22.6B, start still pending.
- 2026-11-30 19:01: trainer resumed (log train-20261130-190120.log); checks recreated; start due at 22.6B.
- 2026-11-30 about 19:05: paused again by the user at 22.535277481B; checks cancelled; start still pending.
- 2026-11-30 21:13: trainer resumed (log train-20261130-211325.log); checks recreated; start due at 22.6B.
- 2026-11-30 about 21:25: auto start HELD at the user's request until a bot-vs-bot benchmark is done.
- 2026-11-30 about 21:28: trainer paused at 22597066176 for the bot-vs-bot benchmark (user chose pausing); checks cancelled.
- 2026-11-30 23:50: trainer resumed after the benchmark (log train-20261130-234915.log), with Rocket League open (user chose to resume anyway).
- 2026-11-30 about 23:51: `control_long25.sh start` launched past 22.6B (benchmark finished; user resumed).
- 2026-11-30 about 23:55: control arm STARTED from 21.614731346B (previous mix confirmed: main scale 0.742, log train-20261130-235146.log); E = 22.602576700B; 25% lineage parked; watcher active; previous binaries build-uneven/switch/old26.
- 2026-12-01 about 05:00: head to head QUEUED in the background (starts when the watcher saves control_*; log build/h2h_long25/h2h.log). Do not launch a second one.
- 2026-12-01 about 05:58: head to head so far: 1v1 25% bot 47.10%, 2v2 49.23% (6000 goals each); 3v3 running. The 25% mix needs 3v3 > 53.67%.
- 2026-12-01 06:10: head to head done (mix_22602576700 vs control_22600214462, 6000 goals per mode): 25% bot 47.10 / 49.23 / 50.07%, mean 48.80%.
  Gauntlet all-mode (6 checks each) 25% 24.552, control 23.990 (+0.561; 1v1 +2.743, 2v2 -0.451, 3v3 -0.608). Nexto 1v1 57.99 vs 61.46.
  **VERDICT: control (previous mix) picked.** It simply keeps training; the 25% lineage stays parked in checkpoints_pulsar3_arm_long25.
  Limits: one run and one checkpoint pair per arm; 1v1 carries most of the head-to-head gap. Prediction was a tie.
- 2026-12-01 06:11: control arm keeps training; AerialTouch 60 -> 30 applied by restart at 22.800272B (log train-20261201-061119.log). Comparison closed.
