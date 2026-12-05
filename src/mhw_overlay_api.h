#ifndef MHW_OVERLAY_API_H_INCLUDED
#define MHW_OVERLAY_API_H_INCLUDED

/*
 * mhw_overlay_api.h -- Pure-C11 ABI v1 for mhw_overlay.dll
 *
 * Lean Pure-2D Unified Overlay Middleware (Keyboard + Gamepad Navigation Only):
 *  - ONE unified panel with a fixed vertical left tab sidebar + scrollable right content pane.
 *  - Always-on non-interactive 2D Background / HUD layers (for hitboxes, status pills, etc.).
 *  - Keyboard + Gamepad navigation ONLY (zero mouse/cursor capture complexity).
 *  - Zero <windows.h>, <d3d11.h>, <d3d12.h>, or Dear ImGui dependencies.
 *  - Win32 macro-safe identifiers (safe whether included before or after <windows.h>).
 *  - Forward-compatible append-only structSize versioning on every sub-table.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(MHW_OVERLAY_STANDALONE_LOADER) && !defined(_WINBASE_) && !defined(_WINDOWS_)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define MHW_OVERLAY_MAGIC           0x4C564F4DU /* 'MOVL' */
#define MHW_OVERLAY_API_VERSION     1U
#define MHW_OVERLAY_RUNTIME_BUILD   3U
#define MHW_OVERLAY_DLL_NAME_A      "mhw_overlay.dll"
#define MHW_OVERLAY_DLL_NAME_W      L"mhw_overlay.dll"
#define MHW_OVERLAY_EXPORT_NAME     "MhwOverlay_GetApi"

#if defined(_MSC_VER)
#define MHW_OVERLAY_CALL __fastcall
#define MHW_OVERLAY_INLINE static __inline
#elif defined(__cplusplus) || (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L)
#define MHW_OVERLAY_CALL
#define MHW_OVERLAY_INLINE static inline
#else
#define MHW_OVERLAY_CALL
#define MHW_OVERLAY_INLINE static
#endif

/* ---- Handles & Primitive POD Types ---- */

typedef uint64_t MhwOverlayTabHandle;
typedef uint64_t MhwOverlayLayerHandle;
typedef uint64_t MhwOverlayTexHandle;
typedef uint64_t MhwOverlayHotkeyHandle;
typedef uint32_t MhwOvlCol32; /* 0xAABBGGRR (matches Dear ImGui IM_COL32) */

#define MHW_OVERLAY_INVALID_HANDLE  ((uint64_t)0U)

#define MHW_OVL_COL32(r, g, b, a)                                              \
    ((MhwOvlCol32)(                                                            \
        (((uint32_t)((uint8_t)(a))) << 24) |                                   \
        (((uint32_t)((uint8_t)(b))) << 16) |                                   \
        (((uint32_t)((uint8_t)(g))) << 8)  |                                   \
        ((uint32_t)((uint8_t)(r)))))

#pragma pack(push, 8)

typedef struct MhwOvlVec2 {
    float x;
    float y;
} MhwOvlVec2;

/* ---- Enums & Bitmasks (passed as uint32_t across ABI) ---- */

typedef enum MhwOverlayLayerBucket {
    kMhwOverlayBucketBackground = 0, /* Always-on 2D background beneath UI (e.g. projected hitboxes) */
    kMhwOverlayBucketHud        = 1, /* Always-on 2D HUD pills/bars/readouts */
    kMhwOverlayBucketCount      = 2
} MhwOverlayLayerBucket;

typedef enum MhwOverlayLayerFlags {
    kMhwOverlayLayerFlagNone             = 0U,
    kMhwOverlayLayerFlagVisibleByDefault = (1U << 0),
    kMhwOverlayLayerFlagHideInCleanShot  = (1U << 1),
    kMhwOverlayLayerFlagAllowOpacity     = (1U << 2)
} MhwOverlayLayerFlags;

typedef enum MhwOverlayHdrMode {
    kMhwOverlayHdrModeSdr     = 0,
    kMhwOverlayHdrModeHdr10Pq = 1,
    kMhwOverlayHdrModeScRgb   = 2
} MhwOverlayHdrMode;

typedef enum MhwOverlayDrawTarget {
    kMhwOverlayDrawTargetWindow     = 0, /* Active tab content region */
    kMhwOverlayDrawTargetBackground = 1, /* Full-screen background behind panel */
    kMhwOverlayDrawTargetForeground = 2  /* Full-screen foreground above panel */
} MhwOverlayDrawTarget;

typedef enum MhwOverlayTextFlags {
    kMhwOverlayTextFlagNone       = 0U,
    kMhwOverlayTextFlagOutline    = (1U << 0),
    kMhwOverlayTextFlagDropShadow = (1U << 1),
    kMhwOverlayTextFlagCenterX    = (1U << 2),
    kMhwOverlayTextFlagRightAlign = (1U << 3),
    kMhwOverlayTextFlagCenterY    = (1U << 4)
} MhwOverlayTextFlags;

typedef enum MhwOverlayKeyMods {
    kMhwOverlayModNone  = 0U,
    kMhwOverlayModCtrl  = (1U << 0),
    kMhwOverlayModShift = (1U << 1),
    kMhwOverlayModAlt   = (1U << 2)
} MhwOverlayKeyMods;

typedef enum MhwOverlayGamepadBtn {
    kMhwOvlPadNone      = 0U,
    kMhwOvlPadDpadUp    = (1U << 0),
    kMhwOvlPadDpadDown  = (1U << 1),
    kMhwOvlPadDpadLeft  = (1U << 2),
    kMhwOvlPadDpadRight = (1U << 3),
    kMhwOvlPadStart     = (1U << 4),
    kMhwOvlPadBack      = (1U << 5),
    kMhwOvlPadL3        = (1U << 6),
    kMhwOvlPadR3        = (1U << 7),
    kMhwOvlPadLB        = (1U << 8),
    kMhwOvlPadRB        = (1U << 9),
    kMhwOvlPadA         = (1U << 10),
    kMhwOvlPadB         = (1U << 11),
    kMhwOvlPadX         = (1U << 12),
    kMhwOvlPadY         = (1U << 13)
} MhwOverlayGamepadBtn;

typedef enum MhwOverlayHotkeyFlags {
    kMhwOverlayHotkeyFlagNone             = 0U,
    kMhwOverlayHotkeyFlagIgnoreWhenTyping = (1U << 0),
    kMhwOverlayHotkeyFlagConsumeKey       = (1U << 1),
    kMhwOverlayHotkeyFlagAllowRepeat      = (1U << 2)
} MhwOverlayHotkeyFlags;

typedef enum MhwOvlWinFlags {
    kMhwOvlWinFlagNone                = 0U,
    kMhwOvlWinFlagNoScrollbar         = (1U << 0),
    kMhwOvlWinFlagAlwaysAutoResize    = (1U << 1),
    kMhwOvlWinFlagNoBackground        = (1U << 2),
    kMhwOvlWinFlagHorizontalScrollbar = (1U << 3),
    kMhwOvlWinFlagNoNavInputs         = (1U << 4)
} MhwOvlWinFlags;

typedef enum MhwOverlayHudFlags {
    MHW_OVL_HUD_NONE            = 0U,
    MHW_OVL_HUD_NO_BACKGROUND   = (1U << 0),
    MHW_OVL_HUD_NO_BORDER       = (1U << 1),
    MHW_OVL_HUD_COMPACT_PADDING = (1U << 2)
} MhwOverlayHudFlags;

typedef enum MhwOvlChildFlags {
    kMhwOvlChildFlagNone                   = 0U,
    kMhwOvlChildFlagBorders                = (1U << 0),
    kMhwOvlChildFlagAlwaysUseWindowPadding = (1U << 1),
    kMhwOvlChildFlagAutoResizeX            = (1U << 2),
    kMhwOvlChildFlagAutoResizeY            = (1U << 3)
} MhwOvlChildFlags;

typedef enum MhwOvlInputTextFlags {
    kMhwOvlInputTextNone             = 0U,
    kMhwOvlInputTextCharsDecimal     = (1U << 0),
    kMhwOvlInputTextCharsHexadecimal = (1U << 1),
    kMhwOvlInputTextCharsNoBlank     = (1U << 2),
    kMhwOvlInputTextAutoSelectAll    = (1U << 3),
    kMhwOvlInputTextEnterReturnsTrue = (1U << 4),
    kMhwOvlInputTextReadOnly         = (1U << 5),
    kMhwOvlInputTextPassword         = (1U << 6)
} MhwOvlInputTextFlags;

typedef enum MhwOvlSelectableFlags {
    kMhwOvlSelectableNone              = 0U,
    kMhwOvlSelectableNoAutoClosePopups = (1U << 0),
    kMhwOvlSelectableSpanAllColumns    = (1U << 1),
    kMhwOvlSelectableDisabled          = (1U << 2)
} MhwOvlSelectableFlags;

typedef enum MhwOvlTreeNodeFlags {
    kMhwOvlTreeNodeNone           = 0U,
    kMhwOvlTreeNodeSelected       = (1U << 0),
    kMhwOvlTreeNodeFramed         = (1U << 1),
    kMhwOvlTreeNodeDefaultOpen    = (1U << 2),
    kMhwOvlTreeNodeLeaf           = (1U << 3),
    kMhwOvlTreeNodeBullet         = (1U << 4),
    kMhwOvlTreeNodeSpanAvailWidth = (1U << 5)
} MhwOvlTreeNodeFlags;

typedef enum MhwOvlTableFlags {
    kMhwOvlTableNone              = 0U,
    kMhwOvlTableRowBg             = (1U << 0),
    kMhwOvlTableBordersInnerH     = (1U << 1),
    kMhwOvlTableBordersOuterH     = (1U << 2),
    kMhwOvlTableBordersInnerV     = (1U << 3),
    kMhwOvlTableBordersOuterV     = (1U << 4),
    kMhwOvlTableBorders           = (1U << 1) | (1U << 2) | (1U << 3) | (1U << 4),
    kMhwOvlTableSizingFixedFit    = (1U << 5),
    kMhwOvlTableSizingStretchProp = (1U << 6),
    kMhwOvlTableSizingStretchSame = (1U << 7),
    kMhwOvlTableScrollX           = (1U << 8),
    kMhwOvlTableScrollY           = (1U << 9),
    kMhwOvlTableNoHostExtendX     = (1U << 10),
    kMhwOvlTablePadOuterX         = (1U << 11)
} MhwOvlTableFlags;

typedef enum MhwOvlTableColFlags {
    kMhwOvlTableColNone         = 0U,
    kMhwOvlTableColWidthStretch = (1U << 0),
    kMhwOvlTableColWidthFixed   = (1U << 1),
    kMhwOvlTableColNoHide       = (1U << 2)
} MhwOvlTableColFlags;

typedef enum MhwOvlTableBgTarget {
    kMhwOvlTableBgNone   = 0U,
    kMhwOvlTableBgRowBg0 = 1U,
    kMhwOvlTableBgRowBg1 = 2U,
    kMhwOvlTableBgCellBg = 3U
} MhwOvlTableBgTarget;

typedef enum MhwOvlStyleCol {
    kMhwOvlColText            = 0,
    kMhwOvlColTextDisabled    = 1,
    kMhwOvlColWindowBg        = 2,
    kMhwOvlColChildBg         = 3,
    kMhwOvlColPopupBg         = 4,
    kMhwOvlColBorder          = 5,
    kMhwOvlColFrameBg         = 6,
    kMhwOvlColFrameBgHovered  = 7,
    kMhwOvlColFrameBgActive   = 8,
    kMhwOvlColTitleBg         = 9,
    kMhwOvlColTitleBgActive   = 10,
    kMhwOvlColButton          = 11,
    kMhwOvlColButtonHovered   = 12,
    kMhwOvlColButtonActive    = 13,
    kMhwOvlColHeader          = 14,
    kMhwOvlColHeaderHovered   = 15,
    kMhwOvlColHeaderActive    = 16,
    kMhwOvlColSeparator       = 17,
    kMhwOvlColSliderGrab      = 18,
    kMhwOvlColSliderGrabActive = 19,
    kMhwOvlColCheckMark       = 20,
    kMhwOvlColTab             = 21,
    kMhwOvlColTabHovered      = 22,
    kMhwOvlColTabActive       = 23,
    kMhwOvlColPlotHistogram   = 24,
    kMhwOvlColTableRowBg      = 25,
    kMhwOvlColTableRowBgAlt   = 26,
    kMhwOvlColNavHighlight    = 27,
    kMhwOvlColCount           = 28
} MhwOvlStyleCol;

typedef enum MhwOvlStyleVar {
    kMhwOvlVarAlpha            = 0,  /* float */
    kMhwOvlVarWindowPadding    = 1,  /* MhwOvlVec2 */
    kMhwOvlVarWindowRounding   = 2,  /* float */
    kMhwOvlVarWindowBorderSize = 3,  /* float */
    kMhwOvlVarChildRounding    = 4,  /* float */
    kMhwOvlVarPopupRounding    = 5,  /* float */
    kMhwOvlVarFramePadding     = 6,  /* MhwOvlVec2 */
    kMhwOvlVarFrameRounding    = 7,  /* float */
    kMhwOvlVarFrameBorderSize  = 8,  /* float */
    kMhwOvlVarItemSpacing      = 9,  /* MhwOvlVec2 */
    kMhwOvlVarItemInnerSpacing = 10, /* MhwOvlVec2 */
    kMhwOvlVarIndentSpacing    = 11, /* float */
    kMhwOvlVarCellPadding      = 12, /* MhwOvlVec2 */
    kMhwOvlVarScrollbarSize    = 13, /* float */
    kMhwOvlVarGrabRounding     = 14, /* float */
    kMhwOvlVarTabRounding      = 15, /* float */
    kMhwOvlVarCount            = 16
} MhwOvlStyleVar;

/* ---- Forward Declarations ---- */

typedef struct MhwOverlayApi MhwOverlayApi;
typedef struct MhwOverlayFrameCtx MhwOverlayFrameCtx;
typedef struct MhwOverlayTabCtx MhwOverlayTabCtx;

typedef void (MHW_OVERLAY_CALL *MhwOverlayTabDrawFn)(
    const MhwOverlayTabCtx* ctx,
    void* userData);

typedef void (MHW_OVERLAY_CALL *MhwOverlayRenderFn)(
    const MhwOverlayFrameCtx* ctx,
    void* userData);

typedef void (MHW_OVERLAY_CALL *MhwOverlayHotkeyFn)(
    MhwOverlayHotkeyHandle handle,
    void* userData);

/* ---- Data Descriptors ---- */

typedef struct MhwOverlayDisplayInfo {
    uint32_t structSize;
    uint32_t width;
    uint32_t height;
    uint32_t clientWidth;
    uint32_t clientHeight;
    float    dpiScale;
    float    uiScale;
    float    hdrWhiteNits;
    float    deltaSec;
    uint32_t reserved0;
    uint64_t frameIndex;
    uint8_t  isDx12;
    uint8_t  isHdr;
    uint8_t  hdrMode;             /* MhwOverlayHdrMode */
    uint8_t  panelOpen;
    uint8_t  cleanScreenshotMode;
    uint8_t  gamepadConnected;
    uint8_t  gameTextInputActive;
    uint8_t  reserved1;
} MhwOverlayDisplayInfo;

struct MhwOverlayTabCtx {
    uint32_t              structSize;
    uint32_t              reserved0;
    const MhwOverlayApi*  api;
    MhwOverlayTabHandle   tab;
    MhwOverlayDisplayInfo display;
};

struct MhwOverlayFrameCtx {
    uint32_t              structSize;
    uint32_t              reserved0;
    const MhwOverlayApi*  api;
    MhwOverlayLayerHandle layer;
    MhwOverlayDisplayInfo display;
    float                 layerOpacity;
    uint32_t              reserved1;
};

typedef struct MhwOverlayTabDesc {
    uint32_t            structSize;
    uint32_t            reserved0;
    const char*         id;        /* Stable unique key (e.g. "mhw_tas") */
    const char*         ownerMod;  /* Human-readable mod tag */
    const char*         label;     /* Label shown in left vertical tab sidebar */
    int32_t             sortOrder; /* Lower appears higher in sidebar (built-in Overlay is last) */
    uint32_t            reserved1;
    MhwOverlayTabDrawFn onDrawTab; /* Called on RenderingThread when panel is open & tab active */
    void*               userData;
} MhwOverlayTabDesc;

typedef struct MhwOverlayLayerDesc {
    uint32_t           structSize;
    uint32_t           reserved0;
    const char*        id;          /* Stable unique key for INI persistence */
    const char*        ownerMod;    /* Human-readable mod tag */
    const char*        displayName; /* Shown in built-in Overlay tab */
    uint32_t           bucket;      /* MhwOverlayLayerBucket (Background or Hud) */
    int32_t            zOrder;      /* Lower draws first within bucket */
    uint32_t           flags;       /* MhwOverlayLayerFlags bitmask */
    uint32_t           reserved1;
    MhwOverlayRenderFn onRender;    /* Called on RenderingThread whenever visible */
    void*              userData;
} MhwOverlayLayerDesc;

typedef struct MhwOverlayHotkeyDesc {
    uint32_t           structSize;
    uint32_t           reserved0;
    const char*        id;          /* Stable unique key */
    const char*        ownerMod;    /* Human-readable mod tag */
    const char*        displayName; /* Shown in Overlay tab Hotkeys section */
    uint32_t           vkCode;      /* Win32 virtual key code (0 = unbound) */
    uint32_t           modifiers;   /* MhwOverlayKeyMods bitmask */
    uint32_t           flags;       /* MhwOverlayHotkeyFlags bitmask */
    uint32_t           reserved1;
    MhwOverlayHotkeyFn onTrigger;   /* Optional callback (runs on RenderingThread) */
    void*              userData;
} MhwOverlayHotkeyDesc;

/* ---- Sub-Table 1: Unified Panel Tabs & 2D HUD Layers ---- */

typedef struct MhwOverlayLayerApi {
    uint32_t structSize;
    uint32_t reserved0;

    /* Unified Panel vertical sidebar tabs */
    MhwOverlayTabHandle   (MHW_OVERLAY_CALL *RegisterTab)(const MhwOverlayTabDesc* desc);
    void                  (MHW_OVERLAY_CALL *UnregisterTab)(MhwOverlayTabHandle tab);
    void                  (MHW_OVERLAY_CALL *SetActiveTab)(MhwOverlayTabHandle tab);
    MhwOverlayTabHandle   (MHW_OVERLAY_CALL *GetActiveTab)(void);

    /* Always-on non-interactive 2D layers (Background / Hud) */
    MhwOverlayLayerHandle (MHW_OVERLAY_CALL *RegisterLayer)(const MhwOverlayLayerDesc* desc);
    void                  (MHW_OVERLAY_CALL *UnregisterLayer)(MhwOverlayLayerHandle layer);
    void                  (MHW_OVERLAY_CALL *SetLayerVisible)(MhwOverlayLayerHandle layer, bool visible);
    bool                  (MHW_OVERLAY_CALL *IsLayerVisible)(MhwOverlayLayerHandle layer);
    void                  (MHW_OVERLAY_CALL *SetLayerOpacity)(MhwOverlayLayerHandle layer, float opacity);
    float                 (MHW_OVERLAY_CALL *GetLayerOpacity)(MhwOverlayLayerHandle layer);

    /* Unified Panel & Global Modes */
    void                  (MHW_OVERLAY_CALL *SetPanelOpen)(bool open);
    bool                  (MHW_OVERLAY_CALL *IsPanelOpen)(void);
    void                  (MHW_OVERLAY_CALL *SetCleanScreenshotMode)(bool enabled);
    bool                  (MHW_OVERLAY_CALL *IsCleanScreenshotMode)(void);
    bool                  (MHW_OVERLAY_CALL *SaveConfigNow)(void);

    /* Move keyboard/gamepad focus directly into the active tab's Content pane (runtimeBuild >= 3). */
    void                  (MHW_OVERLAY_CALL *FocusTabContent)(void);
} MhwOverlayLayerApi;

/* ---- Sub-Table 2: Concise Pure-C Tab-Internal UI (Keyboard + Gamepad Nav) ---- */

typedef struct MhwOverlayUiApi {
    uint32_t structSize;
    uint32_t reserved0;

    /* Child Regions & Scrolling */
    bool       (MHW_OVERLAY_CALL *BeginChild)(const char* strId, MhwOvlVec2 size, uint32_t childFlags, uint32_t winFlags);
    void       (MHW_OVERLAY_CALL *EndChild)(void);
    MhwOvlVec2 (MHW_OVERLAY_CALL *GetContentRegionAvail)(void);
    float      (MHW_OVERLAY_CALL *GetScrollY)(void);
    void       (MHW_OVERLAY_CALL *SetScrollY)(float scrollY);

    /* Layout, Focus, ID & State */
    void       (MHW_OVERLAY_CALL *SameLine)(float offsetFromStartX, float spacing);
    void       (MHW_OVERLAY_CALL *SameLineOrWrap)(float neededWidth, bool drawSep);
    void       (MHW_OVERLAY_CALL *NewLine)(void);
    void       (MHW_OVERLAY_CALL *Spacing)(void);
    void       (MHW_OVERLAY_CALL *Separator)(void);
    void       (MHW_OVERLAY_CALL *SeparatorText)(const char* label);
    void       (MHW_OVERLAY_CALL *Indent)(float indentW);
    void       (MHW_OVERLAY_CALL *Unindent)(float indentW);
    void       (MHW_OVERLAY_CALL *BeginGroup)(void);
    void       (MHW_OVERLAY_CALL *EndGroup)(void);
    void       (MHW_OVERLAY_CALL *SetNextItemWidth)(float itemWidth);
    void       (MHW_OVERLAY_CALL *AlignTextToFramePadding)(void);
    void       (MHW_OVERLAY_CALL *SetKeyboardFocusHere)(int32_t offset);
    MhwOvlVec2 (MHW_OVERLAY_CALL *GetCursorScreenPos)(void);
    void       (MHW_OVERLAY_CALL *SetCursorScreenPos)(MhwOvlVec2 pos);
    MhwOvlVec2 (MHW_OVERLAY_CALL *CalcTextSize)(const char* text, float wrapWidth);
    float      (MHW_OVERLAY_CALL *GetFrameHeight)(void);
    float      (MHW_OVERLAY_CALL *GetTextLineHeightWithSpacing)(void);
    float      (MHW_OVERLAY_CALL *GetFontSize)(void);
    void       (MHW_OVERLAY_CALL *PushIdStr)(const char* strId);
    void       (MHW_OVERLAY_CALL *PushIdInt)(int32_t intId);
    void       (MHW_OVERLAY_CALL *PushIdPtr)(const void* ptrId);
    void       (MHW_OVERLAY_CALL *PopId)(void);
    void       (MHW_OVERLAY_CALL *BeginDisabled)(bool disabled);
    void       (MHW_OVERLAY_CALL *EndDisabled)(void);

    /* Text, Badges & Progress */
    void       (MHW_OVERLAY_CALL *Text)(const char* text);
    void       (MHW_OVERLAY_CALL *TextColored)(MhwOvlCol32 col, const char* text);
    void       (MHW_OVERLAY_CALL *TextDisabled)(const char* text);
    void       (MHW_OVERLAY_CALL *TextWrapped)(const char* text);
    void       (MHW_OVERLAY_CALL *BulletText)(const char* text);
    void       (MHW_OVERLAY_CALL *StatusPill)(const char* label, MhwOvlCol32 fillCol, MhwOvlCol32 borderCol, MhwOvlCol32 textCol);
    void       (MHW_OVERLAY_CALL *ProgressBar)(float fraction, MhwOvlVec2 size, const char* overlayText, MhwOvlCol32 fillColOverride);

    /* Buttons & Images */
    bool       (MHW_OVERLAY_CALL *Button)(const char* label, MhwOvlVec2 size);
    bool       (MHW_OVERLAY_CALL *SmallButton)(const char* label);
    bool       (MHW_OVERLAY_CALL *Selectable)(const char* label, bool selected, uint32_t flags, MhwOvlVec2 size);
    void       (MHW_OVERLAY_CALL *Image)(MhwOverlayTexHandle tex, MhwOvlVec2 size, MhwOvlVec2 uv0, MhwOvlVec2 uv1, MhwOvlCol32 tintCol, MhwOvlCol32 borderCol);
    bool       (MHW_OVERLAY_CALL *ImageButton)(const char* strId, MhwOverlayTexHandle tex, MhwOvlVec2 size, MhwOvlVec2 uv0, MhwOvlVec2 uv1, MhwOvlCol32 bgCol, MhwOvlCol32 tintCol);

    /* Inputs & Pickers */
    bool       (MHW_OVERLAY_CALL *Checkbox)(const char* label, bool* value);
    bool       (MHW_OVERLAY_CALL *CheckboxFlags)(const char* label, uint32_t* flags, uint32_t flagsValue);
    bool       (MHW_OVERLAY_CALL *RadioButton)(const char* label, bool active);
    bool       (MHW_OVERLAY_CALL *SliderFloat)(const char* label, float* value, float vMin, float vMax, const char* format);
    bool       (MHW_OVERLAY_CALL *SliderInt)(const char* label, int32_t* value, int32_t vMin, int32_t vMax, const char* format);
    bool       (MHW_OVERLAY_CALL *DragFloat)(const char* label, float* value, float speed, float vMin, float vMax, const char* format);
    bool       (MHW_OVERLAY_CALL *DragInt)(const char* label, int32_t* value, float speed, int32_t vMin, int32_t vMax, const char* format);
    bool       (MHW_OVERLAY_CALL *InputInt)(const char* label, int32_t* value, int32_t step, int32_t stepFast);
    bool       (MHW_OVERLAY_CALL *InputFloat)(const char* label, float* value, float step, float stepFast, const char* format);
    bool       (MHW_OVERLAY_CALL *InputText)(const char* label, char* buf, size_t bufCap, const char* hintOrNull, uint32_t flags);
    bool       (MHW_OVERLAY_CALL *Combo)(const char* label, int32_t* currentItem, const char* const* items, int32_t itemsCount);
    bool       (MHW_OVERLAY_CALL *BeginCombo)(const char* label, const char* previewValue);
    void       (MHW_OVERLAY_CALL *EndCombo)(void);
    bool       (MHW_OVERLAY_CALL *ColorEdit4)(const char* label, float rgba[4], bool alphaBar);

    /* Hierarchy, Sub-Tabs & Popups */
    bool       (MHW_OVERLAY_CALL *CollapsingHeader)(const char* label, uint32_t treeNodeFlags);
    bool       (MHW_OVERLAY_CALL *TreeNode)(const char* label, uint32_t treeNodeFlags);
    void       (MHW_OVERLAY_CALL *TreePop)(void);
    bool       (MHW_OVERLAY_CALL *BeginTabBar)(const char* strId);
    void       (MHW_OVERLAY_CALL *EndTabBar)(void);
    bool       (MHW_OVERLAY_CALL *BeginTabItem)(const char* label, bool* pOpen);
    void       (MHW_OVERLAY_CALL *EndTabItem)(void);
    void       (MHW_OVERLAY_CALL *OpenPopup)(const char* strId);
    bool       (MHW_OVERLAY_CALL *BeginPopup)(const char* strId, uint32_t winFlags);
    bool       (MHW_OVERLAY_CALL *BeginPopupModal)(const char* name, bool* pOpen, uint32_t winFlags);
    void       (MHW_OVERLAY_CALL *EndPopup)(void);
    void       (MHW_OVERLAY_CALL *CloseCurrentPopup)(void);
    bool       (MHW_OVERLAY_CALL *IsPopupOpen)(const char* strId);

    /* Tables */
    bool       (MHW_OVERLAY_CALL *BeginTable)(const char* strId, int32_t columns, uint32_t tableFlags, MhwOvlVec2 outerSize);
    void       (MHW_OVERLAY_CALL *EndTable)(void);
    void       (MHW_OVERLAY_CALL *TableSetupColumn)(const char* label, uint32_t colFlags, float initWidthOrWeight);
    void       (MHW_OVERLAY_CALL *TableSetupScrollFreeze)(int32_t cols, int32_t rows);
    void       (MHW_OVERLAY_CALL *TableHeadersRow)(void);
    void       (MHW_OVERLAY_CALL *TableNextRow)(float minRowHeight);
    bool       (MHW_OVERLAY_CALL *TableNextColumn)(void);
    bool       (MHW_OVERLAY_CALL *TableSetColumnIndex)(int32_t columnN);
    void       (MHW_OVERLAY_CALL *TableSetBgColor)(uint32_t bgTarget, MhwOvlCol32 col, int32_t columnN);

    /* Focus Queries & Style */
    bool       (MHW_OVERLAY_CALL *IsItemFocused)(void);
    bool       (MHW_OVERLAY_CALL *IsItemActive)(void);
    bool       (MHW_OVERLAY_CALL *IsItemActivated)(void);
    bool       (MHW_OVERLAY_CALL *IsItemDeactivatedAfterEdit)(void);
    MhwOvlVec2 (MHW_OVERLAY_CALL *GetItemRectMin)(void);
    MhwOvlVec2 (MHW_OVERLAY_CALL *GetItemRectMax)(void);
    void       (MHW_OVERLAY_CALL *PushStyleColor)(uint32_t styleCol, MhwOvlCol32 col);
    void       (MHW_OVERLAY_CALL *PopStyleColor)(int32_t count);
    void       (MHW_OVERLAY_CALL *PushStyleVarFloat)(uint32_t styleVar, float val);
    void       (MHW_OVERLAY_CALL *PushStyleVarVec2)(uint32_t styleVar, MhwOvlVec2 val);
    void       (MHW_OVERLAY_CALL *PopStyleVar)(int32_t count);
    void       (MHW_OVERLAY_CALL *PushFontScale)(float scale);
    void       (MHW_OVERLAY_CALL *PopFontScale)(void);

    /* Direct Non-Interactive HUD Widget Composition (append-only v1 extension).
     * Returns true when active; call EndHudWidget() ONLY when BeginHudWidget() returns true.
     * Automatically applies active 2D layer opacity (or global HUD opacity) & CleanScreenshot gating. */
    bool       (MHW_OVERLAY_CALL *BeginHudWidget)(const char* id, MhwOvlVec2 pos, MhwOvlVec2 pivot, float bgAlpha, uint32_t extraFlags);
    void       (MHW_OVERLAY_CALL *EndHudWidget)(void);
} MhwOverlayUiApi;

/* ---- Sub-Table 3: Pure-2D DrawList (Win32 Macro-Safe Add* Prefix) ---- */

typedef struct MhwOverlayDrawApi {
    uint32_t structSize;
    uint32_t reserved0;

    void (MHW_OVERLAY_CALL *AddLine)(uint32_t target, MhwOvlVec2 p1, MhwOvlVec2 p2, MhwOvlCol32 col, float thickness);
    void (MHW_OVERLAY_CALL *AddPolyline)(uint32_t target, const MhwOvlVec2* pts, int32_t count, MhwOvlCol32 col, bool closed, float thickness);
    void (MHW_OVERLAY_CALL *AddRect)(uint32_t target, MhwOvlVec2 pMin, MhwOvlVec2 pMax, MhwOvlCol32 col, float rounding, float thickness);
    void (MHW_OVERLAY_CALL *AddRectFilled)(uint32_t target, MhwOvlVec2 pMin, MhwOvlVec2 pMax, MhwOvlCol32 col, float rounding);
    void (MHW_OVERLAY_CALL *AddRectFilledMultiColor)(uint32_t target, MhwOvlVec2 pMin, MhwOvlVec2 pMax, MhwOvlCol32 colUL, MhwOvlCol32 colUR, MhwOvlCol32 colBR, MhwOvlCol32 colBL);
    void (MHW_OVERLAY_CALL *AddCircle)(uint32_t target, MhwOvlVec2 center, float radius, MhwOvlCol32 col, int32_t segments, float thickness);
    void (MHW_OVERLAY_CALL *AddCircleFilled)(uint32_t target, MhwOvlVec2 center, float radius, MhwOvlCol32 col, int32_t segments);
    void (MHW_OVERLAY_CALL *AddTriangleFilled)(uint32_t target, MhwOvlVec2 p1, MhwOvlVec2 p2, MhwOvlVec2 p3, MhwOvlCol32 col);
    void (MHW_OVERLAY_CALL *AddConvexPolyFilled)(uint32_t target, const MhwOvlVec2* pts, int32_t count, MhwOvlCol32 col);
    void (MHW_OVERLAY_CALL *AddText)(uint32_t target, MhwOvlVec2 pos, float fontSizePx, MhwOvlCol32 col, const char* text);
    void (MHW_OVERLAY_CALL *AddTextOutlined)(uint32_t target, MhwOvlVec2 pos, float fontSizePx, MhwOvlCol32 col, MhwOvlCol32 outlineCol, float shadowOffsetPx, uint32_t textFlags, const char* text);
    void (MHW_OVERLAY_CALL *AddImage)(uint32_t target, MhwOverlayTexHandle tex, MhwOvlVec2 pMin, MhwOvlVec2 pMax, MhwOvlVec2 uv0, MhwOvlVec2 uv1, MhwOvlCol32 tintCol, float rounding);
    void (MHW_OVERLAY_CALL *PushClipRect)(uint32_t target, MhwOvlVec2 pMin, MhwOvlVec2 pMax, bool intersectWithCurrent);
    void (MHW_OVERLAY_CALL *PopClipRect)(uint32_t target);
} MhwOverlayDrawApi;

/* ---- Sub-Table 4: Thread-Safe Dynamic RGBA8 Textures ---- */

typedef struct MhwOverlayTexApi {
    uint32_t structSize;
    uint32_t reserved0;

    MhwOverlayTexHandle (MHW_OVERLAY_CALL *CreateTextureRGBA)(uint32_t width, uint32_t height, const void* rgbaBytes, uint32_t rowPitchBytes);
    bool                (MHW_OVERLAY_CALL *UpdateTextureRGBA)(MhwOverlayTexHandle tex, uint32_t width, uint32_t height, const void* rgbaBytes, uint32_t rowPitchBytes);
    void                (MHW_OVERLAY_CALL *DestroyTexture)(MhwOverlayTexHandle tex);
    bool                (MHW_OVERLAY_CALL *GetTextureSize)(MhwOverlayTexHandle tex, uint32_t* outWidth, uint32_t* outHeight);
} MhwOverlayTexApi;

/* ---- Sub-Table 5: Keyboard + Gamepad Input, Hotkeys & IME (No Mouse) ---- */

typedef struct MhwOverlayInputApi {
    uint32_t structSize;
    uint32_t reserved0;

    bool                   (MHW_OVERLAY_CALL *IsCapturingKeyboard)(void);
    bool                   (MHW_OVERLAY_CALL *IsCapturingGamepad)(void);
    void                   (MHW_OVERLAY_CALL *NotifyExternalCapture)(const char* sourceTag, bool captureKeyboard, bool captureGamepad);

    uint32_t               (MHW_OVERLAY_CALL *GetKeyMods)(void);
    bool                   (MHW_OVERLAY_CALL *IsKeyDown)(uint32_t vkCode);
    bool                   (MHW_OVERLAY_CALL *IsKeyPressed)(uint32_t vkCode, bool repeat);

    bool                   (MHW_OVERLAY_CALL *IsGamepadConnected)(void);
    bool                   (MHW_OVERLAY_CALL *IsGamepadButtonDown)(uint32_t padBtnBit);
    bool                   (MHW_OVERLAY_CALL *IsGamepadButtonPressed)(uint32_t padBtnBit);

    /* Optional read-only passthrough for mods implementing their own mouse UI (overlay itself is KB+Gamepad only) */
    void                   (MHW_OVERLAY_CALL *GetMouseState)(MhwOvlVec2* outClientPos, uint32_t* outButtonsMask);

    MhwOverlayHotkeyHandle (MHW_OVERLAY_CALL *RegisterHotkey)(const MhwOverlayHotkeyDesc* desc);
    void                   (MHW_OVERLAY_CALL *UnregisterHotkey)(MhwOverlayHotkeyHandle handle);
    bool                   (MHW_OVERLAY_CALL *UpdateHotkeyBinding)(MhwOverlayHotkeyHandle handle, uint32_t vkCode, uint32_t modifiers);
    uint32_t               (MHW_OVERLAY_CALL *ConsumeHotkeyTriggers)(MhwOverlayHotkeyHandle handle);
    bool                   (MHW_OVERLAY_CALL *HasHotkeyConflict)(MhwOverlayHotkeyHandle handle);

    void                   (MHW_OVERLAY_CALL *SetImeCaretPos)(float clientX, float clientY, float lineHeightPx);
} MhwOverlayInputApi;

/* ---- Top-Level Root Table ---- */

struct MhwOverlayApi {
    uint32_t                  magic;
    uint32_t                  abiVersion;
    uint32_t                  structSize;
    uint32_t                  runtimeBuild;
    const MhwOverlayLayerApi* layers;
    const MhwOverlayUiApi*    ui;
    const MhwOverlayDrawApi*  draw;
    const MhwOverlayTexApi*   tex;
    const MhwOverlayInputApi* input;
    bool (MHW_OVERLAY_CALL *IsReady)(void);
    void (MHW_OVERLAY_CALL *GetDisplayInfo)(MhwOverlayDisplayInfo* outInfo);
};

#pragma pack(pop)

typedef const MhwOverlayApi* (MHW_OVERLAY_CALL *MhwOverlayGetApiFn)(void);

/* ---- Unconditional Pure-C Validation & Acquisition Helpers ---- */

MHW_OVERLAY_INLINE bool MhwOverlay_ValidateApi(const MhwOverlayApi* api) {
    if (!api) {
        return false;
    }
    if (api->magic != MHW_OVERLAY_MAGIC) {
        return false;
    }
    if (api->abiVersion != MHW_OVERLAY_API_VERSION) {
        return false;
    }
    if (api->structSize < (uint32_t)sizeof(MhwOverlayApi)) {
        return false;
    }
    if (!api->layers || api->layers->structSize < (uint32_t)offsetof(MhwOverlayLayerApi, FocusTabContent)) {
        return false;
    }
    if (!api->ui || api->ui->structSize < (uint32_t)offsetof(MhwOverlayUiApi, BeginHudWidget)) {
        return false;
    }
    if (!api->draw || api->draw->structSize < (uint32_t)sizeof(MhwOverlayDrawApi)) {
        return false;
    }
    if (!api->tex || api->tex->structSize < (uint32_t)sizeof(MhwOverlayTexApi)) {
        return false;
    }
    if (!api->input || api->input->structSize < (uint32_t)sizeof(MhwOverlayInputApi)) {
        return false;
    }
    if (!api->IsReady || !api->GetDisplayInfo) {
        return false;
    }
    return true;
}

MHW_OVERLAY_INLINE bool MhwOverlay_HasFocusTabContent(const MhwOverlayApi* api) {
    return api != NULL &&
           api->layers != NULL &&
           api->layers->structSize >= (uint32_t)(offsetof(MhwOverlayLayerApi, FocusTabContent) +
                                                 sizeof(api->layers->FocusTabContent)) &&
           api->layers->FocusTabContent != NULL;
}

MHW_OVERLAY_INLINE const MhwOverlayApi* MhwOverlay_TryAcquireFromProc(MhwOverlayGetApiFn getApiFn) {
    const MhwOverlayApi* api;
    if (!getApiFn) {
        return NULL;
    }
    api = getApiFn();
    return MhwOverlay_ValidateApi(api) ? api : NULL;
}

#if defined(_WINBASE_) || defined(_WINDOWS_) || defined(MHW_OVERLAY_STANDALONE_LOADER)
MHW_OVERLAY_INLINE const MhwOverlayApi* MhwOverlay_TryAcquire(void) {
    HMODULE mod = GetModuleHandleW(MHW_OVERLAY_DLL_NAME_W);
    MhwOverlayGetApiFn fn;
    if (!mod) {
        return NULL;
    }
    fn = (MhwOverlayGetApiFn)(void*)GetProcAddress(mod, MHW_OVERLAY_EXPORT_NAME);
    return MhwOverlay_TryAcquireFromProc(fn);
}
#endif

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* MHW_OVERLAY_API_H_INCLUDED */
