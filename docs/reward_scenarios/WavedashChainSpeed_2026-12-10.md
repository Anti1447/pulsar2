# WavedashChain speed scaling (2026-12-10)

**Status: built and tested, NOT enabled.** `src/ExampleMain.cpp` is unchanged; the option is off unless a `SpeedScale` is passed.

## Intent (user, 2026-12-10)
Pay more the more quickly chains are executed: up to 5x for very fast chains, instead of only a pass/fail window.

## Rule
`pay = value * min(maxMult, min(n - 1, 3) * speed)`, then the existing aim factor and cooldown.
`speed = 1 + (maxMult - 1) * clamp((window - gap) / (window - fastSecs), 0, 1)`, gap = landing to landing.

Proposed setting: window 0.75 s (live now: 0.45 s), `maxMult` 5, `fastSecs` 0.15.

| gap | 0.75 | 0.60 | 0.45 | 0.25 | <= 0.15 |
|---|---|---|---|---|---|
| speed | 1 | 2 | 3 | 4.33 | 5 |

## Executed (`tests/test_wavedash_chain_speed.cpp`)
Off by default = old pay; ramp values; total cap 5 over link x speed; slow chains keep 1/2/3; aim floor, value, weak dash and cooldown unchanged;
past the window pays 0.

## Engine: how close can two dashes be (RocketSim v3, scripted grid search, not a proof of a minimum)
| | tick-level inputs, productive | inputs on the 4-tick decision grid, productive |
|---|---|---|
| floor | 0.117 s | 0.150 s |
| wall | 0.067 s | 0.133 s |

Only 467 / 274 of 124812 tick-level patterns per surface landed twice at all. Whether the policy can find the fast ones is not known.

## Farming
Individual one-sided positive, zero-sum wrapped. Per-link ceiling rises from 3 to 5 multiples (x value up to 1.4): at weight 20 that is 140
per link (Goal 150), against 84 now. A two-link chain can pay 5x what it does now, a long chain about 2.5x. The 4 s cooldown before a new chain,
the aim factor and the beat-the-last-second speed test stay. Proposed weight at enablement: **10** (70 per link ceiling; a link at the window edge
then pays half of today's).

## Pre-registration (if enabled)
Health: WavedashChain share 0.1-5% (now about 0.02%); over 10% suspicious. Panel: chain share 120Hz, productive wavedashes/min, ball touch,
goals/min. Viewer: dashes toward the ball, not wall circles. Revert (ask first): ball touch under 90% of baseline, or a gauntlet average under its
floor. Revert path: previous binary.

## Note
`WavedashChain_engine_wall_chain_is_reachable_and_paid` (older test) FAILS with and without this change (links 1, paid 0). Cause not checked.
