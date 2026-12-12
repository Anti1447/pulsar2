"""Builds the trainer's drill-bank files from a recorded bank and its replay results (docs/DRILL_BANK_CYCLE.md).
Keeps CONTESTED states (conceded in some but not all replays at fuzz scales 0 and 1) with at least MINSEC seconds of rewind, then splits by the
original GAME id: build half -> the file the trainer reads, held-out half -> a separate file the trainer NEVER reads (for measurement only).
usage: python3 -I bank_build.py <bank.txt> <replay.csv> <team size> <out_build.txt> <out_held.txt> [MINSEC=3]"""
import sys, collections
bank, replay, team, out_b, out_h = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4], sys.argv[5]
minsec = int(sys.argv[6]) if len(sys.argv) > 6 else 3
# 1. frames in the same order bank_replay.cpp / BankIO::Load index them (a frame needs 2*team car lines, half of them ours)
blocks, cur = [], None
def flush():
    global cur
    if cur and len(cur['cars']) == 2 * team and sum(1 for c in cur['cars'] if c.split(',')[1] == '1') == team: blocks.append(cur)
    cur = None
for line in open(bank):
    line = line.rstrip('\n')
    if line.startswith('B,'):
        flush(); t = line.split(','); cur = dict(game=int(t[1]), sec=int(t[2]), head=line, ball=None, cars=[])
    elif line.startswith('L,') and cur: cur['ball'] = line
    elif line.startswith('C,') and cur: cur['cars'].append(line)
flush()
# 2. contested = concede in 1..n-1 of the replays at scales 0 and 1
res = collections.defaultdict(list)
for l in open(replay):
    t = l.strip().split(',')
    if t[0] == 'R' and float(t[4]) in (0.0, 1.0): res[int(t[1])].append(t[6] == 'C')
build = held = 0
with open(out_b, 'w') as fb, open(out_h, 'w') as fh:
    for i, b in enumerate(blocks):
        v = res.get(i, [])
        if not v or not (0 < sum(v) < len(v)) or b['sec'] < minsec: continue
        side_build = ((b['game'] * 2654435761) >> 5) % 2 == 0
        f = fb if side_build else fh
        f.write(b['head'] + '\n' + b['ball'] + '\n' + '\n'.join(b['cars']) + '\n')
        build += side_build; held += not side_build
print(f'{len(blocks)} frames, contested with sec>={minsec}: build {build} -> {out_b}, held-out {held} -> {out_h}')
