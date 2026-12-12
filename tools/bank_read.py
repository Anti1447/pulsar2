#!/usr/bin/env python3
"""Drill bank read (docs/DRILL_BANK_CYCLE.md, cycle-0 pre-registration, SIGNED 2026-12-12). Criteria are the frozen ones in that document.

Usage: python3 tools/bank_read.py S_B [END_B]      S_B = the step (in billions) the drill slice was switched on; END_B defaults to S_B + 1.0.
Pre-window = the 1B steps before S_B; post-window = S_B -> END_B. Only the +1B value decides (the script says PROVISIONAL before 0.95B of post data).
Read-only, CPU. Reads GAUNTLET_LOG / GAUNTLET_RANDOM_LOG and metrics.jsonl from the checkpoint dir (BANK_CKPT_DIR overrides).
Held-out replay check and the attacker-role replay are offline runs (tools/concede_study/bank_replay) and are NOT done here.
"""
import json, math, os, sys

C = os.environ.get('BANK_CKPT_DIR', '/home/nhafe/pulsar2/build/checkpoints_pulsar3')
S = float(sys.argv[1]) * 1e9
END = float(sys.argv[2]) * 1e9 if len(sys.argv) > 2 else S + 1e9
PRE_LO = S - 1e9
MODES = ('1v1', '2v2', '3v3')
TARGET_BOTS = ('GalactusV2', 'ChronosV2')
CONTROL_BOTS = ('Fury', 'Megabyte', 'Dice')
ALL_BOTS = ['Nexto', 'Ripple', 'Fury', 'Megabyte', 'Dice', 'Pulsar2', 'ChronosV2', 'GalactusV2']
READ_MODES = ('1v1', '2v2')           # the bank exists only for these
W_KICK, W_RAND = 2.0 / 3.0, 1.0 / 3.0  # kickoff : random weights of D (their check counts, 21 : 10)
FLOORS = {'kickoff': (51.8, 47.1, 46.6), 'random': (43.2, 44.7, 40.7)}
LOGS = {'kickoff': 'GAUNTLET_LOG.jsonl', 'random': 'GAUNTLET_RANDOM_LOG.jsonl'}
HIT, NULL, HARM = 2.0, 1.0, -2.0
CTRL_MEAN_MIN, CTRL_CELL_MIN = -2.0, -5.0


def rows(kind, lo, hi):
    return [r for r in (json.loads(x) for x in open(f'{C}/{LOGS[kind]}')) if lo < r['total_timesteps'] <= hi]


def cell(r, bot, mode):
    v = r.get(bot, {})
    if mode != '1v1':
        v = v.get(mode, {})
    return v


def pool(rs, bots, mode):
    """games-weighted (wins+half draws) share, games, and extra fields over the bots"""
    w = d = g = ft = 0
    secs = 0.0
    for r in rs:
        for b in bots:
            v = cell(r, b, mode)
            if v.get('games'):
                w += v['wins']; d += v['draws']; g += v['games']; ft += v.get('first_touch_us', 0); secs += v.get('mean_game_s', 0) * v['games']
    return dict(share=100.0 * (w + 0.5 * d) / g if g else None, g=g, draws=d, ft=ft, secs=secs)


def delta(kind_rows, bots, modes):
    """kickoff:random weighted change (post - pre) of the pooled cells + its binomial variance"""
    tot, var, parts = 0.0, 0.0, {}
    for kind, wgt in (('kickoff', W_KICK), ('random', W_RAND)):
        pre_r, post_r = kind_rows[kind]
        pre = [pool(pre_r, bots, m) for m in modes]; post = [pool(post_r, bots, m) for m in modes]
        gp, gq = sum(x['g'] for x in pre), sum(x['g'] for x in post)
        if not gp or not gq:
            return None, None, parts
        sp = sum(x['share'] * x['g'] for x in pre if x['g']) / gp; sq = sum(x['share'] * x['g'] for x in post if x['g']) / gq
        p = (sp + sq) / 200.0
        v = 1e4 * p * (1 - p) * (1 / gp + 1 / gq)
        tot += wgt * (sq - sp); var += wgt * wgt * v; parts[kind] = (sp, sq, gp, gq)
    return tot, var, parts


def metrics(lo, hi):
    return [x['m'] for x in (json.loads(l) for l in open(f'{C}/metrics.jsonl')) if lo < x['ts'] <= hi]


def mean(ms, k):
    v = [m[k] for m in ms if isinstance(m.get(k), (int, float)) and m[k] == m[k]]
    return sum(v) / len(v) if v else None


def main():
    kr = {k: (rows(k, PRE_LO, S), rows(k, S, END)) for k in LOGS}
    n_post = {k: len(kr[k][1]) for k in LOGS}
    post_span = (min(END, max([r['total_timesteps'] for k in LOGS for r in kr[k][1]] or [S])) - S) / 1e9
    print(f'DRILL BANK READ  switch-on {S/1e9:.3f}B   pre {PRE_LO/1e9:.3f}-{S/1e9:.3f}B ({len(kr["kickoff"][0])} kickoff / {len(kr["random"][0])} random checks)   '
          f'post {S/1e9:.3f}-{END/1e9:.3f}B ({n_post["kickoff"]} / {n_post["random"]} checks, {post_span:.2f}B of data)')
    prov = post_span < 0.95
    if prov:
        print('  *** PROVISIONAL: less than 0.95B of post data; only the +1B value decides (pre-registration) ***')
    if n_post['kickoff'] < 3 or n_post['random'] < 2:
        print('  too few post checks to read.'); return

    # cell table
    print('\nCELLS (share; pre -> post, change)   kickoff | random start')
    for grp, bots in (('TARGETED', TARGET_BOTS), ('CONTROL', CONTROL_BOTS)):
        for b in bots:
            for m in READ_MODES:
                out = []
                for kind in ('kickoff', 'random'):
                    a = pool(kr[kind][0], [b], m); z = pool(kr[kind][1], [b], m)
                    out.append(f'{a["share"]:.1f} -> {z["share"]:.1f} ({z["share"]-a["share"]:+.1f})' if a['g'] and z['g'] else '-')
                print(f'  {grp:8s} {b:10s} {m}   ' + '   |   '.join(out))

    # primary measure
    dt, vt, _ = delta(kr, TARGET_BOTS, READ_MODES)
    dc, vc, _ = delta(kr, CONTROL_BOTS, READ_MODES)
    D = dt - dc; se = math.sqrt(vt + vc)
    print(f'\nPRIMARY  targeted change {dt:+.2f}   control change {dc:+.2f}   D = {D:+.2f}  (binomial SE {se:.2f}; run drift not included)')

    guards = []
    # 1 floors
    ret = json.load(open('/home/nhafe/pulsar2/RETIRED_SERVES.json'))
    for kind in ('kickoff', 'random'):
        for i, m in enumerate(MODES):
            vals = []
            for r in kr[kind][1]:
                w = dd = g = 0
                for b in ALL_BOTS:
                    if (i + 1) in ret.get(b, []):
                        continue
                    v = cell(r, b, m)
                    w += v.get('wins', 0); dd += v.get('draws', 0); g += v.get('games', 0)
                if g:
                    vals.append(100.0 * (w + 0.5 * dd) / g)
            x = sum(vals) / len(vals) if vals else None
            guards.append((f'1 floor NOT RETIRED {kind} {m}', x is None or x >= FLOORS[kind][i], f'{x:.1f} vs floor {FLOORS[kind][i]}' if x is not None else 'no data'))
    # 2 controls
    cell_d = []
    for b in CONTROL_BOTS:
        for m in READ_MODES:
            d_, _, _ = delta(kr, [b], [m])
            if d_ is not None:
                cell_d.append((f'{b} {m}', d_))
    guards.append(('2 control mean change', dc >= CTRL_MEAN_MIN, f'{dc:+.2f} (min {CTRL_MEAN_MIN})'))
    worst = min(cell_d, key=lambda x: x[1]) if cell_d else None
    guards.append(('2 worst control cell', worst is None or worst[1] >= CTRL_CELL_MIN, f'{worst[0]} {worst[1]:+.2f} (min {CTRL_CELL_MIN})' if worst else 'no data'))
    # 3 touch ratio, demo rate
    mpre, mpost = metrics(PRE_LO, S), metrics(S, END)
    for m in MODES:
        a, z = mean(mpre, f'Player {m}/Ball Touch Ratio'), mean(mpost, f'Player {m}/Ball Touch Ratio')
        guards.append((f'3 ball touch ratio {m}', a is None or z is None or z >= 0.9 * a, f'{z:.5f} vs pre {a:.5f} (>= 90%)' if a and z else 'no data'))
    a, z = mean(mpre, 'Player 1v1/Demo Rate'), mean(mpost, 'Player 1v1/Demo Rate')
    guards.append(('3 1v1 demo rate', a is None or z is None or z >= 0.7 * a, f'{z:.3g} vs pre {a:.3g} (>= 70%)' if a and z else 'no data'))
    # 4 kickoff first touch share (all bots, kickoff gauntlet)
    for m in MODES:
        a = pool(kr['kickoff'][0], ALL_BOTS, m); z = pool(kr['kickoff'][1], ALL_BOTS, m)
        if a['g'] and z['g']:
            fa, fz = 100.0 * a['ft'] / a['g'], 100.0 * z['ft'] / z['g']
            guards.append((f'4 kickoff first-touch share {m}', fz >= fa - 3.0, f'{fz:.1f} vs pre {fa:.1f} (drop <= 3.0)'))
    # 5 episode length and non-goal endings (all bots, both gauntlets)
    for kind in ('kickoff', 'random'):
        for m in MODES:
            a = pool(kr[kind][0], ALL_BOTS, m); z = pool(kr[kind][1], ALL_BOTS, m)
            if a['g'] and z['g']:
                sa, sz = a['secs'] / a['g'], z['secs'] / z['g']
                guards.append((f'5 mean game seconds {kind} {m}', abs(sz - sa) <= 0.10 * sa, f'{sz:.1f} vs pre {sa:.1f} (within 10%)'))
    # 6 slice panel: present, and its goal rate over the window (informational; counts goals by BOTH sides, so it only shows the slice is live)
    sl = {m: [x.get(f'Slice DrillBank/{m} Goals per Min') for x in mpost] for m in READ_MODES}
    live = all(any(isinstance(v, (int, float)) for v in sl[m]) for m in READ_MODES)
    parts = []
    for m in READ_MODES:
        v = [x for x in sl[m] if isinstance(x, (int, float)) and x == x]
        if v:
            t = max(1, len(v) // 3)
            parts.append(f'{m} goals/min first third {sum(v[:t])/t:.2f} -> last third {sum(v[-t:])/t:.2f} (n={len(v)})')
    guards.append(('6 drill slice live (Slice DrillBank panels present)', live, '; '.join(parts) if parts else 'NO PANEL: slice inert or wrong file path, the read is VOID, not a null'))

    print('\nGUARDS (any FAIL = HARM: report at once and ask, never revert alone)')
    bad = 0
    for name, ok, info in guards:
        print(f'  {"ok  " if ok else "FAIL"}  {name}: {info}')
        bad += (not ok)
    inert = not live
    print('\nHELD-OUT replay (offline, not run here): end vs start checkpoint on held_*.txt must fall >= 5 points and not only on the build half.')
    if inert:
        verdict = 'VOID (drill slice produced no panel)'
    elif bad or D <= HARM:
        verdict = 'HARM'
    elif D >= HIT:
        verdict = 'HIT (pending the held-out replay check)'
    elif D < NULL:
        verdict = 'NULL'
    else:
        verdict = 'INCONCLUSIVE (one more window with a refreshed bank)'
    print(f'\nVERDICT{" (PROVISIONAL)" if prov else ""}: {verdict}   D = {D:+.2f}')


main()
