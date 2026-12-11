# BoostStealReward: big middle pads at half the opponent-corner value (2026-12-06)

Request (user): add the big middle boost pads to BoostSteal at half the weight of the opponent's corner pads.

**Intent as built:** both big middle pads (x = +-3584, y = 0, z 73) pay the corner formula x `middleFactor` 0.5, for either team (they sit on the halfway line, so there is no own side). Corner pads are unchanged. Registered weight stays 67.5 (bare, not ZeroSum).

**Class:** individual one-sided positive event, boost-gain scaled. Existing property: both teams can collect it, so it is not zero-sum.

## Scenarios (tests/test_supporting_boost.cpp, BoostStealScenarios + BoostStealMiddleEngineDetection)
| Scenario | Value | Verdict |
|---|---|---|
| Blue or orange, empty tank, middle pad (3584, 0) | 0.115 (0.23 x 0.5) | ALIGNED |
| Other middle pad (-3584, 0), 40 boost -> 100 | 0.063 ((0.18 + 0.03) x 0.6 x 0.5) | ALIGNED |
| Nothing gained on a middle pad | 0 | ALIGNED |
| 250 uu from the pad (3D) | 0 | ALIGNED |
| Kickoff spot (0, 0) | 0 | ALIGNED |
| Opponent corner, empty tank | 0.23 (unchanged) | ALIGNED |
| Own corner | 0 (unchanged) | ALIGNED |
| Real engine, empty car over a middle pad, both teams, 3 speeds x 3 offsets x 4 phases | 72 of 72 pickups paid, max 0.115 | ALIGNED |

Full suite 754/754 (run before the weight change below).

## Farming probe
- Max per pickup: 0.115 x 67.5 = 7.8 (empty tank), against Goal 150. A big pad respawns after 10 s, so the best case for one pad is about 0.78 per second, and the two pads together under 1.6 per second only if a car sat on them with an empty tank, which it cannot (the pickup fills the tank).
- Income loop: collect, spend boost, return. Spending boost is not charged, so the loop is boost-limited and capped by the 10 s respawn. Real play in the stack: about 400 boost pickups per car-minute overall, so middle pads are a small share.
- Wrapper: none (bare). It works against any opponent, including past selves and Nexto, so it does not net out. Not zero-sum, as for the corner pads.
- Bias: own-side corners pay 0, middle pads pay either team, so the stack now pays a little to contest the middle.

## Pre-registration
- Health metric: `Reward Share %/N4RLGC15BoostStealRewardE`-style key (find the exact name in metrics.jsonl); corner-only share was 0.22-0.34%. Expect up to about 0.2-0.5% extra, total under 1%.
- Watch: pad pickups per minute, steal share (Boost flow table), ball touch and speed to ball guards, five-bot 1v1 watch line.
- Behaviour to confirm in the viewer: cars taking the middle pad when empty without leaving the ball.
- Revert: `middleFactor = 0.f` in `BoostStealReward.h` (or the old binary build-uneven/switch/old62).

## Same-session weight change (user-directed)
WavedashGain 2 -> 3 and WavedashChain 5 -> 7.5 (both read tick landings). Revert: 2.f and 5.f. Binary and test state: built, not yet run.
