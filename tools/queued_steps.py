#!/usr/bin/env python3
"""Queued steps after the BoostPotential cut (user-directed 2026-12-07), each 0.5B after the previous restart:
  step 1: MatchLike starts, 10% of resets from Random (tools/queued_matchlike_edit.py)
  step 2: WavedashChain 10 -> 15
  step 3: WallPinch     15 -> 22.5
Each step: check the hold conditions, edit, rebuild, stop (saves a checkpoint), wait, start, log the change.

Hold conditions (HOLD = change nothing, exit, report). One lever at a time, so a step never lands on a failing one:
  - the boost cut did not complete (its status is anything other than DONE)
  - the kickoff not-retired average over checks since the previous change is below 47.2 / 44.0 / 36.7 (needs >= 2 checks)
  - the boost cut's own revert condition (1v1 or 3v3 average boost down >10%, or under-10 ratio up >10%,
    since the boost cut vs 43.051B up to the boost cut)
  - the engine guard: random-start not-retired average since the 0.4.0 switch below 38.9 / 36.5 / 32.5
Status: run_logs/queued_steps.status (one line), trail: run_logs/queued_steps.log. --check evaluates once and prints.
"""
import json, os, re, subprocess, sys, time

ROOT = '/home/nhafe/pulsar2'
C = f'{ROOT}/build/checkpoints_pulsar3'
STATUS_FILE = f'{ROOT}/run_logs/queued_steps.status'
LOG_FILE = f'{ROOT}/run_logs/queued_steps.log'
BOOST_STATUS = f'{ROOT}/run_logs/queued_boost_cut.status'
SWITCH = 43.0513e9
GAP = 0.5e9
KICK_LIM = (47.2, 44.0, 36.7)
RAND_LIM = (38.9, 36.5, 32.5)  # engine guard, random-start not-retired AVERAGE since the switch (user 2026-12-07: average, not any single check)
BOTS = ['Nexto', 'Ripple', 'Fury', 'Megabyte', 'Dice', 'Pulsar2', 'ChronosV2', 'GalactusV2']
MODES = (('1v1', 1), ('2v2', 2), ('3v3', 3))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import queued_matchlike_edit

STEPS = [
    dict(name='MatchLike starts 10% from Random',
         apply=queued_matchlike_edit.apply,
         logfile=f'{ROOT}/docs/SMART_RANDOM_STATE.md',
         log='\n## 11. Deployed (2026-12-07, auto-applied at ~{ts}B)\n\n'
             'Wired by tools/queued_steps.py 0.5B after the BoostPotential cut (user: "queue it after the boost cut"; viewer sign-off waived). '
             'Pulsar3, same-size teams: 10% of resets from Random (0.2375 -> 0.1375), section 5 weights, one slice per family. '
             'Pre-registration (section 9): 3v3 random-start non-retired average over the 5 checks after at least +3 over the 5 before, 1v1 and 2v2 not below -2; '
             'kickoff non-retired not down more than 3 in any mode; touches >= 90% of baseline. Revert: matchLikeShare 0.f.\n'),
    dict(name='WavedashChain 10 -> 15',
         old='WavedashTickProbe::enabled), TEAM_SPIRIT), 10.f }, /* 2026-12-06 evening',
         new='WavedashTickProbe::enabled), TEAM_SPIRIT), 15.f }, /* 2026-12-07 user-directed, auto-applied 0.5B after the MatchLike step: 10 -> 15 (revert 10.f); 2026-12-06 evening',
         log='2026-12-07 | **WavedashChain 10 -> 15** (+50%) in `BuildRewardsPulsar3` (user-directed, auto-applied by tools/queued_steps.py at ~{ts}B, 0.5B after the MatchLike step). '
             '120 Hz wavedashes were -13% and chain share -12 to -17% on 0.4.0. | Hypothesis: chain share and productive wavedashes recover toward the pre-switch rate; '
             'WavedashChain share stays small (~0.1%). Revert (10.f) if chain share does not rise, or the kickoff not-retired average falls below 47.2 / 44.0 / 36.7. | pending\n'),
    dict(name='WallPinch 15 -> 22.5',
         old='{ new ZeroSumReward(new WallPinchReward(), TEAM_SPIRIT), 15.f },',
         new='{ new ZeroSumReward(new WallPinchReward(), TEAM_SPIRIT), 22.5f }, /* 2026-12-07 user-directed, auto-applied 0.5B after the WavedashChain step: 15 -> 22.5 (revert 15.f) */',
         log='2026-12-07 | **WallPinch 15 -> 22.5** (+50%) in `BuildRewardsPulsar3` (user-directed, auto-applied by tools/queued_steps.py at ~{ts}B, 0.5B after the WavedashChain step). '
             'Pinch re-score: good pinches +10 / +1 / +8% over baseline, reward share 0.86%. | Hypothesis: side-wall / corner good pinches rise faster than all pinches; '
             'pinch share stays under ~1.5%. Revert (15.f) if all pinches rise without good pinches, goal share falls, or the kickoff not-retired average falls below 47.2 / 44.0 / 36.7. | pending\n'),
]


def log(msg, status=None):
    line = f'{time.strftime("%Y-%m-%d %H:%M:%S")} {msg}'
    with open(LOG_FILE, 'a') as f: f.write(line + '\n')
    if status:
        with open(STATUS_FILE, 'w') as f: f.write(f'{status} | {line}\n')
    print(line, flush=True)


def status(s):
    with open(STATUS_FILE, 'w') as f: f.write(f'{s} | {time.strftime("%H:%M")}\n')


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


def hold_reasons(since, boost_t0):
    ret = json.load(open(f'{ROOT}/RETIRED_SERVES.json'))
    fails, notes = [], []
    kick = [json.loads(x) for x in open(f'{C}/GAUNTLET_LOG.jsonl')]
    kick = [r for r in kick if r['total_timesteps'] > since]
    if len(kick) < 2: fails.append(f'only {len(kick)} kickoff checks since the last change (need 2)')
    else:
        for i, (m, n) in enumerate(MODES):
            avg = sum(nr_share(r, m, n, ret) for r in kick) / len(kick)
            notes.append(f'kick {m} {avg:.1f}')
            if not avg >= KICK_LIM[i]: fails.append(f'kickoff {m} avg {avg:.1f} < {KICK_LIM[i]}')
    rnd = [json.loads(x) for x in open(f'{C}/GAUNTLET_RANDOM_LOG.jsonl')]
    rnd = [r for r in rnd if r['total_timesteps'] > SWITCH]
    if rnd:
        for i, (m, n) in enumerate(MODES):
            avg = sum(nr_share(r, m, n, ret) for r in rnd) / len(rnd)
            notes.append(f'random {m} {avg:.1f}')
            if not avg >= RAND_LIM[i]: fails.append(f'random-start {m} avg since switch {avg:.1f} < {RAND_LIM[i]}')
    rows = []
    for l in open(f'{C}/metrics.jsonl'):
        try: rows.append(json.loads(l))
        except Exception: pass
    def a(lo, hi, k):
        v = [r['m'][k] for r in rows if lo <= r['ts'] < hi and isinstance(r['m'].get(k), (int, float))]
        return sum(v) / len(v) if v else float('nan')
    for m in ('1v1', '3v3'):
        p, q = a(SWITCH, boost_t0, f'Player {m}/Boost'), a(boost_t0, 1e12, f'Player {m}/Boost')
        notes.append(f'{m} boost {(q-p)/p*100:+.0f}%')
        if not (q - p) / p > -0.10: fails.append(f'{m} average boost {(q-p)/p*100:+.0f}% (limit -10%)')
        p, q = a(SWITCH, boost_t0, f'Player {m}/Under 10 Boost Ratio'), a(boost_t0, 1e12, f'Player {m}/Under 10 Boost Ratio')
        if not (q - p) / p < 0.10: fails.append(f'{m} under-10 boost ratio {(q-p)/p*100:+.0f}% (limit +10%)')
    return fails, notes


def restart_with(step, ts_now):
    path = f'{ROOT}/src/ExampleMain.cpp'
    src = open(path).read()
    try:
        if 'apply' in step: new_src = step['apply'](src)
        elif src.count(step['old']) != 1: raise ValueError(f'expected exactly one source line, found {src.count(step["old"])}')
        else: new_src = src.replace(step['old'], step['new'])
    except Exception as e:
        log(f'ABORT {step["name"]}: {e}; nothing changed', 'ABORTED'); return None
    open(path, 'w').write(new_src)
    log(f'{step["name"]}: source edited; building', 'BUILDING')
    b = subprocess.run(['nice', '-n', '10', 'cmake', '--build', 'build', '-j8'], cwd=ROOT, capture_output=True, text=True)
    if b.returncode != 0:
        open(path, 'w').write(src)
        log(f'ABORT {step["name"]}: build failed, edit reverted, trainer untouched. Tail:\n' + b.stdout[-1500:] + b.stderr[-1500:], 'ABORTED'); return None
    if not trainer_pids():
        open(path, 'w').write(src)
        log(f'ABORT {step["name"]}: trainer not running (someone stopped it); edit reverted (binary in build/ has the new weight until the next build)', 'ABORTED'); return None
    log(f'{step["name"]}: build OK; stopping trainer (saves a checkpoint)', 'STOPPING')
    subprocess.run(['../tools/run_trainer.sh', '--stop'], cwd=f'{ROOT}/build')
    t0 = time.time()
    while trainer_pids() and time.time() - t0 < 1800: time.sleep(5)
    if trainer_pids():
        log(f'ABORT {step["name"]}: trainer still running 30 min after --stop; not starting a second instance', 'ABORTED'); return None
    subprocess.run(['../tools/run_trainer.sh', '--detach', '--', './GigaLearnBot', '--pulsar3'], cwd=f'{ROOT}/build')
    t0 = time.time()
    while not trainer_pids() and time.time() - t0 < 300: time.sleep(5)
    if not trainer_pids():
        log(f'ERROR {step["name"]}: trainer did not come back within 5 min; check run_logs/latest.log', 'START_FAILED'); return None
    ts = latest_ts()
    with open(step.get('logfile', f'{ROOT}/docs/REWARD_CHANGE_LOG.md'), 'a') as f:
        f.write(step['log'].format(ts=f'{ts/1e9:.3f}'))
    log(f'{step["name"]}: DONE, trainer restarted (pid {trainer_pids()}) at ~{ts/1e9:.3f}B; change log appended', 'STEP_DONE')
    return ts


def boost_state():
    try: s = open(BOOST_STATUS).read()
    except OSError: return 'MISSING', None
    head = s.split('|')[0].strip()
    m = re.search(r'at ~([0-9.]+)B with BoostPotential', s)
    return head, (float(m.group(1)) * 1e9 if m else None)


def main():
    check_only = '--check' in sys.argv
    if check_only:
        head, t0 = boost_state()
        print(f'boost cut status {head}, t0 {t0}')
        if t0: print(hold_reasons(t0, t0))
        else: print('preview vs switch (as if the cut were now):', hold_reasons(SWITCH, latest_ts() - 0.1e9))
        return
    log('armed: waiting for the boost cut to finish', 'WAITING_BOOST')
    while True:
        head, boost_t0 = boost_state()
        if head == 'DONE' and boost_t0: break
        if head not in ('WAITING', 'BUILDING', 'STOPPING', 'STARTING', 'MISSING'):
            log(f'HOLD: boost cut ended as {head}; neither step applied', 'HELD'); return
        time.sleep(120)
    since = boost_t0
    log(f'boost cut in effect from {boost_t0/1e9:.3f}B')
    for i, step in enumerate(STEPS):
        target = since + GAP
        while True:
            try:
                ts = latest_ts()
                if ts >= target:
                    fails, notes = hold_reasons(since, boost_t0)
                    break
            except Exception as e:
                log(f'read error (retrying): {e}')
            try: status(f'WAITING step {i+1}/{len(STEPS)} {step["name"]}: ts {latest_ts()/1e9:.3f}B, fires at {target/1e9:.3f}B')
            except Exception: pass
            time.sleep(120)
        if fails:
            log(f'HOLD before {step["name"]}: ' + '; '.join(fails) + ' | remaining steps not applied', 'HELD'); return
        log(f'{step["name"]}: trigger at {ts/1e9:.3f}B, checks OK ({"; ".join(notes)})')
        new_ts = restart_with(step, ts)
        if new_ts is None: return
        since = new_ts
    log('ALL STEPS DONE', 'ALL_DONE')


if __name__ == '__main__':
    main()
