#include "targeting_aggro.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace bf1 {

extern "C" {
V04_SMOKE_DIAG_EXPORT V04SmokeDiagStats g_v04_smoke_diag{
    0x4B4D5334U, 1U, 0ULL, 0ULL, 0ULL, 0ULL, 0ULL, {0.0f, 0.0f, 0.0f}, -1, 0U, 0U, {}};
}

void ResetV04SmokeDiagStats() noexcept {
    std::memset(&g_v04_smoke_diag, 0, sizeof(g_v04_smoke_diag));
    g_v04_smoke_diag.magic                 = 0x4B4D5334U;
    g_v04_smoke_diag.version               = 1U;
    g_v04_smoke_diag.last_human_smoke_slot = -1;
}

namespace {

static uint8_t SehReadU8(uintptr_t addr) noexcept {
    if (!IsValidUserPtr(addr)) return 0U;
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return *reinterpret_cast<const volatile uint8_t*>(addr); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0U; }
#else
    return *reinterpret_cast<const uint8_t*>(addr);
#endif
}

static uint32_t SehReadU32(uintptr_t addr) noexcept {
    if (!IsValidUserPtr(addr)) return 0U;
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return *reinterpret_cast<const volatile uint32_t*>(addr); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0U; }
#else
    return *reinterpret_cast<const uint32_t*>(addr);
#endif
}

static int32_t SehReadI32(uintptr_t addr) noexcept {
    if (!IsValidUserPtr(addr)) return 0;
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try { return *reinterpret_cast<const volatile int32_t*>(addr); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
#else
    return *reinterpret_cast<const int32_t*>(addr);
#endif
}

static bool SehWriteCombatStateTarget(uintptr_t combat_state_ptr,
                                      uintptr_t target_player,
                                      uintptr_t target_soldier,
                                      uint64_t now_tick,
                                      const Vec3& target_pos,
                                      const Vec3& aim_pt,
                                      bool reset_contact_rounds,
                                      bool set_visible = true) noexcept {
    if (!IsValidUserPtr(combat_state_ptr)) return false;
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try {
        *reinterpret_cast<uintptr_t*>(combat_state_ptr + OFF_CS_TARGET_PLAYER)  = target_player;
        *reinterpret_cast<uintptr_t*>(combat_state_ptr + OFF_CS_TARGET_SOLDIER) = target_soldier;
        if (set_visible) {
            *reinterpret_cast<uint64_t*>(combat_state_ptr + OFF_CS_SEEN_TICK)   = now_tick;
        }
        *reinterpret_cast<uint8_t*>(combat_state_ptr + OFF_CS_VISIBLE)          = set_visible ? 1U : 0U;
        *reinterpret_cast<Vec3*>(combat_state_ptr + OFF_CS_BONE_AIM_POS)        = aim_pt;
        *reinterpret_cast<Vec3*>(combat_state_ptr + OFF_CS_LAST_KNOWN_POS)      = target_pos;
        if (reset_contact_rounds) {
            *reinterpret_cast<uint32_t*>(combat_state_ptr + OFF_CS_CONTACT_ROUNDS) = 0U;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    *reinterpret_cast<uintptr_t*>(combat_state_ptr + OFF_CS_TARGET_PLAYER)  = target_player;
    *reinterpret_cast<uintptr_t*>(combat_state_ptr + OFF_CS_TARGET_SOLDIER) = target_soldier;
    if (set_visible) {
        *reinterpret_cast<uint64_t*>(combat_state_ptr + OFF_CS_SEEN_TICK)   = now_tick;
    }
    *reinterpret_cast<uint8_t*>(combat_state_ptr + OFF_CS_VISIBLE)          = set_visible ? 1U : 0U;
    *reinterpret_cast<Vec3*>(combat_state_ptr + OFF_CS_BONE_AIM_POS)        = aim_pt;
    *reinterpret_cast<Vec3*>(combat_state_ptr + OFF_CS_LAST_KNOWN_POS)      = target_pos;
    if (reset_contact_rounds) {
        *reinterpret_cast<uint32_t*>(combat_state_ptr + OFF_CS_CONTACT_ROUNDS) = 0U;
    }
    return true;
#endif
}

inline bool IsFiniteVec3(const Vec3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline float Dist3D(const Vec3& a, const Vec3& b) noexcept {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

inline float Dist2D(const Vec3& a, const Vec3& b) noexcept {
    const float dx = a.x - b.x;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dz * dz);
}

inline char ToLowerAscii(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

bool ContainsAsciiCI(const char* hay, const char* needle) noexcept {
    if (!hay || !needle || !needle[0]) return false;
    for (size_t i = 0; i < 160 && hay[i] != '\0'; ++i) {
        size_t j = 0;
        while (needle[j] != '\0' && (i + j) < 160 && hay[i + j] != '\0' &&
               ToLowerAscii(hay[i + j]) == ToLowerAscii(needle[j])) {
            ++j;
        }
        if (needle[j] == '\0') return true;
    }
    return false;
}

bool SafeReadCString(const IBf1Runtime& rt, uintptr_t ptr, char* out, size_t cap) noexcept {
    if (!out || cap == 0 || !IsValidUserPtr(ptr)) return false;
    out[0] = '\0';
    for (size_t i = 0; i + 1 < cap; i += 8) {
        const uintptr_t q = rt.SafeReadPtr64(ptr + i);
        for (size_t k = 0; k < 8 && (i + k + 1) < cap; ++k) {
            const char c = static_cast<char>((q >> (k * 8)) & 0xFFU);
            out[i + k] = c;
            if (c == '\0') return true;
        }
    }
    out[cap - 1] = '\0';
    return true;
}

// Stage 2 (S2-3): 按 0x1800B3BEE/0x1800B3BFA 实锤偏移链 (attached+0x30 -> +0x1D8) 识别封闭重甲；
// 读取失败一律保守返回 false（放行），严禁把未知/开放载具或野战炮/骑兵误判为重甲！
bool IsEnclosedArmorOccupant(const IBf1Runtime& rt, uintptr_t player, uintptr_t soldier) noexcept {
    if (!IsValidUserPtr(player)) return false;
    const uintptr_t attached = rt.SafeReadPtr64(player + OFF_CP_ATTACHED_CTRL);
    if (!IsValidUserPtr(attached)) return false;
    if (IsValidUserPtr(soldier) && attached == soldier) return false;
    const uintptr_t data_ptr = rt.SafeReadPtr64(attached + OFF_VEH_ENTITY_DATA);
    if (!IsValidUserPtr(data_ptr)) return false;
    const uintptr_t name_ptr = rt.SafeReadPtr64(data_ptr + OFF_VEH_DATA_ASSET_NAME);
    char name_buf[128]{};
    if (!IsValidUserPtr(name_ptr) || !SafeReadCString(rt, name_ptr, name_buf, sizeof(name_buf)) || name_buf[0] == '\0') {
        return false;
    }
    if (ContainsAsciiCI(name_buf, "stationary") ||
        ContainsAsciiCI(name_buf, "fieldgun") ||
        ContainsAsciiCI(name_buf, "fk96") ||
        ContainsAsciiCI(name_buf, "qf1") ||
        ContainsAsciiCI(name_buf, "hmg") ||
        ContainsAsciiCI(name_buf, "vickers") ||
        ContainsAsciiCI(name_buf, "maxim") ||
        ContainsAsciiCI(name_buf, "aa_") ||
        ContainsAsciiCI(name_buf, "antiair") ||
        ContainsAsciiCI(name_buf, "coastal") ||
        ContainsAsciiCI(name_buf, "mortar") ||
        ContainsAsciiCI(name_buf, "moto") ||
        ContainsAsciiCI(name_buf, "sidecar") ||
        ContainsAsciiCI(name_buf, "horse") ||
        ContainsAsciiCI(name_buf, "cavalry") ||
        ContainsAsciiCI(name_buf, "scoutcar") ||
        ContainsAsciiCI(name_buf, "car_scout") ||
        ContainsAsciiCI(name_buf, "boat") ||
        ContainsAsciiCI(name_buf, "mas_") ||
        ContainsAsciiCI(name_buf, "landingcraft")) {
        return false;
    }
    return ContainsAsciiCI(name_buf, "tank") ||
           ContainsAsciiCI(name_buf, "markv") ||
           ContainsAsciiCI(name_buf, "landship") ||
           ContainsAsciiCI(name_buf, "a7v") ||
           ContainsAsciiCI(name_buf, "ft17") ||
           ContainsAsciiCI(name_buf, "ft-17") ||
           ContainsAsciiCI(name_buf, "renault") ||
           ContainsAsciiCI(name_buf, "chamond") ||
           ContainsAsciiCI(name_buf, "poutilov") ||
           ContainsAsciiCI(name_buf, "garford") ||
           ContainsAsciiCI(name_buf, "armoredcar") ||
           ContainsAsciiCI(name_buf, "armouredcar") ||
           ContainsAsciiCI(name_buf, "ehrhart") ||
           ContainsAsciiCI(name_buf, "romfell") ||
           ContainsAsciiCI(name_buf, "austin") ||
           ContainsAsciiCI(name_buf, "artillerytruck") ||
           ContainsAsciiCI(name_buf, "truck_artillery") ||
           ContainsAsciiCI(name_buf, "heavybomber") ||
           ContainsAsciiCI(name_buf, "bomber") ||
           ContainsAsciiCI(name_buf, "fighter") ||
           ContainsAsciiCI(name_buf, "attackplane") ||
           ContainsAsciiCI(name_buf, "airship") ||
           ContainsAsciiCI(name_buf, "zeppelin") ||
           ContainsAsciiCI(name_buf, "dreadnought") ||
           ContainsAsciiCI(name_buf, "armoredtrain") ||
           ContainsAsciiCI(name_buf, "behemoth") ||
           ContainsAsciiCI(name_buf, "char2c");
}

bool IsHoldingAntiArmorWeapon(const IBf1Runtime& rt, int32_t bot_idx) noexcept {
    const int32_t act_slot = rt.ReadActiveWeaponSlotIndex(bot_idx);
    if (act_slot >= 2) {
        return true;
    }
    const int32_t probe_slot = (act_slot >= 0) ? act_slot : 0;
    char wname[128]{};
    if (rt.ReadWeaponAssetName(bot_idx, probe_slot, wname, sizeof(wname)) && wname[0] != '\0') {
        if (ContainsAsciiCI(wname, "tankgewehr") ||
            ContainsAsciiCI(wname, "antitank") ||
            ContainsAsciiCI(wname, "at_rocket") ||
            ContainsAsciiCI(wname, "rocketgun") ||
            ContainsAsciiCI(wname, "kbullet") ||
            ContainsAsciiCI(wname, "k_bullet") ||
            ContainsAsciiCI(wname, "atgrenade") ||
            ContainsAsciiCI(wname, "dynamite") ||
            ContainsAsciiCI(wname, "limpet") ||
            ContainsAsciiCI(wname, "atmine") ||
            ContainsAsciiCI(wname, "mortar")) {
            return true;
        }
    }
    return false;
}

bool SehClearCombatStateTarget(uintptr_t combat_state_ptr) noexcept {
    if (!IsValidUserPtr(combat_state_ptr)) return false;
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try {
        *reinterpret_cast<uintptr_t*>(combat_state_ptr + OFF_CS_TARGET_PLAYER)  = 0ULL;
        *reinterpret_cast<uintptr_t*>(combat_state_ptr + OFF_CS_TARGET_SOLDIER) = 0ULL;
        *reinterpret_cast<uint8_t*>(combat_state_ptr + OFF_CS_VISIBLE)          = 0U;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    *reinterpret_cast<uintptr_t*>(combat_state_ptr + OFF_CS_TARGET_PLAYER)  = 0ULL;
    *reinterpret_cast<uintptr_t*>(combat_state_ptr + OFF_CS_TARGET_SOLDIER) = 0ULL;
    *reinterpret_cast<uint8_t*>(combat_state_ptr + OFF_CS_VISIBLE)          = 0U;
    return true;
#endif
}

bool SehForceSmokeOccludeCombatState(uintptr_t combat_state_ptr,
                                     bool freeze_pos,
                                     const Vec3& frozen_pos) noexcept {
    if (!IsValidUserPtr(combat_state_ptr)) return false;
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    __try {
        *reinterpret_cast<uint8_t*>(combat_state_ptr + OFF_CS_VISIBLE) = 0U;
        if (freeze_pos) {
            *reinterpret_cast<Vec3*>(combat_state_ptr + OFF_CS_LAST_KNOWN_POS) = frozen_pos;
            *reinterpret_cast<Vec3*>(combat_state_ptr + OFF_CS_BONE_AIM_POS) =
                Vec3{frozen_pos.x, frozen_pos.y + 1.15f, frozen_pos.z};
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    *reinterpret_cast<uint8_t*>(combat_state_ptr + OFF_CS_VISIBLE) = 0U;
    if (freeze_pos) {
        *reinterpret_cast<Vec3*>(combat_state_ptr + OFF_CS_LAST_KNOWN_POS) = frozen_pos;
        *reinterpret_cast<Vec3*>(combat_state_ptr + OFF_CS_BONE_AIM_POS) =
            Vec3{frozen_pos.x, frozen_pos.y + 1.15f, frozen_pos.z};
    }
    return true;
#endif
}

inline bool IsInBf1Image(uintptr_t ptr, uintptr_t bf1_base) noexcept {
    return (bf1_base != 0ULL) && (ptr >= bf1_base) && (ptr < (bf1_base + 0x06000000ULL));
}

using FnGetGrenadeInfo = uint8_t(__fastcall*)(uintptr_t soldier, int32_t bot_idx, void* out_buf);
using FnGetSoldierPos  = uint8_t(__fastcall*)(uintptr_t soldier, Vec3* out_pos);
using FnGetActiveWep   = uintptr_t(__fastcall*)(uintptr_t soldier);

// 判断某 bot 当前是否装备了烟雾弹 (type == 5) 且有余弹
bool QueryBotSmokeGrenade(const LiveBf1Runtime& rt, uintptr_t soldier, int32_t bot_idx, int32_t& out_ammo) noexcept {
    out_ammo = 0;
    if (!IsValidUserPtr(soldier) || bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
    GrenadeInfo gi{};
    if (!rt.ReadGrenadeInfo(bot_idx, gi) || gi.gtype != 5) {
        return false;
    }
    out_ammo = (gi.clip > 0 ? gi.clip : 0) + (gi.reserve > 0 ? gi.reserve : 0);
    return true;
}

} // namespace

HazardKind GTypeToHazardKind(int32_t gtype) noexcept {
    switch (gtype) {
        case 0:  return HazardKind::Frag;
        case 1:  return HazardKind::Impact;
        case 2:  return HazardKind::Mini;
        case 3:  return HazardKind::Gas;
        case 4:  return HazardKind::Incendiary;
        case 7:  return HazardKind::AT;
        default: return HazardKind::None;
    }
}

float HazardDefaultRadius(HazardKind kind) noexcept {
    switch (kind) {
        case HazardKind::Frag:       return 6.2f;
        case HazardKind::Impact:     return 5.2f;
        case HazardKind::Mini:       return 5.2f;
        case HazardKind::Gas:        return 6.5f;
        case HazardKind::Incendiary: return 6.5f;
        case HazardKind::AT:         return 6.2f;
        case HazardKind::Dynamite:   return 6.0f;
        default:                     return 5.5f;
    }
}

bool IsSniperWeaponName(const char* name) noexcept {
    if (!name || !name[0]) return false;
    return ContainsAsciiCI(name, "sniper") || ContainsAsciiCI(name, "scout") ||
           ContainsAsciiCI(name, "gewehr98") || ContainsAsciiCI(name, "gewehr_98") ||
           ContainsAsciiCI(name, "smle") || ContainsAsciiCI(name, "russian1895") ||
           ContainsAsciiCI(name, "m1903") || ContainsAsciiCI(name, "martini") ||
           ContainsAsciiCI(name, "lebel") || ContainsAsciiCI(name, "ross") ||
           ContainsAsciiCI(name, "arisaka") || ContainsAsciiCI(name, "carcano") ||
           ContainsAsciiCI(name, "enfield") || ContainsAsciiCI(name, "mosin") ||
           ContainsAsciiCI(name, "vetterli");
}

bool IsShotgunWeaponName(const char* name) noexcept {
    if (!name || !name[0]) return false;
    return ContainsAsciiCI(name, "shotgun") || ContainsAsciiCI(name, "remington") ||
           ContainsAsciiCI(name, "winchester") || ContainsAsciiCI(name, "1897") ||
           ContainsAsciiCI(name, "1900") || ContainsAsciiCI(name, "auto5") ||
           ContainsAsciiCI(name, "m97") || ContainsAsciiCI(name, "model10") ||
           ContainsAsciiCI(name, "12g") || ContainsAsciiCI(name, "sjogren") ||
           ContainsAsciiCI(name, "sawedoff");
}

bool ClassifyGrenadeAssetName(const char* name, bool& out_is_smoke, HazardKind& out_kind) noexcept {
    out_is_smoke = false;
    out_kind     = HazardKind::None;
    if (!name || !name[0]) return false;
    if (ContainsAsciiCI(name, "smoke") || ContainsAsciiCI(name, "_smk")) {
        out_is_smoke = true;
        return true;
    }
    if (ContainsAsciiCI(name, "impact")) {
        out_kind = HazardKind::Impact;
        return true;
    }
    if (ContainsAsciiCI(name, "mini")) {
        out_kind = HazardKind::Mini;
        return true;
    }
    if (ContainsAsciiCI(name, "gas")) {
        out_kind = HazardKind::Gas;
        return true;
    }
    if (ContainsAsciiCI(name, "incendiary") || ContainsAsciiCI(name, "fire")) {
        out_kind = HazardKind::Incendiary;
        return true;
    }
    if (ContainsAsciiCI(name, "atgrenade") || ContainsAsciiCI(name, "lightat") || ContainsAsciiCI(name, "antitank")) {
        out_kind = HazardKind::AT;
        return true;
    }
    if (ContainsAsciiCI(name, "dynamite")) {
        out_kind = HazardKind::Dynamite;
        return true;
    }
    if (ContainsAsciiCI(name, "frag") || ContainsAsciiCI(name, "stick") || ContainsAsciiCI(name, "grenade")) {
        out_kind = HazardKind::Frag;
        return true;
    }
    return false;
}

bool SafeReadPrintableAssetPath(const IBf1Runtime& rt,
                                uintptr_t bf1_base,
                                uintptr_t ptr,
                                char* out,
                                size_t cap) noexcept {
    if (!out || cap < 8U) return false;
    out[0] = '\0';
    if (!IsValidUserPtr(ptr) || IsInBf1Image(ptr, bf1_base)) return false;
    // V8 硬防护：若目标首 8 字节落在 bf1_server.exe 模块映像内（如 FiringFunctionData* 虚表 0x1423F48xx -> "H?B\x01"），立刻拒绝
    const uintptr_t first_q = rt.SafeReadPtr64(ptr);
    if (first_q == 0ULL || IsInBf1Image(first_q, bf1_base)) return false;

    size_t len = 0U;
    size_t alpha_cnt = 0U;
    bool found_nul = false;
    for (size_t i = 0U; i + 1U < cap && !found_nul; i += 8U) {
        const uintptr_t q = (i == 0U) ? first_q : rt.SafeReadPtr64(ptr + i);
        for (size_t k = 0U; k < 8U && (i + k + 1U) < cap; ++k) {
            const uint8_t b = static_cast<uint8_t>((q >> (k * 8U)) & 0xFFULL);
            if (b == 0U) {
                out[len] = '\0';
                found_nul = true;
                break;
            }
            if (b < 0x20U || b > 0x7EU) {
                out[0] = '\0';
                return false;
            }
            const char ch = static_cast<char>(b);
            if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')) {
                ++alpha_cnt;
            }
            out[len++] = ch;
        }
    }
    if (!found_nul || len < 4U || alpha_cnt < 3U) {
        out[0] = '\0';
        return false;
    }
    return true;
}

bool ResolveHumanWeaponAssetName(const IBf1Runtime& rt,
                                 uintptr_t bf1_base,
                                 uintptr_t csw,
                                 uintptr_t cw,
                                 uintptr_t wfd,
                                 uintptr_t ped,
                                 char* out,
                                 size_t cap) noexcept {
    if (!out || cap < 8U) return false;
    out[0] = '\0';
    // 1. 优先查探针 v2 在 bf1_server.exe 实机锁定的精确偏移链（严禁读 wfd+0x10 == FiringFunctionData*！）
    const uintptr_t csw_data = IsValidUserPtr(csw) ? rt.SafeReadPtr64(csw + 0x30U) : 0ULL;
    if (IsValidUserPtr(csw_data) && !IsInBf1Image(csw_data, bf1_base)) {
        const uint32_t data_offs[4] = {0x180U, 0x1D8U, 0x18U, 0x10U}; // Slot 6 Smoke Grenade 实锤命中 csw_data+0x180
        for (int k = 0; k < 4; ++k) {
            if (SafeReadPrintableAssetPath(rt, bf1_base, rt.SafeReadPtr64(csw_data + data_offs[k]), out, cap)) {
                return true;
            }
        }
    }
    if (IsValidUserPtr(csw)) {
        const uintptr_t unlock_asset = rt.SafeReadPtr64(csw + 0xC8U); // Slot 0/1/2/5 主副武器与医疗配件实锤命中 csw+0xC8->+0x10
        if (IsValidUserPtr(unlock_asset) && !IsInBf1Image(unlock_asset, bf1_base)) {
            if (SafeReadPrintableAssetPath(rt, bf1_base, rt.SafeReadPtr64(unlock_asset + 0x10U), out, cap) ||
                SafeReadPrintableAssetPath(rt, bf1_base, rt.SafeReadPtr64(unlock_asset + 0x18U), out, cap)) {
                return true;
            }
        }
    }
    if (IsValidUserPtr(ped) && !IsInBf1Image(ped, bf1_base)) {
        const uint32_t ped_offs[3] = {0x60U, 0x10U, 0x18U}; // Slot 3/7 实锤命中 ped+0x60
        for (int k = 0; k < 3; ++k) {
            if (SafeReadPrintableAssetPath(rt, bf1_base, rt.SafeReadPtr64(ped + ped_offs[k]), out, cap)) {
                return true;
            }
        }
    }
    if (IsValidUserPtr(wfd) && !IsInBf1Image(wfd, bf1_base)) {
        if (SafeReadPrintableAssetPath(rt, bf1_base, rt.SafeReadPtr64(wfd + 0x18U), out, cap)) {
            return true;
        }
    }
    // 2. 低频兜底：对未知 DLC 发射器做单次有界扫描（调用方按 wf 缓存，同一把武器整局最多扫 1 次）
    if (IsValidUserPtr(csw_data) && !IsInBf1Image(csw_data, bf1_base)) {
        for (uint32_t off = 0x20U; off < 0x220U; off += 8U) {
            if (SafeReadPrintableAssetPath(rt, bf1_base, rt.SafeReadPtr64(csw_data + off), out, cap)) {
                return true;
            }
        }
    }
    (void)cw;
    return false;
}

Vec3 ComputeHumanBallisticSmokeDrop(IBf1Runtime* rt,
                                    const Vec3& hpos,
                                    float yaw_5ec,
                                    float pitch_5f0,
                                    bool has_ori,
                                    const Vec3& init_spd,
                                    float gravity,
                                    bool is_launcher,
                                    uintptr_t ignore_soldier) noexcept {
    if (!IsFiniteVec3(hpos)) return Vec3{};
    if (!has_ori || !std::isfinite(yaw_5ec)) {
        return hpos;
    }
    // 探针 v2 实机 114 帧纯 W 余弦 0.9898 实锤：soldier+0x5EC 唯一前向极性 P4 = (+sin ψ, +cos ψ)；+0x5F0 抬头为正
    const float fx = std::sin(yaw_5ec);
    const float fz = std::cos(yaw_5ec);
    const float theta = std::isfinite(pitch_5f0)
                            ? std::clamp(pitch_5f0, -1.45f, 1.45f)
                            : (is_launcher ? 0.08f : 0.12f);
    if (theta < -0.95f) {
        return Vec3{hpos.x + fx * 1.5f, hpos.y, hpos.z + fz * 1.5f};
    }

    const float vz = (std::isfinite(init_spd.z) && init_spd.z >= 5.0f && init_spd.z <= 120.0f)
                         ? init_spd.z
                         : (is_launcher ? 38.0f : 20.0f);
    const float vy = (std::isfinite(init_spd.y) && std::fabs(init_spd.y) <= 30.0f)
                         ? init_spd.y
                         : (is_launcher ? 0.5f : 2.0f);
    const float g  = (std::isfinite(gravity) && gravity <= -1.0f && gravity >= -40.0f)
                         ? gravity
                         : (is_launcher ? -9.81f : -9.8f);

    const float cos_th = std::cos(theta);
    const float sin_th = std::sin(theta);
    const Vec3 p0{hpos.x, hpos.y + 1.50f, hpos.z};
    const Vec3 v0{vz * cos_th * fx, vz * sin_th + vy, vz * cos_th * fz};

    auto eval_arc = [&](float t) noexcept -> Vec3 {
        return Vec3{
            p0.x + v0.x * t,
            p0.y + v0.y * t + 0.5f * g * t * t,
            p0.z + v0.z * t
        };
    };

    int32_t probe_bot = -1;
    if (rt != nullptr && rt->IsRaycastBudgetExhausted() == 0U) {
        const int32_t bc = std::min<int32_t>(rt->GetBotCount(), MAX_BOTS);
        for (int32_t bi = 0; bi < bc; ++bi) {
            if (rt->GetBotRaycastBudget(bi) >= 4U) {
                probe_bot = bi;
                break;
            }
        }
        if (probe_bot < 0 && bc <= 0 && rt->GetBotRaycastBudget(0) >= 4U) {
            probe_bot = 0;
        }
    }

    const int32_t max_steps = is_launcher ? 8 : 6;
    constexpr float kStepDt = 0.22f;
    Vec3 last_pt = p0;
    for (int32_t m = 1; m <= max_steps; ++m) {
        const float t0 = static_cast<float>(m - 1) * kStepDt;
        const float t1 = static_cast<float>(m) * kStepDt;
        const Vec3 cur_pt = eval_arc(t1);

        if (rt != nullptr && probe_bot >= 0 &&
            rt->IsRaycastBudgetExhausted() == 0U && rt->GetBotRaycastBudget(probe_bot) > 0U) {
            if (rt->BotRaycastClear(probe_bot, last_pt, cur_pt, ignore_soldier, 0ULL) == 0U) {
                float lo = t0;
                float hi = t1;
                for (int k = 0; k < 3; ++k) {
                    const float mid = 0.5f * (lo + hi);
                    if (rt->IsRaycastBudgetExhausted() != 0U || rt->GetBotRaycastBudget(probe_bot) == 0U) break;
                    if (rt->BotRaycastClear(probe_bot, last_pt, eval_arc(mid), ignore_soldier, 0ULL) != 0U) {
                        lo = mid;
                    } else {
                        hi = mid;
                    }
                }
                Vec3 hit_pt = eval_arc(lo);
                const float pull = std::min(0.40f, 0.5f * Dist2D(p0, hit_pt));
                hit_pt.x -= fx * pull;
                hit_pt.z -= fz * pull;
                if (hit_pt.y > hpos.y + 0.25f) {
                    const Vec3 down_pt{hit_pt.x, hit_pt.y - 2.5f, hit_pt.z};
                    if (rt->IsRaycastBudgetExhausted() == 0U && rt->GetBotRaycastBudget(probe_bot) > 0U &&
                        rt->BotRaycastClear(probe_bot, hit_pt, down_pt, ignore_soldier, 0ULL) == 0U) {
                        float y_hi = hit_pt.y;
                        float y_lo = down_pt.y;
                        for (int k = 0; k < 2; ++k) {
                            const float ym = 0.5f * (y_hi + y_lo);
                            if (rt->IsRaycastBudgetExhausted() != 0U || rt->GetBotRaycastBudget(probe_bot) == 0U) break;
                            if (rt->BotRaycastClear(probe_bot, hit_pt, Vec3{hit_pt.x, ym, hit_pt.z}, ignore_soldier, 0ULL) != 0U) {
                                y_hi = ym;
                            } else {
                                y_lo = ym;
                            }
                        }
                        hit_pt.y = y_lo;
                    } else if (m <= 3) {
                        hit_pt.y = hpos.y;
                    }
                }
                return hit_pt;
            }
        } else if (last_pt.y > hpos.y && cur_pt.y <= hpos.y) {
            const float frac = (last_pt.y - hpos.y) / std::max(1e-4f, last_pt.y - cur_pt.y);
            Vec3 flat_hit = eval_arc(t0 + frac * (t1 - t0));
            flat_hit.y = hpos.y;
            return flat_hit;
        }
        last_pt = cur_pt;
    }

    if (last_pt.y < hpos.y - 6.0f) {
        last_pt.y = hpos.y - 6.0f;
    } else if ((rt == nullptr || probe_bot < 0) && last_pt.y < hpos.y) {
        last_pt.y = hpos.y;
    }
    return last_pt;
}

int32_t FindHumanCandidateIndex(const LiveCandidate* cands,
                                int32_t cand_count,
                                const uintptr_t* bot_players,
                                int32_t bot_count) noexcept {
    if (!cands || cand_count <= 0) return -1;
    for (int32_t i = 0; i < cand_count; ++i) {
        const LiveCandidate& c = cands[i];
        if (!IsValidUserPtr(c.player) || !IsValidUserPtr(c.soldier)) continue;
        if (c.team != 1 && c.team != 2) continue;
        bool is_bot = false;
        if (bot_players && bot_count > 0) {
            for (int32_t b = 0; b < bot_count; ++b) {
                if (bot_players[b] == c.player) {
                    is_bot = true;
                    break;
                }
            }
        }
        if (!is_bot) {
            return i;
        }
    }
    return -1;
}

bool SegmentIntersectsSmokeCylinder(
    const Vec3& a, const Vec3& b,
    const Vec3& center, float radius_sq, float y_tol) noexcept {
    if (!IsFiniteVec3(a) || !IsFiniteVec3(b) || !IsFiniteVec3(center)) return false;
    const float dy = b.y - a.y;
    float t0 = 0.0f;
    float t1 = 1.0f;
    if (std::fabs(dy) < 1e-5f) {
        if (std::fabs(a.y - center.y) > y_tol) return false;
    } else {
        const float ta = (-y_tol - (a.y - center.y)) / dy;
        const float tb = ( y_tol - (a.y - center.y)) / dy;
        t0 = std::max(0.0f, std::min(ta, tb));
        t1 = std::min(1.0f, std::max(ta, tb));
        if (t0 > t1) return false;
    }
    const float dx = b.x - a.x;
    const float dz = b.z - a.z;
    const float len2 = dx * dx + dz * dz;
    float t = t0;
    if (len2 > 1e-6f) {
        t = -((a.x - center.x) * dx + (a.z - center.z) * dz) / len2;
        if (t < t0) t = t0;
        if (t > t1) t = t1;
    }
    const float px = (a.x + dx * t) - center.x;
    const float pz = (a.z + dz * t) - center.z;
    return (px * px + pz * pz) <= radius_sq;
}

void TargetingAggroSystem::Reset() noexcept {
    last_generation_ = 0U;
    has_generation_  = false;
    for (int32_t i = 0; i < kMaxSmokeClouds; ++i) {
        clouds_[i] = SmokeCloud{};
    }
    cloud_cursor_    = 0U;
    smoke_radius_sq_ = kDefaultSmokeRadiusSq;
    smoke_y_tol_     = kDefaultSmokeYTol;
    ClearHazardZones();
    std::memset(prev_bot_thrown_, 0, sizeof(prev_bot_thrown_));
    std::memset(smoke_yield_until_tick_, 0, sizeof(smoke_yield_until_tick_));
    std::memset(assault_smoke_push_until_, 0, sizeof(assault_smoke_push_until_));
    last_team_boost_tick_[0] = last_team_boost_tick_[1] = last_team_boost_tick_[2] = 0ULL;
    last_loadout_sync_tick_  = 0ULL;
    last_human_poll_tick_   = 0ULL;
    cached_human_player_    = 0ULL;
    cached_human_is_sniper_ = false;
    prev_human_soldier_     = 0ULL;
    prev_human_active_wf_   = 0ULL;
    prev_human_weapon_      = 0ULL;
    prev_human_ammo_        = -1;
    for (int s = 0; s < 8; ++s) {
        prev_human_slots_[s] = HumanWeaponSlotState{};
    }
    for (int32_t h = 0; h < kMaxTrackedHumans; ++h) {
        tracked_humans_[h] = TrackedHumanState{};
    }
    has_valid_human_ori_  = false;
    last_human_yaw_5ec_   = 0.0f;
    last_human_pitch_5f0_ = 0.0f;
    std::memset(wall_bleed_cache_, 0, sizeof(wall_bleed_cache_));
    smoke_wall_ray_tick_  = ~0ULL;
    smoke_wall_rays_used_ = 0U;
    ResetV04SmokeDiagStats();

    dmg_write_idx_.store(0U, std::memory_order_relaxed);
    dmg_read_idx_ = 0U;
    for (uint32_t i = 0; i < kDamageRingSize; ++i) {
        dmg_ring_[i].ready.store(0U, std::memory_order_relaxed);
    }
    for (int32_t b = 0; b < MAX_BOTS; ++b) {
        for (int32_t s = 0; s < kMaxAggroSlots; ++s) {
            aggro_[b][s] = AggroEntry{};
        }
        last_prio_switch_tick_[b]    = 0ULL;
        last_threat_scan_tick_[b]    = 0ULL;
        last_aggro_switch_tick_[b]   = 0ULL;
        aggro_sticky_player_[b]      = 0ULL;
        aggro_sticky_until_[b]       = 0ULL;
        recent_aggro_switch_tick_[b] = 0ULL;
        last_peek_scan_tick_[b]      = 0ULL;
        peek_sticky_player_[b]       = 0ULL;
        peek_sticky_until_[b]        = 0ULL;
        peek_sticky_aim_[b]          = Vec3{};
        target_lock_player_[b]        = 0ULL;
        target_lock_until_[b]         = 0ULL;
        target_lock_last_ray_tick_[b] = 0ULL;
        target_lock_lost_ticks_[b]    = 0U;
        last_los_fail_player_[b]      = 0ULL;
        last_los_fail_tick_[b]        = 0ULL;
        target_lock_aim_[b]           = Vec3{};
        last_flag_prio_tick_[b]       = 0ULL;
        assault_shotgun_cache_[b]     = 0U;
        assault_shotgun_cache_tick_[b] = 0ULL;
        bot_last_unsmoked_player_[b]  = 0ULL;
        bot_last_unsmoked_pos_[b]     = Vec3{};
        bot_last_unsmoked_tick_[b]    = 0ULL;
        human_focus_grant_until_[b]   = 0ULL;
        human_focus_grant_target_[b]  = 0ULL;
    }
    for (int32_t i = 0; i < kMaxGlobalThreats; ++i) {
        global_threats_[i] = GlobalThreatEntry{};
    }
    frame_cache_tick_ = ~0ULL;
    frame_valid_cnt_  = 0;
    last_decay_tick_ = 0ULL;
}

void TargetingAggroSystem::SyncGeneration(uint32_t gen) noexcept {
    if (!has_generation_) {
        last_generation_ = gen;
        has_generation_  = true;
        return;
    }
    if (gen != last_generation_) {
        Reset();
        last_generation_ = gen;
        has_generation_  = true;
    }
}

void TargetingAggroSystem::SetSmokeCloudProfile(float radius_m, float y_tol_m) noexcept {
    float r = std::isfinite(radius_m) ? radius_m : kDefaultSmokeRadius;
    float y = std::isfinite(y_tol_m) ? y_tol_m : kDefaultSmokeYTol;
    if (r < 4.0f) {
        r = 4.0f;
    } else if (r > 12.0f) {
        r = 12.0f;
    }
    if (y < 2.5f) {
        y = 2.5f;
    } else if (y > 7.0f) {
        y = 7.0f;
    }
    smoke_radius_sq_ = r * r;
    smoke_y_tol_     = y;
}

void TargetingAggroSystem::AddSmokeCloud(
    const Vec3& pos, uint64_t now_tick, uint32_t delay_ticks, uint32_t duration_ticks) noexcept {
    // delay_ticks > 0 为实投引信烟（启用 1.30s = 39t 真实膨胀曲线）；delay_ticks == 0 为预置满态烟（立即满半径，保留末期 3.5s 消散）
    const uint16_t exp_t = (delay_ticks > 0U) ? kSmokeExpandTicks : 0U;
    AddSmokeCloudEx(pos,
                    now_tick,
                    delay_ticks,
                    duration_ticks,
                    std::sqrt(smoke_radius_sq_),
                    smoke_y_tol_,
                    smoke_y_tol_,
                    exp_t,
                    kSmokeFadeTicks,
                    0U);
}

void TargetingAggroSystem::AddSmokeCloudEx(const Vec3& pos,
                                           uint64_t now_tick,
                                           uint32_t delay_ticks,
                                           uint32_t duration_ticks,
                                           float radius_m,
                                           float y_up_m,
                                           float y_down_m,
                                           uint16_t expand_ticks,
                                           uint16_t fade_ticks,
                                           uint8_t source) noexcept {
    if (!IsFiniteVec3(pos) || duration_ticks == 0U) return;
    const float r_clamped = std::isfinite(radius_m) ? std::clamp(radius_m, 3.0f, 12.0f) : kDefaultSmokeRadius;
    const float yu_clamped = std::isfinite(y_up_m) ? std::clamp(y_up_m, 2.0f, 7.0f) : kDefaultSmokeYTol;
    const float yd_clamped = std::isfinite(y_down_m) ? std::clamp(y_down_m, 1.5f, 7.0f) : yu_clamped;

    // V7 修复：使用 % kMaxSmokeClouds (48) 完整循环 0..47（彻底根除 & 47 锁死在 0..15 的截断 Bug）；满槽时淘汰剩余寿命最短的烟云
    int32_t slot = -1;
    const int32_t start_idx = static_cast<int32_t>(cloud_cursor_ % static_cast<uint32_t>(kMaxSmokeClouds));
    for (int32_t step = 0; step < kMaxSmokeClouds; ++step) {
        const int32_t idx = (start_idx + step) % kMaxSmokeClouds;
        if (now_tick >= clouds_[idx].expire_tick) {
            slot = idx;
            break;
        }
    }
    if (slot < 0) {
        uint64_t min_exp = UINT64_MAX;
        int32_t best_idx = start_idx;
        for (int32_t step = 0; step < kMaxSmokeClouds; ++step) {
            const int32_t idx = (start_idx + step) % kMaxSmokeClouds;
            if (clouds_[idx].expire_tick < min_exp) {
                min_exp  = clouds_[idx].expire_tick;
                best_idx = idx;
            }
        }
        slot = best_idx;
    }
    cloud_cursor_ = static_cast<uint32_t>((slot + 1) % kMaxSmokeClouds);

    const uint64_t st_tick  = now_tick + delay_ticks;
    const uint64_t exp_tick = (duration_ticks > delay_ticks)
                                  ? (now_tick + duration_ticks)
                                  : (st_tick + 30ULL);
    clouds_[slot].pos          = pos;
    clouds_[slot].start_tick   = st_tick;
    clouds_[slot].expire_tick  = exp_tick;
    clouds_[slot].radius_sq    = r_clamped * r_clamped;
    clouds_[slot].y_tol        = yu_clamped;
    clouds_[slot].y_down       = yd_clamped;
    clouds_[slot].expand_ticks = expand_ticks;
    clouds_[slot].fade_ticks   = fade_ticks;
    clouds_[slot].source       = source;

    for (int32_t b = 0; b < MAX_BOTS; ++b) {
        wall_bleed_cache_[b][slot].flags = 0U;
    }
    g_v04_smoke_diag.clouds[slot].x           = pos.x;
    g_v04_smoke_diag.clouds[slot].y           = pos.y;
    g_v04_smoke_diag.clouds[slot].z           = pos.z;
    g_v04_smoke_diag.clouds[slot].radius_m    = r_clamped;
    g_v04_smoke_diag.clouds[slot].start_tick  = st_tick;
    g_v04_smoke_diag.clouds[slot].expire_tick = exp_tick;
    g_v04_smoke_diag.active_cloud_count       = static_cast<uint32_t>(ActiveSmokeCount(now_tick));
}

int32_t TargetingAggroSystem::ActiveSmokeCount(uint64_t now_tick) const noexcept {
    int32_t cnt = 0;
    for (int32_t i = 0; i < kMaxSmokeClouds; ++i) {
        if (now_tick >= clouds_[i].start_tick && now_tick < clouds_[i].expire_tick) {
            ++cnt;
        }
    }
    return cnt;
}

bool TargetingAggroSystem::HasSmokeNearPoint(
    const Vec3& pt, float radius, uint64_t now_tick) const noexcept {
    if (!IsFiniteVec3(pt) || radius <= 0.0f) return false;
    const float r2 = radius * radius;
    for (int32_t i = 0; i < kMaxSmokeClouds; ++i) {
        const SmokeCloud& c = clouds_[i];
        if (now_tick >= c.expire_tick) continue; // 含刚扔出未起烟的云，防止队友重复叠扔
        if (pt.y < (c.pos.y - c.y_down) || pt.y > (c.pos.y + c.y_tol)) continue;
        const float dx = pt.x - c.pos.x;
        const float dz = pt.z - c.pos.z;
        if ((dx * dx + dz * dz) <= r2) {
            return true;
        }
    }
    return false;
}

bool TargetingAggroSystem::HasActiveSmokeNearPoint(
    const Vec3& pt, float radius, uint64_t now_tick) const noexcept {
    if (!IsFiniteVec3(pt) || radius <= 0.0f) return false;
    const float r2 = radius * radius;
    for (int32_t i = 0; i < kMaxSmokeClouds; ++i) {
        const SmokeCloud& c = clouds_[i];
        if (now_tick < c.start_tick || now_tick >= c.expire_tick) continue; // 严格仅计已起烟的活跃云
        if (pt.y < (c.pos.y - c.y_down) || pt.y > (c.pos.y + c.y_tol)) continue;
        const float dx = pt.x - c.pos.x;
        const float dz = pt.z - c.pos.z;
        if ((dx * dx + dz * dz) <= r2) {
            return true;
        }
    }
    return false;
}

bool TargetingAggroSystem::IsPointInsideActiveSmoke(const Vec3& eye_pos, uint64_t now_tick) const noexcept {
    if (!IsFiniteVec3(eye_pos)) return false;
    for (int32_t i = 0; i < kMaxSmokeClouds; ++i) {
        const SmokeCloud& c = clouds_[i];
        if (now_tick < c.start_tick || now_tick >= c.expire_tick) continue;
        const uint64_t elapsed = now_tick - c.start_tick;
        const uint64_t rem     = c.expire_tick - now_tick;
        float r_scale = 1.0f;
        float h_scale = 1.0f;
        float rho     = 1.0f;
        if (c.expand_ticks > 0U && elapsed < c.expand_ticks) {
            const float u = static_cast<float>(elapsed) / static_cast<float>(c.expand_ticks);
            r_scale = 0.25f + 0.75f * u;
            h_scale = 0.35f + 0.65f * u;
            // [经验参数: 起烟扩散期 rho 爬坡 24t->12t (0.4s); 边界失效场景: 贴身刚甩烟 0.4s 内若处于极薄边沿仍可能短时露影]
            rho     = std::min(1.0f, static_cast<float>(elapsed + 1ULL) / 12.0f);
        }
        if (c.fade_ticks > 0U && rem < c.fade_ticks) {
            rho = std::min(rho, static_cast<float>(rem) / static_cast<float>(c.fade_ticks));
        }
        if (rho < 0.35f) continue;
        if (eye_pos.y < (c.pos.y - c.y_down * h_scale) || eye_pos.y > (c.pos.y + c.y_tol * h_scale)) continue;
        const float dx = eye_pos.x - c.pos.x;
        const float dz = eye_pos.z - c.pos.z;
        if ((dx * dx + dz * dz) <= (c.radius_sq * r_scale * r_scale)) {
            return true;
        }
    }
    return false;
}

float TargetingAggroSystem::ComputeSmokeOcclusion(const Vec3& eye_pos,
                                                  const Vec3& target_pos,
                                                  uint64_t now_tick,
                                                  IBf1Runtime* rt,
                                                  int32_t bot_idx,
                                                  uintptr_t ignore_self,
                                                  uintptr_t ignore_target) const noexcept {
    // 核心几何算子：严禁内部隐式 +1.0m 抬高坐标，严格基于三维有限烟柱弦长 + 多烟重叠饱和积分
    if (!IsFiniteVec3(eye_pos) || !IsFiniteVec3(target_pos)) return 0.0f;
    const float dx = target_pos.x - eye_pos.x;
    const float dy = target_pos.y - eye_pos.y;
    const float dz = target_pos.z - eye_pos.z;
    const float d2_xz = dx * dx + dz * dz;
    const float d3    = std::sqrt(d2_xz + dy * dy);
    if (d3 < 1e-3f) return 0.0f;

    const float seg_min_x = std::min(eye_pos.x, target_pos.x);
    const float seg_max_x = std::max(eye_pos.x, target_pos.x);
    const float seg_min_y = std::min(eye_pos.y, target_pos.y);
    const float seg_max_y = std::max(eye_pos.y, target_pos.y);
    const float seg_min_z = std::min(eye_pos.z, target_pos.z);
    const float seg_max_z = std::max(eye_pos.z, target_pos.z);

    struct CloudInterval {
        float s0;
        float s1;
        float rho;
    };
    constexpr int32_t kMaxHitIntervals = 12;
    CloudInterval hits[kMaxHitIntervals]{};
    int32_t hit_cnt = 0;

    if (rt != nullptr && smoke_wall_ray_tick_ != now_tick) {
        smoke_wall_ray_tick_  = now_tick;
        smoke_wall_rays_used_ = 0U;
    }

    for (int32_t k = 0; k < kMaxSmokeClouds && hit_cnt < kMaxHitIntervals; ++k) {
        const SmokeCloud& c = clouds_[k];
        if (now_tick < c.start_tick || now_tick >= c.expire_tick) continue;

        const uint64_t elapsed = now_tick - c.start_tick;
        const uint64_t rem     = c.expire_tick - now_tick;
        float r_scale = 1.0f;
        float h_scale = 1.0f;
        float rho     = 1.0f;
        if (c.expand_ticks > 0U && elapsed < c.expand_ticks) {
            const float u = static_cast<float>(elapsed) / static_cast<float>(c.expand_ticks);
            r_scale = 0.25f + 0.75f * u;
            h_scale = 0.35f + 0.65f * u;
            // [经验参数: 起烟扩散期 rho 爬坡 24t->12t (0.4s); 边界失效场景: 极早起烟时室内外跨门视线可能略提前判遮断]
            rho     = std::min(1.0f, static_cast<float>(elapsed + 1ULL) / 12.0f);
        }
        if (c.fade_ticks > 0U && rem < c.fade_ticks) {
            rho = std::min(rho, static_cast<float>(rem) / static_cast<float>(c.fade_ticks));
        }
        if (rho <= 1e-3f) continue;

        const float r_sq_now = c.radius_sq * (r_scale * r_scale);
        const float r_now    = std::sqrt(r_sq_now);
        const float y_min    = c.pos.y - c.y_down * h_scale;
        const float y_max    = c.pos.y + c.y_tol * h_scale;

        // 1. AABB 快筛（剔除 ~90% 无关烟团）
        if (seg_max_x < c.pos.x - r_now || seg_min_x > c.pos.x + r_now ||
            seg_max_z < c.pos.z - r_now || seg_min_z > c.pos.z + r_now ||
            seg_max_y < y_min || seg_min_y > y_max) {
            continue;
        }

        // 2. 垂向平板截断 [sy0, sy1]
        float sy0 = 0.0f;
        float sy1 = 1.0f;
        if (std::fabs(dy) < 1e-5f) {
            if (eye_pos.y < y_min || eye_pos.y > y_max) continue;
        } else {
            const float inv_dy = 1.0f / dy;
            const float ta = (y_min - eye_pos.y) * inv_dy;
            const float tb = (y_max - eye_pos.y) * inv_dy;
            sy0 = std::max(0.0f, std::min(ta, tb));
            sy1 = std::min(1.0f, std::max(ta, tb));
            if (sy0 >= sy1) continue;
        }

        // 3. 水平圆柱截面相交 [sxz0, sxz1]（通过最近点向量求垂距，杜绝 200m 远距大数相减精度灾难）
        const float ox = eye_pos.x - c.pos.x;
        const float oz = eye_pos.z - c.pos.z;
        float sxz0 = 0.0f;
        float sxz1 = 1.0f;
        if (d2_xz < 1e-6f) {
            if ((ox * ox + oz * oz) >= r_sq_now) continue;
        } else {
            const float u = -(ox * dx + oz * dz) / d2_xz;
            const float qx = ox + u * dx;
            const float qz = oz + u * dz;
            const float d_perp_sq = qx * qx + qz * qz;
            if (d_perp_sq >= r_sq_now) continue;
            const float half_span = std::sqrt((r_sq_now - d_perp_sq) / d2_xz);
            sxz0 = std::max(0.0f, u - half_span);
            sxz1 = std::min(1.0f, u + half_span);
            if (sxz0 >= sxz1) continue;
        }

        const float s0 = std::max(sy0, sxz0);
        const float s1 = std::min(sy1, sxz1);
        if (s1 <= s0 + 1e-5f) continue;

        // 4. 紧凑室内隔墙防溢漏：若烟心抬高点 C' 到观测端 E 与目标端 T 均被实心墙隔死，则该烟位于隔壁房间/走廊，直接剔除
        if (rt != nullptr) {
            const int32_t  cache_bot = (bot_idx >= 0 && bot_idx < MAX_BOTS) ? bot_idx : 0;
            const uint16_t now16     = static_cast<uint16_t>(now_tick & 0xFFFFULL);
            const uint8_t  st8       = static_cast<uint8_t>(c.start_tick & 0xFFULL);
            WallBleedCacheSlot& cs   = wall_bleed_cache_[cache_bot][k];
            bool cache_hit = ((cs.flags & 0x01U) != 0U) &&
                             (cs.cloud_start8 == st8) &&
                             (static_cast<uint16_t>(now16 - cs.check_tick16) < 8U);
            if (!cache_hit) {
                const uint32_t ray_cap = (d3 <= 9.0f) ? 12U : 4U; // <=9m 室内贴脸保底防隔壁走廊误盲
                if (smoke_wall_rays_used_ < ray_cap &&
                    rt->IsRaycastBudgetExhausted() == 0U &&
                    rt->GetBotRaycastBudget(cache_bot) >= 2U) {
                    const Vec3 c_probe{c.pos.x, c.pos.y + 0.90f, c.pos.z};
                    ++smoke_wall_rays_used_;
                    const bool vis_e = (rt->BotRaycastClear(cache_bot, c_probe, eye_pos, ignore_self, ignore_target) != 0U);
                    bool both_walled = false;
                    if (!vis_e && rt->IsRaycastBudgetExhausted() == 0U && rt->GetBotRaycastBudget(cache_bot) > 0U) {
                        ++smoke_wall_rays_used_;
                        const bool vis_t = (rt->BotRaycastClear(cache_bot, c_probe, target_pos, ignore_self, ignore_target) != 0U);
                        both_walled = !vis_t;
                    }
                    cs.check_tick16 = now16;
                    cs.cloud_start8 = st8;
                    cs.flags        = static_cast<uint8_t>(0x01U | (both_walled ? 0x02U : 0x00U));
                    if (both_walled) {
                        ++g_v04_smoke_diag.wall_bleed_rejects;
                    }
                    cache_hit = true;
                }
            }
            if (cache_hit && (cs.flags & 0x02U) != 0U) {
                continue;
            }
        }

        hits[hit_cnt++] = CloudInterval{s0, s1, rho};
    }

    if (hit_cnt == 0) return 0.0f;
    if (hit_cnt == 1) {
        return d3 * (hits[0].s1 - hits[0].s0) * hits[0].rho;
    }

    // 5. 多烟柱重叠区间并集饱和积分（防同点叠 2 颗烟把 2.2m 贴脸双倍计为 4.4m，同时支持两颗半消散烟叠加恢复遮蔽）
    float pts[kMaxHitIntervals * 2]{};
    int32_t pt_cnt = 0;
    for (int32_t i = 0; i < hit_cnt; ++i) {
        pts[pt_cnt++] = hits[i].s0;
        pts[pt_cnt++] = hits[i].s1;
    }
    for (int32_t i = 1; i < pt_cnt; ++i) {
        const float key = pts[i];
        int32_t j = i - 1;
        while (j >= 0 && pts[j] > key) {
            pts[j + 1] = pts[j];
            --j;
        }
        pts[j + 1] = key;
    }

    float norm_accum = 0.0f;
    for (int32_t j = 0; j + 1 < pt_cnt; ++j) {
        const float ds = pts[j + 1] - pts[j];
        if (ds <= 1e-5f) continue;
        const float mid = 0.5f * (pts[j] + pts[j + 1]);
        float rho_sum = 0.0f;
        for (int32_t i = 0; i < hit_cnt; ++i) {
            if (hits[i].s0 <= mid && mid <= hits[i].s1) {
                rho_sum += hits[i].rho;
            }
        }
        if (rho_sum > 0.0f) {
            norm_accum += ds * std::min(1.0f, rho_sum);
        }
    }
    return d3 * norm_accum;
}

SmokeVis TargetingAggroSystem::ComputeSmokeVisibility(const Vec3& eye_pos,
                                                      const Vec3& target_pos,
                                                      uint64_t now_tick,
                                                      IBf1Runtime* rt,
                                                      int32_t bot_idx,
                                                      uintptr_t ignore_self,
                                                      uintptr_t ignore_target) const noexcept {
    const float l_eff = ComputeSmokeOcclusion(eye_pos, target_pos, now_tick, rt, bot_idx, ignore_self, ignore_target);
    if (l_eff >= kSmokeHardChordM) return SmokeVis::Occluded;
    if (l_eff >= kSmokeSoftChordM) return SmokeVis::Silhouette;
    return SmokeVis::Clear;
}

bool TargetingAggroSystem::IsLineOccludedBySmoke(
    const Vec3& eye, const Vec3& target, uint64_t now_tick) const noexcept {
    // 兼容立足点旧调用方（如 S4A-20 与 tactical_phase2:3382 1.41m 落点判重）；索敌/交战新链路一律直调 ComputeSmokeVisibility
    const Vec3 a{eye.x, eye.y + 1.0f, eye.z};
    const Vec3 b{target.x, target.y + 1.0f, target.z};
    const float d3 = Dist3D(a, b);
    const float l_eff = ComputeSmokeOcclusion(a, b, now_tick);
    if (d3 < kSmokeHardChordM) {
        return l_eff >= (0.80f * std::max(d3, 0.25f));
    }
    return l_eff >= kSmokeHardChordM;
}

void TargetingAggroSystem::ClearHazardZones() noexcept {
    for (int32_t i = 0; i < kMaxHazardZones; ++i) {
        hazards_[i] = ActiveHazardZone{};
    }
    hazard_cursor_ = 0U;
}

void TargetingAggroSystem::AddHazardZone(const Vec3& pos,
                                         float radius,
                                         int32_t team,
                                         int32_t owner_bot_idx,
                                         HazardKind kind,
                                         uint64_t now_tick,
                                         uint32_t duration_ticks) noexcept {
    if (!IsFiniteVec3(pos) || kind == HazardKind::None || duration_ticks == 0U) {
        return;
    }
    const float clamped_r = (std::isfinite(radius) && radius >= 3.0f && radius <= 12.0f)
                                ? radius
                                : HazardDefaultRadius(kind);
    // 短窗去重：避免同一颗雷在自研 FSM 与原生边沿被重复登记两次
    for (int32_t i = 0; i < kMaxHazardZones; ++i) {
        const ActiveHazardZone& h = hazards_[i];
        if (now_tick < h.expire_tick && h.team == team && h.owner_bot_idx == owner_bot_idx && h.kind == kind) {
            if (now_tick >= h.start_tick && (now_tick - h.start_tick) < 15ULL &&
                Dist2D(h.pos, pos) <= 2.5f && std::fabs(h.pos.y - pos.y) <= 3.0f) {
                return;
            }
        }
    }
    int32_t slot = -1;
    for (int32_t i = 0; i < kMaxHazardZones; ++i) {
        if (now_tick >= hazards_[i].expire_tick) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        slot = static_cast<int32_t>(hazard_cursor_ & (kMaxHazardZones - 1U));
    }
    hazard_cursor_ = static_cast<uint32_t>((slot + 1) & (kMaxHazardZones - 1));
    hazards_[slot].pos           = pos;
    hazards_[slot].radius        = clamped_r;
    hazards_[slot].team          = team;
    hazards_[slot].owner_bot_idx = owner_bot_idx;
    hazards_[slot].start_tick    = now_tick;
    hazards_[slot].expire_tick   = now_tick + duration_ticks;
    hazards_[slot].kind          = kind;
}

int32_t TargetingAggroSystem::ActiveHazardCount(uint64_t now_tick) const noexcept {
    int32_t cnt = 0;
    for (int32_t i = 0; i < kMaxHazardZones; ++i) {
        if (hazards_[i].kind != HazardKind::None && now_tick < hazards_[i].expire_tick) {
            ++cnt;
        }
    }
    return cnt;
}

int32_t TargetingAggroSystem::CopyActiveHazards(ActiveHazardZone* out_buf,
                                                int32_t max_count,
                                                uint64_t now_tick) const noexcept {
    if (!out_buf || max_count <= 0) return 0;
    int32_t written = 0;
    for (int32_t i = 0; i < kMaxHazardZones && written < max_count; ++i) {
        if (hazards_[i].kind != HazardKind::None && now_tick < hazards_[i].expire_tick) {
            out_buf[written++] = hazards_[i];
        }
    }
    return written;
}

bool TargetingAggroSystem::HasFriendlyHazardNear(int32_t team,
                                                 const Vec3& pt,
                                                 float radius,
                                                 uint64_t now_tick) const noexcept {
    if (!IsFiniteVec3(pt) || radius <= 0.0f) return false;
    const float r2 = radius * radius;
    for (int32_t i = 0; i < kMaxHazardZones; ++i) {
        const ActiveHazardZone& h = hazards_[i];
        if (h.kind == HazardKind::None || now_tick >= h.expire_tick || h.team != team) continue;
        if (std::fabs(h.pos.y - pt.y) > 3.5f) continue;
        const float dx = h.pos.x - pt.x;
        const float dz = h.pos.z - pt.z;
        if ((dx * dx + dz * dz) <= r2) {
            return true;
        }
    }
    return false;
}

bool TargetingAggroSystem::IsDotFriendlyHarmless(int32_t self_team,
                                                 int32_t self_bot_idx,
                                                 const Vec3& dot_pos,
                                                 bool is_gas,
                                                 bool infinite_flag,
                                                 uint64_t now_tick) const noexcept {
    // 地图固定火堆对双方均有伤害；未知阵营保守按有害处理
    if (infinite_flag || (self_team != 1 && self_team != 2) || !IsFiniteVec3(dot_pos)) {
        return false;
    }
    const HazardKind want_kind = is_gas ? HazardKind::Gas : HazardKind::Incendiary;
    // v0.4 友方火根治: 空间匹配半径由 9.5m 放宽至 14.5m，覆盖人类/Bot 燃烧弹弹墙滚落与落点估测偏差
    constexpr float kMatchR2 = 14.5f * 14.5f;
    bool matched_friendly = false;
    for (int32_t i = 0; i < kMaxHazardZones; ++i) {
        const ActiveHazardZone& h = hazards_[i];
        if (h.kind != want_kind || now_tick >= h.expire_tick) {
            continue;
        }
        if (std::fabs(h.pos.y - dot_pos.y) > 3.5f) {
            continue;
        }
        const float dx = h.pos.x - dot_pos.x;
        const float dz = h.pos.z - dot_pos.z;
        if ((dx * dx + dz * dz) > kMatchR2) {
            continue;
        }
        // 敌方投掷或自己投掷（BF1 自伤）均有害，一旦命中立刻判定为有害
        if (h.team != self_team || (self_bot_idx >= 0 && h.owner_bot_idx == self_bot_idx)) {
            return false;
        }
        matched_friendly = true;
    }
    return matched_friendly;
}

void TargetingAggroSystem::UpdateHumanTrackingFromCandidates(const LiveCandidate* cands,
                                                             int32_t cand_count,
                                                             const uintptr_t* bot_players,
                                                             int32_t bot_count,
                                                             const char* active_weapon_name) noexcept {
    const int32_t hi = FindHumanCandidateIndex(cands, cand_count, bot_players, bot_count);
    if (hi < 0) {
        cached_human_is_sniper_ = false;
        return;
    }
    const bool is_snp       = IsSniperWeaponName(active_weapon_name);
    cached_human_player_    = cands[hi].player;
    cached_human_is_sniper_ = is_snp;
    for (int32_t i = 0; i < cand_count; ++i) {
        const uintptr_t pp = cands[i].player;
        if (!IsValidUserPtr(pp)) continue;
        bool is_bot = false;
        for (int32_t b = 0; b < bot_count; ++b) {
            if (bot_players != nullptr && bot_players[b] == pp) {
                is_bot = true;
                break;
            }
        }
        if (is_bot) continue;
        const int32_t slot = GetOrAllocTrackedHuman(pp, last_human_poll_tick_);
        if (slot >= 0 && i == hi) {
            tracked_humans_[slot].is_sniper = is_snp;
        }
    }
}

void TargetingAggroSystem::ProcessHumanGrenadeDrop(const Vec3& hpos,
                                                   const Vec3& hfwd,
                                                   bool has_fwd,
                                                   int32_t hteam,
                                                   const char* weapon_name,
                                                   uint64_t now_tick,
                                                   BrainSharedState* shared) noexcept {
    if (!IsFiniteVec3(hpos)) return;
    bool is_smoke = false;
    HazardKind hkind = HazardKind::None;
    if (!ClassifyGrenadeAssetName(weapon_name, is_smoke, hkind)) {
        return;
    }
    Vec3 drop = hpos;
    if (has_fwd && IsFiniteVec3(hfwd)) {
        const float fl = std::sqrt(hfwd.x * hfwd.x + hfwd.z * hfwd.z);
        if (std::isfinite(fl) && fl > 0.1f && fl < 2.0f) {
            const float proj_d = is_smoke ? 10.0f : 12.0f;
            drop.x += (hfwd.x / fl) * proj_d;
            drop.z += (hfwd.z / fl) * proj_d;
        }
    }
    if (is_smoke) {
        AddSmokeCloudEx(drop,
                        now_tick,
                        36U,
                        540U,
                        std::max(std::sqrt(smoke_radius_sq_), kSmokeHandRadiusM),
                        std::max(smoke_y_tol_, 4.2f),
                        2.5f,
                        kSmokeExpandTicks,
                        kSmokeFadeTicks,
                        1U);
        ++g_v04_smoke_diag.human_smoke_clouds_added;
        g_v04_smoke_diag.last_human_smoke_drop = drop;
        g_v04_smoke_diag.last_human_smoke_slot = 6;
        if (shared) ++shared->smoke_clouds_added;
    } else if (hkind != HazardKind::None) {
        const uint32_t dur = (hkind == HazardKind::Impact)
                                 ? 45U
                                 : ((hkind == HazardKind::Gas) ? 540U : ((hkind == HazardKind::Incendiary) ? 450U : 78U));
        AddHazardZone(drop, HazardDefaultRadius(hkind), hteam, -1, hkind, now_tick, dur);
        // 人类投掷燃烧弹/毒气弹时额外补记远点锚点 (24m)，配合 14.5m 匹配半径完整覆盖近/中/远投掷，杜绝漏判友方火！
        if ((hkind == HazardKind::Incendiary || hkind == HazardKind::Gas) && has_fwd && IsFiniteVec3(hfwd)) {
            const float fl = std::sqrt(hfwd.x * hfwd.x + hfwd.z * hfwd.z);
            if (std::isfinite(fl) && fl > 0.1f && fl < 2.0f) {
                Vec3 drop_far = hpos;
                drop_far.x += (hfwd.x / fl) * 24.0f;
                drop_far.z += (hfwd.z / fl) * 24.0f;
                AddHazardZone(drop_far, HazardDefaultRadius(hkind), hteam, -1, hkind, now_tick, dur);
            }
        }
    }
}

void TargetingAggroSystem::ProcessHumanSlotAmmoDrop(IBf1Runtime* rt,
                                                    const Vec3& hpos,
                                                    float yaw_5ec,
                                                    float pitch_5f0,
                                                    bool has_ori,
                                                    int32_t slot_idx,
                                                    int32_t hteam,
                                                    const char* weapon_name,
                                                    const Vec3& init_spd,
                                                    float gravity,
                                                    uintptr_t ignore_soldier,
                                                    uint64_t now_tick,
                                                    BrainSharedState* shared) noexcept {
    if (!IsFiniteVec3(hpos) || !weapon_name || weapon_name[0] == '\0') return;
    bool is_smoke = false;
    HazardKind hkind = HazardKind::None;
    // V8 硬防护：未命中明确烟雾/杀伤雷分类（例如医疗包 U_Bandages、医疗箱 U_MedicBag 或非法字符串）直接静默忽略，严禁盲猜 Frag！
    if (!ClassifyGrenadeAssetName(weapon_name, is_smoke, hkind)) {
        return;
    }

    const bool is_launcher = (slot_idx != 6) ||
                             ContainsAsciiCI(weapon_name, "rgl") ||
                             ContainsAsciiCI(weapon_name, "launcher");
    const Vec3 drop = ComputeHumanBallisticSmokeDrop(
        rt, hpos, yaw_5ec, pitch_5f0, has_ori, init_spd, gravity, is_launcher, ignore_soldier);

    if (is_smoke) {
        const uint32_t delay_t = is_launcher ? 18U : 36U;
        const uint32_t dur_t   = is_launcher ? 450U : 540U;
        const float    rad_m   = is_launcher
                                     ? kSmokeLauncherRadiusM
                                     : std::max(std::sqrt(smoke_radius_sq_), kSmokeHandRadiusM);
        const float    y_up    = is_launcher ? 3.6f : std::max(smoke_y_tol_, 4.2f);
        const float    y_dn    = is_launcher ? 2.2f : 2.5f;
        const uint8_t  src_tag = is_launcher ? 2U : 1U;
        AddSmokeCloudEx(drop,
                        now_tick,
                        delay_t,
                        dur_t,
                        rad_m,
                        y_up,
                        y_dn,
                        kSmokeExpandTicks,
                        kSmokeFadeTicks,
                        src_tag);
        ++g_v04_smoke_diag.human_smoke_clouds_added;
        g_v04_smoke_diag.last_human_smoke_drop = drop;
        g_v04_smoke_diag.last_human_smoke_slot = slot_idx;
        if (shared) ++shared->smoke_clouds_added;
    } else if (hkind != HazardKind::None) {
        const uint32_t dur = (hkind == HazardKind::Impact)
                                 ? 45U
                                 : ((hkind == HazardKind::Gas) ? 540U : ((hkind == HazardKind::Incendiary) ? 450U : 78U));
        AddHazardZone(drop, HazardDefaultRadius(hkind), hteam, -1, hkind, now_tick, dur);
        if ((hkind == HazardKind::Incendiary || hkind == HazardKind::Gas) && has_ori && std::isfinite(yaw_5ec)) {
            const float fx = std::sin(yaw_5ec);
            const float fz = std::cos(yaw_5ec);
            Vec3 drop_far = hpos;
            drop_far.x += fx * 24.0f;
            drop_far.z += fz * 24.0f;
            AddHazardZone(drop_far, HazardDefaultRadius(hkind), hteam, -1, hkind, now_tick, dur);
        }
    }
}

void TargetingAggroSystem::PollSmokeAndBoostThrows(
    const LiveBf1Runtime& rt,
    BrainSharedState* shared,
    uint64_t now_tick) noexcept {
    const uintptr_t base = rt.GetBf1BotBase();
    if (!base) return;

    // 0. 换局检测（自动清空烟雾云与 32 槽 ActiveHazardZone 表）
    const uintptr_t gen_addr = base + Abi().rva_tick_generation;
    if (IsValidUserPtr(gen_addr)) {
        const uint32_t gen = *reinterpret_cast<const uint32_t*>(gen_addr);
        SyncGeneration(gen);
    }

    const uint32_t flags = shared ? shared->targeting_flags : 0x0FU;
    const bool smoke_on = (flags & kTargetingFlagSmoke) != 0U;
    const bool boost_on = (flags & kTargetingFlagSmokeBoost) != 0U;
    const bool hazard_on = (shared != nullptr) && ((shared->phase2_flags & kPhase2FlagHazardEvade) != 0U);
    if (!smoke_on && !boost_on && !hazard_on) return;

    const int32_t bot_cnt = rt.GetBotCount();
    // v0.4: RVA_GRENADE_STATE_ARRAY (0x072FFAF0) 为二级指针，需解引用
    const uintptr_t g_base = (Abi().rva_grenade_state_ptr != 0ULL)
        ? rt.SafeReadPtr64(base + Abi().rva_grenade_state_ptr)
        : 0ULL;
    const int32_t active_smokes = ActiveSmokeCount(now_tick);

    // 0b. 每 2s (60 ticks) 同步一次突击/支援烟雾弹持有比例（动态查找当帧 U_SmokeGrenade 常量资产指针，0 新增 Hook）
    // 目标持有率：突击(cls=0) ~38%、支援(cls=2) ~38%、医疗(cls=1) ~19%、侦察保持原版
    if (boost_on && (last_loadout_sync_tick_ == 0ULL || now_tick >= last_loadout_sync_tick_ + 60ULL)) {
        last_loadout_sync_tick_ = now_tick;
        const uintptr_t wtab = base + Abi().rva_weapon_asset_table;
        uintptr_t smoke_asset = 0ULL;
        int32_t cls_total[4]{0, 0, 0, 0};
        int32_t cls_smoke[4]{0, 0, 0, 0};
        uint8_t has_smoke[MAX_BOTS]{};

        for (int32_t i = 0; i < bot_cnt && i < MAX_BOTS; ++i) {
            const int32_t cls = rt.ReadBotClass(i);
            if (cls >= 0 && cls < 4) ++cls_total[cls];
            const uintptr_t slot_addr = wtab + static_cast<size_t>(i * 16 + 6) * 8U;
            const uintptr_t asset_ptr = rt.SafeReadPtr64(slot_addr);
            if (!IsValidUserPtr(asset_ptr)) continue;
            const uintptr_t name_ptr = rt.SafeReadPtr64(asset_ptr + OFF_ASSET_NAME_PTR);
            char nbuf[96]{};
            if (SafeReadCString(rt, name_ptr, nbuf, sizeof(nbuf)) && ContainsAsciiCI(nbuf, "SmokeGrenade")) {
                smoke_asset  = asset_ptr;
                has_smoke[i] = 1U;
                if (cls >= 0 && cls < 4) ++cls_smoke[cls];
            }
        }

        if (IsValidUserPtr(smoke_asset)) {
            const int32_t target_smoke[4] = {
                (cls_total[0] * 50 + 50) / 100, // Assault ~50%
                (cls_total[1] * 19 + 50) / 100, // Medic   ~19%
                (cls_total[2] * 38 + 50) / 100, // Support ~38%
                cls_smoke[3]                    // Recon   保持原版
            };
            for (int32_t i = 0; i < bot_cnt && i < MAX_BOTS; ++i) {
                if (has_smoke[i]) continue;
                const int32_t cls = rt.ReadBotClass(i);
                if (cls < 0 || cls >= 3) continue;
                if (cls_smoke[cls] >= target_smoke[cls]) continue;
                const uintptr_t slot_addr = wtab + static_cast<size_t>(i * 16 + 6) * 8U;
                const uintptr_t cur_asset = rt.SafeReadPtr64(slot_addr);
                if (!IsValidUserPtr(cur_asset)) continue;
                *reinterpret_cast<uintptr_t*>(slot_addr) = smoke_asset;
                ++cls_smoke[cls];
            }
        }
    }

    // 1. 扫描 Bot 扔烟状态表 (v0.4 二级指针有效性护栏)
    if (IsValidUserPtr(g_base))
    for (int32_t i = 0; i < bot_cnt && i < MAX_BOTS; ++i) {
        const uintptr_t gs = g_base + static_cast<size_t>(i) * STRIDE_GRENADE_STATE;
        const uintptr_t soldier = rt.SafeReadPtr64(gs + 0x00U);
        const uint8_t thrown = SehReadU8(gs + 0x38U);
        const uint8_t prev   = prev_bot_thrown_[i];
        prev_bot_thrown_[i]  = thrown;

        // 边沿 0 -> 1：Bot 刚刚扔出手雷（烟雾入烟雾云表，非烟雾杀伤雷入 ActiveHazardZone 32 槽表）
        if ((smoke_on || hazard_on) && prev == 0U && thrown != 0U && IsValidUserPtr(soldier)) {
            GrenadeInfo gi{};
            if (rt.ReadGrenadeInfo(i, gi)) {
                Vec3 drop_pos{};
                drop_pos.x = rt.SafeReadF32(gs + 0x3CU);
                drop_pos.y = rt.SafeReadF32(gs + 0x40U);
                drop_pos.z = rt.SafeReadF32(gs + 0x44U);
                if (IsFiniteVec3(drop_pos) && (std::fabs(drop_pos.x) > 1e-3f || std::fabs(drop_pos.z) > 1e-3f)) {
                    if (gi.gtype == 5 && smoke_on) {
                        AddSmokeCloudEx(drop_pos,
                                        now_tick,
                                        36U,
                                        540U,
                                        std::max(std::sqrt(smoke_radius_sq_), kSmokeHandRadiusM),
                                        std::max(smoke_y_tol_, 4.2f),
                                        2.5f,
                                        kSmokeExpandTicks,
                                        kSmokeFadeTicks,
                                        0U);
                        ++g_v04_smoke_diag.bot_smoke_clouds_added;
                        if (shared) ++shared->smoke_clouds_added;
                        if (shared && (shared->phase2_flags & kPhase2FlagAssaultAggro) != 0U &&
                            rt.ReadBotClass(i) == 0) {
                            assault_smoke_push_until_[i] = now_tick + 135ULL;
                        }
                    } else if (gi.gtype != 5 && hazard_on) {
                        const HazardKind hk = GTypeToHazardKind(gi.gtype);
                        if (hk != HazardKind::None) {
                            uint64_t dsk = 0ULL;
                            BotSnapshot bsnap{};
                            const int32_t bteam = (rt.ReadBotSnapshot(i, bsnap, dsk) && bsnap.valid) ? bsnap.team : 0;
                            const uint32_t dur = (hk == HazardKind::Impact)
                                                     ? 45U
                                                     : ((hk == HazardKind::Gas) ? 540U : ((hk == HazardKind::Incendiary) ? 450U : 90U));
                            AddHazardZone(drop_pos, HazardDefaultRadius(hk), bteam, i, hk, now_tick, dur);
                        }
                    }
                }
            }
        }

        // Wave 1D + Wave 2C: 开启自研烟雾 (bit4) 或自研杀伤雷 (bit9) 时，彻底跳过原生扔烟加速，防覆写 +0x20 打架
        const bool custom_smoke_on  = (shared != nullptr) &&
                                      ((shared->phase2_flags & (kPhase2FlagCustomSmoke | kPhase2FlagLethalGrenade)) != 0U);
        const bool assault_aggro_on = (shared != nullptr) && ((shared->phase2_flags & kPhase2FlagAssaultAggro) != 0U);
        const int32_t max_active_smokes = assault_aggro_on ? 10 : 8;
        if (!custom_smoke_on && boost_on && active_smokes < max_active_smokes && IsValidUserPtr(soldier)) {
            const int32_t gstate = SehReadI32(gs + 0x18U);
            const int32_t cls = rt.ReadBotClass(i);
            const bool is_assault        = (cls == 0);
            const bool is_primary_smoker = (cls == 0 || (cls == 2 && active_smokes < 8));
            const bool is_medic_smoker   = (cls == 1 && active_smokes < 3); // 医疗缺烟时低频补位
            if (gstate == 0 && (is_primary_smoker || is_medic_smoker) &&
                now_tick >= smoke_yield_until_tick_[i] + 30ULL) {
                uint64_t dummy_skips = 0ULL;
                BotSnapshot snap{};
                if (rt.ReadBotSnapshot(i, snap, dummy_skips) && snap.valid && snap.alive) {
                    const int32_t team = snap.team;
                    const uint64_t team_cd = (assault_aggro_on && is_assault) ? 36ULL : 80ULL;
                    if ((team == 1 || team == 2) && (now_tick >= last_team_boost_tick_[team] + team_cd)) {
                        const uintptr_t sc_base = rt.SafeReadPtr64(base + Abi().rva_sc710_ptr);
                        const uintptr_t cs = IsValidUserPtr(sc_base)
                                             ? (sc_base + static_cast<size_t>(i) * STRIDE_COMBAT_STATE)
                                             : 0ULL;
                        const uint8_t has_tgt = IsValidUserPtr(cs) ? SehReadU8(cs + OFF_CS_VISIBLE) : 0U;
                        if (has_tgt) {
                            Vec3 tgt_pos{};
                            tgt_pos.x = rt.SafeReadF32(cs + OFF_CS_BONE_AIM_POS);
                            tgt_pos.y = rt.SafeReadF32(cs + OFF_CS_BONE_AIM_POS + 4U);
                            tgt_pos.z = rt.SafeReadF32(cs + OFF_CS_BONE_AIM_POS + 8U);
                            const float d = Dist2D(snap.pos, tgt_pos);
                            if (d >= 14.5f && d <= 39.5f) {
                                int32_t ammo = 0;
                                if (QueryBotSmokeGrenade(rt, soldier, i, ammo) && ammo > 0) {
                                    uint64_t& next_tick  = *reinterpret_cast<uint64_t*>(gs + 0x20U);
                                    uint32_t& rounds     = *reinterpret_cast<uint32_t*>(cs + OFF_CS_CONTACT_ROUNDS);
                                    float&    csec       = *reinterpret_cast<float*>(cs + OFF_CS_CONTACT_SEC);
                                    if (next_tick > now_tick) next_tick = now_tick;
                                    if (rounds == 0U) rounds = 1U;
                                    if (csec < 0.90f) csec = 0.90f;
                                    // 短暂让出 3 帧 (0.10s) 开火权，确保原生 0x18011D285 (fire==0) 门控顺利放行
                                    smoke_yield_until_tick_[i]  = now_tick + 3ULL;
                                    last_team_boost_tick_[team] = now_tick;
                                    if (shared) ++shared->smoke_throws_boosted;
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // 2. Wave 2C 修复：弃用已失效的 OFF_BF1_LOCAL_PLAYER_MGR，改由 CandidateArray (0x180B80CA0) 定位非 Bot 人类玩家，
    //    同时恢复人类狙击手身份缓存 + 人类 Slot 6 烟雾与杀伤雷扣弹监测（每 3 帧 / ~100ms 轮询，全 SafeReadPtr64 护栏）
    if (now_tick < last_human_poll_tick_ + 3ULL) return;
    last_human_poll_tick_ = now_tick;

    const uintptr_t bf1_base = rt.GetBf1ExeBase();
    if (!IsValidUserPtr(bf1_base)) return;

    auto clear_human_slot_tracking = [&]() noexcept {
        prev_human_soldier_     = 0ULL;
        prev_human_active_wf_   = 0ULL;
        prev_human_weapon_      = 0ULL;
        prev_human_ammo_        = -1;
        cached_human_is_sniper_ = false;
        has_valid_human_ori_    = false;
        for (int s = 0; s < 8; ++s) {
            prev_human_slots_[s] = HumanWeaponSlotState{};
        }
    };

    const uint32_t raw_ecnt = IsValidUserPtr(base + Abi().rva_candidate_count)
                                  ? *reinterpret_cast<const uint32_t*>(base + Abi().rva_candidate_count)
                                  : 0U;
    const int32_t ecnt = static_cast<int32_t>(std::min<uint32_t>(raw_ecnt, 128U));
    if (ecnt <= 0) {
        clear_human_slot_tracking();
        return;
    }

    uintptr_t bot_cps[MAX_BOTS]{};
    const uintptr_t cp_table = base + Abi().rva_client_player_ptrs;
    const int32_t clamped_bots = std::min<int32_t>(bot_cnt, MAX_BOTS);
    for (int32_t b = 0; b < clamped_bots; ++b) {
        bot_cps[b] = rt.SafeReadPtr64(cp_table + static_cast<size_t>(b) * 8U);
    }

    LiveCandidate cands[128]{};
    int32_t valid_cands = 0;
    const uintptr_t cbase = base + Abi().rva_candidate_array;
    for (int32_t c = 0; c < ecnt; ++c) {
        const uintptr_t entry = cbase + static_cast<size_t>(c) * static_cast<size_t>(Abi().candidate_stride);
        const uintptr_t pp    = rt.SafeReadPtr64(entry + 0x00U);
        const uintptr_t sp    = rt.SafeReadPtr64(entry + 0x08U);
        const int32_t   tm    = *reinterpret_cast<const int32_t*>(entry + 0x1CU);
        if (!IsValidUserPtr(pp) || !IsValidUserPtr(sp) || (tm != 1 && tm != 2)) continue;
        Vec3 p{};
        p.x = rt.SafeReadF32(entry + 0x10U);
        p.y = rt.SafeReadF32(entry + 0x14U);
        p.z = rt.SafeReadF32(entry + 0x18U);
        if (!IsFiniteVec3(p)) continue;
        cands[valid_cands++] = LiveCandidate{pp, sp, p, tm};
    }

    // v2.1.0 多真人独立服升级：遍历 CandidateArray 中所有非 Bot 真人（最多 16 人），每人独立跟踪朝向、狙击武器、Slot 2..7 投烟与手雷
    bool any_human_found = false;
    bool primary_updated = false;
    for (int32_t ci = 0; ci < valid_cands; ++ci) {
        const uintptr_t p_local = cands[ci].player;
        bool is_bot = false;
        for (int32_t b = 0; b < clamped_bots; ++b) {
            if (bot_cps[b] == p_local) {
                is_bot = true;
                break;
            }
        }
        if (is_bot) continue;

        const int32_t hslot = GetOrAllocTrackedHuman(p_local, now_tick);
        if (hslot < 0) continue;
        any_human_found = true;

        TrackedHumanState& hst = tracked_humans_[hslot];
        const uintptr_t h_soldier  = cands[ci].soldier;
        const Vec3      h_cand_pos = cands[ci].pos;
        const int32_t   h_team     = cands[ci].team;
        if (!primary_updated) {
            cached_human_player_ = p_local;
        }

        auto clear_one_human = [&]() noexcept {
            hst.soldier       = 0ULL;
            hst.active_wf     = 0ULL;
            hst.is_sniper     = false;
            hst.has_valid_ori = false;
            for (int gs = 0; gs < kTrackedGadgetSlots; ++gs) {
                hst.gadget_slots[gs] = HumanWeaponSlotState{};
            }
            if (!primary_updated) {
                cached_human_is_sniper_ = false;
                primary_updated         = true;
            }
        };

        // 载具/固定火炮/迫击炮乘员隔离：attached != h_soldier 时清空该真人槽位基线并跳过，不影响其他步兵真人
        const uintptr_t attached_ctrl = rt.SafeReadPtr64(p_local + OFF_CP_ATTACHED_CTRL);
        if (IsValidUserPtr(attached_ctrl) && attached_ctrl != h_soldier) {
            clear_one_human();
            continue;
        }

        // 人类朝向实机偏移：soldier+0x5EC yaw (P4: +sin, +cos), +0x5F0 pitch (抬头为正)；含单帧 (0,0) 瞬态抖动防呆
        const float raw_yaw   = rt.SafeReadF32(h_soldier + 0x5ECU);
        const float raw_pitch = rt.SafeReadF32(h_soldier + 0x5F0U);
        if (std::isfinite(raw_yaw) && std::isfinite(raw_pitch) &&
            std::fabs(raw_yaw) <= 6.50f && std::fabs(raw_pitch) <= 1.65f) {
            const bool transient_zero =
                (std::fabs(raw_yaw) < 1e-6f && std::fabs(raw_pitch) < 1e-6f) &&
                hst.has_valid_ori &&
                (std::fabs(hst.last_yaw_5ec) > 0.08f || std::fabs(hst.last_pitch_5f0) > 0.08f);
            if (!transient_zero) {
                hst.last_yaw_5ec   = raw_yaw;
                hst.last_pitch_5f0 = raw_pitch;
                hst.has_valid_ori  = true;
            }
        }

        const uintptr_t wcomp = rt.SafeReadPtr64(h_soldier + OFF_SOLDIER_WEAPONS_COMP);
        if (!IsValidUserPtr(wcomp)) {
            if (!primary_updated) {
                cached_human_is_sniper_ = hst.is_sniper;
                primary_updated         = true;
            }
            continue;
        }

        const bool soldier_changed = (h_soldier != hst.soldier);
        if (soldier_changed) {
            hst.soldier   = h_soldier;
            hst.active_wf = 0ULL;
            hst.is_sniper = false;
            for (int gs = 0; gs < kTrackedGadgetSlots; ++gs) {
                hst.gadget_slots[gs] = HumanWeaponSlotState{};
            }
        }

        // 2a. 人类狙击手身份识别
        uintptr_t active_csw = 0ULL;
        if (RVA_FN_GET_ACTIVE_WEAPON != 0ULL) {
            const uintptr_t fn_active = base + RVA_FN_GET_ACTIVE_WEAPON;
            if (IsValidUserPtr(fn_active)) {
                active_csw = reinterpret_cast<FnGetActiveWep>(fn_active)(h_soldier);
            }
        } else if (rt.SafeReadPtr64(wcomp) == (bf1_base + OFF_BF1_WEAPONS_COMP_VT)) {
            const uintptr_t fn_cur = bf1_base + OFF_BF1_FN_GET_CUR_WEAP;
            if (IsValidUserPtr(fn_cur)) {
                active_csw = reinterpret_cast<FnGetActiveWep>(fn_cur)(wcomp);
            }
        }
        uintptr_t active_cw = 0ULL;
        uintptr_t active_wf = 0ULL;
        if (IsValidUserPtr(active_csw)) {
            active_cw = rt.SafeReadPtr64(active_csw + OFF_CSW_CLIENT_WEAPON);
            if (IsValidUserPtr(active_cw)) {
                active_wf = rt.SafeReadPtr64(active_cw + OFF_CW_WEAPON_FIRING);
            }
        }
        if (IsValidUserPtr(active_wf) && active_wf != hst.active_wf) {
            hst.active_wf = active_wf;
            hst.is_sniper = false;
            if (rt.SafeReadPtr64(active_wf) == (bf1_base + OFF_BF1_WF_VTABLE)) {
                const uintptr_t wfd  = rt.SafeReadPtr64(active_wf + OFF_WF_FIRING_DATA);
                const uintptr_t ffd  = IsValidUserPtr(wfd) ? rt.SafeReadPtr64(wfd + OFF_WFD_FIRING_FUNC_DATA) : 0ULL;
                const uintptr_t ped  = IsValidUserPtr(ffd) ? rt.SafeReadPtr64(ffd + OFF_FFD_PROJ_DATA) : 0ULL;
                char wbuf[128]{};
                if (ResolveHumanWeaponAssetName(rt, bf1_base, active_csw, active_cw, wfd, ped, wbuf, sizeof(wbuf)) &&
                    IsSniperWeaponName(wbuf)) {
                    hst.is_sniper = true;
                }
            }
        }

        if (!primary_updated) {
            cached_human_is_sniper_ = hst.is_sniper;
            prev_human_soldier_     = hst.soldier;
            prev_human_active_wf_   = hst.active_wf;
            has_valid_human_ori_    = hst.has_valid_ori;
            last_human_yaw_5ec_     = hst.last_yaw_5ec;
            last_human_pitch_5f0_   = hst.last_pitch_5f0;
            primary_updated         = true;
        }

        // 2b. 人类 Slot 2..7 全配件与手雷槽扣弹监测
        const uintptr_t vec_begin = rt.SafeReadPtr64(wcomp + OFF_WCOMP_VEC_BEGIN);
        const uintptr_t vec_end   = rt.SafeReadPtr64(wcomp + OFF_WCOMP_VEC_END);
        if (!IsValidUserPtr(vec_begin) || vec_end <= vec_begin) continue;
        const uintptr_t vec_bytes = vec_end - vec_begin;
        if (vec_bytes > 0x200ULL || vec_bytes < (3ULL * 8ULL)) continue;
        const int32_t slot_cnt = std::min<int32_t>(8, static_cast<int32_t>(vec_bytes / 8ULL));

        bool resolved_hpos = false;
        Vec3 hpos          = h_cand_pos;

        for (int32_t s = 2; s < slot_cnt; ++s) {
            HumanWeaponSlotState& st_slot = hst.gadget_slots[s - 2];
            const uintptr_t slot_csw = rt.SafeReadPtr64(vec_begin + static_cast<size_t>(s) * 8ULL);
            if (!IsValidUserPtr(slot_csw)) {
                st_slot = HumanWeaponSlotState{};
                continue;
            }
            const uintptr_t s_cw = rt.SafeReadPtr64(slot_csw + OFF_CSW_CLIENT_WEAPON);
            if (!IsValidUserPtr(s_cw)) {
                st_slot = HumanWeaponSlotState{};
                continue;
            }
            const uintptr_t wf = rt.SafeReadPtr64(s_cw + OFF_CW_WEAPON_FIRING);
            if (!IsValidUserPtr(wf) || rt.SafeReadPtr64(wf) != (bf1_base + OFF_BF1_WF_VTABLE)) {
                st_slot = HumanWeaponSlotState{};
                continue;
            }

            const uint64_t ammo_q = rt.SafeReadPtr64(wf + OFF_WF_CLIP);
            const int32_t  clip   = static_cast<int32_t>(ammo_q & 0xFFFFFFFFULL);
            const int32_t  stock  = static_cast<int32_t>((ammo_q >> 32U) & 0xFFFFFFFFULL);
            if (clip < -1 || clip > 250 || stock < -1 || stock > 250) continue;
            const int64_t total_ammo =
                static_cast<int64_t>(clip > 0 ? clip : 0) + static_cast<int64_t>(stock > 0 ? stock : 0);

            if (soldier_changed || st_slot.wf != wf || st_slot.ammo < 0) {
                st_slot.wf             = wf;
                st_slot.ammo           = total_ammo;
                st_slot.cached_name[0] = '\0';
                st_slot.name_resolved  = false;
                continue;
            }

            if (total_ammo < st_slot.ammo) {
                st_slot.ammo = total_ammo;
                const uintptr_t wfd = rt.SafeReadPtr64(wf + OFF_WF_FIRING_DATA);
                const uintptr_t ffd = IsValidUserPtr(wfd) ? rt.SafeReadPtr64(wfd + OFF_WFD_FIRING_FUNC_DATA) : 0ULL;
                const uintptr_t ped = IsValidUserPtr(ffd) ? rt.SafeReadPtr64(ffd + OFF_FFD_PROJ_DATA) : 0ULL;
                if (!st_slot.name_resolved) {
                    st_slot.name_resolved = true;
                    (void)ResolveHumanWeaponAssetName(
                        rt, bf1_base, slot_csw, s_cw, wfd, ped, st_slot.cached_name, sizeof(st_slot.cached_name));
                }
                if (st_slot.cached_name[0] == '\0') {
                    continue;
                }
                Vec3  init_spd{0.0f, 0.0f, 0.0f};
                float grav = 0.0f;
                if (IsValidUserPtr(ffd)) {
                    init_spd.x = rt.SafeReadF32(ffd + OFF_FFD_INITIAL_SPEED);
                    init_spd.y = rt.SafeReadF32(ffd + OFF_FFD_INITIAL_SPEED + 4U);
                    init_spd.z = rt.SafeReadF32(ffd + OFF_FFD_INITIAL_SPEED + 8U);
                }
                if (IsValidUserPtr(ped)) {
                    grav = rt.SafeReadF32(ped + OFF_PROJ_GRAVITY);
                }
                if (!resolved_hpos) {
                    resolved_hpos = true;
                    const uintptr_t fn_pos = base + Abi().fn_get_soldier_pos;
                    if (IsValidUserPtr(fn_pos)) {
                        Vec3 probed{};
                        if (reinterpret_cast<FnGetSoldierPos>(fn_pos)(h_soldier, &probed) && IsFiniteVec3(probed)) {
                            hpos = probed;
                        }
                    }
                }
                ProcessHumanSlotAmmoDrop(const_cast<LiveBf1Runtime*>(&rt),
                                         hpos,
                                         hst.last_yaw_5ec,
                                         hst.last_pitch_5f0,
                                         hst.has_valid_ori,
                                         s,
                                         h_team,
                                         st_slot.cached_name,
                                         init_spd,
                                         grav,
                                         h_soldier,
                                         now_tick,
                                         shared);
            } else {
                st_slot.ammo = total_ammo;
            }
        }
    }

    // 清理长期离场 (>30s = 900 ticks) 的离线真人槽位，防联机人员进出后指针复用误判
    for (int32_t i = 0; i < kMaxTrackedHumans; ++i) {
        if (tracked_humans_[i].player != 0ULL &&
            now_tick > tracked_humans_[i].last_seen_tick + 900ULL) {
            if (cached_human_player_ == tracked_humans_[i].player) {
                cached_human_player_    = 0ULL;
                cached_human_is_sniper_ = false;
            }
            tracked_humans_[i] = TrackedHumanState{};
        }
    }
    if (!any_human_found) {
        clear_human_slot_tracking();
    }
}

void TargetingAggroSystem::PushDamageLockFree(
    int32_t shooter_idx,
    int32_t victim_idx,
    uintptr_t victim_soldier,
    float damage,
    uint64_t now_tick) noexcept {
    if (damage <= 0.5f || !std::isfinite(damage)) return;
    if (victim_idx >= MAX_BOTS) return;
    if (victim_idx < 0 && !IsValidUserPtr(victim_soldier)) return;
    if (victim_idx >= 0 && shooter_idx == victim_idx) return;
    const uint32_t idx = dmg_write_idx_.fetch_add(1U, std::memory_order_acq_rel) & (kDamageRingSize - 1U);
    DamageRingSlot& slot = dmg_ring_[idx];
    // 若槽位尚未被消费则覆盖（丢弃最旧一条，绝不阻塞游戏线程）
    slot.ready.store(0U, std::memory_order_relaxed);
    slot.shooter_idx    = shooter_idx;
    slot.victim_idx     = victim_idx;
    slot.victim_soldier = victim_soldier;
    slot.damage         = damage;
    slot.tick           = now_tick;
    slot.ready.store(1U, std::memory_order_release);
}

void TargetingAggroSystem::RecordAggroDirect(
    int32_t victim_idx,
    int32_t attacker_idx,
    uintptr_t attacker_player,
    float damage,
    float dist_m,
    uint64_t now_tick,
    bool is_direct) noexcept {
    if (victim_idx < 0 || victim_idx >= MAX_BOTS || attacker_player == 0ULL || damage <= 0.5f) return;

    const float dist_mult = (dist_m <= 15.0f) ? 1.6f : 1.0f;
    const float add_score = damage * 1.5f * dist_mult;

    AggroEntry* slots = aggro_[victim_idx];
    int32_t chosen = -1;
    int32_t oldest = 0;
    uint64_t oldest_tick = UINT64_MAX;

    for (int32_t s = 0; s < kMaxAggroSlots; ++s) {
        if (slots[s].attacker_player == attacker_player) {
            chosen = s;
            break;
        }
        if (slots[s].attacker_player == 0ULL || now_tick > slots[s].last_hit_tick + 150ULL) {
            if (chosen < 0) chosen = s;
        }
        if (slots[s].last_hit_tick < oldest_tick) {
            oldest_tick = slots[s].last_hit_tick;
            oldest = s;
        }
    }
    if (chosen < 0) chosen = oldest;

    AggroEntry& e = slots[chosen];
    if (e.attacker_player != attacker_player || now_tick > e.last_hit_tick + 150ULL) {
        e.attacker_idx    = attacker_idx;
        e.attacker_player = attacker_player;
        e.score           = add_score;
        e.max_single_dmg  = damage;
        e.is_direct       = is_direct ? 1U : 0U;
    } else {
        e.score = std::min(500.0f, e.score + add_score);
        if (damage > e.max_single_dmg) e.max_single_dmg = damage;
        if (is_direct) e.is_direct = 1U;
    }
    e.last_hit_tick = now_tick;
}

void TargetingAggroSystem::DrainDamageOnMainThread(
    const LiveBf1Runtime& rt,
    BrainSharedState* shared,
    uint64_t now_tick,
    DrainedDamageEvent* out_events,
    int32_t max_out_events,
    int32_t* out_event_count) noexcept {
    if (out_event_count) *out_event_count = 0;
    const uintptr_t base = rt.GetBf1BotBase();
    if (!base) return;
    // 每 1 秒衰减一次已有仇恨 (×0.75)，超过 5 秒 (150 ticks) 清空
    if (now_tick >= last_decay_tick_ + 30ULL) {
        last_decay_tick_ = now_tick;
        for (int32_t b = 0; b < MAX_BOTS; ++b) {
            for (int32_t s = 0; s < kMaxAggroSlots; ++s) {
                AggroEntry& e = aggro_[b][s];
                if (e.attacker_player == 0ULL) continue;
                if (now_tick > e.last_hit_tick + 150ULL || e.score < 2.0f) {
                    e = AggroEntry{};
                } else {
                    e.score *= 0.75f;
                }
            }
        }
    }

    const int32_t bot_cnt = rt.GetBotCount();
    const uintptr_t cp_table = base + Abi().rva_client_player_ptrs;
    uint32_t processed = 0U;
    while (processed < 64U) {
        const uint32_t w = dmg_write_idx_.load(std::memory_order_acquire);
        if (dmg_read_idx_ == w) break;
        const uint32_t idx = dmg_read_idx_ & (kDamageRingSize - 1U);
        DamageRingSlot& slot = dmg_ring_[idx];
        if (slot.ready.load(std::memory_order_acquire) == 0U) break;

        const int32_t  shooter_idx    = slot.shooter_idx;
        int32_t        victim_idx     = slot.victim_idx;
        const uintptr_t victim_soldier = slot.victim_soldier;
        const float    dmg            = slot.damage;
        const uint64_t ev_tick        = slot.tick;
        slot.ready.store(0U, std::memory_order_release);
        ++dmg_read_idx_;
        ++processed;

        if (shared) ++shared->aggro_events_received;
        // v0.4 Hook K: 伤害回调仅提供 victim_soldier (r14) 时，在主线程安全反查 victim_idx
        if (victim_idx < 0 && IsValidUserPtr(victim_soldier)) {
            for (int32_t b = 0; b < bot_cnt && b < MAX_BOTS; ++b) {
                const uintptr_t cp = rt.SafeReadPtr64(cp_table + static_cast<size_t>(b) * 8U);
                if (!IsValidUserPtr(cp)) continue;
                if (rt.SafeReadPtr64(cp + OFF_CP_SOLDIER) == victim_soldier) {
                    victim_idx = b;
                    break;
                }
            }
        }
        if (victim_idx < 0 || victim_idx >= bot_cnt || victim_idx >= MAX_BOTS) continue;
        if (shooter_idx == victim_idx) continue;

        const uintptr_t victim_player = rt.SafeReadPtr64(cp_table + static_cast<size_t>(victim_idx) * 8U);
        if (!IsValidUserPtr(victim_player)) continue;

        uint64_t dummy_skips = 0ULL;
        BotSnapshot vsnap{};
        if (!rt.ReadBotSnapshot(victim_idx, vsnap, dummy_skips) || !vsnap.valid) continue;
        const int32_t v_team = vsnap.team;

        // 解析 shooter_player（优先通过 shooter_idx 查 0x180BB1C00；若为人类则扫描存活表挑选距离受害者最近的敌对非 Bot 真人，防多人服把非房主击伤错归房主或被同队房主挡掉）
        uintptr_t shooter_player = 0ULL;
        if (shooter_idx >= 0 && shooter_idx < bot_cnt && shooter_idx < MAX_BOTS) {
            shooter_player = rt.SafeReadPtr64(cp_table + static_cast<size_t>(shooter_idx) * 8U);
        } else {
            const uint32_t ecnt = std::min<uint32_t>(*reinterpret_cast<const uint32_t*>(base + Abi().rva_candidate_count), 255U);
            const uintptr_t cbase = base + Abi().rva_candidate_array;
            float best_hdist = 1e9f;
            for (uint32_t c = 0; c < ecnt; ++c) {
                const uintptr_t entry = cbase + c * static_cast<size_t>(Abi().candidate_stride);
                const uintptr_t ep = rt.SafeReadPtr64(entry);
                const int32_t eteam = *reinterpret_cast<const int32_t*>(entry + 0x1CU);
                if (!IsValidUserPtr(ep) || eteam == v_team || (eteam != 1 && eteam != 2)) continue;
                bool is_bot = false;
                for (int32_t b = 0; b < bot_cnt && b < MAX_BOTS; ++b) {
                    if (rt.SafeReadPtr64(cp_table + static_cast<size_t>(b) * 8U) == ep) {
                        is_bot = true;
                        break;
                    }
                }
                if (is_bot) continue;
                Vec3 epos{};
                epos.x = rt.SafeReadF32(entry + 0x10U);
                epos.y = rt.SafeReadF32(entry + 0x14U);
                epos.z = rt.SafeReadF32(entry + 0x18U);
                const float d = IsFiniteVec3(epos) ? Dist3D(vsnap.pos, epos) : 500.0f;
                if (d < best_hdist) {
                    best_hdist     = d;
                    shooter_player = ep;
                }
            }
            if (!IsValidUserPtr(shooter_player) && IsValidUserPtr(cached_human_player_)) {
                shooter_player = cached_human_player_;
            }
        }
        if (!IsValidUserPtr(shooter_player) || shooter_player == victim_player) continue;

        // 确认敌对且算距离
        const int32_t s_team = static_cast<int32_t>(rt.SafeReadPtr64(shooter_player + OFF_CP_TEAM) & 0xFFFFFFFFULL);
        if (s_team == v_team || (s_team != 1 && s_team != 2)) continue;

        // Wave S2-B1: 登记全局 8s 高危火力点通缉（架枪机枪手/高产狙击手持续打我方时，供全队中远距兵种优先反制）
        RecordGlobalThreat(shooter_player, dmg, ev_tick);

        float dist_m = 25.0f;
        Vec3 spos{};
        bool has_spos = false;
        const uintptr_t s_sol = rt.SafeReadPtr64(shooter_player + OFF_CP_SOLDIER);
        if (IsValidUserPtr(s_sol)) {
            const uintptr_t fn_pos = base + Abi().fn_get_soldier_pos;
            if (IsValidUserPtr(fn_pos)) {
                if (reinterpret_cast<FnGetSoldierPos>(fn_pos)(s_sol, &spos) && IsFiniteVec3(spos)) {
                    dist_m   = Dist3D(vsnap.pos, spos);
                    has_spos = true;
                }
            }
        }
        RecordAggroDirect(victim_idx, shooter_idx, shooter_player, dmg, dist_m, ev_tick);
        if (out_events != nullptr && out_event_count != nullptr && *out_event_count < max_out_events) {
            DrainedDamageEvent& ev = out_events[*out_event_count];
            ev.victim_idx      = victim_idx;
            ev.shooter_idx     = shooter_idx;
            ev.shooter_player  = shooter_player;
            ev.shooter_pos     = spos;
            ev.has_shooter_pos = has_spos;
            ev.damage          = dmg;
            ev.dist_m          = dist_m;
            ev.tick            = ev_tick;
            ++(*out_event_count);
        }

        // 小队遇袭近距目击传播（方案 A：真人开火严格防心电感应，Bot-vs-Bot 保持 v2.1.2 战场推进节奏）：
        // - 真人开火：仅单发 >=50HP 时通知 <=8m 内最多 2 名队友（0.35x 且 is_direct=false），严禁穿透 HumanFocusCap 或背身瞬转
        // - Bot 开火：保持 v2.1.2（>=10HP、<=16m、最多 4 名队友、0.55x、is_direct=true）
        const bool shooter_is_human = IsHumanTarget(shooter_player);
        const float spread_min_dmg  = shooter_is_human ? 50.0f : 10.0f;
        const float spread_max_dist = shooter_is_human ? 8.0f  : 16.0f;
        const int32_t spread_max_n  = shooter_is_human ? 2     : 4;
        const float spread_scale    = shooter_is_human ? 0.35f : 0.55f;
        const bool spread_is_direct = !shooter_is_human;
        if (dmg >= spread_min_dmg) {
            int32_t alerted = 0;
            for (int32_t ally = 0; ally < bot_cnt && ally < MAX_BOTS && alerted < spread_max_n; ++ally) {
                if (ally == victim_idx) continue;
                BotSnapshot asnap{};
                if (!rt.ReadBotSnapshot(ally, asnap, dummy_skips) || !asnap.valid || !asnap.alive) continue;
                if (asnap.team != v_team) continue;
                if (std::fabs(asnap.pos.y - vsnap.pos.y) > 4.0f) continue;
                if (Dist2D(asnap.pos, vsnap.pos) > spread_max_dist) continue;
                const float ally_dist = has_spos ? Dist3D(asnap.pos, spos) : dist_m;
                RecordAggroDirect(ally, shooter_idx, shooter_player, dmg * spread_scale, ally_dist, ev_tick, spread_is_direct);
                ++alerted;
            }
        }
    }
}

bool TargetingAggroSystem::QueryTopAggroAttacker(
    int32_t victim_idx,
    uint64_t now_tick,
    int32_t bot_rank,
    bool engaged_close_front,
    uintptr_t& out_attacker_player,
    int32_t& out_attacker_idx,
    bool* out_is_direct) const noexcept {
    out_attacker_player = 0ULL;
    out_attacker_idx    = -1;
    if (out_is_direct) *out_is_direct = false;
    if (victim_idx < 0 || victim_idx >= MAX_BOTS) return false;

    // 分层防呆门槛：Noob (<=40 级) 转身/反应慢，提高触发门槛防止被单发流弹打断发呆；
    // 正面 <=18m 激烈拼枪时仅在遭重创 (>=30 HP / 累计 >=55) 才切目标。
    float req_single = 15.0f;
    float req_score  = 35.0f;
    if (bot_rank > 0 && bot_rank <= 40) {
        req_single = 22.0f;
        req_score  = 45.0f;
    }
    if (engaged_close_front) {
        req_single = std::max(req_single, 30.0f);
        req_score  = std::max(req_score,  55.0f);
    }

    const AggroEntry* slots = aggro_[victim_idx];
    float best_score = 0.0f;
    for (int32_t s = 0; s < kMaxAggroSlots; ++s) {
        const AggroEntry& e = slots[s];
        if (e.attacker_player == 0ULL) continue;
        if (now_tick > e.last_hit_tick + 150ULL) continue; // 5s 过期
        if (e.max_single_dmg < req_single && e.score < req_score) continue;
        if (e.score > best_score) {
            best_score          = e.score;
            out_attacker_player = e.attacker_player;
            out_attacker_idx    = e.attacker_idx;
            if (out_is_direct) *out_is_direct = (e.is_direct != 0U);
        }
    }
    return out_attacker_player != 0ULL;
}

RefineDecision TargetingAggroSystem::EvaluateRefinePolicy(
    int32_t bot_idx,
    uint32_t flags,
    const Vec3& my_pos,
    float my_yaw,
    int32_t my_team,
    int32_t bot_rank,
    uintptr_t cur_target_player,
    const Vec3& cur_target_pos,
    bool has_cur_target,
    const LiveCandidate* cands,
    int32_t cand_count,
    uint64_t now_tick,
    bool bot_is_sniper,
    float max_class_range,
    bool allow_spotted_smoke,
    const ActiveFlagContext* active_flag) const noexcept {
    RefineDecision dec{};
    if (bot_idx < 0 || bot_idx >= MAX_BOTS || !cands || cand_count <= 0) return dec;
    // S3-0 修复死代码 Bug：严禁钳位 >=75m 导致 assault_cqb_scan (eff_range<=68m) 恒 false 及霰弹 36m 射程被架空！
    const float eff_range = (max_class_range > 10.0f) ? max_class_range : 75.0f;

    const bool smoke_on = (flags & kTargetingFlagSmoke) != 0U;
    const bool aggro_on = (flags & kTargetingFlagAggro) != 0U;
    const bool prio_on  = (flags & kTargetingFlagPrio) != 0U;

    const float cur_dist = has_cur_target ? Dist3D(my_pos, cur_target_pos) : 999.0f;
    (void)allow_spotted_smoke;
    (void)bot_is_sniper;
    // Smoke Batch 1: 废除 14/16/18m 距离硬豁免，统一按三维穿烟弦长 L_eff >= 3.5m (SmokeVis::Occluded) 阻断；
    // 烟内近身 (<3.5m, Silhouette/Clear) 自然保留 CQB 接战，不再出现隔 14m 浓烟仍锁靶集火！
    const Vec3 my_eye_est{my_pos.x, my_pos.y + 1.40f, my_pos.z};
    const Vec3 cur_torso_est{cur_target_pos.x, cur_target_pos.y + 1.05f, cur_target_pos.z};
    const bool cur_in_smoke = (smoke_on && has_cur_target &&
                               ComputeSmokeVisibility(my_eye_est, cur_torso_est, now_tick) == SmokeVis::Occluded);
    auto is_cand_smoke_blocked = [&](const LiveCandidate& c, float /*d*/) noexcept -> bool {
        if (!smoke_on) return false;
        const Vec3 c_torso{c.pos.x, c.pos.y + 1.05f, c.pos.z};
        return ComputeSmokeVisibility(my_eye_est, c_torso, now_tick) == SmokeVis::Occluded;
    };
    // [经验参数: v2.1.3 方案 A 仅对真人目标启用小地图注意力抽样，避免 100% 全队瞬时共享标红（Bot-vs-Bot 保持 v2.1.2 全额响应）；
    //  按 4s 桶 (120t) + Bot/目标确定性哈希防帧间抖动: <=40 级 20%、41..100 级 40%、>100 级 65%]
    auto notices_spotted = [&](uintptr_t cand_player) noexcept -> bool {
        if (!IsHumanTarget(cand_player)) return true;
        const uint64_t bucket = now_tick / 120ULL;
        uint64_t z = (static_cast<uint64_t>(bot_idx + 1) * 0x9E3779B97F4A7C15ULL) ^
                     (static_cast<uint64_t>(cand_player) * 0xBF58476D1CE4E5B9ULL) ^
                     ((bucket + 1ULL) * 0x94D049BB133111EBULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        z = z ^ (z >> 31);
        const uint32_t pct = (bot_rank > 0 && bot_rank <= 40) ? 20U
                           : ((bot_rank > 100) ? 65U : 40U);
        return (z % 100ULL) < pct;
    };
    // 已标记 (Spotted) 可视敌人加权：真人目标需过注意力抽样且温和 0.85x，Bot-vs-Bot 还原 v2.1.2 0.78x
    auto spotted_eff_dist = [&](float d, uint8_t is_spotted, uintptr_t cand_player, float dot) noexcept -> float {
        if (is_spotted == 0U || dot < 0.57f) return d;
        if (!IsHumanTarget(cand_player)) {
            return (d < 12.0f) ? (d * 0.78f) : std::max(12.0f, d * 0.78f);
        }
        if (!notices_spotted(cand_player)) return d;
        return (d < 12.0f) ? (d * 0.85f) : std::max(12.0f, d * 0.85f);
    };

    // ---- 0. 反打粘性维持（1.5s 内防止原版下一帧切回旧目标造成乒乓震荡，不计新切换）----
    if (aggro_on && now_tick < aggro_sticky_until_[bot_idx] && aggro_sticky_player_[bot_idx] != 0ULL) {
        if (!has_cur_target || cur_target_player != aggro_sticky_player_[bot_idx]) {
            if (!has_cur_target || cur_dist > 10.0f || cur_in_smoke) {
                for (int32_t i = 0; i < cand_count; ++i) {
                    const LiveCandidate& c = cands[i];
                    if (c.player != aggro_sticky_player_[bot_idx] || c.team == my_team || (c.team != 1 && c.team != 2) || c.on_foot == 0U) continue;
                    const float d = Dist3D(my_pos, c.pos);
                    if (d >= 0.05f && d <= eff_range && !is_cand_smoke_blocked(c, d)) {
                        dec.action          = RefineAction::AggroSwitch;
                        dec.chosen_cand_idx = i;
                        return dec;
                    }
                    break;
                }
            }
        }
    }

    // ---- 1. 受击高仇恨反打（S2-1: 交火中换靶需新威胁分超当前目标 >=35% 滞回，彻底消除双人夹击 1.5s 左右乒乓）----
    const uint64_t aggro_cd = (bot_rank > 0 && bot_rank <= 40) ? 90ULL : 45ULL; // Noob 3.0s / 常规 1.5s
    if (aggro_on && now_tick >= last_aggro_switch_tick_[bot_idx] + aggro_cd &&
        (!has_cur_target || cur_dist > 10.0f || cur_in_smoke)) {
        const bool engaged_close_front = (has_cur_target && !cur_in_smoke && cur_dist <= 18.0f);
        uintptr_t aggro_player = 0ULL;
        int32_t   aggro_idx    = -1;
        bool      aggro_is_direct = false;
        if (QueryTopAggroAttacker(bot_idx, now_tick, bot_rank, engaged_close_front, aggro_player, aggro_idx, &aggro_is_direct)) {
            if (!has_cur_target || aggro_player != cur_target_player) {
                // S2-1 威胁分 >=35% 滞回门控（<8m 贴脸反打除外）
                bool pass_hysteresis = true;
                if (has_cur_target && !cur_in_smoke && cur_dist >= 8.0f) {
                    float cur_aggro_sc = 0.0f;
                    float new_aggro_sc = 0.0f;
                    for (int32_t s = 0; s < kMaxAggroSlots; ++s) {
                        const AggroEntry& ae = aggro_[bot_idx][s];
                        if (ae.attacker_player == cur_target_player && now_tick <= ae.last_hit_tick + 120ULL) {
                            cur_aggro_sc = std::max(cur_aggro_sc, ae.score);
                        }
                        if (ae.attacker_player == aggro_player) {
                            new_aggro_sc = std::max(new_aggro_sc, ae.score);
                        }
                    }
                    if (cur_aggro_sc > 1.0f && new_aggro_sc < cur_aggro_sc * 1.35f) {
                        pass_hysteresis = false;
                    }
                }
                if (pass_hysteresis) {
                    const float fx_ag = -std::sin(my_yaw);
                    const float fz_ag =  std::cos(my_yaw);
                    for (int32_t i = 0; i < cand_count; ++i) {
                        const LiveCandidate& c = cands[i];
                        if (c.player != aggro_player || c.team == my_team || (c.team != 1 && c.team != 2) || c.on_foot == 0U) continue;
                        const float d = Dist3D(my_pos, c.pos);
                        if (d < 0.05f || d > eff_range) break;
                        // v2.1.3: 非直接受击（队友遇袭传播）禁止 >35m 远距或背身半球 (dot < 0.0f) 瞬转，且受真人集火配额约束
                        if (!aggro_is_direct) {
                            if (d > 35.0f) break;
                            const float d2 = std::max(1e-4f, Dist2D(my_pos, c.pos));
                            const float dot_ag = ((c.pos.x - my_pos.x) / d2) * fx_ag + ((c.pos.z - my_pos.z) / d2) * fz_ag;
                            if (d > 6.0f && dot_ag < 0.0f) break;
                            if (IsHumanTarget(c.player) && d > 15.0f &&
                                !IsHoldingHumanFocusSlot(bot_idx, now_tick, c.player) &&
                                CountActiveHumanFocusBots(now_tick, bot_idx, c.player) >=
                                    ComputeHumanFocusCap(now_tick, c.player)) {
                                break;
                            }
                        }
                        if (is_cand_smoke_blocked(c, d)) break;
                        dec.action          = RefineAction::AggroSwitch;
                        dec.chosen_cand_idx = i;
                        return dec;
                    }
                }
            }
        }
    }

    // ---- 2. 身边急情抢占 + 突击超射程转火射程内近敌（Wave 2A: 修复 cur_dist<=5m 盲区与 <6m 余光）----
    if (prio_on && now_tick >= last_prio_switch_tick_[bot_idx] + 12ULL) {
        const float fx_cp = -std::sin(my_yaw);
        const float fz_cp =  std::cos(my_yaw);
        int32_t best_i = -1;
        const bool cur_out_of_eff = has_cur_target && (cur_dist > std::min(eff_range, 62.0f));
        const bool assault_cqb_scan = (eff_range <= 68.0f) && (!has_cur_target || cur_dist > 28.0f);
        float max_d = 15.0f;
        if (has_cur_target && cur_dist <= 5.0f) {
            // 修复 cur_dist <= 5.0f 盲区：允许新敌 d < 2.5m 且比当前目标近 >=1.5m 时贴脸抢占
            max_d = std::min(2.5f, cur_dist - 1.5f);
        } else if (cur_out_of_eff) {
            max_d = std::min(eff_range, 52.0f);
        } else if (assault_cqb_scan) {
            max_d = has_cur_target ? std::min(std::min(24.0f, eff_range), cur_dist - 6.0f) : std::min(22.0f, eff_range);
        } else if (has_cur_target) {
            max_d = std::min(15.0f, cur_dist - 2.5f);
        }
        float best_eff_d = max_d;
        if (max_d > 0.05f) {
            for (int32_t i = 0; i < cand_count; ++i) {
                const LiveCandidate& c = cands[i];
                if (c.team == my_team || (c.team != 1 && c.team != 2) || c.on_foot == 0U || c.player == cur_target_player) continue;
                if (std::fabs(c.pos.y - my_pos.y) > 6.5f) continue;
                const float d = Dist3D(my_pos, c.pos);
                if (d < 0.05f || d >= max_d) continue;
                const float d2 = std::max(1e-4f, Dist2D(my_pos, c.pos));
                const float dot = ((c.pos.x - my_pos.x) / d2) * fx_cp + ((c.pos.z - my_pos.z) / d2) * fz_cp;
                const bool cand_is_human = IsHumanTarget(c.player);
                if (has_cur_target) {
                    if (cand_is_human) {
                        // [经验参数: 真人绕背保护 <=2.8m 贴身撞背放行; <4.2m 放宽至 98° 余光 (dot>=-0.15); >=4.2m 保持前向 160° (dot>=0.17)]
                        if (d > 2.8f) {
                            const float min_dot = (d < 4.2f) ? -0.15f : 0.17f;
                            if (dot < min_dot) continue;
                        }
                    } else {
                        // Bot-vs-Bot 还原 v2.1.2 近战余光
                        if (d > 4.0f) {
                            const float min_dot = (d < 6.0f) ? -0.25f : 0.17f;
                            if (dot < min_dot) continue;
                        }
                    }
                } else {
                    // 非交火巡逻背后脚步感知：真人 <=3.2m，Bot-vs-Bot 还原 v2.1.2 <=5.5m
                    if (dot < 0.0f && d > (cand_is_human ? 3.2f : 5.5f)) continue;
                }
                const float eff_d = spotted_eff_dist(d, c.is_spotted, c.player, dot);
                if (eff_d >= best_eff_d) continue;
                if (is_cand_smoke_blocked(c, d)) continue;
                best_eff_d = eff_d;
                best_i = i;
            }
        }
        if (best_i >= 0) {
            dec.action          = RefineAction::ClosePrio;
            dec.chosen_cand_idx = best_i;
            return dec;
        }
    }

    // ---- 2b. HD §5.2: 争议/己方旗点内清敌优先权 (FlagDefensePrio, 0 额外射线) ----
    if (prio_on && active_flag != nullptr && active_flag->valid && active_flag->contested_or_friendly &&
        (!has_cur_target || cur_dist > 12.0f) &&
        now_tick >= last_flag_prio_tick_[bot_idx] + 45ULL) {
        const float bot_to_flag = Dist2D(my_pos, active_flag->pos);
        const bool cur_already_in_flag = has_cur_target && (Dist2D(cur_target_pos, active_flag->pos) <= 18.0f);
        if (bot_to_flag <= 32.0f && !cur_already_in_flag) {
            const float fx = -std::sin(my_yaw);
            const float fz =  std::cos(my_yaw);
            const float max_flag_d = std::min(eff_range, 50.0f);
            int32_t best_i = -1;
            float   best_eff_d = max_flag_d + 1.0f;
            for (int32_t i = 0; i < cand_count; ++i) {
                const LiveCandidate& c = cands[i];
                if (c.team == my_team || (c.team != 1 && c.team != 2) || c.on_foot == 0U || c.player == cur_target_player) {
                    continue;
                }
                if (std::fabs(c.pos.y - my_pos.y) > 6.5f) continue;
                if (Dist2D(c.pos, active_flag->pos) > 18.0f) continue;
                const float d = Dist3D(my_pos, c.pos);
                if (d < 0.05f || d > max_flag_d) continue;
                const float d2 = std::max(1e-4f, Dist2D(my_pos, c.pos));
                const float dot = ((c.pos.x - my_pos.x) / d2) * fx + ((c.pos.z - my_pos.z) / d2) * fz;
                // 方案 A：真人取消后向雷达（仅前向或 <=3.2m 贴背触发）；Bot-vs-Bot 还原 v2.1.2 (<=5.0m 贴身)
                const float flag_rear_allow_d = IsHumanTarget(c.player) ? 3.2f : 5.0f;
                if (d > flag_rear_allow_d && dot < 0.0f) continue;
                const float eff_d = spotted_eff_dist(d, c.is_spotted, c.player, dot);
                if (eff_d >= best_eff_d) continue;
                if (is_cand_smoke_blocked(c, d)) continue;
                best_eff_d = eff_d;
                best_i = i;
            }
            if (best_i >= 0) {
                dec.action          = RefineAction::FlagDefensePrio;
                dec.chosen_cand_idx = best_i;
                return dec;
            }
        }
    }

    // ---- 3. 烟雾绕行（当前目标 >10.0m 且在烟后，转火前向视锥内最近未过烟敌人）----
    if (cur_in_smoke) {
        const float fx_sr = -std::sin(my_yaw);
        const float fz_sr =  std::cos(my_yaw);
        int32_t best_i = -1;
        float best_eff_d = eff_range;
        for (int32_t i = 0; i < cand_count; ++i) {
            const LiveCandidate& c = cands[i];
            if (c.team == my_team || (c.team != 1 && c.team != 2) || c.on_foot == 0U || c.player == cur_target_player) continue;
            const float d = Dist3D(my_pos, c.pos);
            if (d < 0.05f || d >= eff_range) continue;
            const float d2 = std::max(1e-4f, Dist2D(my_pos, c.pos));
            const float dot = ((c.pos.x - my_pos.x) / d2) * fx_sr + ((c.pos.z - my_pos.z) / d2) * fz_sr;
            // Wave 2A (专题 A-补充): 补齐前向视锥门控，根除前靶进烟后 180° 瞬锁背身标记目标
            if (d > 5.5f && dot < ((d <= 15.0f) ? 0.34f : 0.57f)) continue;
            const float eff_d = spotted_eff_dist(d, c.is_spotted, c.player, dot);
            if (eff_d >= best_eff_d) continue;
            if (is_cand_smoke_blocked(c, d)) continue;
            best_eff_d = eff_d;
            best_i = i;
        }
        if (best_i >= 0) {
            dec.action          = RefineAction::SmokeReroute;
            dec.chosen_cand_idx = best_i;
            return dec;
        }
    }

    // ---- 4. 周围安全时：反狙/高危瞄准威胁优先 & 狙击手 80..200m 超视距索敌 & 架枪支援优先倾泻标记目标 ----
    constexpr uint32_t kRefineFlagOpsAttacker        = 1U << 24;
    constexpr uint32_t kRefineFlagOpsAttackerSupport = 1U << 25;
    const bool ops_atk_mode    = (flags & kRefineFlagOpsAttacker) != 0U;
    const bool ops_atk_support = (flags & kRefineFlagOpsAttackerSupport) != 0U;
    const bool cur_locked = has_cur_target && (now_tick < target_lock_until_[bot_idx]) && (target_lock_player_[bot_idx] == cur_target_player);
    const bool is_mid_long_counter = (bot_is_sniper || eff_range >= 90.0f);
    const float threat_min_cur_dist = ops_atk_mode ? 18.0f : 20.0f;
    if (prio_on &&
        now_tick >= last_prio_switch_tick_[bot_idx] + 36ULL &&
        now_tick >= last_threat_scan_tick_[bot_idx] + 9ULL &&
        (!has_cur_target || cur_dist > threat_min_cur_dist)) {
        const float fx = -std::sin(my_yaw);
        const float fz =  std::cos(my_yaw);

        // 安全环境检查：若近身存在敌方威胁（常规 20m / 行动攻方严格尊重 <12m 贴脸保命优先），不切去打远距目标
        const float close_danger_r = ops_atk_mode ? 12.0f : 20.0f;
        bool close_danger = false;
        for (int32_t i = 0; i < cand_count; ++i) {
            const LiveCandidate& c = cands[i];
            if (c.team == my_team || (c.team != 1 && c.team != 2)) continue;
            const float d = Dist3D(my_pos, c.pos);
            if (d <= close_danger_r && std::fabs(c.pos.y - my_pos.y) <= 4.0f) {
                if (d <= 10.0f || ops_atk_mode) {
                    close_danger = true;
                    break;
                }
                const float d2 = std::max(1e-4f, Dist2D(my_pos, c.pos));
                const float dot = ((c.pos.x - my_pos.x) / d2) * fx + ((c.pos.z - my_pos.z) / d2) * fz;
                if (dot >= 0.0f) {
                    close_danger = true;
                    break;
                }
            }
        }

        if (!close_danger) {
            auto is_ops_atk_prio_cand = [&](const LiveCandidate& c, float d, float dot_my) noexcept -> bool {
                // 方案 A：真人目标收紧至 60m/±40°+注意力抽样；Bot-vs-Bot 还原 v2.1.2 95m/±55° 攻方推进火力压制
                const bool cand_is_human = IsHumanTarget(c.player);
                const float max_ops_d = cand_is_human ? 60.0f : 95.0f;
                if (!ops_atk_mode || d < 12.0f || d > max_ops_d) return false;
                if (c.is_spotted != 0U &&
                    (cand_is_human ? (notices_spotted(c.player) && dot_my >= 0.766f) : (dot_my >= 0.57f))) {
                    return true;
                }
                if (active_flag != nullptr && active_flag->valid &&
                    Dist2D(c.pos, active_flag->pos) <= 28.0f &&
                    dot_my >= (cand_is_human ? 0.707f : 0.57f)) {
                    return true;
                }
                return false;
            };
            auto calc_tier = [&](const LiveCandidate& c, float d, float dot_my) noexcept -> int32_t {
                const bool cand_is_human = IsHumanTarget(c.player);
                bool aiming_at_me = false;
                if (c.has_fwd != 0U && d > 1.0f) {
                    const float inv_d = 1.0f / d;
                    const float dot_aim =
                        c.fwd.x * ((my_pos.x - c.pos.x) * inv_d) +
                        c.fwd.y * ((my_pos.y - c.pos.y) * inv_d) +
                        c.fwd.z * ((my_pos.z - c.pos.z) * inv_d);
                    if (dot_aim >= 0.965f) { // 对方枪口正对着我 <= 15.2° 锥角
                        aiming_at_me = true;
                    }
                }
                if (c.is_sniper != 0U && aiming_at_me) return 3; // 最高危：正在瞄准我的敌方狙击手
                // Wave S2-B1 (图2/5根治): 正在持续收割/压制我方的致命火力点，收紧至武器有效射程 eff_range 内优先铲除
                if (IsGlobalHighThreat(c.player, now_tick) && d <= eff_range) return 3;
                if (bot_is_sniper && c.is_sniper != 0U) return 2; // 狙击手优先反狙暴露的敌方狙击手
                if (aiming_at_me && d <= std::max(80.0f, eff_range)) return 2; // 中远程正在瞄准我的敌人
                // 行动模式攻方：标红敌人或活跃目标旗 <=28m 圈内守军享高优切靶压制
                if (is_ops_atk_prio_cand(c, d, dot_my)) return 2;
                // 方案 A：无目标时主动锁标红敌人，真人严格收紧+注意力抽样，Bot-vs-Bot 还原 v2.1.2 常规标红集火
                if (!has_cur_target && c.is_spotted != 0U && d >= 12.0f) {
                    if (cand_is_human) {
                        if (notices_spotted(c.player) &&
                            ((bot_is_sniper && dot_my >= 0.82f && d <= std::min(eff_range, 150.0f)) ||
                             (!bot_is_sniper && dot_my >= 0.80f && d <= std::min(eff_range, 58.0f)))) return 2;
                    } else {
                        if ((bot_is_sniper && d <= std::min(eff_range, 200.0f)) ||
                            (!bot_is_sniper && dot_my >= 0.707f && d <= std::min(eff_range, 95.0f))) return 2;
                    }
                }
                // 方案 A：>80m 超视距静默索敌，真人仅狙击手 ±35° 触发，Bot-vs-Bot 还原 v2.1.2 狙击/中远兵种索敌
                if (!has_cur_target && d > 80.0f) {
                    if (cand_is_human) {
                        if (bot_is_sniper && dot_my >= 0.82f && d <= 200.0f) return 1;
                    } else {
                        if (bot_is_sniper && d <= 200.0f) return 1;
                        if (!bot_is_sniper && eff_range >= 90.0f && d <= eff_range) return 1;
                    }
                }
                return 0;
            };

            int32_t cur_tier = 0;
            if (has_cur_target && !cur_in_smoke) {
                for (int32_t i = 0; i < cand_count; ++i) {
                    if (cands[i].player == cur_target_player) {
                        const float cd2 = std::max(1e-4f, Dist2D(my_pos, cands[i].pos));
                        const float cdot = ((cands[i].pos.x - my_pos.x) / cd2) * fx + ((cands[i].pos.z - my_pos.z) / cd2) * fz;
                        cur_tier = calc_tier(cands[i], cur_dist, cdot);
                        break;
                    }
                }
            }

            // Aim Batch C-2 (§3.2 C-2 #1): 若原生刚把 >18m 非受击路人 Bot 指给某真人，而该真人当前 8s 窗口 1..4 集火名额已满，
            // 且前向视锥内存在未过烟的敌方 AI 候选目标，则主动分流至敌方 AI，避免 10 人同时围射任意真人（单挑无其他敌军时绝不致盲）
            if (has_cur_target && !cur_locked && IsHumanTarget(cur_target_player) && cur_dist > 18.0f &&
                !HasRecentDirectAggroFrom(bot_idx, cur_target_player, now_tick) &&
                !IsHoldingHumanFocusSlot(bot_idx, now_tick, cur_target_player) &&
                CountActiveHumanFocusBots(now_tick, bot_idx, cur_target_player) >=
                    ComputeHumanFocusCap(now_tick, cur_target_player)) {
                int32_t divert_i = -1;
                float   divert_d = eff_range;
                for (int32_t i = 0; i < cand_count; ++i) {
                    const LiveCandidate& c = cands[i];
                    if (c.team == my_team || (c.team != 1 && c.team != 2) || c.on_foot == 0U || IsHumanTarget(c.player)) continue;
                    const float d = Dist3D(my_pos, c.pos);
                    if (d < 0.05f || d > eff_range) continue;
                    const float d2 = std::max(1e-4f, Dist2D(my_pos, c.pos));
                    const float dot_my = ((c.pos.x - my_pos.x) / d2) * fx + ((c.pos.z - my_pos.z) / d2) * fz;
                    if (dot_my < ((d <= 15.0f) ? 0.34f : 0.57f)) continue;
                    if (is_cand_smoke_blocked(c, d)) continue;
                    const float eff_d = spotted_eff_dist(d, c.is_spotted, c.player, dot_my);
                    if (eff_d < divert_d) {
                        divert_d = eff_d;
                        divert_i = i;
                    }
                }
                if (divert_i >= 0) {
                    dec.action          = RefineAction::HighThreatPrio;
                    dec.chosen_cand_idx = divert_i;
                    return dec;
                }
            }

            // 若当前已锁目标：普通目标不允许切换，仅当目标为 tier==3 全局高危火力点（且当前目标非高危）时允许医疗/侦察破锁反制；
            // 行动模式攻方当当前目标仅为普通未标记非旗圈目标 (cur_tier==0) 时，允许在无受击粘性且满切换冷却前提下破锁切向 <=95m 标记/旗圈目标。
            const bool allow_break_lock_for_t3  = is_mid_long_counter && (cur_tier < 3) && (now_tick >= aggro_sticky_until_[bot_idx]);
            const bool allow_break_lock_for_ops = ops_atk_mode && (cur_tier == 0) && (now_tick >= aggro_sticky_until_[bot_idx]);
            if (!cur_locked || allow_break_lock_for_t3 || allow_break_lock_for_ops) {
                const float max_scan_dist = bot_is_sniper ? 200.0f : eff_range;
                int32_t best_i    = -1;
                int32_t best_tier = cur_tier; // 必须严格高于当前目标威胁等级才切目标
                float   best_d    = max_scan_dist + 1.0f;
                for (int32_t i = 0; i < cand_count; ++i) {
                    const LiveCandidate& c = cands[i];
                    if (c.team == my_team || (c.team != 1 && c.team != 2) || c.on_foot == 0U || c.player == cur_target_player) continue;
                    const float d = Dist3D(my_pos, c.pos);
                    if (d < 0.05f || d > max_scan_dist) continue;
                    if (IsHumanTarget(c.player) && d > 15.0f &&
                        !HasRecentDirectAggroFrom(bot_idx, c.player, now_tick) &&
                        !IsHoldingHumanFocusSlot(bot_idx, now_tick, c.player)) {
                        const int32_t raw_hcap = ComputeHumanFocusCap(now_tick, c.player);
                        // [经验参数: 非全局通缉真人 >45m 被动拉锁并发上限封顶 <=2 人，避免刚出生/远距标红即遭多人同时预瞄;
                        //  边界失效场景: 玩家未满 180 伤通缉前在 45m 外连续点射时最多 2 名未挨打敌军主动转火，直接挨打者不受限]
                        const int32_t eff_hcap =
                            (d > 45.0f && !IsGlobalHighThreat(c.player, now_tick))
                                ? std::min(raw_hcap, 2)
                                : raw_hcap;
                        if (CountActiveHumanFocusBots(now_tick, bot_idx, c.player) >= eff_hcap) {
                            continue;
                        }
                    }
                    const float d2 = std::max(1e-4f, Dist2D(my_pos, c.pos));
                    const float dot_my = ((c.pos.x - my_pos.x) / d2) * fx + ((c.pos.z - my_pos.z) / d2) * fz;
                    // Wave 2A (专题 A-补充): HighThreatPrio 非受击主动切靶收紧至 <=15m ±70° (0.34f), >15m ±55° (0.57f)
                    const float min_dot_my = (d <= 15.0f) ? 0.34f : 0.57f;
                    if (dot_my < min_dot_my) continue;
                    if (is_cand_smoke_blocked(c, d)) continue;
                    const int32_t tier = calc_tier(c, d, dot_my);
                    if (tier <= cur_tier) continue;
                    const bool ops_atk_switch_ok = (cur_tier == 0) && is_ops_atk_prio_cand(c, d, dot_my) &&
                                                   (ops_atk_support || ops_atk_mode);
                    if (cur_locked && tier < 3 && !ops_atk_switch_ok) continue;
                    if (has_cur_target && cur_dist < 120.0f && tier < 3 && !ops_atk_switch_ok) continue;
                    const float eff_d = spotted_eff_dist(d, c.is_spotted, c.player, dot_my);
                    if (tier > best_tier || (tier == best_tier && eff_d < best_d)) {
                        best_tier = tier;
                        best_d    = eff_d;
                        best_i    = i;
                    }
                }
                if (best_i >= 0) {
                    if (bot_idx >= 0 && bot_idx < MAX_BOTS && IsHumanTarget(cands[best_i].player)) {
                        human_focus_grant_until_[bot_idx]  = now_tick + 60ULL;
                        human_focus_grant_target_[bot_idx] = cands[best_i].player;
                    }
                    dec.action          = RefineAction::HighThreatPrio;
                    dec.chosen_cand_idx = best_i;
                    return dec;
                }
            }
        }
    }

    return dec;
}

PeekScanResult TargetingAggroSystem::RunDoorwayPeekScan(
    int32_t bot_idx,
    IBf1Runtime& rt,
    const Vec3& my_pos,
    float my_yaw,
    int32_t my_team,
    uintptr_t my_soldier,
    uintptr_t cur_target_player,
    bool has_valid_cur,
    float cur_dist,
    const LiveCandidate* cands,
    const float* cand_p2_y,
    int32_t cand_count,
    uint64_t now_tick,
    uint32_t targeting_flags) noexcept {
    PeekScanResult res{};
    if (bot_idx < 0 || bot_idx >= MAX_BOTS || !cands || cand_count <= 0 || !IsFiniteVec3(my_pos)) {
        return res;
    }
    if (has_valid_cur && cur_dist <= 22.0f) {
        return res;
    }
    if (last_peek_scan_tick_[bot_idx] != 0ULL && now_tick >= last_peek_scan_tick_[bot_idx]) {
        const uint64_t dt_peek = now_tick - last_peek_scan_tick_[bot_idx];
        // 63 Bot 五路分帧错峰（6Hz）：首次立即扫描，后续满 5 tick 且命中错峰槽，压平单帧射线尖峰保 1% Low 帧
        if (dt_peek < 5ULL || (dt_peek < 10ULL && ((now_tick + static_cast<uint64_t>(bot_idx)) % 5ULL) != 0ULL)) {
            return res;
        }
    }
    if (rt.IsRaycastBudgetExhausted() != 0U || rt.GetBotRaycastBudget(bot_idx) < 2U) {
        return res;
    }

    const float fx = -std::sin(my_yaw);
    const float fz =  std::cos(my_yaw);
    const bool smoke_on = (targeting_flags & kTargetingFlagSmoke) != 0U;
    const Vec3 my_eye_peek{my_pos.x, my_pos.y + 1.40f, my_pos.z};

    int32_t top_idx[3]   = {-1, -1, -1};
    float   top_score[3] = {1e9f, 1e9f, 1e9f};
    float   top_dist[3]  = {999.0f, 999.0f, 999.0f};
    int32_t top_cnt      = 0;

    for (int32_t i = 0; i < cand_count; ++i) {
        const LiveCandidate& c = cands[i];
        if (c.team == my_team || (c.team != 1 && c.team != 2)) continue;
        if (c.on_foot == 0U) continue;
        if (has_valid_cur && c.player == cur_target_player) continue;
        if (std::fabs(c.pos.y - my_pos.y) > 12.0f) continue;

        const float d = Dist3D(my_pos, c.pos);
        const bool cand_is_human = IsHumanTarget(c.player);
        // 方案 A：真人 DoorwayPeek 上限 34m，Bot-vs-Bot 还原 v2.1.2 48m 窗口对枪距离
        const float max_peek_d = cand_is_human ? 34.0f : 48.0f;
        if (d < 1.0f || d > max_peek_d) continue;
        if (cand_is_human && d > 15.0f &&
            !HasRecentDirectAggroFrom(bot_idx, c.player, now_tick) &&
            !IsHoldingHumanFocusSlot(bot_idx, now_tick, c.player) &&
            CountActiveHumanFocusBots(now_tick, bot_idx, c.player) >= ComputeHumanFocusCap(now_tick, c.player)) {
            continue;
        }

        // [经验参数: <=12m 前向 180° (dot>=0), 12..20m 收窄至 120° (dot>=0.50), >20m 收窄至 ±45° (dot>=0.707); 边界失效场景: 超宽视角斜侧探头者需等 Bot 转头]
        const float d2 = std::max(1e-4f, Dist2D(my_pos, c.pos));
        const float dot = ((c.pos.x - my_pos.x) / d2) * fx + ((c.pos.z - my_pos.z) / d2) * fz;
        const float min_dot = (d <= 12.0f) ? 0.0f : ((d <= 20.0f) ? 0.50f : 0.707f);
        if (dot < min_dot) continue;

        // V4 修复：彻底移除 d>16m 与 c.is_spotted==0U 穿烟后门，任何 SmokeVis::Occluded 浓烟目标严禁打 Havok 探头射线
        if (smoke_on) {
            const float torso_y = (cand_p2_y != nullptr && std::isfinite(cand_p2_y[i]))
                                      ? (cand_p2_y[i] - 0.35f)
                                      : (c.pos.y + 1.05f);
            if (ComputeSmokeVisibility(
                    my_eye_peek, Vec3{c.pos.x, torso_y, c.pos.z}, now_tick, &rt, bot_idx, my_soldier, c.soldier) ==
                SmokeVis::Occluded) {
                continue;
            }
        }

        bool aiming_at_me = false;
        // P0-5: bf1_runtime_live.cpp:453 已实锤 soldier+0x60 为 64 位指针而非前向向量；
        // 清理此处无效 SafeReadF32(c.soldier + OFF_SOLDIER_FWD)，仅消费上游或单测注入的 c.fwd/c.has_fwd
        if (c.has_fwd != 0U && d > 1.0f) {
            const float inv_d = 1.0f / d;
            const float dot_aim =
                c.fwd.x * ((my_pos.x - c.pos.x) * inv_d) +
                c.fwd.y * ((my_pos.y - c.pos.y) * inv_d) +
                c.fwd.z * ((my_pos.z - c.pos.z) * inv_d);
            if (dot_aim >= 0.94f) {
                aiming_at_me = true;
            }
        }
        const bool is_prev_peek = (peek_sticky_player_[bot_idx] != 0ULL && c.player == peek_sticky_player_[bot_idx]);
        // 方案 A：真人取消已标记 -6.5m 探头插队霸权；Bot-vs-Bot 还原 v2.1.2 门洞集火
        const float spotted_bonus = (!cand_is_human && c.is_spotted != 0U) ? 6.5f : 0.0f;
        const float score = d - (dot * 4.0f) - spotted_bonus -
                            (aiming_at_me ? 8.0f : 0.0f) - (is_prev_peek ? 4.0f : 0.0f);

        int32_t ins = -1;
        if (top_cnt < 3) {
            ins = top_cnt++;
        } else if (score < top_score[2]) {
            ins = 2;
        }
        if (ins >= 0) {
            top_idx[ins]   = i;
            top_score[ins] = score;
            top_dist[ins]  = d;
            // 插入排序维持 top_score[0] <= [1] <= [2]
            while (ins > 0 && top_score[ins] < top_score[ins - 1]) {
                std::swap(top_idx[ins], top_idx[ins - 1]);
                std::swap(top_score[ins], top_score[ins - 1]);
                std::swap(top_dist[ins], top_dist[ins - 1]);
                --ins;
            }
        }
    }

    last_peek_scan_tick_[bot_idx] = now_tick;
    if (top_cnt <= 0) {
        if (now_tick >= peek_sticky_until_[bot_idx]) {
            peek_sticky_player_[bot_idx] = 0ULL;
            peek_sticky_until_[bot_idx]  = 0ULL;
        }
        return res;
    }

    constexpr int32_t kMaxRays = 4;
    const int32_t self_pose_pk = rt.ReadBotPose(bot_idx);
    const float self_eye_h_pk = (self_pose_pk == 2) ? 0.42f : ((self_pose_pk == 1) ? 1.00f : 1.45f);
    const Vec3 eye_start{my_pos.x, my_pos.y + self_eye_h_pk, my_pos.z};

    for (int32_t r = 0; r < top_cnt && res.rays_used < kMaxRays; ++r) {
        if (rt.IsRaycastBudgetExhausted() != 0U || rt.GetBotRaycastBudget(bot_idx) == 0U) break;
        const int32_t ci = top_idx[r];
        const LiveCandidate& c = cands[ci];
        const float p2y = (cand_p2_y != nullptr && std::isfinite(cand_p2_y[ci])) ? cand_p2_y[ci] : (c.pos.y + 1.60f);

        // 1) 头顶中心点 P2（优先越过窗台/沙袋/矮墙）
        const Vec3 head_pt{c.pos.x, p2y, c.pos.z};
        ++res.rays_used;
        ++ray_calls_window_;
        if (rt.BotRaycastClear(bot_idx, eye_start, head_pt, my_soldier, c.soldier) != 0U) {
            res.found    = true;
            res.cand_idx = ci;
            res.aim_pt   = head_pt;
            break;
        }
        if (res.rays_used >= kMaxRays || rt.IsRaycastBudgetExhausted() != 0U || rt.GetBotRaycastBudget(bot_idx) == 0U) break;

        // 2) HG 窄窗/射击窗中心眼高点 (p2y - 0.18m)：避开上窗框/门楣，直穿窗口面门
        const float eye_y = std::max(c.pos.y + 0.45f, p2y - 0.18f);
        const Vec3 eye_pt{c.pos.x, eye_y, c.pos.z};
        ++res.rays_used;
        ++ray_calls_window_;
        if (rt.BotRaycastClear(bot_idx, eye_start, eye_pt, my_soldier, c.soldier) != 0U) {
            res.found    = true;
            res.cand_idx = ci;
            res.aim_pt   = eye_pt;
            break;
        }
        // 3) 方案 A：对真人目标严禁侧向肩探针（防止玩家主视角未过墙前提前偷跑反应倒计时）；
        //    对 Bot-vs-Bot 目标还原 v2.1.2 侧肩门洞探针，保持室内窄门交火活跃度
        if (!IsHumanTarget(c.player) && res.rays_used < kMaxRays &&
            rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) > 0U) {
            const float ldx = c.pos.x - my_pos.x;
            const float ldz = c.pos.z - my_pos.z;
            const float llen = std::hypot(ldx, ldz);
            if (llen > 1.0f) {
                const float px = -ldz / llen;
                const float pz =  ldx / llen;
                const float lat_offsets[2] = {0.18f, -0.18f};
                bool lat_hit = false;
                for (int k = 0; k < 2 && res.rays_used < kMaxRays; ++k) {
                    if (rt.IsRaycastBudgetExhausted() != 0U || rt.GetBotRaycastBudget(bot_idx) == 0U) break;
                    const Vec3 lat_pt{c.pos.x + px * lat_offsets[k], eye_y, c.pos.z + pz * lat_offsets[k]};
                    ++res.rays_used;
                    ++ray_calls_window_;
                    if (rt.BotRaycastClear(bot_idx, eye_start, lat_pt, my_soldier, c.soldier) != 0U) {
                        res.found    = true;
                        res.cand_idx = ci;
                        res.aim_pt   = lat_pt;
                        lat_hit      = true;
                        break;
                    }
                }
                if (lat_hit) break;
            }
        }
    }

    if (res.found) {
        peek_sticky_player_[bot_idx] = cands[res.cand_idx].player;
        // 方案 A：真人探头粘性 10t (0.33s)，Bot-vs-Bot 还原 v2.1.2 18t (0.60s)
        peek_sticky_until_[bot_idx]  = now_tick + (IsHumanTarget(cands[res.cand_idx].player) ? 10ULL : 18ULL);
        peek_sticky_aim_[bot_idx]    = res.aim_pt;
    } else {
        // 敌人已缩回墙后：立即释放粘性，<=0.13s 丢视绝不锁墙
        peek_sticky_player_[bot_idx] = 0ULL;
        peek_sticky_until_[bot_idx]  = 0ULL;
    }
    return res;
}

void TargetingAggroSystem::RefineTargetLive(
    LiveBf1Runtime& rt,
    BrainSharedState* shared,
    int32_t bot_idx,
    uintptr_t combat_state_ptr,
    const Vec3& my_pos,
    int32_t my_team,
    uint64_t now_tick,
    const ActiveFlagContext* active_flag) noexcept {
    const uintptr_t base = rt.GetBf1BotBase();
    if (!base || !shared || shared->enable == 0U || bot_idx < 0 || bot_idx >= MAX_BOTS) return;
    if (!IsValidUserPtr(combat_state_ptr) || !IsFiniteVec3(my_pos)) return;
    const uint32_t flags = shared->targeting_flags;
    if ((flags & (kTargetingFlagSmoke | kTargetingFlagAggro | kTargetingFlagPrio)) == 0U) return;

    // CPU 优化：同帧 63 个 Bot 共享一份 CandidateArray + 朝向 + 狙击手标志快照（每帧只读 1 次，消除 63x 重复 SEH 与 O(N^2)）
    if (frame_cache_tick_ != now_tick) {
        frame_cache_tick_ = now_tick;
        frame_valid_cnt_  = 0;
        constexpr uint32_t kMaxRefineCands = static_cast<uint32_t>(kMaxRefineCandidates);
        const uint32_t raw_cnt = SehReadU32(base + Abi().rva_candidate_count);
        const int32_t ecnt = static_cast<int32_t>(std::min<uint32_t>(raw_cnt, kMaxRefineCands));
        if (ecnt > 0) {
            const int32_t bot_cnt = std::min<int32_t>(rt.GetBotCount(), MAX_BOTS);
            uintptr_t bot_cps[MAX_BOTS]{};
            uint8_t   bot_is_snp[MAX_BOTS]{};
            const uintptr_t cp_table = base + Abi().rva_client_player_ptrs;
            for (int32_t b = 0; b < bot_cnt; ++b) {
                bot_cps[b]    = rt.SafeReadPtr64(cp_table + static_cast<size_t>(b) * 8U);
                bot_is_snp[b] = (rt.ReadBotClass(b) == 3 || rt.ReadSniperFlag(b) != 0U) ? 1U : 0U;
            }

            const uintptr_t cbase = base + Abi().rva_candidate_array;
            for (int32_t i = 0; i < ecnt; ++i) {
                const uintptr_t entry = cbase + static_cast<size_t>(i) * static_cast<size_t>(Abi().candidate_stride);
                const uintptr_t pp    = rt.SafeReadPtr64(entry + 0x00U);
                const uintptr_t sp    = rt.SafeReadPtr64(entry + 0x08U);
                const int32_t   tm    = SehReadI32(entry + 0x1CU);
                if (!IsValidUserPtr(pp) || !IsValidUserPtr(sp) || (tm != 1 && tm != 2)) continue;
                Vec3 p{};
                p.x = rt.SafeReadF32(entry + 0x10U);
                p.y = rt.SafeReadF32(entry + 0x14U);
                p.z = rt.SafeReadF32(entry + 0x18U);
                if (!IsFiniteVec3(p)) continue;
                const uint8_t on_foot = SehReadU8(entry + 0x20U);
                const float raw_p1y = rt.SafeReadF32(entry + 0x28U);
                const float raw_p2y = rt.SafeReadF32(entry + 0x34U);
                // 修复趴地目标骨骼被丢弃抬回站立高度的致命 Bug：趴地躯干/头部低至 +0.12m..+0.48m
                const float p1y = (std::isfinite(raw_p1y) && raw_p1y >= p.y + 0.10f && raw_p1y <= p.y + 2.0f) ? raw_p1y : (p.y + 1.25f);
                const float p2y = (std::isfinite(raw_p2y) && raw_p2y >= p.y + 0.20f && raw_p2y <= p.y + 2.1f) ? raw_p2y : (p.y + 1.60f);
                frame_p1_y_[frame_valid_cnt_] = p1y;
                frame_p2_y_[frame_valid_cnt_] = p2y;
                LiveCandidate lc{pp, sp, p, tm};
                lc.on_foot = (on_foot != 0U) ? 1U : 0U;
                // P0-5: 清除对无效指针偏移 OFF_SOLDIER_FWD (+0x60) 的 3x SafeReadF32 + sqrt 乱读
                if (IsHumanTarget(pp)) {
                    lc.is_sniper = IsHumanPlayerSniper(pp) ? 1U : 0U;
                } else {
                    for (int32_t b = 0; b < bot_cnt; ++b) {
                        if (bot_cps[b] == pp) {
                            lc.is_sniper = bot_is_snp[b];
                            break;
                        }
                    }
                }
                // Wave S2-B2: 始终填充全帧共享的 is_spotted（63 Bot 共享 1 次读取，支撑透烟与被标记目标短程追击）
                if ((flags & (kTargetingFlagSmoke | kTargetingFlagPrio)) != 0U && rt.IsSoldierSpotted(sp)) {
                    lc.is_spotted = 1U;
                }
                frame_cands_[frame_valid_cnt_++] = lc;
            }
        }
    }
    if (frame_valid_cnt_ <= 0) return;

    const uintptr_t eis = base + Abi().rva_entry_input_array + static_cast<size_t>(bot_idx) * STRIDE_ENTRY_INPUT;
    const float my_yaw = rt.SafeReadF32(eis + OFF_ENTRY_YAW_VAL);

    const uintptr_t my_cp = rt.SafeReadPtr64(base + Abi().rva_client_player_ptrs + static_cast<size_t>(bot_idx) * 8U);
    const uintptr_t my_soldier = IsValidUserPtr(my_cp) ? rt.SafeReadPtr64(my_cp + OFF_CP_SOLDIER) : 0ULL;

    RefineTargetWithCandidates(
        rt, shared, bot_idx, combat_state_ptr, my_pos, my_yaw, my_team, my_soldier,
        frame_cands_, frame_p1_y_, frame_p2_y_, frame_valid_cnt_, now_tick, active_flag);
}

void TargetingAggroSystem::RefineTargetWithCandidates(
    IBf1Runtime& rt,
    BrainSharedState* shared,
    int32_t bot_idx,
    uintptr_t combat_state_ptr,
    const Vec3& my_pos,
    float my_yaw,
    int32_t my_team,
    uintptr_t my_soldier,
    LiveCandidate* cands,
    const float* cand_p1_y,
    const float* cand_p2_y,
    int32_t valid_cnt,
    uint64_t now_tick,
    const ActiveFlagContext* active_flag) noexcept {
    if (!shared || shared->enable == 0U || bot_idx < 0 || bot_idx >= MAX_BOTS) return;
    if (!IsValidUserPtr(combat_state_ptr) || !IsFiniteVec3(my_pos)) return;
    if (!cands || !cand_p1_y || !cand_p2_y || valid_cnt <= 0) return;
    const uint32_t flags = shared->targeting_flags;
    if ((flags & (kTargetingFlagSmoke | kTargetingFlagAggro | kTargetingFlagPrio)) == 0U) return;
    if (valid_cnt > kMaxRefineCandidates) valid_cnt = kMaxRefineCandidates;

    uintptr_t cur_pp   = rt.SafeReadPtr64(combat_state_ptr + OFF_CS_TARGET_PLAYER);
    uintptr_t cur_sol  = rt.SafeReadPtr64(combat_state_ptr + OFF_CS_TARGET_SOLDIER);
    uint8_t   has_tgt  = SehReadU8(combat_state_ptr + OFF_CS_VISIBLE);
    Vec3 cur_pos{};
    cur_pos.x = rt.SafeReadF32(combat_state_ptr + OFF_CS_LAST_KNOWN_POS);
    cur_pos.y = rt.SafeReadF32(combat_state_ptr + OFF_CS_LAST_KNOWN_POS + 4U);
    cur_pos.z = rt.SafeReadF32(combat_state_ptr + OFF_CS_LAST_KNOWN_POS + 8U);
    bool has_valid_cur = (has_tgt != 0U && IsValidUserPtr(cur_pp) && IsFiniteVec3(cur_pos));

    // Stage 2 (S2-3): 原生已写 SC710 目标复核 — 仅当目标是封闭重甲载具乘员且当前手持普通轻武器时清空 SC710；
    // 若手持反坦武器 (slot>=2 / Tankgewehr / K弹) 则 100% 放行！原生 ArmorResponse 独立扫载具表不受清空 SC710 影响。
    if (has_valid_cur &&
        IsEnclosedArmorOccupant(rt, cur_pp, cur_sol) &&
        !IsHoldingAntiArmorWeapon(rt, bot_idx)) {
        (void)SehClearCombatStateTarget(combat_state_ptr);
        cur_pp        = 0ULL;
        cur_sol       = 0ULL;
        has_tgt       = 0U;
        has_valid_cur = false;
    }

    // v2.1.3 方案 A：仅对真人目标反制原生 misaka 220° 宽视锥背后盲区锁敌（>6m dot<0）与 >55m 超额被动围射；
    // Bot-vs-Bot 保持 v2.1.2 原生接战，确保战场整体推进与胜负平衡零回归
    if (has_valid_cur && std::isfinite(my_yaw) && IsHumanTarget(cur_pp)) {
        const bool already_locked_same =
            (target_lock_player_[bot_idx] == cur_pp && now_tick < target_lock_until_[bot_idx]);
        const bool direct_hit_same = HasRecentDirectAggroFrom(bot_idx, cur_pp, now_tick);
        if (!already_locked_same && !direct_hit_same) {
            const float nat_d3 = Dist3D(my_pos, cur_pos);
            const float nat_d2 = Dist2D(my_pos, cur_pos);
            bool clear_unfair_native = false;
            // [经验参数: >6.0m 背后半球 (dot<0) 剥离原生 220° 视锥对真人绕后秒锁; 边界失效场景: 贴身 <=6m 背后脚步仍可察觉]
            if (nat_d3 > 6.0f && nat_d2 > 0.5f) {
                const float fx_n = -std::sin(my_yaw);
                const float fz_n =  std::cos(my_yaw);
                const float dot_n = ((cur_pos.x - my_pos.x) / nat_d2) * fx_n +
                                    ((cur_pos.z - my_pos.z) / nat_d2) * fz_n;
                if (dot_n < 0.0f) {
                    clear_unfair_native = true;
                }
            }
            // [经验参数: 仅 >55m 超远距非通缉真人且无友军 AI 分流时清空超额被动锁，保底允许 2 名敌军自然接战]
            if (!clear_unfair_native &&
                nat_d3 > 55.0f &&
                !IsGlobalHighThreat(cur_pp, now_tick) &&
                !IsHoldingHumanFocusSlot(bot_idx, now_tick, cur_pp)) {
                constexpr int32_t kSoloFarPassiveCap = 2;
                if (CountActiveHumanFocusBots(now_tick, bot_idx, cur_pp) >= kSoloFarPassiveCap) {
                    clear_unfair_native = true;
                }
            }
            if (clear_unfair_native) {
                (void)SehClearCombatStateTarget(combat_state_ptr);
                cur_pp        = 0ULL;
                cur_sol       = 0ULL;
                has_tgt       = 0U;
                has_valid_cur = false;
            }
        }
    }

    const int32_t bot_rank = rt.ReadBotRank(bot_idx);
    const int32_t bot_class = rt.ReadBotClass(bot_idx);
    const bool bot_is_sniper = (bot_class == 3 || rt.ReadSniperFlag(bot_idx) != 0U);
    const int32_t self_pose = rt.ReadBotPose(bot_idx);
    const float self_eye_h = (self_pose == 2) ? 0.42f : ((self_pose == 1) ? 1.00f : 1.45f);
    const bool support_prone_or_bipod = (bot_class == 2) && (self_pose == 2 || rt.IsNativeBipodSupported(bot_idx, 0ULL));
    // S3-0: 突击霰弹枪 60t(2s) 轻量缓存，避免持喷子按 SMG 62/68m 锁远敌触发 assault_rush_close 闷头冲刺不打近敌
    bool assault_holding_shotgun = false;
    if (bot_class == 0) {
        if (assault_shotgun_cache_tick_[bot_idx] == 0ULL || now_tick >= assault_shotgun_cache_tick_[bot_idx] + 60ULL) {
            char wep_buf[128]{};
            assault_shotgun_cache_[bot_idx] =
                (rt.ReadWeaponAssetName(bot_idx, 0, wep_buf, sizeof(wep_buf)) && IsShotgunWeaponName(wep_buf)) ? 1U : 0U;
            assault_shotgun_cache_tick_[bot_idx] = now_tick;
        }
        assault_holding_shotgun = (assault_shotgun_cache_[bot_idx] != 0U);
    }
    float max_class_range = bot_is_sniper
                                ? 200.0f
                                : ((bot_class == 0) ? (assault_holding_shotgun ? 36.0f : 48.0f) : 75.0f);
    if ((shared->phase1_flags & kPhase1FlagRangeExt) != 0U && !bot_is_sniper) {
        if (bot_class == 0)      max_class_range = assault_holding_shotgun ? 36.0f : ((bot_rank >= 80) ? 58.0f : 52.0f); // 与 VuCombat SMG 52/58m 对齐，超距立即切前向近敌
        else if (bot_class == 1) max_class_range = 95.0f;                            // 全等级医疗 SLR 95m 反制趴地机枪手
        else if (bot_class == 2) max_class_range = support_prone_or_bipod ? 95.0f : 82.0f; // 与 VuCombat 92m 对齐，收敛支援超远索敌
    }

    // 手术 4: 废除 52m 红标穿烟索敌特权，与 VuCombat 统一按 smoke_cqb_dist 遮蔽
    const bool allow_spotted_smoke = false;
    // 仅在非帧缓存单测路径（cands != frame_cands_）时才逐个查 IsSoldierSpotted；实机已在 frame_cache_tick_ 每帧只查 1 次
    if (cands != frame_cands_ && (flags & (kTargetingFlagSmoke | kTargetingFlagPrio)) != 0U) {
        for (int32_t i = 0; i < valid_cnt; ++i) {
            if (cands[i].team != my_team && cands[i].is_spotted == 0U && rt.IsSoldierSpotted(cands[i].soldier)) {
                cands[i].is_spotted = 1U;
            }
        }
    }

    const bool doorway_peek_on = (shared->phase2_flags & kPhase2FlagDoorwayPeek) != 0U;
    const bool smoke_on = (flags & kTargetingFlagSmoke) != 0U;
    const float safe_yaw = std::isfinite(my_yaw) ? my_yaw : 0.0f;
    const float cur_dist = has_valid_cur ? Dist3D(my_pos, cur_pos) : 999.0f;
    const Vec3 eye_self{my_pos.x, my_pos.y + self_eye_h, my_pos.z};
    const Vec3 cur_torso{cur_pos.x, cur_pos.y + 1.05f, cur_pos.z};
    const bool cur_smoke_occluded =
        smoke_on && has_valid_cur &&
        (ComputeSmokeVisibility(eye_self, cur_torso, now_tick, &rt, bot_idx, my_soldier, cur_sol) == SmokeVis::Occluded);
    if (has_valid_cur && !cur_smoke_occluded) {
        bot_last_unsmoked_player_[bot_idx] = cur_pp;
        bot_last_unsmoked_pos_[bot_idx]    = cur_pos;
        bot_last_unsmoked_tick_[bot_idx]   = now_tick;
    }

    // 趴地/架枪支援长锁靶 (3.5s) 彻底消除多敌抽搐犹豫；医疗/侦察提至 2.0~2.5s 防瞄一半切靶重置反应延迟
    const uint64_t lock_dur = support_prone_or_bipod ? 105ULL
                                                     : (bot_is_sniper ? 75ULL
                                                                      : ((bot_class == 1 || bot_class == 2) ? 60ULL : 42ULL));
    auto write_combat_state = [&](const LiveCandidate& tgt, const Vec3& aim_pt) noexcept {
        if (!SehWriteCombatStateTarget(combat_state_ptr, tgt.player, tgt.soldier, now_tick, tgt.pos, aim_pt, true)) {
            return;
        }
        target_lock_player_[bot_idx]        = tgt.player;
        target_lock_until_[bot_idx]         = now_tick + lock_dur;
        target_lock_last_ray_tick_[bot_idx] = now_tick;
        target_lock_lost_ticks_[bot_idx]    = 0U;
        target_lock_aim_[bot_idx]           = aim_pt;
    };

    // HD §6.4: 全类型目标锁定粘性前置拦截（彻底切断 SelectEnemyTarget 与 Hook L 的帧间乒乓）
    if ((flags & kTargetingFlagPrio) != 0U &&
        now_tick < target_lock_until_[bot_idx] &&
        target_lock_player_[bot_idx] != 0ULL &&
        IsValidUserPtr(my_soldier)) {
        const uintptr_t locked_pp = target_lock_player_[bot_idx];
        const bool native_switched_away = (!has_valid_cur) || (cur_pp != locked_pp);
        int32_t lock_ci = -1;
        float locked_dist = 999.0f;
        for (int32_t i = 0; i < valid_cnt; ++i) {
            if (cands[i].player == locked_pp && cands[i].team != my_team && cands[i].on_foot != 0U) {
                lock_ci = i;
                locked_dist = Dist3D(my_pos, cands[i].pos);
                break;
            }
        }
        // v0.4 CQB: 除近身急情破锁外，若旧锁已超射程 (>max_class_range) 而新敌在有效射程内（且未被浓烟遮断），立即放行切靶！
        const bool native_close_emergency = has_valid_cur && !cur_smoke_occluded && (
            (cur_dist < 10.0f && locked_dist > 14.0f) ||
            (cur_dist < 6.5f && (cur_dist + 2.5f) < locked_dist) ||
            (locked_dist > max_class_range && cur_dist <= max_class_range));
        bool high_dmg_aggro = false;
        // 仅当当前反打粘性窗口已过期时，才允许第二方向的高伤仇恨打破目标锁，彻底杜绝多方受击左右抽搐
        if (now_tick >= aggro_sticky_until_[bot_idx]) {
            for (int32_t s = 0; s < kMaxAggroSlots; ++s) {
                const AggroEntry& ae = aggro_[bot_idx][s];
                if (ae.attacker_player != 0ULL && ae.attacker_player != locked_pp &&
                    (ae.max_single_dmg >= 30.0f || ae.score >= 22.0f) &&
                    now_tick <= ae.last_hit_tick + 30ULL) {
                    high_dmg_aggro = true;
                    break;
                }
            }
        }
        if (native_switched_away && !native_close_emergency && !high_dmg_aggro) {
            const float eff_lock_range = bot_is_sniper ? 200.0f : max_class_range;
            if (lock_ci >= 0) {
                const LiveCandidate& lc = cands[lock_ci];
                const float ld = locked_dist;
                const Vec3 lc_torso{lc.pos.x, cand_p1_y[lock_ci], lc.pos.z};
                const bool smoke_blk =
                    smoke_on &&
                    (ComputeSmokeVisibility(eye_self, lc_torso, now_tick, &rt, bot_idx, my_soldier, lc.soldier) ==
                     SmokeVis::Occluded);
                if (ld >= 0.05f && ld <= eff_lock_range && !smoke_blk) {
                    const Vec3 eye_s = eye_self;
                    Vec3 lock_aim = lc_torso;
                    bool lock_vis = false;
                    const Vec3 saved_aim = target_lock_aim_[bot_idx];
                    const bool saved_valid =
                        IsFiniteVec3(saved_aim) &&
                        saved_aim.y >= lc.pos.y + 0.10f && saved_aim.y <= lc.pos.y + 2.20f &&
                        Dist2D(saved_aim, lc.pos) <= 0.65f;

                    // CPU 优化（10Hz 3路分帧错峰）：若上次保锁射线在 3 tick (100ms) 内且未命中错峰槽，
                    // 直接复用上次实证可见点保锁，把 30Hz 粘性射线砍掉 2/3 并压平单帧尖峰
                    const uint64_t last_ray = target_lock_last_ray_tick_[bot_idx];
                    const bool skip_ray_this_tick =
                        saved_valid && last_ray != 0ULL && now_tick > last_ray &&
                        ((now_tick - last_ray) < 3ULL ||
                         ((now_tick - last_ray) < 5ULL && ((now_tick + static_cast<uint64_t>(bot_idx)) % 3ULL) != 0ULL));
                    if (skip_ray_this_tick) {
                        lock_aim = saved_aim;
                        lock_vis = true;
                    } else {
                        // HG 方案一: 优先复测上次实证可见的 target_lock_aim_（窗口/探头点），仅 1 条射线即可保锁
                        bool tested_saved = false;
                        if (saved_valid &&
                            rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) > 0U) {
                            tested_saved = true;
                            ++ray_calls_window_;
                            if (rt.BotRaycastClear(bot_idx, eye_s, saved_aim, my_soldier, lc.soldier) != 0U) {
                                lock_aim = saved_aim;
                                lock_vis = true;
                            }
                        }
                        if (!lock_vis && (!tested_saved || Dist3D(saved_aim, lock_aim) > 0.05f) &&
                            rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) > 0U) {
                            ++ray_calls_window_;
                            lock_vis = (rt.BotRaycastClear(bot_idx, eye_s, lock_aim, my_soldier, lc.soldier) != 0U);
                        }
                        if (!lock_vis && rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) > 0U) {
                            const Vec3 head_a{lc.pos.x, cand_p2_y[lock_ci], lc.pos.z};
                            if ((!tested_saved || Dist3D(saved_aim, head_a) > 0.05f)) {
                                ++ray_calls_window_;
                                if (rt.BotRaycastClear(bot_idx, eye_s, head_a, my_soldier, lc.soldier) != 0U) {
                                    lock_aim = head_a;
                                    lock_vis = true;
                                }
                            }
                        }
                        if (lock_vis) {
                            target_lock_last_ray_tick_[bot_idx] = now_tick;
                        }
                    }
                    if (lock_vis) {
                        target_lock_lost_ticks_[bot_idx] = 0U;
                        if (SehWriteCombatStateTarget(combat_state_ptr, lc.player, lc.soldier, now_tick, lc.pos, lock_aim, false)) {
                            target_lock_aim_[bot_idx] = lock_aim;
                        }
                        return;
                    }
                    // Stage 2 (S2-1) 自洽保锁状态机（彻底根治 SC710=B 与 target_lock=A 分裂导致的脑裂甩枪）：
                    if (target_lock_lost_ticks_[bot_idx] < 255U) {
                        ++target_lock_lost_ticks_[bot_idx];
                    }
                    const bool native_switched_to_b = (has_valid_cur && !cur_smoke_occluded && cur_pp != 0ULL && cur_pp != locked_pp);
                    // Wave 2A (专题 A-3) + 防隔墙单帧破锁: 失视等待期遇 <=8.5m 近敌必须先实证非隔死墙且未被浓烟遮断才允许破锁
                    bool has_other_close_enemy = false;
                    int32_t close_ray_checks = 0;
                    for (int32_t i = 0; i < valid_cnt; ++i) {
                        const LiveCandidate& oc = cands[i];
                        if (oc.player == locked_pp || oc.team == my_team || (oc.team != 1 && oc.team != 2) || oc.on_foot == 0U) {
                            continue;
                        }
                        if (Dist3D(my_pos, oc.pos) <= 8.5f) {
                            const Vec3 oc_chest{oc.pos.x, cand_p1_y[i], oc.pos.z};
                            if (smoke_on &&
                                ComputeSmokeVisibility(eye_s, oc_chest, now_tick, &rt, bot_idx, my_soldier, oc.soldier) ==
                                    SmokeVis::Occluded) {
                                continue;
                            }
                            if (native_switched_to_b && oc.player == cur_pp) {
                                has_other_close_enemy = true;
                                break;
                            }
                            if (close_ray_checks < 2 &&
                                rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) > 0U) {
                                ++close_ray_checks;
                                ++ray_calls_window_;
                                bool oc_vis = (rt.BotRaycastClear(bot_idx, eye_s, oc_chest, my_soldier, oc.soldier) != 0U);
                                if (!oc_vis && rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) > 0U) {
                                    const Vec3 oc_head{oc.pos.x, cand_p2_y[i], oc.pos.z};
                                    ++ray_calls_window_;
                                    oc_vis = (rt.BotRaycastClear(bot_idx, eye_s, oc_head, my_soldier, oc.soldier) != 0U);
                                }
                                if (oc_vis) {
                                    has_other_close_enemy = true;
                                    break;
                                }
                            }
                        }
                    }
                    bool has_active_close_aggro = false;
                    for (int32_t s = 0; s < kMaxAggroSlots; ++s) {
                        const AggroEntry& ae = aggro_[bot_idx][s];
                        if (ae.attacker_player != 0ULL && ae.attacker_player != locked_pp &&
                            now_tick <= ae.last_hit_tick + 30ULL) {
                            has_active_close_aggro = true;
                            break;
                        }
                    }
                    const bool close_or_aggro_interrupt = has_other_close_enemy || has_active_close_aggro;
                    const bool close_emergency_b = native_switched_to_b && (cur_dist < 14.0f || cur_dist < locked_dist);
                    const bool locked_is_human = IsHumanTarget(locked_pp);
                    const uint8_t micro_hold_ticks = locked_is_human ? 8U : 12U;
                    const uint8_t lost_wait_ticks  = locked_is_human ? 15U : 27U;
                    // 方案 A：真人微遮挡保锁 8t (0.27s) / 失视等待 15t (0.50s)；Bot-vs-Bot 还原 v2.1.2 (12t / 27t)
                    if (!close_emergency_b && !close_or_aggro_interrupt && target_lock_lost_ticks_[bot_idx] <= micro_hold_ticks) {
                        const Vec3 hold_aim = saved_valid ? saved_aim : lock_aim;
                        if (native_switched_to_b) {
                            (void)SehWriteCombatStateTarget(combat_state_ptr, lc.player, lc.soldier, now_tick, lc.pos, hold_aim, false, false);
                        }
                        return;
                    }
                    // ② 若存在贴脸急情 B 或短微遮挡已超时且原生已切向可见目标 B：正式把 target_lock 移交给 B，确保 SC710==lock==B！
                    if (native_switched_to_b) {
                        target_lock_player_[bot_idx]        = cur_pp;
                        target_lock_until_[bot_idx]         = now_tick + lock_dur;
                        target_lock_last_ray_tick_[bot_idx] = now_tick;
                        target_lock_lost_ticks_[bot_idx]    = 0U;
                        target_lock_aim_[bot_idx]           = cur_pos;
                        // 不再直接 return，允许后续按正常滞回/高危策略继续评估（此时 lock 与 SC710 均已统一指向 B）
                    } else if (!close_or_aggro_interrupt && target_lock_lost_ticks_[bot_idx] <= lost_wait_ticks) {
                        return;
                    } else {
                        target_lock_player_[bot_idx]        = 0ULL;
                        target_lock_until_[bot_idx]         = 0ULL;
                        target_lock_last_ray_tick_[bot_idx] = 0ULL;
                        target_lock_lost_ticks_[bot_idx]    = 0U;
                    }
                } else {
                    target_lock_player_[bot_idx]        = 0ULL;
                    target_lock_until_[bot_idx]         = 0ULL;
                    target_lock_last_ray_tick_[bot_idx] = 0ULL;
                    target_lock_lost_ticks_[bot_idx]    = 0U;
                }
            } else {
                // 目标死亡（lock_ci < 0）或已离队/非步兵：立即安全释锁
                target_lock_player_[bot_idx]        = 0ULL;
                target_lock_until_[bot_idx]         = 0ULL;
                target_lock_last_ray_tick_[bot_idx] = 0ULL;
                target_lock_lost_ticks_[bot_idx]    = 0U;
            }
        } else if (native_switched_away && native_close_emergency && has_valid_cur && !cur_smoke_occluded) {
            // 贴脸急情 (<8m) 打破旧锁：必须同步把 target_lock 正式移交给 B，杜绝 SC710=B 而 lock=A 残留！
            target_lock_player_[bot_idx]        = cur_pp;
            target_lock_until_[bot_idx]         = now_tick + lock_dur;
            target_lock_last_ray_tick_[bot_idx] = now_tick;
            target_lock_lost_ticks_[bot_idx]    = 0U;
            target_lock_aim_[bot_idx]           = cur_pos;
        }
    } else if (has_valid_cur && !cur_smoke_occluded && cur_pp != 0ULL && now_tick >= target_lock_until_[bot_idx]) {
        const int32_t eff_prelock_cap =
            (cur_dist > 55.0f && !IsGlobalHighThreat(cur_pp, now_tick))
                ? std::max(ComputeHumanFocusCap(now_tick, cur_pp), 2)
                : ComputeHumanFocusCap(now_tick, cur_pp);
        const bool over_human_cap_prelock =
            IsHumanTarget(cur_pp) && (cur_dist > 18.0f) &&
            !HasRecentDirectAggroFrom(bot_idx, cur_pp, now_tick) &&
            !IsHoldingHumanFocusSlot(bot_idx, now_tick, cur_pp) &&
            (CountActiveHumanFocusBots(now_tick, bot_idx, cur_pp) >= eff_prelock_cap);
        if (!over_human_cap_prelock) {
            target_lock_player_[bot_idx]        = cur_pp;
            target_lock_until_[bot_idx]         = now_tick + lock_dur;
            target_lock_last_ray_tick_[bot_idx] = now_tick;
            target_lock_lost_ticks_[bot_idx]    = 0U;
            target_lock_aim_[bot_idx]           = cur_pos;
        }
    }

    auto try_doorway_peek = [&]() noexcept -> bool {
        if (!doorway_peek_on || !IsValidUserPtr(my_soldier)) return false;
        const PeekScanResult pk = RunDoorwayPeekScan(
            bot_idx, rt, my_pos, safe_yaw, my_team, my_soldier,
            cur_pp, has_valid_cur, cur_dist, cands, cand_p2_y, valid_cnt, now_tick, flags);
        if (pk.found && pk.cand_idx >= 0 && pk.cand_idx < valid_cnt) {
            write_combat_state(cands[pk.cand_idx], pk.aim_pt);
            ++shared->peek_detections;
            return true;
        }
        // 方案 A：真人目标禁止 peek_sticky 隐身写回（防躲墙后预锁）；Bot-vs-Bot 还原 v2.1.2 扫帧间隙保位
        if (!has_valid_cur &&
            peek_sticky_player_[bot_idx] != 0ULL &&
            now_tick < peek_sticky_until_[bot_idx] &&
            !IsHumanTarget(peek_sticky_player_[bot_idx])) {
            for (int32_t i = 0; i < valid_cnt; ++i) {
                const LiveCandidate& sc = cands[i];
                if (sc.player == peek_sticky_player_[bot_idx] && sc.team != my_team && sc.on_foot != 0U) {
                    const float sd = Dist3D(my_pos, sc.pos);
                    const Vec3 sc_torso{sc.pos.x, cand_p1_y[i], sc.pos.z};
                    const bool sc_smoked =
                        smoke_on &&
                        (ComputeSmokeVisibility(eye_self, sc_torso, now_tick, &rt, bot_idx, my_soldier, sc.soldier) ==
                         SmokeVis::Occluded);
                    if (sd <= 48.0f && !sc_smoked && IsFiniteVec3(peek_sticky_aim_[bot_idx])) {
                        (void)SehWriteCombatStateTarget(
                            combat_state_ptr, sc.player, sc.soldier, now_tick, sc.pos, peek_sticky_aim_[bot_idx], false, false);
                        return true;
                    }
                    break;
                }
            }
        }
        return false;
    };

    uint32_t eval_flags = flags;
    const bool ops_atk_refine = (shared->ops_mode_active != 0U) &&
                                (shared->ops_attacker_team > 0) &&
                                (my_team == shared->ops_attacker_team);
    if (ops_atk_refine) {
        eval_flags |= (1U << 24); // kRefineFlagOpsAttacker
        if (bot_class == 2 || support_prone_or_bipod) {
            eval_flags |= (1U << 25); // kRefineFlagOpsAttackerSupport
        }
    }
    const uint64_t prev_human_grant =
        (bot_idx >= 0 && bot_idx < MAX_BOTS) ? human_focus_grant_until_[bot_idx] : 0ULL;
    const uintptr_t prev_human_grant_target =
        (bot_idx >= 0 && bot_idx < MAX_BOTS) ? human_focus_grant_target_[bot_idx] : 0ULL;
    auto rollback_human_grant_if_uncommitted = [&]() noexcept {
        if (bot_idx >= 0 && bot_idx < MAX_BOTS &&
            !IsHumanTarget(target_lock_player_[bot_idx])) {
            human_focus_grant_until_[bot_idx]  = prev_human_grant;
            human_focus_grant_target_[bot_idx] = prev_human_grant_target;
        }
    };
    const RefineDecision dec = EvaluateRefinePolicy(
        bot_idx, eval_flags, my_pos, safe_yaw, my_team, bot_rank,
        cur_pp, cur_pos, has_valid_cur, cands, valid_cnt, now_tick, bot_is_sniper, max_class_range, allow_spotted_smoke, active_flag);
    if (dec.action == RefineAction::None || dec.chosen_cand_idx < 0 || dec.chosen_cand_idx >= valid_cnt) {
        if (!try_doorway_peek()) {
            // S4-4: 行动模式撤退期 Hook L 兜底，补齐 15..75m 前向清晰敌军的索敌真空
            if (!has_valid_cur &&
                shared->ops_retreat_active != 0U &&
                (shared->phase2_flags & kPhase2FlagOpsNativeHooks) != 0U &&
                IsValidUserPtr(my_soldier) &&
                rt.IsRaycastBudgetExhausted() == 0U &&
                rt.GetBotRaycastBudget(bot_idx) > 0U) {
                const float fx = -std::sin(safe_yaw);
                const float fz =  std::cos(safe_yaw);
                const Vec3 eye_s = eye_self;
                const bool hold_at = IsHoldingAntiArmorWeapon(rt, bot_idx);
                int32_t best_ci = -1;
                float   best_d  = 75.001f;
                for (int32_t ci = 0; ci < valid_cnt; ++ci) {
                    const LiveCandidate& c = cands[ci];
                    if (c.team == my_team || (c.team != 1 && c.team != 2)) continue;
                    if (!IsValidUserPtr(c.player) || !IsValidUserPtr(c.soldier)) continue;
                    const float d = Dist3D(my_pos, c.pos);
                    if (d < 0.5f || d > 75.0f || d >= best_d) continue;
                    const float d2 = std::hypot(c.pos.x - my_pos.x, c.pos.z - my_pos.z);
                    if (d2 > 0.5f) {
                        const float dot = ((c.pos.x - my_pos.x) / d2) * fx + ((c.pos.z - my_pos.z) / d2) * fz;
                        if (dot < 0.35f) continue;
                    }
                    if (!hold_at && IsEnclosedArmorOccupant(rt, c.player, c.soldier)) continue;
                    const Vec3 c_torso{c.pos.x, cand_p1_y[ci], c.pos.z};
                    if (smoke_on &&
                        ComputeSmokeVisibility(eye_s, c_torso, now_tick, &rt, bot_idx, my_soldier, c.soldier) ==
                            SmokeVis::Occluded) {
                        continue;
                    }
                    best_d  = d;
                    best_ci = ci;
                }
                if (best_ci >= 0) {
                    const LiveCandidate& pick_r = cands[best_ci];
                    Vec3 aim_r{pick_r.pos.x, cand_p1_y[best_ci], pick_r.pos.z};
                    ++ray_calls_window_;
                    bool clear_r = (rt.BotRaycastClear(bot_idx, eye_s, aim_r, my_soldier, pick_r.soldier) != 0U);
                    if (!clear_r && rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) > 0U) {
                        aim_r.y = cand_p2_y[best_ci];
                        ++ray_calls_window_;
                        clear_r = (rt.BotRaycastClear(bot_idx, eye_s, aim_r, my_soldier, pick_r.soldier) != 0U);
                    }
                    if (clear_r) {
                        write_combat_state(pick_r, aim_r);
                        return;
                    }
                }
            }
            // V3 修复：当前目标被浓烟遮断且全场无晴朗替代目标时，严禁放任原生 visible=1 与实时坐标透烟锁死！
            if (cur_smoke_occluded) {
                const bool has_frozen_anchor =
                    (bot_last_unsmoked_player_[bot_idx] == cur_pp) &&
                    (bot_last_unsmoked_tick_[bot_idx] != 0ULL) &&
                    (now_tick <= bot_last_unsmoked_tick_[bot_idx] + 45ULL);
                if (target_lock_player_[bot_idx] == cur_pp) {
                    const uint64_t grace_end =
                        has_frozen_anchor ? (bot_last_unsmoked_tick_[bot_idx] + 24ULL) : now_tick;
                    if (target_lock_until_[bot_idx] > grace_end) {
                        target_lock_until_[bot_idx] = grace_end;
                    }
                    if (now_tick >= target_lock_until_[bot_idx]) {
                        target_lock_player_[bot_idx]        = 0ULL;
                        target_lock_until_[bot_idx]         = 0ULL;
                        target_lock_last_ray_tick_[bot_idx] = 0ULL;
                        target_lock_lost_ticks_[bot_idx]    = 0U;
                    }
                }
                if (SehForceSmokeOccludeCombatState(
                        combat_state_ptr, has_frozen_anchor, bot_last_unsmoked_pos_[bot_idx])) {
                    ++g_v04_smoke_diag.hook_l_smoke_vis_clears;
                }
            } else if (has_valid_cur &&
                       (target_lock_player_[bot_idx] == 0ULL || now_tick >= target_lock_until_[bot_idx])) {
                const int32_t eff_hold_cap =
                    (cur_dist > 55.0f && !IsGlobalHighThreat(cur_pp, now_tick))
                        ? std::max(ComputeHumanFocusCap(now_tick, cur_pp), 2)
                        : ComputeHumanFocusCap(now_tick, cur_pp);
                const bool over_human_cap_hold =
                    IsHumanTarget(cur_pp) && (cur_dist > 18.0f) &&
                    !HasRecentDirectAggroFrom(bot_idx, cur_pp, now_tick) &&
                    !IsHoldingHumanFocusSlot(bot_idx, now_tick, cur_pp) &&
                    (CountActiveHumanFocusBots(now_tick, bot_idx, cur_pp) >= eff_hold_cap);
                if (!over_human_cap_hold) {
                    // 为原生选中的晴朗有效目标补足粘性锁（趴地支援 3.0s / 医疗侦察 1.8s），切断多目标高频抽搐
                    target_lock_player_[bot_idx]        = cur_pp;
                    target_lock_until_[bot_idx]         = now_tick + (support_prone_or_bipod ? 90ULL : 54ULL);
                    target_lock_last_ray_tick_[bot_idx] = now_tick;
                    target_lock_aim_[bot_idx]           = cur_pos;
                }
            }
        }
        return;
    }

    // 高危/反狙扫描在发射线前先打节流时间戳，即使被墙挡住也 0.30s 内不重复打射线
    if (dec.action == RefineAction::HighThreatPrio) {
        last_threat_scan_tick_[bot_idx] = now_tick;
    }

    const LiveCandidate& pick = cands[dec.chosen_cand_idx];

    // CPU 优化（亚眠等巷战防隔墙狂轰 Havok 物理射线）：
    // 若非受击反打且同一目标在 9 ticks (300ms) 内刚撞墙失败过，直接跳过双点射线（0 射线开销）
    if (dec.action != RefineAction::AggroSwitch &&
        last_los_fail_player_[bot_idx] == pick.player &&
        last_los_fail_tick_[bot_idx] != 0ULL &&
        now_tick >= last_los_fail_tick_[bot_idx] &&
        (now_tick - last_los_fail_tick_[bot_idx]) < 9ULL) {
        if (doorway_peek_on &&
            (!has_valid_cur || cur_dist > 22.0f) &&
            (dec.action == RefineAction::ClosePrio ||
             dec.action == RefineAction::HighThreatPrio ||
             dec.action == RefineAction::FlagDefensePrio)) {
            (void)try_doorway_peek();
        }
        rollback_human_grant_if_uncommitted();
        return;
    }

    // 红队防穿墙硬校验（双点射线：胸口挡住时自动补测头肩，解决二楼窗台与定点机枪护盾挡胸问题；
    // 封闭坦克/装甲车内士兵双点均撞装甲返回 0，天然过滤零误射重坦）
    if (!IsValidUserPtr(my_soldier)) {
        rollback_human_grant_if_uncommitted();
        return;
    }
    if (rt.IsRaycastBudgetExhausted() != 0U || rt.GetBotRaycastBudget(bot_idx) == 0U) {
        rollback_human_grant_if_uncommitted();
        return;
    }
    const Vec3 eye_start{my_pos.x, my_pos.y + self_eye_h, my_pos.z};
    const float pick_p1_y = cand_p1_y[dec.chosen_cand_idx];
    const float pick_p2_y = cand_p2_y[dec.chosen_cand_idx];
    Vec3 aim_end{pick.pos.x, pick_p1_y, pick.pos.z};
    ++ray_calls_window_;
    bool los_ok = (rt.BotRaycastClear(bot_idx, eye_start, aim_end, my_soldier, pick.soldier) != 0U);
    if (!los_ok && rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) > 0U) {
        const Vec3 head_end{pick.pos.x, pick_p2_y, pick.pos.z};
        ++ray_calls_window_;
        if (rt.BotRaycastClear(bot_idx, eye_start, head_end, my_soldier, pick.soldier) != 0U) {
            aim_end = head_end;
            los_ok  = true;
        }
    }
    // T3 P0-5: 受击高仇恨反打时，若脚心双点被门框/窗台挡住，补测目标左右 ±0.35m 探头偏移点（受预算保护）
    if (!los_ok && dec.action == RefineAction::AggroSwitch &&
        rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) >= 2U) {
        const float ldx = pick.pos.x - my_pos.x;
        const float ldz = pick.pos.z - my_pos.z;
        const float llen = std::sqrt(ldx * ldx + ldz * ldz);
        if (llen > 1.0f) {
            const float px = -ldz / llen;
            const float pz =  ldx / llen;
            const float offsets[2] = {0.35f, -0.35f};
            for (int k = 0; k < 2; ++k) {
                const Vec3 peek_pt{pick.pos.x + px * offsets[k], pick_p2_y, pick.pos.z + pz * offsets[k]};
                ++ray_calls_window_;
                if (rt.BotRaycastClear(bot_idx, eye_start, peek_pt, my_soldier, pick.soldier) != 0U) {
                    aim_end = peek_pt;
                    los_ok  = true;
                    break;
                }
            }
        }
    }
    if (!los_ok) {
        last_los_fail_player_[bot_idx] = pick.player;
        last_los_fail_tick_[bot_idx]   = now_tick;
        // Wave 2A (bit11) + HG 方案一: ClosePrio / HighThreatPrio / FlagDefensePrio 中心射线撞窗框/掩体时
        // 不再直接抛弃，若当前无有效近距目标 (!has_valid_cur || cur_dist > 22.0f)，无缝回落至 DoorwayPeekScan 查窗口豁口！
        if (doorway_peek_on &&
            (!has_valid_cur || cur_dist > 22.0f) &&
            (dec.action == RefineAction::ClosePrio ||
             dec.action == RefineAction::HighThreatPrio ||
             dec.action == RefineAction::FlagDefensePrio)) {
            (void)try_doorway_peek();
        }
        rollback_human_grant_if_uncommitted();
        return;
    }

    // 同步覆写 CombatState [r14] 全部关联字段（严格按红队清单 +0x00/+0x08/+0x50/+0x5C/+0x180/+0x1B0）
    write_combat_state(pick, aim_end);

    if (dec.action == RefineAction::AggroSwitch) {
        const bool is_sticky_hold = (now_tick < aggro_sticky_until_[bot_idx] && aggro_sticky_player_[bot_idx] == pick.player);
        if (!is_sticky_hold) {
            recent_aggro_switch_tick_[bot_idx] = now_tick;
            last_aggro_switch_tick_[bot_idx]   = now_tick;
            last_prio_switch_tick_[bot_idx]    = now_tick;
            aggro_sticky_player_[bot_idx]      = pick.player;
            aggro_sticky_until_[bot_idx]       = now_tick + 45ULL; // 1.5s 反打粘性锁
            if (target_lock_until_[bot_idx] < now_tick + 45ULL) {
                target_lock_until_[bot_idx] = now_tick + 45ULL;
            }
            // T3 P0-5: 温和衰减 (0.75x) 防玩家门边一闪身就彻底清空仇恨
            for (int32_t s = 0; s < kMaxAggroSlots; ++s) {
                if (aggro_[bot_idx][s].attacker_player == pick.player) {
                    aggro_[bot_idx][s].score *= 0.75f;
                    break;
                }
            }
            ++shared->aggro_switches;
        }
    } else if (dec.action == RefineAction::ClosePrio || dec.action == RefineAction::HighThreatPrio) {
        last_prio_switch_tick_[bot_idx] = now_tick;
        ++shared->prio_close_switches;
    } else if (dec.action == RefineAction::FlagDefensePrio) {
        last_flag_prio_tick_[bot_idx]   = now_tick;
        last_prio_switch_tick_[bot_idx] = now_tick;
        ++shared->prio_close_switches;
    } else if (dec.action == RefineAction::SmokeReroute) {
        last_prio_switch_tick_[bot_idx] = now_tick;
        ++shared->smoke_reroutes;
    }
}

bool TargetingAggroSystem::ConsumeRecentAggroTurn(int32_t bot_idx, uint64_t now_tick) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
    const uint64_t t = recent_aggro_switch_tick_[bot_idx];
    if (t != 0ULL && now_tick >= t && now_tick <= t + 6ULL) {
        recent_aggro_switch_tick_[bot_idx] = 0ULL;
        return true;
    }
    return false;
}

void TargetingAggroSystem::RecordGlobalThreat(uintptr_t attacker_player, float damage, uint64_t now_tick) noexcept {
    if (!IsValidUserPtr(attacker_player) || !std::isfinite(damage) || damage <= 0.0f) return;
    int32_t match_i = -1;
    int32_t free_i  = -1;
    int32_t oldest_i = 0;
    uint64_t oldest_t = ~0ULL;
    for (int32_t i = 0; i < kMaxGlobalThreats; ++i) {
        auto& e = global_threats_[i];
        if (e.attacker_player == attacker_player) {
            match_i = i;
            break;
        }
        const bool expired = (e.attacker_player == 0ULL) || (now_tick > e.last_hit_tick + 240ULL);
        if (expired && free_i < 0) {
            free_i = i;
        }
        if (e.last_hit_tick < oldest_t) {
            oldest_t = e.last_hit_tick;
            oldest_i = i;
        }
    }
    const int32_t slot = (match_i >= 0) ? match_i : ((free_i >= 0) ? free_i : oldest_i);
    auto& dst = global_threats_[slot];
    if (dst.attacker_player != attacker_player || now_tick > dst.last_hit_tick + 240ULL) {
        dst.attacker_player = attacker_player;
        dst.dmg_accum       = damage;
        dst.hit_count       = 1U;
        dst.last_hit_tick   = now_tick;
    } else {
        dst.dmg_accum     = std::min(dst.dmg_accum + damage, 1000.0f);
        dst.hit_count     = (dst.hit_count < 255U) ? (dst.hit_count + 1U) : 255U;
        dst.last_hit_tick = now_tick;
    }
}

bool TargetingAggroSystem::IsGlobalHighThreat(uintptr_t player, uint64_t now_tick) const noexcept {
    if (!IsValidUserPtr(player)) return false;
    // Aim Batch C-2 (§3.2 C-2 #1): 人类玩家通缉门槛上调至 180 伤害 / 8 发命中，保留 AI 架枪火力点 65 伤害 / 3 发反制门槛
    // [经验参数: 人类 8s 内 >=180 伤或 >=8 命中才进全局通缉; 边界失效场景: 玩家使用高射速机枪连续穿射多人破 180 伤后仍会受 1..4 名额限制下的交叉压制]
    const bool     is_human = IsHumanTarget(player);
    const float    min_dmg  = is_human ? 180.0f : 65.0f;
    const uint32_t min_hits = is_human ? 8U     : 3U;
    for (int32_t i = 0; i < kMaxGlobalThreats; ++i) {
        const auto& e = global_threats_[i];
        if (e.attacker_player == player) {
            if (now_tick >= e.last_hit_tick && (now_tick - e.last_hit_tick) <= 240ULL) {
                return (e.dmg_accum >= min_dmg) || (e.hit_count >= min_hits);
            }
            return false;
        }
    }
    return false;
}

int32_t TargetingAggroSystem::ComputeHumanFocusCap(uint64_t now_tick, uintptr_t target_human) const noexcept {
    const uintptr_t eff_human = (target_human != 0ULL) ? target_human : cached_human_player_;
    // Aim Batch C-2 (§3.2 C-2 #1): 每个 8s (240 ticks) 时间桶按确定性哈希为每位真人独立生成 1..4 名并发集火上限
    // [经验参数: 8s 桶随机 1..4 名并发破锁/主动直瞄上限; 边界失效场景: 玩家贴脸 <=15m 冲阵或同时开火打伤 >4 名敌人时，直接受击反击者不受此配额限制]
    uint64_t z = ((now_tick / 240ULL) + 1ULL) * 0x9E3779B97F4A7C15ULL ^
                 (static_cast<uint64_t>(eff_human) * 0xBF58476D1CE4E5B9ULL + 0x94D049BB133111EBULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z = z ^ (z >> 31);
    return 1 + static_cast<int32_t>(z & 3ULL);
}

bool TargetingAggroSystem::HasRecentDirectAggroFrom(int32_t bot_idx,
                                                    uintptr_t attacker_player,
                                                    uint64_t now_tick) const noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS || !IsValidUserPtr(attacker_player)) {
        return false;
    }
    if (aggro_sticky_player_[bot_idx] == attacker_player && now_tick < aggro_sticky_until_[bot_idx]) {
        return true;
    }
    for (int32_t s = 0; s < kMaxAggroSlots; ++s) {
        const AggroEntry& ae = aggro_[bot_idx][s];
        if (ae.attacker_player == attacker_player && ae.is_direct != 0U && ae.score >= 8.0f &&
            now_tick >= ae.last_hit_tick && (now_tick - ae.last_hit_tick) <= 90ULL) {
            return true;
        }
    }
    return false;
}

bool TargetingAggroSystem::IsHoldingHumanFocusSlot(int32_t bot_idx,
                                                   uint64_t now_tick,
                                                   uintptr_t target_human) const noexcept {
    const uintptr_t eff_human = (target_human != 0ULL) ? target_human : cached_human_player_;
    if (bot_idx < 0 || bot_idx >= MAX_BOTS || !IsValidUserPtr(eff_human)) {
        return false;
    }
    if (target_lock_player_[bot_idx] == eff_human && now_tick < target_lock_until_[bot_idx]) {
        return true;
    }
    const uintptr_t grant_t = human_focus_grant_target_[bot_idx];
    return (now_tick < human_focus_grant_until_[bot_idx]) &&
           (grant_t == eff_human || (grant_t == 0ULL && eff_human == cached_human_player_));
}

int32_t TargetingAggroSystem::CountActiveHumanFocusBots(uint64_t now_tick,
                                                        int32_t exclude_bot_idx,
                                                        uintptr_t target_human) const noexcept {
    const uintptr_t eff_human = (target_human != 0ULL) ? target_human : cached_human_player_;
    if (!IsValidUserPtr(eff_human)) {
        return 0;
    }
    int32_t cnt = 0;
    for (int32_t b = 0; b < MAX_BOTS; ++b) {
        if (b == exclude_bot_idx) continue;
        if (IsHoldingHumanFocusSlot(b, now_tick, eff_human)) {
            ++cnt;
        }
    }
    return cnt;
}

bool TargetingAggroSystem::FindNearestSpottedEnemy(int32_t my_team,
                                                   const Vec3& my_pos,
                                                   float max_dist,
                                                   Vec3& out_pos,
                                                   uint64_t now_tick) const noexcept {
    if ((my_team != 1 && my_team != 2) || !IsFiniteVec3(my_pos) || max_dist <= 1.0f) return false;
    const uint64_t eff_tick = (now_tick != 0ULL)
                                  ? now_tick
                                  : ((frame_cache_tick_ != ~0ULL) ? frame_cache_tick_ : 0ULL);
    const Vec3 my_eye{my_pos.x, my_pos.y + 1.40f, my_pos.z};
    float best_d2 = max_dist * max_dist;
    bool found = false;
    for (int32_t i = 0; i < frame_valid_cnt_ && i < kMaxRefineCandidates; ++i) {
        const LiveCandidate& c = frame_cands_[i];
        if (c.is_spotted == 0U || c.on_foot == 0U) continue;
        // 方案 A：禁止 Bot 未通视时借 28m 标红穿墙视野冲刺直扑真人玩家，仅保留 Bot-vs-Bot 28m 推进追击
        if (IsHumanTarget(c.player)) continue;
        if (c.team == my_team || (c.team != 1 && c.team != 2)) continue;
        if (std::fabs(c.pos.y - my_pos.y) > 3.0f) continue;
        const float dx = c.pos.x - my_pos.x;
        const float dz = c.pos.z - my_pos.z;
        const float d2 = dx * dx + dz * dz;
        if (d2 >= 2.5f * 2.5f && d2 < best_d2) {
            if (eff_tick != 0ULL) {
                const Vec3 c_torso{c.pos.x, c.pos.y + 1.05f, c.pos.z};
                if (ComputeSmokeVisibility(my_eye, c_torso, eff_tick) == SmokeVis::Occluded) {
                    continue;
                }
            }
            best_d2 = d2;
            out_pos = c.pos;
            found   = true;
        }
    }
    return found;
}

} // namespace bf1
