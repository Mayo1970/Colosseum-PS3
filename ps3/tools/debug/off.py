import sys,re,os,subprocess,collections,bisect
sys.path.insert(0,'/w/ps3/tools'); import layout
nm=collections.defaultdict(set)
for l in subprocess.run(['ppu-nm','/w/ps3/build/colosseum.elf'],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if len(p)==3: nm[p[2]].add(int(p[0],16))
data=sorted((a,n,s,sec) for n,sec,a,s in layout.symbols('/w/config/GC6E01/symbols.txt') if sec in layout.DATA_SECTIONS)
by={n:(a,s) for a,n,s,_ in data}; ad=[a for a,*_ in data]
V=r'(?:lbl_80[0-9A-F]{6})'

A=re.compile(r'\b(\w+)\s*=\s*(?:\(\s*[\w\s\*]+\)\s*)?&?\s*('+V+r')\s*[;,]')
U=re.compile(r'\b(\w+)\s*(?:\+\s*|\[\s*)(0x[0-9A-Fa-f]+|\d+)')
def scan(p):
    out=[]; t=open(p,errors='replace').read()
    for b in t.split('\n}'):
        if 'lbl_80' not in b: continue
        al={}
        for x in A.finditer(b): al.setdefault(x[1],set()).add(x[2])
        fn=None
        for x in U.finditer(b):
            for base in ([x[1]] if x[1] in by else al.get(x[1],())):
                if base not in by or ('[' in x[0] and x[1] in by): continue
                s_=by[base][1]; o=int(x[2],0); a_=by[base][0]
                if s_ and s_<=o<0x4000:
                    i=bisect.bisect_right(ad,a_+o)-1; ta,tn,ts,tsec=data[i]
                    if fn is None:
                        h=re.findall(r'^[\w][\w \*]*?\b(\w+)\s*\([^;]*$',b[:b.rfind('\n{') if '\n{' in b else len(b)],re.M); fn=h[-1] if h else '?'
                    ok='ok' if layout.to_ps3(ta) in nm.get(tn,()) else 'ABSENT' if tn not in nm else 'WRONG'
                    out.append(((os.path.basename(p),fn,base,hex(o)),(tn,hex(a_+o-ta),tsec,ok)))
    return out
import multiprocessing
files=[os.path.join(d,f) for d,_,fs in os.walk('/w/ps3/build/game') for f in fs if f.endswith(('.i','.ii'))]
seen=collections.OrderedDict()
for r in multiprocessing.Pool(8).imap(scan,files,8):
    for k,v in r: seen[k]=v
print(len(files),'files')
c=collections.Counter(v[3] for v in seen.values()); print(c)
for k,v in seen.items():
    if v[3]!='ok': print(*k,'->',*v)
