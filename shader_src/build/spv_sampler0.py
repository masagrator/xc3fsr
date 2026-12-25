# s_LinearClamp: SPIR-V Binding decoration 1000 -> 0 (NVN separate sampler slot 0)
import struct,sys
src,dst=sys.argv[1],sys.argv[2]
b=open(src,'rb').read(); w=list(struct.unpack('<%dI'%(len(b)//4),b))
i=5; names={}; changed=0
while i<len(w):
    op=w[i]&0xffff; c=w[i]>>16; a=w[i+1:i+c]
    if op==5: names[a[0]]=b''.join(struct.pack('<I',x) for x in a[1:]).split(b'\0')[0].decode()
    i+=c
i=5
while i<len(w):
    op=w[i]&0xffff; c=w[i]>>16
    if op==71 and w[i+2]==33 and names.get(w[i+1])=='s_LinearClamp': w[i+3]=0; changed+=1
    i+=c
open(dst,'wb').write(struct.pack('<%dI'%len(w),*w)); print(src.split('/')[-1],'changed',changed)
