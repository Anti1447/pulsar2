# Possession proposal (DRAFT v2, nothing applied) - 2026-12-11

Source: `docs/CONCEDE_STUDY_2026-12-11.md`. In 1v1 against GalactusV2 we make 25 contact steps per car-minute to its 87, and it collects 560
boost per car-minute to our 408. Conceded goals follow attacks where the scorer touches ~5 times to our ~2. Kickoffs are fine.

## The change (recommended): BallProximityPotentialReward weight 4 -> 6 (one number, no new code)
Why 6 and not 8 (v1 said 8): after the farm audit below, the only steady income the term has scales with the weight (22.5 per minute at 8,
16.8 at 6, 11.2 now at 4). 6 is a x1.5 step: measurable, and smaller worst case. If it moves the right way but too little, step again.

## Anti-farm design (user, 2026-12-11: "extremely careful"). Five layers
1. **The mechanism is an exact potential and stays one.** r = gamma x Phi(s') - Phi(s) with gamma = PULSAR3_GAMMA 0.99846 = the learner's
   gaeGamma (ExampleMain threads g_TrainGamma). Never gated, never clipped, never made one-sided (a gate breaks the telescoping; that
   is the rule in CLAUDE.md). Under ZeroSum the term is Psi = Phi_own - Phi_opp.
2. **Proven by compiled tests** (`tests/test_possession_antifarm.cpp` 8/8 plus the existing `test_reward_audit_ballproximity.cpp`, 30/30 together):
   * random 600-step paths: discounted return = gamma^T Psi_end - Psi_start to 0.02, at weights 4, 6, 8 -> no loop, orbit, shuffle or
     approach-retreat cycle can be harvested;
   * circling the ball with the opponent circling too (equal distance) for 60 s pays |x| < 0.5;
   * closing a 3000 uu gap pays more than 10x what parking far pays over the same steps;
   * a 3 s demo cycle pays demoer and victim under 1.5 raw each (the demo-flip step is skipped);
   * the potential never exceeds 1.08 in 1v1/2v2/3v3 (20000 random layouts), so an episode end (NoTouch) is worth at most w x 2.16
     (13 at w=6, 17 at w=8: 9% and 12% of a goal), and a free rider in 3v3 is paid exactly what the striker is; stacking is worth less than spacing.
3. **The one real income, stated openly:** being FAR from the ball while the opponent is ON it pays (1 - gamma) x (Phi_opp - Phi_own) x w per
   step = 0.0094 per step at w=6 = 16.8 per 60 s (11% of a goal; 11.2 and 7% at the current w=4, 22.5 and 15% at 8). Its mirror (being on
   the ball while the opponent is far) costs the same, so hugging is taxed, never paid. This is the exact discounted offset of the potential
   (the critic should learn it as value), but a policy that drifts to "stand back" would be exactly this farm. Hence layer 4.
4. **Automatic farm watch (offline recorder, repeated at each read):** from `tools/concede_study` + `farm_watch.py`, baseline now (1v1 Galactus /
   Chronos): nearer to the ball than the opponent 32.9% / 35.9% of steps; parked far (>2500 uu, <600 uu/s) while the opponent is within 1000
   uu 0.46% / 0.33%; hovering within 600 uu of the ball without touching for >3 s 0.17% / 0.15%. ALARM if parked-far doubles (>1.0% in 1v1) or
   hovering doubles (>0.35%) while the touch rate does not rise.
5. **In-update guard (live, every 15 minutes):** `FARM-WATCH` line in the update report: proximity share (alarm >12%), mean reward per step
   (alarm |x| >0.02; now -0.0007), 1v1/2v2/3v3 ball touch ratio (baseline mean of the last 200 iterations: 0.0214 / 0.0094 / 0.0051).
   A breach is reported at once with the revert question; nothing reverts by itself (restarts need the user).

## Success and revert (pre-registered)
* Applied at the next stop/start; backup `build-uneven/switch/old101`. Boot probe 10/10.
* Read: 5 random-start checks after the restart + offline recorder repeat (512 games each, 1v1 Galactus and Chronos) at about +1B.
* Success (2 of 3): (1) in-trainer 1v1 ball touch ratio >= 0.0235 (+10% on 0.0214) averaged over the last 100 iterations by +0.5B;
  (2) recorder: nearer-to-ball-than-opponent >= 36% vs Galactus 1v1 (now 32.9%) and contact steps per car-minute >= 32 (now 25);
  (3) 1v1 NOT RETIRED random-start average >= 49.0.
* Guards: floors NOT RETIRED random 43.2/44.7/40.7, kickoff 51.8/47.1/46.6; ball and aerial touch >= 90% of base; 1v1 boost held >= 30;
  useful wavedashes/min >= 4.3 (1v1); the two farm signatures above.
* Revert: 6.f -> 4.f, rebuild, stop/start. Trigger: a floor breach on 2 consecutive checks, any farm alarm held for 3 consecutive reads,
  or a guard broken at 5/5. The user decides; the update reports it as a question.

## Limits
Fabricated-state tests prove the reward logic, not that the bot cannot find a behavioural exploit; layers 4 and 5 are the watch for that.
The recorder's baseline came from one checkpoint (54.35B) and carries about +-3 points of share noise per 512 games.

## Not chosen now
* TouchAccel 10 -> 20: pays after contact, not the contest itself (share 2.5%).
* New "contested touch" reward: new code, own scenario test and harness. Only if the weight step shows the direction is right but too small.

## READ RESULT (2026-12-11 23:50, weight 8 from 54.554B, read at 55.20B, +0.65B; checkpoint 55200391240)
Pre-registered success needed 2 of 3. Result: **1 of 3 - NOT MET.**
1. In-trainer 1v1 ball touch ratio >= 0.0235: **FAIL** - 0.0214 over all 133 rows on weight 8, 0.0210 over the last 33 (baseline 0.0214). 2v2 0.0092 (0.0094), 3v3 0.0052 (0.0051): flat.
2. Offline recorder, 512 games 1v1 vs Galactus (checkpoint 55.20B vs baseline 54.35B at weight 4): **FAIL** - nearer to the ball than the opponent 33.0% (baseline 32.9%, need >= 36%); contact steps per car-minute 19.7 (baseline 25, need >= 32). Share 41.9%. Chronos 1v1: nearer 37.7% (baseline 35.9%), contact steps 40.2, share 38.8%.
3. 1v1 NOT RETIRED random-start average >= 49.0: **PASS** - six checks 51.3, 52.3, 48.1, 48.9, 52.2, 49.8, mean 50.4.
Farm watch: clean the whole way. Proximity share 6.8-7.2% (alarm 12), mean reward/step within +-0.002 (alarm 0.02), parked-far 0.48% / 0.36% (baseline 0.46 / 0.33, alarm 1.0), hover 0.13% / 0.09% (baseline 0.17 / 0.15, alarm 0.35). Guards: no floor breached; boost held 32.0 (>= 30); wavedashes 4.7 (>= 4.3).
Reading: the lever is safe but inert on possession. Weight 4 -> 8 changed neither the touch rate nor how often we reach the ball first. Revert trigger was NOT hit (no floor breach, no farm alarm), so reverting is a choice, not a rule. Caveat: the recorder baseline used a different checkpoint, and the weight-8 run lost ~5 h to a WSL outage (steps are what count, 0.65B).
