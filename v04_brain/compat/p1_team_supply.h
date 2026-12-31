#pragma once

#include <atomic>
#include <cstdint>

#include "bf1_abi.h"

namespace bf1 {

// ============================================================================
// player_supply (Hook P, Q) + p1_team (Hook R, S, T, U, V) 原生自研模块
// 严格遵循 reports/JK-p1team-supply-reverse.md 规格
// ============================================================================

struct SupportTaskSnapshot {
    uintptr_t target_player  = 0ULL;
    uintptr_t target_soldier = 0ULL;
    uint32_t  kind           = 0U;   // 2=heal, 3=ammo
    uint32_t  state          = 0U;   // <=2 表示执行中
    uint64_t  start_tick     = 0ULL;
};

struct P1PlayerSnapshot {
    uintptr_t player          = 0ULL;
    uint64_t  uid             = 0ULL; // +0x38
    uint32_t  team            = 0U;   // +0x1C34 (1/2)
    uint32_t  player_id       = 0U;   // +0x1D08
    uint32_t  squad_id        = 0U;   // via BF1+0x3482988
    uintptr_t corpse_or_entry = 0ULL; // +0x1D18
    uintptr_t soldier         = 0ULL; // +0x1D38
    uintptr_t attached_ctrl   = 0ULL; // +0x1D58
    uint8_t   deploy_ready[3]{};      // +0x1DC0..0x1DC2
};

struct P1TeamAdmission {
    uintptr_t player              = 0ULL;
    uint64_t  player_uid          = 0ULL;
    uintptr_t server_conn         = 0ULL; // *(msg + 0x30) ServerConnection*，异步换边完成后回发 SwitchTeamResponse 解锁 UI
    uintptr_t game_ctx            = 0ULL;
    uint32_t  generation          = 0U;
    uint32_t  from_team           = 0U;
    uint32_t  to_team             = 0U; // 1 或 2
    uint32_t  evict_target_bots   = 0U; // bot_count - 1
    uint32_t  retries             = 0U; // >=2 触发离队兜底
    uint32_t  saved_squad         = 0U; // 兜底离队前的小队 ID
    uint64_t  deadline_ms         = 0ULL;
    uint64_t  next_try_ms         = 0ULL;
    uint64_t  last_evict_tick     = 0ULL;
    bool      manual              = false;
    bool      evict_active        = false;
    bool      need_evict          = true;
    bool      squad_fallback_done = false;
};

struct P1OpsMemory {
    uint64_t  player_uid      = 0ULL;
    uintptr_t game_ctx        = 0ULL;
    uint32_t  generation      = 0U;
    uint32_t  team            = 0U; // 仅 mode==2 (Operations) 时有效
    uint64_t  next_restore_ms = 0ULL;
};

// 后端抽象：默认实机实现带全量指针检查与 SEH 保护；离线单测可注入 Mock
class IP1TeamSupplyBackend {
public:
    virtual ~IP1TeamSupplyBackend() = default;

    virtual uint64_t  GetNowTick(uintptr_t bf1bot_base) const noexcept = 0;
    virtual uint64_t  GetNowMs() const noexcept = 0;
    virtual uint32_t  GetGameMode(uintptr_t bf1bot_base) const noexcept = 0;
    virtual uint8_t   GetTransitionFlag(uintptr_t bf1bot_base) const noexcept = 0;
    virtual uint32_t  GetGeneration(uintptr_t bf1bot_base) const noexcept = 0;
    virtual uintptr_t GetGameContext(uintptr_t bf1bot_base) const noexcept = 0;
    virtual uintptr_t GetLocalHumanPlayer(uintptr_t bf1bot_base) const noexcept = 0;
    virtual bool      IsLocalHumanPlayer(uintptr_t bf1bot_base, uintptr_t player) const noexcept = 0;
    // 多人独立服务器支持 (v2.1.0): 识别全服任意真人玩家、从 SwitchTeamMessage 连接反查请求玩家、实数各队真人数与花名册
    virtual bool      IsAnyHumanPlayer(uintptr_t bf1bot_base, uintptr_t player) const noexcept {
        return IsLocalHumanPlayer(bf1bot_base, player);
    }
    virtual uintptr_t ResolvePlayerFromConnection(uintptr_t bf1bot_base, uintptr_t server_conn) const noexcept {
        (void)bf1bot_base;
        (void)server_conn;
        return 0ULL;
    }
    virtual uint32_t  CountTeamHumans(uintptr_t bf1bot_base, uint32_t team) const noexcept {
        (void)bf1bot_base;
        (void)team;
        return 0U;
    }
    virtual uint32_t  ListHumanPlayers(uintptr_t bf1bot_base, uintptr_t* out_players, uint32_t max_count) const noexcept {
        if (out_players == nullptr || max_count == 0U) {
            return 0U;
        }
        const uintptr_t p = GetLocalHumanPlayer(bf1bot_base);
        if (p == 0ULL) {
            return 0U;
        }
        out_players[0] = p;
        return 1U;
    }
    virtual bool      ReadSupportTask(uintptr_t task_ptr, SupportTaskSnapshot& out) const noexcept = 0;
    virtual bool      ReadPlayerSnapshot(uintptr_t bf1bot_base, uintptr_t player, P1PlayerSnapshot& out) const noexcept = 0;
    virtual uint32_t  GetBotCount(uintptr_t bf1bot_base) const noexcept = 0;
    virtual uint32_t  GetNativeBotCap(uintptr_t bf1bot_base) const noexcept = 0;
    virtual uintptr_t GetBotPlayer(uintptr_t bf1bot_base, uint32_t idx) const noexcept = 0;
    virtual uint32_t  GetBotTeam(uintptr_t bf1bot_base, uint32_t idx) const noexcept = 0;
    virtual bool      SetBotTeamSlot(uintptr_t bf1bot_base, uint32_t idx, uint32_t team) noexcept = 0;
    virtual bool      IsSwitchTeamMessage(uintptr_t bf1bot_base, uintptr_t msg_ptr, uint32_t& out_target_team) const noexcept = 0;
    virtual uintptr_t ReadSwitchMsgConnection(uintptr_t msg_ptr) const noexcept {
        (void)msg_ptr;
        return 0ULL;
    }
    virtual bool      CallSetPlayerTeam(uintptr_t bf1bot_base, uintptr_t player, uint32_t team) noexcept = 0;
    virtual uint32_t  GetEngineTeamMaxCap(uintptr_t bf1bot_base, uint32_t team) const noexcept {
        (void)bf1bot_base;
        (void)team;
        return 0U;
    }
    virtual bool      CallSetPlayerTeamForce(uintptr_t bf1bot_base, uintptr_t player, uint32_t team) noexcept {
        return CallSetPlayerTeam(bf1bot_base, player, team);
    }
    virtual bool      CallSetPlayerSquad(uintptr_t bf1bot_base, uintptr_t player, uint32_t squad_id) noexcept = 0;
    virtual bool      CallClientSetTeamId(uintptr_t bf1bot_base, uintptr_t player, uint32_t team) noexcept = 0;
    virtual bool      CallSendSwitchTeamResponse(uintptr_t bf1bot_base,
                                                 uintptr_t server_conn,
                                                 uintptr_t expected_player,
                                                 int32_t status_code,
                                                 uint32_t final_team) noexcept {
        (void)bf1bot_base;
        (void)server_conn;
        (void)expected_player;
        (void)status_code;
        (void)final_team;
        return false;
    }
    virtual void      InvalidateCache() noexcept {}

    // ---- 功能 C: 纯服务端多真人载具人机让座 (v2.1.1, 零 GetAsyncKeyState / 零窗口焦点依赖，兼容主机与 -server) ----
    virtual uint32_t  ReadPlayerRequestedSeatMask(uintptr_t bf1bot_base, uintptr_t player) const noexcept {
        (void)bf1bot_base;
        (void)player;
        return 0U;
    }
    virtual bool      ReadPlayerVehicleSeat(uintptr_t player, uintptr_t& out_veh, uint32_t& out_seat) const noexcept {
        (void)player;
        out_veh  = 0ULL;
        out_seat = 0U;
        return false;
    }
    virtual bool      ReadVehicleSeats(uintptr_t veh, uintptr_t* out_occupants, uint32_t max_seats, uint32_t& out_seat_count) const noexcept {
        (void)veh;
        (void)out_occupants;
        (void)max_seats;
        out_seat_count = 0U;
        return false;
    }
    virtual bool      CallEnterVehicle(uintptr_t bf1bot_base, uintptr_t player, uintptr_t veh, uint32_t seat_id) noexcept {
        (void)bf1bot_base;
        (void)player;
        (void)veh;
        (void)seat_id;
        return false;
    }
    virtual bool      CallExitVehicle(uintptr_t bf1bot_base, uintptr_t player) noexcept {
        (void)bf1bot_base;
        (void)player;
        return false;
    }
    virtual bool      IsSeatForceExitAllowed(uintptr_t veh) const noexcept {
        (void)veh;
        return true;
    }
};

class P1TeamSupplyModule {
public:
    P1TeamSupplyModule() noexcept;

    void Reset() noexcept;
    // 切图/回合重置：清空 player_supply 2 槽表，取消未完成腾位，但按行动模式规则保留 ops_memory_
    void OnMapOrRoundReset() noexcept;
    void SetBackend(IP1TeamSupplyBackend* backend) noexcept;

    // ---- 功能 A: player_supply (Hook P, Q) ----
    // 返回: +1=人类玩家放行(半径翻倍+插队-128), 0=透传原版, -1=已有1名Bot在送同类包(跳过防扎堆)
    int32_t OnPlayerSupplyEval(void* target_player,
                               uint32_t kind,
                               void* target_soldier,
                               uintptr_t bf1bot_base,
                               bool enabled) noexcept;

    void OnPlayerSupplyBegin(void* task_ptr,
                             uint32_t bot_index,
                             uintptr_t bf1bot_base,
                             bool enabled) noexcept;

    // ---- 功能 B: p1_team (Hook R, S, T, V) + 功能 C: 载具 F1-F8 让座 ----
    void     OnP1TeamFrame(uintptr_t bf1bot_base, bool enabled, bool seat_yield_enabled = true) noexcept;
    uint32_t OnP1BotCap(uint32_t orig_r12d, uint32_t max_cap_ecx, uintptr_t bf1bot_base, bool enabled) noexcept;
    uint8_t  OnP1SwitchCapture(void* r15_ctx,
                               void* msg_ptr,
                               void* out_buf,
                               uint8_t orig_ret,
                               uintptr_t bf1bot_base,
                               bool enabled) noexcept;
    void     OnP1SwitchConfirm(void* out_buf, uintptr_t bf1bot_base, bool enabled) noexcept;

    // 诊断与单测观测只读接口
    uintptr_t              GetActiveSupplyTask(uint32_t slot) const noexcept;
    const P1TeamAdmission& GetAdmission() const noexcept { return admission_; }
    const P1OpsMemory&     GetOpsMemory() const noexcept { return ops_memory_; }

private:
    static bool IsDeployScreenReady(const P1PlayerSnapshot& snap) noexcept;
    uint32_t    ComputeTeamCap(uintptr_t bf1bot_base, uint32_t bot_count) const noexcept;
    uint32_t    CountTeamBots(uintptr_t bf1bot_base, uint32_t team, uint32_t bot_count) const noexcept;
    uint32_t    CountTeamPlayers(uintptr_t bf1bot_base, uint32_t team, uint32_t bot_count, uint32_t human_team) const noexcept;
    bool        IsTargetTeamFull(uintptr_t bf1bot_base, uint32_t target_team, uint32_t bot_count, uint32_t human_team = 0U) const noexcept;
    bool        RebalanceOverflowBotUnlocked(uintptr_t bf1bot_base, uint32_t over_team, uint32_t under_team, uint32_t bot_cnt, bool allow_alive_fallback) noexcept;
    void        ClearAdmissionUnlocked() noexcept;
    void        SaveOpsMemoryUnlocked(uint64_t player_uid, uintptr_t game_ctx, uint32_t generation, uint32_t team) noexcept;
    P1OpsMemory* FindOpsMemoryUnlocked(uint64_t player_uid) noexcept;
    void        ClearAllOpsMemoryUnlocked() noexcept;
    void        TickVehicleSeatYieldUnlocked(uintptr_t bf1bot_base,
                                             const uintptr_t* human_list,
                                             uint32_t human_cnt,
                                             uint64_t now_ms) noexcept;

    static constexpr uint32_t kMaxHumanSupplyLocks  = 16U;
    static constexpr uint32_t kMaxMultiHumanOpsMem  = 8U;
    static constexpr uint32_t kMaxTeam0Trackers     = 16U;
    static constexpr uint32_t kMaxHumanSeatTrackers = 64U;

    struct HumanSeatTracker {
        uintptr_t player           = 0ULL;
        uintptr_t last_veh         = 0ULL;
        uint32_t  last_seat        = 0xFFFFFFFFU;
        uint32_t  prev_req_mask    = 0U;
        bool      pending_active   = false;
        uintptr_t pending_veh      = 0ULL;
        uint32_t  target_seat      = 0U;
        uint32_t  human_old_seat   = 0U;
        uintptr_t bot_occ          = 0ULL;
        uint32_t  bot_team         = 0U;
        bool      bot_exited       = false;
        uint64_t  deadline_ms      = 0ULL;
        uint64_t  cooldown_until   = 0ULL;
        uintptr_t vacated_veh      = 0ULL;
        uint32_t  vacated_team     = 0U;
        uint64_t  vacated_until_ms = 0ULL;
    };

    struct HumanSupplySlot {
        std::atomic<uintptr_t> player{0ULL};
        std::atomic<uintptr_t> task{0ULL};
    };
    struct Team0Tracker {
        uintptr_t player   = 0ULL;
        uint64_t  since_ms = 0ULL;
    };

    IP1TeamSupplyBackend*  backend_ = nullptr;
    std::atomic<uintptr_t> active_supply_task_[2]{}; // [0]=heal(kind=2), [1]=ammo(kind=3) 兼容诊断镜像
    HumanSupplySlot        human_supply_locks_[kMaxHumanSupplyLocks][2]{};

    // 轻量非阻塞 SRWLOCK 存储（兼容 64-bit Win32 SRWLOCK = void*）
    void*           srw_lock_ptr_          = nullptr;
    P1TeamAdmission admission_{};
    P1OpsMemory     ops_memory_{};
    P1OpsMemory     multi_ops_memory_[kMaxMultiHumanOpsMem]{};
    uintptr_t       pending_manual_player_ = 0ULL;
    uint32_t        pending_manual_target_ = 0U;
    uint64_t        team0_since_ms_        = 0ULL;
    Team0Tracker    team0_trackers_[kMaxTeam0Trackers]{};
    // P1-4: Hook R 本地人类玩家缓存未命中时限频（每 10t / 330ms 最多扫 1 次 255 槽花名册）
    bool             human_miss_throttled_  = false;
    uint64_t         last_human_miss_tick_  = 0ULL;
    uint64_t         last_human_miss_ms_    = 0ULL;
    uint64_t         imbalance_since_ms_    = 0ULL;
    uint64_t         last_rebalance_ms_     = 0ULL;
    uint32_t         last_rebalance_bot_cnt_ = 0U;
    HumanSeatTracker seat_trackers_[kMaxHumanSeatTrackers]{};
    std::atomic<uint32_t> last_match_max_bot_cap_{0U};
};

// v2.1.3 纯只读 Frostbite EntryInputState F1-F8 换座按键与车内座位顺序映射（零硬编码槽位号，动态查引擎原生哈希表）
uint32_t ReadEntryInputFKeyMaskFromTable(uintptr_t table_ptr,
                                         uint32_t  analog_cnt,
                                         uint32_t  dig_base,
                                         uint32_t  total_cnt,
                                         uintptr_t entry_input) noexcept;
uint32_t ReadEntryInputFKeyMask(uintptr_t bf1_base, uintptr_t entry_input) noexcept;
uint32_t MapVehicleFKeyToSeatId(uintptr_t veh, uint32_t key_idx) noexcept;

} // namespace bf1
