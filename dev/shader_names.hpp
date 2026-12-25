#pragma once
namespace fsr {
    inline constexpr const char* kPassNames[] = {
        "prepare_inputs",
        "shading_change_pyramid",
        "shading_change",
        "prepare_reactivity",
        "luma_instability",
        "accumulate",
        "rcas",
        "accumulate_sharp",
        "accumulate_li",
        "accumulate_li_sharp",
        "shading_change_pyramid_fast",
        "prepare_reactivity_nolocks",
        "accumulate_li_bil",
        "accumulate_li_bil_sharp",
        "accumulate_nl",
        "accumulate_nl_sharp",
        "accumulate_nl_bil",
        "accumulate_nl_bil_sharp",
        "prepare_inputs_tmaa",
        "tmaa_bloom",
        "tmaa_bloom_raw",
        "prepare_inputs_tmaa_depth",
        "tmaa_bloom_fsr",
        "rcas_adapt",
        "tmaa_bloom_raw_xcde",
        "tmaa_bloom_fsr_xcde",
#ifdef XC3FSR_DEBUG
        "mvdebug",
        "fsrprobe",
#endif
    };
}
namespace fg {
    inline constexpr const char* kFgPassNames[] = {
        "fg/ffx_frameinterpolation_compute_game_vector_field_inpainting_pyramid_pass_p1",
        "fg/ffx_frameinterpolation_compute_game_vector_field_inpainting_pyramid_pass_p2",
        "fg/ffx_frameinterpolation_compute_inpainting_pyramid_pass_p1",
        "fg/ffx_frameinterpolation_compute_inpainting_pyramid_pass_p2",
        "fg/ffx_frameinterpolation_disocclusion_mask_pass",
        "fg/ffx_frameinterpolation_disocclusion_mask_pass_t2",
        "fg/ffx_frameinterpolation_game_motion_vector_field_pass",
        "fg/ffx_frameinterpolation_game_motion_vector_field_pass_t2",
        "fg/ffx_frameinterpolation_inpainting_pass",
        "fg/ffx_frameinterpolation_optical_flow_vector_field_pass",
        "fg/ffx_frameinterpolation_optical_flow_vector_field_pass_t2",
        "fg/ffx_frameinterpolation_pass",
        "fg/ffx_frameinterpolation_pass_t2",
        "fg/ffx_frameinterpolation_reconstruct_and_dilate_pass",
        "fg/ffx_frameinterpolation_reconstruct_previous_depth_pass",
        "fg/ffx_frameinterpolation_reconstruct_previous_depth_pass_t2",
        "fg/ffx_frameinterpolation_setup_pass",
        "fg/ffx_opticalflow_compute_luminance_pyramid_pass",
        "fg/ffx_opticalflow_compute_optical_flow_advanced_pass_v5",
        "fg/ffx_opticalflow_compute_scd_divergence_pass",
        "fg/ffx_opticalflow_filter_optical_flow_pass_v5",
        "fg/ffx_opticalflow_generate_scd_histogram_pass",
        "fg/ffx_opticalflow_prepare_luma_pass",
        "fg/ffx_opticalflow_scale_optical_flow_advanced_pass_v5",
#ifdef XC3FSR_DEBUG
        "fg/ffx_frameinterpolation_debug_view_pass",
#endif
    };
}
