#include "p1_team_supply.h"

#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
static_assert(sizeof(SRWLOCK) == sizeof(void*), "SRWLOCK must match void* storage size");
#endif

namespace bf1 {

namespace {

// ============================================================================
// 纯 SEH 底层安全读写与引擎调用辅助（严禁含 C++ 析构对象，避免 C2712）
// ============================================================================
template <typename T>
bool SehReadValue(uintptr_t addr, T* out) noexcept {
    if (!IsValidUserPtr(addr) || out == nullptr) {
        return false;
    }
#if defined(_WIN32)
    __try {
        std::memcpy(out, reinterpret_cast<const void*>(addr), sizeof(T));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    std::memcpy(out, reinterpret_cast<const void*>(addr), sizeof(T));
    return true;
#endif
}

// ============================================================================
// v2.1.3 Frostbite EntryInputState F1-F8 换座真值偏移 (bf1_server.exe 0x140D4CBC0 / 0x140CD8580 / 0x140D4BA30 实锤)
// ============================================================================
constexpr uintptr_t OFF_BF1_ENTRY_INPUT_HASH_TABLE = 0x3929938ULL; // ptr -> { +0x10 buckets, +0x18 bucket_cnt }
constexpr uintptr_t OFF_BF1_ENTRY_INPUT_ANALOG_CNT = 0x3929944ULL; // uint32 analog_count (e.g. 11)
constexpr uintptr_t OFF_BF1_ENTRY_INPUT_DIG_BASE   = 0x3929948ULL; // uint32 digital_base (e.g. 11)
constexpr uintptr_t OFF_BF1_ENTRY_INPUT_TOTAL_CNT  = 0x3929954ULL; // uint32 total_count  (e.g. 70)
constexpr uintptr_t OFF_CP_ENTRY_INPUT             = 0x1D10ULL;    // ServerPlayer -> EntryInputState*
constexpr uintptr_t OFF_EI_ANALOG_ARRAY            = 0x350ULL;     // EntryInputState float[analog_cnt]
constexpr uintptr_t OFF_EI_DIGITAL_BITSET          = 0x4C8ULL;     // EntryInputState uint64 digital_bits
constexpr uintptr_t OFF_ENTRY_DATA_PTR             = 0x10ULL;      // ServerEntryComponent -> EntryComponentData*
constexpr uintptr_t OFF_ENTRY_DATA_ORDER_NUM       = 0xD4ULL;      // int32 entryOrderNumber (F1..F8 sort key)

// 官方 EIAChangeEntry1..8 Frostbite xor33 哈希（与 0x142B4B7A0 / 0x142B4B790 逐位一致）
constexpr uint32_t kEiaChangeEntryHashes[8] = {
    0x429BA0EBU, // F1 (EIAChangeEntry1)
    0x429BA0E8U, // F2 (EIAChangeEntry2)
    0x429BA0E9U, // F3 (EIAChangeEntry3)
    0x429BA0EEU, // F4 (EIAChangeEntry4)
    0x429BA0EFU, // F5 (EIAChangeEntry5)
    0x429BA0ECU, // F6 (EIAChangeEntry6)
    0x429BA0EDU, // F7 (EIAChangeEntry7)
    0x429BA0E2U, // F8 (EIAChangeEntry8)
};

bool LookupChangeEntrySlotsFromTable(uintptr_t table_ptr,
                                     uint32_t  total_cnt,
                                     uint32_t  out_slots[8]) noexcept {
    if (!IsValidUserPtr(table_ptr) || out_slots == nullptr || total_cnt < 16U || total_cnt > 128U) {
        return false;
    }
    uintptr_t buckets_ptr = 0ULL;
    uint32_t  bucket_cnt  = 0U;
    if (!SehReadValue(table_ptr + 0x10ULL, &buckets_ptr) || !IsValidUserPtr(buckets_ptr) ||
        !SehReadValue(table_ptr + 0x18ULL, &bucket_cnt) || bucket_cnt == 0U || bucket_cnt > 4096U) {
        return false;
    }
    for (uint32_t k = 0U; k < 8U; ++k) {
        const uint32_t hash = kEiaChangeEntryHashes[k];
        const uint32_t bidx = hash % bucket_cnt;
        uintptr_t node = 0ULL;
        if (!SehReadValue(buckets_ptr + static_cast<uintptr_t>(bidx) * 8ULL, &node)) {
            return false;
        }
        bool found = false;
        for (uint32_t step = 0U; step < 32U && IsValidUserPtr(node); ++step) {
            uint32_t  n_key = 0U;
            uint32_t  n_val = 0U;
            uintptr_t n_nxt = 0ULL;
            if (!SehReadValue(node + 0x00ULL, &n_key) ||
                !SehReadValue(node + 0x04ULL, &n_val) ||
                !SehReadValue(node + 0x08ULL, &n_nxt)) {
                return false;
            }
            if (n_key == hash) {
                if (n_val >= total_cnt) {
                    return false;
                }
                out_slots[k] = n_val;
                found        = true;
                break;
            }
            node = n_nxt;
        }
        if (!found) {
            return false;
        }
    }
    return true;
}

bool LookupEntryInputChangeSlots(uintptr_t bf1_base,
                                 uint32_t  out_slots[8],
                                 uint32_t& out_analog_cnt,
                                 uint32_t& out_dig_base,
                                 uint32_t& out_total_cnt) noexcept {
    if (!IsValidUserPtr(bf1_base) || out_slots == nullptr) {
        return false;
    }
    uintptr_t table_ptr  = 0ULL;
    uint32_t  analog_cnt = 0U;
    uint32_t  dig_base   = 0U;
    uint32_t  total_cnt  = 0U;
    if (!SehReadValue(bf1_base + OFF_BF1_ENTRY_INPUT_HASH_TABLE, &table_ptr) || !IsValidUserPtr(table_ptr)) {
        return false;
    }
    if (!SehReadValue(bf1_base + OFF_BF1_ENTRY_INPUT_ANALOG_CNT, &analog_cnt) ||
        !SehReadValue(bf1_base + OFF_BF1_ENTRY_INPUT_DIG_BASE, &dig_base) ||
        !SehReadValue(bf1_base + OFF_BF1_ENTRY_INPUT_TOTAL_CNT, &total_cnt)) {
        return false;
    }
    if (total_cnt < 16U || total_cnt > 128U || analog_cnt > total_cnt || dig_base > total_cnt) {
        return false;
    }
    if (!LookupChangeEntrySlotsFromTable(table_ptr, total_cnt, out_slots)) {
        return false;
    }
    out_analog_cnt = analog_cnt;
    out_dig_base   = dig_base;
    out_total_cnt  = total_cnt;
    return true;
}

uint32_t EvalFKeyMaskFromSlots(const uint32_t slots[8],
                               uint32_t       analog_cnt,
                               uint32_t       dig_base,
                               uint32_t       total_cnt,
                               uintptr_t      entry_input) noexcept {
    uint64_t dig_bits = 0ULL;
    if (!SehReadValue(entry_input + OFF_EI_DIGITAL_BITSET, &dig_bits)) {
        return 0U;
    }
    uint32_t mask = 0U;
    for (uint32_t k = 0U; k < 8U; ++k) {
        const uint32_t slot_id = slots[k];
        if (slot_id >= total_cnt) {
            continue;
        }
        if (slot_id < analog_cnt) {
            float aval = 0.0f;
            if (SehReadValue(entry_input + OFF_EI_ANALOG_ARRAY + static_cast<uintptr_t>(slot_id) * 4ULL, &aval) &&
                aval != 0.0f) {
                mask |= (1U << k);
            }
        } else {
            const uint32_t bit = slot_id - dig_base;
            if (bit < 64U && ((dig_bits >> bit) & 1ULL) != 0ULL) {
                mask |= (1U << k);
            }
        }
    }
    return mask;
}

template <typename T>
bool SehWriteValue(uintptr_t addr, T val) noexcept {
    if (!IsValidUserPtr(addr)) {
        return false;
    }
#if defined(_WIN32)
    __try {
        std::memcpy(reinterpret_cast<void*>(addr), &val, sizeof(T));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    std::memcpy(reinterpret_cast<void*>(addr), &val, sizeof(T));
    return true;
#endif
}

bool SehCallSetPlayerTeam(uintptr_t fn_addr,
                          uintptr_t mgr,
                          uintptr_t player,
                          uint32_t team,
                          uint32_t check_capacity = 1U) noexcept {
    if (!IsValidUserPtr(fn_addr) || !IsValidUserPtr(mgr) || !IsValidUserPtr(player)) {
        return false;
    }
    if (team != 1U && team != 2U) {
        return false;
    }
    // 0x141580730 实锤签名: bool(mgr, player, team, r9b=force_leave_squad, check_capacity)
    // r9b=1 触发 0x141577840 剥离旧队小队子对象；
    // check_capacity=1 校验 0x1417436A0 引擎 TeamCapTable（注意 64 人 Breakthrough0 仍为 20、100 人自定义服为 32）；
    // check_capacity=0 仅跳过 0x1417436A0 误拒，仍完整执行离旧队+改队+向全服客户端广播 ServerPlayerTeamChangeMessage！
    using FnSetPlayerTeam = bool(__fastcall*)(void*, void*, uint32_t, uint32_t, uint32_t);
#if defined(_WIN32)
    __try {
        auto fn = reinterpret_cast<FnSetPlayerTeam>(fn_addr);
        return fn(reinterpret_cast<void*>(mgr), reinterpret_cast<void*>(player), team, 1U, check_capacity);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    (void)fn_addr;
    (void)mgr;
    (void)player;
    (void)team;
    (void)check_capacity;
    return false;
#endif
}

bool SehCallSetPlayerSquad(uintptr_t fn_addr, uintptr_t mgr, uintptr_t player, uint32_t squad_id) noexcept {
    if (!IsValidUserPtr(fn_addr) || !IsValidUserPtr(mgr) || !IsValidUserPtr(player)) {
        return false;
    }
    // 0x141580600 实锤返回 bool (al=1 入队成功, al=0 满员/私密小队拒止)
    using FnSetPlayerSquad = bool(__fastcall*)(void*, void*, uint32_t, uint32_t);
#if defined(_WIN32)
    __try {
        auto fn = reinterpret_cast<FnSetPlayerSquad>(fn_addr);
        return fn(reinterpret_cast<void*>(mgr), reinterpret_cast<void*>(player), squad_id, 0U);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    (void)fn_addr;
    (void)mgr;
    (void)player;
    (void)squad_id;
    return false;
#endif
}

bool SehCallConnGetPlayer(uintptr_t bf1_base, uintptr_t server_conn, uintptr_t* out_player) noexcept {
    if (out_player == nullptr) {
        return false;
    }
    *out_player = 0ULL;
    if (!IsValidUserPtr(bf1_base) || !IsValidUserPtr(server_conn)) {
        return false;
    }
    const uintptr_t fn_get_player_va = bf1_base + OFF_BF1_FN_CONN_GET_PLAYER;
    using FnConnGetPlayer = void*(__fastcall*)(void*, uint32_t);
#if defined(_WIN32)
    __try {
        auto fn = reinterpret_cast<FnConnGetPlayer>(fn_get_player_va);
        void* p = fn(reinterpret_cast<void*>(server_conn), 0U);
        const uintptr_t pv = reinterpret_cast<uintptr_t>(p);
        if (!IsValidUserPtr(pv)) {
            return false;
        }
        *out_player = pv;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out_player = 0ULL;
        return false;
    }
#else
    (void)fn_get_player_va;
    return false;
#endif
}

bool SehCallSendSwitchTeamResponse(uintptr_t bf1_base,
                                   uintptr_t server_conn,
                                   uintptr_t expected_player,
                                   int32_t status_code,
                                   uint32_t final_team) noexcept {
    if (!IsValidUserPtr(bf1_base) || !IsValidUserPtr(server_conn) || !IsValidUserPtr(expected_player)) {
        return false;
    }
    if (final_team != 1U && final_team != 2U) {
        return false;
    }
    const uintptr_t fn_get_player_va = bf1_base + OFF_BF1_FN_CONN_GET_PLAYER;
    const uintptr_t fn_msg_ctor_va   = bf1_base + OFF_BF1_FN_MSG_CTOR;
    const uintptr_t fn_send_msg_va   = bf1_base + OFF_BF1_FN_CONN_SEND_MSG;
    const uintptr_t fn_msg_dtor_va   = bf1_base + OFF_BF1_FN_MSG_DTOR;
    const uintptr_t resp_vtable_va   = bf1_base + OFF_BF1_SWITCH_RESP_VTABLE;

    using FnConnGetPlayer = void*(__fastcall*)(void*, uint32_t);
    using FnMsgCtor       = void(__fastcall*)(void*, uint32_t, uint32_t, uint32_t);
    using FnConnSendMsg   = bool(__fastcall*)(void*, void*);
    using FnMsgDtor       = void(__fastcall*)(void*);
#if defined(_WIN32)
    __try {
        auto fn_get_player = reinterpret_cast<FnConnGetPlayer>(fn_get_player_va);
        void* conn_player = fn_get_player(reinterpret_cast<void*>(server_conn), 0U);
        if (reinterpret_cast<uintptr_t>(conn_player) != expected_player) {
            return false;
        }

        alignas(16) uint8_t resp_buf[0x80]{};
        auto fn_ctor = reinterpret_cast<FnMsgCtor>(fn_msg_ctor_va);
        auto fn_send = reinterpret_cast<FnConnSendMsg>(fn_send_msg_va);
        auto fn_dtor = reinterpret_cast<FnMsgDtor>(fn_msg_dtor_va);

        fn_ctor(resp_buf, SWITCH_RESP_CAT_HASH, SWITCH_RESP_ACT_HASH, 0xFFU);
        std::memcpy(resp_buf + 0x00U, &resp_vtable_va, sizeof(uintptr_t));
        std::memcpy(resp_buf + OFF_SWITCH_RESP_STATUS, &status_code, sizeof(int32_t));
        std::memcpy(resp_buf + OFF_SWITCH_RESP_TEAM, &final_team, sizeof(uint32_t));

        const bool sent = fn_send(reinterpret_cast<void*>(server_conn), resp_buf);
        fn_dtor(resp_buf);
        return sent;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    (void)fn_get_player_va;
    (void)fn_msg_ctor_va;
    (void)fn_send_msg_va;
    (void)fn_msg_dtor_va;
    (void)resp_vtable_va;
    (void)status_code;
    return false;
#endif
}

bool SehCallClientSetTeamId(uintptr_t fn_addr, uintptr_t player, uint32_t team) noexcept {
    if (!IsValidUserPtr(fn_addr) || !IsValidUserPtr(player)) {
        return false;
    }
    if (team != 1U && team != 2U) {
        return false;
    }
    using FnClientSetTeamId = void(__fastcall*)(void*, uint32_t);
#if defined(_WIN32)
    __try {
        auto fn = reinterpret_cast<FnClientSetTeamId>(fn_addr);
        fn(reinterpret_cast<void*>(player), team);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    (void)fn_addr;
    (void)player;
    (void)team;
    return false;
#endif
}

bool SehCallEnterVehicle(uintptr_t fn_addr, uintptr_t player, uintptr_t veh, uint32_t seat_id) noexcept {
    if (!IsValidUserPtr(fn_addr) || !IsValidUserPtr(player) || !IsValidUserPtr(veh) || seat_id >= 16U) {
        return false;
    }
    using FnEnterVehicle = uint8_t(__fastcall*)(void*, void*, uint32_t);
#if defined(_WIN32)
    __try {
        auto fn = reinterpret_cast<FnEnterVehicle>(fn_addr);
        return fn(reinterpret_cast<void*>(player), reinterpret_cast<void*>(veh), seat_id) != 0U;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    (void)fn_addr;
    (void)player;
    (void)veh;
    (void)seat_id;
    return false;
#endif
}

bool SehCallExitVehicle(uintptr_t fn_addr, uintptr_t player) noexcept {
    if (!IsValidUserPtr(fn_addr) || !IsValidUserPtr(player)) {
        return false;
    }
    using FnExitVehicle = uint8_t(__fastcall*)(void*, uint32_t, uint8_t);
#if defined(_WIN32)
    __try {
        auto fn = reinterpret_cast<FnExitVehicle>(fn_addr);
        return fn(reinterpret_cast<void*>(player), 0U, 1U) != 0U;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    (void)fn_addr;
    (void)player;
    return false;
#endif
}

// ============================================================================
// 非阻塞 SRWLOCK RAII 守卫（绝不阻塞游戏主线程）
// ============================================================================
struct TrySrwLockGuard {
    void* lock_slot = nullptr;
    bool  locked    = false;

    explicit TrySrwLockGuard(void** slot) noexcept : lock_slot(slot) {
#if defined(_WIN32)
        if (slot != nullptr) {
            locked = (TryAcquireSRWLockExclusive(reinterpret_cast<PSRWLOCK>(slot)) != 0);
        }
#else
        locked = true;
#endif
    }

    ~TrySrwLockGuard() noexcept {
#if defined(_WIN32)
        if (locked && lock_slot != nullptr) {
            ReleaseSRWLockExclusive(reinterpret_cast<PSRWLOCK>(lock_slot));
        }
#endif
    }

    TrySrwLockGuard(const TrySrwLockGuard&)            = delete;
    TrySrwLockGuard& operator=(const TrySrwLockGuard&) = delete;
};

// ============================================================================
// 实机后端：严格按 JK 报告偏移实现，全量 SEH + 指针校验
// ============================================================================
class LiveP1TeamSupplyBackend final : public IP1TeamSupplyBackend {
public:
    static uintptr_t ResolveBf1Base(uintptr_t bf1bot_base) noexcept {
        if (!IsValidUserPtr(bf1bot_base)) {
            return 0ULL;
        }
        uintptr_t bf1_base = 0ULL;
        if (!SehReadValue(bf1bot_base + Abi().rva_bf1_exe_base, &bf1_base) || !IsValidUserPtr(bf1_base)) {
            return 0ULL;
        }
        return bf1_base;
    }

    uint64_t GetNowTick(uintptr_t bf1bot_base) const noexcept override {
        uint64_t tick = 0ULL;
        if (!IsValidUserPtr(bf1bot_base) || !SehReadValue(bf1bot_base + Abi().rva_global_tick, &tick)) {
            return 0ULL;
        }
        return tick;
    }

    uint64_t GetNowMs() const noexcept override {
#if defined(_WIN32)
        return static_cast<uint64_t>(GetTickCount64());
#else
        return 0ULL;
#endif
    }

    uint32_t GetGameMode(uintptr_t bf1bot_base) const noexcept override {
        uint32_t mode = 0U;
        if (!IsValidUserPtr(bf1bot_base) || !SehReadValue(bf1bot_base + Abi().rva_ops_mode_word, &mode)) {
            return 0U;
        }
        return mode;
    }

    uint8_t GetTransitionFlag(uintptr_t bf1bot_base) const noexcept override {
        uint8_t flag = 1U; // 读取失败时按过渡态保守拒止
        if (!IsValidUserPtr(bf1bot_base) || !SehReadValue(bf1bot_base + Abi().rva_transition_flag, &flag)) {
            return 1U;
        }
        return flag;
    }

    uint32_t GetGeneration(uintptr_t bf1bot_base) const noexcept override {
        uint32_t gen = 0U;
        if (!IsValidUserPtr(bf1bot_base) || !SehReadValue(bf1bot_base + Abi().rva_tick_generation, &gen)) {
            return 0U;
        }
        return gen;
    }

    uintptr_t GetGameContext(uintptr_t bf1bot_base) const noexcept override {
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return 0ULL;
        }
        uintptr_t ctx = 0ULL;
        if (!SehReadValue(bf1_base + OFF_BF1_GAME_CONTEXT_PTR, &ctx) || !IsValidUserPtr(ctx)) {
            return 0ULL;
        }
        return ctx;
    }

    void InvalidateCache() noexcept override {
        cached_local_player_.store(0ULL, std::memory_order_release);
        cached_game_ctx_.store(0ULL, std::memory_order_release);
        cached_gen_.store(0U, std::memory_order_release);
    }

    uintptr_t GetLocalHumanPlayer(uintptr_t bf1bot_base) const noexcept override {
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return 0ULL;
        }
        uint64_t human_uid = 0ULL;
        if (RVA_HUMAN_ONLINE_ID != 0ULL) {
            (void)SehReadValue(bf1bot_base + RVA_HUMAN_ONLINE_ID, &human_uid);
        }
        const uintptr_t sp_vtable = bf1_base + OFF_BF1_SERVER_PLAYER_VTABLE;

        // v0.4 实机反汇编证实 (0x18009DA90):
        // GameContext (BF1+0x39C62E0) -> +0x68 (ServerPlayerManager*) -> +0x2C0 (ServerPlayer*[]), +0x10 (count <= 255)
        // 纯只读扫描、零跨线程引擎函数调用、部署界面/死亡态/存活态均可 100% 稳定拿到人类 ServerPlayer*。
        uintptr_t gctx = 0ULL;
        uintptr_t pmgr = 0ULL;
        uintptr_t arr  = 0ULL;
        uint32_t  cnt  = 0U;
        if (!SehReadValue(bf1_base + OFF_BF1_GAME_CONTEXT_PTR, &gctx) || !IsValidUserPtr(gctx)) {
            cached_local_player_.store(0ULL, std::memory_order_release);
            return 0ULL;
        }
        if (!SehReadValue(gctx + 0x68ULL, &pmgr) || !IsValidUserPtr(pmgr)) {
            cached_local_player_.store(0ULL, std::memory_order_release);
            return 0ULL;
        }
        if (!SehReadValue(pmgr + 0x2C0ULL, &arr) || !IsValidUserPtr(arr)) {
            cached_local_player_.store(0ULL, std::memory_order_release);
            return 0ULL;
        }
        if (!SehReadValue(pmgr + 0x10ULL, &cnt) || cnt == 0U || cnt > 255U) {
            cached_local_player_.store(0ULL, std::memory_order_release);
            return 0ULL;
        }

        const uint32_t cur_gen = GetGeneration(bf1bot_base);
        const uintptr_t cached = cached_local_player_.load(std::memory_order_acquire);
        const uintptr_t c_ctx  = cached_game_ctx_.load(std::memory_order_acquire);
        const uint32_t  c_gen  = cached_gen_.load(std::memory_order_acquire);

        // 跨局 (game_ctx 或 generation 变更) 强制失效旧缓存；命中前必须校验仍在当前 pmgr->players[0..cnt-1] 中
        if (IsValidUserPtr(cached) && c_ctx == gctx && c_gen == cur_gen) {
            bool in_roster = false;
            for (size_t i = 0; i < static_cast<size_t>(cnt); ++i) {
                uintptr_t p = 0ULL;
                if (SehReadValue(arr + i * 8ULL, &p) && p == cached) {
                    in_roster = true;
                    break;
                }
            }
            if (in_roster) {
                uintptr_t vt = 0ULL;
                uint64_t uid = 0ULL;
                if (SehReadValue(cached, &vt) && vt == sp_vtable &&
                    SehReadValue(cached + OFF_CP_UID, &uid) &&
                    (uid >> 32) != 0x42463144ULL &&
                    (human_uid == 0ULL || uid == human_uid)) {
                    return cached;
                }
            }
        }
        if (cached != 0ULL) {
            cached_local_player_.store(0ULL, std::memory_order_release);
        }

        uintptr_t slot0_fallback = 0ULL;
        for (size_t i = 0; i < static_cast<size_t>(cnt); ++i) {
            uintptr_t p = 0ULL;
            if (!SehReadValue(arr + i * 8ULL, &p) || !IsValidUserPtr(p)) {
                continue;
            }
            uintptr_t vt = 0ULL;
            if (!SehReadValue(p, &vt) || vt != sp_vtable) {
                continue;
            }
            uint64_t uid = 0ULL;
            if (!SehReadValue(p + OFF_CP_UID, &uid)) {
                continue;
            }
            if ((uid >> 32) == 0x42463144ULL) {
                continue; // 跳过 "BF1D" 前缀的 Bot
            }
            if (human_uid != 0ULL && uid == human_uid) {
                cached_game_ctx_.store(gctx, std::memory_order_release);
                cached_gen_.store(cur_gen, std::memory_order_release);
                cached_local_player_.store(p, std::memory_order_release);
                return p;
            }
            uint32_t slot_id = 0xFFFFFFFFU;
            if (slot0_fallback == 0ULL && SehReadValue(p + OFF_CP_SLOT_ID, &slot_id) && slot_id == 0U) {
                slot0_fallback = p;
            }
        }
        if (slot0_fallback != 0ULL) {
            cached_game_ctx_.store(gctx, std::memory_order_release);
            cached_gen_.store(cur_gen, std::memory_order_release);
            cached_local_player_.store(slot0_fallback, std::memory_order_release);
        }
        return slot0_fallback;
    }

private:
    mutable std::atomic<uintptr_t> cached_local_player_{0ULL};
    mutable std::atomic<uintptr_t> cached_game_ctx_{0ULL};
    mutable std::atomic<uint32_t>  cached_gen_{0U};
public:

    bool IsLocalHumanPlayer(uintptr_t bf1bot_base, uintptr_t player) const noexcept override {
        if (!IsValidUserPtr(player) || !IsValidUserPtr(bf1bot_base)) {
            return false;
        }
        // 首选精确比对 GetLocalPlayer(0)
        const uintptr_t local_p = GetLocalHumanPlayer(bf1bot_base);
        if (local_p != 0ULL) {
            return (player == local_p);
        }
        // 兜底：若 GetLocalPlayer 不可用，至少核实 UID == RVA_HUMAN_ONLINE_ID 且非 0
        uint64_t human_uid = 0ULL;
        uint64_t p_uid     = 0ULL;
        if (RVA_HUMAN_ONLINE_ID != 0ULL &&
            SehReadValue(bf1bot_base + RVA_HUMAN_ONLINE_ID, &human_uid) && human_uid != 0ULL &&
            SehReadValue(player + OFF_CP_UID, &p_uid)) {
            return (p_uid == human_uid);
        }
        return false;
    }

    bool IsAnyHumanPlayer(uintptr_t bf1bot_base, uintptr_t player) const noexcept override {
        if (!IsValidUserPtr(player) || !IsValidUserPtr(bf1bot_base)) {
            return false;
        }
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return false;
        }
        uintptr_t vt  = 0ULL;
        uint64_t  uid = 0ULL;
        if (!SehReadValue(player, &vt) || vt != (bf1_base + OFF_BF1_SERVER_PLAYER_VTABLE)) {
            return false;
        }
        if (!SehReadValue(player + OFF_CP_UID, &uid) || uid == 0ULL) {
            return false;
        }
        return ((uid >> 32) != 0x42463144ULL); // 排除 "BF1D" 前缀 Bot，放行全服所有联机真人
    }

    uintptr_t ResolvePlayerFromConnection(uintptr_t bf1bot_base, uintptr_t server_conn) const noexcept override {
        if (!IsValidUserPtr(bf1bot_base) || !IsValidUserPtr(server_conn)) {
            return 0ULL;
        }
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return 0ULL;
        }
        uintptr_t player = 0ULL;
        if (!SehCallConnGetPlayer(bf1_base, server_conn, &player)) {
            return 0ULL;
        }
        return IsAnyHumanPlayer(bf1bot_base, player) ? player : 0ULL;
    }

    uint32_t CountTeamHumans(uintptr_t bf1bot_base, uint32_t team) const noexcept override {
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL || (team != 0U && team != 1U && team != 2U)) {
            return 0U;
        }
        const uintptr_t sp_vtable = bf1_base + OFF_BF1_SERVER_PLAYER_VTABLE;
        uintptr_t gctx = 0ULL;
        uintptr_t pmgr = 0ULL;
        uintptr_t arr  = 0ULL;
        uint32_t  cnt  = 0U;
        if (!SehReadValue(bf1_base + OFF_BF1_GAME_CONTEXT_PTR, &gctx) || !IsValidUserPtr(gctx) ||
            !SehReadValue(gctx + 0x68ULL, &pmgr) || !IsValidUserPtr(pmgr) ||
            !SehReadValue(pmgr + 0x2C0ULL, &arr) || !IsValidUserPtr(arr) ||
            !SehReadValue(pmgr + 0x10ULL, &cnt) || cnt == 0U || cnt > 255U) {
            return 0U;
        }
        uint32_t found = 0U;
        for (size_t i = 0; i < static_cast<size_t>(cnt); ++i) {
            uintptr_t p = 0ULL;
            if (!SehReadValue(arr + i * 8ULL, &p) || !IsValidUserPtr(p)) {
                continue;
            }
            uintptr_t vt  = 0ULL;
            uint64_t  uid = 0ULL;
            uint32_t  pt  = 0xFFFFFFFFU;
            if (!SehReadValue(p, &vt) || vt != sp_vtable) {
                continue;
            }
            if (!SehReadValue(p + OFF_CP_UID, &uid) || uid == 0ULL || (uid >> 32) == 0x42463144ULL) {
                continue;
            }
            if (SehReadValue(p + OFF_CP_TEAM, &pt) && pt == team) {
                ++found;
            }
        }
        return found;
    }

    uint32_t ListHumanPlayers(uintptr_t bf1bot_base, uintptr_t* out_players, uint32_t max_count) const noexcept override {
        if (out_players == nullptr || max_count == 0U) {
            return 0U;
        }
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return 0U;
        }
        const uintptr_t sp_vtable = bf1_base + OFF_BF1_SERVER_PLAYER_VTABLE;
        uintptr_t gctx = 0ULL;
        uintptr_t pmgr = 0ULL;
        uintptr_t arr  = 0ULL;
        uint32_t  cnt  = 0U;
        if (!SehReadValue(bf1_base + OFF_BF1_GAME_CONTEXT_PTR, &gctx) || !IsValidUserPtr(gctx) ||
            !SehReadValue(gctx + 0x68ULL, &pmgr) || !IsValidUserPtr(pmgr) ||
            !SehReadValue(pmgr + 0x2C0ULL, &arr) || !IsValidUserPtr(arr) ||
            !SehReadValue(pmgr + 0x10ULL, &cnt) || cnt == 0U || cnt > 255U) {
            return 0U;
        }
        uint32_t out_cnt = 0U;
        for (size_t i = 0; i < static_cast<size_t>(cnt) && out_cnt < max_count; ++i) {
            uintptr_t p = 0ULL;
            if (!SehReadValue(arr + i * 8ULL, &p) || !IsValidUserPtr(p)) {
                continue;
            }
            uintptr_t vt  = 0ULL;
            uint64_t  uid = 0ULL;
            if (!SehReadValue(p, &vt) || vt != sp_vtable) {
                continue;
            }
            if (!SehReadValue(p + OFF_CP_UID, &uid) || uid == 0ULL || (uid >> 32) == 0x42463144ULL) {
                continue;
            }
            out_players[out_cnt++] = p;
        }
        return out_cnt;
    }

    bool ReadSupportTask(uintptr_t task_ptr, SupportTaskSnapshot& out) const noexcept override {
        out = SupportTaskSnapshot{};
        if (!IsValidUserPtr(task_ptr)) {
            return false;
        }
        if (!SehReadValue(task_ptr + OFF_SUP_TASK_TARGET_PLAYER, &out.target_player)) {
            return false;
        }
        if (!SehReadValue(task_ptr + OFF_SUP_TASK_TARGET_SOLDIER, &out.target_soldier)) {
            return false;
        }
        if (!SehReadValue(task_ptr + OFF_SUP_KIND, &out.kind)) {
            return false;
        }
        if (!SehReadValue(task_ptr + OFF_SUP_PHASE, &out.state)) {
            return false;
        }
        if (!SehReadValue(task_ptr + OFF_SUP_TASK_START_TICK, &out.start_tick)) {
            return false;
        }
        return true;
    }

    bool ReadPlayerSnapshot(uintptr_t bf1bot_base, uintptr_t player, P1PlayerSnapshot& out) const noexcept override {
        out = P1PlayerSnapshot{};
        if (!IsValidUserPtr(player)) {
            return false;
        }
        out.player = player;
        if (!SehReadValue(player + OFF_CP_UID, &out.uid)) return false;
        if (!SehReadValue(player + OFF_CP_TEAM, &out.team)) return false;
        if (!SehReadValue(player + OFF_CP_SLOT_ID, &out.player_id)) return false;
        if (!SehReadValue(player + OFF_CP_SOLDIER, &out.corpse_or_entry)) return false;
        if (!SehReadValue(player + OFF_CP_SOLDIER_LIVE, &out.soldier)) return false;
        if (!SehReadValue(player + OFF_CP_ATTACHED_CTRL, &out.attached_ctrl)) return false;
        if (!SehReadValue(player + OFF_CP_DEPLOY_READY + 0U, &out.deploy_ready[0])) return false;
        if (!SehReadValue(player + OFF_CP_DEPLOY_READY + 1U, &out.deploy_ready[1])) return false;
        if (!SehReadValue(player + OFF_CP_DEPLOY_READY + 2U, &out.deploy_ready[2])) return false;

        // 读取小队 ID (BF1+0x3482988 -> sq_off in [0x1DE0, 0x3FFF], player + sq_off + 0x34)
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base != 0ULL) {
            uint32_t sq_off = 0U;
            if (SehReadValue(bf1_base + OFF_BF1_SQUAD_OFF_VAR, &sq_off) &&
                sq_off >= 0x1DE0U && sq_off <= 0x3FFFU) {
                uint32_t sq_id = 0U;
                if (SehReadValue(player + static_cast<uintptr_t>(sq_off) + OFF_SQUAD_ID_REL, &sq_id)) {
                    out.squad_id = sq_id;
                }
            }
        }
        return true;
    }

    uint32_t GetBotCount(uintptr_t bf1bot_base) const noexcept override {
        uint32_t cnt = 0U;
        if (!IsValidUserPtr(bf1bot_base) || !SehReadValue(bf1bot_base + Abi().rva_bot_count, &cnt)) {
            return 0U;
        }
        return (cnt > MAX_P1_BOT_ROSTER) ? MAX_P1_BOT_ROSTER : cnt;
    }

    uint32_t GetNativeBotCap(uintptr_t bf1bot_base) const noexcept override {
        uint32_t cap = 0U;
        if (!IsValidUserPtr(bf1bot_base) || !SehReadValue(bf1bot_base + Abi().rva_native_bot_cap, &cap)) {
            return 0U;
        }
        return (cap > MAX_P1_BOT_ROSTER) ? MAX_P1_BOT_ROSTER : cap;
    }

    uintptr_t GetBotPlayer(uintptr_t bf1bot_base, uint32_t idx) const noexcept override {
        if (!IsValidUserPtr(bf1bot_base) || idx >= MAX_P1_BOT_ROSTER) {
            return 0ULL;
        }
        uintptr_t p = 0ULL;
        if (!SehReadValue(bf1bot_base + Abi().rva_client_player_ptrs + static_cast<uintptr_t>(idx) * 8ULL, &p)) {
            return 0ULL;
        }
        return IsValidUserPtr(p) ? p : 0ULL;
    }

    uint32_t GetBotTeam(uintptr_t bf1bot_base, uint32_t idx) const noexcept override {
        if (!IsValidUserPtr(bf1bot_base) || idx >= MAX_P1_BOT_ROSTER) {
            return 0U;
        }
        uint32_t t = 0U;
        if (!SehReadValue(bf1bot_base + Abi().rva_bot_team_array + static_cast<uintptr_t>(idx) * 4ULL, &t)) {
            return 0U;
        }
        return t;
    }

    bool SetBotTeamSlot(uintptr_t bf1bot_base, uint32_t idx, uint32_t team) noexcept override {
        if (!IsValidUserPtr(bf1bot_base) || idx >= MAX_P1_BOT_ROSTER || (team != 1U && team != 2U)) {
            return false;
        }
        return SehWriteValue(bf1bot_base + Abi().rva_bot_team_array + static_cast<uintptr_t>(idx) * 4ULL, team);
    }

    bool IsSwitchTeamMessage(uintptr_t bf1bot_base, uintptr_t msg_ptr, uint32_t& out_target_team) const noexcept override {
        out_target_team = 0U;
        if (!IsValidUserPtr(msg_ptr)) {
            return false;
        }
        // 热路径先验 +0x08 h_type：非 0xC67D277B 消息 1 次读取即早退，零额外开销
        uint32_t h_type = 0U;
        if (!SehReadValue(msg_ptr + 0x08ULL, &h_type) || h_type != SWITCH_MSG_TYPE_HASH) {
            return false;
        }
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return false;
        }
        uintptr_t vtable = 0ULL;
        uint32_t  h_act  = 0U;
        if (!SehReadValue(msg_ptr + 0x00ULL, &vtable) ||
            !SehReadValue(msg_ptr + 0x0CULL, &h_act)) {
            return false;
        }
        if (vtable != (bf1_base + OFF_BF1_SWITCH_MSG_VTABLE) ||
            h_act != SWITCH_MSG_ACTION_HASH) {
            return false;
        }
        uint32_t target_team = 0U;
        if (!SehReadValue(msg_ptr + OFF_SWITCH_MSG_TARGET_TEAM, &target_team)) {
            return false;
        }
        out_target_team = target_team;
        return true;
    }

    uintptr_t ReadSwitchMsgConnection(uintptr_t msg_ptr) const noexcept override {
        uintptr_t conn = 0ULL;
        if (!IsValidUserPtr(msg_ptr) ||
            !SehReadValue(msg_ptr + OFF_SWITCH_MSG_SERVER_CONN, &conn) ||
            !IsValidUserPtr(conn)) {
            return 0ULL;
        }
        return conn;
    }

    uint32_t GetEngineTeamMaxCap(uintptr_t bf1bot_base, uint32_t team) const noexcept override {
        if (team != 1U && team != 2U) {
            return 0U;
        }
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return 0U;
        }
        // 反汇编 0x1417436A0 实锤：TeamMgr = bf1_base + OFF_BF1_SERVER_PLAYER_MGR (0x3A06CF0)
        // begin = *(TeamMgr + 0x08), end = *(TeamMgr + 0x10), stride = 16B, max_cap = *(uint32_t*)(begin + team*16)
        const uintptr_t tmgr = bf1_base + OFF_BF1_SERVER_PLAYER_MGR;
        uintptr_t arr_begin = 0ULL;
        uintptr_t arr_end   = 0ULL;
        if (!SehReadValue(tmgr + 0x08ULL, &arr_begin) || !IsValidUserPtr(arr_begin) ||
            !SehReadValue(tmgr + 0x10ULL, &arr_end) || arr_end <= arr_begin) {
            return 0U;
        }
        const uintptr_t count = (arr_end - arr_begin) >> 4U;
        if (static_cast<uintptr_t>(team) >= count || count > 32U) {
            return 0U;
        }
        uint32_t max_cap = 0U;
        if (!SehReadValue(arr_begin + static_cast<uintptr_t>(team) * 16ULL, &max_cap)) {
            return 0U;
        }
        return max_cap;
    }

    bool CallSetPlayerTeam(uintptr_t bf1bot_base, uintptr_t player, uint32_t team) noexcept override {
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return false;
        }
        // 对齐 v0.4 (0x18009DE8F) 与 v0.3：直接传入静态 ServerTeamManager 地址 bf1_base + 0x03A06CF0
        if (!SehCallSetPlayerTeam(
                bf1_base + OFF_BF1_FN_SET_PLAYER_TEAM,
                bf1_base + OFF_BF1_SERVER_PLAYER_MGR,
                player,
                team,
                1U)) {
            return false;
        }
        uint32_t actual_team = 0U;
        return SehReadValue(player + OFF_CP_TEAM, &actual_team) && (actual_team == team);
    }

    bool CallSetPlayerTeamForce(uintptr_t bf1bot_base, uintptr_t player, uint32_t team) noexcept override {
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return false;
        }
        if (CallSetPlayerTeam(bf1bot_base, player, team)) {
            return true;
        }
        // 64 人行动模式 (Breakthrough0 TeamCapTable=20) 与 80..128 人自定义服 (TeamCapTable=32)：
        // 在已校验逻辑未满（或已腾位）的前提下，调用 0x141580730 官方 check_capacity=0 分支完成离旧队+改队+全服网络广播！
        if (!SehCallSetPlayerTeam(
                bf1_base + OFF_BF1_FN_SET_PLAYER_TEAM,
                bf1_base + OFF_BF1_SERVER_PLAYER_MGR,
                player,
                team,
                0U)) {
            return false;
        }
        uint32_t actual_team = 0U;
        return SehReadValue(player + OFF_CP_TEAM, &actual_team) && (actual_team == team);
    }

    bool CallSetPlayerSquad(uintptr_t bf1bot_base, uintptr_t player, uint32_t squad_id) noexcept override {
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return false;
        }
        return SehCallSetPlayerSquad(
            bf1_base + OFF_BF1_FN_SET_PLAYER_SQUAD,
            bf1_base + OFF_BF1_SERVER_PLAYER_MGR,
            player,
            squad_id);
    }

    bool CallClientSetTeamId(uintptr_t bf1bot_base, uintptr_t player, uint32_t team) noexcept override {
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return false;
        }
        return SehCallClientSetTeamId(bf1_base + OFF_BF1_FN_CLIENT_SET_TEAM_ID, player, team);
    }

    bool CallSendSwitchTeamResponse(uintptr_t bf1bot_base,
                                    uintptr_t server_conn,
                                    uintptr_t expected_player,
                                    int32_t status_code,
                                    uint32_t final_team) noexcept override {
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return false;
        }
        return SehCallSendSwitchTeamResponse(bf1_base, server_conn, expected_player, status_code, final_team);
    }

    uint32_t ReadPlayerRequestedSeatMask(uintptr_t bf1bot_base, uintptr_t player) const noexcept override {
        // v2.1.3 纯服务端 F1-F8 换座真值读取（0x140D4CBC0 / 0x140CD8580 / 0x140D4BA30 实锤）：
        // 严禁调用 GetAsyncKeyState；直读 ServerPlayer +0x1D10 (EntryInputState) +0x4C8 位图，
        // 兼容本地房主与 -server 独立服全体真人，并按 entryOrderNumber 映射到载具真实 seat_id！
        if (!IsValidUserPtr(player)) {
            return 0U;
        }
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return 0ULL;
        }
        uintptr_t entry_input = 0ULL;
        if (!SehReadValue(player + OFF_CP_ENTRY_INPUT, &entry_input) || !IsValidUserPtr(entry_input)) {
            return 0U;
        }
        const uint32_t fkey_mask = ReadEntryInputFKeyMask(bf1_base, entry_input);
        if (fkey_mask == 0U) {
            return 0U;
        }
        uintptr_t veh = 0ULL;
        (void)SehReadValue(player + OFF_CP_SOLDIER_LIVE, &veh);
        uint32_t seat_mask = 0U;
        for (uint32_t k = 0U; k < 8U; ++k) {
            if ((fkey_mask & (1U << k)) == 0U) {
                continue;
            }
            const uint32_t sid = IsValidUserPtr(veh) ? MapVehicleFKeyToSeatId(veh, k) : k;
            if (sid < 16U) {
                seat_mask |= (1U << sid);
            }
        }
        return seat_mask;
    }

    bool ReadPlayerVehicleSeat(uintptr_t player, uintptr_t& out_veh, uint32_t& out_seat) const noexcept override {
        out_veh  = 0ULL;
        out_seat = 0U;
        if (!IsValidUserPtr(player)) {
            return false;
        }
        uintptr_t soldier = 0ULL;
        uintptr_t veh     = 0ULL;
        uint32_t  seat    = 0U;
        if (!SehReadValue(player + OFF_CP_SOLDIER, &soldier) ||
            !SehReadValue(player + OFF_CP_SOLDIER_LIVE, &veh) ||
            !SehReadValue(player + OFF_CP_ENTRY_ID, &seat)) {
            return false;
        }
        // v2.1.1 反汇编 0x140D48A80 (AttachToEntry) 实锤修复:
        // 寒霜引擎中乘客/敞开炮塔位的 controlledControllable (+0x1D58) 指向 soldier 而非 veh！
        // 彻底删除旧 ctrl != veh 错误拦截，改为交叉核验 VehicleEntity->entries[seat]->occupant (+0xA8) == player，
        // 同时 100% 兼容所有驾驶/副驾/机枪/开放座位并精准过滤上下车动画过渡帧！
        if (!IsValidUserPtr(veh) || veh == soldier || seat >= 16U) {
            return false;
        }
        uintptr_t occupants[16]{};
        uint32_t  seat_count = 0U;
        if (!ReadVehicleSeats(veh, occupants, 16U, seat_count) ||
            seat >= seat_count || occupants[seat] != player) {
            return false;
        }
        out_veh  = veh;
        out_seat = seat;
        return true;
    }

    bool ReadVehicleSeats(uintptr_t veh, uintptr_t* out_occupants, uint32_t max_seats, uint32_t& out_seat_count) const noexcept override {
        out_seat_count = 0U;
        if (!IsValidUserPtr(veh) || out_occupants == nullptr || max_seats == 0U) {
            return false;
        }
        uintptr_t arr_begin = 0ULL;
        uintptr_t arr_end   = 0ULL;
        if (!SehReadValue(veh + OFF_VEH_ENTRY_BEGIN, &arr_begin) ||
            !SehReadValue(veh + OFF_VEH_ENTRY_END, &arr_end) ||
            !IsValidUserPtr(arr_begin) || arr_end <= arr_begin) {
            return false;
        }
        const uintptr_t diff = arr_end - arr_begin;
        if ((diff & 7ULL) != 0ULL) {
            return false;
        }
        uint32_t count = static_cast<uint32_t>(diff / 8ULL);
        if (count == 0U || count > 16U) {
            return false;
        }
        if (count > max_seats) {
            count = max_seats;
        }
        for (uint32_t i = 0U; i < count; ++i) {
            uintptr_t entry = 0ULL;
            uintptr_t occ   = 0ULL;
            if (SehReadValue(arr_begin + static_cast<uintptr_t>(i) * 8ULL, &entry) && IsValidUserPtr(entry)) {
                (void)SehReadValue(entry + OFF_ENTRY_OCCUPANT, &occ);
                if (!IsValidUserPtr(occ)) {
                    occ = 0ULL;
                }
            }
            out_occupants[i] = occ;
        }
        out_seat_count = count;
        return true;
    }

    bool CallEnterVehicle(uintptr_t bf1bot_base, uintptr_t player, uintptr_t veh, uint32_t seat_id) noexcept override {
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return false;
        }
        return SehCallEnterVehicle(bf1_base + OFF_BF1_FN_ENTER_VEHICLE, player, veh, seat_id);
    }

    bool CallExitVehicle(uintptr_t bf1bot_base, uintptr_t player) noexcept override {
        const uintptr_t bf1_base = ResolveBf1Base(bf1bot_base);
        if (bf1_base == 0ULL) {
            return false;
        }
        return SehCallExitVehicle(bf1_base + OFF_BF1_FN_EXIT_VEHICLE, player);
    }

    bool IsSeatForceExitAllowed(uintptr_t veh) const noexcept override {
        if (!IsValidUserPtr(veh)) {
            return false;
        }
        uintptr_t vdata = 0ULL;
        uintptr_t name_ptr = 0ULL;
        if (!SehReadValue(veh + OFF_VEH_ENTITY_DATA, &vdata) || !IsValidUserPtr(vdata) ||
            !SehReadValue(vdata + OFF_VEH_DATA_ASSET_NAME, &name_ptr) || !IsValidUserPtr(name_ptr)) {
            // 读不到资产名时保守拒绝满员强踢（仍允许空座平移），避免误杀巨兽或飞行员
            return false;
        }
        char buf[128]{};
        for (size_t i = 0; i + 1 < sizeof(buf); ++i) {
            char ch = '\0';
            if (!SehReadValue(name_ptr + i, &ch)) {
                return false;
            }
            if (ch == '\0') {
                break;
            }
            buf[i] = (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch;
        }
        // P0-2: 禁止对巨兽（强制下车等于自杀扣票）与飞行器（空中踢飞行员坠机）执行满员 ExitVehicle(force=1)
        static const char* const kNoForceExitSubstrs[] = {
            "airship", "zeppelin", "behemoth", "dreadnought", "armoredtrain", "train_", "char2c",
            "plane", "fighter", "bomber", "albatros", "fokker", "sopwith", "spad",
            "gotha", "caproni", "bristol", "rumpler", "halberstadt", "ilya", "muromets",
            "camel", "airco", "salmson", "hansa", "dr1",
        };
        for (const char* kw : kNoForceExitSubstrs) {
            if (std::strstr(buf, kw) != nullptr) {
                return false;
            }
        }
        return true;
    }
};

LiveP1TeamSupplyBackend& GetLiveP1Backend() noexcept {
    static LiveP1TeamSupplyBackend instance;
    return instance;
}

} // namespace

P1TeamSupplyModule::P1TeamSupplyModule() noexcept {
    backend_ = &GetLiveP1Backend();
#if defined(_WIN32)
    InitializeSRWLock(reinterpret_cast<PSRWLOCK>(&srw_lock_ptr_));
#endif
    Reset();
}

void P1TeamSupplyModule::SetBackend(IP1TeamSupplyBackend* backend) noexcept {
    backend_ = (backend != nullptr) ? backend : &GetLiveP1Backend();
}

void P1TeamSupplyModule::Reset() noexcept {
    active_supply_task_[0].store(0ULL, std::memory_order_release);
    active_supply_task_[1].store(0ULL, std::memory_order_release);
    for (uint32_t i = 0U; i < kMaxHumanSupplyLocks; ++i) {
        human_supply_locks_[i][0].player.store(0ULL, std::memory_order_release);
        human_supply_locks_[i][0].task.store(0ULL, std::memory_order_release);
        human_supply_locks_[i][1].player.store(0ULL, std::memory_order_release);
        human_supply_locks_[i][1].task.store(0ULL, std::memory_order_release);
    }
    last_match_max_bot_cap_.store(0U, std::memory_order_release);
    if (backend_ != nullptr) {
        backend_->InvalidateCache();
    }
    TrySrwLockGuard guard(&srw_lock_ptr_);
    if (guard.locked) {
        admission_             = P1TeamAdmission{};
        ClearAllOpsMemoryUnlocked();
        pending_manual_player_ = 0ULL;
        pending_manual_target_ = 0U;
        team0_since_ms_        = 0ULL;
        for (uint32_t i = 0U; i < kMaxTeam0Trackers; ++i) {
            team0_trackers_[i] = Team0Tracker{};
        }
        human_miss_throttled_   = false;
        last_human_miss_tick_   = 0ULL;
        last_human_miss_ms_     = 0ULL;
        imbalance_since_ms_     = 0ULL;
        last_rebalance_ms_      = 0ULL;
        last_rebalance_bot_cnt_ = 0U;
        for (uint32_t i = 0U; i < kMaxHumanSeatTrackers; ++i) {
            seat_trackers_[i] = HumanSeatTracker{};
        }
    }
}

void P1TeamSupplyModule::OnMapOrRoundReset() noexcept {
    // 1. 立即清空 player_supply 多真人锁槽、旧局上限缓存与本地玩家指针缓存（防止跨局悬空指针与小图上限污染）
    active_supply_task_[0].store(0ULL, std::memory_order_release);
    active_supply_task_[1].store(0ULL, std::memory_order_release);
    for (uint32_t i = 0U; i < kMaxHumanSupplyLocks; ++i) {
        human_supply_locks_[i][0].player.store(0ULL, std::memory_order_release);
        human_supply_locks_[i][0].task.store(0ULL, std::memory_order_release);
        human_supply_locks_[i][1].player.store(0ULL, std::memory_order_release);
        human_supply_locks_[i][1].task.store(0ULL, std::memory_order_release);
    }
    last_match_max_bot_cap_.store(0U, std::memory_order_release);
    if (backend_ != nullptr) {
        backend_->InvalidateCache();
    }

    // 2. 取消任何未完成的满员换边腾位状态，暂留 ops_memory_ 供新局 OnP1TeamFrame 校验 mode==2 && game_ctx 连续性
    TrySrwLockGuard guard(&srw_lock_ptr_);
    if (guard.locked) {
        admission_             = P1TeamAdmission{};
        pending_manual_player_ = 0ULL;
        pending_manual_target_ = 0U;
        team0_since_ms_        = 0ULL;
        for (uint32_t i = 0U; i < kMaxTeam0Trackers; ++i) {
            team0_trackers_[i] = Team0Tracker{};
        }
        human_miss_throttled_   = false;
        last_human_miss_tick_   = 0ULL;
        last_human_miss_ms_     = 0ULL;
        imbalance_since_ms_     = 0ULL;
        last_rebalance_ms_      = 0ULL;
        last_rebalance_bot_cnt_ = 0U;
        for (uint32_t i = 0U; i < kMaxHumanSeatTrackers; ++i) {
            seat_trackers_[i] = HumanSeatTracker{};
        }
    }
}

uintptr_t P1TeamSupplyModule::GetActiveSupplyTask(uint32_t slot) const noexcept {
    if (slot >= 2U) {
        return 0ULL;
    }
    return active_supply_task_[slot].load(std::memory_order_acquire);
}

// ============================================================================
// 功能 A：player_supply（Hook P, Q）— v2.1.0 升级为全服多真人独立送包锁
// ============================================================================
int32_t P1TeamSupplyModule::OnPlayerSupplyEval(void* target_player,
                                               uint32_t kind,
                                               void* target_soldier,
                                               uintptr_t bf1bot_base,
                                               bool enabled) noexcept {
    if (!enabled || backend_ == nullptr || target_player == nullptr) {
        return 0;
    }
    if (kind != 2U && kind != 3U) {
        return 0;
    }
    const uintptr_t tp = reinterpret_cast<uintptr_t>(target_player);
    const uintptr_t ts = reinterpret_cast<uintptr_t>(target_soldier);
    if (!IsValidUserPtr(tp)) {
        return 0;
    }
    if (!backend_->IsAnyHumanPlayer(bf1bot_base, tp)) {
        return 0;
    }

    const uint32_t slot = kind - 2U;
    const uint64_t cur_tick = backend_->GetNowTick(bf1bot_base);
    for (uint32_t i = 0U; i < kMaxHumanSupplyLocks; ++i) {
        const uintptr_t lock_p = human_supply_locks_[i][slot].player.load(std::memory_order_acquire);
        if (lock_p != tp) {
            continue;
        }
        const uintptr_t existing = human_supply_locks_[i][slot].task.load(std::memory_order_acquire);
        if (existing == 0ULL) {
            return 1;
        }
        SupportTaskSnapshot info{};
        if (backend_->ReadSupportTask(existing, info) &&
            info.target_player == tp &&
            info.target_soldier == ts &&
            info.kind == kind &&
            info.state <= 2U) {
            if (cur_tick >= info.start_tick && (cur_tick - info.start_tick) < PLAYER_SUPPLY_LOCK_TICKS) {
                return -1; // 已有 1 名友军正在给该真人送同类包（8s 锁内），其他 Bot 跳过防扎堆
            }
        }
        // 任务已结束/超时/失效：清理本玩家锁槽并放行新 Bot 接手
        uintptr_t expected = existing;
        human_supply_locks_[i][slot].task.compare_exchange_strong(expected, 0ULL, std::memory_order_acq_rel);
        uintptr_t expected_mir = existing;
        active_supply_task_[slot].compare_exchange_strong(expected_mir, 0ULL, std::memory_order_acq_rel);
        return 1;
    }
    return 1; // 该真人尚无活跃送包 Bot，放行并赋予 2x 半径 + -128 插队加权
}

void P1TeamSupplyModule::OnPlayerSupplyBegin(void* task_ptr,
                                             uint32_t bot_index,
                                             uintptr_t bf1bot_base,
                                             bool enabled) noexcept {
    (void)bot_index;
    if (!enabled || backend_ == nullptr || task_ptr == nullptr) {
        return;
    }
    const uintptr_t tp = reinterpret_cast<uintptr_t>(task_ptr);
    if (!IsValidUserPtr(tp)) {
        return;
    }
    SupportTaskSnapshot info{};
    if (!backend_->ReadSupportTask(tp, info)) {
        return;
    }
    if ((info.kind == 2U || info.kind == 3U) &&
        backend_->IsAnyHumanPlayer(bf1bot_base, info.target_player)) {
        const uint32_t slot = info.kind - 2U;
        const uint64_t cur_tick = backend_->GetNowTick(bf1bot_base);
        int32_t free_idx  = -1;
        int32_t stale_idx = -1;
        for (uint32_t i = 0U; i < kMaxHumanSupplyLocks; ++i) {
            const uintptr_t lp = human_supply_locks_[i][slot].player.load(std::memory_order_acquire);
            if (lp == info.target_player) {
                human_supply_locks_[i][slot].task.store(tp, std::memory_order_release);
                active_supply_task_[slot].store(tp, std::memory_order_release);
                return;
            }
            if (lp == 0ULL && free_idx < 0) {
                free_idx = static_cast<int32_t>(i);
            } else if (stale_idx < 0) {
                const uintptr_t lt = human_supply_locks_[i][slot].task.load(std::memory_order_acquire);
                SupportTaskSnapshot chk{};
                const bool alive = (lt != 0ULL) &&
                                   backend_->ReadSupportTask(lt, chk) &&
                                   chk.kind == info.kind &&
                                   chk.state <= 2U &&
                                   cur_tick >= chk.start_tick &&
                                   (cur_tick - chk.start_tick) < PLAYER_SUPPLY_LOCK_TICKS;
                if (!alive) {
                    stale_idx = static_cast<int32_t>(i);
                }
            }
        }
        const int32_t dst = (free_idx >= 0) ? free_idx : ((stale_idx >= 0) ? stale_idx : 0);
        human_supply_locks_[dst][slot].player.store(info.target_player, std::memory_order_release);
        human_supply_locks_[dst][slot].task.store(tp, std::memory_order_release);
        active_supply_task_[slot].store(tp, std::memory_order_release);
    }
}

// ============================================================================
// 功能 B：p1_team（精简 5 钩：R, S, T, U, V）
// ============================================================================
bool P1TeamSupplyModule::IsDeployScreenReady(const P1PlayerSnapshot& snap) noexcept {
    return (snap.corpse_or_entry == 0ULL) &&
           (snap.soldier == 0ULL) &&
           (snap.attached_ctrl == 0ULL) &&
           (snap.deploy_ready[0] != 0U) &&
           (snap.deploy_ready[1] != 0U) &&
           (snap.deploy_ready[2] != 0U);
}

uint32_t P1TeamSupplyModule::ComputeTeamCap(uintptr_t bf1bot_base, uint32_t bot_count) const noexcept {
    if (backend_ == nullptr) {
        return 0U;
    }
    const uint32_t native_cap = backend_->GetNativeBotCap(bf1bot_base);
    const uint32_t match_cap  = last_match_max_bot_cap_.load(std::memory_order_relaxed);
    // v0.4 兼容 !setbot 255：native_cap 可能被设为 254/255，需与本局真实 max_cap_ecx (如 63/39/23) 取 min
    uint32_t eff_cap = native_cap;
    if (match_cap >= 2U && match_cap <= MAX_P1_BOT_ROSTER) {
        eff_cap = (eff_cap >= 2U) ? ((eff_cap < match_cap) ? eff_cap : match_cap) : match_cap;
    }
    // 若 eff_cap 低于当前实存 bot_count（如未初始化或偶发偏小），按实存人数兜底，避免误压低单队容量
    if (bot_count > eff_cap && bot_count <= MAX_P1_BOT_ROSTER) {
        eff_cap = bot_count;
    }
    // 多人独立服务器：实数双边真人总数，防止 8 真人 + 56 Bot 的 64 人服误算出 total_slots=57 -> team_cap=29
    const uint32_t humans_t1   = backend_->CountTeamHumans(bf1bot_base, 1U);
    const uint32_t humans_t2   = backend_->CountTeamHumans(bf1bot_base, 2U);
    const uint32_t human_slots = ((humans_t1 + humans_t2) > 1U) ? (humans_t1 + humans_t2) : 1U;

    const uint32_t slots_from_cap  = (eff_cap >= 2U) ? (eff_cap + 1U) : (bot_count + 1U);
    const uint32_t slots_from_live = bot_count + human_slots;
    const uint32_t total_slots     = (slots_from_live > slots_from_cap) ? slots_from_live : slots_from_cap;
    if (total_slots < 2U) {
        return 0U;
    }
    // 向上取整 (total_slots + 1) / 2：
    // 64 人局 (1+63 或 8+56) -> total_slots=64 -> team_cap=32；
    // 40 人行动 (1+39 或 4+36) -> total_slots=40 -> team_cap=20
    return (total_slots + 1U) / 2U;
}

uint32_t P1TeamSupplyModule::CountTeamBots(uintptr_t bf1bot_base, uint32_t team, uint32_t bot_count) const noexcept {
    if (backend_ == nullptr || (team != 1U && team != 2U)) {
        return 0U;
    }
    const uint32_t n = (bot_count > MAX_P1_BOT_ROSTER) ? MAX_P1_BOT_ROSTER : bot_count;
    uint32_t cnt = 0U;
    for (uint32_t i = 0U; i < n; ++i) {
        if (backend_->GetBotTeam(bf1bot_base, i) == team) {
            ++cnt;
        }
    }
    return cnt;
}

uint32_t P1TeamSupplyModule::CountTeamPlayers(uintptr_t bf1bot_base, uint32_t team, uint32_t bot_count, uint32_t human_team) const noexcept {
    if (team != 1U && team != 2U) {
        return 0U;
    }
    uint32_t cnt = CountTeamBots(bf1bot_base, team, bot_count);
    if (backend_ != nullptr) {
        const uint32_t h1 = backend_->CountTeamHumans(bf1bot_base, 1U);
        const uint32_t h2 = backend_->CountTeamHumans(bf1bot_base, 2U);
        if ((h1 + h2) > 0U) {
            cnt += (team == 1U) ? h1 : h2;
            return cnt;
        }
    }
    // 兼容未覆写 CountTeamHumans 的离线单人 Mock
    if (human_team == team) {
        ++cnt;
    }
    return cnt;
}

bool P1TeamSupplyModule::IsTargetTeamFull(uintptr_t bf1bot_base, uint32_t target_team, uint32_t bot_count, uint32_t human_team) const noexcept {
    if (backend_ == nullptr || (target_team != 1U && target_team != 2U)) {
        return false;
    }
    const uint32_t team_cap = ComputeTeamCap(bf1bot_base, bot_count);
    if (team_cap == 0U) {
        return false;
    }
    const uint32_t cur_team_players = CountTeamPlayers(bf1bot_base, target_team, bot_count, human_team);
    return (cur_team_players >= team_cap);
}

bool P1TeamSupplyModule::RebalanceOverflowBotUnlocked(uintptr_t bf1bot_base,
                                                      uint32_t over_team,
                                                      uint32_t under_team,
                                                      uint32_t bot_cnt,
                                                      bool allow_alive_fallback) noexcept {
    if (backend_ == nullptr || bot_cnt == 0U ||
        (over_team != 1U && over_team != 2U) ||
        (under_team != 1U && under_team != 2U) ||
        over_team == under_team) {
        return false;
    }
    const uint32_t lim = (bot_cnt < MAX_P1_BOT_ROSTER) ? bot_cnt : MAX_P1_BOT_ROSTER;
    uint32_t dead_idx     = MAX_P1_BOT_ROSTER;
    uint32_t foot_idx     = MAX_P1_BOT_ROSTER;
    for (uint32_t i = 0U; i < lim; ++i) {
        if (backend_->GetBotTeam(bf1bot_base, i) != over_team) {
            continue;
        }
        const uintptr_t bp = backend_->GetBotPlayer(bf1bot_base, i);
        if (bp == 0ULL) {
            continue;
        }
        P1PlayerSnapshot bsnap{};
        if (!backend_->ReadPlayerSnapshot(bf1bot_base, bp, bsnap)) {
            continue;
        }
        // 严禁把真人或车内 Bot 拉去换边
        if ((bsnap.uid >> 32) != 0x42463144ULL) {
            continue;
        }
        uintptr_t bv = 0ULL;
        uint32_t  bs = 0U;
        if (backend_->ReadPlayerVehicleSeat(bp, bv, bs) && bv != 0ULL) {
            continue;
        }
        if (bsnap.soldier == 0ULL && bsnap.attached_ctrl == 0ULL) {
            dead_idx = i;
            break; // 首选未部署/已阵亡 Bot，零打断战场体验
        }
        if (foot_idx >= MAX_P1_BOT_ROSTER) {
            foot_idx = i;
        }
    }
    const uint32_t victim_idx = (dead_idx < lim) ? dead_idx : (allow_alive_fallback ? foot_idx : MAX_P1_BOT_ROSTER);
    if (victim_idx >= lim) {
        return false;
    }
    const uintptr_t bp = backend_->GetBotPlayer(bf1bot_base, victim_idx);
    if (bp == 0ULL) {
        return false;
    }
    // 统一走 CallSetPlayerTeamForce (check_capacity=0)，完整兼容 64 人行动 (TeamCapTable=20) 与 -server 联机广播
    if (!backend_->CallSetPlayerTeamForce(bf1bot_base, bp, under_team)) {
        backend_->CallClientSetTeamId(bf1bot_base, bp, under_team);
    }
    backend_->SetBotTeamSlot(bf1bot_base, victim_idx, under_team);
    return true;
}

void P1TeamSupplyModule::ClearAdmissionUnlocked() noexcept {
    admission_ = P1TeamAdmission{};
}

void P1TeamSupplyModule::SaveOpsMemoryUnlocked(uint64_t player_uid,
                                               uintptr_t game_ctx,
                                               uint32_t generation,
                                               uint32_t team) noexcept {
    if (player_uid == 0ULL || (team != 1U && team != 2U)) {
        return;
    }
    // 保留单槽 ops_memory_ 镜像以 100% 兼容 GetOpsMemory() 观测与单测
    ops_memory_.player_uid      = player_uid;
    ops_memory_.game_ctx        = game_ctx;
    ops_memory_.generation      = generation;
    ops_memory_.team            = team;
    ops_memory_.next_restore_ms = 0ULL;

    int32_t free_idx = -1;
    for (uint32_t i = 0U; i < kMaxMultiHumanOpsMem; ++i) {
        if (multi_ops_memory_[i].player_uid == player_uid) {
            multi_ops_memory_[i] = ops_memory_;
            return;
        }
        if (multi_ops_memory_[i].player_uid == 0ULL && free_idx < 0) {
            free_idx = static_cast<int32_t>(i);
        }
    }
    const uint32_t dst = (free_idx >= 0) ? static_cast<uint32_t>(free_idx) : 0U;
    multi_ops_memory_[dst] = ops_memory_;
}

P1OpsMemory* P1TeamSupplyModule::FindOpsMemoryUnlocked(uint64_t player_uid) noexcept {
    if (player_uid == 0ULL) {
        return nullptr;
    }
    for (uint32_t i = 0U; i < kMaxMultiHumanOpsMem; ++i) {
        if (multi_ops_memory_[i].player_uid == player_uid &&
            (multi_ops_memory_[i].team == 1U || multi_ops_memory_[i].team == 2U)) {
            return &multi_ops_memory_[i];
        }
    }
    if (ops_memory_.player_uid == player_uid &&
        (ops_memory_.team == 1U || ops_memory_.team == 2U)) {
        return &ops_memory_;
    }
    return nullptr;
}

void P1TeamSupplyModule::ClearAllOpsMemoryUnlocked() noexcept {
    ops_memory_ = P1OpsMemory{};
    for (uint32_t i = 0U; i < kMaxMultiHumanOpsMem; ++i) {
        multi_ops_memory_[i] = P1OpsMemory{};
    }
}

uint8_t P1TeamSupplyModule::OnP1SwitchCapture(void* r15_ctx,
                                              void* msg_ptr,
                                              void* out_buf,
                                              uint8_t orig_ret,
                                              uintptr_t bf1bot_base,
                                              bool enabled) noexcept {
    (void)r15_ctx;
    (void)out_buf;
    if (!enabled || backend_ == nullptr || msg_ptr == nullptr) {
        return orig_ret;
    }
    if (backend_->GetTransitionFlag(bf1bot_base) != 0U) {
        return orig_ret;
    }

    uint32_t req_team = 0U;
    if (!backend_->IsSwitchTeamMessage(bf1bot_base, reinterpret_cast<uintptr_t>(msg_ptr), req_team)) {
        return orig_ret;
    }

    const uintptr_t server_conn = backend_->ReadSwitchMsgConnection(reinterpret_cast<uintptr_t>(msg_ptr));
    // 多人独立服务器核心修复：优先通过消息携带的 server_conn 精确解析发起换边的玩家，严禁误操作房主或其它玩家！
    uintptr_t req_player = 0ULL;
    if (server_conn != 0ULL) {
        req_player = backend_->ResolvePlayerFromConnection(bf1bot_base, server_conn);
    }
    if (req_player == 0ULL) {
        req_player = backend_->GetLocalHumanPlayer(bf1bot_base);
    }
    if (req_player == 0ULL) {
        return orig_ret;
    }
    P1PlayerSnapshot snap{};
    if (!backend_->ReadPlayerSnapshot(bf1bot_base, req_player, snap)) {
        return orig_ret;
    }
    if (req_team == 0U) {
        req_team = (snap.team == 1U) ? 2U : ((snap.team == 2U) ? 1U : 0U);
    }
    if ((req_team != 1U && req_team != 2U) || req_team == snap.team) {
        return orig_ret;
    }

    TrySrwLockGuard guard(&srw_lock_ptr_);
    if (!guard.locked) {
        return orig_ret;
    }

    const uint32_t  bot_count = backend_->GetBotCount(bf1bot_base);
    const uint32_t  mode      = backend_->GetGameMode(bf1bot_base);
    const uint32_t  cur_gen   = backend_->GetGeneration(bf1bot_base);
    const uintptr_t cur_ctx   = backend_->GetGameContext(bf1bot_base);
    const uint64_t  now_ms    = backend_->GetNowMs();

    const bool     logical_full       = IsTargetTeamFull(bf1bot_base, req_team, bot_count, snap.team);
    const uint32_t engine_team_cap    = backend_->GetEngineTeamMaxCap(bf1bot_base, req_team);
    const uint32_t target_live_cnt    = CountTeamPlayers(bf1bot_base, req_team, bot_count, snap.team);
    const bool     engine_cap_blocked = (engine_team_cap > 0U && target_live_cnt >= engine_team_cap);

    if (!logical_full && !engine_cap_blocked) {
        // 目标队逻辑未满且未触及引擎 TeamCapTable 上限：走原版 0x18009DD30 换边与回包；若刚好仅缺 1 名末尾 Bot（如刚裁剪成 62），将空槽预置为玩家离队的原阵营保持 32v32
        const uint32_t team_cap = ComputeTeamCap(bf1bot_base, bot_count);
        const uint32_t total_live_humans =
            backend_->CountTeamHumans(bf1bot_base, 1U) + backend_->CountTeamHumans(bf1bot_base, 2U);
        const uint32_t human_cnt = (total_live_humans > 1U) ? total_live_humans : 1U;
        if (team_cap > 0U && bot_count < MAX_P1_BOT_ROSTER && (bot_count + human_cnt + 1U) >= (team_cap * 2U)) {
            (void)backend_->SetBotTeamSlot(bf1bot_base, bot_count, snap.team);
        }
        pending_manual_player_ = req_player;
        pending_manual_target_ = req_team;
        return orig_ret;
    }

    // 多人并发防覆盖保护：若另一位玩家正在满员腾位窗口内，严禁覆盖其 admission_（否则前一位玩家收不到回包会锁死 UI）
    if (admission_.evict_active &&
        admission_.player != req_player &&
        now_ms < admission_.deadline_ms &&
        cur_ctx == admission_.game_ctx &&
        cur_gen == admission_.generation) {
        return orig_ret;
    }

    // 目标队逻辑已满（需踢 1 Bot 腾位）或目标队逻辑未满但超过引擎 TeamCapTable（如 64 人行动模式 31>=20，无需踢人直接走 check_capacity=0）：
    // 返回 2 供 Hook U 吞掉原版“队伍已满”拒绝（异步完成后由 Hook R 回发 SwitchTeamResponse）
    admission_                     = P1TeamAdmission{};
    admission_.player              = req_player;
    admission_.player_uid          = snap.uid;
    admission_.server_conn         = server_conn;
    admission_.game_ctx            = cur_ctx;
    admission_.generation          = cur_gen;
    admission_.from_team           = snap.team;
    admission_.to_team             = req_team;
    admission_.need_evict          = logical_full;
    admission_.evict_target_bots   = (logical_full && bot_count > 0U) ? (bot_count - 1U) : bot_count;
    admission_.retries             = 0U;
    admission_.saved_squad         = snap.squad_id;
    admission_.deadline_ms         = now_ms + 5000ULL;
    admission_.next_try_ms         = 0ULL;
    admission_.last_evict_tick     = 0ULL;
    admission_.manual              = true;
    admission_.evict_active        = true;
    admission_.squad_fallback_done = false;
    pending_manual_player_         = 0ULL;
    pending_manual_target_         = 0U;

    if (mode == 2U) {
        SaveOpsMemoryUnlocked(snap.uid, cur_ctx, cur_gen, req_team);
    }
    return 2U;
}

uint32_t P1TeamSupplyModule::OnP1BotCap(uint32_t orig_r12d,
                                        uint32_t max_cap_ecx,
                                        uintptr_t bf1bot_base,
                                        bool enabled) noexcept {
    if (max_cap_ecx >= 2U && max_cap_ecx <= MAX_P1_BOT_ROSTER) {
        last_match_max_bot_cap_.store(max_cap_ecx, std::memory_order_relaxed);
    }
    if (!enabled || backend_ == nullptr) {
        return orig_r12d;
    }
    if (backend_->GetTransitionFlag(bf1bot_base) != 0U) {
        return orig_r12d;
    }

    TrySrwLockGuard guard(&srw_lock_ptr_);
    if (!guard.locked || !admission_.evict_active || !admission_.need_evict) {
        return orig_r12d;
    }

    const uint64_t now_ms  = backend_->GetNowMs();
    const uintptr_t cur_ctx = backend_->GetGameContext(bf1bot_base);
    const uint32_t cur_gen = backend_->GetGeneration(bf1bot_base);
    if (now_ms >= admission_.deadline_ms ||
        cur_ctx != admission_.game_ctx ||
        cur_gen != admission_.generation) {
        // 交由主线程 OnP1TeamFrame 统一回发超时响应并清理 admission_，防止提前抹除 server_conn 锁死前端 UI
        return orig_r12d;
    }

    const uint32_t bot_count = backend_->GetBotCount(bf1bot_base);
    if (bot_count == 0U || bot_count > MAX_P1_BOT_ROSTER) {
        return orig_r12d;
    }

    // 若玩家已完成换边，在解除人数裁剪前将空出的队尾槽设为原阵营 from_team，确保 bf1bot 补刷回 32v32
    P1PlayerSnapshot local_snap{};
    if (backend_->ReadPlayerSnapshot(bf1bot_base, admission_.player, local_snap) &&
        local_snap.team == admission_.to_team) {
        const uint32_t fallback_from = (admission_.from_team == 1U || admission_.from_team == 2U)
                                           ? admission_.from_team
                                           : ((admission_.to_team == 1U) ? 2U : 1U);
        if (admission_.evict_target_bots < MAX_P1_BOT_ROSTER) {
            (void)backend_->SetBotTeamSlot(bf1bot_base, admission_.evict_target_bots, fallback_from);
        }
        return orig_r12d;
    }

    // 目标队仍满员时：每 30 tick 把目标队 1 名 Bot（优先未复活/已阵亡）与末尾 Bot 互换阵营，再返回 bot_count - 1
    if (IsTargetTeamFull(bf1bot_base, admission_.to_team, bot_count, local_snap.team)) {
        const uint64_t cur_tick = backend_->GetNowTick(bf1bot_base);
        const bool can_evict = (admission_.last_evict_tick == 0ULL) ||
                               (cur_tick < admission_.last_evict_tick) ||
                               ((cur_tick - admission_.last_evict_tick) >= 30ULL);
        if (can_evict) {
            uint32_t victim_idx   = MAX_P1_BOT_ROSTER;
            uint32_t fallback_idx = MAX_P1_BOT_ROSTER;
            for (uint32_t i = 0U; i < bot_count; ++i) {
                if (backend_->GetBotTeam(bf1bot_base, i) != admission_.to_team) {
                    continue;
                }
                fallback_idx = i;
                const uintptr_t bp = backend_->GetBotPlayer(bf1bot_base, i);
                if (bp != 0ULL) {
                    P1PlayerSnapshot bsnap{};
                    if (backend_->ReadPlayerSnapshot(bf1bot_base, bp, bsnap) &&
                        bsnap.soldier == 0ULL && bsnap.attached_ctrl == 0ULL) {
                        victim_idx = i;
                        break; // 优先选择未复活/已阵亡 Bot，零打断战场体验
                    }
                }
            }
            if (victim_idx >= bot_count) {
                victim_idx = fallback_idx;
            }
            if (victim_idx < bot_count) {
                const uint32_t last_idx = bot_count - 1U;
                if (victim_idx != last_idx) {
                    const uint32_t last_team = backend_->GetBotTeam(bf1bot_base, last_idx);
                    if (last_team == 1U || last_team == 2U) {
                        const uintptr_t victim_p = backend_->GetBotPlayer(bf1bot_base, victim_idx);
                        const uintptr_t last_p   = backend_->GetBotPlayer(bf1bot_base, last_idx);
                        if (victim_p != 0ULL && last_p != 0ULL && last_team != admission_.to_team) {
                            // 对齐 v0.3: 交换阵营让末尾 Bot 归属 to_team，保持裁剪前数组与引擎真值 100% 一致
                            backend_->CallClientSetTeamId(bf1bot_base, victim_p, last_team);
                            backend_->SetBotTeamSlot(bf1bot_base, victim_idx, last_team);
                            backend_->CallClientSetTeamId(bf1bot_base, last_p, admission_.to_team);
                            backend_->SetBotTeamSlot(bf1bot_base, last_idx, admission_.to_team);
                        }
                    }
                }
                admission_.last_evict_tick   = cur_tick;
                admission_.evict_target_bots = bot_count - 1U;
            }
        }
    }

    uint32_t ret = orig_r12d;
    if (admission_.evict_target_bots < ret) {
        ret = admission_.evict_target_bots;
    }
    if (max_cap_ecx < ret) {
        ret = max_cap_ecx;
    }
    return ret;
}

void P1TeamSupplyModule::TickVehicleSeatYieldUnlocked(uintptr_t bf1bot_base,
                                                      const uintptr_t* human_list,
                                                      uint32_t human_cnt,
                                                      uint64_t now_ms) noexcept {
    if (backend_ == nullptr || human_list == nullptr || human_cnt == 0U) {
        return;
    }
    // 1. 清理已离服/不在本帧真人名单内的追踪槽
    for (uint32_t t = 0U; t < kMaxHumanSeatTrackers; ++t) {
        if (seat_trackers_[t].player == 0ULL) {
            continue;
        }
        bool present = false;
        for (uint32_t h = 0U; h < human_cnt; ++h) {
            if (human_list[h] == seat_trackers_[t].player) {
                present = true;
                break;
            }
        }
        if (!present) {
            seat_trackers_[t] = HumanSeatTracker{};
        }
    }

    auto clear_pending = [](HumanSeatTracker& trk) noexcept {
        trk.pending_active = false;
        trk.pending_veh    = 0ULL;
        trk.target_seat    = 0U;
        trk.human_old_seat = 0U;
        trk.bot_occ        = 0ULL;
        trk.bot_team       = 0U;
        trk.bot_exited     = false;
        trk.deadline_ms    = 0ULL;
    };

    // BLOCKER-02 防护：跨帧回塞/回滚裸 ServerPlayer* 前强制三步验活+验在册+验未乘他车，彻底根除 UAF 与死尸塞车！
    auto is_bot_in_roster_and_alive = [&](uintptr_t bot_p, uint32_t expected_team) noexcept -> bool {
        if (bot_p == 0ULL || (expected_team != 1U && expected_team != 2U)) {
            return false;
        }
        const uint32_t bcnt = backend_->GetBotCount(bf1bot_base);
        const uint32_t lim  = (bcnt < MAX_P1_BOT_ROSTER) ? bcnt : MAX_P1_BOT_ROSTER;
        bool in_roster = false;
        for (uint32_t bi = 0U; bi < lim; ++bi) {
            if (backend_->GetBotPlayer(bf1bot_base, bi) == bot_p) {
                in_roster = true;
                break;
            }
        }
        if (!in_roster) {
            return false;
        }
        P1PlayerSnapshot bsnap{};
        if (!backend_->ReadPlayerSnapshot(bf1bot_base, bot_p, bsnap)) {
            return false;
        }
        return (bsnap.uid >> 32) == 0x42463144ULL && bsnap.team == expected_team && bsnap.soldier != 0ULL;
    };

    auto is_bot_eligible_for_reenter = [&](uintptr_t bot_p, uint32_t expected_team) noexcept -> bool {
        if (!is_bot_in_roster_and_alive(bot_p, expected_team)) {
            return false;
        }
        uintptr_t other_v = 0ULL;
        uint32_t  other_s = 0U;
        if (backend_->ReadPlayerVehicleSeat(bot_p, other_v, other_s) && other_v != 0ULL) {
            return false;
        }
        return true;
    };

    // 无人驾驶自动补位：当真人离开 0 号驾驶位（下车或主动换去炮手位）时，立即把车内同队存活 Bot 顺位提拔到 0 号位接管驾驶
    auto try_promote_passenger_to_driver = [&](uintptr_t veh, uint32_t expected_team) noexcept -> bool {
        if (veh == 0ULL || (expected_team != 1U && expected_team != 2U)) {
            return false;
        }
        uintptr_t occ_arr[16]{};
        uint32_t  sc = 0U;
        if (!backend_->ReadVehicleSeats(veh, occ_arr, 16U, sc) || sc < 2U || occ_arr[0] != 0ULL) {
            return false;
        }
        // 若另一名真人正在接管该车 0 号位，绝不抢座
        for (uint32_t t = 0U; t < kMaxHumanSeatTrackers; ++t) {
            if (seat_trackers_[t].pending_active &&
                seat_trackers_[t].pending_veh == veh &&
                seat_trackers_[t].target_seat == 0U) {
                return false;
            }
        }
        for (uint32_t s = 1U; s < sc; ++s) {
            const uintptr_t cand = occ_arr[s];
            if (cand == 0ULL) {
                continue;
            }
            if (!is_bot_in_roster_and_alive(cand, expected_team)) {
                continue;
            }
            if (backend_->CallEnterVehicle(bf1bot_base, cand, veh, 0U)) {
                return true;
            }
        }
        return false;
    };

    // 2. 逐真人推进独立让座状态机（同帧原子换座消除 misaka +0x18C428 空驾驶位跳车 + 离座自动补驾；兼容主机与 -server 全服 64 真人）
    for (uint32_t h = 0U; h < human_cnt; ++h) {
        const uintptr_t hp = human_list[h];
        if (hp == 0ULL) {
            continue;
        }
        int32_t tidx     = -1;
        int32_t free_idx = -1;
        for (uint32_t t = 0U; t < kMaxHumanSeatTrackers; ++t) {
            if (seat_trackers_[t].player == hp) {
                tidx = static_cast<int32_t>(t);
                break;
            }
            if (seat_trackers_[t].player == 0ULL && free_idx < 0) {
                free_idx = static_cast<int32_t>(t);
            }
        }
        if (tidx < 0) {
            if (free_idx < 0) {
                continue;
            }
            tidx = free_idx;
            seat_trackers_[tidx] = HumanSeatTracker{};
            seat_trackers_[tidx].player = hp;
        }
        HumanSeatTracker& trk = seat_trackers_[tidx];

        uintptr_t cur_veh  = 0ULL;
        uint32_t  cur_seat = 0U;
        const bool in_veh = backend_->ReadPlayerVehicleSeat(hp, cur_veh, cur_seat) && (cur_veh != 0ULL);

        // 推进“真人刚离 0 号驾驶位”的 3 秒自动补驾观察窗
        if (trk.vacated_veh != 0ULL) {
            if ((in_veh && cur_veh == trk.vacated_veh && cur_seat == 0U) || now_ms >= trk.vacated_until_ms) {
                trk.vacated_veh      = 0ULL;
                trk.vacated_team     = 0U;
                trk.vacated_until_ms = 0ULL;
            } else if (try_promote_passenger_to_driver(trk.vacated_veh, trk.vacated_team)) {
                trk.vacated_veh      = 0ULL;
                trk.vacated_team     = 0U;
                trk.vacated_until_ms = 0ULL;
            }
        }

        // ---- 阶段 B：跨帧兜底确认 / 补塞 / 失败回滚（仅当同帧 EnterVehicle 延迟或补塞未即时生效时进入） ----
        if (trk.pending_active) {
            uintptr_t occupants[16]{};
            uint32_t  seat_count = 0U;
            const bool seats_ok = (trk.pending_veh != 0ULL) &&
                                  backend_->ReadVehicleSeats(trk.pending_veh, occupants, 16U, seat_count);
            if (!in_veh || cur_veh != trk.pending_veh || !seats_ok || trk.target_seat >= seat_count) {
                if (trk.bot_exited && seats_ok && trk.target_seat < seat_count &&
                    occupants[trk.target_seat] == 0ULL &&
                    is_bot_eligible_for_reenter(trk.bot_occ, trk.bot_team)) {
                    (void)backend_->CallEnterVehicle(bf1bot_base, trk.bot_occ, trk.pending_veh, trk.target_seat);
                }
                clear_pending(trk);
                trk.last_veh  = in_veh ? cur_veh : 0ULL;
                trk.last_seat = in_veh ? cur_seat : 0xFFFFFFFFU;
                continue;
            }
            if (cur_seat == trk.target_seat) {
                if (trk.bot_exited && trk.human_old_seat < seat_count &&
                    occupants[trk.human_old_seat] == 0ULL &&
                    is_bot_eligible_for_reenter(trk.bot_occ, trk.bot_team)) {
                    (void)backend_->CallEnterVehicle(bf1bot_base, trk.bot_occ, trk.pending_veh, trk.human_old_seat);
                }
                clear_pending(trk);
                trk.last_veh       = cur_veh;
                trk.last_seat      = cur_seat;
                trk.cooldown_until = now_ms + 250ULL;
                continue;
            }
            if (now_ms >= trk.deadline_ms) {
                if (trk.bot_exited && occupants[trk.target_seat] == 0ULL &&
                    is_bot_eligible_for_reenter(trk.bot_occ, trk.bot_team)) {
                    (void)backend_->CallEnterVehicle(bf1bot_base, trk.bot_occ, trk.pending_veh, trk.target_seat);
                }
                clear_pending(trk);
                trk.last_veh       = cur_veh;
                trk.last_seat      = cur_seat;
                trk.cooldown_until = now_ms + 800ULL;
                continue;
            }
            if (occupants[trk.target_seat] == 0ULL) {
                const bool human_entered = backend_->CallEnterVehicle(bf1bot_base, hp, trk.pending_veh, trk.target_seat);
                if (human_entered) {
                    if (trk.bot_exited && trk.human_old_seat < seat_count &&
                        is_bot_eligible_for_reenter(trk.bot_occ, trk.bot_team)) {
                        (void)backend_->CallEnterVehicle(bf1bot_base, trk.bot_occ, trk.pending_veh, trk.human_old_seat);
                    }
                    trk.last_veh       = cur_veh;
                    trk.last_seat      = trk.target_seat;
                    trk.cooldown_until = now_ms + 250ULL;
                } else {
                    if (trk.bot_exited && is_bot_eligible_for_reenter(trk.bot_occ, trk.bot_team)) {
                        (void)backend_->CallEnterVehicle(bf1bot_base, trk.bot_occ, trk.pending_veh, trk.target_seat);
                    }
                    trk.last_veh       = cur_veh;
                    trk.last_seat      = cur_seat;
                    trk.cooldown_until = now_ms + 800ULL;
                }
                clear_pending(trk);
            }
            continue;
        }

        const uintptr_t prev_veh  = trk.last_veh;
        const uint32_t  prev_seat = trk.last_seat;

        // 检测真人离开 0 号驾驶位（下车 / 主动切去炮手位）-> 同帧立刻把车内同队 Bot 顺位提拔进 0 号位，防坦克瘫痪与乘客跳车！
        const bool left_driver_seat =
            (prev_veh != 0ULL && prev_seat == 0U) &&
            (!in_veh || cur_veh != prev_veh || cur_seat > 0U);
        if (left_driver_seat) {
            P1PlayerSnapshot hsnap{};
            if (backend_->ReadPlayerSnapshot(bf1bot_base, hp, hsnap) &&
                (hsnap.team == 1U || hsnap.team == 2U)) {
                if (!try_promote_passenger_to_driver(prev_veh, hsnap.team)) {
                    trk.vacated_veh      = prev_veh;
                    trk.vacated_team     = hsnap.team;
                    trk.vacated_until_ms = now_ms + 3000ULL;
                } else {
                    trk.vacated_veh      = 0ULL;
                    trk.vacated_team     = 0U;
                    trk.vacated_until_ms = 0ULL;
                }
            }
        }

        if (!in_veh) {
            trk.last_veh      = 0ULL;
            trk.last_seat     = 0xFFFFFFFFU;
            trk.prev_req_mask = 0U;
            continue;
        }

        const bool just_boarded = (prev_veh != cur_veh);
        trk.last_veh  = cur_veh;
        trk.last_seat = cur_seat;
        if (just_boarded) {
            trk.cooldown_until = 0ULL;
            trk.prev_req_mask  = 0U;
        }

        // 冷却期内暂不消费 prev_req_mask，避免连按 F2->F1 时在冷却尾段被吞键
        if (now_ms < trk.cooldown_until) {
            continue;
        }

        const uint32_t req_mask = backend_->ReadPlayerRequestedSeatMask(bf1bot_base, hp) & 0xFFFFU;
        const uint32_t pressed  = req_mask & ~trk.prev_req_mask;
        trk.prev_req_mask       = req_mask;

        // 确定本帧是否需要触发让座：
        //   (1) 显式换座请求 (F1-F8 经 EntryInputState +0x4C8 上升沿，覆盖任意被同队 Bot 占住的座位，含从炮手位按 F1 切回驾驶位)；
        //   (2) 纯服务端单边上车自动让驾驶位：首次登上/复活进该车乘客位 (cur_seat > 0) 时自动请友方 Bot 让出 0 号驾驶位；
        //       之后在车内主动切去副驾/炮手位时 just_boarded==false，绝不把真人强拉回驾驶位！
        int32_t want_seat = -1;
        if (pressed != 0U) {
            for (uint32_t s = 0U; s < 16U; ++s) {
                if ((pressed & (1U << s)) != 0U) {
                    want_seat = static_cast<int32_t>(s);
                    break;
                }
            }
        } else if (just_boarded && cur_seat > 0U) {
            want_seat = 0;
        }

        if (want_seat < 0 || static_cast<uint32_t>(want_seat) == cur_seat) {
            continue;
        }

        uintptr_t occupants[16]{};
        uint32_t  seat_count = 0U;
        if (!backend_->ReadVehicleSeats(cur_veh, occupants, 16U, seat_count) ||
            static_cast<uint32_t>(want_seat) >= seat_count) {
            continue;
        }
        const uintptr_t occ = occupants[want_seat];
        if (occ == 0ULL || occ == hp) {
            continue; // 目标座为空或已是本人
        }

        P1PlayerSnapshot human_snap{};
        P1PlayerSnapshot occ_snap{};
        if (!backend_->ReadPlayerSnapshot(bf1bot_base, hp, human_snap) ||
            !backend_->ReadPlayerSnapshot(bf1bot_base, occ, occ_snap)) {
            continue;
        }
        // 仅请同队 Bot 让座 (UID 高 32 位 == "BF1D")，绝不踢真人队友或敌方！
        if ((occ_snap.uid >> 32) != 0x42463144ULL || occ_snap.team != human_snap.team) {
            continue;
        }

        // WARNING-02 防竞态：若已有另一名真人在同一载具同一目标座挂起 pending_active，本槽位直接礼让跳过，防重复踢 Bot 与双抢 0 号位
        bool seat_claimed_by_other = false;
        for (uint32_t t = 0U; t < kMaxHumanSeatTrackers; ++t) {
            if (static_cast<int32_t>(t) == tidx) {
                continue;
            }
            if (seat_trackers_[t].pending_active &&
                seat_trackers_[t].pending_veh == cur_veh &&
                seat_trackers_[t].target_seat == static_cast<uint32_t>(want_seat)) {
                seat_claimed_by_other = true;
                break;
            }
        }
        if (seat_claimed_by_other) {
            continue;
        }

        // ---- 阶段 A：同帧原子换座（消除跨帧 0 号位空窗导致的 misaka +0x18C428 自动跳车） ----
        // 优先平移 Bot 到车内其他空座；满员时对非巨兽/非飞行器执行 ExitVehicle 后立刻同帧互换进原座
        bool bot_moved  = false;
        bool bot_exited = false;
        for (uint32_t s = 0U; s < seat_count; ++s) {
            if (s == static_cast<uint32_t>(want_seat) || s == cur_seat || occupants[s] != 0ULL) {
                continue;
            }
            if (backend_->CallEnterVehicle(bf1bot_base, occ, cur_veh, s)) {
                bot_moved = true;
                break;
            }
        }
        if (!bot_moved) {
            if (!backend_->IsSeatForceExitAllowed(cur_veh)) {
                continue; // 满员巨兽/飞行器严禁强踢防自杀/坠机
            }
            bot_exited = backend_->CallExitVehicle(bf1bot_base, occ);
            if (!bot_exited) {
                continue;
            }
        }

        // 同帧复核目标位是否已同步腾空（bf1_server.exe EnterVehicle/ExitVehicle 均为同步写 +0xA8）
        uintptr_t post_occ[16]{};
        uint32_t  post_cnt = 0U;
        const bool post_ok = backend_->ReadVehicleSeats(cur_veh, post_occ, 16U, post_cnt);
        if (post_ok && static_cast<uint32_t>(want_seat) < post_cnt && post_occ[want_seat] == 0ULL) {
            const bool human_entered =
                backend_->CallEnterVehicle(bf1bot_base, hp, cur_veh, static_cast<uint32_t>(want_seat));
            if (human_entered) {
                trk.last_veh       = cur_veh;
                trk.last_seat      = static_cast<uint32_t>(want_seat);
                trk.cooldown_until = now_ms + 250ULL;
                if (bot_exited) {
                    uintptr_t after_occ[16]{};
                    uint32_t  after_cnt = 0U;
                    bool reentered = false;
                    if (backend_->ReadVehicleSeats(cur_veh, after_occ, 16U, after_cnt) &&
                        cur_seat < after_cnt && after_occ[cur_seat] == 0ULL &&
                        is_bot_eligible_for_reenter(occ, occ_snap.team)) {
                        reentered = backend_->CallEnterVehicle(bf1bot_base, occ, cur_veh, cur_seat);
                    }
                    if (!reentered) {
                        // 极少数载具若同帧补塞未即时成功，交由阶段 B 下一帧再补塞一次
                        trk.pending_active = true;
                        trk.pending_veh    = cur_veh;
                        trk.target_seat    = static_cast<uint32_t>(want_seat);
                        trk.human_old_seat = cur_seat;
                        trk.bot_occ        = occ;
                        trk.bot_team       = occ_snap.team;
                        trk.bot_exited     = true;
                        trk.deadline_ms    = now_ms + 1200ULL;
                    }
                }
                continue;
            }
            // 真人同帧入座失败：立刻同帧把原驾驶员 Bot 放回原位，绝不留空驾驶位！
            if (bot_exited && is_bot_eligible_for_reenter(occ, occ_snap.team)) {
                (void)backend_->CallEnterVehicle(bf1bot_base, occ, cur_veh, static_cast<uint32_t>(want_seat));
            } else if (bot_moved && is_bot_in_roster_and_alive(occ, occ_snap.team)) {
                (void)backend_->CallEnterVehicle(bf1bot_base, occ, cur_veh, static_cast<uint32_t>(want_seat));
            }
            trk.cooldown_until = now_ms + 800ULL;
            continue;
        }

        // 若目标位尚未在同帧清空（延迟解绑载具），落入跨帧阶段 B 确认/回滚
        trk.pending_active = true;
        trk.pending_veh    = cur_veh;
        trk.target_seat    = static_cast<uint32_t>(want_seat);
        trk.human_old_seat = cur_seat;
        trk.bot_occ        = occ;
        trk.bot_team       = occ_snap.team;
        trk.bot_exited     = bot_exited;
        trk.deadline_ms    = now_ms + 2200ULL;
    }
}

void P1TeamSupplyModule::OnP1TeamFrame(uintptr_t bf1bot_base, bool enabled, bool seat_yield_enabled) noexcept {
    if (!enabled || backend_ == nullptr) {
        return;
    }

    const uint32_t mode       = backend_->GetGameMode(bf1bot_base);
    const uint8_t  transition = backend_->GetTransitionFlag(bf1bot_base);
    const uint64_t now_ms     = backend_->GetNowMs();

    TrySrwLockGuard guard(&srw_lock_ptr_);
    if (!guard.locked) {
        return;
    }

    // 等价替换原 #10/#11：回到主菜单 (mode == 0) 自动清零记忆阵营、上限缓存、玩家缓存与腾位状态
    if (mode == 0U) {
        ClearAdmissionUnlocked();
        ClearAllOpsMemoryUnlocked();
        pending_manual_player_ = 0ULL;
        pending_manual_target_ = 0U;
        team0_since_ms_        = 0ULL;
        for (uint32_t i = 0U; i < kMaxTeam0Trackers; ++i) {
            team0_trackers_[i] = Team0Tracker{};
        }
        human_miss_throttled_   = false;
        imbalance_since_ms_     = 0ULL;
        last_rebalance_ms_      = 0ULL;
        last_rebalance_bot_cnt_ = 0U;
        for (uint32_t i = 0U; i < kMaxHumanSeatTrackers; ++i) {
            seat_trackers_[i] = HumanSeatTracker{};
        }
        last_match_max_bot_cap_.store(0U, std::memory_order_release);
        backend_->InvalidateCache();
        return;
    }

    // 非行动模式立即清空 ops_memory_，禁止跨模式污染
    if (mode != 2U && ops_memory_.team != 0U) {
        ClearAllOpsMemoryUnlocked();
    }

    if (transition != 0U) {
        return;
    }

    const uintptr_t cur_ctx = backend_->GetGameContext(bf1bot_base);
    const uint32_t  cur_gen = backend_->GetGeneration(bf1bot_base);
    const uint32_t  bot_cnt = backend_->GetBotCount(bf1bot_base);

    // ---- 1. 优先推进满员换边腾位状态机（直接以 admission_.player 为主，兼容任意联机玩家与无头独立服） ----
    if (admission_.evict_active) {
        P1PlayerSnapshot adm_snap{};
        const bool adm_valid = (admission_.player != 0ULL) &&
                               backend_->ReadPlayerSnapshot(bf1bot_base, admission_.player, adm_snap) &&
                               (admission_.player_uid == 0ULL || adm_snap.uid == admission_.player_uid);
        const bool adm_can_move = adm_valid && IsDeployScreenReady(adm_snap);

        if (now_ms >= admission_.deadline_ms ||
            !adm_valid ||
            cur_ctx != admission_.game_ctx ||
            cur_gen != admission_.generation) {
            if (admission_.manual && admission_.server_conn != 0ULL &&
                adm_valid &&
                cur_ctx == admission_.game_ctx &&
                cur_gen == admission_.generation &&
                (adm_snap.team == 1U || adm_snap.team == 2U)) {
                (void)backend_->CallSendSwitchTeamResponse(
                    bf1bot_base, admission_.server_conn, admission_.player, 4, adm_snap.team);
            }
            ClearAdmissionUnlocked();
        } else if (adm_snap.team == admission_.to_team) {
            const uint32_t fallback_from = (admission_.from_team == 1U || admission_.from_team == 2U)
                                               ? admission_.from_team
                                               : ((admission_.to_team == 1U) ? 2U : 1U);
            if (admission_.evict_target_bots < MAX_P1_BOT_ROSTER) {
                (void)backend_->SetBotTeamSlot(bf1bot_base, admission_.evict_target_bots, fallback_from);
            }
            // 换边已成功：优先恢复原小队；若原小队在目标队已满/失败，遍历 1..8 号小队找空位入队，严禁把真人留在 squad=0
            if (admission_.squad_fallback_done || adm_snap.squad_id == 0U) {
                bool joined = false;
                if (admission_.saved_squad >= 1U && admission_.saved_squad <= 8U) {
                    (void)backend_->CallSetPlayerSquad(bf1bot_base, admission_.player, admission_.saved_squad);
                    P1PlayerSnapshot sq_chk{};
                    joined = backend_->ReadPlayerSnapshot(bf1bot_base, admission_.player, sq_chk) &&
                             (sq_chk.squad_id != 0U);
                }
                for (uint32_t sq = 1U; !joined && sq <= 8U; ++sq) {
                    if (sq == admission_.saved_squad) {
                        continue;
                    }
                    (void)backend_->CallSetPlayerSquad(bf1bot_base, admission_.player, sq);
                    P1PlayerSnapshot sq_chk{};
                    joined = backend_->ReadPlayerSnapshot(bf1bot_base, admission_.player, sq_chk) &&
                             (sq_chk.squad_id != 0U);
                }
            }
            if (mode == 2U && admission_.manual) {
                SaveOpsMemoryUnlocked(adm_snap.uid, cur_ctx, cur_gen, admission_.to_team);
            }
            if (admission_.manual && admission_.server_conn != 0ULL) {
                // 回发 Sparta SwitchTeamResponseMessage (status=-1, final_team)，解锁前端二次及往返换边发包
                (void)backend_->CallSendSwitchTeamResponse(
                    bf1bot_base, admission_.server_conn, admission_.player, -1, adm_snap.team);
            }
            ClearAdmissionUnlocked();
        } else if ((admission_.manual || adm_can_move) && now_ms >= admission_.next_try_ms &&
                   !IsTargetTeamFull(bf1bot_base, admission_.to_team, bot_cnt, adm_snap.team)) {
            admission_.next_try_ms = now_ms + 200ULL;
            if (admission_.retries < 2U) {
                backend_->CallSetPlayerTeamForce(bf1bot_base, admission_.player, admission_.to_team);
                ++admission_.retries;
            } else if (!admission_.squad_fallback_done) {
                // 失败 >= 2 次：先离队再重试 SetPlayerTeamForce
                if (adm_snap.squad_id != 0U) {
                    backend_->CallSetPlayerSquad(bf1bot_base, admission_.player, 0U);
                }
                backend_->CallSetPlayerTeamForce(bf1bot_base, admission_.player, admission_.to_team);
                admission_.squad_fallback_done = true;
            } else {
                // 终极兜底：直写 ClientPlayer::SetTeamId
                backend_->CallClientSetTeamId(bf1bot_base, admission_.player, admission_.to_team);
            }
        }
        return;
    }

    // P1-4: 无在册人类玩家（部署/加载/空服）时限频为每 10t (~330ms) 扫一次花名册，避免每帧扫 255 槽
    const uint64_t now_tick = backend_->GetNowTick(bf1bot_base);
    if (human_miss_throttled_) {
        const bool tick_within_cd = (now_tick >= last_human_miss_tick_) && ((now_tick - last_human_miss_tick_) < 10ULL);
        const bool ms_within_cd   = (now_ms >= last_human_miss_ms_) && ((now_ms - last_human_miss_ms_) < 330ULL);
        if (tick_within_cd && ms_within_cd) {
            return;
        }
    }

    uintptr_t human_list[kMaxHumanSeatTrackers]{};
    uint32_t  human_cnt = backend_->ListHumanPlayers(bf1bot_base, human_list, kMaxHumanSeatTrackers);
    const uintptr_t local_player = backend_->GetLocalHumanPlayer(bf1bot_base);
    if (human_cnt == 0U && local_player != 0ULL) {
        human_list[0] = local_player;
        human_cnt     = 1U;
    }
    if (human_cnt == 0U) {
        human_miss_throttled_ = true;
        last_human_miss_tick_ = now_tick;
        last_human_miss_ms_   = now_ms;
        return;
    }
    human_miss_throttled_ = false;

    // 清理已经不在当前花名册里的 team0 跟踪槽
    for (uint32_t t = 0U; t < kMaxTeam0Trackers; ++t) {
        if (team0_trackers_[t].player == 0ULL) {
            continue;
        }
        bool present = false;
        for (uint32_t h = 0U; h < human_cnt; ++h) {
            if (human_list[h] == team0_trackers_[t].player) {
                present = true;
                break;
            }
        }
        if (!present) {
            team0_trackers_[t] = Team0Tracker{};
        }
    }

    bool     started_ops_evict = false;
    bool     has_team0_human   = false;
    uint32_t live_humans_t1    = 0U;
    uint32_t live_humans_t2    = 0U;
    P1PlayerSnapshot local_snap{};
    bool has_local_snap = false;

    for (uint32_t h = 0U; h < human_cnt; ++h) {
        const uintptr_t hp = human_list[h];
        P1PlayerSnapshot snap{};
        if (!backend_->ReadPlayerSnapshot(bf1bot_base, hp, snap)) {
            continue;
        }
        if (snap.team == 1U) {
            ++live_humans_t1;
        } else if (snap.team == 2U) {
            ++live_humans_t2;
        } else {
            has_team0_human = true;
        }
        if (hp == local_player) {
            local_snap     = snap;
            has_local_snap = true;
        }
        const bool can_move = IsDeployScreenReady(snap);

        // ---- 2. 行动模式 (mode == 2) 跨图阵营记忆自动恢复（支持多真人按 UID 独立恢复） ----
        if (mode == 2U && !started_ops_evict) {
            P1OpsMemory* mem = FindOpsMemoryUnlocked(snap.uid);
            if (mem != nullptr && cur_gen != mem->generation) {
                if (snap.team == mem->team) {
                    mem->generation = cur_gen;
                    mem->game_ctx   = cur_ctx;
                    if (ops_memory_.player_uid == snap.uid) {
                        ops_memory_.generation = cur_gen;
                        ops_memory_.game_ctx   = cur_ctx;
                    }
                } else if (can_move && now_ms >= mem->next_restore_ms) {
                    mem->next_restore_ms = now_ms + 500ULL;
                    if (ops_memory_.player_uid == snap.uid) {
                        ops_memory_.next_restore_ms = mem->next_restore_ms;
                    }
                    if (IsTargetTeamFull(bf1bot_base, mem->team, bot_cnt, snap.team)) {
                        admission_                     = P1TeamAdmission{};
                        admission_.player              = hp;
                        admission_.player_uid          = snap.uid;
                        admission_.game_ctx            = cur_ctx;
                        admission_.generation          = cur_gen;
                        admission_.from_team           = snap.team;
                        admission_.to_team             = mem->team;
                        admission_.need_evict          = true;
                        admission_.evict_target_bots   = (bot_cnt > 0U) ? (bot_cnt - 1U) : 0U;
                        admission_.saved_squad         = snap.squad_id;
                        admission_.deadline_ms         = now_ms + 5000ULL;
                        admission_.next_try_ms         = 0ULL;
                        admission_.manual              = false;
                        admission_.evict_active        = true;
                        started_ops_evict              = true;
                    } else {
                        backend_->CallSetPlayerTeamForce(bf1bot_base, hp, mem->team);
                    }
                }
            }
        }

        // ---- 3. team == 0 卡死 1.5s 自动分配（覆盖全服任意联机玩家） ----
        int32_t trk_idx  = -1;
        int32_t free_trk = -1;
        for (uint32_t t = 0U; t < kMaxTeam0Trackers; ++t) {
            if (team0_trackers_[t].player == hp) {
                trk_idx = static_cast<int32_t>(t);
                break;
            }
            if (team0_trackers_[t].player == 0ULL && free_trk < 0) {
                free_trk = static_cast<int32_t>(t);
            }
        }
        if (snap.team == 0U && can_move) {
            if (trk_idx < 0) {
                trk_idx = (free_trk >= 0) ? free_trk : 0;
                team0_trackers_[trk_idx].player   = hp;
                team0_trackers_[trk_idx].since_ms = now_ms;
                if (hp == local_player) {
                    team0_since_ms_ = now_ms;
                }
            } else {
                const uint64_t since = team0_trackers_[trk_idx].since_ms;
                if (now_ms >= since && (now_ms - since) >= 1500ULL) {
                    const P1OpsMemory* mem = FindOpsMemoryUnlocked(snap.uid);
                    uint32_t pick_team = (mem != nullptr && (mem->team == 1U || mem->team == 2U)) ? mem->team : 0U;
                    if (pick_team == 0U) {
                        const uint32_t t1 = CountTeamPlayers(bf1bot_base, 1U, bot_cnt, 0U);
                        const uint32_t t2 = CountTeamPlayers(bf1bot_base, 2U, bot_cnt, 0U);
                        pick_team = (t1 <= t2) ? 1U : 2U;
                    }
                    backend_->CallSetPlayerTeamForce(bf1bot_base, hp, pick_team);
                    team0_trackers_[trk_idx].since_ms = now_ms; // 节流 1.5s 避免连续刷调用
                    if (hp == local_player) {
                        team0_since_ms_ = now_ms;
                    }
                }
            }
        } else {
            if (trk_idx >= 0) {
                team0_trackers_[trk_idx] = Team0Tracker{};
            }
            if (hp == local_player) {
                team0_since_ms_ = 0ULL;
            }
        }
    }

    // ---- 3.5. 换局/换边残留阵营失衡自动微调（如 31v33 -> 32v32）：
    // 仅在无活跃换边/无 team0 真人且 bot_cnt 稳定持续失衡 >=1.5s 时，每次稳妥调 1 名非载具 Bot（首选已阵亡/未部署）----
    if (!started_ops_evict && !admission_.evict_active && pending_manual_player_ == 0ULL &&
        !has_team0_human && (live_humans_t1 + live_humans_t2) > 0U && bot_cnt >= 2U) {
        const uint32_t t1_total = CountTeamBots(bf1bot_base, 1U, bot_cnt) + live_humans_t1;
        const uint32_t t2_total = CountTeamBots(bf1bot_base, 2U, bot_cnt) + live_humans_t2;
        const bool imbalanced = (t1_total >= t2_total + 2U) || (t2_total >= t1_total + 2U);
        if (imbalanced && bot_cnt == last_rebalance_bot_cnt_) {
            if (imbalance_since_ms_ == 0ULL) {
                imbalance_since_ms_ = now_ms;
            } else if (now_ms >= imbalance_since_ms_) {
                const uint64_t dur_ms = now_ms - imbalance_since_ms_;
                const bool cd_ok = (last_rebalance_ms_ == 0ULL) ||
                                   (now_ms < last_rebalance_ms_) ||
                                   ((now_ms - last_rebalance_ms_) >= 1500ULL);
                if (dur_ms >= 1500ULL && cd_ok) {
                    const uint32_t over_team  = (t1_total > t2_total) ? 1U : 2U;
                    const uint32_t under_team = (over_team == 1U) ? 2U : 1U;
                    if (RebalanceOverflowBotUnlocked(bf1bot_base, over_team, under_team, bot_cnt, dur_ms >= 3000ULL)) {
                        last_rebalance_ms_  = now_ms;
                        imbalance_since_ms_ = 0ULL;
                    }
                }
            }
        } else {
            imbalance_since_ms_ = 0ULL;
        }
        last_rebalance_bot_cnt_ = bot_cnt;
    } else {
        imbalance_since_ms_     = 0ULL;
        last_rebalance_bot_cnt_ = bot_cnt;
    }

    // ---- 4. 纯服务端多真人载具人机让座 (v2.1.1: 零 GetAsyncKeyState，跨帧确认/回滚，支持主机与 -server 全服真人) ----
    if (seat_yield_enabled && human_cnt > 0U) {
        TickVehicleSeatYieldUnlocked(bf1bot_base, human_list, human_cnt, now_ms);
    } else {
        for (uint32_t i = 0U; i < kMaxHumanSeatTrackers; ++i) {
            seat_trackers_[i] = HumanSeatTracker{};
        }
    }
}

void P1TeamSupplyModule::OnP1SwitchConfirm(void* out_buf, uintptr_t bf1bot_base, bool enabled) noexcept {
    (void)out_buf;
    if (!enabled || backend_ == nullptr) {
        return;
    }
    TrySrwLockGuard guard(&srw_lock_ptr_);
    if (!guard.locked) {
        return;
    }

    const uintptr_t expected_player = pending_manual_player_;
    const uint32_t  expected_team   = pending_manual_target_;
    pending_manual_player_          = 0ULL;
    pending_manual_target_          = 0U;

    if (backend_->GetGameMode(bf1bot_base) != 2U) {
        return;
    }
    const uintptr_t target_player =
        (expected_player != 0ULL) ? expected_player : backend_->GetLocalHumanPlayer(bf1bot_base);
    if (target_player == 0ULL) {
        return;
    }
    P1PlayerSnapshot snap{};
    if (!backend_->ReadPlayerSnapshot(bf1bot_base, target_player, snap)) {
        return;
    }
    if ((snap.team == 1U || snap.team == 2U) && (expected_team == 0U || snap.team == expected_team)) {
        SaveOpsMemoryUnlocked(snap.uid, backend_->GetGameContext(bf1bot_base), backend_->GetGeneration(bf1bot_base), snap.team);
    }
}

uint32_t ReadEntryInputFKeyMaskFromTable(uintptr_t table_ptr,
                                         uint32_t  analog_cnt,
                                         uint32_t  dig_base,
                                         uint32_t  total_cnt,
                                         uintptr_t entry_input) noexcept {
    if (!IsValidUserPtr(table_ptr) || !IsValidUserPtr(entry_input) ||
        total_cnt < 16U || total_cnt > 128U || analog_cnt > total_cnt || dig_base > total_cnt) {
        return 0U;
    }
    uint32_t slots[8]{};
    if (!LookupChangeEntrySlotsFromTable(table_ptr, total_cnt, slots)) {
        return 0U;
    }
    return EvalFKeyMaskFromSlots(slots, analog_cnt, dig_base, total_cnt, entry_input);
}

uint32_t ReadEntryInputFKeyMask(uintptr_t bf1_base, uintptr_t entry_input) noexcept {
    if (!IsValidUserPtr(bf1_base) || !IsValidUserPtr(entry_input)) {
        return 0U;
    }
    static uintptr_t s_cached_bf1_base  = 0ULL;
    static bool      s_cache_valid      = false;
    static uint32_t  s_slots[8]         = {};
    static uint32_t  s_analog_cnt       = 0U;
    static uint32_t  s_dig_base         = 0U;
    static uint32_t  s_total_cnt        = 0U;

    if (!s_cache_valid || s_cached_bf1_base != bf1_base) {
        uint32_t slots[8]{};
        uint32_t analog_cnt = 0U;
        uint32_t dig_base   = 0U;
        uint32_t total_cnt  = 0U;
        if (!LookupEntryInputChangeSlots(bf1_base, slots, analog_cnt, dig_base, total_cnt)) {
            return 0U;
        }
        s_cached_bf1_base = bf1_base;
        for (uint32_t i = 0U; i < 8U; ++i) {
            s_slots[i] = slots[i];
        }
        s_analog_cnt  = analog_cnt;
        s_dig_base    = dig_base;
        s_total_cnt   = total_cnt;
        s_cache_valid = true;
    }
    return EvalFKeyMaskFromSlots(s_slots, s_analog_cnt, s_dig_base, s_total_cnt, entry_input);
}

uint32_t MapVehicleFKeyToSeatId(uintptr_t veh, uint32_t key_idx) noexcept {
    if (!IsValidUserPtr(veh) || key_idx >= 16U) {
        return key_idx;
    }
    uintptr_t arr_begin = 0ULL;
    uintptr_t arr_end   = 0ULL;
    if (!SehReadValue(veh + OFF_VEH_ENTRY_BEGIN, &arr_begin) ||
        !SehReadValue(veh + OFF_VEH_ENTRY_END, &arr_end) ||
        !IsValidUserPtr(arr_begin) || arr_end <= arr_begin || ((arr_end - arr_begin) & 7ULL) != 0ULL) {
        return key_idx;
    }
    const uint32_t count = static_cast<uint32_t>((arr_end - arr_begin) / 8ULL);
    if (count == 0U || count > 16U || key_idx >= count) {
        return key_idx;
    }
    struct SeatOrderPair {
        int32_t  order;
        uint32_t seat_id;
    };
    SeatOrderPair pairs[16]{};
    for (uint32_t i = 0U; i < count; ++i) {
        uintptr_t entry = 0ULL;
        uintptr_t edata = 0ULL;
        int32_t   ord   = 0;
        if (!SehReadValue(arr_begin + static_cast<uintptr_t>(i) * 8ULL, &entry) || !IsValidUserPtr(entry) ||
            !SehReadValue(entry + OFF_ENTRY_DATA_PTR, &edata) || !IsValidUserPtr(edata) ||
            !SehReadValue(edata + OFF_ENTRY_DATA_ORDER_NUM, &ord)) {
            return key_idx;
        }
        pairs[i] = SeatOrderPair{ord, i};
    }
    // 稳定插入排序（与 0x140D4BA30 按 entryOrderNumber 升序 multimap 语义一致）
    for (uint32_t i = 1U; i < count; ++i) {
        const SeatOrderPair cur = pairs[i];
        uint32_t j = i;
        while (j > 0U && pairs[j - 1U].order > cur.order) {
            pairs[j] = pairs[j - 1U];
            --j;
        }
        pairs[j] = cur;
    }
    return pairs[key_idx].seat_id;
}

} // namespace bf1
