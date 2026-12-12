# BumpImpulseReward at the trainer's 30 Hz (tick_skip 4), 2026-12-12

Pack: tools/reward_lab/packs/bump_impulse_30hz (copies of the 7 bump scenarios with tick_skip 4, steps and action starts doubled, same expectation bounds). Real engine, same EnvSet as training.
**Result: 7/7 PASS with the unchanged bounds.** Values moved up a little, as the engine probe predicts (at 4 ticks the engine's impulse is about 75 uu/s higher for the same ram, and the reward's free-acceleration deduction 1700 x dt is 57 instead of 113):
| Scenario | 15 Hz (tick_skip 8) | 30 Hz (tick_skip 4) |
|---|---|---|
| hard ground ram | 0.7014 | 0.7392 |
| victim about to land (x2) | 1.4506 | 1.5261 |
| fast clean side hit | 0.3704 | 0.4087 |
| gentle coasting contact, side by side, steering in | 0 | 0 |
| supersonic demo | BumpImpulse 0, DemoReward 1 | BumpImpulse 0, DemoReward 1 |
Finding (from the engine table, not a Lab run): at 30 Hz the floor of 1100 sits closer to the engine's baseline bump impulse. A 300 uu/s tap gives 1209 - 57 = 1152, so it pays (1152-1100)/1500 = 0.035; at 8 ticks the same tap read 1134 - 113 = 1021 and paid 0. Taps below about 150 uu/s still pay 0. Farm bound for tap spam: 0.035 per tap, one tap per 3 s per pair (cooldown) = 0.7 raw per minute, 3.5 per minute at weight 5, against 150 for a goal. Not a farm. It does mean the floor was tuned at tick_skip 8.
Option if gentle taps should stay at 0 at 30 Hz: MIN_IMPULSE 1100 -> 1150 (then the 300 uu/s tap pays 0.001 and the 1900 uu/s ram pays 0.68 instead of 0.70). Not applied; the reward is still commented out in ExampleMain.

## Applied 2026-12-12 (user): MIN_IMPULSE 1100 -> 1150, FULL_IMPULSE stays 2600
Unit tests 16/16 (the 1800 uu/s hit now reads 0.4092 = (1743.3 - 1150) / 1450). Lab re-run after a forced rebuild, 14/14 PASS with the unchanged bounds:
| Scenario | 15 Hz | 30 Hz |
|---|---|---|
| hard ground ram | 0.6911 | 0.7302 |
| victim about to land (x2) | 1.4316 | 1.5098 |
| fast clean side hit | 0.3487 | 0.3883 |
| gentle, side by side, steering in, demo | 0 | 0 |

## Weight estimate: bump share = half of the bigger demo share (user, 2026-12-12)
Trainer, last 40 rows: Reward Share % DemoReward 1.66 (range 0.97-5.3, noisy), OffensiveDemoReward 0.83. Bigger = DemoReward, so the target for the bump reward is about 0.83% of all |weight x reward|.
Offline, live checkpoint 55.200B at 30 Hz, kickoff starts, argmax (tools/concede_study/bump_share.cpp, per arena-step |weight x reward| summed over players, bump at weight 1):
| Setup | steps | bump (w1) | DemoReward (w168.75) | OffensiveDemo (w100) | weight for bump = half of DemoReward |
|---|---|---|---|---|---|
| 1v1 vs Galactus | 162k | 0.000778 | 0.1371 | 0.0812 | 88 |
| 1v1 vs Chronos | 186k | 0.000612 | 0.0654 | 0.0387 | 53 |
| 1v1 self-play | 201k | 0.000339 | 0.0605 | 0.0358 | 89 |
| 3v3 self-play | 125k | 0.002634 | 0.2354 | 0.0878 | 45 |
Pooled with 3v3 at 38% of arenas and the rest taken as 1v1 (2v2 not measured): ratio demo/bump about 105, so **weight about 50 (range 45-90)**. The staged weight 5 would give a share of about 0.08%, a tenth of the target.
Caveats: (1) offline demos run about twice as often as the trainer's (about 26 vs 11.8 per 100k steps in 1v1; kickoff starts, argmax), and bumps probably run high too, so the ratio, not the absolute, is what carries over; treat the weight as good to about a factor of two. (2) 2v2 and Pulsar2/Ripple opponents not measured. (3) Weight 50 means a 0.4 hit pays 20 (13% of a goal) and the theoretical pair-cooldown ceiling is 20 hits a minute x 50 = 1000 per minute; real hits sit near 0.1-0.5 and bumps are rare, but start lower and read the live Reward Share before going to 50. Suggested: stage at 25, read the share after 100M steps, then step up.
