# RocketSim 0.4.0 -> 0.4.1 offline prep (2026-12-08)

The live run stays on 0.4.0. Nothing in the live tree, `build/` or the trainer was touched.

- Crate: `rocketsim-0.4.1.crate` from crates.io, 281,599 bytes. SHA-256 `61b18aabc11d9cf00e4619d416b7f4d12d6c14fa8423de44fb6a45a206c13244`, which matches the crates.io index.
- Isolated copy: the RocketSimV3 workspace, with `rocketsim/` replaced by the unmodified 0.4.1 crate. It lived in the session scratchpad (`rs041_work`), which can be cleared.
- Port: **none needed.** `rocketsim_ffi` builds against 0.4.1 unchanged (release, 12 s).
- `wake_ball()` after `rsf_arena_set_ball_state`: **still required.** 0.4.1's docs still say "State edits preserve sleep". The 0.4.1 sleeping-ball fix is about a car touching a sleeping ball, not about state sets.

## Measurements (same binaries, only the FFI lib differs)

| check | 0.4.0 vs 0.4.1 |
|---|---|
| `tools/engine_probe/engine_probe` (ball drops, roll, car hits, rebounds, air pitch) | identical output |
| `tools/engine_probe/mech_probe` (rest height, jumps, double jump, 4 dodges, accel, turns, landing, wavedash sweep, pad pickups, demo, kickoffs) | identical output |
| boost pads | 4 small pads moved from y = ±2300 to ±2302 (x = ±1788). Everything else is identical. |
| sleeping ball, car drives into it after 600 still ticks | identical (touch tick 147, ball 2475 uu/s) |
| 40 seeded random-control games (1v1 and 3v3, 2400 ticks) | 33 of 400 ball traces differ, all by small chaotic drift. 3v3 mean ball speed is 170 vs 153 uu/s, from few touches (1.45 vs 1.35 per game), so this is noise-level. |
| wavedash/catch/bump/ballpred engine tests (40) | 37/40 on both. The same 3 known failures are pinned to 0.3.5 tick timing (see the fork's `FINDINGS_0.4.0.md`). One printed wavedash gain is 1.70 vs 1.72. |
| physics speed (microbenchmarks, measured while the trainer runs) | 0.4.1 is about 10-15% slower (BallPredArena 1.03M vs 0.94M player-steps/s) |

## Verdict

0.4.1 is a drop-in change: no FFI edits, and the mechanics and engine probes are bit-identical. The visible differences are the 2 uu pad
move and small drift in contact-heavy play, which is the expected effect of the jump/flip-order, contact-order, wheel-cap and air-torque
commits. The slower physics is the main cost. Physics was a small share of collection time on 0.4.0 (7% slower was negligible), but it
should be checked in steps/s after a switch.

Switching is a separate step after the current combined read. It needs the user's go-ahead, a backup, a stop + start, and a pre-registered
read against the same engine-switch guards.
