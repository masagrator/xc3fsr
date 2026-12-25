# conv.py <ryujinx glsl (x_7)> <xc2 tmaa_bloom_raw.comp (header template)> <out.comp>: XCDE's TMAA fragment shader (shd_post.wishp
# conv.py: see shader_src/xc2fsr/tmaa_bloom_raw_xcde.comp (the Ryujinx decompile of the game shader is not included)
# "tmaa" variant 7) -> the tmaa_bloom_raw compute pass, by the same mechanical edits as xc2's (named samplers, uv, textureLod,
# constant banks, history uv scales, previous depth not read, outputs)
import re, sys
src, tmpl, out = sys.argv[1:4]
s = open(src).read().split('\n')
names = {'fp_t_tcb_16': 'tCurDepth', 'fp_t_tcb_10': 'tVelocity', 'fp_t_tcb_8': 'tCurHDR', 'fp_t_tcb_A': 'tPrevHDR', 'fp_t_tcb_1A': 'tRespMask',
         'fp_t_tcb_12': 'tVelLen', 'fp_t_tcb_C': 'tCurBloom', 'fp_t_tcb_18': 'tPrevDepth', 'fp_t_tcb_E': 'tPrevBloom'}
start = next(i for i, l in enumerate(s) if 'in_attr0.x' in l)
end = max(i for i, l in enumerate(s) if 'out_attr4.w' in l)
decl_start = next(i for i, l in enumerate(s) if l.startswith('void main()')) + 2
decls = [l for l in s[decl_start:start] if l.strip() and not l.strip().startswith('//')]
body = []
for l in s[start:end + 1]:
    if l.strip().startswith('//'): continue
    for a, b in names.items(): l = re.sub(r'\b' + a + r'\b', b, l)
    l = l.replace('in_attr0', 'uv')
    l = re.sub(r'out_attr(\d)', r'o\1', l)
    l = re.sub(r'fp_c4\.data\[(\d+)\]', r'cb.c4[\1]', l)
    l = re.sub(r'fp_c1\.data\[(\d+)\]', r'C1[\1]', l)
    m = re.match(r'^(\s*temp_\d+) = texture\((\w+), (vec2\([^()]*\))\)(\.\w+);$', l)
    if m:
        v, t, uvx, sw = m.groups()
        if t == 'tPrevDepth': l = v + ' = vec4(0.0);'
        else:
            if t == 'tPrevHDR': uvx += ' * cb.histScale.xy'
            if t == 'tVelLen': uvx += ' * cb.histScale.zw'
            l = '%s = textureLod(%s, %s, 0.0)%s;' % (v, t, uvx, sw)
    assert 'texture(' not in l, l
    body.append(l)
t = open(tmpl).read().split('\n')
ts = next(i for i, l in enumerate(t) if l.strip() == 'vec4 o0, o1, o2, o3, o4;') + 1
te = next(i for i, l in enumerate(t) if 'imageStore(rw_bloom_out' in l)
o = t[:ts] + ['    ' + l.strip() if False else l for l in decls] + body + [''] + t[te:]
txt = '\n'.join(o)
txt = txt.replace('vec4(0.587000012, 0.114000000, 9.999999747378752e-06, 1.0), vec4(0.0)', 'vec4(0.587000012, 0.114000000, 9.999999747378752e-06, 1.0), vec4(8128.125, 0.0, 0.0, 0.0)')
open(out, 'w').write(txt)
print('decls', len(decls), 'body', len(body))
