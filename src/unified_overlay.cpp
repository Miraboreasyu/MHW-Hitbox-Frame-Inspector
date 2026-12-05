#include "unified_overlay.h"

#include "collision_collector.h"
#include "game_freeze.h"
#include "log_config.h"

#include <windows.h>
#include "mhw_overlay_api.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace ovl {
namespace {

HostCallbacks               g_host{};
std::mutex                  g_regMx;
const MhwOverlayApi*        g_api              = nullptr;
MhwOverlayTabHandle         g_tabHandle        = MHW_OVERLAY_INVALID_HANDLE;
MhwOverlayLayerHandle       g_worldLayerHandle = MHW_OVERLAY_INVALID_HANDLE;
MhwOverlayLayerHandle       g_hudLayerHandle   = MHW_OVERLAY_INVALID_HANDLE;
std::atomic<bool>           g_hosted{false};
std::atomic<bool>           g_partsSectionOpen{false};

inline std::uint8_t FloatToU8(float v) noexcept {
    if (v <= 0.0f) return 0U;
    if (v >= 1.0f) return 255U;
    return static_cast<std::uint8_t>(v * 255.0f + 0.5f);
}

inline MhwOvlCol32 ColRgbA(float r, float g, float b, float a) noexcept {
    return MHW_OVL_COL32(FloatToU8(r), FloatToU8(g), FloatToU8(b), FloatToU8(a));
}

inline MhwOvlCol32 ColRgb3A(const float rgb[3], float a) noexcept {
    return ColRgbA(rgb[0], rgb[1], rgb[2], a);
}

inline float ClampOpacity(float v) noexcept {
    if (!(v >= 0.0f)) return 0.0f;
    return (v > 1.0f) ? 1.0f : v;
}

inline float SafeUiScale(const MhwOverlayDisplayInfo& disp) noexcept {
    return (disp.uiScale >= 0.35f && disp.uiScale <= 4.0f) ? disp.uiScale : 1.0f;
}

std::uint32_t CountSelectedEmParts(std::uint32_t mask, std::uint32_t partCount, int& outSoloIdx) noexcept {
    outSoloIdx = -1;
    std::uint32_t onCnt = 0;
    const std::uint32_t lim = (partCount <= 32U) ? partCount : 32U;
    for (std::uint32_t p = 0; p < lim; ++p) {
        if ((mask & (1U << p)) != 0U) {
            outSoloIdx = (onCnt == 0U) ? static_cast<int>(p) : -1;
            ++onCnt;
        }
    }
    return onCnt;
}

void EnsureVisEnabledViaHost() noexcept {
    if (g_host.SetVisEnabled) {
        g_host.SetVisEnabled(true);
    }
}

void EnsureEmPartVisViaHost(app::ViewFilterState& vs) noexcept {
    if ((vs.visMask & (app::kCatEmHurtbox | app::kCatPushbox)) == 0U) {
        vs.visMask |= app::kCatEmHurtbox;
    }
    EnsureVisEnabledViaHost();
}

void InvokePreOverlayPass(const MhwOverlayDisplayInfo& disp, bool forceHudRefresh = false) noexcept {
    if (!g_host.OnPreOverlayRender) return;
    const float sw = (disp.width > 0U) ? static_cast<float>(disp.width) : 1920.0f;
    const float sh = (disp.height > 0U) ? static_cast<float>(disp.height) : 1080.0f;
    g_host.OnPreOverlayRender(sw, sh, g_partsSectionOpen.load(std::memory_order_relaxed), forceHudRefresh);
}

// ============================================================================
//  2D Layer 1: Background Bucket (Projected 2D Monster Part Callouts)
// ============================================================================
void MHW_OVERLAY_CALL OnRenderHfiBackground(const MhwOverlayFrameCtx* ctx, void* /*userData*/) {
    if (!ctx || !ctx->api || !ctx->api->draw || !ctx->api->ui) return;

    // Run HFI's 3D Z-buffer pass strictly BEFORE mhw_overlay draws ImGui so 3D terrain/hitboxes
    // always composite cleanly underneath all unified 2D HUD layers and the docked drawer!
    InvokePreOverlayPass(ctx->display);

    if (ctx->display.cleanScreenshotMode != 0U) return;
    if (g_host.IsSuspended && g_host.IsSuspended()) return;

    const app::ViewFilterState* vs = g_host.GetViewState ? g_host.GetViewState() : nullptr;
    if (!vs || !vs->showOverlay) return;

    const coll::Overlay2DSnapshot& snap = coll::GetLastOverlay2DSnapshot();
    if (!snap.valid || !snap.visEnabled || snap.partLabelCount == 0U) return;

    const float layerAlpha = ClampOpacity(ctx->layerOpacity);
    if (layerAlpha <= 0.01f) return;

    const MhwOverlayDrawApi* draw = ctx->api->draw;
    const MhwOverlayUiApi*   ui   = ctx->api->ui;
    const float uiScale = SafeUiScale(ctx->display);
    const float font1   = std::clamp(13.5f * uiScale, 11.0f, 34.0f);
    const float font2   = std::clamp(11.5f * uiScale, 10.0f, 28.0f);
    const float padX    = 6.0f * uiScale;
    const float padY    = 3.5f * uiScale;
    const float barW    = 3.5f * uiScale;
    const float lineGap = 2.0f * uiScale;

    static constexpr char kElemChars[5] = {'F', 'W', 'T', 'I', 'D'};

    struct LayoutBadge {
        float         sx;
        float         sy;
        float         tw;
        float         th;
        float         wTag;
        float         wExt;
        float         wPhys;
        std::uint32_t idx;
        char          extText[8];
        char          physText[20];
        char          elemTok[5][8];
        float         elemW[5];
    };

    LayoutBadge badges[app::kMaxEmParts]{};
    const std::uint32_t bCnt = (snap.partLabelCount <= static_cast<std::uint32_t>(app::kMaxEmParts))
                                   ? snap.partLabelCount
                                   : static_cast<std::uint32_t>(app::kMaxEmParts);

    const float baseFontPx = (ui->GetFontSize && ui->GetFontSize() > 1.0f) ? ui->GetFontSize() : 16.0f;
    auto measureText = [&](const char* txt, float pxSize) noexcept -> float {
        if (!txt || txt[0] == '\0') return 0.0f;
        const MhwOvlVec2 sz = ui->CalcTextSize(txt, 0.0f);
        if (sz.x > 0.5f) {
            return sz.x * (pxSize / baseFontPx);
        }
        return static_cast<float>(std::strlen(txt)) * pxSize * 0.56f;
    };

    const float spaceW1 = font1 * 0.34f;
    const float spaceW2 = font2 * 0.36f;

    for (std::uint32_t i = 0; i < bCnt; ++i) {
        const coll::PartLabel2D& src = snap.partLabels[i];
        LayoutBadge& b = badges[i];
        b.sx  = src.sx;
        b.sy  = src.sy;
        b.idx = i;

        b.wTag = measureText(src.shortTag, font1);
        float w1 = b.wTag;
        if (src.hasExt) {
            std::snprintf(b.extText, sizeof(b.extText), "[%s]", coll::ExtractTagStr(src.extract));
            b.wExt = measureText(b.extText, font1);
            w1 += spaceW1 + b.wExt;
        }
        if (src.hasPhys) {
            std::snprintf(b.physText, sizeof(b.physText), "%d/%d/%d",
                          static_cast<int>(src.slash),
                          static_cast<int>(src.blunt),
                          static_cast<int>(src.shot));
            b.wPhys = measureText(b.physText, font1);
            w1 += spaceW1 + b.wPhys;
        }

        float w2 = 0.0f;
        if (src.hasElem) {
            const std::int16_t ev[5] = {src.fire, src.water, src.thunder, src.ice, src.dragon};
            for (int ei = 0; ei < 5; ++ei) {
                std::snprintf(b.elemTok[ei], sizeof(b.elemTok[ei]), "%c%d",
                              kElemChars[ei], static_cast<int>(ev[ei]));
                b.elemW[ei] = measureText(b.elemTok[ei], font2);
                if (ei > 0) w2 += spaceW2;
                w2 += b.elemW[ei];
            }
        }

        b.tw = (w1 > w2) ? w1 : w2;
        b.th = src.hasElem ? (font1 + lineGap + font2) : font1;
    }

    // 2-pass lightweight vertical anti-overlap nudge
    for (int pass = 0; pass < 2; ++pass) {
        for (std::uint32_t i = 0; i < bCnt; ++i) {
            for (std::uint32_t j = 0; j < i; ++j) {
                const float overlapX = 0.5f * (badges[i].tw + badges[j].tw) + padX * 2.0f + barW + 4.0f * uiScale;
                const float minSepY  = 0.5f * (badges[i].th + badges[j].th) + padY * 2.0f + 4.0f * uiScale;
                if (std::fabs(badges[i].sx - badges[j].sx) < overlapX &&
                    std::fabs(badges[i].sy - badges[j].sy) < minSepY) {
                    if (badges[i].sy >= badges[j].sy) {
                        badges[i].sy = badges[j].sy + minSepY;
                    } else {
                        badges[i].sy = badges[j].sy - minSepY;
                    }
                }
            }
        }
    }

    const MhwOvlCol32 colBg       = ColRgbA(0.04f, 0.05f, 0.09f, 0.86f * layerAlpha);
    const MhwOvlCol32 colOutline  = ColRgbA(0.00f, 0.00f, 0.00f, 0.85f * layerAlpha);
    const MhwOvlCol32 colTxt      = ColRgbA(0.96f, 0.98f, 1.00f, 0.98f * layerAlpha);
    const MhwOvlCol32 colTxtSoft  = ColRgbA(1.00f, 0.90f, 0.34f, 1.00f * layerAlpha);
    const MhwOvlCol32 colTxtMuted = ColRgbA(0.70f, 0.74f, 0.82f, 0.92f * layerAlpha);
    const float rounding = 3.0f * uiScale;

    for (std::uint32_t i = 0; i < bCnt; ++i) {
        const LayoutBadge& b = badges[i];
        const coll::PartLabel2D& src = snap.partLabels[b.idx];

        float rgb[3]{0.2f, 0.95f, 0.45f};
        coll::GetEmPartPaletteRgb(src.colorIdx, rgb);
        const MhwOvlCol32 colBar = ColRgb3A(rgb, 0.98f * layerAlpha);

        const float xL = b.sx - b.tw * 0.5f - padX - barW * 0.5f;
        const float xR = b.sx + b.tw * 0.5f + padX + barW * 0.5f;
        const float yT = b.sy - b.th * 0.5f - padY;
        const float yB = b.sy + b.th * 0.5f + padY;

        draw->AddRectFilled(kMhwOverlayDrawTargetBackground, {xL, yT}, {xR, yB}, colBg, rounding);
        draw->AddRectFilled(kMhwOverlayDrawTargetBackground, {xL, yT}, {xL + barW, yB}, colBar, 1.0f);

        const float textX0 = xL + barW + padX;
        const float textY1 = b.sy - b.th * 0.5f;
        const MhwOvlCol32 mainCol = src.isNoClaw ? colTxtMuted : (src.tenderized ? colTxtSoft : colTxt);

        float cx = textX0;
        draw->AddTextOutlined(kMhwOverlayDrawTargetBackground, {cx, textY1}, font1,
                              mainCol, colOutline, 1.0f, kMhwOverlayTextFlagDropShadow, src.shortTag);
        cx += b.wTag;

        if (src.hasExt) {
            cx += spaceW1;
            float extRgb[3]{1.0f, 1.0f, 1.0f};
            coll::GetExtractPaletteRgb(src.extract, extRgb);
            draw->AddTextOutlined(kMhwOverlayDrawTargetBackground, {cx, textY1}, font1,
                                  ColRgb3A(extRgb, 0.98f * layerAlpha), colOutline, 1.0f,
                                  kMhwOverlayTextFlagDropShadow, b.extText);
            cx += b.wExt;
        }
        if (src.hasPhys) {
            cx += spaceW1;
            draw->AddTextOutlined(kMhwOverlayDrawTargetBackground, {cx, textY1}, font1,
                                  mainCol, colOutline, 1.0f, kMhwOverlayTextFlagDropShadow, b.physText);
        }

        if (src.hasElem) {
            const float textY2 = textY1 + font1 + lineGap;
            const std::int16_t ev[5] = {src.fire, src.water, src.thunder, src.ice, src.dragon};
            float ex = textX0;
            for (int ei = 0; ei < 5; ++ei) {
                float eRgb[3]{1.0f, 1.0f, 1.0f};
                coll::GetElemPaletteRgb(ei, eRgb);
                const float dim = (ev[ei] > 0) ? 0.98f : 0.44f;
                draw->AddTextOutlined(kMhwOverlayDrawTargetBackground, {ex, textY2}, font2,
                                      ColRgb3A(eRgb, dim * layerAlpha), colOutline, 1.0f,
                                      kMhwOverlayTextFlagDropShadow, b.elemTok[ei]);
                ex += b.elemW[ei] + spaceW2;
            }
        }
    }
}

// ============================================================================
//  2D Layer 2: HUD Bucket (Top-Left Status/Frame Banner + Freeze Pill + Brackets)
// ============================================================================
void MHW_OVERLAY_CALL OnRenderHfiHud(const MhwOverlayFrameCtx* ctx, void* /*userData*/) {
    if (!ctx || !ctx->api || !ctx->api->ui || !ctx->api->draw) return;

    // Fallback pre-ImGui 3D pass if Background layer was hidden by the user in Overlay tab.
    InvokePreOverlayPass(ctx->display);

    if (ctx->display.cleanScreenshotMode != 0U) return;

    const app::ViewFilterState* vs  = g_host.GetViewState ? g_host.GetViewState() : nullptr;
    const app::Config*          cfg = g_host.GetConfig ? g_host.GetConfig() : nullptr;
    if (!vs || !cfg || !vs->showOverlay) return;

    const coll::Overlay2DSnapshot& snap = coll::GetLastOverlay2DSnapshot();
    if (!snap.valid) return;

    const bool hasToast  = (snap.toast != app::HudToast::None);
    const bool anyFreeze = (snap.freezeMode != freeze::Mode::None);
    if (!snap.visEnabled && !anyFreeze && !snap.anySceneMod && !hasToast) return;

    const float layerAlpha = ClampOpacity(ctx->layerOpacity);
    if (layerAlpha <= 0.01f) return;

    const MhwOverlayUiApi*   ui   = ctx->api->ui;
    const MhwOverlayDrawApi* draw = ctx->api->draw;
    const float uiScale = SafeUiScale(ctx->display);
    const float screenW = (ctx->display.width > 0U) ? static_cast<float>(ctx->display.width) : snap.screenW;
    const float screenH = (ctx->display.height > 0U) ? static_cast<float>(ctx->display.height) : snap.screenH;

    // ---- 1. Top-Left Status & Frame-Info HUD Widget ----
    const float margin = 16.0f * uiScale;
    const MhwOvlVec2 statusPos{margin, margin};
    const MhwOvlVec2 topLeftPivot{0.0f, 0.0f};

    if (ui->BeginHudWidget("hfi_status", statusPos, topLeftPivot, 0.84f, MHW_OVL_HUD_COMPACT_PADDING)) {
        if (!snap.visEnabled && !anyFreeze && !snap.anySceneMod && hasToast) {
            char keyLbl[16]{};
            app::VirtualKeyShortLabel(cfg->vkTogglePlugin, keyLbl);
            char toastBuf[192]{};
            if (snap.toast == app::HudToast::Suspended) {
                ui->StatusPill("HFI SUSPENDED",
                               MHW_OVL_COL32(72, 78, 92, 220),
                               MHW_OVL_COL32(150, 160, 180, 230),
                               MHW_OVL_COL32(235, 240, 248, 255));
                ui->SameLine(0.0f, -1.0f);
                std::snprintf(toastBuf, sizeof(toastBuf), "All hotkeys off (Press [%s] to resume)", keyLbl);
                ui->Text(toastBuf);
            } else if (snap.toast == app::HudToast::Resumed) {
                ui->StatusPill("HFI ENABLED",
                               MHW_OVL_COL32(26, 98, 66, 220),
                               MHW_OVL_COL32(60, 225, 145, 240),
                               MHW_OVL_COL32(235, 255, 244, 255));
                ui->SameLine(0.0f, -1.0f);
                std::snprintf(toastBuf, sizeof(toastBuf), "Hotkeys active ([%s] suspend, [P] tab)", keyLbl);
                ui->Text(toastBuf);
            } else {
                ui->StatusPill("MHW HFI READY",
                               MHW_OVL_COL32(26, 86, 110, 220),
                               MHW_OVL_COL32(64, 215, 255, 240),
                               MHW_OVL_COL32(236, 250, 255, 255));
                ui->SameLine(0.0f, -1.0f);
                std::snprintf(toastBuf, sizeof(toastBuf),
                              "[U] Vis  [I] Freeze  [K] World  [O/L] +/-1F  [;] Stack  [P] Tab  [%s] Off",
                              keyLbl);
                ui->Text(toastBuf);
            }
        } else {
            // Row 1: Status Pills + Live Entity Counts + Player Frame Readout
            if (snap.visEnabled) {
                ui->StatusPill("VIS ON",
                               MHW_OVL_COL32(22, 92, 60, 230),
                               MHW_OVL_COL32(48, 235, 140, 250),
                               MHW_OVL_COL32(235, 255, 245, 255));
            } else {
                ui->StatusPill("VIS OFF",
                               MHW_OVL_COL32(52, 58, 68, 220),
                               MHW_OVL_COL32(120, 130, 145, 220),
                               MHW_OVL_COL32(205, 212, 225, 240));
            }

            if (snap.freezeMode == freeze::Mode::Full) {
                ui->SameLine(0.0f, -1.0f);
                ui->StatusPill("FULL FREEZE",
                               MHW_OVL_COL32(138, 28, 24, 235),
                               MHW_OVL_COL32(255, 84, 70, 255),
                               MHW_OVL_COL32(255, 244, 244, 255));
            } else if (snap.freezeMode == freeze::Mode::World) {
                ui->SameLine(0.0f, -1.0f);
                ui->StatusPill("WORLD FREEZE",
                               MHW_OVL_COL32(135, 88, 16, 235),
                               MHW_OVL_COL32(255, 192, 42, 255),
                               MHW_OVL_COL32(255, 246, 210, 255));
            }

            if (snap.plDefValid && snap.plDefBadge[0] != '\0') {
                ui->SameLine(0.0f, -1.0f);
                const MhwOvlCol32 defTxt = ColRgb3A(snap.plDefRgb, 1.0f);
                const MhwOvlCol32 defFill = ColRgbA(snap.plDefRgb[0] * 0.30f,
                                                    snap.plDefRgb[1] * 0.30f,
                                                    snap.plDefRgb[2] * 0.30f, 0.90f);
                const MhwOvlCol32 defBorder = ColRgb3A(snap.plDefRgb, 0.92f);
                char frameBadge[48]{};
                std::snprintf(frameBadge, sizeof(frameBadge), "FRAME: %s", snap.plDefBadge);
                ui->StatusPill(frameBadge, defFill, defBorder, defTxt);
            }

            char mapSeg[48]{};
            if ((vs->visMask & (app::kCatEnvObject | app::kCatStageMesh)) != 0U) {
                std::snprintf(mapSeg, sizeof(mapSeg), "  MAP:%u  SBC:%u",
                              snap.stats.envShapes, snap.stats.sbcEdges);
            }
            char partSeg[48]{};
            if (vs->emPartMode != app::EmPartMode::Off) {
                int sIdx = -1;
                const std::uint32_t onN = CountSelectedEmParts(vs->emPartMask, snap.emInspector.partCount, sIdx);
                const char* mTag = (vs->emPartMode == app::EmPartMode::Hitzone) ? "HZ" : "CLAW";
                if (snap.emInspector.partCount > 0U) {
                    if (sIdx >= 0 && static_cast<std::uint32_t>(sIdx) < snap.emInspector.partCount) {
                        std::snprintf(partSeg, sizeof(partSeg), "  PARTS:%s(%s)",
                                      mTag, snap.emInspector.parts[sIdx].shortTag);
                    } else {
                        std::snprintf(partSeg, sizeof(partSeg), "  PARTS:%s(%u/%u)",
                                      mTag, onN, snap.emInspector.partCount);
                    }
                } else {
                    std::snprintf(partSeg, sizeof(partSeg), "  PARTS:%s", mTag);
                }
            }
            char sceneSeg[48]{};
            if (snap.activePure3D && vs->backdrop == app::BackdropMode::HideAll3D) {
                std::snprintf(sceneSeg, sizeof(sceneSeg), "  |  HIDE:ALL3D");
            } else if (snap.activeHideEm && snap.activeHideSt) {
                std::snprintf(sceneSeg, sizeof(sceneSeg), "  |  HIDE:EM+%s",
                              (vs->stageHide == app::StageHideMode::KeepInteract) ? "BG" : "ALL");
            } else if (snap.activeHideEm) {
                std::snprintf(sceneSeg, sizeof(sceneSeg), "  |  HIDE:EM");
            } else if (snap.activeHideSt) {
                std::snprintf(sceneSeg, sizeof(sceneSeg), "  |  HIDE:%s",
                              (vs->stageHide == app::StageHideMode::KeepInteract) ? "BG" : "MAP");
            } else if (snap.activePure3D && vs->backdrop == app::BackdropMode::HidePlVfx) {
                std::snprintf(sceneSeg, sizeof(sceneSeg), "  |  HIDE:PL");
            }
            char histSeg[56]{};
            if (snap.showingHistFocal && snap.wantedStack > 0U) {
                std::snprintf(histSeg, sizeof(histSeg), "  HIST:T-%u/%u STACK:%uF",
                              snap.histScrub, snap.histCount, snap.wantedStack);
            } else if (snap.showingHistFocal) {
                std::snprintf(histSeg, sizeof(histSeg), "  HIST:T-%u/%u", snap.histScrub, snap.histCount);
            } else if (snap.wantedStack > 0U) {
                std::snprintf(histSeg, sizeof(histSeg), "  STACK:%uF", snap.wantedStack);
            }

            ui->SameLine(0.0f, -1.0f);
            char infoLine[280]{};
            std::snprintf(infoLine, sizeof(infoLine),
                          "[%s]  PL:%u/%u  EM:%u/%u%s%s%s%s",
                          app::MatchPresetName(vs->visMask),
                          snap.stats.playerHurtbox, snap.stats.playerHitboxes,
                          snap.stats.monsterHurtbox, snap.stats.monsterHitbox,
                          partSeg, mapSeg, histSeg, sceneSeg);
            ui->Text(infoLine);

            // Row 2: Compact Color-Coded Legend Strip when VIS is ON
            if (snap.visEnabled) {
                struct LegendChip {
                    const char* label;
                    MhwOvlCol32 col;
                };
                static constexpr LegendChip kChips[8] = {
                    {"PL-HURT", MHW_OVL_COL32(38,  217, 255, 255)},
                    {"IFRAME",  MHW_OVL_COL32(248, 252, 255, 255)},
                    {"HYPER",   MHW_OVL_COL32(255, 118, 20,  255)},
                    {"PL-ATK",  MHW_OVL_COL32(255, 220, 26,  255)},
                    {"EM-HURT", MHW_OVL_COL32(38,  242, 97,  255)},
                    {"EM-ATK",  MHW_OVL_COL32(255, 42,  46,  255)},
                    {"ENV",     MHW_OVL_COL32(56,  240, 194, 255)},
                    {"SBC",     MHW_OVL_COL32(240, 164, 62,  255)}
                };
                ui->PushFontScale(0.86f);
                for (int ci = 0; ci < 8; ++ci) {
                    if (ci > 0) ui->SameLine(0.0f, 8.0f * uiScale);
                    char chipBuf[24]{};
                    std::snprintf(chipBuf, sizeof(chipBuf), "* %s", kChips[ci].label);
                    ui->TextColored(kChips[ci].col, chipBuf);
                }
                ui->PopFontScale();
            }
        }
        ui->EndHudWidget();
    }

    // ---- 2. Prominent Freeze Alert Pill & 4 Screen-Edge Viewfinder Brackets ----
    if (anyFreeze) {
        const bool isFull = (snap.freezeMode == freeze::Mode::Full);
        const float dispX = (snap.dispW >= 64.0f) ? snap.dispX : 0.0f;
        const float dispY = (snap.dispH >= 64.0f) ? snap.dispY : 0.0f;
        const float dispW = (snap.dispW >= 64.0f) ? snap.dispW : screenW;
        const float dispH = (snap.dispH >= 64.0f) ? snap.dispH : screenH;

        const MhwOvlCol32 brkCol = snap.showingHistFocal
            ? ColRgbA(0.20f, 0.88f, 1.00f, 0.88f * layerAlpha)
            : (isFull ? ColRgbA(1.00f, 0.26f, 0.20f, 0.86f * layerAlpha)
                      : ColRgbA(1.00f, 0.74f, 0.14f, 0.86f * layerAlpha));

        const float bm = 8.0f * uiScale;
        const float bl = 32.0f * uiScale;
        const float bt = 3.0f * uiScale;
        const float xL = dispX + bm;
        const float yT = dispY + bm;
        const float xR = dispX + dispW - bm;
        const float yB = dispY + dispH - bm;

        // Top-Left bracket
        draw->AddRectFilled(kMhwOverlayDrawTargetBackground, {xL, yT}, {xL + bl, yT + bt}, brkCol, 0.0f);
        draw->AddRectFilled(kMhwOverlayDrawTargetBackground, {xL, yT + bt}, {xL + bt, yT + bl}, brkCol, 0.0f);
        // Top-Right bracket
        draw->AddRectFilled(kMhwOverlayDrawTargetBackground, {xR - bl, yT}, {xR, yT + bt}, brkCol, 0.0f);
        draw->AddRectFilled(kMhwOverlayDrawTargetBackground, {xR - bt, yT + bt}, {xR, yT + bl}, brkCol, 0.0f);
        // Bottom-Left bracket
        draw->AddRectFilled(kMhwOverlayDrawTargetBackground, {xL, yB - bt}, {xL + bl, yB}, brkCol, 0.0f);
        draw->AddRectFilled(kMhwOverlayDrawTargetBackground, {xL, yB - bl}, {xL + bt, yB - bt}, brkCol, 0.0f);
        // Bottom-Right bracket
        draw->AddRectFilled(kMhwOverlayDrawTargetBackground, {xR - bl, yB - bt}, {xR, yB}, brkCol, 0.0f);
        draw->AddRectFilled(kMhwOverlayDrawTargetBackground, {xR - bt, yB - bl}, {xR, yB - bt}, brkCol, 0.0f);

        // Top-Center Freeze Pill (placed below status bar on narrow screens, or centered at top on wide screens)
        const float pillTopY = (screenW < 1500.0f * uiScale) ? (76.0f * uiScale) : margin;
        const MhwOvlVec2 pillPos{dispX + dispW * 0.5f, dispY + pillTopY};
        const MhwOvlVec2 topCenterPivot{0.5f, 0.0f};

        if (ui->BeginHudWidget("hfi_freeze_pill", pillPos, topCenterPivot, 0.90f, MHW_OVL_HUD_COMPACT_PADDING)) {
            const char* titleStr = snap.showingHistFocal
                ? (isFull ? "|| FULL FREEZE [HISTORY]" : "|| WORLD FREEZE [HISTORY]")
                : (isFull ? "|| FULL FREEZE" : "|| WORLD FREEZE");
            const MhwOvlCol32 fillCol = snap.showingHistFocal
                ? MHW_OVL_COL32(20, 74, 96, 235)
                : (isFull ? MHW_OVL_COL32(128, 22, 20, 235) : MHW_OVL_COL32(126, 78, 12, 235));
            const MhwOvlCol32 borderCol = snap.showingHistFocal
                ? MHW_OVL_COL32(52, 224, 255, 255)
                : (isFull ? MHW_OVL_COL32(255, 68, 52, 255) : MHW_OVL_COL32(255, 188, 36, 255));
            const MhwOvlCol32 textCol = snap.showingHistFocal
                ? MHW_OVL_COL32(215, 248, 255, 255)
                : (isFull ? MHW_OVL_COL32(255, 242, 242, 255) : MHW_OVL_COL32(255, 242, 180, 255));

            ui->StatusPill(titleStr, fillCol, borderCol, textCol);

            char stackTag[16]{};
            if (snap.wantedStack > 0U) {
                std::snprintf(stackTag, sizeof(stackTag), "%uF", snap.wantedStack);
            } else {
                std::snprintf(stackTag, sizeof(stackTag), "OFF");
            }

            char subBuf[144]{};
            if (snap.showingHistFocal) {
                std::snprintf(subBuf, sizeof(subBuf),
                              "T-%u / %u  |  [O] +1F  [L] -1F  [Shift+L] LIVE  [;] Stack:%s",
                              snap.histScrub, snap.histCount, stackTag);
            } else if (isFull) {
                std::snprintf(subBuf, sizeof(subBuf),
                              "[I] Resume  [O] +1F  [L] -1F (%uF)  [;] Stack:%s",
                              snap.histCount, stackTag);
            } else {
                const bool keepOn = freeze::IsKeepHitboxesActive();
                char burstTag[16]{};
                if (freeze::IsWorldFreezeBurstEnabled()) {
                    std::snprintf(burstTag, sizeof(burstTag), "%u", freeze::BurstDeferredCount());
                } else {
                    std::snprintf(burstTag, sizeof(burstTag), "OFF");
                }
                std::snprintf(subBuf, sizeof(subBuf),
                              "[K] Resume  [O] +1F  [L] -1F  [J] Keep:%s  Burst:%s  [;] %s",
                              keepOn ? "ON" : "OFF", burstTag, stackTag);
            }
            ui->SameLine(0.0f, -1.0f);
            ui->Text(subBuf);

            // Compact visual history timeline bar when frames are buffered
            if (snap.histCount > 1U) {
                const float maxOff = static_cast<float>(snap.histCount - 1U);
                const float frac = std::clamp(1.0f - (static_cast<float>(snap.histScrub) / maxOff), 0.0f, 1.0f);
                char tlBuf[48]{};
                if (snap.histScrub > 0U) {
                    std::snprintf(tlBuf, sizeof(tlBuf), "History T-%uF / %uF", snap.histScrub, snap.histCount);
                } else {
                    std::snprintf(tlBuf, sizeof(tlBuf), "History LIVE (%uF)", snap.histCount);
                }
                const MhwOvlCol32 barCol = snap.showingHistFocal
                    ? MHW_OVL_COL32(56, 214, 250, 230)
                    : MHW_OVL_COL32(68, 212, 132, 220);
                ui->ProgressBar(frac, {std::clamp(280.0f * uiScale, 180.0f, 420.0f), 14.0f * uiScale}, tlBuf, barCol);
            }

            ui->EndHudWidget();
        }
    }
}

// ============================================================================
//  Unified Panel Tab: "HFI / Hitbox" (id = "hfi.main", sortOrder = 20)
//  Designed cleanly for the ~28% narrow docked side drawer (KB + Gamepad Nav,
//  and live-updating in Pinned Read-Only mode!).
// ============================================================================
void MHW_OVERLAY_CALL OnDrawHfiTab(const MhwOverlayTabCtx* ctx, void* /*userData*/) {
    if (!ctx || !ctx->api || !ctx->api->ui) return;

    // Ensure 3D pass / HUD snapshot is fresh even if both 2D layers were disabled or VIS is OFF
    // (keeps live Player Frame Readout & Monster Parts Inspector updating in Pinned Read-Only mode).
    InvokePreOverlayPass(ctx->display, true);

    app::ViewFilterState* vs  = g_host.GetViewState ? g_host.GetViewState() : nullptr;
    app::Config*          cfg = g_host.GetConfig ? g_host.GetConfig() : nullptr;
    if (!vs || !cfg) return;

    const MhwOverlayUiApi* ui      = ctx->api->ui;
    const float            uiScale = SafeUiScale(ctx->display);
    const MhwOvlVec2       avail   = ui->GetContentRegionAvail();
    const float            ctrlW   = std::clamp(avail.x * 0.54f, 110.0f, 220.0f * uiScale);
    const std::uintptr_t   exeBase = g_host.GetExeBase ? g_host.GetExeBase() : 0U;
    const bool             suspended = g_host.IsSuspended ? g_host.IsSuspended() : false;
    const bool             visOn     = g_host.IsVisEnabled ? g_host.IsVisEnabled() : false;
    const freeze::Mode     frzMode   = freeze::CurrentMode();
    const coll::Overlay2DSnapshot& snap = coll::GetLastOverlay2DSnapshot();

    bool stateMutated = false;

    // ---- Live Status Strip (Great in Pinned Read-Only mode!) ----
    if (suspended) {
        ui->StatusPill("SUSPENDED",
                       MHW_OVL_COL32(82, 86, 98, 220),
                       MHW_OVL_COL32(160, 168, 185, 240),
                       MHW_OVL_COL32(236, 240, 248, 255));
    } else if (visOn) {
        ui->StatusPill("VIS ON",
                       MHW_OVL_COL32(22, 92, 60, 230),
                       MHW_OVL_COL32(48, 235, 140, 250),
                       MHW_OVL_COL32(235, 255, 245, 255));
    } else {
        ui->StatusPill("VIS OFF",
                       MHW_OVL_COL32(52, 58, 68, 220),
                       MHW_OVL_COL32(120, 130, 145, 220),
                       MHW_OVL_COL32(205, 212, 225, 240));
    }

    ui->SameLineOrWrap(95.0f * uiScale, false);
    if (frzMode == freeze::Mode::Full) {
        ui->StatusPill("FULL FREEZE",
                       MHW_OVL_COL32(138, 28, 24, 235),
                       MHW_OVL_COL32(255, 84, 70, 255),
                       MHW_OVL_COL32(255, 244, 244, 255));
    } else if (frzMode == freeze::Mode::World) {
        ui->StatusPill("WORLD FREEZE",
                       MHW_OVL_COL32(135, 88, 16, 235),
                       MHW_OVL_COL32(255, 192, 42, 255),
                       MHW_OVL_COL32(255, 246, 210, 255));
    } else {
        ui->StatusPill("LIVE",
                       MHW_OVL_COL32(24, 68, 92, 220),
                       MHW_OVL_COL32(70, 188, 240, 230),
                       MHW_OVL_COL32(230, 248, 255, 255));
    }

    if (snap.valid && snap.plDefValid && snap.plDefBadge[0] != '\0') {
        ui->SameLineOrWrap(110.0f * uiScale, false);
        ui->StatusPill(snap.plDefBadge,
                       ColRgbA(snap.plDefRgb[0] * 0.30f, snap.plDefRgb[1] * 0.30f, snap.plDefRgb[2] * 0.30f, 0.90f),
                       ColRgb3A(snap.plDefRgb, 0.92f),
                       ColRgb3A(snap.plDefRgb, 1.0f));
    }

    {
        char statsBuf[128]{};
        std::snprintf(statsBuf, sizeof(statsBuf),
                      "PL:%u/%u  EM:%u/%u  MAP:%u  SBC:%u  |  %s",
                      snap.stats.playerHurtbox, snap.stats.playerHitboxes,
                      snap.stats.monsterHurtbox, snap.stats.monsterHitbox,
                      snap.stats.envShapes, snap.stats.sbcEdges,
                      app::MatchPresetName(vs->visMask));
        ui->TextDisabled(statsBuf);
    }

    // ---- Quick Action Row ----
    const float btnHalfW = std::max(72.0f, (avail.x - 8.0f * uiScale) * 0.5f);
    if (suspended) {
        if (ui->Button("Resume HFI Plugin []]", {avail.x, 0.0f})) {
            if (g_host.ToggleSuspended) g_host.ToggleSuspended();
            stateMutated = true;
        }
        ui->TextDisabled("Plugin is suspended. Resume to enable hitboxes and freeze controls.");
        if (stateMutated && g_host.SyncSceneAndWorkBits) g_host.SyncSceneAndWorkBits();
        return;
    }

    if (ui->Button(visOn ? "Hide Hitboxes [U]" : "Show Hitboxes [U]", {btnHalfW, 0.0f})) {
        if (g_host.SetVisEnabled) g_host.SetVisEnabled(!visOn);
        stateMutated = true;
    }
    ui->SameLine(0.0f, -1.0f);
    if (ui->Button(frzMode == freeze::Mode::Full ? "Resume Full [I]" : "Full Freeze [I]", {btnHalfW, 0.0f})) {
        if (exeBase) freeze::Toggle(exeBase);
        stateMutated = true;
    }

    if (ui->Button(frzMode == freeze::Mode::World ? "Resume World [K]" : "World Freeze [K]", {btnHalfW, 0.0f})) {
        if (exeBase) freeze::ToggleWorld(exeBase);
        stateMutated = true;
    }
    ui->SameLine(0.0f, -1.0f);
    if (ui->Button("Suspend HFI []]", {btnHalfW, 0.0f})) {
        if (g_host.ToggleSuspended) g_host.ToggleSuspended();
        stateMutated = true;
    }

    if (frzMode != freeze::Mode::None) {
        const float btnThirdW = std::max(54.0f, (avail.x - 16.0f * uiScale) / 3.0f);
        if (ui->Button("-1F [L]", {btnThirdW, 0.0f})) {
            if (coll::HistStepBack(1U)) EnsureVisEnabledViaHost();
            stateMutated = true;
        }
        ui->SameLine(0.0f, -1.0f);
        if (ui->Button("+1F [O]", {btnThirdW, 0.0f})) {
            if (coll::HistScrubOffset() > 0U) {
                coll::HistStepForward(1U);
                EnsureVisEnabledViaHost();
            } else if (exeBase) {
                freeze::StepOneFrame(exeBase);
            }
            stateMutated = true;
        }
        ui->SameLine(0.0f, -1.0f);
        if (ui->Button("LIVE", {btnThirdW, 0.0f})) {
            coll::HistJumpLive();
            stateMutated = true;
        }
    }

    ui->Spacing();

    // ---- Section 1: Categories & Presets ----
    if (ui->CollapsingHeader("Categories & Presets", kMhwOvlTreeNodeDefaultOpen)) {
        static constexpr const char* kPresetItems[6] = {
            "PL+EM COMBAT", "PL+EM ONLY", "MAP ONLY", "ATK HITBOX", "HURTBOX", "ALL (8/8)"
        };
        std::int32_t presetIdx = std::clamp(vs->presetCursor, 0, 5);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("Scope Preset", &presetIdx, kPresetItems, 6)) {
            vs->presetCursor = presetIdx;
            vs->visMask = app::PresetMask(static_cast<app::PresetId>(presetIdx));
            EnsureVisEnabledViaHost();
            stateMutated = true;
        }

        if (ui->SmallButton("Flip PL+EM <-> MAP")) {
            if ((vs->visMask & app::kCatMaskAll) == app::kCatMaskMapOnly) {
                vs->presetCursor = static_cast<int>(app::PresetId::PlEmOnly);
                vs->visMask      = app::kCatMaskPlEmOnly;
            } else {
                vs->presetCursor = static_cast<int>(app::PresetId::MapOnly);
                vs->visMask      = app::kCatMaskMapOnly;
            }
            EnsureVisEnabledViaHost();
            stateMutated = true;
        }

        struct CatItem {
            const char*   label;
            std::uint32_t bit;
            MhwOvlCol32   col;
        };
        static constexpr CatItem kCats[8] = {
            {"Player Hurtbox (+I-Frame)", app::kCatPlHurtbox, MHW_OVL_COL32(38,  217, 255, 255)},
            {"Player Hitbox (Weapon)",    app::kCatPlHitbox,  MHW_OVL_COL32(255, 220, 26,  255)},
            {"Palico / Otomo",            app::kCatOtomo,     MHW_OVL_COL32(97,  199, 255, 255)},
            {"Monster Hurtbox",           app::kCatEmHurtbox, MHW_OVL_COL32(38,  242, 97,  255)},
            {"Monster Hitbox (Attack)",   app::kCatEmHitbox,  MHW_OVL_COL32(255, 42,  46,  255)},
            {"Body Pushbox (PL+EM)",      app::kCatPushbox,   MHW_OVL_COL32(184, 143, 255, 255)},
            {"Map Entities (Gimmicks)",   app::kCatEnvObject, MHW_OVL_COL32(56,  240, 194, 255)},
            {"Map Terrain (.SBC 3D)",     app::kCatStageMesh, MHW_OVL_COL32(240, 164, 62,  255)}
        };

        for (int i = 0; i < 8; ++i) {
            ui->PushIdInt(100 + i);
            ui->PushStyleColor(kMhwOvlColCheckMark, kCats[i].col);
            const std::uint32_t prevMask = vs->visMask;
            if (ui->CheckboxFlags(kCats[i].label, &vs->visMask, kCats[i].bit)) {
                if ((prevMask & kCats[i].bit) == 0U && (vs->visMask & kCats[i].bit) != 0U) {
                    EnsureVisEnabledViaHost();
                }
                stateMutated = true;
            }
            ui->PopStyleColor(1);
            ui->PopId();
        }
    }

    // ---- Section 2: Scene & 3D Terrain (.SBC Z-Buffer) ----
    if (ui->CollapsingHeader("Scene & Terrain (.SBC)", kMhwOvlTreeNodeDefaultOpen)) {
        static constexpr const char* kRadiusItems[4] = {"15m", "25m", "45m", "80m"};
        std::int32_t radIdx = std::clamp(vs->sbcRadiusIdx, 0, app::kSbcRadiusCount - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("SBC Radius", &radIdx, kRadiusItems, 4)) {
            vs->sbcRadiusIdx = radIdx;
            vs->visMask |= app::kCatStageMesh;
            EnsureVisEnabledViaHost();
            stateMutated = true;
        }

        static constexpr const char* kDepthItems[6] = {
            "SEMI 3D+RINGS", "OPAQUE 3D+RING", "OPAQUE 3D ONLY",
            "SEMI+RINGS ON", "SEMI 3D ONLY", "RAW WIREFRAME"
        };
        std::int32_t depthIdx = std::clamp(static_cast<int>(vs->depthMode), 0, static_cast<int>(app::DepthGuideMode::Count) - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("Terrain Style", &depthIdx, kDepthItems, 6)) {
            vs->depthMode = static_cast<app::DepthGuideMode>(depthIdx);
            if (vs->depthMode == app::DepthGuideMode::Opaque ||
                vs->depthMode == app::DepthGuideMode::OpaqueNoRings) {
                vs->visMask |= app::kCatStageMesh;
            }
            EnsureVisEnabledViaHost();
            stateMutated = true;
        }

        static constexpr const char* kTierItems[3] = {"LOW ONLY", "LOW + HIGH", "HIGH ONLY"};
        std::int32_t tierIdx = std::clamp(static_cast<int>(vs->sbcTier), 0, static_cast<int>(app::SbcMeshTier::Count) - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("SBC Tier", &tierIdx, kTierItems, 3)) {
            vs->sbcTier = static_cast<app::SbcMeshTier>(tierIdx);
            vs->visMask |= app::kCatStageMesh;
            EnsureVisEnabledViaHost();
            stateMutated = true;
        }

        static constexpr const char* kSpecialItems[6] = {"OFF", "GHOST", "LIGHT", "MEDIUM", "VIVID", "OPAQUE"};
        std::int32_t specIdx = std::clamp(static_cast<int>(vs->specialSbc), 0, static_cast<int>(app::SpecialSbcStyle::Count) - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("Special SBC", &specIdx, kSpecialItems, 6)) {
            vs->specialSbc = static_cast<app::SpecialSbcStyle>(specIdx);
            if (vs->specialSbc != app::SpecialSbcStyle::Off) {
                vs->visMask |= app::kCatStageMesh;
                EnsureVisEnabledViaHost();
            }
            stateMutated = true;
        }

        if (ui->Checkbox("Hide Monster Mesh", &vs->hideMonster)) {
            if (vs->hideMonster) EnsureVisEnabledViaHost();
            stateMutated = true;
        }

        static constexpr const char* kStageHideItems[3] = {"OFF", "KEEP INTERACT", "HIDE ALL MAP"};
        std::int32_t shIdx = std::clamp(static_cast<int>(vs->stageHide), 0, static_cast<int>(app::StageHideMode::Count) - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("Hide Map Mesh", &shIdx, kStageHideItems, 3)) {
            vs->stageHide = static_cast<app::StageHideMode>(shIdx);
            if (vs->stageHide != app::StageHideMode::Off) EnsureVisEnabledViaHost();
            stateMutated = true;
        }

        static constexpr const char* kBackdropItems[4] = {"OFF", "HIDE PL/VFX", "HIDE ALL 3D", "DIM 45%"};
        std::int32_t bdIdx = std::clamp(static_cast<int>(vs->backdrop), 0, static_cast<int>(app::BackdropMode::Count) - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("Canvas / Backdrop", &bdIdx, kBackdropItems, 4)) {
            vs->backdrop = static_cast<app::BackdropMode>(bdIdx);
            if (vs->backdrop != app::BackdropMode::Off) EnsureVisEnabledViaHost();
            stateMutated = true;
        }
    }

    // ---- Section 3: Line Width & Visual Appearance ----
    if (ui->CollapsingHeader("Lines & Appearance", kMhwOvlTreeNodeNone)) {
        static constexpr const char* kScaleItems[app::kLineScaleCount] = {
            "0.35x", "0.55x", "0.75x", "1.00x", "1.35x", "1.75x", "2.25x", "3.00x"
        };
        std::int32_t emLineIdx = std::clamp(vs->entityLineIdx, 0, app::kLineScaleCount - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("Entity Line Scale", &emLineIdx, kScaleItems, app::kLineScaleCount)) {
            vs->entityLineIdx = emLineIdx;
            EnsureVisEnabledViaHost();
            stateMutated = true;
        }

        std::int32_t sbcLineIdx = std::clamp(vs->sbcLineIdx, 0, app::kLineScaleCount - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("SBC Line Scale", &sbcLineIdx, kScaleItems, app::kLineScaleCount)) {
            vs->sbcLineIdx = sbcLineIdx;
            EnsureVisEnabledViaHost();
            stateMutated = true;
        }

        ui->SetNextItemWidth(ctrlW);
        if (ui->SliderFloat("Base Thickness", &cfg->lineThickness, 0.8f, 8.0f, "%.1f px")) {
            stateMutated = true;
        }

        ui->SetNextItemWidth(ctrlW);
        if (ui->SliderFloat("3D Opacity", &cfg->opacityScale, 0.10f, 1.50f, "%.2fx")) {
            stateMutated = true;
        }

        ui->SetNextItemWidth(ctrlW);
        if (ui->SliderFloat("SBC Fill Opacity", &cfg->sbcSurfaceOpacity, 0.10f, 3.00f, "%.2fx")) {
            stateMutated = true;
        }

        if (ui->Checkbox("Show HFI HUD & Callouts [\\]", &vs->showOverlay)) {
            stateMutated = true;
        }
    }

    // ---- Section 4: Freeze & 3D Frame History ----
    if (ui->CollapsingHeader("Freeze & Frame History", kMhwOvlTreeNodeNone)) {
        bool keepHitbox = freeze::IsKeepHitboxesActive();
        if (ui->Checkbox("Keep Hitboxes Active [J]", &keepHitbox)) {
            freeze::SetKeepHitboxesActive(keepHitbox);
            stateMutated = true;
        }

        bool wfBurst = freeze::IsWorldFreezeBurstEnabled();
        if (ui->Checkbox("World Freeze Delayed Burst", &wfBurst)) {
            freeze::SetWorldFreezeBurst(wfBurst);
            stateMutated = true;
        }
        if (wfBurst) {
            const std::uint32_t defCnt = freeze::BurstDeferredCount();
            if (defCnt > 0U) {
                char defBuf[48]{};
                std::snprintf(defBuf, sizeof(defBuf), "Deferred burst hits: %u", defCnt);
                ui->TextColored(MHW_OVL_COL32(255, 210, 72, 255), defBuf);
            }
        }

        if (ui->Checkbox("Block O/K/L/; Camera Keys", &cfg->blockCameraKeys)) {
            stateMutated = true;
        }

        static constexpr const char* kRecItems[3] = {"OFF", "LIVE + STEPS", "ALL (INCL WF)"};
        std::int32_t recIdx = std::clamp(static_cast<int>(vs->histRecMode), 0, static_cast<int>(app::HistRecordMode::Count) - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("History Record", &recIdx, kRecItems, 3)) {
            vs->histRecMode = static_cast<app::HistRecordMode>(recIdx);
            if (vs->histRecMode == app::HistRecordMode::Off) {
                coll::ResetHistory();
            } else {
                EnsureVisEnabledViaHost();
            }
            stateMutated = true;
        }

        // Visual History Timeline Bar
        const std::uint32_t hCnt = coll::HistFrameCount();
        const std::uint32_t hScrub = coll::HistScrubOffset();
        const float hFrac = (hCnt > 1U)
            ? std::clamp(1.0f - (static_cast<float>(hScrub) / static_cast<float>(hCnt - 1U)), 0.0f, 1.0f)
            : 0.0f;
        char hOverlay[48]{};
        if (hCnt == 0U) {
            std::snprintf(hOverlay, sizeof(hOverlay), "Empty (0F)");
        } else if (hScrub > 0U) {
            std::snprintf(hOverlay, sizeof(hOverlay), "T-%uF / %uF", hScrub, hCnt);
        } else {
            std::snprintf(hOverlay, sizeof(hOverlay), "LIVE (%uF)", hCnt);
        }
        ui->ProgressBar(hFrac, {avail.x, 16.0f * uiScale}, hOverlay,
                        (hScrub > 0U) ? MHW_OVL_COL32(56, 214, 250, 235) : MHW_OVL_COL32(64, 212, 128, 220));

        if (ui->SmallButton("Clear History")) {
            coll::ResetHistory();
            stateMutated = true;
        }

        static constexpr const char* kStackItems[app::kHistStackCount] = {
            "OFF", "3F", "5F", "10F", "15F", "20F", "30F", "60F"
        };
        std::int32_t stackIdx = std::clamp(vs->histStackIdx, 0, app::kHistStackCount - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("Onion-Skin Stack [;]", &stackIdx, kStackItems, app::kHistStackCount)) {
            vs->histStackIdx = stackIdx;
            if (vs->histStackIdx > 0) {
                if (vs->histRecMode == app::HistRecordMode::Off) {
                    vs->histRecMode = app::HistRecordMode::LiveAndSteps;
                }
                EnsureVisEnabledViaHost();
            }
            stateMutated = true;
        }

        static constexpr const char* kScopeItems[4] = {
            "ATK HITBOX", "ATK + PL HURT", "HURTBOXES", "ALL ENTITIES"
        };
        std::int32_t scopeIdx = std::clamp(static_cast<int>(vs->histStackScope), 0, static_cast<int>(app::HistStackScope::Count) - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("Stack Scope", &scopeIdx, kScopeItems, 4)) {
            vs->histStackScope = static_cast<app::HistStackScope>(scopeIdx);
            stateMutated = true;
        }
    }

    // ---- Section 5: Monster Parts Inspector ----
    const bool partsOpen = ui->CollapsingHeader("Monster Parts Inspector", kMhwOvlTreeNodeNone);
    g_partsSectionOpen.store(partsOpen, std::memory_order_relaxed);
    if (partsOpen) {
        const coll::EmInspectorPublicSnapshot& em = snap.emInspector;
        if (em.hasTarget) {
            char tgtBuf[96]{};
            std::snprintf(tgtBuf, sizeof(tgtBuf), "%s [%s #%u/%u] - %u parts",
                          em.targetName,
                          em.targetLarge ? "LARGE" : "SMALL",
                          em.targetSlot + 1U,
                          em.monsterCount,
                          em.partCount);
            ui->TextColored(MHW_OVL_COL32(105, 245, 175, 255), tgtBuf);
        } else {
            ui->TextDisabled("No active monster in scene (enter quest / training)");
        }

        static constexpr const char* kPartModeItems[3] = {"OFF", "HITZONE", "CLUTCH"};
        std::int32_t pmIdx = std::clamp(static_cast<int>(vs->emPartMode), 0, static_cast<int>(app::EmPartMode::Count) - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("Partition Mode", &pmIdx, kPartModeItems, 3)) {
            vs->emPartMode = static_cast<app::EmPartMode>(pmIdx);
            vs->emPartMask = 0xFFFFFFFFu;
            if (vs->emPartMode != app::EmPartMode::Off) EnsureEmPartVisViaHost(*vs);
            stateMutated = true;
        }

        static constexpr const char* kUnsItems[2] = {"HIDE", "GHOST OUTLINE"};
        std::int32_t unsIdx = std::clamp(static_cast<int>(vs->emUnsStyle), 0, static_cast<int>(app::EmUnselectedStyle::Count) - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("Unselected Parts", &unsIdx, kUnsItems, 2)) {
            vs->emUnsStyle = static_cast<app::EmUnselectedStyle>(unsIdx);
            stateMutated = true;
        }

        static constexpr const char* kLblItems[4] = {"PHYS+ELEM+EXT", "PHYS+EXTRACT", "ID+EXTRACT", "OFF"};
        std::int32_t lblIdx = std::clamp(static_cast<int>(vs->emLabelMode), 0, static_cast<int>(app::EmPartLabelMode::Count) - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("2D Part Callouts", &lblIdx, kLblItems, 4)) {
            vs->emLabelMode = static_cast<app::EmPartLabelMode>(lblIdx);
            stateMutated = true;
        }

        const int emSlots   = (em.monsterCount > 8U) ? 8 : static_cast<int>(em.monsterCount);
        const int maxScopes = 2 + emSlots;
        static constexpr const char* kScopeLabels[10] = {
            "AUTO (SOLO)", "AUTO (+OTHERS)",
            "LOCK #1", "LOCK #2", "LOCK #3", "LOCK #4",
            "LOCK #5", "LOCK #6", "LOCK #7", "LOCK #8"
        };
        std::int32_t tgtScope = std::clamp(vs->emTargetScope, 0, maxScopes - 1);
        ui->SetNextItemWidth(ctrlW);
        if (ui->Combo("Target Monster", &tgtScope, kScopeLabels, maxScopes)) {
            vs->emTargetScope = tgtScope;
            stateMutated = true;
        }

        // Quick Part Mask Controls
        if (em.partCount > 0U) {
            if (ui->SmallButton("All Parts")) {
                if (vs->emPartMode == app::EmPartMode::Off) vs->emPartMode = app::EmPartMode::Hitzone;
                vs->emPartMask = 0xFFFFFFFFu;
                EnsureEmPartVisViaHost(*vs);
                stateMutated = true;
            }
            ui->SameLine(0.0f, -1.0f);
            if (ui->SmallButton("Solo Next")) {
                if (vs->emPartMode == app::EmPartMode::Off) vs->emPartMode = app::EmPartMode::Hitzone;
                int curSolo = -1;
                (void)CountSelectedEmParts(vs->emPartMask, em.partCount, curSolo);
                const std::uint32_t lim = (em.partCount <= 32U) ? em.partCount : 32U;
                const int nextSolo = (curSolo >= 0) ? ((curSolo + 1) % static_cast<int>(lim)) : 0;
                vs->emPartMask = 1U << static_cast<std::uint32_t>(nextSolo);
                EnsureEmPartVisViaHost(*vs);
                stateMutated = true;
            }
            ui->SameLine(0.0f, -1.0f);
            if (ui->SmallButton("None")) {
                if (vs->emPartMode == app::EmPartMode::Off) vs->emPartMode = app::EmPartMode::Hitzone;
                vs->emPartMask = 0U;
                stateMutated = true;
            }

            // Compact Parts Table (fits ~28% narrow drawer cleanly)
            const std::uint32_t tableFlags =
                kMhwOvlTableRowBg |
                kMhwOvlTableBordersInnerH |
                kMhwOvlTableSizingStretchProp |
                kMhwOvlTableScrollY;
            const float tblH = std::clamp(static_cast<float>(em.partCount + 1U) * 24.0f * uiScale,
                                          90.0f * uiScale, 260.0f * uiScale);
            if (ui->BeginTable("##hfi_em_parts", 4, tableFlags, {avail.x, tblH})) {
                ui->TableSetupScrollFreeze(0, 1);
                ui->TableSetupColumn("Part",  kMhwOvlTableColWidthStretch, 1.35f);
                ui->TableSetupColumn("Ext",   kMhwOvlTableColWidthFixed,   30.0f * uiScale);
                ui->TableSetupColumn("S/B/A", kMhwOvlTableColWidthStretch, 1.05f);
                ui->TableSetupColumn("F/W/T/I/D", kMhwOvlTableColWidthStretch, 1.45f);
                ui->TableHeadersRow();

                for (std::uint32_t p = 0; p < em.partCount && p < 32U; ++p) {
                    const coll::EmPartRowSnapshot& pi = em.parts[p];
                    const std::uint32_t bit = 1U << p;
                    bool on = (vs->emPartMask & bit) != 0U;
                    float rgb[3]{0.2f, 0.95f, 0.45f};
                    coll::GetEmPartPaletteRgb(pi.colorIdx, rgb);

                    ui->TableNextRow(0.0f);
                    ui->PushIdInt(500 + static_cast<int>(p));

                    // Col 0: Checkbox + Colored Part Label
                    ui->TableNextColumn();
                    ui->PushStyleColor(kMhwOvlColCheckMark, ColRgb3A(rgb, 1.0f));
                    char pLbl[44]{};
                    std::snprintf(pLbl, sizeof(pLbl), "%s##p", pi.rowLabel);
                    if (ui->Checkbox(pLbl, &on)) {
                        if (vs->emPartMode == app::EmPartMode::Off) vs->emPartMode = app::EmPartMode::Hitzone;
                        if (on) {
                            vs->emPartMask |= bit;
                            EnsureEmPartVisViaHost(*vs);
                        } else {
                            vs->emPartMask &= ~bit;
                        }
                        stateMutated = true;
                    }
                    ui->PopStyleColor(1);

                    // Col 1: Extract
                    ui->TableNextColumn();
                    if (!pi.isNoClaw && !pi.isAuxCenter && pi.extract >= 0 && pi.extract <= 3) {
                        float extRgb[3]{1.0f, 1.0f, 1.0f};
                        coll::GetExtractPaletteRgb(pi.extract, extRgb);
                        char eb[8]{};
                        std::snprintf(eb, sizeof(eb), "[%s]", coll::ExtractTagStr(pi.extract));
                        ui->TextColored(ColRgb3A(extRgb, on ? 1.0f : 0.45f), eb);
                    } else {
                        ui->TextDisabled("-");
                    }

                    // Col 2: Physical HZV S/B/A
                    ui->TableNextColumn();
                    if (pi.isNoClaw) {
                        ui->TextDisabled("NO-CLAW");
                    } else if (pi.isAuxCenter) {
                        ui->TextDisabled("CENTER");
                    } else if (pi.slash >= 0) {
                        char physBuf[20]{};
                        std::snprintf(physBuf, sizeof(physBuf), "%d/%d/%d",
                                      static_cast<int>(pi.slash),
                                      static_cast<int>(pi.blunt),
                                      static_cast<int>(pi.shot));
                        const MhwOvlCol32 pCol = pi.tenderized
                            ? MHW_OVL_COL32(255, 224, 72, on ? 255 : 130)
                            : (on ? MHW_OVL_COL32(236, 240, 248, 255) : MHW_OVL_COL32(138, 146, 160, 210));
                        ui->TextColored(pCol, physBuf);
                    } else {
                        ui->TextDisabled("--");
                    }

                    // Col 3: Elemental HZV F/W/T/I/D
                    ui->TableNextColumn();
                    if (!pi.isNoClaw && !pi.isAuxCenter && pi.fire >= 0) {
                        char elemBuf[28]{};
                        std::snprintf(elemBuf, sizeof(elemBuf), "%d/%d/%d/%d/%d",
                                      static_cast<int>(pi.fire),
                                      static_cast<int>(pi.water),
                                      static_cast<int>(pi.thunder),
                                      static_cast<int>(pi.ice),
                                      static_cast<int>(pi.dragon));
                        ui->TextColored(on ? MHW_OVL_COL32(198, 224, 250, 255)
                                           : MHW_OVL_COL32(126, 134, 148, 200),
                                        elemBuf);
                    } else {
                        char cntBuf[18]{};
                        std::snprintf(cntBuf, sizeof(cntBuf), "%uH+%uP", pi.hurtCount, pi.pushCount);
                        ui->TextDisabled(cntBuf);
                    }

                    ui->PopId();
                }
                ui->EndTable();
            }
        }
    }

    // ---- Section 6: Hotkeys & Backend Info ----
    if (ui->CollapsingHeader("Hotkeys & Coexistence", kMhwOvlTreeNodeNone)) {
        char kVis[16]{}, kFrz[16]{}, kWfrz[16]{}, kKeep[16]{}, kStep[16]{}, kBack[16]{};
        char kStk[16]{}, kPan[16]{}, kOvl[16]{}, kSusp[16]{};
        app::VirtualKeyShortLabel(cfg->vkToggleVis,     kVis);
        app::VirtualKeyShortLabel(cfg->vkToggleFreeze,  kFrz);
        app::VirtualKeyShortLabel(cfg->vkFreezeOthers,  kWfrz);
        app::VirtualKeyShortLabel(cfg->vkPersistHitbox, kKeep);
        app::VirtualKeyShortLabel(cfg->vkStepFrame,     kStep);
        app::VirtualKeyShortLabel(cfg->vkStepBack,      kBack);
        app::VirtualKeyShortLabel(cfg->vkHistStack,     kStk);
        app::VirtualKeyShortLabel(cfg->vkCycleFilter,   kPan);
        app::VirtualKeyShortLabel(cfg->vkToggleOverlay, kOvl);
        app::VirtualKeyShortLabel(cfg->vkTogglePlugin,  kSusp);

        char hkBuf[256]{};
        std::snprintf(hkBuf, sizeof(hkBuf),
                      "[%s] Vis  [%s] Full Freeze  [%s] World Freeze  [%s] Keep Hitbox\n"
                      "[%s] +1F  [%s] -1F (Shift=LIVE)  [%s] Stack  [%s] Open This Tab\n"
                      "[%s] HFI HUD  [%s] Suspend HFI",
                      kVis, kFrz, kWfrz, kKeep, kStep, kBack, kStk, kPan, kOvl, kSusp);
        ui->TextWrapped(hkBuf);

        char envBuf[128]{};
        std::snprintf(envBuf, sizeof(envBuf),
                      "Hosted by mhw_overlay (%s | %ux%u | 3D Z-buffer pass active)",
                      ctx->display.isDx12 ? "DX12" : "DX11",
                      ctx->display.width, ctx->display.height);
        ui->TextDisabled(envBuf);
    }

    if (stateMutated && g_host.SyncSceneAndWorkBits) {
        g_host.SyncSceneAndWorkBits();
    }
}

} // namespace

void Init(const HostCallbacks& cb) noexcept {
    g_host = cb;
}

bool TryAcquireAndRegister() noexcept {
    if (g_hosted.load(std::memory_order_acquire)) return true;

    const MhwOverlayApi* api = MhwOverlay_TryAcquire();
    if (!api) return false;

    std::lock_guard<std::mutex> lk(g_regMx);
    if (g_hosted.load(std::memory_order_relaxed)) return true;

    MhwOverlayTabDesc tabDesc{};
    tabDesc.structSize = static_cast<std::uint32_t>(sizeof(tabDesc));
    tabDesc.id         = "hfi.main";
    tabDesc.ownerMod   = "mhw_hfi";
    tabDesc.label      = "HFI / Hitbox";
    tabDesc.sortOrder  = 20;
    tabDesc.onDrawTab  = &OnDrawHfiTab;
    tabDesc.userData   = nullptr;
    const MhwOverlayTabHandle tabH = api->layers->RegisterTab(&tabDesc);

    MhwOverlayLayerDesc worldDesc{};
    worldDesc.structSize  = static_cast<std::uint32_t>(sizeof(worldDesc));
    worldDesc.id          = "hfi.world2d";
    worldDesc.ownerMod    = "mhw_hfi";
    worldDesc.displayName = "HFI Part Callouts (2D)";
    worldDesc.bucket      = kMhwOverlayBucketBackground;
    worldDesc.zOrder      = 20;
    worldDesc.flags       = kMhwOverlayLayerFlagVisibleByDefault |
                            kMhwOverlayLayerFlagHideInCleanShot |
                            kMhwOverlayLayerFlagAllowOpacity;
    worldDesc.onRender    = &OnRenderHfiBackground;
    worldDesc.userData    = nullptr;
    const MhwOverlayLayerHandle worldH = api->layers->RegisterLayer(&worldDesc);

    MhwOverlayLayerDesc hudDesc{};
    hudDesc.structSize  = static_cast<std::uint32_t>(sizeof(hudDesc));
    hudDesc.id          = "hfi.hud";
    hudDesc.ownerMod    = "mhw_hfi";
    hudDesc.displayName = "HFI Status & Frame HUD";
    hudDesc.bucket      = kMhwOverlayBucketHud;
    hudDesc.zOrder      = 20;
    hudDesc.flags       = kMhwOverlayLayerFlagVisibleByDefault |
                          kMhwOverlayLayerFlagHideInCleanShot |
                          kMhwOverlayLayerFlagAllowOpacity;
    hudDesc.onRender    = &OnRenderHfiHud;
    hudDesc.userData    = nullptr;
    const MhwOverlayLayerHandle hudH = api->layers->RegisterLayer(&hudDesc);

    if (tabH == MHW_OVERLAY_INVALID_HANDLE &&
        worldH == MHW_OVERLAY_INVALID_HANDLE &&
        hudH == MHW_OVERLAY_INVALID_HANDLE) {
        return false;
    }

    g_api              = api;
    g_tabHandle        = tabH;
    g_worldLayerHandle = worldH;
    g_hudLayerHandle   = hudH;
    g_hosted.store(true, std::memory_order_release);

    app::Log("overlay: acquired mhw_overlay.dll (abi=%u, build=%u); registered tab=0x%llX world2d=0x%llX hud=0x%llX (3D Z-buffer pass preserved)",
             api->abiVersion,
             api->runtimeBuild,
             static_cast<unsigned long long>(tabH),
             static_cast<unsigned long long>(worldH),
             static_cast<unsigned long long>(hudH));
    return true;
}

bool IsHosted() noexcept {
    return g_hosted.load(std::memory_order_acquire);
}

bool IsCapturingKeyboard() noexcept {
    if (!g_hosted.load(std::memory_order_acquire)) return false;
    const MhwOverlayApi* api = g_api;
    if (!api || !api->input || !api->input->IsCapturingKeyboard) return false;
    return api->input->IsCapturingKeyboard();
}

bool IsCapturingGamepad() noexcept {
    if (!g_hosted.load(std::memory_order_acquire)) return false;
    const MhwOverlayApi* api = g_api;
    if (!api || !api->input || !api->input->IsCapturingGamepad) return false;
    return api->input->IsCapturingGamepad();
}

bool IsPartsSectionOpen() noexcept {
    return g_partsSectionOpen.load(std::memory_order_relaxed);
}

void ToggleHfiTabInPanel() noexcept {
    if (!g_hosted.load(std::memory_order_acquire)) return;
    const MhwOverlayApi* api = g_api;
    if (!api || !api->layers || g_tabHandle == MHW_OVERLAY_INVALID_HANDLE) return;

    const bool open = api->layers->IsPanelOpen();
    const MhwOverlayTabHandle active = api->layers->GetActiveTab();
    if (open && active == g_tabHandle) {
        api->layers->SetPanelOpen(false);
    } else {
        if (api->layers->IsCleanScreenshotMode()) {
            api->layers->SetCleanScreenshotMode(false);
        }
        api->layers->SetActiveTab(g_tabHandle);
        api->layers->SetPanelOpen(true);
    }
}

void Shutdown() noexcept {
    std::lock_guard<std::mutex> lk(g_regMx);
    if (!g_hosted.exchange(false, std::memory_order_acq_rel)) return;

    const MhwOverlayApi* api = g_api;
    g_api = nullptr;
    g_partsSectionOpen.store(false, std::memory_order_relaxed);

    if (api && api->layers) {
        if (g_hudLayerHandle != MHW_OVERLAY_INVALID_HANDLE) {
            api->layers->UnregisterLayer(g_hudLayerHandle);
            g_hudLayerHandle = MHW_OVERLAY_INVALID_HANDLE;
        }
        if (g_worldLayerHandle != MHW_OVERLAY_INVALID_HANDLE) {
            api->layers->UnregisterLayer(g_worldLayerHandle);
            g_worldLayerHandle = MHW_OVERLAY_INVALID_HANDLE;
        }
        if (g_tabHandle != MHW_OVERLAY_INVALID_HANDLE) {
            api->layers->UnregisterTab(g_tabHandle);
            g_tabHandle = MHW_OVERLAY_INVALID_HANDLE;
        }
    }
    app::Log("overlay: unregistered HFI tab & 2D layers from mhw_overlay.dll");
}

} // namespace ovl
