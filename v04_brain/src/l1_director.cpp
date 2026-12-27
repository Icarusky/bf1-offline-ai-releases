#include "l1_director.h"
#include "terrain_map.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace bf1 {

namespace {

inline int32_t TeamToSlot(int32_t team) noexcept {
    if (team == 1) return 0;
    if (team == 2) return 1;
    return -1;
}

inline float Dist2D(const Vec3& a, const Vec3& b) noexcept {
    const float dx = a.x - b.x;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dz * dz);
}

inline float ClampF(float v, float lo, float hi) noexcept {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

inline int32_t CeilFrac(int32_t n, double ratio) noexcept {
    if (n <= 0) return 0;
    return static_cast<int32_t>(std::ceil(ratio * static_cast<double>(n) - 1e-6));
}

inline int32_t PopCount64(uint64_t x) noexcept {
    int32_t c = 0;
    while (x != 0ULL) {
        x &= (x - 1ULL);
        ++c;
    }
    return c;
}

constexpr uint32_t VIRTUAL_SQUAD_BASE = 1000U;

static int32_t g_l1_ops_atk_strength = 100;
static int32_t g_l1_ops_def_strength = 100;

// S4.5-Amiens: 文件内零头文件侵入状态表（L1Director::Reset 同步清零，非亚眠/行动模式 0 触发）
struct AmiensBotUpperRoute {
    uint32_t upper_nav_id        = 0U;
    Vec3     entry_1f{};
    Vec3     bridge_top_dst{};
    int32_t  bridge_goal_id      = -1;
    uint16_t entry_stall_ticks   = 0U;
    uint8_t  bridge_stage        = 0U; // 0=无, 1=去起点楼梯口, 2=跨二楼走廊至目标楼梯口, 3=下楼进1F旗圈
    bool     is_bridge_relay     = false;
    bool     has_portal          = false;
    bool     inrange_replanned   = false;
    bool     stage2_replanned    = false;
    bool     pending_drop_replan = false;
    bool     force_rotate_window = false;
    uint64_t cooldown_until_tick = 0ULL; // 下楼/卡门降级后 12~15s 内不重复拉回二楼防乒乓
};

struct AmiensGoalUpperBreaker {
    uint32_t assigns           = 0U;
    uint32_t arrivals          = 0U;
    uint64_t first_assign_tick = 0ULL;
    uint64_t blocked_until     = 0ULL; // 单旗 1500t(50s) && assigns>=8 && arrivals==0 独立熔断 1800t(60s)
};

static AmiensBotUpperRoute    s_amiens_route[MAX_BOTS]{};
static AmiensGoalUpperBreaker s_amiens_goal_cb[MAX_GOALS]{};

static uint64_t ComputeOpsHammerStallTicks(int32_t atk_str) noexcept {
    if (atk_str == 100) return 900ULL;
    // atk_str=150 -> 540ULL (18s, 更早单点强砸); atk_str=50 -> 1260ULL (42s, 更保守分散)
    const double scale = 1.0 + static_cast<double>(100 - atk_str) * 0.008;
    const int64_t ticks = static_cast<int64_t>(std::lround(900.0 * scale));
    return static_cast<uint64_t>(std::max<int64_t>(360, std::min<int64_t>(1800, ticks)));
}

static float ComputeOpsDefUrgentProgress(int32_t def_str) noexcept {
    if (def_str == 100) return 45.0f;
    // def_str=150 -> 65.0f (更早回援收缩); def_str=50 -> 25.0f (更晚回援)
    const float p = 45.0f + static_cast<float>(def_str - 100) * 0.40f;
    return std::max(20.0f, std::min(70.0f, p));
}

} // namespace

void L1Director::Reset() noexcept {
    g_l1_ops_atk_strength = 100;
    g_l1_ops_def_strength = 100;
    solved_once_         = false;
    compact_map_         = false;
    operations_mode_     = false;
    native_mode_word_    = 0U;
    capture_pressure_on_ = false;
    ops_director_on_     = false;
    ops_def_depth_on_    = false;
    ops_latched_         = false;
    ops_native_mgr_ok_   = false;
    ops_mask_blackout_   = false;
    ops_retreat_active_  = false;
    attacker_team_       = 0;
    defender_team_       = 0;
    ops_prev_poly_count_ = 0U;
    ops_retreating_def_mask_ = 0ULL;
    ops_stable_mask_[0]  = 0ULL;
    ops_stable_mask_[1]  = 0ULL;
    ops_active_union_    = 0ULL;
    ops_prev_union_      = 0ULL;
    ops_pending_union_   = 0ULL;
    ops_pending_union_ticks_ = 0ULL;
    ops_blackout_start_tick_ = 0ULL;
    ops_sector_epoch_    = 0U;
    ops_sector_change_tick_ = 0ULL;
    ops_sector_start_tick_  = 0ULL;
    ops_sector_stall_ticks_  = 0ULL;
    ops_auto_deadlock_ticks_ = 0ULL;
    ops_prev_atk_held_cnt_   = 0;
    ops_eff_atk_strength_    = 100;
    ops_eff_def_strength_    = 100;
    ops_auto_atk_tier_       = 0U;
    ops_fast_loss_streak_    = 0U;
    ops_auto_def_boost_active_ = false;
    ops_rear_gate_m_     = 95.0f;
    ops_sector_debounce_triggers_ = 0U;
    ops_urgent_collapse_triggers_ = 0U;
    last_solve_tick_     = 0;
    cached_bot_count_    = 0;
    cached_goal_count_   = 0;
    team_goal_mask_[0]   = 0ULL;
    team_goal_mask_[1]   = 0ULL;
    for (int32_t g = 0; g < MAX_GOALS; ++g) {
        goals_[g] = GoalInfo{};
        urgent_cap_goal_[0][g] = false;
        urgent_cap_goal_[1][g] = false;
        goal_in_cap_count_[0][g] = 0;
        goal_in_cap_count_[1][g] = 0;
        atk_upper_assigns_[g]    = 0U;
        atk_upper_arrivals_[g]   = 0U;
        atk_upper_first_assign_tick_[g] = 0ULL;
        atk_upper_tripped_[g]    = false;
        s_amiens_goal_cb[g]      = AmiensGoalUpperBreaker{};
    }
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        bots_[i]               = BotSnapshot{};
        bot_ranks_[i]          = 0U;
        virtual_squad_id_[i]   = 0;
        bot_assigned_goal_[i]  = -1;
        micro_threat_until_[i] = 0ULL;
        tactical_[i]           = BotTacticalState{};
        s_amiens_route[i]      = AmiensBotUpperRoute{};
        bot_is_backcap_[i]     = false;
        ops_is_guard_bot_[i]   = false;
        ops_def_tier_[i]       = 0xFFU;
        ops_urgent_collapse_bot_[i] = false;
        ops_retreating_bot_[i] = false;
        bot_in_assigned_cap_[i] = false;
        bot_spawn_lock_[i]     = BotSpawnGoalLock{};
        for (int32_t g = 0; g < MAX_GOALS; ++g) {
            bot_goal_ban_until_[i][g] = 0ULL;
        }
    }
    for (int32_t t = 0; t < 2; ++t) {
        for (int32_t s = 0; s < MAX_SQUADS_PER_TEAM; ++s) {
            squads_[t][s] = SquadState{};
        }
        for (int32_t g = 0; g < MAX_GOALS; ++g) {
            team_goal_assault_cap_cnt_[t][g] = 0;
        }
    }
}

void L1Director::RefreshFrameSnapshots(IBf1Runtime& rt, BrainSharedState& shared) noexcept {
    cached_bot_count_ = rt.GetBotCount();
    if (cached_bot_count_ < 0) cached_bot_count_ = 0;
    if (cached_bot_count_ > MAX_BOTS) cached_bot_count_ = MAX_BOTS;

    for (int32_t i = 0; i < cached_bot_count_; ++i) {
        BotSnapshot snap{};
        if (rt.ReadBotSnapshot(i, snap, shared.guard_skips)) {
            bots_[i] = snap;
            int32_t rk = rt.ReadBotRank(i);
            if (rk < 0) rk = 0;
            if (rk > 255) rk = 255;
            bot_ranks_[i] = static_cast<uint8_t>(rk);
        } else {
            bots_[i] = BotSnapshot{};
            bots_[i].bot_idx = i;
            bot_ranks_[i] = 0U;
        }
    }
    for (int32_t i = cached_bot_count_; i < MAX_BOTS; ++i) {
        bots_[i] = BotSnapshot{};
        bot_ranks_[i] = 0U;
    }
}

namespace {

inline void SetTpsProtectBit(BrainSharedState& shared,
                             int32_t bot_idx,
                             bool enable,
                             int32_t goal_id = -1,
                             const Vec3& pos = Vec3{},
                             bool is_upper = false) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS || bot_idx >= 64) return;
    const uint64_t mask = 1ULL << static_cast<uint32_t>(bot_idx);
    if (enable) {
        if (goal_id >= 0) {
            shared.tps_slots[bot_idx].x       = pos.x;
            shared.tps_slots[bot_idx].y       = pos.y;
            shared.tps_slots[bot_idx].z       = pos.z;
            shared.tps_slots[bot_idx].goal_id = goal_id;
        }
        if (is_upper) {
            shared.tps_protect_mask[1] |= mask;
        } else {
            shared.tps_protect_mask[1] &= ~mask;
        }
        shared.tps_protect_mask[0] |= mask;
    } else {
        shared.tps_protect_mask[0] &= ~mask;
        shared.tps_protect_mask[1] &= ~mask;
        shared.tps_slots[bot_idx].goal_id = -1;
    }
}

inline bool ValidateTpsOnNav(const BotNav& nav,
                             const NavSemanticMap* nav_sem,
                             const Vec3& tps_pos,
                             const Vec3& goal_pos,
                             Vec3& out_safe_pos) noexcept {
    if (!std::isfinite(tps_pos.x) || !std::isfinite(tps_pos.y) || !std::isfinite(tps_pos.z) ||
        !std::isfinite(goal_pos.x) || !std::isfinite(goal_pos.z)) {
        return false;
    }
    const float dx = tps_pos.x - goal_pos.x;
    const float dz = tps_pos.z - goal_pos.z;
    if ((dx * dx + dz * dz) > 56.0f * 56.0f) {
        return false;
    }
    // S4.5-Amiens: 亚眠 C/D 二楼跨网格校验放行（直接在 0.5m 建筑子网格 upper_nav_id 槽做 O(1) 高度层校验）
    if (nav_sem != nullptr && nav_sem->IsAmiensCdActive() && (tps_pos.y > goal_pos.y + 2.2f)) {
        if (nav_sem->ValidateAmiensUpperTps(tps_pos, goal_pos, out_safe_pos)) {
            return true;
        }
    }
    // Stage 4.4: 严禁跨网格强锁 tps_protect_mask！
    // 若当前 nav.navmesh_ptr 已覆盖 (tps_pos.x, tps_pos.z)，则仅在当前网格上校验目标高度层，绝不跨表借用 main_hdr；
    // 仅当 nav.navmesh_ptr == nullptr 或 (x, z) 不在当前网格覆盖范围内时，才允许回退检查 main_hdr。
    NavMeshHeader cur_hdr{};
    bool has_cur_hdr = false;
    if (nav.navmesh_ptr != nullptr) {
        has_cur_hdr = (nav_sem != nullptr) && nav_sem->GetHeaderByRawPtr(nav.navmesh_ptr, cur_hdr);
        if (!has_cur_hdr) {
            has_cur_hdr = TerrainMap::ReadHeader(nav.navmesh_ptr, cur_hdr);
        }
    }

    NavCellSample smp{};
    if (has_cur_hdr && cur_hdr.CoversXZ(tps_pos.x, tps_pos.z)) {
        smp = TerrainMap::SampleAt(cur_hdr, tps_pos.x, tps_pos.y, tps_pos.z);
    } else if (nav_sem != nullptr) {
        NavMeshHeader main_hdr{};
        if (nav_sem->ResolveHeaderForPoint(nullptr, tps_pos.x, tps_pos.z, main_hdr)) {
            smp = TerrainMap::SampleAt(main_hdr, tps_pos.x, tps_pos.y, tps_pos.z);
        }
    }
    if (!smp.valid || !smp.walkable || smp.conn_mask == 0U || std::fabs(smp.height - tps_pos.y) > 2.0f) {
        return false;
    }
    out_safe_pos = Vec3{tps_pos.x, smp.height, tps_pos.z};
    return true;
}

inline Vec3 ResolveAmiensActiveNavTarget(int32_t bot_idx,
                                         const Vec3& bot_pos,
                                         const Vec3& goal_pos,
                                         const BotNav& nav,
                                         const NavSemanticMap* nav_sem,
                                         bool tps_is_upper,
                                         const Vec3& safe_tps) noexcept {
    if (nav_sem == nullptr || !nav_sem->IsAmiensCdActive() ||
        bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return safe_tps;
    }
    AmiensBotUpperRoute& route = s_amiens_route[bot_idx];
    const bool active_bridge = (!tps_is_upper && route.is_bridge_relay && route.bridge_stage > 0U && route.bridge_stage < 3U);
    if (!tps_is_upper && !active_bridge) {
        return safe_tps;
    }
    if (!route.has_portal || route.upper_nav_id == 0U) {
        return safe_tps;
    }
    uint32_t cur_nav_id = 0U;
    if (nav.navmesh_ptr != nullptr) {
        NavMeshHeader cur_hdr{};
        if (nav_sem->GetHeaderByRawPtr(nav.navmesh_ptr, cur_hdr) ||
            TerrainMap::ReadHeader(nav.navmesh_ptr, cur_hdr)) {
            cur_nav_id = cur_hdr.nav_id;
        }
    }
    const float dist_goal  = Dist2D(bot_pos, goal_pos);
    const float dist_entry = Dist2D(bot_pos, route.entry_1f);
    g_v04_amiens_diag.last_active_nav_id = cur_nav_id;
    g_v04_amiens_diag.last_target_nav_id = route.upper_nav_id;

    // Patch B: C↔D 二楼走廊三段跨桥接力 (Stage 1: 起点楼梯口 -> Stage 2: 目标端楼梯口 0s 停留 -> Stage 3: 1F safe_tps)
    if (active_bridge) {
        if (route.bridge_stage == 1U) {
            if (cur_nav_id == route.upper_nav_id || dist_entry <= 1.8f || bot_pos.y > route.entry_1f.y + 1.2f) {
                route.bridge_stage = 2U;
                ++g_v04_amiens_diag.cur_nav_match_cnt;
                return route.bridge_top_dst;
            }
            return route.entry_1f;
        }
        if (route.bridge_stage == 2U) {
            if (Dist2D(bot_pos, route.bridge_top_dst) <= 4.0f) {
                route.bridge_stage = 3U;
                route.pending_drop_replan = true;
                return safe_tps;
            }
            return route.bridge_top_dst;
        }
        return safe_tps;
    }

    // 要求 Bot 真正切入 0.5m 细网格（或 dist_entry <= 1.8f）后再切二楼锚点，杜绝在 2.0m 主网格提前切 2F
    if (cur_nav_id == route.upper_nav_id || dist_entry <= 1.8f) {
        if (dist_goal <= 60.0f) {
            g_v04_amiens_diag.last_entry_dist_cm =
                static_cast<uint32_t>(std::min(999999.0f, std::max(0.0f, dist_entry * 100.0f)));
        }
        ++g_v04_amiens_diag.cur_nav_match_cnt;
        return safe_tps;
    }
    if (dist_goal <= 60.0f) {
        g_v04_amiens_diag.last_entry_dist_cm =
            static_cast<uint32_t>(std::min(999999.0f, std::max(0.0f, dist_entry * 100.0f)));
        ++g_v04_amiens_diag.stage1_guides;
        if (dist_entry <= 4.0f) {
            ++g_v04_amiens_diag.wait_submesh_at_entry;
        }
    }
    return route.entry_1f;
}

inline int32_t Popcount8Local(uint8_t m) noexcept {
    int32_t c = 0;
    while (m != 0U) {
        c += static_cast<int32_t>(m & 1U);
        m >>= 1U;
    }
    return c;
}

inline bool SnapGoalToWalkableInCaptureZone(const NavMeshHeader& hdr,
                                            const NavSemanticMap* nav_sem,
                                            int32_t goal_id,
                                            const Vec3& gpos,
                                            float ref_y,
                                            const IBf1Runtime* rt,
                                            Vec3& out_pos) noexcept {
    auto try_header = [&](const NavMeshHeader& h) noexcept -> bool {
        if (!h.valid) {
            return false;
        }
        const NavCellSample center_smp = TerrainMap::SampleAt(h, gpos.x, ref_y, gpos.z);
        if (center_smp.valid && center_smp.walkable && Popcount8Local(center_smp.conn_mask) >= 3 &&
            std::fabs(center_smp.height - ref_y) <= 6.5f) {
            const Vec3 pt{gpos.x, center_smp.height, gpos.z};
            if (rt == nullptr || rt->IsPointInGoalCaptureZone(goal_id, pt)) {
                out_pos = pt;
                return true;
            }
        }

        bool found = false;
        float best_score = 1e9f;
        Vec3 best_pt{};
        static constexpr float kRings[5] = {2.0f, 4.0f, 6.0f, 8.0f, 10.0f};
        static constexpr float kPi = 3.14159265f;
        for (int32_t ri = 0; ri < 5; ++ri) {
            const float r = kRings[ri];
            for (int32_t ai = 0; ai < 12; ++ai) {
                const float ang = static_cast<float>(ai) * (kPi / 6.0f);
                const float px = gpos.x + std::cos(ang) * r;
                const float pz = gpos.z + std::sin(ang) * r;
                const NavCellSample smp = TerrainMap::SampleAt(h, px, ref_y, pz);
                if (!smp.valid || !smp.walkable) {
                    continue;
                }
                const int32_t pc = Popcount8Local(smp.conn_mask);
                if (pc < 3) {
                    continue;
                }
                const float dy = std::fabs(smp.height - ref_y);
                if (dy > 9.5f) {
                    continue;
                }
                const Vec3 pt{px, smp.height, pz};
                if (rt != nullptr && !rt->IsPointInGoalCaptureZone(goal_id, pt)) {
                    continue;
                }
                const float score = r + 0.5f * dy - ((pc >= 4) ? 3.0f : 0.0f);
                if (score < best_score) {
                    best_score = score;
                    best_pt = pt;
                    found = true;
                }
            }
            if (found && best_score <= r + 1.0f) {
                break;
            }
        }
        if (found) {
            out_pos = best_pt;
            return true;
        }

        // 山地大高差/悬空旗杆二轮兜底：SampleAt 内部限制 dy<=2.5m，若全圈未命中则通过 ProjectToWalkableTps (max_dy=9.5m) 贴齐真实斜坡可走层
        auto try_slope_pt = [&](float px, float pz, float ring_r) noexcept {
            Vec3 snapped{};
            if (!TerrainMap::ProjectToWalkableTps(h, Vec3{px, ref_y, pz}, false, false, snapped)) {
                return;
            }
            const float dy = std::fabs(snapped.y - ref_y);
            if (dy > 9.5f) {
                return;
            }
            if (rt != nullptr && !rt->IsPointInGoalCaptureZone(goal_id, snapped)) {
                return;
            }
            const NavCellSample chk = TerrainMap::SampleAt(h, snapped.x, snapped.y, snapped.z);
            const int32_t pc = (chk.valid && chk.walkable) ? Popcount8Local(chk.conn_mask) : 3;
            if (pc < 3) {
                return;
            }
            const float score = ring_r + 0.5f * dy - ((pc >= 4) ? 3.0f : 0.0f);
            if (score < best_score) {
                best_score = score;
                best_pt = snapped;
                found = true;
            }
        };
        try_slope_pt(gpos.x, gpos.z, 0.0f);
        if (!found) {
            for (int32_t ri = 0; ri < 5; ++ri) {
                const float r = kRings[ri];
                for (int32_t ai = 0; ai < 8; ++ai) {
                    const float ang = static_cast<float>(ai) * (kPi / 4.0f);
                    try_slope_pt(gpos.x + std::cos(ang) * r, gpos.z + std::sin(ang) * r, r);
                }
                if (found) {
                    break;
                }
            }
        }
        if (found) {
            out_pos = best_pt;
            return true;
        }
        return false;
    };

    if (try_header(hdr)) {
        return true;
    }
    if (nav_sem != nullptr) {
        NavMeshHeader alt_hdr{};
        if (nav_sem->ResolveHeaderForPoint(nullptr, gpos.x, gpos.z, alt_hdr) &&
            alt_hdr.nav_id != hdr.nav_id && try_header(alt_hdr)) {
            return true;
        }
    }
    return false;
}

} // namespace

void L1Director::UpdateOpsAutoBalance(const BrainSharedState& shared, uint64_t now_tick) noexcept {
    // v2.1.1 红队定稿: 行动模式攻守滑块正交解耦（单边手动绝不关闭对侧自动平衡），
    // 仅驱动非越界感知杠杆（虚拟等级偏移 [-35,+35]、Hook N 兵种比例、战术封烟冷却）。
    if (!operations_mode_) {
        ops_eff_atk_strength_ = NormalizeOpsStrength(shared.ops_atk_strength);
        ops_eff_def_strength_ = NormalizeOpsStrength(shared.ops_def_strength);
        g_l1_ops_atk_strength = ops_eff_atk_strength_;
        g_l1_ops_def_strength = ops_eff_def_strength_;
        return;
    }

    int32_t flag_cnt = PopCount64(ops_active_union_);
    if (flag_cnt < 1) flag_cnt = 1;
    if (flag_cnt > 3) flag_cnt = 3;

    // 3 档真僵局阈值 (30Hz ticks):
    //   1/2 旗扇区: 1.5m (2700t) / 2.5m (4500t) / 4.0m (7200t)
    //   3 旗大扇区: 进攻兵力被 3 路稀释最易消耗光营票，提速至 1.0m (1800t) / 1.8m (3240t) / 3.0m (5400t)
    const uint64_t t1_ticks = (flag_cnt <= 2) ? 2700ULL : 1800ULL;
    const uint64_t t2_ticks = (flag_cnt <= 2) ? 4500ULL : 3240ULL;
    const uint64_t t3_ticks = (flag_cnt <= 2) ? 7200ULL : 5400ULL;

    uint8_t target_tier = ops_auto_atk_tier_;
    if (ops_auto_deadlock_ticks_ >= t3_ticks) {
        target_tier = 3U;
    } else if (ops_auto_deadlock_ticks_ >= t2_ticks && target_tier < 2U) {
        target_tier = 2U;
    } else if (ops_auto_deadlock_ticks_ >= t1_ticks && target_tier < 1U) {
        target_tier = 1U;
    }
    if (target_tier > ops_auto_atk_tier_) {
        ops_auto_atk_tier_ = target_tier;
    }

    // 关闭默认守方自动加 buff (ops_auto_def_boost_active_)，避免非紧凑大图防守铁壁化
    ops_auto_def_boost_active_ = false;

    int32_t auto_atk = 100;
    int32_t auto_def = 100;
    if (ops_auto_atk_tier_ >= 3U) {
        auto_atk = 150;
        auto_def = 65;
    } else if (ops_auto_atk_tier_ == 2U) {
        auto_atk = 132;
        auto_def = 80;
    } else if (ops_auto_atk_tier_ == 1U) {
        auto_atk = 118;
        auto_def = 92;
    }

    // 实时载具抽血动态补偿（全图泛用、零图名硬编码、零越界感知）：
    // 统计存活 Bot 中「载具占用数 (in_vehicle)」与「实际地面步兵数 (!in_vehicle)」：
    // 仅当进攻方因飞艇/飞机/火炮卡车等载具抽血导致地面冲锋步兵净少于守方 >= 4 人时，
    // 按 true_drain = min(def_ground - atk_ground, atk_in_veh - def_in_veh) 实时补强攻方并微降守方；
    // 一旦载具被毁/地面兵力恢复，补偿当帧自动回落归零！
    if ((attacker_team_ == 1 || attacker_team_ == 2) &&
        (defender_team_ == 1 || defender_team_ == 2) &&
        attacker_team_ != defender_team_) {
        int32_t atk_alive = 0;
        int32_t def_alive = 0;
        int32_t atk_in_veh = 0;
        int32_t def_in_veh = 0;
        for (int32_t i = 0; i < cached_bot_count_; ++i) {
            const BotSnapshot& b = bots_[i];
            if (!b.valid || !b.alive) {
                continue;
            }
            if (b.team == attacker_team_) {
                ++atk_alive;
                if (b.in_vehicle) ++atk_in_veh;
            } else if (b.team == defender_team_) {
                ++def_alive;
                if (b.in_vehicle) ++def_in_veh;
            }
        }
        if (atk_alive >= 4 && def_alive >= 4) {
            const int32_t atk_ground = atk_alive - atk_in_veh;
            const int32_t def_ground = def_alive - def_in_veh;
            const int32_t raw_inf_def = (def_ground > atk_ground) ? (def_ground - atk_ground) : 0;
            const int32_t veh_drain   = (atk_in_veh > def_in_veh) ? (atk_in_veh - def_in_veh) : 0;
            const int32_t true_drain  = (raw_inf_def < veh_drain) ? raw_inf_def : veh_drain;
            if (true_drain >= 4) {
                const int32_t drain_atk_boost = std::min(20, (true_drain - 2) * 2);
                const int32_t drain_def_cut   = std::min(10, true_drain - 2);
                auto_atk = std::min(150, auto_atk + drain_atk_boost);
                auto_def = std::max(50, auto_def - drain_def_cut);
            }
        }
    }

    // 攻守独立生效：单侧设为非 0 时只覆盖该侧，对侧（为 0）继续按自动平衡动态调节（100% 零冲突、零叠加）
    ops_eff_atk_strength_ = (shared.ops_atk_strength != 0U)
                                ? NormalizeOpsStrength(shared.ops_atk_strength)
                                : auto_atk;
    ops_eff_def_strength_ = (shared.ops_def_strength != 0U)
                                ? NormalizeOpsStrength(shared.ops_def_strength)
                                : auto_def;
    g_l1_ops_atk_strength = ops_eff_atk_strength_;
    g_l1_ops_def_strength = ops_eff_def_strength_;
    (void)now_tick;
}

void L1Director::OnFrameTick(IBf1Runtime& rt,
                             BrainSharedState& shared,
                             L2ShadowPath& l2,
                             BrainTelemetry& telemetry) noexcept {
    g_l1_ops_atk_strength = NormalizeOpsStrength(shared.ops_atk_strength);
    g_l1_ops_def_strength = NormalizeOpsStrength(shared.ops_def_strength);
    RefreshFrameSnapshots(rt, shared);

    const uint64_t now_tick = rt.GetNowTick();
    UpdateOpsAutoBalance(shared, now_tick);

    // 刷新每 bot 小目标仇恨到期时间戳 (3.0s = 90 ticks 仇恨粘滞)
    for (int32_t i = 0; i < cached_bot_count_; ++i) {
        const BotSnapshot& b = bots_[i];
        if (!b.valid || !b.alive) {
            micro_threat_until_[i] = 0ULL;
            tactical_[i].no_path_ticks = 0U;
            tactical_[i].core_escape_retries = 0U;
            tactical_[i].last_core_escape_tick = 0ULL;
            continue;
        }
        const bool close_lock = (b.combat_state == 1U) && (Dist2D(b.pos, b.combat_target_pos) <= 28.0f);
        if (b.visible != 0U || close_lock) {
            micro_threat_until_[i] = now_tick + 90ULL;
            tactical_[i].last_combat_tick = now_tick;
        }
    }
    for (int32_t i = cached_bot_count_; i < MAX_BOTS; ++i) {
        micro_threat_until_[i] = 0ULL;
    }

    const uint32_t interval = (shared.rebalance_interval_ticks > 0U) ? shared.rebalance_interval_ticks : 30U;

    if (!solved_once_ || now_tick < last_solve_tick_ || (now_tick - last_solve_tick_) >= interval) {
        SolveAllTeams(rt, shared, l2, telemetry, now_tick);
        last_solve_tick_ = now_tick;
        solved_once_     = true;
    }

    // v2.1.1 红队单点权威门控 (BLOCKER-01/03/05/06):
    // 行动模式 (OpsPassthrough) 与非征服小模式 (OtherPassthrough) 100% 退出 BotNav 写控制层，
    // 严禁写 target_pos / ClearBotPath / tps_protect_mask，仅只读镜像原生 nav->goal 供封烟/遥测使用！
    if (!IsNavWriteAllowed()) {
        shared.tps_protect_mask[0] = 0ULL;
        shared.tps_protect_mask[1] = 0ULL;
        const uint64_t act_mask = (ops_active_union_ != 0ULL) ? ops_active_union_ : (team_goal_mask_[0] | team_goal_mask_[1]);
        for (int32_t i = 0; i < MAX_BOTS; ++i) {
            ops_is_guard_bot_[i]    = false;
            tactical_[i].hold_until = 0ULL;
            const BotSnapshot& b = bots_[i];
            if (i < cached_bot_count_ && b.valid && b.alive) {
                const bool is_retreating_def =
                    operations_mode_ && ops_director_on_ && ops_retreat_active_ &&
                    (b.team == defender_team_) &&
                    (((i < 64) && (((ops_retreating_def_mask_ >> static_cast<uint32_t>(i)) & 1ULL) != 0ULL)) ||
                     IsPointNearPrevOpsSector(b.pos) ||
                     rt.IsPointInPrevOpsSector(b.pos));
                ops_retreating_bot_[i] = is_retreating_def;
                const BotNav* bnav = rt.GetBotNav(i, shared.guard_skips);
                int32_t ro_goal = (bnav != nullptr && bnav->goal >= 0 && bnav->goal < cached_goal_count_ &&
                                   goals_[bnav->goal].valid && IsGoalAllowedForTeam(b.team, bnav->goal))
                                      ? bnav->goal
                                      : -1;
                if (ro_goal < 0 && operations_mode_) {
                    // 纯只读回退（绝不写 BotNav）：仅在原生 nav->goal==-1 时为战术封烟/HQ复活提供最近活跃目标旗参考
                    float best_d = 1e9f;
                    int32_t fallback_any = -1;
                    float best_any = 1e9f;
                    for (int32_t g = 0; g < cached_goal_count_; ++g) {
                        if (!goals_[g].valid) continue;
                        if (act_mask != 0ULL && ((act_mask >> static_cast<uint32_t>(g)) & 1ULL) == 0ULL) continue;
                        const float dg = Dist2D(b.pos, goals_[g].pos);
                        if (dg < best_any) { best_any = dg; fallback_any = g; }
                        if (b.team == attacker_team_ && goals_[g].owner != b.team && dg < best_d) {
                            best_d = dg;
                            ro_goal = g;
                        }
                    }
                    if (ro_goal < 0) ro_goal = fallback_any;
                }
                bot_assigned_goal_[i] = ro_goal;
            } else {
                ops_retreating_bot_[i] = false;
                bot_assigned_goal_[i]  = -1;
            }
        }
        if (nav_sem_ != nullptr) {
            nav_sem_->SetAmiensBridgeRelayMask(0ULL);
        }
        return;
    }

    // 常规换标窗口 + Stage B (L2 兵种 Utility + L3 近似 TPS 战术站位同步)
    // Stage A (GM §3.4): 对正在异步寻路 (search_started!=0) 的强制清槽操作限流每帧 <= 3 次，保护原生 6-slot A* 预算
    // 议题 5: 跨难度相对排名侧翼分流（保留 >=1/3 最低均级小队走 lane 2 正面主攻，杜绝全高阶局正面清空）
    uint8_t bot_flank_lane_map[MAX_BOTS]{};
    for (int32_t i = 0; i < cached_bot_count_; ++i) {
        const uint32_t skey = (bots_[i].squad_id != 0U) ? bots_[i].squad_id : virtual_squad_id_[i];
        bot_flank_lane_map[i] = static_cast<uint8_t>(((skey * 2654435761U) >> 24) % 3U);
    }
    for (int32_t tslot_flk = 0; tslot_flk < 2; ++tslot_flk) {
        const int32_t team_id = tslot_flk + 1;
        struct FlankSqInfo {
            uint32_t key      = 0U;
            int32_t  rank_sum = 0;
            int32_t  cnt      = 0;
            float    avg_rank = 0.0f;
        };
        FlankSqInfo sqs[MAX_SQUADS_PER_TEAM]{};
        int32_t sq_cnt = 0;
        for (int32_t i = 0; i < cached_bot_count_; ++i) {
            const BotSnapshot& b = bots_[i];
            if (!b.valid || !b.alive || b.team != team_id) continue;
            const uint32_t skey = (b.squad_id != 0U) ? b.squad_id : virtual_squad_id_[i];
            int32_t found = -1;
            for (int32_t s = 0; s < sq_cnt; ++s) {
                if (sqs[s].key == skey) {
                    found = s;
                    break;
                }
            }
            if (found < 0) {
                if (sq_cnt >= MAX_SQUADS_PER_TEAM) continue;
                found = sq_cnt++;
                sqs[found].key = skey;
            }
            sqs[found].rank_sum += static_cast<int32_t>(bot_ranks_[i]);
            ++sqs[found].cnt;
        }
        if (sq_cnt >= 2) {
            float min_avg = 1e9f;
            float max_avg = -1e9f;
            for (int32_t s = 0; s < sq_cnt; ++s) {
                sqs[s].avg_rank = (sqs[s].cnt > 0)
                                      ? (static_cast<float>(sqs[s].rank_sum) / static_cast<float>(sqs[s].cnt))
                                      : 0.0f;
                if (sqs[s].avg_rank < min_avg) min_avg = sqs[s].avg_rank;
                if (sqs[s].avg_rank > max_avg) max_avg = sqs[s].avg_rank;
            }
            const bool has_rank_spread = (max_avg - min_avg) >= 10.0f;
            int32_t order[MAX_SQUADS_PER_TEAM]{};
            for (int32_t s = 0; s < sq_cnt; ++s) order[s] = s;
            std::sort(order, order + sq_cnt, [&](int32_t a, int32_t b) {
                if (has_rank_spread && std::fabs(sqs[a].avg_rank - sqs[b].avg_rank) > 1e-3f) {
                    return sqs[a].avg_rank > sqs[b].avg_rank;
                }
                return sqs[a].key < sqs[b].key;
            });
            // 议题 5 修正: 高阶精锐小队按 {lane 0 侧翼, lane 2 正面突围, lane 1 侧翼} 交错分配，
            // 既让高阶小队绕敌侧翼/后方袭击，也绝不禁止高阶小队带头正面突围（全同级/混编均保持 1/3 正面 + 2/3 侧翼）
            static constexpr uint8_t kLaneCycle[3] = {0U, 2U, 1U};
            uint8_t sq_lane[MAX_SQUADS_PER_TEAM]{};
            for (int32_t pos = 0; pos < sq_cnt; ++pos) {
                sq_lane[order[pos]] = kLaneCycle[pos % 3];
            }
            for (int32_t i = 0; i < cached_bot_count_; ++i) {
                const BotSnapshot& b = bots_[i];
                if (!b.valid || !b.alive || b.team != team_id) continue;
                const uint32_t skey = (b.squad_id != 0U) ? b.squad_id : virtual_squad_id_[i];
                for (int32_t s = 0; s < sq_cnt; ++s) {
                    if (sqs[s].key == skey) {
                        bot_flank_lane_map[i] = sq_lane[s];
                        break;
                    }
                }
            }
        }
    }

    int32_t forced_clears_this_frame = 0;
    const bool amiens_diag_frame = (nav_sem_ != nullptr) && nav_sem_->IsAmiensCdActive();
    uint32_t amiens_live_above_672 = 0U;
    for (int32_t i = 0; i < cached_bot_count_; ++i) {
        const BotSnapshot& b = bots_[i];
        if (!b.valid || !b.alive) {
            SetTpsProtectBit(shared, i, false);
            continue;
        }
        if (amiens_diag_frame && std::isfinite(b.pos.y) && b.pos.y >= 67.2f) {
            ++amiens_live_above_672;
        }
        // 更新小队纯拓扑分流通道 (0=战壕/近墙, 1=建筑/二楼, 2=常规正面)
        tactical_[i].squad_flank_lane = bot_flank_lane_map[i];

        // Stage 3 遥测：支援/侦察二楼 TPS 实机抵达统计（非亚眠保持水平 <=5.0m 且高度差 <=1.8m；亚眠放宽实机二楼判达）
        if (tactical_[i].has_tps && tactical_[i].tps_is_upper && !tactical_[i].tps_upper_arrived) {
            const bool amiens_arr_mode = (nav_sem_ != nullptr) && nav_sem_->IsAmiensCdActive();
            const int32_t ug = tactical_[i].tps_goal_id;
            const float d2d_up = Dist2D(b.pos, tactical_[i].tps_pos);
            const float dy_up  = std::fabs(b.pos.y - tactical_[i].tps_pos.y);
            bool reached_upper = false;
            if (amiens_arr_mode) {
                const bool near_window = (d2d_up <= 8.0f && dy_up <= 1.8f);
                const bool high_enough =
                    (ug >= 0 && ug < MAX_GOALS) &&
                    (b.pos.y >= goals_[ug].pos.y + 2.4f);
                const bool on_upper_floor = high_enough && (d2d_up <= 18.0f);
                Vec3 dummy_upper{};
                const bool on_upper_node =
                    high_enough &&
                    nav_sem_->ValidateAmiensUpperTps(b.pos, goals_[ug].pos, dummy_upper,
                                                     s_amiens_route[i].upper_nav_id);
                reached_upper = near_window || on_upper_floor || on_upper_node;
            } else {
                reached_upper = (d2d_up <= 5.0f && dy_up <= 1.8f);
            }
            if (reached_upper) {
                tactical_[i].tps_upper_arrived = true;
                ++shared.upper_tps_arrivals;
                if (ug >= 0 && ug < MAX_GOALS) {
                    ++atk_upper_arrivals_[ug];
                    if (atk_upper_arrivals_[ug] * 10U >= atk_upper_assigns_[ug]) {
                        atk_upper_tripped_[ug] = false;
                    }
                    if (amiens_arr_mode) {
                        ++s_amiens_goal_cb[ug].arrivals;
                        s_amiens_goal_cb[ug].blocked_until = 0ULL;
                        ++g_v04_amiens_diag.arrived_2f_cnt;
                    }
                }
            }
        }

        BotNav* nav = rt.GetBotNav(i, shared.guard_skips);
        if (nav == nullptr) {
            SetTpsProtectBit(shared, i, false);
            continue;
        }

        // Stage 3 硬兜底：即便处于接敌/微威胁窗口，也绝不把已切换目标的 Bot 的 tps_slots 误清为 g=-1/up=0；
        // 仅在真正开火/微威胁时跳过直接写 nav->target_pos，同时保持 tps_slots 与 up_mask 实时同步！
        const bool in_combat_window = (b.visible != 0U) || HasActiveMicroThreat(i, now_tick);
        const int32_t spawn_locked_goal = QueryBotSpawnGoalLock(i, b.team, now_tick);
        int32_t assigned = (spawn_locked_goal >= 0) ? spawn_locked_goal : bot_assigned_goal_[i];
        if (spawn_locked_goal >= 0) {
            bot_assigned_goal_[i] = spawn_locked_goal;
        }
        if (assigned < 0 || assigned >= cached_goal_count_ || !goals_[assigned].valid ||
            !IsGoalAllowedForTeam(b.team, assigned)) {
            if (nav->goal < 0 || nav->goal >= cached_goal_count_ || !goals_[nav->goal].valid) {
                SetTpsProtectBit(shared, i, false);
                continue;
            }
            assigned = nav->goal;
        }

        if (assigned >= 0 && assigned < MAX_GOALS && bot_goal_ban_until_[i][assigned] > now_tick) {
            SetTpsProtectBit(shared, i, false);
            continue; // v2.1.1 征服防乒乓: 15s 失败旗拉黑期内禁止 OnFrameTick 把死旗写回！
        }

        // 仅 ConquestFull 路径（Ops/Other 已在上方单一门控早退），彻底切除行动模式副本与 30Hz 强清路！
        ops_retreating_bot_[i] = false;
        const int32_t tslot = TeamToSlot(b.team);
        const bool path_exhausted = (nav->point_count > 0) && (nav->cur_wp_idx >= nav->point_count);
        const bool in_write_cooldown =
            (nav->goal >= 0) &&
            (nav->goal != assigned) &&
            (nav->in_goal_core == 0U) &&
            (tactical_[i].last_written_goal_id == assigned) &&
            (tactical_[i].last_goal_write_tick != 0ULL) &&
            (now_tick < tactical_[i].last_goal_write_tick + 150ULL);
        const bool spawn_lock_redirect = (spawn_locked_goal >= 0) && (nav->goal != spawn_locked_goal);
        const bool can_switch_goal_now =
            !(nav->override_active != 0U && nav->override_goal > 0) &&
            (nav->search_started == 0U) &&
            (spawn_lock_redirect ||
             (((nav->goal < 0) || (nav->point_count == 0) || path_exhausted || (nav->in_goal_core != 0U)) && !in_write_cooldown));
        const int32_t tps_goal =
            ((nav->goal == assigned) || can_switch_goal_now ||
             nav->goal < 0 || nav->goal >= cached_goal_count_ || !goals_[nav->goal].valid)
                ? assigned
                : nav->goal;

        const bool goal_needs_cap_fill =
            (tslot >= 0) &&
            (goals_[tps_goal].owner != b.team || goals_[tps_goal].progress < 96.0f || urgent_cap_goal_[tslot][tps_goal]) &&
            ((team_goal_assault_cap_cnt_[tslot][tps_goal] == 0) ||
             (operations_mode_ && ops_director_on_ && b.team == attacker_team_ &&
              goals_[tps_goal].owner != b.team && goal_in_cap_count_[tslot][tps_goal] < 2));

        UpdateTacticalPositionForBot(i, tps_goal, now_tick, nav, goal_needs_cap_fill, shared, &rt);

        if (tactical_[i].has_tps && (nav->goal == tps_goal || can_switch_goal_now) &&
            nav->fail_count == 0U && tactical_[i].fallback_level < 3U) {
            if (!tactical_[i].tps_validated || tactical_[i].tps_valid_nav_ptr != nav->navmesh_ptr) {
                Vec3 safe_tps{};
                bool valid_ok = ValidateTpsOnNav(*nav, nav_sem_, tactical_[i].tps_pos, goals_[tps_goal].pos, safe_tps);
                if (valid_ok && operations_mode_ && ops_director_on_ &&
                    b.team == attacker_team_ && goals_[tps_goal].owner != b.team &&
                    tactical_[i].intent == TacticalIntent::CAP_CORE && !tactical_[i].tps_is_upper &&
                    !rt.IsPointInGoalCaptureZone(tps_goal, safe_tps)) {
                    valid_ok = false;
                }
                tactical_[i].tps_valid_ok      = valid_ok;
                tactical_[i].tps_validated     = true;
                tactical_[i].tps_valid_nav_ptr = nav->navmesh_ptr;
                if (tactical_[i].tps_valid_ok) {
                    tactical_[i].tps_pos = safe_tps;
                }
            }
            if (tactical_[i].tps_valid_ok) {
                const Vec3& safe_tps = tactical_[i].tps_pos;
                const bool amiens_on = (nav_sem_ != nullptr) && nav_sem_->IsAmiensCdActive();
                const Vec3 active_nav_tps =
                    amiens_on ? ResolveAmiensActiveNavTarget(i, b.pos, goals_[tps_goal].pos, *nav, nav_sem_, tactical_[i].tps_is_upper, safe_tps)
                              : safe_tps;
                AmiensBotUpperRoute& route = s_amiens_route[i];
                const bool active_bridge =
                    amiens_on && !tactical_[i].tps_is_upper && route.is_bridge_relay &&
                    route.bridge_goal_id == tps_goal && route.bridge_stage > 0U && route.bridge_stage < 3U;
                const bool is_up =
                    (tactical_[i].tps_is_upper &&
                     (Dist2D(b.pos, amiens_on ? safe_tps : active_nav_tps) <= (amiens_on ? 60.0f : 65.0f))) ||
                    active_bridge;
                SetTpsProtectBit(shared, i, true, tps_goal, active_nav_tps, is_up);

                // S4.5-Amiens + Patch B: <=50m 入圈单次重算 + 切入二段/跨桥单次重算 + 下楼/换窗重算（半途爬楼禁止 U-turn 拆路）
                if (amiens_on && !in_combat_window &&
                    nav->search_started == 0U && nav->fail_count == 0U && nav->override_active == 0U &&
                    forced_clears_this_frame < 3) {
                    const bool active_is_safe_tps =
                        (std::fabs(active_nav_tps.x - safe_tps.x) < 1e-3f) &&
                        (std::fabs(active_nav_tps.y - safe_tps.y) < 1e-3f) &&
                        (std::fabs(active_nav_tps.z - safe_tps.z) < 1e-3f);
                    const bool am_mid_climb =
                        tactical_[i].tps_is_upper && route.has_portal &&
                        tactical_[i].arrived_tick == 0ULL && (b.pos.y > route.entry_1f.y + 0.4f);
                    const bool need_inrange_clear =
                        (tactical_[i].tps_is_upper || active_bridge) && !route.inrange_replanned &&
                        (Dist2D(b.pos, active_nav_tps) <= 65.0f);
                    const bool need_stage2_clear =
                        ((tactical_[i].tps_is_upper && route.has_portal && (route.upper_nav_id != 0U) &&
                          !route.stage2_replanned && active_is_safe_tps && (b.pos.y < safe_tps.y - 1.2f)) ||
                         (active_bridge && route.bridge_stage == 2U && !route.stage2_replanned));
                    const bool need_drop_clear = route.pending_drop_replan && !am_mid_climb;
                    if (need_inrange_clear || need_stage2_clear || need_drop_clear) {
                        if (need_inrange_clear) {
                            route.inrange_replanned = true;
                        }
                        if (need_stage2_clear) {
                            route.stage2_replanned = true;
                            g_v04_amiens_diag.last_target_nav_id = route.upper_nav_id;
                            ++g_v04_amiens_diag.stage2_triggers;
                        }
                        if (need_drop_clear) {
                            route.pending_drop_replan = false;
                        }
                        if (nav->point_count > 0) {
                            rt.ClearBotPath(i, 0);
                            ++forced_clears_this_frame;
                            ++shared.l1_clear_path_calls;
                        }
                        nav->target_pos       = active_nav_tps;
                        nav->next_replan_tick = now_tick;
                        SetTpsProtectBit(shared, i, true, tps_goal, active_nav_tps, is_up);
                        ++shared.l1_goal_writes;
                    }
                }

                const float dy_tgt = std::fabs(nav->target_pos.y - active_nav_tps.y);
                const bool tgt_shifted = (Dist2D(nav->target_pos, active_nav_tps) >= 1.5f || dy_tgt >= 1.2f);
                const bool exhausted_need_replan =
                    path_exhausted && (tgt_shifted || Dist2D(b.pos, active_nav_tps) >= 2.2f);
                if (!in_combat_window &&
                    nav->search_started == 0U && nav->in_goal_core == 0U &&
                    nav->override_active == 0U &&
                    ((nav->point_count == 0 && tgt_shifted) || exhausted_need_replan)) {
                    if (path_exhausted || nav->point_count > 0) {
                        rt.ClearBotPath(i, 0);
                        nav->point_count  = 0;
                        nav->cur_wp_idx   = 0;
                        ++shared.l1_clear_path_calls;
                    }
                    nav->target_pos       = active_nav_tps;
                    nav->next_replan_tick = now_tick;
                    ++shared.l1_goal_writes;
                }
            } else {
                SetTpsProtectBit(shared, i, false);
                const float dy_goal = std::fabs(nav->target_pos.y - goals_[tps_goal].pos.y);
                const bool goal_shifted = (Dist2D(nav->target_pos, goals_[tps_goal].pos) >= 1.5f || dy_goal >= 1.2f);
                const bool goal_exhausted_replan =
                    path_exhausted && (goal_shifted || Dist2D(b.pos, goals_[tps_goal].pos) >= 2.2f);
                if (!in_combat_window &&
                    nav->search_started == 0U && nav->in_goal_core == 0U &&
                    nav->override_active == 0U &&
                    ((nav->point_count == 0 && goal_shifted) || goal_exhausted_replan)) {
                    if (path_exhausted) {
                        rt.ClearBotPath(i, 0);
                        nav->point_count  = 0;
                        nav->cur_wp_idx   = 0;
                        ++shared.l1_clear_path_calls;
                    }
                    nav->target_pos       = goals_[tps_goal].pos;
                    nav->next_replan_tick = now_tick;
                    ++shared.l1_goal_writes;
                }
            }
        } else {
            SetTpsProtectBit(shared, i, false);
        }
    }
    for (int32_t i = cached_bot_count_; i < MAX_BOTS; ++i) {
        SetTpsProtectBit(shared, i, false);
    }
    if (nav_sem_ != nullptr) {
        uint64_t bridge_mask = 0ULL;
        if (nav_sem_->IsAmiensCdActive()) {
            const int32_t lim = (std::min)(cached_bot_count_, 64);
            for (int32_t i = 0; i < lim; ++i) {
                if (bots_[i].valid && bots_[i].alive &&
                    s_amiens_route[i].is_bridge_relay &&
                    s_amiens_route[i].bridge_stage > 0U &&
                    s_amiens_route[i].bridge_stage < 3U) {
                    bridge_mask |= (1ULL << static_cast<uint32_t>(i));
                }
            }
        }
        nav_sem_->SetAmiensBridgeRelayMask(bridge_mask);
    }
    if (amiens_diag_frame) {
        g_v04_amiens_diag.live_bots_y_above_672 = amiens_live_above_672;
    }
}

bool L1Director::IsGoalAllowedForTeam(int32_t team, int32_t goal_id) const noexcept {
    if (goal_id < 0 || goal_id >= MAX_GOALS) {
        return false;
    }
    const int32_t tslot = TeamToSlot(team);
    if (tslot < 0) {
        return true;
    }
    uint64_t mask = team_goal_mask_[tslot];
    if (!ops_latched_) {
        if (mask == 0ULL) {
            return true; // 兼容单测/未初始化位掩码
        }
        return ((mask >> static_cast<uint32_t>(goal_id)) & 1ULL) != 0ULL;
    }
    // S4-1: 行动模式已锁存时，瞬空掩码严禁返回 true，强制改读防抖缓存 ops_stable_mask_
    if (mask == 0ULL) {
        mask = ops_stable_mask_[tslot];
        if (mask == 0ULL) {
            return false;
        }
    }
    return ((mask >> static_cast<uint32_t>(goal_id)) & 1ULL) != 0ULL;
}

void L1Director::SolveAllTeams(IBf1Runtime& rt,
                               BrainSharedState& shared,
                               L2ShadowPath& l2,
                               BrainTelemetry& telemetry,
                               uint64_t now_tick) noexcept {
    (void)l2;
    const uint64_t dt_ticks =
        (solved_once_ && now_tick > last_solve_tick_) ? (now_tick - last_solve_tick_) : 1ULL;
    capture_pressure_on_ = ((shared.phase1_flags & kPhase1FlagCapturePressure) != 0U);
    ops_director_on_     = ((shared.phase2_flags & kPhase2FlagOpsDirector) != 0U);
    ops_def_depth_on_    = ((shared.phase2_flags & kPhase2FlagOpsDefDepth) != 0U);

    cached_goal_count_ = rt.GetGoalCount();
    if (cached_goal_count_ < 0) cached_goal_count_ = 0;
    if (cached_goal_count_ > MAX_GOALS) cached_goal_count_ = MAX_GOALS;
    team_goal_mask_[0] = rt.ReadTeamGoalMask(1);
    team_goal_mask_[1] = rt.ReadTeamGoalMask(2);
    // v2.1.1 红队修复 (BLOCKER-04): 屏蔽 0xFFFFFFFF 全 1 回退掩码投毒（misaka v0.5.1 行动模式下 t1/t2_mask==0 回退 0xFFFFFFFF）
    const bool mask_is_all_ones_fallback =
        ((team_goal_mask_[0] & 0xFFFFFFFFULL) == 0xFFFFFFFFULL) &&
        ((team_goal_mask_[1] & 0xFFFFFFFFULL) == 0xFFFFFFFFULL);
    if (mask_is_all_ones_fallback) {
        team_goal_mask_[0] = 0ULL;
        team_goal_mask_[1] = 0ULL;
    }

    int32_t valid_goals = 0;
    int32_t valid_allowed_union = 0;
    uint64_t valid_flags_mask = 0ULL;
    int32_t locked_owner_cnt[2]{0, 0};
    const uint64_t mask_union = team_goal_mask_[0] | team_goal_mask_[1];
    for (int32_t g = 0; g < cached_goal_count_; ++g) {
        GoalInfo info{};
        if (rt.ReadGoal(g, info, shared.guard_skips)) {
            info.id = g;
            goals_[g] = info;
            if (info.valid) {
                ++valid_goals;
                valid_flags_mask |= (1ULL << static_cast<uint32_t>(g));
                if (mask_union != 0ULL && ((mask_union >> static_cast<uint32_t>(g)) & 1ULL) != 0ULL) {
                    ++valid_allowed_union;
                }
            } else {
                if (info.owner == 1) ++locked_owner_cnt[0];
                else if (info.owner == 2) ++locked_owner_cnt[1];
            }
        } else {
            goals_[g] = GoalInfo{};
            goals_[g].id = g;
        }
    }
    for (int32_t g = cached_goal_count_; g < MAX_GOALS; ++g) {
        goals_[g] = GoalInfo{};
        goals_[g].id = g;
    }
    const int32_t valid_flags_cnt = valid_goals;

    uint64_t effective_union = 0ULL;
    if (mask_union != 0ULL) {
        effective_union = mask_union & valid_flags_mask;
        if (effective_union == 0ULL) {
            effective_union = mask_union; // 兼容仅靠掩码的离线测试
        }
    } else {
        effective_union = valid_flags_mask;
    }
    const int32_t eff_cnt = PopCount64(effective_union);

    OpsSectorInfo ops_info_mode{};
    const bool has_ops_info_mode = rt.ReadOpsSectorInfo(ops_info_mode);
    native_mode_word_ = ops_info_mode.native_mode_word;

    if (!ops_director_on_) {
        // 门控零回归铁律：未开启 kPhase2FlagOpsDirector 时 100% 保持既有行为
        operations_mode_ = (native_mode_word_ == 2U) ||
                           (capture_pressure_on_ && (mask_union != 0ULL) &&
                            (valid_allowed_union >= 1 && valid_allowed_union <= 3));
    } else {
        // S4-1 + S5-2 模式硬隔离：三通道真值判定 + 非行动模式强制解闩归零 + 换扇区三态防抖
        const OpsSectorInfo& ops_info = ops_info_mode;
        const bool has_ops_info = has_ops_info_mode;
        const bool explicit_non_ops =
            (ops_info.native_mode_word != 0U && ops_info.native_mode_word != 2U) ||
            (!has_ops_info && eff_cnt >= 4 && ops_info.native_mode_word != 2U);
        const bool native_ok = !explicit_non_ops && has_ops_info && ops_info.valid;
        if (explicit_non_ops) {
            ops_latched_             = false;
            ops_native_mgr_ok_       = false;
            ops_prev_poly_count_     = 0U;
            ops_retreat_active_      = false;
            ops_retreating_def_mask_ = 0ULL;
            defender_team_           = 0;
            attacker_team_           = 0;
            ops_active_union_        = 0ULL;
            ops_prev_union_          = 0ULL;
            ops_pending_union_       = 0ULL;
            ops_pending_union_ticks_ = 0ULL;
            ops_mask_blackout_       = false;
            ops_sector_stall_ticks_    = 0ULL;
            ops_auto_deadlock_ticks_   = 0ULL;
            ops_eff_atk_strength_      = 100;
            ops_eff_def_strength_      = 100;
            ops_auto_atk_tier_         = 0U;
            ops_fast_loss_streak_      = 0U;
            ops_auto_def_boost_active_ = false;
        } else if (native_ok) {
            ops_latched_             = true;
            ops_native_mgr_ok_       = true;
            if (ops_info.defender_team == 1 || ops_info.defender_team == 2) {
                defender_team_ = ops_info.defender_team;
                attacker_team_ = 3 - ops_info.defender_team;
            }
            ops_prev_poly_count_     = ops_info.prev_poly_count;
            ops_retreat_active_      = ops_info.retreat_active;
            ops_retreating_def_mask_ = ops_info.retreating_def_mask;
        } else {
            ops_native_mgr_ok_       = false;
            ops_prev_poly_count_     = 0U;
            ops_retreat_active_      = false;
            ops_retreating_def_mask_ = 0ULL;
            if (!ops_latched_) {
                const bool cq_guard = (eff_cnt >= 4 && ops_info.native_mode_word != 2U) ||
                                      (ops_info.native_mode_word != 0U && ops_info.native_mode_word != 2U);
                const bool live_mode_ops =
                    (ops_info.native_mode_word == 2U) &&
                    (cached_goal_count_ >= 4) &&
                    (eff_cnt >= 1 && eff_cnt <= 3);
                const bool geom_fallback_ops =
                    (ops_info.native_mode_word == 0U) &&
                    capture_pressure_on_ &&
                    (cached_goal_count_ >= 4) &&
                    (eff_cnt >= 1 && eff_cnt <= 3) &&
                    ((mask_union != 0ULL && (mask_union != valid_flags_mask || team_goal_mask_[0] != team_goal_mask_[1])) ||
                     (valid_flags_cnt < cached_goal_count_ && (locked_owner_cnt[0] + locked_owner_cnt[1]) >= 2));
                if (!cq_guard && (live_mode_ops || geom_fallback_ops)) {
                    ops_latched_ = true;
                }
            }
            // 攻守真值推导（优先级：未解锁旗多数表决 > 活跃旗首帧归属 > 深层旗质心兜底，一经锁定直至 Reset() 不翻转）
            if (ops_latched_ && defender_team_ == 0) {
                if (locked_owner_cnt[1] > locked_owner_cnt[0] + 1) {
                    defender_team_ = 2;
                    attacker_team_ = 1;
                } else if (locked_owner_cnt[0] > locked_owner_cnt[1] + 1) {
                    defender_team_ = 1;
                    attacker_team_ = 2;
                } else {
                    int32_t owned_t1 = 0;
                    int32_t owned_t2 = 0;
                    for (int32_t g = 0; g < cached_goal_count_; ++g) {
                        if (!goals_[g].valid || ((effective_union >> static_cast<uint32_t>(g)) & 1ULL) == 0ULL) {
                            continue;
                        }
                        if (goals_[g].owner == 1) ++owned_t1;
                        else if (goals_[g].owner == 2) ++owned_t2;
                    }
                    if (owned_t2 > 0 && owned_t1 == 0) {
                        defender_team_ = 2;
                        attacker_team_ = 1;
                    } else if (owned_t1 > 0 && owned_t2 == 0) {
                        defender_team_ = 1;
                        attacker_team_ = 2;
                    } else {
                        const uint64_t deep_mask = valid_flags_mask & ~effective_union;
                        Vec3 deep_c{};
                        if (GetOpsFlagCentroid(deep_mask, deep_c)) {
                            Vec3 c1{}, c2{};
                            int32_t n1 = 0, n2 = 0;
                            for (int32_t i = 0; i < cached_bot_count_; ++i) {
                                if (!bots_[i].valid || !bots_[i].alive) continue;
                                if (bots_[i].team == 1) {
                                    c1.x += bots_[i].pos.x; c1.z += bots_[i].pos.z; ++n1;
                                } else if (bots_[i].team == 2) {
                                    c2.x += bots_[i].pos.x; c2.z += bots_[i].pos.z; ++n2;
                                }
                            }
                            if (n1 > 0 && n2 > 0) {
                                c1.x /= static_cast<float>(n1); c1.z /= static_cast<float>(n1);
                                c2.x /= static_cast<float>(n2); c2.z /= static_cast<float>(n2);
                                defender_team_ = (Dist2D(c1, deep_c) < Dist2D(c2, deep_c)) ? 1 : 2;
                                attacker_team_ = 3 - defender_team_;
                            } else {
                                defender_team_ = 2;
                                attacker_team_ = 1;
                            }
                        } else {
                            defender_team_ = 2;
                            attacker_team_ = 1;
                        }
                    }
                }
            }
        }

        operations_mode_ = ops_latched_;

        // 三态换扇区防抖
        bool just_changed_sector = false;
        if (ops_latched_) {
            const uint64_t sector_union =
                (mask_union != 0ULL)
                    ? effective_union
                    : ((valid_flags_cnt >= 1 && valid_flags_cnt <= 3) ? valid_flags_mask : 0ULL);
            const uint64_t stable_t0 = (team_goal_mask_[0] != 0ULL) ? team_goal_mask_[0] : sector_union;
            const uint64_t stable_t1 = (team_goal_mask_[1] != 0ULL) ? team_goal_mask_[1] : sector_union;

            if (sector_union == 0ULL) {
                if (!ops_mask_blackout_) {
                    ops_mask_blackout_       = true;
                    ops_blackout_start_tick_ = now_tick;
                    ++ops_sector_debounce_triggers_;
                } else if (now_tick > ops_blackout_start_tick_ + 180ULL) {
                    // 冻结上限 180t (6.0s) 到期后清空缓存
                    ops_stable_mask_[0] = 0ULL;
                    ops_stable_mask_[1] = 0ULL;
                }
                ops_pending_union_       = 0ULL;
                ops_pending_union_ticks_ = 0ULL;
            } else {
                ops_mask_blackout_ = false;
                if (ops_active_union_ == 0ULL) {
                    ops_active_union_   = sector_union;
                    ops_stable_mask_[0] = stable_t0;
                    ops_stable_mask_[1] = stable_t1;
                    ops_sector_start_tick_   = now_tick;
                    ops_pending_union_       = 0ULL;
                    ops_pending_union_ticks_ = 0ULL;
                } else if (sector_union == ops_active_union_) {
                    ops_stable_mask_[0] = stable_t0;
                    ops_stable_mask_[1] = stable_t1;
                    ops_pending_union_       = 0ULL;
                    ops_pending_union_ticks_ = 0ULL;
                } else {
                    if (sector_union != ops_pending_union_) {
                        ops_pending_union_       = sector_union;
                        ops_pending_union_ticks_ = dt_ticks;
                    } else {
                        ops_pending_union_ticks_ += dt_ticks;
                    }
                    if (ops_pending_union_ticks_ >= 6ULL || ops_retreat_active_) {
                        const uint64_t prev_dur_ticks =
                            (ops_sector_start_tick_ > 0ULL && now_tick >= ops_sector_start_tick_)
                                ? (now_tick - ops_sector_start_tick_)
                                : 0ULL;
                        int32_t prev_flags = PopCount64(ops_active_union_);
                        if (prev_flags < 1) prev_flags = 1;
                        if (prev_flags > 3) prev_flags = 3;
                        const uint64_t fast_loss_cap =
                            (prev_flags == 1) ? 2700ULL : ((prev_flags == 2) ? 5400ULL : 7200ULL);
                        const bool fast_loss = (prev_dur_ticks >= 300ULL && prev_dur_ticks < fast_loss_cap);
                        const bool heavy_blitz = (prev_flags >= 2 && prev_dur_ticks >= 300ULL && prev_dur_ticks < 3600ULL);
                        if (fast_loss) {
                            if (ops_fast_loss_streak_ < 10U) ++ops_fast_loss_streak_;
                        } else if (prev_dur_ticks >= fast_loss_cap) {
                            ops_fast_loss_streak_ = 0U;
                        }
                        // S5-2: 连续 2 扇区速崩或 2~3 旗大扇区 <2分钟被平推 -> 下一扇区触发温和守方补偿 (可回落)
                        ops_auto_def_boost_active_ = (ops_fast_loss_streak_ >= 2U) || heavy_blitz;
                        ops_prev_union_     = ops_active_union_;
                        ops_active_union_   = sector_union;
                        ops_stable_mask_[0] = stable_t0;
                        ops_stable_mask_[1] = stable_t1;
                        ++ops_sector_epoch_;
                        ops_sector_change_tick_  = now_tick;
                        ops_sector_start_tick_   = now_tick;
                        ++ops_sector_debounce_triggers_;
                        ops_sector_stall_ticks_  = 0ULL;
                        ops_auto_deadlock_ticks_ = 0ULL;
                        ops_auto_atk_tier_       = 0U;
                        just_changed_sector      = true;
                        ops_prev_atk_held_cnt_   = 0;
                        ops_pending_union_       = 0ULL;
                        ops_pending_union_ticks_ = 0ULL;
                        // 立即清空指向旧扇区 (~ops_active_union_) 的所有小队 locked_goal 与 Bot 复活意图锁
                        for (int32_t i = 0; i < MAX_BOTS; ++i) {
                            const int32_t lg = bot_spawn_lock_[i].goal_id;
                            if (lg >= 0 && (lg >= MAX_GOALS ||
                                ((ops_active_union_ >> static_cast<uint32_t>(lg)) & 1ULL) == 0ULL)) {
                                bot_spawn_lock_[i] = BotSpawnGoalLock{};
                            }
                        }
                        for (int32_t t = 0; t < 2; ++t) {
                            for (int32_t s = 0; s < MAX_SQUADS_PER_TEAM; ++s) {
                                SquadState& st = squads_[t][s];
                                if (st.active && st.locked_goal >= 0 &&
                                    (st.locked_goal >= MAX_GOALS ||
                                     ((ops_active_union_ >> static_cast<uint32_t>(st.locked_goal)) & 1ULL) == 0ULL)) {
                                    st.locked_goal  = -1;
                                    st.commit_until = 0ULL;
                                    st.is_backcap   = false;
                                }
                            }
                        }
                    }
                }
            }

            // 扇区卡滞计时 ops_sector_stall_ticks_ 与 S5-2 真僵局计时 ops_auto_deadlock_ticks_
            if (attacker_team_ == 1 || attacker_team_ == 2) {
                const int32_t atk_slot = TeamToSlot(attacker_team_);
                int32_t atk_held_cnt = 0;
                int32_t unheld_cnt_chk = 0;
                bool any_unheld_contested = false;
                const uint64_t check_mask = (ops_active_union_ != 0ULL) ? ops_active_union_ : effective_union;
                for (int32_t g = 0; g < cached_goal_count_; ++g) {
                    if (!goals_[g].valid || ((check_mask >> static_cast<uint32_t>(g)) & 1ULL) == 0ULL) {
                        continue;
                    }
                    if (goals_[g].owner == attacker_team_) {
                        ++atk_held_cnt;
                    } else {
                        ++unheld_cnt_chk;
                        const int32_t atk_in = (atk_slot >= 0) ? goal_in_cap_count_[atk_slot][g] : 0;
                        const int32_t def_in = (atk_slot >= 0) ? goal_in_cap_count_[1 - atk_slot][g] : 0;
                        // v2.1.0: 只有攻方真正将进度打下 <80% 或在圈内形成净人数优势 (atk_in > def_in) 才暂停真僵局计时，避免 1 人送头永远卡住托底
                        if (goals_[g].progress < 80.0f || (atk_in > 0 && atk_in > def_in)) {
                            any_unheld_contested = true;
                        }
                    }
                }
                if (atk_held_cnt != ops_prev_atk_held_cnt_) {
                    // S5-2: 新夺旗或刚丢旗均重置 30s 双未占旗单点重锤计时，防止已占旗被反推中和瞬间误开 85:15 重锤弃守该旗；
                    // ops_auto_deadlock_ticks_ 保持跨拉锯单调累计不受影响
                    ops_sector_stall_ticks_ = 0ULL;
                } else if (!ops_retreat_active_ && solved_once_) {
                    ops_sector_stall_ticks_ += dt_ticks;
                }
                if (!just_changed_sector && !ops_retreat_active_ && solved_once_ &&
                    atk_held_cnt <= ops_prev_atk_held_cnt_ &&
                    unheld_cnt_chk > 0 && !any_unheld_contested) {
                    // S5-2: 仅当未产生新夺旗推进且所有未占敌旗均被守方稳控 (>=85% 且攻方圈内 0 人) 时累加真僵局时长；激烈拉锯期暂停计时、不回落
                    ops_auto_deadlock_ticks_ += dt_ticks;
                }
                ops_prev_atk_held_cnt_ = atk_held_cnt;
            }
        }
    }
    UpdateOpsAutoBalance(shared, now_tick);

    // 自动检测紧凑室内图（如法乌克斯要塞 Fort De Vaux）：
    // 行动模式下严禁把跨扇区未解锁旗全部混算，仅按当前活跃扇区旗点中位最近邻间距判断（单旗或 >=90m 默认非紧凑图）
    if (operations_mode_) {
        const uint64_t act_mask_cmp = (ops_active_union_ != 0ULL) ? ops_active_union_ : effective_union;
        Vec3 act_pts[MAX_GOALS]{};
        int32_t act_cnt = 0;
        for (int32_t g = 0; g < cached_goal_count_; ++g) {
            if (!goals_[g].valid) continue;
            if (act_mask_cmp != 0ULL && ((act_mask_cmp >> static_cast<uint32_t>(g)) & 1ULL) == 0ULL) continue;
            act_pts[act_cnt++] = goals_[g].pos;
        }
        if (act_cnt >= 2) {
            float nn[MAX_GOALS]{};
            for (int32_t i = 0; i < act_cnt; ++i) {
                float best = 1e9f;
                for (int32_t j = 0; j < act_cnt; ++j) {
                    if (i == j) continue;
                    const float d = Dist2D(act_pts[i], act_pts[j]);
                    if (d > 1.0f && d < best) best = d;
                }
                nn[i] = (best < 1e8f) ? best : 160.0f;
            }
            for (int32_t i = 1; i < act_cnt; ++i) {
                const float key = nn[i];
                int32_t j = i - 1;
                while (j >= 0 && nn[j] > key) {
                    nn[j + 1] = nn[j];
                    --j;
                }
                nn[j + 1] = key;
            }
            const float median_nn = nn[act_cnt / 2];
            compact_map_ = (median_nn < 90.0f);
        } else {
            compact_map_ = false;
        }
    } else {
        // 征服模式原逻辑：排除可能的远端 HQ 出生点，统计有效旗点两两距离中较近的一半均值 < 125m 即判定为紧凑室内图
        float pair_dists[MAX_GOALS * MAX_GOALS]{};
        int32_t pair_cnt = 0;
        for (int32_t a = 0; a < cached_goal_count_; ++a) {
            if (!goals_[a].valid) continue;
            for (int32_t b = a + 1; b < cached_goal_count_; ++b) {
                if (!goals_[b].valid) continue;
                pair_dists[pair_cnt++] = Dist2D(goals_[a].pos, goals_[b].pos);
            }
        }
        if (pair_cnt >= 3) {
            // 简单插入排序取前 60% 近邻对均值（自动剔除两端 HQ 远距拉高）
            for (int32_t i = 1; i < pair_cnt; ++i) {
                const float key = pair_dists[i];
                int32_t j = i - 1;
                while (j >= 0 && pair_dists[j] > key) {
                    pair_dists[j + 1] = pair_dists[j];
                    --j;
                }
                pair_dists[j + 1] = key;
            }
            const int32_t keep = (pair_cnt * 3 + 4) / 5;
            float sum = 0.0f;
            for (int32_t i = 0; i < keep; ++i) sum += pair_dists[i];
            compact_map_ = ((sum / static_cast<float>(keep)) < 125.0f);
        } else {
            compact_map_ = false;
        }
    }

    // S4-1: 动态后方门控距离 ops_rear_gate_m_（标准图 95m；紧凑图或平均纵深 <130m 按 clamp(0.68*span, 62, 95)）
    ops_rear_gate_m_ = 95.0f;
    if (operations_mode_ && ops_director_on_) {
        float span = 0.0f;
        Vec3 active_c{};
        const uint64_t act_mask = (ops_active_union_ != 0ULL) ? ops_active_union_ : effective_union;
        if (GetOpsFlagCentroid(act_mask, active_c)) {
            float sum_d = 0.0f;
            int32_t cnt_d = 0;
            for (int32_t i = 0; i < cached_bot_count_; ++i) {
                if (bots_[i].valid && bots_[i].alive && bots_[i].team == attacker_team_) {
                    sum_d += Dist2D(bots_[i].pos, active_c);
                    ++cnt_d;
                }
            }
            if (cnt_d > 0) {
                span = sum_d / static_cast<float>(cnt_d);
            }
        }
        if (compact_map_ || (span > 1.0f && span < 130.0f)) {
            const float eff_span = (span > 1.0f) ? span : 95.0f;
            ops_rear_gate_m_ = ClampF(0.68f * eff_span, 62.0f, 95.0f);
        }
    }

    ++shared.l1_solves;
    telemetry.Record(shared.log_enable, now_tick, -1, TelemetryEvent::L1_SOLVE, valid_goals, 0.0f, 0.0f);

    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        bot_in_assigned_cap_[i] = false;
    }
    for (int32_t t = 0; t < 2; ++t) {
        for (int32_t g = 0; g < MAX_GOALS; ++g) {
            goal_in_cap_count_[t][g] = 0;
        }
    }

    if (valid_goals == 0) {
        for (int32_t i = 0; i < MAX_BOTS; ++i) {
            bot_assigned_goal_[i] = -1;
        }
        return;
    }

    // S4-1: 引擎原生占领区真值采样（粗筛 <=45m，零硬编码死距离，供守方急回防与圈内饱和度自平衡复用）
    uint64_t bot_cap_mask[MAX_BOTS]{};
    if (operations_mode_ && ops_director_on_) {
        const uint64_t cap_mask = (ops_active_union_ != 0ULL) ? ops_active_union_ : effective_union;
        for (int32_t i = 0; i < cached_bot_count_ && i < MAX_BOTS; ++i) {
            const BotSnapshot& snap = bots_[i];
            if (!snap.valid || !snap.alive) continue;
            const int32_t tslot = TeamToSlot(snap.team);
            if (tslot < 0) continue;
            for (int32_t g = 0; g < cached_goal_count_; ++g) {
                if (!goals_[g].valid) continue;
                if (cap_mask != 0ULL && ((cap_mask >> static_cast<uint32_t>(g)) & 1ULL) == 0ULL) continue;
                if (Dist2D(snap.pos, goals_[g].pos) > 45.0f) continue;
                if (rt.IsPointInGoalCaptureZone(g, snap.pos)) {
                    ++goal_in_cap_count_[tslot][g];
                    bot_cap_mask[i] |= (1ULL << static_cast<uint32_t>(g));
                }
            }
        }
    }

    if (!IsNavWriteAllowed()) {
        // v2.1.1 红队大减法：行动模式 (mode==2) 与非征服小模式 (mode>=3) 100% 退出 L1 选旗/配额求解，
        // 仅只读镜像原生 nav->goal（未初始化时只读就近参考活跃旗供封烟/HQ复活遥测），绝不抢原生小队与选旗控制权！
        const uint64_t act_mask = (ops_active_union_ != 0ULL) ? ops_active_union_ : effective_union;
        for (int32_t i = 0; i < MAX_BOTS; ++i) {
            ops_is_guard_bot_[i]           = false;
            bot_is_backcap_[i]             = false;
            ops_def_tier_[i]               = 0xFFU;
            ops_urgent_collapse_bot_[i]    = false;
            bot_assigned_goal_[i]          = -1;
            bot_in_assigned_cap_[i]        = false;
        }
        for (int32_t i = 0; i < cached_bot_count_ && i < MAX_BOTS; ++i) {
            const BotSnapshot& snap = bots_[i];
            if (!snap.valid || !snap.alive) continue;
            const BotNav* bnav = rt.GetBotNav(i, shared.guard_skips);
            int32_t ng = (bnav != nullptr && bnav->goal >= 0 && bnav->goal < cached_goal_count_ && goals_[bnav->goal].valid)
                             ? bnav->goal
                             : -1;
            if (ng < 0 && operations_mode_) {
                float best_d = 1e9f;
                int32_t fallback_any = -1;
                float best_any = 1e9f;
                for (int32_t g = 0; g < cached_goal_count_; ++g) {
                    if (!goals_[g].valid) continue;
                    if (act_mask != 0ULL && ((act_mask >> static_cast<uint32_t>(g)) & 1ULL) == 0ULL) continue;
                    const float dg = Dist2D(snap.pos, goals_[g].pos);
                    if (dg < best_any) { best_any = dg; fallback_any = g; }
                    if (snap.team == attacker_team_ && goals_[g].owner != snap.team && dg < best_d) {
                        best_d = dg;
                        ng = g;
                    }
                }
                if (ng < 0) ng = fallback_any;
            }
            bot_assigned_goal_[i] = ng;
            if (ng >= 0 && ng < MAX_GOALS) {
                bot_in_assigned_cap_[i] = ((bot_cap_mask[i] >> static_cast<uint32_t>(ng)) & 1ULL) != 0ULL;
            }
        }
        return;
    }

    SolveTeam(1, now_tick, shared, telemetry);
    SolveTeam(2, now_tick, shared, telemetry);

    if (operations_mode_ && ops_director_on_) {
        for (int32_t i = 0; i < cached_bot_count_ && i < MAX_BOTS; ++i) {
            const int32_t assigned = bot_assigned_goal_[i];
            if (assigned >= 0 && assigned < MAX_GOALS) {
                bot_in_assigned_cap_[i] = ((bot_cap_mask[i] >> static_cast<uint32_t>(assigned)) & 1ULL) != 0ULL;
            }
        }
    }
}

void L1Director::SolveTeam(int32_t team,
                           uint64_t now_tick,
                           BrainSharedState& shared,
                           BrainTelemetry& telemetry) noexcept {
    const int32_t tslot = TeamToSlot(team);
    if (tslot < 0) {
        return;
    }

    // 1. 收集本队存活 bot，并为无游戏 SquadID 的 bot 绑定固定虚拟小队（不因其他 bot 死亡/复活变动）
    for (int32_t g = 0; g < MAX_GOALS; ++g) {
        team_goal_assault_cap_cnt_[tslot][g] = 0;
    }
    int32_t team_bots[MAX_BOTS]{};
    int32_t team_bot_cnt = 0;

    for (int32_t i = 0; i < cached_bot_count_; ++i) {
        const BotSnapshot& b = bots_[i];
        if (!b.valid || !b.alive || b.team != team) {
            continue;
        }
        team_bots[team_bot_cnt++] = i;
        if (b.squad_id == 0U) {
            const uint32_t vslot = static_cast<uint32_t>((i / 5) % MAX_SQUADS_PER_TEAM);
            virtual_squad_id_[i] = VIRTUAL_SQUAD_BASE +
                                   static_cast<uint32_t>(tslot * MAX_SQUADS_PER_TEAM) +
                                   vslot;
        }
    }
    if (team_bot_cnt == 0) {
        return;
    }

    // 2. 聚合成活跃小队列表（计算人数与质心）
    struct ActiveSquad {
        uint32_t key          = 0;
        int32_t  state_slot   = -1;
        int32_t  member_count = 0;
        int32_t  members[MAX_BOTS]{};
        Vec3     centroid{};
        bool     keep_lock    = false;
    };

    ActiveSquad active_squads[MAX_SQUADS_PER_TEAM]{};
    int32_t active_cnt = 0;

    for (int32_t k = 0; k < team_bot_cnt; ++k) {
        const int32_t bidx = team_bots[k];
        const uint32_t skey = (bots_[bidx].squad_id != 0U) ? bots_[bidx].squad_id : virtual_squad_id_[bidx];

        int32_t found = -1;
        for (int32_t s = 0; s < active_cnt; ++s) {
            if (active_squads[s].key == skey) {
                found = s;
                break;
            }
        }
        if (found < 0) {
            if (active_cnt >= MAX_SQUADS_PER_TEAM) {
                found = active_cnt - 1;
            } else {
                found = active_cnt++;
                active_squads[found].key = skey;
            }
        }
        ActiveSquad& sq = active_squads[found];
        sq.members[sq.member_count++] = bidx;
        sq.centroid.x += bots_[bidx].pos.x;
        sq.centroid.y += bots_[bidx].pos.y;
        sq.centroid.z += bots_[bidx].pos.z;
    }

    for (int32_t s = 0; s < active_cnt; ++s) {
        ActiveSquad& sq = active_squads[s];
        const float inv = 1.0f / static_cast<float>(sq.member_count);
        sq.centroid.x *= inv;
        sq.centroid.y *= inv;
        sq.centroid.z *= inv;

        // 绑定或分配持久化 SquadState 槽
        int32_t slot = -1;
        int32_t free_slot = -1;
        for (int32_t p = 0; p < MAX_SQUADS_PER_TEAM; ++p) {
            if (squads_[tslot][p].active && squads_[tslot][p].key == sq.key) {
                slot = p;
                break;
            }
            if (!squads_[tslot][p].active && free_slot < 0) {
                free_slot = p;
            }
        }
        if (slot < 0) {
            slot = (free_slot >= 0) ? free_slot : (s % MAX_SQUADS_PER_TEAM);
            squads_[tslot][slot] = SquadState{};
            squads_[tslot][slot].active = true;
            squads_[tslot][slot].key    = sq.key;
        }
        sq.state_slot = slot;
    }

    // 3. 统计敌/中立/己方有效且本阵营合法解锁的据点数量 + M2 前线流场（每旗点 45m 内敌军数量）
    int32_t allowed_goal_cnt     = 0;
    int32_t friendly_goal_cnt    = 0;
    int32_t enemy_or_neutral_cnt = 0;
    int32_t goal_enemy_near[MAX_GOALS]{};
    int32_t goal_enemy_in_zone[MAX_GOALS]{};
    int32_t goal_friendly_in_zone[MAX_GOALS]{};
    int32_t goal_ops_backcap_near[MAX_GOALS]{};
    g_l1_ops_atk_strength = ops_eff_atk_strength_;
    g_l1_ops_def_strength = ops_eff_def_strength_;
    const float def_urg_prog = ComputeOpsDefUrgentProgress(g_l1_ops_def_strength);
    const bool ops_def_depth_active =
        operations_mode_ && ops_def_depth_on_ && (team == defender_team_);
    const bool ops_atk_director_active =
        operations_mode_ && ops_director_on_ && (team == attacker_team_);
    for (int32_t g = 0; g < cached_goal_count_; ++g) {
        if (!goals_[g].valid || !IsGoalAllowedForTeam(team, g)) {
            urgent_cap_goal_[tslot][g] = false;
            continue;
        }
        ++allowed_goal_cnt;
        if (goals_[g].owner != team) {
            ++enemy_or_neutral_cnt;
        } else {
            ++friendly_goal_cnt;
        }
        for (int32_t j = 0; j < cached_bot_count_; ++j) {
            const BotSnapshot& eb = bots_[j];
            if (!eb.valid || !eb.alive || eb.team == 0) {
                continue;
            }
            const float dg = Dist2D(eb.pos, goals_[g].pos);
            if (eb.team != team) {
                if (dg <= 45.0f) {
                    ++goal_enemy_near[g];
                }
                if (dg <= 16.0f) {
                    ++goal_enemy_in_zone[g];
                }
                if (ops_atk_director_active && goals_[g].owner == team && dg <= 32.0f) {
                    float min_unheld_d = 1e9f;
                    for (int32_t og = 0; og < cached_goal_count_; ++og) {
                        if (og == g || !goals_[og].valid || !IsGoalAllowedForTeam(team, og)) continue;
                        if (goals_[og].owner == team) continue;
                        const float dog = Dist2D(eb.pos, goals_[og].pos);
                        if (dog < min_unheld_d) {
                            min_unheld_d = dog;
                        }
                    }
                    if (dg + 6.0f < min_unheld_d) {
                        ++goal_ops_backcap_near[g];
                    }
                }
            } else if (dg <= 16.0f) {
                ++goal_friendly_in_zone[g];
            }
        }
        if (ops_def_depth_active) {
            // S4-3 回调: 行动守方急回防门槛默认 <45% 或已失守触发（并随 ops_def_strength 平滑调节）
            const int32_t en_in = ops_director_on_ ? goal_in_cap_count_[1 - tslot][g] : goal_enemy_in_zone[g];
            if (goals_[g].owner != team || goals_[g].progress < def_urg_prog) {
                urgent_cap_goal_[tslot][g] = true;
            } else if (goals_[g].owner == team && goals_[g].progress >= 80.0f && en_in == 0) {
                urgent_cap_goal_[tslot][g] = false;
            }
        } else if (ops_atk_director_active) {
            // v2.1.0: 仅当敌军真正踏入已占旗占领圈 (en_in>0) 或进度掉到 <88% 时才拉响回防警报，
            // 恢复 >=92% 且无入圈敌军立即解除，绝不因 32m 外过路敌军把主力锁死在已占 A 点！
            const int32_t en_in = std::max(goal_in_cap_count_[1 - tslot][g], goal_enemy_in_zone[g]);
            if (goals_[g].owner != team || goals_[g].progress < 88.0f || en_in > 0) {
                urgent_cap_goal_[tslot][g] = true;
            } else if (goals_[g].owner == team && goals_[g].progress >= 92.0f && en_in == 0) {
                urgent_cap_goal_[tslot][g] = false;
            }
        } else {
            // 红队 P1-3 迟滞防抖：抢点紧急态 (<80% 或 >=2 敌近点触发，恢复 >=95% 且 0 敌才解除)
            if (goals_[g].owner != team || goals_[g].progress < 80.0f || goal_enemy_near[g] >= 2) {
                urgent_cap_goal_[tslot][g] = true;
            } else if (goals_[g].owner == team && goals_[g].progress >= 95.0f && goal_enemy_near[g] == 0) {
                urgent_cap_goal_[tslot][g] = false;
            }
        }
    }

    const int32_t defend_cap = static_cast<int32_t>(shared.defend_cap_squads);
    int32_t assigned_squads_per_goal[MAX_GOALS]{};

    // 4. 先审核现有 12s 承诺锁（未满占、未失效、未团灭过半、未突破己方防守硬上限则保留）
    // M3 P2: 计算本队活跃小队平均质心，自动锁定 1 个前线主攻焦点 (primary_goal)，形成 2~3 支小队波次抢点压力！
    Vec3 team_centroid{};
    for (int32_t s = 0; s < active_cnt; ++s) {
        team_centroid.x += active_squads[s].centroid.x;
        team_centroid.z += active_squads[s].centroid.z;
    }
    if (active_cnt > 0) {
        const float inv_a = 1.0f / static_cast<float>(active_cnt);
        team_centroid.x *= inv_a;
        team_centroid.z *= inv_a;
    }
    int32_t primary_goal = -1;
    float   primary_best = std::numeric_limits<float>::max();
    for (int32_t g = 0; g < cached_goal_count_; ++g) {
        const GoalInfo& gi = goals_[g];
        if (!gi.valid || !IsGoalAllowedForTeam(team, g) || gi.owner == team) {
            continue;
        }
        float d = Dist2D(team_centroid, gi.pos);
        if (gi.owner == 0 || gi.progress < 90.0f) {
            d -= 45.0f; // 优先聚焦中立或正在争夺的前线点
        }
        if (d < primary_best) {
            primary_best = d;
            primary_goal = g;
        }
    }

    // GX 征服反压家真·敌后偷点（合入红队 P1-1/P1-2：仅非行动、非紧凑大图、持点<=35%、活跃小队>=3）
    const bool backcap_needed =
        capture_pressure_on_ && !operations_mode_ && !compact_map_ &&
        (allowed_goal_cnt >= 4) && (friendly_goal_cnt * 100 <= allowed_goal_cnt * 35) &&
        (active_cnt >= 3) && (enemy_or_neutral_cnt >= 2);
    int32_t backcap_goal = -1;
    if (backcap_needed) {
        int32_t min_enemies = 9999;
        float   max_dist    = -1.0f;
        for (int32_t g = 0; g < cached_goal_count_; ++g) {
            const GoalInfo& gi = goals_[g];
            if (!gi.valid || !IsGoalAllowedForTeam(team, g) || gi.owner == team || g == primary_goal) {
                continue;
            }
            const int32_t en = goal_enemy_near[g];
            const float d = Dist2D(team_centroid, gi.pos);
            if (en < min_enemies || (en == min_enemies && d > max_dist)) {
                min_enemies  = en;
                max_dist     = d;
                backcap_goal = g;
            }
        }
    }

    const uint64_t commit_ticks_cfg = (shared.commit_ticks > 0U) ? shared.commit_ticks : 360ULL;

    // S4-1: 行动攻方 A/B/C 小队硬配额求解器（强点内对抗 + 已占旗 >=2 队扎实护旗 + 屏蔽 6s 路过改派防乒乓）
    if (operations_mode_ && ops_director_on_ && (team == attacker_team_) && allowed_goal_cnt > 0) {
        int32_t unheld[MAX_GOALS]{};
        int32_t unheld_cnt = 0;
        int32_t held[MAX_GOALS]{};
        int32_t held_cnt = 0;
        for (int32_t g = 0; g < cached_goal_count_; ++g) {
            if (!goals_[g].valid || !IsGoalAllowedForTeam(team, g)) continue;
            // S5-2: 凡仍属攻方旗帜（含正在被守军偷点掉条 <95% 的紧急旗）一律归入 held 护旗/反反推配额池，确保立即享受 45% 增援与护旗身份
            if (goals_[g].owner == team) {
                held[held_cnt++] = g;
            } else {
                unheld[unheld_cnt++] = g;
            }
        }
        // 按推进得分升序排 unheld（越近/守军越少/越接近拿下越靠前）
        auto atk_score = [&](int32_t g) -> float {
            float sc = Dist2D(team_centroid, goals_[g].pos);
            sc += static_cast<float>(goal_enemy_near[g]) * 8.0f;
            if (goals_[g].owner == team) {
                sc -= goals_[g].progress * 0.6f;
            } else if (goals_[g].owner == 0) {
                sc -= 45.0f;
            } else if (goals_[g].progress < 90.0f) {
                sc -= (100.0f - goals_[g].progress) * 0.5f;
            }
            return sc;
        };
        for (int32_t i = 1; i < unheld_cnt; ++i) {
            const int32_t key = unheld[i];
            const float ksc = atk_score(key);
            int32_t j = i - 1;
            while (j >= 0 && atk_score(unheld[j]) > ksc) {
                unheld[j + 1] = unheld[j];
                --j;
            }
            unheld[j + 1] = key;
        }
        // 按紧急程度优先排 held
        for (int32_t i = 1; i < held_cnt; ++i) {
            const int32_t key = held[i];
            const int32_t ku = urgent_cap_goal_[tslot][key] ? 1 : 0;
            int32_t j = i - 1;
            while (j >= 0 && (urgent_cap_goal_[tslot][held[j]] ? 1 : 0) < ku) {
                held[j + 1] = held[j];
                --j;
            }
            held[j + 1] = key;
        }

        const int32_t S = active_cnt;
        auto calc_ops_smart_guard_quota = [&](int32_t gH, int32_t max_allow, double max_urg_frac) -> int32_t {
            if (max_allow <= 0) return 0;
            // v2.1.0: 安全无敌情已占旗 0 留守、0 定身，100% 释放主力压向未占旗（彻底根治海丽丝峡/西奈占 A 摆烂）！
            if (!urgent_cap_goal_[tslot][gH]) {
                return 0;
            }
            // 仅当敌军真正入圈偷点或掉条 <88% 时才临时抽调少量回防小队（轻度 1 队，重度最多 25% 绝不抽空前线）
            const int32_t en_in_h = std::max(goal_in_cap_count_[1 - tslot][gH], goal_enemy_in_zone[gH]);
            const bool heavy_backcap = (en_in_h >= 2) || (goals_[gH].progress < 75.0f);
            if (!heavy_backcap) {
                return std::min(max_allow, 1);
            }
            const double capped_frac = std::min(max_urg_frac, 0.25);
            return std::min(max_allow, std::max(1, CeilFrac(S, capped_frac)));
        };

        // v2.1.0: 泛化僵局转火周期：在 2~3 面未占旗卡滞 >=30s 时，按 30s 周期把主攻焦点切向敌军防守最薄弱/另一未占旗
        const uint64_t hammer_thresh = ComputeOpsHammerStallTicks(g_l1_ops_atk_strength);
        const bool ops_stall_rotate = (unheld_cnt >= 2) && (ops_sector_stall_ticks_ >= hammer_thresh);
        if (ops_stall_rotate) {
            const uint64_t rot_phase = (ops_sector_stall_ticks_ - hammer_thresh) / 900ULL;
            const int32_t focus_idx = static_cast<int32_t>(rot_phase % static_cast<uint64_t>(unheld_cnt));
            if (focus_idx > 0 && focus_idx < unheld_cnt) {
                std::swap(unheld[0], unheld[focus_idx]);
            }
        }

        int32_t quota[MAX_GOALS]{};
        if (unheld_cnt == 0 && held_cnt > 0) {
            for (int32_t k = 0; k < S; ++k) {
                ++quota[held[k % held_cnt]];
            }
        } else if (unheld_cnt == 1 && held_cnt == 0) {
            quota[unheld[0]] = S;
        } else if (unheld_cnt == 2 && held_cnt == 0) {
            if (S <= 1) {
                quota[unheld[0]] = S;
            } else if (ops_stall_rotate) {
                quota[unheld[1]] = 1;
                quota[unheld[0]] = S - 1;
            } else {
                const double sec_frac = (g_l1_ops_atk_strength == 100)
                                            ? 0.45
                                            : std::max(0.35, std::min(0.50, 0.45 + static_cast<double>(100 - g_l1_ops_atk_strength) * 0.002));
                const int32_t q_sec = std::min(S - 1, std::max(1, CeilFrac(S, sec_frac)));
                quota[unheld[1]] = q_sec;
                quota[unheld[0]] = S - q_sec;
            }
        } else if (unheld_cnt == 1 && held_cnt == 1) {
            const int32_t gA = held[0];
            const int32_t gB = unheld[0];
            if (S <= 1) {
                quota[gB] = S;
            } else {
                int32_t qA = calc_ops_smart_guard_quota(gA, std::max(0, S - 1), 0.25);
                const int32_t min_qB = CeilFrac(S, 0.70);
                if (S >= 3 && (S - qA) < min_qB) {
                    qA = std::max(0, S - min_qB);
                }
                quota[gA] = qA;
                quota[gB] = S - qA;
            }
        } else if (unheld_cnt == 3 && held_cnt == 0) {
            if (S <= 1) {
                quota[unheld[0]] = S;
            } else if (S == 2) {
                quota[unheld[0]] = 1;
                quota[unheld[1]] = 1;
            } else {
                // v2.1.0: 3 旗均衡推进（取消最远旗硬死 1 队，至少给最远旗 25% 兵力）
                const int32_t q2  = std::max(1, S / 4);
                const int32_t rem = S - q2;
                const int32_t q0  = std::min(rem - 1, std::max(1, CeilFrac(rem, 0.55)));
                const int32_t q1  = rem - q0;
                quota[unheld[0]] = q0;
                quota[unheld[1]] = q1;
                quota[unheld[2]] = q2;
            }
        } else if (unheld_cnt == 2 && held_cnt == 1) {
            const int32_t gH = held[0];
            if (S == 1) {
                quota[unheld[0]] = 1;
            } else {
                const int32_t qH = calc_ops_smart_guard_quota(gH, std::max(0, S - 2), 0.25);
                const int32_t rem = S - qH;
                if (rem <= 1) {
                    quota[gH] = qH;
                    quota[unheld[0]] = rem;
                } else if (ops_stall_rotate) {
                    // 占 1 剩 2 僵局时同样支持 75:25 重锤转火（流血宴厅占 A 卡 B 时转火猛攻 C）
                    const int32_t q_u1 = std::max(1, rem / 4);
                    quota[gH] = qH;
                    quota[unheld[0]] = rem - q_u1;
                    quota[unheld[1]] = q_u1;
                } else {
                    const int32_t q_u1 = std::max(1, static_cast<int32_t>(std::lround(0.45 * static_cast<double>(rem))));
                    quota[gH] = qH;
                    quota[unheld[0]] = rem - q_u1;
                    quota[unheld[1]] = q_u1;
                }
            }
        } else if (unheld_cnt == 1 && held_cnt == 2) {
            const int32_t gU = unheld[0];
            if (S <= 1) {
                quota[gU] = S;
            } else {
                const int32_t max_h_tot = std::max(0, S - std::max(1, CeilFrac(S, 0.70)));
                int32_t q_h0 = calc_ops_smart_guard_quota(held[0], max_h_tot, 0.20);
                int32_t q_h1 = calc_ops_smart_guard_quota(held[1], std::max(0, max_h_tot - q_h0), 0.20);
                quota[held[0]] = q_h0;
                quota[held[1]] = q_h1;
                quota[gU]      = S - (q_h0 + q_h1);
            }
        } else {
            // 兜底：超过 3 旗按未稳控优先均分
            for (int32_t k = 0; k < S; ++k) {
                if (unheld_cnt > 0) {
                    ++quota[unheld[k % unheld_cnt]];
                } else if (held_cnt > 0) {
                    ++quota[held[k % held_cnt]];
                }
            }
        }

        // 防乒乓保锁 + S5-2 就近驻防择优：当某刚拿下旗点锁定的旧小队数超过新护旗配额时，优先保留当前质心距该旗最近的小队原地转驻防，
        // 杜绝把已站在旗内的近点小队调走而留远端复活小队跑路的空窗！
        int32_t lock_order[MAX_SQUADS_PER_TEAM]{};
        int32_t lock_order_cnt = 0;
        for (int32_t s = 0; s < S; ++s) {
            ActiveSquad& sq = active_squads[s];
            SquadState& st  = squads_[tslot][sq.state_slot];
            st.is_backcap   = false;
            if (st.locked_goal < 0 || st.locked_goal >= cached_goal_count_) {
                continue;
            }
            if (!goals_[st.locked_goal].valid || !IsGoalAllowedForTeam(team, st.locked_goal)) {
                continue;
            }
            if (st.peak_alive >= 2 && sq.member_count * 2 <= st.peak_alive) {
                continue;
            }
            lock_order[lock_order_cnt++] = s;
        }
        for (int32_t i = 1; i < lock_order_cnt; ++i) {
            const int32_t key_s = lock_order[i];
            const int32_t kg    = squads_[tslot][active_squads[key_s].state_slot].locked_goal;
            const float   kd    = Dist2D(active_squads[key_s].centroid, goals_[kg].pos);
            int32_t j = i - 1;
            while (j >= 0) {
                const int32_t js = lock_order[j];
                const int32_t jg = squads_[tslot][active_squads[js].state_slot].locked_goal;
                const float   jd = Dist2D(active_squads[js].centroid, goals_[jg].pos);
                if (jd <= kd) {
                    break;
                }
                lock_order[j + 1] = js;
                --j;
            }
            lock_order[j + 1] = key_s;
        }
        for (int32_t k = 0; k < lock_order_cnt; ++k) {
            const int32_t s = lock_order[k];
            ActiveSquad& sq = active_squads[s];
            SquadState& st  = squads_[tslot][sq.state_slot];
            if (assigned_squads_per_goal[st.locked_goal] < quota[st.locked_goal]) {
                sq.keep_lock = true;
                if (now_tick >= st.commit_until) {
                    st.commit_until = now_tick + commit_ticks_cfg;
                    st.peak_alive   = sq.member_count;
                }
                ++assigned_squads_per_goal[st.locked_goal];
            }
        }

        // 将剩余未分配小队按到各目标旗的相对距离差升序填入剩余配额
        int32_t rem_squads[MAX_SQUADS_PER_TEAM]{};
        int32_t rem_cnt = 0;
        for (int32_t s = 0; s < S; ++s) {
            if (!active_squads[s].keep_lock) {
                rem_squads[rem_cnt++] = s;
            }
        }
        while (rem_cnt > 0) {
            int32_t best_r_idx = 0;
            int32_t best_goal  = -1;
            float   best_rel   = std::numeric_limits<float>::max();
            for (int32_t r = 0; r < rem_cnt; ++r) {
                const ActiveSquad& sq = active_squads[rem_squads[r]];
                int32_t g1 = -1;
                float d1 = std::numeric_limits<float>::max();
                float d2 = std::numeric_limits<float>::max();
                for (int32_t g = 0; g < cached_goal_count_; ++g) {
                    if (assigned_squads_per_goal[g] >= quota[g]) continue;
                    const float d = Dist2D(sq.centroid, goals_[g].pos);
                    if (d < d1) {
                        d2 = d1;
                        d1 = d;
                        g1 = g;
                    } else if (d < d2) {
                        d2 = d;
                    }
                }
                if (g1 < 0) continue;
                const float rel = (d2 < 1e20f) ? (d1 - d2) : d1;
                if (rel < best_rel) {
                    best_rel   = rel;
                    best_r_idx = r;
                    best_goal  = g1;
                }
            }
            if (best_goal < 0) {
                break;
            }
            const int32_t s_idx = rem_squads[best_r_idx];
            ActiveSquad& sq = active_squads[s_idx];
            SquadState& st  = squads_[tslot][sq.state_slot];
            st.locked_goal  = best_goal;
            st.commit_until = now_tick + commit_ticks_cfg;
            st.peak_alive   = sq.member_count;
            st.is_backcap   = false;
            sq.keep_lock    = true;
            ++assigned_squads_per_goal[best_goal];
            ++shared.l1_assigns;

            rem_squads[best_r_idx] = rem_squads[rem_cnt - 1];
            --rem_cnt;
        }

        // 写回每名攻方 Bot 目标并标记护旗身份 ops_is_guard_bot_
        for (int32_t s = 0; s < S; ++s) {
            const ActiveSquad& sq = active_squads[s];
            const SquadState& st  = squads_[tslot][sq.state_slot];
            const bool squad_urgent_recap =
                (st.locked_goal >= 0 && st.locked_goal < cached_goal_count_ &&
                 goals_[st.locked_goal].valid &&
                 goals_[st.locked_goal].owner == team &&
                 urgent_cap_goal_[tslot][st.locked_goal]);
            for (int32_t m = 0; m < sq.member_count; ++m) {
                const int32_t bidx = sq.members[m];
                int32_t spawn_g = QueryBotSpawnGoalLock(bidx, team, now_tick);
                if (squad_urgent_recap && spawn_g >= 0 && spawn_g != st.locked_goal) {
                    bot_spawn_lock_[bidx] = BotSpawnGoalLock{};
                    spawn_g = -1;
                }
                const int32_t eff_g = (spawn_g >= 0) ? spawn_g : st.locked_goal;
                const bool eff_is_guard =
                    (eff_g >= 0 && eff_g < cached_goal_count_ &&
                     goals_[eff_g].valid &&
                     goals_[eff_g].owner == team);
                bot_assigned_goal_[bidx] = eff_g;
                bot_is_backcap_[bidx]    = false;
                ops_is_guard_bot_[bidx]  = eff_is_guard;
                ops_def_tier_[bidx]      = 0xFFU;
                ops_urgent_collapse_bot_[bidx] = false;
                if (eff_g >= 0 && eff_g < MAX_GOALS && bots_[bidx].bot_class == 0) {
                    ++team_goal_assault_cap_cnt_[tslot][eff_g];
                }
            }
        }
        return;
    }

    // S4-A2.1: 大征服 & 突击征服（纯 !operations_mode_）全占开局前线聚焦 + 实时偷家回防拓扑预处理
    const bool cq_all_friendly = (!operations_mode_) && (enemy_or_neutral_cnt == 0) && (friendly_goal_cnt >= 2);
    int32_t cq_frontline_main    = -1;
    int32_t cq_frontline_support = -1;
    bool cq_is_rear_flag[MAX_GOALS]{};
    bool cq_unthreatened_rear[MAX_GOALS]{};
    int32_t cq_threatened_rear_cnt = 0;
    if (cq_all_friendly) {
        Vec3 enemy_ref{};
        int32_t enemy_alive_cnt = 0;
        for (int32_t j = 0; j < cached_bot_count_; ++j) {
            const BotSnapshot& eb = bots_[j];
            if (!eb.valid || !eb.alive || eb.team == 0 || eb.team == team) continue;
            enemy_ref.x += eb.pos.x;
            enemy_ref.z += eb.pos.z;
            ++enemy_alive_cnt;
        }
        if (enemy_alive_cnt > 0) {
            const float inv_e = 1.0f / static_cast<float>(enemy_alive_cnt);
            enemy_ref.x *= inv_e;
            enemy_ref.z *= inv_e;
        } else {
            // 开局前几秒暂无存活敌军时，以离己方大部队最远端的前沿旗点估算进攻来向
            float max_fd = -1.0f;
            for (int32_t g = 0; g < cached_goal_count_; ++g) {
                if (!goals_[g].valid || !IsGoalAllowedForTeam(team, g) || goals_[g].owner != team) continue;
                const float d = Dist2D(team_centroid, goals_[g].pos);
                if (d > max_fd) {
                    max_fd = d;
                    enemy_ref = goals_[g].pos;
                }
            }
        }
        int32_t sorted_f[MAX_GOALS]{};
        float   sorted_d[MAX_GOALS]{};
        int32_t sorted_cnt = 0;
        for (int32_t g = 0; g < cached_goal_count_; ++g) {
            if (!goals_[g].valid || !IsGoalAllowedForTeam(team, g) || goals_[g].owner != team) continue;
            sorted_f[sorted_cnt] = g;
            sorted_d[sorted_cnt] = Dist2D(goals_[g].pos, enemy_ref);
            ++sorted_cnt;
        }
        for (int32_t i = 1; i < sorted_cnt; ++i) {
            const int32_t kf = sorted_f[i];
            const float   kd = sorted_d[i];
            int32_t j = i - 1;
            while (j >= 0 && sorted_d[j] > kd) {
                sorted_f[j + 1] = sorted_f[j];
                sorted_d[j + 1] = sorted_d[j];
                --j;
            }
            sorted_f[j + 1] = kf;
            sorted_d[j + 1] = kd;
        }
        if (sorted_cnt >= 1) {
            cq_frontline_main = sorted_f[0];
        }
        // Stage 4.4: 突击征服全占开局只要前线候选旗 >= 2，即开启双前线均衡分摊（后方无敌旗仍 0 分配）
        if (sorted_cnt >= 2) {
            cq_frontline_support = sorted_f[1];
        }
        for (int32_t k = 0; k < sorted_cnt; ++k) {
            const int32_t g = sorted_f[k];
            if (g == cq_frontline_main || g == cq_frontline_support) continue;
            cq_is_rear_flag[g] = true;
            const bool threatened = (goal_enemy_near[g] > 0) || (goal_enemy_in_zone[g] > 0) ||
                                    (goals_[g].progress < 98.0f) || urgent_cap_goal_[tslot][g];
            if (threatened) {
                ++cq_threatened_rear_cnt;
            } else {
                cq_unthreatened_rear[g] = true;
            }
        }
    }

    // Patch B: 征服亚眠 C/D 主战场锁 —— 只要相邻 D(或 C) 仍归敌方/中立，己方满占 C(或 D) 豁免后方零分配并保留 1 支二楼防守架枪小队
    const bool amiens_cq = (!operations_mode_) && (nav_sem_ != nullptr) && nav_sem_->IsAmiensCdActive();
    auto is_amiens_cd_active_front = [&](int32_t g) noexcept -> bool {
        if (!amiens_cq || g < 0 || g >= cached_goal_count_ || !goals_[g].valid) {
            return false;
        }
        if (!nav_sem_->GoalHasAmiensCdUpper(g, goals_[g].pos)) {
            return false;
        }
        for (int32_t og = 0; og < cached_goal_count_; ++og) {
            if (og == g || !goals_[og].valid) continue;
            if (nav_sem_->GoalHasAmiensCdUpper(og, goals_[og].pos) && goals_[og].owner != team) {
                return true;
            }
        }
        return false;
    };
    if (amiens_cq) {
        for (int32_t g = 0; g < cached_goal_count_; ++g) {
            if (is_amiens_cd_active_front(g)) {
                cq_unthreatened_rear[g] = false;
            }
        }
    }

    bool has_active_backcap_squad = false;
    bool cq_released_responder    = false;

    for (int32_t s = 0; s < active_cnt; ++s) {
        ActiveSquad& sq = active_squads[s];
        SquadState& st  = squads_[tslot][sq.state_slot];

        if (st.locked_goal < 0 || st.locked_goal >= cached_goal_count_) {
            st.is_backcap = false;
            continue;
        }
        if (now_tick >= st.commit_until) {
            st.is_backcap = false;
            continue;
        }
        const GoalInfo& ginfo = goals_[st.locked_goal];
        if (!ginfo.valid || !IsGoalAllowedForTeam(team, st.locked_goal)) {
            st.is_backcap = false;
            continue;
        }
        // 团灭过半破锁
        if (st.peak_alive >= 2 && sq.member_count * 2 <= st.peak_alive) {
            st.is_backcap = false;
            continue;
        }
        // 红队 P1-1: 偷点小队若半数及以上成员触发 A* 不可达拉黑，立即破锁换标防死循环
        if (st.is_backcap) {
            int32_t banned_cnt = 0;
            for (int32_t m = 0; m < sq.member_count; ++m) {
                if (bot_goal_ban_until_[sq.members[m]][st.locked_goal] > now_tick) {
                    ++banned_cnt;
                }
            }
            if (!backcap_needed || ginfo.owner == team ||
                (enemy_or_neutral_cnt >= 2 && st.locked_goal == primary_goal) ||
                (sq.member_count > 0 && banned_cnt * 2 >= sq.member_count)) {
                st.is_backcap = false;
                continue;
            }
        }
        // M2/M3 前线流场硬规则（红队 P0-2：行动模式防守方存活点豁免清零，强制保底留守防丢 B）
        if (!operations_mode_ && cq_unthreatened_rear[st.locked_goal]) {
            st.is_backcap = false;
            continue;
        }
        if (!operations_mode_ && ginfo.owner == team && ginfo.progress >= 98.0f &&
            goal_enemy_near[st.locked_goal] == 0 && goal_enemy_in_zone[st.locked_goal] == 0 &&
            !urgent_cap_goal_[tslot][st.locked_goal] && enemy_or_neutral_cnt > 0 &&
            !is_amiens_cd_active_front(st.locked_goal)) {
            st.is_backcap = false;
            continue;
        }
        // S4-A2.1: 全占开局后方突遭偷点时，立即从前线主旗释放 1 支冗余小队回防（绝不抽空前线）
        if (!operations_mode_ && cq_all_friendly && cq_threatened_rear_cnt > 0 && !cq_released_responder &&
            st.locked_goal == cq_frontline_main && assigned_squads_per_goal[cq_frontline_main] >= 1) {
            cq_released_responder = true;
            st.is_backcap = false;
            continue;
        }
        // M3 P2 红队 P1-2 防乒乓破锁（红队 P1-1：偷点小队豁免 6s 路过近点破锁）
        const uint64_t half_lock = (commit_ticks_cfg > 180ULL) ? (commit_ticks_cfg - 180ULL) : 0ULL;
        const float near_opp_r = compact_map_ ? 40.0f : 65.0f;
        if (!st.is_backcap && now_tick + half_lock >= st.commit_until &&
            Dist2D(sq.centroid, ginfo.pos) > 45.0f) {
            bool found_empty_near = false;
            for (int32_t og = 0; og < cached_goal_count_; ++og) {
                if (og == st.locked_goal || !goals_[og].valid || !IsGoalAllowedForTeam(team, og)) continue;
                if (goals_[og].owner != team && assigned_squads_per_goal[og] == 0 &&
                    Dist2D(sq.centroid, goals_[og].pos) <= near_opp_r) {
                    found_empty_near = true;
                    break;
                }
            }
            if (found_empty_near) {
                continue;
            }
        }
        // 硬防囤点检查（红队 P0-2：行动模式受猛攻的己方点防守上限放宽至 2 支小队）
        const int32_t eff_def_cap = (operations_mode_ && urgent_cap_goal_[tslot][st.locked_goal])
                                        ? std::max(defend_cap, 2)
                                        : defend_cap;
        if (ginfo.owner == team && enemy_or_neutral_cnt > 0 &&
            assigned_squads_per_goal[st.locked_goal] >= eff_def_cap) {
            ++shared.l1_defend_cap_redirects;
            telemetry.Record(shared.log_enable, now_tick, sq.members[0],
                             TelemetryEvent::L1_DEFEND_REDIRECT, st.locked_goal, 0.0f, 0.0f);
            st.is_backcap = false;
            continue;
        }

        sq.keep_lock = true;
        if (st.is_backcap) {
            has_active_backcap_squad = true;
        }
        ++assigned_squads_per_goal[st.locked_goal];
    }

    // 5. 为未锁定/已破锁的小队执行波次主攻 + 行动模式反攻 + 征服敌后偷点求解
    const uint64_t commit_ticks = commit_ticks_cfg;

    // 议题 5 修正: 绝不把队均等级最高的最强战力浪费在跑空点偷家上；
    // 有多支候选小队时，优先由常规/较低均级小队去偷空点，把精锐高阶小队留在激战前线打正面突围与绕敌侧翼/后方袭击！
    int32_t best_backcap_s = -1;
    if (backcap_needed && backcap_goal >= 0 && backcap_goal != primary_goal && !has_active_backcap_squad) {
        int32_t unlocked_cnt = 0;
        for (int32_t s = 0; s < active_cnt; ++s) {
            if (!active_squads[s].keep_lock) {
                ++unlocked_cnt;
            }
        }
        if (assigned_squads_per_goal[primary_goal] >= 1 || unlocked_cnt >= 2) {
            float best_avg_rank = 1e9f;
            uint32_t best_key = 0xFFFFFFFFU;
            for (int32_t s = 0; s < active_cnt; ++s) {
                const ActiveSquad& cand = active_squads[s];
                if (cand.keep_lock) continue;
                int32_t banned_cnt = 0;
                int32_t rank_sum = 0;
                for (int32_t m = 0; m < cand.member_count; ++m) {
                    const int32_t bidx = cand.members[m];
                    if (bot_goal_ban_until_[bidx][backcap_goal] > now_tick) {
                        ++banned_cnt;
                    }
                    rank_sum += static_cast<int32_t>(bot_ranks_[bidx]);
                }
                if (cand.member_count > 0 && banned_cnt * 2 >= cand.member_count) {
                    continue;
                }
                const float avg_rank = (cand.member_count > 0)
                                           ? (static_cast<float>(rank_sum) / static_cast<float>(cand.member_count))
                                           : 0.0f;
                if (best_backcap_s < 0 ||
                    avg_rank < best_avg_rank - 1e-3f ||
                    (std::fabs(avg_rank - best_avg_rank) <= 1e-3f && cand.key < best_key)) {
                    best_backcap_s = s;
                    best_avg_rank  = avg_rank;
                    best_key       = cand.key;
                }
            }
        }
    }

    for (int32_t s = 0; s < active_cnt; ++s) {
        ActiveSquad& sq = active_squads[s];
        SquadState& st  = squads_[tslot][sq.state_slot];

        if (!sq.keep_lock) {
            // 征服反压家真·敌后偷点：当已有至少 1 支小队顶在正面时，派队均等级最高小队直插最空虚敌后点（18s 锁定）
            if (s == best_backcap_s && !has_active_backcap_squad) {
                st.locked_goal  = backcap_goal;
                st.commit_until = now_tick + std::max<uint64_t>(commit_ticks, 540ULL); // >=18s
                st.peak_alive   = sq.member_count;
                st.is_backcap   = true;
                has_active_backcap_squad = true;
                ++assigned_squads_per_goal[backcap_goal];
                ++shared.l1_assigns;
                for (int32_t m = 0; m < sq.member_count; ++m) {
                    const int32_t bidx = sq.members[m];
                    const int32_t spawn_g = QueryBotSpawnGoalLock(bidx, team, now_tick);
                    const int32_t eff_g   = (spawn_g >= 0) ? spawn_g : st.locked_goal;
                    bot_assigned_goal_[bidx] = eff_g;
                    bot_is_backcap_[bidx]    = (eff_g == st.locked_goal);
                    if (eff_g >= 0 && eff_g < MAX_GOALS && bots_[bidx].bot_class == 0) {
                        ++team_goal_assault_cap_cnt_[tslot][eff_g];
                    }
                }
                continue;
            }

            int32_t best_goal = -1;
            float best_cost   = std::numeric_limits<float>::max();

            for (int32_t g = 0; g < cached_goal_count_; ++g) {
                const GoalInfo& gi = goals_[g];
                if (!gi.valid || !IsGoalAllowedForTeam(team, g)) {
                    continue;
                }

                const bool is_friendly = (gi.owner == team);
                // M2 前线流场硬规则 + S4-A2.1 突击征服全占开局空点零分配 + 实时偷家解除跳过
                if (!operations_mode_ && cq_unthreatened_rear[g]) {
                    ++shared.l1_defend_cap_redirects;
                    continue;
                }
                const bool cd_front_hold = is_amiens_cd_active_front(g);
                const bool safe_rear_flag = is_friendly && (gi.progress >= 98.0f) &&
                                            (goal_enemy_near[g] == 0) && (goal_enemy_in_zone[g] == 0) &&
                                            !urgent_cap_goal_[tslot][g] && !cd_front_hold;
                if (!operations_mode_ && safe_rear_flag && enemy_or_neutral_cnt > 0) {
                    ++shared.l1_defend_cap_redirects;
                    continue;
                }
                int32_t eff_def_cap = defend_cap;
                if (operations_mode_ && urgent_cap_goal_[tslot][g]) {
                    eff_def_cap = std::max(defend_cap, 2);
                } else if (!operations_mode_ && is_friendly &&
                           (goal_enemy_in_zone[g] > 0 || gi.progress < 95.0f || urgent_cap_goal_[tslot][g] || goal_enemy_near[g] > 0 || cd_front_hold)) {
                    eff_def_cap = std::max(defend_cap, (goal_enemy_in_zone[g] >= 3 || gi.progress < 65.0f) ? 2 : 1);
                }
                if (is_friendly && (enemy_or_neutral_cnt > 0 || (!operations_mode_ && cq_is_rear_flag[g])) &&
                    assigned_squads_per_goal[g] >= eff_def_cap) {
                    ++shared.l1_defend_cap_redirects;
                    continue;
                }

                float cost = Dist2D(sq.centroid, gi.pos);

                if (!is_friendly) {
                    // 敌/中立点优先；行动模式下沦陷失点额外 -140m 强反攻引力
                    cost -= operations_mode_ ? 140.0f : 90.0f;
                    if (gi.owner == 0 || gi.progress < 90.0f) {
                        cost -= 50.0f;
                    }
                    const int32_t cnt = assigned_squads_per_goal[g];
                    if (g == primary_goal && enemy_or_neutral_cnt >= 2) {
                        if (operations_mode_) {
                            if (cnt == 1) {
                                cost += 45.0f;
                            } else if (cnt == 2) {
                                cost += 90.0f;
                            } else if (cnt >= 3) {
                                cost += static_cast<float>(cnt - 1) * 320.0f;
                            }
                        } else if (amiens_cq && nav_sem_->GoalHasAmiensCdUpper(g, gi.pos)) {
                            // Patch B: 征服亚眠 C/D 主攻拥挤罚分收敛至 +85/+190m，集中兵力围绕 C/D 走廊对决
                            if (cnt == 1) {
                                cost += 85.0f;
                            } else if (cnt >= 2) {
                                cost += 190.0f + static_cast<float>(cnt - 1) * 320.0f;
                            }
                        } else {
                            // Stage 4 Clean-B1: 常规征服多点开花 —— 从第 2 队起施加显著同旗拥挤罚分，避免双敌旗(E/F)单旗扎堆
                            if (cnt == 1) {
                                cost += 220.0f;
                            } else if (cnt >= 2) {
                                cost += 420.0f + static_cast<float>(cnt - 1) * 380.0f;
                            }
                        }
                    } else {
                        cost += static_cast<float>(cnt) * (operations_mode_ ? 120.0f : 260.0f);
                    }
                } else if (operations_mode_) {
                    // 红队 P0-2: 行动模式己方存活点若尚无人守 (cnt==0)，强保底优先留 1 队；已有 1 队则高罚让其余小队反攻失点
                    if (assigned_squads_per_goal[g] == 0) {
                        cost -= 180.0f;
                    } else if (gi.progress < 95.0f) {
                        cost -= 20.0f;
                    } else {
                        cost += 220.0f;
                    }
                    cost += static_cast<float>(assigned_squads_per_goal[g]) * 400.0f;
                } else {
                    // S4-A2.1: 普通征服 & 突击征服实时偷家回防 + 全占开局前线聚焦
                    const bool flag_backcapped = (goal_enemy_in_zone[g] > 0) || (gi.progress < 95.0f) || urgent_cap_goal_[tslot][g];
                    const bool flag_approached = (goal_enemy_near[g] > 0) || (gi.progress < 98.0f);
                    if (flag_backcapped) {
                        const float en_bonus  = std::min(60.0f, static_cast<float>(goal_enemy_near[g] + goal_enemy_in_zone[g]) * 15.0f);
                        const float urg_bonus = urgent_cap_goal_[tslot][g] ? 40.0f : 0.0f;
                        cost -= (140.0f + en_bonus + urg_bonus);
                        cost += static_cast<float>(assigned_squads_per_goal[g]) * 360.0f;
                    } else if (flag_approached) {
                        const float en_bonus = std::min(45.0f, static_cast<float>(goal_enemy_near[g]) * 15.0f);
                        cost -= (120.0f + en_bonus);
                        cost += static_cast<float>(assigned_squads_per_goal[g]) * 380.0f;
                    } else if (cd_front_hold && assigned_squads_per_goal[g] == 0) {
                        // Patch B: 征服亚眠己方满占 C(或 D) 在相邻旗仍归敌方时留 1 队二楼桥头堡架枪
                        cost -= 60.0f;
                    } else if (cq_all_friendly) {
                        // Stage 4.4: 双前线均衡分摊 + 提高同旗叠加罚分，避免全队守方挤死单一前线旗
                        if (g == cq_frontline_main) {
                            cost -= 220.0f;
                            cost += static_cast<float>(assigned_squads_per_goal[g]) * 180.0f;
                        } else if (g == cq_frontline_support) {
                            cost -= 180.0f;
                            cost += static_cast<float>(assigned_squads_per_goal[g]) * 180.0f;
                        } else {
                            cost += 220.0f + static_cast<float>(assigned_squads_per_goal[g]) * 400.0f;
                        }
                    } else {
                        cost += 220.0f + static_cast<float>(assigned_squads_per_goal[g]) * 400.0f;
                    }
                }

                if (cost < best_cost) {
                    best_cost = cost;
                    best_goal = g;
                }
            }

            if (best_goal >= 0) {
                // HC P1-4: 征服 4:1 压家唯一敌点时，奇数小队从次前线己方旗点（如法乌克斯 B 点）侧翼分轴逼近，打破 8 队齐挤单线
                int32_t final_goal = best_goal;
                uint64_t final_commit = commit_ticks;
                if (!operations_mode_ && enemy_or_neutral_cnt == 1 && ((sq.key & 1U) == 1U) &&
                    goals_[best_goal].valid && goals_[best_goal].owner != team) {
                    const Vec3& sole_pos = goals_[best_goal].pos;
                    if (Dist2D(sq.centroid, sole_pos) > 55.0f) {
                        int32_t nearest_f = -1, second_f = -1;
                        float d1 = 1e9f, d2 = 1e9f;
                        for (int32_t fg = 0; fg < cached_goal_count_; ++fg) {
                            if (!goals_[fg].valid || !IsGoalAllowedForTeam(team, fg)) continue;
                            if (goals_[fg].owner != team) continue;
                            const float df = Dist2D(goals_[fg].pos, sole_pos);
                            if (df < d1) {
                                d2 = d1; second_f = nearest_f;
                                d1 = df; nearest_f = fg;
                            } else if (df < d2) {
                                d2 = df; second_f = fg;
                            }
                        }
                        if (second_f >= 0 && assigned_squads_per_goal[second_f] < 2 &&
                            Dist2D(sq.centroid, goals_[second_f].pos) > 22.0f) {
                            final_goal   = second_f;
                            final_commit = 180ULL; // 6s 侧翼中继短锁，到位后立刻转攻唯一敌点
                        }
                    }
                }
                st.locked_goal  = final_goal;
                st.commit_until = now_tick + final_commit;
                st.peak_alive   = sq.member_count;
                st.is_backcap   = false;
                ++assigned_squads_per_goal[final_goal];
                ++shared.l1_assigns;
            }
        }

        // 将小队最终目标写入每个成员的分配表，并统计各旗点己方突击进圈人数 (GM §5 P1-5)
        for (int32_t m = 0; m < sq.member_count; ++m) {
            const int32_t bidx = sq.members[m];
            const int32_t spawn_g = QueryBotSpawnGoalLock(bidx, team, now_tick);
            const int32_t eff_g   = (spawn_g >= 0) ? spawn_g : st.locked_goal;
            bot_assigned_goal_[bidx] = eff_g;
            bot_is_backcap_[bidx]    = (eff_g == st.locked_goal) ? st.is_backcap : false;
            ops_is_guard_bot_[bidx]  = false;
            ops_urgent_collapse_bot_[bidx] = false;
            if (ops_def_depth_active && eff_g >= 0 && eff_g < MAX_GOALS) {
                ops_def_tier_[bidx] = ComputeOpsDefTier(bidx, bots_[bidx].bot_class, eff_g);
            } else {
                ops_def_tier_[bidx] = 0xFFU;
            }
            if (eff_g >= 0 && eff_g < MAX_GOALS && bots_[bidx].bot_class == 0) {
                ++team_goal_assault_cap_cnt_[tslot][eff_g];
            }
        }
    }

    // S4-3 回调: 守方危急回防坍缩（默认 progress < 45% 或失守触发，随 ops_def_strength 平滑调节阈值与召回规模）
    if (ops_def_depth_active && !ops_retreat_active_) {
        for (int32_t g = 0; g < cached_goal_count_; ++g) {
            if (!goals_[g].valid || !IsGoalAllowedForTeam(team, g)) continue;
            const bool flag_urgent = (goals_[g].owner != team) || (goals_[g].progress < def_urg_prog) || urgent_cap_goal_[tslot][g];
            if (!flag_urgent) continue;

            bool triggered_any = false;
            for (int32_t k = 0; k < team_bot_cnt; ++k) {
                const int32_t bidx = team_bots[k];
                if (bot_assigned_goal_[bidx] != g) continue;
                if (ops_def_tier_[bidx] != 1U || bots_[bidx].bot_class == 3) continue;
                // 默认 (def_str 76..124): 召回约一半 Tier 2 (偶数槽); 高档 (>=125) 全召 Tier 2; 低档 (<=75) 仅召回 1/4
                if (g_l1_ops_def_strength <= 75) {
                    if ((bidx & 3) != 0) continue;
                } else if (g_l1_ops_def_strength < 125) {
                    if ((bidx & 1) != 0) continue;
                }
                ops_urgent_collapse_bot_[bidx] = true;
                if (tactical_[bidx].hold_until > now_tick || tactical_[bidx].intent != TacticalIntent::CAP_CORE) {
                    tactical_[bidx].hold_until   = 0ULL;
                    tactical_[bidx].commit_until = 0ULL;
                    SetTpsProtectBit(shared, bidx, false);
                    triggered_any = true;
                }
            }
            if (triggered_any) {
                ++ops_urgent_collapse_triggers_;
            }
        }
    }
}

uint8_t L1Director::ComputeOpsDefTier(int32_t bot_idx, int32_t bot_class, int32_t goal_id) const noexcept {
    // 按同旗同兵种在场守军顺序做确定性分层配额，消除小样本哈希扎堆导致 Tier 1 失衡
    int32_t cls_rank = 0;
    const int32_t limit = (bot_idx < cached_bot_count_) ? bot_idx : cached_bot_count_;
    for (int32_t i = 0; i < limit; ++i) {
        if (!bots_[i].valid || !bots_[i].alive || bots_[i].team != defender_team_) continue;
        if (bots_[i].bot_class != bot_class) continue;
        if (bot_assigned_goal_[i] == goal_id) {
            ++cls_rank;
        }
    }
    const int32_t shift = (goal_id >= 0 ? goal_id : 0) + static_cast<int32_t>(ops_sector_epoch_);
    const int32_t m = (cls_rank + shift) % 10;
    // 外扩三梯队（交错槽位消除小样本尾桶扎堆）: 突/医/支/侦加权均值落在 Tier 1 (27.5% 点内) / Tier 2 (45.0% 18~38m 外围战壕) / Tier 3 (27.5% 二线高点)
    static constexpr uint8_t kAssaultTiers[10] = {0U, 1U, 0U, 1U, 0U, 0U, 1U, 0U, 1U, 2U}; // 50% T1, 40% T2, 10% T3
    static constexpr uint8_t kMedicTiers[10]   = {0U, 1U, 0U, 1U, 2U, 0U, 1U, 0U, 1U, 1U}; // 40% T1, 50% T2, 10% T3
    static constexpr uint8_t kSupportTiers[10] = {1U, 0U, 1U, 2U, 1U, 1U, 0U, 1U, 2U, 1U}; // 20% T1, 60% T2, 20% T3
    static constexpr uint8_t kReconTiers[10]   = {2U, 1U, 2U, 2U, 1U, 2U, 2U, 1U, 2U, 2U}; //  0% T1, 30% T2, 70% T3
    static constexpr uint8_t kDefaultTiers[10] = {0U, 1U, 2U, 1U, 0U, 1U, 1U, 2U, 0U, 1U}; // 30% T1, 50% T2, 20% T3
    switch (bot_class) {
        case 0: return kAssaultTiers[m];
        case 1: return kMedicTiers[m];
        case 2: return kSupportTiers[m];
        case 3: return kReconTiers[m];
        default: return kDefaultTiers[m];
    }
}

Vec3 L1Director::ComputeOpsAttackDir(int32_t goal_id) const noexcept {
    Vec3 gpos{};
    if (goal_id >= 0 && goal_id < cached_goal_count_ && goals_[goal_id].valid) {
        gpos = goals_[goal_id].pos;
    }
    float vx = 0.0f;
    float vz = 0.0f;
    bool has_primary = false;

    // 1. 旧扇区旗质心方向
    Vec3 prev_c{};
    if (ops_prev_union_ != 0ULL && GetOpsFlagCentroid(ops_prev_union_, prev_c)) {
        const float dx = prev_c.x - gpos.x;
        const float dz = prev_c.z - gpos.z;
        const float d = std::sqrt(dx * dx + dz * dz);
        if (d > 2.0f) {
            vx = dx / d;
            vz = dz / d;
            has_primary = true;
        }
    }

    // 2. 融合同扇区已被攻方占领的邻旗方向
    if (attacker_team_ == 1 || attacker_team_ == 2) {
        float sx = 0.0f, sz = 0.0f;
        int32_t scnt = 0;
        const uint64_t act_mask = (ops_active_union_ != 0ULL) ? ops_active_union_ : (team_goal_mask_[0] | team_goal_mask_[1]);
        for (int32_t g = 0; g < cached_goal_count_; ++g) {
            if (g == goal_id || !goals_[g].valid) continue;
            if (act_mask != 0ULL && ((act_mask >> static_cast<uint32_t>(g)) & 1ULL) == 0ULL) continue;
            if (goals_[g].owner == attacker_team_) {
                sx += goals_[g].pos.x;
                sz += goals_[g].pos.z;
                ++scnt;
            }
        }
        if (scnt > 0) {
            const float dx = (sx / static_cast<float>(scnt)) - gpos.x;
            const float dz = (sz / static_cast<float>(scnt)) - gpos.z;
            const float d = std::sqrt(dx * dx + dz * dz);
            if (d > 2.0f) {
                const float nx = dx / d;
                const float nz = dz / d;
                if (has_primary) {
                    const float bx = vx * 0.65f + nx * 0.35f;
                    const float bz = vz * 0.65f + nz * 0.35f;
                    const float bd = std::sqrt(bx * bx + bz * bz);
                    if (bd > 1e-4f) {
                        vx = bx / bd;
                        vz = bz / bd;
                    }
                } else {
                    vx = nx;
                    vz = nz;
                    has_primary = true;
                }
            }
        }
    }

    // 3. 兜底：背离未解锁深层旗质心方向，或攻方活跃质心方向
    if (!has_primary) {
        uint64_t full_mask = 0ULL;
        for (int32_t g = 0; g < cached_goal_count_; ++g) {
            if (goals_[g].valid) full_mask |= (1ULL << static_cast<uint32_t>(g));
        }
        const uint64_t act_mask = (ops_active_union_ != 0ULL) ? ops_active_union_ : (team_goal_mask_[0] | team_goal_mask_[1]);
        const uint64_t deep_mask = full_mask & ~act_mask;
        Vec3 deep_c{};
        if (deep_mask != 0ULL && GetOpsFlagCentroid(deep_mask, deep_c)) {
            const float dx = gpos.x - deep_c.x;
            const float dz = gpos.z - deep_c.z;
            const float d = std::sqrt(dx * dx + dz * dz);
            if (d > 2.0f) {
                vx = dx / d;
                vz = dz / d;
                has_primary = true;
            }
        }
    }
    if (!has_primary && (attacker_team_ == 1 || attacker_team_ == 2)) {
        float ax = 0.0f, az = 0.0f;
        int32_t acnt = 0;
        for (int32_t i = 0; i < cached_bot_count_; ++i) {
            if (bots_[i].valid && bots_[i].alive && bots_[i].team == attacker_team_) {
                ax += bots_[i].pos.x;
                az += bots_[i].pos.z;
                ++acnt;
            }
        }
        if (acnt > 0) {
            const float dx = (ax / static_cast<float>(acnt)) - gpos.x;
            const float dz = (az / static_cast<float>(acnt)) - gpos.z;
            const float d = std::sqrt(dx * dx + dz * dz);
            if (d > 2.0f) {
                vx = dx / d;
                vz = dz / d;
                has_primary = true;
            }
        }
    }
    if (!has_primary) {
        vx = 0.0f;
        vz = 1.0f;
    }
    return Vec3{vx, 0.0f, vz};
}

Vec3 L1Director::ComputeTpsPosition(int32_t bot_idx,
                                    TacticalIntent intent,
                                    int32_t goal_id,
                                    uint8_t fallback_level,
                                    const BotNav* nav,
                                    bool& out_high_vantage,
                                    bool& out_has_aim_yaw,
                                    float& out_aim_yaw,
                                    bool* out_is_upper,
                                    const IBf1Runtime* rt) const noexcept {
    if (out_is_upper != nullptr) {
        *out_is_upper = false;
    }
    out_high_vantage = false;
    out_has_aim_yaw  = false;
    out_aim_yaw      = 0.0f;
    const Vec3 gpos = goals_[goal_id].pos;
    const BotSnapshot& self = bots_[bot_idx];

    // M3 P4: 若已加载当前地图 Tier-2 .tac.bin 战术图谱，优先为 Support/Recon 匹配未被占满的黄金二楼窗口/高台；
    // 若无匹配或路径失败回退 (fallback_level >= 1)，100% 无缝回退到 Tier-1 通用 .nav 算法，绝不影响正常走线！
    const bool amiens_cd_mode = (nav_sem_ != nullptr) && nav_sem_->IsAmiensCdActive();
    if (!amiens_cd_mode && atlas_ != nullptr && atlas_->IsLoaded() && fallback_level == 0U &&
        (intent == TacticalIntent::MID_OVERWATCH || intent == TacticalIntent::LONG_VANTAGE)) {
        Vec3 occ_tps[MAX_BOTS]{};
        int32_t occ_cnt = 0;
        for (int32_t j = 0; j < cached_bot_count_; ++j) {
            if (j == bot_idx || !tactical_[j].has_tps || tactical_[j].tps_goal_id != goal_id) {
                continue;
            }
            if (!bots_[j].valid || !bots_[j].alive || bots_[j].team != self.team) {
                continue;
            }
            occ_tps[occ_cnt++] = tactical_[j].tps_pos;
        }
        Vec3 atlas_pos{};
        bool is_high = false;
        bool has_aim = false;
        float aim_y  = 0.0f;
        if (atlas_->SelectBestNode(self.bot_class, self.pos, gpos, occ_tps, occ_cnt, atlas_pos, is_high, &has_aim, &aim_y, self.team)) {
            out_high_vantage = is_high;
            out_has_aim_yaw  = has_aim;
            out_aim_yaw      = aim_y;
            return atlas_pos;
        }
    }

    // 计算进攻基准方向：从 Bot 当前位置（若距旗点太近则用确定性方位角）指向旗点
    float dx = gpos.x - self.pos.x;
    float dz = gpos.z - self.pos.z;
    float d2 = std::sqrt(dx * dx + dz * dz);
    float dir_x = 0.0f;
    float dir_z = 1.0f;
    if (d2 > 4.0f) {
        dir_x = dx / d2;
        dir_z = dz / d2;
    } else {
        const float ang = static_cast<float>((bot_idx * 137) % 360) * (3.14159265f / 180.0f);
        dir_x = std::cos(ang);
        dir_z = std::sin(ang);
    }

    // 根据兵种意图与回退等级决定距旗点半径 + 侧翼偏角（全部在旗点后方/侧翼，绝不冲过旗点送背身）
    // fallback_level: 0=原半径, 1=减半半径, 2=旗点核心, 3=精确旗点中心(radius=0, 彻底保底可达；若旗杆不可走则吸附圈内最近可走格)
    if (fallback_level >= 3U) {
        if (nav != nullptr || nav_sem_ != nullptr) {
            NavMeshHeader fb_hdr{};
            const void* raw_nav_ptr = (nav != nullptr) ? nav->navmesh_ptr : nullptr;
            bool ok_fb_hdr = (nav_sem_ != nullptr) && nav_sem_->ResolveHeaderForPoint(raw_nav_ptr, gpos.x, gpos.z, fb_hdr);
            if (!ok_fb_hdr && raw_nav_ptr != nullptr) {
                ok_fb_hdr = TerrainMap::ReadHeader(raw_nav_ptr, fb_hdr);
            }
            if (ok_fb_hdr) {
                float ref_y = gpos.y;
                if (nav_sem_ != nullptr && rt != nullptr && nav_sem_->IsReady(fb_hdr.nav_id)) {
                    int32_t in_nodes = 0;
                    float in_y = gpos.y;
                    if (nav_sem_->FindIndoorCaptureAnchor(fb_hdr, goal_id, gpos, rt, in_nodes, in_y)) {
                        ref_y = in_y;
                    }
                }
                Vec3 snapped_fb{};
                if (SnapGoalToWalkableInCaptureZone(fb_hdr, nav_sem_, goal_id, gpos, ref_y, rt, snapped_fb)) {
                    return snapped_fb;
                }
            }
        }
        return gpos;
    }

    float radius = 3.5f;
    float side_deg = 0.0f;
    const float side_sign = ((bot_idx & 1) == 0) ? 1.0f : -1.0f;
    const float frac = static_cast<float>((bot_idx * 29 + goal_id * 11) % 100) / 100.0f;
    const int32_t self_tslot = TeamToSlot(self.team);
    const bool ops_urgent_flag =
        operations_mode_ && (self_tslot >= 0) &&
        ((self.team == defender_team_ && ops_def_depth_on_)
             ? ops_urgent_collapse_bot_[bot_idx]
             : (urgent_cap_goal_[self_tslot][goal_id] || ops_urgent_collapse_bot_[bot_idx]));
    const bool ops_def_depth_bot =
        operations_mode_ && ops_def_depth_on_ && (self.team == defender_team_) && !ops_urgent_flag;
    const uint8_t ops_tier = ops_def_depth_bot
        ? ((ops_def_tier_[bot_idx] < 3U) ? ops_def_tier_[bot_idx] : ComputeOpsDefTier(bot_idx, self.bot_class, goal_id))
        : 0xFFU;
    const bool ops_atk_guard_screen =
        operations_mode_ && ops_director_on_ && (self.team == attacker_team_) &&
        ops_is_guard_bot_[bot_idx] && (goals_[goal_id].owner == self.team) && !ops_urgent_flag;
    // S4-3: 取消行动守方稳态及攻方前推护旗防线的 0.72f 缩圈（紧凑图取 0.65f）；主攻冲点与急回防保留紧凑进圈
    const float map_scale = (ops_def_depth_bot || ops_atk_guard_screen)
        ? (compact_map_ ? 0.65f : 1.0f)
        : ((compact_map_ ? 0.55f : 1.0f) * (operations_mode_ ? 0.72f : 1.0f));

    Vec3 cand{};
    if (ops_atk_guard_screen && fallback_level < 2U) {
        // S5-2 行动攻方已占旗前推反制屏：朝守军反扑轴线（纵深后方 + 未克敌旗 + 95m 内逼近守军）前推两层防线，持续给守方反推施加正面火力压力
        const Vec3 u_atk = ComputeOpsAttackDir(goal_id);
        float thx = -u_atk.x * 0.55f;
        float thz = -u_atk.z * 0.55f;
        float best_ug_d = std::numeric_limits<float>::max();
        int32_t best_ug = -1;
        for (int32_t og = 0; og < cached_goal_count_; ++og) {
            if (og == goal_id || !goals_[og].valid || !IsGoalAllowedForTeam(self.team, og)) continue;
            if (goals_[og].owner == self.team) continue;
            const float gd = Dist2D(gpos, goals_[og].pos);
            if (gd > 5.0f && gd < best_ug_d) {
                best_ug_d = gd;
                best_ug   = og;
            }
        }
        if (best_ug >= 0) {
            const float ux = (goals_[best_ug].pos.x - gpos.x) / best_ug_d;
            const float uz = (goals_[best_ug].pos.z - gpos.z) / best_ug_d;
            thx += ux * 0.45f;
            thz += uz * 0.45f;
        }
        float enx = 0.0f, enz = 0.0f;
        int32_t enc = 0;
        for (int32_t j = 0; j < cached_bot_count_; ++j) {
            if (!bots_[j].valid || !bots_[j].alive || bots_[j].team == 0 || bots_[j].team == self.team) continue;
            const float ed = Dist2D(bots_[j].pos, gpos);
            if (ed > 2.0f && ed <= 95.0f) {
                enx += (bots_[j].pos.x - gpos.x) / ed;
                enz += (bots_[j].pos.z - gpos.z) / ed;
                ++enc;
            }
        }
        if (enc > 0) {
            thx += (enx / static_cast<float>(enc)) * 0.75f;
            thz += (enz / static_cast<float>(enc)) * 0.75f;
        }
        const float th_len = std::sqrt(thx * thx + thz * thz);
        if (th_len > 1e-3f) {
            thx /= th_len;
            thz /= th_len;
        } else {
            thx = -u_atk.x;
            thz = -u_atk.z;
        }
        const float r_scale = ((fallback_level == 1U) ? 0.60f : 1.0f) * map_scale;
        const bool inner_guard = (self.bot_class == 0) || (self.bot_class == 1 && ((bot_idx & 1) == 0));
        if (inner_guard) {
            radius   = (7.5f + frac * 7.0f) * r_scale;   // [7.5m, 14.5m] 撤离空旷旗杆、前推至街口/掩体边沿拦截线
            if (fallback_level == 0U && radius < 7.0f) radius = 7.0f;
            side_deg = (frac - 0.5f) * 140.0f;
        } else {
            radius   = (14.0f + frac * 11.0f) * r_scale; // [14.0m, 25.0m] 旗前反推压制火力层
            if (fallback_level == 0U && radius < 11.0f) radius = 11.0f;
            side_deg = (frac - 0.5f) * 120.0f;
        }
        const float rad = side_deg * (3.14159265f / 180.0f);
        const float cs  = std::cos(rad);
        const float sn  = std::sin(rad);
        const float fx  = thx * cs - thz * sn;
        const float fz  = thx * sn + thz * cs;
        cand = Vec3{gpos.x + fx * radius, gpos.y, gpos.z + fz * radius};
        const float sector_off_rad = (((bot_idx & 1) == 0) ? 28.0f : -28.0f) * (3.14159265f / 180.0f);
        out_has_aim_yaw = true;
        out_aim_yaw     = -std::atan2(thx, thz) + sector_off_rad;
    } else if (ops_def_depth_bot && fallback_level < 2U) {
        const Vec3 u_atk = ComputeOpsAttackDir(goal_id);
        const float r_scale = ((fallback_level == 1U) ? 0.60f : 1.0f) * map_scale;
        if (ops_tier == 0U) {
            // Tier 1 点内/圈缘反斜面对抗层: [5.0m, 12.5m]（避开 <4.5m 贴旗杆）
            radius   = (5.0f + frac * 7.5f) * r_scale;
            if (!compact_map_ && fallback_level == 0U && radius < 5.0f) radius = 5.0f;
            side_deg = (frac - 0.5f) * 220.0f;
        } else if (ops_tier == 1U) {
            // 手术 3: 守方 Tier 2 回收至旗圈周边 [8.0m, 20.0m]，不再在旗前 50m 构筑超前拒止线锁死攻方复活
            radius   = (8.0f + frac * 12.0f) * r_scale;
            side_deg = (frac - 0.5f) * 170.0f;
        } else {
            // Tier 3 二线/二楼高台火力层: 径向 [18.0m, 40.0m]
            radius   = (18.0f + frac * 22.0f) * r_scale;
            side_deg = (frac - 0.5f) * 160.0f;
        }
        const float rad = side_deg * (3.14159265f / 180.0f);
        const float cs = std::cos(rad);
        const float sn = std::sin(rad);
        const float fx = u_atk.x * cs - u_atk.z * sn;
        const float fz = u_atk.x * sn + u_atk.z * cs;
        cand = Vec3{gpos.x + fx * radius, gpos.y, gpos.z + fz * radius};
        // 手术 3: 守军保留自然扇区微偏 (±35° 按槽位奇偶扇面覆盖)，恢复真人防线的侧翼可突破性
        const float sector_off_rad = (((bot_idx & 1) == 0) ? 35.0f : -35.0f) * (3.14159265f / 180.0f);
        out_has_aim_yaw = true;
        out_aim_yaw     = -std::atan2(u_atk.x, u_atk.z) + sector_off_rad;
    } else {
        if (ops_urgent_collapse_bot_[bot_idx] && fallback_level < 2U) {
            // S4-3 危急回防坍缩: CAP_CORE [2.5m, 7.5m] 全速回圈顶进度
            radius   = 2.5f + frac * 5.0f;
            side_deg = (frac - 0.5f) * 160.0f;
        } else if (fallback_level >= 2U || intent == TacticalIntent::CAP_CORE) {
            radius   = (1.8f + frac * 3.8f) * map_scale; // 1.8..5.6m 核心进圈保 <20m 近战交火密度
            side_deg = (frac - 0.5f) * 160.0f;
        } else {
            const float r_scale = ((fallback_level == 1U) ? 0.52f : 1.0f) * map_scale;
            switch (intent) {
                case TacticalIntent::FLANK_ENTRY:
                    if (bot_ranks_[bot_idx] >= 100U && fallback_level == 0U) {
                        // 议题 5 修正: 高阶精锐绕敌侧翼与后方袭击（相对来向 -dir 偏转 ±80°..140°，切入敌点侧翼/背后 7..13m，
                        // 经 .nav 与战区边界校验，不可达时自动逐级退化，不跑空点偷家）
                        radius   = (7.0f + frac * 6.0f) * r_scale;
                        side_deg = side_sign * (80.0f + frac * 60.0f);
                    } else {
                        radius   = (5.0f + frac * 4.5f) * r_scale; // 5.0..9.5m 侧翼切入圈缘（不甩出 40m 外围）
                        side_deg = side_sign * (30.0f + frac * 25.0f);
                    }
                    break;
                case TacticalIntent::SECOND_LINE_FOLLOW:
                    radius   = (6.5f + frac * 5.0f) * r_scale; // 6.5..11.5m 二线医疗紧随突击保救人与中近距火力
                    side_deg = side_sign * (12.0f + frac * 20.0f);
                    break;
                case TacticalIntent::MID_OVERWATCH:
                    radius   = (13.0f + frac * 9.0f) * r_scale; // 13..22m 点外/二楼中距架枪
                    side_deg = side_sign * (18.0f + frac * 32.0f);
                    break;
                case TacticalIntent::LONG_VANTAGE:
                    radius   = (22.0f + frac * 13.0f) * r_scale; // 22..35m 二楼回廊/高点架狙（收敛 45m 超远外绕）
                    side_deg = side_sign * (16.0f + frac * 36.0f);
                    break;
                case TacticalIntent::CAP_CORE:
                default:
                    radius   = (2.0f + frac * 3.6f) * map_scale;
                    side_deg = (frac - 0.5f) * 160.0f;
                    break;
            }
        }

        // 从旗点沿 (-dir) 旋转 side_deg 偏移 radius，落在己方来向侧翼；
        // 手术 3: 攻方 CAP_CORE 采样锚点优先旗心/来向内侧 (+0.35 * dir 至旗心) 而非旗后 -dir
        const float rad = side_deg * (3.14159265f / 180.0f);
        const float cs = std::cos(rad);
        const float sn = std::sin(rad);
        const bool is_atk_cap_core_anchor =
            (intent == TacticalIntent::CAP_CORE || ops_urgent_collapse_bot_[bot_idx] || fallback_level >= 2U) &&
            (!operations_mode_ || self.team == attacker_team_);
        if (is_atk_cap_core_anchor) {
            const float fwd_x = dir_x * cs - dir_z * sn;
            const float fwd_z = dir_x * sn + dir_z * cs;
            cand = Vec3{
                gpos.x + fwd_x * (radius * 0.35f),
                gpos.y,
                gpos.z + fwd_z * (radius * 0.35f)
            };
        } else {
            const float back_x = -dir_x * cs - (-dir_z) * sn;
            const float back_z = -dir_x * sn + (-dir_z) * cs;
            cand = Vec3{
                gpos.x + back_x * radius,
                gpos.y,
                gpos.z + back_z * radius
            };
        }
    }

    // 手术 3: 占领圈内 CAP_CORE 友军互斥收紧至 1.6m（征服与行动通用，小旗圈可轻松站满 15~20 人）
    const bool is_cap_core_intent = (!ops_def_depth_bot) &&
                                    (intent == TacticalIntent::CAP_CORE || ops_urgent_collapse_bot_[bot_idx] || fallback_level >= 2U);
    const float repel_dist = ops_def_depth_bot ? 5.5f : (is_cap_core_intent ? 1.6f : 4.5f);
    const float repel_pad  = is_cap_core_intent ? 0.05f : 0.5f;
    for (int32_t j = 0; j < cached_bot_count_; ++j) {
        if (j == bot_idx || !tactical_[j].has_tps || tactical_[j].tps_goal_id != goal_id) {
            continue;
        }
        if (!bots_[j].valid || !bots_[j].alive || bots_[j].team != self.team) {
            continue;
        }
        const float ex = cand.x - tactical_[j].tps_pos.x;
        const float ez = cand.z - tactical_[j].tps_pos.z;
        const float ed = std::sqrt(ex * ex + ez * ez);
        if (ed < repel_dist) {
            const float push = (repel_dist - ed) + repel_pad;
            if (ed > 0.1f) {
                cand.x += (ex / ed) * push;
                cand.z += (ez / ed) * push;
            } else {
                cand.x += side_sign * (repel_dist + repel_pad);
            }
        }
    }

    // S4-3: 行动守方防贴旗杆与梯队最小半径硬保底（Tier 2 随回收降至 8.0m）
    if (ops_def_depth_bot && !compact_map_ && fallback_level == 0U) {
        const float min_tier_r = (ops_tier == 2U) ? 18.0f : ((ops_tier == 1U) ? 8.0f : 5.0f);
        const float pdx = cand.x - gpos.x;
        const float pdz = cand.z - gpos.z;
        const float pd  = std::sqrt(pdx * pdx + pdz * pdz);
        if (pd < min_tier_r) {
            if (pd > 0.1f) {
                cand.x = gpos.x + (pdx / pd) * min_tier_r;
                cand.z = gpos.z + (pdz / pd) * min_tier_r;
            } else {
                const float ang = static_cast<float>((bot_idx * 137) % 360) * (3.14159265f / 180.0f);
                cand.x = gpos.x + std::cos(ang) * min_tier_r;
                cand.z = gpos.z + std::sin(ang) * min_tier_r;
            }
        }
    }

    // S4.5-Amiens + Patch B: 征服亚眠 C/D 二楼分池（窗位架枪<=5 / 走廊穿插<=3 / CAP_CORE跨桥接力<=6）+ 楼梯口负载均衡
    if (amiens_cd_mode && bot_idx >= 0 && bot_idx < MAX_BOTS) {
        AmiensBotUpperRoute& route = s_amiens_route[bot_idx];
        const bool goal_is_cd =
            (goal_id >= 0 && goal_id < MAX_GOALS) &&
            nav_sem_->GoalHasAmiensCdUpper(goal_id, gpos);
        const bool cb_tripped =
            (goal_id >= 0 && goal_id < MAX_GOALS) &&
            (s_amiens_goal_cb[goal_id].blocked_until > 0ULL);
        const bool def_tier_wants_upper =
            ops_def_depth_bot &&
            (ops_tier == 2U ||
             (ops_tier == 1U && (((bot_idx * 7 + goal_id * 3) & 0x7FFFFFFF) % 20) < 13));
        const bool atk_intent_wants_upper =
            (!ops_def_depth_bot) &&
            (intent == TacticalIntent::LONG_VANTAGE ||
             intent == TacticalIntent::MID_OVERWATCH ||
             intent == TacticalIntent::FLANK_ENTRY ||
             intent == TacticalIntent::SECOND_LINE_FOLLOW);

        Vec3 occ_tps[MAX_BOTS]{};
        int32_t occ_cnt = 0;
        Vec3 active_entries[MAX_BOTS]{};
        int32_t active_entry_cnt = 0;
        int32_t team_window_cnt = 0;
        int32_t team_transit_cnt = 0;
        int32_t team_bridge_cnt = 0;
        Vec3 hot_sum{};
        int32_t hot_cnt = 0;
        if (fallback_level == 0U && goal_is_cd && !cb_tripped && !ops_urgent_flag) {
            for (int32_t j = 0; j < cached_bot_count_; ++j) {
                if (!bots_[j].valid || !bots_[j].alive || bots_[j].team != self.team) continue;
                if ((bots_[j].visible != 0U || bots_[j].combat_state == 1U) &&
                    Dist2D(bots_[j].combat_target_pos, gpos) <= 75.0f) {
                    hot_sum.x += bots_[j].combat_target_pos.x;
                    hot_sum.z += bots_[j].combat_target_pos.z;
                    ++hot_cnt;
                }
                if (j == bot_idx) continue;
                if (s_amiens_route[j].has_portal && active_entry_cnt < MAX_BOTS) {
                    active_entries[active_entry_cnt++] = s_amiens_route[j].entry_1f;
                }
                if (s_amiens_route[j].is_bridge_relay && s_amiens_route[j].bridge_stage > 0U &&
                    s_amiens_route[j].bridge_stage < 3U) {
                    ++team_bridge_cnt;
                }
                if (tactical_[j].has_tps && tactical_[j].tps_goal_id == goal_id && tactical_[j].tps_is_upper) {
                    if (tactical_[j].intent == TacticalIntent::MID_OVERWATCH ||
                        tactical_[j].intent == TacticalIntent::LONG_VANTAGE) {
                        ++team_window_cnt;
                    } else {
                        ++team_transit_cnt;
                    }
                    if (occ_cnt < MAX_BOTS) {
                        occ_tps[occ_cnt++] = tactical_[j].tps_pos;
                    }
                }
            }
        }

        if (fallback_level == 0U && goal_is_cd && !cb_tripped && !ops_urgent_flag &&
            !(bot_is_backcap_[bot_idx] && self.bot_class != 3) &&
            Dist2D(self.pos, gpos) <= 65.0f &&
            (def_tier_wants_upper || atk_intent_wants_upper)) {
            const bool want_window =
                ops_def_depth_bot ||
                (intent == TacticalIntent::MID_OVERWATCH || intent == TacticalIntent::LONG_VANTAGE);
            const bool pool_ok = want_window ? (team_window_cnt < 5) : (team_transit_cnt < 3);
            if (pool_ok && (team_window_cnt + team_transit_cnt) < 8) {
                // Patch B: 移除 -dir 后置锚点偏置，改沿 C–D 南北走廊轴线 (Z≈-24.5 / -61.5) 与对方旗侧选点
                const float toward_opp_x = (gpos.x < 5.4f) ? 16.0f : -16.0f;
                const float corridor_z   = ((bot_idx & 2) == 0) ? -24.5f : -61.5f;
                Vec3 upper_hint{gpos.x + toward_opp_x, gpos.y, corridor_z};
                if (route.force_rotate_window) {
                    if (tactical_[bot_idx].has_tps && occ_cnt < MAX_BOTS) {
                        occ_tps[occ_cnt++] = tactical_[bot_idx].tps_pos;
                    }
                    if (hot_cnt > 0) {
                        const float hx = (hot_sum.x / static_cast<float>(hot_cnt)) - gpos.x;
                        const float hz = (hot_sum.z / static_cast<float>(hot_cnt)) - gpos.z;
                        const float hl = std::sqrt(hx * hx + hz * hz);
                        if (hl > 1.0f) {
                            upper_hint = Vec3{gpos.x + (hx / hl) * 20.0f, gpos.y, gpos.z + (hz / hl) * 20.0f};
                        }
                    } else {
                        const float opp_x = (gpos.x < 5.4f) ? 37.40f : -26.60f;
                        const float ox = opp_x - gpos.x;
                        const float ol = std::fabs(ox);
                        if (ol > 1.0f) {
                            upper_hint = Vec3{gpos.x + (ox / ol) * 22.0f, gpos.y, corridor_z};
                        }
                    }
                }
                const bool prefer_duel_aim = ((bot_idx & 1) != 0);
                Vec3 am_tps{};
                Vec3 am_entry{};
                uint32_t am_nav_id = 0U;
                bool am_has_aim = false;
                float am_aim_yaw = 0.0f;
                if (nav_sem_->FindAmiensCdUpperTps(gpos, self.pos, upper_hint, want_window,
                                                   occ_tps, occ_cnt, am_tps, am_entry, am_nav_id,
                                                   &am_has_aim, &am_aim_yaw,
                                                   active_entries, active_entry_cnt, prefer_duel_aim)) {
                    route.upper_nav_id        = am_nav_id;
                    route.entry_1f            = am_entry;
                    route.is_bridge_relay     = false;
                    route.bridge_stage        = 0U;
                    route.bridge_goal_id      = -1;
                    route.entry_stall_ticks   = 0U;
                    route.has_portal          = true;
                    route.inrange_replanned   = false;
                    route.stage2_replanned    = false;
                    route.force_rotate_window = false;
                    out_high_vantage          = true;
                    if (!ops_def_depth_bot && am_has_aim) {
                        out_has_aim_yaw = true;
                        out_aim_yaw     = am_aim_yaw;
                    }
                    if (out_is_upper != nullptr) {
                        *out_is_upper = true;
                    }
                    return am_tps;
                }
            }
        } else if (!operations_mode_ && fallback_level == 0U && goal_is_cd && !cb_tripped && !ops_urgent_flag &&
                   intent == TacticalIntent::CAP_CORE && tactical_[bot_idx].squad_flank_lane == 1U &&
                   team_bridge_cnt < 6 &&
                   self.pos.x >= -72.0f && self.pos.x <= 86.0f &&
                   self.pos.z >= -86.0f && self.pos.z <= 26.0f) {
            // Patch B: C↔D CAP_CORE 二楼跨桥接力池（仅 flank_lane==1，单队并发<=6）
            const float d_goal_cd = Dist2D(self.pos, gpos);
            if (d_goal_cd >= 28.0f && d_goal_cd <= 95.0f) {
                Vec3 b_entry{};
                Vec3 b_top_dst{};
                uint32_t b_nav_id = 0U;
                if (nav_sem_->FindAmiensTransitBridge(self.pos, gpos, active_entries, active_entry_cnt,
                                                      b_entry, b_top_dst, b_nav_id)) {
                    route.upper_nav_id        = b_nav_id;
                    route.entry_1f            = b_entry;
                    route.bridge_top_dst      = b_top_dst;
                    route.bridge_goal_id      = goal_id;
                    route.bridge_stage        = 1U;
                    route.is_bridge_relay     = true;
                    route.has_portal          = true;
                    route.entry_stall_ticks   = 0U;
                    route.inrange_replanned   = false;
                    route.stage2_replanned    = false;
                    route.pending_drop_replan = false;
                    route.force_rotate_window = false;
                    // 返回 1F CAP_CORE 落点作为 Stage 3 最终目标
                    goto amiens_finish_ground_tps;
                }
            }
        }
        route.upper_nav_id        = 0U;
        route.has_portal          = false;
        route.is_bridge_relay     = false;
        route.bridge_stage        = 0U;
        route.bridge_goal_id      = -1;
        route.entry_stall_ticks   = 0U;
        route.inrange_replanned   = false;
        route.stage2_replanned    = false;
        route.pending_drop_replan = false;
        route.force_rotate_window = false;
    }
amiens_finish_ground_tps:

    // M2 + Stage 3 + S4-3: 优先用 NavSemanticMap 检索经离线连通性认证的二楼高台 / 侧翼掩体格，否则回退 ProjectToWalkableTps
    NavMeshHeader final_hdr{};
    bool has_hdr_final = false;
    if (nav != nullptr || nav_sem_ != nullptr) {
        NavMeshHeader hdr{};
        const void* raw_nav_ptr = (nav != nullptr) ? nav->navmesh_ptr : nullptr;
        bool has_hdr = (nav_sem_ != nullptr) && nav_sem_->ResolveHeaderForPoint(raw_nav_ptr, gpos.x, gpos.z, hdr);
        if (!has_hdr && raw_nav_ptr != nullptr) {
            has_hdr = TerrainMap::ReadHeader(raw_nav_ptr, hdr);
        }
        if (has_hdr) {
            final_hdr     = hdr;
            has_hdr_final = true;
            NavMeshHeader alt_hdr{};
            const bool has_alt_hdr = (nav_sem_ != nullptr) &&
                                     nav_sem_->ResolveHeaderForPoint(nullptr, gpos.x, gpos.z, alt_hdr) &&
                                     (alt_hdr.nav_id != hdr.nav_id) &&
                                     nav_sem_->IsReady(alt_hdr.nav_id);

            // Wave 2C (专题 D): 探测双层地堡室内占领锚点（必须通过 IsPointInGoalCaptureZone 实测验证且节点 >= 8）
            int32_t indoor_cap_nodes = 0;
            float indoor_ref_y = gpos.y;
            bool has_indoor_cap = false;
            if (nav_sem_ != nullptr && rt != nullptr) {
                if (nav_sem_->IsReady(hdr.nav_id)) {
                    has_indoor_cap = nav_sem_->FindIndoorCaptureAnchor(hdr, goal_id, gpos, rt, indoor_cap_nodes, indoor_ref_y);
                }
                if (!has_indoor_cap && has_alt_hdr) {
                    has_indoor_cap = nav_sem_->FindIndoorCaptureAnchor(alt_hdr, goal_id, gpos, rt, indoor_cap_nodes, indoor_ref_y);
                }
            }

            // Wave 2C (专题 C): 探测旗点周边是否存在地面/扶梯可达的二楼回廊
            bool has_reachable_upper = false;
            if (nav_sem_ != nullptr) {
                if (nav_sem_->IsReady(hdr.nav_id)) {
                    has_reachable_upper = nav_sem_->HasReachableUpperNearGoal(hdr, goal_id, gpos);
                }
                if (!has_reachable_upper && has_alt_hdr) {
                    has_reachable_upper = nav_sem_->HasReachableUpperNearGoal(alt_hdr, goal_id, gpos);
                }
            }

            uint32_t map_upper_asg = 0U;
            uint32_t map_upper_arr = 0U;
            for (int32_t ug = 0; ug < MAX_GOALS; ++ug) {
                map_upper_asg += atk_upper_assigns_[ug];
                map_upper_arr += atk_upper_arrivals_[ug];
            }
            const bool goal_upper_hard_blocked =
                (goal_id >= 0 && goal_id < MAX_GOALS) &&
                (atk_upper_tripped_[goal_id] ||
                 (atk_upper_assigns_[goal_id] >= 6U && atk_upper_arrivals_[goal_id] == 0U) ||
                 (atk_upper_assigns_[goal_id] >= 12U && atk_upper_arrivals_[goal_id] * 10U < atk_upper_assigns_[goal_id]));
            const bool map_upper_hard_blocked =
                (map_upper_asg >= 6U && map_upper_arr == 0U) ||
                (map_upper_asg >= 12U && map_upper_arr * 10U < map_upper_asg);
            const bool upper_hard_blocked = amiens_cd_mode ? true : (goal_upper_hard_blocked || map_upper_hard_blocked);
            const bool prefer_wall = ops_def_depth_bot ? true : (intent != TacticalIntent::CAP_CORE);
            const bool prefer_upper = (!upper_hard_blocked) && (fallback_level == 0U) &&
                (ops_def_depth_bot
                    ? (ops_tier == 2U)
                    : (intent == TacticalIntent::LONG_VANTAGE ||
                       intent == TacticalIntent::MID_OVERWATCH ||
                       (has_reachable_upper && intent == TacticalIntent::SECOND_LINE_FOLLOW) ||
                       (has_reachable_upper && intent == TacticalIntent::FLANK_ENTRY && self.bot_class == 0)));

            // Wave 2C (专题 D): 决定是否采用双层地堡室内锚点
            const int32_t indoor_hash = (bot_idx * 7 + goal_id * 3) & 0x7FFFFFFF;
            bool want_indoor_anchor = false;
            if (has_indoor_cap) {
                if (ops_def_depth_bot) {
                    if (ops_tier == 0U) {
                        want_indoor_anchor = true; // 守方 Tier 1: 100% 进地下室
                    } else if (ops_tier == 1U) {
                        want_indoor_anchor = ((indoor_hash % 10) < 7); // 守方 Tier 2: 70% 进地下室
                    }
                } else if (ops_urgent_collapse_bot_[bot_idx]) {
                    want_indoor_anchor = true; // 危急回防坍缩: 100% 进地下室
                } else if (!operations_mode_ && goals_[goal_id].owner == self.team &&
                           (intent == TacticalIntent::CAP_CORE || intent == TacticalIntent::MID_OVERWATCH)) {
                    want_indoor_anchor = ((indoor_hash % 4) != 3); // 征服驻防: 75% 进地下室
                } else if (intent == TacticalIntent::CAP_CORE) {
                    want_indoor_anchor = ((indoor_hash % 20) < 11); // 攻方 CAP_CORE: 55% 地堡室内 + 45% 顶棚/外层
                }
            }

            const Vec3 sem_gpos = want_indoor_anchor ? Vec3{gpos.x, indoor_ref_y, gpos.z} : gpos;
            const Vec3 sem_cand = want_indoor_anchor ? Vec3{cand.x, indoor_ref_y, cand.z} : cand;
            auto is_t2_y_ok = [&](float y) noexcept -> bool {
                if (std::fabs(y - gpos.y) <= 4.5f) {
                    return true;
                }
                return has_indoor_cap && (std::fabs(y - indoor_ref_y) <= 3.0f);
            };

            bool found_sem = false;
            bool sem_upper = false;
            Vec3 sem_pos{};
            if (nav_sem_ != nullptr && fallback_level == 0U) {
                if (ops_def_depth_bot) {
                    if (ops_tier == 2U) {
                        // Tier 3: want_upper=true 上二楼高台/制高点（受统一硬熔断约束），熔断或无二楼自动回落 [20m, 30m] 二线胸墙
                        if (!upper_hard_blocked) {
                            if (nav_sem_->IsReady(hdr.nav_id)) {
                                found_sem = nav_sem_->FindBestSemanticTps(hdr, gpos, cand, true, sem_pos, sem_upper, 45.0f, 30.0f);
                            }
                            if (!found_sem && has_alt_hdr) {
                                found_sem = nav_sem_->FindBestSemanticTps(alt_hdr, gpos, cand, true, sem_pos, sem_upper, 45.0f, 30.0f);
                            }
                        }
                        if (!found_sem && nav_sem_->IsReady(hdr.nav_id)) {
                            const float cur_d = Dist2D(cand, gpos);
                            Vec3 fb_hint = cand;
                            if (cur_d > 1.0f) {
                                const float clamped_r = ClampF(cur_d, 20.0f, 30.0f);
                                fb_hint.x = gpos.x + (cand.x - gpos.x) * (clamped_r / cur_d);
                                fb_hint.z = gpos.z + (cand.z - gpos.z) * (clamped_r / cur_d);
                            }
                            found_sem = nav_sem_->FindBestSemanticTps(hdr, gpos, fb_hint, false, sem_pos, sem_upper, 48.0f, 30.0f);
                        }
                    } else if (ops_tier == 1U) {
                        // Wave 2C (专题 C+D): 守方 Tier 2 支援/医疗 50% 可上二楼回廊（受统一硬熔断约束）；地堡旗 70% 下地下室；其余地面高差放宽至 4.5m / indoor±3.0m
                        const bool ops_def_t2_upper =
                            (!upper_hard_blocked) && (!want_indoor_anchor) && has_reachable_upper &&
                            (self.bot_class == 1 || self.bot_class == 2) && (((bot_idx / 8) & 1) == 0);
                        if (ops_def_t2_upper) {
                            if (nav_sem_->IsReady(hdr.nav_id)) {
                                found_sem = nav_sem_->FindBestSemanticTps(hdr, gpos, cand, true, sem_pos, sem_upper, 45.0f, 20.0f);
                            }
                            if (!found_sem && has_alt_hdr) {
                                found_sem = nav_sem_->FindBestSemanticTps(alt_hdr, gpos, cand, true, sem_pos, sem_upper, 45.0f, 20.0f);
                            }
                        }
                        if (!found_sem && nav_sem_->IsReady(hdr.nav_id)) {
                            if (nav_sem_->FindBestSemanticTps(hdr, sem_gpos, sem_cand, false, sem_pos, sem_upper, 48.0f, 20.0f, want_indoor_anchor) &&
                                is_t2_y_ok(sem_pos.y)) {
                                found_sem = true;
                            }
                        }
                        if (!found_sem && want_indoor_anchor && has_alt_hdr) {
                            if (nav_sem_->FindBestSemanticTps(alt_hdr, sem_gpos, sem_cand, false, sem_pos, sem_upper, 48.0f, 20.0f, true) &&
                                is_t2_y_ok(sem_pos.y)) {
                                found_sem = true;
                            }
                        }
                    } else {
                        // Tier 1: 点内掩体/墙边选点（地堡旗 100% 优先 kSemRoofedIndoor 地下室层）
                        if (nav_sem_->IsReady(hdr.nav_id)) {
                            if (nav_sem_->FindBestSemanticTps(hdr, sem_gpos, sem_cand, false, sem_pos, sem_upper, 48.0f, 14.0f, want_indoor_anchor) &&
                                (want_indoor_anchor || compact_map_ || Dist2D(sem_pos, gpos) >= 4.5f) &&
                                (rt == nullptr || !want_indoor_anchor || rt->IsPointInGoalCaptureZone(goal_id, sem_pos))) {
                                found_sem = true;
                            }
                        }
                        if (!found_sem && want_indoor_anchor && has_alt_hdr) {
                            if (nav_sem_->FindBestSemanticTps(alt_hdr, sem_gpos, sem_cand, false, sem_pos, sem_upper, 48.0f, 14.0f, true) &&
                                (rt == nullptr || rt->IsPointInGoalCaptureZone(goal_id, sem_pos))) {
                                found_sem = true;
                            }
                        }
                    }
                } else {
                    const float back_dx = cand.x - gpos.x;
                    const float back_dz = cand.z - gpos.z;
                    const float back_d = std::sqrt(back_dx * back_dx + back_dz * back_dz);
                    const float bx = (back_d > 1e-4f) ? (back_dx / back_d) : -dir_x;
                    const float bz = (back_d > 1e-4f) ? (back_dz / back_d) : -dir_z;
                    // Wave 2C (专题 C): 解除 hdr.cell_size >= 1.0f 锁，统一将二楼半径扩至 45.0m，hint 锚定 [24m, 38m]
                    const bool want_high_catwalk = prefer_upper && (((bot_idx / 8) & 1) == 0);
                    const float up_max_r = want_high_catwalk ? 46.5f : 45.0f;
                    const float hint_r = want_high_catwalk ? std::max(radius, 38.0f) : ClampF(radius, 24.0f, 38.0f);
                    const Vec3 upper_hint = prefer_upper
                        ? Vec3{gpos.x + bx * hint_r, gpos.y, gpos.z + bz * hint_r}
                        : cand;

                    if (want_indoor_anchor) {
                        if (nav_sem_->IsReady(hdr.nav_id) &&
                            nav_sem_->FindBestSemanticTps(hdr, sem_gpos, sem_cand, false, sem_pos, sem_upper, 48.0f, 18.0f, true) &&
                            (rt == nullptr || !is_cap_core_intent || rt->IsPointInGoalCaptureZone(goal_id, sem_pos))) {
                            found_sem = true;
                        }
                        if (!found_sem && has_alt_hdr &&
                            nav_sem_->FindBestSemanticTps(alt_hdr, sem_gpos, sem_cand, false, sem_pos, sem_upper, 48.0f, 18.0f, true) &&
                            (rt == nullptr || !is_cap_core_intent || rt->IsPointInGoalCaptureZone(goal_id, sem_pos))) {
                            found_sem = true;
                        }
                    }
                    if (!found_sem && prefer_upper && nav_sem_->IsReady(hdr.nav_id)) {
                        found_sem = nav_sem_->FindBestSemanticTps(hdr, gpos, upper_hint, true, sem_pos, sem_upper, up_max_r);
                    }
                    if (!found_sem && prefer_upper && has_alt_hdr) {
                        found_sem = nav_sem_->FindBestSemanticTps(alt_hdr, gpos, upper_hint, true, sem_pos, sem_upper, 45.0f);
                    }
                    if (!found_sem && (prefer_wall || want_indoor_anchor) && nav_sem_->IsReady(hdr.nav_id)) {
                        found_sem = nav_sem_->FindBestSemanticTps(hdr, sem_gpos, sem_cand, false, sem_pos, sem_upper, 48.0f, 20.0f, want_indoor_anchor);
                    }
                }
            }
            if (found_sem) {
                if (upper_hard_blocked && sem_upper) {
                    sem_upper = false;
                }
                cand = sem_pos;
                if (out_is_upper != nullptr) {
                    *out_is_upper = sem_upper;
                }
                if (sem_upper) {
                    out_high_vantage = true;
                }
            } else if (ops_def_depth_bot && ops_tier == 1U) {
                // Tier 2 无墙边语义格时沿 +u_atk [-80°, +80°], 8..20m 采样 .nav 可走地面点
                const Vec3 u_atk_t2 = ComputeOpsAttackDir(goal_id);
                const float base_deg = ClampF((frac - 0.5f) * 160.0f, -80.0f, 80.0f);
                const float deg_offs[7] = {0.0f, 24.0f, -24.0f, 48.0f, -48.0f, 72.0f, -72.0f};
                const float rad_cands[3] = {8.0f + frac * 12.0f, 14.0f, 10.0f};
                bool found_t2_ground = false;
                for (int32_t ri = 0; ri < 3 && !found_t2_ground; ++ri) {
                    const float rr = rad_cands[ri] * map_scale;
                    for (int32_t ai = 0; ai < 7; ++ai) {
                        const float deg = ClampF(base_deg + deg_offs[ai], -80.0f, 80.0f);
                        const float rad = deg * (3.14159265f / 180.0f);
                        const float cs  = std::cos(rad);
                        const float sn  = std::sin(rad);
                        const float fx  = u_atk_t2.x * cs - u_atk_t2.z * sn;
                        const float fz  = u_atk_t2.x * sn + u_atk_t2.z * cs;
                        const Vec3 probe{gpos.x + fx * rr, want_indoor_anchor ? indoor_ref_y : gpos.y, gpos.z + fz * rr};
                        if (rt != nullptr && defender_team_ > 0 && !rt->IsPointInTeamActiveZone(defender_team_, probe)) {
                            continue;
                        }
                        Vec3 safe_pt{};
                        bool ok_pt = false;
                        if (nav != nullptr) {
                            ok_pt = ValidateTpsOnNav(*nav, nav_sem_, probe, gpos, safe_pt);
                        } else {
                            ok_pt = TerrainMap::ProjectToWalkableTps(hdr, probe, false, false, safe_pt);
                        }
                        if (ok_pt && is_t2_y_ok(safe_pt.y) && Dist2D(safe_pt, gpos) >= 8.0f &&
                            (rt == nullptr || defender_team_ <= 0 || rt->IsPointInTeamActiveZone(defender_team_, safe_pt))) {
                            cand = safe_pt;
                            found_t2_ground = true;
                            break;
                        }
                    }
                }
                if (!found_t2_ground) {
                    Vec3 snapped{};
                    if (TerrainMap::ProjectToWalkableTps(hdr, sem_cand, false, false, snapped) &&
                        is_t2_y_ok(snapped.y)) {
                        cand = snapped;
                    }
                }
            } else {
                Vec3 snapped{};
                if (TerrainMap::ProjectToWalkableTps(hdr, sem_cand, prefer_wall, prefer_upper, snapped)) {
                    if (!ops_def_depth_bot || ops_tier != 1U || is_t2_y_ok(snapped.y)) {
                        cand = snapped;
                    }
                } else if (is_cap_core_intent || (ops_def_depth_bot && ops_tier == 0U)) {
                    if (SnapGoalToWalkableInCaptureZone(hdr, nav_sem_, goal_id, gpos, want_indoor_anchor ? indoor_ref_y : gpos.y, rt, snapped)) {
                        cand = snapped;
                    }
                }
            }
        }
    }

    // S4-3: 守方 Tier 2/3 战区边界校验（越界二分回缩入界）
    if (ops_def_depth_bot && rt != nullptr && defender_team_ > 0 &&
        !rt->IsPointInTeamActiveZone(defender_team_, cand)) {
        Vec3 lo = gpos;
        Vec3 hi = cand;
        for (int32_t iter = 0; iter < 5; ++iter) {
            const Vec3 mid{0.5f * (lo.x + hi.x), 0.5f * (lo.y + hi.y), 0.5f * (lo.z + hi.z)};
            if (rt->IsPointInTeamActiveZone(defender_team_, mid)) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        cand = lo;
    }

    // 手术 3 + Wave 2C (专题 D): 所有 CAP_CORE 最终输出落点强制经 IsPointInGoalCaptureZone 硬校验，且严禁回落到不可走旗杆底座
    if (is_cap_core_intent && rt != nullptr && !rt->IsPointInGoalCaptureZone(goal_id, cand)) {
        Vec3 lo = gpos;
        Vec3 hi = cand;
        for (int32_t iter = 0; iter < 6; ++iter) {
            const Vec3 mid{0.5f * (lo.x + hi.x), 0.5f * (lo.y + hi.y), 0.5f * (lo.z + hi.z)};
            if (rt->IsPointInGoalCaptureZone(goal_id, mid)) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        Vec3 safe_cap = lo;
        if (has_hdr_final) {
            Vec3 snapped{};
            if (TerrainMap::ProjectToWalkableTps(final_hdr, safe_cap, false, false, snapped) &&
                rt->IsPointInGoalCaptureZone(goal_id, snapped)) {
                safe_cap = snapped;
            } else if (SnapGoalToWalkableInCaptureZone(final_hdr, nav_sem_, goal_id, gpos, safe_cap.y, rt, snapped)) {
                safe_cap = snapped;
            }
        }
        if (!rt->IsPointInGoalCaptureZone(goal_id, safe_cap)) {
            safe_cap = gpos;
        }
        cand = safe_cap;
    } else if (is_cap_core_intent && has_hdr_final) {
        const NavCellSample chk = TerrainMap::SampleAt(final_hdr, cand.x, cand.y, cand.z);
        if (!chk.valid || !chk.walkable || Popcount8Local(chk.conn_mask) < 3) {
            Vec3 snapped{};
            if (SnapGoalToWalkableInCaptureZone(final_hdr, nav_sem_, goal_id, gpos, cand.y, rt, snapped)) {
                cand = snapped;
            }
        }
    }

    return cand;
}

void L1Director::UpdateTacticalPositionForBot(int32_t bot_idx,
                                              int32_t goal_id,
                                              uint64_t now_tick,
                                              const BotNav* nav,
                                              bool goal_needs_cap_fill,
                                              BrainSharedState& shared,
                                              const IBf1Runtime* rt) noexcept {
    BotTacticalState& ts = tactical_[bot_idx];
    const BotSnapshot& b = bots_[bot_idx];

    // 1. 判定当前期望意图（直读真实兵种 0=突击, 1=医疗, 2=支援, 3=侦察）
    const int32_t tslot = TeamToSlot(b.team);
    const bool ops_urgent = operations_mode_ && (tslot >= 0) && urgent_cap_goal_[tslot][goal_id];
    const bool ops_def_depth_bot =
        operations_mode_ && ops_def_depth_on_ && (b.team == defender_team_) && !ops_retreat_active_;
    const bool backcap_push = bot_is_backcap_[bot_idx] && (b.bot_class != 3);
    TacticalIntent want_intent = TacticalIntent::CAP_CORE;
    const int32_t role_seq = bot_idx / 8; // 双队同兵种对称序号 (避免 bot_idx%8 把红蓝队切成不同意图！)
    const bool amiens_cd_mode = (nav_sem_ != nullptr) && nav_sem_->IsAmiensCdActive();
    bool upper_hard_tripped = false;
    bool amiens_ground_urgent = false;

    if (amiens_cd_mode) {
        // S4.5-Amiens + Wave 1.4: 仅当 fail_drops>=8 && stage2_triggers>=16 && arrived_2f_cnt==0 且满 1800t(60s) 才熔断，绝不因途中阵亡锁死 C/D
        bool amiens_goal_tripped = false;
        if (goal_id >= 0 && goal_id < MAX_GOALS) {
            AmiensGoalUpperBreaker& cb = s_amiens_goal_cb[goal_id];
            if (cb.blocked_until > 0ULL) {
                if (now_tick < cb.blocked_until) {
                    amiens_goal_tripped = true;
                } else {
                    cb = AmiensGoalUpperBreaker{};
                }
            } else if (g_v04_amiens_diag.fail_drops >= 8U &&
                       g_v04_amiens_diag.stage2_triggers >= 16U &&
                       g_v04_amiens_diag.arrived_2f_cnt == 0U &&
                       cb.assigns >= 8U && cb.arrivals == 0U &&
                       cb.first_assign_tick != 0ULL &&
                       now_tick >= cb.first_assign_tick &&
                       (now_tick - cb.first_assign_tick) >= 1800ULL) {
                cb.blocked_until    = now_tick + 1800ULL;
                amiens_goal_tripped = true;
                ++g_v04_amiens_diag.breaker_trips;
            }
        }
        upper_hard_tripped = amiens_goal_tripped;

        const bool goal_has_cd_upper =
            (goal_id >= 0 && goal_id < MAX_GOALS) &&
            nav_sem_->GoalHasAmiensCdUpper(goal_id, goals_[goal_id].pos);
        const AmiensBotUpperRoute& am_route = s_amiens_route[bot_idx];
        const bool am_climbing_or_up =
            tactical_[bot_idx].has_tps && tactical_[bot_idx].tps_goal_id == goal_id &&
            tactical_[bot_idx].tps_is_upper && b.valid &&
            (am_route.stage2_replanned ||
             (am_route.has_portal && Dist2D(b.pos, am_route.entry_1f) <= 20.0f) ||
             (goal_id >= 0 && goal_id < MAX_GOALS && b.pos.y > goals_[goal_id].pos.y + 1.8f));
        const bool amiens_near_goal =
            b.valid && (goal_id >= 0 && goal_id < MAX_GOALS) &&
            (Dist2D(b.pos, goals_[goal_id].pos) <= 60.0f);
        amiens_ground_urgent =
            (goal_needs_cap_fill && !am_climbing_or_up) || backcap_push || ops_urgent ||
            ops_urgent_collapse_bot_[bot_idx] ||
            (operations_mode_ && shared.ops_escalation_tier >= 2U);
        const bool amiens_in_cd = (s_amiens_route[bot_idx].cooldown_until_tick > now_tick);
        int32_t team_goal_upper_cnt = 0;
        for (int32_t j = 0; j < cached_bot_count_; ++j) {
            if (j == bot_idx) continue;
            if (!bots_[j].valid || !bots_[j].alive || bots_[j].team != b.team) continue;
            if (tactical_[j].has_tps && tactical_[j].tps_goal_id == goal_id && tactical_[j].tps_is_upper) {
                ++team_goal_upper_cnt;
            }
        }
        // 五大硬护栏（非 C/D 旗 / 距旗 >60m 防远距空占二楼槽 / 地面缺主力或行动告警或 tier>=2 / 下楼冷却中 / 单队单旗同时二楼 >=8 人）
        const bool allow_amiens_upper =
            goal_has_cd_upper && (amiens_near_goal || am_climbing_or_up) &&
            !amiens_goal_tripped && !amiens_ground_urgent && !amiens_in_cd &&
            (team_goal_upper_cnt < 8);

        if (ops_def_depth_bot) {
            const uint8_t tier = ComputeOpsDefTier(bot_idx, b.bot_class, goal_id);
            ops_def_tier_[bot_idx] = tier;
            if (amiens_ground_urgent || (ops_urgent && tier == 0U)) {
                want_intent = TacticalIntent::CAP_CORE;
            } else if (tier == 0U) {
                want_intent = TacticalIntent::FLANK_ENTRY;
            } else if (tier == 1U) {
                want_intent = TacticalIntent::MID_OVERWATCH;
            } else {
                want_intent = TacticalIntent::LONG_VANTAGE;
            }
        } else if (!allow_amiens_upper) {
            want_intent = (!goal_has_cd_upper && !amiens_ground_urgent && b.bot_class == 3)
                              ? TacticalIntent::LONG_VANTAGE
                              : TacticalIntent::CAP_CORE;
        } else {
            // 亚眠 C/D 高权重四兵种配比：支援 75% 窗口、侦察 100% 窗口、突击 35% 跨桥走廊(hold_dur=0)、医疗 33% 随行
            switch (b.bot_class) {
                case 0: {
                    const bool enough_1f_assault =
                        (tslot < 0) || (team_goal_assault_cap_cnt_[tslot][goal_id] >= 2);
                    want_intent = (enough_1f_assault && ((role_seq % 3) == 1))
                                      ? TacticalIntent::FLANK_ENTRY
                                      : TacticalIntent::CAP_CORE;
                    break;
                }
                case 1:
                    want_intent = ((role_seq % 3) == 2)
                                      ? TacticalIntent::SECOND_LINE_FOLLOW
                                      : TacticalIntent::CAP_CORE;
                    break;
                case 2:
                    want_intent = ((role_seq & 3) != 0)
                                      ? TacticalIntent::MID_OVERWATCH
                                      : TacticalIntent::CAP_CORE;
                    break;
                case 3:
                    want_intent = TacticalIntent::LONG_VANTAGE;
                    break;
                default:
                    want_intent = TacticalIntent::CAP_CORE;
                    break;
            }
        }
    } else {
        // Stage 4 Clean-B1: 统一全分支（征服/行动、攻方/守方 Tier 2/3）二楼 TPS 硬熔断器（无 1800t 半开重置泄漏）
        // - map_upper_zero_cap (>=6 && arr==0): 仅在 ComputeTpsPosition 封顶新分配（不提前洗掉正在爬楼的 Bot）
        // - upper_hard_tripped (>=900t 仍 0 抵达，或 >=12 且抵达率 <10%): 永久熔断并强制全分支降级出二楼
        uint32_t map_upper_asg = 0U;
        uint32_t map_upper_arr = 0U;
        uint64_t map_upper_first_tick = 0ULL;
        for (int32_t ug = 0; ug < MAX_GOALS; ++ug) {
            map_upper_asg += atk_upper_assigns_[ug];
            map_upper_arr += atk_upper_arrivals_[ug];
            if (atk_upper_first_assign_tick_[ug] != 0ULL &&
                (map_upper_first_tick == 0ULL || atk_upper_first_assign_tick_[ug] < map_upper_first_tick)) {
                map_upper_first_tick = atk_upper_first_assign_tick_[ug];
            }
        }
        const bool map_upper_zero_cap = (map_upper_asg >= 6U && map_upper_arr == 0U);
        const bool map_upper_low_rate = (map_upper_asg >= 12U && map_upper_arr * 10U < map_upper_asg);
        const bool map_upper_zero_timeout =
            map_upper_zero_cap &&
            map_upper_first_tick != 0ULL &&
            now_tick >= map_upper_first_tick &&
            (now_tick - map_upper_first_tick) >= 900ULL;
        if (goal_id >= 0 && goal_id < MAX_GOALS) {
            const bool goal_low_rate =
                (atk_upper_assigns_[goal_id] >= 12U &&
                 atk_upper_arrivals_[goal_id] * 10U < atk_upper_assigns_[goal_id]);
            const bool goal_zero_timeout =
                (atk_upper_assigns_[goal_id] >= 6U &&
                 atk_upper_arrivals_[goal_id] == 0U &&
                 atk_upper_first_assign_tick_[goal_id] != 0ULL &&
                 now_tick >= atk_upper_first_assign_tick_[goal_id] &&
                 (now_tick - atk_upper_first_assign_tick_[goal_id]) >= 900ULL);
            if (goal_low_rate || map_upper_low_rate || goal_zero_timeout || map_upper_zero_timeout) {
                atk_upper_tripped_[goal_id] = true;
            }
        }
        upper_hard_tripped =
            map_upper_low_rate || map_upper_zero_timeout ||
            (goal_id >= 0 && goal_id < MAX_GOALS && atk_upper_tripped_[goal_id]);
        const bool upper_tripped_now = upper_hard_tripped;

        if (ops_def_depth_bot) {
            const uint8_t tier = ComputeOpsDefTier(bot_idx, b.bot_class, goal_id);
            ops_def_tier_[bot_idx] = tier;
            if (ops_urgent_collapse_bot_[bot_idx] || (ops_urgent && tier == 0U)) {
                want_intent = TacticalIntent::CAP_CORE;
            } else if (tier == 0U) {
                want_intent = TacticalIntent::FLANK_ENTRY;
            } else if (tier == 1U) {
                want_intent = TacticalIntent::MID_OVERWATCH;
            } else {
                want_intent = TacticalIntent::LONG_VANTAGE;
            }
        } else {
            // 探测该旗点周边是否存在可达二楼回廊，供双模式配额升级
            bool has_reachable_upper = false;
            if (nav_sem_ != nullptr && goal_id >= 0 && goal_id < MAX_GOALS) {
                NavMeshHeader uhdr{};
                const void* raw_nav_ptr = (nav != nullptr) ? nav->navmesh_ptr : nullptr;
                if (nav_sem_->ResolveHeaderForPoint(raw_nav_ptr, goals_[goal_id].pos.x, goals_[goal_id].pos.z, uhdr) &&
                    nav_sem_->IsReady(uhdr.nav_id)) {
                    has_reachable_upper = nav_sem_->HasReachableUpperNearGoal(uhdr, goal_id, goals_[goal_id].pos);
                }
                if (!has_reachable_upper) {
                    NavMeshHeader alt_uhdr{};
                    if (nav_sem_->ResolveHeaderForPoint(nullptr, goals_[goal_id].pos.x, goals_[goal_id].pos.z, alt_uhdr) &&
                        alt_uhdr.nav_id != uhdr.nav_id && nav_sem_->IsReady(alt_uhdr.nav_id)) {
                        has_reachable_upper = nav_sem_->HasReachableUpperNearGoal(alt_uhdr, goal_id, goals_[goal_id].pos);
                    }
                }
            }
            const bool allow_upper_quota = has_reachable_upper && !upper_tripped_now;

            const bool ops_atk_bot = operations_mode_ && (b.team == attacker_team_);
            const int32_t atk_tslot = TeamToSlot(b.team);
            const bool ops_empty_cap_collapse =
                ops_atk_bot && ops_director_on_ &&
                (goals_[goal_id].owner != b.team) &&
                (atk_tslot >= 0) && (goal_in_cap_count_[atk_tslot][goal_id] < 2);
            const bool high_rank_elite = (bot_ranks_[bot_idx] >= 100U);
            switch (b.bot_class) {
                case 0: // 突击: 高阶精锐 50% CAP_CORE 正面突围 + 50% FLANK_ENTRY 绕敌侧翼/后方袭击；常规保持 80%/90% 进圈
                    if (ops_empty_cap_collapse || ops_urgent || backcap_push) {
                        want_intent = TacticalIntent::CAP_CORE;
                    } else if (high_rank_elite) {
                        want_intent = ((role_seq & 1) == 0)
                                          ? TacticalIntent::CAP_CORE
                                          : TacticalIntent::FLANK_ENTRY;
                    } else {
                        want_intent = ((ops_atk_bot && !allow_upper_quota) ? ((role_seq % 10) != 9) : ((role_seq % 5) != 4))
                                          ? TacticalIntent::CAP_CORE
                                          : TacticalIntent::FLANK_ENTRY;
                    }
                    break;
                case 1: // 医疗: 高阶精锐约 1/3 随行 FLANK_ENTRY 切侧翼/敌后，其余保留 CAP_CORE 正面救人与突围
                    if (ops_empty_cap_collapse || goal_needs_cap_fill || backcap_push || ops_urgent) {
                        want_intent = TacticalIntent::CAP_CORE;
                    } else if (high_rank_elite) {
                        want_intent = ((role_seq % 3) == 2)
                                          ? TacticalIntent::FLANK_ENTRY
                                          : TacticalIntent::CAP_CORE;
                    } else if ((ops_atk_bot && !allow_upper_quota) ? ((role_seq % 20) < 17) : ((role_seq & 3) != 3)) {
                        want_intent = TacticalIntent::CAP_CORE;
                    } else {
                        want_intent = TacticalIntent::SECOND_LINE_FOLLOW;
                    }
                    break;
                case 2: // 支援: 行动攻方 60% 进圈 + 40% 架枪压制；征服 50% (急抢 67%) 进圈 + 其余架枪压制
                    if (ops_empty_cap_collapse || goal_needs_cap_fill || backcap_push ||
                        (ops_atk_bot && ((role_seq % 5) < 3)) ||
                        (!ops_atk_bot && ops_urgent && (role_seq % 3) != 2) ||
                        (!ops_atk_bot && !ops_urgent && (role_seq & 1) == 0)) {
                        want_intent = TacticalIntent::CAP_CORE;
                    } else {
                        want_intent = TacticalIntent::MID_OVERWATCH;
                    }
                    break;
                case 3: // 侦察: 二楼回廊/高点架狙；但当行动攻方未夺旗点内 0 己方踩点且侦察已在 45m 内时，临时进圈踩点破局
                    if (ops_empty_cap_collapse && goal_in_cap_count_[atk_tslot][goal_id] == 0 &&
                        Dist2D(b.pos, goals_[goal_id].pos) <= 45.0f) {
                        want_intent = TacticalIntent::CAP_CORE;
                    } else {
                        want_intent = TacticalIntent::LONG_VANTAGE;
                    }
                    break;
                default:
                    want_intent = TacticalIntent::CAP_CORE;
                    break;
            }
            if (upper_tripped_now &&
                (want_intent == TacticalIntent::MID_OVERWATCH || want_intent == TacticalIntent::LONG_VANTAGE)) {
                want_intent = TacticalIntent::CAP_CORE;
            }
        }
    }

    const bool goal_changed = (!ts.has_tps) || (ts.tps_goal_id != goal_id);

    // 2. Stage 3 修复 #3: 废除刚分配 3.0s 未到位就误把二楼 TPS 洗回一楼的短超时！
    //    仅在原生 A* 真实失败 (nav->fail_count >= 1) 或连续 >=12.0s (360 ticks) 脱战无路径空闲时才降级。
    if (goal_changed || nav == nullptr || nav->goal != goal_id ||
        nav->search_started != 0U || nav->point_count > 0 || b.visible != 0U ||
        Dist2D(b.pos, ts.tps_pos) <= 5.0f) {
        ts.no_path_ticks = 0U;
    } else if (ts.no_path_ticks < 60000U) {
        ++ts.no_path_ticks;
    }

    bool need_fallback = false;
    if (!goal_changed && nav != nullptr && ts.fallback_level < 3U &&
        (nav->fail_count >= 1U || ts.no_path_ticks >= 360U) &&
        Dist2D(b.pos, ts.tps_pos) > 5.0f) {
        if (ts.intent == TacticalIntent::CAP_CORE) {
            ts.fallback_level = (ts.fallback_level < 2U) ? 2U : 3U; // 首次失败先走 level 2 圈内最近可走格，再降级 level 3
        } else {
            ++ts.fallback_level;
        }
        ts.no_path_ticks = 0U;
        need_fallback = true;
        if (amiens_cd_mode && ts.tps_is_upper) {
            ++g_v04_amiens_diag.fail_drops;
        }
    } else if (operations_mode_ && ops_director_on_ && !goal_changed && nav != nullptr &&
               b.team == attacker_team_ && goals_[goal_id].owner != b.team &&
               ts.intent == TacticalIntent::CAP_CORE && !ts.tps_is_upper && ts.fallback_level < 3U &&
               !bot_in_assigned_cap_[bot_idx] && Dist2D(b.pos, ts.tps_pos) <= 3.5f &&
               ((nav->point_count == 0 && nav->search_started == 0U) ||
                (nav->point_count > 0 && nav->cur_wp_idx >= nav->point_count))) {
        // 已走到 CAP_CORE 锚点 <=3.5m 且路径耗尽，但实际仍处于引擎真实占领多边形外（如隔墙邻楼）：立即升级回退吸附至真占领圈内
        ts.fallback_level = (ts.fallback_level < 2U) ? 2U : 3U;
        ts.no_path_ticks  = 0U;
        need_fallback     = true;
    }

    // 3. 仅在换目标、回退、或承诺期满且意图变化时重算 TPS 坐标（防抖）
    if (goal_changed) {
        ts.fallback_level      = 0U;
        ts.no_path_ticks       = 0U;
        ts.core_escape_retries = 0U;
        ts.last_core_escape_tick = 0ULL;
    }
    // M2 + Patch B: 追踪抵达架枪点时刻（真正进入 TPS 4.0m 内才开始倒计时；亚眠二楼到窗后重锚 16s/22s 驻守窗）
    if (!goal_changed && ts.has_tps) {
        if (ts.arrived_tick == 0ULL && Dist2D(b.pos, ts.tps_pos) <= 4.0f &&
            (!ts.tps_is_upper || std::fabs(b.pos.y - ts.tps_pos.y) <= 1.8f)) {
            ts.arrived_tick = now_tick;
            if (amiens_cd_mode && ts.tps_is_upper &&
                (ts.intent == TacticalIntent::MID_OVERWATCH || ts.intent == TacticalIntent::LONG_VANTAGE)) {
                const uint64_t am_hold = (ts.intent == TacticalIntent::LONG_VANTAGE) ? 660ULL : 480ULL; // 22s Recon / 16s Support
                ts.hold_until = now_tick + am_hold;
            }
        }
    }

    bool amiens_force_recompute = false;
    bool amiens_protected_on_route = false;
    if (amiens_cd_mode && !goal_changed && ts.has_tps && ts.tps_goal_id == goal_id &&
        (ts.tps_is_upper || (s_amiens_route[bot_idx].is_bridge_relay && s_amiens_route[bot_idx].bridge_stage == 1U))) {
        AmiensBotUpperRoute& route_cur = s_amiens_route[bot_idx];
        // Patch B: 门洞卡滞超时 (>=3.0s 停在 entry_1f <=4.5m 且高度未抬升) -> 降级 1F CAP_CORE + 15s 冷却
        if (ts.arrived_tick == 0ULL && route_cur.has_portal && b.valid && b.visible == 0U &&
            Dist2D(b.pos, route_cur.entry_1f) <= 4.5f && b.pos.y <= route_cur.entry_1f.y + 0.4f) {
            if (route_cur.entry_stall_ticks < 60000U) {
                ++route_cur.entry_stall_ticks;
            }
        } else {
            route_cur.entry_stall_ticks = 0U;
        }
        if (route_cur.entry_stall_ticks >= 90U) {
            route_cur.entry_stall_ticks   = 0U;
            route_cur.cooldown_until_tick = now_tick + 450ULL; // 15s
            route_cur.is_bridge_relay     = false;
            route_cur.bridge_stage        = 0U;
            route_cur.pending_drop_replan = true;
            want_intent                   = TacticalIntent::CAP_CORE;
            ts.fallback_level             = 0U;
            amiens_force_recompute        = true;
        }
    }
    if (amiens_cd_mode && !amiens_force_recompute && !goal_changed && ts.has_tps && ts.tps_goal_id == goal_id && ts.tps_is_upper) {
        const AmiensBotUpperRoute& route_cur = s_amiens_route[bot_idx];
        const bool am_mid_climb =
            b.valid && route_cur.has_portal && ts.arrived_tick == 0ULL &&
            (b.pos.y > route_cur.entry_1f.y + 0.4f);
        amiens_protected_on_route =
            b.valid &&
            (am_mid_climb ||
             route_cur.stage2_replanned ||
             (route_cur.has_portal && Dist2D(b.pos, route_cur.entry_1f) <= 25.0f) ||
             Dist2D(b.pos, ts.tps_pos) <= 25.0f ||
             (goal_id >= 0 && goal_id < MAX_GOALS && b.pos.y > goals_[goal_id].pos.y + 1.8f));
        const bool am_cb_kick = upper_hard_tripped && !amiens_protected_on_route;
        if ((amiens_ground_urgent && !am_mid_climb) || am_cb_kick) {
            // 急需踩点/行动告警/久攻不下 tier>=2（且非半途爬楼）：回退 1F 旗圈
            want_intent = TacticalIntent::CAP_CORE;
            ts.fallback_level = 0U;
            s_amiens_route[bot_idx].pending_drop_replan = true;
            amiens_force_recompute = true;
        } else if (ts.arrived_tick != 0ULL) {
            if (ts.intent == TacticalIntent::FLANK_ENTRY ||
                ts.intent == TacticalIntent::SECOND_LINE_FOLLOW) {
                // 突击/医疗二楼跨桥穿插：到位满 1.5s (45t) 且未贴脸开火 (visible==0)，置 12s 冷却立即下楼扑 1F 旗圈
                if (now_tick >= ts.arrived_tick + 45ULL && b.visible == 0U) {
                    s_amiens_route[bot_idx].cooldown_until_tick = now_tick + 360ULL;
                    s_amiens_route[bot_idx].pending_drop_replan = true;
                    want_intent = TacticalIntent::CAP_CORE;
                    ts.fallback_level = 0U;
                    amiens_force_recompute = true;
                }
            } else if (ts.intent == TacticalIntent::MID_OVERWATCH ||
                       ts.intent == TacticalIntent::LONG_VANTAGE) {
                // Patch B: 支援/侦察二楼窗口架枪放宽至 11.0s (330t) 零目击后换窗，删除 5s 强行驱离下楼
                const bool in_recent_combat =
                    (b.visible != 0U) ||
                    (ts.last_combat_tick != 0ULL && now_tick < ts.last_combat_tick + 330ULL);
                if (!in_recent_combat && now_tick >= ts.arrived_tick + 330ULL) {
                    s_amiens_route[bot_idx].force_rotate_window = true;
                    s_amiens_route[bot_idx].pending_drop_replan = true;
                    ts.fallback_level = 0U;
                    amiens_force_recompute = true;
                }
            }
        }
    } else if (amiens_cd_mode && !amiens_force_recompute && !goal_changed && ts.has_tps && ts.tps_goal_id == goal_id &&
               !ts.tps_is_upper && ts.fallback_level == 0U &&
               want_intent != TacticalIntent::CAP_CORE && want_intent != ts.intent) {
        // Wave 1.4: C/D 附近 (<=60m) 支援/侦察/突击立即切入二楼选点，不等 14s 承诺期满
        amiens_force_recompute = true;
    }

    if (!goal_changed && ts.has_tps && ts.tps_goal_id == goal_id && ts.tps_is_upper &&
        upper_hard_tripped && (!amiens_cd_mode || !amiens_protected_on_route)) {
        need_fallback = true;
    }

    const bool want_guard_screen =
        operations_mode_ && ops_director_on_ && (b.team == attacker_team_) &&
        ops_is_guard_bot_[bot_idx] && (goal_id >= 0 && goal_id < MAX_GOALS && goals_[goal_id].owner == b.team) &&
        !ops_urgent;
    const bool guard_mode_changed = (!goal_changed && ts.has_tps && ts.tps_guard_screen != want_guard_screen);
    const int32_t cur_tslot = TeamToSlot(b.team);
    const bool urgent_cap_collapse =
        !goal_changed && ts.has_tps &&
        operations_mode_ && ops_director_on_ && (b.team == attacker_team_) &&
        (goals_[goal_id].owner != b.team) &&
        (cur_tslot >= 0) && (goal_in_cap_count_[cur_tslot][goal_id] < 2) &&
        (want_intent == TacticalIntent::CAP_CORE) && (ts.intent != TacticalIntent::CAP_CORE) &&
        (!amiens_cd_mode || !amiens_protected_on_route);
    const bool expired = (now_tick >= ts.commit_until);
    if (goal_changed || need_fallback || amiens_force_recompute || guard_mode_changed || urgent_cap_collapse ||
        (expired && want_intent != ts.intent)) {
        ts.intent            = want_intent;
        ts.tps_goal_id       = goal_id;
        ts.tps_guard_screen  = want_guard_screen;
        bool is_high         = false;
        bool has_aim         = false;
        bool is_upper        = false;
        float aim_y          = 0.0f;
        ts.tps_pos           = ComputeTpsPosition(bot_idx, want_intent, goal_id, ts.fallback_level, nav, is_high, has_aim, aim_y, &is_upper, rt);
        ts.want_high_vantage = is_high || (want_intent == TacticalIntent::LONG_VANTAGE && ts.tps_pos.y > goals_[goal_id].pos.y + 1.8f);
        ts.tps_is_upper      = is_upper;
        ts.tps_upper_arrived = false;
        ts.upper_replan_sent = false;
        ts.tps_validated     = false;
        ts.tps_valid_ok      = false;
        ts.tps_valid_nav_ptr = nullptr;
        if (is_upper) {
            if (amiens_cd_mode) {
                if (goal_id >= 0 && goal_id < MAX_GOALS && b.valid &&
                    Dist2D(b.pos, goals_[goal_id].pos) <= 60.0f) {
                    ++shared.upper_tps_assigns;
                    if (s_amiens_goal_cb[goal_id].first_assign_tick == 0ULL) {
                        s_amiens_goal_cb[goal_id].first_assign_tick = now_tick;
                    }
                    ++s_amiens_goal_cb[goal_id].assigns;
                }
            } else {
                ++shared.upper_tps_assigns;
                // Stage 4 Clean-B1: 全分支（含行动守方 Tier 2/3、行动攻方、征服）统一计入熔断分母
                if (goal_id >= 0 && goal_id < MAX_GOALS && b.valid) {
                    if (atk_upper_first_assign_tick_[goal_id] == 0ULL) {
                        atk_upper_first_assign_tick_[goal_id] = now_tick;
                    }
                    ++atk_upper_assigns_[goal_id];
                }
            }
        }
        ts.has_aim_yaw       = has_aim;
        ts.aim_yaw           = aim_y;
        ts.has_tps           = true;
        ts.assigned_tick     = now_tick;
        ts.arrived_tick      = 0ULL;
        ts.no_path_ticks     = 0U;

        // 承诺期与合法停步驻守期 (30Hz ticks) —— S4-3 守方稳态放宽 (Tier 2 20s / Tier 3 30s)
        uint64_t commit_dur = 420ULL; // 14s
        uint64_t hold_dur   = 0ULL;
        const bool ops_def_steady = (ops_def_depth_bot && !ops_urgent && !ops_urgent_collapse_bot_[bot_idx]) || want_guard_screen;
        if (amiens_cd_mode && is_upper &&
            (want_intent == TacticalIntent::MID_OVERWATCH || want_intent == TacticalIntent::LONG_VANTAGE)) {
            // Patch B: 亚眠二楼窗位先给足跑楼时间窗，真正到窗后由 arrived_tick 重锚 16s(Support)/22s(Recon)
            commit_dur = 900ULL;
            hold_dur   = 900ULL;
        } else if (want_intent == TacticalIntent::MID_OVERWATCH) {
            commit_dur = ops_def_steady ? 600ULL : (operations_mode_ ? 300ULL : 450ULL);
            hold_dur   = ops_def_steady ? 600ULL : (operations_mode_ ? 180ULL : 240ULL); // 守方稳态 20s / 行动 6s / 征服 8s
        } else if (want_intent == TacticalIntent::LONG_VANTAGE) {
            commit_dur = ops_def_steady ? 900ULL : (operations_mode_ ? 420ULL : 540ULL);
            hold_dur   = ops_def_steady ? 900ULL : (operations_mode_ ? 300ULL : 360ULL); // 守方稳态 30s / 行动 10s / 征服 12s
        } else if (want_intent == TacticalIntent::SECOND_LINE_FOLLOW) {
            commit_dur = operations_mode_ ? 240ULL : 360ULL;
            hold_dur   = operations_mode_ ? 105ULL : 150ULL; // 行动 3.5s / 征服 5s
        }
        ts.commit_until = now_tick + commit_dur;
        ts.hold_until   = now_tick + hold_dur;
    }
}

bool L1Director::ShouldHoldTacticalOverwatch(int32_t bot_idx,
                                             const Vec3& bot_pos,
                                             const BotNav& nav,
                                             uint64_t now_tick,
                                             float& out_face_yaw) const noexcept {
    if (!IsNavWriteAllowed()) {
        return false; // v2.1.1 红队大减法 (BLOCKER-06): 行动/非征服模式 100% 禁止圈外架枪停步定身
    }
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return false;
    }
    if (ops_retreating_bot_[bot_idx]) {
        return false;
    }
    const BotTacticalState& ts = tactical_[bot_idx];
    if (!ts.has_tps || ts.tps_goal_id < 0 || ts.tps_goal_id >= cached_goal_count_) {
        return false;
    }
    if (ts.intent != TacticalIntent::MID_OVERWATCH &&
        ts.intent != TacticalIntent::LONG_VANTAGE &&
        ts.intent != TacticalIntent::SECOND_LINE_FOLLOW) {
        return false;
    }
    if (now_tick >= ts.hold_until) {
        return false;
    }
    // 禁止在“已满占的己方后方点”驻守发呆（行动守方、攻方护旗小队、及征服亚眠 C/D 相邻旗归敌时的桥头堡二楼除外）
    const GoalInfo& gi = goals_[ts.tps_goal_id];
    const BotSnapshot& self = bots_[bot_idx];
    const bool amiens_upper_hold =
        (nav_sem_ != nullptr) && nav_sem_->IsAmiensCdActive() && ts.tps_is_upper;
    bool amiens_cd_opp_enemy = false;
    if (amiens_upper_hold && !operations_mode_ && gi.valid && nav_sem_->GoalHasAmiensCdUpper(ts.tps_goal_id, gi.pos)) {
        for (int32_t og = 0; og < cached_goal_count_; ++og) {
            if (og == ts.tps_goal_id || !goals_[og].valid) continue;
            if (nav_sem_->GoalHasAmiensCdUpper(og, goals_[og].pos) && goals_[og].owner != self.team) {
                amiens_cd_opp_enemy = true;
                break;
            }
        }
    }
    if (!operations_mode_ && gi.valid && gi.owner == self.team && gi.progress >= 95.0f && !amiens_cd_opp_enemy) {
        return false;
    }
    if (operations_mode_ && ops_director_on_ && self.team == attacker_team_ &&
        gi.valid && gi.owner == self.team && gi.progress >= 95.0f && !ops_is_guard_bot_[bot_idx]) {
        return false;
    }
    const int32_t self_tslot = TeamToSlot(self.team);
    if (operations_mode_ && ops_director_on_ && self.team == attacker_team_ &&
        gi.valid && gi.owner != self.team &&
        self_tslot >= 0 && goal_in_cap_count_[self_tslot][ts.tps_goal_id] < 3) {
        return false; // v2.1.0: 未夺取旗点内己方不足 3 人时，禁止攻方在外圈架枪发呆，全员压进占领圈！
    }
    const bool ops_def_steady =
        operations_mode_ &&
        !ops_retreat_active_ &&
        (self_tslot < 0 || !urgent_cap_goal_[self_tslot][ts.tps_goal_id]) &&
        ((ops_def_depth_on_ && self.team == defender_team_) ||
         (ops_director_on_ && self.team == attacker_team_ && ops_is_guard_bot_[bot_idx]));
    const uint64_t no_sight_break = amiens_upper_hold ? 330ULL : (ops_def_steady ? 270ULL : 135ULL); // v2.1.0: 守方稳态从 18s 收轻至 9.0s 防铁桶化
    const uint64_t assign_break   = ops_def_steady ? 360ULL : 240ULL; // v2.1.0: 守方稳态从 22s 收轻至 12.0s
    const uint64_t quiet_tail     = amiens_upper_hold ? 330ULL : (ops_def_steady ? 270ULL : 180ULL);
    // M2: 抵达架枪点后若连续零交火目击超限，立刻破锁结束架枪继续前压！
    if (ts.arrived_tick != 0ULL &&
        now_tick >= ts.arrived_tick + no_sight_break &&
        ts.last_combat_tick < ts.arrived_tick) {
        return false;
    }
    // 兜底：若下发超过阈值仍全程无交火目击，提前结束驻守（亚眠二楼爬楼免受 8s assign_break 提前杀伤）
    if (!amiens_upper_hold &&
        now_tick >= ts.assigned_tick + assign_break &&
        (ts.last_combat_tick == 0ULL || now_tick >= ts.last_combat_tick + quiet_tail)) {
        return false;
    }
    // 到位判定解耦：不看 in_goal_core（点外恒为0），只看 near_target_flag 或距 TPS < 3.5m
    const bool arrived = (nav.near_target_flag != 0U) || (Dist2D(bot_pos, ts.tps_pos) <= 3.5f);
    if (!arrived) {
        return false;
    }

    // 停步架枪警戒朝向：优先使用 .tac.bin 玩家录制的理想架枪朝向 aim_yaw，否则回退面向目标旗点；
    // 叠加 ±25° (±0.4363 rad) 平滑正弦拟人扫视（周期 ~6.5s），一旦见敌/受击由 Hook B 0 延迟让权给 vu_combat。
    float base_yaw = bots_[bot_idx].yaw;
    if (ts.has_aim_yaw && std::isfinite(ts.aim_yaw)) {
        base_yaw = ts.aim_yaw;
    } else {
        const Vec3 gpos = goals_[ts.tps_goal_id].pos;
        const float fx = gpos.x - bot_pos.x;
        const float fz = gpos.z - bot_pos.z;
        if ((fx * fx + fz * fz) > 1e-4f) {
            base_yaw = -std::atan2(fx, fz);
        }
    }
    constexpr float kScanAmpRad = 0.4363323f; // 25 deg
    constexpr float kPi         = 3.14159265f;
    const float phase = static_cast<float>(now_tick) * 0.032f + static_cast<float>(bot_idx) * 1.17f;
    float yaw = base_yaw + kScanAmpRad * std::sin(phase);
    while (yaw > kPi)  yaw -= 2.0f * kPi;
    while (yaw < -kPi) yaw += 2.0f * kPi;
    out_face_yaw = yaw;
    return true;
}

bool L1Director::ShouldHoldCaptureGuard(int32_t bot_idx,
                                        const Vec3& bot_pos,
                                        const BotNav& nav,
                                        uint64_t now_tick,
                                        float& out_face_yaw) const noexcept {
    if (!IsNavWriteAllowed()) {
        return false; // v2.1.1 红队大减法 (BLOCKER-06): 行动/非征服模式 100% 禁止守旗停步定身
    }
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return false;
    }
    if (ops_retreating_bot_[bot_idx]) {
        return false;
    }
    const BotTacticalState& ts = tactical_[bot_idx];
    const int32_t gid = ts.has_tps ? ts.tps_goal_id : bot_assigned_goal_[bot_idx];
    if (gid < 0 || gid >= cached_goal_count_ || !goals_[gid].valid) {
        return false;
    }
    const GoalInfo& gi = goals_[gid];
    const BotSnapshot& self = bots_[bot_idx];
    if (!self.valid || !self.alive) {
        return false;
    }
    const int32_t tslot = TeamToSlot(self.team);
    // 已满占且无敌情的后方点严禁滞留，交还 L1 立刻转进下一个目标点
    const bool safe_friendly_rear =
        (!operations_mode_) &&
        (gi.owner == self.team) &&
        (gi.progress >= 95.0f) &&
        (tslot < 0 || !urgent_cap_goal_[tslot][gid]);
    if (safe_friendly_rear) {
        return false;
    }
    // S4-1: 行动攻方未分配给已占旗护旗的主力，在经过已满占旗点时绝不被粘住！
    if (operations_mode_ && ops_director_on_ && (self.team == attacker_team_) &&
        (gi.owner == self.team) && (gi.progress >= 95.0f) && !ops_is_guard_bot_[bot_idx]) {
        return false;
    }
    // S5-2: 行动攻方在旗点尚未夺下时，若实际不在引擎占领圈内（如隔墙站在占领多边形外），严禁误入占点驻守停步！
    if (operations_mode_ && ops_director_on_ && (self.team == attacker_team_) &&
        (gi.owner != self.team) && !bot_in_assigned_cap_[bot_idx]) {
        return false;
    }

    if (nav_sem_ != nullptr && nav_sem_->IsAmiensCdActive() &&
        ts.has_tps && ts.tps_is_upper && std::fabs(bot_pos.y - gi.pos.y) > 2.4f) {
        return false; // 亚眠二楼穿插兵不误判为 1F 占点圈警戒停步
    }
    const Vec3 anchor_pos = ts.has_tps ? ts.tps_pos : gi.pos;
    const float d_tps  = Dist2D(bot_pos, anchor_pos);
    const float d_flag = Dist2D(bot_pos, gi.pos);
    const bool cap_intent = (!ts.has_tps) ||
                            (ts.intent == TacticalIntent::CAP_CORE) ||
                            (ts.intent == TacticalIntent::FLANK_ENTRY);
    // v2.1.1 红队 Bug 修补 (BLOCKER-06): 删掉 (point_count == 0 && search_started == 0) 误判为“已到达”的漏洞，
    // 防止征服模式隔墙无路 <9m 的 Bot 被误判为到点永久定身！
    const bool path_finished = (nav.in_goal_core != 0U) ||
                               (nav.near_target_flag != 0U) ||
                               (nav.point_count > 0 && nav.cur_wp_idx >= nav.point_count);
    const bool on_guard_screen = ts.has_tps && ts.tps_guard_screen;
    const float guard_max_flag_r =
        (operations_mode_ && ops_director_on_ && self.team == attacker_team_ && ops_is_guard_bot_[bot_idx])
            ? 28.0f
            : 14.0f;
    const bool arrived_in_zone = on_guard_screen
        ? (d_tps <= 3.5f && d_flag <= guard_max_flag_r)
        : ((cap_intent && d_tps <= 4.0f && d_flag <= guard_max_flag_r) ||
           (d_flag <= 9.0f && path_finished));
    if (!arrived_in_zone) {
        return false;
    }

    // 选择警戒朝向：优先 .tac.bin 架枪朝向 -> 最近敌占/中立旗点来向 -> 背对旗心向外警戒
    float base_yaw = self.yaw;
    if (ts.has_aim_yaw && std::isfinite(ts.aim_yaw)) {
        base_yaw = ts.aim_yaw;
    } else {
        int32_t threat_goal = -1;
        float best_gd = std::numeric_limits<float>::max();
        for (int32_t og = 0; og < cached_goal_count_; ++og) {
            if (og == gid || !goals_[og].valid) continue;
            if (goals_[og].owner == self.team) continue;
            const float gd = Dist2D(gi.pos, goals_[og].pos);
            if (gd > 5.0f && gd < best_gd) {
                best_gd = gd;
                threat_goal = og;
            }
        }
        if (threat_goal >= 0) {
            const float fx = goals_[threat_goal].pos.x - bot_pos.x;
            const float fz = goals_[threat_goal].pos.z - bot_pos.z;
            if ((fx * fx + fz * fz) > 1e-4f) {
                base_yaw = -std::atan2(fx, fz);
            }
        } else if (d_flag > 1.5f) {
            base_yaw = -std::atan2(bot_pos.x - gi.pos.x, bot_pos.z - gi.pos.z);
        }
    }

    constexpr float kScanAmpRad = 0.4363323f; // ±25° 拟人占点警戒扫视
    constexpr float kPi         = 3.14159265f;
    const float phase = static_cast<float>(now_tick) * 0.030f + static_cast<float>(bot_idx) * 1.31f;
    float yaw = base_yaw + kScanAmpRad * std::sin(phase);
    while (yaw > kPi)  yaw -= 2.0f * kPi;
    while (yaw < -kPi) yaw += 2.0f * kPi;
    out_face_yaw = yaw;
    return true;
}

bool L1Director::ApplyGoalToBotNav(int32_t bot_idx,
                                   BotNav& nav,
                                   int32_t new_goal_id,
                                   const Vec3& new_goal_pos,
                                   uint64_t now_tick,
                                   bool /*allow_clear_searching*/,
                                   IBf1Runtime& /*rt*/,
                                   BrainSharedState& shared,
                                   L2ShadowPath& /*l2*/,
                                   BrainTelemetry& telemetry) noexcept {
    // v0.4 (5161504 Alpha) 安全版 Hook C 协议：
    // 绝不打断正在进行的 A* 寻路 (search_started != 0)，也绝不在行进中途强清已有路径与原生拔河；
    // 仅在 3 个零冲突窗口切标：(1) nav.goal < 0 刚复活/失标；(2) point_count == 0 自然待重算；
    // (3) in_goal_core != 0 已占完旧旗点待转场。写完 4 字段后由 v0.4 原生走完整 A* 寻路。
    if (new_goal_id < 0 || new_goal_id >= cached_goal_count_ || !goals_[new_goal_id].valid) {
        return false;
    }
    if (nav.search_started != 0U) {
        return false;
    }
    const int32_t bot_team = (bot_idx >= 0 && bot_idx < MAX_BOTS) ? bots_[bot_idx].team : 0;
    const bool ops_stale_goal =
        operations_mode_ && ops_director_on_ &&
        (nav.goal >= 0) && !IsGoalAllowedForTeam(bot_team, nav.goal);
    bool ops_hammer_redirect = false;
    if (operations_mode_ && ops_director_on_ &&
        bot_idx >= 0 && bot_idx < MAX_BOTS &&
        bot_team == attacker_team_ && ops_sector_stall_ticks_ >= ComputeOpsHammerStallTicks(g_l1_ops_atk_strength) &&
        nav.goal >= 0 && nav.goal != new_goal_id &&
        (tactical_[bot_idx].last_goal_write_tick == 0ULL ||
         now_tick >= tactical_[bot_idx].last_goal_write_tick + 150ULL)) {
        int32_t act_unheld_cnt = 0;
        for (int32_t g = 0; g < cached_goal_count_; ++g) {
            if (!goals_[g].valid || !IsGoalAllowedForTeam(attacker_team_, g)) continue;
            if (goals_[g].owner != attacker_team_) {
                ++act_unheld_cnt;
            }
        }
        ops_hammer_redirect = (act_unheld_cnt >= 2 && goals_[new_goal_id].owner != attacker_team_);
    }
    const int32_t bot_tslot = TeamToSlot(bot_team);
    const bool ops_friendly_hold =
        operations_mode_ && ops_director_on_ &&
        (nav.fail_count == 0U) &&
        (goals_[new_goal_id].owner == bot_team);
    const bool path_exhausted = (nav.point_count > 0) && (nav.cur_wp_idx >= nav.point_count);
    const bool ops_guard_redirect =
        operations_mode_ && ops_director_on_ &&
        (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
        (bot_team == attacker_team_) &&
        (nav.goal >= 0) && (nav.goal != new_goal_id) &&
        (ops_is_guard_bot_[bot_idx] ||
         (bot_tslot >= 0 && urgent_cap_goal_[bot_tslot][new_goal_id] && goals_[new_goal_id].owner == attacker_team_)) &&
        (tactical_[bot_idx].last_goal_write_tick == 0ULL ||
         now_tick >= tactical_[bot_idx].last_goal_write_tick + 150ULL);
    const bool ops_attack_redirect =
        operations_mode_ && ops_director_on_ &&
        (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
        (bot_team == attacker_team_) &&
        !ops_is_guard_bot_[bot_idx] &&
        (nav.goal >= 0) && (nav.goal < cached_goal_count_) &&
        (nav.goal != new_goal_id) &&
        goals_[nav.goal].valid &&
        (goals_[nav.goal].owner == attacker_team_) &&
        (goals_[new_goal_id].owner != attacker_team_) &&
        (tactical_[bot_idx].last_written_goal_id != new_goal_id ||
         tactical_[bot_idx].last_goal_write_tick == 0ULL ||
         now_tick >= tactical_[bot_idx].last_goal_write_tick + 150ULL);
    const bool safe_window = ops_stale_goal || ops_hammer_redirect || ops_guard_redirect || ops_attack_redirect ||
                             (nav.goal < 0) || (nav.point_count == 0) || path_exhausted || (nav.in_goal_core != 0U);
    if (!safe_window) {
        return false;
    }
    // 防与 v0.4 原生拔河：仅当刚刚通过 Hook C 写入同一个 new_goal_id 却在 5.0s 内因寻路失败被原生拒绝清回 -1 时，
    // 才暂缓重指该同一旗点并放行原生兜底；已占友方旗点 (ops_friendly_hold, fail_count==0) 绝不误判为拒收，严禁返回 -1 跌落原生敌旗选标！
    if (!ops_stale_goal && !ops_hammer_redirect && !ops_guard_redirect && !ops_attack_redirect && !ops_friendly_hold &&
        bot_idx >= 0 && bot_idx < MAX_BOTS &&
        nav.in_goal_core == 0U &&
        tactical_[bot_idx].last_written_goal_id == new_goal_id &&
        tactical_[bot_idx].last_goal_write_tick != 0ULL &&
        now_tick < tactical_[bot_idx].last_goal_write_tick + 150ULL) {
        return false;
    }

    // Stage 3 修复 #3: 优先写入调用方已通过 ValidateTpsOnNav 校验的二楼/掩体 safe_tps (new_goal_pos)，
    // 使同一 UpdateBotNav 帧内紧随其后的 Hook I1 @ 0x1800DFCF6 直接把二楼 TPS 送进 A*（无合法 TPS 时自动回退旗心坐标）！
    const bool use_custom_pos = std::isfinite(new_goal_pos.x) && std::isfinite(new_goal_pos.y) && std::isfinite(new_goal_pos.z) &&
                                (std::fabs(new_goal_pos.x) > 0.01f || std::fabs(new_goal_pos.y) > 0.01f || std::fabs(new_goal_pos.z) > 0.01f);
    const Vec3 safe_pos = use_custom_pos ? new_goal_pos : goals_[new_goal_id].pos;
    const bool stationary_guard_relatch =
        ops_friendly_hold &&
        (goals_[new_goal_id].progress >= 95.0f) &&
        (bot_tslot < 0 || !urgent_cap_goal_[bot_tslot][new_goal_id]) &&
        (bot_idx >= 0 && bot_idx < MAX_BOTS) &&
        bots_[bot_idx].valid &&
        (nav.goal < 0) && (nav.point_count == 0) &&
        (Dist2D(bots_[bot_idx].pos, safe_pos) <= 3.2f);
    const bool switching_goal = (nav.goal != new_goal_id);
    nav.goal             = new_goal_id;
    nav.fallback_goal    = new_goal_id;
    nav.target_pos       = safe_pos;
    nav.next_replan_tick = stationary_guard_relatch ? (now_tick + 30ULL) : now_tick;
    if (stationary_guard_relatch) {
        nav.near_target_flag = 1U;
    }
    if (switching_goal) {
        // v2.1.1 红队 Bug 修补 (BLOCKER-02): 切换新目标时必须清零旧旗残余 fail_count 与 reject_until_tick，杜绝带病死锁
        nav.fail_count = 0U;
        nav.reject_idx = 0U;
        for (int32_t r = 0; r < 8; ++r) {
            nav.reject_until_tick[r] = 0ULL;
        }
    }
    if (nav.in_goal_core != 0U || path_exhausted || ops_stale_goal || ops_hammer_redirect || ops_guard_redirect || ops_attack_redirect) {
        nav.point_count  = 0;
        nav.cur_wp_idx   = 0;
        nav.in_goal_core = 0U;
    }
    const bool record_write =
        !stationary_guard_relatch ||
        (bot_idx < 0 || bot_idx >= MAX_BOTS) ||
        (tactical_[bot_idx].last_written_goal_id != new_goal_id) ||
        (tactical_[bot_idx].last_goal_write_tick == 0ULL) ||
        (now_tick >= tactical_[bot_idx].last_goal_write_tick + 30ULL);
    if (record_write) {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
            tactical_[bot_idx].last_goal_write_tick = now_tick;
            tactical_[bot_idx].last_written_goal_id = new_goal_id;
        }
        ++shared.l1_goal_writes;
        telemetry.Record(shared.log_enable, now_tick, bot_idx, TelemetryEvent::L1_GOAL_WRITE,
                         new_goal_id, safe_pos.x, safe_pos.z);
    }
    return true;
}

#if 0
bool L1Director::ApplyGoalToBotNav_LegacyV03(int32_t bot_idx,
                                   BotNav& nav,
                                   int32_t new_goal_id,
                                   const Vec3& new_goal_pos,
                                   uint64_t now_tick,
                                   bool allow_clear_searching,
                                   IBf1Runtime& rt,
                                   BrainSharedState& shared,
                                   L2ShadowPath& l2,
                                   BrainTelemetry& telemetry) noexcept {
    if (new_goal_id < 0) {
        return false;
    }

    // 严格遵守 GJ §3.3 & §4.2：若正在异步寻路且不允许清槽，则本帧暂缓，绝不直接覆写 path_state
    if (nav.search_started != 0) {
        if (!allow_clear_searching) {
            return false;
        }
        rt.ClearBotPath(bot_idx, 0);
        ++shared.l1_clear_path_calls;
    }

    // 按 GJ §3.3 & GM §1.1 完整安全协议写入（严禁触碰 navmesh_ptr +0x10 等禁区字段）
    nav.search_started         = 0;
    nav.search_start_tick      = 0;
    nav.point_count            = 0;
    nav.cur_wp_idx             = 0;
    nav.stuck_timer            = 0.0f;
    nav.fail_count             = 0U;
    nav.reject_idx             = 0U;
    for (int32_t r = 0; r < 8; ++r) {
        nav.reject_until_tick[r] = 0ULL;
    }
    nav.in_goal_core           = 0;
    nav.near_target_flag       = 0;
    nav.override_active        = 0;
    nav.defender_counterattack = 0;
    nav.override_goal          = -1;
    nav.next_replan_tick       = now_tick;
    nav.target_pos             = new_goal_pos;
    nav.goal                   = new_goal_id;
    nav.fallback_goal          = new_goal_id;

    l2.ClearShadow(bot_idx);

    ++shared.l1_goal_writes;
    telemetry.Record(shared.log_enable, now_tick, bot_idx, TelemetryEvent::L1_GOAL_WRITE,
                     new_goal_id, new_goal_pos.x, new_goal_pos.z);
    return true;
}
#endif

int32_t L1Director::OnGoalSelect(int32_t bot_idx,
                                 BotNav* nav,
                                 IBf1Runtime& rt,
                                 BrainSharedState& shared,
                                 L2ShadowPath& l2,
                                 BrainTelemetry& telemetry) noexcept {
    if (!IsValidUserPtr(nav)) {
        ++shared.guard_skips;
        return -1;
    }

    // enable == 0：100% 透明空转旁路，原样返回 *(int32_t*)(bot_nav + 0x28)
    if (shared.enable == 0U) {
        return nav->goal;
    }

    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        ++shared.guard_skips;
        return nav->goal;
    }

    // Phase 1 修复 (no_rescue_route): 若当前 Bot 正在执行原生救人寻路 (override_active!=0 && override_goal>0)，
    // 绝不用 L1 大据点覆盖其救人目标，透明放行原生救人 A* 寻路！
    if (nav->override_active != 0U && nav->override_goal > 0) {
        return nav->goal;
    }

    const uint64_t now_tick = rt.GetNowTick();
    if (!solved_once_) {
        RefreshFrameSnapshots(rt, shared);
        SolveAllTeams(rt, shared, l2, telemetry, now_tick);
        last_solve_tick_ = now_tick;
        solved_once_     = true;
    }

    // v2.1.1 红队单一权威门控 (BLOCKER-02):
    // 行动模式 (mode==2) 与非征服小模式 (mode>=3) 第一行直接返回 -1，100% 走原生选旗、小队令与 reject_until_tick 自愈！
    if (!IsNavWriteAllowed()) {
        SetTpsProtectBit(shared, bot_idx, false);
        return -1;
    }

    // v2.1.1 征服模式底层 Bug 修补 (BLOCKER-02 + 15s 防乒乓拉黑):
    // 只要原生 A* 连续失败 >= 2 次，立刻将该死旗拉黑 450t (15s) 并返回 -1 交还原生失败剔除状态机，绝不焊死成植物人！
    if (nav->fail_count >= 2U) {
        if (nav->goal >= 0 && nav->goal < MAX_GOALS) {
            bot_goal_ban_until_[bot_idx][nav->goal] = now_tick + 450ULL;
        }
        SetTpsProtectBit(shared, bot_idx, false);
        return -1;
    }

    // L1Director 仅在 ConquestFull 主导 Hook C 战略选标（若处于 Hook P 落地首轮目标锁窗口内，优先兑现锁定目标旗）
    const int32_t spawn_locked_goal = QueryBotSpawnGoalLock(bot_idx, bots_[bot_idx].team, now_tick);
    const int32_t l1_assigned = (spawn_locked_goal >= 0) ? spawn_locked_goal : bot_assigned_goal_[bot_idx];
    if (spawn_locked_goal >= 0) {
        bot_assigned_goal_[bot_idx] = spawn_locked_goal;
    }
    if (l1_assigned < 0 || l1_assigned >= cached_goal_count_ || !goals_[l1_assigned].valid) {
        return -1;
    }
    if (bot_goal_ban_until_[bot_idx][l1_assigned] > now_tick) {
        SetTpsProtectBit(shared, bot_idx, false);
        return -1; // 该目标处于 15s 失败拉黑窗口内，交还原生换标防乒乓
    }
    const bool ops_stale_goal =
        operations_mode_ && ops_director_on_ &&
        (nav->goal >= 0) && !IsGoalAllowedForTeam(bots_[bot_idx].team, nav->goal);
    bool ops_hammer_redirect = false;
    if (operations_mode_ && ops_director_on_ &&
        bots_[bot_idx].team == attacker_team_ && ops_sector_stall_ticks_ >= ComputeOpsHammerStallTicks(g_l1_ops_atk_strength) &&
        nav->goal >= 0 && nav->goal != l1_assigned &&
        (tactical_[bot_idx].last_goal_write_tick == 0ULL ||
         now_tick >= tactical_[bot_idx].last_goal_write_tick + 150ULL)) {
        int32_t act_unheld_cnt = 0;
        for (int32_t g = 0; g < cached_goal_count_; ++g) {
            if (!goals_[g].valid || !IsGoalAllowedForTeam(attacker_team_, g)) continue;
            if (goals_[g].owner != attacker_team_) {
                ++act_unheld_cnt;
            }
        }
        ops_hammer_redirect = (act_unheld_cnt >= 2 && goals_[l1_assigned].owner != attacker_team_);
    }
    const int32_t bot_team  = bots_[bot_idx].team;
    const int32_t bot_tslot = TeamToSlot(bot_team);
    const bool ops_friendly_hold =
        operations_mode_ && ops_director_on_ &&
        (nav->fail_count == 0U) &&
        (goals_[l1_assigned].owner == bot_team);
    const bool path_exhausted = (nav->point_count > 0) && (nav->cur_wp_idx >= nav->point_count);
    const bool ops_guard_redirect =
        operations_mode_ && ops_director_on_ &&
        (bot_team == attacker_team_) &&
        (nav->goal >= 0) && (nav->goal != l1_assigned) &&
        (ops_is_guard_bot_[bot_idx] ||
         (bot_tslot >= 0 && urgent_cap_goal_[bot_tslot][l1_assigned] && goals_[l1_assigned].owner == attacker_team_)) &&
        (tactical_[bot_idx].last_goal_write_tick == 0ULL ||
         now_tick >= tactical_[bot_idx].last_goal_write_tick + 150ULL);
    const bool ops_attack_redirect =
        operations_mode_ && ops_director_on_ &&
        (bot_team == attacker_team_) &&
        !ops_is_guard_bot_[bot_idx] &&
        (nav->goal >= 0) && (nav->goal < cached_goal_count_) &&
        (nav->goal != l1_assigned) &&
        goals_[nav->goal].valid &&
        (goals_[nav->goal].owner == attacker_team_) &&
        (goals_[l1_assigned].owner != attacker_team_) &&
        (tactical_[bot_idx].last_written_goal_id != l1_assigned ||
         tactical_[bot_idx].last_goal_write_tick == 0ULL ||
         now_tick >= tactical_[bot_idx].last_goal_write_tick + 150ULL);
    const bool in_write_cooldown =
        !ops_friendly_hold &&
        (nav->goal >= 0) &&
        (nav->goal != l1_assigned) &&
        (nav->in_goal_core == 0U) &&
        (tactical_[bot_idx].last_written_goal_id == l1_assigned) &&
        (tactical_[bot_idx].last_goal_write_tick != 0ULL) &&
        (now_tick < tactical_[bot_idx].last_goal_write_tick + 150ULL);
    const bool spawn_lock_redirect = (spawn_locked_goal >= 0) && (nav->goal != spawn_locked_goal);
    const bool can_switch_now =
        (nav->search_started == 0U) &&
        (ops_stale_goal || ops_hammer_redirect || ops_guard_redirect || ops_attack_redirect || spawn_lock_redirect ||
         (((nav->goal < 0) || (nav->point_count == 0) || path_exhausted || (nav->in_goal_core != 0U)) && !in_write_cooldown));
    if (nav->goal != l1_assigned && !can_switch_now) {
        return nav->goal;
    }
    const int32_t assigned = l1_assigned;

    // 确保该目标旗点的 TPS 已就绪
    if (!tactical_[bot_idx].has_tps || tactical_[bot_idx].tps_goal_id != assigned) {
        const bool need_fill =
            (bot_tslot >= 0) &&
            (goals_[assigned].owner != bot_team || goals_[assigned].progress < 96.0f || urgent_cap_goal_[bot_tslot][assigned]) &&
            ((team_goal_assault_cap_cnt_[bot_tslot][assigned] == 0) ||
             (operations_mode_ && ops_director_on_ && bot_team == attacker_team_ &&
              goals_[assigned].owner != bot_team && goal_in_cap_count_[bot_tslot][assigned] < 2));
        UpdateTacticalPositionForBot(bot_idx, assigned, now_tick, nav, need_fill, shared, &rt);
    }

    Vec3 desired_pos = goals_[assigned].pos;
    bool protect_tps = false;
    if (tactical_[bot_idx].has_tps && tactical_[bot_idx].tps_goal_id == assigned &&
        tactical_[bot_idx].fallback_level < 3U && nav->fail_count == 0U) {
        Vec3 safe_tps{};
        if (ValidateTpsOnNav(*nav, nav_sem_, tactical_[bot_idx].tps_pos, goals_[assigned].pos, safe_tps) &&
            (!operations_mode_ || !ops_director_on_ || bot_team != attacker_team_ ||
             goals_[assigned].owner == bot_team || tactical_[bot_idx].intent != TacticalIntent::CAP_CORE ||
             tactical_[bot_idx].tps_is_upper || rt.IsPointInGoalCaptureZone(assigned, safe_tps))) {
            tactical_[bot_idx].tps_pos = safe_tps;
            desired_pos = (nav_sem_ != nullptr && nav_sem_->IsAmiensCdActive())
                              ? ResolveAmiensActiveNavTarget(bot_idx, bots_[bot_idx].pos, goals_[assigned].pos, *nav, nav_sem_,
                                                             tactical_[bot_idx].tps_is_upper, safe_tps)
                              : safe_tps;
            protect_tps = true;
        }
    }
    if (!protect_tps && tactical_[bot_idx].intent == TacticalIntent::CAP_CORE && nav->fail_count == 0U) {
        NavMeshHeader cap_hdr{};
        bool ok_cap_hdr = (nav_sem_ != nullptr) &&
                          nav_sem_->ResolveHeaderForPoint(nav->navmesh_ptr, desired_pos.x, desired_pos.z, cap_hdr);
        if (!ok_cap_hdr) {
            ok_cap_hdr = TerrainMap::ReadHeader(nav->navmesh_ptr, cap_hdr);
        }
        if (ok_cap_hdr) {
            Vec3 snapped_cap{};
            if (SnapGoalToWalkableInCaptureZone(cap_hdr, nav_sem_, assigned, desired_pos, desired_pos.y, &rt, snapped_cap)) {
                desired_pos = snapped_cap;
            }
        }
    }

    // 若当前已有合法 L1 分配且与 nav->goal 一致：
    // - 已有活跃路径/正在异步寻路时绝不碰 target_pos（保护 0x1800E16DC 跨子网格分段路径提交）；
    // - 仅当处于无路径待重算窗口 (search_started==0 && point_count==0 && fail_count==0，含刚被 0x18016B2A9 预填 1F 小队令后)
    //   在进入本帧 Hook I1 @ 0x1800DFCF6 前同步好二楼/掩体 safe_tps 并开启保护位！
    const bool amiens_sel = (nav_sem_ != nullptr) && nav_sem_->IsAmiensCdActive();
    const bool is_up = tactical_[bot_idx].tps_is_upper &&
                       (!bots_[bot_idx].valid ||
                        Dist2D(bots_[bot_idx].pos, amiens_sel ? tactical_[bot_idx].tps_pos : desired_pos) <= (amiens_sel ? 60.0f : 65.0f));
    // Stage 4 Clean-B1: 保留 Clean-A 征服模式自适应跳 1F 干线位（由 BrainCore::OnFrameTick 限流置位），防 Hook C 覆盖清零
    const bool keep_flank_skip =
        !is_up && (!operations_mode_ || !ops_retreat_active_) && (nav->fail_count == 0U) &&
        (bot_idx >= 0 && bot_idx < 64) &&
        (((shared.tps_protect_mask[1] >> static_cast<uint32_t>(bot_idx)) & 1ULL) != 0ULL);
    const bool skip_trunk_bit = is_up || keep_flank_skip;
    if (nav->goal == assigned) {
        nav->fallback_goal = assigned;
        if (bot_in_assigned_cap_[bot_idx]) {
            tactical_[bot_idx].core_escape_retries = 0U;
        }
        // v2.1.0: ops_need_core_escape 强制 4s 冷却 + 最多 2 次重试，彻底杜绝阿贡森林/流血宴厅障碍物外每帧清路径导致原地踏步！
        const bool escape_cd_ready =
            (tactical_[bot_idx].core_escape_retries < 2U) &&
            (tactical_[bot_idx].last_core_escape_tick == 0ULL ||
             now_tick >= tactical_[bot_idx].last_core_escape_tick + 120ULL);
        const bool ops_need_core_escape =
            operations_mode_ && ops_director_on_ && escape_cd_ready &&
            (((bot_team == attacker_team_) && (goals_[assigned].owner != bot_team) && !bot_in_assigned_cap_[bot_idx]) ||
             (tactical_[bot_idx].tps_guard_screen && bots_[bot_idx].valid && Dist2D(bots_[bot_idx].pos, desired_pos) >= 3.5f));
        const bool exhausted_need_step =
            (path_exhausted || (nav->in_goal_core != 0U && ops_need_core_escape)) &&
            (!bots_[bot_idx].valid || Dist2D(bots_[bot_idx].pos, desired_pos) >= 2.2f || ops_need_core_escape);
        if (protect_tps && nav->search_started == 0U &&
            (nav->point_count == 0 || exhausted_need_step) &&
            (nav->in_goal_core == 0U || ops_need_core_escape)) {
            if (exhausted_need_step || nav->in_goal_core != 0U) {
                if (ops_need_core_escape) {
                    tactical_[bot_idx].last_core_escape_tick = now_tick;
                    if (tactical_[bot_idx].core_escape_retries < 255U) {
                        ++tactical_[bot_idx].core_escape_retries;
                    }
                }
                nav->point_count      = 0;
                nav->cur_wp_idx       = 0;
                nav->in_goal_core     = 0U;
                nav->next_replan_tick = now_tick;
            }
            nav->target_pos                      = desired_pos;
            tactical_[bot_idx].upper_replan_sent = is_up;
            SetTpsProtectBit(shared, bot_idx, true, assigned, desired_pos, skip_trunk_bit);
        } else if (protect_tps && nav->fail_count == 0U) {
            SetTpsProtectBit(shared, bot_idx, true, assigned, desired_pos, skip_trunk_bit);
        } else if (nav->fail_count >= 1U) {
            SetTpsProtectBit(shared, bot_idx, false);
        }
        return nav->goal;
    }

    if (ApplyGoalToBotNav(bot_idx, *nav, assigned, desired_pos, now_tick, true, rt, shared, l2, telemetry)) {
        tactical_[bot_idx].upper_replan_sent = is_up;
        const bool enable_prot = protect_tps && (nav->fail_count == 0U);
        SetTpsProtectBit(shared, bot_idx, enable_prot, assigned, desired_pos, skip_trunk_bit);
        if (!enable_prot && keep_flank_skip) {
            shared.tps_protect_mask[1] |= (1ULL << static_cast<uint32_t>(bot_idx));
        }
        return assigned;
    }

    return (nav->goal >= 0) ? nav->goal : -1;
}

bool L1Director::IsUrgentCapPusher(int32_t bot_idx) const noexcept {
    if (!capture_pressure_on_ || bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return false;
    }
    const BotSnapshot& b = bots_[bot_idx];
    if (!b.valid || !b.alive || b.bot_class == 3) {
        return false;
    }
    const BotTacticalState& ts = tactical_[bot_idx];
    if (!ts.has_tps || ts.intent != TacticalIntent::CAP_CORE) {
        return false;
    }
    const int32_t g = ts.tps_goal_id;
    if (g < 0 || g >= cached_goal_count_ || !goals_[g].valid) {
        return false;
    }
    const int32_t tslot = TeamToSlot(b.team);
    const bool need_cap = (goals_[g].owner != b.team) || (goals_[g].progress < 85.0f) ||
                          (tslot >= 0 && urgent_cap_goal_[tslot][g]);
    if (!need_cap) {
        return false;
    }
    const float d_goal = Dist2D(b.pos, goals_[g].pos);
    return (d_goal >= 15.0f && d_goal <= 65.0f);
}

bool L1Director::ShouldOpsPushIntoZone(int32_t bot_idx,
                                       int32_t team,
                                       int32_t bot_class,
                                       const Vec3& pos,
                                       float hp,
                                       bool is_bipod) const noexcept {
    (void)bot_idx; (void)team; (void)bot_class; (void)pos; (void)hp; (void)is_bipod;
    // v2.1.1 红队大减法 (BLOCKER-08): 彻底废除 30m 直线无视墙体硬推，防止流血宴厅/亚眠贴墙死顶
    return false;
}

bool L1Director::ShouldOpsSprintApproach(int32_t bot_idx,
                                         int32_t team,
                                         int32_t bot_class,
                                         const Vec3& pos,
                                         float hp,
                                         bool is_bipod) const noexcept {
    if (!ShouldOpsPushIntoZone(bot_idx, team, bot_class, pos, hp, is_bipod)) {
        return false;
    }
    const int32_t gid = GetOpsAssignedGoal(bot_idx);
    if (gid < 0 || gid >= cached_goal_count_ || !goals_[gid].valid) {
        return false;
    }
    return Dist2D(pos, goals_[gid].pos) > 26.0f;
}

float L1Director::GetDistToNearestActiveAttackFlag(const Vec3& pos) const noexcept {
    const uint64_t mask = (ops_active_union_ != 0ULL) ? ops_active_union_ : (team_goal_mask_[0] | team_goal_mask_[1]);
    float best = std::numeric_limits<float>::max();
    bool found = false;
    for (int32_t g = 0; g < cached_goal_count_; ++g) {
        if (!goals_[g].valid) continue;
        if (mask != 0ULL && ((mask >> static_cast<uint32_t>(g)) & 1ULL) == 0ULL) continue;
        const float d = Dist2D(pos, goals_[g].pos);
        if (d < best) {
            best = d;
            found = true;
        }
    }
    return found ? best : 0.0f;
}

bool L1Director::GetOpsFlagCentroid(uint64_t mask, Vec3& out) const noexcept {
    out = Vec3{};
    if (mask == 0ULL) {
        return false;
    }
    float sx = 0.0f, sy = 0.0f, sz = 0.0f;
    int32_t cnt = 0;
    for (int32_t g = 0; g < cached_goal_count_; ++g) {
        if (!goals_[g].valid) continue;
        if (((mask >> static_cast<uint32_t>(g)) & 1ULL) == 0ULL) continue;
        sx += goals_[g].pos.x;
        sy += goals_[g].pos.y;
        sz += goals_[g].pos.z;
        ++cnt;
    }
    if (cnt == 0) {
        return false;
    }
    const float inv = 1.0f / static_cast<float>(cnt);
    out = Vec3{sx * inv, sy * inv, sz * inv};
    return true;
}

void L1Director::GetOpsDefTierCounts(uint32_t out[3]) const noexcept {
    if (out == nullptr) return;
    out[0] = 0U;
    out[1] = 0U;
    out[2] = 0U;
    if (!operations_mode_ || defender_team_ <= 0) {
        return;
    }
    for (int32_t i = 0; i < cached_bot_count_; ++i) {
        if (!bots_[i].valid || !bots_[i].alive || bots_[i].team != defender_team_) continue;
        const int32_t gid = bot_assigned_goal_[i];
        if (gid < 0 || gid >= cached_goal_count_ || !goals_[gid].valid || !IsGoalAllowedForTeam(defender_team_, gid)) {
            continue;
        }
        const uint8_t t = ops_def_tier_[i];
        if (t < 3U) {
            ++out[t];
        }
    }
}

bool L1Director::IsPointNearPrevOpsSector(const Vec3& pos) const noexcept {
    if (ops_prev_union_ == 0ULL) {
        return false;
    }
    for (int32_t g = 0; g < cached_goal_count_; ++g) {
        if (!goals_[g].valid) continue;
        if (((ops_prev_union_ >> static_cast<uint32_t>(g)) & 1ULL) == 0ULL) continue;
        if (Dist2D(pos, goals_[g].pos) <= 55.0f) {
            return true;
        }
    }
    return false;
}

void L1Director::ClearOpsBotHoldForProvost(int32_t bot_idx) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return;
    }
    tactical_[bot_idx].hold_until   = 0ULL;
    tactical_[bot_idx].commit_until = 0ULL;
    tactical_[bot_idx].arrived_tick = 0ULL;
}

void L1Director::LockBotSpawnGoal(uint32_t bot_idx,
                                  int32_t goal_id,
                                  uint64_t now_tick,
                                  uint32_t duration_ticks) noexcept {
    if (bot_idx >= static_cast<uint32_t>(MAX_BOTS)) {
        return;
    }
    if (goal_id < 0 || goal_id >= MAX_GOALS || duration_ticks == 0U) {
        bot_spawn_lock_[bot_idx] = BotSpawnGoalLock{};
        return;
    }
    bot_spawn_lock_[bot_idx].goal_id     = goal_id;
    bot_spawn_lock_[bot_idx].expire_tick = now_tick + static_cast<uint64_t>(duration_ticks);
    bot_assigned_goal_[bot_idx]          = goal_id;
}

int32_t L1Director::QueryBotSpawnGoalLock(int32_t bot_idx, int32_t team, uint64_t now_tick) const noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return -1;
    }
    const BotSpawnGoalLock& lk = bot_spawn_lock_[bot_idx];
    const int32_t g = lk.goal_id;
    if (g < 0 || g >= cached_goal_count_ || lk.expire_tick <= now_tick) {
        return -1;
    }
    if (!goals_[g].valid) {
        return -1;
    }
    if (team == 1 || team == 2) {
        if (!IsGoalAllowedForTeam(team, g)) {
            return -1;
        }
        const int32_t tslot = TeamToSlot(team);
        const bool urgent = (tslot >= 0) && urgent_cap_goal_[tslot][g];
        if (operations_mode_) {
            if (ops_retreat_active_) {
                return -1;
            }
            if (team == attacker_team_ && goals_[g].owner == team && goals_[g].progress >= 95.0f && !urgent) {
                return -1;
            }
        } else {
            // 征服反偷家/进攻锁：一旦目标旗已彻底占回且无紧迫威胁，提前平滑解锁
            if (goals_[g].owner == team && goals_[g].progress >= 95.0f && !urgent) {
                return -1;
            }
        }
    }
    return g;
}

int32_t L1Director::QuerySquadGoal(int32_t team, int32_t squad_id) const noexcept {
    const int32_t tslot = TeamToSlot(team);
    if (tslot < 0 || squad_id <= 0) {
        return -1;
    }
    const uint32_t key = static_cast<uint32_t>(squad_id);
    for (int32_t s = 0; s < MAX_SQUADS_PER_TEAM; ++s) {
        const SquadState& st = squads_[tslot][s];
        if (!st.active || st.key != key) {
            continue;
        }
        const int32_t g = st.locked_goal;
        if (g >= 0 && g < cached_goal_count_ && goals_[g].valid && IsGoalAllowedForTeam(team, g)) {
            return g;
        }
        break;
    }
    return -1;
}

bool L1Director::IsUrgentCapGoal(int32_t team, int32_t goal_id) const noexcept {
    const int32_t tslot = TeamToSlot(team);
    if (tslot < 0 || goal_id < 0 || goal_id >= MAX_GOALS) {
        return false;
    }
    return urgent_cap_goal_[tslot][goal_id];
}

bool L1Director::IsInOpsSectorTransitionWindow(uint64_t now_tick, uint64_t window_ticks) const noexcept {
    if (!operations_mode_ || ops_sector_change_tick_ == 0ULL) {
        return false;
    }
    if (now_tick < ops_sector_change_tick_) {
        return false;
    }
    return (now_tick - ops_sector_change_tick_) < window_ticks;
}

} // namespace bf1
