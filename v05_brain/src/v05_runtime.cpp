#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "bf1_runtime.h"
#include "brain_shared.h"
#include "v04_runtime.h"

#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace bf1 {

namespace {

using FnSafeReadPtr64 = uintptr_t(__fastcall*)(uintptr_t addr);
using FnSafeReadI32   = int32_t(__fastcall*)(uintptr_t addr);
using FnSafeReadF32   = float(__fastcall*)(uintptr_t addr);
using FnSafeReadU8    = uint8_t(__fastcall*)(uintptr_t addr);
using FnBotRaycast    = uint8_t(__fastcall*)(int32_t bot_idx, const Vec3* start,
                                             const Vec3* end, uintptr_t ignore_self,
                                             uintptr_t target_entity);
using FnGetSoldierPos = uint8_t(__fastcall*)(uintptr_t soldier, Vec3* out_pos);
using FnSetBipodInput = uint8_t(__fastcall*)(int32_t bot_idx, uint8_t enable);
using FnGetBipodState = int32_t(__fastcall*)(int32_t bot_idx, uintptr_t soldier);
using FnGetGrenadeInf = uint8_t(__fastcall*)(uintptr_t soldier, int32_t bot_idx, void* out_buf);
using FnGetBotPose    = int32_t(__fastcall*)(uintptr_t soldier, int32_t bot_idx);
using FnSetBotPose    = uint8_t(__fastcall*)(uintptr_t soldier, int32_t bot_idx, int32_t pose);
using FnWeaponReady   = uint8_t(__fastcall*)(uintptr_t weapon_firing);
using FnSetDigital    = void(__fastcall*)(uintptr_t entry_input, uint32_t concept_id, uint8_t val);
using FnGetCurWeapon  = uintptr_t(__fastcall*)(uintptr_t weapons_comp);
using FnGetRetreatSlot = uintptr_t(__fastcall*)(uintptr_t cp);
using FnPointInPolys   = uint8_t(__fastcall*)(const void* polys, uint32_t count, const Vec3* pos);
using FnInActiveZone   = uint8_t(__fastcall*)(const Vec3* pos, int32_t team_id);
using FnInCaptureZone  = uint8_t(__fastcall*)(uintptr_t cap_ptr, const Vec3* pos);

using FnIterInit         = uintptr_t(__fastcall*)(uintptr_t type_info, uintptr_t world);
using FnIterNext         = uintptr_t(__fastcall*)(void* iter_32b);
using FnGetSpawnParentCP = uintptr_t(__fastcall*)(uintptr_t sp);
using FnGetSpawnExactPos = uint8_t(__fastcall*)(uintptr_t sp, Vec3* out_pos);
using FnIsSpawnValidTeam = uint8_t(__fastcall*)(uintptr_t sp, int32_t team_id);
using FnIsHqSpawnValid   = uint8_t(__fastcall*)(uintptr_t sp);
using FnIsSpawnBlocked   = uint8_t(__fastcall*)(uintptr_t sp, int32_t team_id);
using FnGetPlayerSquadId = int32_t(__fastcall*)(uintptr_t cp);

struct alignas(8) FbEntityIter32 {
    uintptr_t world = 0ULL; // +0x00
    uintptr_t cur   = 0ULL; // +0x08
    uintptr_t end   = 0ULL; // +0x10
    uintptr_t aux   = 0ULL; // +0x18
};
static_assert(sizeof(FbEntityIter32) == 32, "FbEntityIter32 must be 32 bytes");

bool SehCallSafeReadPtr64(uintptr_t fn_addr, uintptr_t addr, uintptr_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnSafeReadPtr64>(fn_addr)(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0ULL;
        return false;
    }
}

bool SehCallSafeReadI32(uintptr_t fn_addr, uintptr_t addr, int32_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnSafeReadI32>(fn_addr)(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0;
        return false;
    }
}

bool SehCallSafeReadF32(uintptr_t fn_addr, uintptr_t addr, float* out) noexcept {
    __try {
        *out = reinterpret_cast<FnSafeReadF32>(fn_addr)(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0.0f;
        return false;
    }
}

bool SehCallSafeReadU8(uintptr_t fn_addr, uintptr_t addr, uint8_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnSafeReadU8>(fn_addr)(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0U;
        return false;
    }
}

bool SehReadRawU64(uintptr_t addr, uint64_t* out) noexcept {
    __try {
        *out = *reinterpret_cast<const volatile uint64_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0ULL;
        return false;
    }
}

bool SehReadRawU32(uintptr_t addr, uint32_t* out) noexcept {
    __try {
        *out = *reinterpret_cast<const volatile uint32_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0U;
        return false;
    }
}

bool SehReadRawU8(uintptr_t addr, uint8_t* out) noexcept {
    __try {
        *out = *reinterpret_cast<const volatile uint8_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0U;
        return false;
    }
}

bool SehCallGetRetreatSlot(uintptr_t fn_addr, uintptr_t cp, uintptr_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnGetRetreatSlot>(fn_addr)(cp);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0ULL;
        return false;
    }
}

bool SehCallPointInPolys(uintptr_t fn_addr, const void* polys, uint32_t count, const Vec3* pos, uint8_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnPointInPolys>(fn_addr)(polys, count, pos);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0U;
        return false;
    }
}

bool SehCallInActiveZone(uintptr_t fn_addr, const Vec3* pos, int32_t team_id, uint8_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnInActiveZone>(fn_addr)(pos, team_id);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 1U;
        return false;
    }
}

bool SehCallInCaptureZone(uintptr_t fn_addr, uintptr_t cap_ptr, const Vec3* pos, uint8_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnInCaptureZone>(fn_addr)(cap_ptr, pos);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0U;
        return false;
    }
}

bool SehCallIterInit(uintptr_t fn_addr, uintptr_t type_info, uintptr_t world, uintptr_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnIterInit>(fn_addr)(type_info, world);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0ULL;
        return false;
    }
}

bool SehCallIterNext(uintptr_t fn_addr, FbEntityIter32* iter, uintptr_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnIterNext>(fn_addr)(iter);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0ULL;
        return false;
    }
}

bool SehCallGetSpawnParentCP(uintptr_t fn_addr, uintptr_t sp, uintptr_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnGetSpawnParentCP>(fn_addr)(sp);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0ULL;
        return false;
    }
}

bool SehCallGetSpawnExactPos(uintptr_t fn_addr, uintptr_t sp, Vec3* out_pos, uint8_t* ok) noexcept {
    __try {
        *ok = reinterpret_cast<FnGetSpawnExactPos>(fn_addr)(sp, out_pos);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *ok = 0U;
        return false;
    }
}

bool SehCallIsSpawnValidTeam(uintptr_t fn_addr, uintptr_t sp, int32_t team_id, uint8_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnIsSpawnValidTeam>(fn_addr)(sp, team_id);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0U;
        return false;
    }
}

bool SehCallIsHqSpawnValid(uintptr_t fn_addr, uintptr_t sp, uint8_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnIsHqSpawnValid>(fn_addr)(sp);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0U;
        return false;
    }
}

bool SehCallIsSpawnBlocked(uintptr_t fn_addr, uintptr_t sp, int32_t team_id, uint8_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnIsSpawnBlocked>(fn_addr)(sp, team_id);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 1U;
        return false;
    }
}

bool SehCallGetPlayerSquadId(uintptr_t fn_addr, uintptr_t cp, int32_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnGetPlayerSquadId>(fn_addr)(cp);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0;
        return false;
    }
}

bool SehReadCandidateEntry(uintptr_t entry_addr, AliveCandidateUnit* out) noexcept {
    __try {
        const uintptr_t player  = *reinterpret_cast<const volatile uintptr_t*>(entry_addr + 0x00U);
        const uintptr_t soldier = *reinterpret_cast<const volatile uintptr_t*>(entry_addr + 0x08U);
        const float     px      = *reinterpret_cast<const volatile float*>(entry_addr + 0x10U);
        const float     py      = *reinterpret_cast<const volatile float*>(entry_addr + 0x14U);
        const float     pz      = *reinterpret_cast<const volatile float*>(entry_addr + 0x18U);
        const int32_t   team    = *reinterpret_cast<const volatile int32_t*>(entry_addr + 0x1CU);
        const uint8_t   alive   = *reinterpret_cast<const volatile uint8_t*>(entry_addr + OFF_CAND_ALIVE);
        if (alive == 0U || (team != 1 && team != 2) || !IsValidUserPtr(player) ||
            !std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz)) {
            return false;
        }
        out->player   = player;
        out->soldier  = IsValidUserPtr(soldier) ? soldier : 0ULL;
        out->pos.x    = px;
        out->pos.y    = py;
        out->pos.z    = pz;
        out->team     = team;
        out->squad_id = 0;
        out->alive    = alive;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehWriteRawU8(uintptr_t addr, uint8_t val) noexcept {
    __try {
        *reinterpret_cast<volatile uint8_t*>(addr) = val;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehWriteRawU32(uintptr_t addr, uint32_t val) noexcept {
    __try {
        *reinterpret_cast<volatile uint32_t*>(addr) = val;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehWriteRawU64(uintptr_t addr, uint64_t val) noexcept {
    __try {
        *reinterpret_cast<volatile uint64_t*>(addr) = val;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehWriteEntryYawFlags(uintptr_t entry, float yaw) noexcept {
    __try {
        *reinterpret_cast<volatile uint32_t*>(entry + OFF_ENTRY_YAW_FLAG) |= 1U;
        *reinterpret_cast<volatile uint8_t*>(entry + OFF_ENTRY_YAW_MASK)  &= 0xFCU;
        *reinterpret_cast<volatile float*>(entry + OFF_ENTRY_YAW_VAL)      = yaw;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehClearNav(BotNav* nav) noexcept {
    __try {
        // v2.1.1 红队修复 (BLOCKER-07): 严禁在后台异步 A* 寻路运行中 (search_started != 0) 裸写清槽撕裂内存！
        if (nav->search_started != 0U) {
            return false;
        }
        nav->point_count       = 0;
        nav->cur_wp_idx        = 0;
        nav->search_start_tick = 0ULL;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehCopyCString(uintptr_t addr, char* out_buf, size_t out_cap) noexcept {
    __try {
        const char* p = reinterpret_cast<const char*>(addr);
        size_t i = 0;
        for (; i + 1 < out_cap; ++i) {
            char c = p[i];
            out_buf[i] = c;
            if (c == '\0') return i > 0;
        }
        out_buf[out_cap - 1] = '\0';
        return i > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (out_cap > 0) out_buf[0] = '\0';
        return false;
    }
}

bool SehCallBotRaycast(uintptr_t fn_addr, int32_t bot_idx, const Vec3& start,
                       const Vec3& end, uintptr_t ignore_self,
                       uintptr_t target_entity, uint8_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnBotRaycast>(fn_addr)(bot_idx, &start, &end, ignore_self, target_entity);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 1U;
        return false;
    }
}

bool SehCallGetSoldierPos(uintptr_t fn_addr, uintptr_t soldier, Vec3* out_pos, uint8_t* ok) noexcept {
    __try {
        *ok = reinterpret_cast<FnGetSoldierPos>(fn_addr)(soldier, out_pos);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *ok = 0U;
        return false;
    }
}

bool SehCallSetBipod(uintptr_t fn_addr, int32_t bot_idx, uint8_t enable) noexcept {
    __try {
        (void)reinterpret_cast<FnSetBipodInput>(fn_addr)(bot_idx, enable);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehCallGetBipod(uintptr_t fn_addr, int32_t bot_idx, uintptr_t soldier, int32_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnGetBipodState>(fn_addr)(bot_idx, soldier);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = -1;
        return false;
    }
}

bool SehCallGetGrenadeInfo(uintptr_t fn_addr, uintptr_t soldier, int32_t bot_idx, void* out_buf, uint8_t* ok) noexcept {
    __try {
        *ok = reinterpret_cast<FnGetGrenadeInf>(fn_addr)(soldier, bot_idx, out_buf);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *ok = 0U;
        return false;
    }
}

bool SehCallGetBotPose(uintptr_t fn_addr, uintptr_t soldier, int32_t bot_idx, int32_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnGetBotPose>(fn_addr)(soldier, bot_idx);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = -1;
        return false;
    }
}

bool SehCallSetBotPose(uintptr_t fn_addr, uintptr_t soldier, int32_t bot_idx, int32_t pose, uint8_t* ok) noexcept {
    __try {
        *ok = reinterpret_cast<FnSetBotPose>(fn_addr)(soldier, bot_idx, pose);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *ok = 0U;
        return false;
    }
}

bool SehCallWeaponReady(uintptr_t fn_addr, uintptr_t weapon_firing, uint8_t* ok) noexcept {
    __try {
        *ok = reinterpret_cast<FnWeaponReady>(fn_addr)(weapon_firing);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *ok = 0U;
        return false;
    }
}

bool SehCallSetDigital(uintptr_t fn_addr, uintptr_t entry_input, uint32_t concept_id, uint8_t val) noexcept {
    __try {
        reinterpret_cast<FnSetDigital>(fn_addr)(entry_input, concept_id, val);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehCallGetCurWeapon(uintptr_t fn_addr, uintptr_t weapons_comp, uintptr_t* out) noexcept {
    __try {
        *out = reinterpret_cast<FnGetCurWeapon>(fn_addr)(weapons_comp);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0ULL;
        return false;
    }
}

int32_t SafeReadI32ViaAbi(uintptr_t base, uintptr_t addr) noexcept {
    if (!IsValidUserPtr(base) || !IsValidUserPtr(addr)) return 0;
    int32_t v = 0;
    if (!SehCallSafeReadI32(base + Abi().fn_safe_read_i32, addr, &v)) return 0;
    return v;
}

uint8_t SafeReadU8ViaAbi(uintptr_t base, uintptr_t addr) noexcept {
    if (!IsValidUserPtr(base) || !IsValidUserPtr(addr)) return 0U;
    uint8_t v = 0U;
    if (!SehCallSafeReadU8(base + Abi().fn_safe_read_u8, addr, &v)) return 0U;
    return v;
}

uintptr_t SafeReadPtr64ViaAbi(uintptr_t base, uintptr_t addr) noexcept {
    if (!IsValidUserPtr(base) || !IsValidUserPtr(addr)) return 0ULL;
    uintptr_t v = 0ULL;
    return SehCallSafeReadPtr64(base + Abi().fn_safe_read_ptr64, addr, &v) ? v : 0ULL;
}

uintptr_t ResolveBf1ExeBaseViaAbi(uintptr_t dinput8_base) noexcept {
    if (!IsValidUserPtr(dinput8_base)) return 0ULL;
    uint64_t v = 0ULL;
    if (SehReadRawU64(dinput8_base + Abi().rva_bf1_exe_base, &v) && IsValidUserPtr(v)) {
        return static_cast<uintptr_t>(v);
    }
    return 0ULL;
}

uintptr_t ResolveSc710Entry(uintptr_t base, int32_t bot_idx) noexcept {
    if (!IsValidUserPtr(base) || bot_idx < 0 || bot_idx >= MAX_BOTS) return 0ULL;
    uint64_t sc_base = 0ULL;
    const auto& abi = Abi();
    if (!SehReadRawU64(base + abi.rva_sc710_ptr, &sc_base) || !IsValidUserPtr(sc_base)) {
        return 0ULL;
    }
    const size_t stride = (abi.combat_state_stride >= 0x400U)
                          ? static_cast<size_t>(abi.combat_state_stride)
                          : STRIDE_COMBAT_STATE;
    const uintptr_t entry = static_cast<uintptr_t>(sc_base) + static_cast<size_t>(bot_idx) * stride;
    return IsValidUserPtr(entry) ? entry : 0ULL;
}

uintptr_t ResolveSupportStateEntry(uintptr_t base, int32_t bot_idx) noexcept {
    if (!IsValidUserPtr(base) || bot_idx < 0 || bot_idx >= MAX_BOTS) return 0ULL;
    uint64_t sup_base = 0ULL;
    if (!SehReadRawU64(base + Abi().rva_support_state_ptr, &sup_base) || !IsValidUserPtr(sup_base)) {
        return 0ULL;
    }
    const uintptr_t entry = static_cast<uintptr_t>(sup_base) + static_cast<size_t>(bot_idx) * STRIDE_SUPPORT_STATE;
    return IsValidUserPtr(entry) ? entry : 0ULL;
}

uintptr_t ResolveArmorResponseEntry(uintptr_t base, int32_t bot_idx) noexcept {
    if (!IsValidUserPtr(base) || bot_idx < 0 || bot_idx >= MAX_BOTS) return 0ULL;
    uint64_t arm_base = 0ULL;
    if (!SehReadRawU64(base + Abi().rva_armor_response_ptr, &arm_base) || !IsValidUserPtr(arm_base)) {
        return 0ULL;
    }
    const uintptr_t entry = static_cast<uintptr_t>(arm_base) + static_cast<size_t>(bot_idx) * STRIDE_ARMOR_RESPONSE;
    return IsValidUserPtr(entry) ? entry : 0ULL;
}

uintptr_t ResolveVehicleApproachEntry(uintptr_t base, int32_t bot_idx) noexcept {
    if (!IsValidUserPtr(base) || bot_idx < 0 || bot_idx >= MAX_BOTS) return 0ULL;
    uint64_t va_base = 0ULL;
    if (!SehReadRawU64(base + Abi().rva_vehicle_approach_ptr, &va_base) || !IsValidUserPtr(va_base)) {
        return 0ULL;
    }
    const uintptr_t entry = static_cast<uintptr_t>(va_base) + static_cast<size_t>(bot_idx) * STRIDE_VEHICLE_APPROACH;
    return IsValidUserPtr(entry) ? entry : 0ULL;
}

} // namespace

// ============================================================================
// LiveBf1Runtime (misaka v0.5 5161504 Alpha DINPUT8.dll 全量生产实现，数据驱动 ABI)
// ============================================================================

namespace {

constexpr DWORD kV05MinBaseImageSize = 0x08000000U; // >= 128MB virtual image

bool SehIsValidV05BasePe(uintptr_t base) noexcept {
    if (!IsValidUserPtr(base)) {
        return false;
    }
    __try {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0x40 || dos->e_lfanew > 0x1000) {
            return false;
        }
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
            base + static_cast<uintptr_t>(dos->e_lfanew));
        if (nt->Signature != IMAGE_NT_SIGNATURE) {
            return false;
        }
        if (nt->OptionalHeader.SizeOfImage < kV05MinBaseImageSize) {
            return false;
        }
        const DWORD ts = nt->FileHeader.TimeDateStamp;
        return (ts == 0x6B272CE1U || ts == 0x6B288950U);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

bool LiveBf1Runtime::IsValidBasePeForTest(uintptr_t base) noexcept {
    return SehIsValidV05BasePe(base);
}

LiveBf1Runtime::LiveBf1Runtime() noexcept {
    RefreshBase();
}

void LiveBf1Runtime::RefreshBase() noexcept {
    base_ = 0ULL;
    // 1. 优先查常见名称，但强制校验 >=128MB + v0.5/v0.5.1 PE TimeDateStamp 白名单，彻底穿透第三方薄壳代理 DINPUT8.dll
    static constexpr const wchar_t* kFastNames[] = {
        L"DINPUT8.dll", L"dinput8.dll", L"bf1bot.dll",
    };
    for (const wchar_t* nm : kFastNames) {
        HMODULE h = GetModuleHandleW(nm);
        if (h) {
            const uintptr_t va = reinterpret_cast<uintptr_t>(h);
            if (SehIsValidV05BasePe(va)) {
                base_ = va;
                return;
            }
        }
    }
    // 2. 兜底遍历本进程所有 >=128MB 模块（穿透任意改名底座，同时 PE 时间戳白名单屏蔽显卡驱动大 DLL）
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
    if (snap == INVALID_HANDLE_VALUE || snap == nullptr) {
        return;
    }
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    if (Module32FirstW(snap, &me)) {
        do {
            if (me.modBaseSize >= kV05MinBaseImageSize) {
                const uintptr_t va = reinterpret_cast<uintptr_t>(me.modBaseAddr);
                if (SehIsValidV05BasePe(va)) {
                    base_ = va;
                    break;
                }
            }
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
}

uint64_t LiveBf1Runtime::GetNowTick() const noexcept {
    if (!IsValidUserPtr(base_)) return 0ULL;
    uint64_t v = 0ULL;
    return SehReadRawU64(base_ + Abi().rva_global_tick, &v) ? v : 0ULL;
}

int32_t LiveBf1Runtime::GetBotCount() const noexcept {
    if (!IsValidUserPtr(base_)) return 0;
    uint32_t cnt = 0U;
    if (!SehReadRawU32(base_ + Abi().rva_bot_count, &cnt)) return 0;
    if (cnt > static_cast<uint32_t>(MAX_BOTS)) cnt = static_cast<uint32_t>(MAX_BOTS);
    return static_cast<int32_t>(cnt);
}

int32_t LiveBf1Runtime::GetGoalCount() const noexcept {
    if (!IsValidUserPtr(base_)) return 0;
    uint32_t cnt = 0U;
    if (!SehReadRawU32(base_ + Abi().rva_goal_count, &cnt)) return 0;
    if (cnt > static_cast<uint32_t>(MAX_GOALS)) cnt = static_cast<uint32_t>(MAX_GOALS);
    return static_cast<int32_t>(cnt);
}

bool LiveBf1Runtime::ReadGoal(int32_t goal_idx, GoalInfo& out, uint64_t& guard_skips) const noexcept {
    out = GoalInfo{};
    if (!IsValidUserPtr(base_) || goal_idx < 0 || goal_idx >= GetGoalCount()) {
        ++guard_skips;
        return false;
    }
    const uintptr_t entry = base_ + Abi().rva_goal_array + static_cast<size_t>(goal_idx) * STRIDE_GOAL_ENTRY;
    if (!IsValidUserPtr(entry)) {
        ++guard_skips;
        return false;
    }
    const uintptr_t cp = SafeReadPtr64(entry + 0x00U);
    out.id    = goal_idx;
    out.pos.x = SafeReadF32(entry + 0x08U);
    out.pos.y = SafeReadF32(entry + 0x0CU);
    out.pos.z = SafeReadF32(entry + 0x10U);
    if (!std::isfinite(out.pos.x) || !std::isfinite(out.pos.y) || !std::isfinite(out.pos.z)) {
        ++guard_skips;
        return false;
    }
    if (!IsValidUserPtr(cp)) {
        ++guard_skips;
        return false;
    }
    out.owner    = SafeReadI32ViaAbi(base_, cp + OFF_CAP_OWNER);
    out.progress = SafeReadF32(cp + OFF_CAP_PROGRESS);
    out.flags    = SafeReadU8ViaAbi(base_, cp + OFF_CAP_FLAGS);
    if (!std::isfinite(out.progress)) out.progress = 0.0f;
    out.valid    = ((out.flags & 0x12U) == 0x12U);
    return true;
}

uint64_t LiveBf1Runtime::ReadTeamGoalMask(int32_t team) const noexcept {
    if (!IsValidUserPtr(base_) || (team != 1 && team != 2)) return 0ULL;
    const auto& abi = Abi();
    uint64_t mask = 0ULL;
    const uintptr_t rva = (team == 1) ? abi.rva_team1_goal_mask : abi.rva_team2_goal_mask;
    if (SehReadRawU64(base_ + rva, &mask) && mask != 0ULL) {
        return mask;
    }
    uint64_t fallback = 0ULL;
    if (SehReadRawU64(base_ + abi.rva_team_goal_mask_fall, &fallback)) {
        return fallback;
    }
    return 0ULL;
}

bool LiveBf1Runtime::ReadBotSnapshot(int32_t bot_idx, BotSnapshot& out, uint64_t& guard_skips) const noexcept {
    out = BotSnapshot{};
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) {
        ++guard_skips;
        return false;
    }
    const auto& abi = Abi();
    const uintptr_t cp = SafeReadPtr64(base_ + abi.rva_client_player_ptrs + static_cast<size_t>(bot_idx) * 8U);
    if (!IsValidUserPtr(cp)) {
        ++guard_skips;
        return false;
    }
    const int32_t team = SafeReadI32ViaAbi(base_, cp + OFF_CP_TEAM);
    if (team != 1 && team != 2) {
        ++guard_skips;
        return false;
    }
    const uintptr_t soldier = SafeReadPtr64(cp + OFF_CP_SOLDIER);
    const uintptr_t veh_att = SafeReadPtr64(cp + OFF_CP_VEH_ATTACH);
    int32_t raw_squad = V04ReadPlayerSquadId(base_, cp, -1);
    if (raw_squad <= 0) {
        constexpr uintptr_t OFF_CP_SQUAD_ID = 0x1F44U;
        raw_squad = SafeReadI32ViaAbi(base_, cp + OFF_CP_SQUAD_ID);
    }
    out.bot_idx    = bot_idx;
    out.team       = team;
    out.squad_id   = (raw_squad >= 1 && raw_squad <= 32) ? static_cast<uint32_t>(raw_squad) : 0U;
    out.bot_class  = ReadBotClass(bot_idx);
    out.in_vehicle = (IsValidUserPtr(veh_att) && veh_att != soldier);
    out.valid      = true;

    if (IsValidUserPtr(soldier)) {
        const uintptr_t hc = SafeReadPtr64(soldier + OFF_SOLDIER_HEALTH_COMP);
        const float hp = IsValidUserPtr(hc) ? SafeReadF32(hc + OFF_HEALTH_COMP_HP) : 0.0f;
        out.alive = (std::isfinite(hp) && hp > 0.0f);

        Vec3 pos{};
        uint8_t ok = 0U;
        if (SehCallGetSoldierPos(base_ + abi.fn_get_soldier_pos, soldier, &pos, &ok) && ok != 0U &&
            std::isfinite(pos.x) && std::isfinite(pos.y) && std::isfinite(pos.z)) {
            out.pos = pos;
        }
    }

    const float yaw = SafeReadF32(base_ + abi.rva_entry_input_array +
                                  static_cast<size_t>(bot_idx) * STRIDE_ENTRY_INPUT + OFF_ENTRY_YAW_VAL);
    if (std::isfinite(yaw)) out.yaw = yaw;

    const uintptr_t sc = ResolveSc710Entry(base_, bot_idx);
    if (sc != 0ULL) {
        out.visible = SafeReadU8ViaAbi(base_, sc + OFF_CS_VISIBLE);
        const uintptr_t tgt_s = SafeReadPtr64(sc + OFF_CS_TARGET_SOLDIER);
        out.combat_state = IsValidUserPtr(tgt_s) ? 1U : 0U;
        if (out.combat_state != 0U) {
            Vec3 aim{};
            aim.x = SafeReadF32(sc + OFF_CS_BONE_AIM_POS);
            aim.y = SafeReadF32(sc + OFF_CS_BONE_AIM_POS + 4U);
            aim.z = SafeReadF32(sc + OFF_CS_BONE_AIM_POS + 8U);
            if (std::isfinite(aim.x) && std::isfinite(aim.y) && std::isfinite(aim.z)) {
                out.combat_target_pos = aim;
            }
        }
    }
    return true;
}

BotNav* LiveBf1Runtime::GetBotNav(int32_t bot_idx, uint64_t& guard_skips) const noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) {
        ++guard_skips;
        return nullptr;
    }
    const auto& abi = Abi();
    uint64_t nav_base = 0ULL;
    if (!SehReadRawU64(base_ + abi.rva_botnav_ptr, &nav_base) || !IsValidUserPtr(nav_base)) {
        ++guard_skips;
        return nullptr;
    }
    const size_t stride = (abi.bot_nav_stride >= 0x3000U)
                          ? static_cast<size_t>(abi.bot_nav_stride)
                          : STRIDE_BOT_NAV;
    const intptr_t pre_delta = static_cast<intptr_t>(abi.bot_nav_pre_delta);
    const uintptr_t raw_entry = static_cast<uintptr_t>(nav_base) + static_cast<size_t>(bot_idx) * stride;
    const uintptr_t entry = static_cast<uintptr_t>(static_cast<intptr_t>(raw_entry) + pre_delta);
    if (!IsValidUserPtr(raw_entry) || !IsValidUserPtr(raw_entry + stride - 1U) ||
        !IsValidUserPtr(entry) || !IsValidUserPtr(entry + sizeof(BotNav) - 1U)) {
        ++guard_skips;
        return nullptr;
    }
    return reinterpret_cast<BotNav*>(entry);
}

void LiveBf1Runtime::ClearBotPath(int32_t bot_idx, int32_t /*flag*/) noexcept {
    uint64_t dummy = 0ULL;
    BotNav* nav = GetBotNav(bot_idx, dummy);
    if (nav) (void)SehClearNav(nav);
}

void LiveBf1Runtime::SetDigitalInput(int32_t bot_idx, uint32_t concept_id, uint8_t val) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return;
    const uintptr_t bf1_base = GetBf1ExeBase();
    if (!IsValidUserPtr(bf1_base)) return;
    const uintptr_t entry = base_ + Abi().rva_entry_input_array + static_cast<size_t>(bot_idx) * STRIDE_ENTRY_INPUT;
    const uintptr_t fn_addr = bf1_base + OFF_BF1_FN_SET_CONCEPT_D;
    if (!IsValidUserPtr(entry) || !IsValidUserPtr(fn_addr)) return;
    (void)SehCallSetDigital(fn_addr, entry, concept_id, val);
}

void LiveBf1Runtime::WriteEntryYaw(int32_t bot_idx, float yaw) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS || !std::isfinite(yaw)) return;
    const uintptr_t entry = base_ + Abi().rva_entry_input_array + static_cast<size_t>(bot_idx) * STRIDE_ENTRY_INPUT;
    if (!IsValidUserPtr(entry)) return;
    (void)SehWriteEntryYawFlags(entry, yaw);
}

void LiveBf1Runtime::WriteEntryZoomLevel(int32_t bot_idx, int32_t zoom_level) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return;
    if (zoom_level < 0 || zoom_level > 2) return;
    const uintptr_t bf1_base = GetBf1ExeBase();
    if (!IsValidUserPtr(bf1_base)) return;
    const uint32_t sub_off = static_cast<uint32_t>(SafeReadI32ViaAbi(base_, bf1_base + OFF_BF1_ENTRY_SUB_OFF_VAR));
    if (sub_off == 0U || sub_off > 0xE00U) return;
    const uintptr_t sub = base_ + Abi().rva_entry_input_array +
                          static_cast<size_t>(bot_idx) * STRIDE_ENTRY_INPUT + sub_off;
    if (!IsValidUserPtr(sub)) return;
    (void)SehWriteRawU32(sub + 0xE4U, static_cast<uint32_t>(zoom_level));
    (void)SehWriteRawU32(sub + 0xE8U, static_cast<uint32_t>(zoom_level));
}

uintptr_t LiveBf1Runtime::GetBf1ExeBase() const noexcept {
    if (!IsValidUserPtr(base_)) return 0ULL;
    uint64_t v = 0ULL;
    return SehReadRawU64(base_ + Abi().rva_bf1_exe_base, &v) ? static_cast<uintptr_t>(v) : 0ULL;
}

uintptr_t LiveBf1Runtime::SafeReadPtr64(uintptr_t addr) const noexcept {
    if (!IsValidUserPtr(base_) || !IsValidUserPtr(addr)) return 0ULL;
    uintptr_t v = 0ULL;
    return SehCallSafeReadPtr64(base_ + Abi().fn_safe_read_ptr64, addr, &v) ? v : 0ULL;
}

float LiveBf1Runtime::SafeReadF32(uintptr_t addr) const noexcept {
    if (!IsValidUserPtr(base_) || !IsValidUserPtr(addr)) return 0.0f;
    float v = 0.0f;
    return SehCallSafeReadF32(base_ + Abi().fn_safe_read_f32, addr, &v) ? v : 0.0f;
}

int32_t LiveBf1Runtime::ReadBotClass(int32_t bot_idx) const noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return 0;
    const int32_t cls = SafeReadI32ViaAbi(base_, base_ + Abi().rva_bot_class_array + static_cast<size_t>(bot_idx) * 4U);
    return (cls >= 0 && cls <= 3) ? cls : 0;
}

int32_t LiveBf1Runtime::ReadBotRank(int32_t bot_idx) const noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return 0;
    uint32_t raw = 0U;
    const uintptr_t addr = base_ + Abi().rva_bot_rank_table + static_cast<size_t>(bot_idx) * STRIDE_BOT_RANK;
    if (!SehReadRawU32(addr, &raw)) return 0;
    const int32_t rank = static_cast<int32_t>(raw);
    if (rank < BOT_RANK_MIN || rank > BOT_RANK_MAX) return 0;
    return ApplyBotVirtualRankDelta(bot_idx, rank);
}

void LiveBf1Runtime::WriteBotRank(int32_t bot_idx, int32_t rank) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return;
    if (rank < BOT_RANK_MIN) rank = BOT_RANK_MIN;
    if (rank > BOT_RANK_MAX) rank = BOT_RANK_MAX;
    const uintptr_t addr = base_ + Abi().rva_bot_rank_table + static_cast<size_t>(bot_idx) * STRIDE_BOT_RANK;
    (void)SehWriteRawU32(addr, static_cast<uint32_t>(rank));
}

uint8_t LiveBf1Runtime::ReadSniperFlag(int32_t bot_idx) const noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return 0U;
    const uintptr_t entry = base_ + Abi().rva_sniper_cache_array + static_cast<size_t>(bot_idx) * STRIDE_SNIPER_CACHE;
    const int32_t role = SafeReadI32ViaAbi(base_, entry + 0x08U);
    return (role == 3) ? 1U : 0U;
}

bool LiveBf1Runtime::ReadWeaponAssetName(int32_t bot_idx, int32_t slot_idx, char* out_buf, size_t out_cap) const noexcept {
    if (!out_buf || out_cap == 0U) return false;
    out_buf[0] = '\0';
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS || slot_idx < 0 || slot_idx >= 16) {
        return false;
    }
    const uintptr_t slot_addr = base_ + Abi().rva_weapon_asset_table +
                                static_cast<size_t>(bot_idx * 16 + slot_idx) * 8U;
    const uintptr_t asset = SafeReadPtr64(slot_addr);
    if (!IsValidUserPtr(asset)) return false;
    const uintptr_t name_ptr = SafeReadPtr64(asset + OFF_ASSET_NAME_PTR);
    if (!IsValidUserPtr(name_ptr)) return false;
    return SehCopyCString(name_ptr, out_buf, out_cap);
}

uint32_t LiveBf1Runtime::GetBotRaycastBudget(int32_t bot_idx) const noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return 0U;
    uint32_t v = 0U;
    return SehReadRawU32(base_ + Abi().rva_bot_ray_budget_arr + static_cast<size_t>(bot_idx) * 4U, &v) ? v : 0U;
}

uint8_t LiveBf1Runtime::IsRaycastBudgetExhausted() const noexcept {
    if (!IsValidUserPtr(base_)) return 0U;
    uint32_t rem = 0U;
    if (!SehReadRawU32(base_ + Abi().rva_global_ray_budget, &rem)) return 0U;
    return (rem == 0U) ? 1U : 0U;
}

uint8_t LiveBf1Runtime::BotRaycastClear(int32_t bot_idx, const Vec3& start, const Vec3& end,
                                        uintptr_t ignore_self, uintptr_t target_entity) noexcept {
    if (!IsValidUserPtr(base_)) return 1U;
    uint8_t out = 1U;
    (void)SehCallBotRaycast(base_ + Abi().fn_bot_raycast_clear, bot_idx, start, end, ignore_self, target_entity, &out);
    return out;
}

void LiveBf1Runtime::LogCombatContact(uint32_t, uint32_t, float, uint32_t, uint32_t, float,
                                      uint32_t, uint32_t, uint32_t, int32_t, uint32_t,
                                      uint32_t, uint32_t, uint32_t) noexcept {}

uintptr_t LiveBf1Runtime::ReadBotSoldierPtr(int32_t bot_idx) const noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return 0ULL;
    const uintptr_t cp = SafeReadPtr64(base_ + Abi().rva_client_player_ptrs + static_cast<size_t>(bot_idx) * 8U);
    if (!IsValidUserPtr(cp)) return 0ULL;
    const uintptr_t soldier = SafeReadPtr64(cp + OFF_CP_SOLDIER);
    return IsValidUserPtr(soldier) ? soldier : 0ULL;
}

float LiveBf1Runtime::ReadBotHealth(int32_t bot_idx) const noexcept {
    const uintptr_t soldier = ReadBotSoldierPtr(bot_idx);
    if (!IsValidUserPtr(soldier)) return 0.0f;
    const uintptr_t hc = SafeReadPtr64(soldier + OFF_SOLDIER_HEALTH_COMP);
    if (!IsValidUserPtr(hc)) return 0.0f;
    const float hp = SafeReadF32(hc + OFF_HEALTH_COMP_HP);
    return std::isfinite(hp) ? hp : 0.0f;
}

bool LiveBf1Runtime::IsNativeTacticalActionActive(int32_t bot_idx, uint64_t /*now_tick*/,
                                                  bool& out_is_armor, bool& out_is_approach) const noexcept {
    out_is_armor    = false;
    out_is_approach = false;
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return false;

    const uintptr_t arm = ResolveArmorResponseEntry(base_, bot_idx);
    if (arm != 0ULL) {
        const uintptr_t veh = SafeReadPtr64(arm + OFF_ARMOR_TARGET_VEH);
        const uintptr_t wep = SafeReadPtr64(arm + OFF_ARMOR_TARGET);
        const uint32_t act  = static_cast<uint32_t>(SafeReadI32ViaAbi(base_, arm + OFF_ARMOR_ACTION));
        const uint8_t sb    = SafeReadU8ViaAbi(base_, arm + OFF_ARMOR_NEED_SWITCHBACK);
        if (((IsValidUserPtr(veh) || IsValidUserPtr(wep)) && act != 0U) || sb != 0U) {
            out_is_armor = true;
            return true;
        }
    }

    const uintptr_t sup = ResolveSupportStateEntry(base_, bot_idx);
    if (sup != 0ULL) {
        const uint32_t kind  = static_cast<uint32_t>(SafeReadI32ViaAbi(base_, sup + OFF_SUP_KIND));
        const uint32_t phase = static_cast<uint32_t>(SafeReadI32ViaAbi(base_, sup + OFF_SUP_PHASE));
        if (kind != 0U) {
            if (phase == 1U || phase == 2U) {
                return true;
            }
            if (phase == 0U && (kind == 1U || kind == 2U || kind == 3U)) {
                if (SafeReadU8ViaAbi(base_, sup + OFF_SUP_MOVE_ACTIVE) != 0U) {
                    out_is_approach = true;
                    return true;
                }
            }
        }
    }

    const uintptr_t va = ResolveVehicleApproachEntry(base_, bot_idx);
    if (va != 0ULL && IsValidUserPtr(SafeReadPtr64(va))) {
        return true;
    }
    return false;
}

bool LiveBf1Runtime::ClampSupportCooldown(int32_t bot_idx, uint64_t now_tick, uint64_t max_cd_ticks) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS || max_cd_ticks == 0ULL) return false;
    const uintptr_t sup = ResolveSupportStateEntry(base_, bot_idx);
    if (sup == 0ULL) return false;
    bool clamped = false;
    const uint64_t target_ts = now_tick + max_cd_ticks;
    const uint64_t upper_ts  = now_tick + 420ULL;
    uint64_t cd_heal = 0ULL;
    if (SehReadRawU64(sup + OFF_SUP_CD_HEAL, &cd_heal) && cd_heal > target_ts && cd_heal <= upper_ts) {
        if (SehWriteRawU64(sup + OFF_SUP_CD_HEAL, target_ts)) clamped = true;
    }
    uint64_t cd_ammo = 0ULL;
    if (SehReadRawU64(sup + OFF_SUP_CD_AMMO, &cd_ammo) && cd_ammo > target_ts && cd_ammo <= upper_ts) {
        if (SehWriteRawU64(sup + OFF_SUP_CD_AMMO, target_ts)) clamped = true;
    }
    return clamped;
}

int32_t LiveBf1Runtime::ReadBotPose(int32_t bot_idx) const noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return -1;
    const uintptr_t soldier = ReadBotSoldierPtr(bot_idx);
    if (!IsValidUserPtr(soldier)) return -1;
    int32_t pose = -1;
    if (!SehCallGetBotPose(base_ + Abi().fn_get_bot_pose, soldier, bot_idx, &pose)) return -1;
    return (pose >= 0 && pose <= 2) ? pose : -1;
}

bool LiveBf1Runtime::RequestBotPose(int32_t bot_idx, int32_t pose) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS || pose < 0 || pose > 2) return false;
    const uintptr_t soldier = ReadBotSoldierPtr(bot_idx);
    if (!IsValidUserPtr(soldier)) return false;
    uint8_t ok = 0U;
    return SehCallSetBotPose(base_ + Abi().fn_set_bot_pose, soldier, bot_idx, pose, &ok) && (ok != 0U);
}

void LiveBf1Runtime::SetBipodInput(int32_t bot_idx, uint8_t enable) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return;
    (void)SehCallSetBipod(base_ + Abi().fn_set_bipod_input, bot_idx, enable);
}

bool LiveBf1Runtime::IsNativeBipodSupported(int32_t bot_idx, uintptr_t /*weapon_ptr*/) const noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
    const uintptr_t soldier = ReadBotSoldierPtr(bot_idx);
    if (!IsValidUserPtr(soldier)) return false;
    int32_t state = -1;
    if (SehCallGetBipod(base_ + Abi().fn_get_bipod_state, bot_idx, soldier, &state) && state >= 0) {
        return state > 0;
    }
    const uintptr_t bf1_base = GetBf1ExeBase();
    if (!IsValidUserPtr(bf1_base)) return false;
    if (SafeReadPtr64(soldier) != bf1_base + OFF_BF1_SOLDIER_VTABLE) return false;
    const uintptr_t raw = SafeReadPtr64(soldier + 0x538ULL);
    if (!IsValidUserPtr(raw) || raw <= 0x58ULL) return false;
    const uintptr_t comp = raw - 0x58ULL;
    return SafeReadU8ViaAbi(base_, comp + 0x70ULL) == 1U;
}

bool LiveBf1Runtime::IsSoldierSpotted(uintptr_t soldier) const noexcept {
    const uintptr_t bf1_base = GetBf1ExeBase();
    if (!IsValidUserPtr(base_) || !IsValidUserPtr(soldier) || !IsValidUserPtr(bf1_base)) return false;
    if (SafeReadPtr64(soldier) != bf1_base + OFF_BF1_SOLDIER_VTABLE) return false;
    const uintptr_t coll = SafeReadPtr64(soldier + 0x38ULL);
    if (!IsValidUserPtr(coll)) return false;
    const uint8_t raw_cnt = SafeReadU8ViaAbi(base_, coll + 8ULL);
    const uint32_t cnt = (raw_cnt > 128U) ? 128U : static_cast<uint32_t>(raw_cnt);
    const uintptr_t target_vt = bf1_base + OFF_BF1_SPOTTING_COMP_VT;
    for (uint32_t i = 0U; i < cnt; ++i) {
        const uintptr_t comp = SafeReadPtr64(coll + 0x20ULL + static_cast<uintptr_t>(i) * 0x20ULL);
        if (!IsValidUserPtr(comp)) continue;
        if (SafeReadPtr64(comp) == target_vt && SafeReadPtr64(comp + 8ULL) == coll) {
            const uint32_t spot_type = static_cast<uint32_t>(SafeReadI32ViaAbi(base_, comp + 0x74ULL));
            if (spot_type == 0U) return false;
            const float spot_rem = SafeReadF32(comp + 0x70ULL);
            return std::isfinite(spot_rem) && (spot_rem > 0.0f);
        }
    }
    return false;
}

bool LiveBf1Runtime::ReadSupportTaskView(int32_t bot_idx, SupportTaskView& out) const noexcept {
    out = SupportTaskView{};
    const uintptr_t entry = ResolveSupportStateEntry(base_, bot_idx);
    if (entry == 0ULL) return false;
    out.kind            = static_cast<uint32_t>(SafeReadI32ViaAbi(base_, entry + OFF_SUP_KIND));
    out.phase           = static_cast<uint32_t>(SafeReadI32ViaAbi(base_, entry + OFF_SUP_PHASE));
    uint64_t st_tick    = 0ULL;
    (void)SehReadRawU64(entry + OFF_SUP_TASK_START_TICK, &st_tick);
    out.task_start_tick = st_tick;
    out.ammo_consumed   = SafeReadU8ViaAbi(base_, entry + OFF_SUP_AMMO_CONSUMED);
    out.target_pos.x    = SafeReadF32(entry + OFF_SUP_TARGET_POS);
    out.target_pos.y    = SafeReadF32(entry + OFF_SUP_TARGET_POS + 4U);
    out.target_pos.z    = SafeReadF32(entry + OFF_SUP_TARGET_POS + 8U);
    return true;
}

bool LiveBf1Runtime::WriteSupportPhase(int32_t bot_idx, uint32_t new_phase) noexcept {
    const uintptr_t entry = ResolveSupportStateEntry(base_, bot_idx);
    if (entry == 0ULL) return false;
    return SehWriteRawU32(entry + OFF_SUP_PHASE, new_phase);
}

bool LiveBf1Runtime::WriteSupportFlareCooldown(int32_t bot_idx, uint64_t new_cd_tick) noexcept {
    const uintptr_t entry = ResolveSupportStateEntry(base_, bot_idx);
    if (entry == 0ULL) return false;
    return SehWriteRawU64(entry + OFF_SUP_CD_FLARE, new_cd_tick);
}

bool LiveBf1Runtime::HasSmokeGrenadeReady(int32_t bot_idx) const noexcept {
    GrenadeInfo gi{};
    return ReadGrenadeInfo(bot_idx, gi) && gi.valid && gi.gtype == 5 && (gi.clip > 0 || gi.reserve > 0);
}

bool LiveBf1Runtime::TriggerNativeSmokeBoost(int32_t bot_idx) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
    const auto& abi = Abi();
    const bool ok_flag = SehWriteRawU8(base_ + abi.rva_smoke_boost_flag + static_cast<size_t>(bot_idx), 1U);
    uint64_t g_base = 0ULL;
    if (SehReadRawU64(base_ + abi.rva_grenade_state_ptr, &g_base) && IsValidUserPtr(g_base)) {
        const uintptr_t gs = static_cast<uintptr_t>(g_base) + static_cast<size_t>(bot_idx) * STRIDE_GRENADE_STATE;
        const uint64_t now = GetNowTick();
        uint64_t cd = 0ULL;
        if (SehReadRawU64(gs + 0x20U, &cd) && cd > now) {
            (void)SehWriteRawU64(gs + 0x20U, now);
        }
    }
    return ok_flag;
}

uintptr_t LiveBf1Runtime::ReadBotTargetPlayer(int32_t bot_idx) const noexcept {
    const uintptr_t sc = ResolveSc710Entry(base_, bot_idx);
    if (sc == 0ULL) return 0ULL;
    const uintptr_t p = SafeReadPtr64(sc + OFF_CS_TARGET_PLAYER);
    return IsValidUserPtr(p) ? p : 0ULL;
}

uintptr_t LiveBf1Runtime::ReadBotActiveWeaponPtr(int32_t bot_idx) const noexcept {
    const uintptr_t bf1_base = GetBf1ExeBase();
    if (!IsValidUserPtr(bf1_base)) return 0ULL;
    const uintptr_t soldier = ReadBotSoldierPtr(bot_idx);
    if (!IsValidUserPtr(soldier)) return 0ULL;
    const uintptr_t wcomp = SafeReadPtr64(soldier + OFF_SOLDIER_WEAPONS_COMP);
    if (!IsValidUserPtr(wcomp)) return 0ULL;
    const uintptr_t vt = SafeReadPtr64(wcomp);
    if (vt != bf1_base + OFF_BF1_WEAPONS_COMP_VT) return 0ULL;
    uintptr_t csw = 0ULL;
    if (!SehCallGetCurWeapon(bf1_base + OFF_BF1_FN_GET_CUR_WEAP, wcomp, &csw)) return 0ULL;
    return IsValidUserPtr(csw) ? csw : 0ULL;
}

bool LiveBf1Runtime::ReadSlotWeaponInfo(int32_t bot_idx, int32_t slot_idx,
                                        uintptr_t& out_csw_ptr, int32_t& out_clip, int32_t& out_reserve) const noexcept {
    out_csw_ptr = 0ULL;
    out_clip    = 0;
    out_reserve = 0;
    if (slot_idx < 0 || slot_idx >= 16) return false;
    const uintptr_t bf1_base = GetBf1ExeBase();
    if (!IsValidUserPtr(bf1_base)) return false;
    const uintptr_t soldier = ReadBotSoldierPtr(bot_idx);
    if (!IsValidUserPtr(soldier)) return false;
    const uintptr_t wcomp = SafeReadPtr64(soldier + OFF_SOLDIER_WEAPONS_COMP);
    if (!IsValidUserPtr(wcomp)) return false;
    const uintptr_t vec_begin = SafeReadPtr64(wcomp + OFF_WCOMP_VEC_BEGIN);
    const uintptr_t vec_end   = SafeReadPtr64(wcomp + OFF_WCOMP_VEC_END);
    if (!IsValidUserPtr(vec_begin) || !IsValidUserPtr(vec_end) || vec_end <= vec_begin) return false;
    const size_t count = static_cast<size_t>((vec_end - vec_begin) / 8U);
    if (static_cast<size_t>(slot_idx) >= count || count > 32U) return false;
    const uintptr_t csw = SafeReadPtr64(vec_begin + static_cast<size_t>(slot_idx) * 8U);
    if (!IsValidUserPtr(csw)) return false;
    const uintptr_t cw = SafeReadPtr64(csw + OFF_CSW_CLIENT_WEAPON);
    if (!IsValidUserPtr(cw)) return false;
    const uintptr_t wf = SafeReadPtr64(cw + OFF_CW_WEAPON_FIRING);
    if (!IsValidUserPtr(wf)) return false;
    const uintptr_t wf_vt = SafeReadPtr64(wf);
    if (wf_vt != bf1_base + OFF_BF1_WF_VTABLE && wf_vt != bf1_base + OFF_BF1_WF_VTABLE_LEGACY) return false;
    out_csw_ptr = csw;
    out_clip    = SafeReadI32ViaAbi(base_, wf + OFF_WF_CLIP);
    out_reserve = SafeReadI32ViaAbi(base_, wf + OFF_WF_RESERVE);
    return true;
}

bool LiveBf1Runtime::PulseWeaponSlot(int32_t bot_idx, int32_t slot_idx) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
    uint32_t concept_id = 0U;
    switch (slot_idx) {
        case 0: concept_id = CONCEPT_WEAPON_SLOT_0; break;
        case 1: concept_id = CONCEPT_WEAPON_SLOT_1; break;
        case 2: concept_id = CONCEPT_WEAPON_SLOT_2; break;
        case 5: concept_id = CONCEPT_WEAPON_SLOT_5; break;
        default: return false;
    }
    const uintptr_t bf1_base = GetBf1ExeBase();
    if (!IsValidUserPtr(bf1_base)) return false;
    const uintptr_t entry = base_ + Abi().rva_entry_input_array + static_cast<size_t>(bot_idx) * STRIDE_ENTRY_INPUT;
    if (!IsValidUserPtr(entry)) return false;
    const bool ok1 = SehCallSetDigital(bf1_base + OFF_BF1_FN_INPUT_BOOL1, entry, concept_id, 1U);
    const bool ok2 = SehCallSetDigital(bf1_base + OFF_BF1_FN_INPUT_BOOL2, entry, concept_id, 1U);
    return ok1 && ok2;
}

void LiveBf1Runtime::DeferNativeArmorAndSupport(int32_t bot_idx, uint64_t until_tick) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return;
    const uintptr_t arm = ResolveArmorResponseEntry(base_, bot_idx);
    if (arm != 0ULL) {
        uint64_t cur = 0ULL;
        if (SehReadRawU64(arm + OFF_ARMOR_SCAN_NEXT, &cur) && cur < until_tick) {
            (void)SehWriteRawU64(arm + OFF_ARMOR_SCAN_NEXT, until_tick);
        }
        if (SehReadRawU64(arm + OFF_ARMOR_SWITCH_CD, &cur) && cur < until_tick) {
            (void)SehWriteRawU64(arm + OFF_ARMOR_SWITCH_CD, until_tick);
        }
    }
    const uintptr_t sup = ResolveSupportStateEntry(base_, bot_idx);
    if (sup != 0ULL) {
        uint64_t cur = 0ULL;
        if (SehReadRawU64(sup + OFF_SUP_SCAN_NEXT, &cur) && cur < until_tick) {
            (void)SehWriteRawU64(sup + OFF_SUP_SCAN_NEXT, until_tick);
        }
    }
}

bool LiveBf1Runtime::SetGrenadeThrowInput(int32_t bot_idx, bool pressed) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
    const uintptr_t bf1_base = GetBf1ExeBase();
    if (!IsValidUserPtr(bf1_base)) return false;
    const uintptr_t entry = base_ + Abi().rva_entry_input_array + static_cast<size_t>(bot_idx) * STRIDE_ENTRY_INPUT;
    if (!IsValidUserPtr(entry)) return false;
    const uint8_t v = pressed ? 1U : 0U;
    (void)SehCallSetDigital(bf1_base + OFF_BF1_FN_INPUT_BOOL1, entry, CONCEPT_GRENADE_THROW, v);
    return SehCallSetDigital(bf1_base + OFF_BF1_FN_INPUT_BOOL2, entry, CONCEPT_GRENADE_THROW, v);
}

void LiveBf1Runtime::MuteNativeSmoke(int32_t bot_idx, uint64_t now_tick) noexcept {
    MuteNativeGrenade(bot_idx, now_tick);
}

void LiveBf1Runtime::MuteNativeArmor(int32_t bot_idx, uint64_t now_tick) noexcept {
    const uintptr_t arm = ResolveArmorResponseEntry(base_, bot_idx);
    if (arm != 0ULL) {
        (void)SehWriteRawU64(arm + OFF_ARMOR_SCAN_NEXT, now_tick + 300ULL);
    }
}

void LiveBf1Runtime::MuteNativeFlare(int32_t bot_idx, uint64_t now_tick) noexcept {
    const uintptr_t sup = ResolveSupportStateEntry(base_, bot_idx);
    if (sup != 0ULL) {
        (void)SehWriteRawU64(sup + OFF_SUP_CD_FLARE, now_tick + 300ULL);
    }
}

bool LiveBf1Runtime::IsWeaponReady(int32_t bot_idx, int32_t slot_idx) const noexcept {
    const uintptr_t bf1_base = GetBf1ExeBase();
    if (!IsValidUserPtr(bf1_base)) return false;
    uintptr_t csw = 0ULL;
    int32_t clip = 0, res = 0;
    if (!ReadSlotWeaponInfo(bot_idx, slot_idx, csw, clip, res) || !IsValidUserPtr(csw)) return false;
    if (clip <= 0 && res <= 0) return false;
    const uintptr_t cw = SafeReadPtr64(csw + OFF_CSW_CLIENT_WEAPON);
    const uintptr_t wf = IsValidUserPtr(cw) ? SafeReadPtr64(cw + OFF_CW_WEAPON_FIRING) : 0ULL;
    if (!IsValidUserPtr(wf)) return false;
    uint8_t ready = 0U;
    return SehCallWeaponReady(bf1_base + OFF_BF1_FN_WEAPON_READY, wf, &ready) && (ready != 0U);
}

bool LiveBf1Runtime::ReadSlotWeaponBallistics(int32_t bot_idx, int32_t slot_idx,
                                              float& out_speed, float& out_gravity) const noexcept {
    out_speed   = 120.0f;
    out_gravity = 9.81f;
    uintptr_t csw = 0ULL;
    int32_t clip = 0, res = 0;
    if (!ReadSlotWeaponInfo(bot_idx, slot_idx, csw, clip, res)) return false;
    const uintptr_t cw  = SafeReadPtr64(csw + OFF_CSW_CLIENT_WEAPON);
    const uintptr_t wf  = IsValidUserPtr(cw)  ? SafeReadPtr64(cw + OFF_CW_WEAPON_FIRING) : 0ULL;
    const uintptr_t wfd = IsValidUserPtr(wf)  ? SafeReadPtr64(wf + OFF_WF_FIRING_DATA)   : 0ULL;
    const uintptr_t ffd = IsValidUserPtr(wfd) ? SafeReadPtr64(wfd + OFF_WFD_FIRING_FUNC_DATA) : 0ULL;
    if (!IsValidUserPtr(ffd)) return false;
    const float vx = SafeReadF32(ffd + OFF_FFD_INITIAL_SPEED);
    const float vy = SafeReadF32(ffd + OFF_FFD_INITIAL_SPEED + 4U);
    const float vz = SafeReadF32(ffd + OFF_FFD_INITIAL_SPEED + 8U);
    const float spd = std::sqrt(vx * vx + vy * vy + vz * vz);
    if (std::isfinite(spd) && spd > 1.0f && spd < 3000.0f) {
        out_speed = spd;
    }
    const uintptr_t proj = SafeReadPtr64(ffd + OFF_FFD_PROJ_DATA);
    if (IsValidUserPtr(proj)) {
        const float g = std::fabs(SafeReadF32(proj + OFF_PROJ_GRAVITY));
        if (std::isfinite(g) && g >= 0.0f && g < 100.0f) {
            out_gravity = g;
        }
    }
    return true;
}

int32_t LiveBf1Runtime::ReadVehicleTargets(VehicleTarget* /*out_buf*/, int32_t /*max_count*/) const noexcept {
    return 0;
}

bool LiveBf1Runtime::SupportsCustomVehicleTargets() const noexcept {
    return false;
}

void LiveBf1Runtime::MuteNativeGrenade(int32_t bot_idx, uint64_t now_tick) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return;
    uint64_t g_base = 0ULL;
    if (!SehReadRawU64(base_ + Abi().rva_grenade_state_ptr, &g_base) || !IsValidUserPtr(g_base)) return;
    const uintptr_t gs = static_cast<uintptr_t>(g_base) + static_cast<size_t>(bot_idx) * STRIDE_GRENADE_STATE;
    (void)SehWriteRawU64(gs + 0x20U, now_tick + 300ULL);
}

bool LiveBf1Runtime::ReadGrenadeInfo(int32_t bot_idx, GrenadeInfo& out) const noexcept {
    out = GrenadeInfo{};
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
    const uintptr_t soldier = ReadBotSoldierPtr(bot_idx);
    if (!IsValidUserPtr(soldier)) return false;

    alignas(16) uint8_t raw[0x40]{};
    uint8_t ok = 0U;
    if (!SehCallGetGrenadeInfo(base_ + Abi().fn_get_grenade_info, soldier, bot_idx, raw, &ok) || ok == 0U) {
        return false;
    }
    uintptr_t csw = 0ULL;
    float vx = 0.0f, vy = 3.0f, vz = 20.0f, grav = 11.5f;
    int32_t clip = 0, res = 0, gtype = -1;
    std::memcpy(&csw,   raw + OFF_GI_CSW,     sizeof(csw));
    std::memcpy(&vx,    raw + OFF_GI_SPEED_X, sizeof(vx));
    std::memcpy(&vy,    raw + OFF_GI_SPEED_Y, sizeof(vy));
    std::memcpy(&vz,    raw + OFF_GI_SPEED_Z, sizeof(vz));
    std::memcpy(&grav,  raw + OFF_GI_GRAVITY, sizeof(grav));
    std::memcpy(&clip,  raw + OFF_GI_CLIP,    sizeof(clip));
    std::memcpy(&res,   raw + OFF_GI_RESERVE, sizeof(res));
    std::memcpy(&gtype, raw + OFF_GI_GTYPE,   sizeof(gtype));
    if (!IsValidUserPtr(csw)) return false;

    out.valid   = true;
    out.csw_ptr = csw;
    out.vx      = std::isfinite(vx) ? vx : 0.0f;
    out.vy      = std::isfinite(vy) ? vy : 3.0f;
    out.vz      = (std::isfinite(vz) && vz > 2.0f && vz < 80.0f) ? vz : 20.0f;
    out.gravity = (std::isfinite(grav) && grav > 1.0f && grav < 40.0f) ? grav : 11.5f;
    out.clip    = clip;
    out.reserve = res;
    out.gtype   = gtype;
    return true;
}

bool SehReadDotEntry(uintptr_t entry_addr, DotHazard* out) noexcept {
    __try {
        const float px  = *reinterpret_cast<const volatile float*>(entry_addr + OFF_DOT_POS + 0U);
        const float py  = *reinterpret_cast<const volatile float*>(entry_addr + OFF_DOT_POS + 4U);
        const float pz  = *reinterpret_cast<const volatile float*>(entry_addr + OFF_DOT_POS + 8U);
        const float rad = *reinterpret_cast<const volatile float*>(entry_addr + OFF_DOT_RADIUS);
        const uint32_t sup = *reinterpret_cast<const volatile uint32_t*>(entry_addr + OFF_DOT_SUPPRESSION);
        const uint32_t dmg = *reinterpret_cast<const volatile uint32_t*>(entry_addr + OFF_DOT_DAMAGE);
        const uint8_t  inf = *reinterpret_cast<const volatile uint8_t*>(entry_addr + OFF_DOT_INFINITE);
        if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz) ||
            !std::isfinite(rad) || rad < 0.2f || rad > 35.0f) {
            return false;
        }
        out->pos.x       = px;
        out->pos.y       = py;
        out->pos.z       = pz;
        out->radius      = rad;
        out->suppression = sup;
        out->damage      = dmg;
        out->infinite    = inf;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehCallChooseDoorDir(uintptr_t fn_addr, uintptr_t door_entry, const Vec3* bot_pos, bool& out_use_pos) noexcept {
    out_use_pos = true;
    __try {
        using FnChooseDoorDir = uint8_t(__fastcall*)(uintptr_t, float, const Vec3*);
        const uint8_t res = reinterpret_cast<FnChooseDoorDir>(fn_addr)(door_entry, 0.0f, bot_pos);
        out_use_pos = (res != 0U);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehCallOpenDoor(uintptr_t fn_addr, uintptr_t door_ent) noexcept {
    __try {
        using FnOpenDoor = void(__fastcall*)(uintptr_t);
        reinterpret_cast<FnOpenDoor>(fn_addr)(door_ent);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int32_t LiveBf1Runtime::ReadDotHazards(DotHazard* out_buf, int32_t max_count) const noexcept {
    if (!IsValidUserPtr(base_) || out_buf == nullptr || max_count <= 0) {
        return 0;
    }
    const auto& abi = Abi();
    const uintptr_t count_addr = base_ + abi.rva_dot_count;
    const uintptr_t array_base = base_ + abi.rva_dot_snapshot;
    if (!IsValidUserPtr(count_addr) || !IsValidUserPtr(array_base)) {
        return 0;
    }
    uint32_t cnt = 0U;
    if (!SehReadRawU32(count_addr, &cnt) || cnt == 0U) {
        return 0;
    }
    if (cnt > MAX_DOT_ENTRIES) {
        cnt = MAX_DOT_ENTRIES;
    }
    int32_t written = 0;
    for (uint32_t i = 0U; i < cnt && written < max_count; ++i) {
        const uintptr_t entry_addr = array_base + static_cast<size_t>(i) * STRIDE_DOT_ENTRY;
        if (!IsValidUserPtr(entry_addr) || !IsValidUserPtr(entry_addr + STRIDE_DOT_ENTRY - 1U)) {
            break;
        }
        DotHazard dh{};
        if (SehReadDotEntry(entry_addr, &dh)) {
            out_buf[written++] = dh;
        }
    }
    return written;
}

int32_t LiveBf1Runtime::ReadDoorTransitPhase(int32_t bot_idx) const noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return -1;
    const uintptr_t entry = base_ + Abi().rva_door_transit_array + static_cast<size_t>(bot_idx) * STRIDE_DOOR_TRANSIT;
    if (!IsValidUserPtr(entry)) return -1;
    const uintptr_t door_ent = SafeReadPtr64(entry + OFF_DT_DOOR_ENTITY);
    if (!IsValidUserPtr(door_ent)) return -1;
    return SafeReadI32ViaAbi(base_, entry + OFF_DT_PHASE);
}

void LiveBf1Runtime::DeferSupportHealCooldown(int32_t bot_idx, uint64_t min_cd_tick) noexcept {
    const uintptr_t sup = ResolveSupportStateEntry(base_, bot_idx);
    if (sup == 0ULL) return;
    if (SafeReadI32ViaAbi(base_, sup + OFF_SUP_KIND) != 0) return;
    uint64_t cur_cd = 0ULL;
    if (SehReadRawU64(sup + OFF_SUP_CD_HEAL, &cur_cd) && cur_cd < min_cd_tick) {
        (void)SehWriteRawU64(sup + OFF_SUP_CD_HEAL, min_cd_tick);
    }
}

void LiveBf1Runtime::UnlockSupportHealCooldown(int32_t bot_idx, uint64_t now_tick) noexcept {
    const uintptr_t sup = ResolveSupportStateEntry(base_, bot_idx);
    if (sup == 0ULL) return;
    if (SafeReadI32ViaAbi(base_, sup + OFF_SUP_KIND) != 0) return;
    uint64_t cur_cd = 0ULL;
    if (SehReadRawU64(sup + OFF_SUP_CD_HEAL, &cur_cd) && cur_cd > now_tick && cur_cd <= now_tick + 35ULL) {
        (void)SehWriteRawU64(sup + OFF_SUP_CD_HEAL, now_tick);
    }
}

bool LiveBf1Runtime::ReadSupportHealCooldown(int32_t bot_idx, uint64_t& out_cd_tick) const noexcept {
    out_cd_tick = 0ULL;
    const uintptr_t sup = ResolveSupportStateEntry(base_, bot_idx);
    if (sup == 0ULL) return false;
    return SehReadRawU64(sup + OFF_SUP_CD_HEAL, &out_cd_tick);
}

int32_t LiveBf1Runtime::ReadActiveWeaponSlotIndex(int32_t bot_idx) const noexcept {
    const uintptr_t active = ReadBotActiveWeaponPtr(bot_idx);
    if (!IsValidUserPtr(active)) return -1;
    for (int32_t s = 0; s < 8; ++s) {
        uintptr_t csw = 0ULL;
        int32_t clip = 0, res = 0;
        if (ReadSlotWeaponInfo(bot_idx, s, csw, clip, res) && csw == active) {
            return s;
        }
    }
    return -1;
}

bool LiveBf1Runtime::TryOpenNearbyUnlinkedClosedDoor(int32_t bot_idx, const Vec3& bot_pos,
                                                     float bot_yaw, uint64_t now_tick) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
    if (!std::isfinite(bot_pos.x) || !std::isfinite(bot_pos.y) || !std::isfinite(bot_pos.z)) return false;
    const uintptr_t bf1_base = GetBf1ExeBase();
    if (!IsValidUserPtr(bf1_base)) return false;
    const uintptr_t fn_open = bf1_base + OFF_BF1_FN_OPEN_DOOR_POS;
    if (!IsValidUserPtr(fn_open)) return false;

    const auto& abi = Abi();
    uint32_t cnt = 0U;
    if (!SehReadRawU32(base_ + abi.rva_door_count, &cnt) || cnt == 0U) return false;
    if (cnt > MAX_DOOR_ENTRIES) cnt = MAX_DOOR_ENTRIES;

    uint64_t arr_base = 0ULL;
    if (!SehReadRawU64(base_ + abi.rva_door_array_ptr, &arr_base) || !IsValidUserPtr(arr_base)) return false;

    const float fwd_x = -std::sin(std::isfinite(bot_yaw) ? bot_yaw : 0.0f);
    const float fwd_z =  std::cos(std::isfinite(bot_yaw) ? bot_yaw : 0.0f);

    uintptr_t best_entry = 0ULL;
    uintptr_t best_ent   = 0ULL;
    float best_d2 = 3.2f * 3.2f;
    for (uint32_t i = 0U; i < cnt; ++i) {
        const uintptr_t entry = static_cast<uintptr_t>(arr_base) + static_cast<size_t>(i) * STRIDE_V04_DOOR_ENTRY;
        if (!IsValidUserPtr(entry) || !IsValidUserPtr(entry + STRIDE_V04_DOOR_ENTRY - 1U)) break;
        if (SafeReadU8ViaAbi(base_, entry + OFF_V04_DOOR_VALID) == 0U) continue;

        uint64_t next_tick = 0ULL;
        if (SehReadRawU64(entry + OFF_V04_DOOR_NEXT_TICK, &next_tick) && now_tick < next_tick) continue;

        const float dx = SafeReadF32(entry + OFF_V04_DOOR_POS_X) - bot_pos.x;
        const float dy = SafeReadF32(entry + OFF_V04_DOOR_POS_Y) - bot_pos.y;
        const float dz = SafeReadF32(entry + OFF_V04_DOOR_POS_Z) - bot_pos.z;
        if (!std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(dz)) continue;
        if (std::fabs(dy) > 2.2f) continue;
        const float d2 = dx * dx + dz * dz;
        if (d2 > best_d2) continue;
        if (d2 > 1.3f * 1.3f && (dx * fwd_x + dz * fwd_z) < 0.0f) continue;

        const uintptr_t ent = SafeReadPtr64(entry + OFF_V04_DOOR_ENTITY);
        if (!IsValidUserPtr(ent)) continue;
        const int32_t st     = SafeReadI32ViaAbi(base_, ent + OFF_V04_DOOR_ENT_STATE);
        const int32_t locked = SafeReadI32ViaAbi(base_, ent + OFF_V04_DOOR_ENT_LOCKED);
        const uint8_t inter  = SafeReadU8ViaAbi(base_, ent + OFF_V04_DOOR_ENT_INTERACT);
        if (st == 1 && locked != 1 && inter != 0U) {
            best_d2    = d2;
            best_entry = entry;
            best_ent   = ent;
        }
    }
    if (best_ent == 0ULL) return false;
    bool use_pos = true;
    const uintptr_t fn_choose = base_ + abi.fn_door_choose_dir;
    if (IsValidUserPtr(fn_choose)) {
        (void)SehCallChooseDoorDir(fn_choose, best_entry, &bot_pos, use_pos);
    }
    const uintptr_t fn_open_dir = bf1_base + (use_pos ? OFF_BF1_FN_OPEN_DOOR_POS : OFF_BF1_FN_OPEN_DOOR_NEG);
    if (!IsValidUserPtr(fn_open_dir)) return false;
    (void)SehWriteRawU64(best_entry + OFF_V04_DOOR_NEXT_TICK, now_tick + 45ULL);
    return SehCallOpenDoor(fn_open_dir, best_ent);
}

bool LiveBf1Runtime::ReadOpsSectorInfo(OpsSectorInfo& out) const noexcept {
    out = OpsSectorInfo{};
    if (!IsValidUserPtr(base_)) return false;

    const auto& abi = Abi();
    uint32_t mode_w = 0U;
    if (SehReadRawU32(base_ + abi.rva_ops_mode_word, &mode_w)) {
        out.native_mode_word = mode_w;
    }
    if (mode_w != 0U && mode_w != 2U) {
        return false; // 非行动模式（如征服 mode==1 / 突袭 / 死斗）绝不读取残留 g_OpsSectorMgr，防误关亚眠二楼
    }

    uint64_t mgr = 0ULL;
    if (!SehReadRawU64(base_ + abi.rva_ops_sector_mgr_ptr, &mgr) || !IsValidUserPtr(mgr)) {
        return false;
    }

    uintptr_t exe_base = GetBf1ExeBase();
    if (!IsValidUserPtr(exe_base)) {
        exe_base = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    }
    if (!IsValidUserPtr(exe_base)) return false;

    uint64_t mgr_world = 0ULL;
    uint64_t exe_world = 0ULL;
    if (!SehReadRawU64(static_cast<uintptr_t>(mgr) + OFF_OPSMGR_WORLD, &mgr_world) ||
        !SehReadRawU64(exe_base + RVA_BF1_WORLD_PTR, &exe_world) ||
        !IsValidUserPtr(exe_world) || mgr_world != exe_world) {
        return false;
    }

    uint32_t def_team_raw = 0U;
    if (!SehReadRawU32(static_cast<uintptr_t>(mgr) + OFF_OPSMGR_DEF_TEAM, &def_team_raw)) {
        return false;
    }
    const int32_t def_team = static_cast<int32_t>(def_team_raw);
    if (def_team != 1 && def_team != 2) {
        return false;
    }

    uint32_t curr_cnt = 0U;
    uint32_t prev_cnt = 0U;
    if (!SehReadRawU32(static_cast<uintptr_t>(mgr) + OFF_OPSMGR_CURR_POLY_CNT, &curr_cnt)) return false;
    if (!SehReadRawU32(static_cast<uintptr_t>(mgr) + OFF_OPSMGR_PREV_POLY_CNT, &prev_cnt)) return false;

    out.valid           = true;
    out.defender_team   = def_team;
    out.curr_poly_count = curr_cnt;
    out.prev_poly_count = prev_cnt;

    const uintptr_t fn_retreat = base_ + abi.fn_get_retreat_slot;
    if (IsValidUserPtr(fn_retreat)) {
        const int32_t bot_cnt = GetBotCount();
        const int32_t scan_lim = (bot_cnt > 64) ? bot_cnt : 64;
        for (int32_t i = 0; i < scan_lim && i < MAX_BOTS; ++i) {
            uint64_t cp = 0ULL;
            if (!SehReadRawU64(base_ + abi.rva_client_player_ptrs + static_cast<size_t>(i) * 8U, &cp) ||
                !IsValidUserPtr(cp)) {
                continue;
            }
            uint32_t cp_team = 0U;
            if (!SehReadRawU32(static_cast<uintptr_t>(cp) + OFF_CP_TEAM, &cp_team) ||
                static_cast<int32_t>(cp_team) != def_team) {
                continue;
            }
            uintptr_t rbx = 0ULL;
            if (SehCallGetRetreatSlot(fn_retreat, static_cast<uintptr_t>(cp), &rbx) && IsValidUserPtr(rbx)) {
                uint8_t flag_1a = 0U;
                uint8_t flag_18 = 0U;
                if (SehReadRawU8(rbx + 0x1AU, &flag_1a) &&
                    SehReadRawU8(rbx + 0x18U, &flag_18) &&
                    flag_1a != 0U && flag_18 == 0U) {
                    out.retreat_active = true;
                    if (i < 64) {
                        out.retreating_def_mask |= (1ULL << static_cast<uint32_t>(i));
                    }
                }
            }
        }
    }
    return true;
}

bool LiveBf1Runtime::IsPointInTeamActiveZone(int32_t team_id, const Vec3& pos) const noexcept {
    if (!IsValidUserPtr(base_)) return true;
    if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) return true;
    const uintptr_t fn_addr = base_ + Abi().fn_in_active_zone;
    if (!IsValidUserPtr(fn_addr)) return true;
    uint8_t res = 1U;
    if (!SehCallInActiveZone(fn_addr, &pos, team_id, &res)) {
        return true;
    }
    return res != 0U;
}

bool LiveBf1Runtime::IsPointInPrevOpsSector(const Vec3& pos) const noexcept {
    if (!IsValidUserPtr(base_)) return false;
    if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) return false;

    const auto& abi = Abi();
    uint64_t mgr = 0ULL;
    if (!SehReadRawU64(base_ + abi.rva_ops_sector_mgr_ptr, &mgr) || !IsValidUserPtr(mgr)) {
        return false;
    }
    uint32_t prev_cnt = 0U;
    if (!SehReadRawU32(static_cast<uintptr_t>(mgr) + OFF_OPSMGR_PREV_POLY_CNT, &prev_cnt) ||
        prev_cnt == 0U || prev_cnt > 256U) {
        return false;
    }
    const uintptr_t fn_addr = base_ + abi.fn_point_in_polys;
    if (!IsValidUserPtr(fn_addr)) return false;
    uint8_t res = 0U;
    const void* polys = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(mgr)) + OFF_OPSMGR_PREV_POLYS;
    if (!SehCallPointInPolys(fn_addr, polys, prev_cnt, &pos, &res)) {
        return false;
    }
    return res != 0U;
}

bool LiveBf1Runtime::DeferSupportCooldown(int32_t bot_idx, uint64_t min_cd_tick) noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
    const uintptr_t sup = ResolveSupportStateEntry(base_, bot_idx);
    if (sup == 0ULL) return false;
    bool deferred = false;
    uint64_t cd_heal = 0ULL;
    if (SehReadRawU64(sup + OFF_SUP_CD_HEAL, &cd_heal) && cd_heal < min_cd_tick) {
        if (SehWriteRawU64(sup + OFF_SUP_CD_HEAL, min_cd_tick)) deferred = true;
    }
    uint64_t cd_ammo = 0ULL;
    if (SehReadRawU64(sup + OFF_SUP_CD_AMMO, &cd_ammo) && cd_ammo < min_cd_tick) {
        if (SehWriteRawU64(sup + OFF_SUP_CD_AMMO, min_cd_tick)) deferred = true;
    }
    return deferred;
}

int32_t LiveBf1Runtime::ReadBotClassSlot(int32_t bot_idx) const noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return -1;
    uint32_t raw = 0U;
    if (!SehReadRawU32(base_ + Abi().rva_bot_class_array + static_cast<size_t>(bot_idx) * 4U, &raw)) {
        return -1;
    }
    return static_cast<int32_t>(raw);
}

bool LiveBf1Runtime::IsClientPlayerInVehicle(uintptr_t cp) const noexcept {
    if (cp <= 0x10000ULL || !IsValidUserPtr(cp)) return false;
    uint64_t veh = 0ULL;
    return SehReadRawU64(cp + OFF_CP_VEH_ATTACH, &veh) && (veh != 0ULL);
}

bool LiveBf1Runtime::IsBotInVehicle(int32_t bot_idx) const noexcept {
    if (!IsValidUserPtr(base_) || bot_idx < 0 || bot_idx >= MAX_BOTS) return false;
    uint64_t cp = 0ULL;
    if (!SehReadRawU64(base_ + Abi().rva_client_player_ptrs + static_cast<size_t>(bot_idx) * 8U, &cp) ||
        !IsValidUserPtr(cp)) {
        return false;
    }
    return IsClientPlayerInVehicle(static_cast<uintptr_t>(cp));
}

bool LiveBf1Runtime::IsPointInGoalCaptureZone(int32_t goal_id, const Vec3& pos) const noexcept {
    if (goal_id < 0 || goal_id >= MAX_GOALS) return false;
    if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) return false;
    if (!IsValidUserPtr(base_)) {
        return IBf1Runtime::IsPointInGoalCaptureZone(goal_id, pos);
    }
    const auto& abi = Abi();
    uint64_t cap_ptr = 0ULL;
    const uintptr_t entry_addr = base_ + abi.rva_goal_array + static_cast<size_t>(goal_id) * STRIDE_GOAL_ENTRY;
    if (SehReadRawU64(entry_addr, &cap_ptr) && cap_ptr > 0x10000ULL && IsValidUserPtr(cap_ptr)) {
        const uintptr_t fn_addr = base_ + abi.fn_in_capture_zone;
        if (IsValidUserPtr(fn_addr)) {
            uint8_t res = 0U;
            if (SehCallInCaptureZone(fn_addr, static_cast<uintptr_t>(cap_ptr), &pos, &res)) {
                return res != 0U;
            }
        }
    }
    return IBf1Runtime::IsPointInGoalCaptureZone(goal_id, pos);
}

void LiveBf1Runtime::LogDebug(const char* /*msg*/) noexcept {}

// ============================================================================
// Wave 3 (Hook P) + Smoke Batch 3: 引擎真值复活候选枚举、存活单位扫描与烟幕实体读取
// ============================================================================

int32_t V04ReadGameMode(uintptr_t dinput8_base) noexcept {
    if (!IsValidUserPtr(dinput8_base)) return 0;
    uint32_t mode = 0U;
    return SehReadRawU32(dinput8_base + Abi().rva_ops_mode_word, &mode) ? static_cast<int32_t>(mode) : 0;
}

uintptr_t V04ReadCurrentWorldPtr(uintptr_t dinput8_base) noexcept {
    const uintptr_t bf1_base = ResolveBf1ExeBaseViaAbi(dinput8_base);
    if (!IsValidUserPtr(bf1_base)) return 0ULL;
    const uintptr_t world = SafeReadPtr64ViaAbi(dinput8_base, bf1_base + RVA_BF1_WORLD_PTR);
    return IsValidUserPtr(world) ? world : 0ULL;
}

uint32_t V04ReadGeneration(uintptr_t dinput8_base) noexcept {
    if (!IsValidUserPtr(dinput8_base)) return 0U;
    uint32_t gen = 0U;
    return SehReadRawU32(dinput8_base + Abi().rva_tick_generation, &gen) ? gen : 0U;
}

uint8_t V04ReadTransitionFlag(uintptr_t dinput8_base) noexcept {
    if (!IsValidUserPtr(dinput8_base)) return 0U;
    uint8_t flag = 0U;
    return SehReadRawU8(dinput8_base + Abi().rva_transition_flag, &flag) ? flag : 0U;
}

uint32_t V04ReadBotSpawnEpoch(uintptr_t dinput8_base, uint32_t bot_idx) noexcept {
    if (!IsValidUserPtr(dinput8_base) || bot_idx >= MAX_P1_BOT_ROSTER) return 0U;
    uint32_t epoch = 0U;
    const uintptr_t addr = dinput8_base + Abi().rva_bot_spawn_epoch + static_cast<size_t>(bot_idx) * 4U;
    return SehReadRawU32(addr, &epoch) ? epoch : 0U;
}

int32_t V04ReadPlayerSquadId(uintptr_t dinput8_base, uintptr_t client_player, int32_t bot_idx) noexcept {
    if (IsValidUserPtr(dinput8_base) && IsValidUserPtr(client_player)) {
        int32_t sq = 0;
        if (SehCallGetPlayerSquadId(dinput8_base + Abi().fn_get_player_squad_id, client_player, &sq) &&
            sq >= 1 && sq <= 32) {
            return sq;
        }
        const uintptr_t bf1_base = ResolveBf1ExeBaseViaAbi(dinput8_base);
        if (IsValidUserPtr(bf1_base)) {
            const uint32_t squad_off = static_cast<uint32_t>(
                SafeReadI32ViaAbi(dinput8_base, bf1_base + OFF_BF1_SQUAD_OFF_VAR));
            if (squad_off >= 0x1DE0U && squad_off <= 0x3FFFU) {
                const int32_t raw_sq = SafeReadI32ViaAbi(dinput8_base, client_player + squad_off + OFF_SQUAD_ID_REL);
                if (raw_sq >= 1 && raw_sq <= 32) {
                    return raw_sq;
                }
            }
        }
    }
    return (bot_idx >= 0) ? (33 + (bot_idx / 4)) : 0;
}

bool V04IsOpsSectorTransitioning(uintptr_t dinput8_base) noexcept {
    if (!IsValidUserPtr(dinput8_base)) return false;
    if (V04ReadGameMode(dinput8_base) != 2) return false;

    const auto& abi = Abi();
    uint8_t trans_flag = 0U;
    if (SehReadRawU8(dinput8_base + abi.rva_transition_flag, &trans_flag) && trans_flag != 0U) {
        return true;
    }

    uint64_t ops_mgr = 0ULL;
    if (!SehReadRawU64(dinput8_base + abi.rva_ops_sector_mgr_ptr, &ops_mgr) || !IsValidUserPtr(ops_mgr)) {
        // 对齐 v04_runtime.cpp：g_OpsSectorMgr 仅在守方首波部署后刷新，未初始化时绝不能假阳性阻断 Hook P！
        return false;
    }
    const uintptr_t world = V04ReadCurrentWorldPtr(dinput8_base);
    if (world == 0ULL || SafeReadPtr64ViaAbi(dinput8_base, static_cast<uintptr_t>(ops_mgr) + OFF_OPSMGR_WORLD) != world) {
        return false;
    }
    if (SafeReadU8ViaAbi(dinput8_base, static_cast<uintptr_t>(ops_mgr) + OFF_OPSMGR_RETREAT_ACTIVE) != 0U) {
        return true;
    }
    return false;
}

bool V04ReadSpawnExactWorldPos(uintptr_t dinput8_base, uintptr_t sp_ptr, Vec3& out_pos) noexcept {
    out_pos = Vec3{};
    if (!IsValidUserPtr(dinput8_base) || !IsValidUserPtr(sp_ptr)) return false;
    Vec3 exact_pos{};
    uint8_t pos_ok = 0U;
    if (!SehCallGetSpawnExactPos(dinput8_base + Abi().fn_get_spawn_exact_pos, sp_ptr, &exact_pos, &pos_ok) ||
        pos_ok == 0U) {
        return false;
    }
    if (!std::isfinite(exact_pos.x) || !std::isfinite(exact_pos.y) || !std::isfinite(exact_pos.z)) {
        return false;
    }
    if (std::fabs(exact_pos.x) <= 0.5f && std::fabs(exact_pos.z) <= 0.5f) {
        return false;
    }
    out_pos = exact_pos;
    return true;
}

bool V04IsSpawnPointReachableAndUnblocked(uintptr_t dinput8_base, uintptr_t sp_ptr, int32_t team_id) noexcept {
    if (!IsValidUserPtr(dinput8_base) || !IsValidUserPtr(sp_ptr) || (team_id != 1 && team_id != 2)) {
        return false;
    }
    uint8_t blocked = 1U;
    if (!SehCallIsSpawnBlocked(dinput8_base + Abi().fn_is_spawn_blocked, sp_ptr, team_id, &blocked)) {
        return false;
    }
    return (blocked == 0U);
}

int32_t V04ReadAliveCandidateUnits(uintptr_t dinput8_base, AliveCandidateUnit* out_arr, int32_t max_out) noexcept {
    if (!IsValidUserPtr(dinput8_base) || out_arr == nullptr || max_out <= 0) {
        return 0;
    }
    const auto& abi = Abi();
    uint32_t cnt = 0U;
    if (!SehReadRawU32(dinput8_base + abi.rva_candidate_count, &cnt) || cnt == 0U) {
        return 0;
    }
    if (cnt > 256U) cnt = 256U;

    const uintptr_t arr_base = dinput8_base + abi.rva_candidate_array;
    if (!IsValidUserPtr(arr_base)) return 0;

    const size_t cand_stride = (abi.candidate_stride >= 0x40U)
                               ? static_cast<size_t>(abi.candidate_stride)
                               : STRIDE_CANDIDATE_ENTRY;
    int32_t written = 0;
    for (uint32_t i = 0U; i < cnt && written < max_out; ++i) {
        const uintptr_t entry_addr = arr_base + static_cast<size_t>(i) * cand_stride;
        if (!IsValidUserPtr(entry_addr) || !IsValidUserPtr(entry_addr + cand_stride - 1U)) {
            break;
        }
        AliveCandidateUnit unit{};
        if (SehReadCandidateEntry(entry_addr, &unit)) {
            unit.squad_id = V04ReadPlayerSquadId(dinput8_base, unit.player, -1);
            out_arr[written++] = unit;
        }
    }
    return written;
}

int32_t V04EnumerateTeamSpawnCandidates(uintptr_t dinput8_base,
                                        int32_t team_id,
                                        int32_t game_mode,
                                        uint64_t active_goal_mask,
                                        SpawnCandidateV04* out_arr,
                                        int32_t max_out,
                                        uint64_t& guard_skips) noexcept {
    if (!IsValidUserPtr(dinput8_base) || out_arr == nullptr || max_out <= 0 ||
        (team_id != 1 && team_id != 2)) {
        return 0;
    }
    const auto& abi = Abi();
    const uintptr_t bf1_base = ResolveBf1ExeBaseViaAbi(dinput8_base);
    if (!IsValidUserPtr(bf1_base)) return 0;

    const uintptr_t world = SafeReadPtr64ViaAbi(dinput8_base, bf1_base + RVA_BF1_WORLD_PTR);
    if (!IsValidUserPtr(world)) return 0;
    const uint32_t world_state = static_cast<uint32_t>(SafeReadI32ViaAbi(dinput8_base, world + OFF_WORLD_LOAD_STATE));
    if (world_state > 3U) return 0;

    uintptr_t ops_mgr = 0ULL;
    uint32_t  curr_poly_cnt = 0U;
    uint32_t  prev_poly_cnt = 0U;
    bool      check_ops_polys = false;
    if (game_mode == 2) {
        uint64_t mgr_raw = 0ULL;
        if (SehReadRawU64(dinput8_base + abi.rva_ops_sector_mgr_ptr, &mgr_raw) && IsValidUserPtr(mgr_raw)) {
            ops_mgr = static_cast<uintptr_t>(mgr_raw);
            if (SafeReadPtr64ViaAbi(dinput8_base, ops_mgr + OFF_OPSMGR_WORLD) == world) {
                if (SafeReadU8ViaAbi(dinput8_base, ops_mgr + OFF_OPSMGR_RETREAT_ACTIVE) != 0U) {
                    return 0;
                }
                if (SafeReadU8ViaAbi(dinput8_base, ops_mgr + OFF_OPSMGR_BYPASS_POLY) == 0U) {
                    const int32_t ops_def_team = SafeReadI32ViaAbi(dinput8_base, ops_mgr + OFF_OPSMGR_DEF_TEAM);
                    curr_poly_cnt = static_cast<uint32_t>(SafeReadI32ViaAbi(dinput8_base, ops_mgr + OFF_OPSMGR_CURR_POLY_CNT));
                    prev_poly_cnt = static_cast<uint32_t>(SafeReadI32ViaAbi(dinput8_base, ops_mgr + OFF_OPSMGR_PREV_POLY_CNT));
                    // 仅对守方执行守方扇区多边形筛检，绝不误筛行动攻方已占旗点刷点！
                    check_ops_polys = (team_id == ops_def_team && curr_poly_cnt > 0U && curr_poly_cnt <= 64U);
                }
            }
        }
    }

    uint32_t raw_goal_cnt = 0U;
    if (!SehReadRawU32(dinput8_base + abi.rva_goal_count, &raw_goal_cnt)) {
        raw_goal_cnt = 0U;
    }
    if (raw_goal_cnt > static_cast<uint32_t>(MAX_GOALS)) {
        raw_goal_cnt = static_cast<uint32_t>(MAX_GOALS);
    }
    const int32_t goal_cnt = static_cast<int32_t>(raw_goal_cnt);
    uintptr_t goal_cps[MAX_GOALS]{};
    for (int32_t g = 0; g < goal_cnt; ++g) {
        goal_cps[g] = SafeReadPtr64ViaAbi(
            dinput8_base, dinput8_base + abi.rva_goal_array + static_cast<size_t>(g) * STRIDE_GOAL_ENTRY);
    }

    uintptr_t init_ret = 0ULL;
    if (!SehCallIterInit(bf1_base + OFF_BF1_FN_ITER_INIT,
                         bf1_base + OFF_BF1_ALT_SPAWN_TYPEINFO,
                         world,
                         &init_ret) ||
        !IsValidUserPtr(init_ret)) {
        ++guard_skips;
        return 0;
    }
    FbEntityIter32 iter{
        world,
        SafeReadPtr64ViaAbi(dinput8_base, init_ret + 0x00U),
        SafeReadPtr64ViaAbi(dinput8_base, init_ret + 0x08U),
        0ULL
    };
    const uintptr_t expected_vt = bf1_base + OFF_BF1_ALT_SPAWN_VTABLE;

    int32_t   out_cnt   = 0;
    uintptr_t prev_node = 0ULL;
    for (int32_t step = 0; step < 2048 && out_cnt < max_out; ++step) {
        uintptr_t node = 0ULL;
        if (!SehCallIterNext(bf1_base + OFF_BF1_FN_ITER_NEXT, &iter, &node) ||
            node == 0ULL || node == prev_node) {
            break;
        }
        prev_node = node;
        if (node <= OFF_ALT_SPAWN_NODE_OFFSET) {
            continue;
        }
        const uintptr_t sp = node - OFF_ALT_SPAWN_NODE_OFFSET;

        if (!IsValidUserPtr(sp) || SafeReadPtr64ViaAbi(dinput8_base, sp) != expected_vt) continue;
        if (SafeReadI32ViaAbi(dinput8_base, sp + OFF_ALT_SPAWN_TEAM) != team_id) continue;
        if (SafeReadU8ViaAbi(dinput8_base, sp + OFF_ALT_SPAWN_ENABLED) == 0U) continue;
        const uintptr_t sp_data = SafeReadPtr64ViaAbi(dinput8_base, sp + OFF_ALT_SPAWN_DATA);
        if (!IsValidUserPtr(sp_data) ||
            SafeReadU8ViaAbi(dinput8_base, sp_data + OFF_ALT_SPAWN_DATA_USEABLE) == 0U ||
            SafeReadU8ViaAbi(dinput8_base, sp_data + OFF_ALT_SPAWN_DATA_SPECIAL) != 0U) {
            continue;
        }

        uint8_t valid_team = 0U;
        if (!SehCallIsSpawnValidTeam(dinput8_base + abi.fn_is_spawn_valid_team, sp, team_id, &valid_team) ||
            valid_team == 0U) {
            continue;
        }

        Vec3 exact_pos{};
        if (!V04ReadSpawnExactWorldPos(dinput8_base, sp, exact_pos)) {
            continue;
        }
        uint8_t in_zone = 0U;
        if (!SehCallInActiveZone(dinput8_base + abi.fn_in_active_zone, &exact_pos, team_id, &in_zone) ||
            in_zone == 0U) {
            continue;
        }

        uintptr_t parent_cp = 0ULL;
        (void)SehCallGetSpawnParentCP(dinput8_base + abi.fn_get_spawn_parent_cp, sp, &parent_cp);

        SpawnKind kind    = SpawnKind::Invalid;
        int32_t   goal_id = -1;

        const uintptr_t cp_data = IsValidUserPtr(parent_cp)
                                      ? SafeReadPtr64ViaAbi(dinput8_base, parent_cp + OFF_CAP_ENTITY_DATA)
                                      : 0ULL;
        const bool is_capturable_flag = (IsValidUserPtr(cp_data) &&
                                         SafeReadU8ViaAbi(dinput8_base, cp_data + OFF_CAP_DATA_IS_CAPTURABLE) != 0U);

        if (!is_capturable_flag) {
            uint8_t hq_ok = 0U;
            if (!SehCallIsHqSpawnValid(dinput8_base + abi.fn_is_hq_spawn_valid, sp, &hq_ok) || hq_ok == 0U) {
                continue;
            }
            kind = SpawnKind::HqBase;
        } else {
            if (SafeReadI32ViaAbi(dinput8_base, parent_cp + OFF_CAP_OWNER) != team_id ||
                (SafeReadU8ViaAbi(dinput8_base, parent_cp + OFF_CAP_FLAGS) & 0x12U) != 0x12U) {
                continue;
            }
            for (int32_t g = 0; g < goal_cnt; ++g) {
                if (goal_cps[g] == parent_cp) {
                    goal_id = g;
                    break;
                }
            }
            if (goal_id < 0 || (active_goal_mask != 0ULL && ((active_goal_mask >> goal_id) & 1ULL) == 0ULL)) {
                continue;
            }
            if (check_ops_polys) {
                uint8_t in_curr = 0U;
                (void)SehCallPointInPolys(dinput8_base + abi.fn_point_in_polys,
                                          reinterpret_cast<const void*>(ops_mgr + OFF_OPSMGR_CURR_POLYS),
                                          curr_poly_cnt,
                                          &exact_pos,
                                          &in_curr);
                if (in_curr == 0U) continue;
                if (prev_poly_cnt > 0U && prev_poly_cnt <= 64U) {
                    uint8_t in_prev = 0U;
                    (void)SehCallPointInPolys(dinput8_base + abi.fn_point_in_polys,
                                              reinterpret_cast<const void*>(ops_mgr + OFF_OPSMGR_PREV_POLYS),
                                              prev_poly_cnt,
                                              &exact_pos,
                                              &in_prev);
                    if (in_prev != 0U) continue;
                }
            }
            kind = SpawnKind::CaptureFlag;
        }

        SpawnCandidateV04& dst = out_arr[out_cnt++];
        dst               = SpawnCandidateV04{};
        dst.sp_ptr        = sp;
        dst.parent_cp     = parent_cp;
        dst.pos           = exact_pos;
        dst.kind          = kind;
        dst.goal_id       = goal_id;
        dst.is_hq_base    = (kind == SpawnKind::HqBase);
        dst.is_owned_flag = (kind == SpawnKind::CaptureFlag);
    }
    return out_cnt;
}

int32_t V04SpawnRuntime::EnumerateTeamSpawnCandidates(int32_t team_id,
                                                      int32_t game_mode,
                                                      uint64_t active_goal_mask,
                                                      SpawnCandidateV04* out_arr,
                                                      int32_t max_out,
                                                      uint64_t& guard_skips) const noexcept {
    return V04EnumerateTeamSpawnCandidates(base_, team_id, game_mode, active_goal_mask, out_arr, max_out, guard_skips);
}

bool V04SpawnRuntime::IsSpawnPointReachableAndUnblocked(uintptr_t sp_ptr, int32_t team_id) const noexcept {
    return V04IsSpawnPointReachableAndUnblocked(base_, sp_ptr, team_id);
}

int32_t V04SpawnRuntime::ReadAliveCandidateUnits(AliveCandidateUnit* out_arr, int32_t max_out) const noexcept {
    return V04ReadAliveCandidateUnits(base_, out_arr, max_out);
}

int32_t V04SpawnRuntime::ReadPlayerSquadId(uintptr_t client_player, int32_t bot_idx) const noexcept {
    return V04ReadPlayerSquadId(base_, client_player, bot_idx);
}

uint32_t V04SpawnRuntime::ReadBotSpawnEpoch(uint32_t bot_idx) const noexcept {
    return V04ReadBotSpawnEpoch(base_, bot_idx);
}

bool V04SpawnRuntime::IsOpsSectorTransitioning() const noexcept {
    return V04IsOpsSectorTransitioning(base_);
}

int32_t V04SpawnRuntime::ReadGameMode() const noexcept {
    return V04ReadGameMode(base_);
}

uintptr_t V04SpawnRuntime::ReadCurrentWorldPtr() const noexcept {
    return V04ReadCurrentWorldPtr(base_);
}

uint32_t V04SpawnRuntime::ReadGeneration() const noexcept {
    return V04ReadGeneration(base_);
}

int32_t V04ReadWorldSmokeEntities(uintptr_t dinput8_base,
                                  WorldSmokeEntitySnap* out_arr,
                                  int32_t max_out) noexcept {
    if (!IsValidUserPtr(dinput8_base) || out_arr == nullptr || max_out <= 0) {
        return 0;
    }
    const auto& abi = Abi();
    if (SafeReadU8ViaAbi(dinput8_base, dinput8_base + abi.rva_transition_flag) != 0U) {
        return 0;
    }
    const uintptr_t count_addr = dinput8_base + abi.rva_dot_count;
    const uintptr_t array_base = dinput8_base + abi.rva_dot_snapshot;
    if (!IsValidUserPtr(count_addr) || !IsValidUserPtr(array_base)) {
        return 0;
    }
    uint32_t cnt = 0U;
    if (!SehReadRawU32(count_addr, &cnt) || cnt == 0U) {
        return 0;
    }
    if (cnt > MAX_DOT_ENTRIES) {
        cnt = MAX_DOT_ENTRIES;
    }
    int32_t written = 0;
    for (uint32_t i = 0U; i < cnt && written < max_out; ++i) {
        const uintptr_t entry_addr = array_base + static_cast<size_t>(i) * STRIDE_DOT_ENTRY;
        if (!IsValidUserPtr(entry_addr) || !IsValidUserPtr(entry_addr + STRIDE_DOT_ENTRY - 1U)) {
            break;
        }
        DotHazard dh{};
        if (!SehReadDotEntry(entry_addr, &dh)) {
            continue;
        }
        if (dh.damage != 0U || dh.suppression != 0U || dh.infinite != 0U) {
            continue;
        }
        if (dh.radius < 2.5f || dh.radius > 12.0f) {
            continue;
        }
        WorldSmokeEntitySnap& dst = out_arr[written++];
        dst            = WorldSmokeEntitySnap{};
        dst.entity_key = 0ULL;
        dst.pos        = dh.pos;
        dst.radius_m   = dh.radius;
    }
    return written;
}

int32_t V04SpawnRuntime::ReadWorldSmokeEntities(WorldSmokeEntitySnap* out_arr, int32_t max_out) const noexcept {
    return V04ReadWorldSmokeEntities(base_, out_arr, max_out);
}

} // namespace bf1

BRAIN_API bf1::MisakaAbiConfig* Brain_GetAbiConfig(void) {
    return &bf1::MutableAbi();
}
