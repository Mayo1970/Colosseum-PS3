import sys,subprocess,collections
sys.path.insert(0,'/w/ps3/tools'); import layout
nm=collections.defaultdict(list)
for l in subprocess.run(['ppu-nm',sys.argv[1]],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if len(p)==3: nm[p[2]].append(int(p[0],16))
data=[s for s in layout.symbols('/w/config/GC6E01/symbols.txt') if s[1] in layout.DATA_SECTIONS]
cnt=collections.Counter(n for n,*_ in data)
r=collections.defaultdict(collections.Counter); bad=[]
for n,sec,a,sz in data:
    if cnt[n]>1: r[sec]['name used twice']+=1; continue
    if n not in nm: r[sec]['absent']+=1; continue
    if layout.to_ps3(a) in nm[n]: r[sec]['right']+=1
    else: r[sec]['WRONG']+=1; bad.append((sec,n,hex(a),hex(nm[n][0])))
for s in r: print(s,dict(r[s]))
for b in bad if '-v' in sys.argv else bad[:12]: print(*b)
