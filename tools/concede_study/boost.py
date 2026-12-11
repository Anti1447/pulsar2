import sys, statistics as st
D=sys.argv[1]
def load(p):
    gs=[];c=None
    for l in open(p):
        if l.startswith('G,'):
            _,a,res,n=l.strip().split(','); c={'res':res,'n':int(n),'b':[],'o':[]}; gs.append(c)
        else:
            parts=l.strip().split(';'); 
            cars=[[float(x) for x in q.split(',')] for q in parts[1:]]
            ours=[q for q in cars if int(q[0])==1]; opp=[q for q in cars if int(q[0])==0]
            c['b'].append((st.mean(q[7] for q in ours), st.mean(q[7] for q in opp), st.mean(q[5] if False else (q[4]**2+q[5]**2+q[6]**2)**.5 for q in ours), st.mean((q[4]**2+q[5]**2+q[6]**2)**.5 for q in opp)))
    return gs
for name in sys.argv[2:]:
    G=load(f'{D}/{name}.csv'); print('==',name)
    for res in ('conceded','scored'):
        S=[g for g in G if g['res']==res and len(g['b'])>150]
        def at(g,s): i=max(len(g['b'])-1-int(s*30),0); return g['b'][i]
        row=[]
        for s in (0,2,5,10):
            row.append(f"{s}s before: our boost {st.mean(at(g,s)[0] for g in S):.0f} their {st.mean(at(g,s)[1] for g in S):.0f}")
        mean_all=st.mean(st.mean(x[0] for x in g['b']) for g in S)
        print(f' {res} (n={len(S)}): '+' | '.join(row)+f' | game-average our boost {mean_all:.0f}')
        print(f'   speed 2s before: ours {st.mean(at(g,2)[2] for g in S):.0f} theirs {st.mean(at(g,2)[3] for g in S):.0f}')
