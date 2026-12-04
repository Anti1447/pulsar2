#!/usr/bin/env python3
# Analysis of tests/test_situation_diag.cpp output (rules fixed in docs/SITUATION_DIAG.md). Usage: tools/situation_diag.py CSV
import sys, random, math
from collections import defaultdict
NAMES = ['ball in own third', 'ball in midfield', 'ball in their third', 'ball flying at our net', 'ball flying at their net', 'ball high (>600)',
         'ball up a wall', 'nobody goal-side', 'they are closer', 'we are closer', 'team boost low (<20)', 'team boost high (>60)', 'nearest car airborne',
         'a teammate demoed', 'kickoff', 'teammates bunched', 'own third, nobody goal-side', 'high ball, they are closer']
B = 1000
rows = []
for line in open(sys.argv[1]):
    p = line.strip().split(',')
    if len(p) != 11: continue
    rows.append((p[0], int(p[1]), int(p[2]), int(p[3]), int(p[4]), int(p[5]), int(p[6]), float(p[7]), float(p[8]), float(p[9]), float(p[10])))
rng = random.Random(1)

def ci(clusters, stat):
    keys = list(clusters)
    vals = []
    for _ in range(B):
        tot = None
        for k in rng.choices(keys, k=len(keys)):
            c = clusters[k]
            tot = c[:] if tot is None else [a + b for a, b in zip(tot, c)]
        v = stat(tot)
        if v is not None: vals.append(v)
    vals.sort()
    return (vals[int(.025 * len(vals))], vals[int(.975 * len(vals))]) if vals else (float('nan'),) * 2

# Par = the same situation in SELF-PLAY (both teams' perspectives). Delta(S) = [our outcome vs the bot in S - par(S)] - [same over all snapshots].
# counts per cluster: [vsS_sum, vsS_n, vsAll_sum, vsAll_n]
for mode in (1, 2, 3):
    R = [r for r in rows if r[1] == mode]
    if not R: continue
    bots = sorted({r[0] for r in R} - {'Self'})
    vs = [r for r in R if r[0] != 'Self']
    selfR = [r for r in R if r[0] == 'Self']
    if not vs or not selfR: continue
    allgap = sum(r[6] for r in vs) / len(vs)
    print(f'\n=== {mode}v{mode}: {len(vs)} snapshots against {len(bots)} bots, {len(selfR)} self-play; mean outcome against bots {allgap:+.3f}')
    print(f'{"situation":28} {"freq":>5} {"vs bots":>7} {"par":>7} {"delta":>7} {"95% interval":>17} {"bots<0":>6}')
    for s, name in enumerate(NAMES):
        bit = 1 << s
        ps = [r[6] for r in selfR if r[4] & bit] + [-r[6] for r in selfR if r[5] & bit]
        if len(ps) < 300: continue
        par = sum(ps) / len(ps)
        pc = defaultdict(lambda: [0.0, 0.0])
        for r in selfR:
            c = pc[(r[2], r[3] // 2)]
            if r[4] & bit: c[0] += r[6]; c[1] += 1
            if r[5] & bit: c[0] -= r[6]; c[1] += 1
        cl = defaultdict(lambda: [0.0] * 4)
        per = defaultdict(lambda: [0.0] * 4)
        for r in vs:
            for c in (cl[(r[0], r[2], r[3] // 2)], per[r[0]]):
                if r[4] & bit: c[0] += r[6]; c[1] += 1
                c[2] += r[6]; c[3] += 1
        t = [sum(x) for x in zip(*cl.values())]
        if t[1] < 300: continue
        delta = lambda t, p: (t[0] / t[1] - p) - t[2] / t[3] if t[1] and t[3] else None
        d = delta(t, par)
        keys, pkeys = list(cl), list(pc)
        vals = []
        for _ in range(B):
            tt = [sum(x) for x in zip(*(cl[k] for k in rng.choices(keys, k=len(keys))))]
            pt = [sum(x) for x in zip(*(pc[k] for k in rng.choices(pkeys, k=len(pkeys))))]
            if tt[1] and pt[1]: vals.append(delta(tt, pt[0] / pt[1]))
        vals.sort(); lo, hi = vals[int(.025 * len(vals))], vals[int(.975 * len(vals))]
        neg = sum(1 for b in bots if (delta(per[b], par) or 0) < 0)
        flag = '  WEAK' if d <= -0.05 and hi < 0 and neg >= min(4, len(bots)) else ''
        print(f'{name:28} {100*t[1]/t[3]:4.1f}% {t[0]/t[1]:+7.3f} {par:+7.3f} {d:+7.3f} [{lo:+.3f}, {hi:+.3f}] {neg:>3}/{len(bots)}{flag}')
    # critic
    def corr(sub, k):
        n = len(sub)
        if n < 3: return float('nan')
        mx = sum(r[k] for r in sub) / n; my = sum(r[7] for r in sub) / n
        sxy = sum((r[k] - mx) * (r[7] - my) for r in sub); sx = sum((r[k] - mx) ** 2 for r in sub); sy = sum((r[7] - my) ** 2 for r in sub)
        return sxy / math.sqrt(sx * sy) if sx > 0 and sy > 0 else float('nan')
    n = len(R); mx = sum(r[9] for r in R) / n; my = sum(r[7] for r in R) / n
    b = sum((r[9] - mx) * (r[7] - my) for r in R) / sum((r[9] - mx) ** 2 for r in R); a = my - b * mx
    c0 = corr(R, 9)
    print(f'critic (all opponents and self, {n} snapshots): correlation main {corr(R,8):.3f} | short goal {c0:.3f} | long goal {corr(R,10):.3f}')
    print(f'{"situation":28} {"corr":>6} {"error":>7} {"95% interval":>17}')
    for s, name in enumerate(NAMES):
        sub = [r for r in R if r[4] & (1 << s)]
        if len(sub) < 300: continue
        cl = defaultdict(lambda: [0.0, 0.0])
        for r in sub:
            c = cl[(r[0], r[2], r[3] // 2)]; c[0] += a + b * r[9] - r[7]; c[1] += 1
        stat = lambda t: t[0] / t[1] if t[1] else None
        t = [sum(x) for x in zip(*cl.values())]; lo, hi = ci(cl, stat); err = stat(t); c = corr(sub, 9)
        flag = '  MISJUDGED' if (abs(err) >= 0.05 and (lo > 0 or hi < 0)) or c < c0 * 2 / 3 else ''
        print(f'{name:28} {c:6.3f} {err:+7.3f} [{lo:+.3f}, {hi:+.3f}]{flag}')
