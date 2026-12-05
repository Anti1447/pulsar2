# Zero-boost reset slice (2026-12-04, LIVE since 08:47, user: "It bothers me in matches let's build and run")

## Status
- Code: `StateSetters/ZeroBoostState.h`, wired in `src/ExampleMain.cpp` (`zeroBoostChance` 0.27, Pulsar3 only). Test `tests/test_zero_boost_state.cpp` on real arenas:
  share 0.273 (2v2) / 0.275 (3v3), 1v1 never, only boost changes. Full run 716/716.
- Restarted from checkpoint 33232334532 (boot probe 3/3). Previous binary: `build-uneven/switch/old42`. Read points: 33.53B and 33.83B.
- Restart baselines (last 0.1B before 33.232B): five-bot kickoff last 8 39.2 / 36.7 / 28.9; speed to ball 578 / 552 / 475; ball touch ratio .02072 / .00885 / .00469;
  boost 31.0 / 29.2 / 24.4; aerial touch ratio .00132 / .00110 / .00093 (1v1 / 2v2 / 3v3).
- Known confound, written before any reading: starting some resets empty lowers the team average-boost metric by itself, so the boost guard can trip without any
  behaviour change, and it also disturbs tracking of the 2026-12-03 boost rewards.

## Problem, and how strong the evidence is
User saw Pulsar3 "freak out" in 3v3 with every car at 0 boost. `docs/ZERO_BOOST_DIAG.md` (checkpoints 31.94B and 33.15B, argmax, vs Nexto):
- At exactly 0 boost Pulsar3 jumps far more: 3v3 jumps/s held-at-0 / normal = 1.40 then 1.50; 2v2 1.38 then 1.49. Nexto does not (0.49 -> 0.52).
- "Stops playing" was never reproduced.
- Evidence that it COSTS games is weak now: at 33.15B 3v3 held at 0 vs Nexto was 41-20-67 (67% of decided games, normal boost 54%), all start at 0 was 43-43-42
  (it was 26-39-63 at 31.94B). Pulsar3's speed at 0 boost (1358) is above Nexto's (1296), so part of the jumping is probably flipping for speed.

## Why it may never have been learned
Pulsar3 resets: Kickoff 0.25 (33 boost), AirDrill 0.1875 (45-100), AirPlay 0.1875 (mostly 50-100), BallNearCar and Random 0.1875 each (uniform 0-100 per car).
No training episode starts with every car at exactly 0. Cars do run empty during play; how often all are empty at once is not measured.

## Change (one lever)
- New state setter wrapper: after the inner reset, with probability p set EVERY car's boost to 0. Pads, positions and ball are left as the inner setter made them.
- Applied only to the BallNearCar and Random slices, only in 2v2 / 3v3 arenas. p = 0.27, so about 10% of team-mode resets start empty. Kickoff and air slices untouched.
- Fixed and non-adaptive, the same in every team arena (no drill arenas, no banked states: COMPOSITION_CRITIC C1/C2). Rewards, goal weight and episode ends unchanged.
- Compiled test: share close to p, 1v1 never touched, kickoff and air slices never touched. Rebuild, restart from the latest checkpoint.

## Pre-registration (guards unchanged from the approved design)
- Reading points: +0.3B and +0.6B, `ZeroBoostDiag` modes 2 and 3 vs Nexto, same seeds, two checkpoints per point, run one at a time (about 15 min each, the
  trainer runs slower meanwhile).
- Success at +0.6B: jumps/s held-at-0 / normal at or under 1.20 in BOTH 2v2 and 3v3 (now 1.49 / 1.50), and all-start-at-0 decided win rate not below the 33.15B value
  (2v2 63%, 3v3 50%).
- Guards (any one: report and propose revert): five-bot kickoff last 8 in any mode more than 3 points under its value at the restart; speed to ball or ball touch under 90%
  of the restart baseline; team-mode average boost down more than 2; team-mode aerial touch down more than 30%.
- Not successful at +0.6B: remove it (a slice that does nothing is not kept).
- Revert: p = 0 (or delete the wrapper), rebuild, restart.

## Risks
- Takes about 10% of team-mode resets away from states with boost, where games are mostly played.
- It may cut jumping that is actually useful (speed from flips), which would show up as lower speed or worse empty-start results.
- No control run: a result cannot be proven to come from the slice.

## Second slice: one team empty (user decided 2026-12-04 09:25: add it AFTER the 33.53B read; not built yet)
- Design: in the same team-mode BallNearCar and Random resets, a further 27% (about 10% of team-mode resets, exclusive with the all-empty draw) start with one random
  team at 0 boost and the other at 100. 1v1, kickoffs, air slices, rewards and episode ends unchanged. First slice stays.
- Rule fixed before the read: at 33.53B (mean of two checkpoints), if all-held-at-0 / normal jumps per second is below 1.40 in BOTH 2v2 and 3v3 (baseline 1.49 / 1.50)
  build, test and restart with the second slice. Otherwise report and ask the user first.
- Once it is in, the 33.83B read judges the two slices together; restate the guard baselines at that restart. New one-sided baseline = the 33.53B reading (33.15B: 1.90 / 2.03).

## 33.53B read (11:19): gate for the second slice not met (held-0/normal 1.42 / 1.44); user asked. Numbers in docs/ZERO_BOOST_DIAG.md.

## 1v1 touch guard (2026-12-04)
- 09:37: 1v1 ball touch ratio 90.0% of restart baseline; 09:52: 87.7% since restart, 86.6% since 33.35B (2v2 91.2%, 3v3 95.5%). 1v1 resets are not changed by the slice; 1v1 match
  results were up (Nexto last 8 78%). User at both points: keep, hold to the 33.53B read.
- Rule fixed now: at the 33.53B read, if 1v1 ball touch over the last 0.1B is still under 90% of .02072, recommend reverting the slice and do NOT add the second slice without asking.

## Second slice + car energy cut APPLIED 2026-12-04 11:30 at 33.629B (user: "Add it now and decrease car energy"; overrides the wait-for-33.83B plan)
- `ZeroBoostState` gained `oneSidedChance` 0.27: one random team at 0, the other at 100. Same two resets, 2v2 / 3v3 only, exclusive with all-empty. Revert: `oneSidedBoostChance` 0.
- CarEnergyPotential weight 25 -> 20 in the same restart (docs/CAR_ENERGY_TRIM.md). Goal 150 unchanged. Their effects cannot be separated.
- Test on real arenas: all-empty 0.272 / 0.267, one-sided 0.133+0.134 / 0.134+0.138 (2v2 / 3v3), no other pattern, 1v1 never. 717/717. Binary before: build-uneven/switch/old43. Boot probe 3/3.
- Baselines (last 0.1B before 33.628B): five-bot kickoff last 8 40.4 / 36.6 / 32.4 (last 20 39.8 / 36.3 / 30.3), random-start last 10 35.4 / 35.0 / 25.1, Nexto 1v1 last 20 77.4;
  speed to ball 586 / 564 / 504; ball touch .02106 / .00889 / .00451; boost 32.4 / 31.7 / 27.5; aerial touch .00147 / .00133 / .00106; car energy share 37.8%, goal 13.9%.
- Guards (replace the earlier slice and boost-change guards; any one: report and propose a revert): five-bot kickoff any mode more than 3 under last-8 baseline (needs 4 checks);
  speed to ball under 95%; ball touch under 90%; boost down more than 3 in any mode; team aerial touch under 70%; Nexto 1v1 last 20 under 66%; SupportingPlayerBoost share over 8%.
- Zero-boost reads: 33.93B (progress only) and 34.23B (final, replaces 33.83B), two checkpoints each. Success at 34.23B: all-held-0/normal jumps at or under 1.20 in both modes;
  all-start-at-0 decided win % not below 63 / 50; one-sided held (0 vs 100)/normal at or under 1.60 in both (33.53B: 1.99 / 2.24). Not successful: propose removing the slices.
- Known confound: both slices change average boost mechanically (the one-sided one raises one team and empties the other), and lower car energy also touches flips and boost.

## SECOND SLICE REVERTED 2026-12-04 14:03 at 33.990B (3v3 five-bot guard broke; user chose "the second slice only")
- Guard: 3v3 five-bot kickoff last 8 29.0 (limit 29.4); single checks 27.1 / 26.8 / 25.5 / 28.1 at 33.85-33.99B. 1v1 39.0, 2v2 38.4. Cause not established (car energy cut is the other candidate).
- Change: `oneSidedBoostChance = 0` (code and test kept). All-empty slice and car energy 20 stay. Boot probe 3/3. Binary before: build-uneven/switch/old44.
- It was live 33.629 -> 33.990B (0.36B).
- 33.93B read (checkpoints 33950034368, 33975090249, taken before the revert took effect): all-held-0/normal jumps 1.44 / 1.44 (33.53B 1.42 / 1.44): all-empty slice shows no movement.
  One-sided case (the second slice's target) had improved: held 0 vs 100, jumps/normal 1.99 -> 1.78 (2v2), 2.24 -> 1.96 (3v3); start 0 vs 100 decided win 36 -> 43, 17 -> 27.
- Rule fixed now: judge the revert after 8 kickoff checks since 33.990B (about 34.37B). 3v3 five-bot last 8 at or above 29.4 = recovered. Still under = the second slice was probably not the cause; propose reverting car energy to 25.
- 34.23B final read now judges the all-empty slice only (same criteria for held-0/normal and start-at-0; the one-sided figure is report only).

## 34.23B final read (all-empty slice): NOT successful
Held-0/normal jumps 1.48 / 1.50 (needed 1.20 or less), start-at-0 decided win 65 / 49 (floor 63 / 50). Numbers: docs/ZERO_BOOST_DIAG.md. Removal (`zeroBoostChance` 0) proposed to the user; not applied.

## INCIDENT 2026-12-04 16:38: boot probe rejected every recent checkpoint (restart for the slice removal)
- Stopped cleanly at 34.367B; restart with `zeroBoostChance` 0 (built, 717/717). The boot sanity probe failed 34.200-34.367B (0-1 of 3 kickoffs), quarantined 8 checkpoints (`corrupt_*`), both best_r archives failed too, and the loader started a "new model". Killed with --kill after about one iteration; nothing saved. 6 policy versions and 1 reference renamed `stale_*`.
- Sandbox (build-probe, removed after): the previous binary (build-uneven/switch/old45) fails the same checkpoint, so the slice change is not the cause. 33.975 / 33.550 / 32.311B pass 3/3; 34.000B 1/3; 34.125B 0/3; 34.200B 1/3 at boot, 3/3 on retest; 34.367B 0,0,0,0,1,1.
- Offline 1v1, argmax, 32 games: 34.367B vs Nexto 17-12-3 (33.975B 19-10-3); against itself decided in about 9 s. 2v2 / 3v3 not tested. Last in-training gauntlet at 34.366B was normal. Reading: probe false positive; why recent checkpoints fail it is NOT known.
- Copies kept: build/boot_reject_20261204/. Trainer left stopped, waiting for the user. WARNING: with the probe enabled, any restart (also the crash auto-restart) can repeat this cascade.

## RECOVERY 2026-12-04 16:46 (user: "Restore 34.37B with the startup check turned off")
- Restored: the 8 `corrupt_*` checkpoints renamed back, 6 `stale_*` versions and 1 reference renamed back (32 versions / 8 references load). Offline argmax 32 games vs Nexto at 34.367B: 1v1 17-12-3, 2v2 13-12-7, 3v3 8-9-15.
- `cfg.bootSanityCheckEnabled = false` for Pulsar3 (TEMPORARY). Binary before: build-uneven/switch/old46. Boot loaded 34366552655, first iteration 34.368B.
- All-empty zero-boost slice is now OFF (`zeroBoostChance` 0). Training-row guard baselines: last 0.1B before 34.362B (boost 31.0 / 30.7 / 25.4); five-bot floors stay 37.4 / 33.6 / 29.4.

## Why the probe failed (measured 2026-12-04 16:50, tests/test_boot_probe_diag.cpp, 128 self-play 1v1 kickoffs, CPU)
| checkpoint | sampled: touch within 8 s | argmax: touch within 8 s | sampled within 19 s | argmax within 19 s |
|---|---|---|---|---|
| 33.975B | 77% | 100% (median 5.0 s) | - | - |
| 34.367B | 40% | 0% | 52% | 0% |
The probe measured real behaviour: against itself the 34.367B policy mostly does not go for the 1v1 kickoff. In the kickoff gauntlet vs Nexto, Pulsar3 has had 0 first touches in every 1v1 run sampled since 33.0B (Nexto 85-96 of 96), while still winning 66-85%. Longer windows do not fix the probe; it needs starts that do not depend on the policy choosing to take a kickoff.

## NEW BOOT PROBE, built 2026-12-04 17:00 (user: "Yes"); takes effect at the next restart (running process still has the probe off)
- `Learner::BootSanityProbe`: 10 episodes of 8 s from `StateSetters/ProbeBallState.h` starts, pass = touch in 6 or more. `bootSanityCheckEnabled = false` line removed from ExampleMain. Binary before: build-uneven/switch/old47.
- Calibration (128 episodes): healthy 33.975B 99%, 34.367B 100%; uniform actions 8-9%, redrawn weights 6-10%, policy + shared head + 1 std noise 3-7%. Noise on the POLICY file only still reaches 97-98%: the check catches gross damage, not mild damage.
- End to end in a throwaway folder (GGL_SMOKE, killed after the check): healthy 34.367B 10/10; same with POLICY.lt and SHARED_HEAD.lt damaged 1/10, rejected. Suite 723/723.
- Not changed: when every checkpoint is rejected the loader still starts a new model. Proposed: stop instead.
- 2026-12-04 17:06: restarted from 34421445541 with the new boot probe (10/10) and KickoffOutcome gate off; 32 versions / 8 references, first iteration 34.422B.
