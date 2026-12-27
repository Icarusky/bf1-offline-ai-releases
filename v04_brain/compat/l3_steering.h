#pragma once

#include <cstdint>
#include "bf1_abi.h"
#include "bf1_runtime.h"
#include "brain_shared.h"
#include "brain_telemetry.h"
#include "l1_director.h"
#include "l2_shadow_path.h"
#include "terrain_map.h"

namespace bf1 {

class L3Steering {
public:
    void Reset() noexcept;
    void ResetAll(IBf1Runtime& rt) noexcept;
    void ResetBot(int32_t bot_idx, IBf1Runtime& rt) noexcept;
    void ReleaseJumpIfHeld(int32_t bot_idx, IBf1Runtime& rt) noexcept;
    void ReleaseAllHeldJumps(IBf1Runtime& rt) noexcept;

    // Phase 1 (P0-4): 收编统一现役 BOUND_TO_COVER 状态机，供低血量受击避险复用
    bool TriggerCoverBound(int32_t bot_idx, const Vec3& target, uint64_t now_tick) noexcept;
    bool IsCoverBounding(int32_t bot_idx) const noexcept;
    // Phase 2A (红队 P0-5): 远距挨阴枪受击逃生独立通道，允许绕过 visible==0 门控
    bool TriggerForcedCoverBound(int32_t bot_idx, const Vec3& target, uint64_t now_tick) noexcept;
    bool IsForcedCoverBounding(int32_t bot_idx) const noexcept;
    // Wave 1A (红队 P0-4 & P1-1): 供 Hook B 统一朝向总闸跳过刻意后撤脱困或已转正帧
    bool IsUnstuckRetreating(int32_t bot_idx, uint64_t now_tick) const noexcept {
        if (bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
        const auto& st = stuck_[bot_idx];
        return (st.stage >= 1U) || (now_tick < st.door_escape_until) || (st.no_path_retreat_tick == now_tick);
    }
    bool IsBlockedLosEscaping(int32_t bot_idx, uint64_t now_tick) const noexcept {
        if (bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
        return now_tick < stuck_[bot_idx].blocked_los_escape_until;
    }
    bool DidAlignHeadingThisTick(int32_t bot_idx, uint64_t now_tick) const noexcept {
        if (bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
        return stuck_[bot_idx].aligned_heading_tick == now_tick;
    }
    // P1-1: 复用 BrainCore 同帧 NavMeshHeader 缓存，避免每 Bot 重复 SEH 读 Header
    void SetFrameNavHeaderCache(const void* nav_ptr, const NavMeshHeader& hdr, uint64_t now_tick) noexcept {
        cached_nav_ptr_   = nav_ptr;
        cached_nav_hdr_   = hdr;
        cached_nav_tick_  = now_tick;
        cached_nav_valid_ = (nav_ptr != nullptr);
    }
    // Phase A3: 每帧复用 L1Director 已缓存的 BotSnapshot 估算速度向量（零额外内存读取、零额外 SEH）
    void UpdateBotVelocities(const L1Director& l1, uint64_t now_tick) noexcept;

    // P1-3: Hook B L3 脱困射线窗口计数
    uint64_t ConsumeRayCallsWindow() noexcept {
        const uint64_t v = b_ray_calls_window_;
        b_ray_calls_window_ = 0ULL;
        return v;
    }

    void OnBotMove(int32_t bot_idx,
                   BotMoveOut* move_out,
                   uint8_t visible,
                   uint8_t door_or_vault_active,
                   IBf1Runtime& rt,
                   const L1Director& l1,
                   L2ShadowPath& l2,
                   BrainSharedState& shared,
                   BrainTelemetry& telemetry,
                   bool has_threat = false,
                   Vec3 threat_pos = Vec3{},
                   bool bypass_combat_yield = false,
                   bool round_freeze_active = false,
                   uint64_t bot_spawn_tick = 0ULL,
                   bool hold_prone_stance = false,
                   bool combat_shot_blocked = false,
                   bool ops_push_into_zone = false) noexcept;

private:
    struct StuckState {
        bool     initialized    = false;
        bool     jump_held      = false;
        Vec3     anchor{};
        Vec3     last_pos{};
        uint64_t last_tick      = 0;
        float    stuck_sec      = 0.0f;
        uint8_t  stage          = 0;     // 0=正常, 1=L1侧滑跳点, 2=L2跳跃斜退, 3=L3死角重规划
        uint64_t last_jump_tick = 0;
        uint64_t last_flip_tick = 0;
        Vec3     last_flip_pos{};
        int8_t   slide_sign     = 1;     // +1 / -1 交替方向
        // Stage C: 3.5s 门框/翻越死锁看门狗 + 无路凹面脱困计数
        bool     door_init         = false;
        Vec3     door_anchor{};
        uint64_t door_last_tick    = 0;
        float    door_stuck_sec    = 0.0f;
        uint64_t door_escape_until = 0;
        uint64_t no_path_since     = 0;
        // M1: 2.0s 滑动窗口净推进检测 (4 个 0.5s 槽位，防凹面/障碍物来回蹭动清零卡死计时)
        Vec3     win_pos[4]{};
        uint64_t win_last_sample   = 0;
        uint8_t  win_head          = 0;
        uint8_t  win_count         = 0;
        // M2: BOUND_TO_COVER 掩体跃进两拍协同状态 (限时 <= 1.2s, 冷却 6.0s)
        bool     cover_bounding    = false;
        Vec3     cover_target{};
        uint64_t cover_start_tick  = 0;
        uint64_t cover_cd_until    = 0;
        // Phase 2A (红队 P0-5): 受击强制进掩体独立通道 (允许 visible==0 远距挨阴枪时生效)
        bool     forced_cover_bound      = false;
        Vec3     forced_cover_target{};
        uint64_t forced_cover_start_tick = 0;
        // 长时漂移侧走抑制计数器 (连续 >0.5s 视角偏离移动方向 >31° 时强制加速转正)
        uint16_t drift_ticks       = 0;
        // 防沿墙横蹭清零计时器：记录上次清零时的目标航点序号与距离
        int32_t  anchor_wp_idx        = -1;
        float    anchor_wp_dist       = -1.0f;
        // Wave 1A: 供统一朝向总闸判别的本帧状态戳
        uint64_t no_path_retreat_tick = 0ULL;
        uint64_t aligned_heading_tick = 0ULL;
        // Wave 2A (bit12): 世界固定无路脱困锚点 + 异步 A* 起算锚点保护
        bool     has_no_path_world_target = false;
        Vec3     no_path_world_target{};
        uint64_t no_path_world_until      = 0ULL;
        bool     has_search_start_pos     = false;
        Vec3     search_start_pos{};
        // Wave 2A (目标 7.2): 过道来回踱步/乒乓震荡检测与短时排斥抑制
        Vec3     osc_anchor{};
        Vec3     osc_prev_sample{};
        Vec3     osc_last_dir{};
        bool     osc_has_dir        = false;
        uint64_t osc_start_tick     = 0ULL;
        uint64_t osc_sample_tick    = 0ULL;
        float    osc_path_dist      = 0.0f;
        uint8_t  osc_reversals      = 0U;
        uint64_t osc_suppress_until = 0ULL;
        // Wave 2A (目标 7.3): 小凹面/U型墙角 8 向探测世界固定脱出方向缓存
        bool     has_escape_dir   = false;
        float    escape_dir_x     = 0.0f;
        float    escape_dir_z     = 0.0f;
        Vec3     escape_anchor{};
        uint64_t escape_dir_until = 0ULL;
        // Phase A3: 门洞双向流量礼让最大计时器 (<= 1.2s) 与防死等冷却 (2.5s)
        uint64_t door_yield_start_tick    = 0ULL;
        uint64_t door_yield_cd_until      = 0ULL;
        // S5-2 全模式防隔墙索敌怼墙：vis=1 && shot_clear==0 贴墙卡滞 >=1.0s 后锁定 2.5s 沿 A* 正常走线绕障窗（一旦 shot_clear!=0 立即释放开火）
        uint64_t blocked_los_escape_until = 0ULL;
    };

    void ResetStuck(int32_t bot_idx) noexcept;
    bool ResolveNavHeader(const void* nav_ptr, NavMeshHeader& out_hdr, uint64_t now_tick) noexcept;

    StuckState    stuck_[MAX_BOTS]{};
    // Phase A3: 每 Bot 上一帧位置与估算水平速度向量
    Vec3          prev_pos_[MAX_BOTS]{};
    Vec3          est_vel_[MAX_BOTS]{};
    bool          prev_pos_valid_[MAX_BOTS]{};
    uint64_t      vel_last_tick_      = 0ULL;
    const void*   cached_nav_ptr_     = nullptr;
    NavMeshHeader cached_nav_hdr_{};
    uint64_t      cached_nav_tick_    = 0ULL;
    bool          cached_nav_valid_   = false;
    uint64_t      b_ray_calls_window_ = 0ULL;
};

} // namespace bf1
