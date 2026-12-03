# Seeded random-start gauntlet (user-directed 2026-12-02)

A second gauntlet series beside the kickoff one. Same bots, same modes (1v1, 2v2, 3v3), same 96 games per bot per mode, but every game starts from a
SEEDED RANDOM layout instead of a kickoff. Separate on purpose: it has its own report keys, log and cadence, so the kickoff series and everything that reads it
(`tools/gate_anneal_stage.py`, `tools/gate_retire_bots.py`, `tools/pulse.py`, the best-gauntlet archive) is untouched.

- **Layout** (`RLGymCPP/StateSetters/SeededPairState.h`): ball anywhere on the field (z up to 900, up to 1800 uu/s); each car random position and heading, 75% on the
  ground (0-1400 uu/s along its heading), 25% in the air (z 300-1200, tilted, vertical speed +-300); boost 20-100. Corners rejected like RandomState.
- **Same every run and bot**: drawn from the setter's own engine seeded by `gauntlet.randomSeed` (20261203) and the pair index, not RocketSim's thread-local one.
- **Mirrored pairs**: arenas 2k and 2k+1 share one layout; the second is turned 180 degrees about the vertical axis with the teams swapped. The match loop puts us on blue in even arenas
  and orange in odd ones, so we see the identical situation from both sides; the side advantage cancels. 96 games = 48 layouts per bot per mode.
- **Rules**: goal ends a game; 20 s without a touch (the kickoff series uses 10) or 60 s total is a draw. Bots play argmax, as in the kickoff series.
- **Cadence**: every 200 iterations (`randomEveryIterations`, about 87M steps), about +9% wall clock. Set 0 to turn off.
- **Output**: Report keys `GauntletRandom/<Bot>/<mode> Win %` (also Draw/Loss), `GauntletRandom/Mean <mode> Win %`; log `build/checkpoints_pulsar3/GAUNTLET_RANDOM_LOG.jsonl`
  (same JSON shape as `GAUNTLET_LOG.jsonl`). The last-run iteration is persisted in RUNNING_STATS (`gauntlet_random_last_iter`).
- **Not wired to any gate yet.** Baseline first: collect a few reads, then decide whether anything (retirement, anneal guards) should use it.

Tests: `tests/test_seeded_pair_state.cpp` (determinism, pair symmetry, bounds). Takes effect at the next stop + rebuild + start.
Revert: `cfg.gauntlet.randomEveryIterations = 0` (ExampleMain), rebuild, restart.

**Update 2026-12-02 (user): 2v2 and 3v3 gauntlet games now last up to 120 s (was 60 s)** — `GauntletConfig::maxGameTimeTeam` (default 120, applies to both the kickoff and random series; 1v1 stays 60 s). Draw-by-time cases become real results, so 2v2/3v3 win/draw/loss rates shift from that restart on; compare across it with care (the anneal stage 2 baseline is from 60 s games). The no-touch draw rule (10 s kickoff / 20 s random) is unchanged.
