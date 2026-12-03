# Per-mode bot retirement (user rule, 2026-12-02)

**Changed 2026-12-03 (user): retire at 80% (was 75%), return below 70% (was 65%).** The text below shows the original numbers. Why: Nexto is not mastered
from random starts (about 63 / 64 / 43% pooled 1B in 1v1 / 2v2 / 3v3) and retired arenas only switch to self-play. Nobody was retired under the old line.

Rule: a serving bot that holds a 75% win rate in a game mode for 1B steps stops serving training **in that mode only**; it stays loaded and in the
gauntlet (measurement only). It returns to training in that mode if its gauntlet win rate there falls below 65%.

Definitions (mine, to make the rule computable; say if you want them changed):
- Win rate = gauntlet wins / games (draws are not wins), pooled over the games, per bot and mode.
- "Holds for 1B": pooled over every gauntlet check in the last 1B steps (about 23 checks, about 2200 games), with at least 10 checks. A per-check rule would need a
  true win rate near 85%, because one 96-game check swings about +-4.4 points.
- "Dips below 65%": pooled over the last 8 checks (768 games, +-1.7 points).

Code: `ExternalBotSpec::retiredTeamSizeMask` (LearnerConfig.h); `fnArenaServable` in Learner.cpp skips retired team sizes, so those arenas play as self-play
on that bot's serve iterations, other modes are still served. `ExampleMain.cpp` reads `RETIRED_SERVES.json` (repo root, e.g. `{"Nexto":[1]}`) once at start.
Tools: `tools/gate_retire_bots.py [--apply]` (table + pending change), `tools/apply_retirement.sh` (stop, free cache, rebuild, start).
Effect on exposure: a bot's serve share stays 4% of iterations, but its retired modes play self-play, so total outside exposure falls slightly in those modes.
Status 2026-12-02: nobody qualifies (best: Nexto 1v1 69.0%). Code is staged in source, NOT yet built into the running binary (Windows free memory 1.3 GB, no build beside the trainer);
it takes effect at the next stop and rebuild (apply_anneal_stage.sh or apply_retirement.sh both rebuild). Revert: delete `RETIRED_SERVES.json` and restart.
