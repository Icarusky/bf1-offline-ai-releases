#pragma once

#include "bf1_abi.h"
#include "bf1_runtime.h"

#include <atomic>
#include <cstdint>

namespace bf1 {

// ============================================================================
// Wave 3 (Hook P): 复活候选与全图存活单位视图 (W3-SELECTSPAWN-RE-DESIGN.md §4.3 / §4.4)
// ============================================================================
enum class SpawnKind : uint8_t {
    Invalid     = 0,
    HqBase      = 1, // 阵营大本营刷点 (parent_cp == 0 或 *(cp_data + 0x139) == 0, 经 0x18012ee20 校验)
    CaptureFlag = 2, // 已占领可争夺旗点刷点 (*(cp_data + 0x139) != 0, cp+0x180 == team, 匹配 GoalArray[goal_id])
};

struct SpawnCandidateV04 {
    uintptr_t sp_ptr        = 0ULL;              // AlternativeSpawnEntity* (vtable == bf1_exe + 0x2B537A8)
    uintptr_t parent_cp     = 0ULL;              // CapturePointEntity* (0x18012eb30 返回)
    Vec3      pos{};                             // 单出口真实精确世界坐标 (0x18012f430 返回, 严禁用 0x18012ed30 坍缩!)
    SpawnKind kind          = SpawnKind::Invalid;
    int32_t   goal_id       = -1;                // CaptureFlag 对应 GoalArray 下标; HqBase 为 -1
    bool      is_hq_base    = false;             // kind == SpawnKind::HqBase
    bool      is_owned_flag = false;             // kind == SpawnKind::CaptureFlag
    int32_t   enemy_35m     = 0;                 // 35m 内存活敌军数 (含人类玩家 P1, 来自 CandidateArray)
    int32_t   enemy_65m     = 0;                 // 65m 内存活敌军数
    int32_t   hazard_hit    = 0;                 // 落入燃烧/毒气 DotSnapshot (0x07929220) 危险区计数
    int32_t   recent_15s    = 0;                 // 最近 15s (450 ticks) 同指针或 18m 内同出口被选次数
    float     eval_cost     = 1e9f;              // 综合等效行军秒数代价 C(s | target_goal_id)
};

using SpawnCandidateInfo = SpawnCandidateV04;

// 全图存活单位快照 (来自 CandidateArray @ 0x078F96E0, 含人类玩家 P1 与全部 AI Bot)
struct AliveCandidateUnit {
    uintptr_t player   = 0ULL; // +0x00 ClientPlayer*
    uintptr_t soldier  = 0ULL; // +0x08 ClientSoldierEntity*
    Vec3      pos{};           // +0x10..+0x1B
    int32_t   team     = 0;    // +0x1C (1 or 2)
    int32_t   squad_id = 0;    // 1..32 真实引擎小队号 (0=无小队)
    uint8_t   alive    = 0U;   // +0x20 (!= 0 存活)
};

using AliveUnitSnap = AliveCandidateUnit;

// Smoke Batch 3: 世界/非步兵烟幕区域只读快照 (支持稳定 entity_key 去重或 0ULL 空间量化去重)
struct WorldSmokeEntitySnap {
    uintptr_t entity_key = 0ULL; // 非零实体唯一键 (如无稳定实体指针则置 0ULL 由同步器做空间量化去重)
    Vec3      pos{};             // 烟幕中心世界坐标
    float     radius_m   = 6.5f; // [经验参数: 默认 6.5m 烟幕核心半径; 迫击炮/载具烟在 5.0~8.5m 浮动]
};

// ============================================================================
// Wave 3 (Hook P): v0.4 复活选点运行时只读扩展接口 (安全默认空实现, 不破坏旧 MockRuntime)
// ============================================================================
class ISpawnRuntimeExt {
public:
    virtual ~ISpawnRuntimeExt() = default;

    virtual int32_t EnumerateTeamSpawnCandidates(int32_t team_id,
                                                 int32_t game_mode,
                                                 uint64_t active_goal_mask,
                                                 SpawnCandidateV04* out_arr,
                                                 int32_t max_out,
                                                 uint64_t& guard_skips) const noexcept {
        (void)team_id;
        (void)game_mode;
        (void)active_goal_mask;
        (void)out_arr;
        (void)max_out;
        (void)guard_skips;
        return 0;
    }

    virtual bool IsSpawnPointReachableAndUnblocked(uintptr_t sp_ptr, int32_t team_id) const noexcept {
        (void)sp_ptr;
        (void)team_id;
        return false;
    }

    virtual int32_t ReadAliveCandidateUnits(AliveCandidateUnit* out_arr, int32_t max_out) const noexcept {
        (void)out_arr;
        (void)max_out;
        return 0;
    }

    virtual int32_t ReadPlayerSquadId(uintptr_t client_player, int32_t bot_idx = -1) const noexcept {
        (void)client_player;
        return (bot_idx >= 0) ? (33 + (bot_idx / 4)) : 0;
    }

    virtual uint32_t ReadBotSpawnEpoch(uint32_t bot_idx) const noexcept {
        (void)bot_idx;
        return 0U;
    }

    virtual bool IsOpsSectorTransitioning() const noexcept {
        return false;
    }

    virtual int32_t ReadGameMode() const noexcept {
        return 0;
    }

    virtual uintptr_t ReadCurrentWorldPtr() const noexcept {
        return 0ULL;
    }

    virtual uint32_t ReadGeneration() const noexcept {
        return 0U;
    }

    virtual int32_t ReadWorldSmokeEntities(WorldSmokeEntitySnap* out_arr, int32_t max_out) const noexcept {
        (void)out_arr;
        (void)max_out;
        return 0;
    }
};

// 无状态 SEH 实机读取原语 (在 v04_runtime.cpp 中实现, 供 LiveBf1Runtime / V04SpawnRuntime / BrainCore 复用)
bool      V04ReadSpawnExactWorldPos(uintptr_t dinput8_base, uintptr_t sp_ptr, Vec3& out_pos) noexcept;
int32_t   V04EnumerateTeamSpawnCandidates(uintptr_t dinput8_base,
                                          int32_t team_id,
                                          int32_t game_mode,
                                          uint64_t active_goal_mask,
                                          SpawnCandidateV04* out_arr,
                                          int32_t max_out,
                                          uint64_t& guard_skips) noexcept;
bool      V04IsSpawnPointReachableAndUnblocked(uintptr_t dinput8_base,
                                               uintptr_t sp_ptr,
                                               int32_t team_id) noexcept;
int32_t   V04ReadAliveCandidateUnits(uintptr_t dinput8_base,
                                     AliveCandidateUnit* out_arr,
                                     int32_t max_out) noexcept;
int32_t   V04ReadPlayerSquadId(uintptr_t dinput8_base,
                               uintptr_t client_player,
                               int32_t bot_idx = -1) noexcept;
uint32_t  V04ReadBotSpawnEpoch(uintptr_t dinput8_base, uint32_t bot_idx) noexcept;
bool      V04IsOpsSectorTransitioning(uintptr_t dinput8_base) noexcept;
int32_t   V04ReadGameMode(uintptr_t dinput8_base) noexcept;
uintptr_t V04ReadCurrentWorldPtr(uintptr_t dinput8_base) noexcept;
uint32_t  V04ReadGeneration(uintptr_t dinput8_base) noexcept;
uint8_t   V04ReadTransitionFlag(uintptr_t dinput8_base) noexcept;
int32_t   V04ReadWorldSmokeEntities(uintptr_t dinput8_base,
                                    WorldSmokeEntitySnap* out_arr,
                                    int32_t max_out) noexcept;

// 绑定 dinput8_base 的轻量实机适配器 (实现 ISpawnRuntimeExt)
class V04SpawnRuntime final : public ISpawnRuntimeExt {
public:
    explicit V04SpawnRuntime(uintptr_t dinput8_base = 0ULL) noexcept : base_(dinput8_base) {}
    void SetBase(uintptr_t dinput8_base) noexcept { base_ = dinput8_base; }

    int32_t   EnumerateTeamSpawnCandidates(int32_t team_id,
                                           int32_t game_mode,
                                           uint64_t active_goal_mask,
                                           SpawnCandidateV04* out_arr,
                                           int32_t max_out,
                                           uint64_t& guard_skips) const noexcept override;
    bool      IsSpawnPointReachableAndUnblocked(uintptr_t sp_ptr, int32_t team_id) const noexcept override;
    int32_t   ReadAliveCandidateUnits(AliveCandidateUnit* out_arr, int32_t max_out) const noexcept override;
    int32_t   ReadPlayerSquadId(uintptr_t client_player, int32_t bot_idx = -1) const noexcept override;
    uint32_t  ReadBotSpawnEpoch(uint32_t bot_idx) const noexcept override;
    bool      IsOpsSectorTransitioning() const noexcept override;
    int32_t   ReadGameMode() const noexcept override;
    uintptr_t ReadCurrentWorldPtr() const noexcept override;
    uint32_t  ReadGeneration() const noexcept override;
    int32_t   ReadWorldSmokeEntities(WorldSmokeEntitySnap* out_arr, int32_t max_out) const noexcept override;

private:
    uintptr_t base_ = 0ULL;
};

} // namespace bf1

namespace v04_brain {

class V04LiveRuntime final : public bf1::IBf1Runtime, public bf1::ISpawnRuntimeExt {
public:
    explicit V04LiveRuntime(uintptr_t dinput8_base = 0ULL) noexcept;
    void SetBase(uintptr_t dinput8_base) noexcept;
    void SetCallContext(int32_t bot_idx, uintptr_t bot_soldier) noexcept;

    // IBf1Runtime 纯虚接口全量实现
    uint64_t  GetNowTick() const noexcept override;
    int32_t   GetBotCount() const noexcept override;
    int32_t   GetGoalCount() const noexcept override;
    bool      ReadGoal(int32_t goal_idx, bf1::GoalInfo& out, uint64_t& guard_skips) const noexcept override;
    bool      ReadBotSnapshot(int32_t bot_idx, bf1::BotSnapshot& out, uint64_t& guard_skips) const noexcept override;
    bf1::BotNav* GetBotNav(int32_t bot_idx, uint64_t& guard_skips) const noexcept override;
    void      ClearBotPath(int32_t bot_idx, int32_t flag) noexcept override;
    void      SetDigitalInput(int32_t bot_idx, uint32_t concept_id, uint8_t val) noexcept override;
    void      WriteEntryYaw(int32_t bot_idx, float yaw) noexcept override;

    uintptr_t GetBf1BotBase() const noexcept { return base_; }
    uintptr_t GetBf1ExeBase() const noexcept override;
    uintptr_t SafeReadPtr64(uintptr_t addr) const noexcept override;
    float     SafeReadF32(uintptr_t addr) const noexcept override;
    int32_t   ReadBotClass(int32_t bot_idx) const noexcept override;
    int32_t   ReadBotRank(int32_t bot_idx) const noexcept override;
    uint8_t   ReadSniperFlag(int32_t bot_idx) const noexcept override;
    bool      ReadWeaponAssetName(int32_t bot_idx, int32_t slot_idx, char* out_buf, size_t out_cap) const noexcept override;
    uint32_t  GetBotRaycastBudget(int32_t bot_idx) const noexcept override;
    uint8_t   IsRaycastBudgetExhausted() const noexcept override;
    uint8_t   BotRaycastClear(int32_t bot_idx,
                              const bf1::Vec3& start,
                              const bf1::Vec3& end,
                              uintptr_t ignore_self,
                              uintptr_t target_entity) noexcept override;
    void      LogCombatContact(uint32_t, uint32_t, float, uint32_t, uint32_t, float,
                               uint32_t, uint32_t, uint32_t, int32_t, uint32_t,
                               uint32_t, uint32_t, uint32_t) noexcept override {}

    // Wave 1 扩展虚接口（全部真读取链，无空桩）
    uintptr_t ReadBotSoldierPtr(int32_t bot_idx) const noexcept override;
    float     ReadBotHealth(int32_t bot_idx) const noexcept override;
    void      SetBipodInput(int32_t bot_idx, uint8_t enable) noexcept override;
    bool      IsNativeBipodSupported(int32_t bot_idx, uintptr_t weapon_ptr = 0ULL) const noexcept override;
    bool      IsSoldierSpotted(uintptr_t soldier) const noexcept override;
    uintptr_t ReadBotActiveWeaponPtr(int32_t bot_idx) const noexcept override;
    int32_t   ReadDoorTransitPhase(int32_t bot_idx) const noexcept override;

    // Wave 3 (Hook P) 复活选点运行时接口
    int32_t   EnumerateTeamSpawnCandidates(int32_t team_id,
                                           int32_t game_mode,
                                           uint64_t active_goal_mask,
                                           bf1::SpawnCandidateV04* out_arr,
                                           int32_t max_out,
                                           uint64_t& guard_skips) const noexcept override {
        return bf1::V04EnumerateTeamSpawnCandidates(base_, team_id, game_mode, active_goal_mask, out_arr, max_out, guard_skips);
    }
    bool      IsSpawnPointReachableAndUnblocked(uintptr_t sp_ptr, int32_t team_id) const noexcept override {
        return bf1::V04IsSpawnPointReachableAndUnblocked(base_, sp_ptr, team_id);
    }
    int32_t   ReadAliveCandidateUnits(bf1::AliveCandidateUnit* out_arr, int32_t max_out) const noexcept override {
        return bf1::V04ReadAliveCandidateUnits(base_, out_arr, max_out);
    }
    int32_t   ReadPlayerSquadId(uintptr_t client_player, int32_t bot_idx = -1) const noexcept override {
        return bf1::V04ReadPlayerSquadId(base_, client_player, bot_idx);
    }
    uint32_t  ReadBotSpawnEpoch(uint32_t bot_idx) const noexcept override {
        return bf1::V04ReadBotSpawnEpoch(base_, bot_idx);
    }
    bool      IsOpsSectorTransitioning() const noexcept override {
        return bf1::V04IsOpsSectorTransitioning(base_);
    }
    int32_t   ReadGameMode() const noexcept override {
        return bf1::V04ReadGameMode(base_);
    }
    uintptr_t ReadCurrentWorldPtr() const noexcept override {
        return bf1::V04ReadCurrentWorldPtr(base_);
    }
    uint32_t  ReadGeneration() const noexcept override {
        return bf1::V04ReadGeneration(base_);
    }
    int32_t   ReadWorldSmokeEntities(bf1::WorldSmokeEntitySnap* out_arr, int32_t max_out) const noexcept override {
        return bf1::V04ReadWorldSmokeEntities(base_, out_arr, max_out);
    }

    // 辅助只读工具
    uint32_t  GetGeneration() const noexcept;
    int32_t   SafeReadI32(uintptr_t addr) const noexcept;
    uint8_t   SafeReadU8(uintptr_t addr) const noexcept;
    int32_t   ResolveBotIndexBySoldier(uintptr_t soldier_ptr) const noexcept;
    int32_t   ReadBotSlotIndex(int32_t bot_idx) const noexcept;

    uint64_t  ConsumeSehCount() noexcept {
        return seh_count_.exchange(0ULL, std::memory_order_relaxed);
    }

private:
    uintptr_t base_ = 0ULL;
    int32_t   ctx_bot_idx_ = -1;
    uintptr_t ctx_bot_soldier_ = 0ULL;
    mutable std::atomic<uint64_t> seh_count_{0ULL};
};

} // namespace v04_brain
