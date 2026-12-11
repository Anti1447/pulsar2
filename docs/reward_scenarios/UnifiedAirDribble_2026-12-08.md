# UnifiedAirDribbleReward for Pulsar3, weight 4 (2026-12-08)

Queued as step 3 (after WavedashChain 10->15 and WallPinch 15->22.5), held until the MatchLike step-2 read finishes.
Earlier audit (6.1, 15 Hz): REWARD_CHANGE_LOG 2026-11-07, `tests/test_unified_air_dribble.cpp` (5/5 on current headers, 2026-12-08).
New: `tests/test_unified_air_dribble_pulsar3.cpp` (7/7), the same reward at Pulsar3's 30 Hz step.

## 1. Intent (confirmed by the user 2026-12-08)

Pay a real air dribble: the bot pops the ball up, then keeps touching it with the roof while carrying it toward the opponent goal.
Pay from the second roof touch on. A single pop, wheel-side touches, and touches after an opponent hits the ball pay nothing.

## 2. Class and registration

- Event reward with per-sequence state (roof-touch sequence, per car), released bonus at the end. Not PBRS.
- Proposed entry in `BuildRewardsPulsar3`: `{ new ZeroSumReward(new UnifiedAirDribbleReward(), TEAM_SPIRIT), 4.f }` (same form as 6.1).
  No `stepScale`: it pays per touch, not per step.
- Raw limits: 4.5 per touch before multipliers, 65 per sequence, 65 paid touches, 18 s; travel bonus up to 2 on release (+3.5 only
  when a capped sequence then heads into the goal mouth).

## 3. Scenarios (30 Hz, raw values; weight 4 in brackets)

| Tier | Scenario | Measured | Expected | Verdict |
|---|---|---|---|---|
| Easy | Lone pop, sequence then ends (5 old tests) | 0 | 0 | ALIGNED |
| Easy | Carry toward goal, 1500 uu/s, z 600, contact every step, 1 s | 18.3 (73) | pays | ALIGNED |
| Easy | Same carry away from the goal | 0 | 0 | ALIGNED |
| Middle | Straight-up juggle, 4 s, no goal-ward motion | 0 | 0 | ALIGNED |
| Middle | Opponent touches mid-carry | sequence ends, 0.15 released; next touch opens a fresh one (0) | ends | ALIGNED |
| Middle | Wheel-side touch, teammate touch (old tests) | not counted / chain kept | same | ALIGNED |
| Hard | Long carry: 65 paid touches reached at 2.2 s | 23.3 (93), then 0 | stops | ALIGNED |
| Hard | No ball prediction (`ballPred` null) | 12.5 per s (no trajectory/goal-mouth factors) | works, less | ALIGNED |
| Counterfactual | Same 1 s carry at 15 Hz | 17.8 vs 18.3 at 30 Hz | rate-free for contact | ALIGNED |

Hand trace of the 2nd step at 30 Hz (the first one that pays): progress 1500/30 = 50 uu -> 0.35; entry bonus 0.45; direction 0.99;
scoring zone x1.3; trajectory x1.5 (ball 1125 uu closer in 0.75 s); start-speed x0.88 (1500 < 1700 needed from 7260 uu out);
(0.35 + 0.45) x 0.99 x 1.3 x 1.5 x 0.88 = 1.36. Measured 1.375.

**Tick-rate finding:** one touch pays about HALF at 30 Hz (1.375 vs 1.975 at 15 Hz on the same step), because the per-touch pay is
progress in the touch step and a step is half as long. Continuous contact pays the same per second. Real air dribbles are a few
separate touches per second, so at the same weight 4, Pulsar3 pays real air dribbles roughly half of what 6.1 did. Also, 65 paid
touches come sooner at 30 Hz, so the effective cap is about 40 raw (160 weighted) rather than 65 (260).

## 4. Farming probes

| Probe | Rate | Works against | Exploitable |
|---|---|---|---|
| Juggle in place | 0 (needs >= 8 uu goal-ward progress per step) | - | no |
| Carry forward, back, forward in one sequence | capped: 40 raw (161 weighted) per sequence, then 0 until a new sequence | weaker opponents (zero-sum nets ~0 in mirror play) | partly: up to about one goal per sequence; needs real air control |
| Pop, short carry, drop, repeat | each new sequence pays nothing on its opening touch; a short carry pays per second of goal-ward carry | weaker opponents | low: a goal-ward carry is the wanted skill |
| Failed dribble (no goal) | keeps its touch pay (about 73/s weighted while carrying) | all | by design: the reward pays progress, not goals |

Overlap: AerialTouch 30, AirIntercept 50 and ConsecutiveAirTouch 60 already pay air touches; an air dribble collects all four.

## 5. Verdict

ALIGNED with the confirmed intent on every scenario, and no income loop that beats scoring. Weight 4 makes a sustained carry worth
about half a goal per second and at most about one goal per sequence. Unverified: how often the bot will actually air-dribble, and
whether the stand-in ball path classifies goal-bound balls the same as the engine (tests use `RewardTestUtil::BallPath`).

## 6. Pre-registration (for when it goes live)

- **Health metric:** reward share of UnifiedAirDribble (W&B `Reward Share %/...UnifiedAirDribble...`). Healthy 0.1-3%; suspicious > 8%.
- **Panels:** per-mode aerial touch ratio, goals per minute, and the slice panels.
- **Viewer:** carries that move the ball toward the goal, not hovering or juggling in place.
- **Revert / cut condition:** share above 8%, or aerial touches up > 20% while goals per minute fall, or any kickoff not-retired
  average down more than 3. Then propose weight 4 -> 2 or removal (delete the line).

## 7. Wheel-side touches (user-directed 2026-12-08, Pulsar3 only)

The user asked to pay wheel-side touches (the flip-reset pose: ball on the wheel side, `(ball - car) . car.up <= -0.3`):
a wheel touch that OPENS a run pays 2x a normal paid touch at once; a wheel touch INSIDE a run counts and pays 3x. The user accepted
that this partly pays flip-reset touches ("ok if the bot can hit the ball consistently in the air"). This deliberately relaxes audit fix 2
for wheel touches; roof touches are unchanged (a roof opening still pays 0, release still needs 2 touches).

- Code: `UnifiedAirDribbleReward::Config { wheelOpenMul, wheelTouchMul }`, default 0 = old behaviour (the 5 old tests still pass).
  Pulsar3 registration (step 3): `new UnifiedAirDribbleReward(cfg)` with `cfg.wheelOpenMul = 2, cfg.wheelTouchMul = 3`, weight 4.
- The extra pay counts toward the per-run cap (65 raw); one x3 touch can overshoot it by at most 13.5 raw.

| Scenario (30 Hz, raw) | Measured | Expected | Verdict |
|---|---|---|---|
| Wheel touches, setting off | 0, no run opened | 0 | ALIGNED |
| Wheel opening vs the first paid roof touch | 2.749 vs 1.375 (x2.00) | x2 | ALIGNED |
| 5th touch wheel vs roof, same run | 1.767 vs 0.589 (x3.00) | x3 | ALIGNED |
| Lone wheel pop, then the car lands | 1.92 once (7.7 at weight 4), then 0 | pays the pop only | ALIGNED (user's choice) |
| 4 s carry all on the wheels | 57.1 (229 at weight 4) | capped | ALIGNED |

Note: a wheel pop that launches the ball hard (speed change > 1200 uu/s in one step) takes the reward's existing "rough first touch"
x0.7, so a violent pop pays 1.4x rather than 2x. Farming: a repeated lone wheel pop toward goal pays about 8 per pop at weight 4
(the November audit measured 2-4 for the then-unintended lone pop); it needs an airborne, inverted car under a ball moving toward the
goal, so it is a flip-reset touch, the behaviour the user accepted. Pre-registration addition: if the reward share passes 8% mostly
through wheel pops (watch flip-reset counts in the Mech panels), propose dropping the multipliers to 1.
Tests: `tests/test_unified_air_dribble_pulsar3.cpp` (12/12) + `tests/test_unified_air_dribble.cpp` (5/5).
