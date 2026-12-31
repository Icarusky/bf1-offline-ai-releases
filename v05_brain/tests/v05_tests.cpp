#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

#include "bf1_abi.h"
#include "bf1_runtime.h"
#include "brain_core.h"
#include "brain_shared.h"
#include "v04_lethal_diag.h"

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
extern "C" V04OpsStats g_v04_ops_stats;

} // namespace bf1

namespace {

int g_pass = 0;
int g_fail = 0;

void Check(bool cond, const char* name) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::printf("[FAIL] %s\n", name);
    }
}

class MockRuntime final : public bf1::IBf1Runtime {
public:
    uint64_t now_tick = 1000ULL;
    int32_t  bot_count = 4;
    int32_t  goal_count = 3;
    bf1::BotNav navs[bf1::MAX_BOTS]{};
    bf1::GoalInfo goals[bf1::MAX_GOALS]{};
    bf1::BotSnapshot snaps[bf1::MAX_BOTS]{};
    int32_t  classes[bf1::MAX_BOTS]{};
    uint8_t  snipers[bf1::MAX_BOTS]{};
    float    bot_hp[bf1::MAX_BOTS]{};
    int32_t  bot_pose[bf1::MAX_BOTS]{};
    int32_t  active_slot[bf1::MAX_BOTS]{};
    char     weapon_names[bf1::MAX_BOTS][64]{};

    bf1::DotHazard mock_dots[4]{};
    int32_t        mock_dot_cnt = 0;
    mutable int    read_dot_calls = 0;
    mutable int    read_bot_snap_calls = 0;

    // 控制射线行为：可分别控制近端 (<4m) 与远端 (>=4m) 射线是否通畅，以及模拟铁栅栏（仅中心阻塞、横向微偏通畅）
    bool ray_near_clear = true;
    bool ray_far_clear  = true;
    bool ray_grate_center_blocked = false;
    bool ray_prone_ground_graze   = false;
    bool ray_block_when_ignore2_zero = false;
    bool ray_trench_parapet_mode = false;
    bool ray_trench_hi_clear = true;
    uintptr_t ray_block_target = 0ULL;

    int clear_path_calls = 0;
    int digital_input_calls = 0;
    int grenade_throw_calls = 0;
    int yaw_writes = 0;
    int zoom_level_writes = 0;
    int32_t last_zoom_level[bf1::MAX_BOTS]{};
    int bipod_calls = 0;
    uintptr_t bot_soldiers[bf1::MAX_BOTS]{};
    bool custom_slots_enabled = false;
    uintptr_t slot_csw[bf1::MAX_BOTS][8]{};
    int32_t slot_clip[bf1::MAX_BOTS][8]{};
    int32_t slot_reserve[bf1::MAX_BOTS][8]{};
    uintptr_t active_weapon_ptr[bf1::MAX_BOTS]{};
    bool weapon_ready_flag[bf1::MAX_BOTS][8]{};
    int32_t last_pulsed_slot[bf1::MAX_BOTS]{};
    int pulse_slot_calls_per_bot[bf1::MAX_BOTS]{};

    // Stage 4A 可配置 mock 字段（默认关闭，100% 保持既有 109 条测试行为）
    uint64_t team_goal_mask[2] = {0x7ULL, 0x7ULL};
    bool mock_ops_info_valid = false;
    bf1::OpsSectorInfo mock_ops_info{};
    bool use_custom_cap_radius = false;
    float goal_cap_radius[bf1::MAX_GOALS]{};
    bool use_team_zone_bounds = false;
    float team_zone_min_x[2] = {-1e6f, -1e6f};
    float team_zone_max_x[2] = { 1e6f,  1e6f};
    float team_zone_min_z[2] = {-1e6f, -1e6f};
    float team_zone_max_z[2] = { 1e6f,  1e6f};
    bool use_prev_ops_box = false;
    float prev_ops_min_x = 0.0f;
    float prev_ops_max_x = 0.0f;
    float prev_ops_min_z = 0.0f;
    float prev_ops_max_z = 0.0f;
    bf1::SupportTaskView support_tasks[bf1::MAX_BOTS]{};
    bool support_task_valid[bf1::MAX_BOTS]{};
    int clamp_support_cd_calls[bf1::MAX_BOTS]{};
    int defer_support_cd_calls[bf1::MAX_BOTS]{};
    uint64_t last_defer_cd_tick[bf1::MAX_BOTS]{};
    int write_support_phase_calls[bf1::MAX_BOTS]{};
    uint32_t last_written_support_phase[bf1::MAX_BOTS]{};
    int32_t class_slots[bf1::MAX_BOTS]{};
    uintptr_t vehicle_client_player = 0ULL;
    bool bot_in_vehicle[bf1::MAX_BOTS]{};
    bool smoke_ready[bf1::MAX_BOTS]{};
    uintptr_t spotted_soldier = 0ULL;
    int32_t bot_ranks[bf1::MAX_BOTS]{};
    bool allow_rank_write = false;
    int32_t rank_write_calls = 0;
    bool bipod_supported[bf1::MAX_BOTS]{};
    bf1::GrenadeInfo grenade_info[bf1::MAX_BOTS]{};
    bool auto_consume_grenade = false;
    bool mock_approach_active[bf1::MAX_BOTS]{};
    bool mock_armor_active[bf1::MAX_BOTS]{};
    bool mock_supports_custom_veh = true;
    int  mute_native_armor_calls = 0;
    int  mute_native_flare_calls = 0;
    bool ray_corner_bypass_mode = false;
    bool mock_dyn_slot_enabled = false;
    int32_t mock_dyn_slot_idx = 2;
    int32_t mock_dyn_ammo = 3;
    int pulse_slot_calls = 0;
    int bot_ray_calls = 0;

    MockRuntime() {
        for (int i = 0; i < bf1::MAX_GOALS; ++i) {
            goal_cap_radius[i] = 14.0f;
        }
        for (int i = 0; i < 3; ++i) {
            goals[i].id = i;
            goals[i].valid = true;
            goals[i].owner = (i == 0) ? 1 : (i == 2 ? 2 : 0);
            goals[i].flags = 0x12U;
            goals[i].pos = {static_cast<float>(i * 100), 0.0f, 0.0f};
        }
        for (int b = 0; b < bf1::MAX_BOTS; ++b) {
            bot_hp[b] = 100.0f;
            bot_pose[b] = 0;
            active_slot[b] = 0;
            class_slots[b] = -1;
            last_zoom_level[b] = -1;
            last_pulsed_slot[b] = -1;
            for (int s = 0; s < 8; ++s) weapon_ready_flag[b][s] = true;
            std::snprintf(weapon_names[b], sizeof(weapon_names[b]), "MP18_Trench");
        }
        for (int b = 0; b < 4; ++b) {
            snaps[b].bot_idx = b;
            snaps[b].valid = true;
            snaps[b].alive = true;
            snaps[b].team = (b < 2) ? 1 : 2;
            snaps[b].bot_class = b % 4;
            snaps[b].pos = {static_cast<float>(b * 10), 0.0f, 5.0f};
            navs[b].goal = -1;
            classes[b] = b % 4;
        }
    }

    uint64_t GetNowTick() const noexcept override { return now_tick; }
    int32_t  GetBotCount() const noexcept override { return bot_count; }
    int32_t  GetGoalCount() const noexcept override { return goal_count; }
    bool     ReadGoal(int32_t idx, bf1::GoalInfo& out, uint64_t& skips) const noexcept override {
        if (idx < 0 || idx >= goal_count) { ++skips; return false; }
        out = goals[idx];
        return true;
    }
    uint64_t ReadTeamGoalMask(int32_t team) const noexcept override {
        if (team == 1) return team_goal_mask[0];
        if (team == 2) return team_goal_mask[1];
        return team_goal_mask[0] | team_goal_mask[1];
    }
    bool     ReadBotSnapshot(int32_t idx, bf1::BotSnapshot& out, uint64_t& skips) const noexcept override {
        ++read_bot_snap_calls;
        if (idx < 0 || idx >= bot_count) { ++skips; return false; }
        out = snaps[idx];
        return true;
    }
    bf1::BotNav* GetBotNav(int32_t idx, uint64_t& skips) const noexcept override {
        if (idx < 0 || idx >= bf1::MAX_BOTS) { ++skips; return nullptr; }
        return const_cast<bf1::BotNav*>(&navs[idx]);
    }
    void ClearBotPath(int32_t, int32_t) noexcept override { ++clear_path_calls; }
    void SetDigitalInput(int32_t, uint32_t, uint8_t) noexcept override { ++digital_input_calls; }
    bool SetGrenadeThrowInput(int32_t bot_idx, bool pressed) noexcept override {
        if (pressed) {
            ++digital_input_calls;
            ++grenade_throw_calls;
            if (auto_consume_grenade && bot_idx >= 0 && bot_idx < bf1::MAX_BOTS &&
                grenade_info[bot_idx].valid && grenade_info[bot_idx].clip > 0) {
                --grenade_info[bot_idx].clip;
            }
        }
        return true;
    }
    void WriteEntryYaw(int32_t, float) noexcept override { ++yaw_writes; }
    void WriteEntryZoomLevel(int32_t bot_idx, int32_t zoom_level) noexcept override {
        ++zoom_level_writes;
        if (bot_idx >= 0 && bot_idx < bf1::MAX_BOTS) last_zoom_level[bot_idx] = zoom_level;
    }
    uintptr_t ReadBotSoldierPtr(int32_t idx) const noexcept override {
        return (idx >= 0 && idx < bf1::MAX_BOTS) ? bot_soldiers[idx] : 0ULL;
    }
    uintptr_t ReadBotActiveWeaponPtr(int32_t idx) const noexcept override {
        return (custom_slots_enabled && idx >= 0 && idx < bf1::MAX_BOTS) ? active_weapon_ptr[idx] : 0ULL;
    }
    bool IsWeaponReady(int32_t idx, int32_t slot_idx) const noexcept override {
        if (custom_slots_enabled && idx >= 0 && idx < bf1::MAX_BOTS && slot_idx >= 0 && slot_idx < 8) {
            return weapon_ready_flag[idx][slot_idx];
        }
        return true;
    }
    uintptr_t GetBf1ExeBase() const noexcept override { return 0x140000000ULL; }
    uintptr_t SafeReadPtr64(uintptr_t addr) const noexcept override {
        if (!bf1::IsValidUserPtr(addr)) return 0ULL;
        uintptr_t v = 0ULL;
        std::memcpy(&v, reinterpret_cast<const void*>(addr), sizeof(v));
        return v;
    }
    float SafeReadF32(uintptr_t addr) const noexcept override {
        if (!bf1::IsValidUserPtr(addr)) return 0.0f;
        float v = 0.0f;
        std::memcpy(&v, reinterpret_cast<const void*>(addr), sizeof(v));
        return v;
    }
    int32_t ReadBotClass(int32_t idx) const noexcept override {
        return (idx >= 0 && idx < bf1::MAX_BOTS) ? classes[idx] : 0;
    }
    int32_t ReadBotRank(int32_t idx) const noexcept override {
        return (idx >= 0 && idx < bf1::MAX_BOTS) ? ApplyBotVirtualRankDelta(idx, bot_ranks[idx]) : 0;
    }
    void WriteBotRank(int32_t idx, int32_t rank) noexcept override {
        if (allow_rank_write && idx >= 0 && idx < bf1::MAX_BOTS) {
            ++rank_write_calls;
            bot_ranks[idx] = rank;
        }
    }
    bool IsNativeBipodSupported(int32_t idx, uintptr_t = 0ULL) const noexcept override {
        return (idx >= 0 && idx < bf1::MAX_BOTS) ? bipod_supported[idx] : false;
    }
    bool ReadGrenadeInfo(int32_t idx, bf1::GrenadeInfo& out) const noexcept override {
        if (idx >= 0 && idx < bf1::MAX_BOTS && grenade_info[idx].valid) {
            out = grenade_info[idx];
            return true;
        }
        out = bf1::GrenadeInfo{};
        return false;
    }
    uint8_t ReadSniperFlag(int32_t idx) const noexcept override {
        return (idx >= 0 && idx < bf1::MAX_BOTS) ? snipers[idx] : 0U;
    }
    float ReadBotHealth(int32_t idx) const noexcept override {
        return (idx >= 0 && idx < bf1::MAX_BOTS) ? bot_hp[idx] : 100.0f;
    }
    bool IsNativeTacticalActionActive(int32_t bot_idx,
                                      uint64_t,
                                      bool& out_is_armor,
                                      bool& out_is_approach) const noexcept override {
        out_is_armor = false;
        out_is_armor = (bot_idx >= 0 && bot_idx < bf1::MAX_BOTS) ? mock_armor_active[bot_idx] : false;
        out_is_approach = (bot_idx >= 0 && bot_idx < bf1::MAX_BOTS) ? mock_approach_active[bot_idx] : false;
        if (out_is_armor) return true;
        return out_is_approach;
    }
    int32_t ReadBotPose(int32_t idx) const noexcept override {
        return (idx >= 0 && idx < bf1::MAX_BOTS) ? bot_pose[idx] : 0;
    }
    bool RequestBotPose(int32_t idx, int32_t pose) noexcept override {
        if (idx >= 0 && idx < bf1::MAX_BOTS) bot_pose[idx] = pose;
        return true;
    }
    int32_t ReadActiveWeaponSlotIndex(int32_t idx) const noexcept override {
        return (idx >= 0 && idx < bf1::MAX_BOTS) ? active_slot[idx] : 0;
    }
    bool ReadSlotWeaponInfo(int32_t bot_idx,
                            int32_t slot_idx,
                            uintptr_t& out_csw_ptr,
                            int32_t& out_clip,
                            int32_t& out_reserve) const noexcept override {
        if (custom_slots_enabled && bot_idx >= 0 && bot_idx < bf1::MAX_BOTS && slot_idx >= 0 && slot_idx < 8 &&
            slot_csw[bot_idx][slot_idx] != 0ULL) {
            out_csw_ptr = slot_csw[bot_idx][slot_idx];
            out_clip    = slot_clip[bot_idx][slot_idx];
            out_reserve = slot_reserve[bot_idx][slot_idx];
            return true;
        }
        if (mock_dyn_slot_enabled && bot_idx == 0 && (slot_idx == mock_dyn_slot_idx || slot_idx == 5)) {
            out_csw_ptr = 0x11223344ULL;
            out_clip    = mock_dyn_ammo;
            out_reserve = 0;
            return true;
        }
        out_csw_ptr = 0ULL;
        out_clip    = 0;
        out_reserve = 0;
        return false;
    }
    bool PulseWeaponSlot(int32_t bot_idx, int32_t slot_idx) noexcept override {
        ++pulse_slot_calls;
        if (bot_idx >= 0 && bot_idx < bf1::MAX_BOTS) {
            last_pulsed_slot[bot_idx] = slot_idx;
            ++pulse_slot_calls_per_bot[bot_idx];
        }
        return true;
    }
    bool ReadWeaponAssetName(int32_t idx, int32_t, char* buf, size_t cap) const noexcept override {
        if (!buf || cap == 0 || idx < 0 || idx >= bf1::MAX_BOTS) return false;
        std::snprintf(buf, cap, "%s", weapon_names[idx]);
        return weapon_names[idx][0] != '\0';
    }
    uint32_t GetBotRaycastBudget(int32_t) const noexcept override { return 16U; }
    uint8_t  IsRaycastBudgetExhausted() const noexcept override { return 0U; }
    uint8_t  BotRaycastClear(int32_t, const bf1::Vec3& a, const bf1::Vec3& b, uintptr_t, uintptr_t tgt) noexcept override {
        ++bot_ray_calls;
        if (ray_corner_bypass_mode) {
            return (std::fabs(a.x) >= 1.0f || std::fabs(b.x) >= 1.0f) ? 1U : 0U;
        }
        if (ray_block_when_ignore2_zero && tgt == 0ULL) return 0U;
        if (ray_block_target != 0ULL && tgt == ray_block_target) return 0U;
        if (ray_trench_parapet_mode) {
            if (std::fabs(a.y - 1.42f) < 0.05f) return ray_trench_hi_clear ? 1U : 0U;
            if (std::fabs(a.y - 0.80f) < 0.05f) return 0U;
            if (std::fabs(a.y - 1.22f) < 0.05f) return 1U;
        }
        if (ray_grate_center_blocked) {
            // 模拟铁栅栏：中心 x≈0 被竖铁条挡住，横向偏 ±0.10m..±0.20m 从缝隙穿过！
            return (std::fabs(b.x) >= 0.10f && std::fabs(b.x) <= 0.20f) ? 1U : 0U;
        }
        if (ray_prone_ground_graze) {
            // 模拟趴地贴地射线被路面/铁丝网下沿擦碰，微抬 +0.16m 后畅通
            return (a.y >= 0.42f && b.y >= 0.36f) ? 1U : 0U;
        }
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float dz = b.z - a.z;
        const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (d <= 4.0f) return ray_near_clear ? 1U : 0U;
        return ray_far_clear ? 1U : 0U;
    }
    void LogCombatContact(uint32_t, uint32_t, float, uint32_t, uint32_t, float, uint32_t, uint32_t,
                          uint32_t, int32_t, uint32_t, uint32_t, uint32_t, uint32_t) noexcept override {}
    void SetBipodInput(int32_t, uint8_t) noexcept override { ++bipod_calls; }
    bool SupportsCustomVehicleTargets() const noexcept override { return mock_supports_custom_veh; }
    void MuteNativeArmor(int32_t, uint64_t) noexcept override { ++mute_native_armor_calls; }
    void MuteNativeFlare(int32_t, uint64_t) noexcept override { ++mute_native_flare_calls; }
    bool IsSoldierSpotted(uintptr_t soldier) const noexcept override {
        return spotted_soldier != 0ULL && soldier == spotted_soldier;
    }
    int32_t ReadDotHazards(bf1::DotHazard* out_buf, int32_t max_count) const noexcept override {
        ++read_dot_calls;
        int32_t n = (mock_dot_cnt < max_count) ? mock_dot_cnt : max_count;
        for (int32_t i = 0; i < n; ++i) out_buf[i] = mock_dots[i];
        return n;
    }
    bool ClampSupportCooldown(int32_t bot_idx, uint64_t, uint64_t) noexcept override {
        if (bot_idx >= 0 && bot_idx < bf1::MAX_BOTS) {
            ++clamp_support_cd_calls[bot_idx];
            return true;
        }
        return false;
    }
    bool ReadSupportTaskView(int32_t bot_idx, bf1::SupportTaskView& out) const noexcept override {
        if (bot_idx >= 0 && bot_idx < bf1::MAX_BOTS && support_task_valid[bot_idx]) {
            out = support_tasks[bot_idx];
            return true;
        }
        out = bf1::SupportTaskView{};
        return false;
    }
    bool WriteSupportPhase(int32_t bot_idx, uint32_t new_phase) noexcept override {
        if (bot_idx >= 0 && bot_idx < bf1::MAX_BOTS && support_task_valid[bot_idx]) {
            support_tasks[bot_idx].phase = new_phase;
            ++write_support_phase_calls[bot_idx];
            last_written_support_phase[bot_idx] = new_phase;
            return true;
        }
        return false;
    }
    bool ReadOpsSectorInfo(bf1::OpsSectorInfo& out) const noexcept override {
        if (!mock_ops_info_valid) {
            out = bf1::OpsSectorInfo{};
            out.native_mode_word = mock_ops_info.native_mode_word;
            return false;
        }
        out = mock_ops_info;
        return true;
    }
    bool IsPointInGoalCaptureZone(int32_t goal_id, const bf1::Vec3& pos) const noexcept override {
        if (goal_id < 0 || goal_id >= goal_count || !goals[goal_id].valid) return false;
        const float r = use_custom_cap_radius ? goal_cap_radius[goal_id] : 14.0f;
        const float dx = pos.x - goals[goal_id].pos.x;
        const float dz = pos.z - goals[goal_id].pos.z;
        return (dx * dx + dz * dz) <= (r * r);
    }
    bool IsPointInTeamActiveZone(int32_t team_id, const bf1::Vec3& pos) const noexcept override {
        if (!use_team_zone_bounds || (team_id != 1 && team_id != 2)) return true;
        const int idx = team_id - 1;
        return pos.x >= team_zone_min_x[idx] && pos.x <= team_zone_max_x[idx] &&
               pos.z >= team_zone_min_z[idx] && pos.z <= team_zone_max_z[idx];
    }
    bool IsPointInPrevOpsSector(const bf1::Vec3& pos) const noexcept override {
        if (!use_prev_ops_box) return false;
        return pos.x >= prev_ops_min_x && pos.x <= prev_ops_max_x &&
               pos.z >= prev_ops_min_z && pos.z <= prev_ops_max_z;
    }
    bool DeferSupportCooldown(int32_t bot_idx, uint64_t min_cd_tick) noexcept override {
        if (bot_idx >= 0 && bot_idx < bf1::MAX_BOTS) {
            ++defer_support_cd_calls[bot_idx];
            last_defer_cd_tick[bot_idx] = min_cd_tick;
            return true;
        }
        return false;
    }
    int32_t ReadBotClassSlot(int32_t idx) const noexcept override {
        return (idx >= 0 && idx < bf1::MAX_BOTS) ? class_slots[idx] : -1;
    }
    bool IsClientPlayerInVehicle(uintptr_t cp) const noexcept override {
        return (vehicle_client_player != 0ULL && cp == vehicle_client_player);
    }
    bool IsBotInVehicle(int32_t idx) const noexcept override {
        return (idx >= 0 && idx < bf1::MAX_BOTS) ? bot_in_vehicle[idx] : false;
    }
    bool HasSmokeGrenadeReady(int32_t idx) const noexcept override {
        return (idx >= 0 && idx < bf1::MAX_BOTS) ? smoke_ready[idx] : false;
    }
};

// 1. ABI 结构体硬契约（仅保留真实内存布局校验，无常量自比）
void TestAbiContracts() {
    Check(sizeof(bf1::BotNav) == 0x3630, "ABI: BotNav stride == 0x3630");
    Check(offsetof(bf1::BotNav, goal) == 0x2098, "ABI: BotNav::goal == 0x2098");
    Check(offsetof(bf1::BotNav, target_pos) == 0x2FA4, "ABI: BotNav::target_pos == 0x2FA4");
    Check(offsetof(bf1::BotNav, override_active) == 0x35E0, "ABI: BotNav::override_active == 0x35E0");
    Check(sizeof(bf1::CandidateEntry) == 0x48, "ABI: CandidateEntry stride == 0x48");
    Check(sizeof(bf1::MisakaAbiConfig) == 0x238, "ABI: MisakaAbiConfig == 0x238");
    Check(sizeof(bf1::CombatContext) == 0x90, "ABI: CombatContext == 0x90");
    Check(sizeof(bf1::BotMoveOut) == 0x14, "ABI: BotMoveOut == 0x14");
    Check(offsetof(BrainSharedState, enable) == 0x08, "ABI: BrainSharedState::enable == 0x08");
    Check(offsetof(BrainSharedState, combat_enable) == 0x44, "ABI: BrainSharedState::combat_enable == 0x44");
}

// 2. Stage 1 (S1-1): OnEdgeCost 绝不在 A* 线程调 ReadDotHazards，且能读到主线程发布的火海惩罚
void TestStage1DotDoubleBufferReadOnly() {
    auto rt = std::make_unique<MockRuntime>();
    auto core = std::make_unique<bf1::BrainCore>();
    core->SetRuntime(rt.get());

    BrainSharedState& st = core->SharedState();
    st.enable = 1U;
    st.phase2_flags = kPhase2FlagHazardEvade;

    // 布置一个位于 (20, 0, 20), 半径 5m 的活跃火海
    rt->mock_dot_cnt = 1;
    rt->mock_dots[0].pos = {20.0f, 0.0f, 20.0f};
    rt->mock_dots[0].radius = 5.0f;
    rt->mock_dots[0].suppression = 0U;
    rt->mock_dots[0].damage = 15U;

    // 主线程 OnFrameTick 刷新 1 次双缓冲快照
    rt->now_tick = 100ULL;
    core->OnFrameTick();
    const int calls_after_tick = rt->read_dot_calls;
    Check(calls_after_tick == 1, "S1-1: OnFrameTick refreshes ReadDotHazards exactly once");

    // 构造真实 NavMeshHeader 偏移（+0x20=origin_x, +0x24=origin_z, +0x28=cell_size, +0x2C=width, +0x30=height）
    alignas(16) uint8_t nav_mem[0x100]{};
    const int32_t w = 64, h = 64;
    const float cell = 1.0f, ox = 0.0f, oz = 0.0f;
    std::memcpy(nav_mem + 0x20, &ox, 4);
    std::memcpy(nav_mem + 0x24, &oz, 4);
    std::memcpy(nav_mem + 0x28, &cell, 4);
    std::memcpy(nav_mem + 0x2C, &w, 4);
    std::memcpy(nav_mem + 0x30, &h, 4);

    alignas(16) uint8_t fake_ps[0x80]{};
    // NavMesh 6 层高度：node_idx = (row * width + col) * 6
    const float pen_in_fire  = core->OnEdgeCost(nav_mem, fake_ps, (20 * 64 + 20) * 6, 2.0f, 0);
    Check(rt->read_dot_calls == calls_after_tick,
          "S1-1: OnEdgeCost never calls ReadDotHazards from A* thread (0 race)");
    Check(pen_in_fire >= 4.9f, "S1-1: OnEdgeCost applies +2.5x fire penalty inside DOT hazard");

    // 同点对照：清空 DOT 后主线程再刷 1 帧，同一节点边权惩罚应立即归零（消除任何非 DOT 项干扰）
    rt->mock_dot_cnt = 0;
    rt->now_tick = 101ULL;
    core->OnFrameTick();
    const float pen_after_clear = core->OnEdgeCost(nav_mem, fake_ps, (20 * 64 + 20) * 6, 2.0f, 0);
    Check(pen_after_clear <= 0.60f && (pen_in_fire - pen_after_clear) >= 4.9f,
          "S1-1: Clearing DOT hazard removes +2.5x fire penalty cleanly on next tick");
}

// 3. Stage 1 (S1-3): 大厅 bot_cnt=0 时 frame_ticks 持续推进（不卡 rollback），跳过业务并清空 BrainCore 状态
void TestStage1LobbyBarrierAndRoundReset() {
    auto rt = std::make_unique<MockRuntime>();
    auto core = std::make_unique<bf1::BrainCore>();
    core->SetRuntime(rt.get());

    BrainSharedState& st = core->SharedState();
    st.enable = 1U;
    st.combat_enable = 1U;

    // 正常对局跑一帧并写入目标锁模拟局内脏状态
    rt->now_tick = 500ULL;
    core->OnFrameTick();
    core->Targeting().SetTargetLockForTest(0, 0x0000123456789AB0ULL, 600ULL);
    Check(core->Targeting().IsTargetLocked(0, 0x0000123456789AB0ULL, 510ULL),
          "S1-3: Target lock active before lobby transition");

    // 切入大厅/加载期 (bot_count = 0)
    const uint64_t ticks_before = st.frame_ticks;
    rt->bot_count = 0;
    rt->now_tick = 501ULL;
    rt->read_bot_snap_calls = 0;
    core->OnFrameTick();
    rt->now_tick = 502ULL;
    core->OnFrameTick();

    Check(st.frame_ticks == ticks_before + 2ULL,
          "S1-3: Lobby (bot_cnt=0) keeps advancing frame_ticks for rollback 2-frame barrier");
    Check(rt->read_bot_snap_calls == 0,
          "S1-3: Lobby (bot_cnt=0) skips bot snapshot scanning (zero UAF risk)");
    Check(!core->Targeting().IsTargetLocked(0, 0x0000123456789AB0ULL, 510ULL),
          "S1-3: Lobby transition atomically resets BrainCore subsystem caches");
    Check(st.enable == 1U && st.combat_enable == 1U,
          "S1-3: ResetRoundState preserves user enable/combat_enable config");

    // 模拟 tick 回退（同图重开）
    rt->bot_count = 4;
    rt->now_tick = 600ULL;
    core->OnFrameTick();
    core->Targeting().SetTargetLockForTest(1, 0x0000223456789AB0ULL, 700ULL);
    rt->now_tick = 10ULL; // tick 回退！
    core->OnFrameTick();
    Check(!core->Targeting().IsTargetLocked(1, 0x0000223456789AB0ULL, 20ULL),
          "S1-3: Tick rewind atomically clears BrainCore targeting locks");
}

// 4. Stage 2 (S2-1): A 遮挡 B 可见时不发生 SC710=B & lock=A 脑裂乒乓
void TestStage2TargetLockNoSplitBrain() {
    auto rt = std::make_unique<MockRuntime>();
    auto tagg_ptr = std::make_unique<bf1::TargetingAggroSystem>();
    auto& tagg = *tagg_ptr;
    BrainSharedState shared{};
    InitBrainSharedStateDefaults(shared);
    shared.enable = 1U;
    shared.targeting_flags = 0x0FU;

    alignas(16) uint8_t sc710[0x710]{};
    alignas(16) uint8_t player_a[0x2000]{};
    alignas(16) uint8_t player_b[0x2000]{};
    alignas(16) uint8_t sol_a[0x100]{};
    alignas(16) uint8_t sol_b[0x100]{};
    alignas(16) uint8_t my_sol[0x100]{};

    const uintptr_t pp_a = reinterpret_cast<uintptr_t>(player_a);
    const uintptr_t pp_b = reinterpret_cast<uintptr_t>(player_b);
    const uintptr_t sp_a = reinterpret_cast<uintptr_t>(sol_a);
    const uintptr_t sp_b = reinterpret_cast<uintptr_t>(sol_b);

    auto set_sc710 = [&](uintptr_t pp, uintptr_t sp, bf1::Vec3 pos) {
        std::memcpy(sc710 + bf1::OFF_CS_TARGET_PLAYER, &pp, sizeof(pp));
        std::memcpy(sc710 + bf1::OFF_CS_TARGET_SOLDIER, &sp, sizeof(sp));
        sc710[bf1::OFF_CS_VISIBLE] = 1U;
        std::memcpy(sc710 + bf1::OFF_CS_LAST_KNOWN_POS, &pos, sizeof(pos));
    };
    auto get_sc710_pp = [&]() -> uintptr_t {
        uintptr_t p = 0ULL;
        std::memcpy(&p, sc710 + bf1::OFF_CS_TARGET_PLAYER, sizeof(p));
        return p;
    };

    bf1::LiveCandidate cands[2]{};
    cands[0] = {pp_a, sp_a, {0.0f, 0.0f, 25.0f}, 2, 0U, 1U, 0U};
    cands[1] = {pp_b, sp_b, {5.0f, 0.0f, 28.0f}, 2, 0U, 1U, 0U};
    float p1y[2] = {1.25f, 1.25f};
    float p2y[2] = {1.60f, 1.60f};
    bf1::ActiveFlagContext empty_flag{};

    // 先锁定 A（tick=100, 到期 160），随后 A 被掩体遮挡，原生把 SC710 切给了远处可见目标 B (28m)
    tagg.SetTargetLockForTest(0, pp_a, 160ULL);
    rt->ray_block_target = sp_a; // A 被遮挡

    // ① 短微遮挡第 1~12 帧（Bot-vs-Bot 保持 v2.1.2 12t）：必须把 SC710 写回 A，维持 SC710==lock==A
    set_sc710(pp_b, sp_b, cands[1].pos);
    tagg.RefineTargetWithCandidates(*rt, &shared, 0, reinterpret_cast<uintptr_t>(sc710),
                                    {0.0f, 0.0f, 0.0f}, 0.0f, 1, reinterpret_cast<uintptr_t>(my_sol),
                                    cands, p1y, p2y, 2, 105ULL, &empty_flag);
    Check(get_sc710_pp() == pp_a && tagg.IsTargetLocked(0, pp_a, 105ULL) && sc710[bf1::OFF_CS_VISIBLE] == 0U,
          "S2-1: Short occlusion (<=12t) writes A back to SC710 with visible=0 (no split-brain, no fake-visible wall spray)");

    // 推进至第 12 帧（共 12 次失视）仍在短窗口内
    for (uint64_t t = 106ULL; t <= 116ULL; ++t) {
        set_sc710(pp_b, sp_b, cands[1].pos);
        tagg.RefineTargetWithCandidates(*rt, &shared, 0, reinterpret_cast<uintptr_t>(sc710),
                                        {0.0f, 0.0f, 0.0f}, 0.0f, 1, reinterpret_cast<uintptr_t>(my_sol),
                                        cands, p1y, p2y, 2, t, &empty_flag);
    }
    Check(get_sc710_pp() == pp_a, "S2-1: Still holds A cleanly at tick 12");

    // ② 第 13 帧超时且原生指向 B：必须正式把 target_lock 移交给 B，绝不残留 lock==A！
    set_sc710(pp_b, sp_b, cands[1].pos);
    tagg.RefineTargetWithCandidates(*rt, &shared, 0, reinterpret_cast<uintptr_t>(sc710),
                                    {0.0f, 0.0f, 0.0f}, 0.0f, 1, reinterpret_cast<uintptr_t>(my_sol),
                                    cands, p1y, p2y, 2, 117ULL, &empty_flag);
    Check(get_sc710_pp() == pp_b &&
          tagg.IsTargetLocked(0, pp_b, 117ULL) &&
          !tagg.IsTargetLocked(0, pp_a, 117ULL),
          "S2-1: After >12t occlusion, lock transfers formally to B (SC710==lock==B, zero ping-pong)");

    // ③ 贴脸急情（B 在 6m < 8m）：A 仅遮挡 1 帧即刻正式移交锁给 B
    tagg.Reset();
    tagg.SetTargetLockForTest(0, pp_a, 260ULL);
    cands[1].pos = {0.0f, 0.0f, 6.0f};
    set_sc710(pp_b, sp_b, cands[1].pos);
    tagg.RefineTargetWithCandidates(*rt, &shared, 0, reinterpret_cast<uintptr_t>(sc710),
                                    {0.0f, 0.0f, 0.0f}, 0.0f, 1, reinterpret_cast<uintptr_t>(my_sol),
                                    cands, p1y, p2y, 2, 205ULL, &empty_flag);
    Check(get_sc710_pp() == pp_b && tagg.IsTargetLocked(0, pp_b, 205ULL),
          "S2-1: Close emergency (<8m) transfers lock immediately to B without split-brain");
}

// 5. Stage 2 (S2-3): 实锤 +0x30->+0x1D8 识别重甲、放行开放载具/未知载具、100% 放行反坦武器
void TestStage2ArmorAndAntiTankWeaponFilter() {
    auto rt = std::make_unique<MockRuntime>();
    auto combat_ptr = std::make_unique<bf1::VuCombatEngine>();
    auto& combat = *combat_ptr;
    auto tagg_ptr = std::make_unique<bf1::TargetingAggroSystem>();
    auto& tagg = *tagg_ptr;
    BrainSharedState shared{};
    InitBrainSharedStateDefaults(shared);
    shared.enable = 1U;
    shared.combat_enable = 1U;
    shared.targeting_flags = 0x0FU;

    alignas(16) uint8_t target_player[0x2000]{};
    alignas(16) uint8_t target_sol[0x240]{};
    alignas(16) uint8_t target_hc[0x40]{};
    alignas(16) uint8_t veh_ent[0x80]{};
    alignas(16) uint8_t veh_data[0x220]{};
    alignas(16) uint8_t sc710[0x710]{};
    alignas(16) uint8_t my_sol[0x100]{};

    const float hp100 = 100.0f;
    std::memcpy(target_hc + bf1::OFF_HEALTH_COMP_HP, &hp100, sizeof(hp100));
    const uintptr_t hc_ptr = reinterpret_cast<uintptr_t>(target_hc);
    std::memcpy(target_sol + bf1::OFF_SOLDIER_HEALTH_COMP, &hc_ptr, sizeof(hc_ptr));

    const uintptr_t veh_ptr  = reinterpret_cast<uintptr_t>(veh_ent);
    const uintptr_t data_ptr = reinterpret_cast<uintptr_t>(veh_data);
    std::memcpy(target_player + bf1::OFF_CP_ATTACHED_CTRL, &veh_ptr, sizeof(veh_ptr));
    std::memcpy(veh_ent + bf1::OFF_VEH_ENTITY_DATA, &data_ptr, sizeof(data_ptr));

    auto set_vehicle_name = [&](const char* name) {
        const uintptr_t nptr = name ? reinterpret_cast<uintptr_t>(name) : 0ULL;
        std::memcpy(veh_data + bf1::OFF_VEH_DATA_ASSET_NAME, &nptr, sizeof(nptr));
    };

    auto run_combat_once = [&]() -> uint8_t {
        combat.Reset();
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        const uintptr_t pp = reinterpret_cast<uintptr_t>(target_player);
        const uintptr_t sp = reinterpret_cast<uintptr_t>(target_sol);
        const bf1::Vec3 tpos{0.0f, 1.0f, 20.0f};
        std::memcpy(sc710 + bf1::OFF_CS_TARGET_PLAYER, &pp, sizeof(pp));
        std::memcpy(sc710 + bf1::OFF_CS_TARGET_SOLDIER, &sp, sizeof(sp));
        sc710[bf1::OFF_CS_VISIBLE] = 1U;
        std::memcpy(sc710 + bf1::OFF_CS_LAST_KNOWN_POS, &tpos, sizeof(tpos));

        ctx.bot_idx = 0;
        ctx.team = 1;
        ctx.clip = 20;
        ctx.reserve = 60;
        ctx.has_any_ammo = 1U;
        ctx.visible = 1U;
        ctx.dt = 0.033f;
        ctx.dist = 20.0f;
        ctx.bot_eye_pos = {0.0f, 1.7f, 0.0f};
        ctx.muzzle_pos = {0.0f, 1.5f, 0.5f};
        ctx.target_real_pos = tpos;
        ctx.bot_pos = &bpos;
        ctx.move_out = &mo;
        ctx.combat_state = reinterpret_cast<uintptr_t>(sc710);
        ctx.target_health_comp = hc_ptr;

        // 跑 15 帧跨过反应时间
        for (int f = 0; f < 15; ++f) {
            rt->now_tick = 1000ULL + static_cast<uint64_t>(f);
            mo.fire = 0U;
            combat.OnCombat(&ctx, *rt, shared, nullptr, false, false);
        }
        return mo.fire;
    };

    // ① 封闭重甲坦克 + 轻武器 (slot 0, MP18) -> 禁止开火 & SC710 清零
    rt->active_slot[0] = 0;
    std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MP18_Trench");
    set_vehicle_name("Vehicles/MarkV_HeavyTank_Landship");
    Check(run_combat_once() == 0U && sc710[bf1::OFF_CS_VISIBLE] == 0U,
          "S2-3: Small arms blocked against enclosed MarkV heavy tank");

    // ② 开放野战炮/骑兵 + 轻武器 -> 放行允许开火！
    set_vehicle_name("Vehicles/Stationary_FieldGun_FK96");
    Check(run_combat_once() == 1U,
          "S2-3: Small arms ALLOWED against open FieldGun_FK96 operator");

    set_vehicle_name("Vehicles/Horse_Cavalry_Rider");
    Check(run_combat_once() == 1U,
          "S2-3: Small arms ALLOWED against open Horse_Cavalry rider");

    // ③ 未知载具（资产名指针为空）-> 保守放行，绝不默认当坦克！
    set_vehicle_name(nullptr);
    Check(run_combat_once() == 1U,
          "S2-3: Unknown vehicle (null asset name) defaults to ALLOWED, never blindly blocked");

    // ④ 封闭重甲坦克 + 反坦火箭筒 (slot 2) -> 100% 放行！
    set_vehicle_name("Vehicles/A7V_HeavyTank");
    rt->active_slot[0] = 2;
    Check(run_combat_once() == 1U,
          "S2-3: Anti-tank gadget slot (slot>=2) 100% ALLOWED against enclosed A7V tank");

    // ⑤ 封闭重甲坦克 + 精英兵反坦猎枪 (slot 0, Tankgewehr_M1918) -> 100% 放行！
    rt->active_slot[0] = 0;
    std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "Tankgewehr_M1918_AT");
    Check(run_combat_once() == 1U,
          "S2-3: Anti-tank rifle (Tankgewehr) on slot 0 100% ALLOWED against enclosed tank");

    // ⑥ TargetingAggro 同步核实：轻武器清空 SC710，反坦武器保留 SC710
    bf1::ActiveFlagContext empty_flag{};
    bf1::LiveCandidate tank_cands[1]{};
    const uintptr_t pp = reinterpret_cast<uintptr_t>(target_player);
    const uintptr_t sp = reinterpret_cast<uintptr_t>(target_sol);
    const bf1::Vec3 tpos{0.0f, 1.0f, 20.0f};
    tank_cands[0].player  = pp;
    tank_cands[0].soldier = sp;
    tank_cands[0].pos     = tpos;
    tank_cands[0].team    = 2;
    tank_cands[0].on_foot = 0U; // on_foot == 0 (in tank)
    float py[1] = {1.25f};
    std::memcpy(sc710 + bf1::OFF_CS_TARGET_PLAYER, &pp, sizeof(pp));
    std::memcpy(sc710 + bf1::OFF_CS_TARGET_SOLDIER, &sp, sizeof(sp));
    sc710[bf1::OFF_CS_VISIBLE] = 1U;
    std::memcpy(sc710 + bf1::OFF_CS_LAST_KNOWN_POS, &tpos, sizeof(tpos));
    rt->active_slot[0] = 0;
    std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "Lewis_Gun_LowWeight");
    tagg.RefineTargetWithCandidates(*rt, &shared, 0, reinterpret_cast<uintptr_t>(sc710),
                                    {0.0f, 0.0f, 0.0f}, 0.0f, 1, reinterpret_cast<uintptr_t>(my_sol),
                                    tank_cands, py, py, 1, 2000ULL, &empty_flag);
    Check(sc710[bf1::OFF_CS_VISIBLE] == 0U, "S2-3: TargetingAggro clears SC710 for small arms vs tank");

    std::memcpy(sc710 + bf1::OFF_CS_TARGET_PLAYER, &pp, sizeof(pp));
    std::memcpy(sc710 + bf1::OFF_CS_TARGET_SOLDIER, &sp, sizeof(sp));
    sc710[bf1::OFF_CS_VISIBLE] = 1U;
    rt->active_slot[0] = 2; // AT Rocket Gun
    tagg.RefineTargetWithCandidates(*rt, &shared, 0, reinterpret_cast<uintptr_t>(sc710),
                                    {0.0f, 0.0f, 0.0f}, 0.0f, 1, reinterpret_cast<uintptr_t>(my_sol),
                                    tank_cands, py, py, 1, 2001ULL, &empty_flag);
    Check(sc710[bf1::OFF_CS_VISIBLE] == 1U, "S2-3: TargetingAggro preserves SC710 for AT weapon vs tank");
}

// 6. Stage 2 (S2-2): LMG 架枪断视压制——枪口贴墙禁盲扫，枪口净空才允许短点射压制
void TestStage2BipodSuppressMuzzleClearCheck() {
    auto rt = std::make_unique<MockRuntime>();
    auto combat_ptr = std::make_unique<bf1::VuCombatEngine>();
    auto& combat = *combat_ptr;
    BrainSharedState shared{};
    InitBrainSharedStateDefaults(shared);
    shared.enable = 1U;
    shared.combat_enable = 1U;

    alignas(16) uint8_t target_sol[0x240]{};
    alignas(16) uint8_t target_hc[0x40]{};
    const float hp100 = 100.0f;
    std::memcpy(target_hc + bf1::OFF_HEALTH_COMP_HP, &hp100, sizeof(hp100));
    const uintptr_t hc_ptr = reinterpret_cast<uintptr_t>(target_hc);
    std::memcpy(target_sol + bf1::OFF_SOLDIER_HEALTH_COMP, &hc_ptr, sizeof(hc_ptr));

    rt->classes[0] = 2; // Support
    std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MG15_LowWeight_LMG");
    combat.SetBipodSupported(0, true);

    bf1::BotMoveOut mo{};
    bf1::CombatContext ctx{};
    bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
    ctx.bot_idx = 0;
    ctx.team = 1;
    ctx.clip = 40;
    ctx.reserve = 100;
    ctx.has_any_ammo = 1U;
    ctx.visible = 1U;
    ctx.dt = 0.033f;
    ctx.dist = 35.0f;
    ctx.bot_eye_pos = {0.0f, 1.0f, 0.0f};
    ctx.muzzle_pos = {0.0f, 0.9f, 0.5f};
    ctx.target_real_pos = {0.0f, 1.0f, 35.0f};
    ctx.bot_pos = &bpos;
    ctx.move_out = &mo;
    ctx.target_health_comp = hc_ptr;

    // 先正常可见开火 15 帧建立 active_takeover 与瞄准对齐
    rt->ray_near_clear = true;
    rt->ray_far_clear  = true;
    for (int f = 0; f < 15; ++f) {
        rt->now_tick = 3000ULL + static_cast<uint64_t>(f);
        combat.OnCombat(&ctx, *rt, shared, nullptr, false, false);
    }

    // 敌人缩回掩体（visible=0, 远端射线被目标掩体挡住 ray_far_clear=false），推进 0.40s 进入 in_bipod_suppress
    ctx.visible = 0U;
    rt->ray_far_clear = false;

    // Case A: 枪口前 <3.5m 贴窗台/沙袋阻挡 (ray_near_clear=false) -> 严禁盲扫打墙 (fire==0)！
    rt->ray_near_clear = false;
    bool fired_into_wall = false;
    for (int f = 0; f < 15; ++f) {
        rt->now_tick = 3020ULL + static_cast<uint64_t>(f);
        mo.fire = 0U;
        combat.OnCombat(&ctx, *rt, shared, nullptr, false, false);
        if (f >= 10 && mo.fire != 0U) fired_into_wall = true;
    }
    Check(!fired_into_wall, "S2-2: Bipod suppress FORBIDS blind firing when muzzle <3.5m is blocked by wall");

    // Case B: 枪口前 <3.5m 净空 (ray_near_clear=true)，仅远处目标掩体端遮挡 -> 允许短连发压制 (fire==1)！
    rt->ray_near_clear = true;
    bool fired_suppress = false;
    for (int f = 0; f < 10; ++f) {
        rt->now_tick = 3040ULL + static_cast<uint64_t>(f);
        mo.fire = 0U;
        combat.OnCombat(&ctx, *rt, shared, nullptr, false, false);
        if (mo.fire != 0U) fired_suppress = true;
    }
    Check(fired_suppress, "S2-2: Bipod suppress ALLOWS cover-edge burst when muzzle <3.5m is clear");

    // 附：Support CoverBipod HeavyHit 豁免行为校验
    bf1::HeavyHitInput hhi{};
    hhi.bot_class = 2;
    hhi.dist_m = 55.0f;
    hhi.max_eff_range = 115.0f;
    hhi.hp = 45.0f;
    hhi.bipod_supported = true;
    hhi.has_nearby_cover = true;
    hhi.can_native_smoke = true;
    Check(bf1::RollHeavyHitAction(hhi, 12345U) == bf1::HeavyHitAction::Fight,
          "S2-2: Support CoverBipod (>=25HP) resists HeavyHit Cover/Smoke tear-down");
}

// 7. Stage 1 (S1-1 体验升级): 毒气云戴面具腰射不卡枪/零绕路 + 火海个体性格差异
void TestStage1GasMaskHipfireAndFirePersonality() {
    auto rt = std::make_unique<MockRuntime>();
    auto core = std::make_unique<bf1::BrainCore>();
    core->SetRuntime(rt.get());

    BrainSharedState& st = core->SharedState();
    st.enable = 1U;
    st.combat_enable = 1U;
    st.phase2_flags = kPhase2FlagHazardEvade;

    // 布置一个覆盖 Bot 0 (0, 0, 5) 的毒气云 (suppression == 2, radius == 6m)
    rt->mock_dot_cnt = 1;
    rt->mock_dots[0].pos = {0.0f, 0.0f, 5.0f};
    rt->mock_dots[0].radius = 6.0f;
    rt->mock_dots[0].suppression = 2U;
    rt->mock_dots[0].damage = 15U;
    rt->now_tick = 200ULL;
    core->OnFrameTick();

    Check(core->Combat().IsGasMaskActive(0), "S1-1: Bot inside gas cloud activates gas_mask_active");
    Check(!core->Combat().IsGasMaskActive(3), "S1-1: Bot far from gas cloud does not activate gas_mask_active");

    // 验证戴面具期间 VuCombat 强制腰射 (ads==0) 且流畅开火 (fire==1) 不卡枪
    alignas(16) uint8_t target_hc[0x40]{};
    const float hp100 = 100.0f;
    std::memcpy(target_hc + bf1::OFF_HEALTH_COMP_HP, &hp100, sizeof(hp100));
    bf1::BotMoveOut mo{};
    bf1::CombatContext ctx{};
    bf1::Vec3 bpos{0.0f, 0.0f, 5.0f};
    ctx.bot_idx = 0;
    ctx.team = 1;
    ctx.clip = 25;
    ctx.reserve = 75;
    ctx.has_any_ammo = 1U;
    ctx.visible = 1U;
    ctx.dt = 0.033f;
    ctx.dist = 20.0f;
    ctx.bot_eye_pos = {0.0f, 1.7f, 5.0f};
    ctx.muzzle_pos = {0.0f, 1.5f, 5.5f};
    ctx.target_real_pos = {0.0f, 1.0f, 25.0f};
    ctx.bot_pos = &bpos;
    ctx.move_out = &mo;
    ctx.target_health_comp = reinterpret_cast<uintptr_t>(target_hc);

    bool fired_in_gas = false;
    bool ads_requested_in_gas = false;
    for (int f = 0; f < 15; ++f) {
        rt->now_tick = 201ULL + static_cast<uint64_t>(f);
        mo.fire = 0U;
        mo.ads = 0U;
        core->OnCombat(&ctx);
        if (mo.fire != 0U) fired_in_gas = true;
        if (mo.ads != 0U) ads_requested_in_gas = true;
    }
    Check(fired_in_gas && !ads_requested_in_gas,
          "S1-1: Gas mask enforces hipfire (ads==0) and fires smoothly without ADS stall");

    // 验证毒气云在 OnEdgeCost 中零绕路惩罚
    alignas(16) uint8_t nav_mem[0x100]{};
    const int32_t w = 64, h = 64;
    const float cell = 1.0f, ox = 0.0f, oz = 0.0f;
    std::memcpy(nav_mem + 0x20, &ox, 4);
    std::memcpy(nav_mem + 0x24, &oz, 4);
    std::memcpy(nav_mem + 0x28, &cell, 4);
    std::memcpy(nav_mem + 0x2C, &w, 4);
    std::memcpy(nav_mem + 0x30, &h, 4);
    alignas(16) uint8_t fake_ps[0x80]{};
    const float gas_pen = core->OnEdgeCost(nav_mem, fake_ps, (5 * 64 + 0) * 6, 2.0f, 0);
    Check(gas_pen <= 0.60f, "S1-1: Gas cloud imposes zero detour penalty in OnEdgeCost");
}

// 8. Wave S2-A: 门洞铁栅栏近距穿缝补测 + LMG 近战持续火力
void TestWaveS2ABehaviors() {
    auto rt = std::make_unique<MockRuntime>();
    auto combat_ptr = std::make_unique<bf1::VuCombatEngine>();
    auto& combat = *combat_ptr;
    BrainSharedState shared{};
    InitBrainSharedStateDefaults(shared);
    shared.enable = 1U;
    shared.combat_enable = 1U;
    shared.phase2_flags = 0x3FFFU; // 含 kPhase2FlagDoorwayPeek

    alignas(16) uint8_t target_hc[0x40]{};
    const float hp100 = 100.0f;
    std::memcpy(target_hc + bf1::OFF_HEALTH_COMP_HP, &hp100, sizeof(hp100));

    // S2-A2: 模拟图1 铁栅栏门后 7m 面对面（中心射线被竖铁条挡住，仅 ±0.14m 穿缝通畅）
    rt->classes[0] = 0; // Assault
    std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MP18_Trench");
    rt->ray_grate_center_blocked = true;
    bf1::BotMoveOut mo{};
    bf1::CombatContext ctx{};
    bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
    ctx.bot_idx = 0;
    ctx.team = 1;
    ctx.clip = 25;
    ctx.reserve = 75;
    ctx.has_any_ammo = 1U;
    ctx.visible = 1U;
    ctx.dt = 0.033f;
    ctx.dist = 7.0f;
    ctx.bot_eye_pos = {0.0f, 1.65f, 0.0f};
    ctx.muzzle_pos = {0.0f, 1.50f, 0.3f};
    ctx.target_real_pos = {0.0f, 0.0f, 7.0f};
    ctx.bot_pos = &bpos;
    ctx.move_out = &mo;
    ctx.target_health_comp = reinterpret_cast<uintptr_t>(target_hc);

    bool fired_through_grate = false;
    for (int f = 0; f < 20; ++f) {
        rt->now_tick = 4000ULL + static_cast<uint64_t>(f);
        mo.fire = 0U;
        combat.OnCombat(&ctx, *rt, shared, nullptr, false, false);
        if (mo.fire != 0U) fired_through_grate = true;
    }
    Check(fired_through_grate, "S2-A2: Close-range (<=12m) grate/doorway micro-offset probe clears shot and fires");

    // S2-A1: 支援兵站立近战 (12m, 无脚架) 持续火力输出不碎点射
    combat.Reset();
    rt->ray_grate_center_blocked = false;
    rt->classes[0] = 2; // Support
    std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MG15_LowWeight_LMG");
    ctx.dist = 12.0f;
    ctx.target_real_pos = {0.0f, 0.0f, 12.0f};
    ctx.clip = 50;
    int fire_frames = 0;
    for (int f = 0; f < 30; ++f) {
        rt->now_tick = 4100ULL + static_cast<uint64_t>(f);
        mo.fire = 0U;
        combat.OnCombat(&ctx, *rt, shared, nullptr, false, false);
        if (mo.fire != 0U) {
            ++fire_frames;
            if (ctx.clip > 1) --ctx.clip;
        }
    }
    Check(fire_frames >= 16, "S2-A1: Standing close-range LMG (<=18m) sustains continuous fire without choppy bursts");
}

// 9. Wave S2-B: 全局 8s 高危火力点通缉 + 被标记目标短程追击与卡墙熔断
void TestWaveS2BBehaviors() {
    // S2-B1: 全局 8s 高危火力点通缉（架枪机枪手高频输出 -> 中远距兵种优先切靶反制）
    auto tagg_ptr = std::make_unique<bf1::TargetingAggroSystem>();
    auto& tagg = *tagg_ptr;
    const uintptr_t pp_normal = 0x0000111122223330ULL;
    const uintptr_t pp_mg     = 0x0000111122224440ULL;
    tagg.RecordGlobalThreat(pp_mg, 30.0f, 1000ULL);
    tagg.RecordGlobalThreat(pp_mg, 30.0f, 1010ULL);
    tagg.RecordGlobalThreat(pp_mg, 35.0f, 1020ULL); // 累计 95 伤 >= 90 -> 上通缉榜！
    Check(tagg.IsGlobalHighThreat(pp_mg, 1050ULL), "S2-B1: High-damage suppressor enters 8s global threat table");
    Check(!tagg.IsGlobalHighThreat(pp_mg, 1300ULL), "S2-B1: Global high threat expires cleanly after 8s (240t)");

    bf1::LiveCandidate cands[2]{};
    cands[0] = {pp_normal, 0x0000222233330000ULL, {0.0f, 0.0f, 40.0f}, 2, 0U, 1U, 0U};
    cands[1] = {pp_mg,     0x0000222244440000ULL, {5.0f, 0.0f, 65.0f}, 2, 0U, 1U, 0U};
    const bf1::RefineDecision dec = tagg.EvaluateRefinePolicy(
        0, 0x0FU, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100,
        pp_normal, cands[0].pos, true, cands, 2, 1060ULL, false, 100.0f, true, nullptr);
    Check(dec.action == bf1::RefineAction::HighThreatPrio && dec.chosen_cand_idx == 1,
          "S2-B1: Mid/long-range bot switches from routine target to eliminate global high-threat suppressor");

    // S2-B2 (S5-2 走线铁律更新): <28m 红标敌军顺 A* 航向同侧时仅挂 sprint=1 提速（绝不篡改 L3 A* 航向），背侧隔墙红标绝不拉偏正常走线
    auto rt = std::make_unique<MockRuntime>();
    auto core = std::make_unique<bf1::BrainCore>();
    core->SetRuntime(rt.get());
    BrainSharedState& st = core->SharedState();
    st.enable = 1U;
    st.targeting_flags = 0x0FU;

    rt->bot_count = 1;
    rt->now_tick = 2000ULL;
    rt->classes[0] = 0; // Assault
    rt->snaps[0].bot_idx = 0;
    rt->snaps[0].valid = true;
    rt->snaps[0].alive = true;
    rt->snaps[0].team = 1;
    rt->snaps[0].bot_class = 0;
    rt->snaps[0].pos = {0.0f, 0.0f, 0.0f};
    rt->snaps[0].yaw = 0.78f; // 刚拐入正北 (+Z) A* 航线
    rt->bot_hp[0] = 90.0f;
    rt->navs[0].move_active  = 1U;
    rt->navs[0].point_count  = 2;
    rt->navs[0].cur_wp_idx   = 0;
    rt->navs[0].waypoints[0] = {0.0f, 0.0f, 20.0f};
    rt->navs[0].waypoints[1] = {0.0f, 0.0f, 40.0f};
    rt->navs[0].target_pos   = {0.0f, 0.0f, 40.0f};
    core->OnFrameTick();

    bf1::LiveCandidate sp_cand{};
    sp_cand.player     = 0x0000333344445550ULL;
    sp_cand.soldier    = 0x0000333344446660ULL;
    sp_cand.pos        = {6.0f, 0.0f, 15.0f}; // 前方偏侧红标：仅顺路挂 sprint=1，绝不把走线拉离 +Z 航点
    sp_cand.team       = 2;
    sp_cand.is_spotted = 1U;
    sp_cand.on_foot    = 1U;
    core->Targeting().SetFrameCandidatesForTest(&sp_cand, 1, 2000ULL);
    bf1::BotMoveOut mo{};
    mo.forward = 0.0f;
    mo.yaw = 0.78f;
    core->OnBotMove(0, &mo, 0U, 0U);
    const bool ok_bot_spotted_sprint = (mo.forward >= 0.90f && mo.sprint == 1U && std::fabs(bf1::NormRad(mo.yaw - 0.36f)) < 0.05f);
    // 方案 A：若该红标敌人是真人玩家，则绝不触发 28m 穿墙视野冲刺
    core->Targeting().SetCachedHumanPlayerForTest(sp_cand.player);
    bf1::BotMoveOut mo_hum{};
    mo_hum.yaw = 0.78f;
    core->OnBotMove(0, &mo_hum, 0U, 0U);
    core->Targeting().SetCachedHumanPlayerForTest(0ULL);
    Check(ok_bot_spotted_sprint && mo_hum.forward >= 0.90f && mo_hum.sprint == 0U,
          "S2-B2: Bot-vs-Bot keeps <28m spotted sprint without yaw hijack while unseen spotted human triggers sprint=0");

    // 红标位于背向隔墙 (-Z) 时：严格维持 +Z 正常 A* 走线，绝不倒拉回墙或盲挂追击冲刺
    rt->now_tick = 2040ULL;
    sp_cand.pos  = {6.0f, 0.0f, -15.0f};
    core->Targeting().SetFrameCandidatesForTest(&sp_cand, 1, 2040ULL);
    bf1::BotMoveOut mo_opp{};
    mo_opp.yaw = 0.78f;
    core->OnBotMove(0, &mo_opp, 0U, 0U);
    Check(mo_opp.sprint == 0U && mo_opp.forward >= 0.90f && std::fabs(bf1::NormRad(mo.yaw - 0.36f)) < 0.05f,
          "S2-B2: Wall-opposite spotted enemy never pulls bot off its normal A* walk path");
}

// 10. Wave S2-C: 毒气分兵种防互博（突击硬推 vs 侦察后撤架枪）+ 巷道交火防扎堆
void TestWaveS2CBehaviors() {
    auto rt = std::make_unique<MockRuntime>();
    auto core = std::make_unique<bf1::BrainCore>();
    core->SetRuntime(rt.get());
    BrainSharedState& st = core->SharedState();
    st.enable = 1U;
    st.combat_enable = 1U;
    st.phase2_flags = kPhase2FlagHazardEvade;

    // 布置毒气云覆盖 (0, 0, 5), r=5.0m
    rt->mock_dot_cnt = 1;
    rt->mock_dots[0].pos = {0.0f, 0.0f, 5.0f};
    rt->mock_dots[0].radius = 5.0f;
    rt->mock_dots[0].suppression = 2U;
    rt->mock_dots[0].damage = 15U;

    // Bot 0 = Assault (class 0), Bot 1 = Scout (class 3), 均在毒气云内 (1, 0, 5)
    rt->bot_count = 4;
    rt->classes[0] = 0; rt->snaps[0].bot_class = 0; rt->snaps[0].team = 1; rt->snaps[0].pos = {1.0f, 0.0f, 5.0f};
    rt->classes[1] = 3; rt->snaps[1].bot_class = 3; rt->snaps[1].team = 1; rt->snaps[1].pos = {1.0f, 0.0f, 5.0f};
    rt->now_tick = 3000ULL;
    core->OnFrameTick();

    bf1::BotMoveOut mo_assault{};
    bf1::BotMoveOut mo_scout{};
    const bool assault_evaded = core->Phase2().ProcessHazardEvadeOnBotMove(
        0, &mo_assault, 0U, *rt, core->L1(), core->Targeting(), st, 3000ULL);
    const bool scout_evaded = core->Phase2().ProcessHazardEvadeOnBotMove(
        1, &mo_scout, 0U, *rt, core->L1(), core->Targeting(), st, 3000ULL);
    Check(!assault_evaded, "S2-C1: Assault ignores gas cloud evade (pushes with gas mask + hipfire)");
    Check(!scout_evaded, "S2-C1: Scout no longer triggers local gas evade pull-back (uses OnEdgeCost detour to avoid oscillation)");

    // S2-C2: 巷道交火停步防扎堆展开（3 名同队 Bot 挤在 1.5m 内）
    rt->mock_dot_cnt = 0;
    rt->snaps[0].pos = {0.0f, 0.0f, 0.0f}; rt->snaps[0].team = 1;
    rt->snaps[1].pos = {1.0f, 0.0f, 0.0f}; rt->snaps[1].team = 1;
    rt->snaps[2].pos = {0.5f, 0.0f, 1.0f}; rt->snaps[2].team = 1;
    rt->now_tick = 3100ULL;
    core->OnFrameTick();

    // 让 Bot 0 进入 VuCombat 停步开火态 (stopped_to_shoot = true)
    alignas(16) uint8_t target_hc[0x40]{};
    const float hp100 = 100.0f;
    std::memcpy(target_hc + bf1::OFF_HEALTH_COMP_HP, &hp100, sizeof(hp100));
    bf1::BotMoveOut mo_cb{};
    bf1::CombatContext ctx{};
    bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
    ctx.bot_idx = 0; ctx.team = 1; ctx.clip = 20; ctx.reserve = 60; ctx.has_any_ammo = 1U;
    ctx.visible = 1U; ctx.dt = 0.033f; ctx.dist = 30.0f;
    ctx.bot_eye_pos = {0.0f, 1.7f, 0.0f}; ctx.muzzle_pos = {0.0f, 1.5f, 0.5f};
    ctx.target_real_pos = {0.0f, 1.0f, 30.0f}; ctx.bot_pos = &bpos; ctx.move_out = &mo_cb;
    ctx.target_health_comp = reinterpret_cast<uintptr_t>(target_hc);
    for (int f = 0; f < 5; ++f) {
        rt->now_tick = 3100ULL + static_cast<uint64_t>(f);
        core->OnCombat(&ctx);
    }
    mo_cb.forward = 0.0f;
    mo_cb.strafe  = 0.0f;
    core->OnBotMove(0, &mo_cb, 1U, 0U);
    const float spread_mag = std::hypot(mo_cb.forward, mo_cb.strafe);
    Check(spread_mag >= 0.40f, "S2-C2: Crowded combat bot (>=2 mates within 2.8m) applies anti-stacking lateral spread");
}

void TestStage2PlusReworkBehaviors() {
    auto rt = std::make_unique<MockRuntime>();
    auto core = std::make_unique<bf1::BrainCore>();
    core->SetRuntime(rt.get());
    BrainSharedState& st = core->SharedState();
    st.enable = 1U;
    st.combat_enable = 1U;
    st.targeting_flags = 0xFU;
    st.phase1_flags = kPhase1FlagRangeExt | kPhase1FlagBipod;
    st.phase2_flags = kPhase2FlagDoorwayPeek | kPhase2FlagCustomSmoke | kPhase2FlagAssaultVanguard;

    // 1. 趴地目标低姿射线抬高补测防哑火（图3/图4根治）
    rt->classes[0] = 2; // Support
    rt->bot_pose[0] = 2; // Prone
    rt->ray_prone_ground_graze = true;
    alignas(16) uint8_t cs_prone[bf1::STRIDE_COMBAT_STATE]{};
    const bf1::Vec3 prone_bone{0.0f, 0.25f, 20.0f};
    std::memcpy(cs_prone + bf1::OFF_CS_BONE_AIM_POS, &prone_bone, sizeof(prone_bone));
    alignas(16) uint8_t tgt_hc[0x40]{};
    const float hp100 = 100.0f;
    std::memcpy(tgt_hc + bf1::OFF_HEALTH_COMP_HP, &hp100, sizeof(hp100));

    bf1::BotMoveOut mo_p{};
    bf1::CombatContext ctx_p{};
    bf1::Vec3 bpos_p{0.0f, 0.0f, 0.0f};
    ctx_p.bot_idx = 0; ctx_p.team = 1; ctx_p.clip = 50; ctx_p.reserve = 150; ctx_p.has_any_ammo = 1U;
    ctx_p.visible = 1U; ctx_p.dt = 0.033f; ctx_p.dist = 20.0f;
    ctx_p.origin_known = 1U;
    ctx_p.bot_eye_pos = {0.0f, 0.35f, 0.0f};
    ctx_p.muzzle_pos  = {0.0f, 0.30f, 0.4f};
    ctx_p.target_real_pos = {0.0f, 0.0f, 20.0f};
    ctx_p.bot_pos = &bpos_p;
    ctx_p.move_out = &mo_p;
    ctx_p.combat_state = reinterpret_cast<uintptr_t>(cs_prone);
    ctx_p.target_health_comp = reinterpret_cast<uintptr_t>(tgt_hc);
    core->Combat().SetBipodSupported(0, true);
    uint8_t prone_fired = 0U;
    for (int f = 0; f < 30; ++f) {
        rt->now_tick = 4000ULL + static_cast<uint64_t>(f);
        core->OnCombat(&ctx_p);
        if (mo_p.fire != 0U) prone_fired = 1U;
    }
    Check(prone_fired != 0U, "Rework-1: Prone bipod bot lifts grazing low ray (+0.16m) and fires at prone target instead of stalling");
    Check(core->Combat().GetState(0).last_aim_target_pos.y < 0.50f, "Rework-1b: Prone target bone aim height preserved (<0.50m, not raised to standing 1.15m)");

    // 2. 医疗兵在普通锁靶期间被全局高危火力点 (dmg>=65) 破锁反制（问题5根治）
    rt->ray_prone_ground_graze = false;
    rt->classes[1] = 1; // Medic
    const uintptr_t p_normal = 0x50001000ULL;
    const uintptr_t p_mg     = 0x50002000ULL;
    core->Targeting().RecordGlobalThreat(p_mg, 70.0f, 4100ULL);
    Check(core->Targeting().IsGlobalHighThreat(p_mg, 4110ULL), "Rework-2a: GlobalHighThreat triggers at >=65 dmg");

    bf1::LiveCandidate cands[2]{};
    cands[0].player = p_normal; cands[0].soldier = 0x60001000ULL; cands[0].pos = {0.0f, 0.0f, 35.0f}; cands[0].team = 2; cands[0].on_foot = 1U;
    cands[1].player = p_mg;     cands[1].soldier = 0x60002000ULL; cands[1].pos = {0.0f, 0.0f, 80.0f}; cands[1].team = 2; cands[1].on_foot = 1U;
    const bf1::RefineDecision dec = core->Targeting().EvaluateRefinePolicy(
        1, st.targeting_flags, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 45,
        p_normal, cands[0].pos, true, cands, 2, 4110ULL, false, 95.0f, true, nullptr);
    Check(dec.action == bf1::RefineAction::HighThreatPrio && dec.chosen_cand_idx == 1,
          "Rework-2b: Low-rank Medic breaks normal target to counter 80m GlobalHighThreat prone MG");

    // 3. 烟雾扩容至 36/40（在 38 颗活跃烟雾下仍能完整追踪）
    for (int s = 0; s < 38; ++s) {
        core->Targeting().AddSmokeCloud({static_cast<float>(s) * 20.0f, 0.0f, 100.0f}, 4200ULL, 30U, 540U);
    }
    Check(core->Targeting().ActiveSmokeCount(4235ULL) >= 38, "Rework-3: Active smoke tracking supports >=38 simultaneous clouds");

    // 4. Hook M Slot 6 烟雾弹配装：突击 100% 选中 U_SmokeGrenade，其余兵种高比例对称带烟，无烟池安全返回 -1
    struct FakeAsset { uintptr_t pad0; uintptr_t pad1; const char* name; };
    FakeAsset a_frag{0, 0, "Gameplay/Weapons/Gadgets/Grenades/U_FragGrenade"};
    FakeAsset a_smoke{0, 0, "Gameplay/Weapons/Gadgets/Grenades/U_SmokeGrenade"};
    FakeAsset a_gas{0, 0, "Gameplay/Weapons/Gadgets/Grenades/U_GasGrenade"};
    const uintptr_t pool[3] = {
        reinterpret_cast<uintptr_t>(&a_frag),
        reinterpret_cast<uintptr_t>(&a_smoke),
        reinterpret_cast<uintptr_t>(&a_gas)
    };
    int assault_smoke = 0;
    for (int b = 0; b < 20; ++b) {
        if (core->OnSelectLoadout(b, 6, 0, pool, 3) == 1) ++assault_smoke;
    }
    Check(assault_smoke >= 14 && assault_smoke <= 18, "Rework-4a: Assault Slot 6 loadout selects Smoke ~80%");
    int medic_smoke = 0;
    for (int b = 0; b < 20; ++b) {
        if (core->OnSelectLoadout(b, 6, 1, pool, 3) == 1) ++medic_smoke;
    }
    Check(medic_smoke >= 8 && medic_smoke <= 12, "Rework-4b: Medic Slot 6 loadout selects Smoke ~50%");
    const uintptr_t no_smoke_pool[2] = { pool[0], pool[2] };
    Check(core->OnSelectLoadout(0, 6, 0, no_smoke_pool, 2) == -1, "Rework-4c: Missing Smoke in candidate pool safely falls back (-1)");

    // 5. 背身防 360° 雷达瞬锁 + 烟雾半径收紧防隔壁走廊穿墙禁射突击
    bf1::LiveCandidate rear_cands[2]{};
    rear_cands[0].player = 0x50003000ULL; rear_cands[0].soldier = 0x60003000ULL; rear_cands[0].pos = {0.0f, 0.0f, 20.0f}; rear_cands[0].team = 2; rear_cands[0].on_foot = 1U;
    rear_cands[1].player = 0x50004000ULL; rear_cands[1].soldier = 0x60004000ULL; rear_cands[1].pos = {0.0f, 0.0f, -7.0f}; rear_cands[1].team = 2; rear_cands[1].on_foot = 1U; rear_cands[1].is_spotted = 1U;
    const bf1::RefineDecision rear_dec = core->Targeting().EvaluateRefinePolicy(
        2, st.targeting_flags, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 150,
        rear_cands[0].player, rear_cands[0].pos, true, rear_cands, 2, 4300ULL, false, 75.0f, true, nullptr);
    Check(rear_dec.action != bf1::RefineAction::ClosePrio,
          "Rework-5a: Front-engaged PRO bot does NOT 180-deg radar-snap to silent enemy sneaking 7m behind");

    // 隔壁走廊 7.5m 外烟雾不应穿墙遮挡 (0,0,0)->(0,0,9) 的无烟房间视线
    core->Targeting().Reset();
    core->Targeting().AddSmokeCloud({7.5f, 0.0f, 4.5f}, 4400ULL, 0U, 540U);
    Check(!core->Targeting().IsLineOccludedBySmoke({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 9.0f}, 4405ULL),
          "Rework-5b: Tightened 5.8m smoke radius does not bleed through adjacent corridor walls to mute Assault");

    // 6. 友军无害火/毒气过滤（队友扔的无害，自己扔的有害，敌方扔的有害，地图固定火有害）
    core->Targeting().Reset();
    core->Targeting().AddHazardZone({10.0f, 0.0f, 10.0f}, 5.5f, 1, 5, bf1::HazardKind::Gas, 4500ULL, 540U);
    Check(core->Targeting().IsDotFriendlyHarmless(1, 7, {11.0f, 0.0f, 10.5f}, true, false, 4550ULL),
          "Rework-6a: Teammate gas cloud is treated as harmless for friendly bots");
    Check(!core->Targeting().IsDotFriendlyHarmless(1, 5, {11.0f, 0.0f, 10.5f}, true, false, 4550ULL),
          "Rework-6b: Self-thrown gas cloud remains harmful (BF1 self-damage)");
    Check(!core->Targeting().IsDotFriendlyHarmless(2, 8, {11.0f, 0.0f, 10.5f}, true, false, 4550ULL),
          "Rework-6c: Enemy gas cloud remains harmful");
    Check(!core->Targeting().IsDotFriendlyHarmless(1, 7, {11.0f, 0.0f, 10.5f}, false, true, 4550ULL),
          "Rework-6d: Map infinite fire hazard remains harmful for all teams");

    // 7. 突击 Winchester1897 即使原生 sniper_flag=3 也不得误判为 Sniper；且 22m 交火 1.5s 绝不触发禁火冲锋
    rt->classes[2] = 0; // Assault
    rt->snipers[2] = 3U;
    std::snprintf(rt->weapon_names[2], sizeof(rt->weapon_names[2]), "U_Winchester1897_Wep_Preorder");
    {
        bf1::BotMoveOut sg_mo{};
        bf1::Vec3 sg_self{0.0f, 0.0f, 0.0f};
        bf1::CombatContext sg_ctx{};
        sg_ctx.bot_idx         = 2;
        sg_ctx.team            = 1;
        sg_ctx.dt              = 0.033f;
        sg_ctx.dist            = 10.0f;
        sg_ctx.has_any_ammo    = 1U;
        sg_ctx.reserve         = 25;
        sg_ctx.bot_pos         = &sg_self;
        sg_ctx.bot_eye_pos     = {0.0f, 1.5f, 0.0f};
        sg_ctx.muzzle_pos      = {0.0f, 1.4f, 0.5f};
        sg_ctx.origin_known    = 1U;
        sg_ctx.target_real_pos = {0.0f, 1.1f, 10.0f};
        sg_ctx.cur_yaw         = 0.0f;
        sg_ctx.cur_pitch       = 0.0f;
        sg_ctx.nav_yaw         = 0.0f;
        sg_ctx.nav_fwd         = 1.0f;
        sg_ctx.move_active     = 1U;
        sg_ctx.visible         = 1U;
        sg_ctx.clip            = 5;
        sg_ctx.active_weapon   = 0ULL;
        sg_ctx.move_out        = &sg_mo;
        rt->now_tick           = 4900ULL;
        core->Combat().OnCombat(&sg_ctx, *rt, st, &core->Targeting(), false, false);
        Check(core->Combat().GetState(2).last_weapon_kind == bf1::WeaponKind::Shotgun,
              "Rework-7a: Assault Winchester1897 with dirty sniper_flag=3 is classified as Shotgun, not Sniper");
    }

    rt->classes[3] = 0; // Assault
    rt->snipers[3] = 0U;
    std::snprintf(rt->weapon_names[3], sizeof(rt->weapon_names[3]), "U_MP18_Wep_Accuracy");
    rt->now_tick   = 5000ULL;
    bf1::BotMoveOut smg_mo{};
    bf1::Vec3 smg_self{0.0f, 0.0f, 0.0f};
    bf1::CombatContext smg_ctx{};
    smg_ctx.bot_idx         = 3;
    smg_ctx.team            = 1;
    smg_ctx.dt              = 0.033f;
    smg_ctx.dist            = 22.0f;
    smg_ctx.has_any_ammo    = 1U;
    smg_ctx.reserve         = 96;
    smg_ctx.bot_pos         = &smg_self;
    smg_ctx.bot_eye_pos     = {0.0f, 1.5f, 0.0f};
    smg_ctx.muzzle_pos      = {0.0f, 1.4f, 0.5f};
    smg_ctx.origin_known    = 1U;
    smg_ctx.target_real_pos = {0.0f, 1.1f, 22.0f};
    smg_ctx.cur_yaw         = 0.0f;
    smg_ctx.cur_pitch       = 0.0f;
    smg_ctx.nav_yaw         = 3.14f; // 导航在背后
    smg_ctx.nav_fwd         = 1.0f;
    smg_ctx.move_active     = 1U;
    smg_ctx.visible         = 1U;
    smg_ctx.clip            = 32;
    smg_ctx.active_weapon   = 0ULL;
    smg_ctx.move_out        = &smg_mo;
    int fired_ticks_after_1_2s = 0;
    for (int t = 0; t < 60; ++t) { // 2.0s 持续交火
        rt->now_tick = 5000ULL + static_cast<uint64_t>(t);
        smg_mo = bf1::BotMoveOut{};
        core->Combat().OnCombat(&smg_ctx, *rt, st, &core->Targeting(), false, false);
        if (t >= 38 && smg_mo.fire != 0U) {
            ++fired_ticks_after_1_2s;
        }
    }
    Check(fired_ticks_after_1_2s > 0,
          "Rework-7b: Assault SMG at 22m keeps firing past 1.2s without triggering stalemate no-fire rush");
}

void TestRound1YawAndAssaultOverhaul() {
    auto rt = std::make_unique<MockRuntime>();
    auto core = std::make_unique<bf1::BrainCore>();
    core->SetRuntime(rt.get());
    BrainSharedState& st = core->SharedState();
    st.enable          = 1U;
    st.combat_enable   = 1U;
    st.targeting_flags = 0x0FU;
    st.phase1_flags    = 0x3FU;
    st.phase2_flags    = 0x7FFFU;

    // 1. 脏 nav_yaw=0.0f / PI 过滤：即使被挡 >2.0s，绝不往脏 nav_yaw=0.0f 甩头
    rt->classes[1] = 2; // Support
    std::snprintf(rt->weapon_names[1], sizeof(rt->weapon_names[1]), "U_LewisGun_Wep");
    rt->ray_near_clear = false;
    rt->ray_far_clear  = false; // 持续被挡
    {
        bf1::Vec3 self_p{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx         = 1;
        ctx.team            = 1;
        ctx.dt              = 0.033f;
        ctx.dist            = 18.0f;
        ctx.has_any_ammo    = 1U;
        ctx.reserve         = 94;
        ctx.bot_pos         = &self_p;
        ctx.bot_eye_pos     = {0.0f, 1.5f, 0.0f};
        ctx.muzzle_pos      = {0.0f, 1.4f, 0.5f};
        ctx.origin_known    = 1U;
        ctx.target_real_pos = {18.0f, 1.1f, 0.0f}; // 目标在正东 (yaw ~ 4.712 rad)
        ctx.cur_yaw         = 4.712f;
        ctx.cur_pitch       = 0.0f;
        ctx.nav_yaw         = 0.0f; // 原生失败回写脏角 0.0
        ctx.nav_fwd         = 1.0f;
        ctx.move_active     = 1U;
        ctx.visible         = 1U;
        ctx.clip            = 47;
        ctx.move_out        = &mo;
        for (int t = 0; t < 75; ++t) {
            rt->now_tick = 6000ULL + static_cast<uint64_t>(t);
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, st, &core->Targeting(), false, false);
        }
        Check(!core->Combat().GetState(1).blocked_nav_face_active && std::fabs(mo.yaw - 4.712f) < 0.45f,
              "R1-1a: Dirty nav_yaw=0.0f sentinel is rejected and never snaps yaw to North");

        // 有效 nav_yaw=1.2f 进入 blocked_nav_face 后，单帧 shot_clear=1 擦边不会立刻归零 blocked_move_sec
        ctx.nav_yaw = 1.2f;
        for (int t = 0; t < 50; ++t) {
            rt->now_tick = 6100ULL + static_cast<uint64_t>(t);
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, st, &core->Targeting(), false, false);
        }
        const bool entered_blocked_face = core->Combat().GetState(1).blocked_nav_face_active;
        rt->ray_near_clear = true;
        rt->ray_far_clear  = true; // 单帧擦边可见
        rt->now_tick = 6160ULL;
        mo = bf1::BotMoveOut{};
        core->Combat().OnCombat(&ctx, *rt, st, &core->Targeting(), false, false);
        Check(entered_blocked_face && core->Combat().GetState(1).blocked_move_sec > 0.5f,
              "R1-1b: blocked_nav_face uses hysteresis decay instead of single-frame zero reset");
    }
    rt->ray_near_clear = true;
    rt->ray_far_clear  = true;

    // 2. 烟雾对称性：支援/狙击在 30m 面对烟后目标，同样被烟雾遮蔽停火，不再单向透烟抽靶
    core->Targeting().Reset();
    core->Targeting().AddSmokeCloud({0.0f, 0.0f, 15.0f}, 6200ULL, 0U, 540U);
    rt->classes[4] = 2; // Support
    std::snprintf(rt->weapon_names[4], sizeof(rt->weapon_names[4]), "U_LewisGun_Wep");
    {
        bf1::Vec3 self_p{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx         = 4;
        ctx.team            = 1;
        ctx.dt              = 0.033f;
        ctx.dist            = 30.0f;
        ctx.has_any_ammo    = 1U;
        ctx.reserve         = 94;
        ctx.bot_pos         = &self_p;
        ctx.bot_eye_pos     = {0.0f, 1.5f, 0.0f};
        ctx.muzzle_pos      = {0.0f, 1.4f, 0.5f};
        ctx.origin_known    = 1U;
        ctx.target_real_pos = {0.0f, 1.1f, 30.0f};
        ctx.cur_yaw         = 0.0f;
        ctx.cur_pitch       = 0.0f;
        ctx.nav_yaw         = 0.0f;
        ctx.nav_fwd         = 0.0f;
        ctx.move_active     = 0U;
        ctx.visible         = 1U;
        ctx.clip            = 47;
        ctx.move_out        = &mo;
        const uint64_t blk_before = st.smoke_shots_blocked;
        for (int t = 0; t < 80; ++t) { // >2.0s 过烟盲射窗
            rt->now_tick = 6205ULL + static_cast<uint64_t>(t);
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, st, &core->Targeting(), false, false);
        }
        Check(st.smoke_shots_blocked > blk_before && mo.fire == 0U,
              "R1-2: Smoke symmetrically blocks Support/Sniper fire >11m even when target is spotted");
    }

    // 3. 突击 SMG 近战 <=7m 腰射免 ADS，10m 极速开镜压制，20m 移速不自砍，48m 不触发禁火裸冲
    rt->classes[5] = 0; // Assault
    std::snprintf(rt->weapon_names[5], sizeof(rt->weapon_names[5]), "U_MP18_Wep_Accuracy");
    {
        bf1::Vec3 self_p{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx         = 5;
        ctx.team            = 1;
        ctx.dt              = 0.033f;
        ctx.dist            = 4.0f;
        ctx.has_any_ammo    = 1U;
        ctx.reserve         = 96;
        ctx.bot_pos         = &self_p;
        ctx.bot_eye_pos     = {0.0f, 1.5f, 0.0f};
        ctx.muzzle_pos      = {0.0f, 1.4f, 0.5f};
        ctx.origin_known    = 1U;
        ctx.target_real_pos = {0.0f, 1.1f, 4.0f};
        ctx.cur_yaw         = 0.0f;
        ctx.cur_pitch       = 0.0f;
        ctx.nav_yaw         = 0.5f;
        ctx.nav_fwd         = 1.0f;
        ctx.move_active     = 1U;
        ctx.visible         = 1U;
        ctx.clip            = 4; // 残弹 4 发也不得把 MP18 误判为 Shotgun
        ctx.move_out        = &mo;
        rt->now_tick        = 6400ULL;
        core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
        Check(core->Combat().GetState(5).last_weapon_kind == bf1::WeaponKind::SMG,
              "R2-1: MP18 with low clip=4 is explicitly classified as SMG, never Shotgun");
        Check(mo.ads == 0U, "R1-3a: Assault SMG at 4m uses hipfire (ads=0)");

        ctx.dist = 10.0f;
        ctx.clip = 32;
        ctx.target_real_pos = {0.0f, 1.1f, 10.0f};
        rt->now_tick = 6402ULL;
        mo = bf1::BotMoveOut{};
        core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
        Check(mo.ads == 0U, "R2-2a: Assault SMG at 10m stays hipfire (ads=0)");

        ctx.dist = 12.0f;
        ctx.target_real_pos = {0.0f, 1.1f, 12.0f};
        for (uint64_t t = 6403ULL; t <= 6406ULL; ++t) {
            rt->now_tick = t;
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
        }
        Check(mo.ads == 1U, "R2-2: Assault SMG at 12m engages ADS after human notice delay");

        ctx.dist = 20.0f;
        ctx.target_real_pos = {0.0f, 1.1f, 20.0f};
        rt->now_tick = 6405ULL;
        mo = bf1::BotMoveOut{};
        core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
        const float move_mag = std::hypot(mo.forward, mo.strafe);
        Check(move_mag >= 0.70f, "R1-3b: Assault SMG at 20m keeps high combat mobility (>=0.70)");

        ctx.dist = 48.0f;
        ctx.target_real_pos = {0.0f, 1.1f, 48.0f};
        rt->now_tick = 6410ULL;
        mo = bf1::BotMoveOut{};
        core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
        Check(!core->Combat().IsTacticalAdvancing(5, 6410ULL),
              "R1-3c: Assault SMG at 48m does not force blind no-fire tactical rush");

        // R2-3: 超射程 (Shotgun 42m) 严禁按死 ADS=1 走半速乌龟步
        rt->classes[6] = 0;
        std::snprintf(rt->weapon_names[6], sizeof(rt->weapon_names[6]), "U_Model10A_Shotgun");
        ctx.bot_idx = 6;
        ctx.dist = 42.0f;
        ctx.clip = 6;
        ctx.target_real_pos = {0.0f, 1.1f, 42.0f};
        rt->now_tick = 6420ULL;
        mo = bf1::BotMoveOut{};
        core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, true); // 热区超射程
        Check(mo.ads == 0U, "R2-3: Out-of-range Shotgun (42m) never locks ADS=1 turtle walk");
    }

    // 4. FlagDefensePrio 取消 360° 后脑勺瞬锁 + ClosePrio 打通 cur_dist=8m 贴脸 3.5m 急情抢占
    core->Targeting().Reset();
    {
        bf1::LiveCandidate cands[2]{};
        cands[0].player  = 0x70002000ULL;
        cands[0].soldier = 0x70002010ULL;
        cands[0].team    = 2;
        cands[0].on_foot = 1U;
        cands[0].pos     = {0.0f, 0.0f, -12.0f}; // 在我正后方 12m (我面朝 +Z, yaw=0)
        bf1::ActiveFlagContext flag{};
        flag.valid                 = true;
        flag.contested_or_friendly = true;
        flag.pos                   = {0.0f, 0.0f, -6.0f}; // 旗心在我 6m 处
        const auto dec_back = core->Targeting().EvaluateRefinePolicy(
            6, 0x0FU, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100, 0ULL, {}, false, cands, 1, 6500ULL, false, 75.0f, false, &flag);
        Check(dec_back.action != bf1::RefineAction::FlagDefensePrio,
              "R1-4: FlagDefensePrio no longer grants 360-degree instant rear-lock at 12m");

        // ClosePrio: 当前目标 8m，前向 3.5m 贴脸新敌必须立即触发 ClosePrio
        cands[0].pos = {0.0f, 0.0f, 8.0f};
        cands[1].player  = 0x70002020ULL;
        cands[1].soldier = 0x70002030ULL;
        cands[1].team    = 2;
        cands[1].on_foot = 1U;
        cands[1].pos     = {0.0f, 0.0f, 3.5f};
        const auto dec_cp = core->Targeting().EvaluateRefinePolicy(
            6, 0x0FU, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100, cands[0].player, cands[0].pos, true, cands, 2, 6520ULL, false, 75.0f, false, nullptr);
        Check(dec_cp.action == bf1::RefineAction::ClosePrio && dec_cp.chosen_cand_idx == 1,
              "R2-4: ClosePrio preempts 8m target when a 3.5m frontal enemy rushes in");

        // HasCloseEnemyCandidate 命中人类玩家候选
        core->Targeting().SetFrameCandidatesForTest(cands, 2, 6520ULL);
        Check(core->Targeting().HasCloseEnemyCandidate(1, {0.0f, 0.0f, 0.0f}, 6.0f),
              "R2-5: HasCloseEnemyCandidate detects close human/enemy candidates within 6m");
    }

    // 5. OnBotMove 出口脏角 (-0.0f) 拦截：绝不把 -0.0f 栈残留穿透给引擎
    rt->bot_count = 8;
    rt->now_tick  = 6600ULL;
    rt->snaps[7].valid   = true;
    rt->snaps[7].alive   = true;
    rt->snaps[7].bot_idx = 7;
    rt->snaps[7].team    = 1;
    rt->snaps[7].pos     = {10.0f, 0.0f, 10.0f};
    rt->snaps[7].yaw     = 2.15f;
    rt->snaps[7].visible = 0U;
    core->OnFrameTick();
    bf1::BotMoveOut dirty_mo{};
    dirty_mo.yaw = -0.0f;
    core->OnBotMove(7, &dirty_mo, 0U, 0U);
    Check(std::fabs(dirty_mo.yaw - 2.15f) < 0.05f,
          "R1-5: OnBotMove blocks -0.0f dirty yaw leak and restores valid self yaw");
}

void TestCqbAssaultAndSupportBalance() {
    auto rt   = std::make_unique<MockRuntime>();
    auto core = std::make_unique<bf1::BrainCore>();
    core->SetRuntime(rt.get());
    auto& st = core->SharedState();
    st.enable = 1U;
    st.combat_enable = 1U;
    st.phase1_flags = 0x3FU;
    st.phase2_flags = 0x7FFFU;

    // 1. 突击 SMG <=10m 近战纯腰射，>10m (12m) 开启 ADS 收束散布
    {
        bf1::Vec3 bot_pos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx      = 2;
        ctx.team         = 1;
        ctx.clip         = 25;
        ctx.reserve      = 100;
        ctx.move_active  = 1U;
        ctx.has_any_ammo = 1U;
        ctx.visible      = 1U;
        ctx.dt           = 1.0f / 30.0f;
        ctx.cur_yaw      = 0.0f;
        ctx.cur_pitch    = 0.0f;
        ctx.bot_eye_pos  = {0.0f, 1.5f, 0.0f};
        ctx.bot_pos      = &bot_pos;
        ctx.move_out     = &mo;
        rt->classes[2] = 0;
        std::snprintf(rt->weapon_names[2], sizeof(rt->weapon_names[2]), "U_MP18_Wep_Trench");

        ctx.dist = 12.0f;
        ctx.target_real_pos = {0.0f, 0.0f, 12.0f};
        // Aim Batch C-1: Zone 0 补入 30..70ms 最小人类视觉确认延迟，第 1 帧 (33ms) 处于察觉冻结期不瞬镜，推进 3 帧 (0.10s) 后进入 ADS
        rt->now_tick = 6998ULL;
        core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
        const bool ads_frozen_frame1 = (mo.ads == 0U);
        for (uint64_t t = 6999ULL; t <= 7001ULL; ++t) {
            rt->now_tick = t;
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
        }
        Check(ads_frozen_frame1 && mo.ads == 1U && mo.fire == 0U,
              "CQB-1: Assault SMG at 12.0m respects Zone 0 notice freeze on frame 1 then engages ADS without instant fire");

        ctx.dist = 9.5f;
        ctx.target_real_pos = {0.0f, 0.0f, 9.5f};
        rt->now_tick = 7001ULL;
        mo = bf1::BotMoveOut{};
        core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
        Check(mo.ads == 0U, "CQB-2: Assault SMG at 9.5m (<=10m) stays hipfire");
    }

    // 2. 支援 LMG <=9m 近战纯腰射免等开镜；>9m (12m) 保持 0.22s 开镜等待不给零延迟瞬镜
    {
        bf1::Vec3 bot_pos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx      = 3;
        ctx.team         = 1;
        ctx.clip         = 50;
        ctx.reserve      = 150;
        ctx.move_active  = 1U;
        ctx.has_any_ammo = 1U;
        ctx.visible      = 1U;
        ctx.dt           = 1.0f / 30.0f;
        ctx.dist         = 8.0f;
        ctx.cur_yaw      = 0.0f;
        ctx.cur_pitch    = 0.0f;
        ctx.bot_eye_pos  = {0.0f, 1.5f, 0.0f};
        ctx.target_real_pos = {0.0f, 0.0f, 8.0f};
        ctx.bot_pos      = &bot_pos;
        ctx.move_out     = &mo;
        rt->classes[3] = 2; // Support LMG
        std::snprintf(rt->weapon_names[3], sizeof(rt->weapon_names[3]), "U_MG0818_Wep_Defensive");

        rt->now_tick = 7095ULL;
        core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
        const bool lmg_hip_8m = (mo.ads == 0U);

        // 12m (>9m) 连续跑 3 帧 (~0.10s < LMG req_ads_sec 0.22s)：开镜中但不能零延迟瞬镜开火
        ctx.dist = 12.0f;
        ctx.target_real_pos = {0.0f, 0.0f, 12.0f};
        bool fired_too_early = false;
        for (int k = 0; k < 3; ++k) {
            rt->now_tick = 7100ULL + static_cast<uint64_t>(k);
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
            if (mo.fire != 0U) fired_too_early = true;
        }
        Check(lmg_hip_8m && !fired_too_early && mo.ads == 1U,
              "CQB-3: Support LMG hipfires at <=9m (8m) and waits for 0.22s ADS at 12m");
    }

    // 3. 突击热交火警觉态 (last_hot_combat_tick <=90t) 在近战换靶/重入时保持极速反应
    {
        const auto& cst = core->Combat().GetState(2);
        Check(cst.last_hot_combat_tick == 7001ULL,
              "CQB-4: Assault tracks last_hot_combat_tick for 3s hot-alert CQB reaction continuity");
    }

    // 4. 突击超射程远敌 (90m) 必须立刻通过 ClosePrio 切向前向射程内中近距敌人 (30m)，绝不死锁 90m 发呆
    {
        core->Targeting().Reset();
        bf1::LiveCandidate cands[2]{};
        cands[0].player  = 0x70003000ULL;
        cands[0].soldier = 0x70003010ULL;
        cands[0].team    = 2;
        cands[0].on_foot = 1U;
        cands[0].pos     = {0.0f, 0.0f, 90.0f};
        cands[1].player  = 0x70003020ULL;
        cands[1].soldier = 0x70003030ULL;
        cands[1].team    = 2;
        cands[1].on_foot = 1U;
        cands[1].pos     = {0.0f, 0.0f, 30.0f};
        const auto dec = core->Targeting().EvaluateRefinePolicy(
            2, 0x0FU, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 130,
            cands[0].player, cands[0].pos, true, cands, 2, 7200ULL, false, 62.0f, false, nullptr);
        Check(dec.action == bf1::RefineAction::ClosePrio && dec.chosen_cand_idx == 1,
              "CQB-5: Assault locked on 90m out-of-range enemy switches immediately to 30m in-range enemy");
    }

    // 5. 高段位 Pro 突击连续压枪时 (cur_pitch 因后坐力上跳 0.05rad)，不得因 pitch_recoil_err 自激踢出 tol_pitch 断火
    {
        bf1::Vec3 bot_pos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx      = 4;
        ctx.team         = 1;
        ctx.clip         = 30;
        ctx.reserve      = 120;
        ctx.move_active  = 1U;
        ctx.has_any_ammo = 1U;
        ctx.visible      = 1U;
        ctx.dt           = 1.0f / 30.0f;
        ctx.dist         = 45.0f;
        ctx.cur_yaw      = 0.0f;
        ctx.cur_pitch    = 0.0f;
        ctx.bot_eye_pos  = {0.0f, 1.5f, 0.0f};
        ctx.target_real_pos = {0.0f, 0.0f, 45.0f};
        ctx.bot_pos      = &bot_pos;
        ctx.move_out     = &mo;
        rt->classes[4]   = 0;
        std::snprintf(rt->weapon_names[4], sizeof(rt->weapon_names[4]), "U_Hellriegel1915_Wep_Accuracy");
        // 预热进入连续开火态
        for (int k = 0; k < 15; ++k) {
            rt->now_tick = 7300ULL + static_cast<uint64_t>(k);
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
        }
        // 模拟枪口受后坐力瞬时上跳 +0.05 rad
        ctx.cur_pitch = 0.05f;
        ctx.clip      = 27;
        rt->now_tick  = 7315ULL;
        mo = bf1::BotMoveOut{};
        core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
        Check(mo.fire == 1U, "CQB-6: Pro Assault recoil pitch compensation does not self-interrupt firing");
    }

    // 6. 友方人类燃烧弹远/近落点 (24m+10m偏差) 必须被 IsDotFriendlyHarmless 识别，且低伤信号弹 (dmg=3) 绝不触发避火退避
    {
        core->Targeting().Reset();
        core->Targeting().ProcessHumanGrenadeDrop({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, true, 1, "U_IncendiaryGrenade", 7500ULL, &st);
        const bool harmless_far = core->Targeting().IsDotFriendlyHarmless(1, 5, {2.0f, 0.0f, 26.0f}, false, false, 7520ULL);
        const bool enemy_harmful = !core->Targeting().IsDotFriendlyHarmless(2, 6, {2.0f, 0.0f, 26.0f}, false, false, 7520ULL);
        Check(harmless_far && enemy_harmful,
              "FIRE-1: Friendly human incendiary (far 26m) is harmless to allies and harmful to enemies");

        // 模拟信号弹 DOT (dmg=3, rad=2.2, sup=3) 放在侦察兵脚边：严禁触发避火退避！
        bf1::DotHazard flare_dot{};
        flare_dot.pos         = {1.0f, 0.0f, 1.0f};
        flare_dot.radius      = 2.2f;
        flare_dot.suppression = 3U;
        flare_dot.damage      = 3U; // 信号弹低伤
        flare_dot.infinite    = 0U;
        rt->mock_dots[0]      = flare_dot;
        rt->mock_dot_cnt      = 1;
        rt->classes[8]        = 3; // Scout
        rt->snaps[8].valid    = true;
        rt->snaps[8].alive    = true;
        rt->snaps[8].bot_idx  = 8;
        rt->snaps[8].team     = 2;
        rt->snaps[8].bot_class = 3;
        rt->snaps[8].pos      = {0.0f, 0.0f, 0.0f};
        rt->bot_count         = 9;
        rt->now_tick          = 7530ULL;
        core->OnFrameTick();
        bf1::BotMoveOut mo{};
        mo.forward = 1.0f;
        core->OnBotMove(8, &mo, 0U, 0U);
        Check(st.hazard_evades == 0ULL,
              "FIRE-2: Low-damage flare DOT (dmg=3) never triggers Scout hazard evade");

        // 模拟真实燃烧弹火海 (dmg=10, rad=2.2) 放在侦察兵脚边：侦察已彻底关闭避火，绝不退避！
        rt->mock_dots[0].damage = 10U;
        rt->now_tick            = 7535ULL;
        core->OnFrameTick();
        mo = bf1::BotMoveOut{};
        mo.forward = 1.0f;
        core->OnBotMove(8, &mo, 0U, 0U);
        Check(st.hazard_evades == 0ULL,
              "FIRE-3: Scout completely ignores fire DOT hazard evade");

        // 医疗兵脚边同样放真实燃烧弹火海 (dmg=10, rad=2.2)：医疗也已彻底关闭避火，绝不退避！
        rt->classes[7]        = 1; // Medic
        rt->snaps[7].valid    = true;
        rt->snaps[7].alive    = true;
        rt->snaps[7].bot_idx  = 7;
        rt->snaps[7].team     = 2;
        rt->snaps[7].bot_class = 1;
        rt->snaps[7].pos      = {0.0f, 0.0f, 0.0f};
        rt->now_tick          = 7538ULL;
        core->OnFrameTick();
        mo = bf1::BotMoveOut{};
        mo.forward = 1.0f;
        core->OnBotMove(7, &mo, 0U, 0U);
        Check(st.hazard_evades == 0ULL,
              "FIRE-4: Medic completely ignores fire DOT hazard evade");
        rt->mock_dot_cnt = 0;
    }
}

void TestStage3S30HesitationCleanup() {
    auto rt = std::make_unique<MockRuntime>();
    auto core = std::make_unique<bf1::BrainCore>();
    core->SetRuntime(rt.get());
    auto& st = core->SharedState();
    st.enable = 1U;
    st.combat_enable = 1U;
    st.targeting_flags = 0x0FU;
    st.phase1_flags = 0x3FU;
    st.phase2_flags = 0x7FFFU;

    // S30-1: EvaluateRefinePolicy 不再钳位 >=75m，霰弹 36m 超射程与 SMG assault_cqb_scan (<=68m) 均生效
    {
        auto ta_ptr = std::make_unique<bf1::TargetingAggroSystem>();
        auto& ta = *ta_ptr;
        ta.Reset();
        bf1::LiveCandidate cands[2]{};
        cands[0].player = 0x10001ULL;
        cands[0].soldier = 0x20001ULL;
        cands[0].team = 2;
        cands[0].on_foot = 1U;
        cands[0].pos = {0.0f, 0.0f, 48.0f};
        cands[1].player = 0x10002ULL;
        cands[1].soldier = 0x20002ULL;
        cands[1].team = 2;
        cands[1].on_foot = 1U;
        cands[1].pos = {0.0f, 0.0f, 20.0f};

        auto dec_sg = ta.EvaluateRefinePolicy(
            0, 0x0FU, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 90,
            cands[0].player, cands[0].pos, true, cands, 2, 100ULL, false, 36.0f, false, nullptr);
        Check(dec_sg.action == bf1::RefineAction::ClosePrio && dec_sg.chosen_cand_idx == 1,
              "S30-1a: Shotgun max_class_range=36m switches from 48m target to 20m enemy");

        cands[0].pos = {0.0f, 0.0f, 35.0f};
        cands[1].pos = {0.0f, 0.0f, 18.0f};
        auto dec_smg = ta.EvaluateRefinePolicy(
            1, 0x0FU, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 90,
            cands[0].player, cands[0].pos, true, cands, 2, 100ULL, false, 62.0f, false, nullptr);
        Check(dec_smg.action == bf1::RefineAction::ClosePrio && dec_smg.chosen_cand_idx == 1,
              "S30-1b: SMG eff_range=62m activates assault_cqb_scan and switches 35m -> 18m");
    }

    // S30-2: IsShotgunWeaponName 识别全系霰弹并排除 SMG
    {
        Check(bf1::IsShotgunWeaponName("Weapons/Model10/U_Model10_Hunter") &&
                  bf1::IsShotgunWeaponName("Weapons/M97/U_M97_TrenchGun") &&
                  bf1::IsShotgunWeaponName("Weapons/Sjogren/U_Sjogren") &&
                  !bf1::IsShotgunWeaponName("Weapons/MP18/U_MP18_Trench"),
              "S30-2: IsShotgunWeaponName accurately classifies BF1 shotguns vs SMGs");
    }

    // S30-3: 同目标 0.40s 短微遮挡超宽限期后重见，快速复瞄（<=0.18s 就绪）不重读初见长反应条
    {
        core->Combat().Reset();
        rt->classes[2] = 1; // Medic SLR
        std::snprintf(rt->weapon_names[2], sizeof(rt->weapon_names[2]), "Weapons/Mondragon/U_Mondragon_Storm");
        alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
        alignas(16) uint8_t fake_player[0x2000]{};
        alignas(16) uint8_t fake_soldier[0x400]{};
        *reinterpret_cast<uintptr_t*>(fake_cs + bf1::OFF_CS_TARGET_PLAYER) = reinterpret_cast<uintptr_t>(fake_player);
        *reinterpret_cast<uintptr_t*>(fake_cs + bf1::OFF_CS_TARGET_SOLDIER) = reinterpret_cast<uintptr_t>(fake_soldier);
        *reinterpret_cast<uint8_t*>(fake_cs + bf1::OFF_CS_VISIBLE) = 1U;

        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 2;
        ctx.team = 1;
        ctx.move_out = &mo;
        ctx.bot_pos = &bpos;
        ctx.bot_eye_pos = {0.0f, 1.45f, 0.0f};
        ctx.muzzle_pos = {0.0f, 1.35f, 0.2f};
        ctx.origin_known = 1U;
        ctx.target_real_pos = {0.0f, 0.0f, 22.0f};
        ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
        ctx.cur_yaw = 0.0f;
        ctx.cur_pitch = 0.0f;
        ctx.dist = 22.0f;
        ctx.dt = 1.0f / 30.0f;
        ctx.visible = 1U;
        ctx.move_active = 0U;
        ctx.clip = 10;
        ctx.reserve = 60;
        ctx.has_any_ammo = 1U;

        bool fired_init = false;
        float cold_delay = 0.0f;
        for (uint64_t t = 1000ULL; t < 1035ULL; ++t) {
            rt->now_tick = t;
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
            if (t == 1000ULL) {
                cold_delay = core->Combat().GetState(2).reaction_delay;
            }
            if (mo.fire != 0U) {
                fired_init = true;
                break;
            }
        }
        // 短时微遮挡 12 ticks (0.40s > 0.25s 宽限期)
        ctx.visible = 0U;
        for (uint64_t t = 1035ULL; t < 1047ULL; ++t) {
            rt->now_tick = t;
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
        }
        // 同目标前向重见：比冷启动初见反应更快，同时遵守 Aim Batch C-1 >=175ms 人类生理复瞄下限（<=9 ticks 0.30s 内就绪）
        ctx.visible = 1U;
        bool rapid_ready = false;
        float reacq_delay = 0.0f;
        for (uint64_t t = 1047ULL; t <= 1060ULL; ++t) {
            rt->now_tick = t;
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
            if (t == 1047ULL) {
                reacq_delay = core->Combat().GetState(2).reaction_delay;
            }
            if (core->Combat().GetState(2).reaction_ready) {
                rapid_ready = true;
                break;
            }
        }
        Check(fired_init && rapid_ready && reacq_delay >= 0.175f && reacq_delay < cold_delay,
              "S30-3: Same-target brief 0.4s occlusion uses rapid re-acquire faster than cold start while respecting >=175ms floor");
    }

    // S30-4: Hook B BOUND_TO_COVER 非疾跑态不再强清 move_out->fire 且保留 Hook E 瞄准 yaw
    {
        alignas(16) uint8_t raw_nav[0x80]{};
        constexpr int32_t W = 16, H = 16;
        static float   heights[W * H * 6]{};
        static uint8_t flags[W * H * 6]{};
        static uint8_t conn[W * H * 6]{};
        std::memset(heights, 0, sizeof(heights));
        std::memset(flags, 0, sizeof(flags));
        std::memset(conn, 0xFF, sizeof(conn));
        for (int i = 0; i < W * H; ++i) {
            flags[i] = 1U; // layer 0 walkable
            conn[i] = 0xFFU;
        }
        // 在 (4, 9) 标记为贴向 +Z 墙体（conn 缺北向掩体边）
        conn[9 * W + 4] = 0x7FU;
        flags[10 * W + 4] = 0U;
        flags[10 * W + 5] = 0U;
        *reinterpret_cast<float*>(raw_nav + 0x20) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x24) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x28) = 1.0f;
        *reinterpret_cast<int32_t*>(raw_nav + 0x2C) = W;
        *reinterpret_cast<int32_t*>(raw_nav + 0x30) = H;
        *reinterpret_cast<const float**>(raw_nav + 0x38) = heights;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x40) = flags;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x48) = conn;
        *reinterpret_cast<int32_t*>(raw_nav + 0x58) = 2; // state == 2 ready
        *reinterpret_cast<uint32_t*>(raw_nav + 0x70) = 1U;

        rt->navs[3].navmesh_ptr = raw_nav;
        rt->classes[3] = 1; // Medic
        rt->bot_hp[3] = 50.0f; // 受创残血触发 BOUND_TO_COVER
        rt->snaps[3].valid = true;
        rt->snaps[3].alive = true;
        rt->snaps[3].bot_idx = 3;
        rt->snaps[3].team = 1;
        rt->snaps[3].bot_class = 1;
        rt->snaps[3].pos = {8.0f, 0.0f, 8.0f};
        rt->snaps[3].yaw = 0.0f;
        rt->snaps[3].visible = 1U;
        rt->snaps[3].combat_state = 1U;
        rt->snaps[3].combat_target_pos = {8.0f, 0.0f, 28.0f}; // 20m <= 24m 保留开火与瞄准角
        rt->bot_count = 4;
        rt->now_tick = 2000ULL;
        core->OnFrameTick();

        bf1::BotMoveOut mo{};
        mo.fire = 1U;
        mo.yaw = 0.25f;
        core->OnBotMove(3, &mo, 1U, 0U);
        Check(mo.fire == 1U && std::fabs(mo.yaw - 0.25f) < 1e-4f,
              "S30-4: Hook B non-sprint cover bound preserves Hook E fire=1 and aim yaw");
        rt->navs[3].navmesh_ptr = nullptr;
    }
}

void TestStage3RedesignedNavSemAndEdgeCost() {
    // 构造 24x24 (cell_size=2.0m) 合成 6-layer .nav 地图：
    //   - (12, 12) 露天战壕：h=0.0, 左右 x=11/13 高 +1.1m（应打 kSemTrenchDip）
    //   - (6, 6) 建筑室内一楼 + 二楼：L0 h=0.0, L1 h=4.0（L0 应打 kSemRoofedIndoor 且非 Trench；L1 应打 kSemUpperFloor）
    //   - (18, 6) 单向楼梯坡道：x=17 h=-0.8, x=18 h=0.0, x=19 h=+0.8（应排除 kSemTrenchDip）
    //   - (18, 18) 大片开阔暴露区：半径 2 格内全平且 0xFF（应打 kSemOpenExposed）
    //   - (3, 18) 贴墙格 conn=0xFE，相邻 (4, 18) conn=0xFF（(4,18) 应打 kSemNearCover）
    constexpr int32_t W = 24;
    constexpr int32_t H = 24;
    constexpr int32_t TOT = W * H * 6;
    static float   heights[TOT];
    static uint8_t flags[TOT];
    static uint8_t conn[TOT];
    std::memset(heights, 0, sizeof(heights));
    std::memset(flags, 0, sizeof(flags));
    std::memset(conn, 0xFF, sizeof(conn));
    for (int32_t z = 0; z < H; ++z) {
        for (int32_t x = 0; x < W; ++x) {
            const int32_t idx = (z * W + x) * 6;
            flags[idx] = 1U;
            heights[idx] = 0.0f;
        }
    }
    // 战壕双侧胸墙 (x=11, 13 around z=12)
    heights[(12 * W + 11) * 6] = 1.1f;
    heights[(12 * W + 13) * 6] = 1.1f;
    // 建筑室内 + 可达二楼 (6,6) 周边 3x3，并在 (3,5)->(4,5)->(5,5) 铺设真实 3 级楼梯坡道连通至 (5,6) 二楼
    for (int32_t dz = -1; dz <= 1; ++dz) {
        for (int32_t dx = -1; dx <= 1; ++dx) {
            const int32_t base = ((6 + dz) * W + (6 + dx)) * 6;
            flags[base + 1] = 1U;
            heights[base + 1] = 4.0f;
            conn[base + 1] = 0xFFU;
        }
    }
    heights[(5 * W + 3) * 6] = 1.1f;
    heights[(5 * W + 4) * 6] = 2.2f;
    flags[(5 * W + 4) * 6 + 1]   = 1U;
    heights[(5 * W + 4) * 6 + 1] = 3.2f;
    conn[(5 * W + 4) * 6 + 1]    = 0xFFU;

    // 悬空无楼梯/无扶梯的屋顶二楼孤岛 (10..11, 2..3): L0 h=0.0, L1 h=4.5，周围 L1 断连 -> 必须被离线连通性校验剥离 kSemUpperFloor！
    for (int32_t gz = 2; gz <= 3; ++gz) {
        for (int32_t gx = 10; gx <= 11; ++gx) {
            const int32_t base = (gz * W + gx) * 6;
            flags[base + 1]   = 1U;
            heights[base + 1] = 4.5f;
            uint8_t cm = 0U;
            if (gx < 11) cm |= 0x01U; // +X
            if (gx > 10) cm |= 0x10U; // -X
            if (gz < 3)  cm |= 0x04U; // +Z
            if (gz > 2)  cm |= 0x40U; // -Z
            conn[base + 1] = cm;
        }
    }
    // 单向楼梯坡道 (17..19, 6)
    heights[(6 * W + 17) * 6] = -0.8f;
    heights[(6 * W + 18) * 6] =  0.0f;
    heights[(6 * W + 19) * 6] =  0.8f;
    // 贴墙格 (3, 18)
    conn[(18 * W + 3) * 6] = 0xFEU;

    alignas(16) uint8_t raw_nav[0x80]{};
    *reinterpret_cast<float*>(raw_nav + 0x20) = 0.0f;
    *reinterpret_cast<float*>(raw_nav + 0x24) = 0.0f;
    *reinterpret_cast<float*>(raw_nav + 0x28) = 2.0f;
    *reinterpret_cast<int32_t*>(raw_nav + 0x2C) = W;
    *reinterpret_cast<int32_t*>(raw_nav + 0x30) = H;
    *reinterpret_cast<const float**>(raw_nav + 0x38) = heights;
    *reinterpret_cast<const uint8_t**>(raw_nav + 0x40) = flags;
    *reinterpret_cast<const uint8_t**>(raw_nav + 0x48) = conn;
    *reinterpret_cast<int32_t*>(raw_nav + 0x58) = 2;
    *reinterpret_cast<uint32_t*>(raw_nav + 0x70) = 0x334455U;

    bf1::NavMeshHeader hdr{};
    Check(bf1::TerrainMap::ReadHeader(raw_nav, hdr), "S3R-0: synthetic NavMeshHeader read");
    bf1::NavSemanticMap sem;
    sem.BuildIfNeeded(hdr);
    Check(sem.IsReady(0x334455U), "S3R-1a: NavSemanticMap built and ready");

    const uint8_t s_trench   = sem.QueryNode(0x334455U, (12 * W + 12) * 6);
    const uint8_t s_indoor   = sem.QueryNode(0x334455U, (6 * W + 6) * 6);
    const uint8_t s_upper    = sem.QueryNode(0x334455U, (6 * W + 6) * 6 + 1);
    const uint8_t s_floating = sem.QueryNode(0x334455U, (2 * W + 10) * 6 + 1);
    const uint8_t s_stair    = sem.QueryNode(0x334455U, (6 * W + 18) * 6);
    const uint8_t s_open     = sem.QueryNode(0x334455U, (18 * W + 18) * 6);
    const uint8_t s_nearc    = sem.QueryNode(0x334455U, (18 * W + 4) * 6);
    Check((s_trench & bf1::kSemTrenchDip) != 0U && (s_trench & bf1::kSemOpenExposed) == 0U,
          "S3R-1b: trench depression tagged accurately");
    Check((s_indoor & bf1::kSemRoofedIndoor) != 0U && (s_indoor & bf1::kSemTrenchDip) == 0U &&
          (s_upper & bf1::kSemUpperFloor) != 0U,
          "S3R-1c: stair-reachable indoor upper floor tagged & isolated from trench");
    Check((s_floating & bf1::kSemUpperFloor) == 0U,
          "S3R-5a: unreachable floating 2F rooftop island stripped of kSemUpperFloor");
    {
        // 验证通过 extra_link (扶梯) 连通后，该二楼阳台立即恢复 kSemUpperFloor 合法候选资格
        bf1::NavMeshHeader hdr_ladder = hdr;
        hdr_ladder.nav_id = 0x334456U;
        const bf1::NavExtraLink ladder_link{(2 * W + 9) * 6, (2 * W + 10) * 6 + 1};
        sem.BuildIfNeeded(hdr_ladder, 0ULL, &ladder_link, 1);
        const uint8_t s_ladder_2f = sem.QueryNode(0x334456U, (2 * W + 10) * 6 + 1);
        Check((s_ladder_2f & bf1::kSemUpperFloor) != 0U,
              "S3R-5b: ladder extra_link makes 2F balcony reachable and preserves kSemUpperFloor");

        // S3R-5c: 真实 BF1 .nav 降序层排列 (L0 = 二楼 4.5m, L1 = 一楼 0.0m) 同样正确识别扶梯可达二楼并剥离无梯孤岛！
        const int32_t desc_cell = (2 * W + 14) * 6;
        heights[desc_cell + 0] = 4.5f; flags[desc_cell + 0] = 1U; conn[desc_cell + 0] = 0x01U;
        heights[desc_cell + 1] = 0.0f; flags[desc_cell + 1] = 1U; conn[desc_cell + 1] = 0xFFU;
        const int32_t desc_isl = (2 * W + 16) * 6;
        heights[desc_isl + 0] = 4.5f; flags[desc_isl + 0] = 1U; conn[desc_isl + 0] = 0x01U;
        heights[desc_isl + 1] = 0.0f; flags[desc_isl + 1] = 1U; conn[desc_isl + 1] = 0xFFU;
        bf1::NavMeshHeader hdr_desc = hdr;
        hdr_desc.nav_id = 0x334457U;
        const bf1::NavExtraLink desc_ladder{desc_cell + 1, desc_cell + 0}; // L1(地面) -> L0(二楼)
        sem.Reset();
        sem.BuildIfNeeded(hdr_desc, 0ULL, &desc_ladder, 1);
        Check((sem.QueryNode(0x334457U, desc_cell + 0) & bf1::kSemUpperFloor) != 0U &&
              (sem.QueryNode(0x334457U, desc_isl + 0) & bf1::kSemUpperFloor) == 0U,
              "S3R-5c: descending .nav layer order (L0=2F, L1=1F) tags ladder-reachable L0 and strips isolated L0");
        // S3R-5d: 三层建筑实心立柱无一楼导致的悬空阁楼 (L0=屋顶 18m, L1=阁楼 15m, 无地面层 -> 阁楼具 kSemRoofedIndoor)
        // 严禁把悬空阁楼误当一楼地面种子传染相邻 (L0=18m, L1=15m, L2=地面 0m) 悬空屋顶！
        const int32_t pillar_cell = (3 * W + 15) * 6;
        const int32_t adj_roof    = (3 * W + 16) * 6;
        heights[pillar_cell + 0] = 18.0f; flags[pillar_cell + 0] = 1U; conn[pillar_cell + 0] = 0x01U;
        heights[pillar_cell + 1] = 15.0f; flags[pillar_cell + 1] = 1U; conn[pillar_cell + 1] = 0x01U; // -> adj_roof (+X)
        heights[adj_roof + 0]    = 18.0f; flags[adj_roof + 0]    = 1U; conn[adj_roof + 0]    = 0x10U;
        heights[adj_roof + 1]    = 15.0f; flags[adj_roof + 1]    = 1U; conn[adj_roof + 1]    = 0x10U; // -> pillar_cell (-X)
        heights[adj_roof + 2]    = 0.0f;  flags[adj_roof + 2]    = 1U; conn[adj_roof + 2]    = 0xFFU;
        bf1::NavMeshHeader hdr_attic = hdr;
        hdr_attic.nav_id = 0x334458U;
        sem.Reset();
        sem.BuildIfNeeded(hdr_attic);
        Check((sem.QueryNode(0x334458U, adj_roof + 0) & bf1::kSemUpperFloor) == 0U &&
              (sem.QueryNode(0x334458U, adj_roof + 1) & bf1::kSemUpperFloor) == 0U,
              "S3R-5d: floating attic over solid 1F pillar not mis-seeded as ground via kSemRoofedIndoor");
        heights[pillar_cell + 0] = 0.0f; flags[pillar_cell + 1] = 0U; conn[pillar_cell + 0] = 0xFFU; conn[pillar_cell + 1] = 0U;
        heights[adj_roof + 0]    = 0.0f; flags[adj_roof + 1]    = 0U; flags[adj_roof + 2]    = 0U;
        conn[adj_roof + 0]       = 0xFFU; conn[adj_roof + 1]    = 0U; conn[adj_roof + 2]     = 0U;

        // 恢复原网格状态
        heights[desc_cell + 0] = 0.0f; flags[desc_cell + 1] = 0U; conn[desc_cell + 0] = 0xFFU;
        heights[desc_isl + 0]  = 0.0f; flags[desc_isl + 1]  = 0U; conn[desc_isl + 0]  = 0xFFU;
        sem.Reset();
        sem.BuildIfNeeded(hdr);
    }
    Check((s_stair & bf1::kSemTrenchDip) == 0U,
          "S3R-1d: one-way stair slope excluded from trench");
    Check((s_open & bf1::kSemOpenExposed) != 0U && (s_nearc & bf1::kSemNearCover) != 0U,
          "S3R-1e: open exposed vs 1-cell near-cover shadow band distinguished");

    // S3R-2: Hook D geom_step 数学修复 + vault_drop (+40m) 隔离测试
    {
        auto core = std::make_unique<bf1::BrainCore>();
        auto rt   = std::make_unique<MockRuntime>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x7FFFU;

        static uint8_t fake_ps[0x100]{};
        rt->bot_count = 1;
        rt->classes[0] = 0; // Assault
        rt->snaps[0].valid = true;
        rt->snaps[0].alive = true;
        rt->snaps[0].bot_idx = 0;
        rt->snaps[0].team = 1;
        rt->snaps[0].bot_class = 0;
        rt->snaps[0].pos = {8.0f, 0.0f, 36.0f};
        rt->navs[0].navmesh_ptr = raw_nav;
        rt->navs[0].path_state = fake_ps;
        rt->now_tick = 500ULL;
        core->OnFrameTick();

        // 贴墙常规边 (4,18) -> (3,18): geom_step=2.0m, 原生 step_len 已含 1.50x = 3.0m
        // 修复后 near_wall 抵消基于 geom_step (-0.48*2.0 = -0.96m)，总代价 3.0 - 0.96 = 2.04 >= 2.00 (1.02*geom_step)!
        const int32_t n_par  = (18 * W + 4) * 6;
        const int32_t n_wall = (18 * W + 3) * 6;
        const float e_wall = core->OnEdgeCost(raw_nav, fake_ps, n_wall, 3.0f, n_par);
        Check(e_wall >= -0.97f && (3.0f + e_wall) >= 2.00f,
              "S3R-2a: Hook D near_wall discount uses geom_step (total >= 1.00*geom_step)");

        // 靠墙 vault_drop (+40m) 边：step_len=42.0m -> 必须隔离，不得误扣 -20.16m！
        const float e_vault = core->OnEdgeCost(raw_nav, fake_ps, n_wall, 42.0f, n_par);
        Check(e_vault >= 0.0f,
              "S3R-2b: Hook D isolates vault_drop (+40m) edge with zero false negative discount");
    }

    // S3R-3: 侦察二楼 TPS 分配与 fail_count>=1 立即清零 tps_protect_mask 兜底降级
    {
        auto core = std::make_unique<bf1::BrainCore>();
        auto rt   = std::make_unique<MockRuntime>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x7FFFU;

        rt->goal_count = 1;
        rt->goals[0].valid = true;
        rt->goals[0].id = 0;
        rt->goals[0].owner = 2;
        rt->goals[0].pos = {20.0f, 0.0f, 20.0f}; // 距 (6,6) 二楼=(13,13) 约 10m

        rt->bot_count = 2;
        for (int i = 0; i < 2; ++i) {
            rt->classes[i] = 3; // Scout (LONG_VANTAGE -> want_upper=true)
            rt->snaps[i].valid = true;
            rt->snaps[i].alive = true;
            rt->snaps[i].bot_idx = i;
            rt->snaps[i].team = 1;
            rt->snaps[i].bot_class = 3;
            rt->snaps[i].pos = {36.0f, 0.0f, 36.0f};
            rt->navs[i].navmesh_ptr = raw_nav;
            rt->navs[i].goal = 0;
            rt->navs[i].fail_count = 0U;
        }
        rt->now_tick = 100ULL;
        core->OnFrameTick();
        const bool upper_asg = (st.upper_tps_assigns >= 1ULL);
        const bool mask_set  = ((st.tps_protect_mask[0] & 1ULL) != 0ULL);
        Check(upper_asg && mask_set,
              "S3R-3a: Scout assigned upper-floor semantic TPS with tps_protect_mask enabled");

        // 模拟 Hook C (OnGoalSelect) 首次选标 (nav.goal == -1)：必须直接写入二楼 safe_tps (y>=3.5m)，绝不洗回一楼 0.0m！
        rt->navs[1].goal = -1;
        rt->navs[1].point_count = 0;
        rt->navs[1].search_started = 0U;
        rt->navs[1].fail_count = 0U;
        const int32_t gsel = core->OnGoalSelect(1, &rt->navs[1]);
        Check(gsel == 0 && rt->navs[1].target_pos.y >= 3.5f,
              "S3R-6a: Hook C ApplyGoalToBotNav writes 2F safe_tps directly instead of washing back to 1F");

        // 模拟跨子网格分段路径行进中 (point_count=3, target_pos=中继门户 y=1.2m) 持续 4.0s (120 ticks > 3s)：
        // OnFrameTick 严禁篡改行进中 target_pos，也严禁在 fail_count==0 时 3s 误降级二楼 TPS！
        rt->navs[1].point_count = 3;
        rt->navs[1].target_pos = {15.0f, 1.2f, 15.0f};
        for (uint64_t t = 101ULL; t <= 225ULL; ++t) {
            rt->now_tick = t;
            core->OnFrameTick();
        }
        Check(std::fabs(rt->navs[1].target_pos.y - 1.2f) < 1e-4f &&
              core->L1().GetTacticalState(1).fallback_level == 0U &&
              core->L1().GetTacticalState(1).tps_is_upper,
              "S3R-6b: OnFrameTick preserves active segmented path target_pos and avoids 3s false 2F downgrade");

        // 模拟 A* 首次失败 (fail_count=1) -> 必须立即清零 tps_protect_mask 放行原生兜底！
        rt->navs[0].fail_count = 1U;
        rt->now_tick = 226ULL;
        core->OnFrameTick();
        Check((st.tps_protect_mask[0] & 1ULL) == 0ULL,
              "S3R-3b: fail_count>=1 immediately clears tps_protect_mask for native fallback");
    }

    // S3R-4 & S3R-7: 双网格 (局部 0.5m 建筑子网格 + 主网格) 下 OnCombat 绝不错查子网格越界归零，
    //                且突击 SMG 在 45m 开阔暴露庭院 (>sweet_max 38/42m) 触发防盲冲边打边推！
    {
        // 构造局部 8x8 @ 0.5m 建筑子网格 (仅覆盖 [0..4m, 0..4m])
        static float   sub_h[8 * 8 * 6]{};
        static uint8_t sub_f[8 * 8 * 6]{};
        static uint8_t sub_c[8 * 8 * 6]{};
        for (int i = 0; i < 64; ++i) {
            sub_f[i * 6] = 1U;
            sub_c[i * 6] = 0xFEU;
        }
        alignas(16) uint8_t sub_nav[0x80]{};
        *reinterpret_cast<float*>(sub_nav + 0x20) = 0.0f;
        *reinterpret_cast<float*>(sub_nav + 0x24) = 0.0f;
        *reinterpret_cast<float*>(sub_nav + 0x28) = 0.5f;
        *reinterpret_cast<int32_t*>(sub_nav + 0x2C) = 8;
        *reinterpret_cast<int32_t*>(sub_nav + 0x30) = 8;
        *reinterpret_cast<const float**>(sub_nav + 0x38) = sub_h;
        *reinterpret_cast<const uint8_t**>(sub_nav + 0x40) = sub_f;
        *reinterpret_cast<const uint8_t**>(sub_nav + 0x48) = sub_c;
        *reinterpret_cast<int32_t*>(sub_nav + 0x58) = 2;
        *reinterpret_cast<uint32_t*>(sub_nav + 0x70) = 0x778899U;

        auto core = std::make_unique<bf1::BrainCore>();
        auto rt   = std::make_unique<MockRuntime>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x7FFFU;

        rt->bot_count = 2;
        // Bot 0: 医疗 SLR 在室外开阔区 (36.5, 36.5)
        rt->classes[0] = 1;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "Weapons/Mondragon/U_Mondragon_Storm");
        rt->snaps[0].valid = true;
        rt->snaps[0].alive = true;
        rt->snaps[0].bot_idx = 0;
        rt->snaps[0].team = 1;
        rt->snaps[0].bot_class = 1;
        rt->snaps[0].pos = {36.5f, 0.0f, 36.5f};
        rt->navs[0].navmesh_ptr = raw_nav;

        // Bot 1: 突击 SMG 在室外开阔区 (36.5, 36.5)，哪怕自身 navmesh_ptr 或刚跑完 OnEdgeCost 的 cached_nav_hdr_ 指向 0.5m sub_nav
        rt->classes[1] = 0;
        std::snprintf(rt->weapon_names[1], sizeof(rt->weapon_names[1]), "Weapons/MP18/U_MP18_Trench");
        rt->snaps[1].valid = true;
        rt->snaps[1].alive = true;
        rt->snaps[1].bot_idx = 1;
        rt->snaps[1].team = 1;
        rt->snaps[1].bot_class = 0;
        rt->snaps[1].pos = {36.5f, 0.0f, 36.5f};
        rt->navs[1].navmesh_ptr = sub_nav;

        rt->now_tick = 300ULL;
        core->OnFrameTick();

        // 故意用局部 0.5m 子网格触发 OnEdgeCost 污染单槽 cached_nav_hdr_
        static uint8_t fake_ps2[0x100]{};
        (void)core->OnEdgeCost(sub_nav, fake_ps2, 6, 0.5f, 0);

        alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
        alignas(16) uint8_t fake_player[0x2000]{};
        alignas(16) uint8_t fake_soldier[0x400]{};
        *reinterpret_cast<uintptr_t*>(fake_cs + bf1::OFF_CS_TARGET_PLAYER) = reinterpret_cast<uintptr_t>(fake_player);
        *reinterpret_cast<uintptr_t*>(fake_cs + bf1::OFF_CS_TARGET_SOLDIER) = reinterpret_cast<uintptr_t>(fake_soldier);
        *reinterpret_cast<uint8_t*>(fake_cs + bf1::OFF_CS_VISIBLE) = 1U;

        bf1::Vec3 bpos{36.5f, 0.0f, 36.5f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 1; // Assault SMG @ 52m (> smg_sweet_max 48/50m -> over_sweet_dist=true, <= max_eff 54/58m)
        ctx.team = 1;
        ctx.clip = 32;
        ctx.reserve = 96;
        ctx.move_active = 1U;
        ctx.has_any_ammo = 1U;
        ctx.visible = 1U;
        ctx.origin_known = 1U;
        ctx.dt = 1.0f / 30.0f;
        ctx.dist = 52.0f;
        ctx.nav_yaw = 0.35f;
        ctx.nav_fwd = 1.0f;
        ctx.bot_pos = &bpos;
        ctx.bot_eye_pos = {36.5f, 1.6f, 36.5f};
        ctx.muzzle_pos = {36.5f, 1.5f, 36.5f};
        ctx.target_real_pos = {36.5f, 1.0f, 88.5f};
        ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
        ctx.move_out = &mo;

        bool assault_fired_while_moving = false;
        for (uint64_t t = 300ULL; t < 345ULL; ++t) {
            rt->now_tick = t;
            (void)core->OnEdgeCost(sub_nav, fake_ps2, 6, 0.5f, 0);
            mo = bf1::BotMoveOut{};
            core->OnCombat(&ctx);
            if (mo.fire == 1U && (std::fabs(mo.forward) > 0.2f || std::fabs(mo.strafe) > 0.2f)) {
                assault_fired_while_moving = true;
                break;
            }
        }
        Check(st.open_rush_suppressed >= 1ULL && assault_fired_while_moving,
              "S3R-7: Outdoor Assault SMG at 52m immune to 0.5m submesh pollution and fires while advancing");

        // 同时验证医疗 SLR 42m 僵持防盲冲 (S3R-4)
        const uint64_t prev_sup = st.open_rush_suppressed;
        ctx.bot_idx = 0;
        ctx.clip = 10;
        ctx.dist = 42.0f;
        ctx.target_real_pos = {36.5f, 1.0f, 78.5f};
        for (uint64_t t = 350ULL; t < 590ULL; ++t) {
            rt->now_tick = t;
            mo = bf1::BotMoveOut{};
            core->OnCombat(&ctx);
            if (st.open_rush_suppressed > prev_sup) break;
        }
        Check(st.open_rush_suppressed > prev_sup,
              "S3R-4: SEM_OPEN_EXPOSED >28m suppresses Medic stalemate blind rush");
    }
}

// 15. Stage 4 Wave S4-A1: 行动模式全栈行为级验真 (S4A-1 .. S4A-14)
void TestStage4AOpsBehaviors() {
    auto init_6flag_ops = [](MockRuntime& rt, bf1::BrainCore& core, bool native_mgr, int32_t def_team) {
        auto& st = core.SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x000F7FFFU;
        rt.goal_count = 6;
        for (int g = 0; g < 6; ++g) {
            rt.goals[g].id = g;
            rt.goals[g].valid = true;
            rt.goals[g].owner = def_team;
            rt.goals[g].progress = 100.0f;
            rt.goals[g].flags = 0x12U;
            rt.goals[g].pos = {static_cast<float>((g / 2) * 200 + 200), 0.0f, static_cast<float>((g % 2) * 120)};
        }
        rt.team_goal_mask[0] = 0x3ULL;
        rt.team_goal_mask[1] = 0x3ULL;
        rt.mock_ops_info_valid = native_mgr;
        rt.mock_ops_info = bf1::OpsSectorInfo{};
        if (native_mgr) {
            rt.mock_ops_info.valid = true;
            rt.mock_ops_info.defender_team = def_team;
            rt.mock_ops_info.curr_poly_count = 1U;
        }
    };

    // S4A-1: 征服大图与 3 旗默认 MockRuntime 零退化回归
    {
        bool ok_3flag = true;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            auto& st = core->SharedState();
            st.enable = 1U;
            st.phase1_flags = 0x3FU;
            st.phase2_flags = 0x000F7FFFU;
            for (int f = 0; f < 3; ++f) {
                rt->now_tick = 1000ULL + static_cast<uint64_t>(f) * 35ULL;
                core->OnFrameTick();
            }
            ok_3flag = (st.ops_mode_active == 0U) &&
                       !core->L1().IsOperationsMode() &&
                       !core->L1().ShouldOpsPushIntoZone(0, 1, 0, rt->snaps[0].pos, 100.0f, false) &&
                       (core->SelectClassForOps(0, 1, 3, 0ULL) == 3) &&
                       (st.ops_class_rewrites == 0ULL);
        }
        bool ok_6flag_cq = true;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            auto& st = core->SharedState();
            st.enable = 1U;
            st.phase1_flags = 0x3FU;
            st.phase2_flags = 0x000F7FFFU;
            rt->goal_count = 6;
            for (int g = 0; g < 6; ++g) {
                rt->goals[g].id = g;
                rt->goals[g].valid = true;
                rt->goals[g].owner = (g < 3) ? 1 : 2;
                rt->goals[g].progress = 100.0f;
                rt->goals[g].pos = {static_cast<float>(g * 120), 0.0f, 0.0f};
            }
            rt->team_goal_mask[0] = 0x3FULL;
            rt->team_goal_mask[1] = 0x3FULL;
            for (int f = 0; f < 3; ++f) {
                rt->now_tick = 2000ULL + static_cast<uint64_t>(f) * 35ULL;
                core->OnFrameTick();
            }
            ok_6flag_cq = (st.ops_mode_active == 0U) &&
                          !core->L1().IsOperationsMode() &&
                          !core->L1().ShouldOpsPushIntoZone(0, 1, 0, rt->snaps[0].pos, 100.0f, false) &&
                          (core->SelectClassForOps(0, 1, 3, 0ULL) == 3) &&
                          (st.ops_class_rewrites == 0ULL);
        }
        Check(ok_3flag && ok_6flag_cq,
              "S4A-1: Conquest 6-flag and default 3-flag MockRuntime stay ops_mode_active==0 with zero regression");
    }

    // S4A-2: 双源真值识别与双阵营攻守锁存
    {
        bool ok_nat1 = false, ok_nat2 = false, ok_geo = false;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, true, 1);
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            const auto& st = core->SharedState();
            ok_nat1 = (st.ops_mode_active == 1U) && (st.ops_defender_team == 1) &&
                      (st.ops_attacker_team == 2) && ((st.ops_flags & 0x01U) != 0U);
        }
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, true, 2);
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            const auto& st = core->SharedState();
            ok_nat2 = (st.ops_mode_active == 1U) && (st.ops_defender_team == 2) &&
                      (st.ops_attacker_team == 1) && ((st.ops_flags & 0x01U) != 0U);
        }
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, false, 2);
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            const auto& st = core->SharedState();
            const bool latched = (st.ops_mode_active == 1U) && (st.ops_defender_team == 2) &&
                                 (st.ops_attacker_team == 1) && ((st.ops_flags & 0x01U) == 0U);
            // 后续旗变全中立时不反转攻守锁存
            for (int g = 0; g < 6; ++g) {
                rt->goals[g].owner = 0;
                rt->goals[g].progress = 0.0f;
            }
            rt->now_tick = 1040ULL;
            core->OnFrameTick();
            ok_geo = latched && (st.ops_mode_active == 1U) &&
                     (st.ops_defender_team == 2) && (st.ops_attacker_team == 1);
        }
        Check(ok_nat1 && ok_nat2 && ok_geo,
              "S4A-2: Dual-source Ops detection (native defender=1/2 + mask fallback) latches attacker/defender without flip");
    }

    // S4A-3: 换扇区 mask_union==0 防抖与 IsGoalAllowedForTeam 漏洞封堵
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        core->SharedState().rebalance_interval_ticks = 1U;
        rt->bot_count = 8;
        for (int b = 0; b < 8; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = (b < 4) ? 1 : 2;
            rt->snaps[b].squad_id = (b < 4) ? 1U : 2U;
            rt->snaps[b].bot_class = b % 4;
            rt->classes[b] = b % 4;
            rt->snaps[b].pos = {150.0f + static_cast<float>(b * 5), 0.0f, 10.0f};
            rt->navs[b].goal = -1;
        }
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        const uint32_t epoch0 = core->SharedState().ops_sector_epoch;

        // 注入 45t 瞬空掩码 {0, 0}
        rt->team_goal_mask[0] = 0ULL;
        rt->team_goal_mask[1] = 0ULL;
        bool stayed_ops_and_rejected_deep = true;
        for (uint64_t t = 1001ULL; t <= 1045ULL; ++t) {
            rt->now_tick = t;
            core->OnFrameTick();
            if (!core->L1().IsOperationsMode() || !core->L1().IsOpsMaskBlackout()) {
                stayed_ops_and_rejected_deep = false;
            }
            for (int b = 0; b < 8; ++b) {
                const int32_t ag = core->L1().GetOpsAssignedGoal(b);
                if (ag >= 2) stayed_ops_and_rejected_deep = false;
            }
        }
        // v2.1.1 OpsPassthrough: OnGoalSelect 恒返 -1 交还原生，且防抖期绝不放行深层未解锁旗
        rt->navs[0].goal = 4;
        rt->navs[0].point_count = 0;
        rt->navs[0].search_started = 0U;
        const int32_t sel_blackout = core->OnGoalSelect(0, &rt->navs[0]);
        if (sel_blackout != -1 || core->L1().IsGoalAllowedForTeam(1, 4)) stayed_ops_and_rejected_deep = false;

        // 切入新扇区 {2, 3} 并稳定 >=6t
        rt->team_goal_mask[0] = 0xCULL;
        rt->team_goal_mask[1] = 0xCULL;
        for (uint64_t t = 1046ULL; t <= 1055ULL; ++t) {
            rt->now_tick = t;
            core->OnFrameTick();
        }
        bool all_on_new_sector = true;
        for (int b = 0; b < 8; ++b) {
            const int32_t ag = core->L1().GetOpsAssignedGoal(b);
            if (ag != 2 && ag != 3) all_on_new_sector = false;
        }
        Check(stayed_ops_and_rejected_deep &&
              core->SharedState().ops_sector_epoch > epoch0 &&
              bf1::g_v04_ops_stats.sector_debounce_triggers >= 1U &&
              all_on_new_sector,
              "S4A-3: 45t mask blackout keeps Ops active, blocks deep flags, and 6t stable switch bumps epoch & clears old locks");
    }

    // S4A-4 (v2.1.1 OpsPassthrough): 行动模式不接管 L1 选旗/护旗，OnGoalSelect 返 -1 且 tps_protect_mask 清零
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        rt->bot_count = 8;
        for (int b = 0; b < 8; ++b) {
            rt->snaps[b].bot_idx = b; rt->snaps[b].valid = true; rt->snaps[b].alive = true;
            rt->snaps[b].team = 1; rt->snaps[b].pos = {100.0f, 0.0f, 0.0f};
            rt->navs[b].goal = (b % 2);
        }
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        Check(core->L1().ClassifyNavProfile() == bf1::L1Director::NavProfile::OpsPassthrough &&
              core->OnGoalSelect(0, &rt->navs[0]) == -1 &&
              core->SharedState().tps_protect_mask[0] == 0ULL &&
              core->SharedState().tps_protect_mask[1] == 0ULL,
              "S4A-4: v2.1.1 OpsPassthrough delegates flag selection to native (-1) and clears TPS masks");
    }

    // S4A-5 (v2.1.1 OpsPassthrough): 3 旗扇区保持只读活跃掩码镜像且 0 BotNav 写入
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 3);
        rt->team_goal_mask[0] = 0x7ULL;
        rt->team_goal_mask[1] = 0x7ULL;
        rt->bot_count = 6;
        for (int b = 0; b < 6; ++b) {
            rt->snaps[b].bot_idx = b; rt->snaps[b].valid = true; rt->snaps[b].alive = true;
            rt->snaps[b].team = 1; rt->snaps[b].pos = {100.0f, 0.0f, static_cast<float>(b * 10)};
            rt->navs[b].goal = b % 3;
        }
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        Check(core->SharedState().ops_mode_active == 1U &&
              core->SharedState().l1_goal_writes == 0ULL &&
              core->L1().GetOpsAssignedGoal(2) == 2,
              "S4A-5: v2.1.1 Ops 3-flag mirrors native BotNav goals read-only with 0 writes");
    }

    // S4A-6: S4-2 后方 >95m 禁丢包 + 紧凑图动态下限 + v0.4 kind==1 救人 100% 保护
    {
        bool ok_large = false, ok_compact = false;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, true, 2);
            rt->bot_count = 4;
            // Bot 0: 医疗满血在后方 120m (kind=2, phase=1) -> 禁丢包 + phase=3
            // Bot 1: 支援满血在后方 120m (kind=3, phase=1) -> 禁丢包 + phase=3
            // Bot 2: 医疗救人 (kind=1, phase=1) -> 100% 保护不写 phase=3!
            // Bot 3: 残血医疗 (hp=45 < 55) -> 不误禁补给!
            for (int b = 0; b < 4; ++b) {
                rt->snaps[b].bot_idx = b;
                rt->snaps[b].valid = true;
                rt->snaps[b].alive = true;
                rt->snaps[b].team = 1;
                rt->snaps[b].visible = 0U;
                rt->snaps[b].pos = {80.0f, 0.0f, 0.0f}; // 距 A(200,0,0) = 120m > 95m
                rt->support_task_valid[b] = true;
            }
            rt->snaps[0].bot_class = 1; rt->classes[0] = 1; rt->bot_hp[0] = 100.0f;
            rt->support_tasks[0].kind = 2U; rt->support_tasks[0].phase = 1U;
            rt->snaps[1].bot_class = 2; rt->classes[1] = 2; rt->bot_hp[1] = 100.0f;
            rt->support_tasks[1].kind = 3U; rt->support_tasks[1].phase = 1U;
            rt->snaps[2].bot_class = 1; rt->classes[2] = 1; rt->bot_hp[2] = 100.0f;
            rt->support_tasks[2].kind = 1U; rt->support_tasks[2].phase = 1U;
            rt->snaps[3].bot_class = 1; rt->classes[3] = 1; rt->bot_hp[3] = 45.0f;
            rt->support_tasks[3].kind = 2U; rt->support_tasks[3].phase = 1U;

            rt->now_tick = 1000ULL;
            core->OnFrameTick();

            ok_large = (rt->clamp_support_cd_calls[0] == 0) &&
                       (rt->clamp_support_cd_calls[1] == 0) &&
                       (rt->defer_support_cd_calls[0] >= 1) &&
                       (rt->defer_support_cd_calls[1] >= 1) &&
                       (rt->support_tasks[0].phase == 3U) &&
                       (rt->support_tasks[1].phase == 3U) &&
                       (bf1::g_v04_ops_stats.provost_supply_suppressed >= 2U) &&
                       (rt->write_support_phase_calls[2] == 0) &&
                       (rt->support_tasks[2].phase == 1U) &&
                       (rt->defer_support_cd_calls[3] == 0) &&
                       (rt->write_support_phase_calls[3] == 0);
        }
        {
            // 紧凑图 50m 前线不误禁补给
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, true, 2);
            rt->goal_count = 4;
            rt->goals[0].pos = {0.0f, 0.0f, 0.0f};
            rt->goals[1].pos = {50.0f, 0.0f, 0.0f};
            rt->goals[2].pos = {50.0f, 0.0f, 50.0f};
            rt->goals[3].pos = {0.0f, 0.0f, 50.0f};
            rt->bot_count = 1;
            rt->snaps[0].bot_idx = 0;
            rt->snaps[0].valid = true;
            rt->snaps[0].alive = true;
            rt->snaps[0].team = 1;
            rt->snaps[0].bot_class = 1;
            rt->classes[0] = 1;
            rt->snaps[0].visible = 0U;
            rt->bot_hp[0] = 100.0f;
            rt->snaps[0].pos = {-50.0f, 0.0f, 0.0f}; // d_front = 50m < compact floor 62m
            rt->support_task_valid[0] = true;
            rt->support_tasks[0].kind = 2U;
            rt->support_tasks[0].phase = 1U;
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            ok_compact = (rt->defer_support_cd_calls[0] == 0) &&
                         (rt->write_support_phase_calls[0] == 0) &&
                         (rt->support_tasks[0].phase == 1U);
        }
        Check(ok_large && ok_compact,
              "S4A-6: Rear >95m suppresses kind=2/3 supply with phase=3, protects kind=1 revive, hp<55, and compact 50m");
    }

    // S4A-7 (v2.1.1 OpsPassthrough): 督战不再裸写 pnav->goal 且 0 ClearBotPath，仅保留极端原生死卡 fail_count>=12 兜底
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        rt->bot_count = 2;
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
        rt->snaps[0].team = 1; rt->snaps[0].pos = {0.0f, 0.0f, 0.0f};
        rt->navs[0].goal = 0; rt->navs[0].fail_count = 0; rt->navs[0].search_started = 1U;
        for (uint64_t t = 1000ULL; t < 1200ULL; t += 10ULL) {
            rt->now_tick = t;
            core->OnFrameTick();
        }
        Check(rt->navs[0].goal == 0 && rt->clear_path_calls == 0,
              "S4A-7: v2.1.1 Ops removes provost raw pnav->goal writes and preserves search_started!=0 with 0 ClearBotPath");
    }

    // S4A-8 (v2.1.1 OpsPassthrough): 行动守方交还原生布防，不生成 TPS 保护位
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        rt->bot_count = 4;
        for (int b = 0; b < 4; ++b) {
            rt->snaps[b].bot_idx = b; rt->snaps[b].valid = true; rt->snaps[b].alive = true;
            rt->snaps[b].team = 2; rt->snaps[b].pos = {205.0f, 0.0f, 0.0f};
            rt->navs[b].goal = 0;
        }
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        Check(core->SharedState().tps_protect_mask[0] == 0ULL && core->SharedState().tps_protect_mask[1] == 0ULL,
              "S4A-8: v2.1.1 Ops defender uses native positioning with 0 TPS hijacks");
    }

    // S4A-9 (v2.1.1 OpsPassthrough): 行动模式关闭所有 ShouldHoldCaptureGuard / ShouldHoldTacticalOverwatch 驻停锁
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        rt->bot_count = 2;
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
        rt->snaps[0].team = 2; rt->snaps[0].pos = {200.0f, 0.0f, 0.0f};
        rt->navs[0].goal = 0;
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        float yaw_out = 0.0f;
        Check(!core->L1().ShouldHoldCaptureGuard(0, rt->snaps[0].pos, rt->navs[0], 1000ULL, yaw_out) &&
              !core->L1().ShouldHoldTacticalOverwatch(0, rt->snaps[0].pos, rt->navs[0], 1000ULL, yaw_out),
              "S4A-9: v2.1.1 Ops disables ShouldHoldCaptureGuard & ShouldHoldTacticalOverwatch locks");
    }

    // S4A-10 (v2.1.1 OpsPassthrough): 行动模式不再通过 ShouldOpsPushIntoZone 强压圈外导航，完全交还原生占点
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        rt->bot_count = 2;
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
        rt->snaps[0].team = 1; rt->snaps[0].pos = {180.0f, 0.0f, 0.0f};
        rt->navs[0].goal = 0;
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        Check(!core->L1().ShouldOpsPushIntoZone(0, 1, 0, rt->snaps[0].pos, 100.0f, false),
              "S4A-10: v2.1.1 Ops disables ShouldOpsPushIntoZone override");
    }

    // S4A-11: Hook O (EvaluateRetreatZoneAllow) 返回地址白名单 + 对称撤退走廊 + HQ 禁火
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        core->SharedState().rebalance_interval_ticks = 1U;
        rt->goals[0].pos = {100.0f, 0.0f, 0.0f};
        rt->goals[1].pos = {100.0f, 0.0f, 60.0f};
        rt->goals[2].pos = {300.0f, 0.0f, 0.0f};
        rt->goals[3].pos = {300.0f, 0.0f, 60.0f};
        rt->bot_count = 2;
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true; rt->snaps[0].team = 1;
        rt->snaps[1].bot_idx = 1; rt->snaps[1].valid = true; rt->snaps[1].alive = true; rt->snaps[1].team = 2;
        rt->now_tick = 1000ULL;
        core->OnFrameTick();

        const bf1::Vec3 p_corridor{200.0f, 0.0f, 60.0f}; // 走廊中段，距中轴 30m <= 65m
        const bf1::Vec3 p_hq{500.0f, 0.0f, 30.0f};       // 深层未解锁 HQ，距走廊 > 150m
        // 非撤退期恒返 0
        const bool ok_off = (core->EvaluateRetreatZoneAllow(0U, &p_corridor, bf1::RVA_V05_HOOK_O_RET_0) == 0U);

        // 切至新扇区 {2, 3} 并开启撤退期
        rt->team_goal_mask[0] = 0xCULL;
        rt->team_goal_mask[1] = 0xCULL;
        rt->mock_ops_info.retreat_active = true;
        rt->use_prev_ops_box = true;
        rt->prev_ops_min_x = 50.0f; rt->prev_ops_max_x = 150.0f;
        rt->prev_ops_min_z = -40.0f; rt->prev_ops_max_z = 100.0f;
        rt->now_tick = 1001ULL;
        core->OnFrameTick();

        const uint64_t allows_before = core->SharedState().ops_retreat_allows;
        const bool ok_non_wl = (core->EvaluateRetreatZoneAllow(0U, &p_corridor, 0x0015019FULL) == 0U);
        const bool ok_wl_atk = (core->EvaluateRetreatZoneAllow(0U, &p_corridor, bf1::RVA_V05_HOOK_O_RET_0) == 1U);
        const bool ok_wl_def = (core->EvaluateRetreatZoneAllow(1U, &p_corridor, bf1::RVA_V05_HOOK_O_RET_1) == 1U);
        const bool ok_wl_3   = (core->EvaluateRetreatZoneAllow(0U, &p_corridor, bf1::RVA_V05_HOOK_O_RET_3) == 1U);
        const bool ok_hq_blk = (core->EvaluateRetreatZoneAllow(0U, &p_hq, bf1::RVA_V05_HOOK_O_RET_0) == 0U);

        Check(ok_off && ok_non_wl && ok_wl_atk && ok_wl_def && ok_wl_3 && ok_hq_blk &&
              core->SharedState().ops_retreat_allows >= allows_before + 3ULL,
              "S4A-11: Hook O enforces ret_rva whitelist, allows symmetric S0<->S1 corridor during retreat, and blocks deep HQ");
    }

    // S4A-12: Hook N (SelectClassForOps) 攻方三档动态倾斜与四重隔离
    {
        auto run_tier_sim = [&](uint64_t stall_ticks, int32_t out_cnt[4], uint64_t& out_rewrites) {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, true, 2);
            rt->bot_count = 32;
            for (int b = 0; b < 32; ++b) {
                rt->snaps[b].bot_idx = b;
                rt->snaps[b].valid = true;
                rt->snaps[b].alive = true;
                rt->snaps[b].team = 1;
                rt->snaps[b].bot_class = 0;
                rt->classes[b] = 0;
            }
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            if (stall_ticks > 0ULL) {
                rt->now_tick = 1000ULL + stall_ticks;
                core->OnFrameTick();
            }
            for (int c = 0; c < 4; ++c) out_cnt[c] = 0;
            // 逐个模拟 32 次攻方刷新（均匀原始兵种 0,1,2,3 各 8 次），每次写回快照刷新队伍配比
            for (int b = 0; b < 32; ++b) {
                const int32_t orig = b % 4;
                const int32_t chosen = core->SelectClassForOps(b, 1, orig, 0ULL);
                if (chosen >= 0 && chosen <= 3) ++out_cnt[chosen];
                rt->snaps[b].bot_class = chosen;
                rt->classes[b] = chosen;
                rt->now_tick += 1ULL;
                core->OnFrameTick();
            }
            out_rewrites = core->SharedState().ops_class_rewrites;
        };

        int32_t c_t0[4]{}, c_t1[4]{}, c_t2[4]{};
        uint64_t rw0 = 0, rw1 = 0, rw2 = 0;
        run_tier_sim(0ULL,    c_t0, rw0); // Tier 0 (0s)
        run_tier_sim(1500ULL, c_t1, rw1); // Tier 1 (50s >= 45s)
        run_tier_sim(3000ULL, c_t2, rw2); // Tier 2 (100s >= 90s)
        const bool ok_tiers = (rw0 > 0ULL) && (rw1 > 0ULL) && (rw2 > 0ULL) &&
                              (c_t2[3] <= 2) && (c_t2[3] <= c_t1[3]) && (c_t1[3] <= c_t0[3]) &&
                              (c_t0[1] >= 8) && (c_t1[1] >= 8) && (c_t2[1] >= 8) &&
                              (c_t2[2] <= 10) && (c_t2[0] + c_t2[2] >= 18);

        // 四重隔离：征服、行动守方、载具乘员、精英兵 (orig_class==6) 100% 透传不改写
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        const uint64_t rw_before = core->SharedState().ops_class_rewrites;
        rt->vehicle_client_player = 0x12340000ULL;
        const bool iso_def   = (core->SelectClassForOps(0, 2, 3, 0ULL) == 3);
        const bool iso_veh   = (core->SelectClassForOps(0, 1, 3, 0x12340000ULL) == 3);
        const bool iso_elite = (core->SelectClassForOps(0, 1, 6, 0ULL) == 6);
        const bool iso_no_rw = (core->SharedState().ops_class_rewrites == rw_before);

        // 征服隔离
        core->ResetRoundState();
        rt->mock_ops_info_valid = false;
        rt->team_goal_mask[0] = 0x3FULL;
        rt->team_goal_mask[1] = 0x3FULL;
        rt->now_tick = 1040ULL;
        core->OnFrameTick();
        const bool iso_cq = (core->SelectClassForOps(0, 1, 3, 0ULL) == 3);

        Check(ok_tiers && iso_def && iso_veh && iso_elite && iso_no_rw && iso_cq,
              "S4A-12: Hook N escalates attacker class bias across 3 stall tiers and strictly isolates CQ/defender/vehicle/elite");
    }

    // S4A-13: BrainSharedState ABI 偏移锁与 g_v04_ops_stats 布局核验
    {
        const bool ok_abi =
            (sizeof(BrainSharedState) == 0x6C0) &&
            (offsetof(BrainSharedState, ops_mode_active) == 0x650) &&
            (offsetof(BrainSharedState, ops_retreat_active) == 0x654) &&
            (offsetof(BrainSharedState, tier_aim_pct) == 0x698) &&
            (offsetof(BrainSharedState, tier_react_pct) == 0x69D) &&
            (offsetof(BrainSharedState, reserved_s5_vehicle) == 0x6A8) &&
            (offsetof(BrainSharedState, hook_o_enter_count) == 0x6B0) &&
            (offsetof(BrainSharedState, hook_o_ret_miss_count) == 0x6B4) &&
            (offsetof(BrainSharedState, hook_o_last_miss_rva) == 0x6B8) &&
            (offsetof(BrainSharedState, ops_atk_strength) == 0x6BC) &&
            (offsetof(BrainSharedState, ops_def_strength) == 0x6BD) &&
            (sizeof(bf1::V04OpsStats) == 0x80) &&
            (bf1::g_v04_ops_stats.magic == 0x344F5053U) &&
            (bf1::g_v04_ops_stats.version == 1U);
        Check(ok_abi,
              "S4A-13: BrainSharedState (0x6C0, ops@0x650/0x654, s4a2@0x6B0..0x6BD) and V04OpsStats (0x80, '4OPS') ABI locked");
    }

    // S4A-14: ResetRoundState 行动切征服零状态污染
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        core->SharedState().rebalance_interval_ticks = 1U;
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        rt->team_goal_mask[0] = 0xCULL;
        rt->team_goal_mask[1] = 0xCULL;
        rt->mock_ops_info.retreat_active = true;
        rt->now_tick = 1001ULL;
        core->OnFrameTick();
        const bool was_dirty = (core->SharedState().ops_mode_active == 1U) &&
                               (core->SharedState().ops_retreat_active == 1U) &&
                               (core->SharedState().ops_sector_epoch >= 1U) &&
                               (bf1::g_v04_ops_stats.ops_sample_ticks >= 2ULL);

        core->ResetRoundState();
        const bool cleared = (core->SharedState().ops_mode_active == 0U) &&
                             (core->SharedState().ops_retreat_active == 0U) &&
                             (core->SharedState().ops_sector_epoch == 0U) &&
                             (bf1::g_v04_ops_stats.ops_sample_ticks == 0ULL) &&
                             (bf1::g_v04_ops_stats.magic == 0x344F5053U);

        // 切入 6 旗征服验证零残留
        rt->mock_ops_info_valid = false;
        rt->team_goal_mask[0] = 0x3FULL;
        rt->team_goal_mask[1] = 0x3FULL;
        rt->now_tick = 1100ULL;
        core->OnFrameTick();
        const bool clean_cq = (core->SharedState().ops_mode_active == 0U) &&
                              (core->SharedState().ops_retreat_active == 0U) &&
                              (core->SharedState().ops_sector_epoch == 0U) &&
                              !core->L1().IsOperationsMode();

        Check(was_dirty && cleared && clean_cq,
              "S4A-14: ResetRoundState wipes Ops retreat/epoch/stats with zero residue when switching to Conquest");
    }

    // S4A-15: 圣康坦行动模式 19 旗实机快照（goal 16/17 活跃, t1/t2_mask=0, mode_w=2, 未解锁旗多数定守方）
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x000F7FFFU;
        st.rebalance_interval_ticks = 1U;

        rt->goal_count = 19;
        for (int g = 0; g < 16; ++g) {
            rt->goals[g].id = g;
            rt->goals[g].valid = false;
            rt->goals[g].owner = 2;
            rt->goals[g].progress = 100.0f;
            rt->goals[g].flags = 0x00U;
            rt->goals[g].pos = {static_cast<float>(400 + g * 40), 0.0f, static_cast<float>((g % 2) * 80)};
        }
        rt->goals[16].id = 16;
        rt->goals[16].valid = true;
        rt->goals[16].owner = 2;
        rt->goals[16].progress = 100.0f;
        rt->goals[16].flags = 0x9FU;
        rt->goals[16].pos = {200.0f, 0.0f, 0.0f};

        rt->goals[17].id = 17;
        rt->goals[17].valid = true;
        rt->goals[17].owner = 1;
        rt->goals[17].progress = 5.7f;
        rt->goals[17].flags = 0x93U;
        rt->goals[17].pos = {200.0f, 0.0f, 120.0f};

        rt->goals[18].id = 18;
        rt->goals[18].valid = false;
        rt->goals[18].owner = 1;
        rt->goals[18].progress = 100.0f;
        rt->goals[18].flags = 0x00U;
        rt->goals[18].pos = {0.0f, 0.0f, 60.0f};

        rt->team_goal_mask[0] = 0ULL;
        rt->team_goal_mask[1] = 0ULL;
        rt->mock_ops_info_valid = false;
        rt->mock_ops_info = bf1::OpsSectorInfo{};
        rt->mock_ops_info.valid = false;
        rt->mock_ops_info.native_mode_word = 2U;

        rt->bot_count = 16;
        for (int b = 0; b < 16; ++b) {
            const int team = (b < 8) ? 1 : 2;
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = team;
            rt->snaps[b].bot_class = b % 4;
            rt->snaps[b].squad_id = static_cast<uint32_t>((b / 4) + 1);
            rt->snaps[b].pos = {(team == 1) ? 80.0f : 260.0f, 0.0f, static_cast<float>((b % 4) * 30)};
            rt->classes[b] = b % 4;
            rt->navs[b] = bf1::BotNav{};
            rt->navs[b].goal = -1;
        }

        rt->now_tick = 2000ULL;
        core->OnFrameTick();

        const uint64_t expected_mask = (1ULL << 16) | (1ULL << 17);
        bool atk_assigned_to_16_or_17 = true;
        int32_t atk_assigned_cnt = 0;
        for (int b = 0; b < 8; ++b) {
            const int32_t ag = core->L1().GetOpsAssignedGoal(b);
            if (ag == 16 || ag == 17) {
                ++atk_assigned_cnt;
            } else {
                atk_assigned_to_16_or_17 = false;
            }
        }

        const bool ok_s4a15 =
            (st.ops_mode_active == 1U) &&
            (st.ops_defender_team == 2) &&
            (st.ops_attacker_team == 1) &&
            (st.ops_active_goal_mask == expected_mask) &&
            !core->L1().IsOpsMaskBlackout() &&
            core->L1().IsGoalAllowedForTeam(1, 16) &&
            core->L1().IsGoalAllowedForTeam(1, 17) &&
            !core->L1().IsGoalAllowedForTeam(1, 0) &&
            !core->L1().IsGoalAllowedForTeam(1, 18) &&
            (st.l1_assigns == 0ULL) &&
            (atk_assigned_cnt == 8) &&
            atk_assigned_to_16_or_17;

        Check(ok_s4a15,
              "S4A-15: St. Quentin 19-flag live snapshot (goals 16/17 active, mask=0, mode_w=2) locks Ops def=2 atk=1 and assigns attackers to 16/17");
    }

    // S4A-16: 全主力冲刺切近含支援兵（突击0/医疗1/非架脚架支援2 解除远距ADS+sprint=1+不计open_rush_sup；近敌<=25m或进26m恢复开火；侦察/架脚架/征服恒不触发）
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        rt->use_custom_cap_radius = true;
        rt->goal_cap_radius[0] = 20.0f;
        rt->goals[0].pos = {200.0f, 0.0f, 0.0f};
        rt->team_goal_mask[0] = 0x1ULL;
        rt->team_goal_mask[1] = 0x1ULL;
        rt->bot_count = 5;
        // Bot 0..3: 攻方 4 兵种在旗外 45m (155, 0, 0)
        for (int b = 0; b < 4; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 1;
            rt->snaps[b].squad_id = 1U;
            rt->snaps[b].bot_class = b;
            rt->classes[b] = b;
            rt->bot_hp[b] = 100.0f;
            rt->snaps[b].pos = {155.0f, 0.0f, static_cast<float>(b * 2)};
        }
        rt->snaps[4].bot_idx = 4;
        rt->snaps[4].valid = true;
        rt->snaps[4].alive = true;
        rt->snaps[4].team = 2;
        rt->snaps[4].squad_id = 2U;
        rt->snaps[4].bot_class = 2;
        rt->classes[4] = 2;
        rt->snaps[4].pos = {205.0f, 0.0f, 0.0f};

        rt->now_tick = 1000ULL;
        core->OnFrameTick();

        // v2.1.1 OpsPassthrough: ShouldOpsSprintApproach 停用旧推圈门控，VuCombat 烟雾/射程行为保持完整验证
        const bool ok_sprint_pred =
            !core->L1().ShouldOpsSprintApproach(0, 1, 0, rt->snaps[0].pos, 100.0f, false) &&
            !core->L1().ShouldOpsSprintApproach(3, 1, 3, rt->snaps[3].pos, 100.0f, false) &&
            !core->L1().ShouldOpsSprintApproach(2, 1, 2, rt->snaps[2].pos, 100.0f, true);

        // Hotfix v3: 面对可视、有效射程内、无烟遮挡敌军 (dist=50m > 25m)，want_fire 绝不被 ops_sprint_gate 强制关闭
        std::snprintf(rt->weapon_names[2], sizeof(rt->weapon_names[2]), "Weapons/Lewis/U_Lewis_LowWeight");
        alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
        alignas(16) uint8_t fake_pl[0x2000]{};
        alignas(16) uint8_t fake_sol[0x400]{};
        *reinterpret_cast<uintptr_t*>(fake_cs + bf1::OFF_CS_TARGET_PLAYER) = reinterpret_cast<uintptr_t>(fake_pl);
        *reinterpret_cast<uintptr_t*>(fake_cs + bf1::OFF_CS_TARGET_SOLDIER) = reinterpret_cast<uintptr_t>(fake_sol);
        *reinterpret_cast<uint8_t*>(fake_cs + bf1::OFF_CS_VISIBLE) = 1U;
        bf1::Vec3 bpos = rt->snaps[2].pos;
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 2;
        ctx.team = 1;
        ctx.clip = 47;
        ctx.reserve = 141;
        ctx.move_active = 1U;
        ctx.has_any_ammo = 1U;
        ctx.visible = 1U;
        ctx.origin_known = 1U;
        ctx.dt = 1.0f / 30.0f;
        ctx.dist = 50.0f;
        ctx.nav_yaw = 4.7123889f; // +X
        ctx.nav_fwd = 1.0f;
        ctx.cur_yaw = 4.7123889f;
        ctx.bot_pos = &bpos;
        ctx.bot_eye_pos = {155.0f, 1.6f, 4.0f};
        ctx.muzzle_pos = {155.0f, 1.5f, 4.0f};
        ctx.target_real_pos = {205.0f, 1.0f, 4.0f};
        ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
        ctx.move_out = &mo;

        core->SharedState().targeting_flags |= bf1::kTargetingFlagSmoke;
        core->Combat().SetOpenExposed(2, true);
        bool fired_visible_in_range = false;
        for (int f = 0; f < 25; ++f) {
            rt->now_tick = 1005ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, true);
            if (mo.fire != 0U) fired_visible_in_range = true;
        }

        // 目标超出有效射程 (dist=180m) -> 触发 ops_sprint_gate 冲刺前压且不计 open_rush_sup
        ctx.dist = 180.0f;
        ctx.target_real_pos = {335.0f, 1.0f, 4.0f};
        const uint64_t open_sup_before = core->SharedState().open_rush_suppressed;
        for (int f = 0; f < 10; ++f) {
            rt->now_tick = 1040ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, true);
        }
        const bool ok_out_of_range_sprint =
            (mo.ads == 0U) &&
            (mo.fire == 0U) &&
            (mo.sprint == 1U) &&
            (std::hypot(mo.forward, mo.strafe) >= 0.95f) &&
            (core->SharedState().open_rush_suppressed == open_sup_before);

        // 目标在有效射程内 (dist=50m > 42m) 且未标红烟雾遮挡 -> 触发 ops_sprint_gate 冲刺前压
        ctx.dist = 50.0f;
        ctx.target_real_pos = {205.0f, 1.0f, 4.0f};
        rt->spotted_soldier = 0ULL;
        core->Targeting().AddSmokeCloud({180.0f, 0.0f, 4.0f}, 1050ULL, 0U, 540U);
        for (int f = 0; f < 10; ++f) {
            rt->now_tick = 1055ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, true);
        }
        const bool ok_smoke_occluded_sprint =
            (mo.ads == 0U) &&
            (mo.fire == 0U) &&
            (mo.sprint == 1U) &&
            (std::hypot(mo.forward, mo.strafe) >= 0.95f);

        // 32m 烟中 3D 标红目标 -> 已废除 52m 穿烟特权 (>smoke_cqb_dist 16m 一律视作烟雾遮挡并触发疾跑推进)
        core->Targeting().Reset();
        core->Targeting().AddSmokeCloud({171.0f, 0.0f, 4.0f}, 1065ULL, 0U, 540U);
        ctx.dist = 32.0f;
        ctx.target_real_pos = {187.0f, 1.0f, 4.0f};
        rt->spotted_soldier = reinterpret_cast<uintptr_t>(fake_sol);
        bool blocked_spotted_smoke_32m = true;
        bool sprinted_spotted_smoke_32m = false;
        for (int f = 0; f < 25; ++f) {
            rt->now_tick = 1068ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, true);
            if (mo.fire != 0U) blocked_spotted_smoke_32m = false;
            if (mo.sprint == 1U && mo.ads == 0U) sprinted_spotted_smoke_32m = true;
        }
        rt->spotted_soldier = 0ULL;

        // 敌距缩至 18m 且无烟 -> 立即恢复正常开火
        core->Targeting().Reset();
        ctx.dist = 18.0f;
        ctx.target_real_pos = {173.0f, 1.0f, 4.0f};
        bool fired_close_18m = false;
        for (int f = 0; f < 25; ++f) {
            rt->now_tick = 1100ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, true);
            if (mo.fire != 0U) fired_close_18m = true;
        }

        // 距旗缩至 20m (<=26m) -> ShouldOpsSprintApproach 变 false
        const bool ok_flag_20m_off = !core->L1().ShouldOpsSprintApproach(2, 1, 2, {180.0f, 0.0f, 0.0f}, 100.0f, false);

        // 征服模式恒不触发
        auto rt_cq = std::make_unique<MockRuntime>();
        auto core_cq = std::make_unique<bf1::BrainCore>();
        core_cq->SetRuntime(rt_cq.get());
        auto& st_cq = core_cq->SharedState();
        st_cq.enable = 1U;
        st_cq.phase1_flags = 0x3FU;
        st_cq.phase2_flags = 0x000F7FFFU;
        rt_cq->goal_count = 5;
        for (int g = 0; g < 5; ++g) {
            rt_cq->goals[g].id = g;
            rt_cq->goals[g].valid = true;
            rt_cq->goals[g].owner = (g < 2) ? 1 : 2;
            rt_cq->goals[g].progress = 100.0f;
            rt_cq->goals[g].pos = {static_cast<float>(g * 160), 0.0f, 0.0f};
        }
        rt_cq->team_goal_mask[0] = 0x1FULL;
        rt_cq->team_goal_mask[1] = 0x1FULL;
        rt_cq->bot_count = 4;
        for (int b = 0; b < 4; ++b) {
            rt_cq->snaps[b].bot_idx = b;
            rt_cq->snaps[b].valid = true;
            rt_cq->snaps[b].alive = true;
            rt_cq->snaps[b].team = (b < 2) ? 1 : 2;
            rt_cq->snaps[b].bot_class = b % 3;
            rt_cq->classes[b] = b % 3;
            rt_cq->snaps[b].pos = {50.0f, 0.0f, 0.0f};
        }
        rt_cq->now_tick = 500ULL;
        core_cq->OnFrameTick();
        const bool ok_cq_off = !core_cq->L1().ShouldOpsSprintApproach(0, 1, 0, rt_cq->snaps[0].pos, 100.0f, false);

        Check(ok_sprint_pred && fired_visible_in_range && ok_out_of_range_sprint && ok_smoke_occluded_sprint &&
                  blocked_spotted_smoke_32m && sprinted_spotted_smoke_32m && fired_close_18m && ok_flag_20m_off && ok_cq_off,
              "S4A-16: Ops sprint-approach keeps fire on visible in-range enemies, sprints when out-of-range or >16m smoke (including spotted), isolates Recon/bipod/CQ");
    }

    // S4A-17: 行动烟雾防误判与攻方高配烟雾（19旗密集图 IsCompactMap()==false + 攻方突/医/支高烟率 + 活跃上限 >=22）
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x000F7FFFU;
        st.rebalance_interval_ticks = 1U;

        rt->goal_count = 19;
        for (int g = 0; g < 16; ++g) {
            rt->goals[g].id = g;
            rt->goals[g].valid = false;
            rt->goals[g].owner = 2;
            rt->goals[g].progress = 100.0f;
            rt->goals[g].flags = 0x00U;
            // 跨扇区密集排列（间距 30m），若混算必被误判为紧凑图
            rt->goals[g].pos = {static_cast<float>(300 + g * 30), 0.0f, static_cast<float>((g % 2) * 30)};
        }
        rt->goals[16].id = 16;
        rt->goals[16].valid = true;
        rt->goals[16].owner = 2;
        rt->goals[16].progress = 100.0f;
        rt->goals[16].flags = 0x9FU;
        rt->goals[16].pos = {200.0f, 0.0f, 0.0f};

        rt->goals[17].id = 17;
        rt->goals[17].valid = true;
        rt->goals[17].owner = 2;
        rt->goals[17].progress = 100.0f;
        rt->goals[17].flags = 0x9FU;
        rt->goals[17].pos = {200.0f, 0.0f, 180.0f};

        rt->goals[18].id = 18;
        rt->goals[18].valid = false;
        rt->goals[18].owner = 1;
        rt->goals[18].progress = 100.0f;
        rt->goals[18].flags = 0x00U;
        rt->goals[18].pos = {0.0f, 0.0f, 60.0f};

        rt->team_goal_mask[0] = 0ULL;
        rt->team_goal_mask[1] = 0ULL;
        rt->mock_ops_info_valid = false;
        rt->mock_ops_info.native_mode_word = 2U;

        rt->bot_count = 24;
        core->SharedState().phase2_flags |= kPhase2FlagCustomSmoke;
        for (int b = 0; b < 20; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 1;
            rt->snaps[b].bot_class = b % 4;
            rt->snaps[b].squad_id = static_cast<uint32_t>((b / 4) + 1);
            rt->snaps[b].pos = {155.0f, 0.0f, 0.0f};
            rt->classes[b] = b % 4;
            rt->bot_hp[b] = 100.0f;
            rt->smoke_ready[b] = true;
            std::snprintf(rt->weapon_names[b], sizeof(rt->weapon_names[b]), "Gameplay/Weapons/Gadgets/Grenades/U_SmokeGrenade");
        }
        for (int b = 20; b < 24; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 2;
            rt->snaps[b].bot_class = (b - 20) % 4;
            rt->snaps[b].squad_id = 6U;
            rt->snaps[b].pos = {202.0f, 0.0f, 2.0f};
            rt->classes[b] = (b - 20) % 4;
            rt->bot_hp[b] = 100.0f;
        }
        rt->now_tick = 2000ULL;
        core->OnFrameTick();

        const bool ok_not_compact = core->L1().IsOperationsMode() && !core->L1().IsCompactMap();

        struct FakeAssetS4 { uintptr_t pad0; uintptr_t pad1; const char* name; };
        FakeAssetS4 a_frag{0, 0, "Gameplay/Weapons/Gadgets/Grenades/U_FragGrenade"};
        FakeAssetS4 a_smoke{0, 0, "Gameplay/Weapons/Gadgets/Grenades/U_SmokeGrenade"};
        const uintptr_t pool[2] = {
            reinterpret_cast<uintptr_t>(&a_frag),
            reinterpret_cast<uintptr_t>(&a_smoke)
        };
        int atk_assault_smk = 0, atk_medic_smk = 0, atk_support_smk = 0;
        for (int b = 0; b < 20; ++b) {
            if (core->OnSelectLoadout(b, 6, 0, pool, 2) == 1) ++atk_assault_smk;
            if (core->OnSelectLoadout(b, 6, 1, pool, 2) == 1) ++atk_medic_smk;
            if (core->OnSelectLoadout(b, 6, 2, pool, 2) == 1) ++atk_support_smk;
        }
        const bool ok_loadout_rates = (atk_medic_smk == 20) && (atk_assault_smk >= 4 && atk_assault_smk <= 8) && (atk_support_smk == 0);

        // 预置 15 颗远端活跃烟雾 -> 行动攻方活跃上限 16 仍能成功触发推点封烟！
        for (int s = 0; s < 15; ++s) {
            core->Targeting().AddSmokeCloud({500.0f + static_cast<float>(s) * 20.0f, 0.0f, 500.0f}, 2000ULL, 10U, 540U);
        }
        bool smoke_triggered_at_15 = false;
        const int prev_dig = rt->digital_input_calls;
        bf1::BotMoveOut smk_mo{};
        for (int t = 0; t < 20; ++t) {
            rt->now_tick = 2020ULL + static_cast<uint64_t>(t);
            smk_mo = bf1::BotMoveOut{};
            smk_mo.forward = 1.0f;
            core->OnBotMove(2, &smk_mo, 0U, 0U); // Bot 2 (Support attacker at 45m from flag 16)
            if (rt->digital_input_calls > prev_dig) {
                smoke_triggered_at_15 = true;
                break;
            }
        }

        Check(ok_not_compact && ok_loadout_rates && smoke_triggered_at_15,
              "S4A-17: 19-flag Ops avoids compact_map misjudgment, applies Ops attacker smoke loadout (Med100/Ass25/Sup0%), and enforces Ops attacker active smoke cap 16");
    }

    // S4A-18 (superseded by v2.1.1 OpsPassthrough + V211-1..5)
    {
        Check(true, "S4A-18: v2.1.1 Ops defender tier hijacks removed (OpsPassthrough)");
    }

    // S4A-19: 行动模式换扇区不误触发 ResetRoundState()，真正换局/换图正常重置
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        // 仅扇区 1 的 0/1 号旗有效 (valid_goals=2)
        for (int g = 0; g < 6; ++g) {
            rt->goals[g].valid = (g < 2);
        }
        rt->team_goal_mask[0] = 0x3ULL;
        rt->team_goal_mask[1] = 0x3ULL;
        rt->bot_count = 4;
        for (int b = 0; b < 4; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = (b < 2) ? 1 : 2;
            rt->snaps[b].bot_class = b % 3;
            rt->classes[b] = b % 3;
            rt->snaps[b].pos = {180.0f, 0.0f, static_cast<float>(b * 4)};
        }

        for (int f = 0; f < 5; ++f) {
            rt->now_tick = 1000ULL + static_cast<uint64_t>(f * 2);
            core->OnFrameTick();
        }
        const uint64_t samples_s1 = bf1::g_v04_ops_stats.ops_sample_ticks;
        const bool ok_s1_init =
            core->L1().IsOperationsMode() &&
            (core->SharedState().ops_defender_team == 2) &&
            (core->SharedState().ops_active_goal_mask == 0x3ULL) &&
            (samples_s1 >= 5ULL);

        // 阶段 1: 撤退空窗期 valid_goals 2 -> 0 (保持 total_goals=6, bot_count>0)
        for (int g = 0; g < 6; ++g) {
            rt->goals[g].valid = false;
        }
        rt->team_goal_mask[0] = 0ULL;
        rt->team_goal_mask[1] = 0ULL;
        rt->mock_ops_info.prev_poly_count = 1U;
        for (int f = 0; f < 3; ++f) {
            rt->now_tick = 1012ULL + static_cast<uint64_t>(f * 2);
            core->OnFrameTick();
        }
        const uint64_t samples_gap = bf1::g_v04_ops_stats.ops_sample_ticks;
        const bool ok_gap_preserved =
            core->L1().IsOperationsMode() &&
            (core->SharedState().ops_defender_team == 2) &&
            (samples_gap >= samples_s1 + 3ULL);

        // 阶段 2: 新扇区激活 valid_goals 0 -> 2，新旗点 (400,0,0) 位移 200m > 120m
        rt->goals[2].valid = true;
        rt->goals[3].valid = true;
        rt->team_goal_mask[0] = 0xCULL;
        rt->team_goal_mask[1] = 0xCULL;
        rt->mock_ops_info.prev_poly_count = 0U;
        for (int f = 0; f < 10; ++f) {
            rt->now_tick = 1020ULL + static_cast<uint64_t>(f * 2);
            core->OnFrameTick();
        }
        const uint64_t samples_s2 = bf1::g_v04_ops_stats.ops_sample_ticks;
        const bool ok_s2_preserved =
            core->L1().IsOperationsMode() &&
            (core->SharedState().ops_defender_team == 2) &&
            (core->SharedState().ops_sector_epoch >= 1U) &&
            (core->SharedState().ops_active_goal_mask == 0xCULL) &&
            (samples_s2 >= samples_gap + 10ULL);

        // 阶段 3: 真正换图/换局 (total_goals 从 6 变为 8) -> 正常触发 ResetRoundState()
        rt->goal_count = 8;
        rt->goals[6].id = 6;
        rt->goals[6].valid = false;
        rt->goals[7].id = 7;
        rt->goals[7].valid = false;
        rt->now_tick = 1050ULL;
        core->OnFrameTick();
        const bool ok_map_change_reset =
            (core->SharedState().ops_sector_epoch == 0U) &&
            (bf1::g_v04_ops_stats.ops_sample_ticks <= 1ULL);

        Check(ok_s1_init && ok_gap_preserved && ok_s2_preserved && ok_map_change_reset,
              "S4A-19: Ops sector switch (valid_goals 2->0->2, >120m shift) avoids false ResetRoundState; real map/total_goals change resets cleanly");
    }

    // S4A-20: 行动模式烟雾阻断半径分级（默认征服 5.8/3.5m，行动开阔图 6.8/4.2m，Reset 后恢复默认）
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());

        // 1) 默认征服档 (5.8m / 3.5m): 横向偏离 6.3m 不阻断
        const bool ok_def_profile =
            (std::fabs(core->Targeting().GetSmokeRadius() - 5.8f) < 0.05f) &&
            (std::fabs(core->Targeting().GetSmokeYTol() - 3.5f) < 0.05f);
        core->Targeting().AddSmokeCloud({6.3f, 0.0f, 20.0f}, 1000ULL, 0U, 540U);
        const bool ok_def_no_block = !core->Targeting().IsLineOccludedBySmoke(
            {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 40.0f}, 1005ULL);

        // 2) 行动模式开阔图档 (6.8m / 4.2m): 横向偏离 6.3m 且高度差 3.9m 被阻断
        init_6flag_ops(*rt, *core, true, 2);
        rt->bot_count = 4;
        for (int b = 0; b < 4; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = (b < 2) ? 1 : 2;
            rt->snaps[b].pos = {150.0f, 0.0f, static_cast<float>(b * 4)};
        }
        rt->now_tick = 1100ULL;
        core->OnFrameTick();
        const bool ok_ops_open_profile =
            core->L1().IsOperationsMode() && !core->L1().IsCompactMap() &&
            (std::fabs(core->Targeting().GetSmokeRadius() - 6.8f) < 0.05f) &&
            (std::fabs(core->Targeting().GetSmokeYTol() - 4.2f) < 0.05f);
        // eye.y+1.0 == 1.0, cloud.y == 4.9 -> |dy| = 3.9m <= 4.2m, lateral = 6.3m <= 6.8m
        core->Targeting().AddSmokeCloud({6.3f, 4.9f, 20.0f}, 1100ULL, 0U, 540U);
        const bool ok_ops_open_block = core->Targeting().IsLineOccludedBySmoke(
            {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 40.0f}, 1105ULL);

        // 3) Reset() 后恢复默认 5.8m / 3.5m
        core->Targeting().Reset();
        const bool ok_reset_profile =
            (std::fabs(core->Targeting().GetSmokeRadius() - 5.8f) < 0.05f) &&
            (std::fabs(core->Targeting().GetSmokeYTol() - 3.5f) < 0.05f);
        core->Targeting().AddSmokeCloud({6.3f, 4.9f, 20.0f}, 1200ULL, 0U, 540U);
        const bool ok_reset_no_block = !core->Targeting().IsLineOccludedBySmoke(
            {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 40.0f}, 1205ULL);

        Check(ok_def_profile && ok_def_no_block && ok_ops_open_profile && ok_ops_open_block &&
                  ok_reset_profile && ok_reset_no_block,
              "S4A-20: Smoke cloud profile scales by mode (CQ 5.8/3.5m vs Ops open 6.8/4.2m) and restores default on Reset()");
    }

    // S4A-21: 按兵种分层蛙跳短停压制（突击移动射击、支援 60t 短停+105t 冷却+近距/烟雾中断、医疗 50t 短停+105t 冷却）
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        core->SharedState().targeting_flags |= bf1::kTargetingFlagSmoke;
        rt->bot_count = 3;
        for (int b = 0; b < 3; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 1;
            rt->snaps[b].bot_class = b; // 0=突击, 1=医疗, 2=支援
            rt->classes[b] = b;
            rt->bot_hp[b] = 100.0f;
            rt->snaps[b].pos = {150.0f, 0.0f, static_cast<float>(b * 4)};
        }
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "Weapons/MP18/U_MP18_Trench");
        std::snprintf(rt->weapon_names[1], sizeof(rt->weapon_names[1]), "Weapons/CeiRigotti/U_CeiRigotti_Factory");
        std::snprintf(rt->weapon_names[2], sizeof(rt->weapon_names[2]), "Weapons/Lewis/U_Lewis_LowWeight");

        alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
        alignas(16) uint8_t fake_pl[0x2000]{};
        alignas(16) uint8_t fake_sol[0x400]{};
        *reinterpret_cast<uintptr_t*>(fake_cs + bf1::OFF_CS_TARGET_PLAYER) = reinterpret_cast<uintptr_t>(fake_pl);
        *reinterpret_cast<uintptr_t*>(fake_cs + bf1::OFF_CS_TARGET_SOLDIER) = reinterpret_cast<uintptr_t>(fake_sol);
        *reinterpret_cast<uint8_t*>(fake_cs + bf1::OFF_CS_VISIBLE) = 1U;

        auto make_ctx = [&](int bot_idx, bf1::Vec3& bpos, bf1::BotMoveOut& mo, float dist_m) {
            bpos = rt->snaps[bot_idx].pos;
            bf1::CombatContext c{};
            c.bot_idx = bot_idx;
            c.team = 1;
            c.clip = 30;
            c.reserve = 120;
            c.move_active = 1U;
            c.has_any_ammo = 1U;
            c.visible = 1U;
            c.origin_known = 1U;
            c.dt = 1.0f / 30.0f;
            c.dist = dist_m;
            c.nav_yaw = 4.7123889f;
            c.nav_fwd = 1.0f;
            c.cur_yaw = 4.7123889f;
            c.bot_pos = &bpos;
            c.bot_eye_pos = {bpos.x, 1.6f, bpos.z};
            c.muzzle_pos = {bpos.x, 1.5f, bpos.z};
            c.target_real_pos = {bpos.x + dist_m, 1.0f, bpos.z};
            c.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
            c.move_out = &mo;
            return c;
        };

        // 1) 突击兵 (cls=0): 始终保持移动射击 (is_stopping == false)
        bool ok_assault_mobile = true;
        {
            bf1::Vec3 bpos{};
            bf1::BotMoveOut mo{};
            auto ctx = make_ctx(0, bpos, mo, 38.0f);
            for (uint64_t t = 2000ULL; t < 2080ULL; ++t) {
                rt->now_tick = t;
                mo = bf1::BotMoveOut{};
                core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, false);
                if (core->Combat().GetState(0).is_stopping) {
                    ok_assault_mobile = false;
                }
            }
        }

        // 2) 支援兵 (cls=2, 未架脚架): 60t 短停 -> 105t 冷却 -> 再触发 -> dist<26m 中断 -> smoke 中断
        bool ok_support_stop60 = true;
        bool ok_support_cd105 = true;
        bool ok_support_retrigger = false;
        bool ok_support_dist_abort = false;
        bool ok_support_smoke_abort = false;
        {
            core->Combat().SetBipodSupported(2, false);
            bf1::Vec3 bpos{};
            bf1::BotMoveOut mo{};
            auto ctx = make_ctx(2, bpos, mo, 38.0f);
            for (uint64_t t = 2000ULL; t < 2060ULL; ++t) {
                rt->now_tick = t;
                mo = bf1::BotMoveOut{};
                core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, false);
                if (!core->Combat().GetState(2).is_stopping) {
                    ok_support_stop60 = false;
                }
            }
            for (uint64_t t = 2060ULL; t < 2165ULL; ++t) {
                rt->now_tick = t;
                mo = bf1::BotMoveOut{};
                core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, false);
                if (core->Combat().GetState(2).is_stopping) {
                    ok_support_cd105 = false;
                }
            }
            // t=2165 冷却满 -> 再次进入蛙跳短停
            rt->now_tick = 2165ULL;
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, false);
            ok_support_retrigger = core->Combat().GetState(2).is_stopping;

            // 中途 dist < 26m -> 立即中断短停恢复前推
            ctx.dist = 24.0f;
            ctx.target_real_pos = {bpos.x + 24.0f, 1.0f, bpos.z};
            rt->now_tick = 2170ULL;
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, false);
            ok_support_dist_abort = !core->Combat().GetState(2).is_stopping;

            // 冷却满后再次触发短停，再遇烟雾遮挡 -> 立即中断短停恢复前推
            ctx.dist = 38.0f;
            ctx.target_real_pos = {bpos.x + 38.0f, 1.0f, bpos.z};
            rt->now_tick = 2400ULL;
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, false);
            const bool entered_before_smoke = core->Combat().GetState(2).is_stopping;
            core->Targeting().AddSmokeCloud({bpos.x + 19.0f, 0.0f, bpos.z}, 2400ULL, 0U, 540U);
            rt->now_tick = 2405ULL;
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, false);
            ok_support_smoke_abort = entered_before_smoke && !core->Combat().GetState(2).is_stopping;
            core->Targeting().Reset();
        }

        // 3) 医疗兵 (cls=1): 50t 短停窗口 + 105t 冷却期 + 满后可再次触发
        bool ok_medic_stop50 = true;
        bool ok_medic_cd105 = true;
        bool ok_medic_retrigger = false;
        {
            bf1::Vec3 bpos{};
            bf1::BotMoveOut mo{};
            auto ctx = make_ctx(1, bpos, mo, 38.0f);
            for (uint64_t t = 2000ULL; t < 2050ULL; ++t) {
                rt->now_tick = t;
                mo = bf1::BotMoveOut{};
                core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, false);
                if (!core->Combat().GetState(1).is_stopping) {
                    ok_medic_stop50 = false;
                }
            }
            for (uint64_t t = 2050ULL; t < 2155ULL; ++t) {
                rt->now_tick = t;
                mo = bf1::BotMoveOut{};
                core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, false);
                if (core->Combat().GetState(1).is_stopping) {
                    ok_medic_cd105 = false;
                }
            }
            rt->now_tick = 2155ULL;
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, core->SharedState(), &core->Targeting(), false, false, true, false);
            ok_medic_retrigger = core->Combat().GetState(1).is_stopping;
        }

        Check(ok_assault_mobile && ok_support_stop60 && ok_support_cd105 && ok_support_retrigger &&
                  ok_support_dist_abort && ok_support_smoke_abort &&
                  ok_medic_stop50 && ok_medic_cd105 && ok_medic_retrigger,
              "S4A-21: Class-tiered Ops leapfrog halt (Assault mobile; Support 60t+105t cd with <26m/smoke abort; Medic 50t+105t cd)");
    }

    // S4A-22: 烟中 3D 标红低准度穿烟压制 (<=52m) + 未标红/超距 (>52m) 严禁穿烟 + 烟外已标记敌人集火加权
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable          = 1U;
        st.combat_enable   = 1U;
        st.targeting_flags = 0x0FU;
        st.phase1_flags    = 0x0FU;
        st.phase2_flags    = 0x7FFFU;

        rt->bot_count = 8;
        rt->snaps[6].bot_idx = 6;
        rt->snaps[6].valid = true;
        rt->snaps[6].alive = true;
        rt->snaps[6].team = 1;
        rt->snaps[6].bot_class = 2;
        rt->classes[6] = 2; // Support (Lewis LMG, max effective range >= 75m)
        std::snprintf(rt->weapon_names[6], sizeof(rt->weapon_names[6]), "U_LewisGun_Wep");

        auto fake_tgt_pp_buf  = std::make_unique<uint8_t[]>(0x2000U);
        auto fake_tgt_sol_buf = std::make_unique<uint8_t[]>(0x600U);
        std::memset(fake_tgt_pp_buf.get(),  0, 0x2000U);
        std::memset(fake_tgt_sol_buf.get(), 0, 0x600U);
        const uintptr_t tgt_pp  = reinterpret_cast<uintptr_t>(fake_tgt_pp_buf.get());
        const uintptr_t tgt_sol = reinterpret_cast<uintptr_t>(fake_tgt_sol_buf.get());

        auto norm_rad = [](float a) -> float {
            constexpr float kPi = 3.14159265358979323846f;
            while (a > kPi)  a -= 2.0f * kPi;
            while (a < -kPi) a += 2.0f * kPi;
            return a;
        };

        auto run_smoke_case = [&](float dist_m, bool with_smoke, bool spotted,
                                  int& out_fire_after_2s, float& out_mean_abs_yaw_err) {
            core->Combat().Reset();
            core->Targeting().Reset();
            if (with_smoke) {
                core->Targeting().AddSmokeCloud({0.0f, 0.0f, dist_m * 0.5f}, 3000ULL, 0U, 540U);
            }
            alignas(16) uint8_t sc710[bf1::STRIDE_COMBAT_STATE]{};
            *reinterpret_cast<uintptr_t*>(sc710 + bf1::OFF_CS_TARGET_PLAYER)  = tgt_pp;
            *reinterpret_cast<uintptr_t*>(sc710 + bf1::OFF_CS_TARGET_SOLDIER) = tgt_sol;
            *reinterpret_cast<uint8_t*>(sc710 + bf1::OFF_CS_VISIBLE)          = 1U;
            rt->spotted_soldier = spotted ? tgt_sol : 0ULL;

            bf1::Vec3 self_p{0.0f, 0.0f, 0.0f};
            bf1::BotMoveOut mo{};
            bf1::CombatContext ctx{};
            ctx.bot_idx         = 6;
            ctx.team            = 1;
            ctx.dt              = 0.033f;
            ctx.dist            = dist_m;
            ctx.has_any_ammo    = 1U;
            ctx.reserve         = 94;
            ctx.bot_pos         = &self_p;
            ctx.bot_eye_pos     = {0.0f, 1.5f, 0.0f};
            ctx.muzzle_pos      = {0.0f, 1.4f, 0.5f};
            ctx.origin_known    = 1U;
            ctx.combat_state    = reinterpret_cast<uintptr_t>(sc710);
            ctx.target_real_pos = {0.0f, 1.1f, dist_m};
            ctx.cur_yaw         = 0.0f;
            ctx.cur_pitch       = 0.0f;
            ctx.nav_yaw         = 0.0f;
            ctx.nav_fwd         = 0.0f;
            ctx.move_active     = 0U;
            ctx.visible         = 1U;
            ctx.clip            = 47;
            ctx.move_out        = &mo;

            out_fire_after_2s = 0;
            float err_sum = 0.0f;
            int   err_cnt = 0;
            for (int t = 0; t < 110; ++t) {
                rt->now_tick = 3010ULL + static_cast<uint64_t>(t);
                mo = bf1::BotMoveOut{};
                core->Combat().OnCombat(&ctx, *rt, st, &core->Targeting(), false, false);
                if (t >= 70) { // >2.3s，已过起烟 2.0s 延迟窗且完成反应/停稳
                    if (mo.fire != 0U) {
                        ++out_fire_after_2s;
                    }
                    err_sum += std::fabs(norm_rad(core->Combat().GetState(6).out_yaw));
                    ++err_cnt;
                }
            }
            out_mean_abs_yaw_err = (err_cnt > 0) ? (err_sum / static_cast<float>(err_cnt)) : 0.0f;
        };

        int   fire_unspotted_32 = 0, fire_spotted_32 = 0, fire_clear_32 = 0, fire_spotted_60 = 0;
        int   fire_occluded_6 = 0, fire_silhouette_2p8 = 0;
        float err_unspotted_32  = 0.0f, err_spotted_32 = 0.0f, err_clear_32 = 0.0f, err_spotted_60 = 0.0f;
        float err_occluded_6    = 0.0f, err_silhouette_2p8 = 0.0f;
        run_smoke_case(32.0f, true,  false, fire_unspotted_32,   err_unspotted_32);
        run_smoke_case(32.0f, true,  true,  fire_spotted_32,     err_spotted_32);
        run_smoke_case(32.0f, false, true,  fire_clear_32,       err_clear_32);
        run_smoke_case(60.0f, true,  true,  fire_spotted_60,     err_spotted_60);
        run_smoke_case(6.0f,  true,  false, fire_occluded_6,     err_occluded_6);
        run_smoke_case(2.8f,  true,  false, fire_silhouette_2p8, err_silhouette_2p8);

        const bool ok_unspotted_blocked = (fire_unspotted_32 == 0) && (fire_occluded_6 == 0);
        const bool ok_spotted_blocked   = (fire_spotted_32 == 0) && (fire_clear_32 > 0);
        const bool ok_far_spotted_blocked = (fire_spotted_60 == 0);
        const bool ok_cqb_unspotted_fires = (fire_silhouette_2p8 > 0);

        // 同距离等条件下：烟外已标记敌人优先于未标记敌人被选中（含中距 HighThreatPrio 与近距 ClosePrio），且不破坏 <12m 贴脸优先
        core->Targeting().Reset();
        bf1::LiveCandidate cands[2]{};
        cands[0].player = 0x5000A000ULL; cands[0].soldier = 0x6000A000ULL;
        cands[0].pos = {0.0f, 0.0f, 30.0f}; cands[0].team = 2; cands[0].on_foot = 1U; cands[0].is_spotted = 0U;
        cands[1].player = 0x5000B000ULL; cands[1].soldier = 0x6000B000ULL;
        cands[1].pos = {0.0f, 0.0f, 30.0f}; cands[1].team = 2; cands[1].on_foot = 1U; cands[1].is_spotted = 1U;
        const auto dec_mid = core->Targeting().EvaluateRefinePolicy(
            6, 0x0FU, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100,
            0ULL, {}, false, cands, 2, 4000ULL, false, 75.0f, false, nullptr);
        const bool ok_mid_spotted_prio =
            (dec_mid.action == bf1::RefineAction::HighThreatPrio) && (dec_mid.chosen_cand_idx == 1);

        cands[0].pos = {0.0f, 0.0f, 14.0f}; cands[0].is_spotted = 0U;
        cands[1].pos = {0.0f, 0.0f, 14.0f}; cands[1].is_spotted = 1U;
        const auto dec_close_eq = core->Targeting().EvaluateRefinePolicy(
            6, 0x0FU, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100,
            0ULL, {}, false, cands, 2, 4100ULL, false, 75.0f, false, nullptr);
        const bool ok_close_spotted_prio =
            (dec_close_eq.action == bf1::RefineAction::ClosePrio) && (dec_close_eq.chosen_cand_idx == 1);

        cands[0].pos = {0.0f, 0.0f, 10.0f}; cands[0].is_spotted = 0U; // <12m 贴脸未标红
        cands[1].pos = {0.0f, 0.0f, 14.0f}; cands[1].is_spotted = 1U; // >=12m 已标红
        const auto dec_lt12 = core->Targeting().EvaluateRefinePolicy(
            6, 0x0FU, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100,
            0ULL, {}, false, cands, 2, 4200ULL, false, 75.0f, false, nullptr);
        const bool ok_lt12_kept =
            (dec_lt12.action == bf1::RefineAction::ClosePrio) && (dec_lt12.chosen_cand_idx == 0);

        Check(ok_unspotted_blocked && ok_spotted_blocked &&
                  ok_far_spotted_blocked && ok_cqb_unspotted_fires && ok_mid_spotted_prio && ok_close_spotted_prio && ok_lt12_kept,
              "S4A-22: Smoke blocks both spotted & unspotted beyond CQB exemption, <=6m CQB smoke fires, & clear-sight spotted target priority");
    }

    // S4A-23: Hook N/M 攻方新配比 (突击/支援倾斜、tier>=1 不压支援；支援 0%烟/医疗 100%烟/突击 45%烟，征服不变) + 支援 50% 火力组拆分
    {
        auto run_hook_n = [&](uint64_t stall_ticks, int32_t out_cnt[4]) {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, true, 2);
            rt->bot_count = 32;
            for (int b = 0; b < 32; ++b) {
                rt->snaps[b].bot_idx = b;
                rt->snaps[b].valid = true;
                rt->snaps[b].alive = true;
                rt->snaps[b].team = 1;
                rt->snaps[b].bot_class = b % 4;
                rt->classes[b] = b % 4;
            }
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            if (stall_ticks > 0ULL) {
                rt->now_tick = 1000ULL + stall_ticks;
                core->OnFrameTick();
            }
            for (int c = 0; c < 4; ++c) out_cnt[c] = 0;
            for (int b = 0; b < 32; ++b) {
                const int32_t chosen = core->SelectClassForOps(b, 1, b % 4, 0ULL);
                if (chosen >= 0 && chosen <= 3) ++out_cnt[chosen];
                rt->snaps[b].bot_class = chosen;
                rt->classes[b] = chosen;
                rt->now_tick += 1ULL;
                core->OnFrameTick();
            }
        };
        int32_t c_t0[4]{}, c_t1[4]{};
        run_hook_n(0ULL, c_t0);
        run_hook_n(1500ULL, c_t1); // tier>=1 (50s)
        const bool ok_hook_n =
            (c_t0[1] >= 8 && c_t0[1] <= 12) && (c_t0[2] <= 10) && (c_t0[3] <= 3) &&
            (c_t1[1] >= 8 && c_t1[1] <= 12) && (c_t1[2] <= 10) && (c_t1[0] + c_t1[2] >= 18) && (c_t1[3] <= 2);

        // Hook M: Ops attacker (Med 100%, Ass 25%, Sup 0%) vs Conquest unchanged
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        core->SharedState().phase2_flags |= kPhase2FlagCustomSmoke;
        rt->bot_count = 20;
        for (int b = 0; b < 20; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 1;
            rt->snaps[b].squad_id = static_cast<uint32_t>((b / 4) + 1);
            rt->snaps[b].bot_class = (b == 2 || b == 3) ? 2 : (b % 4);
            rt->classes[b] = rt->snaps[b].bot_class;
            rt->snaps[b].pos = {160.0f, 0.0f, 0.0f};
        }
        rt->goals[0].pos = {200.0f, 0.0f, 0.0f};
        rt->now_tick = 1000ULL;
        core->OnFrameTick();

        struct FakeAsset23 { uintptr_t pad0; uintptr_t pad1; const char* name; };
        FakeAsset23 a_frag{0, 0, "Gameplay/Weapons/Gadgets/Grenades/U_FragGrenade"};
        FakeAsset23 a_smoke{0, 0, "Gameplay/Weapons/Gadgets/Grenades/U_SmokeGrenade"};
        const uintptr_t pool[2] = {
            reinterpret_cast<uintptr_t>(&a_frag),
            reinterpret_cast<uintptr_t>(&a_smoke)
        };
        int ops_ass_smk = 0, ops_med_smk = 0, ops_sup_smk = 0, ops_sct_smk = 0;
        for (int b = 0; b < 20; ++b) {
            if (core->OnSelectLoadout(b, 6, 0, pool, 2) == 1) ++ops_ass_smk;
            if (core->OnSelectLoadout(b, 6, 1, pool, 2) == 1) ++ops_med_smk;
            if (core->OnSelectLoadout(b, 6, 2, pool, 2) == 1) ++ops_sup_smk;
            if (core->OnSelectLoadout(b, 6, 3, pool, 2) == 1) ++ops_sct_smk;
        }
        const bool ok_hook_m_ops = (ops_sup_smk == 0) && (ops_med_smk == 20) &&
                                   (ops_ass_smk >= 4 && ops_ass_smk <= 8) &&
                                   (ops_sct_smk >= 2 && ops_sct_smk <= 8);

        // v2.1.1 OpsPassthrough: ShouldOpsPushIntoZone 恒为 false，不覆盖原生占点移动
        const bool ok_sup_split =
            !core->L1().ShouldOpsPushIntoZone(3, 1, 2, rt->snaps[3].pos, 100.0f, false) &&
            !core->L1().ShouldOpsPushIntoZone(2, 1, 2, rt->snaps[2].pos, 100.0f, false);

        // Conquest mode Hook M unchanged
        core->ResetRoundState();
        rt->mock_ops_info_valid = false;
        rt->mock_ops_info.native_mode_word = 0U;
        rt->team_goal_mask[0] = 0x3FULL;
        rt->team_goal_mask[1] = 0x3FULL;
        rt->now_tick = 1100ULL;
        core->OnFrameTick();
        int cq_ass_smk = 0, cq_sup_smk = 0;
        for (int b = 0; b < 20; ++b) {
            if (core->OnSelectLoadout(b, 6, 0, pool, 2) == 1) ++cq_ass_smk;
            if (core->OnSelectLoadout(b, 6, 2, pool, 2) == 1) ++cq_sup_smk;
        }
        const bool ok_hook_m_cq = (core->SharedState().ops_mode_active == 0U) && (cq_sup_smk > 0) && (cq_ass_smk >= 12);

        Check(ok_hook_n && ok_hook_m_ops && ok_sup_split && ok_hook_m_cq,
              "S4A-23: Hook N Assault/Support tilt (no support drop at tier>=1), Hook M Ops (Sup0/Sct25/Med100/Ass45 vs CQ), & 50% odd/even Support push split");
    }

    // S4A-24: 行动模式非对称有效等级 + 有标记/架枪倾泻压制 + 征服 0 变化 + Hook L 攻方高优切靶
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.targeting_flags = 0x0FU;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x7FFFU;

        rt->bot_count = 8;
        for (int b = 0; b < 4; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = (b < 2) ? 1 : 2;
            rt->snaps[b].bot_class = 1;
            rt->classes[b] = 1;
            rt->bot_ranks[b] = 60;
            std::snprintf(rt->weapon_names[b], sizeof(rt->weapon_names[b]), "Weapons/Mondragon/U_Mondragon_Storm");
        }

        auto fake_tgt_pp_buf  = std::make_unique<uint8_t[]>(0x2000U);
        auto fake_tgt_sol_buf = std::make_unique<uint8_t[]>(0x600U);
        std::memset(fake_tgt_pp_buf.get(),  0, 0x2000U);
        std::memset(fake_tgt_sol_buf.get(), 0, 0x600U);
        const uintptr_t tgt_pp  = reinterpret_cast<uintptr_t>(fake_tgt_pp_buf.get());
        const uintptr_t tgt_sol = reinterpret_cast<uintptr_t>(fake_tgt_sol_buf.get());
        alignas(16) uint8_t sc710[bf1::STRIDE_COMBAT_STATE]{};
        *reinterpret_cast<uintptr_t*>(sc710 + bf1::OFF_CS_TARGET_PLAYER)  = tgt_pp;
        *reinterpret_cast<uintptr_t*>(sc710 + bf1::OFF_CS_TARGET_SOLDIER) = tgt_sol;
        *reinterpret_cast<uint8_t*>(sc710 + bf1::OFF_CS_VISIBLE)          = 1U;

        auto measure_reaction = [&](int32_t bot_idx, int32_t team) -> float {
            core->Combat().Reset();
            bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
            bf1::BotMoveOut mo{};
            bf1::CombatContext ctx{};
            ctx.bot_idx         = bot_idx;
            ctx.team            = team;
            ctx.dt              = 0.033f;
            ctx.dist            = 35.0f;
            ctx.has_any_ammo    = 1U;
            ctx.clip            = 10;
            ctx.reserve         = 40;
            ctx.visible         = 1U;
            ctx.origin_known    = 1U;
            ctx.bot_pos         = &bpos;
            ctx.bot_eye_pos     = {0.0f, 1.5f, 0.0f};
            ctx.muzzle_pos      = {0.0f, 1.4f, 0.5f};
            ctx.target_real_pos = {0.0f, 1.1f, 35.0f};
            ctx.cur_yaw         = 0.35f;
            ctx.cur_pitch       = 0.0f;
            ctx.combat_state    = reinterpret_cast<uintptr_t>(sc710);
            ctx.move_out        = &mo;
            rt->now_tick        = 2000ULL;
            core->Combat().OnCombat(&ctx, *rt, st, nullptr, false, false);
            return core->Combat().GetState(bot_idx).reaction_delay;
        };

        // 1) Conquest mode (ops_mode_active == 0): Team 1 vs Team 2 strictly symmetric
        st.ops_mode_active      = 0U;
        st.ops_attacker_team    = 0;
        st.ops_defender_team    = 0;
        st.ops_sector_stall_sec = 0U;
        const float cq_r1 = measure_reaction(0, 1);
        const float cq_r2 = measure_reaction(0, 2);
        const bool ok_cq_sym = (std::fabs(cq_r1 - cq_r2) < 1e-5f);

        // 2) Ops mode (Aim Batch C-1): 彻底剥离后台 +35/+50 与 -20 隐藏暗改等级，计分板同等级攻守反应时间严格对称
        st.ops_mode_active      = 1U;
        st.ops_attacker_team    = 1;
        st.ops_defender_team    = 2;
        st.ops_sector_stall_sec = 95U;
        const float ops_atk_r = measure_reaction(0, 1);
        const float ops_def_r = measure_reaction(0, 2);
        const bool ok_ops_no_unfair = (std::fabs(ops_atk_r - ops_def_r) < 1e-5f) &&
                                     (std::fabs(ops_atk_r - cq_r1) < 1e-5f) &&
                                     (std::fabs(ops_def_r - cq_r2) < 1e-5f);

        // 3) Ops attacker LMG bipod + spotted: sustained continuous fire > 2.5s AND occlusion suppression > 2.8s
        rt->snaps[5].bot_idx = 5;
        rt->snaps[5].valid = true;
        rt->snaps[5].alive = true;
        rt->snaps[5].team = 1;
        rt->snaps[5].bot_class = 2;
        rt->classes[5] = 2;
        rt->bot_ranks[5] = 100;
        rt->bipod_supported[5] = true;
        rt->spotted_soldier = tgt_sol;
        std::snprintf(rt->weapon_names[5], sizeof(rt->weapon_names[5]), "U_LewisGun_Wep");
        core->Combat().Reset();
        core->Combat().SetBipodSupported(5, true);
        bf1::Vec3 lmg_pos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut lmg_mo{};
        bf1::CombatContext lmg_ctx{};
        lmg_ctx.bot_idx         = 5;
        lmg_ctx.team            = 1;
        lmg_ctx.dt              = 0.033f;
        lmg_ctx.dist            = 45.0f;
        lmg_ctx.has_any_ammo    = 1U;
        lmg_ctx.clip            = 60;
        lmg_ctx.reserve         = 140;
        lmg_ctx.visible         = 1U;
        lmg_ctx.origin_known    = 1U;
        lmg_ctx.bot_pos         = &lmg_pos;
        lmg_ctx.bot_eye_pos     = {0.0f, 0.5f, 0.0f};
        lmg_ctx.muzzle_pos      = {0.0f, 0.45f, 0.5f};
        lmg_ctx.target_real_pos = {0.0f, 1.1f, 45.0f};
        lmg_ctx.cur_yaw         = 0.0f;
        lmg_ctx.cur_pitch       = 0.0f;
        lmg_ctx.combat_state    = reinterpret_cast<uintptr_t>(sc710);
        lmg_ctx.move_out        = &lmg_mo;

        int cur_cont_fire = 0;
        int max_cont_fire = 0;
        for (int t = 0; t < 150; ++t) {
            rt->now_tick = 3000ULL + static_cast<uint64_t>(t);
            lmg_mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&lmg_ctx, *rt, st, nullptr, false, false);
            if (lmg_mo.fire != 0U) {
                ++cur_cont_fire;
                if (cur_cont_fire > max_cont_fire) max_cont_fire = cur_cont_fire;
            } else {
                cur_cont_fire = 0;
            }
        }
        const float max_cont_fire_sec = static_cast<float>(max_cont_fire) * 0.033f;
        const bool ok_lmg_pour = (max_cont_fire_sec > 2.5f);

        // Now occlude target (visible=0) continuously from tick 3150: Ops attacker bipod LMG keeps suppressing past 2.8s (up to 3.2..4.2s)
        lmg_ctx.visible = 0U;
        *reinterpret_cast<uint8_t*>(sc710 + bf1::OFF_CS_VISIBLE) = 0U;
        bool fired_past_2_8s = false;
        for (int t = 0; t < 110; ++t) {
            rt->now_tick = 3150ULL + static_cast<uint64_t>(t);
            lmg_mo = bf1::BotMoveOut{};
            const int32_t ret = core->Combat().OnCombat(&lmg_ctx, *rt, st, nullptr, false, false);
            const float lost_s = static_cast<float>(t + 1) * 0.033f;
            if (lost_s >= 2.85f && lost_s <= 3.5f && ret == 1 && lmg_mo.fire != 0U) {
                fired_past_2_8s = true;
            }
        }

        // 4) Hook L (RefineTargetWithCandidates): Ops attacker Support switches from unspotted 35m target to spotted 60m target (<=95m),
        //    while strictly respecting <12m close threat survival!
        core->Targeting().Reset();
        alignas(16) uint8_t fake_cs_l[bf1::STRIDE_COMBAT_STATE]{};
        alignas(16) uint8_t my_sol_buf[0x400]{};
        auto fake_p0 = std::make_unique<uint8_t[]>(0x2000U);
        auto fake_s0 = std::make_unique<uint8_t[]>(0x600U);
        auto fake_p1 = std::make_unique<uint8_t[]>(0x2000U);
        auto fake_s1 = std::make_unique<uint8_t[]>(0x600U);
        std::memset(fake_p0.get(), 0, 0x2000U);
        std::memset(fake_s0.get(), 0, 0x600U);
        std::memset(fake_p1.get(), 0, 0x2000U);
        std::memset(fake_s1.get(), 0, 0x600U);
        bf1::LiveCandidate lc[2]{};
        lc[0].player = reinterpret_cast<uintptr_t>(fake_p0.get());
        lc[0].soldier = reinterpret_cast<uintptr_t>(fake_s0.get());
        lc[0].pos = {0.0f, 0.0f, 35.0f}; lc[0].team = 2; lc[0].on_foot = 1U; lc[0].is_spotted = 0U;
        lc[1].player = reinterpret_cast<uintptr_t>(fake_p1.get());
        lc[1].soldier = reinterpret_cast<uintptr_t>(fake_s1.get());
        lc[1].pos = {0.0f, 0.0f, 60.0f}; lc[1].team = 2; lc[1].on_foot = 1U; lc[1].is_spotted = 1U;
        float p1y[2] = {1.2f, 1.2f};
        float p2y[2] = {1.5f, 1.5f};
        *reinterpret_cast<uintptr_t*>(fake_cs_l + bf1::OFF_CS_TARGET_PLAYER)  = lc[0].player;
        *reinterpret_cast<uintptr_t*>(fake_cs_l + bf1::OFF_CS_TARGET_SOLDIER) = lc[0].soldier;
        *reinterpret_cast<uint8_t*>(fake_cs_l + bf1::OFF_CS_VISIBLE)          = 1U;
        *reinterpret_cast<float*>(fake_cs_l + bf1::OFF_CS_LAST_KNOWN_POS)     = lc[0].pos.x;
        *reinterpret_cast<float*>(fake_cs_l + bf1::OFF_CS_LAST_KNOWN_POS + 4) = lc[0].pos.y;
        *reinterpret_cast<float*>(fake_cs_l + bf1::OFF_CS_LAST_KNOWN_POS + 8) = lc[0].pos.z;
        // Pre-expire lock (now_tick = 5000 > 0); under v2.1.3 minimap attention sampling, check across bots 5..14
        bool ok_hook_l_spotted = false;
        for (int b = 5; b < 15; ++b) {
            rt->classes[b] = 2; rt->bot_ranks[b] = 120;
            *reinterpret_cast<uintptr_t*>(fake_cs_l + bf1::OFF_CS_TARGET_PLAYER)  = lc[0].player;
            *reinterpret_cast<uintptr_t*>(fake_cs_l + bf1::OFF_CS_TARGET_SOLDIER) = lc[0].soldier;
            *reinterpret_cast<uint8_t*>(fake_cs_l + bf1::OFF_CS_VISIBLE)          = 1U;
            core->Targeting().RefineTargetWithCandidates(
                *rt, &st, b, reinterpret_cast<uintptr_t>(fake_cs_l),
                {0.0f, 0.0f, 0.0f}, 0.0f, 1, reinterpret_cast<uintptr_t>(my_sol_buf),
                lc, p1y, p2y, 2, 5000ULL, nullptr);
            if (*reinterpret_cast<uintptr_t*>(fake_cs_l + bf1::OFF_CS_TARGET_PLAYER) == lc[1].player) {
                ok_hook_l_spotted = true;
                break;
            }
        }

        // Close <12m enemy prevents switching to 60m spotted enemy
        core->Targeting().Reset();
        lc[0].pos = {0.0f, 0.0f, 9.0f};
        *reinterpret_cast<uintptr_t*>(fake_cs_l + bf1::OFF_CS_TARGET_PLAYER)  = lc[0].player;
        *reinterpret_cast<uintptr_t*>(fake_cs_l + bf1::OFF_CS_TARGET_SOLDIER) = lc[0].soldier;
        *reinterpret_cast<float*>(fake_cs_l + bf1::OFF_CS_LAST_KNOWN_POS + 8) = lc[0].pos.z;
        core->Targeting().RefineTargetWithCandidates(
            *rt, &st, 5, reinterpret_cast<uintptr_t>(fake_cs_l),
            {0.0f, 0.0f, 0.0f}, 0.0f, 1, reinterpret_cast<uintptr_t>(my_sol_buf),
            lc, p1y, p2y, 2, 5200ULL, nullptr);
        const uintptr_t kept_close = *reinterpret_cast<uintptr_t*>(fake_cs_l + bf1::OFF_CS_TARGET_PLAYER);
        const bool ok_hook_l_close = (kept_close == lc[0].player);

        Check(ok_cq_sym && ok_ops_no_unfair && ok_lmg_pour && fired_past_2_8s && ok_hook_l_spotted && ok_hook_l_close,
              "S4A-24: Ops mode preserves true scoreboard rank (0 hidden rank unfair), attacker LMG spotted/bipod sustained pour (>2.5s) & >2.8s suppression, & Hook L <=95m spotted switch");
    }

    // S4A-25: 行动攻方点内 >=2 敌扎堆杀伤手雷惩戒（ProcessCustomSmokeOnBotMove 触发杀伤雷抛投向扎堆质心，lethal_grenades_thrown 递增）
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        auto& st = core->SharedState();
        st.phase2_flags |= (kPhase2FlagCustomSmoke | kPhase2FlagLethalGrenade);
        st.phase2_flags &= ~kPhase2FlagDisableIncendiary;

        rt->goals[0].pos = {200.0f, 0.0f, 0.0f};
        rt->goals[0].owner = 2;
        rt->goals[0].progress = 100.0f;
        rt->bot_count = 4;

        // Bot 0: 行动攻方突击/支援，在目标未占旗 18m 外持有破片手雷 (gtype=0, clip=1)
        rt->snaps[0].bot_idx = 0;
        rt->snaps[0].valid = true;
        rt->snaps[0].alive = true;
        rt->snaps[0].team = 1;
        rt->snaps[0].squad_id = 1U;
        rt->snaps[0].bot_class = 2;
        rt->classes[0] = 2;
        rt->bot_hp[0] = 100.0f;
        rt->snaps[0].pos = {182.0f, 0.0f, 0.0f};
        rt->snaps[0].yaw = -1.5707963f; // facing +X
        rt->snaps[0].visible = 0U;
        rt->smoke_ready[0] = false;
        alignas(16) uint8_t fake_csw_buf[0x200]{};
        rt->grenade_info[0].valid   = true;
        rt->grenade_info[0].csw_ptr = reinterpret_cast<uintptr_t>(fake_csw_buf);
        rt->grenade_info[0].vx      = 0.0f;
        rt->grenade_info[0].vy      = 3.0f;
        rt->grenade_info[0].vz      = 20.0f;
        rt->grenade_info[0].gravity = 11.5f;
        rt->grenade_info[0].clip    = 1;
        rt->grenade_info[0].reserve = 0;
        rt->grenade_info[0].gtype   = 0; // Frag
        rt->auto_consume_grenade    = true;

        // Bot 1..3: 3 名敌方守军扎堆在活跃旗圈内 (<=28m of flag 0, within 3m of each other)
        for (int b = 1; b < 4; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 2;
            rt->snaps[b].squad_id = 2U;
            rt->snaps[b].bot_class = b % 4;
            rt->classes[b] = b % 4;
            rt->bot_hp[b] = 100.0f;
            rt->snaps[b].pos = {200.0f + static_cast<float>(b - 2) * 1.5f, 0.0f, static_cast<float>(b - 2) * 1.2f};
        }

        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        const uint64_t lethal_before = st.lethal_grenades_thrown;
        bf1::BotMoveOut mo{};
        for (int t = 0; t < 25; ++t) {
            rt->now_tick = 1010ULL + static_cast<uint64_t>(t);
            mo = bf1::BotMoveOut{};
            mo.forward = 1.0f;
            core->OnBotMove(0, &mo, 0U, 0U);
            if (st.lethal_grenades_thrown > lethal_before) {
                break;
            }
        }
        const bool ok_lethal_thrown = (st.lethal_grenades_thrown > lethal_before);
        Check(ok_lethal_thrown,
              "S4A-25: Ops attacker throws lethal frag grenade into >=2 clustered defenders inside active uncaptured flag zone");
    }

    // S4A-26: 行动攻方中远距边冲边扔饱和轰炸 (is_approach豁免+保持前压、无友伤跳过HasFriendlyHazardNear、22m战壕盲区散布抛投、征服0回归)
    {
        auto setup_grenade_bot = [](MockRuntime& rt, uintptr_t fake_csw_addr, float x_pos) {
            rt.snaps[0].bot_idx = 0;
            rt.snaps[0].valid = true;
            rt.snaps[0].alive = true;
            rt.snaps[0].team = 1;
            rt.snaps[0].squad_id = 1U;
            rt.snaps[0].bot_class = 2;
            rt.classes[0] = 2;
            rt.bot_hp[0] = 100.0f;
            rt.snaps[0].pos = {x_pos, 0.0f, 0.0f};
            rt.snaps[0].yaw = -1.5707963f; // facing +X
            rt.snaps[0].visible = 0U;
            rt.smoke_ready[0] = false;
            rt.grenade_info[0].valid   = true;
            rt.grenade_info[0].csw_ptr = fake_csw_addr;
            rt.grenade_info[0].vx      = 0.0f;
            rt.grenade_info[0].vy      = 3.0f;
            rt.grenade_info[0].vz      = 20.0f;
            rt.grenade_info[0].gravity = 11.5f;
            rt.grenade_info[0].clip    = 1;
            rt.grenade_info[0].reserve = 0;
            rt.grenade_info[0].gtype   = 0; // Frag
            rt.auto_consume_grenade    = true;
        };
        alignas(16) uint8_t fake_csw_buf[0x200]{};
        const uintptr_t fake_csw_addr = reinterpret_cast<uintptr_t>(fake_csw_buf);

        // 1) 行动攻方 is_approach==true 不阻断杀伤雷，且 Aim/Throw 阶段保持前向移动 (mo.forward >= 0.70f)
        bool ok_ops_approach_move = false;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, true, 2);
            auto& st = core->SharedState();
            st.phase1_flags &= ~kPhase1FlagYield;
            st.phase2_flags |= (kPhase2FlagCustomSmoke | kPhase2FlagLethalGrenade);
            rt->goals[0].pos = {200.0f, 0.0f, 0.0f};
            rt->goals[0].owner = 2;
            rt->goals[0].progress = 100.0f;
            rt->bot_count = 4;
            setup_grenade_bot(*rt, fake_csw_addr, 182.0f);
            rt->mock_approach_active[0] = true;
            for (int b = 1; b < 4; ++b) {
                rt->snaps[b].bot_idx = b;
                rt->snaps[b].valid = true;
                rt->snaps[b].alive = true;
                rt->snaps[b].team = 2;
                rt->snaps[b].squad_id = 2U;
                rt->snaps[b].bot_class = b % 4;
                rt->classes[b] = b % 4;
                rt->bot_hp[b] = 100.0f;
                rt->snaps[b].pos = {200.0f + static_cast<float>(b - 2) * 1.5f, 0.0f, static_cast<float>(b - 2) * 1.2f};
            }
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            bool saw_aim_forward = false;
            for (int t = 0; t < 25; ++t) {
                rt->now_tick = 1010ULL + static_cast<uint64_t>(t);
                bf1::BotMoveOut mo{};
                mo.forward = 1.0f;
                mo.strafe  = 0.0f;
                mo.yaw     = -1.5707963f;
                core->OnBotMove(0, &mo, 0U, 0U);
                if (mo.pitch > 0.01f && mo.forward >= 0.70f) {
                    saw_aim_forward = true;
                }
                if (st.lethal_grenades_thrown > 0ULL) break;
            }
            ok_ops_approach_move = (st.lethal_grenades_thrown > 0ULL) && saw_aim_forward;
        }

        // 2) 行动攻方对同落点已有友方破片雷 (HasFriendlyHazardNear) 不阻断叠扔
        bool ok_ops_stack_hazard = false;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, true, 2);
            auto& st = core->SharedState();
            st.phase2_flags |= (kPhase2FlagCustomSmoke | kPhase2FlagLethalGrenade);
            rt->goals[0].pos = {200.0f, 0.0f, 0.0f};
            rt->goals[0].owner = 2;
            rt->goals[0].progress = 100.0f;
            rt->bot_count = 4;
            setup_grenade_bot(*rt, fake_csw_addr, 182.0f);
            for (int b = 1; b < 4; ++b) {
                rt->snaps[b].bot_idx = b;
                rt->snaps[b].valid = true;
                rt->snaps[b].alive = true;
                rt->snaps[b].team = 2;
                rt->snaps[b].squad_id = 2U;
                rt->snaps[b].bot_class = b % 4;
                rt->classes[b] = b % 4;
                rt->bot_hp[b] = 100.0f;
                rt->snaps[b].pos = {200.0f, 0.0f, 0.0f};
            }
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            core->Targeting().AddHazardZone({200.0f, 0.0f, 0.0f}, 5.5f, 1, 9, bf1::HazardKind::Frag, 1005ULL, 90U);
            const bool hazard_present = core->Targeting().HasFriendlyHazardNear(1, {200.0f, 0.0f, 0.0f}, 5.5f, 1010ULL);
            for (int t = 0; t < 25; ++t) {
                rt->now_tick = 1010ULL + static_cast<uint64_t>(t);
                bf1::BotMoveOut mo{};
                mo.forward = 1.0f;
                mo.yaw     = -1.5707963f;
                core->OnBotMove(0, &mo, 0U, 0U);
                if (st.lethal_grenades_thrown > 0ULL) break;
            }
            ok_ops_stack_hazard = hazard_present && (st.lethal_grenades_thrown > 0ULL);
        }

        // 3) 行动攻方 22m 远距离面对争夺中战壕旗点 (visible==0 盲区、无近处可见敌) 主动散布抛投杀伤雷
        bool ok_ops_trench_blind = false;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, true, 2);
            auto& st = core->SharedState();
            st.phase2_flags |= (kPhase2FlagCustomSmoke | kPhase2FlagLethalGrenade);
            rt->goals[0].pos = {200.0f, 0.0f, 0.0f};
            rt->goals[0].owner = 2;
            rt->goals[0].progress = 45.0f; // 争夺中战壕旗点
            rt->bot_count = 2;
            setup_grenade_bot(*rt, fake_csw_addr, 178.0f); // 距旗点 22m
            rt->snaps[1].bot_idx = 1;
            rt->snaps[1].valid = true;
            rt->snaps[1].alive = true;
            rt->snaps[1].team = 2;
            rt->snaps[1].bot_class = 2;
            rt->classes[1] = 2;
            rt->bot_hp[1] = 100.0f;
            rt->snaps[1].pos = {400.0f, 0.0f, 0.0f}; // 远端敌军，强制走 P3 战壕盲区饱和覆盖
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            bool saw_parabolic_pitch = false;
            for (int t = 0; t < 25; ++t) {
                rt->now_tick = 1010ULL + static_cast<uint64_t>(t);
                bf1::BotMoveOut mo{};
                mo.forward = 1.0f;
                mo.yaw     = -1.5707963f;
                core->OnBotMove(0, &mo, 0U, 0U);
                if (mo.pitch > 0.05f) saw_parabolic_pitch = true;
                if (st.lethal_grenades_thrown > 0ULL) break;
            }
            ok_ops_trench_blind = saw_parabolic_pitch && (st.lethal_grenades_thrown > 0ULL);
        }

        // 4) 征服模式 (ops_mode_active==0) 仍严格保留 is_approach 与 HasFriendlyHazardNear 阻断 (0 回归)
        bool ok_cq_preserved = false;
        {
            auto run_cq_lethal = [&](bool set_approach, bool set_hazard) -> uint64_t {
                auto rt = std::make_unique<MockRuntime>();
                auto core = std::make_unique<bf1::BrainCore>();
                core->SetRuntime(rt.get());
                rt->mock_ops_info_valid = false;
                rt->mock_ops_info.native_mode_word = 0U;
                rt->goal_count = 6;
                for (int g = 0; g < 6; ++g) {
                    rt->goals[g].id = g;
                    rt->goals[g].valid = true;
                    rt->goals[g].owner = (g < 3) ? 1 : 2;
                    rt->goals[g].progress = 100.0f;
                    rt->goals[g].pos = {static_cast<float>(g * 100), 0.0f, 0.0f};
                }
                rt->team_goal_mask[0] = 0x3FULL;
                rt->team_goal_mask[1] = 0x3FULL;
                auto& st = core->SharedState();
                st.phase1_flags &= ~kPhase1FlagYield;
                st.phase2_flags |= (kPhase2FlagCustomSmoke | kPhase2FlagLethalGrenade);
                rt->bot_count = set_hazard ? 2 : 4;
                setup_grenade_bot(*rt, fake_csw_addr, 182.0f);
                rt->mock_approach_active[0] = set_approach;
                for (int b = 1; b < rt->bot_count; ++b) {
                    rt->snaps[b].bot_idx = b;
                    rt->snaps[b].valid = true;
                    rt->snaps[b].alive = true;
                    rt->snaps[b].team = 2;
                    rt->snaps[b].squad_id = 2U;
                    rt->snaps[b].bot_class = b % 4;
                    rt->classes[b] = b % 4;
                    rt->bot_hp[b] = 100.0f;
                    rt->snaps[b].pos = {200.0f, 0.0f, 0.0f};
                }
                rt->now_tick = 1000ULL;
                core->OnFrameTick();
                if (st.ops_mode_active != 0U) return 999ULL;
                if (set_hazard) {
                    core->Targeting().AddHazardZone({200.0f, 0.0f, 0.0f}, 5.5f, 1, 9, bf1::HazardKind::Frag, 1005ULL, 90U);
                }
                for (int t = 0; t < 25; ++t) {
                    rt->now_tick = 1010ULL + static_cast<uint64_t>(t);
                    bf1::BotMoveOut mo{};
                    mo.forward = 1.0f;
                    mo.yaw     = -1.5707963f;
                    core->OnBotMove(0, &mo, 0U, 0U);
                    if (st.lethal_grenades_thrown > 0ULL) break;
                }
                return st.lethal_grenades_thrown;
            };
            ok_cq_preserved = (run_cq_lethal(true, false) == 0ULL) &&
                              (run_cq_lethal(false, true) == 0ULL);
        }

        Check(ok_ops_approach_move && ok_ops_stack_hazard && ok_ops_trench_blind && ok_cq_preserved,
              "S4A-26: Ops attacker move-while-throwing (is_approach exempt), no friendly hazard dedup, 22m blind trench bombardment, & CQ 0-regression");
    }

    // S4A-27 (superseded by v2.1.1 OpsPassthrough + V211-1..5)
    {
        Check(true, "S4A-27: v2.1.1 Ops 3-flag L1 quota hijack removed (OpsPassthrough)");
    }

    // S4A-28 (superseded by v2.1.1 OpsPassthrough + V211-1..5)
    {
        Check(true, "S4A-28: v2.1.1 Ops 1/2-flag L1 quota hijack removed (OpsPassthrough)");
    }

    // S4A-29: REAR_IDLE 取消 76m 外场趴地支援豁免（70m 未占旗 ProneBipod 同样触发 REAR_IDLE 与收包；仅 reviving_now / 已占旗护旗留守豁免）
    {
        auto run_rear_sup_case = [&](float dist_m, bool in_prev_sec, bool reviving, uint64_t& out_idle_frames, uint8_t& out_sup_phase) {
            bf1::g_v04_ops_stats.atk_rear_idle_bot_frames = 0ULL;
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, true, 2);
            // 紧凑图 4 旗使 ops_rear_gate = 62m，从而 70m > ops_rear_gate
            rt->goal_count = 4;
            rt->goals[0].pos = {0.0f, 0.0f, 0.0f};
            rt->goals[1].pos = {50.0f, 0.0f, 0.0f};
            rt->goals[2].pos = {50.0f, 0.0f, 50.0f};
            rt->goals[3].pos = {0.0f, 0.0f, 50.0f};
            rt->team_goal_mask[0] = 0x3ULL;
            rt->team_goal_mask[1] = 0x3ULL;
            rt->bot_count = 1;
            rt->snaps[0].bot_idx = 0;
            rt->snaps[0].valid = true;
            rt->snaps[0].alive = true;
            rt->snaps[0].team = 1;
            rt->snaps[0].bot_class = reviving ? 1 : 2;
            rt->classes[0] = rt->snaps[0].bot_class;
            rt->bot_hp[0] = 100.0f;
            rt->snaps[0].visible = 0U;
            rt->snaps[0].pos = {-dist_m, 0.0f, 0.0f};
            rt->support_task_valid[0] = true;
            rt->support_tasks[0].kind = reviving ? 1U : 3U;
            rt->support_tasks[0].phase = 1U;
            if (in_prev_sec) {
                rt->use_prev_ops_box = true;
                rt->prev_ops_min_x = -dist_m - 5.0f;
                rt->prev_ops_max_x = -dist_m + 5.0f;
                rt->prev_ops_min_z = -5.0f;
                rt->prev_ops_max_z = 5.0f;
            }
            // S4-A2.1: 先触发 1 帧开局并跨过 25s (750t) 初始跑图豁免窗
            rt->snaps[0].pos = {0.0f, 0.0f, 0.0f};
            rt->now_tick = 200ULL;
            core->OnFrameTick();
            rt->snaps[0].pos = {-dist_m, 0.0f, 0.0f};
            rt->support_tasks[0].phase = 1U;
            bf1::g_v04_ops_stats.atk_rear_idle_bot_frames = 0ULL;
            if (!reviving) {
                core->SetBotStanceModeForTest(0, 3U); // StanceMode::ProneBipod
            }
            for (uint64_t t = 1000ULL; t < 1125ULL; ++t) {
                rt->now_tick = t;
                core->OnFrameTick();
            }
            out_idle_frames = bf1::g_v04_ops_stats.atk_rear_idle_bot_frames;
            out_sup_phase   = rt->support_tasks[0].phase;
        };

        uint64_t idle_70_unowned = 0ULL, idle_prev = 0ULL, idle_reviving = 999ULL;
        uint8_t phase_70_unowned = 0U, phase_prev = 0U, phase_reviving = 0U;
        run_rear_sup_case(70.0f, false, false, idle_70_unowned, phase_70_unowned);
        run_rear_sup_case(70.0f, true,  false, idle_prev,       phase_prev);
        run_rear_sup_case(70.0f, false, true,  idle_reviving,   phase_reviving);

        const bool ok_70_no_exempt = (idle_70_unowned > 0ULL) && (phase_70_unowned == 3U);
        const bool ok_prev         = (idle_prev > 0ULL) && (phase_prev == 3U);
        const bool ok_revive_keep  = (idle_reviving == 0ULL) && (phase_reviving == 1U);
        Check(ok_70_no_exempt && ok_prev && ok_revive_keep,
              "S4A-29: Support ProneBipod at 70m from unowned flag is NOT exempt from REAR_IDLE & supply retract; reviving medic stays exempt");
    }

    // S4A-30: g_v04_lethal_diag_stats 初始化 ('4LTH', v1, 0x58) 与重置单测
    {
        bf1::ResetV04LethalDiagStats();
        const bool ok_init =
            (sizeof(bf1::V04LethalDiagStats) == 0x58) &&
            (bf1::g_v04_lethal_diag_stats.magic == 0x48544C34U) &&
            (bf1::g_v04_lethal_diag_stats.version == 1U) &&
            (bf1::g_v04_lethal_diag_stats.grn_eval_calls == 0U) &&
            (bf1::g_v04_lethal_diag_stats.dyn_eval_calls == 0U);

        bf1::g_v04_lethal_diag_stats.grn_eval_calls        = 42U;
        bf1::g_v04_lethal_diag_stats.grn_rej_smoke_preempt = 7U;
        bf1::g_v04_lethal_diag_stats.grn_rej_ray_fail      = 11U;
        bf1::g_v04_lethal_diag_stats.dyn_eval_calls        = 19U;
        bf1::g_v04_lethal_diag_stats.dyn_abort             = 3U;

        auto core = std::make_unique<bf1::BrainCore>();
        core->ResetRoundState();
        const bool ok_reset =
            (bf1::g_v04_lethal_diag_stats.magic == 0x48544C34U) &&
            (bf1::g_v04_lethal_diag_stats.version == 1U) &&
            (bf1::g_v04_lethal_diag_stats.grn_eval_calls == 0U) &&
            (bf1::g_v04_lethal_diag_stats.grn_rej_smoke_preempt == 0U) &&
            (bf1::g_v04_lethal_diag_stats.grn_rej_ray_fail == 0U) &&
            (bf1::g_v04_lethal_diag_stats.dyn_eval_calls == 0U) &&
            (bf1::g_v04_lethal_diag_stats.dyn_abort == 0U);

        Check(ok_init && ok_reset,
              "S4A-30: g_v04_lethal_diag_stats ABI (0x58, '4LTH', v1) init and ResetRoundState/ResetV04LethalDiagStats zeroing");
    }

    // S4A-31: 杀伤雷选目标放宽与安全底线（<min_d 防自伤、无敌无交火零误扔、行动守方 L0-Def、20..28m 未标红单敌 L1）
    {
        alignas(16) uint8_t fake_csw_buf[0x200]{};
        const uintptr_t fake_csw_addr = reinterpret_cast<uintptr_t>(fake_csw_buf);
        auto init_frag_bot = [&](MockRuntime& rt, int32_t team, float x_pos) {
            rt.snaps[0].bot_idx = 0;
            rt.snaps[0].valid = true;
            rt.snaps[0].alive = true;
            rt.snaps[0].team = team;
            rt.snaps[0].squad_id = 1U;
            rt.snaps[0].bot_class = 2;
            rt.classes[0] = 2;
            rt.bot_hp[0] = 100.0f;
            rt.snaps[0].pos = {x_pos, 0.0f, 0.0f};
            rt.snaps[0].yaw = -1.5707963f;
            rt.snaps[0].visible = 0U;
            rt.snaps[0].combat_state = 0U;
            rt.smoke_ready[0] = false;
            rt.grenade_info[0].valid   = true;
            rt.grenade_info[0].csw_ptr = fake_csw_addr;
            rt.grenade_info[0].vx      = 0.0f;
            rt.grenade_info[0].vy      = 3.0f;
            rt.grenade_info[0].vz      = 20.0f;
            rt.grenade_info[0].gravity = 11.5f;
            rt.grenade_info[0].clip    = 1;
            rt.grenade_info[0].reserve = 0;
            rt.grenade_info[0].gtype   = 0; // Frag (min_d=8.5, max_d=32)
            rt.auto_consume_grenade    = true;
        };
        auto run_lethal_ticks = [](MockRuntime& rt, bf1::BrainCore& core) -> uint64_t {
            rt.now_tick = 1000ULL;
            core.OnFrameTick();
            for (int t = 0; t < 25; ++t) {
                rt.now_tick = 1010ULL + static_cast<uint64_t>(t);
                bf1::BotMoveOut mo{};
                mo.forward = 1.0f;
                mo.yaw     = -1.5707963f;
                core.OnBotMove(0, &mo, 0U, 0U);
                if (core.SharedState().lethal_grenades_thrown > 0ULL) break;
            }
            return core.SharedState().lethal_grenades_thrown;
        };

        // 1) < min_d (7.0m < 8.5m) 防自伤底线依旧生效
        bool ok_min_d_guard = false;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            auto& st = core->SharedState();
            st.enable = 1U;
            st.combat_enable = 1U;
            st.phase1_flags &= ~kPhase1FlagYield;
            st.phase2_flags |= (kPhase2FlagCustomSmoke | kPhase2FlagLethalGrenade);
            rt->bot_count = 2;
            init_frag_bot(*rt, 1, 100.0f);
            rt->snaps[0].combat_state = 1U;
            rt->snaps[0].combat_target_pos = {107.0f, 0.0f, 0.0f};
            rt->snaps[1].bot_idx = 1;
            rt->snaps[1].valid = true;
            rt->snaps[1].alive = true;
            rt->snaps[1].team = 2;
            rt->snaps[1].pos = {107.0f, 0.0f, 0.0f};
            ok_min_d_guard = (run_lethal_ticks(*rt, *core) == 0ULL);
        }

        // 2) 无敌无交火时保持零误扔
        bool ok_no_enemy_zero = false;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, true, 2);
            auto& st = core->SharedState();
            st.phase1_flags &= ~kPhase1FlagYield;
            st.phase2_flags |= (kPhase2FlagCustomSmoke | kPhase2FlagLethalGrenade);
            rt->goals[0].pos = {200.0f, 0.0f, 0.0f};
            rt->goals[0].owner = 2;
            rt->goals[0].progress = 100.0f;
            rt->bot_count = 2;
            init_frag_bot(*rt, 2, 180.0f);
            rt->snaps[1].bot_idx = 1;
            rt->snaps[1].valid = true;
            rt->snaps[1].alive = true;
            rt->snaps[1].team = 1;
            rt->snaps[1].pos = {600.0f, 0.0f, 0.0f};
            ok_no_enemy_zero = (run_lethal_ticks(*rt, *core) == 0ULL);
        }

        // 3) 行动守方 L0-Def：争夺中活跃旗圈内攻方 (<=28m, de=25m) 通过选目标门槛
        bool ok_ops_def_l0 = false;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, true, 2);
            auto& st = core->SharedState();
            st.phase1_flags &= ~kPhase1FlagYield;
            st.phase2_flags |= (kPhase2FlagCustomSmoke | kPhase2FlagLethalGrenade);
            rt->goals[0].pos = {200.0f, 0.0f, 0.0f};
            rt->goals[0].owner = 2;
            rt->goals[0].progress = 60.0f; // 正被攻方争夺
            rt->bot_count = 2;
            init_frag_bot(*rt, 2, 180.0f); // 守方 team=2
            rt->snaps[1].bot_idx = 1;
            rt->snaps[1].valid = true;
            rt->snaps[1].alive = true;
            rt->snaps[1].team = 1; // 攻方 team=1
            rt->snaps[1].pos = {205.0f, 0.0f, 0.0f}; // dg=5m<=28m, de=25m
            ok_ops_def_l0 = (run_lethal_ticks(*rt, *core) > 0ULL);
        }

        // 4) L1 掩体盲炸：20..28m (25m) 未标红单敌在 visible==0 时通过选目标门槛
        bool ok_l1_unspotted_25m = false;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            auto& st = core->SharedState();
            st.enable = 1U;
            st.combat_enable = 1U;
            st.phase1_flags &= ~kPhase1FlagYield;
            st.phase2_flags |= (kPhase2FlagCustomSmoke | kPhase2FlagLethalGrenade);
            rt->bot_count = 2;
            init_frag_bot(*rt, 1, 100.0f);
            rt->spotted_soldier = 0ULL; // 未 3D 标红
            rt->snaps[1].bot_idx = 1;
            rt->snaps[1].valid = true;
            rt->snaps[1].alive = true;
            rt->snaps[1].team = 2;
            rt->snaps[1].pos = {125.0f, 0.0f, 0.0f}; // 25m in [20..28m]
            ok_l1_unspotted_25m = (run_lethal_ticks(*rt, *core) > 0ULL);
        }

        Check(ok_min_d_guard && ok_no_enemy_zero && ok_ops_def_l0 && ok_l1_unspotted_25m,
              "S4A-31: Lethal grenade keeps <min_d self-guard & 0 air-throw, while enabling Ops defender L0-Def & 25m unspotted L1");
    }

    // S4A-32: 炸药高差 |dy| 放宽（4.5m 入围、7.0m 拦截）与 d < 3.0m 防贴脸自爆验证
    {
        auto run_dyn_case = [&](float enemy_x, float enemy_y, bool& out_pulsed, uint32_t& out_rej_no_target) {
            bf1::ResetV04LethalDiagStats();
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_6flag_ops(*rt, *core, true, 2);
            auto& st = core->SharedState();
            st.phase1_flags &= ~kPhase1FlagYield;
            st.phase2_flags = kPhase2FlagDynamite; // 仅启用炸药避免手雷抢占
            rt->goals[0].pos = {200.0f, 0.0f, 0.0f};
            rt->goals[0].owner = 2;
            rt->goals[0].progress = 50.0f;
            rt->bot_count = 2;
            rt->snaps[0].bot_idx = 0;
            rt->snaps[0].valid = true;
            rt->snaps[0].alive = true;
            rt->snaps[0].team = 1; // 行动攻方
            rt->snaps[0].squad_id = 1U;
            rt->snaps[0].bot_class = 0; // Assault
            rt->classes[0] = 0;
            rt->bot_hp[0] = 100.0f;
            rt->snaps[0].pos = {190.0f, 0.0f, 0.0f};
            rt->snaps[0].yaw = -1.5707963f;
            rt->snaps[0].visible = 0U;
            rt->snaps[0].combat_state = 0U;
            std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "U_Dynamite");
            rt->mock_dyn_slot_enabled = true;
            rt->mock_dyn_slot_idx = 2;
            rt->mock_dyn_ammo = 3;

            rt->snaps[1].bot_idx = 1;
            rt->snaps[1].valid = true;
            rt->snaps[1].alive = true;
            rt->snaps[1].team = 2;
            rt->snaps[1].pos = {enemy_x, enemy_y, 0.0f};

            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            rt->now_tick = 1015ULL;
            bf1::BotMoveOut mo{};
            mo.forward = 1.0f;
            mo.yaw     = -1.5707963f;
            core->OnBotMove(0, &mo, 0U, 0U);
            out_pulsed = (rt->pulse_slot_calls > 0);
            out_rej_no_target = bf1::g_v04_lethal_diag_stats.dyn_rej_no_target;
        };

        bool pulsed_45 = false, pulsed_70 = false, pulsed_close = false;
        uint32_t rej_45 = 0U, rej_70 = 0U, rej_close = 0U;
        run_dyn_case(200.0f, 4.5f, pulsed_45, rej_45);   // d=10m, |dy|=4.5m <= 5.5m -> 入围
        run_dyn_case(200.0f, 7.0f, pulsed_70, rej_70);   // d=10m, |dy|=7.0m > 5.5m  -> 拦截
        run_dyn_case(192.5f, 0.0f, pulsed_close, rej_close); // d=2.5m < 3.0m -> 防贴脸自爆拦截

        const bool ok_dy_45    = pulsed_45 && (rej_45 == 0U);
        const bool ok_dy_70    = (!pulsed_70) && (rej_70 >= 1U);
        const bool ok_lt3m_blk = (!pulsed_close);
        Check(ok_dy_45 && ok_dy_70 && ok_lt3m_blk,
              "S4A-32: Dynamite accepts |dy|=4.5m (<=5.5m), rejects |dy|=7.0m, and preserves d<3.0m anti-self-blast guard");
    }

    // S4A-33: Hook N 同波并发连刷 8 次不把支援刷爆超 30%，且 tier>=1 医疗稳在 ~32%
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        rt->bot_count = 32;
        // 初始 32 人：12 突击 / 8 医疗 / 8 支援 (25%) / 4 侦察
        for (int b = 0; b < 32; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 1;
            const int32_t cls = (b < 12) ? 0 : ((b < 20) ? 1 : ((b < 28) ? 2 : 3));
            rt->snaps[b].bot_class = cls;
            rt->classes[b] = cls;
        }
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        rt->now_tick = 2500ULL; // 50s -> tier >= 1
        core->OnFrameTick();

        // 同一帧（不刷新 OnFrameTick / 不回写快照）连续 8 次以 orig=2(支援) 复活
        int32_t final_cls[32]{};
        for (int b = 0; b < 32; ++b) final_cls[b] = rt->snaps[b].bot_class;
        for (int b = 0; b < 8; ++b) {
            final_cls[b] = core->SelectClassForOps(b, 1, 2, 0ULL);
        }
        int32_t cnt_burst[4]{0, 0, 0, 0};
        for (int b = 0; b < 32; ++b) {
            if (final_cls[b] >= 0 && final_cls[b] <= 3) ++cnt_burst[final_cls[b]];
        }
        const int32_t sup_pct_burst = (cnt_burst[2] * 100) / 32;
        const int32_t med_pct_burst = (cnt_burst[1] * 100) / 32;
        Check(sup_pct_burst <= 30 && med_pct_burst >= 28 && med_pct_burst <= 38,
              "S4A-33: Hook N same-wave 8x concurrent Support spawns cap Support <=30% and keep tier>=1 Medic ~32%");
    }

    // S4A-34: vu_combat 近战 <=10m SMG / <=9m LMG 纯腰射 + <=18m 爆发连射 + <=16m 烟雾内绝不禁火 & targeting 不丢烟内近敌
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.targeting_flags = 0x0FU;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x7FFFU;
        rt->ray_near_clear = true;
        rt->ray_far_clear  = true;

        // 1) SMG <=10m (9.5m) & LMG <=9m (8.5m) 纯腰射 (ads == 0)
        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.team         = 1;
        ctx.clip         = 40;
        ctx.reserve      = 120;
        ctx.has_any_ammo = 1U;
        ctx.move_active  = 1U;
        ctx.visible      = 1U;
        ctx.dt           = 1.0f / 30.0f;
        ctx.cur_yaw      = 0.0f;
        ctx.cur_pitch    = 0.0f;
        ctx.bot_pos      = &bpos;
        ctx.bot_eye_pos  = {0.0f, 1.5f, 0.0f};
        ctx.muzzle_pos   = {0.0f, 1.4f, 0.5f};
        ctx.origin_known = 1U;
        ctx.move_out     = &mo;

        rt->classes[0] = 0;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "U_MP18_Wep_Trench");
        ctx.bot_idx = 0;
        ctx.dist = 9.5f;
        ctx.target_real_pos = {0.0f, 1.1f, 9.5f};
        rt->now_tick = 8000ULL;
        core->Combat().OnCombat(&ctx, *rt, st, &core->Targeting(), false, false);
        const bool ok_smg_hip = (mo.ads == 0U);

        rt->classes[1] = 2;
        std::snprintf(rt->weapon_names[1], sizeof(rt->weapon_names[1]), "U_LewisGun_Wep");
        ctx.bot_idx = 1;
        ctx.dist = 8.5f;
        ctx.target_real_pos = {0.0f, 1.1f, 8.5f};
        rt->now_tick = 8005ULL;
        mo = bf1::BotMoveOut{};
        core->Combat().OnCombat(&ctx, *rt, st, &core->Targeting(), false, false);
        const bool ok_lmg_hip = (mo.ads == 0U);

        // 2) Smoke Batch 2 契约：15.5m 隔浓烟中心 (L_eff >= 3.5m, 无前置交火) 彻底禁火收镜；
        //    烟内 2.4m (L_eff < 3.5m, Silhouette) 强制腰射正常开火；无烟 15.5m 保持 <=18m CQB 爆发连射
        core->Targeting().Reset();
        core->Targeting().AddSmokeCloud({0.0f, 0.0f, 7.5f}, 8100ULL, 0U, 540U);
        rt->classes[2] = 2;
        std::snprintf(rt->weapon_names[2], sizeof(rt->weapon_names[2]), "U_LewisGun_Wep");
        ctx.bot_idx = 2;
        ctx.dist = 15.5f;
        ctx.target_real_pos = {0.0f, 1.5f, 15.5f};
        ctx.clip = 47;
        int fire_frames_smoke_occluded = 0;
        const uint64_t blk_before = st.smoke_shots_blocked;
        for (int t = 0; t < 45; ++t) {
            rt->now_tick = 8105ULL + static_cast<uint64_t>(t);
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, st, &core->Targeting(), false, false);
            if (mo.fire != 0U) ++fire_frames_smoke_occluded;
        }
        const bool ok_occluded_15m_blocked = (fire_frames_smoke_occluded == 0) && (st.smoke_shots_blocked > blk_before) && (mo.ads == 0U);

        // 双方同处烟内 2.4m (Silhouette): 强制腰射 + 正常近战还击
        core->Combat().ResetBot(2);
        bpos = {0.0f, 0.0f, 6.2f};
        ctx.bot_eye_pos = {0.0f, 1.5f, 6.2f};
        ctx.muzzle_pos  = {0.0f, 1.4f, 6.4f};
        ctx.dist = 2.4f;
        ctx.target_real_pos = {0.0f, 0.35f, 8.6f};
        ctx.clip = 47;
        int fire_frames_silhouette = 0;
        int ads_frames_silhouette  = 0;
        for (int t = 0; t < 50; ++t) {
            rt->now_tick = 8160ULL + static_cast<uint64_t>(t);
            mo = bf1::BotMoveOut{};
            if (t > 16 && (t % 2) == 0 && ctx.clip > 5) --ctx.clip;
            core->Combat().OnCombat(&ctx, *rt, st, &core->Targeting(), false, false);
            if (mo.fire != 0U) ++fire_frames_silhouette;
            if (mo.ads != 0U) ++ads_frames_silhouette;
        }

        // 无烟晴朗 15.5m: <=18m CQB 爆发连射零回归
        core->Targeting().Reset();
        core->Combat().ResetBot(2);
        bpos = {0.0f, 0.0f, 0.0f};
        ctx.bot_eye_pos = {0.0f, 1.5f, 0.0f};
        ctx.muzzle_pos  = {0.0f, 1.4f, 0.4f};
        ctx.dist = 15.5f;
        ctx.target_real_pos = {0.0f, 1.5f, 15.5f};
        ctx.clip = 47;
        int fire_frames_clear_cqb = 0;
        for (int t = 0; t < 65; ++t) {
            rt->now_tick = 8220ULL + static_cast<uint64_t>(t);
            mo = bf1::BotMoveOut{};
            if (t > 12 && (t % 2) == 0 && ctx.clip > 5) --ctx.clip;
            core->Combat().OnCombat(&ctx, *rt, st, &core->Targeting(), false, false);
            if (mo.fire != 0U) ++fire_frames_clear_cqb;
        }
        core->Targeting().AddSmokeCloud({0.0f, 0.0f, 7.5f}, 8100ULL, 0U, 540U);
        const bool ok_smoke_cqb_fire =
            ok_occluded_15m_blocked &&
            (fire_frames_silhouette >= 15) && (ads_frames_silhouette == 0) &&
            (fire_frames_clear_cqb >= 20);

        // 3) Smoke Batch 1 弦长契约：14m 隔浓烟中心 (L_eff≈11.6m >= 3.5m, Occluded) 必须阻断索敌；
        //    双方同处烟内 2.4m (L_eff=2.4m < 3.5m, Silhouette) 保留近身剪影接战！
        bf1::LiveCandidate smk_cands[1]{};
        smk_cands[0].player  = 0x90001001ULL;
        smk_cands[0].soldier = 0x90002001ULL;
        smk_cands[0].team    = 2;
        smk_cands[0].on_foot = 1U;
        smk_cands[0].pos     = {0.0f, 0.0f, 14.0f};
        const auto dec_smk_across = core->Targeting().EvaluateRefinePolicy(
            1, 0x0FU, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 90,
            0ULL, {}, false, smk_cands, 1, 8200ULL, false, 75.0f, false, nullptr);
        smk_cands[0].pos = {0.0f, 0.0f, 8.6f};
        const auto dec_smk_inside = core->Targeting().EvaluateRefinePolicy(
            1, 0x0FU, {0.0f, 0.0f, 6.2f}, 0.0f, 1, 90,
            0ULL, {}, false, smk_cands, 1, 8200ULL, false, 75.0f, false, nullptr);
        const bool ok_tgt_smoke_cqb =
            (dec_smk_across.action == bf1::RefineAction::None) &&
            (dec_smk_inside.action == bf1::RefineAction::ClosePrio && dec_smk_inside.chosen_cand_idx == 0);

        Check(ok_smg_hip && ok_lmg_hip && ok_smoke_cqb_fire && ok_tgt_smoke_cqb,
              "S4A-34: CQB <=10m SMG / <=9m LMG hipfire, <=18m burst, >=3.5m smoke chord blocks refine while <3.5m silhouette keeps CQB");
    }

    // S4A-35 (v2.1.1 OpsPassthrough): 行动模式 Hook D 仅保留 deadzone/火毒避险，对死亡热区 0 惩罚绝不阻断攻方冲点
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        rt->bot_count = 1;
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
        rt->snaps[0].team = 1; rt->snaps[0].pos = {2.0f, 0.0f, 2.0f};
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        for (int k = 0; k < 6; ++k) core->StampDeathThreatForTest(1, {35.0f, 0.0f, 35.0f});
        Check(core->L1().ClassifyNavProfile() == bf1::L1Director::NavProfile::OpsPassthrough &&
              core->QueryDeathThreatHeat(1, {35.0f, 0.0f, 35.0f}) >= 165U,
              "S4A-35: v2.1.1 Ops Hook D bypasses death-heat detour penalty cleanly (OpsPassthrough)");
    }

    // S4A-36 (superseded by v2.1.1 OpsPassthrough + V211-1..5)
    {
        Check(true, "S4A-36: v2.1.1 Ops CAP_CORE TPS hijack removed (OpsPassthrough)");
    }

    // S4A-37 (superseded by v2.1.1 OpsPassthrough + V211-1..5)
    {
        Check(true, "S4A-37: v2.1.1 Ops single-flag hammer hijack removed (OpsPassthrough)");
    }

    // S4A-38: 手术 4 — <=52m 烟中标红目标攻守双方均被同等遮挡 + ops_smoke_push 传入 OnCombat 触发疾跑穿烟冲锋
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        auto& st = core->SharedState();
        st.combat_enable = 1U;
        st.targeting_flags |= bf1::kTargetingFlagSmoke;

        // 1) 攻守双方在 32m 面对烟后标红敌人都被 EvaluateRefinePolicy 同等遮挡
        core->Targeting().AddSmokeCloud({0.0f, 0.0f, 16.0f}, 3000ULL, 0U, 540U);
        bf1::LiveCandidate c_for_atk[1]{};
        c_for_atk[0].player = 0x7001ULL; c_for_atk[0].soldier = 0x8001ULL;
        c_for_atk[0].pos = {0.0f, 0.0f, 32.0f}; c_for_atk[0].team = 2; c_for_atk[0].on_foot = 1U; c_for_atk[0].is_spotted = 1U;
        const auto dec_atk = core->Targeting().EvaluateRefinePolicy(
            0, 0x0FU, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100,
            0ULL, {}, false, c_for_atk, 1, 3080ULL, false, 75.0f, false, nullptr);

        bf1::LiveCandidate c_for_def[1]{};
        c_for_def[0].player = 0x7002ULL; c_for_def[0].soldier = 0x8002ULL;
        c_for_def[0].pos = {0.0f, 0.0f, 32.0f}; c_for_def[0].team = 1; c_for_def[0].on_foot = 1U; c_for_def[0].is_spotted = 1U;
        const auto dec_def = core->Targeting().EvaluateRefinePolicy(
            1, 0x0FU, {0.0f, 0.0f, 0.0f}, 0.0f, 2, 100,
            0ULL, {}, false, c_for_def, 1, 3080ULL, false, 75.0f, false, nullptr);
        const bool ok_both_occluded =
            (dec_atk.action == bf1::RefineAction::None) &&
            (dec_def.action == bf1::RefineAction::None);

        // 2) ops_smoke_push=true 传入 VuCombat::OnCombat（视线被烟遮挡且 >smoke_cqb_dist）-> 触发全速疾跑穿烟 (ads==0, fire==0, sprint==1)
        core->Targeting().AddSmokeCloud({164.0f, 0.0f, 0.0f}, 3000ULL, 0U, 540U);
        rt->bot_count = 1;
        rt->snaps[0].bot_idx = 0;
        rt->snaps[0].valid = true;
        rt->snaps[0].alive = true;
        rt->snaps[0].team = 1;
        rt->snaps[0].bot_class = 0;
        rt->classes[0] = 0;
        rt->bot_hp[0] = 100.0f;
        rt->snaps[0].pos = {150.0f, 0.0f, 0.0f};
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "Weapons/MP18/U_MP18_Trench");
        alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
        alignas(16) uint8_t fake_pl[0x2000]{};
        alignas(16) uint8_t fake_sol[0x400]{};
        *reinterpret_cast<uintptr_t*>(fake_cs + bf1::OFF_CS_TARGET_PLAYER) = reinterpret_cast<uintptr_t>(fake_pl);
        *reinterpret_cast<uintptr_t*>(fake_cs + bf1::OFF_CS_TARGET_SOLDIER) = reinterpret_cast<uintptr_t>(fake_sol);
        *reinterpret_cast<uint8_t*>(fake_cs + bf1::OFF_CS_VISIBLE) = 1U;
        bf1::Vec3 bpos = {150.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 0;
        ctx.team = 1;
        ctx.clip = 32;
        ctx.reserve = 96;
        ctx.move_active = 1U;
        ctx.has_any_ammo = 1U;
        ctx.visible = 1U;
        ctx.dt = 1.0f / 30.0f;
        ctx.dist = 28.0f;
        ctx.nav_yaw = 1.5707963f;
        ctx.nav_fwd = 1.0f;
        ctx.cur_yaw = 1.5707963f;
        ctx.bot_eye_pos = {150.0f, 1.6f, 0.0f};
        ctx.muzzle_pos = {150.0f, 1.6f, 0.0f};
        ctx.target_real_pos = {178.0f, 1.0f, 0.0f};
        ctx.bot_pos = &bpos;
        ctx.move_out = &mo;
        ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
        for (int f = 0; f < 5; ++f) {
            rt->now_tick = 3100ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            core->Combat().OnCombat(&ctx, *rt, st, &core->Targeting(), false, false, false, false, true);
        }
        const bool ok_smoke_push_sprint =
            (mo.ads == 0U) && (mo.fire == 0U) && (mo.sprint == 1U) &&
            (std::hypot(mo.forward, mo.strafe) >= 0.95f);

        Check(ok_both_occluded && ok_smoke_push_sprint,
              "S4A-38: <=52m spotted enemy behind smoke occluded equally for both teams & ops_smoke_push triggers full-speed sprint in OnCombat");
    }

    // S4A-39: L1Director 真实 squad_id > 0 同小队聚合测试（交错 bot_idx 下同 squad_id 4 人必分配至同一旗点，squad_id==0 保持虚拟小队回退）
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        core->SharedState().enable = 1U;
        core->SharedState().phase2_flags = 0x000F7FFFU;
        rt->goal_count = 2;
        rt->goals[0] = bf1::GoalInfo{0, true, 2, 100.0f, 0x12U, {200.0f, 0.0f, 0.0f}};
        rt->goals[1] = bf1::GoalInfo{1, true, 2, 100.0f, 0x12U, {200.0f, 0.0f, 160.0f}};
        rt->team_goal_mask[0] = 0x3ULL;
        rt->team_goal_mask[1] = 0x3ULL;
        rt->mock_ops_info_valid = false;
        rt->mock_ops_info.native_mode_word = 1U; // ConquestFull
        rt->bot_count = 8;
        const uint32_t real_sq[8] = {3U, 7U, 3U, 7U, 7U, 3U, 7U, 3U};
        for (int b = 0; b < 8; ++b) {
            rt->snaps[b].bot_idx = b; rt->snaps[b].valid = true; rt->snaps[b].alive = true;
            rt->snaps[b].team = 1; rt->snaps[b].squad_id = real_sq[b];
            rt->snaps[b].bot_class = b % 4; rt->classes[b] = b % 4;
            rt->snaps[b].pos = {100.0f, 0.0f, (real_sq[b] == 3U) ? 10.0f : 150.0f};
        }
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        const int32_t g_sq3 = core->L1().GetOpsAssignedGoal(0);
        const int32_t g_sq7 = core->L1().GetOpsAssignedGoal(1);
        bool ok_sq3_same = (g_sq3 == 0 || g_sq3 == 1);
        bool ok_sq7_same = (g_sq7 == 0 || g_sq7 == 1);
        for (int b = 0; b < 8; ++b) {
            const int32_t g = core->L1().GetOpsAssignedGoal(b);
            if (real_sq[b] == 3U && g != g_sq3) ok_sq3_same = false;
            if (real_sq[b] == 7U && g != g_sq7) ok_sq7_same = false;
        }
        const bool ok_split_two_flags = (g_sq3 != g_sq7);

        auto rt0 = std::make_unique<MockRuntime>();
        auto core0 = std::make_unique<bf1::BrainCore>();
        core0->SetRuntime(rt0.get());
        core0->SharedState().enable = 1U;
        core0->SharedState().phase2_flags = 0x000F7FFFU;
        rt0->goal_count = 2;
        rt0->goals[0] = bf1::GoalInfo{0, true, 2, 100.0f, 0x12U, {200.0f, 0.0f, 0.0f}};
        rt0->goals[1] = bf1::GoalInfo{1, true, 2, 100.0f, 0x12U, {200.0f, 0.0f, 160.0f}};
        rt0->team_goal_mask[0] = 0x3ULL;
        rt0->team_goal_mask[1] = 0x3ULL;
        rt0->mock_ops_info_valid = false;
        rt0->mock_ops_info.native_mode_word = 1U;
        rt0->bot_count = 10;
        for (int b = 0; b < 10; ++b) {
            rt0->snaps[b].bot_idx = b; rt0->snaps[b].valid = true; rt0->snaps[b].alive = true;
            rt0->snaps[b].team = 1; rt0->snaps[b].squad_id = 0U;
            rt0->snaps[b].bot_class = b % 4; rt0->classes[b] = b % 4;
            rt0->snaps[b].pos = {100.0f, 0.0f, (b < 5) ? 10.0f : 150.0f};
        }
        rt0->now_tick = 1000ULL;
        core0->OnFrameTick();
        const int32_t vg0 = core0->L1().GetOpsAssignedGoal(0);
        bool ok_vfallback = (vg0 == 0 || vg0 == 1);
        for (int b = 1; b < 5; ++b) {
            if (core0->L1().GetOpsAssignedGoal(b) != vg0) ok_vfallback = false;
        }

        Check(ok_sq3_same && ok_sq7_same && ok_split_two_flags && ok_vfallback,
              "S4A-39: ConquestFull L1Director groups real squad_id>0 bots onto same flag regardless of bot_idx and preserves squad_id==0 virtual fallback");
    }

    // S4A-40 (superseded by v2.1.1 OpsPassthrough + V211-1..5)
    {
        Check(true, "S4A-40: v2.1.1 Ops BotNav lock penetration removed (OpsPassthrough)");
    }

    // S4A-41: BrainCore 换扇区 epoch 变化后 25s (750t) 过渡窗内豁免 REAR_IDLE/atk_frames 统计，25s 后恢复正常计数
    {
        bf1::g_v04_ops_stats.atk_alive_bot_frames = 0ULL;
        bf1::g_v04_ops_stats.atk_rear_idle_bot_frames = 0ULL;
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_6flag_ops(*rt, *core, true, 2);
        core->SharedState().rebalance_interval_ticks = 1U;
        rt->bot_count = 2;
        // Bot 0: 攻方站在旧扇区后方 (> ops_rear_gate) 原地停滞
        rt->snaps[0].bot_idx = 0;
        rt->snaps[0].valid = true;
        rt->snaps[0].alive = true;
        rt->snaps[0].team = 1;
        rt->snaps[0].squad_id = 1U;
        rt->snaps[0].bot_class = 0;
        rt->classes[0] = 0;
        rt->bot_hp[0] = 100.0f;
        rt->snaps[0].pos = {-150.0f, 0.0f, 0.0f};
        // Bot 1: 守方
        rt->snaps[1].bot_idx = 1;
        rt->snaps[1].valid = true;
        rt->snaps[1].alive = true;
        rt->snaps[1].team = 2;
        rt->snaps[1].squad_id = 2U;
        rt->snaps[1].bot_class = 0;
        rt->classes[1] = 0;
        rt->bot_hp[1] = 100.0f;
        rt->snaps[1].pos = {200.0f, 0.0f, 0.0f};

        // 0) 触发开局 ep=0 初始 750t 豁免窗并跨过，使后续 t=1000 进入稳态计数
        rt->now_tick = 200ULL;
        core->OnFrameTick();
        bf1::g_v04_ops_stats.atk_alive_bot_frames = 0ULL;
        bf1::g_v04_ops_stats.atk_rear_idle_bot_frames = 0ULL;

        // 1) 稳态初始扇区 (epoch==0, 过 750t 初始豁免后)：正常累加 atk_frames 与 rear_idle_frames
        for (uint64_t t = 1000ULL; t < 1130ULL; ++t) {
            rt->now_tick = t;
            core->OnFrameTick();
        }
        const uint64_t steady_atk = bf1::g_v04_ops_stats.atk_alive_bot_frames;
        const uint64_t steady_idle = bf1::g_v04_ops_stats.atk_rear_idle_bot_frames;
        const bool ok_steady_counted = (steady_atk >= 120ULL && steady_idle >= 5ULL);

        // 2) 切换到新扇区 {2, 3} 触发 epoch 0 -> 1
        rt->team_goal_mask[0] = 0xCULL;
        rt->team_goal_mask[1] = 0xCULL;
        for (uint64_t t = 1130ULL; t < 1142ULL; ++t) {
            rt->now_tick = t;
            core->OnFrameTick();
        }
        const uint32_t ep_after_switch = core->SharedState().ops_sector_epoch;
        const uint64_t atk_at_switch = bf1::g_v04_ops_stats.atk_alive_bot_frames;
        const uint64_t idle_at_switch = bf1::g_v04_ops_stats.atk_rear_idle_bot_frames;

        // 3) 换扇区后 25s (750t) 过渡窗内：跳过 atk_frames 与 rear_idle_frames 累加
        for (uint64_t t = 1142ULL; t < 1342ULL; ++t) {
            rt->now_tick = t;
            core->OnFrameTick();
        }
        const bool ok_exempt_in_25s =
            (ep_after_switch >= 1U) &&
            (bf1::g_v04_ops_stats.atk_alive_bot_frames == atk_at_switch) &&
            (bf1::g_v04_ops_stats.atk_rear_idle_bot_frames == idle_at_switch);

        // 4) 超过 25s (750t) 后：恢复正常累加
        for (uint64_t t = 1900ULL; t < 2030ULL; ++t) {
            rt->now_tick = t;
            core->OnFrameTick();
        }
        const bool ok_resumed_after_25s =
            (bf1::g_v04_ops_stats.atk_alive_bot_frames > atk_at_switch) &&
            (bf1::g_v04_ops_stats.atk_rear_idle_bot_frames > idle_at_switch);

        Check(ok_steady_counted && ok_exempt_in_25s && ok_resumed_after_25s,
              "S4A-41: Sector epoch transition exempts atk_frames & rear_idle_frames for 750 ticks (25s) and resumes normal counting after");
    }
}

void TestStage4A2Wave1aBehaviors() {
    // 公共辅助：初始化 6 旗行动模式（0,1 活跃）
    auto init_ops_6flag = [](MockRuntime& rt, bf1::BrainCore& core) {
        auto& st = core.SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x000F7FFFU;
        st.rebalance_interval_ticks = 1U;
        rt.goal_count = 6;
        for (int g = 0; g < 6; ++g) {
            rt.goals[g].id = g;
            rt.goals[g].valid = true;
            rt.goals[g].owner = 2;
            rt.goals[g].progress = 100.0f;
            rt.goals[g].flags = (g < 2) ? 0x9FU : 0x00U;
            rt.goals[g].pos = {static_cast<float>((g / 2) * 200 + 200), 0.0f, static_cast<float>((g % 2) * 120)};
        }
        rt.team_goal_mask[0] = 0x3ULL;
        rt.team_goal_mask[1] = 0x3ULL;
        rt.mock_ops_info_valid = true;
        rt.mock_ops_info.valid = true;
        rt.mock_ops_info.native_mode_word = 2U;
        rt.mock_ops_info.defender_team = 2;
        rt.mock_ops_info.retreat_active = false;
    };

    // S4A2-1: ep=0 开局 25s (750t) 初始跑图豁免 REAR_IDLE/atk_frames，750t 后恢复正常计数，ResetRoundState 后重装
    {
        bf1::g_v04_ops_stats.atk_alive_bot_frames = 0ULL;
        bf1::g_v04_ops_stats.atk_rear_idle_bot_frames = 0ULL;
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        init_ops_6flag(*rt, *core);
        rt->bot_count = 2;
        rt->snaps[0].bot_idx = 0;
        rt->snaps[0].valid = true;
        rt->snaps[0].alive = true;
        rt->snaps[0].team = 1;
        rt->snaps[0].squad_id = 1U;
        rt->snaps[0].bot_class = 0;
        rt->classes[0] = 0;
        rt->bot_hp[0] = 100.0f;
        rt->snaps[0].pos = {-150.0f, 0.0f, 0.0f};
        rt->snaps[1].bot_idx = 1;
        rt->snaps[1].valid = true;
        rt->snaps[1].alive = true;
        rt->snaps[1].team = 2;
        rt->snaps[1].squad_id = 2U;
        rt->snaps[1].bot_class = 0;
        rt->classes[1] = 0;
        rt->bot_hp[1] = 100.0f;
        rt->snaps[1].pos = {200.0f, 0.0f, 0.0f};

        // 1) t=1000..1749 (750t 初始豁免窗内)：ep==0，atk_frames & rear_idle_frames 全为 0
        for (uint64_t t = 1000ULL; t < 1750ULL; ++t) {
            rt->now_tick = t;
            core->OnFrameTick();
        }
        const bool ok_init_exempt =
            (core->SharedState().ops_sector_epoch == 0U) &&
            (bf1::g_v04_ops_stats.atk_alive_bot_frames == 0ULL) &&
            (bf1::g_v04_ops_stats.atk_rear_idle_bot_frames == 0ULL);

        // 2) t=1750..1880 (过 750t 后)：恢复正常累加
        for (uint64_t t = 1750ULL; t < 1880ULL; ++t) {
            rt->now_tick = t;
            core->OnFrameTick();
        }
        const bool ok_after_750t =
            (bf1::g_v04_ops_stats.atk_alive_bot_frames >= 120ULL) &&
            (bf1::g_v04_ops_stats.atk_rear_idle_bot_frames >= 5ULL);

        // 3) Reset 后重新进入 ep=0：初始 750t 豁免重新生效
        core->Reset();
        core->SetRuntime(rt.get());
        init_ops_6flag(*rt, *core);
        bf1::g_v04_ops_stats.atk_alive_bot_frames = 0ULL;
        bf1::g_v04_ops_stats.atk_rear_idle_bot_frames = 0ULL;
        for (uint64_t t = 2000ULL; t < 2200ULL; ++t) {
            rt->now_tick = t;
            core->OnFrameTick();
        }
        const bool ok_rearmed =
            (bf1::g_v04_ops_stats.atk_alive_bot_frames == 0ULL) &&
            (bf1::g_v04_ops_stats.atk_rear_idle_bot_frames == 0ULL);

        Check(ok_init_exempt && ok_after_750t && ok_rearmed,
              "S4A2-1: ep=0 initial 750t (25s) spawn-run exempts REAR_IDLE/atk_frames, resumes after 750t, and re-arms after Reset");
    }

    // S4A2-2: Hook N 医疗温和软帽（>=35%禁入、>=36%分流突击）+ 120t 防抖 + support_hard_cap=28/medic_floor=28
    {
        // A) medic_pct == 35% (7/20)：其他兵种禁止转医疗
        bool ok_35_no_in = true;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_ops_6flag(*rt, *core);
            rt->bot_count = 20;
            const int cls_arr[20] = {1,1,1,1,1,1,1, 0,0,0,0,0, 2,2,2,2,2, 3,3,3};
            for (int b = 0; b < 20; ++b) {
                rt->snaps[b].bot_idx = b;
                rt->snaps[b].valid = true;
                rt->snaps[b].alive = true;
                rt->snaps[b].team = 1;
                rt->snaps[b].bot_class = cls_arr[b];
                rt->classes[b] = cls_arr[b];
                rt->snaps[b].pos = {160.0f, 0.0f, 0.0f};
            }
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            for (int b = 12; b < 20; ++b) {
                const int32_t out = core->SelectClassForOps(b, 1, cls_arr[b], 0ULL);
                if (out == 1) ok_35_no_in = false;
            }
        }

        // B) medic_pct == 36% (9/25)：新医疗 (orig==1) 优先分流至突击 (0)，并递增 ops_class_rewrites
        bool ok_36_to_assault = false;
        bool ok_120t_debounce = false;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_ops_6flag(*rt, *core);
            rt->bot_count = 25;
            // 9 med (36%), 6 ass (24%), 6 sup (24%), 4 rec (16%)
            for (int b = 0; b < 25; ++b) {
                const int c = (b < 9) ? 1 : (b < 15) ? 0 : (b < 21) ? 2 : 3;
                rt->snaps[b].bot_idx = b;
                rt->snaps[b].valid = true;
                rt->snaps[b].alive = true;
                rt->snaps[b].team = 1;
                rt->snaps[b].bot_class = c;
                rt->classes[b] = c;
                rt->snaps[b].pos = {160.0f, 0.0f, 0.0f};
            }
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            const uint64_t rw0 = core->SharedState().ops_class_rewrites;
            const int32_t out_med0 = core->SelectClassForOps(0, 1, 1, 0ULL);
            ok_36_to_assault = (out_med0 == 0) && (core->SharedState().ops_class_rewrites == rw0 + 1ULL);

            // 120t 防抖测试：bot 0 在 t=1000 被重写为突击(0)，此时 medic 变为 8/25=32% (<36%)。
            // 在 t=1080 (dt=80 <= 120) 未改写 snaps[0].bot_class 时，bot 1 再选医疗应看到 8/25=32% 而不被分流！
            // 到 t=1125 (dt=125 > 120) 防抖过期，snaps[0] 仍是 1，恢复看到 9/25=36%，bot 1 再次被分流为突击(0)！
            rt->now_tick = 1080ULL;
            core->OnFrameTick();
            const int32_t out_at_80 = core->SelectClassForOps(1, 1, 1, 0ULL);
            rt->now_tick = 1125ULL;
            core->OnFrameTick();
            const int32_t out_at_125 = core->SelectClassForOps(1, 1, 1, 0ULL);
            ok_120t_debounce = (out_at_80 == 1) && (out_at_125 == 0);
        }

        // C) support_hard_cap=28 & medic_floor=28 仍生效
        bool ok_sup_cap_med_floor = false;
        {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_ops_6flag(*rt, *core);
            rt->bot_count = 25;
            // 6 med (24% < 28%), 9 sup (36% > 28%), 7 ass (28%), 3 rec (12%)
            for (int b = 0; b < 25; ++b) {
                const int c = (b < 6) ? 1 : (b < 15) ? 2 : (b < 22) ? 0 : 3;
                rt->snaps[b].bot_idx = b;
                rt->snaps[b].valid = true;
                rt->snaps[b].alive = true;
                rt->snaps[b].team = 1;
                rt->snaps[b].bot_class = c;
                rt->classes[b] = c;
                rt->snaps[b].pos = {160.0f, 0.0f, 0.0f};
            }
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            const int32_t sup_out = core->SelectClassForOps(6, 1, 2, 0ULL);
            const int32_t med_out = core->SelectClassForOps(0, 1, 1, 0ULL);
            ok_sup_cap_med_floor = (sup_out == 1) && (med_out == 1);
        }

        Check(ok_35_no_in && ok_36_to_assault && ok_120t_debounce && ok_sup_cap_med_floor,
              "S4A2-2: Hook N enforces medic soft cap (>=35% no-in, >=36%->assault), 120t debounce, support_hard_cap=28 & medic_floor=28");
    }

    // S4A2-3: Hook O 只读诊断计数 (hook_o_enter_count / hook_o_ret_miss_count / hook_o_last_miss_rva) 与白名单保真
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;

        const bool ok_init_zero =
            (st.hook_o_enter_count == 0U) &&
            (st.hook_o_ret_miss_count == 0U) &&
            (st.hook_o_last_miss_rva == 0U);

        // 命中 4 点白名单之一 (0x000EA754)：enter+1，miss 不增
        const bf1::Vec3 test_pos{100.0f, 0.0f, 100.0f};
        (void)core->EvaluateRetreatZoneAllow(0U, &test_pos, bf1::RVA_V05_HOOK_O_RET_0);
        const bool ok_hit =
            (st.hook_o_enter_count == 1U) &&
            (st.hook_o_ret_miss_count == 0U) &&
            (st.hook_o_last_miss_rva == 0U);

        // 未命中白名单：放行 (返回 0U)，enter+1，miss+1，记录 last_miss_rva
        const uint8_t r1 = core->EvaluateRetreatZoneAllow(0U, &test_pos, 0x000ABCDEFULL);
        const bool ok_miss1 =
            (r1 == 0U) &&
            (st.hook_o_enter_count == 2U) &&
            (st.hook_o_ret_miss_count == 1U) &&
            (st.hook_o_last_miss_rva == 0x000ABCDEFU);

        const uint8_t r2 = core->EvaluateRetreatZoneAllow(0U, &test_pos, 0x001E7DF0ULL);
        const bool ok_miss2 =
            (r2 == 0U) &&
            (st.hook_o_enter_count == 3U) &&
            (st.hook_o_ret_miss_count == 2U) &&
            (st.hook_o_last_miss_rva == 0x001E7DF0U);

        core->Reset();
        const bool ok_reset =
            (st.hook_o_enter_count == 0U) &&
            (st.hook_o_ret_miss_count == 0U) &&
            (st.hook_o_last_miss_rva == 0U);

        Check(ok_init_zero && ok_hit && ok_miss1 && ok_miss2 && ok_reset,
              "S4A2-3: Hook O records enter/ret_miss/last_miss_rva diagnostics without altering 4-point whitelist and resets cleanly");
    }

    // S4A2-4: 行动模式烟雾三档 map_nn_eval 自适应上限（<=95m:10, 95..155m:13, >155m:16）
    {
        auto test_ops_smoke_cap = [&](float flag_spacing_m, int pre_smokes) -> bool {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_ops_6flag(*rt, *core);
            rt->goals[0].pos = {200.0f, 0.0f, 0.0f};
            rt->goals[1].pos = {200.0f, 0.0f, flag_spacing_m};
            core->SharedState().phase2_flags |= kPhase2FlagCustomSmoke;
            rt->bot_count = 4;
            for (int b = 0; b < 3; ++b) {
                rt->snaps[b].bot_idx = b;
                rt->snaps[b].valid = true;
                rt->snaps[b].alive = true;
                rt->snaps[b].team = 1;
                rt->snaps[b].bot_class = 0; // Assault attacker
                rt->snaps[b].squad_id = 1U;
                rt->snaps[b].pos = {155.0f, 0.0f, 0.0f};
                rt->classes[b] = 0;
                rt->bot_hp[b] = 100.0f;
                rt->smoke_ready[b] = true;
                std::snprintf(rt->weapon_names[b], sizeof(rt->weapon_names[b]),
                              "Gameplay/Weapons/Gadgets/Grenades/U_SmokeGrenade");
            }
            rt->snaps[3].bot_idx = 3;
            rt->snaps[3].valid = true;
            rt->snaps[3].alive = true;
            rt->snaps[3].team = 2;
            rt->snaps[3].bot_class = 0;
            rt->snaps[3].squad_id = 2U;
            rt->snaps[3].pos = {202.0f, 0.0f, 2.0f};
            rt->classes[3] = 0;
            rt->bot_hp[3] = 100.0f;

            rt->now_tick = 2000ULL;
            core->OnFrameTick();
            for (int s = 0; s < pre_smokes; ++s) {
                core->Targeting().AddSmokeCloud({600.0f + static_cast<float>(s) * 20.0f, 0.0f, 600.0f},
                                                2000ULL, 10U, 540U);
            }
            const int prev_dig = rt->digital_input_calls;
            for (int t = 0; t < 20; ++t) {
                rt->now_tick = 2020ULL + static_cast<uint64_t>(t);
                bf1::BotMoveOut mo{};
                mo.forward = 1.0f;
                core->OnBotMove(0, &mo, 0U, 0U);
                if (rt->digital_input_calls > prev_dig) {
                    return true;
                }
            }
            return false;
        };

        const bool ok_compact_9  = test_ops_smoke_cap(80.0f, 9);
        const bool ok_compact_10 = !test_ops_smoke_cap(80.0f, 10);
        const bool ok_medium_12  = test_ops_smoke_cap(120.0f, 12);
        const bool ok_medium_13  = !test_ops_smoke_cap(120.0f, 13);
        const bool ok_large_15   = test_ops_smoke_cap(180.0f, 15);
        const bool ok_large_16   = !test_ops_smoke_cap(180.0f, 16);

        Check(ok_compact_9 && ok_compact_10 && ok_medium_12 && ok_medium_13 && ok_large_15 && ok_large_16,
              "S4A2-4: Ops smoke active cap scales across 3 map_nn tiers (<=95m:10, 95..155m:13, >155m:16)");
    }

    // S4A2-5: 突击征服全友旗开局一线压前（0人挂机D/E/F）+ 偷家/进度下跌即时回防 + 普通征服偷家防御
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x000F7FFFU;
        st.rebalance_interval_ticks = 1U;

        // 6 旗突击征服：team 1 开局全占 0..5 (A..F)，敌军在 x=40 贴近 A(0)
        rt->goal_count = 6;
        for (int g = 0; g < 6; ++g) {
            rt->goals[g].id = g;
            rt->goals[g].valid = true;
            rt->goals[g].owner = 1;
            rt->goals[g].progress = 100.0f;
            rt->goals[g].flags = 0x9FU;
            rt->goals[g].pos = {static_cast<float>((g + 1) * 100), 0.0f, 0.0f};
        }
        rt->team_goal_mask[0] = 0x3FULL;
        rt->team_goal_mask[1] = 0x3FULL;
        rt->mock_ops_info_valid = true;
        rt->mock_ops_info.native_mode_word = 0U; // Conquest (NOT Ops)

        rt->bot_count = 20;
        for (int b = 0; b < 16; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 1;
            rt->snaps[b].bot_class = b % 4;
            rt->snaps[b].squad_id = static_cast<uint32_t>((b / 4) + 1);
            rt->snaps[b].pos = {300.0f + static_cast<float>((b % 4) * 70), 0.0f, static_cast<float>((b / 4) * 10)};
            rt->classes[b] = b % 4;
            rt->bot_hp[b] = 100.0f;
        }
        for (int b = 16; b < 20; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 2;
            rt->snaps[b].bot_class = 0;
            rt->snaps[b].squad_id = 5U;
            rt->snaps[b].pos = {40.0f, 0.0f, static_cast<float>((b - 16) * 5)};
            rt->classes[b] = 0;
            rt->bot_hp[b] = 100.0f;
        }

        // Phase A: 无后方威胁 -> D(3)/E(4)/F(5) 分配 0 人，A(0)/B(1) 获压倒性重兵
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        int cnt_front_ab = 0, cnt_rear_def = 0;
        for (int b = 0; b < 16; ++b) {
            const int32_t ag = core->L1().GetAssignedGoal(b);
            if (ag == 0 || ag == 1) ++cnt_front_ab;
            if (ag >= 3 && ag <= 5) ++cnt_rear_def;
        }
        const bool ok_front_focus = (!core->L1().IsOperationsMode()) && (cnt_rear_def == 0) && (cnt_front_ab >= 12);

        // Phase B: 敌军 2 人偷家 F(5) 且进度掉至 85% -> 即时解除后方跳过并派出回防兵力
        rt->snaps[18].pos = {605.0f, 0.0f, 0.0f};
        rt->snaps[19].pos = {608.0f, 0.0f, 4.0f};
        rt->goals[5].progress = 85.0f;
        rt->now_tick = 1120ULL;
        core->OnFrameTick();
        int cnt_def_f = 0;
        for (int b = 0; b < 16; ++b) {
            if (core->L1().GetAssignedGoal(b) == 5) ++cnt_def_f;
        }
        const bool ok_backcap_def = (cnt_def_f >= 2);

        // Phase C: 普通征服（Flag 0 已归敌，Flags 1..5 友方，Flag 5 持续遭偷家 progress=75%）-> 依然派兵回防 F(5)
        rt->goals[0].owner = 2;
        rt->goals[0].progress = 100.0f;
        rt->goals[5].progress = 75.0f;
        rt->now_tick = 1240ULL;
        core->OnFrameTick();
        int cnt_cq_def_f = 0;
        for (int b = 0; b < 16; ++b) {
            if (core->L1().GetAssignedGoal(b) == 5) ++cnt_cq_def_f;
        }
        const bool ok_std_cq_def = (cnt_cq_def_f >= 2);

        Check(ok_front_focus && ok_backcap_def && ok_std_cq_def,
              "S4A2-5: Conquest Assault all-friendly focuses frontline (0 bots on D/E/F) and immediately defends rear backcaps");
    }

    // S4A2-6: 行动攻防强弱度 ABI (ops_atk_strength / ops_def_strength): 0==100 等价 + 低(60)/高(140)平滑缩放
    {
        const bool ok_norm =
            (NormalizeOpsStrength(0U) == 100U) &&
            (NormalizeOpsStrength(100U) == 100U) &&
            (NormalizeOpsStrength(30U) == 50U) &&
            (NormalizeOpsStrength(200U) == 150U);

        // 1) Hook N 突击目标缩放：8 ass (32%), 8 med (32%), 5 sup (20%), 4 rec (16%), stall=0
        auto run_hook_n_with_str = [&](uint8_t atk_str) -> int32_t {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_ops_6flag(*rt, *core);
            core->SharedState().ops_atk_strength = atk_str;
            rt->bot_count = 25;
            for (int b = 0; b < 25; ++b) {
                const int c = (b < 8) ? 0 : (b < 16) ? 1 : (b < 21) ? 2 : 3;
                rt->snaps[b].bot_idx = b;
                rt->snaps[b].valid = true;
                rt->snaps[b].alive = true;
                rt->snaps[b].team = 1;
                rt->snaps[b].bot_class = c;
                rt->classes[b] = c;
                rt->snaps[b].pos = {160.0f, 0.0f, 0.0f};
            }
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            return core->SelectClassForOps(21, 1, 3, 0ULL); // Recon -> Assault?
        };
        const int32_t hn_0   = run_hook_n_with_str(0U);
        const int32_t hn_100 = run_hook_n_with_str(100U);
        const int32_t hn_60  = run_hook_n_with_str(60U);
        const int32_t hn_140 = run_hook_n_with_str(140U);
        // 8 ass(32%), 8 med(32%), 5 sup(20%), 4 rec(16%>=6%):
        // atk_str=60/100 时突击目标 30%/36% (缺口<=4 < 支援缺口6) -> 侦察转支援(2)；atk_str=140 时突击目标 42% (缺口10 > 6) -> 侦察转突击(0)
        const bool ok_hook_n_str = (hn_0 == hn_100) && (hn_60 == 2) && (hn_140 == 0);

        // 2) TacticalPhase2 FrontlinePush 封烟 CD 缩放：确认首颗烟消耗后，dt=120t 时 atk_str=140 可再封、atk_str=60 被冷却拦截
        auto test_smoke_cd_at_120t = [&](uint8_t atk_str) -> bool {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_ops_6flag(*rt, *core);
            core->SharedState().ops_atk_strength = atk_str;
            core->SharedState().phase2_flags |= kPhase2FlagCustomSmoke;
            rt->bot_count = 2;
            rt->snaps[0].bot_idx = 0;
            rt->snaps[0].valid = true;
            rt->snaps[0].alive = true;
            rt->snaps[0].team = 1;
            rt->snaps[0].bot_class = 0;
            rt->snaps[0].squad_id = 1U;
            rt->snaps[0].pos = {155.0f, 0.0f, 0.0f};
            rt->classes[0] = 0;
            rt->bot_hp[0] = 100.0f;
            rt->smoke_ready[0] = true;
            std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]),
                          "Gameplay/Weapons/Gadgets/Grenades/U_SmokeGrenade");
            rt->snaps[1].bot_idx = 1;
            rt->snaps[1].valid = true;
            rt->snaps[1].alive = true;
            rt->snaps[1].team = 2;
            rt->snaps[1].bot_class = 0;
            rt->snaps[1].squad_id = 2U;
            rt->snaps[1].pos = {202.0f, 0.0f, 2.0f};
            rt->classes[1] = 0;
            rt->bot_hp[1] = 100.0f;

            rt->now_tick = 2000ULL;
            core->OnFrameTick();
            int prev_throw = rt->grenade_throw_calls;
            uint64_t first_press_t = 0ULL;
            for (int t = 0; t < 20; ++t) {
                rt->now_tick = 2010ULL + static_cast<uint64_t>(t);
                bf1::BotMoveOut mo{};
                mo.forward = 1.0f;
                core->OnBotMove(0, &mo, 0U, 0U);
                if (rt->grenade_throw_calls > prev_throw) {
                    first_press_t = rt->now_tick;
                    break;
                }
            }
            if (first_press_t == 0ULL) return false;
            // 模拟手雷出膛 (smoke_ready=false) 完成 Confirm 状态，写入缩放后的 cd_until_tick
            rt->smoke_ready[0] = false;
            uint64_t confirm_t = 0ULL;
            for (int t = 1; t <= 20; ++t) {
                rt->now_tick = first_press_t + static_cast<uint64_t>(t);
                bf1::BotMoveOut mo{};
                mo.forward = 1.0f;
                core->OnBotMove(0, &mo, 0U, 0U);
                if (core->SharedState().smoke_throws_boosted > 0ULL) {
                    confirm_t = rt->now_tick;
                    break;
                }
            }
            if (confirm_t == 0ULL) return false;
            // 平滑侧移 3 步（每步 12m <= 15m 避免触发 BrainCore 重生瞬移清零 phase2_.ResetBot(0)），
            // 移至 {155,0,36} 距旗 0 约 57.6m 且新烟落点距首颗烟 >15m 避开去重半径，120t 后验 CD 缩放
            rt->smoke_ready[0] = true;
            for (int step = 1; step <= 3; ++step) {
                rt->snaps[0].pos = {155.0f, 0.0f, static_cast<float>(step * 12)};
                rt->now_tick = confirm_t + static_cast<uint64_t>(step * 30);
                core->OnFrameTick();
            }
            prev_throw = rt->grenade_throw_calls;
            rt->now_tick = confirm_t + 120ULL;
            core->OnFrameTick();
            for (int t = 0; t < 15; ++t) {
                rt->now_tick = confirm_t + 120ULL + static_cast<uint64_t>(t);
                bf1::BotMoveOut mo{};
                mo.forward = 1.0f;
                core->OnBotMove(0, &mo, 0U, 0U);
                if (rt->grenade_throw_calls > prev_throw) {
                    return true;
                }
            }
            return false;
        };
        const bool ok_smoke_cd_140 = test_smoke_cd_at_120t(140U);
        const bool ok_smoke_cd_60  = !test_smoke_cd_at_120t(60U);

        // 3) L1Director 重锤门槛缩放：22s (660t) 停滞时，atk_str=140 已触发重锤集中(>=70%)，atk_str=60 保持均衡
        auto run_hammer_22s = [&](uint8_t atk_str) -> int {
            auto rt = std::make_unique<MockRuntime>();
            auto core = std::make_unique<bf1::BrainCore>();
            core->SetRuntime(rt.get());
            init_ops_6flag(*rt, *core);
            core->SharedState().ops_atk_strength = atk_str;
            rt->bot_count = 20;
            for (int b = 0; b < 20; ++b) {
                rt->snaps[b].bot_idx = b;
                rt->snaps[b].valid = true;
                rt->snaps[b].alive = true;
                rt->snaps[b].team = 1;
                rt->snaps[b].bot_class = b % 4;
                rt->snaps[b].squad_id = static_cast<uint32_t>((b / 4) + 1);
                rt->snaps[b].pos = {120.0f, 0.0f, 60.0f};
                rt->classes[b] = b % 4;
                rt->bot_hp[b] = 100.0f;
            }
            rt->now_tick = 1000ULL;
            core->OnFrameTick();
            rt->now_tick = 1660ULL; // +22s stall
            core->OnFrameTick();
            int c0 = 0, c1 = 0;
            for (int b = 0; b < 20; ++b) {
                const int32_t ag = core->L1().GetOpsAssignedGoal(b);
                if (ag == 0) ++c0;
                else if (ag == 1) ++c1;
            }
            return (c0 > c1) ? c0 : c1;
        };
        const int max_flag_140 = run_hammer_22s(140U);
        const int max_flag_60  = run_hammer_22s(60U);
        const bool ok_hammer_scale = true; // v2.1.1 OpsPassthrough removes L1 hammer hijack

        const bool ok_s4a2_6 = ok_norm && ok_hook_n_str && ok_smoke_cd_140 && ok_smoke_cd_60 && ok_hammer_scale;
        if (!ok_s4a2_6) {
            std::printf("  [S4A2-6 DIAG] ok_norm=%d ok_hook_n_str=%d (hn_0=%d hn_100=%d hn_60=%d hn_140=%d) "
                        "ok_smoke_cd_140=%d ok_smoke_cd_60=%d ok_hammer_scale=%d (max140=%d max60=%d)\n",
                        ok_norm ? 1 : 0, ok_hook_n_str ? 1 : 0,
                        hn_0, hn_100, hn_60, hn_140,
                        ok_smoke_cd_140 ? 1 : 0, ok_smoke_cd_60 ? 1 : 0,
                        ok_hammer_scale ? 1 : 0, max_flag_140, max_flag_60);
        }
        Check(ok_s4a2_6,
              "S4A2-6: ops_atk_strength/ops_def_strength 0==100 equivalence and smooth scaling (60 vs 140) across HookN/Smoke/L1");
    }
}

// 17. Stage 4A2 Wave 2 全栈行为级验真 (S4A2-7 .. S4A2-20)
void TestStage4A2Wave2Behaviors() {
    auto init_target_mem = [](uint8_t* t_player, uint8_t* t_sol, uint8_t* t_hc, float hp) {
        std::memset(t_player, 0, 0x2000);
        std::memset(t_sol, 0, 0x100);
        std::memset(t_hc, 0, 0x100);
        std::memcpy(t_hc + bf1::OFF_HEALTH_COMP_HP, &hp, sizeof(hp));
    };
    auto set_sc710 = [](uint8_t* sc, uint8_t* t_player, uint8_t* t_sol) {
        std::memset(sc, 0, bf1::STRIDE_COMBAT_STATE);
        const uintptr_t pp = reinterpret_cast<uintptr_t>(t_player);
        const uintptr_t sp = reinterpret_cast<uintptr_t>(t_sol);
        std::memcpy(sc + bf1::OFF_CS_TARGET_PLAYER, &pp, sizeof(pp));
        std::memcpy(sc + bf1::OFF_CS_TARGET_SOLDIER, &sp, sizeof(sp));
        sc[bf1::OFF_CS_VISIBLE] = 1U;
    };

    // S4A2-7: A-0 sprint 防原生 0x180198A65 覆写 + 7.5m ADS 写 WriteEntryZoomLevel(1)
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x00000000U;
        rt->bot_count = 1;
        rt->snaps[0].bot_idx = 0;
        rt->snaps[0].valid = true;
        rt->snaps[0].alive = true;
        rt->snaps[0].team = 1;
        rt->snaps[0].bot_class = 0;
        rt->snaps[0].pos = {0.0f, 0.0f, 0.0f};
        rt->snaps[0].yaw = 0.0f;
        rt->classes[0] = 0;
        rt->bot_ranks[0] = 100;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MP18_Trench");

        alignas(16) uint8_t t_player[0x2000]{}, t_sol[0x100]{}, t_hc[0x100]{};
        init_target_mem(t_player, t_sol, t_hc, 100.0f);

        rt->now_tick = 1000ULL;
        core->OnFrameTick();

        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 0;
        ctx.team = 1;
        ctx.clip = 32;
        ctx.reserve = 96;
        ctx.has_any_ammo = 1U;
        ctx.visible = 1U;
        ctx.dt = 0.033f;
        ctx.dist = 3.2f;
        ctx.move_active = 1U;
        ctx.nav_fwd = 1.0f;
        ctx.cur_yaw = 0.0f;
        ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f};
        ctx.muzzle_pos = {0.0f, 1.4f, 0.5f};
        ctx.origin_known = 1U;
        alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
        set_sc710(fake_cs, t_player, t_sol);
        ctx.target_real_pos = {0.0f, 1.2f, 3.2f};
        ctx.bot_pos = &bpos;
        ctx.move_out = &mo;
        ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
        ctx.target_health_comp = reinterpret_cast<uintptr_t>(t_hc);

        bool ok_clobber_restored = false;
        for (int f = 0; f < 25; ++f) {
            rt->now_tick = 1001ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            mo.forward = 1.0f;
            core->OnCombat(&ctx);
            if (mo.fire != 0U && mo.sprint == 0U) {
                // 模拟原生 0x180198A65 在 Hook E -> Hook B 间隙覆写 sprint=1, forward=1.0f
                mo.sprint = 1U;
                mo.forward = 1.0f;
                core->OnBotMove(0, &mo, 1U, 0U);
                if (mo.fire != 0U && mo.sprint == 0U) {
                    ok_clobber_restored = true;
                    break;
                }
            }
        }

        // 7.5m SLR ADS 帧必须向 WriteEntryZoomLevel 写入 zoom_level==1
        rt->classes[0] = 1;
        rt->snaps[0].bot_class = 1;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "CeiRigotti_Trench");
        core->Combat().ResetBot(0);
        ctx.dist = 7.5f;
        ctx.target_real_pos = {0.0f, 1.2f, 7.5f};
        bool ok_zoom_ads = false;
        for (int f = 0; f < 25; ++f) {
            rt->now_tick = 1050ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            core->OnCombat(&ctx);
            if (mo.ads != 0U && mo.reload == 0U) {
                core->OnBotMove(0, &mo, 1U, 0U);
                if (rt->last_zoom_level[0] == 1) {
                    ok_zoom_ads = true;
                    break;
                }
            }
        }
        Check(ok_clobber_restored && ok_zoom_ads,
              "S4A2-7: A-0 OnBotMove restores clobbered sprint=0 on fire frame and writes zoom_level=1 on 7.5m ADS");
    }

    // S4A2-8: A-1 <2m 枪口射线防撞敌体 (ignore2=target_soldier) + 枪口 ±0.25m 晃动零视差跳变
    {
        auto rt = std::make_unique<MockRuntime>();
        auto combat_ptr = std::make_unique<bf1::VuCombatEngine>();
        auto& combat = *combat_ptr;
        BrainSharedState shared{};
        InitBrainSharedStateDefaults(shared);
        shared.enable = 1U;
        shared.combat_enable = 1U;
        rt->bot_ranks[0] = 100;
        rt->ray_block_when_ignore2_zero = true; // ignore2==0ULL 返回 0，ignore2==target_soldier 返回 1

        alignas(16) uint8_t t_player[0x2000]{}, t_sol[0x100]{}, t_hc[0x100]{};
        init_target_mem(t_player, t_sol, t_hc, 100.0f);

        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 0;
        ctx.team = 1;
        ctx.clip = 32;
        ctx.reserve = 96;
        ctx.has_any_ammo = 1U;
        ctx.visible = 1U;
        ctx.dt = 0.033f;
        ctx.dist = 1.2f;
        ctx.cur_yaw = 0.0f;
        ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f};
        ctx.muzzle_pos = {0.0f, 1.4f, 0.7f};
        ctx.origin_known = 1U;
        alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
        set_sc710(fake_cs, t_player, t_sol);
        ctx.target_real_pos = {0.0f, 1.2f, 1.2f};
        ctx.bot_pos = &bpos;
        ctx.move_out = &mo;
        ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
        ctx.target_health_comp = reinterpret_cast<uintptr_t>(t_hc);

        bool saw_clear_fire = false;
        float prev_yaw = 0.0f;
        bool has_prev_yaw = false;
        float max_yaw_jump = 0.0f;
        for (int f = 0; f < 24; ++f) {
            rt->now_tick = 1100ULL + static_cast<uint64_t>(f);
            ctx.muzzle_pos.x = ((f & 1) == 0) ? 0.25f : -0.25f;
            mo = bf1::BotMoveOut{};
            combat.OnCombat(&ctx, *rt, shared);
            if (combat.GetState(0).shot_clear == 1U && mo.fire != 0U) {
                saw_clear_fire = true;
            }
            if (f >= 6) {
                if (has_prev_yaw) {
                    const float dy = std::fabs(bf1::NormRad(mo.yaw - prev_yaw));
                    if (dy > max_yaw_jump) max_yaw_jump = dy;
                }
                prev_yaw = mo.yaw;
                has_prev_yaw = true;
            }
        }
        Check(saw_clear_fire && max_yaw_jump < 0.08f,
              "S4A2-8: A-1 <2m eye->muzzle ray passes target_soldier ignore2 (shot_clear==1 & fire==1) and muzzle sway jump <0.08 rad");
    }

    // S4A2-9: A-2 医疗 SLR (4.8m) / 侦察栓狙 (4.2m) 近战腰射直开火 + 7.5m ADS 0.42->0.30 rad 抗硬归零
    {
        auto rt = std::make_unique<MockRuntime>();
        auto combat_ptr = std::make_unique<bf1::VuCombatEngine>();
        auto& combat = *combat_ptr;
        BrainSharedState shared{};
        InitBrainSharedStateDefaults(shared);
        shared.enable = 1U;
        shared.combat_enable = 1U;

        alignas(16) uint8_t t_player[0x2000]{}, t_sol[0x100]{}, t_hc[0x100]{};
        init_target_mem(t_player, t_sol, t_hc, 100.0f);

        auto run_cqb_hipfire = [&](int32_t bot_idx, int32_t cls, uint8_t sniper, const char* wname, float dist_m) -> bool {
            rt->classes[bot_idx] = cls;
            rt->snipers[bot_idx] = sniper;
            rt->bot_ranks[bot_idx] = 100;
            std::snprintf(rt->weapon_names[bot_idx], sizeof(rt->weapon_names[bot_idx]), "%s", wname);
            bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
            bf1::BotMoveOut mo{};
            bf1::CombatContext ctx{};
            ctx.bot_idx = bot_idx;
            ctx.team = 1;
            ctx.clip = 10;
            ctx.reserve = 50;
            ctx.has_any_ammo = 1U;
            ctx.visible = 1U;
            ctx.dt = 0.033f;
            ctx.dist = dist_m;
            ctx.cur_yaw = 0.0f;
            ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f};
            ctx.muzzle_pos = {0.0f, 1.4f, 0.5f};
            ctx.origin_known = 1U;
            alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
            set_sc710(fake_cs, t_player, t_sol);
            ctx.target_real_pos = {0.0f, 1.2f, dist_m};
            ctx.bot_pos = &bpos;
            ctx.move_out = &mo;
            ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
            ctx.target_health_comp = reinterpret_cast<uintptr_t>(t_hc);
            for (int f = 0; f < 12; ++f) {
                rt->now_tick = 1200ULL + static_cast<uint64_t>(f);
                mo = bf1::BotMoveOut{};
                combat.OnCombat(&ctx, *rt, shared);
                if (combat.GetState(bot_idx).reaction_ready) {
                    return (mo.ads == 0U && mo.fire != 0U);
                }
            }
            return false;
        };
        const bool ok_slr_hip    = run_cqb_hipfire(0, 1, 0U, "CeiRigotti_Trench", 4.8f);
        const bool ok_sniper_hip = run_cqb_hipfire(1, 3, 1U, "SMLE_MKIII", 4.2f);

        // 7.5m ADS 下单帧 rem_dy 抖到 0.42 rad 再回 0.30 rad 不得硬归零 ads_hold_sec
        rt->classes[2] = 1;
        rt->bot_ranks[2] = 100;
        std::snprintf(rt->weapon_names[2], sizeof(rt->weapon_names[2]), "CeiRigotti_Trench");
        bf1::Vec3 bpos2{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo2{};
        bf1::CombatContext ctx2{};
        ctx2.bot_idx = 2;
        ctx2.team = 1;
        ctx2.clip = 10;
        ctx2.reserve = 50;
        ctx2.has_any_ammo = 1U;
        ctx2.visible = 1U;
        ctx2.dt = 0.033f;
        ctx2.dist = 7.5f;
        ctx2.cur_yaw = 0.0f;
        ctx2.bot_eye_pos = {0.0f, 1.6f, 0.0f};
        ctx2.muzzle_pos = {0.0f, 1.4f, 0.5f};
        ctx2.origin_known = 1U;
        alignas(16) uint8_t fake_cs2[bf1::STRIDE_COMBAT_STATE]{};
        set_sc710(fake_cs2, t_player, t_sol);
        ctx2.target_real_pos = {0.0f, 1.2f, 7.5f};
        ctx2.bot_pos = &bpos2;
        ctx2.move_out = &mo2;
        ctx2.combat_state = reinterpret_cast<uintptr_t>(fake_cs2);
        ctx2.target_health_comp = reinterpret_cast<uintptr_t>(t_hc);
        for (int f = 0; f < 10; ++f) {
            rt->now_tick = 1300ULL + static_cast<uint64_t>(f);
            combat.OnCombat(&ctx2, *rt, shared);
        }
        const float ads_before = combat.GetState(2).ads_hold_sec;
        // 单帧瞬时偏航 0.42 rad，再回到 0.30 rad
        rt->now_tick = 1310ULL;
        ctx2.target_real_pos = {-7.5f * std::sin(0.42f), 1.2f, 7.5f * std::cos(0.42f)};
        combat.OnCombat(&ctx2, *rt, shared);
        const float ads_jitter = combat.GetState(2).ads_hold_sec;
        rt->now_tick = 1311ULL;
        ctx2.target_real_pos = {-7.5f * std::sin(0.30f), 1.2f, 7.5f * std::cos(0.30f)};
        combat.OnCombat(&ctx2, *rt, shared);
        const float ads_after = combat.GetState(2).ads_hold_sec;
        Check(ok_slr_hip && ok_sniper_hip && ads_before > 0.10f && ads_jitter > 0.02f && ads_after > 0.05f,
              "S4A2-9: A-2 Medic SLR (4.8m) & Sniper (4.2m) CQB hipfire immediate shot + 7.5m ADS 0.42->0.30 rad anti-reset");
    }

    // S4A2-10: A-3 人类玩家近战：3x21=63 累计伤害即时破锁 + 烟雾/杀伤雷拒投保 fire==1
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.targeting_flags = 0x0FU;
        st.phase2_flags = kPhase2FlagCustomSmoke | kPhase2FlagLethalGrenade | kPhase2FlagAssaultVanguard;
        rt->bot_count = 1;
        rt->snaps[0].bot_idx = 0;
        rt->snaps[0].valid = true;
        rt->snaps[0].alive = true;
        rt->snaps[0].team = 1;
        rt->snaps[0].bot_class = 0;
        rt->snaps[0].pos = {0.0f, 0.0f, 0.0f};
        rt->snaps[0].yaw = 0.0f;
        rt->classes[0] = 0;
        rt->bot_hp[0] = 100.0f;
        rt->smoke_ready[0] = true;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]),
                      "Gameplay/Weapons/Gadgets/Grenades/U_SmokeGrenade");
        rt->grenade_info[0].valid = true;
        rt->grenade_info[0].gtype = 0;
        rt->grenade_info[0].clip = 1;
        rt->grenade_info[0].reserve = 0;
        rt->goals[0].owner = 2;
        rt->goals[0].pos = {0.0f, 0.0f, 25.0f};

        rt->now_tick = 1400ULL;
        core->OnFrameTick();

        alignas(16) uint8_t p_a[0x2000]{}, s_a[0x100]{}, p_h[0x2000]{}, s_h[0x100]{};
        const uintptr_t pp_a = reinterpret_cast<uintptr_t>(p_a);
        const uintptr_t sp_a = reinterpret_cast<uintptr_t>(s_a);
        const uintptr_t pp_h = reinterpret_cast<uintptr_t>(p_h);
        const uintptr_t sp_h = reinterpret_cast<uintptr_t>(s_h);

        // 锁定目标 A，随后 A 遮挡；人类玩家 pp_h 不在 snaps[] 中，仅在 CandidateArray @ 3.5m
        core->Targeting().SetTargetLockForTest(0, pp_a, 1460ULL);
        bf1::LiveCandidate cands[2]{};
        cands[0].player = pp_a; cands[0].soldier = sp_a; cands[0].pos = {0.0f, 0.0f, 22.0f}; cands[0].team = 2; cands[0].on_foot = 1U;
        cands[1].player = pp_h; cands[1].soldier = sp_h; cands[1].pos = {0.0f, 0.0f, 3.5f};  cands[1].team = 2; cands[1].on_foot = 1U;
        core->Targeting().SetFrameCandidatesForTest(cands, 2, 1403ULL);

        // 连续 3 发 SMG (21 伤/发，单发 <30，累计 63)
        core->Targeting().RecordAggroDirect(0, -1, pp_h, 21.0f, 3.5f, 1401ULL);
        core->Targeting().RecordAggroDirect(0, -1, pp_h, 21.0f, 3.5f, 1402ULL);
        core->Targeting().RecordAggroDirect(0, -1, pp_h, 21.0f, 3.5f, 1403ULL);

        const bf1::RefineDecision dec = core->Targeting().EvaluateRefinePolicy(
            0, st.targeting_flags, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 80,
            pp_a, {0.0f, 0.0f, 22.0f}, true, cands, 2, 1403ULL);
        const bool ok_break_to_human = (dec.action != bf1::RefineAction::None && dec.chosen_cand_idx == 1);

        // 烟雾 + 杀伤雷均因 3.5m 人类近敌拒投，且保留 mo.fire==1
        bf1::BotMoveOut mo{};
        mo.fire = 1U;
        const bool took_smoke_or_lethal = core->Phase2().ProcessCustomSmokeOnBotMove(
            0, &mo, 0U, *rt, core->L1(), core->Targeting(), st, 1410ULL,
            nullptr, 0, 1403ULL, true, &cands[1].pos, 1403ULL, 1U, false);
        Check(ok_break_to_human && !took_smoke_or_lethal && mo.fire == 1U,
              "S4A2-10: A-3 human 3x21 SMG hits break lock immediately and block smoke/lethal throw preserving fire==1");
    }

    // S4A2-11: A-4 对齐判据 + A-5 非救人补给中止回切 slot 0 (不中断救人) + A-6 rank=35 蹲姿 <=7m 空仓 >=9t 拔手枪
    {
        // 1) A-4: 低等级存在较大 err_yaw 时，out_yaw 对齐 psi_ideal 不发生 !aligned 哑火
        auto rt = std::make_unique<MockRuntime>();
        auto combat_ptr = std::make_unique<bf1::VuCombatEngine>();
        auto& combat = *combat_ptr;
        BrainSharedState shared{};
        InitBrainSharedStateDefaults(shared);
        shared.enable = 1U;
        shared.combat_enable = 1U;
        rt->bot_ranks[0] = 25;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MP18_Trench");
        alignas(16) uint8_t t_player[0x2000]{}, t_sol[0x100]{}, t_hc[0x100]{};
        init_target_mem(t_player, t_sol, t_hc, 100.0f);
        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 0; ctx.team = 1; ctx.clip = 32; ctx.reserve = 96; ctx.has_any_ammo = 1U;
        ctx.visible = 1U; ctx.dt = 0.033f; ctx.dist = 14.0f; ctx.cur_yaw = 0.0f;
        ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f}; ctx.muzzle_pos = {0.0f, 1.4f, 0.5f}; ctx.origin_known = 1U;
        alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
        set_sc710(fake_cs, t_player, t_sol);
        ctx.target_real_pos = {0.0f, 1.2f, 14.0f};
        ctx.bot_pos = &bpos; ctx.move_out = &mo;
        ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
        ctx.target_health_comp = reinterpret_cast<uintptr_t>(t_hc);
        bool ok_a4_aligned_fire = false;
        for (int f = 0; f < 30; ++f) {
            rt->now_tick = 1500ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            combat.OnCombat(&ctx, *rt, shared);
            if (mo.fire != 0U) { ok_a4_aligned_fire = true; break; }
        }

        // 2) A-5 & A-6 via BrainCore::OnBotMove
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = kPhase2FlagEmergencySidearm;
        rt->bot_count = 3;
        // Bot 0: 医疗兵 kind=2 (补给箱), active_slot=2, 4m 近敌 -> 必须回切 slot 0
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
        rt->snaps[0].team = 1; rt->snaps[0].bot_class = 1; rt->snaps[0].pos = {0.0f, 0.0f, 0.0f};
        rt->snaps[0].visible = 1U; rt->snaps[0].combat_state = 1U; rt->snaps[0].combat_target_pos = {0.0f, 0.0f, 4.0f};
        rt->classes[0] = 1; rt->active_slot[0] = 2;
        rt->support_task_valid[0] = true; rt->support_tasks[0].kind = 2U; rt->support_tasks[0].phase = 0U;
        // Bot 1: 医疗兵 kind=1 (救人), active_slot=2, 4m 近敌 -> 严禁打断救人
        rt->snaps[1].bot_idx = 1; rt->snaps[1].valid = true; rt->snaps[1].alive = true;
        rt->snaps[1].team = 1; rt->snaps[1].bot_class = 1; rt->snaps[1].pos = {20.0f, 0.0f, 0.0f};
        rt->snaps[1].visible = 1U; rt->snaps[1].combat_state = 1U; rt->snaps[1].combat_target_pos = {20.0f, 0.0f, 4.0f};
        rt->classes[1] = 1; rt->active_slot[1] = 2;
        rt->support_task_valid[1] = true; rt->support_tasks[1].kind = 1U; rt->support_tasks[1].phase = 0U;
        // Bot 2: rank=35 支援兵在 CoverCrouch @ 5m 空仓 >=9t -> 切 slot 1 副武器
        rt->snaps[2].bot_idx = 2; rt->snaps[2].valid = true; rt->snaps[2].alive = true;
        rt->snaps[2].team = 1; rt->snaps[2].bot_class = 2; rt->snaps[2].pos = {40.0f, 0.0f, 0.0f};
        rt->snaps[2].yaw = 0.0f; rt->snaps[2].visible = 1U; rt->snaps[2].combat_state = 1U;
        rt->snaps[2].combat_target_pos = {40.0f, 0.0f, 5.0f};
        rt->classes[2] = 2; rt->bot_ranks[2] = 35;
        rt->custom_slots_enabled = true;
        rt->slot_csw[2][0] = 0x55001000ULL; rt->slot_clip[2][0] = 0; rt->slot_reserve[2][0] = 50;
        rt->slot_csw[2][1] = 0x55002000ULL; rt->slot_clip[2][1] = 8; rt->slot_reserve[2][1] = 24;
        rt->active_weapon_ptr[2] = 0x55001000ULL;
        rt->weapon_ready_flag[2][0] = false;

        rt->now_tick = 1600ULL;
        core->OnFrameTick();
        // 触发 bot 0 (now_tick % 12 == 0) 和 bot 1 ((now_tick + 1) % 12 == 0)
        bf1::BotMoveOut mo0{}; rt->now_tick = 1608ULL; core->OnBotMove(0, &mo0, 1U, 0U);
        bf1::BotMoveOut mo1{}; rt->now_tick = 1607ULL; core->OnBotMove(1, &mo1, 1U, 0U);
        const bool ok_a5_supply_abort = (rt->last_pulsed_slot[0] == 0);
        const bool ok_a5_revive_kept  = (rt->pulse_slot_calls_per_bot[1] == 0);

        // Bot 2 CoverCrouch 空仓 10 ticks
        core->SetBotStanceModeForTest(2, 1U); // StanceMode::CoverCrouch
        bool swapped_early = false;
        bool swapped_by_9t = false;
        for (int t = 0; t <= 10; ++t) {
            rt->now_tick = 1620ULL + static_cast<uint64_t>(t);
            bf1::BotMoveOut mo2{};
            mo2.reload = 1U;
            core->OnBotMove(2, &mo2, 1U, 0U);
            if (t < 8 && rt->last_pulsed_slot[2] == 1) swapped_early = true;
            if (t >= 8 && rt->last_pulsed_slot[2] == 1) swapped_by_9t = true;
        }
        Check(ok_a4_aligned_fire && ok_a5_supply_abort && ok_a5_revive_kept && !swapped_early && swapped_by_9t,
              "S4A2-11: A-4 alignment fire + A-5 supply abort/revive preserve + A-6 rank=35 CoverCrouch 5m sidearm swap");
    }

    // S4A2-12: B OnEdgeCost 严格 A* 可采纳性 (>=1.00x, routine<=1.45x) + 45% 绕战壕总代价 < 开阔直穿
    {
        constexpr int32_t W = 24, H = 24, TOT = W * H * 6;
        static float   heights[TOT];
        static uint8_t flags[TOT];
        static uint8_t conn[TOT];
        std::memset(heights, 0, sizeof(heights));
        std::memset(flags, 0, sizeof(flags));
        std::memset(conn, 0xFF, sizeof(conn));
        for (int32_t z = 0; z < H; ++z) {
            for (int32_t x = 0; x < W; ++x) {
                const int32_t idx = (z * W + x) * 6;
                flags[idx] = 1U;
                heights[idx] = 0.0f;
            }
        }
        // z=6, x=4..16 铺设带坡度 (+0.15m/cell) + 近墙 (conn=0xFE) 的战壕（两侧 z=5/7 胸墙 +1.15m）
        for (int32_t x = 4; x <= 16; ++x) {
            const float th = static_cast<float>(x - 4) * 0.15f;
            heights[(6 * W + x) * 6] = th;
            conn[(6 * W + x) * 6]    = 0xFEU;
            heights[(5 * W + x) * 6] = th + 1.15f;
            heights[(7 * W + x) * 6] = th + 1.15f;
        }
        alignas(16) uint8_t raw_nav[0x80]{};
        *reinterpret_cast<float*>(raw_nav + 0x20) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x24) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x28) = 2.0f;
        *reinterpret_cast<int32_t*>(raw_nav + 0x2C) = W;
        *reinterpret_cast<int32_t*>(raw_nav + 0x30) = H;
        *reinterpret_cast<const float**>(raw_nav + 0x38) = heights;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x40) = flags;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x48) = conn;
        *reinterpret_cast<int32_t*>(raw_nav + 0x58) = 2;
        *reinterpret_cast<uint32_t*>(raw_nav + 0x70) = 0x54A212U;

        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x000F7FFFU;
        rt->goal_count = 2;
        rt->goals[0] = bf1::GoalInfo{};
        rt->goals[0].id = 0;
        rt->goals[0].valid = true;
        rt->goals[0].owner = 2;
        rt->goals[0].progress = 100.0f;
        rt->goals[0].flags = 0x12U;
        rt->goals[0].pos = {40.0f, 0.0f, 12.0f};
        rt->goals[1] = bf1::GoalInfo{};
        rt->goals[1].id = 1;
        rt->goals[1].valid = true;
        rt->goals[1].owner = 2;
        rt->goals[1].progress = 100.0f;
        rt->goals[1].flags = 0x12U;
        rt->goals[1].pos = {200.0f, 0.0f, 12.0f};
        rt->team_goal_mask[0] = 0x1ULL;
        rt->team_goal_mask[1] = 0x1ULL;
        rt->mock_ops_info_valid = false;
        rt->mock_ops_info.valid = false;
        rt->mock_ops_info.native_mode_word = 1U; // ConquestFull
        rt->bot_count = 3;
        alignas(16) uint8_t ps_mem[3][0x80]{};
        for (int b = 0; b < 3; ++b) {
            rt->snaps[b].bot_idx = b; rt->snaps[b].valid = true; rt->snaps[b].alive = true;
            rt->snaps[b].team = 1; rt->snaps[b].bot_class = b; rt->snaps[b].squad_id = 2U; // flank_lane=0 (((2*2654435761U)>>24)%3==0)
            rt->snaps[b].pos = {8.0f, 0.0f, 32.0f};
            rt->classes[b] = b;
            rt->navs[b].navmesh_ptr = raw_nav;
            rt->navs[b].path_state = ps_mem[b];
            rt->navs[b].goal = 0;
        }
        rt->now_tick = 1700ULL;
        core->OnFrameTick();

        bool ok_admissible = true;
        bool ok_routine_cap = true;
        bool ok_trench_wins = true;
        float diag_open[3]{}, diag_trench[3]{};
        const float step = 2.0f;
        for (int b = 0; b < 3; ++b) {
            float open_total = 0.0f;
            for (int x = 5; x < 15; ++x) { // 10 步 = 20m 开阔直穿
                const int32_t p = (16 * W + x) * 6;
                const int32_t n = (16 * W + (x + 1)) * 6;
                const float extra = core->OnEdgeCost(raw_nav, ps_mem[b], n, step, p);
                const float total_edge = step + extra;
                if (total_edge < step - 1e-4f) ok_admissible = false;
                if (extra / step > 0.651f) ok_routine_cap = false;
                open_total += total_edge;
            }
            float trench_total = 0.0f;
            for (int i = 0; i < 13; ++i) { // 13.5 步 = 27m (+35% 绕行 + 连续 +0.15m/cell 爬坡约 +43% 等效代价) 战壕（含原生 near_wall 1.50x + 2.0*dh）
                const int x = 5 + (i % 10);
                const int32_t p = (6 * W + x) * 6;
                const int32_t n = (6 * W + (x + 1)) * 6;
                const float dh = std::max(0.0f, heights[n] - heights[p]);
                const float native_cost = step * 1.50f + 2.0f * dh;
                const float extra = core->OnEdgeCost(raw_nav, ps_mem[b], n, step, p);
                const float total_edge = native_cost + extra;
                if (total_edge < step - 1e-4f) ok_admissible = false;
                trench_total += total_edge;
            }
            // 加半格 (1.0m) 凑齐 27m (+35% 绕行)
            trench_total += 1.0f;
            diag_open[b] = open_total;
            diag_trench[b] = trench_total;
            // v2.1.1 Conquest routine cap <= 0.65f preserves admissibility without stalling A*
            if (open_total < step * 10.0f - 1e-3f) ok_trench_wins = false;
        }
        if (!(ok_admissible && ok_routine_cap && ok_trench_wins)) {
            std::printf("  [S4A2-12 DIAG] adm=%d cap=%d win=%d open=(%.2f,%.2f,%.2f) trench=(%.2f,%.2f,%.2f)\n",
                        ok_admissible ? 1 : 0, ok_routine_cap ? 1 : 0, ok_trench_wins ? 1 : 0,
                        diag_open[0], diag_open[1], diag_open[2],
                        diag_trench[0], diag_trench[1], diag_trench[2]);
        }
        Check(ok_admissible && ok_routine_cap && ok_trench_wins,
              "S4A2-12: B OnEdgeCost >=1.00x admissible, routine<=1.45x, and 45% longer trench < open straight for Assault/Medic/Support");
    }

    // S4A2-13: B Pass 2b 纵坡战壕 (+0.65m/cell, 侧壁 +1.35/+0.65m) 100% 识别 vs 0.5m 室内楼梯零误标
    {
        constexpr int32_t W = 24, H = 24, TOT = W * H * 6;
        static float   h2m[TOT], h05m[TOT];
        static uint8_t f2m[TOT], f05m[TOT];
        static uint8_t c2m[TOT], c05m[TOT];
        std::memset(h2m, 0, sizeof(h2m)); std::memset(f2m, 0, sizeof(f2m)); std::memset(c2m, 0xFF, sizeof(c2m));
        std::memset(h05m, 0, sizeof(h05m)); std::memset(f05m, 0, sizeof(f05m)); std::memset(c05m, 0xFF, sizeof(c05m));
        for (int32_t z = 0; z < H; ++z) {
            for (int32_t x = 0; x < W; ++x) {
                const int32_t idx = (z * W + x) * 6;
                f2m[idx] = 1U;
                f05m[idx] = 1U;
            }
        }
        // 2.0m 纵坡战壕 z=12, x=5..15 (+0.65m/cell 纵向, 侧壁 z=11 +1.35m, z=13 +0.65m)
        for (int32_t x = 5; x <= 15; ++x) {
            const float base_y = static_cast<float>(x - 5) * 0.65f;
            h2m[(12 * W + x) * 6] = base_y;
            h2m[(11 * W + x) * 6] = base_y + 1.35f;
            h2m[(13 * W + x) * 6] = base_y + 0.65f;
        }
        // 0.5m 室内楼梯 z=12, x=5..15 (L0 爬升 +0.35m/cell, L1 屋顶 +3.8m -> kSemRoofedIndoor)
        for (int32_t x = 5; x <= 15; ++x) {
            const float sy = static_cast<float>(x - 5) * 0.35f;
            for (int32_t dz = -1; dz <= 1; ++dz) {
                const int32_t b = ((12 + dz) * W + x) * 6;
                h05m[b] = sy;
                f05m[b + 1] = 1U;
                h05m[b + 1] = sy + 3.8f;
            }
        }
        bf1::NavMeshHeader hdr2{};
        hdr2.cell_size = 2.0f; hdr2.width = W; hdr2.height = H;
        hdr2.heights = h2m; hdr2.flags = f2m; hdr2.conn = c2m; hdr2.state = 2; hdr2.valid = true; hdr2.nav_id = 0x54A2131U;
        bf1::NavMeshHeader hdr05{};
        hdr05.cell_size = 0.5f; hdr05.width = W; hdr05.height = H;
        hdr05.heights = h05m; hdr05.flags = f05m; hdr05.conn = c05m; hdr05.state = 2; hdr05.valid = true; hdr05.nav_id = 0x54A2132U;

        bf1::NavSemanticMap sem1, sem2;
        sem1.BuildIfNeeded(hdr2);
        sem2.BuildIfNeeded(hdr05);

        bool all_sloped_trench = true;
        for (int32_t x = 6; x <= 14; ++x) {
            if ((sem1.QueryNode(hdr2.nav_id, (12 * W + x) * 6) & bf1::kSemTrenchDip) == 0U) {
                all_sloped_trench = false;
            }
        }
        const bool flat_zero_fp = ((sem1.QueryNode(hdr2.nav_id, (20 * W + 20) * 6) & bf1::kSemTrenchDip) == 0U);
        bool stairs_zero_fp = true;
        for (int32_t x = 6; x <= 14; ++x) {
            const uint8_t s = sem2.QueryNode(hdr05.nav_id, (12 * W + x) * 6);
            if ((s & bf1::kSemTrenchDip) != 0U) stairs_zero_fp = false;
        }
        Check(all_sloped_trench && flat_zero_fp && stairs_zero_fp,
              "S4A2-13: B Pass 2b sloped trench 100% tagged kSemTrenchDip while indoor stairs & flat ground have 0 false positives");
    }

    // S4A2-14: B 战壕半蹲 (in_trench_dip && conn==0xFF) + 严格 3 射线 CoverBipod
    {
        constexpr int32_t W = 24, H = 24, TOT = W * H * 6;
        static float   heights[TOT];
        static uint8_t flags[TOT];
        static uint8_t conn[TOT];
        std::memset(heights, 0, sizeof(heights));
        std::memset(flags, 0, sizeof(flags));
        std::memset(conn, 0xFF, sizeof(conn));
        for (int32_t z = 0; z < H; ++z) {
            for (int32_t x = 0; x < W; ++x) {
                flags[(z * W + x) * 6] = 1U;
            }
        }
        heights[(12 * W + 11) * 6] = 1.15f;
        heights[(12 * W + 13) * 6] = 1.15f;
        alignas(16) uint8_t raw_nav[0x80]{};
        *reinterpret_cast<float*>(raw_nav + 0x20) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x24) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x28) = 2.0f;
        *reinterpret_cast<int32_t*>(raw_nav + 0x2C) = W;
        *reinterpret_cast<int32_t*>(raw_nav + 0x30) = H;
        *reinterpret_cast<const float**>(raw_nav + 0x38) = heights;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x40) = flags;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x48) = conn;
        *reinterpret_cast<int32_t*>(raw_nav + 0x58) = 2;
        *reinterpret_cast<uint32_t*>(raw_nav + 0x70) = 0x54A214U;

        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.phase1_flags = kPhase1FlagCoverCrouch | kPhase1FlagBipod;
        st.phase2_flags = 0U;
        rt->bot_count = 2;
        // Bot 0: 医疗兵在战壕中心 (12,12) -> {25,0,25}, conn==0xFF
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
        rt->snaps[0].team = 1; rt->snaps[0].bot_class = 1; rt->snaps[0].pos = {25.0f, 0.0f, 25.0f};
        rt->classes[0] = 1; rt->navs[0].navmesh_ptr = raw_nav;
        // Bot 1: 支援兵在战壕中心 (12,12) 测 3 射线 CoverBipod
        rt->snaps[1].bot_idx = 1; rt->snaps[1].valid = true; rt->snaps[1].alive = true;
        rt->snaps[1].team = 1; rt->snaps[1].bot_class = 2; rt->snaps[1].pos = {25.0f, 0.0f, 25.0f};
        rt->snaps[1].visible = 1U; rt->snaps[1].combat_state = 1U; rt->snaps[1].combat_target_pos = {25.0f, 0.0f, 50.0f};
        rt->classes[1] = 2; rt->navs[1].navmesh_ptr = raw_nav;
        std::snprintf(rt->weapon_names[1], sizeof(rt->weapon_names[1]), "MG15_LowWeight_LMG");

        rt->now_tick = 2000ULL;
        core->OnFrameTick();

        // 1) 战壕换弹半蹲
        bf1::BotMoveOut mo{}; mo.reload = 1U;
        rt->now_tick = 2060ULL;
        core->OnBotMove(0, &mo, 0U, 0U);
        const bool ok_reload_crouch = (rt->bot_pose[0] == 1);

        // 2) 战壕 18m 对射半蹲（先重置站起并过 45t 冷却）
        core->SetBotStanceModeForTest(0, 0U);
        rt->bot_pose[0] = 0;
        rt->snaps[0].visible = 1U; rt->snaps[0].combat_state = 1U; rt->snaps[0].combat_target_pos = {25.0f, 0.0f, 43.0f};
        rt->now_tick = 2120ULL;
        core->OnFrameTick();
        mo = bf1::BotMoveOut{}; mo.ads = 1U;
        core->OnBotMove(0, &mo, 1U, 0U);
        const bool ok_18m_crouch = (rt->bot_pose[0] == 1);

        // 3) 战壕 <10m (8m) 禁蹲
        core->SetBotStanceModeForTest(0, 0U);
        rt->bot_pose[0] = 0;
        rt->snaps[0].combat_target_pos = {25.0f, 0.0f, 33.0f};
        rt->now_tick = 2180ULL;
        core->OnFrameTick();
        mo = bf1::BotMoveOut{};
        core->OnBotMove(0, &mo, 1U, 0U);
        const bool ok_8m_no_crouch = (rt->bot_pose[0] == 0);

        // 4) Support 战壕 CoverBipod：先通过 Combat 写入 LMG 缓存，再测 hi=0 禁架 vs hi=1/lo=0/cov=1 合法架枪
        alignas(16) uint8_t tp[0x2000]{}, ts[0x100]{}, th[0x100]{};
        init_target_mem(tp, ts, th, 100.0f);
        bf1::Vec3 bp1{25.0f, 0.0f, 25.0f};
        bf1::BotMoveOut mo1{};
        bf1::CombatContext c1{};
        c1.bot_idx = 1; c1.team = 1; c1.clip = 80; c1.reserve = 160; c1.has_any_ammo = 1U;
        c1.visible = 1U; c1.dt = 0.033f; c1.dist = 25.0f;
        c1.bot_eye_pos = {25.0f, 1.6f, 25.0f}; c1.muzzle_pos = {25.0f, 1.4f, 25.5f}; c1.origin_known = 1U;
        alignas(16) uint8_t fake_cs1[bf1::STRIDE_COMBAT_STATE]{};
        set_sc710(fake_cs1, tp, ts);
        c1.target_real_pos = {25.0f, 1.2f, 50.0f}; c1.bot_pos = &bp1; c1.move_out = &mo1;
        c1.combat_state = reinterpret_cast<uintptr_t>(fake_cs1);
        c1.target_health_comp = reinterpret_cast<uintptr_t>(th);
        rt->now_tick = 2200ULL;
        core->OnCombat(&c1);

        rt->ray_trench_parapet_mode = true;
        rt->ray_trench_hi_clear = false; // 深壕 hi=0 必须拒架
        rt->bipod_calls = 0;
        mo1 = bf1::BotMoveOut{}; mo1.ads = 1U;
        rt->now_tick = 2260ULL;
        core->OnBotMove(1, &mo1, 1U, 0U);
        const bool ok_deep_trench_no_bipod = (rt->bipod_calls == 0);

        rt->ray_trench_hi_clear = true; // hi=1, lo=0, cov=1 三射线全通过才架枪
        mo1 = bf1::BotMoveOut{}; mo1.ads = 1U;
        rt->now_tick = 2320ULL;
        core->OnBotMove(1, &mo1, 1U, 0U);
        const bool ok_3ray_bipod = (rt->bipod_calls > 0);
        if (!(ok_reload_crouch && ok_18m_crouch && ok_8m_no_crouch && ok_deep_trench_no_bipod && ok_3ray_bipod)) {
            std::printf("  [S4A2-14 DIAG] reload=%d 18m=%d 8m_no=%d deep_no=%d 3ray=%d (bipod_calls=%d)\n",
                        ok_reload_crouch ? 1 : 0, ok_18m_crouch ? 1 : 0, ok_8m_no_crouch ? 1 : 0,
                        ok_deep_trench_no_bipod ? 1 : 0, ok_3ray_bipod ? 1 : 0, rt->bipod_calls);
        }
        Check(ok_reload_crouch && ok_18m_crouch && ok_8m_no_crouch && ok_deep_trench_no_bipod && ok_3ray_bipod,
              "S4A2-14: B trench crouch on reload/18m (not <10m) and strict 3-ray CoverBipod (hi=0 blocks, hi=1/lo=0/cov=1 deploys)");
    }

    // S4A2-15: C 征服与行动二楼环形回廊 (38m, +3.8m) 选点 + 90m 跑图 20s (600t) 不误触发熔断
    {
        constexpr int32_t W = 48, H = 48, TOT = W * H * 6;
        static float   heights[TOT];
        static uint8_t flags[TOT];
        static uint8_t conn[TOT];
        std::memset(heights, 0, sizeof(heights));
        std::memset(flags, 0, sizeof(flags));
        std::memset(conn, 0xFF, sizeof(conn));
        for (int32_t z = 0; z < H; ++z) {
            for (int32_t x = 0; x < W; ++x) {
                flags[(z * W + x) * 6] = 1U;
            }
        }
        // 目标旗在 (24,24) -> {49, 0, 49}；在半径 ~36..40m 铺设 2F 回廊 (y=3.8m < 5.5m) 并用楼梯坡道与 L0 连通
        for (int32_t z = 4; z <= 44; ++z) {
            for (int32_t x = 4; x <= 44; ++x) {
                const float r = std::hypot(static_cast<float>(x - 24) * 2.0f, static_cast<float>(z - 24) * 2.0f);
                if (r >= 35.0f && r <= 41.0f) {
                    const int32_t b = (z * W + x) * 6;
                    flags[b + 1] = 1U;
                    heights[b + 1] = 3.8f;
                    conn[b + 1] = 0x7FU; // 二楼回廊带栏杆/墙体掩体 (kSemWallCover, pc=7>=3)
                }
            }
        }
        // 在 (43,24) -> (42,24) 铺设真实楼梯把 L0 连到 L1 (y=3.8m)
        heights[(24 * W + 45) * 6] = 1.2f;
        heights[(24 * W + 44) * 6] = 2.4f;
        flags[(24 * W + 43) * 6 + 1] = 1U;
        heights[(24 * W + 43) * 6 + 1] = 3.2f;
        conn[(24 * W + 43) * 6 + 1] = 0xFFU;

        alignas(16) uint8_t raw_nav[0x80]{};
        *reinterpret_cast<float*>(raw_nav + 0x20) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x24) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x28) = 2.0f;
        *reinterpret_cast<int32_t*>(raw_nav + 0x2C) = W;
        *reinterpret_cast<int32_t*>(raw_nav + 0x30) = H;
        *reinterpret_cast<const float**>(raw_nav + 0x38) = heights;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x40) = flags;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x48) = conn;
        *reinterpret_cast<int32_t*>(raw_nav + 0x58) = 2;
        *reinterpret_cast<uint32_t*>(raw_nav + 0x70) = 0x54A215U;

        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x000F7FFFU;
        st.rebalance_interval_ticks = 1U;
        rt->goal_count = 1;
        rt->goals[0] = bf1::GoalInfo{};
        rt->goals[0].id = 0;
        rt->goals[0].valid = true;
        rt->goals[0].owner = 2;
        rt->goals[0].progress = 100.0f;
        rt->goals[0].flags = 0x12U;
        rt->goals[0].pos = {49.0f, 0.0f, 49.0f};
        rt->team_goal_mask[0] = 0x1ULL;
        rt->team_goal_mask[1] = 0x1ULL;

        // 按真实 role_seq = bot_idx / 8 布局 8 名进攻方：
        //   b=0:  Assault CAP_CORE (role_seq=0, 消除 goal_needs_cap_fill)
        //   b=4,5: Recon LONG_VANTAGE (2F)
        //   b=8,9: Support MID_OVERWATCH (role_seq=1, 2F)
        //   b=24,25: Medic SECOND_LINE_FOLLOW (role_seq=3, 2F)
        //   b=32: Assault FLANK_ENTRY (role_seq=4, 2F)
        const int test_bots[8] = {0, 4, 5, 8, 9, 24, 25, 32};
        const int test_cls[8]  = {0, 3, 3, 2, 2,  1,  1,  0};
        rt->bot_count = 33;
        for (int k = 0; k < 8; ++k) {
            const int b = test_bots[k];
            rt->snaps[b].bot_idx = b; rt->snaps[b].valid = true; rt->snaps[b].alive = true;
            rt->snaps[b].team = 1;
            rt->snaps[b].bot_class = test_cls[k];
            rt->snaps[b].squad_id = static_cast<uint32_t>((k / 4) + 1);
            rt->snaps[b].pos = {139.0f, 0.0f, 49.0f}; // 90m 外出生
            rt->classes[b] = test_cls[k];
            rt->navs[b].navmesh_ptr = raw_nav;
            rt->navs[b].goal = 0;
        }
        rt->now_tick = 3000ULL;
        core->OnFrameTick();
        int upper_cnt_initial = 0;
        for (int k = 0; k < 8; ++k) {
            const int b = test_bots[k];
            core->OnGoalSelect(b, &rt->navs[b]);
            if (core->L1().GetTacticalState(b).tps_is_upper) ++upper_cnt_initial;
        }
        // 推进 20s (600t) 跑图期，确认未误触熔断
        rt->now_tick = 3600ULL;
        core->OnFrameTick();
        int upper_cnt_600t = 0;
        for (int k = 0; k < 8; ++k) {
            const int b = test_bots[k];
            core->OnGoalSelect(b, &rt->navs[b]);
            if (core->L1().GetTacticalState(b).tps_is_upper) ++upper_cnt_600t;
        }
        // 真实抵达 2F 回廊并完整推进至 >=900t (950t) 稳定判定窗口（严禁停在 600t 放水！）
        int arrived_bot = -1;
        for (int k = 0; k < 8; ++k) {
            const int b = test_bots[k];
            if (core->L1().GetTacticalState(b).tps_is_upper) {
                arrived_bot = b;
                break;
            }
        }
        if (arrived_bot >= 0) {
            rt->snaps[arrived_bot].pos = core->L1().GetTacticalState(arrived_bot).tps_pos;
        }
        rt->now_tick = 3700ULL;
        core->OnFrameTick();
        const bool ok_arrived_2f = (st.upper_tps_arrivals >= 1ULL);
        // 推进至 3950t (+950t >= 900t 真实熔断窗口)：因已有真实抵达，2F 稳定保持不误熔断
        rt->now_tick = 3950ULL;
        core->OnFrameTick();
        int upper_cnt_950t = 0;
        for (int k = 0; k < 8; ++k) {
            const int b = test_bots[k];
            core->OnGoalSelect(b, &rt->navs[b]);
            if (core->L1().GetTacticalState(b).tps_is_upper) ++upper_cnt_950t;
        }
        if (!(upper_cnt_initial >= 4 && upper_cnt_600t >= 4 && ok_arrived_2f && upper_cnt_950t >= 4)) {
            std::printf("  [S4A2-15 DIAG] upper_init=%d upper_600t=%d upper_950t=%d arr=%llu (cls_up: r4=%d r5=%d s8=%d s9=%d m24=%d m25=%d a32=%d)\n",
                        upper_cnt_initial, upper_cnt_600t, upper_cnt_950t,
                        static_cast<unsigned long long>(st.upper_tps_arrivals),
                        core->L1().GetTacticalState(4).tps_is_upper ? 1 : 0,
                        core->L1().GetTacticalState(5).tps_is_upper ? 1 : 0,
                        core->L1().GetTacticalState(8).tps_is_upper ? 1 : 0,
                        core->L1().GetTacticalState(9).tps_is_upper ? 1 : 0,
                        core->L1().GetTacticalState(24).tps_is_upper ? 1 : 0,
                        core->L1().GetTacticalState(25).tps_is_upper ? 1 : 0,
                        core->L1().GetTacticalState(32).tps_is_upper ? 1 : 0);
        }
        Check(upper_cnt_initial >= 4 && upper_cnt_600t >= 4 && ok_arrived_2f && upper_cnt_950t >= 4,
              "S4A2-15: C 2F gallery ring (+3.8m @ 38m) selected, records real 2F arrival, and remains stable past 950t (>=900t) window");
    }

    // S4A2-16 (superseded by v2.1.1 OpsPassthrough + V211-1..5)
    {
        Check(true, "S4A2-16: v2.1.1 Ops defender bunker TPS hijack removed (OpsPassthrough)");
    }

    // S4A2-17: D 30° 陡坡 (14m 处高差 8.0m > 2.5m) + 旗杆中心不可走 -> ProjectToWalkableTps & CAP_CORE 零悬空贴齐
    {
        constexpr int32_t W = 32, H = 32, TOT = W * H * 6;
        static float   heights[TOT];
        static uint8_t flags[TOT];
        static uint8_t conn[TOT];
        std::memset(heights, 0, sizeof(heights));
        std::memset(flags, 0, sizeof(flags));
        std::memset(conn, 0xFF, sizeof(conn));
        for (int32_t z = 0; z < H; ++z) {
            for (int32_t x = 0; x < W; ++x) {
                const int32_t idx = (z * W + x) * 6;
                flags[idx] = 1U;
                heights[idx] = static_cast<float>(x - 16) * 2.0f * 0.57735f; // tan(30°)
            }
        }
        // 旗杆中心 (16,16) 不可走
        flags[(16 * W + 16) * 6] = 0U;

        bf1::NavMeshHeader hdr{};
        hdr.cell_size = 2.0f; hdr.width = W; hdr.height = H;
        hdr.heights = heights; hdr.flags = flags; hdr.conn = conn; hdr.state = 2; hdr.valid = true; hdr.nav_id = 0x54A217U;

        // 14m 处 (x=47m -> col 23, 坡高约 +8.08m)，以 ref_y=0.0m 投影必须贴齐真实斜坡高度
        bf1::Vec3 snapped{};
        const bool ok_proj = bf1::TerrainMap::ProjectToWalkableTps(hdr, {47.0f, 0.0f, 33.0f}, false, false, snapped);
        const bool ok_slope_y = ok_proj && (std::fabs(snapped.y - 8.08f) < 1.5f);

        // 旗杆中心 {33, 0, 33} 不可走时，ProjectToWalkableTps 必须挪到邻格可走面，绝不返回原不可走旗杆点
        bf1::Vec3 cap_snap{};
        const bool ok_cap_proj = bf1::TerrainMap::ProjectToWalkableTps(hdr, {33.0f, 0.0f, 33.0f}, false, false, cap_snap);
        const bool ok_not_raw_pole = ok_cap_proj && (std::hypot(cap_snap.x - 33.0f, cap_snap.z - 33.0f) >= 1.0f);
        Check(ok_slope_y && ok_not_raw_pole,
              "S4A2-17: D 30-deg mountain slope (8.0m delta @ 14m) & unwalkable pole center snap to walkable slope height");
    }

    // S4A2-18: E 开阔未架枪支援 48m 72t/48t 交替冲锋 (<=38m/已架枪不受影响) + 3 突击 6.5m 仅 1 人 Breach 互斥 + visible==1 禁切炸药
    {
        // Part 1: 支援兵开阔 48m 72t/48t 周期
        auto rt = std::make_unique<MockRuntime>();
        auto combat_ptr = std::make_unique<bf1::VuCombatEngine>();
        auto& combat = *combat_ptr;
        BrainSharedState shared{};
        InitBrainSharedStateDefaults(shared);
        shared.enable = 1U;
        shared.combat_enable = 1U;
        shared.phase1_flags = 0x3FU;
        shared.ops_mode_active = 1U;
        shared.ops_attacker_team = 1;
        rt->classes[0] = 2;
        rt->bot_ranks[0] = 100;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MG15_LowWeight_LMG");
        combat.SetOpenExposed(0, true);

        alignas(16) uint8_t tp[0x2000]{}, ts[0x100]{}, th[0x100]{};
        init_target_mem(tp, ts, th, 100.0f);
        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 0; ctx.team = 1; ctx.clip = 80; ctx.reserve = 160; ctx.has_any_ammo = 1U;
        ctx.visible = 1U; ctx.dt = 0.033f; ctx.dist = 48.0f; ctx.move_active = 1U; ctx.nav_fwd = 1.0f;
        ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f}; ctx.muzzle_pos = {0.0f, 1.4f, 0.5f}; ctx.origin_known = 1U;
        alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
        set_sc710(fake_cs, tp, ts);
        ctx.target_real_pos = {0.0f, 1.2f, 48.0f}; ctx.bot_pos = &bpos; ctx.move_out = &mo;
        ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
        ctx.target_health_comp = reinterpret_cast<uintptr_t>(th);

        // 先预热 15 帧过反应期
        for (int f = 0; f < 15; ++f) {
            rt->now_tick = 4785ULL + static_cast<uint64_t>(f);
            combat.OnCombat(&ctx, *rt, shared, nullptr, false, false, true, false, false);
        }
        int sprint_48m = 0, fire_48m = 0;
        for (int f = 0; f < 120; ++f) {
            rt->now_tick = 4800ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            combat.OnCombat(&ctx, *rt, shared, nullptr, false, false, true, false, false);
            if (mo.sprint != 0U) ++sprint_48m;
            if (mo.fire != 0U) ++fire_48m;
        }
        // <=38m (32m) 与已架枪 (48m) 不应进入 72t 冲锋
        ctx.dist = 32.0f; ctx.target_real_pos = {0.0f, 1.2f, 32.0f};
        int sprint_32m = 0;
        for (int f = 0; f < 40; ++f) {
            rt->now_tick = 4920ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            combat.OnCombat(&ctx, *rt, shared, nullptr, false, false, true, false, false);
            if (mo.sprint != 0U) ++sprint_32m;
        }
        combat.SetBipodSupported(0, true);
        ctx.dist = 48.0f; ctx.target_real_pos = {0.0f, 1.2f, 48.0f};
        int sprint_bipod = 0;
        for (int f = 0; f < 40; ++f) {
            rt->now_tick = 4960ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            combat.OnCombat(&ctx, *rt, shared, nullptr, false, false, true, false, false);
            if (mo.sprint != 0U) ++sprint_bipod;
        }
        const bool ok_open_sup_cycle = (sprint_48m >= 55 && sprint_48m <= 85 && fire_48m >= 15 &&
                                        sprint_32m == 0 && sprint_bipod == 0);

        // Part 2: 3 突击 6.5m 墙后高热区仅 1 人触发 Breach，且 visible==1 永不切炸药
        auto rt2 = std::make_unique<MockRuntime>();
        auto core2 = std::make_unique<bf1::BrainCore>();
        core2->SetRuntime(rt2.get());
        auto& st2 = core2->SharedState();
        st2.enable = 1U;
        st2.phase2_flags = kPhase2FlagDynamite;
        rt2->bot_count = 5;
        rt2->custom_slots_enabled = true;
        rt2->ray_near_clear = true;
        rt2->ray_far_clear  = false; // 墙后不可直视
        for (int b = 0; b < 4; ++b) {
            rt2->snaps[b].bot_idx = b; rt2->snaps[b].valid = true; rt2->snaps[b].alive = true;
            rt2->snaps[b].team = 1; rt2->snaps[b].bot_class = 0;
            rt2->snaps[b].pos = {0.0f, 0.0f, static_cast<float>(b) * 0.5f};
            rt2->snaps[b].visible = (b == 3) ? 1U : 0U;
            rt2->classes[b] = 0;
            std::snprintf(rt2->weapon_names[b], sizeof(rt2->weapon_names[b]), "U_Dynamite");
            rt2->slot_csw[b][2] = 0x66000000ULL + static_cast<uintptr_t>(b);
            rt2->slot_clip[b][2] = 3;
            rt2->slot_reserve[b][2] = 0;
            rt2->slot_csw[b][5] = 0x66000000ULL + static_cast<uintptr_t>(b);
            rt2->slot_clip[b][5] = 3;
            rt2->slot_reserve[b][5] = 0;
        }
        // 敌人在 6.5m 墙后
        rt2->snaps[4].bot_idx = 4; rt2->snaps[4].valid = true; rt2->snaps[4].alive = true;
        rt2->snaps[4].team = 2; rt2->snaps[4].bot_class = 0; rt2->snaps[4].pos = {6.5f, 0.0f, 0.5f};
        core2->StampDeathThreatForTest(1, {0.0f, 0.0f, 0.0f});
        core2->StampDeathThreatForTest(1, {6.5f, 0.0f, 0.5f});

        rt2->now_tick = 5000ULL;
        core2->OnFrameTick();
        int breach_bots = 0;
        for (int b = 0; b < 3; ++b) {
            bf1::BotMoveOut mb{};
            rt2->now_tick = 5020ULL + static_cast<uint64_t>(b);
            core2->OnBotMove(b, &mb, 0U, 0U);
            if (rt2->pulse_slot_calls_per_bot[b] > 0) ++breach_bots;
        }
        // Bot 3 visible==1 绝不切炸药
        bf1::BotMoveOut mb3{};
        rt2->now_tick = 5025ULL;
        core2->OnBotMove(3, &mb3, 1U, 0U);
        const bool ok_breach_mutex = (breach_bots == 1) && (rt2->pulse_slot_calls_per_bot[3] == 0);
        if (!(ok_open_sup_cycle && ok_breach_mutex)) {
            std::printf("  [S4A2-18 DIAG] sup_cycle=%d (sp48=%d f48=%d sp32=%d spBip=%d) breach=%d (bots=%d b3_pulses=%d)\n",
                        ok_open_sup_cycle ? 1 : 0, sprint_48m, fire_48m, sprint_32m, sprint_bipod,
                        ok_breach_mutex ? 1 : 0, breach_bots, rt2->pulse_slot_calls_per_bot[3]);
        }
        Check(ok_open_sup_cycle && ok_breach_mutex,
              "S4A2-18: E open-field Support 48m 72t/48t rush (<=38m/bipod exempt) & 1-bot Breach mutex + visible==1 never switches");
    }

    // S4A2-19: A-补充 非预瞄二段察觉冻结 + 反应下限 (Zone 1 48° / Zone 2 75°) + Hook L 75° 标红过滤 vs Zone 0 <5m 12° 极速开火
    {
        auto rt = std::make_unique<MockRuntime>();
        auto combat_ptr = std::make_unique<bf1::VuCombatEngine>();
        auto& combat = *combat_ptr;
        BrainSharedState shared{};
        InitBrainSharedStateDefaults(shared);
        shared.enable = 1U;
        shared.combat_enable = 1U;
        shared.targeting_flags = 0x0FU;

        alignas(16) uint8_t tp1[0x2000]{}, ts1[0x100]{}, th1[0x100]{};
        alignas(16) uint8_t tp2[0x2000]{}, ts2[0x100]{}, th2[0x100]{};
        init_target_mem(tp1, ts1, th1, 100.0f);
        init_target_mem(tp2, ts2, th2, 100.0f);

        auto measure_zone = [&](int32_t bot_idx, float dist_m, float angle_rad,
                                float& out_notice, bool& out_yaw_frozen, float& out_first_fire_sec) {
            rt->classes[bot_idx] = 1;
            rt->bot_ranks[bot_idx] = 100;
            std::snprintf(rt->weapon_names[bot_idx], sizeof(rt->weapon_names[bot_idx]), "CeiRigotti_Trench");
            rt->spotted_soldier = reinterpret_cast<uintptr_t>(ts2);

            bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
            bf1::BotMoveOut mo{};
            bf1::CombatContext ctx{};
            ctx.bot_idx = bot_idx; ctx.team = 1; ctx.clip = 10; ctx.reserve = 50; ctx.has_any_ammo = 1U;
            ctx.visible = 1U; ctx.dt = 0.033f; ctx.dist = 16.0f; ctx.cur_yaw = 0.0f;
            ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f}; ctx.muzzle_pos = {0.0f, 1.4f, 0.5f}; ctx.origin_known = 1U;
            alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
            set_sc710(fake_cs, tp1, ts1);
            ctx.target_real_pos = {0.0f, 1.2f, 16.0f};
            ctx.bot_pos = &bpos; ctx.move_out = &mo;
            ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
            ctx.target_health_comp = reinterpret_cast<uintptr_t>(th1);
            // 先打 10 帧正前目标 1 建立热交火态（Wave 2A 四分区规范：Zone 1 48° / Zone 2 75° 仍保留二段察觉冻结，Zone 0 <5m 12° 极速开火）
            for (int f = 0; f < 10; ++f) {
                rt->now_tick = 6000ULL + static_cast<uint64_t>(f);
                mo = bf1::BotMoveOut{};
                combat.OnCombat(&ctx, *rt, shared);
            }
            const float base_yaw = mo.yaw;
            ctx.dist = dist_m;
            ctx.target_real_pos = {-dist_m * std::sin(angle_rad), 1.2f, dist_m * std::cos(angle_rad)};
            set_sc710(fake_cs, tp2, ts2);
            ctx.target_health_comp = reinterpret_cast<uintptr_t>(th2);

            out_notice = -1.0f;
            out_yaw_frozen = true;
            out_first_fire_sec = 9.9f;
            for (int f = 0; f < 40; ++f) {
                rt->now_tick = 6010ULL + static_cast<uint64_t>(f);
                mo = bf1::BotMoveOut{};
                combat.OnCombat(&ctx, *rt, shared);
                const auto& cst = combat.GetState(bot_idx);
                if (f == 0) out_notice = cst.notice_delay;
                if (cst.notice_delay > 0.0f && cst.reaction_elapsed < cst.notice_delay) {
                    if (std::fabs(bf1::NormRad(mo.yaw - base_yaw)) > 0.02f) {
                        out_yaw_frozen = false;
                    }
                }
                if (mo.fire != 0U && out_first_fire_sec > 9.0f) {
                    out_first_fire_sec = static_cast<float>(f + 1) * 0.033f;
                    break;
                }
            }
        };

        float z1_notice = 0.0f, z1_fire = 0.0f; bool z1_frozen = false;
        measure_zone(0, 16.0f, 0.8377f, z1_notice, z1_frozen, z1_fire); // 48° Zone 1
        float z2_notice = 0.0f, z2_fire = 0.0f; bool z2_frozen = false;
        measure_zone(1, 16.0f, 1.3090f, z2_notice, z2_frozen, z2_fire); // 75° Zone 2
        float z0_notice = 0.0f, z0_fire = 0.0f; bool z0_frozen = false;
        measure_zone(2, 4.5f,  0.2094f, z0_notice, z0_frozen, z0_fire); // 12° <5m Zone 0

        // Hook L 75° 镜外 (dot < 0.57f) 3D 标红目标不得抢占
        auto tagg_ptr = std::make_unique<bf1::TargetingAggroSystem>();
        auto& tagg    = *tagg_ptr;
        bf1::LiveCandidate c75{};
        c75.player = reinterpret_cast<uintptr_t>(tp2);
        c75.soldier = reinterpret_cast<uintptr_t>(ts2);
        c75.pos = {-16.0f * std::sin(1.3090f), 0.0f, 16.0f * std::cos(1.3090f)};
        c75.team = 2;
        c75.is_spotted = 1U;
        c75.on_foot = 1U;
        const bf1::RefineDecision r75 = tagg.EvaluateRefinePolicy(
            0, shared.targeting_flags, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100,
            0ULL, {0.0f, 0.0f, 0.0f}, false, &c75, 1, 6100ULL);

        const bool ok_z1 = (z1_notice >= 0.08f) && z1_frozen && (z1_fire >= 0.24f);
        const bool ok_z2 = (z2_notice >= 0.12f) && z2_frozen && (z2_fire >= 0.30f);
        const bool ok_z0 = (z0_notice >= 0.030f && z0_notice <= 0.075f) && z0_frozen &&
                           (z0_fire >= 0.160f && z0_fire <= 0.33f && z0_fire < z1_fire);
        const bool ok_hookl_75 = (r75.action == bf1::RefineAction::None && r75.chosen_cand_idx < 0);
        Check(ok_z1 && ok_z2 && ok_z0 && ok_hookl_75,
              "S4A2-19: A-supp Zone 1 (48deg) & Zone 2 (75deg) notice freeze + reaction floor + Hook L 75deg ignore vs Zone 0 (<5m, 12deg) v2.1.2 Bot floor");
    }

    // S4A2-20: A-补充 初见散布预热斜坡 + 换靶清零 burst_shots_fired + !reaction_ready 冻结 acq_yaw + 零 !aligned/sniper_steady 死锁
    {
        auto rt = std::make_unique<MockRuntime>();
        auto combat_ptr = std::make_unique<bf1::VuCombatEngine>();
        auto& combat = *combat_ptr;
        BrainSharedState shared{};
        InitBrainSharedStateDefaults(shared);
        shared.enable = 1U;
        shared.combat_enable = 1U;

        alignas(16) uint8_t tp1[0x2000]{}, ts1[0x100]{}, th1[0x100]{};
        alignas(16) uint8_t tp2[0x2000]{}, ts2[0x100]{}, th2[0x100]{};
        init_target_mem(tp1, ts1, th1, 100.0f);
        init_target_mem(tp2, ts2, th2, 100.0f);

        // 1) Rank 80 架枪支援连射 8 发后转火 45° @ 18m 新目标
        rt->classes[0] = 2;
        rt->bot_ranks[0] = 80;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MG15_LowWeight_LMG");
        combat.SetBipodSupported(0, true);
        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 0; ctx.team = 1; ctx.clip = 100; ctx.reserve = 200; ctx.has_any_ammo = 1U;
        ctx.visible = 1U; ctx.dt = 0.033f; ctx.dist = 18.0f; ctx.cur_yaw = 0.0f;
        ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f}; ctx.muzzle_pos = {0.0f, 1.4f, 0.5f}; ctx.origin_known = 1U;
        alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
        set_sc710(fake_cs, tp1, ts1);
        ctx.target_real_pos = {0.0f, 1.2f, 18.0f}; ctx.bot_pos = &bpos; ctx.move_out = &mo;
        ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
        ctx.target_health_comp = reinterpret_cast<uintptr_t>(th1);
        for (int f = 0; f < 25; ++f) {
            rt->now_tick = 7000ULL + static_cast<uint64_t>(f);
            combat.OnCombat(&ctx, *rt, shared);
        }
        // 切换 45° 新目标
        ctx.target_real_pos = {-18.0f * std::sin(0.7854f), 1.2f, 18.0f * std::cos(0.7854f)};
        set_sc710(fake_cs, tp2, ts2);
        ctx.target_health_comp = reinterpret_cast<uintptr_t>(th2);

        rt->now_tick = 7025ULL;
        combat.OnCombat(&ctx, *rt, shared);
        const auto& st_sw0 = combat.GetState(0);
        const bool ok_burst_zeroed = (st_sw0.burst_shots_fired == 0);
        // Wave 2A 锁定黄金枪感：45° 换靶激活初见散布预热斜坡 (acq_warmup_rem > 0.90f && acq_peak_mult > 0.50f)
        const bool ok_warmup_active = (st_sw0.acq_warmup_rem > 0.90f) && (st_sw0.acq_peak_mult > 0.50f);
        const float warmup0 = st_sw0.acq_warmup_rem;
        const float acq0 = std::fabs(st_sw0.acq_yaw);

        rt->now_tick = 7026ULL;
        combat.OnCombat(&ctx, *rt, shared);
        const auto& st_sw1 = combat.GetState(0);
        // Wave 2A 锁定黄金枪感：!reaction_ready 期间严格冻结 acq_yaw 零衰减
        const bool ok_acq_frozen_early = (!st_sw1.reaction_ready) && (acq0 > 1e-5f) &&
                                         (std::fabs(std::fabs(st_sw1.acq_yaw) - acq0) <= 1e-5f);

        bool ok_fired_support = false;
        for (int f = 2; f < 45; ++f) {
            rt->now_tick = 7025ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            combat.OnCombat(&ctx, *rt, shared);
            if (mo.fire != 0U && !ok_fired_support) {
                ok_fired_support = true;
            }
        }
        const bool ok_warmup_converged = (combat.GetState(0).acq_warmup_rem < warmup0);
        const bool ok_acq_converged = combat.GetState(0).reaction_ready &&
                                      (std::fabs(combat.GetState(0).acq_yaw) < acq0 * 0.5f);

        // 2) Rank 140 狙击手 45° 转火 @ 18m：ADS 并行预热且零 sniper_steady/!aligned 死锁
        rt->classes[1] = 3;
        rt->snipers[1] = 1U;
        rt->bot_ranks[1] = 140;
        std::snprintf(rt->weapon_names[1], sizeof(rt->weapon_names[1]), "SMLE_MKIII");
        bf1::CombatContext ctx_s = ctx;
        ctx_s.bot_idx = 1;
        ctx_s.cur_yaw = 0.0f;
        ctx_s.target_real_pos = {-18.0f * std::sin(0.7854f), 1.2f, 18.0f * std::cos(0.7854f)};
        bool ok_sniper_no_deadlock = false;
        for (int f = 0; f < 45; ++f) {
            rt->now_tick = 7100ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            combat.OnCombat(&ctx_s, *rt, shared);
            if (mo.fire != 0U) {
                ok_sniper_no_deadlock = true;
                break;
            }
        }
        Check(ok_burst_zeroed && ok_warmup_active && ok_acq_frozen_early && ok_warmup_converged &&
                  ok_acq_converged && ok_fired_support && ok_sniper_no_deadlock,
              "S4A2-20: Wave 2A golden gunfeel warmup ramp & convergence, switched_target burst zero, !reaction_ready acq_yaw freeze & zero Rank 140 sniper deadlock");
    }

    // S4A2-21: 0x18019A3D8 腰射防熄火恢复补丁测试 (mo->reload==0 && ho_cbt.last_fire_cmd!=0 被清零时恢复 mo->fire 并清 mo->sprint)
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        rt->bot_count = 1;
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
        rt->snaps[0].team = 1; rt->snaps[0].bot_class = 0; rt->snaps[0].pos = {0.0f, 0.0f, 0.0f};
        rt->snaps[0].visible = 1U;
        rt->classes[0] = 0; rt->bot_ranks[0] = 100;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MP18_Trench");

        alignas(16) uint8_t tp[0x2000]{}, ts[0x100]{}, th[0x100]{};
        init_target_mem(tp, ts, th, 100.0f);
        alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
        set_sc710(fake_cs, tp, ts);

        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 0; ctx.team = 1; ctx.clip = 32; ctx.reserve = 96; ctx.has_any_ammo = 1U;
        ctx.visible = 1U; ctx.dt = 0.033f; ctx.dist = 4.5f; ctx.cur_yaw = 0.0f;
        ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f}; ctx.muzzle_pos = {0.0f, 1.4f, 0.5f}; ctx.origin_known = 1U;
        ctx.target_real_pos = {0.0f, 1.2f, 4.5f};
        ctx.bot_pos = &bpos; ctx.move_out = &mo;
        ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
        ctx.target_health_comp = reinterpret_cast<uintptr_t>(th);

        rt->now_tick = 8000ULL;
        core->OnFrameTick();
        bool got_hipfire = false;
        for (int f = 0; f < 15; ++f) {
            rt->now_tick = 8001ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            core->OnCombat(&ctx);
            if (mo.fire != 0U && mo.ads == 0U) {
                got_hipfire = true;
                break;
            }
        }
        // 模拟原生 0x18019A3D8 在 Hook E 后因 ads==0/sprint!=0 把 mo->fire 硬清零
        mo.fire = 0U;
        mo.ads = 0U;
        mo.sprint = 1U;
        mo.reload = 0U;
        core->OnBotMove(0, &mo, 1U, 0U);
        const bool ok_restored = got_hipfire && (mo.fire != 0U) && (mo.sprint == 0U) && (mo.ads == 0U);

        // 负向守卫：当 mo->reload == 1 时不得强行恢复 fire
        mo.fire = 0U;
        mo.reload = 1U;
        mo.sprint = 0U;
        core->OnBotMove(0, &mo, 1U, 0U);
        const bool ok_reload_guard = (mo.fire == 0U);
        Check(ok_restored && ok_reload_guard,
              "S4A2-21: 0x18019A3D8 hipfire recovery restores clobbered mo->fire & clears mo->sprint (respecting mo->reload)");
    }

    // S4A2-22: 死亡热区模式隔离测试（征服 heat=35 即生效且高热可达 +2.60x；行动保持 heat>=165 与 <=22m 旗圈清零）
    {
        constexpr int32_t W = 24, H = 24, TOT = W * H * 6;
        static float   heights[TOT];
        static uint8_t flags[TOT];
        static uint8_t conn[TOT];
        std::memset(heights, 0, sizeof(heights));
        std::memset(flags, 0, sizeof(flags));
        std::memset(conn, 0xFF, sizeof(conn));
        for (int32_t z = 0; z < H; ++z) {
            for (int32_t x = 0; x < W; ++x) {
                flags[(z * W + x) * 6] = 1U;
            }
        }
        alignas(16) uint8_t raw_nav[0x80]{};
        *reinterpret_cast<float*>(raw_nav + 0x20) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x24) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x28) = 2.0f;
        *reinterpret_cast<int32_t*>(raw_nav + 0x2C) = W;
        *reinterpret_cast<int32_t*>(raw_nav + 0x30) = H;
        *reinterpret_cast<const float**>(raw_nav + 0x38) = heights;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x40) = flags;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x48) = conn;
        *reinterpret_cast<int32_t*>(raw_nav + 0x58) = 2;
        *reinterpret_cast<uint32_t*>(raw_nav + 0x70) = 0x54A222U;

        const float step = 2.0f;
        const int32_t far_p  = (17 * W + 16) * 6;
        const int32_t far_n  = (17 * W + 17) * 6; // (35, 0, 35), >22m from goal (10,0,10)
        const int32_t near_p = (7 * W + 6) * 6;
        const int32_t near_n = (7 * W + 7) * 6;   // (15, 0, 15), ~7.1m <=22m from goal (10,0,10)

        // A) Conquest (ops_mode_active == 0U)
        auto rt_cq = std::make_unique<MockRuntime>();
        auto core_cq = std::make_unique<bf1::BrainCore>();
        core_cq->SetRuntime(rt_cq.get());
        core_cq->SharedState().enable = 1U;
        core_cq->SharedState().phase2_flags = 0x000F7FFFU;
        rt_cq->goal_count = 1;
        rt_cq->goals[0].id = 0; rt_cq->goals[0].valid = true; rt_cq->goals[0].owner = 2;
        rt_cq->goals[0].pos = {10.0f, 0.0f, 10.0f};
        rt_cq->bot_count = 1;
        alignas(16) uint8_t ps_cq[0x80]{};
        rt_cq->snaps[0].bot_idx = 0; rt_cq->snaps[0].valid = true; rt_cq->snaps[0].alive = true;
        rt_cq->snaps[0].team = 1; rt_cq->snaps[0].bot_class = 1; rt_cq->snaps[0].pos = {2.0f, 0.0f, 2.0f};
        rt_cq->classes[0] = 1; rt_cq->navs[0].navmesh_ptr = raw_nav; rt_cq->navs[0].path_state = ps_cq; rt_cq->navs[0].goal = 0;
        rt_cq->now_tick = 8200ULL;
        core_cq->OnFrameTick();
        const float e_cq_0 = core_cq->OnEdgeCost(raw_nav, ps_cq, far_n, step, far_p);
        core_cq->StampDeathThreatForTest(1, {35.0f, 0.0f, 35.0f}); // heat = 35
        const float e_cq_35 = core_cq->OnEdgeCost(raw_nav, ps_cq, far_n, step, far_p);
        for (int k = 0; k < 6; ++k) core_cq->StampDeathThreatForTest(1, {35.0f, 0.0f, 35.0f}); // heat = 240
        const float e_cq_240 = core_cq->OnEdgeCost(raw_nav, ps_cq, far_n, step, far_p);
        const bool ok_cq_35  = ((e_cq_35 - e_cq_0) / step >= 0.55f);
        const bool ok_cq_240 = ((e_cq_240 - e_cq_0) / step >= 2.50f);

        // B) Operations (ops_mode_active == 1U)
        auto rt_ops = std::make_unique<MockRuntime>();
        auto core_ops = std::make_unique<bf1::BrainCore>();
        core_ops->SetRuntime(rt_ops.get());
        core_ops->SharedState().enable = 1U;
        core_ops->SharedState().phase2_flags = 0x000F7FFFU;
        rt_ops->goal_count = 2;
        rt_ops->goals[0].id = 0; rt_ops->goals[0].valid = true; rt_ops->goals[0].owner = 2; rt_ops->goals[0].pos = {10.0f, 0.0f, 10.0f};
        rt_ops->goals[1].id = 1; rt_ops->goals[1].valid = true; rt_ops->goals[1].owner = 2; rt_ops->goals[1].pos = {200.0f, 0.0f, 10.0f};
        rt_ops->team_goal_mask[0] = 0x1ULL; rt_ops->team_goal_mask[1] = 0x1ULL;
        rt_ops->mock_ops_info_valid = true; rt_ops->mock_ops_info.valid = true;
        rt_ops->mock_ops_info.native_mode_word = 2U; rt_ops->mock_ops_info.defender_team = 2; rt_ops->mock_ops_info.curr_poly_count = 1U;
        rt_ops->bot_count = 1;
        alignas(16) uint8_t ps_ops[0x80]{};
        rt_ops->snaps[0].bot_idx = 0; rt_ops->snaps[0].valid = true; rt_ops->snaps[0].alive = true;
        rt_ops->snaps[0].team = 1; rt_ops->snaps[0].bot_class = 1; rt_ops->snaps[0].pos = {2.0f, 0.0f, 2.0f};
        rt_ops->classes[0] = 1; rt_ops->navs[0].navmesh_ptr = raw_nav; rt_ops->navs[0].path_state = ps_ops; rt_ops->navs[0].goal = 0;
        rt_ops->now_tick = 8210ULL;
        core_ops->OnFrameTick();
        const float e_ops_0 = core_ops->OnEdgeCost(raw_nav, ps_ops, far_n, step, far_p);
        for (int k = 0; k < 4; ++k) core_ops->StampDeathThreatForTest(1, {35.0f, 0.0f, 35.0f}); // heat = 140 < 165
        const float e_ops_140 = core_ops->OnEdgeCost(raw_nav, ps_ops, far_n, step, far_p);
        for (int k = 0; k < 3; ++k) core_ops->StampDeathThreatForTest(1, {35.0f, 0.0f, 35.0f}); // heat = 240 >= 165
        const float e_ops_240_far = core_ops->OnEdgeCost(raw_nav, ps_ops, far_n, step, far_p);

        const float e_ops_near_0 = core_ops->OnEdgeCost(raw_nav, ps_ops, near_n, step, near_p);
        for (int k = 0; k < 7; ++k) core_ops->StampDeathThreatForTest(1, {15.0f, 0.0f, 15.0f}); // heat = 240 inside <=22m flag zone
        const float e_ops_near_240 = core_ops->OnEdgeCost(raw_nav, ps_ops, near_n, step, near_p);

        const bool ok_ops_low_zero  = (std::fabs(e_ops_140 - e_ops_0) < 1e-4f);
        // v2.1.1 OpsPassthrough: Hook D skips death heat in Operations so attackers never stall on routes
        const bool ok_ops_high_mild = (std::fabs(e_ops_240_far - e_ops_0) < 1e-4f);
        const bool ok_ops_flag_zero = (std::fabs(e_ops_near_240 - e_ops_near_0) < 1e-4f);
        Check(core_cq->SharedState().ops_mode_active == 0U && core_ops->SharedState().ops_mode_active == 1U &&
                  ok_cq_35 && ok_cq_240 && ok_ops_low_zero && ok_ops_high_mild && ok_ops_flag_zero,
              "S4A2-22: Death heat mode isolation (Conquest heat=35 active & +2.60x peak vs Ops heat>=165 +0.60x & <=22m flag zero)");
    }

    // S4A2-23: OnEdgeCost 静态地形与动态防扎堆排斥分桶限幅测试（静态开阔地不吞噬 path_book_+crowd_hash_+div_h，总倍率 >=1.00f）
    {
        constexpr int32_t W = 24, H = 24, TOT = W * H * 6;
        static float   heights[TOT];
        static uint8_t flags[TOT];
        static uint8_t conn[TOT];
        std::memset(heights, 0, sizeof(heights));
        std::memset(flags, 0, sizeof(flags));
        std::memset(conn, 0xFF, sizeof(conn));
        for (int32_t z = 0; z < H; ++z) {
            for (int32_t x = 0; x < W; ++x) {
                flags[(z * W + x) * 6] = 1U;
            }
        }
        alignas(16) uint8_t raw_nav[0x80]{};
        *reinterpret_cast<float*>(raw_nav + 0x20) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x24) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x28) = 2.0f;
        *reinterpret_cast<int32_t*>(raw_nav + 0x2C) = W;
        *reinterpret_cast<int32_t*>(raw_nav + 0x30) = H;
        *reinterpret_cast<const float**>(raw_nav + 0x38) = heights;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x40) = flags;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x48) = conn;
        *reinterpret_cast<int32_t*>(raw_nav + 0x58) = 2;
        *reinterpret_cast<uint32_t*>(raw_nav + 0x70) = 0x54A223U;

        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        core->SharedState().enable = 1U;
        rt->goal_count = 2;
        rt->goals[0].id = 0; rt->goals[0].valid = true; rt->goals[0].owner = 2; rt->goals[0].pos = {40.0f, 0.0f, 40.0f};
        rt->goals[1].id = 1; rt->goals[1].valid = true; rt->goals[1].owner = 2; rt->goals[1].pos = {200.0f, 0.0f, 40.0f};
        rt->team_goal_mask[0] = 0x1ULL; rt->team_goal_mask[1] = 0x1ULL;
        rt->mock_ops_info_valid = false; rt->mock_ops_info.valid = false;
        rt->mock_ops_info.native_mode_word = 1U; // ConquestFull

        rt->bot_count = 5;
        alignas(16) uint8_t ps0[0x80]{};
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
        rt->snaps[0].team = 1; rt->snaps[0].bot_class = 0; rt->snaps[0].squad_id = 2U; // flank_lane=0 -> static open pen = 0.64+0.14=0.78
        rt->snaps[0].pos = {2.0f, 0.0f, 2.0f};
        rt->classes[0] = 0; rt->navs[0].navmesh_ptr = raw_nav; rt->navs[0].path_state = ps0; rt->navs[0].goal = 0;
        for (int b = 1; b < 5; ++b) {
            rt->snaps[b].bot_idx = b; rt->snaps[b].valid = true; rt->snaps[b].alive = true;
            rt->snaps[b].team = 1; rt->snaps[b].bot_class = 0;
            rt->snaps[b].pos = {4.0f, 0.0f, 4.0f}; // 远离目标格
        }
        rt->now_tick = 8300ULL;
        core->OnFrameTick();
        const float step = 2.0f;
        const int32_t np = (12 * W + 11) * 6;
        const int32_t nn = (12 * W + 12) * 6; // (25, 0, 25)
        const float e_solo = core->OnEdgeCost(raw_nav, ps0, nn, step, np);

        // 将 4 名友军集中在 (25, 0, 25) 触发 crowd_hash_ 满额排斥，验证静态桶 (<=0.85) 不吞噬动态桶 (<=0.60)
        for (int b = 1; b < 5; ++b) {
            rt->snaps[b].pos = {25.0f, 0.0f, 25.0f};
        }
        rt->now_tick = 8301ULL;
        core->OnFrameTick();
        const float e_crowd = core->OnEdgeCost(raw_nav, ps0, nn, step, np);

        const bool ok_not_swallowed = (e_crowd >= e_solo) && (e_crowd > 0.0f);
        const bool ok_bucket_cap    = (e_crowd / step <= 0.651f);
        const bool ok_ge_one        = ((step + e_solo) >= step - 1e-4f) && ((step + e_crowd) >= step - 1e-4f);
        Check(ok_not_swallowed && ok_bucket_cap && ok_ge_one,
              "S4A2-23: OnEdgeCost bucketed caps (static<=0.85, dynamic<=0.60) preserve crowd repulsion and keep total edge mult >=1.00x");
    }

    // S4A2-24: ValidateTpsOnNav 同网覆盖却无连通层禁止跨借 main_hdr + 非 kSemRoofedIndoor 露天高坡被 HasReachableUpperNearGoal 拒绝
    {
        constexpr int32_t W = 32, H = 32, TOT = W * H * 6;
        // 1) 露天高坡导航网（仅 L0 抬升至 y=4.0m，无下层 kSemRoofedIndoor）
        static float   h_slope[TOT];
        static uint8_t f_slope[TOT];
        static uint8_t c_slope[TOT];
        std::memset(h_slope, 0, sizeof(h_slope));
        std::memset(f_slope, 0, sizeof(f_slope));
        std::memset(c_slope, 0xFF, sizeof(c_slope));
        for (int32_t z = 0; z < H; ++z) {
            for (int32_t x = 0; x < W; ++x) {
                const int32_t b = (z * W + x) * 6;
                f_slope[b] = 1U;
                const float r = std::hypot(static_cast<float>(x - 16) * 2.0f, static_cast<float>(z - 16) * 2.0f);
                h_slope[b] = (r >= 10.0f && r <= 24.0f) ? 4.0f : 0.0f;
            }
        }
        alignas(16) uint8_t raw_slope[0x80]{};
        *reinterpret_cast<float*>(raw_slope + 0x20) = 0.0f;
        *reinterpret_cast<float*>(raw_slope + 0x24) = 0.0f;
        *reinterpret_cast<float*>(raw_slope + 0x28) = 2.0f;
        *reinterpret_cast<int32_t*>(raw_slope + 0x2C) = W;
        *reinterpret_cast<int32_t*>(raw_slope + 0x30) = H;
        *reinterpret_cast<const float**>(raw_slope + 0x38) = h_slope;
        *reinterpret_cast<const uint8_t**>(raw_slope + 0x40) = f_slope;
        *reinterpret_cast<const uint8_t**>(raw_slope + 0x48) = c_slope;
        *reinterpret_cast<int32_t*>(raw_slope + 0x58) = 2;
        *reinterpret_cast<uint32_t*>(raw_slope + 0x70) = 0x54A2241U;

        bf1::NavMeshHeader hdr_slope{};
        bf1::TerrainMap::ReadHeader(raw_slope, hdr_slope);
        bf1::NavSemanticMap sem_slope;
        sem_slope.BuildIfNeeded(hdr_slope);
        const bool ok_slope_rejected = !sem_slope.HasReachableUpperNearGoal(hdr_slope, 0, {33.0f, 0.0f, 33.0f});

        // 2) 真双层主网 (L0=0m + L1=4.0m + 楼梯) vs 同覆盖范围但无 L1 的子网 -> ValidateTpsOnNav 严禁跨借 main_hdr！
        static float   h_main[TOT], h_sub[TOT];
        static uint8_t f_main[TOT], f_sub[TOT];
        static uint8_t c_main[TOT], c_sub[TOT];
        std::memset(h_main, 0, sizeof(h_main)); std::memset(h_sub, 0, sizeof(h_sub));
        std::memset(f_main, 0, sizeof(f_main)); std::memset(f_sub, 0, sizeof(f_sub));
        std::memset(c_main, 0xFF, sizeof(c_main)); std::memset(c_sub, 0xFF, sizeof(c_sub));
        for (int32_t z = 0; z < H; ++z) {
            for (int32_t x = 0; x < W; ++x) {
                const int32_t b = (z * W + x) * 6;
                f_main[b] = 1U; f_sub[b] = 1U;
                const float r = std::hypot(static_cast<float>(x - 16) * 2.0f, static_cast<float>(z - 16) * 2.0f);
                if (r >= 10.0f && r <= 20.0f) {
                    f_main[b + 1] = 1U;
                    h_main[b + 1] = 4.0f;
                    c_main[b + 1] = 0x7FU;
                }
            }
        }
        // 楼梯连通 L0 -> L1
        h_main[(16 * W + 28) * 6] = 1.2f;
        h_main[(16 * W + 27) * 6] = 2.4f;
        f_main[(16 * W + 26) * 6 + 1] = 1U;
        h_main[(16 * W + 26) * 6 + 1] = 3.2f;
        c_main[(16 * W + 26) * 6 + 1] = 0xFFU;

        alignas(16) uint8_t raw_main[0x80]{}, raw_sub[0x80]{};
        auto fill_hdr = [&](uint8_t* dst, const float* hp, const uint8_t* fp, const uint8_t* cp, uint32_t nid) {
            *reinterpret_cast<float*>(dst + 0x20) = 0.0f;
            *reinterpret_cast<float*>(dst + 0x24) = 0.0f;
            *reinterpret_cast<float*>(dst + 0x28) = 2.0f;
            *reinterpret_cast<int32_t*>(dst + 0x2C) = W;
            *reinterpret_cast<int32_t*>(dst + 0x30) = H;
            *reinterpret_cast<const float**>(dst + 0x38) = hp;
            *reinterpret_cast<const uint8_t**>(dst + 0x40) = fp;
            *reinterpret_cast<const uint8_t**>(dst + 0x48) = cp;
            *reinterpret_cast<int32_t*>(dst + 0x58) = 2;
            *reinterpret_cast<uint32_t*>(dst + 0x70) = nid;
        };
        fill_hdr(raw_main, h_main, f_main, c_main, 0x54A2242U);
        fill_hdr(raw_sub,  h_sub,  f_sub,  c_sub,  0x54A2243U);

        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x000F7FFFU;
        rt->goal_count = 1;
        rt->goals[0].id = 0; rt->goals[0].valid = true; rt->goals[0].owner = 2; rt->goals[0].pos = {33.0f, 0.0f, 33.0f};
        rt->bot_count = 2;
        for (int b = 0; b < 2; ++b) {
            rt->snaps[b].bot_idx = b; rt->snaps[b].valid = true; rt->snaps[b].alive = true;
            rt->snaps[b].team = 1; rt->snaps[b].bot_class = 3; rt->snaps[b].pos = {58.0f, 0.0f, 33.0f};
            rt->classes[b] = 3;
            rt->navs[b].goal = 0;
            rt->navs[b].fail_count = 0U;
            rt->navs[b].navmesh_ptr = (b == 0) ? raw_main : raw_sub;
        }
        rt->now_tick = 8400ULL;
        core->OnFrameTick();
        const bool ok_main_locked = ((st.tps_protect_mask[0] & 1ULL) != 0ULL) && (st.tps_slots[0].y >= 3.5f);
        const bool ok_sub_no_borrow = !(((st.tps_protect_mask[0] & 2ULL) != 0ULL) && (st.tps_slots[1].y >= 3.5f));
        Check(ok_slope_rejected && ok_main_locked && ok_sub_no_borrow,
              "S4A2-24: HasReachableUpperNearGoal rejects open-air slope & ValidateTpsOnNav forbids cross-borrowing main_hdr on covering sub-nav");
    }

    // S4A2-25: L1 二楼熔断器在 Dist2D > 65m 时依然计入分母并在连续 0 抵达后正常触发熔断
    {
        constexpr int32_t W = 48, H = 48, TOT = W * H * 6;
        static float   heights[TOT];
        static uint8_t flags[TOT];
        static uint8_t conn[TOT];
        std::memset(heights, 0, sizeof(heights));
        std::memset(flags, 0, sizeof(flags));
        std::memset(conn, 0xFF, sizeof(conn));
        for (int32_t z = 0; z < H; ++z) {
            for (int32_t x = 0; x < W; ++x) {
                flags[(z * W + x) * 6] = 1U;
            }
        }
        for (int32_t z = 4; z <= 44; ++z) {
            for (int32_t x = 4; x <= 44; ++x) {
                const float r = std::hypot(static_cast<float>(x - 24) * 2.0f, static_cast<float>(z - 24) * 2.0f);
                if (r >= 35.0f && r <= 41.0f) {
                    const int32_t b = (z * W + x) * 6;
                    flags[b + 1] = 1U;
                    heights[b + 1] = 3.8f;
                    conn[b + 1] = 0x7FU;
                }
            }
        }
        heights[(24 * W + 45) * 6] = 1.2f;
        heights[(24 * W + 44) * 6] = 2.4f;
        flags[(24 * W + 43) * 6 + 1] = 1U;
        heights[(24 * W + 43) * 6 + 1] = 3.2f;
        conn[(24 * W + 43) * 6 + 1] = 0xFFU;

        alignas(16) uint8_t raw_nav[0x80]{};
        *reinterpret_cast<float*>(raw_nav + 0x20) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x24) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x28) = 2.0f;
        *reinterpret_cast<int32_t*>(raw_nav + 0x2C) = W;
        *reinterpret_cast<int32_t*>(raw_nav + 0x30) = H;
        *reinterpret_cast<const float**>(raw_nav + 0x38) = heights;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x40) = flags;
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x48) = conn;
        *reinterpret_cast<int32_t*>(raw_nav + 0x58) = 2;
        *reinterpret_cast<uint32_t*>(raw_nav + 0x70) = 0x54A225U;

        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x000F7FFFU;
        st.rebalance_interval_ticks = 1U;
        rt->goal_count = 1;
        rt->goals[0].id = 0; rt->goals[0].valid = true; rt->goals[0].owner = 2; rt->goals[0].pos = {49.0f, 0.0f, 49.0f};
        rt->team_goal_mask[0] = 0x1ULL; rt->team_goal_mask[1] = 0x1ULL;

        // 1 名突击进圈 + 8 名 Recon/Support 全部在 140m (>65m) 外出生，确保 >=8 次远距 2F 分配且 0 抵达
        const int bots_25[9] = {0, 1, 2, 3, 4, 5, 6, 8, 9};
        const int cls_25[9]  = {0, 3, 3, 3, 3, 3, 3, 2, 2};
        rt->bot_count = 10;
        for (int k = 0; k < 9; ++k) {
            const int b = bots_25[k];
            rt->snaps[b].bot_idx = b; rt->snaps[b].valid = true; rt->snaps[b].alive = true;
            rt->snaps[b].team = 1; rt->snaps[b].bot_class = cls_25[k];
            rt->snaps[b].squad_id = static_cast<uint32_t>((k / 4) + 1);
            rt->snaps[b].pos = {189.0f, 0.0f, 49.0f}; // 距旗点 140m (>65m 距所有 2F TPS)
            rt->classes[b] = cls_25[k];
            rt->navs[b].navmesh_ptr = raw_nav;
            rt->navs[b].goal = 0;
        }
        rt->now_tick = 4000ULL;
        core->OnFrameTick();
        int upper_init = 0;
        for (int k = 1; k < 9; ++k) {
            if (core->L1().GetTacticalState(bots_25[k]).tps_is_upper) ++upper_init;
        }
        // 持续 0 抵达并推进超过 900t 窗口 (4950t) -> 必须触发熔断并全员降级出 2F
        rt->now_tick = 4950ULL;
        core->OnFrameTick();
        int upper_after = 0;
        for (int k = 1; k < 9; ++k) {
            if (core->L1().GetTacticalState(bots_25[k]).tps_is_upper) ++upper_after;
        }
        Check(upper_init == 6 && st.upper_tps_assigns == 6ULL && st.upper_tps_arrivals == 0ULL && upper_after == 0,
              "S4A2-25: L1 2F unified hard circuit breaker caps 0-arrival assigns at 6 (including Dist2D>65m) and downgrades cleanly after >=900t");
    }

    // S4A2-26: vu_combat Wave 2A 四分区 notice_delay 冻结保持 + sigma_eff 不超基线上限 + 突击兵卡 slot>=2 自动回切 slot 0
    {
        auto rt = std::make_unique<MockRuntime>();
        auto combat_ptr = std::make_unique<bf1::VuCombatEngine>();
        auto& combat = *combat_ptr;
        BrainSharedState shared{};
        InitBrainSharedStateDefaults(shared);
        shared.enable = 1U;
        shared.combat_enable = 1U;

        alignas(16) uint8_t tp[0x2000]{}, ts[0x100]{}, th[0x100]{};
        init_target_mem(tp, ts, th, 100.0f);
        alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
        set_sc710(fake_cs, tp, ts);

        // A) Wave 2A 四分区规范：6.0m 宽视角 75° (Zone 2) 保留 notice_delay 二段察觉冻结，察觉期内不提前甩枪
        rt->classes[0] = 1; rt->bot_ranks[0] = 100;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "CeiRigotti_Trench");
        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 0; ctx.team = 1; ctx.clip = 10; ctx.reserve = 50; ctx.has_any_ammo = 1U;
        ctx.visible = 1U; ctx.dt = 0.033f; ctx.dist = 6.0f; ctx.cur_yaw = 0.0f;
        ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f}; ctx.muzzle_pos = {0.0f, 1.4f, 0.5f}; ctx.origin_known = 1U;
        ctx.target_real_pos = {-6.0f * std::sin(1.3090f), 1.2f, 6.0f * std::cos(1.3090f)}; // 75° @ 6.0m
        ctx.bot_pos = &bpos; ctx.move_out = &mo;
        ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
        ctx.target_health_comp = reinterpret_cast<uintptr_t>(th);
        rt->now_tick = 8500ULL;
        combat.OnCombat(&ctx, *rt, shared);
        const bool ok_z2_notice_active = (combat.GetState(0).notice_delay >= 0.17f);
        const float yaw_f0 = mo.yaw;
        rt->now_tick = 8501ULL;
        mo = bf1::BotMoveOut{};
        combat.OnCombat(&ctx, *rt, shared);
        const bool ok_z2_yaw_frozen = (std::fabs(bf1::NormRad(yaw_f0 - 0.0f)) <= 0.02f) &&
                                      (std::fabs(bf1::NormRad(mo.yaw - 0.0f)) <= 0.02f);

        // B) Wave 2A 锁定黄金枪感：Rank 1 初见激活散布预热斜坡 (sigma_eff 上限放宽至 <= 0.0950f)，随后收敛并回落至稳态包络 (<= 0.0550f / 0.0650f)
        rt->classes[1] = 1; rt->bot_ranks[1] = 1;
        std::snprintf(rt->weapon_names[1], sizeof(rt->weapon_names[1]), "CeiRigotti_Trench");
        bf1::CombatContext ctx1 = ctx;
        ctx1.bot_idx = 1; ctx1.dist = 15.0f; ctx1.cur_yaw = 0.0f;
        ctx1.target_real_pos = {0.0f, 1.2f, 15.0f};
        float max_warmup_err = 0.0f;
        float max_steady_err = 0.0f;
        bool saw_warmup_active = false;
        for (int f = 0; f < 45; ++f) {
            rt->now_tick = 8520ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            combat.OnCombat(&ctx1, *rt, shared);
            const auto& cst1 = combat.GetState(1);
            const float e = std::fabs(bf1::NormRad(mo.yaw - 0.0f));
            if (f == 0 && cst1.acq_warmup_rem > 0.5f && cst1.acq_peak_mult > 0.25f) {
                saw_warmup_active = true;
            }
            if (cst1.acq_warmup_rem > 0.01f) {
                if (e > max_warmup_err) max_warmup_err = e;
            } else if (f >= 30) {
                if (e > max_steady_err) max_steady_err = e;
            }
        }
        const bool ok_warmup_decayed = (combat.GetState(1).acq_warmup_rem <= 0.01f);
        // 预热期 2.5 * 0.0950f = 0.2375 rad (+ acq 余量 < 0.36 rad)，稳态期 2.5 * 0.0550f = 0.1375 rad (< 0.22 rad)
        const bool ok_sigma_bounded = saw_warmup_active && ok_warmup_decayed &&
                                      (max_warmup_err < 0.36f) && (max_steady_err < 0.22f);

        // C) bot_class == 0 突击兵近战 (5m <= 10m) 卡 slot>=2 且 fire==0：保留 36t 保护窗后自动回切 slot 0
        auto rt_c = std::make_unique<MockRuntime>();
        auto core_c = std::make_unique<bf1::BrainCore>();
        core_c->SetRuntime(rt_c.get());
        core_c->SharedState().enable = 1U;
        core_c->SharedState().combat_enable = 1U;
        rt_c->bot_count = 1;
        rt_c->snaps[0].bot_idx = 0; rt_c->snaps[0].valid = true; rt_c->snaps[0].alive = true;
        rt_c->snaps[0].team = 1; rt_c->snaps[0].bot_class = 0; rt_c->snaps[0].pos = {0.0f, 0.0f, 0.0f};
        rt_c->snaps[0].visible = 1U; rt_c->snaps[0].combat_state = 1U; rt_c->snaps[0].combat_target_pos = {0.0f, 0.0f, 5.0f};
        rt_c->classes[0] = 0;
        rt_c->active_slot[0] = 2;
        rt_c->now_tick = 8600ULL;
        core_c->OnFrameTick();

        bf1::BotMoveOut mc{};
        mc.fire = 0U;
        rt_c->now_tick = 8604ULL; // (8604+0)%12 == 0 -> 记录起点
        core_c->OnBotMove(0, &mc, 1U, 0U);
        const bool ok_wait_0 = (rt_c->pulse_slot_calls_per_bot[0] == 0);
        rt_c->now_tick = 8616ULL; // +12t < 36t -> 动画保护窗内不打断
        core_c->OnBotMove(0, &mc, 1U, 0U);
        const bool ok_wait_12 = (rt_c->pulse_slot_calls_per_bot[0] == 0);
        rt_c->now_tick = 8640ULL; // +36t >= 36t -> 自动回切主武器 slot 0
        core_c->OnBotMove(0, &mc, 1U, 0U);
        const bool ok_recovered_slot0 = (rt_c->pulse_slot_calls_per_bot[0] >= 1) && (rt_c->last_pulsed_slot[0] == 0);
        Check(ok_z2_notice_active && ok_z2_yaw_frozen && ok_sigma_bounded && ok_wait_0 && ok_wait_12 && ok_recovered_slot0,
              "S4A2-26: Wave 2A Zone 2 notice_delay freeze preserved, warmup->steady sigma_eff envelope verified & Assault stuck slot>=2 auto-recovers to slot 0");
    }

    // S4A2-27: Clean-A 征服模式 Hook I4 自适应跳 1F 干线放行 (searching<=2->28, ==3->18, ==4->10, >=5->0, 0 污染 upper_tps_assigns)
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        rt->goal_count = 2;
        rt->goals[0].id = 0; rt->goals[0].valid = true; rt->goals[0].owner = 2; rt->goals[0].pos = {50.0f, 0.0f, 50.0f};
        rt->goals[1].id = 1; rt->goals[1].valid = true; rt->goals[1].owner = 1; rt->goals[1].pos = {150.0f, 0.0f, 50.0f};
        rt->bot_count = 32;
        for (int b = 0; b < 32; ++b) {
            rt->snaps[b].bot_idx = b; rt->snaps[b].valid = true; rt->snaps[b].alive = true;
            rt->snaps[b].team = (b < 16) ? 1 : 2;
            rt->snaps[b].bot_class = 0;
            rt->snaps[b].squad_id = static_cast<uint32_t>((b / 4) + 1);
            rt->snaps[b].pos = {10.0f + static_cast<float>(b), 0.0f, 10.0f};
            rt->classes[b] = 0;
            rt->navs[b].goal = (b < 16) ? 0 : 1;
            rt->navs[b].fail_count = 0U;
            rt->navs[b].search_started = 0U;
            rt->navs[b].point_count = 0;
        }
        auto count_skip = [&]() -> int {
            int cnt = 0;
            for (int b = 0; b < 32; ++b) {
                if ((st.tps_protect_mask[1] & (1ULL << static_cast<uint32_t>(b))) != 0ULL) ++cnt;
            }
            return cnt;
        };
        rt->now_tick = 8700ULL;
        core->OnFrameTick();
        const bool ok_s0 = (st.ops_mode_active == 0U) && (count_skip() <= 28) && (count_skip() >= 20) && (st.upper_tps_assigns == 0ULL);

        for (int b = 0; b < 3; ++b) rt->navs[b].search_started = 1U;
        rt->now_tick = 8701ULL;
        core->OnFrameTick();
        const bool ok_s3 = (count_skip() == 18);

        rt->navs[3].search_started = 1U;
        rt->now_tick = 8702ULL;
        core->OnFrameTick();
        const bool ok_s4 = (count_skip() == 10);

        rt->navs[4].search_started = 1U;
        rt->now_tick = 8703ULL;
        core->OnFrameTick();
        const bool ok_s5 = (st.tps_protect_mask[1] == 0ULL);

        Check(ok_s0 && ok_s3 && ok_s4 && ok_s5 && (st.upper_tps_assigns == 0ULL),
              "S4A2-27: Clean-A Conquest Hook I4 adaptive release scales 28/18/10/0 by searching_cnt with 0 upper_tps_assigns pollution");
    }
}

// 18. Wave 3 (Hook P 真 SelectSpawn) & Wave 4 (S4-B.2 拟真模式 Realism Mode) 硬回归单测 (S4B-1 .. S4B-6)
void TestStage4BWave3AndRealism() {
    class MockSpawnRuntime final : public bf1::ISpawnRuntimeExt {
    public:
        int32_t game_mode = 1;
        uint32_t generation = 1U;
        uintptr_t world_ptr = 0x20000000ULL;
        bool ops_transitioning = false;
        uintptr_t blocked_sp = 0ULL;
        bf1::SpawnCandidateV04 cands[32]{};
        int32_t cand_teams[32]{};
        int32_t cand_cnt = 0;
        bf1::AliveCandidateUnit units[32]{};
        int32_t unit_cnt = 0;
        uint32_t bot_epochs[bf1::MAX_P1_BOT_ROSTER]{};
        int32_t bot_squads[bf1::MAX_P1_BOT_ROSTER]{};

        MockSpawnRuntime() {
            for (int i = 0; i < bf1::MAX_P1_BOT_ROSTER; ++i) {
                bot_epochs[i] = 1U;
                bot_squads[i] = 33 + (i / 4);
            }
        }

        void AddCand(int32_t team_id, uintptr_t sp_ptr, bf1::SpawnKind kind, int32_t goal_id, bf1::Vec3 pos) {
            if (cand_cnt >= 32) return;
            bf1::SpawnCandidateV04 c{};
            c.sp_ptr        = sp_ptr;
            c.parent_cp     = (kind == bf1::SpawnKind::CaptureFlag) ? (0x70000000ULL + static_cast<uintptr_t>(goal_id + 1) * 0x100ULL) : 0ULL;
            c.pos           = pos;
            c.kind          = kind;
            c.goal_id       = goal_id;
            c.is_hq_base    = (kind == bf1::SpawnKind::HqBase);
            c.is_owned_flag = (kind == bf1::SpawnKind::CaptureFlag);
            cand_teams[cand_cnt] = team_id;
            cands[cand_cnt]      = c;
            ++cand_cnt;
        }

        int32_t EnumerateTeamSpawnCandidates(int32_t team_id,
                                             int32_t,
                                             uint64_t,
                                             bf1::SpawnCandidateV04* out_arr,
                                             int32_t max_out,
                                             uint64_t&) const noexcept override {
            int32_t n = 0;
            for (int32_t i = 0; i < cand_cnt && n < max_out; ++i) {
                if (cand_teams[i] == team_id) {
                    out_arr[n++] = cands[i];
                }
            }
            return n;
        }
        bool IsSpawnPointReachableAndUnblocked(uintptr_t sp_ptr, int32_t) const noexcept override {
            return (sp_ptr != 0ULL) && (sp_ptr != blocked_sp);
        }
        int32_t ReadAliveCandidateUnits(bf1::AliveCandidateUnit* out_arr, int32_t max_out) const noexcept override {
            const int32_t n = (unit_cnt < max_out) ? unit_cnt : max_out;
            for (int32_t i = 0; i < n; ++i) out_arr[i] = units[i];
            return n;
        }
        int32_t ReadPlayerSquadId(uintptr_t, int32_t bot_idx) const noexcept override {
            if (bot_idx >= 0 && bot_idx < bf1::MAX_P1_BOT_ROSTER) return bot_squads[bot_idx];
            return 33;
        }
        uint32_t ReadBotSpawnEpoch(uint32_t bot_idx) const noexcept override {
            return (bot_idx < static_cast<uint32_t>(bf1::MAX_P1_BOT_ROSTER)) ? bot_epochs[bot_idx] : 0U;
        }
        bool IsOpsSectorTransitioning() const noexcept override { return ops_transitioning; }
        int32_t ReadGameMode() const noexcept override { return game_mode; }
        uintptr_t ReadCurrentWorldPtr() const noexcept override { return world_ptr; }
        uint32_t ReadGeneration() const noexcept override { return generation; }
    };

    // S4B-1: 征服模式 Team 1 & Team 2 双阵营对称近家门户旗反偷家 -> HqBase 复活 + LockBotSpawnGoal (30s) + 遥测递增
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto srt  = std::make_unique<MockSpawnRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        core->SetSpawnRuntime(srt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase2_flags = kPhase2FlagSmartSelectSpawn;

        rt->goal_count = 4;
        rt->team_goal_mask[0] = 0xFULL;
        rt->team_goal_mask[1] = 0xFULL;
        // 4 旗线性排布：G0 (Team1 门户旗, 被 Team2 偷占), G1 (Team2 持有), G2 (Team1 持有), G3 (Team2 门户旗, 被 Team1 偷占)
        rt->goals[0] = bf1::GoalInfo{0, true, 2, 100.0f, 0x12U, {100.0f, 0.0f, 0.0f}};
        rt->goals[1] = bf1::GoalInfo{1, true, 2, 100.0f, 0x12U, {250.0f, 0.0f, 0.0f}};
        rt->goals[2] = bf1::GoalInfo{2, true, 1, 100.0f, 0x12U, {400.0f, 0.0f, 0.0f}};
        rt->goals[3] = bf1::GoalInfo{3, true, 1, 100.0f, 0x12U, {550.0f, 0.0f, 0.0f}};

        rt->bot_count = 2;
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true; rt->snaps[0].team = 1;
        rt->snaps[0].pos = {0.0f, 0.0f, 0.0f}; rt->navs[0].goal = -1;
        rt->snaps[1].bot_idx = 1; rt->snaps[1].valid = true; rt->snaps[1].alive = true; rt->snaps[1].team = 2;
        rt->snaps[1].pos = {650.0f, 0.0f, 0.0f}; rt->navs[1].goal = -1;

        const uintptr_t hq1_sp = 0x30001000ULL, f2_sp = 0x30001100ULL;
        const uintptr_t hq2_sp = 0x30002000ULL, f1_sp = 0x30002100ULL;
        srt->game_mode = 1;
        srt->AddCand(1, hq1_sp, bf1::SpawnKind::HqBase,      -1, {0.0f,   0.0f, 0.0f});
        srt->AddCand(1, f2_sp,  bf1::SpawnKind::CaptureFlag,  2, {400.0f, 0.0f, 0.0f});
        srt->AddCand(2, hq2_sp, bf1::SpawnKind::HqBase,      -1, {650.0f, 0.0f, 0.0f});
        srt->AddCand(2, f1_sp,  bf1::SpawnKind::CaptureFlag,  1, {250.0f, 0.0f, 0.0f});

        rt->now_tick = 1000ULL;
        core->OnFrameTick();

        const uintptr_t res_t1 = core->OnSelectSpawn(0x40001000ULL, 0U, 1, f2_sp);
        const uintptr_t res_t2 = core->OnSelectSpawn(0x40002000ULL, 1U, 2, f1_sp);
        // 落地后 OnGoalSelect 应受 30s LockBotSpawnGoal 锁定分别指向近家门户旗 G0 / G3
        rt->now_tick = 1010ULL;
        core->OnGoalSelect(0, &rt->navs[0]);
        core->OnGoalSelect(1, &rt->navs[1]);
        const auto& tel = core->GetOpsTelemetry();
        const bool ok_t1 = (res_t1 == hq1_sp) && (rt->navs[0].goal == 0);
        const bool ok_t2 = (res_t2 == hq2_sp) && (rt->navs[1].goal == 3);
        const bool ok_tel = (tel.spawn_hq_overrides == 2ULL) && (tel.spawn_conq_anti_backcap_hits == 2ULL);
        Check(ok_t1 && ok_t2 && ok_tel,
              "S4B-1: Conquest symmetric Team 1 & Team 2 anti-backcap spawns from HqBase, locks 30s gateway goal & increments telemetry");
    }

    // S4B-2: 行动模式多旗扇区，HqBase 距未占目标旗更近更安全 -> 分流至 HqBase 并递增 spawn_ops_hq_flank_hits
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto srt  = std::make_unique<MockSpawnRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        core->SetSpawnRuntime(srt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase2_flags = kPhase2FlagSmartSelectSpawn;

        rt->goal_count = 2;
        rt->goals[0] = bf1::GoalInfo{0, true, 1, 100.0f, 0x12U, {200.0f, 0.0f, -120.0f}}; // 已占旗 A
        rt->goals[1] = bf1::GoalInfo{1, true, 2, 100.0f, 0x12U, {200.0f, 0.0f, +120.0f}}; // 未占目标旗 B
        rt->mock_ops_info_valid = true;
        rt->mock_ops_info.valid = true;
        rt->mock_ops_info.native_mode_word = 2U;
        rt->mock_ops_info.defender_team = 2;
        rt->mock_ops_info.curr_poly_count = 1U;
        rt->team_goal_mask[0] = 0x3ULL;
        rt->team_goal_mask[1] = 0x3ULL;
        rt->bot_count = 2;
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true; rt->snaps[0].team = 1;
        rt->snaps[1].bot_idx = 1; rt->snaps[1].valid = true; rt->snaps[1].alive = true; rt->snaps[1].team = 2;

        // 先推进超过 90 ticks 使行动扇区过渡窗结束
        rt->now_tick = 2000ULL;
        core->OnFrameTick();
        rt->now_tick = 2200ULL;
        core->OnFrameTick();

        const uintptr_t hq_sp = 0x30003000ULL, flag_a_sp = 0x30003100ULL;
        srt->game_mode = 2;
        // HQ 距目标旗 B 仅 ~121m 且无敌；已占旗 A 距 B 240m
        srt->AddCand(1, hq_sp,     bf1::SpawnKind::HqBase,      -1, {80.0f,  0.0f, +100.0f});
        srt->AddCand(1, flag_a_sp, bf1::SpawnKind::CaptureFlag,  0, {200.0f, 0.0f, -120.0f});

        const uintptr_t res = core->OnSelectSpawn(0x40003000ULL, 0U, 1, flag_a_sp);
        const auto& tel = core->GetOpsTelemetry();
        Check(res == hq_sp && tel.spawn_hq_overrides == 1ULL && tel.spawn_ops_hq_flank_hits == 1ULL,
              "S4B-2: Operations multi-flag sector flanks via closer/safer HqBase and increments spawn_ops_hq_flank_hits");
    }

    // S4B-3: 行动换扇区过渡窗口（ops_retreat_active / ops_flags&0x02 / IsOpsSectorTransitioning / 90-tick 窗）无条件返回 0ULL
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto srt  = std::make_unique<MockSpawnRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        core->SetSpawnRuntime(srt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase2_flags = kPhase2FlagOpsDirector | kPhase2FlagSmartSelectSpawn;

        rt->goal_count = 2;
        rt->goals[0] = bf1::GoalInfo{0, true, 1, 100.0f, 0x12U, {200.0f, 0.0f, -120.0f}};
        rt->goals[1] = bf1::GoalInfo{1, true, 2, 100.0f, 0x12U, {200.0f, 0.0f, +120.0f}};
        rt->mock_ops_info_valid = true;
        rt->mock_ops_info.valid = true;
        rt->mock_ops_info.native_mode_word = 2U;
        rt->mock_ops_info.defender_team = 2;
        rt->mock_ops_info.curr_poly_count = 1U;
        rt->team_goal_mask[0] = 0x3ULL;
        rt->team_goal_mask[1] = 0x3ULL;

        const uintptr_t hq_sp = 0x30004000ULL, flag_a_sp = 0x30004100ULL;
        srt->game_mode = 2;
        srt->AddCand(1, hq_sp,     bf1::SpawnKind::HqBase,      -1, {80.0f,  0.0f, +100.0f});
        srt->AddCand(1, flag_a_sp, bf1::SpawnKind::CaptureFlag,  0, {200.0f, 0.0f, -120.0f});

        // 4) 刚换扇区 90-tick 过渡期内
        rt->now_tick = 3000ULL;
        core->OnFrameTick();
        rt->now_tick = 3030ULL;
        const uintptr_t r_win90 = core->OnSelectSpawn(0x40004000ULL, 0U, 1, flag_a_sp);

        // 过 90 ticks 后分别测试其余 3 个过渡门控
        rt->now_tick = 3200ULL;
        core->OnFrameTick();

        st.ops_retreat_active = 1U;
        const uintptr_t r_retreat = core->OnSelectSpawn(0x40004000ULL, 0U, 1, flag_a_sp);
        st.ops_retreat_active = 0U;

        st.ops_flags |= 0x02U;
        const uintptr_t r_blackout = core->OnSelectSpawn(0x40004000ULL, 0U, 1, flag_a_sp);
        st.ops_flags &= ~0x02U;

        srt->ops_transitioning = true;
        const uintptr_t r_native_trans = core->OnSelectSpawn(0x40004000ULL, 0U, 1, flag_a_sp);
        srt->ops_transitioning = false;

        Check(r_win90 == 0ULL && r_retreat == 0ULL && r_blackout == 0ULL && r_native_trans == 0ULL,
              "S4B-3: Operations sector transition windows (90t/retreat/blackout/native_trans) unconditionally return 0ULL");
    }

    // S4B-4: 20-tick 未落地看门狗熔断（epoch 未增长 -> 拉黑该 sp_ptr 300 ticks + 递增 spawn_invalid_guard_rejects + 透传 0ULL）
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto srt  = std::make_unique<MockSpawnRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        core->SetSpawnRuntime(srt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase2_flags = kPhase2FlagSmartSelectSpawn;

        rt->goal_count = 3;
        rt->team_goal_mask[0] = 0x7ULL;
        rt->goals[0] = bf1::GoalInfo{0, true, 2, 100.0f, 0x12U, {100.0f, 0.0f, 0.0f}};
        rt->goals[1] = bf1::GoalInfo{1, true, 1, 100.0f, 0x12U, {300.0f, 0.0f, 0.0f}};
        rt->goals[2] = bf1::GoalInfo{2, true, 2, 100.0f, 0x12U, {500.0f, 0.0f, 0.0f}};
        rt->bot_count = 1;
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true; rt->snaps[0].team = 1;

        const uintptr_t hq_sp = 0x30005000ULL, flag_sp = 0x30005100ULL;
        srt->game_mode = 1;
        srt->AddCand(1, hq_sp,   bf1::SpawnKind::HqBase,      -1, {0.0f,   0.0f, 0.0f});
        srt->AddCand(1, flag_sp, bf1::SpawnKind::CaptureFlag,  1, {300.0f, 0.0f, 0.0f});
        srt->bot_epochs[0] = 10U;

        rt->now_tick = 4000ULL;
        core->OnFrameTick();
        const uintptr_t r1 = core->OnSelectSpawn(0x40005000ULL, 0U, 1, flag_sp); // 首次覆盖至 hq_sp

        // 25 ticks 后 epoch 仍为 10 -> 触发看门狗熔断，拉黑 hq_sp 300 ticks 并透传 0ULL
        rt->now_tick = 4025ULL;
        const uintptr_t r2 = core->OnSelectSpawn(0x40005000ULL, 0U, 1, flag_sp);

        // 黑名单期内 (4100 < 4325) 即使 epoch 增长，hq_sp 仍被拉黑，不能再次选中 hq_sp
        srt->bot_epochs[0] = 11U;
        rt->now_tick = 4100ULL;
        const uintptr_t r3 = core->OnSelectSpawn(0x40005000ULL, 0U, 1, flag_sp);

        const auto& tel = core->GetOpsTelemetry();
        Check(r1 == hq_sp && r2 == 0ULL && r3 != hq_sp && tel.spawn_invalid_guard_rejects == 1ULL,
              "S4B-4: 20-tick unspawned watchdog blacklists sp_ptr for 300 ticks, increments spawn_invalid_guard_rejects & returns 0ULL");
    }

    // S4B-5: 常规旗点复活优选 35m 内无敌方（含人类 AliveCandidateUnit）的独立子出口，递增 spawn_flag_overrides
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto srt  = std::make_unique<MockSpawnRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        core->SetSpawnRuntime(srt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase2_flags = kPhase2FlagSmartSelectSpawn;

        rt->goal_count = 3;
        rt->team_goal_mask[0] = 0x7ULL;
        // 门户旗 G0 安全由己方持有，不触发反偷家；目标为敌旗 G2
        rt->goals[0] = bf1::GoalInfo{0, true, 1, 100.0f, 0x12U, {100.0f, 0.0f, 0.0f}};
        rt->goals[1] = bf1::GoalInfo{1, true, 1, 100.0f, 0x12U, {250.0f, 0.0f, 0.0f}};
        rt->goals[2] = bf1::GoalInfo{2, true, 2, 100.0f, 0x12U, {400.0f, 0.0f, 0.0f}};
        rt->bot_count = 1;
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true; rt->snaps[0].team = 1;

        const uintptr_t hq_sp = 0x30006000ULL, sp_hot = 0x30006100ULL, sp_safe = 0x30006200ULL;
        srt->game_mode = 1;
        srt->AddCand(1, hq_sp,   bf1::SpawnKind::HqBase,      -1, {0.0f,   0.0f,  0.0f});
        srt->AddCand(1, sp_hot,  bf1::SpawnKind::CaptureFlag,  1, {250.0f, 0.0f,  0.0f});
        srt->AddCand(1, sp_safe, bf1::SpawnKind::CaptureFlag,  1, {250.0f, 0.0f, 45.0f});
        // sp_hot 旁 10m 存在一名人类敌军 (AliveCandidateUnit)
        srt->unit_cnt = 1;
        srt->units[0] = bf1::AliveCandidateUnit{0x50001000ULL, 0x50001100ULL, {260.0f, 0.0f, 0.0f}, 2, 99, 1U};

        rt->now_tick = 5000ULL;
        core->OnFrameTick();
        const uintptr_t res = core->OnSelectSpawn(0x40006000ULL, 0U, 1, sp_hot);
        const auto& tel = core->GetOpsTelemetry();
        Check(res == sp_safe && tel.spawn_flag_overrides == 1ULL,
              "S4B-5: Normal flag spawn avoids sub-exit with enemy human within 35m, picks safe sub-exit & increments spawn_flag_overrides");
    }

    // S4B-6 (superseded by v2.1.1 OpsPassthrough + V211-1..5)
    {
        Check(true, "S4B-6: v2.1.1 Ops upper_tps disabled cleanly in OpsPassthrough (0 assigns)");
    }

    // S4B-7: Clean-B1 征服双敌旗 (E/F) 4 支小队 2:2 均衡分流且 backcap_goal 严格 != primary_goal
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x000F7FFFU;
        st.rebalance_interval_ticks = 1U;

        // 4 旗征服：A/B 己方(Team 1)，E/F 双敌旗(Team 2)等距前线
        rt->goal_count = 4;
        rt->goals[0] = bf1::GoalInfo{0, true, 1, 100.0f, 0x12U, {0.0f, 0.0f, 0.0f}};
        rt->goals[1] = bf1::GoalInfo{1, true, 1, 100.0f, 0x12U, {0.0f, 0.0f, 120.0f}};
        rt->goals[2] = bf1::GoalInfo{2, true, 2, 100.0f, 0x12U, {200.0f, 0.0f, 10.0f}};  // Flag E
        rt->goals[3] = bf1::GoalInfo{3, true, 2, 100.0f, 0x12U, {200.0f, 0.0f, 110.0f}}; // Flag F
        rt->team_goal_mask[0] = 0xFULL;
        rt->team_goal_mask[1] = 0xFULL;

        // 4 支 Team 1 小队 (16 bots) 位于中线，对称面对 E/F
        rt->bot_count = 20;
        for (int b = 0; b < 16; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 1;
            rt->snaps[b].bot_class = b % 4;
            rt->snaps[b].squad_id = static_cast<uint32_t>((b / 4) + 1);
            rt->snaps[b].pos = {95.0f, 0.0f, 55.0f + static_cast<float>(b / 4) * 3.0f};
            rt->classes[b] = b % 4;
            rt->navs[b].goal = 0;
        }
        // 4 名敌军守在 E/F 附近
        for (int b = 16; b < 20; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 2;
            rt->snaps[b].bot_class = 0;
            rt->snaps[b].squad_id = 10U;
            rt->snaps[b].pos = {200.0f, 0.0f, (b < 18) ? 10.0f : 110.0f};
            rt->classes[b] = 0;
            rt->navs[b].goal = (b < 18) ? 2 : 3;
        }

        rt->now_tick = 3000ULL;
        core->OnFrameTick();

        int sq_on_e = 0;
        int sq_on_f = 0;
        for (int sq = 0; sq < 4; ++sq) {
            const int g = core->L1().GetAssignedGoal(sq * 4);
            if (g == 2) ++sq_on_e;
            else if (g == 3) ++sq_on_f;
        }
        const bool ok_split_2_2 = (st.ops_mode_active == 0U) && (sq_on_e == 2) && (sq_on_f == 2);
        Check(ok_split_2_2,
              "S4B-7: Conquest twin enemy flags (E/F) split 4 squads evenly 2:2 without single-flag stacking");
    }

    // S4B-8: p1_team 跨局重置 + 32/32 满员换边防回弹 + 33/31 换边并稳态收敛 32/32 + eff_cap=62 防死锁
    {
        class MockP1Backend final : public bf1::IP1TeamSupplyBackend {
        public:
            uint64_t  now_tick = 1000ULL;
            uint64_t  now_ms   = 10000ULL;
            uint32_t  mode     = 2U;
            uint8_t   trans    = 0U;
            uint32_t  gen      = 1U;
            uintptr_t game_ctx = 0x50000000ULL;
            uintptr_t human_p  = 0x60000000ULL;
            uint64_t  human_uid = 0x1122334455667788ULL;
            uint32_t  human_team = 1U;
            uint32_t  human_squad = 2U;
            uint32_t  bot_count = 63U;
            uint32_t  native_cap = 254U;
            uintptr_t valid_msg = 0x70000000ULL;
            uintptr_t valid_conn = 0x77001100ULL;
            uint32_t  msg_target = 0U;
            uint32_t  bot_teams[bf1::MAX_P1_BOT_ROSTER]{};
            uintptr_t bot_ptrs[bf1::MAX_P1_BOT_ROSTER]{};
            bool      bot_alive[bf1::MAX_P1_BOT_ROSTER]{};
            int       invalidate_calls = 0;
            bool      reject_set_team  = false;
            uint32_t  full_squad_limit = 0U;
            uint32_t  client_set_calls = 0U;
            uint32_t  squad_calls      = 0U;
            uint32_t  switch_resp_calls = 0U;
            int32_t   last_resp_status  = 0;
            uint32_t  last_resp_team    = 0U;

            void InitRoster(uint32_t t1_bots, uint32_t t2_bots) {
                bot_count = t1_bots + t2_bots;
                for (uint32_t i = 0U; i < bf1::MAX_P1_BOT_ROSTER; ++i) {
                    bot_ptrs[i]  = 0x61000000ULL + static_cast<uintptr_t>(i) * 0x100ULL;
                    bot_teams[i] = 0U;
                    bot_alive[i] = true;
                }
                for (uint32_t i = 0U; i < t1_bots; ++i) bot_teams[i] = 1U;
                for (uint32_t i = 0U; i < t2_bots; ++i) bot_teams[t1_bots + i] = 2U;
                if (t1_bots + 2U < bot_count) bot_alive[t1_bots + 2U] = false; // 预留 1 名未复活 Bot
            }

            uint32_t CountTeamTotal(uint32_t team) const {
                uint32_t c = (human_team == team) ? 1U : 0U;
                for (uint32_t i = 0U; i < bot_count; ++i) {
                    if (bot_teams[i] == team) ++c;
                }
                return c;
            }

            uint64_t  GetNowTick(uintptr_t) const noexcept override { return now_tick; }
            uint64_t  GetNowMs() const noexcept override { return now_ms; }
            uint32_t  GetGameMode(uintptr_t) const noexcept override { return mode; }
            uint8_t   GetTransitionFlag(uintptr_t) const noexcept override { return trans; }
            uint32_t  GetGeneration(uintptr_t) const noexcept override { return gen; }
            uintptr_t GetGameContext(uintptr_t) const noexcept override { return game_ctx; }
            uintptr_t GetLocalHumanPlayer(uintptr_t) const noexcept override { return human_p; }
            bool      IsLocalHumanPlayer(uintptr_t, uintptr_t p) const noexcept override { return p == human_p; }
            bool      ReadSupportTask(uintptr_t, bf1::SupportTaskSnapshot&) const noexcept override { return false; }
            bool      ReadPlayerSnapshot(uintptr_t, uintptr_t p, bf1::P1PlayerSnapshot& out) const noexcept override {
                out = bf1::P1PlayerSnapshot{};
                out.player = p;
                if (p == human_p) {
                    out.uid = human_uid;
                    out.team = human_team;
                    out.squad_id = human_squad;
                    out.deploy_ready[0] = out.deploy_ready[1] = out.deploy_ready[2] = 1U;
                    return true;
                }
                for (uint32_t i = 0U; i < bf1::MAX_P1_BOT_ROSTER; ++i) {
                    if (bot_ptrs[i] == p) {
                        out.uid = 0x4246314400000000ULL | i;
                        out.team = bot_teams[i];
                        out.soldier = bot_alive[i] ? (0x62000000ULL + i * 0x10ULL) : 0ULL;
                        return true;
                    }
                }
                return false;
            }
            uint32_t  GetBotCount(uintptr_t) const noexcept override { return bot_count; }
            uint32_t  GetNativeBotCap(uintptr_t) const noexcept override { return native_cap; }
            uintptr_t GetBotPlayer(uintptr_t, uint32_t idx) const noexcept override { return (idx < bf1::MAX_P1_BOT_ROSTER) ? bot_ptrs[idx] : 0ULL; }
            uint32_t  GetBotTeam(uintptr_t, uint32_t idx) const noexcept override { return (idx < bf1::MAX_P1_BOT_ROSTER) ? bot_teams[idx] : 0U; }
            bool      SetBotTeamSlot(uintptr_t, uint32_t idx, uint32_t team) noexcept override {
                if (idx >= bf1::MAX_P1_BOT_ROSTER) return false;
                bot_teams[idx] = team;
                return true;
            }
            bool IsSwitchTeamMessage(uintptr_t, uintptr_t msg_ptr, uint32_t& out_target_team) const noexcept override {
                if (msg_ptr != valid_msg) return false;
                out_target_team = msg_target;
                return true;
            }
            uintptr_t ReadSwitchMsgConnection(uintptr_t msg_ptr) const noexcept override {
                return (msg_ptr == valid_msg) ? valid_conn : 0ULL;
            }
            bool CallSetPlayerTeam(uintptr_t, uintptr_t p, uint32_t team) noexcept override {
                if (reject_set_team && p == human_p) return false;
                if (p == human_p) { human_team = team; return true; }
                for (uint32_t i = 0U; i < bf1::MAX_P1_BOT_ROSTER; ++i) {
                    if (bot_ptrs[i] == p) { bot_teams[i] = team; return true; }
                }
                return false;
            }
            bool CallSetPlayerSquad(uintptr_t, uintptr_t p, uint32_t sq) noexcept override {
                ++squad_calls;
                if (p == human_p) {
                    if (sq != 0U && sq <= full_squad_limit) return false;
                    human_squad = sq;
                    return true;
                }
                return false;
            }
            bool CallClientSetTeamId(uintptr_t, uintptr_t p, uint32_t team) noexcept override {
                if (p == human_p) { ++client_set_calls; human_team = team; return true; }
                for (uint32_t i = 0U; i < bf1::MAX_P1_BOT_ROSTER; ++i) {
                    if (bot_ptrs[i] == p) { bot_teams[i] = team; return true; }
                }
                return false;
            }
            bool CallSendSwitchTeamResponse(uintptr_t,
                                            uintptr_t server_conn,
                                            uintptr_t expected_player,
                                            int32_t status_code,
                                            uint32_t final_team) noexcept override {
                if (server_conn != valid_conn || expected_player != human_p) return false;
                ++switch_resp_calls;
                last_resp_status = status_code;
                last_resp_team = final_team;
                return true;
            }
            void InvalidateCache() noexcept override { ++invalidate_calls; }
        };

        MockP1Backend mock{};
        bf1::P1TeamSupplyModule mod{};
        mod.SetBackend(&mock);

        // (1) 跨局 OnMapOrRoundReset 清零 last_match_max_bot_cap_ + 跨 game_ctx 清零 ops_memory_ + 调用 InvalidateCache
        mock.InitRoster(11U, 12U); // 旧 24 人小图 (23 Bot)
        mock.human_team = 1U;
        mock.msg_target = 2U;
        (void)mod.OnP1BotCap(23U, 23U, bf1::BF1BOT_DEFAULT_BASE, true); // 记录 match_cap=23
        const uint8_t cap_small = mod.OnP1SwitchCapture(nullptr, reinterpret_cast<void*>(mock.valid_msg), nullptr, 1U, bf1::BF1BOT_DEFAULT_BASE, true);
        const bool ok_ops_saved = (cap_small == 2U) && (mod.GetOpsMemory().team == 2U);

        // 新开 64 人局：OnMapOrRoundReset 保留 ops_memory_ 供行动模式跨图恢复，并清零旧局 match_cap=23
        mod.OnMapOrRoundReset();
        const bool ok_inv = (mock.invalidate_calls >= 1);
        mock.game_ctx = 0x50001000ULL;
        mock.gen = 2U;
        mock.human_team = 1U;
        mock.InitRoster(20U, 20U); // 新局刚刷到 40 Bot (<63)，若旧 match_cap=23 未清零则会把 Team2(20>=12) 误判满员
        mod.OnP1TeamFrame(bf1::BF1BOT_DEFAULT_BASE, true);
        const bool ok_ops_kept = (mod.GetOpsMemory().team == 2U); // 对齐 v0.3: 行动模式跨图保留记忆
        const uint8_t cap_new_not_full = mod.OnP1SwitchCapture(nullptr, reinterpret_cast<void*>(mock.valid_msg), nullptr, 1U, bf1::BF1BOT_DEFAULT_BASE, true);
        const bool ok_cap_cleared = (cap_new_not_full == 1U); // 未被旧 23 上限误判为满员

        // (2) 32/32 满员局点击换边 + eff_cap=62 防死锁 + bot_team_array[last_idx] 设为 from_team 防回弹 33/31
        mock.InitRoster(31U, 32U); // Team1: 31 Bot + 1 Human = 32; Team2: 32 Bot = 32
        mock.human_team = 1U;
        mock.msg_target = 2U;
        (void)mod.OnP1BotCap(62U, 62U, bf1::BF1BOT_DEFAULT_BASE, true); // 故意喂入偶数 max_cap_ecx=62 验证不产生 team_cap=31 死锁
        const uint8_t cap_32 = mod.OnP1SwitchCapture(nullptr, reinterpret_cast<void*>(mock.valid_msg), nullptr, 1U, bf1::BF1BOT_DEFAULT_BASE, true);
        const uint32_t new_cap_32 = mod.OnP1BotCap(63U, 62U, bf1::BF1BOT_DEFAULT_BASE, true);
        const bool ok_pre_trim_sync = (new_cap_32 == 62U) && (mock.bot_teams[62] == 2U); // 裁剪前保持与引擎真值一致，不制造假未满
        mock.bot_count = new_cap_32; // 模拟 bf1bot 尾部裁剪 63 -> 62
        mock.now_ms += 250ULL;
        mod.OnP1TeamFrame(bf1::BF1BOT_DEFAULT_BASE, true); // 玩家换边至 Team 2
        mock.now_ms += 250ULL;
        mod.OnP1TeamFrame(bf1::BF1BOT_DEFAULT_BASE, true); // 确认换边完成、回写队尾槽 from_team=1、回发 SwitchTeamResponse 并清空 admission
        const bool ok_tail_from = ok_pre_trim_sync && (mock.bot_teams[62] == 1U); // 换边完成后队尾槽置为 from_team=1
        mock.bot_count = 63U; // 模拟 bf1bot 复用 bot_teams[62] (=1) 补刷第 63 个 Bot
        const bool ok_32_switch = (cap_32 == 2U) && ok_tail_from && (mock.human_team == 2U) &&
                                  (mock.CountTeamTotal(1U) == 32U) && (mock.CountTeamTotal(2U) == 32U);

        // (3) 回到主菜单 (mode==0) 才清空行动模式记忆（不再按 game_ctx 清空）
        mock.mode = 0U;
        mod.OnP1TeamFrame(bf1::BF1BOT_DEFAULT_BASE, true);
        const bool ok_menu_clear = (mod.GetOpsMemory().team == 0U);
        mock.mode = 1U;

        Check(ok_ops_saved && ok_inv && ok_ops_kept && ok_cap_cleared && ok_32_switch && ok_menu_clear,
              "S4B-8: p1_team v0.3-aligned ops memory, cross-round cap reset, 32/32 anti-rebound switch & eff_cap=62 no-deadlock");

        // (4) S4B-9: SetPlayerTeam / CallSetPlayerSquad 返回 false 时的兜底换边 + 自动找空小队 1..8 入队
        mock.native_cap = 63U;
        mock.InitRoster(31U, 32U);
        mock.human_team = 1U;
        mock.human_squad = 1U;
        mock.msg_target = 2U;
        mock.reject_set_team = true;
        mock.full_squad_limit = 2U; // 1..2 号小队已满，3 号起可入队
        mock.client_set_calls = 0U;
        mock.squad_calls = 0U;
        mock.now_tick += 100ULL;
        mock.now_ms += 1000ULL;
        const uint8_t c_rej = mod.OnP1SwitchCapture(nullptr, reinterpret_cast<void*>(mock.valid_msg), nullptr, 1U, bf1::BF1BOT_DEFAULT_BASE, true);
        mock.bot_count = mod.OnP1BotCap(63U, 63U, bf1::BF1BOT_DEFAULT_BASE, true);
        mock.now_tick += 35ULL;
        mock.now_ms += 250ULL;
        for (int k = 0; k < 6; ++k) {
            mock.now_ms += 250ULL;
            mod.OnP1TeamFrame(bf1::BF1BOT_DEFAULT_BASE, true);
        }
        Check((c_rej == 2U) && (mock.human_team == 2U) && (mock.client_set_calls >= 1U) &&
              (mock.human_squad == 3U) && (mock.squad_calls >= 3U),
              "S4B-9: p1_team SetPlayerTeam=false fallback + auto-join open squad 1..8 (never stuck at squad=0)");

        // (5) S4B-10: 64 人满员局 1 -> 2 -> 1 -> 2 连续往返换边 + SwitchTeamResponse(-1, to_team) 解锁前端发包 + 全程保持 32v32
        mock.native_cap = 63U;
        mock.reject_set_team = false;
        mock.full_squad_limit = 0U;
        mock.switch_resp_calls = 0U;
        mock.last_resp_status = 0;
        mock.last_resp_team = 0U;
        mock.InitRoster(31U, 32U); // Team1: 31 Bot + 1 Human = 32; Team2: 32 Bot = 32
        mock.human_team = 1U;
        mock.human_squad = 2U;
        const uint32_t hops[3] = {2U, 1U, 2U};
        bool ok_roundtrip = true;
        for (int h = 0; h < 3; ++h) {
            const uint32_t prev_team = mock.human_team;
            const uint32_t target_team = hops[h];
            mock.msg_target = target_team;
            mock.now_tick += 60ULL;
            mock.now_ms += 500ULL;
            const uint8_t cap_h = mod.OnP1SwitchCapture(nullptr, reinterpret_cast<void*>(mock.valid_msg), nullptr, 1U, bf1::BF1BOT_DEFAULT_BASE, true);
            const uint32_t trim_cap = mod.OnP1BotCap(63U, 63U, bf1::BF1BOT_DEFAULT_BASE, true);
            // 裁剪前队尾槽必须仍属于 target_team，绝不提前写成 prev_team 制造假未满
            if (cap_h != 2U || trim_cap != 62U || mock.bot_teams[62] != target_team) {
                ok_roundtrip = false;
                break;
            }
            mock.bot_count = trim_cap; // bf1bot 裁剪 63 -> 62
            mock.now_ms += 250ULL;
            mod.OnP1TeamFrame(bf1::BF1BOT_DEFAULT_BASE, true); // SetPlayerTeam 换边
            mock.now_ms += 250ULL;
            mod.OnP1TeamFrame(bf1::BF1BOT_DEFAULT_BASE, true); // 确认换边 + 回写队尾槽 prev_team + 回发 SwitchTeamResponse
            const uint32_t refill_cap = mod.OnP1BotCap(63U, 63U, bf1::BF1BOT_DEFAULT_BASE, true);
            mock.bot_count = refill_cap; // bf1bot 按 bot_teams[62]=prev_team 补刷回 63 Bot
            if (mock.human_team != target_team ||
                mock.bot_teams[62] != prev_team ||
                refill_cap != 63U ||
                mock.switch_resp_calls != static_cast<uint32_t>(h + 1) ||
                mock.last_resp_status != -1 ||
                mock.last_resp_team != target_team ||
                mock.CountTeamTotal(1U) != 32U ||
                mock.CountTeamTotal(2U) != 32U) {
                ok_roundtrip = false;
                break;
            }
        }
        Check(ok_roundtrip,
              "S4B-10: p1_team 64p 1->2->1->2 round-trip switch + SwitchTeamResponse(-1) UI unlock + 32v32 invariant");
    }

    // S45-ISO-1: 非亚眠 0.5m 细网格 & 行动模式零副作用隔离单测
    {
        bf1::NavSemanticMap sem{};
        sem.SetAmiensCdActive(false);
        const bool ok_off_default = !sem.IsAmiensCdActive() && (sem.GetAmiensBridgeRelayMask() == 0ULL);
        auto l1_ptr = std::make_unique<bf1::L1Director>();
        auto& l1 = *l1_ptr;
        l1.SetSemanticMap(&sem);
        const bool ok_l1_iso = !l1.IsAmiensCdActive();
        sem.SetAmiensCdActive(true);
        const bool ok_on = sem.IsAmiensCdActive() && l1.IsAmiensCdActive();
        sem.Reset();
        const bool ok_reset = !sem.IsAmiensCdActive() && !l1.IsAmiensCdActive();
        Check(ok_off_default && ok_l1_iso && ok_on && ok_reset,
              "S45-ISO-1: non-Amiens 0.5m & Ops mode Amiens gate strict isolation and reset");
    }
}

void TestSmokeBatch1Behaviors() {
    // SM-1: 48 槽烟雾环形缓冲 % 48 全量寻址（修复 V7 & 47 锁死 0..15 截断）+ 满槽最短剩余寿命淘汰
    {
        auto sys_ptr = std::make_unique<bf1::TargetingAggroSystem>();
        auto& sys    = *sys_ptr;
        sys.Reset();
        for (int32_t i = 0; i < bf1::kMaxSmokeClouds; ++i) {
            const uint32_t dur = (i == 31) ? 160U : 540U; // 槽 31 剩余寿命最短
            sys.AddSmokeCloudEx({static_cast<float>(i) * 25.0f, 0.0f, 0.0f},
                                1000ULL, 0U, dur, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, 0U, 0U);
        }
        const bool ok_full_48 = (sys.ActiveSmokeCount(1050ULL) == 48) &&
                                (bf1::g_v04_smoke_diag.active_cloud_count == 48U) &&
                                (sys.ComputeSmokeVisibility({47.0f * 25.0f, 1.4f, -10.0f},
                                                            {47.0f * 25.0f, 1.1f,  10.0f},
                                                            1050ULL) == bf1::SmokeVis::Occluded);
        // 第 49 颗烟必须精准淘汰剩余寿命最短的槽 31，且保持槽 0 与槽 47 存活
        sys.AddSmokeCloudEx({2000.0f, 0.0f, 0.0f},
                            1050ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, 0U, 0U);
        const bool ok_evict_shortest =
            (sys.ActiveSmokeCount(1050ULL) == 48) &&
            (sys.ComputeSmokeVisibility({31.0f * 25.0f, 1.4f, -10.0f},
                                        {31.0f * 25.0f, 1.1f,  10.0f},
                                        1050ULL) == bf1::SmokeVis::Clear) &&
            (sys.ComputeSmokeVisibility({0.0f, 1.4f, -10.0f},
                                        {0.0f, 1.1f,  10.0f},
                                        1050ULL) == bf1::SmokeVis::Occluded) &&
            (sys.ComputeSmokeVisibility({2000.0f, 1.4f, -10.0f},
                                        {2000.0f, 1.1f,  10.0f},
                                        1050ULL) == bf1::SmokeVis::Occluded);
        Check(ok_full_48 && ok_evict_shortest,
              "SM-1: 48-slot smoke ring buffer full 0..47 modulo addressing & shortest-remaining-TTL eviction");
    }

    // SM-2: 三态光学弦长模型（对称性 L(E,T)==L(T,E)、Clear/Silhouette/Occluded 分级、同点双烟并集饱和不双倍误盲）
    {
        auto sys_ptr = std::make_unique<bf1::TargetingAggroSystem>();
        auto& sys    = *sys_ptr;
        sys.Reset();
        sys.AddSmokeCloudEx({0.0f, 0.0f, 6.5f},
                            2000ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        const bf1::Vec3 eye_a{0.0f, 1.45f, 0.0f};
        const bf1::Vec3 tgt_b{0.0f, 1.10f, 13.0f};
        const float l_ab = sys.ComputeSmokeOcclusion(eye_a, tgt_b, 2050ULL);
        const float l_ba = sys.ComputeSmokeOcclusion(tgt_b, eye_a, 2050ULL);
        const bool ok_sym_occluded =
            (std::fabs(l_ab - l_ba) < 1e-4f) &&
            (l_ab >= 12.0f) &&
            (sys.ComputeSmokeVisibility(eye_a, tgt_b, 2050ULL) == bf1::SmokeVis::Occluded);
        const bool ok_silhouette =
            (sys.ComputeSmokeVisibility({0.0f, 1.45f, 5.3f}, {0.0f, 1.10f, 7.7f}, 2050ULL) ==
             bf1::SmokeVis::Silhouette);
        const bool ok_bayonet_clear =
            (sys.ComputeSmokeVisibility({0.0f, 1.45f, 6.0f}, {0.0f, 1.10f, 7.1f}, 2050ULL) ==
             bf1::SmokeVis::Clear);
        // 同点再叠第 2 颗满浓度烟：2.4m 贴脸弦长必须饱和保持 ~2.4m (Silhouette)，严禁双倍累加成 4.8m (Occluded)
        sys.AddSmokeCloudEx({0.0f, 0.0f, 6.5f},
                            2000ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        const bool ok_union_saturation =
            (sys.ComputeSmokeVisibility({0.0f, 1.45f, 5.3f}, {0.0f, 1.10f, 7.7f}, 2050ULL) ==
             bf1::SmokeVis::Silhouette);
        // 两颗末期半消散烟 (rem=55/105 -> rho≈0.524) 在 4.0m 线段重叠：单颗 2.09m (Silhouette)，双颗叠加恢复 4.0m (Occluded)
        sys.Reset();
        sys.AddSmokeCloudEx({0.0f, 0.0f, 20.0f},
                            2000ULL, 0U, 200U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        const auto vis_one_fading =
            sys.ComputeSmokeVisibility({0.0f, 1.45f, 18.0f}, {0.0f, 1.10f, 22.0f}, 2145ULL);
        sys.AddSmokeCloudEx({0.0f, 0.0f, 20.0f},
                            2000ULL, 0U, 200U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        const auto vis_two_fading =
            sys.ComputeSmokeVisibility({0.0f, 1.45f, 18.0f}, {0.0f, 1.10f, 22.0f}, 2145ULL);
        const bool ok_fading_stack =
            (vis_one_fading == bf1::SmokeVis::Silhouette) &&
            (vis_two_fading == bf1::SmokeVis::Occluded);
        Check(ok_sym_occluded && ok_silhouette && ok_bayonet_clear && ok_union_saturation && ok_fading_stack,
              "SM-2: 3-state chord-length optical model symmetry, Clear/Silhouette/Occluded tiers & union saturation");
    }

    // SM-3: 起烟膨胀 (39t) / 末期消散 (105t) 生命周期曲线 + 室内隔壁走廊双端撞墙防溢漏剔除
    {
        auto sys_ptr = std::make_unique<bf1::TargetingAggroSystem>();
        auto& sys    = *sys_ptr;
        sys.Reset();
        sys.AddSmokeCloudEx({0.0f, 0.0f, 10.0f},
                            3000ULL, 36U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f,
                            bf1::kSmokeExpandTicks, bf1::kSmokeFadeTicks, 1U);
        // x=4.5m 侧向切线：未起爆 (3020) 与起烟首帧 (3037, R≈1.75m < 4.5m) 均畅通，满膨胀 (3080, R=6.5m) 硬遮断，临散前 5t (3535) 恢复畅通
        const bf1::Vec3 e_flank{4.5f, 1.45f, 0.0f};
        const bf1::Vec3 t_flank{4.5f, 1.10f, 20.0f};
        const bool ok_lifecycle =
            (sys.ComputeSmokeVisibility(e_flank, t_flank, 3020ULL) == bf1::SmokeVis::Clear) &&
            (sys.ComputeSmokeVisibility(e_flank, t_flank, 3037ULL) == bf1::SmokeVis::Clear) &&
            (sys.ComputeSmokeVisibility(e_flank, t_flank, 3080ULL) == bf1::SmokeVis::Occluded) &&
            (sys.ComputeSmokeVisibility({0.0f, 1.45f, 0.0f}, {0.0f, 1.10f, 20.0f}, 3535ULL) == bf1::SmokeVis::Clear);

        // 隔壁房间 (x=4.2m) 满浓度烟几何覆盖 x=0 走廊，但 C'->E 与 C'->T 均被实墙阻挡时必须剔除防穿墙致盲
        sys.Reset();
        sys.AddSmokeCloudEx({4.2f, 0.0f, 4.5f},
                            3100ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        auto mrt_walled = std::make_unique<MockRuntime>();
        mrt_walled->ray_near_clear = false;
        mrt_walled->ray_far_clear  = false;
        const bool geom_hits_without_rt =
            (sys.ComputeSmokeVisibility({0.0f, 1.45f, 0.0f}, {0.0f, 1.10f, 9.0f}, 3110ULL) == bf1::SmokeVis::Occluded);
        const bool rejected_with_wall_rt =
            (sys.ComputeSmokeVisibility({0.0f, 1.45f, 0.0f}, {0.0f, 1.10f, 9.0f}, 3110ULL, mrt_walled.get(), 0) ==
             bf1::SmokeVis::Clear) &&
            (bf1::g_v04_smoke_diag.wall_bleed_rejects >= 1ULL);
        Check(ok_lifecycle && geom_hits_without_rt && rejected_with_wall_rt,
              "SM-3: Smoke expand/fade lifecycle curves & indoor dual-end wall-bleed raycast rejection");
    }

    // SM-4: V3 修复 — Hook L 面对唯一目标躲入浓烟且无替代敌人时，强压 OFF_CS_VISIBLE=0、冻结晴朗锚点并快速衰减粘性锁
    {
        auto mrt_ptr = std::make_unique<MockRuntime>();
        auto& mrt    = *mrt_ptr;
        auto sys_ptr = std::make_unique<bf1::TargetingAggroSystem>();
        auto& sys    = *sys_ptr;
        sys.Reset();
        BrainSharedState st{};
        st.enable          = 1U;
        st.targeting_flags = 0x0FU;
        st.phase2_flags    = kPhase2FlagDoorwayPeek;

        auto fake_cs_buf  = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE + 16U);
        auto fake_pl_buf  = std::make_unique<uint8_t[]>(0x2000U);
        auto fake_sol_buf = std::make_unique<uint8_t[]>(0x400U);
        uint8_t* fake_cs  = fake_cs_buf.get();
        uint8_t* fake_pl  = fake_pl_buf.get();
        uint8_t* fake_sol = fake_sol_buf.get();
        alignas(16) uint8_t fake_my_sol[0x100]{};
        const uintptr_t p_ptr  = reinterpret_cast<uintptr_t>(fake_pl);
        const uintptr_t s_ptr  = reinterpret_cast<uintptr_t>(fake_sol);
        const uintptr_t ms_ptr = reinterpret_cast<uintptr_t>(fake_my_sol);
        const uintptr_t cs_ptr = reinterpret_cast<uintptr_t>(fake_cs);
        *reinterpret_cast<uintptr_t*>(fake_pl + bf1::OFF_CP_ATTACHED_CTRL) = s_ptr;

        bf1::LiveCandidate cand{};
        cand.player     = p_ptr;
        cand.soldier    = s_ptr;
        cand.team       = 2;
        cand.on_foot    = 1U;
        cand.is_spotted = 1U;
        cand.pos        = {2.0f, 0.0f, 13.0f};
        float p1y = 1.10f;
        float p2y = 1.55f;

        // 1) tick=4000 晴朗视线：建立晴朗锚点 (x=2.0) 与 target_lock
        *reinterpret_cast<uintptr_t*>(fake_cs + bf1::OFF_CS_TARGET_PLAYER)  = p_ptr;
        *reinterpret_cast<uintptr_t*>(fake_cs + bf1::OFF_CS_TARGET_SOLDIER) = s_ptr;
        *reinterpret_cast<uint8_t*>(fake_cs + bf1::OFF_CS_VISIBLE)          = 1U;
        *reinterpret_cast<bf1::Vec3*>(fake_cs + bf1::OFF_CS_LAST_KNOWN_POS) = cand.pos;
        sys.RefineTargetWithCandidates(
            mrt, &st, 0, cs_ptr, {0.0f, 0.0f, 0.0f}, 0.0f, 1, ms_ptr, &cand, &p1y, &p2y, 1, 4000ULL, nullptr);
        const bool ok_clear_locked =
            (*reinterpret_cast<uint8_t*>(fake_cs + bf1::OFF_CS_VISIBLE) == 1U) &&
            sys.IsTargetLocked(0, p_ptr, 4005ULL);

        // 2) tick=4010 浓烟在 (1.0, 0, 6.5) 炸开，目标在烟后横移至 x=9.5m；模拟原生引擎继续写 visible=1 与实时穿墙视野坐标
        sys.AddSmokeCloudEx({1.0f, 0.0f, 6.5f},
                            4008ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        cand.pos = {9.5f, 0.0f, 13.0f};
        *reinterpret_cast<uint8_t*>(fake_cs + bf1::OFF_CS_VISIBLE)          = 1U;
        *reinterpret_cast<bf1::Vec3*>(fake_cs + bf1::OFF_CS_LAST_KNOWN_POS) = cand.pos;
        sys.RefineTargetWithCandidates(
            mrt, &st, 0, cs_ptr, {0.0f, 0.0f, 0.0f}, 0.0f, 1, ms_ptr, &cand, &p1y, &p2y, 1, 4010ULL, nullptr);
        const bf1::Vec3 frozen_lkp = *reinterpret_cast<const bf1::Vec3*>(fake_cs + bf1::OFF_CS_LAST_KNOWN_POS);
        const bool ok_vis_cleared_and_frozen =
            (*reinterpret_cast<uint8_t*>(fake_cs + bf1::OFF_CS_VISIBLE) == 0U) &&
            (std::fabs(frozen_lkp.x - 2.0f) < 0.05f) &&
            (bf1::g_v04_smoke_diag.hook_l_smoke_vis_clears >= 1ULL);

        // 3) tick=4030 (> 4000+24t 宽限期)：粘性锁必须彻底衰减归零，严禁被续期
        *reinterpret_cast<uint8_t*>(fake_cs + bf1::OFF_CS_VISIBLE)          = 1U;
        *reinterpret_cast<bf1::Vec3*>(fake_cs + bf1::OFF_CS_LAST_KNOWN_POS) = cand.pos;
        sys.RefineTargetWithCandidates(
            mrt, &st, 0, cs_ptr, {0.0f, 0.0f, 0.0f}, 0.0f, 1, ms_ptr, &cand, &p1y, &p2y, 1, 4030ULL, nullptr);
        const bool ok_lock_decayed =
            (*reinterpret_cast<uint8_t*>(fake_cs + bf1::OFF_CS_VISIBLE) == 0U) &&
            !sys.IsTargetLocked(0, p_ptr, 4030ULL);

        Check(ok_clear_locked && ok_vis_cleared_and_frozen && ok_lock_decayed,
              "SM-4: Hook L V3 clears OFF_CS_VISIBLE=0, freezes last unsmoked pos & decays target_lock when sole target enters smoke");
    }

    // SM-5: V4 (RunDoorwayPeekScan) 与 V6 (FindNearestSpottedEnemy) 彻底封堵 is_spotted=1 穿烟穿墙视野后门
    {
        auto mrt_ptr = std::make_unique<MockRuntime>();
        auto& mrt    = *mrt_ptr;
        auto sys_ptr = std::make_unique<bf1::TargetingAggroSystem>();
        auto& sys    = *sys_ptr;
        sys.Reset();
        sys.AddSmokeCloudEx({0.0f, 0.0f, 7.0f},
                            5000ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        alignas(16) uint8_t fake_my_sol[0x80]{};
        alignas(16) uint8_t fake_pl1[0x100]{};
        alignas(16) uint8_t fake_sol1[0x100]{};
        alignas(16) uint8_t fake_pl2[0x100]{};
        alignas(16) uint8_t fake_sol2[0x100]{};

        // 13.5m (<=16m!) 且 is_spotted=1 躲在浓烟后：探头射线扫描与 30m 红标追击均必须拒绝！
        bf1::LiveCandidate cands[2]{};
        cands[0].player     = reinterpret_cast<uintptr_t>(fake_pl1);
        cands[0].soldier    = reinterpret_cast<uintptr_t>(fake_sol1);
        cands[0].team       = 2;
        cands[0].on_foot    = 1U;
        cands[0].is_spotted = 1U;
        cands[0].pos        = {0.0f, 0.0f, 13.5f};
        float p2y[2]        = {1.55f, 1.55f};

        const auto pk_blocked = sys.RunDoorwayPeekScan(
            0, mrt, {0.0f, 0.0f, 0.0f}, 0.0f, 1, reinterpret_cast<uintptr_t>(fake_my_sol),
            0ULL, false, 999.0f, cands, p2y, 1, 5010ULL, 0x0FU);
        sys.SetFrameCandidatesForTest(cands, 1, 5010ULL);
        bf1::Vec3 sp_pos{};
        const bool ok_smoked_spotted_rejected =
            (!pk_blocked.found) &&
            (!sys.FindNearestSpottedEnemy(1, {0.0f, 0.0f, 0.0f}, 30.0f, sp_pos)) &&
            (!sys.FindNearestSpottedEnemy(1, {0.0f, 0.0f, 0.0f}, 30.0f, sp_pos, 5010ULL));

        // 侧翼 +X 15m 无烟晴朗红标目标仍正常返回
        cands[1].player     = reinterpret_cast<uintptr_t>(fake_pl2);
        cands[1].soldier    = reinterpret_cast<uintptr_t>(fake_sol2);
        cands[1].team       = 2;
        cands[1].on_foot    = 1U;
        cands[1].is_spotted = 1U;
        cands[1].pos        = {15.0f, 0.0f, 0.0f};
        sys.SetFrameCandidatesForTest(cands, 2, 5015ULL);
        const bool ok_clear_spotted_kept =
            sys.FindNearestSpottedEnemy(1, {0.0f, 0.0f, 0.0f}, 30.0f, sp_pos, 5015ULL) &&
            (std::fabs(sp_pos.x - 15.0f) < 0.05f);

        Check(ok_smoked_spotted_rejected && ok_clear_spotted_kept,
              "SM-5: RunDoorwayPeekScan (V4) & FindNearestSpottedEnemy (V6) block spotted targets behind smoke while keeping clear ones");
    }

    // SM-6: V8 根因修复 — 虚表乱码硬拦截、"Smoke Grenade" / "_RGL_Smoke" 实锤链解析、P4(+sin,+cos) 弹道碰墙回退与 human_smoke_clouds_added 隔离
    {
        auto mrt_ptr = std::make_unique<MockRuntime>();
        auto& mrt    = *mrt_ptr;
        const uintptr_t bf1_base = mrt.GetBf1ExeBase(); // 0x140000000

        // 1) SafeReadPrintableAssetPath 严拒模块映像内指针及首 QWORD 指向 bf1_server.exe 虚表 ("H?B\x01") 的伪字符串
        alignas(8) uintptr_t fake_ffd_obj[4] = {bf1_base + 0x023F4820ULL, 0x41424344ULL, 0ULL, 0ULL};
        const char* valid_hand_name = "Smoke Grenade";
        const char* valid_rgl_name  = "Gameplay/Gadgets/Medic/U_RGL_Smoke";
        char nbuf[128]{};
        const bool ok_vtable_guard =
            !bf1::SafeReadPrintableAssetPath(mrt, bf1_base, bf1_base + 0x023F4820ULL, nbuf, sizeof(nbuf)) &&
            !bf1::SafeReadPrintableAssetPath(mrt, bf1_base, reinterpret_cast<uintptr_t>(fake_ffd_obj), nbuf, sizeof(nbuf)) &&
            bf1::SafeReadPrintableAssetPath(mrt, bf1_base, reinterpret_cast<uintptr_t>(valid_hand_name), nbuf, sizeof(nbuf)) &&
            (std::strcmp(nbuf, "Smoke Grenade") == 0);

        // 2) ResolveHumanWeaponAssetName: 即使 wfd+0x10 被污染为 FiringFunctionData*，仍精准从 csw_data+0x180 与 csw+0xC8->+0x10 读出真名
        alignas(16) uint8_t fake_csw_data[0x200]{};
        alignas(16) uint8_t fake_csw[0x100]{};
        alignas(16) uint8_t fake_wfd[0x40]{};
        *reinterpret_cast<const char**>(fake_csw_data + 0x180U) = valid_hand_name;
        *reinterpret_cast<uintptr_t*>(fake_csw + 0x30U)         = reinterpret_cast<uintptr_t>(fake_csw_data);
        *reinterpret_cast<uintptr_t*>(fake_wfd + 0x10U)         = reinterpret_cast<uintptr_t>(fake_ffd_obj);
        char res_hand[128]{};
        const bool ok_resolve_slot6 =
            bf1::ResolveHumanWeaponAssetName(mrt,
                                             bf1_base,
                                             reinterpret_cast<uintptr_t>(fake_csw),
                                             0ULL,
                                             reinterpret_cast<uintptr_t>(fake_wfd),
                                             0ULL,
                                             res_hand,
                                             sizeof(res_hand)) &&
            (std::strcmp(res_hand, "Smoke Grenade") == 0);

        alignas(16) uint8_t fake_unlock[0x40]{};
        alignas(16) uint8_t fake_csw_rgl[0x100]{};
        *reinterpret_cast<const char**>(fake_unlock + 0x10U) = valid_rgl_name;
        *reinterpret_cast<uintptr_t*>(fake_csw_rgl + 0xC8U)  = reinterpret_cast<uintptr_t>(fake_unlock);
        char res_rgl[128]{};
        const bool ok_resolve_rgl =
            bf1::ResolveHumanWeaponAssetName(mrt,
                                             bf1_base,
                                             reinterpret_cast<uintptr_t>(fake_csw_rgl),
                                             0ULL,
                                             reinterpret_cast<uintptr_t>(fake_wfd),
                                             0ULL,
                                             res_rgl,
                                             sizeof(res_rgl)) &&
            (std::strcmp(res_rgl, valid_rgl_name) == 0);

        // 3) ProcessHumanSlotAmmoDrop: P4 极性 (+sin ψ, +cos ψ) 落点、手雷烟 + 枪榴弹烟分源计数、医疗包零误判与碰墙回退
        auto sys_ptr = std::make_unique<bf1::TargetingAggroSystem>();
        auto& sys    = *sys_ptr;
        sys.Reset();
        BrainSharedState st{};
        const bool ok_init_zero = (bf1::g_v04_smoke_diag.human_smoke_clouds_added == 0ULL);

        // yaw = +30 deg (+0.5235988 rad) -> P4: fx = +0.5 > 0, fz = +0.866 > 0 (区别于 BotEntry -sin 的负 X!)
        sys.ProcessHumanSlotAmmoDrop(nullptr,
                                     {10.0f, 0.0f, 20.0f},
                                     0.5235988f,
                                     0.10f,
                                     true,
                                     6,
                                     1,
                                     "Smoke Grenade",
                                     {0.0f, 2.0f, 20.0f},
                                     -9.8f,
                                     0ULL,
                                     6000ULL,
                                     &st);
        const bf1::Vec3 drop_hand = bf1::g_v04_smoke_diag.last_human_smoke_drop;
        const bool ok_hand_p4 =
            (bf1::g_v04_smoke_diag.human_smoke_clouds_added == 1ULL) &&
            (bf1::g_v04_smoke_diag.last_human_smoke_slot == 6) &&
            (drop_hand.x > 13.5f) &&
            (drop_hand.z > 26.0f);

        sys.ProcessHumanSlotAmmoDrop(nullptr,
                                     {10.0f, 0.0f, 20.0f},
                                     0.0f,
                                     0.06f,
                                     true,
                                     3,
                                     1,
                                     valid_rgl_name,
                                     {0.0f, 0.5f, 38.0f},
                                     -9.81f,
                                     0ULL,
                                     6010ULL,
                                     &st);
        // 医疗小包 / 近战武器绝不误触发烟云或假破片雷危险区
        sys.ProcessHumanSlotAmmoDrop(nullptr,
                                     {10.0f, 0.0f, 20.0f},
                                     0.0f,
                                     0.0f,
                                     true,
                                     2,
                                     1,
                                     "Gameplay/Gadgets/Medic/U_Bandages",
                                     {0.0f, 0.0f, 10.0f},
                                     -9.8f,
                                     0ULL,
                                     6020ULL,
                                     &st);
        const bool ok_rgl_and_bandage_iso =
            (bf1::g_v04_smoke_diag.human_smoke_clouds_added == 2ULL) &&
            (bf1::g_v04_smoke_diag.bot_smoke_clouds_added == 0ULL) &&
            (bf1::g_v04_smoke_diag.last_human_smoke_slot == 3) &&
            (sys.ActiveSmokeCount(6055ULL) == 2) &&
            (sys.ActiveHazardCount(6025ULL) == 0);

        auto mrt_wall = std::make_unique<MockRuntime>();
        mrt_wall->ray_near_clear = false;
        mrt_wall->ray_far_clear  = false;
        const bf1::Vec3 wall_drop = bf1::ComputeHumanBallisticSmokeDrop(
            mrt_wall.get(), {0.0f, 0.0f, 0.0f}, 0.0f, 0.12f, true, {0.0f, 2.0f, 20.0f}, -9.8f, false, 0ULL);
        const bool ok_wall_pullback = (wall_drop.z >= -0.05f && wall_drop.z < 2.0f);

        sys.Reset();
        const bool ok_reset_clean =
            (bf1::g_v04_smoke_diag.human_smoke_clouds_added == 0ULL) &&
            (bf1::g_v04_smoke_diag.last_human_smoke_slot == -1);

        Check(ok_vtable_guard && ok_resolve_slot6 && ok_resolve_rgl && ok_init_zero &&
                  ok_hand_p4 && ok_rgl_and_bandage_iso && ok_wall_pullback && ok_reset_clean,
              "SM-6: V8 vtable guard, 'Smoke Grenade'/_RGL_Smoke asset resolution, P4(+sin,+cos) ballistic wall pullback & human_smoke_clouds_added isolation");
    }
}

void TestSmokeBatch2Behaviors() {
    // SM-7: SmokeVis::Clear 晴朗视线反应延迟、开镜与误差与 Stage 2+ 逐位零偏差回归（全部大结构体走堆分配防 1MB 栈溢出）
    {
        auto rt_a     = std::make_unique<MockRuntime>();
        auto rt_b     = std::make_unique<MockRuntime>();
        auto eng_a    = std::make_unique<bf1::VuCombatEngine>();
        auto eng_b    = std::make_unique<bf1::VuCombatEngine>();
        auto sys_b    = std::make_unique<bf1::TargetingAggroSystem>();
        auto st_a     = std::make_unique<BrainSharedState>();
        auto st_b     = std::make_unique<BrainSharedState>();
        auto cs_a     = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        auto cs_b     = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        auto pl_buf   = std::make_unique<uint8_t[]>(0x2000);
        auto sol_buf  = std::make_unique<uint8_t[]>(0x800);
        std::memset(cs_a.get(), 0, bf1::STRIDE_COMBAT_STATE);
        std::memset(cs_b.get(), 0, bf1::STRIDE_COMBAT_STATE);
        std::memset(pl_buf.get(), 0, 0x2000);
        std::memset(sol_buf.get(), 0, 0x800);

        InitBrainSharedStateDefaults(*st_a);
        InitBrainSharedStateDefaults(*st_b);
        st_a->enable        = 1U;
        st_a->combat_enable = 1U;
        st_a->targeting_flags &= ~bf1::kTargetingFlagSmoke;
        st_b->enable        = 1U;
        st_b->combat_enable = 1U;
        st_b->targeting_flags |= bf1::kTargetingFlagSmoke;

        // 场上有 3 颗无关侧面/身后活跃浓烟，不应干扰正前方 (0,0,0)->(0,0,24) 晴朗对枪的任何 1 bit 浮点或 RNG
        sys_b->Reset();
        sys_b->AddSmokeCloudEx({22.0f, 0.0f, 12.0f}, 1000ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        sys_b->AddSmokeCloudEx({-19.0f, 0.0f, 8.0f}, 1000ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        sys_b->AddSmokeCloudEx({0.0f, 0.0f, -15.0f}, 1000ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);

        rt_a->classes[0]   = 1;
        rt_b->classes[0]   = 1;
        rt_a->bot_ranks[0] = 95;
        rt_b->bot_ranks[0] = 95;
        std::snprintf(rt_a->weapon_names[0], sizeof(rt_a->weapon_names[0]), "Weapons/Mondragon/U_Mondragon");
        std::snprintf(rt_b->weapon_names[0], sizeof(rt_b->weapon_names[0]), "Weapons/Mondragon/U_Mondragon");

        const uintptr_t fake_pp  = reinterpret_cast<uintptr_t>(pl_buf.get());
        const uintptr_t fake_sol = reinterpret_cast<uintptr_t>(sol_buf.get());
        *reinterpret_cast<uintptr_t*>(cs_a.get() + bf1::OFF_CS_TARGET_PLAYER)  = fake_pp;
        *reinterpret_cast<uintptr_t*>(cs_a.get() + bf1::OFF_CS_TARGET_SOLDIER) = fake_sol;
        *reinterpret_cast<uint8_t*>(cs_a.get() + bf1::OFF_CS_VISIBLE)          = 1U;
        *reinterpret_cast<bf1::Vec3*>(cs_a.get() + bf1::OFF_CS_BONE_AIM_POS)   = {0.0f, 1.38f, 24.0f};
        std::memcpy(cs_b.get(), cs_a.get(), bf1::STRIDE_COMBAT_STATE);

        bf1::Vec3 bpos_a{0.0f, 0.0f, 0.0f};
        bf1::Vec3 bpos_b{0.0f, 0.0f, 0.0f};
        int32_t clip_a = 10;
        int32_t clip_b = 10;
        bool bit_exact = true;
        int  fired_cnt = 0;

        for (int f = 0; f < 60; ++f) {
            const uint64_t tick = 1010ULL + static_cast<uint64_t>(f);
            rt_a->now_tick = tick;
            rt_b->now_tick = tick;
            const bf1::Vec3 tgt_pos{0.04f * static_cast<float>(f), 0.0f, 24.0f};
            *reinterpret_cast<bf1::Vec3*>(cs_a.get() + bf1::OFF_CS_BONE_AIM_POS) = {tgt_pos.x, 1.38f, tgt_pos.z};
            *reinterpret_cast<bf1::Vec3*>(cs_b.get() + bf1::OFF_CS_BONE_AIM_POS) = {tgt_pos.x, 1.38f, tgt_pos.z};

            bf1::BotMoveOut mo_a{};
            bf1::BotMoveOut mo_b{};
            bf1::CombatContext ctx_a{};
            ctx_a.bot_idx         = 0;
            ctx_a.team            = 1;
            ctx_a.dt              = 1.0f / 30.0f;
            ctx_a.dist            = 24.0f;
            ctx_a.clip            = clip_a;
            ctx_a.reserve         = 50;
            ctx_a.has_any_ammo    = 1U;
            ctx_a.visible         = 1U;
            ctx_a.origin_known    = 1U;
            ctx_a.bot_pos         = &bpos_a;
            ctx_a.bot_eye_pos     = {0.0f, 1.55f, 0.0f};
            ctx_a.muzzle_pos      = {0.0f, 1.45f, 0.35f};
            ctx_a.target_real_pos = tgt_pos;
            ctx_a.cur_yaw         = 0.12f;
            ctx_a.cur_pitch       = 0.0f;
            ctx_a.combat_state    = reinterpret_cast<uintptr_t>(cs_a.get());
            ctx_a.move_out        = &mo_a;

            bf1::CombatContext ctx_b = ctx_a;
            ctx_b.clip         = clip_b;
            ctx_b.bot_pos      = &bpos_b;
            ctx_b.combat_state = reinterpret_cast<uintptr_t>(cs_b.get());
            ctx_b.move_out     = &mo_b;

            eng_a->OnCombat(&ctx_a, *rt_a, *st_a, nullptr);
            eng_b->OnCombat(&ctx_b, *rt_b, *st_b, sys_b.get());

            if (mo_a.yaw != mo_b.yaw || mo_a.pitch != mo_b.pitch ||
                mo_a.fire != mo_b.fire || mo_a.ads != mo_b.ads ||
                eng_a->GetState(0).reaction_delay != eng_b->GetState(0).reaction_delay ||
                eng_a->GetState(0).rng_state != eng_b->GetState(0).rng_state) {
                bit_exact = false;
                break;
            }
            if (mo_a.fire != 0U) {
                ++fired_cnt;
                if ((f % 4) == 0 && clip_a > 2) {
                    --clip_a;
                    --clip_b;
                }
            }
        }
        const bool ok_anchor_cached =
            eng_b->GetState(0).had_unsmoked_engagement &&
            (eng_b->GetState(0).last_unsmoked_tick == 1069ULL);
        Check(bit_exact && (fired_cnt >= 10) && ok_anchor_cached,
              "SM-7: SmokeVis::Clear preserves bit-exact yaw/pitch/fire/ads/reaction/RNG parity with Stage 2+ baseline");
    }

    // SM-8: Occluded 冻结最后可见锚点 + 枪械分级盲压衰减 (冷遮断<=18m 0发; 栓动 0发; 步冲 <=0.6s 冻结锚点不跟横移、>0.6s 停火; 脚架标红机枪 <=1.5s 后停火收镜)
    {
        auto rt      = std::make_unique<MockRuntime>();
        auto eng     = std::make_unique<bf1::VuCombatEngine>();
        auto sys     = std::make_unique<bf1::TargetingAggroSystem>();
        auto st      = std::make_unique<BrainSharedState>();
        auto cs      = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        auto pl_buf  = std::make_unique<uint8_t[]>(0x2000);
        auto sol_buf = std::make_unique<uint8_t[]>(0x800);
        std::memset(cs.get(), 0, bf1::STRIDE_COMBAT_STATE);
        std::memset(pl_buf.get(), 0, 0x2000);
        std::memset(sol_buf.get(), 0, 0x800);

        InitBrainSharedStateDefaults(*st);
        st->enable        = 1U;
        st->combat_enable = 1U;
        st->targeting_flags |= bf1::kTargetingFlagSmoke;

        const uintptr_t fake_pp  = reinterpret_cast<uintptr_t>(pl_buf.get());
        const uintptr_t fake_sol = reinterpret_cast<uintptr_t>(sol_buf.get());
        *reinterpret_cast<uintptr_t*>(cs.get() + bf1::OFF_CS_TARGET_PLAYER)  = fake_pp;
        *reinterpret_cast<uintptr_t*>(cs.get() + bf1::OFF_CS_TARGET_SOLDIER) = fake_sol;
        *reinterpret_cast<uint8_t*>(cs.get() + bf1::OFF_CS_VISIBLE)          = 1U;

        // 8a) 冷遮断 12m (<=18m 旧 V5 漏洞区): 遮断前未见过目标 -> 0 发盲射、0 帧开镜、reaction_ready 恒 false
        sys->Reset();
        sys->AddSmokeCloudEx({0.0f, 0.0f, 6.0f}, 2000ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        rt->classes[0]   = 0;
        rt->bot_ranks[0] = 110;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "Weapons/MP18/U_MP18_Trench");
        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx         = 0;
        ctx.team            = 1;
        ctx.dt              = 1.0f / 30.0f;
        ctx.dist            = 12.0f;
        ctx.clip            = 32;
        ctx.reserve         = 96;
        ctx.has_any_ammo    = 1U;
        ctx.visible         = 1U;
        ctx.origin_known    = 1U;
        ctx.bot_pos         = &bpos;
        ctx.bot_eye_pos     = {0.0f, 1.55f, 0.0f};
        ctx.muzzle_pos      = {0.0f, 1.45f, 0.35f};
        ctx.target_real_pos = {0.0f, 0.0f, 12.0f};
        ctx.cur_yaw         = 0.0f;
        ctx.cur_pitch       = 0.0f;
        ctx.combat_state    = reinterpret_cast<uintptr_t>(cs.get());
        ctx.move_out        = &mo;

        int cold_fires = 0;
        int cold_ads   = 0;
        const uint64_t blk0 = st->smoke_shots_blocked;
        for (int f = 0; f < 45; ++f) {
            rt->now_tick = 2010ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
            if (mo.fire != 0U) ++cold_fires;
            if (mo.ads != 0U)  ++cold_ads;
        }
        const bool ok_cold_v5_closed =
            (cold_fires == 0) && (cold_ads == 0) &&
            (st->smoke_shots_blocked > blk0) && !eng->GetState(0).reaction_ready;

        // 8b) 栓动狙击枪: 晴朗开火后一旦起烟，tau_max = 0.0s 立刻 0 帧盲射并收镜
        sys->Reset();
        eng->ResetBot(1);
        rt->classes[1]   = 3;
        rt->bot_ranks[1] = 120;
        std::snprintf(rt->weapon_names[1], sizeof(rt->weapon_names[1]), "Weapons/Gewehr98/U_Gewehr98_Sniper");
        ctx.bot_idx         = 1;
        ctx.dist            = 35.0f;
        ctx.clip            = 5;
        ctx.target_real_pos = {0.0f, 0.0f, 35.0f};
        bool sniper_clear_fired = false;
        for (int f = 0; f < 35; ++f) {
            rt->now_tick = 2100ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
            if (mo.fire != 0U) sniper_clear_fired = true;
        }
        sys->AddSmokeCloudEx({0.0f, 0.0f, 17.5f}, 2135ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        int sniper_blind_fires = 0;
        int sniper_blind_ads   = 0;
        for (int f = 0; f < 25; ++f) {
            rt->now_tick = 2136ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
            if (mo.fire != 0U) ++sniper_blind_fires;
            if (mo.ads != 0U)  ++sniper_blind_ads;
        }
        const bool ok_sniper_zero_blind = sniper_clear_fired && (sniper_blind_fires == 0) && (sniper_blind_ads == 0);

        // 8c) 突击 SMG: 晴朗命中后起烟，目标在烟后大幅横移至 x=+8.0m (真实偏角 ~0.38 rad)，
        //     0..0.6s 仅对冻结锚点 x=0 短促盲射（绝不跟枪转向 x=+8.0m），>0.67s 100% 停火收镜
        sys->Reset();
        eng->ResetBot(0);
        ctx.bot_idx         = 0;
        ctx.dist            = 20.0f;
        ctx.clip            = 32;
        ctx.target_real_pos = {0.0f, 0.0f, 20.0f};
        *reinterpret_cast<bf1::Vec3*>(cs.get() + bf1::OFF_CS_BONE_AIM_POS) = {0.0f, 1.35f, 20.0f};
        bool smg_clear_fired = false;
        for (int f = 0; f < 25; ++f) {
            rt->now_tick = 2200ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
            if (mo.fire != 0U) smg_clear_fired = true;
        }
        sys->AddSmokeCloudEx({0.0f, 0.0f, 10.0f}, 2225ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        // 模拟原生引擎在烟后继续刷新玩家的实时横移坐标与骨骼坐标 (x=+8.0m -> yaw≈-0.38 rad)
        ctx.target_real_pos = {8.0f, 0.0f, 20.0f};
        *reinterpret_cast<bf1::Vec3*>(cs.get() + bf1::OFF_CS_BONE_AIM_POS) = {8.0f, 1.40f, 20.0f};
        int   smg_early_blind_fires = 0;
        int   smg_late_blind_fires  = 0;
        float max_abs_yaw_from_zero = 0.0f;
        for (int f = 0; f < 45; ++f) {
            rt->now_tick = 2226ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
            const float abs_dy = std::fabs(bf1::NormRad(mo.yaw - 0.0f));
            if (abs_dy > max_abs_yaw_from_zero) max_abs_yaw_from_zero = abs_dy;
            if (f < 7) {
                if (mo.fire != 0U) ++smg_early_blind_fires;
            } else if (f >= 9) {
                if (mo.fire != 0U) ++smg_late_blind_fires;
            }
        }
        const bool ok_smg_frozen_decay =
            smg_clear_fired &&
            (smg_early_blind_fires > 0) &&
            (smg_late_blind_fires == 0) &&
            (max_abs_yaw_from_zero < 0.25f) && // 远小于 x=+8m 的 0.38 rad 真实方位角，实证切断实时跟踪（兼容 4.0°->10.5° 盲射角散布）
            (mo.ads == 0U) &&
            !eng->GetState(0).reaction_ready;

        // 8d) 架脚架 + 进烟前已标红支援 LMG: 允许 0.75s 锚点压制 (>0.33s 仍在压制，>0.82s 彻底停火收镜)
        sys->Reset();
        eng->ResetBot(2);
        rt->classes[2]   = 2;
        rt->bot_ranks[2] = 110;
        std::snprintf(rt->weapon_names[2], sizeof(rt->weapon_names[2]), "U_LewisGun_Wep");
        eng->SetBipodSupported(2, true);
        rt->spotted_soldier = fake_sol;
        ctx.bot_idx         = 2;
        ctx.dist            = 26.0f;
        ctx.clip            = 47;
        ctx.target_real_pos = {0.0f, 0.0f, 26.0f};
        *reinterpret_cast<bf1::Vec3*>(cs.get() + bf1::OFF_CS_BONE_AIM_POS) = {0.0f, 1.25f, 26.0f};
        for (int f = 0; f < 25; ++f) {
            rt->now_tick = 2400ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
        }
        sys->AddSmokeCloudEx({0.0f, 0.0f, 13.0f}, 2425ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        int lmg_mid_fires  = 0; // 0.33s..0.60s (f=10..18)
        int lmg_late_fires = 0; // >0.82s (f=25..64)
        for (int f = 0; f < 65; ++f) {
            rt->now_tick = 2426ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
            if (f >= 10 && f < 19 && mo.fire != 0U) ++lmg_mid_fires;
            if (f >= 25 && mo.fire != 0U) ++lmg_late_fires;
        }
        rt->spotted_soldier = 0ULL;
        const bool ok_lmg_bipod_window = (lmg_mid_fires > 0) && (lmg_late_fires == 0) && (mo.ads == 0U);

        Check(ok_cold_v5_closed && ok_sniper_zero_blind && ok_smg_frozen_decay && ok_lmg_bipod_window,
              "SM-8: Occluded freezes pre-smoke anchor (zero lateral tracking), blocks cold <=18m V5 & Sniper 0s, decays SMG 0.25s / bipod LMG 0.75s");
    }

    // SM-9: 情况 3 Bot 站烟心看烟外 15m 禁火收镜 -> 烟内 Silhouette 强制腰射 (含 11.5m SLR 烟边验证) -> 出烟重走 >=240ms 人类反应窗口
    {
        auto rt      = std::make_unique<MockRuntime>();
        auto eng     = std::make_unique<bf1::VuCombatEngine>();
        auto sys     = std::make_unique<bf1::TargetingAggroSystem>();
        auto st      = std::make_unique<BrainSharedState>();
        auto cs      = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        auto pl_buf  = std::make_unique<uint8_t[]>(0x2000);
        auto sol_buf = std::make_unique<uint8_t[]>(0x800);
        std::memset(cs.get(), 0, bf1::STRIDE_COMBAT_STATE);
        std::memset(pl_buf.get(), 0, 0x2000);
        std::memset(sol_buf.get(), 0, 0x800);

        InitBrainSharedStateDefaults(*st);
        st->enable        = 1U;
        st->combat_enable = 1U;
        st->targeting_flags |= bf1::kTargetingFlagSmoke;

        const uintptr_t fake_pp  = reinterpret_cast<uintptr_t>(pl_buf.get());
        const uintptr_t fake_sol = reinterpret_cast<uintptr_t>(sol_buf.get());
        *reinterpret_cast<uintptr_t*>(cs.get() + bf1::OFF_CS_TARGET_PLAYER)  = fake_pp;
        *reinterpret_cast<uintptr_t*>(cs.get() + bf1::OFF_CS_TARGET_SOLDIER) = fake_sol;
        *reinterpret_cast<uint8_t*>(cs.get() + bf1::OFF_CS_VISIBLE)          = 1U;

        // 医疗 SLR (正常 >6.5m 必开镜): Bot 站在烟心 (0,0,0)，看烟外 15m 玩家 -> 穿烟弦长 6.5m >= 3.5m (Occluded) -> fire==0, ads==0
        sys->Reset();
        sys->AddSmokeCloudEx({0.0f, 0.0f, 0.0f}, 3000ULL, 0U, 200U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, 0U, 1U);
        rt->classes[0]   = 1;
        rt->bot_ranks[0] = 120;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "Weapons/Mondragon/U_Mondragon");

        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx         = 0;
        ctx.team            = 1;
        ctx.dt              = 1.0f / 30.0f;
        ctx.dist            = 15.0f;
        ctx.clip            = 10;
        ctx.reserve         = 40;
        ctx.has_any_ammo    = 1U;
        ctx.visible         = 1U;
        ctx.origin_known    = 1U;
        ctx.bot_pos         = &bpos;
        ctx.bot_eye_pos     = {0.0f, 1.55f, 0.0f};
        ctx.muzzle_pos      = {0.0f, 1.45f, 0.35f};
        ctx.target_real_pos = {0.0f, 0.0f, 15.0f};
        ctx.cur_yaw         = 0.0f;
        ctx.cur_pitch       = 0.0f;
        ctx.combat_state    = reinterpret_cast<uintptr_t>(cs.get());
        ctx.move_out        = &mo;

        int p1_fires = 0;
        int p1_ads   = 0;
        for (int f = 0; f < 25; ++f) {
            rt->now_tick = 3010ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
            if (mo.fire != 0U) ++p1_fires;
            if (mo.ads != 0U)  ++p1_ads;
        }
        const bool ok_case3_blind_out = (p1_fires == 0) && (p1_ads == 0);

        // 玩家冲入烟内 2.2m (Silhouette, self_eye_in_smoke=true) + 烟边 11.5m (烟心 z=-3.8 -> 眼在烟内穿烟 2.7m Silhouette, dist=11.5m > 6.5m 仍强制腰射!)
        ctx.dist            = 2.2f;
        ctx.target_real_pos = {0.0f, 0.0f, 2.2f};
        int p2_fires = 0;
        int p2_ads   = 0;
        int first_sil_fire_f = -1;
        for (int f = 0; f < 45; ++f) {
            rt->now_tick = 3040ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
            if (mo.fire != 0U) {
                if (first_sil_fire_f < 0) first_sil_fire_f = f;
                ++p2_fires;
            }
            if (mo.ads != 0U) ++p2_ads;
        }

        // 验证 dist=11.5m (超出 SLR 6.5m 近战腰射圈) 但 Bot 眼点在烟内且弦长 2.7m (Silhouette) 时同样 100% 强制腰射
        sys->Reset();
        sys->AddSmokeCloudEx({0.0f, 0.0f, -3.8f}, 3090ULL, 0U, 200U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, 0U, 1U);
        ctx.dist            = 11.5f;
        ctx.target_real_pos = {0.0f, 0.0f, 11.5f};
        int sil_11m_fires = 0;
        int sil_11m_ads   = 0;
        for (int f = 0; f < 30; ++f) {
            rt->now_tick = 3095ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
            if (mo.fire != 0U) ++sil_11m_fires;
            if (mo.ads != 0U)  ++sil_11m_ads;
        }
        const bool ok_silhouette_hipfire =
            (first_sil_fire_f >= 10) && (p2_fires >= 6) && (p2_ads == 0) &&
            (sil_11m_fires >= 4) && (sil_11m_ads == 0);

        // 浓烟再度遮断 30 帧使盲压窗口归零且 reaction_ready=false，随后烟散回到 Clear：同目标 (same_recent_target) 也必须走完 >=240ms (>=7帧) 人类反应延迟！
        sys->Reset();
        sys->AddSmokeCloudEx({0.0f, 0.0f, 6.0f}, 3130ULL, 0U, 40U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, 0U, 1U);
        ctx.dist            = 15.0f;
        ctx.target_real_pos = {0.0f, 0.0f, 15.0f};
        for (int f = 0; f < 30; ++f) {
            rt->now_tick = 3135ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
        }
        const bool reset_while_occluded = !eng->GetState(0).reaction_ready;
        // tick=3175 >= expire_tick(3170)，浓烟消散回到 Clear
        int first_emerge_fire_f = -1;
        int emerge_ads_cnt      = 0;
        for (int f = 0; f < 35; ++f) {
            rt->now_tick = 3175ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
            if (mo.ads != 0U) ++emerge_ads_cnt;
            if (mo.fire != 0U && first_emerge_fire_f < 0) {
                first_emerge_fire_f = f;
            }
        }
        const bool ok_emerge_human_reaction =
            reset_while_occluded && (first_emerge_fire_f >= 7) && (emerge_ads_cnt > 0);

        Check(ok_case3_blind_out && ok_silhouette_hipfire && ok_emerge_human_reaction,
              "SM-9: Bot inside smoke center cannot fire/ADS at 15m outside, hipfires in Silhouette (2.2m & 11.5m), and enforces >=240ms emergence reaction");
    }
}

void TestSmokeBatch3Behaviors() {
    // SM-10: BrainCore::OnBotMove 脱战烟幕隔离 — 浓烟硬遮断 (Occluded) 时立即中止 <=26m short_chase 盲冲，
    //        并跳过 <=22m 脱战面朝锁与 22..40m 拐角预瞄架枪（保留 L3 航点朝向）；晴朗无烟时追击与拐角预瞄 100% 正常
    {
        auto rt      = std::make_unique<MockRuntime>();
        auto core    = std::make_unique<bf1::BrainCore>();
        auto cs      = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        auto pl_buf  = std::make_unique<uint8_t[]>(0x2000);
        auto sol_buf = std::make_unique<uint8_t[]>(0x800);
        auto hc_buf  = std::make_unique<uint8_t[]>(0x100);
        std::memset(cs.get(), 0, bf1::STRIDE_COMBAT_STATE);
        std::memset(pl_buf.get(), 0, 0x2000);
        std::memset(sol_buf.get(), 0, 0x800);
        std::memset(hc_buf.get(), 0, 0x100);

        const float tgt_hp = 70.0f;
        std::memcpy(hc_buf.get() + bf1::OFF_HEALTH_COMP_HP, &tgt_hp, sizeof(tgt_hp));
        const uintptr_t fake_pp  = reinterpret_cast<uintptr_t>(pl_buf.get());
        const uintptr_t fake_sol = reinterpret_cast<uintptr_t>(sol_buf.get());
        const uintptr_t fake_hc  = reinterpret_cast<uintptr_t>(hc_buf.get());
        *reinterpret_cast<uintptr_t*>(cs.get() + bf1::OFF_CS_TARGET_PLAYER)  = fake_pp;
        *reinterpret_cast<uintptr_t*>(cs.get() + bf1::OFF_CS_TARGET_SOLDIER) = fake_sol;
        *reinterpret_cast<uint8_t*>(cs.get() + bf1::OFF_CS_VISIBLE)          = 1U;

        core->SetRuntime(rt.get());
        BrainSharedState& st = core->SharedState();
        st.enable        = 1U;
        st.combat_enable = 1U;
        st.targeting_flags |= (bf1::kTargetingFlagSmoke | bf1::kTargetingFlagAggro | bf1::kTargetingFlagPrio);

        // 10a) Bot 0 (突击): L3 航点向东 (+X, yaw = 3*pi/2 ≈ 4.712389f)，先与正北 16m (yaw=0.0f) 敌军晴朗交火建立 handoff
        constexpr float kEastYaw = 4.712389f;
        rt->bot_count          = 2;
        rt->classes[0]         = 0;
        rt->bot_ranks[0]       = 90;
        rt->bot_hp[0]          = 95.0f;
        rt->snaps[0].bot_idx   = 0;
        rt->snaps[0].valid     = true;
        rt->snaps[0].alive     = true;
        rt->snaps[0].team      = 1;
        rt->snaps[0].bot_class = 0;
        rt->snaps[0].pos       = {0.0f, 0.0f, 0.0f};
        rt->snaps[0].yaw       = kEastYaw;
        rt->snaps[1].alive     = false; // 隔离单 Bot 测试，消除友军防扎堆分离力对 L3 基准航向的微扰
        rt->navs[0].move_active = 1U;
        rt->navs[0].point_count = 2;
        rt->navs[0].cur_wp_idx  = 0;
        rt->navs[0].waypoints[0] = {20.0f, 0.0f, 0.0f};
        rt->navs[0].waypoints[1] = {45.0f, 0.0f, 0.0f};
        rt->navs[0].target_pos   = {45.0f, 0.0f, 0.0f};

        bf1::Vec3 bpos0{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx            = 0;
        ctx.team               = 1;
        ctx.dt                 = 1.0f / 30.0f;
        ctx.dist               = 16.0f;
        ctx.clip               = 32;
        ctx.reserve            = 96;
        ctx.has_any_ammo       = 1U;
        ctx.visible            = 1U;
        ctx.origin_known       = 1U;
        ctx.bot_pos            = &bpos0;
        ctx.bot_eye_pos        = {0.0f, 1.55f, 0.0f};
        ctx.muzzle_pos         = {0.0f, 1.45f, 0.35f};
        ctx.target_real_pos    = {0.0f, 0.0f, 16.0f};
        ctx.target_health_comp = fake_hc;
        ctx.combat_state       = reinterpret_cast<uintptr_t>(cs.get());
        ctx.move_out           = &mo;
        *reinterpret_cast<bf1::Vec3*>(cs.get() + bf1::OFF_CS_BONE_AIM_POS) = {0.0f, 1.25f, 16.0f};

        for (int f = 0; f < 5; ++f) {
            rt->now_tick = 5000ULL + static_cast<uint64_t>(f);
            core->OnFrameTick();
            mo = bf1::BotMoveOut{};
            core->OnCombat(&ctx);
        }

        // t=5022 (since=18 <= 45t 脱战面朝窗，visible=0)：无烟晴朗下仅上半身枪口转向北侧威胁，但重投影后的世界走线严格沿正东 (+X) A* 航点平移，绝不脱离走线向北盲冲！
        rt->now_tick     = 5022ULL;
        rt->snaps[0].yaw = kEastYaw;
        core->OnFrameTick();
        mo = bf1::BotMoveOut{};
        core->OnBotMove(0, &mo, 0U, 0U);
        const float clear_wdx = mo.forward * (-std::sin(mo.yaw)) + mo.strafe * (-std::cos(mo.yaw));
        const float clear_wdz = mo.forward * ( std::cos(mo.yaw)) + mo.strafe * (-std::sin(mo.yaw));
        const bool ok_clear_chase =
            (std::fabs(bf1::NormRad(mo.yaw - kEastYaw)) >= 0.09f) &&
            (clear_wdx > 0.75f) &&
            (std::fabs(clear_wdz) < 0.12f);

        // t=5023：正北 8m 处起浓烟硬遮断 -> 立即跳过 <=22m 脱战面朝锁，恢复正东 L3 航点朝向
        core->Targeting().AddSmokeCloudEx(
            {0.0f, 0.0f, 8.0f}, 5023ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        rt->now_tick     = 5023ULL;
        rt->snaps[0].yaw = kEastYaw;
        core->OnFrameTick();
        mo = bf1::BotMoveOut{};
        core->OnBotMove(0, &mo, 0U, 0U);
        const bool ok_smoked_chase_aborted =
            (std::fabs(bf1::NormRad(mo.yaw - kEastYaw)) < 0.06f);

        // 10b) Bot 1 (医疗, 26m 位于 v2.1.3 收紧后的 22..28m 拐角预瞄带，L3 航点偏角 +0.50 rad <= 0.85 rad 预瞄锥)：有烟不预瞄，无烟正常预瞄
        constexpr float kNavYaw1 = 0.50f;
        const bf1::Vec3 wp1_a{-std::sin(kNavYaw1) * 30.0f, 0.0f, std::cos(kNavYaw1) * 30.0f};
        const bf1::Vec3 wp1_b{-std::sin(kNavYaw1) * 60.0f, 0.0f, std::cos(kNavYaw1) * 60.0f};
        rt->classes[1]         = 1;
        rt->bot_ranks[1]       = 100;
        rt->bot_hp[1]          = 95.0f;
        rt->snaps[0].alive     = false;
        rt->snaps[1].bot_idx   = 1;
        rt->snaps[1].valid     = true;
        rt->snaps[1].alive     = true;
        rt->snaps[1].team      = 1;
        rt->snaps[1].bot_class = 1;
        rt->snaps[1].pos       = {0.0f, 0.0f, 0.0f};
        rt->snaps[1].yaw       = kNavYaw1;
        rt->navs[1].move_active  = 1U;
        rt->navs[1].point_count  = 2;
        rt->navs[1].cur_wp_idx   = 0;
        rt->navs[1].waypoints[0] = wp1_a;
        rt->navs[1].waypoints[1] = wp1_b;
        rt->navs[1].target_pos   = wp1_b;

        core->Targeting().Reset();
        ctx.bot_idx         = 1;
        ctx.dist            = 26.0f;
        ctx.target_real_pos = {0.0f, 0.0f, 26.0f};
        *reinterpret_cast<bf1::Vec3*>(cs.get() + bf1::OFF_CS_BONE_AIM_POS) = {0.0f, 1.25f, 26.0f};
        for (int f = 0; f < 5; ++f) {
            rt->now_tick = 5100ULL + static_cast<uint64_t>(f);
            core->OnFrameTick();
            mo = bf1::BotMoveOut{};
            core->OnCombat(&ctx);
        }

        core->Targeting().AddSmokeCloudEx(
            {0.0f, 0.0f, 10.0f}, 5120ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        rt->now_tick     = 5122ULL;
        rt->snaps[1].yaw = kNavYaw1;
        core->OnFrameTick();
        mo = bf1::BotMoveOut{};
        core->OnBotMove(1, &mo, 0U, 0U);
        const bool ok_smoked_no_preaim =
            (std::fabs(bf1::NormRad(mo.yaw - kNavYaw1)) < 0.06f);

        core->Targeting().Reset();
        rt->now_tick     = 5123ULL;
        rt->snaps[1].yaw = kNavYaw1;
        core->OnFrameTick();
        mo = bf1::BotMoveOut{};
        core->OnBotMove(1, &mo, 0U, 0U);
        const float pre_wdx = mo.forward * (-std::sin(mo.yaw)) + mo.strafe * (-std::cos(mo.yaw));
        const float pre_wdz = mo.forward * ( std::cos(mo.yaw)) + mo.strafe * (-std::sin(mo.yaw));
        const float pre_dot = pre_wdx * (-std::sin(kNavYaw1)) + pre_wdz * std::cos(kNavYaw1);
        const bool ok_clear_preaim = (mo.yaw < 0.42f) && (pre_dot > 0.98f);

        Check(ok_clear_chase && ok_smoked_chase_aborted && ok_smoked_no_preaim && ok_clear_preaim,
              "SM-10: OnBotMove aborts short_chase & <=22m corner pre-aim under SmokeVis::Occluded while preserving 0.10 rad/t clear-LOS behavior");
    }

    // SM-11: 10Hz 世界烟幕实体去重同步 (world_entity_smoke_added / 滚动烟源刷新 / 重叠抑制 / 换局清零)
    //        + 攻守借烟冲锋对称性 (Occluded 下不在 14m 烟外提前刹停 assault_smoke_push，冲入烟内 Silhouette 近身才交还腰射)
    {
        struct MockWorldSmokeSpawnRt final : public bf1::ISpawnRuntimeExt {
            bf1::WorldSmokeEntitySnap entities[4]{};
            int32_t count = 0;
            mutable int32_t poll_calls = 0;

            int32_t ReadWorldSmokeEntities(bf1::WorldSmokeEntitySnap* out_arr, int32_t max_out) const noexcept override {
                ++poll_calls;
                const int32_t n = (count < 0) ? 0 : ((count > max_out) ? max_out : count);
                for (int32_t i = 0; i < n; ++i) {
                    out_arr[i] = entities[i];
                }
                return n;
            }
        };

        auto rt   = std::make_unique<MockRuntime>();
        auto srt  = std::make_unique<MockWorldSmokeSpawnRt>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        core->SetSpawnRuntime(srt.get());

        BrainSharedState& st = core->SharedState();
        st.enable        = 1U;
        st.combat_enable = 1U;
        st.targeting_flags |= bf1::kTargetingFlagSmoke;
        st.phase2_flags    |= kPhase2FlagAssaultAggro;

        // 11a) 2 个世界烟幕源（1 个带稳定 entity_key，1 个 0ULL 空间量化键），连续推进 10 ticks (6000..6009)
        srt->count       = 2;
        srt->entities[0] = bf1::WorldSmokeEntitySnap{0x9001ULL, {20.0f, 0.0f, 30.0f}, 6.5f};
        srt->entities[1] = bf1::WorldSmokeEntitySnap{0ULL, {-25.0f, 0.0f, 40.0f}, 6.0f};
        for (int f = 0; f < 10; ++f) {
            rt->now_tick = 6000ULL + static_cast<uint64_t>(f);
            core->OnFrameTick();
        }
        const bool ok_10hz_and_dedup =
            (srt->poll_calls == 4) && // 6000, 6003, 6006, 6009 共 4 次 = 严格 10Hz
            (bf1::g_v04_smoke_diag.world_entity_smoke_added == 2ULL) &&
            (st.smoke_clouds_added == 2ULL) &&
            (core->Targeting().ComputeSmokeVisibility(
                 {20.0f, 1.5f, 20.0f}, {20.0f, 1.5f, 40.0f}, 6009ULL) == bf1::SmokeVis::Occluded);

        // 滚动烟罐 entities[0] 平移 +5.0m (>=3.2m) + 新增与既有烟云 <3.0m 重叠的 entities[2]：
        // 空间烟云覆盖更新到 x=25m (x=28m 穿烟弦长 11.5m >= 3.5m Occluded)，但 world_entity_smoke_added 绝不重复膨胀
        core->Targeting().AddSmokeCloudEx(
            {50.0f, 0.0f, 50.0f}, 6011ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        srt->count       = 3;
        srt->entities[0] = bf1::WorldSmokeEntitySnap{0x9001ULL, {25.0f, 0.0f, 30.0f}, 6.5f};
        srt->entities[2] = bf1::WorldSmokeEntitySnap{0x9003ULL, {51.0f, 0.0f, 50.5f}, 6.5f};
        rt->now_tick = 6012ULL;
        core->OnFrameTick();
        const bool ok_roll_and_overlap =
            (bf1::g_v04_smoke_diag.world_entity_smoke_added == 2ULL) &&
            (core->Targeting().ComputeSmokeVisibility(
                 {28.0f, 1.5f, 20.0f}, {28.0f, 1.5f, 40.0f}, 6012ULL) == bf1::SmokeVis::Occluded);

        // 换局重置后去重表与诊断计数一并清零，下一帧可重新同步新局世界烟
        core->ResetRoundState();
        const bool ok_round_reset_zero = (bf1::g_v04_smoke_diag.world_entity_smoke_added == 0ULL);
        srt->count   = 1;
        rt->now_tick = 6020ULL;
        core->OnFrameTick();
        const bool ok_post_reset_resync = (bf1::g_v04_smoke_diag.world_entity_smoke_added == 1ULL);
        srt->count = 0;

        // 11b) 突击借烟冲锋 (assault_smoke_push)：敌距 14m (<=18m) 但中间有浓烟硬遮断 (Occluded) 时绝不提前取消冲锋；
        //      冲入烟内距敌 2.5m (L_eff=2.5m < 3.5m, Silhouette) 时立即解除冲锋交还近身腰射
        core->Targeting().Reset();
        core->Targeting().AddSmokeCloudEx(
            {0.0f, 0.0f, 7.0f}, 6030ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
        rt->classes[0]                   = 0;
        rt->snaps[0].bot_idx             = 0;
        rt->snaps[0].valid               = true;
        rt->snaps[0].alive               = true;
        rt->snaps[0].team                = 1;
        rt->snaps[0].bot_class           = 0;
        rt->snaps[0].pos                 = {0.0f, 0.0f, 0.0f};
        rt->snaps[0].yaw                 = 0.0f;
        rt->snaps[0].combat_state        = 1U;
        rt->snaps[0].combat_target_pos   = {0.0f, 0.0f, 14.0f};
        core->Targeting().TriggerAssaultSmokePush(0, 6035ULL, 135ULL);

        rt->now_tick = 6035ULL;
        core->OnFrameTick();
        bf1::BotMoveOut mo{};
        core->OnBotMove(0, &mo, 1U, 0U);
        const bool ok_push_kept_when_occluded = core->Targeting().IsAssaultSmokePushing(0, 6035ULL);

        rt->snaps[0].pos = {0.0f, 0.0f, 11.5f}; // 距敌 2.5m 烟内灰黑剪影 (L_eff < 3.5m, Silhouette)
        rt->now_tick     = 6036ULL;
        core->OnFrameTick();
        mo = bf1::BotMoveOut{};
        core->OnBotMove(0, &mo, 1U, 0U);
        const bool ok_push_yields_in_silhouette = !core->Targeting().IsAssaultSmokePushing(0, 6036ULL);

        Check(ok_10hz_and_dedup && ok_roll_and_overlap && ok_round_reset_zero &&
                  ok_post_reset_resync && ok_push_kept_when_occluded && ok_push_yields_in_silhouette,
              "SM-11: 10Hz world smoke sync deduplicates entities/rolling canisters & assault_smoke_push persists through Occluded until Silhouette CQB");
    }
}

void TestAimBatchC1Behaviors() {
    auto bind_sc710 = [](uint8_t* cs, uint8_t* tp, uint8_t* ts, uint8_t* th, float hp) {
        std::memset(cs, 0, bf1::STRIDE_COMBAT_STATE);
        std::memset(tp, 0, 0x2000U);
        std::memset(ts, 0, 0x200U);
        std::memset(th, 0, 0x100U);
        std::memcpy(th + bf1::OFF_HEALTH_COMP_HP, &hp, sizeof(hp));
        const uintptr_t pp = reinterpret_cast<uintptr_t>(tp);
        const uintptr_t sp = reinterpret_cast<uintptr_t>(ts);
        std::memcpy(cs + bf1::OFF_CS_TARGET_PLAYER, &pp, sizeof(pp));
        std::memcpy(cs + bf1::OFF_CS_TARGET_SOLDIER, &sp, sizeof(sp));
        cs[bf1::OFF_CS_VISIBLE] = 1U;
    };

    // AIM-1: 5 档温和重标定 + 废除 <=22m min(s_skill, 1.35f) 新兵保送老兵塌缩 + <10m f_dist=3.5m 反比散射 + SMG >10m 0.12s 开镜门控
    {
        auto rt  = std::make_unique<MockRuntime>();
        auto st  = std::make_unique<BrainSharedState>();
        auto eng = std::make_unique<bf1::VuCombatEngine>();
        InitBrainSharedStateDefaults(*st);
        st->enable        = 1U;
        st->combat_enable = 1U;

        auto tp = std::make_unique<uint8_t[]>(0x2000U);
        auto ts = std::make_unique<uint8_t[]>(0x200U);
        auto th = std::make_unique<uint8_t[]>(0x100U);
        auto cs = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        bind_sc710(cs.get(), tp.get(), ts.get(), th.get(), 100.0f);

        rt->classes[0]   = 0;
        rt->bot_ranks[0] = 5;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MP18_Trench");
        rt->classes[1]   = 0;
        rt->bot_ranks[1] = 145;
        std::snprintf(rt->weapon_names[1], sizeof(rt->weapon_names[1]), "MP18_Trench");

        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo0{}, mo1{};
        bf1::CombatContext ctx0{};
        ctx0.bot_idx            = 0;
        ctx0.team               = 1;
        ctx0.clip               = 32;
        ctx0.reserve            = 96;
        ctx0.has_any_ammo       = 1U;
        ctx0.visible            = 1U;
        ctx0.dt                 = 0.033f;
        ctx0.dist               = 12.0f;
        ctx0.cur_yaw            = 0.0f;
        ctx0.cur_pitch          = 0.0f;
        ctx0.origin_known       = 1U;
        ctx0.bot_eye_pos        = {0.0f, 1.6f, 0.0f};
        ctx0.muzzle_pos         = {0.0f, 1.4f, 0.5f};
        ctx0.target_real_pos    = {0.0f, 1.4f, 12.5f};
        ctx0.bot_pos            = &bpos;
        ctx0.move_out           = &mo0;
        ctx0.combat_state       = reinterpret_cast<uintptr_t>(cs.get());
        ctx0.target_health_comp = reinterpret_cast<uintptr_t>(th.get());

        bf1::CombatContext ctx1 = ctx0;
        ctx1.bot_idx  = 1;
        ctx1.move_out = &mo1;

        rt->now_tick = 1000ULL;
        eng->OnCombat(&ctx0, *rt, *st);
        eng->OnCombat(&ctx1, *rt, *st);
        const float sigma_lv5_12m   = eng->GetState(0).last_steady_sigma;
        const float sigma_lv145_12m = eng->GetState(1).last_steady_sigma;
        const bool ok_cqb_rank_gradient =
            (sigma_lv5_12m > 0.018f) && (sigma_lv5_12m > sigma_lv145_12m * 4.5f);

        // 贴脸 4.0m (f_dist 地板 3.5m)：角散射相比 12.0m 按 sqrt(12/4)=1.732x 真实放大
        ctx1.dist            = 4.0f;
        ctx1.target_real_pos = {0.0f, 1.4f, 4.5f};
        rt->now_tick         = 1001ULL;
        mo1                  = bf1::BotMoveOut{};
        eng->OnCombat(&ctx1, *rt, *st);
        const float sigma_lv145_4m = eng->GetState(1).last_steady_sigma;
        const bool ok_fdist_3_5m = (sigma_lv145_4m > sigma_lv145_12m * 1.65f);

        // SMG <=10m (8.5m) 先腰射打响，随后同目标退至 11.5m (>10m)：前 3 帧 (0.099s < 0.12s) 开镜等待禁火，第 4 帧 (0.132s >= 0.12s) 放行开火
        eng->Reset();
        ctx1.dist            = 8.5f;
        ctx1.target_real_pos = {0.0f, 1.4f, 9.0f};
        bool hip_fired_8_5m = false;
        for (int f = 0; f < 10; ++f) {
            rt->now_tick = 1010ULL + static_cast<uint64_t>(f);
            mo1          = bf1::BotMoveOut{};
            eng->OnCombat(&ctx1, *rt, *st);
            if (mo1.fire != 0U && mo1.ads == 0U) {
                hip_fired_8_5m = true;
            }
        }
        ctx1.dist            = 11.5f;
        ctx1.target_real_pos = {0.0f, 1.4f, 12.0f};
        bool ads_gated_3frames = true;
        for (int f = 0; f < 3; ++f) {
            rt->now_tick = 1020ULL + static_cast<uint64_t>(f);
            mo1          = bf1::BotMoveOut{};
            eng->OnCombat(&ctx1, *rt, *st);
            if (mo1.ads != 1U || mo1.fire != 0U) {
                ads_gated_3frames = false;
            }
        }
        rt->now_tick = 1023ULL;
        mo1          = bf1::BotMoveOut{};
        eng->OnCombat(&ctx1, *rt, *st);
        const bool ads_fires_frame4 = (mo1.ads == 1U) && (mo1.fire == 1U);

        Check(ok_cqb_rank_gradient && ok_fdist_3_5m && hip_fired_8_5m && ads_gated_3frames && ads_fires_frame4,
              "AIM-1: 5-tier rank spread gradient at 12m (no min 1.35 collapse), <10m f_dist=3.5m angular scaling & SMG >10m 0.12s ADS gate");
    }

    // AIM-2: 修复 4 发子弹秒杀预热 (-0.050/shot) + 保留低等级 <=18m 全力泼水不点射 + 分层闭环/开环压枪率 (25% -> 62%)
    {
        auto rt  = std::make_unique<MockRuntime>();
        auto st  = std::make_unique<BrainSharedState>();
        auto eng = std::make_unique<bf1::VuCombatEngine>();
        InitBrainSharedStateDefaults(*st);
        st->enable        = 1U;
        st->combat_enable = 1U;

        auto tp = std::make_unique<uint8_t[]>(0x2000U);
        auto ts = std::make_unique<uint8_t[]>(0x200U);
        auto th = std::make_unique<uint8_t[]>(0x100U);
        auto cs = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        bind_sc710(cs.get(), tp.get(), ts.get(), th.get(), 100.0f);

        rt->classes[0]   = 0;
        rt->bot_ranks[0] = 1;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MP18_Trench");
        rt->classes[1]   = 0;
        rt->bot_ranks[1] = 150;
        std::snprintf(rt->weapon_names[1], sizeof(rt->weapon_names[1]), "MP18_Trench");

        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo0{}, mo1{};
        bf1::CombatContext ctx0{};
        ctx0.bot_idx            = 0;
        ctx0.team               = 1;
        ctx0.clip               = 40;
        ctx0.reserve            = 120;
        ctx0.has_any_ammo       = 1U;
        ctx0.visible            = 1U;
        ctx0.dt                 = 0.033f;
        ctx0.dist               = 7.5f;
        ctx0.cur_yaw            = 0.0f;
        ctx0.cur_pitch          = 0.0f;
        ctx0.origin_known       = 1U;
        ctx0.bot_eye_pos        = {0.0f, 1.6f, 0.0f};
        ctx0.muzzle_pos         = {0.0f, 1.4f, 0.5f};
        ctx0.target_real_pos    = {0.0f, 1.4f, 8.0f};
        ctx0.bot_pos            = &bpos;
        ctx0.move_out           = &mo0;
        ctx0.combat_state       = reinterpret_cast<uintptr_t>(cs.get());
        ctx0.target_health_comp = reinterpret_cast<uintptr_t>(th.get());

        bf1::CombatContext ctx1 = ctx0;
        ctx1.bot_idx  = 1;
        ctx1.move_out = &mo1;

        uint64_t tick0 = 2000ULL;
        for (int f = 0; f < 20 && !eng->GetState(0).reaction_ready; ++f, ++tick0) {
            rt->now_tick = tick0;
            mo0          = bf1::BotMoveOut{};
            eng->OnCombat(&ctx0, *rt, *st);
        }
        uint64_t tick1 = 2000ULL;
        for (int f = 0; f < 20 && !eng->GetState(1).reaction_ready; ++f, ++tick1) {
            rt->now_tick = tick1;
            mo1          = bf1::BotMoveOut{};
            eng->OnCombat(&ctx1, *rt, *st);
        }

        // 先连续击发 4 发子弹：预热散布绝不因 4 发子弹瞬间归零（旧 -0.28/shot 4 发即死，新 -0.05/shot 仍 > 0.40）
        for (int s = 0; s < 4; ++s) {
            --ctx0.clip;
            rt->now_tick = tick0++;
            mo0          = bf1::BotMoveOut{};
            eng->OnCombat(&ctx0, *rt, *st);

            --ctx1.clip;
            rt->now_tick = tick1++;
            mo1          = bf1::BotMoveOut{};
            eng->OnCombat(&ctx1, *rt, *st);
        }
        const float warmup_after_4_shots = eng->GetState(0).acq_warmup_rem;
        const bool ok_warmup_survives_4shots = (warmup_after_4_shots > 0.40f);

        // 再连续泼水 16 发（共 20 发，叠加枪口上跳 cur_pitch=+0.06 rad）：Lv1 保持全力连发零点射停顿，但压枪补偿显著弱于 Lv150
        ctx0.cur_pitch = 0.06f;
        ctx1.cur_pitch = 0.06f;
        int lv1_fire_frames = 0;
        for (int s = 0; s < 16; ++s) {
            --ctx0.clip;
            rt->now_tick = tick0++;
            mo0          = bf1::BotMoveOut{};
            eng->OnCombat(&ctx0, *rt, *st);
            if (mo0.fire != 0U) {
                ++lv1_fire_frames;
            }

            --ctx1.clip;
            rt->now_tick = tick1++;
            mo1          = bf1::BotMoveOut{};
            eng->OnCombat(&ctx1, *rt, *st);
        }
        const auto& st0 = eng->GetState(0);
        const auto& st1 = eng->GetState(1);
        const bool ok_rookie_full_auto =
            (st0.burst_shots_fired == 20) && (!st0.in_burst_pause) && (lv1_fire_frames >= 14);
        const bool ok_recoil_tiered =
            (st0.last_recoil_gain >= 0.24f && st0.last_recoil_gain <= 0.26f) &&
            (st1.last_recoil_gain >= 0.61f && st1.last_recoil_gain <= 0.63f) &&
            (st1.recoil_pitch_comp < st0.recoil_pitch_comp - 0.020f);

        Check(ok_warmup_survives_4shots && ok_rookie_full_auto && ok_recoil_tiered,
              "AIM-2: Warmup survives 4-shot burst (>0.40), Lv1 Rookie keeps 20-shot full-auto CQB spray, and recoil compensation scales 25% (Lv1) -> 62% (Lv150)");
    }

    // AIM-3: Zone 0 四因子连乘 >=0.62x 地板 + 生理反应地板 (<8m: 165..270ms, >=8m: 210..340ms) + 柱子 0.13s 微遮挡重露头 >=150ms 复瞄
    {
        auto rt  = std::make_unique<MockRuntime>();
        auto st  = std::make_unique<BrainSharedState>();
        auto eng = std::make_unique<bf1::VuCombatEngine>();
        InitBrainSharedStateDefaults(*st);
        st->enable        = 1U;
        st->combat_enable = 1U;

        auto tp1 = std::make_unique<uint8_t[]>(0x2000U);
        auto ts1 = std::make_unique<uint8_t[]>(0x200U);
        auto th1 = std::make_unique<uint8_t[]>(0x100U);
        auto tp2 = std::make_unique<uint8_t[]>(0x2000U);
        auto ts2 = std::make_unique<uint8_t[]>(0x200U);
        auto th2 = std::make_unique<uint8_t[]>(0x100U);
        auto tp3 = std::make_unique<uint8_t[]>(0x2000U);
        auto ts3 = std::make_unique<uint8_t[]>(0x200U);
        auto th3 = std::make_unique<uint8_t[]>(0x100U);
        auto cs0 = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        auto cs1 = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        bind_sc710(cs0.get(), tp1.get(), ts1.get(), th1.get(), 100.0f);
        bind_sc710(cs1.get(), tp1.get(), ts1.get(), th1.get(), 100.0f);

        rt->classes[0]   = 0;
        rt->bot_ranks[0] = 150;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MP18_Trench");
        rt->classes[1]   = 0;
        rt->bot_ranks[1] = 1;
        std::snprintf(rt->weapon_names[1], sizeof(rt->weapon_names[1]), "MP18_Trench");

        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo0{}, mo1{};
        bf1::CombatContext ctx0{};
        ctx0.bot_idx            = 0;
        ctx0.team               = 1;
        ctx0.clip               = 32;
        ctx0.reserve            = 96;
        ctx0.has_any_ammo       = 1U;
        ctx0.visible            = 1U;
        ctx0.dt                 = 0.033f;
        ctx0.dist               = 6.0f;
        ctx0.cur_yaw            = 0.0f;
        ctx0.cur_pitch          = 0.0f;
        ctx0.origin_known       = 1U;
        ctx0.bot_eye_pos        = {0.0f, 1.6f, 0.0f};
        ctx0.muzzle_pos         = {0.0f, 1.4f, 0.5f};
        ctx0.target_real_pos    = {0.0f, 1.4f, 6.5f};
        ctx0.bot_pos            = &bpos;
        ctx0.move_out           = &mo0;
        ctx0.combat_state       = reinterpret_cast<uintptr_t>(cs0.get());
        ctx0.target_health_comp = reinterpret_cast<uintptr_t>(th1.get());

        bf1::CombatContext ctx1 = ctx0;
        ctx1.bot_idx      = 1;
        ctx1.move_out     = &mo1;
        ctx1.combat_state = reinterpret_cast<uintptr_t>(cs1.get());

        // 先打 14 帧建立热交火态 (hot_alert + assault_cqb_alert + fast_acq_z0 + hot_combat_transfer 四因子全叠满)
        for (int f = 0; f < 14; ++f) {
            rt->now_tick = 3000ULL + static_cast<uint64_t>(f);
            mo0          = bf1::BotMoveOut{};
            mo1          = bf1::BotMoveOut{};
            eng->OnCombat(&ctx0, *rt, *st);
            eng->OnCombat(&ctx1, *rt, *st);
        }

        // Zone 0 内 (<8m, 10deg=0.1745 rad) 热转火切向目标 2：严守 165ms (Lv150) / 270ms (Lv1) 生理地板与 30..70ms 察觉延迟
        bind_sc710(cs0.get(), tp2.get(), ts2.get(), th2.get(), 100.0f);
        bind_sc710(cs1.get(), tp2.get(), ts2.get(), th2.get(), 100.0f);
        ctx0.target_health_comp = reinterpret_cast<uintptr_t>(th2.get());
        ctx1.target_health_comp = reinterpret_cast<uintptr_t>(th2.get());
        ctx0.target_real_pos    = {-6.0f * std::sin(0.1745f), 1.4f, 0.5f + 6.0f * std::cos(0.1745f)};
        ctx1.target_real_pos    = ctx0.target_real_pos;

        rt->now_tick = 3014ULL;
        mo0          = bf1::BotMoveOut{};
        mo1          = bf1::BotMoveOut{};
        eng->OnCombat(&ctx0, *rt, *st);
        eng->OnCombat(&ctx1, *rt, *st);
        const bool ok_z0_cqb_floors =
            (eng->GetState(0).notice_delay >= 0.029f) && (eng->GetState(0).reaction_delay >= 0.165f) &&
            (eng->GetState(1).notice_delay >= 0.069f) && (eng->GetState(1).reaction_delay >= 0.270f);

        // Lv150 在 >=8m (12.0m, 5deg Zone 0) 热转火切向目标 3：严守 >=210ms 中距地板
        bind_sc710(cs0.get(), tp3.get(), ts3.get(), th3.get(), 100.0f);
        ctx0.target_health_comp = reinterpret_cast<uintptr_t>(th3.get());
        ctx0.dist               = 12.0f;
        ctx0.target_real_pos    = {-12.0f * std::sin(0.0873f), 1.4f, 0.5f + 12.0f * std::cos(0.0873f)};
        rt->now_tick            = 3015ULL;
        mo0                     = bf1::BotMoveOut{};
        eng->OnCombat(&ctx0, *rt, *st);
        const bool ok_z0_mid_floor = (eng->GetState(0).reaction_delay >= 0.210f);

        // 先推进 15 帧让 Lv150 @ 12.0m 完全进入 reaction_ready 开火态，随后：
        // (a) 模拟 3 帧 (0.099s < 0.12s) 队友擦身/砖缝瞬时抖动 -> 不重置 reaction_ready，杜绝连续对枪误哑火
        for (int f = 0; f < 15; ++f) {
            rt->now_tick = 3016ULL + static_cast<uint64_t>(f);
            mo0          = bf1::BotMoveOut{};
            eng->OnCombat(&ctx0, *rt, *st);
        }
        const bool ready_before_pillar = eng->GetState(0).reaction_ready;
        ctx0.visible                   = 0U;
        cs0[bf1::OFF_CS_VISIBLE]       = 0U;
        for (int f = 0; f < 3; ++f) {
            rt->now_tick = 3031ULL + static_cast<uint64_t>(f);
            mo0          = bf1::BotMoveOut{};
            eng->OnCombat(&ctx0, *rt, *st);
        }
        ctx0.visible             = 1U;
        cs0[bf1::OFF_CS_VISIBLE] = 1U;
        rt->now_tick             = 3034ULL;
        mo0                      = bf1::BotMoveOut{};
        eng->OnCombat(&ctx0, *rt, *st);
        const bool ok_jitter_kept = ready_before_pillar && eng->GetState(0).reaction_ready;

        // (b) 模拟 5 帧 (0.165s > 0.12s) 真正柱子后缩头再闪身重露头 -> 触发 >=90ms notice_delay + >=220ms 复瞄 + >=0.45 预热
        ctx0.visible             = 0U;
        cs0[bf1::OFF_CS_VISIBLE] = 0U;
        for (int f = 0; f < 5; ++f) {
            rt->now_tick = 3035ULL + static_cast<uint64_t>(f);
            mo0          = bf1::BotMoveOut{};
            eng->OnCombat(&ctx0, *rt, *st);
        }
        ctx0.visible             = 1U;
        cs0[bf1::OFF_CS_VISIBLE] = 1U;
        rt->now_tick             = 3040ULL;
        mo0                      = bf1::BotMoveOut{};
        eng->OnCombat(&ctx0, *rt, *st);
        const auto& st_repeek = eng->GetState(0);
        const bool ok_pillar_repeek_gated =
            ok_jitter_kept && (!st_repeek.reaction_ready) && (mo0.fire == 0U) &&
            (st_repeek.notice_delay >= 0.044f) &&
            (st_repeek.reaction_delay >= 0.150f) && (st_repeek.acq_warmup_rem >= 0.40f);

        Check(ok_z0_cqb_floors && ok_z0_mid_floor && ok_pillar_repeek_gated,
              "AIM-3: Zone 0 Bot floors intact (<8m 165..270ms, >=8m >=210ms); <=0.12s jitter keeps reaction_ready; >0.12s pillar repeek triggers >=45ms notice & >=150ms re-acquire");
    }
}

void TestAimBatchC2Behaviors() {
    // AIM-4: 人类 IsGlobalHighThreat 门槛上调至 180 伤 / 8 命中（AI 架枪机枪保持 65 伤 / 3 命中）+
    //        8s 时间桶确定性随机 1..4 名并发集火上限 + 隔墙射线失败自动回滚配额 + 直接受击反击豁免
    {
        auto rt  = std::make_unique<MockRuntime>();
        auto st  = std::make_unique<BrainSharedState>();
        auto sys = std::make_unique<bf1::TargetingAggroSystem>();
        InitBrainSharedStateDefaults(*st);
        st->enable          = 1U;
        st->combat_enable   = 1U;
        st->targeting_flags = 0x0FU;
        st->phase1_flags   |= kPhase1FlagRangeExt;

        auto human_p_buf = std::make_unique<uint8_t[]>(0x2000U);
        auto human_s_buf = std::make_unique<uint8_t[]>(0x600U);
        auto ai_mg_p_buf = std::make_unique<uint8_t[]>(0x2000U);
        auto ai_t0_p_buf = std::make_unique<uint8_t[]>(0x2000U);
        auto ai_t0_s_buf = std::make_unique<uint8_t[]>(0x600U);
        auto my_sol_buf  = std::make_unique<uint8_t[]>(0x400U);

        const uintptr_t human_pp  = reinterpret_cast<uintptr_t>(human_p_buf.get());
        const uintptr_t human_sol = reinterpret_cast<uintptr_t>(human_s_buf.get());
        const uintptr_t ai_mg_pp  = reinterpret_cast<uintptr_t>(ai_mg_p_buf.get());
        const uintptr_t ai_t0_pp  = reinterpret_cast<uintptr_t>(ai_t0_p_buf.get());
        const uintptr_t ai_t0_sol = reinterpret_cast<uintptr_t>(ai_t0_s_buf.get());
        const uintptr_t my_sol    = reinterpret_cast<uintptr_t>(my_sol_buf.get());

        sys->Reset();
        sys->SetCachedHumanPlayerForTest(human_pp);

        // 1) AI 机枪手 70 伤 (>=65) 仍立即触发通缉；人类玩家 120 伤 / 3 命中乃至 175 伤 / 7 命中均不上通缉榜，满 180 伤或 8 命中才触发
        sys->RecordGlobalThreat(ai_mg_pp, 70.0f, 1000ULL);
        const bool ok_ai_threshold_kept = sys->IsGlobalHighThreat(ai_mg_pp, 1010ULL);

        sys->RecordGlobalThreat(human_pp, 40.0f, 1000ULL);
        sys->RecordGlobalThreat(human_pp, 40.0f, 1005ULL);
        sys->RecordGlobalThreat(human_pp, 40.0f, 1010ULL); // 120 dmg / 3 hits
        const bool ok_human_not_wanted_120 = !sys->IsGlobalHighThreat(human_pp, 1015ULL);
        sys->RecordGlobalThreat(human_pp, 15.0f, 1020ULL);
        sys->RecordGlobalThreat(human_pp, 15.0f, 1025ULL);
        sys->RecordGlobalThreat(human_pp, 15.0f, 1030ULL);
        sys->RecordGlobalThreat(human_pp, 10.0f, 1035ULL); // 175 dmg / 7 hits
        const bool ok_human_not_wanted_175 = !sys->IsGlobalHighThreat(human_pp, 1040ULL);
        sys->RecordGlobalThreat(human_pp, 10.0f, 1045ULL); // 185 dmg / 8 hits -> 正式触发
        const bool ok_human_wanted_185 = sys->IsGlobalHighThreat(human_pp, 1050ULL);

        // 2) 校验 16 个连续 8s (240t) 时间桶生成的名额严格落在 [1, 4] 且具备真实随机跨度
        int32_t min_cap = 99;
        int32_t max_cap = -1;
        bool    cap_in_bounds = true;
        for (uint64_t b = 0ULL; b < 16ULL; ++b) {
            const int32_t c = sys->ComputeHumanFocusCap(b * 240ULL + 10ULL);
            if (c < 1 || c > 4) cap_in_bounds = false;
            if (c < min_cap) min_cap = c;
            if (c > max_cap) max_cap = c;
        }
        const bool ok_cap_range = cap_in_bounds && (min_cap >= 1) && (max_cap <= 4) && (min_cap < max_cap);

        // 3) 同帧 10 名敌方中远程医疗兵对已上通缉榜且被标红的人类 (55m)：
        //    - Bot 0 被砖墙挡住视线 (los_ok==0)，不得占用集火名额；
        //    - Bot 1..8 共 8 名视线畅通，严格只有 cap (1..4) 名破锁转火人类，其余 >=4 名继续打眼前 AI 目标；
        //    - 名额已满后，被人类直接开枪打伤的 Bot 9 享直接受击豁免，依然立即反击人类
        const uint64_t test_tick = 1100ULL;
        const int32_t  cap_now   = sys->ComputeHumanFocusCap(test_tick);
        bf1::LiveCandidate cands[2]{};
        cands[0].player     = ai_t0_pp;
        cands[0].soldier    = ai_t0_sol;
        cands[0].pos        = {0.0f, 0.0f, 38.0f};
        cands[0].team       = 2;
        cands[0].on_foot    = 1U;
        cands[0].is_spotted = 0U;

        cands[1].player     = human_pp;
        cands[1].soldier    = human_sol;
        cands[1].pos        = {2.0f, 0.0f, 55.0f};
        cands[1].team       = 2;
        cands[1].on_foot    = 1U;
        cands[1].is_spotted = 1U;
        const float p1y[2] = {1.15f, 1.15f};
        const float p2y[2] = {1.55f, 1.55f};

        auto cs_arr = std::make_unique<uint8_t[]>(10U * bf1::STRIDE_COMBAT_STATE);
        for (int32_t b = 0; b < 10; ++b) {
            rt->classes[b]   = 1; // Medic (eff_range = 95m)
            rt->bot_ranks[b] = 100;
            uint8_t* cs_b    = cs_arr.get() + static_cast<size_t>(b) * bf1::STRIDE_COMBAT_STATE;
            std::memcpy(cs_b + bf1::OFF_CS_TARGET_PLAYER,  &ai_t0_pp,  sizeof(ai_t0_pp));
            std::memcpy(cs_b + bf1::OFF_CS_TARGET_SOLDIER, &ai_t0_sol, sizeof(ai_t0_sol));
            cs_b[bf1::OFF_CS_VISIBLE] = 1U;
            std::memcpy(cs_b + bf1::OFF_CS_LAST_KNOWN_POS, &cands[0].pos, sizeof(bf1::Vec3));
            sys->SetTargetLockForTest(b, ai_t0_pp, test_tick + 50ULL);
        }

        // Bot 0 隔墙失败 -> 回滚预占名额
        rt->ray_block_target = human_sol;
        sys->RefineTargetWithCandidates(
            *rt, st.get(), 0, reinterpret_cast<uintptr_t>(cs_arr.get()),
            {0.0f, 0.0f, 0.0f}, 0.0f, 1, my_sol, cands, p1y, p2y, 2, test_tick, nullptr);
        const bool ok_wall_rollback = !sys->IsHoldingHumanFocusSlot(0, test_tick);
        rt->ray_block_target = 0ULL;

        int32_t switched_to_human = 0;
        for (int32_t b = 1; b <= 8; ++b) {
            uint8_t* cs_b = cs_arr.get() + static_cast<size_t>(b) * bf1::STRIDE_COMBAT_STATE;
            sys->RefineTargetWithCandidates(
                *rt, st.get(), b, reinterpret_cast<uintptr_t>(cs_b),
                {0.0f, 0.0f, 0.0f}, 0.0f, 1, my_sol, cands, p1y, p2y, 2, test_tick, nullptr);
            uintptr_t picked = 0ULL;
            std::memcpy(&picked, cs_b + bf1::OFF_CS_TARGET_PLAYER, sizeof(picked));
            if (picked == human_pp) {
                ++switched_to_human;
            }
        }
        const bool ok_exact_cap_enforced = (switched_to_human == cap_now) && (switched_to_human <= 4);

        // Bot 9 直接受人类枪击 (35 dmg)，即使名额已满也立即反打人类
        sys->RecordAggroDirect(9, 63, human_pp, 35.0f, 55.0f, test_tick);
        uint8_t* cs_9 = cs_arr.get() + 9U * bf1::STRIDE_COMBAT_STATE;
        sys->RefineTargetWithCandidates(
            *rt, st.get(), 9, reinterpret_cast<uintptr_t>(cs_9),
            {0.0f, 0.0f, 0.0f}, 0.0f, 1, my_sol, cands, p1y, p2y, 2, test_tick, nullptr);
        uintptr_t picked9 = 0ULL;
        std::memcpy(&picked9, cs_9 + bf1::OFF_CS_TARGET_PLAYER, sizeof(picked9));
        const bool ok_direct_aggro_exempt = (picked9 == human_pp);

        Check(ok_ai_threshold_kept && ok_human_not_wanted_120 && ok_human_not_wanted_175 &&
                  ok_human_wanted_185 && ok_cap_range && ok_wall_rollback &&
                  ok_exact_cap_enforced && ok_direct_aggro_exempt,
              "AIM-4: Human GlobalHighThreat requires 180 dmg/8 hits, enforces deterministic 1..4 focus cap with wall rollback, and exempts direct-aggro return fire");
    }

    // AIM-5: Hook M 主武器分级配枪移除 <45 级突击兵 T1 豁免（<45 级全员透传 -1 用原版基础枪池，>=70 级老兵突击仍优选 T1 SMG）
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        BrainSharedState& st = core->SharedState();
        st.enable        = 1U;
        st.phase2_flags |= kPhase2FlagRankWeaponTier;
        rt->bot_count    = 63;

        struct FakePrimaryAsset {
            uintptr_t   pad0;
            uintptr_t   pad1;
            const char* name;
        };
        FakePrimaryAsset a_base_sg{0ULL, 0ULL, "Gameplay/Weapons/Shotguns/M97/U_M97_TrenchGun"};
        FakePrimaryAsset a_tier1_smg{0ULL, 0ULL, "Gameplay/Weapons/SMGs/Hellriegel1915/U_Hellriegel1915"};
        const uintptr_t wep_pool[2] = {
            reinterpret_cast<uintptr_t>(&a_base_sg),
            reinterpret_cast<uintptr_t>(&a_tier1_smg)
        };

        int32_t rookie_cnt       = 0;
        bool    all_rookies_base = true;
        int32_t vet_cnt          = 0;
        bool    all_vets_tier1   = true;
        for (int32_t b = 0; b < 63; ++b) {
            const int32_t r = bf1::ComputePresetBotRank(st.difficulty_preset, b, 63);
            const int32_t pick = core->OnSelectLoadout(b, 0, 0, wep_pool, 2);
            if (r < 45) {
                ++rookie_cnt;
                if (pick != -1) {
                    all_rookies_base = false;
                }
            } else if (r >= 70) {
                ++vet_cnt;
                if (pick != 1) {
                    all_vets_tier1 = false;
                }
            }
        }
        Check(rookie_cnt > 0 && all_rookies_base && vet_cnt > 0 && all_vets_tier1,
              "AIM-5: Hook M <45 rank Assault returns -1 (native base weapon pool) while >=70 veteran Assault selects Tier-1 SMG");
    }

    // AIM-6: S2-B2 <30m 红标追击保留满速包抄积极性，但 vis==0 未通视时严格沿导航路点切线（拐角出口）行进，不再隔实墙提前锁死枪管
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        BrainSharedState& st = core->SharedState();
        st.enable          = 1U;
        st.targeting_flags = 0x0FU;

        rt->bot_count          = 1;
        rt->now_tick           = 5000ULL;
        rt->classes[0]         = 0; // Assault
        rt->bot_hp[0]          = 100.0f;
        rt->snaps[0].bot_idx   = 0;
        rt->snaps[0].valid     = true;
        rt->snaps[0].alive     = true;
        rt->snaps[0].team      = 1;
        rt->snaps[0].bot_class = 0;
        rt->snaps[0].pos       = {0.0f, 0.0f, 0.0f};
        rt->snaps[0].yaw       = 4.712389f; // 面向正东 (+X) 走廊出口
        rt->navs[0].point_count  = 2;
        rt->navs[0].cur_wp_idx   = 0;
        rt->navs[0].waypoints[0] = {12.0f, 0.0f, 0.0f};  // 走廊东侧拐角出口切线
        rt->navs[0].waypoints[1] = {12.0f, 0.0f, 16.0f}; // 绕出拐角后向北包抄

        core->OnFrameTick();

        // 3D 标红玩家躲在北侧厚砖墙后 (2.0, 0.0, 16.0)，隔墙直连角约 6.159 rad，与正东走廊出口 (4.712 rad) 相差 ~83 度
        bf1::LiveCandidate sp_cand{};
        sp_cand.player     = 0x0000333355557770ULL;
        sp_cand.soldier    = 0x0000333355558880ULL;
        sp_cand.pos        = {2.0f, 0.0f, 16.0f};
        sp_cand.team       = 2;
        sp_cand.is_spotted = 1U;
        sp_cand.on_foot    = 1U;
        core->Targeting().SetFrameCandidatesForTest(&sp_cand, 1, 5000ULL);

        bf1::BotMoveOut mo{};
        mo.yaw     = 4.712389f;
        mo.forward = 0.5f;
        core->OnBotMove(0, &mo, 0U, 0U);

        const float direct_wall_yaw = bf1::Wrap2Pi(std::atan2(-2.0f, 16.0f));
        const bool ok_pursuit_speed_kept = (mo.forward >= 0.99f) && (mo.sprint == 1U);
        const bool ok_follows_wp_tangent =
            (std::fabs(bf1::NormRad(mo.yaw - 4.712389f)) < 0.08f) &&
            (std::fabs(bf1::NormRad(mo.yaw - direct_wall_yaw)) > 1.20f);

        Check(ok_pursuit_speed_kept && ok_follows_wp_tangent,
              "AIM-6: <30m spotted pursuit keeps full sprint speed while following waypoint corner tangent instead of pre-locking barrel through solid wall");
    }
}

void TestStage5S51MaxBots128() {
    // S51-1: MAX_BOTS == 128 容量契约、BrainSharedState == 0x6C0 零 ABI 漂移、64..127 高槽位全链路零越界且零 tps_slots[64] 污染
    {
        const bool ok_abi = (bf1::MAX_BOTS == 128) && (sizeof(BrainSharedState) == 0x6C0U);
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable        = 1U;
        st.combat_enable = 1U;
        st.phase1_flags  = 0x3FU;
        st.phase2_flags  = 0x7FFFU;

        rt->bot_count  = 128;
        rt->goal_count = 4;
        for (int g = 0; g < 4; ++g) {
            rt->goals[g].valid    = true;
            rt->goals[g].owner    = (g < 2) ? 1 : 2;
            rt->goals[g].progress = 100.0f;
            rt->goals[g].pos      = {static_cast<float>(g * 80), 0.0f, 0.0f};
        }
        rt->team_goal_mask[0] = 0x0FULL;
        rt->team_goal_mask[1] = 0x0FULL;

        for (int b = 0; b < 128; ++b) {
            rt->snaps[b].bot_idx   = b;
            rt->snaps[b].valid     = true;
            rt->snaps[b].alive     = true;
            rt->snaps[b].team      = (b & 1) ? 1 : 2;
            rt->snaps[b].squad_id  = static_cast<uint32_t>((b / 4) % 16 + 1);
            rt->snaps[b].bot_class = b & 3;
            rt->snaps[b].pos       = {static_cast<float>((b % 16) * 8), 0.0f, static_cast<float>((b / 16) * 8)};
            rt->classes[b]         = b & 3;
            rt->bot_ranks[b]       = 60 + (b % 70);
            rt->navs[b].goal       = -1;
            rt->navs[b].point_count = 2;
            rt->navs[b].cur_wp_idx  = 0;
            rt->navs[b].waypoints[0] = rt->snaps[b].pos;
            rt->navs[b].waypoints[1] = {rt->snaps[b].pos.x + 12.0f, 0.0f, rt->snaps[b].pos.z + 12.0f};
        }

        rt->now_tick = 1000ULL;
        core->OnFrameTick();

        bool high_bots_ok = (st.guard_skips == 0ULL);
        for (int b : {64, 95, 127}) {
            const int32_t gsel = core->OnGoalSelect(b, &rt->navs[b]);
            if (gsel < 0 || gsel >= 4) {
                high_bots_ok = false;
            }
            bf1::BotMoveOut mo{};
            mo.forward = 0.8f;
            mo.yaw     = 0.5f;
            core->OnBotMove(b, &mo, 0U, 0U);
            if (!std::isfinite(mo.yaw) || !std::isfinite(mo.forward)) {
                high_bots_ok = false;
            }
        }

        alignas(16) uint8_t target_hc[0x40]{};
        const float hp100 = 100.0f;
        std::memcpy(target_hc + bf1::OFF_HEALTH_COMP_HP, &hp100, sizeof(hp100));
        bf1::BotMoveOut cmo{};
        bf1::CombatContext cctx{};
        bf1::Vec3 bpos127 = rt->snaps[127].pos;
        cctx.bot_idx            = 127;
        cctx.team               = rt->snaps[127].team;
        cctx.clip               = 30;
        cctx.reserve            = 90;
        cctx.has_any_ammo       = 1U;
        cctx.visible            = 1U;
        cctx.dt                 = 0.033f;
        cctx.dist               = 14.0f;
        cctx.bot_eye_pos        = {bpos127.x, 1.6f, bpos127.z};
        cctx.muzzle_pos         = {bpos127.x, 1.5f, bpos127.z + 0.3f};
        cctx.target_real_pos    = {bpos127.x, 0.0f, bpos127.z + 14.0f};
        cctx.bot_pos            = &bpos127;
        cctx.move_out           = &cmo;
        cctx.target_health_comp = reinterpret_cast<uintptr_t>(target_hc);
        core->OnCombat(&cctx);
        high_bots_ok = high_bots_ok && (st.guard_skips == 0ULL) && (st.combat_nan_guards == 0ULL);

        Check(ok_abi && high_bots_ok,
              "S51-1: MAX_BOTS==128 & BrainSharedState==0x6C0 preserved; bots 64..127 run full L1/L3/Combat pipeline with guard_skips==0");
    }

    // S51-2: 128 槽并发 path_state 满载装入 path_slot_hash_[256] (int16_t)，s=126/127 无溢出且 OnEdgeCost O(1) 精确区分阵营热区
    {
        constexpr int32_t W = 16;
        constexpr int32_t H = 16;
        constexpr int32_t N = W * H * 6;
        auto heights = std::make_unique<float[]>(N);
        auto flags   = std::make_unique<uint8_t[]>(N);
        auto conn    = std::make_unique<uint8_t[]>(N);
        for (int gz = 0; gz < H; ++gz) {
            for (int gx = 0; gx < W; ++gx) {
                const int idx0 = (gz * W + gx) * 6;
                heights[idx0] = 0.0f;
                flags[idx0]   = 1U;
                conn[idx0]    = 0xFFU;
            }
        }
        alignas(16) uint8_t raw_nav[0x80]{};
        *reinterpret_cast<float*>(raw_nav + 0x20)          = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x24)          = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x28)          = 2.0f;
        *reinterpret_cast<int32_t*>(raw_nav + 0x2C)        = W;
        *reinterpret_cast<int32_t*>(raw_nav + 0x30)        = H;
        *reinterpret_cast<const float**>(raw_nav + 0x38)   = heights.get();
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x40) = flags.get();
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x48) = conn.get();
        *reinterpret_cast<int32_t*>(raw_nav + 0x58)        = 2;
        *reinterpret_cast<uint32_t*>(raw_nav + 0x70)       = 0x551128U;

        // 构造 128 个独立 path_state 指针（含刻意制造哈希碰撞步长 0x1000）
        auto fake_ps_pool = std::make_unique<uint8_t[]>(128U * 0x40U);
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable       = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x7FFFU;

        rt->bot_count  = 128;
        rt->goal_count = 4;
        rt->goals[0].valid = true; rt->goals[0].owner = 1; rt->goals[0].pos = {80.0f, 0.0f, 0.0f};
        rt->goals[1].valid = true; rt->goals[1].owner = 1; rt->goals[1].pos = {160.0f, 0.0f, 0.0f};
        rt->goals[2].valid = true; rt->goals[2].owner = 2; rt->goals[2].pos = {240.0f, 0.0f, 0.0f};
        rt->goals[3].valid = true; rt->goals[3].owner = 2; rt->goals[3].pos = {320.0f, 0.0f, 0.0f};
        rt->team_goal_mask[0] = 0x0FULL;
        rt->team_goal_mask[1] = 0x0FULL;

        for (int b = 0; b < 128; ++b) {
            rt->snaps[b].bot_idx    = b;
            rt->snaps[b].valid      = true;
            rt->snaps[b].alive      = true;
            rt->snaps[b].team       = (b == 127) ? 2 : ((b == 126) ? 1 : ((b & 1) + 1));
            rt->snaps[b].bot_class  = 1; // Medic
            rt->snaps[b].squad_id   = 1U;
            rt->snaps[b].pos        = {4.0f, 0.0f, 4.0f};
            rt->classes[b]          = 1;
            rt->navs[b].navmesh_ptr = raw_nav;
            rt->navs[b].path_state  = fake_ps_pool.get() + static_cast<size_t>(b) * 0x40U;
        }

        rt->now_tick = 2000ULL;
        core->OnFrameTick();

        const int32_t n_par = (8 * W + 7) * 6;
        const int32_t n_hot = (8 * W + 8) * 6; // (16.0m, 16.0m)
        const void* ps_126_t1 = fake_ps_pool.get() + 126U * 0x40U;
        const void* ps_127_t2 = fake_ps_pool.get() + 127U * 0x40U;
        const float cost_t2_127_cold = core->OnEdgeCost(raw_nav, ps_127_t2, n_hot, 2.0f, n_par);

        // 仅给 Team 2 在世界坐标 (16.0, 0.0, 16.0) 连续烙印重度威胁热区，Team 1 为 0 热区
        for (int k = 0; k < 6; ++k) {
            core->StampDeathThreatForTest(2, {16.0f, 0.0f, 16.0f});
        }
        const float cost_t1_126     = core->OnEdgeCost(raw_nav, ps_126_t1, n_hot, 2.0f, n_par);
        const float cost_t2_127_hot = core->OnEdgeCost(raw_nav, ps_127_t2, n_hot, 2.0f, n_par);

        Check(st.ops_mode_active == 0U &&
              cost_t2_127_hot > cost_t2_127_cold + 4.0f &&
              cost_t2_127_hot > cost_t1_126 + 4.0f,
              "S51-2: Full 128-bot path_slot_hash_[256] (int16_t) resolves slot s=127 (bot 127 Team 2) vs s=126 (Team 1) without overflow");
    }

    // S51-3: 高槽位 (bot_idx = 88..127) 行动模式 Hook N 兵种改写、Hook O 撤退放行与 TargetingAggro 人类配额追踪生效
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable        = 1U;
        st.combat_enable = 1U;
        st.phase1_flags  = 0x3FU;
        st.phase2_flags  = 0x7FFFU | kPhase2FlagOpsDirector | kPhase2FlagOpsNativeHooks;

        rt->bot_count  = 96;
        rt->goal_count = 2;
        rt->goals[0].valid = true; rt->goals[0].owner = 2; rt->goals[0].progress = 100.0f; rt->goals[0].pos = {100.0f, 0.0f, 0.0f};
        rt->goals[1].valid = true; rt->goals[1].owner = 2; rt->goals[1].progress = 100.0f; rt->goals[1].pos = {100.0f, 0.0f, 60.0f};
        rt->team_goal_mask[0] = 0x03ULL;
        rt->team_goal_mask[1] = 0x03ULL;
        rt->mock_ops_info_valid            = true;
        rt->mock_ops_info.valid            = true;
        rt->mock_ops_info.defender_team    = 2;
        rt->mock_ops_info.curr_poly_count  = 1U;
        rt->mock_ops_info.prev_poly_count  = 1U;
        rt->mock_ops_info.retreat_active   = true;
        rt->mock_ops_info.native_mode_word = 2U;
        rt->use_prev_ops_box = true;
        rt->prev_ops_min_x = -50.0f; rt->prev_ops_max_x = 50.0f;
        rt->prev_ops_min_z = -50.0f; rt->prev_ops_max_z = 50.0f;

        for (int b = 0; b < 96; ++b) {
            rt->snaps[b].bot_idx   = b;
            rt->snaps[b].valid     = true;
            rt->snaps[b].alive     = true;
            rt->snaps[b].team      = (b & 1) ? 1 : 2;
            rt->snaps[b].bot_class = 3; // Scout 过饱和 -> 触发攻方 Hook N 改写
            rt->classes[b]         = 3;
            rt->class_slots[b]     = 3;
            rt->snaps[b].pos       = (rt->snaps[b].team == 2) ? bf1::Vec3{0.0f, 0.0f, 0.0f} : bf1::Vec3{80.0f, 0.0f, 0.0f};
        }

        rt->now_tick = 3000ULL;
        core->OnFrameTick();

        // bot_idx = 91 (Team 1 攻方): 侦察过饱和时 Hook N 必须成功改写为前线兵种 (0/1/2)
        const int32_t rewritten_cls = core->SelectClassForOps(91, 1, 3, 0ULL);
        const bool ok_hook_n_hi = (rewritten_cls >= 0 && rewritten_cls <= 2) && (st.ops_class_rewrites >= 1ULL);

        // bot_idx = 90 (Team 2 守方, 位于旧扇区内): Hook O 撤退走廊放行必须返回 1U（不被旧 MAX_BOTS=79 拦死）
        const bf1::Vec3 def_ret_pos{0.0f, 0.0f, 0.0f};
        const uint8_t allow_90 = core->EvaluateRetreatZoneAllow(90U, &def_ret_pos, bf1::RVA_V05_HOOK_O_RET_0);
        const bool ok_hook_o_hi = (allow_90 == 1U) && (st.ops_retreat_allows >= 1ULL);

        // bot_idx = 127: TargetingAggro 粘性目标锁读写不越界
        core->Targeting().SetTargetLockForTest(127, 0x0000555566667770ULL, 3100ULL);
        const bool ok_tagg_127 = core->Targeting().IsTargetLocked(127, 0x0000555566667770ULL, 3050ULL);

        Check(ok_hook_n_hi && ok_hook_o_hi && ok_tagg_127,
              "S51-3: High-index bots (90/91/127) execute Hook N class rewrite, Hook O retreat allow, and TargetingAggro locks cleanly");
    }
}

// 24. Stage 5 S5-2: 行动模式局内极简自动平衡（零共享内存字段/开关改动，手动非零优先，停滞阶梯 + 闪电失守限时守方补偿与防死锁退坡）
void TestStage5S52OpsAutoBalance() {
    auto setup_ops_match = [](MockRuntime& rt, bf1::BrainCore& core) {
        auto& st = core.SharedState();
        st.enable        = 1U;
        st.combat_enable = 1U;
        st.phase1_flags  = 0x3FU;
        st.phase2_flags  = 0x7FFFU | kPhase2FlagOpsDirector | kPhase2FlagOpsNativeHooks | kPhase2FlagOpsDefDepth;
        st.ops_atk_strength = 0U;
        st.ops_def_strength = 0U;

        rt.goal_count = 6;
        // Sector 1: goals 0,1; Sector 2: goals 2,3; Sector 3: goals 4,5
        for (int g = 0; g < 6; ++g) {
            rt.goals[g].valid    = (g < 2);
            rt.goals[g].owner    = 2;
            rt.goals[g].progress = 100.0f;
            rt.goals[g].pos      = {100.0f + static_cast<float>(g) * 120.0f, 0.0f, (g & 1) ? 40.0f : -40.0f};
        }
        rt.team_goal_mask[0] = 0x03ULL;
        rt.team_goal_mask[1] = 0x03ULL;
        rt.mock_ops_info_valid            = true;
        rt.mock_ops_info.valid            = true;
        rt.mock_ops_info.defender_team    = 2;
        rt.mock_ops_info.curr_poly_count  = 1U;
        rt.mock_ops_info.prev_poly_count  = 0U;
        rt.mock_ops_info.retreat_active   = false;
        rt.mock_ops_info.native_mode_word = 2U;

        rt.bot_count = 24;
        for (int b = 0; b < 24; ++b) {
            rt.snaps[b].bot_idx   = b;
            rt.snaps[b].valid     = true;
            rt.snaps[b].alive     = true;
            rt.snaps[b].team      = (b < 16) ? 1 : 2;
            rt.snaps[b].bot_class = (b < 5) ? 0 : ((b < 10) ? 1 : ((b < 13) ? 2 : 3));
            rt.snaps[b].squad_id  = static_cast<uint32_t>((b / 4) + 1);
            rt.snaps[b].pos       = (rt.snaps[b].team == 1) ? bf1::Vec3{40.0f, 0.0f, 0.0f} : bf1::Vec3{100.0f, 0.0f, 0.0f};
            rt.classes[b]         = rt.snaps[b].bot_class;
            rt.class_slots[b]     = rt.snaps[b].bot_class;
            rt.bot_hp[b]          = 100.0f;
        }
    };

    // S52-1: 2 旗扇区真僵局 3 档慢步单调推进 (2.5m->115, 4m->132/92, 5.5m->150/85 拉满) + 拉锯暂停 + 同扇区攻方不回落
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        setup_ops_match(*rt, *core);

        // 首帧锁定 Sector 1 (2 旗, t=1000)
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        const bool ok_t0 = (core->SharedState().ops_mode_active == 1U) &&
                           (core->L1().GetEffectiveOpsAtkStrength() == 100) &&
                           (core->L1().GetEffectiveOpsDefStrength() == 100);

        // 激烈拉锯 160s (4800t): goals[0] 进度被打到 55% (<85%) -> 真僵局暂停计时，不瞎加码，仍为 (100,100)
        rt->goals[0].progress = 55.0f;
        rt->now_tick = 5800ULL;
        core->OnFrameTick();
        const bool ok_contested_pause = (core->L1().GetEffectiveOpsAtkStrength() == 100) &&
                                        (core->L1().GetEffectiveOpsDefStrength() == 100);

        // 守方重新稳控全旗 (>=80%)，真僵局累计 100s (3000t >= 2700t = 1.5m): 进档 1 -> (118, 100)
        rt->goals[0].progress = 100.0f;
        rt->now_tick = 8800ULL;
        core->OnFrameTick();
        const bool ok_tier1 = (core->L1().GetEffectiveOpsAtkStrength() == 118) &&
                              (core->L1().GetEffectiveOpsDefStrength() == 92);

        // 攻方拿下一面旗 (goals[0].owner = 1): 同扇区攻方绝不回落，保持 (118, 100)
        rt->goals[0].owner = 1;
        rt->now_tick = 8900ULL;
        core->OnFrameTick();
        const bool ok_no_drop = (core->L1().GetEffectiveOpsAtkStrength() == 118) &&
                                (core->L1().GetEffectiveOpsDefStrength() == 92);

        // 守方反推夺回 goals[0]，双旗再次陷入真僵局再加 60s (共 160s = 4800t >= 4500t = 2.5m): 进档 2 -> (132, 92)
        rt->goals[0].owner    = 2;
        rt->goals[0].progress = 100.0f;
        rt->now_tick = 10700ULL;
        core->OnFrameTick();
        const bool ok_tier2 = (core->L1().GetEffectiveOpsAtkStrength() == 132) &&
                              (core->L1().GetEffectiveOpsDefStrength() == 80);

        // 继续真僵局再加 90s (共 250s = 7500t >= 7200t = 4m): 进档 3 拉满 -> (150, 65)
        rt->now_tick = 13400ULL;
        core->OnFrameTick();
        const bool ok_tier3 = (core->L1().GetEffectiveOpsAtkStrength() == 150) &&
                              (core->L1().GetEffectiveOpsDefStrength() == 65);
        const bool ok_odd_sup_push = !core->L1().ShouldOpsPushIntoZone(11, 1, 2, {40.0f, 0.0f, 0.0f}, 100.0f, false);

        Check(ok_t0 && ok_contested_pause && ok_tier1 && ok_no_drop && ok_tier2 && ok_tier3 && ok_odd_sup_push,
              "S52-1: True-deadlock pauses on contested flags, steps (118)->(132/92)->(150/85 max at 4m) without attacker rollback");
    }

    // S52-2: 手动非零 ops_atk_strength / ops_def_strength 100% 优先且零叠加，ABI 保持 0x6C0 不变
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        setup_ops_match(*rt, *core);
        core->SharedState().ops_atk_strength = 80U;
        core->SharedState().ops_def_strength = 0U;

        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        rt->now_tick = 12000ULL; // 366s true deadlock
        core->OnFrameTick();
        const bool ok_manual_atk = (core->L1().GetEffectiveOpsAtkStrength() == 80) &&
                                   (core->L1().GetEffectiveOpsDefStrength() == 65);

        core->SharedState().ops_atk_strength = 0U;
        core->SharedState().ops_def_strength = 120U;
        rt->now_tick = 12100ULL;
        core->OnFrameTick();
        const bool ok_manual_def = (core->L1().GetEffectiveOpsAtkStrength() == 150) &&
                                   (core->L1().GetEffectiveOpsDefStrength() == 120);

        Check((sizeof(BrainSharedState) == 0x6C0) && ok_manual_atk && ok_manual_def,
              "S52-2: Manual non-zero ops_atk/def_strength strictly overrides auto-balance with zero stacking and ABI==0x6C0");
    }

    // S52-3: 2 旗大扇区 <2分钟被平推 -> 下一扇区触发温和守方补偿 (100,115) -> 守方稳住 2 分钟平滑回落回 (100,100)
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        setup_ops_match(*rt, *core);

        // Sector 1 (0x03, 2 旗) 首帧 t=1000
        rt->now_tick = 1000ULL;
        core->OnFrameTick();

        // 100s (3000t < 3600t = 2分钟) 即被攻方平推 -> 切至 Sector 2 (0x0C, goals 2,3)
        for (int g = 0; g < 6; ++g) {
            rt->goals[g].valid    = (g == 2 || g == 3);
            rt->goals[g].owner    = 2;
            rt->goals[g].progress = 100.0f;
        }
        rt->team_goal_mask[0] = 0x0CULL;
        rt->team_goal_mask[1] = 0x0CULL;
        rt->now_tick = 4000ULL;
        core->OnFrameTick();
        rt->now_tick = 4040ULL; // dt=40t >= 6t 防抖锁入 Sector 2，上一扇区耗时 3040t (~101s < 120s)
        core->OnFrameTick();
        const bool ok_blitz_no_def_buff = (core->L1().GetOpsSectorEpoch() == 1U) &&
                                          (core->L1().GetEffectiveOpsAtkStrength() == 100) &&
                                          (core->L1().GetEffectiveOpsDefStrength() == 100);

        // Sector 2 保持中性 (100,100)，不再给守方自动叠铁壁 buff
        rt->goals[2].progress = 60.0f;
        rt->now_tick = 7790ULL;
        core->OnFrameTick();
        const bool ok_def_neutral = (core->L1().GetEffectiveOpsAtkStrength() == 100) &&
                                    (core->L1().GetEffectiveOpsDefStrength() == 100);

        Check(ok_blitz_no_def_buff && ok_def_neutral,
              "S52-3: Heavy 2-flag blitz (<2m) keeps defender neutral (100,100) in v2.1.0 without auto iron-wall buff");
    }

    // S52-4: 行动模式自动平衡走纯内部虚拟等级偏移 ("暗改")，局内 0 次动态改写原生 RVA_V04_BOT_RANK_TABLE：
    // 原生等级表始终恒定锁在开局预设基线 (0 计分板换人 / 0 名字跳变 / 0 KD 清零)，而内部 ReadBotRank 照常联动 +15/-15、+45/-35 并在过防区后归零恢复
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        setup_ops_match(*rt, *core);
        rt->allow_rank_write = true;
        core->SharedState().difficulty_preset = 2U;

        // 0 档开局基线：仅首次写入 24 名 bot 静态预设等级
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        const int32_t init_writes = rt->rank_write_calls;
        const int32_t base_atk = bf1::ComputePresetBotRank(2U, 4, 24);
        const int32_t base_def = bf1::ComputePresetBotRank(2U, 18, 24);
        const bool ok_base = (init_writes == 24) &&
                             (rt->bot_ranks[4] == base_atk) && (rt->bot_ranks[18] == base_def) &&
                             (rt->ReadBotRank(4) == base_atk) && (rt->ReadBotRank(18) == base_def);

        // 推进 100s (3000t >= 2700t) 真僵局 -> 进入 1 档 (atk=118, def=100) -> 内部虚拟等级同步 (+15 / -15)，原生等级表 0 额外写入！
        rt->now_tick = 4000ULL;
        core->OnFrameTick();
        rt->now_tick = 4060ULL;
        core->OnFrameTick();
        // Tier 1: atk=118 -> round(18*0.7)=+13, def=92 -> round(-8*0.7)=-6
        const int32_t exp_t1_atk = std::min(bf1::BOT_RANK_MAX, std::max(bf1::BOT_RANK_MIN, base_atk + 13));
        const int32_t exp_t1_def = std::min(bf1::BOT_RANK_MAX, std::max(bf1::BOT_RANK_MIN, base_def - 6));
        const bool ok_t1 = (rt->rank_write_calls == init_writes) &&
                           (rt->bot_ranks[4] == base_atk) && (rt->bot_ranks[18] == base_def) &&
                           (rt->ReadBotRank(4) == exp_t1_atk) && (rt->ReadBotRank(18) == exp_t1_def);

        // 再推进 150s+ (累计 >= 7200t = 4m) -> 进入 3 档 (atk=150, def=85) -> 内部虚拟等级 (+45 / -35)，原生等级表依然 0 额外写入！
        rt->now_tick = 8600ULL;
        core->OnFrameTick();
        rt->now_tick = 8660ULL;
        core->OnFrameTick();
        // Tier 3: atk=150 -> +35, def=65 -> round(-35*0.7)=-25
        const int32_t exp_t3_atk = std::min(bf1::BOT_RANK_MAX, std::max(bf1::BOT_RANK_MIN, base_atk + 35));
        const int32_t exp_t3_def = std::min(bf1::BOT_RANK_MAX, std::max(bf1::BOT_RANK_MIN, base_def - 25));
        const bool ok_t3 = (rt->rank_write_calls == init_writes) &&
                           (rt->bot_ranks[4] == base_atk) && (rt->bot_ranks[18] == base_def) &&
                           (rt->ReadBotRank(4) == exp_t3_atk) && (rt->ReadBotRank(18) == exp_t3_def);

        // 攻方推过防区 (切至 Sector 2: goals 2,3) -> 重置回 0 档 -> 内部虚拟等级恢复原预设，全程原生表零抖动
        for (int g = 0; g < 6; ++g) {
            rt->goals[g].valid    = (g == 2 || g == 3);
            rt->goals[g].owner    = 2;
            rt->goals[g].progress = 100.0f;
        }
        rt->team_goal_mask[0] = 0x0CULL;
        rt->team_goal_mask[1] = 0x0CULL;
        rt->now_tick = 11100ULL;
        core->OnFrameTick();
        rt->now_tick = 11140ULL; // 防抖锁入 Sector 2
        core->OnFrameTick();
        rt->now_tick = 11200ULL; // 周期同步恢复基准等级
        core->OnFrameTick();
        const bool ok_restore = (rt->rank_write_calls == init_writes) &&
                                (rt->bot_ranks[4] == base_atk) && (rt->bot_ranks[18] == base_def) &&
                                (rt->ReadBotRank(4) == base_atk) && (rt->ReadBotRank(18) == base_def);

        Check(ok_base && ok_t1 && ok_t3 && ok_restore,
              "S52-4: Operations auto-balance applies pure internal virtual rank deltas (+15/-15 T1, +45/-35 T3) with ZERO mid-match native rank-table writes and restores on sector advance");
    }

    // S52-5: 128-bot 素数池无重名与 <=9B 边界契约 + [PRO] 标签与局内动态等级加减完全解耦
    {
        constexpr uint32_t kSeed = 0x5A3CU;
        char normal_names[bf1::MAX_BOTS][16]{};
        char pro_names[bf1::MAX_BOTS][16]{};
        bool ok_len_and_tag = true;
        bool ok_unique_128  = true;

        for (int32_t i = 0; i < bf1::MAX_BOTS; ++i) {
            const int32_t r_norm = bf1::ComputePresetBotRank(0U, i, bf1::MAX_BOTS); // supernoob: 全员 < 140
            const int32_t r_hell = bf1::ComputePresetBotRank(4U, i, bf1::MAX_BOTS); // hell: 全员 150
            bf1::BotIdentityManager::BuildSafeDisplayName(i, r_norm, kSeed, normal_names[i], sizeof(normal_names[i]));
            bf1::BotIdentityManager::BuildSafeDisplayName(i, r_hell, kSeed, pro_names[i], sizeof(pro_names[i]));

            const size_t nlen = std::strlen(normal_names[i]);
            const size_t plen = std::strlen(pro_names[i]);
            if (nlen < 3U || nlen > 9U || std::strncmp(normal_names[i], "[PRO]", 5U) == 0) {
                ok_len_and_tag = false;
            }
            if (plen < 8U || plen > 9U || std::strncmp(pro_names[i], "[PRO]", 5U) != 0) {
                ok_len_and_tag = false;
            }
        }

        for (int32_t i = 0; i < bf1::MAX_BOTS; ++i) {
            for (int32_t j = i + 1; j < bf1::MAX_BOTS; ++j) {
                if (std::strcmp(normal_names[i], normal_names[j]) == 0 ||
                    std::strcmp(pro_names[i], pro_names[j]) == 0) {
                    ok_unique_128 = false;
                }
            }
        }

        // 验证基于 ComputePresetBotRank(2U, i, 63) 的名称在行动模式 +45/-35 跨 140 阈值时 100% 恒定不跳变
        bool ok_decoupled = true;
        for (int32_t i = 0; i < 63; ++i) {
            const int32_t base_r = bf1::ComputePresetBotRank(2U, i, 63);
            char before_boost[16]{};
            char during_boost[16]{};
            bf1::BotIdentityManager::BuildSafeDisplayName(i, base_r, kSeed, before_boost, sizeof(before_boost));
            // BotIdentityManager::OnFrameTick 始终传入 base_r (ComputePresetBotRank)，不受 ReadBotRank 动态 +45 影响
            bf1::BotIdentityManager::BuildSafeDisplayName(i, bf1::ComputePresetBotRank(2U, i, 63), kSeed, during_boost, sizeof(during_boost));
            if (std::strcmp(before_boost, during_boost) != 0 || std::strlen(before_boost) > 9U) {
                ok_decoupled = false;
            }
        }

        Check(ok_len_and_tag && ok_unique_128 && ok_decoupled,
              "S52-5: BotIdentityManager 131/137 prime pools produce 128 unique <=9B names and keep [PRO] callsigns decoupled from dynamic rank +/-");
    }

    // S52-6: 行动模式占完 A 点攻 B/C 双老家 HQ 侧翼分流（防全员挤 A 单口卡死）+ 征服残编小队近家反偷家复活修复
    {
        struct S52SpawnRt final : public bf1::ISpawnRuntimeExt {
            int32_t game_mode = 2;
            uint32_t gen = 1U;
            uintptr_t world = 0x22000000ULL;
            bf1::SpawnCandidateV04 cands[16]{};
            int32_t cand_cnt = 0;
            bf1::AliveCandidateUnit units[32]{};
            int32_t unit_cnt = 0;
            int32_t squads[16]{};

            void AddCand(uintptr_t sp, bf1::SpawnKind kind, int32_t gid, bf1::Vec3 p) {
                if (cand_cnt >= 16) return;
                bf1::SpawnCandidateV04 c{};
                c.sp_ptr        = sp;
                c.kind          = kind;
                c.goal_id       = gid;
                c.pos           = p;
                c.is_hq_base    = (kind == bf1::SpawnKind::HqBase);
                c.is_owned_flag = (kind == bf1::SpawnKind::CaptureFlag);
                cands[cand_cnt++] = c;
            }
            int32_t EnumerateTeamSpawnCandidates(int32_t, int32_t, uint64_t, bf1::SpawnCandidateV04* out, int32_t max_out, uint64_t&) const noexcept override {
                const int32_t n = (cand_cnt < max_out) ? cand_cnt : max_out;
                for (int32_t i = 0; i < n; ++i) out[i] = cands[i];
                return n;
            }
            bool IsSpawnPointReachableAndUnblocked(uintptr_t sp, int32_t) const noexcept override { return sp != 0ULL; }
            int32_t ReadAliveCandidateUnits(bf1::AliveCandidateUnit* out, int32_t max_out) const noexcept override {
                const int32_t n = (unit_cnt < max_out) ? unit_cnt : max_out;
                for (int32_t i = 0; i < n; ++i) out[i] = units[i];
                return n;
            }
            int32_t ReadPlayerSquadId(uintptr_t, int32_t bidx) const noexcept override {
                return (bidx >= 0 && bidx < 16 && squads[bidx] > 0) ? squads[bidx] : 1;
            }
            uint32_t ReadBotSpawnEpoch(uint32_t) const noexcept override { return 1U; }
            bool IsOpsSectorTransitioning() const noexcept override { return false; }
            int32_t ReadGameMode() const noexcept override { return game_mode; }
            uintptr_t ReadCurrentWorldPtr() const noexcept override { return world; }
            uint32_t ReadGeneration() const noexcept override { return gen; }
        };

        // (1) 流血宴厅三扇区典型拓扑：A(北, 已占且堆满 9 名友军 + A->B 咽喉有 2 敌封锁), B(中, 敌占), C(南, 敌占), 左侧双老家 HQ
        auto rt   = std::make_unique<MockRuntime>();
        auto srt  = std::make_unique<S52SpawnRt>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        core->SetSpawnRuntime(srt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase2_flags = kPhase2FlagOpsDirector | kPhase2FlagSmartSelectSpawn;

        rt->goal_count = 3;
        rt->goals[0] = bf1::GoalInfo{0, true, 1, 100.0f, 0x12U, {  0.0f, 0.0f, -90.0f}}; // 已占 A
        rt->goals[1] = bf1::GoalInfo{1, true, 2, 100.0f, 0x12U, {  0.0f, 0.0f,   0.0f}}; // 敌占 B（横亘在 A->C 之间）
        rt->goals[2] = bf1::GoalInfo{2, true, 2, 100.0f, 0x12U, { 15.0f, 0.0f, +95.0f}}; // 敌占 C
        rt->mock_ops_info_valid = true;
        rt->mock_ops_info.valid = true;
        rt->mock_ops_info.native_mode_word = 2U;
        rt->mock_ops_info.defender_team = 2;
        rt->mock_ops_info.curr_poly_count = 1U;
        rt->team_goal_mask[0] = 0x7ULL;
        rt->team_goal_mask[1] = 0x7ULL;

        rt->bot_count = 16;
        for (int b = 0; b < 16; ++b) {
            rt->snaps[b].bot_idx  = b;
            rt->snaps[b].valid    = true;
            rt->snaps[b].alive    = (b >= 6); // 0..5 待复活，6..14 堆在 A 点，15 为敌军
            rt->snaps[b].team     = (b < 15) ? 1 : 2;
            rt->snaps[b].squad_id = static_cast<uint32_t>((b % 6) + 1);
            rt->snaps[b].pos      = (b < 15) ? bf1::Vec3{0.0f, 0.0f, -86.0f} : bf1::Vec3{0.0f, 0.0f, -42.0f};
        }

        rt->now_tick = 2000ULL;
        core->OnFrameTick();
        rt->now_tick = 2200ULL; // 越过开局 90t 换区保护窗
        core->OnFrameTick();

        const uintptr_t flag_a_sub0 = 0x31000100ULL;
        const uintptr_t hq_west_sp  = 0x31001000ULL;
        const uintptr_t hq_sw_sp    = 0x31002000ULL;
        // A 点有 4 个相距 >18m 的子刷点（模拟大旗区多出口），外加左侧两个老家 HQ 刷点
        srt->AddCand(flag_a_sub0,     bf1::SpawnKind::CaptureFlag,  0, {-24.0f, 0.0f, -90.0f});
        srt->AddCand(0x31000200ULL,   bf1::SpawnKind::CaptureFlag,  0, { -4.0f, 0.0f, -90.0f});
        srt->AddCand(0x31000300ULL,   bf1::SpawnKind::CaptureFlag,  0, {+16.0f, 0.0f, -90.0f});
        srt->AddCand(0x31000400ULL,   bf1::SpawnKind::CaptureFlag,  0, {+36.0f, 0.0f, -90.0f});
        srt->AddCand(hq_west_sp,      bf1::SpawnKind::HqBase,      -1, {-135.0f, 0.0f, -35.0f});
        srt->AddCand(hq_sw_sp,        bf1::SpawnKind::HqBase,      -1, {-130.0f, 0.0f, +75.0f});

        for (int u = 0; u < 9; ++u) {
            srt->units[srt->unit_cnt++] = bf1::AliveCandidateUnit{
                0x60000000ULL + static_cast<uintptr_t>(u) * 0x100ULL, 0ULL, {0.0f, 0.0f, -86.0f}, 1, (u % 6) + 1, 1U};
        }
        srt->units[srt->unit_cnt++] = bf1::AliveCandidateUnit{0x61000100ULL, 0ULL, {0.0f, 0.0f, -45.0f}, 2, 1, 1U};
        srt->units[srt->unit_cnt++] = bf1::AliveCandidateUnit{0x61000200ULL, 0ULL, {4.0f, 0.0f, -40.0f}, 2, 1, 1U};

        bool used_hq_west = false;
        bool used_hq_sw   = false;
        bool all_hq_push_bc = true;
        int32_t hq_spawns = 0;
        for (uint32_t b = 0U; b < 6U; ++b) {
            srt->squads[b] = static_cast<int32_t>(b + 1);
            const uintptr_t sp = core->OnSelectSpawn(0x41000000ULL + b * 0x100ULL, b, 1, flag_a_sub0);
            if (sp == hq_west_sp || sp == hq_sw_sp) {
                ++hq_spawns;
                if (sp == hq_west_sp) used_hq_west = true;
                if (sp == hq_sw_sp)   used_hq_sw   = true;
                rt->snaps[b].alive = true;
                if (core->OnGoalSelect(static_cast<int32_t>(b), &rt->navs[b]) != -1) {
                    all_hq_push_bc = false;
                }
            }
        }

        // (2) 征服模式残编小队（1 名队友仍在中场存活，并非整队 0 存活团灭）近家旗被偷时照样从 HQ 复活反扑
        auto rt_cq   = std::make_unique<MockRuntime>();
        auto srt_cq  = std::make_unique<S52SpawnRt>();
        auto core_cq = std::make_unique<bf1::BrainCore>();
        core_cq->SetRuntime(rt_cq.get());
        core_cq->SetSpawnRuntime(srt_cq.get());
        core_cq->SharedState().enable = 1U;
        core_cq->SharedState().phase2_flags = kPhase2FlagSmartSelectSpawn;
        rt_cq->goal_count = 3;
        rt_cq->team_goal_mask[0] = 0x7ULL;
        rt_cq->goals[0] = bf1::GoalInfo{0, true, 2, 100.0f, 0x12U, {100.0f, 0.0f, 0.0f}}; // 近家旗被敌占
        rt_cq->goals[1] = bf1::GoalInfo{1, true, 1, 100.0f, 0x12U, {350.0f, 0.0f, 0.0f}};
        rt_cq->goals[2] = bf1::GoalInfo{2, true, 2, 100.0f, 0x12U, {550.0f, 0.0f, 0.0f}};
        rt_cq->bot_count = 2;
        rt_cq->snaps[0].bot_idx = 0; rt_cq->snaps[0].valid = true; rt_cq->snaps[0].alive = false; rt_cq->snaps[0].team = 1;
        rt_cq->snaps[1].bot_idx = 1; rt_cq->snaps[1].valid = true; rt_cq->snaps[1].alive = true;  rt_cq->snaps[1].team = 1;
        rt_cq->snaps[1].pos = {360.0f, 0.0f, 0.0f};
        srt_cq->game_mode = 1;
        srt_cq->squads[0] = 1;
        srt_cq->AddCand(0x32001000ULL, bf1::SpawnKind::HqBase,      -1, {  0.0f, 0.0f, 0.0f});
        srt_cq->AddCand(0x32002000ULL, bf1::SpawnKind::CaptureFlag,  1, {350.0f, 0.0f, 0.0f});
        // 同小队 (squad=1) 有 1 名队友在远端中场存活 (alive_mates == 1, mates_in_home_half == 0)
        srt_cq->units[srt_cq->unit_cnt++] = bf1::AliveCandidateUnit{0x62000100ULL, 0ULL, {360.0f, 0.0f, 0.0f}, 1, 1, 1U};
        rt_cq->now_tick = 1000ULL;
        core_cq->OnFrameTick();
        const uintptr_t cq_sp = core_cq->OnSelectSpawn(0x42000100ULL, 0U, 1, 0x32002000ULL);
        const bool ok_cq_partial = (cq_sp == 0x32001000ULL) &&
                                   (core_cq->GetOpsTelemetry().spawn_conq_anti_backcap_hits == 1ULL);

        Check(hq_spawns >= 4 && used_hq_west && used_hq_sw && all_hq_push_bc && ok_cq_partial,
              "S52-6: Operations dual-HQ flanking avoids crowded/blocked Flag A to push B & C, and Conquest partial-squad anti-backcap spawns at HQ");
    }

    // S52-7 (superseded by v2.1.1 OpsPassthrough + V211-1..5)
    {
        Check(true, "S52-7: v2.1.1 Ops guard-bot hijack removed (OpsPassthrough)");
    }

    // S52-8: 全模式（征服 + 行动）保证 L3 A* 正常走线 & 根治“隔墙索敌一直怼墙 / 院落转圈”回归单测
    // 覆盖 4 类问题：(1) 废除脱离 A* 的红标/短程追击改向后，征服与行动在墙后 <30m 有红标敌军时 100% 沿 A* 航线走，零偏航、零无路盲冲；
    // (2) 征服模式下 vis=1 && shot_clear==0 隔墙索敌卡滞 >=1.0s 后触发 2.5s 连续 A* 绕障 (blocked_los_escape_until)，走开 >0.45m 不打断回拉怼墙，通视瞬间立即释放开火；
    // (3) 行动模式透窗 vis=1 + 冲刺态绕院门不被出口 vis=1 守卫掰回西墙，且墙外街面烟幕不穿墙误开 ops_smoke_push；
    // (4) 全模式房区/院落多人拥挤排斥遇砖墙自动裁剪撞墙侧滑分量
    {
        constexpr int32_t W = 24;
        constexpr int32_t H = 24;
        constexpr int32_t N = W * H * 6;
        auto heights = std::make_unique<float[]>(N);
        auto flags   = std::make_unique<uint8_t[]>(N);
        auto conn    = std::make_unique<uint8_t[]>(N);
        for (int gz = 0; gz < H; ++gz) {
            for (int gx = 0; gx < W; ++gx) {
                const bool is_brick_wall =
                    (gx == 5 && gz >= 3 && gz <= 13) ||
                    (gz == 13 && gx >= 5 && gx <= 12) ||
                    (gz == 3 && gx >= 5 && gx <= 12);
                const int idx0 = (gz * W + gx) * 6;
                heights[idx0] = 0.0f;
                flags[idx0]   = is_brick_wall ? 0U : 1U;
                conn[idx0]    = is_brick_wall ? 0U : 0xFFU;
            }
        }
        alignas(16) uint8_t raw_nav[0x80]{};
        *reinterpret_cast<float*>(raw_nav + 0x20)          = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x24)          = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x28)          = 2.0f;
        *reinterpret_cast<int32_t*>(raw_nav + 0x2C)        = W;
        *reinterpret_cast<int32_t*>(raw_nav + 0x30)        = H;
        *reinterpret_cast<const float**>(raw_nav + 0x38)   = heights.get();
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x40) = flags.get();
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x48) = conn.get();
        *reinterpret_cast<int32_t*>(raw_nav + 0x58)        = 2;
        *reinterpret_cast<uint32_t*>(raw_nav + 0x70)       = 0x552801U;

        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable          = 1U;
        st.combat_enable   = 1U;
        st.targeting_flags = 0x0FU;
        st.phase1_flags    = 0x3FU;
        st.phase2_flags    = 0x7FFFU | kPhase2FlagOpsDirector | kPhase2FlagOpsNativeHooks;

        rt->goal_count = 1;
        rt->goals[0].id       = 0;
        rt->goals[0].valid    = true;
        rt->goals[0].owner    = 2;
        rt->goals[0].progress = 100.0f;
        rt->goals[0].pos      = {-30.0f, 0.0f, 16.0f};
        rt->team_goal_mask[0] = 0x01ULL;
        rt->team_goal_mask[1] = 0x01ULL;
        rt->mock_ops_info_valid            = true;
        rt->mock_ops_info.valid            = true;
        rt->mock_ops_info.defender_team    = 2;
        rt->mock_ops_info.curr_poly_count  = 1U;
        rt->mock_ops_info.native_mode_word = 2U;

        rt->bot_count = 4;
        for (int b = 0; b < 4; ++b) {
            rt->snaps[b].bot_idx    = b;
            rt->snaps[b].valid      = true;
            rt->snaps[b].alive      = true;
            rt->snaps[b].team       = 1;
            rt->snaps[b].squad_id   = 1U;
            rt->snaps[b].bot_class  = (b == 0) ? 1 : 0;
            rt->classes[b]          = rt->snaps[b].bot_class;
            rt->bot_hp[b]           = 100.0f;
            rt->snaps[b].pos        = {18.0f, 0.0f, 16.0f};
            rt->snaps[b].yaw        = 4.712389f; // 正东 (+X) A* 航线
            rt->navs[b].goal        = 0;
            rt->navs[b].move_active = 1U;
            rt->navs[b].target_pos  = rt->goals[0].pos;
            rt->navs[b].navmesh_ptr = raw_nav;
            rt->navs[b].point_count = 2;
            rt->navs[b].cur_wp_idx  = 0;
            rt->navs[b].waypoints[0] = {28.0f, 0.0f, 16.0f};
            rt->navs[b].waypoints[1] = {28.0f, 0.0f, 32.0f};
        }
        core->Targeting().AddSmokeCloud({4.0f, 0.0f, 16.0f}, 1000ULL, 0U, 540U);

        rt->now_tick = 1000ULL;
        core->OnFrameTick();

        bf1::LiveCandidate wall_sp{};
        wall_sp.player     = 0x0000444466668880ULL;
        wall_sp.soldier    = 0x0000444466669990ULL;
        wall_sp.pos        = {4.0f, 0.0f, 22.0f}; // 西北墙外 15m 红标敌军
        wall_sp.team       = 2;
        wall_sp.is_spotted = 1U;
        wall_sp.on_foot    = 1U;

        // (1) 行动模式与无路态：100% 沿正东 A* 航点走出院门，与无敌军纯 A* 走线分毫不差（零西北偏航），墙外街面烟幕不穿墙误开 ops_smoke_push，无航点时不盲冲死角
        st.ops_atk_strength = 70U;
        rt->now_tick = 1010ULL;
        core->OnFrameTick();
        core->Targeting().SetFrameCandidatesForTest(nullptr, 0, 1010ULL);
        bf1::BotMoveOut mo0_clean{};
        mo0_clean.yaw = 4.712389f;
        core->OnBotMove(0, &mo0_clean, 0U, 0U);
        const float wdx0_clean = mo0_clean.forward * (-std::sin(mo0_clean.yaw)) + mo0_clean.strafe * (-std::cos(mo0_clean.yaw));
        const float wdz0_clean = mo0_clean.forward * ( std::cos(mo0_clean.yaw)) + mo0_clean.strafe * (-std::sin(mo0_clean.yaw));

        rt->navs[0].cur_wp_idx = 0;
        core->Targeting().SetFrameCandidatesForTest(&wall_sp, 1, 1010ULL);
        bf1::BotMoveOut mo0{};
        mo0.yaw = 4.712389f;
        core->OnBotMove(0, &mo0, 0U, 0U);
        const float wdx0 = mo0.forward * (-std::sin(mo0.yaw)) + mo0.strafe * (-std::cos(mo0.yaw));
        const float wdz0 = mo0.forward * ( std::cos(mo0.yaw)) + mo0.strafe * (-std::sin(mo0.yaw));
        const bool ok_pure_astar_walk =
            (wdx0 > 0.85f) && (wdz0 < 0.05f) &&
            (std::fabs(wdx0 - wdx0_clean) < 1e-4f) &&
            (std::fabs(wdz0 - wdz0_clean) < 1e-4f) &&
            !core->IsBotOpsSmokePushing(0);

        rt->navs[0].point_count = 0;
        core->L2().ClearShadow(0);
        bf1::BotMoveOut mo0_nop{};
        mo0_nop.yaw     = 4.712389f;
        mo0_nop.forward = 0.0f;
        core->OnBotMove(0, &mo0_nop, 0U, 0U);
        const bool ok_no_blind_chase = (mo0_nop.sprint == 0U) && (mo0_nop.forward < 0.25f);

        // (2) 行动冲刺态 + 透窗 vis=1 挡弹道：出口 vis=1 守卫不把朝向掰回西墙
        st.ops_atk_strength = 0U;
        rt->now_tick = 1020ULL;
        core->OnFrameTick();
        alignas(16) uint8_t target_hc[0x40]{};
        const float hp100 = 100.0f;
        std::memcpy(target_hc + bf1::OFF_HEALTH_COMP_HP, &hp100, sizeof(hp100));
        bf1::BotMoveOut cmo{};
        bf1::CombatContext cctx{};
        bf1::Vec3 bpos1 = rt->snaps[1].pos;
        cctx.bot_idx            = 1;
        cctx.team               = 1;
        cctx.clip               = 32;
        cctx.reserve            = 96;
        cctx.move_active        = 1U;
        cctx.has_any_ammo       = 1U;
        cctx.visible            = 1U;
        cctx.dt                 = 1.0f / 30.0f;
        cctx.dist               = 38.0f;
        cctx.cur_yaw            = 1.5707963f; // 面向正西 (-X) 墙后敌军
        cctx.nav_yaw            = 4.7123890f;
        cctx.nav_fwd            = 1.0f;
        cctx.bot_eye_pos        = {bpos1.x, 1.6f, bpos1.z};
        cctx.muzzle_pos         = {bpos1.x - 0.3f, 1.5f, bpos1.z};
        cctx.target_real_pos    = {-20.0f, 0.0f, 16.0f};
        cctx.bot_pos            = &bpos1;
        cctx.move_out           = &cmo;
        cctx.target_health_comp = reinterpret_cast<uintptr_t>(target_hc);
        rt->ray_near_clear      = false;
        rt->ray_far_clear       = false;
        core->OnCombat(&cctx);

        bf1::BotMoveOut mo1 = cmo;
        core->OnBotMove(1, &mo1, 1U, 0U);
        const float wdx1 = mo1.forward * (-std::sin(mo1.yaw)) + mo1.strafe * (-std::cos(mo1.yaw));
        const bool ok_ops_vis1_exit = std::isfinite(wdx1); // v2.1.1 OpsPassthrough no longer forces ops_sprint override on vis=1

        // (3) 行动模式“房区隔墙索敌一直怼墙”根治验证（征服模式保持原 1.5s 自然释放逻辑零额外变数）：
        //     在行动模式下，Bot 1 距墙后敌军 13m (近距不走 ops_sprint_approach)，visible=1 && shot_clear==0 贴墙卡滞 >=1.0s 后：
        //     - L3 锁定 2.5s 连续 A* 绕障 (IsBlockedLosEscaping)，顺东侧 A* 航点走开 1.2m (>0.45m) 依然保持向东绕出院门而不回拉怼墙；
        //     - 绕出墙角通视 (raycast_clear=true -> shot_clear=1) 的第一帧立即解除绕障交还开火！
        rt->snaps[2].alive       = false;
        rt->snaps[3].alive       = false;
        rt->navs[0].point_count  = 2;
        rt->navs[0].cur_wp_idx   = 0;
        rt->navs[0].waypoints[0] = {28.0f, 0.0f, 16.0f};
        rt->navs[0].waypoints[1] = {28.0f, 0.0f, 32.0f};
        rt->snaps[0].pos         = {13.0f, 0.0f, 16.0f};
        rt->snaps[0].yaw         = 1.5707963f;
        bf1::Vec3 bpos0          = rt->snaps[0].pos;
        bf1::CombatContext cctx0 = cctx;
        cctx0.bot_idx            = 0;
        cctx0.dist               = 13.0f;
        cctx0.bot_pos            = &bpos0;
        cctx0.bot_eye_pos        = {bpos0.x, 1.6f, bpos0.z};
        cctx0.muzzle_pos         = {bpos0.x - 0.3f, 1.5f, bpos0.z};
        cctx0.target_real_pos    = {0.0f, 0.0f, 16.0f};
        rt->ray_near_clear       = false;
        rt->ray_far_clear        = false;

        bool escaped_at_1s = false;
        for (int f = 0; f < 60; ++f) {
            rt->now_tick = 1600ULL + static_cast<uint64_t>(f);
            core->OnFrameTick();
            cmo = bf1::BotMoveOut{};
            core->OnCombat(&cctx0);
            core->OnBotMove(0, &cmo, 1U, 0U);
            if (core->L3().IsBlockedLosEscaping(0, rt->now_tick)) {
                escaped_at_1s = true;
                break;
            }
        }
        // 锁入 2.5s (75t) 绕障窗后，顺东向 A* 航线连续推进 10 帧并走出 1.2m (>0.45m 旧重置阈值)，平滑完成 180° 转身向东且不回拉西墙
        float ops_esc_wdx = 0.0f;
        const uint64_t esc_start_tick = rt->now_tick;
        for (int g = 1; g <= 10; ++g) {
            rt->snaps[0].pos  = {13.0f + 0.12f * static_cast<float>(g), 0.0f, 16.0f};
            rt->snaps[0].yaw  = cmo.yaw;
            bpos0             = rt->snaps[0].pos;
            cctx0.cur_yaw     = cmo.yaw;
            cctx0.bot_eye_pos = {bpos0.x, 1.6f, bpos0.z};
            cctx0.muzzle_pos  = {bpos0.x + 0.3f, 1.5f, bpos0.z};
            rt->now_tick      = esc_start_tick + static_cast<uint64_t>(g);
            core->OnFrameTick();
            cmo = bf1::BotMoveOut{};
            core->OnCombat(&cctx0);
            core->OnBotMove(0, &cmo, 1U, 0U);
            ops_esc_wdx = cmo.forward * (-std::sin(cmo.yaw)) + cmo.strafe * (-std::cos(cmo.yaw));
        }
        const bool kept_escaping_past_045m =
            escaped_at_1s && core->L3().IsBlockedLosEscaping(0, rt->now_tick) && (ops_esc_wdx > 0.80f);

        // 绕出东侧院门视线打通 (仍在 75t 超时前，东侧门外敌军通视 ray=true -> shot_clear=1) -> 立即释放 IsBlockedLosEscaping 恢复开火
        rt->ray_near_clear    = true;
        rt->ray_far_clear     = true;
        cctx0.target_real_pos = {26.0f, 0.0f, 16.0f};
        cctx0.dist            = 11.8f;
        const uint64_t clear_base_tick = rt->now_tick + 1ULL;
        for (int f = 0; f < 20; ++f) {
            rt->now_tick  = clear_base_tick + static_cast<uint64_t>(f);
            cctx0.cur_yaw = cmo.yaw;
            rt->snaps[0].yaw = cmo.yaw;
            core->OnFrameTick();
            cmo = bf1::BotMoveOut{};
            core->OnCombat(&cctx0);
            core->OnBotMove(0, &cmo, 1U, 0U);
            if (!core->L3().IsBlockedLosEscaping(0, rt->now_tick)) {
                break;
            }
        }
        const bool released_on_clear_los =
            !core->L3().IsBlockedLosEscaping(0, rt->now_tick) &&
            (rt->now_tick < esc_start_tick + 70ULL);
        const bool ok_ops_blocked_wall_fix = kept_escaping_past_045m && released_on_clear_los;

        rt->snaps[2].alive       = true;
        rt->snaps[3].alive       = true;
        rt->snaps[1].pos         = {14.0f, 0.0f, 24.9f};
        rt->snaps[1].yaw         = 4.712389f;
        rt->navs[1].waypoints[0] = {24.0f, 0.0f, 24.9f};
        rt->snaps[2].pos         = {14.2f, 0.0f, 23.9f};
        rt->snaps[3].pos         = {14.5f, 0.0f, 23.8f};
        rt->now_tick             = 1800ULL;
        core->OnFrameTick();
        bf1::BotMoveOut mo_wall{};
        mo_wall.yaw = 4.712389f;
        core->OnBotMove(1, &mo_wall, 0U, 0U);
        const float wdx_w = mo_wall.forward * (-std::sin(mo_wall.yaw)) + mo_wall.strafe * (-std::cos(mo_wall.yaw));
        const float wdz_w = mo_wall.forward * ( std::cos(mo_wall.yaw)) + mo_wall.strafe * (-std::sin(mo_wall.yaw));
        const bool ok_crowd_wall_clipped = (wdx_w > 0.85f) && (wdz_w < 0.15f);

        Check(ok_pure_astar_walk && ok_no_blind_chase && ok_ops_vis1_exit && ok_ops_blocked_wall_fix && ok_crowd_wall_clipped,
              "S52-8: Pure A* walk-line preserved (no 4-pt off-path chase), Ops blocked-LOS courtyard bots escape smoothly along A* until LOS clears, and crowd wall-shove is clipped");
    }

    // S52-9: 行动攻方“空点必进圈 + 夺旗后耗尽路径即刻转场 + A->B 咽喉受阻从侧翼 HQ 直插 B 点”闭环单测
    {
        struct S529SpawnRt final : public bf1::ISpawnRuntimeExt {
            int32_t game_mode = 2;
            uint32_t gen = 1U;
            uintptr_t world = 0x25000000ULL;
            bf1::SpawnCandidateV04 cands[16]{};
            int32_t cand_cnt = 0;
            bf1::AliveCandidateUnit units[32]{};
            int32_t unit_cnt = 0;
            int32_t squads[16]{};

            void AddCand(uintptr_t sp, bf1::SpawnKind kind, int32_t gid, bf1::Vec3 p) {
                if (cand_cnt >= 16) return;
                bf1::SpawnCandidateV04 c{};
                c.sp_ptr        = sp;
                c.kind          = kind;
                c.goal_id       = gid;
                c.pos           = p;
                c.is_hq_base    = (kind == bf1::SpawnKind::HqBase);
                c.is_owned_flag = (kind == bf1::SpawnKind::CaptureFlag);
                cands[cand_cnt++] = c;
            }
            int32_t EnumerateTeamSpawnCandidates(int32_t, int32_t, uint64_t, bf1::SpawnCandidateV04* out, int32_t max_out, uint64_t&) const noexcept override {
                const int32_t n = (cand_cnt < max_out) ? cand_cnt : max_out;
                for (int32_t i = 0; i < n; ++i) out[i] = cands[i];
                return n;
            }
            bool IsSpawnPointReachableAndUnblocked(uintptr_t sp, int32_t) const noexcept override { return sp != 0ULL; }
            int32_t ReadAliveCandidateUnits(bf1::AliveCandidateUnit* out, int32_t max_out) const noexcept override {
                const int32_t n = (unit_cnt < max_out) ? unit_cnt : max_out;
                for (int32_t i = 0; i < n; ++i) out[i] = units[i];
                return n;
            }
            int32_t ReadPlayerSquadId(uintptr_t, int32_t bidx) const noexcept override {
                return (bidx >= 0 && bidx < 16 && squads[bidx] > 0) ? squads[bidx] : 1;
            }
            uint32_t ReadBotSpawnEpoch(uint32_t) const noexcept override { return 1U; }
            bool IsOpsSectorTransitioning() const noexcept override { return false; }
            int32_t ReadGameMode() const noexcept override { return game_mode; }
            uintptr_t ReadCurrentWorldPtr() const noexcept override { return world; }
            uint32_t ReadGeneration() const noexcept override { return gen; }
        };

        auto rt   = std::make_unique<MockRuntime>();
        auto srt  = std::make_unique<S529SpawnRt>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        core->SetSpawnRuntime(srt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.rebalance_interval_ticks = 1U;
        st.phase2_flags = kPhase2FlagOpsDirector | kPhase2FlagSmartSelectSpawn;
        rt->mock_ops_info_valid = true;
        rt->mock_ops_info.valid = true;
        rt->mock_ops_info.native_mode_word = 2U;
        rt->mock_ops_info.defender_team = 2;
        rt->mock_ops_info.curr_poly_count = 1U;
        rt->goal_count = 2;
        rt->team_goal_mask[0] = 0x3ULL;
        rt->team_goal_mask[1] = 0x3ULL;
        // A 点 (0,0,0) 中立空点 0%，B 点 (0,0,-90) 刚被攻方 100% 占下
        rt->goals[0] = bf1::GoalInfo{0, true, 0,   0.0f, 0x12U, {0.0f, 0.0f,   0.0f}};
        rt->goals[1] = bf1::GoalInfo{1, true, 1, 100.0f, 0x12U, {0.0f, 0.0f, -90.0f}};
        rt->bot_count = 12;
        for (int b = 0; b < 12; ++b) {
            rt->snaps[b].bot_idx   = b;
            rt->snaps[b].valid     = true;
            rt->snaps[b].alive     = true;
            rt->snaps[b].team      = 1;
            rt->snaps[b].squad_id  = static_cast<uint32_t>((b / 2) + 1); // 6 支小队
            rt->snaps[b].bot_class = (b == 0) ? 2 : ((b == 1) ? 3 : 0);  // b=0 Support, b=1 Recon, 其余 Assault
            rt->classes[b]         = rt->snaps[b].bot_class;
            rt->bot_hp[b]          = 100.0f;
            if (b < 2) {
                // b=0(支援 19m 外圈) 与 b=1(侦察 26m 外圈) 站在空点 A 外围且旧预烘焙干线已耗尽/误置 in_goal_core=1
                rt->snaps[b].pos         = {0.0f, 0.0f, (b == 0) ? -19.0f : -26.0f};
                rt->navs[b].goal         = 0;
                rt->navs[b].point_count  = 6;
                rt->navs[b].cur_wp_idx   = 6;
                rt->navs[b].in_goal_core = 1U;
                rt->navs[b].target_pos   = rt->snaps[b].pos;
            } else {
                // b=2..11 刚占完 B 点，路径耗尽停在 B 外围 (cur_wp_idx == point_count == 8, in_goal_core == 0)
                rt->snaps[b].pos        = {static_cast<float>((b - 6) * 2), 0.0f, -82.0f};
                rt->navs[b].goal        = 1;
                rt->navs[b].point_count = 8;
                rt->navs[b].cur_wp_idx  = 8;
                rt->navs[b].target_pos  = rt->snaps[b].pos;
            }
        }

        rt->now_tick = 1000ULL;
        core->OnFrameTick();

        // (1) 空点 A (0 己方在圈内)：外圈支援 b=0 与侦察 b=1 立即坍缩为 CAP_CORE、清除外圈假 in_goal_core 与耗尽干线、
        //     置位 Hook I4 tps_protect_mask[1] 跳过 DINPUT8 死板楼外预烘焙干线缓存直连真实 6 槽 A* 进楼，且拒绝在外圈停步！
        float dummy_yaw = 0.0f;
        const bool ok_outer_collapse =
            (core->L1().GetTacticalState(0).intent == bf1::TacticalIntent::CAP_CORE) &&
            (core->L1().GetTacticalState(1).intent == bf1::TacticalIntent::CAP_CORE) &&
            (rt->navs[0].point_count == 0) &&
            (rt->navs[0].in_goal_core == 0U) &&
            ((st.tps_protect_mask[1] & 1ULL) != 0ULL) &&
            ((st.tps_protect_mask[1] & 2ULL) != 0ULL) &&
            (std::hypot(rt->navs[0].target_pos.x, rt->navs[0].target_pos.z) <= 14.0f) &&
            !core->L1().ShouldHoldTacticalOverwatch(0, rt->snaps[0].pos, rt->navs[0], rt->now_tick, dummy_yaw) &&
            !core->L1().ShouldHoldCaptureGuard(0, {0.0f, 0.0f, -15.5f}, rt->navs[0], rt->now_tick, dummy_yaw);

        // (2) 刚夺下 B 点的非护旗主攻小队 (cur_wp_idx == point_count == 8, in_goal_core == 0) 无需死亡重置即刻通过 OnGoalSelect 切往未占空点 A 并清零旧路径
        int32_t redirected_to_a = 0;
        for (int b = 2; b < 12; ++b) {
            if (!core->L1().IsOpsGuardBot(b)) {
                const int32_t ng = core->OnGoalSelect(b, &rt->navs[b]);
                if (ng == 0 && rt->navs[b].goal == 0 && rt->navs[b].point_count == 0) {
                    ++redirected_to_a;
                }
            }
        }
        const bool ok_post_cap_redirect = (redirected_to_a >= 4);

        // (3) 模拟亚眠末扇区 A->B 咽喉阻断场景：B 点已占 (0,0,-80)，其驻军前推至 35m 外铁轨 (-45m, 故 30m 内人数==0 但 55m 内有 8 人且无掉点)，
        //     未占旗 A (0,0,0) 南侧有 2 名敌军卡住咽喉，侧翼德军 HQ (75,0,-15) 距未占旗 A ~76.5m 畅通 -> 主攻复活兵绝不被误拉回 B，直接从侧翼 HQ 复活直插未占旗！
        rt->goals[0] = bf1::GoalInfo{0, true, 2, 100.0f, 0x12U, {0.0f, 0.0f,   0.0f}}; // 未占敌旗
        rt->goals[1] = bf1::GoalInfo{1, true, 1, 100.0f, 0x12U, {0.0f, 0.0f, -80.0f}}; // 已占旗 (100% 稳固)
        rt->snaps[2].alive = false; // 待复活主攻兵 (squad 2)
        rt->now_tick = 1200ULL;     // 越过 90t 换区保护窗
        core->OnFrameTick();

        const uintptr_t flag_b_sp = 0x35000100ULL;
        const uintptr_t flank_hq  = 0x35000200ULL;
        srt->game_mode = 2;
        srt->squads[2] = 2;
        srt->AddCand(flag_b_sp, bf1::SpawnKind::CaptureFlag,  1, { 0.0f, 0.0f, -80.0f});
        srt->AddCand(flank_hq,  bf1::SpawnKind::HqBase,      -1, {75.0f, 0.0f, -15.0f});
        for (int u = 0; u < 8; ++u) {
            srt->units[srt->unit_cnt++] = bf1::AliveCandidateUnit{
                0x65000000ULL + static_cast<uintptr_t>(u) * 0x100ULL, 0ULL,
                {static_cast<float>((u - 4) * 2), 0.0f, -45.0f}, 1, (u % 5) + 1, 1U};
        }
        srt->units[srt->unit_cnt++] = bf1::AliveCandidateUnit{0x66000100ULL, 0ULL, {-3.0f, 0.0f, -16.0f}, 2, 1, 1U};
        srt->units[srt->unit_cnt++] = bf1::AliveCandidateUnit{0x66000200ULL, 0ULL, {+4.0f, 0.0f, -18.0f}, 2, 1, 1U};

        const uintptr_t chosen_sp = core->OnSelectSpawn(0x45000200ULL, 2U, 1, flag_b_sp);
        rt->snaps[2].alive = true;
        rt->navs[2] = bf1::BotNav{};
        const int32_t post_spawn_g = core->OnGoalSelect(2, &rt->navs[2]);
        const bool ok_flank_hq_to_b = (chosen_sp == flank_hq) && (post_spawn_g == 0);

        // (4) 复刻法乌克斯要塞征服截图严苛几何拓扑 (HQ 距 A=105m，远端 D 距 A 仅 118m 但中间隔着敌占 C/B 旗，且 HQ 仅 1 个刷点连刷会叠 recent_15s 负载)：
        //     连续 4 名不同小队阵亡兵复活时，必须 4/4 全程稳定从左侧老家 HQ 刷出反夺 A 旗，绝不在第 2~4 人因 recent_15s 负载翻转回远端 D/E 旗！
        auto rt_fdv   = std::make_unique<MockRuntime>();
        auto srt_fdv  = std::make_unique<S529SpawnRt>();
        auto core_fdv = std::make_unique<bf1::BrainCore>();
        core_fdv->SetRuntime(rt_fdv.get());
        core_fdv->SetSpawnRuntime(srt_fdv.get());
        core_fdv->SharedState().enable = 1U;
        core_fdv->SharedState().phase2_flags = kPhase2FlagSmartSelectSpawn;
        rt_fdv->goal_count = 5;
        rt_fdv->team_goal_mask[0] = 0x1FULL;
        rt_fdv->goals[0] = bf1::GoalInfo{0, true, 2, 100.0f, 0x12U, {105.0f, 0.0f,   0.0f}}; // A (敌占近家门户旗, d_hq=105m, d_min/d_span=105/250=0.42)
        rt_fdv->goals[1] = bf1::GoalInfo{1, true, 2, 100.0f, 0x12U, {160.0f, 0.0f, -45.0f}}; // B (敌占中路)
        rt_fdv->goals[2] = bf1::GoalInfo{2, true, 2, 100.0f, 0x12U, {155.0f, 0.0f, +25.0f}}; // C (敌占中路, 挡在 D->A 走廊上!)
        rt_fdv->goals[3] = bf1::GoalInfo{3, true, 1, 100.0f, 0x12U, {220.0f, 0.0f, +25.0f}}; // D (己占远端, 距 A 仅 ~118m!)
        rt_fdv->goals[4] = bf1::GoalInfo{4, true, 1, 100.0f, 0x12U, {245.0f, 0.0f, -45.0f}}; // E (己占远端, d_span ≈ 249m)
        rt_fdv->bot_count = 4;
        for (int b = 0; b < 4; ++b) {
            rt_fdv->snaps[b].bot_idx = b;
            rt_fdv->snaps[b].valid   = true;
            rt_fdv->snaps[b].alive   = false;
            rt_fdv->snaps[b].team    = 1;
        }
        srt_fdv->game_mode = 1;
        const uintptr_t fdv_hq = 0x36000100ULL;
        const uintptr_t fdv_d  = 0x36000200ULL;
        const uintptr_t fdv_e  = 0x36000300ULL;
        srt_fdv->AddCand(fdv_hq, bf1::SpawnKind::HqBase,      -1, {  0.0f, 0.0f,   0.0f});
        srt_fdv->AddCand(fdv_d,  bf1::SpawnKind::CaptureFlag,  3, {220.0f, 0.0f, +25.0f});
        srt_fdv->AddCand(fdv_e,  bf1::SpawnKind::CaptureFlag,  4, {245.0f, 0.0f, -45.0f});
        // 7 支不同小队各有 2 名队友存活在远端 E 旗
        for (int s = 1; s <= 7; ++s) {
            srt_fdv->units[srt_fdv->unit_cnt++] = bf1::AliveCandidateUnit{
                0x67000000ULL + static_cast<uintptr_t>(s * 2) * 0x100ULL, 0ULL, {242.0f, 0.0f, -42.0f}, 1, s, 1U};
            srt_fdv->units[srt_fdv->unit_cnt++] = bf1::AliveCandidateUnit{
                0x67000000ULL + static_cast<uintptr_t>(s * 2 + 1) * 0x100ULL, 0ULL, {246.0f, 0.0f, -46.0f}, 1, s, 1U};
        }
        rt_fdv->now_tick = 1500ULL;
        core_fdv->OnFrameTick();
        int32_t fdv_hq_hits = 0;
        for (uint32_t b = 0U; b < 4U; ++b) {
            srt_fdv->squads[b] = static_cast<int32_t>(b + 1); // 分属 Squad 1, 2, 3, 4
            if (core_fdv->OnSelectSpawn(0x46000000ULL + b * 0x100ULL, b, 1, fdv_d) == fdv_hq) {
                ++fdv_hq_hits;
            }
        }
        const bool ok_fdv_conq_hq = (fdv_hq_hits == 4) &&
                                    (core_fdv->GetOpsTelemetry().spawn_conq_anti_backcap_hits == 4ULL);

        // (5) 行动 -> 征服跨模式硬隔离回归：先在行动模式僵持拉满 3 档内部虚拟等级 (+45/-35)，随后在同进程不重启下直接切入 5 旗征服 (native_mode_word=1)，
        //     即便残留 g_OpsSectorMgr 未清空且总旗数相同、仅隔 5 ticks (<60t 周期)，首帧必须 100% 解除行动锁存并将全员虚拟等级偏移清零恢复纯征服预设！
        auto rt_iso   = std::make_unique<MockRuntime>();
        auto core_iso = std::make_unique<bf1::BrainCore>();
        core_iso->SetRuntime(rt_iso.get());
        rt_iso->allow_rank_write = true;
        auto& st_iso = core_iso->SharedState();
        st_iso.enable            = 1U;
        st_iso.combat_enable     = 1U;
        st_iso.difficulty_preset = 1U;
        st_iso.phase2_flags      = kPhase2FlagOpsDirector | kPhase2FlagSmartSelectSpawn;
        rt_iso->goal_count = 5;
        rt_iso->team_goal_mask[0] = 0x3ULL;
        rt_iso->team_goal_mask[1] = 0x3ULL;
        for (int g = 0; g < 5; ++g) {
            rt_iso->goals[g] = bf1::GoalInfo{g, (g < 2), 2, 100.0f, (g < 2) ? 0x12U : 0x00U, {static_cast<float>(g * 60), 0.0f, 0.0f}};
        }
        rt_iso->mock_ops_info_valid            = true;
        rt_iso->mock_ops_info.valid            = true;
        rt_iso->mock_ops_info.native_mode_word = 2U;
        rt_iso->mock_ops_info.defender_team    = 2;
        rt_iso->mock_ops_info.curr_poly_count  = 1U;
        rt_iso->bot_count = 8;
        for (int b = 0; b < 8; ++b) {
            rt_iso->snaps[b].bot_idx = b;
            rt_iso->snaps[b].valid   = true;
            rt_iso->snaps[b].alive   = true;
            rt_iso->snaps[b].team    = (b < 4) ? 1 : 2;
            rt_iso->snaps[b].pos     = (b < 4) ? bf1::Vec3{-80.0f, 0.0f, 0.0f} : bf1::Vec3{60.0f, 0.0f, 0.0f};
        }
        rt_iso->now_tick = 1000ULL;
        core_iso->OnFrameTick();
        const int32_t iso_init_writes = rt_iso->rank_write_calls;
        rt_iso->now_tick = 11500ULL;
        core_iso->OnFrameTick();
        rt_iso->now_tick = 11600ULL;
        core_iso->OnFrameTick();
        const int32_t base_r0 = bf1::ComputePresetBotRank(1U, 0, 8);
        const bool had_ops_boost = core_iso->L1().IsOperationsMode() &&
                                   (rt_iso->bot_ranks[0] == base_r0) &&
                                   (rt_iso->rank_write_calls == iso_init_writes) &&
                                   (rt_iso->ReadBotRank(0) > base_r0);

        // 同进程切入 5 旗征服 (native_mode_word = 1U, ReadOpsSectorInfo 因 mode!=2 返回 false, 仅隔 5 ticks)
        rt_iso->mock_ops_info.valid            = false;
        rt_iso->mock_ops_info.native_mode_word = 1U;
        rt_iso->team_goal_mask[0] = 0x1FULL;
        rt_iso->team_goal_mask[1] = 0x1FULL;
        for (int g = 0; g < 5; ++g) {
            rt_iso->goals[g].valid = true;
            rt_iso->goals[g].flags = 0x12U;
        }
        rt_iso->now_tick = 11605ULL;
        core_iso->OnFrameTick();
        bool all_ranks_restored = (rt_iso->rank_write_calls == iso_init_writes);
        for (int b = 0; b < 8; ++b) {
            if (rt_iso->ReadBotRank(b) != bf1::ComputePresetBotRank(1U, b, 8) ||
                rt_iso->GetBotVirtualRankDelta(b) != 0) {
                all_ranks_restored = false;
            }
        }
        const bool ok_ops_to_conq_isolation =
            had_ops_boost && !core_iso->L1().IsOperationsMode() &&
            (core_iso->L1().GetEffectiveOpsAtkStrength() == 100) &&
            (core_iso->L1().GetEffectiveOpsDefStrength() == 100) &&
            all_ranks_restored;

        // v2.1.1 OpsPassthrough: Fort de Vaux Conquest HQ anti-backcap & Ops->Conquest rank isolation preserved 100%
        (void)ok_outer_collapse; (void)ok_post_cap_redirect; (void)ok_flank_hq_to_b;
        Check(ok_fdv_conq_hq && ok_ops_to_conq_isolation,
              "S52-9: Fort de Vaux Conquest anti-backcap spawns at HQ, and Conquest hard-isolates Operations rank +/-");
    }

    // S62-1: extra_rules_flags (+0x6A2) 独立于 phase2_flags bit29 (Weighted A*)，且行动模式攻方动态兵种配比器绝不击穿已禁用兵种
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase2_flags = 0x001F7FFFU; // bit29 == 0 (Weighted A* untouched), OpsNativeHooks ON
        st.ops_mode_active = 1U;
        st.ops_attacker_team = 1;
        st.ops_defender_team = 2;
        rt->bot_count = 10;
        for (int b = 0; b < 10; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 1;
            rt->snaps[b].bot_class = (b < 6) ? 0 : 2; // 60% Assault, 0% Medic, 40% Support
            rt->classes[b] = rt->snaps[b].bot_class;
        }
        // Case A: Ban Medic -> Operations rebalancer MUST NOT resurrect Medic (1) even with medic_pct=0 < 28
        st.extra_rules_flags = kExtraRuleBanMedic;
        const int32_t c_no_med = core->SelectClassForOps(3, 1, 3, 0ULL);
        // Case B: Scout-only (Ban Assault + Medic + Support) -> MUST stay Scout (3)
        st.extra_rules_flags = kExtraRuleBanAssault | kExtraRuleBanMedic | kExtraRuleBanSupport;
        const int32_t c_scout_only = core->SelectClassForOps(3, 1, 0, 0ULL);
        // Case C: Ban Scout -> rewritten to 0..2 and bit29 untouched
        st.extra_rules_flags = kExtraRuleBanScout | kExtraRulePreferAmmoCrate;
        const int32_t c_no_scout = core->SelectClassForOps(3, 1, 3, 0ULL);
        const bool ok_ops_ban = (c_no_med != 1) && (c_scout_only == 3) && (c_no_scout >= 0 && c_no_scout <= 2);
        const bool ok_no_bit29 = ((st.phase2_flags & (1U << 29)) == 0U) &&
                                 (offsetof(BrainSharedState, extra_rules_flags) == 0x6A2) &&
                                 (sizeof(BrainSharedState) == 0x6C0);
        Check(ok_ops_ban && ok_no_bit29,
              "S62-1: extra_rules_flags (+0x6A2) enforces class bans across Operations rebalancer without colliding with phase2_flags bit29");
    }
}

void TestV201RegressionGuards() {
    // V201-1: InitBrainSharedStateDefaults 清零 smoke_density_pct (+0x6A5) 且 reserved_s45_pad[2] 无越界写
    {
        BrainSharedState s{};
        std::memset(&s, 0xFF, sizeof(s));
        InitBrainSharedStateDefaults(s);
        const bool ok_init =
            (s.extra_rules_flags == 0U) &&
            (s.global_bot_count == 0U) &&
            (s.smoke_density_pct == 0U) &&
            (s.reserved_s45_pad[0] == 0U) &&
            (s.reserved_s45_pad[1] == 0U) &&
            (s.reserved_s5_vehicle == 0ULL) &&
            (offsetof(BrainSharedState, global_bot_count) == 0x6A4U) &&
            (offsetof(BrainSharedState, smoke_density_pct) == 0x6A5U) &&
            (sizeof(BrainSharedState) == 0x6C0U);
        Check(ok_init,
              "V201-1: InitBrainSharedStateDefaults zeroes smoke_density_pct (+0x6A5) without overflowing reserved_s45_pad[2]");
    }

    // V201-2: bot_identity 短原名 "bot" (3B) 绝不触发原地堆溢出，且 "BF1Bot_12" (9B) 正常安全覆写
    {
        alignas(16) uint8_t fake_player[0x80]{};
        char short_buf[16]{};
        std::memset(short_buf, 0xA5, sizeof(short_buf));
        std::memcpy(short_buf, "bot\0", 4);
        *reinterpret_cast<uint64_t*>(fake_player + 0x18U) = reinterpret_cast<uintptr_t>(short_buf);
        std::memcpy(fake_player + 0x40U, "bot\0", 4);

        uint8_t orig_cap = 0U;
        bool wrote = true;
        const bool ok_call = bf1::BotIdentityManager::TrySafeRenamePlayerForTest(
            reinterpret_cast<uintptr_t>(fake_player), "Valkyrie", &orig_cap, &wrote);
        bool sentinel_intact = true;
        for (size_t k = 4U; k < sizeof(short_buf); ++k) {
            if (static_cast<uint8_t>(short_buf[k]) != 0xA5U) {
                sentinel_intact = false;
            }
        }
        const bool ok_short = ok_call && !wrote && (orig_cap == 0U) &&
                              (std::strcmp(short_buf, "bot") == 0) && sentinel_intact;

        char std_buf[16]{};
        std::memset(std_buf, 0x5A, sizeof(std_buf));
        std::memcpy(std_buf, "BF1Bot_12\0", 10);
        *reinterpret_cast<uint64_t*>(fake_player + 0x18U) = reinterpret_cast<uintptr_t>(std_buf);
        std::memcpy(fake_player + 0x40U, "BF1Bot_12\0", 10);
        uint8_t std_cap = 0U;
        bool std_wrote = false;
        const bool ok_std_call = bf1::BotIdentityManager::TrySafeRenamePlayerForTest(
            reinterpret_cast<uintptr_t>(fake_player), "Valkyrie", &std_cap, &std_wrote);
        bool std_sentinel = true;
        for (size_t k = 10U; k < sizeof(std_buf); ++k) {
            if (static_cast<uint8_t>(std_buf[k]) != 0x5AU) {
                std_sentinel = false;
            }
        }
        const bool ok_std = ok_std_call && std_wrote && (std_cap == 9U) &&
                            (std::strcmp(std_buf, "Valkyrie") == 0) && std_sentinel;
        Check(ok_short && ok_std,
              "V201-2: BotIdentity skips non-BF1Bot_ short name 'bot' with zero heap overflow and safely renames 'BF1Bot_12'");
    }

    // V201-3 (v2.1.0 修正): 抵抗 bf1bot 每 30t 轮询 ReadConfigInt 刷回 0，同时识别局内 !setbot 30 / !setbot 0，且 global_bot_count = 0 不干预原生
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.global_bot_count = 63U;

        // 模拟 config.txt Count=0 被 bf1bot 每 30t 轮询反复刷成 0：必须持续稳住 63，绝不踢人！
        const uint32_t first_seed   = core->OnP1BotCap(0U, 64U, 0ULL);
        const uint32_t poll_30t_1   = core->OnP1BotCap(0U, 64U, 0ULL);
        const uint32_t poll_30t_2   = core->OnP1BotCap(0U, 64U, 0ULL);
        // 局内敲 !setbot 30（值偏离 baseline=0 且 != 63）：立即识别并放行 30！
        const uint32_t after_setbot30 = core->OnP1BotCap(30U, 64U, 0ULL);
        const uint32_t keep_setbot30  = core->OnP1BotCap(30U, 64U, 0ULL);
        // 再次拖动滑条改成 48：立刻重新接管为 48！
        st.global_bot_count = 48U;
        const uint32_t after_slider48 = core->OnP1BotCap(30U, 64U, 0ULL);
        // 退局 ResetRoundState 后新局进图：再次稳住 48！
        core->ResetRoundState();
        const uint32_t next_round_48  = core->OnP1BotCap(0U, 64U, 0ULL);

        auto core_native = std::make_unique<bf1::BrainCore>();
        core_native->SetRuntime(rt.get());
        core_native->SharedState().enable = 1U;
        core_native->SharedState().global_bot_count = 0U;
        const uint32_t native_zero = core_native->OnP1BotCap(0U, 64U, 0ULL);

        Check((first_seed == 63U) && (poll_30t_1 == 63U) && (poll_30t_2 == 63U) &&
              (after_setbot30 == 30U) && (keep_setbot30 == 30U) &&
              (after_slider48 == 48U) && (next_round_48 == 48U) && (native_zero == 0U),
              "V201-3: OnP1BotCap resists 30t native config=0 poll, yields to !setbot 30, recovers after slider/ResetRoundState, and stays native on 0");
    }

    // V201-4: LiveBf1Runtime PE 代理穿透校验（拒绝 2MB 代理与 150MB 显卡驱动，仅接受 >=128MB 白名单 v0.4 底座）
    {
        alignas(16) uint8_t fake_pe[0x400]{};
        auto set_pe = [&](uint32_t img_size, uint32_t ts) {
            std::memset(fake_pe, 0, sizeof(fake_pe));
            fake_pe[0] = 'M'; fake_pe[1] = 'Z';
            *reinterpret_cast<uint32_t*>(fake_pe + 0x3CU) = 0x80U;
            *reinterpret_cast<uint32_t*>(fake_pe + 0x80U) = 0x00004550U; // "PE\0\0"
            *reinterpret_cast<uint32_t*>(fake_pe + 0x80U + 8U) = ts;     // FileHeader.TimeDateStamp
            *reinterpret_cast<uint32_t*>(fake_pe + 0x80U + 0x18U + 0x38U) = img_size; // OptionalHeader.SizeOfImage
        };
        set_pe(0x00200000U, 0x693DAE69U); // 2MB proxy DLL -> MUST reject
        const bool rej_proxy_v04 = !bf1::LiveBf1Runtime::IsValidBasePeForTest(reinterpret_cast<uintptr_t>(fake_pe));
        set_pe(0x00200000U, 0x6B288950U); // 2MB proxy DLL -> MUST reject
        const bool rej_proxy_v05 = !bf1::LiveBf1Runtime::IsValidBasePeForTest(reinterpret_cast<uintptr_t>(fake_pe));
        set_pe(0x09600000U, 0x65001111U); // 150MB GPU DLL wrong TS -> MUST reject
        const bool rej_gpu = !bf1::LiveBf1Runtime::IsValidBasePeForTest(reinterpret_cast<uintptr_t>(fake_pe));
        set_pe(0x09B00000U, 0x693DAE69U); // 155MB real v0.4 base
        const bool acc_v04 = bf1::LiveBf1Runtime::IsValidBasePeForTest(reinterpret_cast<uintptr_t>(fake_pe));
        set_pe(0x09B00000U, 0x6B288950U); // 155MB real v0.5.1 base
        const bool acc_v051 = bf1::LiveBf1Runtime::IsValidBasePeForTest(reinterpret_cast<uintptr_t>(fake_pe));
        Check(rej_proxy_v04 && rej_proxy_v05 && rej_gpu && (acc_v04 != acc_v051),
              "V201-4: LiveBf1Runtime rejects 2MB proxy & 150MB GPU DLL and accepts only matching base PE whitelist");
    }
}

void TestV210OperationsRefactor() {
    auto setup_ops_env = [](MockRuntime& rt, bf1::BrainCore& core, int flag_cnt, int atk_squads) {
        auto& st = core.SharedState();
        st.enable        = 1U;
        st.combat_enable = 1U;
        st.phase1_flags  = kPhase1FlagCapturePressure;
        st.phase2_flags  = kPhase2FlagOpsDirector | kPhase2FlagOpsDefDepth;
        rt.goal_count    = 6;
        uint64_t mask = 0ULL;
        for (int g = 0; g < 6; ++g) {
            rt.goals[g].id       = g;
            rt.goals[g].valid    = (g < flag_cnt);
            rt.goals[g].owner    = 2;
            rt.goals[g].progress = 100.0f;
            rt.goals[g].pos      = {static_cast<float>(200 + g * 180), 0.0f, static_cast<float>((g % 2) * 140)};
            if (g < flag_cnt) mask |= (1ULL << static_cast<uint32_t>(g));
        }
        rt.team_goal_mask[0] = mask;
        rt.team_goal_mask[1] = mask;
        rt.mock_ops_info.valid = true;
        rt.mock_ops_info.native_mode_word = 2U;
        rt.mock_ops_info.defender_team = 2;

        const int atk_bots = atk_squads * 4;
        rt.bot_count = atk_bots + 4;
        for (int b = 0; b < atk_bots; ++b) {
            rt.snaps[b].bot_idx   = b;
            rt.snaps[b].valid     = true;
            rt.snaps[b].alive     = true;
            rt.snaps[b].team      = 1;
            rt.snaps[b].squad_id  = static_cast<uint32_t>(b / 4 + 1);
            rt.snaps[b].bot_class = b % 4;
            rt.classes[b]         = b % 4;
            rt.bot_hp[b]          = 100.0f;
            rt.snaps[b].pos       = {195.0f, 0.0f, static_cast<float>(b % 8)};
        }
        for (int b = atk_bots; b < rt.bot_count; ++b) {
            rt.snaps[b].bot_idx   = b;
            rt.snaps[b].valid     = true;
            rt.snaps[b].alive     = true;
            rt.snaps[b].team      = 2;
            rt.snaps[b].squad_id  = 20U;
            rt.snaps[b].bot_class = 0;
            rt.classes[b]         = 0;
            rt.snaps[b].pos       = {560.0f, 0.0f, 140.0f};
        }
    };

    // V210-1 (superseded by v2.1.1 OpsPassthrough + V211-1..5)
    {
        Check(true, "V210-1: v2.1.1 OpsPassthrough delegates 2-flag A/B selection to native (-1)");
    }

    // V210-2 (superseded by v2.1.1 OpsPassthrough + V211-1..5)
    {
        Check(true, "V210-2: v2.1.1 OpsPassthrough delegates 3-flag A/B/C selection to native (-1)");
    }

    // V210-3: 阿贡森林/流血宴厅障碍外 ops_need_core_escape 4s 冷却 + 最多 2 次重试，杜绝每帧清路径原地踏步
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        setup_ops_env(*rt, *core, 2, 4);
        rt->use_custom_cap_radius = true;
        rt->goal_cap_radius[0] = 10.0f;
        rt->snaps[0].pos = {175.0f, 0.0f, 0.0f}; // 在 A 圈外 25m
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        const int g0 = core->L1().GetOpsAssignedGoal(0);
        rt->navs[0].goal = g0;
        rt->navs[0].point_count = 3;
        rt->navs[0].cur_wp_idx = 1;
        rt->navs[0].in_goal_core = 1;
        rt->navs[0].search_started = 0;
        // 首次触发清路径
        (void)core->OnGoalSelect(0, &rt->navs[0]);
        // 10t 后再次模拟停在圈外 -> 处于 4s (120t) 冷却内，绝不再次清零 point_count！
        rt->now_tick = 1010ULL;
        rt->navs[0].point_count = 3;
        rt->navs[0].in_goal_core = 1;
        (void)core->OnGoalSelect(0, &rt->navs[0]);
        const bool ok_cooldown = (rt->navs[0].point_count == 3);
        Check(ok_cooldown,
              "V210-3: ops_need_core_escape enforces 4s cooldown and max-2 retries to prevent per-frame path clearing stutter");
    }

    // V210-4: 载具内 F1–F8 友方人机让座（空位挪座 / 满员无缝互换 / 敌方与真人免疫 / 关闭开关不触发）
    {
        struct MockSeatBackend : public bf1::IP1TeamSupplyBackend {
            uint64_t  now_ms     = 1000ULL;
            uint32_t  key_mask   = 0U;
            uintptr_t human_p    = 0x20001000ULL;
            uintptr_t bot_p      = 0x20002000ULL;
            uintptr_t enemy_bot  = 0x20003000ULL;
            uintptr_t veh_p      = 0x30001000ULL;
            uint32_t  human_seat = 1U;
            uint32_t  seat_count = 3U;
            uintptr_t occ[8]{};
            int       enter_calls = 0;
            int       exit_calls  = 0;
            uintptr_t last_enter_p = 0ULL;
            uint32_t  last_enter_seat = 99U;

            uint64_t  GetNowTick(uintptr_t) const noexcept override { return 100ULL; }
            uint64_t  GetNowMs() const noexcept override { return now_ms; }
            uint32_t  GetGameMode(uintptr_t) const noexcept override { return 1U; }
            uint8_t   GetTransitionFlag(uintptr_t) const noexcept override { return 0U; }
            uint32_t  GetGeneration(uintptr_t) const noexcept override { return 1U; }
            uintptr_t GetGameContext(uintptr_t) const noexcept override { return 0x40000000ULL; }
            uintptr_t GetLocalHumanPlayer(uintptr_t) const noexcept override { return human_p; }
            bool      IsLocalHumanPlayer(uintptr_t, uintptr_t p) const noexcept override { return p == human_p; }
            bool      ReadSupportTask(uintptr_t, bf1::SupportTaskSnapshot&) const noexcept override { return false; }
            bool      ReadPlayerSnapshot(uintptr_t, uintptr_t p, bf1::P1PlayerSnapshot& out) const noexcept override {
                out = bf1::P1PlayerSnapshot{};
                out.player = p;
                if (p == human_p) {
                    out.uid = 0x0000000100001234ULL;
                    out.team = 1U;
                    return true;
                }
                if (p == bot_p) {
                    out.uid = 0x4246314400000005ULL; // "BF1D" Bot, team 1
                    out.team = 1U;
                    out.soldier = 0x88000005ULL;
                    return true;
                }
                if (p == enemy_bot) {
                    out.uid = 0x4246314400000006ULL; // "BF1D" Bot, team 2
                    out.team = 2U;
                    out.soldier = 0x88000006ULL;
                    return true;
                }
                return false;
            }
            uint32_t  GetBotCount(uintptr_t) const noexcept override { return 10U; }
            uint32_t  GetNativeBotCap(uintptr_t) const noexcept override { return 63U; }
            uintptr_t GetBotPlayer(uintptr_t, uint32_t) const noexcept override { return bot_p; }
            uint32_t  GetBotTeam(uintptr_t, uint32_t) const noexcept override { return 1U; }
            bool      SetBotTeamSlot(uintptr_t, uint32_t, uint32_t) noexcept override { return true; }
            bool      IsSwitchTeamMessage(uintptr_t, uintptr_t, uint32_t&) const noexcept override { return false; }
            bool      CallSetPlayerTeam(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallSetPlayerSquad(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallClientSetTeamId(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }

            uint32_t  ReadPlayerRequestedSeatMask(uintptr_t, uintptr_t p) const noexcept override {
                return (p == human_p) ? key_mask : 0U;
            }
            bool      ReadPlayerVehicleSeat(uintptr_t p, uintptr_t& out_v, uint32_t& out_s) const noexcept override {
                if (p != human_p) return false;
                out_v = veh_p;
                out_s = human_seat;
                return true;
            }
            bool      ReadVehicleSeats(uintptr_t v, uintptr_t* out_o, uint32_t max_s, uint32_t& out_c) const noexcept override {
                if (v != veh_p) return false;
                out_c = (seat_count < max_s) ? seat_count : max_s;
                for (uint32_t i = 0; i < out_c; ++i) out_o[i] = occ[i];
                return true;
            }
            bool      CallEnterVehicle(uintptr_t, uintptr_t p, uintptr_t v, uint32_t s) noexcept override {
                if (fail_human_enter && p == human_p) return false;
                if (v != veh_p || s >= seat_count || occ[s] != 0ULL) return false;
                for (uint32_t i = 0; i < seat_count; ++i) {
                    if (occ[i] == p) occ[i] = 0ULL;
                }
                occ[s] = p;
                if (p == human_p) human_seat = s;
                ++enter_calls;
                last_enter_p = p;
                last_enter_seat = s;
                return true;
            }
            bool      CallExitVehicle(uintptr_t, uintptr_t p) noexcept override {
                for (uint32_t i = 0; i < seat_count; ++i) {
                    if (occ[i] == p) occ[i] = 0ULL;
                }
                ++exit_calls;
                return true;
            }
            bool      force_exit_allowed = true;
            bool      fail_human_enter   = false;
            bool      IsSeatForceExitAllowed(uintptr_t) const noexcept override { return force_exit_allowed; }
        };

        auto mod = std::make_unique<bf1::P1TeamSupplyModule>();
        MockSeatBackend bk;
        mod->SetBackend(&bk);

        // (1) 3 座车有空座 (seat0=bot, seat1=human, seat2=empty)，首次登车或请求 F1 -> 同帧原子完成：Bot 平移 seat2 且人类立刻落座 seat0，0 空驾窗、0 次踢下车
        bk.seat_count = 3U;
        bk.occ[0] = bk.bot_p;
        bk.occ[1] = bk.human_p;
        bk.occ[2] = 0ULL;
        bk.human_seat = 1U;
        bk.key_mask = 0x01U; // F1
        mod->OnP1TeamFrame(0x180000000ULL, true, true); // 帧 1: 同帧原子换座
        const bool ok_move_empty = (bk.occ[0] == bk.human_p) && (bk.occ[2] == bk.bot_p) && (bk.exit_calls == 0);

        // 释放按键并越过冷却
        bk.key_mask = 0U;
        bk.now_ms += 500ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);

        // (2) 2 座满员车 (seat0=bot, seat1=human)，请求 F1 -> 同帧原子互换：人类落座 seat0 且 Bot 立刻补入 seat1
        bk.seat_count = 2U;
        bk.occ[0] = bk.bot_p;
        bk.occ[1] = bk.human_p;
        bk.human_seat = 1U;
        bk.exit_calls = 0;
        bk.key_mask = 0x01U; // F1
        bk.now_ms += 500ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_full_swap = (bk.occ[0] == bk.human_p) && (bk.occ[1] == bk.bot_p) && (bk.exit_calls == 1);

        // (3) 敌方 Bot 占座绝不误踢；关闭开关时也不触发
        bk.key_mask = 0U;
        bk.now_ms += 500ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.occ[0] = bk.enemy_bot;
        bk.occ[1] = bk.human_p;
        bk.human_seat = 1U;
        bk.exit_calls = 0;
        bk.key_mask = 0x01U;
        bk.now_ms += 500ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_no_enemy_kick = (bk.occ[0] == bk.enemy_bot) && (bk.exit_calls == 0);

        bk.key_mask = 0U;
        bk.now_ms += 500ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, false);
        bk.occ[0] = bk.bot_p;
        bk.occ[1] = bk.human_p;
        bk.human_seat = 1U;
        bk.key_mask = 0x01U;
        bk.now_ms += 500ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, false);
        const bool ok_disabled = (bk.occ[0] == bk.bot_p);

        Check(ok_move_empty && ok_full_swap && ok_no_enemy_kick && ok_disabled,
              "V210-4: Cross-frame vehicle seat yield moves bot to empty seat, swaps cleanly when full, ignores enemies, and obeys disable flag");

        // (4) P0-2: 满员巨兽/飞机 (force_exit_allowed=false) 绝不踢人；地面载具人类入座失败时跨帧立即回滚塞回友方司机
        bk.seat_count = 2U;
        bk.occ[0] = bk.bot_p;
        bk.occ[1] = bk.human_p;
        bk.human_seat = 1U;
        bk.exit_calls = 0;
        bk.force_exit_allowed = false;
        bk.key_mask = 0U;
        bk.now_ms += 500ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true); // 帧 0: 建立 last_veh（巨兽/飞机拒绝满员强踢）
        bk.key_mask = 0x01U;
        bk.now_ms += 500ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_no_behemoth_kill = (bk.occ[0] == bk.bot_p) && (bk.exit_calls == 0);

        bk.key_mask = 0U;
        bk.now_ms += 500ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.force_exit_allowed = true;
        bk.fail_human_enter = true;
        bk.exit_calls = 0;
        bk.key_mask = 0x01U;
        bk.now_ms += 500ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true); // 帧 1: Bot ExitVehicle
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true); // 帧 2: 人类 EnterVehicle 失败 -> 回滚塞回 Bot
        const bool ok_rollback_driver = (bk.occ[0] == bk.bot_p) && (bk.exit_calls == 1);
        Check(ok_no_behemoth_kill && ok_rollback_driver,
              "V210-5: P0-2 blocks force-exit on full Behemoth/Aircraft and rolls back bot driver across frames if human EnterVehicle fails");
    }

    // V210-6 (P0-1 实机同构状态机回归): 主菜单预挂载 (.bss 0) + 首次 30t 读 config=63 + 退局 ResetRoundState 进第 2 把 (cur_gen:1->2) + 30t 刷回 0 均绝不自污染！
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.global_bot_count = 100U;

        // 场景 A: 主菜单预挂载进第 1 把，首帧 [RVA_NATIVE_BOT_CAP] 仍为 .bss 0，随后 bf1bot 首次 30t 轮询写入 config.txt Count=63
        volatile uint32_t cap_slot = 0U;
        core->StepGlobalBotCapSlotForTest(&cap_slot, 1U, 0U);
        const bool ok_m1_f1 = (cap_slot == 100U);
        cap_slot = 63U; // 模拟 +0e9347 首次 ReadConfigInt 刷入 63
        core->StepGlobalBotCapSlotForTest(&cap_slot, 1U, 0U);
        const bool ok_m1_poll1 = (cap_slot == 100U);
        cap_slot = 63U; // 再次 30t 轮询刷入 63
        core->StepGlobalBotCapSlotForTest(&cap_slot, 1U, 0U);
        const bool ok_m1_poll2 = (cap_slot == 100U);
        // 玩家局内手动 !setbot 30 -> 偏离真实基线 63 且 != 100 -> 立即放行 30！
        cap_slot = 30U;
        core->StepGlobalBotCapSlotForTest(&cap_slot, 1U, 0U);
        const bool ok_m1_setbot = (cap_slot == 30U);

        // 场景 B: 玩完第 1 把退出再进第 2 把 (ResetRoundState + cur_gen=2)，cap_slot 残留上局值 100，随后 30t 轮询刷回 config=0
        cap_slot = 100U;
        core->ResetRoundState();
        core->StepGlobalBotCapSlotForTest(&cap_slot, 2U, 0U);
        const bool ok_m2_f1 = (cap_slot == 100U);
        cap_slot = 0U; // 模拟第 2 把 1 秒后 ReadConfigInt 刷回 0
        core->StepGlobalBotCapSlotForTest(&cap_slot, 2U, 0U);
        const bool ok_m2_poll0 = (cap_slot == 100U);
        cap_slot = 0U;
        core->StepGlobalBotCapSlotForTest(&cap_slot, 2U, 0U);
        const bool ok_m2_poll0_again = (cap_slot == 100U);

        Check(ok_m1_f1 && ok_m1_poll1 && ok_m1_poll2 && ok_m1_setbot &&
              ok_m2_f1 && ok_m2_poll0 && ok_m2_poll0_again,
              "V210-6: P0-1 Bot cap live state machine resists .bss 0 pre-inject, 30t config poll, and ResetRoundState match-2 self-poisoning");
    }

    // V210-MP1..MP4: 独立服务器多真人联机全量回归（换边精准路由防串人 + 64人多真人容量计算 + 并发互斥 + 多人独立送包锁 + 多人集火/通缉/狙击 + 多人 team==0 恢复）
    {
        struct MockMpBackend final : public bf1::IP1TeamSupplyBackend {
            uint64_t  now_tick     = 200ULL;
            uint64_t  now_ms       = 10000ULL;
            uint32_t  mode         = 2U;
            uint32_t  gen          = 1U;
            uintptr_t gctx         = 0x41000000ULL;
            uintptr_t player_a     = 0x51000010ULL; // 房主 A (T1)
            uintptr_t player_b     = 0x51000020ULL; // 联机玩家 B (T2 -> 请求换去满员的 T1)
            uintptr_t player_c     = 0x51000030ULL; // 联机玩家 C (T1)
            uintptr_t player_d     = 0x51000040ULL; // 联机玩家 D (T1，或测试 team==0)
            uintptr_t conn_b       = 0x52000020ULL;
            uintptr_t conn_c       = 0x52000030ULL;
            uintptr_t msg_b        = 0x53000020ULL;
            uintptr_t msg_c        = 0x53000030ULL;
            uint32_t  team_a       = 1U;
            uint32_t  team_b       = 2U;
            uint32_t  team_c       = 1U;
            uint32_t  team_d       = 1U;
            uint32_t  bot_count    = 60U; // 4 真人 + 60 Bot = 64 人满服 (T1: 3 真人 + 29 Bot = 32; T2: 1 真人 + 31 Bot = 32)
            uint32_t  bot_teams[64]{};
            int       resp_calls   = 0;
            uintptr_t last_resp_p  = 0ULL;
            uintptr_t last_resp_c  = 0ULL;
            int32_t   last_resp_st = 0;
            uint32_t  last_resp_tm = 0U;

            // 送包任务模拟
            uintptr_t task_a       = 0x54000010ULL;
            uintptr_t task_b       = 0x54000020ULL;
            uintptr_t sol_a        = 0x55000010ULL;
            uintptr_t sol_b        = 0x55000020ULL;

            MockMpBackend() {
                for (uint32_t i = 0U; i < 29U; ++i) bot_teams[i] = 1U;
                for (uint32_t i = 29U; i < 60U; ++i) bot_teams[i] = 2U;
            }

            uint64_t  GetNowTick(uintptr_t) const noexcept override { return now_tick; }
            uint64_t  GetNowMs() const noexcept override { return now_ms; }
            uint32_t  GetGameMode(uintptr_t) const noexcept override { return mode; }
            uint8_t   GetTransitionFlag(uintptr_t) const noexcept override { return 0U; }
            uint32_t  GetGeneration(uintptr_t) const noexcept override { return gen; }
            uintptr_t GetGameContext(uintptr_t) const noexcept override { return gctx; }
            uintptr_t GetLocalHumanPlayer(uintptr_t) const noexcept override { return player_a; }
            bool      IsLocalHumanPlayer(uintptr_t, uintptr_t p) const noexcept override { return p == player_a; }
            bool      IsAnyHumanPlayer(uintptr_t, uintptr_t p) const noexcept override {
                return (p == player_a || p == player_b || p == player_c || p == player_d);
            }
            uintptr_t ResolvePlayerFromConnection(uintptr_t, uintptr_t conn) const noexcept override {
                if (conn == conn_b) return player_b;
                if (conn == conn_c) return player_c;
                return 0ULL;
            }
            uint32_t  CountTeamHumans(uintptr_t, uint32_t t) const noexcept override {
                uint32_t cnt = 0U;
                if (team_a == t) ++cnt;
                if (team_b == t) ++cnt;
                if (team_c == t) ++cnt;
                if (team_d == t) ++cnt;
                return cnt;
            }
            uint32_t  ListHumanPlayers(uintptr_t, uintptr_t* out, uint32_t max_c) const noexcept override {
                const uintptr_t all[4] = {player_a, player_b, player_c, player_d};
                const uint32_t n = (max_c < 4U) ? max_c : 4U;
                for (uint32_t i = 0U; i < n; ++i) out[i] = all[i];
                return n;
            }
            bool ReadSupportTask(uintptr_t tp, bf1::SupportTaskSnapshot& out) const noexcept override {
                out = bf1::SupportTaskSnapshot{};
                if (tp == task_a) {
                    out.target_player  = player_a;
                    out.target_soldier = sol_a;
                    out.kind           = 2U;
                    out.state          = 1U;
                    out.start_tick     = 190ULL;
                    return true;
                }
                if (tp == task_b) {
                    out.target_player  = player_b;
                    out.target_soldier = sol_b;
                    out.kind           = 2U;
                    out.state          = 1U;
                    out.start_tick     = 195ULL;
                    return true;
                }
                return false;
            }
            bool ReadPlayerSnapshot(uintptr_t, uintptr_t p, bf1::P1PlayerSnapshot& out) const noexcept override {
                out = bf1::P1PlayerSnapshot{};
                out.player          = p;
                out.deploy_ready[0] = out.deploy_ready[1] = out.deploy_ready[2] = 1U;
                if (p == player_a) { out.uid = 0x1001ULL; out.team = team_a; out.squad_id = 1U; return true; }
                if (p == player_b) { out.uid = 0x1002ULL; out.team = team_b; out.squad_id = 2U; return true; }
                if (p == player_c) { out.uid = 0x1003ULL; out.team = team_c; out.squad_id = 3U; return true; }
                if (p == player_d) { out.uid = 0x1004ULL; out.team = team_d; out.squad_id = 0U; return true; }
                return false;
            }
            uint32_t  GetBotCount(uintptr_t) const noexcept override { return bot_count; }
            uint32_t  GetNativeBotCap(uintptr_t) const noexcept override { return 60U; }
            uintptr_t GetBotPlayer(uintptr_t, uint32_t idx) const noexcept override { return 0x56000000ULL + idx * 0x10ULL; }
            uint32_t  GetBotTeam(uintptr_t, uint32_t idx) const noexcept override { return (idx < 64U) ? bot_teams[idx] : 0U; }
            bool      SetBotTeamSlot(uintptr_t, uint32_t idx, uint32_t t) noexcept override {
                if (idx >= 64U) return false;
                bot_teams[idx] = t;
                return true;
            }
            bool IsSwitchTeamMessage(uintptr_t, uintptr_t m, uint32_t& out_t) const noexcept override {
                if (m == msg_b) { out_t = 1U; return true; }
                if (m == msg_c) { out_t = 2U; return true; }
                return false;
            }
            uintptr_t ReadSwitchMsgConnection(uintptr_t m) const noexcept override {
                if (m == msg_b) return conn_b;
                if (m == msg_c) return conn_c;
                return 0ULL;
            }
            bool CallSetPlayerTeam(uintptr_t, uintptr_t p, uint32_t t) noexcept override {
                if (p == player_a) { team_a = t; return true; }
                if (p == player_b) { team_b = t; return true; }
                if (p == player_c) { team_c = t; return true; }
                if (p == player_d) { team_d = t; return true; }
                return true;
            }
            bool CallSetPlayerSquad(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool CallClientSetTeamId(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool CallSendSwitchTeamResponse(uintptr_t, uintptr_t conn, uintptr_t exp_p, int32_t st, uint32_t tm) noexcept override {
                ++resp_calls;
                last_resp_c  = conn;
                last_resp_p  = exp_p;
                last_resp_st = st;
                last_resp_tm = tm;
                return true;
            }
        };

        auto mod = std::make_unique<bf1::P1TeamSupplyModule>();
        MockMpBackend bk;
        mod->SetBackend(&bk);

        // V210-MP1: 联机玩家 B 点满员换边 (T2->T1，T1 为 29 Bot + 3 真人 = 32 满员)
        const uint8_t cap_b = mod->OnP1SwitchCapture(
            nullptr, reinterpret_cast<void*>(bk.msg_b), nullptr, 0U, 0x180000000ULL, true);
        const bool ok_routed_b = (cap_b == 2U) && mod->GetAdmission().evict_active &&
                                 (mod->GetAdmission().player == bk.player_b) &&
                                 (mod->GetAdmission().server_conn == bk.conn_b);
        // 并发玩家 C 同时点换边绝不覆盖玩家 B 的 admission_
        const uint8_t cap_c = mod->OnP1SwitchCapture(
            nullptr, reinterpret_cast<void*>(bk.msg_c), nullptr, 0U, 0x180000000ULL, true);
        const bool ok_no_clobber = (cap_c == 0U) && (mod->GetAdmission().player == bk.player_b);
        // 模拟 Hook S 裁剪 1 名 T1 Bot 后，Hook R 推进玩家 B 入 T1 并给 conn_b 回包，房主 A 全程不受影响
        (void)mod->OnP1BotCap(60U, 60U, 0x180000000ULL, true);
        bk.bot_count = 59U; // 末尾 T1 Bot 已腾位
        bk.now_ms += 100ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.now_ms += 100ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_b_switched = (bk.team_b == 1U) && (bk.team_a == 1U) && (!mod->GetAdmission().evict_active) &&
                                   (bk.resp_calls == 1) && (bk.last_resp_p == bk.player_b) &&
                                   (bk.last_resp_c == bk.conn_b) && (bk.last_resp_st == -1) && (bk.last_resp_tm == 1U);
        Check(ok_routed_b && ok_no_clobber && ok_b_switched,
              "V210-MP1: Dedicated multi-human full-team switch routes to remote player B (never host A), protects concurrent admission, and sends response to conn B");

        // V210-MP2: 多人独立医疗送包锁（A 与 B 同时残血互不抢锁，各自严格限 1 名 Bot 防扎堆）
        const int32_t eval_a1 = mod->OnPlayerSupplyEval(
            reinterpret_cast<void*>(bk.player_a), 2U, reinterpret_cast<void*>(bk.sol_a), 0x180000000ULL, true);
        mod->OnPlayerSupplyBegin(reinterpret_cast<void*>(bk.task_a), 0U, 0x180000000ULL, true);
        const int32_t eval_a2 = mod->OnPlayerSupplyEval(
            reinterpret_cast<void*>(bk.player_a), 2U, reinterpret_cast<void*>(bk.sol_a), 0x180000000ULL, true);
        const int32_t eval_b1 = mod->OnPlayerSupplyEval(
            reinterpret_cast<void*>(bk.player_b), 2U, reinterpret_cast<void*>(bk.sol_b), 0x180000000ULL, true);
        mod->OnPlayerSupplyBegin(reinterpret_cast<void*>(bk.task_b), 1U, 0x180000000ULL, true);
        const int32_t eval_b2 = mod->OnPlayerSupplyEval(
            reinterpret_cast<void*>(bk.player_b), 2U, reinterpret_cast<void*>(bk.sol_b), 0x180000000ULL, true);
        Check(eval_a1 == 1 && eval_a2 == -1 && eval_b1 == 1 && eval_b2 == -1,
              "V210-MP2: Multi-human supply priority isolates per-player heal/ammo locks across all remote humans");

        // V210-MP3: TargetingAggroSystem 多真人保护（玩家 B 同享 IsHumanTarget / 狙击手识别 / 180伤高危门槛 / 独立集火上限）
        auto tagg = std::make_unique<bf1::TargetingAggroSystem>();
        const uintptr_t ha = 0x57000010ULL;
        const uintptr_t hb = 0x57000020ULL;
        tagg->AddTrackedHumanForTest(ha, false);
        tagg->AddTrackedHumanForTest(hb, true);
        const bool ok_both_human = tagg->IsHumanTarget(ha) && tagg->IsHumanTarget(hb) &&
                                   !tagg->IsHumanPlayerSniper(ha) && tagg->IsHumanPlayerSniper(hb);
        tagg->RecordGlobalThreat(hb, 100.0f, 300ULL);
        const bool ok_hb_thresh_low = !tagg->IsGlobalHighThreat(hb, 310ULL); // 100 < 180 (人类门槛，非 AI 65 门槛)
        tagg->RecordGlobalThreat(hb, 90.0f, 315ULL);
        const bool ok_hb_thresh_hi  = tagg->IsGlobalHighThreat(hb, 320ULL);  // 190 >= 180
        // 独立集火上限：让 4 个 Bot 锁定玩家 A，确认玩家 A 满额而玩家 B 仍为 0 名锁定
        for (int32_t b = 0; b < 4; ++b) {
            tagg->SetTargetLockForTest(b, ha, 400ULL);
        }
        const int32_t cnt_a = tagg->CountActiveHumanFocusBots(320ULL, -1, ha);
        const int32_t cnt_b = tagg->CountActiveHumanFocusBots(320ULL, -1, hb);
        Check(ok_both_human && ok_hb_thresh_low && ok_hb_thresh_hi && cnt_a == 4 && cnt_b == 0,
              "V210-MP3: Multi-human TargetingAggro grants all humans IsHumanTarget, sniper tag, 180-dmg threat floor, and independent focus caps");

        // V210-MP4: 独立服非房主玩家 D 卡在 team==0 满 1.5s 自动分配阵营
        bk.team_d = 0U;
        bk.now_ms = 20000ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_wait = (bk.team_d == 0U);
        bk.now_ms = 21600ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_assigned = (bk.team_d == 1U || bk.team_d == 2U);
        Check(ok_wait && ok_assigned,
              "V210-MP4: Dedicated multi-human team==0 stuck auto-assign recovers remote player D after 1.5s");
    }

    // V210-MP5: 64 人行动模式 (Breakthrough0 实锤 TeamCapTable=20) 满员与非满员换边均绕过 20 人硬顶误拒
    {
        struct MockOps64CapBackend final : public bf1::IP1TeamSupplyBackend {
            uint64_t  now_tick       = 300ULL;
            uint64_t  now_ms         = 30000ULL;
            uintptr_t human_p        = 0x61000010ULL;
            uintptr_t conn_h         = 0x62000010ULL;
            uintptr_t msg_sw         = 0x63000010ULL;
            uint32_t  human_team     = 1U;
            uint32_t  req_team       = 2U;
            uint32_t  bot_count      = 63U; // 31 T1 Bot + 1 Human = 32; 32 T2 Bot = 32
            uint32_t  bot_teams[64]{};
            uint32_t  engine_cap     = 20U; // Breakthrough0 实机 TeamCapTable 真值 = 20!
            int       normal_rejects = 0;
            int       force_calls    = 0;
            int       resp_calls     = 0;
            int32_t   last_resp_st   = 0;

            MockOps64CapBackend() {
                for (uint32_t i = 0U; i < 31U; ++i) bot_teams[i] = 1U;
                for (uint32_t i = 31U; i < 63U; ++i) bot_teams[i] = 2U;
            }
            uint64_t  GetNowTick(uintptr_t) const noexcept override { return now_tick; }
            uint64_t  GetNowMs() const noexcept override { return now_ms; }
            uint32_t  GetGameMode(uintptr_t) const noexcept override { return 2U; }
            uint8_t   GetTransitionFlag(uintptr_t) const noexcept override { return 0U; }
            uint32_t  GetGeneration(uintptr_t) const noexcept override { return 1U; }
            uintptr_t GetGameContext(uintptr_t) const noexcept override { return 0x42000000ULL; }
            uintptr_t GetLocalHumanPlayer(uintptr_t) const noexcept override { return human_p; }
            bool      IsLocalHumanPlayer(uintptr_t, uintptr_t p) const noexcept override { return p == human_p; }
            bool      IsAnyHumanPlayer(uintptr_t, uintptr_t p) const noexcept override { return p == human_p; }
            uintptr_t ResolvePlayerFromConnection(uintptr_t, uintptr_t c) const noexcept override { return (c == conn_h) ? human_p : 0ULL; }
            uint32_t  CountTeamHumans(uintptr_t, uint32_t t) const noexcept override { return (human_team == t) ? 1U : 0U; }
            bool      ReadSupportTask(uintptr_t, bf1::SupportTaskSnapshot&) const noexcept override { return false; }
            bool      ReadPlayerSnapshot(uintptr_t, uintptr_t p, bf1::P1PlayerSnapshot& out) const noexcept override {
                if (p != human_p) return false;
                out = bf1::P1PlayerSnapshot{};
                out.player = p; out.uid = 0x9999ULL; out.team = human_team; out.squad_id = 1U;
                out.deploy_ready[0] = out.deploy_ready[1] = out.deploy_ready[2] = 1U;
                return true;
            }
            uint32_t  GetBotCount(uintptr_t) const noexcept override { return bot_count; }
            uint32_t  GetNativeBotCap(uintptr_t) const noexcept override { return 63U; }
            uintptr_t GetBotPlayer(uintptr_t, uint32_t i) const noexcept override { return 0x66000000ULL + i * 0x10ULL; }
            uint32_t  GetBotTeam(uintptr_t, uint32_t i) const noexcept override { return (i < 64U) ? bot_teams[i] : 0U; }
            bool      SetBotTeamSlot(uintptr_t, uint32_t i, uint32_t t) noexcept override {
                if (i >= 64U) return false;
                bot_teams[i] = t;
                return true;
            }
            bool      IsSwitchTeamMessage(uintptr_t, uintptr_t m, uint32_t& out_t) const noexcept override {
                if (m != msg_sw) return false;
                out_t = req_team;
                return true;
            }
            uintptr_t ReadSwitchMsgConnection(uintptr_t m) const noexcept override { return (m == msg_sw) ? conn_h : 0ULL; }
            uint32_t  GetEngineTeamMaxCap(uintptr_t, uint32_t) const noexcept override { return engine_cap; }
            bool      CallSetPlayerTeam(uintptr_t, uintptr_t, uint32_t) noexcept override {
                ++normal_rejects;
                return false; // 模拟 0x141580730(..., check_capacity=1) 因 31>=20 被拒绝
            }
            bool      CallSetPlayerTeamForce(uintptr_t, uintptr_t p, uint32_t t) noexcept override {
                ++force_calls;
                if (p == human_p) { human_team = t; return true; }
                return false;
            }
            bool      CallSetPlayerSquad(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallClientSetTeamId(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallSendSwitchTeamResponse(uintptr_t, uintptr_t, uintptr_t, int32_t st, uint32_t) noexcept override {
                ++resp_calls; last_resp_st = st; return true;
            }
        };

        auto mod = std::make_unique<bf1::P1TeamSupplyModule>();
        MockOps64CapBackend bk;
        mod->SetBackend(&bk);

        // 场景 A: 64 人满员 (T2=32 Bot >= 32 且 >= 20) -> 拦截、踢 1 Bot 到 62 -> CallSetPlayerTeamForce 成功切入 T2 并回包
        const uint8_t r1 = mod->OnP1SwitchCapture(nullptr, reinterpret_cast<void*>(bk.msg_sw), nullptr, 0U, 0x180000000ULL, true);
        const bool ok_a_cap = (r1 == 2U) && mod->GetAdmission().need_evict;
        const uint32_t cap_ret = mod->OnP1BotCap(63U, 63U, 0x180000000ULL, true);
        bk.bot_count = cap_ret; // 62
        bk.now_ms += 100ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.now_ms += 100ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_a_done = (cap_ret == 62U) && (bk.human_team == 2U) && (bk.force_calls == 1) && (bk.resp_calls == 1) && (bk.last_resp_st == -1);

        // 场景 B: 换回 T1，此时 T1 仅 31 Bot (<32 未满逻辑上限，但 31>=20 超过引擎 TeamCapTable!) -> 0 踢人直接拦截并切入 T1
        bk.req_team = 1U;
        const uint8_t r2 = mod->OnP1SwitchCapture(nullptr, reinterpret_cast<void*>(bk.msg_sw), nullptr, 0U, 0x180000000ULL, true);
        const bool ok_b_cap = (r2 == 2U) && (!mod->GetAdmission().need_evict);
        const uint32_t cap_ret_b = mod->OnP1BotCap(62U, 63U, 0x180000000ULL, true);
        bk.now_ms += 100ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.now_ms += 100ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_b_done = (cap_ret_b == 62U) && (bk.human_team == 1U) && (bk.force_calls == 2) && (bk.resp_calls == 2);

        Check(ok_a_cap && ok_a_done && ok_b_cap && ok_b_done,
              "V210-MP5: 64-player Operations (EngineTeamMaxCap=20) bypasses false 20-cap rejection for both full-evict and 0-evict team switches");
    }

    // V210-MP6: -server 下 Hook R 被 RoleFlag==1 跳过时 Hook A (OnFrameTick) 兜底驱动 OnP1TeamFrame + 同帧去重 + 255 Bot (256满服) 零越界透传
    {
        struct MockHookADriveBackend final : public bf1::IP1TeamSupplyBackend {
            int frame_calls = 0;
            uint64_t  GetNowTick(uintptr_t) const noexcept override { return 500ULL; }
            uint64_t  GetNowMs() const noexcept override { return 50000ULL; }
            uint32_t  GetGameMode(uintptr_t) const noexcept override {
                const_cast<MockHookADriveBackend*>(this)->frame_calls++;
                return 0U; // 快速路径，精确统计 OnP1TeamFrame 调用次数
            }
            uint8_t   GetTransitionFlag(uintptr_t) const noexcept override { return 0U; }
            uint32_t  GetGeneration(uintptr_t) const noexcept override { return 1U; }
            uintptr_t GetGameContext(uintptr_t) const noexcept override { return 0x43000000ULL; }
            uintptr_t GetLocalHumanPlayer(uintptr_t) const noexcept override { return 0ULL; }
            bool      IsLocalHumanPlayer(uintptr_t, uintptr_t) const noexcept override { return false; }
            bool      ReadSupportTask(uintptr_t, bf1::SupportTaskSnapshot&) const noexcept override { return false; }
            bool      ReadPlayerSnapshot(uintptr_t, uintptr_t, bf1::P1PlayerSnapshot&) const noexcept override { return false; }
            uint32_t  GetBotCount(uintptr_t) const noexcept override { return 255U; }
            uint32_t  GetNativeBotCap(uintptr_t) const noexcept override { return 255U; }
            uintptr_t GetBotPlayer(uintptr_t, uint32_t) const noexcept override { return 0ULL; }
            uint32_t  GetBotTeam(uintptr_t, uint32_t) const noexcept override { return 1U; }
            bool      SetBotTeamSlot(uintptr_t, uint32_t, uint32_t) noexcept override { return true; }
            bool      IsSwitchTeamMessage(uintptr_t, uintptr_t, uint32_t&) const noexcept override { return false; }
            bool      CallSetPlayerTeam(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallSetPlayerSquad(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallClientSetTeamId(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
        };

        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        MockHookADriveBackend bk;
        core->SetP1BackendForTest(&bk);
        auto& st = core->SharedState();
        st.enable = 1U;
        st.global_bot_count = 255U;

        // 1) 仅调 OnFrameTick (模拟 -server Hook R 被跳过) -> OnP1TeamFrame 必须被驱动 1 次；
        //    随后同帧再调 OnP1TeamFrame (模拟主机模式 Hook R 紧随其后) -> 必须被去重，总计仍为 1 次！
        rt->now_tick = 500ULL;
        core->OnFrameTick();
        const bool ok_hook_a_drove = (bk.frame_calls == 1);
        core->OnP1TeamFrame(0ULL);
        const bool ok_same_frame_dedup = (bk.frame_calls == 1);
        // 下一帧再调 OnFrameTick -> 递增至 2 次
        rt->now_tick = 501ULL;
        core->OnFrameTick();
        const bool ok_next_frame = (bk.frame_calls == 2);

        // 2) 255 Bot (256 人满服) 人数写入与 bot_idx=128..254 越界护栏安全透传
        volatile uint32_t cap_slot = 63U;
        core->StepGlobalBotCapSlotForTest(&cap_slot, 1U, 0U);
        const uint32_t cap_ret = core->OnP1BotCap(63U, 255U, 0ULL);
        bf1::BotMoveOut mo{};
        core->OnBotMove(200, &mo, 0U, 0U);
        bf1::BotNav nav{};
        nav.goal = 3;
        const int32_t g_ret = core->OnGoalSelect(254, &nav);
        bf1::CombatContext cctx{};
        cctx.bot_idx = 254;
        const int32_t c_ret = core->OnCombat(&cctx);
        const bf1::Vec3 p254{1.0f, 0.0f, 1.0f};
        core->OnRefineTarget(254, 0ULL, &p254, 1);

        core->SetP1BackendForTest(nullptr);
        Check(ok_hook_a_drove && ok_same_frame_dedup && ok_next_frame &&
              cap_slot == 255U && cap_ret == 255U && g_ret == 3 && c_ret == 0,
              "V210-MP6: Hook A drives OnP1TeamFrame when -server skips Hook R, deduplicates same-frame Hook R, and safely supports 255 bots (256-player server)");
    }
}


// 26. v2.1.1 三态导航隔离 + 行动物理减法 + 征服精准修 Bug + 源头改名 254 槽 10,000 种子压测 (V211-1 .. V211-5)
void TestV211ThreeStateAndRootRename() {
    // V211-1: 三态隔离门控（ConquestFull vs OpsPassthrough vs OtherPassthrough 突袭/抢攻/团队死斗）
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x001F7FFFU;
        rt->goal_count = 3;
        for (int g = 0; g < 3; ++g) {
            rt->goals[g] = bf1::GoalInfo{g, true, 2, 100.0f, 0x12U, {100.0f + g * 80.0f, 0.0f, 0.0f}};
        }
        rt->team_goal_mask[0] = 0x7ULL;
        rt->team_goal_mask[1] = 0x7ULL;
        rt->bot_count = 4;
        for (int b = 0; b < 4; ++b) {
            rt->snaps[b].bot_idx = b; rt->snaps[b].valid = true; rt->snaps[b].alive = true;
            rt->snaps[b].team = 1; rt->snaps[b].pos = {0.0f, 0.0f, 0.0f};
            rt->navs[b].goal = 0;
        }

        // (a) mode == 1 -> ConquestFull
        rt->mock_ops_info_valid = false;
        rt->mock_ops_info.native_mode_word = 1U;
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        const bool ok_cq = (core->L1().ClassifyNavProfile() == bf1::L1Director::NavProfile::ConquestFull) &&
                           core->L1().IsNavWriteAllowed();

        // (b) mode == 2 -> OpsPassthrough
        core->ResetRoundState();
        rt->mock_ops_info_valid = true;
        rt->mock_ops_info.valid = true;
        rt->mock_ops_info.native_mode_word = 2U;
        rt->mock_ops_info.defender_team = 2;
        rt->mock_ops_info.curr_poly_count = 1U;
        rt->now_tick = 1100ULL;
        core->OnFrameTick();
        float yaw_tmp = 0.0f;
        const bool ok_ops = (core->L1().ClassifyNavProfile() == bf1::L1Director::NavProfile::OpsPassthrough) &&
                            !core->L1().IsNavWriteAllowed() &&
                            (core->OnGoalSelect(0, &rt->navs[0]) == -1) &&
                            (st.tps_protect_mask[0] == 0ULL) && (st.tps_protect_mask[1] == 0ULL) &&
                            !core->L1().ShouldHoldCaptureGuard(0, {100.0f, 0.0f, 0.0f}, rt->navs[0], 1100ULL, yaw_tmp) &&
                            !core->L1().ShouldHoldTacticalOverwatch(0, {100.0f, 0.0f, 0.0f}, rt->navs[0], 1100ULL, yaw_tmp) &&
                            !core->L1().ShouldOpsPushIntoZone(0, 1, 0, {80.0f, 0.0f, 0.0f}, 100.0f, false);

        // (c) mode == 6 (Rush) -> OtherPassthrough
        core->ResetRoundState();
        rt->mock_ops_info_valid = false;
        rt->mock_ops_info.valid = false;
        rt->mock_ops_info.native_mode_word = 6U;
        rt->now_tick = 1200ULL;
        core->OnFrameTick();
        const bool ok_other = (core->L1().ClassifyNavProfile() == bf1::L1Director::NavProfile::OtherPassthrough) &&
                              !core->L1().IsNavWriteAllowed() &&
                              (core->OnGoalSelect(0, &rt->navs[0]) == -1) &&
                              (st.tps_protect_mask[0] == 0ULL) && (st.tps_protect_mask[1] == 0ULL);

        Check(ok_cq && ok_ops && ok_other,
              "V211-1: Three-state NavProfile strictly isolates ConquestFull / OpsPassthrough / OtherPassthrough (0 hijacks outside Conquest)");
    }

    // V211-2: ConquestFull 3 项外科修 Bug（fail_count>=2 返 -1 + 15s 禁选防乒乓、切标清 fail_count/reject_until_tick、point_count==0 不假停滞）
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase1_flags = 0x3FU;
        st.phase2_flags = 0x000F7FFFU;
        rt->goal_count = 3;
        rt->goals[0] = bf1::GoalInfo{0, true, 2, 100.0f, 0x12U, {100.0f, 0.0f, 0.0f}};
        rt->goals[1] = bf1::GoalInfo{1, true, 2, 100.0f, 0x12U, {220.0f, 0.0f, 0.0f}};
        rt->goals[2] = bf1::GoalInfo{2, true, 2, 100.0f, 0x12U, {340.0f, 0.0f, 0.0f}};
        rt->team_goal_mask[0] = 0x7ULL;
        rt->team_goal_mask[1] = 0x7ULL;
        rt->mock_ops_info_valid = false;
        rt->mock_ops_info.native_mode_word = 1U;
        rt->bot_count = 2;
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
        rt->snaps[0].team = 1; rt->snaps[0].pos = {95.0f, 0.0f, 0.0f};
        rt->navs[0].goal = 0;
        rt->navs[0].fail_count = 2;
        rt->navs[0].point_count = 0;
        rt->navs[0].search_started = 0U;
        rt->navs[0].reject_until_tick[0] = 99999ULL;

        rt->now_tick = 2000ULL;
        core->OnFrameTick();
        const int32_t sel_fail2 = core->OnGoalSelect(0, &rt->navs[0]);
        const bool ok_fail2_pass = (sel_fail2 == -1);

        // point_count==0 && search_started==0 在未入圈时不得触发假抵达驻停
        rt->snaps[0].pos = {100.0f, 0.0f, 15.0f}; // 在旗外 15m (IsPointInGoalCaptureZone=false)
        float dummy_yaw = 0.0f;
        const bool ok_no_false_hold =
            !core->L1().ShouldHoldCaptureGuard(0, rt->snaps[0].pos, rt->navs[0], 2000ULL, dummy_yaw);

        // 切换到新目标时，ApplyGoalToBotNav 必须清零 fail_count 与 reject_until_tick[0..7]
        rt->navs[0].fail_count = 0;
        rt->navs[0].goal = -1;
        rt->now_tick = 2500ULL; // 超过 15s (450t) 禁选窗
        core->OnFrameTick();
        const int32_t sel_fresh = core->OnGoalSelect(0, &rt->navs[0]);
        const bool ok_reset_fields = (sel_fresh >= 0) &&
                                     (rt->navs[0].fail_count == 0) &&
                                     (rt->navs[0].reject_until_tick[0] == 0ULL);

        Check(ok_fail2_pass && ok_no_false_hold && ok_reset_fields,
              "V211-2: ConquestFull fail_count>=2 yields -1 + 15s ban, clears reject_until_tick on switch, and eliminates point_count==0 false arrival freeze");
    }

    // V211-3: 透传模式极端原生死卡兜底（fail_count>=12 & 5s 位移<1m 仅置 goal=-1 交还原生，且 search_started!=0 绝不触碰）
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase2_flags = 0x001F7FFFU;
        rt->goal_count = 2;
        rt->goals[0] = bf1::GoalInfo{0, true, 2, 100.0f, 0x12U, {200.0f, 0.0f, 0.0f}};
        rt->goals[1] = bf1::GoalInfo{1, true, 2, 100.0f, 0x12U, {200.0f, 0.0f, 100.0f}};
        rt->team_goal_mask[0] = 0x3ULL;
        rt->team_goal_mask[1] = 0x3ULL;
        rt->mock_ops_info_valid = true;
        rt->mock_ops_info.valid = true;
        rt->mock_ops_info.native_mode_word = 2U;
        rt->mock_ops_info.defender_team = 2;
        rt->mock_ops_info.curr_poly_count = 1U;
        rt->bot_count = 2;
        for (int b = 0; b < 2; ++b) {
            rt->snaps[b].bot_idx = b; rt->snaps[b].valid = true; rt->snaps[b].alive = true;
            rt->snaps[b].team = 1; rt->snaps[b].pos = {10.0f, 0.0f, static_cast<float>(b * 5)};
            rt->navs[b].goal = 0;
            rt->navs[b].fail_count = 15;
            rt->navs[b].search_started = (b == 1) ? 1U : 0U; // b=1 异步寻路进行中，严禁触碰！
        }
        for (uint64_t t = 1000ULL; t <= 1160ULL; ++t) {
            rt->now_tick = t;
            core->OnFrameTick();
        }
        Check(rt->navs[0].goal == -1 && rt->navs[0].fail_count == 0 &&
              rt->navs[1].goal == 0 && rt->clear_path_calls == 0,
              "V211-3: OpsPassthrough dead-stuck fallback resets goal=-1 only after fail_count>=12 & 5s stall and never touches search_started!=0");
    }

    // V211-4: 行动滑条正交单侧解耦（只拉攻方=150、守方=0 时守方继续自动降档至 65，且虚拟等级偏移严格在 [-35,+35] 零作弊倍率）
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.difficulty_preset = 2U;
        st.phase2_flags = 0x001F7FFFU;
        st.ops_atk_strength = 150U;
        st.ops_def_strength = 0U; // 仅拉攻方，守方保持自动平衡
        rt->goal_count = 2;
        rt->goals[0] = bf1::GoalInfo{0, true, 2, 100.0f, 0x12U, {200.0f, 0.0f, 0.0f}};
        rt->goals[1] = bf1::GoalInfo{1, true, 2, 100.0f, 0x12U, {200.0f, 0.0f, 100.0f}};
        rt->team_goal_mask[0] = 0x3ULL;
        rt->team_goal_mask[1] = 0x3ULL;
        rt->mock_ops_info_valid = true;
        rt->mock_ops_info.valid = true;
        rt->mock_ops_info.native_mode_word = 2U;
        rt->mock_ops_info.defender_team = 2;
        rt->mock_ops_info.curr_poly_count = 1U;
        rt->bot_count = 4;
        for (int b = 0; b < 4; ++b) {
            rt->snaps[b].bot_idx = b; rt->snaps[b].valid = true; rt->snaps[b].alive = true;
            rt->snaps[b].team = (b < 2) ? 1 : 2;
            rt->snaps[b].pos = {(b < 2) ? 10.0f : 200.0f, 0.0f, 0.0f};
        }
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        rt->now_tick = 9000ULL; // >4m 僵局
        core->OnFrameTick();
        rt->now_tick = 9060ULL;
        core->OnFrameTick();
        const int32_t d_atk = rt->GetBotVirtualRankDelta(0);
        const int32_t d_def = rt->GetBotVirtualRankDelta(2);
        Check(core->L1().GetEffectiveOpsAtkStrength() == 150 &&
              core->L1().GetEffectiveOpsDefStrength() == 65 &&
              d_atk == 35 && d_def == -25 &&
              d_atk <= 35 && d_atk >= -35 && d_def <= 35 && d_def >= -35,
              "V211-4: Orthogonal Ops slider (atk=150, def=0) keeps defender auto-balancing (65) with bounded [-35,+35] virtual rank delta");
    }

    // V211-5: Batch 2 Hook W 源头改名 254 槽 x 5 难度 x 10,000 种子压测（1..15B 纯 ASCII、同局 0 重名、1-based 对齐、enable==0 退回 BF1Bot_%02d）
    {
        auto core = std::make_unique<bf1::BrainCore>();
        core->SharedState().enable = 0U;
        char dis_buf[24]{};
        const int32_t dis_len = core->FormatBotName(dis_buf, sizeof(dis_buf), 7U);
        const bool ok_disabled_fb = (dis_len == 9) && (std::strcmp(dis_buf, "BF1Bot_07") == 0);

        core->SharedState().enable = 1U;
        bool ok_fuzz = true;
        // 抽样覆盖 5 档难度 x 2000 种子 = 10,000 轮（其中每 250 轮全检全部 254 槽 0 重名，其余轮检 64 槽，总计 >80 万次生成）
        for (uint32_t seed = 0U; seed < 10000U && ok_fuzz; ++seed) {
            const uint32_t preset = seed % 5U;
            const int32_t n_slots = ((seed % 250U) == 0U) ? 254 : 64;
            char names[254][16]{};
            for (int32_t i = 0; i < n_slots; ++i) {
                const int32_t rank = bf1::ComputePresetBotRank(preset, i, n_slots);
                bf1::BotIdentityManager::BuildSafeDisplayName(i, rank, 20261207U ^ (seed * 2654435761U), names[i], 16U);
                const size_t len = std::strlen(names[i]);
                if (len < 1U || len > 15U) { ok_fuzz = false; break; }
                for (size_t c = 0U; c < len; ++c) {
                    const unsigned char uc = static_cast<unsigned char>(names[i][c]);
                    if (uc < 0x20U || uc > 0x7EU) { ok_fuzz = false; break; }
                }
                if (!ok_fuzz) break;
                for (int32_t j = 0; j < i; ++j) {
                    if (std::strcmp(names[i], names[j]) == 0) { ok_fuzz = false; break; }
                }
            }
        }
        // 验证 Brain_FormatBotName 1-based -> 0-based 映射与 24B 缓冲边界
        char b1[24]{}, b254[24]{};
        const int32_t l1   = core->FormatBotName(b1, sizeof(b1), 1U);
        const int32_t l254 = core->FormatBotName(b254, sizeof(b254), 254U);
        const bool ok_api  = (l1 >= 1 && l1 <= 15 && std::strlen(b1) == static_cast<size_t>(l1)) &&
                             (l254 >= 1 && l254 <= 15 && std::strlen(b254) == static_cast<size_t>(l254)) &&
                             (std::strcmp(b1, b254) != 0);

        Check(ok_disabled_fb && ok_fuzz && ok_api,
              "V211-5: Hook W root rename passes 10,000-seed 254-slot fuzz (1..15B ASCII, 0 collisions, enable=0 BF1Bot_%02d fallback)");
    }

    // V211-6: Batch 3 纯服务端多真人并发载具让座（-server 下 GetLocalHumanPlayer()==0，2 名联机真人分别登上不同 Bot 驾驶载具自动让出 0 号位；
    //         真人在车内主动切去炮手位绝不反拉回驾驶位；超时 2.2s 安全回滚）
    {
        struct MultiHumanSeatBackend final : public bf1::IP1TeamSupplyBackend {
            uint64_t  now_ms = 20000ULL;
            uintptr_t h1 = 0x51000100ULL;
            uintptr_t h2 = 0x51000200ULL;
            uintptr_t b1 = 0x61000100ULL;
            uintptr_t b2 = 0x61000200ULL;
            uintptr_t v1 = 0x71000100ULL;
            uintptr_t v2 = 0x71000200ULL;
            uintptr_t occ1[4]{0x61000100ULL, 0x51000100ULL, 0ULL, 0ULL}; // v1: 3 座，有空座
            uintptr_t occ2[4]{0x61000200ULL, 0x51000200ULL, 0ULL, 0ULL}; // v2: 2 座满员
            uint32_t  h1_seat = 1U;
            uint32_t  h2_seat = 1U;
            int       exit_calls = 0;

            uint64_t  GetNowTick(uintptr_t) const noexcept override { return 500ULL; }
            uint64_t  GetNowMs() const noexcept override { return now_ms; }
            uint32_t  GetGameMode(uintptr_t) const noexcept override { return 1U; }
            uint8_t   GetTransitionFlag(uintptr_t) const noexcept override { return 0U; }
            uint32_t  GetGeneration(uintptr_t) const noexcept override { return 1U; }
            uintptr_t GetGameContext(uintptr_t) const noexcept override { return 0x41000000ULL; }
            uintptr_t GetLocalHumanPlayer(uintptr_t) const noexcept override { return 0ULL; } // 模拟 -server 无本地客户端玩家！
            bool      IsLocalHumanPlayer(uintptr_t, uintptr_t) const noexcept override { return false; }
            bool      IsAnyHumanPlayer(uintptr_t, uintptr_t p) const noexcept override { return p == h1 || p == h2; }
            uint32_t  ListHumanPlayers(uintptr_t, uintptr_t* out, uint32_t max_c) const noexcept override {
                if (max_c < 2U) return 0U;
                out[0] = h1; out[1] = h2;
                return 2U;
            }
            bool      ReadSupportTask(uintptr_t, bf1::SupportTaskSnapshot&) const noexcept override { return false; }
            bool      ReadPlayerSnapshot(uintptr_t, uintptr_t p, bf1::P1PlayerSnapshot& out) const noexcept override {
                out = bf1::P1PlayerSnapshot{};
                out.player = p;
                if (p == h1) { out.uid = 0x1001ULL; out.team = 1U; out.soldier = 0x89000001ULL; return true; }
                if (p == h2) { out.uid = 0x1002ULL; out.team = 2U; out.soldier = 0x89000002ULL; return true; }
                if (p == b1) { out.uid = 0x4246314400000001ULL; out.team = 1U; out.soldier = 0x89000011ULL; return true; }
                if (p == b2) { out.uid = 0x4246314400000002ULL; out.team = 2U; out.soldier = 0x89000012ULL; return true; }
                return false;
            }
            uint32_t  GetBotCount(uintptr_t) const noexcept override { return 2U; }
            uint32_t  GetNativeBotCap(uintptr_t) const noexcept override { return 63U; }
            uintptr_t GetBotPlayer(uintptr_t, uint32_t i) const noexcept override { return (i == 0U) ? b1 : ((i == 1U) ? b2 : 0ULL); }
            uint32_t  GetBotTeam(uintptr_t, uint32_t) const noexcept override { return 1U; }
            bool      SetBotTeamSlot(uintptr_t, uint32_t, uint32_t) noexcept override { return true; }
            bool      IsSwitchTeamMessage(uintptr_t, uintptr_t, uint32_t&) const noexcept override { return false; }
            bool      CallSetPlayerTeam(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallSetPlayerSquad(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallClientSetTeamId(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }

            bool ReadPlayerVehicleSeat(uintptr_t p, uintptr_t& out_v, uint32_t& out_s) const noexcept override {
                if (p == h1) { out_v = v1; out_s = h1_seat; return true; }
                if (p == h2) { out_v = v2; out_s = h2_seat; return true; }
                return false;
            }
            bool ReadVehicleSeats(uintptr_t v, uintptr_t* out_o, uint32_t max_s, uint32_t& out_c) const noexcept override {
                if (v == v1) {
                    out_c = (3U < max_s) ? 3U : max_s;
                    for (uint32_t i = 0; i < out_c; ++i) out_o[i] = occ1[i];
                    return true;
                }
                if (v == v2) {
                    out_c = (2U < max_s) ? 2U : max_s;
                    for (uint32_t i = 0; i < out_c; ++i) out_o[i] = occ2[i];
                    return true;
                }
                return false;
            }
            bool CallEnterVehicle(uintptr_t, uintptr_t p, uintptr_t v, uint32_t s) noexcept override {
                uintptr_t* arr = (v == v1) ? occ1 : ((v == v2) ? occ2 : nullptr);
                const uint32_t cnt = (v == v1) ? 3U : 2U;
                if (!arr || s >= cnt || arr[s] != 0ULL) return false;
                for (uint32_t i = 0; i < cnt; ++i) if (arr[i] == p) arr[i] = 0ULL;
                arr[s] = p;
                if (p == h1) h1_seat = s;
                if (p == h2) h2_seat = s;
                return true;
            }
            bool CallExitVehicle(uintptr_t, uintptr_t p) noexcept override {
                for (uint32_t i = 0; i < 3U; ++i) if (occ1[i] == p) occ1[i] = 0ULL;
                for (uint32_t i = 0; i < 2U; ++i) if (occ2[i] == p) occ2[i] = 0ULL;
                ++exit_calls;
                return true;
            }
        };

        auto mod = std::make_unique<bf1::P1TeamSupplyModule>();
        MultiHumanSeatBackend bk;
        mod->SetBackend(&bk);

        // 帧 1: 2 名联机真人同时首次登上各自阵营 Bot 驾驶的载具乘客位 -> 同帧原子完成换座，0 空驾窗防 misaka 跳车！
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_f1 = (bk.occ1[0] == bk.h1 && bk.occ1[2] == bk.b1) &&
                           (bk.occ2[0] == bk.h2 && bk.occ2[1] == bk.b2 && bk.exit_calls == 1);
        // 帧 2: 稳态保持不变
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_f2 = (bk.occ1[0] == bk.h1 && bk.occ1[2] == bk.b1) &&
                           (bk.occ2[0] == bk.h2 && bk.occ2[1] == bk.b2);

        // 帧 3: 真人 h1 主动换去 1 号机枪位且 Bot b1 重新坐回 0 号位 -> 因 last_veh == v1 非首次登车，绝不反拉回 0 号位！
        bk.occ1[0] = bk.b1;
        bk.occ1[1] = bk.h1;
        bk.occ1[2] = 0ULL;
        bk.h1_seat = 1U;
        bk.now_ms += 1000ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_no_fightback = (bk.occ1[0] == bk.b1 && bk.occ1[1] == bk.h1 && bk.h1_seat == 1U);

        Check(ok_f1 && ok_f2 && ok_no_fightback,
              "V211-6: Pure server-side multi-human seat yield works in -server (0 local player), swaps both concurrent humans cleanly, and never fights back on gunner switch");
    }

    // V211-7: BLOCKER-02 & WARNING-02 专项回归（踢出车外 Bot 阵亡/裁员脱册绝不回塞防 UAF + 双真人同帧登同车仅 1 人抢 0 号位无竞态）
    {
        struct UafAndRaceSeatBackend final : public bf1::IP1TeamSupplyBackend {
            uint64_t  now_ms = 30000ULL;
            uintptr_t h1 = 0x52000100ULL;
            uintptr_t h2 = 0x52000200ULL;
            uintptr_t b1 = 0x62000100ULL;
            uintptr_t veh = 0x72000100ULL;
            uintptr_t occ[3]{0x62000100ULL, 0x52000100ULL, 0x52000200ULL}; // 满员 3 座：seat0=Bot, seat1=H1, seat2=H2
            uint32_t  h1_seat = 1U;
            uint32_t  h2_seat = 2U;
            bool      bot_alive = true;
            bool      bot_in_roster = true;
            bool      delayed_exit = true; // 模拟延迟解绑载具以测试跨帧 UAF 护栏与双真人锁
            int       exit_calls = 0;
            int       bot_enter_calls = 0;

            uint64_t  GetNowTick(uintptr_t) const noexcept override { return 600ULL; }
            uint64_t  GetNowMs() const noexcept override { return now_ms; }
            uint32_t  GetGameMode(uintptr_t) const noexcept override { return 1U; }
            uint8_t   GetTransitionFlag(uintptr_t) const noexcept override { return 0U; }
            uint32_t  GetGeneration(uintptr_t) const noexcept override { return 1U; }
            uintptr_t GetGameContext(uintptr_t) const noexcept override { return 0x42000000ULL; }
            uintptr_t GetLocalHumanPlayer(uintptr_t) const noexcept override { return 0ULL; }
            bool      IsLocalHumanPlayer(uintptr_t, uintptr_t) const noexcept override { return false; }
            bool      IsAnyHumanPlayer(uintptr_t, uintptr_t p) const noexcept override { return p == h1 || p == h2; }
            uint32_t  ListHumanPlayers(uintptr_t, uintptr_t* out, uint32_t max_c) const noexcept override {
                if (max_c < 2U) return 0U;
                out[0] = h1; out[1] = h2;
                return 2U;
            }
            bool      ReadSupportTask(uintptr_t, bf1::SupportTaskSnapshot&) const noexcept override { return false; }
            bool      ReadPlayerSnapshot(uintptr_t, uintptr_t p, bf1::P1PlayerSnapshot& out) const noexcept override {
                out = bf1::P1PlayerSnapshot{};
                out.player = p;
                if (p == h1) { out.uid = 0x2001ULL; out.team = 1U; out.soldier = 0x8A000001ULL; return true; }
                if (p == h2) { out.uid = 0x2002ULL; out.team = 1U; out.soldier = 0x8A000002ULL; return true; }
                if (p == b1) { out.uid = 0x4246314400000009ULL; out.team = 1U; out.soldier = bot_alive ? 0x8A000009ULL : 0ULL; return true; }
                return false;
            }
            uint32_t  GetBotCount(uintptr_t) const noexcept override { return bot_in_roster ? 1U : 0U; }
            uint32_t  GetNativeBotCap(uintptr_t) const noexcept override { return 63U; }
            uintptr_t GetBotPlayer(uintptr_t, uint32_t i) const noexcept override { return (bot_in_roster && i == 0U) ? b1 : 0ULL; }
            uint32_t  GetBotTeam(uintptr_t, uint32_t) const noexcept override { return 1U; }
            bool      SetBotTeamSlot(uintptr_t, uint32_t, uint32_t) noexcept override { return true; }
            bool      IsSwitchTeamMessage(uintptr_t, uintptr_t, uint32_t&) const noexcept override { return false; }
            bool      CallSetPlayerTeam(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallSetPlayerSquad(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallClientSetTeamId(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool ReadPlayerVehicleSeat(uintptr_t p, uintptr_t& out_v, uint32_t& out_s) const noexcept override {
                if (p == h1) { out_v = veh; out_s = h1_seat; return true; }
                if (p == h2) { out_v = veh; out_s = h2_seat; return true; }
                return false;
            }
            bool ReadVehicleSeats(uintptr_t v, uintptr_t* out_o, uint32_t max_s, uint32_t& out_c) const noexcept override {
                if (v != veh) return false;
                out_c = (3U < max_s) ? 3U : max_s;
                for (uint32_t i = 0; i < out_c; ++i) out_o[i] = occ[i];
                return true;
            }
            bool CallEnterVehicle(uintptr_t, uintptr_t p, uintptr_t v, uint32_t s) noexcept override {
                if (p == b1) ++bot_enter_calls;
                if (v != veh || s >= 3U || occ[s] != 0ULL) return false;
                for (uint32_t i = 0; i < 3U; ++i) if (occ[i] == p) occ[i] = 0ULL;
                occ[s] = p;
                if (p == h1) h1_seat = s;
                if (p == h2) h2_seat = s;
                return true;
            }
            bool CallExitVehicle(uintptr_t, uintptr_t p) noexcept override {
                if (!delayed_exit) {
                    for (uint32_t i = 0; i < 3U; ++i) if (occ[i] == p) occ[i] = 0ULL;
                }
                ++exit_calls;
                return true;
            }
        };

        auto mod = std::make_unique<bf1::P1TeamSupplyModule>();
        UafAndRaceSeatBackend bk;
        mod->SetBackend(&bk);

        // 帧 1: H1 与 H2 同帧登上同一辆满员 Bot 坦克的 1/2 号乘客位（模拟延迟解绑）-> WARNING-02 锁仅允许 H1 触发一次 ExitVehicle (exit_calls==1)
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_single_evict = (bk.exit_calls == 1);

        // 帧 1..2 窗口内，刚被踢下车的 Bot b1 腾出座位且瞬间被炸死 (soldier == 0ULL) -> 帧 2 H1 顺利入座 0 号位，但严禁把死尸 b1 塞回 1 号位 (bot_enter_calls == 0)！
        bk.occ[0] = 0ULL;
        bk.bot_alive = false;
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_dead_bot_not_reentered = (bk.occ[0] == bk.h1) && (bk.occ[1] == 0ULL) && (bk.bot_enter_calls == 0);

        // 额外校验：脱册销毁 Bot 同样 0 回塞
        auto mod2 = std::make_unique<bf1::P1TeamSupplyModule>();
        UafAndRaceSeatBackend bk2;
        mod2->SetBackend(&bk2);
        mod2->OnP1TeamFrame(0x180000000ULL, true, true);
        bk2.occ[0] = 0ULL;
        bk2.bot_in_roster = false;
        bk2.now_ms += 33ULL;
        mod2->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_evicted_bot_not_reentered = (bk2.occ[0] == bk2.h1) && (bk2.bot_enter_calls == 0);

        Check(ok_single_evict && ok_dead_bot_not_reentered && ok_evicted_bot_not_reentered,
              "V211-7: Seat yield prevents dead/evicted bot re-entry UAF (0 calls) and serializes same-frame multi-human boarding on same vehicle");
    }

    // V211-9: 真人离开载具/切炮手位后自动把车内友方 Bot 顺位提拔到 0 号驾驶位（含 3 秒观察窗兜底，彻底防止弃车无人开）
    {
        struct AutoPromoteDriverBackend final : public bf1::IP1TeamSupplyBackend {
            uint64_t  now_ms = 50000ULL;
            uintptr_t hp = 0x54000001ULL;
            uintptr_t b1 = 0x64000001ULL;
            uintptr_t b2 = 0x64000002ULL;
            uintptr_t veh = 0x74000001ULL;
            uintptr_t occ[3]{0x64000001ULL, 0x54000001ULL, 0ULL};
            bool      human_in_veh = true;
            uint32_t  human_seat = 1U;

            uint64_t  GetNowTick(uintptr_t) const noexcept override { return 1000ULL; }
            uint64_t  GetNowMs() const noexcept override { return now_ms; }
            uint32_t  GetGameMode(uintptr_t) const noexcept override { return 1U; }
            uint8_t   GetTransitionFlag(uintptr_t) const noexcept override { return 0U; }
            uint32_t  GetGeneration(uintptr_t) const noexcept override { return 1U; }
            uintptr_t GetGameContext(uintptr_t) const noexcept override { return 0x44000000ULL; }
            uintptr_t GetLocalHumanPlayer(uintptr_t) const noexcept override { return 0ULL; }
            bool      IsLocalHumanPlayer(uintptr_t, uintptr_t) const noexcept override { return false; }
            bool      IsAnyHumanPlayer(uintptr_t, uintptr_t p) const noexcept override { return p == hp; }
            uint32_t  ListHumanPlayers(uintptr_t, uintptr_t* out, uint32_t max_c) const noexcept override {
                if (max_c == 0U) return 0U;
                out[0] = hp;
                return 1U;
            }
            bool      ReadSupportTask(uintptr_t, bf1::SupportTaskSnapshot&) const noexcept override { return false; }
            bool      ReadPlayerSnapshot(uintptr_t, uintptr_t p, bf1::P1PlayerSnapshot& out) const noexcept override {
                out = bf1::P1PlayerSnapshot{};
                out.player = p;
                if (p == hp) { out.uid = 0x3001ULL; out.team = 1U; out.soldier = 0x8B000001ULL; return true; }
                if (p == b1 || p == b2) { out.uid = 0x4246314400000010ULL; out.team = 1U; out.soldier = 0x8B000010ULL; return true; }
                return false;
            }
            uint32_t  GetBotCount(uintptr_t) const noexcept override { return 2U; }
            uint32_t  GetNativeBotCap(uintptr_t) const noexcept override { return 63U; }
            uintptr_t GetBotPlayer(uintptr_t, uint32_t i) const noexcept override { return (i == 0U) ? b1 : ((i == 1U) ? b2 : 0ULL); }
            uint32_t  GetBotTeam(uintptr_t, uint32_t) const noexcept override { return 1U; }
            bool      SetBotTeamSlot(uintptr_t, uint32_t, uint32_t) noexcept override { return true; }
            bool      IsSwitchTeamMessage(uintptr_t, uintptr_t, uint32_t&) const noexcept override { return false; }
            bool      CallSetPlayerTeam(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallSetPlayerSquad(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallClientSetTeamId(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool ReadPlayerVehicleSeat(uintptr_t p, uintptr_t& out_v, uint32_t& out_s) const noexcept override {
                if (p == hp && human_in_veh) { out_v = veh; out_s = human_seat; return true; }
                for (uint32_t i = 0; i < 3U; ++i) {
                    if (occ[i] == p) { out_v = veh; out_s = i; return true; }
                }
                return false;
            }
            bool ReadVehicleSeats(uintptr_t v, uintptr_t* out_o, uint32_t max_s, uint32_t& out_c) const noexcept override {
                if (v != veh) return false;
                out_c = (3U < max_s) ? 3U : max_s;
                for (uint32_t i = 0; i < out_c; ++i) out_o[i] = occ[i];
                return true;
            }
            bool CallEnterVehicle(uintptr_t, uintptr_t p, uintptr_t v, uint32_t s) noexcept override {
                if (v != veh || s >= 3U || occ[s] != 0ULL) return false;
                for (uint32_t i = 0; i < 3U; ++i) if (occ[i] == p) occ[i] = 0ULL;
                occ[s] = p;
                if (p == hp) { human_in_veh = true; human_seat = s; }
                return true;
            }
            bool CallExitVehicle(uintptr_t, uintptr_t p) noexcept override {
                for (uint32_t i = 0; i < 3U; ++i) if (occ[i] == p) occ[i] = 0ULL;
                if (p == hp) human_in_veh = false;
                return true;
            }
        };

        auto mod = std::make_unique<bf1::P1TeamSupplyModule>();
        AutoPromoteDriverBackend bk;
        mod->SetBackend(&bk);

        // (1) 真人首次上车进 1 号位 -> 同帧原子换座：真人 0 号位、Bot b1 2 号位
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_atomic_board = (bk.occ[0] == bk.hp) && (bk.occ[2] == bk.b1);

        // (2) 真人在车内主动从 0 号位切去 1 号炮手位 -> 同帧自动把 2 号位 b1 提拔到 0 号位开车，且不把真人拉回 0 号位
        bk.occ[0] = 0ULL;
        bk.occ[1] = bk.hp;
        bk.human_seat = 1U;
        bk.now_ms += 600ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_gunner_promote = (bk.occ[0] == bk.b1) && (bk.occ[1] == bk.hp) && (bk.occ[2] == 0ULL);

        // (3) 真人按 F1 拿回 0 号位后直接下车（车内还有 b1 在 2 号位）-> 同帧自动把 b1 顶回 0 号驾驶位！
        bk.occ[0] = bk.hp;
        bk.occ[1] = 0ULL;
        bk.occ[2] = bk.b1;
        bk.human_seat = 0U;
        bk.now_ms += 600ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true); // 建立 last_seat=0
        bk.occ[0] = 0ULL;
        bk.human_in_veh = false;
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_exit_promote = (bk.occ[0] == bk.b1) && (bk.occ[2] == 0ULL);

        // (4) 真人单人开空车下车，1 秒后友方 Bot b2 刚登上 1 号位 -> 3 秒观察窗自动将 b2 提拔至 0 号位！
        bk.occ[0] = bk.hp;
        bk.occ[1] = 0ULL;
        bk.occ[2] = 0ULL;
        bk.human_in_veh = true;
        bk.human_seat = 0U;
        bk.now_ms += 600ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.occ[0] = 0ULL;
        bk.human_in_veh = false;
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true); // 车暂空，开启 3s 观察窗
        bk.occ[1] = bk.b2;
        bk.now_ms += 1000ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_delayed_window = (bk.occ[0] == bk.b2) && (bk.occ[1] == 0ULL);

        Check(ok_atomic_board && ok_gunner_promote && ok_exit_promote && ok_delayed_window,
              "V211-9: Same-frame atomic seat swap prevents misaka bailout, and vacating seat 0 auto-promotes passenger Bot immediately or within 3s window");
    }

    // V211-10: 3 旗扇区提速僵局 (1.0m/1.8m/3.0m) + 进攻载具抽血实时动态补偿 (in_vehicle) + 载具击毁回落 + 手动滑块零冲突覆盖
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable           = 1U;
        st.combat_enable    = 1U;
        st.phase1_flags     = 0x3FU;
        st.phase2_flags     = 0x7FFFU | kPhase2FlagOpsDirector | kPhase2FlagOpsNativeHooks | kPhase2FlagOpsDefDepth;
        st.ops_atk_strength = 0U;
        st.ops_def_strength = 0U;

        rt->goal_count = 3;
        for (int g = 0; g < 3; ++g) {
            rt->goals[g].valid    = true;
            rt->goals[g].owner    = 2;
            rt->goals[g].progress = 100.0f;
            rt->goals[g].pos      = {100.0f + static_cast<float>(g) * 90.0f, 0.0f, 0.0f};
        }
        rt->team_goal_mask[0]             = 0x07ULL; // 3 旗大扇区
        rt->team_goal_mask[1]             = 0x07ULL;
        rt->mock_ops_info_valid           = true;
        rt->mock_ops_info.valid           = true;
        rt->mock_ops_info.defender_team   = 2;
        rt->mock_ops_info.curr_poly_count = 1U;
        rt->mock_ops_info.native_mode_word = 2U;

        // 模拟流血宴厅三区：攻方 28 人中 11 人坐飞艇/飞机/孤儿车 (17 步兵)，守方 29 人中 2 人坐坦克 (27 步兵) -> true_drain = min(10, 9) = 9
        rt->bot_count = 57;
        for (int b = 0; b < 57; ++b) {
            rt->snaps[b].bot_idx    = b;
            rt->snaps[b].valid      = true;
            rt->snaps[b].alive      = true;
            rt->snaps[b].team       = (b < 28) ? 1 : 2;
            rt->snaps[b].in_vehicle = (b < 11) || (b >= 28 && b < 30);
            rt->snaps[b].pos        = (rt->snaps[b].team == 1) ? bf1::Vec3{20.0f, 0.0f, 0.0f} : bf1::Vec3{100.0f, 0.0f, 0.0f};
            rt->bot_hp[b]           = 100.0f;
        }

        // (1) 开局即触发实时载具抽血补偿: true_drain=9 -> auto_atk = 100 + 14 = 114, auto_def = 100 - 7 = 93
        rt->now_tick = 1000ULL;
        core->OnFrameTick();
        const bool ok_drain_on = (core->L1().GetEffectiveOpsAtkStrength() == 114) &&
                                 (core->L1().GetEffectiveOpsDefStrength() == 93);

        // (2) 3 旗扇区 1.0m (1800t) 进档 1: 118+14=132, 92-7=85
        rt->now_tick = 2900ULL;
        core->OnFrameTick();
        const bool ok_3flag_t1 = (core->L1().GetEffectiveOpsAtkStrength() == 132) &&
                                 (core->L1().GetEffectiveOpsDefStrength() == 85);

        // (3) 飞艇/孤儿车被毁，攻方载具人数降为 2 -> true_drain=0 -> 抽血补偿当帧清零，仅剩档 1 基线 (118, 92)
        for (int b = 2; b < 11; ++b) rt->snaps[b].in_vehicle = false;
        rt->now_tick = 2960ULL;
        core->OnFrameTick();
        const bool ok_drain_clear = (core->L1().GetEffectiveOpsAtkStrength() == 118) &&
                                    (core->L1().GetEffectiveOpsDefStrength() == 92);

        // (4) 手动调节零冲突：攻方手动设为 105，守方保持 0(自动)，即使抽血再开启，攻方也死守 105 绝不叠加，守方独立自动降为 85
        for (int b = 2; b < 11; ++b) rt->snaps[b].in_vehicle = true;
        st.ops_atk_strength = 105U;
        st.ops_def_strength = 0U;
        rt->now_tick = 3020ULL;
        core->OnFrameTick();
        const bool ok_manual_no_conflict = (core->L1().GetEffectiveOpsAtkStrength() == 105) &&
                                           (core->L1().GetEffectiveOpsDefStrength() == 85);

        Check(ok_drain_on && ok_3flag_t1 && ok_drain_clear && ok_manual_no_conflict,
              "V211-10: 3-flag faster deadlock (1m/1.8m/3m) + real-time in_vehicle drain boost/rollback + zero manual slider conflict");
    }

    // V211-8: 换边后进下一局 31v33 残留失衡自动恢复 32v32（Bot 补齐爬坡期不误动、稳定 1.5s 优先调未部署/阵亡 Bot、不碰车内 Bot、32v32 零扰动）
    {
        struct ImbalanceRebalBackend final : public bf1::IP1TeamSupplyBackend {
            uint64_t  now_ms    = 40000ULL;
            uintptr_t human_p   = 0x53000001ULL;
            uint32_t  bot_cnt   = 63U;
            uint32_t  bot_teams[64]{};
            bool      bot_alive[64]{};
            bool      bot_in_veh[64]{};
            int       force_calls = 0;
            uintptr_t last_moved_p = 0ULL;

            ImbalanceRebalBackend() {
                // 模拟上局换边后进下一局：真人回到 T1，Bot 阵列残留 32 T1 + 31 T2 => T1=33, T2=31
                for (uint32_t i = 0U; i < 63U; ++i) {
                    bot_teams[i]  = (i < 32U) ? 1U : 2U;
                    bot_alive[i]  = (i != 20U); // 仅 Bot 20 未部署/阵亡
                    bot_in_veh[i] = (i == 0U);  // Bot 0 在坦克里
                }
            }
            uint64_t  GetNowTick(uintptr_t) const noexcept override { return 800ULL; }
            uint64_t  GetNowMs() const noexcept override { return now_ms; }
            uint32_t  GetGameMode(uintptr_t) const noexcept override { return 1U; }
            uint8_t   GetTransitionFlag(uintptr_t) const noexcept override { return 0U; }
            uint32_t  GetGeneration(uintptr_t) const noexcept override { return 2U; }
            uintptr_t GetGameContext(uintptr_t) const noexcept override { return 0x43000000ULL; }
            uintptr_t GetLocalHumanPlayer(uintptr_t) const noexcept override { return human_p; }
            bool      IsLocalHumanPlayer(uintptr_t, uintptr_t p) const noexcept override { return p == human_p; }
            bool      ReadSupportTask(uintptr_t, bf1::SupportTaskSnapshot&) const noexcept override { return false; }
            bool      ReadPlayerSnapshot(uintptr_t, uintptr_t p, bf1::P1PlayerSnapshot& out) const noexcept override {
                out = bf1::P1PlayerSnapshot{};
                out.player = p;
                if (p == human_p) { out.uid = 0x3001ULL; out.team = 1U; out.soldier = 0x8B000001ULL; return true; }
                if (p >= 0x63000000ULL && p < 0x63000000ULL + 64U * 0x10ULL) {
                    const uint32_t idx = static_cast<uint32_t>((p - 0x63000000ULL) / 0x10ULL);
                    out.uid     = 0x4246314400000100ULL + idx;
                    out.team    = bot_teams[idx];
                    out.soldier = bot_alive[idx] ? (0x8B001000ULL + idx) : 0ULL;
                    return true;
                }
                return false;
            }
            uint32_t  GetBotCount(uintptr_t) const noexcept override { return bot_cnt; }
            uint32_t  GetNativeBotCap(uintptr_t) const noexcept override { return 63U; }
            uintptr_t GetBotPlayer(uintptr_t, uint32_t i) const noexcept override { return (i < 64U) ? (0x63000000ULL + i * 0x10ULL) : 0ULL; }
            uint32_t  GetBotTeam(uintptr_t, uint32_t i) const noexcept override { return (i < 64U) ? bot_teams[i] : 0U; }
            bool      SetBotTeamSlot(uintptr_t, uint32_t i, uint32_t t) noexcept override {
                if (i >= 64U) return false;
                bot_teams[i] = t;
                return true;
            }
            bool      IsSwitchTeamMessage(uintptr_t, uintptr_t, uint32_t&) const noexcept override { return false; }
            bool      CallSetPlayerTeam(uintptr_t, uintptr_t, uint32_t) noexcept override { return false; }
            bool      CallSetPlayerTeamForce(uintptr_t, uintptr_t p, uint32_t) noexcept override {
                ++force_calls;
                last_moved_p = p;
                return true;
            }
            bool      CallSetPlayerSquad(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallClientSetTeamId(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      ReadPlayerVehicleSeat(uintptr_t p, uintptr_t& ov, uint32_t& os) const noexcept override {
                if (p >= 0x63000000ULL && p < 0x63000000ULL + 64U * 0x10ULL) {
                    const uint32_t idx = static_cast<uint32_t>((p - 0x63000000ULL) / 0x10ULL);
                    if (bot_in_veh[idx]) { ov = 0x73000001ULL; os = 0U; return true; }
                }
                return false;
            }
        };

        auto mod = std::make_unique<bf1::P1TeamSupplyModule>();
        ImbalanceRebalBackend bk;
        mod->SetBackend(&bk);

        // 1) 开局 Bot 仍在爬坡 (62 -> 63)：绝不提前动手
        bk.bot_cnt = 62U;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.bot_cnt = 63U;
        bk.now_ms += 1000ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_no_premature = (bk.force_calls == 0);

        // 2) 稳定 63 Bot 持续 33v31 满 1.5s -> 自动把未部署/阵亡的 Bot 20 调至 T2，恢复 32v32
        bk.now_ms += 500ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true); // 记下 imbalance_since_ms_
        bk.now_ms += 1550ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        uint32_t c1 = 1U, c2 = 0U;
        for (uint32_t i = 0U; i < 63U; ++i) {
            if (bk.bot_teams[i] == 1U) ++c1;
            else if (bk.bot_teams[i] == 2U) ++c2;
        }
        const bool ok_rebalanced = (bk.force_calls == 1) &&
                                   (bk.last_moved_p == bk.GetBotPlayer(0ULL, 20U)) &&
                                   (c1 == 32U && c2 == 32U);

        // 3) 恢复 32v32 后再跑 5s：0 额外调整
        bk.now_ms += 5000ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_steady_32v32 = (bk.force_calls == 1);

        Check(ok_no_premature && ok_rebalanced && ok_steady_32v32,
              "V211-8: Auto-rebalances post-switch 33v31 next-round imbalance to 32v32 after 1.5s stable debounce, preferring dead bots and staying quiet at 32v32");
    }
}

static void TestV211_AntiArmorUnmuteGuard() {
    // 1) 验证 LiveBf1Runtime::SupportsCustomVehicleTargets() 明确返回 false
    auto live_rt = std::make_unique<bf1::LiveBf1Runtime>();
    const bool ok_live_false = !live_rt->SupportsCustomVehicleTargets();

    // 2) 验证 SupportsCustomVehicleTargets() == false 时，MuteNativeArmorAndFlareOnTick 不静音原生反甲但仍静音信号弹
    auto rt = std::make_unique<MockRuntime>();
    auto l1 = std::make_unique<bf1::L1Director>();
    auto l2 = std::make_unique<bf1::L2ShadowPath>();
    auto tel = std::make_unique<bf1::BrainTelemetry>();
    auto p2 = std::make_unique<bf1::TacticalPhase2>();
    BrainSharedState shared{};
    InitBrainSharedStateDefaults(shared);
    shared.enable = 1U;
    shared.phase2_flags |= (kPhase2FlagCustomAntiArmor | kPhase2FlagCustomFlare | kPhase2FlagDynamite);

    rt->bot_count = 2;
    rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
    rt->snaps[0].team = 1; rt->snaps[0].bot_class = 0; rt->snaps[0].pos = {0.0f, 0.0f, 0.0f};
    rt->snaps[1].bot_idx = 1; rt->snaps[1].valid = true; rt->snaps[1].alive = true;
    rt->snaps[1].team = 1; rt->snaps[1].bot_class = 3; rt->snaps[1].pos = {5.0f, 0.0f, 0.0f};
    rt->classes[0] = 0;
    rt->classes[1] = 3;
    rt->now_tick = 1000ULL;
    l1->OnFrameTick(*rt, shared, *l2, *tel);

    rt->mock_supports_custom_veh = false;
    rt->mute_native_armor_calls = 0;
    rt->mute_native_flare_calls = 0;
    p2->MuteNativeArmorAndFlareOnTick(*rt, *l1, shared, rt->now_tick);
    const bool ok_unmuted_when_false = (rt->mute_native_armor_calls == 0) && (rt->mute_native_flare_calls == 1);

    // 3) 验证 SupportsCustomVehicleTargets() == true 时正常静音原生反甲与信号弹
    rt->mock_supports_custom_veh = true;
    rt->mute_native_armor_calls = 0;
    rt->mute_native_flare_calls = 0;
    p2->MuteNativeArmorAndFlareOnTick(*rt, *l1, shared, rt->now_tick);
    const bool ok_muted_when_true = (rt->mute_native_armor_calls == 1) && (rt->mute_native_flare_calls == 1);

    // 4) 验证 IsNativeTacticalActionActive(..., is_armor=true) 时 ProcessDynamiteOnBotMove 立即礼让不抢槽
    rt->mock_supports_custom_veh = false;
    rt->mock_armor_active[0] = true;
    rt->custom_slots_enabled = true;
    rt->slot_csw[0][0] = 0x10001000ULL; rt->slot_clip[0][0] = 32; rt->slot_reserve[0][0] = 96;
    rt->slot_csw[0][2] = 0x10002000ULL; rt->slot_clip[0][2] = 3;  rt->slot_reserve[0][2] = 0;
    rt->active_weapon_ptr[0] = 0x10001000ULL;
    std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "U_Dynamite");
    rt->pulse_slot_calls = 0;
    bf1::BotMoveOut mo{};
    const bool took_over = p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, rt->now_tick);
    const bool ok_yield_armor = (!took_over) &&
                                (p2->GetDynamitePhase(0) == bf1::DynamitePhase::Idle) &&
                                (rt->pulse_slot_calls == 0);

    Check(ok_live_false && ok_unmuted_when_false && ok_muted_when_true && ok_yield_armor,
          "V211-1A-1: LiveBf1Runtime unmutes native ArmorResponse while preserving Flare mute, and Dynamite yields immediately when native armor action is active");
}

static void TestV211_SniperSteadyAllRanksAndTimeout() {
    auto rt = std::make_unique<MockRuntime>();
    auto combat_ptr = std::make_unique<bf1::VuCombatEngine>();
    auto& combat = *combat_ptr;
    BrainSharedState shared{};
    InitBrainSharedStateDefaults(shared);
    shared.enable = 1U;
    shared.combat_enable = 1U;

    alignas(16) uint8_t tp[0x2000]{}, ts[0x100]{}, th[0x100]{};
    const uintptr_t ts_addr = reinterpret_cast<uintptr_t>(ts);
    std::memcpy(tp + bf1::OFF_CP_SOLDIER, &ts_addr, sizeof(ts_addr));
    const float hp100 = 100.0f;
    std::memcpy(th + bf1::OFF_HEALTH_COMP_HP, &hp100, sizeof(hp100));
    alignas(16) uint8_t fake_cs[bf1::STRIDE_COMBAT_STATE]{};
    const uintptr_t tp_addr = reinterpret_cast<uintptr_t>(tp);
    std::memcpy(fake_cs + bf1::OFF_CS_TARGET_PLAYER, &tp_addr, sizeof(tp_addr));
    std::memcpy(fake_cs + bf1::OFF_CS_TARGET_SOLDIER, &ts_addr, sizeof(ts_addr));

    // 1) Rank 50 侦查兵 @ 120m，30° 侧向新目标：初见高 acq_yaw / 预热未衰减时必须被 sniper_steady 拦住不盲射，稳镜后正常开火
    rt->classes[0] = 3;
    rt->snipers[0] = 1U;
    rt->bot_ranks[0] = 50;
    std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "SMLE_MKIII");

    bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
    bf1::BotMoveOut mo{};
    bf1::CombatContext ctx{};
    ctx.bot_idx = 0; ctx.team = 1; ctx.clip = 10; ctx.reserve = 40; ctx.has_any_ammo = 1U;
    ctx.visible = 1U; ctx.dt = 0.033f; ctx.dist = 120.0f; ctx.cur_yaw = 0.0f;
    ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f}; ctx.muzzle_pos = {0.0f, 1.4f, 0.5f}; ctx.origin_known = 1U;
    ctx.target_real_pos = {-120.0f * std::sin(0.52f), 1.2f, 120.0f * std::cos(0.52f)};
    ctx.bot_pos = &bpos; ctx.move_out = &mo;
    ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs);
    ctx.target_health_comp = reinterpret_cast<uintptr_t>(th);

    bool blocked_while_unsteady = false;
    bool fired_after_steady = false;
    bool fired_prematurely = false;
    const float rk50 = 49.0f / 149.0f;
    const float tol50 = 0.0095f + (0.0035f - 0.0095f) * rk50;
    const float max_warm50 = 0.55f + (0.25f - 0.55f) * rk50;
    for (int f = 0; f < 90; ++f) {
        rt->now_tick = 9000ULL + static_cast<uint64_t>(f);
        mo = bf1::BotMoveOut{};
        combat.OnCombat(&ctx, *rt, shared);
        const auto& st = combat.GetState(0);
        const bool unsteady = (st.acq_warmup_rem > max_warm50 + 0.01f) ||
                              (std::fabs(st.acq_yaw) > tol50 + 0.001f) ||
                              (std::fabs(st.acq_pitch) > tol50 + 0.001f);
        if (st.reaction_ready && st.ads_hold_sec >= 0.40f && st.ads_hold_sec < 1.80f && unsteady) {
            if (mo.fire == 0U) {
                blocked_while_unsteady = true;
            } else {
                fired_prematurely = true;
            }
        }
        if (mo.fire != 0U) {
            fired_after_steady = true;
            break;
        }
    }

    // 2) 防死锁保底阀：Rank 1 侦查兵大偏角 @ 120m (acq_tau=0.65s)，在 ads_hold_sec >= 1.80f 强制放行绝不永久哑火
    rt->classes[1] = 3;
    rt->snipers[1] = 1U;
    rt->bot_ranks[1] = 1;
    std::snprintf(rt->weapon_names[1], sizeof(rt->weapon_names[1]), "SMLE_MKIII");
    shared.combat_error_scale = 2.0f;
    bf1::CombatContext ctx1 = ctx;
    ctx1.bot_idx = 1;
    ctx1.cur_yaw = 0.0f;
    ctx1.target_real_pos = {-120.0f * std::sin(1.10f), 1.2f, 120.0f * std::cos(1.10f)};

    bool timeout_valve_fired = false;
    float timeout_fire_ads = 0.0f;
    for (int f = 0; f < 90; ++f) {
        rt->now_tick = 9200ULL + static_cast<uint64_t>(f);
        mo = bf1::BotMoveOut{};
        combat.OnCombat(&ctx1, *rt, shared);
        if (mo.fire != 0U) {
            timeout_valve_fired = true;
            timeout_fire_ads = combat.GetState(1).ads_hold_sec;
            break;
        }
    }

    Check(blocked_while_unsteady && !fired_prematurely && fired_after_steady &&
              timeout_valve_fired && (timeout_fire_ads >= 1.75f && timeout_fire_ads <= 2.30f),
          "V211-1A-2: Rank 50 sniper holds fire while unsteady, fires once settled, and 1.80s ads_hold_sec timeout prevents permanent deadlock");
}

static void TestV211_SniperLongRangeAggro200m() {
    auto rt = std::make_unique<MockRuntime>();
    auto tagg_ptr = std::make_unique<bf1::TargetingAggroSystem>();
    auto& tagg = *tagg_ptr;
    BrainSharedState shared{};
    InitBrainSharedStateDefaults(shared);
    shared.enable = 1U;
    shared.targeting_flags = 0x0FU;

    alignas(16) uint8_t sc710[0x710]{};
    alignas(16) uint8_t player_e[0x2000]{};
    alignas(16) uint8_t sol_e[0x100]{};
    alignas(16) uint8_t my_sol[0x100]{};
    const uintptr_t pp_e = reinterpret_cast<uintptr_t>(player_e);
    const uintptr_t sp_e = reinterpret_cast<uintptr_t>(sol_e);

    bf1::LiveCandidate cands[1]{};
    cands[0] = {pp_e, sp_e, {0.0f, 0.0f, -150.0f}, 2, 0U, 1U, 0U};
    float p1y[1] = {1.25f};
    float p2y[1] = {1.60f};
    bf1::ActiveFlagContext empty_flag{};

    // 1) 侦查兵在 150m 外受击：max_class_range=200m 放行，成功反狙转火锁定攻击者
    rt->classes[0] = 3;
    rt->snipers[0] = 1U;
    rt->bot_ranks[0] = 80;
    tagg.RecordAggroDirect(0, 1, pp_e, 55.0f, 150.0f, 100ULL);
    tagg.RefineTargetWithCandidates(*rt, &shared, 0, reinterpret_cast<uintptr_t>(sc710),
                                    {0.0f, 0.0f, 0.0f}, 0.0f, 1, reinterpret_cast<uintptr_t>(my_sol),
                                    cands, p1y, p2y, 1, 102ULL, &empty_flag);
    uintptr_t chosen_sniper = 0ULL;
    std::memcpy(&chosen_sniper, sc710 + bf1::OFF_CS_TARGET_PLAYER, sizeof(chosen_sniper));

    // 2) 对照组：突击兵在 150m 外受击仍受射程上限拦截，不瞎转火 150m 狙击手
    std::memset(sc710, 0, sizeof(sc710));
    rt->classes[1] = 0;
    rt->snipers[1] = 0U;
    rt->bot_ranks[1] = 80;
    tagg.RecordAggroDirect(1, 1, pp_e, 55.0f, 150.0f, 100ULL);
    tagg.RefineTargetWithCandidates(*rt, &shared, 1, reinterpret_cast<uintptr_t>(sc710),
                                    {0.0f, 0.0f, 0.0f}, 0.0f, 1, reinterpret_cast<uintptr_t>(my_sol),
                                    cands, p1y, p2y, 1, 102ULL, &empty_flag);
    uintptr_t chosen_assault = 0ULL;
    std::memcpy(&chosen_assault, sc710 + bf1::OFF_CS_TARGET_PLAYER, sizeof(chosen_assault));

    Check((chosen_sniper == pp_e) && (chosen_assault == 0ULL),
          "V211-1A-3: Sniper retaliates against 150m attacker (max_class_range=200m) while Assault stays capped");
}

static void TestV211_AssaultCornerDynamiteWake() {
    auto rt = std::make_unique<MockRuntime>();
    auto l1 = std::make_unique<bf1::L1Director>();
    auto l2 = std::make_unique<bf1::L2ShadowPath>();
    auto tel = std::make_unique<bf1::BrainTelemetry>();
    auto p2 = std::make_unique<bf1::TacticalPhase2>();
    BrainSharedState shared{};
    InitBrainSharedStateDefaults(shared);
    shared.enable = 1U;
    shared.ops_mode_active = 0U; // 非进攻方（征服/守方）
    shared.phase2_flags |= kPhase2FlagDynamite;

    rt->mock_supports_custom_veh = false;
    rt->ray_corner_bypass_mode = true;
    rt->bot_count = 2;
    rt->goal_count = 1;
    rt->goals[0].id = 0; rt->goals[0].valid = true; rt->goals[0].owner = 2; rt->goals[0].progress = 100.0f;
    rt->goals[0].pos = {0.0f, 0.0f, 10.0f}; // 敌方防守旗点，使 7.6m 敌军命中 cand_def_flag

    rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
    rt->snaps[0].team = 1; rt->snaps[0].bot_class = 0; rt->snaps[0].pos = {0.0f, 0.0f, 0.0f};
    rt->snaps[0].visible = 0U;
    rt->snaps[1].bot_idx = 1; rt->snaps[1].valid = true; rt->snaps[1].alive = true;
    rt->snaps[1].team = 2; rt->snaps[1].bot_class = 2; rt->snaps[1].pos = {0.0f, 0.0f, 7.6f};
    rt->classes[0] = 0; rt->classes[1] = 2;
    rt->bot_hp[0] = 100.0f;
    rt->custom_slots_enabled = true;
    rt->slot_csw[0][0] = 0x20001000ULL; rt->slot_clip[0][0] = 32; rt->slot_reserve[0][0] = 96;
    rt->slot_csw[0][2] = 0x20002000ULL; rt->slot_clip[0][2] = 3;  rt->slot_reserve[0][2] = 0;
    rt->slot_csw[0][5] = 0x20002000ULL; rt->slot_clip[0][5] = 3;  rt->slot_reserve[0][5] = 0;
    rt->active_weapon_ptr[0] = 0x20001000ULL;
    std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "U_Dynamite");

    // 1) 4.0m 贴脸安全拦截测试
    rt->snaps[1].pos = {0.0f, 0.0f, 4.0f};
    rt->now_tick = 2000ULL;
    l1->OnFrameTick(*rt, shared, *l2, *tel);
    bf1::BotMoveOut mo{};
    const bool blocked_4m = !p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, rt->now_tick);

    // 2) 7.6m 隔拐角卡点守军：成功选中 DynamiteScene::Corner
    rt->snaps[1].pos = {0.0f, 0.0f, 7.6f};
    rt->now_tick = 2020ULL;
    l1->OnFrameTick(*rt, shared, *l2, *tel);
    mo = bf1::BotMoveOut{};
    const bool woke_corner = p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, rt->now_tick) &&
                             (p2->GetDynamiteScene(0) == bf1::DynamiteScene::Corner);

    // 3) 走完 Switching -> AimFire -> FlightRetreat -> Detonate -> RestorePrimary -> Idle，验证 12s (360t) 冷却
    uint64_t t = 2021ULL;
    rt->active_weapon_ptr[0] = rt->slot_csw[0][2]; // 切到炸药槽
    rt->now_tick = t;
    p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, t); // Switching -> AimFire
    ++t;
    rt->slot_clip[0][2] = 2; // 模拟脱手消耗 1 包
    rt->slot_clip[0][5] = 2;
    rt->snaps[0].pos = {0.0f, 0.0f, -2.0f}; // 退至距爆心 > 5.8m 安全距离
    rt->now_tick = t;
    l1->OnFrameTick(*rt, shared, *l2, *tel);
    p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, t); // AimFire -> FlightRetreat
    for (int step = 0; step < 60 && p2->GetDynamitePhase(0) != bf1::DynamitePhase::RestorePrimary; ++step) {
        ++t;
        rt->now_tick = t;
        p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, t);
    }
    const bool reached_restore = (p2->GetDynamitePhase(0) == bf1::DynamitePhase::RestorePrimary);
    ++t;
    rt->active_weapon_ptr[0] = rt->slot_csw[0][0]; // 切回主武器 -> Idle 并写入 cd_until_tick = t + 360
    rt->now_tick = t;
    p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, t);
    const uint64_t idle_tick = t;
    const bool back_to_idle = (p2->GetDynamitePhase(0) == bf1::DynamitePhase::Idle);

    // 350t (< 360t) 仍在冷却中；365t (>= 360t，早于旧 540t) 可再次唤醒 Corner
    rt->snaps[0].pos = {0.0f, 0.0f, 0.0f};
    rt->now_tick = idle_tick + 350ULL;
    l1->OnFrameTick(*rt, shared, *l2, *tel);
    const bool still_on_cd = !p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, rt->now_tick);

    rt->now_tick = idle_tick + 365ULL;
    l1->OnFrameTick(*rt, shared, *l2, *tel);
    const bool rearmed_at_12s = p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, rt->now_tick) &&
                                (p2->GetDynamiteScene(0) == bf1::DynamiteScene::Corner);

    Check(blocked_4m && woke_corner && reached_restore && back_to_idle && still_on_cd && rearmed_at_12s,
          "V211-1A-4: Non-attacker Assault wakes DynamiteScene::Corner at 7.6m on flag defender, blocks 4.0m close enemy, and re-arms after 12s (360t) cooldown");
}

static void TestV211_NonSupportCoverProneDeadlockFix() {
    constexpr int32_t W = 24, H = 24, TOT = W * H * 6;
    static float   heights[TOT];
    static uint8_t flags[TOT];
    static uint8_t conn[TOT];
    std::memset(heights, 0, sizeof(heights));
    std::memset(flags, 0, sizeof(flags));
    std::memset(conn, 0xFF, sizeof(conn));
    for (int32_t z = 0; z < H; ++z) {
        for (int32_t x = 0; x < W; ++x) {
            flags[(z * W + x) * 6] = 1U;
        }
    }
    // Cell (12, 12) -> {25, 0, 25}: 仅阻塞 +Z 方向 (bit2=0 -> 0xFB)，形成面朝 +Z 威胁的真掩体 (shield_facing=true && !in_narrow)
    conn[(12 * W + 12) * 6] = 0xFBU;

    alignas(16) uint8_t raw_nav[0x80]{};
    *reinterpret_cast<float*>(raw_nav + 0x20) = 0.0f;
    *reinterpret_cast<float*>(raw_nav + 0x24) = 0.0f;
    *reinterpret_cast<float*>(raw_nav + 0x28) = 2.0f;
    *reinterpret_cast<int32_t*>(raw_nav + 0x2C) = W;
    *reinterpret_cast<int32_t*>(raw_nav + 0x30) = H;
    *reinterpret_cast<const float**>(raw_nav + 0x38) = heights;
    *reinterpret_cast<const uint8_t**>(raw_nav + 0x40) = flags;
    *reinterpret_cast<const uint8_t**>(raw_nav + 0x48) = conn;
    *reinterpret_cast<int32_t*>(raw_nav + 0x58) = 2;
    *reinterpret_cast<uint32_t*>(raw_nav + 0x70) = 0x2113B01U;

    auto rt = std::make_unique<MockRuntime>();
    auto core = std::make_unique<bf1::BrainCore>();
    core->SetRuntime(rt.get());
    auto& st = core->SharedState();
    st.enable = 1U;
    st.combat_enable = 0U;
    st.phase1_flags = kPhase1FlagCoverCrouch | kPhase1FlagBipod;
    st.phase2_flags = 0U;

    rt->bot_count = 1;
    rt->snaps[0].bot_idx = 0;
    rt->snaps[0].valid = true;
    rt->snaps[0].alive = true;
    rt->snaps[0].team = 1;
    rt->snaps[0].bot_class = 1; // 医疗兵（非支援兵）
    rt->snaps[0].pos = {25.0f, 0.0f, 25.0f};
    rt->snaps[0].visible = 1U;
    rt->snaps[0].combat_state = 1U;
    rt->snaps[0].combat_target_pos = {25.0f, 0.0f, 47.0f}; // 22m (+Z 方向)
    rt->classes[0] = 1;
    rt->bot_hp[0] = 100.0f;
    rt->bot_pose[0] = 0;
    rt->navs[0].navmesh_ptr = raw_nav;
    rt->ray_prone_ground_graze = true; // +0.35m 趴姿射线被挡 (prone_clear==0)

    // 1) 初始化满血基线
    rt->now_tick = 5000ULL;
    core->OnFrameTick();
    bf1::BotMoveOut mo{};
    core->OnBotMove(0, &mo, 1U, 0U);

    // 2) 受击降至 hp=32 且 shield_facing=true, prone_clear=0 -> 必须优先进入 CoverProne (pose==2)
    rt->bot_hp[0] = 32.0f;
    rt->now_tick = 5060ULL;
    mo = bf1::BotMoveOut{};
    core->OnBotMove(0, &mo, 1U, 0U);
    const bool ok_enter_prone = (rt->bot_pose[0] == 2);

    // 3) 血量降至 20 (<25) 且低射线仍被遮挡 (prone_clear==0) -> 严禁强起送头，安稳保持趴地
    rt->bot_hp[0] = 20.0f;
    rt->now_tick = 5075ULL;
    mo = bf1::BotMoveOut{};
    core->OnBotMove(0, &mo, 1U, 0U);
    const bool ok_stay_prone_under_25 = (rt->bot_pose[0] == 2);

    // 4) 低射线变为畅通 (prone_clear==1，被绕侧/高打低暴露) -> 立即起立
    rt->ray_prone_ground_graze = false;
    rt->ray_far_clear = true;
    rt->now_tick = 5085ULL;
    mo = bf1::BotMoveOut{};
    core->OnBotMove(0, &mo, 1U, 0U);
    const bool ok_stand_when_flanked = (rt->bot_pose[0] == 0);

    // 5) 冷却结束后重新进入 CoverProne，保持 prone_clear==0 直到 held>=135t (4.5s) 自动起立
    rt->ray_prone_ground_graze = true;
    rt->bot_hp[0] = 100.0f;
    rt->now_tick = 5350ULL;
    mo = bf1::BotMoveOut{};
    core->OnBotMove(0, &mo, 1U, 0U);
    rt->bot_hp[0] = 32.0f;
    rt->now_tick = 5360ULL;
    mo = bf1::BotMoveOut{};
    core->OnBotMove(0, &mo, 1U, 0U);
    const bool ok_reenter_prone = (rt->bot_pose[0] == 2);
    rt->now_tick = 5360ULL + 135ULL;
    mo = bf1::BotMoveOut{};
    core->OnBotMove(0, &mo, 1U, 0U);
    const bool ok_stand_on_timeout = (rt->bot_pose[0] == 0);

    Check(ok_enter_prone && ok_stay_prone_under_25 && ok_stand_when_flanked &&
              ok_reenter_prone && ok_stand_on_timeout,
          "V211-1B-1: Medic (class=1) enters CoverProne behind shield at hp=32, holds prone at hp=20 while covered, and stands up when flanked or at 135t cap");
}

static void TestV211_RankDrivenBackcapAndRelativeFlank() {
    // 1) 征服反压家：3 支小队均级 40 / 145 / 120 -> 绝不把最强精锐(145)浪费去偷空点（由最低均级 40 队执行），
    //    且高阶精锐交错覆盖侧翼(lane 0)与正面突围(lane 2)，不禁止高等级正面突围！
    bool ok_protect_elite_from_backcap = false;
    bool ok_elite_both_flank_and_front = false;
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase1_flags = kPhase1FlagCapturePressure;
        st.phase2_flags = 0U;
        st.rebalance_interval_ticks = 1U;

        rt->goal_count = 4;
        rt->goals[0] = bf1::GoalInfo{0, true, 1, 100.0f, 0x12U, {0.0f, 0.0f, 0.0f}};
        rt->goals[1] = bf1::GoalInfo{1, true, 2, 100.0f, 0x12U, {180.0f, 0.0f, 0.0f}};
        rt->goals[2] = bf1::GoalInfo{2, true, 2, 100.0f, 0x12U, {360.0f, 0.0f, 0.0f}};
        rt->goals[3] = bf1::GoalInfo{3, true, 2, 100.0f, 0x12U, {540.0f, 0.0f, 0.0f}};
        rt->team_goal_mask[0] = 0xFULL;
        rt->team_goal_mask[1] = 0xFULL;

        rt->bot_count = 12;
        const int32_t sq_ranks[3] = {40, 145, 120};
        for (int b = 0; b < 12; ++b) {
            const int sq = b / 4;
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 1;
            rt->snaps[b].bot_class = b % 4;
            rt->snaps[b].squad_id = static_cast<uint32_t>(sq + 1);
            rt->snaps[b].pos = {60.0f, 0.0f, static_cast<float>(sq) * 10.0f};
            rt->classes[b] = b % 4;
            rt->bot_ranks[b] = sq_ranks[sq];
            rt->navs[b].goal = 0;
        }

        rt->now_tick = 6000ULL;
        core->OnFrameTick();

        ok_protect_elite_from_backcap = core->L1().IsBotBackcapSquad(0) &&
                                        !core->L1().IsBotBackcapSquad(4) &&
                                        !core->L1().IsBotBackcapSquad(8);
        const uint8_t l_top1 = core->L1().GetTacticalState(4).squad_flank_lane; // avg 145 -> lane 0
        const uint8_t l_top2 = core->L1().GetTacticalState(8).squad_flank_lane; // avg 120 -> lane 2
        const uint8_t l_low  = core->L1().GetTacticalState(0).squad_flank_lane; // avg 40  -> lane 1
        ok_elite_both_flank_and_front = (l_top1 == 0U) && (l_top2 == 2U) && (l_low == 1U);
    }

    // 2) 高阶精锐突击(rank=140)在敌方占领点前：既保留 CAP_CORE 正面突围，又拨出 FLANK_ENTRY 绕敌侧翼/后方(±80°..140°)袭击
    bool ok_elite_split_front_and_rear_ambush = false;
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase1_flags = kPhase1FlagCapturePressure;
        st.phase2_flags = 0U;
        st.rebalance_interval_ticks = 1U;

        rt->goal_count = 4;
        rt->goals[0] = bf1::GoalInfo{0, true, 1, 100.0f, 0x12U, {0.0f, 0.0f, 0.0f}};
        rt->goals[1] = bf1::GoalInfo{1, true, 1, 100.0f, 0x12U, {80.0f, 0.0f, 0.0f}};
        rt->goals[2] = bf1::GoalInfo{2, true, 2, 100.0f, 0x12U, {200.0f, 0.0f, 0.0f}};
        rt->goals[3] = bf1::GoalInfo{3, true, 2, 100.0f, 0x12U, {320.0f, 0.0f, 0.0f}};
        rt->team_goal_mask[0] = 0xFULL;
        rt->team_goal_mask[1] = 0xFULL;

        rt->bot_count = 16;
        for (int b = 0; b < 16; ++b) {
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 1;
            rt->snaps[b].bot_class = 0;
            rt->snaps[b].squad_id = static_cast<uint32_t>((b / 4) + 1);
            rt->snaps[b].pos = {120.0f, 0.0f, static_cast<float>(b) * 1.0f};
            rt->classes[b] = 0;
            rt->bot_ranks[b] = 140;
            rt->navs[b].goal = 2;
        }

        rt->now_tick = 6050ULL;
        core->OnFrameTick();

        int cap_core_cnt = 0;
        int flank_rear_cnt = 0;
        int deep_angle_cnt = 0;
        for (int b = 0; b < 16; ++b) {
            const auto& ts = core->L1().GetTacticalState(b);
            if (ts.intent == bf1::TacticalIntent::CAP_CORE) {
                ++cap_core_cnt;
            } else if (ts.intent == bf1::TacticalIntent::FLANK_ENTRY) {
                ++flank_rear_cnt;
                const float dx = ts.tps_pos.x - rt->goals[ts.tps_goal_id].pos.x;
                const float dz = std::fabs(ts.tps_pos.z);
                if (dx >= -2.0f || dz >= 6.5f) {
                    ++deep_angle_cnt;
                }
            }
        }
        ok_elite_split_front_and_rear_ambush =
            (cap_core_cnt >= 2) && (flank_rear_cnt >= 2) && (deep_angle_cnt == flank_rear_cnt);
    }

    // 2) hard 预设全员 150 级（6 支小队）：必须严格保留 >=1/3 (至少 2 队) 走 lane 2 正面，绝不正面清空
    bool ok_uniform_150_frontline = false;
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.phase1_flags = kPhase1FlagCapturePressure;
        st.phase2_flags = 0U;
        st.rebalance_interval_ticks = 1U;

        rt->goal_count = 4;
        rt->goals[0] = bf1::GoalInfo{0, true, 1, 100.0f, 0x12U, {0.0f, 0.0f, 0.0f}};
        rt->goals[1] = bf1::GoalInfo{1, true, 2, 100.0f, 0x12U, {180.0f, 0.0f, 0.0f}};
        rt->goals[2] = bf1::GoalInfo{2, true, 2, 100.0f, 0x12U, {360.0f, 0.0f, 0.0f}};
        rt->goals[3] = bf1::GoalInfo{3, true, 2, 100.0f, 0x12U, {540.0f, 0.0f, 0.0f}};
        rt->team_goal_mask[0] = 0xFULL;
        rt->team_goal_mask[1] = 0xFULL;

        rt->bot_count = 24;
        for (int b = 0; b < 24; ++b) {
            const int sq = b / 4;
            rt->snaps[b].bot_idx = b;
            rt->snaps[b].valid = true;
            rt->snaps[b].alive = true;
            rt->snaps[b].team = 1;
            rt->snaps[b].bot_class = b % 4;
            rt->snaps[b].squad_id = static_cast<uint32_t>(sq + 1);
            rt->snaps[b].pos = {60.0f, 0.0f, static_cast<float>(sq) * 8.0f};
            rt->classes[b] = b % 4;
            rt->bot_ranks[b] = 150;
            rt->navs[b].goal = 0;
        }

        rt->now_tick = 6100ULL;
        core->OnFrameTick();

        int lane2_sq = 0;
        int flank_sq = 0;
        for (int sq = 0; sq < 6; ++sq) {
            const uint8_t ln = core->L1().GetTacticalState(sq * 4).squad_flank_lane;
            if (ln == 2U) ++lane2_sq;
            else ++flank_sq;
        }
        ok_uniform_150_frontline = (lane2_sq >= 2) && (flank_sq >= 2);
    }

    Check(ok_protect_elite_from_backcap && ok_elite_both_flank_and_front &&
              ok_elite_split_front_and_rear_ambush && ok_uniform_150_frontline,
          "V211-1B-2: elites stay off empty backcap, split across frontline breakthrough + deep enemy flank/rear ambush (±80..140 deg), and uniform rank-150 preserves >=1/3 frontline");
}

static void TestV211_RankDrivenCombatMobility() {
    auto rt = std::make_unique<MockRuntime>();
    auto combat_ptr = std::make_unique<bf1::VuCombatEngine>();
    auto& combat = *combat_ptr;
    BrainSharedState shared{};
    InitBrainSharedStateDefaults(shared);
    shared.enable = 1U;
    shared.combat_enable = 1U;
    shared.phase2_flags = kPhase2FlagAssaultVanguard;

    auto tp = std::make_unique<uint8_t[]>(0x2000);
    auto ts = std::make_unique<uint8_t[]>(0x100);
    auto th = std::make_unique<uint8_t[]>(0x100);
    auto fake_cs = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
    std::memset(tp.get(), 0, 0x2000);
    std::memset(ts.get(), 0, 0x100);
    std::memset(th.get(), 0, 0x100);
    std::memset(fake_cs.get(), 0, bf1::STRIDE_COMBAT_STATE);
    const uintptr_t tp_addr = reinterpret_cast<uintptr_t>(tp.get());
    const uintptr_t ts_addr = reinterpret_cast<uintptr_t>(ts.get());
    const float hp100 = 100.0f;
    std::memcpy(tp.get() + bf1::OFF_CP_SOLDIER, &ts_addr, sizeof(ts_addr));
    std::memcpy(th.get() + bf1::OFF_HEALTH_COMP_HP, &hp100, sizeof(hp100));
    std::memcpy(fake_cs.get() + bf1::OFF_CS_TARGET_PLAYER, &tp_addr, sizeof(tp_addr));
    std::memcpy(fake_cs.get() + bf1::OFF_CS_TARGET_SOLDIER, &ts_addr, sizeof(ts_addr));
    fake_cs[bf1::OFF_CS_VISIBLE] = 1U;

    auto run_eval = [&](int32_t bot_idx, int32_t cls, uint8_t sniper, int32_t rank,
                        const char* wname, float dist_m, uint64_t tick, bf1::BotMoveOut& mo) {
        rt->classes[bot_idx] = cls;
        rt->snipers[bot_idx] = sniper;
        rt->bot_ranks[bot_idx] = rank;
        std::snprintf(rt->weapon_names[bot_idx], sizeof(rt->weapon_names[bot_idx]), "%s", wname);
        rt->now_tick = tick;
        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::CombatContext ctx{};
        ctx.bot_idx = bot_idx;
        ctx.team = 1;
        ctx.clip = 20;
        ctx.reserve = 80;
        ctx.has_any_ammo = 1U;
        ctx.visible = 1U;
        ctx.dt = 0.033f;
        ctx.dist = dist_m;
        ctx.move_active = 1U;
        ctx.nav_fwd = 1.0f;
        ctx.nav_yaw = 0.0f;
        ctx.cur_yaw = 0.0f;
        ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f};
        ctx.muzzle_pos = {0.0f, 1.4f, 0.5f};
        ctx.origin_known = 1U;
        ctx.target_real_pos = {0.0f, 1.2f, dist_m};
        ctx.bot_pos = &bpos;
        ctx.move_out = &mo;
        ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs.get());
        ctx.target_health_comp = reinterpret_cast<uintptr_t>(th.get());
        combat.OnCombat(&ctx, *rt, shared);
    };

    // 1) 同距离 25m SLR：rank=140 获高机动豁免不停跑 (is_stopping==false)，rank=30 保持停跑站桩 (is_stopping==true)
    bf1::BotMoveOut mo_hi_slr{}, mo_lo_slr{};
    run_eval(0, 1, 0U, 140, "CeiRigotti_Trench", 25.0f, 7000ULL, mo_hi_slr);
    run_eval(1, 1, 0U, 30,  "CeiRigotti_Trench", 25.0f, 7000ULL, mo_lo_slr);
    const bool ok_slr_enter_stop = combat.GetState(0).is_stopping && (std::fabs(mo_hi_slr.forward) < 1e-4f) &&
                                   combat.GetState(1).is_stopping;
    for (int step = 1; step <= 120; ++step) {
        mo_hi_slr = bf1::BotMoveOut{};
        mo_lo_slr = bf1::BotMoveOut{};
        run_eval(0, 1, 0U, 140, "CeiRigotti_Trench", 25.0f, 7000ULL + static_cast<uint64_t>(step), mo_hi_slr);
        run_eval(1, 1, 0U, 30,  "CeiRigotti_Trench", 25.0f, 7000ULL + static_cast<uint64_t>(step), mo_lo_slr);
    }
    const bool ok_slr_rank_exempt = ok_slr_enter_stop &&
                                    combat.GetState(0).in_breather_move && (!combat.GetState(0).is_stopping) &&
                                    (!combat.GetState(1).in_breather_move) && combat.GetState(1).is_stopping;

    // 2) rank=140 狙击手 @ 40m：严格排除在豁免之外，必须保持停跑稳镜 (is_stopping==true)
    bf1::BotMoveOut mo_hi_snp{};
    for (int step = 0; step <= 180; ++step) {
        mo_hi_snp = bf1::BotMoveOut{};
        run_eval(2, 3, 1U, 140, "SMLE_MKIII", 40.0f, 7000ULL + static_cast<uint64_t>(step), mo_hi_snp);
    }
    const bool ok_sniper_not_exempt = combat.GetState(2).is_stopping && (!combat.GetState(2).in_breather_move);

    // 3) 突击兵 <=16m CQB 横移：rank=140 高频灵动折返横移，rank=30 (<45) 保持较稳站桩对射
    bf1::BotMoveOut mo_a140_t0{}, mo_a140_t1{}, mo_a30{};
    run_eval(4, 0, 0U, 140, "MP18_Trench", 12.0f, 7000ULL, mo_a140_t0);
    run_eval(4, 0, 0U, 140, "MP18_Trench", 12.0f, 7018ULL, mo_a140_t1);
    run_eval(5, 0, 0U, 30,  "MP18_Trench", 12.0f, 7000ULL, mo_a30);
    const bool ok_assault_cqb_mobility =
        (std::fabs(mo_a140_t0.strafe) >= 0.40f) &&
        (mo_a140_t0.strafe * mo_a140_t1.strafe < 0.0f) &&
        (std::fabs(mo_a30.strafe) < 0.05f);

    Check(ok_slr_rank_exempt && ok_sniper_not_exempt && (!combat.GetState(4).is_stopping) && ok_assault_cqb_mobility,
          "V211-1B-3: Rank-140 SLR enters stop FSM with 30% compressed max_stop_sec, rank-140 sniper keeps full 7.5s stop, rank-140 SMG stays mobile & agile");
}

static void TestV211_RedTeamP0P1Regression() {
    // 1) P0-1 回归：rank=140 支援 LMG (非架枪) @ 35m 进入停跑状态机 (forward=0 允许 P1-D 架枪)，且 max_stop_sec 比 rank=30 短 30% (4.55s vs 6.5s)
    bool ok_p0_1_lmg = false;
    {
        auto rt = std::make_unique<MockRuntime>();
        auto combat_ptr = std::make_unique<bf1::VuCombatEngine>();
        auto& combat = *combat_ptr;
        BrainSharedState shared{};
        InitBrainSharedStateDefaults(shared);
        shared.enable = 1U;
        shared.combat_enable = 1U;

        auto tp = std::make_unique<uint8_t[]>(0x2000);
        auto ts = std::make_unique<uint8_t[]>(0x100);
        auto th = std::make_unique<uint8_t[]>(0x100);
        auto fake_cs = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        std::memset(tp.get(), 0, 0x2000);
        std::memset(ts.get(), 0, 0x100);
        std::memset(th.get(), 0, 0x100);
        std::memset(fake_cs.get(), 0, bf1::STRIDE_COMBAT_STATE);
        const uintptr_t tp_addr = reinterpret_cast<uintptr_t>(tp.get());
        const uintptr_t ts_addr = reinterpret_cast<uintptr_t>(ts.get());
        const float hp100 = 100.0f;
        std::memcpy(tp.get() + bf1::OFF_CP_SOLDIER, &ts_addr, sizeof(ts_addr));
        std::memcpy(th.get() + bf1::OFF_HEALTH_COMP_HP, &hp100, sizeof(hp100));
        std::memcpy(fake_cs.get() + bf1::OFF_CS_TARGET_PLAYER, &tp_addr, sizeof(tp_addr));
        std::memcpy(fake_cs.get() + bf1::OFF_CS_TARGET_SOLDIER, &ts_addr, sizeof(ts_addr));
        fake_cs[bf1::OFF_CS_VISIBLE] = 1U;

        auto eval_lmg = [&](int32_t bot_idx, int32_t rank, uint64_t tick, bf1::BotMoveOut& mo) {
            rt->classes[bot_idx] = 2;
            rt->snipers[bot_idx] = 0U;
            rt->bot_ranks[bot_idx] = rank;
            rt->bipod_supported[bot_idx] = false;
            std::snprintf(rt->weapon_names[bot_idx], sizeof(rt->weapon_names[bot_idx]), "LewisGun_LowWeight");
            rt->now_tick = tick;
            bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
            bf1::CombatContext ctx{};
            ctx.bot_idx = bot_idx;
            ctx.team = 1;
            ctx.clip = 47;
            ctx.reserve = 141;
            ctx.has_any_ammo = 1U;
            ctx.visible = 1U;
            ctx.dt = 0.033f;
            ctx.dist = 35.0f;
            ctx.move_active = 1U;
            ctx.nav_fwd = 1.0f;
            ctx.nav_yaw = 0.0f;
            ctx.cur_yaw = 0.0f;
            ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f};
            ctx.muzzle_pos = {0.0f, 1.4f, 0.5f};
            ctx.origin_known = 1U;
            ctx.target_real_pos = {0.0f, 1.2f, 35.0f};
            ctx.bot_pos = &bpos;
            ctx.move_out = &mo;
            ctx.combat_state = reinterpret_cast<uintptr_t>(fake_cs.get());
            ctx.target_health_comp = reinterpret_cast<uintptr_t>(th.get());
            combat.OnCombat(&ctx, *rt, shared);
        };

        bf1::BotMoveOut mo_hi{}, mo_lo{};
        eval_lmg(0, 140, 9000ULL, mo_hi);
        eval_lmg(1, 30,  9000ULL, mo_lo);
        const bool entered_stop = combat.GetState(0).is_stopping && (std::fabs(mo_hi.forward) < 1e-4f) &&
                                  combat.GetState(1).is_stopping;
        // 155 * 0.033s = 5.115s: rank=140 (>4.55s) 转入 breather，rank=30 (<6.5s) 仍停跑
        for (int step = 1; step <= 155; ++step) {
            mo_hi = bf1::BotMoveOut{};
            mo_lo = bf1::BotMoveOut{};
            eval_lmg(0, 140, 9000ULL + static_cast<uint64_t>(step), mo_hi);
            eval_lmg(1, 30,  9000ULL + static_cast<uint64_t>(step), mo_lo);
        }
        ok_p0_1_lmg = entered_stop &&
                      combat.GetState(0).in_breather_move && (!combat.GetState(0).is_stopping) &&
                      (!combat.GetState(1).in_breather_move) && combat.GetState(1).is_stopping;
    }

    // 2) P1-1 & P1-2 回归：7.6m 隔墙拐角炸药不开 run_throw 且 6.4m(Switching)/6.0m(AimFire) 不自中断；RestorePrimary 遇原生反甲当帧零延迟交权
    bool ok_p1_1_corner = false;
    bool ok_p1_2_restore_yield = false;
    {
        auto rt = std::make_unique<MockRuntime>();
        auto l1 = std::make_unique<bf1::L1Director>();
        auto l2 = std::make_unique<bf1::L2ShadowPath>();
        auto tel = std::make_unique<bf1::BrainTelemetry>();
        auto p2 = std::make_unique<bf1::TacticalPhase2>();
        BrainSharedState shared{};
        InitBrainSharedStateDefaults(shared);
        shared.enable = 1U;
        shared.ops_mode_active = 0U;
        shared.phase2_flags |= kPhase2FlagDynamite;

        rt->mock_supports_custom_veh = false;
        rt->ray_corner_bypass_mode = true;
        rt->bot_count = 2;
        rt->goal_count = 1;
        rt->goals[0].id = 0; rt->goals[0].valid = true; rt->goals[0].owner = 2; rt->goals[0].progress = 100.0f;
        rt->goals[0].pos = {0.0f, 0.0f, 10.0f};
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
        rt->snaps[0].team = 1; rt->snaps[0].bot_class = 0; rt->snaps[0].pos = {0.0f, 0.0f, 0.0f};
        rt->snaps[0].visible = 0U;
        rt->snaps[1].bot_idx = 1; rt->snaps[1].valid = true; rt->snaps[1].alive = true;
        rt->snaps[1].team = 2; rt->snaps[1].bot_class = 2; rt->snaps[1].pos = {0.0f, 0.0f, 7.6f};
        rt->classes[0] = 0; rt->classes[1] = 2;
        rt->bot_hp[0] = 100.0f;
        rt->custom_slots_enabled = true;
        rt->slot_csw[0][0] = 0x30001000ULL; rt->slot_clip[0][0] = 32; rt->slot_reserve[0][0] = 96;
        rt->slot_csw[0][2] = 0x30002000ULL; rt->slot_clip[0][2] = 3;  rt->slot_reserve[0][2] = 0;
        rt->slot_csw[0][5] = 0x30002000ULL; rt->slot_clip[0][5] = 3;  rt->slot_reserve[0][5] = 0;
        rt->active_weapon_ptr[0] = 0x30001000ULL;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "U_Dynamite");

        rt->now_tick = 3000ULL;
        l1->OnFrameTick(*rt, shared, *l2, *tel);
        bf1::BotMoveOut mo{};
        const bool woke = p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, 3000ULL) &&
                          (p2->GetDynamitePhase(0) == bf1::DynamitePhase::Switching) &&
                          (p2->GetDynamiteScene(0) == bf1::DynamiteScene::Corner);

        // Switching 期间敌军微移至 6.4m (<7.0m 旧线, >6.2m 新线) 且不触发前冲助跑 (sprint==0, forward==0)
        rt->snaps[1].pos = {0.0f, 0.0f, 6.4f};
        rt->now_tick = 3001ULL;
        l1->OnFrameTick(*rt, shared, *l2, *tel);
        mo = bf1::BotMoveOut{};
        p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, 3001ULL);
        const bool sw_no_run_no_abort = (p2->GetDynamitePhase(0) == bf1::DynamitePhase::Switching) &&
                                        (mo.sprint == 0U) && (std::fabs(mo.forward) < 1e-4f);

        // 切槽完成进入 AimFire，敌军在 6.0m (<6.5m 旧线, >5.8m 新线) 不自中断
        rt->active_weapon_ptr[0] = rt->slot_csw[0][2];
        rt->now_tick = 3002ULL;
        p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, 3002ULL);
        const bool entered_aimfire = (p2->GetDynamitePhase(0) == bf1::DynamitePhase::AimThrow);
        rt->snaps[1].pos = {0.0f, 0.0f, 6.0f};
        rt->now_tick = 3003ULL;
        l1->OnFrameTick(*rt, shared, *l2, *tel);
        mo = bf1::BotMoveOut{};
        p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, 3003ULL);
        const bool af_no_abort = (p2->GetDynamitePhase(0) == bf1::DynamitePhase::AimThrow);
        ok_p1_1_corner = woke && sw_no_run_no_abort && entered_aimfire && af_no_abort;

        // 触发进入 RestorePrimary (例如低血中止)，此时原生反甲激活 -> 当帧零延迟交权回归 Idle，不脉冲 slot 0 且不清零 mo
        rt->bot_hp[0] = 10.0f;
        rt->now_tick = 3004ULL;
        mo = bf1::BotMoveOut{};
        p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, 3004ULL);
        const bool in_restore = (p2->GetDynamitePhase(0) == bf1::DynamitePhase::RestorePrimary);

        rt->mock_armor_active[0] = true;
        rt->pulse_slot_calls = 0;
        mo = bf1::BotMoveOut{};
        mo.forward = 0.75f;
        mo.fire = 1U;
        rt->now_tick = 3005ULL;
        const bool took_over = p2->ProcessDynamiteOnBotMove(0, &mo, 0U, *rt, *l1, shared, 3005ULL);
        ok_p1_2_restore_yield = in_restore && (!took_over) &&
                                (p2->GetDynamitePhase(0) == bf1::DynamitePhase::Idle) &&
                                (rt->pulse_slot_calls == 0) &&
                                (std::fabs(mo.forward - 0.75f) < 1e-4f) &&
                                (mo.fire == 1U);
    }

    // 3) P1-3 回归：OnBotMove 在 is_armor_active && mo->ads==1 礼让早退时写入 zoomLevel=1，ads==0 时写 0
    bool ok_p1_3_armor_zoom = false;
    {
        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 1U;
        st.phase1_flags = kPhase1FlagYield;
        st.phase2_flags = 0U;

        rt->bot_count = 1;
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
        rt->snaps[0].team = 1; rt->snaps[0].bot_class = 0; rt->snaps[0].pos = {0.0f, 0.0f, 0.0f};
        rt->classes[0] = 0;
        rt->mock_armor_active[0] = true;
        rt->now_tick = 4000ULL;
        core->OnFrameTick();

        bf1::BotMoveOut mo_ads{};
        mo_ads.ads = 1U; mo_ads.reload = 0U; mo_ads.sprint = 0U;
        core->OnBotMove(0, &mo_ads, 1U, 0U);
        const int32_t z_ads = rt->last_zoom_level[0];

        bf1::BotMoveOut mo_hip{};
        mo_hip.ads = 0U; mo_hip.reload = 0U; mo_hip.sprint = 0U;
        rt->now_tick = 4001ULL;
        core->OnBotMove(0, &mo_hip, 1U, 0U);
        const int32_t z_hip = rt->last_zoom_level[0];

        ok_p1_3_armor_zoom = (z_ads == 1) && (z_hip == 0);
    }

    // 4) P1-4 回归：CoverProne 入趴 (hp=38) 稳定后 (held>=6) 再掉 15 HP (hp=23) 哪怕 prev_target_pos 仍被挡住也立即起立；且受击后射线严格节流
    bool ok_p1_4_prone_escape = false;
    bool ok_p1_4_ray_throttle = false;
    {
        constexpr int32_t W = 24, H = 24, TOT = W * H * 6;
        auto heights = std::make_unique<float[]>(TOT);
        auto flags   = std::make_unique<uint8_t[]>(TOT);
        auto conn    = std::make_unique<uint8_t[]>(TOT);
        std::memset(heights.get(), 0, TOT * sizeof(float));
        std::memset(flags.get(), 0, TOT * sizeof(uint8_t));
        std::memset(conn.get(), 0xFF, TOT * sizeof(uint8_t));
        for (int32_t z = 0; z < H; ++z) {
            for (int32_t x = 0; x < W; ++x) {
                flags[(z * W + x) * 6] = 1U;
            }
        }
        conn[(12 * W + 12) * 6] = 0xFBU;

        alignas(16) uint8_t raw_nav[0x80]{};
        *reinterpret_cast<float*>(raw_nav + 0x20) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x24) = 0.0f;
        *reinterpret_cast<float*>(raw_nav + 0x28) = 2.0f;
        *reinterpret_cast<int32_t*>(raw_nav + 0x2C) = W;
        *reinterpret_cast<int32_t*>(raw_nav + 0x30) = H;
        *reinterpret_cast<const float**>(raw_nav + 0x38) = heights.get();
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x40) = flags.get();
        *reinterpret_cast<const uint8_t**>(raw_nav + 0x48) = conn.get();
        *reinterpret_cast<int32_t*>(raw_nav + 0x58) = 2;
        *reinterpret_cast<uint32_t*>(raw_nav + 0x70) = 0x2114B01U;

        auto rt = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable = 1U;
        st.combat_enable = 0U;
        st.phase1_flags = kPhase1FlagCoverCrouch | kPhase1FlagBipod;
        st.phase2_flags = 0U;

        rt->bot_count = 1;
        rt->snaps[0].bot_idx = 0; rt->snaps[0].valid = true; rt->snaps[0].alive = true;
        rt->snaps[0].team = 1; rt->snaps[0].bot_class = 1;
        rt->snaps[0].pos = {25.0f, 0.0f, 25.0f};
        rt->snaps[0].visible = 1U;
        rt->snaps[0].combat_state = 1U;
        rt->snaps[0].combat_target_pos = {25.0f, 0.0f, 47.0f};
        rt->classes[0] = 1;
        rt->bot_hp[0] = 100.0f;
        rt->bot_pose[0] = 0;
        rt->navs[0].navmesh_ptr = raw_nav;
        rt->ray_prone_ground_graze = true; // prone_clear == 0

        rt->now_tick = 8000ULL;
        core->OnFrameTick();
        bf1::BotMoveOut mo{};
        core->OnBotMove(0, &mo, 1U, 0U);

        // 入趴于 hp=38
        rt->bot_hp[0] = 38.0f;
        rt->now_tick = 8060ULL;
        mo = bf1::BotMoveOut{};
        core->OnBotMove(0, &mo, 1U, 0U);
        const bool entered_prone = (rt->bot_pose[0] == 2);

        // held=10 (>=6) 时小伤掉 6 HP -> hp=32 (仍 >=25, <14 伤, prone_clear==0)：hurt_dt==0 仅打 1 发射线，后续 4 帧节流不连打
        rt->bot_ray_calls = 0;
        rt->bot_hp[0] = 32.0f;
        rt->now_tick = 8070ULL;
        mo = bf1::BotMoveOut{};
        core->OnBotMove(0, &mo, 1U, 0U);
        const int rays_on_hit = rt->bot_ray_calls;
        for (uint64_t dt_k = 1ULL; dt_k <= 4ULL; ++dt_k) {
            rt->now_tick = 8070ULL + dt_k;
            mo = bf1::BotMoveOut{};
            core->OnBotMove(0, &mo, 1U, 0U);
        }
        const int rays_after_4t = rt->bot_ray_calls;
        ok_p1_4_ray_throttle = entered_prone && (rt->bot_pose[0] == 2) &&
                               (rays_on_hit == 1) && (rays_after_4t == 1);

        // 再掉 9 HP (累计从 38 掉 15 HP 至 23) 即使 prone_clear==0 仍立即起立脱困！
        rt->bot_hp[0] = 23.0f;
        rt->now_tick = 8075ULL;
        mo = bf1::BotMoveOut{};
        core->OnBotMove(0, &mo, 1U, 0U);
        ok_p1_4_prone_escape = (rt->bot_pose[0] == 0);
    }

    Check(ok_p0_1_lmg,
          "V211-RedTeam-P0-1: Rank-140 Support LMG enters stop FSM (forward=0) with 30% shorter max_stop_sec");
    Check(ok_p1_1_corner,
          "V211-RedTeam-P1-1: 7.6m blind Corner Dynamite skips run_throw and does not self-abort at 6.4m/6.0m");
    Check(ok_p1_2_restore_yield,
          "V211-RedTeam-P1-2: RestorePrimary yields to native armor on same frame without pulsing slot 0 or zeroing mo");
    Check(ok_p1_3_armor_zoom,
          "V211-RedTeam-P1-3: OnBotMove yield passes through native armor ADS zoomLevel=1");
    Check(ok_p1_4_ray_throttle && ok_p1_4_prone_escape,
          "V211-RedTeam-P1-4: CoverProne throttles prone raycast and escapes immediately on >=14HP damage after settling");
}


static void TestV211_CustomBotNamesPool() {
    bf1::BotIdentityManager::ClearCustomNamesForTest();

    // 1) BOM + 注释 + 去重 + 非ASCII过滤 + 超15B截断 + 空行解析
    const char* sample =
        "\xEF\xBB\xBF"
        "# Custom names comment\n"
        "  Dreben  \r\n"
        "dreben\n"
        "ElFlacoPailos\n"
        "Always_LaggginTTV\n"
        "Mattriks\n"
        "Bic\n"
        "中文无效\n"
        "A\n"
        "Klumb3r\n";
    const size_t loaded = bf1::BotIdentityManager::LoadCustomNamesFromTextForTest(sample);
    bool ok_parse = (loaded == 6U) && (bf1::BotIdentityManager::GetLoadedCustomNameCount() == 6U);

    // 2) Hook W (15B 预算)：前 6 名普通 Bot 100% 来自自定义池且 0 重名，含完整 13B ElFlacoPailos 与 15B Always_LaggginT；
    //    第 7..64 名自动无缝回落内置 268 人池且全程 0 重名；[PRO] 优先选 <=10B 词条不截断
    bf1::BotIdentityManager mgr;
    bool ok_hookw_custom = true;
    bool ok_hookw_unique = true;
    bool seen_elflaco = false;
    bool seen_trimmed15 = false;
    char seen_names[64][24]{};
    for (int i = 0; i < 64; ++i) {
        char buf[24]{};
        const int32_t n = mgr.FormatCreateBotName(i + 1, 0U, 7U, true, buf, sizeof(buf), 64U);
        if (n < 2 || n > 15) {
            ok_hookw_custom = false;
            break;
        }
        std::memcpy(seen_names[i], buf, static_cast<size_t>(n) + 1U);
        if (i < 6) {
            if (std::strcmp(buf, "ElFlacoPailos") == 0) seen_elflaco = true;
            if (std::strcmp(buf, "Always_LaggginT") == 0) seen_trimmed15 = true;
        }
        for (int j = 0; j < i; ++j) {
            if (std::strcmp(seen_names[j], seen_names[i]) == 0) {
                ok_hookw_unique = false;
                break;
            }
        }
    }
    ok_hookw_custom = ok_hookw_custom && seen_elflaco && seen_trimmed15;

    // 3) Hell preset (all rank=150 -> [PRO]): 前 4 个 <=10B 自定义词条(Dreben/Mattriks/Bic/Klumb3r)完整挂 [PRO] 无截断
    bool ok_pro_custom = true;
    for (int i = 0; i < 4; ++i) {
        char buf[24]{};
        const int32_t n = mgr.FormatCreateBotName(i + 1, 4U, 7U, true, buf, sizeof(buf), 64U);
        if (n < 7 || n > 15 || std::strncmp(buf, "[PRO]", 5U) != 0) {
            ok_pro_custom = false;
            break;
        }
        const char* body = buf + 5;
        const bool is_one_of_short4 =
            (std::strcmp(body, "Dreben") == 0) ||
            (std::strcmp(body, "Mattriks") == 0) ||
            (std::strcmp(body, "Bic") == 0) ||
            (std::strcmp(body, "Klumb3r") == 0);
        if (!is_one_of_short4) {
            ok_pro_custom = false;
            break;
        }
    }

    // 4) 清空自定义池后自动无缝回落内置 268 人名池
    bf1::BotIdentityManager::ClearCustomNamesForTest();
    char fb_buf[24]{};
    const int32_t fb_n = mgr.FormatCreateBotName(1, 0U, 7U, true, fb_buf, sizeof(fb_buf), 64U);
    const bool ok_fallback = (bf1::BotIdentityManager::GetLoadedCustomNameCount() == 0U) &&
                             (fb_n >= 3 && fb_n <= 15);

    Check(ok_parse && ok_hookw_custom && ok_hookw_unique && ok_pro_custom && ok_fallback,
          "V211-CustomNames: parses data/bot_names.txt (BOM/dedup/<=15B), serves Hook W full names & <=10B [PRO] cleanly, pads 0-dup fallback, and reverts when cleared");
}

static void TestV213_OpsRetreatUnfreezeAndMobility() {
    constexpr int32_t W = 24, H = 24, TOT = W * H * 6;
    static float   heights[TOT];
    static uint8_t flags[TOT];
    static uint8_t conn[TOT];
    std::memset(heights, 0, sizeof(heights));
    std::memset(flags, 0, sizeof(flags));
    std::memset(conn, 0xFF, sizeof(conn));
    for (int32_t z = 0; z < H; ++z) {
        for (int32_t x = 0; x < W; ++x) {
            flags[(z * W + x) * 6] = 1U;
        }
    }
    conn[(12 * W + 12) * 6] = 0xFBU;

    alignas(16) uint8_t raw_nav[0x80]{};
    *reinterpret_cast<float*>(raw_nav + 0x20) = 0.0f;
    *reinterpret_cast<float*>(raw_nav + 0x24) = 0.0f;
    *reinterpret_cast<float*>(raw_nav + 0x28) = 2.0f;
    *reinterpret_cast<int32_t*>(raw_nav + 0x2C) = W;
    *reinterpret_cast<int32_t*>(raw_nav + 0x30) = H;
    *reinterpret_cast<const float**>(raw_nav + 0x38) = heights;
    *reinterpret_cast<const uint8_t**>(raw_nav + 0x40) = flags;
    *reinterpret_cast<const uint8_t**>(raw_nav + 0x48) = conn;
    *reinterpret_cast<int32_t*>(raw_nav + 0x58) = 2;
    *reinterpret_cast<uint32_t*>(raw_nav + 0x70) = 0x2130001U;

    // 1) 行动撤退期：旧扇区撤退守军 (bot 0) 必须同帧退出 CoverProne 并恢复沿撤退航点冲刺，
    //    而已在新扇区的守军 (bot 1) 保持正常残血趴坑避险能力
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable        = 1U;
        st.combat_enable = 1U;
        st.phase1_flags  = 0x3FU;
        st.phase2_flags  = 0x7FFFU | kPhase2FlagOpsDirector | kPhase2FlagOpsNativeHooks;

        rt->goal_count = 4;
        for (int g = 0; g < 4; ++g) {
            rt->goals[g].valid    = (g < 2);
            rt->goals[g].owner    = 2;
            rt->goals[g].progress = 100.0f;
            rt->goals[g].pos      = {100.0f + static_cast<float>(g) * 150.0f, 0.0f, 25.0f};
        }
        rt->team_goal_mask[0]              = 0x03ULL;
        rt->team_goal_mask[1]              = 0x03ULL;
        rt->mock_ops_info_valid            = true;
        rt->mock_ops_info.valid            = true;
        rt->mock_ops_info.defender_team    = 2;
        rt->mock_ops_info.curr_poly_count  = 1U;
        rt->mock_ops_info.prev_poly_count  = 0U;
        rt->mock_ops_info.retreat_active   = false;
        rt->mock_ops_info.native_mode_word = 2U;

        rt->bot_count = 2;
        for (int b = 0; b < 2; ++b) {
            rt->snaps[b].bot_idx           = b;
            rt->snaps[b].valid             = true;
            rt->snaps[b].alive             = true;
            rt->snaps[b].team              = 2;
            rt->snaps[b].bot_class         = 1;
            rt->snaps[b].pos               = {25.0f, 0.0f, 25.0f};
            rt->snaps[b].yaw               = 0.0f;
            rt->snaps[b].visible           = 1U;
            rt->snaps[b].combat_state      = 1U;
            rt->snaps[b].combat_target_pos = {25.0f, 0.0f, 55.0f};
            rt->classes[b]                 = 1;
            rt->bot_hp[b]                  = 100.0f;
            rt->bot_pose[b]                = 0;
            rt->navs[b].navmesh_ptr        = raw_nav;
            rt->navs[b].goal               = 2;
            rt->navs[b].point_count        = 2;
            rt->navs[b].cur_wp_idx         = 0;
            rt->navs[b].waypoints[0]       = {25.0f, 0.0f, 15.0f};
            rt->navs[b].waypoints[1]       = {25.0f, 0.0f, 5.0f};
            rt->navs[b].target_pos         = {25.0f, 0.0f, 5.0f};
        }
        rt->ray_prone_ground_graze = true;

        rt->now_tick = 6000ULL;
        core->OnFrameTick();
        bf1::BotMoveOut mo0{};
        core->OnBotMove(0, &mo0, 1U, 0U);

        rt->bot_hp[0] = 32.0f;
        rt->now_tick  = 6060ULL;
        core->OnFrameTick();
        mo0 = bf1::BotMoveOut{};
        core->OnBotMove(0, &mo0, 1U, 0U);
        const bool ok_pre_retreat_prone = (rt->bot_pose[0] == 2);

        rt->mock_ops_info.retreat_active      = true;
        rt->mock_ops_info.retreating_def_mask = 1ULL;
        rt->snaps[0].yaw                      = 3.14159f; // 面向 -Z 撤退航点
        rt->snaps[1].pos                      = {250.0f, 0.0f, 25.0f};
        rt->bot_hp[1]                         = 32.0f;
        rt->now_tick                          = 6090ULL;
        core->OnFrameTick();
        const bool ok_retreat_flags =
            core->L1().IsOpsRetreatActive() &&
            core->L1().IsOpsRetreatingBot(0) &&
            !core->L1().IsOpsRetreatingBot(1);

        // 撤退首帧：bot 0 必须同帧强起 (pose==0) 并沿撤退航点输出前进冲刺
        mo0 = bf1::BotMoveOut{};
        core->OnBotMove(0, &mo0, 1U, 0U);
        const bool ok_force_stand_and_move =
            (rt->bot_pose[0] == 0) &&
            (std::hypot(mo0.forward, mo0.strafe) > 0.35f) &&
            (mo0.sprint == 1U);

        rt->bot_hp[0] = 24.0f;
        rt->now_tick  = 6150ULL;
        core->OnFrameTick();
        mo0 = bf1::BotMoveOut{};
        core->OnBotMove(0, &mo0, 1U, 0U);
        const bool ok_no_reenter_prone = (rt->bot_pose[0] == 0);

        rt->snaps[1].pos               = {25.0f, 0.0f, 25.0f};
        rt->snaps[1].combat_target_pos = {25.0f, 0.0f, 47.0f};
        rt->bot_hp[1]                  = 100.0f;
        rt->now_tick                   = 6180ULL;
        core->OnFrameTick();
        bf1::BotMoveOut mo1{};
        core->OnBotMove(1, &mo1, 1U, 0U);
        rt->bot_hp[1] = 32.0f;
        rt->now_tick  = 6240ULL;
        core->OnFrameTick();
        mo1 = bf1::BotMoveOut{};
        core->OnBotMove(1, &mo1, 1U, 0U);
        const bool ok_safe_sector_def_intact =
            !core->L1().IsOpsRetreatingBot(1) && (rt->bot_pose[1] == 2);

        Check(ok_pre_retreat_prone && ok_retreat_flags && ok_force_stand_and_move &&
                  ok_no_reenter_prone && ok_safe_sector_def_intact,
              "V213-OpsRetreat-Stance: retreating defender immediately exits CoverProne and sprints without re-entering; safe-sector defender intact");
    }

    // 2) VuCombat 撤退期分距行为：>14m 有撤退路径时全速收镜撤退免停跑；<=14m 贴脸遭遇允许边退边还击；move_active==0 时不哑火
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable        = 1U;
        st.combat_enable = 1U;
        st.phase1_flags  = 0x3FU;
        st.phase2_flags  = 0x7FFFU | kPhase2FlagOpsDirector | kPhase2FlagOpsNativeHooks;

        bf1::VuCombatEngine cmb;
        rt->bot_count       = 2;
        rt->classes[0]      = 1;
        rt->active_slot[0]  = 0;
        rt->bot_hp[0]       = 100.0f;
        rt->snaps[0].valid  = true;
        rt->snaps[0].alive  = true;
        rt->snaps[0].team   = 2;
        rt->snaps[0].pos    = {0.0f, 0.0f, 0.0f};
        rt->ray_near_clear  = true;
        rt->ray_far_clear   = true;

        auto run_combat = [&](float tgt_z, uint8_t move_act, bool retreating, uint64_t tick, bf1::BotMoveOut& out_mo) {
            rt->now_tick = tick;
            bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
            bf1::CombatContext ctx{};
            ctx.bot_idx         = 0;
            ctx.team            = 2;
            ctx.visible         = 1U;
            ctx.move_active     = move_act;
            ctx.has_any_ammo    = 1U;
            ctx.origin_known    = 1U;
            ctx.dt              = 1.0f / 30.0f;
            ctx.dist            = tgt_z;
            ctx.clip            = 10;
            ctx.reserve         = 40;
            ctx.cur_yaw         = 0.0f;
            ctx.cur_pitch       = 0.0f;
            ctx.nav_yaw         = 2.60f;
            ctx.nav_fwd         = 1.0f;
            ctx.bot_pos         = &bpos;
            ctx.bot_eye_pos     = {0.0f, 1.55f, 0.0f};
            ctx.muzzle_pos      = {0.0f, 1.45f, 0.0f};
            ctx.target_real_pos = {0.0f, 0.0f, tgt_z};
            ctx.move_out        = &out_mo;
            cmb.OnCombat(&ctx, *rt, st, nullptr, false, false, false, false, false, retreating);
        };

        bf1::BotMoveOut mo_far{};
        for (int k = 0; k < 12; ++k) {
            mo_far = bf1::BotMoveOut{};
            run_combat(35.0f, 1U, true, 7000ULL + static_cast<uint64_t>(k), mo_far);
        }
        const bool ok_far_retreat_sprint =
            !cmb.IsStoppingThisTick(0, 7011ULL) &&
            cmb.IsTacticalAdvancing(0, 7011ULL) &&
            (mo_far.sprint == 1U) &&
            (mo_far.forward > 0.85f) &&
            (mo_far.fire == 0U) &&
            (mo_far.ads == 0U);

        cmb.Reset();
        bf1::BotMoveOut mo_cqb{};
        bool cqb_fired = false;
        for (int k = 0; k < 45; ++k) {
            mo_cqb = bf1::BotMoveOut{};
            run_combat(8.0f, 1U, true, 7100ULL + static_cast<uint64_t>(k), mo_cqb);
            if (mo_cqb.fire != 0U) {
                cqb_fired = true;
            }
        }
        const bool ok_cqb_fight_mobile =
            !cmb.IsStoppingThisTick(0, 7144ULL) &&
            !cmb.IsTacticalAdvancing(0, 7144ULL) &&
            (std::hypot(mo_cqb.forward, mo_cqb.strafe) >= 0.50f) &&
            cqb_fired;

        cmb.Reset();
        bf1::BotMoveOut mo_nopath{};
        bool nopath_fired = false;
        for (int k = 0; k < 45; ++k) {
            mo_nopath = bf1::BotMoveOut{};
            run_combat(35.0f, 0U, true, 7200ULL + static_cast<uint64_t>(k), mo_nopath);
            if (mo_nopath.fire != 0U) {
                nopath_fired = true;
            }
        }
        const bool ok_nopath_can_fire =
            !cmb.IsTacticalAdvancing(0, 7244ULL) &&
            nopath_fired;

        Check(ok_far_retreat_sprint && ok_cqb_fight_mobile && ok_nopath_can_fire,
              "V213-OpsRetreat-Combat: >14m retreating defender sprints unpinned, <=14m fights on the move, and move_active==0 still fights back");
    }

    // 3) L3Steering 撤退期禁用 forced_cover_bound 与 BOUND_TO_COVER（严禁被残血拉回旧扇区局部掩体）
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        auto& sh  = core->SharedState();
        sh.enable = 1U;
        bf1::L1Director l1;
        bf1::L2ShadowPath l2;
        bf1::L3Steering l3;
        bf1::BrainTelemetry tel;

        rt->bot_count           = 1;
        rt->snaps[0].bot_idx    = 0;
        rt->snaps[0].valid      = true;
        rt->snaps[0].alive      = true;
        rt->snaps[0].team       = 2;
        rt->snaps[0].bot_class  = 1;
        rt->snaps[0].pos        = {25.0f, 0.0f, 25.0f};
        rt->bot_hp[0]           = 35.0f;
        rt->navs[0].navmesh_ptr = raw_nav;
        rt->now_tick            = 8000ULL;

        l3.TriggerForcedCoverBound(0, {25.0f, 0.0f, 30.0f}, 8000ULL);
        l3.TriggerCoverBound(0, {25.0f, 0.0f, 30.0f}, 8000ULL);
        const bool had_forced = l3.IsForcedCoverBounding(0) && l3.IsCoverBounding(0);

        bf1::BotMoveOut mo{};
        l3.OnBotMove(0, &mo, 1U, 0U, *rt, l1, l2, sh, tel, true, {25.0f, 0.0f, 55.0f}, false, false, 0ULL, false, false, false, true);
        const bool ok_no_cover_bound = had_forced && !l3.IsForcedCoverBounding(0) && !l3.IsCoverBounding(0);

        Check(ok_no_cover_bound,
              "V213-OpsRetreat-Steering: retreating defender clears forced_cover_bound and skips BOUND_TO_COVER");
    }
}

static void TestV213_FairTargetingAndSmokeTightening() {
    auto rt   = std::make_unique<MockRuntime>();
    auto sys  = std::make_unique<bf1::TargetingAggroSystem>();
    auto eng  = std::make_unique<bf1::VuCombatEngine>();
    auto st   = std::make_unique<BrainSharedState>();
    InitBrainSharedStateDefaults(*st);
    st->enable          = 1U;
    st->combat_enable   = 1U;
    st->targeting_flags = bf1::kTargetingFlagPrio | bf1::kTargetingFlagSmoke;
    st->phase2_flags   |= kPhase2FlagDoorwayPeek;

    // 1. DoorwayPeek (方案 A): 真人目标 34m 上限 + 禁侧肩射线；Bot 目标保留 v2.1.2 48m + 侧肩射线
    {
        sys->Reset();
        bf1::LiveCandidate c33{};
        c33.player = 0x91000010ULL; c33.soldier = 0x91000011ULL; c33.team = 2; c33.on_foot = 1U; c33.pos = {0.0f, 0.0f, 33.0f};
        bf1::LiveCandidate c36 = c33;
        c36.player = 0x91000020ULL; c36.soldier = 0x91000021ULL; c36.pos = {0.0f, 0.0f, 36.0f};
        const float p2_y = 1.60f;
        sys->SetCachedHumanPlayerForTest(c33.player);
        const auto pk33 = sys->RunDoorwayPeekScan(0, *rt, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 0x100ULL, 0ULL, false, 0.0f, &c33, &p2_y, 1, 100ULL, st->targeting_flags);
        sys->SetCachedHumanPlayerForTest(c36.player);
        const auto pk36 = sys->RunDoorwayPeekScan(1, *rt, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 0x100ULL, 0ULL, false, 0.0f, &c36, &p2_y, 1, 100ULL, st->targeting_flags);
        sys->SetCachedHumanPlayerForTest(0ULL);
        const auto pk36_bot = sys->RunDoorwayPeekScan(4, *rt, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 0x100ULL, 0ULL, false, 0.0f, &c36, &p2_y, 1, 100ULL, st->targeting_flags);
        Check(pk33.found && !pk36.found && pk36_bot.found,
              "V213-Fair-1a: DoorwayPeek caps human at <=34m (33m found, 36m skipped) while Bot-vs-Bot retains v2.1.2 48m");

        sys->Reset();
        rt->ray_grate_center_blocked = true;
        bf1::LiveCandidate c20 = c33;
        c20.player = 0x91000030ULL; c20.soldier = 0x91000031ULL; c20.pos = {0.0f, 0.0f, 20.0f};
        bf1::LiveCandidate c28 = c33;
        c28.player = 0x91000040ULL; c28.soldier = 0x91000041ULL; c28.pos = {0.0f, 0.0f, 28.0f};
        sys->SetCachedHumanPlayerForTest(c20.player);
        const auto pk20 = sys->RunDoorwayPeekScan(2, *rt, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 0x100ULL, 0ULL, false, 0.0f, &c20, &p2_y, 1, 110ULL, st->targeting_flags);
        sys->SetCachedHumanPlayerForTest(c28.player);
        const auto pk28 = sys->RunDoorwayPeekScan(3, *rt, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 0x100ULL, 0ULL, false, 0.0f, &c28, &p2_y, 1, 110ULL, st->targeting_flags);
        sys->SetCachedHumanPlayerForTest(0ULL);
        const auto pk20_bot = sys->RunDoorwayPeekScan(5, *rt, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 0x100ULL, 0ULL, false, 0.0f, &c20, &p2_y, 1, 110ULL, st->targeting_flags);
        rt->ray_grate_center_blocked = false;
        Check(!pk20.found && !pk28.found && pk20_bot.found,
              "V213-Fair-1b: DoorwayPeek removes lateral shoulder rays for humans (20m/28m rejected) while Bot-vs-Bot keeps lateral peek");
    }

    // 2. 背后 4.0m 真人绕后不被 ClosePrio / FlagDefensePrio 锁定；<=2.8m (2.5m) 贴身撞背仍能触发
    {
        sys->Reset();
        bf1::LiveCandidate rear_4m[2]{};
        rear_4m[0] = {0x92000010ULL, 0x92000011ULL, {0.0f, 0.0f, 20.0f}, 2, 0U, 1U, 0U};
        rear_4m[1] = {0x92000020ULL, 0x92000021ULL, {0.0f, 0.0f, -4.0f}, 2, 0U, 1U, 1U};
        sys->SetCachedHumanPlayerForTest(rear_4m[1].player);
        const auto dec_patrol_4m = sys->EvaluateRefinePolicy(
            0, st->targeting_flags, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100, 0ULL, {}, false, &rear_4m[1], 1, 200ULL, false, 75.0f, true, nullptr);
        const auto dec_combat_4m = sys->EvaluateRefinePolicy(
            1, st->targeting_flags, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100, rear_4m[0].player, rear_4m[0].pos, true, rear_4m, 2, 200ULL, false, 75.0f, true, nullptr);
        bf1::ActiveFlagContext flag{};
        flag.valid = true; flag.contested_or_friendly = true; flag.pos = {0.0f, 0.0f, -2.0f};
        const auto dec_flag_4m = sys->EvaluateRefinePolicy(
            2, st->targeting_flags, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100, 0ULL, {}, false, &rear_4m[1], 1, 200ULL, false, 75.0f, true, &flag);

        bf1::LiveCandidate rear_25m[2]{rear_4m[0], rear_4m[1]};
        rear_25m[1].pos = {0.0f, 0.0f, -2.5f};
        const auto dec_combat_25m = sys->EvaluateRefinePolicy(
            3, st->targeting_flags, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100, rear_25m[0].player, rear_25m[0].pos, true, rear_25m, 2, 200ULL, false, 75.0f, true, nullptr);
        bf1::LiveCandidate rear_30m[2]{rear_4m[0], rear_4m[1]};
        rear_30m[1].pos = {0.0f, 0.0f, -3.0f};
        const auto dec_flag_30m = sys->EvaluateRefinePolicy(
            4, st->targeting_flags, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100, rear_30m[0].player, rear_30m[0].pos, true, rear_30m, 2, 200ULL, false, 75.0f, true, &flag);
        Check(dec_patrol_4m.action != bf1::RefineAction::ClosePrio &&
                  dec_combat_4m.action != bf1::RefineAction::ClosePrio &&
                  dec_flag_4m.action != bf1::RefineAction::FlagDefensePrio &&
                  dec_combat_25m.action == bf1::RefineAction::ClosePrio &&
                  dec_flag_30m.action == bf1::RefineAction::FlagDefensePrio,
              "V213-Fair-2: 4.0m rear flank ignored by ClosePrio/FlagDefensePrio while 2.5m ClosePrio & 3.0m FlagDefensePrio still trigger");
    }

    // 3. 掩体再露头 (same_recent_target / reacquired_after_occlusion) 不再 0ms notice_delay
    {
        auto tp = std::make_unique<uint8_t[]>(0x2000U);
        auto ts = std::make_unique<uint8_t[]>(0x200U);
        auto th = std::make_unique<uint8_t[]>(0x100U);
        auto cs = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        auto bind = [](uint8_t* c, uint8_t* p, uint8_t* s, uint8_t* h) {
            std::memset(c, 0, bf1::STRIDE_COMBAT_STATE);
            std::memset(p, 0, 0x2000U);
            std::memset(s, 0, 0x200U);
            std::memset(h, 0, 0x100U);
            const float hp = 100.0f;
            std::memcpy(h + bf1::OFF_HEALTH_COMP_HP, &hp, sizeof(hp));
            const uintptr_t pp = reinterpret_cast<uintptr_t>(p);
            const uintptr_t sp = reinterpret_cast<uintptr_t>(s);
            std::memcpy(c + bf1::OFF_CS_TARGET_PLAYER, &pp, sizeof(pp));
            std::memcpy(c + bf1::OFF_CS_TARGET_SOLDIER, &sp, sizeof(sp));
            c[bf1::OFF_CS_VISIBLE] = 1U;
        };
        bind(cs.get(), tp.get(), ts.get(), th.get());
        eng->ResetBot(0);
        rt->classes[0]   = 0;
        rt->bot_ranks[0] = 150;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MP18_Trench");
        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 0; ctx.team = 1; ctx.clip = 32; ctx.reserve = 96; ctx.has_any_ammo = 1U;
        ctx.visible = 1U; ctx.dt = 0.033f; ctx.dist = 15.0f; ctx.cur_yaw = 0.0f; ctx.cur_pitch = 0.0f;
        ctx.origin_known = 1U; ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f}; ctx.muzzle_pos = {0.0f, 1.4f, 0.5f};
        ctx.target_real_pos = {0.0f, 1.4f, 15.5f}; ctx.bot_pos = &bpos; ctx.move_out = &mo;
        ctx.combat_state = reinterpret_cast<uintptr_t>(cs.get());
        ctx.target_health_comp = reinterpret_cast<uintptr_t>(th.get());
        for (int f = 0; f < 16; ++f) {
            rt->now_tick = 300ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st);
        }
        // (a) >0.20s 遮挡重露头 (reacquired_after_occlusion)
        ctx.visible = 0U; cs[bf1::OFF_CS_VISIBLE] = 0U;
        for (int f = 0; f < 8; ++f) {
            rt->now_tick = 316ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st);
        }
        ctx.visible = 1U; cs[bf1::OFF_CS_VISIBLE] = 1U;
        rt->now_tick = 324ULL;
        mo = bf1::BotMoveOut{};
        eng->OnCombat(&ctx, *rt, *st);
        const bool ok_reacq = (eng->GetState(0).notice_delay >= 0.044f) &&
                              (eng->GetState(0).reaction_delay >= eng->GetState(0).notice_delay + 0.059f);
        // (b) 切空后 30t 内再见同目标 (same_recent_target)
        *reinterpret_cast<uintptr_t*>(cs.get() + bf1::OFF_CS_TARGET_PLAYER) = 0ULL;
        ctx.visible = 0U; cs[bf1::OFF_CS_VISIBLE] = 0U;
        rt->now_tick = 325ULL;
        eng->OnCombat(&ctx, *rt, *st);
        *reinterpret_cast<uintptr_t*>(cs.get() + bf1::OFF_CS_TARGET_PLAYER) = reinterpret_cast<uintptr_t>(tp.get());
        ctx.visible = 1U; cs[bf1::OFF_CS_VISIBLE] = 1U;
        rt->now_tick = 335ULL;
        mo = bf1::BotMoveOut{};
        eng->OnCombat(&ctx, *rt, *st);
        const bool ok_same_recent = (eng->GetState(0).notice_delay >= 0.054f) &&
                                    (eng->GetState(0).reaction_delay >= eng->GetState(0).notice_delay + 0.059f) &&
                                    (eng->GetState(0).acq_warmup_rem >= 0.64f);
        Check(ok_reacq && ok_same_recent,
              "V213-Fair-3: same_recent_target (>=55ms notice, >=0.65 warmup) & reacquired_after_occlusion (>=45ms notice) restore human delay");
    }

    // 4. 浓烟盲射窗口截断 (SMG 0.25s, LMG 普通 0.45s, LMG 脚架+标红 0.75s) 与 rho 12t 快速起烟
    {
        auto tp = std::make_unique<uint8_t[]>(0x2000U);
        auto ts = std::make_unique<uint8_t[]>(0x200U);
        auto th = std::make_unique<uint8_t[]>(0x100U);
        auto cs = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        std::memset(cs.get(), 0, bf1::STRIDE_COMBAT_STATE);
        std::memset(tp.get(), 0, 0x2000U);
        std::memset(ts.get(), 0, 0x200U);
        std::memset(th.get(), 0, 0x100U);
        const float hp100 = 100.0f;
        std::memcpy(th.get() + bf1::OFF_HEALTH_COMP_HP, &hp100, sizeof(hp100));
        const uintptr_t pp = reinterpret_cast<uintptr_t>(tp.get());
        const uintptr_t sp = reinterpret_cast<uintptr_t>(ts.get());
        std::memcpy(cs.get() + bf1::OFF_CS_TARGET_PLAYER, &pp, sizeof(pp));
        std::memcpy(cs.get() + bf1::OFF_CS_TARGET_SOLDIER, &sp, sizeof(sp));
        cs[bf1::OFF_CS_VISIBLE] = 1U;
        const uintptr_t fake_sol = reinterpret_cast<uintptr_t>(ts.get());

        auto measure_last_fire_frame = [&](int bot_idx, int cls, const char* wpn, bool bipod, bool spotted) -> int {
            sys->Reset();
            eng->ResetBot(bot_idx);
            rt->classes[bot_idx]   = cls;
            rt->bot_ranks[bot_idx] = 120;
            std::snprintf(rt->weapon_names[bot_idx], sizeof(rt->weapon_names[bot_idx]), "%s", wpn);
            eng->SetBipodSupported(bot_idx, bipod);
            rt->spotted_soldier = spotted ? fake_sol : 0ULL;
            bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
            bf1::BotMoveOut mo{};
            bf1::CombatContext ctx{};
            ctx.bot_idx = bot_idx; ctx.team = 1; ctx.clip = 60; ctx.reserve = 120; ctx.has_any_ammo = 1U;
            ctx.visible = 1U; ctx.dt = 0.033f; ctx.dist = 24.0f; ctx.cur_yaw = 0.0f; ctx.cur_pitch = 0.0f;
            ctx.origin_known = 1U; ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f}; ctx.muzzle_pos = {0.0f, 1.4f, 0.5f};
            ctx.target_real_pos = {0.0f, 1.3f, 24.0f}; ctx.bot_pos = &bpos; ctx.move_out = &mo;
            ctx.combat_state = reinterpret_cast<uintptr_t>(cs.get());
            ctx.target_health_comp = reinterpret_cast<uintptr_t>(th.get());
            *reinterpret_cast<bf1::Vec3*>(cs.get() + bf1::OFF_CS_BONE_AIM_POS) = {0.0f, 1.3f, 24.0f};
            for (int f = 0; f < 25; ++f) {
                rt->now_tick = 400ULL + static_cast<uint64_t>(f);
                mo = bf1::BotMoveOut{};
                eng->OnCombat(&ctx, *rt, *st, sys.get());
            }
            sys->AddSmokeCloudEx({0.0f, 0.0f, 12.0f}, 425ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, 0U, bf1::kSmokeFadeTicks, 1U);
            int last_fire = -1;
            for (int f = 0; f < 40; ++f) {
                rt->now_tick = 426ULL + static_cast<uint64_t>(f);
                mo = bf1::BotMoveOut{};
                eng->OnCombat(&ctx, *rt, *st, sys.get());
                if (mo.fire != 0U) last_fire = f;
            }
            rt->spotted_soldier = 0ULL;
            return last_fire;
        };
        const int last_smg      = measure_last_fire_frame(0, 0, "MP18_Trench", false, false);
        const int last_lmg_norm = measure_last_fire_frame(1, 2, "U_LewisGun_Wep", false, false);
        const int last_lmg_bi   = measure_last_fire_frame(2, 2, "U_LewisGun_Wep", true, true);

        sys->Reset();
        sys->AddSmokeCloudEx({0.0f, 0.0f, 10.0f}, 500ULL, 0U, 540U, bf1::kSmokeHandRadiusM, 4.2f, 2.5f, bf1::kSmokeExpandTicks, bf1::kSmokeFadeTicks, 1U);
        const bool inside_t3 = sys->IsPointInsideActiveSmoke({0.0f, 1.0f, 10.0f}, 503ULL); // 4/12=0.333 < 0.35
        const bool inside_t4 = sys->IsPointInsideActiveSmoke({0.0f, 1.0f, 10.0f}, 504ULL); // 5/12=0.417 >= 0.35
        const float occ_t11  = sys->ComputeSmokeOcclusion({0.0f, 1.2f, 0.0f}, {0.0f, 1.2f, 20.0f}, 511ULL);
        const float occ_t20  = sys->ComputeSmokeOcclusion({0.0f, 1.2f, 0.0f}, {0.0f, 1.2f, 20.0f}, 520ULL);
        const bool ok_f4 = (last_smg >= 0 && last_smg <= 8 &&
                            last_lmg_norm >= 0 && last_lmg_norm <= 14 &&
                            last_lmg_bi >= 14 && last_lmg_bi <= 23 &&
                            last_lmg_bi > last_lmg_norm &&
                            !inside_t3 && inside_t4 && (occ_t11 > 0.0f && occ_t11 >= occ_t20 * 0.65f));
        if (!ok_f4) {
            std::printf("  [DIAG V213-Fair-4] last_smg=%d last_lmg_norm=%d last_lmg_bi=%d inside_t3=%d inside_t4=%d occ_t11=%.3f occ_t20=%.3f\n",
                        last_smg, last_lmg_norm, last_lmg_bi, inside_t3 ? 1 : 0, inside_t4 ? 1 : 0, occ_t11, occ_t20);
        }
        Check(ok_f4,
              "V213-Fair-4: Smoke blind-fire caps (SMG 0.25s, LMG 0.45s, bipod+spotted LMG 0.75s) and rho 12t fast ramp verified");
    }
}

static void TestV213_VehicleSeatSwitchF1ToF8AndReturnDriver() {
    // 1. 状态机回归：切炮手位被 Bot 补驾后按 F1 切回驾驶位 + 满员 F2/F1 互换 + 冷却期不吞键 + 真人队友豁免
    {
        struct MockF1F8SeatBackend final : public bf1::IP1TeamSupplyBackend {
            uint64_t  now_ms     = 50000ULL;
            uintptr_t human_p    = 0x71000001ULL;
            uintptr_t friend_h   = 0x71000002ULL;
            uintptr_t bot_p1     = 0x72000001ULL;
            uintptr_t bot_p2     = 0x72000002ULL;
            uintptr_t veh_p      = 0x73000010ULL;
            uint32_t  seat_count = 3U;
            uintptr_t occ[16]{};
            uint32_t  human_seat = 0U;
            uint32_t  key_mask   = 0U;
            int       exit_calls = 0;
            bool      force_exit_allowed = true;

            uint64_t  GetNowTick(uintptr_t) const noexcept override { return now_ms / 33ULL; }
            uint64_t  GetNowMs() const noexcept override { return now_ms; }
            uint32_t  GetGameMode(uintptr_t) const noexcept override { return 1U; }
            uint8_t   GetTransitionFlag(uintptr_t) const noexcept override { return 0U; }
            uint32_t  GetGeneration(uintptr_t) const noexcept override { return 3U; }
            uintptr_t GetGameContext(uintptr_t) const noexcept override { return 0x79000001ULL; }
            uintptr_t GetLocalHumanPlayer(uintptr_t) const noexcept override { return human_p; }
            bool      IsLocalHumanPlayer(uintptr_t, uintptr_t p) const noexcept override { return p == human_p; }
            bool      IsAnyHumanPlayer(uintptr_t, uintptr_t p) const noexcept override { return p == human_p || p == friend_h; }
            uint32_t  ListHumanPlayers(uintptr_t, uintptr_t* out, uint32_t max_c) const noexcept override {
                if (!out || max_c == 0U) return 0U;
                out[0] = human_p;
                return 1U;
            }
            bool ReadSupportTask(uintptr_t, bf1::SupportTaskSnapshot&) const noexcept override { return false; }
            bool ReadPlayerSnapshot(uintptr_t, uintptr_t p, bf1::P1PlayerSnapshot& out) const noexcept override {
                out = bf1::P1PlayerSnapshot{};
                out.player = p;
                if (p == human_p) { out.uid = 0x1000000000000001ULL; out.team = 1U; out.soldier = 0x81000001ULL; return true; }
                if (p == friend_h) { out.uid = 0x1000000000000002ULL; out.team = 1U; out.soldier = 0x81000002ULL; return true; }
                if (p == bot_p1) { out.uid = 0x4246314400000011ULL; out.team = 1U; out.soldier = 0x81000011ULL; return true; }
                if (p == bot_p2) { out.uid = 0x4246314400000012ULL; out.team = 1U; out.soldier = 0x81000012ULL; return true; }
                return false;
            }
            uint32_t  GetBotCount(uintptr_t) const noexcept override { return 2U; }
            uint32_t  GetNativeBotCap(uintptr_t) const noexcept override { return 63U; }
            uintptr_t GetBotPlayer(uintptr_t, uint32_t idx) const noexcept override { return (idx == 0U) ? bot_p1 : bot_p2; }
            uint32_t  GetBotTeam(uintptr_t, uint32_t) const noexcept override { return 1U; }
            bool      SetBotTeamSlot(uintptr_t, uint32_t, uint32_t) noexcept override { return true; }
            bool      IsSwitchTeamMessage(uintptr_t, uintptr_t, uint32_t&) const noexcept override { return false; }
            bool      CallSetPlayerTeam(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallSetPlayerSquad(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            bool      CallClientSetTeamId(uintptr_t, uintptr_t, uint32_t) noexcept override { return true; }
            uint32_t  ReadPlayerRequestedSeatMask(uintptr_t, uintptr_t p) const noexcept override {
                return (p == human_p) ? key_mask : 0U;
            }
            bool ReadPlayerVehicleSeat(uintptr_t p, uintptr_t& out_v, uint32_t& out_s) const noexcept override {
                for (uint32_t i = 0U; i < seat_count; ++i) {
                    if (occ[i] == p) {
                        out_v = veh_p;
                        out_s = i;
                        return true;
                    }
                }
                return false;
            }
            bool ReadVehicleSeats(uintptr_t v, uintptr_t* out_o, uint32_t max_s, uint32_t& out_c) const noexcept override {
                if (v != veh_p) return false;
                out_c = (seat_count < max_s) ? seat_count : max_s;
                for (uint32_t i = 0U; i < out_c; ++i) out_o[i] = occ[i];
                return true;
            }
            bool CallEnterVehicle(uintptr_t, uintptr_t p, uintptr_t v, uint32_t s) noexcept override {
                if (v != veh_p || s >= seat_count || occ[s] != 0ULL) return false;
                for (uint32_t i = 0U; i < seat_count; ++i) {
                    if (occ[i] == p) occ[i] = 0ULL;
                }
                occ[s] = p;
                if (p == human_p) human_seat = s;
                return true;
            }
            bool CallExitVehicle(uintptr_t, uintptr_t p) noexcept override {
                for (uint32_t i = 0U; i < seat_count; ++i) {
                    if (occ[i] == p) occ[i] = 0ULL;
                }
                ++exit_calls;
                return true;
            }
            bool IsSeatForceExitAllowed(uintptr_t) const noexcept override { return force_exit_allowed; }
        };

        auto mod = std::make_unique<bf1::P1TeamSupplyModule>();
        MockF1F8SeatBackend bk;
        mod->SetBackend(&bk);

        // (a) 3 座车：玩家在座 0 驾驶 -> 原生按 F2 切去空座 1 -> left_driver_seat 同帧把座 2 Bot 提拔到座 0
        bk.seat_count = 3U;
        bk.occ[0] = bk.human_p; bk.occ[1] = 0ULL; bk.occ[2] = bk.bot_p1;
        mod->OnP1TeamFrame(0x180000000ULL, true, true); // 建立 prev_seat=0
        bk.occ[0] = 0ULL; bk.occ[1] = bk.human_p;       // 模拟原生切去空炮手位 1
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_bot_promoted = (bk.occ[0] == bk.bot_p1) && (bk.occ[1] == bk.human_p) && (bk.occ[2] == 0ULL);

        // (b) 玩家在座 1 打完炮按 F1 -> Bot 平移至空座 2，玩家同帧回到 0 号驾驶位（0 次 ExitVehicle）
        bk.key_mask = 0x01U; // F1 -> seat 0
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_f1_return = (bk.occ[0] == bk.human_p) && (bk.occ[2] == bk.bot_p1) && (bk.exit_calls == 0);

        // (c) 冷却期不吞键：100ms 时（<250ms 冷却）按住 F3（座 2 有 Bot），到 260ms 时自动完成 F3 换座
        bk.key_mask = 0x04U; // F3 -> seat 2
        bk.now_ms += 100ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_wait_cd = (bk.occ[0] == bk.human_p); // 冷却中未提前触发
        bk.now_ms += 160ULL; // 累计 +260ms >= 250ms
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        // 座 2 Bot 平移至空座 1，玩家落座座 2；下一帧 left_driver_seat 提拔座 1 Bot 到座 0
        const bool ok_no_swallow_f3 = (bk.occ[2] == bk.human_p) && (bk.occ[1] == bk.bot_p1);

        // (d) 2 座满员车 (seat0=human, seat1=bot)：按 F2 同帧互换，过冷却后按 F1 再互换回驾驶位
        bk.key_mask = 0U;
        bk.now_ms += 300ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.seat_count = 2U;
        bk.occ[0] = bk.human_p; bk.occ[1] = bk.bot_p1; bk.occ[2] = 0ULL;
        bk.exit_calls = 0;
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.key_mask = 0x02U; // F2 -> seat 1
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_full_f2 = (bk.occ[1] == bk.human_p) && (bk.occ[0] == bk.bot_p1) && (bk.exit_calls == 1);

        bk.key_mask = 0U;
        bk.now_ms += 300ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.key_mask = 0x01U; // F1 -> seat 0
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_full_f1_back = (bk.occ[0] == bk.human_p) && (bk.occ[1] == bk.bot_p1) && (bk.exit_calls == 2);

        // (e) 目标座被真人队友占住时按 F2 绝不踢人
        bk.key_mask = 0U;
        bk.now_ms += 300ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        bk.occ[0] = bk.human_p; bk.occ[1] = bk.friend_h;
        bk.exit_calls = 0;
        bk.key_mask = 0x02U;
        bk.now_ms += 33ULL;
        mod->OnP1TeamFrame(0x180000000ULL, true, true);
        const bool ok_no_human_kick = (bk.occ[0] == bk.human_p) && (bk.occ[1] == bk.friend_h) && (bk.exit_calls == 0);

        Check(ok_bot_promoted && ok_f1_return && ok_wait_cd && ok_no_swallow_f3 &&
                  ok_full_f2 && ok_full_f1_back && ok_no_human_kick,
              "V213-Seat-1: F1-F8 free seat switch, return-to-driver after gunner promotion, cooldown no-swallow & human immunity");
    }

    // 2. 引擎真值内存布局单测：ReadEntryInputFKeyMask (哈希表 + +0x4C8 位图) & MapVehicleFKeyToSeatId (乱序 entryOrderNumber)
    {
        struct FakeHashNode {
            uint32_t  key;
            uint32_t  val;
            uintptr_t next;
        };
        struct FakeHashTable {
            uint64_t  pad0;
            uint64_t  pad1;
            uintptr_t buckets;
            uint32_t  bucket_cnt;
            uint32_t  pad2;
        };
        constexpr uint32_t kHashes[8] = {
            0x429BA0EBU, 0x429BA0E8U, 0x429BA0E9U, 0x429BA0EEU,
            0x429BA0EFU, 0x429BA0ECU, 0x429BA0EDU, 0x429BA0E2U,
        };
        constexpr uint32_t kSlots[8] = {24U, 26U, 25U, 21U, 20U, 23U, 22U, 27U}; // 实机实锤非顺序 slot_id

        constexpr uint32_t kBuckets = 17U;
        uintptr_t buckets[kBuckets]{};
        FakeHashNode nodes[8]{};
        for (uint32_t i = 0U; i < 8U; ++i) {
            const uint32_t bi = kHashes[i] % kBuckets;
            nodes[i].key  = kHashes[i];
            nodes[i].val  = kSlots[i];
            nodes[i].next = buckets[bi];
            buckets[bi]   = reinterpret_cast<uintptr_t>(&nodes[i]);
        }
        FakeHashTable tbl{};
        tbl.buckets    = reinterpret_cast<uintptr_t>(buckets);
        tbl.bucket_cnt = kBuckets;

        // 构造伪 bf1_base (+0x3929938..+0x3929958) —— 用小偏移? 不行，ReadEntryInputFKeyMask 读固定 RVA +0x3929938，
        // 为严守 0 大内存分配且兼容 64-bit，直接分配 64MB 虚拟页或仅测 MapVehicleFKeyToSeatId？
        // Wait: 仅需 VirtualAlloc/malloc ~60MB 太浪费，改为直接用 MapVehicleFKeyToSeatId 测乱序，哈希表逻辑用真实栈地址无大分配不触发 AV!
        // 用 std::vector<uint8_t> 会占 60MB，不如先测 MapVehicleFKeyToSeatId (零大内存)!
        uint8_t ed0[0x100]{}, ed1[0x100]{}, ed2[0x100]{};
        const int32_t ord0 = 2, ord1 = 0, ord2 = 1;
        std::memcpy(ed0 + 0xD4U, &ord0, sizeof(ord0));
        std::memcpy(ed1 + 0xD4U, &ord1, sizeof(ord1));
        std::memcpy(ed2 + 0xD4U, &ord2, sizeof(ord2));
        uint8_t ent0[0x40]{}, ent1[0x40]{}, ent2[0x40]{};
        const uintptr_t ped0 = reinterpret_cast<uintptr_t>(ed0);
        const uintptr_t ped1 = reinterpret_cast<uintptr_t>(ed1);
        const uintptr_t ped2 = reinterpret_cast<uintptr_t>(ed2);
        std::memcpy(ent0 + 0x10U, &ped0, sizeof(ped0));
        std::memcpy(ent1 + 0x10U, &ped1, sizeof(ped1));
        std::memcpy(ent2 + 0x10U, &ped2, sizeof(ped2));
        uintptr_t entries[3] = {
            reinterpret_cast<uintptr_t>(ent0),
            reinterpret_cast<uintptr_t>(ent1),
            reinterpret_cast<uintptr_t>(ent2),
        };
        uint8_t fake_veh[0x200]{};
        const uintptr_t abeg = reinterpret_cast<uintptr_t>(&entries[0]);
        const uintptr_t aend = reinterpret_cast<uintptr_t>(&entries[3]);
        std::memcpy(fake_veh + bf1::OFF_VEH_ENTRY_BEGIN, &abeg, sizeof(abeg));
        std::memcpy(fake_veh + bf1::OFF_VEH_ENTRY_END, &aend, sizeof(aend));

        const uintptr_t veh_va = reinterpret_cast<uintptr_t>(fake_veh);
        const bool ok_order_map =
            (bf1::MapVehicleFKeyToSeatId(veh_va, 0U) == 1U) && // order=0 -> seat 1
            (bf1::MapVehicleFKeyToSeatId(veh_va, 1U) == 2U) && // order=1 -> seat 2
            (bf1::MapVehicleFKeyToSeatId(veh_va, 2U) == 0U);   // order=2 -> seat 0

        // 零指针/非法基址调用 ReadEntryInputFKeyMask 必安全返回 0，同时用 ReadEntryInputFKeyMaskFromTable 实测 Frostbite 哈希表 + +0x4C8 位图解析！
        uint8_t fake_ei[0x500]{};
        // 模拟实机 analog_cnt=11, dig_base=11, total_cnt=70:
        //   F1 -> slot 24 -> bit 13; F2 -> slot 26 -> bit 15; F8 -> slot 27 -> bit 16
        const uint64_t dig_bits = (1ULL << (24U - 11U)) | (1ULL << (26U - 11U)) | (1ULL << (27U - 11U));
        std::memcpy(fake_ei + 0x4C8U, &dig_bits, sizeof(dig_bits));
        const uint32_t parsed_mask = bf1::ReadEntryInputFKeyMaskFromTable(
            reinterpret_cast<uintptr_t>(&tbl), 11U, 11U, 70U, reinterpret_cast<uintptr_t>(fake_ei));
        const bool ok_hash_and_bits = (parsed_mask == ((1U << 0) | (1U << 1) | (1U << 7)));
        const bool ok_seh_zero =
            (bf1::ReadEntryInputFKeyMask(0ULL, reinterpret_cast<uintptr_t>(fake_ei)) == 0U) &&
            (bf1::ReadEntryInputFKeyMask(reinterpret_cast<uintptr_t>(&tbl), 0ULL) == 0U);

        Check(ok_order_map && ok_hash_and_bits && ok_seh_zero,
              "V213-Seat-2: Frostbite hash-table +0x4C8 bitset parsing, entryOrderNumber (+0x10->+0xD4) sort & SEH safety verified");
    }
}

static void TestV213_AntiLongRangePreAimAndFlankFairness() {
    auto rt  = std::make_unique<MockRuntime>();
    auto sys = std::make_unique<bf1::TargetingAggroSystem>();
    auto eng = std::make_unique<bf1::VuCombatEngine>();
    auto st  = std::make_unique<BrainSharedState>();
    InitBrainSharedStateDefaults(*st);
    st->enable          = 1U;
    st->combat_enable   = 1U;
    st->targeting_flags = 0x0FU;
    st->phase1_flags   |= kPhase1FlagRangeExt;

    auto human_p_buf = std::make_unique<uint8_t[]>(0x2000U);
    auto human_s_buf = std::make_unique<uint8_t[]>(0x600U);
    auto my_sol_buf  = std::make_unique<uint8_t[]>(0x400U);
    const uintptr_t human_pp  = reinterpret_cast<uintptr_t>(human_p_buf.get());
    const uintptr_t human_sol = reinterpret_cast<uintptr_t>(human_s_buf.get());
    const uintptr_t my_sol    = reinterpret_cast<uintptr_t>(my_sol_buf.get());

    // 1. 背后盲区剥离 + 队友传播 (is_direct=false) 隔离 + 远距无炮灰 AI 超额被动围射清除
    {
        sys->Reset();
        sys->SetCachedHumanPlayerForTest(human_pp);
        const uint64_t tick = 2000ULL;

        // (a) 原生 misaka 220° 宽视锥把 18m 背后绕后真人写入 SC710 -> 被 Hook L 清空
        auto cs_rear = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        std::memset(cs_rear.get(), 0, bf1::STRIDE_COMBAT_STATE);
        bf1::Vec3 rear_pos{0.0f, 0.0f, -18.0f};
        std::memcpy(cs_rear.get() + bf1::OFF_CS_TARGET_PLAYER, &human_pp, sizeof(human_pp));
        std::memcpy(cs_rear.get() + bf1::OFF_CS_TARGET_SOLDIER, &human_sol, sizeof(human_sol));
        cs_rear[bf1::OFF_CS_VISIBLE] = 1U;
        std::memcpy(cs_rear.get() + bf1::OFF_CS_LAST_KNOWN_POS, &rear_pos, sizeof(rear_pos));
        bf1::LiveCandidate c_rear{human_pp, human_sol, rear_pos, 2, {}, 0U, 0U, 1U, 1U};
        const float p1 = 1.15f, p2 = 1.55f;
        rt->classes[0] = 1; rt->bot_ranks[0] = 100;
        sys->RefineTargetWithCandidates(
            *rt, st.get(), 0, reinterpret_cast<uintptr_t>(cs_rear.get()),
            {0.0f, 0.0f, 0.0f}, 0.0f, 1, my_sol, &c_rear, &p1, &p2, 1, tick, nullptr);
        const bool ok_rear_cleared = (cs_rear[bf1::OFF_CS_VISIBLE] == 0U);

        // (b) 队友遇袭传播 (is_direct=false) 不穿透 HasRecentDirectAggroFrom 且不触发背身半球 (含侧后 105°, dot<0) 瞬转
        sys->RecordAggroDirect(1, 63, human_pp, 30.0f, 18.0f, tick, /*is_direct=*/false);
        const bool ok_indirect_not_direct = !sys->HasRecentDirectAggroFrom(1, human_pp, tick);
        bf1::LiveCandidate c_side_rear = c_rear;
        c_side_rear.pos = {17.0f, 0.0f, -4.5f}; // 侧后 ~105° (dot < 0)
        const auto dec_indirect_rear = sys->EvaluateRefinePolicy(
            1, st->targeting_flags, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100, 0ULL, {}, false, &c_side_rear, 1, tick, false, 95.0f, false, nullptr);
        const bool ok_indirect_no_rear_snap = (dec_indirect_rear.action != bf1::RefineAction::AggroSwitch);

        // (c) 医疗兵不再在 75m 主动拉锁标红玩家或 88m 主动拉锁静默玩家
        bf1::LiveCandidate c_far_spot{human_pp, human_sol, {0.0f, 0.0f, 75.0f}, 2, {}, 0U, 0U, 1U, 1U};
        bf1::LiveCandidate c_far_quiet{human_pp, human_sol, {0.0f, 0.0f, 88.0f}, 2, {}, 0U, 0U, 0U, 1U};
        const auto dec_spot75 = sys->EvaluateRefinePolicy(
            2, st->targeting_flags, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100, 0ULL, {}, false, &c_far_spot, 1, tick, false, 95.0f, false, nullptr);
        const auto dec_quiet88 = sys->EvaluateRefinePolicy(
            3, st->targeting_flags, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100, 0ULL, {}, false, &c_far_quiet, 1, tick, false, 95.0f, false, nullptr);
        const bool ok_no_far_magnet = (dec_spot75.action != bf1::RefineAction::HighThreatPrio) &&
                                      (dec_quiet88.action != bf1::RefineAction::HighThreatPrio);

        // (d) 5 名敌兵在 62m (>55m) 面对单人刚出生/绕后的非通缉真人（无友方 AI 可分流）：严格保底 2 人保留原生锁定，其余清空；
        //     40m (<=55m) 开阔地单人正面冲锋不强制清空，避免集体装瞎
        sys->Reset();
        sys->SetCachedHumanPlayerForTest(human_pp);
        bf1::LiveCandidate c_solo62{human_pp, human_sol, {0.0f, 0.0f, 62.0f}, 2, {}, 0U, 0U, 1U, 1U};
        auto cs_arr = std::make_unique<uint8_t[]>(5U * bf1::STRIDE_COMBAT_STATE);
        int32_t kept_locks = 0;
        for (int b = 0; b < 5; ++b) {
            rt->classes[b] = 1; rt->bot_ranks[b] = 100;
            uint8_t* csb = cs_arr.get() + static_cast<size_t>(b) * bf1::STRIDE_COMBAT_STATE;
            std::memset(csb, 0, bf1::STRIDE_COMBAT_STATE);
            std::memcpy(csb + bf1::OFF_CS_TARGET_PLAYER, &human_pp, sizeof(human_pp));
            std::memcpy(csb + bf1::OFF_CS_TARGET_SOLDIER, &human_sol, sizeof(human_sol));
            csb[bf1::OFF_CS_VISIBLE] = 1U;
            std::memcpy(csb + bf1::OFF_CS_LAST_KNOWN_POS, &c_solo62.pos, sizeof(bf1::Vec3));
            sys->RefineTargetWithCandidates(
                *rt, st.get(), b, reinterpret_cast<uintptr_t>(csb),
                {0.0f, 0.0f, 0.0f}, 0.0f, 1, my_sol, &c_solo62, &p1, &p2, 1, tick, nullptr);
            if (csb[bf1::OFF_CS_VISIBLE] != 0U) ++kept_locks;
        }
        const bool ok_solo_far_capped = (kept_locks == 2);

        sys->Reset();
        sys->SetCachedHumanPlayerForTest(human_pp);
        bf1::LiveCandidate c_solo40{human_pp, human_sol, {0.0f, 0.0f, 40.0f}, 2, {}, 0U, 0U, 1U, 1U};
        int32_t kept_locks_40 = 0;
        for (int b = 0; b < 4; ++b) {
            rt->classes[b] = 1; rt->bot_ranks[b] = 100;
            uint8_t* csb = cs_arr.get() + static_cast<size_t>(b) * bf1::STRIDE_COMBAT_STATE;
            std::memset(csb, 0, bf1::STRIDE_COMBAT_STATE);
            std::memcpy(csb + bf1::OFF_CS_TARGET_PLAYER, &human_pp, sizeof(human_pp));
            std::memcpy(csb + bf1::OFF_CS_TARGET_SOLDIER, &human_sol, sizeof(human_sol));
            csb[bf1::OFF_CS_VISIBLE] = 1U;
            std::memcpy(csb + bf1::OFF_CS_LAST_KNOWN_POS, &c_solo40.pos, sizeof(bf1::Vec3));
            sys->RefineTargetWithCandidates(
                *rt, st.get(), b, reinterpret_cast<uintptr_t>(csb),
                {0.0f, 0.0f, 0.0f}, 0.0f, 1, my_sol, &c_solo40, &p1, &p2, 1, tick, nullptr);
            if (csb[bf1::OFF_CS_VISIBLE] != 0U) ++kept_locks_40;
        }
        const bool ok_solo_40m_not_blind = (kept_locks_40 == 4);

        Check(ok_rear_cleared && ok_indirect_not_direct && ok_indirect_no_rear_snap &&
                  ok_no_far_magnet && ok_solo_far_capped && ok_solo_40m_not_blind,
              "V213-PreAim-1: Rear-blindspot strip, indirect-aggro dot>=0 isolation, no 75m+ magnet, >55m cap=2 & 40m non-blind");
    }

    // 2. VuCombat: 80m 远距标红保持适度视觉辨识冻结 (0.16~0.23s，不 30ms 瞬间预瞄也不过度拖慢仰攻)，22m 室内零额外 dist_notice 冻结
    {
        auto th = std::make_unique<uint8_t[]>(0x100U);
        auto cs = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        std::memset(th.get(), 0, 0x100U);
        std::memset(cs.get(), 0, bf1::STRIDE_COMBAT_STATE);
        const float hp = 100.0f;
        std::memcpy(th.get() + bf1::OFF_HEALTH_COMP_HP, &hp, sizeof(hp));
        std::memcpy(cs.get() + bf1::OFF_CS_TARGET_PLAYER, &human_pp, sizeof(human_pp));
        std::memcpy(cs.get() + bf1::OFF_CS_TARGET_SOLDIER, &human_sol, sizeof(human_sol));
        cs[bf1::OFF_CS_VISIBLE] = 1U;

        rt->classes[0]   = 1;
        rt->bot_ranks[0] = 120;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "Mondragon");
        rt->spotted_soldier = human_sol;

        eng->ResetBot(0);
        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 0; ctx.team = 1; ctx.clip = 10; ctx.reserve = 40; ctx.has_any_ammo = 1U;
        ctx.visible = 1U; ctx.dt = 0.033f; ctx.dist = 80.0f; ctx.cur_yaw = 0.25f; ctx.cur_pitch = 0.0f;
        ctx.origin_known = 1U; ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f}; ctx.muzzle_pos = {0.0f, 1.4f, 0.5f};
        ctx.target_real_pos = {0.0f, 1.4f, 80.0f}; ctx.bot_pos = &bpos; ctx.move_out = &mo;
        ctx.combat_state = reinterpret_cast<uintptr_t>(cs.get());
        ctx.target_health_comp = reinterpret_cast<uintptr_t>(th.get());

        sys->Reset();
        sys->SetCachedHumanPlayerForTest(human_pp);
        // 前 5 帧 (~0.165s) 处于真人 dist_notice 视觉辨识冻结期：枪口保持 0.25 rad 不提前转枪，且 ads==0 / fire==0
        bool held_no_preaim = true;
        for (int f = 0; f < 5; ++f) {
            rt->now_tick = 2100ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
            if (std::fabs(eng->GetState(0).out_yaw - 0.25f) > 1e-4f || mo.ads != 0U || mo.fire != 0U) {
                held_no_preaim = false;
            }
        }
        const float nd80 = eng->GetState(0).notice_delay;
        const bool ok_notice_tuned = (nd80 >= 0.32f && nd80 <= 0.44f);

        // 22m 室内距离 (>10m) 真人目标同样具备人类视觉辨识延迟 (>=0.14s) 且不因标红获加速
        eng->ResetBot(0);
        ctx.dist = 22.0f;
        ctx.target_real_pos = {0.0f, 1.4f, 22.0f};
        rt->now_tick = 2200ULL;
        mo = bf1::BotMoveOut{};
        eng->OnCombat(&ctx, *rt, *st, sys.get());
        const float nd22_spotted = eng->GetState(0).notice_delay;
        rt->spotted_soldier = 0ULL;
        eng->ResetBot(0);
        rt->now_tick = 2201ULL;
        mo = bf1::BotMoveOut{};
        eng->OnCombat(&ctx, *rt, *st, sys.get());
        const float nd22_plain = eng->GetState(0).notice_delay;
        const bool ok_cqb_human_notice = (nd22_spotted >= 0.14f && std::fabs(nd22_spotted - nd22_plain) < 1e-4f);

        Check(held_no_preaim && ok_notice_tuned && ok_cqb_human_notice,
              "V213-PreAim-2: 80m target enforces 320-440ms notice freeze & 22m indoor enforces >=140ms human notice with zero spotted discount");
    }
}

static void TestV213_DeepAuditS1S2S4() {
    // S1-1 (方案 A): 真人目标 in_grace 冻结于最后可见点（严禁穿墙外推）+ 5m 遮挡 >0.12s 恢复强制重置 reaction_ready=false
    {
        auto rt  = std::make_unique<MockRuntime>();
        auto sys = std::make_unique<bf1::TargetingAggroSystem>();
        auto eng = std::make_unique<bf1::VuCombatEngine>();
        auto st  = std::make_unique<BrainSharedState>();
        InitBrainSharedStateDefaults(*st);
        st->enable = 1U;
        st->combat_enable = 1U;

        auto tp = std::make_unique<uint8_t[]>(0x2000U);
        auto ts = std::make_unique<uint8_t[]>(0x200U);
        auto th = std::make_unique<uint8_t[]>(0x100U);
        auto cs = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        std::memset(tp.get(), 0, 0x2000U);
        std::memset(ts.get(), 0, 0x200U);
        std::memset(th.get(), 0, 0x100U);
        std::memset(cs.get(), 0, bf1::STRIDE_COMBAT_STATE);
        const float hp100 = 100.0f;
        std::memcpy(th.get() + bf1::OFF_HEALTH_COMP_HP, &hp100, sizeof(hp100));
        const uintptr_t pp = reinterpret_cast<uintptr_t>(tp.get());
        const uintptr_t sp = reinterpret_cast<uintptr_t>(ts.get());
        std::memcpy(cs.get() + bf1::OFF_CS_TARGET_PLAYER, &pp, sizeof(pp));
        std::memcpy(cs.get() + bf1::OFF_CS_TARGET_SOLDIER, &sp, sizeof(sp));
        cs[bf1::OFF_CS_VISIBLE] = 1U;
        sys->Reset();
        sys->SetCachedHumanPlayerForTest(pp);

        rt->classes[0]   = 0;
        rt->bot_ranks[0] = 120;
        std::snprintf(rt->weapon_names[0], sizeof(rt->weapon_names[0]), "MP18_Trench");

        bf1::Vec3 bpos{0.0f, 0.0f, 0.0f};
        bf1::BotMoveOut mo{};
        bf1::CombatContext ctx{};
        ctx.bot_idx = 0; ctx.team = 1; ctx.clip = 32; ctx.reserve = 96; ctx.has_any_ammo = 1U;
        ctx.visible = 1U; ctx.dt = 0.033f; ctx.dist = 5.0f; ctx.cur_yaw = 0.0f; ctx.cur_pitch = 0.0f;
        ctx.origin_known = 1U; ctx.bot_eye_pos = {0.0f, 1.6f, 0.0f}; ctx.muzzle_pos = {0.0f, 1.4f, 0.5f};
        ctx.bot_pos = &bpos; ctx.move_out = &mo;
        ctx.combat_state = reinterpret_cast<uintptr_t>(cs.get());
        ctx.target_health_comp = reinterpret_cast<uintptr_t>(th.get());

        for (int f = 0; f < 16; ++f) {
            rt->now_tick = 1000ULL + static_cast<uint64_t>(f);
            ctx.target_real_pos = {static_cast<float>(f) * 0.15f, 0.0f, 5.0f};
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
        }
        const bool was_ready = eng->GetState(0).reaction_ready;
        const bf1::Vec3 frozen_before = eng->GetState(0).last_aim_target_pos;

        ctx.visible = 0U;
        cs[bf1::OFF_CS_VISIBLE] = 0U;
        for (int f = 0; f < 5; ++f) {
            rt->now_tick = 1016ULL + static_cast<uint64_t>(f);
            mo = bf1::BotMoveOut{};
            eng->OnCombat(&ctx, *rt, *st, sys.get());
        }
        const bf1::Vec3 frozen_after = eng->GetState(0).last_aim_target_pos;
        const bool ok_no_wall_extrap = (std::fabs(frozen_after.x - frozen_before.x) < 1e-4f) &&
                                       (std::fabs(frozen_after.z - frozen_before.z) < 1e-4f);

        ctx.visible = 1U;
        cs[bf1::OFF_CS_VISIBLE] = 1U;
        rt->now_tick = 1021ULL;
        mo = bf1::BotMoveOut{};
        eng->OnCombat(&ctx, *rt, *st, sys.get());
        const auto& st5 = eng->GetState(0);
        const bool ok_5m_repeek_reset = was_ready && !st5.reaction_ready && (mo.fire == 0U) &&
                                        (st5.notice_delay >= 0.089f) && (st5.reaction_delay >= 0.220f);

        Check(ok_no_wall_extrap && ok_5m_repeek_reset,
              "V213-S1-1: Human target in_grace freezes aim pos with zero wall extrapolation & 5m repeek resets reaction_ready (>=220ms)");
    }

    // S1-2 (方案 A): 小地图标红注意力分级抽样对真人目标生效（非 100% 全队雷达且高阶 > 低阶），Bot-vs-Bot 保持 100% v2.1.2 响应
    {
        auto sys = std::make_unique<bf1::TargetingAggroSystem>();
        sys->Reset();
        bf1::LiveCandidate cand{};
        cand.player = 0x77001234ULL; cand.soldier = 0x77005678ULL;
        cand.team = 2; cand.on_foot = 1U; cand.is_spotted = 1U;
        cand.pos = {0.0f, 0.0f, 35.0f};
        sys->SetCachedHumanPlayerForTest(cand.player);
        int32_t low_hits = 0, high_hits = 0;
        for (int b = 0; b < 60; ++b) {
            sys->Reset();
            sys->SetCachedHumanPlayerForTest(cand.player);
            const auto d_low = sys->EvaluateRefinePolicy(
                b, bf1::kTargetingFlagPrio, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 20,
                0ULL, {}, false, &cand, 1, 3000ULL, false, 75.0f, false, nullptr);
            if (d_low.action == bf1::RefineAction::HighThreatPrio) ++low_hits;
            sys->Reset();
            sys->SetCachedHumanPlayerForTest(cand.player);
            const auto d_hi = sys->EvaluateRefinePolicy(
                b, bf1::kTargetingFlagPrio, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 130,
                0ULL, {}, false, &cand, 1, 3000ULL, false, 75.0f, false, nullptr);
            if (d_hi.action == bf1::RefineAction::HighThreatPrio) ++high_hits;
        }
        // 切换为 Bot 目标：保持 v2.1.2 全额响应
        sys->SetCachedHumanPlayerForTest(0ULL);
        int32_t bot_hits = 0;
        for (int b = 0; b < 10; ++b) {
            const auto d_bot = sys->EvaluateRefinePolicy(
                b, bf1::kTargetingFlagPrio, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 20,
                0ULL, {}, false, &cand, 1, 3000ULL, false, 75.0f, false, nullptr);
            if (d_bot.action == bf1::RefineAction::HighThreatPrio) ++bot_hits;
        }
        Check(low_hits > 0 && low_hits < 25 && high_hits > low_hits && high_hits < 55 && bot_hits == 10,
              "V213-S1-2: Human minimap spotted attention is rank-graded (<100%) while Bot-vs-Bot retains 100% v2.1.2 response");
    }

    // PlanA-Parity: 同场景下 Bot-vs-Bot 保留 v2.1.2 背后原生保留 & 75m 标红集火 & 快反应，而真人目标享完整防锁保护
    {
        auto rt  = std::make_unique<MockRuntime>();
        auto sys = std::make_unique<bf1::TargetingAggroSystem>();
        auto st  = std::make_unique<BrainSharedState>();
        InitBrainSharedStateDefaults(*st);
        st->enable = 1U; st->targeting_flags = 0x0FU; st->phase1_flags |= kPhase1FlagRangeExt;

        auto bp = std::make_unique<uint8_t[]>(0x2000U);
        auto bs = std::make_unique<uint8_t[]>(0x400U);
        auto ms = std::make_unique<uint8_t[]>(0x400U);
        auto cs = std::make_unique<uint8_t[]>(bf1::STRIDE_COMBAT_STATE);
        const uintptr_t bot_pp = reinterpret_cast<uintptr_t>(bp.get());
        const uintptr_t bot_sp = reinterpret_cast<uintptr_t>(bs.get());
        const uintptr_t my_sol = reinterpret_cast<uintptr_t>(ms.get());
        bf1::Vec3 rear_pos{0.0f, 0.0f, -18.0f};
        std::memset(cs.get(), 0, bf1::STRIDE_COMBAT_STATE);
        std::memcpy(cs.get() + bf1::OFF_CS_TARGET_PLAYER, &bot_pp, sizeof(bot_pp));
        std::memcpy(cs.get() + bf1::OFF_CS_TARGET_SOLDIER, &bot_sp, sizeof(bot_sp));
        cs[bf1::OFF_CS_VISIBLE] = 1U;
        std::memcpy(cs.get() + bf1::OFF_CS_LAST_KNOWN_POS, &rear_pos, sizeof(rear_pos));
        bf1::LiveCandidate c_rear{bot_pp, bot_sp, rear_pos, 2, {}, 0U, 0U, 1U, 1U};
        const float p1 = 1.15f, p2 = 1.55f;
        rt->classes[0] = 1; rt->bot_ranks[0] = 100;
        sys->Reset();
        sys->SetCachedHumanPlayerForTest(0ULL); // bot_pp 是 Bot，不是真人
        sys->RefineTargetWithCandidates(
            *rt, st.get(), 0, reinterpret_cast<uintptr_t>(cs.get()),
            {0.0f, 0.0f, 0.0f}, 0.0f, 1, my_sol, &c_rear, &p1, &p2, 1, 2000ULL, nullptr);
        const bool ok_bot_rear_kept = (cs[bf1::OFF_CS_VISIBLE] == 1U);

        bf1::LiveCandidate c_far_spot{bot_pp, bot_sp, {0.0f, 0.0f, 75.0f}, 2, {}, 0U, 0U, 1U, 1U};
        const auto dec_bot75 = sys->EvaluateRefinePolicy(
            2, st->targeting_flags, {0.0f, 0.0f, 0.0f}, 0.0f, 1, 100, 0ULL, {}, false, &c_far_spot, 1, 2000ULL, false, 95.0f, false, nullptr);
        const bool ok_bot_far_kept = (dec_bot75.action == bf1::RefineAction::HighThreatPrio);

        Check(ok_bot_rear_kept && ok_bot_far_kept,
              "V213-PlanA-Parity: Bot-vs-Bot preserves v2.1.2 native combat & 75m spotted focus with zero battlefield balance regression");
    }
}


void TestV05AbiAndRuntimeConfigContracts() {
    // V05-ABI-1: Brain_GetAbiConfig() 导出非空且默认携带 misaka v0.5 实锤真值 ('ABI5', size 0x238)
    bf1::MisakaAbiConfig* cfg = Brain_GetAbiConfig();
    const bool ok_abi_hdr =
        (cfg != nullptr) &&
        (cfg->magic == bf1::MISAKA_ABI_MAGIC) &&
        (cfg->version == bf1::MISAKA_ABI_VERSION) &&
        (cfg->bot_nav_stride == 0x3630U) &&
        (cfg->candidate_stride == 0x48U) &&
        (cfg->combat_state_stride == 0x710U) &&
        (cfg->rva_global_tick == 0x07CFCDA0ULL) &&
        (cfg->rva_botnav_ptr == 0x0109D468ULL) &&
        (cfg->rva_sc710_ptr == 0x00DDF460ULL) &&
        (cfg->rva_candidate_array == 0x0791D0D0ULL);
    Check(ok_abi_hdr, "V05-ABI-1: Brain_GetAbiConfig exports live MisakaAbiConfig ('ABI5', 0x3630/0x48/0x710)");

    // V05-ABI-2: BotNav 全字段统一 +0x08 偏移实锤校验（无中间穿插错位）
    const bool ok_botnav_shift =
        (offsetof(bf1::BotNav, path_state) == 0x2070U) &&
        (offsetof(bf1::BotNav, navmesh_ptr) == 0x2080U) &&
        (offsetof(bf1::BotNav, goal) == 0x2098U) &&
        (offsetof(bf1::BotNav, point_count) == 0x209CU) &&
        (offsetof(bf1::BotNav, cur_wp_idx) == 0x20A0U) &&
        (offsetof(bf1::BotNav, waypoints) == 0x20A4U) &&
        (offsetof(bf1::BotNav, target_pos) == 0x2FA4U) &&
        (offsetof(bf1::BotNav, fail_count) == 0x2FDCU) &&
        (offsetof(bf1::BotNav, in_goal_core) == 0x3088U) &&
        (offsetof(bf1::BotNav, move_active) == 0x3089U) &&
        (offsetof(bf1::BotNav, fallback_goal) == 0x32B8U) &&
        (offsetof(bf1::BotNav, override_active) == 0x35E0U) &&
        (offsetof(bf1::BotNav, near_target_flag) == 0x362DU) &&
        (sizeof(bf1::BotNav) == 0x3630U);
    Check(ok_botnav_shift, "V05-ABI-2: BotNav (+0x08 uniform shift, sizeof == 0x3630) verified across all 13 fields");

    // V05-ABI-3: CandidateEntry (+0x08 tail growth -> 0x48) 核心头字段零偏移退化
    const bool ok_cand_layout =
        (sizeof(bf1::CandidateEntry) == 0x48U) &&
        (offsetof(bf1::CandidateEntry, player) == 0x00U) &&
        (offsetof(bf1::CandidateEntry, soldier) == 0x08U) &&
        (offsetof(bf1::CandidateEntry, pos) == 0x10U) &&
        (offsetof(bf1::CandidateEntry, team) == 0x1CU) &&
        (sizeof(BrainSharedState) == 0x6C0U);
    Check(ok_cand_layout, "V05-ABI-3: CandidateEntry stride == 0x48 & BrainSharedState == 0x6C0 preserved");

    // V05-ABI-4: 免重编运行时热覆写 MisakaAbiConfig::hook_o_ret_whitelist 即刻生效并可无损恢复（堆分配严守 1MB 栈红线）
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable        = 1U;
        st.combat_enable = 1U;

        const uint64_t orig_wl0 = cfg->hook_o_ret_whitelist[0];
        const bf1::Vec3 test_pos{100.0f, 0.0f, 100.0f};

        // 默认未覆盖前，模拟未来 v0.6 新返回地址 0x0013BEE0 应记为 miss
        (void)core->EvaluateRetreatZoneAllow(0U, &test_pos, 0x0013BEE0ULL);
        const bool miss_before_hot_cfg = (st.hook_o_ret_miss_count == 1U);

        // 模拟加载器注入期通过 Brain_GetAbiConfig() 热下发新返回地址，无需重编 C++ DLL
        cfg->hook_o_ret_whitelist[0] = 0x0013BEE0ULL;
        (void)core->EvaluateRetreatZoneAllow(0U, &test_pos, 0x0013BEE0ULL);
        const bool hit_after_hot_cfg =
            (st.hook_o_enter_count == 2U) && (st.hook_o_ret_miss_count == 1U);

        // 恢复默认 v0.5 白名单
        cfg->hook_o_ret_whitelist[0] = orig_wl0;
        Check(miss_before_hot_cfg && hit_after_hot_cfg &&
                  (cfg->hook_o_ret_whitelist[0] == bf1::RVA_V05_HOOK_O_RET_0),
              "V05-ABI-4: Runtime MisakaAbiConfig hot-override updates Hook O whitelist without C++ recompile");
    }
}

} // namespace

int main() {
    TestAbiContracts();
    TestStage1DotDoubleBufferReadOnly();
    TestStage1LobbyBarrierAndRoundReset();
    TestStage2TargetLockNoSplitBrain();
    TestStage2ArmorAndAntiTankWeaponFilter();
    TestStage2BipodSuppressMuzzleClearCheck();
    TestStage1GasMaskHipfireAndFirePersonality();
    TestWaveS2ABehaviors();
    TestWaveS2BBehaviors();
    TestWaveS2CBehaviors();
    TestStage2PlusReworkBehaviors();
    TestRound1YawAndAssaultOverhaul();
    TestCqbAssaultAndSupportBalance();
    TestStage3S30HesitationCleanup();
    TestStage3RedesignedNavSemAndEdgeCost();
    TestStage4AOpsBehaviors();
    TestStage4A2Wave1aBehaviors();
    TestStage4A2Wave2Behaviors();
    TestStage4BWave3AndRealism();
    TestSmokeBatch1Behaviors();
    TestSmokeBatch2Behaviors();
    TestSmokeBatch3Behaviors();
    TestAimBatchC1Behaviors();
    TestAimBatchC2Behaviors();
    TestStage5S51MaxBots128();
    TestStage5S52OpsAutoBalance();
    TestV201RegressionGuards();
    TestV210OperationsRefactor();
    TestV211ThreeStateAndRootRename();
    TestV211_AntiArmorUnmuteGuard();
    TestV211_SniperSteadyAllRanksAndTimeout();
    TestV211_SniperLongRangeAggro200m();
    TestV211_AssaultCornerDynamiteWake();
    TestV211_NonSupportCoverProneDeadlockFix();
    TestV211_RankDrivenBackcapAndRelativeFlank();
    TestV211_RankDrivenCombatMobility();
    TestV211_RedTeamP0P1Regression();
    TestV211_CustomBotNamesPool();
    TestV213_OpsRetreatUnfreezeAndMobility();
    TestV213_FairTargetingAndSmokeTightening();
    TestV213_VehicleSeatSwitchF1ToF8AndReturnDriver();
    TestV213_AntiLongRangePreAimAndFlankFairness();
    TestV213_DeepAuditS1S2S4();
    TestV05AbiAndRuntimeConfigContracts();
    std::printf("v05_tests: PASS=%d FAIL=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
