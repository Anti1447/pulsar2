import sys, statistics as st
# Goal anatomy from concede.cpp dumps. Frame: we defend -y. Every feature is computed from the point of view of the
# team that CONCEDES the goal, so "our conceded" and "their conceded" (= goals we score) compare like for like.
D = sys.argv[1]

def load(path):
    games, cur = [], None
    for line in open(path):
        if line.startswith('G,'):
            _, a, res, n = line.strip().split(',')
            cur = {'res': res, 'n': int(n), 'rows': []}
            games.append(cur)
        else:
            parts = line.strip().split(';')
            b = [float(x) for x in parts[0].split(',')]
            cars = [[float(x) for x in c.split(',')] for c in parts[1:]]
            cur['rows'].append((b, cars))
    return games

def goal(g, victim):  # victim: 1 = we conceded, 0 = they conceded
    sgn = 1 if victim == 1 else -1  # victim defends -y after this flip
    R = []
    for b, cars in g['rows']:
        B = (sgn * b[1], sgn * b[2], b[3], sgn * b[4], sgn * b[5], b[6])
        C = [(1 if int(c[0]) == victim else 0, sgn * c[1], sgn * c[2], c[3], sgn * c[4], sgn * c[5], c[6], c[7], int(c[8]), int(c[9]), int(c[10])) for c in cars]
        R.append((B, C))
    end = len(R) - 1
    # touch events: (frame, car index, is_victim_side)
    T = [(i, k, c[0]) for i, (B, C) in enumerate(R) for k, c in enumerate(C) if c[10]]
    att = [t for t in T if t[2] == 0]
    f = {}
    f['time'] = g['n'] / 30
    f['quick'] = g['n'] / 30 < 8
    f['own'] = bool(T) and T[-1][2] == 1 and (not att or T[-1][0] - att[-1][0] > 15)
    shot = att[-1][0] if att else max(end - 30, 0)  # the scoring side's last touch
    B, C = R[shot]
    f['shot_height'] = B[2]
    f['air_shot'] = B[2] > 300
    f['flight'] = (end - shot) / 30
    mine = [c for c in C if c[0] == 1]
    # goal side = between the ball and the own goal
    gs = [c for c in mine if not c[9] and c[2] < B[1]]
    f['nobody_back'] = not gs
    f['demoed'] = any(c[9] for c in mine)
    f['near_boost'] = min((c[7] for c in mine if not c[9]), default=0)
    d = [(((c[1] - B[0]) ** 2 + (c[2] - B[1]) ** 2 + (c[3] - B[2]) ** 2) ** .5, c) for c in mine if not c[9]]
    nearest = min(d, key=lambda x: x[0])[1] if d else None
    f['dist'] = min(d, key=lambda x: x[0])[0] if d else 9999
    f['boost_nearest'] = nearest[7] if nearest else 0
    f['air_nearest'] = bool(nearest) and not nearest[8]
    # 2 s before the shot
    B2, C2 = R[max(shot - 60, 0)]
    m2 = [c for c in C2 if c[0] == 1 and not c[9]]
    f['goalside_2s'] = any(c[2] < B2[1] for c in m2)
    f['avg_boost_2s'] = st.mean(c[7] for c in m2) if m2 else 0
    # how the attack started: the victim's last touch before the shot
    vt = [t for t in T if t[2] == 1 and t[0] < shot]
    f['since_own_touch'] = (shot - vt[-1][0]) / 30 if vt else None
    f['giveaway'] = bool(vt) and (shot - vt[-1][0]) / 30 < 1.5
    # did the victim touch the ball after the shot (a failed save)
    f['failed_save'] = any(t[2] == 1 and t[0] > shot for t in T)
    # scoring side's touches in the final attack (after the victim's last touch before the shot)
    start = vt[-1][0] if vt else 0
    n, last = 0, -99
    for t in att:
        if t[0] > start and t[0] <= shot:
            if t[0] - last > 4: n += 1
            last = t[0]
    f['att_touches'] = n
    return f

def pct(L, k): return 100 * sum(bool(x[k]) for x in L) / len(L)
def med(L, k): return st.median(x[k] for x in L if x[k] is not None)

KEYS = [('quick', 'goal within 8 s of kickoff', pct), ('air_shot', 'scoring touch in the air (ball > 300)', pct), ('nobody_back', 'nobody goal side at the shot', pct),
        ('goalside_2s', 'someone goal side 2 s before', pct), ('giveaway', 'victim touched < 1.5 s before the shot', pct), ('failed_save', 'victim touched after the shot (save failed)', pct),
        ('own', 'own goal', pct), ('demoed', 'a victim car demoed at the shot', pct), ('air_nearest', 'victim nearest car airborne', pct),
        ('shot_height', 'median ball height at scoring touch', med), ('flight', 'median seconds shot to goal', med), ('dist', 'median distance of victim nearest car', med),
        ('boost_nearest', 'median boost of victim nearest car', med), ('avg_boost_2s', 'median victim team boost 2 s before', med), ('att_touches', 'median scorer touches in the attack', med),
        ('time', 'median seconds from kickoff', med)]

for name in sys.argv[2:]:
    G = load(f'{D}/{name}.csv')
    us = [goal(g, 1) for g in G if g['res'] == 'conceded']
    them = [goal(g, 0) for g in G if g['res'] == 'scored']
    print(f'== {name}: games {len(G)}, we conceded {len(us)}, we scored {len(them)}')
    print(f'{"":46s}{"against us":>11s}{"by us":>9s}')
    for k, label, fn in KEYS:
        print(f'{label:46s}{fn(us, k):11.0f}{fn(them, k):9.0f}')
    # time buckets and shot height buckets, as share of ALL games
    for lo, hi in ((0, 4), (4, 8), (8, 15), (15, 30), (30, 999)):
        a = sum(lo <= x['time'] < hi for x in us); b = sum(lo <= x['time'] < hi for x in them)
        print(f'  goals at {lo}-{hi} s: against {a} by {b}')
