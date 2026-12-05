# Car energy weight 35 -> 25 (idea 1 of the 2026-12-03 improvement list): plan and pre-registration

Status: **APPLIED 2026-12-03 15:43 at 31.044B** (user: plain cut). Log run_logs/train-20261203-154354.log; checkpoint copy build/carenergy_trim_31044218468; previous binaries and
ExampleMain.cpp in build-uneven/switch/old39. 706/706 tests passed on the new build. Reads: guards at 31.35B, scoring at 32.05B. First rows: car energy share 43% (noisy, too early).
(Written about 15:40, before the restart.)

## Why
CarEnergyPotentialReward is about 49% of reward size; goals about 13% and slowly falling. One lever: the weight, `BuildRewardsPulsar3` in `src/ExampleMain.cpp`.
Boost scale 1.5 (linear), team spirit 0.2 and goal weight 150 stay. A pure weight cut keeps the boost-against-speed trade exactly as it is (fixed 2026-12-02 after the flip audit).

Considered and not chosen: weight 25 with boost scale 2.1 (keeps the value of boost; replay gives a share of about 45%). It makes spending boost dearer against the speed it buys
(10 boost for +300 uu/s: about -2.0 weighted against -0.7 today), bringing back part of what the audit fixed.

## Measurement (CPU replay, 30.900B, 1v1 training reset mix, 914,685 decisions)
Car energy size: speed 57.0%, height 4.8%, boost 38.2%.

## Baseline
- Reward share (last 300 rows): car energy 48.8%, goal 13.3%.
- Kickoff gauntlet, last 20 checks (to 30.995B), five bots 1v1 / 2v2 / 3v3: 36.9 / 31.8 / 21.8%; Nexto 71.4 / 71.4 / 52.6%.
- Random-start, last 10 runs: five bots 34.0 / 31.5 / 19.0%; Nexto 62.5 / 63.2 / 42.0%.
- Training, last 300 rows (1v1 / 2v2 / 3v3): boost 31.3 / 28.1 / 23.2; speed 1361 / 1381 / 1257; speed to ball 578 / 556 / 491; ball touch 2.16 / 0.82 / 0.45%; aerial touch 0.128 / 0.117 / 0.092%.
  Note: this is a different window from the 15-minute updates (last 30 rows).

## Predictions (before the change), read at +0.3B (guards only) and +1B
- Car energy share 39-43%; goal share 14-16%.
- Five-bot kickoff, last 20 checks at +1B: each mode between -1 and +2 of baseline. No large gain expected.
- Speed and speed to ball: down 0 to 4% (the 75 -> 25 cut of 2026-11-26 read about 4% lower speed, cause not established).
- Average boost: within 2 of baseline in each mode.

## Guards (any one: tell the user and propose the revert; never revert without them)
- Five-bot kickoff in any mode more than 3 points under baseline (last 8 checks at +0.3B, last 20 at +1B).
- Speed to ball in any mode under 95% of baseline.
- Average boost down more than 3 in any mode (1v1 low boost was the 1v1 weak situation in docs/SITUATION_DIAG.md).
- Nexto 1v1 last 20 under 66%.

## Success
At +1B no guard broken AND the five-bot or random-start results up by 1 point or more in at least two modes. No guard broken but no gain: report as "no harm, no gain" and the user decides.

## Apply and revert
Stop trainer, keep a copy of the newest checkpoint and the binaries, change 35.f -> 25.f, log in REWARD_CHANGE_LOG, rebuild, run tests, start with
`cd build && ../tools/run_trainer.sh --detach -- ./GigaLearnBot --pulsar3`, check `Save/Load Dir` and that car energy share falls. Revert: 35.f, rebuild, restart.

## Guard read at 0.3B (2026-12-03 17:44, 31.344B): ALL CLEAR
- Five-bot kickoff, last 8 checks (6 of them after the restart): 38.7 / 32.9 / 23.6 (baseline 36.9 / 31.8 / 21.8).
- Speed to ball, last 0.1B: 100.1 / 99.5 / 100.0% of baseline (floor 95%). It dipped to about 95.5% in 3v3 near 31.14B and recovered.
- Boost: +0.6 / +0.8 / +1.3 against baseline (limit -3). Speed +0.7 / -0.1 / +0.1%.
- Nexto 1v1 last 20: 72.4% (floor 66). Car energy share 40.8% (predicted 39-43), goal share 14.6% (predicted 14-16).
- Not a guard: 1v1 rating drifted from about 1600 to about 1560.
- Next: score at 32.05B.

## Interim read at pause (2026-12-03 about 22:00, 31.939B; 0.11B short of the 32.05B score, so NOT the formal score)
- Five-bot kickoff, last 20 checks (all after the restart): 37.6 / 34.2 / 24.8 (baseline 36.9 / 31.8 / 21.8: +0.7 / +2.4 / +3.0).
- Random-start, last 10 runs (all after the restart): 35.1 / 32.8 / 22.2 (baseline 34.0 / 31.5 / 19.0: +1.1 / +1.3 / +3.2). Nexto random-start 67.2 / 64.0 / 48.0.
- Nexto kickoff, last 20: 71.2 / 73.1 / 58.4. No guard broken at any read. Car energy share about 40%, goal about 15.8%.
- Aerial touch dipped about 9-12% around 31.65-31.75B and was back at or above baseline by 31.8B.
- If it holds to 32.05B it meets the success rule. One run, no control: the gain cannot be proven to come from the cut.
- 2026-12-04 00:01: the boost reward changes started at 31.939B, so a 32.05B score would be confounded. The interim read above (passed) is the final read.

## Next cut 25 -> 20 (user decided 2026-12-04 10:25: AFTER the 33.83B zero-boost read and its testing; NOT applied)
Reset slices stay as they are. Needs its own baseline and guards written at that time (same form as above), then change 25.f -> 20.f in BuildRewardsPulsar3, log, test, restart.

**APPLIED 2026-12-04 11:30 at 33.629B** (user moved it up, together with the second zero-boost slice). Predictions at +1B (34.63B): car energy share 37.8% -> 31-34%, goal share 13.9% -> 14.5-16.5%;
speed down 0 to 4%; boost within 3; five-bot kickoff last 20 between -1 and +2 of 39.8 / 36.3 / 30.3. Guards and full baselines: docs/ZERO_BOOST_RESET_PLAN.md (shared restart). Success: no guard broken
and five-bot or random-start up 1 point or more in at least two modes. Revert: 25.f, rebuild, restart (build-uneven/switch/old43).

## Idea for later: remove car energy (user asked 2026-12-04 12:10; NOT planned yet)
Prediction written before any test (low confidence): speed down 3-8%, boost held down 2-6, goal share about 15% -> 21-23%, five-bot down 3-8 points in the first 0.3B, between -4 and +2 at +1B.
Suggested order: score the 25 -> 20 cut at 34.63B, then a 20 -> 10 step, then 0; keep a full checkpoint copy from before as the restore point.

## Gradual path to 15 (user chose "Weight 15", 2026-12-04 about 12:55)
- Step 1, score of weight 20 at 34.63B: if no guard is broken AND five-bot kickoff last 20 is not more than 1 point under its restart baseline (39.8 / 36.3 / 30.3) in any mode, go to 17. Otherwise report and ask.
- Step 2, weight 17 for 0.5B with the same form of guards (fresh baselines at that restart): same rule at its end, then go to 15 and stop to judge at +1B. 12 or lower only if the user asks.
- Each step: backup binary, weight change, tests, restart, boot probe, log line. Goal stays 150. Expected shares at unchanged behaviour: 17 -> about 29%, 15 -> about 27%.

## 2026-12-04 17:10: step to 17 deferred (user: "Yes, wait")
The weight 17 step waits for the kickoff read at about 34.73B (docs/reward_scenarios/KickoffRewards_2026-12-04.md). Weight 20 is still scored at 34.63B; after the kickoff read, apply 17 if the same rule still holds on the checks at that time, and the user is told.

## Interim at pause, 2026-12-04 18:09 (34.577B; 0.05B short of the 34.63B score, NOT the formal score)
Guards all ok; five-bot kickoff last 8 39.0 / 38.2 / 32.4 (restart base 40.4 / 36.6 / 32.4); car energy share 33.5% (predicted 31-34), goal share 14.3% (predicted 14.5-16.5). Score at 34.63B after a resume; weight 17 still waits for the kickoff read.

## 2026-12-04 18:36 car energy SPLIT built (user: "Yes, build split"); NOT yet running
`BuildRewardsPulsar3`: CarEnergyPotential(boostScale 0) weight 20 (motion) + BoostPotentialReward weight 30, both ZeroSum 0.2, linear. Sum equals the former term exactly
(tests/test_car_energy_split.cpp, 500 random 2v2 steps incl. goals and demos; suite 726/726). Takes effect at the next restart (also an automatic crash restart; identical training signal).
Binary and sources before: build-uneven/switch/old49. Share panels: the two parts' shares are NOT additive to the old single share (offsets between speed gained and fuel spent are no longer netted).

### Plan: motion 20 -> 15, boost stays 30 (replaces the planned 20 -> 17 step). After the 34.73B kickoff read; needs the user's go-ahead.
Baseline = boost census 34.577B (docs/BOOST_CENSUS.md). Judged at +0.5B on the census of two checkpoints:
- dodges/min under 10 boost, 2v2 / 3v3: 20.0 / 19.8 -> at least 15% lower
- 3v3 time empty 35.4% -> 31% or less
- small pads/min 2v2 / 3v3: 9.9 / 9.2 -> up at least 0.7
Guards: five-bot kickoff last 20 not more than 1 point under the pre-change last 20 in any mode; speed to ball >= 95%, aerial touch >= 70% of the pre-change window. Revert: motion weight 20.

**2026-12-04 18:39 user go-ahead:** "Yes apply the cut to 15 once kickoff read is done" (motion 20 -> 15, boost potential stays 30). Apply after the kickoff read if no guard is broken; if the read shows stalling again (19 s touched well under 90%), ask first.

## SCORE of weight 20, 2026-12-04 18:55 at 34.639B (applied 11:30 at 33.629B): SUCCESS, all predictions met
- car energy share 37.8% -> 33.0% (31-34); goal share 13.9% -> 15.0% (14.5-16.5); speed 1339 -> 1322, -1.3% (0 to -4%); boost 29.3 -> 29.6 (within 3).
- five-bot kickoff last 20: 39.8 / 36.3 / 30.3 -> 39.3 / 38.2 / 30.3 (between -1 and +2); random-start last 10: 35.4 / 35.0 / 25.1 -> 35.9 / 36.0 / 27.5.
- No guard broken. Confounded: the second zero-boost slice (same restart), its removal, and the kickoff gate change fall inside the window; no control run.
- The step to 17 is replaced by the split and motion 20 -> 15 (below), user-approved 18:39, applied after the 34.73B kickoff read.
2026-12-04 23:11 (35.25B): second clean guard check in a row (3v3 five-bot last 8 30.5). User asked whether to apply the motion cut.

## Motion cut APPLIED 2026-12-04 about 23:50 at the pause (35.336B): motion weight 20 -> 15, stored boost stays 30
User-approved. Built into build/ (suite 726/726); training paused, so it goes live at the next resume together with the split. Binary before: build-uneven/switch/old50 (split, motion 20).
Success at +0.5B after the resume (census of two checkpoints, docs/BOOST_CENSUS.md): dodges/min under 10 boost 2v2/3v3 down at least 15% from 20.0 / 19.8; 3v3 empty 35.4% to at most 31%; small pads/min 2v2/3v3 up 0.7 from 9.9 / 9.2. Guards: five-bot kickoff last 20 not more than 1 point under the pre-change last 20 (base_restart6.json, copy in build/pause_scripts/), speed to ball at least 95%, team aerial at least 70%. Revert: motion 20.
Note: the census baseline is 34.577B; boost has drifted down since (training panels), so part of any difference at the score is not the cut.
Resumed 2026-12-05 00:00 from 35.336B (boot probe 10/10): split and motion 15 live; score by census at about 35.84B.
2026-12-05 00:46 (35.47B): five-bot kickoff 1v1 last 8 37.1, under the 37.4 floor (6 of those 8 checks are pre-cut; 2 since the cut read 35.9). Reported to the user and asked.
2026-12-05 about 00:50 user: keep the motion cut and recheck 1v1 at the next update (needs about 4 post-cut kickoff checks; floor 37.4 on last 8; also read the since-restart figure).
2026-12-05 01:16 recheck (35.54B, 4 post-cut checks): five-bot 1v1 37.1 (floor 37.4), single checks rising 35.6 / 36.2 / 37.1 / 39.4; 2v2 40.2, 3v3 33.9. 1v1 per bot since cut vs pre 20: Pulsar2 32.8 vs 40.4, ChronosV2 16.4 vs 20.8, others within 2.2. Kept running.

## SCORE of the motion cut (20 -> 15), 2026-12-05 about 03:15: FAILED its boost targets (guards ok)
BoostCensus argmax vs Nexto, checkpoints 35.826B and 35.850B (logs build/boost_census/score_*.log), baseline 34.577B.
- dodges/min under 10 boost, 2v2 / 3v3: 20.0 -> 18.4 (-8%) / 19.8 -> 18.1 (-9%); target at least -15%: MISS
- 3v3 empty%: 35.4 -> 40.0 (37.8, 42.2); target at most 31: MISS (wrong direction)
- small pads/min 2v2 / 3v3: 9.9 -> 10.6 (+0.67) / 9.2 -> 9.5 (+0.22); target +0.7: MISS
- guards: five-bot kickoff last 20 39.3 / 39.1 / 31.5 (before the cut 39.4 / 38.2 / 28.7), speed to ball and team aerial ok
- other: average boost 2v2 44.3 -> 38.5, 3v3 38.2 -> 35.5; team dodge rates at 10-50 and over 50 boost -18% to -35%
- caveats: baseline is 0.76B before the cut and training boost drifted before it; 1v1 census swings widely between checkpoints 25M apart (empty 20.5 vs 34.6)
Revert (motion 20) proposed and asked; nothing changed yet.
2026-12-05 05:45 (36.246B): training avg boost has recovered since the census (35.76-35.86B 29.2 / 29.5 / 24.6 -> 36.14-36.24B 33.0 / 32.1 / 27.3), motion still 15; two Nexto retirement restarts overlap. Revert question still open.
2026-12-05 13:54 (37.486B): user decided to KEEP motion 15. Five-bot kickoff last 20 then: 40.9 / 42.2 / 34.7 (before the cut 39.4 / 38.2 / 28.7; the gain is not attributable to the cut alone).
