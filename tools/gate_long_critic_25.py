#!/usr/bin/env python3
# Rule for the next critic step (user-approved "Save and auto apply", 2026-11-30, docs/LESSONS_SIM.md P14.A7). Read only.
#   tools/gate_long_critic_25.py [AT_B]    # default 21.6; mixed result: score again at 22.1, 22.6, ...
# Ratings are judged loosely (user, 2026-11-30: they can be inflated): floors 35 under the original bars 1382 / 758 / 575.
# RAISE (long goal critic 19.4% -> 25%) only if every check passes; DROP = 1v1 fell clearly (change nothing, ask); otherwise HOLD.
import glob, json, os, sys
AT = float(sys.argv[1]) if len(sys.argv) > 1 else 21.6
REPO = '/home/nhafe/pulsar2'
C = os.environ.get('EXP_FOLDER', REPO + '/build/checkpoints_pulsar3')
S = 20.580752753                          # switch of the short goal critic to 20%
allG = [json.loads(l) for l in open(C + '/GAUNTLET_LOG.jsonl')]
G = [r for r in allG if S < r['total_timesteps'] / 1e9 <= AT]          # checks since the switch
PRE = [r for r in allG if r['total_timesteps'] / 1e9 <= S][-20:]        # 20 checks before it
H = []
for l in open(C + '/metrics.jsonl'):
    try: H.append(json.loads(l)['m'])
    except (ValueError, KeyError): pass
reached = max(r.get('Total Timesteps', 0) for r in H) / 1e9
W = [r for r in H if max(S, AT - 0.2) < r.get('Total Timesteps', 0) / 1e9 <= AT]   # the last 0.2B
four = ['Nexto', 'GalactusV2', 'ChronosV2', 'Dice']; everyone = four + ['Pulsar2']
def win(rows, bots, mode=None):
    w = g = 0
    for r in rows:
        for b in bots:
            v = r.get(b, {}); v = v.get(mode, {}) if mode else v
            w += v.get('wins', 0); g += v.get('games', 0)
    return 100 * w / g if g else float('nan')
def mean(rows, key):
    v = [r[key] for r in rows if key in r]
    return sum(v) / len(v) if v else float('nan')
acc = (mean(W, 'GoalCritic/Value-Outcome Corr') + mean(W, 'GoalCriticShort/Value-Outcome Corr')) / 2
crashes = 0
for p in glob.glob(REPO + '/run_logs/train-*.log'):
    if os.path.basename(p) >= 'train-20261130-073432.log':
        crashes += open(p, errors='replace').read().count('CRASH: exit')
checks = [
    ('Nexto 1v1 since switch', win(G, ['Nexto']), 55.0),
    ('four bots 1v1 since switch', win(G, four), 37.0),
    ('2v2 gauntlet (needs pre - 2)', win(G, everyone, '2v2'), win(PRE, everyone, '2v2') - 2),
    ('3v3 gauntlet (needs pre - 2)', win(G, everyone, '3v3'), win(PRE, everyone, '3v3') - 2),
    ('rating 1v1, last 0.2B', mean(W, 'Rating/1v1'), 1347),
    ('rating 2v2, last 0.2B', mean(W, 'Rating/2v2'), 723),
    ('rating 3v3, last 0.2B', mean(W, 'Rating/3v3'), 540),
    ('goal critic accuracy, last 0.2B', acc, 0.58),
]
for name, value, need in checks:
    print(f'{"PASS" if value >= need else "FAIL"}  {name:34s} {value:9.3f}  needs {need:.3f}')
print(f'{"PASS" if crashes == 0 else "FAIL"}  {"crashes since the switch":34s} {crashes:9d}  needs 0')
nexto16, r1 = win(G[-16:], ['Nexto']), mean(W, 'Rating/1v1')
drop = nexto16 < 50.6 or r1 < 1347
print(f'1v1 guard: Nexto last 16 {nexto16:.1f}% (drop if < 50.6) | 1v1 rating {r1:.0f} (drop if < 1347) | checks since switch {len(G)}')
mix = [r['GoalCriticShort/Main Scale'] for r in W if 'GoalCriticShort/Main Scale' in r]
mix_ok = bool(mix) and all(abs(v - 0.742) < 1e-3 for v in mix)
if reached < AT: print(f'DECISION not yet: metrics reach {reached:.3f}B, need {AT}B')
elif not mix_ok or len(G) < 15: print(f'DECISION HOLD (cannot judge: mix as expected {mix_ok}, checks {len(G)}); report it')
elif drop: print('DECISION DROP: 1v1 fell clearly - change nothing, ask the user about going back')
elif crashes == 0 and all(v >= n for _, v, n in checks): print('DECISION RAISE: run tools/apply_long_critic_25.sh')
else: print(f'DECISION HOLD: stay; score again at {AT + 0.5:.1f}B')
