import subprocess, sys, math, statistics as st
places={'mountains':('01M9N6VRF00QFP59ZJ7EM5Q9WH',-119613561.9,485084345.6),
        'ground-3d':('01M9N6XMC0MY4VZ3EWDP56B229',-508492483.8,-97106744.0),
        'far-field':('01M9N8NPZVA756HVM63HKC42RN',-934699316.2,660644754.7)}
R=2000; S=100
for name,(seed,cx,cy) in places.items():
    pts=[(cx+i*S, cy+j*S) for j in range(-R//S, R//S+1) for i in range(-R//S, R//S+1)]
    args=[]
    for x,y in pts: args+= [f'{x:.1f}', f'{y:.1f}']
    out=subprocess.run(['./build-release/beacon_tests','--standing-height',seed]+args,capture_output=True,text=True).stdout.split('\n')
    h={}
    for line in out:
        p=line.split()
        if len(p)==3: h[(round(float(p[0])-cx),round(float(p[1])-cy))]=float(p[2])
    hs=sorted(h.values()); c=h[(0,0)]
    rank=sum(1 for v in hs if v<c)/len(hs)
    print(f"{name}: camera ground {c:.0f}; within 2,000 ft: min {hs[0]:.0f}, median {st.median(hs):.0f}, max {hs[-1]:.0f}; the camera's ground higher than {rank*100:.0f}% of it")
