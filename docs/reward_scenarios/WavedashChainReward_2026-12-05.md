# WavedashChainReward: draft audit (2026-12-05)

**Status: DRAFT. Not registered in `BuildRewardsPulsar3`, not enabled yet.** 2026-12-05 about 18:45: the user approved enabling it as written at weight 5
after the demo, boost steal and arena reads (about 38.49B).

## 1. Intended behavior (approved 2026-12-05)

User request: "draft a wavedash chain reward.. basically if we can do multiple *productive* wavedashes per second we want to reward that".
Reading: reward dashes that each add speed and follow each other quickly. A single dash earns nothing from this term.

## 2. Rule

`GigaLearnCPP/RLGymCPP/src/RLGymCPP/Rewards/WavedashChainReward.h`

| Part | Value |
|---|---|
| Link | dodge landing with `WavedashGainReward` value >= 0.2 (100 uu/s above the best energy of the 1 s before the dodge; +40% toward the ball) |
| Chain window | next link lands within 0.75 s |
| Pay | link 1: 0; link n: value x min(n-1, 3) |
| Ends the chain | a weak dodge landing, a gap over 0.75 s, demo, new episode |

Class: individual one-sided positive. Proposed registration: `ZeroSumReward(new WavedashChainReward(), TEAM_SPIRIT)`, proposed weight **5** (untested).

## 3. Scenarios (executed: `tests/test_wavedash_chain.cpp`, suite 738/738)

| Tier | Setup | Result | Verdict |
|---|---|---|---|
| Easy | one productive dash | 0 | aligned |
| Easy | five links +250 uu/s each, 0.27 s apart | 0, 0.5, 1.0, 1.5, 1.5 | aligned |
| Middle | second link 22 steps (0.733 s) vs 23 steps (0.767 s) later | paid / not paid | aligned |
| Middle | weak (+50) dodge between two good ones | chain restarts | aligned |
| Middle | demo between two links | chain cleared | aligned |
| Hard | brake and redash, 20 cycles | 0 | aligned |
| Engine | side wall, one repeated input, start 571 uu/s | 4 links, 4.38 paid in 3 payments, reaches 2310 | reachable |
| Engine | flat floor, one repeated input, start 570 uu/s | 3 links, 1.35 paid in 2 payments, reaches 2290 | reachable |
| Engine | single floor dashes every 1.2 s (24 timing variants) | WavedashGain pays up to 1.70, chain pays 0 | aligned |

The engine cases are scripted inputs found by grid search on real RocketSim v3. They show the physics allows chains, not that the bot can find them.

Ball aim, team and zero-sum behaviour were not tested separately (aim is inherited from `WavedashGainReward`, tested there).

## 4. Farming probe (the loop rate is computed, not executed)

- **Chain, brake, wait, chain.** The first link of a new chain must beat the best energy of the previous 1 s, so a cycle is at least about 1.5 s
  (0.5 s chain + 1 s wait) before counting braking and finding wall again. Using the best measured chain (4.38): at most about **2.9 units/s**,
  about 14.6/s at weight 5 (Goal 150). Real cycles should be much slower.
- **Who it works against:** `ZeroSumReward` cancels it only between equal dashers. Against Nexto, the external bots and old versions the side that
  chains keeps the income.
- **Off-ball farming is possible.** Nothing requires the ball; only the 40% aim bonus points that way. The 11.1B audit of the earlier wavedash
  rewards found the bot wall dashing with touches less likely afterwards.
- **Speed limit:** a chain ends itself near 2300 uu/s (3 to 5 links from low speed).
- **Anti-farm defenses:** productive-gain test, 1 s reference, first link unpaid, multiplier cap. No ball or context gate, no cooldown.

## 5. Limits

- At tickSkip 4 a dodge that starts and lands inside one decision step is never seen (`WavedashReward::Condition` needs a sampled airborne flipping
  state). Such a dash is not counted.
- Discovery risk: the term pays nothing until two links happen within 0.75 s. How often the current bot does that is **not measured**; if never, it
  will stay at zero.
- The earlier flat-floor figure of about 1 productive dash per second applied to a single dash from a settled start only. Chains with diagonal
  dodges are faster. The first wall probe reported zero because its rotation matrix was mirrored (RocketSim: right = up x forward).

## 6. Pre-registration (applies only if enabled)

- Enable after the open demo, boost steal and arena reads (about 38.49B): one lever at a time. Add a chain telemetry panel in the same build.
- Health: share of |weight x reward| 0.1% to 5% healthy; over 10% suspicious. Still zero after 0.3B = not discovered.
- Panel: chains (2+ links) per player-minute by mode, share, `Player/Speed`, ball touch %, speed to ball.
- Viewer: dashes toward the ball or in rotation, not circles on a side wall.
- Revert (propose and ask): five-bot kickoff last 8 more than 3 points under its baseline with random start also down, or a mode's ball touch under
  90% or speed to ball under 95% of baseline. Revert path: remove the registration, rebuild, restart.

## 7. Anti-farming drafts (2026-12-05, user-requested; none chosen, all off by default)

Options in `WavedashChainReward::AntiFarm`. Measured on a scripted farm loop (600 uu/s, four quick dashes to 2000, brake, wait out the 1 s
reference, repeat; fabricated states, `tests/test_wavedash_chain.cpp`, suite 743/743). Units/s at weight 1; multiply by the weight.

| Option | Farm driving away from ball | Farm at ball, never touching | Cost to a useful chain | Weakness |
|---|---|---|---|---|
| none | 2.00 | 2.80 | none | |
| cooldown 4 s (new chain unpaid if it starts within 4 s of the last paid link) | 0.67 | 0.93 | none if chains are spread out | still pays slow farming |
| cooldown 8 s | 0.40 | 0.56 | same, more often hit | same |
| aim floor 0.25 (pay x 0.25 + 0.75 x cos to ball) | 0.50 | 2.80 | rotating back pays a quarter | does nothing against ball-facing loops |
| aim floor 0 | 0.00 | 2.80 | rotating back pays nothing | same |
| touch within 2 s (pay held until a touch) | 0.00 | 0.00 | chains without a touch pay nothing | hardest to discover; reward arrives late |
| budget 6, refill 0.5/s | 0.58 | 0.58 | caps a very active dasher | a steady farm earns exactly the refill |
| **aim floor 0.25 + cooldown 4 s** | **0.17** | **0.93** | small | ball-facing slow farm remains (4.7/s at weight 5) |

Suggested: **aim floor 0.25 + cooldown 4 s**. It keeps rotation dashes worth something, cuts the loop by 3x to 12x, and still pays a chain the
moment it happens. The touch gate is the only one that removes the loop, at the price of a much rarer signal.

All of them (and the chain count itself) are hidden state the policy and critic do not observe.

## 8. Rate and chain share panels

`Telemetry/WavedashChainTelemetry.h`, every 4th training arena, per mode (`Player 1v1/...`):
`Wavedashes per Min`, `Productive Wavedashes per Min` (gain >= 100 uu/s), `Wavedash Chain Share` (a wavedash followed by the next within 0.75 s),
`Productive Wavedash Chain Share`. Recording from the restart of 2026-12-05 18:47. Rate before that, from the older all-modes count
(38.03-38.15B): median about 2.2 wavedashes per car-minute (approximate; opponent iterations inflate that count).
