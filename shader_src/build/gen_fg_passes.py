#!/usr/bin/env python3
# gen_fg_passes.py <nvn out dir (nvn_pipeline.sh)> <out .hpp>: frame generation passes (FSR 3.1 optical flow + frame
# interpolation) -> per pass: the FFX effect / pass it implements and every resource with its kind and NVN slot.
# Kinds from the SPIR-V the slots were compiled from (spv_r): uniform block = CB, buffer block = UAV buffer (r_*: SRV buffer), storage image
# = UAV texture, sampled image = SRV texture. The backend (fg_backend.cpp) gives these to the FFX components as their
# pipeline bindings; the components bind resources by these names.
import sys, os, json, struct
out_dir, out = sys.argv[1], sys.argv[2]
slots = json.load(open(os.path.join(out_dir, 'final', 'slots.json')))

def kinds(path):
    b = open(path, 'rb').read(); w = struct.unpack('<%dI' % (len(b) // 4), b)
    names, types, ptrs, vars_, deco = {}, {}, {}, {}, {}
    i = 5
    while i < len(w):
        op = w[i] & 0xffff; c = w[i] >> 16; a = w[i + 1:i + c]
        if op == 5: names[a[0]] = b''.join(struct.pack('<I', x) for x in a[1:]).split(b'\0')[0].decode()
        elif op == 25: types[a[0]] = ('image', a[6])            # OpTypeImage: sampled 1 = texture, 2 = storage
        elif op == 27: types[a[0]] = ('sampled_image', 1)
        elif op == 26: types[a[0]] = ('sampler', 0)
        elif op == 30: types.setdefault(a[0], ('struct', 0))
        elif op == 32: ptrs[a[0]] = (a[1], a[2])                 # storage class, pointee
        elif op == 59: vars_[a[1]] = a[0]                        # variable -> pointer type
        elif op == 71:                                           # OpDecorate
            if a[1] in (2, 3): deco.setdefault(a[0], set()).add(a[1])   # Block / BufferBlock
        i += c
    res = {}
    for v, p in vars_.items():
        if v not in names or p not in ptrs: continue
        sc, t = ptrs[p]
        n = names[v]
        if t in types and types[t][0] == 'image':
            res[n] = 'FG_UAV_TEX' if types[t][1] == 2 else 'FG_SRV_TEX'
        elif t in types and types[t][0] == 'sampled_image':   # combined sampler2D (p155: FG textures like FSR's)
            res[n] = 'FG_SRV_TEX'
        elif t in types and types[t][0] == 'struct' and (sc == 12 or (sc == 2 and 3 in deco.get(t, set()))):
            # buffer block (Uniform + BufferBlock / StorageBuffer): read-only ones (r_counters) are SRV buffers in the
            # components' tables, the others (rw_counters) UAV buffers
            res[n] = 'FG_SRV_BUF' if n.startswith('r_') else 'FG_UAV_BUF'
            buf_types[n] = names.get(t)  # glslc's reflection names a storage block by its type (FrameInterpolationRWCounters_t)
        elif t in types and types[t][0] == 'struct' and sc == 2:   # uniform block
            res[n] = 'FG_CB'
            cb_types[n] = names.get(t)   # glslc's reflection (slots.json) names a uniform block by its type (cbFI_t), the
                                         # components by the variable (cbFI)
    return res
cb_types = {}
buf_types = {}

EFFECT = {'ffx_opticalflow': 'FG_OPTICALFLOW', 'ffx_frameinterpolation': 'FG_FRAMEINTERPOLATION'}
PASS = {
 'ffx_opticalflow_prepare_luma_pass': 'FFX_OPTICALFLOW_PASS_PREPARE_LUMA',
 'ffx_opticalflow_compute_luminance_pyramid_pass': 'FFX_OPTICALFLOW_PASS_GENERATE_OPTICAL_FLOW_INPUT_PYRAMID',
 'ffx_opticalflow_generate_scd_histogram_pass': 'FFX_OPTICALFLOW_PASS_GENERATE_SCD_HISTOGRAM',
 'ffx_opticalflow_compute_scd_divergence_pass': 'FFX_OPTICALFLOW_PASS_COMPUTE_SCD_DIVERGENCE',
 'ffx_opticalflow_compute_optical_flow_advanced_pass_v5': 'FFX_OPTICALFLOW_PASS_COMPUTE_OPTICAL_FLOW_ADVANCED_V5',
 'ffx_opticalflow_filter_optical_flow_pass_v5': 'FFX_OPTICALFLOW_PASS_FILTER_OPTICAL_FLOW_V5',
 'ffx_opticalflow_scale_optical_flow_advanced_pass_v5': 'FFX_OPTICALFLOW_PASS_SCALE_OPTICAL_FLOW_ADVANCED_V5',
 'ffx_frameinterpolation_reconstruct_and_dilate_pass': 'FFX_FRAMEINTERPOLATION_PASS_RECONSTRUCT_AND_DILATE',
 'ffx_frameinterpolation_setup_pass': 'FFX_FRAMEINTERPOLATION_PASS_SETUP',
 'ffx_frameinterpolation_reconstruct_previous_depth_pass': 'FFX_FRAMEINTERPOLATION_PASS_RECONSTRUCT_PREV_DEPTH',
 'ffx_frameinterpolation_game_motion_vector_field_pass': 'FFX_FRAMEINTERPOLATION_PASS_GAME_MOTION_VECTOR_FIELD',
 'ffx_frameinterpolation_optical_flow_vector_field_pass': 'FFX_FRAMEINTERPOLATION_PASS_OPTICAL_FLOW_VECTOR_FIELD',
 'ffx_frameinterpolation_disocclusion_mask_pass': 'FFX_FRAMEINTERPOLATION_PASS_DISOCCLUSION_MASK',
 'ffx_frameinterpolation_pass': 'FFX_FRAMEINTERPOLATION_PASS_INTERPOLATION',
 'ffx_frameinterpolation_compute_inpainting_pyramid_pass': 'FFX_FRAMEINTERPOLATION_PASS_INPAINTING_PYRAMID',
 'ffx_frameinterpolation_inpainting_pass': 'FFX_FRAMEINTERPOLATION_PASS_INPAINTING',
 'ffx_frameinterpolation_compute_game_vector_field_inpainting_pyramid_pass': 'FFX_FRAMEINTERPOLATION_PASS_GAME_VECTOR_FIELD_INPAINTING_PYRAMID',
 'ffx_frameinterpolation_debug_view_pass': 'FFX_FRAMEINTERPOLATION_PASS_DEBUG_VIEW',
}
# scratch (local) memory per warp of each compiled pass (nsc shaderDumpInfo): the backend sizes its scratch pool for the largest
import subprocess, tempfile, glob, re, shutil
def scratch_per_warp(final):
    t = tempfile.mkdtemp(); os.makedirs(t + '/in')
    for f in glob.glob(final + '/*.bin'):
        if '.compute.' not in f and not f.endswith('.reflection.bin'): shutil.copy(f, t + '/in')
    subprocess.run(['python3', os.path.join(os.environ['GLSLC_EMU'], 'tools', 'shaderDumpInfo.py'), t + '/in', '-o', t + '/out'], capture_output=True, check=True)
    res = {}
    for y in glob.glob(t + '/out/*.yaml'):
        text = open(y).read()
        n = os.path.basename(y)[:-len('.bin.yaml')]
        m = re.search(r'SCRATCH_MEM_BYTES_PER_WARP:\s*(\d+)', text, re.I)
        res[n] = int(m.group(1)) if m else 0
        # storage blocks (nvnrefl.py's slots.json has none): SHADER_STORAGE_BLOCKS: - NAME: <type> ... BINDINGS: COMPUTE: <slot>
        sb = text.split('SHADER_STORAGE_BLOCKS:', 1)
        if len(sb) == 2 and not sb[1].lstrip().startswith('[]'):
            body = sb[1].split('BUFFER_VARIABLES:', 1)[0]
            for name, slot in re.findall(r'- NAME:\s*(\S+).*?COMPUTE:\s*(\d+)', body, re.S):
                ssbo.setdefault(n, {})[name] = int(slot)
    shutil.rmtree(t)
    return res
ssbo = {}
scratch = scratch_per_warp(os.path.join(out_dir, 'final'))
rows, tables, enum = [], [], []
binds_of = {}
for f in sorted(os.listdir(os.path.join(out_dir, 'spv_r'))):
    n = f[:-4]
    half = n.endswith('_t2')        # build_fg.sh T2_VARIANTS: the pass with t = 0.5 compiled in (the module's 2x variant)
    nn = n[:-3] if half else n
    base, part = (nn[:-3], int(nn[-1])) if nn.endswith(('_p1', '_p2')) else (nn, 0)
    if base not in PASS: sys.exit('unknown pass ' + n)
    k = kinds(os.path.join(out_dir, 'spv_r', f))
    s = dict(slots[n]); s.update(ssbo.get(n, {}))
    binds = []
    for name, kind in sorted(k.items()):
        key = cb_types.get(name, name) if kind == 'FG_CB' else (buf_types.get(name, name) if kind in ('FG_UAV_BUF', 'FG_SRV_BUF') else name)
        if key not in s:                   # not used after compilation (a buffer block is always listed when used)
            if kind in ('FG_UAV_BUF', 'FG_SRV_BUF'): print('note: %s: buffer %s (%s) not in the reflection' % (n, name, key))
            continue
        binds.append((name, kind, s[key]))
    if half and binds != binds_of.get(nn):
        sys.exit('%s: bindings differ from %s (the module binds both from one pipeline)' % (n, nn))
    binds_of[n] = binds
    tables.append('    inline constexpr FgBind kb_%s[] = {\n%s\n    };' % (n, '\n'.join('        {"%s", %s, %d},' % b for b in binds)))
    effect = EFFECT['ffx_opticalflow' if n.startswith('ffx_opticalflow') else 'ffx_frameinterpolation']
    rows.append('        {"%s", %s, %s, %d, %d, kb_%s, %d},' % (n, effect, PASS[base], part, int(half), n, len(binds)))
    enum.append('FGP_' + n[4:].upper())
open(out, 'w').write('''#pragma once
// Generated by fsrbuild/gen_fg_passes.py from the glslc reflection (nvn_pipeline.sh) of the frame generation shaders
// (FidelityFX SDK 1.1.4 optical flow + frame interpolation, VK GLSL through ffxnvn). Do not edit.
// part: 1 / 2 = the two dispatches of an SPD pyramid split for NVN's 8 storage images per stage (0 = whole pass)
// half: 1 = the pass's variant with the generated frame's time t = 0.5 compiled in (<pass>_t2), run for frames at t = 0.5
#include <cstdint>
#include "FidelityFX/host/ffx_opticalflow.h"
#include "FidelityFX/host/ffx_frameinterpolation.h"

namespace fg {
    enum FgKind : uint8_t { FG_SRV_TEX, FG_UAV_TEX, FG_SRV_BUF, FG_UAV_BUF, FG_CB };
    enum FgEffect : uint8_t { FG_OPTICALFLOW, FG_FRAMEINTERPOLATION };
    struct FgBind { const char* name; FgKind kind; uint8_t slot; };
    struct FgPassInfo { const char* name; FgEffect effect; uint32_t ffxPass; uint8_t part; uint8_t half; const FgBind* binds; int count; };

%s

    // largest SCRATCH_MEM_BYTES_PER_WARP of these passes (%s)
    inline constexpr uint32_t kFgScratchPerWarp = %du;

    enum FgPassId { %s, FGP_COUNT };
    inline constexpr FgPassInfo kFgPasses[FGP_COUNT] = {
%s
    };
}
''' % ('\n'.join(tables), max(scratch, key=scratch.get), max(scratch.values()), ', '.join(enum), '\n'.join(rows)))
print(len(rows), 'passes ->', out)
