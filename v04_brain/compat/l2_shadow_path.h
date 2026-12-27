#pragma once

#include <cstdint>
#include "bf1_abi.h"
#include "brain_shared.h"
#include "brain_telemetry.h"

namespace bf1 {

class L2ShadowPath {
public:
    static constexpr int32_t MAX_SHADOW_WPS         = 16;
    static constexpr int32_t MAX_DEADZONES_PER_TEAM = 32;
    static constexpr int32_t MAX_STATIC_BANS        = 16;
    static constexpr uint64_t SHADOW_MAX_AGE_TICKS  = 120ULL; // 4.0s @ 30Hz

    void Reset() noexcept;
    void ClearStaticBans() noexcept;
    void AddStaticBan(const Vec3& pos, float radius, float penalty) noexcept;

    // 当 bot_nav 存在合法路径时，缓存最多 16 个前方航点
    void UpdateShadowFromNav(int32_t bot_idx, const BotNav& nav, uint64_t now_tick) noexcept;

    // 清除单个 bot 的阴影缓冲（如切目标或死角重规划时）
    void ClearShadow(int32_t bot_idx) noexcept;

    // 在 point_count == 0（异步 A* 等路空窗）时尝试沿阴影路径获取前瞻目标点
    bool QueryShadowTarget(int32_t bot_idx,
                           const Vec3& bot_pos,
                           uint64_t now_tick,
                           float advance_dist,
                           Vec3& out_target,
                           BrainSharedState& shared,
                           BrainTelemetry& telemetry) noexcept;

    // 添加精确 1.5m 死角圆（每队最多 32 个，TTL 25s）
    void AddDeadzone(int32_t team,
                     const Vec3& pos,
                     uint64_t now_tick,
                     float ttl_sec,
                     BrainSharedState& shared,
                     BrainTelemetry& telemetry,
                     int32_t bot_idx) noexcept;

    // 计算当前位置受到的 1.5m 死角圆局部排斥向量（仅 XZ 平面）
    bool ComputeDeadzoneRepel(int32_t team,
                              const Vec3& bot_pos,
                              uint64_t now_tick,
                              float radius,
                              float& out_rx,
                              float& out_rz,
                              BrainSharedState& shared) const noexcept;

    // Stage C (Hook D): O(1) 轻量查询 (wx, wz) 是否落入本队未过期 1.5m 凹面死角圆
    bool IsInsideDeadzone2D(int32_t team, float wx, float wz, uint64_t now_tick, float radius) const noexcept;

    // M2.5 自学习地图坏点禁区：返回 Hook D 边权惩罚倍率 (普通死区=5.0f, 3次卡死升级的整局永久坏点=20.0f 跨阵营共享)
    float QueryDeadzoneEdgePenalty(int32_t team, float wx, float wz, uint64_t now_tick, float normal_radius) const noexcept;

private:
    struct BotShadow {
        Vec3     points[MAX_SHADOW_WPS]{};
        int32_t  count      = 0;
        int32_t  cur_idx    = 0;
        int32_t  goal_id    = -1;
        uint64_t valid_tick = 0;
    };

    struct Deadzone {
        Vec3     pos{};
        uint64_t expire_tick = 0;
        uint8_t  hit_count   = 0;
        bool     active      = false;
    };

    struct StaticBanZone {
        Vec3  pos{};
        float radius  = 0.0f;
        float penalty = 0.0f;
        bool  active  = false;
    };

    BotShadow     shadows_[MAX_BOTS]{};
    Deadzone      deadzones_[2][MAX_DEADZONES_PER_TEAM]{};
    StaticBanZone static_bans_[MAX_STATIC_BANS]{};
    int32_t       dz_cursor_[2] = {0, 0};

    // Top 3: 活跃计数、紧凑上限与总 AABB 快速短路（100% 数学等价，避免空图/远区 48 槽全扫）
    int32_t       static_ban_cnt_ = 0;
    int32_t       static_ban_hi_  = 0;
    float         static_min_x_   = 0.0f;
    float         static_max_x_   = 0.0f;
    float         static_min_z_   = 0.0f;
    float         static_max_z_   = 0.0f;

    int32_t       dz_active_cnt_[2] = {0, 0};
    int32_t       dz_active_hi_[2]  = {0, 0};
    float         dz_min_x_[2]      = {0.0f, 0.0f};
    float         dz_max_x_[2]      = {0.0f, 0.0f};
    float         dz_min_z_[2]      = {0.0f, 0.0f};
    float         dz_max_z_[2]      = {0.0f, 0.0f};

    void RebuildStaticBanBounds() noexcept;
    void RebuildDeadzoneBounds(int32_t slot) noexcept;
};

} // namespace bf1
