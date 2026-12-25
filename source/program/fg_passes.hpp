#pragma once
// Reference 11.1
#include <cstdint>
#include "FidelityFX/host/ffx_opticalflow.h"
#include "FidelityFX/host/ffx_frameinterpolation.h"

namespace fg {
    enum FgKind : uint8_t { FG_SRV_TEX, FG_UAV_TEX, FG_SRV_BUF, FG_UAV_BUF, FG_CB };
    enum FgEffect : uint8_t { FG_OPTICALFLOW, FG_FRAMEINTERPOLATION };
    struct FgBind { const char* name; FgKind kind; uint8_t slot; };
    struct FgPassInfo { FgEffect effect; uint32_t ffxPass; uint8_t part; uint8_t half; const FgBind* binds; int count; };

    inline constexpr FgBind kb_ffx_frameinterpolation_compute_game_vector_field_inpainting_pyramid_pass_p1[] = {
        {"cbFI", FG_CB, 0},
        {"cbInpaintingPyramid", FG_CB, 1},
        {"r_game_motion_vector_field_x", FG_SRV_TEX, 0},
        {"r_game_motion_vector_field_y", FG_SRV_TEX, 1},
        {"rw_inpainting_pyramid0", FG_UAV_TEX, 0},
        {"rw_inpainting_pyramid1", FG_UAV_TEX, 1},
        {"rw_inpainting_pyramid2", FG_UAV_TEX, 2},
        {"rw_inpainting_pyramid3", FG_UAV_TEX, 3},
        {"rw_inpainting_pyramid4", FG_UAV_TEX, 4},
        {"rw_inpainting_pyramid5", FG_UAV_TEX, 5},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_compute_game_vector_field_inpainting_pyramid_pass_p2[] = {
        {"cbInpaintingPyramid", FG_CB, 1},
        {"r_inpainting_pyramid", FG_SRV_TEX, 18},
        {"rw_inpainting_pyramid10", FG_UAV_TEX, 5},
        {"rw_inpainting_pyramid11", FG_UAV_TEX, 6},
        {"rw_inpainting_pyramid5", FG_UAV_TEX, 0},
        {"rw_inpainting_pyramid6", FG_UAV_TEX, 1},
        {"rw_inpainting_pyramid7", FG_UAV_TEX, 2},
        {"rw_inpainting_pyramid8", FG_UAV_TEX, 3},
        {"rw_inpainting_pyramid9", FG_UAV_TEX, 4},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_compute_inpainting_pyramid_pass_p1[] = {
        {"cbFI", FG_CB, 0},
        {"cbInpaintingPyramid", FG_CB, 1},
        {"r_output", FG_SRV_TEX, 0},
        {"rw_inpainting_pyramid0", FG_UAV_TEX, 0},
        {"rw_inpainting_pyramid1", FG_UAV_TEX, 1},
        {"rw_inpainting_pyramid2", FG_UAV_TEX, 2},
        {"rw_inpainting_pyramid3", FG_UAV_TEX, 3},
        {"rw_inpainting_pyramid4", FG_UAV_TEX, 4},
        {"rw_inpainting_pyramid5", FG_UAV_TEX, 5},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_compute_inpainting_pyramid_pass_p2[] = {
        {"cbInpaintingPyramid", FG_CB, 1},
        {"r_inpainting_pyramid", FG_SRV_TEX, 18},
        {"rw_inpainting_pyramid10", FG_UAV_TEX, 5},
        {"rw_inpainting_pyramid11", FG_UAV_TEX, 6},
        {"rw_inpainting_pyramid5", FG_UAV_TEX, 0},
        {"rw_inpainting_pyramid6", FG_UAV_TEX, 1},
        {"rw_inpainting_pyramid7", FG_UAV_TEX, 2},
        {"rw_inpainting_pyramid8", FG_UAV_TEX, 3},
        {"rw_inpainting_pyramid9", FG_UAV_TEX, 4},
    };
#ifdef XC3FSR_DEBUG   // Reference 11.2
    inline constexpr FgBind kb_ffx_frameinterpolation_debug_view_pass[] = {
        {"cbFI", FG_CB, 0},
        {"r_current_interpolation_source", FG_SRV_TEX, 7},
        {"r_disocclusion_mask", FG_SRV_TEX, 4},
        {"r_game_motion_vector_field_x", FG_SRV_TEX, 0},
        {"r_game_motion_vector_field_y", FG_SRV_TEX, 1},
        {"r_inpainting_pyramid", FG_SRV_TEX, 6},
        {"r_optical_flow_motion_vector_field_x", FG_SRV_TEX, 2},
        {"r_optical_flow_motion_vector_field_y", FG_SRV_TEX, 3},
        {"r_present_backbuffer", FG_SRV_TEX, 5},
        {"rw_output", FG_UAV_TEX, 0},
    };
#endif
    inline constexpr FgBind kb_ffx_frameinterpolation_disocclusion_mask_pass[] = {
        {"cbFI", FG_CB, 0},
        {"r_dilated_depth", FG_SRV_TEX, 3},
        {"r_game_motion_vector_field_x", FG_SRV_TEX, 0},
        {"r_game_motion_vector_field_y", FG_SRV_TEX, 1},
        {"r_inpainting_pyramid", FG_SRV_TEX, 5},
        {"r_reconstructed_depth_interpolated_frame", FG_SRV_TEX, 4},
        {"r_reconstructed_depth_previous_frame", FG_SRV_TEX, 2},
        {"rw_disocclusion_mask", FG_UAV_TEX, 0},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_disocclusion_mask_pass_t2[] = {
        {"cbFI", FG_CB, 0},
        {"r_dilated_depth", FG_SRV_TEX, 3},
        {"r_game_motion_vector_field_x", FG_SRV_TEX, 0},
        {"r_game_motion_vector_field_y", FG_SRV_TEX, 1},
        {"r_inpainting_pyramid", FG_SRV_TEX, 5},
        {"r_reconstructed_depth_interpolated_frame", FG_SRV_TEX, 4},
        {"r_reconstructed_depth_previous_frame", FG_SRV_TEX, 2},
        {"rw_disocclusion_mask", FG_UAV_TEX, 0},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_game_motion_vector_field_pass[] = {
        {"cbFI", FG_CB, 0},
        {"r_current_interpolation_source", FG_SRV_TEX, 3},
        {"r_dilated_depth", FG_SRV_TEX, 1},
        {"r_dilated_motion_vectors", FG_SRV_TEX, 0},
        {"r_previous_interpolation_source", FG_SRV_TEX, 2},
        {"rw_game_motion_vector_field_x", FG_UAV_TEX, 0},
        {"rw_game_motion_vector_field_y", FG_UAV_TEX, 1},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_game_motion_vector_field_pass_t2[] = {
        {"cbFI", FG_CB, 0},
        {"r_current_interpolation_source", FG_SRV_TEX, 3},
        {"r_dilated_depth", FG_SRV_TEX, 1},
        {"r_dilated_motion_vectors", FG_SRV_TEX, 0},
        {"r_previous_interpolation_source", FG_SRV_TEX, 2},
        {"rw_game_motion_vector_field_x", FG_UAV_TEX, 0},
        {"rw_game_motion_vector_field_y", FG_UAV_TEX, 1},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_inpainting_pass[] = {
        {"cbFI", FG_CB, 0},
        {"r_current_interpolation_source", FG_SRV_TEX, 3},
        {"r_inpainting_pyramid", FG_SRV_TEX, 1},
        {"r_optical_flow_scd", FG_SRV_TEX, 0},
        {"r_present_backbuffer", FG_SRV_TEX, 2},
        {"rw_output", FG_UAV_TEX, 0},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_optical_flow_vector_field_pass[] = {
        {"cbFI", FG_CB, 0},
        {"r_current_interpolation_source", FG_SRV_TEX, 4},
        {"r_optical_flow", FG_SRV_TEX, 0},
        {"r_previous_interpolation_source", FG_SRV_TEX, 3},
        {"rw_optical_flow_motion_vector_field_x", FG_UAV_TEX, 0},
        {"rw_optical_flow_motion_vector_field_y", FG_UAV_TEX, 1},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_optical_flow_vector_field_pass_t2[] = {
        {"cbFI", FG_CB, 0},
        {"r_current_interpolation_source", FG_SRV_TEX, 4},
        {"r_optical_flow", FG_SRV_TEX, 0},
        {"r_previous_interpolation_source", FG_SRV_TEX, 3},
        {"rw_optical_flow_motion_vector_field_x", FG_UAV_TEX, 0},
        {"rw_optical_flow_motion_vector_field_y", FG_UAV_TEX, 1},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_pass[] = {
        {"cbFI", FG_CB, 0},
        {"r_counters", FG_SRV_BUF, 8},
        {"r_current_interpolation_source", FG_SRV_TEX, 5},
        {"r_disocclusion_mask", FG_SRV_TEX, 6},
        {"r_game_motion_vector_field_x", FG_SRV_TEX, 0},
        {"r_game_motion_vector_field_y", FG_SRV_TEX, 1},
        {"r_inpainting_pyramid", FG_SRV_TEX, 7},
        {"r_optical_flow_motion_vector_field_x", FG_SRV_TEX, 2},
        {"r_optical_flow_motion_vector_field_y", FG_SRV_TEX, 3},
        {"r_previous_interpolation_source", FG_SRV_TEX, 4},
        {"rw_output", FG_UAV_TEX, 0},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_pass_t2[] = {
        {"cbFI", FG_CB, 0},
        {"r_counters", FG_SRV_BUF, 8},
        {"r_current_interpolation_source", FG_SRV_TEX, 5},
        {"r_disocclusion_mask", FG_SRV_TEX, 6},
        {"r_game_motion_vector_field_x", FG_SRV_TEX, 0},
        {"r_game_motion_vector_field_y", FG_SRV_TEX, 1},
        {"r_inpainting_pyramid", FG_SRV_TEX, 7},
        {"r_optical_flow_motion_vector_field_x", FG_SRV_TEX, 2},
        {"r_optical_flow_motion_vector_field_y", FG_SRV_TEX, 3},
        {"r_previous_interpolation_source", FG_SRV_TEX, 4},
        {"rw_output", FG_UAV_TEX, 0},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_reconstruct_and_dilate_pass[] = {
        {"cbFI", FG_CB, 0},
        {"r_input_depth", FG_SRV_TEX, 1},
        {"r_input_motion_vectors", FG_SRV_TEX, 0},
        {"rw_dilated_depth", FG_UAV_TEX, 2},
        {"rw_dilated_motion_vectors", FG_UAV_TEX, 1},
        {"rw_reconstructed_depth_previous_frame", FG_UAV_TEX, 0},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_reconstruct_previous_depth_pass[] = {
        {"cbFI", FG_CB, 0},
        {"r_dilated_depth", FG_SRV_TEX, 1},
        {"r_dilated_motion_vectors", FG_SRV_TEX, 0},
        {"rw_reconstructed_depth_interpolated_frame", FG_UAV_TEX, 0},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_reconstruct_previous_depth_pass_t2[] = {
        {"cbFI", FG_CB, 0},
        {"r_dilated_depth", FG_SRV_TEX, 1},
        {"r_dilated_motion_vectors", FG_SRV_TEX, 0},
        {"rw_reconstructed_depth_interpolated_frame", FG_UAV_TEX, 0},
    };
    inline constexpr FgBind kb_ffx_frameinterpolation_setup_pass[] = {
        {"cbFI", FG_CB, 0},
        {"r_optical_flow_scd", FG_SRV_TEX, 0},
        {"rw_counters", FG_UAV_BUF, 6},
        {"rw_game_motion_vector_field_x", FG_UAV_TEX, 0},
        {"rw_game_motion_vector_field_y", FG_UAV_TEX, 1},
        {"rw_optical_flow_motion_vector_field_x", FG_UAV_TEX, 2},
        {"rw_optical_flow_motion_vector_field_y", FG_UAV_TEX, 3},
    };
    inline constexpr FgBind kb_ffx_opticalflow_compute_luminance_pyramid_pass[] = {
        {"rw_optical_flow_input", FG_UAV_TEX, 0},
        {"rw_optical_flow_input_level_1", FG_UAV_TEX, 1},
        {"rw_optical_flow_input_level_2", FG_UAV_TEX, 2},
        {"rw_optical_flow_input_level_3", FG_UAV_TEX, 3},
        {"rw_optical_flow_input_level_4", FG_UAV_TEX, 4},
        {"rw_optical_flow_input_level_5", FG_UAV_TEX, 5},
        {"rw_optical_flow_input_level_6", FG_UAV_TEX, 6},
    };
    inline constexpr FgBind kb_ffx_opticalflow_compute_optical_flow_advanced_pass_v5[] = {
        {"cbOF", FG_CB, 0},
        {"r_optical_flow_input", FG_SRV_TEX, 0},
        {"r_optical_flow_previous_input", FG_SRV_TEX, 1},
        {"rw_optical_flow", FG_UAV_TEX, 0},
        {"rw_optical_flow_scd_output", FG_UAV_TEX, 1},
    };
    inline constexpr FgBind kb_ffx_opticalflow_compute_scd_divergence_pass[] = {
        {"rw_optical_flow_scd_histogram", FG_UAV_TEX, 0},
        {"rw_optical_flow_scd_output", FG_UAV_TEX, 3},
        {"rw_optical_flow_scd_previous_histogram", FG_UAV_TEX, 1},
        {"rw_optical_flow_scd_temp", FG_UAV_TEX, 2},
    };
    inline constexpr FgBind kb_ffx_opticalflow_filter_optical_flow_pass_v5[] = {
        {"r_optical_flow_previous", FG_SRV_TEX, 0},
        {"rw_optical_flow", FG_UAV_TEX, 0},
    };
    inline constexpr FgBind kb_ffx_opticalflow_generate_scd_histogram_pass[] = {
        {"cbOF", FG_CB, 0},
        {"r_optical_flow_input", FG_SRV_TEX, 0},
        {"rw_optical_flow_scd_histogram", FG_UAV_TEX, 0},
    };
    inline constexpr FgBind kb_ffx_opticalflow_prepare_luma_pass[] = {
        {"cbOF", FG_CB, 0},
        {"r_input_color", FG_SRV_TEX, 0},
        {"rw_optical_flow_input", FG_UAV_TEX, 0},
    };
    inline constexpr FgBind kb_ffx_opticalflow_scale_optical_flow_advanced_pass_v5[] = {
        {"cbOF", FG_CB, 0},
        {"r_optical_flow", FG_SRV_TEX, 2},
        {"r_optical_flow_input", FG_SRV_TEX, 0},
        {"r_optical_flow_previous_input", FG_SRV_TEX, 1},
        {"rw_optical_flow_next_level", FG_UAV_TEX, 0},
        {"rw_optical_flow_scd_output", FG_UAV_TEX, 1},
    };

    // Reference 11.3
    inline constexpr uint32_t kFgScratchPerWarp = 0u;

    enum FgPassId { FGP_FRAMEINTERPOLATION_COMPUTE_GAME_VECTOR_FIELD_INPAINTING_PYRAMID_PASS_P1, FGP_FRAMEINTERPOLATION_COMPUTE_GAME_VECTOR_FIELD_INPAINTING_PYRAMID_PASS_P2, FGP_FRAMEINTERPOLATION_COMPUTE_INPAINTING_PYRAMID_PASS_P1, FGP_FRAMEINTERPOLATION_COMPUTE_INPAINTING_PYRAMID_PASS_P2, FGP_FRAMEINTERPOLATION_DISOCCLUSION_MASK_PASS, FGP_FRAMEINTERPOLATION_DISOCCLUSION_MASK_PASS_T2, FGP_FRAMEINTERPOLATION_GAME_MOTION_VECTOR_FIELD_PASS, FGP_FRAMEINTERPOLATION_GAME_MOTION_VECTOR_FIELD_PASS_T2, FGP_FRAMEINTERPOLATION_INPAINTING_PASS, FGP_FRAMEINTERPOLATION_OPTICAL_FLOW_VECTOR_FIELD_PASS, FGP_FRAMEINTERPOLATION_OPTICAL_FLOW_VECTOR_FIELD_PASS_T2, FGP_FRAMEINTERPOLATION_PASS, FGP_FRAMEINTERPOLATION_PASS_T2, FGP_FRAMEINTERPOLATION_RECONSTRUCT_AND_DILATE_PASS, FGP_FRAMEINTERPOLATION_RECONSTRUCT_PREVIOUS_DEPTH_PASS, FGP_FRAMEINTERPOLATION_RECONSTRUCT_PREVIOUS_DEPTH_PASS_T2, FGP_FRAMEINTERPOLATION_SETUP_PASS, FGP_OPTICALFLOW_COMPUTE_LUMINANCE_PYRAMID_PASS, FGP_OPTICALFLOW_COMPUTE_OPTICAL_FLOW_ADVANCED_PASS_V5, FGP_OPTICALFLOW_COMPUTE_SCD_DIVERGENCE_PASS, FGP_OPTICALFLOW_FILTER_OPTICAL_FLOW_PASS_V5, FGP_OPTICALFLOW_GENERATE_SCD_HISTOGRAM_PASS, FGP_OPTICALFLOW_PREPARE_LUMA_PASS, FGP_OPTICALFLOW_SCALE_OPTICAL_FLOW_ADVANCED_PASS_V5,
#ifdef XC3FSR_DEBUG
        FGP_FRAMEINTERPOLATION_DEBUG_VIEW_PASS,
#endif
        FGP_COUNT };
    inline constexpr FgPassInfo kFgPasses[FGP_COUNT] = {
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_GAME_VECTOR_FIELD_INPAINTING_PYRAMID, 1, 0, kb_ffx_frameinterpolation_compute_game_vector_field_inpainting_pyramid_pass_p1, 10},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_GAME_VECTOR_FIELD_INPAINTING_PYRAMID, 2, 0, kb_ffx_frameinterpolation_compute_game_vector_field_inpainting_pyramid_pass_p2, 9},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_INPAINTING_PYRAMID, 1, 0, kb_ffx_frameinterpolation_compute_inpainting_pyramid_pass_p1, 9},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_INPAINTING_PYRAMID, 2, 0, kb_ffx_frameinterpolation_compute_inpainting_pyramid_pass_p2, 9},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_DISOCCLUSION_MASK, 0, 0, kb_ffx_frameinterpolation_disocclusion_mask_pass, 8},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_DISOCCLUSION_MASK, 0, 1, kb_ffx_frameinterpolation_disocclusion_mask_pass_t2, 8},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_GAME_MOTION_VECTOR_FIELD, 0, 0, kb_ffx_frameinterpolation_game_motion_vector_field_pass, 7},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_GAME_MOTION_VECTOR_FIELD, 0, 1, kb_ffx_frameinterpolation_game_motion_vector_field_pass_t2, 7},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_INPAINTING, 0, 0, kb_ffx_frameinterpolation_inpainting_pass, 6},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_OPTICAL_FLOW_VECTOR_FIELD, 0, 0, kb_ffx_frameinterpolation_optical_flow_vector_field_pass, 6},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_OPTICAL_FLOW_VECTOR_FIELD, 0, 1, kb_ffx_frameinterpolation_optical_flow_vector_field_pass_t2, 6},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_INTERPOLATION, 0, 0, kb_ffx_frameinterpolation_pass, 11},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_INTERPOLATION, 0, 1, kb_ffx_frameinterpolation_pass_t2, 11},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_RECONSTRUCT_AND_DILATE, 0, 0, kb_ffx_frameinterpolation_reconstruct_and_dilate_pass, 6},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_RECONSTRUCT_PREV_DEPTH, 0, 0, kb_ffx_frameinterpolation_reconstruct_previous_depth_pass, 4},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_RECONSTRUCT_PREV_DEPTH, 0, 1, kb_ffx_frameinterpolation_reconstruct_previous_depth_pass_t2, 4},
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_SETUP, 0, 0, kb_ffx_frameinterpolation_setup_pass, 7},
        {FG_OPTICALFLOW, FFX_OPTICALFLOW_PASS_GENERATE_OPTICAL_FLOW_INPUT_PYRAMID, 0, 0, kb_ffx_opticalflow_compute_luminance_pyramid_pass, 7},
        {FG_OPTICALFLOW, FFX_OPTICALFLOW_PASS_COMPUTE_OPTICAL_FLOW_ADVANCED_V5, 0, 0, kb_ffx_opticalflow_compute_optical_flow_advanced_pass_v5, 5},
        {FG_OPTICALFLOW, FFX_OPTICALFLOW_PASS_COMPUTE_SCD_DIVERGENCE, 0, 0, kb_ffx_opticalflow_compute_scd_divergence_pass, 4},
        {FG_OPTICALFLOW, FFX_OPTICALFLOW_PASS_FILTER_OPTICAL_FLOW_V5, 0, 0, kb_ffx_opticalflow_filter_optical_flow_pass_v5, 2},
        {FG_OPTICALFLOW, FFX_OPTICALFLOW_PASS_GENERATE_SCD_HISTOGRAM, 0, 0, kb_ffx_opticalflow_generate_scd_histogram_pass, 3},
        {FG_OPTICALFLOW, FFX_OPTICALFLOW_PASS_PREPARE_LUMA, 0, 0, kb_ffx_opticalflow_prepare_luma_pass, 3},
        {FG_OPTICALFLOW, FFX_OPTICALFLOW_PASS_SCALE_OPTICAL_FLOW_ADVANCED_V5, 0, 0, kb_ffx_opticalflow_scale_optical_flow_advanced_pass_v5, 6},
#ifdef XC3FSR_DEBUG
        {FG_FRAMEINTERPOLATION, FFX_FRAMEINTERPOLATION_PASS_DEBUG_VIEW, 0, 0, kb_ffx_frameinterpolation_debug_view_pass, 10},
#endif
    };
}
