# Boost census vs Nexto (2026-12-04)

Measurement only, user-requested. `tests/test_boost_census.cpp` (GGL_TEST_FILTER=BoostCensus), checkpoint 34576600218 (34.577B), CPU, argmax,
128 mirrored random starts + 128 kickoffs per mode, 30 s, both sides measured in the same games. Log: build/boost_census/census_argmax.log.

- 1v1: Pulsar3 147W 51L 58D vs Nexto
- 2v2: Pulsar3 128W 33L 95D vs Nexto
- 3v3: Pulsar3 107W 44L 105D vs Nexto

| metric (Pulsar3 / Nexto) | 1v1 | 2v2 | 3v3 |
|---|---|---|---|
| boost | 34.2 / 43.5 | 44.3 / 47.9 | 38.2 / 51.1 |
| empty% | 20.9 / 18.2 | 25.1 / 15.6 | 35.4 / 12.5 |
| under12% | 33.1 / 27.8 | 31.8 / 23.5 | 42.3 / 19.1 |
| over80% | 14.9 / 24.3 | 26.9 / 26.7 | 24.1 / 28.5 |
| spent/min | 441 / 481 | 452 / 476 | 436 / 441 |
| gain/min | 361 / 482 | 416 / 492 | 395 / 465 |
| topSpeed% | 3.2 / 9.8 | 6.9 / 5.1 | 6.6 / 3.3 |
| supersonic% | 12.4 / 18.2 | 17.0 / 12.1 | 18.2 / 9.7 |
| flip% | 10.0 / 11.1 | 10.5 / 6.8 | 9.8 / 5.9 |
| air% | 49.1 / 34.9 | 52.7 / 32.1 | 51.9 / 30.8 |
| airToTouch% | 44.7 / 51.1 | 44.9 / 42.8 | 36.3 / 45.7 |
| groundToTouch% | 48.0 / 41.3 | 31.5 / 25.3 | 26.3 / 19.8 |
| far% | 21.7 / 24.7 | 28.4 / 30.6 | 39.6 / 34.6 |
| spentPerTouch | 4.5 / 16.7 | 34.6 / 30.9 | 54.9 / 44.1 |
| touch/min | 97.55 / 28.71 | 13.03 / 15.42 | 7.94 / 9.99 |
| small/min | 11.37 / 12.47 | 9.94 / 13.43 | 9.24 / 12.16 |
| big/min | 2.66 / 4.51 | 3.43 / 4.59 | 3.24 / 4.37 |
| overfill/min | 39 / 113 | 50 / 125 | 41 / 116 |
| bigOver70% | 9.3 / 18.4 | 6.3 / 14.8 | 5.8 / 11.5 |
| dodge/min_low | 22.0 / 16.4 | 20.0 / 10.0 | 19.8 / 7.8 |
| dodge/min_mid | 12.8 / 14.7 | 18.1 / 8.7 | 16.9 / 6.9 |
| dodge/min_high | 5.9 / 10.3 | 10.4 / 5.2 | 11.7 / 4.7 |
| emptyToRefill_s | 2.02 / 2.61 | 2.36 / 2.19 | 2.59 / 2.23 |
| speedLow | 1654 / 1618 | 1698 / 1628 | 1534 / 1612 |
| speedHigh | 1310 / 1345 | 1426 / 1511 | 1427 / 1483 |
| passes/min | 11.0 / 10.3 | 6.9 / 9.8 | 6.7 / 8.4 |
| taken% | 55.4 / 65.7 | 54.6 / 72.7 | 60.1 / 72.6 |
| near% | 9.4 / 10.7 | 16.3 / 6.5 | 12.6 / 7.2 |
| wide% | 31.8 / 23.4 | 27.9 / 18.9 | 26.3 / 17.6 |
| lost% | 3.4 / 0.3 | 1.2 / 1.9 | 1.1 / 2.6 |

Definitions: spent = boost drop per 30 Hz step; topSpeed% = share spent on the ground already at >= 2290 uu/s; airToTouch / groundToTouch = share of air / ground spend in the 2 s before that car's next touch;
touch/min counts touching STEPS (dribbles inflate 1v1), so spentPerTouch is not comparable and is not used; taken / near / wide are of pad pass-bys as in docs/PAD_PICKUP_DIAG.md.

## Reading
- The gap is mostly income: Pulsar3 collects 15-25% less boost per minute, fewer big pads in every mode, fewer small pads in team modes, and takes fewer of the pads it passes.
- 3v3 is worst: empty 35% of the time against 12.5%, with about equal spending.
- Pulsar3 is airborne about 50% of the time against 31-35%, and in team modes dodges about 2-2.5x as often as Nexto at every boost level. That these cause the lower income is a hypothesis, not shown.
- Boosting at top speed is not a material waste (3-7% of spend; Nexto 3-10%): the action-mask idea is dropped.

Limits: one checkpoint, argmax, one opponent, no sampled-action run.
