# Boost rewards audit: SupportingPlayerBoostMaintenanceReward and BoostStealReward (2026-12-03)

## Fixed the same night (user: "Fix both first"); everything below the line is the audit of the forms as supplied
- SupportingPlayerBoost: registered as ZeroSumReward(TEAM_SPIRIT), weight 1; demoed cars neither paid nor counted as first man. The 70 cap is unchanged.
- BoostSteal: any opponent corner big-pad pickup pays (0.18 + 0.05 x emptiness) x gain/100; radius 250; side pads dropped; demoed never; weight 30 (max 6.9). Still bare.
- Engine drive-overs: 100 of 100 pickups paid. All tests pass.
- Size after the fixes (same CPU play): support (zero-sum magnitude) 0.133 / 0.137 per car-step in 2v2 / 3v3, about 9% of all reward (perhaps 4-9% at training boost levels); steal about 0.1%.
- Remaining risk: zero-sum nets out in mirror play, but a side whose supporters bank more boost than the other still earns by waiting. Guard and viewer watch below stand
  (support share over 15%; second/third man idling on a full tank).

- Weight then set to 0.5 before the first run (user): estimated share about 5% from CPU play, perhaps 2-5% at training boost levels. Guard: share over 8%.

---

User supplied both ("add this guy in at weight 1.f", then "and add this ... then reward audit and add scenarios"). Also in the same change: GuardedPickupBoost 10 -> 15.
Added with their logic unchanged. Intent taken from the header comments (not separately confirmed). Tests: tests/test_supporting_boost.cpp (713/713 pass).
Registration (BuildRewardsPulsar3): both bare (no ZeroSum), weight 1.f, no stepScale. **No weight was given for BoostSteal; 1.f assumed.**

## SupportingPlayerBoostMaintenance (continuous, individual, positive)
| scenario | value per step | verdict |
|---|---|---|
| 1v1, any boost | 0 | aligned |
| first man, 100 boost / supporter 100 | 0 / 0.5 | aligned |
| supporter 39.9, 40, 55 | 0, 0, 0.25 | aligned |
| supporter 70 and 100 | 0.5 both | MISALIGNED with the comment: capped at 70, not 100 |
| 3v3, two supporters | 0.5 each | aligned |
| exact distance tie | 0 for both | edge, harmless |
| demoed supporter with 100 | 0.5 | MISALIGNED |
| demoed teammate counted as first man | supporter paid | AMBIGUOUS |
| team parked far with full tanks | +1.0 per step to that side, nothing charged | breaks zero-sum |

Size (CPU self-play, 31.939B, seeded starts, 30 s): 0 / 0.113 / 0.144 per car-step in 1v1 / 2v2 / 3v3; 27% / 35% of car-steps paid in 2v2 / 3v3. Scaled against car energy
(40% of the stack) with the 240/341/443 mix this is **about 9% of all reward**; CPU play held 44-46 boost against 23-29 in training, so expect roughly 4-9% at first, rising if cars hoard.

Farming: yes. A supporter sitting still with 70+ boost earns 15 per second (30 Hz): **10 s of waiting = one goal (150)**. Nothing requires moving, spending or ever helping.
Not zero-sum, so it pays in mirror self-play too and raises the cost of ending an episode: a stream of 0.144 is worth about 93 discounted (gamma 0.99846), a steady 0.5 about 325,
against Goal 150. Spending boost below 70 costs income (pulls against going for the ball).
Suggested fix (not applied): wrap in ZeroSumReward, skip demoed cars, and consider requiring movement; or lower the weight.

## BoostSteal (event, individual, positive)
| scenario | value | verdict |
|---|---|---|
| opponent corner pad from 0 / 9.9 boost | 0.230 / 0.225 | aligned |
| from 10 or 40 boost | 0 | **MISALIGNED**: gain > 90 means only cars under 10 boost can ever be paid |
| midfield side big pads (x = +-3584, y = 0) | 0 always | MISALIGNED: listed but fail the |y| > 1000 test, so every paid steal is a corner and gets the corner bonus |
| own pad, small pad, demo respawn tank | 0 | aligned |
| orange mirrored | 0.230 | aligned |
| 3D distance 190 vs 200 along the floor | 0.23 / 0 | the 56 uu pad height counts |
| REAL ENGINE: 80 drive-overs of an opponent corner pad, empty tank | 55 paid, 25 missed | **MISALIGNED**: the pad triggers at about 204-211 uu, outside the 200 test (31% missed) |

Size (same CPU play): paid steals 0.42 / 0.11 / 0.09 per car-minute (1v1 / 2v2 / 3v3), against 1.12 / 0.41 / 0.33 real opponent corner pickups. **At weight 1 it is about 0.001% of reward: no effect.**
Farming: none worth anything at weight 1. At a large weight, it would reward emptying the tank before an opponent corner (at most 2 pads per 10 s).
Suggested fix (not applied): pay on any pickup scaled by boost gained, radius about 250, drop or fix the side pads, weight in the tens.

## Pre-registration (if run as they are; all three changes share one restart, so they cannot be told apart)
- Baseline: car energy trim reads at 31.94B (docs/CAR_ENERGY_TRIM.md).
- Predictions at +0.3B: SupportingPlayerBoost share 2-5% (weight 0.5); BoostSteal under 0.3% (fixed form); average team-mode boost up 3 or more; time-empty and pads per minute better against Nexto (docs/PAD_PICKUP_DIAG.md).
- Guards: five-bot gauntlet any mode more than 3 points under baseline (last 8); speed to ball or ball touch in any mode under 90% of baseline; Nexto 1v1 last 20 under 66%; SupportingPlayerBoost share over 8%.
- Watch in the viewer: second/third man standing still with a full tank.
- Revert: delete the two lines and set GuardedPickupBoost to 10.f (binaries before: build-uneven/switch/old40).

## Restart
- Started 2026-12-04 00:01 from checkpoint 31939434415 (run_logs/train-20261204-000104.log). First 2 rows: SupportingPlayerBoost share 3.0%, BoostSteal 0.1%. Guard read at about 32.24B.

## 2026-12-04 01:26: both new weights +50% (user-directed)
- SupportingPlayerBoostMaintenance 0.5 -> 0.75, BoostSteal 30 -> 45; restarted from 32165995314. Revert: 0.5f / 30.f (binary before: build-uneven/switch/old41; before all boost changes: old40).
- Interim read of the first weights at 32.16B (0.23B, not the planned 0.3B): support share 3.3%, steal 0.11%; boost vs baseline +0.3 / +0.3 / 0.0; five-bot kickoff since restart (4 checks) 40.4 / 34.2 / 26.5; Nexto 1v1 last 20 72.4%; speed to ball 97-101%; ball touch 1v1 recovered to 2.07%; no guard broken. Team boost prediction (+3) not met at that point.
- Guard read moved to 32.47B (+0.3B from this change), same baselines (31.94B) and guards. Share predictions scale: support about 3-7% (guard still over 8%), steal under 0.45%.

## 2026-12-04 formal read at 32.50B (0.56B after the first change, 0.33B after the +50%)
- Guards, none broken: five-bot kickoff last 8 39.3 / 35.5 / 24.5 (baseline 38.2 / 35.9 / 27.0; 3v3 -2.5, guard -3); speed to ball 99.5-102.7%; ball touch at or above 99% of the 31.94B window; Nexto 1v1 last 20 75.1%; support share 4.9%.
- Shares met: support 4.9%, steal 0.16%. Team-mode boost prediction (+3) NOT met: +0.6 / +0.8 vs baseline (+0.2 in 1v1).
- Pad test vs Nexto (CPU, argmax; logs build/boost_read/, build/zb_ckpt/pad.log). Mean of 4 pre-change checkpoints (31.80, 31.875, 31.925, 31.939B) -> 2 post (32.35, 32.475B; 32.475 run twice):
  time empty % 1v1 19 -> 29, 2v2 26 -> 29, 3v3 34 -> 40; average boost 36 -> 32, 39 -> 40, 35 -> 33; small pads/min 11.7 -> 11.0, 9.8 -> 9.9, 8.8 -> 8.8; big pads/min 2.6 -> 2.2, 2.9 -> 3.4, 2.7 -> 2.9.
  Prediction (time empty and pads better) NOT met; 1v1 time empty is worse with no overlap between pre and post checkpoints. Two post checkpoints only; no control run.

## 2026-12-04 05:53 second read at 32.82B
- Five-bot kickoff last 8: 38.0 / 35.5 / 25.9 (baseline 38.2 / 35.9 / 27.0). Random-start (single run, 32.78B) 36 / 33 / 23 (34.0 / 31.5 / 19.0). Nexto last 8 75.4 / 75.7 / 59.5. No guard broken.
- Training boost vs baseline: +0.2 / +0.8 / +0.8 (prediction +3 in team modes still not met).
- Pad test vs Nexto, one checkpoint (32.800B): time empty 23 / 29 / 34% (pre-change mean 19 / 26 / 34; 32.35-32.475B was 29 / 29 / 40), average boost 34 / 37 / 38 (36 / 39 / 35), small pads/min 12.2 / 10.2 / 9.1 (11.7 / 9.8 / 8.8), big 2.3 / 3.2 / 3.2 (2.6 / 2.9 / 2.7). The 1v1 time-empty problem seen at 32.35-32.475B has mostly gone; 1v1 is still slightly above the pre-change range (18-21%).

## 2026-12-04 07:10 decision: KEEP (user)
- Pickup 15, support 0.75 (ZeroSum), steal 45 stay. At 33.00B: five-bot kickoff last 8 39.0 / 36.7 / 28.7, random-start 36 / 37 / 24, Nexto last 8 76.0 / 73.6 / 66.1; boost vs baseline +0.2 / +0.7 / +1.3 (the +3 team prediction was not met). The guards stay in force.
