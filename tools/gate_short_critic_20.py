#!/usr/bin/env python3
# 20.0B decision for the short goal critic (user-approved 2026-11-29, docs/LESSONS_SIM.md P14.A5). Read only.
#   tools/gate_short_critic_20.py [AT_B]      # default 20.0; prints each check and one DECISION line
# RAISE (15% -> 20%) only if every check passes; DROP means 1v1 fell sharply (change nothing, report); otherwise HOLD.
import json, os, sys
AT = float(sys.argv[1]) if len(sys.argv) > 1 else 20.0
C = os.environ.get('EXP_FOLDER', '/home/nhafe/pulsar2/build/checkpoints_pulsar3')
G = [r for r in (json.loads(l) for l in open(C + '/GAUNTLET_LOG.jsonl')) if r['total_timesteps'] / 1e9 <= AT]
H = []
for l in open(C + '/metrics.jsonl'):
    try: H.append(json.loads(l)['m'])
    except (ValueError, KeyError): pass
reached = max(r.get('Total Timesteps', 0) for r in H) / 1e9
H = [r for r in H if r.get('Total Timesteps', 0) / 1e9 <= AT]
W = [r for r in H if r['Total Timesteps'] / 1e9 > AT - 0.2]   # the last 0.2B
def win(rows, bots):
    w = sum(r[b]['wins'] for r in rows for b in bots if b in r); g = sum(r[b]['games'] for r in rows for b in bots if b in r)
    return 100 * w / g if g else float('nan')
def mean(rows, key, scale=1):
    v = [r[key] * scale for r in rows if key in r]
    return sum(v) / len(v) if v else float('nan')
def last_mean(key, n):
    v = [r[key] for r in H if key in r][-n:]
    return sum(v) / len(v)
four = ['Nexto', 'GalactusV2', 'ChronosV2', 'Dice']
acc = (mean(W, 'GoalCritic/Value-Outcome Corr') + mean(W, 'GoalCriticShort/Value-Outcome Corr')) / 2
checks = [
    ('Nexto 1v1, last 40 checks', win(G[-40:], ['Nexto']), 50.0),
    ('four bots 1v1, last 6 checks', win(G[-6:], four), 33.7),
    ('rating 2v2, last 6 readings', last_mean('Rating/2v2', 6), 672),
    ('rating 3v3, last 6 readings', last_mean('Rating/3v3', 6), 560),
    ('boost, last 0.2B', mean(W, 'Player/Boost'), 24.0),
    ('aerial touch %, last 0.2B', mean(W, 'Player/Aerial Touch Ratio', 100), 0.10),
    ('goal critic accuracy, last 0.2B', acc, 0.63),
]
for name, value, need in checks:
    print(f'{"PASS" if value >= need else "FAIL"}  {name:34s} {value:9.3f}  needs {need}')
nexto16, r1 = win(G[-16:], ['Nexto']), mean(W, 'Rating/1v1')
drop = nexto16 < 41.0 or r1 < 1336
print(f'1v1 guard: Nexto last 16 {nexto16:.1f}% (drop if < 41) | 1v1 rating mean {r1:.0f} (drop if < 1336)')
mix_ok = all(abs(r['GoalCriticShort/Main Scale'] - 0.8065) < 1e-3 for r in W if 'GoalCriticShort/Main Scale' in r) and any('GoalCriticShort/Main Scale' in r for r in W)
n_checks = sum(1 for r in G if r['total_timesteps'] / 1e9 > AT - 0.2)
if reached < AT: print(f'DECISION not yet: metrics reach {reached:.3f}B, need {AT}B')
elif not mix_ok or n_checks < 3: print(f'DECISION HOLD (cannot judge: mix as expected {mix_ok}, gauntlet checks in window {n_checks}); report it')
elif drop: print('DECISION DROP: 1v1 fell sharply - change nothing and report')
elif all(v >= n for _, v, n in checks): print('DECISION RAISE: run tools/apply_short_critic_20.sh')
else: print('DECISION HOLD: stay at 15%')
