import re, subprocess, sys, glob, os, statistics as st
OUT='/tmp/matrix/out'
def parse(build, tag):
    log=open(f'{OUT}/{build}-{tag}.log').read()
    r={}
    for k in ('gbuffer','gbuffer2','lighting','total'):
        m=re.search(rf'\]\s+{k}\s+([\d.]+) ms', log); r[k]=float(m.group(1)) if m else None
    m=re.search(r'staged by frame (\d+) \((\d+) 3D chunks meshed, (\d+) quads, (\d+) ms meshing(?:, (\d+) of it sub-cubes)?', log)
    if m: r['staged']=int(m.group(1)); r['chunks']=int(m.group(2)); r['meshms']=float(m.group(4))
    d=subprocess.run(['python3','/home/mpt/git/lanterns-reach/tools/telemetry_dump.py',f'{OUT}/{build}-{tag}.json'],capture_output=True,text=True).stdout
    for name,key in (('render.drawn.quads_3d','quads'),('render.drawn.items_3d','items'),('render.memory.device_usage','vram'),('terrain.subcubes.bytes','held'),('pool.occupancy','pool')):
        m=re.search(rf'^{re.escape(name)}\s+([\d.e+-]+)', d, re.M); r[key]=float(m.group(1)) if m else None
    m=re.search(r'^engine.frame_us\s+\d+ values\s+p50 (\d+)\s+p99 (\d+)', d, re.M)
    if m: r['p50']=int(m.group(1))/1000; r['p99']=int(m.group(2))/1000
    return r
def tags(prefix): return sorted({os.path.basename(f)[5:-4] for f in glob.glob(f'{OUT}/main-{prefix}*.log')})
def fmt(v,n=2): return '—' if v is None else (f'{v:,.0f}' if n==0 else f'{v:.{n}f}')
mode=sys.argv[1] if len(sys.argv)>1 else 'stand'
if mode=='stand':
    places={}
    print('| view | G-buffer main→octree | total | 3D quads | 3D items | meshing ms | VRAM MB | held MB |')
    print('|---|---|---|---|---|---|---|---|')
    for t in tags('ground-'):
        a,b=parse('main',t),parse('octree',t)
        places.setdefault(t[len('ground-'):t.rindex('-s')],[]).append((a,b))
        print(f"| {t[7:]} | {fmt(a['gbuffer'])} → {fmt(b['gbuffer'])} | {fmt(a['total'])} → {fmt(b['total'])} | {fmt(a['quads'],0)} → {fmt(b['quads'],0)} | {fmt(a['items'],0)} → {fmt(b['items'],0)} | {fmt(a.get('meshms'),0)} → {fmt(b.get('meshms'),0)} | {fmt(a['vram'] and a['vram']/2**20,0)} → {fmt(b['vram'] and b['vram']/2**20,0)} | {fmt(b['held'] and b['held']/2**20,1)} |")
    print()
    print('| place (8 headings, mean) | G-buffer | lighting | total | 3D quads | 3D items | meshing ms |')
    print('|---|---|---|---|---|---|---|')
    for p,rs in places.items():
        def m(k,i): 
            v=[x[i][k] for x in rs if x[i].get(k) is not None]; return st.mean(v) if v else None
        print(f"| {p} | {fmt(m('gbuffer',0))} → {fmt(m('gbuffer',1))} | {fmt(m('lighting',0))} → {fmt(m('lighting',1))} | {fmt(m('total',0))} → {fmt(m('total',1))} | {fmt(m('quads',0),0)} → {fmt(m('quads',1),0)} ({m('quads',1)/m('quads',0)*100:.0f}%) | {fmt(m('items',0),0)} → {fmt(m('items',1),0)} | {fmt(m('meshms',0),0)} → {fmt(m('meshms',1),0)} |")
else:
    print('| walk | G-buffer | total | frame p50 | frame p99 | 3D quads (end) | meshing ms (staged) | held MB |')
    print('|---|---|---|---|---|---|---|---|')
    for t in tags('walk'):
        a,b=parse('main',t),parse('octree',t)
        print(f"| {t[5:]} | {fmt(a['gbuffer'])} → {fmt(b['gbuffer'])} | {fmt(a['total'])} → {fmt(b['total'])} | {fmt(a.get('p50'),1)} → {fmt(b.get('p50'),1)} | {fmt(a.get('p99'),1)} → {fmt(b.get('p99'),1)} | {fmt(a['quads'],0)} → {fmt(b['quads'],0)} | {fmt(a.get('meshms'),0)} → {fmt(b.get('meshms'),0)} | {fmt(b['held'] and b['held']/2**20,1)} |")
