# Opponent mix of 2026-12-01: Ripple and Fury added

User: "Let's do it except keep nexto and leave seerv6 out." From the seven-bot benchmark (tools/bench_ratings.py in the porting copy):
average ratings GalactusV2 1239, ChronosV2 1120, Pulsar2 1100, Fury 992, Ripple 990, SeerV6 863, Nexto 695.

| | before | after |
|---|---|---|
| self-play | 56% | 56% |
| old versions | 24% | 20% |
| outside bots (serving) | 20%: Nexto, GalactusV2, ChronosV2, Pulsar2 | 24%: those four + Ripple, Fury (4% each) |

Dice stays gauntlet-only. The gauntlet gains Ripple and Fury (7 bots): its mean is not comparable across the switch.
Ripple: docs/RIPPLE_OPPONENT.md. Fury: github.com/HappyBavarian07/FuryBotpack (MIT), `FuryOpponent` + `Fury/`, model in
rlbot-run/fury (with LICENSE / NOTICE, not committed). Fury was benchmarked at latency 7 and serves here at latency 4 like the other
8-tick bots. It was not compared side by side with the original client.

Revert: delete the Ripple and Fury blocks and the two share lines in `ConfigurePulsar3`, rebuild, restart.

Switched on 2026-12-01 about 09:05 from 22.950B (same restart as car energy boost scale 2.0). Before it, Fury was served in a CPU
training trial with the trainer stopped (11 iterations); full tests 687/687.
