# xc3fsr source notes

Every comment of xc3fsr's own code (source/program, source/debug, tools, dev) lives here. The
code keeps `Reference <chapter>.<note>` where the comment was: the chapter is the file, the note its number in that file.
Each note starts with the code line it belongs to (the line after a whole-line comment, the line itself for a trailing one).
`dev/notes.py check` verifies that code and document match; `dev/notes.py next <file>` gives the next free reference.
The dev/ folder (this document and notes.py) is not part of the published source.
xc3fsr is a port of xc1fsr (Xenoblade Chronicles: Definitive Edition, XCDE), which is a port of xc2fsr: many notes were written
for XCDE or XC2 and give their offsets. Offsets of Xenoblade Chronicles 3 are in game.hpp (chapter 20) and xc3.cpp (chapter 71). A
number 20.x that isn't in chapter 20 is a note on an XCDE function: see xc1fsr's SOURCE_NOTES.md.
xc3fsr is a port of xc1fsr (Xenoblade Chronicles: Definitive Edition, XCDE), which is a port of xc2fsr: many notes were written
for XCDE or XC2 and give their offsets. Offsets of Xenoblade Chronicles 3 are in game.hpp (chapter 20) and xc3.cpp (chapter 71). A
number 20.x that isn't in chapter 20 is a note on an XCDE function: see xc1fsr's SOURCE_NOTES.md.
xc3fsr is a port of xc1fsr (Xenoblade Chronicles: Definitive Edition, XCDE), which is a port of xc2fsr: many notes were written
for XCDE or XC2 and give their offsets. Offsets of Xenoblade Chronicles 3 are in game.hpp (chapter 20) and xc3.cpp (chapter 71). A
number 20.x that isn't in chapter 20 is a note on an XCDE function: see xc1fsr's SOURCE_NOTES.md.
exlaunch (source/lib, source/rtld, ...), AMD's FidelityFX code (source/ffx) and the shaders keep their own comments.

## 1. source/program/boot.cpp

#### 1.1
`fsr::LoadBootConfig();`

```text
SD card, config.ini, log.txt
```

#### 1.2
`if (cfg.output1080p) fsr::Boot1080p();`

```text
before the game sizes anything with them
```

#### 1.3
`fsr::BootMemory();`

```text
FSR's arena (and the menu's GPU memory)
```

#### 1.4
`if (cfg.frameGeneration) fg::Boot();`

```text
frame generation's memory (off with output_1080p)
xc3fsr: no FG with checkerboard (FSR 3.1 off)
```

#### 1.5
`fps::Boot();`

```text
unlocked frame rate hooks (always), dynamic resolution budget
```

#### 1.6
`XDBG(if (cfg.frameProbe && cfg.log) frameprobe::Install();)`

```text
debug: frame structure timing
```

#### 1.7
`constexpr const char* FS_SET_ALLOCATOR = "_ZN2nn2fs12SetAllocatorEPFPvmEPFvS1_mE";`

```text
nn::fs::SetAllocator aborts once nn::fs has allocated with its default allocator (p111 / p112 crash at boot:
nnMain -> ml::Device::initializeSDK -> nn::fs::SetAllocator -> abort, after our config / log file use). So the
module's start-up runs right after the game's SetAllocator: still in ml::Device::initializeSDK at the start of
nnMain (after ml::MlMem::initialize, which takes only a small array from malloc), before the game creates its
display, buffers and pools.
```

#### 1.8
`HOOK_DEFINE_TRAMPOLINE(NnMain) {`

```text
Fallback if nn::fs::SetAllocator wasn't found: the start of nnMain (the old place)
```

#### 1.9
`fg::BootWindow();                             // Reference 1.9`

```text
the memory for the own window (triple buffering), always: carved from frame generation's when it booted
```

#### 1.10
`// Reference 1.10`

```text
The game's debug heap (ml::MlMem debug memory, 260 MB, carved from the same malloc as the product heap) shrinks to 16 MB
before the game creates its heaps (Boot runs at nn::fs::SetAllocator, before ml::WorkRootMem::initialize). Measured (x22d,
1080p, title + menus + opening + first battle): it never holds more than ~5 MB. The freed ~244 MB stay in the C heap and
pay for xc3fsr's own memory: frame generation at 1080p (~72 MB from the C heap: its textures don't fit in the 40 MB the
FSR arena leaves outside it; before this, with only ~46 MB spare, the game's 512 MB graphic-heap malloc failed and the game
crashed at boot, crash PC new 0x6112C8). User decision
(2026-10-17): take everything from this block and watch whether the game ever uses more of it (debug builds log its
lowest free size, 48.20).
```

#### 1.11
`if (cfg.output1080p) {   // Reference 1.11`

```text
1080p: the game's render-target pool (GLIBPXL, 350 MB inside the 512 MB graphic heap) holds the bigger 1080p layout
targets too and ran out in the party menu with three 3D models (user: crash with 3 members, fine with 2 and at 720p;
nnSdk assertion in NxSystemThread). Graphic heap +64 MB (576) and GLIBPXL +64 MB (414), paid from the debug heap block
freed by 1.10 (user: "put everything into that debug block"). Both sizes are read by ml::WorkRoot::initialize / the grlib
pool init after this boot hook.
```

#### 1.12
`if (game::LogoOnly()) { menu::SetGpuMemory(GameHeap(menu::GpuBytes(), 0x1000)); return; }`

```text
FPSLocker's patch detected: nothing else boots, only the title label's GPU memory (about 200 KB) is taken from the game's heap
```

## 2. source/program/boot.hpp

#### 2.1
`#include <cstddef>`

```text
Start-up: right after the game's nn::fs::SetAllocator (hooked; early in nnMain, before the game creates its display,
buffers and pools; nn::fs must not be used before it, see boot.cpp). config.ini is read there, including the boot
settings (output_1080p, frame_generation), the 1080p patches are applied, and the module's big buffers are
taken from the game's heap, only what those settings need.
```

#### 2.2
`void Install();`

```text
exl_main
```

#### 2.3
`void* GameHeap(size_t bytes, size_t align = 0x1000);`

```text
from the game's allocator, kept for the game's lifetime (nullptr: logged)
```

## 3. source/program/census.hpp

#### 3.1
`namespace census {`

```text
(debug build, source/debug/census.cpp) Draw census (draw_census = 1): which game functions issue NVN draws, how many
and with how many instances. Every census_frames presents the busiest call sites (main offsets of up to 5 return
addresses) go to log.txt. Used to find the game's foliage / grass drawing: compare a census near the grass with one away
from it. Also: skip / dump sites, the GPU trace's and the row probe's per-draw work, the uniform log's draw lines.
```

#### 3.2
`bool BeforeDraw(NVNcommandBuffer* cmd, uintptr_t site, DrawKind kind, int count, int instances, bool direct);`

```text
around each of the game's draws (drawhook.cpp): false = skip it (debug_skip_sites); direct: not an indirect draw
```

#### 3.3
`void OnFrame();`

```text
once per frame (TMAA hook)
```

#### 3.4
`void SetSkipSites(const uint32_t* sites, int count);`

```text
debug_skip_sites, gpu_trace hotkey ZL + ZR + Left: draws whose return address is main + site are not made.
Sites are set once from the config; Step() cycles the active one: none, the first, the second, ... (logged).
```

#### 3.5
`void SkipAllSites();`

```text
debug_skip_active = -1
```

#### 3.6
`void SetDumpSite(uint32_t site);`

```text
debug_dump_site: the program of the first draw from main + site is dumped (shaderdump)
```

#### 3.7
`void HdrWatch(const void* hdr0, const void* hdr1, int parity);`

```text
debug_hdr_watch (XC3FSR_HDR_WATCH)
```

#### 3.8
`PFNNVNGENERICFUNCPTRPROC Wrap(const char* name, PFNNVNGENERICFUNCPTRPROC real);`

```text
dispatches, program binds, texture registrations / binds, viewports, scissors -> wrappers, others unchanged
```

## 4. source/program/debug.hpp

#### 4.1
`#ifdef XC3FSR_DEBUG`

```text
Release / debug builds. `make DEBUG=1` defines XC3FSR_DEBUG and compiles source/debug: the log (log.txt), diagnostics
(draw census, GPU trace, shader dump, frame probe, FSR / TMAA / bloom probes, the row probe, pool / texture maps, NVN's
debug layer, uniform logs, pacing statistics), the debug views (modes 4 / 5, fg_debug), the menu's Debug page and its
GPU-time lines, and their config.ini keys (config_debug.ini lists them). A plain `make` builds the release module:
none of that is in it. In the release build:
 - XDBG(...) expands to nothing; XLOG(...) (log.hpp) becomes dead code (arguments never evaluated, no strings in
   the binary; variables only the log reads still count as used);
 - the debug config values are compile-time constants (fsr::Config), so code that tests them is removed;
 - debug code that needs a file's internal state lives in source/debug/*.inc, included by that file only with
   XC3FSR_DEBUG.
```

## 5. source/program/drawhook.cpp

#### 5.1
`namespace drawhook {`

```text
The game's NVN draws: frame generation's HUD-less capture (fg::BeforeDraw) sees each one before it is made. In the debug
build the diagnostics (census.cpp: draw census, skip / dump sites, GPU trace, row probe, uniform log) see them too.
```

#### 5.2
`#define XC2_BEFORE(kind, n, inst, direct) XDBG(if (!census::BeforeDraw(c, XC2_SITE, census::kind, n, inst, ...`

```text
(debug) census::BeforeDraw: false = the draw is skipped (debug_skip_sites); census::AfterDraw: GPU trace, row probe
```

#### 5.3
`XDBG(return census::Wrap(name, real);)`

```text
debug: dispatches, programs, textures, viewports
```

## 6. source/program/drawhook.hpp

#### 6.1
`namespace drawhook {`

```text
The game's draw procs (nvnDeviceGetProcAddress / the bootstrap loader) -> wrappers (frame generation's HUD-less capture
sees every draw; debug build: census.hpp), others unchanged
```

## 7. source/program/fg.cpp

#### 7.1
`extern "C" void xc3fsr_call_on_stack(void (*fn)(void*), void* arg, void* stackTop);`

```text
fn(arg) on another stack: the components build ~28 KB job / pipeline structs on the stack, more than the game's
presenting thread may have left
```

#### 7.2
`constexpr size_t TEXTURE_BYTES_720 = 44u << 20, TEXTURE_BYTES_1080 = 64u << 20;`

```text
texture memory: the own window (3 window-sized textures + the pace queue) and the components' resources (render-size
fields, display-size images). 720p: own 0xbc0000 + 0x1a5c200 used of 0x2040000 (p167 log). output_1080p: own
3 x 0x870000 (1920x1080) + queue, resources at 1288x728 render / 960x540 display
(p174 log at 1080p: own 0x19d0000 + resources 0x2554200 = 0x3f24200 needed; 60 MB was 3.1 MB short)
```

#### 7.3
`size_t textureBytes = TEXTURE_BYTES_720;`

```text
Boot
```

#### 7.4
`constexpr size_t DATA_BYTES = 2u << 20;`

```text
descriptors, constants ring, buffers, uploads
```

#### 7.5
`constexpr int CMD_SLOTS = 3;`

```text
frames in flight (the backend's constant ring has as many)
```

#### 7.6
`constexpr size_t CMD_BYTES[2] = {256u << 10, 64u << 10}, CTRL_BYTES[2] = {32u << 10, 8u << 10};`

```text
command buffer 0 records frame generation, 1 only copies the real frame
```

#### 7.7
`constexpr size_t CMD_BYTES[2] = {256u << 10, 64u << 10}, CTRL_BYTES[2] = {32u << 10, 8u << 10};`

```text
p131 measured peaks: 6 KB / 4.5 KB
```

#### 7.8
`constexpr int TIMESTAMPS = 4;`

```text
begin, after optical flow, end, end of the real frame's copy
```

#### 7.9
`uint8_t* textureMemory = nullptr;`

```text
from the game's heap at boot (Boot): nothing of this is taken unless frame_generation is on
```

#### 7.10
`uint8_t* ofStorage = nullptr;`

```text
the components' contexts: only their private part is used (the public structs are 512 KB placeholders)
```

#### 7.11
`constexpr int MAX_GEN = 3;`

```text
fg_multiplier: up to 3 generated frames per real one (4x), each its own output texture
```

#### 7.12
`int genCount = 1;`

```text
generated frames' textures made (fg_multiplier at boot - 1)
```

#### 7.13
`int pipeline = 1;`

```text
fg_pipeline 2 (boot): two sets of output textures, alternating per real frame, so frame generation of the next real
frame can run while the pacer still shows this one's images (1: one set, the next frame's frame generation waits)
```

#### 7.14
`const NVNtexture* hudless = nullptr;`

```text
the HUD-less frame (fg_hudless_draw)
```

#### 7.15
`const NVNtexture* real = nullptr;`

```text
the real frame while the generated one is presented
```

#### 7.16
`const NVNtexture* genSets[2][MAX_GEN] = {};`

```text
frame interpolation's outputs, in display order, per set
```

#### 7.17
`const NVNtexture* const* gens = genSets[0];`

```text
set 0 (the game's window path, logs)
```

#### 7.18
`const NVNtexture* generated = nullptr;`

```text
= gens[0] (copied into the window: the window textures are
```

#### 7.19
`uint64_t lastRealTicks = 0;`

```text
compressible, image stores into them are not something to rely on)
```

#### 7.20
`uint64_t lastRealTicks = 0;`

```text
the last frame's time per real frame (refreshes x period), for the DR budget
```

#### 7.21
`int displayW = 0, displayH = 0, winW = 0, winH = 0, windowFormat = 0;`

```text
displayW x displayH: what frame generation works at (fg_resolution 1: half the window); winW x winH: the window
```

#### 7.22
`const NVNtexture* realFull = nullptr;`

```text
the real frame at window size (presented after the generated one)
```

#### 7.23
`struct CmdTarget { NVNcommandBuffer* cmd; int window; };`

```text
HUD-less capture: the game's color target per command buffer, draws into the window this frame
```

#### 7.24
`volatile int capturedWindow = -1;`

```text
window texture index the HUD-less copy was taken from this frame (-1: none)
```

#### 7.25
`uint32_t droppedNoFsr = 0;`

```text
frames dropped without FSR (pacer busy), statistics
```

#### 7.26
`uint32_t frames = 0;`

```text
(p242's black-scene readback removed: loading got slower, not faster)
```

#### 7.27
`constexpr int MAX_OWN_TEXTURES = 4, GAME_TEXTURES = 2;`

```text
------------------------------------------------------------------ own window (triple buffering, see fg.hpp)
triple buffering; quadruple with fg_multiplier 4 (user: 4 images per real frame want a 4th window texture)
```

#### 7.28
`int OWN_TEXTURES = 3;`

```text
Boot: 4 with fg_multiplier 4
```

#### 7.29
`size_t ownBytes = 0;`

```text
at the start of textureMemory: the pool, the pace queue's memory, the pacer's stack
```

#### 7.30
`int gameIndex = 0;`

```text
the game's texture handed out by its next acquire
```

#### 7.31
`constexpr uint64_t TICK_HZ = 19200000;`

```text
------------------------------------------------------------------ paced presents (own window)
The compositor shows only the newest image that became ready within one refresh: presented back to back, the
generated frame is dropped or shown at random. Every present of the own window is made by the pacer thread on its
own queue: an image goes out right after the refresh that showed the one before (nn::vi's vsync event), the real
frame one refresh after the generated one, a frame without generation after the game's present interval. The game's
present only hands the frame over (a job); its acquire never touches the window (the window is the pacer's).
```

#### 7.32
`constexpr size_t PACER_STACK_BYTES = 0x20000;`

```text
the pacer's stack: its own static memory (p311: 32 KB right after the pace queue's memory; its presents now run
SaltyNX's present wrapper (boot logo draw etc.) on it - an overflow would write into the queue's memory)
```

#### 7.33
`int gameIndex;`

```text
the game's texture with the frame
```

#### 7.34
`int set;`

```text
the output texture set its generated frames are in (fg_pipeline)
```

#### 7.35
`bool generate;`

```text
the generated frames first (gens[0 .. gens - 1])
```

#### 7.36
`int genFrames;`

```text
how many (fg_multiplier - 1)
```

#### 7.37
`uint8_t gap[MAX_GEN + 1];`

```text
refreshes before each image is sent, counted from the image before it (gap[0]: after the previous real frame;
gap[genFrames]: the real frame after the last generated one). Even steps of the real frame's time.
```

#### 7.38
`NVNsync ready;`

```text
game queue: the game's frame and frame generation done
```

#### 7.39
`NVNsync done;`

```text
pace queue: every copy out of the game's texture and `generated` done
```

#### 7.40
`NVNcopyRegion overlay[2];`

```text
the menu / statistics overlay in the game's texture (full resolution over the
```

#### 7.41
`int overlayCount;`

```text
generated frame)
```

#### 7.42
`NVNcopyRegion visible;`

```text
where the generated frame goes in the window texture (Visible)
```

#### 7.164
`// Reference 7.164`

```text
The generated frames of this job are the full-size composites (genFull[set]); the pacer copies them unscaled (7.165).
```

#### 7.43
`std::atomic<uint64_t> pushed{0}, sent{0};`

```text
jobs handed over / sent (all their copies + presents submitted)
```

#### 7.44
`std::atomic<uint32_t> cutLate{0};`

```text
Cutscenes (user 2026-10-14: their step must stay 1/30; a 1/20 step breaks them): real frames at 30 FPS (images per
real frame = the refreshes of 1/30, at most fg_multiplier); when the game can't keep 30 (3+ real frames shown late
of 15) the real frame becomes 1/20 (slower cutscene, the game's own behaviour when slow); after cutProbe frames at
20 it tries 30 again (probe: dropping again within 45 frames doubles cutProbe, up to 720)
```

#### 7.45
`std::atomic<uint32_t> cutLate{0};`

```text
real frames the pacer showed late (counted always, read in cutscenes)
```

#### 7.46
`std::atomic<uint32_t> stReal{0}, stGen{0}, stGenLate{0}, stRealLate{0}, stPlain{0};`

```text
statistics overlay (fg::TakeStats): what the pacer showed since the last read
```

#### 7.47
`uint64_t lastUse[GAME_TEXTURES] = {};`

```text
job number (1..) that last read the game's texture
```

#### 7.48
`std::atomic<int> paceInterval{2};`

```text
the game's present interval (frames without generation)
```

#### 7.49
`NVNsync uReady;`

```text
a present dropped without FSR (Present) still marks its frame's GPU work (game queue), and the next present waits
for it like for the previous job: the game reuses that frame's command and constant memory later
```

#### 7.50
`std::atomic_flag paceLock = ATOMIC_FLAG_INIT;`

```text
the pace queue and the window
```

#### 7.51
`alignas(16) uint8_t pacerThreadStorage[0x1C0];`

```text
nn::os::ThreadType
```

#### 7.52
`constexpr int COPY_SLOTS = 4;`

```text
copies on the pace queue: their own command buffers
```

#### 7.53
`struct Vsync {`

```text
refresh timing
```

#### 7.54
`alignas(16) uint8_t event[0x80];`

```text
nn::os::SystemEventType
```

#### 7.55
`bool (*timedWait)(void*, int64_t);`

```text
nn::TimeSpan (ns) in a register
```

#### 7.56
`uint64_t period = TICK_HZ / 60;`

```text
refresh period (measured)
```

#### 7.57
`uint64_t lastLatch = 0;`

```text
the refresh that showed our last image
```

#### 7.58
`NVNsync* lastImage = nullptr;`

```text
our last image's copy (ready = done)
```

#### 7.59
`uint64_t lastVsync = 0;`

```text
the next refresh (true: it came; without the event: a period's sleep)
```

#### 7.60
`uint64_t lastVsync = 0;`

```text
the previous refresh WaitVsync saw
```

#### 7.61
`if (got && lastVsync && asked - lastVsync < period / 4) {`

```text
the refresh period from two refreshes in a row (waits started right after the previous one). Displays run at
40..120 Hz (hacked consoles up to 120): a much shorter gap than the estimate is a faster display (taken at once),
one near it refines it, a longer one is a missed refresh (ignored)
```

#### 7.62
`void WaitShown() {`

```text
after a present: until a refresh showed it (its copy done, then the next refresh)
```

#### 7.63
`lastLatch = v;`

```text
(the refresh period is measured in WaitVsync)
```

#### 7.64
`void WaitGap(int gap) {`

```text
until `gap` refreshes after the last shown image (gap 1: right away, it was shown at lastLatch)
```

#### 7.65
`bool SendImage(const NVNtexture* src, int sw, int sh, NVNsync* waitFor, NVNsync* signal, const NVNcopyRegio...`

```text
one image into a window slot (copied from src, scaled if needed) and presented. `waitFor`: the pace queue waits for it
first; `signal`: fenced after the copy.
```

#### 7.66
`for (int i = 0; i < overlayCount; i++)`

```text
opaque panels: the real frame's pixels there are exactly them
```

#### 7.67
`for (int k = 0; k < j.genFrames; k++) {`

```text
the frames between the last real one and this, in time order
```

#### 7.165
`// Reference 7.165`

```text
Full-size composite: the pacer copies it 1:1 into the visible rectangle (no scaling, already at the visible size).
```

#### 7.68
`XDBG(if (DebugSendTest(j, k)) {} else)`

```text
fg_debug 3 / 4: the real frame instead
```

#### 7.69
`nvnhook::ReportShown(&paceQueue, ownWindow);`

```text
SaltyNX counts the game's presents only: the generated image too
```

#### 7.70
`SendImage(gameTex[j.gameIndex], ownW, ownH, nullptr, &j.done);`

```text
the real frame
```

#### 7.71
`} else {`

```text
a real frame shown without generated ones (frame generation not running for it)
```

#### 7.72
`XDBG(DebugPaceStats();)`

```text
log = 1: per 60 jobs
```

#### 7.73
`struct InitJob { int maxRenderW, maxRenderH; FfxErrorCode result; const char* step; };`

```text
------------------------------------------------------------------ the components (on our stack)
```

#### 7.74
`fd.flags = 0;`

```text
depth not inverted, finite far plane, render-size motion vectors (FSR's dilated ones)
```

#### 7.75
`fd.previousInterpolationSourceFormat = fd.backBufferFormat;`

```text
the HUD-less copy has the window's format
```

#### 7.76
`if (!ownWindow && (displayW != winW || displayH != winH))`

```text
smaller than the window: the real frame kept at window size too (own window: the game's texture keeps it)
```

#### 7.77
`int count;`

```text
generated frames this real frame (1 = AMD's single midpoint frame)
```

#### 7.78
`float times[MAX_GEN];`

```text
their times between the previous (0) and this (1) real frame
```

#### 7.79
`void FrameOnStack(void* p) {`

```text
optical flow once per real frame (it measures the motion between the two real frames: the same for every generated
frame), then frame interpolation once per generated frame at its time. Only the last one stores this frame's
interpolation source as the next real frame's previous one.
```

#### 7.80
`backend::SetHalfTime(false);`

```text
optical flow has no time
```

#### 7.81
`j.fi.xc3fsrTime = j.count == 1 ? 0.0f : j.times[k];`

```text
0: AMD's 0.5 (one generated frame: AMD's dispatch exactly)
```

#### 7.82
`backend::SetHalfTime(j.fi.xc3fsrTime == 0.0f || j.fi.xc3fsrTime == 0.5f);`

```text
t = 0.5 (2x, 4x's middle frame): the passes with t compiled in (bit-exact the same, fewer instructions)
```

#### 7.83
`XDBG(DebugProbeMemory();)`

```text
the output probe's memory
```

#### 7.84
`void CopyRegion(NVNcommandBuffer* cmd, const NVNtexture* src, const NVNcopyRegion& from, const NVNtexture* ...`

```text
between the window size and frame generation's size: the 2D engine scales (bilinear)
```

#### 7.85
`NVNcopyRegion Visible() {`

```text
the part of the window texture that is shown: all of it, or with output_1080p's handheld crop 1280x720 from row
WindowCropY. Frame generation takes the frame from there and puts the generated one back there.
```

#### 7.86
`void MemoryCallback(NVNcommandBuffer* cb, NVNcommandBufferMemoryEvent event, size_t minSize, void*) {`

```text
out of command / control memory: logged (it must never happen: the sizes above are what a frame needs)
```

#### 7.87
`XDBG(if (cb == &cmdBuf[slot][0]) DebugCommandPeak(command, control);)`

```text
the frame generation buffer's new peak
```

#### 7.88
`if (!fps::ManagesInterval()) nvn.WindowSetPresentInterval(window, gameInterval);`

```text
unlocked: fps sets it every frame
```

#### 7.89
`if (!submitted[slot]) return;`

```text
this slot's previous frame is done (its sync was waited for)
```

#### 7.90
`XDBG(rawStampA = d[0].timestamp; rawStampC = d[2].timestamp;)`

```text
(logged by the heartbeat while FG GPU shows 0)
```

#### 7.91
`XDBG(DebugGameGpu(a, nvn.DeviceGetTimestampInNanoseconds(device, &d[3]));)`

```text
pacing log
```

#### 7.92
`XDBG(DebugProbeSummary();)`

```text
the output probe, every 30 generated frames
```

#### 7.93
`textureBytes = fsr::Settings().output1080p ? TEXTURE_BYTES_1080 : TEXTURE_BYTES_720;`

```text
output_1080p: the window is 1920x1080 docked and handheld (handheld shows 1280x720 of it: Visible)
```

#### 7.94
`{`

```text
fg_multiplier 3 / 4: one more output texture per extra generated frame (frame generation's size, RGBA8, 64 KB aligned + slack)
```

#### 7.95
`if (pipeline == 2) textureBytes += (size_t)genCount * perTexture;`

```text
the second output set
```

#### 7.96
`if (c.fgMultiplier >= 4) {`

```text
a 4th window texture (window size, RGBA8; NVN's compressible layout: + slack)
```

#### 7.97
`if (fsr::Settings().fgReserveMemory) {`

```text
fg_reserve_memory: the memory heap's part outside the C heap (2 MB blocks)
```

#### 7.98
`NVNtexture* const* OwnWindowTextures(NVNwindowBuilder* builder, int count, NVNtexture* const* game, int* ou...`

```text
------------------------------------------------------------------ own window (triple buffering) + paced presents
```

#### 7.99
`if (state != St::Off) return nullptr;`

```text
frame generation's textures already use the memory
```

#### 7.100
`NVNqueueBuilder qb;`

```text
the pace queue's memory (the driver's size)
```

#### 7.101
`while (sent.load(std::memory_order_acquire) != pushed.load(std::memory_order_acquire)) svcSleepThread(200'0...`

```text
the game's textures change: everything handed over is sent first
```

#### 7.102
`nvn.WindowSetPresentInterval(window, 1);`

```text
the pacer times every present itself
```

#### 7.103
`namespace {`

```text
the game's acquire: its own texture (the window is the pacer's), free once the pacer's copies out of it are done
```

#### 7.104
`while (sent.load(std::memory_order_acquire) < lastUse[idx]) svcSleepThread(100'000);`

```text
the job that read it is sent
```

#### 7.105
`nvn.QueueFenceSync(&paceQueue, sync, NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0);`

```text
after the copies out of it
```

#### 7.106
`void OnCopyTexture([[maybe_unused]] NVNcommandBuffer* cmd, [[maybe_unused]] const NVNtexture* src, [[maybe_...`

```text
where the game's image reaches the window: copies into it, with their source (log = 1, first frames; debug build)
```

#### 7.107
`void BeforeDraw(NVNcommandBuffer* cmd, [[maybe_unused]] uintptr_t site) {`

```text
The game's draws into the window texture: the HUD-less frame is the window texture before draw number fg_hudless_draw
(counted from 0) of the frame. The copy goes into the game's command buffer at that point.
```

#### 7.108
`if (n != cfg.fgHudlessDraw || state != St::Ready || capturedWindow >= 0 || !fps::FrameGenerationWanted()) r...`

```text
only while frame generation is wanted: nothing reads it otherwise (p168: the GPU fault after switching to cutscenes only
was between the window's draws 0 and 1, where this copy goes)
```

#### 7.166
`// Reference 7.166`

```text
With the full-size UI the HUD-less image is copied at the visible size into hudCap[parity of the frame being drawn] (the
Present that follows uses frames & 1 after its frames++); capturedFull tells Present which path took the copy.
```

#### 7.109
`nvn.CommandBufferBarrier(cmd, NVN_BARRIER_ORDER_PRIMITIVES_BIT);`

```text
the copy reads before the next draws write
```

#### 7.110
`struct Schedule { int refreshes; uint8_t gap[MAX_GEN + 1]; float times[MAX_GEN]; };`

```text
own window: the frame handed to the pacer (the game's queue signals `ready` when its frame and frame generation are done)
A real frame's schedule with `images` images per real frame (generated ones + the real one): the refreshes it spans
(at least the minimum real frame time: 1/30 s locked / in cutscenes, 1/60 s unlocked; at least one per image), each
image's gap (even steps of it) and the generated frames' times (where they are shown in it: interpolation at the
moment of display)
```

#### 7.111
`int MinRefreshes() {`

```text
whole refreshes of the minimum real frame time (rounded up unless within a quarter)
```

#### 7.167
`// Reference 7.167`

```text
UiFullInit: the shader (key FNV-1a "fg/xc1fsr_ui_full.code.bin" / ".control.bin" in shaders.pak, sizes and CRC32 of the
build) after frame generation's shaders in the code / control memory, its own shader code pool (4 KB), the texture pool
in the 7.170 block (hudCap: window size and format; genFull: window size, format, image), descriptors in frame
generation's pools (backend::RegisterTexture 9.60, also for genSets to sample them), a constant ring CMD_SLOTS x MAX_GEN
x 256 bytes. Any failure leaves uiFull off.
```

#### 7.168
`// Reference 7.168`

```text
Descriptors of the game's window textures (the real frames) registered on first use.
```

#### 7.169
`// Reference 7.169`

```text
Set up the full-size UI once frame generation's resources exist (window size and format known).
```

#### 7.170
`// Reference 7.170`

```text
Memory for the full-size UI at boot: (2 + sets x generated frames) textures of the display size with the rows padded to
128 as NVN stores them (1920x1152 at 1080p, 1280x768 at 720p, + 128 KB alignment each; 1088 rows were too few: at 1080p
only 2x fitted, 3x / 4x fell back to the half-size UI), outside the C heap when it fits, else from the game's heap.
1080p: 36 MB at 2x, 70 MB at 4x (pipeline 2).
```

#### 7.112
`const int fixed = fsr::Settings().fgCutsceneFps;`

```text
fg_cutscene_fps 20 / 30: no switching
```

#### 7.113
`const int at = (int)(((int64_t)(i + 1) * r * 2 + images) / (2 * images));`

```text
rounded (i + 1) r / images
```

#### 7.114
`const bool haveInputs = fsr::TakeFgInputs(&in);`

```text
taken every frame: never stale
```

#### 7.115
`XDBG(if (haveInputs && !hadInputs && cfg.logFrames > 0) logLeft = 3;`

```text
the window draws of 3 frames whenever FSR's inputs come back (after a menu / loading): log_frames > 0 only (each such
frame writes hundreds of lines: ~0.4-1 s, the pause after the pause menu in the p175 log)
```

#### 7.116
`const bool own = ownWindow && window == ownWindow;`

```text
own window: the pacer presents (generated + real), see Pacer
```

#### 7.117
`if (index < 0 || index >= GAME_TEXTURES) return true;`

```text
not a texture of the game's: nothing to show
```

#### 7.118
`if ((!haveInputs || !fps::FrameGenerationWanted()) &&`

```text
FSR not running (loading, title before the 3D, menus): no frame generation - the game isn't held to the pacer.
While the pacer still has the last frame in hand, this one is dropped (user: frame generation slowed the
initial loading down); the game's GPU work is still throttled as for a shown frame
```

#### 7.119
`[[maybe_unused]] const uint64_t t0 = Ticks();`

```text
one frame in hand at most: the previous one is sent (its copies done before frame generation writes again)
```

#### 7.120
`const uint64_t inHand = pipeline == 2 ? 1 : 0;`

```text
fg_pipeline 2: two frames in hand (the previous one may still be shown: its outputs are the other set; the game's
texture is guarded by its acquire, AcquireGameTexture)
```

#### 7.121
`if (const uint64_t prev = pushed.load(std::memory_order_relaxed)) nvn.SyncWait(&jobs[(prev - 1) % JOBS].rea...`

```text
and the previous frame done on the GPU, as the game's double-buffered window gave it: the game reuses that frame's
command and constant memory for the next one. Without frame generation the pacer sends a frame before its GPU work
is done, so a GPU-bound game recorded over memory the GPU still read (p168 logs: engine / PBDMA exceptions after
switching frame generation off; with it on the pacer's WaitShown between the two images already held the game back)
```

#### 7.122
`if (uPending) { nvn.SyncWait(&uReady, ~0ull); uPending = false; }`

```text
a frame dropped without FSR before
```

#### 7.123
`const int div = cfg.fgResolution == 1 ? 2 : 1;`

```text
read once: the components' textures are made for this size
```

#### 7.124
`XDBG(const uint64_t enterTick = Ticks(); DebugPaceEnter(enterTick);)`

```text
pacing log: GPU behind, the game's CPU frame
```

#### 7.125
`slot = (slot + 1) % CMD_SLOTS;`

```text
command memory of this slot: its last frame done
```

#### 7.126
`[[maybe_unused]] const uint64_t waitStart = Ticks();`

```text
how long the CPU waits for this slot's frame from 3 frames ago (log)
```

#### 7.127
`if (!own) {`

```text
(own window: always 1, the pacer times the presents)
```

#### 7.128
`NVNcommandBuffer* cb = Begin(0);`

```text
---- the generated frame (between the last real frame and this one) into the window texture
```

#### 7.129
`nvn.CommandBufferBarrier(cb, NVN_BARRIER_ORDER_PRIMITIVES_BIT | NVN_BARRIER_ORDER_FRAGMENTS_BIT);`

```text
the start stamp after the game's frame: FG GPU = frame generation's own time (without, the counter was written when
the GPU front end reached it and the time included the game's frame)
```

#### 7.130
`if (!own) ScaledCopy(cb, back, winW, winH, realFull, winW, winH);`

```text
the window texture gets the generated frame
```

#### 7.131
`const bool hudlessOk = captured == index;`

```text
else no HUD-less frame this frame: the UI is interpolated too
```

#### 7.171
`// Reference 7.171`

```text
Full-size UI: the scaled HUD-less image for frame generation comes from hudCap; a frame without a HUD-less copy (no UI
drawn after the 3D frame) copies the frame itself into hudCap and the HUD-less input (its UI = none).
```

#### 7.132
`static NVNcopyRegion lastVisible{};`

```text
the shown part changed (docked <-> handheld crop): a new picture, no history
```

#### 7.133
`XDBG(DebugAlive(in, reset, waitMs);)`

```text
log = 1: a line every 15 generated frames and on every reset
```

#### 7.134
`XDBG(fi.flags = cfg.fgDebug == 1 ? FFX_FRAMEINTERPOLATION_DISPATCH_DRAW_DEBUG_VIEW : cfg.fgDebug == 2 ? FFX...`

```text
fg_debug 1 / 2
```

#### 7.172
`// Reference 7.172`

```text
Full-size UI: frame generation sees the HUD-less image as the back buffer and gets no separate HUD-less input, so its
output has no UI (the full-size composite adds it).
```

#### 7.135
`int genFrames = own ? genCount : 1;`

```text
fg_multiplier as booted (never changed while running: switching 4x -> 3x at runtime was buggy; the user wants a
restart for both raising and lowering): the generated frames of this real frame (own window only: its pacer shows them; the game's window: one)
```

#### 7.136
`if (own && fps::Cutscene()) { const int r = MinRefreshes(); if (genFrames > r - 1) genFrames = r - 1; }`

```text
cutscenes: no more images than refreshes in the real frame (1/30, or 1/20 when the game can't keep 30): at 60 Hz
3x becomes 2x at 30 real frames instead of 20 real frames
```

#### 7.137
`const int set = own && pipeline == 2 ? (int)((pushed.load(std::memory_order_relaxed) + 1) & 1) : 0;`

```text
this frame's output set: the one of the job it becomes (PushJob: seq & 1); the game's window path: set 0
```

#### 7.138
`fi.opticalFlowScale = {1.0f / (float)displayW, 1.0f / (float)displayH};`

```text
as ffx_fsr3.cpp
```

#### 7.139
`XDBG(DebugProbeMarker(cb, outs[0]);)`

```text
log = 1: magenta in the output before the dispatch
```

#### 7.140
`XDBG(DebugProbeAllRecord(cb);)`

```text
every resource after generated frames 60, 360, 660...
```

#### 7.141
`const NVNcopyRegion region{0, 0, 0, displayW, displayH, 1};`

```text
AMD's output keeps the interpolation pass's alpha (the inpainting weight, 0 on most pixels) where the inpainting
pass writes nothing; the Switch compositor shows alpha 0 as black. The window gets opaque pixels: alpha = 1.
```

#### 7.173
`// Reference 7.173`

```text
The composite per generated frame: generated (display size, linear) + real frame (window texture at the visible offset)
+ its HUD-less copy -> genFull[set][k] at the visible size. In the game's queue right after frame interpolation, so it
reads the game's two window textures before the next frame is drawn into them; genFull[set] is reused only after the
pacer finished job p-2 (7.144), hudCap after the next frame's capture which comes later in the queue.
```

#### 7.174
`// Reference 7.174`

```text
Which real frame's UI (user): the nearest in time, the newest on a tie. Generated frame k is at times[k] of the way from
the previous real frame to the newest: 2x 0.5 -> newest; 3x 1/3 previous, 2/3 newest; 4x 1/4 previous, 1/2 and 3/4
newest. Without a valid previous frame (start, reset, scene change, previous not composited): newest.
```

#### 7.142
`XDBG(DebugProbeRows(cb, outs[0]);)`

```text
log = 1: rows of the generated, real and HUD-less frames
```

#### 7.143
`if (dispatched && !own) CopyRegion(cb, generated, Display(), back, Visible());`

```text
the generated frame into the window texture
```

#### 7.144
`if (own) {`

```text
own window: the pacer's copies of the previous frame (out of `generated` and the game's texture) come first
fg_pipeline 2: of the job before it (the one with this frame's output set; the game's textures: their acquire)
```

#### 7.175
`// Reference 7.175`

```text
This frame becomes the previous one for the next composite.
```

#### 7.145
`XDBG(prevEndNs = 0;)`

```text
(the real frame's copy is the pacer's: no end stamp)
```

#### 7.146
`XLOG("fg: dispatch failed (optical flow 0x%x, interpolation 0x%x): frame generation off\n", (unsigned)job.o...`

```text
the window texture still holds the real frame (the generated one is only copied in on success)
```

#### 7.147
`XDBG(const uint64_t presentTick = Ticks(); pace.fgCpuMs += (double)(presentTick - enterTick) / 19200.0;)`

```text
recording frame generation
```

#### 7.148
`int next = -1;`

```text
---- the real frame into the next window texture
```

#### 7.149
`XDBG(prevEndNs = 0; lastExitTick = 0;)`

```text
no end stamp this frame
```

#### 7.150
`XDBG(if (cfg.fgFinish) nvn.QueueFinish(queue);`

```text
fg_finish: the CPU waits until the GPU did everything (no frame in flight)
```

#### 7.151
`lastExitTick = Ticks(); pace.presentCpuMs += (double)(lastExitTick - presentTick) / 19200.0; pace.frames++;)`

```text
both presents + the acquire
```

#### 7.152
`uint8_t* windowMemory = nullptr;           // Reference 7.152`

```text
memory of the own window textures and the pace queue: frame generation's texture memory when it booted, else its own
block (BootWindow); null: the game's window is kept
```

#### 7.153
`void BootWindow() {   // Reference 7.153`

```text
Triple buffering is always on (user): a game window with 2 textures gets 3 own ones and the vsync pacer, with or without
frame generation. A window that already has 3 or more (SaltyNX's triple buffer, which hooks the game's import of
nvnBootstrapLoader and hands our SetTextures hook its 3 textures) is left alone (OwnWindowTextures: count != 2).
Without frame generation the memory comes from the block outside the C heap the game never uses (nn::os
AllocateMemoryBlock), else from the game's heap.
```

#### 7.154
`const size_t bytes = ((w * h * 4 + 0x20000) * (size_t)OWN_TEXTURES + (2u << 20) + 0x1FFFFF) & ~(size_t)0x1FFFFF;`

```text
estimate: 3 RGBA8 window textures (height padded to the 128-line block), each with alignment slack, + 2 MB for the pace
queue; whole 2 MB (AllocateMemoryBlock granularity). OwnWindowTextures checks the real sizes against it
```

#### 7.155
`if (!booted && !(ownWindow && window == ownWindow)) return false;   // Reference 7.155`

```text
without frame generation only the own window's presents come here: each becomes a plain pacer job
```

#### 7.156
`static uint64_t slowSum = 0;   // Reference 7.156`

```text
the period could only shrink (60 -> 120 Hz). A slower display (undocking a 120 Hz setup, 90 -> 60 ...) shows up as gaps
> 5/4 period right after the previous vsync (asked within period / 4, so not a skipped one): 8 in a row = the new period
(their average). The pacer runs with or without frame generation (triple buffering, 7.153), so this is the refresh rate
for fps::MaxFps without FG too (p335's separate probe thread reused the pacer's thread / stack storage and crashed in
nn::os CreateThread MapAliasStack whenever frame_generation = 0, user crash reports 2026-10-15; removed)
```

#### 7.157
`static uint64_t lastMeasure = 0;   // Reference 7.157`

```text
the period is only measured by two vsync waits in a row (WaitVsync: asked within period / 4 after the last vsync). With
1 refresh per image at the 60 FPS start value nothing waited twice, so a 120 Hz display stayed "60 Hz" (MaxFps 60:
locked at 60 until vsync_interval 2 made WaitGap wait twice; user 2026-10-15). When idle right after a shown image
(within period / 8 of its vsync), wait one more vsync: 16 times 0.25 s apart at the start, then every 5 s (rate changes,
7.156). An image pushed during that wait is shown one refresh later, hence the rarity
```

#### 7.158
`bool monitorOn = false;`

```text
refresh monitor (user: 50 Hz from FPSLocker still ran at 60 / 30): without frame generation nothing measured the refresh
rate (RefreshHz said 60). A small thread on the same vsync event as the pacer (only started when frame generation is not
booted, so the two never share it): 64 consecutive vsyncs through WaitVsync (its period filter, 7.61), then 2 s asleep
```

#### 7.159
`if (tried || booted || pacerReady) return;   // Reference 7.159`

```text
the pacer (own window, also without frame generation) already has the display's vsync event and measures the
refresh: no monitor. A second GetDisplayVsyncEvent fails (0xa72, seen on XCDE with frame generation off).
```

#### 7.160
`// Reference 7.160`

```text
XCDE: the HUD-less image is taken right before the first window draw after the game's final 3D draw (the TMAA
sharpness draw, 20.133), not before a fixed draw number. The order of the window draws varies: in many scenes (all
logged cutscene frames) the game first draws the sky colour into the window (ml::DrPixlSkyDome::renderColorBackground),
then the 3D frame (TMAA sharpness), then the UI (layer::LayerObjTop* finalRender); elsewhere the 3D frame is draw 0. With
the fixed number 1 the HUD-less copy was taken before the 3D frame in the sky-colour scenes (only sky colour): frame
generation took the whole picture as UI (user: UI blinking on generated frames). fg_hudless_draw is only the fallback
when the final 3D draw was not seen; -1 still turns the HUD-less image off.
```

#### 7.161
`// Reference 7.161`

```text
Window draw number of the game's final 3D draw in this frame (-1 = not yet), reset at the present.
```

#### 7.162
`// Reference 7.162`

```text
Full-size UI over generated frames (user: the UI on generated frames was soft: frame generation runs at half the window
size and AMD's frame interpolation put the UI in at that size). Own memory block (7.170): two full-size HUD-less copies
(hudCap, newest and previous real frame, alternating by frame parity) and one full-size output per generated frame and
pipeline set (genFull). Frame generation gets the HUD-less image on both sides (no UI in its output); the shader
xc1fsr_ui_full (shaders/fg) scales each generated frame to the visible window size and puts the UI back from a real
frame (7.173). uiFull = all of it set up (7.169); otherwise the old path (AMD's UI at half size).
```

#### 7.163
`// Reference 7.163`

```text
The previous real frame's window texture index; prevValid = its full-size HUD-less copy and UI composite were made
(cleared when a frame is not generated). Needed for 3x / 4x (7.174).
```

#### 7.176
`namespace { bool Hd() { return fsr::Settings().output1080p != 0 || game::IsXc3; } }`

```text
1920x1080 window (xc3fsr output_1080p, XC3)
```

#### 7.177
`if (game::IsXc3) {`

```text
xc3fsr: frame interpolation's render-size textures (5 x 4 + 1 x 2 bytes per pixel) for renders above 1280x720
```

#### 7.178
`const bool hd = Hd();`

```text
XC3: 1920x1080 window
```

## 8. source/program/fg.hpp

#### 8.1
`#include <cstdint>`

```text
FSR 3.1 frame generation (boot setting frame_generation): AMD's optical flow + frame interpolation components
(source/ffx) on the NVN backend (fg_backend). Inputs as in AMD's FSR3: the HUD-less frame (captured from the window texture
before the game's UI is drawn, fg_hudless_draw), the back buffer with UI, and the upscaler's dilated depth / motion vectors
and camera of the same frame. The interpolated frame is presented before the real one (present interval 1 while generating).
```

#### 8.2
`void Boot();`

```text
boot (nnMain): its memory from the game's heap
```

#### 8.3
`bool Enabled();`

```text
Boot got its memory: frame generation can run (menu: its settings shown)
```

#### 8.4
`void OnSetRenderTargets(NVNcommandBuffer* cmd, int count, const NVNtexture* const* colors, uintptr_t site);`

```text
the game's color target binds and draws: HUD-less capture
```

#### 8.5
`void OnCopyTexture(NVNcommandBuffer* cmd, const NVNtexture* src, const NVNtexture* dst, uintptr_t site);`

```text
log only
```

#### 8.6
`void BeforeDraw(NVNcommandBuffer* cmd, uintptr_t site);`

```text
site: the draw's return address (logged)
```

#### 8.7
`bool Present(NVNqueue* queue, NVNwindow* window, int index, PFNNVNQUEUEPRESENTTEXTUREPROC realPresent);`

```text
in place of the game's present: true if the frame (generated + real) was presented here
```

#### 8.8
`NVNtexture* const* OwnWindowTextures(NVNwindowBuilder* builder, int count, NVNtexture* const* game, int* ou...`

```text
Own window (triple buffering) and paced presents: a game window with fewer than 3 textures gets frame generation's 3;
the game keeps rendering into its own 2 (its acquires return them, its presents hand the frame to the pacer thread),
and the pacer thread presents every image from its own queue, each right after the refresh that showed the one before
(nn::vi vsync event): the generated frame, one refresh later the real one; without generation at the game's interval.
```

#### 8.9
`NVNtexture* const* OwnWindowTextures(NVNwindowBuilder* builder, int count, NVNtexture* const* game, int* ou...`

```text
nullptr: game's kept
```

#### 8.10
`bool IsPaceQueue(const NVNqueue* queue);`

```text
the pacer's queue (its presents come back through SaltyNX into our hook)
```

#### 8.11
`NVNwindowAcquireTextureResult AcquireOwn(NVNsync* sync, int* index);`

```text
own window: the game's acquires
```

#### 8.12
`int ActiveTextures(const NVNwindowBuilder* builder, const NVNwindow* window, int count);`

```text
own window: all 3
```

#### 8.13
`bool SetPresentInterval(const NVNwindow* window, int interval);`

```text
own window: kept for the pacer (true)
```

#### 8.14
`void TakeWaits(double ms[4]);`

```text
debug: ms the game's thread waited in frame generation since the last call (acquire,
```

#### 8.15
`#endif`

```text
hand-over, previous frame's GPU work, window finalize)
```

#### 8.16
`bool Active();`

```text
generating frames now (menu)
```

#### 8.17
`bool Failed();`

```text
could not start (shaders missing / from another version, memory): see the log
```

#### 8.18
`float LastGpuUs();`

```text
GPU time of the last generated frame's work (optical flow + interpolation)
```

#### 8.19
`float RefreshHz();`

```text
the display's refresh rate as the pacer measured it (60 until measured / no pacer)
```

#### 8.20
`bool CutsceneSlow();`

```text
cutscene with frame generation: real frames at 20 FPS (the game can't keep 30)
```

#### 8.21
`struct Stats { uint32_t real, generated, genLate, realLate, plain; };`

```text
the pacer's images since the last call (statistics overlay): real frames shown with generated ones, generated frames
shown, either shown later than planned (a refresh missed), real frames shown without generated ones
```

#### 8.22
`float RealFrameSeconds();`

```text
with frame generation: how long one real frame is shown (all its images)
```

#### 8.23
`int MaxMultiplier();`

```text
fg_multiplier at boot (2..4): the generated frames' textures were made for it
```

#### 8.24
`void BootWindow();                     // Reference 8.24`

```text
at boot, after Boot: memory for the own window (triple buffering), always
```

#### 8.25
`void StartRefreshMonitor();            // Reference 8.25`

```text
starts the refresh monitor (7.158) once, from fps::OnPresent while frame generation is not booted
```

## 9. source/program/fg_backend.cpp

#### 9.1
`static_assert(fg::kFgScratchPerWarp == 0, "a frame generation shader needs scratch memory: remove its CRS /...`

```text
No shader scratch memory is set up: every frame generation pass must compile to 0 bytes per warp (gen_fg_passes.py takes
the largest SCRATCH_MEM_BYTES_PER_WARP of the passes from glslc). Without a pool a pass's local loads would read 0.
```

#### 9.2
`constexpr int MAX_RES = 96;`

```text
internal + external resources of both components (index 0: the null resource)
```

#### 9.3
`constexpr int DESCRIPTORS = 640;`

```text
texture pool entries after NVN's reserved ones (textures + per-mip images)
```

#### 9.4
`constexpr int CB_SLOTS = 3;`

```text
frames in flight
```

#### 9.5
`NVNtexture tex;`

```text
internal textures
```

#### 9.6
`const NVNtexture* ext;`

```text
external textures (window, captured frames, upscaler outputs)
```

#### 9.7
`uint64_t extAddress;`

```text
external: storage it was registered with (re-registered when it changes)
```

#### 9.8
`NVNbufferAddress addr;`

```text
buffers
```

#### 9.9
`char name[48];`

```text
(probe log)
```

#### 9.10
`int resCount = 1;`

```text
0: null resource
```

#### 9.11
`bool IntegerFormat(FfxSurfaceFormat f) {`

```text
integer formats are cleared with the clear color's bits (as VkClearColorValue: R32_UINT depth cleared with 1.0f)
```

#### 9.12
`bool Describe(Res& r, const NVNtexture* t) {`

```text
sampled and per-mip image descriptors of a texture (re-registering keeps the ids)
```

#### 9.13
`FfxVersionNumber GetSDKVersion(FfxInterface*) { return FFX_SDK_MAKE_VERSION(1, 1, 4); }`

```text
------------------------------------------------------------------ FfxInterface
```

#### 9.14
`c->waveLaneCountMin = c->waveLaneCountMax = 32;`

```text
Maxwell warps
```

#### 9.15
`if (!in->resource) { out->internalIndex = 0; return FFX_OK; }`

```text
the null resource
```

#### 9.16
`if (r.extAddress != address || (int)r.desc.width != w || (int)r.desc.height != h || r.desc.format != in->de...`

```text
new texture storage at this object (the game remakes its buffers): its descriptors again
```

#### 9.17
`FfxErrorCode UnregisterResources(FfxInterface*, FfxCommandList, FfxUInt32) { return FFX_OK; }`

```text
registrations are kept (by texture)
```

#### 9.18
`FfxErrorCode DestroyResource(FfxInterface*, FfxResourceInternal, FfxUInt32) { return FFX_OK; }`

```text
contexts live as long as the game
```

#### 9.19
`if (cbUsed + n > CB_SLOT_BYTES) {`

```text
(a frame uses a few KB of its 64 KB) recorded dispatches would read overwritten constants
```

#### 9.20
`int FindPass(FfxEffect effect, FfxPass pass, int part) {`

```text
The pipeline of a pass: its bindings by name (as the SDK's backends fill them from the shader reflection). For a
pyramid split in two (part 1 / 2), the bindings of both parts: slotIndex = part 1's slot, arrayIndex = part 2's
(0xFF: not used by that part).
```

#### 9.21
`int HalfVariant(int p) {`

```text
the t = 0.5 variant (<pass>_t2, same bindings: gen_fg_passes.py checks) of a pass, -1 if it has none
```

#### 9.22
`bool halfTime = false;`

```text
SetHalfTime: the frame being interpolated is at t = 0.5
```

#### 9.23
`const char* Narrow(const wchar_t* w) {`

```text
a binding name for the log (the recording thread only: one static buffer)
```

#### 9.24
`if (first < 0 && !XC3FSR_DEBUG_BUILD && effect == FFX_EFFECT_FRAMEINTERPOLATION && pass == FFX_FRAMEINTERPO...`

```text
release: AMD's debug view pass has no shader (fg_debug is debug-only, it never runs): an empty pipeline (RecordCompute skips it)
```

#### 9.25
`void RecordPart(const FfxComputeJobDescription& j, int pass, int part, uint32_t gx, uint32_t gy, uint32_t gz);`

```text
------------------------------------------------------------------ jobs (recorded as scheduled)
```

#### 9.26
`const bool logBindings = fsr::Settings().log && framesBegun <= 2;`

```text
every binding of the first two frames
```

#### 9.27
`const int sampler = reservedSmp;`

```text
linear clamp: the only sampler the passes use (it rides in the combined handle)
```

#### 9.28
`if (missing || (logBindings && r == &res[0]))`

```text
never left unbound: an unbound slot reads descriptor 0 (address 0)
```

#### 9.29
`nvn.CommandBufferBindTexture(cmd, NVN_SHADER_STAGE_COMPUTE, slot,`

```text
combined handles: the shaders declare sampler2D like FSR's (AMD's separate texture2D + sampler read the
separate binding table, which stayed 0 on this NVN version with both BindTexture and BindSeparateTexture)
```

#### 9.30
`const int last = (r->levels < MAX_MIPS ? r->levels : MAX_MIPS) - 1;`

```text
a mip past the chain (the 13 pyramid images of a smaller pyramid): its last level, as AMD's backends do
```

#### 9.31
`XDBG(if (part == 2 && fsr::Settings().fgP2Test == 1 && mip > 5) mip = 5;)`

```text
fg_p2_test 1: no image of a mip past 5
```

#### 9.32
`if (id < 0 || (logBindings && r == &res[0]))`

```text
never left unbound: an unbound image writes through descriptor 0
```

#### 9.33
`void RecordJob(const FfxComputeJobDescription& j, int pass, int part, uint32_t gx, uint32_t gy, uint32_t gz) {`

```text
one dispatch (a pyramid's part 1 and part 2 count as two jobs; debug build: fg_max_jobs / fg_skip_job / profile)
```

#### 9.34
`if (halfTime) {`

```text
a frame at t = 0.5: the variant with t compiled in (the time factors fold away: ~2 % fewer instructions)
```

#### 9.35
`if (info.part == 1 && pass + 1 < FGP_COUNT && kFgPasses[pass + 1].part == 2)`

```text
part 2: SPD's last-workgroup stage, one workgroup
```

#### 9.36
`default: break;`

```text
discard: nothing to do
```

#### 9.37
`FfxErrorCode ExecuteGpuJobs(FfxInterface*, FfxCommandList, FfxUInt32) { return FFX_OK; }`

```text
recorded when scheduled
```

#### 9.38
`bool LoadPrograms(uint8_t* code, size_t codeBytes, uint8_t* control) {`

```text
------------------------------------------------------------------ shaders (XC3FSR_SD_DIR/shaders, like FSR's)
```

#### 9.39
`size_t n = 0x400;`

```text
the GPU may prefetch past the last program
```

#### 9.40
`const size_t texturePoolBytes = (size_t)(reservedTex + DESCRIPTORS) * descriptorSize;`

```text
descriptor pools at the start of the data pool (offsets 4 KB aligned)
```

#### 9.41
`nvn.SamplerBuilderSetMinMagFilter(&sb, NVN_MIN_FILTER_LINEAR, NVN_MAG_FILTER_LINEAR);`

```text
s_LinearClamp: the only sampler these passes sample with
```

#### 9.42
`cbBase = (size_t)(cbMemory - dataCpu);`

```text
(p318 took dataUsed after the profile's stamps: the last 1 KB overlapped them)
```

#### 9.43
`if (checkCpu) memset(checkCpu, 0, MAX_CHECKS * 16);)`

```text
dispatch profile (log = 1)
```

#### 9.44
`memset(&res[0], 0, sizeof(res[0]));`

```text
the null resource (index 0): a 1x1 texture, what an unbound input reads
```

#### 9.45
`const NVNtexturePool* gameTextures; const NVNsamplerPool* gameSamplers;`

```text
the game's pools again: pool bindings stay on the queue for the command buffers after this one (as FSR's EndFrame)
```

#### 9.46
`XDBG(DebugBeginFrame();)`

```text
dispatch profile, fg_max_jobs
```

#### 9.47
`constexpr int FG_STRIPS = 16;`

```text
group strips for frame generation (as fsr.cpp 16.280): the 2D full-frame passes (setup, reconstruct_and_dilate,
reconstruct_previous_depth, game_motion_vector_field, optical_flow_vector_field, disocclusion_mask, inpainting, the
interpolation pass, optical flow prepare_luma / v5 search / v5 filter) are built with STRIPS=1 (build_fg.sh: group x =
z * gl_NumWorkGroups.x + x) and dispatched as (w, groups down, groups across / w): the GPU walks the frame in w-group-wide
vertical strips. w = a width near FG_STRIPS (within a quarter) that divides the group count, else the usual dispatch.
Same pixels and work per group (fgtest bit-exact)
```

#### 9.48
`if (const int w = gx && gy ? StripWidth(pass, gx, gz) : 0; w > 0) nvn.CommandBufferDispatchCompute(cmd, w, gy, gx / w);   // Reference 9.48`

```text
strip-ordered dispatch (9.47)
```

#### 9.60
`// Reference 9.60`

```text
RegisterTexture / BindPools / LinearSampler: descriptors for textures outside frame generation's resources (full-size UI)
in this backend's pools, the pools on a command buffer, the linear clamp sampler.
```

## 10. source/program/fg_backend.hpp

#### 10.1
`#include "debug.hpp"`

```text
FidelityFX SDK backend on NVN for the frame generation components (FSR 3.1 optical flow + frame interpolation, AMD's
own component code in source/ffx). The components call this interface to create resources, bind them by shader name
and dispatch; jobs are recorded into the command buffer set with SetCommandBuffer as they are scheduled (in the order
AMD's backends execute them), so no job list is kept (a job is ~28 KB).
```

#### 10.2
`bool Init(void* textureMemory, size_t textureBytes, void* dataMemory, size_t dataBytes, void* codeMemory, v...`

```text
GPU memory (4 KB aligned, sizes 4 KB multiples): textures (CPU no access), data (descriptor pools, constant ring,
buffers, uploads; CPU uncached), shader code (ShaderCodeBytes) and control sections (ShaderControlBytes, CPU memory).
Loads the frame generation shaders from XC3FSR_SD_DIR/shaders (false: missing / another version).
```

#### 10.3
`void SetCommandBuffer(NVNcommandBuffer* cmd);`

```text
Commands of the next jobs go here (the pools of this backend are set on it first)
```

#### 10.4
`void SetHalfTime(bool half);`

```text
the next dispatches interpolate at t = 0.5: the _t2 shader variants
```

#### 10.5
`void BeginFrame();`

```text
constant ring slot of a new frame (3 in flight)
```

#### 10.6
`FfxResource Texture(const NVNtexture* texture, FfxSurfaceFormat format, bool uav, const wchar_t* name);`

```text
An external texture for the components (window texture, captured frames, the upscaler's textures)
```

#### 10.7
`FfxSurfaceFormat FormatOf(int nvnFormat);`

```text
FFX_SURFACE_FORMAT_UNKNOWN if not mapped
```

#### 10.8
`void* DataMemory(size_t bytes, size_t align, NVNbufferAddress* gpu);`

```text
CPU-visible GPU memory of the data pool
```

#### 10.9
`const NVNtexture* TextureOf(FfxResourceInternal r);`

```text
an internal or registered resource's texture (nullptr: buffer)
```

#### 10.10
`int ProbeRecord(NVNcommandBuffer* cmd, NVNbufferAddress gpu, int max);`

```text
a row piece of every resource -> gpu
```

#### 10.11
`// Reference 10.11`

```text
Descriptors and pools for xc3fsr's own passes on frame generation's command buffer (full-size UI, 7.167).
```

## 11. source/program/fg_passes.hpp

#### 11.1
`#include <cstdint>`

```text
Generated by fsrbuild/gen_fg_passes.py from the glslc reflection (nvn_pipeline.sh) of the frame generation shaders
(FidelityFX SDK 1.1.4 optical flow + frame interpolation, VK GLSL through ffxnvn). Do not edit.
part: 1 / 2 = the two dispatches of an SPD pyramid split for NVN's 8 storage images per stage (0 = whole pass)
half: 1 = the pass's variant with the generated frame's time t = 0.5 compiled in (<pass>_t2), run for frames at t = 0.5
```

#### 11.2
`#ifdef XC3FSR_DEBUG`

```text
AMD's debug view (fg_debug 1): debug build only
```

#### 11.3
`inline constexpr uint32_t kFgScratchPerWarp = 0u;`

```text
largest SCRATCH_MEM_BYTES_PER_WARP of these passes (ffx_frameinterpolation_disocclusion_mask_pass_t2)
```

## 12. source/program/fg_shaders_manifest.hpp

#### 12.1
`#include "shaders_manifest.hpp"`

```text
Generated by dev/gen_manifests.py: the frame generation shaders this build expects in shaders.pak ("fg/<name>..."), one
per FgPassId in kFgPasses order: keys (FNV-1a 32 hashes), sizes and CRC32 as shaders_manifest.hpp.
```

## 13. source/program/fps.cpp

#### 13.1
`constexpr float STEP_30 = 1.0f / 30.0f;`

```text
FPSLocker's numbers (4F5C96E2D97F45AC.yaml): the frame step is the measured frame time, clamped. Unlocked (target
60): 1/60 .. 2/60. 30 FPS: 1/30 .. 2/30. Cutscenes: exactly 1/30 (the game's own 30 FPS step: they are timed in
frames, a longer step from a slow frame would run them ahead).
```

#### 13.2
`constexpr float TICKS_PER_SECOND = 19200000.0f;`

```text
cntpct_el0
```

#### 13.3
`constexpr float DR_MARGIN = 0.85f;`

```text
the frame generation budget: 85 % of the real frame time (the game times only part of its GPU work: FSR and frame
generation's copies are outside); measured on the console: stable at 85, lower values make the levels hunt
```

#### 13.4
`bool hooked = false;`

```text
the speed hooks are in (the frame rate is always unlocked)
```

#### 13.5
`float gameSpeed = STEP_30;`

```text
the step of the last frame (seconds)
```

#### 13.6
`float MaxFps() {`

```text
the unlocked frame rate: the display's refresh rate (MIN_HZ 40..MAX_FPS; measured by frame generation's pacer, or by the
refresh monitor (7.158) when frame generation isn't booted, e.g. 50 Hz set with FPSLocker) divided by vsync_interval
```

#### 13.7
`HOOK_DEFINE_INLINE(RenderSyncLimit) {`

```text
The game's frame limiter (game.hpp RenderSyncLimit): s0 = 1/60 x interval x 0.997 seconds per frame at least.
Unlocked: 1/MaxFps instead of 1/60 (60 FPS cap unchanged at max_fps 60 / 60 Hz)
The hook runs once per spin iteration (b.pl at 0x6AB170 loops back to the clock read at 0x6AB074): s8 = the time
since the frame began, s0 = the limit (seconds). While the limit isn't reached, the main thread sleeps instead of
spinning: all but the last 1 ms in one sleep, then 10 us steps (gdb, p316: with 10 us steps only, the loop was
~40% of core 0 at the title - tens of thousands of wake-ups a second). Installed always: the game's own limiter
spins without it too.
```

#### 13.8
`if (left < 0.0f) return;`

```text
limit reached: the loop ends
```

#### 13.9
`HOOK_DEFINE_INLINE(WorkCpuSyncPolled) {`

```text
ml::WorkCpu::sync mode 0: the main thread busy-waits (core 0 at 100% at the title, user; gdb + TLS thread CPU time:
MainThread ~91% of core 0, polling in this loop while the worker / render threads finish). 50 us sleep per poll.
```

#### 13.10
`HOOK_DEFINE_INLINE(FrameStep) {`

```text
The frame step (`mov w8, #0x21a0` after the frame's update call: only callee-saved registers are live)
```

#### 13.11
`if (!unlocked || !last) { gameSpeed = STEP_30; return; }`

```text
off: the game's own step stays
```

#### 13.12
`const float lo = cutscene || locked ? STEP_30 : 1.0f / MAX_FPS;`

```text
cutscenes: exactly 1/30 (user 2026-10-14: a 1/20 step at FG 3x's 20 real frames broke Crossroads of Destiny;
slow frames slow the cutscene down, as the game does). Otherwise never shorter than 1/30 while locked, up to
1/15; unlocked: the real frame time down to 1/120. Not 1 / MaxFps(): when the refresh rate was unknown (60) at 120 Hz
the game ran 80-100 FPS with a 1/60 floor = the whole game 1.3-1.7x too fast (user p334: title flag, sunset 18 s)
```

#### 13.13
`XDBG(DebugCutTicks(now, last, step);)`

```text
the event timeline's advance per tick (off: XC3FSR_CUT_TICK_LOG)
```

#### 13.14
`HOOK_DEFINE_INLINE(EffectSpeed) {`

```text
Effects: the layer speed stored per frame becomes the frame's step * 30 ([x20 + 4])
```

#### 13.15
`HOOK_DEFINE_INLINE(MenuWait) {`

```text
Quest log sequence waits (frames): scaled by 1 / (step * 30)
```

#### 13.16
`HOOK_DEFINE_INLINE(WindStep) {`

```text
Wind: the frame's step instead of the 30 FPS constant
```

#### 13.17
`HOOK_DEFINE_INLINE(CameraStick) {`

```text
Camera stick rotation: the game adds a per-frame yaw / pitch step; scaled by the frame's step (1 at 30 FPS)
```

#### 13.18
`HOOK_DEFINE_INLINE(DrBudget) {`

```text
Dynamic resolution budget per vsync (the game multiplies it by the present interval). Unlocked: 96 % of the frame
time at dynres_fps_target. Frame generation running: 96 % of 1/30 less frame generation's own GPU time, so the game
leaves room for it. Otherwise the game's own.
```

#### 13.19
`if (!*MainVar<void*>(game::DrObject)) return;`

```text
the game's null path
```

#### 13.20
`const float realFrame = fg::RealFrameSeconds();`

```text
a real frame's time with frame generation (2x at 60 Hz: 1/30; 3x: 1/20; 120 Hz displays: per the pacer)
```

#### 13.21
`ctx->S[0] = budget;`

```text
the game multiplies this by its interval global (always 1 now, 13.43) before dividing the measured load by it
```

#### 13.22
`ctx->S[0] = 1.0f / (float)TargetFps();   // Reference 13.22`

```text
refresh rate / vsync_interval (13.63): the whole frame time, no fixed margin (user: the
margin is only dynres_margin; the 0.85 here made capped gameplay keep ~19 % headroom with dynres_margin 5)
```

#### 13.23
`XDBG(DebugDrLog(ctx->S[0]);)`

```text
log = 1: the game's measured GPU time against the budget
```

#### 13.24
`std::atomic<uint32_t> drawEnds{0};`

```text
cutscene_serial_render: in cutscenes the game runs its own non-threaded frame (update, then the tick's render, nothing
in parallel; game.hpp RunSingle_ThreadRenderRead). Threaded, the render thread draws tick N while tick N+1's update
already processes the next cut: models it hides vanish from the cut's last frame (user: seen with overclocking,
where the update thread gets there before the render thread took its snapshot). Switched at the start of a frame,
before the game reads the flag; the game's own value is put back after the cutscene.
cutscene_serial_render 2 (user 2026-10-14: 1 shows the new cut's models in their previous pose for 2 frames, the
non-threaded frame's animation lags its camera): the game's threaded frame, but tick N+1's update starts only when
the render thread has recorded tick N's 3D frame (DrMan::end), so it can't hide models the render still reads.
Waits at most 50 ms (a frame the render thread doesn't draw: no wait after that).
```

#### 13.25
`if (!*reinterpret_cast<volatile uint8_t*>(ctx->X[23])) return;`

```text
not threaded: nothing runs in parallel
```

#### 13.26
`if (t - t0 > 960000) { orderTimeouts++; break; }`

```text
50 ms
```

#### 13.27
`volatile bool loadingIcon = false;`

```text
the game's "Loading..." icon shown: no frame generation (user: it slowed loading down - the game loads per frame and
frame generation holds it at 30 real frames)
```

#### 13.28
`kickSeq = drawEnds.load(std::memory_order_acquire);`

```text
before this frame's render is kicked (0x6F2E8C)
```

#### 13.29
`Code(game::QteFactor, 0x1E2E1008);`

```text
fmov s8, #1.0: neutral at 30 FPS too (the factor is step * 30 = 1 there)
```

#### 13.30
`WorkCpuSyncPolled::InstallAtOffset(game::WorkCpuSyncPolled);`

```text
the main thread's job wait sleeps between polls
```

#### 13.31
`RenderSyncLimit::InstallAtOffset(game::RenderSyncLimit);`

```text
the frame limiter sleeps (and max_fps above 60 when unlocked)
```

#### 13.32
`ThreadRenderRead::InstallAtOffset(game::RunSingle_ThreadRenderRead);`

```text
cutscene_serial_render (live: menu)
```

#### 13.33
`XDBG(if (cfg.unlockFps || cfg.frameGeneration) DrMeasure::InstallAtOffset(game::DrMeasured);)`

```text
the DR log
```

#### 13.34
`if (cutscene && fgWanted && fsr::Settings().fgCutsceneFps == 15) return 1.0f / 15.0f;`

```text
fg_cutscene_fps 15 (4x at 60 Hz)
```

#### 13.35
`return cutscene && fgWanted && fg::CutsceneSlow() ? 1.0f / 20.0f : STEP_30;`

```text
cutscenes: 30, 20 when the game can't
```

#### 13.36
`const uint8_t* fm = *MainVar<uint8_t*>(game::EventFrameMan_Got);`

```text
an event whose timeline runs (event::FrameManager frame > 1): the title screen / main menu is an event too, its
frame stays at 1 (user, overlay "cutscene 1") -> no 30 FPS lock, no fg_mode 1 frame generation there
```

#### 13.37
`fgWanted = fg::Enabled() && cfg.frameGeneration && cfg.mode == fsr::MODE_FSR && !loadingIcon &&`

```text
frame generation needs FSR's inputs (mode 3): in the other modes it generates nothing, so the real frames keep the
game's interval (cutscenes 30 FPS; before: interval 1 without generated frames = cutscenes at 60)
```

#### 13.38
`(cfg.fgMode == 0 || (cfg.fgMode == 1 && cutscene));`

```text
fg_mode 2: never (memory taken, nothing generated)
```

#### 13.39
`locked = !unlocked || cutscene;`

```text
30 FPS only for cutscenes (frame generation: the pacer shows each real frame + one generated)
xc3fsr: videos too
```

#### 13.40
`if (!unlocked) return;`

```text
the game's own interval (frame generation sets 1 for its two presents itself)
```

#### 13.41
`const float hz = fg::RefreshHz();`

```text
FPSLocker writes both: the game sees nothing to apply, the window gets the interval here
frame generation: always 1 (each real frame is shown with a generated one: 30 real frames, 60 shown; cutscenes get
their 1/30 step from the clamp above)
refreshes per frame for 30 FPS (locked) / at most 60 FPS (unlocked) at the display's rate (120 Hz: 4 / 2); frame
generation: 1, its pacer spaces the images (fg::MakeSchedule)
```

#### 13.42
`if (!fgWanted) {`

```text
unlocked: the game's limiter (RenderSyncLimit, max_fps) caps it, the window only syncs
```

#### 13.43
`const uint32_t gameInterval = 1;`

```text
the game's own interval global (60 Hz refreshes per frame) stays 1: its only readers are DevGraph::getFrameSyncSec
(hooked, 13.49), the render sync limiter (13.46), the DR budget (13.18 / 13.48) and its own setter / apply. So the game
never throttles itself below the window's rate (120 Hz vsync_interval 2 locked menus at 30 FPS when the window interval
was copied here, p333 / user 2026-10-15) and time-based systems take the measured frame time instead (13.47 / 13.49)
xc3fsr: locked (cutscene types 3/4, videos, title) = the game's own 30 FPS pacing too (vsync pair 2), no exceptions
```

#### 13.44
`constexpr float MAX_FPS = 120.0f;`

```text
the unlocked frame rate cap, fixed (no option): 120 FPS, never above the display's refresh rate (measured by frame
generation's pacer; 60 without it). vsync_interval divides it: the game shows a frame every N refreshes
```

#### 13.46
`if (unlocked) ctx->S[0] = LimiterSeconds();   // Reference 13.46`

```text
s0 = the limiter's target frame time (the game: refresh period x its interval). Ours: 1 / max FPS unlocked, 1/30 (1/20,
1/15) in locked cutscenes, the real frame time with frame generation (fps::MinRealFrameSeconds / fg::RealFrameSeconds)
xc3fsr: the game's limit already follows the interval we set; only sleep instead of spinning
```

#### 13.47
`*MainVar<float>(game::FrameSec) = step;   // Reference 13.47`

```text
game::FrameSec (0xEA538C; GOT 0xB845D8 = 15356812. p334-p336 had 0xEA530C by a hex slip: a game float, overwritten
there each frame, so the speed fix did nothing; found with gdb 2026-10-15: 0xEA538C = 0.01668 = 1/60 at 81 FPS): seconds per frame, stored once by an init function (0x328FB8 = getFrameSyncSec() at that
time) and read by ~12 systems every frame (0x142690, 0x27E7E4, 0x2C9298.., 0x318654, 0x42D28C, 0x4A4484, 0x556FB4,
0x557004 ...: day / night and other per-frame advances). Written every frame with the measured step so they follow
the real frame rate (p239's day / night half speed with frame generation came from this value)
```

#### 13.48
`ctx->S[0] = LimiterSeconds();   // Reference 13.48`

```text
locked (cutscene) without frame generation: the budget the game had with interval 2 at 60 Hz (1/30 s); without this the
interval-1 global would halve it and drop the cutscene resolution
```

#### 13.49
`HOOK_DEFINE_TRAMPOLINE(FrameSyncSec) {`

```text
ml::DevGraph::getFrameSyncSec (1.0.0 0x713754 by code): refresh period x the interval global (2 x if 0). Callers
0x19950C (x / sec), 0x274B88 (time x sec, GfFieldLodColiAnim::getAnimEndTime in 1.0.0), 0x328FB8 (the FrameSec init
store). Unlocked: the measured step
```

#### 13.51
`const int n = locked ? (int)(hz / 30.0f + 0.1f) : (int)(hz / MaxFps() + 0.5f);`

```text
locked (cutscenes, 30 FPS with the fixed 1/30 step): refreshes per frame rounded DOWN (supported 60..120 Hz: 65, 70, 72,
75, 80, 90, 95, 100, 110 are not multiples of 30). Rounding up (75 Hz -> 3 = 25 FPS) played cutscenes in slow motion,
rounding to nearest at 65 Hz (2 = 32.5 FPS) too fast. Down + the limiter's 1/30 (13.46) = 30 real frames per second at
every rate (uneven presentation where the rate isn't a multiple of 30). Unlocked: hz / MaxFps is whole (MaxFps = hz /
vsync_interval)
```

#### 13.52
`HOOK_DEFINE_INLINE(FrameworkBeginFrame) {`

```text
fw::Framework::beginFrame (1.0.0 0x17BF38): UpdateInfo at +0x78: [0] = 1 / fps (+20, 30), [1] = [0] x update speed [2]
(+128; recomputed only when the speed changes, 0 after a reset / pause). Every applet has its own Framework: the field's
is FPSLocker's / FrameStep's SpeedObjA, the title screen's (tl::TitleApplet) was never touched -> its 3D scene (flag)
ran 1/30 per frame: 3.4x at 103 FPS (user p337, gdb: all other steps 1/103). At the join of both paths, before the
tail call that hands the UpdateInfo on: the measured step, times the speed
```

#### 13.53
`HOOK_DEFINE_INLINE(RenderSpeed) {`

```text
the renderer's own clock: ml::DrMan +7308 = global speed (+7300) x model speed (+7304), stored by DrMan::beginSetup /
apply each frame; ~30 renderer parts advance by +7308 x 1/30 per render frame (ml::DrMdoMat::updateFlagWaveTbl = the title
flag, material / UV animations, DrMdoCtlNom, MPF, env collision...). Above 30 FPS they ran fast (title flag 3.4x at 103
FPS, user p338; also in the field). The game rewrites +7300 every frame (setGlbSpd via the ScnRenderDrSys vtable slot
0x90: a live poke didn't stick), so the product is scaled at its two stores by step x 30 (1 at 30 FPS / in cutscenes)
```

#### 13.54
`struct EventInfo { uint32_t magic, id, category, count; };`

```text
the event being started and its bdat "category" (1.0.0 gf::GfDataEvent::getEventType = the row's "category" u8 in
whichever EVT_list* table holds the ID: listBf / listQst01 / listFev01 / listTlk01 ...). User: cheap talk cutscenes
(text bubbles, fine at 60 FPS) shouldn't be treated like directed ones (XCX had such a type field). Captured live to
learn the values; magic "CXEV" to find it in memory
```

#### 13.55
`cutscene = eventActive && (int)eventInfo.category >= CUTSCENE_LOCK_TYPE;   // Reference 13.55`

```text
the event frame counter still detects that an event plays (eventActive: overlay "T<n> cutscene <frame>"); only types
(bdat category) >= CUTSCENE_LOCK_TYPE (3, fixed: user "don't make it configurable") count as a cutscene for everything else (30 FPS lock + 1/30 step, cutscene dynres
range / margin, FG cutscene mode, render order). User 2026-10-16 (from XCX knowledge + overlay): 0 = gameplay (never
locked), 1 = simple talk scenes (text bubbles, fine at 60), 3 = directed with simple motion (to be tested at 60),
4 = main cutscenes; default lock 4 and up -> 3 and up (user: T3 breaks at 60 too; T2 checked fine unlocked)
```

#### 13.56
`if (!game::Ported(game::FrameStep)) {   // Reference 13.56`

```text
frame rate unlock not ported: only the limiter sleep (render thread) is installed; the game keeps its own frame rate
and present interval, fps:: state stays "locked"
```

#### 13.57
`HOOK_DEFINE_INLINE(RenderSpeedBits) {   // Reference 13.57`

```text
XCDE's DrMan::beginSetup site: the renderer speed is in s0 and, as raw bits, in w8 (stored as is to + 14400): both scaled
```

#### 13.58
`bool native = false;`

```text
native = the game steps by its own measured frame time (XCDE: fw::Applet::wkUpdate dt = the frame's measured time,
at most 2 x 1/30), so no frame step hook is needed. Cutscene state from the event sequences' onEnter / onLeave
(game::SeqCsEvent = realtime cutscenes, game::SeqScriptEvent = scripted talk events)
```

#### 13.59
`if (game::Ported(game::CsEvent_OnEnter)) {   // Reference 13.59`

```text
event sequence hooks (both kinds call fw::RenderParam::setEventScene on enter / leave)
```

#### 13.60
`native = true;   // Reference 13.60`

```text
unlock with the native step: DR budget, renderer speed (material animations step 1/30 per render frame) and the
layer (UI) step are what still assume 30 FPS
```

#### 13.61
`if (game::Ported(game::CsEvent_OnEnter)) {   // Reference 13.61`

```text
category for the overlay and the lock: realtime cutscene 4 (locked at 30 like XC2 T3+), scripted event 2 (unlocked)
```

#### 13.62
`if (native) {   // Reference 13.62`

```text
present-to-present time (clamped 1/120 .. 2/30, 1/30 minimum while locked) = gameSpeed (dynres, renderer speed)
and the layer manager step (+0x70; XCDE initializes 30 FPS / 1/30 there)
```

#### 13.63
`float TargetFps() { return MaxFps(); }   // Reference 13.63`

```text
dynamic resolution's frame rate = what vsync_interval gives (refresh rate / interval). There is no dynres_fps_target any
more (user: a target can't go above that cap, so the setting was useless; removed with its menu item)
```

#### 13.64
`int setInterval = 0, shownInterval = 0;   // Reference 13.64`

```text
present interval we set (vsync_interval, or 30 FPS in cutscenes) and the one the window has right after the game's real
present (14.11). Another tool (user: FPSLocker can change it without us knowing) may set its own in between: then
ForcedInterval is that value and MaxFps (frame limiter, dynamic resolution) follows it instead of vsync_interval
```

#### 13.65
`void AfterPresent(NVNwindow* window) {   // Reference 13.65`

```text
the window's present interval after the real present (14.11), kept in shownInterval (13.64)
```

#### 13.66
`volatile float rtmFrame = 0;   // Reference 13.66`

```text
XCDE: the play position of the running cutscene (game::RtmEvtSequence::playFrameSec hook, 20.117) in 30 fps frames
(seconds at +0xA610 x 30), reset when a SeqCsEvent starts or ends. XC2's event::FrameManager frame (20.70) has no XCDE
global; this is its counterpart.
```

#### 13.67
`eventActive = (csEvent && rtmFrame > 1.0f) || scriptEvent;   // Reference 13.67`

```text
as in XC2 (event frame > 1): a SeqCsEvent counts as a cutscene only once its sequence has played past frame 1, and
not while the title sequence runs (its background / demo events: 13.69), except Event Theater. The title menu must not
count as a cutscene (user, 2026-10-17).
```

#### 13.68
`float CutsceneFrame() { return csEvent ? rtmFrame : -1.0f; }   // Reference 13.68`

```text
the play frame of 13.66 for fsr::EventFrame (16.282): overlay "cutscene N", debug logs.
```

#### 13.69
`volatile bool inTitle = false, inTheater = false;`

```text
XCDE: game::SeqTitle (20.118). The title plays its background event as a SeqCsEvent with a running sequence (frame
413 on the console), so title = between SeqTitle::onEnter and onLeave. Event Theater (opened from the title,
setupEventTheater2) plays real cutscenes: inTheater from there until the title shows again (playEvent / openTitle).
```

#### 13.72
`// Reference 13.72`

```text
Pre-rendered movies (e.g. the first half of the opening) play inside cutscenes (game::RtmEvtMovie / RtmEvtSequence call
fw::MovieManager::open / play / close). Frame generation on a movie only repeats the video frame (user: "that were videos"):
no game motion vectors, so a generated frame is a copy and the cutscene looks like 30 fps anyway while costing ~11 ms.
open() (returns true on success) stores the manager and marks a movie open; close() clears it. MoviePlaying() = open and
the manager's player (+24) exists and fw::MovieManager::isPlaying() (a call through the player's vtable +104).
```

#### 13.73
`// Reference 13.73`

```text
Hooks on fw::MovieManager::open / close (20.130), installed with the cutscene hooks.
```

#### 13.74
`// Reference 13.74`

```text
No frame generation while a movie plays (13.72); the debug log says when a movie starts / stops.
```

#### 13.75
`// Reference 13.75`

```text
Menu cursor repeat at more than 30 FPS (user: holding the d-pad in the pause menu went into the fast cursor much sooner).
game::UIInputSendManager::updateEvents adds the UpdateInfo's [1] to its key-down timers (27 sites, ldr s1,[x20,#4]); the
repeat and the accelerated cursor (game::MenuAccelerateCursorControl, IsTimeRepeat) compare those times. [1] is the
applet's fixed base step (fw::Applet +540 = 1/30; [2] = +544 is the measured step, [3] = +548 the ratio; both 0 while
the game is paused, so they can't be used in the pause menu). In native mode the UI is updated once per present: a
copy of the UpdateInfo with [1] scaled by the measured present step / (1/30) (gameSpeed, 13.62) -> the timers run in
real time at any frame rate; 30 FPS unchanged.
```

#### 13.76
`UiInputUpdate::InstallAtOffset(game::UiInput_UpdateEvents);   // Reference 13.76`

```text
the menu input hook (13.75, 20.134), installed with the other native-mode hooks
```

#### 13.77
`CcStuckCount::InstallAtOffset(game::Cc_StuckCountAdd);   // Reference 13.77`

```text
the move-counter hook (13.78, 20.135), native mode
```

#### 13.78
`// Reference 13.78`

```text
Party followers walked instead of running above 30 FPS (user: 40 runs, 60 walks; frame drops start running).
game::CharacterController::syncFrame counts frames in CC +512 (+1 each frame the character is moving but has not
covered its expected distance; 0 when it has, or stands still). The run check for AI-driven characters
(PcStateUtil::canTransitionRun) requires that counter < 10, and the follower's walk is restarted when it grows, so at
30 FPS it stays 0..5, at ~85 FPS it reached 11..12 every cycle: the follower's speed is reset before it reaches the run
threshold (frame trace x37d: walking speed climbs 0 -> 3.7 in 12 frames, reset; at 30 FPS 0..5 and running). The
counter is in frames written for 30 FPS: count it in 30 FPS frames instead (fractional time per CC, 64 slots; at 30 FPS
and below unchanged).
```

#### 13.79
`if (count == 0) slot->acc = 0.0f;   // Reference 13.79`

```text
the game reset the counter since the last increment: start the fraction from zero
```

#### 13.80
`// Reference 13.80`

```text
Time-of-day ease. ml::DrMan::beginSetup eases the renderer's time of day (+14444) toward the game clock's (+14436, set
every update) by 10% of the gap per rendered frame when the gap is < 0.2 day (else it jumps): a per-frame factor, twice
as fast at 60 FPS. In native mode with a frame shorter than 1/30 the factor becomes 1 - 0.9^(step x 30) (exp by a 6-term
series; step = the present step, 13.62): the same ease per second as at 30 FPS. 30 FPS and below unchanged. (Found while
chasing the shadow sweep of 13.82; the x43d log showed the time of day does not move on that return, so this is not
that sweep, but normal-play eases such as a clock jump in a script event use it.)
```

#### 13.81
`SunTimeEase::InstallAtOffset(game::DrMan_SunTimeEaseMul);   // Reference 13.81`

```text
the time-of-day ease hook (13.80, 20.138), native mode
```

#### 13.82
`// Reference 13.82`

```text
Shadows sweep after a cut (user: chapter 2 "The Youths Set Out", T4 -> T2 -> T4 -> T2: after the last white fade back
to T2 the shadows move for 3-4 s as if the sun were pushed; also in vanilla 30 FPS, worse at 60). The cut's environment
restore (RtmEvtEnv::flush -> setWeatherFrame) starts an environment blend of N frames (DrPixlPostParm +4480). Each
update ml::DrEnvironmentTime::setWeatherNum counts the remaining frames (+28) down by the renderer speed (DrMan +14400,
already the measured speed in native mode, 13.53) and stores the blend rate +24 = min(1, 1 / remaining); the light
callbacks (callback_Calc_Directional / _Ambient) then move the sun direction, color and ambient by rate x the gap per
rendered frame. At 30 FPS that is a linear move that ends after N frames; at 60 the rate is applied twice per 30 FPS
frame while remaining drops only by 0.5, so the light moves much faster at the start (the sun visibly swings right
after the fade). With a step shorter than 1/30 (speed < 1) the rate becomes min(1, speed / remaining): the same linear
move in the same time as at 30 FPS. A rate of 0 (no blend) or 1 (blend done) is left as is. The vanilla blend itself
(longer than the fade) stays.
```

#### 13.83
`EnvLightBlendRate::InstallAtOffset(game::DrEnvTime_BlendRateStore);   // Reference 13.83`

```text
the environment light blend rate hook (13.82, 20.139), native mode
```

#### 13.85
`// Reference 13.85`

```text
Shadows sliding across the ground for ~3 s after a cut (user: chapter 2 "The Youths Set Out", T4 -> T2 -> T4 -> T2, the
last return; also in vanilla 30 FPS; the camera moves, but the shadows settle while it still moves). The shadow light
direction is fixed (the day/night cycle does not move shadows in this game); what moves is the shadow cascade setup in
DrPixlPostParm (+876..+896 ranges, +912..+924 splits; the x47d log: 604 -> 1522 over 187 presents at 60 FPS, while
the shadow cache redraws every tile each frame). Those come from ml::DrEnvColiParameter::calcParams (environment zone
parameters): cur += (target - cur) x rate. ml::DrEnvColiMan::update starts a zone transition when the camera's
environment zone changes (remaining 600 frames, rate 0 at +144/+148; then rate = min(1, speed / remaining) per frame, so
it is already time based, not a frame rate bug). The flashback cut snaps the parameters, the cut back starts the slow
blend, which the white fade does not cover. A zone change within 15 presents of a cut (cutscene start or end, 13.87) now
starts as remaining 0, rate 1 (the game's own instant path): the parameters jump with the cut.
```

#### 13.86
`if (cut) ctx->D[0] = std::bit_cast<double>(0x3F80000000000000ull);   // Reference 13.86`

```text
the stored pair is +144 = remaining frames (low float) and +148 = rate (high float): (0.0, 1.0)
```

#### 13.87
`presentsSinceCut = wasCut != cutscene ? 0u : std::min<uint32_t>(presentsSinceCut + 1, 1000);   // Reference 13.87`

```text
presents since the cutscene state last changed (a cut into or out of a T4 cutscene), for 13.85
```

#### 13.88
`if (game::Ported(game::CsEvent_OnEnter)) EnvZoneBlendStart::InstallAtOffset(game::EnvColi_ZoneBlendStore);   // Reference 13.88`

```text
the zone transition hook (13.85, 20.140); needs the cutscene detection (13.61), any frame rate (vanilla has the slide too)
```

#### 13.89
`// Reference 13.89`

```text
The rest of the 13.85 slide (x48d log: the zone change at the last return did not happen, the ramp stayed, 604 -> 1522
over ~180 presents). The first calcParams call (13.85) takes its rate from DrEnvColiMan +120 = min(1, speed /
remaining), remaining (+124) = the environment weather blend: set to DrPixlPostParm +4480 (the cut's setWeatherFrame
frames) when the zone parameter set (+152) or the weather number (+128 vs +4464) changes, counted down by speed. That
blend is the slide after the last cut. Within 15 presents of a cut (13.87) the frames stored are 0: rate 1, the
parameters jump with the cut.
```

#### 13.90
`if (game::Ported(game::CsEvent_OnEnter)) for (uintptr_t at : game::EnvColi_WeatherBlendStores) EnvWeatherBlendStart::InstallAtOffset(at);   // Reference 13.90`

```text
the weather blend start hooks (13.89, 20.141)
```

#### 13.84
`XDBG(SunDirCalc::InstallAtOffset(0x63EE90); ShadowCacheBuff::InstallAtOffset(0x6B3100); ShadowCacheMdl::InstallAtOffset(0x634870); LightDirUpdate::InstallAtOffset(0x64A8F0);)   // Reference 13.84`

```text
the 46.13 debug hooks (debug builds only)
XCDE debug only
```

#### 13.91
`HOOK_DEFINE_INLINE(EfxStep) {`

```text
See 20.142
```

#### 13.92
`HOOK_DEFINE_INLINE(EventEndMargin) {`

```text
See 20.143
```

#### 13.93
`HOOK_DEFINE_INLINE(EventVariableStep) {`

```text
See 20.144
```

#### 13.94
`HOOK_DEFINE_INLINE(EventMotionSpeed) {`

```text
See 20.144
```

#### 13.95
`if (game::IsXc3) {`

```text
XC3 multiplies the budget by the game's vsync interval afterwards
```

#### 13.96
`if (game::IsXc3) EfxStep::InstallAtOffset(game::Efx_FrameStep);`

```text
See 20.142
```

#### 13.97
`if (game::IsXc3) EventEndMargin::InstallAtOffset(game::Event_EndMargin);`

```text
See 20.143
```

#### 13.98
`if (game::IsXc3) { EventVariableStep::InstallAtOffset(game::Doc_FixedStepTest); EventMotionSpeed::InstallAt...`

```text
See 20.144
```

#### 13.99
`} else if (game::IsXc3) {`

```text
xc3fsr: cutscene byte (title screen included, by design)
```

#### 13.100
`XDBG(if (!game::IsXc3) { DebugPartyTick(); SunTimeTick(); ShadowParmTick(); })`

```text
XCDE layouts
```

## 14. source/program/fps.hpp

#### 14.1
`#include "debug.hpp"`

```text
Frame rate: unlocked frame rate with dynamic game speed (the FPSLocker-Warehouse patch for 3.0.1, as hooks), a dynamic
resolution target for it, cutscenes locked to 30 FPS (event::Manager's playing flag, every kind of cutscene), and the
frame generation mode (all frames / cutscenes only: those run at 30 FPS, frame generation makes them 60).
```

#### 14.2
`void Boot();`

```text
boot (nnMain): the unlocked frame rate hooks (always) and the dynamic resolution budget
```

#### 14.4
`bool FrameGenerationWanted();`

```text
frame generation on and its mode covers this frame (all / cutscenes only)
```

#### 14.5
`void OnPresent(NVNwindow* window);`

```text
before each present: cutscene state, the game's present interval
```

#### 14.6
`float LastDrLoad();`

```text
the game's last dynamic resolution load (%) as its controller sees it (log = 1)
```

#### 14.7
`bool Locked();`

```text
the game runs at 30 FPS this frame
```

#### 14.8
`float MinRealFrameSeconds();`

```text
the shortest time a real frame may take: 1/30 locked (cutscenes, unlock off), 1/60 unlocked
```

#### 14.9
`bool ManagesInterval();`

```text
unlocked: the present interval is set here every frame
```

#### 14.10
`float FrameSeconds();                  // Reference 14.10`

```text
the measured frame step (fps FrameStep) and the dynres frame-rate target (MaxFps: refresh rate / the present interval
in use) for the dynres controller (16.258)
```

#### 14.11
`void AfterPresent(NVNwindow* window);   // Reference 14.11`

```text
read back after every real present (nvnhook 32.32): nvnWindowGetPresentInterval, a plain read (user). Not for frame
generation's own presents (its pacer owns the interval)
```

#### 14.12
`float CutsceneFrame();   // Reference 14.12`

```text
13.68
```

## 15. source/program/frameprobe.hpp

#### 15.1
`#ifdef XC3FSR_DEBUG`

```text
debug build only (source/debug/frameprobe.cpp)
```

#### 15.2
`namespace frameprobe {`

```text
debug_frame_probe = 1 (needs log = 1): CPU timing of the game's frame structure for the 2D-only tick research (game.hpp
"Frame structure"): main thread update / hand-over wait, render thread total, Scn::draw, DrMan apply (CPU 3D prep) and
render (command recording), the draw callbacks' finalRender (the 2D layer) and the layer's apply. Averages every 300
render frames to log.txt; the draw callbacks (count, vtables) once and whenever they change.
```

#### 15.3
`void Install();`

```text
at boot when debug_frame_probe is set
```

## 16. source/program/fsr.cpp

#### 16.1
`#include "fsr.hpp"`

```text
FSR 3.1 upscaler on NVN, recorded into the game's command buffer in place of TMAA's result.
Host side follows FidelityFX SDK 1.1.4 components/fsr3upscaler/ffx_fsr3upscaler.cpp (dispatch order, resources, constants).
```

#### 16.2
`namespace nn::mem {`

```text
SDK (the game imports both): the C heap's free bytes and its largest free block
```

#### 16.4
`bool g_1080p = false;`

```text
XC2 renders the 3D frame at most at 1280x720; the display (the TMAA target's largest size) is 1280x720, or 1920x1080
with output_1080p (boot setting). 1080p: the engine's screen size getters return 1288x728 (Patch1080p), so the buffers
it sizes with them hold the 67% frame of 1920x1080 (1288x728; no whole percent gives 1280x720); FSR takes that whole
frame. With 1280x720 getters a frame over 1280x720 overflowed them, and so did the switch from handheld to docked (p80).
```

#### 16.5
`bool g_1080p = false;`

```text
output_1080p as read at boot
```

#### 16.6
`#ifndef XC3FSR_ARENA_MB`

```text
------------------------------------------------------------------ memory: from the game's heap at boot (boot.cpp)
Taken in nnMain, before the game makes its own pools from the same allocator: as the .bss this used to be, it
comes out of the game's memory, so keep it to what's needed. Measured / computed (block linear, 64 KB aligned): FSR
textures 52 MB at 1280x720 (log: 0x33c0000), plus shaders and data. The upscale textures are made
at the render cap since FSR's output is the game's main-sized color copy (it never upscales): 60 MB at 720p and
1080p (1288x728). 1080p with 120 MB crashed at start (grlib's GLIBTOP allocation failed: the game ran out of
memory); 1080p gives the game's GLIBPXL pool 20 MB more (Patch1080p).
```

#### 16.7
`uint8_t* arena = nullptr;`

```text
BootMemory
```

#### 16.8
`if (!arena) return nullptr;`

```text
not available at boot (logged): FSR off
```

#### 16.9
`enum Res {`

```text
------------------------------------------------------------------ resources
```

#### 16.10
`constexpr int SPD_LEVELS = 6;`

```text
images of SPD mips 0..5
```

#### 16.11
`constexpr int MAX_EXTERNAL = 32;`

```text
game textures we sample
```

#### 16.12
`constexpr int ID_TEX = 0;`

```text
Our texture pool ids (after NVN's reserved ones)
```

#### 16.13
`constexpr int ID_TEX = 0;`

```text
+ Res: sampled
```

#### 16.14
`constexpr int ID_IMG = R_COUNT;`

```text
+ Res: image
```

#### 16.15
`constexpr int ID_SPD_LEVEL = 2 * R_COUNT;`

```text
+ level: SPD mip image
```

#### 16.16
`constexpr int ID_EXTERNAL_IMG = ID_EXTERNAL + MAX_EXTERNAL;`

```text
+ same index: the game texture as an image
```

#### 16.17
`constexpr int SLOTS = 3;`

```text
frames in flight for the UBO ring
```

#### 16.18
`constexpr size_t UBO_STRIDE = 512;`

```text
NvnDims is 368 bytes
```

#### 16.19
`constexpr size_t PROBE_BYTES = XC3FSR_DEBUG_BUILD ? 0x1000 : 0;`

```text
debug: fsrprobe / mvdebug storage
```

#### 16.20
`constexpr int PROF_POINTS = 16, PROF_SLOTS = 4, PROF_LABELS = 32, PROF_PERIOD = 300;`

```text
profiler: per frame up to PROF_POINTS timestamps (NVNcounterData, 16 bytes), PROF_SLOTS frames in flight
```

#### 16.21
`constexpr int PROF_CLEARS = 30, PROF_COPY = 31;`

```text
labels besides the passes (PassId < 30)
```

#### 16.22
`constexpr int GT_POINTS = 8, GT_SLOTS = 4;`

```text
game TMAA timing: per frame up to GT_POINTS timestamps around the game's own TMAA work, GT_SLOTS frames in flight
```

#### 16.23
`constexpr size_t GT_BYTES = XC3FSR_DEBUG_BUILD ? (size_t)GT_POINTS * GT_SLOTS * 16 : 0;`

```text
debug (menu)
```

#### 16.24
`constexpr int TP_POINTS = 16, TP_TEXTURES = 7;`

```text
TMAA output probe: texels of the game's depth and of TMAA's extra outputs (pixel objects 13 / 17) at TP_POINTS places
```

#### 16.25
`constexpr int TP_POINTS = 16, TP_TEXTURES = 7;`

```text
depth, 13, 17, bloom in (6), bloom history, bloom out, color in (5)
```

#### 16.26
`constexpr size_t TP_BYTES = XC3FSR_DEBUG_BUILD ? (size_t)TP_POINTS * TP_TEXTURES * 16 : 0;`

```text
debug
```

#### 16.27
`constexpr int BP_FRAMES = 16, BP_IN = 25, BP_HIST = 9, BP_OUT = 9, BP_COLOR = 27, BP_VEL = 1, BP_DEPTH = 9,...`

```text
bloom probe: per frame the bloom input over 5x5 texels, last frame's output and this frame's output over 3x3,
around one point, for BP_FRAMES consecutive frames
+ TMAA's color: its input (pixel object 5), history (hdr[parity ^ 1]) and output (hdr[parity]) 3x3, the velocity texel
```

#### 16.28
`BP_TEXELS = BP_IN + BP_HIST + BP_OUT + BP_COLOR + BP_VEL + BP_DEPTH + BP_TAIL;`

```text
+ depth 3x3, TMAA's depth out (13) and pixel object 17
```

#### 16.29
`constexpr size_t BP_BYTES = XC3FSR_DEBUG_BUILD ? (size_t)BP_FRAMES * BP_TEXELS * 16 : 0;`

```text
debug
```

#### 16.30
`struct External { const NVNtexture* texture; int width, height, format; int imgWidth, imgHeight, imgFormat;...`

```text
No shader scratch memory: every dispatched shader compiles to SCRATCH_MEM_BYTES_PER_WARP 0 (nsc
tools/shaderDumpInfo.py; loops with a per-thread exit made glslc reserve a CRS stack, spills local memory). A shader
that needs scratch reads 0 from its local memory without a pool (prepare_reactivity lost all history that way once).
```

#### 16.31
`int profCount[PROF_SLOTS] = {}; uint8_t profLabel[PROF_SLOTS][PROF_POINTS] = {}; int profSlot = 0;`

```text
profiler
```

#### 16.32
`bool texturesReady = false, texturesFailed = false;`

```text
textures sized for the game's targets
```

#### 16.33
`bool outputSmall = false;`

```text
R_OUTPUT is 1x1: the target is written in place (an image)
```

#### 16.34
`int slot = 0;`

```text
per frame
```

#### 16.35
`float jitter[2] = {}, prevJitter[2] = {};`

```text
FSR constants kept between frames
```

#### 16.36
`constinit State g_state{};`

```text
namespace scope + constinit: lives in .bss, no constructor, no thread-safe-static guard (pthread / exceptions)
```

#### 16.37
`constexpr size_t CONFIG_MAX_BYTES = 32768;`

```text
config.ini read / rewrite buffer (the shipped file is about 4 KB)
```

#### 16.38
`bool g_inTmaa = false;`

```text
skip_tmaa_draw: armed in TMAA's render() when FSR ran last frame, the draw hook then skips TMAA's one draw
```

#### 16.39
`bool g_inTmaa = false;`

```text
inside TMAA's render(), up to its draw
```

#### 16.40
`struct TmaaUniforms { float param0[4], inSize[4], outSize[4], blm[4]; uint32_t have; };`

```text
TMAA's pixel shader uniforms this frame (U_PS, set before its draw), for tmaa_bloom: gParam[0], gInputSize,
gOutputSize, gBlmParm. Taken by the name the game asked the offset of just before each set (the vertex shader's
block also starts at offset 0); offsets of the pixel block (shd_post.wishp) when the name wasn't asked.
```

#### 16.41
`float g_tmaaBlock[14][4] = {};`

```text
By offset: the game asks all the names first, then sets the values (a name is not tied to the next set). Measured
(2026-10-14): VS block 0: val vec4 @0; PS block 1: gParam[0] array x2 @0, gInputSize @48, gOutputSize @64, gBlmParm @208.
```

#### 16.42
`float g_tmaaBlock[14][4] = {};`

```text
TMAA's whole pixel shader block (tmaa_bloom_raw: c4 of the decompiled shader)
```

#### 16.43
`if (ofs == 0 && !array) return;`

```text
the vertex shader's val (block 0, also offset 0)
```

#### 16.44
`bool g_tmaaBlmSet = false;`

```text
TMAA set gBlmParm in this frame's render()   // TMAA's gBlmParm.x this frame (uniform offset 208, block 1)
```

#### 16.45
`void ParseConfig(char* text) {`

```text
------------------------------------------------------------------ config
```

#### 16.46
`else if (!strcmp(key, "tmaa_bloom_raw")) { const int v = atoi(value); cfg.bloomSource = v == 3 ? 2 : v == 2...`

```text
older key
```

#### 16.47
`else if (!strcmp(key, "fsr_sharpness")) cfg.fsrSharpness = f < -0.25f ? -0.25f : (f > 0.5f ? 0.5f : f);`

```text
older configs went to 2
```

#### 16.48
`bool g_configTooLarge = false;`

```text
config.ini not read (menu: Problem)
```

#### 16.49
`static_assert(std::size(kShaderFiles) == PASS_COUNT, "shaders_manifest.hpp is out of date (tools/gen_shader...`

```text
------------------------------------------------------------------ device objects
```

#### 16.50
`return (total + 0x400 + 0xFFF) & ~(size_t)0xFFF;`

```text
room the GPU may prefetch past the last shader
```

#### 16.51
`constexpr uint32_t PAK_MAGIC = 0x4B505358u, PAK_VERSION = 2, PAK_MAX = 1024;`

```text
XC3FSR_SD_DIR/shaders.pak (tools/pack_shaders.py): all shaders in one file, no names: an index sorted by the
FNV-1a 32 hash of "<name><suffix>", searched by binary search. Header 16 B ('XSPK', version 2, entry count, 0),
then 16 B per entry (hash, offset, size, CRC32). The index is read once (first shader) and kept.
```

#### 16.52
`int pakCount = -2;`

```text
-2 not read yet, -1 no shaders.pak, 0 unusable, else entries
```

#### 16.53
`std::atomic_flag pakLock = ATOMIC_FLAG_INIT;`

```text
FSR and frame generation may load from different threads
```

#### 16.54
`void ReadPakIndex() {`

```text
(lock held)
```

#### 16.55
`int LoadShaderPak(const char* name, const char* suffix, uint8_t* dst, uint32_t bytes, uint32_t crc) {`

```text
1 loaded, 0 failed (logged), -1 no shaders.pak (loose files then)
```

#### 16.56
`const auto it = std::ranges::lower_bound(index, key, {}, &PakEntry::hash);`

```text
the index is sorted by hash
```

#### 16.57
`bool LoadShaderFile(const char* name, const char* suffix, uint8_t* dst, uint32_t bytes, uint32_t crc) {`

```text
shaders.pak by the shader's key (the FNV-1a 32 hash of "<name><suffix>", shaders_manifest.hpp): exactly `bytes` long with
CRC32 `crc` (the files this build was made with). The debug build falls back to the loose files
(debug/fsr_debug_shaders.inc) without shaders.pak; `name` / `suffix` are only for its logs and that.
```

#### 16.58
`size_t controlBytes = 0;`

```text
control sections stay in CPU memory (the arena)
```

#### 16.59
`s->probeOffset = (s->samplerPoolOffset + samplerBytes + 0xFFF) & ~(size_t)0xFFF;`

```text
debug probe (probe, modes 4 / 5)
```

#### 16.60
`int Levels(int w, int h) { int l = 1; while ((w > 1 || h > 1) && l < 16) { w = w > 1 ? w / 2 : 1; h = h > 1...`

```text
------------------------------------------------------------------ textures
```

#### 16.61
`const ResDesc d[R_COUNT] = {`

```text
FFX's formats (ffx_fsr3upscaler_callbacks_glsl.h); accumulation reading back 0 was missing shader scratch memory, not the 8-bit formats
```

#### 16.62
`{NVN_FORMAT_R8, w, h, 1},`

```text
R_ACC1
```

#### 16.63
`{NVN_FORMAT_R8, w, h, 1},`

```text
R_ACC2
```

#### 16.64
`{NVN_FORMAT_R16F, w, h, 1},`

```text
R_LUMA1
```

#### 16.65
`{NVN_FORMAT_R16F, w, h, 1},`

```text
R_LUMA2
```

#### 16.66
`{NVN_FORMAT_R16F, w, h, 1},`

```text
R_FP16X1
```

#### 16.67
`{NVN_FORMAT_R8, w2, h2, 1},`

```text
R_SHADING_CHANGE
```

#### 16.68
`{NVN_FORMAT_R8, upW, upH, 1},`

```text
R_NEW_LOCKS
```

#### 16.69
`{NVN_FORMAT_RGBA16F, upW, upH, 1},`

```text
R_UPSCALED1
```

#### 16.70
`{NVN_FORMAT_RGBA16F, upW, upH, 1},`

```text
R_UPSCALED2
```

#### 16.71
`{NVN_FORMAT_RG16F, w2, h2, Levels(w2, h2)},`

```text
R_SPD_MIPS
```

#### 16.72
`{NVN_FORMAT_R16F, w2, h2, 1},`

```text
R_FARTHEST_MIP1
```

#### 16.73
`{NVN_FORMAT_RGBA8, w, h, 1},`

```text
R_LUMA_HIST1
```

#### 16.74
`{NVN_FORMAT_RGBA8, w, h, 1},`

```text
R_LUMA_HIST2
```

#### 16.75
`{NVN_FORMAT_R32UI, 1, 1, 1},`

```text
R_SPD_ATOMIC
```

#### 16.76
`{NVN_FORMAT_RGBA8, w, h, 1},`

```text
R_DILATED_REACTIVE
```

#### 16.77
`{NVN_FORMAT_R8, 1, 1, 1},`

```text
R_DEFAULT_REACTIVITY
```

#### 16.78
`{NVN_FORMAT_RG32F, 1, 1, 1},`

```text
R_DEFAULT_EXPOSURE
```

#### 16.79
`{NVN_FORMAT_RGBA32F, 1, 1, 1},`

```text
R_FRAME_INFO
```

#### 16.80
`{NVN_FORMAT_RG16F, w, h, 1},`

```text
R_DILATED_MV
```

#### 16.81
`{NVN_FORMAT_R32F, w, h, 1},`

```text
R_DILATED_DEPTH
```

#### 16.82
`{NVN_FORMAT_R32UI, w, h, 1},`

```text
R_RECON_DEPTH
```

#### 16.83
`{outputFormat, outputSmall ? 1 : upW, outputSmall ? 1 : upH, 1},`

```text
R_OUTPUT
```

#### 16.84
`{outputFormat, outputSmall ? 1 : upW, outputSmall ? 1 : upH, 1},`

```text
only for a target that isn't an image
```

#### 16.85
`int ExternalId(const NVNtexture* t) {`

```text
Pool id of a game texture (registered the first time it's seen, again if it changed)
Game textures get a slot in our texture pool. The game remakes its buffers (DrPixlMan::resetColorBuff, e.g.
when dynamic resolution reaches or leaves full size): a texture object can then get new storage at the same
address, or new objects appear. So a slot is registered again when the texture's GPU address, size or format
changes, and when the table is full the slot unused for the longest (not in the last 2 frames) is reused.
```

#### 16.86
`e.imgWidth = -1;`

```text
the image descriptor too, when it is used
```

#### 16.87
`struct TmaaHist { NVNtexture tex[2], vel[2]; NVNmemoryPool pool; bool ready = false, failed = false, valid ...`

```text
------------------------------------------------------------------ tmaa_bloom_raw = 1: TMAA's own history
TMAA's resolved color (RT0) as the decompiled shader computes it is kept as TMAA keeps it: in the game's hdr[0/1].
With the draw skipped FSR writes the color copy; xc3fsr copies it into hdr[parity] after its passes (motion blur
reads that: d50w watch, the only game reader of hdr[]). So each frame the pass reads last frame's blend from
hdr[parity] (before that copy) and writes this frame's into hdr[parity ^ 1] (no reader). No memory of our own.
Velocity length (RT3, R16F as the game's) gets a pair of our own at the largest render size (3.7 MB at 1080p).
If hdr[] can't be written as images: an own color pair too (7.5 MB more), memory allowing; else (2) FSR's output.
```

#### 16.88
`const int first = ownColor ? 0 : 2;`

```text
0, 1: color; 2, 3: velocity length
```

#### 16.89
`struct Frame {`

```text
------------------------------------------------------------------ recording
```

#### 16.90
`int rcasInputId;`

```text
RCAS test: the game's target; FSR: -1 (the upscaled color)
```

#### 16.91
`int outputId = -1;`

```text
image the last pass writes: the game's target, or -1 (R_OUTPUT, then copied)
```

#### 16.92
`int xc2[4] = {-1, -1, -1, -1};`

```text
prepare_inputs_tmaa: bloom in, bloom prev (textures), depth out, bloom out (images)
```

#### 16.93
`int bloom[3] = {-1, -1, -1};`

```text
tmaa_bloom: FSR's output, hdr[parity ^ 1], the responsive AA mask (textures)
```

#### 16.94
`int histPrev = -1, histOutImg = -1;`

```text
tmaa_bloom_raw 1: own TMAA history (texture, image)   // tmaa_bloom_raw: TMAA's velocity length (texture; image when it is written)
```

#### 16.95
`int ResolveName(const char* n, const Frame& f, bool image, int* sampler) {`

```text
Texture pool id a shader name refers to this frame (-1: unknown). image: the name is an image binding.
```

#### 16.96
`const int accSrv = odd ? R_ACC2 : R_ACC1, accUav = odd ? R_ACC1 : R_ACC2;`

```text
ping-pong resources (ffx_fsr3upscaler.cpp fsr3upscalerDispatch)
```

#### 16.97
`if (!strcmp(n, "rw_hist_out")) return f.histOutImg >= 0 ? f.histOutImg : f.xc2[3];`

```text
unused unless written
```

#### 16.98
`if (!strcmp(n, "tFsrColor")) return f.bloom[0];`

```text
tmaa_bloom_fsr: this frame's FSR output
```

#### 16.99
`if (!strcmp(n, "rw_vel_len_out")) return f.velLenImg >= 0 ? f.velLenImg : f.xc2[3];`

```text
unused unless written
```

#### 16.100
`void Stamp(NVNcommandBuffer* cmd, int label);`

```text
profiler, below
```

#### 16.101
`bool Dispatch(PassId p, const Frame& f, const Ubos& u, int gx, int gy, bool barrier = true) {`

```text
barrier false: the next pass doesn't read what this one writes (it runs alongside)
```

#### 16.102
`void ClearUint(NVNcommandBuffer* cmd, int r, uint32_t value, int w = 0, int h = 0) {`

```text
w / h: the region to clear (0: the whole texture)
```

#### 16.103
`void SpdSetup(uint32_t groups[2], uint32_t offset[2], uint32_t numAndMips[2], int w, int h) {`

```text
ffx_spd.h ffxSpdSetup with mips = -1
```

#### 16.104
`void NativeUpsampleConstants(const float jitter[2], float offSq[12], float boxW[12], float lanczosW[12]) {`

```text
xc3fsr native constants (accumulate built with XC3FSR_ACC_NATIVE_CONST): render size == upscale size, so all pixels'
upsample sample offsets are -jitter (+-1): squared offsets of the 9 samples in the paired code's order and their box
weights exp(-2.3 * d^2)
```

#### 16.105
`for (int i = 0; i < 12; i++) {`

```text
Lanczos weights (PairedLanczos2ApproxSq; the kernel bias is 1 at native resolution): XC3FSR_ACC_NATIVE_LANCZOS
```

#### 16.106
`constexpr float MV_SCALE_X = 1.0f, MV_SCALE_Y = -1.0f;`

```text
XC2's velocity (pixel object 3, RGB10A2): rg = sqrt(|v|), alpha bit 0 / 1 = sign of x / y, UV units,
FFX convention (previous - current) except y, which is flipped (checked in mode 5)
```

#### 16.107
`constexpr float JITTER_SCALE_X = -0.5f, JITTER_SCALE_Y = 0.5f;`

```text
camera jitter (view + 0xAC0, UV) * render size * JITTER_SCALE = FSR jitter in render pixels: the image moves by half the
stored jitter, measured with the probe's whole-frame shift estimate
```

#### 16.108
`constexpr float FOV_Y_FALLBACK = 40.0f * 3.14159265f / 180.0f;`

```text
no view: XC2's usual vertical FOV
```

#### 16.109
`void Stamp(NVNcommandBuffer* cmd, int label) {`

```text
------------------------------------------------------------------ profiler
GPU timestamp after everything before it finished (we barrier after each pass)
always on (a timestamp per pass, negligible): the menu shows the times; profile = 1 also logs them
```

#### 16.110
`template<typename C> void UniformConstants(const C& c, int mip1W, int mip1H, float u[24]) {`

```text
xc3fsr (accumulate built with XC3FSR_UNIFORM_CONST): per-frame values the shader computed per pixel (cbNvnDims fU0..fU5)
```

#### 16.111
`void ProfileBegin() {`

```text
Start of a profiled frame: collect the slot written PROF_SLOTS frames ago, then reuse it
```

#### 16.112
`const bool quick = menu::Visible();`

```text
menu open: a fresh snapshot every second, not logged
```

#### 16.113
`const double f = 1000.0 * s->profFrames;`

```text
ns -> us per frame
```

#### 16.114
`bool BeginFrame(NVNcommandBuffer* cmd) {`

```text
------------------------------------------------------------------ one frame
```

#### 16.115
`void CopyOut(NVNcommandBuffer* cmd, const NVNtexture* target, int w, int h) {`

```text
Our output (renderW x renderH) into the game's target
```

#### 16.116
`bool SetupTmaaAux(game::TMAA* self, Frame& f, float k[12], int renderW, int renderH) {`

```text
NOT PART OF FSR. skip_tmaa_draw: TMAA's draw was skipped, so prepare_inputs_tmaa writes its depth output (pixel
object 13, read by the game's sharpening as gTDep) and its bloom output (the bloom input filtered over time).
Sets the textures and the values of gpu/xc2fsr/xc2fsr_tmaa_aux.h; false: those textures aren't usable (FillSkippedBloom then)
```

#### 16.117
`for (const NVNtexture* t : {depthOut, bloomIn, bloomOut})`

```text
prepare_inputs covers the render size
```

#### 16.118
`k[2] = cfg.skipBloomWeight;`

```text
rise weight
```

#### 16.119
`k[3] = cfg.skipBloomFall;`

```text
fall weight
```

#### 16.120
`k[8] = cfg.bloomSource == 0 ? 0.0f : cfg.skipBloomGain; k[9] = k[10] = k[11] = 0.0f;`

```text
bloom off: gain 0 = bloom 0
```

#### 16.121
`const NVNtexture* reactive = nullptr;`

```text
TMAA's responsive mask as reactive mask caused ghosting: FSR's default (0)
```

#### 16.122
`Stamp(cmd, PROF_CLEARS);`

```text
start
```

#### 16.123
`if (nvn.TextureGetFlags(target) & NVN_TEXTURE_FLAGS_IMAGE) f.outputId = ExternalImageId(target);`

```text
the target has the output format (checked by the caller) and the game made it with the image flag
```

#### 16.124
`const void* view = game::View(self);`

```text
---- constants (fsr3upscalerDispatch)
```

#### 16.125
`jx = j[0] * (float)renderW * JITTER_SCALE_X; jy = j[1] * (float)renderH * JITTER_SCALE_Y;`

```text
the game's jitter is in UV units (Halton(2,3) - 0.5 divided by the render size: frame 2 -0.000174 * 1440 = -0.25),
FSR wants render pixels
xc3fsr: gJitter = UV offset (the projection at +384 has 2 x gJitter in [8]/[9], OpenGL clip space, y up) -> FSR pixels (y down)
```

#### 16.126
`s->upscaleSize[0] = upW; s->upscaleSize[1] = upH;`

```text
final size (= render size unless output_1080p)
```

#### 16.127
`if (cfg.logEvery > 0 && s->sizeChanges <= 200)`

```text
log_every 0: silent
```

#### 16.128
`c.fTanHalfFOV = tanf(fovY * 0.5f);`

```text
ffx_fsr3upscaler.cpp: vertical
```

#### 16.129
`{`

```text
setupDeviceDepthToViewSpaceDepthParams (not infinite)
```

#### 16.130
`const int phases = (int)(8.0f * powf((float)s->upscaleSize[0] / (float)renderW, 2.0f));`

```text
XC2's velocity has no jitter: fMotionVectorJitterCancellation stays 0
```

#### 16.131
`c.fShadingChangeScale = cfg.shadingChange ? 1.0f : 0.0f;`

```text
FSR's default scale; 0 with the detection off
```

#### 16.132
`dims.depthDims[0] = nvn.TextureGetWidth(depth); dims.depthDims[1] = nvn.TextureGetHeight(depth);`

```text
prepare_inputs' textureGather
```

#### 16.133
`const bool tmaaAux = g_drawSkippedNow && SetupTmaaAux(self, f, dims.xc2Tmaa, renderW, renderH);`

```text
NOT PART OF FSR: skip_tmaa_draw outputs written by prepare_inputs_tmaa
```

#### 16.134
`const bool rawPlanned = tmaaAux && cfg.bloomSource && g_tmaaU.have == TU_ALL &&`

```text
tmaa_bloom_raw will run (same checks as its dispatch below): prepare_inputs writes the depth output only (its
bloom would be overwritten); the bloom counts as done once that pass has run
```

#### 16.135
`const float stops = cfg.fsrSharpness < -0.25f ? -0.25f : (cfg.fsrSharpness > 0.5f ? 0.5f : cfg.fsrSharpness);`

```text
FsrRcasCon(stops): 0 = AMD's strongest (default), up to 0.5 weaker. Below 0 (down to -0.25) is extra: RCAS limits its negative lobe to
-0.1875 before scaling by con, and divides by 1 + 4 * lobe, so con must stay well below 1.33
```

#### 16.136
`const float stops = cfg.fsrSharpness < -0.25f ? -0.25f : (cfg.fsrSharpness > 0.5f ? 0.5f : cfg.fsrSharpness);`

```text
range -0.25 .. 0.5
```

#### 16.137
`if (reset) {`

```text
---- clears
```

#### 16.138
`if (reset) {`

```text
ffx_fsr3upscaler.cpp: accumulation, scene luminance (SPD mips) and frame info only on reset
```

#### 16.139
`ClearUint(cmd, R_RECON_DEPTH, AsUint(1.0f), renderW, renderH);`

```text
D24, not inverted: far = 1. Only the render size: prepare_inputs writes and prepare_reactivity reads no further
```

#### 16.140
`const int srcX = (renderW + 7) / 8, srcY = (renderH + 7) / 8;`

```text
---- passes
```

#### 16.141
`#ifndef XC3FSR_MERGED_LI`

```text
native resolution (render == upscale): accumulate computes the luma instability of its own pixel itself
(same math, accumulate_li*), so the luma_instability pass doesn't run
```

#### 16.142
`const bool mergedLi = XC3FSR_MERGED_LI && renderW == upW && renderH == upH;`

```text
the native accumulate also assumes an unsigned color format (XC3FSR_INPUT_UNSIGNED: no clamp to 0)
```

#### 16.143
`const bool shadingChange = cfg.shadingChange != 0;`

```text
The two pyramids are independent: shading_change_pyramid writes SPD mips 0..2 and no longer uses the global
atomic, luma_pyramid writes mip 5, farthest depth mip 1 and frame info (first read by accumulate). No barrier
between them, so they overlap.
shading_change = 0: fShadingChangeScale 0, FSR multiplies the shading change by it where it's read (prepare_reactivity),
so the two passes that make it change nothing and are skipped (the texture is cleared once, so 0 * texel can't be NaN)
```

#### 16.144
`bool ok = Dispatch(rawPlanned ? PASS_PREPARE_INPUTS_TMAA_DEPTH : tmaaAux ? PASS_PREPARE_INPUTS_TMAA : PASS_...`

```text
NOT PART OF FSR: TMAA's draw skipped this frame -> prepare_inputs also writes Xenoblade 2's TMAA outputs
(depth for its sharpening, bloom; gpu/xc2fsr/xc2fsr_tmaa_aux.h)
```

#### 16.145
`if (ok) g_fgInputs = FgInputs{true, &s->tex[R_DILATED_DEPTH], &s->tex[R_DILATED_MV], &s->tex[R_RECON_DEPTH]...`

```text
frame generation (fg.cpp) interpolates with this frame's dilated depth / motion and camera (FSR 3.1's FI inputs)
```

#### 16.146
`XDBG(if (ok) ok = ProbeFsr(f, u, view, reset, c, renderW, renderH);)`

```text
probe = 1 (debug build)
```

#### 16.147
`if (ok && tmaaAux && g_tmaaU.have != TU_ALL && !g_tmaaMissLogged) {`

```text
NOT PART OF FSR: TMAA's bloom output as its shader computes it, from FSR's output (TMAA's resolved color); its
uniforms were set by the game before the skipped draw (without them: prepare_inputs_tmaa's measured filter stays)
```

#### 16.148
`struct { float c4[14][4]; float uv[4]; int32_t size[4]; float histScale[4]; } b{};`

```text
the game's TMAA shader as decompiled (shaders/tmaa_bloom_raw.comp): its own resolved color, its bloom
```

#### 16.149
`const bool gameColor = hCur && hOut && hCur != hOut && target != hCur && target != hOut && (nvn.TextureGetF...`

```text
TMAA's own textures usable: images, its format, the input's size at least, both alike
(and FSR's output elsewhere: the color copy; written to hdr[parity] by FSR itself it'd be read as the blend)
```

#### 16.150
`{`

```text
bloom source changed (menu): TMAA's own history starts over
```

#### 16.151
`bool ownHistory = false;`

```text
original: TMAA's own history this frame (else, e.g. no memory for it: fast)
```

#### 16.152
`const bool useGame = gameColor;`

```text
(own color pair only when made because hdr[] couldn't be used)
```

#### 16.153
`const bool reset = s->firstExecution || (self->flags & 1) || cw != g_hist.lastW || ch != g_hist.lastH ||`

```text
reset (one frame from this frame's input): first run, TMAA's reset flag, a new size (dynamic
resolution: the game remade its buffers), or last frame's blend not where it's read now
```

#### 16.154
`if (g_hist.valid) {`

```text
last frame's blend and velocity length
```

#### 16.155
`} else {`

```text
reset: the history is this frame's input color; velocity length: the game's texture
```

#### 16.156
`{`

```text
the tile variant assumes gInputSize = the color / bloom textures' size: log every change
```

#### 16.157
`const bool fsrBlend = !ownHistory;`

```text
fast (tmaa_bloom_fsr): FSR's output as TMAA's blended color
```

#### 16.158
`const NVNtexture* prev = game::TextureOf(self->hdr[par ^ 1]);`

```text
last frame's color = last FSR output (copied into hdr[parity] each frame; nothing else writes hdr[] here)
```

#### 16.159
`const int ow = f.outputId >= 0 ? nvn.TextureGetWidth(target) : s->desc[R_OUTPUT].width;`

```text
FSR output uv of the input pixel's centre: (p + 0.5) / render size x upscale size / output texture size
```

#### 16.160
`if (f.outputId >= 0)`

```text
written in place: the game's next draws read it
```

#### 16.161
`void PollButtons() {}`

```text
modes are changed in the menu (ZL + Down)
```

#### 16.162
`bool g_cropHandheld = false;`

```text
output_1080p: display at 1920x1080; the 3D frame (main size) stays at most 1280x720 and FSR upscales it to the final size.
Handheld crop: the Switch's screen is 1280x720, so in handheld the game's base size
(its display size, read every frame by beginSetup: main / final start from it) becomes 1280x720 and the window shows
only that part of its 1920x1080 textures (nvnWindowSetCrop, never used by the game itself: it always runs at 720p).
```

#### 16.163
`bool g_cropHandheld = false;`

```text
base is 1280x720 this frame
```

#### 16.164
`int g_cropY = 0;`

```text
first texture row the window shows (the menu is drawn inside it)
```

#### 16.165
`void CapMain(game::ViewSizes* v, bool final) {`

```text
The 3D frame (main) at most MAX_RENDER: the game's buffers are laid out with the screen size getters (1288x728 with
output_1080p; DrPixlMan main + 0x7919FC places them at fixed offsets) but made at main's size. final follows main.
```

#### 16.166
`HOOK_DEFINE_INLINE(DrManSizesInit) {`

```text
At DrMan's initialization main was the display size: 1920x1080 docked with output_1080p. The buffers the pixel objects
made from it then (and kept: GLIB keeps every size it was asked for) were larger than their places in the 1288x728
layout and overlapped the next ones, e.g. two 960x540 RGBA8 buffers over the 1024x1024 shadow map: GPU MMU fault in
the shadow pass (docked 1080p, foliage; p171/p172 logs). Capped here, before anything is made from it.
```

#### 16.167
`{`

```text
base size for this frame (set before Orig: beginSetup derives main / final from it)
```

#### 16.168
`const bool want = cfg.handheldCrop && game::Field<int>(drMan, game::DrMan_Docked) == 0;`

```text
The base changes only once every frame begun with the old one is done (threads and GPU): changed at
once, a frame in flight mixed the two sizes (corruption / GPU fault on docking, also in mode 2). Until
then the old base and window crop stay.
```

#### 16.169
`if (v0 && v0->baseW > 0 && (crop || g_cropHandheld)) {`

```text
the base is only touched while the crop is (or was) on
```

#### 16.170
`CapMain(v, false);`

```text
every mode: the buffers are laid out at the screen size whatever draws the frame (mode 2 hung docked at 1080p too)
```

#### 16.171
`}`

```text
final stays the game's (= main; it scales to the display at the end). Setting it to the base size (1920x1080
docked) ran the passes after TMAA at that size in buffers the game makes at the screen size (DrPixlMan,
main + 0x7919FC: 1288x728): corruption, then the GPU fault that killed docked 1080p (foliage, docking).
FSR's output is the main-sized color copy, so it never used the larger final size.
```

#### 16.172
`namespace { bool g_cropped = false; }`

```text
the window shows 1280x720 of its texture (OnPresentWindow)
```

#### 16.173
`XDBG(DebugSharpCount();)`

```text
presents without the game's sharpening pass, logged
```

#### 16.174
`if (!g_1080p) return;`

```text
720p: no crop
```

#### 16.175
`static int applied = -1;`

```text
crop state set on the window: -1 none yet, 0 full, 1 1280x720
```

#### 16.176
`const bool lowerLeft = nvn.DeviceGetWindowOriginMode(nvnhook::Device()) == NVN_WINDOW_ORIGIN_MODE_LOWER_LEFT;`

```text
which 720 rows of the texture hold the 1280x720 frame: with the lower-left origin (texel row 0 at the bottom) its
last ones (tested on the console, p74)
```

#### 16.177
`put(game::Display_Width, 0x5280F015);`

```text
mov w21, #1920
```

#### 16.178
`put(game::Display_Height, 0x52808716);`

```text
mov w22, #1080
```

#### 16.179
`const int skip = cfg.debug1080p;`

```text
debug_1080p (test, config.ini only): bits leave single 1080p patches out to find the one behind the docked foliage
GPU hang (shadow pass, mode 2 too, not at 720p; fixed in p173): 1 unused, 2 render buffer layout at the 3D cap, 4 default viewport,
8 the DrMan::beginSetup hook (dynres percent rules, handheld crop, main size cap), 16 the ptlib projection constants
```

#### 16.180
`put(game::Viewport_Width, 0x52A89E08);`

```text
1080p: the default viewport size floats (context + 9808 / 9812) written right after the game stores its 1280x720
```

#### 16.182
`put(game::ViLayer_Size, 0xD2C08708);`

```text
the vi layer size {1920, 1080} (three instructions, see game.hpp)
```

#### 16.183
`put(game::ViLayer_SizeLow, 0xF280F008);`

```text
store as x8 instead of d0
```

#### 16.184
`put(game::Screen_Width, 0x5280F000);`

```text
test: the screen size getters return the display size, so buffers made with them also hold passes drawn at the
display (final) size; the 3D frame stays capped at MAX_RENDER
```

#### 16.185
`put(game::Screen_Width, 0x5280F000);`

```text
mov w0, #1920
```

#### 16.186
`put(game::Screen_Height, 0x52808700);`

```text
mov w0, #1080
```

#### 16.187
`if (skip & 1) {`

```text
The engine's root (screen) size stays 1280x720: the UI, events, cameras and views lay out with it (returning the
3D cap 1288x728 there broke the pause menu's Skip Travel background: black). Only the render buffer layout
(DrPixlMemMan::setupMemBuff) takes the 3D cap, so its buffers hold the largest 3D frame.
```

#### 16.188
`if (skip & 1) {`

```text
test: the layout at the display size (room for the display-sized post buffers)
```

#### 16.189
`put(game::PixlMem_RootWidthCall, 0x5280F000);`

```text
mov w0, #1920
```

#### 16.190
`put(game::PixlMem_RootHeightCall, 0x52808700);`

```text
mov w0, #1080
```

#### 16.191
`put(game::PixlMem_RootWidthCall, 0x5280A100);`

```text
mov w0, #1288 (was bl DevGraph::getRootWidth)
```

#### 16.192
`put(game::PixlMem_RootHeightCall, 0x52805B00);`

```text
mov w0, #728 (was bl DevGraph::getRootHeight)
```

#### 16.204
`if (!(skip & 8)) DrManBeginSetup::InstallAtOffset(game::DrMan_BeginSetup);`

```text
(GLIBPXL +20 MB until p173: added for the docked 1080p GPU hang, whose cause was the init main size: not needed)
```

#### 16.205
`float gameDrInput = 0;`

```text
Dynamic resolution: after the game's controller picked its level (0 = largest .. 5 = smallest), the scale for
that level comes from our height range instead of the game's (same 6 steps); dynres 0: always 720p.
the value the game's controller compares with its target (s0 right after `bl 0x6a39f4` in DrCalcGpuCost::update), log = 1
```

#### 16.206
`const bool cut = fps::Cutscene();`

```text
cutscenes: their own on / off and ranges
```

#### 16.207
`XDBG(if (cfg.drToggle > 0) {`

```text
dynamic resolution flips off / on every dr_toggle calls (as the menu switch)
```

#### 16.208
`XDBG(if (cfg.log) {`

```text
the game controller's level changes: load (95 = its target, [+4]) and its counter [+56]
```

#### 16.209
`constexpr int DYNRES_SETTLE = 4, DYNRES_EARLY_N = 4;`

```text
Own level controller (the game's level is only the start). The game's steps a level per update while its load is
over target; with the sizes applied one level per DYNRES_HOLD updates (every new size makes the game create its
3D buffers again; the game's controller dropped through all 6 levels in 18 frames after docking, p91) its load
stayed high meanwhile and it wound down to the lowest level, then jumped back 2 levels at once at 64% load (user:
the main menu constantly changing resolution: 912 -> 680 -> 912 ..., log: game level 1 -> 5 in 4 updates).
Here: the load averaged over each hold (the first DYNRES_SETTLE updates after a change left out), one level down
when over the game's target, one up only when that level's predicted load stays DYNRES_UP_MARGIN under it: the
load scaled by the pixel count, and what was measured at that level in the last DYNRES_MEMORY updates. The game's
level field gets the applied level (its controller follows what is drawn).
p342 (user: slow to adjust in 30 FPS cutscenes, FG off: 30 updates = 1 s per level, 5 s over the range): the hold is
0.5 s of time (not updates), settle 4 updates, and a step down goes straight to the level whose predicted load
(load x h^2 / h_now^2) is under the target (several levels at once) instead of one level
```

#### 16.210
`if (appliedDocked != (int)docked || applied < 0) { applied = level; held = 0; loadSum = 0; loadN = 0; appli...`

```text
mode change: start where the game is
```

#### 16.211
`auto gameSize = [](int base, int pct) { int n = (int)((float)base * ((float)pct * 0.01f)); return n + ((-n)...`

```text
The game's size for a scale (ml::DrPixlPostParm::isReductionBuffer, main + 0x7A1508; with the dynamic scale on it
uses this scale as is, no handheld factor): percent = trunc(scale * 100), size = round up to 8 of
trunc(base * percent * 0.01). The smallest percent whose height reaches h (as the game's own steps: 540 lines
at base 720 is 75% = 544 lines), unless that is over the 3D size cap: then the largest percent within it, so the
game's buffers and the frame have the same size. At base 1920x1080 (output_1080p) no percent gives 1280x720: 67%
is 1288x728, which the cap then shrank inside 1288x728 buffers (lines at the right / bottom), 66% is 1272x712.
```

#### 16.212
`auto fits = [&](int p) { return gameSize(v->baseH, p) <= MAX_RENDER_H && gameSize(v->baseW, p) <= MAX_RENDE...`

```text
Never over the screen size (MAX_RENDER, any mode): some of the game's buffers are made with it, and a larger frame
is written past their end: corruption at the right / bottom, then a GPU fault that kills the game (p76; also in
mode 2). output_1080p: the screen size is 1288x728, so 67% of 1920x1080 fits.
```

#### 16.213
`const float scale = percent >= 100 ? 1.0f : ((float)percent + 0.5f) / 100.0f;`

```text
+ half a percent: truncated back to percent; never above 1.0
```

#### 16.214
`if (g_1080p) cost[game::GpuCost_Enabled] = 1;`

```text
1080p: the scale above must always be used: with the dynamic scale off the game takes its fixed scale (1920x1080
here), which the 3D size cap would shrink inside full-size buffers
```

#### 16.215
`HOOK_DEFINE_TRAMPOLINE(TmaaRender) {`

```text
game TMAA timing: ml::DrPixlPostObjTMAA::render() (TMAA's draw, FSR's hook, usually the sharpening) and
renderSharpnessImpl(type) (also called from elsewhere when the frame continues from the color copy)
```

#### 16.216
`XDBG(DebugVec4(ofs, v);)`

```text
uniform logs, the sharpening / motion blur uniforms
```

#### 16.217
`HOOK_DEFINE_TRAMPOLINE(DrawIndexed) {`

```text
skip_tmaa_draw: the first draw inside TMAA's render() is TMAA's (FSR's hook disarms it right after)
```

#### 16.218
`HOOK_DEFINE_TRAMPOLINE(MotionBlurRender) {`

```text
ml::DrPixlPostObjMotionBlur2::render: the game's motion blur (velocity, tiles, blur, composite into the scene color).
motion_blur = 0 (menu "Motion blur"): not drawn, the scene color stays unblurred.
```

#### 16.219
`HOOK_DEFINE_TRAMPOLINE(TmaaSharpness) {`

```text
ml::DrPixlPostMan::beginUpdate: decides each frame which post effects run (flags at +0xF8). Effects can only
be removed here: turning one on that the game didn't prepare could use buffers it never made.
ml::DrPixlPostParm::getTMAASharpness(index): the game's sharpening after TMAA (runs after FSR too)
```

#### 16.220
`HOOK_DEFINE_INLINE(JitterOn) {`

```text
Mode 0: no camera jitter (the game's TMAA-off path in the view setup; TMAA itself still runs)
```

#### 16.221
`OnTmaaDrawn(reinterpret_cast<game::TMAA*>(ctx->X[19]), *reinterpret_cast<const uint8_t*>(ctx->X[26] + game:...`

```text
x26 = TMAA parameters; byte +365 (ENABLE_COL_COPY_OUT): the frame continues from the color copy MRT (pixel object 15)
via changeHDRBuff, otherwise the sharpening pass reads hdr[parity]
```

#### 16.222
`GpuCostInput::InstallAtOffset(game::DrCalcGpuCost_Update + 0x18);`

```text
(cfg not read yet: always)
```

#### 16.223
`XDBG(InstallDebugHooks();)`

```text
uniform logs, menu Debug page, failed allocations, ...
```

#### 16.224
`void CopyInputOut(game::TMAA* self, bool colorCopyOut, bool log) {`

```text
Mode 0: TMAA's input over TMAA's result (TMAA still runs: its draw is before our hook), with no jitter (JitterOn)
```

#### 16.225
`void FillSkippedBloom(game::TMAA* self) {`

```text
skip_tmaa_draw: TMAA's bloom output (bloom[parity], read by the bloom pass) gets the game's bloom input instead.
TMAA reads its inputs over the render region (main size) and writes its outputs over the output region (final size),
so the copy maps the same part of each texture (scaled, linear filter): copying whole textures left an old picture
in the part of the output TMAA writes but the input didn't cover.
```

#### 16.226
`float EventFrame() {`

```text
the event's timeline frame (event::FrameManager), -1 without an event
```

#### 16.227
`XDBG(DebugOnTmaaDrawn();)`

```text
debug_cut_log_frame / debug_probe_frame
```

#### 16.228
`g_skipArmed = false;`

```text
the sharpening's draw (and anything after) always runs
```

#### 16.229
`XDBG(DebugTmaaProbes(self, drawSkipped);)`

```text
TMAA / bloom probes
```

#### 16.230
`if (!g_fsrRanLastFrame) CopyInputOut(self, colorCopyOut, false);`

```text
TMAA didn't draw: its outputs come from FSR (or, if FSR didn't run this frame, the input color)
```

#### 16.231
`if (!g_auxDone) FillSkippedBloom(self);`

```text
TMAA's second output is its temporal filter of the game's bloom input (gTCurBloom, pixel object 6, with gTPrevBloom
= bloom[parity ^ 1]): without the draw the bloom pass gets that input unfiltered
```

#### 16.232
`if (!g_auxDone) FillSkippedBloom(self);`

```text
prepare_inputs_tmaa didn't run (FSR didn't): at least this frame's bloom input
```

#### 16.233
`if (colorCopyOut) {`

```text
TMAA also writes hdr[parity] (its history, read after it too): the frame's color goes there as well
```

#### 16.234
`XDBG(DebugTmaaBodyBegin(self, colorCopyOut);)`

```text
hdr watch, the first frame's diagnostics setup
```

#### 16.235
`XDBG(DebugTmaaFrame();)`

```text
memory over time, the draw census report
```

#### 16.236
`if (!s->deviceReady) {`

```text
every mode: the game TMAA timing needs our data memory too
```

#### 16.237
`const NVNtexture* target = colorCopyOut ? game::TextureOf(game::GetPixlObj(game::PixlMan(self), game::PIXL_...`

```text
the texture the rest of the frame reads: TMAA's color copy MRT, or hdr[parity] (also TMAA's next history)
```

#### 16.238
`const int texW = nvn.TextureGetWidth(target), texH = nvn.TextureGetHeight(target);`

```text
Sizes the game picked for this frame (DrMan::beginSetup): 3D at main size, post-processing at final size
```

#### 16.239
`if (renderW > MAX_RENDER_W || renderH > MAX_RENDER_H) {`

```text
Dynamic resolution changes every size from frame to frame (the game's textures too), so our resources are made
once for the largest sizes possible and each frame uses its own sizes inside them.
```

#### 16.240
`if (cfg.mode == MODE_FSR) { XDBG(g_diag.state = "skipped: render size above the cap";) return; }`

```text
output_1080p: cap not applied yet this frame
```

#### 16.241
`if (upW > MAX_RENDER_W || upH > MAX_RENDER_H || texW > DISPLAY_W || texH > DISPLAY_H) {`

```text
upscale textures: render cap
xc3fsr: upscale up to the display
```

#### 16.242
`if (!BuildTextures(MAX_RENDER_W, MAX_RENDER_H, MAX_RENDER_W, MAX_RENDER_H, nvn.TextureGetFormat(target), (n...`

```text
upscale size = render cap: the output is the main-sized color copy (upW <= its size <= the cap)
```

#### 16.243
`{`

```text
the game can switch its buffers when the size changes (no reduction at full size): log every change
```

#### 16.244
`if (!(flags & NVN_TEXTURE_FLAGS_IMAGE) && (format != s->outputFormat || s->outputSmall)) { s->firstExecutio...`

```text
written in place when the target is an image (any format); otherwise via R_OUTPUT, made in the first format
```

#### 16.245
`if (!(flags & NVN_TEXTURE_FLAGS_IMAGE) && (format != s->outputFormat || s->outputSmall)) { s->firstExecutio...`

```text
this frame: TMAA
```

#### 16.246
`const char* const kModeNames[MODE_COUNT] = {"no AA", "TMAA", "TMAA + sharpening", "FSR 3.1" XDBG(, "debug: ...`

```text
------------------------------------------------------------------ in-game menu access
```

#### 16.247
`g_profile.valid = false;`

```text
the last FSR timing no longer applies
```

#### 16.248
`menu::SetGpuMemory(GpuMemory(menu::GpuBytes()));`

```text
the menu's panels and command memory (first, fixed for good)
```

#### 16.249
`Config d;`

```text
struct defaults, then the values config.ini ships with
```

#### 16.250
`d.probe = cfg.probe; d.probeX = cfg.probeX; d.probeY = cfg.probeY; d.nvnDebug = cfg.nvnDebug;)`

```text
debug: kept
```

#### 16.251
`d.output1080p = cfg.output1080p; d.frameGeneration = cfg.frameGeneration; d.unlockFps = cfg.unlockFps;`

```text
boot settings: config.ini only
```

#### 16.252
`d.statsOverlay = cfg.statsOverlay;`

```text
display toggle, not a quality setting
```

#### 16.253
`const Key kKeys[] = {`

```text
every config.ini key (ParseConfig), for writing them back
```

#### 16.254
`bool SaveConfig() {`

```text
Rewrites the value of every known key in config.ini, keeping its comments and order; missing keys are appended
```

#### 16.255
`if (inSize >= (long)sizeof(in)) { nn::fs::CloseFile(h); XLOG("save: config.ini too large to rewrite\n"); re...`

```text
keep it as it is
```

#### 16.257
`const bool early = loadN >= DYNRES_EARLY_N && run > target * DYNRES_EARLY && applied < 5;   // Reference 16.257`

```text
clearly over budget (15 % over the game's target after 4 measured updates past the settle): act now instead of
waiting out the hold. Frame-rate rule (16.258, user: "aggressive with frametime drops"): settle 2 updates, the trigger is a 5 % SAFETY MARGIN
above the target rate (user: "never below", then "use drop below 5% target as the indicator for immediate drop" = under
target x 1.05): 3 frames averaging under it drop at once, to the level predicted at target x 1.10; an up-step needs a
predicted target x 1.08, and a level seen under target x 1.05 isn't retried for DYNRES_MEMORY updates. Settles ~5-10 %
above the target
```

#### 16.258
`static float frameSum = 0, seenFrame[6] = {};   // Reference 16.258`

```text
outside cutscenes / frame generation the level follows the FRAME RATE against dynres_fps_target (user 2026-10-15: 75 FPS
with target 60 and the resolution never went up: the game's load (its partial GPU time / (0.85 / target) + 3, aim 97)
left ~10 % headroom while the next level costs ~36 % more pixels, so no step up ever passed). Measured step (fps
FrameSeconds) averaged per hold: down when 0.5 % under the target rate (several levels at once by the pixel ratio, early
when 15 % under), up one level (16 px, 16.259) when its predicted frame time (x pixel ratio) stays 5 % under the target's,
unless that level was seen under the target rate in the last DYNRES_MEMORY updates (no up / down cycling; retried after that). Cutscenes and frame generation keep the load rule (their rate is
fixed: 30 / the real frame rate)
```

#### 16.259
`constexpr int DYNRES_STEP = 16, DYNRES_MAX_LEVELS = 1088 / DYNRES_STEP;   // Reference 16.259`

```text
levels are fixed 16-pixel height steps down from the range's max (user: "each step should have fixed amount of pixels.
I recommend 16 px"; before: 6 levels = 72 px steps for 360-720), the last one clamped to the min. The game's own level
field gets the nearest of its 0..5. The game's sizes come in 1 % of the base height (10.8 px at 1080, 7.2 at 720), so
16 px steps stay distinct
```

#### 16.260
`static int rangeLo = -1, rangeHi = -1;   // Reference 16.260`

```text
the range changes between gameplay and cutscenes (dynres_cut_*): keep the current height (nearest step of the new
range) and forget what was measured per level
```

#### 16.261
`const float margin = 1.0f + 0.01f * (float)std::clamp(cut ? cfg.dynresCutMargin : cfg.dynresMargin, 1, 10);   // Reference 16.261`

```text
safety margin m (user: adjustable 1-20 %, default 20 gameplay (user 2026-10-16, was 5) / 10 cutscenes, separately for gameplay and cutscenes, in config.ini and the menu
for everyone). Frame-rate rule: drop when under target x (1 + m) (3 frames), to the level predicted at target x (1 + 2m);
up when predicted >= target x (1 + 1.6m); a level seen under target x (1 + m) isn't retried for DYNRES_MEMORY updates.
Cutscenes (load rule, fixed 30 FPS): the game's load (measured / budget x 100 + 3) must stay under 3 + 100 / (1 + m);
up when the predicted load is 4 under that. Frame generation keeps the game's own target
```

#### 16.262
`if (over > limit && applied < DYNRES_LEVELS) {   // Reference 16.262`

```text
too slow: down to the first 16 px level whose predicted value (x pixel ratio) is under the aim (several at once)
```

#### 16.263
`const bool capped = (float)fps::TargetFps() * margin > fps::FrameRateCap() - 0.5f;   // Reference 16.263`

```text
the frame-rate rule needs room above target x (1 + m); when vsync caps the rate there (user: vsync_interval 2 = 30 FPS
cap, target 30 -> every frame "too slow", stuck at the minimum 368p with lots of GPU headroom) the GPU load decides
instead, with the same margin as cutscenes (load under 3 + 100 / (1 + m))
```

#### 16.274
`constexpr float ADAPTIVE_SHARPNESS = -0.25f;`

```text
fsr_sharpening 2 (adaptive): RCAS strength fixed at -0.25 (extra strong); rcas_adapt (rcas built with XC2FSR_RCAS_ADAPT=6,
ANIS 4, fsrbuild/in_rcasad) blends back to the unsharpened colour where the 3x3 cross is a horizontal line structure
(vertical luma differences larger than horizontal ones), which stops RCAS from turning faint reflection streaks (water)
into stripes. fsr_sharpness only applies to fsr_sharpening 1 (fixed). Cost on the console: about +0.08 ms over rcas
```

#### 16.275
`bool reconReset = false; int reconW = 0, reconH = 0;   // Reference 16.275`

```text
the accumulate pass (built with XC2FSR_ACC_RESET_RECON) wrote the clear value into the reconstructed previous depth for
every texel of this render size, so the next frame can skip its clear (0.15 ms at 720p) when the size is the same
```

#### 16.276
`const bool resetRecon = !fg::Enabled();   // Reference 16.276`

```text
frame generation reads the reconstructed depth after FSR, so with it the accumulate pass leaves the texture alone
(cbNvnDims fU5.w = 0) and the clear stays
```

#### 16.278
`// Reference 16.278`

```text
group strips: these passes are built with XC2FSR_GROUP_STRIPS=16 (gpu/xc2fsr/xc2fsr_group.h; the bloom .comp files the
same way) and dispatched as (16, groups down, strips): the GPU starts groups in x, y, z order, so it walks the frame in
16-group-wide vertical strips instead of whole rows, and the texture cache keeps more of what neighbouring groups read.
Same pixels and work per group (same results). XC2 console, 720p native: 9.47 -> 8.89 ms (16 better than 4, 8, 32, 64)
```

#### 16.279
`case PASS_ACCUMULATE_NL_BIL: case PASS_ACCUMULATE_NL_BIL_SHARP: {   // Reference 16.279`

```text
the accumulate variants take the strip width from the dispatch (gl_NumWorkGroups.x, XC2FSR_GROUP_STRIPS=1) and have no
early return for groups past the right edge (it cost 0.09 ms): a width near 16 that divides the group count, so the
last strip is full (e.g. 1056 px = 132 groups -> 12); none in 12..20: the usual row order (with z = 1 the ids are the
plain ones), so no group ever runs past the right edge
```

#### 16.280
`c.fVelocityFactor = 1.0f;   // Reference 16.280`

```text
FSR's tuning values are AMD's defaults (velocity factor 1, accumulation per frame 1/3, minimum disocclusion accumulation
-1/3), no longer settings; the shaders have them as constants (ffxnvn XC2FSR_CONST_TUNING, default 1), these constant
buffer fields only matter for builds with XC2FSR_CONST_TUNING 0
```

#### 16.281
`uintptr_t block = 0;   // Reference 16.281`

```text
XCDE: the FSR arena comes from the memory heap outside the C heap (nn::os::AllocateMemoryBlock, the ~100 MB the game
leaves there) when it fits: first console test, the arena from the C heap made the game's own 512 MB malloc fail at boot
(Data Abort, null pointer). Falls back to the C heap
```

#### 16.282
`if (!game::Ported(game::EventFrameMan_Got)) return fps::EventActive() ? fps::CutsceneFrame() : -1;   // Reference 16.282`

```text
XCDE has no event::FrameManager global (20.70 = 0): the cutscene frame comes from fps (13.68).
```

#### 16.283
`XDBG(if (!(cfg.debug1080p & 256))) {`

```text
1080p: the XCDE layer engine (newer than XC2's: linked layouts, layer::LayerObjTopGrp) never runs with screen !=
layout (720p both ways). Linked child layouts (title texts, menu lists, labels, sliders, help bars) were placed at 2/3
of their position toward the top left: LayerObjTopGrp::updateEndLink scales the child translation by 1 / (screen /
layout) (LayerShdManager +1500) before CalcPos (1 / screen), which together lose the 1.5 the parent layouts keep.
Without that factor (20.121) every title / Options element matched the 720p picture (user report 2026-10-17; tests:
CalcPos / CalcScl / +1500 overrides with 50.43, shots k4-k8, n3, m1-m3). Sizes were already right.
```

#### 16.284
`XDBG(if (!(cfg.debug1080p & 512))) put(game::LayerMesh_WinHeightNdc, game::LayerMesh_WinHeightNdc_One);   // Reference 16.284`

```text
1080p: window frames (9-slice meshes with repeated centre tiles, e.g. the Options panel) had 1.5x borders: its brown title
bar too tall, corners too big, the body's tiles filling the rest (user, 2026-10-17). Logged (50.45) at 720p and 1080p: the
frame matrix is equal, its border fractions 1.5x at 1080p (0.04927 -> 0.0739, 0.08571 -> 0.1286). setUniformWinHeight
multiplies the frame size by 2 / NDC factor (+1508 = 2 x screen / layout): 1 at 720p, 2/3 at 1080p. With 1 (20.124)
the border fractions are the 720p ones. setUniformWinGaX / GaY values were equal already (not changed).
```

#### 16.285
`// Reference 16.285`

```text
1080p, handheld crop (16.162): in handheld the layer screen is the base 1280x720 (screen = layout), but the UI draws into
the main render target (the 1920x1080 window texture: Display patch), and binding a target sets the viewport to its size:
the UI was drawn 1.5x over the whole texture and the crop showed its top left (user, 2026-10-17). While the crop is on, a
full-display viewport {0, 0, 1920, 1080} on the main target becomes the 1280x720 part the crop shows (origin 0,0 like the
game's default viewport, which follows the base). Offscreen 1920x1080 targets keep theirs (the Options blurred background
draws into one). Steps: x16d only after prepareFinalRender (Options panel 1.5x); x17d every full viewport (panel right,
background shrunk); x18d only setRenderTarget(depth) of the main target (panel / Paused 1.5x again).
```

#### 16.286
`XDBG(if (!(cfg.debug1080p & 1024))) LayerPrepareFinal::InstallAtOffset(game::LayerShd_PrepareFinalRender);   // Reference 16.286`

```text
debug_1080p 1024 leaves the handheld viewport handling (16.285, 16.288) out.
```

#### 16.287
`bool onMain = true;          // Reference 16.287`

```text
the colour target registered last is the main render target (16.288); true until the first register
```

#### 16.288
`// Reference 16.288`

```text
after every render-target register (CGLibState::endRegisterRenderTarget): which target is bound now. setRenderTarget sets
the viewport before it registers the target, so when the binding moves on or off the main target while the last viewport
asked for was the full display, the viewport is set again: 1280x720 on the main target, the full size elsewhere.
```

#### 16.289
`float last[6] = {};          // Reference 16.289`

```text
the viewport the game asked for last (as asked, before the crop change)
```

#### 16.290
`if (was != crop::onMain && crop::IsFull(crop::last)) {   // Reference 16.290`

```text
setRenderTarget set the viewport before it registered the target: set it again for the target now bound
```

#### 16.291
`// Reference 16.291`

```text
In handheld crop the scene fills only the top-left 1280x720 of the 1920x1080 main target. The layer Gaussian blur
filter (layer::LayerFilterGsBlurObj::update, Options / tutorial background) samples the default render target with a UV
scale/offset that is (1,1)/(0,0) when the render view has no target of its own, i.e. the whole 1920 texture; drawn back
over the cropped 1280x720 viewport the blurred scene came out at 2/3 size. After the game stores scale+offset in the
uniform (stp d1, d0, [x9]) this hook replaces the scale with 1280/1920 when the crop is on (the shader multiplies the UV by it: hardware test x20d,
1.5 shrank the scene to 4/9, 2/3 fills the screen like 720p). debug_1080p 2048 uses the inverse (test of the direction).
```

#### 16.295
`// Reference 16.295`

```text
Bloom passes when the game's TMAA draw is skipped (user: build them from XCDE's own TMAA shader at XC2's speed; XC2's
fast one as an extra, not XC2's original): bloom_source 1 = original (tmaa_bloom_raw_xcde: XCDE's decompiled TMAA, own
history), 2 = fast (tmaa_bloom_fsr_xcde: the same with FSR's output as the blended color), 3 = xc2fsr's fast
(tmaa_bloom_fsr: XC2's TMAA, velocity at the nearest depth of a +-2 gather). XCDE's TMAA differs from XC2's only in that
velocity sample point (t/tmaacmp.py); its passes read no depth: 2560 / 4608 code bytes vs XC2's 2816 / 4864, same
registers (40 / 48). (xc2fsr's tmaa_bloom_raw stays in the pass list but is not used.)
```

#### 16.296
`// Reference 16.296`

```text
Save thumbnails (and every other capture of the main frame) in handheld crop showed the scene at 2/3 size with black
borders (user). ml::DrPixlMan::captureMainFrameBuffer draws a quad that samples the main render target with
gScal = {(w-1)/w, (h-1)/h, 1/2w, 1/2h} of its full 1920x1080 size, but in handheld crop the scene fills only its
top-left 1280x720 (16.291). Right after the game points x2 at that vec4 (before setF32SetVec4) the UV scale is
multiplied by 1280/1920 and 720/1080 when the crop is on.
```

#### 16.297
`const NVNtexture* g_colorOverride = nullptr;`

```text
xc3fsr: FSR runs in the game's final upscale pass (0xF7B9F4 mode 2/4: post-processed colour at the render size -> display)
```

#### 16.298
`uint32_t g_configHash = 0;`

```text
FNV-1a of the config.ini text last read (debug: re-read only when the file changes)
```

#### 16.299
`if (!game::HasTmaaBloom) return false;`

```text
xc3fsr: no bloom history in XC3's TMAA
```

#### 16.300
`void OnGameCrop(int y, int w, int h) {`

```text
XC3 crops the 1920x1080 window to 1280x720 itself in handheld (nvnWindowSetCrop, hooked in nvnhook.cpp WindowHook); XC1's own crop
(16.174) never runs here. Kept in g_cropped / g_cropY so the statistics overlay, title label and frame generation's visible region follow it
(before: overlay drawn at x 1618, outside the visible 1280)
```

#### 16.301
`int g_drHeight = 0;`

```text
xc3fsr: dynamic resolution's render height (0 = not decided yet)
```

#### 16.302
`if (game::IsXc3 && CheckerboardBoot()) {`

```text
xc3fsr: checkerboard: the game's own dynamic resolution, range from the menu (scales of the base)
```

#### 16.303
`auto scale = [&](int lines) { return std::min(1.0f, 2.0f * (float)lines / base); };`

```text
render lines = main / 2 (aligned to 16)
```

#### 16.304
`if (game::IsXc3) {`

```text
xc3fsr: the render height goes to the main size (xc3.cpp), the game's scales stay unused
```

#### 16.305
`xc3::RestorePostTargets();`

```text
safety: the final pass didn't run after the last swap
```

#### 16.306
`g_skipArmed = cfg.mode == MODE_FSR && cfg.skipTmaaDraw && g_fsrRanLastFrame && !xc3::TmaaDepthNeeded();`

```text
xc3fsr: depth of field reads TMAA's depth output
```

#### 16.307
`void RunFinal(game::TMAA* self) {`

```text
xc3fsr: the final upscale pass (render size -> display): FSR from the post-processed colour, the game's draw overwritten
```

#### 16.308
`if (!game::FsrInFinalPass) { Orig(self, mode); xc3::RestorePostTargets(); return; }`

```text
display-size post: back to the game's objects
```

#### 16.309
`if (xc3::VideoPlaying()) { s->firstExecution = true; Orig(self, mode); return; }`

```text
video: the game's pass, FSR history reset after it
```

#### 16.310
`if (game::FsrInFinalPass && cfg.mode == MODE_FSR) {`

```text
xc3fsr: TMAA's output = the jittered input; FSR upscales in the final pass
```

#### 16.311
`void* post14 = nullptr; void* post1 = nullptr; void* big14 = nullptr;`

```text
xc3fsr: FSR on the HDR image into our display-size pixl 14; post-processing then runs at the display size (object swap)
```

#### 16.312
`const bool docked = game::Field<int>(self->drMan, game::DrMan_Docked) != 0;`

```text
the display (1920x1080 docked, 1280x720 handheld), not the final size: docked real-time cutscenes use a 1280x720 base
```

#### 16.313
`const bool hd = docked && cfg.output1080p;`

```text
output_1080p 0: FSR / post at 1280x720, the game's final pass scales to the window
```

#### 16.314
`if (v->renderW > 0 && v->renderH > 0 && v->renderW <= v->mainW && v->renderH <= v->mainH) { renderW = v->re...`

```text
xc3fsr: 3D at the render size (+0x34/+0x38), TMAA / FSR output at main
```

#### 16.315
`if (big14) { renderW = v->mainW; renderH = v->mainH; upW = texW; upH = texH; }`

```text
xc3fsr: render (= main) -> display
```

#### 16.316
`bool CheckerboardBoot() { return g_cbBoot >= 0 ? g_cbBoot > 0 : cfg.checkerboard != 0; }`

```text
the boot value once the config is read
```

#### 16.317
`if (game::IsXc3 && CheckerboardBoot() && mode != MODE_TMAA && mode != MODE_TMAA_SHARP) return;`

```text
checkerboard: game TMAA modes only
```

#### 16.318
`if (game::IsXc3 && cfg.checkerboard && cfg.mode != MODE_TMAA && cfg.mode != MODE_TMAA_SHARP) cfg.mode = MOD...`

```text
FSR 3.1 / FG / no AA need checkerboard off
```

#### 16.319
`{`

```text
xc3fsr: FSR textures for the largest render size (render heights from dynres_*_max) and the 1920x1080 display
```

#### 16.320
`d.checkerboard = cfg.checkerboard;`

```text
boot setting, like output_1080p
```

## 17. source/program/fsr.hpp

#### 16.264
`XDBG(if (!(cfg.debug1080p & 128))) {`

```text
Inn "Select a level" number at 0.75x its position in docked 1080p. TXT_lvslc_lvnum@02 sits in group LAY_lvslc_lvset@02
(scale 1.5, pivot 0.94/0.94). The pivot term in the layer matrix (px - piv * (sx - (rect.x + rect.w) * CalcScl)) wants the
group rect in layout pixels, but the rect is made from the bbox times the SCREEN size (1920x1080): rect 876,468,120,69
instead of 584,312,80,46 -> number at (468,251) instead of (624,335). Handheld: screen = layout size, so stock never shows
it. Multiply by the layout size instead: ldr s1,[x8,#1360] (bd455101) / [x8,#1364] (bd455501) for the four loads. The
ratios written after (+332/+336/+396) are unit-free. Verified live by poking the four instructions (p360 work).
```

#### 16.265
`uint32_t g_uOfs[4] = {U_PS_GPARAM, U_PS_GINPUTSIZE, U_PS_GOUTPUTSIZE, U_PS_GBLMPARM};`

```text
TMAA pixel-shader uniform offsets of gParam[0], gInputSize, gOutputSize, gBlmParm: XC2 defaults, replaced each frame by
what getUniformBlockValOfs returns for these names while TMAA renders (the layout may differ in this game)
```

#### 16.266
`HOOK_DEFINE_TRAMPOLINE(UniformOfs) {`

```text
getUniformBlockValOfs: records the offsets above while TMAA renders (+ the debug uniform log)
```

#### 17.1
`#ifdef XC3FSR_DEBUG`

```text
A debug config value (debug.hpp): a setting in the debug build, a compile-time constant (its default) in the release
build, so the code testing it is compiled out there
```

#### 17.2
`MODE_NO_AA = 0,`

```text
no anti-aliasing: no jitter, TMAA's input copied over its result, no game sharpening
```

#### 17.3
`MODE_TMAA = 1,`

```text
game's TMAA without its sharpening
```

#### 17.4
`MODE_TMAA_SHARP = 2,`

```text
game's TMAA with its sharpening (the game unchanged)
```

#### 17.5
`MODE_FSR = 3,`

```text
FSR 3.1 upscaler replaces TMAA's result (game sharpening * game_sharpness)
```

#### 17.6
`MODE_MV_RAW = 4,`

```text
debug build: the game's velocity texture as colors (r, g, b)
```

#### 17.7
`MODE_MV_DECODED = 5,`

```text
debug build: decoded motion in render pixels * mv_debug_gain
```

#### 17.8
`int mode = MODE_TMAA_SHARP;`

```text
until the config is read
```

#### 17.9
`XC3FSR_DEBUG_VALUE(float, mvDebugGain, 1.0f)`

```text
---- debug build (debug.hpp; config_debug.ini): settings there, constants (these defaults) in the release build
```

#### 17.10
`XC3FSR_DEBUG_VALUE(float, mvDebugGain, 1.0f)`

```text
modes 4 / 5 brightness
```

#### 17.11
`XC3FSR_DEBUG_VALUE(int, probe, 0) XC3FSR_DEBUG_VALUE(int, probeX, -1) XC3FSR_DEBUG_VALUE(int, probeY, -1)`

```text
diagnostics (mode 3): per-frame constants + FSR internals along 16 pixels at (probe_x, probe_y) in log.txt
for 8 consecutive frames every 300 frames (-1: centre of the frame)
```

#### 17.12
`XC3FSR_DEBUG_VALUE(int, bloomProbe, 0)`

```text
1: every log_every frames, 16 consecutive frames of TMAA's bloom around (probe_x, probe_y) in log.txt (TMAA must draw)
```

#### 17.13
`XC3FSR_DEBUG_VALUE(int, profile, 0)`

```text
1: each FSR pass' GPU time (and the game's TMAA work) logged to log.txt every 300 frames
```

#### 17.14
`XC3FSR_DEBUG_VALUE(int, gpuTrace, 0)`

```text
GPU trace (gputrace.hpp)
```

#### 17.15
`XC3FSR_DEBUG_VALUE(int, dumpTmaaShader, 0)`

```text
the game's TMAA programs to sd .../xc3fsr/dump (shaderdump.cpp)
```

#### 17.16
`XC3FSR_DEBUG_VALUE(int, fogDistance, 1) XC3FSR_DEBUG_VALUE(int, fogVolume, 1) XC3FSR_DEBUG_VALUE(int, cloud...`

```text
menu Debug page: 0 = not drawn
```

#### 17.17
`XC3FSR_DEBUG_VALUE(int, debug1080p, 0)`

```text
debug_1080p: bits leave 1080p patches out (Patch1080p)
```

#### 17.18
`XC3FSR_DEBUG_ARRAY(uint32_t, skipSites, 8) XC3FSR_DEBUG_VALUE(int, skipSiteCount, 0)`

```text
debug_skip_sites = hex main offsets, comma separated
```

#### 17.19
`XC3FSR_DEBUG_ARRAY(int, cutLogFrame, 8)`

```text
debug_cut_log_frame: cutscene frames (overlay "cut N") to log uniforms at
```

#### 17.20
`XC3FSR_DEBUG_ARRAY(int, probeFrame, 64)`

```text
debug_probe_frame: event frames to row-probe (dump/rows_N.bin)
```

#### 17.21
`XC3FSR_DEBUG_VALUE(int, hdrWatch, 0)`

```text
debug_hdr_watch: frames to log the game's draws reading TMAA's hdr[0/1]
```

#### 17.22
`XC3FSR_DEBUG_VALUE(int, frameProbe, 0)`

```text
debug_frame_probe (boot): CPU timing of the game's update / render threads (frameprobe.cpp)
```

#### 17.23
`XC3FSR_DEBUG_VALUE(int, skipActive, 0)`

```text
debug_skip_active: the skip site active from the start (1 = first, 0 = none)
```

#### 17.24
`XC3FSR_DEBUG_VALUE(uint32_t, dumpSite, 0u)`

```text
debug_dump_site (hex main offset)
```

#### 17.25
`XC3FSR_DEBUG_VALUE(int, fgDebug, 0)`

```text
fg_debug: 1 debug view, 2 tear lines, 3 the real frame in the generated frame's place (own window: same pacing,
nothing generated shown), 4 the same at frame generation's resolution (scaled down and up as the generated frame is)
```

#### 17.26
`XC3FSR_DEBUG_VALUE(int, nvnDebug, 0)`

```text
NVN debug layer level 1..4 on the game's device (boot setting), messages logged
```

#### 17.27
`XC3FSR_DEBUG_VALUE(int, fgFinish, 0)`

```text
after frame generation's presents the CPU waits for the GPU to finish everything
```

#### 17.28
`XC3FSR_DEBUG_VALUE(int, fgP2Test, 0)`

```text
SPD pyramid part 2: 1 = its images of mips 6+ bound as mip 5, 2 = not run
```

#### 17.29
`XC3FSR_DEBUG_VALUE(int, fgSkipJob, 0) XC3FSR_DEBUG_VALUE(int, fgRampFrom, 1)`

```text
job N not recorded; the ramp (fg_max_jobs -1) starts at this many jobs
```

#### 17.30
`XC3FSR_DEBUG_VALUE(int, fgMaxJobs, 0)`

```text
only the first N frame generation compute jobs of a frame (0: all, -1: none)
```

#### 17.31
`XC3FSR_DEBUG_VALUE(int, drToggle, 0)`

```text
dynamic resolution flips off <-> on every this many updates
```

#### 17.32
`XC3FSR_DEBUG_VALUE(int, drawCensus, 0) XC3FSR_DEBUG_VALUE(int, censusFrames, 120) XC3FSR_DEBUG_VALUE(int, c...`

```text
census.hpp
```

#### 17.33
`XC3FSR_DEBUG_VALUE(int, log, 0)`

```text
1: write log.txt (everything below needs it)
```

#### 17.34
`XC3FSR_DEBUG_VALUE(int, logFrames, 0)`

```text
detailed log of the first frames
```

#### 17.35
`XC3FSR_DEBUG_VALUE(int, logEvery, 0)`

```text
then every N frames (0: never; also the probes' interval)
```

#### 17.36
`int skipTmaaDraw = 1;`

```text
---- settings
FSR 3.1 tuning (ffxFsr3UpscalerDispatchDescription): shading change detection (0 = off), velocity factor
(how much motion lowers history weight), history added per frame / minimum after disocclusion
```

#### 17.37
`XC3FSR_TUNABLE(int, skipTmaaDraw, 0)   // Reference 17.37`

```text
1 (mode 3): skip the game's TMAA draw; tmaa_aux rebuilds its depth and bloom outputs (bloom from XCDE's own decompiled
TMAA, 16.295; bloom_source 3 = XC2's fast one). Release: always 1 (user 2026-10-17, as XC2; no config key); debug key
skip_tmaa_draw for A/B. Measured at the title, handheld 960x544: game GPU 14.05 ms with the game's TMAA, 13.88 ms with
the skip + XCDE fast bloom (0.61 ms), 14.38 with XCDE original (1.10), 14.02 with XC2 fast (0.75).
```

#### 17.38
`int bloomSource = 2;`

```text
skip_tmaa_draw bloom filter, TMAA's (measured with bloom_probe): out = last + (in * scale - last) * weight / scale,
weight 0.035 rising / 0.05 falling, scale = TMAA's gBlmParm.x of the frame. Gain of the input, clamp of last frame's
bloom to the input's 3x3 min / max (0 = none, as TMAA .. 1 = full)
bloom_source (skip_tmaa_draw's bloom): 1 original = the game's decompiled TMAA shader with TMAA's own history (as the
game); 2 fast = its bloom part with FSR's output as TMAA's blended color; 0 off = no bloom (the aux pass writes 0)
```

#### 17.39
`int bloomSource = 2;`

```text
fast
```

#### 17.40
`float skipBloomWeight = 0.07f, skipBloomFall = 0.10f, skipBloomGain = 1.0f;`

```text
1 (mode 3): skip the game's TMAA draw (FSR replaces its color; its bloom source gets FSR's output)
```

#### 17.41
`int lumaInstability = 1;`

```text
0 (native): accumulate without FSR's luma instability (cheaper, a little more flicker)
```

#### 17.42
`int historyBilinear = 1;`

```text
1: one bilinear history fetch instead of the 5-tap Catmull-Rom (native resolution)
```

#### 17.43
`int thinFeatureLocks = 1;`

```text
0: no thin-feature locks (prepare_reactivity skips ComputeThinFeatureConfidence)
```

#### 17.44
`int handheldCrop = 1;`

```text
output_1080p: handheld at 1280x720 (base size) shown through a window crop
```

#### 17.45
`int output1080p = 1, frameGeneration = 0;`

```text
Boot settings (read once at start, before the game sets up its memory; boot.cpp): 1920x1080 output, and whether
frame generation is available (its memory is taken at boot). frameGeneration then switches it on / off (menu).
```

#### 17.46
`int motionBlur = 1;`

```text
0: the game's motion blur (ml::DrPixlPostObjMotionBlur2::render) is not drawn; menu + config
```

#### 17.47
`int statsOverlay = 0;`

```text
1: statistics in the top right corner (fps, FSR / FG GPU time, render size); menu only
```

#### 17.48
`int fgHudlessDraw = 1;`

```text
FSR 3.1 frame generation (mode 3): optical flow + frame interpolation from the HUD-less frame and FSR's dilated
depth / motion, one generated frame presented before each real one. fg_hudless_draw: the HUD-less frame is the
window texture before its (N+1)th draw of the frame
```

#### 17.49
`int fgResolution = 1;`

```text
frame generation works at 0: the window's size, 1: half of it (generated frames scaled up)
```

#### 17.50
`int fgMode = 1;`

```text
0: frame generation on every frame, 1: in cutscenes only (they run at 30 FPS), 2: never (debug)
```

#### 17.51
`int fgMultiplier = 2;`

```text
images shown per real frame with frame generation (2: one generated frame, 3 / 4: two / three, at times 1/3, 2/3 ..).
The value at boot sizes the generated frames' textures (the menu can lower it, not raise it beyond).
```

#### 17.52
`int fgPipeline = 2;`

```text
boot: 2 = frame generation of the next real frame runs while this one's images are still shown (two output sets);
1 = the old one-frame hand-over (no extra memory)
```

#### 17.53
`int fgReserveMemory = 1;`

```text
boot: 1 = frame generation's textures from the 100 MB of the memory heap nninitStartup leaves outside the C heap
(AllocateMemoryBlock; the game never uses it), so the game's C heap keeps ~70-85 MB more (4x ran it out at boot:
~6 MB free at 3x); falls back to the C heap if they don't fit. 0 = from the C heap (game's heap)
```

#### 17.54
`int fgCutsceneFps = 30;`

```text
cutscenes with frame generation (step always 1/30): 0 = real frames at 30 FPS, 20 when the game can't keep 30;
30 / 20 / 15 = fixed (60 Hz: 2 / 3 / 4 images per real frame; 20 = 1,2,1,2 timeline steps per real frame)
```

#### 17.55
`int unlockFps = 1, dynresFpsTarget = 60;`

```text
Frame rate (fps.cpp): always unlocked (no option): the game runs up to max_fps with dynamic game speed, cutscenes at
30 FPS; dynres_fps_target: the frame rate dynamic resolution aims for while unlocked
```

#### 17.56
`int vsyncInterval = 2;`

```text
refreshes per game frame while unlocked, 1..4 (60 Hz: 60 / 30 / 20 / 15 FPS; 120 Hz: 120 / 60 / 40 / 30). Cutscenes keep
30 FPS; frame generation sets its own interval
```

#### 17.57
`int cutsceneSerialRender = 2;`

```text
cutscenes: 1 = the game's non-threaded frame; 2 = threaded, update waits for the render thread's 3D frame: fps.cpp
```

#### 17.58
`int shadingChange = 2;`

```text
0 off (skips shading_change_pyramid and shading_change), 1 on, 2 fast (one luma difference per 2x2 block)
```

#### 17.59
`bool fsrSharpening = false;`

```text
FSR's own sharpening (RCAS after accumulation)
```

#### 17.60
`float fsrSharpness = -0.25f;`

```text
RCAS stops: -0.25 (stronger than AMD's max, default) .. 0 (AMD's strongest) .. 0.5
```

#### 17.61
`float gameSharpness = 1.0f;`

```text
mode 3: multiplier of the game's sharpening after FSR (0 = off)
```

#### 17.62
`int dynres = 1, dynresCutscenes = 1;`

```text
Dynamic resolution (all modes): 1 = the game's GPU-time controller picks one of 6 steps between min and max
height (16:9), 0 = fixed 720p. Docked and handheld have their own range (the game's: 504-720 / 378-540).
Gameplay and cutscenes each: on / off and their own docked / handheld ranges (menu "Dynamic resolution").
```

#### 17.63
`Config& Settings();`

```text
In-game menu access
```

#### 17.64
`void ApplyMode(int mode);`

```text
switch mode now (resets FSR's history)
```

#### 17.65
`bool SaveConfig();`

```text
current settings into XC3FSR_SD_DIR/config.ini (comments kept)
```

#### 17.66
`void ResetSettings();`

```text
the shipped config.ini defaults (boot settings kept)
```

#### 17.67
`int RenderHeight();`

```text
main (3D) height this frame, 0 if unknown
```

#### 17.68
`struct ProfileSnapshot { bool valid; float totalUs, clearsUs, copyUs; int count; const char* names[16]; flo...`

```text
FSR's GPU time (statistics overlay): per pass, measured with timestamps after each pass
```

#### 17.69
`const char* Problem();`

```text
why FSR or the config isn't in use (menu), nullptr: none
```

#### 17.70
`struct FgInputs { bool valid; const NVNtexture *dilatedDepth, *dilatedMv, *reconPrevDepth; int renderW, ren...`

```text
Frame generation inputs of the newest FSR dispatch (taken: valid until the next dispatch)
```

#### 17.71
`bool LoadShader(const char* name, const char* suffix, uint8_t* dst, uint32_t bytes, uint32_t crc);`

```text
fg_backend loads its shaders like FSR's (XC3FSR_SD_DIR/shaders.pak, size + CRC32 checked)
```

#### 17.72
`void LoadBootConfig();`

```text
Boot (boot.cpp, the game's nnMain): config.ini (and the debug build's log), the 1080p patches, FSR's memory
```

#### 17.73
`void BootMemory();`

```text
FSR's arena from the game's heap (none: FSR off)
```

#### 17.74
`uint32_t CutsceneFrame();`

```text
the event's timeline frame (event::FrameManager), 0: none
```

#### 17.75
`bool Output1080p();`

```text
output_1080p: the game's display / screen sizes, the handheld crop
```

#### 17.76
`void OnPresentWindow(NVNwindow* window);`

```text
before each present: output_1080p handheld crop
```

#### 17.77
`int WindowCropY();`

```text
first texture row the window shows (0 without the crop)
```

#### 17.78
`bool WindowCropped();`

```text
the window shows only 1280x720 of its texture (handheld crop)
```

#### 17.79
`void Init();`

```text
exl_main: hooks only (no fs until the game renders)
```

#### 17.80
`void OnTmaaDrawn(game::TMAA* self, bool colorCopyOut);`

```text
Inline hook in renderTMAA, right after TMAA's draw (before sharpening / changeHDRBuff)
```

#### 17.81
`struct Diagnostics { uint32_t tmaaCalls, sharpCalls; const char* state; const char* configNote; int targetW...`

```text
---- debug build (source/debug/fsr_debug.inc)
what the FSR hook did last (menu's info lines): hook calls, the last frame's state, a config note
```

#### 17.82
`struct GameTiming { bool valid; int mode; float drawUs, sharpUs, sharpFraction, totalUs; };`

```text
the game's own TMAA work (GPU, us per frame): draw, sharpening (average over the frames that ran it), all of render()
```

#### 17.83
`void LogMemoryNow(const char* when);`

```text
the process' memory and the C heap's free bytes / largest block
```

#### 17.84
`void RequestSharpLog();`

```text
log the next 2 sharpening passes' uniforms, and one frame's uniforms + draws
```

#### 17.85
`void ProbeTargets(NVNcommandBuffer* cmd, int count, const NVNtexture* const* colors);`

```text
row probe hooks (nvnhook / census)
```

#### 17.86
`void LogGlibPools(const char* why);`

```text
(log = 1): the game's GLIB GPU pools' memory info, raw
```

#### 17.87
`int dynresMargin = 5, dynresCutMargin = 5;   // Reference 17.87`

```text
dynres_margin / dynres_cut_margin (1-20 %, defaults 5 / 10): the dynres controller's safety margin (fsr.cpp 16.261)
```

#### 16.267
`constexpr uint64_t DYNRES_MEMORY_TICKS = 19200000ull * 3;`

```text
how long a level that was too slow keeps blocking a raise to it: 3 s of time (was 600 updates = 20 s at 30 FPS; user:
up to 15 s before the resolution rose with lots of headroom, game paused on one frame)
```

#### 16.268
`static int memLevel = -1;`

```text
the level reached by the last step down and its first measured load / frame time there (the scene the memory was made
in), memArm = waiting for that first measurement
```

#### 16.269
`else if (memLevel >= 0) {`

```text
the scene got lighter: the current load (or frame time, frame-rate rule) scaled to memLevel's pixel count is 10 % under
what was measured there right after the drop -> the remembered slow levels no longer apply (memory cleared)
```

#### 16.270
`else if (applied > 0 && fpsRule) {`

```text
up: as many 16 px levels at once as stay predicted under the limit (pixel ratio; a fresh remembered value of a level
counts if higher), like the step down (was one level per hold: 14 levels = 7+ s from 504 to 720)
```

#### 16.271
`bool g_secondaryView = false;`

```text
TMAA also runs for views drawn into textures: the Chapter 2 projector lens (Events Theater, Scenario Event, Chapter Two
first event) is a second view (own TMAA instance, same DrMan / PixlMan, render 88..160 px, final 256x256) drawn every
frame before the main one (p368 log). FSR has one state and history: running it on both views mixed them (the lens
image blocky / shaking, history and locks of the main view disturbed). Main view = final width >= 512 (the main view's
final is the display base: 1280 or 1920); the flag stays set until the next view's TMAA (the sharpening getter runs
after TMAA)
```

#### 16.272
`if (g_secondaryView) { Orig(self); return; }`

```text
other views: the game's own TMAA in every mode (its draw never skipped, no FSR, no uniform capture, no FSR state touched)
```

#### 16.273
`const float scale = cfg.mode == MODE_TMAA_SHARP ? 1.0f : cfg.mode == MODE_TMAA ? 0.0f : g_secondaryView ? 1.0f : cfg.mode == MODE_FSR ? cfg.gameSharpness : 0.0f;`

```text
the game's TMAA sharpening: mode 2 as the game, mode 1 off, other views in modes 0 / 3 as the game (they keep its TMAA),
main view in mode 3 x game_sharpness, mode 0 off
```

#### 17.88
`int anisotropy = 0;`

```text
anisotropic_filtering: 0 = what the game asks for, 1..4 = 2x/4x/8x/16x forced on every linear-mipmapped sampler the game
builds (nvnhook HookSetMaxAnisotropy); read once at the first sampler (restart to change)
```

#### 17.89
`int fsrSharpening = 2;`

```text
0 = off, 1 = fixed (RCAS with fsr_sharpness), 2 = adaptive (rcas_adapt with ADAPTIVE_SHARPNESS)
```

#### 17.90
`XC2FSR_DEBUG_VALUE(int, fgStrips, 0)                // Reference 17.90`

```text
frame generation strip width experiment (fg_backend StripOverride, 41.8)
```

#### 17.91
`int fgOffNow = 0;                   // Reference 17.91`

```text
menu "FG: disable temporarily" (26.98): 1 = frame generation off now (fps.cpp fgWanted, fg.cpp capture). Runtime only, no
config.ini key. frame_generation itself is a boot setting: the menu changes only what is saved, never what runs
```

#### 17.298
`XC3FSR_DEBUG_VALUE(float, jitterScaleX, -1.0f) XC3FSR_DEBUG_VALUE(float, jitterScaleY, 1.0f) XC3FSR_DEBUG_V...`

```text
xc3fsr: gJitter (UV) -> FSR pixels
```

#### 17.299
`int checkerboard = 0;`

```text
xc3fsr: 1 = the game's checkerboard rendering (boot; FSR 3.1 / FG / no AA need it off: game TMAA modes only)
```

#### 17.300
`int cbDynres = 1, cbDockedMin = 384, cbDockedMax = 544, cbHandheldMin = 256, cbHandheldMax = 368;`

```text
xc3fsr: checkerboard: the game's own dynamic resolution range in checkerboard render lines (as the overlay; game default 70-100 %)
```

#### 17.301
`int DrHeight();`

```text
xc3fsr: dynamic resolution render height (0 = none yet)
```

#### 17.302
`XDBG(void TraceLabels(int count, const NVNtexture* const* colors, const NVNtexture* depth, char* out, size_...`

```text
xc3fsr: final pass target
```

#### 17.303
`constexpr int FSR_DOCKED_MAX = 720;`

```text
xc3fsr: FSR 3.1 render height cap docked (memory: 1080 leaves ~0-30 MB in the new game); the menu still offers up to 1080
```

#### 17.304
`constexpr int CB_DOCKED_CAP = 544, CB_HANDHELD_CAP = 368;`

```text
checkerboard render lines at 100 % (1080 / 720 base: half, aligned to 16)   // xc3fsr: checkerboard rendering on (boot value): only the game's TMAA modes
```

#### 17.305
`void MaxRenderSize(int* w, int* h);`

```text
FSR's largest render size (set by LoadBootConfig)
```

#### 17.306
`void OnGameCrop(int y, int w, int h);`

```text
See 16.300
```

## 18. source/program/fsr_passes.hpp

#### 18.1
`#include <cstdint>`

```text
Generated from glslc reflection (nvn_pipeline.sh): every resource each FSR pass uses and its NVN slot.
UBOs are renumbered to 0..2 before glslc (fsrbuild/spv_ubo_remap.py): bindings 0..4 are constant banks, higher ones LDG.
```

#### 18.2
`{"rw_spd_mip0", BIND_IMAGE, 0},`

```text
xc3fsr: mips 0..2 only (the shading change pass reads no more)
```

#### 18.3
`{"cbFSR3UPSCALER_t", BIND_UBO, 0},`

```text
xc3fsr: no reactive / transparency mask reads (XC3FSR_NO_INPUT_MASKS)
```

#### 18.4
`inline constexpr PassBind k_accumulate_sharp[] = {`

```text
accumulate when RCAS runs after it (APPLY_SHARPENING=1): no rw_upscaled_output, so rw_new_locks moves to image 1
```

#### 18.5
`inline constexpr PassBind k_accumulate_li[] = {`

```text
accumulate + the luma instability of its own pixel, at native resolution (no luma_instability pass)
```

#### 18.6
`inline constexpr PassBind k_accumulate_nl[] = {`

```text
native accumulate without luma instability (luma_instability = 0); the _bil variants have the same bindings
```

#### 18.7
`inline constexpr PassBind k_prepare_inputs_tmaa[] = {`

```text
skip_tmaa_draw: prepare_inputs + Xenoblade 2's TMAA outputs (depth for its sharpening, bloom), XC3FSR_PI_TMAA_AUX=1
```

#### 18.8
`inline constexpr PassBind k_prepare_inputs_tmaa_depth[] = {`

```text
prepare_inputs_tmaa without its bloom (XC3FSR_PI_TMAA_BLOOM 0): tmaa_bloom_raw writes the bloom
```

#### 18.9
`inline constexpr PassBind k_tmaa_bloom_fsr[] = {`

```text
tmaa_bloom_raw = 3: TMAA's bloom with FSR's output as TMAA's blended color (shaders/tmaa_bloom_fsr.comp)
```

#### 18.11
`inline constexpr PassBind k_prepare_reactivity_nolocks[] = {`

```text
thin_feature_locks = 0: prepare_reactivity without ComputeThinFeatureConfidence / new locks
```

#### 18.12
`#ifdef XC3FSR_DEBUG`

```text
the debug build's passes
```

#### 18.13
`inline constexpr PassBind k_mvdebug[] = {`

```text
xc3fsr's own debug pass (shaders/mvdebug.comp)
```

#### 18.14
`inline constexpr PassBind k_fsrprobe[] = {`

```text
xc3fsr's probe of FSR internals (shaders/fsrprobe.comp)
```

#### 18.15
`inline constexpr PassBind k_tmaa_bloom[] = {`

```text
xc3fsr (skip_tmaa_draw): TMAA's bloom output as the game's TMAA shader computes it (shaders/tmaa_bloom.comp), after FSR
```

#### 18.16
`inline constexpr PassBind k_tmaa_bloom_raw[] = {`

```text
xc3fsr (skip_tmaa_draw, tmaa_bloom_raw): the game's TMAA shader as decompiled, its bloom (shaders/tmaa_bloom_raw.comp)
```

#### 18.17
`PASS_MVDEBUG, PASS_FSRPROBE,`

```text
debug build only (modes 4 / 5, probe = 1)
```

#### 18.18
`{"shading_change_pyramid_fast", k_shading_change_pyramid, (int)(sizeof(k_shading_change_pyramid) / sizeof(P...`

```text
shading_change = 2 (fast): one luma difference per 2x2 block (same bindings)
```

#### 18.19
`{"accumulate_li_bil", k_accumulate_li, (int)(sizeof(k_accumulate_li) / sizeof(PassBind))},`

```text
history_bilinear = 1 (native): one bilinear history fetch instead of the 5-tap Catmull-Rom (same bindings)
```

#### 18.20
`{"accumulate_nl", k_accumulate_nl, (int)(sizeof(k_accumulate_nl) / sizeof(PassBind))},`

```text
luma_instability = 0 (native): no luma instability at all (no luma reads / history)
```

#### 18.21
`{k_rcas, (int)(sizeof(k_rcas) / sizeof(PassBind))},`

```text
rcas_adapt: same resources and slots as rcas (nvn_rcasad/final/slots.json)
```

#### 18.22
`// Reference 18.22`

```text
XCDE's TMAA bloom passes (shader_src/xc2fsr/tmaa_bloom_*_xcde.comp, made by shader_src/build/conv.py and gen3x.py from
the Ryujinx decompile of shd_post.wishp "tmaa" variant 7; both scripts reproduce xc2fsr's raw / fsr passes exactly from
variant 5 = XC2's): xc2fsr's bindings without tCurDepth.
```

## 19. source/program/game.cpp

#### 19.1
`bool BuildMatches() {   // Reference 19.1`

```text
all kBuildCheck words present = the build the offsets were taken from
```

#### 19.2
`constexpr uintptr_t DrManPtr = 0x1BA4CB0;`

```text
qword: DrMan (what 0xED3C24 returns)
```

#### 19.3
`Mode DetectMode() {`

```text
With FPSLocker's patch only the title label is injected (red box instead of black), as in xc2fsr (user). Another game version: nothing
```

## 20. source/program/game.hpp

#### 20.142
`constexpr uintptr_t Efx_FrameStep = 0x2B7A4;   // Reference 20.142`

```text
XC3 effects (smoke, particles; user: 2x too fast at 60 FPS): the effect render callback 0x2B6C4 does `fadd s8, s0, s0`, s0 = layer
speed (+0x24, 1.0): always 2 frames of 1/60 s per rendered frame, passed to efx update 0x1081E78 and 0x2DFF4. s0 is multiplied by
frame time x 30 before it: 2.0 at 30 FPS as in the original, 1.0 at 60
```

#### 20.143
`constexpr uintptr_t Event_EndMargin = 0x339984;   // Reference 20.143`

```text
XC3 event (cutscene) end test 0x339940: `fadd s0, s0, s1`, s0 = event length, s1 = 1/30: ends when clock + 0.001 >= length + 1/30. The
main loop 0x33533C clamps the clock to the length every frame (0x335CAC) and then adds one frame step (x19 + 0x58, 0x339228), so above
30 FPS the clock never gets there and the event never ends (user: T2 fev01095005, black screen, audio goes on). s1 becomes the frame step
when that is shorter; a step near 0 keeps 1/30 (the 0.001 tolerance would end the event while the clock stands still)
```

#### 20.144
`constexpr uintptr_t Doc_FixedStepTest = 0xF3F4, Event_MotionSpeedDiv = 0x3EE878;   // Reference 20.144`

```text
XC3 cutscenes, characters slowed down (user, T2). The document's step (doc + 0x218, set in 0xF3C0) is the measured frame time (1..2 refreshes x
interval) or, with bit 2 of doc + 0x1FC, a fixed interval / 60. The event loop asks for the fixed step every frame while an event of kind
(+0x198) 2 or 3 runs (0x3A52C0 -> 0x3A42A0 -> 0xE824). With our interval 1 that is 1/60 whatever the frame took: 0.96x at 57.6 FPS, 0.5x at 30
(measured). At 0xF3F4 w8 = the flags just read: bit 2 off while unlocked = the game's own variable step, as in gameplay.
0x3EE878 `fdiv s0, s0, s9`: motion speed of kind 2 events = event time passed / s9 (1/30), on top of the step the animation already uses: 0.5
at 60 FPS. s9 becomes the step (s8). Only the actor track (vtable 0x1AB41E8 + 0x68) uses the result; other kinds get 1.0
```

#### 20.145
`#include <cstdint>`

```text
Xenoblade Chronicles 3 3.0.0 (BID 53C172986A676663): game layer for xc3fsr.
Same engine family as XCDE (xc1fsr): names kept; an offset of 0 = not ported (the feature using it stays off).
```

#### 20.146
`constexpr uintptr_t TMAA_Render         = 0xF7AFE4;`

```text
---- TMAA (classic TMAA, postparm TMAA mode 0; xc3fsr forces mode 0, see cbfix) ----
```

#### 20.147
`constexpr uintptr_t TMAA_Render         = 0xF7AFE4;`

```text
(tmaa obj): runs 0xF7B0E4 when postparm +0x22C0 == 0
```

#### 20.148
`constexpr uintptr_t TMAA_RenderSharpness= 0xF7B9F4;`

```text
(tmaa obj, mode): mode 2/4 = final pass, post colour [[pm+5840]+488] (render size) -> display
```

#### 20.149
`constexpr bool FsrInFinalPass = XC3FSR_FINAL_PASS;`

```text
true: FSR in the final pass on the tonemapped image (fallback); false: at TMAA on HDR
```

#### 20.150
`constexpr uintptr_t Grlib_DrawIndexed = 0xEAD0F4;`

```text
(draw list): nvnCommandBufferDrawElements on [[0x1B71940]+0x10E0]
```

#### 20.151
`constexpr bool UniformOfsHasSize = true;`

```text
XC3: (block base, block size, name); XCDE: (shader, block, name)
```

#### 20.152
`constexpr uintptr_t TMAA_RenderTMAA_AfterDraw = 0xF7B958;`

```text
ldrb w8, [x20, #0x185] after the TMAA draw
```

#### 20.153
`constexpr int TmaaObj_Reg = 27;`

```text
TMAA object register there (XCDE: x19)
```

#### 20.154
`constexpr size_t TmaaParm_ColorCopyOut = 389;`

```text
postparm +0x185: TMAA also wrote the color copy (pixl 14)
```

#### 20.155
`constexpr uintptr_t PixlMan_GetDeactivePixlObj  = 0xF65D04;`

```text
previous-frame twin (TMAA reads gTPrevDepth / gTVelocityLen from it)
```

#### 20.156
`constexpr uintptr_t ViewWork_Begin_TmaaOnCheck = 0xEB89AC;`

```text
after bl 0xF56870 (postparm: TMAA on?) in the view update 0xEB7F74: w0 = 0 -> no jitter
```

#### 20.157
`constexpr uintptr_t PostParm_GetTMAASharpness = 0xF56A34;`

```text
(postparm, index) -> float
```

#### 20.158
`constexpr int PIXL_VELOCITY   = 3;`

```text
pixel object indices (GetPixlObj); -1 = none in XC3
```

#### 20.159
`constexpr int PIXL_VELOCITY   = 3;`

```text
RG16F
```

#### 20.160
`constexpr int PIXL_HDR        = 5;`

```text
TMAA input color
```

#### 20.161
`constexpr int PIXL_BLOOM      = -1;`

```text
XC3's TMAA has no bloom history
```

#### 20.162
`constexpr int PIXL_DEPTH_OUT  = 12;`

```text
TMAA MRT 1 (RGBA8), read back next frame via the deactive twin
```

#### 20.163
`constexpr int PIXL_VEL_LEN    = 16;`

```text
TMAA MRT 2
```

#### 20.164
`void* pixlMan;`

```text
+8 (XC3: a1[1] in the sharpen pass)
```

#### 20.165
`uint32_t flags;`

```text
+0x18: bit0 reset history
```

#### 20.166
`DrPixlRenderTarget* hdr[2];`

```text
+0x20: output, [parity]
```

#### 20.167
`DrPixlRenderTarget* bloom[2];`

```text
+0x30: not used in XC3
```

#### 20.168
`constexpr size_t DrMan_ViewObj  = 2648;`

```text
[[DrMan+2648]+16] = view
```

#### 20.169
`constexpr size_t View_Jitter    = 3392;`

```text
cur jitter (x, y); previous at +3408
```

#### 20.170
`constexpr size_t View_Projection = 384;`

```text
jittered projection (OpenGL clip, [8]/[9] = 2 x gJitter); inverse at +1088
```

#### 20.171
`struct ViewSizes { uint8_t _0[0x18]; int32_t mainW, mainH, finalW, finalH, baseW, baseH, mainPixels, render...`

```text
XC3: +0x34/+0x38 3D render size (checkerboard: main/2)
```

#### 20.172
`constexpr uintptr_t DrCalcGpuCost_Update = 0xEB7984, GpuCost_InputSite = 0xEB7A7C;`

```text
XC3 DR object (DrMan+0xAA0): update 0xEB7984(dr, postparm): +0 enabled (red_Auto), +4 target (red_AtRate 99 x factor), level +64
(0 largest .. 5), its load = s0 after bl 0x124AA98 at 0xEB7A78. Scales +44/+48 only feed the checkerboard reduction (unused with
ColReduction off): xc3fsr applies its own render height through the main size (xc3.cpp).
```

#### 20.173
`constexpr uintptr_t MotionBlur2_Render = 0xF61A18;`

```text
XC3: velocity blur pass (0xF84D84, WITH_MOTBLUR; runs when postparm +1342 && +1352 > 0, or +541 && +1368)
```

#### 20.174
`constexpr uintptr_t WorkRoot_DebugMemSize = 0;`

```text
XC3 has no debug heap to shrink
```

#### 20.175
`constexpr uintptr_t WorkRoot_GraphicMemSize = 0, Glib_PxlPoolSize = 0;`

```text
see cbfix (heap C / RT heap hooks)
```

#### 20.176
`constexpr uintptr_t PresentInterval = 0x1B43DB0, PresentIntervalApplied = 0x1B43DB4;`

```text
XC3 vsync interval pair (FPSLocker: 2,2 -> 1,1)
```

#### 20.177
`constexpr uintptr_t SpeedObjB = 0x1BA2DD0, SpeedObjB_Step = 128;`

```text
XC3: UI step object (float +128 = 1/FPS, FPSLocker)
```

#### 20.178
`constexpr uintptr_t DrBudgetUse = 0x1250174, DrObject = 0x1BA4F08;`

```text
DR load 0x1250104: (GPU time / (budget [DevGraph 0x1BA4F08 vfunc +200] x vsync interval)) x 100 + 3; budget in s0 after the call
(FPSLocker patches 0x125016C to its own target). xc3fsr sets s0 at 0x1250174 (= budget / game interval).
```

#### 20.179
`constexpr uintptr_t Main_AlignedAlloc = 0x11590;`

```text
aligned_alloc (import)
```

#### 20.180
`constexpr uintptr_t RenderSyncLimit = 0x1250760;`

```text
frame limiter spin (0x1250688): fcmp s3 (limit = vsync sec x interval x 0.997), s8 (elapsed)
```

#### 20.181
`constexpr uintptr_t MainTextSize = 0x14E0000;`

```text
approx. end of .text (game code below 0x1300000)
```

#### 20.182
`constexpr CodeWord kBuildCheck[] = {{0xF7B958, 0x39461688}, {0xF554BC, 0xB922BE68}, {0xE999AC, 0xF2E2C40A},...`

```text
instructions xc3fsr patches or hooks: wrong game version -> do nothing
```

#### 20.183
`constexpr uintptr_t TitleMenu_Update = 0xD36244;`

```text
XC3 title sequence (vtable 0x1B17090, update 0xD35980): its state "menu on screen", called every frame as self + 0x58's function. Entered with the fade-in (0xD35EBC), left with the fade-out when something is chosen. Returns w0 (the sequence is done)
```

#### 20.184
`constexpr CodeWord kFpsLockerSites[] = {{0x125016C, 0xF9406508}, {0x1250170, 0xD63F0100}, {0x67360, 0xF9400...`

```text
FPSLocker's patch file (53C172986A676663.yaml, from the user): SaltyNX applies its MASTER_WRITE code before our module starts. These words of the clean 3.0.0 main are what it replaces: DR budget (0x125016C: adrp + ldr s0) and the ether crash fix (0x67360: bl)
```

#### 20.185
`constexpr CodeWord kLogoCheck[] = {{0xD36244, 0xA9BE7BFD}, {0xD36248, 0xA9014FF4}, {0xD3624C, 0x910003FD}, ...`

```text
the title label's hook
```

#### 20.186
`enum class Mode { Full, LogoOnly, Off };`

```text
what the module may do with this main (DetectMode, decided once in exl_main before any hook), as in xc2fsr
```

## 21. source/program/gputrace.hpp

#### 21.1
`#ifdef XC3FSR_DEBUG`

```text
debug build only (source/debug/gputrace.cpp)
```

#### 21.2
`namespace gputrace {`

```text
GPU trace (debug, gpu_trace = 1, needs log = 1): to find what the GPU is stuck on before the docked 1080p kill.
After every game draw / compute dispatch and every FSR pass a timestamp report is put in the command buffer; the GPU
writes it once all earlier work in that command buffer is done. The CPU keeps what each report follows (command buffer,
kind, counts, call site in main, bound program). A watchdog thread waits for presents to stop (0.5 s) and then logs, per
command buffer, the last finished and the first unfinished work: the GPU is stuck on the first unfinished one (or, all
finished: the stall is on the CPU side).
```

#### 21.3
`void RequestDumps(uint32_t present, int count);`

```text
frame dumps of presents present .. present + count - 1 (watchdog)
```

#### 21.4
`void Init();`

```text
first frame (TMAA hook), with gpu_trace = 1 and log = 1
```

#### 21.5
`void After(NVNcommandBuffer* cmd, Kind kind, uint32_t a, uint32_t b, uintptr_t site);`

```text
right after the work
```

#### 21.6
`void OnTargets(NVNcommandBuffer* cmd, int count, const NVNtexture* const* colors, const NVNtexture* depth);`

```text
render state the dump shows with each draw: targets (color 0, depth), viewport 0, scissor 0
```

## 22. source/program/hid.hpp

#### 22.1
`inline uint64_t Held() {`

```text
Buttons held now (player 1 or handheld)
```

## 23. source/program/log.hpp

#### 23.1
`#define XC3FSR_SD_DIR "sd:/atmosphere/contents/010074F013262000/xc3fsr"`

```text
Everything xc3fsr reads and writes on the SD card lives in its title folder (nothing on the card's root):
config.ini, shaders.pak, and in the debug build log.txt (overwritten every boot) and dump/
```

#### 23.2
`bool MountSd();`

```text
Mounts the SD card. Call only once the game is running (first rendered frame), never from exl_main.
exl_main calls nn::fs::SetResultHandledByApplication(true) once, so fs errors come back as results.
```

#### 23.3
`void Start(bool enabled);`

```text
(debug build, source/debug/log.cpp) After the config is read: true = (re)create log.txt and write what was logged
so far, false = no log at all
```

#### 23.4
`void PrintBlock(const char* text, size_t length);`

```text
a block of lines with one SD write (each Print opens, writes, flushes and closes log.txt)
```

#### 23.5
`#define XLOG(...) ((void)0)`

```text
release: no log, the call and its arguments disappear. Same as the public source (where make_public removes the XLOG
lines), so both compile identical code: a dead call that still mentions the variables changed register allocation in
three functions.
```

## 24. source/program/loggers.hpp

#### 24.1
`#ifdef XC3FSR_DEBUG`

```text
Specify logger implementations here.
xc3fsr: the release build has none (no exlaunch log text in the module)
```

## 25. source/program/main.cpp

#### 25.1
`nnlibc::Init();`

```text
thread-safe formatting from nnSdk (nnlibc.hpp)
```

#### 25.2
`nn::fs::SetResultHandledByApplication(true);`

```text
fs errors come back as results instead of aborting
```

#### 25.3
`boot::Install();`

```text
nnMain: config.ini (boot settings), 1080p patches, memory from the game's heap
```

#### 25.4
`exl::diag::AbortSilent();`

```text
release: no text
```

#### 25.5
`if (!game::BuildMatches()) return;   // Reference 25.5`

```text
another build of the game (other update): the module stays inert (no hook, no patch) instead of patching wrong code
```

#### 25.6
`if (mode == game::Mode::LogoOnly) {`

```text
LogoOnly: boot (memory for the label), the NVN loader (present + window textures) and the title menu hook only
```

## 26. source/program/menu.cpp

#### 26.1
`namespace menu {`

```text
The menu is drawn by the CPU into a small RGBA image and copied over the top-left corner of the texture the game
presents, on the game's queue right before its present: no shaders, no graphics state, nothing the game sees.
```

#### 26.2
`bool open = false;`

```text
------------------------------------------------------------------ pad: the game's reads go through these
```

#### 26.3
`volatile bool holdAfterClose = false;`

```text
after the menu closes, the game sees no input until every button is released (the A on "Close menu", the
ZL + Down that closed it): cleared in HandleInput once nothing is held
```

#### 26.4
`enum ItemType { IT_MODE, IT_BOOL, IT_FLOAT, IT_INT, IT_CHOICE, IT_BLOOM, IT_RES, IT_PAGE, IT_BACK, IT_SAVE,...`

```text
------------------------------------------------------------------ items
IT_INT: on / off, IT_CHOICE: int min..max named by names[], IT_BLOOM: bloom_source as off / fast / original,
IT_RES: a dynamic resolution height as the game makes it (min (base) = its base height, max = its partner (the
range's other end; step < 0: this is the range's min)), IT_PAGE: opens page (int)min, IT_BACK: the main page
```

#### 26.5
`const char* const kBloomNames[] = {"off", "original", "fast"};`

```text
bloom_source 0..2 (menu order: off, fast, original)
```

#### 26.6
`const char* const kFgMultiplierNames[] = {"2x", "3x (90 Hz)", "4x (120 Hz)"};`

```text
fg_multiplier 2..4 (3x / 4x: only those displays are supported)
```

#### 26.70
`char fgMultStore[3][32];`

```text
the multiplier names as shown (BuildItems)
```

#### 26.8
`int page = 0;`

```text
0: main, 1: dynamic resolution (in 3), 2: FSR settings, 3: game settings, 4: mod settings, 5: debug
```

#### 26.9
`int ParentItem(int p) { return p == 1 ? 0 : p - 1; }`

```text
the item that opened page p on its parent (the selection after Back)
the parent page's item that opens page p (after BuildItems)
```

#### 26.10
`int bootOutput1080p = 0, bootFrameGeneration = 0, bootUnlockFps = 0;`

```text
config.ini at start (BuildItems: before any change)
```

#### 26.11
`int GameHeight(int base, int pct) { const int n = (int)((float)base * ((float)pct * 0.01f)); return n + ((-...`

```text
The game's height for a percent of its base height: trunc(base * percent * 0.01) rounded up to 8 (fsr.cpp
GpuCostUpdate): output_1080p docked = 1920x1080 base, 3D capped at 728 lines (67%); else 1280x720.
```

#### 26.12
`int SnapHeight(int base, int h) {`

```text
the height the game makes for a wanted height (the smallest percent reaching it, within the cap)
```

#### 26.13
`int StepHeight(int base, int h, int dir) {`

```text
the next / previous height the game can make (at least 180 lines)
```

#### 26.14
`XDBG(int DebugPageItems(Item* items, fsr::Config& c);)`

```text
debug/menu_debug.inc
```

#### 26.15
`if (page == 1) {`

```text
dynamic resolution: gameplay and cutscenes, each on / off and its docked / handheld range
```

#### 26.16
`if (page == 2) {`

```text
FSR settings (mode 3)
```

#### 26.17
`items[n++] = {"Frame generation (restart)", IT_INT, &c.frameGeneration, 0, 1, 1};`

```text
frame generation (runs with FSR only; boot setting: its memory is reserved at the game's start) and, when it
was on at boot, its live options
```

#### 26.18
`if (fg::MaxMultiplier() > 2) items[n++] = {"  FG: multiplier", IT_CHOICE, &c.fgMultiplier, 2, (float)fg::Ma...`

```text
fg_multiplier 2..4, always offered: frame generation's extra output textures are made at boot for the boot value, so a
changed value (up or down) is only saved and used after the next start; until then the boot value (fg::MaxMultiplier)
```

#### 26.19
`XDBG(if (page == 5) { n = DebugPageItems(items, c); itemCount = n; return; })`

```text
Debug page
```

#### 26.20
`if (page == 3) {`

```text
Game settings
```

#### 26.21
`if (page == 4) {`

```text
Mod settings: boot settings (config.ini, read at the game's start: saved here, applied at the next
```

#### 26.22
`items[n++] = {"1080p output (restart)", IT_INT, &c.output1080p, 0, 1, 1};`

```text
start), the frame rate cap and the dynamic resolution FPS target (the frame rate is always unlocked). Frame
generation: FSR settings
```

#### 26.23
`items[n++] = {"Mode", IT_MODE, &c.mode, 0, (float)fsr::MODE_FSR, 1};`

```text
the debug views (4, 5): config.ini only
```

#### 26.24
`void Change(Item& it, int dir, uint32_t frame) {`

```text
dir: -1 / +1 (left / right), 0 (A)
```

#### 26.25
`const int count = (int)it.max + 1;`

```text
modes 0..max (the debug views stay out of the menu)
```

#### 26.26
`const float k = v / it.step;`

```text
snap to the step grid (avoids 0.30000001)
```

#### 26.27
`case IT_RES: {`

```text
the game's heights only; a range's min never above its max, its max never below its min
```

#### 26.28
`case IT_BLOOM: {`

```text
off -> fast -> XC2 fast -> original (bloom_source 0 -> 2 -> 3 -> 1), left: back (the order had no 3: XC2 fast was unreachable in the menu)
```

#### 26.29
`case IT_CHOICE: {`

```text
A / right: next, left: previous, wrapping
```

#### 26.30
`uint64_t lastTick = 0, tickSum = 0;`

```text
------------------------------------------------------------------ frame time (CPU ticks between presents)
```

#### 26.31
`uint64_t Ticks() { uint64_t t; asm volatile("mrs %0, cntpct_el0" : "=r"(t)); return t; }`

```text
19.2 MHz
```

#### 26.32
`uint64_t prevHeld = 0;`

```text
------------------------------------------------------------------ input
```

#### 26.33
`const bool combo = (held & pad::ZL) != 0;`

```text
ZL + Down opens (only: the menu closes with its "Close menu" item, user), ZL held: no menu navigation
```

#### 26.34
`if (holdAfterClose && !(held & 0xFFFFu)) holdAfterClose = false;`

```text
buttons and D-pad (not the sticks: drift)
```

#### 26.35
`const uint64_t dirs = pad::Up | pad::Down | pad::Left | pad::Right;`

```text
held Up / Down / Left / Right repeat after 12 frames, every 3 frames
```

#### 26.36
`constexpr int COLS = 60, ROWS = 1 + VISIBLE_ITEMS + 1 + INFO_ROWS + 1;   // Reference 26.88`

```text
------------------------------------------------------------------ CPU raster
```

#### 26.37
`constexpr int MAX_SCALE = 1;`

```text
1x text, also on a 1920x1080 window (panel memory is the game's, see fsr.cpp)
```

#### 26.38
`uint32_t* target = nullptr;`

```text
The menu draws straight into one of two panels (GPU-visible memory, in the window texture's format; see OnPresent).
No reads: text is blended against its row's background colour (rowBg), as the CPU reads that memory slowly.
```

#### 26.39
`uint32_t* target = nullptr;`

```text
panel being drawn
```

#### 26.40
`uint32_t Convert(uint32_t c) {`

```text
RGBA (R in the low byte) -> the window texture's format
```

#### 26.41
`if (status[0] && frame < statusUntil) Text(1, row, status, FG_OK);`

```text
right below the items: the save / reset message (where it is always seen) or the scroll hint
```

#### 26.42
`static char infoText[16][64];`

```text
the information lines: collected, then drawn at the bottom (just above the help row), whatever the page's length
```

#### 26.43
`XDBG(DebugGpuLines(line_, line, sizeof(line));)`

```text
FSR / game TMAA GPU time
```

#### 26.44
`XDBG(DebugLastLine(line_, line, sizeof(line), frame);)`

```text
what the FSR hook did last
```

#### 26.45
`if (const char* problem = fsr::Problem())`

```text
FSR couldn't start, config.ini not read (debug: "Last:" shows FSR's)
```

#### 26.46
`if (r < row) { first = row - r; r = row; }`

```text
too many for the space left: the first ones are left out
```

#### 26.47
`constexpr int OV_COLS = 26, OV_ROWS = 6;`

```text
------------------------------------------------------------------ statistics overlay (top right, stats_overlay)
```

#### 26.48
`constexpr int OV_COLS = 26, OV_ROWS = 6;`

```text
fps, FSR, FG, real + gen, render size, frame rate mode
```

#### 26.49
`if (c.mode == fsr::MODE_FSR && p.valid) {`

```text
(user: no line in the other modes)
```

#### 26.50
`static fg::Stats st{};`

```text
the pacer's images per second: real frames (all of the game's frames shown, with or without generated ones:
user, also while frame generation waits) + generated frames. (user: no "missed" count, it was unreliable;
no "no FG" line)
```

#### 26.51
`if (!statsTick || now - statsTick > 4 * 19200000ull) { fg::Stats old; fg::TakeStats(&old); statsTick = now; }`

```text
(overlay was off: start over)
```

#### 26.52
`constexpr size_t CMD_BYTES = 0x10000, CTRL_BYTES = 0x2000, PANEL_BYTES = (size_t)MAX_W * MAX_H * 4;`

```text
------------------------------------------------------------------ GPU: one command buffer, one copy
```

#### 26.53
`constexpr int CMD_SLOTS = 3, PANELS = 2;`

```text
When the GPU is behind (frame over budget), the previous copy may still be running at the next present: CMD_SLOTS
command buffers and two panels, so the menu draws into the panel no copy reads any more (no skipped frame, no
stale text). Only if both are still read (GPU 2+ frames behind) the newest one is copied again.
```

#### 26.54
`uint8_t* gpuMemory = nullptr;`

```text
SetGpuMemory (FSR's arena): command memory, the menu panels, the overlay panels
```

#### 26.55
`int ovReader[PANELS] = {-1, -1};`

```text
slot of the last copy that reads each overlay panel
```

#### 26.56
`int panelReader[PANELS] = {-1, -1};`

```text
slot of the last copy that reads each panel (the queue runs in order)
```

#### 26.57
`int panelW[PANELS] = {}, panelH[PANELS] = {}, panelFormat[PANELS] = {-1, -1};`

```text
what each panel holds
```

#### 26.58
`int lastOv = -1;`

```text
the overlay panel drawn last
```

#### 26.59
`const uintptr_t full = nvnhook::FindSymbol("_ZN2nn3hid12GetNpadStateEPNS0_16NpadFullKeyStateERKj");`

```text
the game reads the pad with these three (main imports); the menu blocks them while it is open
```

#### 26.60
`int slot = -1;`

```text
command memory the GPU no longer reads
```

#### 26.61
`if (slot < 0) {`

```text
GPU 3 copies behind (a hitch): wait for the oldest instead of leaving the menu / overlay out (blink)
```

#### 26.62
`const int cropY = fsr::WindowCropY();`

```text
inside the part the window shows (handheld crop)
```

#### 26.63
`int p = -1, x0 = 16, y0 = 16 + cropY;`

```text
the menu (top left)
```

#### 26.64
`for (int i = 0; i < PANELS && p < 0; i++) if (i != lastDrawn && (panelReader[i] < 0 || done(panelReader[i])...`

```text
a panel no copy reads any more
```

#### 26.65
`p = lastDrawn;`

```text
both still read: copy the newest one again
```

#### 26.66
`int q = -1;`

```text
the statistics overlay (top right of the part the window shows)
```

#### 26.67
`} else q = lastOv;`

```text
both still read: the newest one copied again (not left out: no blink)
```

#### 26.68
`const char* const kVsyncNames[] = {"1 (every refresh)", "2", "3", "4"};`

```text
vsync_interval 1..4 (menu "VSync interval"): refreshes per frame outside cutscenes (60 Hz: 60 / 30 / 20 / 15 FPS)
```

#### 26.71
`volatile uint32_t titleFrame = 0;`

```text
The title screen UI (gf::GfMenuObjTitle::update, 3.0.1 0x48A04C: "Press any button" and the New Game / Continue
menu) stamps the present count each update; the version label shows while that is recent and no event plays
XC3: the title sequence's "menu on screen" state 0xD36244 (TitleMenu_Update, chapter 20)
```

#### 26.72
`uint32_t PresentFrame() { return frame; }`

```text
the present count, for TitleMainScreenUpdate (declared above it)
```

#### 26.73
`const char kLabel[] = "xc3fsr " XC3FSR_VERSION;`

```text
Title screen version label "xc3fsr <version>" above the game's copyright line (bottom right): white text in a black box
sized to the text (padding LABEL_PAD_X / LABEL_PAD_Y), copied opaque into the window like the panels. Version =
release.hpp XC3FSR_VERSION, written by mkpkg from the package number (pNNN -> 0.<NNN / 100>.<NNN % 100>).
```

#### 26.74
`constexpr int LABEL_W = (int)(sizeof(kLabel) - 1) * FONT_W + 2 * LABEL_PAD_X, LABEL_H = FONT_H + 2 * LABEL_PAD_Y;`

```text
the box: the text plus the padding on each side
```

#### 26.75
`int labelReader = -1, labelFormat = -1;`

```text
the label buffer: the command buffer slot that last copied it, and the window format it was drawn for (-1: not yet)
```

#### 26.76
`bool TitleShown() {`

```text
updated by the title screen within the last 3 presents, and no event (cutscene) playing
XC3: the title's background is an event, so it always counts as a cutscene; the hooked state is the menu alone
```

#### 26.77
`void BlendPixel(uint32_t* p, int value, int a) {`

```text
one pixel toward grey level `value` by coverage a, in the window's own format: the label is white on black, so the
channel order of RGBA / BGRA doesn't matter; RGB10A2 per 10-bit channel
```

#### 26.78
`void DrawLabel(uint32_t* px) {`

```text
the black box (alpha opaque) then the text (white)
```

#### 26.79
`TitleMenuUpdate::InstallAtOffset(game::TitleMenu_Update);`

```text
the title screen stamp (the version label)
```

#### 26.80
`constexpr size_t GPU_BYTES = GPU_BYTES_MENU + LABEL_BYTES;`

```text
the menu's GPU memory (from FSR's arena): menu / statistics panels, then the version label buffer
```

#### 26.81
`bool InitLabel() {`

```text
the label buffer as a memory pool, made on the first title frame
```

#### 26.82
`int lp = -1, lb = -1, lx = 0, ly = 0;`

```text
Version label: the text's right edge at 1256 / 1280 and bottom at 632 / 720 of the shown picture (above the title
menu's "-" button hint, y 648-672, which is above the copyright line; user); the box reaches the padding beyond that. The buffer is drawn once per window format.
```

#### 26.83
`if (labelFormat != format && (labelReader < 0 || done(labelReader))) {`

```text
redrawn only when the window format changes, after the GPU finished its last copy
```

#### 26.84
`if (lp) {`

```text
the label over the window; frame generation copies it to its generated images like the panels (DrawnRects)
```

#### 26.85
`if (NowText(items[i], v, sizeof(v))) Text(44, row, v, FG_DIM);`

```text
the value in effect now, for settings that apply after a restart
```

#### 26.86
`bool NowText(const Item& it, char* out, size_t size) {`

```text
"now <value>" of the restart settings: 1080p output and frame generation as booted, the FG multiplier as booted
(fg::MaxMultiplier)
```

#### 26.87
`constexpr int VISIBLE_ITEMS = 12, INFO_ROWS = 4;   // Reference 26.87`

```text
menu height = the worst case, not the whole screen (user): the longest page is FSR settings with frame generation
booted (12 items: frame generation, its mode and multiplier, 8 settings, Back); the info lines are at most 4 (frame time,
frame generation, a problem, render size). The debug build keeps 14 items and 14 info lines (GPU profile): the old 31 rows.
```

#### 26.88
`constexpr int COLS = 60, ROWS = 1 + VISIBLE_ITEMS + 1 + INFO_ROWS + 1;   // Reference 26.88`

```text
title, items, status line, info lines, help line
```

#### 26.89
`{   // Reference 26.89`

```text
help line for the selected item (user): a setting "Left/Right change", a page "A enter", an action (Back, Save, Reset,
Close) "A confirm"; always "B back" (no effect on the main page)
```

#### 26.90
`int DrawStats() {   // Reference 26.90`

```text
returns the rows drawn: the overlay is copied only that tall (user: no empty rows when frame generation is off)
```

#### 26.95
`char hint[64];`

```text
"B back" only on sub-pages: on the first page B does nothing (user)
```

#### 26.96
`const char* kAnisoNames[] = {anisoGameName, "2x", "4x", "8x", "16x"};`

```text
the first name becomes "game (Nx)" once samplers were seen: N = the value the game asked for most often on linear-mipmapped
samplers (grlib CGLibSamplerParam::setupResource: maxAnisotropy = ratio + 1 from the material's 4-bit aniso ratio)
```

#### 26.97
`const char* const kSharpenNames[] = {"off", "fixed", "adaptive"};`

```text
fsr_sharpening values; the "Fixed sharpness" item below only changes the fixed one
```

#### 26.98
`items[n++] = {"  FG: disable temporarily", IT_INT, &c.fgOffNow, 0, 1, 1};   // Reference 26.98`

```text
frame generation off at once while on, back when switched off again; not a config.ini key (never saved, off at every
start). The "Frame generation (restart)" item above only changes what Save writes (17.91)
```

#### 26.99
`else if (const int forced = fps::Forced()) nnlibc::Snprintf(line, sizeof(line), "unlocked, vsync %d forced", forced);   // Reference 26.99`

```text
statistics overlay: the present interval in use differs from vsync_interval (another tool, e.g. FPSLocker, set it); the
frame limiter and dynamic resolution follow the forced one
```

#### 26.100
`nn::hid::NpadJoyDualState joyDual{};   // Reference 26.100`

```text
player 1 with two detached Joy-Cons (dual) reports through the JoyDual state only: without it the menu combo did not
open with Joy-Cons (user, 2026-10-17, XCDE). The game's own reads stay hooked (26.59).
```

#### 26.101
`int ResCap(int base) { return game::IsXc3 ? base : base > 720 ? 728 : 720; }`

```text
xc3fsr: docked items go up to 1080
```

#### 26.102
`if (game::IsXc3) return std::clamp(h, 180, ResCap(base));`

```text
xc3fsr: the height itself (the DR controller steps by lines)
```

#### 26.103
`if (game::IsXc3) items[n++] = {"720p output in docked", IT_INT_INV, &c.output1080p, 0, 1, 1};`

```text
xc3fsr: output_1080p 0 (FSR to 1280x720, the game scales to the screen)
```

#### 26.104
`if (game::IsXc3 && fsr::CheckerboardBoot()) items[n++] = {"Checkerboard resolution", IT_PAGE, nullptr, 6, 0...`

```text
xc3fsr: the game's own dynamic resolution
```

#### 26.105
`if (page == 6) {`

```text
xc3fsr: checkerboard rendering: the game's own dynamic resolution range (heights of the 1080 / 720 base)
```

#### 26.106
`const bool cb = game::IsXc3 && fsr::CheckerboardBoot();`

```text
xc3fsr: checkerboard rendering: game TMAA only, no Mode / FSR dynamic resolution
```

#### 26.107
`case IT_RES: { const int h = SnapHeight((int)it.min, *(int*)it.value);`

```text
xc3fsr: docked heights above 720 are clamped for FSR 3.1
```

#### 26.108
`case IT_CBRES: nnlibc::Snprintf(out, size, "%dp", *(int*)it.value); break;`

```text
xc3fsr: checkerboard render lines (as the overlay)
```

#### 26.109
`for (int tries = 0; tries < count; tries++) {`

```text
xc3fsr: checkerboard allows the game's TMAA modes only
```

#### 26.110
`case IT_CBRES: {`

```text
xc3fsr: steps of 16 render lines (the game aligns the checkerboard render height to 16)
```

#### 26.111
`else if (it.value == &c.checkerboard) nnlibc::Snprintf(out, size, "now %s", fsr::CheckerboardBoot() ? "on" ...`

```text
xc3fsr: boot value
```

#### 26.112
`const game::ViewSizes* cbv = game::IsXc3 && fsr::CheckerboardBoot() ? game::Sizes(game::DrManInstance()) : ...`

```text
xc3fsr: checkerboard render (as the overlay)
```

#### 26.113
`if (fg::Enabled() && c.mode == fsr::MODE_FSR) {`

```text
FG runs only with FSR 3.1
```

#### 26.114
`if (vs && vs->renderH > 0) {`

```text
xc3fsr: checkerboard: the size the game actually renders (half of main)
```

#### 26.115
`static uint64_t Callback(void* menu, const void* info) {`

```text
the state functions return w0
```

#### 26.116
`const bool red = game::LogoOnly();`

```text
LogoOnly: red box (FPSLocker's patch detected: xc3fsr is not active); RGBA8 R = 192, RGB10A2 R = 768
```

#### 26.117
`if (game::LogoOnly()) return;`

```text
LogoOnly: no pad hooks (the menu cannot open)
```

#### 26.118
`size_t GpuBytes() { return game::LogoOnly() ? CMD_SLOTS * CMD_BYTES + LABEL_BYTES : GPU_BYTES; }`

```text
LogoOnly: command buffers and the label only (no menu panels / statistics overlay)
```

#### 26.119
`const bool logoOnly = game::LogoOnly();`

```text
LogoOnly: no input (no menu) and no statistics overlay, only the title label
```

## 27. source/program/menu.hpp

#### 27.1
`#include <cstdint>`

```text
In-game settings menu: drawn on the presented frame (CPU raster + copy into the window texture), driven by the pad.
Open / close: hold ZL and press Down. While it is open the game gets no pad input.
```

#### 27.2
`void Init();`

```text
pad hooks (exl_main)
```

#### 27.3
`size_t GpuBytes();`

```text
GPU memory of the menu (2 panels + command memory, ~3.4 MB): carved from FSR's arena at boot (fsr::BootMemory) instead
of the module's .bss (p111's bigger panels in .bss left the game short of memory: crash at boot)
```

#### 27.4
`void SetGpuMemory(void* memory);`

```text
4 KB aligned, GpuBytes() long; nullptr: no menu
```

#### 27.5
`uint64_t RawHeld();`

```text
Buttons held now, read past the menu's input block (player 1 | handheld)
```

#### 27.6
`void OnWindowTextures(int count, NVNtexture* const* textures);`

```text
nvnhook: textures the game gave its window, and every present (before the real one)
```

#### 27.7
`int DrawnRects(NVNcopyRegion* out, int max);`

```text
where the last OnPresent drew (menu panel, statistics overlay) into the window texture: frame generation puts these
full-resolution pixels over its generated frame (else they would be the generated frame's scaled copy of them)
```

## 28. source/program/menu_font.hpp

#### 28.1
`#include <cstdint>`

```text
tools/make_font.py: DejaVu Sans Mono (Bitstream Vera license), 11x22 coverage (18 px), ASCII 32..126; the glyphs are in
menu_font.glyphs (FONT_W * FONT_H bytes each, row by row), compiled in with C++26 #embed
```

## 29. source/program/nnlibc.cpp

#### 29.1
`VsnprintfFn vsnprintfFn = vsnprintf;`

```text
newlib until Init found nnSdk's
```

#### 29.2
`int NoFormat(char* out, size_t size, const char*, va_list) { if (out && size) out[0] = 0; return 0; }`

```text
release: no newlib printf / strtod (they bring newlib's assert texts and file names into the module). nnSdk always
exports both; these only stand in until Init: an empty text, a plain decimal number
```

## 30. source/program/nnlibc.hpp

#### 30.1
`namespace nnlibc {`

```text
Text formatting and number parsing from nnSdk's libc (musl), looked up at start (exported by nnSdk, not linked).
The module's own C library (newlib) has no thread locks (__libc_lock_* are empty) and one global state for all
threads, and its float formatting allocates (dtoa): formatting from two threads at once corrupted it (census report
+ frame logs + menu, docked crash p83-p87). nnSdk's are thread-safe and format floats without allocating.
Memory allocation stays the module's own (malloc is not taken from the game).
```

#### 30.2
`void Init();`

```text
exl_main: resolve the functions (newlib's are used if one is missing)
```

## 31. source/program/nvn_procs.hpp

#### 31.1
`#define XC3FSR_NVN_PROCS_RELEASE(X) \`

```text
Generated: NVN functions used by the module, resolved with nvnDeviceGetProcAddress
```

#### 31.2
`#ifdef XC3FSR_DEBUG`

```text
the debug build's own (nvnhook_debug.inc: GPU error check)
```

## 32. source/program/nvnhook.cpp

#### 32.1
`typedef void (*PFNWINDOWBUILDERSETNUMACTIVE)(NVNwindowBuilder*, int);`

```text
frame generation's own window (fg::OwnWindowTextures): the game's window calls that it redirects
```

#### 32.2
`struct CmdPools { NVNcommandBuffer* cmd; const NVNtexturePool* textures; const NVNsamplerPool* samplers; };`

```text
The game records with a handful of command buffers: last pools set on each
```

#### 32.3
`const NVNtexturePool* lastTextures = nullptr;`

```text
last set on any command buffer
```

#### 32.4
`return &cmdPools[(uintptr_t)cmd / 8 % MAX_CMDS];`

```text
full: reuse a slot
```

#### 32.5
`XDBG(OwnPoolWrap();)`

```text
xc3fsr's own pools / textures go into the pool map too
```

#### 32.6
`XDBG(if (!device) DebugDeviceFlags(builder, &copy);)`

```text
nvn_debug: NVN's debug layer
```

#### 32.7
`PFNNVNGENERICFUNCPTRPROC MainProc(const char* name) {`

```text
An NVN function as the game gets it: through main's nvnBootstrapLoader slot (SaltyNX's wrappers, when present, before
ours). Used to hand the own window's values to the window the way the game would, so SaltyNX / FPSLocker see them.
```

#### 32.8
`bool fromMain = false;`

```text
our own call through MainProc comes back into the hooks below: passed straight on
```

#### 32.9
`NVNtexture* const* fromMainTextures = nullptr;`

```text
... with these textures for the window (not the list it carried)
```

#### 32.10
`menu::OnWindowTextures(count, textures);`

```text
the game's textures: the menu draws into them before the present
```

#### 32.11
`static NVNtexture* shown[8];`

```text
the window shows frame generation's textures. SaltyNX (main's slot) sees ownCount textures (FPSLocker: triple
buffer), but the GAME's ones in the first slots: it draws its logo into presentedTextures[the game's present
index] before our present hook, i.e. into the frame the game just finished, which frame generation then
shows (with own textures there, it drew into a window texture the pacer wasn't presenting: flicker, p217)
```

#### 32.12
`NVNwindowAcquireTextureResult HookWindowAcquire(NVNwindow* window, NVNsync* sync, int* index) {`

```text
own window: the window's slot is kept for the present, the game gets its own texture's index
```

#### 32.13
`PFNNVNGENERICFUNCPTRPROC WindowHook(const char* name, PFNNVNGENERICFUNCPTRPROC real) {`

```text
the window functions above, by name (from nvnDeviceGetProcAddress or the bootstrap loader)
```

#### 32.14
`constexpr int PRESENT_SYNCS = 4;`

```text
A fence after each present (on the presenting thread, which owns the queue then): FramesDoneSince
```

#### 32.15
`std::atomic<uint32_t> fencedPresent{0};`

```text
present count whose fence is the newest (0: none)
```

#### 32.16
`PFNNVNQUEUEPRESENTTEXTUREPROC saltyPresent = nullptr;`

```text
SaltyNX (NX-FPS) counts presents in its nvnQueuePresentTexture wrapper, which calls ours: it sees the game's
presents (the real frames) only, the pacer shows the generated ones on its own queue. Its wrapper is found from
the game's present (our return address lies in it: scanned back to its prologue `stp x29, x30, [sp, #-N]!`; none
when the game called us directly), and each generated image the pacer shows is reported to it (ReportShown:
the pace queue, index -1 - no logo / triple-buffer copy; its call back into our hook returns at once).
(p311-p316 used the game's NVN pointer at 0x15ECAC0 as "the wrapper": it held an nnSdk getter - nothing counted.)
```

#### 32.17
`if ((insn & 0xFFC07FFFu) == 0xA9807BFDu) {`

```text
stp x29, x30, [sp, #imm]! (pre-index)
```

#### 32.18
`if (index < 0 && fg::IsPaceQueue(queue)) return;`

```text
SaltyNX's wrapper calling down for a reported image (ReportShown)
```

#### 32.19
`XDBG(DebugPresentGap(n); CheckQueueError(queue, n);)`

```text
log = 1: loading pauses, GPU errors
```

#### 32.20
`fps::OnPresent(window);`

```text
cutscene state, the game's present interval (before frame generation decides)
```

#### 32.21
`XDBG(if (OrderLogging()) XLOG("order: present %u (queue %p) begins: frame generation, then the real present...`

```text
frame generation presents a generated frame and then this one itself
```

#### 32.22
`if (!fg::Present(queue, window, index, realPresentTexture)) realPresentTexture(queue, window, index);`

```text
(own window: fg::Present always takes the frame, the pacer presents it)
```

#### 32.23
`return drawhook::Wrap(name, real);`

```text
draws: frame generation's HUD-less capture (debug: the draw census)
```

#### 32.24
`if (real && name && !strcmp(name, "nvnWindowBuilderSetTextures")) {`

```text
the menu's two, in case the game takes them from the loader instead of nvnDeviceGetProcAddress
```

#### 32.25
`if (saltyPresent) saltyPresent(queue, window, -1);`

```text
SaltyNX: one more frame shown
```

#### 32.26
`*textures = e && e->textures ? e->textures : lastTextures;`

```text
pools stay bound across command buffers
```

#### 32.27
`void MarkFsr([[maybe_unused]] NVNcommandBuffer* cmd) { XDBG(if (RecState* r = Rec(cmd)) r->fsr = true;) }`

```text
debug: order log
```

#### 32.28
`const uint32_t f = fencedPresent.load(std::memory_order_acquire);`

```text
the second newest fence: the newest one is only sent to the GPU with the next submission (never signalled
when checked, p101), the one before was flushed by the present that followed it
```

#### 32.29
`const uint32_t oldest = f - PRESENT_SYNCS + 1, need = mark + 2 > oldest ? mark + 2 : oldest;   // Reference 32.29`

```text
done = the GPU finished the 2nd present after the mark (later ones may still be running). Checking only f - 1 never
passed in 30 FPS cutscenes (GPU always 2 frames behind): the handheld crop stayed pending for the whole cutscene (user
2026-10-15: undocked during a cutscene -> 720p rendering but the 1080p window / overlay until the cutscene ended;
read live: pending 1, crop 0, DrMan docked 0). Clamped to the oldest slot still in the ring (PRESENT_SYNCS)
```

#### 32.30
`PFNNVNSAMPLERBUILDERSETMAXANISOTROPYPROC realSetMaxAnisotropy = nullptr;`

```text
anisotropic filtering override: the game's nvnSamplerBuilderSetMaxAnisotropy (grlib sets min/mag filter before it) is
wrapped; linear mag + linear-mipmapped min samplers get the forced value, the game's own value is counted (GameAnisotropy)
```

#### 32.31
`if (anisoForced < 0) anisoForced = fsr::Settings().anisotropy;`

```text
fixed at the first sampler: samplers are cached and built while loading, a runtime change would mix old and new ones
```

#### 32.32
`if (!fg::Present(queue, window, index, realPresentTexture)) { realPresentTexture(queue, window, index); fps::AfterPresent(window); }   // Reference 32.32`

```text
after the real present: the present interval actually in use (fps 14.11), in case another tool changed it
```

#### 32.33
`namespace sizes {`

```text
SaltyNX adds up viewport and depth target sizes between two presents and publishes + clears them at every present it counts (PostFrame).
Our report of a generated image (ReportShown) is such a present with (nearly) no draws before it: every second frame read as 0x0
(user 2026-12-25), and the real frame's calls were split over both. Here the same calls are counted per size, below SaltyNX's wrappers.
```

#### 32.34
`NVNcommandBuffer* Replay() {`

```text
a command buffer that is none: calls made with it go through SaltyNX's wrappers (which count them) and end in our hooks
```

#### 32.35
`template <typename Send> void Fill(`

```text
have = calls SaltyNX has seen since it last cleared. Generated image: filled up to the last real frame's numbers. Real frame: the
calls a report consumed in between are given back, so it shows its exact numbers. Scissor-only sizes are not given back.
```

#### 32.36
`sizes::BeforeCount(true)`

```text
real present: at the end of our hook, SaltyNX publishes right after we return. Lock: the pacer thread reports, the game presents
```

#### 32.37
`void TraceTargets(int count, const NVNtexture* const* colors, const NVNtexture* depth) {`

```text
xc3fsr: render targets after TMAA
```

#### 32.38
`if (cmd == sizes::Replay()) return;`

```text
See 32.34
```

#### 32.39
`void HookSetCrop(NVNwindow* window, int x, int y, int w, int h) { fsr::OnGameCrop(y, w, h); realSetCrop(win...`

```text
See 16.300
```

#### 32.40
`sizes::BeforeCount(false);`

```text
See 32.36
```

#### 32.41
`if (game::LogoOnly()) { menu::OnWindowTextures(count, textures); realWindowSetTextures(builder, count, text...`

```text
LogoOnly: only the menu learns the window textures (for the label)
```

#### 32.42
`if (game::LogoOnly()) { menu::OnPresent(queue, window, index); realPresentTexture(queue, window, index); re...`

```text
LogoOnly: the label is drawn, then the real present (no FSR / frame generation / frame rate work)
```

#### 32.43
`PFNNVNGENERICFUNCPTRPROC LogoHook(const char* name, PFNNVNGENERICFUNCPTRPROC real) {`

```text
LogoOnly: only the present and window texture functions are wrapped
```

#### 32.44
`if (!strcmp(name, "nvnWindowSetCrop")) {`

```text
XC3 crops its 1920x1080 window to 1280x720 in handheld: the label must follow it (16.300), else it is drawn outside the picture
```

## 33. source/program/nvnhook.hpp

#### 33.1
`#include <cstdint>`

```text
NVN interception: the game's device, the texture/sampler pools it set on each command buffer, presents.
```

#### 33.2
`#define XC3FSR_NVN_MEMBER(name, type) type name;`

```text
Our NVN functions (raw driver entry points, not the game's)
```

#### 33.3
`bool ProcsReady();`

```text
device known and all of Procs resolved
```

#### 33.4
`bool GamePools(NVNcommandBuffer* cmd, const NVNtexturePool** textures, const NVNsamplerPool** samplers);`

```text
Pools the game set last on this command buffer (false: none seen)
```

#### 33.5
`void ReportShown(NVNqueue* queue, NVNwindow* window);`

```text
a generated image the pacer just presented (on its own queue): reported to SaltyNX's present wrapper when there is
one above ours (it counts the game's presents only)
```

#### 33.6
`void MarkFsr(NVNcommandBuffer* cmd);`

```text
FSR recorded into this command buffer (submission order log)
```

#### 33.7
`bool FramesDoneSince(uint32_t mark);`

```text
true once the GPU has finished everything up to a present made after `mark` (a PresentCount value) and at least two
presents have passed since it: every frame started before the mark is done on the CPU threads and the GPU
```

#### 33.8
`const void* GpuToCpu(uint64_t gpu, size_t* bytesLeft);`

```text
debug (pool map on): CPU address of a GPU address inside a known memory pool and the bytes after it in that pool
(nullptr: unknown or not CPU-mapped)
```

#### 33.9
`uintptr_t FindSymbol(const char* name);`

```text
Symbol of another module (sdk), 0 if missing
```

#### 33.10
`int GameAnisotropy();`

```text
most common max anisotropy the game asked for on linear-mipmapped samplers (0 = none seen yet); AnisotropyApplied = how many
samplers got the forced value
```

#### 33.11
`XDBG(extern int g_rtTrace;)`

```text
xc3fsr debug: log this many SetRenderTargets calls
```

## 34. source/program/offsets.hpp

#### 34.1
`>;`

```text
        // This feature allows you to specify symbols in your executable to resolve with module+offset pairs.
        // They are packed up and sorted at compile time so they can be efficiently looked up.
        // The `exl::reloc::GetLookupTable` API is provided if you want to look up entries in the table explicitly.
        // Examples of tables:
        UserTableType<VersionType::DEFAULT,
        //    Module offset is relative to.     Offset within module.       Symbol name.
            { util::ModuleIndex::Main,          0x6961,                     "example1" },
            { util::ModuleIndex::Sdk,           0x6962,                     "example2" },
            { util::ModuleIndex::Rtld,          0x6963,                     "example3" }
        >,

        // In addition, you can specify multiple tables and select the correct one at runtime. This allows you to
        // support multiple versions/variations of a game in one executable. See version.hpp to see how to implement
        // multiple supported versions.
        UserTableType<VersionType::OTHER,
        //    Module offset is relative to.     Offset within module.       Symbol name.
            { util::ModuleIndex::Main,          0x4201,                     "example1" },
            { util::ModuleIndex::Sdk,           0x4202,                     "example2" }
        >
```

## 35. source/program/sdcard.cpp

#### 35.1
`namespace xlog {`

```text
The SD card (config.ini, shaders.pak; the debug build's log.txt): mounted once the game is up
```

## 36. source/program/setting.hpp

#### 36.1
`#ifdef XC3FSR_DEBUG`

```text
xc3fsr: exlaunch's own logging and assert texts only in `make DEBUG=1`
```

#### 36.2
`namespace exl::setting {`

```text
#define EXL_SUPPORTS_REBOOTPAYLOAD
```

#### 36.3
`constexpr size_t HeapSize = 0x80000;`

```text
How large the fake .bss heap will be.
```

#### 36.4
`constexpr size_t JitSize = 0x8000;`

```text
How large the JIT area will be for hooks.
```

#### 36.5
`constexpr size_t JitSize = 0x8000;`

```text
hook trampolines: 0x2000 = 40 hooks (d35 had more: R_ABORT at boot); 0x4000 ran out at p258 (2D-tick hooks)
```

#### 36.6
`constexpr size_t InlinePoolSize = 0x2000;`

```text
How large the area will be inline hook pool.
```

#### 36.7
`constexpr size_t LogBufferSize = 512;`

```text
How large the formatting buffer should be for logging. The buffer will be on the stack.
```

#### 36.8
`static_assert(ALIGN_UP(JitSize, PAGE_SIZE) == JitSize, "");`

```text
Sanity checks.
```

## 37. source/program/shaderdump.hpp

#### 37.1
`#ifdef XC3FSR_DEBUG`

```text
debug build only (source/debug/shaderdump.cpp)
```

#### 37.2
`#include "nvn/nvn.h"`

```text
Debug (config dump_tmaa_shader = 1): the shaders of the programs the game binds inside TMAA (DrPixlPostObjTMAA::render,
renderTMAA) written to sd .../xc3fsr/dump/ as NVN control + code sections, once per program, for disassembly.
```

#### 37.3
`void OnSetShaders(const NVNprogram* program, int count, const NVNshaderData* data);`

```text
nvnProgramSetShaders
```

#### 37.4
`void OnBindProgram(const NVNprogram* program);`

```text
nvnCommandBufferBindProgram
```

#### 37.5
`void DumpProgram(const NVNprogram* program, const char* prefix);`

```text
any program (needs dump_tmaa_shader = 1 at boot)
```

## 38. source/program/shaders_manifest.hpp

#### 38.1
`#include <cstdint>`

```text
Generated by dev/gen_manifests.py: the compiled shaders this build expects in shaders.pak, one per PassId in kPasses
order: the FNV-1a 32 hash of "<name>.code.bin" and of "<name>.control.bin" (the archive's lookup keys) with their sizes
and CRC32. No names (dev/shader_names.hpp has them).
```

## 39. source/program/version.hpp

#### 39.1
`enum class UserVersion {`

```text
Add versions here if you want to take advantage of this feature.
```

#### 39.2
`};`

```text
Members can be assigned any constant of your choosing.
OTHER = 123
```

#### 39.3
`return UserVersion::DEFAULT;`

```text
                Implement a method of determining your application version here if you want to take advantage of this feature.
                An example may be apply Murmur3 over the .text and .rodata of the main executable or calling nn::oe::GetDisplayVersion.
                The former would have complications if other mods are in effect, and the latter may have issues with people doing safe downgrades on console.
```

## 40. source/debug/census.cpp

#### 40.1
`#include "census.hpp"`

```text
Debug build only (make DEBUG=1): census.hpp
```

#### 40.2
`constexpr uintptr_t MAIN_TEXT_SIZE = 0x8B4180;`

```text
XC2 3.0.1 main .text size (return addresses inside it are the game's)
```

#### 40.3
`std::atomic<uint32_t> busy{0};`

```text
draws not counted: the table was locked
```

#### 40.4
`constexpr int BLOCKS = 128;`

```text
Known stack memory blocks [start, end): the walk only reads inside the block holding the current stack pointer.
Found by address, not by thread: the game also draws from job stacks of its own (a per-thread cache read
past them: draw_census = 1 killed the game, p83). svcQueryMemory once per new block; entries are published
lock-free (end first, then start with release).
```

#### 40.5
`__attribute__((noinline, optimize("no-omit-frame-pointer"))) void Walk(uint32_t out[DEPTH]) {`

```text
return addresses up the frame-pointer chain (x29: [0] previous frame, [1] return address), main offsets only
```

#### 40.6
`if (reinterpret_cast<uintptr_t>(fp) + 16 > top) break;`

```text
the frame record must be inside the stack's memory block
```

#### 40.7
`if (next <= fp || (reinterpret_cast<uintptr_t>(next) & 15)) break;`

```text
the stack grows down: a caller's frame is higher and 16-byte aligned
```

#### 40.8
`if (lock.test_and_set(std::memory_order_acquire)) { busy.fetch_add(1, std::memory_order_relaxed); return; }`

```text
never wait: on Horizon a higher-priority thread spinning here never lets the holder on its core finish (hang)
```

#### 40.9
`std::atomic<uint32_t> skipNow{0};`

```text
active site (main offset), 0 = none
```

#### 40.10
`uint32_t texIdLo[65536];`

```text
debug: which game draws read TMAA's history textures hdr[0] / hdr[1] (texture pool id -> texture pointer, low 32 bits)
```

#### 40.11
`if (site < mainStart || site - mainStart >= 0x8B5000) return;`

```text
the game's binds only
```

#### 40.12
`bool skipAll = false;`

```text
debug_skip_active = -1: every listed site skipped
```

#### 40.13
`PFNNVNCOMMANDBUFFERDISPATCHCOMPUTEPROC realDispatch;`

```text
gpu trace only (gputrace.hpp)
```

#### 40.14
`constexpr int TEXIDS = 65536;`

```text
debug (one-frame uniform log): texture pool ids -> size / format, and the textures bound to each draw
```

#### 40.15
`uint32_t texIdSize[TEXIDS];`

```text
w | h << 16
```

#### 40.16
`static int at = 0;`

```text
0 = none, k = skipSites[k - 1]
```

#### 40.17
`static char report[TOP * 96 + 256];`

```text
the report goes to log.txt one line per frame: written at once (49 lines, as one write or line by line) it
killed the game in docked gameplay (census_write = 0 did not, p89); the frame logs' few lines never did
```

#### 40.18
`if (write) xlog::PrintBlock(line, len);`

```text
census_write = 0 (test): made, not written
```

#### 40.19
`if (reportSent < reportLength) { frames = period; return; }`

```text
the last one still going out
```

#### 40.20
`if (lock.test_and_set(std::memory_order_acquire)) { frames = period; return; }`

```text
a draw is recording: next present
```

#### 40.21
`for (int k = 0; k < TOP; k++) {`

```text
busiest first (selection: small table, once per period)
```

#### 40.22
`void HdrWatch(const void* hdr0, const void* hdr1, int parity) {`

```text
per frame from the TMAA hook while debug_hdr_watch > 0
```

## 41. source/debug/fg_backend_debug.inc

#### 41.1
`bool DebugJobBefore(int pass, int part, int& n, uint32_t gx, uint32_t gy, uint32_t gz) {`

```text
Debug build only: fg_backend.cpp includes this inside its anonymous namespace, before its jobs (debug.hpp)
one dispatch (a pyramid's part 1 and part 2 count as two jobs): fg_max_jobs / fg_skip_job / the ramp's log;
n = -1: skipped. true: a profiled dispatch (timestamps)
```

#### 41.2
`if (profile && n == 0) {`

```text
the start: after everything before frame generation's first dispatch
```

#### 41.3
`if (!ranBefore[pass]) {`

```text
the first time this pass runs at all (reset frames run other passes than normal ones)
```

#### 41.4
`void DebugJobAfter(int pass, int n, bool profile, uint32_t gx, uint32_t gy) {`

```text
profiled frames: a GPU timestamp after each dispatch (its Barrier waited for it): each dispatch's GPU time
(LogProfile); a dispatch whose stamp never comes is where the GPU stopped
```

#### 41.5
`void DebugLogProfile() {`

```text
the GPU time of each dispatch of the last profiled frame (its frame is done: 3 frames in flight at most)
```

#### 41.6
`memset(checkCpu, 0, MAX_CHECKS * 16);`

```text
the previous profile's stamps are read: a frame 3+ back is done
```

#### 41.7
`jobLimit = m >= 0 ? m : from + (int)((framesBegun - 1) / RAMP_FRAMES);`

```text
-1: one job more every RAMP_FRAMES frames
```

#### 41.8
`int StripOverride(int n) {   // Reference 41.8`

```text
debug fg_strips: > 0 = that strip width, -1 = 0 / 8 / 16 / 32 in turn per 60 frames (the profile then measures frame 30 of
each window and logs the width), 0 = FG_STRIPS
```

## 42. source/debug/fg_backend_debug_api.inc

#### 42.1
`int ProbeRecord(NVNcommandBuffer* cmd, NVNbufferAddress gpu, int max) {`

```text
Debug build only: fg_backend.cpp includes this at namespace backend (debug.hpp)
Probe (debug): up to 64 texels of the middle row of every texture's first level (and the first bytes of every buffer),
copied to `gpu` (PROBE_BYTES each); ProbeLog prints them after the GPU is done
```

## 43. source/debug/fg_backend_debug_state.inc

#### 43.1
`int computeJobs = 0;`

```text
Debug build only: fg_backend.cpp includes this inside its anonymous namespace, with its state (debug.hpp)
```

#### 43.2
`int computeJobs = 0;`

```text
compute jobs recorded this frame (fg_max_jobs)
```

#### 43.3
`int jobLimit = 0;`

```text
this frame's job limit (0: all)
```

#### 43.4
`bool rampLog = false;`

```text
fg_max_jobs -1: the job the limit just added is logged
```

#### 43.5
`uint64_t* checkCpu = nullptr;`

```text
frame 1 checkpoints (NVNcounterData: counter, timestamp)
```

#### 43.6
`bool ProfileFrame(uint32_t f) { return f == 1 || (f >= 20 && (f - 20) % 300 == 0); }`

```text
frames whose dispatches are timed: the first (a reset frame), the 20th, then every 300th
```

#### 43.7
`bool ranBefore[FGP_COUNT] = {};`

```text
log = 1: each pass's first run is logged (a GPU crash right after names it)
```

## 44. source/debug/fg_debug.inc

#### 44.1
`bool DebugSendTest(Job& j, int k) {`

```text
Debug build only: fg.cpp includes this at the end of its first anonymous namespace (debug.hpp)
fg_debug 3 / 4 (pacer): the real frame instead of the generated one (as the game's texture / at FG's resolution)
```

#### 44.2
`void DebugPaceStats() {`

```text
pacer statistics (log = 1): per 60 jobs
```

#### 44.3
`if (fsr::Settings().log && fsr::Settings().logEvery > 0) probeAll = static_cast<uint8_t*>(backend::DataMemo...`

```text
every FG resource every 300 frames: log_every > 0 only (a ~350 ms hitch each time)
```

#### 44.4
`void DebugGameGpu(uint64_t start, uint64_t end) {`

```text
the game's GPU time of a frame: from the end of the frame before (its real frame's copy) to frame generation's
start (after the game's work: barrier). Exact while the GPU is busy all the time; includes idle time otherwise.
```

#### 44.5
`if (submitted[slot] && nvn.SyncWait(&cmdSync[slot], 0) == NVN_SYNC_WAIT_RESULT_TIMEOUT_EXPIRED) pace.gpuBeh...`

```text
the previous frame's work (frame generation + real frame) still running on the GPU when the next frame is presented:
the GPU is the limit
```

#### 44.6
`if (lastExitTick) pace.gameCpuMs += (double)(enterTick - lastExitTick) / 19200.0;`

```text
the game's CPU frame (between our presents)
```

#### 44.7
`uint32_t generatedFrames = 0;`

```text
log = 1: a line every 15 generated frames and on every reset (when the GPU crash comes, relative to the frame and events)
```

#### 44.8
`void DebugProbeMarker(NVNcommandBuffer* cb, const NVNtexture* out) {`

```text
probe marker: magenta in the output before the dispatch (still magenta after it: nothing was stored)
```

#### 44.9
`if (probeAll && generatedFrames % 300 == 61) {`

```text
every resource after frames 60, 360, 660...'s dispatches
```

#### 44.10
`}`

```text
(out of the anonymous namespace for fg::TakeWaits, fg.hpp)
```

## 45. source/debug/fg_debug_state.inc

#### 45.1
`constexpr int PROBE_ROWS = 3, PROBE_MAX_W = 1280;`

```text
Debug build only: fg.cpp includes this inside its anonymous namespace, with its state (debug.hpp)
probe (log = 1): 3 rows of the generated frame and of the real one per slot, copied to CPU-visible memory, summarised
every 30 generated frames (what frame generation really wrote)
```

#### 45.2
`uint8_t* probeAll = nullptr;`

```text
every FG resource once (generated frame 60): backend::ProbeRecord / ProbeLog
```

#### 45.3
`uint64_t prevEndNs = 0;`

```text
pacing data (log = 1, averaged over the heartbeat's 15 frames): where a real frame's time goes
```

#### 45.4
`uint64_t prevEndNs = 0;`

```text
GPU end of the previous frame's work (the real frame's copy)
```

#### 45.5
`uint64_t lastExitTick = 0;`

```text
CPU: when the previous Present returned
```

#### 45.6
`int logLeft = 0;`

```text
frames whose window draws / binds / copies are logged (log = 1): the 3 after FSR starts running, one every log_every
```

#### 45.7
`std::atomic<uint64_t> waitTicks[4] = {};`

```text
where the game's thread waited in frame generation's code (log = 1, fg::TakeWaits): acquire (the pacer still copying
out of the texture), hand-over (the previous job not sent yet), the previous frame's GPU work, the window's finalize
```

#### 45.8
`struct PaceStats { uint32_t jobs, generated, realLate, genLate, noVsync; double readyMs, waitMs; } pst{};`

```text
pacer statistics (log = 1): per 60 jobs
```

#### 45.9
`uint64_t rawStampA = 0, rawStampC = 0;`

```text
FG timestamps, raw (log)
```

#### 45.10
`struct Job;`

```text
the debug functions (fg_debug.inc, at the end of this namespace)
```

## 46. source/debug/fps_debug.inc

#### 46.1
`#ifndef XC3FSR_CUT_TICK_LOG`

```text
Debug build only: fps.cpp includes this inside its anonymous namespace (debug.hpp)
```

#### 46.2
`#define XC3FSR_CUT_TICK_LOG 0`

```text
(p204/p205): its SD writes on the update thread made frames late (cut glitches)
```

#### 46.3
`void DebugCutTicks(uint64_t now, uint64_t last, float step) {`

```text
the event timeline's advance per tick (cutscenes, XC3FSR_CUT_TICK_LOG 1)
```

#### 46.4
`{`

```text
the order: 20 ticks per line, each "advance/ms since the last tick", with the first tick's event frame
```

#### 46.5
`uint32_t measuredNs = 0;`

```text
the game's last measured frame GPU time (DrMeasure)
```

#### 46.6
`float lastLoad = 0;`

```text
its load: measured / (budget * interval) * 100 + 3 (0x6AAA5C)
```

#### 46.7
`if (cfg.log) {`

```text
what the game compares: its measured GPU time (DrMeasured) against S0 * interval
```

#### 46.8
`HOOK_DEFINE_INLINE(DrMeasure) {`

```text
the game's measured frame GPU time (ns) for the DR log
```

#### 46.9
`// Reference 46.9`

```text
debug (log = 1): every 60 presents, how many move-counter increments the game asked for, how many were counted (13.78)
and the highest value
```

#### 46.10
`// Reference 46.10`

```text
debug (log = 1): every 10th time-of-day ease step (13.80) with a gap of more than 0.0005 day: eased time, gap to the
clock (also in minutes), present step
```

#### 46.11
`// Reference 46.11`

```text
debug (log = 1): at each present, DrMan's clock time of day (+14436, both buffers) and eased time (+14444) when one of
them moved by more than 0.0003 day since the last logged line
```

#### 46.12
`// Reference 46.12`

```text
debug (log = 1): one line when an environment light blend (13.82) starts (frames left = 1 / rate) and one when it ends
```

#### 46.16
`// Reference 46.16`

```text
debug (log = 1): at each present, the DrPixlPostParm (DrMan +416 + 8 x buffer +14424) floats the shadow cache update
compares with its cached copies (+860..+944: cascade parameters +876..+936; +4400..+4432: +4416/+4420/+4424; +4544..+4572:
+4556/+4560, written by DrMdoCtlSeam::calcBegin): one line listing the ones that moved by more than 0.05% since last.
```

#### 46.15
`// Reference 46.15`

```text
debug (log = 1): ml::DrLightMan::updateDir (old 0x77EDE0 -> new 0x64A8F0, 142/142 equal) builds the combined
directional light direction at DrLightMan +272 (DrMan +2384 = DrLightMan; the shadow cache compares it, x24 +0x18794);
after it, one line per present when it moved by more than 0.001, with the first 4 directional lights (list at +16, next
at +16): their direction +112 and flags +28.
```

#### 46.13
`// Reference 46.13`

```text
debug (log = 1), shadow sweep hunt: ml::DrEnvironmentAnim::calcAnimDir (old 0x7715D0 -> new 0x63EE90, 235/235 equal)
writes the directional light's direction at DrLightObjDir +112; one line per light per present when it moved by more
than 0.002 since the last line. DrPixlShadowCacheMan::buffUpdate (old 0x800F50 -> new 0x6B3100) and
DrMdlMan::callShadowCacheUpdate(mask) (old 0x763320 -> new 0x634870): a line per buffer update, per full refresh (mask
-1), and a tile-update summary at most every 30 presents.
```

## 47. source/debug/frameprobe.cpp

#### 47.1
`#include "frameprobe.hpp"`

```text
Debug build only (make DEBUG=1)
```

#### 47.2
`constexpr double TICKS_PER_MS = 19200.0;`

```text
cntpct_el0 runs at 19.2 MHz
```

#### 47.3
`constexpr uint32_t REPORT_FRAMES = 300;`

```text
render frames per report
```

#### 47.4
`volatile uint64_t mainFrame, update, endRender, renderWork, scnDraw, drApply, drRender, finalLoop, layerApply;`

```text
accumulated ticks (written by one thread each; read for the report on the render thread: a torn sum only skews one report)
```

#### 47.5
`#define XC2_ARGS uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6,...`

```text
every hooked function is called through Orig with all argument registers (x0..x7) passed on unchanged
```

#### 47.6
`HOOK_DEFINE_TRAMPOLINE(BeginFrame) {`

```text
main thread: frame to frame
```

#### 47.7
`HOOK_DEFINE_TRAMPOLINE(BeginUpdate) {`

```text
main thread: the game update runs between beginUpdate and endUpdate
```

#### 47.8
`HOOK_DEFINE_TRAMPOLINE(EndRender) {`

```text
main thread: the hand-over to the render thread (includes waiting for it)
```

#### 47.9
`HOOK_DEFINE_TRAMPOLINE(RenderWork) {`

```text
render thread: one frame
```

#### 47.10
`uint64_t lastSignature = 0;`

```text
the draw callbacks: logged once and whenever the set changes
```

#### 47.11
`HOOK_DEFINE_INLINE(FinalLoop) {`

```text
DrMan::renderView: before the finalRender loop (x19 = DrMan)
```

## 48. source/debug/fsr_debug_early.inc

#### 48.1
`void LogMemory(const char* when) {`

```text
Debug build only: fsr.cpp includes this inside its anonymous namespace, after its State (debug.hpp)
the process' memory (svcGetInfo): total it may use, and used so far (heap, modules incl. this one's .bss)
```

#### 48.2
`void ProbeReserve(const char* when) {`

```text
nninitStartup leaves 100 MB of the memory heap outside the C heap (AllocateMemoryBlock): how much is still free?
```

#### 48.3
`constinit Diagnostics g_diag{};`

```text
menu diagnostics: hook calls (read and cleared by the menu) and what the last TMAA frame did
```

#### 48.4
`bool g_uniLog = false;`

```text
TMAA probe frame: log TMAA's uniform names, offsets and values
```

#### 48.5
`std::atomic<int> g_sharpLog{0};`

```text
sharpening passes still to log (RequestSharpLog)
```

#### 48.6
`bool g_uniFullPending = false;`

```text
(same hotkey): every uniform value set and every draw's call site from one TMAA render() to the next
```

#### 48.7
`bool g_uniFullPending = false;`

```text
debug_cut_log_frame negative: whole frame log armed
```

#### 48.8
`bool g_uniPostOnly = false;`

```text
the uniform log ends after the sharpening pass (TMAA .. final image only)
```

#### 48.9
`std::atomic<int> g_uniAllState{0};`

```text
1 requested, 2 logging, 0 off
```

#### 48.10
`bool ParseDebugKey(const char* key, const char* value, float f) {`

```text
config.ini keys of the debug build (ParseConfig; config_debug.ini lists them); false: not one of them
```

#### 48.11
`else if (!strcmp(key, "debug_cut_log_frame")) {`

```text
up to 8, comma separated (negative: whole frame)
```

#### 48.12
`else if (!strcmp(key, "debug_probe_frame")) {`

```text
up to 64 event frames: comma separated, a-b/step = a range
```

#### 48.13
`std::atomic<uint32_t> g_sharpCount{0};`

```text
sharpening passes since the last present
```

#### 48.14
`void DebugSharpCount() {`

```text
presents without the game's sharpening pass (the final image another way), logged per run
```

#### 48.15
`bool g_inSharp = false;`

```text
the sharpening pass' vec4 uniforms each frame (logged when they change: cut glitch at 1080p)
```

#### 48.16
`bool g_inBlur = false, g_blurSet = false; float g_blurZ = 0;`

```text
motion blur 'dpch'.z: > 0 from a camera cut on
```

#### 48.17
`void DebugTmaaRenderBegin() {`

```text
TMAA render() begins: the "all uniforms" log steps
```

#### 48.20
`// Reference 48.20`

```text
Logs the game's three ml heaps (ml::WorkRootMem::initialize: product 2200 MB + debug 260 MB from one malloc, graphic
512 MB from a second malloc; sizes from the WorkRootParam built at new 0x9848..0x986C) with mtl::MemManager::getTotalSize /
maxAllocSize and the lowest largest-free value seen. Purpose: find which heap has slack, so 1080p + frame generation
(72 MB more from the C heap; the 512 MB malloc failed -> crash at boot) can take memory from it.
```

#### 48.21
`// Reference 48.21`

```text
Also logs the GLIBPXL pool (the game's render targets; handle via GOT 20.132): size, largest free, lowest seen.
```

#### 48.22
`game::TMAA* g_lastTmaaDbg = nullptr;`

```text
xc3fsr frame trace labels
```

#### 48.23
`if (!game::Ported(game::MemManager_MaxAllocSize)) return;`

```text
xc3fsr: game heaps not ported
```

## 49. source/debug/fsr_debug_frame.inc

#### 49.1
`void LogTexture(const char* name, const NVNtexture* t) {`

```text
Debug build only: fsr.cpp includes this inside its anonymous namespace, before RunFsr (debug.hpp)
------------------------------------------------------------------ diagnostics
```

#### 49.2
`constinit GameTiming g_gameTiming{};`

```text
------------------------------------------------------------------ game TMAA timing
GPU time of the game's own work, measured while the menu is open or profile = 1: TMAA's draw (render() start ->
right after the draw, where FSR's hook runs), its sharpening (renderSharpnessImpl) and all of render() (in mode 3
that includes FSR). A barrier before each timestamp makes it wait for the draws before it.
```

#### 49.3
`void GameTimingBegin(NVNcommandBuffer* cmd) {`

```text
at TMAA render() start: collect the slot written GT_SLOTS frames ago, then reuse it
```

#### 49.4
`void RunMvDebug(game::TMAA* self, NVNcommandBuffer* cmd, const NVNtexture* target, int w, int h) {`

```text
Modes 4 / 5: the game's velocity texture (raw, or decoded like FSR's prepare_inputs) over the frame
```

#### 49.5
`if (s->frames % 60 == 30) {`

```text
values the GPU wrote a few frames ago (camera still: should be the same now)
```

#### 49.6
`bool ProbeFsr(Frame& f, Ubos& u, const void* view, bool reset, const FsrConstants& c, int renderW, int rend...`

```text
probe = 1: this frame's constants + FSR internals the GPU wrote a few frames ago (fsrprobe pass); false: its dispatch failed
```

#### 49.7
`const uint32_t phase = s->frames % 300;`

```text
---- diagnostics: constants of this frame + FSR internals the GPU wrote a few frames ago
```

#### 49.8
`const int px = cfg.probeX >= 0 ? cfg.probeX * renderW / 1280 : renderW / 2 - 8;`

```text
probe_x / probe_y: position in a 1280x720 screenshot (Switch screenshots are always 1280x720), scaled to the render size
```

#### 49.9
`auto solve = [&](int slot, float* out) {`

```text
whole-frame shift estimates (fsrprobe.comp), render pixels, plus mean |cur - prev| (luma / (1 + luma))
```

#### 49.10
`{`

```text
xc3fsr: find the projection (inverse at +1088): print it and every matrix-like 4x4 whose [5] = 1 / inv[5]
```

## 50. source/debug/fsr_debug_hooks.inc

#### 50.1
`HOOK_DEFINE_TRAMPOLINE(HeapAllocate) {`

```text
Debug build only: fsr.cpp includes this at namespace fsr, before its post-processing hooks (debug.hpp)
Failed game heap allocations (debug, needs log = 1): heap (GLIB pool name when it is one), size and alignment, the
first 32. To see which pool runs out before the docked 1080p kill near foliage.
```

#### 50.2
`namespace {`

```text
Failed allocations of the game's C heap (malloc / calloc / realloc / aligned_alloc: where frame generation's and the
module's memory comes from), log = 1, the first 32 (frame generation crash after a cutscene starts: memory?)
```

#### 50.3
`std::atomic<bool> cHeapLogging{false};`

```text
the log itself may allocate: no logging from inside a logged failure
```

#### 50.4
`void LogGlibPools(const char* why) {`

```text
GLIB GPU pool state (debug, log = 1): mtl::MemManager::getMemoryInfo of each pool, raw (its layout isn't known yet:
the first 8 64-bit fields), to see whether a pool runs full before the docked 1080p foliage GPU hang
```

#### 50.5
`#define XC2_VEC4_SETTER(Name, tag) \`

```text
debug (one-frame uniform log): grlib's other vec4 setters (same code as SetF32SetVec4: int / uint / other vec4 types)
```

#### 50.6
`HOOK_DEFINE_TRAMPOLINE(SetMat44) {`

```text
grlib 0x6FD824 (self, offset, 16 floats)
```

#### 50.7
`HOOK_DEFINE_TRAMPOLINE(SetF32Array) {`

```text
grlib 0x6FD974 (self, offset, floats, count)
```

#### 50.8
`void RequestSharpLog() { g_sharpLog.store(2); g_uniAllState.store(1); }`

```text
debug (gpu_trace hotkey ZL + ZR + Right): log the uniforms the next sharpening passes set, with their type
```

#### 50.9
`HOOK_DEFINE_TRAMPOLINE(CaptureRender) {`

```text
debug: ml::DrPixlPostObjCapture (1.0.0 0x8B8994..): the event's screen capture. render (0x7EED8C) runs
renderCaputre (0x7EEDD4, flag 2) and renderDef (0x7EEF58); its buffer is made in 0x7EED3C with the size in s0 / s1
```

#### 50.10
`HOOK_DEFINE_INLINE(PtlBlurCenter) {`

```text
ptlib screen blur effect at 1080p (with the PtlBlur_* patches: divisors 1920/1080, offsets x1.5): its centre (s11, s9)
is in 1280x720 units (640, 360 = middle): scale it to the draw info's 1920x1080 units so the UV centre stays 0.5 and
the quads split at the middle (as at 720p)
```

#### 50.11
`if (logged < 300 && (ctx->S[11] != lastX || ctx->S[9] != lastY || ctx->S[10] != lastS)) {`

```text
each change
```

#### 50.12
`HOOK_DEFINE_INLINE(LayerFilterParams) {`

```text
debug: layer screen-filter parameters (0x833EE8 at 0x833FE4: s0 = layer scale, s1 s2 s4 s5 = view rect, x23 = layer
manager: +1328 / +1332 screen, +864 current render target (0: display), +1292.. viewport in layer units)
```

#### 50.13
`template<int ID> struct LayerSiteBase {`

```text
debug: layer code that reads the layer screen size: logs the frame when a site starts being hit (after 30 idle frames)
```

#### 50.14
`HOOK_DEFINE_INLINE(FogSkipTest) {`

```text
menu Debug (config fog_distance / fog_volume / clouds / effects, 1 = drawn):
distance fog: ml::DrFogMan::calcTbl reads the game's own fog skip (DrMan +7565, ScnRenderDrSysParmAcc::setFogSkip,
events) -> the fog table neutral (far 10000, strength 0; deferred lighting, sky, materials).
volume fog: ml::DrPixlPostMan::render takes its "volume off" path (PostMan +250 bit 0: DrPixlPostObjVolume's light
scattering / height fog not computed nor composited). Only the tested register changes.
clouds: cloud::CloudObjMan::alphaRender (the Cloud Sea, its fog planes and sky clouds) not drawn.
effects: ptlib::ParticleManager::draw (every particle effect: mist / haze billboards, fire, sparks, ...) not drawn.
```

#### 50.15
`static float lastZ = 0; static int cuts = 0;`

```text
debug (gpu_trace + log): the blur switches on at a camera cut: frame dumps of this frame and the next 2,
uniform log of the next (cut glitch at 1080p)
```

#### 50.16
`if (g_uniFullPending) {`

```text
whole-frame log: from now (after this frame's final pass) to the next one's
```

#### 50.19
`void TmaaProbeRecord(game::TMAA* self) {`

```text
TMAA output probe (log_every frames, TMAA drawn): what TMAA writes to pixel object 13 (read by the game's sharpening as
gTDep) and 17, next to the game's depth at the same texels, to learn their encoding
```

#### 50.20
`float SmallFloat(uint32_t bits, int mantissaBits) {`

```text
R11G11B10F texel -> floats (r, g: 6-bit mantissa, b: 5-bit, all 5-bit exponent, no sign)
```

#### 50.21
`void BloomProbeRecord(game::TMAA* self) {`

```text
Bloom probe (bloom_probe = 1): TMAA's bloom around (probe_x, probe_y) of a 1280x720 screenshot, 16 frames in a row
```

#### 50.22
`namespace probe {`

```text
------------------------------------------------------------------ debug: row probe (debug_probe_frame)
For one whole frame after the event frame passes a debug_probe_frame value: after every draw into a color target, one
row (y = 5/16 of the height) and one column (x = 5/16 of the width) of that target are copied to CPU memory, with the
draw's site, target size / format and viewport. Written to xc3fsr/dump/rows_<event frame>.bin once the GPU is done:
where the picture first turns into the tiled 2/3 copy (docked 1080p cut glitch).
```

#### 50.23
`constexpr int P_SLOTS = 1500;`

```text
rows and columns packed at their real size (row w*bpp, then column h*bpp, 256-aligned) into P_BYTES
```

#### 50.24
`constexpr size_t P_BYTES = 160 * 48000, P_ROW_MAX = 1920 * 16, P_STRIDE = P_ROW_MAX;`

```text
P_STRIDE: file write chunk
```

#### 50.25
`int state = 0;`

```text
0 off, 1 armed (starts after this frame's sharpening), 2 recording, 3 waiting for the GPU
```

#### 50.26
`void ProbeFrameEnd() {`

```text
after the game's sharpening pass
```

#### 50.27
`void ProbePoll() {`

```text
every frame: write the file once the GPU is done
```

#### 50.28
`uint32_t hdr[4] = {0x32574F52u, (uint32_t)count, (uint32_t)sizeof(Meta), (uint32_t)data};`

```text
"ROW2": packed
```

#### 50.29
`static uint8_t slotBuf[P_STRIDE];`

```text
the pool's CPU mapping is uncached: fs IPC refuses it as a buffer (kernel 0xD401 -> fs abort, d45 crash) ->
through a normal buffer, one slot at a time
```

#### 50.30
`{`

```text
debug_cut_log_frame: uniform logs (post-processing only) when the event's frame passes these
```

#### 50.31
`const int want = cfg.cutLogFrame[i] < 0 ? -cfg.cutLogFrame[i] : cfg.cutLogFrame[i];`

```text
negative: whole frame
```

#### 50.32
`if (cfg.cutLogFrame[i] < 0) g_uniFullPending = true;`

```text
starts after this frame's sharpening pass
```

#### 50.33
`for (int i = 0; i < 64; i++)`

```text
debug_probe_frame: row probe of the next whole frame
```

#### 50.34
`if (cfg.bloomProbe) {`

```text
the bloom probe replaces the 16-point probe (both copy right after TMAA's draw)
```

#### 50.35
`if (!s->bpLogAt && (s->bpCount > 0 || logFrame)) BloomProbeRecord(self);`

```text
draw skipped: xc3fsr's bloom filter
```

#### 50.36
`{`

```text
debug_hdr_watch: from 300 frames on, N frames of "which game draws read hdr[0] / hdr[1]"
```

#### 50.37
`static bool started = false;`

```text
The game renders, so it's initialized: now the SD card and the config (game's mode stays until then)
```

#### 50.38
`if (!started) {`

```text
config.ini and the log: read at boot (LoadBootConfig)
```

#### 50.39
`if (cfg.skipActive < 0) census::SkipAllSites();`

```text
debug_skip_active: start on site k
```

#### 50.40
`if (cfg.logEvery > 0 && s->frames % cfg.logEvery == 0) {`

```text
leak check: the process' memory over time
```

#### 50.41
`census::OnFrame();`

```text
report every census_frames frames (here, where the frame logs are written: from the present
```

#### 50.42
`}`

```text
hook the census report crashed the game after docking, p86)
```

#### 50.43
`// Reference 50.43`

```text
1080p UI test tool: after layer::LayerShdManager::beginShader (20.119) the floats at +1440 + 4 i whose bit i is set in
mask are replaced by value[i]; written live with sys-botbase (address logged at boot). +1456/+1460 screen, +1488/+1492
layout, +1496..+1504 screen/layout scales, +1508/+1512 NDC factors.
```

#### 50.44
`HOOK_DEFINE_INLINE(LayerEndLinkChild) {`

```text
1080p UI test tool: before updateEndLink calls a linked child (20.122) log the group rect (+420..+426), the child, its size
(+424/+426) and the 2x3 matrix handed to it (info +64), while linkLog (poked live) is > 0.
```

#### 50.45
`void MeshWinLog(int type, exl::hook::InlineCtx* ctx) {`

```text
1080p UI test tool: the 80 uniform floats layer::LayerObjMesh window meshes (9-slice frames with repeated centre tiles)
write, with the object's size (+424/+426), one object per frame while meshLog (poked live) is > 0 (20.123).
```

#### 50.46
`static uint32_t frame = 0, seen = 0, next = 0;   // Reference 50.46`

```text
one log line per frame (many lines from one frame killed the game in XC2): the next-th child call of each frame.
```

#### 50.47
`if (nvnhook::g_rtTrace > 0) {`

```text
xc3fsr: frame trace
```

#### 50.48
`const char* TexLabel(const NVNtexture* t) {`

```text
xc3fsr: texture -> "p<index>" (pixl objects of the last TMAA frame), for the frame trace
```

#### 50.49
`uint32_t ConfigFileHash() {`

```text
hash of config.ini as it is on the SD card now (0: not readable)
```

#### 50.50
`if (s->frames % 180 == 90 && ConfigFileHash() != g_configHash) {`

```text
xc3fsr debug: re-read config.ini when the file changed (menu changes stay otherwise)
```

## 51. source/debug/fsr_debug_keys.inc

#### 51.1
`{"draw_census", KEY_INT, &cfg.drawCensus}, {"census_frames", KEY_INT, &cfg.censusFrames}, {"mv_debug_gain",...`

```text
Debug build only: fsr.cpp includes this inside kKeys (debug.hpp)
config.ini keys of the debug build that "Save to config.ini" writes back (fsr.cpp kKeys)
```

## 52. source/debug/gputrace.cpp

#### 52.1
`#include "gputrace.hpp"`

```text
Debug build only (make DEBUG=1)
```

#### 52.2
`constexpr uint32_t SLOTS = 32768;`

```text
~13 frames of ~2500 draws
```

#### 52.3
`struct State { uint32_t seq; int colorW, colorH, colorFormat, colorCount, depthW, depthH, depthFormat; int ...`

```text
Render state snapshots (ring): a new one when a command buffer's targets / viewport / scissor changed since its
last recorded draw. Sizes are read when the targets are bound (the textures may be gone at dump time).
```

#### 52.4
`constexpr uint32_t STATES = 32768;`

```text
one per draw at worst (the game sets viewports per draw): as many as records
```

#### 52.5
`State* states = nullptr;`

```text
from the game's heap at Init
```

#### 52.6
`struct CmdState { std::atomic<NVNcommandBuffer*> cmd; State cur; uint32_t snap; bool dirty; };`

```text
per command buffer: its entry is only used by the thread recording it; a free entry is claimed atomically
```

#### 52.7
`Rec* recs = nullptr;`

```text
from the game's heap at Init (gpu_trace = 1 only)
```

#### 52.8
`volatile uint64_t* reports = nullptr;`

```text
CPU view: 2 x u64 per slot
```

#### 52.9
`std::atomic<bool> frozen{false};`

```text
Set by the watchdog after 200 ms without GPU progress: no new records, so the ring keeps the work around the hang
(the game keeps recording ~2300 draws per frame while the GPU is stuck: the 32768 slots wrap in ~0.5 s)
```

#### 52.10
`std::atomic<uint32_t> keepFrom{0};`

```text
Oldest record that must survive: the newest finished one (watchdog, every 20 ms). After() records nothing that
would overwrite it, so the work after it (where the GPU is stuck) stays in the ring however fast the game records.
```

#### 52.11
`alignas(16) uint8_t threadStorage[0x1C0];`

```text
nn::os::ThreadType (0x1C0 bytes)
```

#### 52.12
`if (st && st->seq != r.state) st = nullptr;`

```text
overwritten
```

#### 52.13
`uint32_t found[4]; int fc = 0;`

```text
last 4 finished
```

#### 52.14
`for (uint32_t q = k.firstPending; q && q < hi && shown < 8; q++) {`

```text
first 8 unfinished
```

#### 52.15
`void DumpFrame(uint32_t presents) {`

```text
Every draw / dispatch recorded during one present interval (the frame before the last complete one), runs of equal
work (same command buffer, kind, call site, program, render state) on one line with their count: what the frame
draws into (target sizes, viewport, scissor), to compare a wrong picture with a right one (720p vs 1080p).
```

#### 52.16
`uint32_t NewestDone(uint32_t hi) {`

```text
Newest recorded work the GPU has finished (scanning back from the newest; recent work finishes within frames)
```

#### 52.17
`std::atomic<uint32_t> dumpFrom{0}, dumpLeft{0};`

```text
Three triggers, each logs the trace (at most 3 dumps each):
 - presents stop for 0.5 s (CPU or GPU hang that blocks the game's frame loop)
 - the GPU finishes nothing for 0.5 s while work is waiting (a GPU hang the game keeps presenting through: the
   picture alternates between old frames)
 - by hand: hold ZL + ZR and press Up (menu::RawHeld; anything odd on screen): also a full frame dump (DumpFrame)
```

#### 52.18
`if (const uint32_t from = dumpFrom.load()) {`

```text
requested (camera cut): each frame once its present + 2 is reached
```

#### 52.19
`if (left && !leftWas) census::StepSkipSite();`

```text
debug_skip_sites
```

#### 52.20
`const bool down = (held & pad::ZL) && (held & pad::ZR) && (held & pad::Right);`

```text
not Down: ZL + Down opens the module menu
```

#### 52.21
`if (p >= 120) {`

```text
every 20 ms: GPU progress (gpuStill counts 100 ms steps)
```

#### 52.22
`if (gpuStill == 2) frozen.store(true);`

```text
keep the records from the hang on
```

#### 52.23
`if (keep && seq.load(std::memory_order_relaxed) - keep >= SLOTS - 64) return;`

```text
ring full up to the newest finished work
```

## 53. source/debug/log.cpp

#### 53.1
`#include "log.hpp"`

```text
Debug build only (make DEBUG=1): log.txt (config log = 1)
```

#### 53.2
`bool logging = false;`

```text
log.txt open (config log = 1)
```

#### 53.3
`bool off = false;`

```text
config log = 0: lines are dropped
```

#### 53.4
`char early[4096];`

```text
Lines logged before the config is read (the SD card is mounted once the game is up)
```

## 54. source/debug/menu_debug.inc

#### 54.1
`int DebugPageItems(Item* items, fsr::Config& c) {`

```text
Debug build only: menu.cpp includes this inside its anonymous namespace, before Draw (debug.hpp)
the Debug page: what the game draws (fog, clouds, particles)
```

#### 54.2
`template <class Add> void DebugGpuLines(Add&& line_, char* line, size_t lineSize) {`

```text
the menu's GPU-time lines: FSR per pass, the game's TMAA
```

#### 54.3
`{`

```text
the game's own TMAA (any mode)
```

#### 54.4
`template <class Add> void DebugLastLine(Add&& line_, char* line, size_t lineSize, uint32_t frame) {`

```text
what the FSR hook did: calls per 30 frames and the last frame's result
```

#### 54.5
`{`

```text
what the FSR hook did: calls per 30 frames and the last frame's result
```

## 55. source/debug/nvnhook_debug.inc

#### 55.1
`PFNNVNMEMORYPOOLINITIALIZEPROC ownPoolInit = nullptr;`

```text
Debug build only: nvnhook.cpp includes this inside its anonymous namespace, before LoadProcs (debug.hpp)
```

#### 55.2
`PFNNVNMEMORYPOOLINITIALIZEPROC ownPoolInit = nullptr;`

```text
the pool map (below) wraps xc3fsr's own pool creation
```

#### 55.3
`std::atomic<int> debugMessages{0};`

```text
nvn_debug: NVN's debug layer on the game's device, its messages in the log (each message id at most 3 times, 400 in all)
```

#### 55.4
`PFNNVNCOMMANDBUFFERBEGINRECORDINGPROC realBeginRecording = nullptr;`

```text
Submission order log (debug, log = 1, presents 600..607): which submitted command handles carry an FSR dispatch,
relative to the presents (frame generation runs at the present and must come between FSR(N) and FSR(N + 1) on the
GPU queue to share FSR's per-frame memory)
```

#### 55.5
`struct PoolEntry { const NVNmemoryPool* pool; uint64_t gpu, size; uintptr_t caller; uint32_t born, died, fl...`

```text
Memory pool map (debug, log = 1 + gpu_trace = 1): every pool's GPU address range, who made it (main+offset or
xc3fsr's own) and at which presents it was made / finalized. An MMU fault's address is looked up in it: a freed pool
there = something still used memory that was given back; no pool = an address outside every pool.
```

#### 55.6
`PFNNVNMEMORYPOOLFINALIZEPROC realPoolFinalize = nullptr;`

```text
(xc3fsr never finalizes its pools)
```

#### 55.7
`std::atomic<uint64_t> mapTicks{0};`

```text
time in the pool / texture map (debug), logged with a present gap
```

#### 55.8
`typedef const NVNmemoryPool* (*PFNTEXBUILDERPOOL)(const NVNtextureBuilder*);`

```text
Texture map (same switch): every texture's GPU range (its pool's buffer address + offset, storage size), size, format,
creator, made / finalized. Keyed by the NVNtexture object (a re-initialized object keeps its newest texture).
```

#### 55.9
`typedef const NVNmemoryPool* (*PFNTEXBUILDERPOOL)(const NVNtextureBuilder*);`

```text
(nvn.h declares it by value)
```

#### 55.10
`constexpr int TEX_SLOTS = 32768;`

```text
power of 2
```

#### 55.11
`TexEntry* texMap = nullptr;`

```text
game heap, at the first texture (1 MB)
```

#### 55.12
`__attribute__((noinline, optimize("no-omit-frame-pointer"))) void Callers(uint32_t out[3]) {`

```text
main offsets of the callers above the hook (frame-pointer chain), 3 levels
```

#### 55.13
`void LogOverlaps(const TexEntry& e, const char* event) {`

```text
a texture's memory overlapping a live one's (lock held): the GLIB layout vs. the texture's real size
```

#### 55.14
`if (o.gpu == e.gpu && o.size == e.size) continue;`

```text
the same memory as another view of it (not a spill)
```

#### 55.15
`const uint64_t key = ((uint64_t)e.bt[0] << 32 | o.bt[0]) ^ ((uint64_t)e.w << 48 | (uint64_t)o.w << 32 | (ui...`

```text
once per kind of pair (event, both creators, both sizes)
```

#### 55.16
`return nullptr;`

```text
full
```

#### 55.17
`const MapTimer _;`

```text
(C++26 placeholder: only its lifetime matters)
```

#### 55.18
`const MapTimer _;`

```text
(C++26 placeholder: only its lifetime matters)
```

#### 55.19
`Callers(e->bt);`

```text
now: who finalizes it
```

#### 55.20
`void TexLines(uint64_t lo, uint64_t hi) {`

```text
textures over [lo, hi) (lock held)
```

#### 55.21
`for (int i = 0; i < poolCount; i++) {`

```text
a pool may have more GPU views after its buffer range (the gap after GLIBPXL is exactly 2 x its size): the
address as offset in view k = 1..3 of each pool
```

#### 55.22
`XLOG("  all pools by GPU address:\n");`

```text
every pool, by GPU address
```

#### 55.23
`PFNNVNPROGRAMSETSHADERSPROC realSetShaders = nullptr;`

```text
the game's programs: their shaders for shaderdump (dump_tmaa_shader)
```

#### 55.24
`void CheckQueueError(NVNqueue* queue, uint32_t present) {`

```text
A GPU error on the present queue (MMU fault, engine exception, timeout...), logged when it first shows: NVN reports
it here before the game dies without a crash report. The info's first fields (MMU fault: the faulting address).
```

#### 55.25
`void DebugPresentGap(uint32_t n) {`

```text
log = 1: a long time between two presents (loading pause), and how much of it was spent waiting in our code
```

#### 55.26
`PFNNVNGENERICFUNCPTRPROC DebugProcHook(const char* name, PFNNVNGENERICFUNCPTRPROC real) {`

```text
nvnDeviceGetProcAddress: the debug build's hooks (order log, pool / texture map, shader dump), nullptr: none
```

## 56. source/debug/nvnhook_debug_api.inc

#### 56.1
`const void* GpuToCpu(uint64_t gpu, size_t* bytesLeft) {`

```text
Debug build only: nvnhook.cpp includes this at namespace nvnhook (debug.hpp)
```

## 57. source/debug/shaderdump.cpp

#### 57.1
`#include "shaderdump.hpp"`

```text
Debug build only (make DEBUG=1)
```

#### 57.2
`constexpr uint32_t CONTROL_MAGIC = 0x98761234;`

```text
first word of an NVN (glslc) control section
```

#### 57.3
`constexpr size_t CONTROL_SIZE_OFFSET = 0x20;`

```text
its total size (u32)
```

#### 57.4
`__attribute__((noinline, optimize("no-omit-frame-pointer"))) bool FromTmaa() {`

```text
a return address inside DrPixlPostObjTMAA::render .. renderTMAA (up the frame-pointer chain)
```

## 60. tools/make_font.py

#### 60.1
`import sys`

```text
make_font.py <out.hpp> [W H size] (also writes menu_font.glyphs next to it): WxH anti-aliased glyphs (ASCII 32..126) from DejaVu Sans Mono for the in-game menu.
Default 11x22 at 18 px (ascent 17 + descent 5 = 22): between the old 8x16 (too small on the TV) and it doubled
```

#### 60.2
`import os`

```text
the glyphs as raw bytes next to the header (menu_font.glyphs), which compiles them in with #embed
```

## 61. dev/notes.py

#### 61.1
`import io, os, re, sys, tokenize`

```text
notes.py: the source comments live in docs/SOURCE_NOTES.md; the code keeps "Reference <chapter>.<note>" in their place.
  notes.py extract            one-time: move every comment of the files below into the document (done for p322)
  notes.py check              every Reference in the files is in the document and every note is referenced once
  notes.py next <file>        the next free reference of a file (for a new comment: add the note to the document too)
  notes.py ref <file> <n>     "<chapter>.<n>" of a file (the manifest / font generators use it)
Chapters: one per file, in FILES order (a new file gets the next chapter at the end of the document).
```

#### 61.2
`def cpp_comments(src):`

```text
------------------------------------------------------------------ C++ comments
```

#### 61.3
`k = i - 1`

```text
digit separator (50'000, 0x1'0000): inside a number token
```

#### 61.4
`items = []`

```text
(first line, last line, start, end, kind, full)
```

#### 61.5
`groups = []`

```text
groups: full-line comments on consecutive lines become one note
```

#### 61.6
`notes, edits = [], []`

```text
edits: (start, end, replacement)
```

#### 61.7
`text = re.sub(r'\s*\\$', '', text)`

```text
a line continuation is code, not text
```

#### 61.8
`if g[0][5]:`

```text
whole lines: the next code line is the anchor
```

#### 61.9
`def process_py(src, chapter):`

```text
------------------------------------------------------------------ Python comments
```

#### 61.10
`def process_ini(src, chapter):`

```text
------------------------------------------------------------------ ini comments (whole lines)
```

#### 61.11
`HEADER = '''# xc3fsr source notes`

```text
------------------------------------------------------------------ document
```

#### 61.12
`if '"' not in line:`

```text
a comment without a reference (strings with // are rare: only flagged, checked by hand)
```

#### 61.13
`if f.endswith('.py'):`

```text
only comments (a generator writes "Reference" into its output's text)
```

## 62. tools/pack_shaders.py

#### 62.1
`import os, struct, sys, zlib`

```text
pack_shaders.py <shaders dir> <out shaders.pak>: all compiled shaders (<dir>/*.bin, <dir>/fg/*.bin) in one file that
xc3fsr loads instead of the loose files (fsr.cpp LoadShaderPak). No names inside: an index sorted by the FNV-1a 32 hash of
each shader's key, "<name><suffix>" as the manifests name it ("luma_pyramid.code.bin", "fg/ffx_..._pass.control.bin"),
searched by binary search.
  header  16 B: 'XSPK', version 2, entry count, 0
  index   16 B per entry, ascending hash: key hash, data offset, size, CRC32
  data    each file, 256-byte aligned
```

#### 62.2
`MAGIC, VERSION, ALIGN = 0x4B505358, 2, 0x100`

```text
'XSPK'
```

## 65. source/program/shader_names.hpp

#### 65.1
`#include "debug.hpp"`

```text
A shader pass's name for logs and the debug build's loose-file loading. The release build has no names: its shaders are
found in shaders.pak by the FNV-1a 32 hash of "<name><suffix>" alone (shaders_manifest.hpp / fg_shaders_manifest.hpp),
and PassName / FgPassName return "". The debug build: debug/shader_names.cpp.
```

## 66. source/debug/shader_names.cpp

#### 66.1
`#include "shader_names.hpp"`

```text
Debug build only: the passes' names come from dev/shader_names.hpp (private, not in the published source) when it is
there; without it "pass N" / "fg pass N".
```

#### 66.2
`const char* Numbered(char (*store)[16], int count, const char* kind, int pass) {`

```text
"<kind> <index>", formatted once per pass
```

## 67. source/debug/fsr_debug_shaders.inc

#### 67.1
`bool LoadLooseShader(const char* name, const char* suffix, uint8_t* dst, uint32_t bytes, uint32_t crc) {`

```text
Debug build only: without shaders.pak, the shader from XC3FSR_SD_DIR/shaders/<name><suffix> (needs the names of
dev/shader_names.hpp), exactly `bytes` long with CRC32 `crc`. The release build reads shaders.pak only.
```

## 68. dev/gen_manifests.py

#### 68.1
`import os, re, sys, zlib`

```text
gen_manifests.py [shaders dir]: source/program/shaders_manifest.hpp and fg_shaders_manifest.hpp from the compiled shaders
(default: shaders/) and the pass names of dev/shader_names.hpp (kPassNames in PassId order, kFgPassNames in FgPassId
order): per pass the FNV-1a 32 hash of "<name>.code.bin" / "<name>.control.bin" (shaders.pak's lookup key,
tools/pack_shaders.py), size and CRC32, so the published source has the hashes only. Run it whenever the shaders change
(mkpkg.sh does). Private (dev/), like the names.
```

#### 68.2
`src = open(os.path.join(ROOT, 'dev', 'shader_names.hpp')).read()`

```text
the names of one table in order; entries inside "#ifdef XC3FSR_DEBUG" (the debug build's passes, at the end) keep that
#ifdef in the manifest
```

## 69. dev/make_public.py

#### 69.1
`import os, re, shutil, sys`

```text
make_public.py <out dir>: the published source, release only. Copies the project without dev/, source/debug,
config_debug.ini and shaders; in source/program removes every #ifdef XC3FSR_DEBUG part (keeps #ifndef / #else ones),
every XDBG(...) and XLOG(...), folds XC3FSR_DEBUG_BUILD, drops the headers that are empty then (debug.hpp, census.hpp,
shader_names.hpp, ...) and the DEBUG option of the Makefile / common.mk and README. mkpkg.sh builds the result and checks
it against the private release build.
```

#### 69.2
`def skip_literal(s, i):`

```text
the end of a string / char literal (digit separators are not), raw string or comment starting at i, None if none starts there
```

#### 69.3
`def match_paren(s, i):`

```text
the ")" matching the "(" at s[i], skipping literals and comments
```

#### 69.4
`def find_calls(s, name):`

```text
every call name(...) as (start, end after ")")
```

#### 69.5
`def strip_ifdefs(text):`

```text
#ifdef XC3FSR_DEBUG parts out, #ifndef XC3FSR_DEBUG / #else parts in (their directives dropped); other conditionals untouched
```

#### 69.6
`def remove_calls(s, name):`

```text
A call removed with its ";". An XLOG that is the whole body of an if / else / for becomes {} (the condition stays: it may
have side effects); a removed spot is marked so that tidy() can drop the line it leaves empty.
```

#### 69.7
`def drop_empty_ifs(s):`

```text
"if (cond) {}" without else whose condition has no call, assignment or ++ / -- is dropped entirely
```

#### 69.8
`def tidy(s):`

```text
lines left empty by a removal go (with the Reference line above them), runs of blank lines become one
```

#### 69.9
`return None   # Reference 69.9`

```text
nothing left (only #pragma once / includes / comments), or the debug-only pass names: the file is not published. Any
"if (...) {}" / "else {}" still left is reported: its log-only logic belongs in XDBG(...) in the private source.
```

#### 69.10
`s = re.sub(r'(?m)^.*XC3FSR_DEBUG_(VALUE|ARRAY).*$', '\x00', s)`

```text
fsr::Config's debug settings (and their macros): no release code reads them
```

#### 69.11
`if path.endswith('nvn_procs.hpp'):`

```text
the NVN function list without its debug part: one XC3FSR_NVN_PROCS
```

#### 69.12
`s = re.sub(r'(?m)^#define \x00? ?\(\(void\)0\)[ \t]*\n?', '', s)`

```text
log.hpp: the release XLOG define is gone with the XLOG lines; drop what is left of it
```

#### 69.13
`mk = re.sub(r'# `make DEBUG=1`: its own elf[^\n]*\nifeq \(\$\(DEBUG\),1\)\n[^\n]*\n[^\n]*\nendif\n\n?', '', mk)`

```text
Makefile: drop the debug name / folder block, and keep only the release branch (-g0) of the debug flags block, so the
public source builds the identical module (same GNU build id) as the full source
```

## 70. source/program/release.hpp

#### 70.1
`#define XC3FSR_VERSION "1.0.0"`

```text
the version shown on the title screen (menu.cpp): mkpkg.sh writes it from the package number, pNNN -> 0.<NNN / 100>.<NNN % 100>
(user: p330 = 0.3.30)
```

## 71. source/program/xc3.cpp

#### 71.1
`#include "lib.hpp"`

```text
XC3 3.0.0: checkerboard (ColReduction) off and the FSR render size. Ported from xc3probe (see work/NOTES.md):
- ColReduction off: settings [[0x1BA4CB0]+112]+27078 and postparm +0x2096 -> 0
- TMAA mode 3 (new upscale, 2 x render output, overflows its slot -> GPU MMU fault) -> classic TMAA mode 0 (0xF554BC, 0xF55FF0)
- render-target slot plan base 1280x720 -> 1920x1088 (0xF66178), RT heap +256 MB (0xE999B0), heap C +256 MB (0x111A8)
- render size: 0xF55B80(postparm, &mainW, &mainH, &renderW, &renderH) scales main from base (= final = display);
  with FSR main is set to the configured render height, classic TMAA / FSR upscale main -> final.
```

#### 71.2
`constexpr uintptr_t SettingsHolder = 0x1BA4CB0;`

```text
qword: DrMan; +112 settings struct
```

#### 71.3
`constexpr uintptr_t SettingsLoad = 0xED1FDC;`

```text
holder
```

#### 71.4
`constexpr uintptr_t TmaaModeInitSite = 0xF554BC;`

```text
str w8, [x19, #0x22bc]
```

#### 71.5
`constexpr uintptr_t TmaaModeFrameSite = 0xF55FF0;`

```text
after bl 0xE99B8C (w0 = new upscale wanted)
```

#### 71.6
`constexpr uintptr_t RtSlotPlanCall = 0xF66178;`

```text
bl 0xF661FC(plan, w1 1280, w2 720)
```

#### 71.7
`constexpr uintptr_t RtHeapSizeSite = 0xE999B0;`

```text
x10 hi = render-target heap size
```

#### 71.8
`constexpr uintptr_t GfxHeapSizeSite = 0x111A8;`

```text
w8 = heap C size
```

#### 71.9
`uint32_t RtHeapExtraMB = 32, GfxHeapExtraMB = 32;`

```text
Render-target heap / heap C growth: +32 MB for xc3fsr's display-size post targets (end of the RT pool), +256 MB more only when
the render-target slot plan needs a 1920x1088 base (render heights above 720: dynres_docked_max > 720, or the game's TMAA
without FSR docked). The plan base = the largest render size (vanilla 1280x720 = 276 MB, 1920x1088 = 504 MB).
```

#### 71.10
`bool CbOff() { return !fsr::CheckerboardBoot(); }`

```text
boot value (a menu change applies after a restart)
```

#### 71.11
`void WantedSize(int baseW, int baseH, int* w, int* h) {`

```text
main = render size; base = final = display (1920x1080 docked, 1280x720 handheld). Called when the sizes change.
The render size for this base: FSR: dynamic resolution's height (or the range's top), at most the planned size; the game's TMAA:
the base itself, at most the planned size (the plan may be 1280x720: then docked TMAA upscales 1280x720 itself).
```

#### 71.12
`HOOK_DEFINE_TRAMPOLINE(MainSize) {`

```text
main = render size; base = final = display (1920x1080 docked, 1280x720 handheld). Called when the sizes change.
```

#### 71.13
`*mainW = w; *mainH = h; *renderW = w; *renderH = h;`

```text
3D + post at the render size; xc3fsr swaps in display-size post targets
```

#### 71.14
`HOOK_DEFINE_TRAMPOLINE(CalcReduction) {`

```text
calcReductionBuffer 0xF556FC(postparm, dr, 1, baseW, baseH, force) -> true = the sizes change (beginSetup then sets main = base,
0xF55B80 (MainSize) and remakes the post objects). Also true when xc3fsr's wanted render size differs from the current one.
```

#### 71.15
`uint8_t* p = static_cast<uint8_t*>(pp);`

```text
as the game's own size change: stage 1 now (+8416), 2 more staged frames (+8420): the pixel objects are remade over 3 frames
```

#### 71.16
`constexpr uintptr_t PostTargetsFn = 0xF5A0D8;`

```text
0xF5A0D8(post, ?, mainW, mainH, renderW, renderH): makes the pixel objects 0..19 at renderW/H x factor (only #12 at main) and the
post-processing targets. With FSR the 3D renders at renderW/H, but everything after TMAA must be at main: make them all at main;
the 3D passes draw the render-size region of them (as with dynamic resolution).
```

#### 71.17
`namespace {`

```text
Cutscenes: byte [0x1BA2DD8] != 0 while the cutscene player (ctor 0xD15E64 / dtor 0xD1608C) exists. The title screen is a
cutscene too (as in xc1fsr / xc2fsr: by design). Frame = game frames (30 FPS steps) since the player was created.
```

#### 71.18
`namespace {`

```text
FPSLocker's ether fix: at 0x67360 (ldr x21, [x0]) the object's +0x214 frame time must stay 1/30 above 30 FPS (else crash)
```

#### 71.19
`namespace {`

```text
Main thread job wait (0x1281904): nn::os::YieldThread at 0x1281AC4, then it polls the job queue again -> core 0 at 100 %
while it waits for the worker / render threads (gdb, title: MainThread in that yield in 5 of 5 samples). Sleep 50 us per
poll instead (xc1fsr WorkCpuSyncPolled).
```

#### 71.20
`namespace {`

```text
event requests (dispatcher 0x3A47D0(mgr, req)): log to learn the layout (name / id / type) for cutscene categories
```

#### 71.21
`constexpr uintptr_t EventReport = 0x1B8D838;`

```text
qword: +476 kind (198 EV, 200 FEV), +480 event id (play report "event_completed")
```

#### 71.22
`namespace {`

```text
Event category (bdat field +15 of the event tables 198..202 (+11 for 202), getter 0x3FA950(game, {u32 table, u16 row})):
the game itself treats 3 and 4 together (0x3BB3DC), like XC2's directed cutscene types. [0x1B8D838] +476/+480 = the running
event's table / row (set at event start by 0x3262F8, cleared at the end).
```

#### 71.23
`if (table < 198 || table > 202 || !row || !g_evGame) return 4;`

```text
title screen / not yet known: locked (by design)
```

#### 71.24
`#ifdef XC3FSR_DEBUG`

```text
Videos (movie/*.webm): player object 0x3EE54(player, ?, path, flag) opens one; player +376 = the open stream (0 = none),
+364 state. While a video is on screen FSR stays off (no depth / motion / jitter to match the picture).
```

#### 71.25
`HOOK_DEFINE_TRAMPOLINE(BlurPassRun) {`

```text
0xF84D84: the velocity blur's passes actually running
```

#### 71.26
`namespace {`

```text
---- Display-size post-processing (FSR on HDR at TMAA) ----
The game runs 3D and post at the render size; the final pass 0xF7B9F4 upscales to the display. pixl 14 (TMAA colour copy ->
bloom composite -> tonemap input) and pixl 1 (tonemap output, final pass input; also a G-buffer target before TMAA) are swapped
in the PixlMan object table ([pm+5840], 3 slots of 8 bytes per index + the post chain's pointers) for display-size objects of
our own between TMAA and the end of the final pass. FSR writes its upscaled HDR into our pixl 14.
```

#### 71.27
`constexpr uintptr_t RtSlotPlanRet = 0xF6617C;`

```text
w0 = slot plan size (bytes)
```

#### 71.28
`constexpr uintptr_t PixlAlloc = 0x128C990;`

```text
bytes, &heap id, 0, 0
```

#### 71.29
`constexpr uintptr_t PixlCtor = 0xE9A9A8;`

```text
obj
```

#### 71.30
`constexpr uintptr_t PixlSetup = 0xE9AF38;`

```text
(obj, format id, 1, slot offset, w, h): texture at RT pool slot base + offset
```

#### 71.31
`constexpr uintptr_t PixlFormats = 0x1BA4E80;`

```text
int[20]: format id per pixl index
```

#### 71.32
`constexpr uintptr_t GrlibCtx = 0x1B71940;`

```text
+0x1E10 slot base
```

#### 71.33
`constexpr size_t ObjTableSpan = 704;`

```text
bytes of [pm+5840] scanned for the objects to swap
```

#### 71.34
`struct Big { void* obj = nullptr; void* orig = nullptr; int w = 0, h = 0; } g_big[2];`

```text
[0] pixl 14, [1] pixl 1
```

#### 71.35
`constexpr uintptr_t SetPostColor = 0xF64BAC;`

```text
0xF64BAC(pm, obj): post chain colour = obj ([pm+5840]+488/+496); TMAA passes the pixl 14 object it fetched before its draw
```

#### 71.36
`bool PreparePostTargets(void* drMan, int w, int h) {`

```text
Big objects at the display size (final size); (re)made when that changes. false: not available (FSR then stays at render size).
```

#### 71.37
`const uint32_t slot = (uint32_t)(poolBytes - base - 0x2000000u) + (uint32_t)i * 0x1000000u;`

```text
the last 32 MB of the render-target pool (16 MB each; something is placed right after the slot plan)
```

#### 71.38
`void SwapPostTargets(void* pm, void* orig14, void* orig1) {`

```text
After TMAA (in the render command order): every pointer to the original pixl 14 / 1 objects in the table -> ours.
```

#### 71.39
`void RestorePostTargets() {`

```text
After the final pass (and as a safety at the next TMAA): every pointer to ours -> the originals.
```

#### 71.40
`namespace {`

```text
Depth of field reads its depth from pixl 12, written only by the game's TMAA draw. Its object (post manager +0x60) exists only while
the depth of field is on. +8343 of the postparm: the colour grading's depth variant (DEP), same texture.
```

#### 71.41
`constexpr uintptr_t PostChainFn = 0xF64330;`

```text
(post manager): everything from TMAA to the final pass
```

#### 71.42
`RtSlotPlanDone::InstallAtOffset(RtSlotPlanRet);`

```text
PostTargets::InstallAtOffset(PostTargetsFn);   // try 1 (all pixl objects at main): broken, see NOTES
```

## 72. source/program/xc3.hpp

#### 72.1
`namespace xc3 {`

```text
XC3-only hooks: checkerboard (ColReduction) off, render-target layout for full-size buffers, FSR render size.
```

#### 72.2
`void OnBeginSetup();`

```text
every DrMan beginSetup (before the game's)
```

#### 72.3
`void Install();`

```text
exl_main: hooks that must be in place before the game's graphics init
```

#### 72.4
`bool VideoPlaying();`

```text
a pre-rendered video is open (FSR off)
```

#### 72.5
`bool CutsceneActive();`

```text
real-time cutscene, video or title screen
```

#### 72.6
`int CutsceneCategory();`

```text
event type of the running event (3/4 = directed cutscenes, locked to 30 FPS); title = 4
```

#### 72.7
`bool PreparePostTargets(void* drMan, int w, int h);`

```text
display-size pixl 14 / 1 objects
```

#### 72.8
`bool TmaaDepthNeeded();`

```text
the game's TMAA draw must run (depth of field reads its depth output)
```
