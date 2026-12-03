#!/usr/bin/env python3
# Gate for P14.A16 (boost curve sqrt@2.0 -> linear@1.5) that decides whether the main-critic anneal may start (user-approved 2026-12-02:
# "start it automatically after pending 2 is successful"). Read only.
#   tools/gate_boost_curve.py RESTART_B        # RESTART_B = step in billions of the restart that applied the new curve, e.g. 25.2
# Baseline = rows and gauntlet checks in (24.904B, RESTART]; after = (RESTART, RESTART + 0.3B]. Prediction and guards: docs/LESSONS_SIM.md P14.A16.
# DECISION SUCCESS (start anneal stage 1) | HARM (change nothing, ask) | NEUTRAL (guards fine, dodge pull not reduced: ask) | NOT YET.
import glob, json, os, sys
REPO = '/home/nhafe/pulsar2'
C = os.environ.get('EXP_FOLDER', REPO + '/build/checkpoints_pulsar3')
R = float(sys.argv[1]); BASE0 = 24.904; END = R + 0.3
H, G = [], [json.loads(l) for l in open(C + '/GAUNTLET_LOG.jsonl')]
for l in open(C + '/metrics.jsonl'):
    try: H.append(json.loads(l))
    except ValueError: pass
b = lambda lo, hi: [r['m'] for r in H if lo < r['ts'] / 1e9 <= hi]
base, post = b(BASE0, R), b(R, END)
gb = [r for r in G if BASE0 < r['total_timesteps'] / 1e9 <= R]; gp = [r for r in G if R < r['total_timesteps'] / 1e9 <= END]
four = ['Nexto', 'GalactusV2', 'ChronosV2', 'Dice']; everyone = four + ['Pulsar2']
def mean(rows, key):
    v = [r[key] for r in rows if key in r]; return sum(v) / len(v) if v else float('nan')
def win(rows, bots, mode=None):
    w = g = 0
    for r in rows:
        for x in bots:
            v = r.get(x, {}); v = v.get(mode, {}) if mode else v
            w += v.get('wins', 0); g += v.get('games', 0)
    return 100 * w / g if g else float('nan')
def ratio(rows):
    out = []
    for mode in ('1v1', '2v2', '3v3'):
        lo, hi = mean(rows, f'Player {mode}/Dodge Rate Boost Under 10'), mean(rows, f'Player {mode}/Dodge Rate Boost Over 50')
        if hi == hi and hi > 0: out.append(lo / hi)
    return sum(out) / len(out) if out else float('nan')
reached = max((r['ts'] for r in H), default=0) / 1e9
crashes = open(os.path.realpath(REPO + '/run_logs/latest.log'), errors='replace').read().count('CRASH: exit')
rb, rp = ratio(base), ratio(post)
d3b, d3p = mean(base, 'Player 3v3/Dodge Rate') * 1800, mean(post, 'Player 3v3/Dodge Rate') * 1800
print(f'window: baseline {len(base)} rows / {len(gb)} checks, after {len(post)} rows / {len(gp)} checks, reached {reached:.3f}B')
print(f'dodge low/high ratio: before {rb:.2f} -> after {rp:.2f} (success needs <= 1.5); 3v3 dodges per minute {d3b:.1f} -> {d3p:.1f}')
guards = [
    ('Nexto 1v1 last 8 >= 54', win(gp[-8:], ['Nexto']), 54.0),
    ('five-bot 1v1 >= before - 2', win(gp, everyone), win(gb, everyone) - 2),
    ('five-bot 2v2 >= before - 2', win(gp, everyone, '2v2'), win(gb, everyone, '2v2') - 2),
    ('five-bot 3v3 >= before - 2', win(gp, everyone, '3v3'), win(gb, everyone, '3v3') - 2),
    ('average boost >= before - 3', mean(post, 'Player/Boost'), mean(base, 'Player/Boost') - 3),
    ('speed to ball >= before - 15', mean(post, 'Player/Speed Towards Ball'), mean(base, 'Player/Speed Towards Ball') - 15),
]
ok = True
for name, v, need in guards:
    p = v >= need; ok &= p
    print(f'{"PASS" if p else "FAIL"}  {name:32s} {v:9.2f}  needs {need:.2f}')
ok &= crashes == 0
print(f'{"PASS" if crashes == 0 else "FAIL"}  crashes in the live log {crashes}')
if reached < END or len(post) < 45 or len(gp) < 4: print(f'DECISION NOT YET: reached {reached:.3f}B, need {END:.3f}B with 45 rows and 4 checks')
elif not ok: print('DECISION HARM: a guard failed - change nothing, ask the user (revert candidate: sqrt@2.0)')
elif rp <= 1.5: print('DECISION SUCCESS: run tools/apply_anneal_stage.sh 1')
else: print('DECISION NEUTRAL: guards fine but the low-boost dodge pull did not fall to 1.5 or below - do not start the anneal, ask the user')
