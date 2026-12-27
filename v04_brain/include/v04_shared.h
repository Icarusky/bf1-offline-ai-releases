#pragma once

#include "bf1_abi.h"
#include "brain_shared.h"
#include "l1_director.h"
#include "l2_shadow_path.h"
#include "l3_steering.h"
#include "targeting_aggro.h"
#include "terrain_map.h"
#include "v04_runtime.h"
#include "vu_combat.h"

#include <atomic>
#include <cstdint>

namespace v04_brain {

constexpr uint32_t V04_MAGIC   = 0x34305642U; // 'BV04'
constexpr uint32_t V04_VERSION = 2U;          // Wave 1: 5-hook full combat + aggro + L3Steering

// Feature bits (V04SharedState::flags)
constexpr uint32_t V04_FLAG_VU_COMBAT       = 1U << 0; // Hook E: VuCombatEngine 完整枪法/弹道接管
constexpr uint32_t V04_FLAG_TARGETING_AGGRO = 1U << 1; // Hook K + L: 受击反打 / 贴脸抢占 / 索敌精修
constexpr uint32_t V04_FLAG_L3_STEERING     = 1U << 2; // Hook B: 完整 81KB L3Steering 身法与提速
constexpr uint32_t V04_FLAG_WAVE1_ALL       = V04_FLAG_VU_COMBAT | V04_FLAG_TARGETING_AGGRO | V04_FLAG_L3_STEERING;

// Shared state layout (read/written by v04_loader.py & live telemetry)
struct alignas(8) V04SharedState {
    uint32_t magic;                  // +0x00
    uint32_t version;                // +0x04
    uint32_t enable;                 // +0x08 (0=observe/bypass, 1=active)
    uint32_t flags;                  // +0x0C (V04_FLAG_*)
    uint32_t difficulty_preset;      // +0x10 (0=supernoob,1=noob,2=nolimit,3=hard)
    int32_t  active_calls;           // +0x14 (re-entrancy / safe-unload counter)
    uint64_t frame_ticks;            // +0x18 (Hook A)
    uint64_t seh_exceptions;         // +0x20 (total SEH caught across all 5 hooks + runtime)

    // Hook E (VuCombatEngine) telemetry
    uint64_t vu_combat_calls;        // +0x28
    uint64_t vu_combat_takeovers;    // +0x30
    uint64_t vu_combat_fires;        // +0x38
    uint64_t vu_combat_ads;          // +0x40
    uint64_t vu_combat_stops;        // +0x48
    uint64_t vu_combat_ray_blocked;  // +0x50
    uint64_t vu_engine_4hop_hits;    // +0x58 (real WeaponFiring 4-hop speed reads)

    // Hook K + L (TargetingAggro) telemetry
    uint64_t hook_k_calls;           // +0x60
    uint64_t human_dmg_events;       // +0x68 (shooter_idx == -1)
    uint64_t bot_dmg_events;         // +0x70 (shooter_idx >= 0)
    uint64_t hook_l_calls;           // +0x78
    uint64_t aggro_switches;         // +0x80
    uint64_t prio_close_switches;    // +0x88
    uint64_t peek_detections;        // +0x90

    // Hook B (L3Steering + Bipod) telemetry
    uint64_t l3_move_calls;          // +0x98
    uint64_t sprint_boosts_applied;  // +0xA0
    uint64_t l3_wp_advances;         // +0xA8
    uint64_t l3_friend_slides;       // +0xB0
    uint64_t l3_unstuck_l1;          // +0xB8
    uint64_t l3_unstuck_l2_jump;     // +0xC0
    uint64_t bipod_supported_hits;   // +0xC8

    // Runtime diagnostics
    uint64_t dinput8_base;           // +0xD0
    uint64_t last_tick;              // +0xD8
    uint32_t last_bot_count;         // +0xE0
    uint32_t _padE4;                 // +0xE4
};
static_assert(sizeof(V04SharedState) == 0xE8, "V04SharedState size must be 0xE8");

inline void InitDefaultV04SharedState(V04SharedState& s) noexcept {
    s = V04SharedState{};
    s.magic             = V04_MAGIC;
    s.version           = V04_VERSION;
    s.enable            = 0U; // 默认观察/旁路模式，显式 toggle enable=1 后生效
    s.flags             = V04_FLAG_WAVE1_ALL;
    s.difficulty_preset = 3U; // hard
}

// Lock-free damage event passed from Hook K (damage thread) -> Hook A (main thread)
struct PendingDamageEvent {
    int32_t   shooter_idx;
    float     damage;
    uintptr_t victim_soldier;
    uintptr_t shooter_soldier;
    uint64_t  tick;
};

class V04BrainCore {
public:
    V04BrainCore() noexcept;

    V04SharedState&        Shared() noexcept { return shared_; }
    ::BrainSharedState&    BrainShared() noexcept { return brain_shared_; }
    V04LiveRuntime&        Runtime() noexcept { return live_rt_; }

    // 允许离线单测注入 Mock IBf1Runtime
    void SetRuntimeForTest(bf1::IBf1Runtime* rt) noexcept {
        rt_ = rt ? rt : &live_rt_;
    }

    // 5 条 Wave 1 核心钩子
    void    OnFrameTick() noexcept;
    void    OnBotMove(int32_t bot_idx, void* move_out_ptr, uint8_t visible, uint8_t door_or_vault_active) noexcept;
    int32_t OnCombatFull(bf1::CombatContext* ctx) noexcept;
    void    OnNativeDamage(int32_t shooter_idx, uintptr_t victim_soldier, uintptr_t shooter_soldier, float damage) noexcept;
    void    OnRefineTarget(int32_t bot_idx, uintptr_t combat_state_ptr, const bf1::Vec3* my_pos, int32_t my_team) noexcept;

    void RecordSeh() noexcept { ++shared_.seh_exceptions; }

private:
    static constexpr uint32_t kDmgRingMask = 127U; // 128 slots

    void SyncBrainSharedConfig() noexcept;
    void SyncTelemetryOut() noexcept;
    void DrainPendingDamage(uint64_t now_tick) noexcept;

    V04SharedState             shared_{};
    ::BrainSharedState         brain_shared_{};
    V04LiveRuntime             live_rt_{};
    bf1::IBf1Runtime*          rt_ = nullptr;

    bf1::L1Director            l1_{};
    bf1::L2ShadowPath          l2_{};
    bf1::L3Steering            l3_{};
    bf1::VuCombatEngine        vu_combat_{};
    bf1::TargetingAggroSystem  targeting_{};
    bf1::BrainTelemetry        telemetry_{};
    bf1::TerrainMap            terrain_{};

    PendingDamageEvent         dmg_ring_[kDmgRingMask + 1U]{};
    std::atomic<uint32_t>      dmg_write_{0U};
    std::atomic<uint32_t>      dmg_read_{0U};
    std::atomic<uint64_t>      cached_now_tick_{0ULL};
};

V04BrainCore& GetV04Core() noexcept;

} // namespace v04_brain

#ifdef _WIN32
#define V04_API extern "C" __declspec(dllexport)
#else
#define V04_API extern "C"
#endif

V04_API v04_brain::V04SharedState* V04_GetSharedState(void);
V04_API void    V04_OnFrameTick(void);
V04_API void    V04_OnBotMove(int32_t bot_idx, void* move_out_ptr, uint8_t visible, uint8_t door_or_vault_active);
V04_API int32_t V04_OnCombatFull(bf1::CombatContext* ctx);
V04_API void    V04_OnNativeDamage(int32_t shooter_idx, uintptr_t victim_soldier, uintptr_t shooter_soldier, float damage);
V04_API void    V04_OnRefineTarget(int32_t bot_idx, uintptr_t combat_state_ptr, const bf1::Vec3* my_pos, int32_t my_team);
