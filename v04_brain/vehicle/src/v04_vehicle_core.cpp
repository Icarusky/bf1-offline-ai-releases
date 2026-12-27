#define NOMINMAX
#include "v04_vehicle_shared.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace v04_veh {

namespace {

constexpr float kPi    = 3.14159265359f;
constexpr float kTwoPi = 6.28318530718f;

struct ActiveCallGuard {
    volatile long* counter;
    explicit ActiveCallGuard(volatile long* c) : counter(c) { InterlockedIncrement(counter); }
    ~ActiveCallGuard() { InterlockedDecrement(counter); }
};

bool IsPlausiblePtr(uintptr_t p) {
    return p >= 0x10000ULL && p < 0x00007FFFFFFFFFFFULL && (p & 0x7ULL) == 0;
}

bool IsPlausibleBytePtr(uintptr_t p) {
    return p >= 0x10000ULL && p < 0x00007FFFFFFFFFFFULL;
}

uint32_t HashU32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

float WrapPi(float a) {
    while (a > kPi)  a -= kTwoPi;
    while (a < -kPi) a += kTwoPi;
    return a;
}

bool SehSafeReadPtr(uintptr_t addr, uintptr_t& out_val) {
    if (!IsPlausiblePtr(addr)) return false;
    __try {
        out_val = *reinterpret_cast<const uintptr_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehSafeReadU8(uintptr_t addr, uint8_t& out_val) {
    if (!IsPlausibleBytePtr(addr)) return false;
    __try {
        out_val = *reinterpret_cast<const uint8_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehSafeReadI32(uintptr_t addr, int32_t& out_val) {
    if (!IsPlausibleBytePtr(addr) || (addr & 0x3ULL) != 0) return false;
    __try {
        out_val = *reinterpret_cast<const int32_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehSafeReadU32(uintptr_t addr, uint32_t& out_val) {
    if (!IsPlausibleBytePtr(addr) || (addr & 0x3ULL) != 0) return false;
    __try {
        out_val = *reinterpret_cast<const uint32_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehSafeReadU64(uintptr_t addr, uint64_t& out_val) {
    if (!IsPlausiblePtr(addr)) return false;
    __try {
        out_val = *reinterpret_cast<const uint64_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehSafeReadF32(uintptr_t addr, float& out_val) {
    if (!IsPlausibleBytePtr(addr) || (addr & 0x3ULL) != 0) return false;
    __try {
        float v = *reinterpret_cast<const float*>(addr);
        if (!std::isfinite(v)) return false;
        out_val = v;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

using FnGetHealthVtable  = float(__fastcall*)(uintptr_t health_comp);
using FnSetDigitalInput  = void(__fastcall*)(uintptr_t entry_input, uint32_t concept_hash, uint8_t value);
using FnInCaptureZoneRaw = uint8_t(__fastcall*)(uintptr_t cp_ptr, const float* pos);
using FnInActiveZoneRaw  = uint8_t(__fastcall*)(const float* pos, int32_t team);
using FnClearVehPathRaw  = void(__fastcall*)(int32_t bot_idx);

bool SehReadVehicleHpFromVehicleState(uintptr_t vstate_ptr, uintptr_t& out_veh_ent, float& out_hp) {
    if (!IsPlausiblePtr(vstate_ptr)) return false;
    __try {
        uintptr_t veh_ent = *reinterpret_cast<const uintptr_t*>(vstate_ptr + V04_VSTATE_OFF_VEH_ENTITY);
        if (!IsPlausiblePtr(veh_ent)) return false;
        uintptr_t hp_comp = *reinterpret_cast<const uintptr_t*>(veh_ent + 0x210);
        if (!IsPlausiblePtr(hp_comp)) return false;
        uintptr_t vtbl = *reinterpret_cast<const uintptr_t*>(hp_comp);
        if (!IsPlausiblePtr(vtbl)) return false;
        uintptr_t fn_addr = *reinterpret_cast<const uintptr_t*>(vtbl + 0xF0);
        if (fn_addr < 0x10000ULL || fn_addr >= 0x00007FFFFFFFFFFFULL) return false;
        auto fn_get_hp = reinterpret_cast<FnGetHealthVtable>(fn_addr);
        float hp = fn_get_hp(hp_comp);
        if (!std::isfinite(hp) || hp <= 0.0f || hp > 50000.0f) return false;
        out_veh_ent = veh_ent;
        out_hp = hp;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehSendRepairDigital(uintptr_t entry_input, uintptr_t bf1_exe_base) {
    if (!IsPlausiblePtr(entry_input) || !IsPlausiblePtr(bf1_exe_base)) return false;
    __try {
        auto fn = reinterpret_cast<FnSetDigitalInput>(bf1_exe_base + V04_BF1_FN_SET_DIGITAL_INPUT);
        fn(entry_input, CONCEPT_EIA_REPAIR, 1u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehCallInCaptureZone(uintptr_t dinput8_base, uintptr_t cp_ptr, const float pos[3]) {
    if (!IsPlausiblePtr(dinput8_base) || !IsPlausiblePtr(cp_ptr) || pos == nullptr) return false;
    __try {
        auto fn = reinterpret_cast<FnInCaptureZoneRaw>(dinput8_base + V04_RVA_FN_IN_CAPTURE_ZONE);
        return fn(cp_ptr, pos) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehCallInActiveZone(uintptr_t dinput8_base, const float pos[3], int32_t team) {
    if (!IsPlausiblePtr(dinput8_base) || pos == nullptr) return true;
    __try {
        auto fn = reinterpret_cast<FnInActiveZoneRaw>(dinput8_base + V04_RVA_FN_IN_ACTIVE_ZONE);
        return fn(pos, team) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

void SehCallClearVehPath(uintptr_t dinput8_base, int32_t bot_idx) {
    if (!IsPlausiblePtr(dinput8_base)) return;
    __try {
        auto fn = reinterpret_cast<FnClearVehPathRaw>(dinput8_base + V04_RVA_FN_CLEAR_VEH_PATH);
        fn(bot_idx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool LiveCheckCaptureZoneCb(uintptr_t cp_ptr, const float pos[3], void* user_ctx) {
    uintptr_t dinput8_base = reinterpret_cast<uintptr_t>(user_ctx);
    return SehCallInCaptureZone(dinput8_base, cp_ptr, pos);
}

bool LiveCheckActiveZoneCb(const float pos[3], int32_t team, void* user_ctx) {
    uintptr_t dinput8_base = reinterpret_cast<uintptr_t>(user_ctx);
    return SehCallInActiveZone(dinput8_base, pos, team);
}

bool ClassifyTargetIsInfantry(uintptr_t target_ptr, uintptr_t bf1_exe_base, bool& out_seh_hit) {
    out_seh_hit = false;
    if (target_ptr == 0 || bf1_exe_base == 0) {
        return true;
    }
    uintptr_t vt = 0;
    if (!SehSafeReadPtr(target_ptr, vt)) {
        out_seh_hit = true;
        return true; // Safe fallback: treat as infantry
    }
    return (vt == bf1_exe_base + V04_BF1_SOLDIER_VTABLE ||
            vt == bf1_exe_base + V04_BF1_SOLDIER_VTABLE_OLD);
}

void ClearBlacklistSlot(uintptr_t vstate_ptr, int32_t goal_idx) {
    if (goal_idx < 0 || !IsPlausiblePtr(vstate_ptr)) return;
    uintptr_t bl_begin = 0;
    uintptr_t bl_end = 0;
    if (!SehSafeReadPtr(vstate_ptr + V04_VSTATE_OFF_BLACKLIST_BEGIN, bl_begin) ||
        !SehSafeReadPtr(vstate_ptr + V04_VSTATE_OFF_BLACKLIST_END, bl_end)) {
        return;
    }
    if (!IsPlausiblePtr(bl_begin) || bl_end <= bl_begin) return;
    const size_t count = static_cast<size_t>(bl_end - bl_begin) / sizeof(uint64_t);
    if (static_cast<size_t>(goal_idx) < count) {
        auto* arr = reinterpret_cast<uint64_t*>(bl_begin);
        arr[goal_idx] = 0ULL;
    }
}

int32_t ReadBotTeamLive(uintptr_t dinput8_base, int32_t bot_idx) {
    if (!IsPlausiblePtr(dinput8_base) || bot_idx < 0 || bot_idx >= MAX_VEH_BOTS) return 0;
    uintptr_t cp_ptr = 0;
    if (SehSafeReadPtr(dinput8_base + V04_RVA_CLIENT_PLAYER_PTRS + static_cast<size_t>(bot_idx) * 8u, cp_ptr) &&
        IsPlausiblePtr(cp_ptr)) {
        int32_t team = 0;
        if (SehSafeReadI32(cp_ptr + 0x1C34u, team) && (team == 1 || team == 2)) {
            return team;
        }
    }
    int32_t arr_team = 0;
    if (SehSafeReadI32(dinput8_base + V04_RVA_BOT_TEAM_ARRAY + static_cast<size_t>(bot_idx) * 4u, arr_team) &&
        (arr_team == 1 || arr_team == 2)) {
        return arr_team;
    }
    return 0;
}

} // namespace

V04VehCore::V04VehCore() {
    Reset();
}

void V04VehCore::Reset() {
    std::memset(&state_, 0, sizeof(state_));
    std::memset(is_stationary_aa_, 0, sizeof(is_stationary_aa_));
    state_.magic   = V04_VEH_MAGIC;
    state_.version = V04_VEH_VERSION;
    state_.enable  = 0;
    state_.flags   = V04_VEH_FLAGS_DEFAULT;

    // v2 defaults
    state_.turret_burst_fire_ticks  = 16;
    state_.turret_burst_pause_ticks = 5;
    state_.tank_corner_cos_thresh   = 0.35f;
    state_.repair_start_hp_ratio    = 0.78f;
    state_.repair_stop_hp_ratio     = 0.98f;
    state_.repair_safe_delay_ticks  = 45;
    state_.plane_extend_dist_m      = 58.0f;

    // v3 push defaults
    state_.push_multi_veh_penalty_m  = 190.0f;
    state_.push_uncaptured_bonus_m   = 350.0f;
    state_.push_inzone_shift_r_m     = 8.0f;
    state_.push_contested_scan_r_m   = 45.0f;
    state_.push_reselect_interval_t  = 30;
    state_.push_deep_entry_ticks     = 18;
    state_.push_creep_max_ticks      = 60;
    state_.v3_unstuck_clear_cd_ticks = 180;

    // v4 nerf defaults (live-verified S5-3 values: accurate main cannon, human-like MG/gunners, 135m anti-inf cap)
    state_.nerf_cannon_inf_err_rad   = 0.005f;
    state_.nerf_mg_inf_err_rad       = 0.028f;
    state_.nerf_anti_veh_err_mult    = 0.22f;
    state_.nerf_drift_freq_hz        = 0.65f;
    state_.nerf_main_turn_scale      = 0.85f;
    state_.nerf_gunner_turn_scale    = 0.42f;
    state_.nerf_switch_cd_main_ticks = 6;
    state_.nerf_switch_cd_mg_ticks   = 16;
    state_.nerf_init_acquire_ticks   = 3;
    state_.nerf_mg_burst_fire_ticks  = 18;
    state_.nerf_mg_burst_pause_ticks = 8;
    state_.nerf_apply_aircraft       = 0;

    // v5 S5-3 minimal vehicle fixes defaults
    state_.nerf_max_inf_dist_m       = 135.0f;
    state_.turret_arc_default_deg    = 0.0f;

    for (int i = 0; i < MAX_VEH_BOTS; ++i) {
        burst_[i]        = BotBurstState{};
        repair_[i]       = BotRepairState{};
        push_[i]         = BotPushState{};
        route_a_nerf_[i] = BotWeaponNerfState{};
        turret_arc_[i]   = BotTurretArcState{};
        for (int s = 0; s < MAX_WEAPON_SLOTS; ++s) {
            weapon_nerf_[i][s] = BotWeaponNerfState{};
        }
    }
}

int V04VehCore::ShouldAllowTurretFire(int bot_idx, uint64_t game_tick) {
    ++state_.turret_fire_calls;
    if (state_.enable == 0 || (state_.flags & V04_VEH_FLAG_TURRET_BURST) == 0) {
        return 1;
    }
    // Auto-yield ConceptPitch when true EIAFire burst gate (bit 8) is active
    if ((state_.flags & V04_VEH_FLAG_NERF_SPLASH_RATE) != 0) {
        return 1;
    }
    if (bot_idx < 0 || bot_idx >= MAX_VEH_BOTS) {
        return 1;
    }
    const int fire_t = std::max(1, state_.turret_burst_fire_ticks);
    const int pause_t = std::max(0, state_.turret_burst_pause_ticks);
    if (pause_t == 0) return 1;

    BotBurstState& bs = burst_[bot_idx];
    if (bs.last_tick != 0 && game_tick > bs.last_tick + 30) {
        bs.phase_ticks = 0;
        bs.in_pause = false;
    }
    if (game_tick != bs.last_tick) {
        bs.last_tick = game_tick;
        ++bs.phase_ticks;
        if (!bs.in_pause && bs.phase_ticks > fire_t) {
            bs.in_pause = true;
            bs.phase_ticks = 1;
        } else if (bs.in_pause && bs.phase_ticks > pause_t) {
            bs.in_pause = false;
            bs.phase_ticks = 1;
        }
    }
    if (bs.in_pause) {
        ++state_.turret_fire_paused;
        return 0;
    }
    return 1;
}

bool V04VehCore::EvaluateSelfRepairAbs(int bot_idx, uintptr_t entity_ptr, float hp, uint64_t game_tick) {
    if (bot_idx < 0 || bot_idx >= MAX_VEH_BOTS || entity_ptr == 0 || hp <= 0.0f) {
        return false;
    }
    BotRepairState& rs = repair_[bot_idx];
    if (rs.entity_ptr != entity_ptr) {
        rs = BotRepairState{};
        rs.entity_ptr = entity_ptr;
        rs.peak_hp = hp;
        rs.last_hp = hp;
    } else if (hp > rs.peak_hp) {
        rs.peak_hp = hp;
    }
    return EvaluateSelfRepair(bot_idx, hp, rs.peak_hp, game_tick);
}

bool V04VehCore::EvaluateSelfRepair(int bot_idx, float hp, float max_hp, uint64_t game_tick) {
    if (state_.enable == 0 || (state_.flags & V04_VEH_FLAG_SELF_REPAIR) == 0) {
        return false;
    }
    if (bot_idx < 0 || bot_idx >= MAX_VEH_BOTS || max_hp <= 1.0f || hp <= 0.0f) {
        return false;
    }
    BotRepairState& rs = repair_[bot_idx];
    const float ratio = hp / max_hp;
    if (rs.last_hp > 0.0f && hp + 0.5f < rs.last_hp) {
        rs.last_damage_tick = game_tick;
        rs.repairing = false;
    }
    rs.last_hp = hp;

    // V12 + V15 push synergy: suppress outside-zone mid-push handbrake repair within 40m unless critical HP <= 38%
    if ((state_.flags & V04_VEH_FLAG_PUSH_OBJECTIVE) != 0) {
        const BotPushState& ps = push_[bot_idx];
        if (ps.last_goal >= 0 && !ps.in_zone && ps.dist_to_goal < 40.0f && ratio > 0.38f) {
            rs.repairing = false;
            return false;
        }
    }

    if (ratio >= state_.repair_stop_hp_ratio) {
        rs.repairing = false;
        return false;
    }
    const uint64_t safe_delay = static_cast<uint64_t>(
        (ratio < 0.45f) ? std::max(15, state_.repair_safe_delay_ticks / 2)
                        : std::max(0, state_.repair_safe_delay_ticks));
    if (rs.last_damage_tick != 0 && game_tick < rs.last_damage_tick + safe_delay) {
        rs.repairing = false;
        return false;
    }
    if (ratio <= state_.repair_start_hp_ratio) {
        rs.repairing = true;
    }
    return rs.repairing;
}

float V04VehCore::GetTankCornerCos(float orig_cos) {
    ++state_.tank_corner_calls;
    if (state_.enable == 0 || (state_.flags & V04_VEH_FLAG_TANK_CORNER) == 0) {
        return orig_cos;
    }
    float v = state_.tank_corner_cos_thresh;
    return (std::isfinite(v) && v >= 0.05f && v <= 0.95f) ? v : orig_cos;
}

float V04VehCore::GetPlaneExtendDist(float orig_dist) {
    ++state_.air_extend_calls;
    if (state_.enable == 0 || (state_.flags & V04_VEH_FLAG_AIR_EXTEND) == 0) {
        return orig_dist;
    }
    float v = state_.plane_extend_dist_m;
    return (std::isfinite(v) && v >= 20.0f && v <= 400.0f) ? v : orig_dist;
}

int V04VehCore::FilterTankBail(int bot_idx, int exit_reason, int want_bail, int is_non_tank) {
    if (exit_reason == 0 && want_bail == 0) {
        return 1; // Not trying to bail
    }
    ++state_.bail_calls;
    if (state_.enable == 0 || (state_.flags & V04_VEH_FLAG_NO_TANK_BAIL) == 0) {
        return 1; // Passthrough
    }
    if (is_non_tank != 0) {
        ++state_.bail_allowed_other;
        return 1; // Allow transports, boats, aircraft, stationary weapons
    }
    if (bot_idx >= 0 && bot_idx < MAX_VEH_BOTS) {
        BotPushState& ps = push_[bot_idx];
        if (ps.allow_stuck_bail && !ps.in_zone && ps.dist_to_goal > 55.0f) {
            ++state_.bail_allowed_other;
            ps = BotPushState{};
            return 1; // Allow hopelessly rear-stuck tank to bail & recycle vehicle slot
        }
    }
    ++state_.bail_blocked_tanks;
    return 0; // Block combat tank bailout
}

bool V04VehCore::TrySoftClearObstacleCage(int bot_idx, uintptr_t vstate_ptr, uint64_t game_tick) {
    if (bot_idx < 0 || bot_idx >= MAX_VEH_BOTS || !IsPlausiblePtr(vstate_ptr)) {
        return false;
    }
    uint64_t rev_unstuck_end = 0;
    uintptr_t async_task = 0;
    if (!SehSafeReadU64(vstate_ptr + V04_VSTATE_OFF_REV_UNSTUCK_END, rev_unstuck_end) ||
        !SehSafeReadPtr(vstate_ptr + V04_VSTATE_OFF_ASYNC_PATH_TASK, async_task)) {
        return false;
    }
    // Strictly respect native reverse_unstuck_end_tick (+0xD90) and in-flight async path task (+0xCC0)
    if (game_tick < rev_unstuck_end || async_task != 0) {
        return false;
    }
    const uint64_t cd = static_cast<uint64_t>(std::max(1, state_.v3_unstuck_clear_cd_ticks));
    BotPushState& ps = push_[bot_idx];
    if (ps.v3_last_cage_clear_tick != 0 && game_tick < ps.v3_last_cage_clear_tick + cd) {
        return false;
    }

    uintptr_t obs_begin = 0;
    if (!SehSafeReadPtr(vstate_ptr + V04_VSTATE_OFF_TEMP_OBS_BEGIN, obs_begin)) {
        return false;
    }
    *reinterpret_cast<uintptr_t*>(vstate_ptr + V04_VSTATE_OFF_TEMP_OBS_END) = obs_begin;

    uint64_t next_repath = 0;
    if (SehSafeReadU64(vstate_ptr + V04_VSTATE_OFF_NEXT_REPATH_TICK, next_repath) &&
        next_repath > game_tick + 5ULL) {
        *reinterpret_cast<uint64_t*>(vstate_ptr + V04_VSTATE_OFF_NEXT_REPATH_TICK) = game_tick + 2ULL;
    }

    ps.v3_last_cage_clear_tick = game_tick;
    ++state_.v3_obstacle_cage_clears;
    return true;
}

PushGoalDecision V04VehCore::EvaluatePushGoal(int bot_idx, int32_t team, int32_t current_goal,
                                              const float veh_pos[3],
                                              const PushGoalCandidate* cands, int count,
                                              uint64_t game_tick) {
    PushGoalDecision out{};
    if (bot_idx < 0 || bot_idx >= MAX_VEH_BOTS || veh_pos == nullptr || cands == nullptr || count <= 0) {
        return out;
    }
    if (state_.enable == 0 || (state_.flags & V04_VEH_FLAG_PUSH_OBJECTIVE) == 0) {
        return out;
    }

    bool any_p0 = false;
    for (int i = 0; i < count; ++i) {
        const PushGoalCandidate& c = cands[i];
        if (!c.is_active || c.cp_ptr == 0) continue;
        const bool is_uncaptured = (c.owner_team != team);
        const bool is_contested  = (c.owner_team == team) && (c.cap_progress < 99.9f || c.enemy_near >= 1);
        if (is_uncaptured || is_contested) {
            any_p0 = true;
            break;
        }
    }

    const float multi_pen = std::isfinite(state_.push_multi_veh_penalty_m) ? state_.push_multi_veh_penalty_m : 190.0f;
    const float uncap_bon = std::isfinite(state_.push_uncaptured_bonus_m) ? state_.push_uncaptured_bonus_m : 350.0f;

    int best_idx = -1;
    float best_score = 1e30f;
    int cur_cand_idx = -1;
    float cur_score = 1e30f;

    for (int i = 0; i < count; ++i) {
        const PushGoalCandidate& c = cands[i];
        if (!c.is_active || c.cp_ptr == 0) continue;
        const bool is_uncaptured = (c.owner_team != team);
        const bool is_contested  = (c.owner_team == team) && (c.cap_progress < 99.9f || c.enemy_near >= 1);
        const bool is_p0 = is_uncaptured || is_contested;
        if (any_p0 && !is_p0) continue;

        const float dx = c.pos[0] - veh_pos[0];
        const float dz = c.pos[2] - veh_pos[2];
        const float dist2d = std::hypot(dx, dz);
        const float score = dist2d
            + static_cast<float>(std::max(0, c.friendly_veh_count)) * multi_pen
            - (is_uncaptured ? uncap_bon : 0.0f)
            - (is_contested ? 220.0f : 0.0f)
            - (c.goal_idx == current_goal ? 60.0f : 0.0f)
            - (c.is_squad_order ? 80.0f : 0.0f);

        if (c.goal_idx == current_goal) {
            cur_cand_idx = i;
            cur_score = score;
        }
        if (score < best_score) {
            best_score = score;
            best_idx = i;
        }
    }

    if (best_idx < 0) {
        return out;
    }

    BotPushState& ps = push_[bot_idx];
    const PushGoalCandidate& best_c = cands[best_idx];
    out.is_p0 = any_p0;

    if (cur_cand_idx < 0) {
        // Current goal is invalid or no longer in P0 (e.g. just reached 100% safe): 0-tick switch!
        out.best_goal = best_c.goal_idx;
        out.best_score = best_score;
        out.should_switch = true;
        out.best_pos[0] = best_c.pos[0];
        out.best_pos[1] = best_c.pos[1];
        out.best_pos[2] = best_c.pos[2];
    } else if (best_c.goal_idx != current_goal) {
        const uint64_t interval = static_cast<uint64_t>(std::max(1, state_.push_reselect_interval_t));
        const bool throttle_ok = (ps.last_select_tick == 0 || game_tick >= ps.last_select_tick + interval);
        if (!ps.in_zone && throttle_ok && (cur_score - best_score) > 35.0f) {
            out.best_goal = best_c.goal_idx;
            out.best_score = best_score;
            out.should_switch = true;
            out.best_pos[0] = best_c.pos[0];
            out.best_pos[1] = best_c.pos[1];
            out.best_pos[2] = best_c.pos[2];
        } else {
            const PushGoalCandidate& cur_c = cands[cur_cand_idx];
            out.best_goal = cur_c.goal_idx;
            out.best_score = cur_score;
            out.should_switch = false;
            out.best_pos[0] = cur_c.pos[0];
            out.best_pos[1] = cur_c.pos[1];
            out.best_pos[2] = cur_c.pos[2];
        }
    } else {
        out.best_goal = best_c.goal_idx;
        out.best_score = best_score;
        out.should_switch = false;
        out.best_pos[0] = best_c.pos[0];
        out.best_pos[1] = best_c.pos[1];
        out.best_pos[2] = best_c.pos[2];
    }

    if (out.should_switch) {
        if (current_goal >= 0 && current_goal != out.best_goal) {
            ++state_.push_flag_transitions;
        }
        ps.last_select_tick = game_tick;
        ps.perim_pinned = false;
        ps.creep_start_tick = 0;
        ps.low_speed_since_tick = 0;
        ps.empty_path_since_tick = 0;
        ps.offgraph_creep_active = false;
    }
    ps.last_goal = out.best_goal;
    ps.dist_to_goal = std::hypot(out.best_pos[0] - veh_pos[0], out.best_pos[2] - veh_pos[2]);
    ++state_.push_goal_overrides;
    return out;
}

InZoneGuardResult V04VehCore::EvaluateInZoneGuard(const InZoneGuardInput& in,
                                                  FnCheckCaptureZone in_cap_zone,
                                                  FnCheckActiveZone in_active_zone,
                                                  void* user_ctx) {
    InZoneGuardResult res{};
    if (in.bot_idx < 0 || in.bot_idx >= MAX_VEH_BOTS ||
        state_.enable == 0 || (state_.flags & V04_VEH_FLAG_PUSH_OBJECTIVE) == 0) {
        res.action = in.arrived_flag ? 0 : 1;
        return res;
    }

    BotPushState& ps = push_[in.bot_idx];
    ps.last_goal = in.current_goal;
    ps.dist_to_goal = std::hypot(in.flag_pos[0] - in.veh_pos[0], in.flag_pos[2] - in.veh_pos[2]);

    // Update vehicle heading estimate from displacement (fallback toward flag)
    if (ps.has_last_veh_pos) {
        const float mvx = in.veh_pos[0] - ps.last_veh_pos[0];
        const float mvz = in.veh_pos[2] - ps.last_veh_pos[2];
        const float mvd = std::hypot(mvx, mvz);
        if (mvd >= 0.05f) {
            ps.last_fwd_x = mvx / mvd;
            ps.last_fwd_z = mvz / mvd;
        }
    } else if (ps.dist_to_goal > 0.1f) {
        ps.last_fwd_x = (in.flag_pos[0] - in.veh_pos[0]) / ps.dist_to_goal;
        ps.last_fwd_z = (in.flag_pos[2] - in.veh_pos[2]) / ps.dist_to_goal;
    }
    ps.last_veh_pos[0] = in.veh_pos[0];
    ps.last_veh_pos[1] = in.veh_pos[1];
    ps.last_veh_pos[2] = in.veh_pos[2];
    ps.has_last_veh_pos = true;

    // Never interfere with out-of-bounds retreat ([+0xdb2] != 0)
    if (in.out_of_active_zone) {
        ps.in_zone = false;
        ps.offgraph_creep_active = false;
        ps.force_unstuck_active = false;
        ps.unstuck_anchor_valid = false;
        ps.unstuck_anchor_tick = 0;
        ps.unstuck_stuck_since_tick = 0;
        ps.unstuck_start_tick = 0;
        ps.rear_stuck_ticks = 0;
        ps.allow_stuck_bail = false;
        ps.rear_anchor_valid = false;
        ps.rear_last_tick = 0;
        res.action = in.arrived_flag ? 0 : 1;
        return res;
    }

    const bool in_zone = (in.cp_ptr != 0 && in_cap_zone != nullptr)
        ? in_cap_zone(in.cp_ptr, in.veh_pos, user_ctx)
        : false;
    ps.in_zone = in_zone;

    if (!in_zone) {
        // Stage II: Outside capture zone — prohibit premature stop, relax-zone, and 20s slow blacklist
        ps.in_zone_since_tick = 0;
        res.clear_arrived_flag = true;
        if (in.arrived_flag) {
            ++state_.push_premature_stop_cleared;
        }
        res.clear_relax_cap_zone = true;
        res.clear_current_blacklist = true;
        res.extend_macro_prog_tick = true;

        // v4.1: Displacement stuck tracking -> alternating forced reverse/forward unstuck
        if (!ps.force_unstuck_active) {
            if (!ps.unstuck_anchor_valid || in.game_tick < ps.unstuck_stuck_since_tick) {
                ps.unstuck_anchor_valid = true;
                ps.unstuck_anchor_x = in.veh_pos[0];
                ps.unstuck_anchor_z = in.veh_pos[2];
                ps.unstuck_anchor_tick = in.game_tick;
                ps.unstuck_stuck_since_tick = in.game_tick;
            } else {
                const float disp = std::hypot(in.veh_pos[0] - ps.unstuck_anchor_x,
                                              in.veh_pos[2] - ps.unstuck_anchor_z);
                if (disp >= 2.5f) {
                    ps.unstuck_anchor_x = in.veh_pos[0];
                    ps.unstuck_anchor_z = in.veh_pos[2];
                    ps.unstuck_anchor_tick = in.game_tick;
                    ps.unstuck_stuck_since_tick = in.game_tick;
                } else {
                    if (in.game_tick >= ps.unstuck_anchor_tick + 30ULL) {
                        ps.unstuck_anchor_tick = in.game_tick;
                    }
                    if (in.game_tick >= ps.unstuck_stuck_since_tick + 90ULL) {
                        ps.force_unstuck_active = true;
                        ps.unstuck_start_tick = in.game_tick;
                        ps.unstuck_origin_x = in.veh_pos[0];
                        ps.unstuck_origin_z = in.veh_pos[2];
                    }
                }
            }
        }
        if (ps.force_unstuck_active) {
            const float escape_dist = std::hypot(in.veh_pos[0] - ps.unstuck_origin_x,
                                                 in.veh_pos[2] - ps.unstuck_origin_z);
            if (escape_dist >= 4.0f) {
                ps.force_unstuck_active = false;
                ps.unstuck_anchor_valid = true;
                ps.unstuck_anchor_x = in.veh_pos[0];
                ps.unstuck_anchor_z = in.veh_pos[2];
                ps.unstuck_anchor_tick = in.game_tick;
                ps.unstuck_stuck_since_tick = in.game_tick;
                ps.unstuck_start_tick = 0;
            } else {
                const uint64_t elapsed = (in.game_tick >= ps.unstuck_start_tick)
                    ? (in.game_tick - ps.unstuck_start_tick) : 0ULL;
                const uint64_t cycle = elapsed / 150ULL;
                const uint64_t phase_tick = elapsed % 150ULL;
                if (phase_tick < 75ULL) {
                    ps.unstuck_throttle = -0.85f;
                    ps.unstuck_steer    = ((cycle & 1ULL) != 0ULL) ? 1.0f : -1.0f;
                } else {
                    ps.unstuck_throttle = 0.80f;
                    ps.unstuck_steer    = ((cycle & 1ULL) != 0ULL) ? -0.75f : 0.75f;
                }
            }
        }

        // v4.1: Macro rear-stuck tracking -> allow bailout only when dist_to_goal > 65m for >= 1050t (35s)
        if (ps.dist_to_goal <= 55.0f) {
            ps.rear_stuck_ticks = 0;
            ps.allow_stuck_bail = false;
            ps.rear_anchor_valid = false;
            ps.rear_last_tick = 0;
        } else if (!ps.rear_anchor_valid || in.game_tick < ps.rear_last_tick) {
            if (ps.dist_to_goal > 65.0f) {
                ps.rear_anchor_valid = true;
                ps.rear_anchor_x = in.veh_pos[0];
                ps.rear_anchor_z = in.veh_pos[2];
                ps.rear_last_tick = in.game_tick;
                ps.rear_stuck_ticks = 0;
                ps.allow_stuck_bail = false;
            } else {
                ps.rear_anchor_valid = false;
                ps.rear_last_tick = in.game_tick;
            }
        } else {
            const float rear_disp = std::hypot(in.veh_pos[0] - ps.rear_anchor_x,
                                               in.veh_pos[2] - ps.rear_anchor_z);
            if (rear_disp >= 5.0f) {
                ps.rear_stuck_ticks = 0;
                ps.allow_stuck_bail = false;
                ps.rear_anchor_x = in.veh_pos[0];
                ps.rear_anchor_z = in.veh_pos[2];
                ps.rear_last_tick = in.game_tick;
            } else if (ps.dist_to_goal > 65.0f && rear_disp < 4.5f) {
                const uint64_t dt = in.game_tick - ps.rear_last_tick;
                ps.rear_last_tick = in.game_tick;
                if (dt > 0ULL) {
                    const uint32_t add = static_cast<uint32_t>(std::min<uint64_t>(dt, 120ULL));
                    ps.rear_stuck_ticks = std::min<uint32_t>(ps.rear_stuck_ticks + add, 1000000u);
                    if (ps.rear_stuck_ticks >= 1050u) {
                        ps.allow_stuck_bail = true;
                    }
                }
            } else {
                ps.rear_last_tick = in.game_tick;
            }
        }

        // 1) Trench / shallow-water off-graph empty path self-rescue
        if (!in.has_path && !in.has_async_task) {
            if (ps.empty_path_since_tick == 0) {
                ps.empty_path_since_tick = in.game_tick;
            }
            const uint64_t empty_age = (in.game_tick >= ps.empty_path_since_tick)
                ? (in.game_tick - ps.empty_path_since_tick) : 0ULL;
            const uint64_t creep_max = static_cast<uint64_t>(std::max(15, state_.push_creep_max_ticks));
            if (empty_age == 45ULL) {
                res.clear_temp_obstacles = true;
                res.trigger_repath_now = true;
            }
            if (empty_age >= 60ULL && empty_age <= 60ULL + creep_max) {
                ps.offgraph_creep_active = true;
                ps.creep_throttle = 0.60f;
                ps.creep_steer = 0.25f * std::sin(static_cast<float>(empty_age) * 0.2f);
            } else if (empty_age > 60ULL + creep_max) {
                ps.offgraph_creep_active = false;
                ps.empty_path_since_tick = in.game_tick;
            }
            res.action = 1;
            return res;
        }

        ps.empty_path_since_tick = 0;

        // 2) Outer fallback node ([+0xdb0] != 0) near path end (< 4.0m): max 60t creep-in, else perim_pinned
        if (in.outer_fallback) {
            const float dist_end = std::hypot(in.path_end_pos[0] - in.veh_pos[0],
                                              in.path_end_pos[2] - in.veh_pos[2]);
            if (dist_end < 4.0f) {
                if (ps.perim_pinned) {
                    ps.offgraph_creep_active = false;
                    res.clear_arrived_flag = false;
                    res.set_arrived_flag = true;
                    res.action = 2; // Hold perimeter fire without blacklisting or ramming wall
                    return res;
                }
                if (ps.creep_start_tick == 0) {
                    ps.creep_start_tick = in.game_tick;
                }
                if (std::fabs(in.fwd_speed) < 0.25f) {
                    if (ps.low_speed_since_tick == 0) {
                        ps.low_speed_since_tick = in.game_tick;
                    }
                    if (in.game_tick >= ps.low_speed_since_tick + 30ULL) {
                        ps.perim_pinned = true;
                        ps.offgraph_creep_active = false;
                        res.clear_arrived_flag = false;
                        res.set_arrived_flag = true;
                        res.action = 2;
                        return res;
                    }
                } else {
                    ps.low_speed_since_tick = 0;
                }
                const uint64_t creep_max = static_cast<uint64_t>(std::max(15, state_.push_creep_max_ticks));
                if (in.game_tick < ps.creep_start_tick + creep_max) {
                    ps.offgraph_creep_active = true;
                    ps.creep_throttle = 0.55f;
                    ps.creep_steer = 0.0f;
                    res.action = 1;
                    return res;
                }
                ps.perim_pinned = true;
                ps.offgraph_creep_active = false;
                res.clear_arrived_flag = false;
                res.set_arrived_flag = true;
                res.action = 2;
                return res;
            }
        }

        ps.creep_start_tick = 0;
        ps.low_speed_since_tick = 0;
        ps.perim_pinned = false;
        ps.offgraph_creep_active = false;
        res.action = 1; // RET_FORCE_DRIVE
        return res;
    }

    // Stage III: Inside capture zone
    ++state_.push_inzone_ticks;
    ps.empty_path_since_tick = 0;
    ps.creep_start_tick = 0;
    ps.low_speed_since_tick = 0;
    ps.perim_pinned = false;
    ps.offgraph_creep_active = false;
    ps.force_unstuck_active = false;
    ps.unstuck_anchor_valid = false;
    ps.unstuck_anchor_tick = 0;
    ps.unstuck_stuck_since_tick = 0;
    ps.unstuck_start_tick = 0;
    ps.rear_stuck_ticks = 0;
    ps.allow_stuck_bail = false;
    ps.rear_anchor_valid = false;
    ps.rear_last_tick = 0;

    // Anti-reverse-out-of-zone hard guardrail (1.8m rear probe)
    if (in.game_tick < in.rev_unstuck_end_tick && in_cap_zone != nullptr) {
        const float rear_probe[3] = {
            in.veh_pos[0] - ps.last_fwd_x * 1.8f,
            in.veh_pos[1],
            in.veh_pos[2] - ps.last_fwd_z * 1.8f
        };
        if (!in_cap_zone(in.cp_ptr, rear_probe, user_ctx)) {
            res.truncate_reverse_unstuck = true;
        }
    }

    // Light transport: stop steadily inside capture zone for 3.0s native passenger dismount
    if (in.is_light_transport) {
        if (ps.in_zone_since_tick == 0) {
            ps.in_zone_since_tick = in.game_tick;
            res.set_arrived_since_tick = true;
        }
        res.set_arrived_flag = true;
        res.action = 0; // RET_ARRIVED_WAIT -> 0x18011772D
        return res;
    }

    // Combat armor: deep-entry cushion then steady hold / dual-validated 8m in-zone micro-maneuver
    res.clear_relax_cap_zone = true;
    if (ps.in_zone_since_tick == 0) {
        ps.in_zone_since_tick = in.game_tick;
        ps.last_shift_tick = in.game_tick;
    }

    const uint64_t deep_t = static_cast<uint64_t>(std::max(0, state_.push_deep_entry_ticks));
    if (in.game_tick < ps.in_zone_since_tick + deep_t) {
        res.clear_arrived_flag = true;
        res.action = 1; // RET_FORCE_DRIVE
        return res;
    }

    if (in.game_tick >= ps.last_shift_tick + 150ULL && in_cap_zone != nullptr) {
        const float shift_r = std::clamp(
            std::isfinite(state_.push_inzone_shift_r_m) ? state_.push_inzone_shift_r_m : 8.0f,
            2.0f, 15.0f);
        bool found = false;
        for (int k = 0; k < 8; ++k) {
            const int sec = (ps.shift_sector_idx + k) & 7;
            const float ang = static_cast<float>(sec) * (kPi * 0.25f);
            const float cand[3] = {
                in.flag_pos[0] + shift_r * std::cos(ang),
                in.flag_pos[1],
                in.flag_pos[2] + shift_r * std::sin(ang)
            };
            const float d_from_self = std::hypot(cand[0] - in.veh_pos[0], cand[2] - in.veh_pos[2]);
            if (d_from_self < 3.0f) continue;
            if (!in_cap_zone(in.cp_ptr, cand, user_ctx)) continue;
            if (in_active_zone != nullptr && !in_active_zone(cand, in.team, user_ctx)) continue;

            ps.shift_sector_idx = (sec + 1) & 7;
            ps.last_shift_tick = in.game_tick;
            res.update_dest_pos = true;
            res.new_dest_pos[0] = cand[0];
            res.new_dest_pos[1] = cand[1];
            res.new_dest_pos[2] = cand[2];
            res.clear_path_for_shift = true;
            res.clear_arrived_flag = true;
            found = true;
            break;
        }
        if (!found) {
            ps.last_shift_tick = in.game_tick;
            res.set_arrived_flag = true;
        }
    }

    res.action = 2; // RET_INZONE_STEADY -> 0x180117842
    return res;
}

bool V04VehCore::IsOffgraphCreepActive(int bot_idx) const {
    if (bot_idx < 0 || bot_idx >= MAX_VEH_BOTS) return false;
    return push_[bot_idx].force_unstuck_active || push_[bot_idx].offgraph_creep_active;
}

bool V04VehCore::GetOffgraphCreepCmd(int bot_idx, float* out_throttle, float* out_steer) const {
    if (bot_idx < 0 || bot_idx >= MAX_VEH_BOTS) {
        return false;
    }
    const BotPushState& ps = push_[bot_idx];
    if (ps.force_unstuck_active) {
        if (out_throttle != nullptr) *out_throttle = ps.unstuck_throttle;
        if (out_steer != nullptr) *out_steer = ps.unstuck_steer;
        return true;
    }
    if (ps.offgraph_creep_active) {
        if (out_throttle != nullptr) *out_throttle = ps.creep_throttle;
        if (out_steer != nullptr) *out_steer = ps.creep_steer;
        return true;
    }
    return false;
}

void V04VehCore::SetPushStateForTest(int bot_idx, int32_t goal, bool in_zone, float dist_to_goal) {
    if (bot_idx < 0 || bot_idx >= MAX_VEH_BOTS) return;
    push_[bot_idx].last_goal = goal;
    push_[bot_idx].in_zone = in_zone;
    push_[bot_idx].dist_to_goal = dist_to_goal;
}

void V04VehCore::ComputeDriftAngles(int bot_idx, int slot_idx, float sigma_eff,
                                    uint64_t game_tick, float& out_dyaw, float& out_dpitch) const {
    const uint32_t seed = static_cast<uint32_t>((bot_idx & 0xFF) * 31 + (slot_idx & 0xF) * 17 + 13);
    const float phi1 = static_cast<float>(HashU32(seed) & 0xFFFFu) * (kTwoPi / 65536.0f);
    const float phi2 = static_cast<float>(HashU32(seed ^ 0x9E3779B9u) & 0xFFFFu) * (kTwoPi / 65536.0f);
    const float f0 = std::clamp(
        std::isfinite(state_.nerf_drift_freq_hz) ? state_.nerf_drift_freq_hz : 0.65f,
        0.10f, 3.00f);
    const float t = static_cast<float>(game_tick % 108000ULL) / 30.0f;

    out_dyaw = sigma_eff * (0.68f * std::sin(kTwoPi * f0 * t + phi1) +
                            0.32f * std::sin(kTwoPi * 1.73f * f0 * t + phi2));
    out_dpitch = 0.62f * sigma_eff * (0.65f * std::cos(kTwoPi * 0.83f * f0 * t + phi2) +
                                      0.35f * std::sin(kTwoPi * 1.41f * f0 * t + phi1));
}

void V04VehCore::UpdateTargetSwitchAndInhibit(BotWeaponNerfState& ws, uintptr_t cur_ptr,
                                              bool is_infantry, bool is_main_cannon,
                                              int bot_idx, int slot_idx, uint64_t game_tick) {
    ws.last_target_is_infantry = is_infantry;
    if (cur_ptr == 0) {
        // Anti-flicker memory lock: keep last_target_ptr and last_seen_tick intact
        return;
    }

    if (ws.last_target_ptr != 0 && cur_ptr != ws.last_target_ptr) {
        // Adjacent target switch
        ++state_.nerf_target_switches;
        const int base_cd = is_main_cannon
            ? std::max(0, state_.nerf_switch_cd_main_ticks)
            : std::max(0, state_.nerf_switch_cd_mg_ticks);
        const uint32_t h = HashU32(static_cast<uint32_t>(game_tick) ^
                                   static_cast<uint32_t>((bot_idx << 8) | (slot_idx & 0xF)) ^
                                   static_cast<uint32_t>(cur_ptr >> 4));
        const float jitter = 0.85f + 0.30f * (static_cast<float>(h & 0xFFFFu) / 65535.0f);
        const int cd = std::max(0, static_cast<int>(std::lround(static_cast<float>(base_cd) * jitter)));
        const uint64_t until = game_tick + static_cast<uint64_t>(cd);
        if (until > ws.fire_inhibit_until) {
            ws.fire_inhibit_until = until;
        }
    } else if (ws.last_target_ptr == 0 ||
               (ws.last_seen_tick != 0 && game_tick > ws.last_seen_tick + 45ULL)) {
        // First target acquire or re-acquire after >45t out-of-combat
        int acq = std::max(0, state_.nerf_init_acquire_ticks);
        if (!is_infantry) {
            acq /= 2; // Half delay vs enemy vehicles (15t -> 7t)
        }
        if (acq > 0) {
            const uint64_t until = game_tick + static_cast<uint64_t>(acq);
            if (until > ws.fire_inhibit_until) {
                ws.fire_inhibit_until = until;
            }
        }
    }
    // Else: same pointer re-acquired within <=45t -> 0 cooldown penalty!

    ws.last_target_ptr = cur_ptr;
    ws.last_seen_tick = game_tick;
}

bool V04VehCore::EvaluateMgBurstGate(BotWeaponNerfState& ws, uint64_t game_tick) {
    const int fire_t  = std::max(1, state_.nerf_mg_burst_fire_ticks);
    const int pause_t = std::max(0, state_.nerf_mg_burst_pause_ticks);
    if (pause_t == 0) return true;

    if (ws.burst_last_tick != 0 && game_tick > ws.burst_last_tick + 30ULL) {
        ws.burst_phase_ticks = 0;
        ws.burst_in_pause = false;
    }
    if (game_tick != ws.burst_last_tick) {
        ws.burst_last_tick = game_tick;
        ++ws.burst_phase_ticks;
        if (!ws.burst_in_pause && ws.burst_phase_ticks > fire_t) {
            ws.burst_in_pause = true;
            ws.burst_phase_ticks = 1;
        } else if (ws.burst_in_pause && ws.burst_phase_ticks > pause_t) {
            ws.burst_in_pause = false;
            ws.burst_phase_ticks = 1;
        }
    }
    return !ws.burst_in_pause;
}

void V04VehCore::ApplyRouteANerfCore(int32_t bot_idx, uintptr_t target_ptr, bool target_is_vehicle,
                                     V04RouteANerfCtx* ctx, uint64_t game_tick) {
    if (state_.enable == 0 || bot_idx < 0 || bot_idx >= MAX_VEH_BOTS || ctx == nullptr) {
        return;
    }
    if (!std::isfinite(ctx->effective_dt) || ctx->effective_dt <= 0.0f || ctx->effective_dt >= 0.25f) {
        ctx->effective_dt = 1.0f / 30.0f;
    }

    BotWeaponNerfState& ws = route_a_nerf_[bot_idx];
    const bool is_infantry = !target_is_vehicle;

    if (ctx->has_target == 0) {
        return;
    }

    if ((state_.flags & V04_VEH_FLAG_NERF_ACQUIRE_CD) != 0) {
        UpdateTargetSwitchAndInhibit(ws, target_ptr, is_infantry, false, bot_idx, 0, game_tick);
        const float scale = std::clamp(
            std::isfinite(state_.nerf_gunner_turn_scale) ? state_.nerf_gunner_turn_scale : 0.50f,
            0.28f, 1.0f);
        ctx->effective_dt *= scale;
        ++state_.nerf_turn_scaled_calls;
    } else {
        ws.last_target_is_infantry = is_infantry;
    }

    if ((state_.flags & V04_VEH_FLAG_NERF_AIM_SPREAD) != 0) {
        float sigma = std::clamp(
            std::isfinite(state_.nerf_mg_inf_err_rad) ? state_.nerf_mg_inf_err_rad : 0.075f,
            0.0f, 0.35f);
        if (target_is_vehicle) {
            sigma *= std::clamp(
                std::isfinite(state_.nerf_anti_veh_err_mult) ? state_.nerf_anti_veh_err_mult : 0.22f,
                0.0f, 1.0f);
        }
        float dyaw = 0.0f;
        float dpitch = 0.0f;
        ComputeDriftAngles(bot_idx, 0, sigma, game_tick, dyaw, dpitch);
        const float ny = ctx->desired_yaw + dyaw;
        const float np = ctx->desired_pitch + dpitch;
        if (std::isfinite(ny) && std::isfinite(np)) {
            ctx->desired_yaw = ny;
            ctx->desired_pitch = np;
            ++state_.nerf_aim_perturbed_calls;
        }
    }

    // Over-horizon anti-infantry fire cap (anti-vehicle preserved)
    if ((state_.flags & V04_VEH_FLAG_NERF_ACQUIRE_CD) != 0 && is_infantry &&
        std::isfinite(state_.nerf_max_inf_dist_m) && state_.nerf_max_inf_dist_m > 1.0f &&
        std::isfinite(ctx->horiz_dist_m) && ctx->horiz_dist_m > state_.nerf_max_inf_dist_m) {
        if (ctx->fire_primary != 0 || ctx->fire_alt != 0) {
            ++state_.nerf_range_fire_blocked;
        }
        ctx->fire_primary = 0;
        ctx->fire_alt = 0;
        return;
    }

    // True EIAFire gating (only inhibit on switch/acquire cooldown or MG burst pause)
    if ((state_.flags & V04_VEH_FLAG_NERF_ACQUIRE_CD) != 0 && game_tick < ws.fire_inhibit_until) {
        if (ctx->fire_primary != 0 || ctx->fire_alt != 0) {
            ++state_.nerf_switch_fire_blocked;
        }
        ctx->fire_primary = 0;
        ctx->fire_alt = 0;
        return;
    }

    if ((state_.flags & V04_VEH_FLAG_NERF_SPLASH_RATE) != 0 && is_infantry &&
        (ctx->fire_primary != 0 || ctx->fire_alt != 0)) {
        if (!EvaluateMgBurstGate(ws, game_tick)) {
            ctx->fire_primary = 0;
            ctx->fire_alt = 0;
            ++state_.nerf_burst_fire_blocked;
        }
    }
}

void V04VehCore::ApplyRouteBAimCore(int32_t bot_idx, uintptr_t target_ptr, bool target_is_infantry,
                                    V04RouteBAimCtx* ctx, uint64_t game_tick) {
    if (state_.enable == 0 || bot_idx < 0 || bot_idx >= MAX_VEH_BOTS || ctx == nullptr) {
        return;
    }
    if (ctx->veh_category == 5 && state_.nerf_apply_aircraft == 0) {
        return;
    }

    const int slot = static_cast<int>(static_cast<uint32_t>(ctx->slot_idx) & 0xFu);
    const bool is_main_cannon = (ctx->seat_idx == 0 && slot == 0);
    BotWeaponNerfState& ws = weapon_nerf_[bot_idx][slot];

    const float dx_pre = ctx->aim_x - ctx->muz_x;
    const float dz_pre = ctx->aim_z - ctx->muz_z;
    const float d2d_pre = std::hypot(dx_pre, dz_pre);
    ws.last_target_dist_m = (std::isfinite(ctx->dist_3d) && ctx->dist_3d > 0.0f) ? ctx->dist_3d : d2d_pre;

    if ((state_.flags & V04_VEH_FLAG_NERF_ACQUIRE_CD) != 0) {
        UpdateTargetSwitchAndInhibit(ws, target_ptr, target_is_infantry, is_main_cannon,
                                     bot_idx, slot, game_tick);
    } else {
        ws.last_target_is_infantry = target_is_infantry;
    }

    if ((state_.flags & V04_VEH_FLAG_NERF_AIM_SPREAD) == 0) {
        return;
    }

    const float base_err = is_main_cannon ? state_.nerf_cannon_inf_err_rad : state_.nerf_mg_inf_err_rad;
    float sigma = std::clamp(std::isfinite(base_err) ? base_err : 0.055f, 0.0f, 0.35f);
    if (target_ptr != 0 && !target_is_infantry) {
        sigma *= std::clamp(
            std::isfinite(state_.nerf_anti_veh_err_mult) ? state_.nerf_anti_veh_err_mult : 0.22f,
            0.0f, 1.0f);
    }

    float dyaw = 0.0f;
    float dpitch = 0.0f;
    ComputeDriftAngles(bot_idx, slot, sigma, game_tick, dyaw, dpitch);

    const float dx = ctx->aim_x - ctx->muz_x;
    const float dz = ctx->aim_z - ctx->muz_z;
    const float d2d = std::hypot(dx, dz);
    const float d3d = std::max(std::isfinite(ctx->dist_3d) && ctx->dist_3d > 0.0f ? ctx->dist_3d : d2d, 1.5f);
    if (d2d <= 0.05f) {
        return;
    }

    const float rx = -dz / d2d;
    const float rz =  dx / d2d;
    const float lat_off = d3d * std::tan(dyaw);
    const float vert_off = d3d * std::tan(dpitch);

    const float nx = ctx->aim_x + rx * lat_off;
    const float ny = ctx->aim_y + vert_off;
    const float nz = ctx->aim_z + rz * lat_off;
    if (std::isfinite(nx) && std::isfinite(ny) && std::isfinite(nz)) {
        ctx->aim_x = nx;
        ctx->aim_y = ny;
        ctx->aim_z = nz;
        ++state_.nerf_aim_perturbed_calls;
    }
}

void V04VehCore::ScaleRouteBTurnCore(int32_t bot_idx, V04RouteBTurnCtx* ctx) {
    if (state_.enable == 0 || (state_.flags & V04_VEH_FLAG_NERF_ACQUIRE_CD) == 0) {
        return;
    }
    if (bot_idx < 0 || bot_idx >= MAX_VEH_BOTS || ctx == nullptr) {
        return;
    }
    if (ctx->veh_category == 5 && state_.nerf_apply_aircraft == 0) {
        return;
    }

    const float dt = (std::isfinite(ctx->dt) && ctx->dt > 0.0f && ctx->dt < 0.25f)
        ? ctx->dt : (1.0f / 30.0f);
    const bool is_main_turret = (ctx->veh_category == 2 && ctx->seat_idx == 0);
    const float raw_scale = is_main_turret ? state_.nerf_main_turn_scale : state_.nerf_gunner_turn_scale;
    const float scale = std::clamp(std::isfinite(raw_scale) ? raw_scale : 0.42f, 0.28f, 1.0f);

    // Channel 1: Analog ConceptYaw / ConceptPitch
    if (std::isfinite(ctx->analog_yaw))   ctx->analog_yaw   *= scale;
    if (std::isfinite(ctx->analog_pitch)) ctx->analog_pitch *= scale;

    // Channel 2: TankHelper_11d620 hardware turret angle pre-clamp
    const float max_hw_yaw   = 4.5f * dt * scale;
    const float max_hw_pitch = 3.0f * dt * scale;
    if (std::isfinite(ctx->hw_local_yaw)) {
        ctx->hw_local_yaw = std::clamp(ctx->hw_local_yaw, -max_hw_yaw, max_hw_yaw);
    }
    if (std::isfinite(ctx->hw_local_pitch)) {
        ctx->hw_local_pitch = std::clamp(ctx->hw_local_pitch, -max_hw_pitch, max_hw_pitch);
    }

    // Channel 3: Authoritative EntryInput+0x4f0/+0x4f4 view aim angular rate cap
    if (ctx->uses_auth_view_aim != 0) {
        const float dx = ctx->aim_x - ctx->muz_x;
        const float dy = ctx->aim_y - ctx->muz_y;
        const float dz = ctx->aim_z - ctx->muz_z;
        const float d2d = std::hypot(dx, dz);
        const float dist = std::hypot(d2d, dy);
        if (dist > 0.1f && std::isfinite(dist)) {
            const float desired_yaw   = std::atan2(dx, dz);
            const float desired_pitch = std::atan2(dy, std::max(d2d, 1e-4f));
            BotWeaponNerfState& ws = weapon_nerf_[bot_idx][0];
            if (ws.auth_has_prev) {
                const float dyaw   = std::clamp(WrapPi(desired_yaw - ws.auth_prev_yaw), -max_hw_yaw, max_hw_yaw);
                const float dpitch = std::clamp(desired_pitch - ws.auth_prev_pitch, -max_hw_pitch, max_hw_pitch);
                const float nyaw   = WrapPi(ws.auth_prev_yaw + dyaw);
                const float npitch = std::clamp(ws.auth_prev_pitch + dpitch, -1.45f, 1.45f);
                const float cp = std::cos(npitch);
                const float nx = ctx->muz_x + dist * cp * std::sin(nyaw);
                const float ny = ctx->muz_y + dist * std::sin(npitch);
                const float nz = ctx->muz_z + dist * cp * std::cos(nyaw);
                if (std::isfinite(nx) && std::isfinite(ny) && std::isfinite(nz)) {
                    ctx->aim_x = nx;
                    ctx->aim_y = ny;
                    ctx->aim_z = nz;
                    ws.auth_prev_yaw   = nyaw;
                    ws.auth_prev_pitch = npitch;
                }
            } else {
                ws.auth_prev_yaw   = desired_yaw;
                ws.auth_prev_pitch = desired_pitch;
                ws.auth_has_prev   = true;
            }
        }
    }

    ++state_.nerf_turn_scaled_calls;
}

int32_t V04VehCore::FilterRouteBFireCore(int32_t bot_idx, int32_t seat_idx, int32_t slot_idx,
                                         int32_t veh_category, uintptr_t target_ptr,
                                         bool has_target_ptr, uint64_t game_tick) {
    if (state_.enable == 0 || bot_idx < 0 || bot_idx >= MAX_VEH_BOTS) {
        return 1;
    }
    if (veh_category == 5 && state_.nerf_apply_aircraft == 0) {
        return 1;
    }

    const int slot = static_cast<int>(static_cast<uint32_t>(slot_idx) & 0xFu);
    const bool is_main_cannon = (seat_idx == 0 && slot == 0);
    BotWeaponNerfState& ws = weapon_nerf_[bot_idx][slot];

    if (has_target_ptr && (state_.flags & V04_VEH_FLAG_NERF_ACQUIRE_CD) != 0) {
        UpdateTargetSwitchAndInhibit(ws, target_ptr, ws.last_target_is_infantry, is_main_cannon,
                                     bot_idx, slot, game_tick);
    }

    if ((state_.flags & V04_VEH_FLAG_TURRET_ARC_GUARD) != 0 && seat_idx == 0 &&
        game_tick < turret_arc_[bot_idx].out_of_arc_until) {
        ++state_.turret_arc_fire_blocked;
        return 0;
    }

    if ((state_.flags & V04_VEH_FLAG_NERF_ACQUIRE_CD) != 0 && ws.last_target_is_infantry &&
        std::isfinite(state_.nerf_max_inf_dist_m) && state_.nerf_max_inf_dist_m > 1.0f &&
        ws.last_target_dist_m > state_.nerf_max_inf_dist_m) {
        ++state_.nerf_range_fire_blocked;
        return 0;
    }

    if ((state_.flags & V04_VEH_FLAG_NERF_ACQUIRE_CD) != 0 && game_tick < ws.fire_inhibit_until) {
        ++state_.nerf_switch_fire_blocked;
        return 0;
    }

    // Main cannon (seat==0 && slot==0) is exempt from MG burst chopping; only MG vs infantry is gated
    if ((state_.flags & V04_VEH_FLAG_NERF_SPLASH_RATE) != 0 && !is_main_cannon && ws.last_target_is_infantry) {
        if (!EvaluateMgBurstGate(ws, game_tick)) {
            ++state_.nerf_burst_fire_blocked;
            return 0;
        }
    }
    return 1;
}

bool V04VehCore::IsStationaryAAName(const char* name_sid) {
    if (name_sid == nullptr || name_sid[0] == '\0') {
        return false;
    }
    char low[64] = {};
    for (int i = 0; i < 63 && name_sid[i] != '\0'; ++i) {
        unsigned char c = static_cast<unsigned char>(name_sid[i]);
        low[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
    }
    auto has = [&](const char* sub) -> bool { return std::strstr(low, sub) != nullptr; };
    if (has("truck") || has("tank") || has("plane") || has("bomber") || has("fighter") ||
        has("airship") || has("behemoth") || has("destroyer") || has("boat") || has("train")) {
        return false;
    }
    return has("antiair") || has("aa_") || has("_aa") || has("qf1") || has("flak");
}

void V04VehCore::SetBotStationaryAA(int32_t bot_idx, bool is_aa) {
    if (bot_idx >= 0 && bot_idx < MAX_VEH_BOTS) {
        is_stationary_aa_[bot_idx] = is_aa ? 1u : 0u;
    }
}

TurretArcLimits V04VehCore::ClassifyVehicleArcFromName(const char* name_sid) {
    TurretArcLimits lim{};
    if (name_sid == nullptr || name_sid[0] == '\0') {
        return lim;
    }
    char low[64] = {};
    for (int i = 0; i < 63 && name_sid[i] != '\0'; ++i) {
        unsigned char c = static_cast<unsigned char>(name_sid[i]);
        low[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
    }
    auto has = [&](const char* sub) -> bool {
        return std::strstr(low, sub) != nullptr;
    };

    // Explicit 360-degree full-turret / non-casemate whitelist
    if (has("ft17") || has("lighttank") || has("light_tank") ||
        has("armoredcar") || has("armouredcar") || has("ac_") ||
        has("antiair") || has("aa_") || has("artillerytruck") || has("artytruck") ||
        has("behemoth") || has("char2c") || has("train") || has("zeppelin") ||
        has("dreadnought") || has("destroyer") || has("motorcycle") ||
        has("scoutcar") || has("horse") || has("cavalry")) {
        return lim;
    }

    constexpr float kDeg2Rad = kPi / 180.0f;
    // Heavy Tank (A7V): fixed front casemate (+/-45 deg yaw, -15..+25 deg pitch; blocks side/rear 360-deg spin)
    if (has("a7v") || has("heavytank") || has("heavy_tank")) {
        lim.has_yaw_limit   = true;
        lim.min_yaw_rad     = -45.0f * kDeg2Rad;
        lim.max_yaw_rad     =  45.0f * kDeg2Rad;
        lim.has_pitch_limit = true;
        lim.min_pitch_rad   = -15.0f * kDeg2Rad;
        lim.max_pitch_rad   =  25.0f * kDeg2Rad;
        return lim;
    }
    // Assault Tank (St. Chamond): fixed front casemate (+/-45 deg yaw, -15..+25 deg pitch)
    if (has("chamond") || has("assaulttank") || has("assault_tank")) {
        lim.has_yaw_limit   = true;
        lim.min_yaw_rad     = -45.0f * kDeg2Rad;
        lim.max_yaw_rad     =  45.0f * kDeg2Rad;
        lim.has_pitch_limit = true;
        lim.min_pitch_rad   = -15.0f * kDeg2Rad;
        lim.max_pitch_rad   =  25.0f * kDeg2Rad;
        return lim;
    }
    // Landship (Mark V): front casemate arc (+/-55 deg yaw; non-seat-0 side sponson gunners are exempt)
    if (has("markv") || has("mark_v") || has("landship")) {
        lim.has_yaw_limit   = true;
        lim.min_yaw_rad     = -55.0f * kDeg2Rad;
        lim.max_yaw_rad     =  55.0f * kDeg2Rad;
        lim.has_pitch_limit = true;
        lim.min_pitch_rad   = -18.0f * kDeg2Rad;
        lim.max_pitch_rad   =  25.0f * kDeg2Rad;
        return lim;
    }
    // Stationary Field Gun (FK 96) / Halftrack forward gun (+/-55 deg yaw)
    if (has("fieldgun") || has("fk96") || has("halftrack")) {
        lim.has_yaw_limit   = true;
        lim.min_yaw_rad     = -55.0f * kDeg2Rad;
        lim.max_yaw_rad     =  55.0f * kDeg2Rad;
        lim.has_pitch_limit = true;
        lim.min_pitch_rad   = -15.0f * kDeg2Rad;
        lim.max_pitch_rad   =  30.0f * kDeg2Rad;
        return lim;
    }
    return lim;
}

bool V04VehCore::EvaluateHullArcCore(int32_t bot_idx, int32_t seat_idx, const TurretArcLimits& lim,
                                     float aim_dx, float aim_dz, float hull_fwd_x, float hull_fwd_z,
                                     uint64_t game_tick) {
    if (state_.enable == 0 || (state_.flags & V04_VEH_FLAG_TURRET_ARC_GUARD) == 0 ||
        bot_idx < 0 || bot_idx >= MAX_VEH_BOTS) {
        return false;
    }
    if (seat_idx != 0 || !lim.has_yaw_limit) {
        turret_arc_[bot_idx].out_of_arc_until = 0ULL;
        return false;
    }
    const float aim_len = std::hypot(aim_dx, aim_dz);
    const float fwd_len = std::hypot(hull_fwd_x, hull_fwd_z);
    if (!std::isfinite(aim_len) || !std::isfinite(fwd_len) || aim_len < 0.25f || fwd_len < 0.25f) {
        turret_arc_[bot_idx].out_of_arc_until = 0ULL;
        return false;
    }
    const float cos_ang = std::clamp((aim_dx * hull_fwd_x + aim_dz * hull_fwd_z) / (aim_len * fwd_len),
                                     -1.0f, 1.0f);
    const float rel_angle = std::acos(cos_ang);
    const float max_half_arc = std::max(std::fabs(lim.min_yaw_rad), std::fabs(lim.max_yaw_rad));
    if (rel_angle > max_half_arc) {
        turret_arc_[bot_idx].out_of_arc_until = game_tick + 3ULL;
        return true;
    }
    turret_arc_[bot_idx].out_of_arc_until = 0ULL;
    return false;
}

bool V04VehCore::ClampTurretArcIfOutOfArc(int32_t bot_idx, float old_yaw, float* inout_yaw,
                                          uint64_t game_tick) {
    if (state_.enable == 0 || (state_.flags & V04_VEH_FLAG_TURRET_ARC_GUARD) == 0 ||
        bot_idx < 0 || bot_idx >= MAX_VEH_BOTS || inout_yaw == nullptr) {
        return false;
    }
    if (game_tick >= turret_arc_[bot_idx].out_of_arc_until) {
        return false;
    }
    if (!std::isfinite(old_yaw) || !std::isfinite(*inout_yaw)) {
        return false;
    }
    if (std::fabs(WrapPi(*inout_yaw - old_yaw)) > 0.002f) {
        *inout_yaw = old_yaw;
        ++state_.turret_arc_clamped_calls;
        return true;
    }
    return false;
}

V04VehCore& GetV04VehCore() {
    static V04VehCore g_core;
    return g_core;
}

// =========================================================================
// SEH-isolated live entry wrappers
// =========================================================================
static int SehShouldAllowTurretFire(int bot_idx, uint64_t game_tick) {
    auto& core = GetV04VehCore();
    __try {
        return core.ShouldAllowTurretFire(bot_idx, game_tick);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++core.State().seh_exceptions;
        return 1;
    }
}

static int SehProcessSelfRepair(int bot_idx, uintptr_t vstate_ptr, uintptr_t entry_input,
                                uintptr_t bf1_exe_base, uint64_t game_tick) {
    auto& core = GetV04VehCore();
    __try {
        ++core.State().self_repair_calls;
        if (core.State().enable == 0) {
            return 0;
        }
        if ((core.State().flags & V04_VEH_FLAG_SELF_REPAIR) != 0) {
            uintptr_t veh_ent = 0;
            float hp = 0.0f;
            if (SehReadVehicleHpFromVehicleState(vstate_ptr, veh_ent, hp)) {
                ++core.State().self_repair_hp_reads_ok;
                core.State().last_raw_hp = hp;
                if (core.EvaluateSelfRepairAbs(bot_idx, veh_ent, hp, game_tick)) {
                    if (SehSendRepairDigital(entry_input, bf1_exe_base)) {
                        ++core.State().self_repair_triggered;
                        ++core.State().self_repair_braked;
                        return 1; // Signal trampoline to lock throttle=0, brake=1, steer=0
                    }
                }
            }
        }
        // Channel 2: Off-graph / perimeter creep-in when not repairing
        if ((core.State().flags & V04_VEH_FLAG_PUSH_OBJECTIVE) != 0 &&
            core.IsOffgraphCreepActive(bot_idx)) {
            ++core.State().push_offgraph_creeps;
            return 2;
        }
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++core.State().seh_exceptions;
        return 0;
    }
}

static int SehFilterTankBail(int bot_idx, int exit_reason, int want_bail, int is_non_tank,
                             uintptr_t vstate_arr_ptr, uint64_t game_tick) {
    auto& core = GetV04VehCore();
    __try {
        const int allow = core.FilterTankBail(bot_idx, exit_reason, want_bail, is_non_tank);
        if (allow == 0 && bot_idx >= 0 && bot_idx < MAX_VEH_BOTS && IsPlausiblePtr(vstate_arr_ptr)) {
            // V3 fix: NEVER write +0xD90! Instead run 180t-cooled 5-obstacle cage soft clear.
            const uintptr_t vstate_ptr = vstate_arr_ptr + static_cast<size_t>(bot_idx) * V04_VSTATE_STRIDE;
            core.TrySoftClearObstacleCage(bot_idx, vstate_ptr, game_tick);
        }
        return allow;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++core.State().seh_exceptions;
        return 1;
    }
}

static float SehGetTankCornerCos(float orig_cos) {
    auto& core = GetV04VehCore();
    __try {
        return core.GetTankCornerCos(orig_cos);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++core.State().seh_exceptions;
        return orig_cos;
    }
}

static float SehGetPlaneExtendDist(float orig_dist) {
    auto& core = GetV04VehCore();
    __try {
        return core.GetPlaneExtendDist(orig_dist);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++core.State().seh_exceptions;
        return orig_dist;
    }
}

static int32_t SehSelectPushGoal(int32_t bot_idx, uintptr_t vstate_ptr, const float* veh_pos,
                                 float* out_dest_pos, uintptr_t dinput8_base, uint64_t game_tick) {
    auto& core = GetV04VehCore();
    __try {
        if (core.State().enable == 0 || (core.State().flags & V04_VEH_FLAG_PUSH_OBJECTIVE) == 0) {
            return 0;
        }
        if (bot_idx < 0 || bot_idx >= MAX_VEH_BOTS || !IsPlausiblePtr(vstate_ptr) ||
            veh_pos == nullptr || out_dest_pos == nullptr || !IsPlausiblePtr(dinput8_base)) {
            return 0;
        }

        const int32_t team = ReadBotTeamLive(dinput8_base, bot_idx);
        if (team != 1 && team != 2) return 0;

        uint64_t mask = 0;
        const uintptr_t mask_rva = (team == 1) ? V04_RVA_TEAM1_GOAL_MASK : V04_RVA_TEAM2_GOAL_MASK;
        SehSafeReadU64(dinput8_base + mask_rva, mask);
        if (mask == 0) {
            SehSafeReadU64(dinput8_base + V04_RVA_TEAM_GOAL_MASK_FALL, mask);
        }

        uint32_t goal_count = 0;
        if (!SehSafeReadU32(dinput8_base + V04_RVA_GOAL_COUNT, goal_count) || goal_count == 0) {
            return 0;
        }
        if (goal_count > 32u) goal_count = 32u;

        int32_t current_goal = -1;
        SehSafeReadI32(vstate_ptr + V04_VSTATE_OFF_CURRENT_GOAL, current_goal);

        // Count friendly vehicles targeting each goal
        int32_t friendly_counts[32] = {};
        if (vstate_ptr >= static_cast<size_t>(bot_idx) * V04_VSTATE_STRIDE + 0x10000ULL) {
            const uintptr_t vstate_base = vstate_ptr - static_cast<size_t>(bot_idx) * V04_VSTATE_STRIDE;
            for (int other = 0; other < 64; ++other) {
                if (other == bot_idx) continue;
                if (ReadBotTeamLive(dinput8_base, other) != team) continue;
                const uintptr_t ovs = vstate_base + static_cast<size_t>(other) * V04_VSTATE_STRIDE;
                uintptr_t oveh = 0;
                int32_t ogoal = -1;
                if (SehSafeReadPtr(ovs + V04_VSTATE_OFF_VEH_ENTITY, oveh) && IsPlausiblePtr(oveh) &&
                    SehSafeReadI32(ovs + V04_VSTATE_OFF_CURRENT_GOAL, ogoal) &&
                    ogoal >= 0 && ogoal < static_cast<int32_t>(goal_count)) {
                    ++friendly_counts[ogoal];
                }
            }
        }

        // Read enemy candidates once for contested scan
        uint32_t cand_count = 0;
        SehSafeReadU32(dinput8_base + V04_RVA_CANDIDATE_COUNT, cand_count);
        if (cand_count > 256u) cand_count = 256u;
        const float scan_r = std::clamp(
            std::isfinite(core.State().push_contested_scan_r_m) ? core.State().push_contested_scan_r_m : 45.0f,
            10.0f, 120.0f);
        const float scan_r2 = scan_r * scan_r;

        PushGoalCandidate cands[32];
        int valid_cands = 0;
        int32_t p0_goals[32];
        int p0_count = 0;

        for (uint32_t i = 0; i < goal_count; ++i) {
            if (mask != 0 && ((mask >> i) & 1ULL) == 0) continue;
            const uintptr_t entry = dinput8_base + V04_RVA_GOAL_ARRAY + static_cast<size_t>(i) * 0x38u;
            uint8_t valid = 0;
            uintptr_t cp_ptr = 0;
            if (!SehSafeReadU8(entry + 0x34u, valid) || valid == 0) continue;
            if (!SehSafeReadPtr(entry + 0x00u, cp_ptr) || !IsPlausiblePtr(cp_ptr)) continue;

            uint8_t cp_flags = 0;
            if (!SehSafeReadU8(cp_ptr + 0x2FCu, cp_flags) || (cp_flags & 0x12u) != 0x12u) continue;

            float gx = 0.0f, gy = 0.0f, gz = 0.0f;
            if (!SehSafeReadF32(entry + 0x08u, gx) ||
                !SehSafeReadF32(entry + 0x0Cu, gy) ||
                !SehSafeReadF32(entry + 0x10u, gz)) {
                continue;
            }

            int32_t owner_team = 0;
            float cap_prog = 0.0f;
            SehSafeReadI32(cp_ptr + 0x180u, owner_team);
            SehSafeReadF32(cp_ptr + 0x2ECu, cap_prog);

            int32_t enemy_near = 0;
            for (uint32_t c = 0; c < cand_count; ++c) {
                const uintptr_t ce = dinput8_base + V04_RVA_CANDIDATE_ARRAY + static_cast<size_t>(c) * 0x40u;
                uintptr_t sol = 0;
                int32_t cteam = 0;
                if (!SehSafeReadPtr(ce + 0x08u, sol) || !IsPlausiblePtr(sol)) continue;
                if (!SehSafeReadI32(ce + 0x1Cu, cteam) || cteam == team || (cteam != 1 && cteam != 2)) continue;
                float cx = 0.0f, cy = 0.0f, cz = 0.0f;
                if (!SehSafeReadF32(ce + 0x10u, cx) || !SehSafeReadF32(ce + 0x14u, cy) || !SehSafeReadF32(ce + 0x18u, cz)) {
                    continue;
                }
                const float ddx = cx - gx;
                const float ddz = cz - gz;
                if (ddx * ddx + ddz * ddz <= scan_r2) {
                    ++enemy_near;
                }
            }

            PushGoalCandidate& dst = cands[valid_cands++];
            dst = PushGoalCandidate{};
            dst.goal_idx           = static_cast<int32_t>(i);
            dst.cp_ptr             = cp_ptr;
            dst.pos[0]             = gx;
            dst.pos[1]             = gy;
            dst.pos[2]             = gz;
            dst.owner_team         = owner_team;
            dst.cap_progress       = cap_prog;
            dst.enemy_near         = enemy_near;
            dst.friendly_veh_count = friendly_counts[i];
            dst.is_squad_order     = false;
            dst.is_active          = true;

            if (owner_team != team || cap_prog < 99.9f || enemy_near >= 1) {
                p0_goals[p0_count++] = static_cast<int32_t>(i);
            }
        }

        if (valid_cands == 0) return 0;

        const PushGoalDecision dec = core.EvaluatePushGoal(
            bot_idx, team, current_goal, veh_pos, cands, valid_cands, game_tick);
        if (dec.best_goal < 0) return 0;

        if (dec.should_switch) {
            SehCallClearVehPath(dinput8_base, bot_idx);
            *reinterpret_cast<int32_t*>(vstate_ptr + V04_VSTATE_OFF_CURRENT_GOAL) = dec.best_goal;
            auto* epoch = reinterpret_cast<uint32_t*>(vstate_ptr + V04_VSTATE_OFF_ROUTE_EPOCH);
            ++(*epoch);
        }

        out_dest_pos[0] = dec.best_pos[0];
        out_dest_pos[1] = dec.best_pos[1];
        out_dest_pos[2] = dec.best_pos[2];
        auto* vs_dest = reinterpret_cast<float*>(vstate_ptr + V04_VSTATE_OFF_DEST_POS);
        vs_dest[0] = dec.best_pos[0];
        vs_dest[1] = dec.best_pos[1];
        vs_dest[2] = dec.best_pos[2];

        *reinterpret_cast<uint8_t*>(vstate_ptr + V04_VSTATE_OFF_IS_OVERRIDE)    = 0u;
        *reinterpret_cast<uint8_t*>(vstate_ptr + V04_VSTATE_OFF_OVERRIDE_FLAG2) = 0u;
        *reinterpret_cast<uint32_t*>(vstate_ptr + V04_VSTATE_OFF_GOAL_SUBFLAG)  = 0u;

        for (int k = 0; k < p0_count; ++k) {
            ClearBlacklistSlot(vstate_ptr, p0_goals[k]);
        }
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++core.State().seh_exceptions;
        return 0;
    }
}

static int32_t SehGuardInZonePush(int32_t bot_idx, uintptr_t vstate_ptr, const float* veh_pos,
                                  float* inout_dest_pos, uintptr_t dinput8_base, uint64_t game_tick) {
    auto& core = GetV04VehCore();
    __try {
        uint8_t arrived_flag = 0;
        if (IsPlausiblePtr(vstate_ptr)) {
            SehSafeReadU8(vstate_ptr + V04_VSTATE_OFF_ARRIVED_FLAG, arrived_flag);
        }
        if (core.State().enable == 0 || (core.State().flags & V04_VEH_FLAG_PUSH_OBJECTIVE) == 0) {
            return arrived_flag != 0 ? 0 : 1;
        }
        if (bot_idx < 0 || bot_idx >= MAX_VEH_BOTS || !IsPlausiblePtr(vstate_ptr) ||
            veh_pos == nullptr || inout_dest_pos == nullptr || !IsPlausiblePtr(dinput8_base)) {
            return arrived_flag != 0 ? 0 : 1;
        }

        int32_t current_goal = -1;
        uint32_t goal_count = 0;
        if (!SehSafeReadI32(vstate_ptr + V04_VSTATE_OFF_CURRENT_GOAL, current_goal) ||
            !SehSafeReadU32(dinput8_base + V04_RVA_GOAL_COUNT, goal_count) ||
            current_goal < 0 || static_cast<uint32_t>(current_goal) >= goal_count || goal_count > 32u) {
            return arrived_flag != 0 ? 0 : 1;
        }

        const uintptr_t entry = dinput8_base + V04_RVA_GOAL_ARRAY + static_cast<size_t>(current_goal) * 0x38u;
        uintptr_t cp_ptr = 0;
        float gx = 0.0f, gy = 0.0f, gz = 0.0f;
        if (!SehSafeReadPtr(entry + 0x00u, cp_ptr) || !IsPlausiblePtr(cp_ptr) ||
            !SehSafeReadF32(entry + 0x08u, gx) ||
            !SehSafeReadF32(entry + 0x0Cu, gy) ||
            !SehSafeReadF32(entry + 0x10u, gz)) {
            return arrived_flag != 0 ? 0 : 1;
        }

        InZoneGuardInput in{};
        in.bot_idx      = bot_idx;
        in.team         = ReadBotTeamLive(dinput8_base, bot_idx);
        in.current_goal = current_goal;
        in.cp_ptr       = cp_ptr;
        in.veh_pos[0]   = veh_pos[0];
        in.veh_pos[1]   = veh_pos[1];
        in.veh_pos[2]   = veh_pos[2];
        in.flag_pos[0]  = gx;
        in.flag_pos[1]  = gy;
        in.flag_pos[2]  = gz;
        in.arrived_flag = (arrived_flag != 0);
        in.game_tick    = game_tick;

        uintptr_t wp_begin = 0, wp_end = 0, async_task = 0;
        SehSafeReadPtr(vstate_ptr + V04_VSTATE_OFF_WAYPOINTS_BEGIN, wp_begin);
        SehSafeReadPtr(vstate_ptr + V04_VSTATE_OFF_WAYPOINTS_END, wp_end);
        SehSafeReadPtr(vstate_ptr + V04_VSTATE_OFF_ASYNC_PATH_TASK, async_task);
        in.has_path = (IsPlausiblePtr(wp_begin) && wp_end > wp_begin && (wp_end - wp_begin) >= 12u);
        in.has_async_task = (async_task != 0);
        if (in.has_path) {
            const uintptr_t last_wp = wp_end - 12u;
            SehSafeReadF32(last_wp + 0u, in.path_end_pos[0]);
            SehSafeReadF32(last_wp + 4u, in.path_end_pos[1]);
            SehSafeReadF32(last_wp + 8u, in.path_end_pos[2]);
        }

        uint8_t is_light = 0, outer_fb = 0, out_zone = 0;
        SehSafeReadU8(vstate_ptr + V04_VSTATE_OFF_IS_LIGHT_TRANSPORT, is_light);
        SehSafeReadU8(vstate_ptr + V04_VSTATE_OFF_OUTER_FALLBACK, outer_fb);
        SehSafeReadU8(vstate_ptr + V04_VSTATE_OFF_OUT_OF_ACTIVE_ZONE, out_zone);
        in.is_light_transport = (is_light != 0);
        in.outer_fallback     = (outer_fb != 0);
        in.out_of_active_zone = (out_zone != 0);

        SehSafeReadF32(vstate_ptr + V04_VSTATE_OFF_FWD_SPEED, in.fwd_speed);
        SehSafeReadU64(vstate_ptr + V04_VSTATE_OFF_REV_UNSTUCK_END, in.rev_unstuck_end_tick);

        const InZoneGuardResult res = core.EvaluateInZoneGuard(
            in, &LiveCheckCaptureZoneCb, &LiveCheckActiveZoneCb, reinterpret_cast<void*>(dinput8_base));

        if (res.clear_arrived_flag) {
            *reinterpret_cast<uint8_t*>(vstate_ptr + V04_VSTATE_OFF_ARRIVED_FLAG) = 0u;
        } else if (res.set_arrived_flag) {
            *reinterpret_cast<uint8_t*>(vstate_ptr + V04_VSTATE_OFF_ARRIVED_FLAG) = 1u;
        }
        if (res.set_arrived_since_tick) {
            *reinterpret_cast<uint64_t*>(vstate_ptr + V04_VSTATE_OFF_ARRIVED_SINCE_TICK) = game_tick;
        }
        if (res.clear_relax_cap_zone) {
            *reinterpret_cast<uint8_t*>(vstate_ptr + V04_VSTATE_OFF_RELAX_CAP_ZONE) = 0u;
        }
        if (res.clear_current_blacklist) {
            ClearBlacklistSlot(vstate_ptr, current_goal);
        }
        if (res.extend_macro_prog_tick) {
            *reinterpret_cast<uint64_t*>(vstate_ptr + V04_VSTATE_OFF_MACRO_PROG_TICK) = game_tick + 600ULL;
        }
        if (res.clear_temp_obstacles) {
            uintptr_t obs_begin = 0;
            if (SehSafeReadPtr(vstate_ptr + V04_VSTATE_OFF_TEMP_OBS_BEGIN, obs_begin)) {
                *reinterpret_cast<uintptr_t*>(vstate_ptr + V04_VSTATE_OFF_TEMP_OBS_END) = obs_begin;
            }
        }
        if (res.trigger_repath_now) {
            *reinterpret_cast<uint64_t*>(vstate_ptr + V04_VSTATE_OFF_NEXT_REPATH_TICK) = game_tick;
        }
        if (res.truncate_reverse_unstuck) {
            *reinterpret_cast<uint64_t*>(vstate_ptr + V04_VSTATE_OFF_REV_UNSTUCK_END) = game_tick;
        }
        if (res.update_dest_pos) {
            inout_dest_pos[0] = res.new_dest_pos[0];
            inout_dest_pos[1] = res.new_dest_pos[1];
            inout_dest_pos[2] = res.new_dest_pos[2];
            auto* vs_dest = reinterpret_cast<float*>(vstate_ptr + V04_VSTATE_OFF_DEST_POS);
            vs_dest[0] = res.new_dest_pos[0];
            vs_dest[1] = res.new_dest_pos[1];
            vs_dest[2] = res.new_dest_pos[2];
        }
        if (res.clear_path_for_shift) {
            SehCallClearVehPath(dinput8_base, bot_idx);
        }

        return res.action;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++core.State().seh_exceptions;
        return 1;
    }
}

static void SehApplyRouteANerf(int32_t bot_idx, uintptr_t turret_state, V04RouteANerfCtx* ctx,
                               uintptr_t bf1_exe_base, uint64_t game_tick) {
    (void)bf1_exe_base;
    auto& core = GetV04VehCore();
    __try {
        if (core.State().enable == 0 || ctx == nullptr) return;
        uintptr_t target_ptr = 0;
        uint8_t is_veh = 0;
        if (IsPlausiblePtr(turret_state)) {
            SehSafeReadPtr(turret_state + 0x10u, target_ptr);
            SehSafeReadU8(turret_state + 0x24u, is_veh);
        }
        core.ApplyRouteANerfCore(bot_idx, target_ptr, is_veh != 0, ctx, game_tick);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++core.State().seh_exceptions;
    }
}

static bool SehReadAsciiString(uintptr_t ptr, char* out_buf, size_t max_len);
static TurretArcLimits ResolveTurretArcLimitsLive(uintptr_t veh_entity, uintptr_t turret_comp,
                                                  float default_deg_override);

static void SehApplyRouteBAim(int32_t bot_idx, uintptr_t slot_state, V04RouteBAimCtx* ctx,
                              uintptr_t bf1_exe_base, uint64_t game_tick) {
    auto& core = GetV04VehCore();
    __try {
        if (core.State().enable == 0 || ctx == nullptr) return;
        uintptr_t target_ptr = 0;
        if (IsPlausiblePtr(slot_state)) {
            SehSafeReadPtr(slot_state + 0x10u, target_ptr);
        }
        bool seh_hit = false;
        const bool is_infantry = ClassifyTargetIsInfantry(target_ptr, bf1_exe_base, seh_hit);
        if (seh_hit) {
            ++core.State().seh_exceptions;
        }
        // Evaluate hull-relative firing arc BEFORE aim perturbation using VehCtx ([rbp-0x28])
        if (IsPlausiblePtr(ctx->veh_ctx_ptr)) {
            uintptr_t veh_entity = 0;
            if (SehSafeReadPtr(ctx->veh_ctx_ptr + 0x00u, veh_entity) && IsPlausiblePtr(veh_entity)) {
                if ((core.State().flags & V04_VEH_FLAG_TURRET_ARC_GUARD) != 0) {
                    float fwd_x = 0.0f, fwd_z = 0.0f;
                    if (SehSafeReadF32(ctx->veh_ctx_ptr + 0x40u, fwd_x) &&
                        SehSafeReadF32(ctx->veh_ctx_ptr + 0x48u, fwd_z)) {
                        const TurretArcLimits lim = ResolveTurretArcLimitsLive(
                            veh_entity, 0, core.State().turret_arc_default_deg);
                        core.EvaluateHullArcCore(bot_idx, ctx->seat_idx, lim,
                                                 ctx->aim_x - ctx->muz_x, ctx->aim_z - ctx->muz_z,
                                                 fwd_x, fwd_z, game_tick);
                    }
                }
            }
        }
        core.ApplyRouteBAimCore(bot_idx, target_ptr, is_infantry, ctx, game_tick);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++core.State().seh_exceptions;
    }
}

static void SehScaleRouteBTurn(int32_t bot_idx, V04RouteBTurnCtx* ctx) {
    auto& core = GetV04VehCore();
    __try {
        if (core.State().enable == 0 || ctx == nullptr) return;
        core.ScaleRouteBTurnCore(bot_idx, ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++core.State().seh_exceptions;
    }
}

static int32_t SehFilterRouteBFire(int32_t bot_idx, int32_t seat_idx, int32_t slot_idx,
                                   int32_t veh_category, uintptr_t slot_state, uint64_t game_tick) {
    auto& core = GetV04VehCore();
    __try {
        if (core.State().enable == 0) return 1;
        uintptr_t target_ptr = 0;
        bool has_target = false;
        if (IsPlausiblePtr(slot_state) && SehSafeReadPtr(slot_state + 0x10u, target_ptr)) {
            has_target = true;
        }
        return core.FilterRouteBFireCore(bot_idx, seat_idx, slot_idx, veh_category,
                                         target_ptr, has_target, game_tick);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++core.State().seh_exceptions;
        return 1;
    }
}

static int32_t SehGetOffgraphCreepCmd(int32_t bot_idx, float* out_throttle, float* out_steer) {
    auto& core = GetV04VehCore();
    __try {
        if (core.State().enable == 0) return 0;
        return core.GetOffgraphCreepCmd(bot_idx, out_throttle, out_steer) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++core.State().seh_exceptions;
        return 0;
    }
}

static bool SehReadAsciiString(uintptr_t ptr, char* out_buf, size_t max_len) {
    if (!IsPlausibleBytePtr(ptr) || out_buf == nullptr || max_len < 2) return false;
    __try {
        const char* s = reinterpret_cast<const char*>(ptr);
        size_t i = 0;
        for (; i + 1 < max_len; ++i) {
            char ch = s[i];
            if (ch == '\0') break;
            if (static_cast<unsigned char>(ch) < 0x20 || static_cast<unsigned char>(ch) > 0x7E) {
                return false;
            }
            out_buf[i] = ch;
        }
        out_buf[i] = '\0';
        return i > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static TurretArcLimits ResolveTurretArcLimitsLive(uintptr_t veh_entity, uintptr_t turret_comp,
                                                  float default_deg_override) {
    TurretArcLimits lim{};
    constexpr float kDeg2Rad = kPi / 180.0f;
    if (std::isfinite(default_deg_override) && default_deg_override > 1.0f && default_deg_override < 179.0f) {
        lim.has_yaw_limit = true;
        lim.min_yaw_rad   = -default_deg_override * kDeg2Rad;
        lim.max_yaw_rad   =  default_deg_override * kDeg2Rad;
        return lim;
    }

    // 1) Engine-native AimRotationBoneComponentData::FreeLookAimingConstraints
    //    turret_comp + 0x30/0x38 = child vector of AimRotationBoneComponent* (r14)
    //    *(r14 - 0x20) = AimRotationBoneComponentData*: +0x76 ApplyYaw, +0x7C..0x88 Min/MaxYaw/Pitch (deg)
    if (IsPlausiblePtr(turret_comp)) {
        uintptr_t vec_begin = 0, vec_end = 0;
        if (SehSafeReadPtr(turret_comp + 0x30u, vec_begin) &&
            SehSafeReadPtr(turret_comp + 0x38u, vec_end) &&
            IsPlausiblePtr(vec_begin) && vec_end > vec_begin) {
            const size_t n = std::min<size_t>(16u, static_cast<size_t>(vec_end - vec_begin) / 8u);
            for (size_t i = 0; i < n; ++i) {
                uintptr_t bone_comp = 0;
                if (!SehSafeReadPtr(vec_begin + i * 8u, bone_comp) || !IsPlausiblePtr(bone_comp) ||
                    bone_comp < 0x10020ULL) {
                    continue;
                }
                uintptr_t bone_data = 0;
                if (!SehSafeReadPtr(bone_comp - 0x20u, bone_data) || !IsPlausiblePtr(bone_data)) {
                    continue;
                }
                uint8_t apply_yaw = 0;
                if (!SehSafeReadU8(bone_data + 0x76u, apply_yaw) || apply_yaw == 0) {
                    continue;
                }
                float min_y = 0.0f, max_y = 0.0f, min_p = 0.0f, max_p = 0.0f;
                if (SehSafeReadF32(bone_data + 0x7Cu, min_y) &&
                    SehSafeReadF32(bone_data + 0x80u, max_y) &&
                    min_y < max_y && min_y >= -180.0f && max_y <= 180.0f) {
                    const float span = max_y - min_y;
                    if (span >= 10.0f && span < 350.0f) {
                        lim.has_yaw_limit = true;
                        lim.min_yaw_rad   = min_y * kDeg2Rad;
                        lim.max_yaw_rad   = max_y * kDeg2Rad;
                        if (SehSafeReadF32(bone_data + 0x84u, min_p) &&
                            SehSafeReadF32(bone_data + 0x88u, max_p) &&
                            min_p < max_p && min_p >= -89.0f && max_p <= 89.0f &&
                            (max_p - min_p) >= 5.0f) {
                            lim.has_pitch_limit = true;
                            lim.min_pitch_rad   = min_p * kDeg2Rad;
                            lim.max_pitch_rad   = max_p * kDeg2Rad;
                        }
                        return lim;
                    }
                }
            }
        }
    }

    // 2) Fallback: VehicleEntityData::NameSid (*(*(veh_entity + 0x30) + 0x2F8))
    if (IsPlausiblePtr(veh_entity)) {
        uintptr_t veh_data = 0;
        uintptr_t name_ptr = 0;
        if (SehSafeReadPtr(veh_entity + 0x30u, veh_data) && IsPlausiblePtr(veh_data) &&
            SehSafeReadPtr(veh_data + 0x2F8u, name_ptr)) {
            char name_buf[64] = {};
            if (SehReadAsciiString(name_ptr, name_buf, sizeof(name_buf))) {
                return V04VehCore::ClassifyVehicleArcFromName(name_buf);
            }
        }
    }
    return lim;
}

static void SehClampTurretArc(uintptr_t /*veh_entity*/, uintptr_t turret_comp,
                              float* inout_yaw, float* /*inout_pitch*/,
                              int32_t bot_idx, uint64_t game_tick) {
    auto& core = GetV04VehCore();
    __try {
        if (core.State().enable == 0 || (core.State().flags & V04_VEH_FLAG_TURRET_ARC_GUARD) == 0) {
            return;
        }
        if (inout_yaw == nullptr || !IsPlausiblePtr(turret_comp)) return;
        float old_yaw = 0.0f;
        if (!SehSafeReadF32(turret_comp + 0xA0u, old_yaw)) return;
        core.ClampTurretArcIfOutOfArc(bot_idx, old_yaw, inout_yaw, game_tick);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++core.State().seh_exceptions;
    }
}

} // namespace v04_veh

// =========================================================================
// C ABI Exports
// =========================================================================
V04_VEH_API v04_veh::V04VehSharedState* V04Veh_GetSharedState() {
    return &v04_veh::GetV04VehCore().State();
}

V04_VEH_API int V04Veh_ShouldAllowTurretFire(int bot_idx, uint64_t game_tick) {
    v04_veh::ActiveCallGuard g(&v04_veh::GetV04VehCore().State().active_calls);
    return v04_veh::SehShouldAllowTurretFire(bot_idx, game_tick);
}

V04_VEH_API int V04Veh_ProcessSelfRepair(int bot_idx, uintptr_t vstate_ptr, uintptr_t entry_input,
                                         uintptr_t bf1_exe_base, uint64_t game_tick) {
    v04_veh::ActiveCallGuard g(&v04_veh::GetV04VehCore().State().active_calls);
    return v04_veh::SehProcessSelfRepair(bot_idx, vstate_ptr, entry_input, bf1_exe_base, game_tick);
}

V04_VEH_API float V04Veh_GetTankCornerCos(float orig_cos) {
    v04_veh::ActiveCallGuard g(&v04_veh::GetV04VehCore().State().active_calls);
    return v04_veh::SehGetTankCornerCos(orig_cos);
}

V04_VEH_API float V04Veh_GetPlaneExtendDist(float orig_dist) {
    v04_veh::ActiveCallGuard g(&v04_veh::GetV04VehCore().State().active_calls);
    return v04_veh::SehGetPlaneExtendDist(orig_dist);
}

V04_VEH_API int V04Veh_FilterTankBail(int bot_idx, int exit_reason, int want_bail, int is_non_tank,
                                      uintptr_t vstate_arr_ptr, uint64_t game_tick) {
    v04_veh::ActiveCallGuard g(&v04_veh::GetV04VehCore().State().active_calls);
    return v04_veh::SehFilterTankBail(bot_idx, exit_reason, want_bail, is_non_tank, vstate_arr_ptr, game_tick);
}

V04_VEH_API int32_t V04Veh_SelectPushGoal(int32_t bot_idx, uintptr_t vstate_ptr, const float* veh_pos,
                                          float* out_dest_pos, uintptr_t dinput8_base, uint64_t game_tick) {
    v04_veh::ActiveCallGuard g(&v04_veh::GetV04VehCore().State().active_calls);
    return v04_veh::SehSelectPushGoal(bot_idx, vstate_ptr, veh_pos, out_dest_pos, dinput8_base, game_tick);
}

V04_VEH_API int32_t V04Veh_GuardInZonePush(int32_t bot_idx, uintptr_t vstate_ptr, const float* veh_pos,
                                           float* inout_dest_pos, uintptr_t dinput8_base, uint64_t game_tick) {
    v04_veh::ActiveCallGuard g(&v04_veh::GetV04VehCore().State().active_calls);
    return v04_veh::SehGuardInZonePush(bot_idx, vstate_ptr, veh_pos, inout_dest_pos, dinput8_base, game_tick);
}

V04_VEH_API void V04Veh_ApplyRouteANerf(int32_t bot_idx, uintptr_t turret_state,
                                        v04_veh::V04RouteANerfCtx* ctx, uintptr_t bf1_exe_base,
                                        uint64_t game_tick) {
    v04_veh::ActiveCallGuard g(&v04_veh::GetV04VehCore().State().active_calls);
    v04_veh::SehApplyRouteANerf(bot_idx, turret_state, ctx, bf1_exe_base, game_tick);
}

V04_VEH_API void V04Veh_ApplyRouteBAim(int32_t bot_idx, uintptr_t slot_state,
                                       v04_veh::V04RouteBAimCtx* ctx, uintptr_t bf1_exe_base,
                                       uint64_t game_tick) {
    v04_veh::ActiveCallGuard g(&v04_veh::GetV04VehCore().State().active_calls);
    v04_veh::SehApplyRouteBAim(bot_idx, slot_state, ctx, bf1_exe_base, game_tick);
}

V04_VEH_API void V04Veh_ScaleRouteBTurn(int32_t bot_idx, v04_veh::V04RouteBTurnCtx* ctx) {
    v04_veh::ActiveCallGuard g(&v04_veh::GetV04VehCore().State().active_calls);
    v04_veh::SehScaleRouteBTurn(bot_idx, ctx);
}

V04_VEH_API int32_t V04Veh_FilterRouteBFire(int32_t bot_idx, int32_t seat_idx, int32_t slot_idx,
                                            int32_t veh_category, uintptr_t slot_state, uint64_t game_tick) {
    v04_veh::ActiveCallGuard g(&v04_veh::GetV04VehCore().State().active_calls);
    return v04_veh::SehFilterRouteBFire(bot_idx, seat_idx, slot_idx, veh_category, slot_state, game_tick);
}

V04_VEH_API int32_t V04Veh_GetOffgraphCreepCmd(int32_t bot_idx, float* out_throttle, float* out_steer) {
    v04_veh::ActiveCallGuard g(&v04_veh::GetV04VehCore().State().active_calls);
    return v04_veh::SehGetOffgraphCreepCmd(bot_idx, out_throttle, out_steer);
}

V04_VEH_API void V04Veh_ClampTurretArc(uintptr_t veh_entity, uintptr_t turret_comp,
                                       float* inout_yaw, float* inout_pitch,
                                       int32_t bot_idx, uint64_t game_tick) {
    v04_veh::ActiveCallGuard g(&v04_veh::GetV04VehCore().State().active_calls);
    v04_veh::SehClampTurretArc(veh_entity, turret_comp, inout_yaw, inout_pitch, bot_idx, game_tick);
}

#ifdef V04_VEH_BUILD_DLL
BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
    }
    return TRUE;
}
#endif
