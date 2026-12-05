#pragma once
#include "game_freeze.h"
#include "log_config.h"
#include <windows.h>
#include <cstdint>

namespace render {

// Called from cD3DRender::present hook (or mhw_overlay pre-ImGui callback) before SwapChain->Present.
// When suppress2dOverlay is true (hosted by mhw_overlay.dll), renders only 3D depth-clipped .sbc/hitbox
// passes + Pass 4 game UI restore, and skips 5x7 bitmap 2D HUD/panel passes.
void OnPresent(std::uintptr_t exeBase,
               std::uintptr_t d3dRender,
               bool visEnabled,
               freeze::Mode freezeMode,
               const app::ViewFilterState& viewState,
               const app::Config& cfg,
               app::HudToast toast,
               bool suppress2dOverlay = false,
               bool inspectPartsActive = false,
               float fallbackScreenW = 1920.0f,
               float fallbackScreenH = 1080.0f);

HWND GetGameWindow(std::uintptr_t d3dRender);
void Shutdown();

} // namespace render
