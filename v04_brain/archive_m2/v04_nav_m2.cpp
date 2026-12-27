#define NOMINMAX
#include "v04_nav_m2.h"
#include "v04_shared.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace v04_brain {

namespace {

inline bool IsPlausibleNavPtr(uintptr_t p) {
    return p >= 0x10000000ULL && p < 0x00007FFFFFFFFFFFULL && (p & 0x3ULL) == 0;
}

inline int DeathGridIndex(float x, float z) {
    int gx = static_cast<int>(std::floor(x / 8.0f)) & 127;
    int gz = static_cast<int>(std::floor(z / 8.0f)) & 127;
    return (gz << 7) | gx;
}

} // namespace

uint32_t V04NavM2::FloatBits(float f) {
    uint32_t u = 0;
    std::memcpy(&u, &f, sizeof(u));
    return u;
}

V04NavM2::V04NavM2() {
    Reset();
}

V04NavM2::~V04NavM2() {
    active_trench_.store(nullptr, std::memory_order_release);
    for (int i = 0; i < RCU_RING_SLOTS; ++i) {
        delete[] rcu_ring_[i].is_trench;
        rcu_ring_[i].is_trench = nullptr;
    }
}

void V04NavM2::Reset() {
    active_trench_.store(nullptr, std::memory_order_release);
    for (int i = 0; i < RCU_RING_SLOTS; ++i) {
        delete[] rcu_ring_[i].is_trench;
        rcu_ring_[i] = TrenchMapSnapshot{};
    }
    rcu_next_idx_ = 0;
    std::memset(death_heat_, 0, sizeof(death_heat_));
    last_decay_tick_ = 0;
    std::memset(prev_bot_soldier_, 0, sizeof(prev_bot_soldier_));
    std::memset(prev_bot_x_, 0, sizeof(prev_bot_x_));
    std::memset(prev_bot_z_, 0, sizeof(prev_bot_z_));
    std::memset(prev_bot_alive_, 0, sizeof(prev_bot_alive_));
    for (int i = 0; i < MAX_RUBBLE_ZONES; ++i) {
        rubble_[i] = HotRubbleZone{};
    }
    rubble_next_ = 0;
}

void V04NavM2::RecordDeathWorld(float x, float z, M2RelaxStats& stats) {
    if (!std::isfinite(x) || !std::isfinite(z)) return;
    if (std::fabs(x) < 1.0f && std::fabs(z) < 1.0f) return;
    const int gx = static_cast<int>(std::floor(x / DEATH_CELL_M)) & (DEATH_GRID_DIM - 1);
    const int gz = static_cast<int>(std::floor(z / DEATH_CELL_M)) & (DEATH_GRID_DIM - 1);
    auto add_cell = [&](int cx, int cz, float delta) {
        const int idx = ((cz & (DEATH_GRID_DIM - 1)) << 7) | (cx & (DEATH_GRID_DIM - 1));
        float v = death_heat_[idx] + delta;
        if (v > 1.0f) v = 1.0f;
        death_heat_[idx] = v;
    };
    add_cell(gx, gz, 0.45f);
    add_cell(gx + 1, gz, 0.18f);
    add_cell(gx - 1, gz, 0.18f);
    add_cell(gx, gz + 1, 0.18f);
    add_cell(gx, gz - 1, 0.18f);
    ++stats.death_events;
}

void V04NavM2::DecayDeathHeat() {
    // 30s half-life when called once per second (~30 ticks): 0.5^(1/30) ~= 0.977
    for (int i = 0; i < DEATH_GRID_DIM * DEATH_GRID_DIM; ++i) {
        float v = death_heat_[i];
        if (v > 0.005f) {
            death_heat_[i] = v * 0.977f;
        } else if (v != 0.0f) {
            death_heat_[i] = 0.0f;
        }
    }
}

float V04NavM2::QueryDeathHeat(float x, float z) const {
    if (!std::isfinite(x) || !std::isfinite(z)) return 0.0f;
    return death_heat_[DeathGridIndex(x, z)];
}

void V04NavM2::AddHotRubbleZone(float x, float y, float z, float radius_m, uint64_t expire_tick) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || radius_m <= 0.5f) return;
    HotRubbleZone& slot = rubble_[rubble_next_ & (MAX_RUBBLE_ZONES - 1)];
    slot.x = x;
    slot.y = y;
    slot.z = z;
    slot.r_sq = radius_m * radius_m;
    slot.expire_tick = expire_tick;
    rubble_next_ = (rubble_next_ + 1) & (MAX_RUBBLE_ZONES - 1);
}

bool V04NavM2::IsInHotRubble(float x, float y, float z, uint64_t game_tick) const {
    for (int i = 0; i < MAX_RUBBLE_ZONES; ++i) {
        const HotRubbleZone& z0 = rubble_[i];
        if (z0.r_sq <= 0.0f || (z0.expire_tick != 0 && game_tick > z0.expire_tick)) continue;
        // Strict vertical isolation |dy| <= 1.8m (never blocks 2nd floor above rubble!)
        if (std::fabs(y - z0.y) > 1.8f) continue;
        const float dx = x - z0.x;
        const float dz = z - z0.z;
        if (dx * dx + dz * dz <= z0.r_sq) return true;
    }
    return false;
}

void V04NavM2::OnFrameTickSample(uint64_t game_tick, uintptr_t combat_state_vec_ptr, uint32_t cur_gen,
                                 M2RelaxStats& stats) {
    if (game_tick == 0) return;
    if (last_decay_tick_ != 0 && game_tick < last_decay_tick_ + 30u) return;
    last_decay_tick_ = game_tick;
    DecayDeathHeat();

    if (!IsPlausibleNavPtr(combat_state_vec_ptr)) return;
    __try {
        for (int i = 0; i < 128; ++i) {
            const uintptr_t entry = combat_state_vec_ptr + static_cast<size_t>(i) * V04_COMBAT_STATE_STRIDE;
            const uintptr_t sol = *reinterpret_cast<const uintptr_t*>(entry + 0x00u);
            const uint32_t gen = *reinterpret_cast<const uint32_t*>(entry + V04_CS_OFF_GENERATION);
            const uint8_t alive = (cur_gen == 0 || gen == cur_gen)
                                      ? *reinterpret_cast<const uint8_t*>(entry + V04_CS_OFF_IS_VALID)
                                      : 0u;
            const float* sp = reinterpret_cast<const float*>(entry + V04_CS_OFF_SELF_POS);
            const float sx = sp[0];
            const float sz = sp[2];

            // Detect death transition: alive 1->0 or soldier entity replaced while previously alive
            if (prev_bot_alive_[i] != 0 &&
                (alive == 0 || (sol != 0 && prev_bot_soldier_[i] != 0 && sol != prev_bot_soldier_[i]))) {
                RecordDeathWorld(prev_bot_x_[i], prev_bot_z_[i], stats);
            }
            prev_bot_alive_[i] = alive;
            prev_bot_soldier_[i] = sol;
            if (alive != 0 && std::isfinite(sx) && std::isfinite(sz) && (std::fabs(sx) > 1.0f || std::fabs(sz) > 1.0f)) {
                prev_bot_x_[i] = sx;
                prev_bot_z_[i] = sz;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // Safe skip on map transition
    }
}

const TrenchMapSnapshot* V04NavM2::EnsureTrenchMap(uintptr_t nav_hdr_ptr, M2RelaxStats& stats) {
    if (!IsPlausibleNavPtr(nav_hdr_ptr)) return nullptr;

    float ox = 0.0f, oz = 0.0f, cs = 2.0f;
    int32_t wx = 0, wz = 0;
    uintptr_t heights_p = 0, flags_p = 0;
    __try {
        ox = *reinterpret_cast<const float*>(nav_hdr_ptr + V04_NAV_OFF_ORIGIN_X);
        oz = *reinterpret_cast<const float*>(nav_hdr_ptr + V04_NAV_OFF_ORIGIN_Z);
        cs = *reinterpret_cast<const float*>(nav_hdr_ptr + V04_NAV_OFF_CELL_SIZE);
        wx = *reinterpret_cast<const int32_t*>(nav_hdr_ptr + V04_NAV_OFF_WIDTH_X);
        wz = *reinterpret_cast<const int32_t*>(nav_hdr_ptr + V04_NAV_OFF_WIDTH_Z);
        heights_p = *reinterpret_cast<const uintptr_t*>(nav_hdr_ptr + V04_NAV_OFF_HEIGHTS);
        flags_p   = *reinterpret_cast<const uintptr_t*>(nav_hdr_ptr + V04_NAV_OFF_FLAGS);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }

    if (wx <= 8 || wz <= 8 || wx > 2048 || wz > 2048 || !std::isfinite(ox) || !std::isfinite(oz) || cs < 0.25f || cs > 16.0f) {
        return nullptr;
    }
    if (!IsPlausibleNavPtr(heights_p) || !IsPlausibleNavPtr(flags_p)) {
        return nullptr;
    }

    const uint32_t ox_bits = FloatBits(ox);
    const TrenchMapSnapshot* cur = active_trench_.load(std::memory_order_acquire);
    if (cur && cur->nav_hdr_ptr == nav_hdr_ptr && cur->wx == wx && cur->wz == wz && cur->origin_x_bits == ox_bits) {
        return cur;
    }

    // Fast 4-slot RCU cache hit check (eliminates rebuilds when multiple NavMeshHeader instances alternate)
    for (int i = 0; i < RCU_RING_SLOTS; ++i) {
        const TrenchMapSnapshot& s = rcu_ring_[i];
        if (s.is_trench != nullptr && s.nav_hdr_ptr == nav_hdr_ptr &&
            s.wx == wx && s.wz == wz && s.origin_x_bits == ox_bits) {
            active_trench_.store(&s, std::memory_order_release);
            return &s;
        }
    }

    // Non-blocking try-lock: if another thread is building, return nullptr (skip trench bonus this frame)
    if (building_flag_.test_and_set(std::memory_order_acquire)) {
        return nullptr;
    }

    const TrenchMapSnapshot* published = nullptr;
    __try {
        const size_t total_cols = static_cast<size_t>(wx) * static_cast<size_t>(wz);
        auto* heights = reinterpret_cast<const float*>(heights_p);
        auto* flags   = reinterpret_cast<const uint8_t*>(flags_p);

        // Extract ground-layer height (layer 0) & hazard mask per 2m column
        // Note: 6-layer voxel grid, col = node / 6, layer 0 = col * 6
        uint8_t* bitmap = new uint8_t[total_cols];
        std::memset(bitmap, 0, total_cols);

        auto col_height = [&](int cx, int cz, bool& valid_out) -> float {
            if (cx < 0 || cx >= wx || cz < 0 || cz >= wz) {
                valid_out = false;
                return -1e9f;
            }
            const size_t n0 = (static_cast<size_t>(cz) * static_cast<size_t>(wx) + static_cast<size_t>(cx)) * 6u;
            const float h = heights[n0];
            if (!std::isfinite(h) || h < -500.0f || h > 5000.0f) {
                valid_out = false;
                return -1e9f;
            }
            valid_out = true;
            return h;
        };

        // 4 opposite-pair wall checks (N-S, E-W, NE-SW, NW-SE) at R=1 (2m) and R=2 (4m):
        // Excludes hazard/water (flags & 2) and slopes (requires BOTH sides of at least 1 opposite pair
        // to be >= +0.75m higher or solid wall/void).
        static constexpr int DIRS[4][2] = {{1, 0}, {0, 1}, {1, 1}, {1, -1}};
        uint32_t marked = 0;
        for (int cz = 2; cz < wz - 2; ++cz) {
            for (int cx = 2; cx < wx - 2; ++cx) {
                const size_t col = static_cast<size_t>(cz) * static_cast<size_t>(wx) + static_cast<size_t>(cx);
                const size_t n0 = col * 6u;
                if ((flags[n0] & 2u) != 0u) continue; // Exclude water/hazard canals!
                bool ok0 = false;
                const float h0 = col_height(cx, cz, ok0);
                if (!ok0) continue;

                int walled_pairs = 0;
                for (int d = 0; d < 4; ++d) {
                    const int dx = DIRS[d][0];
                    const int dz = DIRS[d][1];
                    bool pos_wall = false, neg_wall = false;
                    for (int r = 1; r <= 2; ++r) {
                        bool okp = false, okn = false;
                        const float hp = col_height(cx + dx * r, cz + dz * r, okp);
                        const float hn = col_height(cx - dx * r, cz - dz * r, okn);
                        if (!okp || (hp - h0) >= 0.75f) pos_wall = true;
                        if (!okn || (hn - h0) >= 0.75f) neg_wall = true;
                    }
                    if (pos_wall && neg_wall) {
                        ++walled_pairs;
                    }
                }
                if (walled_pairs >= 1) {
                    bitmap[col] = 1u;
                    ++marked;
                }
            }
        }

        // Publish into RCU ring (never frees currently-in-use slot immediately)
        TrenchMapSnapshot& slot = rcu_ring_[rcu_next_idx_];
        rcu_next_idx_ = (rcu_next_idx_ + 1) % RCU_RING_SLOTS;
        delete[] slot.is_trench;
        slot.nav_hdr_ptr = nav_hdr_ptr;
        slot.wx = wx;
        slot.wz = wz;
        slot.origin_x_bits = ox_bits;
        slot.origin_x = ox;
        slot.origin_z = oz;
        slot.cell_size = cs;
        slot.trench_cols = marked;
        slot.total_cols = static_cast<uint32_t>(total_cols);
        slot.is_trench = bitmap;

        active_trench_.store(&slot, std::memory_order_release);
        stats.trench_cols_marked = marked;
        stats.trench_total_cols = static_cast<uint32_t>(total_cols);
        ++stats.map_builds;
        published = &slot;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        published = nullptr;
    }

    building_flag_.clear(std::memory_order_release);
    return published;
}

float V04NavM2::EvaluateRelaxEdge(uintptr_t ps_ptr, int32_t from_node, int32_t to_node,
                                  float tentative_g, uint64_t game_tick,
                                  float open_pen_mult, float death_pen_mult,
                                  M2RelaxStats& stats) {
    ++stats.relax_calls;
    if (!IsPlausibleNavPtr(ps_ptr) || from_node < 0 || to_node < 0 || !std::isfinite(tentative_g)) {
        return tentative_g;
    }

    uintptr_t nav_hdr_ptr = 0;
    uintptr_t g_score_ptr = 0;
    int32_t goal_cx = 0, goal_cz = 0;
    float g_from = 0.0f;
    __try {
        nav_hdr_ptr = *reinterpret_cast<const uintptr_t*>(ps_ptr + V04_PS_OFF_NAV_HDR);
        g_score_ptr = *reinterpret_cast<const uintptr_t*>(ps_ptr + V04_PS_OFF_G_SCORE);
        goal_cx     = *reinterpret_cast<const int32_t*>(ps_ptr + V04_PS_OFF_GOAL_COL_X);
        goal_cz     = *reinterpret_cast<const int32_t*>(ps_ptr + V04_PS_OFF_GOAL_COL_Z);
        if (!IsPlausibleNavPtr(g_score_ptr)) return tentative_g;
        g_from = reinterpret_cast<const float*>(g_score_ptr)[from_node];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return tentative_g;
    }

    const float step_len = tentative_g - g_from;
    // Skip vault (+40.0) / special extra links / zero-cost edges so we never distort vaulting!
    if (!std::isfinite(step_len) || step_len <= 0.05f || step_len > 8.0f) {
        return tentative_g;
    }

    const TrenchMapSnapshot* tmap = EnsureTrenchMap(nav_hdr_ptr, stats);
    if (!tmap || !tmap->is_trench || tmap->wx <= 0 || tmap->wz <= 0) {
        return tentative_g;
    }

    const uint32_t col = static_cast<uint32_t>(to_node) / 6u;
    if (col >= tmap->total_cols) {
        return tentative_g;
    }
    const int32_t cx = static_cast<int32_t>(col % static_cast<uint32_t>(tmap->wx));
    const int32_t cz = static_cast<int32_t>(col / static_cast<uint32_t>(tmap->wx));
    const float wx_pos = tmap->origin_x + static_cast<float>(cx) * tmap->cell_size;
    const float wz_pos = tmap->origin_z + static_cast<float>(cz) * tmap->cell_size;

    float add_mult = 0.0f;

    // 1. 2m Trench / Cover preference: light open-ground penalty ONLY when > 20m from goal
    if (open_pen_mult > 0.0f && tmap->is_trench[col] == 0u) {
        const float dgx = static_cast<float>(cx - goal_cx) * tmap->cell_size;
        const float dgz = static_cast<float>(cz - goal_cz) * tmap->cell_size;
        if (dgx * dgx + dgz * dgz > 400.0f) { // > 20m from goal
            add_mult += open_pen_mult;
            ++stats.trench_open_penalties;
        }
    }

    // 2. 8m Death Heat rerouting (avoid fresh kill-zones)
    if (death_pen_mult > 0.0f) {
        const float heat = QueryDeathHeat(wx_pos, wz_pos);
        if (heat > 0.05f) {
            add_mult += death_pen_mult * heat;
            ++stats.death_heat_penalties;
        }
    }

    // Red-team hard cap: additive multiplier <= 2.5f (total ratio <= 3.5x, never explodes with native col_heat_map!)
    if (add_mult > 2.5f) {
        add_mult = 2.5f;
    }

    // 3. 8-slot Hot Rubble Filter (strictly |dy| <= 1.8m, soft +12x bypass)
    bool has_rubble = false;
    for (int i = 0; i < MAX_RUBBLE_ZONES; ++i) {
        if (rubble_[i].r_sq > 0.0f) { has_rubble = true; break; }
    }
    if (has_rubble) {
        float ny = 0.0f;
        bool y_ok = false;
        __try {
            const uintptr_t hp = *reinterpret_cast<const uintptr_t*>(nav_hdr_ptr + V04_NAV_OFF_HEIGHTS);
            if (IsPlausibleNavPtr(hp)) {
                ny = reinterpret_cast<const float*>(hp)[to_node];
                y_ok = std::isfinite(ny);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            y_ok = false;
        }
        if (y_ok && IsInHotRubble(wx_pos, ny, wz_pos, game_tick)) {
            add_mult += 12.0f;
            ++stats.rubble_penalties;
        }
    }

    return tentative_g + step_len * add_mult;
}

} // namespace v04_brain
