import subprocess, math, json, statistics as st
SEA=None
import re
SEA=float(re.search(r'kSeaLevel\s*=\s*([-\d.]+)', open('/home/mpt/git/lanterns-reach/src/cartographer/terra_toy.h').read()).group(1))
places={'mountains':('01M9N6VRF00QFP59ZJ7EM5Q9WH',-119613561.9,485084345.6),
        'ground-3d':('01M9N6XMC0MY4VZ3EWDP56B229',-508492483.8,-97106744.0),
        'far-field':('01M9N8NPZVA756HVM63HKC42RN',-934699316.2,660644754.7)}
R=2000; S=100; T='/home/mpt/git/lanterns-reach/scenarios/terrain'
for name,(seed,cx,cy) in places.items():
    pts=[(i*S, j*S) for j in range(-R//S, R//S+1) for i in range(-R//S, R//S+1) if math.hypot(i*S,j*S)<=R]
    args=[]
    for x,y in pts: args+=[f'{cx+x:.1f}', f'{cy+y:.1f}']
    out=subprocess.run(['./build-release/beacon_tests','--standing-height',seed]+args,capture_output=True,text=True).stdout.split('\n')
    h={}
    for (x,y),line in zip(pts,out): h[(x,y)]=float(line.split()[2])
    land={k:v for k,v in h.items() if v>SEA+1}
    med=st.median(land.values())
    spots=[]
    for qx,qy in ((1,1),(-1,1),(-1,-1),(1,-1)):
        cand=[k for k in land if k[0]*qx>0 and k[1]*qy>0 and math.hypot(*k)>=500]
        best=min(cand,key=lambda k:(abs(land[k]-med), math.hypot(*k)))
        spots.append(best)
    print(f'{name}: sea {SEA}, land median {med:.0f}; spots', [(k,round(land[k])) for k in spots])
    for n,(k,theta) in enumerate(zip(spots,(0,45,90,135))):
        z=land[k]+5.0
        for t in (theta, theta+180):
            px,py=cx+k[0],cy+k[1]; a=math.radians(t)
            sc={"include": f"{T}/{name}.json","camera":{"pos":[round(px,1),round(py,1),round(z,1)],"look":[round(px+100*math.cos(a),1),round(py+100*math.sin(a),1),round(z,1)]},"frames":1200}
            json.dump(sc,open(f'/tmp/matrix/scn/ground-{name}-s{n}-{t:03d}.json','w'))
