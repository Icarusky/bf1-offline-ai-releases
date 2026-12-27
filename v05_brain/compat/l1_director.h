#pragma once

#include <cstdint>
#include "bf1_abi.h"
#include "bf1_runtime.h"
#include "brain_shared.h"
#include "brain_telemetry.h"
#include "l2_shadow_path.h"
#include "tactical_atlas.h"
#include "terrain_map.h"

namespace bf1 {

// Stage B (GM §1.2): 兵种战术意图
enum class TacticalIntent : uint8_t {
    CAP_CORE           = 0, // 核心进圈占点 (0..7m)
    FLANK_ENTRY        = 1, // 突击侧翼切入 (6..14m, ±40°)
    SECOND_LINE_FOLLOW = 2, // 医疗二线跟进 (9..15m, 跟随前排)
    MID_OVERWATCH      = 3, // 支援中距架枪 (16..28m, 驻守 12..20s)
    LONG_VANTAGE       = 4, // 侦察外围高点 (28..46m, 驻守 15..28s)
};

struct BotTacticalState {
    TacticalIntent intent          = TacticalIntent::CAP_CORE;
    int32_t        tps_goal_id     = -1;
    Vec3           tps_pos{};
    bool           has_tps         = false;
    uint64_t       commit_until    = 0ULL;
    uint64_t       assigned_tick    = 0ULL;
    uint64_t       arrived_tick     = 0ULL; // M2: 真正抵达架枪点时刻，抵达后 4.5s 零接敌自动破锁前压
    uint64_t       hold_until       = 0ULL;
    uint64_t       last_combat_tick = 0ULL;
    uint8_t        fallback_level    = 0U; // 0=原半径, 1=减半半径, 2=旗点核心, 3=精确旗点中心(radius=0)
    bool           want_high_vantage = false; // M3 P4: 是否正在奔赴 2F/高台架枪位 (通知 Hook D 抵消上楼 dh 惩罚)
    bool           tps_is_upper      = false; // Stage 3: 当前 TPS 是否为经 .nav 语义校验的二楼/高台点
    bool           tps_upper_arrived = false; // Stage 3: 本次二楼 TPS 是否已计入实机抵达遥测
    bool           upper_replan_sent = false; // Stage 3: 本次二楼 TPS 是否已触发一次性脱离 1F 干线重寻路
    bool           tps_validated     = false; // 性能优化: 当前 tps_pos 是否已通过 ValidateTpsOnNav（免每帧 63x 重复采样）
    bool           tps_valid_ok      = false; // 性能优化: 上次 ValidateTpsOnNav 校验结果
    const void*    tps_valid_nav_ptr = nullptr;
    uint8_t        squad_flank_lane  = 0U;    // Stage 3: squad_id % 3 纯拓扑分流通道 (0=战壕/近墙, 1=建筑/二楼, 2=常规)
    bool           has_aim_yaw          = false; // M3 P4: 是否绑定了 .tac.bin 录制的理想架枪朝向
    float          aim_yaw              = 0.0f;  // M3 P4: 理想架枪朝向 yaw (rad)
    uint64_t       last_goal_write_tick = 0ULL;  // Hook C 切标专用防拔河时间戳（与 TPS 解耦，严禁在 OnFrameTick 每帧刷写）
    int32_t        last_written_goal_id = -1;    // Hook C 上次写入的 goal_id
    uint16_t       no_path_ticks        = 0U;    // 连续无路径空闲帧计数（仅长时 >=12s 真不可达或 fail_count>=1 才降级 TPS）
    bool           tps_guard_screen     = false; // S5-2: 当前 TPS 是否为行动攻方已占旗前推反制防线锚点
    uint64_t       last_core_escape_tick = 0ULL; // v2.1.0: ops_need_core_escape 4s 冷却时间戳，杜绝障碍物外每帧清路径抽搐
    uint8_t        core_escape_retries   = 0U;   // v2.1.0: 同一旗点连续圈外重算次数上限 (<=2)
};

class L1Director {
public:
    static constexpr int32_t MAX_SQUADS_PER_TEAM = 20;

    void Reset() noexcept;
    void SetAtlas(const TacticalAtlas* atlas) noexcept { atlas_ = atlas; }
    void SetSemanticMap(const NavSemanticMap* sem) noexcept { nav_sem_ = sem; }

    // Hook A 每帧调用：刷新帧快照 + 1Hz 集中求解 + 安全应用目标
    void OnFrameTick(IBf1Runtime& rt,
                     BrainSharedState& shared,
                     L2ShadowPath& l2,
                     BrainTelemetry& telemetry) noexcept;

    // Hook C 调用：强制接管战略目标选择
    int32_t OnGoalSelect(int32_t bot_idx,
                         BotNav* nav,
                         IBf1Runtime& rt,
                         BrainSharedState& shared,
                         L2ShadowPath& l2,
                         BrainTelemetry& telemetry) noexcept;

    // 供 L3 复用本帧存活 bot 快照（零重复内存解引用）
    const BotSnapshot& GetCachedBot(int32_t bot_idx) const noexcept { return bots_[bot_idx]; }
    int32_t GetCachedBotCount() const noexcept { return cached_bot_count_; }
    int32_t GetCachedGoalCount() const noexcept { return cached_goal_count_; }
    const GoalInfo& GetCachedGoal(int32_t g) const noexcept {
        return goals_[(g >= 0 && g < MAX_GOALS) ? g : 0];
    }
    int32_t GetAssignedGoal(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? bot_assigned_goal_[bot_idx] : -1;
    }
    bool HasActiveMicroThreat(int32_t bot_idx, uint64_t now_tick) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) && (micro_threat_until_[bot_idx] > now_tick);
    }

    // Stage B 查询接口：供 L3 合法停步架枪与单测读取
    const BotTacticalState& GetTacticalState(int32_t bot_idx) const noexcept {
        return tactical_[bot_idx];
    }
    bool ShouldHoldTacticalOverwatch(int32_t bot_idx,
                                     const Vec3& bot_pos,
                                     const BotNav& nav,
                                     uint64_t now_tick,
                                     float& out_face_yaw) const noexcept;
    // Wave 2A (目标 7.1): 点内脱战稳健占点警戒（替代无敌时在据点圈内来回踱步）
    bool ShouldHoldCaptureGuard(int32_t bot_idx,
                                const Vec3& bot_pos,
                                const BotNav& nav,
                                uint64_t now_tick,
                                float& out_face_yaw) const noexcept;
    enum class NavProfile : uint8_t {
        ConquestFull     = 0U, // native_mode_word == 1 (或离线征服单测默认 0 && !ops)
        OpsPassthrough   = 1U, // operations_mode_ || native_mode_word == 2 (行动模式物理大减法)
        OtherPassthrough = 2U, // native_mode_word >= 3 (空战3/TDM4/抢攻5/突袭6/前线 等全透传原生)
    };

    NavProfile ClassifyNavProfile() const noexcept {
        if (native_mode_word_ == 2U || (ops_director_on_ && operations_mode_)) {
            return NavProfile::OpsPassthrough;
        }
        if (native_mode_word_ >= 3U) {
            return NavProfile::OtherPassthrough;
        }
        return NavProfile::ConquestFull;
    }
    bool IsNavWriteAllowed() const noexcept {
        return ClassifyNavProfile() == NavProfile::ConquestFull;
    }
    uint32_t GetNativeModeWord() const noexcept { return native_mode_word_; }

    bool IsOperationsMode() const noexcept { return operations_mode_; }
    bool IsAmiensCdActive() const noexcept {
        return (nav_sem_ != nullptr) && nav_sem_->IsAmiensCdActive();
    }
    bool IsCompactMap() const noexcept { return compact_map_; }
    bool IsUrgentCapPusher(int32_t bot_idx) const noexcept;
    bool IsBotBackcapSquad(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) && bot_is_backcap_[bot_idx];
    }

    // Stage 4A (S4-1 / S4-3): 行动模式只读查询、对称圈外压进判定与督战破锁接口
    bool ShouldOpsPushIntoZone(int32_t bot_idx,
                               int32_t team,
                               int32_t bot_class,
                               const Vec3& pos,
                               float hp,
                               bool is_bipod) const noexcept;
    bool ShouldOpsSprintApproach(int32_t bot_idx,
                                 int32_t team,
                                 int32_t bot_class,
                                 const Vec3& pos,
                                 float hp,
                                 bool is_bipod) const noexcept;
    bool     IsOpsNativeMgrOk() const noexcept { return ops_native_mgr_ok_; }
    bool     IsOpsMaskBlackout() const noexcept { return ops_mask_blackout_; }
    int32_t  GetAttackerTeam() const noexcept { return attacker_team_; }
    int32_t  GetDefenderTeam() const noexcept { return defender_team_; }
    bool     IsOpsRetreatActive() const noexcept { return ops_retreat_active_; }
    uint64_t GetOpsRetreatingDefMask() const noexcept { return ops_retreating_def_mask_; }
    uint32_t GetOpsPrevPolyCount() const noexcept { return ops_prev_poly_count_; }
    uint32_t GetOpsSectorEpoch() const noexcept { return ops_sector_epoch_; }
    float    GetOpsSectorStallSec() const noexcept {
        return static_cast<float>(ops_sector_stall_ticks_) / 30.0f;
    }
    uint64_t GetOpsActiveGoalMask() const noexcept { return ops_active_union_; }
    uint64_t GetOpsPrevGoalMask() const noexcept { return ops_prev_union_; }
    float    GetOpsRearGateDist() const noexcept { return ops_rear_gate_m_; }
    float    GetDistToNearestActiveAttackFlag(const Vec3& pos) const noexcept;
    bool     GetOpsFlagCentroid(uint64_t mask, Vec3& out) const noexcept;
    int32_t  GetOpsAssignedGoal(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? bot_assigned_goal_[bot_idx] : -1;
    }
    bool     IsOpsGuardBot(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? ops_is_guard_bot_[bot_idx] : false;
    }
    bool     IsBotInAssignedCap(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? bot_in_assigned_cap_[bot_idx] : false;
    }
    void     GetOpsDefTierCounts(uint32_t out[3]) const noexcept;
    uint32_t GetOpsSectorDebounceTriggers() const noexcept { return ops_sector_debounce_triggers_; }
    uint32_t GetOpsUrgentCollapseTriggers() const noexcept { return ops_urgent_collapse_triggers_; }
    int32_t  GetEffectiveOpsAtkStrength() const noexcept { return ops_eff_atk_strength_; }
    int32_t  GetEffectiveOpsDefStrength() const noexcept { return ops_eff_def_strength_; }
    bool     IsPointNearPrevOpsSector(const Vec3& pos) const noexcept;
    void     ClearOpsBotHoldForProvost(int32_t bot_idx) noexcept;
    bool     IsGoalAllowedForTeam(int32_t team, int32_t goal_id) const noexcept;

    // Wave 3 (Hook P): 复活落地首轮目标意图锁与只读查询接口
    void     LockBotSpawnGoal(uint32_t bot_idx,
                              int32_t goal_id,
                              uint64_t now_tick,
                              uint32_t duration_ticks = 900U) noexcept;
    int32_t  QueryBotSpawnGoalLock(int32_t bot_idx, int32_t team, uint64_t now_tick) const noexcept;
    int32_t  QuerySquadGoal(int32_t team, int32_t squad_id) const noexcept;
    bool     IsUrgentCapGoal(int32_t team, int32_t goal_id) const noexcept;
    bool     IsInOpsSectorTransitionWindow(uint64_t now_tick, uint64_t window_ticks = 90ULL) const noexcept;

private:
    struct BotSpawnGoalLock {
        int32_t  goal_id     = -1;
        uint64_t expire_tick = 0ULL;
    };
    struct SquadState {
        bool     active          = false;
        uint32_t key             = 0;     // 真实 squad_id 或虚拟小队编号
        int32_t  locked_goal     = -1;
        uint64_t commit_until    = 0;
        int32_t  peak_alive      = 0;     // 锁定时人数，用于判定团灭过半
        bool     is_backcap      = false; // 征服反压家真·敌后偷点小队（豁免 6s 路过近点破锁）
    };

    void RefreshFrameSnapshots(IBf1Runtime& rt, BrainSharedState& shared) noexcept;
    void SolveAllTeams(IBf1Runtime& rt,
                       BrainSharedState& shared,
                       L2ShadowPath& l2,
                       BrainTelemetry& telemetry,
                       uint64_t now_tick) noexcept;
    void SolveTeam(int32_t team,
                   uint64_t now_tick,
                   BrainSharedState& shared,
                   BrainTelemetry& telemetry) noexcept;

    bool ApplyGoalToBotNav(int32_t bot_idx,
                           BotNav& nav,
                           int32_t new_goal_id,
                           const Vec3& new_goal_pos,
                           uint64_t now_tick,
                           bool allow_clear_searching,
                           IBf1Runtime& rt,
                           BrainSharedState& shared,
                           L2ShadowPath& l2,
                           BrainTelemetry& telemetry) noexcept;

    bool     solved_once_         = false;
    bool     compact_map_         = false;
    bool     operations_mode_     = false;
    uint32_t native_mode_word_    = 0U;
    bool     capture_pressure_on_ = false;
    bool     ops_director_on_     = false;
    bool     ops_def_depth_on_    = false;
    bool     ops_latched_         = false;
    bool     ops_native_mgr_ok_   = false;
    bool     ops_mask_blackout_   = false;
    bool     ops_retreat_active_  = false;
    int32_t  attacker_team_       = 0;
    int32_t  defender_team_       = 0;
    uint32_t ops_prev_poly_count_ = 0U;
    uint64_t ops_retreating_def_mask_ = 0ULL;
    uint64_t ops_stable_mask_[2]{};
    uint64_t ops_active_union_    = 0ULL;
    uint64_t ops_prev_union_      = 0ULL;
    uint64_t ops_pending_union_   = 0ULL;
    uint64_t ops_pending_union_ticks_ = 0ULL;
    uint64_t ops_blackout_start_tick_ = 0ULL;
    uint32_t ops_sector_epoch_    = 0U;
    uint64_t ops_sector_change_tick_ = 0ULL;
    uint64_t ops_sector_start_tick_  = 0ULL; // S5-2: 当前扇区首次锁定时间（不污染 IsInOpsSectorTransitionWindow）
    uint64_t ops_sector_stall_ticks_  = 0ULL;
    uint64_t ops_auto_deadlock_ticks_ = 0ULL; // S5-2: 真僵局累计时长（所有敌旗 >=85% 且攻方圈内 0 人时才累加；拉锯暂停不回落）
    int32_t  ops_prev_atk_held_cnt_   = 0;
    int32_t  ops_eff_atk_strength_    = 100; // S5-2: 当帧生效攻方强度（手动非零优先，否则默认态 3 档慢步单调递增，切扇区归零）
    int32_t  ops_eff_def_strength_    = 100; // S5-2: 当帧生效守方强度（手动非零优先，否则连续速崩/大扇区平推给 115，稳住即回落）
    uint8_t  ops_auto_atk_tier_       = 0U;  // S5-2: 当前扇区攻方自动档位 (0..3, 同扇区内只升不回落)
    uint8_t  ops_fast_loss_streak_    = 0U;  // S5-2: 守方连续速崩扇区计数
    bool     ops_auto_def_boost_active_ = false; // S5-2: 守方温和稳阵脚补偿激活标志（可回落）
    float    ops_rear_gate_m_     = 95.0f;
    uint32_t ops_sector_debounce_triggers_ = 0U;
    uint32_t ops_urgent_collapse_triggers_ = 0U;
    uint64_t last_solve_tick_     = 0;
    int32_t  cached_bot_count_    = 0;
    int32_t  cached_goal_count_   = 0;
    uint64_t team_goal_mask_[2]{};
    uint64_t bot_goal_ban_until_[MAX_BOTS][MAX_GOALS]{};
    bool     urgent_cap_goal_[2][MAX_GOALS]{};
    bool     bot_is_backcap_[MAX_BOTS]{};
    bool     ops_is_guard_bot_[MAX_BOTS]{};
    uint8_t  ops_def_tier_[MAX_BOTS]{};
    bool     ops_urgent_collapse_bot_[MAX_BOTS]{};
    bool     ops_retreating_bot_[MAX_BOTS]{};
    bool     bot_in_assigned_cap_[MAX_BOTS]{};
    int32_t  goal_in_cap_count_[2][MAX_GOALS]{};
    // 手术 3: 攻方每目标旗二楼 TPS 分配/到达追踪与死路二楼自动熔断
    uint32_t atk_upper_assigns_[MAX_GOALS]{};
    uint32_t atk_upper_arrivals_[MAX_GOALS]{};
    uint64_t atk_upper_first_assign_tick_[MAX_GOALS]{};
    bool     atk_upper_tripped_[MAX_GOALS]{};

    uint8_t ComputeOpsDefTier(int32_t bot_idx, int32_t bot_class, int32_t goal_id) const noexcept;
    void UpdateOpsAutoBalance(const BrainSharedState& shared, uint64_t now_tick) noexcept;
    Vec3 ComputeOpsAttackDir(int32_t goal_id) const noexcept;
    void UpdateTacticalPositionForBot(int32_t bot_idx,
                                      int32_t goal_id,
                                      uint64_t now_tick,
                                      const BotNav* nav,
                                      bool goal_needs_cap_fill,
                                      BrainSharedState& shared,
                                      const IBf1Runtime* rt = nullptr) noexcept;
    Vec3 ComputeTpsPosition(int32_t bot_idx,
                            TacticalIntent intent,
                            int32_t goal_id,
                            uint8_t fallback_level,
                            const BotNav* nav,
                            bool& out_high_vantage,
                            bool& out_has_aim_yaw,
                            float& out_aim_yaw,
                            bool* out_is_upper = nullptr,
                            const IBf1Runtime* rt = nullptr) const noexcept;

    const TacticalAtlas*  atlas_   = nullptr;
    const NavSemanticMap* nav_sem_ = nullptr;

    BotTacticalState tactical_[MAX_BOTS]{};
    // 每据点本队已分配进圈 (CAP_CORE / FLANK_ENTRY) 的突击人数（GM §5 P1-5 防无人占点兜底）
    int32_t team_goal_assault_cap_cnt_[2][MAX_GOALS]{};

    GoalInfo    goals_[MAX_GOALS]{};
    BotSnapshot bots_[MAX_BOTS]{};
    uint8_t     bot_ranks_[MAX_BOTS]{};

    // 每个 bot 的持久虚拟小队归属（当游戏 squad_id == 0 时保持跨秒稳定）
    uint32_t virtual_squad_id_[MAX_BOTS]{};
    int32_t  bot_assigned_goal_[MAX_BOTS]{};
    // 每 bot 小目标仇恨到期时间戳 (3.0s = 90 ticks 仇恨粘滞)
    uint64_t micro_threat_until_[MAX_BOTS]{};

    // 每队最多 20 支小队的承诺锁状态
    SquadState       squads_[2][MAX_SQUADS_PER_TEAM]{};
    // Wave 3 (Hook P): 每 Bot 落地首轮目标意图锁（防 HQ 复活反偷家/分流后被 Hook C 派去远旗）
    BotSpawnGoalLock bot_spawn_lock_[MAX_BOTS]{};
};

} // namespace bf1
