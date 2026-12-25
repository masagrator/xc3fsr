#!/bin/bash
# SPIR-V (out_nvn/spv) -> UBOs renumbered 0..2 (spv_ubo_remap.py) -> glslc pass 1 (find active images) -> remap active images to 0..n -> glslc pass 2 -> slots json
set -e
SPV=$1; OUT=$2; ELF=${GLSLC_ELF:?set GLSLC_ELF to the NVN shader compiler}; NSC=${GLSLC_EMU:?set GLSLC_EMU to the glslc runner dir}; B=$(cd "$(dirname "$0")" && pwd)
# per shader glslc options: <SPV>/<name>.glslc (e.g. --spill-control no_spill), read in both passes
FLAGS=$SPV
rm -rf $OUT && mkdir -p $OUT/p1 $OUT/spv_r $OUT/final $OUT/spv_u
for f in $SPV/*.spv; do python3 $B/spv_ubo_remap.py $f $OUT/spv_u/$(basename $f) > /dev/null || exit 1; done
# s_LinearClamp (FG's separate sampler) SPIR-V binding 1000 -> 0: NVN separate sampler slot 0 (backend binds it there)
for f in $OUT/spv_u/*.spv; do python3 $B/spv_sampler0.py $f $f > /dev/null || exit 1; done
SPV=$OUT/spv_u
compile() { (cd $NSC && ls $1/*.spv | xargs -P ${JOBS:-2} -I{} sh -c 'n=$(basename {} .spv); x=$(cat '$FLAGS'/$n.glslc 2>/dev/null); timeout 3000 python3 compile_shader.py '$ELF' {}:compute --language spirv -o '$2'/$n.bin --output-shader-reflection '"$GLSLC_ARGS"' $x > '$2'/$n.log 2>&1; grep -q "compilation succeeded" '$2'/$n.log && echo "OK $n $x" || { echo "FAIL $n"; grep -iE error '$2'/$n.log | head -3; }'); }
compile $SPV $OUT/p1
python3 $B/nvnrefl.py $OUT/p1 $OUT/p1/slots.json > /dev/null
python3 - $SPV $OUT <<'P'
import json,struct,os,sys
spv,out=sys.argv[1],sys.argv[2]
slots=json.load(open(out+'/p1/slots.json'))
for f in sorted(os.listdir(spv)):
    n=f[:-4]; active={v for k,v in slots[n].items() if k.startswith('rw_')}
    b=open(spv+'/'+f,'rb').read(); w=list(struct.unpack('<%dI'%(len(b)//4),b))
    i=5; types={}; ptrs={}; vars_={}; bind_pos={}
    while i<len(w):
        op=w[i]&0xffff; c=w[i]>>16; a=w[i+1:i+c]
        if op==25: types[a[0]]=a[6]
        elif op==32: ptrs[a[0]]=a[2]
        elif op==59: vars_[a[1]]=a[0]
        elif op==71 and a[1]==33: bind_pos[a[0]]=i+3
        i+=c
    imgs=sorted((w[p],v,p) for v,p in bind_pos.items() if types.get(ptrs.get(vars_.get(v)))==2)
    k=0; spare=16
    for old,v,p in imgs:
        if old in active: w[p]=k; k+=1
        else: w[p]=spare; spare+=1
    open(out+'/spv_r/'+f,'wb').write(struct.pack('<%dI'%len(w),*w))
P
compile $OUT/spv_r $OUT/final
python3 $B/nvnrefl.py $OUT/final $OUT/final/slots.json
