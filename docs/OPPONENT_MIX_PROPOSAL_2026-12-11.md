# Opponent-mix proposal (DRAFT, nothing applied) - 2026-12-11

User idea (2026-12-11): lean more into self-play and past versions, drop the external-bot share of training, keep the bots in the gauntlets only.

## Today (ExampleMain.cpp ~1404-1405; verified against the trainer log, "External serve share" lines)
* Seven bots serve at 4% each (`serveFrac 0.28`): Galactus, Chronos, Nexto, Pulsar2, Ripple, Fury, Megabyte. **Dice does NOT serve** (`trainServe = false` since 2026-11-23), so Dice is already a clean held-out bot.
* **Nexto is retired in every mode** (RETIRED_SERVES.json), so its 4% of iterations has no servable arena and plays as plain self-play. Effective external exposure is 24%, not 28%.
* Past versions 16% (`trainAgainstOldChance 0.16 / 0.72`). Effective mix today: **external 24 / past versions 16 / self-play 60**.
* (The first draft of this proposal listed Dice as a served bot and ignored Nexto's dead share. The split test caught both.)

## The finding that shapes the design
The gauntlet is NOT held out today for the six served bots (the ones we measure are the ones we train against); Dice is the exception. Dropping a bot from training turns its gauntlet column into a test of generalisation, the bots we keep are the control, and **Dice is a free reference for pure gauntlet drift**.

## Baseline (gauntlet since 51.6186B, mean +- sd per check; share = wins + half draws)
| Bot | kickoff 1v1/2v2/3v3 | random 1v1/2v2/3v3 |
|---|---|---|
| Ripple | 73.6 / 61.1 / 49.7 | 62.4 / 55.4 / 44.2 |
| Fury | 75.2 / 67.9 / 73.4 | 52.9 / 59.3 / 62.2 |
| Megabyte | 67.6 / 59.1 / 60.6 | 57.1 / 56.4 / 52.2 |
| Dice | 55.5 / 66.8 / - | 47.6 / 64.3 / - |
| Pulsar2 | 63.8 / 51.8 / 42.9 | 59.3 / 49.9 / 39.5 |
| ChronosV2 | 32.4 / 53.7 / 63.3 | 36.1 / 52.4 / 57.8 |
| GalactusV2 | 36.3 / 30.9 / 35.7 | 28.7 / 32.9 / 31.8 |
Noise per check is about +-4 to 6 points, so a pooled average over about 50 checks is good to about +-1.

## Proposed step 1 (one lever: the opponent mix)
* **Drop from training: Ripple, Fury, Megabyte** (`trainServe = false`, 12% of iterations). We beat them most, and Ripple and Fury are on retirement watch anyway. They stay loaded and in both gauntlets, so they become held-out probes.
* **Keep serving: GalactusV2, ChronosV2, Pulsar2** at 4% each (our weak matchups). Nexto stays in the serve list, retired in every mode, exactly as now (its 4% stays dead weight; turning its flag off could disturb the Nexto yardstick counters, a separate decision).
* **Config:** `serveFrac 0.28 -> 0.16` (four serving bots x 4%), `trainAgainstOldChance 0.16/0.72 -> 0.22/0.84` (old versions 22% of iterations). Do NOT leave serveFrac at 0.28: with four serving bots each would get 7%.
* **Result (effective): external 12 / past versions 22 / self-play 66** (nominal 16 / 22 / 62), from 24 / 16 / 60 now. Self-play +6, past versions +6, external -12.
* **Verified:** `tests/test_opponent_mix.cpp` (7/7): the formulas from Learner.cpp, a 600k-roll simulation (shares within 0.4 points, each serving bot at 4.0 +- 0.3%), and two drift guards that read Learner.cpp and ExampleMain.cpp and fail if the roll lines or the live numbers change.

## Pre-registered read (about 1B steps after the restart, at least 30 checks per gauntlet)
* **Held-out probe (the question):** pooled average of the three dropped bots (Ripple, Fury, Megabyte), per mode. Baseline random-start 57.5 / 57.0 / 52.9, kickoff 72.1 / 62.7 / 61.2. PASS if each pooled value is within 2.0 points of baseline or higher.
* **Drift reference:** Dice (never served) over the same window, baseline kickoff 55.5 / 66.8, random start 47.6 / 64.3. If Dice moves as much as the dropped bots, the cause is general skill drift, not the mix change.
* **Control (the kept bots):** Galactus, Chronos, Pulsar2 pooled, baseline random-start 41.4 / 45.1 / 43.0. PASS if not lower than baseline by more than 2.0.
* **Whole-run guard:** floors NOT RETIRED random 43.2 / 44.7 / 40.7, kickoff 51.8 / 47.1 / 46.6; ball and aerial touch >= 90% of base; boost held >= 30; the possession farm watch stays on.
* **Learning-rate guard:** the six-hour trend of `Ref/Oldest Share` (measured against a fixed opponent) must not turn down.

## Revert
`trainServe` back on for Ripple, Fury, Megabyte, `serveFrac 0.28`, `trainAgainstOldChance 0.16 / 0.72`, rebuild, stop/start. Trigger: a held-out or control FAIL at the 1B read, or a floor breach on 2 consecutive checks. The user decides; the update reports it as a question.

## If step 1 passes
Step 2 (separate proposal): drop Pulsar2 (our own old lineage, the most similar to us) and watch; step 3: go to past versions and self-play only, keeping all bots in the gauntlet. Each step needs its own read. Do NOT go to zero external exposure in one move: if the weak-matchup bots (Galactus, Chronos) are what holds those matchups up, a zero-exposure run would show it only after 1B+ steps of drift.

## Risks stated
* Past-version play is a narrow window and its rating overstates skill about 6x, so the ring cannot confirm success. Only the gauntlet and the reference set can.
* Self-play is exposed to nontransitive loops (measured earlier on this project).
* Changing the mix while the possession read is open would confound it. Apply after the possession read (5 random checks + recorder repeat) is closed.
* The held-out probe shows generalisation to four bots only; a pass does not prove it for bots we have never ported.


## APPLIED 2026-12-12 00:30 (user variant) - restarted from checkpoint 55302060430
User changes to the draft: Ripple keeps training, in **3v3 only** (it still dominates there); only Fury and Megabyte are dropped; total external share **15%**.
* Config: Fury, Megabyte `trainServe = false`; Ripple retired in 1v1 and 2v2 via `RETIRED_SERVES.json` (`"Ripple": [1, 2]`, mask 6); Nexto `serveWeight = 0` (it is retired in every mode, so its pick was a dead slot; weight 0 makes the 15% real); `serveFrac 0.15`; `trainAgainstOldChance 0.22 / 0.85` (old versions exactly 22%).
* Serving at 3.75% of iterations each: GalactusV2, ChronosV2, Pulsar2, Ripple (trainer log confirms). A Ripple iteration plays Ripple in 3v3 arenas only; its 1v1 and 2v2 arenas play self that iteration.
* Per mode: **external 11.25% (1v1, 2v2) / 15% (3v3), old versions 22%, self-play 66.75% / 63%.** Before: 24 / 16 / 60.
* Test: `tests/test_opponent_mix.cpp` rewritten per mode, 7/7 pass.
* Read (about +1B steps, 55.30B -> ~56.3B): held-out probes are Fury and Megabyte in every mode, plus Ripple in 1v1 and 2v2 (no longer served there). Baselines above (Ripple random 62.4 / 55.4, kickoff 73.6 / 61.1 for 1v1 / 2v2). PASS if each pooled held-out value is within 2.0 points of baseline or higher. Ripple 3v3 is a CONTROL for continued serving. The other guards in the section above stand.
