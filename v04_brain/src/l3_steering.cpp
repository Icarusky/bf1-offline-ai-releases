#include "l3_steering.h"
#include "terrain_map.h"

#include <cmath>

namespace bf1 {

#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
void V04RecordHookBFireSuppressed(int32_t bot_class, int32_t bot_rank) noexcept;
#endif

namespace {

inline float ClampF(float v, float lo, float hi) noexcept {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float Dist2D(const Vec3& a, const Vec3& b) noexcept {
    const float dx = a.x - b.x;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dz * dz);
}

inline float WrapAngle(float a) noexcept {
    constexpr float kPi    = 3.14159265358979323846f;
    constexpr float kTwoPi = 6.28318530717958647692f;
    while (a > kPi)  a -= kTwoPi;
    while (a < -kPi) a += kTwoPi;
    return a;
}

inline float Wrap2Pi(float a) noexcept {
    constexpr float kTwoPi = 6.28318530717958647692f;
    if (!std::isfinite(a)) return 0.0f;
    a = std::fmod(a, kTwoPi);
    if (a < 0.0f) a += kTwoPi;
    return a;
}

// M1 + HC P2-4: 统一要求 wp_is_connector!=0 且 wp_node_flags>=0 (排除 0xFFFE 伪连接器)
// 去掉 fine_grid_nav (cell_size <= 0.501f) 门槛，直接砍掉法乌克斯等 2m 粗网格图 73% 的伪连接器误判，同时兼容普通零初始化航点！
inline bool IsDoorOrLinkWp(const BotNav& nav, int32_t idx, bool /*fine_grid_nav*/) noexcept {
    if (idx < 0 || idx >= MAX_WAYPOINTS) {
        return false;
    }
    if (nav.wp_is_connector[idx] == 0U) {
        return false;
    }
    return TerrainMap::IsTrueConnectorWaypoint(nav, idx);
}

// 沿剩余航点计算距 bot 前方 lookahead 处的虚拟前瞻点（遇到真正门/连接器航点立即截断，绝不跨门切角）
Vec3 ComputeLookaheadPoint(const BotNav& nav, int32_t start_idx, const Vec3& bot_pos, float lookahead_dist, bool fine_grid_nav) noexcept {
    const int32_t count = nav.point_count;
    if (start_idx >= count) {
        return nav.target_pos;
    }
    if (IsDoorOrLinkWp(nav, start_idx, fine_grid_nav)) {
        return nav.waypoints[start_idx];
    }

    Vec3 prev = bot_pos;
    float remain = (lookahead_dist > 0.2f) ? lookahead_dist : 1.2f;

    for (int32_t i = start_idx; i < count; ++i) {
        const Vec3& wp = nav.waypoints[i];
        const float seg = Dist2D(prev, wp);
        if (seg >= remain && seg > 1e-4f) {
            const float t = remain / seg;
            return Vec3{
                prev.x + (wp.x - prev.x) * t,
                prev.y + (wp.y - prev.y) * t,
                prev.z + (wp.z - prev.z) * t
            };
        }
        // 遇到真正门航点立即停在门心，绝不跨门前瞻
        if (IsDoorOrLinkWp(nav, i, fine_grid_nav)) {
            return wp;
        }
        remain -= seg;
        prev = wp;
    }
    return prev;
}

// Wave 2A (目标 7.3 & 6A): 小凹面/U型墙角 8 方向开阔出口探测（.nav 双距步行性 + 限额短射线）
bool ChooseConcaveEscapeDir(int32_t bot_idx,
                            const Vec3& self_pos,
                            float blocked_dx,
                            float blocked_dz,
                            bool has_nav_hdr,
                            const NavMeshHeader& hdr,
                            IBf1Runtime& rt,
                            float& out_dx,
                            float& out_dz,
                            uint64_t* out_ray_cnt = nullptr) noexcept {
    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    // 优先探测后撤与大角斜后开口，彻底告别往 U 型凹槽侧壁反复硬撞
    constexpr float kRelAnglesDeg[8] = {
        180.0f, 135.0f, -135.0f, 100.0f, -100.0f, 65.0f, -65.0f, 0.0f
    };

    float bx = blocked_dx;
    float bz = blocked_dz;
    const float blen = std::sqrt(bx * bx + bz * bz);
    if (blen > 1e-4f) {
        bx /= blen;
        bz /= blen;
    } else {
        bx = 0.0f;
        bz = 1.0f;
    }

    struct CandDir {
        float dx    = 0.0f;
        float dz    = 0.0f;
        float score = -1e9f;
        bool  nav_ok = false;
    };
    CandDir cands[8]{};
    const int32_t flip = (bot_idx & 1);
    for (int32_t i = 0; i < 8; ++i) {
        float deg = kRelAnglesDeg[i];
        if (flip != 0 && std::fabs(deg) > 1.0f && std::fabs(deg) < 179.0f) {
            deg = -deg; // 按奇偶交错左右偏好，防全队同向
        }
        const float rad = deg * kDegToRad;
        const float cs  = std::cos(rad);
        const float sn  = std::sin(rad);
        const float dx  = bx * cs - bz * sn;
        const float dz  = bx * sn + bz * cs;
        cands[i].dx = dx;
        cands[i].dz = dz;

        float sc = (std::fabs(deg) >= 95.0f) ? 1.5f : ((std::fabs(deg) >= 60.0f) ? 0.5f : -0.5f);
        bool ok = true;
        if (has_nav_hdr) {
            const Vec3 p1{self_pos.x + dx * 1.2f, self_pos.y, self_pos.z + dz * 1.2f};
            const Vec3 p2{self_pos.x + dx * 2.4f, self_pos.y, self_pos.z + dz * 2.4f};
            const NavCellSample s1 = TerrainMap::SampleAt(hdr, p1.x, p1.y, p1.z);
            const NavCellSample s2 = TerrainMap::SampleAt(hdr, p2.x, p2.y, p2.z);
            const bool line_ok = TerrainMap::HasWalkableLine2D(hdr, self_pos, p2);
            const bool ok1 = s1.valid && s1.walkable && std::fabs(s1.height - self_pos.y) <= 1.2f;
            const bool ok2 = s2.valid && s2.walkable && std::fabs(s2.height - self_pos.y) <= 1.5f;
            ok = ok1 && (ok2 || line_ok);
            if (ok1) sc += 2.0f;
            if (ok2) sc += 2.5f;
            if (line_ok) sc += 1.5f;
            if (ok1 && !s1.near_wall) sc += 0.8f;
            if (ok2 && !s2.near_wall) sc += 1.2f;
            if (!ok) sc -= 10.0f;
        }
        cands[i].score  = sc;
        cands[i].nav_ok = ok;
    }

    // 简单按分数降序排前 3 个方向，用最多 3 条 2.4m 短物理射线验证齐腰障碍物通畅
    int32_t order[8] = {0, 1, 2, 3, 4, 5, 6, 7};
    for (int32_t i = 1; i < 8; ++i) {
        const int32_t key = order[i];
        int32_t j = i - 1;
        while (j >= 0 && cands[order[j]].score < cands[key].score) {
            order[j + 1] = order[j];
            --j;
        }
        order[j + 1] = key;
    }

    const bool can_ray = (rt.IsRaycastBudgetExhausted() == 0U) && (rt.GetBotRaycastBudget(bot_idx) >= 4U);
    if (can_ray) {
        const uintptr_t self_soldier = rt.ReadBotSoldierPtr(bot_idx);
        const Vec3 ray_start{self_pos.x, self_pos.y + 1.00f, self_pos.z};
        int32_t rays = 0;
        for (int32_t k = 0; k < 8 && rays < 3; ++k) {
            const CandDir& c = cands[order[k]];
            if (has_nav_hdr && !c.nav_ok) {
                continue;
            }
            const Vec3 ray_end{self_pos.x + c.dx * 2.4f, self_pos.y + 1.00f, self_pos.z + c.dz * 2.4f};
            ++rays;
            if (out_ray_cnt != nullptr) ++(*out_ray_cnt);
            if (rt.BotRaycastClear(bot_idx, ray_start, ray_end, self_soldier, 0ULL) != 0U) {
                out_dx = c.dx;
                out_dz = c.dz;
                return true;
            }
            if (rt.IsRaycastBudgetExhausted() != 0U) {
                break;
            }
        }
    }

    const CandDir& best = cands[order[0]];
    if (!has_nav_hdr || best.nav_ok) {
        out_dx = best.dx;
        out_dz = best.dz;
        return true;
    }
    return false;
}

} // namespace

bool L3Steering::ResolveNavHeader(const void* nav_ptr, NavMeshHeader& out_hdr, uint64_t now_tick) noexcept {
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

void L3Steering::Reset() noexcept {
    cached_nav_ptr_     = nullptr;
    cached_nav_valid_   = false;
    cached_nav_tick_    = 0ULL;
    b_ray_calls_window_ = 0ULL;
    vel_last_tick_      = 0ULL;
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        stuck_[i]          = StuckState{};
        stuck_[i].slide_sign = (i % 2 == 0) ? 1 : -1;
        prev_pos_[i]       = Vec3{};
        est_vel_[i]        = Vec3{};
        prev_pos_valid_[i] = false;
    }
}

void L3Steering::UpdateBotVelocities(const L1Director& l1, uint64_t now_tick) noexcept {
    if (vel_last_tick_ == now_tick && vel_last_tick_ != 0ULL) {
        return;
    }
    const uint64_t dt_ticks = (vel_last_tick_ != 0ULL && now_tick > vel_last_tick_)
                                  ? (now_tick - vel_last_tick_)
                                  : 0ULL;
    const bool  valid_dt = (dt_ticks >= 1ULL && dt_ticks <= 15ULL);
    const float inv_dt   = valid_dt ? (30.0f / static_cast<float>(dt_ticks)) : 0.0f;
    const int32_t bcnt   = l1.GetCachedBotCount();
    for (int32_t i = 0; i < bcnt && i < MAX_BOTS; ++i) {
        const BotSnapshot& snap = l1.GetCachedBot(i);
        if (!snap.valid || !snap.alive) {
            prev_pos_valid_[i] = false;
            est_vel_[i]        = Vec3{};
            continue;
        }
        if (valid_dt && prev_pos_valid_[i]) {
            const float dx = snap.pos.x - prev_pos_[i].x;
            const float dz = snap.pos.z - prev_pos_[i].z;
            if ((dx * dx + dz * dz) <= (15.0f * 15.0f)) {
                const float vx = dx * inv_dt;
                const float vz = dz * inv_dt;
                const float old_v2 = est_vel_[i].x * est_vel_[i].x + est_vel_[i].z * est_vel_[i].z;
                if (old_v2 < 1e-4f) {
                    est_vel_[i] = Vec3{vx, 0.0f, vz};
                } else {
                    est_vel_[i] = Vec3{est_vel_[i].x * 0.35f + vx * 0.65f, 0.0f, est_vel_[i].z * 0.35f + vz * 0.65f};
                }
            } else {
                est_vel_[i] = Vec3{};
            }
        } else if (!valid_dt) {
            est_vel_[i] = Vec3{};
        }
        prev_pos_[i]       = snap.pos;
        prev_pos_valid_[i] = true;
    }
    for (int32_t i = bcnt; i < MAX_BOTS; ++i) {
        prev_pos_valid_[i] = false;
        est_vel_[i]        = Vec3{};
    }
    vel_last_tick_ = now_tick;
}

void L3Steering::ReleaseJumpIfHeld(int32_t bot_idx, IBf1Runtime& rt) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return;
    }
    if (stuck_[bot_idx].jump_held) {
        rt.SetDigitalInput(bot_idx, CONCEPT_JUMP_VAULT, 0);
        stuck_[bot_idx].jump_held = false;
    }
}

void L3Steering::ReleaseAllHeldJumps(IBf1Runtime& rt) noexcept {
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        if (stuck_[i].jump_held) {
            rt.SetDigitalInput(i, CONCEPT_JUMP_VAULT, 0);
            stuck_[i].jump_held = false;
        }
    }
}

bool L3Steering::TriggerCoverBound(int32_t bot_idx, const Vec3& target, uint64_t now_tick) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return false;
    }
    StuckState& st = stuck_[bot_idx];
    if (st.cover_bounding || now_tick < st.cover_cd_until) {
        return false;
    }
    st.cover_bounding   = true;
    st.cover_target     = target;
    st.cover_start_tick = now_tick;
    return true;
}

bool L3Steering::IsCoverBounding(int32_t bot_idx) const noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return false;
    }
    return stuck_[bot_idx].cover_bounding || stuck_[bot_idx].forced_cover_bound;
}

bool L3Steering::TriggerForcedCoverBound(int32_t bot_idx, const Vec3& target, uint64_t now_tick) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return false;
    }
    StuckState& st = stuck_[bot_idx];
    st.forced_cover_bound      = true;
    st.forced_cover_target     = target;
    st.forced_cover_start_tick = now_tick;
    return true;
}

bool L3Steering::IsForcedCoverBounding(int32_t bot_idx) const noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return false;
    }
    return stuck_[bot_idx].forced_cover_bound;
}

void L3Steering::ResetBot(int32_t bot_idx, IBf1Runtime& rt) noexcept {
    ReleaseJumpIfHeld(bot_idx, rt);
    ResetStuck(bot_idx);
    if (bot_idx >= 0 && bot_idx < MAX_BOTS) {
        prev_pos_valid_[bot_idx] = false;
        est_vel_[bot_idx]        = Vec3{};
    }
}

void L3Steering::ResetAll(IBf1Runtime& rt) noexcept {
    ReleaseAllHeldJumps(rt);
    Reset();
}

void L3Steering::ResetStuck(int32_t bot_idx) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return;
    }
    const int8_t   sign      = stuck_[bot_idx].slide_sign;
    const bool     held      = stuck_[bot_idx].jump_held;
    const bool     d_init    = stuck_[bot_idx].door_init;
    const Vec3     d_anchor  = stuck_[bot_idx].door_anchor;
    const uint64_t d_ltick   = stuck_[bot_idx].door_last_tick;
    const float    d_sec     = stuck_[bot_idx].door_stuck_sec;
    const uint64_t d_esc     = stuck_[bot_idx].door_escape_until;
    const bool     fc_active = stuck_[bot_idx].forced_cover_bound;
    const Vec3     fc_target = stuck_[bot_idx].forced_cover_target;
    const uint64_t fc_start  = stuck_[bot_idx].forced_cover_start_tick;
    stuck_[bot_idx] = StuckState{};
    stuck_[bot_idx].slide_sign              = (sign != 0) ? sign : 1;
    stuck_[bot_idx].jump_held               = held;
    stuck_[bot_idx].door_init               = d_init;
    stuck_[bot_idx].door_anchor             = d_anchor;
    stuck_[bot_idx].door_last_tick          = d_ltick;
    stuck_[bot_idx].door_stuck_sec          = d_sec;
    stuck_[bot_idx].door_escape_until       = d_esc;
    stuck_[bot_idx].forced_cover_bound      = fc_active;
    stuck_[bot_idx].forced_cover_target     = fc_target;
    stuck_[bot_idx].forced_cover_start_tick = fc_start;
}

void L3Steering::OnBotMove(int32_t bot_idx,
                           BotMoveOut* move_out,
                           uint8_t visible,
                           uint8_t door_or_vault_active,
                           IBf1Runtime& rt,
                           const L1Director& l1,
                           L2ShadowPath& l2,
                           BrainSharedState& shared,
                           BrainTelemetry& telemetry,
                           bool has_threat,
                           Vec3 threat_pos,
                           bool bypass_combat_yield,
                           bool round_freeze_active,
                           uint64_t bot_spawn_tick,
                           bool hold_prone_stance,
                           bool combat_shot_blocked,
                           bool ops_push_into_zone,
                           bool ops_retreating_def) noexcept {
    // P1-1 硬护栏：无论 enable/visible/door/alive 状态如何，上帧按下的 Jump 必须第一时间清 0
    ReleaseJumpIfHeld(bot_idx, rt);

    if (shared.enable == 0U) {
        return;
    }
    if (!IsValidUserPtr(move_out) || bot_idx < 0 || bot_idx >= MAX_BOTS) {
        ++shared.guard_skips;
        return;
    }

    ++shared.l3_move_calls;

    const uint64_t now_tick  = rt.GetNowTick();
    if (vel_last_tick_ != now_tick) {
        UpdateBotVelocities(l1, now_tick);
    }
    const bool fast_transit  = (shared.phase2_flags & kPhase2FlagFastTransit) != 0U;
    const bool anti_spin     = (shared.phase2_flags & kPhase2FlagAntiSpinColdStart) != 0U;
    const bool cold_start_immune =
        anti_spin && (round_freeze_active ||
                      (bot_spawn_tick > 0ULL && now_tick >= bot_spawn_tick && (now_tick - bot_spawn_tick) < 90ULL));

    // 获取当前 bot 快照（优先读 L1 帧缓存，若本帧尚未刷新则直接读 runtime）
    BotSnapshot self = l1.GetCachedBot(bot_idx);
    if (!self.valid || self.bot_idx != bot_idx) {
        if (!rt.ReadBotSnapshot(bot_idx, self, shared.guard_skips)) {
            return;
        }
    }
    if (!self.valid || !self.alive) {
        l2.ClearShadow(bot_idx);
        stuck_[bot_idx].forced_cover_bound = false;
        ResetStuck(bot_idx);
        return;
    }

    StuckState& st = stuck_[bot_idx];

    // Phase 2A (红队 P0-5) + S3-0: 远距挨阴枪受击强制进掩体独立通道
    // S3-0: 贴脸 (<16m) 立即中止交还正面反击；非疾跑态绝不硬清 Hook E 开火与瞄准角，允许边还击边滑入掩体！
    // v2.1.3: 行动撤退守军禁被强制拉回旧扇区局部掩体
    if (ops_push_into_zone || ops_retreating_def) {
        st.forced_cover_bound = false;
        if (ops_retreating_def) {
            st.cover_bounding = false;
        }
    }
    if (st.forced_cover_bound) {
        const float d_fc = Dist2D(self.pos, st.forced_cover_target);
        const bool fc_expired = (now_tick >= st.forced_cover_start_tick + 45ULL);
        const bool fc_too_close = (visible != 0 && has_threat && Dist2D(self.pos, threat_pos) < 16.0f);
        if (door_or_vault_active != 0U || d_fc <= 1.6f || fc_expired || fc_too_close) {
            st.forced_cover_bound = false;
        } else {
            float cx = st.forced_cover_target.x - self.pos.x;
            float cz = st.forced_cover_target.z - self.pos.z;
            const float clen = std::sqrt(cx * cx + cz * cz);
            if (clen > 0.1f) {
                cx /= clen;
                cz /= clen;
                // S3-0 校准: visible!=0 时严禁把 yaw 掰向掩体（物理消灭 cov_yaw vs Hook E 朝向弹回陀螺！）；
                // 仅 visible==0 看不见敌人且 fast_transit 时才转向掩体疾跑。
                const bool turn_to_cover = (visible == 0 && fast_transit);
                if (turn_to_cover) {
                    const float cov_yaw = Wrap2Pi(-std::atan2(cx, cz));
                    const float base_yaw = std::isfinite(self.yaw) ? self.yaw : cov_yaw;
                    const float dy_c = WrapAngle(cov_yaw - base_yaw);
                    const float sm_yaw = Wrap2Pi(base_yaw + ClampF(dy_c, -0.28f, 0.28f));
                    const float sy = std::sin(sm_yaw);
                    const float cy = std::cos(sm_yaw);
                    move_out->yaw     = sm_yaw;
                    rt.WriteEntryYaw(bot_idx, sm_yaw);
                    move_out->forward = ClampF(cx * (-sy) + cz * ( cy), -1.0f, 1.0f);
                    move_out->strafe  = ClampF(cx * (-cy) + cz * (-sy), -1.0f, 1.0f);
                    move_out->sprint  = (move_out->reload == 0U && d_fc > 2.0f && move_out->forward > 0.70f && std::fabs(dy_c) < 0.70f) ? 1U : 0U;
                    if (move_out->sprint != 0U) {
                        ++shared.sprint_boosts_applied;
                    }
                    if (move_out->fire != 0U) {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
                        V04RecordHookBFireSuppressed(self.bot_class, rt.ReadBotRank(bot_idx));
#endif
                        move_out->fire = 0U;
                    }
                    st.aligned_heading_tick = now_tick;
                } else {
                    // 保留 Hook E 瞄准角，仅按瞄准角投影位移滑入掩体；<=24m 或突击兵保持边移边还击，>24m 非突击残血暂抑移动黑枪保 CU
                    const bool has_valid_out_yaw = std::isfinite(move_out->yaw) && (std::fabs(move_out->yaw) > 1e-4f);
                    const float proj_yaw = has_valid_out_yaw ? Wrap2Pi(move_out->yaw) : Wrap2Pi(self.yaw);
                    const float sy = std::sin(proj_yaw);
                    const float cy = std::cos(proj_yaw);
                    const float fwd_x   = -sy;
                    const float fwd_z   =  cy;
                    const float right_x = -cy;
                    const float right_z = -sy;
                    const float fc_threat_d = has_threat ? Dist2D(self.pos, threat_pos) : 0.0f;
                    const bool suppress_far_fire = (self.bot_class != 0) && has_threat && (fc_threat_d > 24.0f);
                    if (suppress_far_fire && move_out->fire != 0U) {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
                        V04RecordHookBFireSuppressed(self.bot_class, rt.ReadBotRank(bot_idx));
#endif
                        move_out->fire = 0U;
                    }
                    const float move_w = (move_out->fire != 0U) ? 0.80f : 0.95f;
                    move_out->forward = ClampF((cx * fwd_x   + cz * fwd_z)   * move_w, -1.0f, 1.0f);
                    move_out->strafe  = ClampF((cx * right_x + cz * right_z) * move_w, -1.0f, 1.0f);
                    if (!has_valid_out_yaw) {
                        move_out->yaw = proj_yaw;
                        rt.WriteEntryYaw(bot_idx, proj_yaw);
                    }
                    move_out->sprint  = 0U;
                }
                return;
            }
        }
    }

    // 严格让权红线 1 + M2 BOUND_TO_COVER（Wave 2A bit6: 移出 3s micro_threat 早退，仅 visible!=0 交火让权）
    // v0.4 整顿 + S5-2: 征服模式 100% 保持原 1.5s 贴障脱困逻辑（零额外变数）；
    // 行动模式下 vis=1 && shot_clear=0（房区透窗/隔墙挡弹道）贴墙满 1.0s 锁定 2.5s 连续 A* 绕障窗，确保完整走出封闭院门，通视瞬间立即释放！
    const bool ops_blocked_latch_mode = l1.IsOperationsMode() || (shared.ops_mode_active != 0U);
    if (!ops_blocked_latch_mode || !combat_shot_blocked || visible == 0 || door_or_vault_active != 0 || hold_prone_stance) {
        st.blocked_los_escape_until = 0ULL;
    }
    bool blocked_unstuck_escape = false;
    if (!bypass_combat_yield && visible != 0 && combat_shot_blocked && door_or_vault_active == 0 && !hold_prone_stance) {
        if (ops_blocked_latch_mode && now_tick < st.blocked_los_escape_until) {
            blocked_unstuck_escape = true;
            st.last_pos            = self.pos;
            st.last_tick           = now_tick;
        } else if (!st.initialized) {
            st.initialized = true;
            st.anchor      = self.pos;
            st.last_pos    = self.pos;
            st.last_tick   = now_tick;
            st.stuck_sec   = 0.0f;
        } else {
            const float moved = Dist2D(self.pos, st.anchor);
            if (moved >= 0.45f) {
                st.anchor    = self.pos;
                st.stuck_sec = 0.0f;
            } else {
                float bdt = 0.0f;
                if (now_tick > st.last_tick) {
                    bdt = static_cast<float>(now_tick - st.last_tick) / 30.0f;
                    if (bdt > 0.25f) bdt = 0.25f;
                }
                if (!cold_start_immune) {
                    st.stuck_sec += bdt;
                }
            }
            st.last_pos  = self.pos;
            st.last_tick = now_tick;
            if (ops_blocked_latch_mode) {
                if (st.stuck_sec >= 1.0f) {
                    st.blocked_los_escape_until = now_tick + 75ULL;
                    st.anchor                   = self.pos;
                    st.stuck_sec                = 0.0f;
                    blocked_unstuck_escape      = true;
                }
            } else if (st.stuck_sec >= 1.5f) {
                blocked_unstuck_escape = true;
            }
        }
    }
    const bool micro_threat_yield = (!fast_transit) && (door_or_vault_active == 0 && l1.HasActiveMicroThreat(bot_idx, now_tick));
    if (!bypass_combat_yield && !blocked_unstuck_escape && (visible != 0 || micro_threat_yield)) {
        if (!combat_shot_blocked) {
            ResetStuck(bot_idx);
        }

        // 读取 .nav 视图供掩体判定（极低开销，失败则自动跳过）
        BotNav* cnav = rt.GetBotNav(bot_idx, shared.guard_skips);
        NavMeshHeader c_hdr{};
        const bool c_has_nav = (cnav != nullptr) && ResolveNavHeader(cnav->navmesh_ptr, c_hdr, now_tick);

        const float threat_dist = has_threat ? Dist2D(self.pos, threat_pos) : 0.0f;

        // M2 Phase A + S3-0: BOUND_TO_COVER 仅对受创残血 (<65HP) 触发，彻底根治满血医/支/侦见敌先收枪跑路！
        // 支援架枪/趴地或残血趴坑持态期间，严禁被 BOUND_TO_COVER 扯起并关掉开火！
        const float self_hp_now = rt.ReadBotHealth(bot_idx);
        const bool injured_need_cover = (self_hp_now > 0.0f && self_hp_now < 65.0f);
        const bool assault_cover_ok = (self.bot_class == 0) && (threat_dist >= 20.0f) && injured_need_cover;
        const bool class_cover_ok   = ((self.bot_class != 0) && injured_need_cover) || assault_cover_ok;
        if (visible != 0 && has_threat && door_or_vault_active == 0 && !hold_prone_stance && !ops_push_into_zone && !ops_retreating_def) {
            if (st.cover_bounding) {
                const float d_cov = Dist2D(self.pos, st.cover_target);
                const bool expired = (now_tick >= st.cover_start_tick + 36ULL); // 1.2s 硬上限
                const bool too_close = (threat_dist < 15.0f);                   // 敌贴脸立即中止反杀
                if (d_cov <= 1.6f || expired || too_close) {
                    st.cover_bounding = false;
                    st.cover_cd_until = now_tick + 180ULL; // 6.0s 冷却防来回跑
                }
            } else if (c_has_nav && class_cover_ok &&
                       threat_dist >= 18.0f && threat_dist <= 65.0f &&
                       now_tick >= st.cover_cd_until) {
                Vec3 cov{};
                if (TerrainMap::FindNearbyCover(c_hdr, self.pos, threat_pos, 3.0f, 9.0f, cov)) {
                    st.cover_bounding   = true;
                    st.cover_target     = cov;
                    st.cover_start_tick = now_tick;
                } else {
                    st.cover_cd_until = now_tick + 30ULL; // 1.0s 内无掩体不重复扫描
                }
            }

            if (st.cover_bounding) {
                float cx = st.cover_target.x - self.pos.x;
                float cz = st.cover_target.z - self.pos.z;
                const float clen = std::sqrt(cx * cx + cz * cz);
                if (clen > 0.1f) {
                    cx /= clen;
                    cz /= clen;
                    // S3-0 校准: BOUND_TO_COVER 仅在 visible!=0 时活跃，严禁掰转 yaw（杜绝与 Hook E 拉扯出陀螺！）
                    // 按 Hook E 瞄准角投影位移滑入掩体：<=24m 或突击保持边移边还击，>24m 非突击残血暂抑移动黑枪保 CU
                    const bool has_valid_out_yaw = std::isfinite(move_out->yaw) && (std::fabs(move_out->yaw) > 1e-4f);
                    const float proj_yaw = has_valid_out_yaw ? Wrap2Pi(move_out->yaw) : Wrap2Pi(self.yaw);
                    const float sy = std::sin(proj_yaw);
                    const float cy = std::cos(proj_yaw);
                    const float fwd_x   = -sy;
                    const float fwd_z   =  cy;
                    const float right_x = -cy;
                    const float right_z = -sy;
                    const bool suppress_far_fire = (self.bot_class != 0) && (threat_dist > 24.0f);
                    if (suppress_far_fire && move_out->fire != 0U) {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
                        V04RecordHookBFireSuppressed(self.bot_class, rt.ReadBotRank(bot_idx));
#endif
                        move_out->fire = 0U;
                    }
                    const float move_w = (move_out->fire != 0U) ? 0.80f : 0.95f;
                    move_out->forward = ClampF((cx * fwd_x   + cz * fwd_z)   * move_w, -1.0f, 1.0f);
                    move_out->strafe  = ClampF((cx * right_x + cz * right_z) * move_w, -1.0f, 1.0f);
                    if (!has_valid_out_yaw) {
                        move_out->yaw = proj_yaw;
                        rt.WriteEntryYaw(bot_idx, proj_yaw);
                    }
                    move_out->sprint  = 0U;
                    return;
                }
            }
        } else {
            st.cover_bounding = false;
        }

        // M2 Phase B: ANCHORED_ENGAGE — 正在开火帧 (fire!=0) 100% 绝对让权给 VU-Combat；
        // 仅在非开火安全窗 (fire==0: reaction / burst_pause / reload / shot_clear==0) 执行扇形射界展翼 & 防贴身扎堆！
        if (visible != 0 && move_out->fire == 0U) {
            float sep_x = 0.0f;
            float sep_z = 0.0f;
            bool  in_ally_lof = false;

            float tdx = 0.0f, tdz = 0.0f;
            if (has_threat && threat_dist > 1.0f) {
                tdx = (threat_pos.x - self.pos.x) / threat_dist;
                tdz = (threat_pos.z - self.pos.z) / threat_dist;
            }

            const int32_t bot_cnt = l1.GetCachedBotCount();
            int32_t combat_crowd_cnt = 0;
            float crowd_cx = 0.0f;
            float crowd_cz = 0.0f;
            for (int32_t j = 0; j < bot_cnt; ++j) {
                if (j == bot_idx) continue;
                const BotSnapshot& other = l1.GetCachedBot(j);
                if (!other.valid || !other.alive || other.team != self.team) continue;
                if (std::fabs(other.pos.y - self.pos.y) > 2.2f) continue;
                const float dx = self.pos.x - other.pos.x;
                const float dz = self.pos.z - other.pos.z;
                const float d  = std::sqrt(dx * dx + dz * dz);

                // 0) M3 交火 8m 防聚众检测：统计 8m 内同队同时处于交火状态的队友
                if (d < 8.0f && other.visible != 0U) {
                    ++combat_crowd_cnt;
                    crowd_cx += other.pos.x;
                    crowd_cz += other.pos.z;
                }

                // 1) 贴身扎堆 (< 2.6m) 背离推开
                if (d > 0.05f && d < 2.6f) {
                    const float w = (2.6f - d) / 2.6f;
                    sep_x += (dx / d) * w;
                    sep_z += (dz / d) * w;
                }

                // 2) 扇形射界避让：队友在自己与敌人连线前方 0.5..6.0m 且横向偏移 < 1.5m -> 展开成散兵火力线！
                if (has_threat && threat_dist > 4.0f && d > 0.3f && d < 6.0f) {
                    const float ax = other.pos.x - self.pos.x;
                    const float az = other.pos.z - self.pos.z;
                    const float along = ax * tdx + az * tdz;
                    if (along > 0.4f && along < 6.0f) {
                        const float perp_x = -tdz;
                        const float perp_z =  tdx;
                        const float lat = ax * perp_x + az * perp_z;
                        if (std::fabs(lat) < 1.5f) {
                            const float push_sign = (lat >= 0.0f) ? -1.0f : 1.0f;
                            sep_x += perp_x * push_sign * 1.2f;
                            sep_z += perp_z * push_sign * 1.2f;
                            in_ally_lof = true;
                        }
                    }
                }
            }

            // 3) M3 交火 8m 聚众拉翼：>=2 名同队队友挤在 8m 内同时对枪时，沿垂直于威胁方向向外侧散开 5~8m！
            if (combat_crowd_cnt >= 2) {
                const float inv_c = 1.0f / static_cast<float>(combat_crowd_cnt);
                const float away_x = self.pos.x - crowd_cx * inv_c;
                const float away_z = self.pos.z - crowd_cz * inv_c;
                if (has_threat && threat_dist > 4.0f) {
                    const float perp_x = -tdz;
                    const float perp_z =  tdx;
                    const float proj = away_x * perp_x + away_z * perp_z;
                    const float sgn = (std::fabs(proj) > 0.1f) ? ((proj >= 0.0f) ? 1.0f : -1.0f)
                                                               : (((bot_idx & 1) == 0) ? 1.0f : -1.0f);
                    sep_x += perp_x * sgn * 1.4f;
                    sep_z += perp_z * sgn * 1.4f;
                } else {
                    const float alen = std::sqrt(away_x * away_x + away_z * away_z);
                    if (alen > 0.1f) {
                        sep_x += (away_x / alen) * 1.4f;
                        sep_z += (away_z / alen) * 1.4f;
                    }
                }
                in_ally_lof = true;
            }

            const float sep_len = std::sqrt(sep_x * sep_x + sep_z * sep_z);
            if (sep_len > 0.05f) {
                sep_x /= sep_len;
                sep_z /= sep_len;
                const float sy = std::sin(self.yaw);
                const float cy = std::cos(self.yaw);
                const float right_x = -cy;
                const float right_z = -sy;
                const float max_push = (combat_crowd_cnt >= 2) ? 0.85f : (in_ally_lof ? 0.70f : 0.45f);
                const float side_push = ClampF((sep_x * right_x + sep_z * right_z) * max_push, -max_push, max_push);
                move_out->strafe = ClampF(move_out->strafe + side_push, -0.85f, 0.85f);
            }
        }
        // Wave 1A: 交火让权分支不再零散转正，统一交由 BrainCore::OnBotMove 出口朝向总闸处理（红队 P1-1）
        return;
    }
    st.cover_bounding = false;

    // 严格让权红线 2 + Stage C 3.5s 门框/翻越死锁看门狗
    if (door_or_vault_active != 0) {
        if (now_tick < st.door_escape_until) {
            // 正在执行 0.6s 门框脱困斜退（显式保底 yaw=self.yaw 绝不留 0.0f 甩头面朝正北！）
            move_out->forward = -0.65f;
            move_out->strafe  = 0.80f * static_cast<float>(st.slide_sign);
            const float safe_yaw = Wrap2Pi(self.yaw);
            move_out->yaw     = safe_yaw;
            rt.WriteEntryYaw(bot_idx, safe_yaw);
            move_out->sprint  = 0U;
            return;
        }
        if (!st.door_init) {
            st.door_init      = true;
            st.door_anchor    = self.pos;
            st.door_last_tick = now_tick;
            st.door_stuck_sec = 0.0f;
        } else {
            const float dm = Dist2D(self.pos, st.door_anchor);
            if (dm >= 0.40f) {
                st.door_anchor    = self.pos;
                st.door_last_tick = now_tick;
                st.door_stuck_sec = 0.0f;
            } else {
                float ddt = 0.0f;
                if (now_tick > st.door_last_tick) {
                    ddt = static_cast<float>(now_tick - st.door_last_tick) / 30.0f;
                    if (ddt > 0.25f) ddt = 0.25f;
                }
                st.door_last_tick = now_tick;
                if (!cold_start_immune) {
                    st.door_stuck_sec += ddt;
                }
                if (!cold_start_immune && st.door_stuck_sec >= 3.5f) {
                    // 门框死锁 > 3.5s：启动 0.6s 斜退 + 写入 1.5m 死角圆 + 触发重规划
                    st.door_stuck_sec    = 0.0f;
                    st.door_anchor       = self.pos;
                    st.door_escape_until = now_tick + 18ULL;
                    st.slide_sign        = static_cast<int8_t>(-st.slide_sign);
                    l2.AddDeadzone(self.team, self.pos, now_tick, shared.deadzone_ttl_sec, shared, telemetry, bot_idx);
                    BotNav* dnav = rt.GetBotNav(bot_idx, shared.guard_skips);
                    if (dnav != nullptr && l1.IsNavWriteAllowed() && dnav->search_started == 0U) {
                        const int32_t sg = (dnav->goal >= 0) ? dnav->goal : l1.GetAssignedGoal(bot_idx);
                        const Vec3 stp   = dnav->target_pos;
                        rt.ClearBotPath(bot_idx, 0);
                        if (sg >= 0) {
                            dnav->goal             = sg;
                            dnav->fallback_goal    = sg;
                            dnav->target_pos       = stp;
                            dnav->next_replan_tick = now_tick + 18ULL;
                        }
                    }
                    ++shared.l3_unstuck_l3_deadzone;
                    move_out->forward = -0.65f;
                    move_out->strafe  = 0.80f * static_cast<float>(st.slide_sign);
                    const float safe_yaw = Wrap2Pi(self.yaw);
                    move_out->yaw     = safe_yaw;
                    rt.WriteEntryYaw(bot_idx, safe_yaw);
                    move_out->sprint  = 0U;
                    return;
                }
            }
        }
        // HC P2-1 (P0 紧急根治): 区分原生 DoorTransit 闭门靠位/开门阶段 (phase 0/1) 与开门后穿越阶段 (phase 2)！
        // phase 0 需要 Bot 精准走到 entrance <0.22m 才会进 phase 1 调引擎开门 RPC；
        // 若此处强推直穿或推进 cur_wp_idx，会把 Bot 推过 entrance 导致永不开门死顶门板！
        // 故仅在 phase < 0 (翻墙) 或 phase >= 2 (门已打开穿越) 时启用门洞正向直穿，phase 0/1 100% 严格让权给原版！
        const int32_t dt_phase = rt.ReadDoorTransitPhase(bot_idx);
        if (dt_phase == 0 || dt_phase == 1) {
            ResetStuck(bot_idx);
            return;
        }
        // Wave 1A 彻底根治过门洞必定切背身（仅 phase >= 2 已开门穿越或翻墙）：
        // 1) door_or_vault_active==1 提前 return 会跳过 L520 航点推进，导致走过门心 0.75m 后 cur_wp 留在身后引发 180° 回头！
        //    此处先做门心法平面越过推进，穿过门心即立刻推进 cur_wp_idx 到门外航点！
        // 2) 由 Brain 直接沿门心->门外下一航点正向直穿（保留原版开关门/翻墙交互），绝不回头看门心！
        if (self.visible == 0U && move_out->fire == 0U && move_out->ads == 0U) {
            BotNav* dnav = rt.GetBotNav(bot_idx, shared.guard_skips);
            if (dnav != nullptr && dnav->point_count > 0 && dnav->point_count <= MAX_WAYPOINTS &&
                dnav->cur_wp_idx >= 0 && dnav->cur_wp_idx < dnav->point_count) {
                while ((dnav->cur_wp_idx + 1) < dnav->point_count) {
                    const Vec3& cwp = dnav->waypoints[dnav->cur_wp_idx];
                    const Vec3& nwp = dnav->waypoints[dnav->cur_wp_idx + 1];
                    const float dc  = Dist2D(self.pos, cwp);
                    const float dy  = std::fabs(self.pos.y - cwp.y);
                    if (dy >= 1.5f) break;
                    bool passed = (dc < 0.45f);
                    if (!passed && dc < 3.5f) {
                        const float sx = nwp.x - cwp.x;
                        const float sz = nwp.z - cwp.z;
                        const float sl = std::sqrt(sx * sx + sz * sz);
                        if (sl > 0.1f) {
                            const float proj = ((self.pos.x - cwp.x) * sx + (self.pos.z - cwp.z) * sz) / sl;
                            if (proj > 0.0f) {
                                passed = true;
                            }
                        }
                    }
                    if (!passed) break;
                    ++dnav->cur_wp_idx;
                    dnav->progress_init = 0;
                    ++shared.l3_wp_advances;
                }

                int32_t look_idx = dnav->cur_wp_idx;
                Vec3 wp = dnav->waypoints[look_idx];
                if (Dist2D(self.pos, wp) < 0.90f && (look_idx + 1) < dnav->point_count) {
                    ++look_idx;
                    wp = dnav->waypoints[look_idx];
                }
                float wx = wp.x - self.pos.x;
                float wz = wp.z - self.pos.z;
                if (std::hypot(wx, wz) > 0.20f) {
                    float desired_yaw = -std::atan2(wx, wz);
                    float ydelta      = WrapAngle(desired_yaw - self.yaw);
                    // 防回头铁律：若目标仍在身后 >100° 且前方还有下一航点，强制前瞻下一航点绝不回头！
                    if (std::fabs(ydelta) > 1.75f && (look_idx + 1) < dnav->point_count) {
                        const Vec3& nwp = dnav->waypoints[look_idx + 1];
                        const float nwx = nwp.x - self.pos.x;
                        const float nwz = nwp.z - self.pos.z;
                        if (std::hypot(nwx, nwz) > 0.20f) {
                            desired_yaw = -std::atan2(nwx, nwz);
                            ydelta      = WrapAngle(desired_yaw - self.yaw);
                        }
                    }
                    const float smoothed_yaw = Wrap2Pi(self.yaw + ClampF(ydelta, -0.70f, 0.70f));
                    move_out->yaw     = smoothed_yaw;
                    rt.WriteEntryYaw(bot_idx, smoothed_yaw);
                    if (fast_transit) {
                        move_out->forward = (std::fabs(ydelta) <= 0.60f) ? 1.0f : ((std::fabs(ydelta) <= 0.78f) ? 0.90f : 0.35f);
                    } else {
                        move_out->forward = (std::fabs(ydelta) <= 0.78f) ? 0.90f : 0.35f;
                    }
                    move_out->strafe  = 0.0f;
                    move_out->sprint  = 0U;
                    st.aligned_heading_tick = now_tick;
                }
            }
        }
        ResetStuck(bot_idx);
        return;
    } else {
        st.door_init      = false;
        st.door_stuck_sec = 0.0f;
        // HC P2-3: 每 6 帧兜底扫描前方 2.2m 内无 nav-link 的关闭门（及配对双开蓝铁门扇），直接推开根治半边死顶！
        if (((now_tick + static_cast<uint64_t>(bot_idx)) % 6ULL) == 0ULL) {
            (void)rt.TryOpenNearbyUnlinkedClosedDoor(bot_idx, self.pos, self.yaw, now_tick);
        }
    }

    // P1-3 兜底：单帧位移 > 15.0m 判定为复活/瞬移，立即清旧阴影并重置脱困状态
    if (stuck_[bot_idx].initialized) {
        const float dx = self.pos.x - stuck_[bot_idx].last_pos.x;
        const float dy = self.pos.y - stuck_[bot_idx].last_pos.y;
        const float dz = self.pos.z - stuck_[bot_idx].last_pos.z;
        if ((dx * dx + dy * dy + dz * dz) > (15.0f * 15.0f)) {
            l2.ClearShadow(bot_idx);
            ResetStuck(bot_idx);
        }
    }

    BotNav* nav = rt.GetBotNav(bot_idx, shared.guard_skips);
    if (nav == nullptr) {
        return;
    }

    // Stage B (GM §1.2 & §5 P0-4): 点外架枪/架狙/二线掩护到位后的合法停步驻守（不计入卡死、平滑面向战线）
    float hold_face_yaw = self.yaw;
    if (l1.ShouldHoldTacticalOverwatch(bot_idx, self.pos, *nav, now_tick, hold_face_yaw)) {
        const float base_yaw = std::isfinite(self.yaw) ? self.yaw : hold_face_yaw;
        const float sm_yaw   = Wrap2Pi(base_yaw + ClampF(WrapAngle(hold_face_yaw - base_yaw), -0.28f, 0.28f));
        move_out->forward = 0.0f;
        move_out->strafe  = 0.0f;
        move_out->sprint  = 0U;
        move_out->yaw     = sm_yaw;
        rt.WriteEntryYaw(bot_idx, sm_yaw);
        st.aligned_heading_tick = now_tick;
        ResetStuck(bot_idx);
        return;
    }

    // Wave 2A (目标 7.1): 点内脱战稳健占点架枪警戒（替代无敌时在据点圈内来回踱步）
    if (anti_spin && l1.ShouldHoldCaptureGuard(bot_idx, self.pos, *nav, now_tick, hold_face_yaw)) {
        bool tightly_overlapping = false;
        const int32_t bcnt_cap = l1.GetCachedBotCount();
        for (int32_t j = 0; j < bcnt_cap; ++j) {
            if (j == bot_idx) continue;
            const BotSnapshot& mate = l1.GetCachedBot(j);
            if (!mate.valid || !mate.alive || mate.team != self.team) continue;
            if (std::fabs(mate.pos.y - self.pos.y) <= 1.6f && Dist2D(self.pos, mate.pos) < 0.90f) {
                tightly_overlapping = true;
                break;
            }
        }
        if (!tightly_overlapping) {
            const float base_yaw = std::isfinite(self.yaw) ? self.yaw : hold_face_yaw;
            const float sm_yaw   = Wrap2Pi(base_yaw + ClampF(WrapAngle(hold_face_yaw - base_yaw), -0.28f, 0.28f));
            move_out->forward = 0.0f;
            move_out->strafe  = 0.0f;
            move_out->sprint  = 0U;
            move_out->yaw     = sm_yaw;
            rt.WriteEntryYaw(bot_idx, sm_yaw);
            st.aligned_heading_tick = now_tick;
            ResetStuck(bot_idx);
            return;
        }
    }

    // 记录异步 A* 搜索起算锚点（Wave 2A 6A: 严守 0x1800E6E4C 的 6.0m 作废红线）
    if (nav->search_started != 0) {
        if (!st.has_search_start_pos) {
            st.search_start_pos     = self.pos;
            st.has_search_start_pos = true;
        }
    } else {
        st.has_search_start_pos = false;
    }

    bool has_move_target    = false;
    bool using_shadow       = false;
    bool on_connector_wp    = false;
    bool door_queue_yield   = false;
    Vec3 steer_target{};

    // 读取当前 .nav 6-layer 视图（P1-1: 同帧零 SEH 缓存命中，用于防穿墙前瞻与细网格 0.16m 解耦）
    NavMeshHeader nav_hdr{};
    const bool has_nav_hdr   = ResolveNavHeader(nav->navmesh_ptr, nav_hdr, now_tick);
    const bool fine_grid_nav = has_nav_hdr && (nav_hdr.cell_size <= 0.501f);

    // ========================================================================
    // 1. Pure Pursuit 1.2m 防穿墙前瞻 & 真正门航点 0.16m 严守 (M1: 解除室内细网格 0.16m 自我瘫痪)
    // ========================================================================
    const bool nav_path_ready = (nav->search_started == 0 &&
                                 nav->point_count > 0 &&
                                 nav->point_count <= MAX_WAYPOINTS &&
                                 nav->cur_wp_idx >= 0 &&
                                 nav->cur_wp_idx < nav->point_count);

    if (nav_path_ready) {
        st.no_path_since = 0ULL;
        const float wp_adv   = (shared.wp_advance_dist > 0.1f) ? shared.wp_advance_dist : 1.0f;
        const float raw_door_adv = (shared.door_advance_dist > 0.05f) ? shared.door_advance_dist : 0.16f;
        // HC P2-4: FastTransit 启用时，对敞开门真连接器放宽推进半径至 0.55m，消除进门前踩点顿挫
        const float door_adv = (fast_transit && raw_door_adv < 0.55f) ? 0.55f : raw_door_adv;

        // 最多连续推进 4 个已达普通航点，防止单帧死循环
        for (int32_t step = 0; step < 4 && nav->cur_wp_idx < nav->point_count; ++step) {
            const int32_t idx = nav->cur_wp_idx;
            const Vec3& wp    = nav->waypoints[idx];
            const float d2d   = Dist2D(self.pos, wp);
            const float dy    = std::fabs(wp.y - self.pos.y);

            if (IsDoorOrLinkWp(*nav, idx, fine_grid_nav)) {
                // 守门推进：踩中门心 <0.16m，或已越过门心进入下一航点法平面 (<0.85m && dy<1.35m) 立即推进，根治过门后 180° 回头找门心！
                bool door_passed = (d2d < door_adv && dy < 1.35f);
                if (!door_passed && (idx + 1) < nav->point_count && d2d < 0.85f && dy < 1.35f) {
                    const Vec3& next_wp = nav->waypoints[idx + 1];
                    const float seg_x   = next_wp.x - wp.x;
                    const float seg_z   = next_wp.z - wp.z;
                    const float seg_len = std::sqrt(seg_x * seg_x + seg_z * seg_z);
                    if (seg_len > 0.1f) {
                        const float proj = ((self.pos.x - wp.x) * seg_x + (self.pos.z - wp.z) * seg_z) / seg_len;
                        if (proj > 0.15f) {
                            door_passed = true;
                        }
                    }
                }
                if (door_passed) {
                    ++nav->cur_wp_idx;
                    nav->progress_init = 0;
                    ++shared.l3_wp_advances;
                    continue;
                }
                break;
            } else {
                const float plane_dist_lim = anti_spin ? 4.5f : 2.0f;
                const float plane_dy_lim   = anti_spin ? 1.5f : 1.35f;
                bool should_advance = (d2d < wp_adv && dy < plane_dy_lim);
                // 法平面越过判定：若已越过当前航点且朝向下一航点前进，直接切角推进
                if (!should_advance && (idx + 1) < nav->point_count && d2d < plane_dist_lim && dy < plane_dy_lim) {
                    const Vec3& next_wp = nav->waypoints[idx + 1];
                    const float seg_x   = next_wp.x - wp.x;
                    const float seg_z   = next_wp.z - wp.z;
                    const float rel_x   = self.pos.x - wp.x;
                    const float rel_z   = self.pos.z - wp.z;
                    if ((rel_x * seg_x + rel_z * seg_z) > 0.0f) {
                        should_advance = true;
                    }
                }
                // Wave 2A (6D): 近邻前瞻跳点，跳过被人群挤偏甩在身后的旧航点，彻底消灭航点过冲兜圈
                if (!should_advance && anti_spin) {
                    int32_t jump_to = -1;
                    for (int32_t k = idx + 1; k <= idx + 2 && k < nav->point_count; ++k) {
                        if (IsDoorOrLinkWp(*nav, k, fine_grid_nav)) {
                            break;
                        }
                        const Vec3& kw = nav->waypoints[k];
                        if (std::fabs(kw.y - self.pos.y) >= 1.5f) {
                            continue;
                        }
                        const float dk = Dist2D(self.pos, kw);
                        if (dk < d2d - 0.3f && (!has_nav_hdr || TerrainMap::HasWalkableLine2D(nav_hdr, self.pos, kw))) {
                            jump_to = k;
                        }
                    }
                    if (jump_to > idx) {
                        nav->cur_wp_idx    = jump_to;
                        nav->progress_init = 0;
                        ++shared.l3_wp_advances;
                        continue;
                    }
                }
                if (should_advance) {
                    ++nav->cur_wp_idx;
                    nav->progress_init = 0;
                    ++shared.l3_wp_advances;
                    continue;
                }
                break;
            }
        }

        if (nav->cur_wp_idx < nav->point_count) {
            // 同步更新 L2 阴影路径缓存
            l2.UpdateShadowFromNav(bot_idx, *nav, now_tick);
            on_connector_wp = IsDoorOrLinkWp(*nav, nav->cur_wp_idx, fine_grid_nav);
            steer_target    = ComputeLookaheadPoint(*nav, nav->cur_wp_idx, self.pos, shared.lookahead_dist, fine_grid_nav);

            // M1 .nav 碰撞感知前瞻：若切角线段擦过不可走墙角，立即退回当前拐角航点中心，绝不盲切内弯撞墙！
            if (has_nav_hdr && !on_connector_wp && !TerrainMap::HasWalkableLine2D(nav_hdr, self.pos, steer_target)) {
                steer_target = nav->waypoints[nav->cur_wp_idx];
            }

            // M1 + HC P2-4 + Phase A3: 门框虚拟信号量 + 门洞双向流量礼让（<=1.2s 最大礼让计时器 + 2.5s 冷却防死等）
            bool door_bidi_counterflow = false;
            if (on_connector_wp) {
                const Vec3& door_wp = nav->waypoints[nav->cur_wp_idx];
                const float d_door  = Dist2D(self.pos, door_wp);
                if (d_door <= 2.6f) {
                    const float inv_dd = (d_door > 0.1f) ? (1.0f / d_door) : 10.0f;
                    const float dir_x  = (d_door > 0.1f) ? ((door_wp.x - self.pos.x) * inv_dd) : (-std::sin(self.yaw));
                    const float dir_z  = (d_door > 0.1f) ? ((door_wp.z - self.pos.z) * inv_dd) : ( std::cos(self.yaw));
                    const bool check_phys_block = (d_door >= 0.8f && d_door <= 2.5f);
                    const bool check_bidi_yield = (now_tick >= st.door_yield_cd_until);
                    const int32_t bcnt = l1.GetCachedBotCount();
                    for (int32_t j = 0; j < bcnt; ++j) {
                        if (j == bot_idx) continue;
                        const BotSnapshot& other = l1.GetCachedBot(j);
                        if (!other.valid || !other.alive || other.team != self.team) continue;
                        const float dy_other = std::fabs(other.pos.y - self.pos.y);
                        if (dy_other > 2.0f) continue;
                        const float ox = other.pos.x - self.pos.x;
                        const float oz = other.pos.z - self.pos.z;
                        const float od = std::hypot(ox, oz);
                        if (od < 0.05f || od >= 2.2f) continue;
                        const float fwd_proj = ox * dir_x + oz * dir_z;
                        if (check_phys_block && dy_other <= 1.8f && od < 1.5f && fwd_proj > 0.35f) {
                            door_queue_yield = true;
                            break;
                        }
                        if (check_bidi_yield && fwd_proj > 0.45f * od) {
                            const float ovx = est_vel_[j].x;
                            const float ovz = est_vel_[j].z;
                            const float ov_len = std::hypot(ovx, ovz);
                            if (ov_len > 0.35f) {
                                const float heading_dot = (dir_x * ovx + dir_z * ovz) / ov_len;
                                if (heading_dot < -0.35f) {
                                    door_bidi_counterflow = true;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            if (door_bidi_counterflow) {
                if (st.door_yield_start_tick == 0ULL || now_tick < st.door_yield_start_tick) {
                    st.door_yield_start_tick = now_tick;
                }
                if ((now_tick - st.door_yield_start_tick) < 36ULL) {
                    door_queue_yield = true;
                } else {
                    // 礼让满 1.2s 自动释放并进入 2.5s 冷却，绝不永久死等
                    st.door_yield_start_tick = 0ULL;
                    st.door_yield_cd_until   = now_tick + 75ULL;
                }
            } else {
                st.door_yield_start_tick = 0ULL;
            }

            // Stage 4.4: 非窄口常规行进段注入 0 射线确定性横向散兵偏移（打破同路 0.0m 重叠排长龙）
            if (has_nav_hdr && !on_connector_wp && !door_queue_yield && st.stage == 0) {
                const bool approaching_connector =
                    ((nav->cur_wp_idx + 1) < nav->point_count) &&
                    IsDoorOrLinkWp(*nav, nav->cur_wp_idx + 1, fine_grid_nav) &&
                    (Dist2D(self.pos, nav->waypoints[nav->cur_wp_idx + 1]) <= 6.0f);
                const bool close_threat = has_threat && (Dist2D(self.pos, threat_pos) < 15.0f);
                const float dist_to_goal_tgt = Dist2D(self.pos, nav->target_pos);
                const float seg_dx = steer_target.x - self.pos.x;
                const float seg_dz = steer_target.z - self.pos.z;
                const float seg_len = std::sqrt(seg_dx * seg_dx + seg_dz * seg_dz);
                const float dist_fade = ClampF((dist_to_goal_tgt - 6.0f) / 8.0f, 0.0f, 1.0f);
                const float seg_fade  = ClampF((seg_len - 1.2f) / 2.0f, 0.0f, 1.0f);
                const float lat_fade  = dist_fade * seg_fade;

                if (!approaching_connector && !close_threat && lat_fade >= 0.15f && seg_len > 1.2f) {
                    const float fwd_x = seg_dx / seg_len;
                    const float fwd_z = seg_dz / seg_len;
                    const float right_x = -fwd_z;
                    const float right_z =  fwd_x;

                    auto side_clear = [&](const Vec3& base_pt, float off) noexcept -> bool {
                        const Vec3 p{base_pt.x + right_x * off, base_pt.y, base_pt.z + right_z * off};
                        const NavCellSample s = TerrainMap::SampleAt(nav_hdr, p.x, base_pt.y, p.z);
                        return s.valid && s.walkable && s.conn_mask != 0U &&
                               std::fabs(s.height - base_pt.y) <= 1.2f &&
                               TerrainMap::HasWalkableLine2D(nav_hdr, base_pt, p);
                    };

                    // 窄门洞/窄走廊检测（严格 0 射线）：自身或前瞻点左右 1.5m 任一侧不可走则自动归零，绝不卡门框/蹭墙
                    const bool corridor_open =
                        side_clear(self.pos, -1.5f) && side_clear(self.pos, 1.5f) &&
                        side_clear(steer_target, -1.5f) && side_clear(steer_target, 1.5f);

                    if (corridor_open) {
                        const uint32_t mix_h = (self.squad_id != 0U)
                                                   ? ((self.squad_id * 2654435761U) ^ (static_cast<uint32_t>(bot_idx) * 40503U))
                                                   : (static_cast<uint32_t>(bot_idx) * 2654435761U);
                        const float side_sign = ((mix_h & 1U) == 0U) ? 1.0f : -1.0f;
                        const float lane_mag  = 1.2f + static_cast<float>((mix_h >> 1U) % 8U) * 0.2f; // 1.2m..2.6m
                        const float desired_lat = side_sign * lane_mag * lat_fade;

                        // 步进试探：先试全偏移，不可走则退半步，仍不可走则保持 0.0m
                        const float try_offs[2] = {desired_lat, desired_lat * 0.5f};
                        for (int32_t ti = 0; ti < 2; ++ti) {
                            const float off = try_offs[ti];
                            const Vec3 cand{steer_target.x + right_x * off, steer_target.y, steer_target.z + right_z * off};
                            const NavCellSample cs = TerrainMap::SampleAt(nav_hdr, cand.x, steer_target.y, cand.z);
                            if (cs.valid && cs.walkable && cs.conn_mask != 0U &&
                                std::fabs(cs.height - steer_target.y) <= 1.2f &&
                                TerrainMap::HasWalkableLine2D(nav_hdr, self.pos, cand) &&
                                TerrainMap::HasWalkableLine2D(nav_hdr, steer_target, cand)) {
                                steer_target = Vec3{cand.x, cs.height, cand.z};
                                break;
                            }
                        }
                    }
                }
            }

            has_move_target = true;
            ++shared.l3_lookahead_active;
        }
    } else if (nav->point_count == 0) {
        // ====================================================================
        // 2. L2 阴影路径不断油（point_count == 0 异步 A* 等路空窗）
        // ====================================================================
        if (stuck_[bot_idx].stage < 3) {
            const float wp_adv = (shared.wp_advance_dist > 0.1f) ? shared.wp_advance_dist : 1.0f;
            if (l2.QueryShadowTarget(bot_idx, self.pos, now_tick, wp_adv, steer_target, shared, telemetry)) {
                has_move_target = true;
                using_shadow    = true;
            }
        }
    }

    if (!has_move_target) {
        // v2.1.1 红队大减法 (BLOCKER-08): 全模式废除 point_count==0 时的硬冻结与 180° ChooseConcaveEscapeDir 倒车乱晃，
        // 100% 透明透传原生 BotMove，根除圈外无头苍蝇乱晃与墙外自锁！
        st.no_path_retreat_tick     = 0ULL;
        st.no_path_since            = 0ULL;
        st.has_no_path_world_target = false;
        return;
    }

    // 基础期望方向（世界 XZ 平面）
    float des_x = steer_target.x - self.pos.x;
    float des_z = steer_target.z - self.pos.z;
    const float des_len = std::sqrt(des_x * des_x + des_z * des_z);
    if (des_len > 1e-4f) {
        des_x /= des_len;
        des_z /= des_len;
    } else {
        des_x = -std::sin(self.yaw);
        des_z =  std::cos(self.yaw);
    }

    // ========================================================================
    // 3. 轻量 Context Steering：同队友军错身侧滑（过门时自动收零不卡门） + 1.5m 死角圆排斥
    // ========================================================================
    const bool osc_suppressed = anti_spin && (now_tick < st.osc_suppress_until);
    float avoid_r = on_connector_wp ? 0.0f : ((shared.friend_avoid_radius > 0.2f) ? shared.friend_avoid_radius : 2.8f);
    // Patch B + S5-2: 征服模式保持仅亚眠 (IsAmiensCdActive) 开启，零额外变数；行动模式补齐 0.5m 房区细网格 1.2m 窄门防挤墙保护
    bool narrow_fine_corridor = false;
    if ((l1.IsAmiensCdActive() || l1.IsOperationsMode()) && fine_grid_nav && has_nav_hdr && avoid_r > 0.1f) {
        const float r_x = -des_z;
        const float r_z =  des_x;
        auto side_ok_narrow = [&](float off) noexcept -> bool {
            const Vec3 p{self.pos.x + r_x * off, self.pos.y, self.pos.z + r_z * off};
            const NavCellSample s = TerrainMap::SampleAt(nav_hdr, p.x, self.pos.y, p.z);
            return s.valid && s.walkable && s.conn_mask != 0U &&
                   std::fabs(s.height - self.pos.y) <= 1.2f &&
                   TerrainMap::HasWalkableLine2D(nav_hdr, self.pos, p);
        };
        const bool corridor_open_fine = side_ok_narrow(-1.2f) && side_ok_narrow(1.2f);
        if (!corridor_open_fine) {
            narrow_fine_corridor = true;
            if (avoid_r > 0.75f) {
                avoid_r = 0.75f;
            }
        }
    }
    float spawn_repel_scale = 1.0f;
    if (anti_spin && avoid_r > 0.1f) {
        if (avoid_r > 2.0f) {
            avoid_r = 2.0f;
        }
        if (bot_spawn_tick > 0ULL && now_tick >= bot_spawn_tick && (now_tick - bot_spawn_tick) <= 180ULL) {
            avoid_r = (avoid_r > 1.1f) ? 1.1f : avoid_r;
            const float age_frac = static_cast<float>(now_tick - bot_spawn_tick) / 180.0f;
            spawn_repel_scale = 0.35f + 0.65f * age_frac; // 出生 <=6s 衰减，防 HQ 起跑集体拧麻花
        }
        if (osc_suppressed) {
            avoid_r = 0.0f;
        }
    }
    float slide_x = 0.0f;
    float slide_z = 0.0f;
    bool friend_avoided = false;

    const int32_t bot_cnt = l1.GetCachedBotCount();
    const float head_on_r = narrow_fine_corridor ? 1.15f : 2.8f;
    const float scan_r = (avoid_r < head_on_r) ? head_on_r : avoid_r;
    for (int32_t j = 0; avoid_r > 0.1f && j < bot_cnt; ++j) {
        if (j == bot_idx) {
            continue;
        }
        const BotSnapshot& other = l1.GetCachedBot(j);
        if (!other.valid || !other.alive || other.team != self.team) {
            continue;
        }
        const float dy_other = std::fabs(other.pos.y - self.pos.y);
        if (dy_other > 2.0f) {
            continue;
        }
        const float dx = self.pos.x - other.pos.x;
        const float dz = self.pos.z - other.pos.z;
        const float d  = std::sqrt(dx * dx + dz * dz);
        if (d < 0.05f || d >= scan_r) {
            continue;
        }
        const float nx = dx / d; // 背离队友法向
        const float nz = dz / d;
        const float to_other_dot = (-nx) * des_x + (-nz) * des_z;
        const float right_x = -des_z;
        const float right_z =  des_x;

        // Phase A3: 迎面右手礼让（Right-Hand Rule）：距 < head_on_r、|dy| <= 2.0m 且对方速度方向迎面而来 (dot < -0.35)，
        // 统一向自身右侧平滑让行，双方各自靠右错开，彻底杜绝狭路相逢左右互晃顶牛
        if (d < head_on_r && to_other_dot > -0.15f) {
            const float ovx = est_vel_[j].x;
            const float ovz = est_vel_[j].z;
            const float ov_len = std::hypot(ovx, ovz);
            if (ov_len > 0.40f) {
                const float head_on_dot = (des_x * ovx + des_z * ovz) / ov_len;
                if (head_on_dot < -0.35f) {
                    const float w_ho = ((head_on_r - d) / head_on_r) * spawn_repel_scale;
                    slide_x += (right_x * 0.78f + nx * 0.22f) * w_ho;
                    slide_z += (right_z * 0.78f + nz * 0.22f) * w_ho;
                    friend_avoided = true;
                    continue;
                }
            }
        }

        if (d >= avoid_r || dy_other > 1.8f) {
            continue;
        }
        if (anti_spin && to_other_dot <= -0.25f) {
            // Wave 2A (6B): 仅排斥前方 150° 半球内队友 (dot(other-self, des) > -0.25)，绝不被追尾队友推歪
            continue;
        }
        const float w  = ((avoid_r - d) / avoid_r) * spawn_repel_scale;
        if (anti_spin) {
            // 左右对称分流 + 降切向，物理上消灭全员向右顺时针漩涡
            const float side_sgn = (((bot_idx ^ j) & 1) == 0) ? 1.0f : -1.0f;
            slide_x += (nx * 0.72f + right_x * side_sgn * 0.28f) * w;
            slide_z += (nz * 0.72f + right_z * side_sgn * 0.28f) * w;
        } else {
            slide_x += (nx * 0.55f + right_x * 0.85f) * w;
            slide_z += (nz * 0.55f + right_z * 0.85f) * w;
        }
        friend_avoided = true;
    }
    if (friend_avoided) {
        if (anti_spin) {
            // 硬钳位排斥合力模长 <= 0.62f，保证合向量相对主航向夹角永不超 32°
            const float slide_mag = std::sqrt(slide_x * slide_x + slide_z * slide_z);
            if (slide_mag > 0.62f) {
                const float sc = 0.62f / slide_mag;
                slide_x *= sc;
                slide_z *= sc;
            }
        }
        // Patch B + S5-2: 征服模式保持仅 narrow_fine_corridor 裁剪；行动模式对封闭院落/房区开启友军排斥防横推撞墙裁剪
        if ((narrow_fine_corridor || l1.IsOperationsMode()) && has_nav_hdr) {
            const float sm = std::sqrt(slide_x * slide_x + slide_z * slide_z);
            if (sm > 1e-3f) {
                const float probe_d = fine_grid_nav ? 0.85f : 1.35f;
                const Vec3 probe{self.pos.x + (slide_x / sm) * probe_d, self.pos.y, self.pos.z + (slide_z / sm) * probe_d};
                const NavCellSample ps = TerrainMap::SampleAt(nav_hdr, probe.x, self.pos.y, probe.z);
                const bool probe_ok = ps.valid && ps.walkable && ps.conn_mask != 0U &&
                                      std::fabs(ps.height - self.pos.y) <= 1.2f &&
                                      TerrainMap::HasWalkableLine2D(nav_hdr, self.pos, probe);
                if (!probe_ok) {
                    // 裁剪撞墙侧滑分量，仅保留沿航向的纵向微调（禁止横推撞墙）
                    const float fwd_proj = slide_x * des_x + slide_z * des_z;
                    slide_x = (fwd_proj > 0.0f) ? (des_x * fwd_proj * 0.5f) : 0.0f;
                    slide_z = (fwd_proj > 0.0f) ? (des_z * fwd_proj * 0.5f) : 0.0f;
                }
            }
        }
        ++shared.l3_friend_slides;
        des_x += slide_x;
        des_z += slide_z;
    }

    // 1.5m 死角圆局部排斥
    float dz_rx = 0.0f;
    float dz_rz = 0.0f;
    if (l2.ComputeDeadzoneRepel(self.team, self.pos, now_tick, shared.deadzone_radius, dz_rx, dz_rz, shared)) {
        if (osc_suppressed) {
            // 过道防乒乓期禁止死区排斥产生倒推分量
            const float back_dot = dz_rx * des_x + dz_rz * des_z;
            if (back_dot < 0.0f) {
                dz_rx -= des_x * back_dot;
                dz_rz -= des_z * back_dot;
            }
        }
        des_x += dz_rx * 1.2f;
        des_z += dz_rz * 1.2f;
    }

    // ========================================================================
    // 4. 三级精准脱困状态机 + M1 2.0s 滑动窗口净推进检测 + 目标 7.2 过道防乒乓 + 目标 7.3 小凹面 8 向脱困
    // ========================================================================
    if (door_queue_yield || cold_start_immune) {
        // 合法门前排队等候 或 开局冻结/出生 3s 冷启动免疫：不累加卡死、禁止建死区与清路
        st.anchor         = self.pos;
        st.last_pos       = self.pos;
        st.stuck_sec      = 0.0f;
        st.stage          = 0;
        st.last_tick      = now_tick;
        st.win_pos[0]     = self.pos;
        st.win_head       = 1;
        st.win_count      = 1;
        st.win_last_sample = now_tick;
        st.has_escape_dir = false;
    } else if (!st.initialized) {
        st.initialized     = true;
        st.anchor          = self.pos;
        st.last_pos        = self.pos;
        st.last_tick       = now_tick;
        st.stuck_sec       = 0.0f;
        st.stage           = 0;
        st.last_flip_tick  = 0ULL;
        st.last_flip_pos   = self.pos;
        st.win_pos[0]      = self.pos;
        st.win_last_sample = now_tick;
        st.win_head        = 1;
        st.win_count       = 1;
        st.osc_anchor      = self.pos;
        st.osc_prev_sample = self.pos;
        st.osc_start_tick  = now_tick;
        st.osc_sample_tick = now_tick;
        st.osc_path_dist   = 0.0f;
        st.osc_reversals   = 0U;
        st.osc_has_dir     = false;
    } else {
        const float step_moved = Dist2D(self.pos, st.last_pos);
        st.last_pos = self.pos;

        // Wave 2A (目标 7.2): 过道来回踱步/乒乓震荡检测（累计路径长大但净位移小，或位移方向多次反转 >120°）
        if (anti_spin) {
            if (st.osc_start_tick == 0ULL || now_tick < st.osc_start_tick) {
                st.osc_anchor      = self.pos;
                st.osc_prev_sample = self.pos;
                st.osc_start_tick  = now_tick;
                st.osc_sample_tick = now_tick;
                st.osc_path_dist   = 0.0f;
                st.osc_reversals   = 0U;
                st.osc_has_dir     = false;
            } else {
                if (step_moved > 0.01f && step_moved < 3.0f) {
                    st.osc_path_dist += step_moved;
                }
                if (now_tick >= st.osc_sample_tick + 12ULL) {
                    const float dvx = self.pos.x - st.osc_prev_sample.x;
                    const float dvz = self.pos.z - st.osc_prev_sample.z;
                    const float dvl = std::sqrt(dvx * dvx + dvz * dvz);
                    if (dvl >= 0.25f) {
                        const float ux = dvx / dvl;
                        const float uz = dvz / dvl;
                        if (st.osc_has_dir && (ux * st.osc_last_dir.x + uz * st.osc_last_dir.z) < -0.5f) {
                            if (st.osc_reversals < 20U) {
                                ++st.osc_reversals;
                            }
                        }
                        st.osc_last_dir    = Vec3{ux, 0.0f, uz};
                        st.osc_has_dir     = true;
                        st.osc_prev_sample = self.pos;
                    }
                    st.osc_sample_tick = now_tick;
                }
                const float net_osc = Dist2D(self.pos, st.osc_anchor);
                const bool osc_window_ready = (now_tick >= st.osc_start_tick + 60ULL);
                const bool ping_pong =
                    (osc_window_ready && st.osc_path_dist >= 2.8f && net_osc < 1.35f) ||
                    (st.osc_reversals >= 2U && net_osc < 2.5f);
                if (ping_pong) {
                    // 果断跳点推进 + 抑制 2.0s 过道排斥回弹
                    if (nav_path_ready && (nav->cur_wp_idx + 1) < nav->point_count) {
                        int32_t best_skip = nav->cur_wp_idx;
                        const float cur_to_goal = Dist2D(nav->waypoints[nav->cur_wp_idx], nav->target_pos);
                        for (int32_t k = nav->cur_wp_idx + 1; k <= nav->cur_wp_idx + 3 && k < nav->point_count; ++k) {
                            if (IsDoorOrLinkWp(*nav, k, fine_grid_nav)) {
                                break;
                            }
                            if (Dist2D(self.pos, nav->waypoints[k]) <= 7.5f &&
                                Dist2D(nav->waypoints[k], nav->target_pos) <= cur_to_goal + 0.5f) {
                                best_skip = k;
                            }
                        }
                        if (best_skip == nav->cur_wp_idx && !IsDoorOrLinkWp(*nav, nav->cur_wp_idx + 1, fine_grid_nav)) {
                            best_skip = nav->cur_wp_idx + 1;
                        }
                        if (best_skip > nav->cur_wp_idx) {
                            nav->cur_wp_idx    = best_skip;
                            nav->progress_init = 0;
                            ++shared.l3_wp_advances;
                            steer_target = nav->waypoints[best_skip];
                            const float ndx = steer_target.x - self.pos.x;
                            const float ndz = steer_target.z - self.pos.z;
                            const float ndl = std::sqrt(ndx * ndx + ndz * ndz);
                            if (ndl > 1e-4f) {
                                des_x = ndx / ndl;
                                des_z = ndz / ndl;
                            }
                        }
                    }
                    st.osc_suppress_until = now_tick + 60ULL;
                    st.osc_anchor         = self.pos;
                    st.osc_prev_sample    = self.pos;
                    st.osc_start_tick     = now_tick;
                    st.osc_path_dist      = 0.0f;
                    st.osc_reversals      = 0U;
                    st.osc_has_dir        = false;
                } else if (net_osc >= 3.5f || now_tick >= st.osc_start_tick + 120ULL) {
                    st.osc_anchor      = self.pos;
                    st.osc_prev_sample = self.pos;
                    st.osc_start_tick  = now_tick;
                    st.osc_path_dist   = 0.0f;
                    st.osc_reversals   = 0U;
                    st.osc_has_dir     = false;
                }
            }
        }

        // 每 0.5s (15 ticks) 记录一个 2.0s 滑动窗口采样点
        bool window_stalled = false;
        if (now_tick >= st.win_last_sample + 15ULL) {
            st.win_pos[st.win_head] = self.pos;
            st.win_head = static_cast<uint8_t>((st.win_head + 1U) & 3U);
            if (st.win_count < 4U) {
                ++st.win_count;
            }
            st.win_last_sample = now_tick;
        }
        if (st.win_count >= 4U) {
            const Vec3& oldest = st.win_pos[st.win_head];
            if (Dist2D(self.pos, oldest) < 0.65f) {
                window_stalled = true;
            }
        }

        const float moved = Dist2D(self.pos, st.anchor);
        const int32_t cur_wp_id = nav_path_ready ? nav->cur_wp_idx : -1;
        const float cur_wp_dist = has_move_target ? Dist2D(self.pos, steer_target) : -1.0f;
        // 防沿墙横蹭清零卡死计时器：仅当航点推进、或距航点真正缩短 >= 0.55m、或大位移 >= 1.60m 时才视为有效脱困
        bool real_progress = false;
        if (moved >= 0.75f && !window_stalled) {
            if ((st.stage == 0 && cur_wp_id != st.anchor_wp_idx) || moved >= 1.60f || st.anchor_wp_dist < 0.0f || cur_wp_dist < 0.0f) {
                real_progress = true;
            } else if ((st.anchor_wp_dist - cur_wp_dist) >= 0.55f) {
                real_progress = true;
            }
        }
        if (real_progress) {
            st.anchor         = self.pos;
            st.anchor_wp_idx  = cur_wp_id;
            st.anchor_wp_dist = cur_wp_dist;
            st.stuck_sec      = 0.0f;
            st.stage          = 0;
            st.last_tick      = now_tick;
            st.last_flip_tick = 0ULL;
            st.last_flip_pos  = self.pos;
        } else {
            if (st.anchor_wp_dist < 0.0f && cur_wp_dist >= 0.0f) {
                st.anchor_wp_idx  = cur_wp_id;
                st.anchor_wp_dist = cur_wp_dist;
            }
            float dt = 0.0f;
            if (now_tick > st.last_tick) {
                dt = static_cast<float>(now_tick - st.last_tick) / 30.0f;
                if (dt > 0.25f) dt = 0.25f;
            }
            st.last_tick = now_tick;
            st.stuck_sec += dt;

            const float l1_sec = (shared.stuck_l1_sec > 0.2f) ? shared.stuck_l1_sec : 1.2f;
            const float l2_sec = (shared.stuck_l2_sec > l1_sec && shared.stuck_l2_sec < 2.2f) ? shared.stuck_l2_sec : 2.0f;
            const float l3_sec = (shared.stuck_l3_sec > l2_sec && shared.stuck_l3_sec < 4.2f) ? shared.stuck_l3_sec : 3.8f;

            // 若 2.0s 滑动窗口确认净推进 < 0.65m 但瞬时计时器仍小于 l1_sec，直接推进至 L1 启动脱困；
            // 若同时处于极短截断路径 (wp<=3 && 距目标>20m，如要塞 B 点二层沙袋困局)，直接推至 L2 跳跃翻越！
            if (window_stalled) {
                const bool truncated_trap = (nav->point_count > 0 && nav->point_count <= 3 &&
                                             Dist2D(self.pos, nav->target_pos) > 20.0f);
                const float target_sec = truncated_trap ? l2_sec : l1_sec;
                if (st.stuck_sec < target_sec) {
                    st.stuck_sec = target_sec;
                }
            }

            // 凹角脱困 0.4s (12 ticks) 反向侧滑闭环：L1/L2 阶段若朝当前 slide_sign 移动 < 0.12m 立即翻转
            if (st.stuck_sec >= l1_sec && st.stuck_sec < l3_sec) {
                if (st.stage == 0 || st.last_flip_tick == 0ULL || now_tick < st.last_flip_tick) {
                    st.last_flip_tick = now_tick;
                    st.last_flip_pos  = self.pos;
                } else if (now_tick >= st.last_flip_tick + 12ULL) {
                    if (Dist2D(self.pos, st.last_flip_pos) < 0.12f) {
                        st.slide_sign = static_cast<int8_t>(-st.slide_sign);
                    }
                    st.last_flip_tick = now_tick;
                    st.last_flip_pos  = self.pos;
                }
            }

            if (st.stuck_sec >= l3_sec) {
                // L3 (5.0s)：写入精确 1.5m 死角圆 (TTL 25s) 并通过 ClearBotPath 安全触发重规划
                // P1-4：先保存 goal / target_pos，避免 ClearBotPath (0x180118053) 将 goal 清成 -1
                int32_t saved_goal = nav->goal;
                Vec3 saved_target_pos = nav->target_pos;
                if (saved_goal < 0) {
                    saved_goal = l1.GetAssignedGoal(bot_idx);
                }

                // v2.1.3 行动模式防连锁堵死：OpsPassthrough / OtherPassthrough (!IsNavWriteAllowed) 下严禁向 Hook D 植入 25s 死区圆，
                // 与下方 ClearBotPath 门控完全对齐，避免窄门/撤退通道一人卡滞导致全队绕死
                if (l1.IsNavWriteAllowed()) {
                    l2.AddDeadzone(self.team, self.pos, now_tick, shared.deadzone_ttl_sec, shared, telemetry, bot_idx);
                }
                l2.ClearShadow(bot_idx);
                if (l1.IsNavWriteAllowed() && nav->search_started == 0U) {
                    rt.ClearBotPath(bot_idx, 0);
                    if (saved_goal >= 0) {
                        nav->goal             = saved_goal;
                        nav->fallback_goal    = saved_goal;
                        nav->target_pos       = saved_target_pos;
                        nav->next_replan_tick = now_tick;
                    }
                }

                ++shared.l3_unstuck_l3_deadzone;
                telemetry.Record(shared.log_enable, now_tick, bot_idx, TelemetryEvent::L3_UNSTUCK_L3_DZ,
                                 0, self.pos.x, self.pos.z);

                // 重置脱困状态并翻转侧滑方向，避免连续帧反复清路
                st.anchor         = self.pos;
                st.stuck_sec      = 0.0f;
                st.stage          = 0;
                st.last_flip_tick = 0ULL;
                st.last_flip_pos  = self.pos;
                st.slide_sign     = static_cast<int8_t>(-st.slide_sign);
            } else if (st.stuck_sec >= l2_sec) {
                // L2 (2.5s)：仅在首次进入 L2 时试跳 1 次（绝不反复当青蛙！），随后强力后撤/8向探口退出小凹面并准备重规划绕行
                if (st.stage < 2) {
                    rt.SetDigitalInput(bot_idx, CONCEPT_JUMP_VAULT, 1);
                    st.jump_held      = true;
                    st.last_jump_tick = now_tick;
                    st.has_escape_dir = false; // 升级至 L2 重新探测开阔退路
                    ++shared.l3_unstuck_l2_jump;
                    telemetry.Record(shared.log_enable, now_tick, bot_idx, TelemetryEvent::L3_UNSTUCK_L2_JUMP,
                                     0, st.stuck_sec, 0.0f);
                }
                st.stage = 2;
                if (anti_spin) {
                    if (!st.has_escape_dir || now_tick >= st.escape_dir_until || Dist2D(self.pos, st.escape_anchor) >= 1.8f) {
                        float ex = 0.0f, ez = 0.0f;
                        if (ChooseConcaveEscapeDir(bot_idx, self.pos, des_x, des_z, has_nav_hdr, nav_hdr, rt, ex, ez, &b_ray_calls_window_)) {
                            st.escape_dir_x     = ex;
                            st.escape_dir_z     = ez;
                        } else {
                            const float sgn = static_cast<float>(st.slide_sign);
                            st.escape_dir_x     = -des_x * 0.88f + (-des_z * sgn) * 0.45f;
                            st.escape_dir_z     = -des_z * 0.88f + ( des_x * sgn) * 0.45f;
                        }
                        st.escape_anchor    = self.pos;
                        st.escape_dir_until = now_tick + 30ULL;
                        st.has_escape_dir   = true;
                    }
                    des_x = st.escape_dir_x;
                    des_z = st.escape_dir_z;
                } else {
                    const float sgn = static_cast<float>(st.slide_sign);
                    const float rx = -des_z * sgn;
                    const float rz =  des_x * sgn;
                    des_x = -des_x * 0.88f + rx * 0.45f;
                    des_z = -des_z * 0.88f + rz * 0.45f;
                }
            } else if (st.stuck_sec >= l1_sec) {
                // L1 (1.2s)：Wave 2A (目标 7.3) 优先用 8 向开阔出口脱出 U 型墙角/小凹槽，再衔接下一步航点
                if (st.stage < 1) {
                    st.stage          = 1;
                    st.has_escape_dir = false;
                    ++shared.l3_unstuck_l1;
                    telemetry.Record(shared.log_enable, now_tick, bot_idx, TelemetryEvent::L3_UNSTUCK_L1,
                                     nav->cur_wp_idx, st.stuck_sec, 0.0f);
                    if (nav_path_ready && !on_connector_wp && (nav->cur_wp_idx + 1) < nav->point_count) {
                        ++nav->cur_wp_idx;
                        nav->progress_init = 0;
                        ++shared.l3_wp_advances;
                    }
                }
                if (anti_spin) {
                    if (!st.has_escape_dir || now_tick >= st.escape_dir_until) {
                        float ex = 0.0f, ez = 0.0f;
                        if (ChooseConcaveEscapeDir(bot_idx, self.pos, des_x, des_z, has_nav_hdr, nav_hdr, rt, ex, ez, &b_ray_calls_window_)) {
                            st.escape_dir_x = ex;
                            st.escape_dir_z = ez;
                        } else {
                            // 强化离墙退离分量 (-0.65 退离 + 0.76 侧绕，替代过弱的 -0.25 贴墙硬蹭)
                            const float sgn = static_cast<float>(st.slide_sign);
                            st.escape_dir_x = -des_x * 0.65f + (-des_z * sgn) * 0.76f;
                            st.escape_dir_z = -des_z * 0.65f + ( des_x * sgn) * 0.76f;
                        }
                        st.escape_anchor    = self.pos;
                        st.escape_dir_until = now_tick + 30ULL;
                        st.has_escape_dir   = true;
                    }
                    des_x = st.escape_dir_x;
                    des_z = st.escape_dir_z;
                } else {
                    const float sgn = static_cast<float>(st.slide_sign);
                    const float rx = -des_z * sgn;
                    const float rz =  des_x * sgn;
                    des_x = -des_x * 0.25f + rx * 0.95f;
                    des_z = -des_z * 0.25f + rz * 0.95f;
                }
            }
        }
    }

    // 归一化最终期望世界移动向量
    const float final_len = std::sqrt(des_x * des_x + des_z * des_z);
    if (final_len > 1e-4f) {
        des_x /= final_len;
        des_z /= final_len;
    }

    // ========================================================================
    // 5. 投影至 Bot 本地 (forward, strafe) 坐标系并合成最终输出
    //    由 GJ §2.2: yaw = -atan2f(fx, fz) -> F = (-sin(yaw), cos(yaw)), R = (-cos(yaw), -sin(yaw))
    // ========================================================================
    // 正常行走与 L1/L2 脱困均平滑转向期望移动/绕行方向（L1/L2 降速 0.65 小步转身绕行，彻底消灭“瞬瞄头部 3m/s 倒车滑移”！）
    float active_yaw = self.yaw;
    float yaw_delta  = 0.0f;
    {
        const float desired_yaw = -std::atan2(des_x, des_z);
        yaw_delta = WrapAngle(desired_yaw - self.yaw);
        if (st.stage == 0 && !door_queue_yield && std::fabs(yaw_delta) > 0.55f) {
            if (st.drift_ticks < 600U) {
                ++st.drift_ticks;
            }
        } else {
            st.drift_ticks = 0U;
        }
        const bool long_drift = (st.drift_ticks >= 15U); // 连续漂移 >= 0.5s 触发强制收正
        const float max_step = (st.stage >= 1) ? 0.58f
                             : (long_drift ? 0.65f : (on_connector_wp ? 0.48f : 0.42f));
        const float smoothed_yaw = Wrap2Pi(self.yaw + ClampF(yaw_delta, -max_step, max_step));
        move_out->yaw = smoothed_yaw;
        active_yaw    = smoothed_yaw;
        rt.WriteEntryYaw(bot_idx, smoothed_yaw);
        st.aligned_heading_tick = now_tick;
    }

    const float sy = std::sin(active_yaw);
    const float cy = std::cos(active_yaw);
    const float fwd_x   = -sy;
    const float fwd_z   =  cy;
    const float right_x = -cy;
    const float right_z = -sy;

    const bool is_no_path_retreat = (st.no_path_retreat_tick == now_tick);
    const float speed_scale = door_queue_yield
                                  ? 0.35f
                                  : (fast_transit
                                         ? ((is_no_path_retreat || st.stage >= 1) ? 0.65f : 1.0f)
                                         : ((using_shadow || st.stage >= 1) ? 0.65f : 1.0f));
    float out_fwd    = (des_x * fwd_x   + des_z * fwd_z)   * speed_scale;
    float out_strafe = (des_x * right_x + des_z * right_z) * speed_scale;
    if (door_queue_yield) {
        out_strafe = ClampF(out_strafe + 0.30f, -0.5f, 0.5f); // 门前排队靠右让行
    }

    // 大角度/长时漂移保护：
    //   - 过门洞夹角 > 60° (1.05 rad) 或常规行走 > 75° (1.30 rad)：先转正再前冲，禁止背身倒车穿门洞！
    //   - 连续侧向漂移 >= 0.5s：压缩横向漂移分量，确保视野锁定前进方向。
    const float turn_limit = on_connector_wp ? 1.05f : 1.30f;
    if (st.stage == 0 && std::fabs(yaw_delta) > turn_limit) {
        out_fwd    = (out_fwd > 0.0f) ? (out_fwd * 0.40f) : 0.0f;
        out_strafe = ClampF(out_strafe, -0.30f, 0.30f);
    } else if (st.stage == 0 && st.drift_ticks >= 15U) {
        out_strafe *= 0.35f;
    }

    move_out->forward = ClampF(out_fwd, -1.0f, 1.0f);
    move_out->strafe  = ClampF(out_strafe, -1.0f, 1.0f);
    if (fast_transit) {
        const bool old_sprint = (!using_shadow && !on_connector_wp && st.stage < 2 &&
                                 move_out->forward > 0.65f && std::fabs(yaw_delta) < 0.70f);
        bool want_sprint = false;
        if (move_out->reload == 0U && !door_queue_yield && !is_no_path_retreat && st.stage == 0) {
            if (on_connector_wp) {
                want_sprint = (door_or_vault_active == 0U && move_out->forward > 0.80f && std::fabs(yaw_delta) < 0.45f);
            } else {
                want_sprint = (move_out->forward > 0.58f && std::fabs(yaw_delta) < 0.92f);
            }
        }
        move_out->sprint = want_sprint ? 1U : 0U;
        if (want_sprint && !old_sprint) {
            ++shared.sprint_boosts_applied;
        }
    } else {
        move_out->sprint = (!using_shadow && !on_connector_wp && st.stage < 2 && move_out->forward > 0.65f && std::fabs(yaw_delta) < 0.70f) ? 1U : 0U;
    }
}

} // namespace bf1
