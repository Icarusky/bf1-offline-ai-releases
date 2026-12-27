#pragma once

#include <cstdint>

#include "bf1_abi.h"

namespace bf1 {

struct AutoSpotConfig {
    bool     enabled            = true;
    bool     allow_both_teams   = false; // 默认遵循原版仅允许人类同队 Bot 标记敌方（专供人类 HUD/小地图）
    float    infantry_range_m   = 150.0f;
    float    vehicle_range_m    = 600.0f;
    float    aircraft_range_m   = 1000.0f;
    uint64_t bot_cooldown_ms    = 3000ULL;
    uint64_t target_cooldown_ms = 4000ULL;
    uint64_t fail_cooldown_ms   = 2500ULL;
    uint64_t min_interval_ms    = 100ULL;
    uint32_t max_per_sec        = 24U;
};

struct AutoSpotStats {
    uint64_t attempts      = 0ULL;
    uint64_t spotted_total = 0ULL;
    uint64_t spotted_inf   = 0ULL;
    uint64_t spotted_veh   = 0ULL;
    uint64_t spotted_air   = 0ULL;
    uint64_t throttled     = 0ULL;
    uint64_t native_failed = 0ULL;
};

// 纯逻辑自动 Q 人冷却/配额/距离策略层（无 Win32 依赖，100% 可离线单测）
class AutoSpotPolicy {
public:
    static constexpr int32_t MAX_TARGET_SLOTS = 128;

    void Reset() noexcept;
    void SetConfig(const AutoSpotConfig& cfg) noexcept { cfg_ = cfg; }
    const AutoSpotConfig& Config() const noexcept { return cfg_; }
    const AutoSpotStats&  Stats() const noexcept { return stats_; }

    // P0-5: 快速冷却门控（供 OnInfantryTarget 在前置 9xSEH 之前短路跳过）
    bool IsBotOnCooldown(int32_t bot_idx, uint64_t now_ms) const noexcept {
        if (!cfg_.enabled || bot_idx < 0 || bot_idx >= MAX_BOTS) {
            return true;
        }
        return (now_ms < bot_next_ms_[bot_idx]) || (now_ms < global_next_ms_);
    }

    // 校验距离与五重冷却/配额；通过返回 true，否则记录 throttled 并设置软退避
    bool CanAttempt(int32_t bot_idx,
                    uintptr_t target_entity,
                    int32_t kind, // 0=infantry, 1=ground vehicle, 2=aircraft/AA
                    float dist_sq,
                    uint64_t now_ms) noexcept;

    // 原生标记调用后的结果回填（成功写全量冷却+类别压制；失败写 fail_cd 退避）
    void RecordResult(int32_t bot_idx,
                      uintptr_t target_entity,
                      int32_t kind,
                      uint64_t now_ms,
                      bool success) noexcept;

private:
    struct TargetCooldownSlot {
        uintptr_t entity      = 0ULL;
        uint64_t  next_ok_ms  = 0ULL;
        uint64_t  last_use_ms = 0ULL;
    };

    int32_t FindOrAllocTargetSlot(uintptr_t entity, uint64_t now_ms) noexcept;

    AutoSpotConfig     cfg_{};
    AutoSpotStats      stats_{};
    uint64_t           bot_next_ms_[MAX_BOTS]{};
    uint64_t           cat_next_ms_[3]{};
    uint64_t           global_next_ms_ = 0ULL;
    uint64_t           sec_window_ms_  = 0ULL;
    uint32_t           sec_count_      = 0U;
    TargetCooldownSlot targets_[MAX_TARGET_SLOTS]{};
};

// 实机原生自动 Q 人运行时（7 项只读签名校验 + SEH 护栏，绝不修改 bf1.exe 内存）
class AutoSpotSystem {
public:
    void Reset() noexcept;
    AutoSpotPolicy& Policy() noexcept { return policy_; }
    const AutoSpotPolicy& Policy() const noexcept { return policy_; }

    // 供 Hook L (Brain_OnRefineTarget) 末尾调用：零新增 Hook，覆盖步兵及其视角下的敌方载具
    void OnInfantryTarget(uintptr_t bf1bot_base,
                          int32_t bot_idx,
                          uintptr_t combat_state_ptr,
                          const Vec3& my_pos,
                          int32_t my_team,
                          uint64_t now_tick) noexcept;

    int32_t EngineState() const noexcept { return engine_state_; }

private:
    bool EnsureEngineReady(uintptr_t bf1bot_base) noexcept;
    bool InvokeNativeSpot(uintptr_t target_entity, uintptr_t spotter_player) noexcept;

    AutoSpotPolicy policy_{};
    int32_t        engine_state_  = 0; // 0=uninit, 1=ready, -1=disabled
    uintptr_t      bf1_exe_base_  = 0ULL;
};

} // namespace bf1
