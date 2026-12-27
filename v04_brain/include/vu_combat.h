#pragma once

#include <cmath>
#include <cstdint>
#include "bf1_abi.h"
#include "bf1_runtime.h"
#include "brain_shared.h"

namespace bf1 {

class TargetingAggroSystem;

enum class WeaponKind : uint8_t {
    SMG     = 0,
    Shotgun = 1,
    SLR     = 2,
    LMG     = 3,
    Sniper  = 4,
    Sidearm = 5,
};

struct ActiveWeaponBallistics {
    float muzzle_speed = 0.0f;
    float gravity      = 12.0f;
    bool  from_engine  = false;
};

struct BotCombatHandoff {
    bool      in_active_combat   = false;
    bool      stopped_to_shoot   = false;
    bool      tactical_advancing = false;
    uint64_t  last_combat_tick   = 0ULL;
    uint64_t  advance_tick       = 0ULL;
    Vec3      last_threat_pos{};
    uintptr_t last_target_health = 0ULL;
    float     last_target_hp     = 100.0f;
    float     last_my_hp         = 100.0f;
    // Wave 2A (bit11): 供 Hook B 在 DoorTransit 真关门贴脸 <=10m 遇敌时恢复本帧合法射击命令
    uint8_t   last_fire_cmd       = 0U;
    uint8_t   last_ads_cmd        = 0U;
    float     last_fire_yaw       = 0.0f;
    float     last_fire_pitch     = 0.0f;
    float     last_out_fwd        = 0.0f;
    float     last_out_strafe     = 0.0f;
    uint8_t   last_out_sprint_cmd = 0U;
    uint64_t  last_fire_cmd_tick  = 0ULL;
};

struct BotCombatRuntime {
    bool     active_takeover = false;
    uint64_t last_tick       = 0ULL;
    uint64_t rng_state       = 0ULL;
    float    inaccuracy_trait = 0.5f;
    float    reaction_trait   = 0.5f;
    int32_t  last_rank        = BOT_RANK_DEFAULT;

    // 武器元数据缓存
    uintptr_t              cached_weapon_ptr       = 0ULL;
    int32_t                cached_active_slot      = 0;
    bool                   cached_slot_valid       = false;
    bool                   cached_ballistics_valid = false;
    ActiveWeaponBallistics cached_ballistics{};
    WeaponKind             cached_weapon_kind      = WeaponKind::SMG;
    int32_t                observed_max_clip       = 0;
    int32_t                prev_clip               = -1;

    // 阶段①：抗遮挡速度追踪
    uintptr_t last_target_soldier    = 0ULL;
    uintptr_t last_target_player     = 0ULL;
    uintptr_t last_target_health     = 0ULL;
    Vec3      prev_target_pos{};
    Vec3      last_aim_target_pos{};
    bool      has_prev_target_pos    = false;
    uint32_t  vel_sample_cnt         = 0U;
    float     time_since_prev_sample = 0.0f;
    Vec3      v_real{};
    Vec3      v_seen{};
    float     lost_sight_sec         = 0.0f;
    float     last_valid_dist        = 0.0f;
    float     last_muzzle_speed      = 500.0f;
    float     last_gravity           = 12.0f;

    // 自身位移与受击血量追踪
    bool  has_prev_self_pos = false;
    Vec3  prev_self_pos{};
    float self_speed        = 0.0f;
    bool  has_prev_my_hp    = false;
    float prev_my_hp        = 100.0f;

    // 阶段②：VU BotAimError (OU Drift + Acquire + Flinch)
    bool  acquire_pending = true;
    float drift_yaw       = 0.0f;
    float drift_pitch     = 0.0f;
    float acq_yaw         = 0.0f;
    float acq_pitch       = 0.0f;
    float flinch_yaw      = 0.0f;
    float flinch_pitch    = 0.0f;

    // 阶段③：反应时间 + 平滑转枪 + Wave 2A (专题 A-补充: 非预瞄二段察觉与初见散布收敛)
    float notice_delay     = 0.0f;
    float reaction_delay   = 0.20f;
    float reaction_elapsed = 0.0f;
    bool  reaction_ready   = false;
    float acq_warmup_rem   = 0.0f;
    float acq_warmup_dur   = 0.45f;
    float acq_peak_mult    = 0.0f;
    float last_init_ang    = 0.0f;
    float out_yaw          = 0.0f;
    float out_pitch        = 0.0f;
    bool  has_out_angles   = false;

    // 阶段④ & ⑤：停跑稳枪 + ADS + 点射 + 俯仰压枪
    float   ads_hold_sec        = 0.0f;
    float   settle_elapsed      = 0.0f;
    bool    is_stopping         = false;
    float   stop_cycle_elapsed  = 0.0f;
    bool    in_breather_move    = false;
    float   breather_elapsed    = 0.0f;
    int32_t burst_shots_fired   = 0;
    float   burst_fire_sec      = 0.0f;
    bool    in_burst_pause      = false;
    float   burst_pause_elapsed = 0.0f;
    float   recoil_pitch_comp   = 0.0f;
    float   last_recoil_gain    = 0.50f;
    float   last_steady_sigma   = 0.0f;
    float   sniper_sway_phase   = 0.0f;
    float   sniper_lead_bias    = 1.0f;

    // 枪口防撞墙射线缓存
    uint8_t   shot_clear            = 1U;
    uint64_t  last_ray_tick         = 0ULL;
    Vec3      last_ray_pos{};
    uintptr_t last_ray_target       = 0ULL;
    bool      has_ray_cache         = false;
    // Wave 2A (bit11): 胸口撞矮墙抬头补测命中后的短时保高锁（防下帧再压回窗台）
    uint64_t  head_probe_until_tick = 0ULL;
    uintptr_t head_probe_target     = 0ULL;

    // 1Hz combat_contact 去重
    uint64_t last_contact_log_tick = 0ULL;

    // M3 P1 + GX: 中远距僵持破局计时器 + 冲点防切靶清零计时器
    float    engage_same_target_sec = 0.0f;
    float    cap_stall_sec          = 0.0f;
    uint64_t advance_until_tick     = 0ULL;
    float    target_hp_at_duel_start = -1.0f;

    // 隔墙打不到 (shot_clear==0) 连续移动计时器：>=1.2s 自动把朝向交还 nav_yaw，消灭隔墙长时间滑步
    float    blocked_move_sec        = 0.0f;
    bool     blocked_nav_face_active = false;

    // 阶段 2A + Smoke Batch 2：目标被烟幕遮断累计时长与遮断前晴朗锚点冻结状态（纯内部状态，零触碰 BrainSharedState 0x6C0 ABI）
    float    smoke_occluded_sec      = 0.0f;
    Vec3     last_unsmoked_aim_pos{};
    uint64_t last_unsmoked_tick      = 0ULL;
    bool     had_unsmoked_engagement = false;
    bool     last_unsmoked_spotted   = false;
    bool     was_smoke_occluded      = false;

    // 阶段 2A 优化：持续锁敌接触秒数，同步写回 [r14+0xB4] 解封原生手雷与烟雾弹投掷门控
    float    contact_sec            = 0.0f;

    // 阶段 3 / Phase 1: 武器指针/类型/距敌缓存 + 真架枪反馈标志
    uintptr_t  last_weapon_ptr      = 0ULL;
    WeaponKind last_weapon_kind     = WeaponKind::SMG;
    float      last_target_dist     = 0.0f;
    bool       bipod_supported      = false;
    uint64_t   bipod_grace_until_tick = 0ULL; // Stage 2 (S2-2): 1.5s 脚架防抖保持窗口，防地面微抖瞬掉脚架强起冲锋
    bool       gas_mask_active      = false;  // Stage 1 (S1-1): 毒气云内戴防毒面具时切腰射禁 ADS 卡枪
    bool       in_open_exposed      = false;  // Stage 3 (D-1): 当前处于 NavSemanticMap 开阔暴露区
    float      blocked_stance_sec   = 0.0f;
    uint64_t   last_hot_combat_tick = 0ULL;   // v0.4 CQB: 最近可见交火帧，3s 内保持热交火警觉态防近战换靶/重入反复重罚反应期
    uint64_t   ops_leapfrog_stop_until = 0ULL; // Hotfix v3: 行动模式医疗/支援蛙跳短停压制截止 tick
    uint64_t   ops_leapfrog_cd_until   = 0ULL; // Hotfix v3: 行动模式医疗/支援蛙跳短停冷却截止 tick
};

// ============================================================================
// 纯数学工具（暴露供单测与热路径共享）
// ============================================================================
float NormRad(float a) noexcept;
float Wrap2Pi(float a) noexcept;

float SolveQuadraticInterceptTime(const Vec3& rel_pos,
                                  const Vec3& target_vel,
                                  float bullet_speed) noexcept;

float ComputeNetBulletDrop(float dist,
                           float travel_time,
                           float bullet_speed,
                           float gravity,
                           float zero_dist = 75.0f) noexcept;

// P0-1: 切向角速度含 std::max(0.0f, ...) 防止浮点舍入产生 NaN
float ComputeTangentialAngularSpeed(const Vec3& rel_pos,
                                    const Vec3& target_vel) noexcept;

// P0-2: 严格镜像 0x1800BB356 的导航角 -> 视角坐标系旋转
void RotateNavToLocalMove(float nav_yaw,
                          float out_yaw,
                          float nav_fwd,
                          float scale,
                          float& out_fwd,
                          float& out_strafe) noexcept;

// 武器 4 跳实时初速/重力读取（经原生安全读 0x1800413E0/0x180040E50 + vtable 校验）
ActiveWeaponBallistics ReadActiveWeaponBallistics(uintptr_t client_weapon,
                                                  const IBf1Runtime& rt) noexcept;

ActiveWeaponBallistics GetFallbackBallistics(WeaponKind kind) noexcept;

// ============================================================================
// Bot 真实等级 (1..150) -> 个体绝对枪法/反应模型 + 难度档位等级分布塑形
// ============================================================================
struct RankSkillProfile {
    float error_scale       = 1.0f;  // 个体枪法误差倍率 (越小越准; v1.1: 1级~3.20x, 150级~0.50x)
    float base_reaction_sec = 0.22f; // 基础反应延迟 (秒; v1.1: 1级~0.38s, 150级~0.14s，另有 Zone 0 生理地板)
    float track_lag_sec     = 0.08f; // 移动靶速度追踪滞后 (秒; 1级~0.24s, 150级~0.03s)
    float acq_tau_sec       = 0.25f; // 切靶过冲收敛时间常数 (秒; 1级~0.65s, 150级~0.13s)
    float flinch_scale      = 1.0f;  // 受击抖动倍率 (1级~2.00x, 150级~0.65x)
    float max_turn_rad_s    = 7.0f;  // 平滑转枪最大水平角速度 (rad/s; 1级~2.4, 150级~11.0)
    float aim_smooth_tau    = 0.085f;// 人手微调平滑时间常数 (秒; 1级~0.180s, 150级~0.035s)
    float turn_react_scale  = 0.10f; // 大角度转火反应系数 (1级~0.18 -> 90°+0.75s, 150级~0.06 -> +0.25s)
    float sniper_sway_mrad  = 3.0f;  // 狙击高倍镜8字呼吸晃动振幅 (mrad; 1级~5.5, 150级~0.8)
    float sniper_pause_sec  = 2.0f;  // 狙击含拉栓动画真实单发间隔 (秒; 1级~3.20s, 150级~1.35s)
    float sniper_lead_err   = 0.18f; // 狙击移动靶提前量估算偏差幅度 (1级~±35%, 150级~±3%)
};

// 根据难度档位 (0=supernoob, 1=noob, 2=nolimit, 3=hard) 与当前对局 Bot 总数，生成确定性、红蓝均衡且按比例缩放的 Bot 等级 (1..150)
int32_t ComputePresetBotRank(uint32_t preset, int32_t bot_idx, int32_t bot_count = 63) noexcept;

// 根据 Bot 真实等级 (1..150) 唯一决定其绝对枪法与反应（与全局难度档位完全解耦）
RankSkillProfile ComputeRankSkillProfile(int32_t rank) noexcept;

// ============================================================================
// VuCombatEngine: 路线 A2 纯 C++17 VU 射击命中链引擎
// ============================================================================
class VuCombatEngine {
public:
    VuCombatEngine() noexcept;

    void Reset() noexcept;
    void ResetBot(int32_t bot_idx) noexcept;

    // Hook E 主入口：返回 0=透明透传原版, 1=已完整接管（跳板恢复 12 寄存器后跳 0x1800BB4F4）
    int32_t OnCombat(CombatContext* ctx,
                     IBf1Runtime& rt,
                     BrainSharedState& shared,
                     TargetingAggroSystem* targeting = nullptr,
                     bool urgent_cap_push = false,
                     bool target_dir_hot_death_zone = false,
                     bool ops_push_into_zone = false,
                     bool ops_sprint_approach = false,
                     bool ops_smoke_push = false) noexcept;

    bool IsInActiveCombat(int32_t bot_idx, uint64_t now_tick) const noexcept;
    bool IsStoppingThisTick(int32_t bot_idx, uint64_t now_tick) const noexcept;
    bool IsTacticalAdvancing(int32_t bot_idx, uint64_t now_tick) const noexcept;
    const BotCombatHandoff& GetHandoff(int32_t bot_idx) const noexcept { return handoff_[bot_idx]; }
    const BotCombatRuntime& GetState(int32_t bot_idx) const noexcept { return states_[bot_idx]; }

    // Phase 1 (P0-5): 切姿瞬间清空射线缓存，严禁沿用站姿 shot_clear=1 对矮墙/草坡开火
    void InvalidateRayCache(int32_t bot_idx) noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            states_[bot_idx].has_ray_cache = false;
        }
    }
    // Phase 1 (P1-D/E): 写入本帧原生脚架激活状态 (bipod_comp+0x70 == 1)
    void SetBipodSupported(int32_t bot_idx, bool supported) noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            states_[bot_idx].bipod_supported = supported;
        }
    }
    void SetGasMaskActive(int32_t bot_idx, bool active) noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            states_[bot_idx].gas_mask_active = active;
        }
    }
    void SetOpenExposed(int32_t bot_idx, bool exposed) noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            states_[bot_idx].in_open_exposed = exposed;
        }
    }
    bool IsGasMaskActive(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? states_[bot_idx].gas_mask_active : false;
    }
    bool IsBipodSupported(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) && states_[bot_idx].bipod_supported;
    }
    // v0.4 返工: 仅在 Hook B 战术接管改向（掩体跃进/避火/投掷/炸药）时显式同步 out_yaw，
    // 绝不在 VuCombat 正常连续交火拉枪时反向拖拽准星回滞后的 soldier cur_yaw！
    void SyncOutYaw(int32_t bot_idx, float yaw) noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS && std::isfinite(yaw)) {
            states_[bot_idx].out_yaw        = Wrap2Pi(yaw);
            states_[bot_idx].has_out_angles = true;
        }
    }
    // P1-3: Hook E 射线窗口计数消费（用于 brain_perf.log e_rays 埋点）
    uint64_t ConsumeRayCallsWindow() noexcept {
        const uint64_t v = e_ray_calls_window_;
        e_ray_calls_window_ = 0ULL;
        return v;
    }

private:
    void InitBotRngAndTraits(int32_t bot_idx) noexcept;
    WeaponKind ClassifyWeapon(int32_t bot_idx, int32_t active_slot, int32_t observed_max_clip, const IBf1Runtime& rt) const noexcept;
    float ResolveBaseMrad(WeaponKind kind, const BrainSharedState& shared) const noexcept;

    BotCombatRuntime states_[MAX_BOTS]{};
    BotCombatHandoff handoff_[MAX_BOTS]{};
    uint64_t         e_ray_calls_window_ = 0ULL;
};

} // namespace bf1
