#!/bin/bash
# build_pass.sh <pass name e.g. shading_change_pyramid> <out dir> [extra glslang flags...]: FP32 pass -> SPIR-V for nvn_pipeline.sh
# (spirv-opt --loop-unroll -O: unrolled [[unroll]] loops keep small arrays out of local memory)
P=$1; OUT=$2; shift 2
ROOT=$(cd "$(dirname "$0")/.." && pwd); GPU=$ROOT/fidelityfx/gpu; SDKSH=$ROOT/fidelityfx/shaders
DEFS="-DFFX_GPU=1 -DFFX_GLSL=1 -DFFX_HALF=0 -DFFX_SPD_NO_WAVE_OPERATIONS=1
 -DFFX_FSR3UPSCALER_OPTION_UPSAMPLE_SAMPLERS_USE_DATA_HALF=0 -DFFX_FSR3UPSCALER_OPTION_ACCUMULATE_SAMPLERS_USE_DATA_HALF=0
 -DFFX_FSR3UPSCALER_OPTION_REPROJECT_SAMPLERS_USE_DATA_HALF=0 -DFFX_FSR3UPSCALER_OPTION_POSTPROCESSLOCKSTATUS_SAMPLERS_USE_DATA_HALF=0
 -DFFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE=2 -DFFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE=${REPROJECT_LANCZOS:-0}
 -DFFX_FSR3UPSCALER_OPTION_HDR_COLOR_INPUT=1 -DFFX_FSR3UPSCALER_OPTION_LOW_RESOLUTION_MOTION_VECTORS=1
 -DFFX_FSR3UPSCALER_OPTION_JITTERED_MOTION_VECTORS=${JITTERED_MV:-1} -DFFX_FSR3UPSCALER_OPTION_INVERTED_DEPTH=0
 -DFFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING=0"
mkdir -p $OUT
glslangValidator -V --target-env vulkan1.1 -S comp $DEFS "$@" -I$GPU -I$GPU/fsr3upscaler $SDKSH/fsr3upscaler/ffx_fsr3upscaler_${P}_pass.glsl -o $OUT/raw.spv | grep -E "ERROR" ; \
spirv-opt --loop-unroll -O $OUT/raw.spv -o $OUT/ffx_fsr3upscaler_${P}_pass.spv && rm $OUT/raw.spv && spirv-val --target-env vulkan1.1 $OUT/ffx_fsr3upscaler_${P}_pass.spv
