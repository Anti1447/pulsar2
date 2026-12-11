import sys
# Possession farm signatures from recorder dumps (all steps of every game). Frame: we defend -y.
D=sys.argv[1]
def load(p):
    gs=[];c=None
    for l in open(p):
        if l.startswith('G,'):
            _,a,res,n=l.strip().split(','); c={'res':res,'rows':[]}; gs.append(c)
        else:
            parts=l.strip().split(';'); b=[float(x) for x in parts[0].split(',')]
            cars=[[float(x) for x in q.split(',')] for q in parts[1:]]
            c['rows'].append((b,cars))
    return gs
def dist(b,q): return ((q[1]-b[1])**2+(q[2]-b[2])**2+(q[3]-b[3])**2)**.5
for name in sys.argv[2:]:
    G=load(f'{D}/{name}.csv'); tot=far=near=hug=0; nearer=0; hover=0; run=0; hoverMax=0
    for g in G:
        run=0
        for b,cars in g['rows']:
            ours=[q for q in cars if int(q[0])==1 and not int(q[9])]; opp=[q for q in cars if int(q[0])==0 and not int(q[9])]
            if not ours or not opp: continue
            do=min(dist(b,q) for q in ours); dp=min(dist(b,q) for q in opp)
            sp=min(((q[4]**2+q[5]**2+q[6]**2)**.5) for q in ours)
            tot+=1
            far+= (do>2500 and dp<1000 and sp<600)            # parked far while they hold the ball
            nearer+= do<dp
            touch=any(int(q[10]) and int(q[0])==1 for q in cars)
            near_nt = do<600 and not touch
            run = run+1 if near_nt else 0
            hover += (run>90)                                 # 3 s next to the ball without touching
    print(f'{name}: steps {tot}, parked-far-while-they-hold {100*far/tot:.2f}%, nearer-to-ball-than-opponent {100*nearer/tot:.1f}%, hover>3s-no-touch {100*hover/tot:.2f}%')
