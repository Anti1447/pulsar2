# PinchReward (GroundPinchReward / WallPinchReward), draft 2026-12-06

Status: **drafted, tested, NOT registered.** Header `Rewards/PinchReward.h`, test `tests/test_pinch_reward.cpp` (4 tests, 764/764 pass).

## Intent (user, 2026-12-06)
Pinch on the opponent's net first and foremost; weaker bonus when it only heads to the opponent side; biggest bonus when it scores; faster pinches pay more, fast = 2500 uu/s or more. Ground and wall are two rewards.

## Classification
Individual one-sided positive (farmable class). Plan: `ZeroSumReward(new GroundPinchReward(), TEAM_SPIRIT)` and the same for the wall one. Reads the tick probe's per-step fields, so it pays 0 when the probe is off.

## Value
`base 1 x tier x speed`, tier = 1.0 net (goal mouth +-1200 at the goal line) / 0.25 toward the opponent side (>= 500 uu/s along the attack axis) / 0 otherwise. Speed = clamp(ball speed after / 2500, 0.5, 1.5). Goal: + `4 x speed` for a net-tier pinch if this car scores within 60 steps (2 s) with no other car's touch between. Fast net pinch = 1, scoring from it = 5, weak side pinch at the fast threshold = 0.25.

## Scenarios (all executed in tests, blue unless noted)
| Tier | Setup | Value | Verdict |
|---|---|---|---|
| Easy | ground pinch 2500 uu/s at the net | 1.0 | ALIGNED |
| Easy | same, 1750 / 3750 uu/s | 0.7 / 1.5 | ALIGNED (faster pays more) |
| Middle | upfield but wide of the net, 2500 | 0.25 | ALIGNED |
| Middle | backward / sideways | 0 | ALIGNED |
| Middle | wall pinch (3500,4000,600) to the net, 2500 | ground reward 0, wall reward > 0.99 | ALIGNED |
| Middle | orange mirrored | 1.0 | ALIGNED |
| Hard | goal 20 steps after a net pinch | 1 + 4 = 5 in total | ALIGNED |
| Hard | opponent touch between, or goal after 70 steps | goal bonus 0 | ALIGNED |
| Hard | pinch squeezed by an opponent (50/50) | 0 | ALIGNED (own category) |
| Hard | probe disabled | 0 | ALIGNED |

## Farming probe
- Repeat pinches: cooldown 15 steps (0.5 s) caps income at 2 per second per car; a real pinch needs a fresh jump into a ball that sits against a surface, measured about 1 per car-minute good, 9 per car-minute of all pinches in 1v1. Bounded at roughly 1 x 1.5 x 2/s = 3 per second only if a policy could pinch every half second, which the geometry does not allow.
- Pinching into your own net or sideways pays 0, so no income from chaos pinches.
- Opponent types: against a weaker opponent a stronger side keeps the income (ZeroSum only nets it out in mirror play). Acceptable: it pays a skill that also scores.
- Team pinches pay each toucher; rare (teamPinches about 0.0 per minute).
- Detection gap: the tick probe sees about 20% more pinches than the 30 Hz step would; the reward uses the tick fields so it is not tied to the step view.
- Penalty-style exploits: none (never negative).
- Open point: the goal bonus relies on the engine's eventState.goal credit plus "no other touch since"; a teammate touch clears it (own-goal side cases pay 0 by the net tier requirement).

## Pre-registration (if enabled)
Registration: `ZeroSumReward(new GroundPinchReward(), TEAM_SPIRIT), W` and the wall twin, W to be chosen by the user (suggest ground 10, wall 15 so the first window is under 0.5% of reward share). Healthy: pinch rate per minute (Mech/Pinch panels) rising while good pinches (net, > 2200) rise faster than all pinches; reward share under 1%; goal share not down. Suspicious: all-pinch rate up with good-pinch rate flat (chaos pinching), ball touch under 90%, 1v1 speed to ball under 92%. Revert: delete the two registrations (or weight 0) and restart. Viewer check: pinch shots at the net on the wall and ground, no mid-field flailing.
