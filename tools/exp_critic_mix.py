# Window statistics for the short-goal-critic experiment (P14.A2). usage: exp_eval.py [end_of_post_window_in_B]
import json, sys, statistics as st
import os
C = os.environ.get('EXP_FOLDER', '/home/nhafe/pulsar2/build/checkpoints_pulsar3')  # a parked arm: EXP_FOLDER=.../checkpoints_pulsar3_arm_mix
G = [json.loads(l) for l in open(C + '/GAUNTLET_LOG.jsonl')]
M = []
for l in open(C + '/metrics.jsonl'):
    try: M.append(json.loads(l)['m'])
    except (ValueError, KeyError): pass
BOTS = ['Nexto', 'GalactusV2', 'ChronosV2', 'Dice', 'Pulsar2']
def gaunt(lo, hi, mode=None, bots=BOTS):  # (win share % or None, number of checks)
    w = g = n = 0
    for r in G:
        if lo < r['total_timesteps'] / 1e9 <= hi:
            n += 1
            for b in bots:
                v = r.get(b, {}); v = v.get(mode, {}) if mode else v
                w += v.get('wins', 0); g += v.get('games', 0)
    return (100 * w / g if g else None), n
def mean(key, lo, hi, scale=1):
    v = [r[key] * scale for r in M if key in r and lo < r.get('Total Timesteps', 0) / 1e9 <= hi]
    return st.mean(v) if v else None
METRICS = {
    'gauntlet 1v1 %': lambda a, b: gaunt(a, b)[0], 'gauntlet 2v2 %': lambda a, b: gaunt(a, b, '2v2')[0], 'gauntlet 3v3 %': lambda a, b: gaunt(a, b, '3v3')[0],
    'gauntlet all-mode %': lambda a, b: (lambda v: st.mean(v) if all(x is not None for x in v) else None)([gaunt(a, b)[0], gaunt(a, b, '2v2')[0], gaunt(a, b, '3v3')[0]]),
    'Nexto 1v1 %': lambda a, b: gaunt(a, b, None, ['Nexto'])[0],
    'rating 1v1': lambda a, b: mean('Rating/1v1', a, b), 'rating 2v2': lambda a, b: mean('Rating/2v2', a, b), 'rating 3v3': lambda a, b: mean('Rating/3v3', a, b),
    'rating mean': lambda a, b: (lambda v: st.mean(v) if all(x is not None for x in v) else None)([mean(k, a, b) for k in ('Rating/1v1', 'Rating/2v2', 'Rating/3v3')]),
    'entropy': lambda a, b: mean('Policy Entropy', a, b), 'speed': lambda a, b: mean('Player/Speed', a, b),
    'touch %': lambda a, b: mean('Player/Ball Touch Ratio', a, b, 100), 'goal reward share %': lambda a, b: mean('Reward Share %/N4RLGC10GoalRewardE', a, b),
}
W, SPAN = 0.3, 1.0
last = max(r['total_timesteps'] for r in G) / 1e9
def load(folder):
    global G, M
    G = [json.loads(l) for l in open(folder + '/GAUNTLET_LOG.jsonl')]
    M = []
    for l in open(folder + '/metrics.jsonl'):
        try: M.append(json.loads(l)['m'])
        except (ValueError, KeyError): pass

def compare(mix, ctrl, fork, end, h2h1):
    """C1, C3-C5 of the doc: post-window value of the mix arm minus the control arm, then the verdict. h2h1 = mix's 1v1 head-to-head goal share %."""
    res, checks = {}, {}
    for name, folder in (('mix', mix), ('control', ctrl)):
        load(folder)
        reach = max(r['total_timesteps'] for r in G) / 1e9
        checks[name] = (gaunt(end - W, end)[1], reach)
        res[name] = {k: f(end - W, end) for k, f in METRICS.items()}
    print(f'checks in the post window / log reaches: {checks}')
    for k in METRICS:
        a, b = res['mix'][k], res['control'][k]
        print(f'{k:22s} no data' if a is None or b is None else f'{k:22s} mix {a:9.3f}  control {b:9.3f}  mix - control {a - b:+8.3f}')
    if any(c < 5 or r < end - 0.05 for c, r in checks.values()):
        print('VERDICT not yet: too few gauntlet checks in a post window'); return
    d3 = res['mix']['gauntlet all-mode %'] - res['control']['gauntlet all-mode %']
    if h2h1 is None:
        print('VERDICT needs C1: pass the 1v1 head-to-head share of the mix'); return
    c1 = 1 if h2h1 >= 52 else -1 if h2h1 <= 48 else 0
    c3 = 1 if d3 >= 1.5 else -1 if d3 <= -1.5 else 0
    if 1 in (c1, c3) and -1 in (c1, c3): v = 'CONFLICT: ask the user'
    elif -1 in (c1, c3): v = 'WORSE -> finish control'
    elif 1 in (c1, c3) and h2h1 >= 50 and d3 >= 0: v = 'BETTER -> finish keep' + (' (both primaries: improvement shown)' if c1 == c3 == 1 else ' (one primary only: weaker evidence)')
    else: v = 'SAME -> finish control'
    print(f'VERDICT {v} | C1 head to head 1v1 {h2h1:.2f}% | C3 gauntlet all-mode {d3:+.2f}')

if __name__ == '__main__':
    if len(sys.argv) > 1 and sys.argv[1] == 'compare':   # compare MIX_FOLDER CONTROL_FOLDER FORK_B END_B [h2h 1v1 share %]
        compare(sys.argv[2], sys.argv[3], float(sys.argv[4]), float(sys.argv[5]), float(sys.argv[6]) if len(sys.argv) > 6 else None)
        sys.exit(0)
    if len(sys.argv) > 2:   # evaluate: exp_eval.py FORK_B END_B
        fork, end = float(sys.argv[1]), float(sys.argv[2])
        print(f'pre ({fork - W:.3f}, {fork:.3f}] checks {gaunt(fork - W, fork)[1]} | post ({end - W:.3f}, {end:.3f}] checks {gaunt(end - W, end)[1]}')
        for k, f in METRICS.items():
            a, b = f(fork - W, fork), f(end - W, end)
            if a is None or b is None:
                print(f'{k:22s} no data in a window yet')
                continue
            print(f'{k:22s} pre {a:9.3f}  post {b:9.3f}  delta {b - a:+8.3f}')
    else:                    # baseline: exp_eval.py FORK_B
        fork = float(sys.argv[1])
        ends = [fork - 0.1 * i for i in range(0, 61)]
        print(f'fork {fork}, natural change over {SPAN}B (window {W}B), all fork points from {fork - 7:.1f}B; recent = fork points of the last 3B')
        for k, f in METRICS.items():
            d = []
            for e in ends:
                try:
                    a, b = f(e - SPAN - W, e - SPAN), f(e - W, e)
                    if a is not None and b is not None: d.append((e, b - a))
                except Exception: pass
            allv = sorted(x for _, x in d); rec = sorted(x for e, x in d if e > fork - 2.0)
            q = lambda v, p: v[int(round(p * (len(v) - 1)))]
            print(f'{k:22s} now {f(fork - W, fork):9.3f} | last 1B delta {d[0][1]:+8.3f} | all n={len(allv)} p10 {q(allv,.1):+8.3f} p50 {q(allv,.5):+8.3f} p90 {q(allv,.9):+8.3f} | recent n={len(rec)} p10 {q(rec,.1):+8.3f} p50 {q(rec,.5):+8.3f} p90 {q(rec,.9):+8.3f}')
