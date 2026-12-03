#!/usr/bin/env python3
# Read of the serve tilt toward the three hardest bots (docs/BOT_SERVE_TILT.md). Read only.
#   tools/gate_bot_tilt.py START_B [AT_B]     # AT defaults to START + 1
# Pooled gauntlet win rate (wins / games) over the 1B up to START (baseline) and up to AT (window).
import json, os, sys
C = os.environ.get('EXP_FOLDER', '/home/nhafe/pulsar2/build/checkpoints_pulsar3')
START = float(sys.argv[1]); AT = float(sys.argv[2]) if len(sys.argv) > 2 else START + 1.0
G = [json.loads(l) for l in open(C + '/GAUNTLET_LOG.jsonl')]
HARD, OTHER, MODES = ['GalactusV2', 'ChronosV2', 'Pulsar2'], ['Nexto', 'Ripple', 'Fury'], ['1v1', '2v2', '3v3']
def rate(lo, hi, bots, mode):
    w = g = 0
    for r in G:
        if lo < r['total_timesteps'] / 1e9 <= hi:
            for b in bots:
                v = r.get(b, {}); v = v if mode == '1v1' else v.get(mode, {})
                w += v.get('wins', 0); g += v.get('games', 0)
    return 100 * w / g if g else float('nan')
base, win = (START - 1.0, START), (max(START, AT - 1.0), AT)
up = 0
for m in MODES:
    a, b = rate(*base, HARD, m), rate(*win, HARD, m); up += b > a
    print(f'hard three {m}: {a:5.1f} -> {b:5.1f}')
ok = True
for bot in OTHER:
    for m in MODES:
        a, b = rate(*base, [bot], m), rate(*win, [bot], m); p = b >= a - 3.0; ok &= p
        print(f'{"PASS" if p else "FAIL"}  guard {bot:6s} {m}: {a:5.1f} -> {b:5.1f} (>= {a - 3:.1f})')
reached = G[-1]['total_timesteps'] / 1e9
if reached < AT - 0.06: print(f'READ NOT YET: reached {reached:.3f}B, need {AT:.3f}B')
elif not ok: print('GUARD FAIL: tell the user; revert = equal weights')
else: print(f'{"SUCCESS" if up >= 2 else "NEUTRAL"}: hard-three win rate up in {up} of 3 modes, guard held')
