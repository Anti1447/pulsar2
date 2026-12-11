#!/usr/bin/env python3
"""One-shot queued change (user-approved 2026-12-07): BoostPotential 30 -> 22.5 in BuildRewardsPulsar3,
applied automatically once the RocketSim 0.4.0 engine read has settled.

Waits until BOTH:  latest Total Timesteps >= TRIGGER_TS  AND  >= MIN_RANDOM random-start checks since the switch.
Then checks the engine-switch guard. If any guard fails, it changes NOTHING and exits (status GUARD_FAILED).
Otherwise: edit the weight, rebuild build/, stop the trainer (run_trainer.sh --stop saves a checkpoint),
wait for exit, start it again with the standard Pulsar3 command, log the change.
Status goes to STATUS_FILE (one line, overwritten) and the full trail to LOG_FILE.
Pass --check to evaluate once and print, changing nothing.
"""
import json, os, re, subprocess, sys, time

ROOT = '/home/nhafe/pulsar2'
C = f'{ROOT}/build/checkpoints_pulsar3'
STATUS_FILE = f'{ROOT}/run_logs/queued_boost_cut.status'
LOG_FILE = f'{ROOT}/run_logs/queued_boost_cut.log'
CUT = 43.0513e9                  # engine switch
PRE = (42.914e9, 43.047e9)       # pre-switch window for the touch guard
TRIGGER_TS = 43.4e9
MIN_RANDOM = 3
KICK_LIM = (47.2, 44.0, 36.7)
RAND_LIM = (38.9, 36.5, 32.5)
OLD = '{ new ZeroSumReward(new BoostPotentialReward(gamma, /*linearBoost=*/true), 0.2f), 30.f },'
NEW = ('{ new ZeroSumReward(new BoostPotentialReward(gamma, /*linearBoost=*/true), 0.2f), 22.5f }, '
       '/* 2026-12-07 user-directed: 30 -> 22.5 (-25%; boost habits flat since 38B, boost terms ~31% of credit vs Goal 12%; revert: 30.f) */')
BOTS = ['Nexto', 'Ripple', 'Fury', 'Megabyte', 'Dice', 'Pulsar2', 'ChronosV2', 'GalactusV2']
MODES = (('1v1', 1), ('2v2', 2), ('3v3', 3))


def log(msg, status=None):
    line = f'{time.strftime("%Y-%m-%d %H:%M:%S")} {msg}'
    with open(LOG_FILE, 'a') as f: f.write(line + '\n')
    if status:
        with open(STATUS_FILE, 'w') as f: f.write(f'{status} | {line}\n')
    print(line, flush=True)


def latest_ts():
    m = json.load(open(f'{C}/metrics_latest.json')); m = m.get('m', m)
    return m.get('Total Timesteps', 0)


def trainer_pids():
    out = []
    for p in os.listdir('/proc'):
        if p.isdigit():
            try:
                if os.readlink(f'/proc/{p}/exe').replace(' (deleted)', '').endswith('build/GigaLearnBot'): out.append(int(p))
            except OSError: pass
    return out


def nr_share(r, m, n, ret):
    w = d = g = 0
    for b in BOTS:
        if n in ret.get(b, []): continue
        v = r.get(b, {}); v = v if m == '1v1' else v.get(m, {})
        w += v.get('wins', 0); d += v.get('draws', 0); g += v.get('games', 0)
    return 100 * (w + .5 * d) / g if g else float('nan')


def guard():
    ret = json.load(open(f'{ROOT}/RETIRED_SERVES.json'))
    fails, notes = [], []
    kick = [json.loads(x) for x in open(f'{C}/GAUNTLET_LOG.jsonl')]
    kick = [r for r in kick if r['total_timesteps'] > CUT]
    rand = [json.loads(x) for x in open(f'{C}/GAUNTLET_RANDOM_LOG.jsonl')]
    rand = [r for r in rand if r['total_timesteps'] > CUT]
    for i, (m, n) in enumerate(MODES):
        avg = sum(nr_share(r, m, n, ret) for r in kick) / len(kick) if kick else float('nan')
        notes.append(f'kick {m} {avg:.1f}')
        if not avg >= KICK_LIM[i]: fails.append(f'kickoff {m} avg {avg:.1f} < {KICK_LIM[i]}')
        for r in rand:
            s = nr_share(r, m, n, ret)
            if not s >= RAND_LIM[i]: fails.append(f'random {r["total_timesteps"]/1e9:.3f}B {m} {s:.1f} < {RAND_LIM[i]}')
    rows = []
    for l in open(f'{C}/metrics.jsonl'):
        try: rows.append(json.loads(l))
        except Exception: pass
    def a(lo, hi, k):
        v = [r['m'][k] for r in rows if lo <= r['ts'] < hi and isinstance(r['m'].get(k), (int, float))]
        return sum(v) / len(v) if v else float('nan')
    for m, _ in MODES:
        for k in ('Ball Touch Ratio', 'Aerial Touch Ratio'):
            key = f'Player {m}/{k}'; p, q = a(*PRE, key), a(CUT, 1e12, key)
            ch = (q - p) / p * 100
            if not ch > -15: fails.append(f'{m} {k} {ch:+.0f}%')
    return fails, notes, len(rand)


def apply():
    path = f'{ROOT}/src/ExampleMain.cpp'
    src = open(path).read()
    if src.count(OLD) != 1:
        log(f'ABORT: expected exactly one BoostPotential 30 line, found {src.count(OLD)}; nothing changed', 'ABORTED'); return
    open(path, 'w').write(src.replace(OLD, NEW))
    log('edited ExampleMain.cpp: BoostPotential 30 -> 22.5; building', 'BUILDING')
    b = subprocess.run(['nice', '-n', '10', 'cmake', '--build', 'build', '-j8'], cwd=ROOT, capture_output=True, text=True)
    if b.returncode != 0:
        open(path, 'w').write(src)
        log('ABORT: build failed, source edit reverted; trainer untouched. Tail:\n' + b.stdout[-1500:] + b.stderr[-1500:], 'ABORTED'); return
    if not trainer_pids():
        log('ABORT: trainer not running at restart time (someone stopped it); source edited and built, NOT started', 'ABORTED'); return
    log('build OK; stopping trainer (saves a checkpoint)', 'STOPPING')
    subprocess.run(['../tools/run_trainer.sh', '--stop'], cwd=f'{ROOT}/build')
    t0 = time.time()
    while trainer_pids() and time.time() - t0 < 1800: time.sleep(5)
    if trainer_pids():
        log('ABORT: trainer still running 30 min after --stop; not starting a second instance', 'ABORTED'); return
    log(f'trainer stopped after {time.time()-t0:.0f}s; starting', 'STARTING')
    subprocess.run(['../tools/run_trainer.sh', '--detach', '--', './GigaLearnBot', '--pulsar3'], cwd=f'{ROOT}/build')
    t0 = time.time()
    while not trainer_pids() and time.time() - t0 < 300: time.sleep(5)
    if not trainer_pids():
        log('ERROR: trainer did not come back within 5 min after start; check run_logs/latest.log', 'START_FAILED'); return
    ts = latest_ts()
    with open(f'{ROOT}/docs/REWARD_CHANGE_LOG.md', 'a') as f:
        f.write(f'2026-12-07 | **BoostPotential 30 -> 22.5** (-25%) in `BuildRewardsPulsar3` (user-directed, auto-applied by tools/queued_boost_cut.py at ~{ts/1e9:.3f}B after the 0.4.0 engine guard passed). '
                'Boost habits flat 38B-43.2B (avg boost ~32 / ~27.5, collected ~400/min) while the four boost terms took ~31% of credit vs Goal 12%. '
                '| Hypothesis: BoostPotential share ~19.5 -> ~14.5%, goal and ball-term shares rise, gauntlet wins hold. Revert (30.f) if 1v1 or 3v3 average boost drops >10%, '
                'Under 10 Boost Ratio rises >10%, or the kickoff not-retired average falls below 47.2 / 44.0 / 36.7 (baseline: since 43.051B). | pending\n')
    log(f'DONE: trainer restarted (pid {trainer_pids()}) at ~{ts/1e9:.3f}B with BoostPotential 22.5; change log appended', 'DONE')


def main():
    check_only = '--check' in sys.argv
    if not check_only: log(f'armed: waiting for ts >= {TRIGGER_TS/1e9:.1f}B and >= {MIN_RANDOM} random checks since the switch', 'WAITING')
    while True:
        try:
            ts = latest_ts(); fails, notes, nrand = guard()
        except Exception as e:
            if check_only: raise
            log(f'read error (retrying): {e}'); time.sleep(120); continue
        if check_only:
            print(f'ts {ts/1e9:.3f}B random checks {nrand} | {"; ".join(notes)} | guard fails: {fails or "none"}'); return
        if ts >= TRIGGER_TS and nrand >= MIN_RANDOM:
            if fails:
                log('GUARD FAILED, boost cut NOT applied: ' + '; '.join(fails), 'GUARD_FAILED'); return
            log(f'trigger met at {ts/1e9:.3f}B, {nrand} random checks, guard OK ({"; ".join(notes)})')
            apply(); return
        with open(STATUS_FILE, 'w') as f:
            f.write(f'WAITING | {time.strftime("%H:%M")} ts {ts/1e9:.3f}B, random checks {nrand}/{MIN_RANDOM}, guard fails now: {len(fails)}\n')
        time.sleep(120)


if __name__ == '__main__':
    main()
