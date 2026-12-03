# CarEnergyPotentialReward — audit of the "flips for no reason when low on boost" report, 2026-12-01

Code: `Rewards/Player/CarEnergyPotentialReward.h`, wrapped as `ZeroSumReward(CarEnergyPotentialReward(gamma, 2.0), 0.2)`, weight 35 (Pulsar3).
Tests: `tests/test_car_energy_flip.cpp` (new, 5 tests, real RocketSim car, all pass, 692/692 in `build-uneven`), plus the older
`tests/test_reward_audit_carenergy.cpp` (12), `test_car_energy_boost_scale.cpp`, `test_car_energy_split.cpp`.
**No reward was changed by this audit.**

## What the user reported
In 3v3 the bots sometimes flip (dodge) for no visible reason, apparently to raise their energy when they are low on boost. The
suggestions were a different team-play version of the reward, or a self-only energy that ignores teammates and opponents.
Measured status: **the incentive is confirmed in the reward; how often it happens in real play is not measured yet** (there is no
dodge telemetry; see "Recommendation").

## Classification
Exact PBRS (`r = gamma*Phi(s') - Phi(s)`), per car, wrapped zero-sum with team spirit 0.2 (this term only, since 23.3B), weight 35,
boost scale 2.0, gamma 0.99846 (Pulsar3). It is about 57% of all reward share, by far the largest term.

`Phi = KE + PE + 2.0 * boostEnergy`, all in units of supersonic kinetic energy (1.0 = 2300 uu/s):
`KE = (speed/2300)^2`, `PE = 650*(z-17)/2.645M`, `boostEnergy = (sqrt(0.01*boost + 0.01) - 0.1)/0.905` (concave: steep near empty).

## Wrapper arithmetic in 3v3 (tested)
Each car gets `0.8 * own + 0.2 * teamMean - opponentMean`. For a raw energy gain `x` by one car:

| Who | Gets |
|---|---|
| The car itself | 0.867 x |
| Each teammate | +0.067 x |
| Each opponent | -0.333 x |

So the whole term is a zero-sum **energy race between the teams**, where 87% of a car's own gain is its own. A big pad from empty is
about +70 weighted before the share: +61 for the car, +4.7 for each teammate, -23 for each opponent (a sizable boost-denial bonus).

## Engine scenarios (real car, tickSkip 4, pads disabled, own-weighted = x35 x 0.867)
| Scenario | Result | Verdict |
|---|---|---|
| Forward dodge at 0 boost, step reward at the flip step | v0 0: +2.5, 500: +5.0, **1000: +7.6, 1400: +9.5** weighted (raw 0.08 to 0.31) | the flip pays an instant spike; about 5% of a goal at 1000 uu/s |
| Same flip, 3 s shaped return against plain throttle | -0.3, 0.0, +1.0, +6.7 | small net: the extra speed decays afterwards (throttle caps at 1410, a flip reaches about 1590 to 1930) |
| Flip at every landing, 6 s from 1000 uu/s, 0 boost | 6 flips, mean speed 1875 vs 1374 (+36%), shaped advantage +1.7 (0.29 per second) | real speed gain; tiny income, no farm |
| One boost point costs (weighted, before share) | empty 3.20, 10: 1.14, 50: 0.54, full 0.39 | **8x dearer near empty than near full** |
| Spend the last 10 boost for +300 uu/s from 1000 | fuel -17.9 vs speed +4.6 | **net -13.3: boosting when low is a loss** |
| 3 s from 1000 uu/s, own-weighted return, boost 10 | throttle +2.2, **boost -11.3**, one flip +3.2 | the flip beats boosting by 14.5 |
| Same, boost 30 | throttle +0.2, boost -16.2, flip +1.2 | flip beats boosting by 17.4 |
| Same, boost 100 | throttle -3.7, **boost -38.8**, flip -2.7 | burning a tank costs about 35 |
| 3v3 wrapper, raw +0.25 on one car | own 0.217, teammates 0.017, orange -0.083 each, sum 0 | zero-sum, as designed |

## Findings
1. **The user's hypothesis is right in structure, but the stronger force is the boost price, not the flip pay.** A flip is worth
   about +1 over three seconds (a +7.6 spike at the flip step that later decays). Boosting is worth **-13 to -35** over the same time,
   because at scale 2.0 a boost point is worth more than the speed it buys (a full tank is worth 2.0 supersonic energies; spending it can
   buy at most about 1.0). With boosting heavily taxed and worst near empty, the dodge is the only cheap source of speed left, so low-boost
   cars flip.
2. The boost scale was raised 1.5 to 2.0 on 2026-12-01 for more boost; P14.A11 found the average boost did not clearly rise (23.3 vs 23.5),
   so the price went up without the intended effect, and it likely added to the flip pull.
3. The flip is not a farm: it is exact PBRS, a flip loop returns to the same state and nets about zero. It is a real, bounded speed
   gain (a speed-flip chain), not an exploit. A flip that is "for no reason" is wasted control, not stolen reward.
4. **Self-only energy does not fix flips.** Dropping teammates and opponents (spirit 0, opponent scale 0) lifts the car's own share from
   0.867 to 1.0, which makes the flip spike 15% bigger. It would remove the opponent noise and the boost-denial bonus. It is about credit
   noise, not about flips.
5. **A more team-based version weakens the flip pull but dilutes credit.** At spirit 0.6 the own share is 0.6 (the flip spike falls to 69%
   of today's); at spirit 1.0 it is 0.33 (38%). Team play stays weak either way: a teammate's gain is worth only 0.067x today, and nothing
   rewards giving boost to a teammate or rotating out of a pad.
6. Teammates compete for the same pad with no coordination: a car's pickup gives teammates +0.067x and no one pays for the pad taken
   from them.

## Farming and gaming probes
| Probe | Result |
|---|---|
| Flip loop income | at most 0.29 weighted per second (6 flips in 6 s); PBRS caps it |
| Does the wrapper remove it? | in mirror play the opponent term cancels the gains; against weaker bots the stronger side keeps the speed |
| Pump (speed, flip, slow down) | telescopes to zero undiscounted (existing test), slightly negative discounted |
| Avoidance by degeneracy | not paying for boost means not using boost: lower speed to ball and fewer aerials; this is the failure to watch |
| Penalty exploit | none: the term is never an event penalty |

## Options (none enabled)
| # | Change | Effect on the flip pull | Risks |
|---|---|---|---|
| 0 | Dodge telemetry first (measurement only) | none | none; trainer is down now, so it can ride the next start for free |
| 1 | Soften the empty end of the boost curve (e.g. linear, scale about 1.5: 0.525 weighted per point everywhere) | boosting from 10 boost goes from -13 to about -0.7 (break-even), so flips lose their monopoly | average boost may fall; small pads pay less (12 boost: 20 now, about 6) |
| 2 | Boost scale 2.0 back to 1.0 (curve unchanged) | cost near empty 3.2 to 1.6 per point; spending the last 10 boost still about -4 net | undoes the boost-up goal, unproven |
| 3 | Put the dodge in the potential (`+c` while a flip is available), still exact PBRS | a flip costs about its own average gain, so only worthwhile ones pay | new code; landing restores it |
| 4 | Self-only energy (spirit 0, opponent 0) | none, 15% stronger | removes boost denial; not the lever |
| 5 | More team spirit (back toward 0.6) | 31% weaker flip spike | weaker individual credit; was the setting before 23.3B |

## Recommendation
Step 1: add dodge telemetry (dodges per car per minute by mode and boost bucket, and the share of dodges with no ball or aerial
intent) and read it for a couple of hours: "measurement before machinery". Step 2, only if flips are common at low boost: option 1,
because it removes the cause (the boost price near empty) and matches the standing preference that winning matters more than boost.
Options 4 and 5 are credit-structure changes, not flip fixes.

## Pre-registration (for option 1, if chosen)
- Predicted within 300M steps: dodges per minute at boost under 10 down 30% or more; average boost within 2 of today; speed to ball
  not lower; gauntlet and Nexto 1v1 last 8 (floor 54%) not lower.
- Suspicious: average boost down more than 3, or ball touches or the gauntlet falling.
- Viewer: fewer dodges while the car is low on boost and far from the ball; boosting toward the ball when low is no longer avoided.
- Revert: scale 2.0 and the sqrt curve.

## Limits
Engine runs use a straight run with no ball or opponents; a real flip also costs control for about 0.6 s, which no reward sees. The
flip frequency in real games is not measured. The probe cars always dodge forward from a straight run.
