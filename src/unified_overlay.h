#pragma once
#include "game_freeze.h"
#include "log_config.h"
#include <cstdint>

namespace ovl {

struct HostCallbacks {
    std::uintptr_t        (*GetExeBase)()                                            = nullptr;
    app::Config*          (*GetConfig)()                                             = nullptr;
    app::ViewFilterState* (*GetViewState)()                                          = nullptr;
    bool                  (*IsVisEnabled)()                                          = nullptr;
    void                  (*SetVisEnabled)(bool enabled)                             = nullptr;
    bool                  (*IsSuspended)()                                           = nullptr;
    void                  (*ToggleSuspended)()                                       = nullptr;
    void                  (*OnPreOverlayRender)(float screenW,
                                                float screenH,
                                                bool inspectPartsActive,
                                                bool forceHudRefresh)                = nullptr;
    void                  (*SyncSceneAndWorkBits)()                                  = nullptr;
};

// Initializes callback bindings (does NOT acquire mhw_overlay.dll yet).
void Init(const HostCallbacks& cb) noexcept;

// Attempts lazy acquisition of mhw_overlay.dll via MhwOverlay_TryAcquire() and registers:
//   - Tab   "hfi.main"    ("HFI / Hitbox", order 20)
//   - Layer "hfi.world2d" (kMhwOverlayBucketBackground, order 20: 2D projected part callouts)
//   - Layer "hfi.hud"     (kMhwOverlayBucketHud, order 20: status banner, frame readout, freeze pill)
// Safe to retry periodically because Stracker's Loader loads mhw_hfi.dll before mhw_overlay.dll.
// Returns true once acquired & registered.
bool TryAcquireAndRegister() noexcept;

// Fast lock-free check whether mhw_overlay.dll has been acquired and is hosting 2D UI/HUD.
bool IsHosted() noexcept;

// Returns true when mhw_overlay.dll is actively capturing keyboard/gamepad (interactive drawer open).
// Returns false in standalone mode and in Pinned Read-Only mode.
bool IsCapturingKeyboard() noexcept;
bool IsCapturingGamepad() noexcept;

// Returns true when the Monster Parts Inspector section in the HFI tab is expanded.
bool IsPartsSectionOpen() noexcept;

// Invoked when the user presses [P] or sends $show_panel while hosted by mhw_overlay.dll:
// toggles the unified panel directly onto the "HFI / Hitbox" tab instead of opening the legacy 5x7 panel.
void ToggleHfiTabInPanel() noexcept;

// Cleanly unregisters tab and layers before DLL_PROCESS_DETACH.
void Shutdown() noexcept;

} // namespace ovl
