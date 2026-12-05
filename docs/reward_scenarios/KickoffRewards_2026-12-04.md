# Kickoff rewards re-audit, and the time cost question (2026-12-04, Pulsar3, 30 Hz)

Read-only audit: no reward, weight or `BuildRewards` line changed. Logic confirmed by 5 new compiled tests (`tests/test_reward_audit_kickoff_30hz.cpp`; suite 723/723).

## 1. Intent (from the headers; the user has not re-confirmed it for this audit)
- KickoffRace: pay getting the first touch of a contested kickoff, faster pays more; pay nothing for rushing into an opponent who hangs back.
- KickoffOutcome: pay how the kickoff turned out 2 s after the first touch; charge both sides if nobody goes.

## 2. Registration
| reward | in Pulsar3 | class | weight, wrapper |
|---|---|---|---|
| KickoffOutcomeReward | live | one-shot; antisymmetric when someone touches, both sides negative on a standoff | 30, none |
| KickoffRaceReward | removed 2026-11-25 | one-shot event | was 60, ZeroSum 0.3 |
| KickoffStandoffPenalty | not used | one-shot terminal penalty (fires only if the episode ends untouched) | - |

## 3. Scenarios (weighted values, 1v1)
| # | tier | setup | value | verdict |
|---|---|---|---|---|
| R1 | easy | Race: contested touch at 2.2 s (step 66, window 45) | 0 | MISALIGNED: the window is 1.5 s at 30 Hz, shorter than any real kickoff |
| R2 | easy | Race: contested touch at 1.0 s (physically too early) | +20 / -20 | ALIGNED logic |
| R3 | middle | Race: same touch, opponent 2000 uu away and still | 0 | ALIGNED |
| R4 | middle | Race: both touch the same step | net 0 | ALIGNED |
| R5 | hard | Race with a 105-step (3.5 s) window, computed only: touch at 2.2 s / 3.27 s | 22.3 / 4.0 | proposal, not built |
| O1 | easy | Outcome: nobody touches by 3.5 s | -18 each, once | ALIGNED with the header |
| O2 | hard | Outcome: blue touches at 3.2 s, orange 2000 uu away and still | blue 0, orange 0 | MISALIGNED: the side that hung back is spared the -18 by the other side going |
| O3 | middle | Outcome: first touch after the standoff fired | nothing more | AMBIGUOUS: no kickoff signal at all after 3.5 s |
| O4 | easy | Outcome: contested, blue first, ball y +1250, vy +1150 at resolve | +18.75 / -18.75 | ALIGNED |
| O5 | middle | Outcome: contested, blue first, orange takes it back, ball y -1250, vy -1150 | -9.75 / +9.75 | ALIGNED |
| O6 | middle | Outcome: goal inside the window | +30 / -30 | ALIGNED |

## 4. Farming and gaming
- Neither can be looped: one payment per kickoff.
- Outcome, volunteer's dilemma (O1 + O2): if the opponent goes, waiting costs nothing; going alone earns 0 and carries the counterattack risk. Each side prefers that the other goes.
- Race against a waiting opponent pays 0, so on its own it does not break a mirror standoff.
- Outcome is not zero-sum on a standoff (-36 per 1v1 kickoff in total).

## 5. Measured (tests/test_boot_probe_diag.cpp, 128 self-play 1v1 kickoffs, sampled actions; argmax in brackets)
| checkpoint | touched within 3.5 s | within 8 s |
|---|---|---|
| 33.975B | 25% (0%) | 77% (100%) |
| 34.367B | 9% (0%) | 40% (0%) |
So the -18 standoff charge lands on about 75% (33.975B) and 91% (34.367B) of sampled 1v1 self-play kickoffs. Why the policy moved further that way is not established.
Training panels vs outside bots (all modes, sampled): Pulsar3 first touch 33-56%; no-touch kickoffs 0%; vs Nexto, goals against within 5 s 1.34% of kickoffs, for 0.017%.
Correction to the 16:55 report: 0 first touches vs Nexto in the 1v1 kickoff gauntlet may simply be Nexto arriving sooner; it is not by itself evidence of waiting.

## 6. TimeCost (live: 0.01 x 0.5 = 0.005 per step, 0.15 per second, both sides, not wrapped; reward share 0.39%)
- 20 s without a touch: -3.0 undiscounted; never-ending value at gamma 0.99846: -3.25. Compare standoff -18, concede -127.5.
- Touching 1 s earlier saves 0.15. Doubled (0.02): 0.30. It cannot move the kickoff decision.
- It charges every state and both sides alike. At 10x (-32 discounted) it starts to make ending the episode, including by conceding, noticeably cheaper.
- Recommendation: leave it.

## 7. Recommendation (not applied)
One lever: remove KickoffOutcome's contested gate (`contestDistUU` very large), so an uncontested first touch is scored by its result 2 s later. Going alone then earns first-touch and field credit if it works, loses if countered, and the waiter gets the mirror. Then, separately, consider KickoffRace with a 105-step window.
Cost: it brings back some pay for rushing a hang-back, now judged by the result.

### Pre-registration (if applied)
- Metric (this diagnostic, two checkpoints, +0.3B): sampled 1v1 self kickoffs touched within 3.5 s from 9% to at least 25%; argmax touched within 8 s from 0% to at least 50%.
- Guards: five-bot kickoff last 8 floors 37.4 / 33.6 / 29.4; Nexto goals against within 5 s of kickoff not above 2.0% (now 1.34%).
- Viewer: both cars leave at kickoff in 1v1. Revert: contestDistUU back to 1500.

## 8. APPLIED 2026-12-04 17:05 (user: "Yes, apply now"): contested gate off in Pulsar3
`kickoffOutcomeCfg.contestDistUU = 1e9` in `BuildRewardsPulsar3`; test `Kickoff30Hz_outcome_gate_off_scores_an_uncontested_touch` (+0.35 / -0.35); suite 724/724. Binary before: build-uneven/switch/old48.
Baselines (last 100 rows before the restart): Nexto goals against within 5 s 1.34%, for 0.017%; Nexto first touch (theirs) 67.3%; Pulsar2 goals against 5 s 0.56%; KickoffOutcome share 0.29%. Read at about 34.73B, two checkpoints, thresholds in section 7.
The car energy step at 34.63B would overlap this read: ask before applying it.

## 9. Correction 2026-12-04 17:40: the training kickoff panels are cumulative
The `*/Kickoff ... %` panels are running totals since run start, so the training figures in sections 5, 7 and 8 (first touch 33-56%, Nexto first touch 67.3%, goals against within 5 s 1.34% / for 0.017%, Pulsar2 0.56%) are lifetime averages, not current rates.
Interval rates (rate x count, differenced). 0.2B before the 17:05 restart -> 34.422-34.513B: Nexto goals against within 5 s about 0.00% -> 0.00% (n 827 / 598); Nexto first touch 69.9 -> 68.7; Pulsar2 first touch 63.8 -> 71.0; ChronosV2 62.9 -> 72.7; GalactusV2 58.9 -> 60.7 ("first touch" = the outside bot's).
Over 0.15B blocks Pulsar2 ranged 52-66 and ChronosV2 61-66 before the change; one block after it is above both ranges (the same restart also differs from earlier blocks by the zero-boost removal). Recheck at the 34.73B read.
The 2.0% guard is now computed on the interval rate (scratchpad guard4.py).

## 10. Early look 2026-12-04 ~18:00 at 34.550B (+0.13B since gate off; one checkpoint, not the registered read)
User, 2026-12-04: first touch does not necessarily mean a good kickoff; the end goal is that the bot does not stall and wait for the opponent to go first.
Self-play 1v1 kickoffs (128), touched within: 3.5 s / 8 s / 19 s, sampled (argmax).
- 33.975B: 25% (0%) / 77% (100%) / not measured
- 34.367B: 9% (0%) / 40% (0%) / 52% (0%)
- 34.550B: 12% (0%) / 80% (12%) / 97% (100%); median first touch sampled 5.1 s (19 s window), argmax 9.3 s
Reading: the never-going standoff is gone in this checkpoint; kickoffs are still slow. Registered thresholds (3.5 s >= 25% sampled, 8 s >= 50% argmax) not met yet.

## 11. REGISTERED READ 2026-12-04 ~19:57 (two checkpoints past 34.73B): NOT MET
Touched within 3.5 s / 8 s / 19 s, sampled (argmax):
- 34.750B: 5% (0%) / 49% (0%) / 71% (20%)  - stalling
- 34.775B: 21% (49%) / 83% (54%) / 99% (77%)
Thresholds (sampled 3.5 s >= 25%, argmax 8 s >= 50%) not met on average; the 19 s figure swings between checkpoints 25M apart (34.550B was 97% / 100%). Compared with 34.367B under the old gate (19 s 52% / 0%) the mean is better, but standoffs still occur.
Motion energy cut NOT applied: its condition (19 s about 90% or more) failed; user asked. Keep or revert of the gate: with the user.

## 12. Guard breach 2026-12-04 20:11 (34.783B): five-bot kickoff 3v3 last 8 = 27.9 (floor 29.4)
Random-start 3v3 (two runs, 34.653 / 34.743B): five-bot 17.3, Nexto 38.0, lowest since at least 32B. Kickoff 3v3 8-check blocks since 32.5B ranged 25.0-31.8, so the kickoff number alone is inside history.
Link to the gate change unproven: KickoffOutcome is about 0.3% reward share; arena mix and training opponents unchanged across the restarts; the zero-boost slice removal and the 16:46 restore fall in the same window. Revert proposed to the user (asked).

2026-12-04 21:26 (34.99B): 3v3 five-bot last 8 26.8 (floor 29.4; newest check about 29); new: 2v2 training ball touch 89.3% of the 34.418B baseline (guard 90) with 2v2 aerial touch at 120%. Nexto 1v1 last 8 80.3. Keep or revert still with the user.
2026-12-04 21:41 (35.016B): 3v3 five-bot last 8 26.8; 2v2 training touch 87.0% of baseline. Longer history of ball-touch % in 0.2B blocks since 32.4B: 1v1 1.91-2.15 (now 1.90), 2v2 0.83-0.92 (now 0.84), 3v3 0.45-0.49 (now 0.456): levels are inside history, the 34.2-34.4B baseline was high. Still with the user.
2026-12-04 21:56 (35.05B): 3v3 five-bot last 8 27.5 (newest check about 31); 2v2 touch back to 91.0%; 1v1 speed to ball 94.6% of baseline (guard 95). Still with the user.

2026-12-04 about 22:00 user decision: "Wait" - kickoff gate stays off, no revert; motion cut stays on hold. Ask again only if guards worsen materially, or when all guards are ok (then ask about the motion cut).
2026-12-04 22:56 (35.20B): all guards ok (first clean check since 20:11): 3v3 five-bot last 8 29.9; newest kickoff check at 35.195B; random-start 35.196B five-bot 36/39/29.
2026-12-04 23:50: motion energy cut applied at the 35.336B pause (docs/CAR_ENERGY_TRIM.md).
