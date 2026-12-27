#pragma once

#include <cstdint>
#include "bf1_abi.h"

namespace bf1 {

struct GoalInfo {
    int32_t id        = -1;
    bool    valid     = false;
    int32_t owner     = 0;     // 0=中立, 1=T1, 2=T2
    float   progress  = 0.0f;  // 0..100.0f
    uint8_t flags     = 0;
    Vec3    pos       = {0.0f, 0.0f, 0.0f};
};

struct BotSnapshot {
    int32_t  bot_idx           = -1;
    bool     valid             = false;
    bool     alive             = false;
    bool     in_vehicle        = false; // +0x1D38 attached VehicleEntity* != 0 (引擎实测真值)
    int32_t  team              = 0;     // 1 or 2
    int32_t  bot_class         = 0;     // 0..3
    uint32_t squad_id          = 0;     // 0=无游戏小队, 1..N=游戏真实小队
    Vec3     pos               = {0.0f, 0.0f, 0.0f};
    float    yaw               = 0.0f;
    uint8_t  visible           = 0;
    uint8_t  combat_state      = 0;     // +0x18: 1=锁定敌方目标
    Vec3     combat_target_pos = {0.0f, 0.0f, 0.0f}; // +0xA0
};

struct SupportTaskView {
    uint32_t kind            = 0U;
    uint32_t phase           = 0U;
    uint64_t task_start_tick = 0ULL;
    uint8_t  ammo_consumed   = 0U;
    Vec3     target_pos      = {0.0f, 0.0f, 0.0f};
};

// Wave 2B: 原生载具真值表只读视图 (0x180B85060 + 0x1800C7DE0)
struct VehicleTarget {
    uintptr_t entity_ptr = 0ULL;
    int32_t   team       = 0;        // 1 or 2
    Vec3      center_pos = {0.0f, 0.0f, 0.0f};
    float     aim_y_off  = 1.5f;     // clamp(0.5*(min_y+max_y), 1.0, 2.5)
    float     hp         = 0.0f;     // > 0 表示存活
    bool      is_air     = false;    // 飞机/飞艇过滤标志
    char      asset_name[64]{};
};

// Wave 2C: GetGrenadeInfo (0x1800A4010) 完整输出视图
struct GrenadeInfo {
    bool      valid   = false;
    uintptr_t csw_ptr = 0ULL;
    float     vx      = 0.0f;
    float     vy      = 3.0f;
    float     vz      = 20.0f;
    float     gravity = 11.5f;
    int32_t   clip    = 0;
    int32_t   reserve = 0;
    int32_t   gtype   = -1; // 0=Frag/Stick, 1=Impact, 2=Mini, 3=Gas, 4=Incendiary, 5=Smoke, 7=LightAT
};

// Wave 2C: 全图 DOT 危险区快照视图 (0x1808B1BB0)
struct DotHazard {
    Vec3     pos{0.0f, 0.0f, 0.0f};
    float    radius             = 0.0f;
    uint32_t suppression        = 0U; // 2=毒气云, 其他=燃烧弹/火海/信号弹火焰
    uint32_t damage             = 0U; // >0 表示持续伤害
    bool     infinite           = false;
    uint8_t  harmless_team_mask = 0U; // bit0=对Team1友军无害, bit1=对Team2友军无害 (主线程每帧写入)
};

// Stage 4A: 行动模式 g_OpsSectorMgr 只读快照视图
struct OpsSectorInfo {
    bool     valid = false;
    int32_t  defender_team = 0;        // 1 或 2
    uint32_t curr_poly_count = 0;
    uint32_t prev_poly_count = 0;
    bool     retreat_active = false;
    uint64_t retreating_def_mask = 0;  // bit i = 1 表示守方 bot i 处于撤退未完成态
    uint32_t native_mode_word = 0;     // *(uint32_t*)(mod_base + RVA_V04_OPS_MODE_WORD), 2=Operations
};

// ============================================================================
// IBf1Runtime: 隔离真实内存访问与离线单元测试 Mock
// ============================================================================
class IBf1Runtime {
public:
    virtual ~IBf1Runtime() = default;

    virtual uint64_t GetNowTick() const noexcept = 0;
    virtual int32_t  GetBotCount() const noexcept = 0;
    virtual int32_t  GetGoalCount() const noexcept = 0;

    virtual bool ReadGoal(int32_t goal_idx, GoalInfo& out, uint64_t& guard_skips) const noexcept = 0;
    virtual uint64_t ReadTeamGoalMask(int32_t team) const noexcept {
        (void)team;
        return 0ULL;
    }
    virtual bool ReadBotSnapshot(int32_t bot_idx, BotSnapshot& out, uint64_t& guard_skips) const noexcept = 0;
    virtual BotNav* GetBotNav(int32_t bot_idx, uint64_t& guard_skips) const noexcept = 0;

    virtual void ClearBotPath(int32_t bot_idx, int32_t flag) noexcept = 0;
    virtual void SetDigitalInput(int32_t bot_idx, uint32_t concept_id, uint8_t val) noexcept = 0;
    virtual void WriteEntryYaw(int32_t bot_idx, float yaw) noexcept = 0;
    virtual void WriteEntryZoomLevel(int32_t bot_idx, int32_t zoom_level) noexcept {
        (void)bot_idx;
        (void)zoom_level;
    }

    // VU-Combat 原生安全读/射线/日志封装 (GO §1.4, §2, §3, §6 P1-5)
    virtual uintptr_t GetBf1ExeBase() const noexcept = 0;
    virtual uintptr_t SafeReadPtr64(uintptr_t addr) const noexcept = 0;
    virtual float     SafeReadF32(uintptr_t addr) const noexcept = 0;
    virtual int32_t   ReadBotClass(int32_t bot_idx) const noexcept = 0;
    virtual int32_t   ReadBotRank(int32_t bot_idx) const noexcept {
        (void)bot_idx;
        return 0;
    }
    virtual void      WriteBotRank(int32_t bot_idx, int32_t rank) noexcept {
        (void)bot_idx;
        (void)rank;
    }
    virtual uint8_t   ReadSniperFlag(int32_t bot_idx) const noexcept = 0;
    virtual bool      ReadWeaponAssetName(int32_t bot_idx, int32_t slot_idx, char* out_buf, size_t out_cap) const noexcept = 0;
    virtual uint32_t  GetBotRaycastBudget(int32_t bot_idx) const noexcept = 0;
    virtual uint8_t   IsRaycastBudgetExhausted() const noexcept = 0;
    virtual uint8_t   BotRaycastClear(int32_t bot_idx,
                                      const Vec3& start,
                                      const Vec3& end,
                                      uintptr_t ignore_self,
                                      uintptr_t target_entity) noexcept = 0;
    virtual void      LogCombatContact(uint32_t bot_idx,
                                       uint32_t target_slot,
                                       float distance,
                                       uint32_t aligned,
                                       uint32_t fire,
                                       float hp,
                                       uint32_t reaction_ready,
                                       uint32_t fresh,
                                       uint32_t ads_ready,
                                       int32_t clip,
                                       uint32_t sight_deferred,
                                       uint32_t shot_clear,
                                       uint32_t origin_known,
                                       uint32_t contact_rounds) noexcept = 0;

    // Phase 1: 原生兵种动作礼让 / 补给冷却钳位 / 步兵姿态 / LMG 脚架接口（均提供安全默认空实现以兼容旧 Mock）
    virtual uintptr_t ReadBotSoldierPtr(int32_t bot_idx) const noexcept {
        (void)bot_idx;
        return 0ULL;
    }
    virtual float     ReadBotHealth(int32_t bot_idx) const noexcept {
        (void)bot_idx;
        return 100.0f;
    }
    virtual bool      IsNativeTacticalActionActive(int32_t bot_idx,
                                                   uint64_t now_tick,
                                                   bool& out_is_armor,
                                                   bool& out_is_approach) const noexcept {
        (void)bot_idx;
        (void)now_tick;
        out_is_armor = false;
        out_is_approach = false;
        return false;
    }
    virtual bool      ClampSupportCooldown(int32_t bot_idx,
                                           uint64_t now_tick,
                                           uint64_t max_cd_ticks) noexcept {
        (void)bot_idx;
        (void)now_tick;
        (void)max_cd_ticks;
        return false;
    }
    virtual int32_t   ReadBotPose(int32_t bot_idx) const noexcept {
        (void)bot_idx;
        return 0;
    }
    virtual bool      RequestBotPose(int32_t bot_idx, int32_t pose) noexcept {
        (void)bot_idx;
        (void)pose;
        return false;
    }
    virtual void      SetBipodInput(int32_t bot_idx, uint8_t enable) noexcept {
        (void)bot_idx;
        (void)enable;
    }
    virtual bool      IsNativeBipodSupported(int32_t bot_idx, uintptr_t weapon_ptr = 0ULL) const noexcept {
        (void)bot_idx;
        (void)weapon_ptr;
        return false;
    }
    virtual bool      IsSoldierSpotted(uintptr_t soldier) const noexcept {
        (void)soldier;
        return false;
    }

    // Phase 2A: 信号弹状态读写与重创烟雾有效窗接口（均带安全默认空实现兼容旧 Mock）
    virtual bool      ReadSupportTaskView(int32_t bot_idx, SupportTaskView& out) const noexcept {
        (void)bot_idx;
        out = SupportTaskView{};
        return false;
    }
    virtual bool      WriteSupportPhase(int32_t bot_idx, uint32_t new_phase) noexcept {
        (void)bot_idx;
        (void)new_phase;
        return false;
    }
    virtual bool      WriteSupportFlareCooldown(int32_t bot_idx, uint64_t new_cd_tick) noexcept {
        (void)bot_idx;
        (void)new_cd_tick;
        return false;
    }
    virtual bool      HasSmokeGrenadeReady(int32_t bot_idx) const noexcept {
        (void)bot_idx;
        return false;
    }
    virtual bool      TriggerNativeSmokeBoost(int32_t bot_idx) noexcept {
        (void)bot_idx;
        return false;
    }
    virtual uintptr_t ReadBotTargetPlayer(int32_t bot_idx) const noexcept {
        (void)bot_idx;
        return 0ULL;
    }

    // Phase 2B: 突击兵炸药动态认槽、实时弹药、原生切槽脉冲与防抢槽互斥接口（全带默认空实现）
    virtual uintptr_t ReadBotActiveWeaponPtr(int32_t bot_idx) const noexcept {
        (void)bot_idx;
        return 0ULL;
    }
    virtual bool      ReadSlotWeaponInfo(int32_t bot_idx,
                                         int32_t slot_idx,
                                         uintptr_t& out_csw_ptr,
                                         int32_t& out_clip,
                                         int32_t& out_reserve) const noexcept {
        (void)bot_idx;
        (void)slot_idx;
        out_csw_ptr = 0ULL;
        out_clip    = 0;
        out_reserve = 0;
        return false;
    }
    virtual bool      PulseWeaponSlot(int32_t bot_idx, int32_t slot_idx) noexcept {
        (void)bot_idx;
        (void)slot_idx;
        return false;
    }
    virtual void      DeferNativeArmorAndSupport(int32_t bot_idx, uint64_t until_tick) noexcept {
        (void)bot_idx;
        (void)until_tick;
    }
    // Wave 1D: 自研烟雾引擎直投按键 (0x5BABCC60) 与原版自动丢烟静音接口
    virtual bool      SetGrenadeThrowInput(int32_t bot_idx, bool pressed) noexcept {
        (void)bot_idx;
        (void)pressed;
        return false;
    }
    virtual void      MuteNativeSmoke(int32_t bot_idx, uint64_t now_tick) noexcept {
        (void)bot_idx;
        (void)now_tick;
    }
    // Wave 2B: 静音原版 ArmorResponse (+0x78) / FlareGun (+0x90)、武器就绪与载具只读真值表（全带安全默认空实现）
    virtual void      MuteNativeArmor(int32_t bot_idx, uint64_t now_tick) noexcept {
        (void)bot_idx;
        (void)now_tick;
    }
    virtual void      MuteNativeFlare(int32_t bot_idx, uint64_t now_tick) noexcept {
        (void)bot_idx;
        (void)now_tick;
    }
    virtual bool      IsWeaponReady(int32_t bot_idx, int32_t slot_idx) const noexcept {
        (void)bot_idx;
        (void)slot_idx;
        return false;
    }
    virtual bool      ReadSlotWeaponBallistics(int32_t bot_idx,
                                               int32_t slot_idx,
                                               float& out_speed,
                                               float& out_gravity) const noexcept {
        (void)bot_idx;
        (void)slot_idx;
        out_speed   = 120.0f;
        out_gravity = 9.81f;
        return false;
    }
    virtual int32_t   ReadVehicleTargets(VehicleTarget* out_buf, int32_t max_count) const noexcept {
        (void)out_buf;
        (void)max_count;
        return 0;
    }
    virtual bool      SupportsCustomVehicleTargets() const noexcept { return true; }
    // Wave 2C: 统一静音全部 Slot 6 原版手雷、完整读取手雷真实弹道信息与全图 DOT 危险区快照（全带安全默认空实现）
    virtual void      MuteNativeGrenade(int32_t bot_idx, uint64_t now_tick) noexcept {
        (void)bot_idx;
        (void)now_tick;
    }
    virtual bool      ReadGrenadeInfo(int32_t bot_idx, GrenadeInfo& out) const noexcept {
        (void)bot_idx;
        out = GrenadeInfo{};
        return false;
    }
    virtual int32_t   ReadDotHazards(DotHazard* out_buf, int32_t max_count) const noexcept {
        (void)out_buf;
        (void)max_count;
        return 0;
    }
    // HC P2-1: 读取原生 DoorTransit.phase (-1=未激活/翻墙, 0=靠位entrance, 1=调RPC开门, 2=开门后穿越)
    // 默认返回 2 保持与历史纯 Mock 单测向后兼容
    virtual int32_t   ReadDoorTransitPhase(int32_t bot_idx) const noexcept {
        (void)bot_idx;
        return 2;
    }
    // HD §3.2: 医疗火线/未入掩体时仅推迟 OFF_SUP_CD_HEAL (+0x78)，零影响救人/弹药
    virtual void      DeferSupportHealCooldown(int32_t bot_idx, uint64_t min_cd_tick) noexcept {
        (void)bot_idx;
        (void)min_cd_tick;
    }
    // 问题 7: 起烟掩护下立即解锁被火线短暂推迟的 OFF_SUP_CD_HEAL (+0x78)，以及读取当前治疗冷却
    virtual void      UnlockSupportHealCooldown(int32_t bot_idx, uint64_t now_tick) noexcept {
        (void)bot_idx;
        (void)now_tick;
    }
    virtual bool      ReadSupportHealCooldown(int32_t bot_idx, uint64_t& out_cd_tick) const noexcept {
        (void)bot_idx;
        out_cd_tick = 0ULL;
        return false;
    }
    // 问题 10: 读取当前激活武器真实槽位索引 [0..7]（未命中返回 -1，默认经 ReadBotActiveWeaponPtr + ReadSlotWeaponInfo 匹配）
    virtual int32_t   ReadActiveWeaponSlotIndex(int32_t bot_idx) const noexcept {
        const uintptr_t active = ReadBotActiveWeaponPtr(bot_idx);
        if (active == 0ULL) {
            return -1;
        }
        for (int32_t s = 0; s < 8; ++s) {
            uintptr_t csw = 0ULL;
            int32_t clip = 0, res = 0;
            if (ReadSlotWeaponInfo(bot_idx, s, csw, clip, res) && csw == active) {
                return s;
            }
        }
        return -1;
    }
    // HC P2-3: 兜底推开前方 2.2m 内无 nav-link 的关闭门（含 2.0m 内配对双开蓝铁门扇）
    virtual bool      TryOpenNearbyUnlinkedClosedDoor(int32_t bot_idx,
                                                      const Vec3& bot_pos,
                                                      float bot_yaw,
                                                      uint64_t now_tick) noexcept {
        (void)bot_idx;
        (void)bot_pos;
        (void)bot_yaw;
        (void)now_tick;
        return false;
    }
    // Stage 4A: 行动模式 g_OpsSectorMgr 运行时读取、区域判定、后方冷却推迟与兵种/载具辅助接口
    virtual bool      ReadOpsSectorInfo(OpsSectorInfo& out) const noexcept {
        out = OpsSectorInfo{};
        return false;
    }
    virtual bool      IsPointInTeamActiveZone(int32_t team_id, const Vec3& pos) const noexcept {
        (void)team_id;
        (void)pos;
        return true;
    }
    virtual bool      IsPointInPrevOpsSector(const Vec3& pos) const noexcept {
        (void)pos;
        return false;
    }
    virtual bool      DeferSupportCooldown(int32_t bot_idx, uint64_t min_cd_tick) noexcept {
        (void)bot_idx;
        (void)min_cd_tick;
        return false;
    }
    virtual int32_t   ReadBotClassSlot(int32_t bot_idx) const noexcept {
        (void)bot_idx;
        return -1;
    }
    virtual bool      IsClientPlayerInVehicle(uintptr_t cp) const noexcept {
        (void)cp;
        return false;
    }
    virtual bool      IsBotInVehicle(int32_t bot_idx) const noexcept {
        (void)bot_idx;
        return false;
    }
    // 默认离线/Mock 兜底：若能读到旗点则用 2D 距离 <= 14.0f 模拟（MockRuntime 可重写精确形状）
    virtual bool      IsPointInGoalCaptureZone(int32_t goal_id, const Vec3& pos) const noexcept {
        uint64_t dummy_skips = 0ULL;
        GoalInfo gi{};
        if (!ReadGoal(goal_id, gi, dummy_skips) || !gi.valid) {
            return false;
        }
        const float dx = pos.x - gi.pos.x;
        const float dz = pos.z - gi.pos.z;
        return (dx * dx + dz * dz) <= (14.0f * 14.0f);
    }
    virtual void      LogDebug(const char* msg) noexcept {
        (void)msg;
    }

    // S5-2: 行动模式纯内部虚拟等级偏移（"暗改"，绝不局内动态改写原生 RVA_V04_BOT_RANK_TABLE，
    // 彻底杜绝 DINPUT8 重建玩家槽位导致的改名跳变、计分板换人、KD 清零与征服跨模式串台污染）
    void SetBotVirtualRankDelta(int32_t bot_idx, int32_t delta) noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            if (delta < -150) delta = -150;
            if (delta > 150)  delta = 150;
            bot_virtual_rank_delta_[bot_idx] = static_cast<int16_t>(delta);
        }
    }
    int32_t GetBotVirtualRankDelta(int32_t bot_idx) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) ? static_cast<int32_t>(bot_virtual_rank_delta_[bot_idx]) : 0;
    }
    void ClearVirtualRankDeltas() noexcept {
        for (int32_t i = 0; i < MAX_BOTS; ++i) {
            bot_virtual_rank_delta_[i] = 0;
        }
    }
    int32_t ApplyBotVirtualRankDelta(int32_t bot_idx, int32_t raw_rank) const noexcept {
        if (raw_rank < BOT_RANK_MIN || raw_rank > BOT_RANK_MAX) {
            return raw_rank;
        }
        const int32_t d = GetBotVirtualRankDelta(bot_idx);
        if (d == 0) {
            return raw_rank;
        }
        int32_t eff = raw_rank + d;
        if (eff < BOT_RANK_MIN) eff = BOT_RANK_MIN;
        if (eff > BOT_RANK_MAX) eff = BOT_RANK_MAX;
        return eff;
    }

private:
    int16_t bot_virtual_rank_delta_[MAX_BOTS]{};
};

// ============================================================================
// LiveBf1Runtime: 生产环境直连 bf1bot.dll 内存（全带 IsValidUserPtr 护栏）
// ============================================================================
class LiveBf1Runtime final : public IBf1Runtime {
public:
    LiveBf1Runtime() noexcept;
    void RefreshBase() noexcept;
    uintptr_t GetBf1BotBase() const noexcept { return base_; }
    static bool IsValidBasePeForTest(uintptr_t base) noexcept;

    uint64_t GetNowTick() const noexcept override;
    int32_t  GetBotCount() const noexcept override;
    int32_t  GetGoalCount() const noexcept override;

    bool ReadGoal(int32_t goal_idx, GoalInfo& out, uint64_t& guard_skips) const noexcept override;
    uint64_t ReadTeamGoalMask(int32_t team) const noexcept override;
    bool ReadBotSnapshot(int32_t bot_idx, BotSnapshot& out, uint64_t& guard_skips) const noexcept override;
    BotNav* GetBotNav(int32_t bot_idx, uint64_t& guard_skips) const noexcept override;

    void ClearBotPath(int32_t bot_idx, int32_t flag) noexcept override;
    void SetDigitalInput(int32_t bot_idx, uint32_t concept_id, uint8_t val) noexcept override;
    void WriteEntryYaw(int32_t bot_idx, float yaw) noexcept override;
    void WriteEntryZoomLevel(int32_t bot_idx, int32_t zoom_level) noexcept override;

    uintptr_t GetBf1ExeBase() const noexcept override;
    uintptr_t SafeReadPtr64(uintptr_t addr) const noexcept override;
    float     SafeReadF32(uintptr_t addr) const noexcept override;
    int32_t   ReadBotClass(int32_t bot_idx) const noexcept override;
    int32_t   ReadBotRank(int32_t bot_idx) const noexcept override;
    void      WriteBotRank(int32_t bot_idx, int32_t rank) noexcept override;
    uint8_t   ReadSniperFlag(int32_t bot_idx) const noexcept override;
    bool      ReadWeaponAssetName(int32_t bot_idx, int32_t slot_idx, char* out_buf, size_t out_cap) const noexcept override;
    uint32_t  GetBotRaycastBudget(int32_t bot_idx) const noexcept override;
    uint8_t   IsRaycastBudgetExhausted() const noexcept override;
    uint8_t   BotRaycastClear(int32_t bot_idx,
                              const Vec3& start,
                              const Vec3& end,
                              uintptr_t ignore_self,
                              uintptr_t target_entity) noexcept override;
    void      LogCombatContact(uint32_t bot_idx,
                               uint32_t target_slot,
                               float distance,
                               uint32_t aligned,
                               uint32_t fire,
                               float hp,
                               uint32_t reaction_ready,
                               uint32_t fresh,
                               uint32_t ads_ready,
                               int32_t clip,
                               uint32_t sight_deferred,
                               uint32_t shot_clear,
                               uint32_t origin_known,
                               uint32_t contact_rounds) noexcept override;

    uintptr_t ReadBotSoldierPtr(int32_t bot_idx) const noexcept override;
    float     ReadBotHealth(int32_t bot_idx) const noexcept override;
    bool      IsNativeTacticalActionActive(int32_t bot_idx,
                                           uint64_t now_tick,
                                           bool& out_is_armor,
                                           bool& out_is_approach) const noexcept override;
    bool      ClampSupportCooldown(int32_t bot_idx,
                                   uint64_t now_tick,
                                   uint64_t max_cd_ticks) noexcept override;
    int32_t   ReadBotPose(int32_t bot_idx) const noexcept override;
    bool      RequestBotPose(int32_t bot_idx, int32_t pose) noexcept override;
    void      SetBipodInput(int32_t bot_idx, uint8_t enable) noexcept override;
    bool      IsNativeBipodSupported(int32_t bot_idx, uintptr_t weapon_ptr = 0ULL) const noexcept override;
    bool      IsSoldierSpotted(uintptr_t soldier) const noexcept override;
    bool      ReadSupportTaskView(int32_t bot_idx, SupportTaskView& out) const noexcept override;
    bool      WriteSupportPhase(int32_t bot_idx, uint32_t new_phase) noexcept override;
    bool      WriteSupportFlareCooldown(int32_t bot_idx, uint64_t new_cd_tick) noexcept override;
    bool      HasSmokeGrenadeReady(int32_t bot_idx) const noexcept override;
    bool      TriggerNativeSmokeBoost(int32_t bot_idx) noexcept override;
    uintptr_t ReadBotTargetPlayer(int32_t bot_idx) const noexcept override;
    uintptr_t ReadBotActiveWeaponPtr(int32_t bot_idx) const noexcept override;
    bool      ReadSlotWeaponInfo(int32_t bot_idx,
                                 int32_t slot_idx,
                                 uintptr_t& out_csw_ptr,
                                 int32_t& out_clip,
                                 int32_t& out_reserve) const noexcept override;
    bool      PulseWeaponSlot(int32_t bot_idx, int32_t slot_idx) noexcept override;
    void      DeferNativeArmorAndSupport(int32_t bot_idx, uint64_t until_tick) noexcept override;
    bool      SetGrenadeThrowInput(int32_t bot_idx, bool pressed) noexcept override;
    void      MuteNativeSmoke(int32_t bot_idx, uint64_t now_tick) noexcept override;
    void      MuteNativeArmor(int32_t bot_idx, uint64_t now_tick) noexcept override;
    void      MuteNativeFlare(int32_t bot_idx, uint64_t now_tick) noexcept override;
    bool      IsWeaponReady(int32_t bot_idx, int32_t slot_idx) const noexcept override;
    bool      ReadSlotWeaponBallistics(int32_t bot_idx,
                                       int32_t slot_idx,
                                       float& out_speed,
                                       float& out_gravity) const noexcept override;
    int32_t   ReadVehicleTargets(VehicleTarget* out_buf, int32_t max_count) const noexcept override;
    bool      SupportsCustomVehicleTargets() const noexcept override;
    void      MuteNativeGrenade(int32_t bot_idx, uint64_t now_tick) noexcept override;
    bool      ReadGrenadeInfo(int32_t bot_idx, GrenadeInfo& out) const noexcept override;
    int32_t   ReadDotHazards(DotHazard* out_buf, int32_t max_count) const noexcept override;
    int32_t   ReadDoorTransitPhase(int32_t bot_idx) const noexcept override;
    void      DeferSupportHealCooldown(int32_t bot_idx, uint64_t min_cd_tick) noexcept override;
    void      UnlockSupportHealCooldown(int32_t bot_idx, uint64_t now_tick) noexcept override;
    bool      ReadSupportHealCooldown(int32_t bot_idx, uint64_t& out_cd_tick) const noexcept override;
    int32_t   ReadActiveWeaponSlotIndex(int32_t bot_idx) const noexcept override;
    bool      TryOpenNearbyUnlinkedClosedDoor(int32_t bot_idx,
                                              const Vec3& bot_pos,
                                              float bot_yaw,
                                              uint64_t now_tick) noexcept override;
    bool      ReadOpsSectorInfo(OpsSectorInfo& out) const noexcept override;
    bool      IsPointInTeamActiveZone(int32_t team_id, const Vec3& pos) const noexcept override;
    bool      IsPointInPrevOpsSector(const Vec3& pos) const noexcept override;
    bool      DeferSupportCooldown(int32_t bot_idx, uint64_t min_cd_tick) noexcept override;
    int32_t   ReadBotClassSlot(int32_t bot_idx) const noexcept override;
    bool      IsClientPlayerInVehicle(uintptr_t cp) const noexcept override;
    bool      IsBotInVehicle(int32_t bot_idx) const noexcept override;
    bool      IsPointInGoalCaptureZone(int32_t goal_id, const Vec3& pos) const noexcept override;
    void      LogDebug(const char* msg) noexcept override;

private:
    uintptr_t base_ = BF1BOT_DEFAULT_BASE;
};

} // namespace bf1
