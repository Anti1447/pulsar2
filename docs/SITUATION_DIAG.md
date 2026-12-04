# Situation diagnostic (pre-registration, 2026-12-03, before any result)

User: "Test 3s diagnostic" (idea 3 of the improvement list). Measurement only: nothing in training changes. CPU, niced, on a copy of one checkpoint.

## Method (`tests/test_situation_diag.cpp`, `tools/situation_diag.py`)
- Pulsar3 (argmax) against Nexto, GalactusV2, ChronosV2, Pulsar2, Ripple, Fury and itself, in 1v1 / 2v2 / 3v3. Per pairing: 2 batches of 128 games from seeded
  mirrored random starts (argmax) and 1 batch from kickoffs (sampled, both sides, so games differ). A game ends on a goal, 20 s without a touch, or at 60 s.
- Once per second each team is tagged with the situations it is in (own frame, attacking +y). Outcome: +1 / -1 / 0 = this team scores / concedes / neither within 15 s.
  Snapshots whose game hit the 60 s cap less than 15 s later are dropped.
- **Gap(S)** = our mean outcome when WE are in S minus the bot's mean outcome when IT is in S. **Excess(S)** = Gap(S) - Gap(all snapshots): what S costs beyond our general
  strength difference. 95% intervals by bootstrap over games (mirrored pairs kept together).
- Critic: main, short-goal and long-goal values at the same snapshots. Per situation, the correlation of the short goal value with the discounted goal outcome
  (gamma 0.99846), and the mean error after one linear fit over all snapshots (positive = the critic expected better than happened).

## Decision rules (fixed now)
- A situation is **weak** in a mode if Excess <= -0.05 with the interval below 0, pooled over the six bots, AND it is negative against at least 4 of the 6.
- Candidate for training resets (idea 3, part two): weak in at least 2 modes. Nothing is changed without the user.
- The critic **misjudges** a situation if |mean error| >= 0.05 with the interval excluding 0, or its correlation is below two thirds of the all-snapshot value.
- No weak situation found = idea 3's training half is not supported; say so.

## Limits (known in advance)
- Situations are states play led to, not random assignments: a bad number can come from how we got there (selection), not from how we play the state.
- Tags overlap. About 20 tags x 3 modes means a few will pass by chance; the two-mode and 4-of-6 rules are the guard.
- CPU games, not the GPU gauntlet; opponents argmax at their trained rate.

## Amendment 2026-12-03, after a smoke run of 16-game batches and before the full run
- The Gap / Excess measure above is flawed: outcomes are zero-sum, so "us in S against the bot in S" gives the same number for mirror situations (defending and attacking,
  closer and farther) and cannot tell them apart. Replaced by **Delta(S)** = [our mean outcome against the bot in S - par(S)] - [the same over all snapshots], where par(S)
  is the mean outcome of a team in S in self-play. The -0.05 threshold, the interval, 4-of-6 bots and two-mode rules are unchanged. Delta(S) is "where the gap to outside bots
  concentrates", relative to how the same situation goes against ourselves.
- The kickoff batch now plays argmax like the gauntlet (sampling the bots at temperature 1 changed their strength).
- Sanity from the smoke run: 3v3 random-start win rates against Ripple and Fury were close to the live random-start gauntlet.

## Results (2026-12-03 15:35, checkpoint 30900221998; full tables in research/results/situation_diag_30900221998.txt)
**Verdict: no situation is weak in two or more modes, so the training half of idea 3 is NOT supported.** Weak in one mode only:
| mode | situation | delta | bots below 0 |
|---|---|---|---|
| 1v1 | team boost low (<20) | -0.066 | 5 of 6 |
| 2v2 | ball in own third | -0.059 | 6 of 6 |
| 2v2 | ball flying at our net | -0.059 | 6 of 6 |
| 3v3 | ball in their third | -0.054 | 6 of 6 |
| 3v3 | ball flying at their net | -0.051 | 6 of 6 |

- Below threshold but negative with the interval under 0 in all three modes: ball up a wall (-0.035 / -0.023 / -0.014). Does not pass; recorded only.
- Kickoff states are not a relative weakness (delta +0.11 to +0.15).
- Critic (short goal) correlation 0.64 / 0.53 / 0.51 in 1v1 / 2v2 / 3v3. Flags: kickoffs in all modes (low correlation, states nearly identical), and 1v1 own car demoed (error -0.071). No other blind spot.
- Check against the live random-start gauntlet: random-start batches agree roughly (3v3 Nexto higher here). The kickoff batches differ from the live kickoff gauntlet per bot, in both
  directions (Nexto 1v1 44% of decided games here against about 74%; GalactusV2 37% against about 20%). Cause not established; kickoffs have very few distinct layouts.
- Trainer ran slower beside it (about 43k steps/s at 15:07 against about 60k), recovered afterwards. 706/706 tests.
