# xc3fsr settings (config.ini)

`sd:/atmosphere/contents/010074F013262000/xc3fsr/config.ini` is read once when the game starts. Unknown keys are ignored,
a missing key keeps its default. Most settings can also be changed in game: hold **ZL** and press **Down** to open the
xc3fsr menu (D-pad to move and change, **A** to open a page or run an item, **B** back, "Close menu" closes it). "Save to config.ini" in the menu writes
the current values back to this file.

Settings marked **(restart)** are only read when the game starts.

In-game menu: **Mode** (`mode`), **FSR settings** (`frame_generation`, `fg_mode`, `fg_multiplier`, `fsr_sharpening`,
`fsr_sharpness`, `shading_change`, `thin_feature_locks`, `history_bilinear`, `luma_instability`,
`game_sharpness`, `output_1080p` as "720p output in docked"), **Game settings** (Dynamic resolution page: `dynres*` heights, or with
`checkerboard` the Checkerboard resolution page: `cb_dynres*`; `motion_blur`, `anisotropic_filtering`), **Mod settings**
(`vsync_interval`, `stats_overlay`), and **Checkerboard** (`checkerboard`) on the first page. The other keys are config.ini only. Next to
the restart items the menu shows the value currently in use. While frame generation runs, "FG: disable temporarily" turns it
off at once (not saved; off again at every start).

## Boot settings

| Setting | Default | What it does |
|---|---|---|
| `output_1080p` | `1` | Docked: `1` = FSR upscales the 3D image to 1920x1080, `0` = FSR upscales to 1280x720 and the game scales that to the 1080p screen (about 7 ms less GPU time per frame; the UI stays 1080p). Takes effect at once. Handheld always 1280x720. In the menu: FSR settings > "720p output in docked" (on = `0`). |
| `frame_generation` **(restart)** | `0` | `1` = FSR 3.1 frame generation is available (about 66 MB, 88 MB with `fg_multiplier = 4`, taken at start). It then runs as `fg_mode` says. Needs `mode = 3` and `checkerboard = 0`. |

## FSR

| Setting | Default | What it does |
|---|---|---|
| `mode` | `3` | Anti-aliasing: `0` = none, `1` = the game's TMAA without its sharpening, `2` = the game's TMAA with its sharpening (with `checkerboard = 1`: the unmodified game), `3` = FSR 3.1 upscaler. |
| `fsr_sharpening` | `2` | FSR's own sharpening (RCAS) after upscaling: `0` = off, `1` = fixed (strength `fsr_sharpness`), `2` = adaptive: extra strong (-0.25), but held back on thin horizontal line structures such as reflections on water, which fixed sharpening turns into stripes. |
| `fsr_sharpness` | `-0.25` | Strength of the fixed sharpening (`fsr_sharpening = 1` only): `-0.25` = extra strong, `0` = AMD's strongest, up to `0.5` = weaker. |
| `game_sharpness` | `0` | Mode 3: multiplier for the game's own sharpening that runs after FSR (`1` = unchanged, `0` = off). |
| `shading_change` | `2` | Detects lighting / texture animation changes so FSR drops stale history there. `0` = off (about 0.5 ms faster, may ghost a little on moving shadows or flickering light), `1` = on, `2` = fast version. |
| `thin_feature_locks` | `1` | `1` = keep more detail on thin lines (costs some GPU time). |
| `history_bilinear` | `1` | `1` = cheaper history sampling (slightly softer in motion), `0` = sharper 5-tap filter. |
| `luma_instability` | `1` | FSR's flicker reduction (menu: "Stabilize luma"). `0` = off: faster, a little more flicker. |

## Dynamic resolution

With FSR 3.1 the 3D resolution follows the GPU load in steps of 16 lines between a minimum and a maximum height. Gameplay and
cutscenes have their own switch and ranges. Heights are in lines of a 16:9 image (made a multiple of 8). The game's own
dynamic resolution only works with its checkerboard rendering (`checkerboard = 1`).

| Setting | Default | What it does |
|---|---|---|
| `dynres` | `1` | `1` = dynamic resolution in gameplay, `0` = fixed at the maximum height below. |
| `dynres_cutscenes` | `1` | The same for cutscenes. |
| `dynres_docked_min`, `dynres_docked_max` | `504`, `720` | Gameplay height range when docked. Up to 1080 can be set; with FSR 3.1 the height is capped at 720 (memory), the menu shows it as "(FSR 3.1: 720p)". |
| `dynres_handheld_min`, `dynres_handheld_max` | `378`, `540` | Gameplay height range in handheld (up to 720). |
| `dynres_cut_docked_min`, `dynres_cut_docked_max` | `504`, `720` | Cutscene height range when docked. |
| `dynres_cut_handheld_min`, `dynres_cut_handheld_max` | `378`, `540` | Cutscene height range in handheld. |
| `dynres_margin` | `20` | Safety margin (1-20 %) of dynamic resolution in gameplay: it keeps the GPU load at least this much under the frame time of the frame rate `vsync_interval` gives. When it falls under target + margin the resolution drops at once (to about target + 2 x margin); it rises (several 16-pixel steps at once if there is room) when the frame rate is predicted to stay about 1.6 x margin above the target. Larger = steadier, lower resolution. With frame generation the game's GPU load is used instead. |
| `dynres_cut_margin` | `10` | The same for cutscenes, where the frame rate is fixed at 30: the GPU load must stay this much under the 30 FPS frame time. |
| `checkerboard` **(restart)** | `0` | `1` = the game's own checkerboard rendering (TMAA + sharpening). FSR 3.1, frame generation and "no AA" need it off; with it on the menu hides Mode and Dynamic resolution and shows Checkerboard resolution. |
| `cb_dynres` | `1` | With `checkerboard`: `1` = the game's own dynamic resolution between the heights below, `0` = fixed at the max. |
| `cb_dynres_docked_min`, `cb_dynres_docked_max` | `384`, `544` | With `checkerboard`: docked range in checkerboard render lines, as the statistics overlay shows them (half the 3D height, aligned to 16; the game's own 70-100 %: 384-544, max 544). |
| `cb_dynres_handheld_min`, `cb_dynres_handheld_max` | `256`, `368` | With `checkerboard`: handheld range in checkerboard render lines (the game's own 70-100 %: 256-368, max 368). |

## Frame rate

By default the game runs at 30 FPS (`vsync_interval = 2`). With `vsync_interval = 1` it runs up to 120 FPS, never faster than
the display refreshes (60 Hz on the Switch's screen and most TVs), with the game speed following the real frame time.
Pre-rendered videos, the title screen and directed cutscenes (event types 3 and 4) always run at 30 FPS; the other events
follow `vsync_interval`.

Triple buffering is always on: xc3fsr gives the game's double-buffered window a third image and shows the frames at
the display's refresh (vsync). If the window already has three images (for example SaltyNX's triple buffer), it is left
as it is.

| Setting | Default | What it does |
|---|---|---|
| `vsync_interval` | `2` | Display refreshes per game frame outside cutscenes: `1` = every refresh (60 FPS at 60 Hz, up to 120 on 120 Hz displays), `2` = 30 FPS at 60 Hz, `3` = 20 FPS, `4` = 15 FPS. The refresh rate is measured, so other rates work too (40-120 Hz, e.g. 50 Hz set with FPSLocker: `1` = 50 FPS, `2` = 25). Dynamic resolution aims for this frame rate. If another tool (e.g. FPSLocker) sets a different interval, the mod follows that one and the statistics overlay shows `vsync N forced`. |

## Frame generation

Only with `frame_generation = 1`. AMD's optical flow and frame interpolation create frames between the real ones from
the 3D image (without the UI), FSR's depth and motion vectors; the UI is laid over the generated frames. It never runs in
pre-rendered videos.

| Setting | Default | What it does |
|---|---|---|
| `fg_mode` | `1` | `0` = every frame (the game runs at 30 FPS, 60 shown), `1` = cutscenes only (the title screen and event types 3 and 4; the rest of the game follows `vsync_interval` without it), `2` = never. The menu offers 0 and 1. |
| `fg_multiplier` **(restart)** | `2` | Images per real frame: `2` = one generated frame between two real ones (30 shown as 60), `3` for 90 Hz displays, `4` for 120 Hz displays. 3 and 4 on a 60 Hz display give uneven motion. Each step above 2 needs a little more memory (and `4` a 4th window buffer). Changing it (up or down) needs a restart: the menu saves it, the game keeps the old value until then. |

## Other

| Setting | Default | What it does |
|---|---|---|
| `motion_blur` | `1` | `0` = the game's motion blur is not drawn. |
| `anisotropic_filtering` | `0` | Anisotropic texture filtering: `0` = what the game asks for (Game settings shows it as "game (Nx)"), `1` = 2x, `2` = 4x, `3` = 8x, `4` = 16x, forced on every mipmapped texture the game filters linearly. Sharper ground and walls at grazing angles; costs some GPU time. Takes effect after a restart. |
| `stats_overlay` | `0` | `1` = statistics in the top right corner: fps, FSR / frame generation GPU time, generated frames, render size, docked / handheld, frame rate. |
