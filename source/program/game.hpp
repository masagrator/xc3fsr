#pragma once
// Reference 20.145
#include <cstdint>
#include <cstddef>
#include "nvn/nvn.h"

namespace game {
    constexpr bool IsXc3 = true;

    // Reference 20.146
    constexpr uintptr_t TMAA_Render         = 0xF7AFE4;   // Reference 20.147
    constexpr uintptr_t TMAA_RenderTMAA     = 0xF7B0E4;
    constexpr uintptr_t TMAA_RenderSharpness= 0xF7B9F4;   // Reference 20.148
#ifndef XC3FSR_FINAL_PASS
#define XC3FSR_FINAL_PASS 0
#endif
    constexpr bool FsrInFinalPass = XC3FSR_FINAL_PASS;   // Reference 20.149
    constexpr uintptr_t Grlib_DrawIndexed = 0xEAD0F4;      // Reference 20.150
    constexpr uintptr_t Grlib_GetUniformBlockValOfs = 0xEA62E0, Grlib_SetF32SetVec4 = 0xEA5B80, Grlib_SetF32SetVec4Array = 0xEA5BD8;
    constexpr bool UniformOfsHasSize = true;               // Reference 20.151
    constexpr uintptr_t TMAA_RenderTMAA_AfterDraw = 0xF7B958;   // Reference 20.152
    constexpr int TmaaObj_Reg = 27;                         // Reference 20.153
    constexpr size_t TmaaParm_ColorCopyOut = 389;          // Reference 20.154
    constexpr int TmaaParm_Reg = 20;
    constexpr uintptr_t PixlMan_GetPixlObj          = 0xF58D14;
    constexpr uintptr_t PixlMan_GetDepthObj         = 0xF58D6C;
    constexpr uintptr_t PixlMan_GetResponsiveAAMask = 0xF5F620;
    constexpr uintptr_t PixlMan_GetDeactivePixlObj  = 0xF65D04;   // Reference 20.155
    constexpr uintptr_t PixlMan_ChangeHDRBuff       = 0;

    constexpr uintptr_t ViewWork_Begin_TmaaOnCheck = 0xEB89AC;   // Reference 20.156
    constexpr uintptr_t PostParm_GetTMAASharpness = 0xF56A34;   // Reference 20.157

    constexpr uintptr_t GrlibContextPtr = 0x1B71940;
    constexpr size_t    GrlibCtx_CommandBuffer = 0x10E0;
    constexpr uintptr_t TmaaParity = 0x1BA4CBC;

    // Reference 20.158
    constexpr int PIXL_VELOCITY   = 3;    // Reference 20.159
    constexpr int PIXL_ETC        = 1;
    constexpr int PIXL_HDR        = 5;    // Reference 20.160
    constexpr int PIXL_BLOOM      = -1;   // Reference 20.161
    constexpr int PIXL_DEPTH_OUT  = 12;   // Reference 20.162
    constexpr int PIXL_COLOR_COPY = 14;
    constexpr int PIXL_VEL_LEN    = 16;   // Reference 20.163

    struct DrPixlRenderTarget;
    struct TMAA {
        void* drMan;
        void* pixlMan;                    // Reference 20.164
        uint8_t _10[0x8];
        uint32_t flags;                   // Reference 20.165
        uint32_t _1c;
        DrPixlRenderTarget* hdr[2];       // Reference 20.166
        DrPixlRenderTarget* bloom[2];     // Reference 20.167
    };
    static_assert(offsetof(TMAA, hdr) == 0x20 && offsetof(TMAA, bloom) == 0x30);
    constexpr bool HasTmaaBloom = false;

    constexpr size_t DrMan_PixlMan  = 120;
    constexpr size_t DrMan_ViewObj  = 2648;   // Reference 20.168
    constexpr size_t View_Jitter    = 3392;   // Reference 20.169
    constexpr size_t View_Near      = 1352;
    constexpr size_t View_Far       = 1356;
    constexpr size_t View_Projection = 384;   // Reference 20.170
    constexpr size_t PixlRT_TexBuff = 0x70;
    constexpr size_t TexBuff_Texture = 0x18;
    constexpr size_t PixlRT_Width = 164, PixlRT_Height = 168;
    constexpr size_t DepthObj_TexBuff = 296;

    constexpr uintptr_t DrMan_BeginSetup = 0xED561C;
    constexpr uintptr_t DrMan_SizesInit = 0;
    constexpr size_t DrMan_Sizes = 0xA90;
    struct ViewSizes { uint8_t _0[0x18]; int32_t mainW, mainH, finalW, finalH, baseW, baseH, mainPixels, renderW, renderH, renderPixels; };   // Reference 20.171
    static_assert(offsetof(ViewSizes, mainW) == 0x18 && offsetof(ViewSizes, mainPixels) == 0x30);
    inline ViewSizes* Sizes(void* drMan) { return drMan ? *reinterpret_cast<ViewSizes**>((uint8_t*)drMan + DrMan_Sizes) : nullptr; }

    // Reference 20.172
    constexpr uintptr_t DrCalcGpuCost_Update = 0xEB7984, GpuCost_InputSite = 0xEB7A7C;
    constexpr size_t GpuCost_Enabled = 0x0, GpuCost_MaxX = 28, GpuCost_MaxY = 32, GpuCost_MinX = 36, GpuCost_MinY = 40,
                     GpuCost_ScaleX = 44, GpuCost_ScaleY = 48, GpuCost_Level = 64;
    constexpr uintptr_t DrMan_Get = 0xED3C24;
    constexpr size_t DrMan_Docked = 18880;
    constexpr uintptr_t DrMan_SpeedStoreA = 0, DrMan_SpeedStoreB = 0;
    void* DrManInstance();

    constexpr uintptr_t Display_Width = 0, Display_Height = 0;
    constexpr uintptr_t Viewport_AfterStore = 0;
    constexpr size_t Viewport_Ctx_Size = 0;
    constexpr uintptr_t Screen_Width = 0, Screen_Height = 0;
    constexpr uintptr_t PixlMem_RootWidthCalls[] = {0, 0}, PixlMem_RootHeightCalls[] = {0, 0};
    constexpr uintptr_t MotionBlur2_Render = 0xF61A18;   // Reference 20.173
    constexpr uintptr_t LayerRect_LoadW = 0, LayerRect_LoadH = 0;
    constexpr uintptr_t LayerGrp_EndLinkInvScale = 0;
    constexpr uint32_t LayerGrp_EndLinkInvScale_One = 0;
    constexpr uintptr_t GrlibState_SetViewport = 0, GrlibState_GetMainRenderTarget = 0, GrlibState_EndRegisterTarget = 0;
    constexpr uintptr_t GrlibState_Got = 0;
    constexpr size_t GrlibState_Color0 = 0, GrlibTarget_ColorRef = 0;
    constexpr uintptr_t LayerMesh_WinHeightNdc = 0;
    constexpr uint32_t LayerMesh_WinHeightNdc_One = 0;
    constexpr uintptr_t LayerGsBlur_UvStored = 0;
    constexpr uintptr_t DrPixl_CaptureMainUvSet = 0;
    constexpr uintptr_t LayerGrp_EndLinkChildCall = 0;
    constexpr uintptr_t LayerMesh_WinHeightEnd = 0, LayerMesh_WinGaXEnd = 0, LayerMesh_WinGaYEnd = 0;
    constexpr uint32_t LayerRect_LoadW_Layout = 0, LayerRect_LoadH_Layout = 0;
    constexpr uintptr_t Heap_Allocate = 0;
    constexpr uintptr_t MemManager_GetMemoryInfo = 0;
    constexpr uintptr_t NnMain = 0xE912E0;
    constexpr uintptr_t WorkRoot_DebugMemSize = 0;      // Reference 20.174
    constexpr uint32_t WorkRoot_DebugMemSize_Small = 0;
    constexpr uintptr_t WorkRoot_GraphicMemSize = 0, Glib_PxlPoolSize = 0;   // Reference 20.175
    constexpr uint32_t WorkRoot_GraphicMemSize_Grown = 0, Glib_PxlPoolSize_Grown = 0;
    constexpr uintptr_t Grlib_PxlHandle_Got = 0;
    constexpr uintptr_t Tmaa_SharpnessDrawRet = 0;

    constexpr uintptr_t PresentInterval = 0x1B43DB0, PresentIntervalApplied = 0x1B43DB4;   // Reference 20.176
    constexpr uintptr_t TitleMenu_Update = 0xD36244;   // Reference 20.183
    constexpr uintptr_t DevGraph_GetFrameSyncSec = 0, FrameSec = 0;
    constexpr uintptr_t GameEvent_Instance = 0, GameEvent_CurrentId = 0, DataEvent_GetEventType = 0;
    uint32_t CurrentEventId();
    int EventCategory(uint32_t id);
    constexpr uintptr_t Framework_BeginFrameTail = 0, Framework_UpdateInfo = 0;
    constexpr uintptr_t NvnBootstrapLoaderSlot = 0x1B47A10;
    constexpr uintptr_t FrameStep = 0;
    constexpr uintptr_t SpeedObjA = 0, SpeedObjA_Step = 0;
    constexpr uintptr_t SpeedObjB = 0x1BA2DD0, SpeedObjB_Step = 128;   // Reference 20.177
    constexpr bool NativeVariableStep = true;
    constexpr uintptr_t EffectSpeedStore = 0;
    constexpr uintptr_t Efx_FrameStep = 0x2B7A4;   // Reference 20.142
    constexpr uintptr_t Event_EndMargin = 0x339984;   // Reference 20.143
    constexpr uintptr_t Doc_FixedStepTest = 0xF3F4, Event_MotionSpeedDiv = 0x3EE878;   // Reference 20.144
    constexpr uintptr_t QteFactor = 0;
    constexpr uintptr_t MenuWaitStoreA = 0, MenuWaitStoreB = 0;
    constexpr uintptr_t WindStepMul = 0;
    constexpr uintptr_t CameraStickRotate = 0;
    // Reference 20.178
    constexpr uintptr_t DrBudgetUse = 0x1250174, DrObject = 0x1BA4F08;
    constexpr uintptr_t DrMeasured = 0;
    constexpr uintptr_t EventManagerInstance = 0;
    constexpr uintptr_t CsEvent_OnEnter = 0, CsEvent_OnLeave = 0, ScriptEvent_OnEnter = 0, ScriptEvent_OnLeave = 0;
    constexpr int CsEvent_Category = 4, ScriptEvent_Category = 2;
    constexpr uintptr_t LayerShd_BeginShader = 0;
    constexpr uintptr_t RtmSeq_PlayFrameSec = 0;
    constexpr uintptr_t Movie_Open = 0, Movie_Close = 0, Movie_IsPlaying = 0;
    constexpr uintptr_t UiInput_UpdateEvents = 0;
    constexpr uintptr_t Cc_StuckCountAdd = 0;
    constexpr uintptr_t DrMan_SunTimeEaseMul = 0;
    constexpr uintptr_t DrEnvTime_BlendRateStore = 0;
    constexpr size_t DrMan_FrameSpeed = 0;
    constexpr uintptr_t EnvColi_ZoneBlendStore = 0;
    constexpr uintptr_t EnvColi_WeatherBlendStores[] = {0, 0};
    constexpr int Cc_Dt = 0;
    constexpr size_t RtmSeq_PlaySec = 0;
    constexpr uintptr_t SeqTitle_OnEnter = 0, SeqTitle_OnLeave = 0, SeqTitle_PlayEvent = 0, SeqTitle_OpenTitle = 0, SeqTitle_SetupEventTheater2 = 0;
    constexpr uintptr_t EventFrameMan_Got = 0;
    constexpr size_t EventFrameMan_Frame = 0;
    constexpr uintptr_t EventManager_Flags = 0;
    constexpr uintptr_t Main_AlignedAlloc = 0x11590;   // Reference 20.179
    constexpr uintptr_t Main_Malloc = 0x112B0;
    constexpr uintptr_t Main_Calloc = 0x11390;
    constexpr uintptr_t Main_Realloc = 0;
    constexpr uintptr_t Main_CHeapAllocator = 0;
    constexpr uintptr_t MlMem_Handles = 0, MemManager_MaxAllocSize = 0, MemManager_TotalSize = 0;
    struct GlibPool { const char* name; uintptr_t got; };
    constexpr GlibPool kGlibPools[] = {{"none", 0}};
    constexpr uintptr_t ViLayer_Adrp = 0, ViLayer_Load = 0, ViLayer_Store = 0;
    constexpr uint32_t ViLayer_Inst[3] = {0, 0, 0};

    constexpr uintptr_t RenderSyncLimit = 0x1250760;   // Reference 20.180
    constexpr int RenderSyncLimit_Reg = 3;
    constexpr uintptr_t WorkCpuSyncPolled = 0;
    constexpr uintptr_t WorkRoot_SetThreadRender = 0;
    constexpr uintptr_t RunSingle_ThreadRenderRead = 0;
    constexpr uintptr_t RunSingle_BeginUpdateCall = 0;
    constexpr uintptr_t DrMan_End = 0;
    constexpr uintptr_t FogMan_CalcTbl_SkipTest = 0, PostMan_Render_VolumeTest = 0;
    constexpr uintptr_t CloudObjMan_AlphaRender = 0, ParticleManager_Draw = 0;
    constexpr uintptr_t MenuFade_DispLoading = 0;

    constexpr uintptr_t WorkCpu_BeginUpdate = 0, WorkCpu_EndUpdate = 0, WorkCpu_EndRender = 0, WorkCpu_BeginFrame = 0;
    constexpr uintptr_t WorkRoot_RenderWork = 0, Scn_Draw = 0, DrMan_Apply = 0, DrMan_Render = 0, LayerManager_Apply = 0;
    constexpr uintptr_t DrMan_FinalLoop = 0, DrMan_FinalLoopEnd = 0;
    constexpr size_t DrMan_CallbackCount = 0, DrMan_Callbacks = 0;
    constexpr size_t DrawCallback_Apply = 32, DrawCallback_FinalRender = 72;

    constexpr uintptr_t MainTextSize = 0x14E0000;   // Reference 20.181
    struct CodeWord { uintptr_t offset; uint32_t word; };
    // Reference 20.182
    constexpr CodeWord kBuildCheck[] = {{0xF7B958, 0x39461688}, {0xF554BC, 0xB922BE68}, {0xE999AC, 0xF2E2C40A}, {0x111A4, 0x52A3AC08}};
    // Reference 20.184
    constexpr CodeWord kFpsLockerSites[] = {{0x125016C, 0xF9406508}, {0x1250170, 0xD63F0100}, {0x67360, 0xF9400015}};
    // Reference 20.185
    constexpr CodeWord kLogoCheck[] = {{0xD36244, 0xA9BE7BFD}, {0xD36248, 0xA9014FF4}, {0xD3624C, 0x910003FD}, {0xD36250, 0xAA0003F3}};
    // Reference 20.186
    enum class Mode { Full, LogoOnly, Off };
    Mode DetectMode();
    Mode CurrentMode();
    inline bool LogoOnly() { return CurrentMode() == Mode::LogoOnly; }
    constexpr bool Ported(uintptr_t offset) { return offset != 0; }

    uintptr_t Main();
    template<typename T = void*> inline T& At(uintptr_t offset) { return *reinterpret_cast<T*>(Main() + offset); }
    template<typename T> inline T Field(const void* base, size_t offset) { return *reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(base) + offset); }

    NVNcommandBuffer* CurrentCommandBuffer();
    const NVNtexture* TextureOf(const void* pixlRenderTarget);
    void* PixlMan(const TMAA* t);
    void* GetPixlObj(void* pixlMan, int index);
    void* GetDeactivePixlObj(void* pixlMan, int index);
    void* GetDepthObj(void* pixlMan);
    void* GetResponsiveAAMask(void* pixlMan);
    const NVNtexture* DepthTexture(void* pixlMan);
    const void* View(const TMAA* t);
}
