#pragma once
#include <cstdint>
#include <cstddef>
#include <atomic>

namespace v04_brain {

// Verified live NavMeshHeader layout (St. Quentin Scar live-verified):
//   +0x20 float origin_x, +0x24 float origin_z, +0x28 float cell_size (2.0m)
//   +0x2C int32 width_x,  +0x30 int32 width_z
//   +0x38 float* heights, +0x40 uint8_t* flags (bit1 = hazard/water)
//   node_count = width_x * width_z * 6 (6-layer voxel grid: col = node / 6)
constexpr size_t V04_NAV_OFF_ORIGIN_X  = 0x20u;
constexpr size_t V04_NAV_OFF_ORIGIN_Z  = 0x24u;
constexpr size_t V04_NAV_OFF_CELL_SIZE = 0x28u;
constexpr size_t V04_NAV_OFF_WIDTH_X   = 0x2Cu;
constexpr size_t V04_NAV_OFF_WIDTH_Z   = 0x30u;
constexpr size_t V04_NAV_OFF_HEIGHTS   = 0x38u;
constexpr size_t V04_NAV_OFF_FLAGS     = 0x40u;

// Verified PathState offsets used in RelaxEdge @ 0x180044205:
constexpr size_t V04_PS_OFF_GOAL_COL_X = 0x28u; // int32
constexpr size_t V04_PS_OFF_GOAL_COL_Z = 0x2Cu; // int32
constexpr size_t V04_PS_OFF_G_SCORE    = 0x50u; // float*

struct TrenchMapSnapshot {
    uintptr_t nav_hdr_ptr = 0;
    int32_t wx = 0;
    int32_t wz = 0;
    uint32_t origin_x_bits = 0;
    float origin_x = 0.0f;
    float origin_z = 0.0f;
    float cell_size = 2.0f;
    uint32_t trench_cols = 0;
    uint32_t total_cols = 0;
    uint8_t* is_trench = nullptr; // size = wx * wz (1 = trench/cover, 0 = open)
};

struct HotRubbleZone {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float r_sq = 0.0f;
    uint64_t expire_tick = 0;
};

struct M2RelaxStats {
    uint64_t relax_calls = 0;
    uint64_t trench_open_penalties = 0;
    uint64_t death_heat_penalties = 0;
    uint64_t rubble_penalties = 0;
    uint64_t death_events = 0;
    uint32_t trench_cols_marked = 0;
    uint32_t trench_total_cols = 0;
    uint32_t map_builds = 0;
};

class V04NavM2 {
public:
    V04NavM2();
    ~V04NavM2();

    void Reset();

    // Called from Hook A_lite periodically (every 30 ticks) to decay death heat & sample bot deaths
    void OnFrameTickSample(uint64_t game_tick, uintptr_t combat_state_vec_ptr, uint32_t cur_gen,
                           M2RelaxStats& stats);

    // Record a death event directly (also used by unit tests)
    void RecordDeathWorld(float x, float z, M2RelaxStats& stats);

    // Add a local hot rubble / stuck zone (8-slot ring, strictly |dy| <= 1.8m)
    void AddHotRubbleZone(float x, float y, float z, float radius_m, uint64_t expire_tick);

    // Build/refresh RCU trench bitmap if 4-tuple fingerprint changed (non-blocking if another thread builds)
    const TrenchMapSnapshot* EnsureTrenchMap(uintptr_t nav_hdr_ptr, M2RelaxStats& stats);

    // Pure-math RelaxEdge additive penalty evaluation (thread-safe, lock-free read, <25ns/edge)
    float EvaluateRelaxEdge(uintptr_t ps_ptr, int32_t from_node, int32_t to_node,
                            float tentative_g, uint64_t game_tick,
                            float open_pen_mult, float death_pen_mult,
                            M2RelaxStats& stats);

    // Pure-math helper for unit testing without live NavMeshHeader
    float QueryDeathHeat(float x, float z) const;
    bool IsInHotRubble(float x, float y, float z, uint64_t game_tick) const;

private:
    static constexpr int DEATH_GRID_DIM = 128; // 128x128 @ 8m = 1024m x 1024m wrapped
    static constexpr float DEATH_CELL_M = 8.0f;
    static constexpr int MAX_RUBBLE_ZONES = 8;
    static constexpr int RCU_RING_SLOTS = 4;

    void DecayDeathHeat();
    static uint32_t FloatBits(float f);

    std::atomic<const TrenchMapSnapshot*> active_trench_{nullptr};
    std::atomic_flag building_flag_ = ATOMIC_FLAG_INIT;
    TrenchMapSnapshot rcu_ring_[RCU_RING_SLOTS]{};
    int rcu_next_idx_ = 0;

    // 8m death heat grid (128x128 = 16384 floats = 64KB, lock-free benign float reads)
    float death_heat_[DEATH_GRID_DIM * DEATH_GRID_DIM]{};
    uint64_t last_decay_tick_ = 0;

    // Per-bot death tracking (sampled every ~30 ticks in Hook A_lite)
    uintptr_t prev_bot_soldier_[256]{};
    float prev_bot_x_[256]{};
    float prev_bot_z_[256]{};
    uint8_t prev_bot_alive_[256]{};

    // 8-slot hot rubble ring (strictly independent of v0.4 native PathFilter.blocked_zones[32])
    HotRubbleZone rubble_[MAX_RUBBLE_ZONES]{};
    int rubble_next_ = 0;
};

} // namespace v04_brain
