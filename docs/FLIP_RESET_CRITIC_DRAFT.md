# Flip reset critic: design draft (2026-11-28)

**Status: draft. Nothing built.** Based on the user's guide "Wall Flip Reset Shots (Instant and Delayed)" (a human practice
guide, partly its author's own judgment) and standard PPO critic principles. Related lesson-file problems: P14.

## 1. What a critic can and cannot do

- A PPO critic learns `V(s)`: the expected discounted sum of **one reward channel** from a state, under the current policy.
- It changes behaviour only if its advantage is blended into the policy's advantage. Watch-only changes nothing.
- It **cannot create** a behaviour that almost never happens: with no events, its targets are zero and it learns zero.

Current rate (Pulsar3, mean of the last 300 rows, about 456k decisions per iteration): `FlipReset/Total Any` 448 per iteration,
`Total After Touch` 7, `Total Air After Touch` 2.4 (about **5 per million decisions**). "Any" is mostly not real resets: the
engine's `HasFlipReset()` is also true after driving off a wall, ramp or ceiling.

## 2. Events (the guide, turned into things the engine can check)

| Guide step | Measurable condition | Used as |
|---|---|---|
| 1-5 wall carry and pop (setup) | `FlipResetGeo::SetupQualifies` / ball off the wall, high, car airborne near it | context only, not paid |
| 6 get under the ball, match speed | `SpeedMatchFrac`, car below ball | context only (the critic sees it in the state) |
| 7 four wheels on the ball | **strict reset** (below) | `r = +1` |
| 8A / 8B-10B flip into the ball, instant or delayed | the refreshed flip is used and touches the ball before landing, ball speed toward the opponent goal rises | `r = +1` |
| Finish on target; don't shoot into a defender | goal by this car's team within 3 s of that flip touch / goal conceded within 4 s of the reset | `r = +2` / `r = -2` |

**Strict reset** (all true): the car touched the ball on the previous step; `HasFlipReset()` edge false to true; ball height
above 400 uu; car height above 300 uu and more than about 200 uu from walls and ceiling; at the touch, the car's underside
faced the ball (`dot(-up, car -> ball) > 0.7`, the guide's 0-20 degree contact is stricter; tune on measured contacts).

Rules:
- At most **one** reset reward per airborne sequence (no juggling resets for pay).
- **No** pay for handbrake, boost use, air roll, or instant against delayed timing. The guide gives those as technique; the
  outcome decides which finish is better.
- Episode terminal on a goal; truncations bootstrap, as for the other critics.

## 3. Critic

- Name `flip_reset_critic`, 2 x 512 (rare target, little to model; a 2 x 1280 head cost about +0.65 GB for the short goal critic).
- Input: **detached** critic-trunk read, as in `goal_critic_short`. The observation already carries flip availability.
- Horizon: half-life 3 s (`gamma = 0.5^(1/90) = 0.99233` at 30 Hz): setup to finish is about 2-5 s.
- Target: GAE(lambda) on this channel only; MSE.
- Second output (recommended): probability of a strict reset within the next 3 s, binary cross-entropy with the positive
  class up-weighted. With events this rare, MSE alone can sit at "always zero" and still look accurate.
- Exclude from `GetPolicyModels()`, set its learning rate, report `Update Magnitude` (the two traps already met).

## 4. Phase A: watch only (about 0.5B steps)

Count first: strict resets, flip touches after reset, goals after, per million decisions, split by reset setter (AirPlay starts
some arenas reset-ready; count those separately, they are handed out, not earned).

Panels: events, value-outcome correlation on **eligible rows** (airborne, ball above 400 uu, car within 800 uu of it),
probability head AUC and calibration, update magnitude.

Pre-registered pass: at least 1,000 earned strict resets seen in the window, AUC above 0.8, correlation above 0.3 on eligible
rows. Fail on the count means the problem is exposure, not valuation: stop here.

## 5. Phase B: small influence (only after A passes, with the user's go-ahead)

- `A = A_main + beta * A_flip`, **on eligible rows only**, start `beta = 0.05`.
- Do **not** std-match over the whole buffer as the goal critic does: a channel that is zero almost everywhere has a tiny
  standard deviation, so matching would inflate it enormously. Scale by the std of eligible rows, clip to +-3 std.
- PPO's clipping keeps positive and discards negative pressure on actions a push makes much more likely (lesson H2), so watch
  the kept-positive share.
- Guards: Nexto and gauntlet win rates, ratings, ball touch ratio, own goals. Revert: `beta = 0`.

## 6. Farming and failure checks (before Phase B)

1. Wall or ramp drive-off followed by a touch must pay nothing (the coarse detector's known hole).
2. Ceiling contact, ground contact, demo and respawn pay nothing.
3. Repeated resets in one airtime pay once.
4. Own-goal or hopeless reset: the conceded term must outweigh the reset reward.
5. Reset-ready spawn states from the reset mix pay nothing.
6. Scenario test as compiled code (`reward-harness` pattern) for the detector.

## 6b. Combined with the reward chain (2026-11-28)

The section 2 detector now exists as code (`FlipResetStrictDetector.h`) and the shaping, quality and shot rewards around it are
built but not enabled (`docs/reward_scenarios/FlipResetChain_2026-11-28.md`). The critic itself is **not built**. If it is added,
it should use that detector for its events so reward and critic agree. A replay of the 13.850B policy found 0 strict resets in
1.3M decisions, so Phase A should start only after the chain and the wall start states have produced some.

## 7. Honest expectation

At today's rate the critic will mostly see nothing. It can show **where** resets are valuable and, blended in, sharpen learning
once they happen often enough. Raising how often they happen is a separate lever (more reset-friendly start states, a reward, or
the composition-critic style of optimism) and should be decided from Phase A's counts.
