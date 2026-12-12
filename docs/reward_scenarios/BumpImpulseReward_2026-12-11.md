# BumpImpulseReward - scenario and farming report (2026-12-11)

Status: BUILT AND TESTED, STAGED (commented out in `BuildRewardsPulsar3`, not live). Class `GigaLearnCPP/RLGymCPP/src/RLGymCPP/Rewards/Events/BumpImpulseReward.h`, tests `tests/test_bump_impulse.cpp` (16/16, fabricated states at 30 Hz).

## 1. Intent (user, 2026-12-11)
"Bump impulse rewards on opponents": pay the bumper for the hit's speed change on the opponent, plus the ability to trip up a recovering opponent that is not on the ground yet.

## 2. Classification
Individual one-shot event reward, wrapped in `ZeroSumReward(.., TEAM_SPIRIT)` (so it is antisymmetric, the victim pays the matching negative), never negative for the bumper before the wrapper. Not a potential, so it may be gated (cooldown). Proposed weight 5 (max single hit = 5 x 2.0 = 10, 6.7% of a goal).

## 3. Definition
* Event: enemy, non-demo bump (`eventState.bump`, set in `EnvSet::_BumpCallback`; demos skipped, DemoReward pays them at 168.75 + 100; teammate hits are a different flag).
* impulse = |change in the victim's velocity this step| minus a free-acceleration allowance (1700 uu/s^2 x dt = 56.7 uu/s at 30 Hz). Horizontal always counts; vertical only if the victim was airborne before and after, with gravity added back (a landing or bounce must not pay).
* value = clamp((impulse - 150) / (1000 - 150), 0, 1).
* airborne multiplier x2.0 when the victim was off the ground before the hit and below 900 uu (recovering / about to land); a high aerial victim stays x1 (an air challenge, not a trip).
* Per (bumper, victim) cooldown 3 s: a repeat inside it pays 0 and does not extend the clock.

## 4. Scenario table (all traced in tests; dt = 4/120)
| Tier | Setup | Value | Verdict |
|---|---|---|---|
| Easy | ground victim, speed change 800 | 0.698 (= (743.3-150)/850) | ALIGNED |
| Easy | 1500 and 3000 | exactly 1.0 | ALIGNED |
| Easy | brush 100, or throttle alone 50 | 0 | ALIGNED |
| Boundary | allowance + 0.9 x 150 / 1.1 x 150 | 0 / > 0 | ALIGNED |
| Counterfactual | same 800 hit, victim airborne at z 300 | exactly 2.0x the ground value | ALIGNED |
| Counterfactual | same hit, victim airborne at z 1.1 x 900 / 0.9 x 900 | 1.0x / 2.0x | ALIGNED |
| Confound | airborne victim, gravity only | 0 | ALIGNED |
| Confound | victim lands on the hit step, no horizontal change | 0 (vertical stop ignored) | ALIGNED |
| Hard | victim airborne, knocked up 900 over gravity | counted, x2 (low) | ALIGNED |
| Wrong event | demo step; teammate hit; the victim itself | 0 | ALIGNED |
| State | hit at t, +1 s, +2 s, +3.1 s (same pair) | pays, 0, 0, pays | ALIGNED |
| State | `Reset()` | clears the cooldown | ALIGNED |
| Wrapper | 1v1 ZeroSum | bumper + victim = 0 | ALIGNED |

## 5. Farming probe
* **Income loop:** repeated perfect hits on one victim every 3 s that is airborne and low each time, at full impulse: 20 hits/min x max 2.0 = 40 raw = 200 per minute at weight 5 (133% of a goal per minute), 400 at weight 10. This is a theoretical ceiling; real play cannot hold a victim airborne and below 900 uu every 3 s while hitting it at >= 1000 uu/s. A realistic ground hit is 0.3-0.7 raw (1.5-3.5 at weight 5).
* **Wrapper:** ZeroSum turns it into a differential, so in mirror self-play the income nets about 0. Against weaker bots (Galactus, Chronos, Ripple, Fury...) the stronger side keeps it: that is the intended pressure, and it is bounded by the ceiling above.
* **Confounds handled:** landing, gravity, floor/wall bounce (vertical only counts airborne), brush hits (threshold), demos (skipped), teammate hits (other flag, TeammateBumpPenalty exists), cooldown extension by blocked hits.
* **Known weakness:** the victim's speed change can include something else on the same step (another car, the ball, a wall hit). A car that is bumped and hits a wall in one step reads as a larger impulse. Accepted at this weight; measure it (below).
* **Avoidance / early termination:** it is never negative for the bumper before the wrapper; the victim's negative is bounded by the same ceiling. No termination incentive.

## 6. Verdict
Aligned with the confirmed intent on fabricated states. NOT verified on the real engine: the bump callback's real impulse sizes, how often bumps and airborne victims occur, and whether the speed change read from the next state matches what RocketSim applied. A Reward Lab scenario on the real engine (car drives into a stationary and an airborne car) is the missing check before enabling.

## 7. Pre-registration (for when it is enabled; NOT enabled)
* Apply only after the possession read closes and the opponent-mix decision, one lever at a time.
* Health metric: reward share of `BumpImpulseReward` (expect < 1.5%; alarm > 4%), bumps per minute and mean value per bump (watch the mean airborne multiplier share), 1v1 boost held >= 30, ball and aerial touch >= 90% of base, demos per 100k not falling below 90% of base.
* Farm signature: bumps per minute climbing while goals per minute and touch ratio do not; victims airborne-and-low fraction of all hits rising above 40%.
* Revert: comment the line out, rebuild, stop/start. The user decides.

## UPDATE 2026-12-12 - supersedes the constants and numbers above
The tables above were traced with the first constants (MIN_IMPULSE 150, FULL_IMPULSE 1000). A real-engine probe (tests/test_bump_impulse_engine.cpp) showed the victim speed change is about 1100 + 0.55 x ram speed even for slow rams, so the reward was recalibrated to **MIN_IMPULSE 1100, FULL_IMPULSE 2600** (FREE_ACCEL 1700, AIR_MULT 2.0, AIR_Z_MAX 900, pair cooldown 3 s are unchanged). The unit tests (16/16) were rewritten to match.
Reward Lab scenarios on the real engine (tools/reward_lab/packs/bump_impulse, 7/7 PASS, run at tick skip 8, NOT yet at the trainer's 30 Hz):
| Scenario | Measured |
|---|---|
| hard ground ram | 0.7014 (derived 0.70 from the probe) |
| victim about to land | 1.4506 (bounds 1.30-1.60, the x2 airborne bonus) |
| supersonic demo | BumpImpulse 0, DemoReward 1 |
| gentle coasting contact | 0 (impulse about 1080, under the 1100 floor) |
| side by side, sides touching, same speed | 0 for both cars (trace shows real contact: pushed apart to 86.7 uu, no sideways speed) |
| steering gently into a neighbour's side | 0 for both (orange gains about 33 uu/s sideways) |
| fast clean side hit (1900 uu/s into the flank) | 0.3704 (victim speed change about 1770); the same speed lands 0.19 further back on the body, and 1400 uu/s pays 0 |
Findings: a car that keeps pushing into a victim is repaid every 3 s (pair cooldown), a small trickle; throttle matters for the contact speed in slow-ram setups. Farming ceiling at weight 5 is computed from the new constants in the unit test printout. Still pending before it can go live: a 30 Hz real-engine check, and the user's go-ahead (it is commented out in ExampleMain at weight 5).

## UPDATE 2026-12-12 (live) - pre-registered read, written before post-enable data
Enabled at weight 25 at checkpoint 56.686B (commit 825cba7). The criteria are fixed in the header of `tools/bump_read.py` (run `python3 tools/bump_read.py`): share target ~0.83%, IN BAND 0.40-1.50%, LOW < 0.40 (propose weight step toward 50), HIGH 1.5-4% (report, ask), ALARM > 4% (report at once, ask). Guards vs the 55.302-56.686B pre window: ball and aerial touch >= 90%, 1v1 boost >= 30, demo rate >= 90%, gauntlet NOT RETIRED above floors and not > 3.0 below pre (needs >= 5 checks). Farm signature = share last third > 1.5x first third AND ball touch < 95% of pre. Not measured by trainer metrics: bumps/min, mean value per bump, airborne-and-low fraction (> 40% farm line); measure offline with tools/concede_study/bump_share.cpp. Read at +100M steps (56.786B) and again at +1B. Revert: comment out the line in ExampleMain, rebuild, stop/start; the user decides.
