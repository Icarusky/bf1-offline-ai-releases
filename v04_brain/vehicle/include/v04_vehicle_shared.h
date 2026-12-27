#pragma once
#include <cstdint>
#include <cstddef>

namespace v04_veh {

constexpr uint32_t V04_VEH_MAGIC   = 0x34305656u; // 'VV04'
constexpr uint32_t V04_VEH_VERSION = 5u;          // v2(0xA0) -> v3(0x100) -> v4(0x140) -> v5_s53(0x160)

// Feature flags (+0x0C): bits 0..4 frozen, bit 5 push (V15a/b), bits 6..9 nerf (V16a/b/c/d), bit 10 arc guard (V17)
constexpr uint32_t V04_VEH_FLAG_TURRET_BURST     = (1u << 0);  // V10a/b/c/d (auto-yields ConceptPitch when bit 8 is set)
constexpr uint32_t V04_VEH_FLAG_TANK_CORNER      = (1u << 1);  // V11 narrow-alley corner slowdown
constexpr uint32_t V04_VEH_FLAG_SELF_REPAIR      = (1u << 2);  // V12 parked self-repair (+ off-graph creep channel 2)
constexpr uint32_t V04_VEH_FLAG_AIR_EXTEND       = (1u << 3);  // V13c aircraft pull-up extend
constexpr uint32_t V04_VEH_FLAG_NO_TANK_BAIL     = (1u << 4);  // V3 tank no-bail (+ 180t 5-obstacle cage clear, NEVER writes +0xD90)
constexpr uint32_t V04_VEH_FLAG_PUSH_OBJECTIVE   = (1u << 5);  // V15a + V15b forced capture-zone push & instant flag switch
constexpr uint32_t V04_VEH_FLAG_NERF_AIM_SPREAD  = (1u << 6);  // V16a + V16b low-freq human aim drift vs infantry (anti-veh preserved)
constexpr uint32_t V04_VEH_FLAG_NERF_ACQUIRE_CD  = (1u << 7);  // V16a + V16c + V16d 3-channel turn cap + switch/acquire cd + range cap
constexpr uint32_t V04_VEH_FLAG_NERF_SPLASH_RATE = (1u << 8);  // V16a + V16d true EIAFire MG burst gate vs infantry
constexpr uint32_t V04_VEH_FLAG_NERF_REPAIR_CAP  = (1u << 9);  // Reserved: combat repair cap extension
constexpr uint32_t V04_VEH_FLAG_TURRET_ARC_GUARD = (1u << 10); // V17 TankHelper_11d620 casemate firing-arc clamp + out-of-arc fire block
constexpr uint32_t V04_VEH_FLAG_DISABLE_AA_FIRE  = (1u << 11); // S6-2: Mute bot firing on stationary AA guns (0 new hooks via V16b+V16d)
constexpr uint32_t V04_VEH_FLAGS_LEGACY_ALL      = 0x5FFu;     // Legacy full bitmask (bits 0..8 + 10)
constexpr uint32_t V04_VEH_FLAGS_S53_MINIMAL     =
    V04_VEH_FLAG_NERF_AIM_SPREAD | V04_VEH_FLAG_NERF_ACQUIRE_CD |
    V04_VEH_FLAG_NERF_SPLASH_RATE | V04_VEH_FLAG_TURRET_ARC_GUARD; // 0x5C0u: S5-3 minimal closure ONLY
constexpr uint32_t V04_VEH_FLAGS_DEFAULT         = V04_VEH_FLAGS_S53_MINIMAL;

constexpr uint32_t  CONCEPT_EIA_REPAIR             = 0x436E6055u;
constexpr uintptr_t V04_RVA_BF1_EXE_BASE           = 0x003F66B0u;
constexpr uintptr_t V04_BF1_FN_SET_DIGITAL_INPUT   = 0x00CD69A0u;
constexpr uintptr_t V04_BF1_SOLDIER_VTABLE         = 0x02C6C608u;
constexpr uintptr_t V04_BF1_SOLDIER_VTABLE_OLD     = 0x02C6F538u;

// dinput8.dll RVAs for V15a / V15b
constexpr uintptr_t V04_RVA_GOAL_ARRAY             = 0x00344940u;
constexpr uintptr_t V04_RVA_GOAL_COUNT             = 0x075EB79Cu;
constexpr uintptr_t V04_RVA_TEAM_GOAL_MASK_FALL    = 0x003463A0u;
constexpr uintptr_t V04_RVA_TEAM1_GOAL_MASK        = 0x003463B0u;
constexpr uintptr_t V04_RVA_TEAM2_GOAL_MASK        = 0x003463B8u;
constexpr uintptr_t V04_RVA_CLIENT_PLAYER_PTRS     = 0x075E3DF0u;
constexpr uintptr_t V04_RVA_BOT_TEAM_ARRAY         = 0x075D3BC0u;
constexpr uintptr_t V04_RVA_CANDIDATE_ARRAY        = 0x078F96E0u;
constexpr uintptr_t V04_RVA_CANDIDATE_COUNT        = 0x075E5820u;
constexpr uintptr_t V04_RVA_FN_IN_CAPTURE_ZONE     = 0x000CD490u;
constexpr uintptr_t V04_RVA_FN_IN_ACTIVE_ZONE      = 0x000B21B0u;
constexpr uintptr_t V04_RVA_FN_CLEAR_VEH_PATH      = 0x00110C20u;

// VehicleState layout offsets (stride 0xDD0)
constexpr size_t V04_VSTATE_STRIDE                 = 0xDD0u;
constexpr size_t V04_VSTATE_OFF_VEH_ENTITY         = 0x008u;
constexpr size_t V04_VSTATE_OFF_DEST_POS           = 0x03Cu;
constexpr size_t V04_VSTATE_OFF_CURRENT_GOAL       = 0xC50u;
constexpr size_t V04_VSTATE_OFF_NEXT_REPATH_TICK   = 0xC60u;
constexpr size_t V04_VSTATE_OFF_ARRIVED_SINCE_TICK = 0xC70u;
constexpr size_t V04_VSTATE_OFF_IS_LIGHT_TRANSPORT = 0xC91u;
constexpr size_t V04_VSTATE_OFF_IS_OVERRIDE        = 0xC92u;
constexpr size_t V04_VSTATE_OFF_OVERRIDE_FLAG2     = 0xC93u;
constexpr size_t V04_VSTATE_OFF_ARRIVED_FLAG       = 0xC94u;
constexpr size_t V04_VSTATE_OFF_GOAL_SUBFLAG       = 0xC98u;
constexpr size_t V04_VSTATE_OFF_ROUTE_EPOCH        = 0xC9Cu;
constexpr size_t V04_VSTATE_OFF_ASYNC_PATH_TASK    = 0xCC0u;
constexpr size_t V04_VSTATE_OFF_WAYPOINTS_BEGIN    = 0xCD0u;
constexpr size_t V04_VSTATE_OFF_WAYPOINTS_END      = 0xCD8u;
constexpr size_t V04_VSTATE_OFF_VEH_MASK           = 0xD00u;
constexpr size_t V04_VSTATE_OFF_MACRO_PROG_TICK    = 0xD58u;
constexpr size_t V04_VSTATE_OFF_TEMP_OBS_BEGIN     = 0xD68u;
constexpr size_t V04_VSTATE_OFF_TEMP_OBS_END       = 0xD70u;
constexpr size_t V04_VSTATE_OFF_FWD_SPEED          = 0xD80u;
constexpr size_t V04_VSTATE_OFF_REV_UNSTUCK_END    = 0xD90u; // Native reverse_unstuck_end_tick (NEVER write from V3!)
constexpr size_t V04_VSTATE_OFF_NOPROG             = V04_VSTATE_OFF_REV_UNSTUCK_END; // Deprecated legacy alias only
constexpr size_t V04_VSTATE_OFF_BLACKLIST_BEGIN    = 0xD98u;
constexpr size_t V04_VSTATE_OFF_BLACKLIST_END      = 0xDA0u;
constexpr size_t V04_VSTATE_OFF_OUTER_FALLBACK     = 0xDB0u;
constexpr size_t V04_VSTATE_OFF_OUT_OF_ACTIVE_ZONE = 0xDB2u;
constexpr size_t V04_VSTATE_OFF_RELAX_CAP_ZONE     = 0xDC9u;

constexpr int MAX_VEH_BOTS     = 256;
constexpr int MAX_WEAPON_SLOTS = 16;

struct V04VehSharedState {
    // =========================================================================
    // [0x00..0x97] Frozen v2 region (152 Bytes, 100% backward compatible)
    // =========================================================================
    uint32_t         magic;                      // +0x00 ('VV04' = 0x34305656)
    uint32_t         version;                    // +0x04 (4u)
    volatile int32_t enable;                     // +0x08 (0=full passthrough, 1=active)
    uint32_t         flags;                      // +0x0C (default 0x1FFu)
    volatile long    active_calls;               // +0x10 (must drain to 0 before FreeLibrary)
    int32_t          turret_burst_fire_ticks;    // +0x14 (default 16, legacy V10)
    int32_t          turret_burst_pause_ticks;   // +0x18 (default 5, legacy V10)
    float            tank_corner_cos_thresh;     // +0x1C (default 0.35f)
    float            repair_start_hp_ratio;      // +0x20 (default 0.78f)
    float            repair_stop_hp_ratio;       // +0x24 (default 0.98f)
    int32_t          repair_safe_delay_ticks;    // +0x28 (default 45)
    float            plane_extend_dist_m;        // +0x2C (default 58.0f)
    uint64_t         turret_fire_calls;          // +0x30
    uint64_t         turret_fire_paused;         // +0x38
    uint64_t         self_repair_calls;          // +0x40
    uint64_t         self_repair_triggered;      // +0x48
    uint64_t         self_repair_hp_reads_ok;    // +0x50
    uint64_t         air_extend_calls;           // +0x58
    uint64_t         tank_corner_calls;          // +0x60
    uint64_t         seh_exceptions;             // +0x68
    float            last_raw_hp;                // +0x70
    uint32_t         pad0;                       // +0x74
    uint64_t         self_repair_braked;         // +0x78
    uint64_t         bail_calls;                 // +0x80
    uint64_t         bail_blocked_tanks;         // +0x88
    uint64_t         bail_allowed_other;         // +0x90

    // =========================================================================
    // [0x98..0xE7] V04-VEH-PUSH-DESIGN tunables (32B) + telemetry (48B)
    // =========================================================================
    float            push_multi_veh_penalty_m;    // +0x98 (default 190.0f)
    float            push_uncaptured_bonus_m;     // +0x9C (default 350.0f)
    float            push_inzone_shift_r_m;       // +0xA0 (default 8.0f)
    float            push_contested_scan_r_m;     // +0xA4 (default 45.0f)
    int32_t          push_reselect_interval_t;    // +0xA8 (default 30)
    int32_t          push_deep_entry_ticks;       // +0xAC (default 18)
    int32_t          push_creep_max_ticks;        // +0xB0 (default 60)
    int32_t          v3_unstuck_clear_cd_ticks;   // +0xB4 (default 180)

    uint64_t         push_goal_overrides;         // +0xB8
    uint64_t         push_premature_stop_cleared; // +0xC0
    uint64_t         push_inzone_ticks;           // +0xC8
    uint64_t         push_flag_transitions;       // +0xD0
    uint64_t         push_offgraph_creeps;        // +0xD8
    uint64_t         v3_obstacle_cage_clears;     // +0xE0

    // =========================================================================
    // [0xE8..0x117] V04-VEH-NERF-DESIGN tunables (48B = 12 x 4B)
    // =========================================================================
    float            nerf_cannon_inf_err_rad;     // +0xE8  (default 0.055f)
    float            nerf_mg_inf_err_rad;         // +0xEC  (default 0.075f)
    float            nerf_anti_veh_err_mult;      // +0xF0  (default 0.22f)
    float            nerf_drift_freq_hz;          // +0xF4  (default 0.65f)
    float            nerf_main_turn_scale;        // +0xF8  (default 0.42f)
    float            nerf_gunner_turn_scale;      // +0xFC  (default 0.50f)
    int32_t          nerf_switch_cd_main_ticks;   // +0x100 (default 36)
    int32_t          nerf_switch_cd_mg_ticks;     // +0x104 (default 30)
    int32_t          nerf_init_acquire_ticks;     // +0x108 (default 15)
    int32_t          nerf_mg_burst_fire_ticks;    // +0x10C (default 14)
    int32_t          nerf_mg_burst_pause_ticks;   // +0x110 (default 8)
    int32_t          nerf_apply_aircraft;         // +0x114 (default 0)

    // =========================================================================
    // [0x118..0x13F] V04-VEH-NERF-DESIGN telemetry (40B = 5 x uint64_t)
    // =========================================================================
    uint64_t         nerf_aim_perturbed_calls;    // +0x118
    uint64_t         nerf_turn_scaled_calls;      // +0x120
    uint64_t         nerf_target_switches;        // +0x128
    uint64_t         nerf_switch_fire_blocked;    // +0x130
    uint64_t         nerf_burst_fire_blocked;     // +0x138

    // =========================================================================
    // [0x140..0x15F] S5-3 minimal vehicle fixes: V17 turret arc + range cap (32B)
    // =========================================================================
    float            nerf_max_inf_dist_m;         // +0x140 (default 135.0f, <=0 disables; anti-veh exempt)
    float            turret_arc_default_deg;      // +0x144 (default 0.0f = auto engine/NameSid; >0 forces +/-deg)
    uint64_t         turret_arc_clamped_calls;    // +0x148
    uint64_t         turret_arc_fire_blocked;     // +0x150
    uint64_t         nerf_range_fire_blocked;     // +0x158
};

static_assert(offsetof(V04VehSharedState, enable)                    == 0x008, "v2 enable");
static_assert(offsetof(V04VehSharedState, flags)                     == 0x00C, "v2 flags");
static_assert(offsetof(V04VehSharedState, active_calls)              == 0x010, "v2 active_calls");
static_assert(offsetof(V04VehSharedState, tank_corner_cos_thresh)    == 0x01C, "v2 tank_corner_cos_thresh");
static_assert(offsetof(V04VehSharedState, plane_extend_dist_m)       == 0x02C, "v2 plane_extend_dist_m");
static_assert(offsetof(V04VehSharedState, turret_fire_calls)         == 0x030, "v2 turret_fire_calls");
static_assert(offsetof(V04VehSharedState, seh_exceptions)            == 0x068, "v2 seh_exceptions");
static_assert(offsetof(V04VehSharedState, last_raw_hp)               == 0x070, "v2 last_raw_hp");
static_assert(offsetof(V04VehSharedState, bail_calls)                == 0x080, "v2 bail_calls");
static_assert(offsetof(V04VehSharedState, bail_allowed_other)        == 0x090, "v2 tail");
static_assert(offsetof(V04VehSharedState, push_multi_veh_penalty_m)  == 0x098, "v3 push tunables");
static_assert(offsetof(V04VehSharedState, push_goal_overrides)       == 0x0B8, "v3 push telemetry");
static_assert(offsetof(V04VehSharedState, v3_obstacle_cage_clears)   == 0x0E0, "v3 push tail");
static_assert(offsetof(V04VehSharedState, nerf_cannon_inf_err_rad)   == 0x0E8, "v4 nerf tunables");
static_assert(offsetof(V04VehSharedState, nerf_switch_cd_main_ticks) == 0x100, "v4 nerf switch cd");
static_assert(offsetof(V04VehSharedState, nerf_apply_aircraft)       == 0x114, "v4 nerf tunable tail");
static_assert(offsetof(V04VehSharedState, nerf_aim_perturbed_calls)  == 0x118, "v4 nerf telemetry");
static_assert(offsetof(V04VehSharedState, nerf_burst_fire_blocked)   == 0x138, "v4 nerf telemetry tail");
static_assert(offsetof(V04VehSharedState, nerf_max_inf_dist_m)       == 0x140, "v5 s53 tunables");
static_assert(offsetof(V04VehSharedState, turret_arc_clamped_calls)  == 0x148, "v5 s53 telemetry");
static_assert(offsetof(V04VehSharedState, nerf_range_fire_blocked)   == 0x158, "v5 s53 tail");
static_assert(sizeof(V04VehSharedState)                              == 0x160, "V04VehSharedState v5 size == 352B");

// =========================================================================
// Trampoline ABI context structs (V16a / V16b / V16c)
// =========================================================================
struct alignas(16) V04RouteANerfCtx {
    float    desired_yaw;     // +0x00 (in/out <-> xmm11)
    float    desired_pitch;   // +0x04 (in/out <-> xmm12)
    float    effective_dt;    // +0x08 (in/out <-> [rbp - 0x58])
    float    horiz_dist_m;    // +0x0C (in     <-  [rbp - 0x70])
    uint8_t  has_target;      // +0x10 (in     <-  [rbp - 0x76])
    uint8_t  fire_primary;    // +0x11 (in/out <-> [rbp - 0x80], EIAFire 0x3caf8530)
    uint8_t  fire_alt;        // +0x12 (in/out <-> [rbp - 0x77], EIAAlt  0x251695e4)
    uint8_t  pad0;            // +0x13
    uint32_t pad1;            // +0x14..+0x17
    uint64_t pad2;            // +0x18..+0x1F (explicit 16B tail pad)
};
static_assert(offsetof(V04RouteANerfCtx, desired_yaw)   == 0x00, "RouteA desired_yaw");
static_assert(offsetof(V04RouteANerfCtx, desired_pitch) == 0x04, "RouteA desired_pitch");
static_assert(offsetof(V04RouteANerfCtx, effective_dt)  == 0x08, "RouteA effective_dt");
static_assert(offsetof(V04RouteANerfCtx, horiz_dist_m)  == 0x0C, "RouteA horiz_dist_m");
static_assert(offsetof(V04RouteANerfCtx, has_target)    == 0x10, "RouteA has_target");
static_assert(offsetof(V04RouteANerfCtx, fire_primary)  == 0x11, "RouteA fire_primary");
static_assert(offsetof(V04RouteANerfCtx, fire_alt)      == 0x12, "RouteA fire_alt");
static_assert(sizeof(V04RouteANerfCtx)                  == 0x20, "RouteA ctx size");

struct alignas(16) V04RouteBAimCtx {
    float    aim_x, aim_y, aim_z; // +0x00..+0x0B (in/out <-> xmm14, xmm15, xmm7)
    float    dist_3d;             // +0x0C        (in     <-  [rbp - 0x08])
    float    muz_x, muz_y, muz_z; // +0x10..+0x1B (in     <-  xmm10, xmm9, xmm11)
    float    dt;                  // +0x1C        (in     <-  [rbp + 0x0c])
    int32_t  seat_idx;            // +0x20        (in     <-  [rbp - 0x58])
    int32_t  slot_idx;            // +0x24        (in     <-  ([rbp - 0x30] - 1) & 0xF)
    int32_t  veh_category;        // +0x28        (in     <-  [rbp + 0x48])
    uint32_t pad0;                // +0x2C..+0x2F
    uint64_t veh_ctx_ptr;         // +0x30..+0x37 (in     <-  [rbp - 0x28] = VehCtx*)
    uint64_t pad1;                // +0x38..+0x3F
};
static_assert(offsetof(V04RouteBAimCtx, aim_x)        == 0x00, "RouteBAim aim_x");
static_assert(offsetof(V04RouteBAimCtx, aim_z)        == 0x08, "RouteBAim aim_z");
static_assert(offsetof(V04RouteBAimCtx, dist_3d)      == 0x0C, "RouteBAim dist_3d");
static_assert(offsetof(V04RouteBAimCtx, muz_x)        == 0x10, "RouteBAim muz_x");
static_assert(offsetof(V04RouteBAimCtx, dt)           == 0x1C, "RouteBAim dt");
static_assert(offsetof(V04RouteBAimCtx, seat_idx)     == 0x20, "RouteBAim seat_idx");
static_assert(offsetof(V04RouteBAimCtx, slot_idx)     == 0x24, "RouteBAim slot_idx");
static_assert(offsetof(V04RouteBAimCtx, veh_category) == 0x28, "RouteBAim veh_category");
static_assert(offsetof(V04RouteBAimCtx, veh_ctx_ptr)  == 0x30, "RouteBAim veh_ctx_ptr");
static_assert(sizeof(V04RouteBAimCtx)                 == 0x40, "RouteBAim ctx size");

struct alignas(16) V04RouteBTurnCtx {
    float   analog_yaw;          // +0x00 (in/out <-> xmm12)
    float   analog_pitch;        // +0x04 (in/out <-> xmm11)
    float   hw_local_yaw;        // +0x08 (in/out <-> [rbp + 0xb8])
    float   hw_local_pitch;      // +0x0C (in/out <-> [rbp + 0xbc])
    float   aim_x, aim_y, aim_z; // +0x10..+0x1B (in/out <-> xmm14, xmm15, xmm7)
    float   dt;                  // +0x1C (in <- [rbp + 0x0c])
    float   muz_x, muz_y, muz_z; // +0x20..+0x2B (in <- [rbp + 0x4b8..0x4c0])
    int32_t seat_idx;            // +0x2C (in <- [rbp - 0x58])
    int32_t veh_category;        // +0x30 (in <- [rbp + 0x48])
    uint8_t uses_auth_view_aim;  // +0x34 (in <- ([rbp + 0x4da] != 0 || [rbp - 0x66] != 0))
    uint8_t pad0[11];            // +0x35..+0x3F
};
static_assert(offsetof(V04RouteBTurnCtx, analog_yaw)         == 0x00, "RouteBTurn analog_yaw");
static_assert(offsetof(V04RouteBTurnCtx, hw_local_yaw)       == 0x08, "RouteBTurn hw_local_yaw");
static_assert(offsetof(V04RouteBTurnCtx, hw_local_pitch)     == 0x0C, "RouteBTurn hw_local_pitch");
static_assert(offsetof(V04RouteBTurnCtx, aim_x)              == 0x10, "RouteBTurn aim_x");
static_assert(offsetof(V04RouteBTurnCtx, dt)                 == 0x1C, "RouteBTurn dt");
static_assert(offsetof(V04RouteBTurnCtx, muz_x)              == 0x20, "RouteBTurn muz_x");
static_assert(offsetof(V04RouteBTurnCtx, seat_idx)           == 0x2C, "RouteBTurn seat_idx");
static_assert(offsetof(V04RouteBTurnCtx, veh_category)       == 0x30, "RouteBTurn veh_category");
static_assert(offsetof(V04RouteBTurnCtx, uses_auth_view_aim) == 0x34, "RouteBTurn uses_auth_view_aim");
static_assert(sizeof(V04RouteBTurnCtx)                       == 0x40, "RouteBTurn ctx size");

// =========================================================================
// Testable pure-logic structs for V15a / V15b
// =========================================================================
struct PushGoalCandidate {
    int32_t   goal_idx = -1;
    uintptr_t cp_ptr = 0;
    float     pos[3] = {0.0f, 0.0f, 0.0f};
    int32_t   owner_team = 0;
    float     cap_progress = 0.0f;
    int32_t   enemy_near = 0;
    int32_t   friendly_veh_count = 0;
    bool      is_squad_order = false;
    bool      is_active = false;
};

struct PushGoalDecision {
    int32_t best_goal = -1;
    bool    should_switch = false;
    bool    is_p0 = false;
    float   best_score = 0.0f;
    float   best_pos[3] = {0.0f, 0.0f, 0.0f};
};

using FnCheckCaptureZone = bool(*)(uintptr_t cp_ptr, const float pos[3], void* user_ctx);
using FnCheckActiveZone  = bool(*)(const float pos[3], int32_t team, void* user_ctx);

struct InZoneGuardInput {
    int32_t   bot_idx = -1;
    int32_t   team = 0;
    int32_t   current_goal = -1;
    uintptr_t cp_ptr = 0;
    float     veh_pos[3] = {0.0f, 0.0f, 0.0f};
    float     flag_pos[3] = {0.0f, 0.0f, 0.0f};
    float     path_end_pos[3] = {0.0f, 0.0f, 0.0f};
    bool      has_path = false;
    bool      has_async_task = false;
    bool      is_light_transport = false;
    bool      outer_fallback = false;
    bool      out_of_active_zone = false;
    bool      arrived_flag = false;
    float     fwd_speed = 0.0f;
    uint64_t  rev_unstuck_end_tick = 0;
    uint64_t  game_tick = 0;
};

struct InZoneGuardResult {
    int32_t action = 1; // 0=RET_ARRIVED_WAIT, 1=RET_FORCE_DRIVE, 2=RET_INZONE_STEADY
    bool    clear_arrived_flag = false;
    bool    set_arrived_flag = false;
    bool    clear_relax_cap_zone = false;
    bool    clear_current_blacklist = false;
    bool    extend_macro_prog_tick = false;
    bool    clear_temp_obstacles = false;
    bool    trigger_repath_now = false;
    bool    truncate_reverse_unstuck = false;
    bool    update_dest_pos = false;
    float   new_dest_pos[3] = {0.0f, 0.0f, 0.0f};
    bool    clear_path_for_shift = false;
    bool    set_arrived_since_tick = false;
};

struct BotBurstState {
    uint64_t last_tick = 0;
    int32_t  phase_ticks = 0;
    bool     in_pause = false;
};

struct BotRepairState {
    uintptr_t entity_ptr = 0;
    float     peak_hp = 0.0f;
    float     last_hp = -1.0f;
    uint64_t  last_damage_tick = 0;
    bool      repairing = false;
};

struct BotPushState {
    int32_t  last_goal = -1;
    uint64_t last_select_tick = 0;
    uint64_t in_zone_since_tick = 0;
    uint64_t last_shift_tick = 0;
    uint64_t empty_path_since_tick = 0;
    uint64_t creep_start_tick = 0;
    uint64_t low_speed_since_tick = 0;
    uint64_t v3_last_cage_clear_tick = 0;
    bool     in_zone = false;
    bool     perim_pinned = false;
    bool     offgraph_creep_active = false;
    float    creep_throttle = 0.0f;
    float    creep_steer = 0.0f;
    float    dist_to_goal = 9999.0f;
    float    last_veh_pos[3] = {0.0f, 0.0f, 0.0f};
    bool     has_last_veh_pos = false;
    float    last_fwd_x = 0.0f;
    float    last_fwd_z = 1.0f;
    int32_t  shift_sector_idx = 0;
    // v4.1 forced reverse unstuck (in_zone == 0)
    bool     force_unstuck_active = false;
    bool     unstuck_anchor_valid = false;
    float    unstuck_anchor_x = 0.0f;
    float    unstuck_anchor_z = 0.0f;
    uint64_t unstuck_anchor_tick = 0;
    uint64_t unstuck_stuck_since_tick = 0;
    uint64_t unstuck_start_tick = 0;
    float    unstuck_origin_x = 0.0f;
    float    unstuck_origin_z = 0.0f;
    float    unstuck_throttle = 0.0f;
    float    unstuck_steer = 0.0f;
    // v4.1 rear hopeless stuck bail (in_zone == 0 && dist_to_goal > 65.0m)
    bool     rear_anchor_valid = false;
    float    rear_anchor_x = 0.0f;
    float    rear_anchor_z = 0.0f;
    uint64_t rear_last_tick = 0;
    uint32_t rear_stuck_ticks = 0;
    bool     allow_stuck_bail = false;
};

struct BotWeaponNerfState {
    uintptr_t last_target_ptr = 0;
    uint64_t  last_seen_tick = 0;
    uint64_t  fire_inhibit_until = 0;
    uint64_t  burst_last_tick = 0;
    int32_t   burst_phase_ticks = 0;
    bool      burst_in_pause = false;
    bool      last_target_is_infantry = true;
    float     last_target_dist_m = 0.0f;
    float     auth_prev_yaw = 0.0f;
    float     auth_prev_pitch = 0.0f;
    bool      auth_has_prev = false;
};

struct TurretArcLimits {
    bool  has_yaw_limit = false;
    float min_yaw_rad = -3.14159265f;
    float max_yaw_rad =  3.14159265f;
    bool  has_pitch_limit = false;
    float min_pitch_rad = -1.5f;
    float max_pitch_rad =  1.5f;
};

struct BotTurretArcState {
    uint64_t out_of_arc_until = 0;
};

class V04VehCore {
public:
    V04VehCore();
    void Reset();
    V04VehSharedState& State() { return state_; }
    const V04VehSharedState& State() const { return state_; }

    int   ShouldAllowTurretFire(int bot_idx, uint64_t game_tick);
    bool  EvaluateSelfRepair(int bot_idx, float hp, float max_hp, uint64_t game_tick);
    bool  EvaluateSelfRepairAbs(int bot_idx, uintptr_t entity_ptr, float hp, uint64_t game_tick);
    float GetTankCornerCos(float orig_cos);
    float GetPlaneExtendDist(float orig_dist);
    int   FilterTankBail(int bot_idx, int exit_reason, int want_bail, int is_non_tank);
    bool  TrySoftClearObstacleCage(int bot_idx, uintptr_t vstate_ptr, uint64_t game_tick);

    // Pure testable V15a / V15b / V12 helpers
    PushGoalDecision EvaluatePushGoal(int bot_idx, int32_t team, int32_t current_goal,
                                      const float veh_pos[3],
                                      const PushGoalCandidate* cands, int count,
                                      uint64_t game_tick);
    InZoneGuardResult EvaluateInZoneGuard(const InZoneGuardInput& in,
                                          FnCheckCaptureZone in_cap_zone,
                                          FnCheckActiveZone in_active_zone,
                                          void* user_ctx);
    bool IsOffgraphCreepActive(int bot_idx) const;
    bool GetOffgraphCreepCmd(int bot_idx, float* out_throttle, float* out_steer) const;
    void SetPushStateForTest(int bot_idx, int32_t goal, bool in_zone, float dist_to_goal);

    // Pure testable V16a / V16b / V16c / V16d core logic
    void ApplyRouteANerfCore(int32_t bot_idx, uintptr_t target_ptr, bool target_is_vehicle,
                             V04RouteANerfCtx* ctx, uint64_t game_tick);
    void ApplyRouteBAimCore(int32_t bot_idx, uintptr_t target_ptr, bool target_is_infantry,
                            V04RouteBAimCtx* ctx, uint64_t game_tick);
    void ScaleRouteBTurnCore(int32_t bot_idx, V04RouteBTurnCtx* ctx);
    int32_t FilterRouteBFireCore(int32_t bot_idx, int32_t seat_idx, int32_t slot_idx,
                                 int32_t veh_category, uintptr_t target_ptr,
                                 bool has_target_ptr, uint64_t game_tick);

    // Pure testable V17 hull-relative firing-arc guard (S5-3) + S6-2 stationary AA mute
    static TurretArcLimits ClassifyVehicleArcFromName(const char* name_sid);
    static bool IsStationaryAAName(const char* name_sid);
    void SetBotStationaryAA(int32_t bot_idx, bool is_aa);
    bool EvaluateHullArcCore(int32_t bot_idx, int32_t seat_idx, const TurretArcLimits& lim,
                             float aim_dx, float aim_dz, float hull_fwd_x, float hull_fwd_z,
                             uint64_t game_tick);
    bool ClampTurretArcIfOutOfArc(int32_t bot_idx, float old_yaw, float* inout_yaw,
                                  uint64_t game_tick);

private:
    void ComputeDriftAngles(int bot_idx, int slot_idx, float sigma_eff,
                            uint64_t game_tick, float& out_dyaw, float& out_dpitch) const;
    void UpdateTargetSwitchAndInhibit(BotWeaponNerfState& ws, uintptr_t cur_ptr,
                                      bool is_infantry, bool is_main_cannon,
                                      int bot_idx, int slot_idx, uint64_t game_tick);
    bool EvaluateMgBurstGate(BotWeaponNerfState& ws, uint64_t game_tick);

    V04VehSharedState  state_;
    BotBurstState      burst_[MAX_VEH_BOTS];
    BotRepairState     repair_[MAX_VEH_BOTS];
    BotPushState       push_[MAX_VEH_BOTS];
    BotWeaponNerfState route_a_nerf_[MAX_VEH_BOTS];
    BotWeaponNerfState weapon_nerf_[MAX_VEH_BOTS][MAX_WEAPON_SLOTS];
    BotTurretArcState  turret_arc_[MAX_VEH_BOTS];
    uint8_t            is_stationary_aa_[MAX_VEH_BOTS];
};

V04VehCore& GetV04VehCore();

} // namespace v04_veh

#ifdef V04_VEH_BUILD_DLL
#define V04_VEH_API extern "C" __declspec(dllexport)
#else
#define V04_VEH_API extern "C"
#endif

// Original 6 C ABI exports (frozen signatures)
V04_VEH_API v04_veh::V04VehSharedState* V04Veh_GetSharedState();
V04_VEH_API int   V04Veh_ShouldAllowTurretFire(int bot_idx, uint64_t game_tick);
V04_VEH_API int   V04Veh_ProcessSelfRepair(int bot_idx, uintptr_t vstate_ptr, uintptr_t entry_input, uintptr_t bf1_exe_base, uint64_t game_tick);
V04_VEH_API float V04Veh_GetTankCornerCos(float orig_cos);
V04_VEH_API float V04Veh_GetPlaneExtendDist(float orig_dist);
V04_VEH_API int   V04Veh_FilterTankBail(int bot_idx, int exit_reason, int want_bail, int is_non_tank, uintptr_t vstate_arr_ptr, uint64_t game_tick);

// New V15a / V15b / V16a-d / V12-creep C ABI exports
V04_VEH_API int32_t V04Veh_SelectPushGoal(int32_t bot_idx, uintptr_t vstate_ptr, const float* veh_pos, float* out_dest_pos, uintptr_t dinput8_base, uint64_t game_tick);
V04_VEH_API int32_t V04Veh_GuardInZonePush(int32_t bot_idx, uintptr_t vstate_ptr, const float* veh_pos, float* inout_dest_pos, uintptr_t dinput8_base, uint64_t game_tick);
V04_VEH_API void    V04Veh_ApplyRouteANerf(int32_t bot_idx, uintptr_t turret_state, v04_veh::V04RouteANerfCtx* ctx, uintptr_t bf1_exe_base, uint64_t game_tick);
V04_VEH_API void    V04Veh_ApplyRouteBAim(int32_t bot_idx, uintptr_t slot_state, v04_veh::V04RouteBAimCtx* ctx, uintptr_t bf1_exe_base, uint64_t game_tick);
V04_VEH_API void    V04Veh_ScaleRouteBTurn(int32_t bot_idx, v04_veh::V04RouteBTurnCtx* ctx);
V04_VEH_API int32_t V04Veh_FilterRouteBFire(int32_t bot_idx, int32_t seat_idx, int32_t slot_idx, int32_t veh_category, uintptr_t slot_state, uint64_t game_tick);
V04_VEH_API int32_t V04Veh_GetOffgraphCreepCmd(int32_t bot_idx, float* out_throttle, float* out_steer);
V04_VEH_API void    V04Veh_ClampTurretArc(uintptr_t veh_entity, uintptr_t turret_comp, float* inout_yaw, float* inout_pitch, int32_t bot_idx, uint64_t game_tick);
