# Serve tilt toward the three hardest bots (pre-registration, 2026-12-03)

User question: serve only the 3 hardest bots per mode? User chose the tilt ("Tilt 6/2").

## Change (one lever)
`ExternalBotSpec::serveWeight` (new; the serve pick is now weighted). In `ConfigurePulsar3`: GalactusV2, ChronosV2, Pulsar2 weight 3; Nexto, Ripple, Fury weight 1.
Of the unchanged 24% outside-bot share: 6% of iterations each for the hard three, 2% each for the other three (before 4% each). Dice stays gauntlet-only.
Per-mode retirement (docs/BOT_RETIREMENT.md) works as before. Applied at the restart from 29.950B (2026-12-03 about 08:17). Binaries before: build-uneven/switch/old37.

## Convicting measurement (gauntlet, pooled 1B to 29.932B, our win %)
| Bot | 1v1 | 2v2 | 3v3 |
|---|---|---|---|
| GalactusV2 | 23.8 | 15.1 | 10.5 |
| ChronosV2 | 19.9 | 26.2 | 16.3 |
| Pulsar2 | 34.4 | 17.3 | 7.1 |
| Ripple | 51.2 | 34.4 | 18.8 |
| Fury | 50.5 | 32.4 | 28.5 |
| Nexto | 74.6 | 69.6 | 48.2 |

## Criteria, read at +1B (about 30.95B): tools/gate_bot_tilt.py 29.950
- SUCCESS: pooled win rate against the hard three rises in at least 2 of 3 modes AND the guard holds.
- GUARD: Nexto, Ripple and Fury each, in each mode, not more than 3 points below the 1B baseline.
- Caveat: win rates were already trending up before the change, so a small rise is weak evidence; the hard three's gauntlet columns are now served (trained against) at 1.5x the old rate.
- Revert: delete the weight loop in `ConfigurePulsar3` (src/ExampleMain.cpp), rebuild, restart. Needs the user; the check job does not revert by itself.

## Result: REVERTED 2026-12-03 about 10:51 at 30.339B (user: "OK let's revert"), before the planned 30.95B read
At the last check before the revert (gauntlet 30.304B, about 350M steps in): hard three 26.1 -> 25.7 (1v1), 19.5 -> 19.0 (2v2), 11.2 -> 11.6 (3v3): no gain. Guard breached: Nexto 1v1 74.8 -> 71.2 (floor 71.8);
the other 8 guard checks passed. Five-bot gauntlet last 4 slid to 35 / 30 / 18. Not a completed test: whether the slide was the tilt or a bad stretch is not established. The weight loop is gone from
`ConfigurePulsar3`; `serveWeight` stays in the code (default 1 = uniform, 4% each). Binaries with the tilt: build-uneven/switch/old38.
