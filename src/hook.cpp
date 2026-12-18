#include "hook.h"

#include "mhw_hook/detour.h"
#include "mhw_hook/memory.h"

#include <cstring>
#include <mutex>

namespace hook {
namespace {

constexpr std::size_t kCodeArenaSize = 0x1000; // Single 4 KB PAGE_EXECUTE_READ page
constexpr std::size_t kMaxPermHooks  = 6;

struct PermanentHookInfo {
    bool           valid  = false;
    bool           active = false;
    std::uintptr_t site   = 0;
    std::uintptr_t relay  = 0;
    std::uint8_t   orig5[5]{};
    std::uint8_t   jmp5[5]{};
};

struct DynHook5Info {
    bool           prepared          = false;
    bool           enabled           = false;
    bool           wasChained        = false;
    bool           externallyChained = false;
    std::uintptr_t site              = 0;
    std::uint8_t   orig5[5]{};
    std::uint8_t   jmp5[5]{};
};

struct LazyHookInfo {
    bool           prepared  = false;
    bool           installed = false;
    std::uintptr_t site      = 0;
    std::size_t    len       = 0;
    std::uintptr_t relay     = 0;
    std::uint8_t   orig[16]{};
};

std::uintptr_t    g_codeArena = 0;
std::size_t       g_codeUsed  = 0;
bool              g_sealed    = false;
PermanentHookInfo g_permHooks[kMaxPermHooks]{};
std::size_t       g_permHookCount = 0;
DynHook5Info      g_dynHooks[kDynCount]{};
LazyHookInfo      g_lazyGuard{};
std::mutex        g_mx;

bool EmitRelayAndTrampoline(std::uintptr_t site,
                            std::size_t len,
                            void* detourFn,
                            const std::uint8_t* displaced,
                            std::size_t dlen,
                            std::uintptr_t& outRelay,
                            void** outOrigTrampoline,
                            bool& outWasChained) {
    const std::size_t alignedOff = (g_codeUsed + 63U) & ~std::size_t(63U);
    if (alignedOff + 64U > kCodeArenaSize) return false;

    const std::uintptr_t base = g_codeArena + alignedOff;
    if (!mhw_hook::InRel32(site + 5U, base)) return false;

    auto* out = reinterpret_cast<std::uint8_t*>(base);
    mhw_hook::EmitAbsJmp14(out, reinterpret_cast<std::uintptr_t>(detourFn));

    const std::uintptr_t trampAddr = base + 16U;
    auto* tramp = out + 16U;

    std::uintptr_t prevTarget = 0U;
    const bool matchesDisplaced = mhw_hook::CheckBytesSEH(site, displaced, dlen);
    if (!matchesDisplaced && len >= 5U && mhw_hook::ResolveExistingDetourTarget(site, prevTarget)) {
        outWasChained = true;
        mhw_hook::EmitAbsJmp14(tramp, prevTarget);
        g_codeUsed = alignedOff + 32U;
    } else {
        outWasChained = false;
        std::memcpy(tramp, displaced, dlen);
        mhw_hook::EmitAbsJmp14(tramp + dlen, site + len);
        g_codeUsed = alignedOff + 16U + dlen + 14U;
    }

    outRelay           = base;
    *outOrigTrampoline = reinterpret_cast<void*>(trampAddr);
    return true;
}

} // namespace

bool InitArena(std::uintptr_t lo, std::uintptr_t hi) {
    std::lock_guard<std::mutex> lk(g_mx);
    if (g_codeArena) return true;

    g_codeArena = mhw_hook::ReserveNearModule(
        lo, hi, kCodeArenaSize, /*commit=*/true, /*executable=*/false);
    if (!g_codeArena) return false;

    g_codeUsed      = 0;
    g_sealed        = false;
    g_permHookCount = 0;
    std::memset(reinterpret_cast<void*>(g_codeArena), 0xCC, kCodeArenaSize);
    return true;
}

std::uintptr_t ArenaBase() { return g_codeArena; }

bool PreparePermanentDetour5(std::uintptr_t site,
                             void* detourFn,
                             void** outOrigTrampoline,
                             const std::uint8_t expected5[5]) {
    std::lock_guard<std::mutex> lk(g_mx);
    if (!g_codeArena || g_sealed || g_permHookCount >= kMaxPermHooks ||
        !site || !detourFn || !outOrigTrampoline || (site & 0x7ULL) != 0U) {
        return false;
    }
    std::uint8_t cur[5]{};
    if (!mhw_hook::CopyBytesSEH(site, cur, 5U)) return false;
    std::uintptr_t prevTarget = 0U;
    if (std::memcmp(cur, expected5, 5U) != 0 &&
        !mhw_hook::ResolveExistingDetourTarget(site, prevTarget)) {
        return false;
    }

    std::uintptr_t relay = 0;
    bool chained = false;
    if (!EmitRelayAndTrampoline(site, 5U, detourFn, expected5, 5U, relay, outOrigTrampoline, chained)) {
        return false;
    }

    PermanentHookInfo& h = g_permHooks[g_permHookCount++];
    h.valid  = true;
    h.active = false;
    h.site   = site;
    h.relay  = relay;
    std::memcpy(h.orig5, cur, 5U);
    h.jmp5[0] = 0xE9U;
    const auto rel = static_cast<std::int32_t>(
        static_cast<std::int64_t>(relay) - static_cast<std::int64_t>(site + 5U));
    std::memcpy(h.jmp5 + 1U, &rel, 4U);
    return true;
}

bool PrepareDynamicHook5(DynHookId id,
                         std::uintptr_t site,
                         void* detourFn,
                         void** outOrigTrampoline,
                         const std::uint8_t expected5[5]) {
    std::lock_guard<std::mutex> lk(g_mx);
    const auto idx = static_cast<std::size_t>(id);
    if (!g_codeArena || g_sealed || idx >= kDynCount || !site || !detourFn ||
        !outOrigTrampoline || (site & 0x7ULL) != 0U) {
        return false;
    }
    std::uint8_t cur[5]{};
    if (!mhw_hook::CopyBytesSEH(site, cur, 5U)) return false;
    std::uintptr_t prevTarget = 0U;
    if (std::memcmp(cur, expected5, 5U) != 0 &&
        !mhw_hook::ResolveExistingDetourTarget(site, prevTarget)) {
        return false;
    }

    std::uintptr_t relay = 0;
    bool chained = false;
    if (!EmitRelayAndTrampoline(site, 5U, detourFn, expected5, 5U, relay, outOrigTrampoline, chained)) {
        return false;
    }

    DynHook5Info& d = g_dynHooks[idx];
    d.prepared          = true;
    d.enabled           = false;
    d.wasChained        = chained;
    d.externallyChained = false;
    d.site              = site;
    std::memcpy(d.orig5, cur, 5U);

    d.jmp5[0] = 0xE9U;
    const auto rel = static_cast<std::int32_t>(
        static_cast<std::int64_t>(relay) - static_cast<std::int64_t>(site + 5U));
    std::memcpy(d.jmp5 + 1U, &rel, 4U);
    return true; // .text stays 100% vanilla until World Freeze is engaged.
}

bool PrepareLazyGuardHook(std::uintptr_t site,
                          std::size_t len,
                          void* detourFn,
                          void** outOrigTrampoline,
                          const std::uint8_t* displaced,
                          std::size_t dlen) {
    std::lock_guard<std::mutex> lk(g_mx);
    if (!g_codeArena || g_sealed || !site || !detourFn || !outOrigTrampoline || len < 5U || len > 16U) {
        return false;
    }
    std::uint8_t cur[16]{};
    if (!mhw_hook::CopyBytesSEH(site, cur, len)) return false;
    std::uintptr_t prevTarget = 0U;
    if (std::memcmp(cur, displaced, dlen) != 0 &&
        !mhw_hook::ResolveExistingDetourTarget(site, prevTarget)) {
        return false;
    }

    std::uintptr_t relay = 0;
    bool chained = false;
    if (!EmitRelayAndTrampoline(site, len, detourFn, displaced, dlen, relay, outOrigTrampoline, chained)) {
        return false;
    }

    g_lazyGuard.prepared  = true;
    g_lazyGuard.installed = false;
    g_lazyGuard.site      = site;
    g_lazyGuard.len       = chained ? 5U : len;
    g_lazyGuard.relay     = relay;
    std::memcpy(g_lazyGuard.orig, cur, g_lazyGuard.len);
    return true;
}

bool FinalizeAndInstallPresentHook() {
    std::lock_guard<std::mutex> lk(g_mx);
    if (!g_codeArena || g_sealed || g_permHookCount == 0U || !g_permHooks[0].valid) return false;

    if (!mhw_hook::ProtectExecuteRead(g_codeArena, kCodeArenaSize)) {
        return false;
    }
    g_sealed = true;

    for (std::size_t i = 0U; i < g_permHookCount; ++i) {
        PermanentHookInfo& h = g_permHooks[i];
        if (!h.valid || !h.site) continue;
        if (!mhw_hook::CompareAndPatchBytes(h.site, h.orig5, h.jmp5, 5U)) {
            for (std::size_t r = i; r > 0U; --r) {
                PermanentHookInfo& prev = g_permHooks[r - 1U];
                if (prev.active && prev.site) {
                    mhw_hook::CompareAndPatchBytes(prev.site, prev.jmp5, prev.orig5, 5U);
                    prev.active = false;
                }
            }
            return false;
        }
        h.active = true;
    }
    return true;
}

void SetDynamicHook5Enabled(DynHookId id, bool enabled) noexcept {
    const auto idx = static_cast<std::size_t>(id);
    if (idx >= kDynCount) return;
    DynHook5Info& d = g_dynHooks[idx];
    if (!g_sealed || !d.prepared || d.enabled == enabled) return;

    std::lock_guard<std::mutex> lk(g_mx);
    if (d.enabled == enabled) return;
    if (d.externallyChained) {
        d.enabled = enabled;
        return;
    }

    if (!enabled) {
        if (!mhw_hook::CompareAndPatchBytes(d.site, d.jmp5, d.orig5, 5U)) {
            d.externallyChained = true;
            d.enabled = false;
            return;
        }
        d.enabled = false;
    } else {
        if (mhw_hook::CompareAndPatchBytes(d.site, d.orig5, d.jmp5, 5U) ||
            mhw_hook::CheckBytesSEH(d.site, d.jmp5, 5U)) {
            d.enabled = true;
        }
    }
}

void EnsureLazyGuardHookInstalled() noexcept {
    if (!g_sealed || !g_lazyGuard.prepared || g_lazyGuard.installed) return;
    std::lock_guard<std::mutex> lk(g_mx);
    if (g_lazyGuard.installed) return;

    std::uint8_t p[16]{};
    p[0] = 0xE9U;
    const auto rel = static_cast<std::int32_t>(
        static_cast<std::int64_t>(g_lazyGuard.relay) - static_cast<std::int64_t>(g_lazyGuard.site + 5U));
    std::memcpy(p + 1U, &rel, 4U);
    for (std::size_t i = 5U; i < g_lazyGuard.len; ++i) p[i] = 0x90U;

    if (mhw_hook::WriteCodeBytes(g_lazyGuard.site, p, g_lazyGuard.len)) {
        g_lazyGuard.installed = true;
    }
}

void RemoveAllHooks() {
    std::lock_guard<std::mutex> lk(g_mx);
    if (g_lazyGuard.installed && g_lazyGuard.site) {
        mhw_hook::WriteCodeBytes(g_lazyGuard.site, g_lazyGuard.orig, g_lazyGuard.len);
        g_lazyGuard.installed = false;
    }
    for (std::size_t i = 0U; i < kDynCount; ++i) {
        if (g_dynHooks[i].enabled && !g_dynHooks[i].externallyChained && g_dynHooks[i].site) {
            mhw_hook::CompareAndPatchBytes(
                g_dynHooks[i].site, g_dynHooks[i].jmp5, g_dynHooks[i].orig5, 5U);
            g_dynHooks[i].enabled = false;
        }
    }
    for (std::size_t i = g_permHookCount; i > 0U; --i) {
        PermanentHookInfo& h = g_permHooks[i - 1U];
        if (h.active && h.site) {
            mhw_hook::CompareAndPatchBytes(h.site, h.jmp5, h.orig5, 5U);
            h.active = false;
        }
    }
}

} // namespace hook
