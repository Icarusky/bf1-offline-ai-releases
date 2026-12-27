#include "tactical_phase2.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include "terrain_map.h"
#include "v04_lethal_diag.h"
#include "vu_combat.h"

namespace bf1 {

namespace {

constexpr float kPi    = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

inline float Wrap2PiLocal(float a) noexcept {
    if (!std::isfinite(a)) return 0.0f;
    a = std::fmod(a, kTwoPi);
    if (a < 0.0f) a += kTwoPi;
    return a;
}

inline float WrapPiLocal(float a) noexcept {
    if (!std::isfinite(a)) return 0.0f;
    while (a >  kPi) a -= kTwoPi;
    while (a < -kPi) a += kTwoPi;
    return a;
}

inline float ClampF(float v, float lo, float hi) noexcept {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float SmoothApproachYawLocal(float cur_yaw, float target_yaw, float max_step = 0.32f) noexcept {
    const float tgt = Wrap2PiLocal(target_yaw);
    if (!std::isfinite(cur_yaw)) {
        return tgt;
    }
    const float dy = WrapPiLocal(tgt - cur_yaw);
    return Wrap2PiLocal(cur_yaw + ClampF(dy, -max_step, max_step));
}

inline float Dist2D(const Vec3& a, const Vec3& b) noexcept {
    return std::hypot(a.x - b.x, a.z - b.z);
}

inline uint32_t SplitMix32(uint32_t x) noexcept {
    x += 0x9E3779B9U;
    x = (x ^ (x >> 16)) * 0x85EBCA6BU;
    x = (x ^ (x >> 13)) * 0xC2B2AE35U;
    return x ^ (x >> 16);
}

inline char ToLowerAsciiLocal(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

bool ContainsAsciiCILocal(const char* hay, const char* needle) noexcept {
    if (!hay || !needle || !needle[0]) return false;
    for (size_t i = 0; i < 128 && hay[i] != '\0'; ++i) {
        size_t j = 0;
        while (needle[j] != '\0' && (i + j) < 128 && hay[i + j] != '\0' &&
               ToLowerAsciiLocal(hay[i + j]) == ToLowerAsciiLocal(needle[j])) {
            ++j;
        }
        if (needle[j] == '\0') return true;
    }
    return false;
}

bool HasCloseEnemyWithin(int32_t self_idx,
                         const BotSnapshot& self,
                         const L1Director& l1,
                         float radius_m,
                         const TargetingAggroSystem* targeting = nullptr) noexcept {
    // v0.4 返工: 同步检测实时可见交火目标 + CandidateArray（含人类玩家！），彻底根治人类贴脸时切炸药/封烟按死 fire=0！
    if (self.visible != 0U && self.combat_state != 0U &&
        std::fabs(self.combat_target_pos.y - self.pos.y) <= 3.5f &&
        Dist2D(self.pos, self.combat_target_pos) < radius_m) {
        return true;
    }
    if (targeting != nullptr && targeting->HasCloseEnemyCandidate(self.team, self.pos, radius_m)) {
        return true;
    }
    const int32_t bot_cnt = l1.GetCachedBotCount();
    for (int32_t i = 0; i < bot_cnt && i < MAX_BOTS; ++i) {
        if (i == self_idx) continue;
        const BotSnapshot& e = l1.GetCachedBot(i);
        if (!e.valid || !e.alive || e.team == self.team || (e.team != 1 && e.team != 2)) continue;
        if (std::fabs(e.pos.y - self.pos.y) <= 3.0f && Dist2D(self.pos, e.pos) < radius_m) {
            return true;
        }
    }
    return false;
}

// 计算本局地图旗点中位最近邻 2D 间距（自动区分要塞/极小图 <=95m、中图 95..155m、大图 >155m，抗老家离群点干扰）
// 行动模式下仅按当前活跃扇区旗点计算（单旗或 >=90m 视为非紧凑常规/开阔图，绝不误砍烟雾）
float ComputeMapMedianFlagSpacing(const L1Director& l1) noexcept {
    const int32_t gcnt = l1.GetCachedGoalCount();
    if (gcnt < 2) return 160.0f;
    const bool ops_mode = l1.IsOperationsMode();
    const uint64_t act_mask = ops_mode ? l1.GetOpsActiveGoalMask() : 0ULL;
    float nn[MAX_GOALS]{};
    int32_t valid_n = 0;
    Vec3 pts[MAX_GOALS]{};
    for (int32_t g = 0; g < gcnt && g < MAX_GOALS; ++g) {
        if (ops_mode && act_mask != 0ULL && ((act_mask >> static_cast<uint32_t>(g)) & 1ULL) == 0ULL) {
            continue;
        }
        const GoalInfo& gi = l1.GetCachedGoal(g);
        if (gi.valid && std::isfinite(gi.pos.x) && std::isfinite(gi.pos.z)) {
            pts[valid_n++] = gi.pos;
        }
    }
    if (valid_n < 2) return ops_mode ? 160.0f : 140.0f;
    for (int32_t i = 0; i < valid_n; ++i) {
        float best = 1e9f;
        for (int32_t j = 0; j < valid_n; ++j) {
            if (i == j) continue;
            const float d = Dist2D(pts[i], pts[j]);
            if (d > 1.0f && d < best) best = d;
        }
        nn[i] = (best < 1e8f) ? best : 160.0f;
    }
    std::sort(nn, nn + valid_n);
    return nn[valid_n / 2];
}

uint64_t g_ops_atk_last_smoke_tick[3]{0ULL, 0ULL, 0ULL};

// Stage 4 Wave 2B (专题 E.2): 窄口高热区 12m x 180t (6.0s) 队级 1 人 Breach 破门互斥锁
struct BreachChokepointLock {
    Vec3     pos{};
    uint64_t until_tick = 0ULL;
    int32_t  bot_idx    = -1;
};
BreachChokepointLock g_breach_lock[3]{};

// Stage 4 Wave 2B (专题 A-6): rank 20..60 贴脸 <=7m 空仓拟人停顿起始帧追踪
uint64_t g_sidearm_empty_since_tick[MAX_BOTS]{};

bool HasFriendlyNearPoint(int32_t self_idx,
                          int32_t my_team,
                          const Vec3& pt,
                          const L1Director& l1,
                          float radius_m) noexcept {
    const int32_t bot_cnt = l1.GetCachedBotCount();
    for (int32_t i = 0; i < bot_cnt && i < MAX_BOTS; ++i) {
        if (i == self_idx) continue;
        const BotSnapshot& f = l1.GetCachedBot(i);
        if (!f.valid || !f.alive || f.team != my_team) continue;
        if (std::fabs(f.pos.y - pt.y) <= 3.5f && Dist2D(f.pos, pt) < radius_m) {
            return true;
        }
    }
    return false;
}

// 寻找背离落点的安全后撤方向（问题 3: 升级为 8 向 NavMesh 开口撤离 + 卡住翻向；无 .nav 兼容原背离方向）
bool ChooseSafeRetreatDir(const Vec3& self_pos,
                          const Vec3& drop_pos,
                          bool has_nav,
                          const NavMeshHeader& hdr,
                          float& out_dx,
                          float& out_dz,
                          bool has_stuck_dir = false,
                          float stuck_dx = 0.0f,
                          float stuck_dz = 0.0f) noexcept {
    float bx = self_pos.x - drop_pos.x;
    float bz = self_pos.z - drop_pos.z;
    const float blen = std::hypot(bx, bz);
    if (blen < 0.05f) {
        bx = 0.0f;
        bz = -1.0f;
    } else {
        bx /= blen;
        bz /= blen;
    }
    if (!has_nav) {
        if (has_stuck_dir && (bx * stuck_dx + bz * stuck_dz) > 0.70f) {
            // 无 .nav 时若正后撤卡住，顺时针切 90° 侧向逃生
            out_dx = -bz;
            out_dz =  bx;
        } else {
            out_dx = bx;
            out_dz = bz;
        }
        return true;
    }
    // 8 方向罗盘采样 (0°, ±45°, ±90°, ±135°, 180°)，综合 2.5m/4.5m 可行走性 + 远离落点裕度 + 防卡住方向惩罚
    constexpr float kAngles[8] = {
        0.0f, 0.785398f, -0.785398f, 1.570796f, -1.570796f, 2.356194f, -2.356194f, kPi
    };
    bool found_any = false;
    float best_score = -1e9f;
    float best_dx = bx;
    float best_dz = bz;
    for (int i = 0; i < 8; ++i) {
        const float ca = std::cos(kAngles[i]);
        const float sa = std::sin(kAngles[i]);
        const float rx = bx * ca - bz * sa;
        const float rz = bx * sa + bz * ca;
        const NavCellSample s1 = TerrainMap::SampleAt(hdr, self_pos.x + rx * 2.5f, self_pos.y, self_pos.z + rz * 2.5f);
        const bool w1 = s1.valid && s1.walkable && std::fabs(s1.height - self_pos.y) <= 2.2f;
        if (!w1) {
            continue;
        }
        const NavCellSample s2 = TerrainMap::SampleAt(hdr, self_pos.x + rx * 4.5f, self_pos.y, self_pos.z + rz * 4.5f);
        const bool w2 = s2.valid && s2.walkable && std::fabs(s2.height - self_pos.y) <= 2.2f;
        const Vec3 cand{self_pos.x + rx * 4.5f, self_pos.y, self_pos.z + rz * 4.5f};
        const float dist_from_drop = Dist2D(cand, drop_pos);
        const float walk_bonus = w2 ? 10.0f : 3.0f;
        const float angle_pen  = std::fabs(kAngles[i]) * 1.4f;
        float stuck_pen = 0.0f;
        if (has_stuck_dir && (rx * stuck_dx + rz * stuck_dz) > 0.70f) {
            stuck_pen = 12.0f;
        }
        const float score = walk_bonus + dist_from_drop * 1.5f - angle_pen - stuck_pen;
        if (!found_any || score > best_score) {
            found_any  = true;
            best_score = score;
            best_dx    = rx;
            best_dz    = rz;
        }
    }
    if (found_any) {
        out_dx = best_dx;
        out_dz = best_dz;
        return true;
    }
    return false;
}

float CalcATGrenadePitch(float dist2d, float dy) noexcept {
    const float d = ClampF(std::isfinite(dist2d) ? dist2d : 14.0f, 4.0f, 30.0f);
    const float safe_dy = std::isfinite(dy) ? dy : 0.0f;
    // BF1 反坦克集束手雷初速约 21.5m/s, 重力约 11.5m/s^2
    const float sin_2theta = ClampF((d * 11.5f) / (21.5f * 21.5f), 0.08f, 0.96f);
    const float base_pitch = 0.5f * std::asin(sin_2theta);
    const float elev = std::atan2(safe_dy, d) * 0.85f;
    return ClampF(base_pitch + elev, -0.25f, 0.85f);
}

uint8_t QueryThreatHeatAt(const uint8_t* team_threat_heat, int32_t heat_dim, const Vec3& pos) noexcept {
    if (team_threat_heat == nullptr || heat_dim <= 0 || !std::isfinite(pos.x) || !std::isfinite(pos.z)) {
        return 0U;
    }
    const int32_t half_dim = heat_dim / 2;
    const int32_t mask     = heat_dim - 1;
    const int32_t cx = (static_cast<int32_t>(std::floor(pos.x * 0.125f)) + half_dim) & mask;
    const int32_t cz = (static_cast<int32_t>(std::floor(pos.z * 0.125f)) + half_dim) & mask;
    return team_threat_heat[cz * heat_dim + cx];
}

const VehicleTarget* FindVehicleByEntity(const VehicleTarget* list, int32_t cnt, uintptr_t entity) noexcept {
    if (list == nullptr || cnt <= 0 || entity == 0ULL) return nullptr;
    for (int32_t i = 0; i < cnt; ++i) {
        if (list[i].entity_ptr == entity && list[i].hp > 0.0f) {
            return &list[i];
        }
    }
    return nullptr;
}

} // namespace

float CalcHeadingYaw(float dx, float dz) noexcept {
    if (!std::isfinite(dx) || !std::isfinite(dz) || (dx * dx + dz * dz) < 1e-8f) {
        return 0.0f;
    }
    return Wrap2PiLocal(std::atan2(-dx, dz));
}

float CalcFlarePitch(float dist2d, float dy) noexcept {
    const float d = ClampF(std::isfinite(dist2d) ? dist2d : 25.0f, 10.0f, 60.0f);
    const float safe_dy = std::isfinite(dy) ? dy : 0.0f;
    const float sin_2theta = ClampF((d * 10.5f) / 625.0f, 0.15f, 0.96f);
    const float base_pitch = 0.5f * std::asin(sin_2theta) + 0.10f;
    const float elev = std::atan2(safe_dy, d) * 0.7f;
    return ClampF(base_pitch + elev, 0.18f, 0.82f);
}

bool SolveGrenadeParabolicPitch(float dist2d,
                                float dy_feet,
                                float vy,
                                float vz,
                                float gravity,
                                float& out_pitch) noexcept {
    out_pitch = 0.28f;
    if (!std::isfinite(dist2d) || dist2d < 1.0f || !std::isfinite(dy_feet)) {
        return false;
    }
    float safe_vy = std::isfinite(vy) ? vy : 3.0f;
    float safe_vz = std::isfinite(vz) ? vz : 20.0f;
    float v = std::hypot(safe_vz, safe_vy);
    if (!std::isfinite(v) || v < 5.0f || v > 60.0f) {
        safe_vy = 3.0f;
        safe_vz = 20.0f;
        v = std::hypot(safe_vz, safe_vy);
    }
    const float raw_g = std::isfinite(gravity) ? std::fabs(gravity) : 11.5f;
    const float g = ClampF(raw_g, 1.0f, 60.0f);

    // 精确复刻 bf1bot.dll @ 0x1800A3CA0:
    // dy = target.y - self.y - 1.45f, disc = v^4 - g*(g*d^2 + 2*dy*v^2)
    // theta = atan2(v^2 - sqrt(disc), g*d), pitch = theta - atan2(vy, vz)
    const float v2 = v * v;
    const float dy = dy_feet - 1.45f;
    const float gd = g * dist2d;
    const float disc = (v2 * v2) - g * (gd * dist2d + 2.0f * dy * v2);
    const float throw_bias = std::atan2(safe_vy, safe_vz);
    if (!std::isfinite(disc) || disc < 0.0f) {
        out_pitch = ClampF(0.7854f - throw_bias, -0.35f, 0.85f);
        return false;
    }
    const float theta = std::atan2(v2 - std::sqrt(disc), gd);
    const float pitch = theta - throw_bias;
    if (!std::isfinite(pitch)) {
        return false;
    }
    out_pitch = ClampF(pitch, -0.45f, 0.90f);
    return true;
}

HeavyHitAction RollHeavyHitAction(const HeavyHitInput& in, uint32_t seed) noexcept {
    const bool over_range = (in.dist_m > in.max_eff_range);

    // 0. Stage 2 (S2-2): 支援兵处于 ProneBipod 或 CoverBipod（架枪态）且未濒死 (>=25HP)：严禁被重创拆架！
    if ((in.in_prone_bipod || (in.bot_class == 2 && in.bipod_supported)) && in.hp >= 25.0f) {
        return over_range ? HeavyHitAction::None : HeavyHitAction::Fight;
    }

    // 1. 开阔地无可用掩体：按兵种与距离随机分化反应，不再全部退化为 None 盲目跑路
    if (!in.has_nearby_cover) {
        if (over_range) {
            // 超出有效射程绝对禁 Fight（保 CU 命中率）：有烟必封烟，无烟则蛇形规避脱战
            return in.can_native_smoke ? HeavyHitAction::Smoke : HeavyHitAction::Evade;
        }

        int32_t w_fight = 50;
        int32_t w_smoke = 0;
        int32_t w_evade = 0;
        if (in.bot_class == 2) {
            // 支援兵：高概率原地趴地架枪反压制，小概率封烟/机动
            if (in.hp > 35.0f || in.bipod_supported) {
                w_fight = 70;
                w_smoke = in.can_native_smoke ? 15 : 0;
                w_evade = in.bipod_supported ? 0 : 15;
            } else {
                w_fight = 30;
                w_smoke = in.can_native_smoke ? 45 : 0;
                w_evade = 25;
            }
        } else if (in.bot_class == 3) {
            // 侦察兵：高概率停跑反狙/对枪，低血量提高封烟与规避权重
            if (in.hp > 40.0f) {
                w_fight = 75;
                w_smoke = in.can_native_smoke ? 15 : 0;
                w_evade = 10;
            } else {
                w_fight = 35;
                w_smoke = in.can_native_smoke ? 40 : 0;
                w_evade = 25;
            }
        } else if (in.bot_class == 1) {
            // 医疗兵：射程内以停跑点射对枪与封烟自保为主
            if (in.hp > 45.0f) {
                w_fight = 55;
                w_smoke = in.can_native_smoke ? 35 : 0;
                w_evade = 10;
            } else {
                w_fight = 25;
                w_smoke = in.can_native_smoke ? 55 : 0;
                w_evade = 20;
            }
        } else {
            // 突击兵：有烟高概率封烟推进/脱身，无烟时高血量反击、残血分化规避
            if (in.can_native_smoke) {
                w_smoke = (in.hp <= 35.0f) ? 70 : 60;
                w_fight = (in.hp <= 35.0f) ? 15 : 25;
                w_evade = 15;
            } else {
                w_fight = (in.hp <= 45.0f) ? 55 : 100;
                w_evade = (in.hp <= 45.0f) ? 45 : 0;
            }
        }

        const int32_t open_total = w_fight + w_smoke + w_evade;
        if (open_total <= 0) {
            return HeavyHitAction::Fight;
        }
        const int32_t roll = static_cast<int32_t>(SplitMix32(seed) % static_cast<uint32_t>(open_total));
        if (roll < w_fight) {
            return HeavyHitAction::Fight;
        }
        if (roll < w_fight + w_smoke) {
            return HeavyHitAction::Smoke;
        }
        return HeavyHitAction::Evade;
    }

    int32_t w_fight = 35;
    int32_t w_cover = 45;
    int32_t w_smoke = in.can_native_smoke ? 20 : 0;

    // 2. 超过本武器有效射程：严禁乱打压制（红队 P0-7 保 CU 命中率）
    if (over_range) {
        w_fight = 0;
        w_cover += 25;
        if (in.can_native_smoke) w_smoke += 10;
    } else {
        // 侦察兵 (3) 或 医疗 SLR (1) 射程内有强反打能力
        if (in.bot_class == 3 || in.bot_class == 1) {
            w_fight += 25;
            w_cover -= 10;
            if (in.can_native_smoke) w_smoke -= 5;
        }
        // 支援兵已架枪大概率火力压制反打
        if (in.bipod_supported) {
            w_fight += 30;
            w_cover -= 15;
            if (in.can_native_smoke) w_smoke -= 10;
        }
        // 枪手已可见且在前方 35° 内顺手反打
        if (in.shooter_visible && std::fabs(in.angle_to_shooter_rad) <= 0.61f) {
            w_fight += 15;
            w_cover -= 10;
            if (in.can_native_smoke) w_smoke -= 5;
        }
    }

    // 3. 濒死低血量更倾向活命，但射程内仍保留搏命反打概率
    if (in.hp <= 35.0f) {
        if (!over_range) w_fight -= 15;
        w_cover += 20;
        if (in.can_native_smoke) w_smoke += 10;
    }

    if (w_fight < 0) w_fight = 0;
    if (w_cover < 0) w_cover = 0;
    if (w_smoke < 0) w_smoke = 0;

    const int32_t total = w_fight + w_cover + w_smoke;
    if (total <= 0) {
        return over_range ? HeavyHitAction::None : HeavyHitAction::Fight;
    }

    const int32_t roll = static_cast<int32_t>(SplitMix32(seed) % static_cast<uint32_t>(total));
    if (roll < w_fight) {
        return HeavyHitAction::Fight;
    }
    if (roll < w_fight + w_cover) {
        return HeavyHitAction::Cover;
    }
    return HeavyHitAction::Smoke;
}

void TacticalPhase2::Reset() noexcept {
    g_ops_atk_last_smoke_tick[0] = 0ULL;
    g_ops_atk_last_smoke_tick[1] = 0ULL;
    g_ops_atk_last_smoke_tick[2] = 0ULL;
    for (int32_t t = 0; t < 3; ++t) {
        g_breach_lock[t] = BreachChokepointLock{};
    }
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        g_sidearm_empty_since_tick[i] = 0ULL;
        ResetBot(i);
    }
    for (int32_t z = 0; z < MAX_FLARE_ZONES; ++z) {
        flare_zones_[z] = ActiveFlareZone{};
    }
    flare_zone_cursor_ = 0;
    last_team_lethal_tick_[0] = last_team_lethal_tick_[1] = last_team_lethal_tick_[2] = 0ULL;
    dot_cache_cnt_      = 0;
    dot_cache_tick_     = 0ULL;
    dot_cache_valid_    = false;
    cached_nav_ptr_     = nullptr;
    cached_nav_tick_    = 0ULL;
    cached_nav_valid_   = false;
    b_ray_calls_window_ = 0ULL;
}

bool TacticalPhase2::ResolveNavHeader(const void* nav_ptr, NavMeshHeader& out_hdr, uint64_t now_tick) noexcept {
    if (nav_ptr == nullptr) return false;
    if (cached_nav_valid_ && cached_nav_ptr_ == nav_ptr && cached_nav_tick_ == now_tick) {
        out_hdr = cached_nav_hdr_;
        return true;
    }
    if (TerrainMap::ReadHeader(nav_ptr, out_hdr)) {
        cached_nav_ptr_   = nav_ptr;
        cached_nav_hdr_   = out_hdr;
        cached_nav_tick_  = now_tick;
        cached_nav_valid_ = true;
        return true;
    }
    return false;
}

void TacticalPhase2::ResetBot(int32_t bot_idx) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) return;
    flare_[bot_idx]                       = BotFlareState{};
    custom_flare_[bot_idx]                = BotCustomFlareState{};
    heavy_[bot_idx]                       = BotHeavyHitState{};
    dyn_[bot_idx]                         = BotAssaultGadgetState{};
    smoke_[bot_idx]                       = BotCustomSmokeState{};
    evade_[bot_idx]                       = BotHazardEvadeState{};
    sidearm_[bot_idx]                     = BotSidearmSwapState{};
    g_sidearm_empty_since_tick[bot_idx]   = 0ULL;
    medic_heal_after_smoke_until_[bot_idx] = 0ULL;
}

void TacticalPhase2::RefreshDotCacheIfNeeded(const IBf1Runtime& rt, uint64_t now_tick) noexcept {
    if (dot_cache_valid_ && dot_cache_tick_ == now_tick) {
        return;
    }
    dot_cache_cnt_   = rt.ReadDotHazards(dot_cache_, static_cast<int32_t>(MAX_DOT_ENTRIES));
    dot_cache_tick_  = now_tick;
    dot_cache_valid_ = true;
}

bool TacticalPhase2::HasFriendlyFlareNear(int32_t team,
                                          const Vec3& pt,
                                          float radius_m,
                                          uint64_t now_tick) const noexcept {
    for (int32_t i = 0; i < MAX_FLARE_ZONES; ++i) {
        const ActiveFlareZone& z = flare_zones_[i];
        if (z.team == team && now_tick < z.expire_tick) {
            if (Dist2D(z.pos, pt) <= radius_m && std::fabs(z.pos.y - pt.y) <= 10.0f) {
                return true;
            }
        }
    }
    return false;
}

void TacticalPhase2::AddFriendlyFlareZone(int32_t team, const Vec3& pos, uint64_t now_tick) noexcept {
    ActiveFlareZone& slot = flare_zones_[flare_zone_cursor_];
    slot.pos         = pos;
    slot.team        = team;
    slot.expire_tick = now_tick + 480ULL; // 16.0s @30Hz
    flare_zone_cursor_ = (flare_zone_cursor_ + 1) % MAX_FLARE_ZONES;
}

bool TacticalPhase2::ProcessCustomFlareOnBotMove(int32_t bot_idx,
                                                 BotMoveOut* mo,
                                                 uint8_t door_or_vault_active,
                                                 IBf1Runtime& rt,
                                                 const L1Director& l1,
                                                 BrainSharedState& shared,
                                                 uint64_t now_tick,
                                                 const TargetingAggroSystem* targeting) noexcept {
    BotCustomFlareState& cf = custom_flare_[bot_idx];
    const bool enabled = (shared.enable != 0U) && ((shared.phase2_flags & kPhase2FlagCustomFlare) != 0U);

    BotSnapshot self = l1.GetCachedBot(bot_idx);
    if (!self.valid || self.bot_idx != bot_idx) {
        if (!rt.ReadBotSnapshot(bot_idx, self, shared.guard_skips)) {
            if (cf.phase != CustomFlarePhase::Idle) cf = BotCustomFlareState{};
            return false;
        }
    }
    if (!self.valid || !self.alive) {
        if (cf.phase != CustomFlarePhase::Idle) cf = BotCustomFlareState{};
        return false;
    }

    if (!enabled) {
        if (cf.phase != CustomFlarePhase::Idle) {
            rt.PulseWeaponSlot(bot_idx, 0);
            mo->fire   = 0U;
            mo->ads    = 0U;
            mo->reload = 0U;
            cf = BotCustomFlareState{};
        }
        return false;
    }

    auto enter_restore = [&](uint64_t cd_ticks) noexcept {
        cf.phase            = CustomFlarePhase::RestorePrimary;
        cf.phase_enter_tick = now_tick;
        cf.last_pulse_tick  = 0ULL;
        cf.pending_cd_ticks = cd_ticks;
    };

    // ================= 1. 活跃状态机 (Switching -> WaitReady -> FireHold -> RestorePrimary) =================
    if (cf.phase != CustomFlarePhase::Idle) {
        const uint64_t elapsed = (now_tick >= cf.phase_enter_tick) ? (now_tick - cf.phase_enter_tick) : 0ULL;
        const uintptr_t active_csw = rt.ReadBotActiveWeaponPtr(bot_idx);

        mo->fire   = 0U;
        mo->ads    = 0U;
        mo->reload = 0U;
        mo->sprint = 0U;

        if (cf.phase == CustomFlarePhase::Switching) {
            // 移动协同：允许低速顺向走动或微侧移，降低罚站阵亡率；平滑转角防止接敌切信号弹单帧 180° 甩头
            const float sm_cf_y = SmoothApproachYawLocal(self.yaw, cf.aim_yaw, 0.45f);
            mo->forward = ClampF(mo->forward, -0.45f, 0.45f);
            mo->strafe  = ClampF(mo->strafe, -0.45f, 0.45f);
            mo->yaw     = sm_cf_y;
            mo->pitch   = cf.aim_pitch;
            rt.WriteEntryYaw(bot_idx, sm_cf_y);

            if (HasCloseEnemyWithin(bot_idx, self, l1, 10.0f, targeting) || elapsed >= 36ULL) {
                enter_restore(90ULL);
                return true;
            }
            if (active_csw != 0ULL && active_csw == cf.flare_csw_ptr) {
                uintptr_t tmp_csw = 0ULL;
                int32_t clip = 0, reserve = 0;
                if (rt.ReadSlotWeaponInfo(bot_idx, cf.flare_slot, tmp_csw, clip, reserve) && (clip + reserve) > 0) {
                    cf.ammo_before      = clip + reserve;
                    cf.phase            = CustomFlarePhase::WaitReady;
                    cf.phase_enter_tick = now_tick;
                } else {
                    enter_restore(90ULL);
                }
                return true;
            }
            if (cf.last_pulse_tick == 0ULL || now_tick >= cf.last_pulse_tick + 6ULL) {
                rt.PulseWeaponSlot(bot_idx, cf.flare_slot);
                cf.last_pulse_tick = now_tick;
            }
            return true;
        }

        if (cf.phase == CustomFlarePhase::WaitReady) {
            const float sm_cf_y = SmoothApproachYawLocal(self.yaw, cf.aim_yaw, 0.45f);
            mo->forward = ClampF(mo->forward, -0.45f, 0.45f);
            mo->strafe  = ClampF(mo->strafe, -0.45f, 0.45f);
            mo->yaw     = sm_cf_y;
            mo->pitch   = cf.aim_pitch;
            rt.WriteEntryYaw(bot_idx, sm_cf_y);

            if (HasCloseEnemyWithin(bot_idx, self, l1, 10.0f, targeting) ||
                (active_csw != 0ULL && active_csw != cf.flare_csw_ptr)) {
                enter_restore(90ULL);
                return true;
            }
            // 等待至少 15t 部署动画并校验 IsWeaponReady(BF1+0x8BEAAC0)，或 30t 兜底进 FireHold
            const bool ready = (elapsed >= 15ULL && rt.IsWeaponReady(bot_idx, cf.flare_slot)) || (elapsed >= 30ULL);
            if (ready) {
                cf.phase            = CustomFlarePhase::FireHold;
                cf.phase_enter_tick = now_tick;
            }
            return true;
        }

        if (cf.phase == CustomFlarePhase::FireHold) {
            const float sm_cf_y = SmoothApproachYawLocal(self.yaw, cf.aim_yaw, 0.45f);
            mo->forward = 0.0f;
            mo->strafe  = 0.0f;
            mo->yaw     = sm_cf_y;
            mo->pitch   = cf.aim_pitch;
            rt.WriteEntryYaw(bot_idx, sm_cf_y);

            // CU 零回归铁律：写 mo->fire = 1 前强制二次核验 active_csw == flare_csw_ptr！
            if (active_csw == 0ULL || active_csw != cf.flare_csw_ptr) {
                uintptr_t tmp_csw = 0ULL;
                int32_t clip = 0, reserve = 0;
                if (rt.ReadSlotWeaponInfo(bot_idx, cf.flare_slot, tmp_csw, clip, reserve) &&
                    (clip + reserve) < cf.ammo_before) {
                    AddFriendlyFlareZone(self.team, cf.est_drop_pos, now_tick);
                    ++shared.custom_flare_fired;
                    ++shared.flare_redirected;
                    enter_restore(cf.short_cd ? 300ULL : 450ULL);
                } else {
                    enter_restore(90ULL);
                }
                mo->fire = 0U;
                return true;
            }

            uintptr_t tmp_csw = 0ULL;
            int32_t clip = 0, reserve = 0;
            if (rt.ReadSlotWeaponInfo(bot_idx, cf.flare_slot, tmp_csw, clip, reserve)) {
                if ((clip + reserve) < cf.ammo_before) {
                    // 扣弹确认真实发射！登记 16 槽照明区并转切回主武器
                    AddFriendlyFlareZone(self.team, cf.est_drop_pos, now_tick);
                    ++shared.custom_flare_fired;
                    ++shared.flare_redirected;
                    enter_restore(cf.short_cd ? 300ULL : 450ULL);
                    return true;
                }
                if (clip == 0 && reserve > 0) {
                    mo->reload = 1U;
                    mo->fire   = 0U;
                } else if (active_csw == cf.flare_csw_ptr) {
                    mo->fire = 1U;
                }
            } else if (active_csw == cf.flare_csw_ptr) {
                mo->fire = 1U;
            }

            if (elapsed >= 45ULL) {
                mo->fire = 0U;
                enter_restore(90ULL);
            }
            return true;
        }

        if (cf.phase == CustomFlarePhase::RestorePrimary) {
            const bool back_on_primary = (cf.slot0_csw_ptr != 0ULL && active_csw == cf.slot0_csw_ptr);
            if (back_on_primary || elapsed >= 36ULL) {
                const int32_t saved_slot = cf.flare_slot;
                const uint64_t saved_scan = cf.last_slot_scan;
                const uint64_t next_cd = now_tick + cf.pending_cd_ticks;
                cf = BotCustomFlareState{};
                cf.flare_slot     = saved_slot;
                cf.last_slot_scan = saved_scan;
                cf.cd_until_tick  = next_cd;
                return false;
            }
            if (cf.last_pulse_tick == 0ULL || now_tick >= cf.last_pulse_tick + 6ULL) {
                rt.PulseWeaponSlot(bot_idx, 0);
                cf.last_pulse_tick = now_tick;
            }
            return true;
        }
    }

    // ================= 2. IDLE 评估（仅侦察兵 bot_class == 3，每 15t 评估一次） =================
    if (self.bot_class != 3 || door_or_vault_active != 0U || now_tick < cf.cd_until_tick) {
        return false;
    }

    // 每 30t 扫一次 slot 2 / 5 定位 U_FlareGun (排除闪光弹 Flash)
    if (cf.last_slot_scan == 0ULL || now_tick >= cf.last_slot_scan + 30ULL) {
        cf.last_slot_scan = now_tick;
        cf.flare_slot     = -1;
        char name_buf[128]{};
        const int32_t probe_slots[2] = {2, 5};
        for (int s = 0; s < 2; ++s) {
            if (rt.ReadWeaponAssetName(bot_idx, probe_slots[s], name_buf, sizeof(name_buf)) &&
                ContainsAsciiCILocal(name_buf, "flaregun") &&
                !ContainsAsciiCILocal(name_buf, "flash")) {
                cf.flare_slot = probe_slots[s];
                break;
            }
        }
    }
    if (cf.flare_slot < 0) {
        return false;
    }

    if (cf.last_eval_tick != 0ULL && now_tick < cf.last_eval_tick + 15ULL) {
        return false;
    }
    cf.last_eval_tick = now_tick;

    // 避免近身贴脸 (<14m) 交火时掏信号枪白给
    if (self.visible != 0U && HasCloseEnemyWithin(bot_idx, self, l1, 14.0f, targeting)) {
        return false;
    }
    // 若原生 Support 恰在收尾 phase 3/4 (kind==5) 或其他任务，暂不抢槽
    SupportTaskView stv{};
    if (rt.ReadSupportTaskView(bot_idx, stv) && stv.kind != 0U) {
        return false;
    }
    if (rt.GetBotRaycastBudget(bot_idx) < 2U || rt.IsRaycastBudgetExhausted() != 0U) {
        return false;
    }

    uintptr_t flare_csw = 0ULL;
    int32_t clip = 0, reserve = 0;
    if (!rt.ReadSlotWeaponInfo(bot_idx, cf.flare_slot, flare_csw, clip, reserve) ||
        flare_csw == 0ULL || (clip + reserve) <= 0) {
        return false;
    }
    uintptr_t slot0_csw = 0ULL;
    int32_t s0_clip = 0, s0_res = 0;
    rt.ReadSlotWeaponInfo(bot_idx, 0, slot0_csw, s0_clip, s0_res);

    // 扫描 12..65m 敌群，未标记 3x 权重、12m 聚类取质心，避开 22m 内已有己方照明区
    Vec3 chosen_pos{};
    bool found_target = false;
    int32_t best_unspotted_cnt = 0;
    float best_score = -1.0f;
    int32_t best_idx = -1;

    const int32_t bot_cnt = l1.GetCachedBotCount();
    // P0-2: 懒缓存每个候选敌军的 IsSoldierSpotted 结果，消灭 i x j 双重循环内的 O(N^2) 重复查询（每人最多查 1 次）
    int8_t spot_cache[MAX_BOTS];
    for (int32_t k = 0; k < bot_cnt && k < MAX_BOTS; ++k) {
        spot_cache[k] = -1;
    }
    auto is_enemy_spotted = [&](int32_t idx) noexcept -> bool {
        if (idx < 0 || idx >= MAX_BOTS) return false;
        if (spot_cache[idx] >= 0) return (spot_cache[idx] != 0);
        const uintptr_t sol = rt.ReadBotSoldierPtr(idx);
        const bool sp = (sol != 0ULL) && rt.IsSoldierSpotted(sol);
        spot_cache[idx] = sp ? 1 : 0;
        return sp;
    };

    for (int32_t i = 0; i < bot_cnt && i < MAX_BOTS; ++i) {
        const BotSnapshot& e = l1.GetCachedBot(i);
        if (!e.valid || !e.alive || e.team == self.team || (e.team != 1 && e.team != 2)) {
            continue;
        }
        const float d = Dist2D(self.pos, e.pos);
        if (d < 12.0f || d > 65.0f || std::fabs(e.pos.y - self.pos.y) > 18.0f) {
            continue;
        }
        if (HasFriendlyFlareNear(self.team, e.pos, 22.0f, now_tick)) {
            continue;
        }
        const bool e_spotted = is_enemy_spotted(i);
        float weight_sum = e_spotted ? 1.0f : 3.0f; // 未标记 3x 权重
        int32_t unspot_cnt = e_spotted ? 0 : 1;
        for (int32_t j = 0; j < bot_cnt && j < MAX_BOTS; ++j) {
            if (j == i) continue;
            const BotSnapshot& o = l1.GetCachedBot(j);
            if (!o.valid || !o.alive || o.team != e.team) continue;
            if (Dist2D(e.pos, o.pos) <= 12.0f && std::fabs(o.pos.y - e.pos.y) <= 8.0f) {
                const bool o_spotted = is_enemy_spotted(j);
                weight_sum += o_spotted ? 1.0f : 3.0f;
                if (!o_spotted) ++unspot_cnt;
            }
        }
        const float w_dist = (d >= 20.0f && d <= 50.0f) ? 1.0f : 0.7f;
        const float score = weight_sum * w_dist;
        if (score > best_score) {
            best_score         = score;
            best_idx           = i;
            best_unspotted_cnt = unspot_cnt;
        }
    }

    if (best_idx >= 0) {
        const BotSnapshot& center_e = l1.GetCachedBot(best_idx);
        float sx = 0.0f, sy = 0.0f, sz = 0.0f, wtot = 0.0f;
        for (int32_t j = 0; j < bot_cnt && j < MAX_BOTS; ++j) {
            const BotSnapshot& o = l1.GetCachedBot(j);
            if (!o.valid || !o.alive || o.team != center_e.team) continue;
            if (j == best_idx || (Dist2D(center_e.pos, o.pos) <= 12.0f && std::fabs(o.pos.y - center_e.pos.y) <= 8.0f)) {
                const bool o_spotted = is_enemy_spotted(j);
                const float w = o_spotted ? 1.0f : 3.0f;
                sx += o.pos.x * w;
                sy += o.pos.y * w;
                sz += o.pos.z * w;
                wtot += w;
            }
        }
        if (wtot > 0.0f) {
            chosen_pos.x = sx / wtot;
            chosen_pos.y = sy / wtot;
            chosen_pos.z = sz / wtot;
            found_target = true;
        }
    }

    // 兜底：无敌群时若 15..55m 内有己方未照明的争议/敌方旗点，朝旗点发射照明
    if (!found_target) {
        const int32_t goal_cnt = rt.GetGoalCount();
        float best_gd = 9999.0f;
        for (int32_t g = 0; g < goal_cnt && g < MAX_GOALS; ++g) {
            GoalInfo gi{};
            if (!rt.ReadGoal(g, gi, shared.guard_skips) || !gi.valid) continue;
            if (gi.owner == self.team && gi.progress >= 95.0f) continue;
            const float dg = Dist2D(self.pos, gi.pos);
            if (dg < 15.0f || dg > 55.0f || std::fabs(gi.pos.y - self.pos.y) > 15.0f) continue;
            if (HasFriendlyFlareNear(self.team, gi.pos, 22.0f, now_tick)) continue;
            if (dg < best_gd) {
                best_gd      = dg;
                chosen_pos   = gi.pos;
                found_target = true;
            }
        }
    }

    if (!found_target) {
        return false;
    }

    const float dx = chosen_pos.x - self.pos.x;
    const float dz = chosen_pos.z - self.pos.z;
    const float dy = chosen_pos.y - self.pos.y;
    const float d2 = std::hypot(dx, dz);
    if (d2 < 2.0f) {
        return false;
    }
    const float aim_yaw = CalcHeadingYaw(dx, dz);
    float aim_pitch     = CalcFlarePitch(d2, dy);

    // 室内外双射线预检（出手切槽前完成！面壁直接放弃，0 切槽浪费、0 卡枪）
    const uintptr_t self_sol = rt.ReadBotSoldierPtr(bot_idx);
    const Vec3 eye{self.pos.x, self.pos.y + 1.65f, self.pos.z};
    const Vec3 sky_up{eye.x, eye.y + 3.5f, eye.z};
    const bool sky_clear = (TrackedRaycast(rt, bot_idx, eye, sky_up, self_sol, 0ULL) != 0U);
    const float sy1 = std::sin(aim_yaw);
    const float cy1 = std::cos(aim_yaw);
    if (sky_clear) {
        const float cp1 = std::cos(aim_pitch);
        const float sp1 = std::sin(aim_pitch);
        const Vec3 end_fwd{
            eye.x + (-sy1 * cp1) * 3.5f,
            eye.y + sp1 * 3.5f,
            eye.z + ( cy1 * cp1) * 3.5f
        };
        const bool fwd_clear = (TrackedRaycast(rt, bot_idx, eye, end_fwd, self_sol, 0ULL) != 0U);
        if (!fwd_clear && aim_pitch < 0.68f) {
            aim_pitch = 0.68f; // 室外矮墙遮挡：自动抬高仰角至 +39° 越墙发射
        }
    } else {
        // 室内自动压低至走廊平射角 +9° (0.16rad)，测前方 2.5m 通畅即平射进走廊，贴脸面壁则直接放弃
        const float flat_pitch = 0.16f;
        const float cp_f = std::cos(flat_pitch);
        const float sp_f = std::sin(flat_pitch);
        const Vec3 end_flat{
            eye.x + (-sy1 * cp_f) * 2.5f,
            eye.y + sp_f * 2.5f,
            eye.z + ( cy1 * cp_f) * 2.5f
        };
        const bool flat_clear = (TrackedRaycast(rt, bot_idx, eye, end_flat, self_sol, 0ULL) != 0U);
        if (!flat_clear) {
            ++shared.flare_indoor_aborted;
            cf.cd_until_tick = now_tick + 60ULL;
            return false;
        }
        aim_pitch = flat_pitch;
    }

    // 启动 5 状态机！
    cf.phase            = CustomFlarePhase::Switching;
    cf.phase_enter_tick = now_tick;
    cf.last_pulse_tick  = now_tick;
    cf.flare_csw_ptr    = flare_csw;
    cf.slot0_csw_ptr    = slot0_csw;
    cf.ammo_before      = clip + reserve;
    cf.aim_yaw          = aim_yaw;
    cf.aim_pitch        = aim_pitch;
    cf.est_drop_pos     = chosen_pos;
    cf.short_cd         = (best_unspotted_cnt >= 3);

    rt.PulseWeaponSlot(bot_idx, cf.flare_slot);

    mo->fire    = 0U;
    mo->ads     = 0U;
    mo->reload  = 0U;
    mo->sprint  = 0U;
    mo->forward = ClampF(mo->forward, -0.45f, 0.45f);
    mo->strafe  = ClampF(mo->strafe, -0.45f, 0.45f);
    const float sm_cf_y = SmoothApproachYawLocal(self.yaw, cf.aim_yaw, 0.45f);
    mo->yaw     = sm_cf_y;
    mo->pitch   = cf.aim_pitch;
    rt.WriteEntryYaw(bot_idx, sm_cf_y);
    return true;
}

bool TacticalPhase2::ProcessFlareOnBotMove(int32_t bot_idx,
                                           BotMoveOut* mo,
                                           IBf1Runtime& rt,
                                           const L1Director& l1,
                                           BrainSharedState& shared,
                                           uint64_t now_tick,
                                           uint8_t door_or_vault_active,
                                           const TargetingAggroSystem* targeting) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS || mo == nullptr) {
        return false;
    }
    // Wave 2B (bit8): 完全自研侦察 U_FlareGun 状态机（若热切关闭也会在此安全切回 slot 0）
    if ((shared.phase2_flags & kPhase2FlagCustomFlare) != 0U ||
        custom_flare_[bot_idx].phase != CustomFlarePhase::Idle) {
        if (ProcessCustomFlareOnBotMove(bot_idx, mo, door_or_vault_active, rt, l1, shared, now_tick, targeting)) {
            return true;
        }
        if ((shared.phase2_flags & kPhase2FlagCustomFlare) != 0U) {
            return false;
        }
    }
    if (shared.enable == 0U || (shared.phase2_flags & kPhase2FlagFlareGuidance) == 0U) {
        return false;
    }

    SupportTaskView stv{};
    if (!rt.ReadSupportTaskView(bot_idx, stv)) {
        return false;
    }

    BotFlareState& fs = flare_[bot_idx];

    // 非信号弹任务：清理历史状态
    if (stv.kind != 5U) {
        if (fs.target_cached || fs.indoor_aborted) {
            fs = BotFlareState{};
        }
        return false;
    }

    // 红队 P1-1：phase == 4（原生切回 slot 0 期）若本次为我方室内拦截，将 40s 冷却缩至 6.0s (180t @30Hz)
    if (stv.phase == 4U) {
        if (fs.indoor_aborted && !fs.cd_shortened) {
            rt.WriteSupportFlareCooldown(bot_idx, now_tick + 180ULL);
            fs.cd_shortened = true;
        }
        return false;
    }

    if ((stv.phase != 1U && stv.phase != 2U) || stv.ammo_consumed != 0U) {
        return false;
    }

    // 读当前侦察兵位置
    BotSnapshot self = l1.GetCachedBot(bot_idx);
    if (!self.valid || self.bot_idx != bot_idx) {
        if (!rt.ReadBotSnapshot(bot_idx, self, shared.guard_skips)) {
            return false;
        }
    }
    if (!self.valid || !self.alive) {
        return false;
    }

    // 新任务首次进入：计算敌群聚集质心并缓存瞄准角（绑定 task_start_tick 防抖动）
    if (!fs.target_cached || fs.task_start_tick != stv.task_start_tick) {
        fs = BotFlareState{};
        fs.task_start_tick = stv.task_start_tick;
        fs.target_cached   = true;

        Vec3 chosen_pos = stv.target_pos;
        bool found_cluster = false;
        float best_score = -1.0f;
        int32_t best_idx = -1;

        const int32_t bot_cnt = l1.GetCachedBotCount();
        for (int32_t i = 0; i < bot_cnt && i < MAX_BOTS; ++i) {
            const BotSnapshot& e = l1.GetCachedBot(i);
            if (!e.valid || !e.alive || e.team == self.team || (e.team != 1 && e.team != 2)) {
                continue;
            }
            const float d = Dist2D(self.pos, e.pos);
            if (d < 12.0f || d > 65.0f || std::fabs(e.pos.y - self.pos.y) > 18.0f) {
                continue;
            }
            int32_t cluster_cnt = 0;
            for (int32_t j = 0; j < bot_cnt && j < MAX_BOTS; ++j) {
                if (j == i) continue;
                const BotSnapshot& o = l1.GetCachedBot(j);
                if (!o.valid || !o.alive || o.team != e.team) continue;
                if (Dist2D(e.pos, o.pos) <= 12.0f && std::fabs(o.pos.y - e.pos.y) <= 8.0f) {
                    ++cluster_cnt;
                }
            }
            const uintptr_t e_sol = rt.ReadBotSoldierPtr(i);
            const bool spotted = (e_sol != 0ULL) && rt.IsSoldierSpotted(e_sol);
            const float w_spot = spotted ? 0.5f : 1.5f;
            const float w_dist = (d >= 20.0f && d <= 50.0f) ? 1.0f : 0.7f;
            const float score = (1.0f + 0.8f * static_cast<float>(cluster_cnt)) * w_spot * w_dist;
            if (score > best_score) {
                best_score = score;
                best_idx   = i;
            }
        }

        if (best_idx >= 0) {
            const BotSnapshot& center_e = l1.GetCachedBot(best_idx);
            float sx = center_e.pos.x;
            float sy = center_e.pos.y;
            float sz = center_e.pos.z;
            int32_t cnt = 1;
            for (int32_t j = 0; j < bot_cnt && j < MAX_BOTS; ++j) {
                if (j == best_idx) continue;
                const BotSnapshot& o = l1.GetCachedBot(j);
                if (!o.valid || !o.alive || o.team != center_e.team) continue;
                if (Dist2D(center_e.pos, o.pos) <= 12.0f && std::fabs(o.pos.y - center_e.pos.y) <= 8.0f) {
                    sx += o.pos.x;
                    sy += o.pos.y;
                    sz += o.pos.z;
                    ++cnt;
                }
            }
            chosen_pos.x = sx / static_cast<float>(cnt);
            chosen_pos.y = sy / static_cast<float>(cnt);
            chosen_pos.z = sz / static_cast<float>(cnt);
            found_cluster = true;
            ++shared.flare_redirected;
        }

        const float dx = chosen_pos.x - self.pos.x;
        const float dz = chosen_pos.z - self.pos.z;
        const float dy = chosen_pos.y - self.pos.y;
        const float d2 = std::hypot(dx, dz);
        if (found_cluster || d2 >= 2.0f) {
            fs.aim_yaw   = CalcHeadingYaw(dx, dz);
            fs.aim_pitch = CalcFlarePitch(d2, dy);
        } else {
            fs.aim_yaw   = mo->yaw;
            fs.aim_pitch = 0.65f;
        }
    }

    if (stv.phase == 2U && fs.phase2_first_tick == 0ULL) {
        fs.phase2_first_tick = now_tick;
    }

    // 每帧持续平滑覆写瞄准角（防止原生 0x18011E3D0 还原为固定 0.65f / goal_pos，且杜绝单帧 180° 瞬移）
    const float sm_fs_y = SmoothApproachYawLocal(self.yaw, fs.aim_yaw, 0.45f);
    mo->yaw   = sm_fs_y;
    mo->pitch = fs.aim_pitch;
    rt.WriteEntryYaw(bot_idx, sm_fs_y);

    // 室内外自适应信号弹策略（法乌克斯要塞/巷战专用）：
    // - 室外（头顶 3.5m 蓝天）：按距离抛物线发射；若面前 3.5m 有矮墙挡低抛线，自动抬高至 +39° (0.68rad) 越墙发射；
    // - 室内（头顶 3.5m 天花板）：不再一刀切取消！自动将仰角压低为室内走廊平射角 +9° (0.16rad)，
    //   只要前方 2.5m 走廊通畅就直接平射进敌群点亮全走廊；仅当头顶有顶且低角前方 2.5m 贴脸撞墙时才拦截防自焚！
    const bool in_ray_window = (stv.phase == 1U) ||
                               (stv.phase == 2U && now_tick <= fs.phase2_first_tick + 2ULL);
    if (!fs.ray_checked && in_ray_window &&
        (fs.last_ray_try_tick == 0ULL || now_tick >= fs.last_ray_try_tick + 3ULL)) {
        if (rt.GetBotRaycastBudget(bot_idx) >= 2U && rt.IsRaycastBudgetExhausted() == 0U) {
            fs.last_ray_try_tick = now_tick;
            const uintptr_t self_sol = rt.ReadBotSoldierPtr(bot_idx);
            const Vec3 eye{self.pos.x, self.pos.y + 1.65f, self.pos.z};
            const Vec3 sky_up{eye.x, eye.y + 3.5f, eye.z};
            const bool sky_clear = (TrackedRaycast(rt, bot_idx, eye, sky_up, self_sol, 0ULL) != 0U);

            const float sy1 = std::sin(fs.aim_yaw);
            const float cy1 = std::cos(fs.aim_yaw);
            if (sky_clear) {
                const float cp1 = std::cos(fs.aim_pitch);
                const float sp1 = std::sin(fs.aim_pitch);
                const Vec3 end_fwd{
                    eye.x + (-sy1 * cp1) * 3.5f,
                    eye.y + sp1 * 3.5f,
                    eye.z + ( cy1 * cp1) * 3.5f
                };
                const bool fwd_clear = (TrackedRaycast(rt, bot_idx, eye, end_fwd, self_sol, 0ULL) != 0U);
                fs.indoor_blocked = false;
                if (!fwd_clear && fs.aim_pitch < 0.68f) {
                    fs.aim_pitch = 0.68f; // 室外矮墙遮挡：自动抬高仰角至 +39° 越墙发射
                }
            } else {
                // 室内自动压低至走廊平射角 +9° (0.16rad)，测前方 2.5m 是否贴脸面壁
                const float flat_pitch = 0.16f;
                const float cp_f = std::cos(flat_pitch);
                const float sp_f = std::sin(flat_pitch);
                const Vec3 end_flat{
                    eye.x + (-sy1 * cp_f) * 2.5f,
                    eye.y + sp_f * 2.5f,
                    eye.z + ( cy1 * cp_f) * 2.5f
                };
                const bool flat_clear = (TrackedRaycast(rt, bot_idx, eye, end_flat, self_sol, 0ULL) != 0U);
                if (flat_clear) {
                    fs.aim_pitch      = flat_pitch;
                    fs.indoor_blocked = false;
                } else {
                    fs.indoor_blocked = true;
                }
            }
            fs.ray_checked = true;
        }
    }

    // 室内屋顶拦截：置 fire=0 并写 phase=3（绝不清 kind=0），让原生下一帧安全走 phase 3->4 切回主武器
    if (fs.indoor_blocked) {
        mo->fire   = 0U;
        mo->reload = 0U;
        mo->ads    = 0U;
        rt.WriteSupportPhase(bot_idx, 3U);
        if (!fs.indoor_aborted) {
            fs.indoor_aborted = true;
            ++shared.flare_indoor_aborted;
        }
    }
    return true;
}

HeavyHitAction TacticalPhase2::EvaluateHeavyHit(int32_t victim_idx,
                                                int32_t shooter_idx,
                                                uintptr_t shooter_player,
                                                const Vec3& shooter_pos,
                                                bool has_shooter_pos,
                                                float damage,
                                                float dist_m,
                                                uint64_t now_tick,
                                                IBf1Runtime& rt,
                                                const L1Director& l1,
                                                L3Steering& l3,
                                                TargetingAggroSystem& targeting,
                                                BrainSharedState& shared,
                                                bool bipod_supported,
                                                float max_eff_range,
                                                bool in_prone_bipod) noexcept {
    if (shared.enable == 0U || (shared.phase2_flags & kPhase2FlagHeavyHitReact) == 0U) {
        return HeavyHitAction::None;
    }
    const bool custom_smoke_on = (shared.phase2_flags & kPhase2FlagCustomSmoke) != 0U;
    // 红队 P1-4: Fight/Cover 严格保留 >= 30m 门控防干扰近战枪法；自研烟雾开启时允许 18..30m 走重创封烟分支
    if (victim_idx < 0 || victim_idx >= MAX_BOTS || damage <= 0.5f ||
        dist_m < (custom_smoke_on ? 18.0f : 30.0f)) {
        return HeavyHitAction::None;
    }

    BotHeavyHitState& hs = heavy_[victim_idx];

    // 15t (0.5s) 标准窗口伤害累计
    if (hs.window_start_tick == 0ULL || now_tick > hs.window_start_tick + 15ULL) {
        hs.window_start_tick = now_tick;
        hs.window_dmg_acc    = damage;
    } else {
        hs.window_dmg_acc += damage;
    }

    // 30t (1.0s) 开阔地远距连射轻门槛累计（需至少 2 次命中且累计 >=32，避免单发擦伤误触发并兼容 Test69）
    if (hs.open_window_start_tick == 0ULL || now_tick > hs.open_window_start_tick + 30ULL) {
        hs.open_window_start_tick = now_tick;
        hs.open_window_dmg_acc    = damage;
        hs.open_window_hits       = 1U;
    } else {
        hs.open_window_dmg_acc += damage;
        if (hs.open_window_hits < 255U) {
            ++hs.open_window_hits;
        }
    }

    const bool std_hit       = (damage >= 40.0f || hs.window_dmg_acc >= 45.0f);
    const bool open_hit_cand = (dist_m >= 30.0f && hs.open_window_hits >= 2U && hs.open_window_dmg_acc >= 32.0f);
    if (!std_hit && !open_hit_cand) {
        return HeavyHitAction::None;
    }
    if (now_tick < hs.cd_until_tick) {
        return HeavyHitAction::None;
    }

    bool is_armor = false;
    bool is_approach = false;
    if (rt.IsNativeTacticalActionActive(victim_idx, now_tick, is_armor, is_approach)) {
        return HeavyHitAction::None;
    }

    BotSnapshot vsnap = l1.GetCachedBot(victim_idx);
    if (!vsnap.valid || vsnap.bot_idx != victim_idx) {
        if (!rt.ReadBotSnapshot(victim_idx, vsnap, shared.guard_skips)) {
            return HeavyHitAction::None;
        }
    }
    if (!vsnap.valid || !vsnap.alive) {
        return HeavyHitAction::None;
    }

    const float hp = rt.ReadBotHealth(victim_idx);
    if (hp <= 0.5f) {
        return HeavyHitAction::None;
    }

    // 探测附近可用掩体
    Vec3 cover_pos{};
    bool has_cover = false;
    if (has_shooter_pos) {
        BotNav* nav = rt.GetBotNav(victim_idx, shared.guard_skips);
        NavMeshHeader hdr{};
        if (nav != nullptr && ResolveNavHeader(nav->navmesh_ptr, hdr, now_tick)) {
            has_cover = TerrainMap::FindNearbyCover(hdr, vsnap.pos, shooter_pos, 3.0f, 10.0f, cover_pos);
        }
    }

    // 开阔地轻门槛仅在无近掩体时放行
    if (!std_hit && has_cover) {
        return HeavyHitAction::None;
    }

    float angle_diff = kPi;
    if (has_shooter_pos) {
        const float want_yaw = CalcHeadingYaw(shooter_pos.x - vsnap.pos.x, shooter_pos.z - vsnap.pos.z);
        angle_diff = std::fabs(WrapPiLocal(want_yaw - vsnap.yaw));
    }

    // Wave 1D (红队 P0-2 & P1-4): 自研烟雾开启时摆脱原生 30..39.5m && visible && target==shooter 枷锁
    const bool has_smoke_ready = rt.HasSmokeGrenadeReady(victim_idx);
    bool can_smoke = false;
    if (custom_smoke_on) {
        can_smoke = has_smoke_ready && (dist_m >= 18.0f);
    } else {
        const uintptr_t cur_tp = rt.ReadBotTargetPlayer(victim_idx);
        const bool target_is_shooter = (shooter_player != 0ULL) && (cur_tp == shooter_player);
        can_smoke = (dist_m >= 30.0f && dist_m <= 39.5f) &&
                    (vsnap.visible != 0U) &&
                    target_is_shooter &&
                    has_smoke_ready;
    }

    HeavyHitInput in{};
    in.bot_class            = vsnap.bot_class;
    in.dist_m               = dist_m;
    in.max_eff_range        = max_eff_range;
    in.hp                   = hp;
    in.bipod_supported      = bipod_supported || in_prone_bipod;
    in.shooter_visible      = (vsnap.visible != 0U);
    in.angle_to_shooter_rad = angle_diff;
    in.has_nearby_cover     = has_cover;
    in.can_native_smoke     = can_smoke;
    in.in_prone_bipod       = in_prone_bipod;

    const uint32_t seed = static_cast<uint32_t>(now_tick) ^
                          (static_cast<uint32_t>(victim_idx) * 0x9E3779B9U) ^
                          (static_cast<uint32_t>(shooter_idx + 17) * 0x85EBCA6BU);
    HeavyHitAction act = HeavyHitAction::None;
    if (dist_m < 30.0f) {
        // 18..30m 仅在自研烟雾就绪且未趴地架枪时评估封烟脱险，绝不误触发 Cover/Fight 破坏近战
        if (can_smoke && !(in_prone_bipod && hp >= 24.0f) && (SplitMix32(seed) % 100U) < 45U) {
            act = HeavyHitAction::Smoke;
        }
    } else {
        act = RollHeavyHitAction(in, seed);
    }
    if (act == HeavyHitAction::None) {
        return HeavyHitAction::None;
    }

    hs.cd_until_tick       = now_tick + 120ULL; // 4.0s @30Hz 冷却
    hs.window_dmg_acc      = 0.0f;
    hs.open_window_dmg_acc = 0.0f;
    hs.open_window_hits    = 0U;
    hs.last_action         = act;
    hs.strafe_sign         = ((SplitMix32(seed ^ 0x517CC1B7U) & 1U) != 0U) ? 1 : -1;

    if (act == HeavyHitAction::Fight) {
        ++shared.heavy_hit_fight;
        if (shooter_player != 0ULL) {
            targeting.RecordAggroDirect(victim_idx, shooter_idx, shooter_player, damage * 2.5f, dist_m, now_tick);
        }
        if (in_prone_bipod) {
            // 已在趴地架枪：不注入横移打断脚架
            hs.strafe_until_tick = 0ULL;
        } else if (!has_cover && vsnap.bot_class == 2 && hp > 35.0f) {
            // 开阔地支援：请求原地趴地架枪反压制，锁停跑护 CU
            hs.prone_req_until_tick = now_tick + 120ULL;
            hs.prone_req_threat_pos = shooter_pos;
            hs.has_prone_req_threat = has_shooter_pos;
            hs.strafe_until_tick    = 0ULL;
        } else if (!has_cover && vsnap.bot_class == 3) {
            // 开阔地侦察：停跑反狙/对枪，避免横移干扰稳枪
            hs.fight_hold_until_tick = now_tick + 60ULL;
            hs.strafe_until_tick     = 0ULL;
        } else {
            hs.strafe_until_tick = now_tick + 36ULL; // 1.2s 非开火间隙温和横移
        }
    } else if (act == HeavyHitAction::Cover) {
        ++shared.heavy_hit_cover;
        if (has_cover) {
            l3.TriggerForcedCoverBound(victim_idx, cover_pos, now_tick);
        }
    } else if (act == HeavyHitAction::Smoke) {
        ++shared.heavy_hit_smoke;
        if (custom_smoke_on) {
            // 红队 P0-2: 写入待投烟请求，由 ProcessCustomSmokeOnBotMove 消费（不再写原生 +0x20 打架）
            Vec3 drop = vsnap.pos;
            if (has_shooter_pos) {
                const float dx = shooter_pos.x - vsnap.pos.x;
                const float dz = shooter_pos.z - vsnap.pos.z;
                const float len = std::sqrt(dx * dx + dz * dz);
                if (len > 1.0f) {
                    // 救命烟封在自己身前 2.2~3.8m（扣掉落地前滚刚好遮蔽自身脱身，绝不往枪手脸上砸！）
                    const float pull = ClampF(len * 0.22f, 2.2f, 3.8f);
                    drop.x = vsnap.pos.x + (dx / len) * pull;
                    drop.z = vsnap.pos.z + (dz / len) * pull;
                }
            }
            smoke_[victim_idx].pending_heavy_smoke = true;
            smoke_[victim_idx].pending_heavy_drop  = drop;
            smoke_[victim_idx].pending_heavy_until = now_tick + 60ULL;
        } else {
            rt.TriggerNativeSmokeBoost(victim_idx);
        }
        hs.strafe_until_tick = now_tick + 45ULL; // 1.5s 封烟横移脱身
    } else if (act == HeavyHitAction::Evade) {
        // 开阔地超射程无烟或低血规避：蛇形切线机动，绝不强行超距开火砸 CU
        hs.strafe_until_tick = now_tick + 54ULL; // 1.8s 规避横移
    }
    return act;
}

void TacticalPhase2::ApplyHeavyHitMove(int32_t bot_idx,
                                       BotMoveOut* mo,
                                       uint8_t door_or_vault_active,
                                       bool is_stopping_this_tick,
                                       uint64_t now_tick,
                                       bool hold_prone_stance) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS || mo == nullptr || door_or_vault_active != 0U) {
        return;
    }
    const BotHeavyHitState& hs = heavy_[bot_idx];
    if (hold_prone_stance || now_tick < hs.fight_hold_until_tick || now_tick < hs.prone_req_until_tick) {
        return;
    }
    if (now_tick >= hs.strafe_until_tick) {
        return;
    }
    // 红队 P0-7：严守停跑开枪门控！开火帧或停跑帧 100% 不注入横移，零破坏 CU 命中率
    if (mo->fire != 0U || is_stopping_this_tick) {
        return;
    }
    if (std::fabs(mo->strafe) < 0.25f) {
        mo->strafe = static_cast<float>(hs.strafe_sign) * 0.65f;
        mo->sprint = 0U;
    }
}

bool TacticalPhase2::ProcessDynamiteOnBotMove(int32_t bot_idx,
                                              BotMoveOut* mo,
                                              uint8_t door_or_vault_active,
                                              IBf1Runtime& rt,
                                              const L1Director& l1,
                                              BrainSharedState& shared,
                                              uint64_t now_tick,
                                              const uint8_t* team_threat_heat,
                                              int32_t heat_dim,
                                              TargetingAggroSystem* targeting) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS || mo == nullptr) {
        return false;
    }

    BotAssaultGadgetState& ds = dyn_[bot_idx];
    const bool custom_at_on = ((shared.phase2_flags & kPhase2FlagCustomAntiArmor) != 0U) &&
                              rt.SupportsCustomVehicleTargets();
    const bool enabled = (shared.enable != 0U) &&
                         ((shared.phase2_flags & (kPhase2FlagDynamite | kPhase2FlagCustomAntiArmor)) != 0U);

    auto cleanup_stance = [&]() noexcept {
        if (ds.bipod_held) {
            rt.SetBipodInput(bot_idx, 0U);
            ds.bipod_held = false;
        }
        if (ds.pose_modified || (ds.active_kind == AssaultGadgetKind::ATRocket && rt.ReadBotPose(bot_idx) > 0)) {
            rt.RequestBotPose(bot_idx, 0);
            ds.pose_modified = false;
        }
    };

    // 读当前 Bot 快照
    BotSnapshot self = l1.GetCachedBot(bot_idx);
    if (!self.valid || self.bot_idx != bot_idx) {
        if (!rt.ReadBotSnapshot(bot_idx, self, shared.guard_skips)) {
            if (ds.phase != AssaultGadgetPhase::Idle) {
                cleanup_stance();
                ds = BotAssaultGadgetState{};
            }
            return false;
        }
    }
    if (!self.valid || !self.alive) {
        if (ds.phase != AssaultGadgetPhase::Idle) {
            cleanup_stance();
            ds = BotAssaultGadgetState{};
        }
        return false;
    }

    // 热切关闭开关兜底：若正在持反甲/炸药装备，立即释放脚架/站起并切回 slot 0
    if (!enabled) {
        if (ds.phase != AssaultGadgetPhase::Idle) {
            cleanup_stance();
            rt.PulseWeaponSlot(bot_idx, 0);
            mo->fire   = 0U;
            mo->ads    = 0U;
            mo->reload = 0U;
            ds = BotAssaultGadgetState{};
        }
        return false;
    }

    auto enter_restore = [&](uint64_t cd_ticks) noexcept {
        cleanup_stance();
        ds.phase            = AssaultGadgetPhase::RestorePrimary;
        ds.phase_enter_tick = now_tick;
        ds.last_pulse_tick  = 0ULL;
        ds.pending_cd_ticks = cd_ticks;
    };

    auto finish_to_idle = [&](uint64_t cd_ticks, bool clear_unexploded = false) noexcept {
        cleanup_stance();
        const int32_t  saved_dyn        = ds.dyn_slot;
        const int32_t  saved_atnade     = ds.atnade_slot;
        const int32_t  saved_rocket     = ds.rocket_slot;
        const uint64_t saved_scan       = ds.last_slot_scan;
        const bool     saved_unexp      = clear_unexploded ? false : ds.has_unexploded_drop;
        const Vec3     saved_unexp_pos  = ds.unexploded_drop_pos;
        const uint64_t saved_unexp_exp  = ds.unexploded_expire_tick;
        ds = BotAssaultGadgetState{};
        ds.dyn_slot               = saved_dyn;
        ds.atnade_slot            = saved_atnade;
        ds.rocket_slot            = saved_rocket;
        ds.last_slot_scan         = saved_scan;
        ds.cd_until_tick          = now_tick + cd_ticks;
        ds.has_unexploded_drop    = saved_unexp;
        ds.unexploded_drop_pos    = saved_unexp_pos;
        ds.unexploded_expire_tick = saved_unexp_exp;
    };

    const bool ops_atk_lethal = (shared.ops_mode_active != 0U) &&
                                (shared.ops_attacker_team > 0) &&
                                (self.team == shared.ops_attacker_team);
    const uint64_t dyn_abort_cd = ops_atk_lethal ? 90ULL : 540ULL;

    // ================= 1. 活跃状态机处理（优先级高于 p1_yield_on 防双重死锁） =================
    if (ds.phase != AssaultGadgetPhase::Idle) {
        const float hp = rt.ReadBotHealth(bot_idx);
        const bool is_dynamite = (ds.active_kind == AssaultGadgetKind::Dynamite);
        const bool is_rocket   = (ds.active_kind == AssaultGadgetKind::ATRocket);
        const bool is_atnade   = (ds.active_kind == AssaultGadgetKind::ATGrenade);

        // 残血中止保护（炸药已脱手后坚持引爆；ATRocket/ATGrenade 低血随时中止保命）
        if (is_dynamite) {
            if (hp <= 15.0f && (ds.phase == AssaultGadgetPhase::Switching || ds.phase == AssaultGadgetPhase::AimFire)) {
                ++g_v04_lethal_diag_stats.dyn_abort;
                enter_restore(dyn_abort_cd);
            }
        } else if (ds.phase != AssaultGadgetPhase::RestorePrimary && hp <= 20.0f) {
            enter_restore((ds.shots_fired_burst > 0) ? 240ULL : 90ULL);
        }

        // bit7 未启用时保留旧版：若原生反甲突然接管，未脱手炸药/回切主武器立即让权；bit7 启用时原版反甲已静音
        if (!custom_at_on) {
            bool is_armor = false;
            bool is_approach = false;
            const bool native_active = rt.IsNativeTacticalActionActive(bot_idx, now_tick, is_armor, is_approach);
            if (native_active && is_armor && ds.phase == AssaultGadgetPhase::RestorePrimary) {
                cleanup_stance();
                finish_to_idle(ds.pending_cd_ticks);
                return false;
            }
            if (native_active && is_armor &&
                (ds.phase == AssaultGadgetPhase::Switching || ds.phase == AssaultGadgetPhase::AimFire)) {
                if (is_dynamite) ++g_v04_lethal_diag_stats.dyn_abort;
                enter_restore(540ULL);
            } else if (ds.phase != AssaultGadgetPhase::RestorePrimary) {
                rt.DeferNativeArmorAndSupport(bot_idx, now_tick + 15ULL);
            }
        } else if (ds.phase != AssaultGadgetPhase::RestorePrimary) {
            rt.DeferNativeArmorAndSupport(bot_idx, now_tick + 15ULL);
        }

        // 反甲模式下每帧刷新载具最新坐标与速度估计（目标被摧毁则干净切回主武器）
        bool target_veh_alive = false;
        if ((is_rocket || is_atnade) && ds.phase != AssaultGadgetPhase::RestorePrimary) {
            VehicleTarget vehs[32]{};
            const int32_t vcnt = rt.ReadVehicleTargets(vehs, 32);
            const VehicleTarget* v = FindVehicleByEntity(vehs, vcnt, ds.target_veh_entity);
            if (v != nullptr) {
                target_veh_alive = true;
                if (ds.last_veh_pos_tick != 0ULL && now_tick > ds.last_veh_pos_tick) {
                    const float dt_s = static_cast<float>(now_tick - ds.last_veh_pos_tick) / 30.0f;
                    if (dt_s >= 0.01f && dt_s <= 1.0f) {
                        const float vx = (v->center_pos.x - ds.target_veh_pos.x) / dt_s;
                        const float vy = (v->center_pos.y - ds.target_veh_pos.y) / dt_s;
                        const float vz = (v->center_pos.z - ds.target_veh_pos.z) / dt_s;
                        const float vlen = std::sqrt(vx * vx + vy * vy + vz * vz);
                        if (std::isfinite(vlen) && vlen <= 30.0f) {
                            ds.target_veh_vel = Vec3{vx, vy, vz};
                        } else {
                            ds.target_veh_vel = Vec3{0.0f, 0.0f, 0.0f};
                        }
                    }
                }
                ds.target_veh_pos    = v->center_pos;
                ds.target_veh_aim_y  = v->aim_y_off;
                ds.last_veh_pos_tick = now_tick;
            } else {
                enter_restore((ds.shots_fired_burst > 0) ? (is_rocket ? 330ULL : 240ULL) : 90ULL);
            }
        }

        // 全权覆写屏蔽 Combat 残留输入
        mo->forward = 0.0f;
        mo->strafe  = 0.0f;
        mo->fire    = 0U;
        mo->reload  = 0U;
        mo->ads     = 0U;
        mo->sprint  = 0U;

        const uint64_t elapsed = (now_tick >= ds.phase_enter_tick) ? (now_tick - ds.phase_enter_tick) : 0ULL;
        const uintptr_t active_csw = rt.ReadBotActiveWeaponPtr(bot_idx);

        // 实时计算对载具瞄准角（供 Switching / DeployStance / AimFire 复用）
        auto update_veh_aim = [&]() noexcept -> Vec3 {
            Vec3 aim_pos{
                ds.target_veh_pos.x,
                ds.target_veh_pos.y + ds.target_veh_aim_y,
                ds.target_veh_pos.z
            };
            const float raw_dx = aim_pos.x - self.pos.x;
            const float raw_dz = aim_pos.z - self.pos.z;
            const float raw_d2 = std::hypot(raw_dx, raw_dz);
            const int32_t cur_pose = rt.ReadBotPose(bot_idx);
            const float eye_h = (cur_pose == 2) ? 0.45f : ((cur_pose == 1) ? 1.05f : 1.55f);
            if (is_rocket) {
                float spd = 120.0f, grav = 9.81f;
                rt.ReadSlotWeaponBallistics(bot_idx, ds.active_slot, spd, grav);
                const float t_lead = ClampF(raw_d2 / (std::max)(spd, 25.0f), 0.0f, 0.90f);
                aim_pos.x += ds.target_veh_vel.x * t_lead;
                aim_pos.y += ds.target_veh_vel.y * t_lead;
                aim_pos.z += ds.target_veh_vel.z * t_lead;
                const float ldx = aim_pos.x - self.pos.x;
                const float ldz = aim_pos.z - self.pos.z;
                const float ld2 = (std::max)(std::hypot(ldx, ldz), 0.5f);
                const float drop = 0.5f * grav * t_lead * t_lead;
                const float ldy = (aim_pos.y + drop) - (self.pos.y + eye_h);
                ds.aim_yaw   = CalcHeadingYaw(ldx, ldz);
                ds.aim_pitch = ClampF(std::atan2(ldy, ld2), -0.45f, 0.75f);
            } else {
                const float ldy = aim_pos.y - (self.pos.y + 1.55f);
                ds.aim_yaw   = CalcHeadingYaw(raw_dx, raw_dz);
                ds.aim_pitch = CalcATGrenadePitch(raw_d2, ldy);
            }
            return aim_pos;
        };

        if (ds.phase == AssaultGadgetPhase::Switching) {
            if (is_rocket || is_atnade) {
                update_veh_aim();
            }
            const float sm_y = SmoothApproachYawLocal(self.yaw, ds.aim_yaw, 0.32f);
            mo->yaw   = sm_y;
            mo->pitch = ds.aim_pitch;
            rt.WriteEntryYaw(bot_idx, sm_y);

            const bool inf_dyn_vis_abort =
                is_dynamite && ds.target_veh_entity == 0ULL && self.visible != 0U &&
                (!ops_atk_lethal || HasCloseEnemyWithin(bot_idx, self, l1, 8.0f, targeting));
            const float dyn_sw_abort_r =
                (ds.scene == DynamiteScene::Breach)
                    ? 5.0f
                    : ((ds.scene == DynamiteScene::Corner && self.visible == 0U)
                           ? 6.2f
                           : (ops_atk_lethal ? 6.5f : 7.0f));
            const float abort_r = is_rocket ? 10.0f : (is_atnade ? 7.5f : dyn_sw_abort_r);
            if (inf_dyn_vis_abort || HasCloseEnemyWithin(bot_idx, self, l1, abort_r, targeting) || elapsed >= 45ULL) {
                if (is_dynamite) ++g_v04_lethal_diag_stats.dyn_abort;
                enter_restore(is_dynamite ? dyn_abort_cd : 90ULL);
                return true;
            }
            // 问题 3: 炸药非 Breach 且前向净空时，切槽助跑期保持前冲冲刺蓄能（严禁滑铲）
            if (is_dynamite && ds.run_throw &&
                !HasCloseEnemyWithin(bot_idx, self, l1, 4.5f, targeting) &&
                std::fabs(WrapPiLocal(ds.aim_yaw - self.yaw)) < 0.55f &&
                Dist2D(self.pos, ds.est_drop_pos) >= 5.5f) {
                mo->forward = 1.0f;
                mo->strafe  = 0.0f;
                mo->sprint  = 1U;
            }
            if (active_csw != 0ULL && active_csw == ds.gadget_csw_ptr) {
                uintptr_t tmp_csw = 0ULL;
                int32_t clip = 0, reserve = 0;
                if (rt.ReadSlotWeaponInfo(bot_idx, ds.active_slot, tmp_csw, clip, reserve) && (clip + reserve) > 0) {
                    ds.ammo_before      = clip + reserve;
                    ds.phase_enter_tick = now_tick;
                    ds.blocked_checks   = 0U;
                    ds.last_sight_check = 0ULL;
                    ds.sight_clear_cached = true;
                    if (is_rocket) {
                        ds.phase        = AssaultGadgetPhase::DeployStance;
                        ds.tried_crouch = false;
                        ds.tried_prone  = false;
                        rt.SetBipodInput(bot_idx, 1U);
                        ds.bipod_held   = true;
                        if (!ds.prefer_cover_bipod) {
                            rt.RequestBotPose(bot_idx, 2);
                            ds.pose_modified = true;
                            ds.tried_prone   = true;
                        }
                    } else {
                        ds.phase = AssaultGadgetPhase::AimFire;
                    }
                } else {
                    if (is_dynamite) ++g_v04_lethal_diag_stats.dyn_abort;
                    enter_restore(is_dynamite ? dyn_abort_cd : 90ULL);
                }
                return true;
            }
            if (ds.last_pulse_tick == 0ULL || now_tick >= ds.last_pulse_tick + 6ULL) {
                rt.PulseWeaponSlot(bot_idx, ds.active_slot);
                ds.last_pulse_tick = now_tick;
            }
            return true;
        }

        if (ds.phase == AssaultGadgetPhase::DeployStance) {
            const Vec3 veh_aim = update_veh_aim();
            const float sm_y = SmoothApproachYawLocal(self.yaw, ds.aim_yaw, 0.32f);
            mo->yaw   = sm_y;
            mo->pitch = ds.aim_pitch;
            mo->ads   = 1U;
            rt.WriteEntryYaw(bot_idx, sm_y);
            rt.WriteEntryZoomLevel(bot_idx, 1);
            rt.SetBipodInput(bot_idx, 1U);
            ds.bipod_held = true;

            if (HasCloseEnemyWithin(bot_idx, self, l1, 10.0f, targeting) ||
                (active_csw != 0ULL && active_csw != ds.gadget_csw_ptr)) {
                enter_restore(90ULL);
                return true;
            }

            const bool bipod_ok = rt.IsNativeBipodSupported(bot_idx, active_csw);
            if (ds.prefer_cover_bipod) {
                // 先试掩体站立脚架 8t -> 再试半蹲 pose=1 -> 18t 仍未就绪则验低射线后转卧倒 pose=2
                if (!bipod_ok && elapsed >= 8ULL && !ds.tried_crouch) {
                    ds.tried_crouch = true;
                    rt.RequestBotPose(bot_idx, 1);
                    ds.pose_modified = true;
                } else if (!bipod_ok && elapsed >= 18ULL && !ds.tried_prone) {
                    bool prone_clear = true;
                    if (rt.GetBotRaycastBudget(bot_idx) >= 2U && rt.IsRaycastBudgetExhausted() == 0U) {
                        const Vec3 low_s{self.pos.x, self.pos.y + 0.40f, self.pos.z};
                        prone_clear = (TrackedRaycast(rt, bot_idx, low_s, veh_aim, rt.ReadBotSoldierPtr(bot_idx), ds.target_veh_entity) != 0U);
                    }
                    if (prone_clear) {
                        ds.tried_prone = true;
                        rt.RequestBotPose(bot_idx, 2);
                        ds.pose_modified = true;
                    } else {
                        enter_restore(90ULL);
                        return true;
                    }
                }
            } else if (!bipod_ok && rt.ReadBotPose(bot_idx) != 2 && (elapsed % 8ULL) == 0ULL) {
                rt.RequestBotPose(bot_idx, 2);
                ds.pose_modified = true;
            }

            // 打破原版 36t 死等瓶颈：脚架一旦就绪最早 6t 即进 AimFire（卧倒到位且武器就绪最早 14t）
            const bool deploy_ready = (bipod_ok && elapsed >= 6ULL) ||
                                      (rt.ReadBotPose(bot_idx) == 2 && elapsed >= 14ULL && rt.IsWeaponReady(bot_idx, ds.active_slot));
            if (deploy_ready) {
                ds.phase            = AssaultGadgetPhase::AimFire;
                ds.phase_enter_tick = now_tick;
                ds.blocked_checks   = 0U;
                ds.last_sight_check = 0ULL;
                return true;
            }
            // 防干趴超时：45t 仍未就绪立刻起身中止
            if (elapsed >= 45ULL) {
                enter_restore(90ULL);
            }
            return true;
        }

        if (ds.phase == AssaultGadgetPhase::AimFire) {
            if (is_dynamite) {
                const float sm_y = SmoothApproachYawLocal(self.yaw, ds.aim_yaw, 0.32f);
                mo->yaw   = sm_y;
                mo->pitch = ds.aim_pitch;
                rt.WriteEntryYaw(bot_idx, sm_y);

                const float abort_r =
                    (ds.scene == DynamiteScene::Breach)
                        ? 5.0f
                        : ((ds.scene == DynamiteScene::Corner && self.visible == 0U) ? 5.8f : 6.5f);
                if (HasCloseEnemyWithin(bot_idx, self, l1, abort_r, targeting) ||
                    elapsed >= 54ULL ||
                    (active_csw != 0ULL && active_csw != ds.gadget_csw_ptr)) {
                    ++g_v04_lethal_diag_stats.dyn_abort;
                    enter_restore(dyn_abort_cd);
                    return true;
                }
                uintptr_t tmp_csw = 0ULL;
                int32_t clip = 0, reserve = 0;
                if (rt.ReadSlotWeaponInfo(bot_idx, ds.active_slot, tmp_csw, clip, reserve)) {
                    if ((clip + reserve) < ds.ammo_before) {
                        ds.thrown_via_ads        = true;
                        ds.retreat_dir_cached    = false;
                        ds.retreat_anchor_pos    = self.pos;
                        ds.retreat_anchor_tick   = now_tick;
                        ds.has_stuck_retreat_dir = false;
                        ++shared.dynamite_throws;
                        if (ds.target_veh_entity != 0ULL) {
                            ++shared.at_shots_fired;
                        }
                        if (targeting != nullptr) {
                            const float dyn_hz_r = (ds.scene == DynamiteScene::Breach)
                                                       ? 5.2f
                                                       : HazardDefaultRadius(HazardKind::Dynamite);
                            targeting->AddHazardZone(ds.est_drop_pos, dyn_hz_r,
                                                     self.team, bot_idx, HazardKind::Dynamite, now_tick, 90U);
                        }
                        ds.phase              = AssaultGadgetPhase::FlightRetreat;
                        ds.phase_enter_tick   = now_tick;
                        return true;
                    }
                }
                // 问题 3: 砍掉 18t 死等，结合 IsWeaponReady 最早 5t 就绪快投（10t 兜底，兼容 Test75 elapsed=19）
                const bool ready_to_throw = (elapsed >= 10ULL) ||
                                            (elapsed >= 5ULL && rt.IsWeaponReady(bot_idx, ds.active_slot));
                const float cur_drop_d = Dist2D(self.pos, ds.est_drop_pos);
                if (ready_to_throw) {
                    // 临门复检：防队友突然冲到眼前 2.0m 挡回炸药自炸
                    const float aim_fx = -std::sin(ds.aim_yaw);
                    const float aim_fz =  std::cos(ds.aim_yaw);
                    const Vec3 guard_pt{self.pos.x + aim_fx * 2.0f, self.pos.y, self.pos.z + aim_fz * 2.0f};
                    if (HasFriendlyNearPoint(bot_idx, self.team, guard_pt, l1, 2.2f)) {
                        enter_restore(90ULL);
                        return true;
                    }
                    // 脱手瞬间松开冲刺 (sprint=0) 保留前冲惯性且不吞 ads=1
                    if (ds.run_throw && cur_drop_d >= 4.8f && !HasCloseEnemyWithin(bot_idx, self, l1, 4.5f, targeting)) {
                        mo->forward = 1.0f;
                        mo->strafe  = 0.0f;
                        mo->sprint  = 0U;
                    }
                    mo->ads = 1U;
                } else if (ds.run_throw && cur_drop_d >= 5.5f &&
                           !HasCloseEnemyWithin(bot_idx, self, l1, 4.5f, targeting) &&
                           std::fabs(WrapPiLocal(ds.aim_yaw - self.yaw)) < 0.55f) {
                    // 助跑蓄能期保持前冲冲刺
                    mo->forward = 1.0f;
                    mo->strafe  = 0.0f;
                    mo->sprint  = 1U;
                }
                return true;
            }

            // ---- ATRocket / ATGrenade 瞄准开火分支 ----
            const Vec3 veh_aim = update_veh_aim();
            const float sm_y = SmoothApproachYawLocal(self.yaw, ds.aim_yaw, 0.32f);
            mo->yaw   = sm_y;
            mo->pitch = ds.aim_pitch;
            rt.WriteEntryYaw(bot_idx, sm_y);
            if (is_rocket) {
                mo->ads = 1U;
                rt.WriteEntryZoomLevel(bot_idx, 1);
                rt.SetBipodInput(bot_idx, 1U);
                ds.bipod_held = true;
            }

            // CU 零回归铁律：写 mo->fire = 1 前必须二次核验 active_csw == gadget_csw_ptr！
            if (active_csw == 0ULL || active_csw != ds.gadget_csw_ptr) {
                uintptr_t tmp_csw = 0ULL;
                int32_t clip = 0, reserve = 0;
                if (rt.ReadSlotWeaponInfo(bot_idx, ds.active_slot, tmp_csw, clip, reserve) &&
                    (clip + reserve) < ds.ammo_before) {
                    ++shared.at_shots_fired;
                    ++ds.shots_fired_burst;
                    ds.ammo_before = clip + reserve;
                }
                mo->fire = 0U;
                mo->ads  = 0U;
                enter_restore((ds.shots_fired_burst > 0) ? (is_rocket ? 330ULL : 240ULL) : 90ULL);
                return true;
            }

            // 监测实弹扣弹确认击发
            uintptr_t tmp_csw = 0ULL;
            int32_t clip = 0, reserve = 0;
            bool has_ammo_info = rt.ReadSlotWeaponInfo(bot_idx, ds.active_slot, tmp_csw, clip, reserve);
            if (has_ammo_info) {
                if ((clip + reserve) < ds.ammo_before) {
                    ++shared.at_shots_fired;
                    ++ds.shots_fired_burst;
                    if (is_atnade && targeting != nullptr) {
                        targeting->AddHazardZone(ds.target_veh_pos, HazardDefaultRadius(HazardKind::AT),
                                                 self.team, bot_idx, HazardKind::AT, now_tick, 75U);
                    }
                    ds.ammo_before      = clip + reserve;
                    ds.phase            = AssaultGadgetPhase::PostConfirm;
                    ds.phase_enter_tick = now_tick;
                    mo->fire            = 0U;
                    return true;
                }
                if (clip == 0 && reserve > 0) {
                    mo->reload = 1U;
                }
            }

            const float abort_r = is_rocket ? 10.0f : 4.5f;
            if (HasCloseEnemyWithin(bot_idx, self, l1, abort_r, targeting) || elapsed >= 60ULL) {
                mo->fire = 0U;
                enter_restore((ds.shots_fired_burst > 0) ? (is_rocket ? 330ULL : 240ULL) : 90ULL);
                return true;
            }

            // 周期射界通畅核查防贴墙自爆（每 6t 查一次）
            if (ds.last_sight_check == 0ULL || now_tick >= ds.last_sight_check + 6ULL) {
                ds.last_sight_check = now_tick;
                if (rt.GetBotRaycastBudget(bot_idx) >= 2U && rt.IsRaycastBudgetExhausted() == 0U) {
                    const uintptr_t self_sol = rt.ReadBotSoldierPtr(bot_idx);
                    if (is_rocket) {
                        const int32_t p = rt.ReadBotPose(bot_idx);
                        const float mh = (p == 2) ? 0.40f : ((p == 1) ? 1.05f : 1.50f);
                        const Vec3 muzzle_s{self.pos.x, self.pos.y + mh, self.pos.z};
                        ds.sight_clear_cached = (TrackedRaycast(rt, bot_idx, muzzle_s, veh_aim, self_sol, ds.target_veh_entity) != 0U);
                    } else {
                        const Vec3 eye{self.pos.x, self.pos.y + 1.55f, self.pos.z};
                        const Vec3 apex{
                            (self.pos.x + veh_aim.x) * 0.5f,
                            (std::max)(self.pos.y, veh_aim.y) + 2.2f,
                            (self.pos.z + veh_aim.z) * 0.5f
                        };
                        ds.sight_clear_cached = (TrackedRaycast(rt, bot_idx, eye, apex, self_sol, 0ULL) != 0U);
                    }
                    if (!ds.sight_clear_cached) {
                        ++ds.blocked_checks;
                        if (ds.blocked_checks >= 3U) {
                            mo->fire = 0U;
                            enter_restore((ds.shots_fired_burst > 0) ? (is_rocket ? 330ULL : 240ULL) : 90ULL);
                            return true;
                        }
                    } else {
                        ds.blocked_checks = 0U;
                    }
                }
            }

            const float yaw_err = std::fabs(WrapPiLocal(ds.aim_yaw - self.yaw));
            const bool aligned = (yaw_err < 0.16f) || (elapsed >= 8ULL);
            const bool ready_to_fire = is_rocket
                ? (elapsed >= 3ULL && (rt.IsNativeBipodSupported(bot_idx, active_csw) || rt.ReadBotPose(bot_idx) == 2))
                : (elapsed >= 10ULL || (elapsed >= 6ULL && rt.IsWeaponReady(bot_idx, ds.active_slot)));

            if (ready_to_fire && aligned && ds.sight_clear_cached && mo->reload == 0U &&
                active_csw != 0ULL && active_csw == ds.gadget_csw_ptr) {
                mo->fire = 1U;
            }
            return true;
        }

        if (ds.phase == AssaultGadgetPhase::PostConfirm) {
            const uint64_t post_cd = is_rocket ? 330ULL : 240ULL;
            // 引擎已自动切回主武器 -> 直接安全收尾
            if (active_csw == 0ULL || active_csw != ds.gadget_csw_ptr) {
                if (ds.slot0_csw_ptr != 0ULL && active_csw == ds.slot0_csw_ptr) {
                    finish_to_idle(post_cd);
                    return false;
                }
                enter_restore(post_cd);
                return true;
            }

            // 最多连打 2 发：仍有余弹、载具存活且安全（无 <12m 近敌）则装填/间隔后继续第 2 发
            uintptr_t tmp_csw = 0ULL;
            int32_t clip = 0, reserve = 0;
            const bool has_more_ammo = rt.ReadSlotWeaponInfo(bot_idx, ds.active_slot, tmp_csw, clip, reserve) &&
                                       ((clip + reserve) > 0);
            const float veh_d = Dist2D(self.pos, ds.target_veh_pos);
            const bool veh_in_range = is_rocket ? (veh_d >= 12.0f && veh_d <= 95.0f) : (veh_d >= 6.0f && veh_d <= 26.0f);
            const bool safe_for_followup = (ds.shots_fired_burst < 2) && target_veh_alive && has_more_ammo &&
                                           veh_in_range && hp >= 35.0f &&
                                           !HasCloseEnemyWithin(bot_idx, self, l1, 12.0f, targeting);

            if (!safe_for_followup) {
                enter_restore(post_cd);
                return true;
            }

            update_veh_aim();
            mo->yaw   = ds.aim_yaw;
            mo->pitch = ds.aim_pitch;
            rt.WriteEntryYaw(bot_idx, ds.aim_yaw);

            if (is_rocket) {
                rt.SetBipodInput(bot_idx, 1U);
                ds.bipod_held = true;
                if (clip == 0 && reserve > 0) {
                    mo->reload = 1U;
                    if (elapsed >= 75ULL) {
                        enter_restore(post_cd);
                    }
                    return true;
                }
                if (elapsed >= 12ULL && (rt.IsWeaponReady(bot_idx, ds.active_slot) || elapsed >= 24ULL)) {
                    ds.ammo_before      = clip + reserve;
                    ds.phase            = AssaultGadgetPhase::AimFire;
                    ds.phase_enter_tick = now_tick;
                }
                return true;
            }

            // ATGrenade 短暂恢复后连投第 2 颗
            if (elapsed >= 12ULL || (elapsed >= 8ULL && rt.IsWeaponReady(bot_idx, ds.active_slot))) {
                ds.ammo_before      = clip + reserve;
                ds.phase            = AssaultGadgetPhase::AimFire;
                ds.phase_enter_tick = now_tick;
            }
            return true;
        }

        if (ds.phase == AssaultGadgetPhase::FlightRetreat) {
            const float d_safe = Dist2D(self.pos, ds.est_drop_pos);
            const float safe_r = (hp < 65.0f) ? 6.5f : 5.8f;
            if (active_csw != 0ULL && active_csw != ds.gadget_csw_ptr) {
                // 未引爆即切走 -> 登记残留炸药防后续殉爆
                ds.has_unexploded_drop    = true;
                ds.unexploded_drop_pos    = ds.est_drop_pos;
                ds.unexploded_expire_tick = now_tick + 900ULL;
                ++g_v04_lethal_diag_stats.dyn_abort;
                enter_restore(540ULL);
                return true;
            }
            const uint32_t min_flight = (ds.flight_ticks < 24U) ? 24U : ds.flight_ticks;
            if (elapsed >= min_flight && d_safe >= safe_r) {
                ds.phase            = AssaultGadgetPhase::Detonate;
                ds.phase_enter_tick = now_tick;
                return true;
            }
            if (elapsed >= 45ULL) {
                if (d_safe >= safe_r) {
                    ds.phase            = AssaultGadgetPhase::Detonate;
                    ds.phase_enter_tick = now_tick;
                } else {
                    // 三重防自炸③: FuseAbort 超时仍未离开安全距 -> 严禁引爆，并登记残留未爆炸药禁爆窗 (30s)
                    ds.has_unexploded_drop    = true;
                    ds.unexploded_drop_pos    = ds.est_drop_pos;
                    ds.unexploded_expire_tick = now_tick + 900ULL;
                    ++g_v04_lethal_diag_stats.dyn_abort;
                    enter_restore(540ULL);
                }
                return true;
            }
            if (d_safe < safe_r) {
                // 三重防自炸②: 15t 卡住检测 -> 标记旧方向受阻并立即用 8 向 NavMesh 重选逃生方向
                if (ds.retreat_dir_cached && ds.retreat_anchor_tick != 0ULL &&
                    now_tick >= ds.retreat_anchor_tick + 15ULL) {
                    if (Dist2D(self.pos, ds.retreat_anchor_pos) < 0.35f) {
                        ds.has_stuck_retreat_dir = true;
                        ds.stuck_retreat_dx      = ds.retreat_dx;
                        ds.stuck_retreat_dz      = ds.retreat_dz;
                        ds.retreat_dir_cached    = false;
                    } else {
                        ds.has_stuck_retreat_dir = false;
                    }
                    ds.retreat_anchor_pos  = self.pos;
                    ds.retreat_anchor_tick = now_tick;
                }
                if (!ds.retreat_dir_cached) {
                    BotNav* nav = rt.GetBotNav(bot_idx, shared.guard_skips);
                    NavMeshHeader hdr{};
                    const bool has_nav = (nav != nullptr) && ResolveNavHeader(nav->navmesh_ptr, hdr, now_tick);
                    float rdx = 0.0f, rdz = 0.0f;
                    if (!ChooseSafeRetreatDir(self.pos, ds.est_drop_pos, has_nav, hdr, rdx, rdz,
                                              ds.has_stuck_retreat_dir, ds.stuck_retreat_dx, ds.stuck_retreat_dz)) {
                        const float bx = self.pos.x - ds.est_drop_pos.x;
                        const float bz = self.pos.z - ds.est_drop_pos.z;
                        const float bl = std::sqrt(bx * bx + bz * bz);
                        if (bl > 0.1f) {
                            rdx = bx / bl;
                            rdz = bz / bl;
                        } else {
                            rdx = -std::sin(self.yaw);
                            rdz =  std::cos(self.yaw);
                        }
                    }
                    ds.retreat_dx         = rdx;
                    ds.retreat_dz         = rdz;
                    ds.retreat_dir_cached = true;
                    if (ds.retreat_anchor_tick == 0ULL) {
                        ds.retreat_anchor_pos  = self.pos;
                        ds.retreat_anchor_tick = now_tick;
                    }
                }
                const float retreat_yaw = CalcHeadingYaw(ds.retreat_dx, ds.retreat_dz);
                const float sm_ry = SmoothApproachYawLocal(self.yaw, retreat_yaw, 0.32f);
                const float rsy = std::sin(sm_ry);
                const float rcy = std::cos(sm_ry);
                mo->yaw     = sm_ry;
                rt.WriteEntryYaw(bot_idx, sm_ry);
                mo->forward = ClampF(ds.retreat_dx * (-rsy) + ds.retreat_dz * ( rcy), -1.0f, 1.0f);
                mo->strafe  = ClampF(ds.retreat_dx * (-rcy) + ds.retreat_dz * (-rsy), -1.0f, 1.0f);
                const bool near_detonate = (d_safe >= (safe_r - 0.5f)) || (elapsed + 4ULL >= min_flight);
                mo->sprint  = (near_detonate || mo->forward < 0.70f) ? 0U : 1U;
            }
            return true;
        }

        if (ds.phase == AssaultGadgetPhase::Detonate) {
            const uint64_t dyn_detonate_cd = (ds.target_veh_entity != 0ULL || ops_atk_lethal) ? 240ULL : 360ULL;
            // CU 零回归铁律：写 fire 前二次核验 active_csw == gadget_csw_ptr
            if (active_csw != 0ULL && active_csw != ds.gadget_csw_ptr) {
                if (elapsed >= 6ULL && ds.slot0_csw_ptr != 0ULL && active_csw == ds.slot0_csw_ptr) {
                    ++shared.dynamite_detonates;
                    finish_to_idle(dyn_detonate_cd, true);
                    return false;
                }
                enter_restore(dyn_detonate_cd);
                return true;
            }
            // 三重防自炸③: 引爆前逐帧复检安全距及残留未爆炸药，未离开安全距严禁按引爆！
            const float safe_r = (hp < 65.0f) ? 6.5f : 5.8f;
            const float d_safe = Dist2D(self.pos, ds.est_drop_pos);
            const bool near_unexploded = ds.has_unexploded_drop &&
                                         (now_tick < ds.unexploded_expire_tick) &&
                                         (Dist2D(self.pos, ds.unexploded_drop_pos) < 7.0f);
            if (d_safe < safe_r || near_unexploded) {
                ds.has_unexploded_drop    = true;
                ds.unexploded_drop_pos    = ds.est_drop_pos;
                ds.unexploded_expire_tick = now_tick + 900ULL;
                ++g_v04_lethal_diag_stats.dyn_abort;
                enter_restore(dyn_detonate_cd);
                return true;
            }
            // 允许引爆期温和横移/退移，不再死站桩
            if (ds.retreat_dir_cached) {
                const float retreat_yaw = CalcHeadingYaw(ds.retreat_dx, ds.retreat_dz);
                const float sm_ry = SmoothApproachYawLocal(self.yaw, retreat_yaw, 0.32f);
                const float rsy = std::sin(sm_ry);
                const float rcy = std::cos(sm_ry);
                mo->yaw     = sm_ry;
                rt.WriteEntryYaw(bot_idx, sm_ry);
                mo->forward = ClampF((ds.retreat_dx * (-rsy) + ds.retreat_dz * ( rcy)) * 0.65f, -1.0f, 1.0f);
                mo->strafe  = ClampF((ds.retreat_dx * (-rcy) + ds.retreat_dz * (-rsy)) * 0.65f, -1.0f, 1.0f);
            }
            const uint8_t pulse = ((elapsed % 8ULL) < 4ULL) ? 1U : 0U;
            if (ds.thrown_via_ads) {
                mo->fire = pulse;
                mo->ads  = 0U;
            } else {
                mo->ads  = pulse;
                mo->fire = 0U;
            }
            // 问题 3: 压缩 Detonate 死等从 24t 至 10t（4t 高 + 6t 低，兼容 Test75 在 elapsed=2/5/24 断言与 Test82 elapsed=7 早退）
            if (elapsed >= 10ULL) {
                ++shared.dynamite_detonates;
                ds.has_unexploded_drop = false;
                enter_restore(dyn_detonate_cd);
            }
            return true;
        }

        if (ds.phase == AssaultGadgetPhase::RestorePrimary) {
            cleanup_stance();
            const bool back_on_primary = (ds.slot0_csw_ptr != 0ULL && active_csw == ds.slot0_csw_ptr);
            if (back_on_primary || elapsed >= 45ULL) {
                finish_to_idle(ds.pending_cd_ticks);
                return false;
            }
            if (ds.last_pulse_tick == 0ULL || now_tick >= ds.last_pulse_tick + 6ULL) {
                rt.PulseWeaponSlot(bot_idx, 0);
                ds.last_pulse_tick = now_tick;
            }
            return true;
        }
    }

    // ================= 2. IDLE 评估：统一扫槽 (ATRocket / ATGrenade / Dynamite) + 反甲优先 =================
    if (self.bot_class != 0 || door_or_vault_active != 0U || now_tick < ds.cd_until_tick) {
        return false;
    }
    // v2.1.1 (2A 防冲突双保险): Idle 入口立即礼让原生 ArmorResponse，绝不争抢 slot 2/5 或移动/瞄准
    {
        bool is_arm = false;
        bool is_app = false;
        if (rt.IsNativeTacticalActionActive(bot_idx, now_tick, is_arm, is_app) && is_arm) {
            return false;
        }
    }

    // 每 30t 扫一次 slot 2 / 5 识别三类突击装备矩阵
    if (ds.last_slot_scan == 0ULL || now_tick >= ds.last_slot_scan + 30ULL) {
        ds.last_slot_scan = now_tick;
        ds.dyn_slot       = -1;
        ds.atnade_slot    = -1;
        ds.rocket_slot    = -1;
        char name_buf[128]{};
        const int32_t probe_slots[2] = {2, 5};
        for (int s = 0; s < 2; ++s) {
            if (!rt.ReadWeaponAssetName(bot_idx, probe_slots[s], name_buf, sizeof(name_buf))) {
                continue;
            }
            if (ContainsAsciiCILocal(name_buf, "dynamite")) {
                ds.dyn_slot = probe_slots[s];
            } else if (ContainsAsciiCILocal(name_buf, "atgrenade")) {
                ds.atnade_slot = probe_slots[s];
            } else if (ContainsAsciiCILocal(name_buf, "atrocket") ||
                       ContainsAsciiCILocal(name_buf, "breechgun") ||
                       ContainsAsciiCILocal(name_buf, "tankgewehr")) {
                ds.rocket_slot = probe_slots[s];
            }
        }
    }

    const bool has_any_at_gadget = custom_at_on && (ds.rocket_slot >= 0 || ds.atnade_slot >= 0 || ds.dyn_slot >= 0);
    if (!has_any_at_gadget && ds.dyn_slot < 0) {
        return false;
    }

    // 每 10t (0.33s) 评估一次，防 CPU 浪费
    if (ds.last_eval_tick != 0ULL && now_tick < ds.last_eval_tick + 10ULL) {
        return false;
    }
    ds.last_eval_tick = now_tick;

    const float self_hp = rt.ReadBotHealth(bot_idx);
    if (!custom_at_on && self_hp < 40.0f) {
        return false;
    }
    if (custom_at_on && self_hp < 30.0f) {
        return false;
    }

    bool is_armor = false;
    bool is_approach = false;
    const bool native_busy = rt.IsNativeTacticalActionActive(bot_idx, now_tick, is_armor, is_approach);
    if ((!custom_at_on && native_busy) || (custom_at_on && native_busy && !is_armor)) {
        return false;
    }
    if (rt.GetBotRaycastBudget(bot_idx) < 3U || rt.IsRaycastBudgetExhausted() != 0U) {
        return false;
    }

    uintptr_t slot0_csw = 0ULL;
    int32_t s0_clip = 0, s0_res = 0;
    rt.ReadSlotWeaponInfo(bot_idx, 0, slot0_csw, s0_clip, s0_res);

    BotNav* nav = rt.GetBotNav(bot_idx, shared.guard_skips);
    NavMeshHeader hdr{};
    const bool has_nav = (nav != nullptr) && ResolveNavHeader(nav->navmesh_ptr, hdr, now_tick);
    const uintptr_t self_sol = rt.ReadBotSoldierPtr(bot_idx);
    const Vec3 eye{self.pos.x, self.pos.y + 1.55f, self.pos.z};

    // 清理过期残留未爆炸药记录；若仍在残留包 <7.0m 内，禁止再次启用炸药防联动殉爆
    if (ds.has_unexploded_drop && now_tick >= ds.unexploded_expire_tick) {
        ds.has_unexploded_drop = false;
    }
    const bool blocked_by_unexploded = ds.has_unexploded_drop &&
                                       (Dist2D(self.pos, ds.unexploded_drop_pos) < 7.0f);

    // ---------------- 2A. 敌方地面装甲优先评估 (仅 bit7 开启时) ----------------
    if (custom_at_on) {
        VehicleTarget vehs[32]{};
        const int32_t vcnt = rt.ReadVehicleTargets(vehs, 32);
        int32_t best_vi = -1;
        float best_vd = 9999.0f;
        for (int32_t vi = 0; vi < vcnt; ++vi) {
            const VehicleTarget& v = vehs[vi];
            if (v.hp <= 0.0f || v.team == self.team || (v.team != 1 && v.team != 2)) continue;
            if (v.is_air || (v.center_pos.y - self.pos.y) > 12.0f) continue;
            const float d = Dist2D(self.pos, v.center_pos);
            if (d < 3.5f || d > 95.0f) continue;
            // v2.1.0 (P2-2): 同载具全队反装甲并发上限 <= 2 人移入循环内过滤，多辆敌车同场时不漏掉次近未集火敌车
            int32_t active_at_on_veh = 0;
            for (int32_t ob = 0; ob < MAX_BOTS; ++ob) {
                if (ob == bot_idx) continue;
                const BotAssaultGadgetState& ods = dyn_[ob];
                if (ods.phase != AssaultGadgetPhase::Idle &&
                    ods.phase != AssaultGadgetPhase::RestorePrimary &&
                    ods.target_veh_entity == v.entity_ptr) {
                    const BotSnapshot ob_snap = l1.GetCachedBot(ob);
                    if (ob_snap.valid && ob_snap.alive && ob_snap.team == self.team) {
                        ++active_at_on_veh;
                        if (active_at_on_veh >= 2) break;
                    }
                }
            }
            if (active_at_on_veh >= 2) continue;
            if (d < best_vd) {
                best_vd = d;
                best_vi = vi;
            }
        }

        if (best_vi >= 0) {
            const VehicleTarget& v = vehs[best_vi];
            const Vec3 veh_aim{v.center_pos.x, v.center_pos.y + v.aim_y_off, v.center_pos.z};
            const float dx = v.center_pos.x - self.pos.x;
            const float dz = v.center_pos.z - self.pos.z;
            const float dy = veh_aim.y - eye.y;
            const float d  = best_vd;
            const float ux = dx / (std::max)(d, 0.1f);
            const float uz = dz / (std::max)(d, 0.1f);
            const Vec3 muzzle_guard_pt{self.pos.x + ux * 2.0f, self.pos.y, self.pos.z + uz * 2.0f};
            const bool friendly_blocking_muzzle = HasFriendlyNearPoint(bot_idx, self.team, muzzle_guard_pt, l1, 2.0f);

            if (!friendly_blocking_muzzle) {
                // P1-3: 反装甲评估限制单 Bot 单帧最多 3 条射线并受全局射线预算保护，防多突击同帧见坦克制造 Havok 尖峰
                int32_t at_rays_left = 3;
                auto try_at_ray = [&](const Vec3& a, const Vec3& b, uintptr_t ign2) noexcept -> bool {
                    if (at_rays_left <= 0 || rt.IsRaycastBudgetExhausted() != 0U || rt.GetBotRaycastBudget(bot_idx) < 1U) {
                        return false;
                    }
                    --at_rays_left;
                    return TrackedRaycast(rt, bot_idx, a, b, self_sol, ign2) != 0U;
                };

                // 优先级 1: 近身贴雷爆破 (Dynamite, 3.5..10.5m, 退路安全且无残留包殉爆风险)
                if (!blocked_by_unexploded && ds.dyn_slot >= 0 && d >= 3.5f && d <= 10.5f && std::fabs(v.center_pos.y - self.pos.y) <= 3.5f) {
                    uintptr_t dyn_csw = 0ULL;
                    int32_t clip = 0, res = 0;
                    if (rt.ReadSlotWeaponInfo(bot_idx, ds.dyn_slot, dyn_csw, clip, res) &&
                        dyn_csw != 0ULL && (clip + res) > 0) {
                        const float drop_d = ClampF(d - 1.5f, 2.5f, 8.5f);
                        const Vec3 est_drop{self.pos.x + ux * drop_d, v.center_pos.y, self.pos.z + uz * drop_d};
                        float tmp_dx = 0.0f, tmp_dz = 0.0f;
                        const bool retreat_ok = ChooseSafeRetreatDir(self.pos, est_drop, has_nav, hdr, tmp_dx, tmp_dz);
                        const bool clear_ray = retreat_ok && try_at_ray(eye, veh_aim, v.entity_ptr);
                        if (retreat_ok && clear_ray) {
                            ds.phase             = AssaultGadgetPhase::Switching;
                            ds.active_kind       = AssaultGadgetKind::Dynamite;
                            ds.scene             = DynamiteScene::Corner;
                            ds.active_slot       = ds.dyn_slot;
                            ds.phase_enter_tick  = now_tick;
                            ds.last_pulse_tick   = now_tick;
                            ds.gadget_csw_ptr    = dyn_csw;
                            ds.slot0_csw_ptr     = slot0_csw;
                            ds.target_veh_entity = v.entity_ptr;
                            ds.target_veh_pos    = v.center_pos;
                            ds.target_veh_aim_y  = v.aim_y_off;
                            ds.last_veh_pos_tick = now_tick;
                            ds.ammo_before       = clip + res;
                            ds.shots_fired_burst = 0;
                            ds.aim_yaw           = CalcHeadingYaw(dx, dz);
                            ds.aim_pitch         = ClampF(0.38f + 0.028f * d, 0.38f, 0.68f);
                            ds.est_drop_pos      = est_drop;
                            ds.flight_ticks      = 24U;
                            ds.run_throw         = (d >= 7.0f && drop_d >= 5.5f);
                            rt.DeferNativeArmorAndSupport(bot_idx, now_tick + 15ULL);
                            rt.PulseWeaponSlot(bot_idx, ds.active_slot);
                            mo->forward = 0.0f; mo->strafe = 0.0f; mo->fire = 0U; mo->reload = 0U; mo->ads = 0U; mo->sprint = 0U;
                            const float sm_y1 = SmoothApproachYawLocal(self.yaw, ds.aim_yaw, 0.32f);
                            mo->yaw = sm_y1; mo->pitch = ds.aim_pitch;
                            rt.WriteEntryYaw(bot_idx, sm_y1);
                            return true;
                        }
                    }
                }

                // 优先级 2: 反坦克集束手雷 (ATGrenade, 6..26m, 站/蹲抛物线快投，无需卧倒)
                if (ds.atnade_slot >= 0 && d >= 6.0f && d <= 26.0f && std::fabs(v.center_pos.y - self.pos.y) <= 6.0f) {
                    uintptr_t atn_csw = 0ULL;
                    int32_t clip = 0, res = 0;
                    if (rt.ReadSlotWeaponInfo(bot_idx, ds.atnade_slot, atn_csw, clip, res) &&
                        atn_csw != 0ULL && (clip + res) > 0) {
                        const Vec3 apex{
                            (self.pos.x + veh_aim.x) * 0.5f,
                            (std::max)(self.pos.y, veh_aim.y) + 2.2f,
                            (self.pos.z + veh_aim.z) * 0.5f
                        };
                        const bool r1 = try_at_ray(eye, apex, 0ULL);
                        const bool r2 = r1 ? try_at_ray(apex, veh_aim, v.entity_ptr) : false;
                        if (r1 && r2) {
                            ds.phase             = AssaultGadgetPhase::Switching;
                            ds.active_kind       = AssaultGadgetKind::ATGrenade;
                            ds.scene             = DynamiteScene::None;
                            ds.active_slot       = ds.atnade_slot;
                            ds.phase_enter_tick  = now_tick;
                            ds.last_pulse_tick   = now_tick;
                            ds.gadget_csw_ptr    = atn_csw;
                            ds.slot0_csw_ptr     = slot0_csw;
                            ds.target_veh_entity = v.entity_ptr;
                            ds.target_veh_pos    = v.center_pos;
                            ds.target_veh_vel    = Vec3{0.0f, 0.0f, 0.0f};
                            ds.target_veh_aim_y  = v.aim_y_off;
                            ds.last_veh_pos_tick = now_tick;
                            ds.ammo_before       = clip + res;
                            ds.shots_fired_burst = 0;
                            ds.aim_yaw           = CalcHeadingYaw(dx, dz);
                            ds.aim_pitch         = CalcATGrenadePitch(d, dy);
                            rt.DeferNativeArmorAndSupport(bot_idx, now_tick + 15ULL);
                            rt.PulseWeaponSlot(bot_idx, ds.active_slot);
                            mo->forward = 0.0f; mo->strafe = 0.0f; mo->fire = 0U; mo->reload = 0U; mo->ads = 0U; mo->sprint = 0U;
                            const float sm_y1 = SmoothApproachYawLocal(self.yaw, ds.aim_yaw, 0.32f);
                            mo->yaw = sm_y1; mo->pitch = ds.aim_pitch;
                            rt.WriteEntryYaw(bot_idx, sm_y1);
                            return true;
                        }
                    }
                }

                // 优先级 3: 反坦克火箭筒 (ATRocket, 12..95m, 掩体半蹲脚架优先 / 平地卧倒 + 提前防贴墙自爆射界核查)
                if (ds.rocket_slot >= 0 && d >= 12.0f && d <= 95.0f && self_hp >= 35.0f &&
                    QueryThreatHeatAt(team_threat_heat, heat_dim, self.pos) < 80U &&
                    !HasCloseEnemyWithin(bot_idx, self, l1, 10.0f, targeting)) {
                    uintptr_t rkt_csw = 0ULL;
                    int32_t clip = 0, res = 0;
                    if (rt.ReadSlotWeaponInfo(bot_idx, ds.rocket_slot, rkt_csw, clip, res) &&
                        rkt_csw != 0ULL && (clip + res) > 0) {
                        const NavCellSample self_smp = has_nav ? TerrainMap::SampleAt(hdr, self.pos.x, self.pos.y, self.pos.z) : NavCellSample{};
                        bool can_cover_bipod = false;
                        if (self_smp.valid && self_smp.near_wall && rt.GetBotRaycastBudget(bot_idx) >= 3U) {
                            const Vec3 hi_s{self.pos.x, self.pos.y + 1.45f, self.pos.z};
                            const Vec3 hi_e{self.pos.x + ux * 2.0f, self.pos.y + 1.45f, self.pos.z + uz * 2.0f};
                            const Vec3 lo_s{self.pos.x, self.pos.y + 0.80f, self.pos.z};
                            const Vec3 lo_e{self.pos.x + ux * 1.8f, self.pos.y + 0.80f, self.pos.z + uz * 1.8f};
                            const bool hi_ok = try_at_ray(hi_s, hi_e, 0ULL);
                            const bool lo_ok = hi_ok ? try_at_ray(lo_s, lo_e, 0ULL) : true;
                            if (hi_ok && !lo_ok) {
                                const Vec3 cov_s{self.pos.x, self.pos.y + 1.25f, self.pos.z};
                                can_cover_bipod = try_at_ray(cov_s, veh_aim, v.entity_ptr);
                            }
                        }

                        bool can_prone_bipod = false;
                        if (!can_cover_bipod && at_rays_left >= 2) {
                            bool flat_ok = true;
                            if (has_nav) {
                                const NavCellSample fwd_smp = TerrainMap::SampleAt(hdr, self.pos.x + ux * 1.0f, self.pos.y, self.pos.z + uz * 1.0f);
                                flat_ok = fwd_smp.valid && fwd_smp.walkable && (std::fabs(fwd_smp.height - self.pos.y) <= 0.25f);
                            }
                            if (flat_ok) {
                                const Vec3 low_s{self.pos.x, self.pos.y + 0.40f, self.pos.z};
                                const Vec3 near_e{self.pos.x + ux * 3.5f, self.pos.y + 0.40f, self.pos.z + uz * 3.5f};
                                const bool near_ok = try_at_ray(low_s, near_e, 0ULL);
                                const bool full_ok = near_ok ? try_at_ray(low_s, veh_aim, v.entity_ptr) : false;
                                can_prone_bipod = near_ok && full_ok;
                            }
                        }

                        if (can_cover_bipod || can_prone_bipod) {
                            ds.phase              = AssaultGadgetPhase::Switching;
                            ds.active_kind        = AssaultGadgetKind::ATRocket;
                            ds.scene              = DynamiteScene::None;
                            ds.active_slot        = ds.rocket_slot;
                            ds.phase_enter_tick   = now_tick;
                            ds.last_pulse_tick    = now_tick;
                            ds.gadget_csw_ptr     = rkt_csw;
                            ds.slot0_csw_ptr      = slot0_csw;
                            ds.target_veh_entity  = v.entity_ptr;
                            ds.target_veh_pos     = v.center_pos;
                            ds.target_veh_vel     = Vec3{0.0f, 0.0f, 0.0f};
                            ds.target_veh_aim_y   = v.aim_y_off;
                            ds.last_veh_pos_tick  = now_tick;
                            ds.ammo_before        = clip + res;
                            ds.shots_fired_burst  = 0;
                            ds.prefer_cover_bipod = can_cover_bipod;
                            ds.aim_yaw            = CalcHeadingYaw(dx, dz);
                            ds.aim_pitch          = ClampF(std::atan2(veh_aim.y - (self.pos.y + (can_cover_bipod ? 1.15f : 0.45f)), d), -0.45f, 0.75f);
                            rt.DeferNativeArmorAndSupport(bot_idx, now_tick + 15ULL);
                            rt.PulseWeaponSlot(bot_idx, ds.active_slot);
                            mo->forward = 0.0f; mo->strafe = 0.0f; mo->fire = 0U; mo->reload = 0U; mo->ads = 0U; mo->sprint = 0U;
                            const float sm_y1 = SmoothApproachYawLocal(self.yaw, ds.aim_yaw, 0.32f);
                            mo->yaw = sm_y1; mo->pitch = ds.aim_pitch;
                            rt.WriteEntryYaw(bot_idx, sm_y1);
                            return true;
                        }
                    }
                }
            }
        }
    }

    // ---------------- 2B. 无敌方装甲或不可攻甲 -> 无缝回落 2.1 步兵战术炸药 ----------------
    // v0.4 返工: 默认禁止突击兵在直视交火或 8.5m 近战切炸药；行动攻方放宽至 28HP/4.5m 并允许对未占/争夺中旗圈内任意敌军(grp>=1)边冲边抛炸药清坑
    ++g_v04_lethal_diag_stats.dyn_eval_calls;
    if (ds.dyn_slot < 0) {
        ++g_v04_lethal_diag_stats.dyn_rej_no_slot;
        return false;
    }
    const float dyn_min_hp    = ops_atk_lethal ? 28.0f : 40.0f;
    const bool close_enemy_45 = HasCloseEnemyWithin(bot_idx, self, l1, 4.5f, targeting);
    const bool close_enemy_72 = close_enemy_45 || HasCloseEnemyWithin(bot_idx, self, l1, 7.2f, targeting);
    const bool close_enemy_85 = close_enemy_72 || HasCloseEnemyWithin(bot_idx, self, l1, 8.5f, targeting);
    // Stage 4 Wave 2B (专题 E.2) + v2.1.1 (4C-2):
    // 1) 4.5..7.2m 仅限隔墙/隔闭门 (self.visible==0) 高热/扎堆盲区解锁 Breach；
    // 2) 7.2..8.5m 对非进攻方隔墙/拐角盲区解锁 Corner（OverWall 仍严格保留 >=8.5m 安全距）。
    const bool breach_only_close_mode = (!ops_atk_lethal) && (self.visible == 0U) && !close_enemy_45 && close_enemy_72;
    const bool corner_close_mode      = (!ops_atk_lethal) && (self.visible == 0U) && !close_enemy_72 && close_enemy_85;
    const float dyn_safe_dist = (ops_atk_lethal || breach_only_close_mode || corner_close_mode) ? 4.5f : 8.5f;
    const bool dyn_vis_block  = (self.visible != 0U) &&
                                (!ops_atk_lethal || close_enemy_45);
    if (blocked_by_unexploded || self_hp < dyn_min_hp ||
        dyn_vis_block || HasCloseEnemyWithin(bot_idx, self, l1, dyn_safe_dist, targeting)) {
        return false;
    }

    uintptr_t dyn_csw = 0ULL;
    int32_t clip = 0, reserve = 0;
    if (!rt.ReadSlotWeaponInfo(bot_idx, ds.dyn_slot, dyn_csw, clip, reserve) ||
        dyn_csw == 0ULL || (clip + reserve) <= 0) {
        return false;
    }

    const Vec3 chest{self.pos.x, self.pos.y + 1.30f, self.pos.z};

    Vec3 dyn_unowned_goal{};
    bool dyn_has_unowned_goal = false;
    if (ops_atk_lethal) {
        const int32_t ag = l1.GetOpsAssignedGoal(bot_idx);
        if (ag >= 0 && ag < l1.GetCachedGoalCount()) {
            const GoalInfo& agi = l1.GetCachedGoal(ag);
            if (agi.valid && (agi.owner != self.team || agi.progress < 95.0f)) {
                dyn_unowned_goal     = agi.pos;
                dyn_has_unowned_goal = true;
            }
        }
        if (!dyn_has_unowned_goal) {
            const uint64_t amask = l1.GetOpsActiveGoalMask();
            const int32_t gcnt = l1.GetCachedGoalCount();
            float best_gd = 9999.0f;
            for (int32_t g = 0; g < gcnt && g < MAX_GOALS; ++g) {
                if (amask != 0ULL && ((amask & (1ULL << g)) == 0ULL)) continue;
                const GoalInfo& agi = l1.GetCachedGoal(g);
                if (!agi.valid || (agi.owner == self.team && agi.progress >= 95.0f)) continue;
                const float dg = Dist2D(self.pos, agi.pos);
                if (dg < best_gd) {
                    best_gd              = dg;
                    dyn_unowned_goal     = agi.pos;
                    dyn_has_unowned_goal = true;
                }
            }
        }
    }

    // 最多收集 3 个最近敌方候选（行动攻方/隔墙 Breach/Corner 4.5..20.0m / 守方默认 5.0..16.0m，高差放宽至 5.5m）
    const float dyn_min_search = (ops_atk_lethal || breach_only_close_mode || corner_close_mode) ? 4.5f : 5.0f;
    const float dyn_max_search = ops_atk_lethal ? 20.0f : 16.0f;
    const uint64_t dyn_amask = l1.GetOpsActiveGoalMask();
    const int32_t  dyn_gcnt  = l1.GetCachedGoalCount();
    auto is_near_active_flag = [&](const Vec3& pt, float radius) noexcept -> bool {
        if (ops_atk_lethal && dyn_has_unowned_goal && Dist2D(pt, dyn_unowned_goal) <= radius) {
            return true;
        }
        for (int32_t g = 0; g < dyn_gcnt && g < MAX_GOALS; ++g) {
            if (shared.ops_mode_active != 0U && dyn_amask != 0ULL && ((dyn_amask & (1ULL << g)) == 0ULL)) continue;
            const GoalInfo& agi = l1.GetCachedGoal(g);
            if (!agi.valid) continue;
            if (agi.owner == self.team && agi.progress >= 95.0f) continue;
            if (Dist2D(pt, agi.pos) <= radius) {
                return true;
            }
        }
        return false;
    };

    int32_t cand_ids[3]        = {-1, -1, -1};
    int32_t cand_grp[3]        = {1, 1, 1};
    bool    cand_in_flag[3]    = {false, false, false};
    bool    cand_def_flag[3]   = {false, false, false};
    bool    cand_is_virtual[3] = {false, false, false};
    Vec3    cand_pos[3]        = {};
    float   cand_prio[3]       = {-1.0f, -1.0f, -1.0f};
    const int32_t bot_cnt = l1.GetCachedBotCount();
    for (int32_t i = 0; i < bot_cnt && i < MAX_BOTS; ++i) {
        const BotSnapshot& e = l1.GetCachedBot(i);
        if (!e.valid || !e.alive || e.team == self.team || (e.team != 1 && e.team != 2)) continue;
        const float d = Dist2D(self.pos, e.pos);
        if (d < dyn_min_search || d > dyn_max_search || std::fabs(e.pos.y - self.pos.y) > 5.5f) continue;
        int32_t grp = 1;
        Vec3 cpos = e.pos;
        const bool in_ops_flag   = is_near_active_flag(e.pos, 26.0f);
        const bool in_def_flag20 = (!ops_atk_lethal) && is_near_active_flag(e.pos, 20.0f);
        {
            float sx = e.pos.x, sy = e.pos.y, sz = e.pos.z;
            for (int32_t j = 0; j < bot_cnt && j < MAX_BOTS; ++j) {
                if (j == i) continue;
                const BotSnapshot& o = l1.GetCachedBot(j);
                if (!o.valid || !o.alive || o.team != e.team) continue;
                if (Dist2D(e.pos, o.pos) <= 6.5f && std::fabs(o.pos.y - e.pos.y) <= 3.5f) {
                    ++grp;
                    sx += o.pos.x; sy += o.pos.y; sz += o.pos.z;
                }
            }
            if (grp >= 2) {
                cpos = Vec3{sx / static_cast<float>(grp), sy / static_cast<float>(grp), sz / static_cast<float>(grp)};
                const float dc = Dist2D(self.pos, cpos);
                if (dc < dyn_min_search || dc > dyn_max_search) continue;
            }
        }
        if (ops_atk_lethal) {
            const bool atk_ok = (d >= 6.0f && (in_ops_flag || grp >= 2 || self.visible == 0U)) ||
                                (d < 6.0f && (self.visible == 0U || grp >= 2 || in_ops_flag));
            if (!atk_ok) continue;
        }
        const uintptr_t e_sol = rt.ReadBotSoldierPtr(i);
        const bool spotted = (e_sol != 0ULL) && rt.IsSoldierSpotted(e_sol);
        const float prio = (spotted ? 2.0f : 1.0f) + (dyn_max_search + 1.0f - d) * 0.1f +
                           ((grp >= 2) ? (static_cast<float>(grp) * 5.0f) : 0.0f) +
                           (in_ops_flag ? 4.0f : 0.0f);
        for (int k = 0; k < 3; ++k) {
            if (prio > cand_prio[k]) {
                for (int m = 2; m > k; --m) {
                    cand_prio[m]       = cand_prio[m - 1];
                    cand_ids[m]        = cand_ids[m - 1];
                    cand_grp[m]        = cand_grp[m - 1];
                    cand_in_flag[m]    = cand_in_flag[m - 1];
                    cand_def_flag[m]   = cand_def_flag[m - 1];
                    cand_is_virtual[m] = cand_is_virtual[m - 1];
                    cand_pos[m]        = cand_pos[m - 1];
                }
                cand_prio[k]       = prio;
                cand_ids[k]        = i;
                cand_grp[k]        = grp;
                cand_in_flag[k]    = in_ops_flag;
                cand_def_flag[k]   = in_def_flag20;
                cand_is_virtual[k] = false;
                cand_pos[k]        = cpos;
                break;
            }
        }
    }

    // 活体 bot 候选为空时，纳入 combat_target_pos 墙后/活跃争夺旗圈兜底（要求后续 rc==0 或位于活跃争夺旗 <=26m）
    if (cand_ids[0] < 0 && self.combat_state != 0U) {
        const float dc = Dist2D(self.pos, self.combat_target_pos);
        if (dc >= dyn_min_search && dc <= dyn_max_search &&
            std::fabs(self.combat_target_pos.y - self.pos.y) <= 5.5f) {
            cand_ids[0]        = -1;
            cand_grp[0]        = 1;
            cand_in_flag[0]    = is_near_active_flag(self.combat_target_pos, 26.0f);
            cand_def_flag[0]   = (!ops_atk_lethal) && is_near_active_flag(self.combat_target_pos, 20.0f);
            cand_is_virtual[0] = true;
            cand_pos[0]        = self.combat_target_pos;
            cand_prio[0]       = 1.0f;
        }
    }

    // P1-3: 步兵炸药评估单 Bot 单帧上限 7 条射线（从最坏 15 条砍半）并受全局射线预算保护
    int32_t dyn_rays_left = 7;
    auto try_dyn_ray = [&](const Vec3& a, const Vec3& b, uintptr_t ign2) noexcept -> int32_t {
        if (dyn_rays_left <= 0 || rt.IsRaycastBudgetExhausted() != 0U || rt.GetBotRaycastBudget(bot_idx) < 1U) {
            return -1;
        }
        --dyn_rays_left;
        return (TrackedRaycast(rt, bot_idx, a, b, self_sol, ign2) != 0U) ? 1 : 0;
    };

    int32_t best_enemy = -1;
    int32_t best_slot  = -1;
    int32_t best_rc    = -1;
    const bool self_heat_hot = (team_threat_heat != nullptr && heat_dim > 0 &&
                                QueryThreatHeatAt(team_threat_heat, heat_dim, self.pos) >= 30U);
    for (int k = 0; k < 3 && dyn_rays_left > 0; ++k) {
        if (cand_ids[k] < 0 && !cand_is_virtual[k]) break;
        if (rt.GetBotRaycastBudget(bot_idx) < (ops_atk_lethal ? 2U : 3U)) break;
        const bool is_virt = cand_is_virtual[k];
        const Vec3 probe_pos = is_virt ? cand_pos[k] : l1.GetCachedBot(cand_ids[k]).pos;
        const uintptr_t e_sol = is_virt ? 0ULL : rt.ReadBotSoldierPtr(cand_ids[k]);
        const Vec3 e_chest{probe_pos.x, probe_pos.y + 1.20f, probe_pos.z};
        const int32_t rc = try_dyn_ray(chest, e_chest, e_sol);
        if (rc < 0) break;
        bool pass_rc = false;
        if (breach_only_close_mode) {
            const float d_cand = Dist2D(self.pos, probe_pos);
            const bool tgt_heat_hot = (team_threat_heat != nullptr && heat_dim > 0 &&
                                       QueryThreatHeatAt(team_threat_heat, heat_dim, probe_pos) >= 30U);
            pass_rc = (rc == 0) && (d_cand >= 4.5f && d_cand <= 8.5f) &&
                      (self_heat_hot || tgt_heat_hot || cand_grp[k] >= 2);
        } else if (corner_close_mode) {
            const float d_cand = Dist2D(self.pos, probe_pos);
            const bool tgt_heat_hot = (team_threat_heat != nullptr && heat_dim > 0 &&
                                       QueryThreatHeatAt(team_threat_heat, heat_dim, probe_pos) >= 30U);
            pass_rc = (rc == 0) && (d_cand >= 7.2f && d_cand <= dyn_max_search) &&
                      (self_heat_hot || tgt_heat_hot || cand_grp[k] >= 2 || cand_def_flag[k]);
        } else {
            pass_rc = is_virt
                          ? (rc == 0 || cand_in_flag[k])
                          : (rc == 0 ||
                             (ops_atk_lethal && (cand_grp[k] >= 2 || cand_in_flag[k])) ||
                             (!ops_atk_lethal && (cand_def_flag[k] || cand_grp[k] >= 2)));
        }
        if (pass_rc) {
            best_enemy = cand_ids[k];
            best_slot  = k;
            best_rc    = rc;
            break;
        }
    }
    if (best_slot < 0) {
        ++g_v04_lethal_diag_stats.dyn_rej_no_target;
        return false;
    }

    const uintptr_t tgt_sol = (best_enemy >= 0) ? rt.ReadBotSoldierPtr(best_enemy) : 0ULL;
    const int32_t best_grp = cand_grp[best_slot];
    const Vec3 tgt_pos = (best_enemy < 0 || best_grp >= 2) ? cand_pos[best_slot] : l1.GetCachedBot(best_enemy).pos;
    const float dx = tgt_pos.x - self.pos.x;
    const float dz = tgt_pos.z - self.pos.z;
    const float dy = tgt_pos.y - self.pos.y;
    const float d  = std::hypot(dx, dz);
    if (d < 3.0f) {
        ++g_v04_lethal_diag_stats.dyn_rej_no_target;
        return false;
    }
    const float ux = dx / d;
    const float uz = dz / d;
    const Vec3 tgt_chest{tgt_pos.x, tgt_pos.y + 1.20f, tgt_pos.z};

    DynamiteScene chosen_scene = DynamiteScene::None;
    Vec3 aim_pt = tgt_pos;
    Vec3 est_drop = tgt_pos;
    float aim_pitch = 0.30f;
    uint32_t flight_t = 20U;

    // 右手偏移方向（单位右向量: right = (-uz, 0, ux)）
    const float rgt_x = -uz;
    const float rgt_z =  ux;
    const Vec3 right_hand{self.pos.x + rgt_x * 0.35f, self.pos.y + 1.45f, self.pos.z + rgt_z * 0.35f};

    // 场景 C（贴墙/隔闭门破障 Breach，4.5..8.5m，仅限 self.visible==0 && best_rc==0 + 高热/扎堆 + 队级 12m x 180t 单兵互斥锁）
    const bool tgt_heat_hot = (team_threat_heat != nullptr && heat_dim > 0 &&
                               QueryThreatHeatAt(team_threat_heat, heat_dim, tgt_pos) >= 30U);
    const bool breach_hot_or_grp = self_heat_hot || tgt_heat_hot || (best_grp >= 2);
    bool breach_locked = false;
    if (self.team == 1 || self.team == 2) {
        const BreachChokepointLock& bl = g_breach_lock[self.team];
        if (bl.until_tick > now_tick && bl.bot_idx != bot_idx && Dist2D(self.pos, bl.pos) <= 12.0f) {
            breach_locked = true;
        }
    }
    if (self.visible == 0U && best_rc == 0 && breach_hot_or_grp && !breach_locked &&
        d >= 4.5f && d <= 8.5f && std::fabs(dy) <= 2.5f && dyn_rays_left > 0) {
        const Vec3 p15{chest.x + ux * 1.5f, chest.y, chest.z + uz * 1.5f};
        const Vec3 p45{chest.x + ux * 4.5f, chest.y, chest.z + uz * 4.5f};
        const Vec3 rh15{right_hand.x + ux * 1.5f, right_hand.y, right_hand.z + uz * 1.5f};
        const int32_t r45 = try_dyn_ray(chest, p45, 0ULL);
        const bool r15    = (r45 == 0) ? (try_dyn_ray(chest, p15, 0ULL) == 1) : false;
        const bool rh_ok  = r15 ? (try_dyn_ray(right_hand, rh15, 0ULL) == 1) : false;
        if (r45 == 0 && r15 && rh_ok) {
            chosen_scene = DynamiteScene::Breach;
            aim_pt       = tgt_pos;
            est_drop     = Vec3{self.pos.x + ux * 2.2f, self.pos.y, self.pos.z + uz * 2.2f};
            aim_pitch    = 0.28f;
            flight_t     = 24U;
        }
    }

    // 场景 B（越障/丢窗，4.0..dyn_max_search）：检测中点上方 +2.4m 两段高抛射线 + 右手防擦墙射线通畅
    if (!breach_only_close_mode && !corner_close_mode && chosen_scene == DynamiteScene::None && d >= 4.0f && d <= dyn_max_search && dyn_rays_left > 0) {
        const Vec3 apex{
            (self.pos.x + tgt_pos.x) * 0.5f,
            std::max(self.pos.y, tgt_pos.y) + 2.4f,
            (self.pos.z + tgt_pos.z) * 0.5f
        };
        const Vec3 tgt_head{tgt_pos.x, tgt_pos.y + 1.50f, tgt_pos.z};
        const bool hi1   = (try_dyn_ray(eye, apex, 0ULL) == 1);
        const bool hi2   = hi1 ? (try_dyn_ray(apex, tgt_head, tgt_sol) == 1) : false;
        const bool rh_ok = hi2 ? (try_dyn_ray(right_hand, apex, 0ULL) == 1) : false;
        if (hi1 && hi2 && rh_ok) {
            chosen_scene = DynamiteScene::OverWall;
            aim_pt       = tgt_pos;
            est_drop     = tgt_pos;
            aim_pitch    = ClampF(0.58f + 0.025f * d, 0.58f, 0.86f);
            flight_t     = static_cast<uint32_t>(ClampF(16.0f + d * 1.0f, 20.0f, 28.0f));
        }
    }

    // 场景 A（拐角炸药，行动攻方 3.5..dyn_max_search / 非进攻方 7.2..dyn_max_search）：左/右偏移 1.8m 拐角空位双射线 + 右手防擦墙框射线通畅
    const float corner_min_d = ops_atk_lethal ? 3.5f : 7.2f;
    if (!breach_only_close_mode && chosen_scene == DynamiteScene::None && d >= corner_min_d && d <= dyn_max_search && dyn_rays_left > 0) {
        const float px = -uz;
        const float pz =  ux;
        const float signs[2] = {1.0f, -1.0f};
        for (int s = 0; s < 2 && dyn_rays_left > 0; ++s) {
            const Vec3 corner{
                tgt_pos.x + px * signs[s] * 1.8f,
                tgt_pos.y + 1.35f,
                tgt_pos.z + pz * signs[s] * 1.8f
            };
            const bool c1    = (try_dyn_ray(eye, corner, 0ULL) == 1);
            const bool c2    = c1 ? (try_dyn_ray(corner, tgt_chest, tgt_sol) == 1) : false;
            const bool rh_ok = c2 ? (try_dyn_ray(right_hand, corner, 0ULL) == 1) : false;
            if (c1 && c2 && rh_ok) {
                chosen_scene = DynamiteScene::Corner;
                aim_pt       = corner;
                est_drop     = Vec3{corner.x, tgt_pos.y, corner.z};
                aim_pitch    = ClampF(0.45f + 0.032f * d, 0.45f, 0.78f);
                flight_t     = static_cast<uint32_t>(ClampF(15.0f + d * 0.8f, 17.0f, 24.0f));
                break;
            }
        }
    }

    // 兜底场景：行动攻方(>=2人扎堆或活跃争夺旗)或守方(己方争夺旗<=20m或>=2人扎堆)直视/低弧清坑抛投
    const float ops_dyn_direct_min = (cand_in_flag[best_slot] || cand_def_flag[best_slot]) ? 4.5f : 6.8f;
    const bool allow_direct_dyn = (ops_atk_lethal && (best_grp >= 2 || cand_in_flag[best_slot])) ||
                                  (!ops_atk_lethal && (cand_def_flag[best_slot] || best_grp >= 2));
    if (!breach_only_close_mode && !corner_close_mode && chosen_scene == DynamiteScene::None && allow_direct_dyn &&
        d >= ops_dyn_direct_min && d <= dyn_max_search && dyn_rays_left > 0) {
        const Vec3 tgt_head{tgt_pos.x, tgt_pos.y + 1.35f, tgt_pos.z};
        const bool dir_ok = (try_dyn_ray(eye, tgt_head, tgt_sol) == 1);
        const bool rh_ok  = dir_ok ? (try_dyn_ray(right_hand, tgt_head, tgt_sol) == 1) : false;
        if (dir_ok && rh_ok) {
            chosen_scene = DynamiteScene::OverWall;
            aim_pt       = tgt_pos;
            est_drop     = tgt_pos;
            aim_pitch    = ClampF(0.45f + 0.025f * d, 0.45f, 0.84f);
            flight_t     = static_cast<uint32_t>(ClampF(16.0f + d * 0.9f, 20.0f, 28.0f));
        }
    }

    if (chosen_scene == DynamiteScene::None) {
        ++g_v04_lethal_diag_stats.dyn_rej_ray_fail;
        return false;
    }

    // 友军贴脸挡道检查（行动攻方无友伤移除 2.5m 友军禁投锁；Breach 落点仅在前方 2.2m 处收窄至 1.5m 仅拦正前方挡道友军，防止身旁并排队友误锁破障）
    const float friendly_drop_guard_r = (chosen_scene == DynamiteScene::Breach) ? 1.5f : 2.5f;
    if (!ops_atk_lethal && HasFriendlyNearPoint(bot_idx, self.team, est_drop, l1, friendly_drop_guard_r)) {
        return false;
    }

    // 红队 P0-4 出手前退路预检：若落点距自身过近（行动攻方 <5.0m / 默认 <5.8m），必须确认有可行走退路，无退路禁投！
    const float self_retreat_check_r = ops_atk_lethal ? 5.0f : 5.8f;
    if (Dist2D(self.pos, est_drop) < self_retreat_check_r) {
        float tmp_dx = 0.0f, tmp_dz = 0.0f;
        if (!ChooseSafeRetreatDir(self.pos, est_drop, has_nav, hdr, tmp_dx, tmp_dz)) {
            return false;
        }
        // Stage 4 Wave 2B (专题 E.2): Breach 破门出手前退路无友军堵门预检
        if (chosen_scene == DynamiteScene::Breach) {
            const Vec3 retreat_probe{self.pos.x + tmp_dx * 2.2f, self.pos.y, self.pos.z + tmp_dz * 2.2f};
            if (HasFriendlyNearPoint(bot_idx, self.team, retreat_probe, l1, 1.6f)) {
                return false;
            }
        }
    }

    // 问题 3 + 红队 P1-1: 非 Breach 且距落点 >=7.0m 时评估前冲助跑甩投（Corner 拐角要求 d >= 8.5f，7.2..8.5m 保持原地快投防自中断）
    bool can_run_throw = false;
    const float drop_d_init = Dist2D(self.pos, est_drop);
    const float run_throw_min_d = (chosen_scene == DynamiteScene::Corner) ? 8.5f : 7.0f;
    if (chosen_scene != DynamiteScene::Breach && d >= run_throw_min_d && drop_d_init >= 7.0f) {
        can_run_throw = true;
        if (has_nav) {
            const float adx = aim_pt.x - self.pos.x;
            const float adz = aim_pt.z - self.pos.z;
            const float alen = std::hypot(adx, adz);
            if (alen > 0.1f) {
                const NavCellSample fwd_s = TerrainMap::SampleAt(
                    hdr, self.pos.x + (adx / alen) * 3.5f, self.pos.y, self.pos.z + (adz / alen) * 3.5f);
                if (!fwd_s.valid || !fwd_s.walkable || std::fabs(fwd_s.height - self.pos.y) > 1.8f) {
                    can_run_throw = false;
                }
            }
        }
        if (can_run_throw && chosen_scene == DynamiteScene::Corner) {
            aim_pitch = ClampF(aim_pitch - 0.05f, 0.45f, 0.78f);
        }
    }

    // 启动统一状态机 (Dynamite 模式)
    if (chosen_scene == DynamiteScene::Breach && (self.team == 1 || self.team == 2)) {
        g_breach_lock[self.team].pos        = self.pos;
        g_breach_lock[self.team].until_tick = now_tick + 180ULL;
        g_breach_lock[self.team].bot_idx    = bot_idx;
    }
    ds.phase             = AssaultGadgetPhase::Switching;
    ds.active_kind       = AssaultGadgetKind::Dynamite;
    ds.scene             = chosen_scene;
    ds.active_slot       = ds.dyn_slot;
    ds.phase_enter_tick  = now_tick;
    ds.last_pulse_tick   = 0ULL;
    ds.gadget_csw_ptr    = dyn_csw;
    ds.slot0_csw_ptr     = slot0_csw;
    ds.target_veh_entity = 0ULL;
    ds.ammo_before       = clip + reserve;
    ds.shots_fired_burst = 0;
    ds.aim_yaw           = CalcHeadingYaw(aim_pt.x - self.pos.x, aim_pt.z - self.pos.z);
    ds.aim_pitch         = aim_pitch;
    ds.est_drop_pos      = est_drop;
    ds.flight_ticks      = flight_t;
    ds.run_throw         = can_run_throw;

    rt.DeferNativeArmorAndSupport(bot_idx, now_tick + 15ULL);
    rt.PulseWeaponSlot(bot_idx, ds.active_slot);
    ds.last_pulse_tick = now_tick;

    mo->forward = 0.0f;
    mo->strafe  = 0.0f;
    mo->fire    = 0U;
    mo->reload  = 0U;
    mo->ads     = 0U;
    mo->sprint  = 0U;
    if (can_run_throw && !HasCloseEnemyWithin(bot_idx, self, l1, 4.5f, targeting) &&
        std::fabs(WrapPiLocal(ds.aim_yaw - self.yaw)) < 0.55f) {
        mo->forward = 1.0f;
        mo->sprint  = 1U;
    }
    const float sm_dyn_y = SmoothApproachYawLocal(self.yaw, ds.aim_yaw, 0.32f);
    mo->yaw     = sm_dyn_y;
    mo->pitch   = ds.aim_pitch;
    rt.WriteEntryYaw(bot_idx, sm_dyn_y);
    return true;
}

// ============================================================================
// Wave 1D + Wave 2B: 彻底静音原版烟雾 / 反甲 / 信号弹 & 安全清键
// ============================================================================

void TacticalPhase2::ReleaseAllGadgetInputs(IBf1Runtime& rt) noexcept {
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        if (dyn_[i].bipod_held) {
            rt.SetBipodInput(i, 0U);
            dyn_[i].bipod_held = false;
        }
        if (dyn_[i].pose_modified) {
            rt.RequestBotPose(i, 0);
            dyn_[i].pose_modified = false;
        }
        if (dyn_[i].phase != AssaultGadgetPhase::Idle) {
            rt.PulseWeaponSlot(i, 0);
            dyn_[i] = BotAssaultGadgetState{};
        }
        if (custom_flare_[i].phase != CustomFlarePhase::Idle) {
            rt.PulseWeaponSlot(i, 0);
            custom_flare_[i] = BotCustomFlareState{};
        }
        if (sidearm_[i].phase != SidearmSwapPhase::Idle) {
            rt.PulseWeaponSlot(i, 0);
            sidearm_[i] = BotSidearmSwapState{};
        }
        medic_heal_after_smoke_until_[i] = 0ULL;
    }
}

void TacticalPhase2::MuteNativeArmorAndFlareOnTick(IBf1Runtime& rt,
                                                   const L1Director& l1,
                                                   const BrainSharedState& shared,
                                                   uint64_t now_tick) noexcept {
    if (shared.enable == 0U) {
        return;
    }
    const bool mute_armor = ((shared.phase2_flags & kPhase2FlagCustomAntiArmor) != 0U) &&
                            rt.SupportsCustomVehicleTargets();
    const bool mute_flare = (shared.phase2_flags & kPhase2FlagCustomFlare) != 0U;
    if (!mute_armor && !mute_flare) {
        return;
    }
    const int32_t bot_cnt = rt.GetBotCount();
    for (int32_t i = 0; i < bot_cnt && i < MAX_BOTS; ++i) {
        const BotSnapshot& snap = l1.GetCachedBot(i);
        if (!snap.valid || !snap.alive) {
            if (dyn_[i].bipod_held) {
                rt.SetBipodInput(i, 0U);
                dyn_[i].bipod_held = false;
            }
            if (dyn_[i].phase != AssaultGadgetPhase::Idle) {
                dyn_[i] = BotAssaultGadgetState{};
            }
            if (custom_flare_[i].phase != CustomFlarePhase::Idle) {
                custom_flare_[i] = BotCustomFlareState{};
            }
            continue;
        }
        // 仅对突击兵 (class==0) 静音原版 ArmorResponse，仅对侦察兵 (class==3) 静音原版 FlareGun，对医疗/支援 100% 零影响
        if (mute_armor && snap.bot_class == 0) {
            rt.MuteNativeArmor(i, now_tick);
        }
        if (mute_flare && snap.bot_class == 3) {
            rt.MuteNativeFlare(i, now_tick);
        }
    }
}

void TacticalPhase2::ReleaseAllSmokeInputs(IBf1Runtime& rt) noexcept {
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        if (smoke_[i].input_held) {
            rt.SetGrenadeThrowInput(i, false);
            smoke_[i].input_held = false;
        }
        smoke_[i].phase               = CustomSmokePhase::Idle;
        smoke_[i].reason              = CustomSmokeReason::None;
        smoke_[i].is_lethal           = false;
        smoke_[i].pending_heavy_smoke = false;
    }
}

void TacticalPhase2::MuteNativeSmokesOnTick(IBf1Runtime& rt,
                                            const L1Director& l1,
                                            const BrainSharedState& shared,
                                            uint64_t now_tick) noexcept {
    if (shared.enable == 0U) {
        return;
    }
    const bool mute_smoke  = (shared.phase2_flags & kPhase2FlagCustomSmoke) != 0U;
    const bool mute_lethal = (shared.phase2_flags & kPhase2FlagLethalGrenade) != 0U;
    if (!mute_smoke && !mute_lethal) {
        return;
    }
    const int32_t bot_cnt = rt.GetBotCount();
    for (int32_t i = 0; i < bot_cnt && i < MAX_BOTS; ++i) {
        const BotSnapshot& snap = l1.GetCachedBot(i);
        if (!snap.valid || !snap.alive) {
            if (smoke_[i].input_held) {
                rt.SetGrenadeThrowInput(i, false);
                smoke_[i].input_held = false;
            }
            smoke_[i].phase     = CustomSmokePhase::Idle;
            smoke_[i].is_lethal = false;
            continue;
        }
        BotCustomSmokeState& ss = smoke_[i];
        if (ss.last_slot_scan == 0ULL || now_tick >= ss.last_slot_scan + 30ULL) {
            ss.last_slot_scan = now_tick;
            char name_buf[128]{};
            ss.has_smoke_slot = rt.ReadWeaponAssetName(i, 6, name_buf, sizeof(name_buf)) &&
                                ContainsAsciiCILocal(name_buf, "smoke");
        }
        if (mute_lethal) {
            // Wave 2C (bit9): 统一静音全部 Slot 6 原版手雷，避免与自研 0x5BABCC60 快投器打架
            rt.MuteNativeGrenade(i, now_tick);
        } else if (mute_smoke && ss.has_smoke_slot) {
            rt.MuteNativeSmoke(i, now_tick);
        }
    }
}

bool TacticalPhase2::ProcessCustomSmokeOnBotMove(int32_t bot_idx,
                                                 BotMoveOut* mo,
                                                 uint8_t door_or_vault_active,
                                                 IBf1Runtime& rt,
                                                 const L1Director& l1,
                                                 TargetingAggroSystem& targeting,
                                                 BrainSharedState& shared,
                                                 uint64_t now_tick,
                                                 const uint8_t* team_threat_heat,
                                                 int32_t heat_dim,
                                                 uint64_t last_damage_tick,
                                                 bool has_handoff_threat,
                                                 const Vec3* handoff_threat_pos,
                                                 uint64_t last_combat_tick,
                                                 uint8_t shot_clear,
                                                 bool hold_bipod_stance) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS || mo == nullptr) {
        return false;
    }
    BotCustomSmokeState& ss = smoke_[bot_idx];
    const bool smoke_enabled  = (shared.enable != 0U) && ((shared.phase2_flags & kPhase2FlagCustomSmoke) != 0U);
    const bool lethal_enabled = (shared.enable != 0U) && ((shared.phase2_flags & kPhase2FlagLethalGrenade) != 0U);
    const bool vanguard_on    = (shared.phase2_flags & kPhase2FlagAssaultVanguard) != 0U;

    auto abort_and_release = [&](uint64_t short_cd) noexcept {
        if (ss.input_held) {
            rt.SetGrenadeThrowInput(bot_idx, false);
            ss.input_held = false;
        }
        const bool was_lethal = ss.is_lethal;
        ss.phase     = CustomSmokePhase::Idle;
        ss.reason    = CustomSmokeReason::None;
        ss.is_lethal = false;
        if (short_cd > 0ULL) {
            if (was_lethal) {
                if (now_tick + short_cd > ss.lethal_cd_until) ss.lethal_cd_until = now_tick + short_cd;
            } else {
                if (now_tick + short_cd > ss.cd_until_tick) ss.cd_until_tick = now_tick + short_cd;
            }
        }
    };

    if ((!smoke_enabled && !lethal_enabled) ||
        (ss.phase != CustomSmokePhase::Idle && ss.is_lethal && !lethal_enabled) ||
        (ss.phase != CustomSmokePhase::Idle && !ss.is_lethal && !smoke_enabled)) {
        if (ss.phase != CustomSmokePhase::Idle || ss.input_held) {
            abort_and_release(0ULL);
        }
        return false;
    }

    BotSnapshot self = l1.GetCachedBot(bot_idx);
    if (!self.valid || self.bot_idx != bot_idx) {
        if (!rt.ReadBotSnapshot(bot_idx, self, shared.guard_skips)) {
            abort_and_release(0ULL);
            return false;
        }
    }
    if (!self.valid || !self.alive) {
        abort_and_release(0ULL);
        return false;
    }

    // 1. Confirm 阶段（红队 P0-1: 后台轮询弹药扣除，返回 false 不截断 Hook B，绝不超时造幽灵烟雾/危险区！）
    if (ss.phase == CustomSmokePhase::Confirm) {
        if (ss.input_held) {
            rt.SetGrenadeThrowInput(bot_idx, false);
            ss.input_held = false;
        }
        uintptr_t tmp_csw = 0ULL;
        int32_t clip = 0, reserve = 0;
        bool consumed = false;
        if (ss.is_lethal) {
            GrenadeInfo gi_chk{};
            if (rt.ReadGrenadeInfo(bot_idx, gi_chk)) {
                if ((gi_chk.clip + gi_chk.reserve) < ss.ammo_before) {
                    consumed = true;
                }
            } else if (rt.ReadSlotWeaponInfo(bot_idx, 6, tmp_csw, clip, reserve)) {
                if ((clip + reserve) < ss.ammo_before) {
                    consumed = true;
                }
            }
        } else {
            if (rt.ReadSlotWeaponInfo(bot_idx, 6, tmp_csw, clip, reserve)) {
                if ((clip + reserve) < ss.ammo_before) {
                    consumed = true;
                }
            } else if (!rt.HasSmokeGrenadeReady(bot_idx) && ss.ammo_before > 0) {
                consumed = true;
            }
        }

        const uint64_t elapsed = (now_tick >= ss.phase_enter_tick) ? (now_tick - ss.phase_enter_tick) : 0ULL;
        if (consumed) {
            if (ss.is_lethal) {
                ++shared.lethal_grenades_thrown;
                HazardKind hk = GTypeToHazardKind(ss.gtype);
                if (hk == HazardKind::None) hk = HazardKind::Frag;
                const uint32_t dur = (hk == HazardKind::Impact)
                                         ? 45U
                                         : ((hk == HazardKind::Gas) ? 540U : ((hk == HazardKind::Incendiary) ? 450U : 90U));
                targeting.AddHazardZone(ss.drop_pos, HazardDefaultRadius(hk), self.team, bot_idx, hk, now_tick, dur);
                ss.phase           = CustomSmokePhase::Idle;
                ss.reason          = CustomSmokeReason::None;
                ss.is_lethal       = false;
                const bool ops_atk_lethal_cd = (shared.ops_mode_active != 0U) &&
                                               (shared.ops_attacker_team > 0) &&
                                               (self.team == shared.ops_attacker_team);
                ss.lethal_cd_until = now_tick + (ops_atk_lethal_cd ? 45ULL : 120ULL); // 行动攻方 1.5s / 默认 4.0s 冷却
                if (self.team == 1 || self.team == 2) {
                    last_team_lethal_tick_[self.team] = now_tick;
                }
            } else {
                targeting.AddSmokeCloud(ss.drop_pos, now_tick, 30U, 540U);
                ++shared.smoke_clouds_added;
                ++shared.smoke_throws_boosted;
                if (ss.reason == CustomSmokeReason::MedicHealSmoke) {
                    medic_heal_after_smoke_until_[bot_idx] = now_tick + 180ULL;
                }
                const bool push_flag_on = ((shared.phase2_flags & (kPhase2FlagAssaultAggro | kPhase2FlagAssaultVanguard)) != 0U);
                if (ss.reason == CustomSmokeReason::FrontlinePush && push_flag_on) {
                    targeting.TriggerAssaultSmokePush(bot_idx, now_tick, 120ULL);
                }
                // v0.4 整顿: 仅 FrontlinePush 烟雾才协同无可见敌人的健康突击队友短窗推进 (90t=3.0s)，严禁 HeavyHit 保命烟连坐强拉正在对枪的突击盲冲！
                if (vanguard_on && ss.reason == CustomSmokeReason::FrontlinePush) {
                    const int32_t n = l1.GetCachedBotCount();
                    for (int32_t j = 0; j < n && j < MAX_BOTS; ++j) {
                        if (j == bot_idx) continue;
                        const BotSnapshot& mate = l1.GetCachedBot(j);
                        const bool mate_class_ok = (shared.ops_mode_active != 0U) ? (mate.bot_class != 3) : (mate.bot_class == 0);
                        if (!mate.valid || !mate.alive || mate.team != self.team || !mate_class_ok) {
                            continue;
                        }
                        // 手术 4: 仅排除近战贴脸 (<16m) 队友，暴露在敌方中远距视野下的前排队友必须获准共享 smoke_push
                        if (mate.visible != 0U) {
                            const bool close_cqb =
                                (mate.combat_state != 0U && std::isfinite(mate.combat_target_pos.x) && std::isfinite(mate.combat_target_pos.z) &&
                                 Dist2D(mate.pos, mate.combat_target_pos) < 16.0f) ||
                                HasCloseEnemyWithin(j, mate, l1, 16.0f, &targeting);
                            if (close_cqb) {
                                continue;
                            }
                        }
                        const bool near_thrower = (Dist2D(mate.pos, self.pos) <= 14.0f &&
                                                   std::fabs(mate.pos.y - self.pos.y) <= 3.5f);
                        const bool same_squad_near_smoke =
                            (self.squad_id != 0U && mate.squad_id == self.squad_id &&
                             Dist2D(mate.pos, ss.drop_pos) <= 20.0f &&
                             std::fabs(mate.pos.y - ss.drop_pos.y) <= 4.5f);
                        if (!near_thrower && !same_squad_near_smoke) {
                            continue;
                        }
                        if (rt.ReadBotHealth(j) < 65.0f) {
                            continue;
                        }
                        targeting.TriggerAssaultSmokePush(j, now_tick, 90ULL);
                        ++shared.smoke_push_shared;
                    }
                }
                // 按地图旗点中位间距自适应封烟冷却（彻底消除要塞小图弹药箱无休止刷烟永动机）
                // 行动攻方单兵烟雾冷却缩至 5.0s (150t) 并更新队级 1.2s (36t) 时间戳
                const bool ops_atk_confirm = (shared.ops_mode_active != 0U) &&
                                             (shared.ops_attacker_team > 0) &&
                                             (self.team == shared.ops_attacker_team);
                uint64_t cd = 360ULL;
                if (ops_atk_confirm) {
                    if (self.team == 1 || self.team == 2) {
                        g_ops_atk_last_smoke_tick[self.team] = now_tick;
                    }
                    cd = 150ULL; // 行动攻方单兵 5.0s
                    if (ss.reason == CustomSmokeReason::FrontlinePush) {
                        const int32_t atk_str = (shared.ops_atk_strength != 0U)
                                                    ? NormalizeOpsStrength(shared.ops_atk_strength)
                                                    : l1.GetEffectiveOpsAtkStrength();
                        if (atk_str != 100) {
                            const float cd_mult = 1.0f + (100.0f - static_cast<float>(atk_str)) * 0.008f; // [0.60x..1.40x]
                            cd = static_cast<uint64_t>(std::lround(150.0f * cd_mult));
                        }
                    }
                } else {
                    const float map_nn = ComputeMapMedianFlagSpacing(l1);
                    const bool compact_map = (map_nn <= 95.0f);
                    const bool medium_map  = (!compact_map && map_nn <= 155.0f);
                    cd = compact_map
                             ? ((self.bot_class == 0) ? 540ULL : 750ULL)  // 紧凑小图 (要塞): 突击 18s / 其他 25s
                             : (medium_map
                                    ? ((self.bot_class == 0) ? 360ULL : 540ULL)  // 中图 (亚眠/森林): 12s / 18s
                                    : ((self.bot_class == 0) ? 240ULL : 360ULL)); // 大图 (西奈/法欧): 8s / 12s
                }
                ss.phase         = CustomSmokePhase::Idle;
                ss.reason        = CustomSmokeReason::None;
                ss.is_lethal     = false;
                ss.cd_until_tick = now_tick + cd;
            }
        } else if (elapsed >= 24ULL) {
            if (ss.is_lethal) {
                ++g_v04_lethal_diag_stats.grn_confirm_timeout;
            }
            abort_and_release(ss.is_lethal ? 90ULL : 150ULL);
        }
        return false;
    }

    // 2. Aim / Press 活跃阶段
    if (ss.phase == CustomSmokePhase::Aim || ss.phase == CustomSmokePhase::Press) {
        bool is_armor = false;
        bool is_approach = false;
        const bool native_busy = rt.IsNativeTacticalActionActive(bot_idx, now_tick, is_armor, is_approach);
        if (door_or_vault_active != 0U || is_armor || (native_busy && !is_approach)) {
            if (ss.is_lethal) {
                ++g_v04_lethal_diag_stats.grn_aim_abort;
            }
            abort_and_release(ss.is_lethal ? 60ULL : 150ULL);
            return false;
        }
        // Wave 2C + S3-0 硬护栏：杀伤雷 Aim 期 (<12m/受击；行动攻方仅 <6.5m 贴脸直视中止，取消受击中断) 或非杀伤烟 Aim/Press 期 (<10m 贴脸直视敌) 立即中止切回枪战！
        if (self.visible != 0U) {
            if (ss.is_lethal && ss.phase == CustomSmokePhase::Aim) {
                const bool ops_atk_aim = (shared.ops_mode_active != 0U) &&
                                         (shared.ops_attacker_team > 0) &&
                                         (self.team == shared.ops_attacker_team);
                const float aim_close_r = ops_atk_aim ? 6.5f : 12.0f;
                const bool close_vis = HasCloseEnemyWithin(bot_idx, self, l1, aim_close_r, &targeting) ||
                                       (self.combat_state != 0U && Dist2D(self.pos, self.combat_target_pos) < aim_close_r);
                const bool hit_vis = !ops_atk_aim &&
                                     (last_damage_tick != 0ULL && now_tick >= last_damage_tick &&
                                      (now_tick - last_damage_tick) <= 36ULL);
                if (close_vis || hit_vis) {
                    ++g_v04_lethal_diag_stats.grn_aim_abort;
                    abort_and_release(ops_atk_aim ? 30ULL : 60ULL);
                    return false;
                }
            } else if (!ss.is_lethal) {
                const bool close_smoke_vis = HasCloseEnemyWithin(bot_idx, self, l1, 10.0f, &targeting) ||
                                             (self.combat_state != 0U && Dist2D(self.pos, self.combat_target_pos) < 10.0f);
                if (close_smoke_vis) {
                    abort_and_release(45ULL);
                    return false;
                }
            }
        }

        const uint64_t elapsed = (now_tick >= ss.phase_enter_tick) ? (now_tick - ss.phase_enter_tick) : 0ULL;
        const float yaw_err = std::fabs(WrapPiLocal(ss.aim_yaw - self.yaw));
        const float sm_aim_yaw = SmoothApproachYawLocal(self.yaw, ss.aim_yaw, 0.34f);
        mo->fire   = 0U;
        mo->ads    = 0U;
        mo->reload = 0U;

        if (ss.is_lethal) {
            // Wave 2C 护栏 4：杀伤雷投掷期绝不原地罚站！行动攻方与 FrontlinePush 同构保持全速前压冲点丢雷
            const bool ops_atk_move = (shared.ops_mode_active != 0U) &&
                                      (shared.ops_attacker_team > 0) &&
                                      (self.team == shared.ops_attacker_team);
            const bool mo_yaw_ok = std::isfinite(mo->yaw) && (std::fabs(mo->yaw) > 1e-4f);
            const float prev_yaw = mo_yaw_ok ? mo->yaw : self.yaw;
            const float psy = std::sin(prev_yaw);
            const float pcy = std::cos(prev_yaw);
            const float wdx = mo->forward * (-psy) + mo->strafe * (-pcy);
            const float wdz = mo->forward * ( pcy) + mo->strafe * (-psy);
            const float in_mag = std::hypot(mo->forward, mo->strafe);
            const float asy = std::sin(sm_aim_yaw);
            const float acy = std::cos(sm_aim_yaw);
            float pf = wdx * (-asy) + wdz * ( acy);
            float ps = wdx * (-acy) + wdz * (-asy);
            if (ops_atk_move) {
                if (!std::isfinite(in_mag) || in_mag < 0.20f) {
                    pf = 0.90f;
                    ps = 0.0f;
                }
                if (ss.phase == CustomSmokePhase::Press) {
                    mo->forward = (pf > 0.50f) ? 0.95f : ClampF(pf, -1.0f, 1.0f);
                    mo->strafe  = ClampF(ps, -1.0f, 1.0f);
                    mo->sprint  = 0U;
                } else {
                    mo->forward = ClampF(pf, -1.0f, 1.0f);
                    mo->strafe  = ClampF(ps, -1.0f, 1.0f);
                    mo->sprint  = (mo->forward > 0.75f && yaw_err < 0.35f) ? 1U : 0U;
                }
            } else {
                if (!std::isfinite(in_mag) || in_mag < 0.25f) {
                    pf = 0.0f;
                    ps = ((bot_idx & 1) == 0) ? 0.65f : -0.65f;
                }
                mo->forward = ClampF(pf, -1.0f, 1.0f);
                mo->strafe  = ClampF(ps, -1.0f, 1.0f);
                mo->sprint  = (ss.phase == CustomSmokePhase::Aim && mo->forward > 0.75f && yaw_err < 0.35f) ? 1U : 0U;
            }
        } else if (vanguard_on) {
            // Wave 2A (bit5): 边跑边扔烟（Aim/Press 绝不归零 forward/strafe！）
            const bool mo_yaw_ok = std::isfinite(mo->yaw) && (std::fabs(mo->yaw) > 1e-4f);
            const float prev_yaw = mo_yaw_ok ? mo->yaw : self.yaw;
            const float psy = std::sin(prev_yaw);
            const float pcy = std::cos(prev_yaw);
            const float wdx = mo->forward * (-psy) + mo->strafe * (-pcy);
            const float wdz = mo->forward * ( pcy) + mo->strafe * (-psy);
            const float in_mag = std::hypot(mo->forward, mo->strafe);
            const float asy = std::sin(sm_aim_yaw);
            const float acy = std::cos(sm_aim_yaw);
            float pf = wdx * (-asy) + wdz * ( acy);
            float ps = wdx * (-acy) + wdz * (-asy);
            const bool is_push_or_revive =
                (ss.reason == CustomSmokeReason::FrontlinePush ||
                 ss.reason == CustomSmokeReason::MedicRevive ||
                 ss.reason == CustomSmokeReason::MedicHealSmoke);
            if (is_push_or_revive) {
                if (!std::isfinite(in_mag) || in_mag < 0.20f) {
                    pf = 0.90f;
                    ps = 0.0f;
                }
                if (ss.phase == CustomSmokePhase::Press) {
                    mo->forward = (pf > 0.50f) ? 0.95f : ClampF(pf, -1.0f, 1.0f);
                    mo->strafe  = ClampF(ps, -1.0f, 1.0f);
                    mo->sprint  = 0U;
                } else {
                    mo->forward = ClampF(pf, -1.0f, 1.0f);
                    mo->strafe  = ClampF(ps, -1.0f, 1.0f);
                    mo->sprint  = (mo->forward > 0.75f && yaw_err < 0.35f) ? 1U : 0U;
                }
            } else {
                if (!std::isfinite(in_mag) || in_mag < 0.25f) {
                    pf = 0.0f;
                    ps = ((bot_idx & 1) == 0) ? 0.65f : -0.65f;
                }
                mo->forward = ClampF(pf, -1.0f, 1.0f);
                mo->strafe  = ClampF(ps, -1.0f, 1.0f);
                mo->sprint  = 0U;
            }
        } else {
            mo->sprint  = 0U;
            mo->forward = 0.0f;
            mo->strafe  = 0.0f;
        }
        mo->yaw   = sm_aim_yaw;
        mo->pitch = ss.aim_pitch;
        rt.WriteEntryYaw(bot_idx, sm_aim_yaw);

        if (ss.phase == CustomSmokePhase::Aim) {
            const bool aim_ready = ss.is_lethal
                                       ? ((elapsed >= 3ULL && yaw_err < 0.24f) || elapsed >= 7ULL)
                                       : (vanguard_on
                                              ? ((elapsed >= 3ULL && yaw_err < 0.28f) || elapsed >= 6ULL)
                                              : ((elapsed >= 6ULL && yaw_err < 0.22f) || elapsed >= 12ULL));
            if (aim_ready) {
                ss.phase            = CustomSmokePhase::Press;
                ss.phase_enter_tick = now_tick;
                rt.SetGrenadeThrowInput(bot_idx, true);
                ss.input_held       = true;
            }
            return true;
        }

        // Press 阶段：连续按住 0x5BABCC60 共 3 ticks，第 4 tick 释放并转入后台 Confirm
        if (elapsed < 3ULL) {
            rt.SetGrenadeThrowInput(bot_idx, true);
            ss.input_held = true;
            return true;
        }
        rt.SetGrenadeThrowInput(bot_idx, false);
        ss.input_held       = false;
        ss.phase            = CustomSmokePhase::Confirm;
        ss.phase_enter_tick = now_tick;
        return false;
    }

    // 3. Idle 触发评估（节流每 6t = 0.2s 一次，重创请求立即评估）
    const bool has_pending_heavy = smoke_enabled && ss.pending_heavy_smoke && (now_tick <= ss.pending_heavy_until);
    if (!has_pending_heavy) {
        ss.pending_heavy_smoke = false;
        if (now_tick < ss.last_eval_tick + 6ULL) {
            return false;
        }
    }
    ss.last_eval_tick = now_tick;

    if (door_or_vault_active != 0U) {
        return false;
    }

    bool is_armor = false;
    bool is_approach = false;
    const bool native_busy = rt.IsNativeTacticalActionActive(bot_idx, now_tick, is_armor, is_approach);
    if (is_armor || (native_busy && !is_approach)) {
        return false;
    }

    // ---------------- 3A. 烟雾弹分支 (bit4) ----------------
    if (smoke_enabled && (has_pending_heavy || now_tick >= ss.cd_until_tick)) {
        if (!ss.has_smoke_slot) {
            char name_buf[128]{};
            ss.has_smoke_slot = rt.ReadWeaponAssetName(bot_idx, 6, name_buf, sizeof(name_buf)) &&
                                ContainsAsciiCILocal(name_buf, "smoke");
        }
        if (ss.has_smoke_slot && rt.HasSmokeGrenadeReady(bot_idx)) {
            uintptr_t slot6_csw = 0ULL;
            int32_t s6_clip = 0, s6_res = 0;
            int32_t ammo_now = 1;
            bool ammo_ok = true;
            if (rt.ReadSlotWeaponInfo(bot_idx, 6, slot6_csw, s6_clip, s6_res)) {
                ammo_now = s6_clip + s6_res;
                ammo_ok  = (ammo_now > 0);
            }
            const int32_t active_smokes = targeting.ActiveSmokeCount(now_tick);
            // 按地图紧凑度自适应全场烟雾上限与去重半径：
            // 征服: 紧凑小图 (<=95m) 6/8 颗 15.0m; 中图 (95..155m) 11/14 颗 10.5m; 大图 (>155m) 18/22 颗 8.0m
            // 行动: 同样按 map_nn_eval 三档自适应: 紧凑图 10/8 颗 10.0m; 中图 13/11 颗 9.0m; 大图 16/14 颗 8.0m
            const bool ops_smoke_mode = (shared.ops_mode_active != 0U);
            const bool ops_atk_smoke  = ops_smoke_mode && (shared.ops_attacker_team > 0) &&
                                        (self.team == shared.ops_attacker_team);
            const float map_nn_eval = ComputeMapMedianFlagSpacing(l1);
            const bool is_compact_map = (map_nn_eval <= 95.0f);
            const bool is_medium_map  = (!is_compact_map && map_nn_eval <= 155.0f);
            int32_t base_smokes = 18;
            int32_t peak_smokes = 22;
            float smoke_dedup_r = 8.0f;
            if (ops_smoke_mode) {
                if (is_compact_map) {
                    base_smokes   = ops_atk_smoke ? 10 : 8;
                    peak_smokes   = ops_atk_smoke ? 10 : 8;
                    smoke_dedup_r = 10.0f;
                } else if (is_medium_map) {
                    base_smokes   = ops_atk_smoke ? 13 : 11;
                    peak_smokes   = ops_atk_smoke ? 13 : 11;
                    smoke_dedup_r = 9.0f;
                } else {
                    base_smokes   = ops_atk_smoke ? 16 : 14;
                    peak_smokes   = ops_atk_smoke ? 16 : 14;
                    smoke_dedup_r = 8.0f;
                }
            } else {
                base_smokes   = is_compact_map ? 6 : (is_medium_map ? 11 : 18);
                peak_smokes   = is_compact_map ? 8 : (is_medium_map ? 14 : 22);
                smoke_dedup_r = is_compact_map ? 15.0f : (is_medium_map ? 10.5f : 8.0f);
            }
            const int32_t max_smokes = (has_pending_heavy || is_approach) ? peak_smokes : base_smokes;
            // 直视近敌 <=12m 禁止收枪掏烟（防止突击/医疗面对面时收枪丢烟被活活点死）
            const bool smoke_vis_close_enemy_12m =
                (self.visible != 0U) &&
                (HasCloseEnemyWithin(bot_idx, self, l1, 12.0f, &targeting) ||
                 (self.combat_state != 0U && Dist2D(self.pos, self.combat_target_pos) <= 12.0f));
            if (ammo_ok && active_smokes < max_smokes && !smoke_vis_close_enemy_12m) {
                CustomSmokeReason chosen_reason = CustomSmokeReason::None;
                Vec3 drop_pos{};

                auto has_nearby_smoke = [&](const Vec3& pt) noexcept -> bool {
                    if (vanguard_on) {
                        return targeting.HasSmokeNearPoint(pt, smoke_dedup_r, now_tick);
                    }
                    const Vec3 probe_a{pt.x, pt.y + 1.5f, pt.z};
                    const Vec3 probe_b{pt.x + 1.0f, pt.y + 1.5f, pt.z + 1.0f};
                    return targeting.IsLineOccludedBySmoke(probe_a, probe_b, now_tick);
                };

                if (has_pending_heavy && !is_approach) {
                    ss.pending_heavy_smoke = false;
                    if (!has_nearby_smoke(ss.pending_heavy_drop)) {
                        chosen_reason = CustomSmokeReason::HeavyHit;
                        drop_pos      = ss.pending_heavy_drop;
                    }
                }

                if (chosen_reason == CustomSmokeReason::None && is_approach && self.bot_class == 1) {
                    SupportTaskView stv{};
                    if (rt.ReadSupportTaskView(bot_idx, stv) && stv.kind == 1U && stv.phase == 0U &&
                        std::isfinite(stv.target_pos.x) && std::isfinite(stv.target_pos.z)) {
                        const float d_rev = Dist2D(self.pos, stv.target_pos);
                        const float rev_min_d = vanguard_on ? 3.5f : 4.0f;
                        const float rev_max_d = vanguard_on ? 26.0f : 24.0f;
                        if (d_rev >= rev_min_d && d_rev <= rev_max_d && !has_nearby_smoke(stv.target_pos)) {
                            bool threat_near = false;
                            const int32_t n = l1.GetCachedBotCount();
                            for (int32_t j = 0; j < n && j < MAX_BOTS; ++j) {
                                const BotSnapshot& e = l1.GetCachedBot(j);
                                if (!e.valid || !e.alive || e.team == self.team || e.team <= 0) continue;
                                if (Dist2D(e.pos, stv.target_pos) <= 35.0f) {
                                    threat_near = true;
                                    break;
                                }
                            }
                            if (!threat_near && vanguard_on && team_threat_heat != nullptr && heat_dim > 0) {
                                if (QueryThreatHeatAt(team_threat_heat, heat_dim, stv.target_pos) >= 20U) {
                                    threat_near = true;
                                }
                            }
                            if (threat_near) {
                                const float pull = ClampF(d_rev, 3.5f, 9.0f);
                                const float dx = stv.target_pos.x - self.pos.x;
                                const float dz = stv.target_pos.z - self.pos.z;
                                const float inv = 1.0f / (std::max)(d_rev, 0.1f);
                                chosen_reason = CustomSmokeReason::MedicRevive;
                                drop_pos      = Vec3{self.pos.x + dx * inv * pull, stv.target_pos.y, self.pos.z + dz * inv * pull};
                            }
                        }
                    }
                }

                if (chosen_reason == CustomSmokeReason::None && self.bot_class == 1) {
                    // 问题 7: 医疗兵交火区低抛封烟放医疗包 (MedicHealSmoke)
                    // 1) 无 <=12.0m 贴脸直视敌（贴脸优先持枪反打）且当前 7.5m 内无烟
                    const bool close_vis_enemy =
                        (self.visible != 0U) &&
                        (HasCloseEnemyWithin(bot_idx, self, l1, 12.0f, &targeting) ||
                         (self.combat_state != 0U && Dist2D(self.pos, self.combat_target_pos) <= 12.0f));
                    if (!close_vis_enemy && !has_nearby_smoke(self.pos)) {
                        // 2) 检查医疗包/绷带装备就绪与冷却门控
                        bool has_heal_gadget = false;
                        SupportTaskView h_stv{};
                        const bool has_h_stv = rt.ReadSupportTaskView(bot_idx, h_stv);
                        if (has_h_stv && h_stv.kind == 2U && h_stv.phase == 0U) {
                            has_heal_gadget = true;
                        } else {
                            char gname[128]{};
                            const int32_t gslots[2] = {2, 5};
                            for (int s = 0; s < 2; ++s) {
                                if (!rt.ReadWeaponAssetName(bot_idx, gslots[s], gname, sizeof(gname))) continue;
                                if (ContainsAsciiCILocal(gname, "medicbag") || ContainsAsciiCILocal(gname, "bandages")) {
                                    uintptr_t gcsw = 0ULL;
                                    int32_t gclip = 0, gres = 0;
                                    if (!rt.ReadSlotWeaponInfo(bot_idx, gslots[s], gcsw, gclip, gres) ||
                                        (gclip + gres) > 0) {
                                        has_heal_gadget = true;
                                        break;
                                    }
                                }
                            }
                        }
                        uint64_t heal_cd = 0ULL;
                        const bool heal_cd_ok = !rt.ReadSupportHealCooldown(bot_idx, heal_cd) ||
                                                (heal_cd <= now_tick + 35ULL);
                        if (has_heal_gadget && heal_cd_ok) {
                            // 3) 交火区判定 + 最近威胁坐标定位
                            bool in_fire_zone = (self.visible != 0U) ||
                                                (last_damage_tick != 0ULL && now_tick >= last_damage_tick &&
                                                 (now_tick - last_damage_tick) <= 105ULL) ||
                                                (last_combat_tick != 0ULL && now_tick >= last_combat_tick &&
                                                 (now_tick - last_combat_tick) <= 90ULL) ||
                                                (team_threat_heat != nullptr && heat_dim > 0 &&
                                                 QueryThreatHeatAt(team_threat_heat, heat_dim, self.pos) >= 20U);
                            bool has_ref_threat = false;
                            Vec3 ref_threat{};
                            if (has_handoff_threat && handoff_threat_pos != nullptr) {
                                has_ref_threat = true;
                                ref_threat     = *handoff_threat_pos;
                            } else if (self.combat_state != 0U) {
                                has_ref_threat = true;
                                ref_threat     = self.combat_target_pos;
                            }
                            float nearest_ed = 9999.0f;
                            const int32_t n = l1.GetCachedBotCount();
                            for (int32_t j = 0; j < n && j < MAX_BOTS; ++j) {
                                const BotSnapshot& e = l1.GetCachedBot(j);
                                if (!e.valid || !e.alive || e.team == self.team || e.team <= 0) continue;
                                const float ed = Dist2D(self.pos, e.pos);
                                if (ed <= 28.0f) {
                                    in_fire_zone = true;
                                }
                                if (ed < nearest_ed) {
                                    nearest_ed = ed;
                                    if (!has_ref_threat) {
                                        ref_threat = e.pos;
                                    }
                                }
                            }
                            if (!has_ref_threat && nearest_ed < 90.0f) {
                                has_ref_threat = true;
                            }

                            // 4) 治疗需求判定（自身残血 / 12m 内队友残血 / 原生 kind=2 追人期）
                            bool need_heal = false;
                            Vec3 heal_center = self.pos;
                            const float self_hp = rt.ReadBotHealth(bot_idx);
                            if (is_approach && has_h_stv && h_stv.kind == 2U && h_stv.phase == 0U &&
                                std::isfinite(h_stv.target_pos.x) && std::isfinite(h_stv.target_pos.z)) {
                                const float d_h = Dist2D(self.pos, h_stv.target_pos);
                                if (d_h >= 3.5f && d_h <= 22.0f) {
                                    need_heal   = true;
                                    heal_center = h_stv.target_pos;
                                }
                            }
                            if (!need_heal && self_hp > 5.0f && self_hp < 78.0f) {
                                need_heal   = true;
                                heal_center = self.pos;
                            }
                            if (!need_heal) {
                                float lowest_mate_hp = 75.0f;
                                for (int32_t j = 0; j < n && j < MAX_BOTS; ++j) {
                                    if (j == bot_idx) continue;
                                    const BotSnapshot& mate = l1.GetCachedBot(j);
                                    if (!mate.valid || !mate.alive || mate.team != self.team) continue;
                                    if (std::fabs(mate.pos.y - self.pos.y) <= 3.5f && Dist2D(self.pos, mate.pos) <= 12.0f) {
                                        const float mhp = rt.ReadBotHealth(j);
                                        if (mhp > 5.0f && mhp < lowest_mate_hp) {
                                            lowest_mate_hp = mhp;
                                            heal_center    = mate.pos;
                                            need_heal      = true;
                                        }
                                    }
                                }
                            }

                            if (in_fire_zone && need_heal) {
                                chosen_reason = CustomSmokeReason::MedicHealSmoke;
                                if (is_approach && has_h_stv && h_stv.kind == 2U && h_stv.phase == 0U) {
                                    const float dh = Dist2D(self.pos, heal_center);
                                    const float pull = ClampF(dh, 3.5f, 8.0f);
                                    const float inv = 1.0f / (std::max)(dh, 0.1f);
                                    drop_pos = Vec3{
                                        self.pos.x + (heal_center.x - self.pos.x) * inv * pull,
                                        heal_center.y,
                                        self.pos.z + (heal_center.z - self.pos.z) * inv * pull
                                    };
                                } else if (has_ref_threat) {
                                    const float tdx = ref_threat.x - heal_center.x;
                                    const float tdz = ref_threat.z - heal_center.z;
                                    const float tlen = std::hypot(tdx, tdz);
                                    if (tlen > 0.5f) {
                                        drop_pos = Vec3{
                                            heal_center.x + (tdx / tlen) * 3.8f,
                                            heal_center.y,
                                            heal_center.z + (tdz / tlen) * 3.8f
                                        };
                                    } else {
                                        drop_pos = Vec3{
                                            heal_center.x - std::sin(self.yaw) * 3.5f,
                                            heal_center.y,
                                            heal_center.z + std::cos(self.yaw) * 3.5f
                                        };
                                    }
                                } else {
                                    drop_pos = Vec3{
                                        heal_center.x - std::sin(self.yaw) * 3.5f,
                                        heal_center.y,
                                        heal_center.z + std::cos(self.yaw) * 3.5f
                                    };
                                }
                            }
                        }
                    }
                }

                // Wave S2-B3 精准敌情门控 + 紧凑图过滤: 沃克斯要塞等紧凑征服图仅允许突击兵触发少量破点推进烟
                if (chosen_reason == CustomSmokeReason::None && !is_approach && !hold_bipod_stance &&
                    (!is_compact_map || ops_atk_smoke || self.bot_class == 0)) {
                    const bool under_fire_or_contact =
                        (self.visible != 0U) ||
                        (last_damage_tick != 0ULL && now_tick >= last_damage_tick && (now_tick - last_damage_tick) <= 120ULL) ||
                        (last_combat_tick != 0ULL && now_tick >= last_combat_tick && (now_tick - last_combat_tick) <= 105ULL);
                    const uint8_t self_heat = (team_threat_heat != nullptr && heat_dim > 0)
                                                  ? QueryThreatHeatAt(team_threat_heat, heat_dim, self.pos)
                                                  : 0U;
                    const bool in_hot_corridor = (self_heat >= 20U);

                    Vec3 focus_pt{};
                    bool has_focus = false;
                    float focus_d = 9999.0f;
                    const int32_t n = l1.GetCachedBotCount();
                    const float max_push_d = (self.bot_class == 0) ? 50.0f
                                                                   : ((self.bot_class == 2) ? 42.0f : 38.0f);

                    // 0) 手术 4: 推进烟优先于脚下近端交火烟（行动攻方距所分配未占目标旗 20~85m 时，优先朝目标旗轴线前推 18~36m 铺推进烟）
                    if (chosen_reason == CustomSmokeReason::None && ops_atk_smoke && self.bot_class != 3 &&
                        !HasCloseEnemyWithin(bot_idx, self, l1, 14.0f, &targeting)) {
                        const int32_t atk_str_smoke = (shared.ops_atk_strength != 0U)
                                                          ? NormalizeOpsStrength(shared.ops_atk_strength)
                                                          : l1.GetEffectiveOpsAtkStrength();
                        const uint64_t ops_atk_team_cd =
                            (atk_str_smoke == 100)
                                ? 75ULL
                                : static_cast<uint64_t>(std::lround(75.0f * (1.0f + (100.0f - static_cast<float>(atk_str_smoke)) * 0.008f)));
                        const bool team_cd_ok = (self.team != 1 && self.team != 2) ||
                                                (g_ops_atk_last_smoke_tick[self.team] == 0ULL) ||
                                                (now_tick < g_ops_atk_last_smoke_tick[self.team]) ||
                                                ((now_tick - g_ops_atk_last_smoke_tick[self.team]) >= ops_atk_team_cd);
                        if (team_cd_ok) {
                            const int32_t assigned_g = l1.GetAssignedGoal(bot_idx);
                            GoalInfo gi{};
                            if (assigned_g >= 0 && rt.ReadGoal(assigned_g, gi, shared.guard_skips) && gi.valid &&
                                (gi.owner != self.team || gi.progress < 95.0f)) {
                                const float dg = Dist2D(self.pos, gi.pos);
                                if (dg >= 20.0f && dg <= 85.0f) {
                                    bool ahead_threat = under_fire_or_contact || in_hot_corridor ||
                                                        (team_threat_heat != nullptr && heat_dim > 0 &&
                                                         QueryThreatHeatAt(team_threat_heat, heat_dim, gi.pos) >= 10U);
                                    if (!ahead_threat) {
                                        for (int32_t j = 0; j < n && j < MAX_BOTS; ++j) {
                                            const BotSnapshot& e = l1.GetCachedBot(j);
                                            if (e.valid && e.alive && e.team != self.team && (e.team == 1 || e.team == 2) &&
                                                (Dist2D(e.pos, gi.pos) <= 45.0f || Dist2D(e.pos, self.pos) <= 95.0f)) {
                                                ahead_threat = true;
                                                break;
                                            }
                                        }
                                    }
                                    if (ahead_threat) {
                                        const float dx = gi.pos.x - self.pos.x;
                                        const float dz = gi.pos.z - self.pos.z;
                                        const float inv = 1.0f / (std::max)(dg, 0.1f);
                                        const float max_pull = (std::min)(36.0f, dg - 3.0f);
                                        const float pull = ClampF(dg * 0.58f, 18.0f, (std::max)(18.0f, max_pull));
                                        const Vec3 cand{self.pos.x + dx * inv * pull, self.pos.y, self.pos.z + dz * inv * pull};
                                        if (!has_nearby_smoke(cand)) {
                                            bool clear_ahead = true;
                                            if (rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) >= 2U) {
                                                const Vec3 eye{self.pos.x, self.pos.y + 1.55f, self.pos.z};
                                                const Vec3 ahead{eye.x + dx * inv * 4.5f, eye.y + 0.35f, eye.z + dz * inv * 4.5f};
                                                clear_ahead = (TrackedRaycast(rt, bot_idx, eye, ahead, rt.ReadBotSoldierPtr(bot_idx), 0ULL) != 0U);
                                            }
                                            if (clear_ahead) {
                                                chosen_reason = CustomSmokeReason::FrontlinePush;
                                                drop_pos      = cand;
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // 1) 自身处于交火/受击/热区压力时，仅对 >=22m 中远距敌情在双方中段封烟（<22m 近战绝不拿烟雾弹往敌人脸上砸！）
                    if (chosen_reason == CustomSmokeReason::None && (under_fire_or_contact || in_hot_corridor)) {
                        if (self.visible != 0U && self.combat_state != 0U) {
                            const float cd = Dist2D(self.pos, self.combat_target_pos);
                            if (cd >= 22.0f && cd <= max_push_d && std::fabs(self.combat_target_pos.y - self.pos.y) <= 8.0f) {
                                focus_d   = cd;
                                focus_pt  = self.combat_target_pos;
                                has_focus = true;
                            }
                        } else if (has_handoff_threat && handoff_threat_pos != nullptr) {
                            const float hd = Dist2D(self.pos, *handoff_threat_pos);
                            if (hd >= 22.0f && hd <= max_push_d && std::fabs(handoff_threat_pos->y - self.pos.y) <= 8.0f) {
                                focus_d   = hd;
                                focus_pt  = *handoff_threat_pos;
                                has_focus = true;
                            }
                        }
                        if (!has_focus) {
                            for (int32_t j = 0; j < n && j < MAX_BOTS; ++j) {
                                const BotSnapshot& e = l1.GetCachedBot(j);
                                if (!e.valid || !e.alive || e.team == self.team || e.team <= 0) continue;
                                const float d = Dist2D(self.pos, e.pos);
                                if (d >= 22.0f && d <= max_push_d && std::fabs(e.pos.y - self.pos.y) <= 8.0f && d < focus_d) {
                                    focus_d   = d;
                                    focus_pt  = e.pos;
                                    has_focus = true;
                                }
                            }
                        }
                    }

                    // 2) 未接敌时仅允许突击兵对“确有敌军驻守或热区>=20U”的近距敌方/争议旗点 (<=32m) 提前封烟攻点
                    // v0.4 整顿: 若自身正在直视交火或 16m 内有近敌，绝不为了旗点提前封烟缴械送死！
                    if (chosen_reason == CustomSmokeReason::None && !has_focus && self.bot_class == 0 && self.visible == 0U &&
                        !HasCloseEnemyWithin(bot_idx, self, l1, 16.0f, &targeting)) {
                        const int32_t assigned_g = l1.GetAssignedGoal(bot_idx);
                        GoalInfo gi{};
                        if (assigned_g >= 0 && rt.ReadGoal(assigned_g, gi, shared.guard_skips) && gi.valid && gi.owner != self.team) {
                            const float dg = Dist2D(self.pos, gi.pos);
                            if (dg >= 12.0f && dg <= 32.0f) {
                                bool flag_contested = (team_threat_heat != nullptr && heat_dim > 0 &&
                                                       QueryThreatHeatAt(team_threat_heat, heat_dim, gi.pos) >= 20U);
                                if (!flag_contested) {
                                    for (int32_t j = 0; j < n && j < MAX_BOTS; ++j) {
                                        const BotSnapshot& e = l1.GetCachedBot(j);
                                        if (e.valid && e.alive && e.team != self.team && (e.team == 1 || e.team == 2) &&
                                            Dist2D(e.pos, gi.pos) <= 20.0f) {
                                            flag_contested = true;
                                            break;
                                        }
                                    }
                                }
                                if (flag_contested) {
                                    focus_d   = dg;
                                    focus_pt  = gi.pos;
                                    has_focus = true;
                                }
                            }
                        }
                    }

                    if (chosen_reason == CustomSmokeReason::None && has_focus) {
                        const float dx = focus_pt.x - self.pos.x;
                        const float dz = focus_pt.z - self.pos.z;
                        const float inv = 1.0f / (std::max)(focus_d, 0.1f);
                        // 推进烟落点拉近至 0.35*d (4.0..7.5m)，扣掉落地前滚 3~4m 后精准爆在双方中段通道，绝不砸到敌人脸上
                        const float pull = ClampF(focus_d * 0.35f, 4.0f, 7.5f);
                        const Vec3 cand{self.pos.x + dx * inv * pull, self.pos.y, self.pos.z + dz * inv * pull};
                        const bool cand_hot = (team_threat_heat != nullptr && heat_dim > 0 &&
                                               QueryThreatHeatAt(team_threat_heat, heat_dim, cand) >= 20U);
                        if ((under_fire_or_contact || in_hot_corridor || cand_hot || self.bot_class == 0) &&
                            !has_nearby_smoke(cand)) {
                            bool clear_ahead = true;
                            if (rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) >= 2U) {
                                const Vec3 eye{self.pos.x, self.pos.y + 1.55f, self.pos.z};
                                const Vec3 ahead{eye.x + dx * inv * 4.5f, eye.y + 0.35f, eye.z + dz * inv * 4.5f};
                                clear_ahead = (TrackedRaycast(rt, bot_idx, eye, ahead, rt.ReadBotSoldierPtr(bot_idx), 0ULL) != 0U);
                            }
                            if (clear_ahead) {
                                chosen_reason = CustomSmokeReason::FrontlinePush;
                                drop_pos      = cand;
                            }
                        }
                    }
                }

                if (chosen_reason == CustomSmokeReason::None && !is_approach && self.visible != 0U) {
                    const float hp = rt.ReadBotHealth(bot_idx);
                    const float low_hp_smoke_cap = hold_bipod_stance ? 24.0f : 55.0f;
                    if (hp > 5.0f && hp < low_hp_smoke_cap && self.combat_state != 0U) {
                        const float d = Dist2D(self.pos, self.combat_target_pos);
                        if (d >= 14.0f && d <= 45.0f) {
                            const float dx = self.combat_target_pos.x - self.pos.x;
                            const float dz = self.combat_target_pos.z - self.pos.z;
                            const float inv = 1.0f / (std::max)(d, 0.1f);
                            // 残血逃命烟封在自己脚前 2.2~3.8m 掩护撤退，绝不朝敌人脸上砸
                            const float pull = ClampF(d * 0.22f, 2.2f, 3.8f);
                            const Vec3 cand{self.pos.x + dx * inv * pull, self.pos.y, self.pos.z + dz * inv * pull};
                            if (!has_nearby_smoke(cand)) {
                                chosen_reason = CustomSmokeReason::LowHpEscape;
                                drop_pos      = cand;
                            }
                        }
                    }
                }

                if (chosen_reason != CustomSmokeReason::None) {
                    const float throw_d = Dist2D(self.pos, drop_pos);
                    const bool allow_low_pitch =
                        (chosen_reason == CustomSmokeReason::MedicHealSmoke) ||
                        (chosen_reason == CustomSmokeReason::HeavyHit) ||
                        (chosen_reason == CustomSmokeReason::LowHpEscape) ||
                        (chosen_reason == CustomSmokeReason::MedicRevive && throw_d < 8.5f);
                    const float min_smoke_pitch = allow_low_pitch ? -0.55f : 0.05f;
                    float smoke_pitch = ClampF(0.16f + 0.015f * throw_d, 0.16f, 0.45f);
                    if (vanguard_on || allow_low_pitch) {
                        GrenadeInfo sgi{};
                        float solved = 0.0f;
                        const bool has_gi = rt.ReadGrenadeInfo(bot_idx, sgi) && (sgi.gtype == 5);
                        const float vy = has_gi ? sgi.vy : 3.0f;
                        const float vz = has_gi ? sgi.vz : 20.0f;
                        const float gr = has_gi ? sgi.gravity : 11.5f;
                        if (SolveGrenadeParabolicPitch(throw_d, drop_pos.y - self.pos.y, vy, vz, gr, solved)) {
                            smoke_pitch = ClampF(solved, min_smoke_pitch, 0.65f);
                        }
                    }
                    ss.phase            = CustomSmokePhase::Aim;
                    ss.reason           = chosen_reason;
                    ss.is_lethal        = false;
                    ss.gtype            = 5;
                    ss.phase_enter_tick = now_tick;
                    ss.ammo_before      = ammo_now;
                    ss.drop_pos         = drop_pos;
                    ss.aim_yaw          = CalcHeadingYaw(drop_pos.x - self.pos.x, drop_pos.z - self.pos.z);
                    ss.aim_pitch        = smoke_pitch;
                    ss.input_held       = false;

                    mo->fire   = 0U;
                    mo->ads    = 0U;
                    mo->reload = 0U;
                    const float sm_smk_yaw = SmoothApproachYawLocal(self.yaw, ss.aim_yaw, 0.34f);
                    if (vanguard_on) {
                        const float yaw_err = std::fabs(WrapPiLocal(ss.aim_yaw - self.yaw));
                        const bool mo_yaw_ok = std::isfinite(mo->yaw) && (std::fabs(mo->yaw) > 1e-4f);
                        const float prev_yaw = mo_yaw_ok ? mo->yaw : self.yaw;
                        const float psy = std::sin(prev_yaw);
                        const float pcy = std::cos(prev_yaw);
                        const float wdx = mo->forward * (-psy) + mo->strafe * (-pcy);
                        const float wdz = mo->forward * ( pcy) + mo->strafe * (-psy);
                        const float in_mag = std::hypot(mo->forward, mo->strafe);
                        const float asy = std::sin(sm_smk_yaw);
                        const float acy = std::cos(sm_smk_yaw);
                        float pf = wdx * (-asy) + wdz * ( acy);
                        float ps = wdx * (-acy) + wdz * (-asy);
                        const bool is_push_or_revive =
                            (chosen_reason == CustomSmokeReason::FrontlinePush || chosen_reason == CustomSmokeReason::MedicRevive);
                        if (is_push_or_revive) {
                            if (!std::isfinite(in_mag) || in_mag < 0.20f) {
                                pf = 0.90f;
                                ps = 0.0f;
                            }
                            mo->forward = ClampF(pf, -1.0f, 1.0f);
                            mo->strafe  = ClampF(ps, -1.0f, 1.0f);
                            mo->sprint  = (mo->forward > 0.75f && yaw_err < 0.35f) ? 1U : 0U;
                        } else {
                            if (!std::isfinite(in_mag) || in_mag < 0.25f) {
                                pf = 0.0f;
                                ps = ((bot_idx & 1) == 0) ? 0.65f : -0.65f;
                            }
                            mo->forward = ClampF(pf, -1.0f, 1.0f);
                            mo->strafe  = ClampF(ps, -1.0f, 1.0f);
                            mo->sprint  = 0U;
                        }
                    } else {
                        mo->sprint  = 0U;
                        mo->forward = 0.0f;
                        mo->strafe  = 0.0f;
                    }
                    mo->yaw   = sm_smk_yaw;
                    mo->pitch = ss.aim_pitch;
                    rt.WriteEntryYaw(bot_idx, sm_smk_yaw);
                    ++g_v04_lethal_diag_stats.grn_rej_smoke_preempt;
                    return true;
                }
            }
        }
    }

    // ---------------- 3B. Wave 2C (bit9) 全杀伤投掷物高效快投 ----------------
    const bool ops_atk_lethal = (shared.ops_mode_active != 0U) &&
                                (shared.ops_attacker_team > 0) &&
                                (self.team == shared.ops_attacker_team);
    if (!lethal_enabled || (!ops_atk_lethal && is_approach)) {
        return false;
    }
    ++g_v04_lethal_diag_stats.grn_eval_calls;
    if (now_tick < ss.lethal_cd_until) {
        ++g_v04_lethal_diag_stats.grn_rej_cd;
        return false;
    }
    const uint64_t team_lethal_gap = ops_atk_lethal ? 1ULL : 10ULL;
    if ((self.team == 1 || self.team == 2) &&
        last_team_lethal_tick_[self.team] != 0ULL &&
        now_tick < last_team_lethal_tick_[self.team] + team_lethal_gap) {
        ++g_v04_lethal_diag_stats.grn_rej_cd;
        return false; // 行动攻方 1t 齐射覆盖 / 默认 10t 短节流
    }

    // 硬护栏 3 (血量): 默认 <45 HP 禁扔，行动攻方放宽至 <15 HP
    const float self_hp = rt.ReadBotHealth(bot_idx);
    if (self_hp < (ops_atk_lethal ? 15.0f : 45.0f)) {
        ++g_v04_lethal_diag_stats.grn_rej_hp_or_close;
        return false;
    }
    // Wave S2-A2: 近战禁切杀伤雷抢占主武器开火权（行动攻方拉回 <11.0m，禁止突击/支援在 12m 内收枪掏雷当滚木）
    const float close_enemy_lock_r = ops_atk_lethal ? 11.0f : 10.0f;
    if (HasCloseEnemyWithin(bot_idx, self, l1, close_enemy_lock_r, &targeting) ||
        (self.combat_state != 0U && Dist2D(self.pos, self.combat_target_pos) < close_enemy_lock_r)) {
        ++g_v04_lethal_diag_stats.grn_rej_hp_or_close;
        return false;
    }
    if (!ops_atk_lethal) {
        const bool recently_hit_12s = (last_damage_tick != 0ULL && now_tick >= last_damage_tick && (now_tick - last_damage_tick) <= 36ULL);
        if (recently_hit_12s && (self.visible != 0U || HasCloseEnemyWithin(bot_idx, self, l1, 14.0f, &targeting))) {
            ++g_v04_lethal_diag_stats.grn_rej_hp_or_close;
            return false;
        }
    }
    // 硬护栏 1 (近距直视交火禁扔：默认 <15m，行动攻方拉回 <12.0m 贴脸直视)
    const float vis_close_r = ops_atk_lethal ? 12.0f : 15.0f;
    if (self.visible != 0U) {
        if (HasCloseEnemyWithin(bot_idx, self, l1, vis_close_r, &targeting) ||
            (self.combat_state != 0U && Dist2D(self.pos, self.combat_target_pos) < vis_close_r)) {
            ++g_v04_lethal_diag_stats.grn_rej_hp_or_close;
            return false;
        }
    }

    GrenadeInfo gi{};
    if (!rt.ReadGrenadeInfo(bot_idx, gi) || !gi.valid || gi.gtype < 0 || gi.gtype == 5) {
        ++g_v04_lethal_diag_stats.grn_rej_gtype_smoke;
        return false;
    }
    // bit15: 局内热禁用燃烧弹 (gtype == 4)，保留破片/冲击/迷你/毒气/反坦雷
    if (gi.gtype == 4 && (shared.phase2_flags & kPhase2FlagDisableIncendiary) != 0U) {
        ++g_v04_lethal_diag_stats.grn_rej_gtype_smoke;
        return false;
    }
    const int32_t lethal_ammo = (gi.clip > 0 ? gi.clip : 0) + (gi.reserve > 0 ? gi.reserve : 0);
    if (lethal_ammo <= 0) {
        ++g_v04_lethal_diag_stats.grn_rej_no_ammo;
        return false;
    }
    const uint32_t min_lethal_rays = ops_atk_lethal ? 1U : 3U;
    if (rt.GetBotRaycastBudget(bot_idx) < min_lethal_rays || rt.IsRaycastBudgetExhausted() != 0U) {
        ++g_v04_lethal_diag_stats.grn_rej_budget;
        return false;
    }

    // 按雷种设定安全最小距离与最大有效射程
    float min_d = 8.5f;
    float max_d = 32.0f;
    if (gi.gtype == 1) {          // Impact 瞬爆
        min_d = 9.0f;
        max_d = 32.0f;
    } else if (gi.gtype == 2) {   // Mini 远投
        min_d = 8.5f;
        max_d = 38.0f;
    } else if (gi.gtype == 3 || gi.gtype == 4) { // Gas / Incendiary 封路
        min_d = 7.5f;
        max_d = 34.0f;
    } else if (gi.gtype == 7) {   // LightAT 反坦雷
        min_d = 8.5f;
        max_d = 26.0f;
    }

    CustomSmokeReason lethal_reason = CustomSmokeReason::None;
    Vec3 cand_drop{};
    uintptr_t cand_target_ent = 0ULL;
    int32_t cand_grp = 1;

    // 场景 L3: 轻型反坦克雷 (gtype==7) 反甲优先 (8..26m)
    if (gi.gtype == 7) {
        VehicleTarget vehs[32]{};
        const int32_t vcnt = rt.ReadVehicleTargets(vehs, 32);
        float best_vd = 9999.0f;
        for (int32_t vi = 0; vi < vcnt; ++vi) {
            const VehicleTarget& v = vehs[vi];
            if (v.hp <= 0.0f || v.team == self.team || (v.team != 1 && v.team != 2)) continue;
            if (v.is_air || (v.center_pos.y - self.pos.y) > 8.0f) continue;
            const float d = Dist2D(self.pos, v.center_pos);
            if (d >= 8.0f && d <= 26.0f && d < best_vd) {
                best_vd         = d;
                cand_drop       = Vec3{v.center_pos.x, v.center_pos.y + v.aim_y_off, v.center_pos.z};
                cand_target_ent = v.entity_ptr;
                lethal_reason   = CustomSmokeReason::LethalAntiArmor;
            }
        }
    }

    // 场景 L0 (行动攻方最高优): 中远距离点内 / 战壕饱和预轰炸引擎 (P1 扎堆质心 -> P2 点内/旗边守军 -> P3 战壕盲区环形散布饱和覆盖)
    if (ops_atk_lethal && lethal_reason == CustomSmokeReason::None) {
        const bool is_dot_g = (gi.gtype == 3 || gi.gtype == 4);
        if (is_dot_g) {
            RefreshDotCacheIfNeeded(rt, now_tick);
        }
        auto has_same_dot_near_l0 = [&](const Vec3& pt) noexcept -> bool {
            if (!is_dot_g) return false;
            for (int32_t k = 0; k < dot_cache_cnt_; ++k) {
                const DotHazard& dh = dot_cache_[k];
                const bool is_gas = (dh.suppression == 2U);
                if ((gi.gtype == 3 && !is_gas) || (gi.gtype == 4 && is_gas)) continue;
                if (Dist2D(dh.pos, pt) <= 1.8f && std::fabs(dh.pos.y - pt.y) <= 3.5f) {
                    return true;
                }
            }
            return false;
        };

        Vec3 unowned_goal_pos{};
        float unowned_goal_progress = 100.0f;
        bool has_unowned_goal = false;
        const int32_t ag = l1.GetOpsAssignedGoal(bot_idx);
        if (ag >= 0 && ag < l1.GetCachedGoalCount()) {
            const GoalInfo& agi = l1.GetCachedGoal(ag);
            if (agi.valid && (agi.owner != self.team || agi.progress < 95.0f)) {
                unowned_goal_pos      = agi.pos;
                unowned_goal_progress = agi.progress;
                has_unowned_goal      = true;
            }
        }
        if (!has_unowned_goal) {
            const uint64_t amask = l1.GetOpsActiveGoalMask();
            const int32_t gcnt = l1.GetCachedGoalCount();
            float best_gd = 9999.0f;
            for (int32_t g = 0; g < gcnt && g < MAX_GOALS; ++g) {
                if (amask != 0ULL && ((amask & (1ULL << g)) == 0ULL)) continue;
                const GoalInfo& agi = l1.GetCachedGoal(g);
                if (!agi.valid || (agi.owner == self.team && agi.progress >= 95.0f)) continue;
                const float dg = Dist2D(self.pos, agi.pos);
                if (dg < best_gd) {
                    best_gd               = dg;
                    unowned_goal_pos      = agi.pos;
                    unowned_goal_progress = agi.progress;
                    has_unowned_goal      = true;
                }
            }
        }

        const int32_t n = l1.GetCachedBotCount();
        const float ops_min_d = (min_d > 9.5f) ? min_d : 9.5f;

        // P1: 点内/战壕敌群扎堆质心（活跃目标旗 <=28m 或任意 8m 聚集 >=2 敌军，哪怕 self.visible==0）
        float best_score = 0.0f;
        Vec3 best_cluster{};
        uintptr_t best_sol = 0ULL;
        int32_t best_cluster_grp = 1;
        for (int32_t i = 0; i < n && i < MAX_BOTS; ++i) {
            const BotSnapshot& e = l1.GetCachedBot(i);
            if (!e.valid || !e.alive || e.team == self.team || (e.team != 1 && e.team != 2)) continue;
            if (std::fabs(e.pos.y - self.pos.y) > 7.0f) continue;
            const float d_e = Dist2D(self.pos, e.pos);
            if (d_e > max_d + 8.0f) continue;
            int32_t grp = 1;
            float sx = e.pos.x, sy = e.pos.y, sz = e.pos.z;
            for (int32_t j = 0; j < n && j < MAX_BOTS; ++j) {
                if (j == i) continue;
                const BotSnapshot& o = l1.GetCachedBot(j);
                if (!o.valid || !o.alive || o.team != e.team) continue;
                if (Dist2D(e.pos, o.pos) <= 8.0f && std::fabs(o.pos.y - e.pos.y) <= 4.0f) {
                    ++grp;
                    sx += o.pos.x; sy += o.pos.y; sz += o.pos.z;
                }
            }
            if (grp < 2) continue;
            const Vec3 cluster_center{sx / static_cast<float>(grp), sy / static_cast<float>(grp), sz / static_cast<float>(grp)};
            const float dc = Dist2D(self.pos, cluster_center);
            if (dc < ops_min_d || dc > max_d) continue;
            if (has_same_dot_near_l0(cluster_center)) continue;
            const bool in_cap_zone = has_unowned_goal && (Dist2D(cluster_center, unowned_goal_pos) <= 28.0f);
            const float sc = static_cast<float>(grp) * 20.0f + (in_cap_zone ? 35.0f : 0.0f) - dc * 0.15f;
            if (sc > best_score) {
                best_score       = sc;
                best_cluster     = cluster_center;
                best_sol         = rt.ReadBotSoldierPtr(i);
                best_cluster_grp = grp;
            }
        }
        if (best_score > 0.0f) {
            cand_drop       = best_cluster;
            cand_target_ent = best_sol;
            cand_grp        = best_cluster_grp;
            lethal_reason   = is_dot_g ? CustomSmokeReason::LethalAreaDeny : CustomSmokeReason::LethalBlindGroup;
        }

        // P2: 点内/旗边任意活体守军（距未占/争夺中目标旗 <=32m，覆盖旗外阻击带，落点 9.5m..max_d）
        if (lethal_reason == CustomSmokeReason::None && has_unowned_goal) {
            float best_p2 = -1e9f;
            Vec3 best_p2_pos{};
            uintptr_t best_p2_sol = 0ULL;
            bool found_p2 = false;
            for (int32_t i = 0; i < n && i < MAX_BOTS; ++i) {
                const BotSnapshot& e = l1.GetCachedBot(i);
                if (!e.valid || !e.alive || e.team == self.team || (e.team != 1 && e.team != 2)) continue;
                if (std::fabs(e.pos.y - self.pos.y) > 7.0f) continue;
                const float dg = Dist2D(e.pos, unowned_goal_pos);
                if (dg > 32.0f) continue;
                const float de = Dist2D(self.pos, e.pos);
                if (de < ops_min_d || de > max_d) continue;
                if (has_same_dot_near_l0(e.pos)) continue;
                const uintptr_t e_sol = rt.ReadBotSoldierPtr(i);
                const bool spotted = (e_sol != 0ULL) && rt.IsSoldierSpotted(e_sol);
                const float sc = (spotted ? 12.0f : 0.0f) + (32.0f - dg) * 0.8f - de * 0.10f;
                if (!found_p2 || sc > best_p2) {
                    found_p2    = true;
                    best_p2     = sc;
                    best_p2_pos = e.pos;
                    best_p2_sol = e_sol;
                }
            }
            if (found_p2) {
                cand_drop       = best_p2_pos;
                cand_target_ent = best_p2_sol;
                cand_grp        = 1;
                lethal_reason   = is_dot_g ? CustomSmokeReason::LethalAreaDeny : CustomSmokeReason::LethalBlindGroup;
            }
        }

        // P3: 战壕/占领区盲区饱和覆盖兜底（活跃未占/争夺中旗点 10.0m..max_d，叠加 3.0~6.5m 确定性环形散布）
        if (lethal_reason == CustomSmokeReason::None && has_unowned_goal) {
            const float d_flag = Dist2D(self.pos, unowned_goal_pos);
            if (d_flag >= 10.0f && d_flag <= max_d && std::fabs(unowned_goal_pos.y - self.pos.y) <= 7.0f) {
                bool has_def_in_26m = false;
                float best_def_d = 9999.0f;
                Vec3 nearest_def_pos = unowned_goal_pos;
                uintptr_t nearest_def_sol = 0ULL;
                for (int32_t i = 0; i < n && i < MAX_BOTS; ++i) {
                    const BotSnapshot& e = l1.GetCachedBot(i);
                    if (!e.valid || !e.alive || e.team == self.team || (e.team != 1 && e.team != 2)) continue;
                    const float dg = Dist2D(e.pos, unowned_goal_pos);
                    if (dg <= 26.0f && dg < best_def_d) {
                        has_def_in_26m  = true;
                        best_def_d      = dg;
                        nearest_def_pos = e.pos;
                        nearest_def_sol = rt.ReadBotSoldierPtr(i);
                    }
                }
                const bool flag_hot = (team_threat_heat != nullptr && heat_dim > 0 &&
                                       QueryThreatHeatAt(team_threat_heat, heat_dim, unowned_goal_pos) >= 8U);
                const bool flag_contested = (unowned_goal_progress > 0.0f && unowned_goal_progress < 95.0f);
                if (has_def_in_26m || flag_hot || flag_contested) {
                    const Vec3 base_pt = has_def_in_26m ? nearest_def_pos : unowned_goal_pos;
                    const uint32_t seed = static_cast<uint32_t>(bot_idx) * 2654435761U ^
                                          static_cast<uint32_t>((now_tick / 90ULL) * 2246822519U);
                    const float ang = (static_cast<float>(seed & 0xFFFFU) / 65536.0f) * 6.2831853f;
                    const float rad = 3.0f + (static_cast<float>((seed >> 16) & 0xFFU) / 255.0f) * 3.5f;
                    Vec3 spread_pt{
                        base_pt.x + std::cos(ang) * rad,
                        base_pt.y,
                        base_pt.z + std::sin(ang) * rad
                    };
                    float ds = Dist2D(self.pos, spread_pt);
                    if (ds < min_d || ds > max_d) {
                        spread_pt = Vec3{
                            base_pt.x - std::cos(ang) * rad,
                            base_pt.y,
                            base_pt.z - std::sin(ang) * rad
                        };
                        ds = Dist2D(self.pos, spread_pt);
                    }
                    if (ds >= min_d && ds <= max_d && !has_same_dot_near_l0(spread_pt)) {
                        cand_drop       = spread_pt;
                        cand_target_ent = nearest_def_sol;
                        cand_grp        = 1;
                        lethal_reason   = is_dot_g ? CustomSmokeReason::LethalAreaDeny : CustomSmokeReason::LethalBlindGroup;
                    }
                }
            }
        }
    }

    // 场景 L0-Def (行动模式守方压制投雷): 活跃旗点被争夺或热力 >=8 且有活体攻方位于旗圈 <=28m、距自身 [min_d, max_d]
    if (shared.ops_mode_active != 0U && !ops_atk_lethal && lethal_reason == CustomSmokeReason::None) {
        const bool is_dot_g = (gi.gtype == 3 || gi.gtype == 4);
        if (is_dot_g) {
            RefreshDotCacheIfNeeded(rt, now_tick);
        }
        auto has_same_dot_near_l0def = [&](const Vec3& pt) noexcept -> bool {
            if (!is_dot_g) return false;
            for (int32_t k = 0; k < dot_cache_cnt_; ++k) {
                const DotHazard& dh = dot_cache_[k];
                const bool is_gas = (dh.suppression == 2U);
                if ((gi.gtype == 3 && !is_gas) || (gi.gtype == 4 && is_gas)) continue;
                if (Dist2D(dh.pos, pt) <= 4.0f && std::fabs(dh.pos.y - pt.y) <= 3.5f) {
                    return true;
                }
            }
            return false;
        };

        const uint64_t amask = l1.GetOpsActiveGoalMask();
        const int32_t gcnt = l1.GetCachedGoalCount();
        const int32_t n = l1.GetCachedBotCount();
        float best_def_sc = -1e9f;
        Vec3 best_def_pos{};
        uintptr_t best_def_sol = 0ULL;
        int32_t best_def_grp = 1;
        bool found_def = false;
        for (int32_t g = 0; g < gcnt && g < MAX_GOALS; ++g) {
            if (amask != 0ULL && ((amask & (1ULL << g)) == 0ULL)) continue;
            const GoalInfo& agi = l1.GetCachedGoal(g);
            if (!agi.valid) continue;
            const bool contested = (agi.owner != self.team || agi.progress < 95.0f);
            const bool flag_hot = (team_threat_heat != nullptr && heat_dim > 0 &&
                                   QueryThreatHeatAt(team_threat_heat, heat_dim, agi.pos) >= 8U);
            if (!contested && !flag_hot) continue;
            for (int32_t i = 0; i < n && i < MAX_BOTS; ++i) {
                const BotSnapshot& e = l1.GetCachedBot(i);
                if (!e.valid || !e.alive || e.team == self.team || (e.team != 1 && e.team != 2)) continue;
                if (std::fabs(e.pos.y - self.pos.y) > 7.0f) continue;
                const float dg = Dist2D(e.pos, agi.pos);
                if (dg > 28.0f) continue;
                const float de = Dist2D(self.pos, e.pos);
                if (de < min_d || de > max_d) continue;
                if (has_same_dot_near_l0def(e.pos)) continue;
                int32_t grp = 1;
                for (int32_t j = 0; j < n && j < MAX_BOTS; ++j) {
                    if (j == i) continue;
                    const BotSnapshot& o = l1.GetCachedBot(j);
                    if (!o.valid || !o.alive || o.team != e.team) continue;
                    if (Dist2D(e.pos, o.pos) <= 6.5f && std::fabs(o.pos.y - e.pos.y) <= 3.5f) {
                        ++grp;
                    }
                }
                const uintptr_t e_sol = rt.ReadBotSoldierPtr(i);
                const bool spotted = (e_sol != 0ULL) && rt.IsSoldierSpotted(e_sol);
                const float sc = static_cast<float>(grp) * 12.0f + (spotted ? 8.0f : 0.0f) +
                                 (28.0f - dg) * 0.6f - de * 0.10f;
                if (!found_def || sc > best_def_sc) {
                    found_def    = true;
                    best_def_sc  = sc;
                    best_def_pos = e.pos;
                    best_def_sol = e_sol;
                    best_def_grp = grp;
                }
            }
        }
        if (found_def) {
            cand_drop       = best_def_pos;
            cand_target_ent = best_def_sol;
            cand_grp        = best_def_grp;
            lethal_reason   = is_dot_g ? CustomSmokeReason::LethalAreaDeny : CustomSmokeReason::LethalBlindGroup;
        }
    }

    // 场景 L2: 燃烧弹 (4) / 毒气弹 (3) 封锁敌群通路或争议据点（4m 内 DOT 去重）
    if (lethal_reason == CustomSmokeReason::None && (gi.gtype == 3 || gi.gtype == 4)) {
        RefreshDotCacheIfNeeded(rt, now_tick);
        auto has_same_dot_near = [&](const Vec3& pt) noexcept -> bool {
            for (int32_t k = 0; k < dot_cache_cnt_; ++k) {
                const DotHazard& dh = dot_cache_[k];
                const bool is_gas = (dh.suppression == 2U);
                if ((gi.gtype == 3 && !is_gas) || (gi.gtype == 4 && is_gas)) continue;
                if (Dist2D(dh.pos, pt) <= 4.0f && std::fabs(dh.pos.y - pt.y) <= 3.5f) {
                    return true;
                }
            }
            return false;
        };

        const int32_t n = l1.GetCachedBotCount();
        float best_score = 0.0f;
        Vec3 best_pt{};
        int32_t best_l2_grp = 1;
        for (int32_t i = 0; i < n && i < MAX_BOTS; ++i) {
            const BotSnapshot& e = l1.GetCachedBot(i);
            if (!e.valid || !e.alive || e.team == self.team || (e.team != 1 && e.team != 2)) continue;
            const float d = Dist2D(self.pos, e.pos);
            if (d < 10.0f || d > 34.0f || std::fabs(e.pos.y - self.pos.y) > 6.0f) continue;
            int32_t grp = 1;
            float sx = e.pos.x, sy = e.pos.y, sz = e.pos.z;
            for (int32_t j = 0; j < n && j < MAX_BOTS; ++j) {
                if (j == i) continue;
                const BotSnapshot& o = l1.GetCachedBot(j);
                if (!o.valid || !o.alive || o.team != e.team) continue;
                if (Dist2D(e.pos, o.pos) <= 6.5f && std::fabs(o.pos.y - e.pos.y) <= 3.5f) {
                    ++grp;
                    sx += o.pos.x; sy += o.pos.y; sz += o.pos.z;
                }
            }
            if (grp >= 2) {
                const Vec3 c{sx / static_cast<float>(grp), sy / static_cast<float>(grp), sz / static_cast<float>(grp)};
                const float dc = Dist2D(self.pos, c);
                if (dc >= min_d && dc <= max_d && !has_same_dot_near(c)) {
                    const float sc = static_cast<float>(grp) * 10.0f - dc * 0.15f;
                    if (sc > best_score) {
                        best_score  = sc;
                        best_pt     = c;
                        best_l2_grp = grp;
                    }
                }
            }
        }
        if (best_score > 0.0f) {
            cand_drop     = best_pt;
            cand_grp      = best_l2_grp;
            lethal_reason = CustomSmokeReason::LethalAreaDeny;
        } else if (self.combat_state != 0U) {
            // 纳入人类玩家与当前交火目标：min_d..max_d 看到架枪/对枪目标直接甩燃烧弹/毒气弹压制逼位！
            const float dc = Dist2D(self.pos, self.combat_target_pos);
            if (dc >= min_d && dc <= max_d && std::fabs(self.combat_target_pos.y - self.pos.y) <= 6.0f &&
                !has_same_dot_near(self.combat_target_pos)) {
                cand_drop     = self.combat_target_pos;
                cand_grp      = 1;
                lethal_reason = CustomSmokeReason::LethalAreaDeny;
            }
        }
        if (lethal_reason == CustomSmokeReason::None) {
            // 争议旗点封路
            const int32_t gcnt = rt.GetGoalCount();
            float best_gd = 9999.0f;
            for (int32_t g = 0; g < gcnt && g < MAX_GOALS; ++g) {
                GoalInfo ginfo{};
                if (!rt.ReadGoal(g, ginfo, shared.guard_skips) || !ginfo.valid) continue;
                if (ginfo.owner == self.team && ginfo.progress >= 95.0f) continue;
                const float dg = Dist2D(self.pos, ginfo.pos);
                if (dg < 10.0f || dg > 34.0f || std::fabs(ginfo.pos.y - self.pos.y) > 6.0f) continue;
                if (has_same_dot_near(ginfo.pos)) continue;
                const bool hot = (QueryThreatHeatAt(team_threat_heat, heat_dim, ginfo.pos) >= 25U);
                bool enemy_in_flag = false;
                for (int32_t j = 0; j < n && j < MAX_BOTS; ++j) {
                    const BotSnapshot& e = l1.GetCachedBot(j);
                    if (e.valid && e.alive && e.team != self.team && (e.team == 1 || e.team == 2) &&
                        Dist2D(e.pos, ginfo.pos) <= 20.0f) {
                        enemy_in_flag = true;
                        break;
                    }
                }
                if ((enemy_in_flag || hot) && dg < best_gd) {
                    best_gd       = dg;
                    cand_drop     = ginfo.pos;
                    cand_grp      = 1;
                    lethal_reason = CustomSmokeReason::LethalAreaDeny;
                }
            }
        }
    }

    // 场景 L1: 掩体/拐角/房间内不可见敌群盲炸（核心提效源！）
    if (lethal_reason == CustomSmokeReason::None) {
        const int32_t n = l1.GetCachedBotCount();
        const float unspotted_blind_max = (std::min)(max_d, 28.0f);
        const float single_max = (gi.gtype == 7) ? 22.0f : unspotted_blind_max;
        const float group_max  = (gi.gtype == 7) ? 22.0f : max_d;
        float best_score = 0.0f;
        Vec3 best_pt{};
        uintptr_t best_sol = 0ULL;
        int32_t best_l1_grp = 1;
        for (int32_t i = 0; i < n && i < MAX_BOTS; ++i) {
            const BotSnapshot& e = l1.GetCachedBot(i);
            if (!e.valid || !e.alive || e.team == self.team || (e.team != 1 && e.team != 2)) continue;
            const float d = Dist2D(self.pos, e.pos);
            if (d < min_d || d > group_max || std::fabs(e.pos.y - self.pos.y) > 6.0f) continue;
            int32_t grp = 1;
            float sx = e.pos.x, sy = e.pos.y, sz = e.pos.z;
            for (int32_t j = 0; j < n && j < MAX_BOTS; ++j) {
                if (j == i) continue;
                const BotSnapshot& o = l1.GetCachedBot(j);
                if (!o.valid || !o.alive || o.team != e.team) continue;
                if (Dist2D(e.pos, o.pos) <= 6.0f && std::fabs(o.pos.y - e.pos.y) <= 3.5f) {
                    ++grp;
                    sx += o.pos.x; sy += o.pos.y; sz += o.pos.z;
                }
            }
            const uintptr_t e_sol = rt.ReadBotSoldierPtr(i);
            const bool spotted = (e_sol != 0ULL) && rt.IsSoldierSpotted(e_sol);
            // 盲区敌群 (>=2人) 或单敌 (14..max_d 交火压制 / min_d..min(max_d,28m) 盲区逼位)
            const bool qualifies = (grp >= 2) ||
                                   (d >= 14.0f && d <= max_d && (spotted || self.visible != 0U)) ||
                                   (self.visible == 0U && d <= single_max && (spotted || d <= unspotted_blind_max));
            if (!qualifies) continue;
            const Vec3 c{sx / static_cast<float>(grp), sy / static_cast<float>(grp), sz / static_cast<float>(grp)};
            const float dc = Dist2D(self.pos, c);
            if (dc < min_d || dc > group_max) continue;
            const float sc = static_cast<float>(grp) * 12.0f + (self.visible == 0U ? 6.0f : 0.0f) +
                             (spotted ? 4.0f : 0.0f) - dc * 0.20f;
            if (sc > best_score) {
                best_score  = sc;
                best_pt     = c;
                best_sol    = e_sol;
                best_l1_grp = grp;
            }
        }
        if (best_score > 0.0f) {
            cand_drop       = best_pt;
            cand_target_ent = best_sol;
            cand_grp        = best_l1_grp;
            lethal_reason   = CustomSmokeReason::LethalBlindGroup;
        } else if (self.combat_state != 0U) {
            // 纳入人类玩家：min_d..max_d 内对当前交火目标（如趴地架枪玩家）主动甩破片/冲击/迷你雷！
            const float dc = Dist2D(self.pos, self.combat_target_pos);
            if (dc >= min_d && dc <= max_d && std::fabs(self.combat_target_pos.y - self.pos.y) <= 6.0f) {
                cand_drop     = self.combat_target_pos;
                cand_grp      = 1;
                lethal_reason = CustomSmokeReason::LethalBlindGroup;
            }
        }
    }

    // 场景 L4: 掩体僵持 / 敌人缩回掩体拐角 0.3..2.5s 内精准补雷收割（无 handoff 时在交火且射界受阻下回退 combat_target_pos）
    if (lethal_reason == CustomSmokeReason::None) {
        const bool use_handoff = (has_handoff_threat && handoff_threat_pos != nullptr);
        const bool use_combat_fallback = (!use_handoff && self.combat_state != 0U && shot_clear == 0U);
        if (use_handoff || use_combat_fallback) {
            const Vec3 stalemate_pos = use_handoff ? *handoff_threat_pos : self.combat_target_pos;
            bool allow_stalemate = use_combat_fallback;
            if (use_handoff) {
                const bool recent_duck = (last_combat_tick > 0ULL && now_tick > last_combat_tick &&
                                          (now_tick - last_combat_tick) >= 9ULL && (now_tick - last_combat_tick) <= 75ULL);
                bool near_wall = false;
                if (!recent_duck && shot_clear == 0U) {
                    near_wall = true;
                } else if (!recent_duck) {
                    BotNav* nav = rt.GetBotNav(bot_idx, shared.guard_skips);
                    NavMeshHeader hdr{};
                    if (nav != nullptr && ResolveNavHeader(nav->navmesh_ptr, hdr, now_tick)) {
                        const NavCellSample smp = TerrainMap::SampleAt(hdr, self.pos.x, self.pos.y, self.pos.z);
                        near_wall = smp.valid && smp.near_wall;
                    }
                }
                allow_stalemate = (recent_duck || shot_clear == 0U || near_wall);
            }
            if (allow_stalemate) {
                const float dh = Dist2D(self.pos, stalemate_pos);
                if (dh >= min_d && dh <= max_d && std::fabs(stalemate_pos.y - self.pos.y) <= 6.0f) {
                    cand_drop     = stalemate_pos;
                    cand_grp      = 1;
                    lethal_reason = CustomSmokeReason::LethalStalemate;
                }
            }
        }
    }

    if (lethal_reason == CustomSmokeReason::None) {
        ++g_v04_lethal_diag_stats.grn_rej_no_target;
        return false;
    }

    const float d_throw = Dist2D(self.pos, cand_drop);
    if (d_throw < min_d || d_throw > max_d) {
        ++g_v04_lethal_diag_stats.grn_rej_no_target;
        return false;
    }
    // 避免队友重复叠扔杀伤雷浪费弹药（BF1 无友伤：爆破雷默认去重收紧至 3.0m，行动攻方或 grp>=2 扎堆敌军豁免；DOT 保留 1.8m/5.5m）
    const bool is_dot_hazard = (gi.gtype == 3 || gi.gtype == 4);
    const bool skip_blast_dedup = (!is_dot_hazard && (ops_atk_lethal || cand_grp >= 2));
    if (!skip_blast_dedup) {
        const float hazard_dedup_r = is_dot_hazard
                                         ? (ops_atk_lethal ? 1.8f : 5.5f)
                                         : 3.0f;
        if (targeting.HasFriendlyHazardNear(self.team, cand_drop, hazard_dedup_r, now_tick)) {
            ++g_v04_lethal_diag_stats.grn_rej_no_target;
            return false;
        }
    }

    float lethal_pitch = 0.25f;
    if (!SolveGrenadeParabolicPitch(d_throw, cand_drop.y - self.pos.y, gi.vy, gi.vz, gi.gravity, lethal_pitch)) {
        ++g_v04_lethal_diag_stats.grn_rej_pitch_fail;
        return false;
    }

    // 2 段抛物线射线预检（先测高抛弧，若在亚眠巷道/阳台下撞屋檐则降为低平弧线复测；行动攻方允许微偏落点再试一次）
    const uintptr_t self_sol = rt.ReadBotSoldierPtr(bot_idx);
    const Vec3 eye{self.pos.x, self.pos.y + 1.45f, self.pos.z};
    const Vec3 drop_hi{cand_drop.x, cand_drop.y + 0.8f, cand_drop.z};
    const float apex_add_hi = ClampF(0.14f * d_throw, 1.2f, 3.8f);
    const Vec3 apex_hi{
        (self.pos.x + cand_drop.x) * 0.5f,
        (std::max)(eye.y, drop_hi.y) + apex_add_hi,
        (self.pos.z + cand_drop.z) * 0.5f
    };
    bool arc_ok = false;
    if (ops_atk_lethal && rt.GetBotRaycastBudget(bot_idx) < 2U) {
        arc_ok = (TrackedRaycast(rt, bot_idx, eye, apex_hi, self_sol, 0ULL) != 0U);
    } else {
        arc_ok = (TrackedRaycast(rt, bot_idx, eye, apex_hi, self_sol, 0ULL) != 0U) &&
                 (TrackedRaycast(rt, bot_idx, apex_hi, drop_hi, self_sol, cand_target_ent) != 0U);
        if (!arc_ok && rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) >= 2U) {
            const Vec3 apex_lo{
                (self.pos.x + cand_drop.x) * 0.5f,
                (std::max)(eye.y, drop_hi.y) + 0.75f,
                (self.pos.z + cand_drop.z) * 0.5f
            };
            arc_ok = (TrackedRaycast(rt, bot_idx, eye, apex_lo, self_sol, 0ULL) != 0U) &&
                     (TrackedRaycast(rt, bot_idx, apex_lo, drop_hi, self_sol, cand_target_ent) != 0U);
        }
        if (!arc_ok && ops_atk_lethal && rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) >= 2U) {
            const float inv_d = (d_throw > 0.1f) ? (1.0f / d_throw) : 0.0f;
            const float px = -(cand_drop.z - self.pos.z) * inv_d;
            const float pz =  (cand_drop.x - self.pos.x) * inv_d;
            const float sgn = ((bot_idx & 1) == 0) ? 1.8f : -1.8f;
            const Vec3 shifted_drop{cand_drop.x + px * sgn, cand_drop.y, cand_drop.z + pz * sgn};
            const float sd = Dist2D(self.pos, shifted_drop);
            float shifted_pitch = lethal_pitch;
            if (sd >= min_d && sd <= max_d &&
                SolveGrenadeParabolicPitch(sd, shifted_drop.y - self.pos.y, gi.vy, gi.vz, gi.gravity, shifted_pitch)) {
                const Vec3 sdrop_hi{shifted_drop.x, shifted_drop.y + 0.8f, shifted_drop.z};
                const Vec3 sapex_lo{
                    (self.pos.x + shifted_drop.x) * 0.5f,
                    (std::max)(eye.y, sdrop_hi.y) + 0.75f,
                    (self.pos.z + shifted_drop.z) * 0.5f
                };
                if ((TrackedRaycast(rt, bot_idx, eye, sapex_lo, self_sol, 0ULL) != 0U) &&
                    (TrackedRaycast(rt, bot_idx, sapex_lo, sdrop_hi, self_sol, cand_target_ent) != 0U)) {
                    cand_drop    = shifted_drop;
                    lethal_pitch = shifted_pitch;
                    arc_ok       = true;
                }
            }
        }
        // S4-A1 行动攻方高墙兜底弧：若 apex_hi / apex_lo / ±1.8m 侧偏全败，落点向自身回缩 25% (lerp 0.75) 做 1 次低弧复检
        if (!arc_ok && ops_atk_lethal && rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) >= 2U) {
            const Vec3 pulled_drop{
                self.pos.x + (cand_drop.x - self.pos.x) * 0.75f,
                self.pos.y + (cand_drop.y - self.pos.y) * 0.75f,
                self.pos.z + (cand_drop.z - self.pos.z) * 0.75f
            };
            const float pd = Dist2D(self.pos, pulled_drop);
            float pulled_pitch = lethal_pitch;
            if (pd >= min_d && pd <= max_d && pd >= 7.5f &&
                SolveGrenadeParabolicPitch(pd, pulled_drop.y - self.pos.y, gi.vy, gi.vz, gi.gravity, pulled_pitch)) {
                const Vec3 pdrop_hi{pulled_drop.x, pulled_drop.y + 0.8f, pulled_drop.z};
                const Vec3 papex_lo{
                    (self.pos.x + pulled_drop.x) * 0.5f,
                    (std::max)(eye.y, pdrop_hi.y) + 1.0f,
                    (self.pos.z + pulled_drop.z) * 0.5f
                };
                if ((TrackedRaycast(rt, bot_idx, eye, papex_lo, self_sol, 0ULL) != 0U) &&
                    (TrackedRaycast(rt, bot_idx, papex_lo, pdrop_hi, self_sol, cand_target_ent) != 0U)) {
                    cand_drop    = pulled_drop;
                    lethal_pitch = pulled_pitch;
                    arc_ok       = true;
                }
            }
        }
    }
    if (!arc_ok) {
        ++g_v04_lethal_diag_stats.grn_rej_ray_fail;
        return false;
    }

    // 启动杀伤雷快投状态机（Aim 3..7t -> Press 3t -> Confirm 后台扣弹登记 ActiveHazardZone）
    ss.phase            = CustomSmokePhase::Aim;
    ss.reason           = lethal_reason;
    ss.is_lethal        = true;
    ss.gtype            = gi.gtype;
    ss.phase_enter_tick = now_tick;
    ss.ammo_before      = lethal_ammo;
    ss.drop_pos         = cand_drop;
    ss.aim_yaw          = CalcHeadingYaw(cand_drop.x - self.pos.x, cand_drop.z - self.pos.z);
    ss.aim_pitch        = lethal_pitch;
    ss.input_held       = false;

    mo->fire   = 0U;
    mo->ads    = 0U;
    mo->reload = 0U;
    const float sm_leth_yaw = SmoothApproachYawLocal(self.yaw, ss.aim_yaw, 0.34f);
    // 护栏 4: 绝不原地罚站！行动攻方与 FrontlinePush 同构保持全速前压冲点丢雷
    const float in_mag = std::hypot(mo->forward, mo->strafe);
    if (ops_atk_lethal) {
        const float yaw_err = std::fabs(WrapPiLocal(ss.aim_yaw - self.yaw));
        if (!std::isfinite(in_mag) || in_mag < 0.20f) {
            mo->forward = 0.90f;
            mo->strafe  = 0.0f;
        } else {
            const bool mo_yaw_ok = std::isfinite(mo->yaw) && (std::fabs(mo->yaw) > 1e-4f);
            const float prev_yaw = mo_yaw_ok ? mo->yaw : self.yaw;
            const float psy = std::sin(prev_yaw);
            const float pcy = std::cos(prev_yaw);
            const float wdx = mo->forward * (-psy) + mo->strafe * (-pcy);
            const float wdz = mo->forward * ( pcy) + mo->strafe * (-psy);
            const float asy = std::sin(sm_leth_yaw);
            const float acy = std::cos(sm_leth_yaw);
            mo->forward = ClampF(wdx * (-asy) + wdz * ( acy), -1.0f, 1.0f);
            mo->strafe  = ClampF(wdx * (-acy) + wdz * (-asy), -1.0f, 1.0f);
        }
        mo->sprint = (mo->forward > 0.75f && yaw_err < 0.35f) ? 1U : 0U;
    } else {
        if (!std::isfinite(in_mag) || in_mag < 0.25f) {
            mo->forward = 0.0f;
            mo->strafe  = ((bot_idx & 1) == 0) ? 0.45f : -0.45f;
        } else {
            const bool mo_yaw_ok = std::isfinite(mo->yaw) && (std::fabs(mo->yaw) > 1e-4f);
            const float prev_yaw = mo_yaw_ok ? mo->yaw : self.yaw;
            const float psy = std::sin(prev_yaw);
            const float pcy = std::cos(prev_yaw);
            const float wdx = mo->forward * (-psy) + mo->strafe * (-pcy);
            const float wdz = mo->forward * ( pcy) + mo->strafe * (-psy);
            const float asy = std::sin(sm_leth_yaw);
            const float acy = std::cos(sm_leth_yaw);
            mo->forward = ClampF(wdx * (-asy) + wdz * ( acy), -0.75f, 0.75f);
            mo->strafe  = ClampF(wdx * (-acy) + wdz * (-asy), -0.75f, 0.75f);
        }
        mo->sprint = 0U;
    }
    mo->yaw    = sm_leth_yaw;
    mo->pitch  = ss.aim_pitch;
    rt.WriteEntryYaw(bot_idx, sm_leth_yaw);
    return true;
}

// ============================================================================
// Wave 2C (bit10): 避雷 / 避火 / 避毒气紧急规避状态机 (HazardEvadeFSM)
// ============================================================================
bool TacticalPhase2::ProcessHazardEvadeOnBotMove(int32_t bot_idx,
                                                 BotMoveOut* mo,
                                                 uint8_t door_or_vault_active,
                                                 IBf1Runtime& rt,
                                                 const L1Director& l1,
                                                 const TargetingAggroSystem& targeting,
                                                 BrainSharedState& shared,
                                                 uint64_t now_tick) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS || mo == nullptr) {
        return false;
    }
    BotHazardEvadeState& ev = evade_[bot_idx];
    const bool enabled = (shared.enable != 0U) && ((shared.phase2_flags & kPhase2FlagHazardEvade) != 0U);
    if (!enabled) {
        ev.active = false;
        return false;
    }

    BotSnapshot self = l1.GetCachedBot(bot_idx);
    if (!self.valid || self.bot_idx != bot_idx) {
        if (!rt.ReadBotSnapshot(bot_idx, self, shared.guard_skips)) {
            ev.active = false;
            return false;
        }
    }
    if (!self.valid || !self.alive) {
        ev.active = false;
        return false;
    }

    RefreshDotCacheIfNeeded(rt, now_tick);

    struct EvadeThreat {
        Vec3  pos{};
        float danger_r = 5.5f;
    };
    EvadeThreat threats[64]{};
    int32_t threat_cnt = 0;

    const float self_hp = rt.ReadBotHealth(bot_idx);
    const bool close_gunfight = (self.visible != 0U) && HasCloseEnemyWithin(bot_idx, self, l1, 15.0f, &targeting);

    // 1. 全图 DOT 快照 (0x1808B1BB0)：
    // - 毒气云 (suppression==2)：BF1 原生 Bot 自动戴防毒面具 + VuCombat 切腰射，彻底忽略，绝不因毒气转身露背或绕路；
    // - 信号弹小火苗 (radius<2.0m)：彻底忽略；
    // - 大面积燃烧弹火海 (radius>=2.0m)：引入个体性格/兵种/血量差异——血量健康 (>=55HP) 的激进 Bot（突击 45% / 医支 25% / 侦察 10%）
    //   直接顶火硬上不退避；谨慎或残血 Bot 在踩进火心 (0.75*r) 时快速脱出火心。
    const uint32_t fire_bravery_h = ((static_cast<uint32_t>(bot_idx) * 2654435761U) >> 24) % 100U;
    // v0.4 友方火/信号弹根治: 侦察兵抗火胆量由 10% 提至 30%，消除侦察遇火过度退缩不敢前进
    const uint32_t fire_bravery_th = (self.bot_class == 0) ? 45U : ((self.bot_class == 3) ? 30U : 25U);
    const bool aggressive_fire_rusher = (self_hp >= 55.0f) && (fire_bravery_h < fire_bravery_th);
    for (int32_t i = 0; i < dot_cache_cnt_ && threat_cnt < 64; ++i) {
        const DotHazard& dh = dot_cache_[i];
        if (std::fabs(dh.pos.y - self.pos.y) > 3.0f) continue;
        // 友军无害火/毒气彻底忽略（严格遵循 BF1 无友伤但自伤规则）
        if (targeting.IsDotFriendlyHarmless(self.team, bot_idx, dh.pos, dh.suppression == 2U, dh.infinite, now_tick)) {
            continue;
        }
        if (dh.suppression == 2U) {
            // 彻底移除毒气局部回退规避，杜绝“进毒气-退1.2s-冷却重进”进退两难横跳！
            // 突击/医疗/支援戴防毒面具腰射推进，侦察在 OnEdgeCost 寻路层直接大代价绕开
            continue;
        }
        // 实机实锤：信号弹小火苗 dmg=3 / rad=0.25，燃烧弹火海 dmg=10 / rad=2.20；
        // 彻底关闭侦察 (3) 与医疗 (1) 的避火退避；突击/支援仅在残血 (<45HP) 踩入真实高伤火海时脱出火心，
        // 彻底杜绝任何兵种因友方火/信号弹在路口停步不敢前进！
        if (self.bot_class != 3 && self.bot_class != 1 && dh.damage >= 8U && dh.radius >= 2.0f) {
            if (!aggressive_fire_rusher && self_hp < 45.0f) {
                threats[threat_cnt++] = EvadeThreat{dh.pos, ClampF(dh.radius * 0.70f, 1.8f, 3.2f)};
            }
        }
    }

    // 2. 32 槽 ActiveHazardZone 表（自研杀伤雷 + 炸药 + BotGrenadeState + 人类 Slot 6 扣弹）
    ActiveHazardZone hz_buf[kMaxHazardZones]{};
    const int32_t hz_cnt = targeting.CopyActiveHazards(hz_buf, kMaxHazardZones, now_tick);
    for (int32_t i = 0; i < hz_cnt && threat_cnt < 64; ++i) {
        const ActiveHazardZone& h = hz_buf[i];
        if (std::fabs(h.pos.y - self.pos.y) > 3.0f) continue;
        // 严格遵守 BF1 无友伤规则：仅躲敌方雷、未知来源雷、或自己扔的雷（绝不误躲队友无伤雷！）
        if (h.team != 0 && h.team == self.team && h.owner_bot_idx != bot_idx) {
            continue;
        }
        // 毒气雷/燃烧雷落点不触发保守逃跑（毒气戴面具，燃烧弹由 DOT 火心/温和绕路处理）
        if (h.kind == HazardKind::Gas || h.kind == HazardKind::Incendiary) {
            continue;
        }
        // 拟人 0.20s (6t) 反应延迟：敌方刚投出的延时手雷不瞬间读内存开跑
        if (h.kind != HazardKind::Impact && h.owner_bot_idx != bot_idx &&
            now_tick < h.start_tick + 6ULL) {
            continue;
        }
        threats[threat_cnt++] = EvadeThreat{h.pos, ClampF(h.radius, 4.2f, 5.5f)};
    }

    if (threat_cnt <= 0) {
        ev.active        = false;
        ev.has_stuck_dir = false;
        return false;
    }

    // 判定是否处于危险半径内（活跃期仅带 +0.6m 轻微迟滞，快进快出不堵房间）
    const float margin = ev.active ? 0.6f : 0.0f;
    bool in_danger = false;
    float min_threat_d = 9999.0f;
    for (int32_t i = 0; i < threat_cnt; ++i) {
        const float d = Dist2D(self.pos, threats[i].pos);
        if (d < min_threat_d) min_threat_d = d;
        if (d < (threats[i].danger_r + margin)) {
            in_danger = true;
        }
    }

    if (!in_danger) {
        ev.active        = false;
        ev.has_stuck_dir = false;
        return false;
    }

    // 真关门交互时仅在极近危险 (<3.5m) 强接管
    if (!ev.active && door_or_vault_active != 0U && min_threat_d >= 3.5f) {
        return false;
    }

    // 单次规避硬上限 36t (1.2s) 防保守拉扯/堵房间
    if (ev.active && now_tick >= ev.enter_tick + 36ULL) {
        ev.active        = false;
        ev.has_stuck_dir = false;
        ev.cd_until_tick = now_tick + 20ULL;
        return false;
    }
    if (!ev.active && now_tick < ev.cd_until_tick) {
        return false;
    }

    // 死角防卡翻向：连续 15t 位移 <0.35m 自动标记旧方向受阻并重选次优开阔出口
    if (ev.active && now_tick >= ev.anchor_tick + 15ULL) {
        if (Dist2D(self.pos, ev.anchor_pos) < 0.35f) {
            ev.has_stuck_dir   = true;
            ev.stuck_dx        = ev.esc_dx;
            ev.stuck_dz        = ev.esc_dz;
            ev.dir_valid_until = 0ULL;
        } else {
            ev.has_stuck_dir = false;
        }
        ev.anchor_pos  = self.pos;
        ev.anchor_tick = now_tick;
    }

    // 矢量合成 + 8 方向 NavMesh 开阔出口选优（缓存 15t 防左右抽搐）
    if (!ev.active || now_tick >= ev.dir_valid_until) {
        float ex = 0.0f;
        float ez = 0.0f;
        for (int32_t i = 0; i < threat_cnt; ++i) {
            const float d = Dist2D(self.pos, threats[i].pos);
            if (d >= threats[i].danger_r + 1.5f) continue;
            float dx = self.pos.x - threats[i].pos.x;
            float dz = self.pos.z - threats[i].pos.z;
            float inv_d = 1.0f;
            if (d <= 0.05f) {
                dx    = std::sin(self.yaw);
                dz    = -std::cos(self.yaw);
                inv_d = 1.0f;
            } else {
                inv_d = 1.0f / (std::max)(d, 0.2f);
            }
            const float w = (threats[i].danger_r - d + 1.5f) / (std::max)(threats[i].danger_r, 1.0f);
            ex += dx * inv_d * w;
            ez += dz * inv_d * w;
        }
        float blen = std::hypot(ex, ez);
        float bx = 0.0f, bz = -1.0f;
        if (std::isfinite(blen) && blen > 1e-4f) {
            bx = ex / blen;
            bz = ez / blen;
        } else {
            bx = std::sin(self.yaw);
            bz = -std::cos(self.yaw);
        }

        BotNav* nav = rt.GetBotNav(bot_idx, shared.guard_skips);
        NavMeshHeader hdr{};
        const bool has_nav = (nav != nullptr) && ResolveNavHeader(nav->navmesh_ptr, hdr, now_tick);

        // 均匀 8 方向罗盘采样 (0°, ±45°, ±90°, ±135°, 180°)，精准覆盖 T 字走廊垂直出口
        constexpr float kAngles[8] = {
            0.0f, 0.785398f, -0.785398f, 1.570796f, -1.570796f, 2.356194f, -2.356194f, kPi
        };
        float best_score = -1e9f;
        float best_dx = bx;
        float best_dz = bz;
        for (int a = 0; a < 8; ++a) {
            const float ca = std::cos(kAngles[a]);
            const float sa = std::sin(kAngles[a]);
            const float rx = bx * ca - bz * sa;
            const float rz = bx * sa + bz * ca;

            float walk_bonus = 0.0f;
            if (has_nav) {
                const NavCellSample s1 = TerrainMap::SampleAt(hdr, self.pos.x + rx * 2.5f, self.pos.y, self.pos.z + rz * 2.5f);
                const NavCellSample s2 = TerrainMap::SampleAt(hdr, self.pos.x + rx * 4.5f, self.pos.y, self.pos.z + rz * 4.5f);
                const bool w1 = s1.valid && s1.walkable && std::fabs(s1.height - self.pos.y) <= 2.2f;
                const bool w2 = s2.valid && s2.walkable && std::fabs(s2.height - self.pos.y) <= 2.2f;
                if (w1 && w2) walk_bonus = 12.0f;
                else if (w1)  walk_bonus = 4.0f;
                else          walk_bonus = -20.0f;
            }

            const Vec3 cand{self.pos.x + rx * 4.5f, self.pos.y, self.pos.z + rz * 4.5f};
            float min_margin = 999.0f;
            for (int32_t i = 0; i < threat_cnt; ++i) {
                const float m = Dist2D(cand, threats[i].pos) - threats[i].danger_r;
                if (m < min_margin) min_margin = m;
            }
            const float angle_pen = std::fabs(kAngles[a]) * 1.5f;
            float stuck_pen = 0.0f;
            if (ev.has_stuck_dir && (rx * ev.stuck_dx + rz * ev.stuck_dz) > 0.70f) {
                stuck_pen = 10.0f;
            }
            const float sc = walk_bonus + min_margin * 2.0f - angle_pen - stuck_pen;
            if (sc > best_score) {
                best_score = sc;
                best_dx    = rx;
                best_dz    = rz;
            }
        }
        ev.esc_dx          = best_dx;
        ev.esc_dz          = best_dz;
        ev.dir_valid_until = now_tick + 15ULL;
    }

    if (!ev.active) {
        ev.active      = true;
        ev.enter_tick  = now_tick;
        ev.anchor_pos  = self.pos;
        ev.anchor_tick = now_tick;
        ++shared.hazard_evades;
    }

    // 取消任何进行中的投掷按键与架枪/蹲趴态，确保绝不卡在掩体/架枪态挨炸烧死！
    if (smoke_[bot_idx].input_held) {
        rt.SetGrenadeThrowInput(bot_idx, false);
        smoke_[bot_idx].input_held = false;
        smoke_[bot_idx].phase      = CustomSmokePhase::Idle;
        smoke_[bot_idx].is_lethal  = false;
    }
    if (rt.ReadBotPose(bot_idx) > 0) {
        rt.RequestBotPose(bot_idx, 0);
    }
    rt.SetBipodInput(bot_idx, 0U);

    const float esc_yaw = CalcHeadingYaw(ev.esc_dx, ev.esc_dz);
    const float sm_esc_yaw = SmoothApproachYawLocal(self.yaw, esc_yaw, 0.34f);
    const float esy = std::sin(sm_esc_yaw);
    const float ecy = std::cos(sm_esc_yaw);
    mo->yaw     = sm_esc_yaw;
    mo->forward = ClampF(ev.esc_dx * (-esy) + ev.esc_dz * ( ecy), -1.0f, 1.0f);
    mo->strafe  = ClampF(ev.esc_dx * (-ecy) + ev.esc_dz * (-esy), -1.0f, 1.0f);
    mo->fire    = 0U;
    mo->ads     = 0U;
    mo->sprint  = (mo->reload == 0U && mo->forward > 0.70f) ? 1U : 0U; // 换弹时不打断换弹
    rt.WriteEntryYaw(bot_idx, sm_esc_yaw);
    return true;
}

// ============================================================================
// 问题 10 (bit13): 正面近距紧急换弹秒切副武器状态机 (EmergencySidearmSwapFSM)
// ============================================================================
bool TacticalPhase2::ProcessEmergencySidearmOnBotMove(int32_t bot_idx,
                                                      BotMoveOut* mo,
                                                      uint8_t visible,
                                                      uint8_t door_or_vault_active,
                                                      IBf1Runtime& rt,
                                                      const L1Director& l1,
                                                      const TargetingAggroSystem& targeting,
                                                      BrainSharedState& shared,
                                                      uint64_t now_tick,
                                                      uint64_t last_combat_tick,
                                                      bool has_threat_pos,
                                                      const Vec3* threat_pos,
                                                      uint8_t shot_clear,
                                                      bool hold_bipod_or_crouch_stance) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS || mo == nullptr) {
        return false;
    }

    BotSidearmSwapState& sw = sidearm_[bot_idx];
    const bool enabled = (shared.enable != 0U) &&
                         (shared.combat_enable != 0U) &&
                         ((shared.phase2_flags & kPhase2FlagEmergencySidearm) != 0U);
    if (!enabled) {
        if (sw.phase != SidearmSwapPhase::Idle) {
            rt.PulseWeaponSlot(bot_idx, 0);
            mo->fire   = 0U;
            mo->ads    = 0U;
            mo->reload = 0U;
            sw = BotSidearmSwapState{};
            g_sidearm_empty_since_tick[bot_idx] = 0ULL;
        }
        return false;
    }

    BotSnapshot self = l1.GetCachedBot(bot_idx);
    if (!self.valid || self.bot_idx != bot_idx) {
        if (!rt.ReadBotSnapshot(bot_idx, self, shared.guard_skips)) {
            sw = BotSidearmSwapState{};
            g_sidearm_empty_since_tick[bot_idx] = 0ULL;
            return false;
        }
    }
    if (!self.valid || !self.alive) {
        sw = BotSidearmSwapState{};
        g_sidearm_empty_since_tick[bot_idx] = 0ULL;
        return false;
    }

    // P1-1: 活跃态与 Idle 态解耦；Idle 态先判便宜门控与 bot_rank>=61，避免每帧每 Bot 调 ReadBotActiveWeaponPtr / 8xSEH ReadSlotWeaponInfo
    const bool cheap_mutex =
        (door_or_vault_active != 0U) ||
        (dyn_[bot_idx].phase != AssaultGadgetPhase::Idle) ||
        (custom_flare_[bot_idx].phase != CustomFlarePhase::Idle) ||
        (smoke_[bot_idx].phase != CustomSmokePhase::Idle) ||
        evade_[bot_idx].active ||
        targeting.IsAssaultSmokePushing(bot_idx, now_tick);

    auto resolve_threat = [&](Vec3& out_pos, float& out_d2d, float& out_dy) noexcept -> bool {
        if (has_threat_pos && threat_pos != nullptr &&
            std::isfinite(threat_pos->x) && std::isfinite(threat_pos->z)) {
            out_pos = *threat_pos;
            out_d2d = Dist2D(self.pos, out_pos);
            out_dy  = std::fabs(out_pos.y - self.pos.y);
            return true;
        }
        if (self.combat_state != 0U &&
            std::isfinite(self.combat_target_pos.x) && std::isfinite(self.combat_target_pos.z)) {
            out_pos = self.combat_target_pos;
            out_d2d = Dist2D(self.pos, out_pos);
            out_dy  = std::fabs(out_pos.y - self.pos.y);
            return true;
        }
        float best_d = 9999.0f;
        bool found = false;
        const int32_t n = l1.GetCachedBotCount();
        for (int32_t j = 0; j < n && j < MAX_BOTS; ++j) {
            if (j == bot_idx) continue;
            const BotSnapshot& e = l1.GetCachedBot(j);
            if (!e.valid || !e.alive || e.team == self.team || (e.team != 1 && e.team != 2)) continue;
            const float d = Dist2D(self.pos, e.pos);
            if (d < best_d) {
                best_d  = d;
                out_pos = e.pos;
                out_d2d = d;
                out_dy  = std::fabs(e.pos.y - self.pos.y);
                found   = true;
            }
        }
        return found;
    };

    auto finish_return_to_idle = [&]() noexcept {
        sw.phase                    = SidearmSwapPhase::Idle;
        sw.phase_enter_tick         = now_tick;
        sw.last_pulse_tick          = 0ULL;
        sw.cd_until_tick            = now_tick + 210ULL; // 7.0s 强制冷却防 0<->1 抽搐
        sw.last_exit_tick           = now_tick;
        sw.require_primary_reloaded = true;
        g_sidearm_empty_since_tick[bot_idx] = 0ULL;
    };

    auto enter_restore_primary = [&]() noexcept {
        sw.phase            = SidearmSwapPhase::RestorePrimary;
        sw.phase_enter_tick = now_tick;
        sw.last_pulse_tick  = now_tick;
        mo->fire   = 0U;
        mo->ads    = 0U;
        mo->reload = 0U;
        mo->sprint = 0U;
        rt.PulseWeaponSlot(bot_idx, 0);
    };

    // ================= 1. 活跃状态机流转 =================
    if (sw.phase != SidearmSwapPhase::Idle) {
        bool is_armor = false;
        bool is_approach = false;
        const bool native_busy = rt.IsNativeTacticalActionActive(bot_idx, now_tick, is_armor, is_approach);
        const bool mutex_interrupt = cheap_mutex || native_busy;
        const uintptr_t active_csw = rt.ReadBotActiveWeaponPtr(bot_idx);
        const uint64_t elapsed = (now_tick >= sw.phase_enter_tick) ? (now_tick - sw.phase_enter_tick) : 0ULL;

        if (sw.phase == SidearmSwapPhase::Switching) {
            if (mutex_interrupt || elapsed >= 30ULL) {
                enter_restore_primary();
                return true;
            }
            if (active_csw != 0ULL && active_csw == sw.slot1_csw_ptr) {
                sw.phase             = SidearmSwapPhase::WaitReady;
                sw.phase_enter_tick  = now_tick;
                sw.last_visible_tick = now_tick;
                mo->fire   = 0U;
                mo->reload = 0U;
                mo->sprint = 0U;
                return true;
            }
            mo->reload = 0U;
            mo->fire   = 0U;
            mo->ads    = 0U;
            mo->sprint = 0U;
            if (sw.last_pulse_tick == 0ULL || now_tick >= sw.last_pulse_tick + 6ULL) {
                rt.PulseWeaponSlot(bot_idx, 1);
                sw.last_pulse_tick = now_tick;
            }
            return true;
        }

        if (sw.phase == SidearmSwapPhase::WaitReady) {
            if (mutex_interrupt || (active_csw != 0ULL && active_csw != sw.slot1_csw_ptr)) {
                enter_restore_primary();
                return true;
            }
            if ((elapsed >= 4ULL && rt.IsWeaponReady(bot_idx, 1)) || elapsed >= 18ULL) {
                sw.phase             = SidearmSwapPhase::Active;
                sw.phase_enter_tick  = now_tick;
                sw.active_enter_tick = now_tick;
                sw.last_visible_tick = now_tick;
                return false; // 就绪后立即放行 Hook E 副武器补枪
            }
            mo->fire   = 0U;
            mo->reload = 0U;
            mo->sprint = 0U;
            return true;
        }

        if (sw.phase == SidearmSwapPhase::Active) {
            const bool enemy_vis = (visible != 0U) || (self.visible != 0U);
            if (enemy_vis) {
                sw.last_visible_tick = now_tick;
            }

            // 已被外部切回主武器 -> 直接安全结算并启动 7s 冷却
            if (active_csw != 0ULL && active_csw != sw.slot1_csw_ptr) {
                if (sw.slot0_csw_ptr != 0ULL && active_csw == sw.slot0_csw_ptr) {
                    finish_return_to_idle();
                    return false;
                }
                enter_restore_primary();
                return true;
            }

            bool need_return = mutex_interrupt;
            // 1) 手枪弹匣打空（若主武器彻底 0/0 且手枪有备弹则留手枪换弹，不切回空枪）
            uintptr_t s1_csw = 0ULL;
            int32_t s1_clip = 0, s1_res = 0;
            if (!need_return && rt.ReadSlotWeaponInfo(bot_idx, 1, s1_csw, s1_clip, s1_res) && s1_clip <= 0) {
                uintptr_t s0_csw = 0ULL;
                int32_t s0_clip = 0, s0_res = 0;
                const bool s0_total_empty = rt.ReadSlotWeaponInfo(bot_idx, 0, s0_csw, s0_clip, s0_res) &&
                                            (s0_clip <= 0 && s0_res <= 0);
                if (!(s0_total_empty && s1_res > 0)) {
                    need_return = true;
                }
            }
            // 2) 威胁消失/脱战超过 45t (1.5s)
            if (!need_return && !enemy_vis && now_tick >= sw.last_visible_tick + 45ULL) {
                need_return = true;
            }
            // 3) 距离拉远脱出应急包络 (>28m)
            if (!need_return && enemy_vis) {
                Vec3 tpos{};
                float td = 0.0f, tdy = 0.0f;
                if (resolve_threat(tpos, td, tdy) && td > 28.0f) {
                    need_return = true;
                }
            }
            // 4) 副武器总持有时长上限 270t (9.0s)
            if (!need_return && now_tick >= sw.active_enter_tick + 270ULL) {
                need_return = true;
            }

            if (need_return) {
                enter_restore_primary();
                return true;
            }
            return false; // 维持 Active，由 Hook E 按 Sidearm 全权射杀
        }

        if (sw.phase == SidearmSwapPhase::RestorePrimary) {
            mo->fire   = 0U;
            mo->ads    = 0U;
            mo->reload = 0U;
            mo->sprint = 0U;
            const bool back_on_primary = (sw.slot0_csw_ptr != 0ULL && active_csw == sw.slot0_csw_ptr);
            if (back_on_primary || elapsed >= 36ULL) {
                finish_return_to_idle();
                return false;
            }
            if (sw.last_pulse_tick == 0ULL || now_tick >= sw.last_pulse_tick + 6ULL) {
                rt.PulseWeaponSlot(bot_idx, 0);
                sw.last_pulse_tick = now_tick;
            }
            return true;
        }
    }

    // ================= 2. IDLE 触发门槛评估（先廉价门控与 rank>=61，后原生武器/槽位读） =================
    if (self.bot_class == 4 || cheap_mutex || hold_bipod_or_crouch_stance) {
        return false;
    }
    if (now_tick < sw.cd_until_tick) {
        return false;
    }

    // 正面近距可见敌 & 射界通畅（廉价前置过滤，跳过绝大多数跑图 Bot）
    const bool enemy_vis = (visible != 0U) || (self.visible != 0U);
    const bool very_recent_combat = (last_combat_tick > 0ULL && now_tick >= last_combat_tick &&
                                     (now_tick - last_combat_tick) <= 6ULL);
    if ((!enemy_vis && !very_recent_combat) || shot_clear == 0U) {
        return false;
    }

    // 等级门控：rank >= 61 支持 <=20m 秒切副武器；Stage 4 Wave 2B (专题 A-6): rank 20..60 在 <=7.0m 贴脸空仓 >=8t (0.27s) 后拔手枪自卫
    int32_t bot_rank = rt.ReadBotRank(bot_idx);
    if (bot_rank < BOT_RANK_MIN || bot_rank > BOT_RANK_MAX) {
        const int32_t total_bots = rt.GetBotCount();
        bot_rank = ComputePresetBotRank(shared.difficulty_preset, bot_idx, total_bots > 0 ? total_bots : 63);
    }
    if (bot_rank < 20) {
        g_sidearm_empty_since_tick[bot_idx] = 0ULL;
        return false;
    }

    Vec3 tpos{};
    float td = 0.0f, tdy = 0.0f;
    if (!resolve_threat(tpos, td, tdy) || td <= 0.1f || td > 20.0f || tdy > 3.5f) {
        g_sidearm_empty_since_tick[bot_idx] = 0ULL;
        return false;
    }
    if (bot_rank < 61 && td > 7.0f) {
        g_sidearm_empty_since_tick[bot_idx] = 0ULL;
        return false;
    }

    bool is_armor = false;
    bool is_approach = false;
    if (rt.IsNativeTacticalActionActive(bot_idx, now_tick, is_armor, is_approach)) {
        g_sidearm_empty_since_tick[bot_idx] = 0ULL;
        return false;
    }

    // 当前必须确实手持 slot 0 主武器
    const uintptr_t active_csw = rt.ReadBotActiveWeaponPtr(bot_idx);
    uintptr_t slot0_csw = 0ULL;
    int32_t s0_clip = 0, s0_res = 0;
    if (!rt.ReadSlotWeaponInfo(bot_idx, 0, slot0_csw, s0_clip, s0_res) ||
        slot0_csw == 0ULL || active_csw != slot0_csw) {
        g_sidearm_empty_since_tick[bot_idx] = 0ULL;
        return false;
    }

    // 防 0<->1 抽搐二次锁：上次从手枪切回后，需主武器已重新有弹或已过 12s 才允许再次触发
    if (sw.require_primary_reloaded) {
        if (s0_clip > 0 || now_tick >= sw.last_exit_tick + 360ULL) {
            sw.require_primary_reloaded = false;
        } else {
            g_sidearm_empty_since_tick[bot_idx] = 0ULL;
            return false;
        }
    }

    // 主武器必须正在换弹或空仓
    const bool primary_reloading_or_empty =
        (s0_clip <= 0 && (mo->reload != 0U || !rt.IsWeaponReady(bot_idx, 0) || s0_res <= 0)) ||
        (mo->reload != 0U && !rt.IsWeaponReady(bot_idx, 0));
    if (!primary_reloading_or_empty) {
        g_sidearm_empty_since_tick[bot_idx] = 0ULL;
        return false;
    }
    if (bot_rank < 61) {
        if (g_sidearm_empty_since_tick[bot_idx] == 0ULL || now_tick < g_sidearm_empty_since_tick[bot_idx]) {
            g_sidearm_empty_since_tick[bot_idx] = now_tick;
        }
        if ((now_tick - g_sidearm_empty_since_tick[bot_idx]) < 8ULL) {
            return false; // rank 20..60 贴脸 <=7.0m 需空仓持续 >=8t (0.27s) 拟人停顿再拔手枪
        }
    }
    const float threat_yaw = CalcHeadingYaw(tpos.x - self.pos.x, tpos.z - self.pos.z);
    if (std::fabs(WrapPiLocal(threat_yaw - self.yaw)) > 1.22f) { // > 70° 非正面威胁不切
        return false;
    }

    // slot 1 副武器必须存在且弹匣有实弹
    uintptr_t slot1_csw = 0ULL;
    int32_t s1_clip = 0, s1_res = 0;
    if (!rt.ReadSlotWeaponInfo(bot_idx, 1, slot1_csw, s1_clip, s1_res) ||
        slot1_csw == 0ULL || slot1_csw == slot0_csw || s1_clip <= 0) {
        return false;
    }

    // 全部门槛通过 -> 立即进入 Switching 并脉冲 Slot 1！
    g_sidearm_empty_since_tick[bot_idx] = 0ULL;
    sw.phase             = SidearmSwapPhase::Switching;
    sw.slot0_csw_ptr     = slot0_csw;
    sw.slot1_csw_ptr     = slot1_csw;
    sw.phase_enter_tick  = now_tick;
    sw.last_pulse_tick   = now_tick;
    sw.last_visible_tick = now_tick;

    rt.SetBipodInput(bot_idx, 0U);
    rt.PulseWeaponSlot(bot_idx, 1);
    mo->reload = 0U;
    mo->fire   = 0U;
    mo->ads    = 0U;
    mo->sprint = 0U;
    return true;
}

} // namespace bf1
