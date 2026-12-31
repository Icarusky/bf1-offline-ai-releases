#include "bot_identity.h"
#include "vu_combat.h"

#include <cstdio>
#include <cstring>
#include <cwchar>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace bf1 {

namespace {

constexpr uint64_t  BOT_PERSONA_ID_BASE        = 0x4246314400000001ULL;
constexpr uintptr_t RVA_V03_SERVER_PLAYER_VT   = 0x02B4C5C0ULL;
constexpr uint32_t  OFF_GCTX_CLIENT_PLAYER_MGR = 0x60U;
constexpr uint32_t  OFF_CP_NAME_PTR            = 0x18U;
constexpr uint32_t  OFF_CP_PERSONA_ID          = 0x38U;
constexpr uint32_t  OFF_CP_NAME_INLINE         = 0x40U;
constexpr int32_t   PRO_RANK_THRESHOLD         = 140;

// 131 个素数容量短名池（全部 3..4B 纯 ASCII，挂 [PRO] 后总长 8..9B <= 9B；gcd(7, 131)==1 保证 128 人全 PRO 局 0 重名）
constexpr const char* kProShortNames[] = {
    "Yoba", "Syla", "Kira", "Milo", "Nyx",  "Zero", "Vex",  "Aki",  "Ren",  "Kai",
    "Leo",  "Fox",  "Ace",  "Ash",  "Ray",  "Zed",  "Jinx", "Echo", "Nova", "Haku",
    "Sora", "Kuro", "Yuki", "Riku", "Lynx", "Hawk", "Wolf", "Crow", "Vane", "Kade",
    "Zane", "Cole", "Jax",  "Max",  "Rex",  "Lux",  "Pax",  "Dex",  "Hex",  "Vox",
    "Nox",  "Flux", "Apex", "Onyx", "Lyn",  "Jin",  "Shin", "Ken",  "Ryu",  "Zen",
    "Tao",  "Lin",  "Wei",  "Hao",  "Yan",  "Fei",  "Yun",  "Ming", "Chen", "Feng",
    "Long", "Shan", "Chao", "Peng", "Biao", "Qiao", "Xiao", "Zhen", "Kang", "Tang",
    "Song", "Dong", "Hong", "Rong", "Tong", "Geng", "Heng", "Meng", "Zeng", "Deng",
    "Otto", "Karl", "Hans", "Kurt", "Paul", "Emil", "Hugo", "Erik", "Lars", "Nils",
    "Sven", "Axel", "Olaf", "Ivar", "Rolf", "Gerd", "Dirk", "Falk", "Lutz", "Gotz",
    "Ivan", "Yuri", "Oleg", "Igor", "Vlad", "Alex", "Liam", "Noah", "Owen", "Evan",
    "Ryan", "Sean", "Kyle", "Luke", "Jack", "Jude", "Finn", "Reid", "Seth", "Troy",
    "Wade", "Yael", "Zeke", "Bram", "Cael", "Dion", "Ewan", "Gael", "Hugh", "Noel", "Raul"
};
constexpr size_t kProShortCount = sizeof(kProShortNames) / sizeof(kProShortNames[0]);
static_assert(kProShortCount == 131U, "kProShortNames must remain prime 131 (> MAX_BOTS=128)");

// 137 个素数容量普通玩家名池（全部 4..9B 纯 ASCII，100% 适配 BF1Bot_XX 原地 9B 堆缓冲；gcd(13, 137)==1 保证 128 人局 0 重名）
constexpr const char* kNormalNames[] = {
    "Kestrel",  "Valkyrie", "DuskFox",  "IronWolf", "Frost99",  "Maverick",
    "GhostCN",  "Shadow7",  "RaptorX",  "Cobalt",   "Banshee",  "Mirage",
    "Spartan",  "Nomad88",  "Cipher",   "Vanguard", "Reaper",   "Falcon",
    "SniperX",  "Blitz",    "Kodiak",   "Spectre",  "Havoc",    "Striker",
    "Warden",   "Tempest",  "Onyx",     "Phoenix",  "Crusader", "Ranger",
    "Outlaw",   "Viper",    "Titan",    "Zephyr",   "Jager",    "Hussar",
    "Lancer",   "Dragoon",  "Cossack",  "Trench",   "Kaiser",   "Verdun",
    "Amiens",   "Argonne",  "Sinai",    "Monte",    "FaoFort",  "Suez",
    "Ballroom", "Empire",   "Rupture",  "Soissons", "Nivelle",  "Prise",
    "Lupkow",   "Albion",   "Galicia",  "Tsar",     "Volga",    "Brusilov",
    "AchiBaba", "CapeHell", "Heligo",   "Zeebrug",  "Passch",   "Somme",
    "Caporet",  "River",    "LaoWang",  "XiaoMing", "AWei",     "DaFei",
    "ShaoNian", "ChongYa",  "MoYu",     "GuGu",     "DaLa",     "MengXin",
    "XiaoBai",  "HeLao",    "ChenGe",   "LinFeng",  "SuMu",     "YeXiu",
    "HanWen",   "HuangSh",  "YuWen",    "ZhouZe",   "WangJie",  "ZhangJ",
    "XiaoShi",  "TangRou",  "BaoRong",  "QiaoYi",   "AnWen",    "LuoJi",
    "RedBaron", "Gallipol", "Jutland",  "Marne14",  "Ypres15",  "Cambrai",
    "Vimy1917", "Tannenbg", "Isonzo",   "Piave18",  "Arras17",  "Aisne18",
    "StQuentn", "Meuse18",  "Belleau",  "Cantigny", "Chateau",  "Scarpe17",
    "StormTrp", "FieldGun", "Bayonet",  "Howitzer", "Biplane",  "Airship",
    "Dreadngt", "Ironclad", "Carbine",  "Dragoon7", "Marksman", "Sapper9",
    "Grenadr",  "Sentinel", "Pathfndr", "Watchman", "Tracker",  "RaiderX",
    "LaoZhang", "XiaoLi",   "LaoChen",  "DaPeng",   "TieZhu"
};
constexpr size_t kNormalCount = sizeof(kNormalNames) / sizeof(kNormalNames[0]);
static_assert(kNormalCount == 137U, "kNormalNames must remain prime 137 (> MAX_BOTS=128)");

constexpr size_t kMaxCustomNames = 1024U;

struct CustomNamePool {
    char     all_names[kMaxCustomNames][16]{};
    size_t   all_count      = 0U;
    uint16_t pro10_idx[kMaxCustomNames]{};
    size_t   pro10_count    = 0U;
    uint16_t pro4_idx[kMaxCustomNames]{};
    size_t   pro4_count     = 0U;
    uint32_t generation     = 0U;
    bool     test_override  = false;
    uint64_t last_probe_ms  = 0ULL;
    uint64_t last_mtime     = 0ULL;
    uint64_t last_fsize     = 0ULL;
    bool     file_loaded_ok = false;
};

static CustomNamePool g_custom_pool{};
#if defined(_WIN32)
static SRWLOCK g_custom_pool_lock = SRWLOCK_INIT;
#endif

static char AsciiLowerLocal(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

static bool EqualsAsciiCILocal(const char* a, const char* b) noexcept {
    if (a == nullptr || b == nullptr) return false;
    while (*a != '\0' && *b != '\0') {
        if (AsciiLowerLocal(*a) != AsciiLowerLocal(*b)) return false;
        ++a;
        ++b;
    }
    return (*a == '\0' && *b == '\0');
}

static bool StartsWithProTagCI(const char* s) noexcept {
    if (s == nullptr) return false;
    return s[0] == '[' &&
           AsciiLowerLocal(s[1]) == 'p' &&
           AsciiLowerLocal(s[2]) == 'r' &&
           AsciiLowerLocal(s[3]) == 'o' &&
           s[4] == ']';
}

static uint32_t GcdU32(uint32_t a, uint32_t b) noexcept {
    while (b != 0U) {
        const uint32_t t = a % b;
        a = b;
        b = t;
    }
    return a;
}

static uint32_t FindCoprimeStep(size_t count, uint32_t preferred) noexcept {
    if (count <= 1U) return 1U;
    const uint32_t n = static_cast<uint32_t>(count);
    uint32_t step = (preferred % n);
    if (step == 0U) step = 1U;
    for (uint32_t tries = 0U; tries < n; ++tries) {
        if (GcdU32(step, n) == 1U) return step;
        ++step;
        if (step >= n) step = 1U;
    }
    return 1U;
}

static void ParseCustomNamesTextLocked(const char* text, size_t len) noexcept {
    g_custom_pool.all_count   = 0U;
    g_custom_pool.pro10_count = 0U;
    g_custom_pool.pro4_count  = 0U;
    if (text == nullptr || len == 0U) {
        ++g_custom_pool.generation;
        return;
    }
    size_t pos = 0U;
    if (len >= 3U &&
        static_cast<unsigned char>(text[0]) == 0xEFU &&
        static_cast<unsigned char>(text[1]) == 0xBBU &&
        static_cast<unsigned char>(text[2]) == 0xBFU) {
        pos = 3U;
    }

    while (pos < len && g_custom_pool.all_count < kMaxCustomNames) {
        size_t line_end = pos;
        while (line_end < len && text[line_end] != '\n' && text[line_end] != '\r') {
            ++line_end;
        }
        size_t s = pos;
        size_t e = line_end;
        while (s < e && (text[s] == ' ' || text[s] == '\t')) ++s;
        while (e > s && (text[e - 1U] == ' ' || text[e - 1U] == '\t')) --e;

        if (s < e && text[s] != '#') {
            char buf[16]{};
            size_t blen = 0U;
            for (size_t k = s; k < e && blen < 15U; ++k) {
                const unsigned char ch = static_cast<unsigned char>(text[k]);
                if (ch >= 0x20U && ch <= 0x7EU) {
                    buf[blen++] = static_cast<char>(ch);
                }
            }
            while (blen > 0U && buf[blen - 1U] == ' ') --blen;
            size_t lead = 0U;
            while (lead < blen && buf[lead] == ' ') ++lead;
            if (lead > 0U && lead < blen) {
                const size_t nlen = blen - lead;
                std::memmove(buf, buf + lead, nlen);
                blen = nlen;
            } else if (lead >= blen) {
                blen = 0U;
            }
            buf[blen] = '\0';

            if (blen >= 2U) {
                bool dup = false;
                for (size_t j = 0U; j < g_custom_pool.all_count; ++j) {
                    if (EqualsAsciiCILocal(g_custom_pool.all_names[j], buf)) {
                        dup = true;
                        break;
                    }
                }
                if (!dup) {
                    const size_t idx = g_custom_pool.all_count++;
                    std::memcpy(g_custom_pool.all_names[idx], buf, blen + 1U);
                    if (!StartsWithProTagCI(buf)) {
                        if (blen <= 10U && g_custom_pool.pro10_count < kMaxCustomNames) {
                            g_custom_pool.pro10_idx[g_custom_pool.pro10_count++] = static_cast<uint16_t>(idx);
                        }
                        if (blen <= 4U && g_custom_pool.pro4_count < kMaxCustomNames) {
                            g_custom_pool.pro4_idx[g_custom_pool.pro4_count++] = static_cast<uint16_t>(idx);
                        }
                    }
                }
            }
        }

        pos = line_end;
        while (pos < len && (text[pos] == '\n' || text[pos] == '\r')) {
            ++pos;
        }
    }
    ++g_custom_pool.generation;
}

#if defined(_WIN32)
static bool ResolveCustomNamesFilePathW(wchar_t* out_path, size_t out_cap) noexcept {
    if (out_path == nullptr || out_cap < 32U) return false;
    HMODULE hmod = nullptr;
    if (!GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&ResolveCustomNamesFilePathW),
            &hmod) || hmod == nullptr) {
        return false;
    }
    wchar_t mod_path[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(hmod, mod_path, MAX_PATH);
    if (n == 0U || n >= MAX_PATH) return false;

    // Strip filename -> <dll_dir>
    wchar_t* last_sep = nullptr;
    for (DWORD i = 0U; i < n; ++i) {
        if (mod_path[i] == L'\\' || mod_path[i] == L'/') last_sep = &mod_path[i];
    }
    if (last_sep == nullptr) return false;
    *last_sep = L'\0';

    static const wchar_t* kRelCandidates[3] = {
        L"\\..\\..\\data\\bot_names.txt",
        L"\\..\\data\\bot_names.txt",
        L"\\data\\bot_names.txt",
    };
    for (int c = 0; c < 3; ++c) {
        wchar_t cand[MAX_PATH]{};
        const int written = std::swprintf(cand, MAX_PATH, L"%ls%ls", mod_path, kRelCandidates[c]);
        if (written <= 0 || static_cast<size_t>(written) >= out_cap) continue;
        const DWORD attrs = GetFileAttributesW(cand);
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0U) {
            std::memcpy(out_path, cand, (static_cast<size_t>(written) + 1U) * sizeof(wchar_t));
            return true;
        }
    }
    return false;
}
#endif

static void MaybeReloadCustomNamesFromDisk() noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    const uint64_t now_ms = GetTickCount64();
    AcquireSRWLockShared(&g_custom_pool_lock);
    const bool skip = g_custom_pool.test_override ||
                      (g_custom_pool.last_probe_ms != 0ULL &&
                       now_ms >= g_custom_pool.last_probe_ms &&
                       (now_ms - g_custom_pool.last_probe_ms) < 2000ULL);
    ReleaseSRWLockShared(&g_custom_pool_lock);
    if (skip) return;

    AcquireSRWLockExclusive(&g_custom_pool_lock);
    const uint64_t now_ms2 = GetTickCount64();
    if (g_custom_pool.test_override ||
        (g_custom_pool.last_probe_ms != 0ULL &&
         now_ms2 >= g_custom_pool.last_probe_ms &&
         (now_ms2 - g_custom_pool.last_probe_ms) < 2000ULL)) {
        ReleaseSRWLockExclusive(&g_custom_pool_lock);
        return;
    }
    g_custom_pool.last_probe_ms = now_ms2;

    wchar_t file_path[MAX_PATH]{};
    if (!ResolveCustomNamesFilePathW(file_path, MAX_PATH)) {
        if (g_custom_pool.file_loaded_ok) {
            g_custom_pool.file_loaded_ok = false;
            g_custom_pool.last_mtime     = 0ULL;
            g_custom_pool.last_fsize     = 0ULL;
            ParseCustomNamesTextLocked(nullptr, 0U);
        }
        ReleaseSRWLockExclusive(&g_custom_pool_lock);
        return;
    }

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(file_path, GetFileExInfoStandard, &fad)) {
        ReleaseSRWLockExclusive(&g_custom_pool_lock);
        return;
    }
    const uint64_t mtime = (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) |
                           static_cast<uint64_t>(fad.ftLastWriteTime.dwLowDateTime);
    const uint64_t fsize = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) |
                           static_cast<uint64_t>(fad.nFileSizeLow);
    if (g_custom_pool.file_loaded_ok &&
        mtime == g_custom_pool.last_mtime &&
        fsize == g_custom_pool.last_fsize) {
        ReleaseSRWLockExclusive(&g_custom_pool_lock);
        return;
    }

    HANDLE hf = CreateFileW(file_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf != INVALID_HANDLE_VALUE) {
        static char s_raw_buf[262144]{};
        DWORD total_read = 0U;
        while (total_read < sizeof(s_raw_buf) - 1U) {
            DWORD chunk = 0U;
            if (!ReadFile(hf, s_raw_buf + total_read,
                          static_cast<DWORD>(sizeof(s_raw_buf) - 1U - total_read), &chunk, nullptr) ||
                chunk == 0U) {
                break;
            }
            total_read += chunk;
        }
        CloseHandle(hf);
        s_raw_buf[total_read]        = '\0';
        g_custom_pool.last_mtime     = mtime;
        g_custom_pool.last_fsize     = fsize;
        g_custom_pool.file_loaded_ok = true;
        ParseCustomNamesTextLocked(s_raw_buf, static_cast<size_t>(total_read));
    }
    ReleaseSRWLockExclusive(&g_custom_pool_lock);
#endif
}

static uint32_t GetCustomPoolGeneration() noexcept {
#if defined(_WIN32)
    AcquireSRWLockShared(&g_custom_pool_lock);
    const uint32_t g = g_custom_pool.generation;
    ReleaseSRWLockShared(&g_custom_pool_lock);
    return g;
#else
    return g_custom_pool.generation;
#endif
}

static bool CustomPoolContainsCILocked(const char* name) noexcept {
    for (size_t i = 0U; i < g_custom_pool.all_count; ++i) {
        if (EqualsAsciiCILocal(g_custom_pool.all_names[i], name)) {
            return true;
        }
    }
    return false;
}

// 优先从自定义名称库选取（支持 0 重名互素步长、Pro 优先挑短词防截断、不足人数时安全回落内置 268 人池并避开冲突）
static void BuildDisplayNameWithCustomFallback(int32_t bot_idx,
                                               int32_t rank,
                                               uint32_t round_seed,
                                               char* out_buf,
                                               size_t out_cap) noexcept {
    if (out_buf == nullptr || out_cap < 2U) return;
    const size_t max_chars = (out_cap - 1U < 15U) ? (out_cap - 1U) : 15U;
    const uint32_t idx_u   = static_cast<uint32_t>((bot_idx >= 0) ? bot_idx : 0);

    bool picked_custom = false;
    bool has_custom    = false;
#if defined(_WIN32)
    AcquireSRWLockShared(&g_custom_pool_lock);
#endif
    has_custom = (g_custom_pool.all_count > 0U);
    if (has_custom) {
        if (rank >= PRO_RANK_THRESHOLD) {
            const size_t max_base = (max_chars > 5U) ? (max_chars - 5U) : 0U;
            const char* base = nullptr;
            if (max_base <= 4U && g_custom_pool.pro4_count > 0U && idx_u < g_custom_pool.pro4_count) {
                const uint32_t step = FindCoprimeStep(g_custom_pool.pro4_count, 7U);
                const size_t pick   = static_cast<size_t>((round_seed + idx_u * step) % g_custom_pool.pro4_count);
                base = g_custom_pool.all_names[g_custom_pool.pro4_idx[pick]];
            } else if (g_custom_pool.pro10_count > 0U && idx_u < g_custom_pool.pro10_count) {
                const uint32_t step = FindCoprimeStep(g_custom_pool.pro10_count, 7U);
                const size_t pick   = static_cast<size_t>((round_seed + idx_u * step) % g_custom_pool.pro10_count);
                base = g_custom_pool.all_names[g_custom_pool.pro10_idx[pick]];
            } else if (idx_u < g_custom_pool.all_count) {
                const uint32_t step = FindCoprimeStep(g_custom_pool.all_count, 7U);
                const size_t pick   = static_cast<size_t>((round_seed + idx_u * step) % g_custom_pool.all_count);
                base = g_custom_pool.all_names[pick];
            }
            if (base != nullptr && base[0] != '\0') {
                size_t pos = 0U;
                const char* src = base;
                if (!StartsWithProTagCI(base)) {
                    constexpr const char* kPrefix = "[PRO]";
                    for (size_t k = 0U; kPrefix[k] != '\0' && pos < max_chars; ++k) {
                        out_buf[pos++] = kPrefix[k];
                    }
                }
                for (size_t k = 0U; src[k] != '\0' && pos < max_chars; ++k) {
                    out_buf[pos++] = src[k];
                }
                out_buf[pos] = '\0';
                picked_custom = (pos >= 2U);
            }
        } else if (idx_u < g_custom_pool.all_count) {
            const uint32_t step = FindCoprimeStep(g_custom_pool.all_count, 13U);
            const size_t pick   = static_cast<size_t>((round_seed + idx_u * step) % g_custom_pool.all_count);
            const char* base    = g_custom_pool.all_names[pick];
            if (StartsWithProTagCI(base) && base[5] != '\0') {
                base += 5;
            }
            size_t pos = 0U;
            for (size_t k = 0U; base[k] != '\0' && pos < max_chars; ++k) {
                out_buf[pos++] = base[k];
            }
            out_buf[pos] = '\0';
            picked_custom = (pos >= 2U);
        }
    }

    if (!picked_custom) {
        // 自定义池为空或人数超过自定义词条数：回落内置 268 人素数池；若内置名碰巧与自定义池重名，确定性顺延偏移避让
        BotIdentityManager::BuildSafeDisplayName(bot_idx, rank, round_seed, out_buf, out_cap);
        if (has_custom) {
            for (uint32_t bump = 1U; bump <= 16U; ++bump) {
                const char* check_s = (rank >= PRO_RANK_THRESHOLD && StartsWithProTagCI(out_buf))
                                          ? (out_buf + 5)
                                          : out_buf;
                if (!CustomPoolContainsCILocked(check_s)) {
                    break;
                }
                BotIdentityManager::BuildSafeDisplayName(bot_idx, rank, round_seed + bump * 17U, out_buf, out_cap);
            }
        }
    }
#if defined(_WIN32)
    ReleaseSRWLockShared(&g_custom_pool_lock);
#endif
}

#if defined(_WIN32)
static bool SehReadU64(uintptr_t addr, uint64_t* out) noexcept {
    if (!IsValidUserPtr(addr)) return false;
    __try {
        *out = *reinterpret_cast<const volatile uint64_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static size_t SehReadPeImageSize(uintptr_t mod_base) noexcept {
    constexpr size_t kFallbackSize = 0x0A000000ULL;
    if (!IsValidUserPtr(mod_base)) {
        return kFallbackSize;
    }
    __try {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(mod_base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x1000) {
            return kFallbackSize;
        }
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
            mod_base + static_cast<uintptr_t>(dos->e_lfanew));
        if (nt->Signature != IMAGE_NT_SIGNATURE) {
            return kFallbackSize;
        }
        const size_t sz = static_cast<size_t>(nt->OptionalHeader.SizeOfImage);
        if (sz < 0x02000000ULL || sz > 0x14000000ULL) {
            return kFallbackSize;
        }
        return sz;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return kFallbackSize;
    }
}

static bool IsSafeAsciiNameBuf(const char* s) noexcept {
    if (s == nullptr) return false;
    size_t len = 0U;
    while (len < 16U) {
        const unsigned char ch = static_cast<unsigned char>(s[len]);
        if (ch == 0U) {
            break;
        }
        if (ch < 0x20U || ch > 0x7EU) {
            return false;
        }
        ++len;
    }
    return (len >= 2U && len < 16U);
}

static bool SehInspectOrigCapAndNeedWrite(uintptr_t player_va,
                                          const char* want_name,
                                          uint8_t* io_orig_cap,
                                          bool* out_need_write) noexcept {
    if (out_need_write != nullptr) {
        *out_need_write = false;
    }
    if (!IsValidUserPtr(player_va) || want_name == nullptr || want_name[0] == '\0') {
        return false;
    }
    uint64_t ptr18 = 0ULL;
    if (!SehReadU64(player_va + OFF_CP_NAME_PTR, &ptr18) || !IsValidUserPtr(ptr18)) {
        return false;
    }
    __try {
        const char* p18 = reinterpret_cast<const char*>(static_cast<uintptr_t>(ptr18));
        if (!IsSafeAsciiNameBuf(p18)) {
            return false;
        }
        size_t olen = 0U;
        while (olen < 15U && p18[olen] != '\0') {
            ++olen;
        }
        if (p18[0] == 'B' && p18[1] == 'F' && p18[2] == '1' && p18[3] == 'B' &&
            p18[4] == 'o' && p18[5] == 't' && p18[6] == '_') {
            if (olen < 4U) {
                return false;
            }
            if (io_orig_cap != nullptr) {
                *io_orig_cap = static_cast<uint8_t>((olen <= 9U) ? olen : 9U);
            }
            if (out_need_write != nullptr) {
                *out_need_write = true;
            }
            return true;
        }

        // 非 "BF1Bot_" 前缀：首次见到（*io_orig_cap == 0）说明是外部自定义名或短名（如 "bot"），
        // 绝不按 9B 强写，直接保留原名杜绝堆溢出。
        if (io_orig_cap == nullptr || *io_orig_cap < 4U || *io_orig_cap > 9U || olen < 4U) {
            if (out_need_write != nullptr) {
                *out_need_write = false;
            }
            return true;
        }
        const size_t cap = static_cast<size_t>(*io_orig_cap);
        bool same18 = true;
        size_t k = 0U;
        while (k < cap && want_name[k] != '\0') {
            if (p18[k] != want_name[k]) {
                same18 = false;
                break;
            }
            ++k;
        }
        if (same18 && p18[k] != '\0') {
            same18 = false;
        }

        const char* p40 = reinterpret_cast<const char*>(player_va + OFF_CP_NAME_INLINE);
        bool same40 = true;
        size_t m = 0U;
        while (m < cap && want_name[m] != '\0') {
            if (p40[m] != want_name[m]) {
                same40 = false;
                break;
            }
            ++m;
        }
        if (same40 && p40[m] != '\0') {
            same40 = false;
        }

        if (out_need_write != nullptr) {
            *out_need_write = (!same18 || !same40);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool SehRenamePlayerInPlace(uintptr_t player_va, const char* new_name, size_t max_cap) noexcept {
    if (!IsValidUserPtr(player_va) || new_name == nullptr || max_cap < 4U || max_cap > 9U) {
        return false;
    }
    uint64_t ptr18 = 0ULL;
    if (!SehReadU64(player_va + OFF_CP_NAME_PTR, &ptr18) || !IsValidUserPtr(ptr18)) {
        return false;
    }
    __try {
        char* p18 = reinterpret_cast<char*>(static_cast<uintptr_t>(ptr18));
        if (!IsSafeAsciiNameBuf(p18)) {
            return false;
        }
        const size_t cap = (max_cap <= 9U) ? max_cap : 9U;
        size_t nlen = 0U;
        while (nlen < cap && new_name[nlen] != '\0') {
            p18[nlen] = new_name[nlen];
            ++nlen;
        }
        p18[nlen] = '\0';

        char* p40 = reinterpret_cast<char*>(player_va + OFF_CP_NAME_INLINE);
        size_t ilen = 0U;
        while (ilen < cap && new_name[ilen] != '\0') {
            p40[ilen] = new_name[ilen];
            ++ilen;
        }
        p40[ilen] = '\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// 引擎版本无关的五因子 ClientPlayer* 精确核验（通配 bf1_server.exe v0.4/v0.5 与 BF1OFFLINE.exe v0.3）
// 独立内嵌 __try/__except，单个候选越界绝不中断整块 8MB 堆扫描
static int32_t SehVerifyCandidateClientPlayer(uintptr_t cand,
                                              uintptr_t bf1_base,
                                              size_t bf1_img_size,
                                              uint64_t server_vt,
                                              uint64_t known_client_vt,
                                              int32_t bot_count,
                                              const uintptr_t* server_vas,
                                              const uint64_t* assigned_persona_id,
                                              uint64_t* out_vt) noexcept {
    if (!IsValidUserPtr(cand) || (cand & 0x7ULL) != 0ULL || !IsValidUserPtr(bf1_base) || bot_count <= 0) {
        return -1;
    }
    __try {
        const uint64_t pid = *reinterpret_cast<const uint64_t*>(cand + OFF_CP_PERSONA_ID);
        if ((pid - BOT_PERSONA_ID_BASE) >= 256ULL) {
            return -1;
        }

        int32_t idx = -1;
        const uint64_t direct_idx = pid - BOT_PERSONA_ID_BASE;
        if (direct_idx < static_cast<uint64_t>(bot_count) && assigned_persona_id[direct_idx] == pid) {
            idx = static_cast<int32_t>(direct_idx);
        } else {
            for (int32_t k = 0; k < bot_count; ++k) {
                if (assigned_persona_id[k] == pid) {
                    idx = k;
                    break;
                }
            }
        }
        if (idx < 0 || idx >= bot_count) {
            return -1;
        }
        if (server_vas[idx] != 0ULL && cand == server_vas[idx]) {
            return -1;
        }

        const uint64_t vt = *reinterpret_cast<const uint64_t*>(cand);
        if (!IsValidUserPtr(vt) || (vt & 0x7ULL) != 0ULL) {
            return -1;
        }
        if ((server_vt != 0ULL && vt == server_vt) ||
            vt == static_cast<uint64_t>(bf1_base + OFF_BF1_SERVER_PLAYER_VTABLE) ||
            vt == static_cast<uint64_t>(bf1_base + RVA_V03_SERVER_PLAYER_VT)) {
            return -1;
        }

        const uint64_t img_lo = static_cast<uint64_t>(bf1_base) + 0x1000ULL;
        const uint64_t img_hi = static_cast<uint64_t>(bf1_base) + static_cast<uint64_t>(bf1_img_size);
        if (known_client_vt != 0ULL) {
            if (vt != known_client_vt) {
                return -1;
            }
        } else {
            if (vt < img_lo || (vt + 32ULL) > img_hi) {
                return -1;
            }
            const auto* vtbl = reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(vt));
            if (vtbl[0] < img_lo || vtbl[0] >= img_hi ||
                vtbl[1] < img_lo || vtbl[1] >= img_hi ||
                vtbl[2] < img_lo || vtbl[2] >= img_hi) {
                return -1;
            }
        }

        // 过滤退局/未分配阵营的僵尸 ClientPlayer 残骸及小型 OnlineId 结构体
        const int32_t team = *reinterpret_cast<const int32_t*>(cand + OFF_CP_TEAM);
        if (team != 1 && team != 2) {
            return -1;
        }

        const uint64_t ptr18 = *reinterpret_cast<const uint64_t*>(cand + OFF_CP_NAME_PTR);
        if (!IsValidUserPtr(ptr18)) {
            return -1;
        }
        const char* p18 = reinterpret_cast<const char*>(static_cast<uintptr_t>(ptr18));
        const char* p40 = reinterpret_cast<const char*>(cand + OFF_CP_NAME_INLINE);
        if (!IsSafeAsciiNameBuf(p18) || !IsSafeAsciiNameBuf(p40)) {
            return -1;
        }
        for (size_t c = 0U; c < 5U; ++c) {
            if (p18[c] != p40[c]) {
                return -1;
            }
            if (p18[c] == '\0') {
                break;
            }
        }

        if (out_vt != nullptr) {
            *out_vt = vt;
        }
        return idx;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

static uint64_t SehReadPidFastInChunk(const uint8_t* slot_ptr) noexcept {
    __try {
        return *reinterpret_cast<const uint64_t*>(slot_ptr + OFF_CP_PERSONA_ID);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0ULL;
    }
}
#endif

} // namespace

BotIdentityManager::~BotIdentityManager() noexcept {
    StopScanThread(150U);
}

void BotIdentityManager::StopScanThread(uint32_t wait_ms) noexcept {
    scan_stop_.store(true, std::memory_order_release);
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    if (scan_thread_ != nullptr) {
        HANDLE h = static_cast<HANDLE>(scan_thread_);
        if (wait_ms > 0U) {
            WaitForSingleObject(h, wait_ms);
        }
        CloseHandle(h);
        scan_thread_ = nullptr;
    }
#else
    (void)wait_ms;
#endif
    scan_running_.store(false, std::memory_order_release);
}

void BotIdentityManager::Reset() noexcept {
    StopScanThread(300U);
    last_check_tick_      = 0ULL;
    last_bg_scan_tick_    = 0ULL;
    last_preset_          = 0xFFFFFFFFU;
    last_gen_for_seed_    = 0xFFFFFFFFU;
    last_custom_pool_gen_ = 0xFFFFFFFFU;
    round_seeded_         = false;
    cached_bf1_base_      = 0ULL;
    cached_bf1_img_size_  = 0x0A000000ULL;
    server_vt_            = 0ULL;
    discovered_client_vt_.store(0ULL, std::memory_order_release);
    cached_bot_count_     = 0;
    built_bot_count_      = 0;
    target_active_bots_   = 0;
    client_renamed_cnt_   = 0;
    for (int32_t i = 0; i < MAX_BOTS; ++i) {
        client_done_[i]         = 0U;
        orig_buf_cap_[i]        = 0U;
        server_player_va_[i]    = 0ULL;
        client_player_va_[i]    = 0ULL;
        assigned_persona_id_[i] = 0ULL;
        assigned_names_[i][0]   = '\0';
    }
}

void BotIdentityManager::BuildSafeDisplayName(int32_t bot_idx,
                                              int32_t rank,
                                              uint32_t round_seed,
                                              char* out_buf,
                                              size_t out_cap) noexcept {
    if (out_buf == nullptr || out_cap < 2U) {
        return;
    }
    // 严格遵守 <= 15B 纯 ASCII（SetPlayerName + 0xED8F0 strcmp 铁律）且在 0..253 (254 槽) 内 100% 0 重名！
    const size_t max_chars = (out_cap - 1U < 15U) ? (out_cap - 1U) : 15U;
    const uint32_t idx_u = static_cast<uint32_t>((bot_idx >= 0) ? bot_idx : 0);
    if (rank >= PRO_RANK_THRESHOLD) {
        const uint32_t cycle = idx_u / static_cast<uint32_t>(kProShortCount);
        const uint32_t local = idx_u % static_cast<uint32_t>(kProShortCount);
        const size_t pick = static_cast<size_t>((round_seed + local * 7U) % kProShortCount);
        const char* base = kProShortNames[pick];
        constexpr const char* kPrefix = "[PRO]";
        size_t pos = 0U;
        for (size_t k = 0U; kPrefix[k] != '\0' && pos < max_chars; ++k) {
            out_buf[pos++] = kPrefix[k];
        }
        const size_t base_lim = (cycle == 0U) ? ((max_chars < 9U) ? max_chars : 9U)
                                              : ((max_chars < 14U) ? max_chars : 14U);
        for (size_t k = 0U; base[k] != '\0' && pos < base_lim; ++k) {
            out_buf[pos++] = base[k];
        }
        if (cycle > 0U && pos < max_chars) {
            out_buf[pos++] = static_cast<char>('1' + (cycle % 9U));
        }
        out_buf[pos] = '\0';
    } else {
        const uint32_t cycle = idx_u / static_cast<uint32_t>(kNormalCount);
        const uint32_t local = idx_u % static_cast<uint32_t>(kNormalCount);
        const size_t pick = static_cast<size_t>((round_seed + local * 13U) % kNormalCount);
        const char* base = kNormalNames[pick];
        size_t pos = 0U;
        const size_t base_lim = (cycle == 0U) ? ((max_chars < 9U) ? max_chars : 9U)
                                              : ((max_chars < 13U) ? max_chars : 13U);
        for (size_t k = 0U; base[k] != '\0' && pos < base_lim; ++k) {
            out_buf[pos++] = base[k];
        }
        if (cycle > 0U) {
            // 254 槽防与原池末尾数字 (7/88/99/14/15/17/18) 碰撞：用非数字字母后缀 'Z'/'Q' + 数字
            if (pos + 2U <= max_chars) {
                out_buf[pos++] = 'X';
                out_buf[pos++] = static_cast<char>('1' + (cycle % 9U));
            } else if (pos < max_chars) {
                out_buf[pos++] = static_cast<char>('A' + (cycle % 26U));
            }
        }
        out_buf[pos] = '\0';
    }
}

int32_t BotIdentityManager::FormatCreateBotName(int32_t bot_idx_1based,
                                                uint32_t difficulty_preset,
                                                uint32_t cur_gen,
                                                bool enabled,
                                                char* out_buf,
                                                size_t out_cap,
                                                uint32_t total_bots_hint) const noexcept {
    if (out_buf == nullptr || out_cap < 10U) {
        return 0;
    }
    const int32_t safe_1b = (bot_idx_1based > 0) ? bot_idx_1based : 1;
    if (!enabled) {
        const int n = std::snprintf(out_buf, out_cap, "BF1Bot_%02d", safe_1b);
        return (n > 0) ? static_cast<int32_t>(std::strlen(out_buf)) : 0;
    }
    // 纯栈上无状态确定性种子：0 共享成员写入，彻底消除 Hook W 与 Hook A 跨线程数据竞争！
    const uint32_t mix = static_cast<uint32_t>(((static_cast<uint64_t>(cur_gen + 1U) * 2654435761ULL) ^ 0x5A3C91ULL) & 0xFFFFULL);
    const uint32_t local_seed = (mix != 0U) ? mix : 20261220U;
    const int32_t bot_idx = safe_1b - 1;
    int32_t eff_total = (total_bots_hint >= 2U && total_bots_hint <= 255U)
                            ? static_cast<int32_t>(total_bots_hint)
                            : ((bot_idx >= 63) ? 254 : 63);
    if (eff_total <= bot_idx) {
        eff_total = (bot_idx < 128) ? 128 : 255;
    }
    const int32_t base_rank = ComputePresetBotRank(difficulty_preset, bot_idx, eff_total);
    // 严格 1..15B + '\0' (max 16B)，确保 Frostbite SetPlayerName 不截断且 +0x0ED8F0 strcmp 100% 命中
    // 优先热读 data/bot_names.txt 自定义名称库，不足人数或空文件时自动无缝回落内置 268 人名池
    MaybeReloadCustomNamesFromDisk();
    const size_t safe_cap = (out_cap < 16U) ? out_cap : 16U;
    BuildDisplayNameWithCustomFallback(bot_idx, base_rank, local_seed, out_buf, safe_cap);
    const size_t len = std::strlen(out_buf);
    if (len == 0U) {
        std::snprintf(out_buf, safe_cap, "Bot%03d", safe_1b);
        return static_cast<int32_t>(std::strlen(out_buf));
    }
    return static_cast<int32_t>(len);
}

size_t BotIdentityManager::LoadCustomNamesFromTextForTest(const char* utf8_text) noexcept {
#if defined(_WIN32)
    AcquireSRWLockExclusive(&g_custom_pool_lock);
#endif
    g_custom_pool.test_override = true;
    const size_t len = (utf8_text != nullptr) ? std::strlen(utf8_text) : 0U;
    ParseCustomNamesTextLocked(utf8_text, len);
    const size_t cnt = g_custom_pool.all_count;
#if defined(_WIN32)
    ReleaseSRWLockExclusive(&g_custom_pool_lock);
#endif
    return cnt;
}

void BotIdentityManager::ClearCustomNamesForTest() noexcept {
#if defined(_WIN32)
    AcquireSRWLockExclusive(&g_custom_pool_lock);
#endif
    g_custom_pool.test_override  = false;
    g_custom_pool.file_loaded_ok = false;
    g_custom_pool.last_probe_ms  = 0ULL;
    g_custom_pool.last_mtime     = 0ULL;
    g_custom_pool.last_fsize     = 0ULL;
    ParseCustomNamesTextLocked(nullptr, 0U);
#if defined(_WIN32)
    ReleaseSRWLockExclusive(&g_custom_pool_lock);
#endif
}

size_t BotIdentityManager::GetLoadedCustomNameCount() noexcept {
#if defined(_WIN32)
    AcquireSRWLockShared(&g_custom_pool_lock);
    const size_t cnt = g_custom_pool.all_count;
    ReleaseSRWLockShared(&g_custom_pool_lock);
    return cnt;
#else
    return g_custom_pool.all_count;
#endif
}

bool BotIdentityManager::TrySafeRenamePlayerForTest(uintptr_t player_va,
                                                    const char* want_name,
                                                    uint8_t* io_orig_cap,
                                                    bool* out_wrote) noexcept {
    if (out_wrote != nullptr) {
        *out_wrote = false;
    }
#if defined(_WIN32)
    bool need_write = false;
    if (!SehInspectOrigCapAndNeedWrite(player_va, want_name, io_orig_cap, &need_write)) {
        return false;
    }
    if (!need_write) {
        return true;
    }
    if (io_orig_cap == nullptr || *io_orig_cap < 4U || *io_orig_cap > 9U) {
        return false;
    }
    const bool ok = SehRenamePlayerInPlace(player_va, want_name, static_cast<size_t>(*io_orig_cap));
    if (out_wrote != nullptr) {
        *out_wrote = ok;
    }
    return ok;
#else
    (void)player_va;
    (void)want_name;
    (void)io_orig_cap;
    return false;
#endif
}

bool BotIdentityManager::TryFastResolveViaClientPlayerMgr(int32_t bot_count,
                                                          int32_t& io_confirmed_clients) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    if (!IsValidUserPtr(cached_bf1_base_) || bot_count <= 0) {
        return false;
    }
    uint64_t gctx = 0ULL;
    if (!SehReadU64(cached_bf1_base_ + OFF_BF1_GAME_CONTEXT_PTR, &gctx) || !IsValidUserPtr(gctx)) {
        return false;
    }
    uint64_t cpmgr = 0ULL;
    if (!SehReadU64(static_cast<uintptr_t>(gctx) + OFF_GCTX_CLIENT_PLAYER_MGR, &cpmgr) || !IsValidUserPtr(cpmgr)) {
        // 独立服务器 (-server) 无本地 ClientPlayerManager (nullptr)：直接返回 false 禁止拉起 4s 全内存盲扫线程！
        return false;
    }

    uint64_t known_vt = discovered_client_vt_.load(std::memory_order_relaxed);
    const uintptr_t mgr_va = static_cast<uintptr_t>(cpmgr);

    for (uint32_t off = 0U; off <= 0x680U && io_confirmed_clients < target_active_bots_; off += 8U) {
        uint64_t cand_or_arr = 0ULL;
        if (!SehReadU64(mgr_va + off, &cand_or_arr) ||
            !IsValidUserPtr(cand_or_arr) ||
            (cand_or_arr & 0x7ULL) != 0ULL) {
            continue;
        }
        const uintptr_t ptr_va = static_cast<uintptr_t>(cand_or_arr);

        // 1. 直接指针探测（防止单指针槽命中）
        uint64_t hit_vt = 0ULL;
        const int32_t direct_idx = SehVerifyCandidateClientPlayer(
            ptr_va, cached_bf1_base_, cached_bf1_img_size_, server_vt_, known_vt,
            bot_count, server_player_va_, assigned_persona_id_, &hit_vt);
        if (direct_idx >= 0 && direct_idx < bot_count) {
            if (known_vt == 0ULL && hit_vt != 0ULL) {
                known_vt = hit_vt;
                discovered_client_vt_.store(hit_vt, std::memory_order_relaxed);
            }
            if (client_done_[direct_idx] == 0U && server_player_va_[direct_idx] != 0ULL) {
                bool need_write = false;
                if (SehInspectOrigCapAndNeedWrite(ptr_va, assigned_names_[direct_idx], &orig_buf_cap_[direct_idx], &need_write)) {
                    const size_t cap = static_cast<size_t>(orig_buf_cap_[direct_idx]);
                    if (!need_write || (cap >= 4U && cap <= 9U && SehRenamePlayerInPlace(ptr_va, assigned_names_[direct_idx], cap))) {
                        client_player_va_[direct_idx] = ptr_va;
                        client_done_[direct_idx]      = 1U;
                        ++io_confirmed_clients;
                    }
                }
            }
            continue;
        }

        // 2. ClientPlayer*[] 指针表探测（前 32 槽探测任一合法 Bot ClientPlayer*，命中即扫全表 0..254）
        bool looks_like_player_array = false;
        for (uint32_t j = 0U; j < 32U; ++j) {
            uint64_t elem = 0ULL;
            if (!SehReadU64(ptr_va + static_cast<uintptr_t>(j) * 8ULL, &elem)) {
                break;
            }
            if (elem == 0ULL) {
                continue;
            }
            if (!IsValidUserPtr(elem) || (elem & 0x7ULL) != 0ULL) {
                break;
            }
            uint64_t elem_vt = 0ULL;
            const int32_t probe_idx = SehVerifyCandidateClientPlayer(
                static_cast<uintptr_t>(elem), cached_bf1_base_, cached_bf1_img_size_,
                server_vt_, known_vt, bot_count, server_player_va_, assigned_persona_id_, &elem_vt);
            if (probe_idx >= 0 && probe_idx < bot_count) {
                if (known_vt == 0ULL && elem_vt != 0ULL) {
                    known_vt = elem_vt;
                    discovered_client_vt_.store(elem_vt, std::memory_order_relaxed);
                }
                looks_like_player_array = true;
                break;
            }
        }

        if (looks_like_player_array) {
            for (uint32_t k = 0U; k < 255U && io_confirmed_clients < target_active_bots_; ++k) {
                uint64_t elem = 0ULL;
                if (!SehReadU64(ptr_va + static_cast<uintptr_t>(k) * 8ULL, &elem) ||
                    !IsValidUserPtr(elem) ||
                    (elem & 0x7ULL) != 0ULL) {
                    continue;
                }
                const uintptr_t cp_va = static_cast<uintptr_t>(elem);
                uint64_t cp_vt = 0ULL;
                const int32_t idx = SehVerifyCandidateClientPlayer(
                    cp_va, cached_bf1_base_, cached_bf1_img_size_,
                    server_vt_, known_vt, bot_count, server_player_va_, assigned_persona_id_, &cp_vt);
                if (idx < 0 || idx >= bot_count || server_player_va_[idx] == 0ULL) {
                    continue;
                }
                if (known_vt == 0ULL && cp_vt != 0ULL) {
                    known_vt = cp_vt;
                    discovered_client_vt_.store(cp_vt, std::memory_order_relaxed);
                }
                bool need_write = false;
                if (SehInspectOrigCapAndNeedWrite(cp_va, assigned_names_[idx], &orig_buf_cap_[idx], &need_write)) {
                    const size_t cap = static_cast<size_t>(orig_buf_cap_[idx]);
                    if (!need_write || (cap >= 4U && cap <= 9U && SehRenamePlayerInPlace(cp_va, assigned_names_[idx], cap))) {
                        client_player_va_[idx] = cp_va;
                        if (client_done_[idx] == 0U) {
                            client_done_[idx] = 1U;
                            ++io_confirmed_clients;
                        }
                    }
                }
            }
        }
    }
    return true;
#else
    (void)bot_count;
    (void)io_confirmed_clients;
    return false;
#endif
}

void BotIdentityManager::OnFrameTick(IBf1Runtime& rt,
                                     uintptr_t bf1bot_base,
                                     uint64_t now_tick,
                                     uint32_t difficulty_preset) noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    if (!IsValidUserPtr(bf1bot_base)) {
        return;
    }
    if (scan_running_.load(std::memory_order_acquire)) {
        return;
    }
    if (scan_thread_ != nullptr) {
        WaitForSingleObject(static_cast<HANDLE>(scan_thread_), 10U);
        CloseHandle(static_cast<HANDLE>(scan_thread_));
        scan_thread_ = nullptr;
    }
    if (last_check_tick_ != 0ULL && now_tick >= last_check_tick_ && (now_tick - last_check_tick_) < 60ULL) {
        return;
    }
    last_check_tick_ = now_tick;

    int32_t bot_count = rt.GetBotCount();
    if (bot_count <= 0) {
        return;
    }
    if (bot_count > MAX_BOTS) {
        bot_count = MAX_BOTS;
    }

    // 1. 解析并缓存 bf1 主程序基址与真实 PE SizeOfImage（兼容 bf1_server.exe 与 BF1OFFLINE.exe）
    uint64_t bf1_base_u64 = 0ULL;
    if (!SehReadU64(bf1bot_base + Abi().rva_bf1_exe_base, &bf1_base_u64) || !IsValidUserPtr(bf1_base_u64)) {
        bf1_base_u64 = static_cast<uint64_t>(rt.GetBf1ExeBase());
    }
    if (!IsValidUserPtr(bf1_base_u64)) {
        bf1_base_u64 = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr)));
    }
    if (IsValidUserPtr(bf1_base_u64)) {
        const uintptr_t resolved_base = static_cast<uintptr_t>(bf1_base_u64);
        if (resolved_base != cached_bf1_base_) {
            cached_bf1_base_     = resolved_base;
            cached_bf1_img_size_ = SehReadPeImageSize(resolved_base);
        }
    }

    // 2. 每局仅锁定一次 round_seed_，且 [PRO] 标签严格绑定基准预设等级 ComputePresetBotRank（与行动模式动态加减等级完全解耦）
    // 同步热检测 data/bot_names.txt 更新（节流 >=2s）；v0.4/v0.5.0 原地改名安全限制 <=9B，绝不越界
    MaybeReloadCustomNamesFromDisk();
    const uint32_t custom_pool_gen = GetCustomPoolGeneration();
    if (!round_seeded_) {
        const uint32_t s = static_cast<uint32_t>(((now_tick * 2654435761ULL) ^ 0x5A3C91ULL) & 0xFFFFULL);
        round_seed_   = (s != 0U) ? s : 20261220U;
        round_seeded_ = true;
    }
    if (difficulty_preset != last_preset_ || bot_count != built_bot_count_ ||
        custom_pool_gen != last_custom_pool_gen_) {
        for (int32_t i = 0; i < bot_count; ++i) {
            const int32_t base_rank = ComputePresetBotRank(difficulty_preset, i, bot_count);
            BuildDisplayNameWithCustomFallback(i, base_rank, round_seed_, assigned_names_[i], 10U);
            if (assigned_persona_id_[i] < BOT_PERSONA_ID_BASE) {
                assigned_persona_id_[i] = BOT_PERSONA_ID_BASE + static_cast<uint64_t>(i);
            }
        }
        last_preset_          = difficulty_preset;
        built_bot_count_      = bot_count;
        last_custom_pool_gen_ = custom_pool_gen;
    }

    // 3. 轻量同步所有活跃槽位的 ServerPlayer* 与已缓存的 ClientPlayer*（仅当原名仍为 BF1Bot_ 或预设变更时原地覆写）
    int32_t active_bots       = 0;
    int32_t confirmed_clients = 0;
    uint64_t known_vt         = discovered_client_vt_.load(std::memory_order_relaxed);

    for (int32_t i = 0; i < bot_count; ++i) {
        uint64_t sp = 0ULL;
        if (!SehReadU64(bf1bot_base + Abi().rva_client_player_ptrs + static_cast<uintptr_t>(i) * 8ULL, &sp) ||
            !IsValidUserPtr(sp)) {
            server_player_va_[i] = 0ULL;
            client_done_[i]      = 0U;
            continue;
        }
        ++active_bots;
        const uintptr_t sp_va = static_cast<uintptr_t>(sp);
        server_player_va_[i]  = sp_va;

        if (server_vt_ == 0ULL) {
            uint64_t svt = 0ULL;
            if (SehReadU64(sp_va, &svt) && IsValidUserPtr(svt)) {
                server_vt_ = svt;
            }
        }

        uint64_t pid = 0ULL;
        if (SehReadU64(sp_va + OFF_CP_PERSONA_ID, &pid) &&
            (pid - BOT_PERSONA_ID_BASE) < 256ULL) {
            assigned_persona_id_[i] = pid;
        } else if (assigned_persona_id_[i] < BOT_PERSONA_ID_BASE) {
            assigned_persona_id_[i] = BOT_PERSONA_ID_BASE + static_cast<uint64_t>(i);
        }

        bool sp_need_write = false;
        if (SehInspectOrigCapAndNeedWrite(sp_va, assigned_names_[i], &orig_buf_cap_[i], &sp_need_write) &&
            sp_need_write && orig_buf_cap_[i] >= 4U && orig_buf_cap_[i] <= 9U) {
            SehRenamePlayerInPlace(sp_va, assigned_names_[i], static_cast<size_t>(orig_buf_cap_[i]));
        }

        const uintptr_t cp_va = client_player_va_[i];
        if (IsValidUserPtr(cp_va) && IsValidUserPtr(cached_bf1_base_)) {
            uint64_t cp_vt = 0ULL;
            const int32_t v_idx = SehVerifyCandidateClientPlayer(
                cp_va, cached_bf1_base_, cached_bf1_img_size_,
                server_vt_, known_vt, bot_count, server_player_va_, assigned_persona_id_, &cp_vt);
            if (v_idx == i) {
                if (known_vt == 0ULL && cp_vt != 0ULL) {
                    known_vt = cp_vt;
                    discovered_client_vt_.store(cp_vt, std::memory_order_relaxed);
                }
                bool cp_need_write = false;
                if (SehInspectOrigCapAndNeedWrite(cp_va, assigned_names_[i], &orig_buf_cap_[i], &cp_need_write)) {
                    const size_t cap = static_cast<size_t>(orig_buf_cap_[i]);
                    if (!cp_need_write || (cap >= 4U && cap <= 9U && SehRenamePlayerInPlace(cp_va, assigned_names_[i], cap))) {
                        client_done_[i] = 1U;
                        ++confirmed_clients;
                        continue;
                    }
                }
            }
        }
        client_player_va_[i] = 0ULL;
        client_done_[i]      = 0U;
    }

    cached_bot_count_   = bot_count;
    target_active_bots_ = active_bots;
    client_renamed_cnt_ = confirmed_clients;

    if (active_bots <= 0 || confirmed_clients >= active_bots || !IsValidUserPtr(cached_bf1_base_)) {
        return;
    }

    // 4. 优先走 ClientPlayerManager *(gctx + 0x60) O(N) 快路径（< 0.05ms 即时完成全员 ClientPlayer 改名）
    // v2.1.1 红队修复 (WARNING-02): 若无本地 ClientPlayerManager（即独立服务器 -server 进程），
    // 直接早退，严禁每 4 秒拉起 ClientScanThreadProc 全扫进程十几 GB 内存导致服务端卡顿！
    const bool has_local_client_mgr = TryFastResolveViaClientPlayerMgr(bot_count, confirmed_clients);
    client_renamed_cnt_ = confirmed_clients;
    if (!has_local_client_mgr || confirmed_clients >= active_bots) {
        return;
    }

    // 5. 若仍有未就绪的 ClientPlayer（如行动模式长开场过场动画期间分批创建），按 >= 120t (4s) 节流启动低优先级后台补扫（无 8 次死亡上限）
    if (last_bg_scan_tick_ != 0ULL && now_tick >= last_bg_scan_tick_ && (now_tick - last_bg_scan_tick_) < 120ULL) {
        return;
    }
    last_bg_scan_tick_ = now_tick;
    scan_stop_.store(false, std::memory_order_release);
    scan_running_.store(true, std::memory_order_release);
    HANDLE h = CreateThread(nullptr, 0, &BotIdentityManager::ClientScanThreadProc, this, 0, nullptr);
    if (h != nullptr) {
        SetThreadPriority(h, THREAD_PRIORITY_BELOW_NORMAL);
        scan_thread_ = static_cast<void*>(h);
    } else {
        scan_running_.store(false, std::memory_order_release);
    }
#else
    (void)rt;
    (void)bf1bot_base;
    (void)now_tick;
    (void)difficulty_preset;
#endif
}

unsigned long __stdcall BotIdentityManager::ClientScanThreadProc(void* param) noexcept {
    auto* self = static_cast<BotIdentityManager*>(param);
    if (self != nullptr) {
        self->RunClientScanLoop();
    }
    return 0UL;
}

void BotIdentityManager::RunClientScanLoop() noexcept {
#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
    if (!IsValidUserPtr(cached_bf1_base_) || cached_bot_count_ <= 0 || target_active_bots_ <= 0) {
        scan_running_.store(false, std::memory_order_release);
        return;
    }

    constexpr size_t    kSliceBytes   = 8ULL * 1024ULL * 1024ULL;
    constexpr uintptr_t kMaxUserAddr  = 0x7FF000000000ULL;
    uint64_t            known_vt      = discovered_client_vt_.load(std::memory_order_relaxed);
    uintptr_t           cursor        = 0x10000ULL;
    size_t              bytes_since_y = 0ULL;
    MEMORY_BASIC_INFORMATION mbi{};

    while (!scan_stop_.load(std::memory_order_acquire) &&
           cursor < kMaxUserAddr &&
           client_renamed_cnt_ < target_active_bots_) {
        if (VirtualQuery(reinterpret_cast<LPCVOID>(cursor), &mbi, sizeof(mbi)) == 0) {
            break;
        }
        const uintptr_t reg_base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        const size_t    reg_size = mbi.RegionSize;
        if (reg_size == 0ULL) {
            cursor += 0x1000ULL;
            continue;
        }
        const uintptr_t reg_end = reg_base + reg_size;
        if (reg_end <= cursor) {
            break;
        }

        const DWORD prot_low = (mbi.Protect & 0xFFU);
        const bool  is_rw    = (mbi.State == MEM_COMMIT) &&
                               (mbi.Type == MEM_PRIVATE) &&
                               ((mbi.Protect & PAGE_GUARD) == 0U) &&
                               ((mbi.Protect & PAGE_NOACCESS) == 0U) &&
                               (prot_low == PAGE_READWRITE || prot_low == PAGE_WRITECOPY);

        if (is_rw) {
            while (!scan_stop_.load(std::memory_order_acquire) &&
                   cursor < reg_end &&
                   client_renamed_cnt_ < target_active_bots_) {
                size_t chunk = reg_end - cursor;
                if (chunk > kSliceBytes) {
                    chunk = kSliceBytes;
                }
                chunk &= ~static_cast<size_t>(7U);
                if (chunk >= 0x50ULL) {
                    const size_t limit = chunk - 0x48ULL;
                    const auto*  buf   = reinterpret_cast<const uint8_t*>(cursor);
                    for (size_t off = 0ULL; off <= limit; off += 8ULL) {
                        const uint64_t pid = SehReadPidFastInChunk(buf + off);
                        if ((pid - BOT_PERSONA_ID_BASE) >= 256ULL) {
                            continue;
                        }
                        const uintptr_t cand = cursor + off;
                        uint64_t hit_vt = 0ULL;
                        const int32_t idx = SehVerifyCandidateClientPlayer(
                            cand, cached_bf1_base_, cached_bf1_img_size_,
                            server_vt_, known_vt, cached_bot_count_,
                            server_player_va_, assigned_persona_id_, &hit_vt);
                        if (idx < 0 || idx >= cached_bot_count_ ||
                            server_player_va_[idx] == 0ULL ||
                            client_done_[idx] != 0U) {
                            continue;
                        }
                        if (known_vt == 0ULL && hit_vt != 0ULL) {
                            known_vt = hit_vt;
                            discovered_client_vt_.store(hit_vt, std::memory_order_relaxed);
                        }
                        bool need_write = false;
                        if (SehInspectOrigCapAndNeedWrite(cand, assigned_names_[idx], &orig_buf_cap_[idx], &need_write)) {
                            const size_t cap = static_cast<size_t>(orig_buf_cap_[idx]);
                            if (!need_write || (cap >= 4U && cap <= 9U && SehRenamePlayerInPlace(cand, assigned_names_[idx], cap))) {
                                client_player_va_[idx] = cand;
                                client_done_[idx]      = 1U;
                                ++client_renamed_cnt_;
                                if (client_renamed_cnt_ >= target_active_bots_) {
                                    break;
                                }
                            }
                        }
                    }
                }
                cursor += (chunk > 0ULL) ? chunk : (reg_end - cursor);
                bytes_since_y += chunk;
                if (bytes_since_y >= (16ULL * 1024ULL * 1024ULL)) {
                    bytes_since_y = 0ULL;
                    Sleep(1);
                }
            }
        } else {
            cursor = reg_end;
        }
    }
    scan_running_.store(false, std::memory_order_release);
#endif
}

} // namespace bf1
