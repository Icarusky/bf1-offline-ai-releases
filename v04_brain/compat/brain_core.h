#pragma once

#include <atomic>
#include "bf1_runtime.h"
#include "v04_runtime.h"
#include "brain_shared.h"
#include "brain_telemetry.h"
#include "l1_director.h"
#include "l2_shadow_path.h"
#include "l3_steering.h"
#include "vu_combat.h"
#include "bot_identity.h"
#include "terrain_map.h"
#include "tactical_atlas.h"
#include "targeting_aggro.h"
#include "auto_spot.h"
#include "tactical_phase2.h"
#include "p1_team_supply.h"

namespace bf1 {

class BrainCore {
public:
    BrainCore() noexcept;

    void Reset() noexcept;
    void ResetRoundState() noexcept;
    void SetRuntime(IBf1Runtime* rt) noexcept;
    void SetSpawnRuntime(ISpawnRuntimeExt* srt) noexcept;

    void    OnFrameTick() noexcept;
    void    OnBotMove(int32_t bot_idx, void* move_out_ptr, uint8_t visible, uint8_t door_or_vault_active) noexcept;
    int32_t OnGoalSelect(int32_t bot_idx, void* bot_nav_ptr) noexcept;
    int32_t OnCombat(CombatContext* ctx) noexcept;
    float   OnEdgeCost(const void* navmesh_ptr, const void* path_state_ptr, int32_t neighbor_node_idx, float step_len, int32_t parent_node_idx = -1) noexcept;
    uintptr_t OnSelectSpawn(uintptr_t client_player, uint32_t bot_idx, int32_t team_id, uintptr_t native_sp) noexcept;
    int32_t OnSelectSpawn(int32_t bot_idx, int32_t team, const uintptr_t* candidates, int32_t count) noexcept;
    void    OnNativeDamage(int32_t shooter_idx, int32_t victim_idx, uintptr_t victim_soldier, float damage) noexcept;
    void    OnRefineTarget(int32_t bot_idx, uintptr_t combat_state_ptr, const Vec3* my_pos, int32_t my_team) noexcept;
    int32_t OnSelectLoadout(int32_t bot_idx, int32_t slot, int32_t bot_class, const uintptr_t* candidates, int32_t count) noexcept;
    double  OnPathBudget(double orig_budget, uint64_t bot_ts, uintptr_t bf1bot_base) noexcept;
    double  AdjustPathBudgetPure(double orig_budget, uint64_t bot_ts, uint64_t cur_tick, uint32_t cur_gen, bool* out_reduced = nullptr, double frame_pool_ms = 0.0) noexcept;
    static float ClampHeuristicWeightPure(float w, bool enable_boost) noexcept;
    static float ClampHeuristicWeightForRolePure(float w, bool is_flanker, bool enable_boost) noexcept;

    int32_t  OnPlayerSupplyEval(void* target_player, uint32_t kind, void* target_soldier) noexcept;
    void     OnPlayerSupplyBegin(void* task_ptr, uint32_t bot_index) noexcept;
    void     OnP1TeamFrame(uintptr_t bf1bot_base) noexcept;
    uint32_t OnP1BotCap(uint32_t orig_r12d, uint32_t max_cap_ecx, uintptr_t bf1bot_base) noexcept;
    uint8_t  OnP1SwitchCapture(void* r15_ctx, void* msg_ptr, void* out_buf, uint8_t orig_ret, uintptr_t bf1bot_base) noexcept;
    void     OnP1SwitchConfirm(void* out_buf, uintptr_t bf1bot_base) noexcept;
    int32_t  SelectClassForOps(int32_t bot_idx, int32_t team_id, int32_t orig_class, uintptr_t client_player) noexcept;
    uint8_t  EvaluateRetreatZoneAllow(uint32_t bot_idx, const Vec3* pos, uintptr_t ret_rva) noexcept;
    int32_t  FormatBotName(char* out_buf, uint32_t out_cap, uint32_t bot_idx_1based) noexcept;

    BrainSharedState&           SharedState() noexcept { return shared_; }
    const V04OpsTelemetryStats& GetOpsTelemetry() noexcept;
    void                  RecordHookPerf(int32_t hook_id, uint64_t dt_qpc) noexcept;
    void                  RecordEdgeCostCall() noexcept { ++perf_.d_calls; }
    uint64_t              EdgeCostCallCount() const noexcept { return perf_.d_calls; }
    void                  RecordEdgeCostSampledTicks(uint64_t est_dt_qpc) noexcept {
        perf_.d_ticks += est_dt_qpc;
        perf_.cur_frame_ticks += est_dt_qpc;
    }
    void                  RecordSehCaught() noexcept { ++perf_.seh_hits; }
    L1Director&           L1() noexcept { return l1_; }
    L2ShadowPath&         L2() noexcept { return l2_; }
    L3Steering&           L3() noexcept { return l3_; }
    VuCombatEngine&       Combat() noexcept { return combat_; }
    TacticalAtlas&        Atlas() noexcept { return atlas_; }
    TargetingAggroSystem& Targeting() noexcept { return targeting_; }
    AutoSpotSystem&       AutoSpot() noexcept { return auto_spot_; }
    TacticalPhase2&       Phase2() noexcept { return phase2_; }
    P1TeamSupplyModule&   P1TeamSupply() noexcept { return p1_team_supply_; }
    BrainTelemetry&       Telemetry() noexcept { return telemetry_; }
    NavSemanticMap&       SemanticMap() noexcept { return nav_sem_; }

    bool     IsRoundFreezeActive() const noexcept { return round_freeze_active_; }
    bool     IsBotOpsSmokePushing(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) && (ops_smoke_push_[bot_idx] != 0U);
    }
    uint64_t GetBotSpawnTick(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? spawn_tick_[bot_idx] : 0ULL;
    }
    uint8_t  QueryDeathThreatHeat(int32_t team, const Vec3& pos) const noexcept;
    void     StampDeathThreatForTest(int32_t team, const Vec3& pos) noexcept { StampDeathThreat(team, pos); }
    void     SetBotStanceModeForTest(int32_t bot_idx, uint8_t mode) noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS && mode <= 4U) {
            stance_[bot_idx].mode = static_cast<StanceMode>(mode);
        }
    }

private:
    struct BotTrackState {
        bool    valid = false;
        bool    alive = false;
        int32_t team  = 0;
        Vec3    pos{};
    };

    BrainSharedState  shared_{};
    LiveBf1Runtime    live_rt_{};
    IBf1Runtime*      rt_ = nullptr;
    V04SpawnRuntime   live_spawn_rt_{};
    ISpawnRuntimeExt* spawn_rt_ = nullptr;
    L1Director       l1_{};
    L2ShadowPath     l2_{};
    L3Steering       l3_{};
    VuCombatEngine     combat_{};
    BotIdentityManager   identity_{};
    TacticalAtlas        atlas_{};
    TargetingAggroSystem targeting_{};
    AutoSpotSystem       auto_spot_{};
    TacticalPhase2       phase2_{};
    P1TeamSupplyModule   p1_team_supply_{};
    BrainTelemetry       telemetry_{};

    bool             has_prev_goals_   = false;
    int32_t          prev_valid_goals_ = 0;
    int32_t          prev_total_goals_ = 0;
    Vec3             prev_first_goal_pos_{};
    int32_t          prev_alive_count_ = 0;
    int32_t          active_map_id_    = 0;
    BotTrackState    bot_track_[MAX_BOTS]{};
    uint32_t         last_synced_preset_ = 0xFFFFFFFFU;
    uint64_t         last_rank_sync_tick_ = 0ULL;

    struct ActivePathSlot {
        const void* path_state        = nullptr;
        int32_t     bot_idx           = -1;
        int32_t     team              = 0;
        int32_t     bot_class         = 0;
        uint8_t     want_high_vantage = 0U;
        uint8_t     is_flanker        = 0U;
        uint8_t     flank_lane        = 0U; // Stage 3: squad_id % 3 纯拓扑分流通道 (0=战壕/近墙, 1=建筑/二楼, 2=常规)
    };

    static constexpr int32_t MAX_ACTIVE_PATH_SLOTS = MAX_BOTS;
    static constexpr int32_t PATH_SLOT_HASH_SIZE   = 256; // S5-1: MAX_BOTS=128 -> 256 槽保持 <=50% 负载因子防满表死循环
    static constexpr int32_t CROWD_HASH_SIZE       = 256;
    static constexpr int32_t PATH_BOOK_DIM         = 128; // 128x128 @ 8m = 1024x1024m (16KB/team)
    static constexpr int32_t PATH_BOOK_SIZE        = PATH_BOOK_DIM * PATH_BOOK_DIM;

    static constexpr int32_t MAX_RECENT_SPAWNS     = 32;
    struct RecentSpawnRec {
        uintptr_t sp_ptr = 0ULL;
        Vec3      pos{};
        bool      has_pos = false;
        uint64_t  tick    = 0ULL;
    };
    RecentSpawnRec   recent_spawns_[2][MAX_RECENT_SPAWNS]{};
    int32_t          recent_spawn_cursor_[2] = {0, 0};

    // Wave 3 (Hook P): 复活看门狗、实体黑名单、反偷家小队配额与只读遥测
    struct BotSpawnWatchdog {
        uintptr_t last_override_sp   = 0ULL;
        uint64_t  last_override_tick = 0ULL;
        uint32_t  epoch_at_override  = 0U;
    };
    static constexpr int32_t MAX_SPAWN_BLACKLIST = 32;
    struct SpawnBlacklistRec {
        uintptr_t sp_ptr      = 0ULL;
        uint64_t  expire_tick = 0ULL;
    };
    static constexpr int32_t MAX_HOME_RECAP_SQUADS = 8;
    struct HomeRecapSquadRec {
        int32_t  squad_id    = 0;
        int32_t  goal_id     = -1;
        uint64_t expire_tick = 0ULL;
    };
    BotSpawnWatchdog     spawn_watchdog_[MAX_P1_BOT_ROSTER]{};
    SpawnBlacklistRec    spawn_blacklist_[MAX_SPAWN_BLACKLIST]{};
    int32_t              spawn_blacklist_cursor_ = 0;
    HomeRecapSquadRec    home_recap_squads_[2][MAX_HOME_RECAP_SQUADS]{};
    uint32_t             spawn_state_gen_   = 0U;
    uintptr_t            spawn_state_world_ = 0ULL;
    V04OpsTelemetryStats ops_telemetry_{};

    ISpawnRuntimeExt* ResolveSpawnRuntime() noexcept;
    void ResetSpawnSelectState(uint32_t gen, uintptr_t world) noexcept;
    void BlacklistSpawnEntity(uintptr_t sp_ptr, uint64_t expire_tick) noexcept;
    bool IsSpawnBlacklisted(uintptr_t sp_ptr, uint64_t now_tick) const noexcept;
    void RecordRecentSpawnChoice(int32_t tslot, uintptr_t sp_ptr, const Vec3& pos, uint64_t now_tick) noexcept;

    ActivePathSlot   active_path_slots_[MAX_ACTIVE_PATH_SLOTS]{};
    int32_t          active_path_slot_cnt_ = 0;
    int16_t          path_slot_hash_[PATH_SLOT_HASH_SIZE]{}; // S5-1: int16_t 防 slot >= 128 符号翻转溢出
    // Top 3: OnEdgeCost 1 槽 path_state_ptr 热缓存（原生 A* 同批次连续展开同一 Bot 数百条边 O(1) 免哈希）
    const void*      last_edge_ps_ptr_     = nullptr;
    uint64_t         last_edge_ps_tick_    = 0ULL;
    int32_t          last_edge_bot_idx_    = -1;
    int32_t          last_edge_team_       = 0;
    int32_t          last_edge_class_      = 0;
    uint8_t          last_edge_hi_         = 0U;
    uint8_t          last_edge_flanker_    = 0U;
    uint8_t          last_edge_flank_lane_ = 0U;
    const void*      cached_nav_ptr_       = nullptr;
    NavMeshHeader    cached_nav_hdr_{};
    NavSemanticMap   nav_sem_{}; // Stage 3 底座: 切图 1 次预计算 .nav 语义位图 (O(1) 无锁查表)
    double           cached_nav_inv_w_     = 0.0;
    bool             cached_nav_full_      = false;
    uint64_t         cached_nav_tick_      = 0ULL;
    uint8_t          crowd_hash_[2][CROWD_HASH_SIZE]{};
    uint8_t          path_book_[2][PATH_BOOK_SIZE]{};
    uint8_t          threat_heat_[2][PATH_BOOK_SIZE]{}; // M3 P3: 32KB 双阵营死亡/火力记忆热图 (128x128 @ 8m)
    uint32_t         bot_path_sig_[MAX_BOTS]{};
    uint64_t         chase_active_until_[MAX_BOTS]{};
    uint64_t         chase_cd_until_[MAX_BOTS]{};
    Vec3             chase_anchor_[MAX_BOTS]{};
    uint64_t         chase_anchor_tick_[MAX_BOTS]{};
    // Wave S2-C3: 中远距残血 (<45HP) 主动找掩体退避打样状态
    uint64_t         cover_retreat_until_[MAX_BOTS]{};
    uint64_t         cover_retreat_cd_[MAX_BOTS]{};
    Vec3             cover_retreat_pos_[MAX_BOTS]{};
    uint64_t         last_book_decay_tick_ = 0ULL;
    uint64_t         last_heat_decay_tick_ = 0ULL;
    uint64_t         cached_now_tick_      = 0ULL;
    // Wave 2A (bit12): 全局开局冻结检测与每 Bot 出生/复活时间戳 (3s 冷启动保护)
    bool             round_freeze_active_  = false;
    bool             freeze_sample_valid_  = false;
    uint64_t         freeze_sample_tick_   = 0ULL;
    Vec3             freeze_anchor_[MAX_BOTS]{};
    bool             freeze_anchor_alive_[MAX_BOTS]{};
    uint64_t         spawn_tick_[MAX_BOTS]{};

    // Phase 1: 步兵姿态避险 + LMG 分场景架枪 per-bot 状态机 (0 堆分配)
    enum class StanceMode : uint8_t {
        Stand       = 0,
        CoverCrouch = 1,
        CoverBipod  = 2,
        ProneBipod  = 3,
        CoverProne  = 4
    };
    struct BotStanceState {
        StanceMode mode                 = StanceMode::Stand;
        uint64_t   mode_enter_tick      = 0ULL;
        uint64_t   last_pose_req        = 0ULL;
        uint64_t   crouch_cd_until      = 0ULL;
        uint64_t   prone_cover_cd_until = 0ULL;
        uint64_t   bipod_cd_until       = 0ULL;
        uint64_t   last_probe_tick      = 0ULL;
        uint64_t   last_damage_tick     = 0ULL;
        float      prev_hp              = 100.0f;
        float      enter_hp             = 100.0f;
        float      frame_hp_drop        = 0.0f;
        uint8_t    bipod_tried_crouch   = 0U;
        uint8_t    bipod_activated      = 0U;
        uint8_t    blocked_ticks        = 0U;
        // Phase 1 修复: Support phase==0 追人期防卡死看门狗 (原地停滞 >=2.2s 自动解除礼让交还 L3 脱困)
        Vec3       approach_anchor{};
        uint64_t   approach_anchor_tick = 0ULL;
    };
    BotStanceState   stance_[MAX_BOTS]{};
    // S1-1: 主线程写、A* OnEdgeCost 线程纯只读的双缓冲无锁 DOT 快照（彻底消除跨线程竞态）
    DotHazard             dot_snap_buf_[2][MAX_DOT_ENTRIES]{};
    int32_t               dot_snap_cnt_[2]{0, 0};
    std::atomic<uint32_t> dot_snap_active_{0U};
    int32_t               cached_dot_cnt_  = 0;
    uint64_t              dot_cache_tick_  = 0ULL;
    bool                  dot_cache_valid_ = false;
    // S1-3: 局间切图/世代切换/空房重置状态追踪
    uint64_t              prev_frame_tick_   = 0ULL;
    uint32_t              prev_round_gen_    = 0U;
    bool                  round_state_dirty_ = false;
    uint8_t               last_global_bot_count_ = 0U;
    uint32_t              last_global_bot_gen_   = 0xFFFFFFFFU;
    uint32_t              last_p1_cap_seeded_gen_ = 0xFFFFFFFFU;
    uint32_t              native_cap_baseline_   = 0xFFFFFFFFU;
    uint32_t              in_match_setbot_override_ = 0xFFFFFFFFU;
    uint32_t              last_written_bot_cap_  = 0xFFFFFFFFU;
    uint64_t              last_p1_frame_tick_    = ~0ULL;
    bool                  custom_p1_backend_attached_ = false;

public:
    // 离线单测辅助：在给定虚拟 cap_slot 上走与实机 OnFrameTick 100% 同构的状态机
    void StepGlobalBotCapSlotForTest(volatile uint32_t* cap_slot, uint32_t cur_gen, uint8_t trans_flag) noexcept;
    void SetP1BackendForTest(IP1TeamSupplyBackend* bk) noexcept {
        p1_team_supply_.SetBackend(bk);
        custom_p1_backend_attached_ = (bk != nullptr);
    }

private:
    uint64_t              gas_mask_grace_until_[MAX_BOTS]{};
    int8_t                chase_lat_pref_[MAX_BOTS]{};  // 追击绕角侧向记忆 (+1/-1)，杜绝左右 90° 帧间抽搐
    uint8_t               preaim_active_[MAX_BOTS]{};   // 拐角预瞄滞回态，杜绝 55° 边界反复切进切出抽搐
    // Stage 4A (S4-1 / S4-2): 行动模式圈外压进缓存、冲刺切近缓存、后方补给礼让屏蔽与后方滞留督战状态
    uint8_t               ops_push_into_zone_[MAX_BOTS]{};
    uint8_t               ops_sprint_approach_[MAX_BOTS]{};
    uint8_t               ops_smoke_push_[MAX_BOTS]{};
    uint8_t               ops_rear_no_sup_yield_[MAX_BOTS]{};
    uint16_t              rear_idle_ticks_[MAX_BOTS]{};
    float                 rear_anchor_dist_[MAX_BOTS]{};
    uint64_t              provost_replan_cd_[MAX_BOTS]{};
    // 透传模式（行动/小模式）极端原生死卡兜底追踪：仅 fail_count>=12 且 5s 位移<1m 时置 goal=-1 交还原生重选
    uint16_t              passthrough_stuck_ticks_[MAX_BOTS]{};
    Vec3                  passthrough_stuck_anchor_[MAX_BOTS]{};
    uint64_t              passthrough_stuck_cd_[MAX_BOTS]{};
    uint32_t              last_ops_epoch_         = 0U;
    uint64_t              ops_epoch_change_tick_  = 0ULL;
    bool                  ops_initial_grace_done_ = false;
    // Hook N 同波/同帧并发复活近期兵种覆盖缓存 (<=120t)，防止快照延迟导致医疗/支援刷爆
    struct RecentHookNRec {
        int32_t  chosen_class = -1;
        int32_t  team         = 0;
        uint64_t tick         = 0ULL;
    };
    RecentHookNRec        hook_n_recent_[MAX_BOTS]{};

    // M1C: 原生 A* 寻路预算削减状态（还原 dinput8+0x1C70 + Top 2 保守单帧全局总毫秒池）
    struct PathBudgetState {
        uint64_t last_tick             = 0ULL;
        uint32_t last_gen              = 0U;
        uint32_t calls_this_tick       = 0U;
        uint32_t prev_tick_calls       = 0U;
        double   budget_used_this_tick = 0.0;
        uint64_t full_cnt              = 0ULL;
        uint64_t reduced_cnt           = 0ULL;
        uint64_t win_full_cnt          = 0ULL;
        uint64_t win_reduced_cnt       = 0ULL;
    };
    PathBudgetState  path_budget_{};

    // M1A: 轻量分段耗时统计（含单帧总耗时 P99 / Max + Top 1 实机 w 直方图，不改 BrainSharedState ABI）
    struct HookPerfStats {
        uint64_t a_ticks         = 0ULL;
        uint64_t b_ticks         = 0ULL;
        uint64_t d_ticks         = 0ULL;
        uint64_t e_ticks         = 0ULL;
        uint64_t l_ticks         = 0ULL;
        uint64_t a_calls         = 0ULL;
        uint64_t b_calls         = 0ULL;
        uint64_t d_calls         = 0ULL;
        uint64_t e_calls         = 0ULL;
        uint64_t l_calls         = 0ULL;
        uint64_t seh_hits        = 0ULL;
        uint64_t b_rays          = 0ULL;
        uint64_t w_lo            = 0ULL; // Top 1: path_state+0x44 < 0.80f (如道路图 0.60f)
        uint64_t w_mid           = 0ULL; // Top 1: 0.80f <= w <= 1.05f (如多目标盒 1.00f)
        uint64_t w_hi            = 0ULL; // Top 1: w > 1.05f (如原生 1.50f 或已托底 1.15f)
        uint64_t w_boost         = 0ULL; // Top 1: 实际抬升至 1.15f 的次数
        uint64_t win_start       = 0ULL;
        uint64_t cur_frame_ticks = 0ULL;
        uint32_t frame_us_ring[900]{};
        uint32_t frame_us_cnt    = 0U;
        uint32_t frame_max_us    = 0U;
    };
    HookPerfStats    perf_{};

    void MaybeFlushPerfLog(uint64_t frame_ticks) noexcept;

    void ResetBotStance(int32_t bot_idx) noexcept;
    bool ResolveCachedNavHeader(const void* nav_ptr, NavMeshHeader& out_hdr, uint64_t now_tick) noexcept;
    void UpdatePhase1StanceAndBipod(int32_t bot_idx,
                                    BotMoveOut* mo,
                                    uint8_t visible,
                                    uint8_t door_or_vault_active,
                                    bool has_threat,
                                    const Vec3& threat_pos,
                                    bool tac_adv,
                                    bool is_armor,
                                    uint64_t now_tick,
                                    float cached_hp,
                                    bool ops_push = false) noexcept;

    void RefreshEdgeCostCache() noexcept;
    void SyncBotRanksForPreset() noexcept;
    void SyncMapStaticBans(const GoalInfo* goals, int32_t goal_cnt) noexcept;
    void StampDeathThreat(int32_t team, const Vec3& pos) noexcept;
};

BrainCore& GetBrainCore() noexcept;

} // namespace bf1
