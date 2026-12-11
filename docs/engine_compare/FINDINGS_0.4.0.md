# RocketSim 0.3.5 vs 0.4.0 (2026-12-07, branch `rocketsim-0.4`)

Live run is on 0.3.5 (crates.io 2026-11-03). 0.4.0 (2026-12-01) is 107 upstream commits later: bit-level parity work against
recorded games (jump/flip timing, boost/auto-flip/three-wheel, ball and chassis contact math, goal-floor and wall contacts,
GJK/EPA for all mesh contacts and demo sweeps), Python bindings, an RLBot adapter, viewer work. 0.3.6/0.3.7 were parallel arena
stepping (we have our own pool) and viewer features. Release notes are empty; this was read from the commit list and MIGRATING.md.

## Port (crate unmodified)
- `rocketsim_ffi`: `set_car_state_full` -> `seed_car_state` (rename, same semantics). Boost stays 0-100 at the API.
- `rocketsim_ffi`: `rsf_arena_set_ball_state` calls `wake_ball()`. **Required.** 0.4's `BallState` carries the sleep flag and
  state edits preserve it: a ball that rested > 2 s and was then set moving stayed frozen in mid-air (set to (1000,0,500) uu/s at
  z=500 after 600 still ticks: not moved 8 ticks later; 0.3.5 moves it). It hit `BallPredictor` (live obs: 218/300 full
  re-predictions, reuse-vs-fresh obs diff 1.18) and would hit every state setter after a still ball. Fixed: 4/297, diff 0.

## Measurements (same scenarios, both engines; probes in tools/engine_probe/)
| check | 0.3.5 | 0.4.0 |
|---|---|---|
| engine_probe (ball drops, roll drag, car hits 940-1238 uu/s, carry, rebounds, air pitch) | | identical to 0.1 uu/s, except roof-bounce peaks 3-6 (150 vs 154) |
| mech_probe: rest height, jump heights/timing (1/6/24/120 ticks), double jump, 4 dodges, throttle/boost accel, turn/powerslide, drop-500 landing, wavedash sweep (best gain 356, 311/636 configs), small/big pad pickup, demo at 2290, 5 kickoffs | | identical (big pad pickup 2 ticks earlier at 160-200 uu offset; kickoff spawn x 35 -> 33) |
| unsettled spawn (car set and stepped at once) | | car ~2 uu lower in the jump arc, lands 1 tick earlier |
| wavedash chain sweep, 329 input variants per surface: wall chains >= 3 links / paid / mean links | 61 / 102 / 1.08 | 59 / 101 / 1.07 |
| same, floor | 17 / 30 / 0.32 | 18 / 33 / 0.34 |
| tick-probe scan: dashes visible to the 30 Hz reward / hidden | 8 / 8 | 16 / 8 |
| test suite | 781/781 | 778/781 (below) |
| physics speed, single thread, random controls, 3 runs | 1v1 1.49M, 3v3 538k ticks/s | 1v1 1.39M, 3v3 492k (about 7% slower) |
| round robin 1v1, 200 games/pair, seed 20261105, per-bot win % (scrimmage) | Nexto 41.7, Galactus 80.2, Chronos 77.4 | 41.8, 81.8, 76.0 |

Kickoff-suite round robin: same per-bot picture; games ~10% shorter, ~10-20% fewer touches in mirrors; the deterministic
Nexto mirror flips (100-0 -> 40-60) because 1-uu spawn changes reroute a deterministic replay.

## The 3 failing tests (pinned to 0.3.5 tick timing, not detector bugs)
- `Wavedash_engine_last_moment_flip_is_detected_only_some_phases`: unsettled spawn lands 1 tick earlier, so "flip 2 ticks
  before landing" is now a different tick.
- `TickProbe_matches_the_30Hz_reward...`: 4 from-rest cases (flip tick 108) pay 0.644 tick vs 0.557 at 30 Hz (tolerance 0.08).
- `WavedashChain_engine_wall_chain_is_reachable_and_paid`: the one scripted chain lands its 2nd dash on 2 wheels instead of 3
  (not grounded), so the next jump fails. The 329-variant sweep shows wall chains are as reachable as before.

## Policy on 0.4.0 (trial 43.051-43.208B, then main run from 43.051B on 2026-12-07 09:49)
Trial: boot probe 10/10; kickoff not-retired avg 50.3/47.9/42.0 (main last 5: 50.8/47.4/41.7); random 43.6/46.5/37.8 (main last 5:
42.1/40.7/35.2); touches flat, aerial touch up; 120 Hz wavedashes -19/-13/-16% in the trial, -8/-4/-7% on the main run's first 12 rows.

## Demo probe (2026-12-07, after team-mode demo rate read ~-30% over the first 12 rows on 0.4.0)
Scripted bumps, fresh arena each, bumper boosting into a victim 400 uu ahead (scratchpad demo_probe.cpp / demo_probe2.cpp):
- 1,568 upright straight-line configs (speeds 1400-2300, victim yaw 0-180, lateral offset 0-120, victim parked/moving, ground/air,
  opponent/teammate): bump and demo outcome IDENTICAL on every config (470 demos each; teammates never demo; victim speed identical).
- 9,000 tilted/angled configs (pitch -30..30, roll -60..60, heading -30..30, offset 0-130, ground/air, 2210 and 2300 uu/s):
  demos 3,579 -> 3,537 (-1.2%): 47 lost, 5 gained. Losses sit in edge geometry (roll +-60, airborne, glancing offsets 110-130),
  usually still a bump at the same tick - consistent with 0.4's GJK demo sweep and tick-start rotation. Non-demo bump outcomes identical.
So the engine explains about 1% fewer demos, not 30%: the in-run drop is noise or behaviour (in-run 2v2 demo rate sat inside the
pre-switch 12-row range; attempt conversion 0.030 vs a pre range of 0.034-0.052 is the panel to watch).
