#include "brain_core.h"
#include "v04_lethal_diag.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <cwchar>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
static_assert(sizeof(LONG) == sizeof(int32_t), "Win32 LONG must be 32-bit");
#endif

namespace bf1 {

#pragma pack(push, 8)
struct V04OpsStats {
    uint32_t magic;
    uint32_t version;
    uint64_t ops_sample_ticks;
    uint64_t atk_alive_bot_frames;
    uint64_t atk_rear_idle_bot_frames;
    uint64_t ab_flag_bot_frames[3];
    uint64_t def_alive_bot_frames;
    uint64_t def_pole_lt5m_bot_frames;
    uint64_t def_crowd_pairs_lt5m_sum;
    uint32_t def_tier_assigned[3];
    uint32_t sector_debounce_triggers;
    uint64_t hook_o_retreat_allows;
    uint32_t hook_n_class_spawns[4];
    uint32_t provost_supply_suppressed;
    uint32_t urgent_collapse_triggers;
};
#pragma pack(pop)
static_assert(sizeof(V04OpsStats) == 0x80, "V04OpsStats size must be 0x80");
extern "C" V04OpsStats g_v04_ops_stats;
void ResetV04OpsStats() noexcept;

namespace {

// P0-2：导出函数活跃调用 RAII 原子计数守卫（防 rollback 卸载时 UAF 瞬崩）
struct ActiveCallGuard {
    volatile int32_t* counter;

    explicit ActiveCallGuard(volatile int32_t* c) noexcept : counter(c) {
#if defined(_WIN32)
        InterlockedIncrement(reinterpret_cast<volatile LONG*>(counter));
#else
        __atomic_add_fetch(counter, 1, __ATOMIC_SEQ_CST);
#endif
    }

    ~ActiveCallGuard() noexcept {
#if defined(_WIN32)
        InterlockedDecrement(reinterpret_cast<volatile LONG*>(counter));
#else
        __atomic_sub_fetch(counter, 1, __ATOMIC_SEQ_CST);
#endif
    }

    ActiveCallGuard(const ActiveCallGuard&)            = delete;
    ActiveCallGuard& operator=(const ActiveCallGuard&) = delete;
};

// P0-3: 快速无函数调用 floor 截断（BF1 地图坐标 [-4096, 4096] 内 100% 等价 std::floor）
inline int32_t FastFloorI32(float x) noexcept {
    const int32_t i = static_cast<int32_t>(x);
    return (x < static_cast<float>(i)) ? (i - 1) : i;
}

#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
// Top 1 + Phase A1: SEH 保护下读写 path_state + 0x44 (heuristic_weight)，按主攻/侧翼角色差异化托底
static bool SehInspectAndClampHeuristicWeight(const void* path_state_ptr,
                                              bool is_flanker,
                                              bool enable_boost,
                                              float& out_orig_w,
                                              bool& out_boosted) noexcept {
    out_orig_w  = 0.0f;
    out_boosted = false;
    __try {
        auto* w_ptr = reinterpret_cast<float*>(
            const_cast<uint8_t*>(reinterpret_cast<const uint8_t*>(path_state_ptr) + 0x44));
        const float w = *w_ptr;
        if (!std::isfinite(w)) {
            return false;
        }
        out_orig_w = w;
        const float nw = BrainCore::ClampHeuristicWeightForRolePure(w, is_flanker, enable_boost);
        if (nw != w) {
            *w_ptr      = nw;
            out_boosted = true;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
#endif

#if defined(_WIN32)
// S4.5-Amiens: 独立纯 SEH 叶子函数读取原生关卡路径 *(bf1_base + 0x039C62E0) -> +0x30 -> +0x28
// 严卡 RVA_TRANSITION_FLAG == 0 && world_ptr != 0 && world_load_state <= 3，提取末尾短名转小写并校验 [a-z0-9_] 与路径前缀
static bool SehReadNativeMapShortName(uintptr_t dinput8_base,
                                      uintptr_t bf1_base,
                                      char* out_short,
                                      size_t out_cap,
                                      bool* out_has_levels_dir = nullptr,
                                      bool* out_trans_active = nullptr) noexcept {
    if (out_has_levels_dir != nullptr) {
        *out_has_levels_dir = false;
    }
    if (out_trans_active != nullptr) {
        *out_trans_active = false;
    }
    if (!IsValidUserPtr(bf1_base) || out_short == nullptr || out_cap < 16U) {
        return false;
    }
    out_short[0] = '\0';
    __try {
        if (IsValidUserPtr(dinput8_base)) {
            const uint8_t trans_flag = *reinterpret_cast<const uint8_t*>(dinput8_base + Abi().rva_transition_flag);
            if (trans_flag != 0U) {
                if (out_trans_active != nullptr) {
                    *out_trans_active = true;
                }
                return false;
            }
        }
        const uintptr_t world_ptr = *reinterpret_cast<const uintptr_t*>(bf1_base + RVA_BF1_WORLD_PTR);
        if (!IsValidUserPtr(world_ptr)) {
            return false;
        }
        const uint32_t world_load_state = *reinterpret_cast<const uint32_t*>(world_ptr + OFF_WORLD_LOAD_STATE);
        if (world_load_state > 3U) {
            return false;
        }
        const uintptr_t game_ctx = *reinterpret_cast<const uintptr_t*>(bf1_base + OFF_BF1_GAME_CONTEXT_PTR);
        if (!IsValidUserPtr(game_ctx)) {
            return false;
        }
        const uintptr_t client_level = *reinterpret_cast<const uintptr_t*>(game_ctx + 0x30ULL);
        if (!IsValidUserPtr(client_level)) {
            return false;
        }
        const uintptr_t level_name_ptr = *reinterpret_cast<const uintptr_t*>(client_level + 0x28ULL);
        if (!IsValidUserPtr(level_name_ptr)) {
            return false;
        }

        const char* raw = reinterpret_cast<const char*>(level_name_ptr);
        char buf[128];
        size_t len = 0U;
        bool nul_ok = false;
        for (; len < 127U; ++len) {
            const char c = raw[len];
            buf[len] = c;
            if (c == '\0') {
                nul_ok = true;
                break;
            }
            const unsigned char uc = static_cast<unsigned char>(c);
            if (uc < 0x20U || uc > 0x7EU) {
                return false;
            }
        }
        if (!nul_ok || len == 0U) {
            return false;
        }
        buf[len] = '\0';

        bool has_levels_dir = false;
        if (len >= 7U) {
            for (size_t i = 0U; i + 7U <= len; ++i) {
                auto to_lo = [](char ch) noexcept -> char {
                    return (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch;
                };
                if (to_lo(buf[i + 0U]) == 'l' &&
                    to_lo(buf[i + 1U]) == 'e' &&
                    to_lo(buf[i + 2U]) == 'v' &&
                    to_lo(buf[i + 3U]) == 'e' &&
                    to_lo(buf[i + 4U]) == 'l' &&
                    to_lo(buf[i + 5U]) == 's' &&
                    (buf[i + 6U] == '/' || buf[i + 6U] == '\\')) {
                    has_levels_dir = true;
                    break;
                }
            }
        }

        int32_t end_i = static_cast<int32_t>(len) - 1;
        while (end_i >= 0 && (buf[end_i] == '/' || buf[end_i] == '\\')) {
            --end_i;
        }
        if (end_i < 0) {
            return false;
        }
        int32_t start_i = end_i;
        while (start_i > 0 && buf[start_i - 1] != '/' && buf[start_i - 1] != '\\') {
            --start_i;
        }
        const size_t tok_len = static_cast<size_t>(end_i - start_i + 1);
        if (tok_len < 2U || tok_len + 1U > out_cap) {
            return false;
        }
        for (size_t k = 0U; k < tok_len; ++k) {
            char ch = buf[static_cast<size_t>(start_i) + k];
            if (ch >= 'A' && ch <= 'Z') {
                ch = static_cast<char>(ch - 'A' + 'a');
            }
            const bool valid_ch = (ch >= 'a' && ch <= 'z') ||
                                  (ch >= '0' && ch <= '9') ||
                                  (ch == '_');
            if (!valid_ch) {
                out_short[0] = '\0';
                return false;
            }
            out_short[k] = ch;
        }
        out_short[tok_len] = '\0';
        if (out_has_levels_dir != nullptr) {
            *out_has_levels_dir = has_levels_dir;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_short[0] = '\0';
        return false;
    }
}

// 副锁只读全量 GoalArray (绕过行动未解锁扇区 flags&0x12 过滤)
static int32_t SehReadAllRawGoalPositions(uintptr_t dinput8_base,
                                          Vec3* out_pos,
                                          int32_t max_out) noexcept {
    if (!IsValidUserPtr(dinput8_base) || out_pos == nullptr || max_out <= 0) {
        return 0;
    }
    __try {
        const uint8_t trans_flag = *reinterpret_cast<const uint8_t*>(dinput8_base + Abi().rva_transition_flag);
        if (trans_flag != 0U) {
            return 0;
        }
        int32_t raw_cnt = *reinterpret_cast<const int32_t*>(dinput8_base + Abi().rva_goal_count);
        if (raw_cnt <= 0) {
            return 0;
        }
        if (raw_cnt > MAX_GOALS) {
            raw_cnt = MAX_GOALS;
        }
        const auto* arr = reinterpret_cast<const uint8_t*>(dinput8_base + Abi().rva_goal_array);
        if (!IsValidUserPtr(reinterpret_cast<uintptr_t>(arr))) {
            return 0;
        }
        int32_t cnt = 0;
        for (int32_t g = 0; g < raw_cnt && cnt < max_out; ++g) {
            const uint8_t* rec = arr + static_cast<size_t>(g) * STRIDE_GOAL_ENTRY;
            const uintptr_t cp = *reinterpret_cast<const uintptr_t*>(rec + 0x00U);
            if (!IsValidUserPtr(cp)) continue;
            const Vec3 p = *reinterpret_cast<const Vec3*>(rec + 0x08U);
            if (std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z)) {
                out_pos[cnt++] = p;
            }
        }
        return cnt;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
#endif

constexpr uint32_t kPhase2FlagDisableAmiensUpper = (1U << 28); // 0x10000000U 一键热关闸

struct AmiensBridgeTrackState {
    const BrainCore* owner               = nullptr;
    int32_t          last_slot_count     = 0;
    int32_t          bridge_runs         = 0;
    bool             latched             = false;
    bool             latched_is_amiens   = false;
    uint32_t         latched_lock_source = 0U;
    uint32_t         latched_gen         = 0U;
    int32_t          latched_slot_cnt    = -1;
    int32_t          latched_goal_cnt    = -1;
};
static AmiensBridgeTrackState g_amiens_bridge_track{};

static void ResetAmiensBridgeTrack(const BrainCore* owner) noexcept {
    if (g_amiens_bridge_track.owner == owner || g_amiens_bridge_track.owner == nullptr) {
        g_amiens_bridge_track       = AmiensBridgeTrackState{};
        g_amiens_bridge_track.owner = owner;
        ResetV04AmiensDiag();
    }
}

// Smoke Batch 3: 10Hz (每 3 ticks) 世界烟幕实体去重同步器（按 BrainCore 实例隔离，不改 BrainCore 头文件 ABI）
struct WorldSmokeTrackEntry {
    uintptr_t entity_key     = 0ULL;
    Vec3      last_pos{};
    float     radius_m       = 6.5f;
    uint64_t  expire_tick    = 0ULL;
    uint64_t  last_seen_tick = 0ULL;
};

struct WorldSmokeSyncState {
    const BrainCore*     owner          = nullptr;
    uint64_t             last_poll_tick = 0ULL;
    uint32_t             cursor         = 0U;
    WorldSmokeTrackEntry entries[32]{};
};
static WorldSmokeSyncState g_world_smoke_sync{};

static void ResetWorldSmokeSyncTrack(const BrainCore* owner) noexcept {
    if (g_world_smoke_sync.owner == owner || g_world_smoke_sync.owner == nullptr) {
        g_world_smoke_sync       = WorldSmokeSyncState{};
        g_world_smoke_sync.owner = owner;
    }
}

static uintptr_t QuantizeWorldSmokePosKey(const Vec3& p) noexcept {
    const uint64_t qx = static_cast<uint64_t>(static_cast<uint32_t>(FastFloorI32(p.x * 0.5f + 0.5f))) & 0xFFFFFULL;
    const uint64_t qy = static_cast<uint64_t>(static_cast<uint32_t>(FastFloorI32(p.y * 0.5f + 0.5f))) & 0xFFFULL;
    const uint64_t qz = static_cast<uint64_t>(static_cast<uint32_t>(FastFloorI32(p.z * 0.5f + 0.5f))) & 0xFFFFFULL;
    return static_cast<uintptr_t>((1ULL << 60) | (qx << 32) | (qy << 20) | qz);
}

static void PollWorldSmokeEntitiesOnTick(const BrainCore* owner,
                                         ISpawnRuntimeExt* srt,
                                         TargetingAggroSystem& targeting,
                                         BrainSharedState& shared,
                                         uint64_t now_tick) noexcept {
    if (srt == nullptr || shared.enable == 0U || (shared.targeting_flags & kTargetingFlagSmoke) == 0U) {
        return;
    }
    if (g_world_smoke_sync.owner != owner) {
        g_world_smoke_sync       = WorldSmokeSyncState{};
        g_world_smoke_sync.owner = owner;
    }
    if (g_world_smoke_sync.last_poll_tick != 0ULL &&
        now_tick >= g_world_smoke_sync.last_poll_tick &&
        (now_tick - g_world_smoke_sync.last_poll_tick) < 3ULL) {
        return;
    }
    g_world_smoke_sync.last_poll_tick = now_tick;

    WorldSmokeEntitySnap snaps[16]{};
    const int32_t raw_cnt = srt->ReadWorldSmokeEntities(snaps, 16);
    const int32_t cnt = (raw_cnt < 0) ? 0 : ((raw_cnt > 16) ? 16 : raw_cnt);
    for (int32_t i = 0; i < cnt; ++i) {
        const WorldSmokeEntitySnap& s = snaps[i];
        if (!std::isfinite(s.pos.x) || !std::isfinite(s.pos.y) || !std::isfinite(s.pos.z)) {
            continue;
        }
        const float rad = (std::isfinite(s.radius_m) && s.radius_m >= 3.0f && s.radius_m <= 12.0f)
                              ? s.radius_m
                              : kSmokeHandRadiusM;
        const uintptr_t key = (s.entity_key != 0ULL) ? s.entity_key : QuantizeWorldSmokePosKey(s.pos);

        bool matched = false;
        for (int32_t k = 0; k < 32; ++k) {
            WorldSmokeTrackEntry& e = g_world_smoke_sync.entries[k];
            if (e.entity_key == 0ULL || now_tick >= e.expire_tick) {
                continue;
            }
            if (e.entity_key == key) {
                e.last_seen_tick = now_tick;
                const float moved = std::hypot(s.pos.x - e.last_pos.x, s.pos.z - e.last_pos.z);
                if (moved >= 3.2f || std::fabs(s.pos.y - e.last_pos.y) >= 2.2f) {
                    e.last_pos = s.pos;
                    e.radius_m = rad;
                    // 滚动烟罐/移动烟源位移 >=3.2m：刷新空间烟云覆盖，不重复累加 world_entity_smoke_added 计数
                    targeting.AddSmokeCloudEx(s.pos, now_tick, 0U, 240U, rad, 4.2f, 2.5f, 0U, kSmokeFadeTicks, 3U);
                }
                matched = true;
                break;
            }
            if (s.entity_key == 0ULL &&
                std::hypot(s.pos.x - e.last_pos.x, s.pos.z - e.last_pos.z) <= 3.2f &&
                std::fabs(s.pos.y - e.last_pos.y) <= 2.5f) {
                e.last_seen_tick = now_tick;
                matched = true;
                break;
            }
        }
        if (matched) {
            continue;
        }

        const bool already_covered = targeting.HasSmokeNearPoint(s.pos, 3.0f, now_tick);
        int32_t slot = -1;
        const uint32_t start_idx = g_world_smoke_sync.cursor % 32U;
        for (uint32_t step = 0U; step < 32U; ++step) {
            const int32_t idx = static_cast<int32_t>((start_idx + step) % 32U);
            if (g_world_smoke_sync.entries[idx].entity_key == 0ULL ||
                now_tick >= g_world_smoke_sync.entries[idx].expire_tick) {
                slot = idx;
                break;
            }
        }
        if (slot < 0) {
            slot = static_cast<int32_t>(start_idx);
        }
        g_world_smoke_sync.cursor = (static_cast<uint32_t>(slot) + 1U) % 32U;
        g_world_smoke_sync.entries[slot] = WorldSmokeTrackEntry{
            key,
            s.pos,
            rad,
            now_tick + 540ULL,
            now_tick
        };

        if (!already_covered) {
            targeting.AddSmokeCloudEx(s.pos, now_tick, 0U, 540U, rad, 4.2f, 2.5f, 0U, kSmokeFadeTicks, 3U);
            ++g_v04_smoke_diag.world_entity_smoke_added;
            ++shared.smoke_clouds_added;
        }
    }
}

static bool MatchAmiensRigidGoalFingerprint(const Vec3* pts, int32_t cnt) noexcept {
    if (pts == nullptr || cnt < 3) {
        return false;
    }
    constexpr float kTol2 = 3.5f * 3.5f;
    bool has_c = false;
    bool has_d = false;
    Vec3 c_pos{};
    Vec3 d_pos{};
    bool has_aux = false;
    static constexpr float kAuxX[5] = {  31.40f,  -58.60f, 133.40f, -182.60f,  225.16f };
    static constexpr float kAuxZ[5] = {  59.07f, -108.93f,  55.07f,  -94.93f, -126.62f };

    for (int32_t i = 0; i < cnt; ++i) {
        const float dcx = pts[i].x - (-26.60f);
        const float dcz = pts[i].z - (-38.93f);
        if (!has_c && (dcx * dcx + dcz * dcz) <= kTol2) {
            has_c = true;
            c_pos = pts[i];
        }
        const float ddx = pts[i].x - 37.40f;
        const float ddz = pts[i].z - (-38.93f);
        if (!has_d && (ddx * ddx + ddz * ddz) <= kTol2) {
            has_d = true;
            d_pos = pts[i];
        }
        if (!has_aux) {
            for (int32_t a = 0; a < 5; ++a) {
                const float ax = pts[i].x - kAuxX[a];
                const float az = pts[i].z - kAuxZ[a];
                if ((ax * ax + az * az) <= kTol2) {
                    has_aux = true;
                    break;
                }
            }
        }
    }
    if (!has_c || !has_d || !has_aux) {
        return false;
    }
    const float cd_dx = c_pos.x - d_pos.x;
    const float cd_dz = c_pos.z - d_pos.z;
    const float cd_dist = std::sqrt(cd_dx * cd_dx + cd_dz * cd_dz);
    return (cd_dist >= 60.5f && cd_dist <= 67.5f);
}

static void UpdateAmiensMapLockAndPortals(const BrainCore* owner,
                                          IBf1Runtime& rt,
                                          uintptr_t dinput8_base,
                                          uint32_t cur_gen,
                                          int32_t raw_goal_cnt,
                                          bool l1_ops_mode,
                                          const BrainSharedState& shared,
                                          NavSemanticMap& nav_sem) noexcept {
    if ((shared.phase2_flags & kPhase2FlagDisableAmiensUpper) != 0U) {
        nav_sem.SetAmiensCdActive(false);
        ResetAmiensBridgeTrack(owner);
        g_v04_amiens_diag.built_slots = static_cast<uint32_t>(nav_sem.GetBuiltSlotCount());
        return;
    }
    // Patch B 最高优先级隔离红线：严锁“仅征服模式亚眠 (MP_Amiens && Conquest && !Operations)”生效；
    // 行动模式亚眠与任意其他地图必须 100% amiens_cd_active_ == false！
    OpsSectorInfo ops_info{};
    const bool has_ops_info = rt.ReadOpsSectorInfo(ops_info);
    const int32_t game_mode =
        (dinput8_base != 0ULL) ? V04ReadGameMode(dinput8_base)
                               : static_cast<int32_t>(ops_info.native_mode_word);
    const bool ops_mode_active =
        l1_ops_mode ||
        (shared.ops_mode_active != 0U) ||
        (has_ops_info && ops_info.valid) ||
        (ops_info.native_mode_word == 2U) ||
        (game_mode == 2);
    const bool is_conquest_mode =
        !ops_mode_active &&
        ((dinput8_base != 0ULL) ? (game_mode == 1) : (game_mode == 0 || game_mode == 1));
    if (!is_conquest_mode) {
        nav_sem.SetAmiensCdActive(false);
        g_v04_amiens_diag.amiens_active = 0U;
        g_v04_amiens_diag.built_slots   = static_cast<uint32_t>(nav_sem.GetBuiltSlotCount());
        return;
    }
    if (g_amiens_bridge_track.owner != owner) {
        g_amiens_bridge_track       = AmiensBridgeTrackState{};
        g_amiens_bridge_track.owner = owner;
        ResetV04AmiensDiag();
    }

    const int32_t cur_built_slots = nav_sem.GetBuiltSlotCount();
    if (g_amiens_bridge_track.latched &&
        g_amiens_bridge_track.latched_gen == cur_gen &&
        g_amiens_bridge_track.latched_slot_cnt == cur_built_slots &&
        g_amiens_bridge_track.latched_goal_cnt == raw_goal_cnt) {
        nav_sem.SetAmiensCdActive(g_amiens_bridge_track.latched_is_amiens);
        g_v04_amiens_diag.amiens_active = g_amiens_bridge_track.latched_is_amiens ? 1U : 0U;
        g_v04_amiens_diag.lock_source   = g_amiens_bridge_track.latched_lock_source;
        g_v04_amiens_diag.built_slots   = static_cast<uint32_t>(cur_built_slots);
        return;
    }

    bool is_amiens = false;
    bool resolved_by_primary = false;
    bool trans_active = false;
#if defined(_WIN32)
    char short_name[48]{};
    bool has_levels_dir = false;
    const uintptr_t bf1_base = rt.GetBf1ExeBase();
    if (SehReadNativeMapShortName(
            dinput8_base, bf1_base, short_name, sizeof(short_name), &has_levels_dir, &trans_active)) {
        const bool valid_level_name =
            has_levels_dir ||
            (std::strncmp(short_name, "mp_", 3U) == 0) ||
            (std::strncmp(short_name, "sp_", 3U) == 0);
        if (valid_level_name) {
            // 主锁读出包含 "levels/" 或末尾短名以 "mp_"/"sp_" 开头的有效关卡名：!= "mp_amiens" 立即一票否决，绝不降级查坐标指纹！
            resolved_by_primary = true;
            is_amiens = (std::strcmp(short_name, "mp_amiens") == 0);
        }
    }
#endif

    if (!resolved_by_primary && !trans_active) {
        // 副锁兜底：全量 GoalArray 三锚点刚体几何指纹 (容差 <=3.5m) + 存在 cell_size <= 0.60f 细子网格双校验
        if (nav_sem.HasFineBuildingSubmesh(0.60f)) {
            Vec3 all_goals[MAX_GOALS]{};
            int32_t gcnt = 0;
#if defined(_WIN32)
            if (IsValidUserPtr(dinput8_base)) {
                gcnt = SehReadAllRawGoalPositions(dinput8_base, all_goals, MAX_GOALS);
            }
#endif
            if (gcnt == 0) {
                const int32_t n_rt = std::min(MAX_GOALS, std::max(0, raw_goal_cnt));
                uint64_t dummy_skips = 0ULL;
                for (int32_t g = 0; g < n_rt; ++g) {
                    GoalInfo gi{};
                    if (rt.ReadGoal(g, gi, dummy_skips) &&
                        std::isfinite(gi.pos.x) && std::isfinite(gi.pos.y) && std::isfinite(gi.pos.z)) {
                        all_goals[gcnt++] = gi.pos;
                    }
                }
            }
            is_amiens = MatchAmiensRigidGoalFingerprint(all_goals, gcnt);
        }
    }

    const uint32_t cur_lock_source = is_amiens ? (resolved_by_primary ? 1U : 2U) : 0U;
    if (!trans_active && (resolved_by_primary || cur_built_slots > 0 || raw_goal_cnt > 0)) {
        g_amiens_bridge_track.latched             = true;
        g_amiens_bridge_track.latched_is_amiens   = is_amiens;
        g_amiens_bridge_track.latched_lock_source = cur_lock_source;
        g_amiens_bridge_track.latched_gen         = cur_gen;
        g_amiens_bridge_track.latched_slot_cnt    = cur_built_slots;
        g_amiens_bridge_track.latched_goal_cnt    = raw_goal_cnt;
    }

    g_v04_amiens_diag.amiens_active = is_amiens ? 1U : 0U;
    g_v04_amiens_diag.lock_source   = cur_lock_source;
    g_v04_amiens_diag.built_slots   = static_cast<uint32_t>(cur_built_slots);

    if (!is_amiens) {
        nav_sem.SetAmiensCdActive(false);
        return;
    }

    nav_sem.SetAmiensCdActive(true);
    if (cur_built_slots > g_amiens_bridge_track.last_slot_count) {
        nav_sem.BridgeAmiensCrossMeshPortals();
        g_amiens_bridge_track.last_slot_count = cur_built_slots;
        ++g_amiens_bridge_track.bridge_runs;
    } else {
        nav_sem.SyncAmiensDiagTopology();
    }
}

} // namespace

BrainCore::BrainCore() noexcept {
    InitBrainSharedStateDefaults(shared_);
    rt_ = &live_rt_;
    l1_.Reset();
    l2_.Reset();
    l3_.Reset();
    combat_.Reset();
    identity_.Reset();
    atlas_.Reset();
    targeting_.Reset();
    phase2_.Reset();
    p1_team_supply_.Reset();
    last_p1_frame_tick_ = ~0ULL;
    l1_.SetAtlas(&atlas_);
    l1_.SetSemanticMap(&nav_sem_);
    telemetry_.Reset();
    has_prev_goals_      = false;
    prev_valid_goals_    = 0;
    prev_first_goal_pos_ = Vec3{};
    prev_alive_count_    = 0;
    active_map_id_       = 0;
    l2_.ClearStaticBans();
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        bot_track_[i] = BotTrackState{};
    }
    last_synced_preset_  = 0xFFFFFFFFU;
    last_rank_sync_tick_ = 0ULL;
    active_path_slot_cnt_ = 0;
    last_book_decay_tick_ = 0ULL;
    last_heat_decay_tick_ = 0ULL;
    cached_now_tick_      = 0ULL;
    round_freeze_active_  = false;
    freeze_sample_valid_  = false;
    freeze_sample_tick_   = 0ULL;
    cached_dot_cnt_       = 0;
    dot_snap_cnt_[0]      = 0;
    dot_snap_cnt_[1]      = 0;
    dot_snap_active_.store(0U, std::memory_order_relaxed);
    dot_cache_tick_       = 0ULL;
    dot_cache_valid_      = false;
    prev_frame_tick_      = 0ULL;
    prev_round_gen_       = 0U;
    round_state_dirty_    = false;
    for (int32_t h = 0; h < PATH_SLOT_HASH_SIZE; ++h) {
        path_slot_hash_[h] = -1;
    }
    last_edge_ps_ptr_     = nullptr;
    last_edge_ps_tick_    = 0ULL;
    last_edge_bot_idx_    = -1;
    last_edge_team_       = 0;
    last_edge_class_      = 0;
    last_edge_hi_         = 0U;
    last_edge_flanker_    = 0U;
    last_edge_flank_lane_ = 0U;
    cached_nav_ptr_       = nullptr;
    cached_nav_inv_w_     = 0.0;
    cached_nav_full_      = false;
    cached_nav_tick_      = 0ULL;
    auto_spot_.Reset();
    ResetAmiensBridgeTrack(this);
    ResetWorldSmokeSyncTrack(this);
    path_budget_          = PathBudgetState{};
    perf_                 = HookPerfStats{};
    for (int32_t t = 0; t < 2; ++t) {
        recent_spawn_cursor_[t] = 0;
        for (int32_t r = 0; r < MAX_RECENT_SPAWNS; ++r) {
            recent_spawns_[t][r] = RecentSpawnRec{};
        }
        for (int32_t h = 0; h < CROWD_HASH_SIZE; ++h) {
            crowd_hash_[t][h] = 0U;
        }
        for (int32_t k = 0; k < PATH_BOOK_SIZE; ++k) {
            path_book_[t][k]   = 0U;
            threat_heat_[t][k] = 0U;
        }
    }
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        bot_path_sig_[i]          = 0U;
        chase_active_until_[i]    = 0ULL;
        chase_cd_until_[i]        = 0ULL;
        freeze_anchor_[i]         = Vec3{};
        freeze_anchor_alive_[i]   = false;
        spawn_tick_[i]            = 0ULL;
        ops_push_into_zone_[i]    = 0U;
        ops_sprint_approach_[i]   = 0U;
        ops_smoke_push_[i]        = 0U;
        ops_rear_no_sup_yield_[i] = 0U;
        rear_idle_ticks_[i]       = 0U;
        rear_anchor_dist_[i]      = 0.0f;
        provost_replan_cd_[i]        = 0ULL;
        passthrough_stuck_ticks_[i]  = 0U;
        passthrough_stuck_anchor_[i] = Vec3{};
        passthrough_stuck_cd_[i]     = 0ULL;
        hook_n_recent_[i]            = RecentHookNRec{};
    }
    phase2_.Reset();
    ResetSpawnSelectState(0U, 0ULL);
    ops_telemetry_         = V04OpsTelemetryStats{};
    ops_telemetry_.magic   = 0x344F5053U;
    ops_telemetry_.version = 2U;
}

void BrainCore::Reset() noexcept {
    InitBrainSharedStateDefaults(shared_);
    l1_.Reset();
    l2_.Reset();
    l3_.Reset();
    combat_.Reset();
    identity_.Reset();
    atlas_.Reset();
    targeting_.Reset();
    phase2_.Reset();
    p1_team_supply_.Reset();
    last_p1_frame_tick_ = ~0ULL;
    l1_.SetAtlas(&atlas_);
    l1_.SetSemanticMap(&nav_sem_);
    telemetry_.Reset();
    has_prev_goals_      = false;
    prev_valid_goals_    = 0;
    prev_first_goal_pos_ = Vec3{};
    prev_alive_count_    = 0;
    active_map_id_       = 0;
    l2_.ClearStaticBans();
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        bot_track_[i]           = BotTrackState{};
        bot_path_sig_[i]        = 0U;
        chase_active_until_[i]  = 0ULL;
        chase_cd_until_[i]      = 0ULL;
        stance_[i]              = BotStanceState{};
        freeze_anchor_[i]       = Vec3{};
        freeze_anchor_alive_[i]   = false;
        spawn_tick_[i]            = 0ULL;
        ops_push_into_zone_[i]    = 0U;
        ops_sprint_approach_[i]   = 0U;
        ops_smoke_push_[i]        = 0U;
        ops_rear_no_sup_yield_[i] = 0U;
        rear_idle_ticks_[i]       = 0U;
        rear_anchor_dist_[i]      = 0.0f;
        provost_replan_cd_[i]        = 0ULL;
        passthrough_stuck_ticks_[i]  = 0U;
        passthrough_stuck_anchor_[i] = Vec3{};
        passthrough_stuck_cd_[i]     = 0ULL;
        hook_n_recent_[i]            = RecentHookNRec{};
    }
    ResetV04OpsStats();
    ResetV04LethalDiagStats();
    ResetSpawnSelectState(0U, 0ULL);
    ops_telemetry_         = V04OpsTelemetryStats{};
    ops_telemetry_.magic   = 0x344F5053U;
    ops_telemetry_.version = 2U;
    last_ops_epoch_         = 0U;
    ops_epoch_change_tick_  = 0ULL;
    ops_initial_grace_done_ = false;
    if (rt_ != nullptr) {
        rt_->ClearVirtualRankDeltas();
    }
    last_synced_preset_     = 0xFFFFFFFFU;
    last_rank_sync_tick_  = 0ULL;
    active_path_slot_cnt_ = 0;
    last_book_decay_tick_ = 0ULL;
    last_heat_decay_tick_ = 0ULL;
    cached_now_tick_      = 0ULL;
    round_freeze_active_  = false;
    freeze_sample_valid_  = false;
    freeze_sample_tick_   = 0ULL;
    cached_dot_cnt_       = 0;
    dot_snap_cnt_[0]      = 0;
    dot_snap_cnt_[1]      = 0;
    dot_snap_active_.store(0U, std::memory_order_relaxed);
    dot_cache_tick_       = 0ULL;
    dot_cache_valid_      = false;
    prev_frame_tick_      = 0ULL;
    prev_round_gen_       = 0U;
    round_state_dirty_    = false;
    for (int32_t h = 0; h < PATH_SLOT_HASH_SIZE; ++h) {
        path_slot_hash_[h] = -1;
    }
    last_edge_ps_ptr_     = nullptr;
    last_edge_ps_tick_    = 0ULL;
    last_edge_bot_idx_    = -1;
    last_edge_team_       = 0;
    last_edge_class_      = 0;
    last_edge_hi_         = 0U;
    last_edge_flanker_    = 0U;
    last_edge_flank_lane_ = 0U;
    cached_nav_ptr_       = nullptr;
    cached_nav_inv_w_     = 0.0;
    cached_nav_full_      = false;
    cached_nav_tick_      = 0ULL;
    auto_spot_.Reset();
    ResetAmiensBridgeTrack(this);
    ResetWorldSmokeSyncTrack(this);
    nav_sem_.Reset();
    path_budget_          = PathBudgetState{};
    perf_                 = HookPerfStats{};
    for (int32_t t = 0; t < 2; ++t) {
        recent_spawn_cursor_[t] = 0;
        for (int32_t r = 0; r < MAX_RECENT_SPAWNS; ++r) {
            recent_spawns_[t][r] = RecentSpawnRec{};
        }
        for (int32_t h = 0; h < CROWD_HASH_SIZE; ++h) {
            crowd_hash_[t][h] = 0U;
        }
        for (int32_t k = 0; k < PATH_BOOK_SIZE; ++k) {
            path_book_[t][k]   = 0U;
            threat_heat_[t][k] = 0U;
        }
    }
}

void BrainCore::ResetRoundState() noexcept {
    nav_sem_.SetAmiensCdActive(false);
    ResetAmiensBridgeTrack(this);
    ResetWorldSmokeSyncTrack(this);
    l1_.Reset();
    l2_.Reset();
    if (rt_ != nullptr) {
        l3_.ResetAll(*rt_);
        phase2_.ReleaseAllSmokeInputs(*rt_);
        phase2_.ReleaseAllGadgetInputs(*rt_);
        rt_->ClearVirtualRankDeltas();
    } else {
        l3_.Reset();
    }
    last_synced_preset_  = 0xFFFFFFFFU;
    last_rank_sync_tick_ = 0ULL;
    combat_.Reset();
    identity_.Reset();
    targeting_.Reset();
    phase2_.Reset();
    auto_spot_.Reset();
    p1_team_supply_.OnMapOrRoundReset();
    path_budget_ = PathBudgetState{};
    const uint32_t next_slot = 1U - (dot_snap_active_.load(std::memory_order_relaxed) & 1U);
    dot_snap_cnt_[next_slot] = 0;
    dot_snap_active_.store(next_slot, std::memory_order_release);
    dot_snap_cnt_[1U - next_slot] = 0;
    cached_dot_cnt_  = 0;
    dot_cache_tick_  = 0ULL;
    dot_cache_valid_ = false;
    active_path_slot_cnt_ = 0;
    last_global_bot_count_    = 0U;
    last_global_bot_gen_      = 0xFFFFFFFFU;
    last_p1_cap_seeded_gen_   = 0xFFFFFFFFU;
    native_cap_baseline_      = 0xFFFFFFFFU;
    in_match_setbot_override_ = 0xFFFFFFFFU;
    last_p1_frame_tick_       = ~0ULL;
    for (int32_t s = 0; s < MAX_ACTIVE_PATH_SLOTS; ++s) {
        active_path_slots_[s] = ActivePathSlot{};
    }
    for (int32_t h = 0; h < PATH_SLOT_HASH_SIZE; ++h) {
        path_slot_hash_[h] = -1;
    }
    last_edge_ps_ptr_  = nullptr;
    last_edge_ps_tick_ = 0ULL;
    last_edge_bot_idx_ = -1;
    cached_nav_ptr_    = nullptr;
    cached_nav_full_   = false;
    cached_nav_tick_   = 0ULL;
    nav_sem_.Reset();
    shared_.guard_skips         = 0ULL;
    shared_.tps_protect_mask[0] = 0ULL;
    shared_.tps_protect_mask[1] = 0ULL;
    shared_.ops_mode_active     = 0U;
    shared_.ops_retreat_active  = 0U;
    shared_.ops_defender_team   = 0;
    shared_.ops_attacker_team   = 0;
    shared_.ops_prev_poly_count = 0U;
    shared_.ops_sector_epoch    = 0U;
    shared_.ops_sector_stall_sec = 0U;
    shared_.ops_flags           = 0U;
    shared_.ops_active_goal_mask = 0ULL;
    shared_.ops_prev_goal_mask  = 0ULL;
    shared_.ops_rear_gate_m     = 0.0f;
    shared_.ops_escalation_tier  = 0U;
    shared_.ops_retreat_allows   = 0ULL;
    shared_.ops_class_rewrites   = 0ULL;
    shared_.hook_o_enter_count   = 0U;
    shared_.hook_o_ret_miss_count = 0U;
    shared_.hook_o_last_miss_rva = 0U;
    ResetV04OpsStats();
    ResetV04LethalDiagStats();
    ResetSpawnSelectState(0U, 0ULL);
    ops_telemetry_         = V04OpsTelemetryStats{};
    ops_telemetry_.magic   = 0x344F5053U;
    ops_telemetry_.version = 2U;
    last_ops_epoch_         = 0U;
    ops_epoch_change_tick_  = 0ULL;
    ops_initial_grace_done_ = false;
    has_prev_goals_    = false;
    prev_valid_goals_  = 0;
    prev_total_goals_  = 0;
    prev_alive_count_  = 0;
    for (int32_t t = 0; t < 2; ++t) {
        recent_spawn_cursor_[t] = 0;
        for (int32_t r = 0; r < MAX_RECENT_SPAWNS; ++r) {
            recent_spawns_[t][r] = RecentSpawnRec{};
        }
        for (int32_t h = 0; h < CROWD_HASH_SIZE; ++h) {
            crowd_hash_[t][h] = 0U;
        }
        for (int32_t k = 0; k < PATH_BOOK_SIZE; ++k) {
            path_book_[t][k]   = 0U;
            threat_heat_[t][k] = 0U;
        }
    }
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        bot_track_[i]           = BotTrackState{};
        bot_path_sig_[i]        = 0U;
        chase_active_until_[i]  = 0ULL;
        chase_cd_until_[i]      = 0ULL;
        chase_anchor_[i]        = Vec3{};
        chase_anchor_tick_[i]   = 0ULL;
        cover_retreat_until_[i] = 0ULL;
        cover_retreat_cd_[i]    = 0ULL;
        cover_retreat_pos_[i]   = Vec3{};
        freeze_anchor_alive_[i] = false;
        spawn_tick_[i]          = 0ULL;
        stance_[i]              = BotStanceState{};
        gas_mask_grace_until_[i]  = 0ULL;
        chase_lat_pref_[i]        = 0;
        preaim_active_[i]         = 0U;
        ops_push_into_zone_[i]    = 0U;
        ops_sprint_approach_[i]   = 0U;
        ops_smoke_push_[i]        = 0U;
        ops_rear_no_sup_yield_[i] = 0U;
        rear_idle_ticks_[i]       = 0U;
        rear_anchor_dist_[i]      = 0.0f;
        provost_replan_cd_[i]        = 0ULL;
        passthrough_stuck_ticks_[i]  = 0U;
        passthrough_stuck_anchor_[i] = Vec3{};
        passthrough_stuck_cd_[i]     = 0ULL;
        hook_n_recent_[i]            = RecentHookNRec{};
    }
    round_freeze_active_ = false;
    freeze_sample_valid_ = false;
    freeze_sample_tick_  = 0ULL;
    round_state_dirty_   = false;
}

void BrainCore::SyncBotRanksForPreset() noexcept {
    if (rt_ == nullptr) {
        return;
    }
    if (shared_.combat_enable == 0U) {
        rt_->ClearVirtualRankDeltas();
        return;
    }
    const uint32_t preset = shared_.difficulty_preset;
    const uint64_t now_tick = rt_->GetNowTick();
    const bool preset_changed = (preset != last_synced_preset_);
    const bool periodic_check = (last_rank_sync_tick_ == 0ULL) ||
                                (now_tick < last_rank_sync_tick_) ||
                                ((now_tick - last_rank_sync_tick_) >= 60ULL);
    if (!preset_changed && !periodic_check) {
        return;
    }
    int32_t bot_cnt = rt_->GetBotCount();
    if (bot_cnt <= 0) {
        rt_->ClearVirtualRankDeltas();
        return;
    }
    if (bot_cnt > MAX_BOTS) {
        bot_cnt = MAX_BOTS;
    }
    int32_t ops_atk_rank_delta = 0;
    int32_t ops_def_rank_delta = 0;
    int32_t live_mode_for_rank = 0;
    if (rt_ == &live_rt_) {
        live_mode_for_rank = V04ReadGameMode(live_rt_.GetBf1BotBase());
    } else {
        OpsSectorInfo probe_ops{};
        (void)rt_->ReadOpsSectorInfo(probe_ops);
        live_mode_for_rank = static_cast<int32_t>(probe_ops.native_mode_word);
    }
    const bool ops_active = l1_.IsOperationsMode() && (live_mode_for_rank == 0 || live_mode_for_rank == 2);
    const int32_t ops_atk_team = l1_.GetAttackerTeam();
    const int32_t ops_def_team = l1_.GetDefenderTeam();
    if (ops_active && (ops_atk_team == 1 || ops_atk_team == 2) &&
        (ops_def_team == 1 || ops_def_team == 2) && ops_atk_team != ops_def_team) {
        // v2.1.1 红队定稿: 攻守滑块完全正交独立（GetEffectiveOpsAtk/DefStrength 已独立完成单边手调 + 对侧自动平衡），
        // 统一线性映射至非越界感知安全虚拟等级区间 [-35, +35]，不改枪械散布/伤害、绝不开挂。
        const int32_t eff_atk = l1_.GetEffectiveOpsAtkStrength();
        const int32_t eff_def = l1_.GetEffectiveOpsDefStrength();
        ops_atk_rank_delta = static_cast<int32_t>(std::lround(static_cast<double>(eff_atk - 100) * 0.7));
        ops_def_rank_delta = static_cast<int32_t>(std::lround(static_cast<double>(eff_def - 100) * 0.7));
        if (ops_atk_rank_delta > 35) ops_atk_rank_delta = 35;
        if (ops_atk_rank_delta < -35) ops_atk_rank_delta = -35;
        if (ops_def_rank_delta > 35) ops_def_rank_delta = 35;
        if (ops_def_rank_delta < -35) ops_def_rank_delta = -35;
    }
    for (int32_t i = 0; i < bot_cnt; ++i) {
        const int32_t base_rank = ComputePresetBotRank(preset, i, bot_cnt);
        // 先清零虚拟偏移再读取原生表基线等级：RVA_V04_BOT_RANK_TABLE 仅在开局/切预设时一次性写入静态基线，局内 0 动态改写！
        rt_->SetBotVirtualRankDelta(i, 0);
        const int32_t cur_raw_rank = rt_->ReadBotRank(i);
        if (cur_raw_rank != base_rank) {
            rt_->WriteBotRank(i, base_rank);
        }
        int32_t v_delta = 0;
        if (ops_atk_rank_delta != 0 || ops_def_rank_delta != 0) {
            int32_t bteam = 0;
            const BotSnapshot& cached = l1_.GetCachedBot(i);
            if (cached.valid && (cached.team == 1 || cached.team == 2)) {
                bteam = cached.team;
            } else {
                BotSnapshot bs{};
                uint64_t dummy_skips = 0ULL;
                if (rt_->ReadBotSnapshot(i, bs, dummy_skips) && bs.valid && (bs.team == 1 || bs.team == 2)) {
                    bteam = bs.team;
                }
            }
            if (bteam == ops_atk_team) {
                v_delta = ops_atk_rank_delta;
            } else if (bteam == ops_def_team) {
                v_delta = ops_def_rank_delta;
            }
        }
        rt_->SetBotVirtualRankDelta(i, v_delta);
    }
    for (int32_t i = bot_cnt; i < MAX_BOTS; ++i) {
        rt_->SetBotVirtualRankDelta(i, 0);
    }
    last_synced_preset_  = preset;
    last_rank_sync_tick_ = now_tick;
}

void BrainCore::SetRuntime(IBf1Runtime* rt) noexcept {
    rt_ = (rt != nullptr) ? rt : &live_rt_;
}

void BrainCore::SetSpawnRuntime(ISpawnRuntimeExt* srt) noexcept {
    spawn_rt_ = srt;
}

ISpawnRuntimeExt* BrainCore::ResolveSpawnRuntime() noexcept {
    if (spawn_rt_ != nullptr) {
        return spawn_rt_;
    }
    if (rt_ == &live_rt_) {
        live_spawn_rt_.SetBase(live_rt_.GetBf1BotBase());
        return &live_spawn_rt_;
    }
    if (rt_ != nullptr) {
        if (auto* ext = dynamic_cast<ISpawnRuntimeExt*>(rt_)) {
            return ext;
        }
    }
    return nullptr;
}

const V04OpsTelemetryStats& BrainCore::GetOpsTelemetry() noexcept {
    // 同步 0x80B 基础 V04OpsStats 前缀，同时保留末尾 6 个 Hook P uint64_t 计数器
    std::memcpy(&ops_telemetry_, &g_v04_ops_stats, sizeof(V04OpsStats));
    ops_telemetry_.magic   = 0x344F5053U;
    ops_telemetry_.version = 2U;
    return ops_telemetry_;
}

void BrainCore::ResetSpawnSelectState(uint32_t gen, uintptr_t world) noexcept {
    spawn_state_gen_        = gen;
    spawn_state_world_      = world;
    spawn_blacklist_cursor_ = 0;
    for (uint32_t i = 0U; i < MAX_P1_BOT_ROSTER; ++i) {
        spawn_watchdog_[i] = BotSpawnWatchdog{};
    }
    for (int32_t i = 0; i < MAX_SPAWN_BLACKLIST; ++i) {
        spawn_blacklist_[i] = SpawnBlacklistRec{};
    }
    for (int32_t t = 0; t < 2; ++t) {
        recent_spawn_cursor_[t] = 0;
        for (int32_t r = 0; r < MAX_RECENT_SPAWNS; ++r) {
            recent_spawns_[t][r] = RecentSpawnRec{};
        }
        for (int32_t q = 0; q < MAX_HOME_RECAP_SQUADS; ++q) {
            home_recap_squads_[t][q] = HomeRecapSquadRec{};
        }
    }
}

void BrainCore::BlacklistSpawnEntity(uintptr_t sp_ptr, uint64_t expire_tick) noexcept {
    if (sp_ptr == 0ULL) return;
    for (int32_t i = 0; i < MAX_SPAWN_BLACKLIST; ++i) {
        if (spawn_blacklist_[i].sp_ptr == sp_ptr) {
            spawn_blacklist_[i].expire_tick = expire_tick;
            return;
        }
    }
    spawn_blacklist_[spawn_blacklist_cursor_] = SpawnBlacklistRec{sp_ptr, expire_tick};
    spawn_blacklist_cursor_ = (spawn_blacklist_cursor_ + 1) % MAX_SPAWN_BLACKLIST;
}

bool BrainCore::IsSpawnBlacklisted(uintptr_t sp_ptr, uint64_t now_tick) const noexcept {
    if (sp_ptr == 0ULL) return true;
    for (int32_t i = 0; i < MAX_SPAWN_BLACKLIST; ++i) {
        if (spawn_blacklist_[i].sp_ptr == sp_ptr && spawn_blacklist_[i].expire_tick > now_tick) {
            return true;
        }
    }
    return false;
}

void BrainCore::RecordRecentSpawnChoice(int32_t tslot, uintptr_t sp_ptr, const Vec3& pos, uint64_t now_tick) noexcept {
    if (tslot < 0 || tslot > 1 || sp_ptr == 0ULL) return;
    const int32_t cur = recent_spawn_cursor_[tslot];
    recent_spawns_[tslot][cur] = RecentSpawnRec{sp_ptr, pos, true, now_tick};
    recent_spawn_cursor_[tslot] = (cur + 1) % MAX_RECENT_SPAWNS;
}

void BrainCore::StepGlobalBotCapSlotForTest(volatile uint32_t* cap_slot, uint32_t cur_gen, uint8_t trans_flag) noexcept {
    if (shared_.enable == 0U || trans_flag != 0U || cap_slot == nullptr) {
        return;
    }
    const uint8_t desired = shared_.global_bot_count;
    if (desired == 0U) {
        last_global_bot_count_    = 0U;
        native_cap_baseline_      = 0xFFFFFFFFU;
        in_match_setbot_override_ = 0xFFFFFFFFU;
        last_written_bot_cap_     = 0xFFFFFFFFU;
        return;
    }
    if (cur_gen == 0U) {
        return;
    }
    const uint32_t cur_cap = *cap_slot;
    if (desired != last_global_bot_count_) {
        // 玩家拖动滑条改人数：立刻清掉旧 !setbot 覆盖并写入新值
        if (cur_gen != last_global_bot_gen_ && cur_cap != 0U && cur_cap != last_written_bot_cap_) {
            native_cap_baseline_ = cur_cap;
        }
        in_match_setbot_override_ = 0xFFFFFFFFU;
        *cap_slot                 = static_cast<uint32_t>(desired);
        last_global_bot_gen_      = cur_gen;
        last_global_bot_count_    = desired;
        last_p1_cap_seeded_gen_   = cur_gen;
        last_written_bot_cap_     = static_cast<uint32_t>(desired);
    } else if (cur_gen != last_global_bot_gen_) {
        // 新局首帧：若 cur_cap 为 .bss 0 或上局我方写入值，保持 baseline 未定，等 bf1bot 首次 30t ReadConfigInt 再锁定真实基线
        if (cur_cap != 0U && cur_cap != last_written_bot_cap_) {
            native_cap_baseline_ = cur_cap;
        } else {
            native_cap_baseline_ = 0xFFFFFFFFU;
        }
        in_match_setbot_override_ = 0xFFFFFFFFU;
        *cap_slot                 = static_cast<uint32_t>(desired);
        last_global_bot_gen_      = cur_gen;
        last_p1_cap_seeded_gen_   = cur_gen;
        last_written_bot_cap_     = static_cast<uint32_t>(desired);
    } else if (in_match_setbot_override_ == 0xFFFFFFFFU) {
        if (cur_cap != static_cast<uint32_t>(desired)) {
            if (native_cap_baseline_ == 0xFFFFFFFFU || cur_cap == native_cap_baseline_) {
                if (native_cap_baseline_ == 0xFFFFFFFFU) {
                    native_cap_baseline_ = cur_cap;
                }
                *cap_slot             = static_cast<uint32_t>(desired);
                last_written_bot_cap_ = static_cast<uint32_t>(desired);
            } else {
                // 偏离原生 config.txt 基线且 != desired：玩家在局内执行了 !setbot xx，放行
                in_match_setbot_override_ = cur_cap;
                native_cap_baseline_      = cur_cap;
            }
        }
    }
}

void BrainCore::OnFrameTick() noexcept {
    // S1-3 铁律：frame_ticks 必须无条件递增，确保大厅/切图/空房期间 v04_loader.py rollback 两帧屏障永不卡死
    ++shared_.frame_ticks;
    if (rt_ == nullptr) {
        return;
    }
    const uint64_t now_tick = rt_->GetNowTick();
    cached_now_tick_ = now_tick;

    uint32_t  cur_gen        = 0U;
    uint8_t   trans_flag     = 0U;
    int32_t   live_game_mode = 0;
    uintptr_t d8_base        = 0ULL;
    if (rt_ == &live_rt_) {
        const uintptr_t live_base = live_rt_.GetBf1BotBase();
        if (IsValidUserPtr(live_base)) {
            d8_base        = live_base;
            // 严禁对 uint32_t/uint8_t 整数状态调用指针过滤版 SafeReadPtr64 (小于 0x10000 会恒返回 0 导致换图/换模式失灵)！
            cur_gen        = V04ReadGeneration(d8_base);
            trans_flag     = V04ReadTransitionFlag(d8_base);
            live_game_mode = V04ReadGameMode(d8_base);
        }
    } else {
        OpsSectorInfo probe_ops{};
        (void)rt_->ReadOpsSectorInfo(probe_ops);
        live_game_mode = static_cast<int32_t>(probe_ops.native_mode_word);
    }
    const int32_t cur_bot_cnt   = rt_->GetBotCount();
    const bool tick_rewound     = (prev_frame_tick_ != 0ULL && now_tick < prev_frame_tick_);
    const bool gen_changed      = (prev_round_gen_ != 0U && cur_gen != 0U && cur_gen != prev_round_gen_);
    const bool mode_left_ops    = (live_game_mode != 0 && live_game_mode != 2 && l1_.IsOperationsMode());
    const bool empty_lobby      = (cur_bot_cnt <= 0);
    const bool in_transition    = (trans_flag != 0U);

    // P0-1 修复：必须先判定换局/回大厅并执行 ResetRoundState()，再推进 Bot 数量状态机，彻底杜绝同帧先写 *cap_ptr 后被重置引发基线自污染！
    if (tick_rewound || gen_changed || mode_left_ops || ((empty_lobby || in_transition) && round_state_dirty_)) {
        ResetRoundState();
    }
    prev_frame_tick_ = now_tick;
    if (cur_gen != 0U) {
        prev_round_gen_ = cur_gen;
    }
    if (d8_base != 0ULL && Abi().rva_native_bot_cap != 0ULL) {
        auto* cap_ptr = reinterpret_cast<volatile uint32_t*>(d8_base + Abi().rva_native_bot_cap);
        StepGlobalBotCapSlotForTest(cap_ptr, cur_gen, trans_flag);
    }
    // 独立服务器 (-server) 关键修复：DINPUT8 +0xecdaf 在 RoleFlag[0x4481FC]==1 时会 jne 跳过挂在 +0xecdbe 的 Hook R，
    // 因此由 30Hz 必跑的 Hook A (OnFrameTick) 同步驱动 OnP1TeamFrame，并通过 last_p1_frame_tick_ 保证主机模式同帧不重跑！
    if ((rt_ == &live_rt_ && d8_base != 0ULL) || custom_p1_backend_attached_) {
        OnP1TeamFrame(d8_base);
    }
    if (empty_lobby || in_transition) {
        // 大厅/切图/重进过渡期跳过业务寻路、改名与等级同步，防止 UAF 与过渡期 guard_skips 误计，但 frame_ticks 已推进
        return;
    }
    round_state_dirty_ = true;

    // V2.2: 只要 VU-Combat 启用，按当前 difficulty_preset 同步 Bot 真实等级表 (0x1808A0690)
    // 让记分板等级与实战枪法/反应 100% 一致（不受走线开关 enable 影响）
    if (shared_.combat_enable != 0U) {
        SyncBotRanksForPreset();
    } else {
        rt_->ClearVirtualRankDeltas();
    }
    // 原生 C++ 换图/新开局自动改名 + [PRO] 战排标签（原地安全覆写，与行动模式动态等级加减完全解耦）
    if (rt_ == &live_rt_) {
        identity_.OnFrameTick(*rt_, live_rt_.GetBf1BotBase(), now_tick, shared_.difficulty_preset);
    }
    if (shared_.enable == 0U) {
        l3_.ReleaseAllHeldJumps(*rt_);
        phase2_.ReleaseAllSmokeInputs(*rt_);
        phase2_.ReleaseAllGadgetInputs(*rt_);
        return;
    }

    // P1-3：换局 / 换图检测（valid_goals 归零、有效据点数变化或首个有效据点坐标变化 > 5.0m）
    int32_t goal_count = rt_->GetGoalCount();
    if (goal_count < 0) goal_count = 0;
    if (goal_count > MAX_GOALS) goal_count = MAX_GOALS;

    int32_t valid_goals = 0;
    bool has_first_goal = false;
    Vec3 first_goal_pos{};
    GoalInfo probed_goals[MAX_GOALS]{};
    uint64_t probe_skips = 0;
    for (int32_t g = 0; g < goal_count; ++g) {
        GoalInfo info{};
        if (rt_->ReadGoal(g, info, probe_skips) && info.valid) {
            if (!has_first_goal) {
                has_first_goal = true;
                first_goal_pos = info.pos;
            }
            probed_goals[valid_goals++] = info;
        }
    }

    const int32_t cur_total_goals = goal_count;
    const bool ops_in_progress = l1_.IsOperationsMode()
                                 && !tick_rewound && !gen_changed
                                 && (cur_bot_cnt > 0)
                                 && (prev_total_goals_ <= 0 || cur_total_goals == prev_total_goals_);

    bool map_or_round_changed = false;
    if (!ops_in_progress && has_prev_goals_) {
        if (valid_goals == 0 || valid_goals != prev_valid_goals_ ||
            (prev_total_goals_ > 0 && cur_total_goals != prev_total_goals_)) {
            map_or_round_changed = true;
        } else if (has_first_goal) {
            const float dx = first_goal_pos.x - prev_first_goal_pos_.x;
            const float dy = first_goal_pos.y - prev_first_goal_pos_.y;
            const float dz = first_goal_pos.z - prev_first_goal_pos_.z;
            if ((dx * dx + dy * dy + dz * dz) > (5.0f * 5.0f)) {
                map_or_round_changed = true;
            }
        }
    }

    if (map_or_round_changed) {
        ResetRoundState();
        round_state_dirty_ = true;
    }

    SyncMapStaticBans(probed_goals, valid_goals);

    if (ops_in_progress) {
        if (valid_goals > 0) {
            has_prev_goals_   = true;
            prev_valid_goals_ = valid_goals;
            if (has_first_goal) {
                prev_first_goal_pos_ = first_goal_pos;
            }
        }
        if (cur_total_goals > 0) {
            prev_total_goals_ = cur_total_goals;
        }
    } else {
        has_prev_goals_   = (valid_goals > 0);
        prev_valid_goals_ = valid_goals;
        if (has_first_goal) {
            prev_first_goal_pos_ = first_goal_pos;
        }
        if (cur_total_goals > 0) {
            prev_total_goals_ = cur_total_goals;
        }
    }

    // Stage 3 性能优化: 零 SEH 快速跳过已构建网格，仅对首次出现的新网格（含亚眠 3+ 子网格）一次性离线构建语义图！
    {
        const int32_t pre_bc = rt_->GetBotCount();
        for (int32_t bi = 0; bi < pre_bc && bi < MAX_BOTS; ++bi) {
            BotNav* bnav = rt_->GetBotNav(bi, shared_.guard_skips);
            if (bnav == nullptr || bnav->navmesh_ptr == nullptr) continue;
            if (nav_sem_.HasRawPtr(bnav->navmesh_ptr)) continue;
            NavMeshHeader pre_hdr{};
            (void)ResolveCachedNavHeader(bnav->navmesh_ptr, pre_hdr, cached_now_tick_);
        }
    }
    UpdateAmiensMapLockAndPortals(this,
                                  *rt_,
                                  (rt_ == &live_rt_) ? live_rt_.GetBf1BotBase() : 0ULL,
                                  cur_gen,
                                  cur_total_goals,
                                  l1_.IsOperationsMode(),
                                  shared_,
                                  nav_sem_);

    l1_.OnFrameTick(*rt_, shared_, l2_, telemetry_);
    l3_.UpdateBotVelocities(l1_, cached_now_tick_);

    // Stage 4A (S4-4): 同步 shared_.ops_* 状态与 g_v04_ops_stats 基础遥测
    const bool ops_active = l1_.IsOperationsMode();
    // Patch B 征服硬锁二次兜底：若本帧 L1 刚判定进入行动模式，立即关闸绝不残留 amiens_cd_active_
    if (ops_active && nav_sem_.IsAmiensCdActive()) {
        nav_sem_.SetAmiensCdActive(false);
        g_v04_amiens_diag.amiens_active = 0U;
        shared_.tps_protect_mask[1] = 0ULL;
    }
    // Patch B 主线程分帧射线验窗：仅征服亚眠激活时每帧校验 <=2 扇未验窗，剔除实心砖墙假窗并打标 LOS_FLAG/LOS_DUEL
    if (nav_sem_.IsAmiensCdActive() && !ops_active && rt_->IsRaycastBudgetExhausted() == 0U) {
        int32_t probe_bot = -1;
        const int32_t pbc = l1_.GetCachedBotCount();
        for (int32_t bi = 0; bi < pbc && bi < MAX_BOTS; ++bi) {
            const BotSnapshot& pb = l1_.GetCachedBot(bi);
            if (pb.valid && pb.alive) {
                probe_bot = bi;
                break;
            }
        }
        if (probe_bot >= 0) {
            for (int32_t step = 0; step < 2 && rt_->IsRaycastBudgetExhausted() == 0U; ++step) {
                AmiensWindowCandidate wc{};
                if (!nav_sem_.GetNextUnverifiedAmiensWindow(wc)) {
                    break;
                }
                const float flag_x = (wc.pos.x < 5.4f) ? -26.60f : 37.40f;
                const float flag_y = wc.pos.y - 3.6f;
                const float flag_z = -38.93f;
                const Vec3 eye_hi{wc.pos.x, wc.pos.y + 1.55f, wc.pos.z};
                const Vec3 eye_lo{wc.pos.x, wc.pos.y + 1.15f, wc.pos.z};
                bool los_flag = false;
                static constexpr float kOffX[3] = { 0.0f, -4.0f, 4.0f };
                for (int32_t k = 0; k < 3 && !los_flag && rt_->IsRaycastBudgetExhausted() == 0U; ++k) {
                    const Vec3 tgt{flag_x + kOffX[k], flag_y, flag_z};
                    if (rt_->BotRaycastClear(probe_bot, eye_hi, tgt, 0ULL, 0ULL) != 0U) {
                        los_flag = true;
                        break;
                    }
                    if (k == 0 && rt_->IsRaycastBudgetExhausted() == 0U &&
                        rt_->BotRaycastClear(probe_bot, eye_lo, tgt, 0ULL, 0ULL) != 0U) {
                        los_flag = true;
                        break;
                    }
                }
                bool los_duel = false;
                const float opp_z = (wc.pos.z > -42.0f) ? -61.5f : -24.5f;
                const Vec3 duel_tgt{wc.pos.x, wc.pos.y + 1.40f, opp_z};
                if (rt_->IsRaycastBudgetExhausted() == 0U) {
                    if (rt_->BotRaycastClear(probe_bot, eye_hi, duel_tgt, 0ULL, 0ULL) != 0U) {
                        los_duel = true;
                    }
                }
                nav_sem_.CommitAmiensWindowLos(wc.nav_id, wc.node_idx, los_flag, los_duel, duel_tgt, los_duel);
            }
        }
    }
    // Hotfix v3: 按模式与地图尺度设置烟雾阻断半径档位
    if (ops_active && !l1_.IsCompactMap()) {
        targeting_.SetSmokeCloudProfile(6.8f, 4.2f);
    } else if (ops_active) {
        targeting_.SetSmokeCloudProfile(6.2f, 3.8f);
    } else {
        targeting_.SetSmokeCloudProfile(5.8f, 3.5f);
    }
    const bool ops_retreat = ops_active && l1_.IsOpsRetreatActive();
    const int32_t ops_atk_team = ops_active ? l1_.GetAttackerTeam() : 0;
    const int32_t ops_def_team = ops_active ? l1_.GetDefenderTeam() : 0;
    const uint64_t ops_act_mask = ops_active ? l1_.GetOpsActiveGoalMask() : 0ULL;
    const float ops_stall_sec = ops_active ? l1_.GetOpsSectorStallSec() : 0.0f;
    const float ops_rear_gate = ops_active ? l1_.GetOpsRearGateDist() : 0.0f;
    uint32_t ops_rt_flags = 0U;
    if (ops_active) {
        if (l1_.IsOpsNativeMgrOk()) ops_rt_flags |= 0x01U;
        if (l1_.IsOpsMaskBlackout()) ops_rt_flags |= 0x02U;
        if (ops_rear_gate < 90.0f) ops_rt_flags |= 0x04U;
    }
    uint32_t ops_esc_tier = 0U;
    if (ops_active) {
        if (ops_stall_sec >= 90.0f) ops_esc_tier = 2U;
        else if (ops_stall_sec >= 45.0f) ops_esc_tier = 1U;
    }
    shared_.ops_mode_active      = ops_active ? 1U : 0U;
    shared_.ops_retreat_active   = ops_retreat ? 1U : 0U;
    shared_.ops_defender_team    = ops_def_team;
    shared_.ops_attacker_team    = ops_atk_team;
    shared_.ops_prev_poly_count  = ops_active ? l1_.GetOpsPrevPolyCount() : 0U;
    shared_.ops_sector_epoch     = ops_active ? l1_.GetOpsSectorEpoch() : 0U;
    shared_.ops_sector_stall_sec = (ops_stall_sec > 0.0f) ? static_cast<uint32_t>(ops_stall_sec) : 0U;
    shared_.ops_flags            = ops_rt_flags;
    shared_.ops_active_goal_mask = ops_act_mask;
    shared_.ops_prev_goal_mask   = ops_active ? l1_.GetOpsPrevGoalMask() : 0ULL;
    shared_.ops_rear_gate_m      = ops_rear_gate;
    shared_.ops_escalation_tier  = ops_esc_tier;

    // Stage 4 终极收官清理 (Clean-A Task 2.1): 征服模式 Hook I4 (@ 0x18018E960) 动态自适应宽放行
    // 审计结论：SHARED_OFF_UPPER_TPS_MASK (+0x228, shared_.tps_protect_mask[1]) 仅被 Hook I4 消费
    // （Hook I1/I2/I3 仅消费 +0x220 tps_protect_mask[0]），且 C++ 2F 高度/统计仅依赖 tps_is_upper 与 upper_tps_assigns/arrivals。
    // 在征服模式 (ops_mode_active == 0U) 下，按当前 6 槽异步 A* 实际在途搜索压力 (searching_cnt) 自适应调节跳过原生 1F 干线缓存名额：
    //   searching_cnt <= 2 -> 28 名；== 3 -> 18 名；== 4 -> 10 名；>= 5 -> 0 名（立即回退原生干线防 A* 洪水），
    // 按小队/奇偶轮转覆盖（不局限于 flank_lane==1），严守 fail_count == 0，绝不污染 upper_tps_assigns/arrivals 或 tps_protect_mask[0]。
    if (nav_sem_.IsAmiensCdActive()) {
        // Wave 1.2 + Patch B: 征服亚眠下 upper_tps_mask (tps_protect_mask[1]) 对距 2F TPS <= 60m 的真二楼 Bot 置位，
        // 并在 A* 空闲 (searching_cnt <= 3) 时为 C↔D 跨桥接力 CAP_CORE Bot 放行（单队<=6，严守 fail_count==0）
        const int32_t bot_cnt_am = (std::min)(l1_.GetCachedBotCount(), 64);
        int32_t searching_am = 0;
        for (int32_t i = 0; i < bot_cnt_am; ++i) {
            const BotNav* bnav = rt_->GetBotNav(i, shared_.guard_skips);
            if (bnav != nullptr && bnav->search_started != 0U) {
                ++searching_am;
            }
        }
        const uint64_t bridge_mask = nav_sem_.GetAmiensBridgeRelayMask();
        uint64_t am_upper_mask = 0ULL;
        int32_t bridge_team_cnt[2] = {0, 0};
        for (int32_t i = 0; i < bot_cnt_am; ++i) {
            const uint64_t bit = 1ULL << static_cast<uint32_t>(i);
            if ((shared_.tps_protect_mask[0] & bit) == 0ULL) continue;
            const BotSnapshot& bs = l1_.GetCachedBot(i);
            if (!bs.valid || !bs.alive) continue;
            const BotTacticalState& ts = l1_.GetTacticalState(i);
            if (ts.has_tps && ts.tps_is_upper) {
                const float dx = bs.pos.x - ts.tps_pos.x;
                const float dz = bs.pos.z - ts.tps_pos.z;
                if ((dx * dx + dz * dz) <= 60.0f * 60.0f) {
                    am_upper_mask |= bit;
                }
            } else if (searching_am <= 3 && (bridge_mask & bit) != 0ULL) {
                const BotNav* bnav = rt_->GetBotNav(i, shared_.guard_skips);
                const int32_t tslot_b = (bs.team == 1) ? 0 : ((bs.team == 2) ? 1 : -1);
                if (bnav != nullptr && bnav->fail_count == 0U &&
                    (tslot_b < 0 || bridge_team_cnt[tslot_b] < 6)) {
                    am_upper_mask |= bit;
                    if (tslot_b >= 0) {
                        ++bridge_team_cnt[tslot_b];
                    }
                }
            }
        }
        shared_.tps_protect_mask[1] = am_upper_mask;
    } else if (l1_.IsNavWriteAllowed()) {
        const int32_t bot_cnt_flk = (std::min)(l1_.GetCachedBotCount(), 64);
        int32_t searching_cnt = 0;
        for (int32_t i = 0; i < bot_cnt_flk; ++i) {
            const uint64_t bit = 1ULL << static_cast<uint32_t>(i);
            const BotSnapshot& bs = l1_.GetCachedBot(i);
            const BotTacticalState& ts = l1_.GetTacticalState(i);
            if (!bs.valid || !bs.alive) {
                shared_.tps_protect_mask[1] &= ~bit;
                continue;
            }
            if (!ts.tps_is_upper) {
                shared_.tps_protect_mask[1] &= ~bit;
            }
            const BotNav* bnav = rt_->GetBotNav(i, shared_.guard_skips);
            if (bnav != nullptr && bnav->search_started != 0U) {
                ++searching_cnt;
            }
        }
        int32_t max_conquest_skip = 0;
        if (searching_cnt <= 2) {
            max_conquest_skip = 28;
        } else if (searching_cnt == 3) {
            max_conquest_skip = 18;
        } else if (searching_cnt == 4) {
            max_conquest_skip = 10;
        }
        if (max_conquest_skip > 0 && bot_cnt_flk > 0) {
            const int32_t max_per_team = (max_conquest_skip + 1) / 2;
            const uint32_t rot_epoch   = static_cast<uint32_t>(cached_now_tick_ / 150ULL);
            const uint32_t rot_phase   = rot_epoch & 1U;
            const int32_t  rot_offset  = static_cast<int32_t>((rot_epoch * 7U) % static_cast<uint32_t>(bot_cnt_flk));
            int32_t total_selected     = 0;
            int32_t team_selected[2]   = {0, 0};
            // Pass 0: 优先覆盖高阶侧翼/偷点核心兵种 (rank>=100 && class 0/1/2 && (flank_lane!=2 || is_backcap))
            // Pass 1: 优先覆盖其余侧翼/偷点小队 (flank_lane==1 || is_backcap)
            // Pass 2: 覆盖当前轮转相位匹配的小队（同小队整体走 A* 分道，不局限于 flank_lane==1）
            // Pass 3: 若名额仍有余量，顺延覆盖其余 fail_count==0 常规 1F 存活 Bot
            for (int32_t pass = 0; pass < 4 && total_selected < max_conquest_skip; ++pass) {
                for (int32_t k = 0; k < bot_cnt_flk && total_selected < max_conquest_skip; ++k) {
                    const int32_t i = (k + rot_offset) % bot_cnt_flk;
                    const uint64_t bit = 1ULL << static_cast<uint32_t>(i);
                    if ((shared_.tps_protect_mask[1] & bit) != 0ULL) continue;
                    const BotSnapshot& bs = l1_.GetCachedBot(i);
                    if (!bs.valid || !bs.alive) continue;
                    const int32_t tslot_f = (bs.team == 1) ? 0 : ((bs.team == 2) ? 1 : -1);
                    if (tslot_f >= 0 && team_selected[tslot_f] >= max_per_team) continue;
                    const BotTacticalState& ts = l1_.GetTacticalState(i);
                    if (ts.tps_is_upper) continue; // 严禁与 2F 逻辑交叉
                    const BotNav* bnav = rt_->GetBotNav(i, shared_.guard_skips);
                    if (bnav == nullptr || bnav->fail_count != 0U) continue;
                    const bool is_backcap = l1_.IsBotBackcapSquad(i);
                    const bool is_flank   = (ts.squad_flank_lane == 1U) || is_backcap;
                    const int32_t bot_rk  = rt_->ReadBotRank(i);
                    const bool is_high_rank_flank =
                        (bot_rk >= 100) &&
                        (bs.bot_class == 0 || bs.bot_class == 1 || bs.bot_class == 2) &&
                        (ts.intent == TacticalIntent::FLANK_ENTRY || ts.squad_flank_lane != 2U);
                    const uint32_t sq_key = (bs.squad_id != 0U)
                                                ? bs.squad_id
                                                : static_cast<uint32_t>(i >> 2);
                    if (pass == 0) {
                        if (!is_high_rank_flank) continue;
                    } else if (pass == 1) {
                        if (!is_flank) continue;
                    } else if (pass == 2) {
                        if ((sq_key & 1U) != rot_phase) continue;
                    }
                    shared_.tps_protect_mask[1] |= bit;
                    ++total_selected;
                    if (tslot_f >= 0) {
                        ++team_selected[tslot_f];
                    }
                }
            }
        }
    } else {
        // v2.1.1 红队大减法 (BLOCKER-03): 行动模式 (OpsPassthrough) 与非征服小模式 (OtherPassthrough)
        // 强制清零 tps_protect_mask[0..1]，100% 恢复原生跨子网格 1F 预烘焙主干道 (0x1D1F50) 与原生占领区采样！
        shared_.tps_protect_mask[0] = 0ULL;
        shared_.tps_protect_mask[1] = 0ULL;
    }

    bool ops_sector_transition_exempt = false;
    if (ops_active) {
        const uint32_t cur_epoch = shared_.ops_sector_epoch;
        if (!ops_initial_grace_done_) {
            ops_epoch_change_tick_  = cached_now_tick_;
            ops_initial_grace_done_ = true;
            last_ops_epoch_         = cur_epoch;
        } else if (cur_epoch != last_ops_epoch_) {
            if (cur_epoch > 0U) {
                ops_epoch_change_tick_ = cached_now_tick_;
            }
            last_ops_epoch_ = cur_epoch;
        }
        const bool in_epoch_grace =
            (ops_epoch_change_tick_ > 0ULL) &&
            (cached_now_tick_ >= ops_epoch_change_tick_) &&
            ((cached_now_tick_ - ops_epoch_change_tick_) < 750ULL);
        ops_sector_transition_exempt = ops_retreat || in_epoch_grace;
    } else {
        last_ops_epoch_         = 0U;
        ops_epoch_change_tick_  = 0ULL;
        ops_initial_grace_done_ = false;
    }

    int32_t ops_active_flag_ids[3] = {-1, -1, -1};
    int32_t ops_active_flag_cnt = 0;
    if (ops_active) {
        ++g_v04_ops_stats.ops_sample_ticks;
        l1_.GetOpsDefTierCounts(g_v04_ops_stats.def_tier_assigned);
        g_v04_ops_stats.sector_debounce_triggers = l1_.GetOpsSectorDebounceTriggers();
        g_v04_ops_stats.urgent_collapse_triggers = l1_.GetOpsUrgentCollapseTriggers();
        const int32_t gcnt_ops = l1_.GetCachedGoalCount();
        for (int32_t g = 0; g < gcnt_ops && g < MAX_GOALS && ops_active_flag_cnt < 3; ++g) {
            if ((ops_act_mask & (1ULL << g)) != 0ULL) {
                ops_active_flag_ids[ops_active_flag_cnt++] = g;
            }
        }
    }
    const bool ops_provost_on = ops_active && ((shared_.phase2_flags & kPhase2FlagOpsRearProvost) != 0U);
    int32_t provost_replan_budget = 1; // S4-2: <=1 次/帧 令牌桶

    // P1-3：每 Bot 死亡或单帧位移 > 15.0m（复活瞬移）时立即清除阴影路径、脱困状态并释放 jump_held
    // 同时监测“同图重开 / 回合结算归零”（prev_alive >= 8 && cur_alive == 0），彻底清空临时死区与预订图，杜绝跨局污染！
    const int32_t bot_cnt = l1_.GetCachedBotCount();
    int32_t cur_alive = 0;
    Vec3 def_inf_pos[MAX_BOTS]{};
    int32_t def_inf_cnt = 0;
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        if (i >= bot_cnt) {
            ops_push_into_zone_[i]    = 0U;
            ops_sprint_approach_[i]   = 0U;
            ops_smoke_push_[i]        = 0U;
            ops_rear_no_sup_yield_[i] = 0U;
            rear_idle_ticks_[i]       = 0U;
            rear_anchor_dist_[i]      = 0.0f;
            if (bot_track_[i].alive) {
                l2_.ClearShadow(i);
                l3_.ResetBot(i, *rt_);
                combat_.ResetBot(i);
                bot_track_[i] = BotTrackState{};
            }
            continue;
        }
        const BotSnapshot& snap = l1_.GetCachedBot(i);
        if (!snap.valid || !snap.alive) {
            ops_push_into_zone_[i]    = 0U;
            ops_sprint_approach_[i]   = 0U;
            ops_smoke_push_[i]        = 0U;
            ops_rear_no_sup_yield_[i] = 0U;
            rear_idle_ticks_[i]       = 0U;
            rear_anchor_dist_[i]      = 0.0f;
            if (bot_track_[i].alive) {
                StampDeathThreat(bot_track_[i].team, bot_track_[i].pos);
            }
            l2_.ClearShadow(i);
            l3_.ResetBot(i, *rt_);
            combat_.ResetBot(i);
            bot_track_[i].valid = snap.valid;
            bot_track_[i].alive = false;
            spawn_tick_[i]      = 0ULL;
            continue;
        }
        ++cur_alive;
        if (!bot_track_[i].valid || !bot_track_[i].alive) {
            spawn_tick_[i] = cached_now_tick_;
            rear_idle_ticks_[i]  = 0U;
            rear_anchor_dist_[i] = 0.0f;
        } else {
            const float dx = snap.pos.x - bot_track_[i].pos.x;
            const float dy = snap.pos.y - bot_track_[i].pos.y;
            const float dz = snap.pos.z - bot_track_[i].pos.z;
            if ((dx * dx + dy * dy + dz * dz) > (15.0f * 15.0f)) {
                l2_.ClearShadow(i);
                l3_.ResetBot(i, *rt_);
                combat_.ResetBot(i);
                ResetBotStance(i);
                spawn_tick_[i]       = cached_now_tick_;
                rear_idle_ticks_[i]  = 0U;
                rear_anchor_dist_[i] = 0.0f;
            }
        }
        bot_track_[i] = BotTrackState{true, true, snap.team, snap.pos};
        ops_rear_no_sup_yield_[i] = 0U;
        const bool in_vehicle_now = ops_active && rt_->IsBotInVehicle(i);
        const float cur_hp_frame = ops_active ? rt_->ReadBotHealth(i) : 100.0f;
        const bool bot_bipod_now = combat_.IsBipodSupported(i) ||
                                   (stance_[i].mode == StanceMode::ProneBipod) ||
                                   (stance_[i].mode == StanceMode::CoverBipod);
        ops_push_into_zone_[i] =
            (ops_active && !in_vehicle_now &&
             l1_.ShouldOpsPushIntoZone(i, snap.team, snap.bot_class, snap.pos, cur_hp_frame, bot_bipod_now))
                ? 1U
                : 0U;
        ops_sprint_approach_[i] =
            (ops_active && !in_vehicle_now &&
             l1_.ShouldOpsSprintApproach(i, snap.team, snap.bot_class, snap.pos, cur_hp_frame, bot_bipod_now))
                ? 1U
                : 0U;
        bool smoke_push_now = false;
        if (ops_active && !in_vehicle_now && ops_push_into_zone_[i] != 0U &&
            !bot_bipod_now && snap.bot_class != 3) {
            smoke_push_now = targeting_.HasSmokeNearPoint(snap.pos, 9.0f, cached_now_tick_);
            if (!smoke_push_now) {
                const int32_t ag = l1_.GetOpsAssignedGoal(i);
                if (ag >= 0 && ag < l1_.GetCachedGoalCount()) {
                    const GoalInfo& agi = l1_.GetCachedGoal(ag);
                    if (agi.valid) {
                        const float dx = agi.pos.x - snap.pos.x;
                        const float dz = agi.pos.z - snap.pos.z;
                        const float dg = std::hypot(dx, dz);
                        if (dg > 2.0f) {
                            BotNav* f_sm_nav = rt_->GetBotNav(i, shared_.guard_skips);
                            NavMeshHeader f_sm_hdr{};
                            const bool has_f_sm_hdr =
                                (f_sm_nav != nullptr) && ResolveCachedNavHeader(f_sm_nav->navmesh_ptr, f_sm_hdr, cached_now_tick_);
                            bool blocked_by_wall = false;
                            if (f_sm_nav != nullptr && f_sm_nav->point_count > 0 &&
                                f_sm_nav->cur_wp_idx >= 0 && f_sm_nav->cur_wp_idx < f_sm_nav->point_count &&
                                f_sm_nav->cur_wp_idx < MAX_WAYPOINTS) {
                                int32_t wi = f_sm_nav->cur_wp_idx;
                                Vec3 wp = f_sm_nav->waypoints[wi];
                                if (std::hypot(wp.x - snap.pos.x, wp.z - snap.pos.z) < 0.85f &&
                                    (wi + 1) < f_sm_nav->point_count && (wi + 1) < MAX_WAYPOINTS) {
                                    wp = f_sm_nav->waypoints[wi + 1];
                                }
                                const float wdx = wp.x - snap.pos.x;
                                const float wdz = wp.z - snap.pos.z;
                                const float wd  = std::hypot(wdx, wdz);
                                if (wd >= 0.35f && (wdx * dx + wdz * dz) < -0.20f * wd * dg) {
                                    blocked_by_wall = true;
                                }
                            }
                            if (!blocked_by_wall) {
                                const float step1 = (std::min)(11.0f, dg);
                                const float step2 = (std::min)(22.0f, dg);
                                const Vec3 p1{snap.pos.x + dx * (step1 / dg), snap.pos.y, snap.pos.z + dz * (step1 / dg)};
                                const Vec3 p2{snap.pos.x + dx * (step2 / dg), snap.pos.y, snap.pos.z + dz * (step2 / dg)};
                                if (!has_f_sm_hdr || TerrainMap::HasWalkableLine2D(f_sm_hdr, snap.pos, p1)) {
                                    smoke_push_now = targeting_.HasSmokeNearPoint(p1, 9.0f, cached_now_tick_);
                                    if (!smoke_push_now && (!has_f_sm_hdr || TerrainMap::HasWalkableLine2D(f_sm_hdr, p1, p2))) {
                                        smoke_push_now = targeting_.HasSmokeNearPoint(p2, 9.0f, cached_now_tick_);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        ops_smoke_push_[i] = smoke_push_now ? 1U : 0U;

        // S4-2 / S4-4 行动模式遥测与攻方后方禁刷包 + 令牌桶督战
        bool skip_support_clamp_rear = false;
        if (ops_active && !in_vehicle_now) {
            if (snap.team == ops_atk_team) {
                if (!ops_sector_transition_exempt) {
                    ++g_v04_ops_stats.atk_alive_bot_frames;
                }
                const int32_t ag_id = l1_.GetOpsAssignedGoal(i);
                for (int32_t k = 0; k < ops_active_flag_cnt; ++k) {
                    if (ag_id == ops_active_flag_ids[k]) {
                        ++g_v04_ops_stats.ab_flag_bot_frames[k];
                        break;
                    }
                }
            } else if (snap.team == ops_def_team && !ops_retreat) {
                ++g_v04_ops_stats.def_alive_bot_frames;
                def_inf_pos[def_inf_cnt++] = snap.pos;
                const int32_t dg_id = l1_.GetOpsAssignedGoal(i);
                if (dg_id >= 0 && dg_id < l1_.GetCachedGoalCount()) {
                    const GoalInfo& dgi = l1_.GetCachedGoal(dg_id);
                    if (dgi.valid && std::hypot(snap.pos.x - dgi.pos.x, snap.pos.z - dgi.pos.z) < 5.0f) {
                        ++g_v04_ops_stats.def_pole_lt5m_bot_frames;
                    }
                }
            }

            if (ops_provost_on && snap.team == ops_atk_team) {
                const float d_front = l1_.GetDistToNearestActiveAttackFlag(snap.pos);
                const bool recent_hit_s4 =
                    (stance_[i].last_damage_tick > 0ULL && cached_now_tick_ >= stance_[i].last_damage_tick &&
                     (cached_now_tick_ - stance_[i].last_damage_tick) <= 105ULL);
                const bool active_fight_s4 =
                    (snap.visible != 0U) ||
                    ((shared_.combat_enable != 0U) && combat_.IsInActiveCombat(i, cached_now_tick_));
                const bool in_smoke_s4 = targeting_.HasActiveSmokeNearPoint(snap.pos, 7.5f, cached_now_tick_);
                const bool in_prev_sec = rt_->IsPointInPrevOpsSector(snap.pos) || l1_.IsPointNearPrevOpsSector(snap.pos);
                bool holding_owned_flag_sup = false;
                if (!in_prev_sec) {
                    const bool is_bipod_sup =
                        (snap.bot_class == 2) &&
                        (stance_[i].mode == StanceMode::ProneBipod || stance_[i].mode == StanceMode::CoverBipod);
                    const bool is_active_guard = l1_.IsOpsGuardBot(i);
                    if (is_bipod_sup || is_active_guard) {
                        const int32_t ag_hold = l1_.GetOpsAssignedGoal(i);
                        const uint64_t act_mask_hold = l1_.GetOpsActiveGoalMask();
                        if (ag_hold >= 0 && ag_hold < l1_.GetCachedGoalCount()) {
                            const GoalInfo& hgi = l1_.GetCachedGoal(ag_hold);
                            const bool is_act_hold = (act_mask_hold == 0ULL) || ((act_mask_hold & (1ULL << ag_hold)) != 0ULL);
                            const float max_hold_r = is_active_guard ? 38.0f : 32.0f;
                            if (hgi.valid && is_act_hold && hgi.owner == snap.team &&
                                std::hypot(hgi.pos.x - snap.pos.x, hgi.pos.z - snap.pos.z) <= max_hold_r) {
                                holding_owned_flag_sup = true;
                            }
                        }
                    }
                }

                if (!active_fight_s4 && !recent_hit_s4 && cur_hp_frame >= 55.0f && !in_smoke_s4 && d_front > ops_rear_gate && !holding_owned_flag_sup) {
                    skip_support_clamp_rear = true;
                    ops_rear_no_sup_yield_[i] = 1U;
                    rt_->DeferSupportCooldown(i, cached_now_tick_ + 240ULL);
                    SupportTaskView r_stv{};
                    if (rt_->ReadSupportTaskView(i, r_stv) && r_stv.kind != 1U) {
                        if ((r_stv.kind == 2U || r_stv.kind == 3U) && (r_stv.phase == 1U || r_stv.phase == 2U)) {
                            if (rt_->WriteSupportPhase(i, 3U)) {
                                ++g_v04_ops_stats.provost_supply_suppressed;
                            }
                        }
                    }
                }

                SupportTaskView p_stv{};
                const bool reviving_now = rt_->ReadSupportTaskView(i, p_stv) && (p_stv.kind == 1U) && (p_stv.phase <= 2U);
                if ((d_front > ops_rear_gate || in_prev_sec) && !active_fight_s4 && !recent_hit_s4 && !reviving_now && !holding_owned_flag_sup) {
                    if (rear_idle_ticks_[i] == 0U) {
                        rear_anchor_dist_[i] = d_front;
                        rear_idle_ticks_[i]  = 1U;
                    } else if (d_front <= rear_anchor_dist_[i] - 2.5f) {
                        rear_anchor_dist_[i] = d_front;
                        rear_idle_ticks_[i]  = 1U;
                    } else {
                        if (rear_idle_ticks_[i] < 60000U) {
                            ++rear_idle_ticks_[i];
                        }
                        if (rear_idle_ticks_[i] >= 120U) {
                            if (!ops_sector_transition_exempt) {
                                ++g_v04_ops_stats.atk_rear_idle_bot_frames;
                            }
                            l1_.ClearOpsBotHoldForProvost(i);
                            // v2.1.1 红队切除 (WARNING-01): 禁止督战队裸写 pnav->goal 抢夺原生选旗控制权！
                            (void)provost_replan_budget;
                        }
                    }
                } else {
                    rear_idle_ticks_[i]  = 0U;
                    rear_anchor_dist_[i] = 0.0f;
                }
            } else {
                rear_idle_ticks_[i]  = 0U;
                rear_anchor_dist_[i] = 0.0f;
            }
        } else {
            rear_idle_ticks_[i]  = 0U;
            rear_anchor_dist_[i] = 0.0f;
        }

        // v2.1.1 红队纯兜底: 透传模式（行动/小模式）仅当存活步兵 fail_count >= 12 且连续 5s (150t) 位移 < 1.0m、
        // search_started == 0 时（每 Bot >= 300t 冷却），安全置 goal = -1 交还原生下一帧重选，绝不指定目标旗！
        if (!l1_.IsNavWriteAllowed() && snap.valid && snap.alive) {
            BotNav* pnav = rt_->GetBotNav(i, shared_.guard_skips);
            if (pnav != nullptr && pnav->fail_count >= 12U && pnav->search_started == 0U && pnav->goal >= 0) {
                const float dx_s = snap.pos.x - passthrough_stuck_anchor_[i].x;
                const float dz_s = snap.pos.z - passthrough_stuck_anchor_[i].z;
                if (passthrough_stuck_ticks_[i] == 0U || (dx_s * dx_s + dz_s * dz_s) >= 1.0f) {
                    passthrough_stuck_anchor_[i] = snap.pos;
                    passthrough_stuck_ticks_[i]  = 1U;
                } else {
                    if (passthrough_stuck_ticks_[i] < 60000U) {
                        ++passthrough_stuck_ticks_[i];
                    }
                    if (passthrough_stuck_ticks_[i] >= 150U && cached_now_tick_ >= passthrough_stuck_cd_[i]) {
                        pnav->point_count      = 0;
                        pnav->cur_wp_idx       = 0;
                        pnav->in_goal_core     = 0U;
                        pnav->fail_count       = 0U;
                        pnav->goal             = -1;
                        pnav->fallback_goal    = -1;
                        pnav->next_replan_tick = cached_now_tick_;
                        passthrough_stuck_ticks_[i] = 0U;
                        passthrough_stuck_cd_[i]    = cached_now_tick_ + 300ULL;
                    }
                }
            } else {
                passthrough_stuck_ticks_[i] = 0U;
            }
        } else {
            passthrough_stuck_ticks_[i] = 0U;
        }
        // Phase 1 (P1-B) + HD §3.2 (医疗火线禁止掏医疗箱) + 问题 7 (医疗交火区低抛封烟后再放医疗包):
        // - 医疗兵封烟过程中或交火中/3.5s(105t)内受击且未处 CoverCrouch 时，滚动推迟 OFF_SUP_CD_HEAL (+0x78) = now+30t（零影响救人/弹药）；
        // - 确认烟雾已起烟 (now >= start_tick) 且无 <8.0m 贴脸敌时，豁免 medic_under_fire 并立即解锁 +0x78 放行原生 kind=2 放包；
        // - 若放包 phase==1 期间突现 <7.5m 可见敌冲烟，立即写 phase=3 安全切回主武器保命！
        if (shared_.enable != 0U &&
            (shared_.phase1_flags & kPhase1FlagSupportBoost) != 0U &&
            (snap.bot_class == 1 || snap.bot_class == 2)) {
            bool medic_under_fire = false;
            if (snap.bot_class == 1) {
                // 检查 <8.0m / <7.5m 贴脸敌军
                bool close_enemy_8m  = false;
                bool close_enemy_75m = false;
                if (snap.visible != 0U && snap.combat_state != 0U) {
                    const float cd = std::hypot(snap.combat_target_pos.x - snap.pos.x,
                                                snap.combat_target_pos.z - snap.pos.z);
                    if (cd < 8.0f)  close_enemy_8m  = true;
                    if (cd < 7.5f)  close_enemy_75m = true;
                }
                if (!close_enemy_75m) {
                    const int32_t cached_n = l1_.GetCachedBotCount();
                    for (int32_t j = 0; j < cached_n && j < MAX_BOTS; ++j) {
                        if (j == i) continue;
                        const BotSnapshot& eb = l1_.GetCachedBot(j);
                        if (!eb.valid || !eb.alive || eb.team == snap.team || (eb.team != 1 && eb.team != 2)) continue;
                        if (std::fabs(eb.pos.y - snap.pos.y) > 3.0f) continue;
                        const float ed = std::hypot(eb.pos.x - snap.pos.x, eb.pos.z - snap.pos.z);
                        if (ed < 8.0f)  close_enemy_8m  = true;
                        if (ed < 7.5f)  close_enemy_75m = true;
                    }
                }

                // 贴脸破烟应急打断：正在举医疗包 (kind=2, phase=1) 且敌人冲脸 <7.5m 可见 -> 写 phase=3 切回主武器
                if (snap.visible != 0U && close_enemy_75m) {
                    SupportTaskView m_stv{};
                    if (rt_->ReadSupportTaskView(i, m_stv) && m_stv.kind == 2U && m_stv.phase == 1U) {
                        rt_->WriteSupportPhase(i, 3U);
                    }
                }

                const bool throwing_heal_smoke = phase2_.IsMedicHealSmokeActiveOrPending(i, cached_now_tick_);
                const bool in_active_smoke =
                    !throwing_heal_smoke &&
                    targeting_.HasActiveSmokeNearPoint(snap.pos, 7.5f, cached_now_tick_);
                const bool smoke_sheltered = in_active_smoke && !close_enemy_8m;

                const bool recent_hit =
                    (stance_[i].last_damage_tick > 0ULL && cached_now_tick_ >= stance_[i].last_damage_tick &&
                     (cached_now_tick_ - stance_[i].last_damage_tick) <= 105ULL);
                const bool in_cover_crouch = (stance_[i].mode == StanceMode::CoverCrouch);
                const bool active_fight =
                    (snap.visible != 0U) ||
                    ((shared_.combat_enable != 0U) && combat_.IsInActiveCombat(i, cached_now_tick_));
                if (throwing_heal_smoke || (!smoke_sheltered && (active_fight || (recent_hit && !in_cover_crouch)))) {
                    medic_under_fire = true;
                    rt_->DeferSupportHealCooldown(i, cached_now_tick_ + 30ULL);
                } else if (smoke_sheltered && phase2_.HasMedicHealAfterSmokeWindow(i, cached_now_tick_)) {
                    // 起烟掩护生效且无 <8m 贴脸敌 -> 立即解锁被短暂推迟的 +0x78，放行烟内放包！
                    rt_->UnlockSupportHealCooldown(i, cached_now_tick_);
                }
            }
            if (!medic_under_fire && !skip_support_clamp_rear && rt_->ClampSupportCooldown(i, cached_now_tick_, 210ULL)) {
                ++shared_.support_cd_clamps;
            }
        }
    }
    if (ops_active && !ops_retreat && def_inf_cnt >= 2) {
        for (int32_t a = 0; a < def_inf_cnt; ++a) {
            for (int32_t b = a + 1; b < def_inf_cnt; ++b) {
                if (std::fabs(def_inf_pos[a].y - def_inf_pos[b].y) <= 1.8f &&
                    std::hypot(def_inf_pos[a].x - def_inf_pos[b].x, def_inf_pos[a].z - def_inf_pos[b].z) < 5.0f) {
                    ++g_v04_ops_stats.def_crowd_pairs_lt5m_sum;
                }
            }
        }
    }

    if (prev_alive_count_ >= 8 && cur_alive == 0) {
        l2_.Reset();
        l3_.ResetAll(*rt_);
        phase2_.ReleaseAllSmokeInputs(*rt_);
        phase2_.ReleaseAllGadgetInputs(*rt_);
        targeting_.ClearHazardZones();
        auto_spot_.Reset();
        p1_team_supply_.OnMapOrRoundReset();
        path_budget_ = PathBudgetState{};
        const uint32_t next_slot = 1U - (dot_snap_active_.load(std::memory_order_relaxed) & 1U);
        dot_snap_cnt_[next_slot] = 0;
        dot_snap_active_.store(next_slot, std::memory_order_release);
        dot_snap_cnt_[1U - next_slot] = 0;
        cached_dot_cnt_  = 0;
        dot_cache_valid_ = false;
        for (int32_t t = 0; t < 2; ++t) {
            recent_spawn_cursor_[t] = 0;
            for (int32_t r = 0; r < MAX_RECENT_SPAWNS; ++r) {
                recent_spawns_[t][r] = RecentSpawnRec{};
            }
            for (int32_t k = 0; k < PATH_BOOK_SIZE; ++k) {
                path_book_[t][k]   = 0U;
                threat_heat_[t][k] = 0U;
            }
        }
        for (int32_t i = 0; i < MAX_BOTS; ++i) {
            bot_path_sig_[i]          = 0U;
            freeze_anchor_alive_[i]   = false;
            spawn_tick_[i]            = 0ULL;
            ops_push_into_zone_[i]    = 0U;
            ops_sprint_approach_[i]   = 0U;
            ops_smoke_push_[i]        = 0U;
            ops_rear_no_sup_yield_[i] = 0U;
            rear_idle_ticks_[i]       = 0U;
            rear_anchor_dist_[i]      = 0.0f;
            provost_replan_cd_[i]     = 0ULL;
            ResetBotStance(i);
        }
        round_freeze_active_ = false;
        freeze_sample_valid_ = false;
        freeze_sample_tick_  = 0ULL;
    }
    prev_alive_count_ = cur_alive;

    // Wave 2A (bit12 6C): 全局开局倒计时锁脚冻结检测（统计 30t/1s 内全员零位移比例）
    if (cur_alive >= 8) {
        if (!freeze_sample_valid_ || cached_now_tick_ < freeze_sample_tick_) {
            for (int32_t i = 0; i < MAX_BOTS; ++i) {
                if (i < bot_cnt && bot_track_[i].valid && bot_track_[i].alive) {
                    freeze_anchor_[i]       = bot_track_[i].pos;
                    freeze_anchor_alive_[i] = true;
                } else {
                    freeze_anchor_alive_[i] = false;
                }
            }
            freeze_sample_tick_  = cached_now_tick_;
            freeze_sample_valid_ = true;
        } else if ((cached_now_tick_ - freeze_sample_tick_) >= 30ULL) {
            int32_t compared = 0;
            int32_t still_cnt = 0;
            int32_t moved_cnt = 0;
            for (int32_t i = 0; i < bot_cnt && i < MAX_BOTS; ++i) {
                if (freeze_anchor_alive_[i] && bot_track_[i].valid && bot_track_[i].alive) {
                    ++compared;
                    const float dm = std::hypot(bot_track_[i].pos.x - freeze_anchor_[i].x,
                                                bot_track_[i].pos.z - freeze_anchor_[i].z);
                    if (dm < 0.15f) {
                        ++still_cnt;
                    } else if (dm >= 0.45f) {
                        ++moved_cnt;
                    }
                }
            }
            if (compared >= 8) {
                if (still_cnt * 100 >= compared * 75) {
                    round_freeze_active_ = true;
                } else if (moved_cnt * 100 >= compared * 25) {
                    round_freeze_active_ = false;
                }
            }
            for (int32_t i = 0; i < MAX_BOTS; ++i) {
                if (i < bot_cnt && bot_track_[i].valid && bot_track_[i].alive) {
                    freeze_anchor_[i]       = bot_track_[i].pos;
                    freeze_anchor_alive_[i] = true;
                } else {
                    freeze_anchor_alive_[i] = false;
                }
            }
            freeze_sample_tick_ = cached_now_tick_;
        }
    } else {
        round_freeze_active_ = false;
        freeze_sample_valid_ = false;
    }

    RefreshEdgeCostCache();
    // Wave 2B (bit7 / bit8): 统一静音原版 ArmorResponse (突击) 与 FlareGun (侦察)，对医疗/支援 100% 零影响
    phase2_.MuteNativeArmorAndFlareOnTick(*rt_, l1_, shared_, cached_now_tick_);
    if (rt_ == &live_rt_ && shared_.enable != 0U) {
        const uint64_t now_tick = live_rt_.GetNowTick();
        DrainedDamageEvent drained[64]{};
        int32_t drained_cnt = 0;
        targeting_.DrainDamageOnMainThread(live_rt_, &shared_, now_tick, drained, 64, &drained_cnt);
        if ((shared_.phase2_flags & kPhase2FlagHeavyHitReact) != 0U) {
            for (int32_t i = 0; i < drained_cnt; ++i) {
                const DrainedDamageEvent& ev = drained[i];
                const int32_t cls = live_rt_.ReadBotClass(ev.victim_idx);
                const bool is_sniper = (live_rt_.ReadSniperFlag(ev.victim_idx) != 0U);
                const bool in_prone_bipod = (ev.victim_idx >= 0 && ev.victim_idx < MAX_BOTS) &&
                                            (stance_[ev.victim_idx].mode == StanceMode::ProneBipod);
                const bool bipod_ok = combat_.GetState(ev.victim_idx).bipod_supported || in_prone_bipod;
                float max_eff = 42.0f;
                if (cls == 3 || is_sniper) {
                    max_eff = 200.0f;
                } else if (cls == 1) {
                    max_eff = ((shared_.phase1_flags & kPhase1FlagRangeExt) != 0U) ? 100.0f : 75.0f;
                } else if (cls == 2) {
                    max_eff = bipod_ok ? 115.0f : (((shared_.phase1_flags & kPhase1FlagRangeExt) != 0U) ? 85.0f : 75.0f);
                }
                phase2_.EvaluateHeavyHit(ev.victim_idx,
                                         ev.shooter_idx,
                                         ev.shooter_player,
                                         ev.shooter_pos,
                                         ev.has_shooter_pos,
                                         ev.damage,
                                         ev.dist_m,
                                         now_tick,
                                         live_rt_,
                                         l1_,
                                         l3_,
                                         targeting_,
                                         shared_,
                                         bipod_ok,
                                         max_eff,
                                         in_prone_bipod);
            }
        }
        targeting_.PollSmokeAndBoostThrows(live_rt_, &shared_, now_tick);
        PollWorldSmokeEntitiesOnTick(this, ResolveSpawnRuntime(), targeting_, shared_, now_tick);
        // Wave 1D + Wave 2C (红队 P0-2): 在 PollSmoke 之后统一静音原版自动丢烟 / 全 Slot 6 手雷，绝不被覆写
        phase2_.MuteNativeSmokesOnTick(live_rt_, l1_, shared_, now_tick);
    } else if (shared_.enable != 0U) {
        PollWorldSmokeEntitiesOnTick(this, ResolveSpawnRuntime(), targeting_, shared_, cached_now_tick_);
        phase2_.MuteNativeSmokesOnTick(*rt_, l1_, shared_, cached_now_tick_);
    }
    telemetry_.MaybeFlush(shared_.log_enable, shared_.frame_ticks);
    MaybeFlushPerfLog(shared_.frame_ticks);
}

void BrainCore::SyncMapStaticBans(const GoalInfo* goals, int32_t goal_cnt) noexcept {
    Vec3 gpos[MAX_GOALS]{};
    const int32_t n = (goal_cnt > MAX_GOALS) ? MAX_GOALS : goal_cnt;
    for (int32_t i = 0; i < n; ++i) {
        gpos[i] = goals[i].pos;
    }
    atlas_.SyncForGoals(gpos, n, l2_);
    active_map_id_ = atlas_.IsLoaded() ? static_cast<int32_t>(atlas_.FingerprintHash() & 0x7FFFFFFFU) : 0;
}

void BrainCore::StampDeathThreat(int32_t team, const Vec3& pos) noexcept {
    const int32_t tslot = (team == 1) ? 0 : ((team == 2) ? 1 : -1);
    if (tslot < 0 || !std::isfinite(pos.x) || !std::isfinite(pos.z)) {
        return;
    }
    const int32_t cx = (static_cast<int32_t>(std::floor(pos.x * 0.125f)) + 64) & (PATH_BOOK_DIM - 1);
    const int32_t cz = (static_cast<int32_t>(std::floor(pos.z * 0.125f)) + 64) & (PATH_BOOK_DIM - 1);
    auto add_cell = [&](int32_t x, int32_t z, uint32_t delta) noexcept {
        const int32_t idx = (z & (PATH_BOOK_DIM - 1)) * PATH_BOOK_DIM + (x & (PATH_BOOK_DIM - 1));
        uint32_t v = static_cast<uint32_t>(threat_heat_[tslot][idx]) + delta;
        threat_heat_[tslot][idx] = static_cast<uint8_t>((v > 240U) ? 240U : v);
    };
    add_cell(cx, cz, 35U);
    add_cell(cx + 1, cz, 15U);
    add_cell(cx - 1, cz, 15U);
    add_cell(cx, cz + 1, 15U);
    add_cell(cx, cz - 1, 15U);
}

uint8_t BrainCore::QueryDeathThreatHeat(int32_t team, const Vec3& pos) const noexcept {
    const int32_t tslot = (team == 1) ? 0 : ((team == 2) ? 1 : -1);
    if (tslot < 0 || !std::isfinite(pos.x) || !std::isfinite(pos.z)) {
        return 0U;
    }
    const int32_t cx = (static_cast<int32_t>(std::floor(pos.x * 0.125f)) + 64) & (PATH_BOOK_DIM - 1);
    const int32_t cz = (static_cast<int32_t>(std::floor(pos.z * 0.125f)) + 64) & (PATH_BOOK_DIM - 1);
    return threat_heat_[tslot][cz * PATH_BOOK_DIM + cx];
}

void BrainCore::OnBotMove(int32_t bot_idx,
                          void* move_out_ptr,
                          uint8_t visible,
                          uint8_t door_or_vault_active) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return; // 超过 128 人时 128..254 安全透传原生，零越界
    }
    // T3 P0-1 全出口 RAII 正角兜底总闸：Frostbite ClientSoldierEntity+0x604 仅接受 [0, 2π)，
    // 任何负值写入 move_out->yaw 都会在 Hook B 返回后经 0x1801340F7..142 被客户端硬钳位成 0.000 (正北背身)！
    struct YawPositiveGuard {
        BotMoveOut* mo;
        ~YawPositiveGuard() noexcept {
            if (mo != nullptr && std::isfinite(mo->yaw)) {
                constexpr float kTwoPi = 6.28318530717958647692f;
                if (mo->yaw < 0.0f || mo->yaw >= kTwoPi) {
                    float y = std::fmod(mo->yaw, kTwoPi);
                    if (y < 0.0f) y += kTwoPi;
                    mo->yaw = y;
                }
            }
        }
    } yaw_guard{IsValidUserPtr(move_out_ptr) ? reinterpret_cast<BotMoveOut*>(move_out_ptr) : nullptr};

    if (rt_ == nullptr) {
        return;
    }
    const uint64_t now_tick = rt_->GetNowTick();

    const uint8_t* team_heat_ptr = nullptr;
    float cached_bot_hp = 100.0f;
    if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
        const BotSnapshot& hsnap = l1_.GetCachedBot(bot_idx);
        const int32_t htslot = (hsnap.team == 1) ? 0 : ((hsnap.team == 2) ? 1 : -1);
        if (htslot >= 0) {
            team_heat_ptr = threat_heat_[htslot];
        }
        // Wave 2C + 问题1修复 + P1-1: 顶部仅读 1 次血量，向下透传给 UpdatePhase1StanceAndBipod 复用
        cached_bot_hp = rt_->ReadBotHealth(bot_idx);
        const float cur_hp = cached_bot_hp;
        const float hp_drop = (stance_[bot_idx].prev_hp > cur_hp && cur_hp > 0.0f)
                                  ? (stance_[bot_idx].prev_hp - cur_hp)
                                  : 0.0f;
        stance_[bot_idx].frame_hp_drop = hp_drop;
        if (hp_drop >= 5.0f) {
            stance_[bot_idx].last_damage_tick = now_tick;
        }
        stance_[bot_idx].prev_hp = cur_hp;
    }

    // Phase 2B / Wave 2B (bit7): 突击反装甲/爆破三合一状态机 (ATRocket/ATGrenade/Dynamite 独占 slot 2/5)
    if (IsValidUserPtr(move_out_ptr) &&
        phase2_.ProcessDynamiteOnBotMove(bot_idx,
                                         reinterpret_cast<BotMoveOut*>(move_out_ptr),
                                         door_or_vault_active,
                                         *rt_,
                                         l1_,
                                         shared_,
                                         now_tick,
                                         team_heat_ptr,
                                         PATH_BOOK_DIM,
                                         &targeting_)) {
        l3_.ReleaseJumpIfHeld(bot_idx, *rt_);
        if (shared_.combat_enable != 0U) {
            const auto* mo_ag = reinterpret_cast<const BotMoveOut*>(move_out_ptr);
            const int32_t zoom_lvl = (phase2_.GetAssaultGadgetKind(bot_idx) == AssaultGadgetKind::ATRocket &&
                                      mo_ag->ads != 0U && mo_ag->reload == 0U)
                                         ? 1
                                         : 0;
            rt_->WriteEntryZoomLevel(bot_idx, zoom_lvl);
        }
        combat_.SyncOutYaw(bot_idx, reinterpret_cast<const BotMoveOut*>(move_out_ptr)->yaw);
        combat_.SetBipodSupported(bot_idx, false);
        return;
    }

    // Wave 2C (bit10): 避雷/避火/避毒气紧急规避状态机（优先级高于信号弹/快投/L3/Combat 停跑，不卡在掩体/架枪态）
    if (IsValidUserPtr(move_out_ptr) &&
        phase2_.ProcessHazardEvadeOnBotMove(bot_idx,
                                            reinterpret_cast<BotMoveOut*>(move_out_ptr),
                                            door_or_vault_active,
                                            *rt_,
                                            l1_,
                                            targeting_,
                                            shared_,
                                            now_tick)) {
        l3_.ReleaseJumpIfHeld(bot_idx, *rt_);
        if (bot_idx >= 0 && bot_idx < MAX_BOTS && stance_[bot_idx].mode != StanceMode::Stand) {
            stance_[bot_idx].mode               = StanceMode::Stand;
            stance_[bot_idx].bipod_tried_crouch = 0U;
            stance_[bot_idx].bipod_activated    = 0U;
            stance_[bot_idx].blocked_ticks      = 0U;
            const int32_t cur_pose = rt_->ReadBotPose(bot_idx);
            if (cur_pose == 1 || cur_pose == 2) {
                rt_->RequestBotPose(bot_idx, 0);
                stance_[bot_idx].last_pose_req = now_tick;
                combat_.InvalidateRayCache(bot_idx);
            }
        }
        if (shared_.combat_enable != 0U) {
            rt_->WriteEntryZoomLevel(bot_idx, 0);
        }
        combat_.SyncOutYaw(bot_idx, reinterpret_cast<const BotMoveOut*>(move_out_ptr)->yaw);
        combat_.SetBipodSupported(bot_idx, false);
        return;
    }

    // Phase 2A / Wave 2B (bit8): 侦察信号弹定向敌群 + 防室内自焚 / 完全自研 U_FlareGun 状态机
    if (IsValidUserPtr(move_out_ptr) &&
        phase2_.ProcessFlareOnBotMove(bot_idx,
                                      reinterpret_cast<BotMoveOut*>(move_out_ptr),
                                      *rt_,
                                      l1_,
                                      shared_,
                                      now_tick,
                                      door_or_vault_active,
                                      &targeting_)) {
        l3_.ReleaseJumpIfHeld(bot_idx, *rt_);
        if (shared_.combat_enable != 0U) {
            rt_->WriteEntryZoomLevel(bot_idx, 0);
        }
        combat_.SyncOutYaw(bot_idx, reinterpret_cast<const BotMoveOut*>(move_out_ptr)->yaw);
        combat_.SetBipodSupported(bot_idx, false);
        return;
    }

    // Wave 1D + Wave 2A + Wave 2C (bit4 + bit9): 统一 0x5BABCC60 快投引擎（烟雾 + 全杀伤雷互斥接管）
    if (IsValidUserPtr(move_out_ptr)) {
        uint64_t last_dmg_t = 0ULL;
        bool has_ho_threat = false;
        const Vec3* ho_threat_ptr = nullptr;
        uint64_t last_cbt_t = 0ULL;
        uint8_t cur_shot_clear = 1U;
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            last_dmg_t = stance_[bot_idx].last_damage_tick;
            const auto& ho_g = combat_.GetHandoff(bot_idx);
            const auto& cs_g = combat_.GetState(bot_idx);
            if (ho_g.last_combat_tick > 0ULL) {
                has_ho_threat = true;
                ho_threat_ptr = &ho_g.last_threat_pos;
                last_cbt_t    = ho_g.last_combat_tick;
            }
            cur_shot_clear = cs_g.shot_clear;
        }
        const bool hold_bipod_stance = (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
                                       (stance_[bot_idx].mode == StanceMode::ProneBipod ||
                                        stance_[bot_idx].mode == StanceMode::CoverBipod);
        if (phase2_.ProcessCustomSmokeOnBotMove(bot_idx,
                                                reinterpret_cast<BotMoveOut*>(move_out_ptr),
                                                door_or_vault_active,
                                                *rt_,
                                                l1_,
                                                targeting_,
                                                shared_,
                                                now_tick,
                                                team_heat_ptr,
                                                PATH_BOOK_DIM,
                                                last_dmg_t,
                                                has_ho_threat,
                                                ho_threat_ptr,
                                                last_cbt_t,
                                                cur_shot_clear,
                                                hold_bipod_stance)) {
            l3_.ReleaseJumpIfHeld(bot_idx, *rt_);
            if (bot_idx >= 0 && bot_idx < MAX_BOTS && stance_[bot_idx].mode != StanceMode::Stand) {
                stance_[bot_idx].mode               = StanceMode::Stand;
                stance_[bot_idx].bipod_tried_crouch = 0U;
                stance_[bot_idx].bipod_activated    = 0U;
                stance_[bot_idx].blocked_ticks      = 0U;
                const int32_t cur_pose = rt_->ReadBotPose(bot_idx);
                if (cur_pose == 1 || cur_pose == 2) {
                    rt_->RequestBotPose(bot_idx, 0);
                    stance_[bot_idx].last_pose_req = now_tick;
                    combat_.InvalidateRayCache(bot_idx);
                }
            }
            if (shared_.combat_enable != 0U) {
                rt_->WriteEntryZoomLevel(bot_idx, 0);
            }
            combat_.SyncOutYaw(bot_idx, reinterpret_cast<const BotMoveOut*>(move_out_ptr)->yaw);
            combat_.SetBipodSupported(bot_idx, false);
            return;
        }
    }

    // Wave 1A 统一非开火移动朝向总闸（红队 P0-4/P0-5/P1-1 + 门洞航点直锁 + 防 mo->yaw=0.0f 垃圾角穿透）
    auto apply_noncombat_heading_gate = [&](BotMoveOut* mo,
                                            float snap_yaw,
                                            float max_step,
                                            bool use_door_wp_heading,
                                            const Vec3& bot_pos) noexcept {
        if (mo == nullptr || mo->fire != 0U || mo->ads != 0U || !std::isfinite(snap_yaw)) {
            return;
        }
        // 防原版未写 mo->yaw (栈初始 0.0f) 穿透进 0x18013410A 导致瞬间甩头面朝正北！
        const bool mo_yaw_valid = std::isfinite(mo->yaw) && (std::fabs(mo->yaw) > 1e-4f);
        const float proj_yaw = mo_yaw_valid ? mo->yaw : snap_yaw;
        const float mag = std::sqrt(mo->forward * mo->forward + mo->strafe * mo->strafe);
        if (!std::isfinite(mag) || mag < 0.15f) {
            if (!mo_yaw_valid) {
                mo->yaw = snap_yaw;
                rt_->WriteEntryYaw(bot_idx, snap_yaw);
            }
            return;
        }
        const float cur_sy   = std::sin(proj_yaw);
        const float cur_cy   = std::cos(proj_yaw);
        const float world_dx = mo->forward * (-cur_sy) + mo->strafe * (-cur_cy);
        const float world_dz = mo->forward * ( cur_cy) + mo->strafe * (-cur_sy);
        const float wlen     = std::sqrt(world_dx * world_dx + world_dz * world_dz);
        if (wlen <= 1e-4f) {
            if (!mo_yaw_valid) {
                mo->yaw = snap_yaw;
                rt_->WriteEntryYaw(bot_idx, snap_yaw);
            }
            return;
        }

        float desired_yaw = Wrap2Pi(std::atan2(-world_dx, world_dz));
        // 过门洞/翻墙专用朝向锁（T3 P0-3: 先做门心法平面越过检查，绝不回看身后旧 cur_wp 引发倒车！）
        if (use_door_wp_heading) {
            BotNav* dnav = rt_->GetBotNav(bot_idx, shared_.guard_skips);
            if (dnav != nullptr && dnav->point_count > 0 && dnav->point_count <= MAX_WAYPOINTS &&
                dnav->cur_wp_idx >= 0 && dnav->cur_wp_idx < dnav->point_count) {
                int32_t look_idx = dnav->cur_wp_idx;
                while ((look_idx + 1) < dnav->point_count) {
                    const Vec3& cwp = dnav->waypoints[look_idx];
                    const Vec3& nwp = dnav->waypoints[look_idx + 1];
                    const float dc  = std::hypot(cwp.x - bot_pos.x, cwp.z - bot_pos.z);
                    if (dc < 0.90f) {
                        ++look_idx;
                        continue;
                    }
                    if (dc < 3.5f) {
                        const float sx = nwp.x - cwp.x;
                        const float sz = nwp.z - cwp.z;
                        const float sl = std::sqrt(sx * sx + sz * sz);
                        if (sl > 0.1f && (((bot_pos.x - cwp.x) * sx + (bot_pos.z - cwp.z) * sz) / sl) > 0.0f) {
                            ++look_idx;
                            continue;
                        }
                    }
                    break;
                }
                const Vec3& wp = dnav->waypoints[look_idx];
                const float wx = wp.x - bot_pos.x;
                const float wz = wp.z - bot_pos.z;
                if (std::hypot(wx, wz) > 0.25f) {
                    desired_yaw = Wrap2Pi(std::atan2(-wx, wz));
                }
            }
        }

        const bool fast_transit_gate = (shared_.phase2_flags & kPhase2FlagFastTransit) != 0U;
        const bool can_sprint_gate   = fast_transit_gate && !use_door_wp_heading &&
                                       (mo->reload == 0U) && (rt_->ReadBotPose(bot_idx) == 0);
        const float ydelta = NormRad(desired_yaw - snap_yaw);
        if (std::fabs(ydelta) <= 0.12f) {
            mo->yaw = snap_yaw;
            rt_->WriteEntryYaw(bot_idx, snap_yaw);
            if (can_sprint_gate) {
                if (mag >= 0.40f && mag < 0.95f) {
                    const float boost = 1.0f / mag;
                    mo->forward = (mo->forward * boost > 1.0f) ? 1.0f : ((mo->forward * boost < -1.0f) ? -1.0f : (mo->forward * boost));
                    mo->strafe  = (mo->strafe  * boost > 1.0f) ? 1.0f : ((mo->strafe  * boost < -1.0f) ? -1.0f : (mo->strafe  * boost));
                }
                if (mo->forward > 0.72f) {
                    if (mo->sprint == 0U) {
                        ++shared_.sprint_boosts_applied;
                    }
                    mo->sprint = 1U;
                }
            }
            return;
        }
        const float step = (ydelta > max_step) ? max_step : ((ydelta < -max_step) ? -max_step : ydelta);
        const float new_yaw = Wrap2Pi(snap_yaw + step);
        mo->yaw = new_yaw;
        rt_->WriteEntryYaw(bot_idx, new_yaw);
        const float new_sy = std::sin(new_yaw);
        const float new_cy = std::cos(new_yaw);
        const float target_mag = (can_sprint_gate && mag >= 0.40f && mag < 0.95f) ? 1.0f : ((mag > 1.0f) ? 1.0f : mag);
        const float scale  = target_mag / wlen;
        const float nf     = (world_dx * (-new_sy) + world_dz * ( new_cy)) * scale;
        const float ns     = (world_dx * (-new_cy) + world_dz * (-new_sy)) * scale;
        mo->forward = (nf > 1.0f) ? 1.0f : ((nf < -1.0f) ? -1.0f : nf);
        mo->strafe  = (ns > 1.0f) ? 1.0f : ((ns < -1.0f) ? -1.0f : ns);
        if (can_sprint_gate && mo->forward > 0.72f && std::fabs(ydelta) < 0.75f) {
            if (mo->sprint == 0U) {
                ++shared_.sprint_boosts_applied;
            }
            mo->sprint = 1U;
        }
    };

    // Phase 1 (P1-A + 红队 P0-1/P0-2 + Support 追人期防卡死礼让):
    // - phase 1/2 (举包/丢包/扎针)、ArmorResponse(双条件)、Slide(<18t): 顶部无条件完全礼让;
    // - Support phase 0 (revive/heal/ammo 追人期, +0x400!=0): 仅在非门洞且原地停滞 <2.2s(66t) 时礼让,
    //   既根治弹药箱 40% 超时与救人被 L3 拉走，又确保卡门框/障碍物时 2.2s 内交还 L3 脱困！
    bool is_armor_active = false;
    bool is_approach_active = false;
    const bool p1_yield_on = (shared_.enable != 0U) && ((shared_.phase1_flags & kPhase1FlagYield) != 0U);
    if (p1_yield_on && rt_->IsNativeTacticalActionActive(bot_idx, now_tick, is_armor_active, is_approach_active)) {
        bool allow_yield = true;
        if (is_approach_active) {
            if (door_or_vault_active != 0U || bot_idx < 0 || bot_idx >= MAX_BOTS) {
                allow_yield = false;
            } else if (ops_rear_no_sup_yield_[bot_idx] != 0U) {
                // S4-2: 攻方后方禁刷包态屏蔽 kind=2/3 && phase=0 原生追人礼让 (100% 保留 kind=1 救人!)
                SupportTaskView y_stv{};
                if (rt_->ReadSupportTaskView(bot_idx, y_stv) &&
                    (y_stv.kind == 2U || y_stv.kind == 3U) && y_stv.phase == 0U) {
                    allow_yield = false;
                }
            }
            // Wave 2A (专题 A-5): kind==2/3 && phase==0（严禁触碰 kind==1 救人与医疗自救烟！）遇 <=8.0m 可见贴脸敌取消礼让、延后补给 CD 并脉冲 slot 0
            if (allow_yield && visible != 0U &&
                !phase2_.IsMedicHealSmokeActiveOrPending(bot_idx, now_tick) &&
                !phase2_.HasMedicHealAfterSmokeWindow(bot_idx, now_tick)) {
                SupportTaskView y_stv{};
                if (rt_->ReadSupportTaskView(bot_idx, y_stv) &&
                    (y_stv.kind == 2U || y_stv.kind == 3U) && y_stv.phase == 0U) {
                    const BotSnapshot& ysnap = l1_.GetCachedBot(bot_idx);
                    const auto& ycst = combat_.GetState(bot_idx);
                    float y_enemy_dist = ycst.last_valid_dist;
                    if (ysnap.valid && ycst.has_prev_target_pos) {
                        const float dx = ycst.prev_target_pos.x - ysnap.pos.x;
                        const float dy = ycst.prev_target_pos.y - ysnap.pos.y;
                        const float dz = ycst.prev_target_pos.z - ysnap.pos.z;
                        y_enemy_dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                    } else if (ysnap.valid && ysnap.combat_state != 0U &&
                               std::isfinite(ysnap.combat_target_pos.x) &&
                               std::isfinite(ysnap.combat_target_pos.z)) {
                        const float dx = ysnap.combat_target_pos.x - ysnap.pos.x;
                        const float dy = ysnap.combat_target_pos.y - ysnap.pos.y;
                        const float dz = ysnap.combat_target_pos.z - ysnap.pos.z;
                        y_enemy_dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                    }
                    if (std::isfinite(y_enemy_dist) && y_enemy_dist > 0.05f && y_enemy_dist <= 8.0f) {
                        allow_yield = false;
                        rt_->DeferSupportCooldown(bot_idx, now_tick + 90ULL);
                        rt_->PulseWeaponSlot(bot_idx, 0);
                    }
                }
            }
            if (allow_yield) {
                const BotSnapshot& snap = l1_.GetCachedBot(bot_idx);
                BotStanceState& sst = stance_[bot_idx];
                if (snap.valid && snap.alive) {
                    const float moved = std::hypot(snap.pos.x - sst.approach_anchor.x,
                                                   snap.pos.z - sst.approach_anchor.z);
                    if (sst.approach_anchor_tick == 0ULL || moved >= 0.8f) {
                        sst.approach_anchor      = snap.pos;
                        sst.approach_anchor_tick = now_tick;
                    } else if (now_tick >= sst.approach_anchor_tick + 66ULL) {
                        // 原地停滞 >= 2.2s，解除礼让让 L3Steering 脱困
                        allow_yield = false;
                    }
                }
            }
        } else if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            stance_[bot_idx].approach_anchor_tick = 0ULL;
        }
        if (allow_yield) {
            // Wave 1A + v0.4 整顿:
            // 1) 医疗/支援追人期非交火走朝向总闸；
            // 2) 全部 SupportState/Armor/Slide 早退分支统一过滤 -0.0/0.0 脏角穿透，防止原生未写 mo->yaw 导致甩头面朝正北！
            if (IsValidUserPtr(move_out_ptr) && bot_idx >= 0 && bot_idx < MAX_BOTS) {
                auto* ymo = reinterpret_cast<BotMoveOut*>(move_out_ptr);
                const BotSnapshot& asnap = l1_.GetCachedBot(bot_idx);
                if (asnap.valid && asnap.alive) {
                    if (is_approach_active && visible == 0U && asnap.visible == 0U) {
                        apply_noncombat_heading_gate(ymo, asnap.yaw, 0.55f, false, asnap.pos);
                    } else if ((!std::isfinite(ymo->yaw) || std::fabs(ymo->yaw) <= 1e-4f) && std::isfinite(asnap.yaw)) {
                        const float safe_y = Wrap2Pi(asnap.yaw);
                        ymo->yaw = safe_y;
                        rt_->WriteEntryYaw(bot_idx, safe_y);
                    }
                }
            }
            l3_.ReleaseJumpIfHeld(bot_idx, *rt_);
            if (shared_.combat_enable != 0U) {
                const auto* ymo_z = IsValidUserPtr(move_out_ptr)
                                        ? reinterpret_cast<const BotMoveOut*>(move_out_ptr)
                                        : nullptr;
                const int32_t y_zoom = (is_armor_active && ymo_z != nullptr &&
                                        ymo_z->ads != 0U && ymo_z->reload == 0U && ymo_z->sprint == 0U)
                                           ? 1 : 0;
                rt_->WriteEntryZoomLevel(bot_idx, y_zoom);
            }
            combat_.SetBipodSupported(bot_idx, false);
            ++shared_.native_tactical_yields;
            return;
        }
    } else if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
        stance_[bot_idx].approach_anchor_tick = 0ULL;
    }

    // 问题 10 (bit13): 正面近距紧急换弹秒切副武器状态机（严格位于炸药/避雷/信号弹/烟雾/原生救人礼让之后）
    if (IsValidUserPtr(move_out_ptr) && bot_idx >= 0 && bot_idx < MAX_BOTS) {
        const auto& ho_sa = combat_.GetHandoff(bot_idx);
        const auto& cs_sa = combat_.GetState(bot_idx);
        const bool has_sa_threat = cs_sa.has_prev_target_pos || (ho_sa.last_combat_tick > 0ULL);
        const Vec3* sa_threat_ptr = cs_sa.has_prev_target_pos
                                        ? &cs_sa.prev_target_pos
                                        : ((ho_sa.last_combat_tick > 0ULL) ? &ho_sa.last_threat_pos : nullptr);
        const BotSnapshot& sa_self = l1_.GetCachedBot(bot_idx);
        const bool sa_cqb_7m = has_sa_threat && sa_threat_ptr != nullptr && sa_self.valid &&
                               std::hypot(sa_threat_ptr->x - sa_self.pos.x, sa_threat_ptr->z - sa_self.pos.z) <= 7.0f;
        const bool hold_sa_stance = (stance_[bot_idx].mode == StanceMode::ProneBipod ||
                                     stance_[bot_idx].mode == StanceMode::CoverBipod ||
                                     stance_[bot_idx].mode == StanceMode::CoverProne ||
                                     (stance_[bot_idx].mode == StanceMode::CoverCrouch && !sa_cqb_7m));
        if (phase2_.ProcessEmergencySidearmOnBotMove(bot_idx,
                                                     reinterpret_cast<BotMoveOut*>(move_out_ptr),
                                                     visible,
                                                     door_or_vault_active,
                                                     *rt_,
                                                     l1_,
                                                     targeting_,
                                                     shared_,
                                                     now_tick,
                                                     ho_sa.last_combat_tick,
                                                     has_sa_threat,
                                                     sa_threat_ptr,
                                                     cs_sa.shot_clear,
                                                     hold_sa_stance)) {
            l3_.ReleaseJumpIfHeld(bot_idx, *rt_);
            if (shared_.combat_enable != 0U) {
                rt_->WriteEntryZoomLevel(bot_idx, 0);
            }
            combat_.SyncOutYaw(bot_idx, reinterpret_cast<const BotMoveOut*>(move_out_ptr)->yaw);
            combat_.SetBipodSupported(bot_idx, false);
            return;
        }
    }

    // V2.0 P0-1 + P0-3 + Wave 2A (专题 A-0/A-5): 恢复被原生 0x180198A65 覆写的移动/冲刺标志 + 开火/ADS 强清 sprint + 服务端真 ADS + 异常槽位自愈
    if (IsValidUserPtr(move_out_ptr)) {
        auto* mo = reinterpret_cast<BotMoveOut*>(move_out_ptr);
        if (shared_.combat_enable != 0U) {
            if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
                const auto& ho_cbt = combat_.GetHandoff(bot_idx);
                const bool cbt_tac_adv = combat_.IsTacticalAdvancing(bot_idx, now_tick);
                if (ho_cbt.last_fire_cmd_tick == now_tick && !cbt_tac_adv && door_or_vault_active == 0U) {
                    mo->forward = ho_cbt.last_out_fwd;
                    mo->strafe  = ho_cbt.last_out_strafe;
                    mo->sprint  = ho_cbt.last_out_sprint_cmd;
                    // Wave 2-HF (0x18019a332..0x18019a3d8 根治): 原生在 Hook E 之后检测到 mo->ads==0 (贴脸腰射) 或 mo->sprint!=0 时
                    // 会用 cmove 把 [rbp-0x70] (mo->fire) 硬清零，导致全兵种一贴身就自动熄火；此处在所有 Phase 2 礼让之后恢复本帧合法 fire/ads
                    if (mo->reload == 0U && ho_cbt.last_fire_cmd != 0U) {
                        mo->fire = ho_cbt.last_fire_cmd;
                        mo->ads  = ho_cbt.last_ads_cmd;
                    }
                }
                if (mo->fire != 0U || (mo->ads != 0U && !cbt_tac_adv)) {
                    mo->sprint = 0U;
                }
            } else if (mo->fire != 0U || mo->ads != 0U) {
                mo->sprint = 0U;
            }
            if (door_or_vault_active == 0U && combat_.IsStoppingThisTick(bot_idx, now_tick)) {
                if (mo->fire != 0U) {
                    mo->forward = 0.0f;
                    mo->strafe  = 0.0f;
                    mo->sprint  = 0U;
                }
            }
            const int32_t zoom_level = (mo->ads != 0U && mo->reload == 0U && mo->sprint == 0U) ? 1 : 0;
            rt_->WriteEntryZoomLevel(bot_idx, zoom_level);
        } else {
            // 热切回旧基线 (combat_enable==0) 时清零 sub+0xE4，确保同局 A/B 100% 公平
            rt_->WriteEntryZoomLevel(bot_idx, 0);
        }
    }
    // Wave 2A (专题 A-5) + 突击卡槽自愈: 无任何活跃装备 FSM、非反甲、非救人、非医疗自救烟，却在 visible!=0 && dist<=10m 残留手持 slot>=2 时自动回切主武器 slot 0
    // 突击兵 (bot_class==0) 解除豁免并保留 1.2s (36t) 投掷/发射动画保护窗及 fire==0 守卫，避免打断正常出手瞬间
    if (shared_.enable != 0U && visible != 0U && !is_armor_active &&
        bot_idx >= 0 && bot_idx < MAX_BOTS &&
        ((now_tick + static_cast<uint64_t>(bot_idx)) % 12ULL) == 0ULL &&
        !phase2_.IsMedicHealSmokeActiveOrPending(bot_idx, now_tick) &&
        !phase2_.HasMedicHealAfterSmokeWindow(bot_idx, now_tick)) {
        static uint64_t s_assault_slot2_since[MAX_BOTS]{};
        const BotSnapshot& sl_snap = l1_.GetCachedBot(bot_idx);
        if (sl_snap.valid && sl_snap.alive) {
            SupportTaskView sl_stv{};
            const bool is_reviving_now = rt_->ReadSupportTaskView(bot_idx, sl_stv) && (sl_stv.kind == 1U);
            const int32_t active_slot = rt_->ReadActiveWeaponSlotIndex(bot_idx);
            if (!is_reviving_now && active_slot >= 2) {
                const auto& sl_cst = combat_.GetState(bot_idx);
                float sl_enemy_dist = sl_cst.last_valid_dist;
                if (sl_cst.has_prev_target_pos) {
                    const float dx = sl_cst.prev_target_pos.x - sl_snap.pos.x;
                    const float dy = sl_cst.prev_target_pos.y - sl_snap.pos.y;
                    const float dz = sl_cst.prev_target_pos.z - sl_snap.pos.z;
                    sl_enemy_dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                } else if (sl_snap.combat_state != 0U &&
                           std::isfinite(sl_snap.combat_target_pos.x) &&
                           std::isfinite(sl_snap.combat_target_pos.z)) {
                    const float dx = sl_snap.combat_target_pos.x - sl_snap.pos.x;
                    const float dy = sl_snap.combat_target_pos.y - sl_snap.pos.y;
                    const float dz = sl_snap.combat_target_pos.z - sl_snap.pos.z;
                    sl_enemy_dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                }
                if (std::isfinite(sl_enemy_dist) && sl_enemy_dist > 0.05f && sl_enemy_dist <= 10.0f) {
                    if (sl_snap.bot_class == 0) {
                        const bool gadget_firing_now =
                            IsValidUserPtr(move_out_ptr) && (reinterpret_cast<const BotMoveOut*>(move_out_ptr)->fire != 0U);
                        if (gadget_firing_now) {
                            s_assault_slot2_since[bot_idx] = now_tick;
                        } else if (s_assault_slot2_since[bot_idx] == 0ULL ||
                                   now_tick < s_assault_slot2_since[bot_idx] ||
                                   (now_tick - s_assault_slot2_since[bot_idx]) > 180ULL) {
                            s_assault_slot2_since[bot_idx] = now_tick;
                        } else if ((now_tick - s_assault_slot2_since[bot_idx]) >= 36ULL) {
                            rt_->PulseWeaponSlot(bot_idx, 0);
                            s_assault_slot2_since[bot_idx] = 0ULL;
                        }
                    } else {
                        rt_->PulseWeaponSlot(bot_idx, 0);
                    }
                } else if (sl_snap.bot_class == 0) {
                    s_assault_slot2_since[bot_idx] = 0ULL;
                }
            } else if (sl_snap.bot_class == 0) {
                s_assault_slot2_since[bot_idx] = 0ULL;
            }
        }
    }
    if (shared_.enable == 0U) {
        l3_.ReleaseJumpIfHeld(bot_idx, *rt_);
        // 红队 P0-4：即使热切关闭大脑，也要确保残留蹲/趴状态安全起立
        if (bot_idx >= 0 && bot_idx < MAX_BOTS && stance_[bot_idx].mode != StanceMode::Stand) {
            if (rt_->ReadBotPose(bot_idx) > 0) {
                rt_->RequestBotPose(bot_idx, 0);
                combat_.InvalidateRayCache(bot_idx);
            }
            ResetBotStance(bot_idx);
        }
        return;
    }
    // 叠加 VU-Combat 活跃交火/0.5s 脱战硬让权护栏 (GM 第0章 & GO §4.5 B)
    // M3 P1 红队 P0-1：若 VU-Combat 主动处于 TACTICAL_ADVANCE（超包络/僵持破局全速冲锋），
    // 或 Phase 2B / Wave 2A 突击兵正处于借烟全速冲锋窗 (assault_smoke_push)，强制穿透交火停跑让 L3Steering 全速突进！
    const bool hold_prone_stance = (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
                                   (stance_[bot_idx].mode == StanceMode::ProneBipod ||
                                    stance_[bot_idx].mode == StanceMode::CoverBipod ||
                                    stance_[bot_idx].mode == StanceMode::CoverProne);
    const bool prone_deploy_grace = (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
                                    (stance_[bot_idx].mode == StanceMode::ProneBipod) &&
                                    (now_tick >= stance_[bot_idx].mode_enter_tick) &&
                                    ((now_tick - stance_[bot_idx].mode_enter_tick) < 24ULL);
    const bool vanguard_on = (shared_.phase2_flags & kPhase2FlagAssaultVanguard) != 0U;
    bool assault_smoke_push = ((shared_.phase2_flags & (kPhase2FlagAssaultAggro | kPhase2FlagAssaultVanguard)) != 0U) &&
                              targeting_.IsAssaultSmokePushing(bot_idx, now_tick);
    // Stage 4A 热修: 行动模式且 ops_push_into_zone 时，突击(0)/医疗(1)/非架脚架支援(2)身处烟内或前往目标旗前方 <=22m 有烟，
    // 均激活 smoke_push 穿透 combat_busy 全速冲锋（不再只限突击兵，不再因距旗 >28m 被清除）
    bool ops_smoke_push = false;
    const bool recent_cqb_no_smoke_push =
        (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
        (combat_.GetHandoff(bot_idx).last_combat_tick != 0ULL) &&
        (now_tick <= combat_.GetHandoff(bot_idx).last_combat_tick + 18ULL) &&
        (combat_.GetState(bot_idx).last_valid_dist > 0.05f) &&
        (combat_.GetState(bot_idx).last_valid_dist <= 12.0f);
    if (shared_.ops_mode_active != 0U && bot_idx >= 0 && bot_idx < MAX_BOTS &&
        ops_push_into_zone_[bot_idx] != 0U && !hold_prone_stance && !recent_cqb_no_smoke_push) {
        const BotSnapshot& sp_self = l1_.GetCachedBot(bot_idx);
        if (sp_self.valid && sp_self.alive && sp_self.bot_class != 3) {
            BotNav* sm_nav = rt_->GetBotNav(bot_idx, shared_.guard_skips);
            NavMeshHeader sm_hdr{};
            const bool has_sm_hdr = (sm_nav != nullptr) && ResolveCachedNavHeader(sm_nav->navmesh_ptr, sm_hdr, now_tick);
            bool smoke_on_path = targeting_.HasSmokeNearPoint(sp_self.pos, 9.0f, now_tick);
            if (!smoke_on_path) {
                const int32_t ag = l1_.GetOpsAssignedGoal(bot_idx);
                if (ag >= 0 && ag < l1_.GetCachedGoalCount()) {
                    const GoalInfo& agi = l1_.GetCachedGoal(ag);
                    if (agi.valid) {
                        const float dx = agi.pos.x - sp_self.pos.x;
                        const float dz = agi.pos.z - sp_self.pos.z;
                        const float dg = std::hypot(dx, dz);
                        if (dg > 2.0f) {
                            // S5-2 房区防撞墙: 若活跃 A* 航点正在反向绕出封闭院落/房区，或正前方 3.5m 被实墙阻断，
                            // 严禁隔着实心砖墙探测 11..22m 街面烟幕强开 ops_smoke_push！
                            bool blocked_by_courtyard_wall = false;
                            if (sm_nav != nullptr && sm_nav->point_count > 0 &&
                                sm_nav->cur_wp_idx >= 0 && sm_nav->cur_wp_idx < sm_nav->point_count &&
                                sm_nav->cur_wp_idx < MAX_WAYPOINTS) {
                                int32_t wi = sm_nav->cur_wp_idx;
                                Vec3 wp = sm_nav->waypoints[wi];
                                if (std::hypot(wp.x - sp_self.pos.x, wp.z - sp_self.pos.z) < 0.85f &&
                                    (wi + 1) < sm_nav->point_count && (wi + 1) < MAX_WAYPOINTS) {
                                    wp = sm_nav->waypoints[wi + 1];
                                }
                                const float wdx = wp.x - sp_self.pos.x;
                                const float wdz = wp.z - sp_self.pos.z;
                                const float wd  = std::hypot(wdx, wdz);
                                if (wd >= 0.35f && (wdx * dx + wdz * dz) < -0.20f * wd * dg) {
                                    blocked_by_courtyard_wall = true;
                                }
                            }
                            if (!blocked_by_courtyard_wall) {
                                const float step1 = (std::min)(11.0f, dg);
                                const float step2 = (std::min)(22.0f, dg);
                                const Vec3 p1{sp_self.pos.x + dx * (step1 / dg), sp_self.pos.y, sp_self.pos.z + dz * (step1 / dg)};
                                const Vec3 p2{sp_self.pos.x + dx * (step2 / dg), sp_self.pos.y, sp_self.pos.z + dz * (step2 / dg)};
                                const bool p1_walkable = !has_sm_hdr || TerrainMap::HasWalkableLine2D(sm_hdr, sp_self.pos, p1);
                                if (p1_walkable) {
                                    smoke_on_path = targeting_.HasSmokeNearPoint(p1, 9.0f, now_tick);
                                    if (!smoke_on_path && (!has_sm_hdr || TerrainMap::HasWalkableLine2D(sm_hdr, p1, p2))) {
                                        smoke_on_path = targeting_.HasSmokeNearPoint(p2, 9.0f, now_tick);
                                    }
                                }
                            }
                        }
                    }
                }
            }
            if (smoke_on_path) {
                ops_smoke_push = true;
                assault_smoke_push = true;
            }
        }
    }
    bool ops_has_close_enemy_25m = false;
    if (bot_idx >= 0 && bot_idx < MAX_BOTS && visible != 0U) {
        const BotSnapshot& sp_self = l1_.GetCachedBot(bot_idx);
        const auto& sp_cst = combat_.GetState(bot_idx);
        const bool sp_has_self_tgt = (sp_self.combat_state != 0U &&
                                      std::isfinite(sp_self.combat_target_pos.x) &&
                                      std::isfinite(sp_self.combat_target_pos.z));
        if (sp_self.valid && (sp_cst.has_prev_target_pos || sp_has_self_tgt)) {
            const Vec3 tgt_p = sp_cst.has_prev_target_pos ? sp_cst.prev_target_pos : sp_self.combat_target_pos;
            const float d_close = std::hypot(tgt_p.x - sp_self.pos.x,
                                             tgt_p.z - sp_self.pos.z);
            // 手术 2: 行动攻方突击兵与未架枪支援兵不再因 10~25m 接敌截断前压机动，允许继续前压进 <=10m 纯腰射
            const bool is_ops_atk_self = (shared_.ops_mode_active != 0U) &&
                                         (shared_.ops_attacker_team > 0) &&
                                         (sp_self.team == shared_.ops_attacker_team);
            const bool bipod_active = hold_prone_stance || combat_.IsBipodSupported(bot_idx);
            const bool ops_atk_cqb_push_exempt = is_ops_atk_self &&
                                                 (sp_self.bot_class == 0 ||
                                                  (sp_self.bot_class == 2 && !bipod_active));
            if (d_close <= 25.0f && (!ops_atk_cqb_push_exempt || d_close <= 10.0f)) {
                ops_has_close_enemy_25m = true;
            }
            if (assault_smoke_push) {
                const Vec3 self_eye{sp_self.pos.x, sp_self.pos.y + 1.55f, sp_self.pos.z};
                Vec3 tgt_probe = tgt_p;
                if (std::fabs(tgt_probe.y - sp_self.pos.y) < 0.45f) {
                    tgt_probe.y += 1.15f;
                }
                const SmokeVis push_sv =
                    ((shared_.targeting_flags & kTargetingFlagSmoke) != 0U)
                        ? targeting_.ComputeSmokeVisibility(self_eye, tgt_probe, now_tick, rt_, bot_idx, 0ULL, 0ULL)
                        : SmokeVis::Clear;
                // Smoke Batch 3: 浓烟硬遮断 (Occluded, L_eff>=3.5m) 期间绝不在 16~18m 烟外提前刹停借烟冲锋；
                // 仅当出烟晴朗 (Clear && <=28m) 或冲入烟内薄雾近身剪影区 (Silhouette/Clear && <=18m/16m) 才解除冲锋交还近战腰射/交火
                const float smoke_cqb_yield_d = (sp_self.bot_class == 0) ? 18.0f : 16.0f;
                if ((!ops_smoke_push && push_sv == SmokeVis::Clear && d_close <= 28.0f) ||
                    (push_sv != SmokeVis::Occluded && d_close <= smoke_cqb_yield_d)) {
                    targeting_.ClearAssaultSmokePush(bot_idx);
                    assault_smoke_push = false;
                    ops_smoke_push     = false;
                }
            }
        }
    }
    if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
        ops_smoke_push_[bot_idx] = ops_smoke_push ? 1U : 0U;
    }
    const bool ops_sprint_move = (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
                                 (ops_sprint_approach_[bot_idx] != 0U) &&
                                 !hold_prone_stance &&
                                 !ops_has_close_enemy_25m;
    const bool tac_adv = (((shared_.combat_enable != 0U) && !prone_deploy_grace) &&
                          combat_.IsTacticalAdvancing(bot_idx, now_tick)) ||
                         assault_smoke_push ||
                         ops_sprint_move;
    bool combat_busy = (!tac_adv) && ((visible != 0U) || combat_.IsInActiveCombat(bot_idx, now_tick));
    if (!tac_adv && !combat_busy && IsValidUserPtr(move_out_ptr)) {
        const auto* mo = reinterpret_cast<const BotMoveOut*>(move_out_ptr);
        if (mo->fire != 0U || mo->ads != 0U) {
            combat_busy = true;
        }
    }
    const uint8_t eff_visible = combat_busy ? 1U : 0U;
    bool has_threat = false;
    Vec3 threat_pos{};
    if (combat_busy && bot_idx >= 0 && bot_idx < MAX_BOTS) {
        const auto& cst = combat_.GetState(bot_idx);
        if (cst.has_prev_target_pos) {
            has_threat = true;
            threat_pos = cst.prev_target_pos;
        } else {
            const BotSnapshot& snap = l1_.GetCachedBot(bot_idx);
            if (snap.valid && snap.combat_state != 0U) {
                has_threat = true;
                threat_pos = snap.combat_target_pos;
            }
        }
    }

    // Wave 2A (bit11 / HB §6 修复2): 剩余真关门交互且 visible!=0 && dist<=10m 贴脸遇敌，不让 DoorTransit 锁死射击！
    if ((shared_.phase2_flags & kPhase2FlagDoorwayPeek) != 0U &&
        door_or_vault_active != 0U && visible != 0U &&
        shared_.combat_enable != 0U && IsValidUserPtr(move_out_ptr) &&
        bot_idx >= 0 && bot_idx < MAX_BOTS) {
        const auto& ho  = combat_.GetHandoff(bot_idx);
        const auto& cst = combat_.GetState(bot_idx);
        const BotSnapshot& dself = l1_.GetCachedBot(bot_idx);
        float d_door_enemy = cst.last_valid_dist;
        if (has_threat && dself.valid) {
            d_door_enemy = std::hypot(threat_pos.x - dself.pos.x, threat_pos.z - dself.pos.z);
        }
        if (ho.last_fire_cmd_tick == now_tick && ho.last_fire_cmd != 0U &&
            d_door_enemy > 0.05f && d_door_enemy <= 10.0f) {
            auto* mo = reinterpret_cast<BotMoveOut*>(move_out_ptr);
            mo->fire   = 1U;
            mo->ads    = ho.last_ads_cmd;
            mo->sprint = 0U;
            mo->yaw    = Wrap2Pi(ho.last_fire_yaw);
            mo->pitch  = ho.last_fire_pitch;
            rt_->WriteEntryYaw(bot_idx, mo->yaw);
        }
    }

    const uint64_t b_spawn_tick = (bot_idx >= 0 && bot_idx < MAX_BOTS) ? spawn_tick_[bot_idx] : 0ULL;
    const bool ops_push = (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
                          (ops_push_into_zone_[bot_idx] != 0U) &&
                          (cached_bot_hp >= 35.0f);
    const bool combat_shot_blocked = (visible != 0U && shared_.combat_enable != 0U &&
                                      bot_idx >= 0 && bot_idx < MAX_BOTS &&
                                      combat_.GetState(bot_idx).shot_clear == 0U);
    l3_.OnBotMove(bot_idx,
                  reinterpret_cast<BotMoveOut*>(move_out_ptr),
                  eff_visible,
                  door_or_vault_active,
                  *rt_,
                  l1_,
                  l2_,
                  shared_,
                  telemetry_,
                  has_threat,
                  threat_pos,
                  tac_adv,
                  round_freeze_active_,
                  b_spawn_tick,
                  hold_prone_stance,
                  combat_shot_blocked,
                  ops_push);
    // Stage 4A 热修: 行动模式冲刺切近且无 <25m 近敌时，允许 L3Steering 输出 mo->sprint = 1 满速冲刺
    if (ops_sprint_move && door_or_vault_active == 0U && IsValidUserPtr(move_out_ptr)) {
        auto* mo = reinterpret_cast<BotMoveOut*>(move_out_ptr);
        if (mo->fire == 0U && mo->ads == 0U && mo->reload == 0U && mo->forward > 0.45f) {
            mo->sprint = 1U;
        }
    }
    // v0.4 返工 + S3-0 + S5-2 全模式统一:
    // 当 L3Steering 正在执行快跑推进 (tac_adv)、隔墙受阻绕障 (IsBlockedLosEscaping) 或脱困后撤且当前未开火时，
    // 同步 VuCombat out_yaw 至 L3 导航朝向，根除隔墙旧瞄准角把刚走上正常 A* 航线的 Bot 拽回死墙；正常驻停对枪零触碰！
    if (IsValidUserPtr(move_out_ptr)) {
        const auto* cmo_sync = reinterpret_cast<const BotMoveOut*>(move_out_ptr);
        const bool cover_sync =
            tac_adv && (l3_.IsCoverBounding(bot_idx) || l3_.IsForcedCoverBounding(bot_idx));
        const bool route_escape_sync =
            (cmo_sync->fire == 0U) &&
            ((tac_adv && (ops_sprint_move || assault_smoke_push)) ||
             l3_.IsBlockedLosEscaping(bot_idx, now_tick) ||
             l3_.IsUnstuckRetreating(bot_idx, now_tick));
        if (cover_sync || route_escape_sync) {
            combat_.SyncOutYaw(bot_idx, cmo_sync->yaw);
        }
    }

    // 阶段 2B + S5-2 反屎山重构（100% 保证 L3 A* 正常走线！）：
    // 彻底废除过去在 L3Steering 之后脱离 A* 航点硬改移动方向的 short_chase 与 spotted_chase（4点盲探/拉朝向直冲导致征服与行动隔墙怼墙、院落转圈）。
    // 现役铁律：
    //   1) 丢视短窗 (<=1.5s 近距平移面朝 / <=2.0s 前向窄锥预瞄) 仅允许转动上半身枪口，且必须 100% 把原 L3 世界速度重投影回局部 forward/strafe，脚下移动轨迹分毫不改！
    //   2) <28m 被标记 (Spotted) 敌军仅当 L3 已经沿正常 A* 航线正向前进且航向自然朝向该侧半球 (dot>=0) 时允许挂 sprint=1 提速包抄，绝不改 mo->yaw / forward / strafe 半分！
    bool in_corner_preaim = false;
    if (!combat_busy && !tac_adv && door_or_vault_active == 0U &&
        bot_idx >= 0 && bot_idx < MAX_BOTS &&
        !l3_.IsUnstuckRetreating(bot_idx, now_tick) &&
        !l3_.IsBlockedLosEscaping(bot_idx, now_tick) &&
        shared_.combat_enable != 0U &&
        (shared_.targeting_flags & kTargetingFlagAggro) != 0U &&
        IsValidUserPtr(move_out_ptr)) {
        auto* mo = reinterpret_cast<BotMoveOut*>(move_out_ptr);
        const auto& ho = combat_.GetHandoff(bot_idx);
        const BotSnapshot& snap = l1_.GetCachedBot(bot_idx);
        if (mo->fire == 0U && mo->reload == 0U && snap.valid && snap.alive &&
            ho.last_combat_tick > 0ULL && now_tick > ho.last_combat_tick) {
            const uint64_t since = now_tick - ho.last_combat_tick;
            if (since >= 6ULL && since <= 60ULL) { // 0.2s .. 2.0s 纯枪口预瞄窗（零脱离 A* 盲追）
                float live_tgt_hp = ho.last_target_hp;
                if (IsValidUserPtr(ho.last_target_health)) {
                    const float raw_hp = rt_->SafeReadF32(ho.last_target_health + OFF_HEALTH_COMP_HP);
                    if (std::isfinite(raw_hp)) {
                        live_tgt_hp = raw_hp;
                    }
                }
                if (live_tgt_hp > 1.0f && live_tgt_hp <= 200.0f) {
                    const float dx  = ho.last_threat_pos.x - snap.pos.x;
                    const float dy  = std::fabs(ho.last_threat_pos.y - snap.pos.y);
                    const float dz  = ho.last_threat_pos.z - snap.pos.z;
                    const float d2d = std::sqrt(dx * dx + dz * dz);
                    if (std::isfinite(d2d) && d2d > 1.0f) {
                        bool smoke_blocks_threat = false;
                        if ((shared_.targeting_flags & kTargetingFlagSmoke) != 0U) {
                            const Vec3 my_eye{snap.pos.x, snap.pos.y + 1.55f, snap.pos.z};
                            Vec3 threat_probe = ho.last_threat_pos;
                            if (std::fabs(threat_probe.y - snap.pos.y) < 0.45f) {
                                threat_probe.y += 1.15f;
                            }
                            smoke_blocks_threat =
                                (targeting_.ComputeSmokeVisibility(my_eye, threat_probe, now_tick, rt_, bot_idx, 0ULL, 0ULL) ==
                                 SmokeVis::Occluded);
                        }
                        if (smoke_blocks_threat) {
                            chase_active_until_[bot_idx] = 0ULL;
                            chase_anchor_tick_[bot_idx]  = 0ULL;
                            preaim_active_[bot_idx]      = 0U;
                        } else {
                            const float threat_yaw = Wrap2Pi(std::atan2(-dx, dz));
                            // 精简零屎山近战残血收割 (不降智 + 100% 不碰壁):
                            // 彻底废除 4 点斜向切点盲探！仅当同层开阔直通无任何 .nav 墙体 (HasWalkableLine2D==true)、
                            // <=18m 近距残血 (<=65HP) 且未与当前 A* 航点背道而驰 (dot>=0) 时允许 <=2.0s 直线补刀，隔任何墙体一律 100% 走 A*！
                            bool open_cqb_finishing = false;
                            const bool class_can_finish =
                                (snap.bot_class == 0 && ho.last_my_hp >= 45.0f) ||
                                ((snap.bot_class == 1 || snap.bot_class == 2) && ho.last_my_hp >= 70.0f);
                            if (class_can_finish && since <= 60ULL && live_tgt_hp <= 65.0f &&
                                d2d >= 2.5f && d2d <= 18.0f && dy <= 1.8f) {
                                BotNav* cnav = rt_->GetBotNav(bot_idx, shared_.guard_skips);
                                NavMeshHeader chdr{};
                                bool direct_open_floor = false;
                                if (cnav != nullptr && ResolveCachedNavHeader(cnav->navmesh_ptr, chdr, now_tick)) {
                                    direct_open_floor = TerrainMap::HasWalkableLine2D(chdr, snap.pos, ho.last_threat_pos);
                                }
                                if (direct_open_floor && cnav != nullptr && cnav->point_count > 0 &&
                                    cnav->cur_wp_idx >= 0 && cnav->cur_wp_idx < cnav->point_count &&
                                    cnav->cur_wp_idx < MAX_WAYPOINTS) {
                                    const Vec3& cwp = cnav->waypoints[cnav->cur_wp_idx];
                                    const float cwdx = cwp.x - snap.pos.x;
                                    const float cwdz = cwp.z - snap.pos.z;
                                    const float cwd  = std::hypot(cwdx, cwdz);
                                    if (cwd >= 0.35f && (cwdx * dx + cwdz * dz) < 0.0f) {
                                        direct_open_floor = false; // A* 需反向绕门，严禁偏航
                                    }
                                }
                                if (direct_open_floor) {
                                    if (now_tick <= chase_active_until_[bot_idx]) {
                                        if (chase_anchor_tick_[bot_idx] != 0ULL && now_tick >= chase_anchor_tick_[bot_idx] + 30ULL) {
                                            if (std::hypot(snap.pos.x - chase_anchor_[bot_idx].x,
                                                           snap.pos.z - chase_anchor_[bot_idx].z) < 0.6f) {
                                                chase_active_until_[bot_idx] = 0ULL;
                                                chase_cd_until_[bot_idx]     = now_tick + 180ULL;
                                                chase_anchor_tick_[bot_idx]  = 0ULL;
                                            } else {
                                                chase_anchor_[bot_idx]       = snap.pos;
                                                chase_anchor_tick_[bot_idx]  = now_tick;
                                                open_cqb_finishing           = true;
                                            }
                                        } else {
                                            open_cqb_finishing = true;
                                        }
                                    } else if (now_tick >= chase_cd_until_[bot_idx]) {
                                        chase_active_until_[bot_idx] = now_tick + 60ULL;
                                        chase_cd_until_[bot_idx]     = now_tick + 240ULL;
                                        chase_anchor_[bot_idx]       = snap.pos;
                                        chase_anchor_tick_[bot_idx]  = now_tick;
                                        open_cqb_finishing           = true;
                                    }
                                }
                            }

                            if (open_cqb_finishing) {
                                const float cur_y = std::isfinite(snap.yaw) ? snap.yaw : threat_yaw;
                                const float dy_c  = NormRad(threat_yaw - cur_y);
                                const float sm_y  = Wrap2Pi(cur_y + ((dy_c > 0.28f) ? 0.28f : ((dy_c < -0.28f) ? -0.28f : dy_c)));
                                mo->yaw     = sm_y;
                                mo->forward = 1.0f;
                                mo->strafe  = 0.0f;
                                mo->sprint  = (d2d > 7.0f && std::fabs(dy_c) < 0.65f) ? 1U : 0U;
                                rt_->WriteEntryYaw(bot_idx, sm_y);
                                in_corner_preaim = true;
                            } else {
                                auto apply_gun_face_preserve_l3_walk = [&](float target_gun_yaw, float speed_scale) noexcept {
                                    const float cur_y    = std::isfinite(snap.yaw) ? snap.yaw : target_gun_yaw;
                                    const float dy_t     = NormRad(target_gun_yaw - cur_y);
                                    const float sm_y     = Wrap2Pi(cur_y + ((dy_t > 0.28f) ? 0.28f : ((dy_t < -0.28f) ? -0.28f : dy_t)));
                                    const float old_sy   = std::sin(mo->yaw);
                                    const float old_cy   = std::cos(mo->yaw);
                                    const float world_dx = mo->forward * (-old_sy) + mo->strafe * (-old_cy);
                                    const float world_dz = mo->forward * ( old_cy) + mo->strafe * (-old_sy);
                                    const float new_sy   = std::sin(sm_y);
                                    const float new_cy   = std::cos(sm_y);
                                    const float nf       = (world_dx * (-new_sy) + world_dz * ( new_cy)) * speed_scale;
                                    const float ns       = (world_dx * (-new_cy) + world_dz * (-new_sy)) * speed_scale;
                                    mo->yaw     = sm_y;
                                    mo->forward = (nf > 1.0f) ? 1.0f : ((nf < -1.0f) ? -1.0f : nf);
                                    mo->strafe  = (ns > 1.0f) ? 1.0f : ((ns < -1.0f) ? -1.0f : ns);
                                    if (mo->forward < 0.70f || std::fabs(mo->strafe) > 0.35f) {
                                        mo->sprint = 0U;
                                    }
                                    rt_->WriteEntryYaw(bot_idx, sm_y);
                                    in_corner_preaim        = true;
                                    preaim_active_[bot_idx] = 1U;
                                };

                                if (since <= 45ULL && d2d >= 2.0f && d2d <= 22.0f && dy <= 3.5f) {
                                    // 脱战 <=1.5s 且 <=22m 存活威胁：上半身保持枪口戒备，双脚严格沿原 L3 A* 世界轨迹平移走线！
                                    apply_gun_face_preserve_l3_walk(threat_yaw, 0.85f);
                                    mo->sprint = 0U;
                                } else if (since <= 60ULL && d2d >= 2.0f && d2d <= 40.0f && dy <= 3.5f) {
                                    // 22..40m 拐角 2.0s 窄锥预瞄：同样重投影局部 forward/strafe，彻底消除转枪口带偏走线蹭墙！
                                    const float ang_diff = std::fabs(NormRad(threat_yaw - mo->yaw));
                                    const float lim = (preaim_active_[bot_idx] != 0U) ? 1.15f : 0.85f;
                                    if (ang_diff <= lim) {
                                        apply_gun_face_preserve_l3_walk(threat_yaw, 1.0f);
                                    } else {
                                        preaim_active_[bot_idx] = 0U;
                                    }
                                } else {
                                    preaim_active_[bot_idx] = 0U;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    // S5-2 纯净顺路冲刺（零改向、零脱离 A*）：
    // 仅当 L3Steering 已沿正常 A* 航点正向前进 (forward > 0.65) 且 <28m 烟外红标敌军自然位于当前 A* 航向同侧半球时，挂 sprint=1 提速，绝不碰 yaw/forward/strafe！
    if (!in_corner_preaim && !combat_busy && !tac_adv && eff_visible == 0U && door_or_vault_active == 0U && !hold_prone_stance &&
        bot_idx >= 0 && bot_idx < MAX_BOTS && !l3_.IsUnstuckRetreating(bot_idx, now_tick) && IsValidUserPtr(move_out_ptr) &&
        (shared_.targeting_flags & kTargetingFlagPrio) != 0U) {
        auto* mo = reinterpret_cast<BotMoveOut*>(move_out_ptr);
        if (mo->fire == 0U && mo->ads == 0U && mo->reload == 0U &&
            mo->forward > 0.65f && std::fabs(mo->strafe) < 0.45f && std::isfinite(mo->yaw)) {
            const BotSnapshot& sp_self = l1_.GetCachedBot(bot_idx);
            const float sp_hp = rt_->ReadBotHealth(bot_idx);
            const bool sp_class_ok = (sp_self.bot_class == 0 && sp_hp >= 40.0f) ||
                                     ((sp_self.bot_class == 1 || sp_self.bot_class == 2) && sp_hp >= 65.0f);
            Vec3 spotted_pos{};
            if (sp_self.valid && sp_self.alive && sp_class_ok &&
                targeting_.FindNearestSpottedEnemy(sp_self.team, sp_self.pos, 28.0f, spotted_pos, now_tick)) {
                const float tdx = spotted_pos.x - sp_self.pos.x;
                const float tdz = spotted_pos.z - sp_self.pos.z;
                const float td  = std::hypot(tdx, tdz);
                if (td > 8.0f) {
                    const float l3_fx = -std::sin(mo->yaw);
                    const float l3_fz =  std::cos(mo->yaw);
                    if ((l3_fx * tdx + l3_fz * tdz) >= 0.0f) {
                        mo->sprint = 1U;
                    }
                }
            }
        }
    }

    // Wave S2-C2 (图3根治): 巷道中远距交火停步防扎堆展开（严守无 Hook I 物理边界：必须先过 .nav 直线可行走校验）
    if (combat_busy && !hold_prone_stance && door_or_vault_active == 0U &&
        bot_idx >= 0 && bot_idx < MAX_BOTS && IsValidUserPtr(move_out_ptr) &&
        combat_.IsStoppingThisTick(bot_idx, now_tick) && !combat_.IsBipodSupported(bot_idx)) {
        const BotSnapshot& cs_self = l1_.GetCachedBot(bot_idx);
        if (cs_self.valid && cs_self.alive && (cs_self.team == 1 || cs_self.team == 2)) {
            int32_t crowd_cnt = 0;
            float rep_x = 0.0f;
            float rep_z = 0.0f;
            const int32_t cached_n = l1_.GetCachedBotCount();
            for (int32_t j = 0; j < cached_n && j < MAX_BOTS; ++j) {
                if (j == bot_idx) continue;
                const BotSnapshot& mate = l1_.GetCachedBot(j);
                if (!mate.valid || !mate.alive || mate.team != cs_self.team) continue;
                if (std::fabs(mate.pos.y - cs_self.pos.y) > 2.0f) continue;
                const float dx = cs_self.pos.x - mate.pos.x;
                const float dz = cs_self.pos.z - mate.pos.z;
                const float d2 = dx * dx + dz * dz;
                if (d2 > 0.01f && d2 <= 2.8f * 2.8f) {
                    const float inv_d = 1.0f / std::sqrt(d2);
                    rep_x += dx * inv_d;
                    rep_z += dz * inv_d;
                    ++crowd_cnt;
                }
            }
            if (crowd_cnt >= 2) {
                const float rlen = std::hypot(rep_x, rep_z);
                if (rlen > 0.1f) {
                    const float ux = rep_x / rlen;
                    const float uz = rep_z / rlen;
                    const Vec3 spread_pt{cs_self.pos.x + ux * 2.2f, cs_self.pos.y, cs_self.pos.z + uz * 2.2f};
                    bool spread_ok = false;
                    BotNav* snav = rt_->GetBotNav(bot_idx, shared_.guard_skips);
                    NavMeshHeader shdr{};
                    if (snav != nullptr && ResolveCachedNavHeader(snav->navmesh_ptr, shdr, now_tick)) {
                        spread_ok = TerrainMap::HasWalkableLine2D(shdr, cs_self.pos, spread_pt);
                    } else if (snav == nullptr || snav->navmesh_ptr == nullptr) {
                        spread_ok = true;
                    }
                    if (spread_ok) {
                        auto* mo = reinterpret_cast<BotMoveOut*>(move_out_ptr);
                        const float sy = std::sin(mo->yaw);
                        const float cy = std::cos(mo->yaw);
                        const float nf = (ux * (-sy) + uz * cy) * 0.65f;
                        const float ns = (ux * (-cy) + uz * (-sy)) * 0.65f;
                        mo->forward = (nf > 1.0f) ? 1.0f : ((nf < -1.0f) ? -1.0f : nf);
                        mo->strafe  = (ns > 1.0f) ? 1.0f : ((ns < -1.0f) ? -1.0f : ns);
                        mo->sprint  = 0U;
                    }
                }
            }
        }
    }

    // Wave S2-C3 + v0.4 整顿: 解除对突击兵一刀切剥夺！全步兵残血遇袭且非架枪/非贴脸时，用 .nav FindNearbyCover 侧滑进掩体回血再反击
    // Stage 4A (S4-1): 行动模式圈外压进态 (ops_push && hp>=35) 豁免回撤进掩体
    if (ops_push && bot_idx >= 0 && bot_idx < MAX_BOTS) {
        cover_retreat_until_[bot_idx] = 0ULL;
    }
    if (!ops_push && !hold_prone_stance && door_or_vault_active == 0U &&
        bot_idx >= 0 && bot_idx < MAX_BOTS && IsValidUserPtr(move_out_ptr) &&
        !combat_.IsBipodSupported(bot_idx)) {
        const BotSnapshot& cr_self = l1_.GetCachedBot(bot_idx);
        const float cr_hp = rt_->ReadBotHealth(bot_idx);
        const bool retreat_class_ok = (cr_self.bot_class >= 0 && cr_self.bot_class <= 3);
        const float retreat_hp_th = (cr_self.bot_class == 0) ? 42.0f : 45.0f;
        const float retreat_min_d = (cr_self.bot_class == 0) ? 10.0f : 12.0f;
        const bool recently_hurt = (stance_[bot_idx].last_damage_tick != 0ULL &&
                                    now_tick >= stance_[bot_idx].last_damage_tick &&
                                    (now_tick - stance_[bot_idx].last_damage_tick) <= 45ULL);
        if (cr_self.valid && cr_self.alive && retreat_class_ok && has_threat) {
            const float td = std::hypot(threat_pos.x - cr_self.pos.x, threat_pos.z - cr_self.pos.z);
            if (now_tick >= cover_retreat_until_[bot_idx] && now_tick >= cover_retreat_cd_[bot_idx] &&
                cr_hp > 0.0f && cr_hp < retreat_hp_th && recently_hurt && td >= retreat_min_d) {
                BotNav* cnav = rt_->GetBotNav(bot_idx, shared_.guard_skips);
                NavMeshHeader chdr{};
                Vec3 cov_pt{};
                if (cnav != nullptr && ResolveCachedNavHeader(cnav->navmesh_ptr, chdr, now_tick) &&
                    TerrainMap::FindNearbyCover(chdr, cr_self.pos, threat_pos, 2.5f, 9.5f, cov_pt) &&
                    TerrainMap::HasWalkableLine2D(chdr, cr_self.pos, cov_pt)) {
                    cover_retreat_pos_[bot_idx]   = cov_pt;
                    cover_retreat_until_[bot_idx] = now_tick + 66ULL;  // 2.2s 进掩体退避窗
                    cover_retreat_cd_[bot_idx]    = now_tick + 300ULL; // 10s 冷却防无限逃跑
                }
            }
            if (now_tick < cover_retreat_until_[bot_idx]) {
                const float cdx = cover_retreat_pos_[bot_idx].x - cr_self.pos.x;
                const float cdz = cover_retreat_pos_[bot_idx].z - cr_self.pos.z;
                const float cd  = std::hypot(cdx, cdz);
                if (cd <= 1.2f || cr_hp >= 70.0f) {
                    cover_retreat_until_[bot_idx] = 0ULL; // 已进掩体或已回血，交由 CoverCrouch/反击接管
                } else {
                    // 彻底根治 cover_retreat 与 VuCombat 互抢 EntryYaw 导致的 130°~180° 帧间瞬移抽搐！
                    // 保留当前面向（不硬写 mo->yaw / EntryYaw），把撤往掩体的方向投影为局部 forward/strafe 侧滑进掩体！
                    auto* mo = reinterpret_cast<BotMoveOut*>(move_out_ptr);
                    const float inv_cd = 1.0f / std::max(cd, 0.1f);
                    const float wx = cdx * inv_cd;
                    const float wz = cdz * inv_cd;
                    const float face_yaw = (std::isfinite(mo->yaw) && std::fabs(mo->yaw) > 1e-4f) ? mo->yaw : cr_self.yaw;
                    const float sy = std::sin(face_yaw);
                    const float cy = std::cos(face_yaw);
                    const float nf = wx * (-sy) + wz * cy;
                    const float ns = wx * (-cy) + wz * (-sy);
                    mo->forward = (nf > 1.0f) ? 1.0f : ((nf < -1.0f) ? -1.0f : nf);
                    mo->strafe  = (ns > 1.0f) ? 1.0f : ((ns < -1.0f) ? -1.0f : ns);
                    mo->sprint  = (cd > 3.0f && mo->forward > 0.70f && mo->fire == 0U) ? 1U : 0U;
                    if (mo->fire == 0U) {
                        mo->ads = 0U;
                    }
                }
            }
        }
    }

    // Phase 2A (2.4 远距重创非开火间隙温和横移，严格遵守 IsStoppingThisTick 零破坏 CU)
    if (IsValidUserPtr(move_out_ptr) && (shared_.phase2_flags & kPhase2FlagHeavyHitReact) != 0U) {
        const bool stopping = (shared_.combat_enable != 0U) && combat_.IsStoppingThisTick(bot_idx, now_tick);
        phase2_.ApplyHeavyHitMove(bot_idx,
                                  reinterpret_cast<BotMoveOut*>(move_out_ptr),
                                  door_or_vault_active,
                                  stopping,
                                  now_tick,
                                  hold_prone_stance);
    }

    // Phase 1 (P1-C 低血量找掩体蹲伏 + P1-D LMG 分场景架枪 + 红队 P0-4 全局强制站起守卫)
    if (IsValidUserPtr(move_out_ptr)) {
        UpdatePhase1StanceAndBipod(bot_idx,
                                   reinterpret_cast<BotMoveOut*>(move_out_ptr),
                                   eff_visible,
                                   door_or_vault_active,
                                   has_threat,
                                   threat_pos,
                                   tac_adv,
                                   is_armor_active,
                                   now_tick,
                                   cached_bot_hp,
                                   ops_push);

        // Wave 1A 出口统一非开火移动朝向总闸（收敛门洞、掩体跃进、脱战微威胁、无路兜底全部漏网分支）
        // HC P2-1: 若处于原生 DoorTransit Phase 0/1（闭门靠位 entrance / 调 RPC 开门），绝不覆写移动与朝向！
        const int32_t dt_phase_gate = (door_or_vault_active != 0U) ? rt_->ReadDoorTransitPhase(bot_idx) : -1;
        const bool door_opening_yield = (door_or_vault_active != 0U) && (dt_phase_gate == 0 || dt_phase_gate == 1);
        if (visible == 0U && !combat_busy && !in_corner_preaim && !door_opening_yield &&
            bot_idx >= 0 && bot_idx < MAX_BOTS &&
            stance_[bot_idx].mode == StanceMode::Stand &&
            !phase2_.IsHeavyHitStrafing(bot_idx, now_tick) &&
            !l3_.IsUnstuckRetreating(bot_idx, now_tick) &&
            !l3_.DidAlignHeadingThisTick(bot_idx, now_tick)) {
            const BotSnapshot& gsnap = l1_.GetCachedBot(bot_idx);
            if (gsnap.valid && gsnap.alive && gsnap.visible == 0U) {
                const float max_step = (door_or_vault_active != 0U) ? 0.70f : 0.48f;
                apply_noncombat_heading_gate(reinterpret_cast<BotMoveOut*>(move_out_ptr),
                                             gsnap.yaw,
                                             max_step,
                                             door_or_vault_active != 0U,
                                             gsnap.pos);
            }
        }
        // v0.4 整顿: 出口最终脏角防穿透守卫 + vis=1 反 180° 单帧瞬移守卫
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            auto* fmo = reinterpret_cast<BotMoveOut*>(move_out_ptr);
            // S5-2 全模式统一根治“隔墙索敌怼墙”：
            // 1) 当 tac_adv、L3 隔墙绕障 (IsBlockedLosEscaping)、L3 脱困后撤、或弹道被实墙阻断未开火 (combat_shot_blocked && fire==0) 时，
            //    L3Steering 正操控 Bot 沿 A* 航线绕出掩体/院门，严禁把 fmo->yaw 硬掰回墙后目标！
            // 2) 任何时候触发 >1.80rad 朝向钳位，必须同步将原世界速度重投影至新局部 forward/strafe，绝不反转世界走线方向！
            const bool allow_vis1_yaw_clamp =
                !tac_adv &&
                !l3_.IsBlockedLosEscaping(bot_idx, now_tick) &&
                !l3_.IsUnstuckRetreating(bot_idx, now_tick) &&
                !(combat_shot_blocked && fmo->fire == 0U);
            if (visible != 0U && allow_vis1_yaw_clamp && shared_.combat_enable != 0U && std::isfinite(fmo->yaw)) {
                const auto& fho = combat_.GetHandoff(bot_idx);
                if (fho.last_fire_cmd_tick == now_tick && std::isfinite(fho.last_fire_yaw)) {
                    const float ref_y = Wrap2Pi(fho.last_fire_yaw);
                    const float cur_y = Wrap2Pi(fmo->yaw);
                    const float dy_c  = NormRad(cur_y - ref_y);
                    if (std::fabs(dy_c) > 1.80f) {
                        const float clamped_y = Wrap2Pi(ref_y + ((dy_c > 0.0f) ? 0.55f : -0.55f));
                        const float old_sy   = std::sin(cur_y);
                        const float old_cy   = std::cos(cur_y);
                        const float world_dx = fmo->forward * (-old_sy) + fmo->strafe * (-old_cy);
                        const float world_dz = fmo->forward * ( old_cy) + fmo->strafe * (-old_sy);
                        const float new_sy   = std::sin(clamped_y);
                        const float new_cy   = std::cos(clamped_y);
                        const float nf       = world_dx * (-new_sy) + world_dz * ( new_cy);
                        const float ns       = world_dx * (-new_cy) + world_dz * (-new_sy);
                        fmo->yaw     = clamped_y;
                        fmo->forward = (nf > 1.0f) ? 1.0f : ((nf < -1.0f) ? -1.0f : nf);
                        fmo->strafe  = (ns > 1.0f) ? 1.0f : ((ns < -1.0f) ? -1.0f : ns);
                        if (fmo->forward < 0.45f) {
                            fmo->sprint = 0U;
                        }
                        rt_->WriteEntryYaw(bot_idx, clamped_y);
                    }
                }
            }
            if (fmo->fire == 0U && fmo->ads == 0U && (!std::isfinite(fmo->yaw) || std::fabs(fmo->yaw) <= 1e-4f)) {
                const BotSnapshot& fsnap = l1_.GetCachedBot(bot_idx);
                if (fsnap.valid && fsnap.alive && std::isfinite(fsnap.yaw)) {
                    const float safe_y = Wrap2Pi(fsnap.yaw);
                    fmo->yaw = safe_y;
                    rt_->WriteEntryYaw(bot_idx, safe_y);
                }
            }
        }
    }
}

void BrainCore::ResetBotStance(int32_t bot_idx) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return;
    }
    stance_[bot_idx] = BotStanceState{};
    phase2_.ResetBot(bot_idx);
    combat_.SetBipodSupported(bot_idx, false);
}

bool BrainCore::ResolveCachedNavHeader(const void* nav_ptr, NavMeshHeader& out_hdr, uint64_t now_tick) noexcept {
    if (nav_ptr == nullptr) return false;
    if (cached_nav_full_ && cached_nav_ptr_ == nav_ptr && cached_nav_tick_ == now_tick) {
        out_hdr = cached_nav_hdr_;
        return true;
    }
    // 16 槽零 SEH 快速命中（彻底消除亚眠 3+ 网格间单槽 cached_nav_ptr_ 反复 miss 触发 SEH + BuildIfNeeded！）
    if (nav_sem_.GetHeaderByRawPtr(nav_ptr, out_hdr)) {
        cached_nav_ptr_   = nav_ptr;
        cached_nav_hdr_   = out_hdr;
        cached_nav_inv_w_ = (out_hdr.width > 0) ? (1.0 / static_cast<double>(out_hdr.width)) : 0.0;
        cached_nav_full_  = true;
        cached_nav_tick_  = now_tick;
        l3_.SetFrameNavHeaderCache(nav_ptr, out_hdr, now_tick);
        phase2_.SetFrameNavHeaderCache(nav_ptr, out_hdr, now_tick);
        return true;
    }
    if (TerrainMap::ReadHeader(nav_ptr, out_hdr)) {
        cached_nav_ptr_   = nav_ptr;
        cached_nav_hdr_   = out_hdr;
        cached_nav_inv_w_ = (out_hdr.width > 0) ? (1.0 / static_cast<double>(out_hdr.width)) : 0.0;
        cached_nav_full_  = true;
        cached_nav_tick_  = now_tick;
        const uintptr_t d8_base = (rt_ == &live_rt_) ? live_rt_.GetBf1BotBase() : 0ULL;
        nav_sem_.BuildIfNeeded(out_hdr, d8_base);
        l3_.SetFrameNavHeaderCache(nav_ptr, out_hdr, now_tick);
        phase2_.SetFrameNavHeaderCache(nav_ptr, out_hdr, now_tick);
        return true;
    }
    return false;
}

void BrainCore::UpdatePhase1StanceAndBipod(int32_t bot_idx,
                                           BotMoveOut* mo,
                                           uint8_t visible,
                                           uint8_t door_or_vault_active,
                                           bool has_threat,
                                           const Vec3& threat_pos,
                                           bool tac_adv,
                                           bool is_armor,
                                           uint64_t now_tick,
                                           float cached_hp,
                                           bool ops_push) noexcept {
    if (rt_ == nullptr || mo == nullptr || bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return;
    }
    BotStanceState& st = stance_[bot_idx];
    const uint32_t p1 = shared_.phase1_flags;
    const bool crouch_on = (p1 & kPhase1FlagCoverCrouch) != 0U;
    const bool bipod_on  = (p1 & kPhase1FlagBipod) != 0U;

    uint64_t bipod_exit_cd = 240ULL; // 8.0s 冷却（行动攻方火力支援组在黄金压制带缩至 3.0s）
    auto force_stand_now = [&]() noexcept {
        if (st.mode != StanceMode::Stand) {
            if (st.mode == StanceMode::CoverCrouch) {
                st.crouch_cd_until = now_tick + 180ULL;      // 6.0s 冷却
            } else if (st.mode == StanceMode::CoverProne) {
                st.prone_cover_cd_until = now_tick + 210ULL; // 7.0s 冷却
            } else {
                st.bipod_cd_until = now_tick + bipod_exit_cd;
            }
            st.mode               = StanceMode::Stand;
            st.bipod_tried_crouch = 0U;
            st.bipod_activated    = 0U;
            st.blocked_ticks      = 0U;
        }
        combat_.SetBipodSupported(bot_idx, false);
        if (!is_armor) {
            const int32_t cur_pose = rt_->ReadBotPose(bot_idx);
            if (cur_pose == 1 || cur_pose == 2) {
                if (rt_->RequestBotPose(bot_idx, 0)) {
                    st.last_pose_req = now_tick;
                    combat_.InvalidateRayCache(bot_idx);
                }
            }
        }
    };

    if ((!crouch_on && !bipod_on) || door_or_vault_active != 0U || is_armor) {
        force_stand_now();
        return;
    }

    const BotSnapshot& self = l1_.GetCachedBot(bot_idx);
    if (!self.valid || !self.alive) {
        ResetBotStance(bot_idx);
        return;
    }

    // P1-1: 复用 OnBotMove 入口已读取的实时血量，消灭重复 ReadBotHealth
    const float hp = cached_hp;
    const bool recently_damaged = (st.last_damage_tick != 0ULL && now_tick >= st.last_damage_tick &&
                                   (now_tick - st.last_damage_tick) <= 90ULL); // 3.0s

    const auto& cst = combat_.GetState(bot_idx);
    const float threat_dist = has_threat ? std::hypot(threat_pos.x - self.pos.x, threat_pos.z - self.pos.z) : 999.0f;

    // 采样脚下 .nav 网格（P1-1: 复用每帧 NavMeshHeader 缓存，0 SEH）
    BotNav* bnav = rt_->GetBotNav(bot_idx, shared_.guard_skips);
    NavMeshHeader hdr{};
    const bool has_nav = (bnav != nullptr) && ResolveCachedNavHeader(bnav->navmesh_ptr, hdr, now_tick);
    const NavCellSample self_smp = has_nav ? TerrainMap::SampleAt(hdr, self.pos.x, self.pos.y, self.pos.z) : NavCellSample{};
    const uint8_t self_sem = (has_nav && hdr.nav_id != 0U && self_smp.valid && self_smp.node_id >= 0)
                                 ? nav_sem_.QueryNode(hdr.nav_id, self_smp.node_id)
                                 : 0U;
    const bool in_trench_dip = (self_sem & kSemTrenchDip) != 0U;
    const bool in_narrow = self_smp.valid && TerrainMap::IsNarrowCorridor(self_smp);
    const bool shield_facing = has_threat && TerrainMap::HasShieldFacingThreat(self_smp, self.pos, threat_pos);

    // 行动攻方支援兵架枪：仅保留占下旗后 <= 32m 护旗留守支援架枪 (ops_atk_hold_bipod)，
    // 取消未占旗外场 16~75m 主动趴地望远镜支援，让支援正常跟大部队推到点边打火力压制
    const bool ops_atk_sup =
        (shared_.ops_mode_active != 0U) &&
        (shared_.ops_attacker_team > 0) &&
        (self.team == shared_.ops_attacker_team) &&
        (self.bot_class == 2);
    float ops_d_goal = 9999.0f;
    Vec3 ops_goal_pos{};
    int32_t ops_ag_idx = -1;
    bool has_ops_owned_goal = false;
    if (ops_atk_sup) {
        const int32_t ag = l1_.GetOpsAssignedGoal(bot_idx);
        const uint64_t act_mask = l1_.GetOpsActiveGoalMask();
        if (ag >= 0 && ag < l1_.GetCachedGoalCount()) {
            const GoalInfo& agi = l1_.GetCachedGoal(ag);
            const bool is_active_goal = (act_mask == 0ULL) || ((act_mask & (1ULL << ag)) != 0ULL);
            if (agi.valid && is_active_goal) {
                ops_ag_idx   = ag;
                ops_d_goal   = std::hypot(agi.pos.x - self.pos.x, agi.pos.z - self.pos.z);
                ops_goal_pos = agi.pos;
                if (agi.owner == self.team) {
                    has_ops_owned_goal = true;
                }
            }
        }
    }
    const bool ops_atk_hold_bipod = ops_atk_sup && has_ops_owned_goal && (ops_d_goal <= 32.0f) && !in_narrow;
    const bool ops_fire_zone      = ops_atk_hold_bipod;
    if (ops_fire_zone) {
        bipod_exit_cd = 90ULL; // 3.0s 冷却
    }
    auto find_ops_flag_threat = [&](Vec3& out_pos, uintptr_t& out_sol, bool require_spotted) noexcept -> bool {
        if (!ops_fire_zone) {
            return false;
        }
        const int32_t bcnt = l1_.GetCachedBotCount();
        float best_sc = -1e9f;
        bool found = false;
        for (int32_t i = 0; i < bcnt && i < MAX_BOTS; ++i) {
            const BotSnapshot& e = l1_.GetCachedBot(i);
            if (!e.valid || !e.alive || e.team == self.team || (e.team != 1 && e.team != 2)) continue;
            const float d_self = std::hypot(e.pos.x - self.pos.x, e.pos.z - self.pos.z);
            if (d_self < 15.0f || d_self > 80.0f) continue;
            const float d_flag = std::hypot(e.pos.x - ops_goal_pos.x, e.pos.z - ops_goal_pos.z);
            const uintptr_t e_sol = rt_->ReadBotSoldierPtr(i);
            const bool spotted = (e_sol != 0ULL) && rt_->IsSoldierSpotted(e_sol);
            if (require_spotted) {
                if (!spotted || d_flag > 32.0f) continue;
            } else {
                if (!spotted && d_flag > 28.0f) continue;
            }
            const float sc = (spotted ? 20.0f : 0.0f) + ((d_flag <= 28.0f) ? 15.0f : 0.0f) - d_self * 0.2f;
            if (sc > best_sc) {
                best_sc = sc;
                out_pos = e.pos;
                out_sol = e_sol;
                found = true;
            }
        }
        return found;
    };

    // 观测原生脚架激活态 (红队 P0-5 带安全校验；ProneBipod 前 0.8s 展开过渡期同步上报 bipod_supported 防 70..115m 秒拆)
    const bool native_bipod = (bipod_on && cst.last_weapon_kind == WeaponKind::LMG)
                                  ? rt_->IsNativeBipodSupported(bot_idx, cst.last_weapon_ptr)
                                  : false;
    const bool prone_grace_bipod =
        (st.mode == StanceMode::ProneBipod) &&
        (now_tick >= st.mode_enter_tick) &&
        ((now_tick - st.mode_enter_tick) < 24ULL);
    combat_.SetBipodSupported(bot_idx, native_bipod || prone_grace_bipod);

    const bool pose_cd_ok = (now_tick >= st.last_pose_req + 45ULL); // >= 1.5s 迟滞锁

    // 问题 2 + 议题 3: 残血趴坑/掩体后躲枪线公共探测辅助
    // from_shield_cover=true 时已确认面朝真掩体：跳过 stand_clear 与前后 1m 坡度限制，仅验 +0.35m 趴姿射线被遮挡 (prone_clear==0)
    auto try_enter_cover_prone = [&](bool from_shield_cover = false, uint64_t min_cd_ticks = 45ULL) noexcept -> bool {
        const bool local_pose_cd_ok = (now_tick >= st.last_pose_req + min_cd_ticks);
        const uint32_t min_ray_budget = from_shield_cover ? 2U : 4U;
        if (!crouch_on || !has_threat || in_narrow || tac_adv ||
            threat_dist < 12.0f || hp <= 0.0f || hp > 50.0f ||
            !std::isfinite(self.pos.y) ||
            !local_pose_cd_ok || now_tick < st.prone_cover_cd_until ||
            now_tick < st.last_probe_tick + 12ULL ||
            rt_->GetBotRaycastBudget(bot_idx) < min_ray_budget || rt_->IsRaycastBudgetExhausted() != 0U) {
            return false;
        }
        const float dx = threat_pos.x - self.pos.x;
        const float dz = threat_pos.z - self.pos.z;
        const float d2 = std::sqrt(dx * dx + dz * dz);
        if (!std::isfinite(d2) || d2 < 12.0f) {
            return false;
        }
        if (from_shield_cover) {
            if (has_nav && (!self_smp.valid || !self_smp.walkable)) {
                return false;
            }
        } else {
            const float ux = dx / d2;
            const float uz = dz / d2;
            // 防卡墙/悬崖预检：沿威胁前后 1.0m 采样 .nav 坡度
            if (has_nav) {
                const NavCellSample fwd_smp = TerrainMap::SampleAt(hdr, self.pos.x + ux * 1.0f, self.pos.y, self.pos.z + uz * 1.0f);
                const NavCellSample bak_smp = TerrainMap::SampleAt(hdr, self.pos.x - ux * 1.0f, self.pos.y, self.pos.z - uz * 1.0f);
                if (!fwd_smp.valid || !fwd_smp.walkable || !bak_smp.valid || !bak_smp.walkable) {
                    return false;
                }
                const float df = fwd_smp.height - self.pos.y;
                const float db = std::fabs(bak_smp.height - self.pos.y);
                if (df < -0.35f || df > 0.75f || db > 0.40f) {
                    return false;
                }
            }
        }
        st.last_probe_tick = now_tick;
        const uintptr_t self_soldier = rt_->ReadBotSoldierPtr(bot_idx);
        const Vec3 enemy_eye{threat_pos.x, threat_pos.y + 1.45f, threat_pos.z};
        const Vec3 prone_pos{self.pos.x, self.pos.y + 0.35f, self.pos.z};
        if (!from_shield_cover) {
            const Vec3 stand_pos{self.pos.x, self.pos.y + 1.25f, self.pos.z};
            ++perf_.b_rays;
            const uint8_t stand_clear = rt_->BotRaycastClear(bot_idx, stand_pos, enemy_eye, self_soldier, cst.last_target_soldier);
            if (stand_clear == 0U || rt_->IsRaycastBudgetExhausted() != 0U) {
                return false;
            }
        }
        ++perf_.b_rays;
        const uint8_t prone_clear = rt_->BotRaycastClear(bot_idx, prone_pos, enemy_eye, self_soldier, cst.last_target_soldier);
        if (prone_clear != 0U) {
            return false;
        }
        if (rt_->RequestBotPose(bot_idx, 2)) {
            st.mode            = StanceMode::CoverProne;
            st.mode_enter_tick = now_tick;
            st.last_pose_req   = now_tick;
            st.enter_hp        = hp;
            st.blocked_ticks   = 0U;
            mo->forward        = 0.0f;
            mo->strafe         = 0.0f;
            mo->sprint         = 0U;
            combat_.InvalidateRayCache(bot_idx);
            ++shared_.cover_crouch_enters;
            return true;
        }
        return false;
    };

    // ---- 1. 维护已进入的姿态状态机（检查强退场条件） ----
    // v0.4 整顿: 解除对残血突击兵的一刀切蹲/趴剥夺（hp<50 且 >=10m 允许掩体蹲伏/趴坑回血，仅满血前推突击不半蹲）
    const bool assault_aggro_on = (shared_.phase2_flags & kPhase2FlagAssaultAggro) != 0U;
    const bool assault_low_hp_cover = (self.bot_class == 0) && (hp > 0.0f && hp < 50.0f) && (threat_dist >= 10.0f);
    const bool assault_no_crouch = assault_aggro_on && (self.bot_class == 0) && !assault_low_hp_cover &&
                                   (mo->forward > 0.30f || threat_dist < 18.0f ||
                                    targeting_.IsAssaultSmokePushing(bot_idx, now_tick));
    if (st.mode == StanceMode::CoverCrouch) {
        const uint64_t held = (now_tick >= st.mode_enter_tick) ? (now_tick - st.mode_enter_tick) : 0ULL;
        const bool blocked_now = (mo->fire != 0U && cst.shot_clear == 0U) ||
                                 (in_trench_dip && visible != 0U && cst.shot_clear == 0U);
        st.blocked_ticks = blocked_now ? static_cast<uint8_t>((st.blocked_ticks < 60U) ? (st.blocked_ticks + 1U) : 60U) : 0U;
        // 蹲姿下仍持续挨打掉血 >=15HP，或重残血 (<=38HP) 再掉血 >=8HP 时，尝试直接切趴躲进弹坑/矮掩体
        if (!assault_no_crouch) {
            if (hp <= 38.0f && (st.enter_hp - hp) >= 8.0f && threat_dist >= 15.0f &&
                !(self.bot_class == 0 && threat_dist < 18.0f) && !ops_push) {
                if (try_enter_cover_prone(shield_facing, 12ULL)) {
                    return;
                }
            }
            if ((st.enter_hp - hp >= 15.0f) && try_enter_cover_prone()) {
                return;
            }
        }
        const bool trench_keep_crouch =
            in_trench_dip && mo->sprint == 0U && !tac_adv &&
            ((mo->reload != 0U) || (visible != 0U && has_threat && threat_dist >= 13.0f && cst.shot_clear != 0U));
        const bool trench_close_exit = in_trench_dip && has_threat && (threat_dist < 12.0f);
        const bool trench_blocked_exit = in_trench_dip && (st.blocked_ticks >= 2U);
        const bool exit_crouch =
            (!crouch_on) ||
            (hp >= 78.0f && !trench_keep_crouch) ||
            (threat_dist < 8.0f) ||
            trench_close_exit ||
            (held >= 105ULL) ||            // 最长 3.5s
            (st.blocked_ticks >= 8U) ||    // 红队 P0-5: 切姿遮挡 >0.25s 立即站起
            trench_blocked_exit ||         // Wave 2B (专题 B): 战壕蹲射挡胸墙 2 帧内立即自动起立
            (assault_no_crouch && !(in_trench_dip && mo->reload != 0U)) ||
            tac_adv ||
            (ops_push && !(in_trench_dip && mo->reload != 0U)) ||
            in_narrow;
        if (exit_crouch) {
            force_stand_now();
            return;
        }
        return;
    }

    if (st.mode == StanceMode::CoverProne) {
        const uint64_t held = (now_tick >= st.mode_enter_tick) ? (now_tick - st.mode_enter_tick) : 0ULL;
        const uint64_t hurt_dt = (st.last_damage_tick != 0ULL && now_tick >= st.last_damage_tick)
                                     ? (now_tick - st.last_damage_tick) : 9999ULL;
        // Stage 2 (S2-2) + 议题 3 + 红队 P1-4 修正 CoverProne 护栏：
        // 1) 入趴稳定 (held>=6) 后再次受击且累计掉血 >=14HP，或累计掉血 >=35HP -> 直接确认被绕侧/架死立即起立脱困；
        // 2) hp<25 或 (held>=6 && hurt_dt<=6) 时按 (hurt_dt==0 || +6t) 严格节流做低射线复检，prone_clear!=0 立即起立；
        // 3) 若低射线仍被遮挡 (prone_clear==0) 且未达 14HP 再掉血阈值，继续安稳趴地回血直至回血或 135t (4.5s) 上限。
        const bool pose_rejected = (held >= 15ULL && rt_->ReadBotPose(bot_idx) != 2);
        const bool hit_after_settled =
            (held >= 6ULL) &&
            ((st.last_damage_tick >= st.mode_enter_tick + 6ULL) || (st.frame_hp_drop >= 1.0f));
        bool flanked_hurt = ((st.enter_hp - hp) >= 35.0f) ||
                            (hit_after_settled && (st.enter_hp - hp) >= 14.0f);
        const bool need_prone_probe =
            (!flanked_hurt) && has_threat &&
            ((hp < 25.0f) || (held >= 6ULL && hurt_dt <= 6ULL));
        if (need_prone_probe) {
            if (threat_dist < 10.0f) {
                flanked_hurt = true;
            } else if (hurt_dt == 0ULL || now_tick >= st.last_probe_tick + 6ULL) {
                if (rt_->IsRaycastBudgetExhausted() == 0U && rt_->GetBotRaycastBudget(bot_idx) >= 2U) {
                    st.last_probe_tick = now_tick;
                    const uintptr_t self_soldier = rt_->ReadBotSoldierPtr(bot_idx);
                    const Vec3 enemy_eye{threat_pos.x, threat_pos.y + 1.45f, threat_pos.z};
                    const Vec3 prone_pos{self.pos.x, self.pos.y + 0.35f, self.pos.z};
                    ++perf_.b_rays;
                    const uint8_t prone_clear = rt_->BotRaycastClear(
                        bot_idx, prone_pos, enemy_eye, self_soldier, cst.last_target_soldier);
                    if (prone_clear != 0U) {
                        flanked_hurt = true;
                    }
                }
            }
        }
        const bool safe_recover  = (hp >= 78.0f) ||
                                   (held >= 54ULL && mo->reload == 0U && hp >= 68.0f && visible == 0U && !recently_damaged);
        const bool exit_cover_prone =
            (!crouch_on) ||
            (has_threat && threat_dist < 10.0f) ||
            flanked_hurt ||
            pose_rejected ||
            (held >= 135ULL) ||
            (held >= 36ULL && safe_recover) ||
            assault_no_crouch ||
            tac_adv ||
            ops_push ||
            in_narrow;
        if (exit_cover_prone) {
            force_stand_now();
            return;
        }
        // 躲枪线持态锁死移动输入，彻底阻断原生 0x180119990 强制站起（且绝不因 shot_clear==0 强起）
        mo->forward = 0.0f;
        mo->strafe  = 0.0f;
        mo->sprint  = 0U;
        return;
    }

    if (st.mode == StanceMode::CoverBipod || st.mode == StanceMode::ProneBipod) {
        const uint64_t held = (now_tick >= st.mode_enter_tick) ? (now_tick - st.mode_enter_tick) : 0ULL;
        const bool blocked_now = (visible != 0U && cst.shot_clear == 0U);
        st.blocked_ticks = blocked_now ? static_cast<uint8_t>((st.blocked_ticks < 60U) ? (st.blocked_ticks + 1U) : 60U) : 0U;
        if (native_bipod && st.bipod_activated == 0U) {
            st.bipod_activated = 1U;
            if (st.mode == StanceMode::CoverBipod) ++shared_.bipod_cover_activates;
            else ++shared_.bipod_prone_activates;
        }

        if (st.mode == StanceMode::CoverBipod) {
            // Stage 2 (S2-2) + Patch B: 征服亚眠二楼窗台 CoverBipod 豁免预架枪 ads==0 强退，遮挡 8t 快速拆架
            const bool amiens_upper_hold =
                nav_sem_.IsAmiensCdActive() && l1_.GetTacticalState(bot_idx).tps_is_upper;
            const bool fatal_cover_hit = (hp < 25.0f);
            const bool exit_cover_bipod =
                (!bipod_on) ||
                (cst.last_weapon_kind != WeaponKind::LMG) ||
                (visible == 0U && held >= 90ULL) ||
                (threat_dist < 14.0f) ||
                (!ops_fire_zone && !amiens_upper_hold && mo->ads == 0U) ||
                (st.blocked_ticks >= (amiens_upper_hold ? 8U : 16U)) ||
                fatal_cover_hit ||
                in_narrow ||
                tac_adv;
            if (exit_cover_bipod) {
                rt_->SetBipodInput(bot_idx, 0U);
                force_stand_now();
                return;
            }
            // Hook B 紧接原生 0x1800F7DC0 之后，写入 byte 239 激活掩体脚架
            rt_->SetBipodInput(bot_idx, 1U);
            if (st.bipod_activated == 0U) {
                // 站姿 0.5s(15t) 未触发 → 试切半蹲 pose=1 再测 0.5s → 仍未触发则放弃
                if (held >= 15ULL && st.bipod_tried_crouch == 0U && now_tick >= st.last_pose_req + 45ULL) {
                    st.bipod_tried_crouch = 1U;
                    if (rt_->RequestBotPose(bot_idx, 1)) {
                        st.last_pose_req = now_tick;
                        combat_.InvalidateRayCache(bot_idx);
                    }
                } else if (held >= 45ULL) {
                    rt_->SetBipodInput(bot_idx, 0U);
                    force_stand_now();
                    return;
                }
            }
            return;
        }

        // ProneBipod 维护（Stage 2 S2-2: 强起血线严格收紧至 <25HP 或 <5m 手雷火海，绝不因普通受击掉血半途拆架！）
        float overwatch_yaw_dummy = self.yaw;
        BotNav* prone_nav = rt_->GetBotNav(bot_idx, shared_.guard_skips);
        bool overwatch_pre_prone =
            (visible == 0U && prone_nav != nullptr &&
             l1_.ShouldHoldTacticalOverwatch(bot_idx, self.pos, *prone_nav, now_tick, overwatch_yaw_dummy));
        if (!overwatch_pre_prone && visible == 0U && ops_fire_zone) {
            Vec3 tmp_pos{};
            uintptr_t tmp_sol = 0ULL;
            overwatch_pre_prone = find_ops_flag_threat(tmp_pos, tmp_sol, false);
        }
        const bool fatal_prone_hit = (hp < 25.0f);
        const bool tac_adv_exit    = tac_adv && (held >= 24ULL);
        const bool exit_prone_bipod =
            (!bipod_on) ||
            (cst.last_weapon_kind != WeaponKind::LMG) ||
            (visible == 0U && !overwatch_pre_prone && held >= 150ULL) ||
            (has_threat && threat_dist < 10.0f) ||
            (held >= 360ULL) ||
            (st.blocked_ticks >= 15U) ||
            fatal_prone_hit ||
            tac_adv_exit;
        if (exit_prone_bipod) {
            rt_->SetBipodInput(bot_idx, 0U);
            force_stand_now();
            return;
        }
        // 趴地架枪保持期锁死移动输入，彻底阻断 vu_combat 移动向量触发原生 0x180133e06 -> 0x180119990 强制起身
        mo->forward = 0.0f;
        mo->strafe  = 0.0f;
        mo->sprint  = 0U;
        rt_->SetBipodInput(bot_idx, 1U);
        return;
    }

    // ---- 2. Stand 状态下检查是否触发 P1-C（低血量受击找掩体 + 蹲伏 + 问题 2 残血趴坑躲枪线） ----
    if (crouch_on && !tac_adv && !ops_push && !assault_no_crouch && has_threat && !in_narrow &&
        now_tick >= st.crouch_cd_until) {
        const bool low_hp_hit = (hp > 0.0f && hp <= 55.0f && recently_damaged);
        const bool low_hp_reload = (hp > 0.0f && hp <= 70.0f && mo->reload != 0U);
        const float min_crouch_dist = (self.bot_class == 0) ? (assault_low_hp_cover ? 10.0f : (assault_aggro_on ? 18.0f : 12.0f)) : 8.0f;
        const bool assault_stationary_ok = !(assault_aggro_on && self.bot_class == 0) || assault_low_hp_cover || (mo->forward <= 0.15f);
        if ((low_hp_hit || low_hp_reload) && threat_dist >= min_crouch_dist && assault_stationary_ok) {
            if (shield_facing) {
                // 议题 3: 重残血且面朝真掩体（非贴脸非攻方冲圈）优先趴地避枪线，失败则无缝回落 CoverCrouch
                if (hp <= 38.0f && recently_damaged && threat_dist >= 15.0f &&
                    !(self.bot_class == 0 && threat_dist < 18.0f) && !ops_push) {
                    if (try_enter_cover_prone(true, 45ULL)) {
                        return;
                    }
                }
                // 已处于面向敌方的真掩体旁 → 直接蹲伏回血/换弹
                if (pose_cd_ok && rt_->RequestBotPose(bot_idx, 1)) {
                    st.mode            = StanceMode::CoverCrouch;
                    st.mode_enter_tick = now_tick;
                    st.last_pose_req   = now_tick;
                    st.enter_hp        = hp;
                    st.blocked_ticks   = 0U;
                    combat_.InvalidateRayCache(bot_idx);
                    ++shared_.cover_crouch_enters;
                    return;
                }
            } else {
                bool found_cover = false;
                if (has_nav && !l3_.IsCoverBounding(bot_idx)) {
                    // 重点：先找近墙掩体撤离（复用 L3Steering::BOUND_TO_COVER，站立全速切入掩体，绝不原地傻蹲！）
                    Vec3 cov{};
                    if (TerrainMap::FindNearbyCover(hdr, self.pos, threat_pos, 1.5f, 8.0f, cov)) {
                        l3_.TriggerCoverBound(bot_idx, cov, now_tick);
                        found_cover = true;
                    }
                }
                // 问题 2: 附近无垂直墙体掩体时，用双高度射线探测弹坑/矮掩体（站姿 +1.25m 暴露、趴姿 +0.35m 被挡）
                if (!found_cover && !l3_.IsCoverBounding(bot_idx) && !l3_.IsForcedCoverBounding(bot_idx)) {
                    if (try_enter_cover_prone()) {
                        return;
                    }
                }
            }
        }
    }

    // ---- 2b. Stage 4 Wave 2B (专题 B): 战壕内 (in_trench_dip) 非冲刺换弹/受创/>=13m 对射优先半蹲掩护（无需 near_wall） ----
    if (in_trench_dip && crouch_on && mo->sprint == 0U && !tac_adv && !in_narrow &&
        pose_cd_ok && now_tick >= st.crouch_cd_until) {
        const bool trench_close_forbid = has_threat && (threat_dist < 12.0f);
        const bool trench_reload_or_hurt = (mo->reload != 0U) || (hp > 0.0f && hp < 78.0f && recently_damaged);
        const bool trench_lmg_bipod_prio =
            bipod_on && (self.bot_class == 2) && (cst.last_weapon_kind == WeaponKind::LMG) &&
            (mo->reload == 0U) && (ops_fire_zone || mo->ads != 0U) &&
            (visible != 0U && has_threat && threat_dist >= 14.0f && threat_dist <= 92.0f) &&
            (now_tick >= st.bipod_cd_until) && (now_tick >= st.last_probe_tick + 12ULL);
        const bool trench_mid_duel = (visible != 0U && has_threat && threat_dist >= 13.0f &&
                                      cst.shot_clear != 0U && !assault_no_crouch && !ops_push &&
                                      !trench_lmg_bipod_prio);
        if (!trench_close_forbid && (trench_reload_or_hurt || trench_mid_duel)) {
            if (rt_->RequestBotPose(bot_idx, 1)) {
                st.mode            = StanceMode::CoverCrouch;
                st.mode_enter_tick = now_tick;
                st.last_pose_req   = now_tick;
                st.enter_hp        = hp;
                st.blocked_ticks   = 0U;
                combat_.InvalidateRayCache(bot_idx);
                ++shared_.cover_crouch_enters;
                return;
            }
        }
    }

    // ---- 3a. 问题 6: 支援兵开阔地远距被射请求原地趴地架枪反压制（优先于普通架枪探测，无需等待 ads==1） ----
    Vec3 open_prone_threat{};
    if (bipod_on && !tac_adv && !in_narrow && !in_trench_dip && pose_cd_ok &&
        self.bot_class == 2 && cst.last_weapon_kind == WeaponKind::LMG &&
        mo->reload == 0U && hp > (ops_fire_zone ? 30.0f : 35.0f) &&
        now_tick >= st.bipod_cd_until &&
        phase2_.HasOpenFieldProneRequest(bot_idx, now_tick, &open_prone_threat) &&
        rt_->GetBotRaycastBudget(bot_idx) >= 2U && rt_->IsRaycastBudgetExhausted() == 0U) {
        const float dx = open_prone_threat.x - self.pos.x;
        const float dz = open_prone_threat.z - self.pos.z;
        const float d2 = std::sqrt(dx * dx + dz * dz);
        if (std::isfinite(d2) && d2 >= 18.0f && d2 <= 92.0f) {
            const float ux = dx / d2;
            const float uz = dz / d2;
            bool flat_ok = true;
            if (has_nav) {
                const NavCellSample fwd_smp = TerrainMap::SampleAt(hdr, self.pos.x + ux * 1.0f, self.pos.y, self.pos.z + uz * 1.0f);
                const float max_open_slope = ops_fire_zone ? 0.45f : 0.25f;
                flat_ok = fwd_smp.valid && fwd_smp.walkable && (std::fabs(fwd_smp.height - self.pos.y) <= max_open_slope);
            }
            if (flat_ok) {
                const uintptr_t self_soldier = rt_->ReadBotSoldierPtr(bot_idx);
                const Vec3 prone_start{self.pos.x, self.pos.y + 0.35f, self.pos.z};
                const Vec3 prone_end{open_prone_threat.x, open_prone_threat.y + 1.05f, open_prone_threat.z};
                ++perf_.b_rays;
                if (rt_->BotRaycastClear(bot_idx, prone_start, prone_end, self_soldier, cst.last_target_soldier) != 0U) {
                    if (rt_->RequestBotPose(bot_idx, 2)) {
                        st.mode            = StanceMode::ProneBipod;
                        st.mode_enter_tick = now_tick;
                        st.last_pose_req   = now_tick;
                        st.enter_hp        = hp;
                        st.bipod_activated = 0U;
                        st.blocked_ticks   = 0U;
                        mo->forward        = 0.0f;
                        mo->strafe         = 0.0f;
                        mo->sprint         = 0U;
                        combat_.InvalidateRayCache(bot_idx);
                        combat_.SetBipodSupported(bot_idx, true);
                        rt_->SetBipodInput(bot_idx, 1U);
                        phase2_.ClearOpenFieldProneRequest(bot_idx);
                        return;
                    }
                } else {
                    phase2_.ClearOpenFieldProneRequest(bot_idx);
                }
            } else {
                phase2_.ClearOpenFieldProneRequest(bot_idx);
            }
        } else {
            phase2_.ClearOpenFieldProneRequest(bot_idx);
        }
    }

    // ---- 3. Stand 状态下检查是否触发 P1-D（支援兵 LMG 分场景架枪；行动攻方火力支援组解除 ads/低速/高射线门控） ----
    Vec3 eff_threat_pos = threat_pos;
    float eff_threat_dist = threat_dist;
    uintptr_t eff_target_sol = cst.last_target_soldier;
    bool eff_threat_ready = (visible != 0U && has_threat);
    if (!eff_threat_ready && ops_fire_zone) {
        Vec3 flag_tpos{};
        uintptr_t flag_tsol = 0ULL;
        if (find_ops_flag_threat(flag_tpos, flag_tsol, /*require_spotted=*/true)) {
            eff_threat_pos = flag_tpos;
            eff_threat_dist = std::hypot(flag_tpos.x - self.pos.x, flag_tpos.z - self.pos.z);
            eff_target_sol = flag_tsol;
            eff_threat_ready = true;
        }
    }
    const uint32_t min_bipod_rays = ops_fire_zone ? 2U : 4U;
    if (bipod_on && !tac_adv && eff_threat_ready && !in_narrow &&
        self.bot_class == 2 && cst.last_weapon_kind == WeaponKind::LMG &&
        (ops_fire_zone || mo->ads != 0U) && mo->reload == 0U && (ops_fire_zone || mo->sprint == 0U) &&
        (ops_fire_zone || cst.self_speed < 2.2f) &&
        (!ops_fire_zone || hp > 30.0f) &&
        now_tick >= st.bipod_cd_until &&
        now_tick >= st.last_probe_tick + 12ULL && // 0.4s 探测节流
        rt_->GetBotRaycastBudget(bot_idx) >= min_bipod_rays && rt_->IsRaycastBudgetExhausted() == 0U) {
        st.last_probe_tick = now_tick;
        const uintptr_t self_soldier = rt_->ReadBotSoldierPtr(bot_idx);
        const float dx = eff_threat_pos.x - self.pos.x;
        const float dz = eff_threat_pos.z - self.pos.z;
        const float d2_raw = std::sqrt(dx * dx + dz * dz);
        const float d2 = (d2_raw > 0.1f) ? d2_raw : 0.1f;
        const float ux = dx / d2;
        const float uz = dz / d2;

        // 分支 1（优先）：掩体/战壕射击踏跺前半蹲/站立真架枪 (14..92m + 贴掩体或战壕 + 严格物理三射线: +1.42m 上通 && +0.80m 下挡 && +1.22m 射界通畅)
        if (eff_threat_dist >= 14.0f && eff_threat_dist <= 92.0f && (self_smp.near_wall || in_trench_dip)) {
            const Vec3 hi_start{self.pos.x, self.pos.y + 1.42f, self.pos.z};
            const Vec3 hi_end{self.pos.x + ux * 2.0f, self.pos.y + 1.42f, self.pos.z + uz * 2.0f};
            const Vec3 lo_start{self.pos.x, self.pos.y + 0.80f, self.pos.z};
            const Vec3 lo_end{self.pos.x + ux * 1.8f, self.pos.y + 0.80f, self.pos.z + uz * 1.8f};
            const Vec3 cov_start{self.pos.x, self.pos.y + 1.22f, self.pos.z};
            const Vec3 cov_end{eff_threat_pos.x, eff_threat_pos.y + 1.15f, eff_threat_pos.z};
            ++perf_.b_rays;
            const uint8_t hi_clear = rt_->BotRaycastClear(bot_idx, hi_start, hi_end, self_soldier, 0ULL);
            uint8_t lo_clear = 1U;
            if (hi_clear != 0U && rt_->IsRaycastBudgetExhausted() == 0U) {
                ++perf_.b_rays;
                lo_clear = rt_->BotRaycastClear(bot_idx, lo_start, lo_end, self_soldier, 0ULL);
            }
            uint8_t cov_clear = 0U;
            if (hi_clear != 0U && lo_clear == 0U && rt_->IsRaycastBudgetExhausted() == 0U) {
                ++perf_.b_rays;
                cov_clear = rt_->BotRaycastClear(bot_idx, cov_start, cov_end, self_soldier, eff_target_sol);
            }
            if (hi_clear != 0U && lo_clear == 0U && cov_clear != 0U) {
                st.mode               = StanceMode::CoverBipod;
                st.mode_enter_tick    = now_tick;
                st.enter_hp           = hp;
                st.bipod_tried_crouch = 0U;
                st.bipod_activated    = 0U;
                st.blocked_ticks      = 0U;
                mo->forward           = 0.0f;
                mo->strafe            = 0.0f;
                mo->sprint            = 0U;
                rt_->SetBipodInput(bot_idx, 1U);
                return;
            }
        }

        // 分支 2 (HD §4.3 增强): 中远距压制卧倒架枪 (18..115m，MID_OVERWATCH/高点 16m+，热图放宽 <70U；行动攻方火力支援组放宽坡度 0.45m/热力 120/允许 CAP_CORE)
        const bool near_cover_or_vantage =
            self_smp.near_wall || l1_.GetTacticalState(bot_idx).want_high_vantage != 0U ||
            l1_.GetTacticalState(bot_idx).intent == TacticalIntent::MID_OVERWATCH;
        const float min_prone_dist = (near_cover_or_vantage || ops_fire_zone) ? 16.0f : 18.0f;
        const float min_prone_hp   = ops_fire_zone ? 30.0f : 45.0f;
        if (!in_trench_dip && pose_cd_ok && eff_threat_dist >= min_prone_dist && eff_threat_dist <= 92.0f && hp > min_prone_hp &&
            !l2_.IsInsideDeadzone2D(self.team, self.pos.x, self.pos.z, now_tick, shared_.deadzone_radius) && has_nav) {
            const bool intent_ok = ops_fire_zone || near_cover_or_vantage ||
                                   (l1_.GetTacticalState(bot_idx).intent != TacticalIntent::CAP_CORE) ||
                                   (cst.self_speed < 1.2f);
            // 坡度检查：目标方向前 1.0m 高差 <= 0.25m（行动攻方火力支援组放宽至 0.45m）
            const NavCellSample fwd_smp = TerrainMap::SampleAt(hdr, self.pos.x + ux * 1.0f, self.pos.y, self.pos.z + uz * 1.0f);
            const float max_slope = ops_fire_zone ? 0.45f : 0.25f;
            const bool flat_ground = fwd_smp.valid && fwd_smp.walkable && (std::fabs(fwd_smp.height - self.pos.y) <= max_slope);
            // 死亡热图检查：默认 <70U，行动攻方火力支援组放宽至 <120U
            bool hot_death_zone = false;
            if (self.team == 1 || self.team == 2) {
                const int32_t hx = static_cast<int32_t>(std::floor(self.pos.x / 8.0f)) + (PATH_BOOK_DIM / 2);
                const int32_t hz = static_cast<int32_t>(std::floor(self.pos.z / 8.0f)) + (PATH_BOOK_DIM / 2);
                if (hx >= 0 && hx < PATH_BOOK_DIM && hz >= 0 && hz < PATH_BOOK_DIM) {
                    const uint32_t max_heat = ops_fire_zone ? 120U : 70U;
                    hot_death_zone = (threat_heat_[self.team - 1][hz * PATH_BOOK_DIM + hx] >= max_heat);
                }
            }
            if (intent_ok && flat_ground && !hot_death_zone) {
                // 红队 P0-5：卧倒前必须打全段目标距离低高度 (+0.35m) 视线射线，防沙丘/矮墙/草坡挡枪口
                const Vec3 prone_start{self.pos.x, self.pos.y + 0.35f, self.pos.z};
                const Vec3 prone_end{eff_threat_pos.x, eff_threat_pos.y + 1.05f, eff_threat_pos.z};
                ++perf_.b_rays;
                if (rt_->BotRaycastClear(bot_idx, prone_start, prone_end, self_soldier, eff_target_sol) != 0U) {
                    if (rt_->RequestBotPose(bot_idx, 2)) {
                        st.mode            = StanceMode::ProneBipod;
                        st.mode_enter_tick = now_tick;
                        st.last_pose_req   = now_tick;
                        st.enter_hp        = hp;
                        st.bipod_activated = 0U;
                        st.blocked_ticks   = 0U;
                        mo->forward        = 0.0f;
                        mo->strafe         = 0.0f;
                        mo->sprint         = 0U;
                        combat_.InvalidateRayCache(bot_idx);
                        combat_.SetBipodSupported(bot_idx, true);
                        rt_->SetBipodInput(bot_idx, 1U);
                        return;
                    }
                }
            }
        }
    }

    // ---- 3b. HD §4.3: 支援兵 MID_OVERWATCH 驻守位 (visible==0) 提前预卧架线（仅保留已占旗留守支援 <=32m 主动预卧/掩体架枪） ----
    BotNav* ow_nav = has_nav ? rt_->GetBotNav(bot_idx, shared_.guard_skips) : nullptr;
    const bool ops_pre_prone_zone = ops_atk_hold_bipod;
    if (bipod_on && !tac_adv && visible == 0U && !in_narrow && pose_cd_ok &&
        self.bot_class == 2 && cst.last_weapon_kind == WeaponKind::LMG &&
        mo->reload == 0U && (ops_pre_prone_zone || mo->sprint == 0U) &&
        hp > (ops_pre_prone_zone ? 30.0f : 50.0f) && has_nav &&
        (ops_pre_prone_zone || ow_nav != nullptr) &&
        now_tick >= st.bipod_cd_until && now_tick >= st.last_probe_tick + 15ULL &&
        rt_->GetBotRaycastBudget(bot_idx) >= 2U && rt_->IsRaycastBudgetExhausted() == 0U) {
        float ow_yaw = self.yaw;
        bool hold_ow = (ow_nav != nullptr) &&
                       l1_.ShouldHoldTacticalOverwatch(bot_idx, self.pos, *ow_nav, now_tick, ow_yaw);
        if (!hold_ow && ops_pre_prone_zone) {
            Vec3 pre_tgt{};
            uintptr_t pre_sol = 0ULL;
            if (find_ops_flag_threat(pre_tgt, pre_sol, /*require_spotted=*/false)) {
                ow_yaw = std::atan2(-(pre_tgt.x - self.pos.x), pre_tgt.z - self.pos.z);
                hold_ow = true;
            } else if (ops_atk_hold_bipod) {
                // 留守已占旗警戒：优先面向 15~110m 内最近活体敌军，其次面向同扇区另一未占活跃旗方向严阵以待
                const int32_t bcnt = l1_.GetCachedBotCount();
                float best_ed = 110.0f;
                Vec3 best_epos{};
                bool found_enemy = false;
                for (int32_t i = 0; i < bcnt && i < MAX_BOTS; ++i) {
                    const BotSnapshot& e = l1_.GetCachedBot(i);
                    if (!e.valid || !e.alive || e.team == self.team || (e.team != 1 && e.team != 2)) continue;
                    const float de = std::hypot(e.pos.x - self.pos.x, e.pos.z - self.pos.z);
                    if (de >= 15.0f && de < best_ed) {
                        best_ed = de;
                        best_epos = e.pos;
                        found_enemy = true;
                    }
                }
                if (found_enemy) {
                    ow_yaw = std::atan2(-(best_epos.x - self.pos.x), best_epos.z - self.pos.z);
                    hold_ow = true;
                } else {
                    const uint64_t act_mask = l1_.GetOpsActiveGoalMask();
                    const int32_t gcnt = l1_.GetCachedGoalCount();
                    float best_gd = 9999.0f;
                    Vec3 best_gpos{};
                    bool found_other_flag = false;
                    for (int32_t g = 0; g < gcnt && g < MAX_GOALS; ++g) {
                        if (g == ops_ag_idx) continue;
                        if (act_mask != 0ULL && ((act_mask & (1ULL << g)) == 0ULL)) continue;
                        const GoalInfo& ogi = l1_.GetCachedGoal(g);
                        if (!ogi.valid || ogi.owner == self.team) continue;
                        const float dg = std::hypot(ogi.pos.x - self.pos.x, ogi.pos.z - self.pos.z);
                        if (dg >= 12.0f && dg < best_gd) {
                            best_gd = dg;
                            best_gpos = ogi.pos;
                            found_other_flag = true;
                        }
                    }
                    if (found_other_flag) {
                        ow_yaw = std::atan2(-(best_gpos.x - self.pos.x), best_gpos.z - self.pos.z);
                        hold_ow = true;
                    }
                }
            }
        }
        if (hold_ow) {
            st.last_probe_tick = now_tick;
            const float ux = -std::sin(ow_yaw);
            const float uz =  std::cos(ow_yaw);
            const uintptr_t self_soldier = rt_->ReadBotSoldierPtr(bot_idx);
            // 留守已占旗或征服亚眠二楼窗台贴近掩体时优先探测掩体脚架 (上通下挡)
            const bool amiens_window_bipod =
                nav_sem_.IsAmiensCdActive() && l1_.GetTacticalState(bot_idx).tps_is_upper;
            if ((ops_atk_hold_bipod || amiens_window_bipod) && self_smp.near_wall) {
                const Vec3 hi_start{self.pos.x, self.pos.y + 1.50f, self.pos.z};
                const Vec3 hi_end{self.pos.x + ux * 2.0f, self.pos.y + 1.50f, self.pos.z + uz * 2.0f};
                const Vec3 lo_start{self.pos.x, self.pos.y + 0.85f, self.pos.z};
                const Vec3 lo_end{self.pos.x + ux * 1.8f, self.pos.y + 0.85f, self.pos.z + uz * 1.8f};
                ++perf_.b_rays;
                const uint8_t hi_clear = rt_->BotRaycastClear(bot_idx, hi_start, hi_end, self_soldier, 0ULL);
                uint8_t lo_clear = 1U;
                if (hi_clear != 0U && rt_->IsRaycastBudgetExhausted() == 0U) {
                    ++perf_.b_rays;
                    lo_clear = rt_->BotRaycastClear(bot_idx, lo_start, lo_end, self_soldier, 0ULL);
                }
                if (hi_clear != 0U && lo_clear == 0U) {
                    st.mode               = StanceMode::CoverBipod;
                    st.mode_enter_tick    = now_tick;
                    st.enter_hp           = hp;
                    st.bipod_tried_crouch = 0U;
                    st.bipod_activated    = 0U;
                    st.blocked_ticks      = 0U;
                    mo->forward           = 0.0f;
                    mo->strafe            = 0.0f;
                    mo->sprint            = 0U;
                    rt_->SetBipodInput(bot_idx, 1U);
                    return;
                }
            }
            const NavCellSample fwd_smp = TerrainMap::SampleAt(hdr, self.pos.x + ux * 1.0f, self.pos.y, self.pos.z + uz * 1.0f);
            const float max_ow_slope = ops_pre_prone_zone ? 0.45f : 0.25f;
            const bool flat_ground = fwd_smp.valid && fwd_smp.walkable && (std::fabs(fwd_smp.height - self.pos.y) <= max_ow_slope);
            if (flat_ground && rt_->IsRaycastBudgetExhausted() == 0U) {
                const Vec3 prone_s{self.pos.x, self.pos.y + 0.35f, self.pos.z};
                const Vec3 prone_e{self.pos.x + ux * 15.0f, self.pos.y + 0.85f, self.pos.z + uz * 15.0f};
                ++perf_.b_rays;
                if (rt_->BotRaycastClear(bot_idx, prone_s, prone_e, self_soldier, 0ULL) != 0U) {
                    if (rt_->RequestBotPose(bot_idx, 2)) {
                        st.mode            = StanceMode::ProneBipod;
                        st.mode_enter_tick = now_tick;
                        st.last_pose_req   = now_tick;
                        st.enter_hp        = hp;
                        st.bipod_activated = 0U;
                        st.blocked_ticks   = 0U;
                        mo->forward        = 0.0f;
                        mo->strafe         = 0.0f;
                        mo->sprint         = 0U;
                        combat_.InvalidateRayCache(bot_idx);
                        combat_.SetBipodSupported(bot_idx, true);
                        rt_->SetBipodInput(bot_idx, 1U);
                        return;
                    }
                }
            }
        }
    }

    // ---- 4. 全局强制站起守卫 (红队 P0-4): Stand 态下若残留 pose 1/2 立即站起 ----
    force_stand_now();
}

int32_t BrainCore::OnGoalSelect(int32_t bot_idx, void* bot_nav_ptr) noexcept {
    if (!IsValidUserPtr(bot_nav_ptr)) {
        ++shared_.guard_skips;
        return -1;
    }
    auto* nav = reinterpret_cast<BotNav*>(bot_nav_ptr);
    if (shared_.enable == 0U || rt_ == nullptr || bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return nav->goal;
    }
    // GM 第0章 交火期禁换标硬护栏：交火或 0.5s 宽限期内保留现有合法目标，绝不触发清路换标
    if (combat_.IsInActiveCombat(bot_idx, rt_->GetNowTick()) && nav->goal >= 0) {
        return nav->goal;
    }
    return l1_.OnGoalSelect(bot_idx, nav, *rt_, shared_, l2_, telemetry_);
}

int32_t BrainCore::OnCombat(CombatContext* ctx) noexcept {
    if (rt_ == nullptr) {
        ++shared_.combat_calls;
        return 0;
    }
    if (ctx == nullptr || ctx->bot_idx < 0 || ctx->bot_idx >= MAX_BOTS) {
        return 0; // 128..254 透传原生射击，零越界
    }
    if (ctx != nullptr && ctx->visible != 0U) {
        const BotSnapshot& bsnap = l1_.GetCachedBot(ctx->bot_idx);
        const Vec3 qpos = (bsnap.valid && bsnap.alive)
                              ? bsnap.pos
                              : Vec3{ctx->bot_eye_pos.x, ctx->bot_eye_pos.y - 1.5f, ctx->bot_eye_pos.z};
        uint64_t dummy_skips = 0ULL;
        const BotNav* cnav = rt_->GetBotNav(ctx->bot_idx, dummy_skips);
        const void* pref_nav = (cnav != nullptr) ? cnav->navmesh_ptr : nullptr;
        const uint8_t sem = nav_sem_.QueryBestAt(pref_nav, qpos.x, qpos.y, qpos.z);
        combat_.SetOpenExposed(ctx->bot_idx, (sem & kSemOpenExposed) != 0U);
    }
    const bool urgent_cap_push = (ctx != nullptr) && l1_.IsUrgentCapPusher(ctx->bot_idx);
    const bool ops_push = (ctx != nullptr && ctx->bot_idx >= 0 && ctx->bot_idx < MAX_BOTS) &&
                          (ops_push_into_zone_[ctx->bot_idx] != 0U);
    const bool ops_sprint = (ctx != nullptr && ctx->bot_idx >= 0 && ctx->bot_idx < MAX_BOTS) &&
                            (ops_sprint_approach_[ctx->bot_idx] != 0U);
    const bool ops_smoke  = (ctx != nullptr && ctx->bot_idx >= 0 && ctx->bot_idx < MAX_BOTS) &&
                            (ops_smoke_push_[ctx->bot_idx] != 0U);
    const bool hot_death_dir = (ctx != nullptr) &&
                               (QueryDeathThreatHeat(ctx->team, ctx->target_real_pos) >= 80U);
    return combat_.OnCombat(ctx, *rt_, shared_, &targeting_, urgent_cap_push, hot_death_dir, ops_push, ops_sprint, ops_smoke);
}

void BrainCore::OnNativeDamage(int32_t shooter_idx,
                               int32_t victim_idx,
                               uintptr_t victim_soldier,
                               float damage) noexcept {
    if (shared_.enable == 0U) {
        return;
    }
    const uint64_t tick = cached_now_tick_;
    if (victim_idx >= 0 && victim_idx < MAX_BOTS && damage >= 5.0f) {
        stance_[victim_idx].last_damage_tick = tick;
    }
    if ((shared_.targeting_flags & kTargetingFlagAggro) == 0U) {
        return;
    }
    targeting_.PushDamageLockFree(shooter_idx, victim_idx, victim_soldier, damage, tick);
}

void BrainCore::OnRefineTarget(int32_t bot_idx,
                               uintptr_t combat_state_ptr,
                               const Vec3* my_pos,
                               int32_t my_team) noexcept {
    if (rt_ != &live_rt_ || shared_.enable == 0U || !IsValidUserPtr(my_pos) || bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return;
    }
    const uint64_t now_tick = live_rt_.GetNowTick();
    // HD §5.2: 零额外内存扫描，直接从 L1 缓存提取距 Bot <=32m 的最近活跃/争议/己方旗点
    ActiveFlagContext active_flag{};
    const int32_t gcnt = l1_.GetCachedGoalCount();
    const int32_t assigned_g = l1_.GetAssignedGoal(bot_idx);
    float best_gd = 32.001f;
    for (int32_t g = 0; g < gcnt; ++g) {
        const GoalInfo& gi = l1_.GetCachedGoal(g);
        if (!gi.valid) continue;
        const float gd = std::hypot(my_pos->x - gi.pos.x, my_pos->z - gi.pos.z);
        if (gd <= 32.0f && gd < best_gd) {
            const bool contested_or_friendly =
                (gi.owner == my_team) || (gi.progress < 95.0f) || (gi.id == assigned_g);
            if (contested_or_friendly) {
                best_gd                           = gd;
                active_flag.valid                 = true;
                active_flag.pos                   = gi.pos;
                active_flag.contested_or_friendly = true;
            }
        }
    }
    targeting_.RefineTargetLive(
        live_rt_, &shared_, bot_idx, combat_state_ptr, *my_pos, my_team, now_tick,
        active_flag.valid ? &active_flag : nullptr);
    // M1C: 零新增 Hook，直接复用 Hook L 执行原生自动 Q 人（7 项只读签名校验 + SEH 护栏）
    auto_spot_.OnInfantryTarget(live_rt_.GetBf1BotBase(), bot_idx, combat_state_ptr, *my_pos, my_team, now_tick);
}

float BrainCore::ClampHeuristicWeightPure(float w, bool enable_boost) noexcept {
    if (!enable_boost || !std::isfinite(w)) {
        return w;
    }
    // 严格只匹配原生道路图 (0.60f) 与多目标盒 (1.00f)，绝不碰原生 1.50f 或 0/非法值
    if (w >= 0.50f && w <= 1.05f) {
        return 1.15f;
    }
    return w;
}

float BrainCore::ClampHeuristicWeightForRolePure(float w, bool is_flanker, bool enable_boost) noexcept {
    if (!enable_boost || !std::isfinite(w)) {
        return w;
    }
    // Phase A1: 角色/分翼差异化 Weighted A*
    // - 侧翼/绕后/侦察/中继走廊组：仅温和托底至 1.05f，保留绕路与热图/拥挤敏感度；
    // - 主攻中路/常规推进组：[0.50, 1.20] 托底至 1.25f，加速直线推进、显著减少 A* 展开节点；
    // - 原生 1.50f / 0 / 负数 / NaN / bit29==1 一律原样透传不修改。
    if (is_flanker) {
        if (w >= 0.50f && w <= 1.05f) {
            return 1.05f;
        }
        return w;
    }
    if (w >= 0.50f && w <= 1.20f) {
        return 1.25f;
    }
    return w;
}

double BrainCore::AdjustPathBudgetPure(double orig_budget,
                                       uint64_t bot_ts,
                                       uint64_t cur_tick,
                                       uint32_t cur_gen,
                                       bool* out_reduced,
                                       double frame_pool_ms) noexcept {
    if (out_reduced != nullptr) *out_reduced = false;
    if (shared_.enable == 0U || !std::isfinite(orig_budget) || orig_budget <= 0.0) {
        return orig_budget;
    }
    const bool ts_valid = (cur_tick >= bot_ts);
    uint32_t load = 0U;
    bool allow_reduce = false;

    if (path_budget_.last_tick == cur_tick && path_budget_.last_gen == cur_gen) {
        path_budget_.calls_this_tick += 1U;
        load = (path_budget_.calls_this_tick >= path_budget_.prev_tick_calls)
             ? path_budget_.calls_this_tick
             : path_budget_.prev_tick_calls;
        allow_reduce = (load > 3U) && ts_valid;
    } else if (path_budget_.last_tick < cur_tick &&
               path_budget_.last_gen == cur_gen &&
               (cur_tick - path_budget_.last_tick) == 1ULL) {
        const uint32_t prev = path_budget_.calls_this_tick;
        path_budget_.last_tick             = cur_tick;
        path_budget_.last_gen              = cur_gen;
        path_budget_.prev_tick_calls       = prev;
        path_budget_.calls_this_tick       = 1U;
        path_budget_.budget_used_this_tick = 0.0;
        load = (prev != 0U) ? prev : 1U;
        allow_reduce = (prev > 3U) && ts_valid;
    } else {
        path_budget_.last_tick             = cur_tick;
        path_budget_.last_gen              = cur_gen;
        path_budget_.prev_tick_calls       = 0U;
        path_budget_.calls_this_tick       = 1U;
        path_budget_.budget_used_this_tick = orig_budget;
        ++path_budget_.full_cnt;
        ++path_budget_.win_full_cnt;
        return orig_budget;
    }

    const bool is_starving = ts_valid && ((cur_tick - bot_ts) > 0x95ULL);
    double granted = orig_budget;
    bool reduced = false;

    // 1. 原有并发削减曲线：突发并发 load >= 4 且 Bot 距上次寻路 <= 149 ticks (~5s) 时按 2.4 / load 削减
    if (allow_reduce && !is_starving) {
        double scaled = 2.4 / static_cast<double>(load);
        if (scaled < 0.25) scaled = 0.25;
        if (scaled < granted) {
            granted = scaled;
            reduced = true;
        }
    }

    // 2. Top 2: 保守单帧全局总毫秒池（frame_pool_ms > 0 时启用，实机 1.20ms）：
    //    - 低并发（单帧前 1-2 次且 load <= 3）保持全量 orig_budget（零影响常态）；
    //    - 突发高并发时受 frame_pool_ms 平滑约束，普通 Bot 保底 >= 0.20ms、长时未寻路 (>149t) 保底 >= 0.40ms
    if (frame_pool_ms > 0.0 && !(path_budget_.calls_this_tick <= 2U && load <= 3U)) {
        const double floor_raw = is_starving ? 0.40 : 0.20;
        const double floor_ms  = (orig_budget < floor_raw) ? orig_budget : floor_raw;
        const double remain    = frame_pool_ms - path_budget_.budget_used_this_tick;
        const double pool_cap  = (remain > floor_ms) ? remain : floor_ms;
        if (pool_cap < granted) {
            granted = pool_cap;
            reduced = true;
        }
    }

    path_budget_.budget_used_this_tick += granted;
    if (reduced) {
        ++path_budget_.reduced_cnt;
        ++path_budget_.win_reduced_cnt;
        if (out_reduced != nullptr) *out_reduced = true;
    } else {
        ++path_budget_.full_cnt;
        ++path_budget_.win_full_cnt;
    }
    return granted;
}

double BrainCore::OnPathBudget(double orig_budget, uint64_t bot_ts, uintptr_t bf1bot_base) noexcept {
    if (shared_.enable == 0U || !IsValidUserPtr(bf1bot_base)) {
        return orig_budget;
    }
    uint64_t cur_tick = 0ULL;
    uint32_t cur_gen  = 0U;
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    cur_tick = *reinterpret_cast<const volatile uint64_t*>(bf1bot_base + Abi().rva_global_tick);
    cur_gen  = *reinterpret_cast<const volatile uint32_t*>(bf1bot_base + Abi().rva_tick_generation);
#else
    cur_tick = cached_now_tick_;
    cur_gen  = 1U;
#endif
    constexpr double kFramePathBudgetPoolMs = 1.20;
    return AdjustPathBudgetPure(orig_budget, bot_ts, cur_tick, cur_gen, nullptr, kFramePathBudgetPoolMs);
}

void BrainCore::RefreshEdgeCostCache() noexcept {
    if (rt_ == nullptr) {
        active_path_slot_cnt_ = 0;
        return;
    }
    cached_now_tick_ = rt_->GetNowTick();

    // 1. 每 1.0s (30 ticks) 衰减一次未来路径预订图 (x0.75，约 4~5s 自然消退，防止主路长期空城)
    if (last_book_decay_tick_ == 0ULL || cached_now_tick_ < last_book_decay_tick_ ||
        (cached_now_tick_ - last_book_decay_tick_) >= 30ULL) {
        for (int32_t t = 0; t < 2; ++t) {
            for (int32_t k = 0; k < PATH_BOOK_SIZE; ++k) {
                const uint8_t v = path_book_[t][k];
                if (v != 0U) {
                    path_book_[t][k] = static_cast<uint8_t>((static_cast<uint32_t>(v) * 3U) >> 2);
                }
            }
        }
        last_book_decay_tick_ = cached_now_tick_;
    }

    // 1b. M3 P3: 每 1.0s (30 ticks) 慢衰减死亡火力热图 (x0.92，半衰期 ~8.5s，完整保留 ~25s 血腥记忆)
    if (last_heat_decay_tick_ == 0ULL || cached_now_tick_ < last_heat_decay_tick_ ||
        (cached_now_tick_ - last_heat_decay_tick_) >= 30ULL) {
        for (int32_t t = 0; t < 2; ++t) {
            for (int32_t k = 0; k < PATH_BOOK_SIZE; ++k) {
                const uint8_t v = threat_heat_[t][k];
                if (v != 0U) {
                    threat_heat_[t][k] = static_cast<uint8_t>((static_cast<uint32_t>(v) * 235U) >> 8);
                }
            }
        }
        last_heat_decay_tick_ = cached_now_tick_;
    }

    // HC P1-1 修复: 仅每帧清空 crowd_hash_，绝不清空 15 秒 recent_spawns_ 复活均衡环形缓冲！
    for (int32_t t = 0; t < 2; ++t) {
        for (int32_t h = 0; h < CROWD_HASH_SIZE; ++h) {
            crowd_hash_[t][h] = 0U;
        }
    }
    int32_t slot_cnt = 0;
    const int32_t bot_cnt = l1_.GetCachedBotCount();
    uint64_t dummy_skips = 0;

    auto book_index = [](float wx, float wz) noexcept -> int32_t {
        const int32_t bx = (static_cast<int32_t>(std::floor(wx * 0.125f)) + 64) & (PATH_BOOK_DIM - 1);
        const int32_t bz = (static_cast<int32_t>(std::floor(wz * 0.125f)) + 64) & (PATH_BOOK_DIM - 1);
        return bz * PATH_BOOK_DIM + bx;
    };

    for (int32_t i = 0; i < bot_cnt; ++i) {
        const BotSnapshot& snap = l1_.GetCachedBot(i);
        if (!snap.valid || !snap.alive) {
            bot_path_sig_[i] = 0U;
            continue;
        }
        const int32_t tslot = (snap.team == 1) ? 0 : ((snap.team == 2) ? 1 : -1);
        if (tslot >= 0) {
            // 4m 网格哈希统计友军走廊瞬时密度
            const int32_t gx = static_cast<int32_t>(std::floor(snap.pos.x * 0.25f));
            const int32_t gz = static_cast<int32_t>(std::floor(snap.pos.z * 0.25f));
            const uint32_t hv = (static_cast<uint32_t>(gx * 73856093) ^ static_cast<uint32_t>(gz * 19349663)) &
                                static_cast<uint32_t>(CROWD_HASH_SIZE - 1);
            if (crowd_hash_[tslot][hv] < 250U) {
                ++crowd_hash_[tslot][hv];
            }
        }
        const BotNav* nav = rt_->GetBotNav(i, dummy_skips);
        if (nav == nullptr) {
            continue;
        }
        // 2. M1 未来路径预订：刚拿到新 A* 路径时，把未来 12m..64m 航点按 8m 格盖章占座
        if (tslot >= 0 && nav->search_started == 0 && nav->point_count > 1 &&
            nav->point_count <= MAX_WAYPOINTS && nav->cur_wp_idx >= 0 && nav->cur_wp_idx < nav->point_count) {
            const Vec3& last_wp = nav->waypoints[nav->point_count - 1];
            const uint32_t sig = (static_cast<uint32_t>(nav->point_count) * 1315423911U) ^
                                 (static_cast<uint32_t>(static_cast<int32_t>(last_wp.x)) * 2654435761U) ^
                                 (static_cast<uint32_t>(static_cast<int32_t>(last_wp.z)) * 2246822519U);
            if (sig != 0U && sig != bot_path_sig_[i]) {
                bot_path_sig_[i] = sig;
                float accum_d = 0.0f;
                Vec3 prev = snap.pos;
                int32_t last_cell = -1;
                for (int32_t w = nav->cur_wp_idx; w < nav->point_count && accum_d <= 64.0f; ++w) {
                    const Vec3& wp = nav->waypoints[w];
                    const float dx = wp.x - prev.x;
                    const float dz = wp.z - prev.z;
                    accum_d += std::sqrt(dx * dx + dz * dz);
                    prev = wp;
                    if (accum_d >= 12.0f) {
                        const int32_t bidx = book_index(wp.x, wp.z);
                        if (bidx != last_cell) {
                            last_cell = bidx;
                            uint32_t cur = path_book_[tslot][bidx];
                            cur += 24U;
                            path_book_[tslot][bidx] = static_cast<uint8_t>((cur > 120U) ? 120U : cur);
                        }
                    }
                }
            }
        }
        // 缓存所有已分配 path_state 的 Bot（不再限制 search_started!=0，彻底修复同步 A* 地图如要塞 nodes<500k 跳过 Hook D 的致命 Bug！）
        if (slot_cnt < MAX_ACTIVE_PATH_SLOTS && IsValidUserPtr(nav->path_state)) {
            const BotTacticalState& ts = l1_.GetTacticalState(i);
            const uint8_t hi = ts.want_high_vantage ? 1U : 0U;
            const int32_t bot_rk = rt_->ReadBotRank(i);
            const bool high_rank_flanker =
                (bot_rk >= 100) &&
                (snap.bot_class == 0 || snap.bot_class == 1 || snap.bot_class == 2) &&
                (ts.intent == TacticalIntent::FLANK_ENTRY || ts.squad_flank_lane != 2U);
            const bool flank_role =
                (snap.bot_class == 3) ||
                (ts.intent == TacticalIntent::FLANK_ENTRY) ||
                (ts.intent == TacticalIntent::LONG_VANTAGE) ||
                l1_.IsBotBackcapSquad(i) ||
                high_rank_flanker;
            const uint8_t is_flanker = flank_role ? 1U : 0U;
            const uint8_t flank_lane = ts.squad_flank_lane;
            active_path_slots_[slot_cnt++] = ActivePathSlot{
                nav->path_state, i, snap.team, snap.bot_class, hi, is_flanker, flank_lane
            };
        }
    }
    active_path_slot_cnt_ = slot_cnt;
    last_edge_ps_ptr_     = nullptr;
    // M1B + S5-1: 构建 256 槽开放寻址哈希表（512B 驻留 L1），让 OnEdgeCost 反查 bot_idx 从 O(128) 降至 O(1)
    for (int32_t h = 0; h < PATH_SLOT_HASH_SIZE; ++h) {
        path_slot_hash_[h] = -1;
    }
    for (int32_t s = 0; s < slot_cnt; ++s) {
        const uintptr_t pv = reinterpret_cast<uintptr_t>(active_path_slots_[s].path_state);
        uint32_t idx = static_cast<uint32_t>((pv >> 4) ^ (pv >> 11)) & static_cast<uint32_t>(PATH_SLOT_HASH_SIZE - 1);
        for (int32_t probe = 0; probe < PATH_SLOT_HASH_SIZE; ++probe) {
            if (path_slot_hash_[idx] < 0) {
                path_slot_hash_[idx] = static_cast<int16_t>(s);
                break;
            }
            idx = (idx + 1U) & static_cast<uint32_t>(PATH_SLOT_HASH_SIZE - 1);
        }
    }
    // Wave 2C (bit10) + S1-1: 仅主线程每帧 1 次读取纯只读 DOT 快照，写入双缓冲后台槽再 release 发布给 OnEdgeCost
    const uint32_t next_slot = 1U - (dot_snap_active_.load(std::memory_order_relaxed) & 1U);
    if ((shared_.phase2_flags & kPhase2FlagHazardEvade) != 0U) {
        const int32_t cnt = rt_->ReadDotHazards(dot_snap_buf_[next_slot], static_cast<int32_t>(MAX_DOT_ENTRIES));
        const int32_t safe_cnt = (cnt > 0) ? cnt : 0;
        // 主线程每帧 1 次为每个 DOT 预计算敌我无害掩码，确保 OnEdgeCost 寻路线程纯只读零竞争且不躲队友无害火/毒气
        for (int32_t di = 0; di < safe_cnt; ++di) {
            DotHazard& dh = dot_snap_buf_[next_slot][di];
            const bool is_gas = (dh.suppression == 2U);
            uint8_t mask = 0U;
            if (targeting_.IsDotFriendlyHarmless(1, -1, dh.pos, is_gas, dh.infinite, cached_now_tick_)) {
                mask |= 1U;
            }
            if (targeting_.IsDotFriendlyHarmless(2, -1, dh.pos, is_gas, dh.infinite, cached_now_tick_)) {
                mask |= 2U;
            }
            dh.harmless_team_mask = mask;
        }
        dot_snap_cnt_[next_slot] = safe_cnt;
        dot_snap_active_.store(next_slot, std::memory_order_release);
        cached_dot_cnt_  = safe_cnt;
        dot_cache_tick_  = cached_now_tick_;
        dot_cache_valid_ = true;
        phase2_.SyncSharedDotCache(dot_snap_buf_[next_slot], cached_dot_cnt_, cached_now_tick_);
        // S1-1 毒气防毒面具同步：仅检测身处敌方/自投有害毒气云内的 Bot，友军无害毒气绝不误戴面具禁 ADS！
        const int32_t cached_n = l1_.GetCachedBotCount();
        for (int32_t b = 0; b < cached_n && b < MAX_BOTS; ++b) {
            const BotSnapshot& bs = l1_.GetCachedBot(b);
            bool in_gas = false;
            if (bs.valid && bs.alive) {
                for (int32_t di = 0; di < cached_dot_cnt_; ++di) {
                    const DotHazard& dh = dot_snap_buf_[next_slot][di];
                    if (dh.suppression != 2U) continue;
                    if (std::fabs(bs.pos.y - dh.pos.y) > 3.5f) continue;
                    const float gr = (dh.radius > 1.0f ? dh.radius : 4.0f) + 1.5f;
                    const float dx = bs.pos.x - dh.pos.x;
                    const float dz = bs.pos.z - dh.pos.z;
                    if ((dx * dx + dz * dz) <= (gr * gr)) {
                        if (targeting_.IsDotFriendlyHarmless(bs.team, b, dh.pos, true, dh.infinite, cached_now_tick_)) {
                            continue;
                        }
                        in_gas = true;
                        break;
                    }
                }
            }
            if (in_gas) {
                gas_mask_grace_until_[b] = cached_now_tick_ + 75ULL; // 离开毒气后 2.5s 摘面具宽限
            }
            combat_.SetGasMaskActive(b, in_gas || (cached_now_tick_ < gas_mask_grace_until_[b]));
        }
    } else {
        dot_snap_cnt_[next_slot] = 0;
        dot_snap_active_.store(next_slot, std::memory_order_release);
        cached_dot_cnt_  = 0;
        dot_cache_valid_ = false;
    }
}

float BrainCore::OnEdgeCost(const void* navmesh_ptr,
                            const void* path_state_ptr,
                            int32_t neighbor_node_idx,
                            float step_len,
                            int32_t parent_node_idx) noexcept {
    if (shared_.enable == 0U || (shared_.phase2_flags & (1U << 31)) != 0U ||
        !IsValidUserPtr(navmesh_ptr) || !IsValidUserPtr(path_state_ptr)) {
        return 0.0f;
    }
    if (neighbor_node_idx < 0 || !std::isfinite(step_len) || step_len <= 0.0f || step_len > 100.0f) {
        return 0.0f;
    }

    // Stage 3 多线程性能根治: 6 槽异步 A* 并发调 OnEdgeCost 时改用 thread_local 独立缓存 + NavSemanticMap 免 SEH 直读，
    // 彻底消除多线程共享写 cached_nav_ptr_ / last_edge_ps_ptr_ 引发的跨核缓存行乒乓与重复 SEH 开销！
    struct ThreadEdgeCache {
        const BrainCore* owner            = nullptr;
        uint64_t         tick             = 0ULL;
        const void*      nav_ptr          = nullptr;
        NavMeshHeader    nav_hdr{};
        double           nav_inv_w        = 0.0;
        const uint8_t*   sem_data         = nullptr;
        const uint8_t*   amiens_aux_data  = nullptr;
        size_t           sem_size         = 0U;
        bool             amiens_cd_active = false;
        bool             nav_full         = false;
        const void*      ps_ptr           = nullptr;
        int32_t          bot_idx          = -1;
        int32_t          team             = 0;
        int32_t          bot_class        = 0;
        uint8_t          hi               = 0U;
        uint8_t          flanker          = 0U;
        uint8_t          flank_lane       = 0U;
    };
    thread_local ThreadEdgeCache tls_edge{};
    const uint64_t cur_tick = cached_now_tick_;
    if (tls_edge.owner != this || tls_edge.tick != cur_tick) {
        tls_edge.owner            = this;
        tls_edge.tick             = cur_tick;
        tls_edge.nav_ptr          = nullptr;
        tls_edge.sem_data         = nullptr;
        tls_edge.amiens_aux_data  = nullptr;
        tls_edge.sem_size         = 0U;
        tls_edge.amiens_cd_active = nav_sem_.IsAmiensCdActive() &&
                                    ((shared_.phase2_flags & kPhase2FlagDisableAmiensUpper) == 0U);
        tls_edge.nav_full         = false;
        tls_edge.ps_ptr           = nullptr;
    }

    NavMeshHeader fallback_hdr{};
    const NavMeshHeader* hdr_ptr = nullptr;
    const uint8_t* edge_sem_data = nullptr;
    const uint8_t* edge_amiens_aux = nullptr;
    size_t edge_sem_size = 0U;
    bool full_nav = false;
    double inv_w = 0.0;
    if (tls_edge.nav_full && navmesh_ptr == tls_edge.nav_ptr) {
        hdr_ptr         = &tls_edge.nav_hdr;
        inv_w           = tls_edge.nav_inv_w;
        edge_sem_data   = tls_edge.sem_data;
        edge_amiens_aux = tls_edge.amiens_cd_active ? tls_edge.amiens_aux_data : nullptr;
        edge_sem_size   = tls_edge.sem_size;
        full_nav        = true;
    } else {
        const uint8_t* s_ptr  = nullptr;
        const uint8_t* am_ptr = nullptr;
        size_t s_sz = 0U;
        full_nav = nav_sem_.GetHeaderByRawPtr(navmesh_ptr, fallback_hdr, &s_ptr, &s_sz, &am_ptr) ||
                   TerrainMap::ReadHeader(navmesh_ptr, fallback_hdr);
        if (full_nav) {
            tls_edge.nav_ptr         = navmesh_ptr;
            tls_edge.nav_hdr         = fallback_hdr;
            tls_edge.nav_inv_w       = (fallback_hdr.width > 0) ? (1.0 / static_cast<double>(fallback_hdr.width)) : 0.0;
            tls_edge.sem_data        = s_ptr;
            tls_edge.amiens_aux_data = am_ptr;
            tls_edge.sem_size        = s_sz;
            inv_w                    = tls_edge.nav_inv_w;
            edge_sem_data            = s_ptr;
            edge_amiens_aux          = tls_edge.amiens_cd_active ? am_ptr : nullptr;
            edge_sem_size            = s_sz;
            tls_edge.nav_full        = true;
            hdr_ptr                  = &tls_edge.nav_hdr;
        }
    }
    const NavMeshHeader& hdr = (hdr_ptr != nullptr) ? *hdr_ptr : fallback_hdr;
    float   origin_x  = hdr.origin_x;
    float   origin_z  = hdr.origin_z;
    float   cell_size = hdr.cell_size;
    int32_t width     = hdr.width;
    int32_t height    = hdr.height;
    if (!full_nav) {
        auto seh_read_basic = [](const void* p, float* ox, float* oz, float* cs, int32_t* w, int32_t* h) noexcept -> bool {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
            __try {
                const auto* b = reinterpret_cast<const uint8_t*>(p);
                *ox = *reinterpret_cast<const float*>(b + 0x20);
                *oz = *reinterpret_cast<const float*>(b + 0x24);
                *cs = *reinterpret_cast<const float*>(b + 0x28);
                *w  = *reinterpret_cast<const int32_t*>(b + 0x2C);
                *h  = *reinterpret_cast<const int32_t*>(b + 0x30);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
#else
            const auto* b = reinterpret_cast<const uint8_t*>(p);
            *ox = *reinterpret_cast<const float*>(b + 0x20);
            *oz = *reinterpret_cast<const float*>(b + 0x24);
            *cs = *reinterpret_cast<const float*>(b + 0x28);
            *w  = *reinterpret_cast<const int32_t*>(b + 0x2C);
            *h  = *reinterpret_cast<const int32_t*>(b + 0x30);
            return true;
#endif
        };
        if (!seh_read_basic(navmesh_ptr, &origin_x, &origin_z, &cell_size, &width, &height)) {
            return 0.0f;
        }
        inv_w = (width > 0) ? (1.0 / static_cast<double>(width)) : 0.0;
    }
    if (width <= 0 || height <= 0 || !std::isfinite(cell_size) || cell_size <= 0.0f || cell_size > 100.0f) {
        return 0.0f;
    }
    // P0-3: 无 idiv 快速整数除法（魔数乘法求 /6 + 缓存双精度倒数乘法求 /width）
    const uint32_t u_node = static_cast<uint32_t>(neighbor_node_idx);
    const int32_t cell = static_cast<int32_t>((static_cast<uint64_t>(u_node) * 0xAAAAAAABULL) >> 34);
    int32_t row = static_cast<int32_t>(static_cast<double>(cell) * inv_w);
    int32_t col = cell - row * width;
    if (col >= width) {
        ++row;
        col -= width;
    } else if (col < 0) {
        --row;
        col += width;
    }
    if (row < 0 || row >= height) {
        return 0.0f;
    }
    const float wx = origin_x + static_cast<float>(col) * cell_size;
    const float wz = origin_z + static_cast<float>(row) * cell_size;

    // M1B + Top 3: 线程私有 1 槽 path_state_ptr 热缓存（6 槽异步 A* 线程各自 O(1) 命中，零跨核写竞争）
    int32_t bot_idx           = -1;
    int32_t team              = 0;
    int32_t bot_class         = 0;
    uint8_t want_high_vantage = 0U;
    uint8_t is_flanker        = 0U;
    uint8_t flank_lane        = 0U;
    if (path_state_ptr == tls_edge.ps_ptr) {
        bot_idx           = tls_edge.bot_idx;
        team              = tls_edge.team;
        bot_class         = tls_edge.bot_class;
        want_high_vantage = tls_edge.hi;
        is_flanker        = tls_edge.flanker;
        flank_lane        = tls_edge.flank_lane;
    } else {
        if (active_path_slot_cnt_ > 0) {
            const uintptr_t pv = reinterpret_cast<uintptr_t>(path_state_ptr);
            uint32_t idx = static_cast<uint32_t>((pv >> 4) ^ (pv >> 11)) & static_cast<uint32_t>(PATH_SLOT_HASH_SIZE - 1);
            for (int32_t probe = 0; probe < PATH_SLOT_HASH_SIZE; ++probe) {
                const int16_t s = path_slot_hash_[idx];
                if (s < 0) {
                    break;
                }
                if (s < active_path_slot_cnt_ && active_path_slots_[s].path_state == path_state_ptr) {
                    const ActivePathSlot& slot = active_path_slots_[s];
                    bot_idx           = slot.bot_idx;
                    team              = slot.team;
                    bot_class         = slot.bot_class;
                    want_high_vantage = slot.want_high_vantage;
                    is_flanker        = slot.is_flanker;
                    flank_lane        = slot.flank_lane;
                    break;
                }
                idx = (idx + 1U) & static_cast<uint32_t>(PATH_SLOT_HASH_SIZE - 1);
            }
        }
        tls_edge.ps_ptr     = path_state_ptr;
        tls_edge.bot_idx    = bot_idx;
        tls_edge.team       = team;
        tls_edge.bot_class  = bot_class;
        tls_edge.hi         = want_high_vantage;
        tls_edge.flanker    = is_flanker;
        tls_edge.flank_lane = flank_lane;

#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
        // v2.1.1 红队定稿 (WARNING-01): 全模式禁止篡改 A* 内部 heuristic_weight，防止大跨度地图 A* 节点预算耗尽
        if (rt_ == &live_rt_) {
            float orig_w = 0.0f;
            bool boosted = false;
            if (SehInspectAndClampHeuristicWeight(path_state_ptr, is_flanker != 0U, false, orig_w, boosted)) {
                if (orig_w < 0.80f) {
                    ++perf_.w_lo;
                } else if (orig_w <= 1.05f) {
                    ++perf_.w_mid;
                } else {
                    ++perf_.w_hi;
                }
            }
        }
#endif
    }
    float extra = 0.0f;

    // 1. 精确 1.8m 凹面/障碍物死区圆 & 自学习整局永久地图坏点禁区 (3次卡死升级为 4.5m / +250.0x 跨阵营共享)
    // 即使 bot_idx < 0 (如首次新建的同步 A* 或走廊生成器)，也必须无条件查询两队永久地图坏点！
    const float dz_r = (shared_.deadzone_radius > 0.2f) ? (shared_.deadzone_radius + 0.3f) : 1.8f;
    const float dz_pen = l2_.QueryDeadzoneEdgePenalty(team, wx, wz, cached_now_tick_, dz_r);
    if (dz_pen > 0.0f) {
        extra += step_len * dz_pen;
    }

    // 1b. Wave 2C (bit10) + S1-1: 纯只读主线程发布的双缓冲 DOT 快照，严禁在 A* 寻路线程调用 ReadDotHazards！
    // 性格差异：允许部分敢打敢冲的激进 Bot（突击 45% / 医支 25% / 侦察 10%）无视火海绕路惩罚直接硬冲，形成有层次战场表现
    bool fire_rusher_ignore_path = false;
    if (bot_idx >= 0) {
        const uint32_t h_bravery = ((static_cast<uint32_t>(bot_idx) * 2654435761U) >> 24) % 100U;
        const uint32_t thresh = (bot_class == 0) ? 45U : ((bot_class == 3) ? 30U : 25U);
        fire_rusher_ignore_path = (h_bravery < thresh);
    }
    if ((shared_.phase2_flags & kPhase2FlagHazardEvade) != 0U && !fire_rusher_ignore_path) {
        const uint32_t active_slot = dot_snap_active_.load(std::memory_order_acquire) & 1U;
        const int32_t dot_cnt = dot_snap_cnt_[active_slot];
        if (dot_cnt > 0) {
            float node_y = 0.0f;
            bool has_node_y = false;
            if (full_nav && hdr.heights != nullptr && neighbor_node_idx >= 0 &&
                neighbor_node_idx < hdr.width * hdr.height * 6) {
                const float hv = hdr.heights[neighbor_node_idx];
                if (std::isfinite(hv)) {
                    node_y     = hv;
                    has_node_y = true;
                }
            }
            const DotHazard* dots = dot_snap_buf_[active_slot];
            const uint8_t self_team_bit = (team == 1) ? 1U : ((team == 2) ? 2U : 0U);
            for (int32_t di = 0; di < dot_cnt; ++di) {
                const DotHazard& dh = dots[di];
                // 友军无害火/毒气直接跳过，绝不绕路！
                if (self_team_bit != 0U && (dh.harmless_team_mask & self_team_bit) != 0U) {
                    continue;
                }
                // 敌方有害毒气云 (suppression==2)：突击/医疗/支援戴面具硬推零绕路；仅侦察兵在 A* 寻路层施加 +8.0x 明确绕路（杜绝局部进退横跳）
                if (dh.suppression == 2U) {
                    if (bot_class != 3) continue;
                    const float gdx = wx - dh.pos.x;
                    const float gdz = wz - dh.pos.z;
                    const float gr = (dh.radius > 1.0f ? dh.radius : 4.5f) + 2.0f;
                    if (std::fabs(gdx) <= gr && std::fabs(gdz) <= gr && (gdx * gdx + gdz * gdz) <= (gr * gr)) {
                        extra += step_len * 8.0f;
                        break;
                    }
                    continue;
                }
                // 实机实锤：信号弹 dmg=3 / rad=0.25，燃烧弹火海 dmg=10 / rad=2.20；
                // 彻底关闭侦察 (3) 与医疗 (1) 的火海 A* 绕路，杜绝在友方火/信号弹前不敢前进！
                if (bot_class == 3 || bot_class == 1 || dh.damage < 8U || dh.radius < 2.0f) continue;
                const float ddx = wx - dh.pos.x;
                if (ddx > 10.0f || ddx < -10.0f) continue;
                const float ddz = wz - dh.pos.z;
                if (ddz > 10.0f || ddz < -10.0f) continue;
                if (has_node_y && std::fabs(node_y - dh.pos.y) > 3.5f) continue;
                float r_base = dh.radius;
                if (r_base > 10.0f) r_base = 10.0f;
                const float avoid_r = r_base;
                if ((ddx * ddx + ddz * ddz) <= (avoid_r * avoid_r)) {
                    // 温和 +2.5x 绕路偏好（有侧路顺手绕，无侧路照样硬冲，绝不封死单走廊）
                    extra += step_len * 2.5f;
                    break;
                }
            }
        }
    }

    // v2.1.1 红队大减法 (WARNING-01):
    // 行动模式 (OpsPassthrough) 与非征服小模式 (OtherPassthrough) 在 Hook D 仅保留死区与火焰/毒气真实伤害避让，
    // 100% 切除开阔暴露/侧翼/拥挤/热图/预订绕路税，根治西奈/海丽丝峡大跨度 A* 节点预算耗尽！
    if (!l1_.IsNavWriteAllowed()) {
        if (extra < 0.0f) extra = 0.0f;
        const float max_e = step_len * 300.0f;
        if (extra > max_e) extra = max_e;
        return extra;
    }

    // Stage 3 底层硬伤修复 #2: 从 parent_node_idx 与 neighbor_node_idx 精确算出纯几何步长 geom_step，
    // 识别并严格隔离 vault_drop (+40m) / extra_link 非同层 8 邻边！
    // 原生 step_len = xmm6 - g_score[parent] 已混乘 1.50x 贴墙 / +2*dy 上坡 / +40m 翻越，严禁再乘 -0.48f！
    bool is_normal_8dir = false;
    float geom_step = cell_size;
    if (parent_node_idx >= 0) {
        const uint32_t u_par = static_cast<uint32_t>(parent_node_idx);
        const int32_t p_cell = static_cast<int32_t>((static_cast<uint64_t>(u_par) * 0xAAAAAAABULL) >> 34);
        int32_t p_row = static_cast<int32_t>(static_cast<double>(p_cell) * inv_w);
        int32_t p_col = p_cell - p_row * width;
        if (p_col >= width) { ++p_row; p_col -= width; }
        else if (p_col < 0) { --p_row; p_col += width; }
        const int32_t dc = (col >= p_col) ? (col - p_col) : (p_col - col);
        const int32_t dr = (row >= p_row) ? (row - p_row) : (p_row - row);
        if (dc <= 1 && dr <= 1 && (dc + dr) > 0) {
            const float raw_g = cell_size * ((dc == 1 && dr == 1) ? 1.41421356f : 1.0f);
            // 双重防线：vault_drop 含固定 +40.0m 附加代价，若 step_len 远超正常 8 邻边上限则视为翻越/特连边隔离
            if (step_len <= (raw_g * 6.5f + 8.0f)) {
                is_normal_8dir = true;
                geom_step = raw_g;
            }
        }
    }

    // 非常规 8 邻边（vault_drop / extra_link / 无有效 parent）：仅保留死区与火海安全避让，严禁施加 near_wall 抵消或语义软势场！
    if (!is_normal_8dir) {
        if (extra < 0.0f) extra = 0.0f;
        const float max_e = step_len * 300.0f;
        if (extra > max_e) extra = max_e;
        return extra;
    }

    // M1B: 外层 SehCall_OnEdgeCost 已统一 SEH 兜底，此处免嵌套 SEH 直接查 hdr.conn（与 TerrainMap::IsNodeNearWall 等价）
    const bool near_wall = full_nav && hdr.conn != nullptr &&
                           neighbor_node_idx < hdr.width * hdr.height * 6 &&
                           (hdr.conn[neighbor_node_idx] != 0xFFU);

    // Stage 3 数学修复: near_wall 折扣严格基于纯几何步长 geom_step（原生 1.50*geom_step - 0.48*geom_step = 1.02*geom_step >= 1.00*geom_step）
    constexpr float kNearWallDiscount = 0.48f;

    if (bot_idx < 0) {
        const uint32_t seed = static_cast<uint32_t>((reinterpret_cast<uintptr_t>(path_state_ptr) >> 4) & 7ULL);
        const uint32_t h = ((static_cast<uint32_t>(col >> 3) * 31U) ^ (static_cast<uint32_t>(row >> 3) * 17U) ^ (seed * 131U)) & 15U;
        extra += geom_step * (static_cast<float>(h) * (0.28f / 15.0f));
        if (near_wall) {
            extra -= geom_step * kNearWallDiscount;
        }
        const float min_e = near_wall ? (-geom_step * kNearWallDiscount) : 0.0f;
        const float max_e =  geom_step * 300.0f;
        if (extra < min_e) extra = min_e;
        if (extra > max_e) extra = max_e;
        return extra;
    }

    // 2. M1 未来路径预订软均衡 + M3 P3 动态死亡火力热图（模式隔离）+ 静态地形/动态排斥分桶限幅
    //    严控 6 槽并发 A* 预算：静态地形桶 <= 0.85f，动态防扎堆桶独立限幅（行动 <= 0.60f / 征服 <= 0.95f），杜绝静态惩罚吞噬动态排斥
    const bool is_conquest_edge = (shared_.ops_mode_active == 0U);
    float dynamic_crowd_pen  = 0.0f;
    float static_terrain_pen = 0.0f;
    float heat_pen_mult      = 0.0f;
    const int32_t tslot = (team == 1) ? 0 : ((team == 2) ? 1 : -1);
    if (tslot >= 0) {
        const int32_t bx8 = (FastFloorI32(wx * 0.125f) + 64) & (PATH_BOOK_DIM - 1);
        const int32_t bz8 = (FastFloorI32(wz * 0.125f) + 64) & (PATH_BOOK_DIM - 1);
        const int32_t bcell = bz8 * PATH_BOOK_DIM + bx8;
        const uint8_t book = path_book_[tslot][bcell];
        if (book > 0U) {
            float load = static_cast<float>(book) * (is_conquest_edge ? (1.0f / 48.0f) : (1.0f / 72.0f));
            if (load > 1.0f) load = 1.0f;
            const bool main_assault = (bot_class == 0) && ((bot_idx & 3) != 3);
            const float cap_mult = is_conquest_edge
                                       ? (main_assault ? 0.95f : 1.35f)
                                       : (main_assault ? 0.85f : 1.20f);
            dynamic_crowd_pen += load * cap_mult;
        }

        const uint8_t heat = threat_heat_[tslot][bcell];
        if (shared_.ops_mode_active != 0U) {
            // 手术 1 (严格限定行动模式): 死亡热图仅作极其温和的侧翼寻路参考（同 8m 格短时死 >=5 人 heat>=165U 才触发，最大 +0.6x，距活跃目标旗 <=22m 强制 0）
            if (heat >= 165U) {
                bool near_active_flag = false;
                const int32_t gcnt = l1_.GetCachedGoalCount();
                for (int32_t g = 0; g < gcnt && g < MAX_GOALS; ++g) {
                    const GoalInfo& gi = l1_.GetCachedGoal(g);
                    if (!gi.valid || !l1_.IsGoalAllowedForTeam(team, g)) continue;
                    const float gdx = wx - gi.pos.x;
                    const float gdz = wz - gi.pos.z;
                    if ((gdx * gdx + gdz * gdz) <= (22.0f * 22.0f)) {
                        near_active_flag = true;
                        break;
                    }
                }
                if (!near_active_flag) {
                    const bool exposed = full_nav && !near_wall;
                    float heat_norm = static_cast<float>(heat - 165U) * (1.0f / 75.0f);
                    if (heat_norm < 0.15f) heat_norm = 0.15f;
                    if (heat_norm > 1.0f)  heat_norm = 1.0f;
                    const float class_scale = (bot_class == 0) ? 0.75f : 1.0f;
                    float hpen = heat_norm * (exposed ? 0.60f : 0.25f) * class_scale;
                    if (hpen > 0.60f) hpen = 0.60f;
                    heat_pen_mult = hpen;
                }
            }
        } else if (heat > 0U) {
            // 征服模式 100% 恢复 Stage 3 高敏热区分流曲线（heat > 0U 即响应，峰值 +2.60x，独立叠在常规静态/动态封顶之外）
            const bool exposed = full_nav && !near_wall;
            const float heat_norm = static_cast<float>(heat) * (1.0f / 120.0f);
            const float class_scale = (bot_class == 0) ? 0.75f : 1.0f;
            float hpen = heat_norm * (exposed ? 2.2f : 0.6f) * class_scale;
            if (hpen > 2.6f) hpen = 2.6f;
            heat_pen_mult = hpen;
        }

        // 3. 4m 友军走廊瞬时拥挤惩罚（进入动态防扎堆桶）
        const int32_t gx = FastFloorI32(wx * 0.25f);
        const int32_t gz = FastFloorI32(wz * 0.25f);
        const uint32_t hv = (static_cast<uint32_t>(gx * 73856093) ^ static_cast<uint32_t>(gz * 19349663)) &
                            static_cast<uint32_t>(CROWD_HASH_SIZE - 1);
        const uint8_t cnt = crowd_hash_[tslot][hv];
        if (cnt >= 2U) {
            float pen = 0.40f * static_cast<float>(cnt - 1U);
            if (pen > 1.20f) pen = 1.20f;
            dynamic_crowd_pen += pen;
        }
    }

    // 4. 确定性街道/走廊差异化哈希（进入动态防扎堆桶）：
    //    - 征服模式：按 squad_id 驱动 24m 街道宏块哈希（0 ~ +0.42x），让不同小队自然分流北街/中路/南巷且同小队内部保持紧凑协同，
    //                叠加轻微单兵微扰（0 ~ +0.06x）防同小队贴线重合；
    //    - 行动模式：保持原 12m 粗块单兵微扰（0 ~ +0.25x）不变。
    if (is_conquest_edge) {
        const BotSnapshot& self_snap = l1_.GetCachedBot(bot_idx);
        const uint32_t squad_key = (self_snap.valid && self_snap.squad_id != 0U)
                                       ? self_snap.squad_id
                                       : static_cast<uint32_t>(bot_idx >> 2);
        const int32_t sbx = FastFloorI32(wx * (1.0f / 24.0f));
        const int32_t sbz = FastFloorI32(wz * (1.0f / 24.0f));
        const uint32_t sq_div_h = (static_cast<uint32_t>(sbx * 2654435761U) ^
                                   static_cast<uint32_t>(sbz * 2246822519U) ^
                                   static_cast<uint32_t>((squad_key & 15U) * 3266489917U)) & 31U;
        const int32_t bx = FastFloorI32(wx * (1.0f / 12.0f));
        const int32_t bz = FastFloorI32(wz * (1.0f / 12.0f));
        const uint32_t bot_div_h = (static_cast<uint32_t>(bx * 2654435761U) ^
                                    static_cast<uint32_t>(bz * 2246822519U) ^
                                    static_cast<uint32_t>((bot_idx & 7) * 3266489917U)) & 15U;
        dynamic_crowd_pen += static_cast<float>(sq_div_h) * (0.42f / 31.0f) +
                             static_cast<float>(bot_div_h) * (0.06f / 15.0f);
    } else {
        const int32_t bx = FastFloorI32(wx * (1.0f / 12.0f));
        const int32_t bz = FastFloorI32(wz * (1.0f / 12.0f));
        const uint32_t div_h = (static_cast<uint32_t>(bx * 2654435761U) ^
                                static_cast<uint32_t>(bz * 2246822519U) ^
                                static_cast<uint32_t>((bot_idx & 7) * 3266489917U)) & 31U;
        dynamic_crowd_pen += static_cast<float>(div_h) * (0.25f / 31.0f);
    }

    // 4.2 Stage 3 + Stage 4 Wave 2B (专题 B + 专题 C): 线程缓存直读语义字节数组（单次访存 O(1)，零函数调用、零原子加载！）
    uint8_t sem = 0U;
    if (full_nav && hdr.nav_id != 0U) {
        sem = (edge_sem_data != nullptr && static_cast<size_t>(neighbor_node_idx) < edge_sem_size)
                  ? edge_sem_data[static_cast<size_t>(neighbor_node_idx)]
                  : nav_sem_.QueryNode(hdr.nav_id, neighbor_node_idx);

        if (shared_.ops_mode_active != 0U) {
            // 行动模式：保留高强度攻方/战壕交战带 kSemOpenExposed 正惩罚矩阵（严守 A* 一致性）
            const bool is_ops_attacking_push = (shared_.ops_attacker_team > 0 && team == shared_.ops_attacker_team);
            if ((sem & kSemOpenExposed) != 0U && (sem & kSemTrenchDip) == 0U) {
                if (bot_class == 0) {
                    static_terrain_pen += is_ops_attacking_push ? 0.64f : 0.36f; // 突击兵
                } else if (bot_class == 2) {
                    static_terrain_pen += is_ops_attacking_push ? 0.56f : 0.30f; // 支援兵
                } else if (bot_class == 1) {
                    const bool vanguard_trench_medic = (((bot_idx / 8) & 1) == 0);
                    static_terrain_pen += vanguard_trench_medic
                                              ? (is_ops_attacking_push ? 0.54f : 0.28f)
                                              : (is_ops_attacking_push ? 0.28f : 0.20f);
                } else {
                    static_terrain_pen += is_ops_attacking_push ? 0.18f : 0.10f; // 侦察兵
                }
            }
            if (flank_lane == 0U) {
                if ((sem & (kSemTrenchDip | kSemNearCover | kSemWallCover | kSemRoofedIndoor)) == 0U) {
                    static_terrain_pen += 0.14f;
                }
            } else if (flank_lane == 1U) {
                if ((sem & (kSemRoofedIndoor | kSemUpperFloor)) == 0U) {
                    static_terrain_pen += 0.18f;
                }
            }
        } else {
            // 征服模式：回调至 Stage 3 温和 kSemOpenExposed 区间，并恢复 flank_lane == 1 豁免
            if ((sem & kSemOpenExposed) != 0U && (sem & kSemTrenchDip) == 0U && flank_lane != 1U) {
                if (bot_class == 0) {
                    static_terrain_pen += 0.22f; // 突击: 温和偏向近墙/战壕/拱廊，不绕大外圈
                } else if (bot_class == 1) {
                    static_terrain_pen += 0.18f; // 医疗: 轻度避让开阔中心
                } else {
                    static_terrain_pen += 0.08f; // 支援/侦察: 微幅偏好掩体
                }
            }
            // 纯拓扑小队自然分流（Stage 3 温和基线）：
            if (flank_lane == 0U) {
                if ((sem & (kSemTrenchDip | kSemNearCover | kSemWallCover | kSemRoofedIndoor)) == 0U) {
                    static_terrain_pen += 0.10f;
                }
            } else if (flank_lane == 1U) {
                if ((sem & (kSemRoofedIndoor | kSemUpperFloor | kSemNearCover)) == 0U) {
                    static_terrain_pen += 0.10f;
                }
            }
        }
    }

    // 4.5 Tier-2 .tac.bin 3D 热门突击/绕后走廊相对软引导（进入静态地形桶）：
    //     仅约 43% (3/7) 匹配兵种的 Bot 响应；支持 3D 高度隔离 (<=2.2m)、室内收窄半宽 (<=3.5m) 与贴墙防蹭墙保护
    if (atlas_.LaneCount() > 0 && (((bot_idx * 3 + 1) % 7) < 3)) {
        float wy = 0.0f;
        if (full_nav && hdr.heights != nullptr && neighbor_node_idx >= 0 &&
            neighbor_node_idx < hdr.width * hdr.height * 6) {
            const float hv = hdr.heights[neighbor_node_idx];
            if (std::isfinite(hv)) {
                wy = hv;
            }
        }
        const bool indoor_fine = full_nav && (hdr.cell_size <= 0.501f);
        const float lane_pen = atlas_.QueryLaneOutsidePenalty(bot_class, wx, wy, wz, team, indoor_fine, near_wall);
        if (lane_pen > 0.0f) {
            static_terrain_pen += lane_pen;
        }
    }

    const bool amiens_edge = tls_edge.amiens_cd_active && is_conquest_edge;
    uint8_t amiens_aux = 0U;
    if (amiens_edge && full_nav && hdr.nav_id != 0U) {
        amiens_aux = (edge_amiens_aux != nullptr && static_cast<size_t>(neighbor_node_idx) < edge_sem_size)
                         ? edge_amiens_aux[static_cast<size_t>(neighbor_node_idx)]
                         : nav_sem_.QueryAmiensAuxNode(hdr.nav_id, neighbor_node_idx);
        if ((amiens_aux & (kAmiensUpperCorridor | kAmiensUpperWindow)) != 0U) {
            static_terrain_pen = 0.0f;
        } else if (wx >= -72.0f && wx <= 86.0f && wz >= -86.0f && wz <= 26.0f &&
                   (want_high_vantage != 0U || flank_lane == 1U || is_flanker != 0U) &&
                   (amiens_aux & kAmiensStairRamp) == 0U &&
                   (sem & (kSemRoofedIndoor | kSemUpperFloor)) == 0U) {
            // Patch B: 去除 cell_size<=0.60/par_sem 死门，对 C-D 核心盒内所有 1F 露天街道/铁轨施加 +0.65f（桶上限 <=0.85f）
            static_terrain_pen += 0.65f;
        }
    }

    // v2.1.1 红队排雷: 征服模式若该 Bot 已触发 A* 失败 (fail_count >= 1)，立即归零所有软边权惩罚保可达性；
    // 常规征服态将日常地形+拥挤软惩罚封顶 <= +0.65f（保留征服死亡热区分流），杜绝大图 A* 节点预算耗尽！
    bool conquest_bot_has_fail = false;
    if (rt_ != nullptr && bot_idx >= 0 && bot_idx < MAX_BOTS) {
        uint64_t dummy_sk = 0ULL;
        const BotNav* bnav_ec = rt_->GetBotNav(bot_idx, dummy_sk);
        if (bnav_ec != nullptr && bnav_ec->fail_count >= 1U) {
            conquest_bot_has_fail = true;
        }
    }
    if (static_terrain_pen > 0.65f) {
        static_terrain_pen = 0.65f;
    }
    if (dynamic_crowd_pen > 0.65f) {
        dynamic_crowd_pen = 0.65f;
    }
    float routine_pen_mult = static_terrain_pen + dynamic_crowd_pen;
    if (routine_pen_mult > 0.65f) {
        routine_pen_mult = 0.65f;
    }
    float soft_pen_mult = conquest_bot_has_fail ? 0.0f : (routine_pen_mult + heat_pen_mult);
    if (soft_pen_mult > 3.25f) {
        soft_pen_mult = 3.25f;
    }
    extra += geom_step * soft_pen_mult;

    // 5. P0-3 + Stage 3 + Wave 2B + S4.5-Amiens: 仅对常规 8 邻贴墙格抵消 -0.48 * geom_step
    //    （战壕或亚眠二楼走廊/窗位及一楼带顶室内走廊贴墙格归零至 -0.50，1.50 - 0.50 = 1.00 >= 1.00，严格保 A* 一致性！）
    const bool full_wall_waiver =
        ((sem & kSemTrenchDip) != 0U) ||
        (amiens_edge && (((amiens_aux & (kAmiensUpperCorridor | kAmiensUpperWindow)) != 0U) ||
                         ((sem & kSemRoofedIndoor) != 0U)));
    const float eff_near_wall_discount =
        (near_wall && full_wall_waiver) ? 0.50f : kNearWallDiscount;
    if (near_wall) {
        extra -= geom_step * eff_near_wall_discount;
    }

    // 6. M3 P4 + Wave 2B (专题 B/C) 精准爬坡惩罚抵消（原生惩罚 +2.0f * dh，抵消后仍严格 > 0，平地绝不打折、零兜圈）：
    //    - S4.5-Amiens 上二楼爬升边 (0.02..2.20m): -1.85f * dh (净剩 +0.15f * dh > 0)
    //    - want_high_vantage (0.02..3.0m): -1.10f * dh (净剩 +0.90f * dh)
    //    - flank_lane==1 && (kSemUpperFloor|kSemRoofedIndoor) (0.02..3.0m): -0.95f * dh (净剩 +1.05f * dh)
    //    - kSemTrenchDip 沟底微爬坡 (0.02..1.20m): -0.85f * dh (净剩 +1.15f * dh)，互斥取最优
    float dh_waiver = 0.0f;
    const uint8_t par_amiens_aux =
        (amiens_edge && edge_amiens_aux != nullptr && parent_node_idx >= 0 &&
         static_cast<size_t>(parent_node_idx) < edge_sem_size)
            ? edge_amiens_aux[static_cast<size_t>(parent_node_idx)]
            : 0U;
    const bool allow_amiens_climb_waiver =
        amiens_edge &&
        ((want_high_vantage != 0U) ||
         (flank_lane == 1U) ||
         (((amiens_aux | par_amiens_aux) & (kAmiensStairRamp | kAmiensUpperCorridor | kAmiensUpperWindow)) != 0U));
    const bool allow_upper_waiver = (want_high_vantage != 0U) ||
                                    (flank_lane == 1U && ((sem & (kSemUpperFloor | kSemRoofedIndoor)) != 0U));
    const bool allow_trench_waiver = ((sem & kSemTrenchDip) != 0U);
    if ((allow_amiens_climb_waiver || allow_upper_waiver || allow_trench_waiver) &&
        full_nav && hdr.heights != nullptr && parent_node_idx >= 0) {
        const int32_t total_nodes = hdr.width * hdr.height * 6;
        if (parent_node_idx < total_nodes && neighbor_node_idx < total_nodes) {
            const float h_nb  = hdr.heights[neighbor_node_idx];
            const float h_par = hdr.heights[parent_node_idx];
            if (std::isfinite(h_nb) && std::isfinite(h_par)) {
                const float dh = h_nb - h_par;
                if (allow_amiens_climb_waiver && dh > 0.02f && dh < 2.20f) {
                    dh_waiver = -1.85f * dh;
                } else if (allow_upper_waiver && dh > 0.02f && dh < 3.0f) {
                    dh_waiver = (want_high_vantage != 0U) ? (-1.10f * dh) : (-0.95f * dh);
                }
                if (allow_trench_waiver && dh > 0.02f && dh < 1.20f) {
                    const float trench_w = -0.85f * dh;
                    if (trench_w < dh_waiver) {
                        dh_waiver = trench_w;
                    }
                }
                if (dh_waiver < 0.0f) {
                    extra += dh_waiver;
                }
            }
        }
    }

    const float min_extra = (near_wall ? (-geom_step * eff_near_wall_discount) : 0.0f) + dh_waiver;
    const float max_extra =  geom_step * 300.0f;
    if (extra < min_extra) extra = min_extra;
    if (extra > max_extra) extra = max_extra;
    return extra;
}

uintptr_t BrainCore::OnSelectSpawn(uintptr_t client_player,
                                   uint32_t bot_idx,
                                   int32_t team_id,
                                   uintptr_t native_sp) noexcept {
    // 门控：仅当总开关开启且 kPhase2FlagSmartSelectSpawn (bit 20) 置位时激活
    if (shared_.enable == 0U ||
        (shared_.phase2_flags & kPhase2FlagSmartSelectSpawn) == 0U ||
        rt_ == nullptr ||
        bot_idx >= MAX_P1_BOT_ROSTER ||
        (team_id != 1 && team_id != 2) ||
        !IsValidUserPtr(client_player)) {
        return 0ULL;
    }

    ISpawnRuntimeExt* srt = ResolveSpawnRuntime();
    if (srt == nullptr) {
        return 0ULL;
    }

    int32_t game_mode = srt->ReadGameMode();
    if (game_mode == 0) {
        if (l1_.IsOperationsMode()) {
            game_mode = 2;
        } else if (l1_.GetCachedGoalCount() > 0) {
            game_mode = 1;
        }
    }
    if (game_mode != 1 && game_mode != 2) {
        return 0ULL; // TDM/Dom/Rush/AirAssault 保持原生选点零侵入
    }

    ++ops_telemetry_.spawn_select_calls;

    const uint64_t now_tick = rt_->GetNowTick();
    const uint32_t gen      = srt->ReadGeneration();
    const uintptr_t world   = srt->ReadCurrentWorldPtr();
    if (world != 0ULL && (gen != spawn_state_gen_ || world != spawn_state_world_)) {
        ResetSpawnSelectState(gen, world);
    }

    // [安全护栏 1] 行动模式换区过渡礼让（严格限定 game_mode == 2，绝不干扰征服模式）
    if (game_mode == 2) {
        if (shared_.ops_retreat_active != 0U ||
            (shared_.ops_flags & 0x02U) != 0U ||
            srt->IsOpsSectorTransitioning() ||
            l1_.IsInOpsSectorTransitionWindow(now_tick, 90ULL) ||
            (ops_epoch_change_tick_ != 0ULL && now_tick >= ops_epoch_change_tick_ &&
             (now_tick - ops_epoch_change_tick_) < 90ULL)) {
            return 0ULL;
        }
    }

    // [安全护栏 2] 20-Tick 未落地看门狗熔断（检测上次覆盖后 BotSpawnEpoch 是否未递增）
    const uint32_t cur_epoch = srt->ReadBotSpawnEpoch(bot_idx);
    BotSpawnWatchdog& wd = spawn_watchdog_[bot_idx];
    if (wd.last_override_sp != 0ULL && now_tick >= wd.last_override_tick + 20ULL) {
        if (cur_epoch == wd.epoch_at_override) {
            BlacklistSpawnEntity(wd.last_override_sp, now_tick + 300ULL);
            ++ops_telemetry_.spawn_invalid_guard_rejects;
            wd.last_override_sp = 0ULL;
            return 0ULL;
        }
        wd.last_override_sp = 0ULL;
    }

    // 1. 枚举本阵营全部合法 {HqBase ∪ OwnedFlags} 子出口（含独立精确坐标）
    const uint64_t active_mask = (game_mode == 2) ? shared_.ops_active_goal_mask
                                                  : rt_->ReadTeamGoalMask(team_id);
    SpawnCandidateV04 cands[128];
    const int32_t cand_cnt = srt->EnumerateTeamSpawnCandidates(
        team_id, game_mode, active_mask, cands, 128, shared_.guard_skips);
    if (cand_cnt <= 0) {
        return 0ULL;
    }

    // 2. 扫描全图存活单位（含人类玩家 P1 与全部 AI Bot）及无锁双缓冲 DOT 火海/毒气快照
    AliveCandidateUnit units[128];
    const int32_t unit_cnt = srt->ReadAliveCandidateUnits(units, 128);
    const uint32_t dot_buf_idx = dot_snap_active_.load(std::memory_order_acquire) & 1U;
    const int32_t  dot_cnt     = dot_snap_cnt_[dot_buf_idx];
    const DotHazard* dots      = dot_snap_buf_[dot_buf_idx];

    const int32_t tslot = (team_id == 1) ? 0 : 1;
    constexpr uint64_t kSpawnWindowTicks = 450ULL; // 15s 单出口负载均衡窗口

    // 3. 填充各候选刷点的 35m/65m 敌情、火海/毒气碰撞、15s 拥堵度，并提取 HQ 质心
    Vec3 hq_centroid{};
    int32_t hq_cnt = 0;
    int32_t flag_cand_cnt = 0;
    for (int32_t i = 0; i < cand_cnt; ++i) {
        SpawnCandidateV04& c = cands[i];
        c.enemy_35m  = 0;
        c.enemy_65m  = 0;
        c.hazard_hit = 0;
        c.recent_15s = 0;
        c.eval_cost  = 1e9f;

        if (c.kind == SpawnKind::HqBase) {
            hq_centroid.x += c.pos.x;
            hq_centroid.y += c.pos.y;
            hq_centroid.z += c.pos.z;
            ++hq_cnt;
        } else if (c.kind == SpawnKind::CaptureFlag) {
            ++flag_cand_cnt;
        }

        for (int32_t u = 0; u < unit_cnt; ++u) {
            if (units[u].alive == 0U || units[u].team == 0 || units[u].team == team_id) {
                continue;
            }
            const float dx = units[u].pos.x - c.pos.x;
            const float dz = units[u].pos.z - c.pos.z;
            const float d2 = dx * dx + dz * dz;
            if (d2 <= (35.0f * 35.0f)) {
                ++c.enemy_35m;
                ++c.enemy_65m;
            } else if (d2 <= (65.0f * 65.0f)) {
                ++c.enemy_65m;
            }
        }

        for (int32_t d = 0; d < dot_cnt; ++d) {
            const float hr = std::max(2.0f, dots[d].radius) + 3.0f;
            const float dx = dots[d].pos.x - c.pos.x;
            const float dy = std::fabs(dots[d].pos.y - c.pos.y);
            const float dz = dots[d].pos.z - c.pos.z;
            if (dy <= 4.0f && (dx * dx + dz * dz) <= (hr * hr)) {
                ++c.hazard_hit;
            }
        }

        for (int32_t r = 0; r < MAX_RECENT_SPAWNS; ++r) {
            const RecentSpawnRec& rec = recent_spawns_[tslot][r];
            if (rec.sp_ptr == 0ULL || now_tick < rec.tick || (now_tick - rec.tick) > kSpawnWindowTicks) {
                continue;
            }
            bool same_exit = (rec.sp_ptr == c.sp_ptr);
            if (!same_exit && rec.has_pos) {
                const float dx = c.pos.x - rec.pos.x;
                const float dz = c.pos.z - rec.pos.z;
                if ((dx * dx + dz * dz) <= (18.0f * 18.0f)) {
                    same_exit = true;
                }
            }
            if (same_exit) {
                ++c.recent_15s;
            }
        }
    }
    const bool has_hq = (hq_cnt > 0);
    if (has_hq) {
        const float inv = 1.0f / static_cast<float>(hq_cnt);
        hq_centroid.x *= inv;
        hq_centroid.y *= inv;
        hq_centroid.z *= inv;
    }

    // 3b. 原生选点返回 NULL 时的老家 HQ 紧急兜底（解决全点丢光后全队躺尸不复活）
    if (native_sp == 0ULL && cand_cnt > 0) {
        int32_t best_fb = -1;
        float best_fb_cost = 1e9f;
        for (int32_t i = 0; i < cand_cnt; ++i) {
            const SpawnCandidateV04& c = cands[i];
            if (!IsValidUserPtr(c.sp_ptr) || IsSpawnBlacklisted(c.sp_ptr, now_tick)) {
                continue;
            }
            if (!srt->IsSpawnPointReachableAndUnblocked(c.sp_ptr, team_id)) {
                continue;
            }
            float cost = (c.kind == SpawnKind::HqBase) ? 0.0f : 50.0f;
            cost += static_cast<float>(c.enemy_35m) * 40.0f
                  + static_cast<float>(c.enemy_65m) * 10.0f
                  + static_cast<float>(c.hazard_hit) * 120.0f
                  + static_cast<float>(c.recent_15s) * 12.0f
                  + static_cast<float>((bot_idx * 7U + static_cast<uint32_t>(i) * 13U) % 11U) * 0.5f;
            if (cost < best_fb_cost) {
                best_fb_cost = cost;
                best_fb = i;
            }
        }
        if (best_fb >= 0) {
            const SpawnCandidateV04& chosen = cands[best_fb];
            RecordRecentSpawnChoice(tslot, chosen.sp_ptr, chosen.pos, now_tick);
            wd.last_override_sp   = chosen.sp_ptr;
            wd.last_override_tick = now_tick;
            wd.epoch_at_override  = cur_epoch;
            ++ops_telemetry_.spawn_hq_overrides;
            return chosen.sp_ptr;
        }
    }

    // 4. 动态提取当前活跃旗点集合与战场特征尺度 D_span (零硬编码地图名/旗点号)
    int32_t goal_cnt = l1_.GetCachedGoalCount();
    if (goal_cnt > MAX_GOALS) goal_cnt = MAX_GOALS;
    GoalInfo active_goals[MAX_GOALS]{};
    int32_t  active_goal_ids[MAX_GOALS]{};
    int32_t  active_goal_cnt = 0;
    for (int32_t g = 0; g < goal_cnt; ++g) {
        const GoalInfo& gi = l1_.GetCachedGoal(g);
        if (!gi.valid) continue;
        if (active_mask != 0ULL && ((active_mask >> static_cast<uint32_t>(g)) & 1ULL) == 0ULL) {
            continue;
        }
        active_goals[g] = gi;
        active_goal_ids[active_goal_cnt++] = g;
    }
    if (active_goal_cnt <= 0) {
        return 0ULL;
    }

    float max_span = 0.0f;
    for (int32_t a = 0; a < active_goal_cnt; ++a) {
        const Vec3& pa = active_goals[active_goal_ids[a]].pos;
        if (has_hq) {
            const float dh = std::hypot(pa.x - hq_centroid.x, pa.z - hq_centroid.z);
            if (dh > max_span) max_span = dh;
        }
        for (int32_t b = a + 1; b < active_goal_cnt; ++b) {
            const Vec3& pb = active_goals[active_goal_ids[b]].pos;
            const float dab = std::hypot(pa.x - pb.x, pa.z - pb.z);
            if (dab > max_span) max_span = dab;
        }
    }
    const float d_span = std::clamp(max_span, 120.0f, 1200.0f);

    // 5. 统计本 Bot 真实小队存活队友与全队活跃小队数 (按 real_squad_id 聚合)
    const int32_t real_squad_id = srt->ReadPlayerSquadId(client_player, static_cast<int32_t>(bot_idx));
    int32_t alive_mates        = 0;
    int32_t mates_in_home_half = 0;
    int32_t distinct_squads[64]{};
    int32_t n_squads = 0;
    auto record_squad = [&](int32_t sq_id) {
        if (sq_id <= 0) return;
        for (int32_t k = 0; k < n_squads; ++k) {
            if (distinct_squads[k] == sq_id) return;
        }
        if (n_squads < 64) distinct_squads[n_squads++] = sq_id;
    };
    record_squad(real_squad_id);
    for (int32_t u = 0; u < unit_cnt; ++u) {
        if (units[u].alive == 0U || units[u].team != team_id) continue;
        record_squad(units[u].squad_id);
        if (units[u].player != client_player && real_squad_id > 0 && units[u].squad_id == real_squad_id) {
            ++alive_mates;
            if (has_hq && std::hypot(units[u].pos.x - hq_centroid.x, units[u].pos.z - hq_centroid.z) <= 0.5f * d_span) {
                ++mates_in_home_half;
            }
        }
    }
    if (n_squads < 1) n_squads = 1;

    // 6. 确定本轮战术目标旗 target_goal_id（征服近家反偷家 + 行动多旗分流）
    int32_t target_goal_id = -1;
    bool    is_conq_anti_backcap = false;

    if (game_mode == 1) {
        // 规则 A: 征服模式动态识别近家门户旗集 H_team（Team 1 & Team 2 100% 对称，零硬编码）
        if (has_hq) {
            float d_min = 1e9f;
            float d_max = -1.0f;
            Vec3 enemy_ref{};
            for (int32_t a = 0; a < active_goal_cnt; ++a) {
                const int32_t g = active_goal_ids[a];
                const float dh = std::hypot(active_goals[g].pos.x - hq_centroid.x,
                                            active_goals[g].pos.z - hq_centroid.z);
                if (dh < d_min) d_min = dh;
                if (dh > d_max) {
                    d_max = dh;
                    enemy_ref = active_goals[g].pos;
                }
            }
            // 保底至少覆盖距 HQ 最近的门户旗 (d_min + 8m)，根治法乌克斯要塞等老家外壕较远紧凑图 (d_min/d_span ≈ 0.40 > 0.38) 出现 home_thresh < d_min 把最近门户旗 A 漏掉的盲区
            const float home_thresh = std::max(d_min + 8.0f, std::min(d_min + 0.12f * d_span, 0.42f * d_span));

            int32_t best_threat_g = -1;
            float   best_urgency  = 0.0f;
            int32_t best_e_home   = 0;
            int32_t best_fr_home  = 0;

            for (int32_t a = 0; a < active_goal_cnt; ++a) {
                const int32_t g = active_goal_ids[a];
                const GoalInfo& gi = active_goals[g];
                const float d_hq = std::hypot(gi.pos.x - hq_centroid.x, gi.pos.z - hq_centroid.z);
                const float d_en = std::hypot(gi.pos.x - enemy_ref.x, gi.pos.z - enemy_ref.z);
                if (d_hq > home_thresh || d_hq >= d_en) {
                    continue;
                }

                int32_t en50 = 0, fr50 = 0, fr60 = 0, fr75 = 0, en75 = 0, en90 = 0;
                for (int32_t u = 0; u < unit_cnt; ++u) {
                    if (units[u].alive == 0U) continue;
                    const float dist = std::hypot(units[u].pos.x - gi.pos.x, units[u].pos.z - gi.pos.z);
                    if (units[u].team == team_id) {
                        if (dist <= 50.0f) ++fr50;
                        if (dist <= 60.0f) ++fr60;
                        if (dist <= 75.0f) ++fr75;
                    } else if (units[u].team != 0) {
                        if (dist <= 50.0f) ++en50;
                        if (dist <= 75.0f) ++en75;
                        if (dist <= 90.0f) ++en90;
                    }
                }

                float urg = 0.0f;
                if (gi.owner != team_id) {
                    urg = 1.0f;
                } else if (gi.progress < 90.0f || l1_.IsUrgentCapGoal(team_id, g) || en50 > fr50) {
                    urg = 0.85f;
                } else if (fr60 == 0 && en90 >= 1) {
                    urg = 0.65f;
                }

                if (urg > best_urgency || (urg > 0.0f && urg == best_urgency && d_hq < std::hypot(active_goals[best_threat_g].pos.x - hq_centroid.x,
                                                                                                   active_goals[best_threat_g].pos.z - hq_centroid.z))) {
                    best_urgency  = urg;
                    best_threat_g = g;
                    best_e_home   = en75;
                    best_fr_home  = fr75;
                }
            }

            if (best_threat_g >= 0 && best_urgency > 0.0f) {
                int32_t hq_recent_15s = 0;
                for (int32_t r = 0; r < MAX_RECENT_SPAWNS; ++r) {
                    const RecentSpawnRec& rec = recent_spawns_[tslot][r];
                    if (rec.sp_ptr == 0ULL || !rec.has_pos || now_tick < rec.tick || (now_tick - rec.tick) > kSpawnWindowTicks) {
                        continue;
                    }
                    if (std::hypot(rec.pos.x - hq_centroid.x, rec.pos.z - hq_centroid.z) <= 65.0f) {
                        ++hq_recent_15s;
                    }
                }
                const int32_t max_q = (n_squads >= 4)
                                          ? std::max(2, static_cast<int32_t>(std::ceil(static_cast<float>(n_squads) * 0.30f)))
                                          : 1;
                const int32_t min_q = (best_urgency >= 0.85f && n_squads >= 4) ? 2 : 1;
                const int32_t want_q = std::clamp((best_e_home + 3 + 3) / 4, min_q, max_q);
                const int32_t target_responders = std::clamp(best_e_home + 4, 4, 8);
                const bool understaffed_near_home =
                    (best_urgency >= 0.85f) && ((best_fr_home + hq_recent_15s) < target_responders);

                int32_t active_recap_cnt = 0;
                bool    already_assigned = false;
                int32_t free_slot        = -1;
                for (int32_t q = 0; q < MAX_HOME_RECAP_SQUADS; ++q) {
                    HomeRecapSquadRec& rec = home_recap_squads_[tslot][q];
                    if (rec.squad_id != 0 && rec.expire_tick > now_tick) {
                        ++active_recap_cnt;
                        if (rec.squad_id == real_squad_id) {
                            already_assigned = true;
                            rec.goal_id      = best_threat_g;
                            rec.expire_tick  = now_tick + 900ULL;
                        }
                    } else if (free_slot < 0) {
                        free_slot = q;
                    }
                }

                // 既维持小队级反偷家编制，又在门户旗真实失守且周边+近15s HQ总回防兵力 <4..8 人时兜底补员（防止某小队仅 1 人占槽而其余队友被远端小队复活虹吸导致 30s 无人从 HQ 出兵）
                const bool squad_eligible = already_assigned ||
                                            understaffed_near_home ||
                                            ((active_recap_cnt < want_q) &&
                                             (alive_mates <= 1 || mates_in_home_half > 0 ||
                                              (active_recap_cnt == 0 && best_urgency >= 0.85f)));
                if (squad_eligible) {
                    if (!already_assigned && active_recap_cnt < want_q && free_slot >= 0 && real_squad_id > 0) {
                        home_recap_squads_[tslot][free_slot] =
                            HomeRecapSquadRec{real_squad_id, best_threat_g, now_tick + 900ULL};
                    }
                    target_goal_id       = best_threat_g;
                    is_conq_anti_backcap = true;
                }
            }
        }
    }

    // 统计各活跃旗点 30m/55m 内己方存活人数、65m 内敌军威胁与近 15s 旗级总刷出人数（兼顾已占旗保底驻防与超额侧翼 HQ 分流）
    int32_t goal_friendly_30m[MAX_GOALS]{};
    int32_t goal_friendly_55m[MAX_GOALS]{};
    int32_t goal_enemy_65m[MAX_GOALS]{};
    int32_t goal_recent_15s[MAX_GOALS]{};
    for (int32_t a = 0; a < active_goal_cnt; ++a) {
        const int32_t g = active_goal_ids[a];
        const Vec3& gp  = active_goals[g].pos;
        for (int32_t u = 0; u < unit_cnt; ++u) {
            if (units[u].alive == 0U || units[u].team == 0) continue;
            const float dx = units[u].pos.x - gp.x;
            const float dz = units[u].pos.z - gp.z;
            const float d2 = dx * dx + dz * dz;
            if (units[u].team == team_id) {
                if (d2 <= (55.0f * 55.0f)) {
                    ++goal_friendly_55m[g];
                    if (d2 <= (30.0f * 30.0f)) {
                        ++goal_friendly_30m[g];
                    }
                }
            } else if (d2 <= (65.0f * 65.0f)) {
                ++goal_enemy_65m[g];
            }
        }
        for (int32_t r = 0; r < MAX_RECENT_SPAWNS; ++r) {
            const RecentSpawnRec& rec = recent_spawns_[tslot][r];
            if (rec.sp_ptr == 0ULL || !rec.has_pos || now_tick < rec.tick || (now_tick - rec.tick) > kSpawnWindowTicks) {
                continue;
            }
            const float dx = rec.pos.x - gp.x;
            const float dz = rec.pos.z - gp.z;
            if ((dx * dx + dz * dz) <= (55.0f * 55.0f)) {
                ++goal_recent_15s[g];
            }
        }
    }

    // 若非征服反偷家，则承接 L1Director 为该小队/Bot 分配的战略目标旗
    int32_t l1_squad_goal = -1;
    if (target_goal_id < 0) {
        const int32_t sq_g = l1_.QuerySquadGoal(team_id, real_squad_id);
        if (sq_g >= 0 && sq_g < MAX_GOALS && active_goals[sq_g].valid) {
            l1_squad_goal  = sq_g;
            target_goal_id = sq_g;
        }
    }
    if (target_goal_id < 0 && bot_idx < static_cast<uint32_t>(MAX_BOTS)) {
        const int32_t bg = l1_.GetAssignedGoal(static_cast<int32_t>(bot_idx));
        if (bg >= 0 && bg < MAX_GOALS && active_goals[bg].valid) {
            target_goal_id = bg;
        }
    }
    if (target_goal_id < 0) {
        // 兜底：选一个当前最需要争夺的活跃旗点（优先非己方持有，其次紧急/最近旗点）
        float best_d = 1e9f;
        for (int32_t a = 0; a < active_goal_cnt; ++a) {
            const int32_t g = active_goal_ids[a];
            const GoalInfo& gi = active_goals[g];
            float prio = (gi.owner != team_id) ? 0.0f : (l1_.IsUrgentCapGoal(team_id, g) ? 200.0f : 500.0f);
            if (has_hq) {
                prio += std::hypot(gi.pos.x - hq_centroid.x, gi.pos.z - hq_centroid.z);
            }
            if (prio < best_d) {
                best_d = prio;
                target_goal_id = g;
            }
        }
    }
    if (target_goal_id < 0 || !active_goals[target_goal_id].valid) {
        return 0ULL;
    }

    const int32_t ops_atk_team = l1_.GetAttackerTeam();
    const int32_t ops_def_team = l1_.GetDefenderTeam();

    // 行动攻方复活驻防保底与主攻分流：
    // 1) 护旗小队负责维持已占旗 >=3 人驻防；主攻小队仅在已占旗真实遭敌反推掉点 (<2 人顶防) 或 55m 内彻底无人 (==0) 时应急补位，
    //    绝不因主力推进越过旗杆 30m 就把主攻复活兵全拉回已占旗；
    // 2) 凡非护旗职责的主攻复活兵，若旧目标仍指向安全已占旗（以及护旗小队在已占旗 >=5 人稳固溢流时），一律改派未克敌旗，参与 HQ 侧翼竞价。
    bool ops_atk_garrison_rescue = false;
    if (game_mode == 2 && team_id == ops_atk_team) {
        int32_t rescue_held_g = -1;
        bool    rescue_is_urg = false;
        int32_t worst_score   = -1;
        for (int32_t a = 0; a < active_goal_cnt; ++a) {
            const int32_t g = active_goal_ids[a];
            if (active_goals[g].owner != team_id) continue;
            const bool g_urg   = l1_.IsUrgentCapGoal(team_id, g) || (active_goals[g].progress < 96.0f);
            const bool g_empty = (goal_friendly_55m[g] < 2);
            if (!g_urg && !g_empty) continue;
            const int32_t sc = (g_urg ? 100 : 0) + std::max(0, 3 - goal_friendly_55m[g]) * 15 + goal_enemy_65m[g] * 10;
            if (sc > worst_score) {
                worst_score   = sc;
                rescue_held_g = g;
                rescue_is_urg = g_urg;
            }
        }
        const bool bot_guard_flag = (bot_idx < static_cast<uint32_t>(MAX_BOTS)) &&
                                    l1_.IsOpsGuardBot(static_cast<int32_t>(bot_idx));
        const bool is_guard_role  = (l1_squad_goal >= 0)
                                        ? (active_goals[l1_squad_goal].owner == team_id)
                                        : bot_guard_flag;
        const bool assault_emergency_rescue =
            (rescue_held_g >= 0) &&
            ((rescue_is_urg && goal_friendly_30m[rescue_held_g] < 2) ||
             (goal_friendly_55m[rescue_held_g] == 0));
        if (rescue_held_g >= 0 && (is_guard_role || assault_emergency_rescue)) {
            target_goal_id          = rescue_held_g;
            ops_atk_garrison_rescue = true;
        } else if (active_goals[target_goal_id].owner == team_id &&
                   !l1_.IsUrgentCapGoal(team_id, target_goal_id) &&
                   active_goals[target_goal_id].progress >= 96.0f &&
                   (!is_guard_role || (active_goals[target_goal_id].progress >= 98.0f &&
                                       goal_friendly_55m[target_goal_id] >= 4 &&
                                       goal_enemy_65m[target_goal_id] == 0))) {
            int32_t unheld_ids[MAX_GOALS]{};
            int32_t unheld_n = 0;
            for (int32_t a = 0; a < active_goal_cnt; ++a) {
                const int32_t g = active_goal_ids[a];
                if (active_goals[g].owner != team_id || active_goals[g].progress < 95.0f) {
                    unheld_ids[unheld_n++] = g;
                }
            }
            if (unheld_n > 0) {
                const uint32_t pick_u = (static_cast<uint32_t>(real_squad_id > 0 ? real_squad_id : 0) + bot_idx) %
                                        static_cast<uint32_t>(unheld_n);
                target_goal_id = unheld_ids[pick_u];
            }
        }
    }

    // 实机防全员回老家护栏：当未枚举到己方旗点候选 (flag_cand_cnt == 0) 时，
    // 征服常态（非反偷家）直接透传原生前线旗点；行动模式仅温和按 ~33% 比例分流 HQ，严禁全员强拉回 HQ。
    if (flag_cand_cnt == 0) {
        if (game_mode == 1 && !is_conq_anti_backcap) {
            return 0ULL;
        }
        if (game_mode == 2 && ((bot_idx + static_cast<uint32_t>(now_tick / 150ULL)) % 3U) != 0U) {
            return 0ULL;
        }
    }

    const Vec3& target_pos   = active_goals[target_goal_id].pos;
    const bool target_urgent = l1_.IsUrgentCapGoal(team_id, target_goal_id) ||
                               (active_goals[target_goal_id].owner == team_id &&
                                active_goals[target_goal_id].progress < 75.0f);

    // 7. 统一等效行军秒数代价 C(s | target_goal_id) 评分与升序排序 (§5.3 + 旗级拥堵与敌旗/咽喉拦截感知)
    for (int32_t i = 0; i < cand_cnt; ++i) {
        SpawnCandidateV04& c = cands[i];
        if (IsSpawnBlacklisted(c.sp_ptr, now_tick)) {
            c.eval_cost = 1e9f;
            continue;
        }

        const float dist_sec = std::hypot(c.pos.x - target_pos.x, c.pos.z - target_pos.z) / 6.0f;
        const float load_sec = 3.2f * static_cast<float>(c.recent_15s);
        const float thr_sec  = 12.0f * static_cast<float>(c.enemy_35m) + 3.5f * static_cast<float>(c.enemy_65m);
        const float dot_sec  = 25.0f * static_cast<float>(c.hazard_hit);
        const float jitter   = static_cast<float>((bot_idx * 7U + static_cast<uint32_t>(i) * 3U) & 7U) * 0.05f;

        float bias_sec        = 0.0f;
        float flag_sat_sec    = 0.0f;
        float route_block_sec = 0.0f;

        if (game_mode == 1) {
            if (c.kind == SpawnKind::HqBase) {
                if (!is_conq_anti_backcap && flag_cand_cnt > 0) {
                    bias_sec = 18.33f; // +110m 常态闲置偏置，防非危机期从 HQ 跑马拉松
                } else if (is_conq_anti_backcap && c.enemy_35m == 0) {
                    bias_sec = -5.5f; // 近家门户旗失守反偷家期：优先从安全 HQ 后背包抄，防止连刷 2 人后因 recent_15s 负载翻转回远端前线旗
                }
            }
        } else {
            // 行动模式攻防双阵营多旗分流 + 跨敌旗/咽喉阻截自动绕行老家 HQ 双翼出击
            if (team_id == ops_atk_team) {
                if (c.kind == SpawnKind::CaptureFlag && c.goal_id == target_goal_id &&
                    (ops_atk_garrison_rescue || target_urgent) && c.enemy_35m == 0) {
                    bias_sec = -5.5f; // 已占旗驻军空虚或正遭反推且刷点无贴脸敌军：优先直接降落保旗顶进度
                } else if (c.kind == SpawnKind::HqBase && flag_cand_cnt > 0) {
                    bias_sec = (active_goals[target_goal_id].owner != team_id) ? 0.5f : 1.5f;
                } else if (c.kind == SpawnKind::CaptureFlag &&
                           c.goal_id >= 0 && c.goal_id < MAX_GOALS &&
                           c.goal_id != target_goal_id) {
                    const int32_t extra_fr = std::max(0, goal_friendly_55m[c.goal_id] - 3);
                    flag_sat_sec = std::min(28.0f,
                                            2.2f * static_cast<float>(goal_recent_15s[c.goal_id]) +
                                            1.6f * static_cast<float>(extra_fr));
                }
            } else if (team_id == ops_def_team) {
                if (c.kind == SpawnKind::CaptureFlag && c.goal_id == target_goal_id &&
                    target_urgent && c.enemy_35m == 0) {
                    bias_sec = -6.0f; // 安全直接保点奖励；若 enemy_35m >= 1 或单点扎堆则惩罚立压，自动切 HQ/侧旗包抄
                } else if (c.kind == SpawnKind::HqBase && flag_cand_cnt > 0) {
                    bias_sec = 3.0f;
                }
            } else if (c.kind == SpawnKind::HqBase && flag_cand_cnt > 0) {
                bias_sec = 2.0f;
            }
        }

        // 几何走廊阻截与拥堵惩罚（行动全态 + 征服反偷家态）：
        // 若从远端旗点（如法乌克斯 D/E）前往反夺门户旗 A 途中需横穿敌占旗点（B/C）或敌军封锁走廊，自动抬高远端旗代价，确保整支反偷家梯队稳定从 HQ 出击
        if (game_mode != 1 || is_conq_anti_backcap) {
            const float vx   = target_pos.x - c.pos.x;
            const float vz   = target_pos.z - c.pos.z;
            const float len2 = vx * vx + vz * vz;
            if (len2 > (35.0f * 35.0f)) {
                const float inv_len2 = 1.0f / len2;
                const float inv_len  = std::sqrt(inv_len2);
                for (int32_t a = 0; a < active_goal_cnt; ++a) {
                    const int32_t og = active_goal_ids[a];
                    if (og == target_goal_id || og == c.goal_id) continue;
                    if (active_goals[og].owner == team_id) continue;
                    const float wx     = active_goals[og].pos.x - c.pos.x;
                    const float wz     = active_goals[og].pos.z - c.pos.z;
                    const float t_proj = (wx * vx + wz * vz) * inv_len2;
                    if (t_proj >= 0.15f && t_proj <= 0.85f) {
                        const float d_perp = std::fabs(wx * vz - wz * vx) * inv_len;
                        if (d_perp < 55.0f) {
                            route_block_sec += (1.0f - d_perp / 55.0f) * 16.0f;
                        }
                    }
                }
                int32_t corridor_enemies    = 0;
                int32_t corridor_friendlies = 0;
                for (int32_t u = 0; u < unit_cnt; ++u) {
                    if (units[u].alive == 0U || units[u].team == 0) continue;
                    const float wx     = units[u].pos.x - c.pos.x;
                    const float wz     = units[u].pos.z - c.pos.z;
                    const float t_proj = (wx * vx + wz * vz) * inv_len2;
                    if (units[u].team != team_id) {
                        if (t_proj >= 0.15f && t_proj <= 0.88f) {
                            const float d_perp = std::fabs(wx * vz - wz * vx) * inv_len;
                            if (d_perp <= 30.0f) {
                                ++corridor_enemies;
                            }
                        }
                    } else if (game_mode == 2 &&
                               team_id == ops_atk_team &&
                               c.kind == SpawnKind::CaptureFlag &&
                               c.goal_id != target_goal_id &&
                               active_goals[target_goal_id].owner != team_id) {
                        if (t_proj >= 0.18f && t_proj <= 0.82f) {
                            const float d_perp = std::fabs(wx * vz - wz * vx) * inv_len;
                            if (d_perp <= 26.0f) {
                                ++corridor_friendlies;
                            }
                        }
                    }
                }
                route_block_sec += std::min(16.0f, 3.0f * static_cast<float>(corridor_enemies));
                if (corridor_friendlies > 3) {
                    route_block_sec += std::min(12.0f, 1.5f * static_cast<float>(corridor_friendlies - 3));
                }
            }
        }

        c.eval_cost = dist_sec + load_sec + thr_sec + dot_sec + bias_sec + flag_sat_sec + route_block_sec + jitter;
    }

    std::sort(cands, cands + cand_cnt, [](const SpawnCandidateV04& a, const SpawnCandidateV04& b) {
        return a.eval_cost < b.eval_cost;
    });

    // 8. [安全护栏 3] Gate 6 惰性原生连通性终审 (0x1801570c0 == 0)
    const SpawnCandidateV04* chosen = nullptr;
    for (int32_t i = 0; i < cand_cnt; ++i) {
        if (cands[i].eval_cost >= 1e8f || IsSpawnBlacklisted(cands[i].sp_ptr, now_tick)) {
            continue;
        }
        if (srt->IsSpawnPointReachableAndUnblocked(cands[i].sp_ptr, team_id)) {
            chosen = &cands[i];
            break;
        }
        ++ops_telemetry_.spawn_invalid_guard_rejects;
    }
    if (chosen == nullptr) {
        return 0ULL;
    }

    // 9. 记录 15s 单出口负载均衡、仅征服模式绑定 L1Director 落地意图锁（行动模式移除 45s 复活硬锁）、递增遥测、挂载看门狗
    RecordRecentSpawnChoice(tslot, chosen->sp_ptr, chosen->pos, now_tick);
    if (l1_.IsNavWriteAllowed() && bot_idx < static_cast<uint32_t>(MAX_BOTS)) {
        l1_.LockBotSpawnGoal(bot_idx, target_goal_id, now_tick, 900U);
    }

    const bool overridden = (chosen->sp_ptr != native_sp);
    if (overridden) {
        if (chosen->kind == SpawnKind::HqBase) {
            ++ops_telemetry_.spawn_hq_overrides;
            if (game_mode == 1 && is_conq_anti_backcap) {
                ++ops_telemetry_.spawn_conq_anti_backcap_hits;
            } else if (game_mode == 2) {
                ++ops_telemetry_.spawn_ops_hq_flank_hits;
            }
        } else if (chosen->kind == SpawnKind::CaptureFlag) {
            ++ops_telemetry_.spawn_flag_overrides;
        }
    }

    if (!overridden) {
        return 0ULL; // 与原生所选一致，无需改写寄存器
    }

    wd.last_override_sp   = chosen->sp_ptr;
    wd.last_override_tick = now_tick;
    wd.epoch_at_override  = cur_epoch;
    return chosen->sp_ptr;
}

int32_t BrainCore::OnSelectSpawn(int32_t bot_idx,
                                 int32_t team,
                                 const uintptr_t* candidates,
                                 int32_t count) noexcept {
    if (shared_.enable == 0U || rt_ == nullptr || !IsValidUserPtr(candidates) || count <= 1 || count > 128) {
        return -1;
    }
    const int32_t tslot = (team == 1) ? 0 : ((team == 2) ? 1 : -1);
    if (tslot < 0) {
        return -1;
    }

    const uint64_t now_tick = rt_->GetNowTick();
    constexpr uint64_t kSpawnWindowTicks = 450ULL; // 15s 负载均衡窗口

    const int32_t bot_cnt = l1_.GetCachedBotCount();
    int32_t best_k    = -1;
    float   best_cost = 1e9f;
    Vec3    best_pos{};
    bool    best_has_pos = false;

    for (int32_t k = 0; k < count; ++k) {
        const uintptr_t sp = candidates[k];
        if (!IsValidUserPtr(sp)) {
            continue;
        }

        // 读取 ServerCapturePointSpawnEntity 世界坐标: *(Vec3*)(*(uintptr_t*)(sp + 0x08) + 0x78)
        Vec3 sp_pos{};
        bool has_pos = false;
        const uintptr_t data_ptr = rt_->SafeReadPtr64(sp + 0x08ULL);
        if (IsValidUserPtr(data_ptr)) {
            const float sx = rt_->SafeReadF32(data_ptr + 0x78ULL);
            const float sy = rt_->SafeReadF32(data_ptr + 0x7CULL);
            const float sz = rt_->SafeReadF32(data_ptr + 0x80ULL);
            if (std::isfinite(sx) && std::isfinite(sy) && std::isfinite(sz) &&
                (std::fabs(sx) > 0.5f || std::fabs(sz) > 0.5f)) {
                sp_pos  = Vec3{sx, sy, sz};
                has_pos = true;
            }
        }

        // 1. 统计最近 15s 该复活点（或 25m 内同旗点）已被选中的次数 -> 强力均摊负载，消除单出口扎堆！
        int32_t recent_hits = 0;
        for (int32_t r = 0; r < MAX_RECENT_SPAWNS; ++r) {
            const RecentSpawnRec& rec = recent_spawns_[tslot][r];
            if (rec.sp_ptr == 0ULL || now_tick < rec.tick || (now_tick - rec.tick) > kSpawnWindowTicks) {
                continue;
            }
            bool same_zone = (rec.sp_ptr == sp);
            if (!same_zone && has_pos && rec.has_pos) {
                const float dx = sp_pos.x - rec.pos.x;
                const float dz = sp_pos.z - rec.pos.z;
                if ((dx * dx + dz * dz) <= (25.0f * 25.0f)) {
                    same_zone = true;
                }
            }
            if (same_zone) {
                ++recent_hits;
            }
        }

        // 2. 统计 35m 内存活敌军数量（避免在敌人枪口下白给复活）
        int32_t enemy_near = 0;
        if (has_pos) {
            for (int32_t j = 0; j < bot_cnt; ++j) {
                const BotSnapshot& eb = l1_.GetCachedBot(j);
                if (!eb.valid || !eb.alive || eb.team == 0 || eb.team == team) {
                    continue;
                }
                const float dx = eb.pos.x - sp_pos.x;
                const float dz = eb.pos.z - sp_pos.z;
                if ((dx * dx + dz * dz) <= (35.0f * 35.0f)) {
                    ++enemy_near;
                }
            }
        }

        // 综合代价：负载均衡主导 (+14/次) + 敌情安全 (+50/敌) + 轻微确定性轮转扰动
        float cost = static_cast<float>(recent_hits) * 14.0f +
                     static_cast<float>(enemy_near) * 50.0f +
                     static_cast<float>((bot_idx * 7 + k * 3) & 7) * 0.25f;

        if (cost < best_cost) {
            best_cost    = cost;
            best_k       = k;
            best_pos     = sp_pos;
            best_has_pos = has_pos;
        }
    }

    if (best_k >= 0) {
        const int32_t cur = recent_spawn_cursor_[tslot];
        recent_spawns_[tslot][cur] = RecentSpawnRec{candidates[best_k], best_pos, best_has_pos, now_tick};
        recent_spawn_cursor_[tslot] = (cur + 1) % MAX_RECENT_SPAWNS;
    }
    return best_k;
}

namespace {

inline char ToLowerAscii(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

bool ContainsInsensitive(const char* haystack, const char* needle) noexcept {
    if (haystack == nullptr || needle == nullptr || needle[0] == '\0') {
        return false;
    }
    for (size_t i = 0; haystack[i] != '\0'; ++i) {
        size_t j = 0;
        while (needle[j] != '\0' && haystack[i + j] != '\0' &&
               ToLowerAscii(haystack[i + j]) == ToLowerAscii(needle[j])) {
            ++j;
        }
        if (needle[j] == '\0') {
            return true;
        }
    }
    return false;
}

bool SafeReadCandidateAssetName(const uintptr_t* candidates,
                                int32_t index,
                                char* out_buf,
                                size_t out_cap) noexcept {
    if (!IsValidUserPtr(candidates) || out_buf == nullptr || out_cap == 0U || index < 0) {
        return false;
    }
    out_buf[0] = '\0';
#if defined(_MSC_VER)
    __try {
        const uintptr_t asset_ptr = candidates[index];
        if (!IsValidUserPtr(asset_ptr)) {
            return false;
        }
        const uintptr_t str_ptr = *reinterpret_cast<const uintptr_t*>(asset_ptr + OFF_ASSET_NAME_PTR);
        if (!IsValidUserPtr(str_ptr)) {
            return false;
        }
        const char* src = reinterpret_cast<const char*>(str_ptr);
        size_t n = 0U;
        while (n + 1U < out_cap) {
            const char ch = src[n];
            out_buf[n] = ch;
            if (ch == '\0') {
                return n > 0U;
            }
            ++n;
        }
        out_buf[out_cap - 1U] = '\0';
        return n > 0U;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_buf[0] = '\0';
        return false;
    }
#else
    const uintptr_t asset_ptr = candidates[index];
    if (!IsValidUserPtr(asset_ptr)) {
        return false;
    }
    const uintptr_t str_ptr = *reinterpret_cast<const uintptr_t*>(asset_ptr + OFF_ASSET_NAME_PTR);
    if (!IsValidUserPtr(str_ptr)) {
        return false;
    }
    const char* src = reinterpret_cast<const char*>(str_ptr);
    size_t n = 0U;
    while (n + 1U < out_cap) {
        const char ch = src[n];
        out_buf[n] = ch;
        if (ch == '\0') {
            return n > 0U;
        }
        ++n;
    }
    out_buf[out_cap - 1U] = '\0';
    return n > 0U;
#endif
}

bool IsNativeExcludedLoadoutAsset(const char* name) noexcept {
    if (name == nullptr || name[0] == '\0') {
        return true;
    }
    return ContainsInsensitive(name, "/No") || ContainsInsensitive(name, "DUMMY");
}

bool IsWeakOrMemePrimaryWeapon(const char* name) noexcept {
    static constexpr const char* kWeakKeywords[] = {
        "Pieper",
        "C93",
        "Kolibri",
        "M1917Patrol",
        "Mauser1917Trench",
        "MauserC96AutoPistol",
        "C96Carbine",
        "LugerArtillery",
        "FrommerStopAuto",
        "SawnOffShotgun",
        "M1911_Stock",
        "M1911Extended",
        "FN1903stock",
        "FN1903Extended",
        "Pedersen",
        "Vetterli",
    };
    for (const char* kw : kWeakKeywords) {
        if (ContainsInsensitive(name, kw)) {
            return true;
        }
    }
    return false;
}

bool IsTier1PrimaryWeapon(int32_t bot_class, const char* name) noexcept {
    static constexpr const char* kAssaultTier1[] = {
        "MaximSMG",
        "SMG08",
        "Hellriegel",
        "M1919Thompson",
        "Annihilator",
        "BerettaM1918",
        "Automatico",
        "Ribeyrolles",
        "MP18",
    };
    static constexpr const char* kMedicTier1[] = {
        "Fedorov",
        "WinchesterM1907",
        "M1907",
        "FarquharHill",
        "BSAHowell",
        "Howell",
        "MauserSL1916",
        "Selbstlader1916",
        "Mondragon",
        "ExtendedMag",
        "RSC1917",
    };
    static constexpr const char* kSupportTier1[] = {
        "MG0818",
        "lMG08",
        "BrowningM1917",
        "Parabellum",
        "BARM1918",
        "LewisMG",
        "MadsenMG",
        "Chauchat",
        "Bergmann1915",
        "WinchesterBurton",
        "Burton",
    };
    static constexpr const char* kScoutTier1[] = {
        "LeeEnfieldSMLE",
        "SMLE",
        "Gewehr98",
        "RossMkIII",
        "Type38Arisaka",
        "Arisaka",
        "SteyrManM1895",
        "GewehrM95",
        "Enfield1917",
        "Lebel1886",
        "SpringfieldM1903",
    };

    switch (bot_class) {
        case 0:
            for (const char* kw : kAssaultTier1) {
                if (ContainsInsensitive(name, kw)) return true;
            }
            return false;
        case 1:
            for (const char* kw : kMedicTier1) {
                if (ContainsInsensitive(name, kw)) return true;
            }
            return false;
        case 2:
            for (const char* kw : kSupportTier1) {
                if (ContainsInsensitive(name, kw)) return true;
            }
            return false;
        case 3:
            for (const char* kw : kScoutTier1) {
                if (ContainsInsensitive(name, kw)) return true;
            }
            return false;
        default:
            return false;
    }
}

uint64_t SplitMix64Loadout(uint64_t x) noexcept {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

} // namespace

int32_t BrainCore::OnSelectLoadout(int32_t bot_idx,
                                   int32_t slot,
                                   int32_t bot_class,
                                   const uintptr_t* candidates,
                                   int32_t count) noexcept {
    // 1. 公共入口护栏
    if (shared_.enable == 0U || bot_class < 0 || bot_class > 3) {
        return -1;
    }
    if (bot_idx < 0 || bot_idx >= MAX_BOTS || !IsValidUserPtr(candidates) || count <= 0) {
        return -1;
    }
    if (count > 256) {
        count = 256;
    }

    // 1b. Stage 2+ Hook M: Slot 6 烟雾弹按地图紧凑度自适应配装（红蓝队 1:1 均衡）
    //     紧凑小图 (要塞 median_nn<=95m): 45/30/20/15；中图 (95..155m): 65/40/35/20；大图 (>155m): 80/50/50/30
    if (slot == 6) {
        if ((shared_.phase2_flags & kPhase2FlagCustomSmoke) == 0U) {
            return -1;
        }
        float map_nn = 160.0f; // 默认大图（兼容未缓存旗点的离线单测）
        const bool ops_loadout_mode = (shared_.ops_mode_active != 0U) || l1_.IsOperationsMode();
        const uint64_t ops_act_mask_lo = ops_loadout_mode ? l1_.GetOpsActiveGoalMask() : 0ULL;
        const int32_t gcnt = l1_.GetCachedGoalCount();
        if (gcnt >= 2) {
            Vec3 pts[MAX_GOALS]{};
            int32_t vn = 0;
            for (int32_t g = 0; g < gcnt && g < MAX_GOALS; ++g) {
                if (ops_loadout_mode && ops_act_mask_lo != 0ULL &&
                    ((ops_act_mask_lo >> static_cast<uint32_t>(g)) & 1ULL) == 0ULL) {
                    continue;
                }
                const GoalInfo& gi = l1_.GetCachedGoal(g);
                if (gi.valid && std::isfinite(gi.pos.x) && std::isfinite(gi.pos.z)) {
                    pts[vn++] = gi.pos;
                }
            }
            if (vn >= 2) {
                float nn[MAX_GOALS]{};
                for (int32_t i = 0; i < vn; ++i) {
                    float best = 1e9f;
                    for (int32_t j = 0; j < vn; ++j) {
                        if (i == j) continue;
                        const float d = std::hypot(pts[i].x - pts[j].x, pts[i].z - pts[j].z);
                        if (d > 1.0f && d < best) best = d;
                    }
                    nn[i] = (best < 1e8f) ? best : 160.0f;
                }
                std::sort(nn, nn + vn);
                map_nn = nn[vn / 2];
            }
        }
        const int32_t team_slot = bot_idx / 2;
        const int32_t bucket = (team_slot * 37 + bot_class * 19 + 11) % 100;
        int32_t smoke_pct = 30;
        int32_t bot_team = l1_.GetCachedBot(bot_idx).team;
        if (bot_team <= 0 && rt_ != nullptr) {
            BotSnapshot tmp_bs{};
            uint64_t dummy_sk = 0ULL;
            if (rt_->ReadBotSnapshot(bot_idx, tmp_bs, dummy_sk) && tmp_bs.valid) {
                bot_team = tmp_bs.team;
            }
        }
        const bool ops_atk_loadout = (shared_.ops_mode_active != 0U) &&
                                     (shared_.ops_attacker_team > 0) &&
                                     (bot_team == shared_.ops_attacker_team);
        if (ops_atk_loadout) {
            // 行动攻方强烟幕+杀伤均衡配装率: 医疗 100% / 突击 25% / 支援 0% (100% 保留杀伤雷) / 侦察 25%
            smoke_pct = (bot_class == 1) ? 100 : ((bot_class == 0) ? 25 : ((bot_class == 2) ? 0 : 25));
        } else if (map_nn <= 95.0f) {
            smoke_pct = (bot_class == 0) ? 45 : ((bot_class == 1) ? 30 : ((bot_class == 2) ? 20 : 15));
        } else if (map_nn <= 155.0f) {
            smoke_pct = (bot_class == 0) ? 65 : ((bot_class == 1) ? 40 : ((bot_class == 2) ? 35 : 20));
        } else {
            smoke_pct = (bot_class == 0) ? 80 : ((bot_class == 1 || bot_class == 2) ? 50 : 30);
        }
        const uint8_t sd_raw = shared_.smoke_density_pct;
        if (sd_raw == 255U) {
            smoke_pct = 0; // 显式 0% 禁烟
        } else if (sd_raw >= 1U && sd_raw <= 200U) {
            smoke_pct = (smoke_pct * static_cast<int32_t>(sd_raw) + 50) / 100;
            if (smoke_pct > 100) {
                smoke_pct = 100;
            }
        }
        if (bucket >= smoke_pct) {
            return -1; // 保留破片/燃烧/毒气多样性
        }
        char name_buf[192];
        for (int32_t i = 0; i < count; ++i) {
            if (!SafeReadCandidateAssetName(candidates, i, name_buf, sizeof(name_buf))) {
                continue;
            }
            for (int k = 0; name_buf[k] != '\0'; ++k) {
                const char c0 = (name_buf[k] >= 'A' && name_buf[k] <= 'Z') ? static_cast<char>(name_buf[k] + 32) : name_buf[k];
                if (c0 == 's') {
                    const char c1 = (name_buf[k + 1] >= 'A' && name_buf[k + 1] <= 'Z') ? static_cast<char>(name_buf[k + 1] + 32) : name_buf[k + 1];
                    const char c2 = (name_buf[k + 2] >= 'A' && name_buf[k + 2] <= 'Z') ? static_cast<char>(name_buf[k + 2] + 32) : name_buf[k + 2];
                    const char c3 = (name_buf[k + 3] >= 'A' && name_buf[k + 3] <= 'Z') ? static_cast<char>(name_buf[k + 3] + 32) : name_buf[k + 3];
                    const char c4 = (name_buf[k + 4] >= 'A' && name_buf[k + 4] <= 'Z') ? static_cast<char>(name_buf[k + 4] + 32) : name_buf[k + 4];
                    if (c1 == 'm' && c2 == 'o' && c3 == 'k' && c4 == 'e') {
                        return i;
                    }
                }
            }
        }
        return -1;
    }

    // 1c. S6-2 Hook M: Slot 2 / Slot 5 配备规则过滤（纯内存零改盘：extra_rules_flags @ +0x6A2，与 phase2_flags 零撞车）
    if (slot == 2 || slot == 5) {
        const uint16_t gadget_mask =
            kExtraRuleDisableFlashFlare | kExtraRuleDisableTripwire |
            kExtraRuleDisableMortar | kExtraRulePreferAmmoCrate;
        const uint16_t er = shared_.extra_rules_flags;
        if ((er & gadget_mask) == 0U) {
            return -1;
        }
        const bool ban_flash   = (er & kExtraRuleDisableFlashFlare) != 0U;
        const bool ban_trip    = (er & kExtraRuleDisableTripwire) != 0U;
        const bool ban_mortar  = (er & kExtraRuleDisableMortar) != 0U;
        // 支援优先弹药箱仅强制于主装备槽 slot == 2，避免 slot 2 & slot 5 重复带两个弹药箱覆盖副装备
        const bool pref_ammo   = (bot_class == 2) && (slot == 2) && ((er & kExtraRulePreferAmmoCrate) != 0U);

        auto contains_ci = [](const char* hay, const char* needle) -> bool {
            if (hay == nullptr || needle == nullptr || needle[0] == '\0') return false;
            for (int i = 0; hay[i] != '\0'; ++i) {
                int j = 0;
                while (needle[j] != '\0' && hay[i + j] != '\0') {
                    char a = hay[i + j];
                    char b = needle[j];
                    if (a >= 'A' && a <= 'Z') a = static_cast<char>(a + 32);
                    if (b >= 'A' && b <= 'Z') b = static_cast<char>(b + 32);
                    if (a != b) break;
                    ++j;
                }
                if (needle[j] == '\0') return true;
            }
            return false;
        };

        int32_t ammo_idx = -1;
        int32_t allowed[64];
        int32_t allowed_cnt = 0;
        bool any_banned = false;
        char name_buf[192];
        for (int32_t i = 0; i < count; ++i) {
            if (!SafeReadCandidateAssetName(candidates, i, name_buf, sizeof(name_buf))) {
                if (allowed_cnt < 64) allowed[allowed_cnt++] = i;
                continue;
            }
            if (pref_ammo && ammo_idx < 0 && contains_ci(name_buf, "ammocrate")) {
                ammo_idx = i;
            }
            const bool is_banned =
                (ban_flash && contains_ci(name_buf, "flaregun_flash")) ||
                (ban_trip && contains_ci(name_buf, "tripwire")) ||
                (ban_mortar && contains_ci(name_buf, "mortar"));
            if (is_banned) {
                any_banned = true;
            } else if (allowed_cnt < 64) {
                allowed[allowed_cnt++] = i;
            }
        }
        if (pref_ammo && ammo_idx >= 0) {
            return ammo_idx;
        }
        if (any_banned && allowed_cnt > 0) {
            const uint32_t h = static_cast<uint32_t>(bot_idx * 31 + slot * 17 + count * 13);
            return allowed[h % static_cast<uint32_t>(allowed_cnt)];
        }
        return -1;
    }

    // 主武器分级配枪（仅 slot == 0 且开启 bit14 时生效）
    if (slot != 0 || (shared_.phase2_flags & kPhase2FlagRankWeaponTier) == 0U) {
        return -1;
    }

    // 2. 按预设确定性等级分层（避免首帧复活早于 Hook A SyncBotRanksForPreset 时等级错位）
    int32_t bot_cnt = (rt_ != nullptr) ? rt_->GetBotCount() : 63;
    if (bot_cnt <= 0 || bot_cnt > MAX_BOTS) {
        bot_cnt = 63;
    }
    int32_t rank = (rt_ != nullptr) ? rt_->ReadBotRank(bot_idx) : 0;
    if (rank < BOT_RANK_MIN || rank > BOT_RANK_MAX) {
        rank = ComputePresetBotRank(shared_.difficulty_preset, bot_idx, bot_cnt);
    }

    constexpr int32_t kHighRankThreshold = 70;
    constexpr int32_t kMidRankThreshold  = 45;

    // Aim Batch C-2 (§3.2 C-2 #1): 移除 <45 级新兵突击 T1 武器豁免，全兵种 <45 级统一返回 -1 使用原版基础枪池
    if (rank < kMidRankThreshold) {
        return -1;
    }

    // 3. SEH 安全遍历候选数组，构建 Tier 1 强势池与非弱枪常规池 (0 堆分配)
    int32_t tier1_indices[256];
    int32_t safe_indices[256];
    int32_t tier1_cnt = 0;
    int32_t safe_cnt  = 0;

    char name_buf[192];
    for (int32_t i = 0; i < count; ++i) {
        if (!SafeReadCandidateAssetName(candidates, i, name_buf, sizeof(name_buf))) {
            continue;
        }
        if (IsNativeExcludedLoadoutAsset(name_buf)) {
            continue;
        }
        if (IsWeakOrMemePrimaryWeapon(name_buf)) {
            continue;
        }
        safe_indices[safe_cnt++] = i;
        if ((rank >= kHighRankThreshold || bot_class == 0) && IsTier1PrimaryWeapon(bot_class, name_buf)) {
            tier1_indices[tier1_cnt++] = i;
        }
    }

    const uint64_t now_tick = (rt_ != nullptr) ? rt_->GetNowTick() : cached_now_tick_;
    const uint64_t seed = (static_cast<uint64_t>(bot_idx) << 32) ^
                          (static_cast<uint64_t>(bot_class) << 24) ^
                          (static_cast<uint64_t>(count) << 16) ^
                          (now_tick * 0x9E3779B97F4A7C15ULL) ^
                          static_cast<uint64_t>(shared_.difficulty_preset);
    const uint64_t h = SplitMix64Loadout(seed);

    // 4. 三层兜底：Layer 1 (高段 T0/T1 强势池 + 中等级突击 75% 强势 SMG 防弱喷稀释) -> Layer 2 (常规池) -> Layer 3 (-1 透传原版)
    if (rank >= kHighRankThreshold && tier1_cnt > 0) {
        return tier1_indices[static_cast<int32_t>(h % static_cast<uint64_t>(tier1_cnt))];
    }
    if (bot_class == 0 && tier1_cnt > 0 && ((h >> 8) % 100ULL) < 75ULL) {
        return tier1_indices[static_cast<int32_t>(h % static_cast<uint64_t>(tier1_cnt))];
    }
    if (safe_cnt > 0) {
        return safe_indices[static_cast<int32_t>(h % static_cast<uint64_t>(safe_cnt))];
    }
    return -1;
}

BrainCore& GetBrainCore() noexcept {
    static BrainCore instance;
    return instance;
}

int32_t BrainCore::OnPlayerSupplyEval(void* target_player, uint32_t kind, void* target_soldier) noexcept {
    return p1_team_supply_.OnPlayerSupplyEval(
        target_player, kind, target_soldier, live_rt_.GetBf1BotBase(), shared_.enable != 0U);
}

void BrainCore::OnPlayerSupplyBegin(void* task_ptr, uint32_t bot_index) noexcept {
    p1_team_supply_.OnPlayerSupplyBegin(
        task_ptr, bot_index, live_rt_.GetBf1BotBase(), shared_.enable != 0U);
}

void BrainCore::OnP1TeamFrame(uintptr_t bf1bot_base) noexcept {
    // 按帧去重：Hook A (OnFrameTick) 已递增 shared_.frame_ticks；主机模式下 Hook A 与 Hook R 同帧调用仅执行 1 次，
    // 独立服务器模式下 Hook R 被跳过时由 Hook A 兜底 30Hz 稳定驱动！
    const uint64_t fkey = shared_.frame_ticks;
    if (fkey != 0ULL && fkey == last_p1_frame_tick_) {
        return;
    }
    if (fkey != 0ULL) {
        last_p1_frame_tick_ = fkey;
    }
    const uintptr_t base = (bf1bot_base != 0ULL) ? bf1bot_base : live_rt_.GetBf1BotBase();
    const bool seat_yield_on = (shared_.extra_rules_flags & kExtraRuleDisableSeatPriority) == 0U;
    p1_team_supply_.OnP1TeamFrame(base, shared_.enable != 0U, seat_yield_on);
}

uint32_t BrainCore::OnP1BotCap(uint32_t orig_r12d, uint32_t max_cap_ecx, uintptr_t bf1bot_base) noexcept {
    const uintptr_t base = (bf1bot_base != 0ULL) ? bf1bot_base : live_rt_.GetBf1BotBase();
    uint32_t eff_cap = orig_r12d;
    // 当全局 Bot 数量热控制开启 (1..255，256 人满服) 且未检测到局内 !setbot 覆盖时：
    // 每帧直接覆写 eff_cap = min(desired, max_cap_ecx)，与 OnFrameTick 双保险抵抗 bf1bot 每 30t 轮询覆盖！
    if (shared_.enable != 0U && shared_.global_bot_count >= 1U) {
        const uint32_t desired = static_cast<uint32_t>(shared_.global_bot_count);
        if (desired != last_global_bot_count_ && rt_ != &live_rt_) {
            in_match_setbot_override_ = 0xFFFFFFFFU;
            last_global_bot_count_    = static_cast<uint8_t>(desired);
        }
        if (in_match_setbot_override_ == 0xFFFFFFFFU) {
            if (rt_ != &live_rt_ && orig_r12d != desired) {
                if (native_cap_baseline_ == 0xFFFFFFFFU) {
                    native_cap_baseline_ = orig_r12d;
                }
                if (orig_r12d != native_cap_baseline_) {
                    in_match_setbot_override_ = orig_r12d;
                    native_cap_baseline_      = orig_r12d;
                }
            }
            if (in_match_setbot_override_ == 0xFFFFFFFFU) {
                eff_cap = (max_cap_ecx > 0U && desired > max_cap_ecx) ? max_cap_ecx : desired;
                // 同步确保 RVA_NATIVE_BOT_CAP 非零，消除同帧 +0e9347 -> +0e99ad 轮询窗口导致跳过 InitBotSystem
                if (rt_ == &live_rt_ && IsValidUserPtr(base) && Abi().rva_native_bot_cap != 0ULL) {
                    const uintptr_t d8_base = base;
                    auto* cap_ptr = reinterpret_cast<volatile uint32_t*>(d8_base + Abi().rva_native_bot_cap);
                    if (*cap_ptr != desired && (native_cap_baseline_ == 0xFFFFFFFFU || *cap_ptr == native_cap_baseline_ || *cap_ptr == 0U)) {
                        *cap_ptr              = desired;
                        last_written_bot_cap_ = desired;
                    }
                }
            }
        }
    }
    return p1_team_supply_.OnP1BotCap(eff_cap, max_cap_ecx, base, shared_.enable != 0U);
}

uint8_t BrainCore::OnP1SwitchCapture(void* r15_ctx, void* msg_ptr, void* out_buf, uint8_t orig_ret, uintptr_t bf1bot_base) noexcept {
    const uintptr_t base = (bf1bot_base != 0ULL) ? bf1bot_base : live_rt_.GetBf1BotBase();
    return p1_team_supply_.OnP1SwitchCapture(r15_ctx, msg_ptr, out_buf, orig_ret, base, shared_.enable != 0U);
}

void BrainCore::OnP1SwitchConfirm(void* out_buf, uintptr_t bf1bot_base) noexcept {
    const uintptr_t base = (bf1bot_base != 0ULL) ? bf1bot_base : live_rt_.GetBf1BotBase();
    p1_team_supply_.OnP1SwitchConfirm(out_buf, base, shared_.enable != 0U);
}

#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
void SanitizeBf1ConsoleBannerImpl() noexcept {
    // 1. 将控制台窗口标题从 "Blue Archive" 改为 "BF1"
    ::SetConsoleTitleW(L"BF1");

    HANDLE hOut = ::GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == nullptr || hOut == INVALID_HANDLE_VALUE) {
        return;
    }
    CONSOLE_SCREEN_BUFFER_INFO csbi{};
    if (!::GetConsoleScreenBufferInfo(hOut, &csbi)) {
        return;
    }
    const SHORT width = csbi.dwSize.X;
    if (width <= 0 || width > 512) {
        return;
    }
    SHORT scan_rows = static_cast<SHORT>(csbi.dwCursorPosition.Y + 1);
    if (scan_rows < 1) scan_rows = 1;
    if (scan_rows > 32) scan_rows = 32;

    wchar_t line_buf[516]{};
    wchar_t out_lines[40][516]{};
    int out_cnt = 0;
    bool inserted_credit = false;

    for (SHORT row = 0; row < scan_rows && out_cnt < 36; ++row) {
        COORD coord{0, row};
        DWORD chars_read = 0;
        if (!::ReadConsoleOutputCharacterW(hOut, line_buf, static_cast<DWORD>(width), coord, &chars_read)) {
            continue;
        }
        int len = static_cast<int>(chars_read);
        if (len > 512) len = 512;
        while (len > 0 && (line_buf[len - 1] == L' ' || line_buf[len - 1] == L'\0')) {
            --len;
        }
        line_buf[len] = L'\0';
        if (len == 0) {
            continue;
        }
        // 跳过原版不文明行 ("厨房问EA的妈要几成熟")
        if (std::wcsstr(line_buf, L"\u53a8\u623f\u95eeEA") != nullptr ||
            std::wcsstr(line_buf, L"EA\u7684\u5988") != nullptr) {
            continue;
        }
        // 若已插入过署名则避免重复
        if (std::wcsstr(line_buf, L"BF1 BOT AI Brain By:Icarusky") != nullptr) {
            inserted_credit = true;
        }
        auto copy_wstr = [](wchar_t* dst, const wchar_t* src, int max_chars) noexcept {
            int k = 0;
            for (; k < max_chars && src[k] != L'\0'; ++k) {
                dst[k] = src[k];
            }
            dst[k] = L'\0';
        };
        copy_wstr(out_lines[out_cnt], line_buf, 512);
        ++out_cnt;

        if (!inserted_credit && std::wcsstr(line_buf, L"misaka@ea.sb") != nullptr && out_cnt + 2 <= 38) {
            copy_wstr(out_lines[out_cnt++], L"BF1 BOT AI Brain By:Icarusky", 512);
            copy_wstr(out_lines[out_cnt++], L"https://space.bilibili.com/443252055", 512);
            inserted_credit = true;
        }
    }

    if (out_cnt <= 0) {
        return;
    }

    // 清空原前 scan_rows+4 行并从 (0,0) 整洁重写
    const SHORT clear_rows = static_cast<SHORT>((scan_rows + 4 < csbi.dwSize.Y) ? (scan_rows + 4) : csbi.dwSize.Y);
    const DWORD clear_cells = static_cast<DWORD>(width) * static_cast<DWORD>(clear_rows);
    COORD origin{0, 0};
    DWORD written = 0;
    ::FillConsoleOutputCharacterW(hOut, L' ', clear_cells, origin, &written);
    ::FillConsoleOutputAttribute(hOut, csbi.wAttributes, clear_cells, origin, &written);
    ::SetConsoleCursorPosition(hOut, origin);

    for (int i = 0; i < out_cnt; ++i) {
        const DWORD n = static_cast<DWORD>(std::wcslen(out_lines[i]));
        if (n > 0) {
            ::WriteConsoleW(hOut, out_lines[i], n, &written, nullptr);
        }
        ::WriteConsoleW(hOut, L"\r\n", 2, &written, nullptr);
    }
}

void SanitizeBf1ConsoleBannerOnce() noexcept {
    static std::atomic<bool> done{false};
    bool expected = false;
    if (!done.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
    }
    __try {
        SanitizeBf1ConsoleBannerImpl();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
#endif

void BrainCore::RecordHookPerf(int32_t hook_id, uint64_t dt_qpc) noexcept {
    if (hook_id == 0) {
        if (perf_.cur_frame_ticks > 0ULL && perf_.frame_us_cnt < 900U) {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
            static uint64_t s_qpc_freq = 0ULL;
            if (s_qpc_freq == 0ULL) {
                LARGE_INTEGER f{};
                if (QueryPerformanceFrequency(&f) && f.QuadPart > 0) {
                    s_qpc_freq = static_cast<uint64_t>(f.QuadPart);
                }
            }
            if (s_qpc_freq > 0ULL) {
                const uint32_t us = static_cast<uint32_t>((perf_.cur_frame_ticks * 1000000ULL) / s_qpc_freq);
                perf_.frame_us_ring[perf_.frame_us_cnt++] = us;
                if (us > perf_.frame_max_us) {
                    perf_.frame_max_us = us;
                }
            }
#endif
        }
        perf_.cur_frame_ticks = dt_qpc;
        perf_.a_ticks += dt_qpc;
        ++perf_.a_calls;
        return;
    }
    perf_.cur_frame_ticks += dt_qpc;
    switch (hook_id) {
        case 1: perf_.b_ticks += dt_qpc; ++perf_.b_calls; break;
        case 2: perf_.d_ticks += dt_qpc; ++perf_.d_calls; break;
        case 3: perf_.e_ticks += dt_qpc; ++perf_.e_calls; break;
        case 4: perf_.l_ticks += dt_qpc; ++perf_.l_calls; break;
        default: break;
    }
}

void BrainCore::MaybeFlushPerfLog(uint64_t frame_ticks) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    if (frame_ticks == 0ULL || (frame_ticks % 900ULL) != 0ULL) {
        return;
    }
    LARGE_INTEGER freq{};
    if (!QueryPerformanceFrequency(&freq) || freq.QuadPart <= 0) {
        return;
    }
    const double us_scale = 1000000.0 / static_cast<double>(freq.QuadPart);
    const uint64_t a_us = static_cast<uint64_t>(static_cast<double>(perf_.a_ticks) * us_scale);
    const uint64_t b_us = static_cast<uint64_t>(static_cast<double>(perf_.b_ticks) * us_scale);
    const uint64_t d_us = static_cast<uint64_t>(static_cast<double>(perf_.d_ticks) * us_scale);
    const uint64_t e_us = static_cast<uint64_t>(static_cast<double>(perf_.e_ticks) * us_scale);
    const uint64_t l_us = static_cast<uint64_t>(static_cast<double>(perf_.l_ticks) * us_scale);
    uint32_t f_avg = 0U;
    uint32_t f_p99 = 0U;
    const uint32_t f_max = perf_.frame_max_us;
    if (perf_.frame_us_cnt > 0U) {
        uint64_t sum = 0ULL;
        for (uint32_t i = 0U; i < perf_.frame_us_cnt; ++i) {
            sum += perf_.frame_us_ring[i];
        }
        f_avg = static_cast<uint32_t>(sum / perf_.frame_us_cnt);
        std::sort(perf_.frame_us_ring, perf_.frame_us_ring + perf_.frame_us_cnt);
        const uint32_t p99_idx = (perf_.frame_us_cnt * 99U) / 100U;
        f_p99 = perf_.frame_us_ring[(p99_idx < perf_.frame_us_cnt) ? p99_idx : (perf_.frame_us_cnt - 1U)];
    }
    const uint64_t b_rays = perf_.b_rays + phase2_.ConsumeRayCallsWindow() + l3_.ConsumeRayCallsWindow();
    const uint64_t e_rays = combat_.ConsumeRayCallsWindow();
    const uint64_t l_rays = targeting_.ConsumeRayCallsWindow();
    const uint64_t o_full = path_budget_.win_full_cnt;
    const uint64_t o_red  = path_budget_.win_reduced_cnt;
    path_budget_.win_full_cnt    = 0ULL;
    path_budget_.win_reduced_cnt = 0ULL;
    char line[512]{};
    std::snprintf(
        line, sizeof(line),
        "brain_perf tick=%llu a=%lluus(%llu) b=%lluus(%llu) d=%lluus(%llu) e=%lluus(%llu) l=%lluus(%llu) b_rays=%llu e_rays=%llu l_rays=%llu o_full=%llu o_red=%llu frame_avg=%uus frame_p99=%uus frame_max=%uus slots=%d dots=%d seh=%llu w_lo=%llu w_mid=%llu w_hi=%llu w_boost=%llu",
        static_cast<unsigned long long>(frame_ticks),
        static_cast<unsigned long long>(a_us), static_cast<unsigned long long>(perf_.a_calls),
        static_cast<unsigned long long>(b_us), static_cast<unsigned long long>(perf_.b_calls),
        static_cast<unsigned long long>(d_us), static_cast<unsigned long long>(perf_.d_calls),
        static_cast<unsigned long long>(e_us), static_cast<unsigned long long>(perf_.e_calls),
        static_cast<unsigned long long>(l_us), static_cast<unsigned long long>(perf_.l_calls),
        static_cast<unsigned long long>(b_rays),
        static_cast<unsigned long long>(e_rays),
        static_cast<unsigned long long>(l_rays),
        static_cast<unsigned long long>(o_full),
        static_cast<unsigned long long>(o_red),
        f_avg, f_p99, f_max,
        active_path_slot_cnt_, cached_dot_cnt_,
        static_cast<unsigned long long>(perf_.seh_hits),
        static_cast<unsigned long long>(perf_.w_lo),
        static_cast<unsigned long long>(perf_.w_mid),
        static_cast<unsigned long long>(perf_.w_hi),
        static_cast<unsigned long long>(perf_.w_boost));
    telemetry_.WritePerfLine(line);
    perf_ = HookPerfStats{};
#else
    (void)frame_ticks;
#endif
}

} // namespace bf1

// ============================================================================
// 导出 C ABI 实现（严格匹配 scripts/brain_loader.py 契约；M1A 统一入口 SEH + QPC 埋点）
// ============================================================================
namespace {

inline uint64_t ReadQpcNow() noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return static_cast<uint64_t>(li.QuadPart);
#else
    return 0ULL;
#endif
}

static void SehCall_OnFrameTick(bf1::BrainCore& core) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { core.OnFrameTick(); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); }
#else
    core.OnFrameTick();
#endif
}

static void SehCall_OnBotMove(bf1::BrainCore& core, int32_t bot_idx, void* move_out_ptr, uint8_t visible, uint8_t door_or_vault_active) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { core.OnBotMove(bot_idx, move_out_ptr, visible, door_or_vault_active); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); }
#else
    core.OnBotMove(bot_idx, move_out_ptr, visible, door_or_vault_active);
#endif
}

static int32_t SehCall_OnGoalSelect(bf1::BrainCore& core, int32_t bot_idx, void* bot_nav_ptr) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return core.OnGoalSelect(bot_idx, bot_nav_ptr); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); return 0; }
#else
    return core.OnGoalSelect(bot_idx, bot_nav_ptr);
#endif
}

static int32_t SehCall_OnCombat(bf1::BrainCore& core, bf1::CombatContext* ctx) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return core.OnCombat(ctx); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); return 0; }
#else
    return core.OnCombat(ctx);
#endif
}

static float SehCall_OnEdgeCost(bf1::BrainCore& core, const void* navmesh_ptr, const void* path_state_ptr, int32_t neighbor_node_idx, float step_len, int32_t parent_node_idx) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return core.OnEdgeCost(navmesh_ptr, path_state_ptr, neighbor_node_idx, step_len, parent_node_idx); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); return 0.0f; }
#else
    return core.OnEdgeCost(navmesh_ptr, path_state_ptr, neighbor_node_idx, step_len, parent_node_idx);
#endif
}

static uintptr_t SehCall_OnSelectSpawn(bf1::BrainCore& core, uintptr_t client_player, uint32_t bot_idx, int32_t team_id, uintptr_t native_sp) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return core.OnSelectSpawn(client_player, bot_idx, team_id, native_sp); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); return 0ULL; }
#else
    return core.OnSelectSpawn(client_player, bot_idx, team_id, native_sp);
#endif
}

static void SehCall_OnNativeDamage(bf1::BrainCore& core, int32_t shooter_idx, int32_t victim_idx, uintptr_t victim_soldier, float damage) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { core.OnNativeDamage(shooter_idx, victim_idx, victim_soldier, damage); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); }
#else
    core.OnNativeDamage(shooter_idx, victim_idx, victim_soldier, damage);
#endif
}

static void SehCall_OnRefineTarget(bf1::BrainCore& core, int32_t bot_idx, uintptr_t combat_state_ptr, const bf1::Vec3* my_pos, int32_t my_team) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { core.OnRefineTarget(bot_idx, combat_state_ptr, my_pos, my_team); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); }
#else
    core.OnRefineTarget(bot_idx, combat_state_ptr, my_pos, my_team);
#endif
}

static int32_t SehCall_OnSelectLoadout(bf1::BrainCore& core, int32_t bot_idx, int32_t slot, int32_t bot_class, const uintptr_t* candidates, int32_t count) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return core.OnSelectLoadout(bot_idx, slot, bot_class, candidates, count); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); return -1; }
#else
    return core.OnSelectLoadout(bot_idx, slot, bot_class, candidates, count);
#endif
}

static double SehCall_OnPathBudget(bf1::BrainCore& core, double orig_budget, uint64_t bot_ts, uintptr_t bf1bot_base) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return core.OnPathBudget(orig_budget, bot_ts, bf1bot_base); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); return orig_budget; }
#else
    return core.OnPathBudget(orig_budget, bot_ts, bf1bot_base);
#endif
}

static int32_t SehCall_OnPlayerSupplyEval(bf1::BrainCore& core, void* target_player, uint32_t kind, void* target_soldier) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return core.OnPlayerSupplyEval(target_player, kind, target_soldier); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); return 0; }
#else
    return core.OnPlayerSupplyEval(target_player, kind, target_soldier);
#endif
}

static void SehCall_OnPlayerSupplyBegin(bf1::BrainCore& core, void* task_ptr, uint32_t bot_index) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { core.OnPlayerSupplyBegin(task_ptr, bot_index); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); }
#else
    core.OnPlayerSupplyBegin(task_ptr, bot_index);
#endif
}

static void SehCall_OnP1TeamFrame(bf1::BrainCore& core, uintptr_t bf1bot_base) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { core.OnP1TeamFrame(bf1bot_base); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); }
#else
    core.OnP1TeamFrame(bf1bot_base);
#endif
}

static uint32_t SehCall_OnP1BotCap(bf1::BrainCore& core, uint32_t orig_r12d, uint32_t max_cap_ecx, uintptr_t bf1bot_base) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return core.OnP1BotCap(orig_r12d, max_cap_ecx, bf1bot_base); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); return orig_r12d; }
#else
    return core.OnP1BotCap(orig_r12d, max_cap_ecx, bf1bot_base);
#endif
}

static uint8_t SehCall_OnP1SwitchCapture(bf1::BrainCore& core, void* r15_ctx, void* msg_ptr, void* out_buf, uint8_t orig_ret, uintptr_t bf1bot_base) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return core.OnP1SwitchCapture(r15_ctx, msg_ptr, out_buf, orig_ret, bf1bot_base); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); return orig_ret; }
#else
    return core.OnP1SwitchCapture(r15_ctx, msg_ptr, out_buf, orig_ret, bf1bot_base);
#endif
}

static void SehCall_OnP1SwitchConfirm(bf1::BrainCore& core, void* out_buf, uintptr_t bf1bot_base) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { core.OnP1SwitchConfirm(out_buf, bf1bot_base); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); }
#else
    core.OnP1SwitchConfirm(out_buf, bf1bot_base);
#endif
}

static int32_t SehCall_OnSelectClass(bf1::BrainCore& core, int32_t bot_idx, int32_t team_id, int32_t orig_class, uintptr_t client_player) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return core.SelectClassForOps(bot_idx, team_id, orig_class, client_player); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); return orig_class; }
#else
    return core.SelectClassForOps(bot_idx, team_id, orig_class, client_player);
#endif
}

static uint8_t SehCall_OnRetreatZoneAllow(bf1::BrainCore& core, uint32_t bot_idx, const bf1::Vec3* pos, uintptr_t ret_rva) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return core.EvaluateRetreatZoneAllow(bot_idx, pos, ret_rva); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); return 0U; }
#else
    return core.EvaluateRetreatZoneAllow(bot_idx, pos, ret_rva);
#endif
}

static int32_t SehCall_FormatBotName(bf1::BrainCore& core, char* out_buf, uint32_t out_cap, uint32_t bot_idx_1based) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return core.FormatBotName(out_buf, out_cap, bot_idx_1based); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSehCaught(); return 0; }
#else
    return core.FormatBotName(out_buf, out_cap, bot_idx_1based);
#endif
}

} // namespace

namespace bf1 {

int32_t BrainCore::SelectClassForOps(int32_t bot_idx,
                                     int32_t team_id,
                                     int32_t orig_class,
                                     uintptr_t client_player) noexcept {
    if (rt_ == nullptr || shared_.enable == 0U) {
        return orig_class;
    }
    // S6-2 Hook N 全模式兵种禁用过滤（纯内存 extra_rules_flags @ +0x6A2；至少保留 1 个允许兵种，默认全开零影响）
    const uint16_t ban_mask =
        kExtraRuleBanAssault | kExtraRuleBanMedic | kExtraRuleBanSupport | kExtraRuleBanScout;
    const uint16_t er = shared_.extra_rules_flags;
    const bool banned[4] = {
        (er & kExtraRuleBanAssault) != 0U,
        (er & kExtraRuleBanMedic) != 0U,
        (er & kExtraRuleBanSupport) != 0U,
        (er & kExtraRuleBanScout) != 0U,
    };
    const bool any_class_allowed = (!banned[0] || !banned[1] || !banned[2] || !banned[3]);
    if ((er & ban_mask) != 0U && any_class_allowed && orig_class >= 0 && orig_class <= 3) {
        const bool is_in_veh =
            (client_player != 0ULL && rt_->IsClientPlayerInVehicle(client_player)) ||
            (bot_idx >= 0 && bot_idx < MAX_BOTS && rt_->IsBotInVehicle(bot_idx));
        if (!is_in_veh) {
            int32_t allowed[4];
            int32_t allowed_cnt = 0;
            for (int32_t c = 0; c < 4; ++c) {
                if (!banned[c]) allowed[allowed_cnt++] = c;
            }
            if (allowed_cnt > 0 && banned[orig_class]) {
                const uint32_t pick = static_cast<uint32_t>((bot_idx < 0 ? 0 : bot_idx) + team_id * 7) %
                                      static_cast<uint32_t>(allowed_cnt);
                orig_class = allowed[pick];
            }
        }
    }
    if ((shared_.phase2_flags & kPhase2FlagOpsNativeHooks) == 0U) {
        return orig_class;
    }
    if (rt_ == &live_rt_) {
        const int32_t lm = V04ReadGameMode(live_rt_.GetBf1BotBase());
        if (lm != 0 && lm != 2) {
            return orig_class;
        }
    }
    int32_t atk_team = 0;
    if (l1_.IsOperationsMode()) {
        atk_team = l1_.GetAttackerTeam();
    } else {
        // 开局首波提前激活：若原生模式字为 2 (Operations) 或扇区管理器已就绪且可安全确定攻方队伍，即刻生效
        OpsSectorInfo ops_info{};
        const bool has_sector = rt_->ReadOpsSectorInfo(ops_info);
        if (ops_info.native_mode_word == 2U || (has_sector && ops_info.valid)) {
            if (has_sector && ops_info.valid && (ops_info.defender_team == 1 || ops_info.defender_team == 2)) {
                atk_team = (ops_info.defender_team == 1) ? 2 : 1;
            } else if (shared_.ops_attacker_team == 1 || shared_.ops_attacker_team == 2) {
                atk_team = shared_.ops_attacker_team;
            }
        }
    }
    if (team_id != atk_team || (team_id != 1 && team_id != 2)) {
        return orig_class;
    }
    if (orig_class < 0 || orig_class > 3) {
        return orig_class;
    }
    if (client_player != 0ULL && rt_->IsClientPlayerInVehicle(client_player)) {
        return orig_class;
    }
    if (bot_idx >= 0 && bot_idx < MAX_BOTS && rt_->IsBotInVehicle(bot_idx)) {
        return orig_class;
    }

    const uint64_t now_tick = (rt_ != nullptr) ? rt_->GetNowTick() : cached_now_tick_;
    int32_t cls_cnt[4] = {0, 0, 0, 0};
    int32_t total_atk = 0;
    const int32_t bcnt = l1_.GetCachedBotCount();
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        const RecentHookNRec& rec = hook_n_recent_[i];
        const bool rec_active = (rec.chosen_class >= 0 && rec.chosen_class <= 3) &&
                                (rec.team == team_id) &&
                                (now_tick >= rec.tick) &&
                                ((now_tick - rec.tick) <= 120ULL);
        if (i < bcnt) {
            const BotSnapshot& b = l1_.GetCachedBot(i);
            if (b.valid && b.team == team_id) {
                const int32_t eff_cls = rec_active ? rec.chosen_class : b.bot_class;
                if (eff_cls >= 0 && eff_cls <= 3) {
                    ++cls_cnt[eff_cls];
                    ++total_atk;
                }
                continue;
            }
        }
        if (rec_active) {
            ++cls_cnt[rec.chosen_class];
            ++total_atk;
        }
    }

    const uint32_t tier = shared_.ops_escalation_tier;
    const int32_t denom = (total_atk > 0) ? total_atk : 1;
    const int32_t assault_pct = (cls_cnt[0] * 100) / denom;
    const int32_t medic_pct   = (cls_cnt[1] * 100) / denom;
    const int32_t support_pct = (cls_cnt[2] * 100) / denom;
    const int32_t scout_pct   = (cls_cnt[3] * 100) / denom;
    // 行动攻方高医疗 + 突击:支援 ≈ 1.4:1 + 极少侦察配比:
    // 默认 (tier==0): 突击 36% / 医疗 32% / 支援 26% / 侦察 6%
    // 受阻升级 (tier>=1): 突击 38% / 医疗 32% / 支援 26% / 侦察 4%
    // S4-A2.1 + S5-2: 按生效攻方强度（手动非零优先，默认自动态复用 L1 停滞阶梯）在 [28%, 44%] 内微调突击目标占比
    const int32_t atk_str          = (shared_.ops_atk_strength != 0U)
                                         ? NormalizeOpsStrength(shared_.ops_atk_strength)
                                         : l1_.GetEffectiveOpsAtkStrength();
    const int32_t base_assault_tgt = (tier >= 1U) ? 38 : 36;
    const int32_t assault_delta    = (atk_str == 100)
                                         ? 0
                                         : static_cast<int32_t>(std::lround(static_cast<double>(atk_str - 100) * 0.16));
    const int32_t assault_target   = std::max(28, std::min(44, base_assault_tgt + assault_delta));
    const int32_t medic_target     = 32;
    const int32_t support_target   = 26;
    const int32_t scout_cap        = (tier >= 1U) ? 4  : 6;
    const int32_t support_hard_cap = 28;
    const int32_t medic_floor      = 28;
    const int32_t medic_soft_no_in = 35; // >=35% 禁止其他兵种转为医疗
    const int32_t medic_soft_out   = 36; // >=36% 新刷医疗优先转为突击

    auto pick_needed_class = [&](int32_t exclude_cls) noexcept -> int32_t {
        if (exclude_cls != 1 && !banned[1] && medic_pct < medic_floor) {
            return 1;
        }
        int32_t best_cls = -1;
        int32_t best_def = -1000;
        const int32_t cands[3]   = { 0, 1, 2 };
        const int32_t targets[3] = { assault_target, medic_target, support_target };
        const int32_t pcts[3]    = { assault_pct, medic_pct, support_pct };
        for (int k = 0; k < 3; ++k) {
            const int32_t c = cands[k];
            if (c == exclude_cls || (any_class_allowed && banned[c])) continue;
            if (c == 1 && medic_pct >= medic_soft_no_in) continue;
            if (c == 2 && support_pct >= support_hard_cap) continue;
            const int32_t def = targets[k] - pcts[k];
            if (def > best_def) {
                best_def = def;
                best_cls = c;
            }
        }
        if (best_cls < 0) {
            if (!banned[0] && exclude_cls != 0) best_cls = 0;
            else if (!banned[1] && exclude_cls != 1) best_cls = 1;
            else if (!banned[2] && exclude_cls != 2) best_cls = 2;
            else best_cls = orig_class;
        }
        return best_cls;
    };

    int32_t chosen = orig_class;
    if (orig_class == 3 && (scout_pct >= scout_cap || (tier >= 1U && cls_cnt[3] >= 2))) {
        chosen = pick_needed_class(3);
    } else if (orig_class == 2 && (support_pct >= support_hard_cap || (support_pct >= support_target && medic_pct < medic_floor))) {
        chosen = pick_needed_class(2);
    } else if (orig_class == 1 && medic_pct >= medic_soft_out && !banned[0]) {
        chosen = 0;
    } else if (orig_class == 1 && medic_pct >= 34) {
        chosen = pick_needed_class(1);
    } else if (orig_class == 0 && total_atk >= 2 && assault_pct >= (assault_target + 4) &&
               ((!banned[1] && medic_pct < medic_target && medic_pct < medic_soft_no_in) ||
                (!banned[2] && support_pct < support_target && support_pct < support_hard_cap))) {
        chosen = pick_needed_class(0);
    }
    if (any_class_allowed && chosen >= 0 && chosen <= 3 && banned[chosen]) {
        chosen = orig_class;
    }
    if (bot_idx >= 0 && bot_idx < MAX_BOTS && chosen >= 0 && chosen <= 3) {
        hook_n_recent_[bot_idx] = RecentHookNRec{ chosen, team_id, now_tick };
    }
    if (chosen != orig_class) {
        ++shared_.ops_class_rewrites;
    }
    if (chosen >= 0 && chosen <= 3) {
        ++g_v04_ops_stats.hook_n_class_spawns[chosen];
    }
    return chosen;
}

uint8_t BrainCore::EvaluateRetreatZoneAllow(uint32_t bot_idx,
                                            const Vec3* pos,
                                            uintptr_t ret_rva) noexcept {
    ++shared_.hook_o_enter_count;
    // 严格 ret_rva 4 点白名单校验
    const auto& wl = Abi().hook_o_ret_whitelist;
    const bool rva_ok = (ret_rva == wl[0]) ||
                        (ret_rva == wl[1]) ||
                        (ret_rva == wl[2]) ||
                        (ret_rva == wl[3]);
    if (!rva_ok) {
        ++shared_.hook_o_ret_miss_count;
        shared_.hook_o_last_miss_rva = static_cast<uint32_t>(ret_rva);
        return 0U;
    }
    if (rt_ == nullptr || shared_.enable == 0U ||
        !l1_.IsOperationsMode() || !l1_.IsOpsRetreatActive() ||
        (shared_.phase2_flags & kPhase2FlagOpsNativeHooks) == 0U) {
        return 0U;
    }
    if (!IsValidUserPtr(pos) || !std::isfinite(pos->x) || !std::isfinite(pos->z)) {
        return 0U;
    }
    if (bot_idx >= static_cast<uint32_t>(MAX_BOTS)) {
        return 0U;
    }
    const BotSnapshot& b = l1_.GetCachedBot(static_cast<int32_t>(bot_idx));
    if (!b.valid || !b.alive) {
        return 0U;
    }
    const int32_t atk = l1_.GetAttackerTeam();
    const int32_t def = l1_.GetDefenderTeam();
    if (b.team != atk && b.team != def) {
        return 0U;
    }
    bool allow = rt_->IsPointInPrevOpsSector(*pos) || l1_.IsPointNearPrevOpsSector(*pos);
    if (!allow) {
        Vec3 prev_c{}, act_c{};
        if (l1_.GetOpsFlagCentroid(l1_.GetOpsPrevGoalMask(), prev_c) &&
            l1_.GetOpsFlagCentroid(l1_.GetOpsActiveGoalMask(), act_c)) {
            const float sx = act_c.x - prev_c.x;
            const float sz = act_c.z - prev_c.z;
            const float s2 = sx * sx + sz * sz;
            if (s2 > 1.0f) {
                float t = ((pos->x - prev_c.x) * sx + (pos->z - prev_c.z) * sz) / s2;
                if (t < 0.0f) t = 0.0f;
                if (t > 1.0f) t = 1.0f;
                const float px = prev_c.x + t * sx;
                const float pz = prev_c.z + t * sz;
                if (std::hypot(pos->x - px, pos->z - pz) <= 65.0f) {
                    allow = true;
                }
            }
        }
    }
    if (allow) {
        ++shared_.ops_retreat_allows;
        ++g_v04_ops_stats.hook_o_retreat_allows;
        return 1U;
    }
    return 0U;
}

int32_t BrainCore::FormatBotName(char* out_buf, uint32_t out_cap, uint32_t bot_idx_1based) noexcept {
    if (out_buf == nullptr || out_cap < 10U) {
        return 0;
    }
    uint32_t cur_gen = prev_round_gen_;
    if (rt_ == &live_rt_) {
        const uintptr_t d8_base = live_rt_.GetBf1BotBase();
        if (d8_base != 0ULL) {
            cur_gen = V04ReadGeneration(d8_base);
        }
    }
    return identity_.FormatCreateBotName(
        static_cast<int32_t>(bot_idx_1based),
        shared_.difficulty_preset,
        cur_gen,
        shared_.enable != 0U,
        out_buf,
        static_cast<size_t>(out_cap),
        static_cast<uint32_t>(shared_.global_bot_count));
}

} // namespace bf1

BRAIN_API void Brain_OnFrameTick(void) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    const uint64_t t0 = ReadQpcNow();
    SehCall_OnFrameTick(core);
    core.RecordHookPerf(0, ReadQpcNow() - t0);
}

BRAIN_API void Brain_OnBotMove(int32_t bot_idx, void* move_out_ptr, uint8_t visible, uint8_t door_or_vault_active) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    const uint64_t t0 = ReadQpcNow();
    SehCall_OnBotMove(core, bot_idx, move_out_ptr, visible, door_or_vault_active);
    core.RecordHookPerf(1, ReadQpcNow() - t0);
}

BRAIN_API int32_t Brain_OnGoalSelect(int32_t bot_idx, void* bot_nav_ptr) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    return SehCall_OnGoalSelect(core, bot_idx, bot_nav_ptr);
}

BRAIN_API void* Brain_GetSharedState(void) {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    bf1::SanitizeBf1ConsoleBannerOnce();
#endif
    return static_cast<void*>(&bf1::GetBrainCore().SharedState());
}

BRAIN_API const V04OpsTelemetryStats* Brain_GetOpsTelemetry(void) {
    return &bf1::GetBrainCore().GetOpsTelemetry();
}

BRAIN_API int32_t Brain_OnCombat(bf1::CombatContext* ctx) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    const uint64_t t0 = ReadQpcNow();
    const int32_t r = SehCall_OnCombat(core, ctx);
    core.RecordHookPerf(3, ReadQpcNow() - t0);
    return r;
}

BRAIN_API float Brain_OnEdgeCost(const void* navmesh_ptr, const void* path_state_ptr, int32_t neighbor_node_idx, float step_len, int32_t parent_node_idx) {
    // P0-1: 移除热路径 ActiveCallGuard 原子锁（热卸载由外层 frame_ticks >= 2 帧屏障保障）
    //       默认关闭每边双 QPC（0 QPC），仅在调试位 (phase2_flags bit30) 开启时按 1/64 抽样计时
    auto& core = bf1::GetBrainCore();
    core.RecordEdgeCostCall();
    if (((core.SharedState().phase2_flags & (1U << 30)) != 0U) &&
        ((core.EdgeCostCallCount() & 63ULL) == 0ULL)) {
        const uint64_t t0 = ReadQpcNow();
        const float r = SehCall_OnEdgeCost(core, navmesh_ptr, path_state_ptr, neighbor_node_idx, step_len, parent_node_idx);
        core.RecordEdgeCostSampledTicks((ReadQpcNow() - t0) * 64ULL);
        return r;
    }
    return SehCall_OnEdgeCost(core, navmesh_ptr, path_state_ptr, neighbor_node_idx, step_len, parent_node_idx);
}

BRAIN_API uintptr_t Brain_OnSelectSpawn(uintptr_t client_player, uint32_t bot_idx, int32_t team_id, uintptr_t native_sp) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    return SehCall_OnSelectSpawn(core, client_player, bot_idx, team_id, native_sp);
}

BRAIN_API void Brain_OnNativeDamage(int32_t shooter_idx, int32_t victim_idx, uintptr_t victim_soldier, float damage) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    SehCall_OnNativeDamage(core, shooter_idx, victim_idx, victim_soldier, damage);
}

BRAIN_API void Brain_OnRefineTarget(int32_t bot_idx, uintptr_t combat_state_ptr, const bf1::Vec3* my_pos, int32_t my_team) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    const uint64_t t0 = ReadQpcNow();
    SehCall_OnRefineTarget(core, bot_idx, combat_state_ptr, my_pos, my_team);
    core.RecordHookPerf(4, ReadQpcNow() - t0);
}

BRAIN_API int32_t Brain_OnSelectLoadout(int32_t bot_idx, int32_t slot, int32_t bot_class, const uintptr_t* candidates, int32_t count) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    return SehCall_OnSelectLoadout(core, bot_idx, slot, bot_class, candidates, count);
}

BRAIN_API double Brain_OnPathBudget(double orig_budget, uint64_t bot_ts, uintptr_t bf1bot_base) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    return SehCall_OnPathBudget(core, orig_budget, bot_ts, bf1bot_base);
}

BRAIN_API int32_t Brain_OnPlayerSupplyEval(void* target_player, uint32_t kind, void* target_soldier) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    return SehCall_OnPlayerSupplyEval(core, target_player, kind, target_soldier);
}

BRAIN_API void Brain_OnPlayerSupplyBegin(void* task_ptr, uint32_t bot_index) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    SehCall_OnPlayerSupplyBegin(core, task_ptr, bot_index);
}

BRAIN_API void Brain_OnP1TeamFrame(uintptr_t bf1bot_base) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    SehCall_OnP1TeamFrame(core, bf1bot_base);
}

BRAIN_API uint32_t Brain_OnP1BotCap(uint32_t orig_r12d, uint32_t max_cap_ecx, uintptr_t bf1bot_base) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    return SehCall_OnP1BotCap(core, orig_r12d, max_cap_ecx, bf1bot_base);
}

BRAIN_API uint8_t Brain_OnP1SwitchCapture(void* r15_ctx, void* msg_ptr, void* out_buf, uint8_t orig_ret, uintptr_t bf1bot_base) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    return SehCall_OnP1SwitchCapture(core, r15_ctx, msg_ptr, out_buf, orig_ret, bf1bot_base);
}

BRAIN_API void Brain_OnP1SwitchConfirm(void* out_buf, uintptr_t bf1bot_base) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    SehCall_OnP1SwitchConfirm(core, out_buf, bf1bot_base);
}

BRAIN_API int32_t Brain_OnSelectClass(int32_t bot_idx, int32_t team_id, int32_t orig_class, uintptr_t client_player) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    return SehCall_OnSelectClass(core, bot_idx, team_id, orig_class, client_player);
}

BRAIN_API uint8_t Brain_OnRetreatZoneAllow(uint32_t bot_idx, const bf1::Vec3* pos, uintptr_t ret_rva) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    return SehCall_OnRetreatZoneAllow(core, bot_idx, pos, ret_rva);
}

BRAIN_API int32_t Brain_FormatBotName(char* out_buf, uint32_t out_cap, uint32_t bot_idx_1based) {
    auto& core = bf1::GetBrainCore();
    bf1::ActiveCallGuard guard(&core.SharedState().active_calls);
    return SehCall_FormatBotName(core, out_buf, out_cap, bot_idx_1based);
}

#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        (void)bf1::GetBrainCore();
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        bf1::GetBrainCore().Telemetry().Shutdown(lpvReserved != nullptr);
    }
    return TRUE;
}
#endif
