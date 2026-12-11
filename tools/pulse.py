"""Read-only Pulsar3 status for periodic updates. usage: python3 tools/pulse.py"""
import glob
import json
import os
import re
import statistics
import time

P = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
C = P + '/build/checkpoints_pulsar3'


def trainer_up():
    for p in glob.glob('/proc/[0-9]*/exe'):
        try:
            if os.readlink(p).startswith(P + '/build/GigaLearnBot'):
                return True
        except OSError:
            pass
    return False


path = os.path.realpath(P + '/run_logs/latest.log')
with open(path, errors='replace') as f:
    lines = f.read().splitlines()


def numbers(key):
    return [float(l.split(':')[-1].replace(',', '')) for l in lines if l.startswith(key)]


speed, steps = numbers('Overall Steps/Second'), numbers('Total Timesteps')
print(time.strftime('%H:%M'), 'up' if trainer_up() else 'DOWN', 'log', os.path.basename(path))
print(f'steps {steps[-1] / 1e9:.3f}B  speed median(last 150) {statistics.median(speed[-150:]):.0f}  '
      f'last 10 {statistics.median(speed[-10:]):.0f}  crashes {sum("CRASH: exit" in l for l in lines)}')
print('light mode share:', open(C + '/THROTTLE').read().strip() if os.path.exists(C + '/THROTTLE') else 'off (full speed)')
m = json.load(open(C + '/metrics_latest.json'))['m']
pick = lambda k: round(m[k], 4) if k in m else None
print('entropy', pick('Policy Entropy'), 'KL', pick('Mean KL Divergence'), 'car speed', pick('Player/Speed'))
history = []
for line in open(C + '/metrics.jsonl'):
    try:
        history.append(json.loads(line))
    except ValueError:
        pass
# Top 5 rewards by share of the total reward size (user request 2026-11-28): mean of the last 30 rows against the 150 before
def reward_name(key):
    raw = key.split('/', 1)[1]
    if 'PlayerEventState' in raw:
        event = re.search(r'PlayerEventState\d+([A-Za-z]+?)EE', raw)
        return f'event:{event.group(1)}' if event else raw
    name = re.match(r'N4RLGC\d+(\w+)E$', raw)
    return name.group(1).removesuffix('Reward') if name else raw
def share_mean(key, rows):
    values = [r['m'][key] for r in rows if key in r['m']]
    return sum(values) / len(values) if values else float('nan')
shares = {k: share_mean(k, history[-30:]) for k in m if k.startswith('Reward Share %/')}
for k in sorted((k for k in shares if shares[k] == shares[k]), key=lambda k: -shares[k])[:5]:
    print(f'TOP5 {reward_name(k)}: last 30 rows {shares[k]:.1f}% | 150 before {share_mean(k, history[-180:-30]):.1f}%')
for key in ('Rating/1v1', 'Rating/2v2', 'Rating/3v3', 'Player/Speed', 'Ref/Share'):
    values = [r['m'][key] for r in history if key in r['m']]
    if values:
        print(f'{key}: latest row {values[-1]:.4g}  mean of last 6 {sum(values[-6:]) / len(values[-6:]):.4g}')
# Play style (user request): single readings swing a lot, so compare the mean of the last 30 rows with the 150 before them
PLAY = (('speed', 'Player/Speed', 1), ('speed to ball', 'Player/Speed Towards Ball', 1), ('avg boost', 'Player/Boost', 1),
        ('touch height', 'Player/Touch Height', 1), ('in air %', 'Player/In Air Ratio', 100), ('ball touch %', 'Player/Ball Touch Ratio', 100),
        ('aerial touch %', 'Player/Aerial Touch Ratio', 100), ('goal speed', 'Game/Goal Speed', 1), ('demo rate x1e5', 'Player/Demo Rate', 1e5),
        ('flip reset %', 'FlipReset/Any Rate', 100))
for label, key, scale in PLAY:
    values = [r['m'][key] * scale for r in history if key in r['m']]
    if len(values) >= 180:
        now, before = sum(values[-30:]) / 30, sum(values[-180:-30]) / 150
        print(f'PLAY {label}: last 30 rows {now:.4g} | 150 before {before:.4g}')
# Per game mode (2026-11-29): mean of the last 30 rows that carry the keys (they start at 15.60B)
for label, key, scale in (('boost', 'Boost', 1), ('under 10 boost %', 'Under 10 Boost Ratio', 100), ('speed', 'Speed', 1), ('speed to ball', 'Speed Towards Ball', 1),
                          ('in air %', 'In Air Ratio', 100), ('ball touch %', 'Ball Touch Ratio', 100), ('aerial touch %', 'Aerial Touch Ratio', 100),
                          ('touch height', 'Touch Height', 1), ('demo rate x1e5', 'Demo Rate', 1e5)):
    cells = []
    for mode in ('1v1', '2v2', '3v3'):
        values = [r['m'][f'Player {mode}/{key}'] * scale for r in history if f'Player {mode}/{key}' in r['m']][-30:]
        if values:
            cells.append(f'{mode} {sum(values) / len(values):.4g} ({len(values)} rows)')
    if cells:
        print(f'MODE {label}: ' + ' | '.join(cells))
# Dodge (flip) telemetry and teammate bumps (2026-12-01): rates are per player-step, x1800 = per minute at tickSkip 4. Mean of the last 30 rows that carry the keys.
def avg30(key, scale=1):
    values = [r['m'][key] * scale for r in history if key in r['m']][-30:]
    return (sum(values) / len(values), len(values)) if values else (None, 0)
for label, suffix, scale in (('dodges per min', 'Dodge Rate', 1800), ('  at boost under 10', 'Dodge Rate Boost Under 10', 1800), ('  at boost 10-50', 'Dodge Rate Boost 10 to 50', 1800),
                             ('  at boost over 50', 'Dodge Rate Boost Over 50', 1800), ('  far from ball share %', 'Dodge Far From Ball Share', 100), ('  speed gain uu/s', 'Dodge Speed Gain', 1),
                             ('  on ground share %', 'Dodge On Ground Share', 100), ('teammate bumps per min', 'Team Bump Rate', 1800)):
    cells = []
    for mode in ('1v1', '2v2', '3v3'):
        v, n = avg30(f'Player {mode}/{suffix}', scale)
        if v is not None:
            cells.append(f'{mode} {v:.4g}')
    if cells:
        print(f'DODGE {label}: ' + ' | '.join(cells))
# Watch-only short goal critic against the long one: mean of the last 30 rows
for name in ('GoalCritic', 'GoalCriticShort'):
    for panel in ('Value-Outcome Corr', 'Adv-Outcome Corr', 'Explained Variance'):
        values = [r['m'][f'{name}/{panel}'] for r in history if f'{name}/{panel}' in r['m']][-30:]
        if values:
            print(f'CRITIC {name} {panel}: mean of last {len(values)} rows {sum(values) / len(values):.3f}')
rows = [json.loads(l) for l in open(C + '/GAUNTLET_LOG.jsonl')]
four = ['Nexto', 'GalactusV2', 'ChronosV2', 'Dice']
everyone = four + ['Pulsar2']


def pct(subset, bots, mode=None):
    won = games = 0
    for r in subset:
        for b in bots:
            v = r.get(b, {})
            v = v.get(mode, {}) if mode else v
            won += v.get('wins', 0)
            games += v.get('games', 0)
    return round(100 * won / games, 1) if games else None


# Nexto first (user preference): wins-draws-losses and goals-free win share per mode, with longer windows because one check is noisy
for label, subset in (('latest', rows[-1:]), ('last 8', rows[-8:]), ('8 before', rows[-16:-8]), ('last 40', rows[-40:])):
    n = [r['Nexto'] for r in subset if 'Nexto' in r]
    w, d, l, g = (sum(x.get(k, 0) for x in n) for k in ('wins', 'draws', 'losses', 'games'))
    print(f"NEXTO {label} @{subset[-1]['total_timesteps'] / 1e9:.3f}B: 1v1 {pct(subset, ['Nexto'])}% ({w}W {d}D {l}L of {g})"
          f" | 2v2 {pct(subset, ['Nexto'], '2v2')}% | 3v3 {pct(subset, ['Nexto'], '3v3')}%")
for label, subset in (('latest', rows[-1:]), ('last 4', rows[-4:]), ('4 before', rows[-8:-4])):
    print(f"gauntlet {label} @{subset[-1]['total_timesteps'] / 1e9:.3f}B: 1v1 four {pct(subset, four)} | Pulsar2 {pct(subset, ['Pulsar2'])}"
          f" | 2v2 {pct(subset, everyone, '2v2')} | 3v3 {pct(subset, everyone, '3v3')}")
    # Ripple and Fury joined the gauntlet 2026-12-01 (docs/NEW_OPPONENTS.md); kept apart so the lines above stay comparable with earlier checks
    for bot in ('Ripple', 'Fury', 'Megabyte'):
        have = [r for r in subset if bot in r]
        if have:
            print(f"gauntlet {label} {bot} ({len(have)} checks): 1v1 {pct(have, [bot])} | 2v2 {pct(have, [bot], '2v2')} | 3v3 {pct(have, [bot], '3v3')}")
st = os.statvfs('/home')
print('disk free GB', round(st.f_bavail * st.f_frsize / 1e9), '| GPU',
      os.popen('/usr/lib/wsl/lib/nvidia-smi --query-gpu=memory.used,utilization.gpu,temperature.gpu --format=csv,noheader').read().strip())
for l in lines[::-1]:
    if l.startswith('GPU/Peak Reserved GB'):
        print(l)
        break
