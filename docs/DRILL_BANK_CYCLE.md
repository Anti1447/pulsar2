# Drill bank cycle (2026-12-12; NOT enabled)

User idea (2026-12-12): every ~1B steps, evaluate vs the external bots and old versions, mine the weaknesses, build a bank of fuzzed drill states
(rewind states before conceded goals), apply it for the next 1B steps, repeat. The composition-critic constraints C1/C2 were for that paper's test
only; they do not bind main training. The measured lessons still do (9uz761ua: an adaptive proposer/drill enabled without evidence cost 10x;
critic aliasing at episode boundaries; the clipping ratchet).

## Design
- **Static, hand-swapped.** The trainer never writes the bank and nothing it measures feeds it live. The file is swapped between cycles.
- **One lever:** the slice weight `kDrillBankShare` (ExampleMain, 0 = off, bit-for-bit the old mix) takes its share FROM `RandomState`. The bank file
  `drill_bank/bank_<N>v<N>.txt` is re-read when its mtime changes (checked every 30 s), so a cycle swap needs no restart. Missing or empty file ->
  the slice falls back to `RandomState` (the donor), so the revert is: delete/empty the file, or weight 0.
- **Fuzz** (FuzzedKickoffState idea) at scale 1 every use, plus a random 50% mirror (the other team defends): ball/car xy +-40 uu, z +-20 uu (ball and
  airborne cars), velocity +-50 uu/s, angular velocity +-0.2 rad/s, orientation about 1.7 deg (grounded cars only yaw), boost +-4. Scale 1 was chosen
  offline because it moves the replay concede rate 5-9 points while 2 and 3 move it 10-20 (`bank_analyze.py`).
- **Recorded ->** `tools/concede_study/concede.cpp ... bank.txt` (full state 2/3/4 s before each conceded goal, argmax, our checkpoint vs the bot)
  **-> validated ->** `bank_replay.cpp` (restores each state, same `BankIO` code the trainer uses, 4 replays at fuzz 0/1 plus 2/3)
  **-> filtered ->** `bank_build.py` (contested states only: conceded in some but not all replays; at least 3 s of rewind; split build/held-out by game id).

## Cycle 0 data (v1.0.37, 56.940B)
Galactus and Chronos, 1v1 (400 games each) and 2v2 (300 each): 2,471 recorded states; contested at 3-4 s and kept: build half 1v1 282 / 2v2 207
states (held-out 286 / 211). 3 s and 4 s only: at 2 s before the goal 80-88% (1v1) of replays concede again even unfuzzed, there is nothing to learn.
Files: `research/data/drill_bank_20261212/` (untracked). Not recorded yet: Pulsar2 3v3, any 3v3.

## PRE-REGISTRATION, cycle 0 (written 2026-12-12 BEFORE any data from the drill). SIGNED by the user 2026-12-12 as written (share 4%, targeted Galactus/Chronos, controls Fury/Megabyte/Dice, thresholds below). FROZEN: any change needs a dated amendment line here, never an edit. Switch-on still needs the user's separate go.

**Question.** Does applying a static, fuzzed bank of states mined from goals Galactus and Chronos scored against v1.0.37 make the bot better against
those bots on natural starts, compared with bots it was not drilled against?

**Setup (proposal, user to confirm or change).**
- Bank: `research/data/drill_bank_20261212/bank_1v1.txt` (282 states) and `bank_2v2.txt` (207), build half only, contested, 3-4 s before the goal,
  fuzz scale 1, 50% mirror. Copied to `drill_bank/` in the trainer's working directory. 3v3 has no bank, so the slice stays at weight 0 there.
- Share: `kDrillBankShare = 0.04` of resets in 1v1 and 2v2 arenas, taken from `RandomState` (1v1 Random 0.1375 -> 0.0975; 2v2 likewise; both stay far above 0).
  4% of 1B steps is about 40M steps in drill states.
- Window: 1B steps from the switch-on step S (about 5.5 hours at the current rate). Pre-window: the 1B steps before S (gauntlet rows, no new data needed).
- Start only after (a) the bump +1B read (about 57.69B) has been taken and any bump weight step is settled, (b) nothing else changes in the window:
  **one lever at a time**; (c) the user gives the go. Switching on needs a rebuild and a trainer stop/start, which the user confirms.
- TARGETED bots: GalactusV2 and ChronosV2, in 1v1 and 2v2. CONTROL bots (never in the bank, not in the training mix): Fury, Megabyte, Dice, 1v1 and 2v2.
  3v3 and Nexto, Ripple, Pulsar2 are reported but are in neither group (Pulsar2 and Ripple are training opponents).

**Pre-window baselines (gauntlet, 56.2-57.22B: 21 kickoff checks = 2,016 games and 10 random-start checks = 960 games per bot and mode; share = wins + half draws).**

| bot, mode | kickoff | random start |
|---|---|---|
| Galactus 1v1 / 2v2 | 39.8 / 30.8 | 29.2 / 33.0 |
| Chronos 1v1 / 2v2 | 34.9 / 53.2 | 37.0 / 54.3 |
| Fury 1v1 / 2v2 | 74.6 / 68.7 | 53.3 / 63.5 |
| Megabyte 1v1 / 2v2 | 65.4 / 63.3 | 58.4 / 54.9 |
| Dice 1v1 / 2v2 | 59.1 / 67.7 | 49.2 / 65.9 |

**Primary measure.** `D = (mean change of the targeted cells) - (mean change of the control cells)`, change = window share minus pre-window share, each cell
pooled over games, kickoff and random start weighted 2:1 (their check counts). Read at +250M, +500M and +1B; **only the +1B value decides.**
Binomial noise on D is about 0.8 points (targeted 0.64, controls 0.53); run-to-run drift beyond binomial is unknown, so the thresholds below sit well above it.
- **HIT:** D >= +2.0 AND the held-out check passes AND no guard breaks.
- **NULL:** D < +1.0. No benefit: the slice is removed at the window end (weight 0, bank file kept for the record).
- **INCONCLUSIVE:** +1.0 <= D < +2.0. Keep it ONE more window with a bank refreshed from the current checkpoint, then decide on the two-window D.
- **HARM:** D <= -2.0 or any guard below. Report at once and ask; never revert alone.

**Held-out check (not memorisation).** At the window end, replay `held_*.txt` (the half of the states the trainer never saw) with `bank_replay` at fuzz scale 1,
defender role, with the end-of-window checkpoint and the start checkpoint (v1.0.37). Pass = the end checkpoint's concede rate on held-out states is lower by
at least 5 points, and no more than half of its gain on the build half is missing (a gain on build states only = memorisation, reported as a fail).

**Guards (any one breaking = HARM, read at each read point).**
1. NOT RETIRED floors: random 43.2 / 44.7 / 40.7, kickoff 51.8 / 47.1 / 46.6 (3v3 included, since it shares the net).
2. Control cells: mean change no worse than -2.0 (collateral damage), and no single control cell worse than -5.0.
3. Ball touch ratio >= 90% of base in every mode, and the 1v1 demo rate not below 70% of its pre-window value.
4. Kickoff first-touch share not down by more than 3 points; the farm-watch alarms (proximity share, parked-far, hover).
5. No change to terminal conditions or episode length: mean game seconds and the share of NoTouch/timeout endings within 10% of the pre-window.
6. The drill slice itself: its own goals-against rate (the "Slice DrillBank" panels the trainer already publishes) should FALL over the window. If it is flat the
   slice is inert (a wrong file path or a dead fallback) and the read is void, not a null.

**Secondary (reported, never decisive).** Attacker side: replay of the bank with us holding the attackers (`role=attack`; v1.0.37 scores 34-40% in 1v1 and
21-28% in 2v2 from these states) at the window end. Offline head-to-head of the end checkpoint against the start checkpoint (argmax, `head2head`).
Per-bot cells, 3v3, Nexto, Ripple, Pulsar2, goals per minute (reads nan).

**Revert path.** Delete or empty `drill_bank/bank_*.txt` (hot-reloaded within 30 s, every reset falls back to RandomState, the donor) or set
`kDrillBankShare` to 0 and rebuild. No state survives a revert.

**Status line (2026-12-12, not an amendment of the criteria).** `tools/bank_read.py S_B [END_B]` is written and implements the criteria above. Dry run on the
pre-drill data (S = 56.7B, no drill): D = -0.28 (binomial SE 0.96), all guards 1-5 ok, guard 6 correctly VOID (no DrillBank panel yet). Guard 6 reads the
`Slice DrillBank/<mode> Goals per Min` panel, which counts goals by BOTH sides, so it only proves the slice is live; whether that panel key appears is
unverified until the first live run. Still to do before switch-on: the user's go, the bump +1B read settled, a rebuild and a trainer stop/start the user
confirms. Confidence that cycle 0 reaches HIT: about 40% (a guess).

## Not built
Pulsar2/3v3 recording, x-mirroring (left-right), a read script, the cycle driver script.
