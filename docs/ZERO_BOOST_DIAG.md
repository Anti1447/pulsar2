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
