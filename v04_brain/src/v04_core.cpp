#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "v04_shared.h"

#include <windows.h>
#include <algorithm>
#include <cmath>

namespace v04_brain {

namespace {

struct ActiveCallGuard {
    volatile LONG* counter;
    explicit ActiveCallGuard(int32_t* c) noexcept
        : counter(reinterpret_cast<volatile LONG*>(c)) {
        InterlockedIncrement(counter);
    }
    ~ActiveCallGuard() noexcept {
        InterlockedDecrement(counter);
    }
};

} // namespace

V04BrainCore::V04BrainCore() noexcept {
    InitDefaultV04SharedState(shared_);
    InitBrainSharedStateDefaults(brain_shared_);
    live_rt_.SetBase(0ULL);
    rt_ = &live_rt_;
    shared_.dinput8_base = live_rt_.GetBf1BotBase();
    l1_.Reset();
    l2_.Reset();
    l3_.Reset();
    vu_combat_.Reset();
    targeting_.Reset();
}

void V04BrainCore::SyncBrainSharedConfig() noexcept {
    brain_shared_.enable            = shared_.enable;
    brain_shared_.combat_enable     = (shared_.enable != 0U && (shared_.flags & V04_FLAG_VU_COMBAT) != 0U) ? 1U : 0U;
    brain_shared_.difficulty_preset = shared_.difficulty_preset;
    brain_shared_.targeting_flags   = (shared_.enable != 0U && (shared_.flags & V04_FLAG_TARGETING_AGGRO) != 0U)
                                      ? (bf1::kTargetingFlagSmoke | bf1::kTargetingFlagAggro |
                                         bf1::kTargetingFlagPrio | bf1::kTargetingFlagSmokeBoost)
                                      : 0U;
    brain_shared_.phase1_flags      = 0xFFU;
    brain_shared_.phase2_flags      = 0x0FFFU;
}

void V04BrainCore::SyncTelemetryOut() noexcept {
    const uint64_t rt_seh = live_rt_.ConsumeSehCount();
    if (rt_seh > 0ULL) shared_.seh_exceptions += rt_seh;

    shared_.vu_combat_calls       = brain_shared_.combat_calls;
    shared_.vu_combat_takeovers   = brain_shared_.combat_takeovers;
    shared_.vu_combat_fires       = brain_shared_.combat_shots_allowed;
    shared_.vu_combat_ray_blocked = brain_shared_.combat_ray_blocked;
    shared_.vu_engine_4hop_hits   = brain_shared_.combat_ballistic_reads;

    shared_.aggro_switches        = brain_shared_.aggro_switches;
    shared_.prio_close_switches   = brain_shared_.prio_close_switches;
    shared_.peek_detections       = brain_shared_.peek_detections;

    shared_.l3_move_calls         = brain_shared_.l3_move_calls;
    shared_.sprint_boosts_applied = brain_shared_.sprint_boosts_applied;
    shared_.l3_wp_advances        = brain_shared_.l3_wp_advances;
    shared_.l3_friend_slides      = brain_shared_.l3_friend_slides;
    shared_.l3_unstuck_l1         = brain_shared_.l3_unstuck_l1;
    shared_.l3_unstuck_l2_jump    = brain_shared_.l3_unstuck_l2_jump;
}

void V04BrainCore::DrainPendingDamage(uint64_t now_tick) noexcept {
    if (!rt_) return;
    uint32_t r = dmg_read_.load(std::memory_order_relaxed);
    const uint32_t w = dmg_write_.load(std::memory_order_acquire);
    while (r != w) {
        const PendingDamageEvent& ev = dmg_ring_[r & kDmgRingMask];
        int32_t victim_idx = -1;
        if (rt_ == &live_rt_) {
            victim_idx = live_rt_.ResolveBotIndexBySoldier(ev.victim_soldier);
        }
        if (victim_idx >= 0 && victim_idx < bf1::MAX_BOTS) {
            targeting_.PushDamageLockFree(ev.shooter_idx, victim_idx, ev.victim_soldier, ev.damage,
                                          ev.tick != 0ULL ? ev.tick : now_tick);
        }
        ++r;
    }
    dmg_read_.store(r, std::memory_order_release);
}

void V04BrainCore::OnFrameTick() noexcept {
    ++shared_.frame_ticks;
    if (!rt_) return;

    if (rt_ == &live_rt_ && live_rt_.GetBf1BotBase() == 0ULL) {
        live_rt_.SetBase(0ULL);
        shared_.dinput8_base = live_rt_.GetBf1BotBase();
    }

    const uint64_t now_tick = rt_->GetNowTick();
    cached_now_tick_.store(now_tick, std::memory_order_relaxed);
    shared_.last_tick      = now_tick;
    shared_.last_bot_count = static_cast<uint32_t>(std::max(0, rt_->GetBotCount()));

    SyncBrainSharedConfig();
    if (shared_.enable == 0U) {
        SyncTelemetryOut();
        return;
    }

    // 1. 每帧仅刷新 1 次存活 Bot 快照供 L3Steering 友军避让复用（防 63x SEH 放大）
    l1_.RefreshFrameSnapshots(*rt_);

    // 2. 消费 Hook K 无锁队列并刷新 TargetingAggro 帧态
    if ((shared_.flags & V04_FLAG_TARGETING_AGGRO) != 0U) {
        DrainPendingDamage(now_tick);
        if (rt_ == &live_rt_) {
            targeting_.SyncGeneration(live_rt_.GetGeneration());
            targeting_.DrainDamageOnMainThread(live_rt_, &brain_shared_, now_tick);
            targeting_.PollSmokeAndBoostThrows(live_rt_, &brain_shared_, now_tick);
        }
    }

    SyncTelemetryOut();
}

void V04BrainCore::OnBotMove(int32_t bot_idx,
                             void* move_out_ptr,
                             uint8_t visible,
                             uint8_t door_or_vault_active) noexcept {
    if (!rt_ || !move_out_ptr || shared_.enable == 0U) return;
    if ((shared_.flags & V04_FLAG_L3_STEERING) == 0U) return;
    if (bot_idx < 0 || bot_idx >= bf1::MAX_BOTS) return;

    SyncBrainSharedConfig();

    // 0. 若 Hook B 跳板传 0xFF 哨兵，在 SEH 保护下直接读 SC710+0x550 真实 visible 标志
    if (visible == 0xFFU && rt_ == &live_rt_) {
        const uintptr_t sc_base = live_rt_.SafeReadPtr64(live_rt_.GetBf1BotBase() + bf1::RVA_V04_SC710_PTR);
        visible = bf1::IsValidUserPtr(sc_base)
                  ? live_rt_.SafeReadU8(sc_base + static_cast<size_t>(bot_idx) * bf1::STRIDE_COMBAT_STATE + bf1::OFF_CS_VISIBLE)
                  : 0U;
    }

    // 1. 同步原生 Bipod 架枪支持状态给 VuCombatEngine
    const bool bipod_ok = rt_->IsNativeBipodSupported(bot_idx, 0ULL);
    vu_combat_.SetBipodSupported(bot_idx, bipod_ok);
    if (bipod_ok) {
        ++shared_.bipod_supported_hits;
    }

    // 2. 完整 81KB L3Steering 身法与提速仲裁
    l3_.OnBotMove(bot_idx,
                  reinterpret_cast<bf1::BotMoveOut*>(move_out_ptr),
                  visible,
                  door_or_vault_active,
                  *rt_,
                  l1_,
                  l2_,
                  brain_shared_,
                  telemetry_);

    SyncTelemetryOut();
}

int32_t V04BrainCore::OnCombatFull(bf1::CombatContext* ctx) noexcept {
    if (!rt_ || !ctx || shared_.enable == 0U) return 0;
    if ((shared_.flags & V04_FLAG_VU_COMBAT) == 0U) return 0;

    SyncBrainSharedConfig();
    if (rt_ == &live_rt_) {
        live_rt_.SetCallContext(ctx->bot_idx, ctx->bot_soldier);
    }

    // 补全 target_health_comp（SC710+0x4E0 target_soldier -> +0x210 HealthComp）
    if (ctx->target_health_comp == 0ULL && bf1::IsValidUserPtr(ctx->combat_state)) {
        const uintptr_t tgt_soldier = rt_->SafeReadPtr64(ctx->combat_state + bf1::OFF_CS_TARGET_SOLDIER);
        if (bf1::IsValidUserPtr(tgt_soldier)) {
            ctx->target_health_comp = rt_->SafeReadPtr64(tgt_soldier + bf1::OFF_SOLDIER_HEALTH_COMP);
        }
    }

    bf1::TargetingAggroSystem* aggro_ptr =
        ((shared_.flags & V04_FLAG_TARGETING_AGGRO) != 0U) ? &targeting_ : nullptr;

    const int32_t took_over = vu_combat_.OnCombat(ctx, *rt_, brain_shared_, aggro_ptr, false, false);

    if (took_over != 0 && ctx->move_out) {
        if (ctx->move_out->ads != 0U) ++shared_.vu_combat_ads;
        if (std::fabs(ctx->move_out->forward) < 0.05f && std::fabs(ctx->move_out->strafe) < 0.05f) {
            ++shared_.vu_combat_stops;
        }
    }

    SyncTelemetryOut();
    return took_over;
}

void V04BrainCore::OnNativeDamage(int32_t shooter_idx,
                                  uintptr_t victim_soldier,
                                  uintptr_t shooter_soldier,
                                  float damage) noexcept {
    ++shared_.hook_k_calls;
    if (shared_.enable == 0U || (shared_.flags & V04_FLAG_TARGETING_AGGRO) == 0U) return;
    if (!bf1::IsValidUserPtr(victim_soldier) || !std::isfinite(damage) || damage <= 0.0f) return;

    if (shooter_idx < 0) {
        ++shared_.human_dmg_events;
    } else {
        ++shared_.bot_dmg_events;
    }

    // 纯无锁入队，严禁在伤害线程做 ClientPlayerPtrs 扫描或触碰主线程状态
    const uint32_t w = dmg_write_.load(std::memory_order_relaxed);
    const uint32_t r = dmg_read_.load(std::memory_order_acquire);
    if ((w - r) <= kDmgRingMask) {
        PendingDamageEvent& ev = dmg_ring_[w & kDmgRingMask];
        ev.shooter_idx     = shooter_idx;
        ev.damage          = damage;
        ev.victim_soldier  = victim_soldier;
        ev.shooter_soldier = shooter_soldier;
        ev.tick            = cached_now_tick_.load(std::memory_order_relaxed);
        dmg_write_.store(w + 1U, std::memory_order_release);
    }
}

void V04BrainCore::OnRefineTarget(int32_t bot_idx,
                                  uintptr_t combat_state_ptr,
                                  const bf1::Vec3* my_pos,
                                  int32_t my_team) noexcept {
    ++shared_.hook_l_calls;
    if (!rt_ || shared_.enable == 0U || (shared_.flags & V04_FLAG_TARGETING_AGGRO) == 0U) return;
    if (!bf1::IsValidUserPtr(my_pos) || !bf1::IsValidUserPtr(combat_state_ptr)) return;

    SyncBrainSharedConfig();
    const uint64_t now_tick = rt_->GetNowTick();
    bf1::ActiveFlagContext empty_flag{};
    if (rt_ == &live_rt_) {
        targeting_.RefineTargetLive(live_rt_,
                                    &brain_shared_,
                                    bot_idx,
                                    combat_state_ptr,
                                    *my_pos,
                                    my_team,
                                    now_tick,
                                    &empty_flag);
    }
    SyncTelemetryOut();
}

V04BrainCore& GetV04Core() noexcept {
    static V04BrainCore instance;
    return instance;
}

namespace {

void SehOnFrameTick(V04BrainCore& core) noexcept {
    __try { core.OnFrameTick(); } __except (EXCEPTION_EXECUTE_HANDLER) { core.RecordSeh(); }
}

void SehOnBotMove(V04BrainCore& core, int32_t bot_idx, void* move_out_ptr,
                  uint8_t visible, uint8_t door_or_vault_active) noexcept {
    __try {
        core.OnBotMove(bot_idx, move_out_ptr, visible, door_or_vault_active);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        core.RecordSeh();
    }
}

int32_t SehOnCombatFull(V04BrainCore& core, bf1::CombatContext* ctx) noexcept {
    __try {
        return core.OnCombatFull(ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        core.RecordSeh();
        return 0;
    }
}

void SehOnNativeDamage(V04BrainCore& core, int32_t shooter_idx, uintptr_t victim_soldier,
                       uintptr_t shooter_soldier, float damage) noexcept {
    __try {
        core.OnNativeDamage(shooter_idx, victim_soldier, shooter_soldier, damage);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        core.RecordSeh();
    }
}

void SehOnRefineTarget(V04BrainCore& core, int32_t bot_idx, uintptr_t combat_state_ptr,
                       const bf1::Vec3* my_pos, int32_t my_team) noexcept {
    __try {
        core.OnRefineTarget(bot_idx, combat_state_ptr, my_pos, my_team);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        core.RecordSeh();
    }
}

} // namespace

} // namespace v04_brain

V04_API v04_brain::V04SharedState* V04_GetSharedState(void) {
    return &v04_brain::GetV04Core().Shared();
}

V04_API void V04_OnFrameTick(void) {
    auto& core = v04_brain::GetV04Core();
    v04_brain::ActiveCallGuard g(&core.Shared().active_calls);
    v04_brain::SehOnFrameTick(core);
}

V04_API void V04_OnBotMove(int32_t bot_idx, void* move_out_ptr, uint8_t visible, uint8_t door_or_vault_active) {
    auto& core = v04_brain::GetV04Core();
    v04_brain::ActiveCallGuard g(&core.Shared().active_calls);
    v04_brain::SehOnBotMove(core, bot_idx, move_out_ptr, visible, door_or_vault_active);
}

V04_API int32_t V04_OnCombatFull(bf1::CombatContext* ctx) {
    auto& core = v04_brain::GetV04Core();
    v04_brain::ActiveCallGuard g(&core.Shared().active_calls);
    return v04_brain::SehOnCombatFull(core, ctx);
}

V04_API void V04_OnNativeDamage(int32_t shooter_idx, uintptr_t victim_soldier, uintptr_t shooter_soldier, float damage) {
    auto& core = v04_brain::GetV04Core();
    v04_brain::ActiveCallGuard g(&core.Shared().active_calls);
    v04_brain::SehOnNativeDamage(core, shooter_idx, victim_soldier, shooter_soldier, damage);
}

V04_API void V04_OnRefineTarget(int32_t bot_idx, uintptr_t combat_state_ptr, const bf1::Vec3* my_pos, int32_t my_team) {
    auto& core = v04_brain::GetV04Core();
    v04_brain::ActiveCallGuard g(&core.Shared().active_calls);
    v04_brain::SehOnRefineTarget(core, bot_idx, combat_state_ptr, my_pos, my_team);
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}
