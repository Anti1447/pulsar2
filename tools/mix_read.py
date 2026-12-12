#!/usr/bin/env python3
"""Opponent-mix read (docs/OPPONENT_MIX_PROPOSAL_2026-12-11.md, "APPLIED" section).

Mix applied 2026-12-12 00:30, restart from checkpoint 55.302B; read at about +1B (~56.3B).
Pre-registered: PASS if each pooled held-out value is within 2.0 points of baseline or higher.
Held-out probes: Fury + Megabyte in every mode, plus Ripple in 1v1 and 2v2 (no longer served there).
Ripple 3v3 = control for continued serving. Control: Galactus/Chronos/Pulsar2. Drift ref: Dice (never served).
Pooling = equal weight per bot (each bot's share over the window), which reproduces the doc baselines.

Usage: python3 tools/mix_read.py [START_B=55.302] [END_B=inf]   (read-only, no GPU)
"""
import json, sys, os

C = os.environ.get('MIX_CKPT_DIR', '/home/nhafe/pulsar2/build/checkpoints_pulsar3')
START = float(sys.argv[1]) * 1e9 if len(sys.argv) > 1 else 55.302e9
END = float(sys.argv[2]) * 1e9 if len(sys.argv) > 2 else float('inf')
TOL = 2.0
MODES = ('1v1', '2v2', '3v3')

# Baselines from the proposal doc (gauntlet since 51.6186B), share = wins + half draws, per bot per mode.
BASE = {
    'kickoff': {
        'Ripple': (73.6, 61.1, 49.7), 'Fury': (75.2, 67.9, 73.4), 'Megabyte': (67.6, 59.1, 60.6),
        'Dice': (55.5, 66.8, None), 'Pulsar2': (63.8, 51.8, 42.9), 'ChronosV2': (32.4, 53.7, 63.3),
        'GalactusV2': (36.3, 30.9, 35.7)},
    'random': {
        'Ripple': (62.4, 55.4, 44.2), 'Fury': (52.9, 59.3, 62.2), 'Megabyte': (57.1, 56.4, 52.2),
        'Dice': (47.6, 64.3, None), 'Pulsar2': (59.3, 49.9, 39.5), 'ChronosV2': (36.1, 52.4, 57.8),
        'GalactusV2': (28.7, 32.9, 31.8)},
}
LOGS = {'kickoff': 'GAUNTLET_LOG.jsonl', 'random': 'GAUNTLET_RANDOM_LOG.jsonl'}
FLOORS = {'kickoff': (51.8, 47.1, 46.6), 'random': (43.2, 44.7, 40.7)}  # NOT RETIRED average floors

HELD = {'1v1': ['Ripple', 'Fury', 'Megabyte'], '2v2': ['Ripple', 'Fury', 'Megabyte'], '3v3': ['Fury', 'Megabyte']}
CONTROL = ['GalactusV2', 'ChronosV2', 'Pulsar2']
DRIFT = ['Dice']


def cell(r, bot, mode):
    v = r.get(bot, {})
    if mode != '1v1':
        v = v.get(mode, {})
    return v.get('wins', 0), v.get('draws', 0), v.get('games', 0)


def load(kind):
    rows = [json.loads(x) for x in open(f'{C}/{LOGS[kind]}')]
    return [r for r in rows if START < r['total_timesteps'] <= END]


def bot_share(rows, bot, mode):
    w = d = g = 0
    for r in rows:
        a, b, c = cell(r, bot, mode)
        w += a; d += b; g += c
    return (100.0 * (w + 0.5 * d) / g, g) if g else (None, 0)


def pooled(rows, bots, mode, kind):
    """equal-weight mean over bots of (observed, baseline)"""
    obs, base = [], []
    for b in bots:
        s, _ = bot_share(rows, b, mode)
        bb = BASE[kind][b][MODES.index(mode)]
        if s is None or bb is None:
            continue
        obs.append(s); base.append(bb)
    if not obs:
        return None, None
    return sum(obs) / len(obs), sum(base) / len(base)


def not_retired_avg(rows, mode_idx):
    # per-check NOT RETIRED share, averaged over checks (same as update.py)
    ret = json.load(open('/home/nhafe/pulsar2/RETIRED_SERVES.json'))
    n = mode_idx + 1
    bots = ['Nexto', 'Ripple', 'Fury', 'Megabyte', 'Dice', 'Pulsar2', 'ChronosV2', 'GalactusV2']
    vals = []
    for r in rows:
        w = d = g = 0
        for b in bots:
            if n in ret.get(b, []):
                continue
            a, c, gg = cell(r, b, MODES[mode_idx])
            w += a; d += c; g += gg
        if g:
            vals.append(100.0 * (w + 0.5 * d) / g)
    return (sum(vals) / len(vals)) if vals else None


def main():
    fails = []
    data = {k: load(k) for k in LOGS}
    print(f'MIX READ  window {START/1e9:.3f}B -> {min(END, max([r["total_timesteps"] for k in data for r in data[k]] or [0]))/1e9 if END == float("inf") else END/1e9:.3f}B   '
          f'kickoff checks {len(data["kickoff"])}, random checks {len(data["random"])}')
    for kind in ('random', 'kickoff'):
        rows = data[kind]
        print(f'\n== {kind.upper()} START ({len(rows)} checks)')
        if len(rows) < 10:
            print('   (fewer than 10 checks: noise per check is +-4-6 points, treat as provisional)')
        for lab, bots_for, verdict in (('HELD-OUT (Fury+Megabyte, +Ripple 1v1/2v2)', None, True),
                                       ('CONTROL (Galactus+Chronos+Pulsar2)', CONTROL, kind == 'random'),
                                       ('DRIFT REF (Dice, never served)', DRIFT, False)):
            cells = []
            for m in MODES:
                bots = HELD[m] if bots_for is None else bots_for
                o, b = pooled(rows, bots, m, kind)
                if o is None:
                    cells.append(f'{m}  -'); continue
                delta = o - b
                ok = delta >= -TOL
                tag = ''
                if verdict:
                    tag = ' PASS' if ok else ' FAIL'
                    if not ok:
                        fails.append(f'{lab.split()[0]} {kind} {m}: {o:.1f} vs {b:.1f} ({delta:+.1f})')
                cells.append(f'{m} {o:.1f} (base {b:.1f}, {delta:+.1f}){tag}')
            print(f'  {lab}\n     ' + ' | '.join(cells))
        # Ripple 3v3 control for continued serving
        o, _ = bot_share(rows, 'Ripple', '3v3'); b = BASE[kind]['Ripple'][2]
        if o is not None:
            print(f'  Ripple 3v3 (still served) {o:.1f} (base {b:.1f}, {o - b:+.1f})  [control, no verdict]')
        # per-bot detail for the held-out set
        for bot in ('Ripple', 'Fury', 'Megabyte'):
            parts = []
            for i, m in enumerate(MODES):
                s, g = bot_share(rows, bot, m)
                parts.append(f'{m} {s:.1f} (base {BASE[kind][bot][i]:.1f})' if s is not None else f'{m} -')
            print(f'     {bot:9s}', ' | '.join(parts))
        # floors
        nr = [not_retired_avg(rows, i) for i in range(3)]
        flo = FLOORS[kind]
        flags = ['ok' if (x is None or x >= f) else 'BELOW FLOOR' for x, f in zip(nr, flo)]
        print('  NOT RETIRED avg   ' + ' | '.join(f'{m} {x:.1f} (floor {f}) {fl}' for m, x, f, fl in zip(MODES, nr, flo, flags)))
        for fl, m in zip(flags, MODES):
            if fl != 'ok':
                fails.append(f'floor {kind} {m}')

    # guards from trainer metrics (informational + two hard checks)
    try:
        rows = []
        for l in open(f'{C}/metrics.jsonl'):
            r = json.loads(l)
            if START < r.get('ts', 0) <= END:
                rows.append(r['m'])
        def avg(k):
            v = [m[k] for m in rows if k in m]
            return sum(v) / len(v) if v else None
        pre = []
        for l in open(f'{C}/metrics.jsonl'):
            r = json.loads(l)
            if 54.554e9 < r.get('ts', 0) <= START and 'Player 1v1/Ball Touch Ratio' in r['m']:
                pre.append(r['m']['Player 1v1/Ball Touch Ratio'])
        tbase = sum(pre) / len(pre) if pre else 0.0233
        print(f'\n== GUARDS over {len(rows)} trainer rows in the window (touch base = pre-mix weight-8 mean {tbase:.4f}, {len(pre)} rows)')
        for k, lim, kind in (('Player 1v1/Ball Touch Ratio', 0.9 * tbase, 'min'), ('Player 1v1/Boost', 30.0, 'min'),
                             ('Player 1v1/Productive Wavedashes per Min 120Hz', None, None), ('Player 1v1/Wavedashes per Min', None, None)):
            a = avg(k)
            if a is None:
                print(f'  {k}: missing'); continue
            s = f'  {k}: {a:.4f}'
            if lim is not None:
                ok = a >= lim
                s += f' (min {lim:.4f}) {"ok" if ok else "BELOW GUARD"}'
                if not ok:
                    fails.append(f'guard {k}')
            print(s)
        print('  (wavedash guard is >= 4.3 useful per min; compare against the same metric update.py/flip.py prints. '
              'Ref/Oldest Share is not in this run\'s metrics.jsonl: read it from the trainer log.)')
    except Exception as e:  # noqa: BLE001
        print('guards unavailable:', e)

    print('\nVERDICT:', 'PASS' if not fails else 'FAIL / CHECK')
    for f in fails:
        print('   -', f)
    print('Revert recipe if the user chooses: see the comment in src/ExampleMain.cpp (trainServe on, Nexto weight 1, '
          'serveFrac 0.28, oldChance 0.16/0.72, remove Ripple from RETIRED_SERVES.json). The user decides.')


if __name__ == '__main__':
    main()
