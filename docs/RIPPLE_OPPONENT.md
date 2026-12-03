# Ripple v1.1 as an external opponent

Ripple is by Rolv (https://github.com/Rolv-Arild/Ripple-RLBot, commit 7ca4273a891ab1d04d001b48cb86f1bc8914aa85), licensed
CC BY-NC-SA 4.0: non-commercial, credit Rolv, share adaptations under the same licence. This port adapts its code. Keep
`rlbot-run/ripple/{LICENSE,NOTICE}` beside the model; the model file is not committed.

## Pieces
- `RippleOpponent.{h,cpp}`: observation, 276-row action table, six-decision action queue (about 200 ms built-in reaction time).
- `RawControls.h` + `ExternalOpponent::rawActions`: a bot can drive cars with raw controls (serve path, gauntlet, exploiter eval).
- `ExternalBotKind::RIPPLE`: path = the `.pt`; the run must use tickSkip 4; never wrapped in DecimatedOpponent.
- `tools/convert_ripple.py <ripple-v1.1.onnx> <out.pt>` (needs torch, onnx, onnxruntime).
- `tools/ripple_parity.py <Ripple-RLBot checkout> <out.json>` (needs rlbot 2 beta, rlgym-compat, RocketSim 2.2.1), then
  `GGL_RIPPLE_PARITY=<out.json> GGL_TEST_FILTER=Ripple_port GigaLearnTests`.
- Match test: `GGL_RIPPLE_MODEL=... GGL_RIPPLE_PULSAR3=... GGL_RIPPLE_NEXTO=... GGL_RIPPLE_MODES=123 GGL_TEST_FILTER=Ripple_plays`.

Not ported: the adaptive bandit between four selection modes. Argmax, except sampled kickoffs (as the original by default).
Original quirks kept: the handbrake feature always reads 1 after the first update; flip direction is not mirrored.

## Checks (2026-11-30)
- Model rebuilt from ONNX: same top action on 1600/1600 random rows, max logit difference 1.6e-4.
- Observation parity, 9600 steps against the original Python: main 4e-7, others 1e-6, boosts 2e-6, actions and applied controls
  identical. Predicted ball positions (different RocketSim version): median 1 uu, p90 6, p99 98, max 3434.
- 96 games per pairing (CPU, argmax, 120 s cap), Ripple wins / draws / losses; Pulsar3 = 22.535B; Nexto at latency 4:

| | vs itself | vs Pulsar3 | vs Nexto |
|---|---|---|---|
| 1v1 | 52 / 0 / 44 | 53 / 0 / 43 | 64 / 0 / 32 |
| 2v2 | 46 / 6 / 44 | 75 / 0 / 21 | 79 / 0 / 17 |
| 3v3 | 42 / 10 / 44 | 81 / 0 / 15 | 76 / 3 / 17 |

## Added to Pulsar3's opponent mix (user, 2026-11-30: "gauntlet and training", after the long-critic comparison)
`ConfigurePulsar3` loads `../rlbot-run/ripple/ripple-v1.1.pt`; serving: Nexto, GalactusV2, ChronosV2, Pulsar2, Ripple share the 0.20
(4% each); the gauntlet plays it too. CPU smoke on a checkpoint copy (12 iterations): loaded, served one training iteration (the bot
did 79% of the touches, so its raw controls drove the cars), played the gauntlet in 1v1 / 2v2 / 3v3, no failure from it. GPU speed
not measured.

**Switch steps** (only after the comparison is scored and the user has chosen the lineage):
1. `git apply patches/ripple-opponent-20261130.patch`; copy `ripple-v1.1.pt` into `rlbot-run/ripple/`.
2. Build and test in `build-uneven` (full suite), back up `build/` binaries and `ExampleMain.cpp`, build `build/`, restart.
3. Check the log: RippleOpponent loaded, gauntlet has 6 bots, `Ripple/Serve Iters` rises; note speed and GPU memory.
4. Add Ripple to `tools/pulse.py`. Note: "Gauntlet/Mean Win %" and the bestgauntlet archive now include Ripple, so they are not
   comparable with values from before the switch. Revert: delete the block in `ConfigurePulsar3`, rebuild, restart.
