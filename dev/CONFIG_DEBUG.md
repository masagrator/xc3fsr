# xc3fsr debug settings (config_debug.ini)

Debug build only (`make DEBUG=1`). Append the keys to config.ini (same folder); the release build reads none of them
(no log.txt, no probes, no Debug menu page). Keys the debug build also reads: `debug_cut_log_frame`, `debug_probe_frame`,
`debug_skip_sites`, `debug_skip_active`, `debug_hdr_watch`, `debug_dump_site`, `dr_toggle` (fsr.cpp ParseDebugKey,
source/debug/fsr_debug_early.inc). The release settings are in CONFIG.md.

Not ported to Xenoblade Chronicles 3 (their offsets in game.hpp are 0, the keys do nothing): `bloom_probe`, `debug_1080p`,
`debug_frame_probe`, `fog_distance`, `fog_volume`, `clouds`, `effects`, `skip_bloom_*`, `cutscene_serial_render`.

## FSR

| Setting | Default | What it does |
|---|---|---|
| `mv_debug_gain` | `1.0` | Brightness of the debug views (mode 4 / 5). |

## Frame generation

| Setting | Default | What it does |
|---|---|---|
| `fg_debug` | `0` | `1` = AMD's debug view instead of the generated frame, `2` = tear lines on generated frames, `3` = the real frame in the generated frame's place (same pacing: tells pacing problems from bad generated frames), `4` = the same at frame generation's resolution (scaled down and up like a generated frame). |
| `fg_max_jobs` | `0` | Only the first N compute jobs of each frame are recorded (`0` = all). `-1` = starts with 1 job and adds one every 60 frames, each logged ("fg: ramp ..."): the last such line before a GPU crash names the job. With `log = 1` the first two frames list every job. |
| `fg_skip_job` | `0` | Job number N (as the log numbers them) is never recorded (`0` = none). |
| `fg_ramp_from` | `1` | The ramp (`fg_max_jobs = -1`) starts with this many jobs. |
| `fg_p2_test` | `0` | Pyramids' part 2: `1` = its images of mips 6 and up bound as mip 5, `2` = part 2 not run. |
| `fg_finish` | `0` | `1` = after frame generation's presents the CPU waits until the GPU has finished all work (slower). |
| `nvn_debug` | `0` | (boot) NVN debug layer level 1..4 on the game's device ("nvn debug: ..." in log.txt; retail NVN has none). |

## Log and diagnostics (all need `log = 1`)

| Setting | Default | What it does |
|---|---|---|
| `log` | `0` | `1` = write log.txt in this folder (overwritten every start). |
| `log_frames` | `0` | Detailed log of the first N frames. |
| `log_every` | `0` | Detailed log every N frames, also the interval of the probes (`0` = never). |
| `probe`, `probe_x`, `probe_y` | `0`, `-1`, `-1` | Mode 3: every 300 frames, 16 frames of FSR constants and internals along 16 pixels from (probe_x, probe_y) (pixel in a 1280x720 screenshot, `-1` = centre), plus jitter / motion vector / stability checks. |
| `skip_tmaa_draw` | `1` | Mode 3: `1` = the game's own TMAA pass is skipped (FSR replaces its result and makes its other outputs: depth for the game's sharpening, bloom per `bloom_source`); `0` = the game draws it (about 0.7 ms handheld, result unused). Release builds: always 1. |
| `bloom_probe` | `0` | `1` = every `log_every` frames, TMAA's bloom around (probe_x, probe_y) for 16 frames (`skip_tmaa_draw` must be 0). |
| `draw_census`, `census_frames` | `0`, `120` | `1` = every census_frames frames, the game functions that draw (return addresses) with draws and instances per frame. `2` = counts per draw kind only, no stack walk. |
| `census_write` | `1` | `0` (test) = the census report is made but not written. |
| `gpu_trace` | `0` | `1` = the draw / dispatch the GPU is stuck on when presents stop for 0.5 s, when the GPU finishes nothing for 0.5 s, or by hand (hold ZL + ZR, press Up). |
| `dump_tmaa_shader` | `0` | `1` = the game's TMAA shader programs (as bound) written to dump/ (mode 2). |
| `debug_1080p` | `0` | (boot, `output_1080p`) leave 1080p patches out, sum of: 1 unused, 2 screen size getters, 4 default viewport, 8 the render size hook, 16 ptlib projection 1280x720, 32 screen blur copy quads 1280x720, 64 ptlib quad helper divides by 1280x720, 128 layer group rects in layout pixels (1280x720), 256 linked layout placement (menus, title texts), 512 window frame border size, 1024 handheld viewport clamp and blur UV fix, 2048 (test) inverse blur UV scale. |
| `debug_frame_probe` | `0` | (boot) every 300 frames the CPU time of the game's frame parts and the renderer's draw callbacks. |
| `profile` | `0` | `1` = GPU time of each FSR pass every 300 frames (also in the menu). |

## Game drawing

| Setting | Default | What it does |
|---|---|---|
| `fog_distance`, `fog_volume`, `clouds`, `effects` | `1` | `0` = not drawn: distance fog, volume fog (light scattering / height fog), the Cloud Sea and cloud fog planes, all particle effects. Menu: Debug page. |

## Tuning (fixed to these defaults in the release build)

| Setting | Default | What it does |
|---|---|---|
| `skip_bloom_weight` | `0.07` | Bloom smoothing while it gets brighter (the game's own value). |
| `skip_bloom_fall` | `0.10` | Bloom smoothing while it gets darker (the game's own value). |
| `skip_bloom_gain` | `1.0` | Bloom brightness multiplier. |
| `handheld_crop` | `1` | `output_1080p` only: `1` = in handheld the game renders for the Switch's 1280x720 screen; `0` = it renders the full 1920x1080 image there too. |
| `fg_hudless_draw` | `1` | Fallback only: which of the game's draws into the window is the first UI draw when the game's final 3D draw (TMAA sharpening) was not seen; normally frame generation takes the image right after that draw. `-1` = no HUD-less image. |
| `fg_resolution` (boot) | `1` | `1` = frame generation works at half the window size (about a quarter of the GPU time; real frames stay full resolution), `0` = full size (does not fit in memory with `output_1080p`). |
| `fg_pipeline` (boot) | `2` | `2` = the next frame's generation overlaps showing the current one (smoother; up to one frame more latency), `1` = one frame at a time. |
| `fg_reserve_memory` (boot) | `1` | `1` = frame generation's memory comes from a 100 MB block the game never uses, `0` = from the game's own heap. |
| `fg_cutscene_fps` | `30` | Real frame rate of cutscenes with frame generation: `30`, `20` or `15` fixed (15 needs `fg_multiplier = 4`; 20 makes cutscene motion uneven), `0` = 30, dropping to 20 while the game can't keep 30. |
| `cutscene_serial_render` | `2` | Against models vanishing on the last frame of a cutscene cut. `2` = the game's update waits for the render thread (default, tested clean), `1` = the game's non-threaded frame in cutscenes, `0` = unchanged game. |
