#!/usr/bin/env python3
# Per-mode bot retirement (user rule 2026-12-02, docs/BOT_RETIREMENT.md). Read-only unless --apply.
#   tools/gate_retire_bots.py            # print the table and any pending change
#   tools/gate_retire_bots.py --apply    # write RETIRED_SERVES.json (the trainer reads it at its next start)
# RETIRE a bot in a mode when its pooled gauntlet win rate there over the last 1B steps is >= 80% (needs >= 10 checks in the window).
# RE-ENTER it when its pooled win rate over the last 8 gauntlet checks (768 games) is < 70%. Win rate = wins / games (draws are not wins).
# 2026-12-07 (user): retiring ALSO needs >= 65% pooled in the random-start gauntlet over the same last 1B steps (>= 5 random checks).
#   A bot only comes up for retirement once a single kickoff check has gone over 80% for the first time.
# 2026-12-07 (user) "DEAD TO US": >= 95% pooled in BOTH the kickoff and the random-start gauntlet over the last 1B steps -> DEAD_BOTS.json.
#   The trainer then never serves that mode and checks it only once per 1B steps (rows tagged "dead_checks"); REVIVE if the latest check < 85%.
import json, os, sys
REPO = '/home/nhafe/pulsar2'
C = os.environ.get('EXP_FOLDER', REPO + '/build/checkpoints_pulsar3')
F = REPO + '/RETIRED_SERVES.json'
FD = REPO + '/DEAD_BOTS.json'
RETIRE, REENTER, MIN_CHECKS = 80.0, 70.0, 10
RANDOM_MIN, MIN_RANDOM_CHECKS = 65.0, 5
DEAD, DEAD_REVERT = 95.0, 85.0
try: dead = json.load(open(FD))
except (OSError, ValueError): dead = {}
newdead = {b: list(v) for b, v in dead.items()}
BOTS = ['Nexto', 'GalactusV2', 'ChronosV2', 'Dice', 'Pulsar2', 'Ripple', 'Fury', 'Megabyte']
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
try: R = [json.loads(l) for l in open(C + '/GAUNTLET_RANDOM_LOG.jsonl')]
except OSError: R = []
rwin = [r for r in R if r['total_timesteps'] / 1e9 > now - 1.0]
def best_check(rows, bot, mode):
    best = float('nan')
    for r in rows:
        p, g = pooled([r], bot, mode)
        if g and not (p <= best): best = p
    return best
new = {b: list(v) for b, v in cur.items()}
print(f'gauntlet at {now:.3f}B; window = last 1B ({len(win)} kickoff / {len(rwin)} random checks); re-entry = last 8 checks')
print(f'{"bot":11} {"mode":4} {"1B pooled":>10} {"random 1B":>10} {"best chk":>9} {"last 8":>8}  state')
for b in BOTS:
    for m, n in MODES.items():
        rows = [r for r in win if b in r and (m == '1v1' or m in r[b])]
        p1, g1 = pooled(rows, b, m)
        rrows = [r for r in rwin if b in r and (m == '1v1' or m in r[b])]
        pr, gr = pooled(rrows, b, m)
        allrows = [r for r in G if b in r and (m == '1v1' or m in r[b])]
        best = best_check(allrows, b, m)
        last8 = allrows[-8:]
        p8, g8 = pooled(last8, b, m)
        retired = n in cur.get(b, [])
        note = 'retired' if retired else 'training'
        if n in dead.get(b, []):
            # Dead modes are checked once per 1B steps (rows tagged "dead_checks"). Revert to plain retired if the latest such check in
            # EITHER gauntlet is below 85% (user, 2026-12-07). Normal re-entry (< 70%) then applies again.
            tag = f'{b}/{m}'
            lk = [r for r in G if tag in r.get('dead_checks', [])][-1:]
            lr = [r for r in R if tag in r.get('dead_checks', [])][-1:]
            pk = pooled(lk, b, m)[0] if lk else float('nan'); prr = pooled(lr, b, m)[0] if lr else float('nan')
            if (lk and pk < DEAD_REVERT) or (lr and prr < DEAD_REVERT):
                newdead[b].remove(n)
                print(f'{b:11} {m:4} {pk:10.1f} {prr:10.1f} {"":>9} {"":>8}  -> REVIVE (dead check < {DEAD_REVERT:.0f}%)')
            else:
                print(f'{b:11} {m:4} {pk:10.1f} {prr:10.1f} {"":>9} {"":>8}  DEAD (latest dead checks; nan = none yet)')
            continue
        if len(rows) >= MIN_CHECKS and p1 >= DEAD and len(rrows) >= MIN_RANDOM_CHECKS and pr >= DEAD:
            newdead.setdefault(b, []).append(n)
            if not retired: new.setdefault(b, []).append(n)
            print(f'{b:11} {m:4} {p1:10.1f} {pr:10.1f} {best:9.1f} {p8:8.1f}  -> DEAD TO US'); continue
        if not retired and len(rows) >= MIN_CHECKS and p1 >= RETIRE and len(rrows) >= MIN_RANDOM_CHECKS and pr >= RANDOM_MIN:
            note = '-> RETIRE'; new.setdefault(b, []).append(n)
        elif retired and g8 and p8 < REENTER:
            note = '-> RE-ENTER'; new[b].remove(n)
        elif not retired and best > RETIRE:
            note = 'WATCH (a kickoff check > 80%)'
        if g1 or retired: print(f'{b:11} {m:4} {p1:10.1f} {pr:10.1f} {best:9.1f} {p8:8.1f}  {note}')
newdead = {b: sorted(set(v)) for b, v in newdead.items() if v}
if newdead != {b: sorted(v) for b, v in dead.items() if v}:
    print('DEAD CHANGE:', json.dumps(newdead))
    if '--apply' in sys.argv:
        json.dump(newdead, open(FD, 'w')); print('wrote', FD, '(restart the trainer to apply)')
new = {b: sorted(set(v)) for b, v in new.items() if v}
if new != {b: sorted(v) for b, v in cur.items() if v}:
    print('CHANGE:', json.dumps(new))
    if '--apply' in sys.argv:
        json.dump(new, open(F, 'w')); print('wrote', F, '(restart the trainer to apply)')
else:
    print('no change')
