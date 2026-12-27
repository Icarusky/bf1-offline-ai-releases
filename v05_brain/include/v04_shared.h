#pragma once

#include "bf1_abi.h"
#include "brain_shared.h"
#include "l1_director.h"
#include "l2_shadow_path.h"
#include "l3_steering.h"
#include "targeting_aggro.h"
#include "terrain_map.h"
#include "v04_runtime.h"
#include "vu_combat.h"

#include <atomic>
#include <cstdint>

namespace v04_brain {

constexpr uint32_t V04_MAGIC   = 0x35305642U; // 'BV05'
constexpr uint32_t V04_VERSION = 2U;

constexpr uint32_t V04_FLAG_VU_COMBAT       = 1U << 0;
constexpr uint32_t V04_FLAG_TARGETING_AGGRO = 1U << 1;
constexpr uint32_t V04_FLAG_L3_STEERING     = 1U << 2;
constexpr uint32_t V04_FLAG_WAVE1_ALL       = V04_FLAG_VU_COMBAT | V04_FLAG_TARGETING_AGGRO | V04_FLAG_L3_STEERING;

struct alignas(8) V04SharedState {
    uint32_t magic;                  // +0x00
    uint32_t version;                // +0x04
    uint32_t enable;                 // +0x08
    uint32_t flags;                  // +0x0C
    uint32_t difficulty_preset;      // +0x10
    int32_t  active_calls;           // +0x14
    uint64_t frame_ticks;            // +0x18
    uint64_t seh_exceptions;         // +0x20

    uint64_t vu_combat_calls;        // +0x28
    uint64_t vu_combat_takeovers;    // +0x30
    uint64_t vu_combat_fires;        // +0x38
    uint64_t vu_combat_ads;          // +0x40
    uint64_t vu_combat_stops;        // +0x48
    uint64_t vu_combat_ray_blocked;  // +0x50
    uint64_t vu_engine_4hop_hits;    // +0x58

    uint64_t hook_k_calls;           // +0x60
    uint64_t human_dmg_events;       // +0x68
    uint64_t bot_dmg_events;         // +0x70
    uint64_t hook_l_calls;           // +0x78
    uint64_t aggro_switches;         // +0x80
    uint64_t prio_close_switches;    // +0x88
    uint64_t peek_detections;        // +0x90

    uint64_t l3_move_calls;          // +0x98
    uint64_t sprint_boosts_applied;  // +0xA0
    uint64_t l3_wp_advances;         // +0xA8
    uint64_t l3_friend_slides;       // +0xB0
    uint64_t l3_unstuck_l1;          // +0xB8
    uint64_t l3_unstuck_l2_jump;     // +0xC0
    uint64_t bipod_supported_hits;   // +0xC8

    uint64_t dinput8_base;           // +0xD0
    uint64_t last_tick;              // +0xD8
    uint32_t last_bot_count;         // +0xE0
    uint32_t _padE4;                 // +0xE4
};
static_assert(sizeof(V04SharedState) == 0xE8, "V04SharedState size must be 0xE8");

inline void InitDefaultV04SharedState(V04SharedState& s) noexcept {
    s = V04SharedState{};
    s.magic             = V04_MAGIC;
    s.version           = V04_VERSION;
    s.enable            = 0U;
    s.flags             = V04_FLAG_WAVE1_ALL;
    s.difficulty_preset = 3U;
}

struct PendingDamageEvent {
    int32_t   shooter_idx;
    float     damage;
    uintptr_t victim_soldier;
    uintptr_t shooter_soldier;
    uint64_t  tick;
};

} // namespace v04_brain
