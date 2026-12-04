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
