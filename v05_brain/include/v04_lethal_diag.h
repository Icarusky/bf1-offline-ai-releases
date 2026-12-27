#pragma once

#include <cstdint>

namespace bf1 {

struct alignas(8) V04LethalDiagStats {
    uint32_t magic;                 // 0x48544C34u ('4LTH')
    uint32_t version;               // 1u
    uint32_t grn_eval_calls;        // 进入 3B 杀伤雷分支的评估次数
    uint32_t grn_rej_smoke_preempt; // 3A 烟雾分支 return true 跳过 3B 的次数
    uint32_t grn_rej_cd;            // lethal_cd_until 或 team_lethal_gap 拦掉
    uint32_t grn_rej_hp_or_close;   // 血量下限 / close_enemy_lock_r / 直视近敌 拦掉
    uint32_t grn_rej_gtype_smoke;   // ReadGrenadeInfo 无效或 gtype==5(带烟)/被禁类型
    uint32_t grn_rej_no_ammo;       // lethal_ammo <= 0（弹药枯竭）
    uint32_t grn_rej_budget;        // 射线预算不足
    uint32_t grn_rej_no_target;     // 未选出有效目标或超出 min_d..max_d
    uint32_t grn_rej_pitch_fail;    // SolveGrenadeParabolicPitch 失败
    uint32_t grn_rej_ray_fail;      // 双段抛物线射线全失败
    uint32_t grn_confirm_timeout;   // Confirm 期 24t 未扣弹超时
    uint32_t grn_aim_abort;         // Aim/Press 期 native_busy 中断
    uint32_t dyn_eval_calls;        // 进入炸药目标评估次数
    uint32_t dyn_rej_no_slot;       // 突击兵未携带 dynamite 槽位
    uint32_t dyn_rej_no_target;     // 4.5..max_d 内无合格目标
    uint32_t dyn_rej_ray_fail;      // 3 射线场景预检失败
    uint32_t dyn_abort;             // 切槽/投掷期被中断
    uint32_t reserved[3];
};
static_assert(sizeof(V04LethalDiagStats) == 0x58, "V04LethalDiagStats size must be 0x58");

#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
#define V04_LETHAL_DIAG_EXPORT __declspec(dllexport)
#else
#define V04_LETHAL_DIAG_EXPORT
#endif

extern "C" V04_LETHAL_DIAG_EXPORT V04LethalDiagStats g_v04_lethal_diag_stats;
void ResetV04LethalDiagStats() noexcept;

} // namespace bf1
