#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include "bf1_abi.h"
#include "bf1_runtime.h"
#include "brain_shared.h"

namespace bf1 {

constexpr uint32_t kTargetingFlagSmoke      = 1U << 0; // 烟雾双层拦截（索敌绕烟 + 开火遮挡）
constexpr uint32_t kTargetingFlagAggro      = 1U << 1; // 受击仇恨表与侧背即时反打
constexpr uint32_t kTargetingFlagPrio       = 1U << 2; // 16m 中近距威胁抢占
constexpr uint32_t kTargetingFlagSmokeBoost = 1U << 3; // 突击/医疗积极封烟加速

constexpr int32_t kMaxSmokeClouds      = 48;
constexpr int32_t kMaxHazardZones      = 32;
constexpr int32_t kMaxAggroSlots       = 4;
constexpr int32_t kMaxRefineCandidates = 255;
constexpr uint32_t kDamageRingSize     = 128U; // 2 的幂

enum class HazardKind : uint8_t {
    None       = 0,
    Frag       = 1, // 破片/木柄手雷 (gtype=0)
    Impact     = 2, // 冲击雷 (gtype=1)
    Mini       = 3, // 迷你雷 (gtype=2)
    Gas        = 4, // 毒气弹 (gtype=3)
    Incendiary = 5, // 燃烧弹 (gtype=4)
    AT         = 6, // 反坦克雷 (gtype=7 / slot 2/5 ATGrenade)
    Dynamite   = 7  // 突击炸药
};

struct ActiveHazardZone {
    Vec3       pos{0.0f, 0.0f, 0.0f};
    float      radius        = 6.0f;
    int32_t    team          = 0;     // 1/2 = 投掷者阵营, 0 = 未知(全员规避)
    int32_t    owner_bot_idx = -1;    // >=0 = Bot 索引, -1 = 人类/未知
    uint64_t   start_tick    = 0ULL;  // 登记 tick (用于拟人 6t 反应延迟)
    uint64_t   expire_tick   = 0ULL;  // 到期 tick
    HazardKind kind          = HazardKind::None;
};

// 三态光学烟幕可见性（按三维穿烟等效弦长 L_eff 分级，[经验参数: 基于 U_SmokeGrenade R_0=6.5m 归一化]）
//   Clear:      L_eff < 1.5m       (0.23 R_0, 晴朗视线或刺刀贴脸圈)
//   Silhouette: 1.5m <= L_eff < 3.5m (0.23~0.54 R_0, 烟边薄雾或烟内近身灰黑剪影)
//   Occluded:   L_eff >= 3.5m      (0.54 R_0, 浓烟白盲硬遮断; 边界失效场景: 强风图粒子视觉中心可有 1~1.5m 风偏)
enum class SmokeVis : uint8_t {
    Clear      = 0,
    Silhouette = 1,
    Occluded   = 2
};

constexpr float    kSmokeSoftChordM      = 1.5f;  // [经验参数: 0.23 R_0; 极端伽马/HDR 下可在 1.2~1.8m 浮动]
constexpr float    kSmokeHardChordM      = 3.5f;  // [经验参数: 0.54 R_0; 极端伽马/HDR 下可在 2.8~4.2m 浮动]
constexpr float    kSmokeHandRadiusM     = 6.5f;  // [经验参数: 1.00 R_0, U_SmokeGrenade 浓烟核心半径]
constexpr float    kSmokeLauncherRadiusM = 5.2f;  // [经验参数: 0.80 R_0, _RGL_Smoke 枪榴弹浓烟核心半径]
constexpr uint16_t kSmokeExpandTicks     = 39U;   // [经验参数: 1.30s @ 30Hz 起烟翻滚膨胀时长]
constexpr uint16_t kSmokeFadeTicks       = 105U;  // [经验参数: 3.50s @ 30Hz 末期透明度消散时长]

struct SmokeCloud {
    Vec3     pos{0.0f, 0.0f, 0.0f};
    uint64_t start_tick   = 0ULL;
    uint64_t expire_tick  = 0ULL;
    float    radius_sq    = 90.25f; // R_max^2
    float    y_tol        = 3.5f;   // 向上烟冠包络 H_max
    float    y_down       = 3.5f;   // 向下弹坑/战壕包络
    uint16_t expand_ticks = 0U;     // >0 时启用 0..expand_ticks 起烟膨胀曲线
    uint16_t fade_ticks   = kSmokeFadeTicks; // 末期消散窗口
    uint8_t  source       = 0U;     // 0=Bot/Test, 1=HumanHand, 2=HumanLauncher, 3=WorldEntity
};

struct alignas(8) V04SmokeCloudMirror {
    float    x;
    float    y;
    float    z;
    float    radius_m;
    uint64_t start_tick;
    uint64_t expire_tick;
};
static_assert(sizeof(V04SmokeCloudMirror) == 32, "V04SmokeCloudMirror size must be 32");

struct alignas(8) V04SmokeDiagStats {
    uint32_t magic;                    // +0x00: 0x4B4D5334U ('4SMK')
    uint32_t version;                  // +0x04: 1U
    uint64_t human_smoke_clouds_added; // +0x08: 人类手雷烟 + 枪榴弹烟登记计数
    uint64_t bot_smoke_clouds_added;   // +0x10: Bot 投烟登记计数
    uint64_t world_entity_smoke_added; // +0x18: 世界烟幕实体同步计数 (Batch 3)
    uint64_t hook_l_smoke_vis_clears;  // +0x20: Hook L 无替代目标时强清 OFF_CS_VISIBLE=0 次数
    uint64_t wall_bleed_rejects;       // +0x28: 室内隔墙烟溢漏双盲射线剔除次数
    Vec3     last_human_smoke_drop;    // +0x30..+0x3B: 最近一次人类投烟落点
    int32_t  last_human_smoke_slot;    // +0x3C: 最近一次人类投烟槽位 (2..7, 初始 -1)
    uint32_t active_cloud_count;       // +0x40: 最近一次轮询活跃烟云数
    uint32_t reserved_pad;             // +0x44
    V04SmokeCloudMirror clouds[kMaxSmokeClouds]; // +0x48..+0x647: 48 槽只读镜像
};
static_assert(sizeof(V04SmokeDiagStats) == 0x648, "V04SmokeDiagStats size must be 0x648");

#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
#define V04_SMOKE_DIAG_EXPORT __declspec(dllexport)
#else
#define V04_SMOKE_DIAG_EXPORT
#endif

extern "C" V04_SMOKE_DIAG_EXPORT V04SmokeDiagStats g_v04_smoke_diag;
void ResetV04SmokeDiagStats() noexcept;

struct AggroEntry {
    int32_t   attacker_idx    = -1;
    uintptr_t attacker_player = 0ULL;
    float     score           = 0.0f;
    float     max_single_dmg  = 0.0f;
    uint64_t  last_hit_tick   = 0ULL;
};

struct DamageRingSlot {
    std::atomic<uint32_t> ready{0U};
    int32_t   shooter_idx    = -1;
    int32_t   victim_idx     = -1;
    uintptr_t victim_soldier = 0ULL;
    float     damage         = 0.0f;
    uint64_t  tick           = 0ULL;
};

struct DrainedDamageEvent {
    int32_t   victim_idx      = -1;
    int32_t   shooter_idx     = -1;
    uintptr_t shooter_player  = 0ULL;
    Vec3      shooter_pos{0.0f, 0.0f, 0.0f};
    bool      has_shooter_pos = false;
    float     damage          = 0.0f;
    float     dist_m          = 0.0f;
    uint64_t  tick            = 0ULL;
};

struct LiveCandidate {
    uintptr_t player    = 0ULL;
    uintptr_t soldier   = 0ULL;
    Vec3      pos{0.0f, 0.0f, 0.0f};
    int32_t   team      = 0;
    Vec3      fwd{0.0f, 0.0f, 0.0f}; // 敌方枪口朝向单位向量（用于判断是否正瞄准我）
    uint8_t   has_fwd    = 0U;
    uint8_t   is_sniper  = 0U;
    uint8_t   is_spotted = 0U; // 专项2: ServerSpottingTargetComponent 实时红点标记态
    uint8_t   on_foot    = 1U; // Wave 2A (bit11): CandidateEntry +0x20 on_foot_flag (1=步兵, 0=载具内)
};

struct PeekScanResult {
    bool    found     = false;
    int32_t cand_idx  = -1;
    Vec3    aim_pt{};
    int32_t rays_used = 0;
};

enum class RefineAction : uint8_t {
    None            = 0,
    AggroSwitch     = 1,
    ClosePrio       = 2,
    SmokeReroute    = 3,
    HighThreatPrio  = 4, // 周围安全时：反狙/优先打正在瞄准我的高危目标 & 狙击手 80..200m 超视距索敌
    FlagDefensePrio = 5, // HD §5.2: 争议/己方旗点 <=32m 时优先清点圈内 <=18m 可见敌军
};

struct ActiveFlagContext {
    bool valid = false;
    Vec3 pos{0.0f, 0.0f, 0.0f};
    bool contested_or_friendly = false;
};

struct RefineDecision {
    RefineAction action         = RefineAction::None;
    int32_t      chosen_cand_idx = -1;
};

// 纯几何函数：线段 a->b 是否与水平半径 sqrt(r_sq)、高 ±y_tol 的烟雾圆柱相交
bool SegmentIntersectsSmokeCylinder(
    const Vec3& a, const Vec3& b,
    const Vec3& center, float radius_sq, float y_tol) noexcept;

// Wave 2C + Smoke Batch 1: 投掷物分类、资产路径防虚表校验、人类弹道落点与 CandidateArray 定位纯函数（可直接单元测试）
HazardKind GTypeToHazardKind(int32_t gtype) noexcept;
float      HazardDefaultRadius(HazardKind kind) noexcept;
bool       IsSniperWeaponName(const char* name) noexcept;
bool       IsShotgunWeaponName(const char* name) noexcept;
bool       ClassifyGrenadeAssetName(const char* name, bool& out_is_smoke, HazardKind& out_kind) noexcept;
bool       SafeReadPrintableAssetPath(const IBf1Runtime& rt,
                                      uintptr_t bf1_base,
                                      uintptr_t ptr,
                                      char* out,
                                      size_t cap) noexcept;
bool       ResolveHumanWeaponAssetName(const IBf1Runtime& rt,
                                       uintptr_t bf1_base,
                                       uintptr_t csw,
                                       uintptr_t cw,
                                       uintptr_t wfd,
                                       uintptr_t ped,
                                       char* out,
                                       size_t cap) noexcept;
Vec3       ComputeHumanBallisticSmokeDrop(IBf1Runtime* rt,
                                          const Vec3& hpos,
                                          float yaw_5ec,
                                          float pitch_5f0,
                                          bool has_ori,
                                          const Vec3& init_spd,
                                          float gravity,
                                          bool is_launcher,
                                          uintptr_t ignore_soldier = 0ULL) noexcept;
int32_t    FindHumanCandidateIndex(const LiveCandidate* cands,
                                   int32_t cand_count,
                                   const uintptr_t* bot_players,
                                   int32_t bot_count) noexcept;

class TargetingAggroSystem {
public:
    void Reset() noexcept;

    // 换局清空
    void SyncGeneration(uint32_t gen) noexcept;

    // ---- 烟雾与危险区管理 (Wave 2C: 32 槽 ActiveHazardZone 表，换局自动清空) ----
    static constexpr float kDefaultSmokeRadius   = 5.8f;
    static constexpr float kDefaultSmokeRadiusSq = 33.64f;
    static constexpr float kDefaultSmokeYTol     = 3.5f;

    void SetSmokeCloudProfile(float radius_m, float y_tol_m) noexcept;
    float GetSmokeRadius() const noexcept { return std::sqrt(smoke_radius_sq_); }
    float GetSmokeYTol() const noexcept { return smoke_y_tol_; }

    void AddSmokeCloud(const Vec3& pos, uint64_t now_tick, uint32_t delay_ticks = 36U, uint32_t duration_ticks = 540U) noexcept;
    void AddSmokeCloudEx(const Vec3& pos,
                         uint64_t now_tick,
                         uint32_t delay_ticks,
                         uint32_t duration_ticks,
                         float radius_m,
                         float y_up_m,
                         float y_down_m,
                         uint16_t expand_ticks,
                         uint16_t fade_ticks,
                         uint8_t source = 0U) noexcept;
    int32_t ActiveSmokeCount(uint64_t now_tick) const noexcept;
    float ComputeSmokeOcclusion(const Vec3& eye_pos,
                                const Vec3& target_pos,
                                uint64_t now_tick,
                                IBf1Runtime* rt = nullptr,
                                int32_t bot_idx = -1,
                                uintptr_t ignore_self = 0ULL,
                                uintptr_t ignore_target = 0ULL) const noexcept;
    SmokeVis ComputeSmokeVisibility(const Vec3& eye_pos,
                                    const Vec3& target_pos,
                                    uint64_t now_tick,
                                    IBf1Runtime* rt = nullptr,
                                    int32_t bot_idx = -1,
                                    uintptr_t ignore_self = 0ULL,
                                    uintptr_t ignore_target = 0ULL) const noexcept;
    bool IsPointInsideActiveSmoke(const Vec3& eye_pos, uint64_t now_tick) const noexcept;
    bool IsLineOccludedBySmoke(const Vec3& eye, const Vec3& target, uint64_t now_tick) const noexcept;
    bool HasSmokeNearPoint(const Vec3& pt, float radius, uint64_t now_tick) const noexcept;
    bool HasActiveSmokeNearPoint(const Vec3& pt, float radius, uint64_t now_tick) const noexcept;

    void AddHazardZone(const Vec3& pos,
                       float radius,
                       int32_t team,
                       int32_t owner_bot_idx,
                       HazardKind kind,
                       uint64_t now_tick,
                       uint32_t duration_ticks = 90U) noexcept;
    void ClearHazardZones() noexcept;
    int32_t ActiveHazardCount(uint64_t now_tick) const noexcept;
    int32_t CopyActiveHazards(ActiveHazardZone* out_buf, int32_t max_count, uint64_t now_tick) const noexcept;
    bool HasFriendlyHazardNear(int32_t team, const Vec3& pt, float radius, uint64_t now_tick) const noexcept;
    // 判定 DotSnapshot 中的火/毒气是否属于我方队友投掷的无害友军 DOT（严格遵循 BF1 无友伤但自伤规则；地图固定火 infinite 恒有害）
    bool IsDotFriendlyHarmless(int32_t self_team,
                               int32_t self_bot_idx,
                               const Vec3& dot_pos,
                               bool is_gas,
                               bool infinite_flag,
                               uint64_t now_tick) const noexcept;

    // 人类 CandidateArray 定位 + 狙击手缓存 + 人类 Slot 6 烟雾/杀伤雷扣弹登记（可离线单测）
    void UpdateHumanTrackingFromCandidates(const LiveCandidate* cands,
                                           int32_t cand_count,
                                           const uintptr_t* bot_players,
                                           int32_t bot_count,
                                           const char* active_weapon_name) noexcept;
    void ProcessHumanGrenadeDrop(const Vec3& hpos,
                                 const Vec3& hfwd,
                                 bool has_fwd,
                                 int32_t hteam,
                                 const char* weapon_name,
                                 uint64_t now_tick,
                                 BrainSharedState* shared) noexcept;
    void ProcessHumanSlotAmmoDrop(IBf1Runtime* rt,
                                  const Vec3& hpos,
                                  float yaw_5ec,
                                  float pitch_5f0,
                                  bool has_ori,
                                  int32_t slot_idx,
                                  int32_t hteam,
                                  const char* weapon_name,
                                  const Vec3& init_spd,
                                  float gravity,
                                  uintptr_t ignore_soldier,
                                  uint64_t now_tick,
                                  BrainSharedState* shared) noexcept;
    bool IsHumanCachedSniper() const noexcept { return cached_human_is_sniper_; }

    // 每帧采集 Bot 扔烟、人类扔烟，并加速突击/支援积极封烟 + 提升突击/支援烟雾弹持有比例
    void PollSmokeAndBoostThrows(
        const LiveBf1Runtime& rt,
        BrainSharedState* shared,
        uint64_t now_tick) noexcept;

    // ---- 跨线程无锁受击事件投递（供 Hook K 伤害回调调用）----
    void PushDamageLockFree(
        int32_t shooter_idx,
        int32_t victim_idx,
        uintptr_t victim_soldier,
        float damage,
        uint64_t now_tick) noexcept;

    // 主线程消费无锁队列并衰减旧仇恨（可选输出已解析的伤害事件供 Phase 2A 重创反应消费）
    void DrainDamageOnMainThread(
        const LiveBf1Runtime& rt,
        BrainSharedState* shared,
        uint64_t now_tick,
        DrainedDamageEvent* out_events = nullptr,
        int32_t max_out_events = 0,
        int32_t* out_event_count = nullptr) noexcept;

    // 单元测试直接注入仇恨（跳过实机内存读）
    void RecordAggroDirect(
        int32_t victim_idx,
        int32_t attacker_idx,
        uintptr_t attacker_player,
        float damage,
        float dist_m,
        uint64_t now_tick) noexcept;

    // 查询满足反打门槛的最高仇恨攻击者（按 Bot 等级与当前正面威胁分层防呆）
    bool QueryTopAggroAttacker(
        int32_t victim_idx,
        uint64_t now_tick,
        int32_t bot_rank,
        bool engaged_close_front,
        uintptr_t& out_attacker_player,
        int32_t& out_attacker_idx) const noexcept;

    // ---- 目标选择后置精修（纯逻辑，可直接单元测试）----
    RefineDecision EvaluateRefinePolicy(
        int32_t bot_idx,
        uint32_t flags,
        const Vec3& my_pos,
        float my_yaw,
        int32_t my_team,
        int32_t bot_rank,
        uintptr_t cur_target_player,
        const Vec3& cur_target_pos,
        bool has_cur_target,
        const LiveCandidate* cands,
        int32_t cand_count,
        uint64_t now_tick,
        bool bot_is_sniper = false,
        float max_class_range = 75.0f,
        bool allow_spotted_smoke = false,
        const ActiveFlagContext* active_flag = nullptr) const noexcept;

    // Wave 2A (bit11) + HG 窗口豁口补链: 门洞/窗口多点主动扫描（Top-3 候选 + P2 / 眼高 p2y-0.18m / ±0.20m 窄窗 / ±0.36m 侧身，
    // 单次硬顶 <=4 射线，预算门槛 >=2，|dy|<=12m，0.60s 短粘性）
    PeekScanResult RunDoorwayPeekScan(
        int32_t bot_idx,
        IBf1Runtime& rt,
        const Vec3& my_pos,
        float my_yaw,
        int32_t my_team,
        uintptr_t my_soldier,
        uintptr_t cur_target_player,
        bool has_valid_cur,
        float cur_dist,
        const LiveCandidate* cands,
        const float* cand_p2_y,
        int32_t cand_count,
        uint64_t now_tick,
        uint32_t targeting_flags) noexcept;

    // 实机 Hook L 入口：执行策略 + 1 次原生射线校验 + 覆写 CombatState
    void RefineTargetLive(
        LiveBf1Runtime& rt,
        BrainSharedState* shared,
        int32_t bot_idx,
        uintptr_t combat_state_ptr,
        const Vec3& my_pos,
        int32_t my_team,
        uint64_t now_tick,
        const ActiveFlagContext* active_flag = nullptr) noexcept;

    // 核心精修管线（供 RefineTargetLive 与离线单测共用，零实机基址依赖）
    void RefineTargetWithCandidates(
        IBf1Runtime& rt,
        BrainSharedState* shared,
        int32_t bot_idx,
        uintptr_t combat_state_ptr,
        const Vec3& my_pos,
        float my_yaw,
        int32_t my_team,
        uintptr_t my_soldier,
        LiveCandidate* cands,
        const float* cand_p1_y,
        const float* cand_p2_y,
        int32_t valid_cnt,
        uint64_t now_tick,
        const ActiveFlagContext* active_flag = nullptr) noexcept;

    // Stage 2 (S2-1): 废除开第一枪即清零 target_lock_until_ 的自毁逻辑，改为目标死亡或连续失视 >0.9s 才释锁
    void NotifyShotFired(int32_t /*bot_idx*/) noexcept {}
    bool IsTargetLocked(int32_t bot_idx, uintptr_t target_player, uint64_t now_tick) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
               (target_player != 0ULL) &&
               (now_tick < target_lock_until_[bot_idx]) &&
               (target_lock_player_[bot_idx] == target_player);
    }
    void SetTargetLockForTest(int32_t bot_idx, uintptr_t target_player, uint64_t until_tick) noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            target_lock_player_[bot_idx] = target_player;
            target_lock_until_[bot_idx]  = until_tick;
        }
    }
    void SetTargetLockAimForTest(int32_t bot_idx, const Vec3& aim_pt) noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            target_lock_aim_[bot_idx] = aim_pt;
        }
    }

    // Wave S2-B1: 全局 8s 高危火力点通缉表（追踪高频造成我方伤亡的玩家/架枪机枪手，供中远距兵种优先铲除）
    void RecordGlobalThreat(uintptr_t attacker_player, float damage, uint64_t now_tick) noexcept;
    bool IsGlobalHighThreat(uintptr_t player, uint64_t now_tick) const noexcept;
    // Wave S2-B2 + Smoke Batch 1: O(N) 纯内存查询最近被标记 (Spotted) 敌方步行目标（自动剔除 SmokeVis::Occluded 浓烟后目标）
    bool FindNearestSpottedEnemy(int32_t my_team,
                                 const Vec3& my_pos,
                                 float max_dist,
                                 Vec3& out_pos,
                                 uint64_t now_tick = 0ULL) const noexcept;
    // v0.4 返工: O(N) 纯内存近身敌情检测（复用 frame_cands_，天然包含人类玩家与全部敌军，供战术投掷禁投护栏使用）
    bool HasCloseEnemyCandidate(int32_t my_team, const Vec3& my_pos, float radius_m) const noexcept {
        if (my_team != 1 && my_team != 2) return false;
        const float r2 = radius_m * radius_m;
        for (int32_t i = 0; i < frame_valid_cnt_; ++i) {
            const LiveCandidate& c = frame_cands_[i];
            if (c.team == my_team || (c.team != 1 && c.team != 2)) continue;
            if (std::fabs(c.pos.y - my_pos.y) > 3.5f) continue;
            const float dx = c.pos.x - my_pos.x;
            const float dz = c.pos.z - my_pos.z;
            if ((dx * dx + dz * dz) < r2) {
                return true;
            }
        }
        return false;
    }
    void SetFrameCandidatesForTest(const LiveCandidate* cands, int32_t count, uint64_t tick) noexcept {
        frame_valid_cnt_ = (count > kMaxRefineCandidates) ? kMaxRefineCandidates : (count < 0 ? 0 : count);
        for (int32_t i = 0; i < frame_valid_cnt_; ++i) frame_cands_[i] = cands[i];
        frame_cache_tick_ = tick;
    }

    // 供 vu_combat 读取：是否刚刚发生受击反打切目标（用于注入拟人 0.20s 转身延迟）
    bool ConsumeRecentAggroTurn(int32_t bot_idx, uint64_t now_tick) noexcept;

    // 供 vu_combat 读取：是否正在为投掷烟雾弹短暂让出开火权（3 帧 / 0.1s，解锁原生 fire==0 门控）
    bool ShouldYieldFireForSmoke(int32_t bot_idx, uint64_t now_tick) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) && (now_tick < smoke_yield_until_tick_[bot_idx]);
    }

    // Phase 2B (突击强化): 突击兵丢烟后 4.5s 借烟全速冲锋窗口
    bool IsAssaultSmokePushing(int32_t bot_idx, uint64_t now_tick) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) && (now_tick < assault_smoke_push_until_[bot_idx]);
    }
    void TriggerAssaultSmokePush(int32_t bot_idx, uint64_t now_tick, uint64_t duration_ticks = 135ULL) noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            const uint64_t until = now_tick + duration_ticks;
            if (until > assault_smoke_push_until_[bot_idx]) {
                assault_smoke_push_until_[bot_idx] = until;
            }
        }
    }
    void ClearAssaultSmokePush(int32_t bot_idx) noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            assault_smoke_push_until_[bot_idx] = 0ULL;
        }
    }

    // Wave 2A (bit11): 供 vu_combat 读取，目标是否由 Hook L 刚通过多点探头射线实证锁定
    bool IsPeekPointLocked(int32_t bot_idx, uintptr_t target_player, uint64_t now_tick) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
               (target_player != 0ULL) &&
               (now_tick < peek_sticky_until_[bot_idx]) &&
               (peek_sticky_player_[bot_idx] == target_player);
    }
    void SetPeekPointLockForTest(int32_t bot_idx, uintptr_t target_player, uint64_t until_tick) noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            peek_sticky_player_[bot_idx] = target_player;
            peek_sticky_until_[bot_idx]  = until_tick;
        }
    }

    // 供 vu_combat 读取：目标是否为当前受击高仇恨粘性反打对象（T3 P0-5: 避免探头闪身 0.5s 即甩头消仇恨）
    bool IsAggroStickyTarget(int32_t bot_idx, uintptr_t target_player, uint64_t now_tick) const noexcept {
        return (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
               (target_player != 0ULL) &&
               (now_tick < aggro_sticky_until_[bot_idx]) &&
               (aggro_sticky_player_[bot_idx] == target_player);
    }

    // 性能遥测：消费并清零本 30s 窗口内 Hook L 实际发出的物理射线总数
    uint64_t ConsumeRayCallsWindow() noexcept {
        const uint64_t v = ray_calls_window_;
        ray_calls_window_ = 0ULL;
        return v;
    }

    // 供 vu_combat / Hook L 读取：目标是否为任意真人玩家（v2.1.0 升级全服多真人支持），以及 Aim Batch C-2 8s 窗口按目标独立的 1..4 名随机并发集火配额控制
    bool IsHumanTarget(uintptr_t target_player) const noexcept {
        if (target_player == 0ULL) {
            return false;
        }
        if (target_player == cached_human_player_) {
            return true;
        }
        return FindTrackedHumanIndex(target_player) >= 0;
    }
    bool IsHumanPlayerSniper(uintptr_t player) const noexcept {
        if (player == 0ULL) {
            return false;
        }
        const int32_t idx = FindTrackedHumanIndex(player);
        if (idx >= 0) {
            return tracked_humans_[idx].is_sniper;
        }
        return (player == cached_human_player_) ? cached_human_is_sniper_ : false;
    }
    void    SetCachedHumanPlayerForTest(uintptr_t p) noexcept {
        cached_human_player_ = p;
        if (p != 0ULL) {
            (void)GetOrAllocTrackedHuman(p, 0ULL);
        }
    }
    void    AddTrackedHumanForTest(uintptr_t p, bool is_sniper = false) noexcept {
        if (p == 0ULL) {
            return;
        }
        const int32_t idx = GetOrAllocTrackedHuman(p, 0ULL);
        if (idx >= 0) {
            tracked_humans_[idx].is_sniper = is_sniper;
        }
        if (cached_human_player_ == 0ULL) {
            cached_human_player_    = p;
            cached_human_is_sniper_ = is_sniper;
        }
    }
    int32_t ComputeHumanFocusCap(uint64_t now_tick, uintptr_t target_human = 0ULL) const noexcept;
    bool    HasRecentDirectAggroFrom(int32_t bot_idx, uintptr_t attacker_player, uint64_t now_tick) const noexcept;
    bool    IsHoldingHumanFocusSlot(int32_t bot_idx, uint64_t now_tick, uintptr_t target_human = 0ULL) const noexcept;
    int32_t CountActiveHumanFocusBots(uint64_t now_tick, int32_t exclude_bot_idx = -1, uintptr_t target_human = 0ULL) const noexcept;

private:
    uint32_t last_generation_ = 0U;
    bool     has_generation_  = false;

    // 32 槽烟雾云 + Wave 2C 32 槽未爆手雷/炸药危险区表
    SmokeCloud       clouds_[kMaxSmokeClouds]{};
    uint32_t         cloud_cursor_    = 0U;
    float            smoke_radius_sq_ = kDefaultSmokeRadiusSq;
    float            smoke_y_tol_     = kDefaultSmokeYTol;
    ActiveHazardZone hazards_[kMaxHazardZones]{};
    uint32_t         hazard_cursor_ = 0U;

    // Bot 扔烟边沿检测 + 突击/支援封烟限流 + 烟雾弹持有比例同步
    uint8_t  prev_bot_thrown_[MAX_BOTS]{};
    uint64_t smoke_yield_until_tick_[MAX_BOTS]{};
    uint64_t assault_smoke_push_until_[MAX_BOTS]{};
    uint64_t last_team_boost_tick_[3]{0ULL, 0ULL, 0ULL};
    uint64_t last_loadout_sync_tick_ = 0ULL;

    // 多真人扔烟/杀伤雷/狙击识别状态（v2.1.0: 支持独立服务器最多 16 名并发真人，每人独立跟踪 Slot 2..7 与朝向）
    struct HumanWeaponSlotState {
        uintptr_t wf            = 0ULL;
        int64_t   ammo          = -1;
        char      cached_name[128]{};
        bool      name_resolved = false;
    };
    static constexpr int32_t kMaxTrackedHumans    = 16;
    static constexpr int32_t kTrackedGadgetSlots  = 6; // 对应 Slot 2..7
    struct TrackedHumanState {
        uintptr_t            player         = 0ULL;
        uintptr_t            soldier        = 0ULL;
        uintptr_t            active_wf      = 0ULL;
        bool                 is_sniper      = false;
        bool                 has_valid_ori  = false;
        float                last_yaw_5ec   = 0.0f;
        float                last_pitch_5f0 = 0.0f;
        uint64_t             last_seen_tick = 0ULL;
        HumanWeaponSlotState gadget_slots[kTrackedGadgetSlots]{};
    };

    int32_t FindTrackedHumanIndex(uintptr_t player) const noexcept {
        if (player == 0ULL) return -1;
        for (int32_t i = 0; i < kMaxTrackedHumans; ++i) {
            if (tracked_humans_[i].player == player) {
                return i;
            }
        }
        return -1;
    }
    int32_t GetOrAllocTrackedHuman(uintptr_t player, uint64_t now_tick) noexcept {
        if (player == 0ULL) return -1;
        int32_t free_idx   = -1;
        int32_t oldest_idx = 0;
        uint64_t oldest_t  = UINT64_MAX;
        for (int32_t i = 0; i < kMaxTrackedHumans; ++i) {
            if (tracked_humans_[i].player == player) {
                tracked_humans_[i].last_seen_tick = now_tick;
                return i;
            }
            if (tracked_humans_[i].player == 0ULL && free_idx < 0) {
                free_idx = i;
            }
            if (tracked_humans_[i].last_seen_tick < oldest_t) {
                oldest_t   = tracked_humans_[i].last_seen_tick;
                oldest_idx = i;
            }
        }
        const int32_t dst = (free_idx >= 0) ? free_idx : oldest_idx;
        tracked_humans_[dst]                = TrackedHumanState{};
        tracked_humans_[dst].player         = player;
        tracked_humans_[dst].last_seen_tick = now_tick;
        return dst;
    }

    uint64_t             last_human_poll_tick_   = 0ULL;
    uintptr_t            cached_human_player_    = 0ULL;
    bool                 cached_human_is_sniper_ = false;
    uintptr_t            prev_human_soldier_     = 0ULL;
    uintptr_t            prev_human_active_wf_   = 0ULL;
    uintptr_t            prev_human_weapon_      = 0ULL;
    int64_t              prev_human_ammo_        = -1;
    HumanWeaponSlotState prev_human_slots_[8]{};
    bool                 has_valid_human_ori_    = false;
    float                last_human_yaw_5ec_     = 0.0f;
    float                last_human_pitch_5f0_   = 0.0f;
    TrackedHumanState    tracked_humans_[kMaxTrackedHumans]{};

    // 隔墙烟雾防溢漏双端射线 8-tick 缓存 (4 bytes/slot 紧凑布局) + 每帧全局 <=4 条射线硬顶 (<=9m 贴脸保底)
    struct WallBleedCacheSlot {
        uint16_t check_tick16 = 0U;
        uint8_t  cloud_start8 = 0U;
        uint8_t  flags        = 0U; // bit0: valid, bit1: blocked
    };
    static_assert(sizeof(WallBleedCacheSlot) == 4, "WallBleedCacheSlot must stay 4 bytes");
    mutable WallBleedCacheSlot wall_bleed_cache_[MAX_BOTS][kMaxSmokeClouds]{};
    mutable uint64_t           smoke_wall_ray_tick_  = ~0ULL;
    mutable uint32_t           smoke_wall_rays_used_ = 0U;

    // Hook L 晴朗锚点缓存（供 V3 无替代目标时冻结 OFF_CS_LAST_KNOWN_POS 并快速衰减存量粘性锁）
    uintptr_t bot_last_unsmoked_player_[MAX_BOTS]{};
    Vec3      bot_last_unsmoked_pos_[MAX_BOTS]{};
    uint64_t  bot_last_unsmoked_tick_[MAX_BOTS]{};

    // 无锁受击环形队列
    DamageRingSlot        dmg_ring_[kDamageRingSize]{};
    std::atomic<uint32_t> dmg_write_idx_{0U};
    uint32_t              dmg_read_idx_ = 0U;

    // 每 Bot 仇恨表 & 切目标防抖 + 粘性锁（防原版下一帧拉回造成乒乓震荡）
    AggroEntry aggro_[MAX_BOTS][kMaxAggroSlots]{};
    uint64_t   last_decay_tick_ = 0ULL;
    uint64_t   last_prio_switch_tick_[MAX_BOTS]{};
    uint64_t   last_threat_scan_tick_[MAX_BOTS]{};
    uint64_t   last_aggro_switch_tick_[MAX_BOTS]{};
    uintptr_t  aggro_sticky_player_[MAX_BOTS]{};
    uint64_t   aggro_sticky_until_[MAX_BOTS]{};
    uint64_t   recent_aggro_switch_tick_[MAX_BOTS]{};

    // Wave 2A (bit11): 门洞/探头 4t 节流与 0.40s 短粘性锁
    uint64_t   last_peek_scan_tick_[MAX_BOTS]{};
    uintptr_t  peek_sticky_player_[MAX_BOTS]{};
    uint64_t   peek_sticky_until_[MAX_BOTS]{};
    Vec3       peek_sticky_aim_[MAX_BOTS]{};

    // HD §6.4 + Stage 2 (S2-1): 全类型目标锁定粘性（防 SelectEnemyTarget 与 Hook L 帧间乒乓切靶）
    uintptr_t  target_lock_player_[MAX_BOTS]{};
    uint64_t   target_lock_until_[MAX_BOTS]{};
    uint64_t   target_lock_last_ray_tick_[MAX_BOTS]{};
    uint8_t    target_lock_lost_ticks_[MAX_BOTS]{};
    Vec3       target_lock_aim_[MAX_BOTS]{};
    uint64_t   last_flag_prio_tick_[MAX_BOTS]{};

    // CPU 优化：同一隔墙目标撞墙冷却（9 ticks = 300ms 内不对同一被墙挡住的目标重复狂轰 Havok 物理射线）
    uintptr_t  last_los_fail_player_[MAX_BOTS]{};
    uint64_t   last_los_fail_tick_[MAX_BOTS]{};
    uint64_t   ray_calls_window_ = 0ULL;

    // Wave S2-B1: 16 槽全局高危火力点通缉表 (8s = 240t 滑动过期, 0 堆分配)
    static constexpr int32_t kMaxGlobalThreats = 16;
    struct GlobalThreatEntry {
        uintptr_t attacker_player = 0ULL;
        float     dmg_accum       = 0.0f;
        uint32_t  hit_count       = 0U;
        uint64_t  last_hit_tick   = 0ULL;
    };
    GlobalThreatEntry global_threats_[kMaxGlobalThreats]{};

    // Aim Batch C-2: 8s 窗口人类并发破锁/主动集火名额临时预占表（v2.1.0 升级为按目标真人独立预占，射线失败自动回滚）
    mutable uint64_t  human_focus_grant_until_[MAX_BOTS]{};
    mutable uintptr_t human_focus_grant_target_[MAX_BOTS]{};

    // CPU 优化：每帧共享 CandidateArray 快照（63 Bot 共享 1 次读取，消除 63x SEH 与 O(N^2) 狙击手查表）
    uint64_t      frame_cache_tick_ = ~0ULL;
    int32_t       frame_valid_cnt_  = 0;
    LiveCandidate frame_cands_[kMaxRefineCandidates]{};
    float         frame_p1_y_[kMaxRefineCandidates]{};
    float         frame_p2_y_[kMaxRefineCandidates]{};

    // S3-0: 突击霰弹枪 60t(2s) 轻量缓存，避免 OnRefineTarget 63x Per-Bot 热点重复 SEH 读武器名
    uint8_t       assault_shotgun_cache_[MAX_BOTS]{};
    uint64_t      assault_shotgun_cache_tick_[MAX_BOTS]{};
};

} // namespace bf1
