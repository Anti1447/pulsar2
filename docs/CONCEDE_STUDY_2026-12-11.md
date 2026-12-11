# How we concede to GalactusV2 and ChronosV2 (2026-12-11, checkpoint 54.350B)

Measurement only: no reward, config or trainer change. CPU, niced, trainer untouched. Code: `tools/concede_study/` (concede.cpp
recorder on the gauntlet's own `PlayMatch`, analyze.py / boost.py read its dumps; build.sh links against the existing build/ libs,
never rebuilds build/). Same rules as the kickoff gauntlet (argmax both sides, tick 4, NoTouch 10, bots decimated 8/4, slot
shuffling ON in our obs; with it OFF the games repeat and 1v1 vs Galactus read 56% instead of 39%).

Validation: recorder shares 39-41% (Galactus 1v1) and 29-33% (Chronos 1v1) vs gauntlet 37% / 31%.

## Results (512 games 1v1, 256 per team mode; ours vs bot)
| | share | boost collected /car-min (us / bot) | touch-steps /car-min (us / bot) |
|---|---|---|---|
| Galactus 1v1 | 39-41% | 408 / 560 | 25 / 87 |
| Chronos 1v1 | 29-33% | 395 / 532 | 42 / 45 |
| Galactus 2v2 | 31-36% | 515 / 533 | 10 / 29 |
| Galactus 3v3 | 34-40% | 521 / 431 | 6.5 / 14 |

* Kickoffs are not the problem. Galactus 1v1: we score 82 goals in 4-8 s vs 7 against; after 8 s it is 296 against vs 112 by us.
  Chronos 1v1: kickoff goals are even (31 vs 32); the 8-15 s phase is 134 vs 20 against us.
* Conceded goals come after long attacks: the scorer touches the ball ~5 times in the attack (we ~2); scoring touch median 517 uu
  high vs Galactus (216 when we score); our nearest car is ~1100 uu from the ball at the shot (840 for them when we score).
* Boost, 5 s before a conceded goal (our / theirs): 25/69 (G 1v1), 24/55 (C 1v1), 29/62 (G 2v2), 31/63 (G 3v3).
* Team modes: one of our cars is demoed at 10% of conceded goals (3v3 15/151, 2v2 17/174) vs 2-5% of goals we score.
* Conceded goals with nobody goal side: only 12% (1v1 Galactus). Positioning is not the main miss.

Caveats: associations, not causes (the side holding the ball also holds more boost). The 1v1 boost-collection gap (-27 to -30%)
is a rate over whole games, so it is the cleaner signal. Touch-steps count contact steps, so dribbles inflate them. Run-to-run noise in
share is about +-3 points (512 games).
