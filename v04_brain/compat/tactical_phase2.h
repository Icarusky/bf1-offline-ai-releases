#pragma once

#include <cstdint>
#include "bf1_abi.h"
#include "bf1_runtime.h"
#include "brain_shared.h"
#include "l1_director.h"
#include "l3_steering.h"
#include "targeting_aggro.h"
#include "terrain_map.h"

namespace bf1 {

enum class HeavyHitAction : uint8_t {
    None  = 0,
    Fight = 1,
    Cover = 2,
    Smoke = 3,
    Evade = 4
};

enum class DynamiteScene : uint8_t {
    None      = 0,
    Corner    = 1, // 拐角炸药
    OverWall  = 2, // 越障/丢窗炸药
    Breach    = 3  // 贴墙破墙炸药
};

enum class DynamitePhase : uint8_t {
    Idle           = 0,
    Switching      = 1,
    AimThrow       = 2,
    FlightRetreat  = 3,
    Detonate       = 4,
    RestorePrimary = 5
};

enum class AssaultGadgetKind : uint8_t {
    None      = 0,
    Dynamite  = 1,
    ATGrenade = 2,
    ATRocket  = 3
};

enum class AssaultGadgetPhase : uint8_t {
    Idle           = 0,
    Switching      = 1,
    DeployStance   = 2, // 仅 ATRocket (掩体半蹲脚架优先 / 平地卧倒)
    AimFire        = 3, // ATRocket / ATGrenade 瞄准开火, 或 Dynamite AimThrow
    PostConfirm    = 4, // 扣弹确认 / 最多连发 2 发判定
    FlightRetreat  = 5, // 仅 Dynamite 脱手撤离
    Detonate       = 6, // 仅 Dynamite 引爆
    RestorePrimary = 7  // 释放脚架+站起+切回 slot 0
};

enum class CustomFlarePhase : uint8_t {
    Idle           = 0,
    Switching      = 1,
    WaitReady      = 2,
    FireHold       = 3,
    RestorePrimary = 4
};

enum class CustomSmokePhase : uint8_t {
    Idle    = 0,
    Aim     = 1,
    Press   = 2,
    Confirm = 3
};

enum class CustomSmokeReason : uint8_t {
    None             = 0,
    HeavyHit         = 1,
    MedicRevive      = 2,
    FrontlinePush    = 3,
    LowHpEscape      = 4,
    LethalBlindGroup = 5, // Wave 2C L1: 拐角/掩体/房间不可见敌群盲炸
    LethalAreaDeny   = 6, // Wave 2C L2: 燃烧弹/毒气弹封路/封据点
    LethalAntiArmor  = 7, // Wave 2C L3: 轻型反坦克雷 (gtype=7) 反甲优先
    LethalStalemate  = 8, // Wave 2C L4: 掩体僵持/残血逃入拐角补雷收割
    MedicHealSmoke   = 9  // 问题 7: 医疗兵交火区低抛封烟后再放医疗包
};

enum class SidearmSwapPhase : uint8_t {
    Idle           = 0,
    Switching      = 1,
    WaitReady      = 2,
    Active         = 3,
    RestorePrimary = 4
};

struct HeavyHitInput {
    int32_t bot_class            = 0;     // 0=Assault, 1=Medic, 2=Support, 3=Recon
    float   dist_m               = 40.0f;
    float   max_eff_range        = 75.0f;
    float   hp                   = 60.0f;
    bool    bipod_supported      = false;
    bool    shooter_visible      = false;
    float   angle_to_shooter_rad = 1.5f;
    bool    has_nearby_cover     = false;
    bool    can_native_smoke     = false; // 仅 30..39.5m && visible && target==shooter && has_smoke
    bool    in_prone_bipod       = false; // 支援兵正处于 ProneBipod（含前 0.5s 脚架展开过渡期）
};

// 纯数学工具：与 vu_combat.cpp / brain_core.cpp 完全一致的航向约定 Wrap2Pi(atan2(-dx, dz))
float CalcHeadingYaw(float dx, float dz) noexcept;
float CalcFlarePitch(float dist2d, float dy) noexcept;
// Wave 2C: 解析抛物线求解器（精确复刻 bf1bot.dll @ 0x1800A3CA0，含 -atan2(vy, vz) 修正）
bool  SolveGrenadeParabolicPitch(float dist2d,
                                 float dy_feet,
                                 float vy,
                                 float vz,
                                 float gravity,
                                 float& out_pitch) noexcept;
HeavyHitAction RollHeavyHitAction(const HeavyHitInput& in, uint32_t seed) noexcept;

class TacticalPhase2 {
public:
    void Reset() noexcept;
    void ResetBot(int32_t bot_idx) noexcept;

    // 2.3 / Wave 2B (bit8): 侦察信号弹定向敌群 + 防室内自焚 / 完全自研 U_FlareGun 状态机
    // 返回 true 表示当前处于信号弹接管期，调用方应直接礼让 return
    bool ProcessFlareOnBotMove(int32_t bot_idx,
                               BotMoveOut* mo,
                               IBf1Runtime& rt,
                               const L1Director& l1,
                               BrainSharedState& shared,
                               uint64_t now_tick,
                               uint8_t door_or_vault_active = 0U,
                               const TargetingAggroSystem* targeting = nullptr) noexcept;

    // 2.4 远距重创事件评估（在主线程 DrainDamageOnMainThread 或离线单测调用）
    HeavyHitAction EvaluateHeavyHit(int32_t victim_idx,
                                    int32_t shooter_idx,
                                    uintptr_t shooter_player,
                                    const Vec3& shooter_pos,
                                    bool has_shooter_pos,
                                    float damage,
                                    float dist_m,
                                    uint64_t now_tick,
                                    IBf1Runtime& rt,
                                    const L1Director& l1,
                                    L3Steering& l3,
                                    TargetingAggroSystem& targeting,
                                    BrainSharedState& shared,
                                    bool bipod_supported,
                                    float max_eff_range,
                                    bool in_prone_bipod = false) noexcept;

    // 2.4 在 Hook B 末段应用非开火间隙的温和横向闪避（严守 IsStoppingThisTick 零破坏 CU）
    void ApplyHeavyHitMove(int32_t bot_idx,
                           BotMoveOut* mo,
                           uint8_t door_or_vault_active,
                           bool is_stopping_this_tick,
                           uint64_t now_tick,
                           bool hold_prone_stance = false) noexcept;

    // 2.1 Phase 2B / Wave 2B (bit7): 突击反装甲/爆破三合一状态机 (ATRocket / ATGrenade / Dynamite 独占 slot 2/5)
    // 返回 true 表示当前帧由突击装备状态机全权接管 BotMoveOut，调用方应直接 return
    bool ProcessDynamiteOnBotMove(int32_t bot_idx,
                                  BotMoveOut* mo,
                                  uint8_t door_or_vault_active,
                                  IBf1Runtime& rt,
                                  const L1Director& l1,
                                  BrainSharedState& shared,
                                  uint64_t now_tick,
                                  const uint8_t* team_threat_heat = nullptr,
                                  int32_t heat_dim = 0,
                                  TargetingAggroSystem* targeting = nullptr) noexcept;

    // Wave 1D + Wave 2B + Wave 2C: 彻底静音原版自动丢烟 / 全 Slot 6 手雷 / 反甲 (+0x78) / 信号弹 (+0x90)
    void MuteNativeSmokesOnTick(IBf1Runtime& rt,
                                const L1Director& l1,
                                const BrainSharedState& shared,
                                uint64_t now_tick) noexcept;
    void MuteNativeArmorAndFlareOnTick(IBf1Runtime& rt,
                                       const L1Director& l1,
                                       const BrainSharedState& shared,
                                       uint64_t now_tick) noexcept;
    // Wave 1D + Wave 2A + Wave 2C (bit4 + bit9): 统一 0x5BABCC60 快投引擎（烟雾 + 全杀伤雷互斥接管）
    bool ProcessCustomSmokeOnBotMove(int32_t bot_idx,
                                     BotMoveOut* mo,
                                     uint8_t door_or_vault_active,
                                     IBf1Runtime& rt,
                                     const L1Director& l1,
                                     TargetingAggroSystem& targeting,
                                     BrainSharedState& shared,
                                     uint64_t now_tick,
                                     const uint8_t* team_threat_heat = nullptr,
                                     int32_t heat_dim = 0,
                                     uint64_t last_damage_tick = 0ULL,
                                     bool has_handoff_threat = false,
                                     const Vec3* handoff_threat_pos = nullptr,
                                     uint64_t last_combat_tick = 0ULL,
                                     uint8_t shot_clear = 1U,
                                     bool hold_bipod_stance = false) noexcept;
    // Wave 2C (bit10): 避雷/避火/避毒气紧急规避状态机（优先级高于 L3 与 Combat 停跑）
    bool ProcessHazardEvadeOnBotMove(int32_t bot_idx,
                                     BotMoveOut* mo,
                                     uint8_t door_or_vault_active,
                                     IBf1Runtime& rt,
                                     const L1Director& l1,
                                     const TargetingAggroSystem& targeting,
                                     BrainSharedState& shared,
                                     uint64_t now_tick) noexcept;
    // 问题 10 (bit13): 正面近距紧急换弹秒切副武器状态机（与炸药/反甲/烟雾/救人/架枪严格互斥）
    // 返回 true 表示当前帧处于切槽/就绪/切回锁定期（禁止开火/换弹/架枪），返回 false 表示 Idle 或 Active（放行 Hook E 副武器开火）
    bool ProcessEmergencySidearmOnBotMove(int32_t bot_idx,
                                          BotMoveOut* mo,
                                          uint8_t visible,
                                          uint8_t door_or_vault_active,
                                          IBf1Runtime& rt,
                                          const L1Director& l1,
                                          const TargetingAggroSystem& targeting,
                                          BrainSharedState& shared,
                                          uint64_t now_tick,
                                          uint64_t last_combat_tick = 0ULL,
                                          bool has_threat_pos = false,
                                          const Vec3* threat_pos = nullptr,
                                          uint8_t shot_clear = 1U,
                                          bool hold_bipod_or_crouch_stance = false) noexcept;
    void ReleaseAllSmokeInputs(IBf1Runtime& rt) noexcept;
    void ReleaseAllGadgetInputs(IBf1Runtime& rt) noexcept;

    bool IsMedicHealSmokeActiveOrPending(int32_t bot_idx, uint64_t now_tick) const noexcept {
        (void)now_tick;
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
               (smoke_[bot_idx].phase != CustomSmokePhase::Idle) &&
               !smoke_[bot_idx].is_lethal &&
               (smoke_[bot_idx].reason == CustomSmokeReason::MedicHealSmoke);
    }
    bool HasMedicHealAfterSmokeWindow(int32_t bot_idx, uint64_t now_tick) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
               (medic_heal_after_smoke_until_[bot_idx] != 0ULL) &&
               (now_tick <= medic_heal_after_smoke_until_[bot_idx]);
    }
    SidearmSwapPhase GetSidearmSwapPhase(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? sidearm_[bot_idx].phase : SidearmSwapPhase::Idle;
    }
    bool IsEmergencySidearmActive(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
               (sidearm_[bot_idx].phase != SidearmSwapPhase::Idle);
    }

    bool IsHeavyHitStrafing(int32_t bot_idx, uint64_t now_tick) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) && (now_tick < heavy_[bot_idx].strafe_until_tick);
    }
    bool IsHeavyFightHolding(int32_t bot_idx, uint64_t now_tick) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) && (now_tick < heavy_[bot_idx].fight_hold_until_tick);
    }
    bool HasOpenFieldProneRequest(int32_t bot_idx, uint64_t now_tick, Vec3* out_threat_pos = nullptr) const noexcept {
        if (bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
        const BotHeavyHitState& hs = heavy_[bot_idx];
        if (now_tick >= hs.prone_req_until_tick) return false;
        if (out_threat_pos != nullptr && hs.has_prone_req_threat) {
            *out_threat_pos = hs.prone_req_threat_pos;
        }
        return hs.has_prone_req_threat;
    }
    void ClearOpenFieldProneRequest(int32_t bot_idx) noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            heavy_[bot_idx].prone_req_until_tick = 0ULL;
            heavy_[bot_idx].has_prone_req_threat = false;
        }
    }
    CustomSmokePhase GetCustomSmokePhase(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? smoke_[bot_idx].phase : CustomSmokePhase::Idle;
    }
    bool IsCustomLethalActive(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
               (smoke_[bot_idx].phase != CustomSmokePhase::Idle) &&
               smoke_[bot_idx].is_lethal;
    }
    CustomSmokeReason GetCustomGrenadeReason(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? smoke_[bot_idx].reason : CustomSmokeReason::None;
    }
    bool IsHazardEvading(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) && evade_[bot_idx].active;
    }

    AssaultGadgetPhase GetAssaultGadgetPhase(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? dyn_[bot_idx].phase : AssaultGadgetPhase::Idle;
    }
    AssaultGadgetKind GetAssaultGadgetKind(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? dyn_[bot_idx].active_kind : AssaultGadgetKind::None;
    }
    CustomFlarePhase GetCustomFlarePhase(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? custom_flare_[bot_idx].phase : CustomFlarePhase::Idle;
    }

    DynamitePhase GetDynamitePhase(int32_t bot_idx) const noexcept {
        if (bot_idx < 0 || bot_idx >= MAX_BOTS) return DynamitePhase::Idle;
        switch (dyn_[bot_idx].phase) {
            case AssaultGadgetPhase::Switching:      return DynamitePhase::Switching;
            case AssaultGadgetPhase::AimFire:        return DynamitePhase::AimThrow;
            case AssaultGadgetPhase::FlightRetreat:  return DynamitePhase::FlightRetreat;
            case AssaultGadgetPhase::Detonate:       return DynamitePhase::Detonate;
            case AssaultGadgetPhase::RestorePrimary: return DynamitePhase::RestorePrimary;
            default:                                 return DynamitePhase::Idle;
        }
    }
    DynamiteScene GetDynamiteScene(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? dyn_[bot_idx].scene : DynamiteScene::None;
    }

    // P1-1: 复用 BrainCore 同帧 DOT 与 NavMeshHeader 缓存，避免 Hook B 重复 SEH 读
    void SyncSharedDotCache(const DotHazard* dots, int32_t cnt, uint64_t now_tick) noexcept {
        const int32_t n = (cnt < 0) ? 0 : ((cnt > static_cast<int32_t>(MAX_DOT_ENTRIES)) ? static_cast<int32_t>(MAX_DOT_ENTRIES) : cnt);
        for (int32_t i = 0; i < n; ++i) {
            dot_cache_[i] = dots[i];
        }
        dot_cache_cnt_   = n;
        dot_cache_tick_  = now_tick;
        dot_cache_valid_ = true;
    }
    void SetFrameNavHeaderCache(const void* nav_ptr, const NavMeshHeader& hdr, uint64_t now_tick) noexcept {
        cached_nav_ptr_   = nav_ptr;
        cached_nav_hdr_   = hdr;
        cached_nav_tick_  = now_tick;
        cached_nav_valid_ = (nav_ptr != nullptr);
    }
    // P1-3: Hook B Phase2 隐藏射线窗口计数（用于 brain_perf.log b_rays 埋点）
    uint64_t ConsumeRayCallsWindow() noexcept {
        const uint64_t v = b_ray_calls_window_;
        b_ray_calls_window_ = 0ULL;
        return v;
    }

private:
    struct BotFlareState {
        uint64_t task_start_tick   = 0ULL;
        uint64_t last_ray_try_tick = 0ULL;
        uint64_t phase2_first_tick = 0ULL;
        float    aim_yaw           = 0.0f;
        float    aim_pitch         = 0.65f;
        bool     target_cached     = false;
        bool     ray_checked       = false;
        bool     indoor_blocked    = false;
        bool     indoor_aborted    = false;
        bool     cd_shortened      = false;
    };

    struct BotHeavyHitState {
        uint64_t window_start_tick      = 0ULL;
        float    window_dmg_acc         = 0.0f;
        uint64_t open_window_start_tick = 0ULL;
        float    open_window_dmg_acc    = 0.0f;
        uint8_t  open_window_hits       = 0U;
        uint64_t cd_until_tick          = 0ULL;
        uint64_t strafe_until_tick      = 0ULL;
        uint64_t fight_hold_until_tick  = 0ULL;
        uint64_t prone_req_until_tick   = 0ULL;
        Vec3     prone_req_threat_pos{};
        bool     has_prone_req_threat   = false;
        int8_t   strafe_sign            = 1;
        HeavyHitAction last_action      = HeavyHitAction::None;
    };

    struct BotAssaultGadgetState {
        AssaultGadgetPhase phase              = AssaultGadgetPhase::Idle;
        AssaultGadgetKind  active_kind        = AssaultGadgetKind::None;
        DynamiteScene      scene              = DynamiteScene::None;
        int32_t            dyn_slot           = -1; // 2 或 5，-1=未携带
        int32_t            atnade_slot        = -1; // 2 或 5，-1=未携带
        int32_t            rocket_slot        = -1; // 2 或 5，-1=未携带
        int32_t            active_slot        = -1;
        uint64_t           last_slot_scan     = 0ULL;
        uint64_t           last_eval_tick     = 0ULL;
        uint64_t           phase_enter_tick   = 0ULL;
        uint64_t           last_pulse_tick    = 0ULL;
        uint64_t           cd_until_tick      = 0ULL;
        uint64_t           pending_cd_ticks   = 240ULL;
        uintptr_t          gadget_csw_ptr     = 0ULL;
        uintptr_t          slot0_csw_ptr      = 0ULL;
        uintptr_t          target_veh_entity  = 0ULL;
        Vec3               target_veh_pos{};
        Vec3               target_veh_vel{};
        float              target_veh_aim_y   = 1.5f;
        uint64_t           last_veh_pos_tick  = 0ULL;
        int32_t            ammo_before        = 0;
        int32_t            shots_fired_burst  = 0;
        uint8_t            blocked_checks     = 0U;
        uint64_t           last_sight_check   = 0ULL;
        bool               sight_clear_cached = true;
        bool               prefer_cover_bipod = false;
        bool               tried_crouch       = false;
        bool               tried_prone        = false;
        bool               pose_modified      = false;
        bool               bipod_held         = false;
        float              aim_yaw            = 0.0f;
        float              aim_pitch          = 0.30f;
        Vec3               est_drop_pos{};
        uint32_t           flight_ticks       = 24U;
        bool               thrown_via_ads          = false;
        bool               run_throw               = false;
        bool               retreat_dir_cached      = false;
        float              retreat_dx              = 0.0f;
        float              retreat_dz              = 0.0f;
        Vec3               retreat_anchor_pos{};
        uint64_t           retreat_anchor_tick     = 0ULL;
        bool               has_stuck_retreat_dir   = false;
        float              stuck_retreat_dx        = 0.0f;
        float              stuck_retreat_dz        = 0.0f;
        bool               has_unexploded_drop     = false;
        Vec3               unexploded_drop_pos{};
        uint64_t           unexploded_expire_tick  = 0ULL;
    };

    struct BotCustomFlareState {
        CustomFlarePhase phase            = CustomFlarePhase::Idle;
        int32_t          flare_slot       = -1; // 2 或 5
        uint64_t         last_slot_scan   = 0ULL;
        uint64_t         last_eval_tick   = 0ULL;
        uint64_t         phase_enter_tick = 0ULL;
        uint64_t         last_pulse_tick  = 0ULL;
        uint64_t         cd_until_tick    = 0ULL;
        uint64_t         pending_cd_ticks = 450ULL;
        uintptr_t        flare_csw_ptr    = 0ULL;
        uintptr_t        slot0_csw_ptr    = 0ULL;
        int32_t          ammo_before      = 0;
        float            aim_yaw          = 0.0f;
        float            aim_pitch        = 0.65f;
        Vec3             est_drop_pos{};
        bool             short_cd         = false;
    };

    static constexpr int32_t MAX_FLARE_ZONES = 16;
    struct ActiveFlareZone {
        Vec3     pos{};
        int32_t  team        = 0;
        uint64_t expire_tick = 0ULL;
    };

    bool HasFriendlyFlareNear(int32_t team, const Vec3& pt, float radius_m, uint64_t now_tick) const noexcept;
    void AddFriendlyFlareZone(int32_t team, const Vec3& pos, uint64_t now_tick) noexcept;
    bool ProcessCustomFlareOnBotMove(int32_t bot_idx,
                                     BotMoveOut* mo,
                                     uint8_t door_or_vault_active,
                                     IBf1Runtime& rt,
                                     const L1Director& l1,
                                     BrainSharedState& shared,
                                     uint64_t now_tick,
                                     const TargetingAggroSystem* targeting = nullptr) noexcept;

    struct BotCustomSmokeState {
        CustomSmokePhase  phase               = CustomSmokePhase::Idle;
        CustomSmokeReason reason              = CustomSmokeReason::None;
        uint64_t          phase_enter_tick    = 0ULL;
        uint64_t          cd_until_tick       = 0ULL;
        uint64_t          lethal_cd_until     = 0ULL;
        uint64_t          last_eval_tick      = 0ULL;
        uint64_t          last_slot_scan      = 0ULL;
        bool              has_smoke_slot      = false;
        bool              is_lethal           = false;
        int32_t           gtype               = -1;
        bool              input_held          = false;
        int32_t           ammo_before         = 0;
        float             aim_yaw             = 0.0f;
        float             aim_pitch           = 0.24f;
        Vec3              drop_pos{};
        // 重创事件联动投烟请求（红队 P0-2: 替代 TriggerNativeSmokeBoost）
        bool              pending_heavy_smoke = false;
        Vec3              pending_heavy_drop{};
        uint64_t          pending_heavy_until = 0ULL;
    };

    struct BotHazardEvadeState {
        bool     active          = false;
        uint64_t enter_tick      = 0ULL;
        uint64_t dir_valid_until = 0ULL;
        uint64_t cd_until_tick   = 0ULL;
        uint64_t anchor_tick     = 0ULL;
        Vec3     anchor_pos{};
        float    esc_dx          = 0.0f;
        float    esc_dz          = 1.0f;
        bool     has_stuck_dir   = false;
        float    stuck_dx        = 0.0f;
        float    stuck_dz        = 0.0f;
    };

    struct BotSidearmSwapState {
        SidearmSwapPhase phase                   = SidearmSwapPhase::Idle;
        uintptr_t        slot0_csw_ptr           = 0ULL;
        uintptr_t        slot1_csw_ptr           = 0ULL;
        uint64_t         phase_enter_tick        = 0ULL;
        uint64_t         active_enter_tick       = 0ULL;
        uint64_t         last_pulse_tick         = 0ULL;
        uint64_t         last_visible_tick       = 0ULL;
        uint64_t         cd_until_tick           = 0ULL;
        uint64_t         last_exit_tick          = 0ULL;
        bool             require_primary_reloaded = false;
    };

    void RefreshDotCacheIfNeeded(const IBf1Runtime& rt, uint64_t now_tick) noexcept;
    bool ResolveNavHeader(const void* nav_ptr, NavMeshHeader& out_hdr, uint64_t now_tick) noexcept;
    uint8_t TrackedRaycast(IBf1Runtime& rt,
                           int32_t bot_idx,
                           const Vec3& from,
                           const Vec3& to,
                           uintptr_t ignore_entity1,
                           uintptr_t ignore_entity2) noexcept {
        ++b_ray_calls_window_;
        return rt.BotRaycastClear(bot_idx, from, to, ignore_entity1, ignore_entity2);
    }

    BotFlareState         flare_[MAX_BOTS]{};
    BotCustomFlareState   custom_flare_[MAX_BOTS]{};
    BotHeavyHitState      heavy_[MAX_BOTS]{};
    BotAssaultGadgetState dyn_[MAX_BOTS]{};
    BotCustomSmokeState   smoke_[MAX_BOTS]{};
    BotHazardEvadeState   evade_[MAX_BOTS]{};
    BotSidearmSwapState   sidearm_[MAX_BOTS]{};
    uint64_t              medic_heal_after_smoke_until_[MAX_BOTS]{};
    ActiveFlareZone       flare_zones_[MAX_FLARE_ZONES]{};
    int32_t               flare_zone_cursor_ = 0;
    uint64_t              last_team_lethal_tick_[3]{0ULL, 0ULL, 0ULL};
    DotHazard             dot_cache_[MAX_DOT_ENTRIES]{};
    int32_t               dot_cache_cnt_      = 0;
    uint64_t              dot_cache_tick_     = 0ULL;
    bool                  dot_cache_valid_    = false;
    const void*           cached_nav_ptr_     = nullptr;
    NavMeshHeader         cached_nav_hdr_{};
    uint64_t              cached_nav_tick_    = 0ULL;
    bool                  cached_nav_valid_   = false;
    uint64_t              b_ray_calls_window_ = 0ULL;
};

} // namespace bf1
