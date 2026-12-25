#!/bin/bash
# Compile the result with GLSLC_ARGS="--fast-math-mask 0x22 --prioritize-consecutive-tex" (nvn_pipeline.sh, or fm_all.sh):
# 64 registers instead of 72, accumulate 3.18 -> 2.94 ms on the console (p30), image unchanged.
# accumulate: AMD's paired upsample (FFX_HALF=1 + XC2FSR_PAIRED_16BIT, every *_SAMPLERS_USE_DATA_HALF=0) with its math
# forced back to 32-bit floats (XC2FSR_PAIRED_FP32): 1233 instructions / 72 registers, the fastest on the console
# (GPU 64% vs 65% for the non-paired FFX_HALF=1 build and 67% for FFX_HALF=0).
# Real fp16 instructions break the image on the console (even with only the sample offsets in fp16); cause not found.
# spirv-opt: -O's pass list WITHOUT --simplify-instructions (SPIRV-Tools v2025.1 folds OpBitcast of a v2half constant
# to uint wrongly).
# usage: build_accumulate.sh <out dir with the .spv for nvn_pipeline.sh> (env APPLY_SHARPENING, EXTRA_DEFS)
ROOT=$(cd "$(dirname "$0")/.." && pwd); SDK=$ROOT/fidelityfx; OUT=$1; GPU=$SDK/gpu
mkdir -p $OUT
DEFS="-DFFX_GPU=1 -DFFX_GLSL=1 -DFFX_HALF=1 -DFFX_SPD_NO_WAVE_OPERATIONS=1 -DFFX_FSR3UPSCALER_OPTION_UPSAMPLE_SAMPLERS_USE_DATA_HALF=0 -DFFX_FSR3UPSCALER_OPTION_ACCUMULATE_SAMPLERS_USE_DATA_HALF=0 -DFFX_FSR3UPSCALER_OPTION_REPROJECT_SAMPLERS_USE_DATA_HALF=0 -DFFX_FSR3UPSCALER_OPTION_POSTPROCESSLOCKSTATUS_SAMPLERS_USE_DATA_HALF=0 -DFFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE=2 -DFFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE=2 -DFFX_FSR3UPSCALER_OPTION_HDR_COLOR_INPUT=1 -DFFX_FSR3UPSCALER_OPTION_LOW_RESOLUTION_MOTION_VECTORS=1 -DFFX_FSR3UPSCALER_OPTION_JITTERED_MOTION_VECTORS=1 -DFFX_FSR3UPSCALER_OPTION_INVERTED_DEPTH=0 -DFFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING=${APPLY_SHARPENING:-0} -DXC2FSR_PAIRED_16BIT=1 -DXC2FSR_PAIRED_FP32=1"
glslangValidator -V --target-env vulkan1.1 -S comp $DEFS $EXTRA_DEFS -I$GPU -I$GPU/fsr3upscaler $SDK/shaders/fsr3upscaler/ffx_fsr3upscaler_accumulate_pass.glsl -o $OUT/acc_raw.spv
spirv-opt --wrap-opkill --eliminate-dead-branches --merge-return --inline-entry-points-exhaustive --eliminate-dead-functions --eliminate-dead-code-aggressive --private-to-local --eliminate-local-single-block --eliminate-local-single-store --eliminate-dead-code-aggressive --scalar-replacement=100 --convert-local-access-chains --eliminate-local-single-block --eliminate-local-single-store --eliminate-dead-code-aggressive --ssa-rewrite --eliminate-dead-code-aggressive --ccp --eliminate-dead-code-aggressive --loop-unroll --eliminate-dead-branches --redundancy-elimination --combine-access-chains --scalar-replacement=100 --convert-local-access-chains --eliminate-local-single-block --eliminate-local-single-store --eliminate-dead-code-aggressive --ssa-rewrite --eliminate-dead-code-aggressive --vector-dce --eliminate-dead-inserts --eliminate-dead-branches --if-conversion --copy-propagate-arrays --reduce-load-size --eliminate-dead-code-aggressive --merge-blocks --redundancy-elimination --eliminate-dead-branches --merge-blocks $OUT/acc_raw.spv -o $OUT/ffx_fsr3upscaler_accumulate_pass.spv
rm $OUT/acc_raw.spv
spirv-val --target-env vulkan1.1 $OUT/ffx_fsr3upscaler_accumulate_pass.spv
