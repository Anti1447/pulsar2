# WallTouchReward - scenario report, 2026-12-01 (new reward, NOT ENABLED)

Code: `Rewards/PlayerBall/WallTouchReward.h`. Tests: `tests/test_wall_touch.cpp` (all pass in `build-uneven`, 685/685 reported).

## Confirmed intent
User: "The bot is still kind of afraid of the walls", then "what about hitting a ball or catching a ball while on the wall", and
"Yes, build it" to this design: pay a touch made while on a wall, for a hit toward goal or a catch / carry (the larger one),
ball at least 300 uu up, half credit at 300 rising to full at 1200, one payment per wall ride, planned weight 20.

## Classification and registration
Individual one-sided event; to be wrapped `ZeroSumReward(new WallTouchReward(), TEAM_SPIRIT)`, weight 20. Not a potential.
**Not registered** in `BuildRewardsPulsar3` or anywhere, not included by `CommonRewards.h`, so the trainer build does not use it.

## Scenarios (traced values, then run as tests)
| Tier | Setup (blue car on the +x wall unless said) | Value | Verdict |
|---|---|---|---|
| Easy | Hit adding 500 uu/s toward goal, ball z 750 | 0.75 x 0.5 = **0.375** (7.5 weighted) | aligned |
| Easy | Same without a touch / airborne / floor / ceiling / demoed | **0** | aligned |
| Middle | Catch: ball within 108 uu/s of the car, z 1300 | **0.865** (17.3 weighted) | aligned |
| Middle | Ball z 299 / 300 / 750 / 1200 | 0 / 0.5 / 0.75 / 1 | aligned |
| Middle | Car 199 / 201 uu from the side wall; back wall; corner | pays / 0; pays; pays | aligned |
| Counterfactual | Hit away from goal, ball not moving with the car | **0**, ride payment kept | aligned |
| Counterfactual | Orange mirror of the hit | 0.375 | aligned |
| State | 2nd touch, after air time, after ceiling / after the floor / after Reset | 0, 0, 0 / pays / pays | aligned |
| Hard | Sideways car in open air with wheels on the ball | **0** | aligned (see below) |
| Hard | Very weak touch first (value 0.009), then a good hit | 0.009 then **0** | AMBIGUOUS: see limits |
| Engine | Car drives along the side wall into the ball | paid once, 0.712 | aligned |

**Engine finding:** wheels touching the ball set `isOnGround` in mid-air (124 grounded ticks, 17 of them also touching, in the probe
set). The wall-distance gate is what stops that counting. `WallJumpToBallReward::OnWall()` has no such gate, so a sideways wheel contact
with the ball in open air can also open its latch; not changed here (one lever at a time), worth its own look.

## Farming probes
| Probe | Result |
|---|---|
| Stay on the wall and tap (300 touching steps, 10 s) | one payment, 0.375 total |
| Income loop | floor -> wall -> touch at 300+ uu -> floor, once per ride. At most 20 weighted per ride (10 at 300 uu). If a ride could be repeated every 1.5 s (assumed, not measured) the ceiling is about 13 per second, against 150 per goal; it needs the ball at height beside a wall every time |
| Does the wrapper remove it? | In mirror play only the difference between the cars is paid. Against weaker opponents (old versions, outside bots) the stronger side keeps it |
| Penalty exploits | none: never negative before the zero-sum wrapper |
| Anti-farm defences | one per ride, height floor, wall-distance gate, goalward or matched-velocity requirement |

## Limits
- The first touch of a ride with any positive value uses the payment, so a graze before a good hit loses it. A "best touch of the
  ride" version (pay only the improvement, same cap) would fix that if wanted.
- Catch credit is judged on one step: it cannot tell a controlled carry from a ball that happens to move with the car.
- Nothing here shows the bot will learn wall play, or how often real play triggers it. Not measured in self-play.

## Pre-registration (applies if the user enables it)
- When: after the long-critic comparison is decided; preferably not in the same restart as WallJumpToBall 15 -> 30, or the two
  effects cannot be separated.
- Prediction at weight 20: reward share 0.2-2% within 300M steps; `Reward Share %/...WallJumpToBall...` and wall play up.
- Suspicious: share above 5%, or the touch ratio or gauntlet falling.
- Viewer: the car rides up into the ball and keeps going with it; not repeated short wall hops to tap it.
- Revert: remove the stack line.
