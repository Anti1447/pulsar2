# Plan: anneal the main (reward) critic out of the policy advantage, in favour of the SHORT goal critic (pre-registration, 2026-12-02)

Status: **PLAN, approved to start automatically (user, 2026-12-02: "start it automatically after pending 2 is successful"). Not applied yet.** User idea 2026-12-02: "do GCO again, but anneal the reward critic out in favor of the goal critic mix", leaning
towards the short-horizon goal critic. Lessons entry: docs/LESSONS_SIM.md P14.A17. Not before P14.A16 (boost curve) has read out.

## What changes (one lever: the weights in `ConfigurePulsar3`, nothing else)
The policy advantage is `main (scaled, centred part) + shortBeta x short goal + longBeta x long goal + seek`, each in units of the advantage
standard deviation (`Util/CriticMix.h`). Now: main 0.742, short 0.258, long 0.25, seek 0.04 = shares 57.5 / 20 / 19.4 / 3.1%.
The short goal critic is goals-only at the main critic's horizon (gamma 0.99846, 15 s half-life); the long one is goals-only at 77 s.
The main critic keeps training on the full shaped reward (diagnostics, value baseline) and every reward stays in the stack; only its
weight in the policy advantage falls. The short critic takes over exactly the weight the main critic gives up; long and seek stay put.

| Stage | main (mainScale) | short (goalCriticShort.beta) | long (goalCritic.beta) | seek | Shares main / short / long / seek |
|---|---|---|---|---|---|
| S0 now | 0.742 | 0.258 | 0.25 | 0.04 | 57.5 / 20.0 / 19.4 / 3.1 |
| S1 | 0.50 | 0.50 | 0.25 | 0.04 | 38.8 / 38.8 / 19.4 / 3.1 |
| S2 | 0.25 | 0.75 | 0.25 | 0.04 | 19.4 / 58.1 / 19.4 / 3.1 |
| S3 | 0.00 | 1.00 | 0.25 | 0.04 | 0 / 77.5 / 19.4 / 3.1 |

Each stage runs **2B steps** (user, 2026-12-02: more gradual; about 9 hours at 60k steps/s, so the whole anneal is about 8B steps, a day and a half),
then a restart with the next row. The total weight stays 1.29, so the update size is comparable. Start from the current checkpoint, on this
lineage, with a copy of the checkpoint folder kept at each stage.

## Why short, and how sure I am
- The short critic sees goals within about 15 s, close to the actions that caused them. The long critic spans whole episodes, where
  goals are far apart and mostly down to other cars and luck, so its advantage is noisier per action.
- Evidence so far, thin: the controlled comparison of a 25% long critic against the 19.4% control picked the control (head to head
  47.1 / 49.2 / 50.1, gauntlet +0.56 for the 25% arm: nothing to show for more long). Raising the short critic 12.5% to 20% passed its checks.
  The two critics predict outcomes about equally (value-outcome correlation 0.63 and 0.64, explained variance 0.95 for the short one).
- Not proven: one comparison, effect sizes small. Keep long at 19.4% as the strategic anchor; do not remove it.

## Risks
- Goals are 12% of the reward signal; goal-only advantages are noisier, so learning can slow.
- Skills learned through dense rewards (aerials, wall play, flip resets, wavedashes) may fade without that signal.
- A bigger share on the short critic makes the policy lean on its errors; it is the only critic that matters at S3.

## Measures and guards (baseline = the 500M before each stage starts)
- Read at 1B and at 2B into each stage. Pass a stage if all hold over its last 1B: Nexto 1v1 last 16 at least 54%; five-bot gauntlet (1v1, 2v2, 3v3) not more than 2 points under baseline
  on the last 4 checks; ball touch not below 0.70%; aerial touch not below 0.085% (now about 0.108%); speed to ball not below 530 uu/s;
  entropy within -0.02 / +0.03 of baseline; no crash; goal critic value-outcome correlation not below 0.55.
- Fail at both reads (1B and 2B) of a stage: step back one stage (previous row), keep that setting and tell the user. A miss at only one read: stay in the stage for another 1B, then re-read. Never go forward on a miss.
- At S3, compare after 2B against the S0 baseline, and ask the user before anything else (for example removing shaped rewards).
- Panels: `GoalCriticShort/Blend BetaEff`, `GoalCriticShort/Main Scale` (must show the stage's values: otherwise the stage is void),
  `Policy Entropy`, the DODGE and play panels, `tools/pulse.py`.

## Predictions (written before any stage)
- S1 and S2: no measurable change beyond noise; S3: aerial and wall play down a little (0 to 15%), dodges and energy-driven habits down,
  Nexto 1v1 last 16 within 4 points of baseline. If S1 already fails a guard, the idea does not work on this lineage.

## Revert
`goalCriticShort.mainScale = 0.742`, `beta = 0.258` (S0), rebuild, restart; or restore the saved stage copy.

## Automatic start and stage changes (approved 2026-12-02)
- **Start:** `tools/gate_boost_curve.py <restart step>` reads P14.A16 (boost curve) 0.3B after its restart. SUCCESS = guards hold and the
  low/high-boost dodge ratio is 1.5 or below (it was about 2.1): the check job runs `tools/apply_anneal_stage.sh 1` by itself.
  NEUTRAL (guards fine, ratio not reduced) or HARM (a guard fails): the anneal does **not** start; the user is asked.
- **Stages:** `tools/gate_anneal_stage.py STAGE START AT` is read at 1B and 2B into each stage. PASS at 2B advances (`apply_anneal_stage.sh S+1`);
  FAIL at both reads steps back (`apply_anneal_stage.sh S-1`); FAIL at only one read re-reads at 3B. State is in `ANNEAL_STATE.json`.
- **End:** after S3 passes the job stops and asks the user. It never removes shaped rewards by itself.
- `apply_anneal_stage.sh` saves the newest checkpoint (`build/anneal_stageN_<step>`) and the binaries (`build-uneven/switch/oldNN`) first and rolls back
  if the build, config dump or restart check fails.

**2026-12-02 21:30 (user): stage gate speed-to-ball rule changed** from the aggregate floor 530 to PER MODE: each of 1v1/2v2/3v3 >= 95% of its mean over the 500M before the stage start (tools/gate_anneal_stage.py). Reason: the aggregate is mix-biased by the 1v1->3v3 arena shift (~-6.6). All other guards unchanged. The 28.278B stage 2 1B read FAILED under the OLD rule (only speed); the 2B read (29.278B) uses the new rule.

**2026-12-03 00:15, STEPPED BACK to stage 1 (user approved)** from the current weights at 28.804B (mix only; main 0.5 / short 0.5). Stage 2 regressed steadily: speed to ball 1v1 92.0% / 2v2 94.9% of the pre-stage baseline at 28.75B. Copy build/anneal_stage1_28796027716, old binaries build-uneven/switch/old36. HOLD: no automatic advance. Recovery check at 29.304B vs the pre-stage-2 baseline (26.778-27.278B: speed 607.1/571.7/497.3, each >= 95% over the last 0.25B; five-bot 1v1 last 4 >= 33.2). If not recovered: the user may restore build/anneal_stage2_27270926305.
