# Rumble power-ups for RocketSim (2026-12-07)

RocketSim has no Rumble mode and no power-up code, and no public simulator models Rumble (searched
2026-12-07: RocketSim, rocket-league-gym-sim and forks, rlgym-sim-rs, RLGym, RocketSim-CUDA are all
built on RocketSim). This adds the power-ups as a layer on top of the engine.

- Code: `GigaLearnCPP/RLGymCPP/src/RLGymCPP/Rumble/RumbleSim.h` (header-only).
- Tests: `tests/test_rumble_engine.cpp` (19 tests, all on a real arena; run from the repo root).
- The vendored `rocketsim/` crate is untouched. Everything goes through the facade: car/ball
  `GetState`/`SetState`, car controls, ball-touch info, the car-car bump callback.
- NOT wired into training. Nothing in EnvSet or ExampleMain uses it.

## How it works

`RumbleSim` wraps an `Arena`. Call `StepTick()` instead of `arena->Step(1)`; it applies forces and
control overrides before the tick and reads touches, bumps and timers after it. `Use(car)` fires the
held item (it returns false and keeps the item when there is no valid target). `Give(car, item)` is
for scripted scenes. It chains the arena's bump callback, so EnvSet's own callback still fires.

## Items (all numbers are ESTIMATES in `Rumble::Config`)

| Item | Target | What it does here | Main numbers |
|---|---|---|---|
| Freezer | ball | ball held still until touched or time runs out | 4 s |
| Grappling Hook | ball in range | pulls your car toward the ball until touch | range 2800, 5000 uu/s², max 2 s |
| Haymaker | ball in range | adds speed to the ball, away from you | range 1500, +3500 uu/s |
| Magnetizer | self | pulls the ball toward your car when close | 6 s, radius 1800, 2200 uu/s² |
| Plunger | ball in range | pulls the ball toward your car until touch | range 2200, 5000 uu/s², max 1.5 s |
| Power Hitter | self | ball hits 1.5x stronger, any car you bump is demoed | 12 s |
| Spike | self | the ball sticks to your car on touch; bump, demo or timeout releases it | 12 s |
| Swapper | nearest opponent in range | swaps position, speed and rotation | range 3000 |
| Tornado | self | spinning column at your position lifts and spins ball and cars | 5 s, radius 700, height 1800 |
| Boot | nearest opponent in range | launches the opponent away and up | range 2000, +1500 / +1100 uu/s |
| Disruptor | nearest opponent in range | the victim's car boosts at full throttle with random steering | range 2500, 6 s |

Distribution: first item 10 s after reset, then a new one 10 s after each use. One item held at a
time, kept until used (`holdTimeout` 0). Random from the enabled set (`Config::enabled`).

## Measured on the engine (tests, 2026-12-07)

| Check | With item | Without |
|---|---|---|
| Grapple: car-ball distance after 0.6 s (start 2500) | 1704 | 2501 |
| Plunger: ball after 0.5 s (car 1800 away) | moved 593 toward car, 2321 uu/s | still |
| Magnetizer: ball after 0.8 s (car 1200 away) | moved 613 toward car | still |
| Power Hitter: ball speed after a 1200 uu/s hit | 2719 | 1797 |
| Power Hitter: bump at about 1200 uu/s | demo, respawn after 3 s | no demo |
| Spike: largest ball-car distance in a 2 s hard turn | 170 | - |
| Tornado: highest ball height in 3 s | 886 | 93 |
| Boot: victim highest point in 1 s | 607 | 17 |
| Disruptor: victim boost after 1 s (starts 100) | 79 | 100 |

## Known gaps (honest list)

1. No real Rumble numbers. Every value is a guess from rough public guides (Haymaker about 5 s,
   Spike/Power Hitter about 10 s, Freezer 3 s or the next touch, Disruptor "about 7 s"). Calibrate by
   recording real Rumble matches through RLBot (state each tick) and fitting Config.
2. Shapes are simplified: no projectile flight time for the hook/plunger (they attach at once), no
   aim cone (nearest target in range), no item pickup animation delays.
3. The real game hands both teams the same item sequence; here every car draws independently.
4. To train a bot on it: per-tick stepping in EnvSet (the tick probes already step per tick), an
   "use item" action (`CarControls` has none, the action parser would add one), held-item and active
   effect slots in the observation, and a new run (the obs and action sizes change). None of that is
   built.
