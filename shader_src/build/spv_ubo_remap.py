#!/usr/bin/env python3
# spv_ubo_remap.py <in.spv> <out.spv>: give FSR's uniform blocks low binding numbers. glslc puts a compute shader's
# UBO bindings 0..4 in constant banks c3..c7 (read as instruction operands); higher bindings are read from memory
# with LDG through a pointer (extra latency, instructions and registers).
import struct, sys
UBO = {'cbFSR3UPSCALER_t': 0, 'cbSPD_t': 1, 'cbNvnDims_t': 2, 'cbRCAS_t': 1, 'cbGenerateReactive_t': 1,
       # frame generation (2026-10-10: they kept AMD's bindings 5..10 before, so most passes read constants with LDG)
       'cbFI_t': 0, 'cbInpaintingPyramid_t': 1, 'cbOF_t': 0}
src, dst = sys.argv[1], sys.argv[2]
b = open(src, 'rb').read(); w = list(struct.unpack('<%dI' % (len(b) // 4), b))
names = {}; ptrs = {}; vars_ = {}; bind_pos = {}
i = 5
while i < len(w):
    op = w[i] & 0xffff; c = w[i] >> 16; a = w[i + 1:i + c]
    if op == 5:
        s = struct.pack('<%dI' % (len(a) - 1), *a[1:]); names[a[0]] = s.split(b'\0')[0].decode()
    elif op == 32: ptrs[a[0]] = (a[1], a[2])
    elif op == 59: vars_[a[1]] = (a[0], a[2])
    elif op == 71 and a[1] == 33: bind_pos[a[0]] = i + 3
    i += c
used = {}
for v, p in bind_pos.items():
    t, sc = vars_.get(v, (None, None))
    if sc != 2: continue                      # Uniform storage class only
    n = names.get(ptrs[t][1])
    if n not in UBO: continue                 # xc2fsr's own debug shaders keep their bindings
    if UBO[n] in used.values(): sys.exit('binding clash in %s' % src)
    used[n] = UBO[n]; w[p] = UBO[n]
open(dst, 'wb').write(struct.pack('<%dI' % len(w), *w))
print(src.split('/')[-1], used)
