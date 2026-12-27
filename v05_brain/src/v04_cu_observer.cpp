#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "bf1_abi.h"
#include "bf1_runtime.h"
#include "brain_shared.h"
#include "v04_lethal_diag.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace bf1 {

#pragma pack(push, 8)
struct V04CuStats {
    uint32_t magic;                     // +0x00: 0x34435531 ('4CU1')
    uint32_t version;                   // +0x04: 1
    uint64_t obs_ticks;                 // +0x08: 被动观测帧数（不受 enable=0/1 影响）
    uint64_t shots_by_dist[4];          // +0x10..+0x2F: [0]=0-10m, [1]=10-20m, [2]=20-40m, [3]=40m+
    uint64_t cu_hits_by_dist[4];        // +0x30..+0x4F: 600ms (18t) 唯一命中分距桶
    uint64_t raw_dmg_events;            // +0x50: 原始 Bot 造成伤害事件数
    uint64_t visible_frames;            // +0x58: Hook E 接敌 (visible!=0) 总帧数
    uint64_t visible_no_fire_frames;    // +0x60: 接敌且未开火（含原生/接管）僵持帧数
    uint64_t pose_samples[3];           // +0x68..+0x7F: ReadBotPose 实测 0=Stand / 1=Crouch / 2=Prone
    uint64_t pose_invalid_samples;      // +0x80: ReadBotPose 返回 -1 次数
    uint64_t spotted_true_samples;      // +0x88: IsSoldierSpotted 返回 true 次数
    uint64_t weapon_ready_true;         // +0x90: IsWeaponReady(slot0) 返回 true 次数
    uint64_t weapon_ready_false;        // +0x98: IsWeaponReady(slot0) 返回 false 次数
    uint64_t ads_active_samples;        // +0xA0: 全程 3Hz 采样 EntryInput+sub+0xE4>0 次数
    uint64_t stall_streak_frames;       // +0xA8: 连续 >=15帧(0.5s) 可见有弹药非换弹却未开火的真僵持帧数
    uint64_t suppress_shots;            // +0xB0: 断视/掩体压制弹耗（visible==0 时射出的压制发数，含支援架枪压制）
    uint64_t direct_shots;              // +0xB8: 常规可见对枪发数（visible!=0 时射出的直瞄对枪发数）
};
#pragma pack(pop)

static_assert(sizeof(V04CuStats) == 0xC0, "V04CuStats size must be 0xC0");

#pragma pack(push, 8)
struct V04ClassBucket {
    uint64_t vis_frames;
    uint64_t vis_clear_frames;
    uint64_t vis_clear_fire_frames;
    uint64_t close_15m_frames;
    uint64_t kills;
    uint64_t deaths;
};
struct V04ClassStats {
    uint32_t       magic;      // 0x34434C53 ('4CLS')
    uint32_t       version;    // 1
    V04ClassBucket buckets[5]; // 0=Assault, 1=Medic, 2=Support, 3=Scout, 4=ProAssault(rank>=120)
};

struct V04DiagStats {
    uint32_t magic;                      // 0x34444947 ('4DIG')
    uint32_t version;                    // 1
    uint64_t kill_matrix[4][4];          // [killer_cls][victim_cls]
    uint64_t kill_matrix_close[4][4];    // <=18m [killer_cls][victim_cls]
    uint64_t dmg_hits_all[4];
    uint64_t dmg_sum_all_x10[4];
    uint64_t dmg_hi38_all[4];
    uint64_t dmg_hits_close[4];          // <=18m
    uint64_t dmg_sum_close_x10[4];
    uint64_t dmg_hi38_close[4];
    uint64_t nofire_reason[5][8];        // [0..3=cls,4=ProAssault][reason]
    uint64_t nofire_reason_close[5][8];  // <=18m
    uint64_t hookb_fire_suppressed[5];   // S3-0: Hook B 掩体跃进覆写 fire: 1->0 帧数
    uint32_t nofire_reason_pb[5][8];     // S4-A2 Wave 2B: <=8m 贴脸 vis=1 && fire=0 分兵种主卡点（尾部安全追加，零破坏既有偏移）
};
#pragma pack(pop)

#pragma pack(push, 8)
struct V04OpsStats {
    uint32_t magic;                      // +0x00: 0x344F5053U ('4OPS')
    uint32_t version;                    // +0x04: 1
    uint64_t ops_sample_ticks;           // +0x08: 行动模式有效采样帧数
    uint64_t atk_alive_bot_frames;       // +0x10: 攻方存活步兵总采样人帧
    uint64_t atk_rear_idle_bot_frames;   // +0x18: REAR_IDLE 后方滞留人帧 -> 实机门禁: 占比 <= 5.0%!
    uint64_t ab_flag_bot_frames[3];      // +0x20..+0x37: 活跃旗 [0..2] 攻方获配人帧 -> 实机门禁: 双旗期次攻旗 >= 35% (配额 >=40%)!
    uint64_t def_alive_bot_frames;       // +0x38: 守方稳态存活步兵总采样人帧
    uint64_t def_pole_lt5m_bot_frames;   // +0x40: 守方稳态距旗杆 <5m 人帧 -> 实机门禁: 贴杆占比 <= 15%!
    uint64_t def_crowd_pairs_lt5m_sum;   // +0x48: 守方同队间距 <5m (|dy|<=1.8m) 拥挤对数累计 -> 帧均拥挤对数下降 >= 50%!
    uint32_t def_tier_assigned[3];       // +0x50..+0x5B: 守方实时三梯队在场人数 [Tier1_Ring, Tier2_15_35m, Tier3_High]
    uint32_t sector_debounce_triggers;   // +0x5C: 换区瞬空掩码/跃变防抖触发次数 (旧扇区误锁 == 0)
    uint64_t hook_o_retreat_allows;      // +0x60: Hook O 撤退期双向合法走廊放行次数
    uint32_t hook_n_class_spawns[4];     // +0x68..+0x77: Hook N 攻方刷新兵种计数 [Assault, Medic, Support, Scout]
    uint32_t provost_supply_suppressed;  // +0x78: S4-2 后方抑制补给 CD + phase=3 安全收包次数
    uint32_t urgent_collapse_triggers;   // +0x7C: S4-3 urgent_cap_goal_ (<85%) 外围急回防收缩次数
};
#pragma pack(pop)

static_assert(sizeof(V04OpsStats) == 0x80, "V04OpsStats size must be 0x80");

extern "C" {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
__declspec(dllexport)
#endif
bf1::V04CuStats g_v04_cu_stats{0x34435531U, 2U};
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
__declspec(dllexport)
#endif
bf1::V04ClassStats g_v04_class_stats{0x34434C53U, 1U, {}};
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
__declspec(dllexport)
#endif
bf1::V04DiagStats g_v04_diag_stats{0x34444947U, 1U, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
__declspec(dllexport)
#endif
bf1::V04OpsStats g_v04_ops_stats{0x344F5053U, 1U, 0ULL, 0ULL, 0ULL, {}, 0ULL, 0ULL, 0ULL, {}, 0U, 0ULL, {}, 0U, 0U};
V04_LETHAL_DIAG_EXPORT bf1::V04LethalDiagStats g_v04_lethal_diag_stats{0x48544C34U, 1U};
}

void ResetV04OpsStats() noexcept {
    std::memset(&g_v04_ops_stats, 0, sizeof(g_v04_ops_stats));
    g_v04_ops_stats.magic   = 0x344F5053U;
    g_v04_ops_stats.version = 1U;
}

void ResetV04LethalDiagStats() noexcept {
    std::memset(&g_v04_lethal_diag_stats, 0, sizeof(g_v04_lethal_diag_stats));
    g_v04_lethal_diag_stats.magic   = 0x48544C34U;
    g_v04_lethal_diag_stats.version = 1U;
}

void V04RecordHookBFireSuppressed(int32_t bot_class, int32_t bot_rank) noexcept {
    if (bot_class < 0 || bot_class > 3) return;
    ++g_v04_diag_stats.hookb_fire_suppressed[bot_class];
    if (bot_class == 0 && bot_rank >= 120) {
        ++g_v04_diag_stats.hookb_fire_suppressed[4];
    }
}

void V04RecordNoFireReason(int32_t bot_class, int32_t bot_rank, float dist, int32_t reason) noexcept {
    if (reason < 0 || reason >= 8 || bot_class < 0 || bot_class > 3) return;
    ++g_v04_diag_stats.nofire_reason[bot_class][reason];
    const bool is_close = std::isfinite(dist) && dist > 0.1f && dist <= 18.0f;
    const bool is_pb    = std::isfinite(dist) && dist > 0.1f && dist <= 8.0f;
    if (is_close) {
        ++g_v04_diag_stats.nofire_reason_close[bot_class][reason];
    }
    if (is_pb) {
        ++g_v04_diag_stats.nofire_reason_pb[bot_class][reason];
    }
    if (bot_class == 0 && bot_rank >= 120) {
        ++g_v04_diag_stats.nofire_reason[4][reason];
        if (is_close) {
            ++g_v04_diag_stats.nofire_reason_close[4][reason];
        }
        if (is_pb) {
            ++g_v04_diag_stats.nofire_reason_pb[4][reason];
        }
    }
}

namespace {

inline V04CuStats& CuStatsRef() noexcept { return g_v04_cu_stats; }
LiveBf1Runtime g_obs_rt;

struct BotAmmoTrack {
    uintptr_t last_csw = 0ULL;
    int32_t   last_slot = 0;
    int32_t   last_clip = -1;
    Vec3      last_pos{};
    float     last_tgt_dist = 25.0f;
    uint64_t  last_seen_tick = 0ULL;
    uint32_t  nofire_streak = 0U;
    uint8_t   last_visible = 0U;
};
BotAmmoTrack g_ammo_track[MAX_BOTS]{};
uint64_t g_last_obs_tick = 0ULL;
uint32_t g_last_obs_gen  = 0U;
int32_t  g_last_obs_bots = 0;

struct ShotStamp {
    uint64_t tick = 0ULL;
    uint8_t  bkt  = 1U;
    uint8_t  used = 1U;
};
constexpr int32_t kShotRingSize = 32;
ShotStamp g_shot_ring[MAX_BOTS][kShotRingSize]{};
uint32_t  g_shot_cursor[MAX_BOTS]{};
uint64_t  g_last_death_tick[MAX_BOTS]{};

void ResetObserverCaches() noexcept {
    std::memset(g_ammo_track, 0, sizeof(g_ammo_track));
    for (int32_t b = 0; b < MAX_BOTS; ++b) {
        g_ammo_track[b].last_clip = -1;
    }
    std::memset(g_shot_ring, 0, sizeof(g_shot_ring));
    std::memset(g_last_death_tick, 0, sizeof(g_last_death_tick));
    for (int32_t b = 0; b < MAX_BOTS; ++b) {
        for (int32_t i = 0; i < kShotRingSize; ++i) {
            g_shot_ring[b][i].used = 1U;
        }
    }
    std::memset(g_shot_cursor, 0, sizeof(g_shot_cursor));
}

inline int32_t DistToBucket(float d) noexcept {
    if (!std::isfinite(d) || d < 0.0f) return 1;
    if (d < 10.0f) return 0;
    if (d < 20.0f) return 1;
    if (d < 40.0f) return 2;
    return 3;
}

inline float Dist3DLocal(const Vec3& a, const Vec3& b) noexcept {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

bool ObserveFramePassive() noexcept {
    if (!IsValidUserPtr(g_obs_rt.GetBf1BotBase())) {
        g_obs_rt.RefreshBase();
    }
    const uint64_t now_tick = g_obs_rt.GetNowTick();
    if (now_tick == 0ULL) return false;

    const uintptr_t d8_base = g_obs_rt.GetBf1BotBase();
    const uint32_t gen = IsValidUserPtr(d8_base)
                             ? static_cast<uint32_t>(g_obs_rt.SafeReadPtr64(d8_base + Abi().rva_tick_generation) & 0xFFFFFFFFULL)
                             : 0U;
    const int32_t  bot_cnt = g_obs_rt.GetBotCount();

    // S1-3 切图/换局/世代重置原子护栏：
    // 若 tick 回退、generation 切换、或 bot_count 归零（局间大厅/加载期），立即清空所有残留指针缓存，
    // 并在 bot_count <= 0 时返回 false 阻断本帧 Brain_OnFrameTick（彻底防止切图期 UAF 读已析构 ClientPlayer！）
    const bool round_reset =
        (g_last_obs_tick != 0ULL && now_tick < g_last_obs_tick) ||
        (g_last_obs_gen != 0U && gen != 0U && gen != g_last_obs_gen) ||
        (g_last_obs_bots > 0 && bot_cnt <= 0);
    if (round_reset) {
        ResetObserverCaches();
    }
    g_last_obs_tick = now_tick;
    if (gen != 0U) g_last_obs_gen = gen;
    g_last_obs_bots = bot_cnt;

    if (bot_cnt <= 0) {
        return false;
    }
    ++g_v04_cu_stats.obs_ticks;

    const bool sample_extra = ((g_v04_cu_stats.obs_ticks % 10ULL) == 0ULL); // 3Hz 采样姿态/标亮/武器就绪，近零开销

    for (int32_t b = 0; b < bot_cnt && b < MAX_BOTS; ++b) {
        uint64_t dummy_skips = 0ULL;
        BotSnapshot snap{};
        if (!g_obs_rt.ReadBotSnapshot(b, snap, dummy_skips) || !snap.valid || !snap.alive) {
            g_ammo_track[b].last_csw = 0ULL;
            g_ammo_track[b].last_clip = -1;
            continue;
        }
        g_ammo_track[b].last_pos = snap.pos;
        g_ammo_track[b].last_visible = snap.visible;
        if (snap.combat_state != 0U) {
            const float d = Dist3DLocal(snap.pos, snap.combat_target_pos);
            if (std::isfinite(d) && d > 0.1f && d < 500.0f) {
                g_ammo_track[b].last_tgt_dist = d;
                g_ammo_track[b].last_seen_tick = now_tick;
            }
        }

        // 真实弹匣扣减计数（O(1) 快路径：优先核对 last_slot 0/1，避免每帧 8 槽全扫浪费 CPU）
        auto& tr = g_ammo_track[b];
        const uintptr_t active_csw = g_obs_rt.ReadBotActiveWeaponPtr(b);
        if (IsValidUserPtr(active_csw)) {
            int32_t matched_slot = -1;
            uintptr_t csw = 0ULL;
            int32_t clip = 0, res = 0;
            const int32_t try_first = (tr.last_slot == 1) ? 1 : 0;
            const int32_t try_second = 1 - try_first;
            if (g_obs_rt.ReadSlotWeaponInfo(b, try_first, csw, clip, res) && csw == active_csw) {
                matched_slot = try_first;
            } else if (g_obs_rt.ReadSlotWeaponInfo(b, try_second, csw, clip, res) && csw == active_csw) {
                matched_slot = try_second;
            }
            if (matched_slot >= 0) {
                tr.last_slot = matched_slot;
                if (tr.last_csw == csw && tr.last_clip >= 0 && clip >= 0 && clip < tr.last_clip) {
                    const int32_t delta = tr.last_clip - clip;
                    if (delta >= 1 && delta <= 15) {
                        const int32_t bkt = DistToBucket(tr.last_tgt_dist);
                        g_v04_cu_stats.shots_by_dist[bkt] += static_cast<uint64_t>(delta);
                        if (tr.last_visible != 0U) {
                            g_v04_cu_stats.direct_shots += static_cast<uint64_t>(delta);
                        } else {
                            g_v04_cu_stats.suppress_shots += static_cast<uint64_t>(delta);
                        }
                        for (int32_t k = 0; k < delta; ++k) {
                            const uint32_t pos = g_shot_cursor[b] % static_cast<uint32_t>(kShotRingSize);
                            ++g_shot_cursor[b];
                            g_shot_ring[b][pos].tick = now_tick;
                            g_shot_ring[b][pos].bkt  = static_cast<uint8_t>(bkt);
                            g_shot_ring[b][pos].used = 0U;
                        }
                    }
                }
                tr.last_csw = csw;
                tr.last_clip = clip;
            }
        }

        if (sample_extra) {
            const int32_t pose = g_obs_rt.ReadBotPose(b);
            if (pose >= 0 && pose <= 2) {
                ++g_v04_cu_stats.pose_samples[pose];
            } else {
                ++g_v04_cu_stats.pose_invalid_samples;
            }
            const uintptr_t sol = g_obs_rt.ReadBotSoldierPtr(b);
            if (IsValidUserPtr(sol) && g_obs_rt.IsSoldierSpotted(sol)) {
                ++g_v04_cu_stats.spotted_true_samples;
            }
            if (g_obs_rt.IsWeaponReady(b, 0)) {
                ++g_v04_cu_stats.weapon_ready_true;
            } else {
                ++g_v04_cu_stats.weapon_ready_false;
            }
            const uintptr_t bf1_base = g_obs_rt.GetBf1ExeBase();
            const uintptr_t d8_base  = g_obs_rt.GetBf1BotBase();
            if (IsValidUserPtr(bf1_base) && IsValidUserPtr(d8_base)) {
                const uintptr_t sub_off = static_cast<uint32_t>(g_obs_rt.SafeReadPtr64(bf1_base + OFF_BF1_ENTRY_SUB_OFF_VAR) & 0xFFFFFFFFULL);
                if (sub_off > 0U && sub_off < 0xE00U) {
                    const uint32_t z = static_cast<uint32_t>(
                        g_obs_rt.SafeReadPtr64(d8_base + Abi().rva_entry_input_array +
                                               static_cast<size_t>(b) * STRIDE_ENTRY_INPUT + sub_off + 0xE4U) & 0xFFFFFFFFULL);
                    if (z >= 1U && z <= 2U) {
                        ++g_v04_cu_stats.ads_active_samples;
                    }
                }
            }
        }
    }
    return true;
}

void ObserveDamagePassive(int32_t shooter_idx, int32_t victim_idx, uintptr_t victim_soldier, float damage) noexcept {
    if (shooter_idx < 0 || shooter_idx >= MAX_BOTS || !IsValidUserPtr(victim_soldier) ||
        !std::isfinite(damage) || damage <= 0.0f) {
        return;
    }
    ++g_v04_cu_stats.raw_dmg_events;
    const uint64_t now_tick = g_obs_rt.GetNowTick();
    if (now_tick == 0ULL) return;

    // 计算射手到受害者的近似距离（供击杀矩阵与近距伤害统计复用）
    float ev_dist = g_ammo_track[shooter_idx].last_tgt_dist;
    if (victim_idx >= 0 && victim_idx < MAX_BOTS) {
        const float d = Dist3DLocal(g_ammo_track[shooter_idx].last_pos, g_ammo_track[victim_idx].last_pos);
        if (std::isfinite(d) && d > 0.1f && d < 500.0f) {
            ev_dist = d;
        }
    }
    const bool ev_close = std::isfinite(ev_dist) && ev_dist > 0.1f && ev_dist <= 18.0f;
    const int32_t dmg_scls = g_obs_rt.ReadBotClass(shooter_idx);
    if (dmg_scls >= 0 && dmg_scls <= 3 && damage > 0.5f && damage <= 200.0f) {
        const uint64_t dx10 = static_cast<uint64_t>(damage * 10.0f + 0.5f);
        ++g_v04_diag_stats.dmg_hits_all[dmg_scls];
        g_v04_diag_stats.dmg_sum_all_x10[dmg_scls] += dx10;
        if (damage >= 38.0f) ++g_v04_diag_stats.dmg_hi38_all[dmg_scls];
        if (ev_close) {
            ++g_v04_diag_stats.dmg_hits_close[dmg_scls];
            g_v04_diag_stats.dmg_sum_close_x10[dmg_scls] += dx10;
            if (damage >= 38.0f) ++g_v04_diag_stats.dmg_hi38_close[dmg_scls];
        }
    }

    // 统计按兵种与 Pro 突击 (rank>=120) 的真实击杀/死亡（基于 Hook K 致死伤害去重，30t 内同一受害者只记 1 次死亡）
    if (victim_idx >= 0 && victim_idx < MAX_BOTS) {
        const float vhp = g_obs_rt.ReadBotHealth(victim_idx);
        if (vhp <= 0.5f || (vhp > 0.0f && damage >= vhp - 0.05f)) {
            if (g_last_death_tick[victim_idx] == 0ULL || now_tick >= g_last_death_tick[victim_idx] + 30ULL) {
                g_last_death_tick[victim_idx] = now_tick;
                const int32_t scls = dmg_scls;
                const int32_t srk  = g_obs_rt.ReadBotRank(shooter_idx);
                if (scls >= 0 && scls <= 3) {
                    ++g_v04_class_stats.buckets[scls].kills;
                    if (scls == 0 && srk >= 120) {
                        ++g_v04_class_stats.buckets[4].kills;
                    }
                }
                const int32_t vcls = g_obs_rt.ReadBotClass(victim_idx);
                const int32_t vrk  = g_obs_rt.ReadBotRank(victim_idx);
                if (vcls >= 0 && vcls <= 3) {
                    ++g_v04_class_stats.buckets[vcls].deaths;
                    if (vcls == 0 && vrk >= 120) {
                        ++g_v04_class_stats.buckets[4].deaths;
                    }
                }
                if (scls >= 0 && scls <= 3 && vcls >= 0 && vcls <= 3) {
                    ++g_v04_diag_stats.kill_matrix[scls][vcls];
                    if (ev_close) {
                        ++g_v04_diag_stats.kill_matrix_close[scls][vcls];
                    }
                }
            }
        }
    }

    auto find_matching_shot = [&]() noexcept -> int32_t {
        ShotStamp* ring = g_shot_ring[shooter_idx];
        int32_t best_idx = -1;
        uint64_t best_tick = ~0ULL;
        for (int32_t i = 0; i < kShotRingSize; ++i) {
            if (ring[i].used != 0U) continue;
            const uint64_t st = ring[i].tick;
            const bool in_win = (now_tick >= st && (now_tick - st) <= 24ULL) ||
                                (st > now_tick && (st - now_tick) <= 3ULL);
            if (in_win && st < best_tick) {
                best_tick = st;
                best_idx  = i;
            }
        }
        return best_idx;
    };

    int32_t best_idx = find_matching_shot();
    if (best_idx < 0) {
        // 同帧近距命中修复：Hook K 可能在下一帧 ObserveFramePassive 采样 clip 之前到达。
        // 实时检查 shooter_idx 当前弹匣是否已扣减，若已扣减则当场入环并同步 last_clip（与每帧采样零重复）。
        const int32_t act_slot = g_obs_rt.ReadActiveWeaponSlotIndex(shooter_idx);
        if (act_slot == 0 || act_slot == 1) {
            uintptr_t csw = 0ULL;
            int32_t clip = 0, res = 0;
            if (g_obs_rt.ReadSlotWeaponInfo(shooter_idx, act_slot, csw, clip, res) && IsValidUserPtr(csw)) {
                auto& tr = g_ammo_track[shooter_idx];
                if (tr.last_csw == csw && tr.last_clip >= 0 && clip >= 0 && clip < tr.last_clip) {
                    const int32_t delta = tr.last_clip - clip;
                    if (delta >= 1 && delta <= 15) {
                        const int32_t bkt = DistToBucket(tr.last_tgt_dist);
                        g_v04_cu_stats.shots_by_dist[bkt] += static_cast<uint64_t>(delta);
                        if (tr.last_visible != 0U) {
                            g_v04_cu_stats.direct_shots += static_cast<uint64_t>(delta);
                        } else {
                            g_v04_cu_stats.suppress_shots += static_cast<uint64_t>(delta);
                        }
                        for (int32_t k = 0; k < delta; ++k) {
                            const uint32_t pos = g_shot_cursor[shooter_idx] % static_cast<uint32_t>(kShotRingSize);
                            ++g_shot_cursor[shooter_idx];
                            g_shot_ring[shooter_idx][pos].tick = now_tick;
                            g_shot_ring[shooter_idx][pos].bkt  = static_cast<uint8_t>(bkt);
                            g_shot_ring[shooter_idx][pos].used = 0U;
                        }
                    }
                    tr.last_clip = clip;
                    best_idx = find_matching_shot();
                }
            }
        }
    }
    if (best_idx < 0) {
        return; // 无对应主/副武器开火弹匣扣减（例如手雷/炸药/载具溅射），不计入步兵枪械 CU 命中
    }
    g_shot_ring[shooter_idx][best_idx].used = 1U;

    float dist = g_ammo_track[shooter_idx].last_tgt_dist;
    if (victim_idx >= 0 && victim_idx < MAX_BOTS) {
        const float d = Dist3DLocal(g_ammo_track[shooter_idx].last_pos, g_ammo_track[victim_idx].last_pos);
        if (std::isfinite(d) && d > 0.1f && d < 500.0f) {
            dist = d;
        }
    }
    ++g_v04_cu_stats.cu_hits_by_dist[DistToBucket(dist)];
}

} // namespace
} // namespace bf1

extern "C" {

#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
#define V04_EXPORT __declspec(dllexport)
#else
#define V04_EXPORT
#endif

V04_EXPORT const void* V04_GetCuStats() noexcept {
    return &bf1::g_v04_cu_stats;
}

V04_EXPORT void V04_OnFrameTick() noexcept {
    // S1-3 修复：即使处于大厅/加载期 (bot_cnt <= 0)，绝不可阻断 Brain_OnFrameTick()，
    // 否则 shared.frame_ticks 停跳会卡死 v04_loader.py rollback 两帧屏障，且 BrainCore 残留缓存无法清空！
    // 空房业务跳过与全模块原子重置均由 BrainCore::OnFrameTick() 在递增 frame_ticks 后统一执行。
    (void)bf1::ObserveFramePassive();
    Brain_OnFrameTick();
}

V04_EXPORT int32_t V04_OnCombat(bf1::CombatContext* ctx) noexcept {
    const int32_t ret = Brain_OnCombat(ctx);
    if (bf1::IsValidUserPtr(ctx) && ctx->visible != 0U && ctx->has_any_ammo != 0U) {
        ++bf1::g_v04_cu_stats.visible_frames;
        bool fired = false;
        if (ret != 0 && bf1::IsValidUserPtr(ctx->move_out)) {
            fired = (ctx->move_out->fire != 0U);
        } else if (bf1::IsValidUserPtr(ctx->combat_state)) {
            // enable=0 原版态：看 SC710+0x6F0 (last_fire_tick) 是否在最近 6 ticks (0.2s) 内开火
            const uint64_t now_tick = bf1::g_obs_rt.GetNowTick();
            const uint64_t lft = bf1::g_obs_rt.SafeReadPtr64(ctx->combat_state + bf1::OFF_CS_LAST_FIRE_TICK);
            fired = (now_tick >= lft && (now_tick - lft) <= 6ULL);
        }
        if (!fired) {
            ++bf1::g_v04_cu_stats.visible_no_fire_frames;
            if (ctx->bot_idx >= 0 && ctx->bot_idx < bf1::MAX_BOTS) {
                const bool reloading = bf1::IsValidUserPtr(ctx->move_out) && (ctx->move_out->reload != 0U);
                if (!reloading && ctx->clip > 0) {
                    ++bf1::g_ammo_track[ctx->bot_idx].nofire_streak;
                    if (bf1::g_ammo_track[ctx->bot_idx].nofire_streak >= 15U) {
                        ++bf1::g_v04_cu_stats.stall_streak_frames;
                    }
                } else {
                    bf1::g_ammo_track[ctx->bot_idx].nofire_streak = 0U;
                }
            }
        } else if (ctx->bot_idx >= 0 && ctx->bot_idx < bf1::MAX_BOTS) {
            bf1::g_ammo_track[ctx->bot_idx].nofire_streak = 0U;
        }
        // 按兵种与 Pro 突击统计可见净空帧 (vis=1 & shot_clear=1) 开火率及近身接敌 (<=15m) 占比
        if (ctx->bot_idx >= 0 && ctx->bot_idx < bf1::MAX_BOTS) {
            const int32_t bcls = bf1::g_obs_rt.ReadBotClass(ctx->bot_idx);
            const int32_t brk  = bf1::g_obs_rt.ReadBotRank(ctx->bot_idx);
            const uint8_t sclr = bf1::IsValidUserPtr(ctx->combat_state)
                                     ? static_cast<uint8_t>(bf1::g_obs_rt.SafeReadPtr64(ctx->combat_state + bf1::OFF_CS_SHOT_CLEAR) & 0xFFULL)
                                     : 1U;
            const bool is_close = std::isfinite(ctx->dist) && (ctx->dist > 0.1f) && (ctx->dist <= 15.0f);
            auto rec_bucket = [&](int32_t idx) noexcept {
                auto& bk = bf1::g_v04_class_stats.buckets[idx];
                ++bk.vis_frames;
                if (is_close) ++bk.close_15m_frames;
                if (sclr != 0U) {
                    ++bk.vis_clear_frames;
                    if (fired) ++bk.vis_clear_fire_frames;
                }
            };
            if (bcls >= 0 && bcls <= 3) {
                rec_bucket(bcls);
                if (bcls == 0 && brk >= 120) {
                    rec_bucket(4);
                }
            }
        }
    }
    return ret;
}

V04_EXPORT void V04_OnNativeDamage(int32_t shooter_idx, int32_t victim_idx, uintptr_t victim_soldier, float damage) noexcept {
    bf1::ObserveDamagePassive(shooter_idx, victim_idx, victim_soldier, damage);
    Brain_OnNativeDamage(shooter_idx, victim_idx, victim_soldier, damage);
}

} // extern "C"
