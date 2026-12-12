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

## Before it is switched on (pre-registration to fill in with the user)
- Share (proposal 3-5% of arenas per mode), which modes, which bank, and which bots are CONTROLS (never drilled against and not in the bank).
- Success, judged only on natural-start gauntlet games: targeted bots' kickoff + random-start share change minus the controls' change over the 1B
  window (about 20 kickoff + 10 random checks of 96 games per bot and mode: SE about 1.1 / 1.6 points). Hit = at least +2 points net. Held-out states:
  replay concede rate on `held_*.txt` should fall too (not memorisation).
- Guards: NOT RETIRED floors, ball touch >= 90% of base, no change to terminal conditions or episode length, Rating watch.
- Revert: delete/empty the bank file or set `kDrillBankShare` to 0 and rebuild; no restart-only state.
- Confidence about 40% per cycle (guess).

## Not built
Pulsar2/3v3 recording, x-mirroring (left-right), a read script, the cycle driver script.
