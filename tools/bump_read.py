#!/usr/bin/env python3
"""BumpImpulseReward read. PRE-REGISTERED 2026-12-12, before any post-enable data was read.

Lever: BumpImpulseReward weight 25 (ZeroSum, floor 1150), live from the restart at checkpoint 56.686B.
Pre window  = 55.302B -> 56.686B (opponent mix constant, bump off).   Post window = > 56.686B.
Read point: >= +100M steps (56.786B) for the share; >= +1B for the guards to count as final.

CRITERIA (fixed now, do not edit after looking at data):
  SHARE   Reward Share % of BumpImpulseReward, mean over post rows. Target ~0.83% (half of DemoReward's share).
          0.40-1.50 = IN BAND.  < 0.40 = LOW (propose weight step up toward 50).  1.50-4.00 = HIGH (report, ask).
          > 4.00 = ALARM (report at once, ask about revert; never revert alone).
  GUARDS  (each must hold, post vs pre means)
          ball touch ratio  1v1/2v2/3v3  >= 90% of pre
          aerial touch ratio 1v1/2v2/3v3 >= 90% of pre
          1v1 boost held >= 30
          demo rate (1v1/2v2/3v3) >= 90% of pre   (bumps must not displace demos)
          NOT RETIRED gauntlet averages stay above the floors and not more than 3.0 below pre
          (judged only with >= 5 post checks per kind; one check is +-4-6 points of noise)
  FARM    SIGNATURE = bump share climbing across the post window (last third mean > 1.5x first third mean)
          while ball touch ratio falls (< 95% of pre). Either alone is only reported.
  NOT MEASURED by trainer metrics: bumps per minute, mean value per bump, airborne-and-low fraction (> 40% is the
          pre-registered farm line in docs/reward_scenarios/BumpImpulseReward_2026-12-11.md). Say so in the report;
          a Lab/recorder run (tools/concede_study/bump_share.cpp) is the way to measure them.
  REVERT  comment out the line in src/ExampleMain.cpp, rebuild, stop/start. The user decides.
  Ref/Oldest Share is not in metrics.jsonl: read it from the trainer log by hand.

Usage: python3 tools/bump_read.py [ENABLE_B=56.686] [END_B=inf]    (read-only, CPU, no GPU)
"""
import json, os, sys

C = os.environ.get('BUMP_CKPT_DIR', '/home/nhafe/pulsar2/build/checkpoints_pulsar3')
PRE_START = 55.302e9
ENABLE = float(sys.argv[1]) * 1e9 if len(sys.argv) > 1 else 56.686e9
END = float(sys.argv[2]) * 1e9 if len(sys.argv) > 2 else float('inf')
MODES = ('1v1', '2v2', '3v3')
FLOORS = {'kickoff': (51.8, 47.1, 46.6), 'random': (43.2, 44.7, 40.7)}
LOGS = {'kickoff': 'GAUNTLET_LOG.jsonl', 'random': 'GAUNTLET_RANDOM_LOG.jsonl'}
BUMP = 'Reward Share %/N4RLGC17BumpImpulseRewardE'
DEMO = 'Reward Share %/N4RLGC10DemoRewardE'
ODEMO = 'Reward Share %/N4RLGC19OffensiveDemoRewardE'


def mean(v):
    v = [x for x in v if x is not None]
    return sum(v) / len(v) if v else None


def main():
    rows = [json.loads(l) for l in open(f'{C}/metrics.jsonl')]
    pre = [r['m'] for r in rows if PRE_START < r.get('ts', 0) <= ENABLE]
    postr = [r for r in rows if ENABLE < r.get('ts', 0) <= END]
    post = [r['m'] for r in postr]
    steps = (postr[-1]['ts'] - ENABLE) / 1e6 if postr else 0
    print(f'BUMP READ  pre {len(pre)} rows ({PRE_START/1e9:.3f}-{ENABLE/1e9:.3f}B), post {len(post)} rows, +{steps:.0f}M steps since enable')
    if not post:
        print('no post rows yet'); return
    if steps < 100:
        print('   (< +100M steps: PROVISIONAL, read the share again at 56.786B)')
    g = lambda ms, k: mean([m.get(k) for m in ms])
    flags = []

    # SHARE
    sh = g(post, BUMP)
    if sh is None:
        print('SHARE: key missing, is the reward live?'); return
    band = 'IN BAND' if 0.40 <= sh <= 1.50 else 'LOW (propose weight step up toward 50)' if sh < 0.40 else \
        'HIGH (report, ask)' if sh <= 4.0 else 'ALARM >4% (report at once, ask about revert)'
    print(f'\nSHARE  bump {sh:.3f}%  (target ~0.83)  -> {band}')
    print(f'       DemoReward share {g(post, DEMO):.2f}% (pre {g(pre, DEMO):.2f}), OffensiveDemo {g(post, ODEMO):.2f}% (pre {g(pre, ODEMO):.2f})')
    if sh > 1.5:
        flags.append(f'share {sh:.2f}% above band')
    n = len(post)
    if n >= 9:
        f, l = g(post[:n // 3], BUMP), g(post[-(n // 3):], BUMP)
        trend = l / f if f else float('inf')
        print(f'       first third {f:.3f}%  last third {l:.3f}%  ratio {trend:.2f}')
    else:
        trend = None

    # GUARDS
    print('\nGUARDS (post vs pre)')
    touch_fall = False
    for lab, key, thr in (('ball touch', 'Ball Touch Ratio', 0.9), ('aerial touch', 'Aerial Touch Ratio', 0.9), ('demo rate', 'Demo Rate', 0.9)):
        cells = []
        for m in MODES:
            k = f'Player {m}/{key}'
            a, b = g(post, k), g(pre, k)
            if a is None or not b:
                cells.append(f'{m} -'); continue
            ratio = a / b
            ok = ratio >= thr
            if lab == 'ball touch' and ratio < 0.95:
                touch_fall = True
            if not ok:
                flags.append(f'{lab} {m} {100*ratio:.0f}% of pre')
            cells.append(f'{m} {a:.5f} / {b:.5f} = {100*ratio:.0f}% {"ok" if ok else "BELOW GUARD"}')
        print(f'  {lab:13s}', ' | '.join(cells))
    bo = g(post, 'Player 1v1/Boost')
    print(f'  1v1 boost     {bo:.1f} (min 30) {"ok" if bo >= 30 else "BELOW GUARD"}  (pre {g(pre, "Player 1v1/Boost"):.1f})')
    if bo < 30:
        flags.append('1v1 boost < 30')
    for k in ('Player 1v1/Productive Wavedashes per Min 120Hz', 'Player 1v1/Mech/Flip Reset After Touch per Min 120Hz'):
        print(f'  {k.split("/",1)[1]:45s} post {g(post, k)} pre {g(pre, k)}')

    # GAUNTLET
    print('\nGAUNTLET NOT RETIRED averages (post vs pre; floors)')
    ret = json.load(open('/home/nhafe/pulsar2/RETIRED_SERVES.json'))
    bots = ['Nexto', 'Ripple', 'Fury', 'Megabyte', 'Dice', 'Pulsar2', 'ChronosV2', 'GalactusV2']

    def nr(r, i):
        w = d = gg = 0
        for b in bots:
            if (i + 1) in ret.get(b, []):
                continue
            v = r.get(b, {})
            if i:
                v = v.get(MODES[i], {})
            w += v.get('wins', 0); d += v.get('draws', 0); gg += v.get('games', 0)
        return 100.0 * (w + .5 * d) / gg if gg else None
    for kind, fn in LOGS.items():
        G = [json.loads(x) for x in open(f'{C}/{fn}')]
        a = [r for r in G if PRE_START < r['total_timesteps'] <= ENABLE]
        b = [r for r in G if ENABLE < r['total_timesteps'] <= END]
        cells = []
        for i, m in enumerate(MODES):
            pa, pb = mean([nr(r, i) for r in a]), mean([nr(r, i) for r in b])
            if pb is None:
                cells.append(f'{m} no post checks'); continue
            if len(b) < 5:
                cells.append(f'{m} {pb:.1f} (pre {pa:.1f}) too few checks to judge'); continue
            ok = pb >= FLOORS[kind][i] and (pa is None or pb >= pa - 3.0)
            if not ok:
                flags.append(f'gauntlet {kind} {m} {pb:.1f} (pre {pa:.1f}, floor {FLOORS[kind][i]})')
            cells.append(f'{m} {pb:.1f} (pre {pa:.1f}, floor {FLOORS[kind][i]}) {"ok" if ok else "CHECK"}')
        print(f'  {kind:8s} {len(b)} post checks (pre {len(a)}): ' + ' | '.join(cells))

    # FARM
    farm = trend is not None and trend > 1.5 and touch_fall
    print('\nFARM signature:', 'YES (share climbing AND ball touch falling) -> report at once' if farm else
          ('partial: ' + ('share climbing; ' if trend and trend > 1.5 else '') + ('touch falling; ' if touch_fall else '') + 'none both' if (trend and trend > 1.5) or touch_fall else 'no'))
    if farm:
        flags.append('FARM signature')
    print('NOT MEASURED here: bumps/min, mean value per bump, airborne-and-low fraction (farm line 40%).')
    print('\nVERDICT:', 'CLEAR' if not flags else 'CHECK')
    for f in flags:
        print('   -', f)
    print('Revert: comment out the BumpImpulseReward line in src/ExampleMain.cpp, rebuild, stop/start. The user decides.')


if __name__ == '__main__':
    main()
