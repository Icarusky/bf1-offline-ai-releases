#include "vu_combat.h"
#include "targeting_aggro.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace bf1 {

#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
void V04RecordNoFireReason(int32_t bot_class, int32_t bot_rank, float dist, int32_t reason) noexcept;
#endif

namespace {

constexpr float kPi    = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

inline float ClampF(float v, float lo, float hi) noexcept {
    if (!std::isfinite(v)) return lo;
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline bool IsFiniteVec3(const Vec3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline float Len3D(const Vec3& v) noexcept {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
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

// 确定性每 Bot xorshift64* 伪随机数生成器（零锁、零堆分配）
inline uint64_t NextU64(uint64_t& state) noexcept {
    if (state == 0ULL) {
        state = 0x9E3779B97F4A7C15ULL;
    }
    uint64_t x = state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    state = x;
    return x * 0x2545F4914F6CDD1DULL;
}

inline float Uniform01(uint64_t& state) noexcept {
    const uint64_t r = NextU64(state) >> 11; // 53-bit precision
    return static_cast<float>(static_cast<double>(r) * (1.0 / 9007199254740992.0));
}

inline float UniformRange(uint64_t& state, float lo, float hi) noexcept {
    return lo + (hi - lo) * Uniform01(state);
}

inline float Gaussian(uint64_t& state) noexcept {
    float u1 = Uniform01(state);
    if (u1 < 1e-6f) u1 = 1e-6f;
    const float u2 = Uniform01(state);
    const float mag = std::sqrt(-2.0f * std::log(u1));
    const float z = mag * std::cos(kTwoPi * u2);
    return std::isfinite(z) ? z : 0.0f;
}

inline char ToLowerAscii(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

bool ContainsCaseInsensitive(const char* haystack, const char* needle) noexcept {
    if (haystack == nullptr || needle == nullptr || needle[0] == '\0') {
        return false;
    }
    for (size_t i = 0; haystack[i] != '\0'; ++i) {
        size_t j = 0;
        while (needle[j] != '\0' && haystack[i + j] != '\0' &&
               ToLowerAscii(haystack[i + j]) == ToLowerAscii(needle[j])) {
            ++j;
        }
        if (needle[j] == '\0') {
            return true;
        }
    }
    return false;
}

struct StopProfile {
    float stop_dist;
    float max_stop_sec;
    float breather_sec;
    float move_scale;
    float base_settle_sec;
};

StopProfile GetStopProfile(WeaponKind kind) noexcept {
    // V2.1: 彻底恢复战线流动性——突击永不锁死全停，医疗/支援合理收紧停跑，侦察保留远距站定
    switch (kind) {
        case WeaponKind::Sniper:  return StopProfile{15.0f, 7.5f, 1.8f, 0.50f, 0.26f};
        case WeaponKind::SLR:     return StopProfile{18.0f, 5.0f, 1.6f, 0.50f, 0.22f};
        case WeaponKind::LMG:     return StopProfile{25.0f, 6.5f, 1.5f, 0.45f, 0.22f};
        case WeaponKind::SMG:     return StopProfile{9999.0f, 0.0f, 0.0f, 0.85f, 0.0f};
        case WeaponKind::Shotgun: return StopProfile{9999.0f, 0.0f, 0.0f, 0.90f, 0.0f};
        case WeaponKind::Sidearm: return StopProfile{9999.0f, 0.0f, 0.0f, 0.85f, 0.0f};
    }
    return StopProfile{9999.0f, 0.0f, 0.0f, 0.80f, 0.0f};
}

inline float LerpF(float a, float b, float t) noexcept {
    const float tc = ClampF(t, 0.0f, 1.0f);
    return a + (b - a) * tc;
}

inline int32_t SampleBucketRank(int32_t lo, int32_t hi, float frac) noexcept {
    if (hi <= lo) return lo;
    const float clamped = ClampF(frac, 0.0f, 0.999999f);
    const int32_t span = hi - lo + 1;
    int32_t r = lo + static_cast<int32_t>(clamped * static_cast<float>(span));
    if (r < lo) r = lo;
    if (r > hi) r = hi;
    return r;
}

float GetMaxEffectiveRange(WeaponKind kind, bool range_ext = false, bool bipod_supported = false, int32_t bot_rank = 100) noexcept {
    switch (kind) {
        case WeaponKind::Shotgun: return 32.0f;
        case WeaponKind::Sidearm: return 36.0f;
        case WeaponKind::SMG:
            // Stage 3 修复 #1/#2: 收敛 SMG 超远无效泼水射程 (53/57m)，保 CU Direct >=18.5% 且消除 >57m 刮痧
            if (range_ext) {
                return (bot_rank >= 80) ? 57.0f : 53.0f;
            }
            return 48.0f;
        case WeaponKind::SLR:
            // 全等级开放 95m 反制趴地机枪手，熟手 (>=80级) 开放至 100m（保低 Contact Stall 与医疗 K/D）
            if (range_ext) {
                return (bot_rank >= 80) ? 100.0f : 95.0f;
            }
            return 85.0f;
        case WeaponKind::LMG:
            // v0.4 整顿 + Stage 3: 架枪 LMG 保持 92m 压制，未架枪移动 LMG 设为 75..80m（严格 >= lmg_sweet_max 兼顾 Hook K 与低 Stall）
            if (bipod_supported) {
                return range_ext ? 92.0f : 75.0f;
            }
            if (range_ext) {
                return (bot_rank >= 80) ? 80.0f : 75.0f;
            }
            return 68.0f;
        case WeaponKind::Sniper:  return 200.0f;
    }
    return 55.0f;
}

struct BurstProfile {
    int32_t max_shots;
    float   max_fire_sec;
    float   pause_sec;
    float   recoil_per_shot;
};

BurstProfile GetBurstProfile(WeaponKind kind, float dist, bool bipod_supported = false, bool assault_vanguard = false) noexcept {
    switch (kind) {
        case WeaponKind::Sniper:
            // V2.4: 拉栓后重寻视野目标停顿 0.65s（原 0.25s 过快导致高频炮台收割）
            return BurstProfile{1, 0.067f, 0.65f, 0.0040f};
        case WeaponKind::Shotgun:
            return BurstProfile{1, 0.08f, 0.12f, 0.0f};
        case WeaponKind::Sidearm:
            // 问题 10: 副武器手枪保持单发脉冲防半自动卡扳机，<=10m 贴脸稍快补枪，中距稳准星保 CU
            return (dist <= 10.0f) ? BurstProfile{1, 0.08f, 0.14f, 0.0f}
                                   : BurstProfile{1, 0.08f, 0.18f, 0.0f};
        case WeaponKind::SLR:
            // V2.6 + Phase 1: >75m 远距放慢节拍充分回正，保 CU 严口径
            if (dist < 25.0f)  return BurstProfile{1, 0.067f, 0.14f, 0.0045f};
            if (dist <= 45.0f) return BurstProfile{1, 0.067f, 0.21f, 0.0045f};
            if (dist <= 75.0f) return BurstProfile{1, 0.067f, 0.28f, 0.0045f};
            return BurstProfile{1, 0.067f, 0.34f, 0.0045f};
        case WeaponKind::LMG:
            // Wave S2-A1:
            // 1) 架枪态：全距离强压制连射 + 极低后坐 (0.0010f) 发挥脚架激光准度；
            // 2) 站立近战保命对枪 (<=18m)：减少点射停顿，持续输出利用 BF1 LMG 越射越准机制；
            // 3) 站立中远距未架枪 (>18m)：短点射控枪收割，防止站立泼水飘枪。
            if (bipod_supported) {
                if (dist <= 55.0f) return BurstProfile{22, 2.20f, 0.14f, 0.0005f};
                return BurstProfile{16, 1.65f, 0.18f, 0.0005f};
            }
            // v0.4 CQB: 收敛未架枪 LMG 中远距泼水，>40m 改 5 发短点射控枪保 CU
            if (dist <= 18.0f) return BurstProfile{8,  0.80f, 0.24f, 0.0032f};
            if (dist <= 40.0f) return BurstProfile{7,  0.75f, 0.24f, 0.0032f};
            if (dist <= 65.0f) return BurstProfile{5,  0.52f, 0.28f, 0.0035f};
            return BurstProfile{3, 0.35f, 0.34f, 0.0035f};
        case WeaponKind::SMG:
        default:
            // v0.4 CQB: <=22m 强压制连射，22..38m 改为 5 发短点射让 BF1 正散布圈定期回正，拉升 20-40m CU 命中率
            if (dist < 14.0f)  return BurstProfile{18, 1.55f, 0.05f, 0.0018f};
            if (dist <= 22.0f) return BurstProfile{10, 0.90f, 0.10f, 0.0022f};
            if (dist <= 38.0f) return BurstProfile{5,  0.45f, 0.18f, 0.0024f};
            return BurstProfile{4, 0.35f, 0.24f, 0.0025f};
    }
}

inline char ToLowerAsciiCombat(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

bool ContainsAsciiCICombat(const char* hay, const char* needle) noexcept {
    if (!hay || !needle || !needle[0]) return false;
    for (size_t i = 0; i < 160 && hay[i] != '\0'; ++i) {
        size_t j = 0;
        while (needle[j] != '\0' && (i + j) < 160 && hay[i + j] != '\0' &&
               ToLowerAsciiCombat(hay[i + j]) == ToLowerAsciiCombat(needle[j])) {
            ++j;
        }
        if (needle[j] == '\0') return true;
    }
    return false;
}

bool SafeReadCStringCombat(const IBf1Runtime& rt, uintptr_t ptr, char* out, size_t cap) noexcept {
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
// 严禁读取失败默认当坦克（未知/开放/骑兵/野战炮一律放行，仅明确命中重甲资产名才拦截）
bool IsEnclosedArmorOccupantCombat(const IBf1Runtime& rt, uintptr_t player, uintptr_t soldier) noexcept {
    if (!IsValidUserPtr(player)) return false;
    const uintptr_t attached = rt.SafeReadPtr64(player + OFF_CP_ATTACHED_CTRL);
    if (!IsValidUserPtr(attached)) return false;
    if (IsValidUserPtr(soldier) && attached == soldier) return false;
    const uintptr_t data_ptr = rt.SafeReadPtr64(attached + OFF_VEH_ENTITY_DATA);
    if (!IsValidUserPtr(data_ptr)) return false;
    const uintptr_t name_ptr = rt.SafeReadPtr64(data_ptr + OFF_VEH_DATA_ASSET_NAME);
    char name_buf[128]{};
    if (!IsValidUserPtr(name_ptr) || !SafeReadCStringCombat(rt, name_ptr, name_buf, sizeof(name_buf)) || name_buf[0] == '\0') {
        return false;
    }
    // 1. 开放载具/固定武器/骑兵/摩托/快艇：明确放行（可击杀暴露乘员）
    if (ContainsAsciiCICombat(name_buf, "stationary") ||
        ContainsAsciiCICombat(name_buf, "fieldgun") ||
        ContainsAsciiCICombat(name_buf, "fk96") ||
        ContainsAsciiCICombat(name_buf, "qf1") ||
        ContainsAsciiCICombat(name_buf, "hmg") ||
        ContainsAsciiCICombat(name_buf, "vickers") ||
        ContainsAsciiCICombat(name_buf, "maxim") ||
        ContainsAsciiCICombat(name_buf, "aa_") ||
        ContainsAsciiCICombat(name_buf, "antiair") ||
        ContainsAsciiCICombat(name_buf, "coastal") ||
        ContainsAsciiCICombat(name_buf, "mortar") ||
        ContainsAsciiCICombat(name_buf, "moto") ||
        ContainsAsciiCICombat(name_buf, "sidecar") ||
        ContainsAsciiCICombat(name_buf, "horse") ||
        ContainsAsciiCICombat(name_buf, "cavalry") ||
        ContainsAsciiCICombat(name_buf, "scoutcar") ||
        ContainsAsciiCICombat(name_buf, "car_scout") ||
        ContainsAsciiCICombat(name_buf, "boat") ||
        ContainsAsciiCICombat(name_buf, "mas_") ||
        ContainsAsciiCICombat(name_buf, "landingcraft")) {
        return false;
    }
    // 2. 封闭重甲载具白名单：仅命中明确重甲资产才禁轻武器刮痧（含 BF1 官方带连字符/DLC 变体名）
    return ContainsAsciiCICombat(name_buf, "tank") ||
           ContainsAsciiCICombat(name_buf, "markv") ||
           ContainsAsciiCICombat(name_buf, "landship") ||
           ContainsAsciiCICombat(name_buf, "a7v") ||
           ContainsAsciiCICombat(name_buf, "ft17") ||
           ContainsAsciiCICombat(name_buf, "ft-17") ||
           ContainsAsciiCICombat(name_buf, "renault") ||
           ContainsAsciiCICombat(name_buf, "chamond") ||
           ContainsAsciiCICombat(name_buf, "poutilov") ||
           ContainsAsciiCICombat(name_buf, "garford") ||
           ContainsAsciiCICombat(name_buf, "armoredcar") ||
           ContainsAsciiCICombat(name_buf, "armouredcar") ||
           ContainsAsciiCICombat(name_buf, "ehrhart") ||
           ContainsAsciiCICombat(name_buf, "romfell") ||
           ContainsAsciiCICombat(name_buf, "austin") ||
           ContainsAsciiCICombat(name_buf, "artillerytruck") ||
           ContainsAsciiCICombat(name_buf, "truck_artillery") ||
           ContainsAsciiCICombat(name_buf, "heavybomber") ||
           ContainsAsciiCICombat(name_buf, "bomber") ||
           ContainsAsciiCICombat(name_buf, "fighter") ||
           ContainsAsciiCICombat(name_buf, "attackplane") ||
           ContainsAsciiCICombat(name_buf, "airship") ||
           ContainsAsciiCICombat(name_buf, "zeppelin") ||
           ContainsAsciiCICombat(name_buf, "dreadnought") ||
           ContainsAsciiCICombat(name_buf, "armoredtrain") ||
           ContainsAsciiCICombat(name_buf, "behemoth") ||
           ContainsAsciiCICombat(name_buf, "char2c");
}

// Stage 2 (S2-3): 判断当前手持是否为反坦克/重型道具武器（火箭筒/反坦枪/K弹/反坦手雷等 100% 放行）
bool IsHoldingAntiArmorWeaponCombat(const IBf1Runtime& rt, int32_t bot_idx) noexcept {
    const int32_t act_slot = rt.ReadActiveWeaponSlotIndex(bot_idx);
    if (act_slot >= 2) {
        return true; // 槽位 2+ 为装备/反坦火箭筒/K弹/反坦手雷/炸药，严禁拦截！
    }
    const int32_t probe_slot = (act_slot >= 0) ? act_slot : 0;
    char wname[128]{};
    if (rt.ReadWeaponAssetName(bot_idx, probe_slot, wname, sizeof(wname)) && wname[0] != '\0') {
        if (ContainsAsciiCICombat(wname, "tankgewehr") ||
            ContainsAsciiCICombat(wname, "antitank") ||
            ContainsAsciiCICombat(wname, "at_rocket") ||
            ContainsAsciiCICombat(wname, "rocketgun") ||
            ContainsAsciiCICombat(wname, "kbullet") ||
            ContainsAsciiCICombat(wname, "k_bullet") ||
            ContainsAsciiCICombat(wname, "atgrenade") ||
            ContainsAsciiCICombat(wname, "dynamite") ||
            ContainsAsciiCICombat(wname, "limpet") ||
            ContainsAsciiCICombat(wname, "atmine") ||
            ContainsAsciiCICombat(wname, "mortar")) {
            return true;
        }
    }
    return false;
}

} // namespace

// ============================================================================
// 纯数学工具实现
// ============================================================================
float NormRad(float a) noexcept {
    if (!std::isfinite(a)) {
        return 0.0f;
    }
    float r = std::fmod(a + kPi, kTwoPi);
    if (r < 0.0f) {
        r += kTwoPi;
    }
    return r - kPi;
}

float Wrap2Pi(float a) noexcept {
    if (!std::isfinite(a)) {
        return 0.0f;
    }
    float r = std::fmod(a, kTwoPi);
    if (r < 0.0f) {
        r += kTwoPi;
    }
    return r;
}

float SolveQuadraticInterceptTime(const Vec3& rel_pos,
                                  const Vec3& target_vel,
                                  float bullet_speed) noexcept {
    if (!IsFiniteVec3(rel_pos) || !IsFiniteVec3(target_vel) ||
        !std::isfinite(bullet_speed) || bullet_speed <= 1.0f) {
        return 0.0f;
    }

    const float c = rel_pos.x * rel_pos.x + rel_pos.y * rel_pos.y + rel_pos.z * rel_pos.z;
    const float d = std::sqrt(c);
    if (d < 1e-4f) {
        return 0.0f;
    }

    const float v_sq = target_vel.x * target_vel.x + target_vel.y * target_vel.y + target_vel.z * target_vel.z;
    const float a = v_sq - bullet_speed * bullet_speed;
    const float b = 2.0f * (target_vel.x * rel_pos.x + target_vel.y * rel_pos.y + target_vel.z * rel_pos.z);
    const float disc = b * b - 4.0f * a * c;

    float t = d / bullet_speed;
    if (disc >= 0.0f && std::fabs(a) >= 1e-4f) {
        const float sqrt_disc = std::sqrt(disc);
        const float inv_2a = 1.0f / (2.0f * a);
        const float t1 = (-b - sqrt_disc) * inv_2a;
        const float t2 = (-b + sqrt_disc) * inv_2a;

        bool has_pos = false;
        float best_t = 0.0f;
        if (t1 > 0.0f && std::isfinite(t1)) {
            best_t = t1;
            has_pos = true;
        }
        if (t2 > 0.0f && std::isfinite(t2)) {
            if (!has_pos || t2 < best_t) {
                best_t = t2;
                has_pos = true;
            }
        }
        if (has_pos) {
            t = best_t;
        }
    }

    return ClampF(t, 0.0f, 0.80f);
}

float ComputeNetBulletDrop(float dist,
                           float travel_time,
                           float bullet_speed,
                           float gravity,
                           float zero_dist) noexcept {
    if (!std::isfinite(dist) || !std::isfinite(travel_time) ||
        !std::isfinite(bullet_speed) || !std::isfinite(gravity) || !std::isfinite(zero_dist)) {
        return 0.0f;
    }
    if (dist <= zero_dist || bullet_speed <= 1.0f || gravity <= 0.0f || travel_time <= 0.0f) {
        return 0.0f;
    }
    const float t0 = zero_dist / bullet_speed;
    const float drop = 0.5f * gravity * travel_time * (travel_time - t0);
    if (!std::isfinite(drop) || drop < 0.0f) {
        return 0.0f;
    }
    return drop;
}

float ComputeTangentialAngularSpeed(const Vec3& rel_pos,
                                    const Vec3& target_vel) noexcept {
    if (!IsFiniteVec3(rel_pos) || !IsFiniteVec3(target_vel)) {
        return 0.0f;
    }
    const float d = Len3D(rel_pos);
    const float d_safe = (d > 0.1f) ? d : 0.1f;
    const float v_sq = target_vel.x * target_vel.x + target_vel.y * target_vel.y + target_vel.z * target_vel.z;
    float v_rad = 0.0f;
    if (d > 1e-4f) {
        v_rad = (target_vel.x * rel_pos.x + target_vel.y * rel_pos.y + target_vel.z * rel_pos.z) / d;
    }
    // P0-1 红队修补：强制 std::max(0.0f, ...) 防止浮点舍入导致负数开根号产生 NaN
    const float v_tan_sq = std::max(0.0f, v_sq - v_rad * v_rad);
    const float omega = std::sqrt(v_tan_sq) / d_safe;
    return std::isfinite(omega) ? omega : 0.0f;
}

void RotateNavToLocalMove(float nav_yaw,
                          float out_yaw,
                          float nav_fwd,
                          float scale,
                          float& out_fwd,
                          float& out_strafe) noexcept {
    if (!std::isfinite(nav_yaw) || !std::isfinite(out_yaw) ||
        !std::isfinite(nav_fwd) || !std::isfinite(scale)) {
        out_fwd    = 0.0f;
        out_strafe = 0.0f;
        return;
    }
    // P0-2 红队修补：严格复刻 0x1800BB356 的导航角 -> 视角坐标系旋转
    const float d = NormRad(nav_yaw - out_yaw);
    const float mag = scale * nav_fwd;
    out_fwd    = ClampF(mag * std::cos(d), -1.0f, 1.0f);
    out_strafe = ClampF(mag * std::sin(d), -1.0f, 1.0f);
}

ActiveWeaponBallistics ReadActiveWeaponBallistics(uintptr_t client_weapon,
                                                  const IBf1Runtime& rt) noexcept {
    ActiveWeaponBallistics out{};
    const uintptr_t bf1_exe_base = rt.GetBf1ExeBase();
    if (!IsValidUserPtr(client_weapon) || !IsValidUserPtr(bf1_exe_base)) {
        return out;
    }

    // P1-5 红队修补：4 跳武器指针链全程经原生安全读（同时兼容 ClientWeapon* 直接传入与 ClientSoldierWeapon* +0x288 间接传入，以及两版 exe vtable）
    auto is_wf_vtable = [&](uintptr_t cand_wf) noexcept -> bool {
        if (!IsValidUserPtr(cand_wf)) return false;
        const uintptr_t vt = rt.SafeReadPtr64(cand_wf);
        return (vt == bf1_exe_base + OFF_BF1_WF_VTABLE) ||
               (vt == bf1_exe_base + OFF_BF1_WF_VTABLE_LEGACY);
    };
    uintptr_t wf = rt.SafeReadPtr64(client_weapon + OFF_CW_WEAPON_FIRING);
    if (!is_wf_vtable(wf)) {
        const uintptr_t cw = rt.SafeReadPtr64(client_weapon + OFF_CSW_CLIENT_WEAPON);
        if (IsValidUserPtr(cw)) {
            wf = rt.SafeReadPtr64(cw + OFF_CW_WEAPON_FIRING);
        }
        if (!is_wf_vtable(wf)) {
            return out;
        }
    }

    const uintptr_t wfd = rt.SafeReadPtr64(wf + OFF_WF_FIRING_DATA);
    if (!IsValidUserPtr(wfd)) {
        return out;
    }
    const uintptr_t ffd = rt.SafeReadPtr64(wfd + OFF_WFD_FIRING_FUNC_DATA);
    if (!IsValidUserPtr(ffd)) {
        return out;
    }

    const float vx = rt.SafeReadF32(ffd + OFF_FFD_INITIAL_SPEED + 0U);
    const float vy = rt.SafeReadF32(ffd + OFF_FFD_INITIAL_SPEED + 4U);
    const float vz = rt.SafeReadF32(ffd + OFF_FFD_INITIAL_SPEED + 8U);
    const float spd = std::sqrt(vx * vx + vy * vy + vz * vz);
    if (!std::isfinite(spd) || spd < 80.0f || spd > 1500.0f) {
        return out;
    }

    float grav = 12.0f;
    const uintptr_t proj = rt.SafeReadPtr64(ffd + OFF_FFD_PROJ_DATA);
    if (IsValidUserPtr(proj)) {
        const float raw_g = std::fabs(rt.SafeReadF32(proj + OFF_PROJ_GRAVITY));
        if (std::isfinite(raw_g) && raw_g >= 0.5f && raw_g <= 40.0f) {
            grav = raw_g;
        }
    }

    out.muzzle_speed = spd;
    out.gravity      = grav;
    out.from_engine  = true;
    return out;
}

ActiveWeaponBallistics GetFallbackBallistics(WeaponKind kind) noexcept {
    switch (kind) {
        case WeaponKind::SMG:     return ActiveWeaponBallistics{420.0f, 12.0f, false};
        case WeaponKind::Shotgun: return ActiveWeaponBallistics{320.0f, 12.0f, false};
        case WeaponKind::SLR:     return ActiveWeaponBallistics{720.0f, 12.0f, false};
        case WeaponKind::LMG:     return ActiveWeaponBallistics{780.0f, 12.0f, false};
        case WeaponKind::Sniper:  return ActiveWeaponBallistics{800.0f, 12.0f, false};
        case WeaponKind::Sidearm: return ActiveWeaponBallistics{330.0f, 12.0f, false};
    }
    return ActiveWeaponBallistics{420.0f, 12.0f, false};
}

inline int32_t GcdI32(int32_t a, int32_t b) noexcept {
    while (b != 0) {
        const int32_t t = a % b;
        a = b;
        b = t;
    }
    return a;
}

inline int32_t FindBalancedStride(int32_t n) noexcept {
    if (n <= 2) return 1;
    // 选取最接近黄金比例 (0.618*n) 且与 n 互质的步长，确保红蓝队/奇偶槽位高度均衡
    int32_t target = static_cast<int32_t>(static_cast<float>(n) * 0.6180339887f + 0.5f);
    if (target < 1) target = 1;
    if (target >= n) target = n - 1;
    for (int32_t d = 0; d < n; ++d) {
        const int32_t c1 = target + d;
        if (c1 < n && GcdI32(c1, n) == 1) return c1;
        const int32_t c2 = target - d;
        if (c2 >= 1 && GcdI32(c2, n) == 1) return c2;
    }
    return 1;
}

int32_t ComputePresetBotRank(uint32_t preset, int32_t bot_idx, int32_t bot_count) noexcept {
    if (preset == 4U) {
        return 150; // hell: 全员 150 级 PRO 哥
    }
    if (bot_idx < 0) bot_idx = 0;
    const int32_t n = (bot_count > 0 && bot_count <= MAX_BOTS) ? bot_count : 63;
    // 按 bf1bot 奇偶分队规则（偶数=T2，奇数=T1）在队内独立对称分层，保证任意人数局红蓝 PRO/各段位 1:1 绝对均衡
    const int32_t idx_mod  = bot_idx % n;
    const int32_t parity   = idx_mod & 1;
    const int32_t team_n   = (parity == 0) ? ((n + 1) / 2) : (n / 2);
    const int32_t safe_tn  = (team_n > 0) ? team_n : 1;
    const int32_t team_idx = idx_mod / 2;
    const int32_t stride   = FindBalancedStride(safe_tn);
    const int32_t slot     = (team_idx * stride + static_cast<int32_t>(preset & 3U) * 11 + parity * 7 + 5) % safe_tn;
    const float q          = (static_cast<float>(slot) + 0.5f) / static_cast<float>(safe_tn);

    // 桶内具体等级用 SplitMix64 确定性采样
    uint64_t z = (static_cast<uint64_t>(bot_idx) + 1ULL) * 0x9E3779B97F4A7C15ULL ^
                 (static_cast<uint64_t>(preset) * 0xBF58476D1CE4E5B9ULL + 0x94D049BB133111EBULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z = z ^ (z >> 31);
    const float sub_u = static_cast<float>(static_cast<double>(z >> 11) * (1.0 / 9007199254740992.0));

    switch (preset) {
        case 0U: // supernoob: 55% 薯条(1-25), 35% 休闲(26-60), 10% 中坚低段(61-85), 0% 老兵/Pro
            if (q < 0.55f) return SampleBucketRank(1, 25, sub_u);
            if (q < 0.90f) return SampleBucketRank(26, 60, sub_u);
            return SampleBucketRank(61, 85, sub_u);

        case 1U: // noob: 35% 薯条(1-25), 35% 休闲(26-60), 20% 中坚(61-100), 7% 老兵(101-139), 3% Pro(140-150, 约1.6%为150级)
            if (q < 0.35f) return SampleBucketRank(1, 25, sub_u);
            if (q < 0.70f) return SampleBucketRank(26, 60, sub_u);
            if (q < 0.90f) return SampleBucketRank(61, 100, sub_u);
            if (q < 0.968f) return SampleBucketRank(101, 139, sub_u);
            if (q >= 0.984f) return 150;
            return SampleBucketRank(140, 149, sub_u);

        case 3U: // hard: 0% 薯条, 5% 休闲(26-60), 15% 中坚(61-100), 35% 老兵(101-139), 45% Pro(140-150, 其中19%必为150级 -> 63人局12个150级)
            if (q < 0.05f) return SampleBucketRank(26, 60, sub_u);
            if (q < 0.20f) return SampleBucketRank(61, 100, sub_u);
            if (q < 0.55f) return SampleBucketRank(101, 139, sub_u);
            if (q >= 0.81f) return 150;
            return SampleBucketRank(140, 149, sub_u);

        case 2U: // nolimit (默认): 20% 薯条(1-25), 28% 休闲(26-60), 27% 中坚(61-100), 15% 老兵(101-139), 10% Pro(140-150, 3.5%为150级 -> 63人局2个150级)
        default:
            if (q < 0.20f) return SampleBucketRank(1, 25, sub_u);
            if (q < 0.48f) return SampleBucketRank(26, 60, sub_u);
            if (q < 0.75f) return SampleBucketRank(61, 100, sub_u);
            if (q < 0.90f) return SampleBucketRank(101, 139, sub_u);
            if (q >= 0.965f) return 150;
            return SampleBucketRank(140, 149, sub_u);
    }
}

RankSkillProfile ComputeRankSkillProfile(int32_t rank) noexcept {
    if (rank < BOT_RANK_MIN) rank = BOT_RANK_MIN;
    if (rank > BOT_RANK_MAX) rank = BOT_RANK_MAX;

    // Aim Batch C-1 (AIM-REALISM-AUDIT.md v1.1 §3.3 五档温和重标定):
    // [经验参数: 对标人类 FPS 生理反应与 VU 原版梯度; 边界失效场景: 极窄走廊站桩对射时低等级 40 发泼水仍有近距贴脸擦中威胁]
    //   1..25   萌新兵:   error 3.20->2.45, react 0.380->0.310, turn 3.4->4.8, smooth 0.135->0.112
    //  26..60   普通步兵: error 2.45->1.75, react 0.310->0.250, turn 4.8->6.6, smooth 0.112->0.088
    //  61..100  熟练老兵: error 1.75->1.15, react 0.250->0.200, turn 6.6->8.4, smooth 0.088->0.068
    // 101..139  精英骨干: error 1.15->0.72, react 0.200->0.165, turn 8.4->9.8, smooth 0.068->0.050
    // 140..150  顶分段PRO: error 0.72->0.50, react 0.165->0.140, turn 9.8->11.0, smooth 0.050->0.036
    RankSkillProfile p{};
    if (rank <= 25) {
        const float t = static_cast<float>(rank - 1) / 24.0f;
        p.error_scale       = LerpF(3.20f, 2.45f, t);
        p.base_reaction_sec = LerpF(0.380f, 0.310f, t);
        p.track_lag_sec     = LerpF(0.240f, 0.170f, t);
        p.acq_tau_sec       = LerpF(0.65f, 0.48f, t);
        p.flinch_scale      = LerpF(2.00f, 1.60f, t);
        p.max_turn_rad_s    = LerpF(3.4f, 4.8f, t);
        p.aim_smooth_tau    = LerpF(0.135f, 0.112f, t);
        p.turn_react_scale  = LerpF(0.105f, 0.085f, t);
        p.sniper_sway_mrad  = LerpF(3.00f, 2.40f, t);
        p.sniper_pause_sec  = LerpF(2.15f, 1.85f, t);
        p.sniper_lead_err   = LerpF(0.24f, 0.19f, t);
    } else if (rank <= 60) {
        const float t = static_cast<float>(rank - 25) / 35.0f;
        p.error_scale       = LerpF(2.45f, 1.75f, t);
        p.base_reaction_sec = LerpF(0.310f, 0.250f, t);
        p.track_lag_sec     = LerpF(0.170f, 0.110f, t);
        p.acq_tau_sec       = LerpF(0.48f, 0.34f, t);
        p.flinch_scale      = LerpF(1.60f, 1.25f, t);
        p.max_turn_rad_s    = LerpF(4.8f, 6.6f, t);
        p.aim_smooth_tau    = LerpF(0.112f, 0.088f, t);
        p.turn_react_scale  = LerpF(0.085f, 0.070f, t);
        p.sniper_sway_mrad  = LerpF(2.40f, 1.80f, t);
        p.sniper_pause_sec  = LerpF(1.85f, 1.65f, t);
        p.sniper_lead_err   = LerpF(0.19f, 0.14f, t);
    } else if (rank <= 100) {
        const float t = static_cast<float>(rank - 60) / 40.0f;
        p.error_scale       = LerpF(1.75f, 1.15f, t);
        p.base_reaction_sec = LerpF(0.250f, 0.200f, t);
        p.track_lag_sec     = LerpF(0.110f, 0.065f, t);
        p.acq_tau_sec       = LerpF(0.34f, 0.22f, t);
        p.flinch_scale      = LerpF(1.25f, 0.95f, t);
        p.max_turn_rad_s    = LerpF(6.6f, 8.4f, t);
        p.aim_smooth_tau    = LerpF(0.088f, 0.068f, t);
        p.turn_react_scale  = LerpF(0.070f, 0.062f, t);
        p.sniper_sway_mrad  = LerpF(1.80f, 1.20f, t);
        p.sniper_pause_sec  = LerpF(1.65f, 1.50f, t);
        p.sniper_lead_err   = LerpF(0.14f, 0.09f, t);
    } else if (rank <= 139) {
        const float t = static_cast<float>(rank - 100) / 39.0f;
        p.error_scale       = LerpF(1.15f, 0.72f, t);
        p.base_reaction_sec = LerpF(0.200f, 0.165f, t);
        p.track_lag_sec     = LerpF(0.065f, 0.042f, t);
        p.acq_tau_sec       = LerpF(0.22f, 0.16f, t);
        p.flinch_scale      = LerpF(0.95f, 0.75f, t);
        p.max_turn_rad_s    = LerpF(8.4f, 9.8f, t);
        p.aim_smooth_tau    = LerpF(0.068f, 0.050f, t);
        p.turn_react_scale  = LerpF(0.062f, 0.058f, t);
        p.sniper_sway_mrad  = LerpF(1.20f, 0.65f, t);
        p.sniper_pause_sec  = LerpF(1.75f, 1.50f, t);
        p.sniper_lead_err   = LerpF(0.09f, 0.045f, t);
    } else {
        const float t = static_cast<float>(rank - 139) / 11.0f;
        p.error_scale       = LerpF(0.72f, 0.50f, t);
        p.base_reaction_sec = LerpF(0.165f, 0.140f, t);
        p.track_lag_sec     = LerpF(0.042f, 0.030f, t);
        p.acq_tau_sec       = LerpF(0.16f, 0.13f, t);
        p.flinch_scale      = LerpF(0.75f, 0.65f, t);
        p.max_turn_rad_s    = LerpF(9.8f, 11.0f, t);
        p.aim_smooth_tau    = LerpF(0.050f, 0.036f, t);
        p.turn_react_scale  = LerpF(0.058f, 0.050f, t);
        p.sniper_sway_mrad  = LerpF(0.65f, 0.45f, t);
        p.sniper_pause_sec  = LerpF(1.50f, 1.35f, t);
        p.sniper_lead_err   = LerpF(0.045f, 0.03f, t);
    }
    return p;
}

// ============================================================================
// VuCombatEngine 成员实现
// ============================================================================
VuCombatEngine::VuCombatEngine() noexcept {
    Reset();
}

void VuCombatEngine::InitBotRngAndTraits(int32_t bot_idx) noexcept {
    BotCombatRuntime& st = states_[bot_idx];
    st.rng_state = 0x9E3779B97F4A7C15ULL ^ (static_cast<uint64_t>(bot_idx + 1) * 0xBF58476D1CE4E5B9ULL);
    (void)NextU64(st.rng_state);
    st.inaccuracy_trait = Uniform01(st.rng_state);
    st.reaction_trait   = Uniform01(st.rng_state);
}

void VuCombatEngine::Reset() noexcept {
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        ResetBot(i);
    }
}

void VuCombatEngine::ResetBot(int32_t bot_idx) noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return;
    }
    states_[bot_idx]  = BotCombatRuntime{};
    handoff_[bot_idx] = BotCombatHandoff{};
    InitBotRngAndTraits(bot_idx);
}

bool VuCombatEngine::IsInActiveCombat(int32_t bot_idx, uint64_t now_tick) const noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return false;
    }
    const BotCombatHandoff& h = handoff_[bot_idx];
    if (h.tactical_advancing || h.last_combat_tick == 0ULL || now_tick < h.last_combat_tick) {
        return false;
    }
    // 0.5s (15 ticks) 脱战硬让权窗口 (GO §4.5 B)：无论 in_active_combat 是否残留，超时 >15 ticks 自动脱战
    return (now_tick - h.last_combat_tick) <= 15ULL;
}

bool VuCombatEngine::IsStoppingThisTick(int32_t bot_idx, uint64_t now_tick) const noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return false;
    }
    const BotCombatHandoff& h = handoff_[bot_idx];
    return h.in_active_combat && h.stopped_to_shoot && (h.last_combat_tick == now_tick);
}

bool VuCombatEngine::IsTacticalAdvancing(int32_t bot_idx, uint64_t now_tick) const noexcept {
    if (bot_idx < 0 || bot_idx >= MAX_BOTS) {
        return false;
    }
    const BotCombatHandoff& h = handoff_[bot_idx];
    return h.tactical_advancing && (h.advance_tick == now_tick);
}

WeaponKind VuCombatEngine::ClassifyWeapon(int32_t bot_idx,
                                          int32_t active_slot,
                                          int32_t observed_max_clip,
                                          const IBf1Runtime& rt) const noexcept {
    const int32_t query_slot = (active_slot >= 0 && active_slot < 8) ? active_slot : 0;
    char asset_name[196]{};
    const bool has_name = rt.ReadWeaponAssetName(bot_idx, query_slot, asset_name, sizeof(asset_name));
    // 问题 10: 激活槽位为 slot 1（副武器）时绝不读取基于 slot 0 的 sniper_flag 或按主兵种回退，统一走 Sidearm 节奏
    if (query_slot == 1) {
        if (has_name && (ContainsCaseInsensitive(asset_name, "Shotgun") ||
                         ContainsCaseInsensitive(asset_name, "SawedOff"))) {
            return WeaponKind::Shotgun;
        }
        return WeaponKind::Sidearm;
    }
    if (has_name) {
        if (ContainsCaseInsensitive(asset_name, "Shotgun") ||
            ContainsCaseInsensitive(asset_name, "Remington") ||
            ContainsCaseInsensitive(asset_name, "Winchester") ||
            ContainsCaseInsensitive(asset_name, "1897") ||
            ContainsCaseInsensitive(asset_name, "1900") ||
            ContainsCaseInsensitive(asset_name, "Auto5") ||
            ContainsCaseInsensitive(asset_name, "M97") ||
            ContainsCaseInsensitive(asset_name, "Model10") ||
            ContainsCaseInsensitive(asset_name, "12g") ||
            ContainsCaseInsensitive(asset_name, "Sjogren")) {
            return WeaponKind::Shotgun;
        }
        if (ContainsCaseInsensitive(asset_name, "SideArms/")) {
            return WeaponKind::Sidearm;
        }
        // V1.2 P0-3 勘误修正：Pedersen 为 41 发连发半自动，Fedorov 为全自动突击步枪
        if (ContainsCaseInsensitive(asset_name, "Pedersen")) {
            return WeaponKind::SLR;
        }
        if (ContainsCaseInsensitive(asset_name, "Fedorov") ||
            ContainsCaseInsensitive(asset_name, "MP18") ||
            ContainsCaseInsensitive(asset_name, "Hellriegel") ||
            ContainsCaseInsensitive(asset_name, "Automatico") ||
            ContainsCaseInsensitive(asset_name, "BerettaM1918") ||
            ContainsCaseInsensitive(asset_name, "Ribeyrolles") ||
            ContainsCaseInsensitive(asset_name, "MaximSMG") ||
            ContainsCaseInsensitive(asset_name, "SMG08") ||
            ContainsCaseInsensitive(asset_name, "Annihilator") ||
            ContainsCaseInsensitive(asset_name, "Thompson") ||
            ContainsCaseInsensitive(asset_name, "Maschinenpistole") ||
            ContainsCaseInsensitive(asset_name, "RSC_SMG") ||
            ContainsCaseInsensitive(asset_name, "RSC1918") ||
            ContainsCaseInsensitive(asset_name, "TrenchCarbine") ||
            ContainsCaseInsensitive(asset_name, "FrommerStopAuto") ||
            ContainsCaseInsensitive(asset_name, "SMG")) {
            return WeaponKind::SMG;
        }
    }

    const int32_t bot_class = rt.ReadBotClass(bot_idx);
    // 突击兵绝不允许被原生 sniper_cache 脏标记 (如 Winchester1897 snp=3) 误归类为栓动狙击枪！
    if (bot_class != 0) {
        const uint8_t sniper_flag = rt.ReadSniperFlag(bot_idx);
        if (sniper_flag != 0U ||
            (has_name && (ContainsCaseInsensitive(asset_name, "Sniper") ||
                          ContainsCaseInsensitive(asset_name, "Marksman") ||
                          ContainsCaseInsensitive(asset_name, "Russian1895") ||
                          ContainsCaseInsensitive(asset_name, "Martini") ||
                          ContainsCaseInsensitive(asset_name, "Lebel") ||
                          ContainsCaseInsensitive(asset_name, "Mosin") ||
                          ContainsCaseInsensitive(asset_name, "Arisaka") ||
                          ContainsCaseInsensitive(asset_name, "Carcano") ||
                          ContainsCaseInsensitive(asset_name, "Ross") ||
                          ContainsCaseInsensitive(asset_name, "Enfield") ||
                          ContainsCaseInsensitive(asset_name, "M1903") ||
                          ContainsCaseInsensitive(asset_name, "Gewehr98") ||
                          ContainsCaseInsensitive(asset_name, "SMLE")))) {
            return WeaponKind::Sniper;
        }
    }

    switch (bot_class) {
        case 0:
            if (observed_max_clip > 0 && observed_max_clip <= 8) {
                return WeaponKind::Shotgun;
            }
            return WeaponKind::SMG;
        case 1:  return WeaponKind::SLR;
        case 2:  return WeaponKind::LMG;
        case 3:  return WeaponKind::Sniper;
        default: return WeaponKind::SMG;
    }
}

float VuCombatEngine::ResolveBaseMrad(WeaponKind kind, const BrainSharedState& shared) const noexcept {
    // Aim Batch C-1 (AIM-REALISM-AUDIT.md v1.1 §3.2 #2): 移除 min(2.5) / min(3.0) 硬下钳，恢复各武器真实基础散布梯度
    // [经验参数: SMG 4.5 / Shotgun 5.4 / SLR 4.0 / LMG 5.4 / Sniper 4.2 mrad; 保留外部自定义 BrainSharedState 覆写能力]
    float base = 4.2f;
    switch (kind) {
        case WeaponKind::Sniper:
            base = (shared.combat_sniper_base_mrad > 0.1f && std::isfinite(shared.combat_sniper_base_mrad))
                       ? shared.combat_sniper_base_mrad : 4.2f;
            break;
        case WeaponKind::SMG:
            if (shared.combat_assault_base_mrad > 0.1f && std::isfinite(shared.combat_assault_base_mrad)) {
                base = (std::fabs(shared.combat_assault_base_mrad - 4.6f) < 0.05f)
                           ? 4.5f
                           : shared.combat_assault_base_mrad;
            } else {
                base = 4.5f;
            }
            break;
        case WeaponKind::SLR:
            base = (shared.combat_medic_base_mrad > 0.1f && std::isfinite(shared.combat_medic_base_mrad))
                       ? shared.combat_medic_base_mrad : 4.0f;
            break;
        case WeaponKind::LMG:
            base = (shared.combat_support_base_mrad > 0.1f && std::isfinite(shared.combat_support_base_mrad))
                       ? std::max(shared.combat_support_base_mrad, 5.4f) : 5.4f;
            break;
        case WeaponKind::Shotgun:
            if (shared.combat_shotgun_base_mrad > 0.1f && std::isfinite(shared.combat_shotgun_base_mrad)) {
                base = (std::fabs(shared.combat_shotgun_base_mrad - 5.8f) < 0.05f)
                           ? 5.4f
                           : shared.combat_shotgun_base_mrad;
            } else {
                base = 5.4f;
            }
            break;
        case WeaponKind::Sidearm:
            base = 4.8f;
            break;
    }
    const float scale = (shared.combat_error_scale >= 0.0f && std::isfinite(shared.combat_error_scale))
                            ? shared.combat_error_scale : 1.0f;
    return base * scale;
}

int32_t VuCombatEngine::OnCombat(CombatContext* ctx,
                                 IBf1Runtime& rt,
                                 BrainSharedState& shared,
                                 TargetingAggroSystem* targeting,
                                 bool urgent_cap_push,
                                 bool target_dir_hot_death_zone,
                                 bool ops_push_into_zone,
                                 bool ops_sprint_approach,
                                 bool ops_smoke_push,
                                 bool ops_retreating_def) noexcept {
    ++shared.combat_calls;

    if (!IsValidUserPtr(ctx) ||
        ctx->bot_idx < 0 || ctx->bot_idx >= MAX_BOTS ||
        !IsValidUserPtr(ctx->move_out) ||
        !IsValidUserPtr(ctx->bot_pos)) {
        ++shared.guard_skips;
        return 0;
    }

    const int32_t bot_idx = ctx->bot_idx;
    BotCombatRuntime& st  = states_[bot_idx];
    BotCombatHandoff& ho  = handoff_[bot_idx];

    // 热开关关闭：100% 透明安全态（走原版/7件套），重置重入标记以保障下次 0->1 热切安全
    if (shared.combat_enable == 0U) {
        st.active_takeover  = false;
        ho.in_active_combat = false;
        ho.stopped_to_shoot = false;
        return 0;
    }

    // 完全无弹药：交还原版处理切副武器/近战逻辑
    if (ctx->has_any_ammo == 0U) {
        st.active_takeover  = false;
        ho.in_active_combat = false;
        ho.stopped_to_shoot = false;
        return 0;
    }

    const uint64_t now_tick = rt.GetNowTick();
    const float dt = (std::isfinite(ctx->dt) && ctx->dt > 0.0f)
                         ? ClampF(ctx->dt, 0.005f, 0.15f)
                         : (1.0f / 30.0f);
    const float vel_grace_sec =
        (std::isfinite(shared.combat_vel_grace_sec) && shared.combat_vel_grace_sec >= 0.0f)
            ? ClampF(shared.combat_vel_grace_sec, 0.0f, 1.0f)
            : 0.25f;

    const uintptr_t r14 = ctx->combat_state;
    const bool r14_valid = IsValidUserPtr(r14);
    uintptr_t target_player  = 0ULL;
    uintptr_t target_soldier = 0ULL;
    if (r14_valid) {
        target_player  = rt.SafeReadPtr64(r14 + OFF_CS_TARGET_PLAYER);
        target_soldier = rt.SafeReadPtr64(r14 + OFF_CS_TARGET_SOLDIER);
    }
    // P0 止血：Hook E 跳板传 0 时，统一从 target_soldier (+0x4E0) -> +0x210 安全补读真实 HealthComponent，
    // 彻底消除 dealt_dmg 恒为 false 导致突击兵 >=18m 打 1.1s 就停火扭头盲冲的致命故障
    if (!IsValidUserPtr(ctx->target_health_comp) && IsValidUserPtr(target_soldier)) {
        const uintptr_t hc = rt.SafeReadPtr64(target_soldier + OFF_SOLDIER_HEALTH_COMP);
        if (IsValidUserPtr(hc)) {
            ctx->target_health_comp = hc;
        }
    }

    // Stage 2 (S2-3): VuCombat 入口双层封闭重甲门禁 — 仅禁普通轻武器对封闭重甲刮痧，手持反坦武器 100% 放行！
    if (IsValidUserPtr(target_player) &&
        IsEnclosedArmorOccupantCombat(rt, target_player, target_soldier) &&
        !IsHoldingAntiArmorWeaponCombat(rt, bot_idx)) {
        if (r14_valid) {
            *reinterpret_cast<uint8_t*>(r14 + OFF_CS_VISIBLE) = 0U;
        }
        ctx->move_out->fire = 0U;
        ctx->move_out->ads  = 0U;
        ho.in_active_combat = false;
        ho.stopped_to_shoot = false;
        return 1;
    }

    int32_t bot_team = ctx->team;
    if (bot_team != 1 && bot_team != 2) {
        BotSnapshot bs{};
        uint64_t dummy_skips = 0ULL;
        if (rt.ReadBotSnapshot(bot_idx, bs, dummy_skips) && bs.valid && (bs.team == 1 || bs.team == 2)) {
            bot_team = bs.team;
        } else {
            bot_team = 0;
        }
    }
    const bool ops_is_attacker =
        (shared.ops_mode_active != 0U) && (shared.ops_attacker_team > 0) && (bot_team == shared.ops_attacker_team);

    const uintptr_t spot_check_soldier = (target_soldier != 0ULL) ? target_soldier : st.last_target_soldier;
    const bool target_spotted_any = (spot_check_soldier != 0ULL) && rt.IsSoldierSpotted(spot_check_soldier);

    // Smoke Batch 2 (§4.2): 前置三态光学烟幕评估（零内部 +1.0m 二次抬高；Clear 态零触碰 Stage 2+ 黄金枪感）
    const bool smoke_flag_on =
        (targeting != nullptr) && ((shared.targeting_flags & kTargetingFlagSmoke) != 0U);
    const Vec3 bot_pos_probe = *ctx->bot_pos;
    const Vec3 eye_for_smoke = IsFiniteVec3(ctx->bot_eye_pos)
                                   ? ctx->bot_eye_pos
                                   : (IsFiniteVec3(bot_pos_probe)
                                          ? Vec3{bot_pos_probe.x, bot_pos_probe.y + 1.45f, bot_pos_probe.z}
                                          : Vec3{});
    bool has_smoke_probe_tgt = false;
    Vec3 smoke_probe_tgt{};
    if (ctx->visible != 0U && IsFiniteVec3(ctx->target_real_pos)) {
        smoke_probe_tgt = Vec3{
            ctx->target_real_pos.x,
            ctx->target_real_pos.y + 1.15f,
            ctx->target_real_pos.z
        };
        has_smoke_probe_tgt = true;
    } else if (st.has_prev_target_pos && IsFiniteVec3(st.last_aim_target_pos)) {
        smoke_probe_tgt     = st.last_aim_target_pos;
        has_smoke_probe_tgt = true;
    }
    const SmokeVis smoke_vis =
        (smoke_flag_on && has_smoke_probe_tgt && IsFiniteVec3(eye_for_smoke))
            ? targeting->ComputeSmokeVisibility(
                  eye_for_smoke, smoke_probe_tgt, now_tick, &rt, bot_idx, ctx->bot_soldier, target_soldier)
            : SmokeVis::Clear;
    const bool smoke_occluded   = (smoke_vis == SmokeVis::Occluded);
    const bool smoke_silhouette = (smoke_vis == SmokeVis::Silhouette);
    const bool self_eye_in_smoke =
        (smoke_flag_on && smoke_silhouette && IsFiniteVec3(eye_for_smoke))
            ? targeting->IsPointInsideActiveSmoke(eye_for_smoke, now_tick)
            : false;
    const bool eff_target_spotted = target_spotted_any && !smoke_occluded;

    // Stage 2 (S2-2): 脚架 1.5s 防抖窗口（防地面微抖 1 帧掉脚架导致 lmg_sweet_max 跌回 85m 强起冲锋）
    if (st.bipod_supported) {
        st.bipod_grace_until_tick = now_tick + 45ULL;
    }
    const bool effective_bipod = st.bipod_supported || (now_tick < st.bipod_grace_until_tick);
    const int32_t prev_eff_rank = st.last_rank;
    const bool can_bipod_suppress =
        effective_bipod && (st.last_weapon_kind == WeaponKind::LMG) && (ctx->clip >= 8);
    const bool can_ops_spotted_lmg_suppress =
        ops_is_attacker && eff_target_spotted && (st.last_weapon_kind == WeaponKind::LMG) &&
        !effective_bipod && (ctx->clip >= 10);
    float bipod_suppress_sec = 0.0f;
    if (can_bipod_suppress) {
        const float rank_frac = ClampF(static_cast<float>(prev_eff_rank) / 150.0f, 0.0f, 1.0f);
        bipod_suppress_sec = ops_is_attacker ? (3.2f + 1.0f * rank_frac) : (1.8f + 1.0f * rank_frac);
    } else if (can_ops_spotted_lmg_suppress) {
        bipod_suppress_sec = 1.2f;
    }
    const float eff_grace_sec = std::max(vel_grace_sec, bipod_suppress_sec);

    const bool tgt_is_human = (targeting != nullptr) && targeting->IsHumanTarget(target_player);

    // ------------------------------------------------------------------------
    // 可见性 vs 0.25s 遮挡宽限期 / 1.8~2.8s 架枪持续压制窗口判定
    // ------------------------------------------------------------------------
    bool in_grace = false;
    bool in_bipod_suppress = false;
    bool reacquired_after_occlusion = false;
    if (ctx->visible != 0U) {
        // v2.1.3 方案A: 仅对真人目标收紧微遮挡免重置门槛至 0.12s，Bot vs Bot 维持 v2.1.2 原版 0.20s
        if (st.lost_sight_sec > 0.12f) {
            reacquired_after_occlusion = true;
        }
        st.lost_sight_sec = 0.0f;
    } else {
        bool target_still_alive = false;
        if (st.active_takeover && st.has_prev_target_pos && st.last_valid_dist > 0.1f &&
            eff_grace_sec > 0.0f && st.lost_sight_sec < eff_grace_sec) {
            if (IsValidUserPtr(st.last_target_health)) {
                const float last_hp = rt.SafeReadF32(st.last_target_health + OFF_HEALTH_COMP_HP);
                target_still_alive = (std::isfinite(last_hp) && last_hp > 0.0f);
            } else if (st.last_target_soldier != 0ULL) {
                target_still_alive = true;
            }
        }

        st.lost_sight_sec += dt;
        if (!target_still_alive || st.lost_sight_sec > eff_grace_sec) {
            // 宽限期满或纯非战斗态：透明退还给原版巡逻/赶路逻辑
            st.active_takeover     = false;
            st.has_prev_target_pos = false;
            st.v_real              = Vec3{};
            st.v_seen              = Vec3{};
            st.settle_elapsed      = 0.0f;
            st.is_stopping         = false;
            st.in_breather_move    = false;
            st.stop_cycle_elapsed  = 0.0f;
            st.reaction_elapsed    = 0.0f;
            st.notice_delay        = 0.0f;
            st.reaction_ready      = false;
            st.acq_warmup_rem      = 0.0f;
            st.acq_peak_mult       = 0.0f;
            st.last_init_ang       = 0.0f;
            st.ads_hold_sec        = 0.0f;
            st.acquire_pending     = true;
            st.burst_shots_fired   = 0;
            st.burst_fire_sec      = 0.0f;
            st.in_burst_pause          = false;
            st.burst_pause_elapsed     = 0.0f;
            st.recoil_pitch_comp       = 0.0f;
            st.smoke_occluded_sec      = 0.0f;
            st.had_unsmoked_engagement = false;
            st.last_unsmoked_spotted   = false;
            st.was_smoke_occluded      = false;
            ho.in_active_combat        = false;
            ho.stopped_to_shoot    = false;
            return 0;
        }
        in_grace = true;
        in_bipod_suppress = (can_bipod_suppress && (st.lost_sight_sec > vel_grace_sec)) ||
                            can_ops_spotted_lmg_suppress;
    }

    // ------------------------------------------------------------------------
    // 正式接管 (return 1)
    // ------------------------------------------------------------------------
    ++shared.combat_takeovers;

    const Vec3 bot_pos = *ctx->bot_pos;
    // 检测独立瞬移/重生（即使 enable==0 时也自洽重置）
    if (st.has_prev_self_pos && IsFiniteVec3(bot_pos) && Dist3D(bot_pos, st.prev_self_pos) > 15.0f) {
        ResetBot(bot_idx);
    }

    // 读取自身当前血量（零 Hook 依赖检测 Flinch）
    bool my_hp_valid = false;
    float my_hp = st.prev_my_hp;
    if (IsValidUserPtr(ctx->bot_soldier)) {
        const uintptr_t my_hc = rt.SafeReadPtr64(ctx->bot_soldier + OFF_SOLDIER_HEALTH_COMP);
        if (IsValidUserPtr(my_hc)) {
            const float hp_val = rt.SafeReadF32(my_hc + OFF_HEALTH_COMP_HP);
            if (std::isfinite(hp_val) && hp_val >= 0.0f && hp_val <= 1000.0f) {
                my_hp = hp_val;
                my_hp_valid = true;
            }
        }
    }

    // P1-5 红队修补：热切 (0->1) 或非交火重入首帧初始化 out_yaw/out_pitch 与 prev_my_hp
    const bool is_reentry = !st.active_takeover;
    if (is_reentry) {
        st.out_yaw           = std::isfinite(ctx->cur_yaw) ? Wrap2Pi(ctx->cur_yaw) : 0.0f;
        st.out_pitch         = std::isfinite(ctx->cur_pitch) ? ClampF(ctx->cur_pitch, -1.40f, 1.40f) : 0.0f;
        st.has_out_angles    = true;
        st.flinch_yaw        = 0.0f;
        st.flinch_pitch      = 0.0f;
        st.recoil_pitch_comp = 0.0f;
        st.prev_clip         = ctx->clip;
        st.has_prev_self_pos = false;
        st.self_speed        = 0.0f;
        if (my_hp_valid) {
            st.prev_my_hp     = my_hp;
            st.has_prev_my_hp = true;
        } else {
            st.has_prev_my_hp = false;
        }
        st.active_takeover = true;
    }

    // 更新自身速度 (上限 8.0 m/s)
    if (IsFiniteVec3(bot_pos)) {
        if (st.has_prev_self_pos) {
            const float spd = Dist2D(bot_pos, st.prev_self_pos) / dt;
            if (std::isfinite(spd) && spd <= 15.0f) {
                const float clamped = ClampF(spd, 0.0f, 8.0f);
                st.self_speed += (clamped - st.self_speed) * (1.0f - std::exp(-dt / 0.10f));
            }
        } else {
            st.self_speed = 0.0f;
        }
        st.prev_self_pos     = bot_pos;
        st.has_prev_self_pos = true;
    }

    // 受击 Flinch 检测（非重入首帧且掉血 > 1.0）
    if (!is_reentry && my_hp_valid) {
        if (st.has_prev_my_hp && my_hp < st.prev_my_hp - 1.0f) {
            st.flinch_yaw = ClampF(st.flinch_yaw + UniformRange(st.rng_state, -1.0f, 1.0f) * 0.010f, -0.020f, 0.020f);
            st.flinch_pitch = ClampF(st.flinch_pitch + UniformRange(st.rng_state, 0.3f, 1.0f) * 0.010f, -0.020f, 0.020f);
        }
        st.prev_my_hp     = my_hp;
        st.has_prev_my_hp = true;
    }
    const float flinch_decay = std::exp(-dt / 0.20f);
    st.flinch_yaw   *= flinch_decay;
    st.flinch_pitch *= flinch_decay;

    // ------------------------------------------------------------------------
    // 武器分类与 4 跳实时弹道读取（P1-2: 仅 active_weapon 变化时重读槽位与 10xSEH 弹道）
    // v0.4 补强：Hook E [rbp+0x08] 约 87% 为 0/非武器指针，缺失时通过 ReadBotActiveWeaponPtr 补读真实 CSW*
    // ------------------------------------------------------------------------
    if (!IsValidUserPtr(ctx->active_weapon)) {
        const uintptr_t cur_csw = rt.ReadBotActiveWeaponPtr(bot_idx);
        if (IsValidUserPtr(cur_csw)) {
            ctx->active_weapon = cur_csw;
        }
    }
    const bool ptr_changed = (ctx->active_weapon != st.cached_weapon_ptr);
    int32_t active_slot = st.cached_active_slot;
    if (ptr_changed || !st.cached_slot_valid || ctx->active_weapon == 0ULL) {
        const int32_t detected_slot = rt.ReadActiveWeaponSlotIndex(bot_idx);
        active_slot = (detected_slot >= 0) ? detected_slot : 0;
        st.cached_slot_valid = (ctx->active_weapon != 0ULL);
    }
    const bool weapon_changed = ptr_changed || (active_slot != st.cached_active_slot);
    if (weapon_changed || st.observed_max_clip == 0) {
        if (weapon_changed) {
            st.cached_weapon_ptr       = ctx->active_weapon;
            st.cached_active_slot      = active_slot;
            st.cached_ballistics_valid = false;
            st.observed_max_clip       = (ctx->clip > 0) ? ctx->clip : 0;
            // 问题 10: 切枪瞬间清空 prev_clip 与点射/连发/压枪残留状态，防跨枪误计数
            st.prev_clip               = ctx->clip;
            st.burst_shots_fired       = 0;
            st.burst_fire_sec          = 0.0f;
            st.in_burst_pause          = false;
            st.burst_pause_elapsed     = 0.0f;
            st.recoil_pitch_comp       = 0.0f;
        }
        if (ctx->clip > st.observed_max_clip) {
            st.observed_max_clip = ctx->clip;
        }
        st.cached_weapon_kind = ClassifyWeapon(bot_idx, active_slot, st.observed_max_clip, rt);
    } else if (ctx->clip > st.observed_max_clip) {
        st.observed_max_clip  = ctx->clip;
        // v0.4 返工: 残弹切回主武器换满弹匣后同步重算武器类型，杜绝 SMG 被永久锁死为 Shotgun！
        st.cached_weapon_kind = ClassifyWeapon(bot_idx, active_slot, st.observed_max_clip, rt);
    }
    const WeaponKind kind = st.cached_weapon_kind;

    ActiveWeaponBallistics ballistics{};
    if (st.cached_ballistics_valid) {
        ballistics = st.cached_ballistics;
    } else {
        ballistics = ReadActiveWeaponBallistics(ctx->active_weapon, rt);
        if (!ballistics.from_engine) {
            const uintptr_t cur_csw = rt.ReadBotActiveWeaponPtr(bot_idx);
            if (IsValidUserPtr(cur_csw) && cur_csw != ctx->active_weapon) {
                ballistics = ReadActiveWeaponBallistics(cur_csw, rt);
            }
        }
        if (ballistics.from_engine) {
            ++shared.combat_ballistic_reads;
            st.cached_ballistics       = ballistics;
            st.cached_ballistics_valid = true;
        } else {
            ++shared.combat_ballistic_fallbacks;
            ballistics = GetFallbackBallistics(kind);
            // 缓存兜底弹道，切枪/换槽时会自动重置，防止每帧重复空查刷屏
            st.cached_ballistics       = ballistics;
            st.cached_ballistics_valid = true;
        }
    }
    st.last_muzzle_speed = ballistics.muzzle_speed;
    st.last_gravity      = ballistics.gravity;

    // ------------------------------------------------------------------------
    // 阶段①：Bot 真实等级 (1..150) 技能解算 + 抗遮挡 3D 速度追踪 + 二次拦截方程提前量
    // ------------------------------------------------------------------------
    int32_t bot_rank = rt.ReadBotRank(bot_idx);
    if (bot_rank < BOT_RANK_MIN || bot_rank > BOT_RANK_MAX) {
        const int32_t total_bots = rt.GetBotCount();
        bot_rank = ComputePresetBotRank(shared.difficulty_preset, bot_idx, total_bots > 0 ? total_bots : 63);
    }
    st.last_rank = bot_rank;

    // Aim Batch C-1 (§3.2 #1): 彻底剥离行动模式后台 +35/-20 隐藏暗改等级，计分板真实等级 100% 决定瞄准与反应
    RankSkillProfile skill = ComputeRankSkillProfile(bot_rank);
    const int32_t tier_idx = (bot_rank <= 25) ? 0
                           : (bot_rank <= 60) ? 1
                           : (bot_rank <= 100) ? 2
                           : (bot_rank <= 139) ? 3 : 4;
    const uint8_t raw_tier_aim   = shared.tier_aim_pct[tier_idx];
    const uint8_t raw_tier_react = shared.tier_react_pct[tier_idx];
    const float tier_react_mult  = (raw_tier_react >= 25U && raw_tier_react <= 250U && raw_tier_react != 100U)
                                       ? (static_cast<float>(raw_tier_react) * 0.01f)
                                       : 1.0f;
    if (raw_tier_aim >= 25U && raw_tier_aim <= 250U && raw_tier_aim != 100U) {
        const float am = static_cast<float>(raw_tier_aim) * 0.01f;
        skill.error_scale      *= am;
        skill.sniper_sway_mrad *= am;
        skill.sniper_lead_err  *= am;
    }
    if (tier_react_mult != 1.0f) {
        skill.base_reaction_sec = ClampF(skill.base_reaction_sec * tier_react_mult, 0.06f, 1.25f);
        skill.track_lag_sec     = ClampF(skill.track_lag_sec * tier_react_mult, 0.02f, 0.75f);
        skill.acq_tau_sec       = ClampF(skill.acq_tau_sec * tier_react_mult, 0.06f, 1.80f);
        skill.aim_smooth_tau    = ClampF(skill.aim_smooth_tau * tier_react_mult, 0.02f, 0.40f);
    }
    const float rk        = ClampF((skill.base_reaction_sec - 0.14f) / 0.24f, 0.0f, 1.0f);
    const float base_mrad = ResolveBaseMrad(kind, shared);
    const float s_skill   = skill.error_scale;
    const float s_scale   = std::max(base_mrad / 6.0f, 0.10f);
    const float l_track   = ClampF(skill.track_lag_sec, 0.02f, 0.75f);

    bool nan_detected = false;
    if (!std::isfinite(ctx->cur_yaw) || !std::isfinite(ctx->cur_pitch)) {
        nan_detected = true;
    }

    const bool has_valid_muzzle = (ctx->origin_known != 0U && IsFiniteVec3(ctx->muzzle_pos));
    const bool has_valid_eye    = IsFiniteVec3(ctx->bot_eye_pos);
    const Vec3 fallback_origin  = has_valid_eye
                                      ? ctx->bot_eye_pos
                                      : (has_valid_muzzle ? ctx->muzzle_pos : Vec3{});

    // Smoke Batch 2 (§8.1 对称出烟惩罚): 从浓烟遮断 (Occluded) 首次回到可见/剪影态时，禁止走快速复瞄捷径，强制重触发视觉捕获
    bool smoke_emerged_this_frame = false;
    if (st.was_smoke_occluded && !smoke_occluded && !in_grace) {
        smoke_emerged_this_frame = true;
        st.was_smoke_occluded    = false;
        st.smoke_occluded_sec    = 0.0f;
        st.acquire_pending       = true;
        st.reaction_elapsed      = 0.0f;
        st.reaction_ready        = false;
    }

    const bool hot_alert = !smoke_emerged_this_frame &&
                           (st.last_hot_combat_tick != 0ULL && now_tick >= st.last_hot_combat_tick &&
                            (now_tick - st.last_hot_combat_tick) <= 90ULL);
    // S3-0: 记录上一帧目标玩家，识别短时微遮挡超 0.25s 宽限期后的同目标快速复瞄（出烟现身帧禁用该捷径）
    const uintptr_t prev_hot_target_player = st.last_target_player;
    const bool same_recent_target =
        !smoke_emerged_this_frame &&
        (target_player != 0ULL && target_player == prev_hot_target_player &&
         st.last_hot_combat_tick != 0ULL && now_tick >= st.last_hot_combat_tick &&
         (now_tick - st.last_hot_combat_tick) <= 75ULL);
    const float prev_ads_hold = st.ads_hold_sec;
    bool switched_target_this_frame = false;
    bool hot_combat_transfer = false;
    Vec3 aim_target_pos{};
    if (!in_grace) {
        if (!IsFiniteVec3(ctx->target_real_pos)) {
            nan_detected = true;
            aim_target_pos = fallback_origin;
        } else if (smoke_occluded) {
            // Smoke Batch 2 (§4.2 Occluded): 硬切断实时 target_real_pos 与 OFF_CS_BONE_AIM_POS，严禁透烟跟枪！
            const bool switched_target =
                (!st.has_prev_target_pos) ||
                (target_soldier != 0ULL && st.last_target_soldier != 0ULL && target_soldier != st.last_target_soldier);
            if (switched_target) {
                switched_target_this_frame = true;
                st.had_unsmoked_engagement = false;
                st.last_unsmoked_spotted   = false;
                st.smoke_occluded_sec      = 0.0f;
                st.acquire_pending         = true;
                st.lost_sight_sec          = 0.0f;
                st.reaction_elapsed        = 0.0f;
                st.reaction_ready          = false;
                st.burst_shots_fired       = 0;
                st.burst_fire_sec          = 0.0f;
                st.in_burst_pause          = false;
                st.burst_pause_elapsed     = 0.0f;
                st.has_ray_cache           = false;
                st.shot_clear              = 1U;
                st.head_probe_until_tick   = 0ULL;
                st.head_probe_target       = 0ULL;
                st.last_target_soldier     = target_soldier;
                st.last_target_player      = target_player;
                st.last_target_health      = ctx->target_health_comp;
                st.prev_target_pos         = Vec3{};
                st.has_prev_target_pos     = true;
                st.engage_same_target_sec  = 0.0f;
                st.target_hp_at_duel_start = -1.0f;
                st.contact_sec             = 0.0f;
            } else {
                if (target_soldier != 0ULL) st.last_target_soldier = target_soldier;
                if (target_player != 0ULL)  st.last_target_player  = target_player;
                if (ctx->target_health_comp != 0ULL) st.last_target_health = ctx->target_health_comp;
            }
            st.v_real                 = Vec3{};
            st.v_seen                 = Vec3{};
            st.vel_sample_cnt         = 0U;
            st.time_since_prev_sample = 0.0f;
            if (st.had_unsmoked_engagement && IsFiniteVec3(st.last_unsmoked_aim_pos)) {
                aim_target_pos = st.last_unsmoked_aim_pos;
            } else {
                const float hold_dist = (std::isfinite(ctx->dist) && ctx->dist > 1.0f) ? ctx->dist : 15.0f;
                const Vec3 anchor_org = has_valid_eye
                                            ? ctx->bot_eye_pos
                                            : (IsFiniteVec3(bot_pos) ? Vec3{bot_pos.x, bot_pos.y + 1.45f, bot_pos.z} : fallback_origin);
                aim_target_pos = Vec3{
                    anchor_org.x - std::sin(st.out_yaw) * hold_dist,
                    anchor_org.y,
                    anchor_org.z + std::cos(st.out_yaw) * hold_dist
                };
            }
            st.last_aim_target_pos = aim_target_pos;
            st.contact_sec = std::min(st.contact_sec + dt, 30.0f);
            if (r14_valid) {
                *reinterpret_cast<float*>(r14 + OFF_CS_CONTACT_SEC) = st.contact_sec;
            }
        } else {
            const bool switched_target =
                (!st.has_prev_target_pos) ||
                (target_soldier != 0ULL && st.last_target_soldier != 0ULL && target_soldier != st.last_target_soldier);

            if (switched_target) {
                switched_target_this_frame = true;
                // v0.4 CQB: 3s 热交火警觉态或连续交火 >=0.35s 换靶，仅在 Zone 0 正前向内参与快速衔接
                hot_combat_transfer       = (!is_reentry && st.contact_sec >= 0.35f) || hot_alert;
                st.had_unsmoked_engagement = false;
                st.last_unsmoked_spotted   = false;
                st.smoke_occluded_sec      = 0.0f;
                st.v_real                 = Vec3{};
                st.v_seen                 = Vec3{};
                st.vel_sample_cnt         = 0U;
                st.acquire_pending        = true;
                st.lost_sight_sec         = 0.0f;
                st.reaction_elapsed       = 0.0f;
                st.reaction_ready         = false;
                st.burst_shots_fired      = 0;
                st.burst_fire_sec         = 0.0f;
                st.in_burst_pause         = false;
                st.burst_pause_elapsed    = 0.0f;
                st.has_ray_cache          = false;
                st.shot_clear             = 1U;
                st.head_probe_until_tick  = 0ULL;
                st.head_probe_target      = 0ULL;
                st.last_target_soldier    = target_soldier;
                st.last_target_player     = target_player;
                st.last_target_health     = ctx->target_health_comp;
                st.prev_target_pos        = ctx->target_real_pos;
                st.has_prev_target_pos    = true;
                st.time_since_prev_sample = 0.0f;
                st.engage_same_target_sec  = 0.0f;
                st.target_hp_at_duel_start = -1.0f;
                st.contact_sec             = 0.0f;
            } else if (smoke_emerged_this_frame) {
                st.prev_target_pos        = ctx->target_real_pos;
                st.time_since_prev_sample = 0.0f;
                st.vel_sample_cnt         = 0U;
                st.v_real                 = Vec3{};
                st.v_seen                 = Vec3{};
                if (target_soldier != 0ULL) st.last_target_soldier = target_soldier;
                if (target_player != 0ULL)  st.last_target_player  = target_player;
                if (ctx->target_health_comp != 0ULL) st.last_target_health = ctx->target_health_comp;
            } else {
                const float dt_sample = st.time_since_prev_sample + dt;
                if (dt_sample > 1e-3f && dt_sample <= (vel_grace_sec + 0.05f)) {
                    const Vec3 v_raw{
                        (ctx->target_real_pos.x - st.prev_target_pos.x) / dt_sample,
                        (ctx->target_real_pos.y - st.prev_target_pos.y) / dt_sample,
                        (ctx->target_real_pos.z - st.prev_target_pos.z) / dt_sample
                    };
                    const float raw_spd = Len3D(v_raw);
                    if (std::isfinite(raw_spd) && raw_spd <= 18.0f) {
                        if (st.vel_sample_cnt == 0U) {
                            st.v_real = v_raw;
                        } else {
                            const float alpha_raw = 1.0f - std::exp(-dt / 0.06f);
                            st.v_real.x += (v_raw.x - st.v_real.x) * alpha_raw;
                            st.v_real.y += (v_raw.y - st.v_real.y) * alpha_raw;
                            st.v_real.z += (v_raw.z - st.v_real.z) * alpha_raw;
                        }
                        ++st.vel_sample_cnt;
                    }
                }
                st.prev_target_pos        = ctx->target_real_pos;
                st.time_since_prev_sample = 0.0f;
                if (target_soldier != 0ULL) st.last_target_soldier = target_soldier;
                if (target_player != 0ULL)  st.last_target_player  = target_player;
                if (ctx->target_health_comp != 0ULL) st.last_target_health = ctx->target_health_comp;
            }

            const float alpha_seen = 1.0f - std::exp(-dt / l_track);
            st.v_seen.x += (st.v_real.x - st.v_seen.x) * alpha_seen;
            st.v_seen.y += (st.v_real.y - st.v_seen.y) * alpha_seen;
            st.v_seen.z += (st.v_real.z - st.v_seen.z) * alpha_seen;

            // 读取骨骼瞄准点 [r14+0x1B0..0x1B8]，有效性校验 |P_bone - P_real| < 3.0m
            // V2.1：优先压回胸口质心（feet.y + 1.25m），但保留原始骨骼点 raw_bone_pos 供矮墙探头射线回退！
            aim_target_pos = Vec3{
                ctx->target_real_pos.x,
                ctx->target_real_pos.y + 1.15f,
                ctx->target_real_pos.z
            };
            Vec3 raw_bone_pos = aim_target_pos;
            bool has_raw_bone = false;
            if (!smoke_silhouette && r14_valid) {
                const Vec3 bone{
                    rt.SafeReadF32(r14 + OFF_CS_BONE_AIM_POS + 0U),
                    rt.SafeReadF32(r14 + OFF_CS_BONE_AIM_POS + 4U),
                    rt.SafeReadF32(r14 + OFF_CS_BONE_AIM_POS + 8U)
                };
                const bool bone_nonzero = (bone.x != 0.0f || bone.y != 0.0f || bone.z != 0.0f);
                if (bone_nonzero && IsFiniteVec3(bone) && Dist3D(bone, ctx->target_real_pos) < 3.0f) {
                    raw_bone_pos = bone;
                    has_raw_bone = true;
                    aim_target_pos = bone;
                    // 若上次射线在胸口质心被矮墙遮挡 (shot_clear==0) 或仰射高处目标 (dy>=2.2m，如二楼窗台/机枪)，
                    // 或 Wave 2A (bit11) 由 Hook L 探头多点射线实证锁定/存在明显横向探头偏移 (>=0.15m)，保留原生暴露头肩骨骼点！
                    const bool doorway_peek_on = (shared.phase2_flags & kPhase2FlagDoorwayPeek) != 0U;
                    const float bone_lat_off   = std::hypot(bone.x - ctx->target_real_pos.x, bone.z - ctx->target_real_pos.z);
                    const float max_chest_y = ctx->target_real_pos.y + 1.25f;
                    // v0.4 CQB: 收紧 bone_lat_off 穿透压胸条件（仅真实被掩体挡胸 shot_clear==0 且 >=0.30m 才放行高骨骼点），
                    // 彻底杜绝平地侧身跑动绕过 max_chest_y 直锁原生 1.48m 锁骨/下巴导致支援高爆头率！
                    // Wave 2A (专题 A-补充): 非预瞄初见预热期且尚未实证胸口被挡时，屏蔽 IsPeekPointLocked 绕过 max_chest_y 直瞬瞄头部顶
                    bool suppress_peek_head_warmup =
                        (st.acq_warmup_rem > 0.25f && st.last_init_ang > 0.31f &&
                         !(st.has_ray_cache && st.shot_clear == 0U));
                    if (!suppress_peek_head_warmup && st.acquire_pending &&
                        !(st.has_ray_cache && st.shot_clear == 0U) && has_valid_eye) {
                        const float p_dx = ctx->target_real_pos.x - ctx->bot_eye_pos.x;
                        const float p_dz = ctx->target_real_pos.z - ctx->bot_eye_pos.z;
                        if (p_dx * p_dx + p_dz * p_dz > 0.01f) {
                            const float approx_yaw = Wrap2Pi(-std::atan2(p_dx, p_dz));
                            if (std::fabs(NormRad(approx_yaw - st.out_yaw)) > 0.31f) {
                                suppress_peek_head_warmup = true;
                            }
                        }
                    }
                    const bool peek_point_locked = doorway_peek_on && (
                        (bone_lat_off >= 0.30f && st.has_ray_cache && st.shot_clear == 0U) ||
                        (!suppress_peek_head_warmup &&
                         bone.y > max_chest_y &&
                         targeting != nullptr &&
                         targeting->IsPeekPointLocked(bot_idx, target_player, now_tick))
                    );
                    const bool head_probe_active = doorway_peek_on &&
                        (now_tick < st.head_probe_until_tick) &&
                        (target_soldier != 0ULL && target_soldier == st.head_probe_target);
                    // HG 窗口露头防首帧压胸: 将仰射保护门槛由 2.2m 放宽至 1.5m（覆盖低二楼/沙袋高台），平地仍压胸保 CU
                    const bool target_elevated = (ctx->target_real_pos.y - bot_pos.y) >= 1.5f;
                    if (aim_target_pos.y > max_chest_y && !target_elevated && !peek_point_locked &&
                        !head_probe_active && !(st.has_ray_cache && st.shot_clear == 0U)) {
                        aim_target_pos.y = max_chest_y;
                    }
                }
            }
            (void)raw_bone_pos;
            (void)has_raw_bone;
            st.last_aim_target_pos   = aim_target_pos;
            st.last_unsmoked_aim_pos = aim_target_pos;
            st.last_unsmoked_tick    = now_tick;
            if (st.reaction_ready) {
                st.had_unsmoked_engagement = true;
                st.last_unsmoked_spotted   = target_spotted_any;
            } else if (!st.had_unsmoked_engagement) {
                st.last_unsmoked_spotted = target_spotted_any;
            }
            st.last_hot_combat_tick = now_tick;
            st.contact_sec = std::min(st.contact_sec + dt, 30.0f);
            if (r14_valid) {
                *reinterpret_cast<float*>(r14 + OFF_CS_CONTACT_SEC) = st.contact_sec;
            }
        }
    } else if (smoke_occluded) {
        st.v_real = Vec3{};
        st.v_seen = Vec3{};
        aim_target_pos = (st.had_unsmoked_engagement && IsFiniteVec3(st.last_unsmoked_aim_pos))
                             ? st.last_unsmoked_aim_pos
                             : st.last_aim_target_pos;
    } else {
        // v2.1.3 方案A: 对真人目标严禁遮挡期穿墙外推；Bot vs Bot 保持 v2.1.2 原版追踪外推
        const float vel_decay = std::exp(-dt / 0.35f);
        st.v_real.x *= vel_decay;
        st.v_real.y *= vel_decay;
        st.v_real.z *= vel_decay;
        st.v_seen.x *= vel_decay;
        st.v_seen.y *= vel_decay;
        st.v_seen.z *= vel_decay;
        st.time_since_prev_sample += dt;
        if (!tgt_is_human) {
            st.last_aim_target_pos.x += st.v_seen.x * dt;
            st.last_aim_target_pos.y += st.v_seen.y * dt;
            st.last_aim_target_pos.z += st.v_seen.z * dt;
        }
        aim_target_pos = st.last_aim_target_pos;
    }

    // Wave 2A (专题 A-1): eye_dist <= 2.2m..4.0m 平滑切至旋转中心 bot_eye_pos，彻底根除近场枪口视差翻转与自激
    Vec3 origin = has_valid_muzzle ? ctx->muzzle_pos : ctx->bot_eye_pos;
    if (has_valid_eye && has_valid_muzzle && IsFiniteVec3(aim_target_pos)) {
        const float eye_dist = Dist3D(ctx->bot_eye_pos, aim_target_pos);
        if (std::isfinite(eye_dist) && eye_dist < 4.0f) {
            const float t_muz = ClampF((eye_dist - 2.2f) / 1.8f, 0.0f, 1.0f);
            origin.x = ctx->bot_eye_pos.x + (ctx->muzzle_pos.x - ctx->bot_eye_pos.x) * t_muz;
            origin.y = ctx->bot_eye_pos.y + (ctx->muzzle_pos.y - ctx->bot_eye_pos.y) * t_muz;
            origin.z = ctx->bot_eye_pos.z + (ctx->muzzle_pos.z - ctx->bot_eye_pos.z) * t_muz;
        }
    }
    if (!IsFiniteVec3(origin)) {
        nan_detected = true;
    }

    const Vec3 rel_pos{
        aim_target_pos.x - origin.x,
        aim_target_pos.y - origin.y,
        aim_target_pos.z - origin.z
    };
    const float dist_3d = Len3D(rel_pos);
    const float dist = (std::isfinite(dist_3d) && dist_3d > 0.05f)
                           ? dist_3d
                           : ((std::isfinite(ctx->dist) && ctx->dist > 0.05f) ? ctx->dist : 1.0f);
    if (!in_grace) {
        st.last_valid_dist = dist;
    }

    const float t_flight = SolveQuadraticInterceptTime(rel_pos, st.v_seen, ballistics.muzzle_speed);
    // V2.5: 狙击手按等级引入移动靶提前量估算偏差（还原中低等级玩狙欠提前/过提前的真实感）
    // v2.1.3 方案A: 仅对真人目标 >25m 未完成反应确认前削减提前量，Bot vs Bot 保持 v2.1.2 原版
    const float pre_react_lead_scale = (tgt_is_human && !st.reaction_ready && dist > 25.0f) ? 0.25f : 1.0f;
    const float lead_mul = ((kind == WeaponKind::Sniper) ? st.sniper_lead_bias : 1.0f) * pre_react_lead_scale;
    const Vec3 lead_offset{
        st.v_seen.x * t_flight * lead_mul,
        st.v_seen.y * t_flight * lead_mul,
        st.v_seen.z * t_flight * lead_mul
    };
    float drop_y = ComputeNetBulletDrop(dist, t_flight, ballistics.muzzle_speed, ballistics.gravity, 75.0f);
    if (kind == WeaponKind::Sniper && dist > 90.0f) {
        drop_y *= ClampF(1.0f + 0.0022f * (dist - 75.0f), 1.0f, 1.35f);
    }

    const Vec3 aim_vec{
        rel_pos.x + lead_offset.x,
        rel_pos.y + lead_offset.y + drop_y,
        rel_pos.z + lead_offset.z
    };
    const float horiz_len = std::sqrt(aim_vec.x * aim_vec.x + aim_vec.z * aim_vec.z);
    const float psi_ideal = Wrap2Pi(-std::atan2(aim_vec.x, aim_vec.z));
    const float theta_ideal = ClampF(std::atan2(aim_vec.y, std::max(horiz_len, 1e-4f)), -1.40f, 1.40f);
    if (!IsFiniteVec3(aim_vec) || !std::isfinite(psi_ideal) || !std::isfinite(theta_ideal)) {
        nan_detected = true;
    }

    // ------------------------------------------------------------------------
    // 阶段②：VU BotAimError (OU 0.30s + Acquire + Flinch)
    // ------------------------------------------------------------------------
    const float omega_tgt = ComputeTangentialAngularSpeed(rel_pos, st.v_real);
    // V2.5 + Aim Batch C-1 (§3.2 #2): 近距 f_dist 地板从 10.0m 下调至 3.5m，让 <10m 贴脸角误差随距离反比放大防硬币级锁胸
    const float f_dist    = (kind == WeaponKind::Sniper && dist > 25.0f)
                                ? 1.0f
                                : std::sqrt(25.0f / std::max(dist, 3.5f));
    // V2.4: 修复狙击手高倍镜打奔跑移动靶角速度惩罚反向偏低 Bug (静止靶 omega_tgt≈0 丝毫不受影响)
    const float moving_tgt_err = (kind == WeaponKind::Sniper)
                                     ? (0.045f * omega_tgt)
                                     : (0.020f * omega_tgt * s_scale);
    // Aim Batch C-1 (§3.2 #1 & #2): 删除 assault_cqb_focus <=22m min(s_skill, 1.35f) 新兵保送老兵 Bug，
    // 恢复 SMG/Shotgun 移动散布系数 0.11f，并按等级动态放宽稳态 sigma 上限 (0.058..0.095 rad)
    const bool lmg_bipod_active = effective_bipod && (kind == WeaponKind::LMG);
    const float eff_skill = lmg_bipod_active ? (0.45f + 0.55f * s_skill) : s_skill;
    const float move_spread_coef = (kind == WeaponKind::SMG || kind == WeaponKind::Shotgun)
                                       ? 0.11f
                                       : ((kind == WeaponKind::Sniper && dist <= 18.0f) ? 0.28f : 0.15f);
    const float steady_sigma_cap = LerpF(0.0580f, 0.0950f, rk);
    float sigma     = std::min(
        ((base_mrad * 1e-3f) * f_dist * (1.0f + move_spread_coef * st.self_speed) + moving_tgt_err) * eff_skill,
        steady_sigma_cap);
    // v2.1.1 (4D): 侦查远距高倍镜角精度收敛，防止 120-200m 稳态散布圈宽于人体肩宽
    if (kind == WeaponKind::Sniper && dist > 40.0f) {
        sigma *= ClampF(55.0f / dist, 0.45f, 1.0f);
    }
    // v0.4 CQB: 未架枪重机枪 LMG 在 <=18m 近战仓促举枪操控笨重 (+1.45x 散布)，真正把 0~18m 霸权还给突击兵
    if (kind == WeaponKind::LMG && !lmg_bipod_active && dist <= 18.0f) {
        sigma = std::min(sigma * 1.45f, std::max(steady_sigma_cap, 0.0720f));
    }
    if (lmg_bipod_active) {
        // v0.4 CQB: 架枪激光收敛仅在 >=16m 中远距生效，避免贴脸趴地 0.28x 零散布瞬融冲锋突击
        const float bipod_conv = (dist < 16.0f)
                                     ? 0.65f
                                     : ((st.burst_shots_fired >= 6) ? 0.28f
                                                                    : ((st.burst_shots_fired >= 3) ? 0.36f : 0.45f));
        sigma *= bipod_conv;
    }
    st.last_steady_sigma = sigma;

    const float drift_tau = (std::isfinite(shared.combat_drift_tau) && shared.combat_drift_tau > 0.02f)
                                ? shared.combat_drift_tau
                                : 0.25f;

    if (st.acquire_pending && !smoke_occluded) {
        st.acquire_pending = false;
        st.drift_yaw       = ClampF(Gaussian(st.rng_state), -2.5f, 2.5f);
        st.drift_pitch     = ClampF(Gaussian(st.rng_state), -2.5f, 2.5f);
        st.sniper_sway_phase = UniformRange(st.rng_state, 0.0f, 10.0f);
        st.sniper_lead_bias  = ClampF(1.0f + UniformRange(st.rng_state, -skill.sniper_lead_err, skill.sniper_lead_err), 0.55f, 1.45f);

        float f_acq = 0.08f * s_scale * s_skill * UniformRange(st.rng_state, 0.5f, 1.5f);
        if (Uniform01(st.rng_state) < 0.25f) {
            f_acq = -f_acq; // 25% 过冲概率 (VU r_Registry)
        }
        const float init_dy = NormRad(psi_ideal - st.out_yaw);
        const float init_dp = theta_ideal - st.out_pitch;
        const float abs_init_dy = std::fabs(init_dy);
        const float abs_init_dp = std::fabs(init_dp);
        const float init_ang_3d = std::sqrt(abs_init_dy * abs_init_dy + (0.75f * abs_init_dp) * (0.75f * abs_init_dp));
        st.last_init_ang = init_ang_3d;
        // Wave 2A (专题 A-补充): 大偏角换靶 (>25.8°) 必须重建立瞄准景深
        if (switched_target_this_frame && init_ang_3d > 0.45f) {
            st.ads_hold_sec = 0.0f;
        }

        st.acq_yaw   = ClampF(-init_dy * f_acq + Gaussian(st.rng_state) * sigma * 1.5f, -0.18f, 0.18f);
        st.acq_pitch = ClampF(-init_dp * f_acq + Gaussian(st.rng_state) * sigma * 1.5f, -0.18f, 0.18f);
        if (lmg_bipod_active) {
            st.acq_yaw   *= 0.50f;
            st.acq_pitch *= 0.50f;
        }

        const float zone0_lim = (dist <= 8.0f) ? 0.35f : 0.31f;
        const bool in_zone0 = (init_ang_3d <= zone0_lim);
        const bool in_zone1 = (!in_zone0 && init_ang_3d <= 0.87f);
        const bool in_zone2 = (!in_zone0 && !in_zone1 && init_ang_3d <= 1.75f);
        const float t_ads = (prev_ads_hold >= 0.10f && init_ang_3d > 0.44f)
                                ? ((init_ang_3d > 0.87f) ? 0.10f : 0.07f)
                                : 0.0f;
        const bool recent_aggro_turn = (targeting != nullptr) && targeting->ConsumeRecentAggroTurn(bot_idx, now_tick);
        const float react_jitter = (st.reaction_trait - 0.5f) * 0.03f; // ±15ms 个体微差异
        // v2.1.3 方案A: 对真人目标启用真人化视觉辨识与反应下限 (10m起步 dist_notice + 220..420ms Zone 0)；
        // Bot vs Bot 100% 维持 v2.1.2 原版黄金节奏，绝不破坏全图兵线与攻防生态！
        const float dist_notice = tgt_is_human
                                      ? (ClampF((dist - 10.0f) * 0.0035f, 0.0f, 0.30f) * tier_react_mult)
                                      : 0.0f;
        const float dist_react = ClampF(
            (dist <= 20.0f) ? (0.0015f * dist) : (0.03f + (tgt_is_human ? 0.0042f : 0.0040f) * (dist - 20.0f)),
            0.0f, tgt_is_human ? 0.42f : 0.25f);
        const float base_react_raw = ClampF(skill.base_reaction_sec + react_jitter, 0.10f, 0.50f);
        const float turn_react_raw = skill.turn_react_scale * std::log2(1.0f + init_ang_3d / 0.08f);
        const bool assault_cqb_alert = (kind == WeaponKind::SMG || kind == WeaponKind::Shotgun) && (dist <= 18.0f);

        if (in_zone0) {
            if (tgt_is_human) {
                st.notice_delay = LerpF(0.100f, 0.180f, rk) * tier_react_mult + dist_notice;
                const bool fast_acq_z0 = (dist <= 14.0f);
                const float base_z0 = base_react_raw + dist_react + turn_react_raw * (fast_acq_z0 ? 0.65f : 1.0f);
                if (same_recent_target) {
                    const bool cqb_re = (kind == WeaponKind::SMG || kind == WeaponKind::Shotgun || dist <= 18.0f);
                    const float re_floor = (cqb_re ? LerpF(0.220f, 0.320f, rk) : LerpF(0.240f, 0.350f, rk)) * tier_react_mult;
                    const float re_cap   = (cqb_re ? LerpF(0.280f, 0.380f, rk) : LerpF(0.310f, 0.420f, rk)) * tier_react_mult;
                    st.notice_delay   = LerpF(0.090f, 0.160f, rk) * tier_react_mult + dist_notice * 0.50f;
                    st.reaction_delay = std::max(ClampF(base_z0 * 0.82f, re_floor, re_cap) + dist_notice * 0.50f,
                                                 st.notice_delay + 0.100f);
                } else {
                    float tac_mult = 1.0f;
                    if (fast_acq_z0) tac_mult *= 0.88f;
                    if (hot_alert) tac_mult *= 0.86f;
                    if (lmg_bipod_active) tac_mult *= 0.88f;
                    if (assault_cqb_alert) tac_mult *= hot_alert ? 0.86f : 0.90f;
                    if (hot_combat_transfer && dist <= 20.0f) tac_mult *= 0.85f;
                    tac_mult = std::max(tac_mult, 0.68f);
                    st.reaction_delay = base_z0 * tac_mult;
                    const float z0_floor = std::max(0.12f, ((dist < 8.0f)
                                               ? LerpF(0.220f, 0.350f, rk)
                                               : LerpF(0.260f, 0.420f, rk)) * tier_react_mult);
                    st.reaction_delay = std::max(st.reaction_delay, std::max(z0_floor, st.notice_delay + 0.100f));
                }
            } else {
                // v2.1.2 原版 Bot vs Bot Zone 0
                st.notice_delay = LerpF(0.030f, 0.070f, rk);
                const bool fast_acq_z0 = (dist <= 14.0f) || (dist > 20.0f && eff_target_spotted);
                const float base_z0 = base_react_raw + dist_react + turn_react_raw * (fast_acq_z0 ? 0.65f : 1.0f);
                if (same_recent_target) {
                    const bool cqb_re = (kind == WeaponKind::SMG || kind == WeaponKind::Shotgun || dist <= 18.0f);
                    const float re_floor = cqb_re ? LerpF(0.155f, 0.240f, rk) : LerpF(0.185f, 0.285f, rk);
                    const float re_cap   = cqb_re ? LerpF(0.210f, 0.300f, rk) : LerpF(0.245f, 0.350f, rk);
                    st.notice_delay   = LerpF(0.055f, 0.110f, rk);
                    st.reaction_delay = std::max(ClampF(base_z0 * 0.72f, re_floor, re_cap), st.notice_delay + 0.080f);
                } else {
                    float tac_mult = 1.0f;
                    if (fast_acq_z0) tac_mult *= 0.85f;
                    if (hot_alert) tac_mult *= 0.86f;
                    if (lmg_bipod_active) tac_mult *= 0.88f;
                    if (assault_cqb_alert) tac_mult *= hot_alert ? 0.86f : 0.90f;
                    if (hot_combat_transfer && dist <= 20.0f) tac_mult *= 0.85f;
                    tac_mult = std::max(tac_mult, 0.62f);
                    st.reaction_delay = base_z0 * tac_mult;
                    const float z0_floor = std::max(0.08f, ((dist < 8.0f)
                                               ? LerpF(0.165f, 0.270f, rk)
                                               : LerpF(0.210f, 0.340f, rk)) * tier_react_mult);
                    st.reaction_delay = std::max(st.reaction_delay, std::max(z0_floor, st.notice_delay + 0.060f));
                }
            }
        } else if (in_zone1) {
            const float z1_frac = ClampF((init_ang_3d - 0.31f) / 0.56f, 0.0f, 1.0f);
            st.notice_delay = (tgt_is_human ? (LerpF(0.160f, 0.280f, rk) + 0.06f * z1_frac) * tier_react_mult + dist_notice + t_ads
                                            : (LerpF(0.11f, 0.21f, rk) + 0.06f * z1_frac) * tier_react_mult + t_ads);
            st.reaction_delay = base_react_raw + dist_react + turn_react_raw + t_ads;
            float z1_floor = std::max(tgt_is_human ? 0.16f : 0.12f,
                                      (tgt_is_human ? LerpF(0.32f, 0.52f, rk) : LerpF(0.27f, 0.46f, rk)) * tier_react_mult);
            if (lmg_bipod_active && init_ang_3d > 0.73f) {
                st.reaction_delay += 0.16f;
                z1_floor += 0.16f;
            }
            st.reaction_delay = std::max(st.reaction_delay, std::max(z1_floor, st.notice_delay + (tgt_is_human ? 0.100f : 0.080f)));
        } else if (in_zone2) {
            const float z2_frac = ClampF((init_ang_3d - 0.87f) / 0.88f, 0.0f, 1.0f);
            st.notice_delay = tgt_is_human
                                  ? ((LerpF(0.220f, 0.360f, rk) + 0.06f * z2_frac) * tier_react_mult + dist_notice + t_ads)
                                  : (LerpF(0.17f, 0.29f, rk) + 0.06f * z2_frac + t_ads);
            st.reaction_delay = base_react_raw + dist_react + turn_react_raw + t_ads;
            float z2_floor = tgt_is_human ? std::max(0.20f, LerpF(0.42f, 0.66f, rk) * tier_react_mult)
                                          : LerpF(0.36f, 0.60f, rk);
            if (lmg_bipod_active && init_ang_3d > 0.73f) {
                st.reaction_delay += 0.16f;
                z2_floor += 0.16f;
            }
            if (recent_aggro_turn || dist <= 4.5f) {
                st.notice_delay   *= 0.65f;
                z2_floor          *= 0.82f;
                st.reaction_delay *= 0.82f;
            }
            st.reaction_delay = std::max(st.reaction_delay, std::max(z2_floor, st.notice_delay + (tgt_is_human ? 0.100f : 0.080f)));
        } else {
            st.notice_delay = tgt_is_human
                                  ? (LerpF(0.280f, 0.440f, rk) * tier_react_mult + dist_notice)
                                  : LerpF(0.23f, 0.38f, rk);
            st.reaction_delay = base_react_raw + dist_react + turn_react_raw;
            float z3_floor = tgt_is_human ? std::max(0.24f, LerpF(0.52f, 0.80f, rk) * tier_react_mult)
                                          : LerpF(0.46f, 0.76f, rk);
            if (lmg_bipod_active && init_ang_3d > 0.73f) {
                st.reaction_delay += 0.16f;
                z3_floor += 0.16f;
            }
            if (recent_aggro_turn || dist <= 6.0f) {
                st.notice_delay   *= 0.75f;
                z3_floor          *= 0.78f;
                st.reaction_delay *= 0.78f;
            }
            st.reaction_delay = std::max(st.reaction_delay, std::max(z3_floor, st.notice_delay + (tgt_is_human ? 0.100f : 0.080f)));
        }

        // Smoke Batch 2 (§8.1 对称出烟反应下限 + §4.2 Silhouette 辨识延迟):
        // [经验参数: 出烟视觉捕获下限 0.24~0.38s，薄烟剪影附加 +0.22s; 边界失效场景: 强背光烟边可能比固定阈值更难看清]
        if (smoke_emerged_this_frame) {
            const float emerge_floor = LerpF(0.24f, 0.38f, rk);
            if (st.reaction_delay < emerge_floor) {
                st.reaction_delay = emerge_floor;
            }
        }
        if (smoke_silhouette) {
            st.reaction_delay += 0.22f;
        }

        // 阶段 2A：受击反打切目标注入拟人转身反应下限（杜绝 0ms 机器人瞬转瞬瞄头部）
        if (recent_aggro_turn) {
            const float aggro_floor = (assault_cqb_alert && hot_alert && in_zone0) ? 0.185f : 0.24f;
            if (st.reaction_delay < aggro_floor) {
                st.reaction_delay = aggro_floor;
            }
        }
        // 阶段 2A：近距霰弹枪对人类首枪保护（承接原 dinput8 shotgun_reaction_ms=300，仅对非 Bot 人类目标生效，Bot-vs-Bot 零影响）
        if (targeting != nullptr && kind == WeaponKind::Shotgun && dist <= 8.0f &&
            (shared.targeting_flags & kTargetingFlagSmoke) != 0U &&
            targeting->IsHumanTarget(target_player)) {
            if (st.reaction_delay < 0.30f) {
                st.reaction_delay = 0.30f;
            }
        }

        // Wave 2A + Aim Batch C-1 (§3.2 #3): 初见散布预热斜坡（提升 Zone 0 预热峰值 0.55..1.15；二次探头保留 45% 预热不再清零）
        const float base_warm_dur = LerpF(0.40f, 0.88f, rk);
        st.acq_warmup_rem = 1.0f;
        if (in_zone0) {
            st.acq_warmup_dur = base_warm_dur * 0.72f;
            st.acq_peak_mult  = LerpF(0.55f, 1.15f, rk);
            if (same_recent_target) {
                // [经验参数: 二次探头保留 65% 预热散布; 边界失效场景: 极近距压制时首两发散布偏散]
                st.acq_warmup_rem = 0.65f;
            }
        } else if (in_zone1) {
            st.acq_warmup_dur = base_warm_dur;
            st.acq_peak_mult  = LerpF(0.80f, 1.50f, rk);
        } else {
            st.acq_warmup_dur = base_warm_dur * 1.18f;
            st.acq_peak_mult  = LerpF(1.05f, 1.80f, rk);
        }

        st.reaction_elapsed = 0.0f;
        st.reaction_ready   = false;
    } else if (!smoke_occluded && reacquired_after_occlusion && st.reaction_ready) {
        // v2.1.3 方案A: 对真人目标 >2.5m 重露头强制 90~160ms 察觉 + 220~360ms 复瞄；Bot vs Bot 维持 v2.1.2 (>8.0m)
        if (tgt_is_human) {
            st.acq_warmup_rem = std::max(st.acq_warmup_rem, (dist <= 2.5f) ? 0.25f : 0.45f);
            st.acq_warmup_dur = std::max(st.acq_warmup_dur, LerpF(0.28f, 0.52f, rk));
            st.acq_peak_mult  = std::max(st.acq_peak_mult, LerpF(0.40f, 0.80f, rk));
            if (dist > 2.5f) {
                const bool cqb_re = (kind == WeaponKind::SMG || kind == WeaponKind::Shotgun || dist <= 16.0f);
                st.notice_delay     = LerpF(0.090f, 0.160f, rk) * tier_react_mult;
                const float re_d    = (cqb_re ? LerpF(0.220f, 0.320f, rk) : LerpF(0.250f, 0.360f, rk)) * tier_react_mult;
                st.reaction_delay   = std::max(re_d, st.notice_delay + 0.100f);
                st.reaction_elapsed = 0.0f;
                st.reaction_ready   = false;
            }
        } else {
            st.acq_warmup_rem = std::max(st.acq_warmup_rem, (dist <= 8.0f) ? 0.22f : 0.40f);
            st.acq_warmup_dur = std::max(st.acq_warmup_dur, LerpF(0.24f, 0.48f, rk));
            st.acq_peak_mult  = std::max(st.acq_peak_mult, LerpF(0.35f, 0.75f, rk));
            if (dist > 8.0f) {
                const bool cqb_re = (kind == WeaponKind::SMG || kind == WeaponKind::Shotgun || dist <= 16.0f);
                st.notice_delay     = LerpF(0.045f, 0.090f, rk);
                const float re_d    = cqb_re ? LerpF(0.150f, 0.235f, rk) : LerpF(0.180f, 0.275f, rk);
                st.reaction_delay   = std::max(re_d, st.notice_delay + 0.060f);
                st.reaction_elapsed = 0.0f;
                st.reaction_ready   = false;
            }
        }
    }

    const float ou_decay = std::exp(-dt / drift_tau);
    const float ou_noise = std::sqrt(std::max(0.0f, 1.0f - ou_decay * ou_decay));
    st.drift_yaw   = ClampF(st.drift_yaw * ou_decay + Gaussian(st.rng_state) * ou_noise, -2.5f, 2.5f);
    st.drift_pitch = ClampF(st.drift_pitch * ou_decay + Gaussian(st.rng_state) * ou_noise, -2.5f, 2.5f);

    // Wave 2A (专题 A-补充): 仅在 reaction_ready 后才收敛 acq_yaw/acq_pitch，防止反应延迟期后台偷跑归零导致零帧锁定
    if (st.reaction_ready) {
        const float acq_decay = std::exp(-dt / std::max(skill.acq_tau_sec, 0.05f));
        st.acq_yaw   *= acq_decay;
        st.acq_pitch *= acq_decay;
    }

    // V2.5: 狙击手高倍镜低频8字形呼吸晃动 (Scope Sway: 1级 5.5mrad -> 80级 3.0mrad -> 150级 0.8mrad)
    float sway_yaw   = 0.0f;
    float sway_pitch = 0.0f;
    if (kind == WeaponKind::Sniper) {
        st.sniper_sway_phase += dt;
        const float amp = skill.sniper_sway_mrad * 1e-3f;
        sway_yaw   = amp * std::sin(kTwoPi * 0.45f * st.sniper_sway_phase);
        sway_pitch = amp * 0.65f * std::sin(kTwoPi * 0.90f * st.sniper_sway_phase);
    }

    // Wave 2A + Aim Batch C-1 (§3.2 #2): 有效散布合成（预热期上限放宽至 0.1250f，稳态按等级动态回落 steady_sigma_cap 0.058..0.095f）
    const float sigma_cap = (st.acq_warmup_rem > 0.01f)
                                ? 0.1250f
                                : ((kind == WeaponKind::LMG && !effective_bipod && dist <= 18.0f)
                                       ? std::max(steady_sigma_cap, 0.0720f)
                                       : steady_sigma_cap);
    const float sigma_eff = std::min(sigma * (1.0f + st.acq_warmup_rem * st.acq_peak_mult), sigma_cap);

    // V2.4: 狙击手受击/压制抖动额外 1.8x（模拟高倍镜受压制晃动，便于前线突击/支援反压制推进）
    const float sniper_flinch_mul = (kind == WeaponKind::Sniper) ? 1.80f : 1.0f;
    float err_yaw   = st.drift_yaw * sigma_eff + st.acq_yaw + sway_yaw + st.flinch_yaw * s_scale * skill.flinch_scale * sniper_flinch_mul;
    float err_pitch = st.drift_pitch * sigma_eff * 0.70f + st.acq_pitch + sway_pitch + st.flinch_pitch * s_scale * skill.flinch_scale * sniper_flinch_mul;

    // Smoke Batch 2 (§4.2 & §6.3): 废除 14/16/18m 全自动豁免 (V5) 与 can_shoot_spotted_smoke 死代码，
    // 切换为 Clear (零改动) / Silhouette (1.35x 散布) / Occluded (冻结锚点 + 枪械分级盲压衰减 + 复位 reaction_ready)
    const bool p1_range_ext = (shared.phase1_flags & kPhase1FlagRangeExt) != 0U;
    const bool in_effective_range = (dist <= GetMaxEffectiveRange(kind, p1_range_ext, effective_bipod, bot_rank));
    const bool assault_smoke_pushing =
        (targeting != nullptr) &&
        ((shared.phase2_flags & (kPhase2FlagAssaultAggro | kPhase2FlagAssaultVanguard)) != 0U) &&
        targeting->IsAssaultSmokePushing(bot_idx, now_tick);

    float smoke_blind_tau_max = 0.0f;
    bool  in_smoke_blind_window = false;
    if (smoke_occluded) {
        st.was_smoke_occluded = true;
        st.smoke_occluded_sec += dt;
        if (st.had_unsmoked_engagement) {
            // [经验参数: 栓动/霰弹 0.0s, 步冲/副武器 0.25s, 机枪 0.45s(脚架+进烟前标红 0.75s);
            //  边界失效场景: 极窄走廊目标进烟后原地站立不动时，0.25~0.75s 冻结锚点尾弹仍可能擦中]
            switch (kind) {
                case WeaponKind::Sniper:
                case WeaponKind::Shotgun:
                    smoke_blind_tau_max = 0.0f;
                    break;
                case WeaponKind::LMG:
                    smoke_blind_tau_max = (effective_bipod && st.last_unsmoked_spotted) ? 0.75f : 0.45f;
                    break;
                case WeaponKind::SMG:
                case WeaponKind::SLR:
                case WeaponKind::Sidearm:
                default:
                    smoke_blind_tau_max = 0.25f;
                    break;
            }
        }
        in_smoke_blind_window =
            st.had_unsmoked_engagement &&
            (smoke_blind_tau_max > 0.0f) &&
            (st.smoke_occluded_sec <= smoke_blind_tau_max) &&
            !ops_smoke_push &&
            !assault_smoke_pushing;
        if (in_smoke_blind_window) {
            // [经验参数: 随失视时长线性扩大盲压角散布 4.0 deg (0.0698 rad) -> 10.5 deg (0.1833 rad); 边界失效场景: <3m 极近距大散布仍可能擦中]
            const float blind_frac = ClampF(st.smoke_occluded_sec / std::max(smoke_blind_tau_max, 0.01f), 0.0f, 1.0f);
            const float sigma_blind_add = 0.0698f + 0.1135f * blind_frac;
            const float phase_t = static_cast<float>(now_tick) * 0.37f + static_cast<float>(bot_idx) * 1.31f;
            err_yaw   += sigma_blind_add * std::sin(phase_t);
            err_pitch += (0.45f * sigma_blind_add) * std::cos(phase_t * 0.73f);
        } else {
            err_yaw   = 0.0f;
            err_pitch = 0.0f;
        }
    } else {
        st.smoke_occluded_sec = 0.0f;
        if (smoke_silhouette) {
            // [经验参数: 薄烟/近身剪影角误差乘子 1.85x; 边界失效场景: <2m 贴脸大目标轮廓占满准星时 1.85x 散布体感微弱]
            err_yaw   *= 1.85f;
            err_pitch *= 1.85f;
        }
    }

    // ------------------------------------------------------------------------
    // 阶段③：反应时间 + 俯仰压枪 + 平滑转枪 + 物理靶宽平滑后对齐门控
    // ------------------------------------------------------------------------
    if (smoke_occluded && !in_smoke_blind_window) {
        st.reaction_elapsed = 0.0f;
        st.reaction_ready   = false;
    } else if (!in_grace) {
        st.reaction_elapsed += dt;
        if (st.reaction_elapsed >= st.reaction_delay) {
            st.reaction_ready = true;
        }
    }
    if (!smoke_occluded && !in_grace && st.reaction_ready) {
        st.had_unsmoked_engagement = true;
        st.last_unsmoked_spotted   = target_spotted_any;
    }

    st.last_weapon_ptr  = ctx->active_weapon;
    st.last_weapon_kind = kind;
    st.last_target_dist = dist;

    const bool vanguard_on     = (shared.phase2_flags & kPhase2FlagAssaultVanguard) != 0U;
    const bool fast_transit_on = (shared.phase2_flags & kPhase2FlagFastTransit) != 0U;
    const bool doorway_peek_on = (shared.phase2_flags & kPhase2FlagDoorwayPeek) != 0U;

    BurstProfile bp = GetBurstProfile(kind, dist, effective_bipod, vanguard_on);
    if (kind == WeaponKind::Sniper) {
        // V2.5: 狙击拉栓后真实单发间隔按等级分档 (1级 3.20s -> 80级 2.0s -> 150级 1.35s，真正超过 1.15s 机械拉栓周期)
        bp.pause_sec = skill.sniper_pause_sec;
    }
    const float recoil_comp_gain = LerpF(0.25f, 0.62f, 1.0f - rk);
    st.last_recoil_gain = recoil_comp_gain;
    if (!is_reentry && st.prev_clip >= 0 && ctx->clip >= 0 && ctx->clip < st.prev_clip) {
        const int32_t delta_shots = std::min(st.prev_clip - ctx->clip, 5);
        st.burst_shots_fired += delta_shots;
        if (st.acq_warmup_rem > 0.0f) {
            // Aim Batch C-1 (§3.2 #3): 修复 4 发子弹 (-0.28/shot) 秒杀预热散布 Bug，改为 -0.050/shot (~16-20 发渐进收敛)
            st.acq_warmup_rem = std::max(0.0f, st.acq_warmup_rem - 0.050f * static_cast<float>(delta_shots));
        }
        if (bp.recoil_per_shot > 0.0f) {
            const float open_recoil_scale = 0.40f + 0.60f * (1.0f - rk);
            st.recoil_pitch_comp = std::max(
                st.recoil_pitch_comp - bp.recoil_per_shot * open_recoil_scale * static_cast<float>(delta_shots),
                -0.045f);
        }
    }
    st.prev_clip = ctx->clip;

    // V1.2 P0-2 + Aim Batch C-1 (§3.2 #4): 保留全等级 <=18m 40 发全力泼水习惯，按等级分层闭环压枪率 (1级 25% -> 150级 62%)
    // 实现低等级按死扳机泼水压不住枪口自然上跳，高等级稳定控枪
    float pitch_recoil_err = 0.0f;
    if (std::isfinite(ctx->cur_pitch)) {
        const float actual_above_ideal = ctx->cur_pitch - theta_ideal;
        if (actual_above_ideal > 0.002f) {
            pitch_recoil_err = -ClampF(actual_above_ideal * recoil_comp_gain, 0.0f, 0.060f);
        }
    }

    // v0.4 返工: 已移除破坏近战拉枪的 cur_yaw 反向拖拽回归 Bug；跨模块改向统一由 BrainCore Hook B 显式调 SyncOutYaw！
    const float want_yaw   = Wrap2Pi(psi_ideal + err_yaw);
    const float want_pitch = ClampF(theta_ideal + err_pitch + st.recoil_pitch_comp + pitch_recoil_err, -1.40f, 1.40f);

    const float dy     = NormRad(want_yaw - st.out_yaw);
    const float dp     = want_pitch - st.out_pitch;
    // Wave 2A (专题 A-4): Sidearm 并入 is_cqb_gun 享受近战低滞后与宽容门控
    const bool is_cqb_gun = (kind == WeaponKind::SMG || kind == WeaponKind::Shotgun || kind == WeaponKind::Sidearm);
    // Aim Batch C-1 (§3.2 #5): 回调近战低通滞后压缩 (0.60x -> 0.85x) 与转身乘数 (1.65x -> 1.25x)，消除近身磁吸锁胸感
    const float eff_smooth_tau = (is_cqb_gun && dist <= 18.0f)
                                     ? std::max(skill.aim_smooth_tau * 0.85f, 0.025f)
                                     : std::max(skill.aim_smooth_tau, 0.025f);
    const float alpha  = 1.0f - std::exp(-dt / eff_smooth_tau);
    // Wave 2A (专题 A-补充): 阶段 3A 余光察觉冻结期不转枪；阶段 3B 对 >10m 非 CQB 侧角转火取消提速恢复自然手臂转速
    // v2.1.3: 未完成反应确认 (!reaction_ready) 的抬枪拉瞄阶段限速至 0.60x（<=12m 贴脸保持 0.75x），避免机械瞬间甩枪同时不致过度拖慢仰攻
    const bool in_notice_freeze = (!in_grace) && (st.notice_delay > 0.0f) && (st.reaction_elapsed < st.notice_delay);
    const bool non_cqb_side_turn = (dist > 10.0f && !is_cqb_gun && st.last_init_ang > 0.35f);
    // v2.1.3 方案A: 仅对真人目标启用未反应前抬枪限速 (0.60x / 0.75x)，Bot vs Bot 保持 v2.1.2 原版转速
    const float pre_react_turn_scale =
        (tgt_is_human && !in_grace && !st.reaction_ready) ? ((dist <= 12.0f) ? 0.75f : 0.60f) : 1.0f;
    const float pre_react_alpha_scale =
        (tgt_is_human && !in_grace && !st.reaction_ready) ? ((dist <= 12.0f) ? 0.80f : 0.70f) : 1.0f;
    const float turn_boost = ((std::fabs(dy) > 2.10f)
                                  ? 0.85f
                                  : ((dist <= 18.0f)
                                         ? (is_cqb_gun ? 1.25f : (non_cqb_side_turn ? 1.0f : 1.18f))
                                         : (is_cqb_gun ? 1.10f : 1.0f))) * pre_react_turn_scale;
    const float eff_alpha = alpha * pre_react_alpha_scale;
    const float max_dy = skill.max_turn_rad_s * turn_boost * dt;
    const float max_dp = skill.max_turn_rad_s * turn_boost * 0.75f * dt;

    if (!in_notice_freeze) {
        st.out_yaw   = Wrap2Pi(st.out_yaw + ClampF(dy * eff_alpha, -max_dy, max_dy));
        st.out_pitch = ClampF(st.out_pitch + ClampF(dp * eff_alpha, -max_dp, max_dp), -1.40f, 1.40f);
    }

    // Aim Batch C-1 (§3.2 #4): 水平向统一对带噪目标角 want_yaw 判齐（废除绕过 err_yaw 的 psi_ideal 捷径），
    // 确保低等级朝着偏离靶心的带噪方向果断开火打出真实空枪；俯仰保留 aim_pitch_no_recoil (含 err_pitch) 防止压枪下拉自激断火 (CQB-6)
    const float rem_dy      = std::fabs(NormRad(want_yaw - st.out_yaw));
    const float aim_pitch_no_recoil = ClampF(theta_ideal + err_pitch, -1.40f, 1.40f);
    const float rem_dp      = std::min(std::fabs(want_pitch - st.out_pitch),
                                       std::fabs(aim_pitch_no_recoil - st.out_pitch));
    const float align_loose = ClampF(0.95f + 0.22f * s_skill, 1.0f, 1.45f);
    const float drift_pad   = (is_cqb_gun ? 1.45f : 1.15f) * sigma_eff;
    const float suppress_yaw_mult =
        in_bipod_suppress
            ? ((ops_is_attacker && effective_bipod && kind == WeaponKind::LMG) ? 1.85f : 1.6f)
            : ((is_cqb_gun && dist <= 18.0f) ? 1.35f : 1.0f);
    const float tol_yaw_base   = (ClampF(std::atan2(0.38f, std::max(dist, 0.65f)), 0.014f, 0.50f) * align_loose + drift_pad) * suppress_yaw_mult;
    const float tol_pitch_base = (ClampF(std::atan2(0.48f, std::max(dist, 0.65f)), 0.018f, 0.52f) * align_loose + drift_pad * 0.80f) * ((is_cqb_gun && dist <= 18.0f) ? 1.35f : 1.0f);
    const float tol_yaw     = in_smoke_blind_window ? std::max(tol_yaw_base, 0.16f) : tol_yaw_base;
    const float tol_pitch   = in_smoke_blind_window ? std::max(tol_pitch_base, 0.10f) : tol_pitch_base;
    const bool aligned      = (rem_dy <= tol_yaw) && (rem_dp <= tol_pitch);

    // ------------------------------------------------------------------------
    // 阶段④：换弹保护 + 清 sprint + 强制 ADS (+0x12) + 停跑架枪 + P0-2 导航旋转
    // ------------------------------------------------------------------------
    // 严禁清零 move_out->reload (+0x11)！
    const bool reloading = (ctx->move_out->reload != 0U) || (ctx->clip <= 0);
    // v0.4 返工: 解放霰弹近战腰射至 <=10.0m，避免近身开镜慢半拍被秒
    const bool is_shotgun_close = (kind == WeaponKind::Shotgun && dist <= 10.0f);

    // M3 P1 + V2.6 + Phase 1 (P1-E + 红队 P0-3) + Wave 2A (bit5) + Stage 2 (S2-2 effective_bipod 防抖)
    // p1_range_ext / in_effective_range / assault_smoke_pushing 已于上方烟幕分流处计算并复用
    const float slr_sweet_max = p1_range_ext ? ((bot_rank >= 80) ? 95.0f : 85.0f) : 75.0f;
    const float lmg_sweet_max = p1_range_ext
                                    ? (effective_bipod ? 92.0f : ((bot_rank >= 80) ? 78.0f : 72.0f))
                                    : 66.0f;
    (void)target_dir_hot_death_zone;
    const bool is_assault_cqb_wep = (kind == WeaponKind::Shotgun || kind == WeaponKind::SMG);
    // 手术 1: 从 assault_rush_unsafe 中彻底移除 target_dir_hot_death_zone，仅保留低血量安全条件
    const bool assault_rush_unsafe = vanguard_on && is_assault_cqb_wep &&
                                     (my_hp_valid && my_hp < 45.0f);
    // Smoke Batch 2: 借烟冲锋一路收镜满速穿烟，直至等效穿烟弦长跌破 3.5m (进入 Silhouette/Clear 贴脸交战圈)
    const bool smoke_push_advance = (assault_smoke_pushing || ops_smoke_push) && smoke_occluded;
    // v0.4 返工: 超出有效射程 (!in_effective_range) 时无论是否在热区都不再半速乌龟步发呆！
    // 安全时正常全速冲锋拉近；热区/残血超射程也放开机动（关 ADS + 全速走导航掩体路线）绝不举镜慢走挨打！
    const float smg_sweet_max = p1_range_ext ? ((bot_rank >= 80) ? 50.0f : 48.0f) : 46.0f;
    const bool over_sweet_dist =
        (kind == WeaponKind::Shotgun && dist > 32.0f) ||
        (kind == WeaponKind::SMG     && dist > smg_sweet_max) ||
        (kind == WeaponKind::SLR     && dist > slr_sweet_max) ||
        (kind == WeaponKind::LMG     && dist > lmg_sweet_max);
    const float rush_stop_dist = (vanguard_on && is_assault_cqb_wep) ? 14.0f : 16.0f;
    const bool stalemate_advancing = (!is_assault_cqb_wep) &&
                                     (now_tick < st.advance_until_tick) && (dist >= rush_stop_dist) && !assault_rush_unsafe;
    // Stage 3 修复 #2 (D-1 开阔暴露区防盲冲根治):
    // 解除 `!over_sweet_dist && stalemate_advancing` 自锁：在无烟开阔暴露大庭院 (SEM_OPEN_EXPOSED) 且敌距 >28m 时：
    //   - 仍在有效射程内 (in_effective_range，如 SMG 48..58m / 医支僵持段)：禁止 fire=0 盲冲，改为边打短点射反压制边沿 A* 掩体路线快推；
    //   - 已超绝对射程 (!in_effective_range，如霰弹 >32m / SMG >58m)：保持朝向 nav_yaw (A* 掩体绕行路径) 全速蛇形疾跑切入掩体，
    //     严禁在开阔地关掉 sprint 侧身蟹步慢走被远距机枪/狙击白嫖！
    // Stage 4A + Hotfix v3: 行动模式圈外进点与远距冲刺切近纯移动门控（0 触碰枪感参数！）
    const int32_t ops_bot_cls = (ops_push_into_zone || ops_sprint_approach) ? rt.ReadBotClass(bot_idx) : 0;
    bool ops_leapfrog_halting = false;
    if (ops_push_into_zone && !effective_bipod) {
        // 手术 2: 加上 !st.in_open_exposed 硬约束，严禁医疗/支援在开阔平地原地罚站
        const bool leapfrog_eligible = (ops_bot_cls == 1 || ops_bot_cls == 2) &&
                                       !st.in_open_exposed &&
                                       in_effective_range && !smoke_occluded &&
                                       !smoke_push_advance && (dist >= 26.0f);
        if (now_tick < st.ops_leapfrog_stop_until) {
            if (!leapfrog_eligible || reloading) {
                st.ops_leapfrog_stop_until = 0ULL;
            } else {
                ops_leapfrog_halting = true;
            }
        } else if (leapfrog_eligible && !reloading && now_tick >= st.ops_leapfrog_cd_until) {
            const uint64_t stop_ticks = (ops_bot_cls == 2) ? 60ULL : 50ULL;
            const uint64_t cd_ticks   = (ops_bot_cls == 2) ? 165ULL : 155ULL;
            st.ops_leapfrog_stop_until = now_tick + stop_ticks;
            st.ops_leapfrog_cd_until   = now_tick + cd_ticks;
            st.in_breather_move        = false;
            st.stop_cycle_elapsed      = 0.0f;
            ops_leapfrog_halting       = true;
        }
    } else {
        st.ops_leapfrog_stop_until = 0ULL;
    }
    const bool ops_push_mobile = ops_push_into_zone && (ops_bot_cls != 3) && !effective_bipod && !ops_leapfrog_halting;
    // Smoke Batch 2: 烟幕硬遮断时一路收镜满速疾跑切入点边
    const bool ops_sprint_gate = ops_sprint_approach && (ops_bot_cls != 3) && !effective_bipod &&
                                 (!reloading) && (ctx->move_active != 0U) &&
                                 ((!in_effective_range && dist > 25.0f) ||
                                  (smoke_occluded && dist > 10.0f));
    // v2.1.3: 行动撤退期仍在旧扇区的守军（[经验参数: 14m 近战自卫界线, 边界失效场景: 15-20m 窄口堵车追击时少还击1-2枪优先撤退]）
    // >14m 且底座给有效撤退路径时全速收镜撤往新扇区；<=14m 贴脸遭遇允许边退边还击
    const bool ops_retreat_sprint_gate =
        ops_retreating_def && (!reloading) && (ctx->move_active != 0U) && (dist > 14.0f);
    // GX (合入红队 P0-4): 提前计算 cap_pressure_active 供专题 E.1 与停跑压缩共享
    const bool cap_pressure_active = urgent_cap_push && ((shared.phase1_flags & kPhase1FlagCapturePressure) != 0U);
    // 手术 2 + Wave 2A (专题 E.1): 开阔暴露地冲点突击(>24m)/医疗(>30m)与非架枪支援(>38m, 72t/120t 交错短窗)收镜蛇形前压
    const bool support_open_push_win =
        (kind == WeaponKind::LMG || ops_bot_cls == 2) &&
        !effective_bipod && st.in_open_exposed && (dist > 38.0f) &&
        (ops_push_mobile || cap_pressure_active) &&
        (((now_tick + static_cast<uint64_t>(bot_idx) * 23ULL) % 120ULL) < 72ULL);
    const bool ops_open_rush = st.in_open_exposed && (!reloading) && (ctx->move_active != 0U) &&
                               ((ops_push_mobile &&
                                 ((ops_bot_cls == 0 && dist > 24.0f) ||
                                  (ops_bot_cls == 1 && dist > 30.0f))) ||
                                support_open_push_win);
    bool suppress_open_rush = false;
    if (!ops_push_mobile && !ops_sprint_gate && !ops_retreat_sprint_gate && st.in_open_exposed && dist > 28.0f && !smoke_push_advance && (over_sweet_dist || stalemate_advancing)) {
        suppress_open_rush = true;
        ++shared.open_rush_suppressed;
    }
    const bool assault_rush_close = ((dist > 10.0f) || (smoke_push_advance && dist > kSmokeHardChordM)) &&
                                    (ops_sprint_gate || ops_open_rush || ops_retreat_sprint_gate ||
                                     ((!reloading) && (ctx->move_active != 0U) &&
                                      (!suppress_open_rush || !in_effective_range) &&
                                      (over_sweet_dist || stalemate_advancing || smoke_push_advance)));

    // v0.4 CQB + Wave 2A (专题 A-2): SMG<=10m / 非架枪 LMG<=9m / 医疗 SLR<=6.5m / 侦察 Sniper<=5.5m 贴脸应急腰射；
    // 开镜区阶段 3B 并行预热 + 0.35/0.52 迟滞回差与 -2.0*dt 柔性衰减，根治单帧擦边归零死锁
    const bool is_smg_cqb_hipfire    = (kind == WeaponKind::SMG) && (dist <= 10.0f);
    const bool is_lmg_cqb_hipfire    = (kind == WeaponKind::LMG) && !effective_bipod && (dist <= 9.0f);
    const bool is_slr_cqb_hipfire    = (kind == WeaponKind::SLR) && (dist <= 6.5f);
    const bool is_sniper_cqb_hipfire = (kind == WeaponKind::Sniper) && (dist <= 5.5f);
    const float ads_yaw_gate = (st.ads_hold_sec > 0.0f)
                                   ? 0.52f
                                   : ((!in_notice_freeze && !st.reaction_ready) ? 0.35f : 0.35f);
    // 狙击手自带 0.40s req_ads_sec 与稳镜门控，豁免 far_pre_react_ads_hold；且方案A仅对真人目标生效
    const bool far_pre_react_ads_hold =
        (tgt_is_human && !in_grace && !st.reaction_ready && (kind != WeaponKind::Sniper) && dist > 25.0f &&
         st.reaction_elapsed < (st.notice_delay + 0.50f * std::max(0.0f, st.reaction_delay - st.notice_delay)));
    const bool smoke_block_ads =
        (smoke_silhouette && self_eye_in_smoke) ||
        (smoke_occluded && (!in_smoke_blind_window || st.smoke_occluded_sec > 0.25f || st.self_speed > 0.5f));
    const bool ads_aim_ready = (!in_notice_freeze) && (!far_pre_react_ads_hold) &&
                               in_effective_range && (rem_dy <= ads_yaw_gate) &&
                               (!smoke_occluded || in_smoke_blind_window);
    const bool ads_hard_block = reloading || assault_rush_close || st.gas_mask_active || (ctx->clip <= 0) ||
                                smoke_block_ads ||
                                (dist <= 3.5f) || is_shotgun_close || is_smg_cqb_hipfire ||
                                is_lmg_cqb_hipfire || is_slr_cqb_hipfire || is_sniper_cqb_hipfire;
    const bool want_ads = (!ads_hard_block) && ads_aim_ready;
    uint8_t ads_cmd = 0U;
    if (want_ads) {
        ads_cmd = 1U;
        st.ads_hold_sec += dt;
    } else {
        ads_cmd = 0U;
        if (ads_hard_block) {
            st.ads_hold_sec = 0.0f;
        } else {
            st.ads_hold_sec = std::max(0.0f, st.ads_hold_sec - 2.0f * dt);
        }
    }

    // 过门防卡死特例 (GO §4.4: 距连接器航点 < 3.0m 时不完全锁死 forward=0)
    bool near_connector_door = false;
    {
        uint64_t dummy_skips = 0ULL;
        const BotNav* nav = rt.GetBotNav(bot_idx, dummy_skips);
        if (nav != nullptr && nav->point_count > 0 && nav->point_count <= MAX_WAYPOINTS &&
            nav->cur_wp_idx >= 0 && nav->cur_wp_idx < nav->point_count &&
            nav->wp_is_connector[nav->cur_wp_idx] != 0U &&
            IsFiniteVec3(bot_pos) &&
            Dist2D(bot_pos, nav->waypoints[nav->cur_wp_idx]) < 3.0f) {
            near_connector_door = true;
        }
    }

    StopProfile sp = GetStopProfile(kind);
    if (cap_pressure_active) {
        if (kind == WeaponKind::SLR) {
            sp.max_stop_sec = 3.2f;
            sp.breather_sec = 1.6f;
        } else if (kind == WeaponKind::LMG && !st.bipod_supported) {
            sp.max_stop_sec = 3.8f;
            sp.breather_sec = 1.6f;
        }
    }
    const float cfg_settle = (std::isfinite(shared.combat_settle_sec) && shared.combat_settle_sec >= 0.0f)
                                 ? shared.combat_settle_sec : 0.20f;
    const float req_settle = (sp.base_settle_sec > 0.0f) ? (sp.base_settle_sec * (cfg_settle / 0.20f)) : 0.0f;

    float move_scale = 0.0f;
    bool settle_ready = true;

    // 议题 5 + 红队 P0-1: 拆分“高阶机动停跑节奏压缩”与“近中距完全免停跑”
    // - rank_agile_stop: 高阶非狙击非架枪进入停跑状态机并压短 max_stop_sec 30% / 延长 breather_sec 25%，保静止散布与 P1-D 架枪入口
    // - flank_mobile_exempt: 完全免停跑仅限 SMG/Shotgun/Sidearm，严格排除 Sniper/LMG/SLR
    const bool rank_agile_stop = (bot_rank >= 105) && (kind != WeaponKind::Sniper) && !effective_bipod;
    if (rank_agile_stop) {
        sp.max_stop_sec *= 0.70f;
        sp.breather_sec *= 1.25f;
    }
    const bool is_mobile_cqb_weapon =
        (kind == WeaponKind::SMG || kind == WeaponKind::Shotgun || kind == WeaponKind::Sidearm);
    const bool flank_mobile_exempt = (bot_rank >= 105) && is_mobile_cqb_weapon;

    if (reloading) {
        st.is_stopping        = false;
        st.settle_elapsed     = 0.0f;
        st.in_breather_move   = false;
        st.stop_cycle_elapsed = 0.0f;
        move_scale            = (ctx->move_active != 0U) ? (fast_transit_on ? 0.95f : 0.75f) : 0.0f;
        settle_ready          = false;
    } else if ((!flank_mobile_exempt || ops_leapfrog_halting) && !ops_push_mobile && !ops_retreating_def &&
               !(smoke_occluded && !in_smoke_blind_window) &&
               dist >= sp.stop_dist && sp.max_stop_sec > 0.0f) {
        if (!st.in_breather_move) {
            st.stop_cycle_elapsed += dt;
            if (st.stop_cycle_elapsed >= sp.max_stop_sec) {
                st.in_breather_move = true;
                st.breather_elapsed = 0.0f;
                st.settle_elapsed   = 0.0f;
            }
        } else {
            st.breather_elapsed += dt;
            if (st.breather_elapsed >= sp.breather_sec) {
                st.in_breather_move   = false;
                st.stop_cycle_elapsed = 0.0f;
            }
        }

        if (!st.in_breather_move) {
            st.is_stopping  = true;
            move_scale      = near_connector_door ? 0.45f : 0.0f;
            st.settle_elapsed += dt;
            settle_ready    = near_connector_door || (st.settle_elapsed >= req_settle);
        } else {
            st.is_stopping = false;
            // GX (红队 P0-4): 冲点兵种在喘息推进期 (>=28m) 允许全速快跑跃进，且依然严格禁射保 CU 严口径
            const bool breather_sprint = cap_pressure_active && (dist >= 28.0f);
            move_scale     = (ctx->move_active != 0U) ? (breather_sprint ? 1.0f : sp.move_scale) : 0.0f;
            // V1.2 P0-3 + S3-0：中远距 (>=22m) 或狙击手或全速跃进在喘息走位时禁射保 CU；<22m 近距 SLR/LMG 保持还击
            const bool forbid_move_fire =
                breather_sprint ||
                (kind == WeaponKind::Sniper) ||
                ((kind == WeaponKind::SLR || kind == WeaponKind::LMG) && dist >= 22.0f);
            settle_ready   = !forbid_move_fire;
        }
    } else {
        st.is_stopping        = false;
        st.in_breather_move   = false;
        st.stop_cycle_elapsed = 0.0f;
        float eff_scale = sp.move_scale;
        if (assault_rush_close) {
            eff_scale = 1.0f; // 掩体走廊/烟雾内全速拉近
        } else if (suppress_open_rush) {
            eff_scale = in_effective_range ? 0.42f : 0.96f; // 开阔庭院：射程内降速稳枪边打边推 (0.42x 防移动散布炸圈)，超射程保持疾跑斜切掩体
        } else if (kind == WeaponKind::SMG && dist >= 22.0f) {
            eff_scale = 0.46f; // 22m+ 中距 SMG 降速稳枪控制 BF1 移动散布，保 20-40m 命中率
        } else if (kind == WeaponKind::SMG && dist >= 16.0f) {
            eff_scale = 0.78f; // <=22m 近身保持高机动压迫
        } else if (flank_mobile_exempt && dist >= sp.stop_dist) {
            eff_scale = 0.50f; // 25% 侧翼小队保持缓步侧翼流动
        }
        if ((ops_push_mobile && dist <= 18.0f) || ops_retreating_def) {
            eff_scale = std::max(eff_scale, 0.85f);
        }
        move_scale            = (ctx->move_active != 0U) ? eff_scale : 0.0f;
        settle_ready          = true;
    }

    // P0-2 红队修补：根据 d = nav_yaw - out_yaw 旋转生成本地 forward / strafe
    // M3 P1 红队 P0-1：TACTICAL_ADVANCE 期间面向导航方向全速正向前冲，确保 sprint=1 100% 生效
    float out_fwd    = 0.0f;
    float out_strafe = 0.0f;
    if (assault_rush_close && ctx->move_active != 0U) {
        if (std::isfinite(ctx->nav_yaw) && std::isfinite(ctx->nav_fwd) && std::fabs(ctx->nav_fwd) > 1e-4f) {
            out_fwd    = (ctx->nav_fwd > 0.0f) ? 1.0f : -1.0f;
            out_strafe = 0.0f;
        } else {
            out_fwd    = 1.0f;
            out_strafe = 0.0f;
        }
        // 开阔暴露区超绝对射程借掩体航线推进时（如霰弹 >32m / SMG >58m 且无烟），叠加周期蛇形微闪避狙击瞬瞄头部（保持 out_fwd=0.97f 不断疾跑）
        if (st.in_open_exposed && !smoke_push_advance && out_fwd > 0.5f) {
            const float weave_sgn = (((now_tick / 32ULL + static_cast<uint64_t>(bot_idx)) & 1ULL) != 0ULL) ? 1.0f : -1.0f;
            out_fwd    = 0.97f;
            out_strafe = 0.24f * weave_sgn;
        }
    } else if (move_scale > 0.0f && ctx->move_active != 0U) {
        if (!std::isfinite(ctx->nav_yaw) || !std::isfinite(ctx->nav_fwd)) {
            nan_detected = true;
        } else if (std::fabs(ctx->nav_fwd) > 1e-4f) {
            RotateNavToLocalMove(ctx->nav_yaw, st.out_yaw, ctx->nav_fwd, move_scale, out_fwd, out_strafe);
            // 开阔暴露区超射程防盲冲态：叠加横向闪避分量，严禁沿视线直线冲枪口送头
            if (suppress_open_rush && !in_effective_range && std::fabs(out_strafe) < 0.25f) {
                const float weave_sgn = (((now_tick / 28ULL + static_cast<uint64_t>(bot_idx)) & 1ULL) != 0ULL) ? 1.0f : -1.0f;
                out_strafe = ClampF(out_strafe + 0.34f * weave_sgn, -1.0f, 1.0f);
            }
        }
    }

    // v0.4 CQB + 议题 5: <=16m 突击 CQB 横移按 bot_rank 平滑提速折返频率（高阶更灵动，低阶 <45 保持较稳站桩对射）
    if (vanguard_on && !assault_rush_close && !reloading && !st.is_stopping && !near_connector_door &&
        is_assault_cqb_wep && dist <= 16.0f && dist >= 1.0f) {
        if (bot_rank >= 45 && std::fabs(out_strafe) < 0.20f) {
            const float rk_t = ClampF(static_cast<float>(bot_rank - 45) / 105.0f, 0.0f, 1.0f);
            const uint64_t cqb_period = static_cast<uint64_t>(std::lround(34.0f - 18.0f * rk_t));
            const float cqb_amp = 0.34f + 0.14f * rk_t;
            const float cqb_sgn = (((now_tick / cqb_period + static_cast<uint64_t>(bot_idx)) & 1ULL) != 0ULL) ? 1.0f : -1.0f;
            out_strafe = cqb_amp * cqb_sgn;
        }
        if (dist > 6.5f && out_fwd < 0.35f) {
            out_fwd = 0.35f;
        } else if (dist <= 6.5f && out_fwd < 0.0f) {
            out_fwd = 0.0f;
        }
    }

    // ------------------------------------------------------------------------
    // 阶段⑤：枪口防撞墙节流射线 (0x1800BB520 + 预算防误杀) + 分兵种点射状态机
    // 支援兵真架枪 (bipod_supported) 时，强化连射压制火力（长连射 + 极短间歇，非无敌盲扫）
    if (kind == WeaponKind::LMG && st.bipod_supported) {
        if (bp.max_shots < 22) bp.max_shots = 22;
        if (bp.max_fire_sec < 2.40f) bp.max_fire_sec = 2.40f;
        if (bp.pause_sec > 0.18f) bp.pause_sec = 0.18f;
    }
    const bool ops_atk_lmg_pour = ops_is_attacker && !smoke_occluded && (kind == WeaponKind::LMG) && (effective_bipod || eff_target_spotted);
    const bool ops_atk_spotted_pour = ops_is_attacker && eff_target_spotted;
    if (ops_atk_lmg_pour) {
        bp.max_shots = std::max(bp.max_shots, effective_bipod ? 40 : 32);
        bp.max_fire_sec = std::max(bp.max_fire_sec, effective_bipod ? 4.20f : 3.20f);
        bp.pause_sec = std::min(bp.pause_sec, effective_bipod ? 0.11f : 0.15f);
    } else if (ops_atk_spotted_pour && kind != WeaponKind::LMG && kind != WeaponKind::Sniper) {
        bp.max_shots = static_cast<int32_t>(std::ceil(static_cast<float>(bp.max_shots) * 1.40f));
        bp.max_fire_sec = std::max(bp.max_fire_sec, bp.max_fire_sec * 1.35f);
        bp.pause_sec *= 0.70f;
    }
    // v0.4 CQB: 突击/支援 <=18m 近战解放全弹夹级爆发压制（受自然弹夹容量与真实腰射/后坐力散布约束）
    if ((kind == WeaponKind::SMG || kind == WeaponKind::Shotgun || kind == WeaponKind::LMG) && dist <= 18.0f) {
        bp.max_shots    = std::max(bp.max_shots, 40);
        bp.max_fire_sec = std::max(bp.max_fire_sec, 3.60f);
        bp.pause_sec    = std::min(bp.pause_sec, 0.08f);
    }
    // Aim Batch C-1 (§3.2 #5): SMG/Shotgun >=10m 开镜等待恢复至真实动画时长 0.12s（<=10m 纯腰射免等）
    const float req_ads_sec = (kind == WeaponKind::Sniper)
                                  ? 0.40f
                                  : ((kind == WeaponKind::LMG)
                                         ? 0.22f
                                         : (is_assault_cqb_wep ? 0.12f : 0.16f));
    const bool cqb_instant_ads = is_assault_cqb_wep || (kind == WeaponKind::Sidearm);
    const bool ads_ready = (ads_cmd == 0U) || (cqb_instant_ads && dist < 10.0f) || (st.ads_hold_sec >= req_ads_sec);
    // Wave 2A (专题 A-补充): 初见散布预热斜坡按 reaction_ready && (ads_ready || dist<=8m) 推进，防循环等待死锁
    if (st.acq_warmup_rem > 0.0f && st.reaction_ready && (ads_ready || dist <= 8.0f)) {
        const float warm_dur = std::max(st.acq_warmup_dur, 0.15f);
        st.acq_warmup_rem = std::max(0.0f, st.acq_warmup_rem - dt / warm_dur);
    }
    // v2.1.1 (4D): 全等级启用 sniper_steady 稳镜等待 + 初见预热门槛 + 1.80s 开镜防死锁保底阀
    const float sniper_rk = ClampF(static_cast<float>(bot_rank - 1) / 149.0f, 0.0f, 1.0f);
    const float sniper_steady_tol = (dist <= 35.0f) ? 0.012f : LerpF(0.0095f, 0.0035f, sniper_rk);
    const float max_warmup = LerpF(0.55f, 0.25f, sniper_rk);
    const bool sniper_warmup_ok = (dist <= 35.0f) || (st.acq_warmup_rem <= max_warmup);
    const bool sniper_steady_timeout = (st.ads_hold_sec >= 1.80f);
    const bool sniper_steady = (kind != WeaponKind::Sniper) || is_sniper_cqb_hipfire || sniper_steady_timeout ||
                               (sniper_warmup_ok &&
                                std::fabs(st.acq_yaw) <= sniper_steady_tol &&
                                std::fabs(st.acq_pitch) <= sniper_steady_tol);
    // Stage 2 (S2-2): 架枪断视压制必须先校验枪口前近距离 (<3.5m) 净空，严禁贴着窗台/沙袋/友军盲扫打墙！
    bool bipod_muzzle_near_clear = false;
    if (in_bipod_suppress && aligned && !nan_detected && !assault_rush_close && !reloading && ctx->clip >= 8) {
        bool near_ok = true;
        if (ctx->origin_known != 0U &&
            IsFiniteVec3(ctx->bot_eye_pos) && IsFiniteVec3(ctx->muzzle_pos) &&
            Dist3D(ctx->bot_eye_pos, ctx->muzzle_pos) >= 0.05f) {
            if (rt.IsRaycastBudgetExhausted() != 0U || rt.GetBotRaycastBudget(bot_idx) < 2U) {
                near_ok = false;
            } else {
                ++e_ray_calls_window_;
                near_ok = (rt.BotRaycastClear(bot_idx, ctx->bot_eye_pos, ctx->muzzle_pos, ctx->bot_soldier, target_soldier) != 0U);
            }
        }
        if (near_ok) {
            const float dx_m = aim_target_pos.x - origin.x;
            const float dy_m = aim_target_pos.y - origin.y;
            const float dz_m = aim_target_pos.z - origin.z;
            const float len_m = std::sqrt(dx_m * dx_m + dy_m * dy_m + dz_m * dz_m);
            if (len_m > 0.5f) {
                const float near_d = std::min(3.5f, len_m * 0.5f);
                const float inv_l  = near_d / len_m;
                const Vec3 near_pt{origin.x + dx_m * inv_l, origin.y + dy_m * inv_l, origin.z + dz_m * inv_l};
                if (rt.IsRaycastBudgetExhausted() != 0U || rt.GetBotRaycastBudget(bot_idx) < 1U) {
                    near_ok = false;
                } else {
                    ++e_ray_calls_window_;
                    near_ok = (rt.BotRaycastClear(bot_idx, origin, near_pt, ctx->bot_soldier, target_soldier) != 0U);
                }
            }
        }
        bipod_muzzle_near_clear = near_ok;
    }
    // 保留支援兵中远距离完整持续压制连射火力（严禁为了凑 CU 指标阉割压制弹链长度，仅保留上方 <3.5m 枪口贴墙防呆）
    // 支援兵真架枪压制：仅当枪口近端 <3.5m 净空（阻挡在目标掩体端而非贴脸墙体）时才允许断视压制掩体边
    const bool lmg_suppress_eligible =
        (kind == WeaponKind::LMG) &&
        (effective_bipod || (ops_atk_spotted_pour && ctx->clip >= 10));
    const bool bipod_suppress_grace =
        (in_grace && lmg_suppress_eligible &&
         ((effective_bipod && st.shot_clear != 0U) || (in_bipod_suppress && bipod_muzzle_near_clear)));
    const bool pre_fire_ready =
        (!in_grace || bipod_suppress_grace) && (!nan_detected) && (!assault_rush_close) && aligned && st.reaction_ready &&
        settle_ready && ads_ready && in_effective_range && sniper_steady &&
        (!reloading) && (ctx->clip > 0);

    if (pre_fire_ready) {
        const uint32_t ray_interval =
            (shared.combat_raycast_interval_ticks > 0U) ? shared.combat_raycast_interval_ticks : 6U;
        const bool need_ray =
            (!st.has_ray_cache) ||
            (now_tick < st.last_ray_tick) ||
            ((now_tick - st.last_ray_tick) >= static_cast<uint64_t>(ray_interval)) ||
            (target_soldier != st.last_ray_target) ||
            (IsFiniteVec3(bot_pos) && Dist3D(bot_pos, st.last_ray_pos) > 1.2f);

        if (need_ray) {
            const bool self_prone_low = effective_bipod || (IsFiniteVec3(bot_pos) && (origin.y - bot_pos.y) < 0.65f);
            const bool need_eye_muzzle =
                !self_prone_low &&
                ctx->origin_known != 0U &&
                IsFiniteVec3(ctx->bot_eye_pos) && IsFiniteVec3(ctx->muzzle_pos) &&
                Dist3D(ctx->bot_eye_pos, ctx->muzzle_pos) >= 0.05f;
            const uint32_t min_ray_budget = need_eye_muzzle ? 2U : 1U;
            if (rt.GetBotRaycastBudget(bot_idx) < min_ray_budget) {
                ++shared.combat_ray_budget_skips;
                // 防中远距离预算不足卡死陈旧 shot_clear==0：若直视可见且陈旧阻挡已超 0.6s (18t)，释放过期缓存
                if (st.has_ray_cache && st.shot_clear == 0U && !in_grace && ctx->visible != 0U &&
                    now_tick >= st.last_ray_tick && (now_tick - st.last_ray_tick) >= 18ULL) {
                    st.shot_clear    = 1U;
                    st.has_ray_cache = false;
                }
            } else {
                uint8_t clear = 1U;
                bool eye_to_muzzle_blocked = false;
                if (need_eye_muzzle) {
                    ++e_ray_calls_window_;
                    // Wave 2A (专题 A-1): 忽略 target_soldier 防止贴脸敌人胶囊体侵入枪管段触发 ray_blk 短路
                    clear = rt.BotRaycastClear(bot_idx, ctx->bot_eye_pos, ctx->muzzle_pos, ctx->bot_soldier, target_soldier);
                    if (clear == 0U) {
                        eye_to_muzzle_blocked = true;
                    }
                }
                if (eye_to_muzzle_blocked && !in_grace && ctx->visible != 0U && dist <= 2.2f &&
                    IsFiniteVec3(ctx->bot_eye_pos) && IsFiniteVec3(aim_target_pos) &&
                    rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) >= 1U) {
                    // Wave 2A (专题 A-1): <=2.2m 贴门框/贴墙受阻时补测 1 次 bot_eye_pos -> aim_target_pos
                    ++e_ray_calls_window_;
                    clear = rt.BotRaycastClear(bot_idx, ctx->bot_eye_pos, aim_target_pos, ctx->bot_soldier, target_soldier);
                } else if (clear != 0U && rt.IsRaycastBudgetExhausted() == 0U) {
                    ++e_ray_calls_window_;
                    clear = rt.BotRaycastClear(bot_idx, origin, aim_target_pos, ctx->bot_soldier, target_soldier);
                    // 图3/图4 + Stage 4 收官根治：趴地贴地射线擦地误判防呆（抬升 +0.26m 避开铁轨枕木/路缘石/小土坡；烟幕遮断期禁用实时坐标读取）
                    const bool target_prone_low = !smoke_occluded && IsFiniteVec3(ctx->target_real_pos) &&
                                                  ((aim_target_pos.y - ctx->target_real_pos.y) < 0.70f);
                    if (clear == 0U && !in_grace && !smoke_occluded && ctx->visible != 0U && (self_prone_low || target_prone_low) &&
                        rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) >= 1U) {
                        const Vec3 lift_org{origin.x, origin.y + (self_prone_low ? 0.26f : 0.0f), origin.z};
                        const Vec3 lift_tgt{aim_target_pos.x, aim_target_pos.y + (target_prone_low ? 0.26f : 0.0f), aim_target_pos.z};
                        ++e_ray_calls_window_;
                        if (rt.BotRaycastClear(bot_idx, lift_org, lift_tgt, ctx->bot_soldier, target_soldier) != 0U) {
                            clear = 1U;
                        }
                    }
                    // Wave 2A (bit11) + HG 窗口豁口实弹补测: 胸口撞窗台时向上 +0.30m，头顶擦上窗框时向下避框 -0.18m，
                    // 仍受阻则以目标真实脚心为基准依次补测窄窗 ±0.22m 与门洞侧身 ±0.38m（预算门槛放宽至 >=2U；烟幕遮断期严禁透烟探点）
                    if (clear == 0U && doorway_peek_on && !in_grace && !smoke_occluded &&
                        rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) >= 2U) {
                        bool probed_ok = false;
                        Vec3 probe_pt{};
                        if (aim_target_pos.y <= ctx->target_real_pos.y + 1.35f) {
                            const Vec3 head_probe{aim_target_pos.x, aim_target_pos.y + 0.30f, aim_target_pos.z};
                            ++e_ray_calls_window_;
                            if (rt.BotRaycastClear(bot_idx, origin, head_probe, ctx->bot_soldier, target_soldier) != 0U) {
                                probed_ok = true;
                                probe_pt  = head_probe;
                            }
                        } else {
                            const float down_y = std::max(ctx->target_real_pos.y + 1.32f, aim_target_pos.y - 0.18f);
                            const Vec3 eye_probe{aim_target_pos.x, down_y, aim_target_pos.z};
                            ++e_ray_calls_window_;
                            if (rt.BotRaycastClear(bot_idx, origin, eye_probe, ctx->bot_soldier, target_soldier) != 0U) {
                                probed_ok = true;
                                probe_pt  = eye_probe;
                            }
                        }
                        if (!probed_ok && rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) >= 2U) {
                            const float sdx = ctx->target_real_pos.x - origin.x;
                            const float sdz = ctx->target_real_pos.z - origin.z;
                            const float slen = std::sqrt(sdx * sdx + sdz * sdz);
                            if (slen > 1.0f) {
                                const float px = -sdz / slen;
                                const float pz =  sdx / slen;
                                const float side_offs[4] = {0.22f, -0.22f, 0.38f, -0.38f};
                                const float probe_y = (aim_target_pos.y > ctx->target_real_pos.y + 1.35f)
                                                          ? std::max(ctx->target_real_pos.y + 1.36f, aim_target_pos.y - 0.14f)
                                                          : (ctx->target_real_pos.y + 1.48f);
                                // CPU 优化：交替每次仅测 2 条侧探（窄窗+宽门各 1 侧），避免单帧 7 条 Havok 射线并发撞锁
                                const int phase = static_cast<int>((now_tick + static_cast<uint64_t>(bot_idx)) & 1ULL);
                                const int pick_idx[2] = {phase, 2 + phase};
                                for (int k = 0; k < 2 && rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) >= 1U; ++k) {
                                    const int s = pick_idx[k];
                                    const Vec3 side_pt{ctx->target_real_pos.x + px * side_offs[s], probe_y, ctx->target_real_pos.z + pz * side_offs[s]};
                                    ++e_ray_calls_window_;
                                    if (rt.BotRaycastClear(bot_idx, origin, side_pt, ctx->bot_soldier, target_soldier) != 0U) {
                                        probed_ok = true;
                                        probe_pt  = side_pt;
                                        break;
                                    }
                                }
                            }
                        }
                        // Wave S2-A2 (图1/图4 根治): 门框/铁栅栏/铁丝网穿缝补测（覆盖 <=25m，按目标真实姿态高度微偏 ±0.16m，严守预算！）
                        if (!probed_ok && dist <= 25.0f && ctx->visible != 0U &&
                            rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) >= 2U) {
                            const Vec3 eye_org = IsFiniteVec3(ctx->bot_eye_pos) ? ctx->bot_eye_pos : origin;
                            const float gdx = ctx->target_real_pos.x - eye_org.x;
                            const float gdz = ctx->target_real_pos.z - eye_org.z;
                            const float glen = std::sqrt(gdx * gdx + gdz * gdz);
                            if (glen > 0.5f) {
                                const float gpx = -gdz / glen;
                                const float gpz =  gdx / glen;
                                const float grate_y = ((aim_target_pos.y - ctx->target_real_pos.y) < 0.75f)
                                                          ? (aim_target_pos.y + 0.12f)
                                                          : (ctx->target_real_pos.y + 1.05f);
                                const Vec3 grate_pts[2] = {
                                    {ctx->target_real_pos.x + gpx * 0.16f, grate_y, ctx->target_real_pos.z + gpz * 0.16f},
                                    {ctx->target_real_pos.x - gpx * 0.16f, grate_y, ctx->target_real_pos.z - gpz * 0.16f}
                                };
                                for (int gk = 0; gk < 2 && rt.IsRaycastBudgetExhausted() == 0U && rt.GetBotRaycastBudget(bot_idx) >= 1U; ++gk) {
                                    ++e_ray_calls_window_;
                                    if (rt.BotRaycastClear(bot_idx, eye_org, grate_pts[gk], ctx->bot_soldier, target_soldier) != 0U) {
                                        probed_ok = true;
                                        probe_pt  = grate_pts[gk];
                                        break;
                                    }
                                }
                            }
                        }
                        if (probed_ok) {
                            clear = 1U;
                            aim_target_pos = probe_pt;
                            st.last_aim_target_pos   = probe_pt;
                            st.head_probe_until_tick = now_tick + 30ULL;
                            st.head_probe_target     = target_soldier;
                            if (r14_valid) {
                                *reinterpret_cast<Vec3*>(r14 + OFF_CS_BONE_AIM_POS) = probe_pt;
                            }
                            const float h_dx = (probe_pt.x + lead_offset.x) - origin.x;
                            const float h_dz = (probe_pt.z + lead_offset.z) - origin.z;
                            const float h_dy = (probe_pt.y + lead_offset.y + drop_y) - origin.y;
                            const float h_hl = std::max(std::sqrt(h_dx * h_dx + h_dz * h_dz), 1e-4f);
                            const float head_psi   = Wrap2Pi(std::atan2(-h_dx, h_dz));
                            const float head_theta = ClampF(std::atan2(h_dy, h_hl), -1.40f, 1.40f);
                            // Stage 2 (S2-1): 统一走平滑角速度过渡，禁止 doorway_peek 硬写 st.out_yaw 瞬移甩头
                            const float head_want_yaw   = Wrap2Pi(head_psi + err_yaw);
                            const float head_want_pitch = ClampF(head_theta + err_pitch + st.recoil_pitch_comp + pitch_recoil_err, -1.40f, 1.40f);
                            st.out_yaw   = Wrap2Pi(st.out_yaw + ClampF(NormRad(head_want_yaw - st.out_yaw), -max_dy, max_dy));
                            st.out_pitch = ClampF(st.out_pitch + ClampF(head_want_pitch - st.out_pitch, -max_dp, max_dp), -1.40f, 1.40f);
                        }
                    }
                }
                if (rt.IsRaycastBudgetExhausted() != 0U) {
                    // 预算耗尽不误判撞墙：沿用上次缓存的 shot_clear
                    ++shared.combat_ray_budget_skips;
                } else {
                    st.shot_clear      = clear;
                    st.last_ray_tick   = now_tick;
                    st.last_ray_pos    = bot_pos;
                    st.last_ray_target = target_soldier;
                    st.has_ray_cache   = true;
                }
            }
        }
        if (st.shot_clear == 0U) {
            ++shared.combat_ray_blocked;
        }
    }

    uint8_t fire_cmd = 0U;
    // Smoke Batch 2 (§4.2): Occluded 浓烟遮断且不在前置交火短促盲压窗口内时，全距离一律禁火并累加 smoke_shots_blocked
    bool smoke_forbid_fire = false;
    if (smoke_occluded && !in_smoke_blind_window) {
        smoke_forbid_fire = true;
        if (!reloading && ctx->clip > 0) {
            ++shared.smoke_shots_blocked;
        }
    }
    // Stage 2 (S2-2): 架枪持续压制窗口内仅当枪口近端 <3.5m 确认净空时才跳过远端 shot_clear==0，杜绝贴墙盲扫
    const bool can_fire = pre_fire_ready && ((st.shot_clear != 0U) || (in_bipod_suppress && bipod_muzzle_near_clear)) && (!smoke_forbid_fire);
    if (!can_fire) {
        fire_cmd = 0U;
        st.burst_shots_fired   = 0;
        st.burst_fire_sec      = 0.0f;
        st.in_burst_pause      = false;
        st.burst_pause_elapsed = 0.0f;
        st.recoil_pitch_comp  *= std::exp(-dt / 0.14f);
    } else if (st.in_burst_pause) {
        fire_cmd = 0U;
        st.burst_pause_elapsed += dt;
        st.recoil_pitch_comp   *= std::exp(-dt / 0.14f);
        if (st.burst_pause_elapsed >= bp.pause_sec) {
            st.in_burst_pause      = false;
            st.burst_pause_elapsed = 0.0f;
            st.burst_shots_fired   = 0;
            st.burst_fire_sec      = 0.0f;
        }
    } else {
        fire_cmd = 1U;
        st.burst_fire_sec += dt;
        if (st.burst_shots_fired >= bp.max_shots || st.burst_fire_sec >= bp.max_fire_sec) {
            st.in_burst_pause      = true;
            st.burst_pause_elapsed = 0.0f;
        }
        ++shared.combat_shots_allowed;
    }

#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    if (ctx->visible != 0U && fire_cmd == 0U) {
        int32_t nf_reason = 7;
        if (reloading || ctx->clip <= 0)                       nf_reason = 0;
        else if (assault_rush_close)                           nf_reason = 1;
        else if (!in_effective_range)                          nf_reason = 2;
        else if (!st.reaction_ready)                           nf_reason = 3;
        else if (!aligned)                                     nf_reason = 4;
        else if (!ads_ready || !settle_ready || !sniper_steady) nf_reason = 5;
        else if (st.shot_clear == 0U)                          nf_reason = 6;
        else                                                   nf_reason = 7; // smoke_forbid / burst_pause
        V04RecordNoFireReason(rt.ReadBotClass(bot_idx), bot_rank, dist, nf_reason);
    }
#endif

    // P1-2: 同帧目标血量仅读 1 次，在僵持破局/遮挡甩头/handoff/contact_log 4 处统一复用
    bool  has_frame_tgt_hp = false;
    float frame_tgt_hp_raw = 0.0f;
    if (IsValidUserPtr(ctx->target_health_comp)) {
        const float raw_hp = rt.SafeReadF32(ctx->target_health_comp + OFF_HEALTH_COMP_HP);
        if (std::isfinite(raw_hp)) {
            has_frame_tgt_hp = true;
            frame_tgt_hp_raw = raw_hp;
        }
    }

    // M3 P1 + GX + Wave 2A (bit5) 僵持破局计时器（突击 18..28m 1.1s 快破局；SLR/LMG 原样保底 >=22m）
    const float duel_min_dist = (vanguard_on && is_assault_cqb_wep) ? 18.0f : 22.0f;
    if (!assault_rush_close && !in_grace && can_fire && dist >= duel_min_dist) {
        const float cur_tgt_hp = (has_frame_tgt_hp && frame_tgt_hp_raw > 0.0f && frame_tgt_hp_raw <= 200.0f)
                                     ? frame_tgt_hp_raw
                                     : -1.0f;
        bool  dealt_dmg  = false;
        const float dmg_reset_thresh = (vanguard_on && is_assault_cqb_wep) ? 20.0f : 15.0f;
        if (cur_tgt_hp > 0.0f) {
            if (st.target_hp_at_duel_start < 0.0f) {
                st.target_hp_at_duel_start = cur_tgt_hp;
            } else if ((st.target_hp_at_duel_start - cur_tgt_hp) >= dmg_reset_thresh) {
                // 确实打掉血了，说明有效压制中，重置僵持计时
                st.engage_same_target_sec  = 0.0f;
                st.cap_stall_sec           = 0.0f;
                st.target_hp_at_duel_start = cur_tgt_hp;
                dealt_dmg                  = true;
            }
        }
        st.engage_same_target_sec += dt;
        float max_duel = 0.0f;
        if (is_assault_cqb_wep) {
            if (!assault_rush_unsafe) {
                max_duel = vanguard_on ? 1.1f : 2.8f;
            }
        } else if (kind == WeaponKind::SLR && dist >= 45.0f && (!p1_range_ext || dist <= 75.0f)) {
            max_duel = 4.5f;
        }
        // GX 防切靶清零冲点僵持：仅对安全血量 (>=65)、非真架枪的 CAP_CORE 冲点兵累计
        const bool safe_for_cap_push =
            cap_pressure_active && (!dealt_dmg) && (!st.bipod_supported) && (!my_hp_valid || my_hp >= 65.0f);
        bool cap_stall_triggered = false;
        if (safe_for_cap_push) {
            st.cap_stall_sec += dt;
            const float max_cap_stall = is_assault_cqb_wep ? 3.8f : 5.0f;
            if (st.cap_stall_sec >= max_cap_stall) {
                cap_stall_triggered = true;
            }
        } else if (!cap_pressure_active) {
            st.cap_stall_sec = 0.0f;
        }
        if ((max_duel > 0.0f && st.engage_same_target_sec >= max_duel) || cap_stall_triggered) {
            const uint64_t rush_dur    = (vanguard_on && is_assault_cqb_wep) ? 90ULL : 75ULL; // 突击 3.0s / 其余 2.5s
            st.advance_until_tick      = now_tick + rush_dur;
            st.engage_same_target_sec  = 0.0f;
            st.cap_stall_sec           = 0.0f;
            st.target_hp_at_duel_start = -1.0f;
        }
    } else if (assault_rush_close) {
        st.engage_same_target_sec = 0.0f;
        st.cap_stall_sec          = 0.0f;
    } else if (!cap_pressure_active) {
        st.cap_stall_sec = 0.0f;
    }

    // ------------------------------------------------------------------------
    // 阶段⑥：P0-1 全出口 std::isfinite 护栏 + 隔墙长时滑步收正（滞回 + 脏 nav_yaw 过滤） + 写回 BotMoveOut + 同步 r14
    // ------------------------------------------------------------------------
    if (st.shot_clear == 0U && fire_cmd == 0U && ctx->move_active != 0U) {
        st.blocked_move_sec = std::min(st.blocked_move_sec + dt, 5.0f);
    } else {
        // v0.4 整顿: 滞回衰减替代单帧清零，杜绝擦边 1 帧闪烁导致 blocked_nav_face 左右狂抽！
        st.blocked_move_sec = std::max(0.0f, st.blocked_move_sec - dt * 3.0f);
    }
    // T3 P0-5 + HD §1.3: 对受击高仇恨粘性目标(1.5s)或突击/近战<=18m/目标<=65HP(1.4s)放宽遮挡甩头阈值，避免闪身 0.5s 就甩头留背身
    const uintptr_t cur_tgt_pp = IsValidUserPtr(ctx->combat_state)
                                     ? rt.SafeReadPtr64(ctx->combat_state + OFF_CS_TARGET_PLAYER)
                                     : 0ULL;
    const float cur_tgt_hp_chk = (has_frame_tgt_hp && frame_tgt_hp_raw >= 0.0f && frame_tgt_hp_raw <= 200.0f)
                                     ? frame_tgt_hp_raw
                                     : 100.0f;
    const bool aggro_sticky = (targeting && targeting->IsAggroStickyTarget(bot_idx, cur_tgt_pp, now_tick));
    const bool close_or_wounded_duel =
        (st.last_weapon_kind == WeaponKind::SMG ||
         st.last_weapon_kind == WeaponKind::Shotgun ||
         st.last_weapon_kind == WeaponKind::Sidearm) ||
        (dist <= 18.0f) || (cur_tgt_hp_chk <= 65.0f);
    const float blocked_face_thresh = aggro_sticky ? 1.8f : (close_or_wounded_duel ? 1.6f : 1.1f);
    // 过滤原生 0x180170850 导航失败回写的 nav_yaw=0.0/-0.0/±PI 脏角（尤其当 nav_fwd 极小或精确落在 0/PI 时）
    const bool nav_yaw_is_dirty_sentinel =
        (!std::isfinite(ctx->nav_yaw)) ||
        (!std::isfinite(ctx->nav_fwd)) ||
        (std::fabs(ctx->nav_fwd) < 0.05f) ||
        (std::fabs(ctx->nav_yaw) <= 1e-4f) ||
        (std::fabs(std::fabs(ctx->nav_yaw) - kPi) <= 1e-4f);
    const bool nav_yaw_usable = !nav_yaw_is_dirty_sentinel;
    if (assault_rush_close || !nav_yaw_usable) {
        st.blocked_nav_face_active = false;
    } else if (!st.blocked_nav_face_active) {
        if (st.blocked_move_sec >= blocked_face_thresh) {
            st.blocked_nav_face_active = true;
        }
    } else {
        if (st.blocked_move_sec < blocked_face_thresh * 0.55f || fire_cmd != 0U) {
            st.blocked_nav_face_active = false;
        }
    }
    const bool blocked_nav_face = st.blocked_nav_face_active;
    if (blocked_nav_face) {
        st.is_stopping = false;
        ads_cmd        = 0U;
        out_fwd        = 1.0f;
        out_strafe     = 0.0f;
    }
    const bool face_nav = (assault_rush_close || blocked_nav_face ||
                           (smoke_occluded && !in_smoke_blind_window && ctx->move_active != 0U)) &&
                          nav_yaw_usable;
    // Stage 2 (S2-1): 禁止 blocked_nav_face / assault_rush_close 单帧瞬切 nav_yaw 甩头，严格限速平滑过渡
    float final_yaw   = st.out_yaw;
    float final_pitch = st.out_pitch;
    if (face_nav) {
        const float nav_dy = NormRad(Wrap2Pi(ctx->nav_yaw) - st.out_yaw);
        const float nav_step = std::min(max_dy, 0.22f);
        st.out_yaw   = Wrap2Pi(st.out_yaw + ClampF(nav_dy, -nav_step, nav_step));
        st.out_pitch = ClampF(st.out_pitch + ClampF(-st.out_pitch, -max_dp, max_dp), -1.40f, 1.40f);
        final_yaw    = st.out_yaw;
        final_pitch  = st.out_pitch;
    }
    if (nan_detected ||
        !std::isfinite(final_yaw) || !std::isfinite(final_pitch) ||
        !std::isfinite(out_fwd) || !std::isfinite(out_strafe)) {
        ++shared.combat_nan_guards;
        final_yaw    = std::isfinite(ctx->cur_yaw) ? Wrap2Pi(ctx->cur_yaw) : 0.0f;
        final_pitch  = std::isfinite(ctx->cur_pitch) ? ClampF(ctx->cur_pitch, -1.40f, 1.40f) : 0.0f;
        out_fwd      = 0.0f;
        out_strafe   = 0.0f;
        fire_cmd     = 0U;
        st.out_yaw   = final_yaw;
        st.out_pitch = final_pitch;
    }

    // 阶段 2A 烟雾投掷让位：被选中封烟的 Bot 短暂让出 3 帧 (0.10s) 开火权，解锁原生 0x18011D285 (fire==0) 门控
    if (fire_cmd != 0U && targeting && targeting->ShouldYieldFireForSmoke(bot_idx, now_tick)) {
        fire_cmd = 0U;
    }
    // Stage 2 (S2-1): 已废除开第一枪即 NotifyShotFired 清零 target_lock_until_ 的自毁逻辑

    BotMoveOut* mo = ctx->move_out;
    mo->forward = out_fwd;
    mo->strafe  = out_strafe;
    mo->yaw     = final_yaw;
    mo->pitch   = final_pitch;
    mo->fire    = fire_cmd;
    // mo->reload (+0x11) 原样保留，绝不清零！
    mo->ads     = ads_cmd;
    const bool breather_fast = cap_pressure_active && st.in_breather_move && (dist >= 28.0f);
    mo->sprint  = ((assault_rush_close || blocked_nav_face || breather_fast) && out_fwd > 0.45f) ? 1U : 0U;

    const uint8_t effective_moving = (std::fabs(out_fwd) > 0.05f || std::fabs(out_strafe) > 0.05f) ? 1U : 0U;
    if (r14_valid) {
        *reinterpret_cast<float*>(r14 + OFF_CS_ADS_TIMER)          = st.ads_hold_sec;
        *reinterpret_cast<uint8_t*>(r14 + OFF_CS_SHOT_CLEAR)       = st.shot_clear;
        *reinterpret_cast<uint8_t*>(r14 + OFF_CS_EFFECTIVE_MOVING) = effective_moving;
        *reinterpret_cast<uint8_t*>(r14 + OFF_CS_MOVE_ACTIVE_OUT)  = st.is_stopping ? 0U : 1U;
        *reinterpret_cast<uint8_t*>(r14 + OFF_CS_YAW_DIFF_VALID)   = 0U;
    }

    const float live_tgt_hp_ho = (has_frame_tgt_hp && frame_tgt_hp_raw >= 0.0f && frame_tgt_hp_raw <= 200.0f)
                                     ? frame_tgt_hp_raw
                                     : 100.0f;
    ho.last_target_health = ctx->target_health_comp;
    ho.last_target_hp     = live_tgt_hp_ho;
    ho.last_my_hp         = my_hp_valid ? my_hp : 100.0f;
    ho.last_fire_cmd       = fire_cmd;
    ho.last_ads_cmd        = ads_cmd;
    ho.last_fire_yaw       = final_yaw;
    ho.last_fire_pitch     = final_pitch;
    ho.last_out_fwd        = out_fwd;
    ho.last_out_strafe     = out_strafe;
    ho.last_out_sprint_cmd = mo->sprint;
    ho.last_fire_cmd_tick  = now_tick;

    if (assault_rush_close) {
        ho.in_active_combat   = false;
        ho.stopped_to_shoot   = false;
        ho.tactical_advancing = true;
        // HD §1.3: 保留 last_combat_tick 与 last_threat_pos（不再清零 0ULL），避免贴脸冲锋后丢失追击与防背身记忆
        ho.last_combat_tick   = now_tick;
        ho.advance_tick       = now_tick;
        if (!smoke_occluded || st.had_unsmoked_engagement) {
            ho.last_threat_pos = aim_target_pos;
        }
    } else {
        ho.in_active_combat   = !(smoke_occluded && !in_smoke_blind_window);
        ho.stopped_to_shoot   = st.is_stopping;
        ho.tactical_advancing = false;
        ho.last_combat_tick   = now_tick;
        if (!smoke_occluded || st.had_unsmoked_engagement) {
            ho.last_threat_pos = aim_target_pos;
        }
    }

    // P1-4 红队修补：仅在 visible == 1 时按 1Hz 节奏输出 combat_contact 日志（宽限期 dist==0 严禁污染）
    if (!in_grace && ctx->visible != 0U) {
        if ((now_tick % 30ULL) == static_cast<uint64_t>(bot_idx % 30) &&
            now_tick != st.last_contact_log_tick) {
            st.last_contact_log_tick = now_tick;

            uint32_t target_slot = 0U;
            if (IsValidUserPtr(target_player)) {
                target_slot = static_cast<uint32_t>(rt.SafeReadPtr64(target_player + OFF_CP_SLOT_ID) & 0xFFFFFFFFULL);
            }
            const float target_hp = has_frame_tgt_hp ? frame_tgt_hp_raw : 0.0f;
            uint32_t fresh = 0U;
            uint32_t contact_rounds = 0U;
            if (r14_valid) {
                const uint64_t seen_tick = rt.SafeReadPtr64(r14 + OFF_CS_SEEN_TICK);
                fresh = (seen_tick == now_tick) ? 1U : 0U;
                contact_rounds = static_cast<uint32_t>(rt.SafeReadPtr64(r14 + OFF_CS_CONTACT_ROUNDS) & 0xFFFFFFFFULL);
            }
            // V1.2 P1：与原生 0x1800BAF73 口径对齐（ads_cmd==0 如换弹/贴脸时不误判 ads_ready=0）
            const uint32_t log_ads_ready = (ads_cmd == 0U || st.ads_hold_sec >= 0.18f) ? 1U : 0U;

            rt.LogCombatContact(
                static_cast<uint32_t>(bot_idx),
                target_slot,
                dist,
                aligned ? 1U : 0U,
                static_cast<uint32_t>(fire_cmd),
                target_hp,
                st.reaction_ready ? 1U : 0U,
                fresh,
                log_ads_ready,
                ctx->clip,
                0U, // sight_deferred = 0
                static_cast<uint32_t>(st.shot_clear),
                static_cast<uint32_t>(ctx->origin_known),
                contact_rounds);
            ++shared.combat_contact_logs;
        }
    }

    st.last_tick = now_tick;
    return 1;
}

} // namespace bf1
