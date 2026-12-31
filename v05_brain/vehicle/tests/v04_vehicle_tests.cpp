#include "v04_vehicle_shared.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
int g_pass = 0, g_fail = 0;
void Check(bool ok, const char* name) {
    if (ok) { ++g_pass; std::printf("[PASS] %s\n", name); }
    else    { ++g_fail; std::printf("[FAIL] %s\n", name); }
}

void Test1_AbiAndTransparentEnableZero() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    auto* s = V04Veh_GetSharedState();
    float ty = 3.0f, tp = 0.0f;
    V04Veh_ClampTurretArc(0, 0, &ty, &tp, 5, 100);
    bool ok = s && s->magic == v04_veh::V04_VEH_MAGIC &&
              s->version == v04_veh::V04_VEH_VERSION &&
              s->version == 5u &&
              s->flags == v04_veh::V04_VEH_FLAGS_DEFAULT &&
              s->flags == v04_veh::V04_VEH_FLAGS_S53_MINIMAL &&
              s->enable == 0 &&
              std::fabs(ty - 3.0f) < 1e-5f &&
              V04Veh_ShouldAllowTurretFire(5, 100) == 1 &&
              std::fabs(V04Veh_GetTankCornerCos(0.45f) - 0.45f) < 1e-5f &&
              std::fabs(V04Veh_GetPlaneExtendDist(120.0f) - 120.0f) < 1e-5f &&
              V04Veh_FilterRouteBFire(5, 1, 0, 2, 0, 100) == 1 &&
              s->active_calls == 0;
    Check(ok, "Test1_AbiAndTransparentEnableZero");
}

void Test2_TurretBurst16Fire5PauseAndAutoYield() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    c.State().enable = 1;
    c.State().flags = v04_veh::V04_VEH_FLAGS_LEGACY_ALL;

    // With default bit 8 (NERF_SPLASH_RATE) enabled, V10 must yield ConceptPitch (always 1)
    bool yield_ok = true;
    for (uint64_t t = 1; t <= 25; ++t) {
        if (V04Veh_ShouldAllowTurretFire(3, t) != 1) yield_ok = false;
    }

    // With bit 8 cleared, V10 falls back to legacy 16-fire / 5-pause idempotent cycle
    c.Reset();
    c.State().enable = 1;
    c.State().flags = v04_veh::V04_VEH_FLAGS_LEGACY_ALL & ~v04_veh::V04_VEH_FLAG_NERF_SPLASH_RATE;
    int allowed = 0, paused = 0;
    for (uint64_t t = 1; t <= 21; ++t) {
        int a1 = V04Veh_ShouldAllowTurretFire(3, t);
        int a2 = V04Veh_ShouldAllowTurretFire(3, t); // same tick (V10a + V10b) must match
        if (a1 != a2) { Check(false, "Test2_SameTickMismatch"); return; }
        if (a1) ++allowed; else ++paused;
    }
    Check(yield_ok && allowed == 16 && paused == 5 && c.State().active_calls == 0,
          "Test2_TurretBurst16Fire5PauseAndAutoYield");
}

void Test3_SelfRepairSafeDelayHitInterruptAndPushSynergy() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    c.State().enable = 1;
    c.State().flags = v04_veh::V04_VEH_FLAGS_LEGACY_ALL;
    // Take hit at tick 100 (100 -> 70) -> must NOT repair until 100 + 45 = 145
    bool r0 = c.EvaluateSelfRepair(7, 100.0f, 100.0f, 99);
    bool r1 = c.EvaluateSelfRepair(7, 70.0f, 100.0f, 100);
    bool r2 = c.EvaluateSelfRepair(7, 70.0f, 100.0f, 144);
    bool r3 = c.EvaluateSelfRepair(7, 70.0f, 100.0f, 145);
    bool r4 = c.EvaluateSelfRepair(7, 99.0f, 100.0f, 200); // stops at >= 98%

    // Push synergy: outside zone <40m with 60% HP (>38%) suppresses mid-push repair even after safe_delay;
    // 30% HP (<=38%) allows emergency repair after its shortened safe_delay
    c.SetPushStateForTest(7, 1, false, 25.0f);
    c.EvaluateSelfRepair(7, 60.0f, 100.0f, 300); // damage at 300
    bool sup_ok = !c.EvaluateSelfRepair(7, 60.0f, 100.0f, 350); // past 45t safe_delay, still suppressed by push synergy
    c.EvaluateSelfRepair(7, 30.0f, 100.0f, 400); // damage at 400
    bool crit_ok = c.EvaluateSelfRepair(7, 30.0f, 100.0f, 425); // past 22t critical safe_delay, emergency repair allowed

    Check(!r0 && !r1 && !r2 && r3 && !r4 && sup_ok && crit_ok,
          "Test3_SelfRepairSafeDelayHitInterruptAndPushSynergy");
}

void Test4_TankCornerAndAirExtendActive() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    c.State().enable = 1;
    c.State().flags = v04_veh::V04_VEH_FLAGS_LEGACY_ALL;
    float cosv = V04Veh_GetTankCornerCos(0.45f);
    float dist = V04Veh_GetPlaneExtendDist(120.0f);
    Check(std::fabs(cosv - 0.35f) < 1e-5f && std::fabs(dist - 58.0f) < 1e-5f && c.State().active_calls == 0,
          "Test4_TankCornerAndAirExtendActive");
}

void Test5_V3TankNoBailAndOtherPassthrough() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    c.State().enable = 1;
    c.State().flags = v04_veh::V04_VEH_FLAGS_LEGACY_ALL;
    int a1 = V04Veh_FilterTankBail(4, 3, 0, 0, 0, 1000);
    int a2 = V04Veh_FilterTankBail(4, 0, 1, 0, 0, 1001);
    int a3 = V04Veh_FilterTankBail(5, 3, 0, 1, 0, 1002);
    int a4 = V04Veh_FilterTankBail(6, 0, 0, 0, 0, 1003);
    Check(a1 == 0 && a2 == 0 && a3 == 1 && a4 == 1 &&
          c.State().bail_calls == 3 && c.State().bail_blocked_tanks == 2 &&
          c.State().bail_allowed_other == 1 && c.State().active_calls == 0,
          "Test5_V3TankNoBailAndOtherPassthrough");
}

void Test6_V3NeverWritesD90AndSoftClearsObstacleCageOn180tCooldown() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    c.State().enable = 1;
    c.State().flags = v04_veh::V04_VEH_FLAGS_LEGACY_ALL;

    // Allocate synthetic VehicleState array for bot_idx = 2
    std::vector<uint8_t> vstates(4 * v04_veh::V04_VSTATE_STRIDE, 0);
    const uintptr_t arr_ptr = reinterpret_cast<uintptr_t>(vstates.data());
    const uintptr_t vs2 = arr_ptr + 2u * v04_veh::V04_VSTATE_STRIDE;

    const uintptr_t fake_obs_begin = 0x0000000123450000ULL;
    const uintptr_t fake_obs_end   = fake_obs_begin + 5u * 32u;
    *reinterpret_cast<uintptr_t*>(vs2 + v04_veh::V04_VSTATE_OFF_TEMP_OBS_BEGIN)   = fake_obs_begin;
    *reinterpret_cast<uintptr_t*>(vs2 + v04_veh::V04_VSTATE_OFF_TEMP_OBS_END)     = fake_obs_end;
    *reinterpret_cast<uint64_t*>(vs2 + v04_veh::V04_VSTATE_OFF_REV_UNSTUCK_END)   = 1050ULL;
    *reinterpret_cast<uint64_t*>(vs2 + v04_veh::V04_VSTATE_OFF_NEXT_REPATH_TICK)  = 2000ULL;
    *reinterpret_cast<uintptr_t*>(vs2 + v04_veh::V04_VSTATE_OFF_ASYNC_PATH_TASK)  = 0ULL;

    // During native reverse window (1000 < 1050): must NOT touch +0xD90 and must NOT clear cage
    int b0 = V04Veh_FilterTankBail(2, 3, 0, 0, arr_ptr, 1000ULL);
    bool rev_untouched = (*reinterpret_cast<uint64_t*>(vs2 + v04_veh::V04_VSTATE_OFF_REV_UNSTUCK_END) == 1050ULL);
    bool cage_still_full = (*reinterpret_cast<uintptr_t*>(vs2 + v04_veh::V04_VSTATE_OFF_TEMP_OBS_END) == fake_obs_end);

    // After reverse window ends (1060 >= 1050): clears 5-obstacle cage, converges +0xC60, NEVER writes +0xD90
    int b1 = V04Veh_FilterTankBail(2, 3, 0, 0, arr_ptr, 1060ULL);
    bool rev_still_1050 = (*reinterpret_cast<uint64_t*>(vs2 + v04_veh::V04_VSTATE_OFF_REV_UNSTUCK_END) == 1050ULL);
    bool cage_cleared   = (*reinterpret_cast<uintptr_t*>(vs2 + v04_veh::V04_VSTATE_OFF_TEMP_OBS_END) == fake_obs_begin);
    bool repath_conv    = (*reinterpret_cast<uint64_t*>(vs2 + v04_veh::V04_VSTATE_OFF_NEXT_REPATH_TICK) == 1062ULL);

    // Within 180t cooldown (1200 < 1060+180): must NOT re-trigger clear
    *reinterpret_cast<uintptr_t*>(vs2 + v04_veh::V04_VSTATE_OFF_TEMP_OBS_END) = fake_obs_end;
    V04Veh_FilterTankBail(2, 3, 0, 0, arr_ptr, 1200ULL);
    bool cd_respected = (*reinterpret_cast<uintptr_t*>(vs2 + v04_veh::V04_VSTATE_OFF_TEMP_OBS_END) == fake_obs_end &&
                         c.State().v3_obstacle_cage_clears == 1);

    // After 180t cooldown (1240 >= 1060+180): clears again
    V04Veh_FilterTankBail(2, 3, 0, 0, arr_ptr, 1240ULL);
    bool cd_expired_clears = (*reinterpret_cast<uintptr_t*>(vs2 + v04_veh::V04_VSTATE_OFF_TEMP_OBS_END) == fake_obs_begin &&
                              c.State().v3_obstacle_cage_clears == 2);

    Check(b0 == 0 && b1 == 0 && rev_untouched && cage_still_full &&
          rev_still_1050 && cage_cleared && repath_conv && cd_respected && cd_expired_clears,
          "Test6_V3NeverWritesD90AndSoftClearsObstacleCageOn180tCooldown");
}

void Test7_V15aScoringMultiVehSplitAndInstantSwitch() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    c.State().enable = 1;
    c.State().flags = v04_veh::V04_VEH_FLAGS_LEGACY_ALL;

    const float veh_pos[3] = {0.0f, 0.0f, 0.0f};
    v04_veh::PushGoalCandidate cands[3];

    // Goal 0: Friendly 100% safe (not P0)
    cands[0].goal_idx = 0; cands[0].cp_ptr = 0x100000; cands[0].pos[0] = 10.0f;
    cands[0].owner_team = 1; cands[0].cap_progress = 100.0f; cands[0].enemy_near = 0; cands[0].is_active = true;

    // Goal 1: Enemy uncaptured at 100m, already has 2 friendly vehicles (+220m penalty)
    cands[1].goal_idx = 1; cands[1].cp_ptr = 0x200000; cands[1].pos[0] = 100.0f;
    cands[1].owner_team = 2; cands[1].cap_progress = 100.0f; cands[1].friendly_veh_count = 2; cands[1].is_active = true;

    // Goal 2: Enemy uncaptured at 180m, 0 friendly vehicles -> lower score than Goal 1 (180-350 = -170 vs 100+220-350 = -30)
    cands[2].goal_idx = 2; cands[2].cp_ptr = 0x300000; cands[2].pos[0] = 180.0f;
    cands[2].owner_team = 2; cands[2].cap_progress = 100.0f; cands[2].friendly_veh_count = 0; cands[2].is_active = true;

    // Current goal is 0 (friendly safe): must 0-tick switch to P0 Goal 2 (splitting away from congested Goal 1)
    auto d1 = c.EvaluatePushGoal(1, 1, 0, veh_pos, cands, 3, 500ULL);
    bool split_ok = (d1.best_goal == 2 && d1.should_switch && d1.is_p0 && c.State().push_flag_transitions == 1);

    // Now Goal 2 is captured to 100% friendly safe -> must 0-tick switch to remaining P0 Goal 1!
    cands[2].owner_team = 1; cands[2].cap_progress = 100.0f; cands[2].enemy_near = 0;
    auto d2 = c.EvaluatePushGoal(1, 1, 2, veh_pos, cands, 3, 501ULL);
    bool instant_ok = (d2.best_goal == 1 && d2.should_switch && c.State().push_flag_transitions == 2);

    Check(split_ok && instant_ok, "Test7_V15aScoringMultiVehSplitAndInstantSwitch");
}

struct MockZoneCtx {
    float center_x;
    float center_z;
    float radius;
};

bool MockInCaptureZone(uintptr_t, const float pos[3], void* user_ctx) {
    const auto* z = static_cast<const MockZoneCtx*>(user_ctx);
    const float dx = pos[0] - z->center_x;
    const float dz = pos[2] - z->center_z;
    return (dx * dx + dz * dz) <= (z->radius * z->radius);
}

bool MockInActiveZone(const float[3], int32_t, void*) { return true; }

void Test8_V15bOutsideGuardOffgraphCreepAndAntiReverseOut() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    c.State().enable = 1;
    c.State().flags = v04_veh::V04_VEH_FLAGS_LEGACY_ALL;

    MockZoneCtx zone{100.0f, 0.0f, 15.0f};
    v04_veh::InZoneGuardInput in{};
    in.bot_idx = 3;
    in.team = 1;
    in.current_goal = 1;
    in.cp_ptr = 0x200000;
    in.flag_pos[0] = 100.0f;
    in.veh_pos[0] = 70.0f; // 30m away -> outside 15m zone
    in.has_path = false;
    in.has_async_task = false;
    in.arrived_flag = true;
    in.game_tick = 1000ULL;

    // 1) Outside zone with premature arrived_flag=true -> clears arrived_flag & relax_cap_zone, returns FORCE_DRIVE (1)
    auto r0 = c.EvaluateInZoneGuard(in, &MockInCaptureZone, &MockInActiveZone, &zone);
    bool stop_cleared = (r0.action == 1 && r0.clear_arrived_flag && r0.clear_relax_cap_zone &&
                         c.State().push_premature_stop_cleared == 1);

    // 2) Empty path at +45t -> clears temp obstacles; at +60t -> activates offgraph creep & V12 returns 2
    in.arrived_flag = false;
    in.game_tick = 1045ULL;
    auto r45 = c.EvaluateInZoneGuard(in, &MockInCaptureZone, &MockInActiveZone, &zone);
    in.game_tick = 1060ULL;
    c.EvaluateInZoneGuard(in, &MockInCaptureZone, &MockInActiveZone, &zone);
    float thr = 0.0f, st = 0.0f;
    bool creep_ok = r45.clear_temp_obstacles && r45.trigger_repath_now &&
                    c.IsOffgraphCreepActive(3) &&
                    V04Veh_GetOffgraphCreepCmd(3, &thr, &st) == 1 &&
                    std::fabs(thr - 0.60f) < 1e-4f &&
                    V04Veh_ProcessSelfRepair(3, 0, 0, 0, 1060ULL) == 2 &&
                    c.State().push_offgraph_creeps == 1;

    // 3) Inside zone near edge (x=86.0f, heading +x) while reversing -> 1.8m rear probe (x=84.2f) is outside 15m zone -> truncates reverse!
    in.has_path = true;
    in.veh_pos[0] = 85.5f;
    in.game_tick = 1100ULL;
    c.EvaluateInZoneGuard(in, &MockInCaptureZone, &MockInActiveZone, &zone); // establish +x heading
    in.veh_pos[0] = 86.0f;
    in.rev_unstuck_end_tick = 1200ULL;
    in.game_tick = 1101ULL;
    auto rin = c.EvaluateInZoneGuard(in, &MockInCaptureZone, &MockInActiveZone, &zone);
    bool anti_rev_ok = (rin.truncate_reverse_unstuck && rin.action == 1); // still within 18t deep-entry cushion

    Check(stop_cleared && creep_ok && anti_rev_ok,
          "Test8_V15bOutsideGuardOffgraphCreepAndAntiReverseOut");
}

void Test9_V16bInfantryVsVehicleDriftGradingAndCloseFloor() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    c.State().enable = 1;

    // Test at 25m: infantry drift vs enemy vehicle drift (0.22x smaller)
    double inf_err_sum = 0.0;
    double veh_err_sum = 0.0;
    for (uint64_t t = 100; t < 160; ++t) {
        v04_veh::V04RouteBAimCtx ci{};
        ci.aim_x = 0.0f; ci.aim_y = 1.5f; ci.aim_z = 25.0f;
        ci.dist_3d = 25.0f;
        ci.muz_x = 0.0f; ci.muz_y = 1.5f; ci.muz_z = 0.0f;
        ci.dt = 1.0f / 30.0f; ci.seat_idx = 0; ci.slot_idx = 0; ci.veh_category = 2;
        c.ApplyRouteBAimCore(2, 0x11110000ULL, true, &ci, t);
        inf_err_sum += std::hypot(ci.aim_x, ci.aim_y - 1.5f);

        v04_veh::V04RouteBAimCtx cv{};
        cv.aim_x = 0.0f; cv.aim_y = 1.5f; cv.aim_z = 25.0f;
        cv.dist_3d = 25.0f;
        cv.muz_x = 0.0f; cv.muz_y = 1.5f; cv.muz_z = 0.0f;
        cv.dt = 1.0f / 30.0f; cv.seat_idx = 0; cv.slot_idx = 0; cv.veh_category = 2;
        c.ApplyRouteBAimCore(2, 0x22220000ULL, false, &cv, t);
        veh_err_sum += std::hypot(cv.aim_x, cv.aim_y - 1.5f);
    }

    // Close-range (<8m) infantry: NO artificial 0.45m miss forcefield (natural mild drift only)
    v04_veh::V04RouteBAimCtx cc{};
    cc.aim_x = 0.0f; cc.aim_y = 1.0f; cc.aim_z = 4.0f;
    cc.dist_3d = 4.0f;
    cc.muz_x = 0.0f; cc.muz_y = 1.0f; cc.muz_z = 0.0f;
    cc.dt = 1.0f / 30.0f; cc.seat_idx = 0; cc.slot_idx = 0; cc.veh_category = 2;
    c.ApplyRouteBAimCore(4, 0x33330000ULL, true, &cc, 200ULL);
    bool close_natural_ok = (std::fabs(cc.aim_x) < 0.35f);

    const double ratio = veh_err_sum / std::max(inf_err_sum, 1e-6);
    Check(inf_err_sum > 2.0 && ratio > 0.18 && ratio < 0.26 && close_natural_ok &&
          c.State().nerf_aim_perturbed_calls > 100,
          "Test9_V16bInfantryVsVehicleDriftGradingAndCloseFloor");
}

void Test10_V16cThreeChannelTurnCapAndHardFloorClamp() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    c.State().enable = 1;

    // 1) Normal main turret (0.62x): analog scaled, hw pre-clamped to +/- 4.5*dt*0.62 and +/- 3.0*dt*0.62
    v04_veh::V04RouteBTurnCtx ctx{};
    ctx.analog_yaw = 1.0f;
    ctx.analog_pitch = -1.0f;
    ctx.hw_local_yaw = 1.5f;
    ctx.hw_local_pitch = -1.5f;
    ctx.dt = 1.0f / 30.0f;
    ctx.seat_idx = 0;
    ctx.veh_category = 2;
    ctx.uses_auth_view_aim = 0;
    V04Veh_ScaleRouteBTurn(5, &ctx);

    const float exp_hw_yaw = 4.5f * (1.0f / 30.0f) * 0.85f;
    const float exp_hw_pit = 3.0f * (1.0f / 30.0f) * 0.85f;
    bool main_ok = (std::fabs(ctx.analog_yaw - 0.85f) < 1e-4f &&
                    std::fabs(ctx.analog_pitch + 0.85f) < 1e-4f &&
                    std::fabs(ctx.hw_local_yaw - exp_hw_yaw) < 1e-4f &&
                    std::fabs(ctx.hw_local_pitch + exp_hw_pit) < 1e-4f);

    // 2) Hard floor clamp: setting main_turn_scale=0.05f must clamp to >= 0.28f
    c.State().nerf_main_turn_scale = 0.05f;
    v04_veh::V04RouteBTurnCtx ctx2{};
    ctx2.analog_yaw = 1.0f;
    ctx2.hw_local_yaw = 1.0f;
    ctx2.dt = 1.0f / 30.0f;
    ctx2.seat_idx = 0;
    ctx2.veh_category = 2;
    V04Veh_ScaleRouteBTurn(5, &ctx2);
    bool floor_ok = (std::fabs(ctx2.analog_yaw - 0.28f) < 1e-4f);

    // 3) Aircraft (veh_category == 5) exempt when nerf_apply_aircraft == 0
    v04_veh::V04RouteBTurnCtx air{};
    air.analog_yaw = 1.0f;
    air.hw_local_yaw = 1.0f;
    air.dt = 1.0f / 30.0f;
    air.seat_idx = 1;
    air.veh_category = 5;
    V04Veh_ScaleRouteBTurn(5, &air);
    bool air_exempt = (std::fabs(air.analog_yaw - 1.0f) < 1e-5f && std::fabs(air.hw_local_yaw - 1.0f) < 1e-5f);

    Check(main_ok && floor_ok && air_exempt && c.State().active_calls == 0,
          "Test10_V16cThreeChannelTurnCapAndHardFloorClamp");
}

void Test11_V16dSwitchCooldownAntiFlickerCannonBurstExemptAndAircraftExempt() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    c.State().enable = 1;

    // 1) Main cannon (seat 0, slot 0): first acquire infantry -> 3t delay
    v04_veh::V04RouteBAimCtx aim{};
    aim.aim_z = 25.0f; aim.dist_3d = 25.0f; aim.dt = 1.0f / 30.0f;
    aim.seat_idx = 0; aim.slot_idx = 0; aim.veh_category = 2;
    c.ApplyRouteBAimCore(6, 0xAAAA0000ULL, true, &aim, 100ULL);
    bool acq_blocked = (c.FilterRouteBFireCore(6, 0, 0, 2, 0xAAAA0000ULL, true, 102ULL) == 0);
    bool acq_passed  = (c.FilterRouteBFireCore(6, 0, 0, 2, 0xAAAA0000ULL, true, 103ULL) == 1);

    // 2) Anti-flicker: same target lost for 15t (<=45t) and re-acquired -> 0 cooldown penalty!
    c.ApplyRouteBAimCore(6, 0ULL, true, &aim, 120ULL);
    c.ApplyRouteBAimCore(6, 0xAAAA0000ULL, true, &aim, 135ULL);
    bool anti_flicker_ok = (c.FilterRouteBFireCore(6, 0, 0, 2, 0xAAAA0000ULL, true, 135ULL) == 1);

    // 3) Main cannon exempt from 28t/2t MG burst chopping (fires continuously for 30 ticks)
    bool cannon_no_burst = true;
    for (uint64_t t = 140; t < 170; ++t) {
        if (c.FilterRouteBFireCore(6, 0, 0, 2, 0xAAAA0000ULL, true, t) != 1) cannon_no_burst = false;
    }

    // 4) Switch to different target -> triggers ~6t (+/-15% -> 5..7t) cooldown
    c.ApplyRouteBAimCore(6, 0xBBBB0000ULL, true, &aim, 200ULL);
    bool switch_blocked = (c.FilterRouteBFireCore(6, 0, 0, 2, 0xBBBB0000ULL, true, 203ULL) == 0);
    bool switch_cleared = (c.FilterRouteBFireCore(6, 0, 0, 2, 0xBBBB0000ULL, true, 210ULL) == 1);

    // 5) Gunner MG (seat 1, slot 0) vs infantry: after 3t acquire, 18t fire + 8t pause cycle
    v04_veh::V04RouteBAimCtx mg_aim{};
    mg_aim.aim_z = 20.0f; mg_aim.dist_3d = 20.0f; mg_aim.dt = 1.0f / 30.0f;
    mg_aim.seat_idx = 1; mg_aim.slot_idx = 0; mg_aim.veh_category = 2;
    c.ApplyRouteBAimCore(8, 0xCCCC0000ULL, true, &mg_aim, 300ULL);
    int mg_fire = 0, mg_pause = 0;
    for (uint64_t t = 303; t < 303 + 26; ++t) {
        if (c.FilterRouteBFireCore(8, 1, 0, 2, 0xCCCC0000ULL, true, t) == 1) ++mg_fire;
        else ++mg_pause;
    }
    bool mg_burst_ok = (mg_fire == 18 && mg_pause == 8 && c.State().nerf_burst_fire_blocked == 8);

    // 6) Aircraft (veh_category == 5) exempt when nerf_apply_aircraft == 0
    bool air_fire_ok = (c.FilterRouteBFireCore(8, 1, 0, 5, 0xDDDD0000ULL, true, 320ULL) == 1);

    Check(acq_blocked && acq_passed && anti_flicker_ok && cannon_no_burst &&
          switch_blocked && switch_cleared && mg_burst_ok && air_fire_ok &&
          c.State().nerf_target_switches == 1 && c.State().nerf_switch_fire_blocked > 0,
          "Test11_V16dSwitchCooldownAntiFlickerCannonBurstExemptAndAircraftExempt");
}

void Test12_ForcedReverseUnstuckAndRearHopelessStuckBail() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    c.State().enable = 1;
    c.State().flags = v04_veh::V04_VEH_FLAGS_LEGACY_ALL;

    // 1) Default push_multi_veh_penalty_m == 190.0f
    const bool pen_ok = (std::fabs(c.State().push_multi_veh_penalty_m - 190.0f) < 1e-5f);

    // 2) Forced reverse unstuck: in_zone == 0, <2.5m displacement for >=90t -> -0.85f reverse / +0.80f forward alternation
    MockZoneCtx zone{200.0f, 0.0f, 15.0f};
    v04_veh::InZoneGuardInput in{};
    in.bot_idx = 10;
    in.team = 1;
    in.current_goal = 1;
    in.cp_ptr = 0x200000;
    in.flag_pos[0] = 200.0f;
    in.has_path = true;
    in.has_async_task = false;

    for (uint64_t t = 1000ULL; t < 1090ULL; ++t) {
        in.veh_pos[0] = ((t & 1ULL) != 0ULL) ? 0.5f : 0.0f;
        in.game_tick = t;
        c.EvaluateInZoneGuard(in, &MockInCaptureZone, &MockInActiveZone, &zone);
    }
    const bool not_yet = (V04Veh_ProcessSelfRepair(10, 0, 0, 0, 1089ULL) == 0);

    // At 90t (3.0s): phase 0, cycle 0 -> throttle -0.85f, steer -1.0f
    in.veh_pos[0] = 0.0f;
    in.game_tick = 1090ULL;
    c.EvaluateInZoneGuard(in, &MockInCaptureZone, &MockInActiveZone, &zone);
    float thr0 = 0.0f, st0 = 0.0f;
    const bool p0c0_ok = (V04Veh_ProcessSelfRepair(10, 0, 0, 0, 1090ULL) == 2 &&
                          V04Veh_GetOffgraphCreepCmd(10, &thr0, &st0) == 1 &&
                          std::fabs(thr0 + 0.85f) < 1e-4f && std::fabs(st0 + 1.0f) < 1e-4f);

    // At +75t (phase 1, cycle 0): throttle +0.80f, steer +0.75f
    in.game_tick = 1165ULL;
    c.EvaluateInZoneGuard(in, &MockInCaptureZone, &MockInActiveZone, &zone);
    float thr1 = 0.0f, st1 = 0.0f;
    const bool p1c0_ok = (V04Veh_GetOffgraphCreepCmd(10, &thr1, &st1) == 1 &&
                          std::fabs(thr1 - 0.80f) < 1e-4f && std::fabs(st1 - 0.75f) < 1e-4f);

    // At +150t (phase 0, cycle 1): throttle -0.85f, steer +1.0f
    in.game_tick = 1240ULL;
    c.EvaluateInZoneGuard(in, &MockInCaptureZone, &MockInActiveZone, &zone);
    float thr2 = 0.0f, st2 = 0.0f;
    const bool p0c1_ok = (V04Veh_GetOffgraphCreepCmd(10, &thr2, &st2) == 1 &&
                          std::fabs(thr2 + 0.85f) < 1e-4f && std::fabs(st2 - 1.0f) < 1e-4f);

    // At +225t (phase 1, cycle 1): throttle +0.80f, steer -0.75f
    in.game_tick = 1315ULL;
    c.EvaluateInZoneGuard(in, &MockInCaptureZone, &MockInActiveZone, &zone);
    float thr3 = 0.0f, st3 = 0.0f;
    const bool p1c1_ok = (V04Veh_GetOffgraphCreepCmd(10, &thr3, &st3) == 1 &&
                          std::fabs(thr3 - 0.80f) < 1e-4f && std::fabs(st3 + 0.75f) < 1e-4f);

    // Escape >= 4.0m clears force_unstuck_active
    in.veh_pos[0] = 4.5f;
    in.game_tick = 1320ULL;
    c.EvaluateInZoneGuard(in, &MockInCaptureZone, &MockInActiveZone, &zone);
    float thr_esc = 0.0f, st_esc = 0.0f;
    const bool escaped_ok = (V04Veh_ProcessSelfRepair(10, 0, 0, 0, 1320ULL) == 0 &&
                             V04Veh_GetOffgraphCreepCmd(10, &thr_esc, &st_esc) == 0);

    // 3) Rear hopeless stuck bail (>65m away, <4.5m displacement for >=1050t -> V3 allows bail)
    v04_veh::InZoneGuardInput rear{};
    rear.bot_idx = 11;
    rear.team = 1;
    rear.current_goal = 1;
    rear.cp_ptr = 0x200000;
    rear.flag_pos[0] = 200.0f;
    rear.veh_pos[0] = 0.0f; // 200m > 65m
    rear.has_path = true;
    for (uint64_t t = 2000ULL; t <= 3049ULL; ++t) {
        rear.veh_pos[0] = ((t & 1ULL) != 0ULL) ? 1.0f : 0.0f;
        rear.game_tick = t;
        c.EvaluateInZoneGuard(rear, &MockInCaptureZone, &MockInActiveZone, &zone);
    }
    const bool bail_blocked_before = (V04Veh_FilterTankBail(11, 3, 0, 0, 0, 3049ULL) == 0);
    const uint64_t allowed_before = c.State().bail_allowed_other;
    rear.game_tick = 3050ULL;
    c.EvaluateInZoneGuard(rear, &MockInCaptureZone, &MockInActiveZone, &zone);
    const bool bail_allowed_after = (V04Veh_FilterTankBail(11, 3, 0, 0, 0, 3050ULL) == 1 &&
                                     c.State().bail_allowed_other == allowed_before + 1ULL);
    // Slot state reset after bail -> next bail call without re-accumulating is blocked
    const bool bail_reset_ok = (V04Veh_FilterTankBail(11, 3, 0, 0, 0, 3051ULL) == 0);

    // 4) Within 40m (<=55m) or in_zone==1: motionless 40s (1200t) MUST still forbid bail (return 0)
    v04_veh::InZoneGuardInput near_flag{};
    near_flag.bot_idx = 12;
    near_flag.team = 1;
    near_flag.current_goal = 1;
    near_flag.cp_ptr = 0x200000;
    near_flag.flag_pos[0] = 200.0f;
    near_flag.veh_pos[0] = 160.0f; // 40m <= 55m
    near_flag.has_path = true;

    v04_veh::InZoneGuardInput in_cap = near_flag;
    in_cap.bot_idx = 13;
    in_cap.veh_pos[0] = 200.0f; // in_zone == 1

    for (uint64_t t = 4000ULL; t <= 5200ULL; ++t) {
        near_flag.game_tick = t;
        in_cap.game_tick = t;
        c.EvaluateInZoneGuard(near_flag, &MockInCaptureZone, &MockInActiveZone, &zone);
        c.EvaluateInZoneGuard(in_cap, &MockInCaptureZone, &MockInActiveZone, &zone);
    }
    const bool near_no_bail   = (V04Veh_FilterTankBail(12, 3, 0, 0, 0, 5200ULL) == 0);
    const bool inzone_no_bail = (V04Veh_FilterTankBail(13, 3, 0, 0, 0, 5200ULL) == 0);

    Check(pen_ok && not_yet && p0c0_ok && p1c0_ok && p0c1_ok && p1c1_ok && escaped_ok &&
          bail_blocked_before && bail_allowed_after && bail_reset_ok &&
          near_no_bail && inzone_no_bail && c.State().active_calls == 0,
          "Test12_ForcedReverseUnstuckAndRearHopelessStuckBail");
}

void Test13_V17TurretArcClampAndOutOfArcFireBlock() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    c.State().enable = 1;

    // 1) NameSid classification: casemate tanks limited, 360-deg turrets unconstrained
    const auto lim_a7v     = v04_veh::V04VehCore::ClassifyVehicleArcFromName("ID_P_VNAME_HEAVYTANK_A7V");
    const auto lim_chamond = v04_veh::V04VehCore::ClassifyVehicleArcFromName("ID_P_VNAME_ASSAULTTANK_STCHAMOND");
    const auto lim_markv   = v04_veh::V04VehCore::ClassifyVehicleArcFromName("ID_P_VNAME_LANDSHIP_MARKV");
    const auto lim_fg      = v04_veh::V04VehCore::ClassifyVehicleArcFromName("ID_P_VNAME_FIELDGUN");
    const auto lim_ft17    = v04_veh::V04VehCore::ClassifyVehicleArcFromName("ID_P_VNAME_LIGHTTANK_FT17");
    const auto lim_ac      = v04_veh::V04VehCore::ClassifyVehicleArcFromName("ID_P_VNAME_ARMOREDCAR");
    const bool cls_ok = lim_a7v.has_yaw_limit && lim_chamond.has_yaw_limit &&
                        lim_markv.has_yaw_limit && lim_fg.has_yaw_limit &&
                        !lim_ft17.has_yaw_limit && !lim_ac.has_yaw_limit;

    // 2) St. Chamond facing world-east (fwd=(0.96, -0.27), world yaw=105.6 deg):
    //    Target straight ahead -> IN ARC! Zero clamp even though world yaw = 1.843 rad (105.6 deg)
    const bool ooa_front = c.EvaluateHullArcCore(14, 0, lim_chamond, 9.6f, -2.7f, 0.96f, -0.27f, 1000ULL);
    float y_world = 1.8434f;
    const bool c_front = c.ClampTurretArcIfOutOfArc(14, 1.80f, &y_world, 1000ULL);
    const bool front_ok = !ooa_front && !c_front && std::fabs(y_world - 1.8434f) < 1e-4f &&
                          (c.FilterRouteBFireCore(14, 0, 0, 2, 0, false, 1000ULL) == 1);

    // 3) St. Chamond with target directly behind hull -> OUT OF ARC!
    //    V16d blocks fire AND V17 freezes new_yaw back to old_yaw (prevents rear-hull spin)
    const bool ooa_back = c.EvaluateHullArcCore(14, 0, lim_chamond, -9.6f, 2.7f, 0.96f, -0.27f, 1005ULL);
    float y_spin = 2.05f;
    const bool c_back = c.ClampTurretArcIfOutOfArc(14, 1.8434f, &y_spin, 1005ULL);
    const bool back_ok = ooa_back && c_back && std::fabs(y_spin - 1.8434f) < 1e-4f &&
                         (c.FilterRouteBFireCore(14, 0, 0, 2, 0, false, 1006ULL) == 0) &&
                         (c.State().turret_arc_fire_blocked == 1);

    // 4) Passenger gunner (seat 1) is NOT blocked by driver casemate arc
    const bool seat1_ok = (c.FilterRouteBFireCore(14, 1, 0, 2, 0, false, 1006ULL) == 1);

    // 5) 360-deg FT-17 Light Tank with target 180 deg behind -> unconstrained
    const bool ooa_ft = c.EvaluateHullArcCore(15, 0, lim_ft17, -10.0f, 0.0f, 1.0f, 0.0f, 1007ULL);
    float y_ft = 3.14159f;
    const bool c_ft = c.ClampTurretArcIfOutOfArc(15, 0.0f, &y_ft, 1007ULL);
    const bool ft17_ok = !ooa_ft && !c_ft && std::fabs(y_ft - 3.14159f) < 1e-4f;

    Check(cls_ok && front_ok && back_ok && seat1_ok && ft17_ok &&
          c.State().turret_arc_clamped_calls == 1,
          "Test13_V17TurretArcClampAndOutOfArcFireBlock");
}

void Test14_S53MinimalFlagsAndOverHorizonInfantryCap() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();
    c.State().enable = 1;

    // 1) Default S5-3 minimal flags (0x5C0): legacy V11/V13c/V3 must be transparent passthrough
    const bool minimal_ok = (c.State().flags == 0x5C0u &&
                             std::fabs(V04Veh_GetTankCornerCos(0.45f) - 0.45f) < 1e-5f &&
                             std::fabs(V04Veh_GetPlaneExtendDist(120.0f) - 120.0f) < 1e-5f &&
                             V04Veh_FilterTankBail(4, 3, 0, 0, 0, 100ULL) == 1);

    // 2) Route B over-horizon anti-infantry cap (default 135m):
    //    Infantry at 160m blocked after acquire cd; infantry at 80m allowed; enemy vehicle at 220m allowed!
    v04_veh::V04RouteBAimCtx far_inf{};
    far_inf.aim_z = 160.0f; far_inf.dist_3d = 160.0f; far_inf.dt = 1.0f / 30.0f;
    far_inf.seat_idx = 0; far_inf.slot_idx = 0; far_inf.veh_category = 2;
    c.ApplyRouteBAimCore(20, 0x55550000ULL, true, &far_inf, 100ULL);
    const bool far_inf_blk = (c.FilterRouteBFireCore(20, 0, 0, 2, 0x55550000ULL, true, 120ULL) == 0 &&
                              c.State().nerf_range_fire_blocked == 1);

    v04_veh::V04RouteBAimCtx near_inf = far_inf;
    near_inf.aim_z = 80.0f; near_inf.dist_3d = 80.0f;
    c.ApplyRouteBAimCore(20, 0x55550000ULL, true, &near_inf, 121ULL);
    const bool near_inf_ok = (c.FilterRouteBFireCore(20, 0, 0, 2, 0x55550000ULL, true, 121ULL) == 1);

    v04_veh::V04RouteBAimCtx far_veh = far_inf;
    far_veh.aim_z = 220.0f; far_veh.dist_3d = 220.0f;
    c.ApplyRouteBAimCore(21, 0x66660000ULL, false, &far_veh, 100ULL);
    const bool far_veh_ok = (c.FilterRouteBFireCore(21, 0, 0, 2, 0x66660000ULL, true, 120ULL) == 1);

    // 3) Route A over-horizon anti-infantry cap: infantry at 160m blocked, vehicle at 220m allowed
    v04_veh::V04RouteANerfCtx ra_inf{};
    ra_inf.effective_dt = 1.0f / 30.0f; ra_inf.horiz_dist_m = 160.0f;
    ra_inf.has_target = 1; ra_inf.fire_primary = 1; ra_inf.fire_alt = 1;
    c.ApplyRouteANerfCore(22, 0x77770000ULL, false, &ra_inf, 100ULL);
    const bool ra_inf_blk = (ra_inf.fire_primary == 0 && ra_inf.fire_alt == 0 &&
                             c.State().nerf_range_fire_blocked == 2);

    v04_veh::V04RouteANerfCtx ra_veh{};
    ra_veh.effective_dt = 1.0f / 30.0f; ra_veh.horiz_dist_m = 220.0f;
    ra_veh.has_target = 1; ra_veh.fire_primary = 1;
    c.ApplyRouteANerfCore(23, 0x88880000ULL, true, &ra_veh, 100ULL);
    ra_veh.fire_primary = 1;
    c.ApplyRouteANerfCore(23, 0x88880000ULL, true, &ra_veh, 120ULL); // past 7t anti-veh acquire cd
    const bool ra_veh_ok = (ra_veh.fire_primary == 1);

    Check(minimal_ok && far_inf_blk && near_inf_ok && far_veh_ok && ra_inf_blk && ra_veh_ok,
          "Test14_S53MinimalFlagsAndOverHorizonInfantryCap");
}

void Test15_V18StationaryWeaponGate() {
    auto& c = v04_veh::GetV04VehCore();
    c.Reset();

    // 1) enable == 0: always transparent passthrough even if disable bits are set
    c.State().enable = 0;
    c.State().flags  = v04_veh::V04_VEH_FLAGS_DEFAULT |
                       v04_veh::V04_VEH_FLAG_DISABLE_STATIONARY_AA |
                       v04_veh::V04_VEH_FLAG_DISABLE_STATIONARY_ALL;
    const bool off_ok = (V04Veh_ShouldAllowStationaryWeapon(1) == 1 &&
                         V04Veh_ShouldAllowStationaryWeapon(2) == 1);

    // 2) enable == 1, default flags: both AA (1) and field gun/howitzer (2) allowed
    c.State().enable = 1;
    c.State().flags  = v04_veh::V04_VEH_FLAGS_DEFAULT;
    const bool def_ok = (V04Veh_ShouldAllowStationaryWeapon(1) == 1 &&
                         V04Veh_ShouldAllowStationaryWeapon(2) == 1);

    // 3) DISABLE_STATIONARY_AA only: blocks AA (1), allows field gun/fortress turret (2) & passes through others
    c.State().flags = v04_veh::V04_VEH_FLAGS_DEFAULT | v04_veh::V04_VEH_FLAG_DISABLE_STATIONARY_AA;
    const bool aa_only_ok = (V04Veh_ShouldAllowStationaryWeapon(1) == 0 &&
                             V04Veh_ShouldAllowStationaryWeapon(2) == 1 &&
                             V04Veh_ShouldAllowStationaryWeapon(0) == 1 &&
                             V04Veh_ShouldAllowStationaryWeapon(3) == 1);

    // 4) DISABLE_STATIONARY_ALL: blocks both AA (1) and field gun/howitzer/fortress turret (2)
    c.State().flags = v04_veh::V04_VEH_FLAGS_DEFAULT | v04_veh::V04_VEH_FLAG_DISABLE_STATIONARY_ALL;
    const bool all_ok = (V04Veh_ShouldAllowStationaryWeapon(1) == 0 &&
                         V04Veh_ShouldAllowStationaryWeapon(2) == 0 &&
                         V04Veh_ShouldAllowStationaryWeapon(3) == 1);

    Check(off_ok && def_ok && aa_only_ok && all_ok,
          "Test15_V18StationaryWeaponGate");
}

} // namespace

int main() {
    Test1_AbiAndTransparentEnableZero();
    Test2_TurretBurst16Fire5PauseAndAutoYield();
    Test3_SelfRepairSafeDelayHitInterruptAndPushSynergy();
    Test4_TankCornerAndAirExtendActive();
    Test5_V3TankNoBailAndOtherPassthrough();
    Test6_V3NeverWritesD90AndSoftClearsObstacleCageOn180tCooldown();
    Test7_V15aScoringMultiVehSplitAndInstantSwitch();
    Test8_V15bOutsideGuardOffgraphCreepAndAntiReverseOut();
    Test9_V16bInfantryVsVehicleDriftGradingAndCloseFloor();
    Test10_V16cThreeChannelTurnCapAndHardFloorClamp();
    Test11_V16dSwitchCooldownAntiFlickerCannonBurstExemptAndAircraftExempt();
    Test12_ForcedReverseUnstuckAndRearHopelessStuckBail();
    Test13_V17TurretArcClampAndOutOfArcFireBlock();
    Test14_S53MinimalFlagsAndOverHorizonInfantryCap();
    Test15_V18StationaryWeaponGate();
    std::printf("=== Summary: %d PASSED, %d FAILED ===\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
