#pragma once

#include <cstddef>
#include <cstdint>

constexpr uint32_t BRAIN_SHARED_MAGIC   = 0x42524E31U; // 'BRN1'
constexpr uint32_t BRAIN_SHARED_VERSION = 1U;

constexpr uint32_t kPhase1FlagYield        = 0x01U; // bit0: Hook B 原生战术动作礼让 (Support/Armor/Slide)
constexpr uint32_t kPhase1FlagSupportBoost = 0x02U; // bit1: 医疗/支援丢包冷却压缩 (12s -> 7s)
constexpr uint32_t kPhase1FlagCoverCrouch  = 0x04U; // bit2: 低血量受击找掩体+蹲伏避险
constexpr uint32_t kPhase1FlagBipod        = 0x08U; // bit3: 支援兵 LMG 分场景架枪 (掩体半蹲真架枪 + 远距卧倒)
constexpr uint32_t kPhase1FlagRangeExt        = 0x10U; // bit4: 医疗 SLR (100m) / 支援 LMG (115m) 远距分级扩展
constexpr uint32_t kPhase1FlagCapturePressure = 0x20U; // bit5: 行动模式占点/反攻特化 + 征服反压家偷点 + 冲点破僵

constexpr uint32_t kPhase2FlagFlareGuidance     = 0x0001U; // bit0: 2.3 侦察信号弹定向敌群 + 防室内自焚
constexpr uint32_t kPhase2FlagHeavyHitReact     = 0x0002U; // bit1: 2.4 远距重创加权随机反应 (硬刚/进掩体/封烟)
constexpr uint32_t kPhase2FlagDynamite          = 0x0004U; // bit2: 2.1 突击兵战术炸药 (拐角/越障/破墙)
constexpr uint32_t kPhase2FlagAssaultAggro      = 0x0008U; // bit3: 突击兵积极丢烟 + 借烟全速冲锋 + 推进期反半蹲
constexpr uint32_t kPhase2FlagCustomSmoke       = 0x0010U; // bit4: Wave 1D 静音原版烟雾 + 自研 0x5BABCC60 烟雾系统 (突击盲烟/救人封烟/重创必封烟)
constexpr uint32_t kPhase2FlagAssaultVanguard   = 0x0020U; // bit5: Wave 2A 突击尖刀强化 (>18m拉近/<10.5m腰射/<14m横移) + 边跑扔烟 + 15m共享冲锋 + 医疗热图封烟
constexpr uint32_t kPhase2FlagFastTransit       = 0x0040U; // bit6: Wave 2A 无交火全面提速 (解除3s micro_threat/出口总闸补sprint/阴影&门洞冲刺/转身冲刺进掩体)
constexpr uint32_t kPhase2FlagCustomAntiArmor   = 0x0080U; // bit7: Wave 2B 静音原版 ArmorResponse (+0x78) + 统一突击 slot 2/5 反甲/爆破状态机
constexpr uint32_t kPhase2FlagCustomFlare       = 0x0100U; // bit8: Wave 2B 静音原版信号弹 (+0x90) + 完全自研侦察 U_FlareGun 状态机
constexpr uint32_t kPhase2FlagLethalGrenade     = 0x0200U; // bit9: Wave 2C 静音原版全部 Slot 6 + 自研 0x5BABCC60 杀伤雷投掷 (禁罚站/禁挨枪子护栏)
constexpr uint32_t kPhase2FlagHazardEvade       = 0x0400U; // bit10: Wave 2C DOT火海 (0x1808B1BB0) + 未爆雷/人类雷危险区紧急转身冲刺规避
constexpr uint32_t kPhase2FlagDoorwayPeek       = 0x0800U; // bit11: Wave 2A 门洞/探头多点识别 (CandidateEntry+0x28/+0x34修复 + DoorwayPeekScan + 露头点保真)
constexpr uint32_t kPhase2FlagAntiSpinColdStart = 0x1000U; // bit12: Wave 2A 开局/复活防转圈根治 + 点内稳健占点警戒 + 过道防乒乓 + 小凹面8向脱困
constexpr uint32_t kPhase2FlagEmergencySidearm  = 0x2000U; // bit13: 问题10 正面近距紧急换弹秒切副武器 (Slot 1) + 7s防抽搐冷却
constexpr uint32_t kPhase2FlagRankWeaponTier    = 0x4000U; // bit14: 问题9-B Hook N 按等级分武器池 (高段T0/T1强势池 + 中段避弱枪 + 低段全池)
constexpr uint32_t kPhase2FlagDisableIncendiary = 0x8000U; // bit15: 局内热禁用燃烧弹投掷 (默认 0 = 允许燃烧弹，不破坏 0x7FFF 既有行为)
constexpr uint32_t kPhase2FlagOpsDirector       = 0x00010000U; // bit16: S4-1 行动模式攻防宏观导演 (双源真值+防抖+多旗均衡)
constexpr uint32_t kPhase2FlagOpsRearProvost    = 0x00020000U; // bit17: S4-2 行动模式攻方后方督战 + 禁后方刷包
constexpr uint32_t kPhase2FlagOpsDefDepth       = 0x00040000U; // bit18: S4-3 行动模式守方纵深三梯队 + 急回防收缩
constexpr uint32_t kPhase2FlagOpsNativeHooks    = 0x00080000U; // bit19: S4-4 行动模式原生 Hook N (攻方兵种倾斜) / Hook O (撤退走廊放行)
constexpr uint32_t kPhase2FlagSmartSelectSpawn  = 0x00100000U; // bit20: W3 Hook P 真 SelectSpawn (征服反偷家 + 行动多旗 HQ 侧翼分流)

// S6-2 独立纯内存规则掩码 (BrainSharedState::extra_rules_flags @ +0x6A2，与 phase2_flags bit28..31 完全隔离零撞车)
constexpr uint16_t kExtraRuleDisableFlashFlare  = 0x0001U; // bit0: 禁用闪光弹 (Hook M slot 2/5)
constexpr uint16_t kExtraRuleDisableTripwire    = 0x0002U; // bit1: 禁用绊雷 (Hook M slot 2/5)
constexpr uint16_t kExtraRuleDisableMortar      = 0x0004U; // bit2: 禁用迫击炮 (Hook M slot 2/5)
constexpr uint16_t kExtraRulePreferAmmoCrate    = 0x0008U; // bit3: 支援兵优先携带弹药箱 (Hook M slot 2)
constexpr uint16_t kExtraRuleBanAssault         = 0x0010U; // bit4: 禁止 Bot 选择突击兵 (Hook N)
constexpr uint16_t kExtraRuleBanMedic           = 0x0020U; // bit5: 禁止 Bot 选择医疗兵 (Hook N)
constexpr uint16_t kExtraRuleBanSupport         = 0x0040U; // bit6: 禁止 Bot 选择支援兵 (Hook N)
constexpr uint16_t kExtraRuleBanScout           = 0x0080U; // bit7: 禁止 Bot 选择侦察兵 (Hook N)
constexpr uint16_t kExtraRuleDisableSeatPriority = 0x0100U; // bit8: 关闭车内 F1-F8 友方人机让座 (默认 0=开启)

#pragma pack(push, 8)
struct BrainSharedState {
    // ---- 控制头 [+0x00..+0x0F] ----
    uint32_t          magic;                    // +0x00: 0x42524E31 ('BRN1')
    uint32_t          version;                  // +0x04: 1
    volatile uint32_t enable;                   // +0x08: 0=空转安全态, 1=启用大脑
    volatile uint32_t log_enable;               // +0x0C: 0=关日志(0 I/O), 1=开启环形落盘

    // ---- 热调参数区 [+0x10..+0x7F] ----
    uint32_t rebalance_interval_ticks;          // +0x10: 30 (1Hz)
    uint32_t commit_ticks;                      // +0x14: 600 (20s)
    float    lookahead_dist;                    // +0x18: 1.2f
    float    wp_advance_dist;                   // +0x1C: 1.0f
    float    door_advance_dist;                 // +0x20: 0.16f
    float    friend_avoid_radius;               // +0x24: 2.2f
    float    stuck_l1_sec;                      // +0x28: 1.2f
    float    stuck_l2_sec;                      // +0x2C: 2.5f
    float    stuck_l3_sec;                      // +0x30: 5.0f
    float    deadzone_radius;                   // +0x34: 1.5f
    float    deadzone_ttl_sec;                  // +0x38: 25.0f
    uint32_t          defend_cap_squads;        // +0x3C: 1
    volatile int32_t  active_calls;             // +0x40: 当前在导出函数内的活跃调用计数（防 rollback UAF）

    // ---- VU-Combat 热调参数区 [+0x44..+0x7F] (向后兼容复用 reserved_params) ----
    volatile uint32_t combat_enable;                 // +0x44: 0=透明安全态(走原版/7件套), 1=启用 C++ VU-Combat
    uint32_t          combat_raycast_interval_ticks; // +0x48: 4 (枪口防撞墙射线节流帧数)
    float             combat_error_scale;            // +0x4C: 1.0f (全局误差倍率)
    float             combat_sniper_base_mrad;       // +0x50: 2.5f (侦察狙击 25m 1σ)
    float             combat_assault_base_mrad;      // +0x54: 4.2f (突击 SMG 25m 1σ)
    float             combat_medic_base_mrad;        // +0x58: 3.8f (医疗 SLR 25m 1σ)
    float             combat_support_base_mrad;      // +0x5C: 4.8f (支援 LMG 25m 1σ)
    float             combat_shotgun_base_mrad;      // +0x60: 6.0f (霰弹 25m 1σ)
    float             combat_drift_tau;              // +0x64: 0.30f (VU OU 漂移时间常数)
    float             combat_vel_grace_sec;          // +0x68: 0.25f (抗遮挡速度/姿态宽限秒)
    float             combat_settle_sec;             // +0x6C: 0.20f (停跑站稳基准门控秒)
    uint32_t          difficulty_preset;             // +0x70: 0=supernoob, 1=noob, 2=nolimit(默认), 3=hard, 4=hell(全员150级PRO)
    volatile uint32_t targeting_flags;               // +0x74: bit0=smoke, bit1=aggro, bit2=prio, bit3=smoke_boost (默认 0x0F)
    volatile uint32_t phase1_flags;                  // +0x78: Phase 1 灰度开关 (默认 0, 0x3F=全开)
    volatile uint32_t phase2_flags;                  // +0x7C: Phase 2 灰度开关 (默认 0, bit0=信号弹, bit1=重创随机, bit2=炸药)

    // ---- 全量硬件/决策计数器 [+0x80..] ----
    uint64_t frame_ticks;                       // +0x80
    uint64_t l1_solves;                         // +0x88
    uint64_t l1_assigns;                        // +0x90
    uint64_t l1_goal_writes;                    // +0x98
    uint64_t l1_defend_cap_redirects;           // +0xA0
    uint64_t l1_clear_path_calls;               // +0xA8
    uint64_t l2_shadow_hits;                    // +0xB0
    uint64_t l2_deadzone_adds;                  // +0xB8
    uint64_t l2_deadzone_repels;                // +0xC0
    uint64_t l3_move_calls;                     // +0xC8
    uint64_t l3_lookahead_active;               // +0xD0
    uint64_t l3_wp_advances;                    // +0xD8
    uint64_t l3_friend_slides;                  // +0xE0
    uint64_t l3_unstuck_l1;                     // +0xE8
    uint64_t l3_unstuck_l2_jump;                // +0xF0
    uint64_t l3_unstuck_l3_deadzone;            // +0xF8
    uint64_t guard_skips;                       // +0x100

    // ---- VU-Combat 诊断计数器 [+0x108..+0x14F] ----
    uint64_t combat_calls;                      // +0x108
    uint64_t combat_takeovers;                  // +0x110
    uint64_t combat_shots_allowed;              // +0x118
    uint64_t combat_ray_blocked;                // +0x120
    uint64_t combat_ray_budget_skips;           // +0x128
    uint64_t combat_ballistic_reads;            // +0x130
    uint64_t combat_ballistic_fallbacks;        // +0x138
    uint64_t combat_nan_guards;                 // +0x140
    uint64_t combat_contact_logs;               // +0x148

    // ---- 阶段 2A 索敌/仇恨/烟雾诊断计数器 [+0x150..+0x187] ----
    uint64_t smoke_clouds_added;                // +0x150
    uint64_t smoke_shots_blocked;               // +0x158
    uint64_t smoke_reroutes;                    // +0x160
    uint64_t aggro_events_received;             // +0x168
    uint64_t aggro_switches;                    // +0x170
    uint64_t prio_close_switches;               // +0x178
    uint64_t smoke_throws_boosted;              // +0x180

    // ---- 阶段 3 / Phase 1 兵种与战术动作诊断计数器 [+0x188..+0x1AF] ----
    uint64_t native_tactical_yields;            // +0x188
    uint64_t support_cd_clamps;                 // +0x190
    uint64_t cover_crouch_enters;               // +0x198
    uint64_t bipod_cover_activates;             // +0x1A0
    uint64_t bipod_prone_activates;             // +0x1A8

    // ---- 阶段 3 / Phase 2 信号弹定向、重创随机与战术炸药诊断计数器 [+0x1B0..+0x1E7] ----
    uint64_t flare_redirected;                  // +0x1B0
    uint64_t flare_indoor_aborted;              // +0x1B8
    uint64_t heavy_hit_fight;                   // +0x1C0
    uint64_t heavy_hit_cover;                   // +0x1C8
    uint64_t heavy_hit_smoke;                   // +0x1D0
    uint64_t dynamite_throws;                   // +0x1D8
    uint64_t dynamite_detonates;                // +0x1E0

    // ---- 阶段 3 / Wave 2 全面升级诊断计数器 [+0x1E8..+0x21F] ----
    uint64_t at_shots_fired;                    // +0x1E8
    uint64_t custom_flare_fired;                // +0x1F0
    uint64_t lethal_grenades_thrown;            // +0x1F8
    uint64_t hazard_evades;                     // +0x200
    uint64_t peek_detections;                   // +0x208
    uint64_t smoke_push_shared;                 // +0x210
    uint64_t sprint_boosts_applied;             // +0x218

    // ---- Stage 3 (精简架构版): 真实 TPS 保护掩码与无锁坐标槽 [+0x220..+0x64F] ----
    volatile uint64_t tps_protect_mask[2];      // +0x220..+0x22F: 每 bot 1 bit (供 Hook I1/I2/I3 检查)
    uint64_t tps_protect_hits;                  // +0x230: Hook I1/I2/I3 真实保留自定义 TPS 次数
    uint64_t upper_tps_assigns;                 // +0x238: 支援/侦察二楼高台 TPS 分配次数
    uint64_t upper_tps_arrivals;                // +0x240: 支援/侦察实机抵达二楼高台遥测次数
    uint64_t open_rush_suppressed;              // +0x248: 突击在 SEM_OPEN_EXPOSED 抑制远距盲冲次数
    struct TpsProtectedSlot {
        float   x;
        float   y;
        float   z;
        int32_t goal_id;
    };
    TpsProtectedSlot tps_slots[64];             // +0x250..+0x64F: 供 6 槽异步 A* 线程 Hook I3 (0x180172990) 无锁直读自定义 TPS！

    // ---- Stage 4A: 行动模式共享状态与遥测 [+0x650..+0x6AF] ----
    volatile uint32_t ops_mode_active;          // +0x650: 0=非行动, 1=行动模式激活
    volatile uint32_t ops_retreat_active;       // +0x654: 1=撤退期激活 (供 Hook O 跳板快筛)
    int32_t           ops_defender_team;        // +0x658: 1 或 2 (0=未知)
    int32_t           ops_attacker_team;        // +0x65C: 1 或 2 (0=未知)
    uint32_t          ops_prev_poly_count;      // +0x660: g_OpsSectorMgr [+0x820] 失守旧区多边形计数
    uint32_t          ops_sector_epoch;         // +0x664: 换扇区防抖确认代数
    uint32_t          ops_sector_stall_sec;     // +0x668: 攻方当前扇区无突破卡滞秒数
    uint32_t          ops_flags;                // +0x66C: 运行态标志 (bit0=native_mgr_ok, bit1=mask_blackout, bit2=compact_gate)
    uint64_t          ops_active_goal_mask;     // +0x670: 防抖稳定活跃旗掩码
    uint64_t          ops_prev_goal_mask;       // +0x678: 上一扇区旧旗掩码
    float             ops_rear_gate_m;          // +0x680: 生效后方禁补给门控距离 (62..95m)
    uint32_t          ops_escalation_tier;      // +0x684: Hook N 兵种倾斜档位 (0/1/2)
    uint64_t          ops_retreat_allows;       // +0x688: Hook O 撤退放行计数
    uint64_t          ops_class_rewrites;       // +0x690: Hook N 攻方兵种覆写计数
    uint8_t           tier_aim_pct[5];          // +0x698..+0x69C: 五档 Bot 枪法散布倍率 (0=默认100%, 有效 50..180)
    uint8_t           tier_react_pct[5];        // +0x69D..+0x6A1: 五档 Bot 反应延迟倍率 (0=默认100%, 有效 50..180)
    uint16_t          extra_rules_flags;        // +0x6A2..+0x6A3: S6-2 独立配备/兵种规则掩码 (kExtraRule*)
    uint8_t           global_bot_count;         // +0x6A4: 全局目标 Bot 数量 (0=不干预走原生, 1..128=全模式自动补满)
    uint8_t           smoke_density_pct;        // +0x6A5: 烟雾密度倍率 (0=默认100%, 1..200=百分比倍率, 255=0%禁烟; 保留全图动态自适应)
    uint8_t           reserved_s45_pad[2];      // +0x6A6..+0x6A7: 2B 预留填充
    uint64_t          reserved_s5_vehicle;      // +0x6A8..+0x6AF: 8B 预留给 Stage 5 载具
    // ---- Stage 4A2 (Wave 1a): Hook O 只读诊断 + 行动攻防水平滑块 ABI [+0x6B0..+0x6BF] ----
    uint32_t          hook_o_enter_count;       // +0x6B0: Hook O 总进入回调次数
    uint32_t          hook_o_ret_miss_count;    // +0x6B4: Hook O 未命中 4 点 ret_rva 白名单次数
    uint32_t          hook_o_last_miss_rva;     // +0x6B8: Hook O 最近一次未命中 ret_rva
    uint8_t           ops_atk_strength;         // +0x6BC: 行动攻方强度 (0=默认100, 有效范围 50..150)
    uint8_t           ops_def_strength;         // +0x6BD: 行动守方强度 (0=默认100, 有效范围 50..150)
    uint16_t          reserved_s4a2_pad;        // +0x6BE: 2B 尾部对齐填充
};
#pragma pack(pop)

inline int32_t NormalizeOpsStrength(uint8_t raw) noexcept {
    if (raw == 0U) return 100;
    if (raw < 50U) return 50;
    if (raw > 150U) return 150;
    return static_cast<int32_t>(raw);
}

static_assert(offsetof(BrainSharedState, magic)                         == 0x00, "magic offset");
static_assert(offsetof(BrainSharedState, version)                       == 0x04, "version offset");
static_assert(offsetof(BrainSharedState, enable)                        == 0x08, "enable offset");
static_assert(offsetof(BrainSharedState, log_enable)                    == 0x0C, "log_enable offset");
static_assert(offsetof(BrainSharedState, rebalance_interval_ticks)      == 0x10, "rebalance_interval_ticks offset");
static_assert(offsetof(BrainSharedState, commit_ticks)                  == 0x14, "commit_ticks offset");
static_assert(offsetof(BrainSharedState, lookahead_dist)                == 0x18, "lookahead_dist offset");
static_assert(offsetof(BrainSharedState, wp_advance_dist)               == 0x1C, "wp_advance_dist offset");
static_assert(offsetof(BrainSharedState, door_advance_dist)             == 0x20, "door_advance_dist offset");
static_assert(offsetof(BrainSharedState, friend_avoid_radius)           == 0x24, "friend_avoid_radius offset");
static_assert(offsetof(BrainSharedState, stuck_l1_sec)                  == 0x28, "stuck_l1_sec offset");
static_assert(offsetof(BrainSharedState, stuck_l2_sec)                  == 0x2C, "stuck_l2_sec offset");
static_assert(offsetof(BrainSharedState, stuck_l3_sec)                  == 0x30, "stuck_l3_sec offset");
static_assert(offsetof(BrainSharedState, deadzone_radius)               == 0x34, "deadzone_radius offset");
static_assert(offsetof(BrainSharedState, deadzone_ttl_sec)              == 0x38, "deadzone_ttl_sec offset");
static_assert(offsetof(BrainSharedState, defend_cap_squads)             == 0x3C, "defend_cap_squads offset");
static_assert(offsetof(BrainSharedState, active_calls)                  == 0x40, "active_calls offset");
static_assert(offsetof(BrainSharedState, combat_enable)                 == 0x44, "combat_enable offset");
static_assert(offsetof(BrainSharedState, combat_raycast_interval_ticks) == 0x48, "combat_raycast_interval_ticks offset");
static_assert(offsetof(BrainSharedState, combat_error_scale)            == 0x4C, "combat_error_scale offset");
static_assert(offsetof(BrainSharedState, combat_sniper_base_mrad)       == 0x50, "combat_sniper_base_mrad offset");
static_assert(offsetof(BrainSharedState, combat_assault_base_mrad)      == 0x54, "combat_assault_base_mrad offset");
static_assert(offsetof(BrainSharedState, combat_medic_base_mrad)        == 0x58, "combat_medic_base_mrad offset");
static_assert(offsetof(BrainSharedState, combat_support_base_mrad)      == 0x5C, "combat_support_base_mrad offset");
static_assert(offsetof(BrainSharedState, combat_shotgun_base_mrad)      == 0x60, "combat_shotgun_base_mrad offset");
static_assert(offsetof(BrainSharedState, combat_drift_tau)              == 0x64, "combat_drift_tau offset");
static_assert(offsetof(BrainSharedState, combat_vel_grace_sec)          == 0x68, "combat_vel_grace_sec offset");
static_assert(offsetof(BrainSharedState, combat_settle_sec)             == 0x6C, "combat_settle_sec offset");
static_assert(offsetof(BrainSharedState, difficulty_preset)             == 0x70, "difficulty_preset offset");
static_assert(offsetof(BrainSharedState, targeting_flags)               == 0x74, "targeting_flags offset");
static_assert(offsetof(BrainSharedState, phase1_flags)                  == 0x78, "phase1_flags offset");
static_assert(offsetof(BrainSharedState, phase2_flags)                  == 0x7C, "phase2_flags offset");
static_assert(offsetof(BrainSharedState, frame_ticks)                   == 0x80, "frame_ticks offset");
static_assert(offsetof(BrainSharedState, guard_skips)                   == 0x100, "guard_skips offset");
static_assert(offsetof(BrainSharedState, combat_calls)                  == 0x108, "combat_calls offset");
static_assert(offsetof(BrainSharedState, combat_takeovers)              == 0x110, "combat_takeovers offset");
static_assert(offsetof(BrainSharedState, combat_shots_allowed)          == 0x118, "combat_shots_allowed offset");
static_assert(offsetof(BrainSharedState, combat_ray_blocked)            == 0x120, "combat_ray_blocked offset");
static_assert(offsetof(BrainSharedState, combat_ray_budget_skips)       == 0x128, "combat_ray_budget_skips offset");
static_assert(offsetof(BrainSharedState, combat_ballistic_reads)        == 0x130, "combat_ballistic_reads offset");
static_assert(offsetof(BrainSharedState, combat_ballistic_fallbacks)    == 0x138, "combat_ballistic_fallbacks offset");
static_assert(offsetof(BrainSharedState, combat_nan_guards)             == 0x140, "combat_nan_guards offset");
static_assert(offsetof(BrainSharedState, combat_contact_logs)           == 0x148, "combat_contact_logs offset");
static_assert(offsetof(BrainSharedState, native_tactical_yields)        == 0x188, "native_tactical_yields offset");
static_assert(offsetof(BrainSharedState, bipod_prone_activates)         == 0x1A8, "bipod_prone_activates offset");
static_assert(offsetof(BrainSharedState, flare_redirected)              == 0x1B0, "flare_redirected offset");
static_assert(offsetof(BrainSharedState, dynamite_detonates)            == 0x1E0, "dynamite_detonates offset");
static_assert(offsetof(BrainSharedState, tps_protect_mask)              == 0x220, "tps_protect_mask offset");
static_assert(offsetof(BrainSharedState, tps_protect_hits)              == 0x230, "tps_protect_hits offset");
static_assert(offsetof(BrainSharedState, upper_tps_assigns)             == 0x238, "upper_tps_assigns offset");
static_assert(offsetof(BrainSharedState, upper_tps_arrivals)            == 0x240, "upper_tps_arrivals offset");
static_assert(offsetof(BrainSharedState, open_rush_suppressed)          == 0x248, "open_rush_suppressed offset");
static_assert(offsetof(BrainSharedState, tps_slots)                     == 0x250, "tps_slots offset");
static_assert(offsetof(BrainSharedState, ops_mode_active)               == 0x650, "ops_mode_active offset");
static_assert(offsetof(BrainSharedState, ops_retreat_active)            == 0x654, "ops_retreat_active offset");
static_assert(offsetof(BrainSharedState, tier_aim_pct)                  == 0x698, "tier_aim_pct offset");
static_assert(offsetof(BrainSharedState, tier_react_pct)                == 0x69D, "tier_react_pct offset");
static_assert(offsetof(BrainSharedState, extra_rules_flags)             == 0x6A2, "extra_rules_flags offset");
static_assert(offsetof(BrainSharedState, global_bot_count)              == 0x6A4, "global_bot_count offset");
static_assert(offsetof(BrainSharedState, smoke_density_pct)             == 0x6A5, "smoke_density_pct offset");
static_assert(offsetof(BrainSharedState, reserved_s5_vehicle)           == 0x6A8, "reserved_s5_vehicle offset");
static_assert(offsetof(BrainSharedState, hook_o_enter_count)            == 0x6B0, "hook_o_enter_count offset");
static_assert(offsetof(BrainSharedState, hook_o_ret_miss_count)         == 0x6B4, "hook_o_ret_miss_count offset");
static_assert(offsetof(BrainSharedState, hook_o_last_miss_rva)          == 0x6B8, "hook_o_last_miss_rva offset");
static_assert(offsetof(BrainSharedState, ops_atk_strength)              == 0x6BC, "ops_atk_strength offset");
static_assert(offsetof(BrainSharedState, ops_def_strength)              == 0x6BD, "ops_def_strength offset");
static_assert(sizeof(BrainSharedState)                                  == 0x6C0, "BrainSharedState size");
static_assert(offsetof(BrainSharedState, at_shots_fired)                == 0x1E8, "at_shots_fired offset");
static_assert(offsetof(BrainSharedState, custom_flare_fired)            == 0x1F0, "custom_flare_fired offset");
static_assert(offsetof(BrainSharedState, lethal_grenades_thrown)        == 0x1F8, "lethal_grenades_thrown offset");
static_assert(offsetof(BrainSharedState, hazard_evades)                 == 0x200, "hazard_evades offset");
static_assert(offsetof(BrainSharedState, peek_detections)               == 0x208, "peek_detections offset");
static_assert(offsetof(BrainSharedState, smoke_push_shared)             == 0x210, "smoke_push_shared offset");
static_assert(offsetof(BrainSharedState, sprint_boosts_applied)         == 0x218, "sprint_boosts_applied offset");

inline void InitBrainSharedStateDefaults(BrainSharedState& s) noexcept {
    s.magic                         = BRAIN_SHARED_MAGIC;
    s.version                       = BRAIN_SHARED_VERSION;
    s.enable                        = 0U;
    s.log_enable                    = 0U;
    s.rebalance_interval_ticks      = 30U;
    s.commit_ticks                  = 360U; // M3 P2: 从 20s 收紧至 12s，加速前线转点响应
    s.lookahead_dist                = 1.2f;
    s.wp_advance_dist               = 1.0f;
    s.door_advance_dist             = 0.16f;
    s.friend_avoid_radius           = 2.8f;
    s.stuck_l1_sec                  = 1.2f;
    s.stuck_l2_sec                  = 2.5f;
    s.stuck_l3_sec                  = 5.0f;
    s.deadzone_radius               = 1.5f;
    s.deadzone_ttl_sec              = 25.0f;
    s.defend_cap_squads             = 1U;
    s.active_calls                  = 0;
    s.combat_enable                 = 0U;
    s.combat_raycast_interval_ticks = 4U;
    s.combat_error_scale            = 1.0f;
    s.combat_sniper_base_mrad       = 4.2f;
    s.combat_assault_base_mrad      = 4.6f;
    s.combat_medic_base_mrad        = 4.0f;
    s.combat_support_base_mrad      = 4.1f;
    s.combat_shotgun_base_mrad      = 5.8f;
    s.combat_drift_tau              = 0.28f;
    s.combat_vel_grace_sec          = 0.25f;
    s.combat_settle_sec             = 0.20f;
    s.difficulty_preset             = 2U; // 2 = nolimit (pro 适中，目标 30-35% 真人高手分布)
    s.targeting_flags               = 0x0FU; // bit0=smoke, bit1=aggro, bit2=prio, bit3=smoke_boost
    s.phase1_flags                  = 0U;    // 默认 0，由 brain_loader.py 逐 bit 灰度放开验真
    s.phase2_flags                  = 0U;    // 默认 0，由 brain_loader.py 灰度放开 Phase 2A/2B
    s.frame_ticks                = 0ULL;
    s.l1_solves                  = 0ULL;
    s.l1_assigns                 = 0ULL;
    s.l1_goal_writes             = 0ULL;
    s.l1_defend_cap_redirects    = 0ULL;
    s.l1_clear_path_calls        = 0ULL;
    s.l2_shadow_hits             = 0ULL;
    s.l2_deadzone_adds           = 0ULL;
    s.l2_deadzone_repels         = 0ULL;
    s.l3_move_calls              = 0ULL;
    s.l3_lookahead_active        = 0ULL;
    s.l3_wp_advances             = 0ULL;
    s.l3_friend_slides           = 0ULL;
    s.l3_unstuck_l1              = 0ULL;
    s.l3_unstuck_l2_jump         = 0ULL;
    s.l3_unstuck_l3_deadzone     = 0ULL;
    s.guard_skips                = 0ULL;
    s.combat_calls               = 0ULL;
    s.combat_takeovers           = 0ULL;
    s.combat_shots_allowed       = 0ULL;
    s.combat_ray_blocked         = 0ULL;
    s.combat_ray_budget_skips    = 0ULL;
    s.combat_ballistic_reads     = 0ULL;
    s.combat_ballistic_fallbacks = 0ULL;
    s.combat_nan_guards          = 0ULL;
    s.combat_contact_logs        = 0ULL;
    s.smoke_clouds_added         = 0ULL;
    s.smoke_shots_blocked        = 0ULL;
    s.smoke_reroutes             = 0ULL;
    s.aggro_events_received      = 0ULL;
    s.aggro_switches             = 0ULL;
    s.prio_close_switches        = 0ULL;
    s.smoke_throws_boosted       = 0ULL;
    s.native_tactical_yields     = 0ULL;
    s.support_cd_clamps          = 0ULL;
    s.cover_crouch_enters        = 0ULL;
    s.bipod_cover_activates      = 0ULL;
    s.bipod_prone_activates      = 0ULL;
    s.flare_redirected           = 0ULL;
    s.flare_indoor_aborted       = 0ULL;
    s.heavy_hit_fight            = 0ULL;
    s.heavy_hit_cover            = 0ULL;
    s.heavy_hit_smoke            = 0ULL;
    s.dynamite_throws            = 0ULL;
    s.dynamite_detonates         = 0ULL;
    s.at_shots_fired             = 0ULL;
    s.custom_flare_fired         = 0ULL;
    s.lethal_grenades_thrown     = 0ULL;
    s.hazard_evades              = 0ULL;
    s.peek_detections            = 0ULL;
    s.smoke_push_shared          = 0ULL;
    s.sprint_boosts_applied      = 0ULL;
    s.tps_protect_mask[0]        = 0ULL;
    s.tps_protect_mask[1]        = 0ULL;
    s.tps_protect_hits           = 0ULL;
    s.upper_tps_assigns          = 0ULL;
    s.upper_tps_arrivals         = 0ULL;
    s.open_rush_suppressed       = 0ULL;
    for (int i = 0; i < 64; ++i) {
        s.tps_slots[i] = BrainSharedState::TpsProtectedSlot{0.0f, 0.0f, 0.0f, -1};
    }
    s.ops_mode_active            = 0U;
    s.ops_retreat_active         = 0U;
    s.ops_defender_team          = 0;
    s.ops_attacker_team          = 0;
    s.ops_prev_poly_count        = 0U;
    s.ops_sector_epoch           = 0U;
    s.ops_sector_stall_sec       = 0U;
    s.ops_flags                  = 0U;
    s.ops_active_goal_mask       = 0ULL;
    s.ops_prev_goal_mask         = 0ULL;
    s.ops_rear_gate_m            = 0.0f;
    s.ops_escalation_tier        = 0U;
    s.ops_retreat_allows         = 0ULL;
    s.ops_class_rewrites         = 0ULL;
    for (int i = 0; i < 5; ++i) {
        s.tier_aim_pct[i]   = 0U;
        s.tier_react_pct[i] = 0U;
    }
    s.extra_rules_flags = 0U;
    s.global_bot_count  = 0U;
    s.smoke_density_pct = 0U;
    for (int i = 0; i < 2; ++i) {
        s.reserved_s45_pad[i] = 0U;
    }
    s.reserved_s5_vehicle        = 0ULL;
    s.hook_o_enter_count         = 0U;
    s.hook_o_ret_miss_count      = 0U;
    s.hook_o_last_miss_rva       = 0U;
    s.ops_atk_strength           = 0U;
    s.ops_def_strength           = 0U;
    s.reserved_s4a2_pad          = 0U;
}

// Wave 3 (Hook P): 独立只读遥测结构 (严禁改动 sizeof(BrainSharedState) == 0x6C0)
// 前 0x80B 与既有 V04OpsStats ('4OPS') 100% 字节对齐，末尾追加 6 个 uint64_t 复活选点计数器
#pragma pack(push, 8)
struct V04OpsTelemetryStats {
    uint32_t magic;                      // +0x00: 0x344F5053U ('4OPS')
    uint32_t version;                    // +0x04: 2 (v1=0x80B, v2=0xB0B 向后兼容扩展)
    uint64_t ops_sample_ticks;           // +0x08
    uint64_t atk_alive_bot_frames;       // +0x10
    uint64_t atk_rear_idle_bot_frames;   // +0x18
    uint64_t ab_flag_bot_frames[3];      // +0x20..+0x37
    uint64_t def_alive_bot_frames;       // +0x38
    uint64_t def_pole_lt5m_bot_frames;   // +0x40
    uint64_t def_crowd_pairs_lt5m_sum;   // +0x48
    uint32_t def_tier_assigned[3];       // +0x50..+0x5B
    uint32_t sector_debounce_triggers;   // +0x5C
    uint64_t hook_o_retreat_allows;      // +0x60
    uint32_t hook_n_class_spawns[4];     // +0x68..+0x77
    uint32_t provost_supply_suppressed;  // +0x78
    uint32_t urgent_collapse_triggers;   // +0x7C
    // ---- Wave 3 (Hook P) 只读复活选点遥测 [+0x80..+0xAF] ----
    uint64_t spawn_select_calls;         // +0x80: Hook P 总触发次数
    uint64_t spawn_hq_overrides;         // +0x88: 主动分流至 HqBase 次数
    uint64_t spawn_flag_overrides;       // +0x90: 改选更优己方 CaptureFlag 子出口次数
    uint64_t spawn_conq_anti_backcap_hits; // +0x98: 征服近家门户旗反偷家触发次数
    uint64_t spawn_ops_hq_flank_hits;    // +0xA0: 行动模式几何近路/火力受压分流 HQ 次数
    uint64_t spawn_invalid_guard_rejects;// +0xA8: 0x1801570c0 门控或看门狗熔断拦截回退计数
};
#pragma pack(pop)

static_assert(offsetof(V04OpsTelemetryStats, urgent_collapse_triggers)     == 0x7C, "V04OpsTelemetryStats base layout");
static_assert(offsetof(V04OpsTelemetryStats, spawn_select_calls)           == 0x80, "spawn_select_calls offset");
static_assert(offsetof(V04OpsTelemetryStats, spawn_hq_overrides)           == 0x88, "spawn_hq_overrides offset");
static_assert(offsetof(V04OpsTelemetryStats, spawn_flag_overrides)         == 0x90, "spawn_flag_overrides offset");
static_assert(offsetof(V04OpsTelemetryStats, spawn_conq_anti_backcap_hits) == 0x98, "spawn_conq_anti_backcap_hits offset");
static_assert(offsetof(V04OpsTelemetryStats, spawn_ops_hq_flank_hits)      == 0xA0, "spawn_ops_hq_flank_hits offset");
static_assert(offsetof(V04OpsTelemetryStats, spawn_invalid_guard_rejects)  == 0xA8, "spawn_invalid_guard_rejects offset");
static_assert(sizeof(V04OpsTelemetryStats)                                 == 0xB0, "V04OpsTelemetryStats size must be 0xB0");

namespace bf1 {
struct CombatContext;
struct Vec3;
}

#if defined(BRAIN_BUILD_DLL)
#define BRAIN_API extern "C" __declspec(dllexport)
#else
#define BRAIN_API extern "C"
#endif

BRAIN_API void    Brain_OnFrameTick(void);
BRAIN_API void    Brain_OnBotMove(int32_t bot_idx, void* move_out_ptr, uint8_t visible, uint8_t door_or_vault_active);
BRAIN_API int32_t Brain_OnGoalSelect(int32_t bot_idx, void* bot_nav_ptr);
BRAIN_API void*   Brain_GetSharedState(void);
BRAIN_API const V04OpsTelemetryStats* Brain_GetOpsTelemetry(void);
BRAIN_API int32_t Brain_OnCombat(bf1::CombatContext* ctx);
BRAIN_API float   Brain_OnEdgeCost(const void* navmesh_ptr, const void* path_state_ptr, int32_t neighbor_node_idx, float step_len, int32_t parent_node_idx);
BRAIN_API uintptr_t Brain_OnSelectSpawn(uintptr_t client_player, uint32_t bot_idx, int32_t team_id, uintptr_t native_sp);
BRAIN_API void    Brain_OnNativeDamage(int32_t shooter_idx, int32_t victim_idx, uintptr_t victim_soldier, float damage);
BRAIN_API void    Brain_OnRefineTarget(int32_t bot_idx, uintptr_t combat_state_ptr, const bf1::Vec3* my_pos, int32_t my_team);
BRAIN_API int32_t Brain_OnSelectLoadout(int32_t bot_idx, int32_t slot, int32_t bot_class, const uintptr_t* candidates, int32_t count);
BRAIN_API double  Brain_OnPathBudget(double orig_budget, uint64_t bot_ts, uintptr_t bf1bot_base);
BRAIN_API int32_t Brain_OnSelectClass(int32_t bot_idx, int32_t team_id, int32_t orig_class, uintptr_t client_player);
BRAIN_API uint8_t Brain_OnRetreatZoneAllow(uint32_t bot_idx, const bf1::Vec3* pos, uintptr_t ret_rva);
BRAIN_API int32_t Brain_FormatBotName(char* out_buf, uint32_t out_cap, uint32_t bot_idx_1based);
