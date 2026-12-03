#!/usr/bin/env python3
# Read of one stage of the main-critic anneal (docs/GCO_CRITIC_ANNEAL_PLAN.md). Read only.
#   tools/gate_anneal_stage.py STAGE START_B AT_B     # e.g. 1 25.50 26.50
# Baseline = rows/checks in (START - 0.5B, START]; window = the last 1B up to AT. Prints PASS/FAIL per guard and READ PASS or READ FAIL.
import json, os, sys
REPO = '/home/nhafe/pulsar2'
C = os.environ.get('EXP_FOLDER', REPO + '/build/checkpoints_pulsar3')
STAGE, START, AT = int(sys.argv[1]), float(sys.argv[2]), float(sys.argv[3])
H, G = [], [json.loads(l) for l in open(C + '/GAUNTLET_LOG.jsonl')]
for l in open(C + '/metrics.jsonl'):
    try: H.append(json.loads(l))
    except ValueError: pass
b = lambda lo, hi: [r['m'] for r in H if lo < r['ts'] / 1e9 <= hi]
base, win_rows = b(START - 0.5, START), b(max(START, AT - 1.0), AT)
gb = [r for r in G if START - 0.5 < r['total_timesteps'] / 1e9 <= START]
gw = [r for r in G if max(START, AT - 1.0) < r['total_timesteps'] / 1e9 <= AT]
everyone = ['Nexto', 'GalactusV2', 'ChronosV2', 'Dice', 'Pulsar2']
def mean(rows, key):
    v = [r[key] for r in rows if key in r]; return sum(v) / len(v) if v else float('nan')
def win(rows, bots, mode=None):
    w = g = 0
    for r in rows:
        for x in bots:
            v = r.get(x, {}); v = v.get(mode, {}) if mode else v
            w += v.get('wins', 0); g += v.get('games', 0)
    return 100 * w / g if g else float('nan')
reached = max((r['ts'] for r in H), default=0) / 1e9
crashes = open(os.path.realpath(REPO + '/run_logs/latest.log'), errors='replace').read().count('CRASH: exit')
scale = [r.get('GoalCriticShort/Main Scale') for r in win_rows if 'GoalCriticShort/Main Scale' in r]
want = {1: 0.5, 2: 0.25, 3: 0.0}[STAGE] if STAGE in (1, 2, 3) else 0.742
void = not scale or any(abs(s - want) > 1e-3 for s in scale)
print(f'stage {STAGE}: start {START}B, read at {AT}B (reached {reached:.3f}B); baseline {len(base)} rows / {len(gb)} checks, window {len(win_rows)} rows / {len(gw)} checks')
checks = [
    ('Nexto 1v1 last 16 >= 54', win(gw[-16:], ['Nexto']), 54.0),
    ('five-bot 1v1 last 4 >= base - 2', win(gw[-4:], everyone), win(gb[-8:], everyone) - 2),
    ('five-bot 2v2 last 4 >= base - 2', win(gw[-4:], everyone, '2v2'), win(gb[-8:], everyone, '2v2') - 2),
    ('five-bot 3v3 last 4 >= base - 2', win(gw[-4:], everyone, '3v3'), win(gb[-8:], everyone, '3v3') - 2),
    ('ball touch % >= 0.70', mean(win_rows, 'Player/Ball Touch Ratio') * 100, 0.70),
    ('aerial touch % >= 0.085', mean(win_rows, 'Player/Aerial Touch Ratio') * 100, 0.085),
    # Per mode against the 500M before the stage, 95% or better (user, 2026-12-02: the aggregate 530 floor is biased by the 1v1 -> 3v3 arena shift, since the aggregate weights modes by player count)
    ('speed to ball 1v1 >= 95% of base', 100 * mean(win_rows, 'Player 1v1/Speed Towards Ball') / mean(base, 'Player 1v1/Speed Towards Ball'), 95.0),
    ('speed to ball 2v2 >= 95% of base', 100 * mean(win_rows, 'Player 2v2/Speed Towards Ball') / mean(base, 'Player 2v2/Speed Towards Ball'), 95.0),
    ('speed to ball 3v3 >= 95% of base', 100 * mean(win_rows, 'Player 3v3/Speed Towards Ball') / mean(base, 'Player 3v3/Speed Towards Ball'), 95.0),
    ('entropy >= base - 0.02', mean(win_rows, 'Policy Entropy'), mean(base, 'Policy Entropy') - 0.02),
    ('goal critic accuracy >= 0.55', (mean(win_rows, 'GoalCritic/Value-Outcome Corr') + mean(win_rows, 'GoalCriticShort/Value-Outcome Corr')) / 2, 0.55),
]
ok = True
for name, v, need in checks:
    p = v >= need; ok &= p
    print(f'{"PASS" if p else "FAIL"}  {name:34s} {v:9.3f}  needs {need:.3f}')
ee = mean(win_rows, 'Policy Entropy') <= mean(base, 'Policy Entropy') + 0.03
print(f'{"PASS" if ee else "FAIL"}  entropy <= base + 0.03')
ok &= ee and crashes == 0
print(f'{"PASS" if crashes == 0 else "FAIL"}  crashes in the live log {crashes}')
if reached < AT: print(f'READ NOT YET: reached {reached:.3f}B, need {AT}B')
elif void: print(f'READ VOID: Main Scale is not {want} in every row of the window ({scale[:3]}...)')
elif len(gw) < 8: print('READ NOT YET: fewer than 8 gauntlet checks in the window')
elif ok: print('READ PASS')
else: print('READ FAIL')
