# Flip reset chain for Pulsar3 - 2026-11-28

**Status: built and tested, NOT enabled** (`g_Pulsar3FlipChain = false`). User, 2026-11-28: enable later, once the bot is better in the air.
Intent below is my reading of the request; the user has not yet confirmed it.

## Intent
Strong shaping for the steps before a flip reset, pay for the angle quality of the reset, pay for an airborne touch that sends the
ball roughly toward the opponent goal away from the walls, and more wall setup start states.

## Terms (all ZeroSum x TEAM_SPIRIT; individual one-sided inside the wrapper; Goal stays 150)

| Term | Proposed weight | Pays (raw) |
|---|---|---|
| `FlipResetSetupReward(true)` | 15 | ground ball into an attacking wall (bucket 1.0, +0.1/s); **new** wall carry beside a rising ball (own bucket, same size); launch touch up to 1.0, once per floor contact |
| `FlipResetApproachReward(true)` | 30 | after a ground or **wall** setup, ball > 400: progress to the intercept, wheels toward the ball, speed match; **new:** also while the ball rises; contact bonus up to 1.25; 3 s window |
| `FlipResetQualityReward` | 60 | strict reset, quality 0..1 (underside alignment, car below, car away from the goal side, height); chained resets x1.5, x2, x2.5, x3 (cap) |
| `GoalwardAirTouchReward` | 30 | ball > 400, car > 250: aim x distance from walls x speed x impulse; 1, 0.5, 0.25, 0 per airtime; x2 once for the flip used after a strict reset |

Per-step amounts now follow the step time (same pay per second at 15 and 30 Hz). With `wallStage = false` the two old rewards
behave as before at 15 Hz (old tests unchanged). Strict reset rules: `FlipResetStrictDetector.h`.

**State setter** `WallSetupState`: car on the wall beside a rising ball (40%), ball popped off the wall with the car still on it (35%),
car airborne under the ball after the jump (25%); random team, attacking half. Reset share 0.125; the four non-kickoff slices go
0.1875 -> 0.15625; kickoff stays 0.25.

## Scenarios (compiled: `tests/test_flip_reset_chain.cpp`; full suite 661/661)

| Scenario | Result |
|---|---|
| spent flip, wheels-first, clear of walls | pays once |
| drove off a wall (never lost the flip), near wall, low ball, low car, roof-first, no touch | 0 |
| car on the goal side / level with the ball / 39 deg tilt | pays less |
| flip back after 0.27 s; second wheel contact without using the flip | 0 |
| engine, 75 rising cars at 30 Hz | 45 engine resets, 45 paid, roof 0, free flip 0 |
| air touch backward / sideways / on a wall / ceiling / low / slow | 0; near the goal mouth still pays |
| 20 full touches in one airtime | 1.75 raw total |
| wall carry held 30 s | <= 4 raw |
| repeated launch touches without touching the floor | one |
| wall setter, 6,000 resets 1v1/3v3/2v1 | 0 invalid; all wall starts still climbing after 0.2 s |
| under-the-ball start, no input | 214 of 391 end in a paid reset |

## Replay of the current policy (13.850B, 1v1, CPU, 216k decisions per setter; `tests/test_flip_chain_rates.cpp`)
- **Strict resets: 0 in 1.3M decisions**, from every setter. The reset reward will pay nothing until the behaviour appears.
- Size relative to the goal reward, weighted over the proposed mix: goalward air touch about 12%, setup 1.3%, approach 1.5%.
- Paying events per million decisions: setup 1,600-7,500 (highest on WallSetup), approach 700-3,600, goalward touch 330-1,600.

## Farming probe
- Setup: both buckets together bound sustained pay to 0.2 raw/s (3 weighted/s); a perfect 30 s could total about 120 weighted, plus launches.
- Approach: closing progress is two-sided; proximity terms are positive, up to about 1.8 raw per 3 s window if perfect, and a new wall
  carry re-arms it. The softest term: watch it.
- Reset: needs a spent flip every time, so wall drive-offs and wheel bounces pay nothing; chains pay up to x3 with no count limit.
- Air touch: 1.75 raw per airtime plus one finish (2.0).
- ZeroSum cancels this in mirror play only; against a weaker opponent the income stays.
- A perfect chain can pay more than one goal. Existing AerialTouch 90, ConsecutiveAirTouch 90 and AirIntercept 75 also pay the same touches.
- Not checked: ceiling-side start states, behaviour under team play beyond the setter validity test, bounces in the intercept estimate.

## Pre-registration (if enabled)
- Panels: reward share of the four terms; Nexto and gauntlet win rate; ratings; `FlipReset/Total Air After Touch`.
- Healthy within 500M steps: strict reset share above 0 and rising; setup + approach share under 8% of the total; Nexto not down more than 5 points.
- Suspicious: setup or approach share climbing while the reset share stays 0 (precursor farming).
- Viewer: wall carry, jump off the wall, wheels onto the ball from below, flip into it toward the goal.
- Revert: `g_Pulsar3FlipChain = false`, rebuild, restart.

## Check against bots that flip reset (2026-11-28, user-requested)
`tests/test_flip_chain_bots.cpp`: Chronos, Galactus and Dice, each against itself, 1v1, CPU, argmax, 240 game minutes per run.
"Native" = their own 15 Hz; "train" = 30 Hz with the bot decimated, as Pulsar3 serves them.

**Detector accuracy.** Candidates counted outside the detector: flip missing just before a touch, back within 0.2 s of it, ball above
400, car above 300 and clear of the arena. Over 12 runs (6 mixed starts, 6 kickoff-only) the detector paid **953 of 964 (98.9%)**.
Wheel alignment on those candidates: 5th percentile 0.78-0.88, median 0.90-0.95, so the 0.6 floor rarely bites.

**Paid strict resets, kickoff starts only** (nothing handed out by a start state):

| Bot | native, per 240 min | train rate, per 240 min | mean quality | goal within 3 s of a paid reset |
|---|---|---|---|---|
| Chronos | 166 | 158 | 0.84-0.87 | 3 / 3 |
| Galactus | 20 | 21 | 0.80 | 1 / 0 |
| Dice | 28 | 14 | 0.84-0.85 | 5 / 0 |

With mixed starts: Chronos 238 / 210, Galactus 30 / 22, Dice 35 / 17. Pulsar3 (13.850B): 0 in 1.3M decisions.

**What is not paid.** A looser count (flip back at any later time, touched the ball in between) finds 1-2 per game minute for each bot.
Most of the extra ones are not ball resets: the flip returns a second or more after the touch, or was already free at the touch.
Real ball resets that are skipped by design: ball below 400, or near a wall or ceiling.

**Chain terms, kickoff-only, train rate, paying events per million decisions:** reset 183 / 24 / 16 and goalward touch 1450 / 1581 /
1249 for Chronos / Galactus / Dice.

Limits: bot self-play, so opponents defend like the bot itself; argmax; the counter and the detector read the same engine flags.

## Chained resets in one airtime (user, 2026-11-28; built, off with the rest)
First asked for later with a 0.5 s minimum gap; the user then dropped the cooldown ("bonuses for additional resets in the air with no
cooldown"). `FlipResetQualityReward` now pays the n-th reset of an airtime quality x 1, 1.5, 2, 2.5, 3, 3, ... At weight 60 a perfect
fourth reset pays 150, as much as a goal, and the sixth on pays 180 each.
- Each further reset needs the previous flip used first. Without that rule, wheels bouncing on the ball would pay every few steps.
  A real chain that never uses the flip in between is therefore not paid (the engine flags do not change).
- Tests: six back-to-back resets pay 1, 1.5, 2, 2.5, 3, 3; ten wheel bounces pay one; landing starts the count again (663/663).
- Bots, kickoff starts, native rate, 240 min each: no second reset by Chronos, Galactus or Dice (longest chain 1), so the bonus is
  untested against real chains.
- The goalward-touch "finish" still pays once per airtime.
- Not decided: whether a reset must happen "away from the ball" in some further sense (earlier wording).
