# Megabyte opponent (2026-12-06, user-directed)

Source: github.com/SubparN0va/ByteBotpack at commit c13cf55 (MIT, SubparNova). Model: `rlbot-run/megabyte/{POLICY.lt,SHARED_HEAD.lt}` (unchanged, with LICENSE and NOTICE).

Port: `GigaLearnCPP/src/private/GigaLearnCPP/MegabyteOpponent.{h,cpp}`. Obs = ByteObs (233 floats: ball 9, prev action 8, 34 pads, mate/opponent counts, then 30 floats for self, 2 teammates, 3 opponents; the legacy pad-timer orientation `GetBoostPadTimers(!inv)` its policy trained with; teammate and opponent slots shuffled, seeded here). Actions = ByteAction (90 rows, its masks including the strict first-aerial boundary). Nets: shared head 1024x2, policy 1024,1024,512,512, ReLU + LayerNorm. Plays argmax (the full-strength profile samples nothing, has no scripted kickoff). Trained at 8 ticks, delay 7: served wrapped in DecimatedOpponent like Fury. Tests: `tests/test_megabyte_opponent.cpp` (load shapes 233/90, obs width in 1v1/3v3/4-a-side, masks). Not verified: a golden compare against the original binary (not built); behaviour was checked by the benchmark instead.

## Benchmark (same settings as 2026-11-30: 256 games per pairing, randomised kickoffs, native timing, 5 min cap; Seer left out of the new runs, its old games stay)
Fitted rating 1v1 / 2v2 / 3v3 / average: GalactusV2 1264/1248/1203/1238; ChronosV2 1236/1089/1033/1119; Pulsar2 1016/1072/1194/1094; **Megabyte 1019/1036/1074/1043**; Ripple 880/1012/1066/986; Fury 987/987/964/980; SeerV6 838/888/842/856; Nexto 759/667/623/683.
Megabyte is 4th of 8 by the average, ahead of Ripple, Fury, Seer and Nexto. Results: `research/results/bench_games_with_megabyte_20261206.jsonl`.

## Training
Registered in `BuildRewardsPulsar3`'s external list (serves and joins the gauntlet), seven serving bots at 4% each: serveFrac 0.24 -> 0.28, old versions 20% -> 16% of iterations (old chance 0.16/0.72), self-play stays 56%. Nexto is retired in all three modes (RETIRED_SERVES.json), so the serving shares among non-retired bots are larger than 4%. Takes effect at the next trainer start. Revert: delete the Megabyte block, serveFrac 0.24, old chance 0.20/0.76.
Tools updated: `tools/gate_retire_bots.py`, `tools/pulse.py`, `build/pause_scripts/wdl.py` list Megabyte.
