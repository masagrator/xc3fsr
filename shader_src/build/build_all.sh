#!/bin/bash
# build_all.sh <out dir> [<shaders dir to compare with>]: every shader of the module, from the sources in this tree, into
# <out dir>/shaders (the layout of the repo's shaders/ folder: <name>.code.bin / .control.bin, fg/ for frame generation).
# With a second folder, each result is compared with the file of the same name there (md5) and differences are listed.
# Needs glslangValidator, spirv-opt, spirv-val (Vulkan SDK) and the NVN shader compiler: see ../README.md.
set -e
B=$(cd "$(dirname "$0")" && pwd)
ROOT=$(dirname "$B")
mkdir -p "$1"; O=$(cd "$1" && pwd); REF=$2
rm -rf "$O/t" "$O/fsr_spv" "$O/acc_spv" "$O/fg_spv" "$O/nvn_fsr" "$O/nvn_acc" "$O/nvn_fg" "$O/shaders"
mkdir -p "$O/t" "$O/fsr_spv" "$O/acc_spv" "$O/shaders/fg"

# FSR 3.1 upscaler passes and the module's own compute shaders (glslc default options)
p() {
  local n=$1 pass=$2; shift 2
  "$B/build_pass.sh" "$pass" "$O/t/$n" "$@" > "$O/t/$n.log" 2>&1
  cp "$O/t/$n/ffx_fsr3upscaler_${pass}_pass.spv" "$O/fsr_spv/$n.spv"
  echo "spv $n"
}
ST=-DXC2FSR_GROUP_STRIPS=16
p prepare_reactivity prepare_reactivity -DXC2FSR_UNIFORM_CONST=1 $ST
p prepare_reactivity_nolocks prepare_reactivity -DXC2FSR_PR_NO_LOCKS=1 -DXC2FSR_UNIFORM_CONST=1 $ST
p prepare_inputs prepare_inputs -DXC2FSR_PI_FARTHEST_MIP1=1 $ST
p prepare_inputs_tmaa prepare_inputs -DXC2FSR_PI_TMAA_AUX=1 -DXC2FSR_PI_FARTHEST_MIP1=1 $ST
p prepare_inputs_tmaa_depth prepare_inputs -DXC2FSR_PI_TMAA_AUX=1 -DXC2FSR_PI_TMAA_BLOOM=0 -DXC2FSR_PI_FARTHEST_MIP1=1 $ST
p rcas rcas $ST
p rcas_adapt rcas -DXC2FSR_RCAS_ADAPT=6 -DXC2FSR_RCAS_ADAPT_LO=1.0f -DXC2FSR_RCAS_ADAPT_HI=2.0f -DXC2FSR_RCAS_ADAPT_ANIS=4.0f $ST
p luma_instability luma_instability
p shading_change shading_change
p shading_change_pyramid shading_change_pyramid
p shading_change_pyramid_fast shading_change_pyramid -DXC2FSR_SCP_HALF=1
for b in tmaa_bloom tmaa_bloom_raw tmaa_bloom_fsr tmaa_bloom_raw_xcde tmaa_bloom_fsr_xcde; do
  # group strips (16 groups wide) as in the FSR passes: same pixels per group, strip-ordered dispatch
  sed "s/    const ivec2 p = ivec2(gl_GlobalInvocationID.xy);/    const ivec2 p = ivec2(gl_WorkGroupID.z * 16u + gl_WorkGroupID.x, gl_WorkGroupID.y) * 8 + ivec2(gl_LocalInvocationID.xy);/" \
    "$ROOT/xc2fsr/$b.comp" > "$O/t/$b.comp"
  grep -q "gl_WorkGroupID.z" "$O/t/$b.comp"
  glslangValidator -V --target-env vulkan1.1 -S comp "$O/t/$b.comp" -o "$O/t/$b.raw.spv" > "$O/t/$b.log"
  spirv-opt --loop-unroll -O "$O/t/$b.raw.spv" -o "$O/fsr_spv/$b.spv"
  echo "spv $b"
done
for b in fsrprobe mvdebug; do
  [ -f "$ROOT/xc2fsr/$b.comp" ] || continue
  # debug shaders: SPIR-V 1.0 (their storage buffer), not optimized
  glslangValidator -V --target-env vulkan1.0 -S comp "$ROOT/xc2fsr/$b.comp" -o "$O/fsr_spv/$b.spv" > "$O/t/$b.log"
  echo "spv $b"
done

# the 10 accumulate variants (glslc fast math + texture priority)
a() {
  local n=$1; shift
  mkdir -p "$O/t/acc_$n"
  EXTRA_DEFS="$*" "$B/build_accumulate.sh" "$O/t/acc_$n" > "$O/t/acc_$n.log" 2>&1
  cp "$O/t/acc_$n/ffx_fsr3upscaler_accumulate_pass.spv" "$O/acc_spv/$n.spv"
  echo "spv $n"
}
X="-DXC2FSR_RECTIFY_RSQ=1 -DXC2FSR_UNIFORM_CONST=1 -DXC2FSR_DELTA_PRE_EXPOSURE_ONE=1 -DXC2FSR_HISTORY_CLAMP_CONST=1 -DXC2FSR_ACC_RESET_RECON=1 -DXC2FSR_GROUP_STRIPS=1"
NAT="-DXC2FSR_ACC_NATIVE_CONST=1 -DXC2FSR_INPUT_UNSIGNED=1 -DXC2FSR_ACC_EDGE_CLAMP=1 -DXC2FSR_ACC_NATIVE_LANCZOS=1"
LI="-DXC2FSR_ACC_MERGED_LI=1 $NAT"
NL="-DXC2FSR_ACC_NO_LI=1 $NAT"
H=-DXC2FSR_HISTORY_BILINEAR=1
a accumulate $X; APPLY_SHARPENING=1 a accumulate_sharp $X
a accumulate_li $LI $X; APPLY_SHARPENING=1 a accumulate_li_sharp $LI $X
a accumulate_li_bil $LI $H $X; APPLY_SHARPENING=1 a accumulate_li_bil_sharp $LI $H $X
a accumulate_nl $NL $X; APPLY_SHARPENING=1 a accumulate_nl_sharp $NL $X
a accumulate_nl_bil $NL $H $X; APPLY_SHARPENING=1 a accumulate_nl_bil_sharp $NL $H $X

# frame generation (optical flow + frame interpolation): strip-ordered groups, t = 0.5 variants
STRIPS=1 T2_VARIANTS=1 "$B/build_fg.sh" "$O/fg_spv" > "$O/t/fg.log" 2>&1
# xc1fsr's full-size UI over generated frames (frame generation, shaders/fg)
glslangValidator -V --target-env vulkan1.1 -S comp "$ROOT/xc2fsr/xc1fsr_ui_full.comp" -o "$O/t/xc1fsr_ui_full.spv" > "$O/t/xc1fsr_ui_full.log"
spirv-opt -O "$O/t/xc1fsr_ui_full.spv" -o "$O/fg_spv/xc1fsr_ui_full.spv"
echo "spv frame generation"

# SPIR-V -> NVN (two glslc runs each: active images first, then the final binary)
"$B/nvn_pipeline.sh" "$O/fsr_spv" "$O/nvn_fsr"
GLSLC_ARGS="--fast-math-mask 0x22 --prioritize-consecutive-tex" "$B/nvn_pipeline.sh" "$O/acc_spv" "$O/nvn_acc"
"$B/nvn_pipeline.sh" "$O/fg_spv" "$O/nvn_fg"

inst() {
  local src=$1 dst=$2
  for c in "$src"/final/*.compute.code.bin; do
    n=$(basename "$c" .compute.code.bin)
    cp "$c" "$dst/$n.code.bin"; cp "$src/final/$n.compute.control.bin" "$dst/$n.control.bin"
  done
}
inst "$O/nvn_fsr" "$O/shaders"; inst "$O/nvn_acc" "$O/shaders"; inst "$O/nvn_fg" "$O/shaders/fg"
echo "shaders in $O/shaders"

if [ -n "$REF" ]; then
  bad=0
  for f in $(cd "$O/shaders" && find . -name "*.bin" | sort); do
    if [ ! -f "$REF/$f" ]; then echo "only built: $f"; continue; fi
    cmp -s "$O/shaders/$f" "$REF/$f" || { echo "DIFFERS: $f"; bad=1; }
  done
  for f in $(cd "$REF" && find . -name "*.bin" ! -name "*_alt[0-9].*" | sort); do [ -f "$O/shaders/$f" ] || echo "not built: $f"; done
  [ $bad = 0 ] && echo "all built shaders identical to $REF"
fi
