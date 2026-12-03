# TeammateSpacingPenalty (re-added) and TeammateBumpPenalty (new) — scenario report, 2026-12-01

User-directed: "add a teammate bump penalty" and "add teammate spacing penalty back in". Code: `Rewards/TeammateSpacingPenalty.h`,
`Rewards/Events/TeammateBumpPenalty.h`, event flags in `Gamestates/Player.h`, routing in `EnvSet/EnvSet.cpp`. Registered in
`BuildRewardsPulsar3` (spacing `3 x stepScale` = 1.5 per step, bump 10). Tests: `tests/test_teammate_penalties.cpp` (7),
`tests/test_teammate_bump_engine.cpp` (2); 701/701 pass.

## Classification
Both are bare individual penalties (never positive, not zero-sum, not potentials). Spacing is continuous (every step with a close
teammate), bump is a one-step event. Neither applies in 1v1 (no teammates).

## Scenarios (traced by hand, then run as tests)
| Reward | Setup | Value | Verdict |
|---|---|---|---|
| Spacing | 1v1 | 0 | aligned |
| Spacing | 2v2, teammate 500 uu (T 1000) | -0.5 (x1.5 = -0.75 per step) | aligned |
| Spacing | 2v2, 900 / 1000 / 1100 uu | -0.1 / 0 / 0 | aligned (stops at the threshold) |
| Spacing | 3v3, mates at 500 and 500 (T 1500) | -1 (0.667 + 0.667 clamps) | aligned |
| Spacing | teammate demoed, self demoed, kickoff (ball at centre, slow), enemy next to the car | 0 | aligned |
| Spacing | grid of 1600 teammate positions in 3v3 | between -1 and 0, never positive | aligned |
| Bump | bumper of a teammate | -1 (x10) | aligned |
| Bump | the victim, an enemy bump, 1v1 | 0 | aligned |
| Engine | teammate hit at 600 / 1200 / 1800 / 2200 uu/s | callback fires, never a demo | aligned |
| EnvSet | hit from behind in 8 arenas | flag on the bumper (teamBump) and victim (teamBumped) only, none elsewhere, enemy counters untouched | aligned |

## Findings
- Before this change `EnvSet::_BumpCallback` threw away every same-team bump, so no teammate hit was visible to a reward. The new
  flags are separate (`teamBump`, `teamBumped`); `bump`, `bumped`, `demo`, `demoed` and every existing reward are unchanged.
- **Head-on hits:** nose-to-nose, the engine credited the stationary car as the bumper in the probe, not the moving one. In real play
  the penalty lands on whichever car the engine names. It is a limit of the event, not of the reward.
- **Spacing and defenders:** this is the reason it was removed on 2026-11-29 (suspected, never measured). A save with two cars close
  costs up to 1.5 per step, small next to a goal (150) but continuous. Watch Nexto 2v2/3v3 and goals against.
- **Bump weight 10** is a judgement (about 7% of a goal per hit); there was no frequency baseline. The new `Team Bump Rate` panel gives one.
- **Farming probes:** none; a penalty is never positive. Avoidance by degeneracy: both teach staying apart, which is what is asked; the
  failure to watch is a defender refusing to join a save, or an early-termination pull (worst case 1.5 per step, far below a goal).

## Pre-registration
- Panels: `Reward Share %/...TeammateSpacingPenalty`, `...TeammateBumpPenalty`, `Player [mode]/Team Bump Rate`; `tools/pulse.py`.
- Healthy: spacing share 2-4% (was 3.24%), bump share under 0.5%, Team Bump Rate down 30% or more from its first 50M steps.
- Suspicious: spacing share above 6%, gauntlet 2v2/3v3 below 19 / 12 (five bots), Nexto 3v3 last 8 below 33%, goals against rising.
- Viewer: teammates give each other room without leaving a save; no ramming of a teammate to reach the ball.
- Revert: delete the two stack lines (the flags and telemetry stay, harmless).
