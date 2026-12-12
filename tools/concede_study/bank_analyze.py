"""Reads bank_replay.cpp output (rows R,frame,game,sec,scale,rep,res,steps) and answers three questions:
 1. Fuzz size: concede rate by fuzz scale (per sec-before). The right scale is the largest one whose concede rate is still within
    TOL points of the unfuzzed replay (scale 0): the situation is still recognisably the same one.
 2. Filter: a state is UNWINNABLE when it conceded in every one of its replays at scale 0 AND at the chosen scale; a state is EASY when
    it never concedes (it was a bot-specific fluke); the kept set is everything else.
 3. Split: build / held-out by GAME id (so every frame of one lost game sits on one side), parity of a hash of the game id.
usage: python3 -I bank_analyze.py replay.csv [TOL=8] [out_keep.txt]"""
import sys, collections
path = sys.argv[1]; TOL = float(sys.argv[2]) if len(sys.argv) > 2 else 8.0
rows = []
for l in open(path):
    t = l.strip().split(',')
    if t[0] == 'R': rows.append(dict(frame=int(t[1]), game=int(t[2]), sec=int(t[3]), scale=float(t[4]), rep=int(t[5]), res=t[6], steps=int(t[7])))
by = collections.defaultdict(list)
for r in rows: by[(r['sec'], r['scale'])].append(r['res'] == 'C')
print(f'{len(rows)} replays')
print('concede rate % (n) by seconds-before and fuzz scale:')
scales = sorted({r['scale'] for r in rows})
print('  sec ' + ''.join(f'  scale {s:g}'.rjust(16) for s in scales))
for sec in sorted({r['sec'] for r in rows}):
    print(f'  {sec}   ' + ''.join(f'{100*sum(by[(sec,s)])/max(1,len(by[(sec,s)])):9.1f} ({len(by[(sec,s)])})'.rjust(16) for s in scales))
tot = {s: [x for (sec, sc), v in by.items() if sc == s for x in v] for s in scales}
base = 100 * sum(tot[0.0]) / max(1, len(tot[0.0])) if 0.0 in tot else None
print('all secs: ' + ', '.join(f'scale {s:g}: {100*sum(tot[s])/len(tot[s]):.1f}%' for s in scales))
chosen = 0.0
if base is not None:
    for s in scales:
        if abs(100 * sum(tot[s]) / len(tot[s]) - base) <= TOL: chosen = s
print(f'chosen fuzz scale (largest within {TOL} points of unfuzzed {base:.1f}%): {chosen:g}')
perframe = collections.defaultdict(lambda: collections.defaultdict(list))
meta = {}
for r in rows:
    perframe[r['frame']][r['scale']].append(r['res'] == 'C'); meta[r['frame']] = (r['game'], r['sec'])
keep, unwin, easy = [], 0, 0
for fr, d in perframe.items():
    a = d.get(0.0, []); b = d.get(chosen, [])
    if a and b and all(a) and all(b): unwin += 1; continue
    if a and b and not any(a) and not any(b): easy += 1; continue
    keep.append(fr)
print(f'states {len(perframe)}: unwinnable {unwin}, never-concede {easy}, kept {len(keep)}')
build = [f for f in keep if (meta[f][0] * 2654435761 >> 5) % 2 == 0]; held = [f for f in keep if f not in set(build)]
print(f'split by game id: build {len(build)}, held-out {len(held)}')
if len(sys.argv) > 3:
    with open(sys.argv[3], 'w') as o:
        for f in build: o.write(f'{f},build\n')
        for f in held: o.write(f'{f},held\n')
