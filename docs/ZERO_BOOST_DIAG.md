# Zero-boost diagnostic (2026-12-03, measurement only)

User: in 3v3 the Pulsar3 bots "kinda freakout if they all have 0 boost and stop playing the game". Test: `tests/test_zero_boost_diag.cpp`, CPU, checkpoint 31939434415,
argmax, the same 128 seeded mirrored random starts per condition, 30 s games, against itself and against Nexto, 1v1 / 2v2 / 3v3. Full log: build/zb_ckpt/full.log.
No pass or fail rule was fixed beforehand.

## 3v3 (Pulsar3 side)
| condition | air % | jumps/s | speed | touches/car/min | nobody closing on ball % | W-L-D |
|---|---|---|---|---|---|---|
| normal boost, vs Self | 39.1 | 0.55 | 1476 | 7.9 | 11.1 | 38-27-63 |
| all held at 0, vs Self | 49.9 | 0.86 | 1338 | 6.7 | 10.9 | 27-32-69 |
| all held at 12, vs Self | 34.5 | 0.48 | 1639 | 7.2 | 10.4 | 28-23-77 |
| normal boost, vs Nexto | 39.9 | 0.58 | 1509 | 8.5 | 10.0 | 54-20-54 |
| all held at 0, vs Nexto | 47.6 | 0.81 | 1377 | 7.4 | 9.9 | 30-14-84 |
| all start at 0, vs Nexto | 46.8 | 0.72 | 1405 | 8.3 | 11.0 | 26-39-63 |
| only Pulsar3 at 0, vs Nexto | 67.4 | 1.18 | 1135 | 4.7 | 17.3 | 3-107-18 |

Nexto at zero boost: air 24 -> 22%, jumps/s 0.49 -> 0.52.

## Reading
- "Stop playing" was NOT reproduced: with everyone at 0, the share of time nobody closes on the ball and the share of dead 2 s windows did not rise; ball touches fell about 15%.
- Pulsar3 does change style at exactly zero: much more jumping and air time (also in 1v1 and 2v2, less strongly). At a held 12 boost it looks normal. Nexto does not do this.
- 3v3 against Nexto, everyone starting empty (pads free): 26-39 against 54-20 with normal boost. Pulsar3 then averaged 28 boost to Nexto's 51 (normal 42 / 58).
  Not seen in 1v1 (79-39) or 2v2 (53-23).
- Not established: why (training resets rarely start every car empty: a guess, not measured), whether the 15:43 car energy trim changed it (not compared), and whether the
  RLBot client behaves like this offline run.

## Re-run 2026-12-04 08:33, checkpoint 33150308092 (after the boost rewards), 2v2 and 3v3
Same test and seeds (128 per condition); log build/zb_now/zb.log. Compared with 31939434415 (build/zb_ckpt/full.log). One checkpoint each.

| Pulsar3 vs Nexto | 2v2 before -> now | 3v3 before -> now |
|---|---|---|
| jumps/s, normal boost | 0.55 -> 0.61 | 0.58 -> 0.66 |
| jumps/s, all held at 0 | 0.76 -> 0.91 | 0.81 -> 0.99 |
| air %, all held at 0 | 44.6 -> 49.5 | 47.6 -> 54.0 |
| nobody closing on ball %, held at 0 | 22.0 -> 22.5 | 9.9 -> 11.3 |
| W-L-D, normal boost | 52-32-44 -> 47-27-54 | 54-20-54 -> 35-30-63 |
| W-L-D, all held at 0 | 42-13-73 -> 44-17-67 | 30-14-84 -> 41-20-67 |
| W-L-D, all start at 0 | 53-23-52 -> 42-25-61 | 26-39-63 -> 43-43-42 |
| average boost, all start at 0 (Pulsar3 / Nexto) | 37 / 51 -> 38 / 51 | 28 / 51 -> 31 / 49 |

- The extra jumping at zero boost is still there and slightly larger (also up a little with normal boost). Nexto: 0.52 -> 0.52 at zero (3v3).
- "Stop playing" still not reproduced.
- 3v3 with everyone starting empty went from losing to even. Normal-boost 3v3 vs Nexto looks WORSE here (73% -> 54% of decided games), which disagrees with the
  trainer's gauntlets (3v3 vs Nexto up over the same span). Reason not established; do not read a skill change from this test.

## Boost-mismatch cases, 2026-12-04 09:07 (user: "it also panics when the opponents have boost while pulsar3's team is very low boost")
Checkpoint 33150308092, vs Nexto, 128 games per cell, same seeds as the 08:33 run. Log `build/zb_now/zb_mismatch.log`. "held" = reset to the level every step.

| Pulsar3 / Nexto boost | 2v2 jumps/s | 3v3 jumps/s | 2v2 air % | 3v3 air % | 2v2 touch/car/min | 3v3 touch/car/min | 2v2 W-D-L % | 3v3 W-D-L % |
|---|---|---|---|---|---|---|---|---|
| normal / normal | 0.61 | 0.66 | 40 | 43 | 23.1 | 7.6 | 38-42-20 | 24-54-22 |
| held 0 / held 0 | 0.91 | 0.99 | 50 | 54 | 13.7 | 7.5 | 34-52-13 | 32-52-16 |
| held 0 / normal | 1.06 | 1.24 | 59 | 68 | 8.2 | 4.5 | 6-20-73 | 4-4-92 |
| held 0 / held 100 | 1.16 | 1.34 | 67 | 76 | 4.7 | 2.4 | 5-6-89 | 4-2-95 |
| held 12 / held 100 | 0.54 | 0.68 | 39 | 49 | 11.2 | 5.3 | 33-40-27 | 20-25-55 |
| start 0 / start 100 | 0.74 | 0.84 | 47 | 55 | 15.0 | 6.1 | 27-38-34 | 14-29-57 |
| held 100 / held 0 (mirror) | 0.62 | 0.76 | 43 | 54 | 22.6 | 10.2 | 91-5-3 | 75-23-2 |

- User's report confirmed: held at 0 against 100, jumps are 1.90x (2v2) and 2.03x (3v3) normal; idle throttle+boost 69-73%; 3v3 speed 1519 -> 956.
- Nexto at 0 against a full Pulsar3 (mirror row): jumps 0.66 / 0.54 against its normal 0.55 / 0.46 (1.2x). It WINS 23% of 3v3 games there,
  against Pulsar3's 4% in the same spot (not strength matched: at normal boost 3v3 is 24% Pulsar3 / 22% Nexto).
- At 12 boost the extra jumping is gone: the trigger is exactly 0 (or close to it). Touches are still well down, as expected against a full-boost team.
- "Start" cases are much milder than "held": cars pick boost up again within seconds, which is also all a training reset can expose.

## 33.53B read of the zero-boost reset slice, 2026-12-04 11:19 (checkpoints 33550367067, 33575384681; logs build/zb_now/read3353_*.log)
vs Nexto, 128 games per cell. Mean of the two checkpoints (33.15B baseline in brackets).

| | 2v2 | 3v3 |
|---|---|---|
| jumps/s normal | 0.57 (0.61) | 0.62 (0.66) |
| jumps/s all held at 0 | 0.80 (0.91) | 0.89 (0.99) |
| held-0 / normal | 1.42 (1.49) | 1.44 (1.50) |
| all start at 0, decided win % | 64 (63) | 57 (50) |
| held 0 vs held 100, jumps / normal | 1.99 (1.90) | 2.24 (2.03) |
| start 0 vs start 100, jumps / normal | 1.15 (1.21) | 1.50 (1.27) |
| start 0 vs start 100, decided win % | 36 (44) | 17 (20) |

Per checkpoint held-0/normal: 2v2 1.44, 1.39; 3v3 1.41, 1.48. The fall from 1.49/1.50 is within the spread seen between earlier checkpoints (31.94B read 1.38/1.40): no clear effect yet.
Gate for the second slice (below 1.40 in both modes) NOT met. Ball touch at the read: 1v1 101%, 2v2 97% of slice baseline.

## 33.93B read, 2026-12-04 14:05 (checkpoints 33950034368, 33975090249; logs build/zb_now/read3393_*.log)
All-held-0/normal jumps: 2v2 1.44 (1.38, 1.51), 3v3 1.44 (1.41, 1.47). One-sided held: 1.78 (1.69, 1.86), 1.96 (2.05, 1.88). Start 0 vs 100: jumps ratio 1.23 / 1.30, decided win 43 / 27.
All start at 0 decided win 66 / 61. Normal boost decided win 72 / 63 (33.53B: 70 / 70).

## 34.23B FINAL read, 2026-12-04 about 16:25 (checkpoints 34250243485, 34275227334; logs build/zb_now/read3423_*.log)
| | 33.15B (before) | 33.53B | 33.93B | 34.23B |
|---|---|---|---|---|
| all held at 0 / normal jumps, 2v2 / 3v3 | 1.49 / 1.50 | 1.42 / 1.44 | 1.44 / 1.44 | 1.48 / 1.50 |
| all start at 0 decided win %, 2v2 / 3v3 | 63 / 50 | 64 / 57 | 66 / 61 | 65 / 49 |
| one-sided held / normal (report only) | 1.90 / 2.03 | 1.99 / 2.24 | 1.78 / 1.96 | 1.77 / 2.14 |

Per checkpoint held-0/normal: 2v2 1.51, 1.44; 3v3 1.47, 1.54. Start 0 vs 100: jumps ratio 1.20 / 1.30, decided win 43 / 20. Normal boost decided win 73 / 69.
**Verdict: NOT successful** (needed 1.20 or less in both modes; 3v3 start-at-0 win 49 against a floor of 50). The all-empty slice showed no effect after about 1.0B steps. Removal proposed to the user.
