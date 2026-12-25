# gen3.py <tmaa_bloom_raw.comp> <out.comp>: tmaa_bloom_raw = 3 (tmaa_bloom_fsr): TMAA's bloom with FSR's output as TMAA's blended
# color. Everything the bloom (o1) needs stays as decompiled (incl. TMAA's blend weight t from the centre color and last frame's
# color = last FSR output), only the blended RGB (temp_375 / 376 / 384, checked with interp.py) is FSR's output; only o1 stored.
import sys
s = open(sys.argv[1]).read()
def rep(a, b):
    global s
    assert a in s, a
    s = s.replace(a, b, 1)
rep('layout (binding = 7) uniform sampler2D tPrevBloom;', 'layout (binding = 7) uniform sampler2D tPrevBloom;\nlayout (binding = 8) uniform sampler2D tFsrColor;   // FSR\'s output (this frame): TMAA\'s blended color')
rep('layout (binding = 1) uniform writeonly image2D rw_vel_len_out;\n', '')
rep('layout (binding = 2) uniform writeonly image2D rw_hist_out;      // RT0: TMAA\'s resolved color (xc2fsr\'s own TMAA history)\n', '')
rep('    const vec2 uv = (vec2(p) + 0.5) * cb.uvScale.xy;\n', '    const vec2 uv = (vec2(p) + 0.5) * cb.uvScale.xy;\n    const vec4 xc2Fsr = textureLod(tFsrColor, uv * cb.uvScale.zw, 0.0);   // zw: input uv -> FSR output uv\n')
rep('temp_296 = temp_283 * temp_295;', 'temp_296 = xc2Fsr.x;')
rep('temp_302 = temp_287 * temp_295;', 'temp_302 = xc2Fsr.y;')
rep('temp_297 = temp_290 * temp_295;', 'temp_297 = xc2Fsr.z;')
rep('    if (cb.size.z != 0) imageStore(rw_vel_len_out, p, o3);\n', '')
rep('    if (cb.size.w != 0) imageStore(rw_hist_out, p, o0);\n', '')
open(sys.argv[2], 'w').write(s)
print('ok')
