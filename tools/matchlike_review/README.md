# MatchLikeState viewer sign-off

A review page for the smart random starts (`GigaLearnCPP/RLGymCPP/src/RLGymCPP/StateSetters/MatchLikeState.h`,
design in `docs/SMART_RANDOM_STATE.md`). It plays 64 recorded resets in the RocketSimVisWeb 3D viewer with a
Pass/Fail/Change/Comments table. It needs no GPU, no trainer and no checkpoint.

## Run

From the repo root:

```bash
python3 tools/matchlike_review/serve.py
```

Then open http://127.0.0.1:8770/ (from Windows, the same URL works through WSL's localhost forwarding).
To open it from another device, use `--bind 0.0.0.0` and the machine's address.

## Using it

- **Mode** buttons pick 1v1 / 2v2 / 3v3. The table shows that mode's states.
- **POV pass**: the whole state set of a mode plays once per pass. Pass k follows the k-th attacking car,
  ordered carrier or passer, then escort, then receiver, then by distance to the ball. 1v1 has 1 pass,
  2v2 has 2, 3v3 has 3. **Defenders** switches the passes to the defending side.
- The **Camera** row lets you pick any car, or the overview, without changing the pass (a free choice is
  not counted as a watched POV).
- **Revisit**: click a state ID in the table, or use Prev / Next. Scrub with the slider or `[` `]`.
- **Skip states you have settled**: tick **Done** in a state's row, or press **Done, skip** (key `D`) while
  it plays. With "skip done states" ticked (the default), Prev, Next, auto-next and switching mode jump over
  done states. Clicking a done state's ID still plays it; untick Done or the skip box to bring it back.
- **POVs watched** fills itself: A1..A3 are attacking POVs, D1..D3 appear once you watch a defending POV.
- Verdicts and comments save automatically to `tools/matchlike_review/signoff.json` and
  `docs/MATCHLIKE_SIGNOFF.md` (a copy is also kept in the browser).

Keys: Space play/pause, R restart, N or Right next, P or Left previous, 0 overview, 1-6 car camera,
`[` `]` one frame.

Each state plays 4 s at 30 fps with no inputs: the cars coast, so this shows the reset itself and the
first few seconds of ball flight, not how the bot plays it.

## Regenerate the states

Only needed after `MatchLikeState.h` changes:

```bash
g++ -std=gnu++20 -O2 -DRG_ROCKETSIM_V3 -IGigaLearnCPP/src/public -IGigaLearnCPP/libsrc/json -IGigaLearnCPP/RLGymCPP/src -IGigaLearnCPP/RLGymCPP/thread_pool tools/matchlike_review/gen_review.cpp -o /tmp/gen_review build/libRLGymCPP.a build/libRocketSimV3.a GigaLearnCPP/RLGymCPP/RocketSimV3/target/release/librocketsim_ffi.a -lpthread -ldl
```

```bash
/tmp/gen_review
```

Run it from the repo root (it needs `build/collision_meshes`). It writes `tools/matchlike_review/out/review_data.json`.
Regenerating changes the states, so earlier verdicts may no longer match what you see.
