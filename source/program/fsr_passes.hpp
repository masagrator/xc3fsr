#pragma once
// Reference 18.1
#include <cstdint>

namespace fsr {
    enum BindKind : uint8_t { BIND_UBO, BIND_TEXTURE, BIND_IMAGE, BIND_STORAGE };
    struct PassBind { const char* name; BindKind kind; uint8_t slot; };
    struct PassInfo { const PassBind* binds; int count; };

    inline constexpr PassBind k_prepare_inputs[] = {
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"cbNvnDims_t", BIND_UBO, 2},
        {"r_input_color_jittered", BIND_TEXTURE, 2},
        {"r_input_depth", BIND_TEXTURE, 1},
        {"r_input_motion_vectors", BIND_TEXTURE, 0},
        {"rw_current_luma", BIND_IMAGE, 4},
        {"rw_dilated_depth", BIND_IMAGE, 1},
        {"rw_dilated_motion_vectors", BIND_IMAGE, 0},
        {"rw_farthest_depth_mip1", BIND_IMAGE, 3},
        {"rw_reconstructed_previous_nearest_depth", BIND_IMAGE, 2},
    };
    inline constexpr PassBind k_shading_change_pyramid[] = {
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"cbSPD_t", BIND_UBO, 1},
        {"r_current_luma", BIND_TEXTURE, 0},
        {"r_dilated_motion_vectors", BIND_TEXTURE, 2},
        {"r_previous_luma", BIND_TEXTURE, 1},
        // Reference 18.2
        {"rw_spd_mip0", BIND_IMAGE, 0},
        {"rw_spd_mip1", BIND_IMAGE, 1},
        {"rw_spd_mip2", BIND_IMAGE, 2},
    };
    inline constexpr PassBind k_shading_change[] = {
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"cbNvnDims_t", BIND_UBO, 2},
        {"r_spd_mips", BIND_TEXTURE, 0},
        {"rw_shading_change", BIND_IMAGE, 0},
    };
    inline constexpr PassBind k_prepare_reactivity[] = {
        // Reference 18.3
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"cbNvnDims_t", BIND_UBO, 2},
        {"r_accumulation", BIND_TEXTURE, 5},
        {"r_current_luma", BIND_TEXTURE, 7},
        {"r_dilated_depth", BIND_TEXTURE, 2},
        {"r_dilated_motion_vectors", BIND_TEXTURE, 1},
        {"r_reconstructed_previous_nearest_depth", BIND_TEXTURE, 0},
        {"r_shading_change", BIND_TEXTURE, 6},
        {"rw_accumulation", BIND_IMAGE, 2},
        {"rw_dilated_reactive_masks", BIND_IMAGE, 0},
        {"rw_new_locks", BIND_IMAGE, 1},
    };
    inline constexpr PassBind k_luma_instability[] = {
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"r_current_luma", BIND_TEXTURE, 6},
        {"r_dilated_motion_vectors", BIND_TEXTURE, 2},
        {"r_dilated_reactive_masks", BIND_TEXTURE, 1},
        {"r_luma_history", BIND_TEXTURE, 4},
        {"rw_luma_history", BIND_IMAGE, 0},
        {"rw_luma_instability", BIND_IMAGE, 1},
    };
    inline constexpr PassBind k_accumulate[] = {
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"cbNvnDims_t", BIND_UBO, 2},
        {"r_dilated_motion_vectors", BIND_TEXTURE, 2},
        {"r_dilated_reactive_masks", BIND_TEXTURE, 1},
        {"r_farthest_depth_mip1", BIND_TEXTURE, 5},
        {"r_input_color_jittered", BIND_TEXTURE, 8},
        {"r_internal_upscaled_color", BIND_TEXTURE, 3},
        {"r_luma_instability", BIND_TEXTURE, 7},
        {"rw_internal_upscaled_color", BIND_IMAGE, 0},
        {"rw_new_locks", BIND_IMAGE, 2},
        {"rw_reconstructed_previous_nearest_depth", BIND_IMAGE, 3},
        {"rw_upscaled_output", BIND_IMAGE, 1},
    };
    inline constexpr PassBind k_rcas[] = {
        {"cbRCAS_t", BIND_UBO, 1},
        {"r_rcas_input", BIND_TEXTURE, 1},
        {"rw_upscaled_output", BIND_IMAGE, 0},
    };

    // Reference 18.4
    inline constexpr PassBind k_accumulate_sharp[] = {
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"cbNvnDims_t", BIND_UBO, 2},
        {"r_dilated_motion_vectors", BIND_TEXTURE, 2},
        {"r_dilated_reactive_masks", BIND_TEXTURE, 1},
        {"r_farthest_depth_mip1", BIND_TEXTURE, 5},
        {"r_input_color_jittered", BIND_TEXTURE, 8},
        {"r_internal_upscaled_color", BIND_TEXTURE, 3},
        {"r_luma_instability", BIND_TEXTURE, 7},
        {"rw_internal_upscaled_color", BIND_IMAGE, 0},
        {"rw_new_locks", BIND_IMAGE, 1},
        {"rw_reconstructed_previous_nearest_depth", BIND_IMAGE, 2},
    };

    // Reference 18.5
    inline constexpr PassBind k_accumulate_li[] = {
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"cbNvnDims_t", BIND_UBO, 2},
        {"r_current_luma", BIND_TEXTURE, 6},
        {"r_dilated_motion_vectors", BIND_TEXTURE, 2},
        {"r_dilated_reactive_masks", BIND_TEXTURE, 1},
        {"r_farthest_depth_mip1", BIND_TEXTURE, 5},
        {"r_input_color_jittered", BIND_TEXTURE, 8},
        {"r_internal_upscaled_color", BIND_TEXTURE, 3},
        {"r_luma_history", BIND_TEXTURE, 7},
        {"rw_internal_upscaled_color", BIND_IMAGE, 0},
        {"rw_luma_history", BIND_IMAGE, 3},
        {"rw_new_locks", BIND_IMAGE, 2},
        {"rw_reconstructed_previous_nearest_depth", BIND_IMAGE, 4},
        {"rw_upscaled_output", BIND_IMAGE, 1},
    };
    inline constexpr PassBind k_accumulate_li_sharp[] = {
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"cbNvnDims_t", BIND_UBO, 2},
        {"r_current_luma", BIND_TEXTURE, 6},
        {"r_dilated_motion_vectors", BIND_TEXTURE, 2},
        {"r_dilated_reactive_masks", BIND_TEXTURE, 1},
        {"r_farthest_depth_mip1", BIND_TEXTURE, 5},
        {"r_input_color_jittered", BIND_TEXTURE, 8},
        {"r_internal_upscaled_color", BIND_TEXTURE, 3},
        {"r_luma_history", BIND_TEXTURE, 7},
        {"rw_internal_upscaled_color", BIND_IMAGE, 0},
        {"rw_luma_history", BIND_IMAGE, 2},
        {"rw_new_locks", BIND_IMAGE, 1},
        {"rw_reconstructed_previous_nearest_depth", BIND_IMAGE, 3},
    };

    // Reference 18.6
    inline constexpr PassBind k_accumulate_nl[] = {
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"cbNvnDims_t", BIND_UBO, 2},
        {"r_dilated_motion_vectors", BIND_TEXTURE, 2},
        {"r_dilated_reactive_masks", BIND_TEXTURE, 1},
        {"r_farthest_depth_mip1", BIND_TEXTURE, 5},
        {"r_input_color_jittered", BIND_TEXTURE, 8},
        {"r_internal_upscaled_color", BIND_TEXTURE, 3},
        {"rw_internal_upscaled_color", BIND_IMAGE, 0},
        {"rw_new_locks", BIND_IMAGE, 2},
        {"rw_reconstructed_previous_nearest_depth", BIND_IMAGE, 3},
        {"rw_upscaled_output", BIND_IMAGE, 1},
    };
    inline constexpr PassBind k_accumulate_nl_sharp[] = {
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"cbNvnDims_t", BIND_UBO, 2},
        {"r_dilated_motion_vectors", BIND_TEXTURE, 2},
        {"r_dilated_reactive_masks", BIND_TEXTURE, 1},
        {"r_farthest_depth_mip1", BIND_TEXTURE, 5},
        {"r_input_color_jittered", BIND_TEXTURE, 8},
        {"r_internal_upscaled_color", BIND_TEXTURE, 3},
        {"rw_internal_upscaled_color", BIND_IMAGE, 0},
        {"rw_new_locks", BIND_IMAGE, 1},
        {"rw_reconstructed_previous_nearest_depth", BIND_IMAGE, 2},
    };

    // Reference 18.7
    inline constexpr PassBind k_prepare_inputs_tmaa[] = {
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"cbNvnDims_t", BIND_UBO, 2},
        {"r_input_color_jittered", BIND_TEXTURE, 2},
        {"r_input_depth", BIND_TEXTURE, 1},
        {"r_input_motion_vectors", BIND_TEXTURE, 0},
        {"r_xc2_bloom_in", BIND_TEXTURE, 20},
        {"r_xc2_bloom_prev", BIND_TEXTURE, 21},
        {"rw_current_luma", BIND_IMAGE, 4},
        {"rw_dilated_depth", BIND_IMAGE, 1},
        {"rw_dilated_motion_vectors", BIND_IMAGE, 0},
        {"rw_farthest_depth_mip1", BIND_IMAGE, 3},
        {"rw_reconstructed_previous_nearest_depth", BIND_IMAGE, 2},
        {"rw_xc2_bloom_out", BIND_IMAGE, 6},
        {"rw_xc2_depth_out", BIND_IMAGE, 5},
    };

    // Reference 18.8
    inline constexpr PassBind k_prepare_inputs_tmaa_depth[] = {
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"cbNvnDims_t", BIND_UBO, 2},
        {"r_input_color_jittered", BIND_TEXTURE, 2},
        {"r_input_depth", BIND_TEXTURE, 1},
        {"r_input_motion_vectors", BIND_TEXTURE, 0},
        {"rw_current_luma", BIND_IMAGE, 4},
        {"rw_dilated_depth", BIND_IMAGE, 1},
        {"rw_dilated_motion_vectors", BIND_IMAGE, 0},
        {"rw_farthest_depth_mip1", BIND_IMAGE, 3},
        {"rw_reconstructed_previous_nearest_depth", BIND_IMAGE, 2},
        {"rw_xc2_depth_out", BIND_IMAGE, 5},
    };

    // Reference 18.9
    inline constexpr PassBind k_tmaa_bloom_fsr[] = {
        {"cbTmaaRaw_t", BIND_UBO, 1},
        {"tCurDepth", BIND_TEXTURE, 0},
        {"tVelocity", BIND_TEXTURE, 1},
        {"tCurHDR", BIND_TEXTURE, 2},
        {"tPrevHDR", BIND_TEXTURE, 3},
        {"tRespMask", BIND_TEXTURE, 4},
        {"tCurBloom", BIND_TEXTURE, 6},
        {"tPrevBloom", BIND_TEXTURE, 7},
        {"tFsrColor", BIND_TEXTURE, 8},
        {"rw_bloom_out", BIND_IMAGE, 0},
    };

    // Reference 18.11
    inline constexpr PassBind k_prepare_reactivity_nolocks[] = {
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"cbNvnDims_t", BIND_UBO, 2},
        {"r_accumulation", BIND_TEXTURE, 5},
        {"r_dilated_depth", BIND_TEXTURE, 2},
        {"r_dilated_motion_vectors", BIND_TEXTURE, 1},
        {"r_reconstructed_previous_nearest_depth", BIND_TEXTURE, 0},
        {"r_shading_change", BIND_TEXTURE, 6},
        {"rw_accumulation", BIND_IMAGE, 1},
        {"rw_dilated_reactive_masks", BIND_IMAGE, 0},
    };

#ifdef XC3FSR_DEBUG   // Reference 18.12
    // Reference 18.13
    inline constexpr PassBind k_mvdebug[] = {
        {"cbMvDebug_t", BIND_UBO, 1},
        {"sbProbe_t", BIND_STORAGE, 0},
        {"r_velocity", BIND_TEXTURE, 0},
        {"r_depth", BIND_TEXTURE, 1},
        {"rw_debug_output", BIND_IMAGE, 0},
    };

    // Reference 18.14
    inline constexpr PassBind k_fsrprobe[] = {
        {"cbProbe_t", BIND_UBO, 1},
        {"cbFSR3UPSCALER_t", BIND_UBO, 0},
        {"sbProbe_t", BIND_STORAGE, 0},
        {"r_dilated_reactive_masks", BIND_TEXTURE, 0},
        {"r_luma_instability", BIND_TEXTURE, 1},
        {"r_dilated_depth", BIND_TEXTURE, 2},
        {"r_dilated_motion_vectors", BIND_TEXTURE, 3},
        {"r_input_color_jittered", BIND_TEXTURE, 4},
        {"p_upscaled", BIND_TEXTURE, 5},
        {"p_accumulation", BIND_TEXTURE, 6},
        {"r_accumulation", BIND_TEXTURE, 7},
        {"p_new_locks", BIND_TEXTURE, 8},
        {"r_current_luma", BIND_TEXTURE, 9},
        {"r_previous_luma", BIND_TEXTURE, 10},
        {"r_internal_upscaled_color", BIND_TEXTURE, 11},
    };

#endif

    // Reference 18.15
    inline constexpr PassBind k_tmaa_bloom[] = {
        {"cbTmaaBloom_t", BIND_UBO, 1},
        {"r_color", BIND_TEXTURE, 0},
        {"r_cur_hdr", BIND_TEXTURE, 1},
        {"r_prev_hdr", BIND_TEXTURE, 2},
        {"r_cur_bloom", BIND_TEXTURE, 3},
        {"r_prev_bloom", BIND_TEXTURE, 4},
        {"r_velocity", BIND_TEXTURE, 5},
        {"r_depth", BIND_TEXTURE, 6},
        {"r_resp_mask", BIND_TEXTURE, 7},
        {"rw_bloom_out", BIND_IMAGE, 0},
    };

    // Reference 18.16
    // Reference 18.22
    inline constexpr PassBind k_tmaa_bloom_raw_xcde[] = {
        {"cbTmaaRaw_t", BIND_UBO, 1},
        {"tVelocity", BIND_TEXTURE, 1},
        {"tCurHDR", BIND_TEXTURE, 2},
        {"tPrevHDR", BIND_TEXTURE, 3},
        {"tRespMask", BIND_TEXTURE, 4},
        {"tVelLen", BIND_TEXTURE, 5},
        {"tCurBloom", BIND_TEXTURE, 6},
        {"tPrevBloom", BIND_TEXTURE, 7},
        {"rw_bloom_out", BIND_IMAGE, 0},
        {"rw_vel_len_out", BIND_IMAGE, 1},
        {"rw_hist_out", BIND_IMAGE, 2},
    };
    inline constexpr PassBind k_tmaa_bloom_fsr_xcde[] = {
        {"cbTmaaRaw_t", BIND_UBO, 1},
        {"tVelocity", BIND_TEXTURE, 1},
        {"tCurHDR", BIND_TEXTURE, 2},
        {"tPrevHDR", BIND_TEXTURE, 3},
        {"tRespMask", BIND_TEXTURE, 4},
        {"tCurBloom", BIND_TEXTURE, 6},
        {"tPrevBloom", BIND_TEXTURE, 7},
        {"tFsrColor", BIND_TEXTURE, 8},
        {"rw_bloom_out", BIND_IMAGE, 0},
    };

    inline constexpr PassBind k_tmaa_bloom_raw[] = {
        {"cbTmaaRaw_t", BIND_UBO, 1},
        {"tCurDepth", BIND_TEXTURE, 0},
        {"tVelocity", BIND_TEXTURE, 1},
        {"tCurHDR", BIND_TEXTURE, 2},
        {"tPrevHDR", BIND_TEXTURE, 3},
        {"tRespMask", BIND_TEXTURE, 4},
        {"tVelLen", BIND_TEXTURE, 5},
        {"tCurBloom", BIND_TEXTURE, 6},
        {"tPrevBloom", BIND_TEXTURE, 7},
        {"rw_bloom_out", BIND_IMAGE, 0},
        {"rw_vel_len_out", BIND_IMAGE, 1},
        {"rw_hist_out", BIND_IMAGE, 2},
    };

    enum PassId { PASS_PREPARE_INPUTS, PASS_SHADING_CHANGE_PYRAMID, PASS_SHADING_CHANGE, PASS_PREPARE_REACTIVITY, PASS_LUMA_INSTABILITY, PASS_ACCUMULATE, PASS_RCAS, PASS_ACCUMULATE_SHARP, PASS_ACCUMULATE_LI, PASS_ACCUMULATE_LI_SHARP, PASS_SHADING_CHANGE_PYRAMID_FAST, PASS_PREPARE_REACTIVITY_NOLOCKS, PASS_ACCUMULATE_LI_BIL, PASS_ACCUMULATE_LI_BIL_SHARP, PASS_ACCUMULATE_NL, PASS_ACCUMULATE_NL_SHARP, PASS_ACCUMULATE_NL_BIL, PASS_ACCUMULATE_NL_BIL_SHARP, PASS_PREPARE_INPUTS_TMAA, PASS_TMAA_BLOOM, PASS_TMAA_BLOOM_RAW, PASS_PREPARE_INPUTS_TMAA_DEPTH, PASS_TMAA_BLOOM_FSR, PASS_RCAS_ADAPT, PASS_TMAA_BLOOM_RAW_XCDE, PASS_TMAA_BLOOM_FSR_XCDE,
#ifdef XC3FSR_DEBUG
        PASS_MVDEBUG, PASS_FSRPROBE,   // Reference 18.17
#endif
        PASS_COUNT };
    inline constexpr PassInfo kPasses[PASS_COUNT] = {
        {k_prepare_inputs, (int)(sizeof(k_prepare_inputs) / sizeof(PassBind))},
        {k_shading_change_pyramid, (int)(sizeof(k_shading_change_pyramid) / sizeof(PassBind))},
        {k_shading_change, (int)(sizeof(k_shading_change) / sizeof(PassBind))},
        {k_prepare_reactivity, (int)(sizeof(k_prepare_reactivity) / sizeof(PassBind))},
        {k_luma_instability, (int)(sizeof(k_luma_instability) / sizeof(PassBind))},
        {k_accumulate, (int)(sizeof(k_accumulate) / sizeof(PassBind))},
        {k_rcas, (int)(sizeof(k_rcas) / sizeof(PassBind))},
        {k_accumulate_sharp, (int)(sizeof(k_accumulate_sharp) / sizeof(PassBind))},
        {k_accumulate_li, (int)(sizeof(k_accumulate_li) / sizeof(PassBind))},
        {k_accumulate_li_sharp, (int)(sizeof(k_accumulate_li_sharp) / sizeof(PassBind))},
        // Reference 18.18
        {k_shading_change_pyramid, (int)(sizeof(k_shading_change_pyramid) / sizeof(PassBind))},
        {k_prepare_reactivity_nolocks, (int)(sizeof(k_prepare_reactivity_nolocks) / sizeof(PassBind))},
        // Reference 18.19
        {k_accumulate_li, (int)(sizeof(k_accumulate_li) / sizeof(PassBind))},
        {k_accumulate_li_sharp, (int)(sizeof(k_accumulate_li_sharp) / sizeof(PassBind))},
        // Reference 18.20
        {k_accumulate_nl, (int)(sizeof(k_accumulate_nl) / sizeof(PassBind))},
        {k_accumulate_nl_sharp, (int)(sizeof(k_accumulate_nl_sharp) / sizeof(PassBind))},
        {k_accumulate_nl, (int)(sizeof(k_accumulate_nl) / sizeof(PassBind))},
        {k_accumulate_nl_sharp, (int)(sizeof(k_accumulate_nl_sharp) / sizeof(PassBind))},
        {k_prepare_inputs_tmaa, (int)(sizeof(k_prepare_inputs_tmaa) / sizeof(PassBind))},
        {k_tmaa_bloom, (int)(sizeof(k_tmaa_bloom) / sizeof(PassBind))},
        {k_tmaa_bloom_raw, (int)(sizeof(k_tmaa_bloom_raw) / sizeof(PassBind))},
        {k_prepare_inputs_tmaa_depth, (int)(sizeof(k_prepare_inputs_tmaa_depth) / sizeof(PassBind))},
        {k_tmaa_bloom_fsr, (int)(sizeof(k_tmaa_bloom_fsr) / sizeof(PassBind))},
        {k_rcas, (int)(sizeof(k_rcas) / sizeof(PassBind))},   // Reference 18.21
        {k_tmaa_bloom_raw_xcde, (int)(sizeof(k_tmaa_bloom_raw_xcde) / sizeof(PassBind))},
        {k_tmaa_bloom_fsr_xcde, (int)(sizeof(k_tmaa_bloom_fsr_xcde) / sizeof(PassBind))},
#ifdef XC3FSR_DEBUG
        {k_mvdebug, (int)(sizeof(k_mvdebug) / sizeof(PassBind))},
        {k_fsrprobe, (int)(sizeof(k_fsrprobe) / sizeof(PassBind))},
#endif
    };
}
