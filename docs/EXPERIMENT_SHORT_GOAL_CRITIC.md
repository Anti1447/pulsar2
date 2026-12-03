# Experiment: short goal critic in the policy mix (1B steps)

Pre-registered 2026-11-28 about 23:15, **before** the switch. User-requested. Lessons file: P14.A3.

## Change (one lever)
Short-horizon goal critic into the policy advantage at std 0.161 x the dense advantage std; main critic weight 1 -> 0.84.
Nominal critic shares main / short / long / seek: 77.5 / 0 / 19.4 / 3.1% -> 65.1 / 12.5 / 19.4 / 3.1%. Critic targets unchanged.
No other change to rewards, reset mix, opponents or configuration during the run; if one is made, say so here (it confounds the result).

## Windows and measure
- Fork point F = the checkpoint saved at the switch. End E = F + 1.0B.
- Pre window (F - 0.3B, F]; post window (E - 0.3B, E]. About 6 gauntlet checks each (96 games per bot, mode and check).
- Script: `python3 tools/exp_critic_mix.py F E` (billions). Baseline and natural spread: `python3 tools/exp_critic_mix.py F`.
- "Natural" 1B change = the same pre/post statistic at 20 fork points over the 2B before 15.17B (overlapping, so the effective
  sample is only about 2-3 independent windows; the all-history spread from 8.2B is given for comparison). That history contains
  other reward changes, so the band is a rough yardstick, not a proper null distribution.

Baseline at 15.17B: gauntlet 1v1 26.7%, 2v2 14.7%, 3v3 9.9%, all-mode mean 17.1%; Nexto 1v1 40.5%; ratings 1317 / 644 / 528,
mean 830.

## Hypotheses (change = post minus pre)

| # | Hypothesis | Supported if | Refuted if | Otherwise | Natural recent p10 / p50 / p90 |
|---|---|---|---|---|---|
| **H1 (primary)** | The mix raises gauntlet win rate faster than usual | all-mode change > **+3.2** points | change < **-0.5** | inconclusive | -0.5 / +2.2 / +3.2 |
| **H2 (primary)** | The mix raises self-play ratings faster than usual | mean of the three ratings > **+26** | change < **+8** | inconclusive | +8 / +18 / +26 |
| H3 | Nexto 1v1 improves faster than usual | > **+6.0** points | < **-3.7** | inconclusive | -3.7 / +2.8 / +6.0 |
| H4 | Less main-critic weight weakens shaped movement habits | car speed < **-38** uu/s or touch ratio < **-0.014** points | both above those | - | speed -38 / -3 / +23; touch -0.014 / +0.018 / +0.055 |
| H5 | More goal-only signal does not destabilise learning | entropy change within **-0.006 .. +0.013** and no crash | outside | - | -0.006 / +0.005 / +0.013 |
| M0 (check) | The lever is really on | `GoalCriticShort/Blend BetaEff` > 0 and Main Scale 0.84 in every sampled iteration | otherwise the experiment is void | - | - |

Overall call: **success** = H1 and H2 both supported; **partial** = one supported, neither refuted; **harm** = either refuted;
anything else **no detectable effect**.

## What this can and cannot show
One run, compared with its own past, gives a correlation. The run was already improving (1v1 rating and 3v3 results rising),
and both gauntlet and ratings usually rise by themselves; that is why "supported" needs a change above the usual 90th percentile.
Even then the cause is not established. A causal answer needs a **control arm**: 1B steps from the saved fork checkpoint with the
mix off (about 5 more hours), then compare the two arms. The fork copy is kept for that.
Self-play ratings are measured against old versions of the same bot and overstate skill; treat the gauntlet as the stronger measure.

## Guard (checked in the 10-minute updates; ask the user before reverting)
- Nexto 1v1 over the last 16 checks more than 6 points under 38%, or
- mean of the last 20 rating readings more than 35 under 1311 (1v1) / 639 (2v2) / 516 (3v3).
Revert: `goalCriticShort.beta = 0`, `mainScale = 1`, rebuild, restart (same checkpoint), or restore the fork copy.

## Control arm (user, 2026-11-28 about 23:18; planned before any result)
1B steps from the **same fork checkpoint** F with the mix **off** (beta 0, mainScale 1), otherwise identical code and settings.

Order: (1) at E, score H1-H5 against the mix's own past (no action); (2) `tools/control_arm.sh start` parks the mix lineage in
`build/checkpoints_pulsar3_arm_mix`, copies the fork to the live folder (only the wandb run id removed, so it logs as a new run),
builds with the mix off and starts - **started automatically**; (3) when the control reaches F + 1B, compare the arms (C1-C5) and
score H1-H4 again as mix-versus-control; (4) act as below. Nothing is deleted.

Comparison, mix minus control, post window (F + 0.7B, F + 1.0B] of each arm:

| # | Measure | Mix better | Control better | Otherwise |
|---|---|---|---|---|
| **C1 (primary)** | head to head, 1v1, 6000 goals, mix's share of goals (`tests/test_head_to_head.cpp`) | >= **52%** | <= **48%** | even |
| C2 | head to head, 2v2 and 3v3, 3000 goals each | >= 52% | <= 48% | even |
| **C3 (primary)** | gauntlet all-mode win % | >= **+1.5** | <= **-1.5** | no detectable difference |
| C4 | Nexto 1v1 win % | >= +6 | <= -6 | no detectable difference |
| C5 (weak) | mean of the three ratings | >= +15 | <= -15 | no detectable difference |

C5 is weak because each arm's ratings are measured against its own past versions. Still one replicate per arm: two runs from one
start can drift apart by chance, so a pass is evidence, not proof.

Head-to-head command (checkpoint folders = the newest numbered folder of each arm at or just after E):
`GGL_H2H_A=<mix ckpt> GGL_H2H_B=<control ckpt> GGL_H2H_GOALS=6000 GGL_H2H_MODES=1 GGL_TEST_FILTER=HeadToHead build-uneven/GigaLearnTests`
Sanity run (fork against itself, 200 goals): 45.5% +- 3.5, as expected for equal bots.

## Decision after both arms (user, 2026-11-28, before any result)
User: "evaluate the hypotheses based on the control and the goal critic added after 1B steps, then take action accordingly if the
goal critic is worse or the same or better". This **replaces** the earlier same-evening rule (keep or revert at E from the mix's
own past, `exp_critic_mix.py` DECISION line), which is no longer acted on. Claude's definitions of the three outcomes and actions:

| Verdict | Condition | Action (pre-approved) |
|---|---|---|
| **Better** | C1 and C3: at least one says "mix better", neither says "control better", AND the other is not below even: C1 >= 50% and C3 >= 0 | `control_arm.sh finish keep`: resume the **mix** lineage with the new mix |
| **Worse** | C1 or C3 says "control better" and neither says "mix better" | `finish control`: keep training the **control** lineage, old mix |
| **Same** | neither primary says anything, or "mix better" with the other below even | `finish control` (tie goes to the old setup) |
| Conflict | one primary says "mix better", the other "control better" | ask the user |

"The mix caused an improvement" is claimed only if C1 AND C3 both say "mix better"; a "Better" verdict from one of them is reported
as weaker evidence. Void (ask the user) if M0 failed, another training change was made during either arm, a window has fewer than 5
gauntlet checks, or a checkpoint had to be restored.

## Run record
- Switch: stopped 23:10, **F = 15.156554837B**; fork copy `build/checkpoints_pulsar3_fork_criticmix` (6.5 GB, checkpoint folder
  verified identical). Previous binaries `build-uneven/switch/old18`. Restarted 23:12 (log `run_logs/train-20261128-231216.log`).
- M0 first iteration: BetaEff 0.255, Main Scale 0.84, short injected 0.0201 against long 0.0306, entropy 0.683, KL 0.0034.
- Pre-deploy: 666/666 tests, CPU smoke on a checkpoint copy.
- **E = 16.156554837B** (expected about 04:00 on 2026-11-29): run `python3 tools/exp_critic_mix.py 15.156554837 16.156554837`.
- Pause: stopped by the user 23:21 at 15.182453481B (packaged as Pulsar3 v1.0.12); one-off systemd timer `pulsar3-resume.timer` resumes at 2026-11-29 05:00. Not a training change. Expected: E about 09:50, control end about 15:00.
- **POSTPONED** by the user 2026-11-28 about 23:45, after about 26M steps (to 15.182453481B). Not scored; no control arm ran; the 05:00
  timer was cancelled; the mix is off. Rewards and arena layout changed at the restart, so a later run needs a NEW fork copy and
  fresh baselines; `tools/control_arm.sh` has the old F and E hard-coded and must be updated first.
- 2026-11-29 15:36, 18.035B: the user switched the mix on again at a 15% share (not this experiment; see docs/LESSONS_SIM.md P14.A4).
