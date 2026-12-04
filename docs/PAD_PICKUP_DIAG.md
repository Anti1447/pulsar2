# Boost pad pickup diagnostic (2026-12-03, measurement only)

User: Pulsar3 "isn't that great at picking up small pads (12 boost)". Test `tests/test_pad_pickup_diag.cpp`, CPU, checkpoint 31939434415, argmax, 128 seeded random starts + 128 kickoff
games per pairing, 30 s. Full log build/zb_ckpt/pad.log. No pass or fail rule fixed beforehand. Drive-by definition is in the test header.

## Against Nexto (Pulsar3 / Nexto, per car)
| | 1v1 | 2v2 | 3v3 |
|---|---|---|---|
| average boost | 32 / 41 | 41 / 50 | 36 / 52 |
| time empty % | 19 / 19 | 24 / 13 | 33 / 11 |
| small pads per min | 12.7 / 13.5 | 10.1 / 12.7 | 9.1 / 12.7 |
| big pads per min | 2.3 / 3.7 | 3.1 / 4.8 | 2.6 / 4.5 |
| boost gained per min, small pads | 146 / 155 | 113 / 140 | 102 / 140 |
| boost gained per min, big pads | 198 / 241 | 267 / 363 | 230 / 340 |
| drive-by taken % | 67 / 64 | 64 / 74 | 61 / 76 |
| drive-by veered wide % | 19 / 26 | 25 / 18 | 26 / 15 |
| drive-by narrow miss % | 13 / 10 | 10 / 7 | 11 / 7 |
Self-play looks like Pulsar3's side above.

## Reading
- The user is right for 2v2 and 3v3: fewer small pads and a lower drive-by take rate. In 1v1 small pads are about level.
- The larger boost gap is BIG pads (3v3: big pads account for 110 boost per minute of the gap, small pads for 38).
- Misses are mostly veering well away, not narrow misses; whether that is a choice (going to the ball) or neglect is not established. Routes differ between bots, so drive-bys are not matched samples.
- GuardedPickupBoost history (6 -> 8 -> 10) was never scored (LESSONS_SIM P8.A1 "pending"), so how pickups respond to this weight is unknown.
