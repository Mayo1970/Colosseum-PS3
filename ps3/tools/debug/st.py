import re,sys,bisect
fn=[];ln={}
for l in open('/tmp/d'):
    m=re.match(r'^([0-9a-f]{16}) <(.*)>:',l)
    if m: fn.append((int(m[1],16),m[2])); continue
    m=re.match(r'^ *([0-9a-f]+):\s+(.*)',l)
    if m: ln[int(m[1],16)]=m[2].strip()
k=[a for a,_ in fn]
for l in sys.stdin:
    if 'main stopped' in l: ents=[(0,int(x,16)) for x in l.split('from')[1].split()]; print('== last disable')
    elif l.startswith('stack'):
        h,b=l.split(':',1); print('==',h); e=int(h.split()[-1],16); ents=[tuple(int(y,16) for y in x.split(':')) for x in b.split()]
    else: continue
    for o,v in ents:
        if v<0x400000:
            i=bisect.bisect(k,v)-1; c=ln.get(v-4,'')
            if re.match(r'b[cl]',c) : print('  -%x %08x %s+%x   [%s]'%(o,v,fn[i][1],v-fn[i][0],c))
        else: print('  -%x link -> -%x'%(o,e-v))
