#!/usr/bin/env python3
# Per-mode bot retirement (user rule 2026-12-02, docs/BOT_RETIREMENT.md). Read-only unless --apply.
#   tools/gate_retire_bots.py            # print the table and any pending change
#   tools/gate_retire_bots.py --apply    # write RETIRED_SERVES.json (the trainer reads it at its next start)
# RETIRE a bot in a mode when its pooled gauntlet win rate there over the last 1B steps is >= 80% (needs >= 10 checks in the window).
# RE-ENTER it when its pooled win rate over the last 8 gauntlet checks (768 games) is < 70%. Win rate = wins / games (draws are not wins).
import json, os, sys
REPO = '/home/nhafe/pulsar2'
C = os.environ.get('EXP_FOLDER', REPO + '/build/checkpoints_pulsar3')
F = REPO + '/RETIRED_SERVES.json'
RETIRE, REENTER, MIN_CHECKS = 80.0, 70.0, 10
BOTS = ['Nexto', 'GalactusV2', 'ChronosV2', 'Dice', 'Pulsar2', 'Ripple', 'Fury']
MODES = {'1v1': 1, '2v2': 2, '3v3': 3}
G = [json.loads(l) for l in open(C + '/GAUNTLET_LOG.jsonl')]
now = G[-1]['total_timesteps'] / 1e9
try: cur = json.load(open(F))
except (OSError, ValueError): cur = {}
def pooled(rows, bot, mode):
    w = g = 0
    for r in rows:
        v = r.get(bot, {}); v = v if mode == '1v1' else v.get(mode, {})
        w += v.get('wins', 0); g += v.get('games', 0)
    return (100 * w / g if g else float('nan')), g
win = [r for r in G if r['total_timesteps'] / 1e9 > now - 1.0]
new = {b: list(v) for b, v in cur.items()}
print(f'gauntlet at {now:.3f}B; window = last 1B ({len(win)} checks); re-entry = last 8 checks')
print(f'{"bot":11} {"mode":4} {"1B pooled":>10} {"last 8":>8}  state')
for b in BOTS:
    for m, n in MODES.items():
        rows = [r for r in win if b in r and (m == '1v1' or m in r[b])]
        p1, g1 = pooled(rows, b, m)
        last8 = [r for r in G if b in r and (m == '1v1' or m in r[b])][-8:]
        p8, g8 = pooled(last8, b, m)
        retired = n in cur.get(b, [])
        note = 'retired' if retired else 'training'
        if not retired and len(rows) >= MIN_CHECKS and p1 >= RETIRE:
            note = '-> RETIRE'; new.setdefault(b, []).append(n)
        elif retired and g8 and p8 < REENTER:
            note = '-> RE-ENTER'; new[b].remove(n)
        if g1 or retired: print(f'{b:11} {m:4} {p1:10.1f} {p8:8.1f}  {note}')
new = {b: sorted(v) for b, v in new.items() if v}
if new != {b: sorted(v) for b, v in cur.items() if v}:
    print('CHANGE:', json.dumps(new))
    if '--apply' in sys.argv:
        json.dump(new, open(F, 'w')); print('wrote', F, '(restart the trainer to apply)')
else:
    print('no change')
