#!/bin/bash
# build_fg.sh <out dir>: FSR 3.1 optical flow + frame interpolation passes (FidelityFX SDK 1.1.4 VK GLSL, ffxnvn headers) ->
# SPIR-V for nvn_pipeline.sh. Options: render-size motion vectors, no jitter in them (XC2's velocity; only the unused
# reconstruct_and_dilate pass reads it), depth not
# inverted, optical flow on display-referred (non-HDR) color. FP32 (FFX_HALF=0) like the upscaler passes.
OUT=$1; shift
# GPU_DIR: another shader header tree (fgtest reference: AMD's); NO_SPLIT=1: pyramids in one pass (Vulkan only)
ROOT=$(cd "$(dirname "$0")/.." && pwd); SDK=$ROOT/fidelityfx/vk; GPU=${GPU_DIR:-$ROOT/fidelityfx/gpu}
FI_DEFS="-DFFX_GPU=1 -DFFX_GLSL=1 -DFFX_SPD_NO_WAVE_OPERATIONS=1
 -DFFX_FRAMEINTERPOLATION_OPTION_UPSAMPLE_SAMPLERS_USE_DATA_HALF=0 -DFFX_FRAMEINTERPOLATION_OPTION_ACCUMULATE_SAMPLERS_USE_DATA_HALF=0
 -DFFX_FRAMEINTERPOLATION_OPTION_REPROJECT_SAMPLERS_USE_DATA_HALF=0 -DFFX_FRAMEINTERPOLATION_OPTION_POSTPROCESSLOCKSTATUS_SAMPLERS_USE_DATA_HALF=0
 -DFFX_FRAMEINTERPOLATION_OPTION_UPSAMPLE_USE_LANCZOS_TYPE=2
 -DFFX_FRAMEINTERPOLATION_OPTION_LOW_RES_MOTION_VECTORS=1 -DFFX_FRAMEINTERPOLATION_OPTION_JITTERED_MOTION_VECTORS=${JITTERED_MV:-0}
 -DFFX_FRAMEINTERPOLATION_OPTION_INVERTED_DEPTH=0 -DXC2FSR_NO_DISTORTION_FIELD=${NO_DISTORTION:-1}"
OF_DEFS="-DFFX_GPU=1 -DFFX_GLSL=1 -DFFX_SPD_NO_WAVE_OPERATIONS=1 -DFFX_OPTICALFLOW_NO_WAVE_OPERATIONS=1 -DFFX_OPTICALFLOW_OPTION_HDR_COLOR_INPUT=0"
mkdir -p $OUT
ok=1
# glslc options per shader (nvn_pipeline.sh reads <name>.glslc): the interpolation pass spills at glslc's 32-register
# choice (48 bytes local memory per thread); without spilling it takes 40 registers and no scratch memory
mkdir -p $OUT && echo "--spill-control no_spill" > $OUT/ffx_frameinterpolation_pass.glslc
# the game vector field pyramid part 2 (texture fetch of mip 5) spills 64 bytes per thread at glslc's choice; no_spill: none
echo "--spill-control no_spill" > $OUT/ffx_frameinterpolation_compute_game_vector_field_inpainting_pyramid_pass_p2.glslc
# the strip build of the inpainting pass spills 512 bytes at glslc's choice; no_spill: 39 registers, none
[ -n "$STRIPS" ] && echo "--spill-control no_spill" > $OUT/ffx_frameinterpolation_inpainting_pass.glslc
for f in $SDK/frameinterpolation/*.glsl $SDK/opticalflow/*.glsl; do
  n=$(basename $f .glsl)
  case $n in ffx_opticalflow*) D=$OF_DEFS; I="-I$GPU -I$GPU/opticalflow";; *) D=$FI_DEFS; I="-I$GPU -I$GPU/frameinterpolation";; esac
  # AMD's file with [[unroll]] (FFX_UNROLL) enabled after #version; includes resolve from the SDK shader folder
  mkdir -p $OUT/src && sed '0,/^#version 450/s//#version 450\n#extension GL_EXT_control_flow_attributes : enable/' $f > $OUT/src/$n.glsl
  # spirv-opt: -O first (inlining) so [[unroll]] loops whose bodies were calls unroll too, then -O again
  # no subgroup operations on NVN (the search reduces in LDS: FFX_OPTICALFLOW_NO_WAVE_OPERATIONS)
  sed -i '/^#define FFX_WAVE 1/d; /GL_KHR_shader_subgroup/d' $OUT/src/$n.glsl
  # env STRIPS=1: 2D full-frame passes take their group from a strip-ordered dispatch (N, groups down, strips): group x =
  # z * gl_NumWorkGroups.x + x (gpu/xc2fsr/xc2fsr_group.h idea; same pixels per group, texture cache locality). With the
  # usual dispatch (z = 1) the ids are the plain ones. The module picks N per dispatch (fg_backend StripWidth).
  if [ -n "$STRIPS" ]; then case $n in
    *_setup_pass|*reconstruct_and_dilate_pass|*reconstruct_previous_depth_pass|*game_motion_vector_field_pass|*optical_flow_vector_field_pass|*disocclusion_mask_pass|*_inpainting_pass|ffx_frameinterpolation_pass|*prepare_luma_pass|*compute_optical_flow_advanced_pass_v5|*filter_optical_flow_pass_v5)
      python3 - $OUT/src/$n.glsl <<'PYEOF'
import sys, re
p = sys.argv[1]; s = open(p).read()
i = s.index('void main()')
body = s[i:].replace('gl_GlobalInvocationID', 'xc2StripGlobalId()').replace('gl_WorkGroupID', 'xc2StripGroupId()')
helpers = ('uvec3 xc2StripGroupId() { return uvec3(gl_WorkGroupID.z * gl_NumWorkGroups.x + gl_WorkGroupID.x, gl_WorkGroupID.y, 0u); }\n'
           'uvec3 xc2StripGlobalId() { return xc2StripGroupId() * gl_WorkGroupSize + gl_LocalInvocationID; }\n')
assert 'xc2StripGlobalId()' in body or 'xc2StripGroupId()' in body
open(p, 'w').write(s[:i] + helpers + body)
PYEOF
      ;; esac; fi
  # the SPD pyramids: two parts each (XC2FSR_SPD_PART), NVN binds at most 8 storage images per stage
  case $n in *inpainting_pyramid_pass) parts="1 2";; *) parts="0";; esac
  [ -n "$NO_SPLIT" ] && parts="0"
  for part in $parts; do
    o=$n; pd=""; [ $part != 0 ] && { o=${n}_p$part; pd="-DXC2FSR_SPD_PART=$part"; [ $part = 2 ] && pd="$pd -DFFX_FRAMEINTERPOLATION_BIND_SRV_INPAINTING_PYRAMID=18"; }
    # disocclusion: the inpainting pyramid's 4 texels loaded together (ffx_frameinterpolation_common.h; the FI pass keeps
    # AMD's order: there it costs registers)
    case $n in *disocclusion_mask_pass) pd="$pd -DXC2FSR_FI_INPAINT_PRELOAD=${INPAINT_PRELOAD:-0}";; esac
    if ! glslangValidator -V --target-env vulkan1.0 -S comp $D $pd "$@" $I -I$(dirname $f) $OUT/src/$n.glsl -o $OUT/$o.raw.spv > $OUT/$o.log 2>&1; then echo "FAIL $o"; grep -E "ERROR" $OUT/$o.log | head -5; ok=0; continue; fi
    spirv-opt -O --loop-unroll -O $OUT/$o.raw.spv -o $OUT/$o.spv && rm $OUT/$o.raw.spv && spirv-val --target-env vulkan1.0 $OUT/$o.spv && echo "OK $o"
    # env T2_VARIANTS=1 (fg_full.sh): the passes that read the generated frame's time t also as <pass>_t2 with t = 0.5
    # compiled in (XC2FSR_FG_T_HALF): the module runs those for a frame at t = 0.5 (2x, and 4x's middle frame)
    case $n in ffx_frameinterpolation_pass|*disocclusion_mask_pass|*game_motion_vector_field_pass|*optical_flow_vector_field_pass|*reconstruct_previous_depth_pass)
      if [ -n "$T2_VARIANTS" ]; then
        [ -f $OUT/$o.glslc ] && cp $OUT/$o.glslc $OUT/${o}_t2.glslc
        if glslangValidator -V --target-env vulkan1.0 -S comp $D $pd -DXC2FSR_FG_T_HALF=1 "$@" $I -I$(dirname $f) $OUT/src/$n.glsl -o $OUT/${o}_t2.raw.spv > $OUT/${o}_t2.log 2>&1; then
          spirv-opt -O --loop-unroll -O $OUT/${o}_t2.raw.spv -o $OUT/${o}_t2.spv && rm $OUT/${o}_t2.raw.spv && spirv-val --target-env vulkan1.0 $OUT/${o}_t2.spv && echo "OK ${o}_t2"
        else echo "FAIL ${o}_t2"; ok=0; fi
      fi;;
    esac
  done
done
[ $ok = 1 ]
