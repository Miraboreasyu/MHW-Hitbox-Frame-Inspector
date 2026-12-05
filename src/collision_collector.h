#pragma once
#include "game_freeze.h"
#include "log_config.h"
#include <cstdint>
#include <vector>

namespace coll {

struct OverlayVertex {
    float x, y, z, w; // NDC coords (x,y in [-1..1], Reversed-Z z in [0..1], w=1)
    float r, g, b, a; // Output-encoded RGBA (sRGB, HDR10 ST.2084 PQ, or scRGB linear)
};

struct FrameStats {
    std::uint32_t totalShapes         = 0;
    std::uint32_t playerHitboxes      = 0;
    std::uint32_t playerHurtbox       = 0;
    std::uint32_t monsterHitbox       = 0;
    std::uint32_t monsterHurtbox      = 0;
    std::uint32_t envShapes           = 0;
    std::uint32_t sbcEdges            = 0;
    std::uint32_t otherShapes         = 0;
    std::uint32_t opaqueTriVerts      = 0; // [0 .. opaqueTriVerts): Pass 1 opaque .sbc tris (PSDepthClip + DepthWrite)
    std::uint32_t sceneDepthEndVert   = 0; // [opaqueTriVerts .. sceneDepthEndVert): Pass 2 .sbc faces/creases/rings (PSDepthClip + AlphaBlend)
    std::uint32_t worldOverlayEndVert = 0; // [sceneDepthEndVert .. worldOverlayEndVert): Pass 3a entity 3D hitboxes/hurtboxes
    std::uint32_t preUiLabelEndVert   = 0; // [worldOverlayEndVert .. preUiLabelEndVert): Pass 3b 3D part labels (Depth OFF, pre-UI restore!)
    float projM32                     = 10.0f; // |proj[14]| for exact Reversed-Z <-> world cm conversion
    float projM22                     = 0.0f;  // ||proj[10]| - 1| = zNear / (zFar - zNear)
    float dispX                       = 0.0f;  // Active BackBuffer display sub-rect left (px, 0x14229f090)
    float dispY                       = 0.0f;  // Active BackBuffer display sub-rect top  (px, 0x14229f090)
    float dispW                       = 0.0f;  // Active BackBuffer display sub-rect width  (px)
    float dispH                       = 0.0f;  // Active BackBuffer display sub-rect height (px)
    float sceneW                      = 0.0f;  // Active RTScreen logical width  (sMhRender + 0x198)
    float sceneH                      = 0.0f;  // Active RTScreen logical height (sMhRender + 0x19C)
    bool hasCamera                    = false;
};

struct EmInspectorCounts {
    std::uint32_t partCount    = 0;
    std::uint32_t monsterCount = 0;
};

struct PartLabel2D {
    float         sx           = 0.0f;
    float         sy           = 0.0f;
    std::uint8_t  colorIdx     = 0;
    std::int8_t   extract      = -1;
    std::int16_t  slash        = -1;
    std::int16_t  blunt        = -1;
    std::int16_t  shot         = -1;
    std::int16_t  fire         = -1;
    std::int16_t  water        = -1;
    std::int16_t  thunder      = -1;
    std::int16_t  ice          = -1;
    std::int16_t  dragon       = -1;
    bool          hasExt       = false;
    bool          hasPhys      = false;
    bool          hasElem      = false;
    bool          tenderized   = false;
    bool          isNoClaw     = false;
    bool          isAuxCenter  = false;
    char          shortTag[16]{};
};

struct EmPartRowSnapshot {
    std::uint8_t  colorIdx    = 0;
    std::int8_t   extract     = -1;
    std::int16_t  slash       = -1;
    std::int16_t  blunt       = -1;
    std::int16_t  shot        = -1;
    std::int16_t  fire        = -1;
    std::int16_t  water       = -1;
    std::int16_t  thunder     = -1;
    std::int16_t  ice         = -1;
    std::int16_t  dragon      = -1;
    std::uint16_t hurtCount   = 0;
    std::uint16_t pushCount   = 0;
    bool          tenderized  = false;
    bool          isNoClaw    = false;
    bool          isAuxCenter = false;
    char          shortTag[16]{};
    char          rowLabel[36]{};
};

struct EmInspectorPublicSnapshot {
    bool              hasTarget    = false;
    bool              targetLarge  = false;
    std::uint32_t     monsterCount = 0;
    std::uint32_t     targetSlot   = 0;
    std::uint32_t     partCount    = 0;
    char              targetName[32]{};
    EmPartRowSnapshot parts[app::kMaxEmParts]{};
};

struct Overlay2DSnapshot {
    bool                      valid                 = false;
    bool                      visEnabled            = false;
    bool                      hasCamera             = false;
    bool                      showingHistFocal      = false;
    bool                      anySceneMod           = false;
    bool                      activeHideEm          = false;
    bool                      activeHideSt          = false;
    bool                      activePure3D          = false;
    freeze::Mode              freezeMode            = freeze::Mode::None;
    app::HudToast             toast                 = app::HudToast::None;
    float                     screenW               = 1920.0f;
    float                     screenH               = 1080.0f;
    float                     dispX                 = 0.0f;
    float                     dispY                 = 0.0f;
    float                     dispW                 = 1920.0f;
    float                     dispH                 = 1080.0f;
    FrameStats                stats{};
    std::uint32_t             histCount             = 0;
    std::uint32_t             histScrub             = 0;
    std::uint32_t             wantedStack           = 0;
    bool                      plDefValid            = false;
    std::uint8_t              plDefState            = 0;
    int                       plDefFramesRemaining  = 0;
    int                       plDefSecondsRemaining = 0;
    char                      plDefBadge[32]{};
    float                     plDefRgb[3]{0.72f, 0.88f, 0.98f};
    std::uint32_t             partLabelCount        = 0;
    PartLabel2D               partLabels[app::kMaxEmParts]{};
    EmInspectorPublicSnapshot emInspector{};
};

EmInspectorCounts GetLastEmInspectorCounts() noexcept;
const Overlay2DSnapshot& GetLastOverlay2DSnapshot() noexcept;
void GetEmPartPaletteRgb(std::uint8_t idx, float outRgb[3]) noexcept;
void GetElemPaletteRgb(int elemIdx, float outRgb[3]) noexcept;
void GetExtractPaletteRgb(std::int8_t ext, float outRgb[3]) noexcept;
const char* ExtractTagStr(std::int8_t ext) noexcept;

// 3D Hitbox Frame History (Ring Buffer for -1F/+1F scrubbing & Multi-Frame Onion-Skin stacking)
std::uint32_t HistFrameCount() noexcept;
std::uint32_t HistScrubOffset() noexcept;
bool HistStepBack(std::uint32_t delta = 1U) noexcept;
bool HistStepForward(std::uint32_t delta = 1U) noexcept;
void HistJumpLive() noexcept;
void ResetHistory() noexcept;

// Builds optional fullscreen collision backdrop + 3D wireframe quads + 2D HUD & [P] Filter Panel.
// When suppress2dOverlay is true (hosted by mhw_overlay.dll), emits only 3D passes (Pass 1..3a)
// and snapshots projected 2D part callouts + HUD/inspector readouts into GetLastOverlay2DSnapshot().
void BuildOverlayFrame(std::uintptr_t exeBase,
                       float screenW,
                       float screenH,
                       std::uint32_t backBufferDxgiFormat,
                       bool visEnabled,
                       freeze::Mode freezeMode,
                       const app::ViewFilterState& viewState,
                       const app::Config& cfg,
                       app::HudToast toast,
                       std::vector<OverlayVertex>& outVerts,
                       FrameStats& outStats,
                       bool suppress2dOverlay = false,
                       bool inspectPartsActive = false);

// Lightweight HUD/Inspector-only snapshot refresh when visEnabled is false and hosted by mhw_overlay.dll
// (zero D3D11/D3D12 resource touch, zero vertex emission).
void RefreshHudOnlySnapshot(std::uintptr_t exeBase,
                            float screenW,
                            float screenH,
                            bool visEnabled,
                            freeze::Mode freezeMode,
                            const app::ViewFilterState& viewState,
                            const app::Config& cfg,
                            app::HudToast toast,
                            bool inspectPartsActive);

} // namespace coll
