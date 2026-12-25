# Parse glslc reflection: name -> compute-stage binding slot
import struct,re,sys,json,os
def parse(path):
    d=open(path,'rb').read()
    m=re.search(rb'[\x20-\x7e]{3,}\x00',d); pool=m.start()
    w=struct.unpack_from('<%dI'%(pool//4),d,0)
    out={}; pairs=[]
    for i in range(len(w)-1):
        off,ln=w[i],w[i+1]
        if 2<ln<200 and pool+off+ln<=len(d) and d[pool+off+ln-1]==0 and (off==0 or d[pool+off-1]==0):
            name=d[pool+off:pool+off+ln-1].decode('ascii','replace')
            if re.fullmatch(r'[A-Za-z_][\w.\[\]]*',name): pairs.append((i,name))
    for k,(i,name) in enumerate(pairs):
        end=pairs[k+1][0] if k+1<len(pairs) else len(w)
        if '.' in name: continue
        for j in range(i+2,min(end,len(w)-6)):
            if w[j]==0x20 and all(w[j+q]==0xffffffff for q in range(1,6)):
                out.setdefault(name,w[j+6]); break
    return out
res={}
for f in sorted(os.listdir(sys.argv[1])):
    if f.endswith('.reflection.bin'):
        r=parse(os.path.join(sys.argv[1],f)); res[f.replace('.reflection.bin','')]=r
        print(f.replace('.reflection.bin',''))
        for k,v in r.items():
            if not k.startswith('gl_'): print('   %-45s %d'%(k,v))
json.dump(res,open(sys.argv[2],'w'),indent=1)
