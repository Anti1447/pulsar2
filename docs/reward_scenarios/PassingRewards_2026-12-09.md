# PassingSetupReward + ReceivingPassReward audit (2026-12-09)

Code: `GigaLearnCPP/RLGymCPP/src/RLGymCPP/Rewards/PassingSetupRewards.h`.
Tests: `tests/test_passing_audit.cpp` (new, 10) + `tests/test_passing_setup.cpp` (6). **16/16 pass**; the
`FLAW` tests pin current behavior and must be updated if the code is fixed. Fabricated states on a stand-in
ball path: this checks the logic, not real play.

## Verdict: do not enable either one as written

Both can be earned without a pass happening.

## 1. Intent (confirmed by user: "audit as is")

PassingSetup pays the passer (team modes) when a touch sends the ball where a teammate would get there before
any opponent, more for a clean lob or wall pass; a backward touch to nobody costs a little. ReceivingPass pays
the receiver for moving to a teammate's pass (capped), catching it, and more for hitting it hard on the catch;
small cost for missing it from far away. Goalward direction is not required.

## 2. Class and registration

Both are one-sided event/shaping rewards, meant to be wrapped in `ZeroSumReward`. Both are commented out
(`src/ExampleMain.cpp`, in the older builder, not `BuildRewardsPulsar3`), v3 weights 45 / 22 (Plat), 15 / 15 in
the commented lines. PassingSetup needs `state.ballPred` (Pulsar3 has it).

## 3. Scenarios (raw values, before weight)

| Reward | Scenario | Raw | Verdict |
|---|---|---|---|
| Setup | Open teammate at the landing spot | ~2.8 | aligned |
| Setup | Opponent on the landing spot instead | >1.0 less | aligned |
| Setup | Backward touch to nobody | -0.2 | aligned |
| Setup | 1v1, slow ball, teammate within 800 uu, no prediction | 0 | aligned |
| Setup | Airborne ball straight to an opponent, teammate across the pitch | **1.5** | MISALIGNED |
| Setup | Ground roll to an opponent | **1.5** ("clean lob") | MISALIGNED |
| Setup | Several bounces | 0.8, never 0 | MISALIGNED |
| Receive | Teammate passes, receiver waits still | 0.68 per step, 1.5 per arm | ambiguous: pays standing still |
| Receive | Catch | +1.5 | aligned |
| Receive | Opponent touches first | 0 | aligned |
| Receive | Catch, then blasts it at **own** goal >1400 uu/s | **3.8** | MISALIGNED |
| Receive | Pass missed from far / near | -0.3 / 0 | aligned |

## 4. Farming probes

1. **Receive, cap reset.** Every qualifying teammate touch re-arms and resets the 1.5 cap. A teammate nudging
   the ball toward a stationary receiver pays 0.68 per step: **20 raw per second** at 30 Hz in the worst case
   (touch every step), 1.5 per touch otherwise. No catch needed.
2. **Setup, dribble income.** Any ground or air carry with the teammate 800+ uu away pays at every 0.5 s
   cooldown: **at least 3 raw per second**, about 7-8 with an open teammate. At weight 15 that is 45-120 per
   second against Goal 150.
3. **Setup is mostly a touch reward in team modes.** The trajectory bonus (0.8-1.5) does not depend on the
   teammate or opponents at all.
4. **Wrapper.** `ZeroSumReward` nets mirror play between teams but the individual gradient toward the loop
   remains, and against weaker bots the income is kept.
5. **Penalties.** -0.2 and -0.3 are small and have no meaningful avoidance exploit.

## 5. Causes (file:line)

- Cap reset on re-arm: `PassingSetupRewards.h:563-567`.
- Conversion bonus ignores direction: `:645-649`.
- Trajectory bonus independent of the primary margin: `:331-354`.
- Bounce count cannot exceed 1 because `BallPredCache` ground flags are sticky: `:340-353` with
  `BallPredCache.h:47`. A rolling ball registers no bounce at all.

## 6. Options before enabling

- **A (recommended): one completed-pass reward.** Pay passer and receiver once, only when the teammate gets the
  next touch, with no opponent touch between, the ball having travelled 800+ uu, within about 2.5 s, plus a
  team cooldown; extra for goalward progress. Needs new code and its own tests.
- **B: patch both.** Setup pays only when the primary margin is positive, longer cooldown, ground roll gets no
  lob bonus; Receive does not reset the cap while already armed, conversion bonus only goalward.
- **C: enable as written at a very small weight.** Not recommended; the loops stay.

## 7. Pre-registration (applies to A or B)

- Health: reward share 0.1-3%; suspicious above 8%.
- Watch: ball touch ratio, goals per minute per mode, team bump rate, completed passes per minute (needs a
  counter), 2v2/3v3 gauntlet averages.
- Viewer: teammates passing, not escorting a dribble or trading taps.
- Revert: share above 8%, goals per minute down while touches rise, or a 2v2/3v3 not-retired average down more
  than 3. Revert path: delete the registration line, restore the pre-change binary.
- Timing: user wants it added 0.5B steps into the current batch (about 49.77B), after that batch's read.
