#!/usr/bin/env python3
# Scores the comparison run (docs/EXPERIMENT_LONG_CRITIC_CONTROL.md). Read only.
#   tools/score_control_long25.py [H1 H2 H3]   # the 25% bot's share of head-to-head goals in 1v1, 2v2 and 3v3, in %
import json, os, sys
B = os.environ.get('BUILD', '/home/nhafe/pulsar2/build')
E = int(open(os.environ.get('H', B + '/h2h_long25') + '/END').read()) / 1e9
ARMS = {'25% mix': os.environ.get('ARM', B + '/checkpoints_pulsar3_arm_long25'), 'control': os.environ.get('LIVE', B + '/checkpoints_pulsar3')}
four = ['Nexto', 'GalactusV2', 'ChronosV2', 'Dice']; everyone = four + ['Pulsar2']
res = {}
for name, folder in ARMS.items():
    G = [json.loads(l) for l in open(folder + '/GAUNTLET_LOG.jsonl')]
    W = [r for r in G if E - 0.3 < r['total_timesteps'] / 1e9 <= E + 0.001]
    def win(bots, mode=None):
        w = g = 0
        for r in W:
            for b in bots:
                v = r.get(b, {}); v = v.get(mode, {}) if mode else v
                w += v.get('wins', 0); g += v.get('games', 0)
        return 100 * w / g if g else float('nan')
    m = {'1v1': win(everyone), '2v2': win(everyone, '2v2'), '3v3': win(everyone, '3v3'), 'Nexto 1v1': win(['Nexto'])}
    m['all-mode'] = (m['1v1'] + m['2v2'] + m['3v3']) / 3
    H = []
    for l in open(folder + '/metrics.jsonl'):
        try: H.append(json.loads(l)['m'])
        except (ValueError, KeyError): pass
    for k in ('Rating/1v1', 'Rating/2v2', 'Rating/3v3'):
        v = [r[k] for r in H if k in r and E - 0.3 < r['Total Timesteps'] / 1e9 <= E]
        m[k] = sum(v) / len(v) if v else float('nan')
    res[name] = (m, len(W), max(r['total_timesteps'] for r in G) / 1e9)
print(f'window ({E - 0.3:.3f}, {E:.3f}]; checks / log reaches:', {k: (v[1], round(v[2], 3)) for k, v in res.items()})
for k in res['25% mix'][0]:
    a, b = res['25% mix'][0][k], res['control'][0][k]
    print(f'{k:12s} 25% {a:9.3f}  control {b:9.3f}  difference {a - b:+8.3f}')
if any(n < 5 or reach < E - 0.05 for _, n, reach in res.values()): print('VERDICT not yet: too few gauntlet checks'); sys.exit(0)
d = res['25% mix'][0]['all-mode'] - res['control'][0]['all-mode']
if len(sys.argv) != 4: print(f'VERDICT needs the three head-to-head shares (gauntlet all-mode difference {d:+.2f})'); sys.exit(0)
# amendment of 2026-11-30 (user), set before any control result: pick the better arm
shares = [float(x) for x in sys.argv[1:4]]; h = sum(shares) / 3
c1 = 1 if h >= 51 else -1 if h <= 49 else 0
c3 = 1 if d >= 1.5 else -1 if d <= -1.5 else 0
name = {1: '25% mix', -1: 'control'}
if {c1, c3} == {1, -1}: v = 'DISAGREE: the user decides'
elif c1: v = f'PICK {name[c1]} (head to head)'
elif c3: v = f'PICK {name[c3]} (head to head close, gauntlet decides)'
else: v = f'PICK {name[1 if h > 50 else -1]} (both within noise; higher head to head)'
print(f'VERDICT {v} | head to head mean {h:.2f}% ({" / ".join(f"{x:.2f}" for x in shares)}) | gauntlet all-mode {d:+.2f}')
