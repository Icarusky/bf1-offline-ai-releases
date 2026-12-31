#pragma once

#include <cstddef>
#include <cstdint>

namespace bf1 {

// ============================================================================
// 基础数学类型与指针护栏
// ============================================================================
struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

static_assert(sizeof(Vec3) == 12, "Vec3 must be 12 bytes");

inline bool IsValidUserPtr(uintptr_t p) noexcept {
    return (p - 0x10000ULL) <= 0x7FFFFFFEFFF3ULL;
}

template <typename T>
inline bool IsValidUserPtr(const T* p) noexcept {
    return IsValidUserPtr(reinterpret_cast<uintptr_t>(p));
}

// ============================================================================
// 容量与步长常量（misaka v0.5 DINPUT8.dll Alpha, PE Timestamp 0x6B272CE1）
// ============================================================================
constexpr uintptr_t BF1BOT_DEFAULT_BASE    = 0x180000000ULL;
constexpr int32_t MAX_BOTS                 = 128;  // S5-1: 扩容至 128 适配大型/自定义服务器，与 v04_brain 100% 同步
constexpr int32_t MAX_WAYPOINTS            = 256;
constexpr int32_t MAX_GOALS                = 32;
constexpr int32_t BOT_RANK_MIN             = 1;
constexpr int32_t BOT_RANK_MAX             = 150;
constexpr int32_t BOT_RANK_DEFAULT         = 50;

constexpr size_t STRIDE_BOT_NAV            = 0x3630; // v0.5 实锤 (+8B vs v0.4 0x3628, 188x IMUL 0x3630)
constexpr size_t STRIDE_GOAL_ENTRY         = 0x38;   // v0.5 实锤 (+1191a6: imul 0x38)
constexpr size_t STRIDE_ENTRY_INPUT        = 0x1000; // v0.5 实锤 (+0e9f52: shl rdi, 0x0C)
constexpr size_t STRIDE_COMBAT_STATE       = 0x710;  // v0.5 SC710 实锤 (56x IMUL 0x710)
constexpr size_t STRIDE_CANDIDATE_ENTRY    = 0x48;   // v0.5 实锤 (+8B vs v0.4 0x40, lea rbx,[rdi+rdi*8]; *8)
constexpr size_t STRIDE_DOOR_TRANSIT       = 0x68;   // v0.5 实锤
constexpr size_t STRIDE_SNIPER_CACHE       = 0x10;   // v0.5 实锤 (+12aca6: shl rcx, 4)
constexpr size_t STRIDE_GRENADE_STATE      = 0x48;   // v0.5 实锤
constexpr size_t STRIDE_SUPPORT_TASK       = 0x4C0;  // v0.5 SupportState 实锤 (30x IMUL 0x4C0)
constexpr size_t STRIDE_SUPPORT_STATE      = 0x4C0;
constexpr size_t STRIDE_ARMOR_RESPONSE     = 0x458;  // v0.5 ArmorResponse 实锤 (14x IMUL 0x458)
constexpr size_t STRIDE_VEHICLE_ENTRY      = 0x140;
constexpr size_t STRIDE_VEHICLE_APPROACH   = 0x940;  // v0.5 VehicleApproach 实锤 (4x IMUL 0x940)
constexpr size_t STRIDE_DOT_ENTRY          = 0x40;   // v0.5 实锤 (+1481d1: add rbx, 0x40)
constexpr size_t STRIDE_DOOR_ENTRY         = 0xB0;
constexpr size_t STRIDE_BOT_TICK_SNAP      = 0x30;
constexpr size_t STRIDE_BOT_POS_CACHE      = 0x58;
constexpr size_t STRIDE_SPECIAL_COMBAT     = 0x70;
constexpr size_t STRIDE_BOT_RANK           = 0x0C;
constexpr size_t STRIDE_EXTRA_LINK         = 0x30;   // v0.5 实锤 (+04dec3: 48B)

constexpr uint32_t MAX_VEHICLE_ENTRIES     = 512U;
constexpr uint32_t MAX_DOOR_ENTRIES        = 512U;
constexpr uint32_t MAX_DOT_ENTRIES         = 64U;
constexpr uint32_t MAX_P1_BOT_ROSTER       = 255U;
constexpr uint64_t PLAYER_SUPPLY_LOCK_TICKS= 0x1E1ULL;

// ============================================================================
// BF1 本体 (bf1_server.exe, SHA-256 9191665B...2CEE3373 0字节变化) 实锤虚表、函数与结构体偏移
// ============================================================================
constexpr uintptr_t OFF_BF1_SOLDIER_VTABLE   = 0x2C6C608ULL;
constexpr uintptr_t OFF_BF1_SOLDIER_VT_OLD   = 0x2C6F538ULL;
constexpr uintptr_t OFF_BF1_WEAPONS_COMP_VT  = 0x2C69858ULL;
constexpr uintptr_t OFF_BF1_CSW_VTABLE       = 0x2C6E6B8ULL;
constexpr uintptr_t OFF_BF1_SPOTTING_COMP_VT = 0x2CB9E58ULL;
constexpr uintptr_t OFF_BF1_BIPOD_VTABLE     = 0x2CC19B0ULL;
constexpr uintptr_t OFF_BF1_BIPOD_TYPE_INFO  = 0x2CC19B0ULL;
constexpr uintptr_t OFF_BF1_WF_VTABLE        = 0x2DFBCC8ULL;
constexpr uintptr_t OFF_BF1_WF_VTABLE_LEGACY = 0x2DFE890ULL;
constexpr uintptr_t OFF_BF1_GAME_CONTEXT_PTR = 0x39C62E0ULL;
constexpr uintptr_t OFF_BF1_LOCAL_PLAYER_MGR = 0x39C62E8ULL;
constexpr uintptr_t OFF_BF1_SWITCH_MSG_VTABLE= 0x2B41910ULL;
constexpr uintptr_t OFF_BF1_FN_INPUT_BOOL1   = 0x0CD69A0ULL;
constexpr uintptr_t OFF_BF1_FN_INPUT_BOOL2   = 0x0CDBE30ULL;
constexpr uintptr_t OFF_BF1_FN_SET_CONCEPT_A = 0x0CDC080ULL;
constexpr uintptr_t OFF_BF1_FN_SET_CONCEPT_D = 0x0CDBE30ULL;
constexpr uintptr_t OFF_BF1_FN_GET_CUR_WEAP  = 0x1386300ULL;

constexpr uintptr_t OFF_BF1_SERVER_PLAYER_MGR      = 0x03A06CF0ULL;
constexpr uintptr_t OFF_BF1_SERVER_PLAYER_VTABLE   = 0x02B49810ULL;
constexpr uintptr_t OFF_BF1_FN_GET_LOCAL_PLAYER    = 0ULL;
constexpr uintptr_t OFF_BF1_FN_SET_PLAYER_TEAM     = 0x01580730ULL;
constexpr uintptr_t OFF_BF1_FN_SET_PLAYER_SQUAD    = 0x01580600ULL;
constexpr uintptr_t OFF_BF1_FN_CLIENT_SET_TEAM_ID  = 0x00D56200ULL;
constexpr uintptr_t OFF_BF1_FN_ENTER_VEHICLE       = 0x00D48D60ULL;
constexpr uintptr_t OFF_BF1_FN_EXIT_VEHICLE        = 0x00D4E140ULL;
constexpr uintptr_t OFF_BF1_FN_NATIVE_ACTIVE_SPOT  = 0ULL;
constexpr uintptr_t OFF_BF1_FN_NATIVE_SPOT_BODY    = 0ULL;
constexpr uintptr_t OFF_BF1_FN_QUERY_COMPONENT     = 0ULL;
constexpr uintptr_t OFF_BF1_FN_QUERY_COMP_BODY     = 0ULL;
constexpr uintptr_t OFF_BF1_FN_VEH_GET_HEALTH      = 0ULL;
constexpr uintptr_t OFF_BF1_FN_VEH_GET_HEALTH_BODY = 0ULL;
constexpr uintptr_t OFF_BF1_SPOTTING_TYPEINFO_PTR  = 0ULL;
constexpr uintptr_t OFF_BF1_SPOTTING_TYPEINFO_VAL  = 0ULL;
constexpr uintptr_t OFF_BF1_FN_WEAPON_READY        = 0x1AE2430ULL;
constexpr uintptr_t OFF_BF1_FN_SET_ZOOM_LEVEL      = 0x14279F0ULL;
constexpr uintptr_t OFF_BF1_FN_SET_PREF_ZOOM       = 0x1427A00ULL;
constexpr uintptr_t OFF_BF1_FN_OPEN_DOOR_POS       = 0x1609E20ULL;
constexpr uintptr_t OFF_BF1_FN_OPEN_DOOR_NEG       = 0x160A880ULL;
constexpr uint32_t  OFF_BF1_SQUAD_OFF_VAR          = 0x0347F988U;
constexpr uint32_t  OFF_BF1_ENTRY_SUB_OFF_VAR      = 0x34A5320U;

// Wave 3 (Hook P): Frostbite 步兵复活实体枚举、变换矩阵与三步部署提交偏移
constexpr uintptr_t OFF_BF1_ALT_SPAWN_TYPEINFO     = 0x03E317D0ULL;
constexpr uintptr_t OFF_BF1_ALT_SPAWN_VTABLE       = 0x02B537A8ULL;
constexpr uintptr_t OFF_BF1_CAPTURE_POINT_VTABLE   = 0x02CBD8F0ULL;
constexpr uintptr_t OFF_BF1_FN_ITER_INIT           = 0x00B14590ULL;
constexpr uintptr_t OFF_BF1_FN_ITER_NEXT           = 0x00D356F0ULL;
constexpr uintptr_t OFF_BF1_FN_GET_ENTITY_TRANSFORM= 0x00AFE650ULL;
constexpr uintptr_t OFF_BF1_FN_GET_SPAWN_PARENT    = 0x0157CBD0ULL;
constexpr uint32_t  OFF_BF1_DEPLOY_SUB_OFF_VAR     = 0x034A7158U;
constexpr uintptr_t OFF_BF1_FN_SELECT_SPAWN_ENTITY = 0x0158F3F0ULL;
constexpr uintptr_t OFF_BF1_FN_TRIGGER_DEPLOY      = 0x01590DB0ULL;
constexpr uintptr_t OFF_BF1_FN_DEPLOY_ON_SQUADMATE = 0x01590AA0ULL;

constexpr uint32_t SWITCH_MSG_TYPE_HASH            = 0xC67D277BU;
constexpr uint32_t SWITCH_MSG_ACTION_HASH          = 0x94F923A5U;
constexpr uint32_t OFF_SWITCH_MSG_SERVER_CONN      = 0x30U;
constexpr uint32_t OFF_SWITCH_MSG_TARGET_TEAM      = 0x48U;

// Sparta SwitchTeamResponseMessage 异步解锁前端换边按钮协议
constexpr uintptr_t OFF_BF1_SWITCH_RESP_VTABLE     = 0x02CF8180ULL;
constexpr uintptr_t OFF_BF1_FN_CONN_GET_PLAYER     = 0x00DA46F0ULL;
constexpr uintptr_t OFF_BF1_FN_CONN_SEND_MSG       = 0x00DA64A0ULL;
constexpr uintptr_t OFF_BF1_FN_MSG_CTOR            = 0x00E4FAD0ULL;
constexpr uintptr_t OFF_BF1_FN_MSG_DTOR            = 0x00E4FF10ULL;
constexpr uint32_t  SWITCH_RESP_CAT_HASH           = 0x802AE469U;
constexpr uint32_t  SWITCH_RESP_ACT_HASH           = 0xCAD89984U;
constexpr uint32_t  OFF_SWITCH_RESP_STATUS         = 0x4CU;
constexpr uint32_t  OFF_SWITCH_RESP_TEAM           = 0x50U;

// 引擎内对象字段偏移
constexpr uint32_t OFF_CP_UID                = 0x38U;
constexpr uint32_t OFF_CP_TEAM               = 0x1C34U;
constexpr uint32_t OFF_CP_SLOT_ID            = 0x1D08U;
constexpr uint32_t OFF_CP_SOLDIER            = 0x1D18U;
constexpr uint32_t OFF_CP_ENTRY_ID           = 0x1D30U;
constexpr uint32_t OFF_CP_SOLDIER_LIVE       = 0x1D38U;
constexpr uint32_t OFF_CP_ATTACHED_CTRL      = 0x1D58U;
constexpr uint32_t OFF_VEH_ENTRY_BEGIN       = 0x1C0U;
constexpr uint32_t OFF_VEH_ENTRY_END         = 0x1C8U;
constexpr uint32_t OFF_ENTRY_OCCUPANT        = 0xA8U;
constexpr uint32_t OFF_VEH_ENTITY_DATA       = 0x30U;
constexpr uint32_t OFF_VEH_DATA_ASSET_NAME   = 0x1D8U;
constexpr uint32_t OFF_CP_DEPLOY_READY       = 0x1DC0U;
constexpr uint32_t OFF_SQUAD_ID_REL          = 0x34U;
constexpr uint32_t OFF_SOLDIER_FWD           = 0x60U;
constexpr uint32_t OFF_SOLDIER_TEAM          = 0x154U;
constexpr uint32_t OFF_SOLDIER_HEALTH_COMP   = 0x210U;
constexpr uint32_t OFF_HEALTH_COMP_HP        = 0x20U;
constexpr uint32_t OFF_SOLDIER_WEAPONS_COMP  = 0x8E0U;
constexpr uint32_t OFF_WCOMP_VEC_BEGIN       = 0x7C0U;
constexpr uint32_t OFF_WCOMP_VEC_END         = 0x7C8U;
constexpr uint32_t OFF_CSW_CLIENT_WEAPON     = 0x288U;
constexpr uint32_t OFF_CW_WEAPON_FIRING      = 0x2F0U;
constexpr uint32_t OFF_WF_FIRING_DATA        = 0x130U;
constexpr uint32_t OFF_WF_CLIP               = 0x220U;
constexpr uint32_t OFF_WF_RESERVE            = 0x224U;
constexpr uint32_t OFF_WFD_FIRING_FUNC_DATA  = 0x10U;
constexpr uint32_t OFF_FFD_INITIAL_SPEED     = 0xA0U;
constexpr uint32_t OFF_FFD_PROJ_DATA         = 0xE0U;
constexpr uint32_t OFF_PROJ_GRAVITY          = 0x140U;
constexpr uint32_t OFF_ASSET_NAME_PTR        = 0x10U;

constexpr uint32_t OFF_CAP_OWNER             = 0x180U;
constexpr uint32_t OFF_CAP_PROGRESS          = 0x2ECU;
constexpr uint32_t OFF_CAP_FLAGS             = 0x2FCU;

// Wave 3 (Hook P): AlternativeSpawnEntity & CapturePointEntityData 实锤字段偏移与 +0x139 真实极性
constexpr uintptr_t OFF_ALT_SPAWN_NODE_OFFSET      = 0x90ULL;
constexpr uint32_t  OFF_ALT_SPAWN_TRANSFORM_COMP   = 0x28U;
constexpr uint32_t  OFF_ALT_SPAWN_DATA             = 0x30U;
constexpr uint32_t  OFF_ALT_SPAWN_TEAM             = 0x188U;
constexpr uint32_t  OFF_ALT_SPAWN_ENABLED          = 0x2BCU;
constexpr uint32_t  OFF_ALT_SPAWN_DATA_LOCAL_POS   = 0x50U;
constexpr uint32_t  OFF_ALT_SPAWN_DATA_USEABLE     = 0x17DU;
constexpr uint32_t  OFF_ALT_SPAWN_DATA_SPECIAL     = 0x1A9U;
constexpr uint32_t  OFF_CAP_ENTITY_DATA            = 0x30U;
constexpr uint32_t  OFF_CAP_HQ_ACTIVE              = 0x1B0U;
constexpr uint32_t  OFF_CAP_DATA_IS_CAPTURABLE     = 0x139U;
constexpr uint32_t  OFF_CAND_ALIVE                 = 0x20U;   // v0.5 实锤 (+146a04 / +1b13cf: +0x20 valid/alive 未移位)
constexpr uint32_t  OFF_WORLD_LOAD_STATE           = 0x28U;

constexpr uint32_t OFF_ENTRY_YAW_FLAG        = 0x4D0U;
constexpr uint32_t OFF_ENTRY_YAW_MASK        = 0x4DCU;
constexpr uint32_t OFF_ENTRY_YAW_VAL         = 0x4F0U;
constexpr uint32_t OFF_ENTRY_PITCH_VAL       = 0x4F4U;

// ============================================================================
// v0.5 SC710 (CombatState, stride 0x710, 0 变动) 实锤偏移
// ============================================================================
constexpr uint32_t OFF_CS_TARGET_PLAYER      = 0x4D8U;
constexpr uint32_t OFF_CS_TARGET_SOLDIER     = 0x4E0U;
constexpr uint32_t OFF_CS_CONTACT_SEC        = 0x4E8U;
constexpr uint32_t OFF_CS_YAW_DIFF_VALID     = 0x4FCU;
constexpr uint32_t OFF_CS_SEEN_TICK          = 0x528U;
constexpr uint32_t OFF_CS_LAST_FIRE          = 0x530U;
constexpr uint32_t OFF_CS_VISIBLE            = 0x550U;
constexpr uint32_t OFF_COMBAT_VISIBLE        = OFF_CS_VISIBLE;
constexpr uint32_t OFF_CS_ADS_TIMER          = 0x5F8U;
constexpr uint32_t OFF_CS_EFFECTIVE_MOVING   = 0x620U;
constexpr uint32_t OFF_CS_MOVE_ACTIVE_OUT    = 0x621U;
constexpr uint32_t OFF_CS_LAST_KNOWN_POS     = 0x678U;
constexpr uint32_t OFF_CS_BONE_AIM_POS       = 0x6C8U;
constexpr uint32_t OFF_CS_CONTACT_ROUNDS     = 0x6D8U;
constexpr uint32_t OFF_CS_LAST_FIRE_TICK     = 0x6F0U;
constexpr uint32_t OFF_CS_SHOT_CLEAR         = 0x708U;
constexpr uint32_t OFF_CS_RESIDUAL_QWORD     = 0x000U;
constexpr uint32_t OFF_CS_RESIDUAL_FLAG      = 0x4FCU;

// SupportState (v0.5 RVA 0x011A9A70 二级指针, stride 0x4C0)
constexpr uint32_t OFF_SUP_TASK_TARGET_PLAYER  = 0x08U;
constexpr uint32_t OFF_SUP_TASK_TARGET_SOLDIER = 0x10U;
constexpr uint32_t OFF_SUP_KIND                = 0x18U;
constexpr uint32_t OFF_SUP_PHASE               = 0x20U;
constexpr uint32_t OFF_SUP_SCAN_NEXT           = 0x28U;
constexpr uint32_t OFF_SUP_TASK_START_TICK     = 0x38U;
constexpr uint32_t OFF_SUP_CD_REVIVE           = 0x70U;
constexpr uint32_t OFF_SUP_CD_HEAL             = 0x78U;
constexpr uint32_t OFF_SUP_CD_AMMO             = 0x80U;
constexpr uint32_t OFF_SUP_CD_REPAIR           = 0x88U;
constexpr uint32_t OFF_SUP_CD_FLARE            = 0x90U;
constexpr uint32_t OFF_SUP_TARGET_POS          = 0xA0U;
constexpr uint32_t OFF_SUP_AMMO_CONSUMED       = 0xC8U;
constexpr uint32_t OFF_SUP_MOVE_ACTIVE         = 0x400U;

// ArmorResponse (v0.5 RVA 0x00AAA958 二级指针, stride 0x458)
constexpr uint32_t OFF_ARMOR_TARGET_VEH        = 0x08U;
constexpr uint32_t OFF_ARMOR_TARGET            = 0x18U;
constexpr uint32_t OFF_ARMOR_SCAN_NEXT         = 0x90U;
constexpr uint32_t OFF_ARMOR_EQUIPPED_TICK     = 0xA0U;
constexpr uint32_t OFF_ARMOR_SWITCH_CD         = 0xA8U;
constexpr uint32_t OFF_ARMOR_NEED_SWITCHBACK   = 0x3E9U;
constexpr uint32_t OFF_ARMOR_HAND_GRENADE_ACT  = 0x3ECU;
constexpr uint32_t OFF_ARMOR_ACTION            = 0x450U;

// DoorTransit (v0.5 RVA 0x07959110, stride 0x68)
constexpr uint32_t OFF_DT_SOLDIER            = 0x00U;
constexpr uint32_t OFF_DT_DOOR_ENTITY        = 0x08U;
constexpr uint32_t OFF_DT_PHASE              = 0x1CU;

// DoorArray (v0.5 RVA 0x026DEB28 二级指针, count @ 0x07CFFA18, stride 0xC0)
constexpr size_t   STRIDE_V04_DOOR_ENTRY     = 0xC0;
constexpr uint32_t OFF_V04_DOOR_ENTITY       = 0x00U;
constexpr uint32_t OFF_V04_DOOR_POS_X        = 0x18U;
constexpr uint32_t OFF_V04_DOOR_POS_Z        = 0x20U;
constexpr uint32_t OFF_V04_DOOR_POS_Y        = 0x78U;
constexpr uint32_t OFF_V04_DOOR_NEXT_TICK    = 0xA8U;
constexpr uint32_t OFF_V04_DOOR_VALID        = 0xB8U;
constexpr uint32_t OFF_V04_DOOR_ENT_STATE    = 0xF0U;
constexpr uint32_t OFF_V04_DOOR_ENT_INTERACT = 0x151U;
constexpr uint32_t OFF_V04_DOOR_ENT_LOCKED   = 0x154U;

// DotSnapshot (v0.5 RVA 0x07951100, count @ 0x07C2ED00, Refresh @ 0x00147EC0, stride 0x40)
constexpr uint32_t OFF_DOT_POS               = 0x18U;
constexpr uint32_t OFF_DOT_RADIUS            = 0x24U;
constexpr uint32_t OFF_DOT_SUPPRESSION       = 0x28U;
constexpr uint32_t OFF_DOT_DAMAGE            = 0x2CU;
constexpr uint32_t OFF_DOT_INFINITE          = 0x38U;

// GetGrenadeInfo (v0.5 RVA 0x001314C0) 输出缓冲区偏移 (0x30 bytes)
constexpr uint32_t OFF_GI_CSW                = 0x00U;
constexpr uint32_t OFF_GI_PROJ_DATA          = 0x08U;
constexpr uint32_t OFF_GI_SPEED_X            = 0x10U;
constexpr uint32_t OFF_GI_SPEED_Y            = 0x14U;
constexpr uint32_t OFF_GI_SPEED_Z            = 0x18U;
constexpr uint32_t OFF_GI_GRAVITY            = 0x1CU;
constexpr uint32_t OFF_GI_CLIP               = 0x20U;
constexpr uint32_t OFF_GI_RESERVE            = 0x24U;
constexpr uint32_t OFF_GI_GTYPE              = 0x28U;

// ============================================================================
// misaka v0.5 DINPUT8.dll 全量实锤 RVA（V05-BINARY-DIFF-AUDIT.md §2.2 一手取证）
// ============================================================================
constexpr uintptr_t RVA_V05_BF1_EXE_BASE           = 0x004EFAB8ULL; // +0e9269 实锤
constexpr uintptr_t RVA_V05_GLOBAL_TICK            = 0x07CFCDA0ULL; // +0e9257 Hook A_lite 实锤
constexpr uintptr_t RVA_V05_TICK_GENERATION        = 0x07931C48ULL; // +0e94c5 / +1ce5e9 实锤
constexpr uintptr_t RVA_V05_TRANSITION_FLAG        = 0x075C0300ULL; // +0d7808 / +0d7873 实锤
constexpr uintptr_t RVA_V05_OPS_MODE_WORD          = 0x07D2C678ULL; // +0d44f9 实锤
constexpr uintptr_t RVA_V05_DEDICATED_CLIENT_ROLE  = 0x00441A8CULL; // +0e9378 v0.5 新增纯客户端跳过标志

constexpr uintptr_t RVA_V05_BOT_COUNT              = 0x075B66DCULL; // +18d236 Hook O 实锤
constexpr uintptr_t RVA_V05_NATIVE_BOT_CAP         = 0x075B8930ULL; // +0e9a10 Hook S 实锤
constexpr uintptr_t RVA_V05_BOT_TEAM_ARRAY         = 0x075BD2D0ULL; // +0e9525 / +0e9897 实锤
constexpr uintptr_t RVA_V05_CLIENT_PLAYER_PTRS     = 0x075BFB00ULL; // +0e94f2 / +1ce652 实锤
constexpr uintptr_t RVA_V05_BOT_CLASS_ARRAY        = 0x078D29E0ULL; // +0e777f SelectSpawn 实锤
constexpr uintptr_t RVA_V05_SNIPER_CACHE_ARRAY     = 0x07D7B580ULL; // +12ac9f 实锤
constexpr uintptr_t RVA_V05_BOT_RANK_TABLE         = 0x07C19700ULL; // +0dc709 实锤
constexpr uintptr_t RVA_V05_WEAPON_ASSET_TABLE     = 0x07D1F3B0ULL; // +12acb7 实锤

constexpr uintptr_t RVA_V05_BOTNAV_PTR             = 0x0109D468ULL; // 二级指针, stride 0x3630 (+1ce604 实锤)
constexpr uintptr_t RVA_V05_SC710_PTR              = 0x00DDF460ULL; // 二级指针, stride 0x710 (+1de28e 实锤)
constexpr uintptr_t RVA_V05_COMBAT_STATE_PTR       = 0x00868BA8ULL; // 二级指针, stride 0x208 (+1ce612 实锤)
constexpr uintptr_t RVA_V05_GRENADE_STATE_PTR      = 0x010A9170ULL; // 二级指针, stride 0x48
constexpr uintptr_t RVA_V05_ENTRY_INPUT_ARRAY      = 0x0776F360ULL; // stride 0x1000 (+0e9f5d 实锤)
constexpr uintptr_t RVA_V05_CANDIDATE_ARRAY        = 0x0791D0D0ULL; // stride 0x48 (+146a1c / +12187c 实锤)
constexpr uintptr_t RVA_V05_CANDIDATE_COUNT        = 0x075C1360ULL; // +1469ed / +12189d 实锤
constexpr uintptr_t RVA_V05_DOOR_TRANSIT_ARRAY     = 0x07959110ULL; // stride 0x68 (+1da085 实锤)
constexpr uintptr_t RVA_V05_SUPPORT_TASK_ARRAY     = 0x07937BB0ULL; // +1414f8 实锤
constexpr uintptr_t RVA_V05_SUPPORT_STATE_PTR      = 0x011A9A70ULL; // 二级指针, stride 0x4C0
constexpr uintptr_t RVA_V05_ARMOR_RESPONSE_PTR     = 0x00AAA958ULL; // 二级指针, stride 0x458
constexpr uintptr_t RVA_V05_VEHICLE_APPROACH_PTR   = 0x00EFC8D0ULL; // 二级指针, stride 0x940
constexpr uintptr_t RVA_V05_SMOKE_BOOST_FLAG       = 0x075B67F0ULL; // +12ad4e 实锤
constexpr uintptr_t RVA_V05_DOOR_COUNT             = 0x07CFFA18ULL; // +0f73f0 实锤
constexpr uintptr_t RVA_V05_DOOR_ARRAY_PTR         = 0x026DEB28ULL; // 二级指针, stride 0xC0 (+105b39 实锤)
constexpr uintptr_t RVA_V05_DOT_COUNT              = 0x07C2ED00ULL; // +1480fa / +1486eb 实锤
constexpr uintptr_t RVA_V05_DOT_SNAPSHOT           = 0x07951100ULL; // +147f40 / +1481f4 实锤
constexpr uintptr_t RVA_V05_BOT_RAY_BUDGET_ARR     = 0x07927830ULL; // +124fd6 实锤
constexpr uintptr_t RVA_V05_GLOBAL_RAY_BUDGET      = 0x07894550ULL; // +124fc3 实锤
constexpr uintptr_t RVA_V05_EXTRA_LINK_BUCKETS     = 0x0754EF30ULL; // +04dea6 实锤 (原 terrain_map.cpp 硬编码抽离)
constexpr uintptr_t RVA_V05_EXTRA_LINK_POOL        = 0x07552F30ULL; // +04decb 实锤 (原 terrain_map.cpp 硬编码抽离)

constexpr uintptr_t RVA_V05_GOAL_COUNT             = 0x075C1394ULL; // +15436b 实锤
constexpr uintptr_t RVA_V05_GOAL_ARRAY             = 0x003B8EB0ULL; // +1191b1 & +1a9665 实锤
constexpr uintptr_t RVA_V05_TEAM_GOAL_MASK_FALL    = 0x003BA8F0ULL; // +103d61 / +1dafe9 实锤
constexpr uintptr_t RVA_V05_TEAM1_GOAL_MASK        = 0x003BA900ULL; // +0fd984 / +106035 实锤
constexpr uintptr_t RVA_V05_TEAM2_GOAL_MASK        = 0x003BA908ULL; // +1d51f2 实锤
constexpr uintptr_t RVA_V05_SQUAD_POS_Z            = 0x003EEC24ULL; // +1a9651 Hook I2 实锤
constexpr uintptr_t RVA_V05_OPS_SECTOR_MGR_PTR     = 0x026DEB38ULL; // +0e74d8 & +15433f 实锤

constexpr uintptr_t RVA_V05_BOT_SPAWN_EPOCH        = 0x0776D510ULL; // +0e9572 & +1ce68b 实锤
constexpr uintptr_t RVA_V05_LAST_SPAWN_SOLDIER     = 0x07C395A0ULL; // +0e954a 实锤
constexpr uintptr_t RVA_V05_LAST_CHOSEN_SPAWN_ENT  = 0x075B7110ULL; // +0e9586 实锤
constexpr uintptr_t RVA_V05_LAST_DEPLOY_SUBMIT_TICK= 0x0776CD00ULL; // +0e959a 实锤
constexpr uintptr_t RVA_V05_NEXT_DEPLOY_TICK       = 0x07BC0090ULL; // +0e955e & +0e77b1 实锤
constexpr uintptr_t RVA_V05_BOT_LOADOUT_READY      = 0x07D021E0ULL; // +0e953a 实锤
constexpr uintptr_t RVA_V05_NEXT_SPAWNGROUP_TICK   = 0x07D0A230ULL; // +0e95ae 实锤
constexpr uintptr_t RVA_V05_PENDING_VEH_SPAWN_REQ  = 0x07D18C70ULL; // +1d8455 实锤
constexpr uintptr_t RVA_V05_PRECACHE_SPAWN_PTR     = 0x00E9C3E8ULL; // +0e742c 实锤

// DINPUT8.dll 内部原生辅助函数 RVA (v0.5 1:1 实锤)
constexpr uintptr_t RVA_V05_FN_SAFE_READ_U8        = 0x00226F80ULL;
constexpr uintptr_t RVA_V05_FN_SAFE_READ_PTR64     = 0x00227000ULL;
constexpr uintptr_t RVA_V05_FN_SAFE_READ_I32       = 0x00241D40ULL;
constexpr uintptr_t RVA_V05_FN_SAFE_READ_F32       = 0x00242010ULL;
constexpr uintptr_t RVA_V05_FN_SAFE_READ_VEC3      = 0x00242CA0ULL;
constexpr uintptr_t RVA_V05_FN_BOT_RAYCAST_CLEAR   = 0x00123E70ULL;
constexpr uintptr_t RVA_V05_FN_GET_SOLDIER_POS     = 0x000ED7C0ULL;
constexpr uintptr_t RVA_V05_FN_SET_BIPOD_INPUT     = 0x00141C50ULL;
constexpr uintptr_t RVA_V05_FN_GET_BIPOD_STATE     = 0x00141D10ULL;
constexpr uintptr_t RVA_V05_FN_GET_GRENADE_INFO    = 0x001314C0ULL;
constexpr uintptr_t RVA_V05_FN_GET_BOT_POSE        = 0x00137760ULL;
constexpr uintptr_t RVA_V05_FN_SET_BOT_POSE        = 0x00139F00ULL;
constexpr uintptr_t RVA_V05_FN_REFRESH_DOT_SNAP    = 0x00147EC0ULL;
constexpr uintptr_t RVA_V05_FN_DOOR_CHOOSE_DIR     = 0x000F42B0ULL;
constexpr uintptr_t RVA_V05_FN_GET_RETREAT_SLOT    = 0x00164650ULL;
constexpr uintptr_t RVA_V05_FN_POINT_IN_POLYS      = 0x001647D0ULL;
constexpr uintptr_t RVA_V05_FN_IN_ACTIVE_ZONE      = 0x000EC410ULL;
constexpr uintptr_t RVA_V05_FN_IN_CAPTURE_ZONE     = 0x00107B50ULL;
constexpr uintptr_t RVA_V05_FN_GET_PLAYER_SQUAD_ID = 0x000D22D0ULL;
constexpr uintptr_t RVA_V05_FN_GET_SPAWN_PARENT_CP = 0x0016BF20ULL;
constexpr uintptr_t RVA_V05_FN_GET_SPAWN_POS_SNAP  = 0x0016C120ULL;
constexpr uintptr_t RVA_V05_FN_IS_HQ_SPAWN_VALID   = 0x0016C210ULL;
constexpr uintptr_t RVA_V05_FN_GET_SPAWN_EXACT_POS = 0x0016C810ULL;
constexpr uintptr_t RVA_V05_FN_IS_SPAWN_VALID_TEAM = 0x0017A110ULL;
constexpr uintptr_t RVA_V05_FN_IS_SPAWN_BLOCKED    = 0x001951B0ULL;

// Hook O 调用点返回地址 4 点白名单 (原 brain_core.cpp:6387 硬编码抽离, v0.5 逐指令实锤)
constexpr uintptr_t RVA_V05_HOOK_O_RET_0           = 0x00125844ULL; // 对应 v0.4 0x000EA754
constexpr uintptr_t RVA_V05_HOOK_O_RET_1           = 0x00125AD2ULL; // 对应 v0.4 0x000EA9E2
constexpr uintptr_t RVA_V05_HOOK_O_RET_2           = 0x000ECD58ULL; // 对应 v0.4 0x000B2AF8
constexpr uintptr_t RVA_V05_HOOK_O_RET_3           = 0x00242C3FULL; // 对应 v0.4 0x001E7DFF

// ============================================================================
// 跨模块源码零摩擦兼容别名（将既有 RVA_V04_* / RVA_* 100% 绑定至 v0.5 真值）
// ============================================================================
constexpr uintptr_t RVA_V04_BF1_EXE_BASE           = RVA_V05_BF1_EXE_BASE;
constexpr uintptr_t RVA_V04_GLOBAL_TICK            = RVA_V05_GLOBAL_TICK;
constexpr uintptr_t RVA_V04_TICK_GENERATION        = RVA_V05_TICK_GENERATION;
constexpr uintptr_t RVA_V04_BOT_COUNT              = RVA_V05_BOT_COUNT;
constexpr uintptr_t RVA_V04_BOT_TEAM_ARRAY         = RVA_V05_BOT_TEAM_ARRAY;
constexpr uintptr_t RVA_V04_CLIENT_PLAYER_PTRS     = RVA_V05_CLIENT_PLAYER_PTRS;
constexpr uintptr_t RVA_V04_BOT_CLASS_ARRAY        = RVA_V05_BOT_CLASS_ARRAY;
constexpr uintptr_t RVA_V04_SNIPER_CACHE_ARRAY     = RVA_V05_SNIPER_CACHE_ARRAY;
constexpr uintptr_t RVA_V04_BOTNAV_PTR             = RVA_V05_BOTNAV_PTR;
constexpr uintptr_t RVA_V04_SC710_PTR              = RVA_V05_SC710_PTR;
constexpr uintptr_t RVA_V04_GRENADE_STATE_PTR      = RVA_V05_GRENADE_STATE_PTR;
constexpr uintptr_t RVA_V04_ENTRY_INPUT_ARRAY      = RVA_V05_ENTRY_INPUT_ARRAY;
constexpr uintptr_t RVA_V04_CANDIDATE_ARRAY        = RVA_V05_CANDIDATE_ARRAY;
constexpr uintptr_t RVA_V04_CANDIDATE_COUNT        = RVA_V05_CANDIDATE_COUNT;
constexpr uintptr_t RVA_V04_WEAPON_ASSET_TABLE     = RVA_V05_WEAPON_ASSET_TABLE;
constexpr uintptr_t RVA_V04_DOOR_TRANSIT_ARRAY     = RVA_V05_DOOR_TRANSIT_ARRAY;
constexpr uintptr_t RVA_V04_SUPPORT_TASK_ARRAY     = RVA_V05_SUPPORT_TASK_ARRAY;
constexpr uintptr_t RVA_V04_SUPPORT_STATE_PTR      = RVA_V05_SUPPORT_STATE_PTR;
constexpr uintptr_t RVA_V04_ARMOR_RESPONSE_PTR     = RVA_V05_ARMOR_RESPONSE_PTR;
constexpr uintptr_t RVA_V04_VEHICLE_APPROACH_PTR   = RVA_V05_VEHICLE_APPROACH_PTR;
constexpr uintptr_t RVA_V04_SMOKE_BOOST_FLAG       = RVA_V05_SMOKE_BOOST_FLAG;
constexpr uintptr_t RVA_V04_BOT_RANK_TABLE         = RVA_V05_BOT_RANK_TABLE;
constexpr uintptr_t RVA_V04_DOOR_COUNT             = RVA_V05_DOOR_COUNT;
constexpr uintptr_t RVA_V04_DOOR_ARRAY_PTR         = RVA_V05_DOOR_ARRAY_PTR;
constexpr uintptr_t RVA_V04_FN_DOOR_CHOOSE_DIR     = RVA_V05_FN_DOOR_CHOOSE_DIR;
constexpr uintptr_t RVA_V04_DOT_COUNT              = RVA_V05_DOT_COUNT;
constexpr uintptr_t RVA_V04_DOT_SNAPSHOT           = RVA_V05_DOT_SNAPSHOT;
constexpr uintptr_t RVA_V04_BOT_RAY_BUDGET_ARR     = RVA_V05_BOT_RAY_BUDGET_ARR;
constexpr uintptr_t RVA_V04_GLOBAL_RAY_BUDGET      = RVA_V05_GLOBAL_RAY_BUDGET;
constexpr uintptr_t RVA_V04_GOAL_COUNT             = RVA_V05_GOAL_COUNT;
constexpr uintptr_t RVA_V04_GOAL_ARRAY             = RVA_V05_GOAL_ARRAY;
constexpr uintptr_t RVA_V04_TEAM_GOAL_MASK_FALL    = RVA_V05_TEAM_GOAL_MASK_FALL;
constexpr uintptr_t RVA_V04_TEAM1_GOAL_MASK        = RVA_V05_TEAM1_GOAL_MASK;
constexpr uintptr_t RVA_V04_TEAM2_GOAL_MASK        = RVA_V05_TEAM2_GOAL_MASK;

constexpr uintptr_t RVA_V04_FN_SAFE_READ_U8        = RVA_V05_FN_SAFE_READ_U8;
constexpr uintptr_t RVA_V04_FN_SAFE_READ_PTR64     = RVA_V05_FN_SAFE_READ_PTR64;
constexpr uintptr_t RVA_V04_FN_SAFE_READ_I32       = RVA_V05_FN_SAFE_READ_I32;
constexpr uintptr_t RVA_V04_FN_SAFE_READ_F32       = RVA_V05_FN_SAFE_READ_F32;
constexpr uintptr_t RVA_V04_FN_SAFE_READ_VEC3      = RVA_V05_FN_SAFE_READ_VEC3;
constexpr uintptr_t RVA_V04_FN_BOT_RAYCAST_CLEAR   = RVA_V05_FN_BOT_RAYCAST_CLEAR;
constexpr uintptr_t RVA_V04_FN_GET_SOLDIER_POS     = RVA_V05_FN_GET_SOLDIER_POS;
constexpr uintptr_t RVA_V04_FN_SET_BIPOD_INPUT     = RVA_V05_FN_SET_BIPOD_INPUT;
constexpr uintptr_t RVA_V04_FN_GET_BIPOD_STATE     = RVA_V05_FN_GET_BIPOD_STATE;
constexpr uintptr_t RVA_V04_FN_GET_GRENADE_INFO    = RVA_V05_FN_GET_GRENADE_INFO;
constexpr uintptr_t RVA_V04_FN_GET_BOT_POSE        = RVA_V05_FN_GET_BOT_POSE;
constexpr uintptr_t RVA_V04_FN_SET_BOT_POSE        = RVA_V05_FN_SET_BOT_POSE;
constexpr uintptr_t RVA_V04_FN_REFRESH_DOT_SNAP    = RVA_V05_FN_REFRESH_DOT_SNAP;

constexpr uintptr_t RVA_V04_OPS_SECTOR_MGR_PTR     = RVA_V05_OPS_SECTOR_MGR_PTR;
constexpr uintptr_t RVA_V04_OPS_MODE_WORD          = RVA_V05_OPS_MODE_WORD;
constexpr uintptr_t RVA_V04_CLASS_TABLE            = RVA_V05_BOT_CLASS_ARRAY;
constexpr uintptr_t RVA_BF1_WORLD_PTR              = 0x039C62E8ULL;
constexpr uintptr_t RVA_V04_FN_GET_RETREAT_SLOT    = RVA_V05_FN_GET_RETREAT_SLOT;
constexpr uintptr_t RVA_V04_FN_POINT_IN_POLYS      = RVA_V05_FN_POINT_IN_POLYS;
constexpr uintptr_t RVA_V04_FN_IN_ACTIVE_ZONE      = RVA_V05_FN_IN_ACTIVE_ZONE;
constexpr uintptr_t RVA_V04_FN_IN_CAPTURE_ZONE     = RVA_V05_FN_IN_CAPTURE_ZONE;
constexpr uint32_t  OFF_OPSMGR_WORLD               = 0x0008U;
constexpr uint32_t  OFF_OPSMGR_DEF_TEAM            = 0x0810U;
constexpr uint32_t  OFF_OPSMGR_CURR_POLY_CNT       = 0x081CU;
constexpr uint32_t  OFF_OPSMGR_PREV_POLY_CNT       = 0x0820U;
constexpr uint32_t  OFF_OPSMGR_CURR_POLYS          = 0x0830U;
constexpr uint32_t  OFF_OPSMGR_PREV_POLYS          = 0x8970U;
constexpr uint32_t  OFF_OPSMGR_RETREAT_ACTIVE      = 0x082CU;
constexpr uint32_t  OFF_OPSMGR_BYPASS_POLY         = 0x082DU;
constexpr uint32_t  OFF_CP_VEH_ATTACH              = 0x1D38U;

constexpr uintptr_t RVA_V04_BOT_SPAWN_EPOCH        = RVA_V05_BOT_SPAWN_EPOCH;
constexpr uintptr_t RVA_V04_LAST_SPAWN_SOLDIER     = RVA_V05_LAST_SPAWN_SOLDIER;
constexpr uintptr_t RVA_V04_LAST_CHOSEN_SPAWN_ENT  = RVA_V05_LAST_CHOSEN_SPAWN_ENT;
constexpr uintptr_t RVA_V04_LAST_DEPLOY_SUBMIT_TICK= RVA_V05_LAST_DEPLOY_SUBMIT_TICK;
constexpr uintptr_t RVA_V04_NEXT_DEPLOY_TICK       = RVA_V05_NEXT_DEPLOY_TICK;
constexpr uintptr_t RVA_V04_BOT_LOADOUT_READY      = RVA_V05_BOT_LOADOUT_READY;
constexpr uintptr_t RVA_V04_NEXT_SPAWNGROUP_TICK   = RVA_V05_NEXT_SPAWNGROUP_TICK;
constexpr uintptr_t RVA_V04_PENDING_VEH_SPAWN_REQ  = RVA_V05_PENDING_VEH_SPAWN_REQ;
constexpr uintptr_t RVA_V04_PRECACHE_SPAWN_PTR     = RVA_V05_PRECACHE_SPAWN_PTR;
constexpr uintptr_t RVA_V04_FN_GET_PLAYER_SQUAD_ID = RVA_V05_FN_GET_PLAYER_SQUAD_ID;
constexpr uintptr_t RVA_V04_FN_GET_SPAWN_PARENT_CP = RVA_V05_FN_GET_SPAWN_PARENT_CP;
constexpr uintptr_t RVA_V04_FN_GET_PARENT_CP       = RVA_V05_FN_GET_SPAWN_PARENT_CP;
constexpr uintptr_t RVA_V04_FN_GET_SPAWN_POS_SNAP  = RVA_V05_FN_GET_SPAWN_POS_SNAP;
constexpr uintptr_t RVA_V04_FN_IS_HQ_SPAWN_VALID   = RVA_V05_FN_IS_HQ_SPAWN_VALID;
constexpr uintptr_t RVA_V04_FN_IS_HQ_VALID         = RVA_V05_FN_IS_HQ_SPAWN_VALID;
constexpr uintptr_t RVA_V04_FN_GET_SPAWN_EXACT_POS = RVA_V05_FN_GET_SPAWN_EXACT_POS;
constexpr uintptr_t RVA_V04_FN_IS_SPAWN_VALID_TEAM = RVA_V05_FN_IS_SPAWN_VALID_TEAM;
constexpr uintptr_t RVA_V04_FN_IS_SPAWN_VALID      = RVA_V05_FN_IS_SPAWN_VALID_TEAM;
constexpr uintptr_t RVA_V04_FN_IS_SPAWN_BLOCKED    = RVA_V05_FN_IS_SPAWN_BLOCKED;
constexpr uintptr_t RVA_V04_FN_IS_SPAWN_UNSAFE     = RVA_V05_FN_IS_SPAWN_BLOCKED;

constexpr uintptr_t RVA_BF1_EXE_BASE_PTR           = RVA_V05_BF1_EXE_BASE;
constexpr uintptr_t RVA_NOW_TICK                   = RVA_V05_GLOBAL_TICK;
constexpr uintptr_t RVA_GENERATION                 = RVA_V05_TICK_GENERATION;
constexpr uintptr_t RVA_TICK_GENERATION            = RVA_V05_TICK_GENERATION;
constexpr uintptr_t RVA_BOT_COUNT                  = RVA_V05_BOT_COUNT;
constexpr uintptr_t RVA_BOT_TEAM_ARRAY             = RVA_V05_BOT_TEAM_ARRAY;
constexpr uintptr_t RVA_CLIENT_PLAYER_PTRS         = RVA_V05_CLIENT_PLAYER_PTRS;
constexpr uintptr_t RVA_CANDIDATE_ARRAY            = RVA_V05_CANDIDATE_ARRAY;
constexpr uintptr_t RVA_ENTITY_COUNT               = RVA_V05_CANDIDATE_COUNT;
constexpr uintptr_t RVA_WEAPON_ASSET_TABLE         = RVA_V05_WEAPON_ASSET_TABLE;
constexpr uintptr_t RVA_ENTRY_INPUT_ARRAY          = RVA_V05_ENTRY_INPUT_ARRAY;
constexpr uintptr_t RVA_COMBAT_STATE_ARRAY         = RVA_V05_SC710_PTR;
constexpr uintptr_t RVA_GRENADE_STATE_ARRAY        = RVA_V05_GRENADE_STATE_PTR;
constexpr uintptr_t RVA_GOAL_COUNT                 = RVA_V05_GOAL_COUNT;
constexpr uintptr_t RVA_GOAL_ARRAY                 = RVA_V05_GOAL_ARRAY;
constexpr uintptr_t RVA_TEAM1_GOAL_MASK            = RVA_V05_TEAM1_GOAL_MASK;
constexpr uintptr_t RVA_TEAM2_GOAL_MASK            = RVA_V05_TEAM2_GOAL_MASK;
constexpr uintptr_t RVA_FN_GET_SOLDIER_POS         = RVA_V05_FN_GET_SOLDIER_POS;
constexpr uintptr_t RVA_FN_GET_ACTIVE_WEAPON       = 0ULL;
constexpr uintptr_t RVA_VEHICLE_COUNT              = 0ULL;
constexpr uintptr_t RVA_VEHICLE_ARRAY              = 0ULL;
constexpr uintptr_t RVA_VEHICLE_APPROACH_ARRAY     = 0ULL;
constexpr uintptr_t RVA_HUMAN_ONLINE_ID            = 0ULL;
constexpr uintptr_t RVA_GAME_MODE                  = RVA_V05_OPS_MODE_WORD;
constexpr uintptr_t RVA_TRANSITION_FLAG            = RVA_V05_TRANSITION_FLAG;
constexpr uintptr_t RVA_NATIVE_BOT_CAP             = RVA_V05_NATIVE_BOT_CAP;
constexpr uintptr_t RVA_BOT_RANK_TABLE             = RVA_V05_BOT_RANK_TABLE;
constexpr uintptr_t RVA_DOT_COUNT                  = RVA_V05_DOT_COUNT;
constexpr uintptr_t RVA_DOT_SNAPSHOT               = RVA_V05_DOT_SNAPSHOT;

// ============================================================================
// 面向 v0.6+ 免重编演进的运行时数据驱动 ABI 配置表 (Brain_GetAbiConfig 导出)
// 默认编译期即填入 v0.5 全量实锤真值；后续小版本更新可由加载器注入期热覆写
// ============================================================================
constexpr uint32_t MISAKA_ABI_MAGIC   = 0x41424935U; // 'ABI5'
constexpr uint32_t MISAKA_ABI_VERSION = 1U;

#pragma pack(push, 8)
struct MisakaAbiConfig {
    uint32_t magic;                      // +0x000: 'ABI5'
    uint32_t version;                    // +0x004: 1
    uint32_t bot_nav_stride;             // +0x008: 0x3630
    uint32_t candidate_stride;           // +0x00C: 0x48
    int32_t  bot_nav_pre_delta;          // +0x010: 相对 v0.5 BotNav (+0x2070) 的额外前缀字节偏移 (默认 0)
    uint32_t combat_state_stride;        // +0x014: 0x710

    uint64_t rva_bf1_exe_base;           // +0x018
    uint64_t rva_global_tick;            // +0x020
    uint64_t rva_tick_generation;        // +0x028
    uint64_t rva_transition_flag;        // +0x030
    uint64_t rva_ops_mode_word;          // +0x038
    uint64_t rva_dedicated_client_role;  // +0x040

    uint64_t rva_bot_count;              // +0x048
    uint64_t rva_native_bot_cap;         // +0x050
    uint64_t rva_bot_team_array;         // +0x058
    uint64_t rva_client_player_ptrs;     // +0x060
    uint64_t rva_bot_class_array;        // +0x068
    uint64_t rva_sniper_cache_array;     // +0x070
    uint64_t rva_bot_rank_table;         // +0x078
    uint64_t rva_weapon_asset_table;     // +0x080

    uint64_t rva_botnav_ptr;             // +0x088
    uint64_t rva_sc710_ptr;              // +0x090
    uint64_t rva_grenade_state_ptr;      // +0x098
    uint64_t rva_entry_input_array;      // +0x0A0
    uint64_t rva_candidate_array;        // +0x0A8
    uint64_t rva_candidate_count;        // +0x0B0
    uint64_t rva_door_transit_array;     // +0x0B8
    uint64_t rva_support_state_ptr;      // +0x0C0
    uint64_t rva_armor_response_ptr;     // +0x0C8
    uint64_t rva_vehicle_approach_ptr;   // +0x0D0
    uint64_t rva_smoke_boost_flag;       // +0x0D8
    uint64_t rva_door_count;             // +0x0E0
    uint64_t rva_door_array_ptr;         // +0x0E8
    uint64_t rva_dot_count;              // +0x0F0
    uint64_t rva_dot_snapshot;           // +0x0F8
    uint64_t rva_bot_ray_budget_arr;     // +0x100
    uint64_t rva_global_ray_budget;      // +0x108
    uint64_t rva_extra_link_buckets;     // +0x110
    uint64_t rva_extra_link_pool;        // +0x118

    uint64_t rva_goal_count;             // +0x120
    uint64_t rva_goal_array;             // +0x128
    uint64_t rva_team_goal_mask_fall;    // +0x130
    uint64_t rva_team1_goal_mask;        // +0x138
    uint64_t rva_team2_goal_mask;        // +0x140
    uint64_t rva_ops_sector_mgr_ptr;     // +0x148
    uint64_t rva_bot_spawn_epoch;        // +0x150

    uint64_t fn_safe_read_u8;            // +0x158
    uint64_t fn_safe_read_ptr64;         // +0x160
    uint64_t fn_safe_read_i32;           // +0x168
    uint64_t fn_safe_read_f32;           // +0x170
    uint64_t fn_safe_read_vec3;          // +0x178
    uint64_t fn_bot_raycast_clear;       // +0x180
    uint64_t fn_get_soldier_pos;         // +0x188
    uint64_t fn_set_bipod_input;         // +0x190
    uint64_t fn_get_bipod_state;         // +0x198
    uint64_t fn_get_grenade_info;        // +0x1A0
    uint64_t fn_get_bot_pose;            // +0x1A8
    uint64_t fn_set_bot_pose;            // +0x1B0
    uint64_t fn_refresh_dot_snap;        // +0x1B8
    uint64_t fn_door_choose_dir;         // +0x1C0
    uint64_t fn_get_retreat_slot;        // +0x1C8
    uint64_t fn_point_in_polys;          // +0x1D0
    uint64_t fn_in_active_zone;          // +0x1D8
    uint64_t fn_in_capture_zone;         // +0x1E0
    uint64_t fn_get_player_squad_id;     // +0x1E8
    uint64_t fn_get_spawn_parent_cp;     // +0x1F0
    uint64_t fn_is_hq_spawn_valid;       // +0x1F8
    uint64_t fn_get_spawn_exact_pos;     // +0x200
    uint64_t fn_is_spawn_valid_team;     // +0x208
    uint64_t fn_is_spawn_blocked;        // +0x210

    uint64_t hook_o_ret_whitelist[4];    // +0x218..+0x237
};
#pragma pack(pop)

static_assert(sizeof(MisakaAbiConfig) == 0x238, "MisakaAbiConfig size must be 0x238");

constexpr MisakaAbiConfig MakeDefaultV05MisakaAbi() noexcept {
    MisakaAbiConfig c{};
    c.magic                     = MISAKA_ABI_MAGIC;
    c.version                   = MISAKA_ABI_VERSION;
    c.bot_nav_stride            = static_cast<uint32_t>(STRIDE_BOT_NAV);
    c.candidate_stride          = static_cast<uint32_t>(STRIDE_CANDIDATE_ENTRY);
    c.bot_nav_pre_delta         = 0;
    c.combat_state_stride       = static_cast<uint32_t>(STRIDE_COMBAT_STATE);

    c.rva_bf1_exe_base          = RVA_V05_BF1_EXE_BASE;
    c.rva_global_tick           = RVA_V05_GLOBAL_TICK;
    c.rva_tick_generation       = RVA_V05_TICK_GENERATION;
    c.rva_transition_flag       = RVA_V05_TRANSITION_FLAG;
    c.rva_ops_mode_word         = RVA_V05_OPS_MODE_WORD;
    c.rva_dedicated_client_role = RVA_V05_DEDICATED_CLIENT_ROLE;

    c.rva_bot_count             = RVA_V05_BOT_COUNT;
    c.rva_native_bot_cap        = RVA_V05_NATIVE_BOT_CAP;
    c.rva_bot_team_array        = RVA_V05_BOT_TEAM_ARRAY;
    c.rva_client_player_ptrs    = RVA_V05_CLIENT_PLAYER_PTRS;
    c.rva_bot_class_array       = RVA_V05_BOT_CLASS_ARRAY;
    c.rva_sniper_cache_array    = RVA_V05_SNIPER_CACHE_ARRAY;
    c.rva_bot_rank_table        = RVA_V05_BOT_RANK_TABLE;
    c.rva_weapon_asset_table    = RVA_V05_WEAPON_ASSET_TABLE;

    c.rva_botnav_ptr            = RVA_V05_BOTNAV_PTR;
    c.rva_sc710_ptr             = RVA_V05_SC710_PTR;
    c.rva_grenade_state_ptr     = RVA_V05_GRENADE_STATE_PTR;
    c.rva_entry_input_array     = RVA_V05_ENTRY_INPUT_ARRAY;
    c.rva_candidate_array       = RVA_V05_CANDIDATE_ARRAY;
    c.rva_candidate_count       = RVA_V05_CANDIDATE_COUNT;
    c.rva_door_transit_array    = RVA_V05_DOOR_TRANSIT_ARRAY;
    c.rva_support_state_ptr     = RVA_V05_SUPPORT_STATE_PTR;
    c.rva_armor_response_ptr    = RVA_V05_ARMOR_RESPONSE_PTR;
    c.rva_vehicle_approach_ptr  = RVA_V05_VEHICLE_APPROACH_PTR;
    c.rva_smoke_boost_flag      = RVA_V05_SMOKE_BOOST_FLAG;
    c.rva_door_count            = RVA_V05_DOOR_COUNT;
    c.rva_door_array_ptr        = RVA_V05_DOOR_ARRAY_PTR;
    c.rva_dot_count             = RVA_V05_DOT_COUNT;
    c.rva_dot_snapshot          = RVA_V05_DOT_SNAPSHOT;
    c.rva_bot_ray_budget_arr    = RVA_V05_BOT_RAY_BUDGET_ARR;
    c.rva_global_ray_budget     = RVA_V05_GLOBAL_RAY_BUDGET;
    c.rva_extra_link_buckets    = RVA_V05_EXTRA_LINK_BUCKETS;
    c.rva_extra_link_pool       = RVA_V05_EXTRA_LINK_POOL;

    c.rva_goal_count            = RVA_V05_GOAL_COUNT;
    c.rva_goal_array            = RVA_V05_GOAL_ARRAY;
    c.rva_team_goal_mask_fall   = RVA_V05_TEAM_GOAL_MASK_FALL;
    c.rva_team1_goal_mask       = RVA_V05_TEAM1_GOAL_MASK;
    c.rva_team2_goal_mask       = RVA_V05_TEAM2_GOAL_MASK;
    c.rva_ops_sector_mgr_ptr    = RVA_V05_OPS_SECTOR_MGR_PTR;
    c.rva_bot_spawn_epoch       = RVA_V05_BOT_SPAWN_EPOCH;

    c.fn_safe_read_u8           = RVA_V05_FN_SAFE_READ_U8;
    c.fn_safe_read_ptr64        = RVA_V05_FN_SAFE_READ_PTR64;
    c.fn_safe_read_i32          = RVA_V05_FN_SAFE_READ_I32;
    c.fn_safe_read_f32          = RVA_V05_FN_SAFE_READ_F32;
    c.fn_safe_read_vec3         = RVA_V05_FN_SAFE_READ_VEC3;
    c.fn_bot_raycast_clear      = RVA_V05_FN_BOT_RAYCAST_CLEAR;
    c.fn_get_soldier_pos        = RVA_V05_FN_GET_SOLDIER_POS;
    c.fn_set_bipod_input        = RVA_V05_FN_SET_BIPOD_INPUT;
    c.fn_get_bipod_state        = RVA_V05_FN_GET_BIPOD_STATE;
    c.fn_get_grenade_info       = RVA_V05_FN_GET_GRENADE_INFO;
    c.fn_get_bot_pose           = RVA_V05_FN_GET_BOT_POSE;
    c.fn_set_bot_pose           = RVA_V05_FN_SET_BOT_POSE;
    c.fn_refresh_dot_snap       = RVA_V05_FN_REFRESH_DOT_SNAP;
    c.fn_door_choose_dir        = RVA_V05_FN_DOOR_CHOOSE_DIR;
    c.fn_get_retreat_slot       = RVA_V05_FN_GET_RETREAT_SLOT;
    c.fn_point_in_polys         = RVA_V05_FN_POINT_IN_POLYS;
    c.fn_in_active_zone         = RVA_V05_FN_IN_ACTIVE_ZONE;
    c.fn_in_capture_zone        = RVA_V05_FN_IN_CAPTURE_ZONE;
    c.fn_get_player_squad_id    = RVA_V05_FN_GET_PLAYER_SQUAD_ID;
    c.fn_get_spawn_parent_cp    = RVA_V05_FN_GET_SPAWN_PARENT_CP;
    c.fn_is_hq_spawn_valid      = RVA_V05_FN_IS_HQ_SPAWN_VALID;
    c.fn_get_spawn_exact_pos    = RVA_V05_FN_GET_SPAWN_EXACT_POS;
    c.fn_is_spawn_valid_team    = RVA_V05_FN_IS_SPAWN_VALID_TEAM;
    c.fn_is_spawn_blocked       = RVA_V05_FN_IS_SPAWN_BLOCKED;

    c.hook_o_ret_whitelist[0]   = RVA_V05_HOOK_O_RET_0;
    c.hook_o_ret_whitelist[1]   = RVA_V05_HOOK_O_RET_1;
    c.hook_o_ret_whitelist[2]   = RVA_V05_HOOK_O_RET_2;
    c.hook_o_ret_whitelist[3]   = RVA_V05_HOOK_O_RET_3;
    return c;
}

inline MisakaAbiConfig g_misaka_abi = MakeDefaultV05MisakaAbi();
inline const MisakaAbiConfig& Abi() noexcept { return g_misaka_abi; }
inline MisakaAbiConfig& MutableAbi() noexcept { return g_misaka_abi; }

// Concept IDs（引擎内常量，v0.3/v0.4/v0.5 完全一致）
constexpr uint32_t CONCEPT_JUMP_VAULT            = 0x3CA9660AU;
constexpr uint32_t CONCEPT_GRENADE_THROW         = 0x5BABCC60U;
constexpr uint32_t CONCEPT_WEAPON_SLOT_0         = 0x33EBBC13U;
constexpr uint32_t CONCEPT_WEAPON_SLOT_1         = 0x33EBBC10U;
constexpr uint32_t CONCEPT_WEAPON_SLOT_2         = 0x33EBBC11U;
constexpr uint32_t CONCEPT_WEAPON_SLOT_5         = 0x33EBBC17U;

// ============================================================================
// 精确内存映射结构体（misaka v0.5 实锤布局）
// ============================================================================
#pragma pack(push, 1)

// v0.5 BotNav (BOTNAV_PTR @ 0x0109D468 -> BotNav[MAX_BOTS], stride = 0x3630)
// v0.5 在 < +0x1EB4 处新增 8B，使得 +0x1EB4..+0x362D 全部字段严格统一后移 +0x08
struct BotNav {
    uint8_t  _v05_pre_pad[0x2070];          // +0x0000..+0x206F (v0.5 扩展 A* 工作区, +8B vs v0.4)
    void*    path_state;                    // +0x2070
    uint8_t  search_started;                // +0x2078
    uint8_t  _pad2079[0x07];                // +0x2079..+0x207F
    void*    navmesh_ptr;                   // +0x2080
    uint8_t  _pad2088[0x10];                // +0x2088..+0x2097
    int32_t  goal;                          // +0x2098 (+119175 / +1ce631 实锤)
    int32_t  point_count;                   // +0x209C (+1891 实锤)
    int32_t  cur_wp_idx;                    // +0x20A0 (+1891 实锤)
    Vec3     waypoints[MAX_WAYPOINTS];      // +0x20A4..+0x2CA3
    uint16_t wp_node_flags[MAX_WAYPOINTS];  // +0x2CA4..+0x2EA3
    uint8_t  wp_is_connector[MAX_WAYPOINTS];// +0x2EA4..+0x2FA3
    Vec3     target_pos;                    // +0x2FA4..+0x2FAF (+1a967e 实锤)
    Vec3     anchor_pos;                    // +0x2FB0..+0x2FBB
    float    stuck_timer;                   // +0x2FBC..+0x2FBF
    uint64_t next_replan_tick;              // +0x2FC0..+0x2FC7
    uint8_t  _v05_pad2FC8[0x14];            // +0x2FC8..+0x2FDB (原生内部计时器，严禁覆写！)
    uint32_t fail_count;                    // +0x2FDC..+0x2FDF (+1891 实锤)
    uint32_t reject_idx;                    // +0x2FE0..+0x2FE3
    uint8_t  _pad2FE4[0x64];                // +0x2FE4..+0x3047
    uint64_t reject_until_tick[8];          // +0x3048..+0x3087
    uint8_t  in_goal_core;                  // +0x3088
    uint8_t  move_active;                   // +0x3089
    uint8_t  _pad308A[0x02];                // +0x308A..+0x308B
    uint8_t  progress_init;                 // +0x308C
    uint8_t  _pad308D[0x22B];               // +0x308D..+0x32B7
    int32_t  fallback_goal;                 // +0x32B8
    uint8_t  _pad32BC[0x324];               // +0x32BC..+0x35DF
    uint8_t  override_active;               // +0x35E0 (+1ce627 实锤)
    uint8_t  defender_counterattack;        // +0x35E1
    uint8_t  _pad35E2[0x02];                // +0x35E2..+0x35E3
    int32_t  override_goal;                 // +0x35E4
    uint8_t  _pad35E8[0x10];                // +0x35E8..+0x35F7
    uint64_t search_start_tick;             // +0x35F8
    uint8_t  _pad3600[0x2D];                // +0x3600..+0x362C
    uint8_t  near_target_flag;              // +0x362D
    uint8_t  _pad362E[0x02];                // +0x362E..+0x362F
};

struct BotMoveOut {
    float   forward; // +0x00
    float   strafe;  // +0x04
    float   yaw;     // +0x08
    float   pitch;   // +0x0C
    uint8_t fire;    // +0x10
    uint8_t reload;  // +0x11
    uint8_t ads;     // +0x12
    uint8_t sprint;  // +0x13
};

struct CandidateEntry {
    uintptr_t player;      // +0x00
    uintptr_t soldier;     // +0x08
    Vec3      pos;         // +0x10..+0x1B
    int32_t   team;        // +0x1C
    uint8_t   _pad20[0x28];// +0x20..+0x47 (+0x20 valid/alive; v0.5 尾部扩容 +8B 至 0x48)
};

struct GoalEntry {
    uintptr_t capture_point_ptr; // +0x00
    Vec3      pos;               // +0x08..+0x13
    uint8_t   _pad14[0x24];      // +0x14..+0x37
};

#pragma pack(pop)

static_assert(sizeof(BotNav) == STRIDE_BOT_NAV, "v0.5 BotNav size must be 0x3630");
static_assert(offsetof(BotNav, path_state) == 0x2070, "BotNav::path_state offset");
static_assert(offsetof(BotNav, search_started) == 0x2078, "BotNav::search_started offset");
static_assert(offsetof(BotNav, navmesh_ptr) == 0x2080, "BotNav::navmesh_ptr offset");
static_assert(offsetof(BotNav, goal) == 0x2098, "BotNav::goal offset");
static_assert(offsetof(BotNav, point_count) == 0x209C, "BotNav::point_count offset");
static_assert(offsetof(BotNav, cur_wp_idx) == 0x20A0, "BotNav::cur_wp_idx offset");
static_assert(offsetof(BotNav, waypoints) == 0x20A4, "BotNav::waypoints offset");
static_assert(offsetof(BotNav, wp_is_connector) == 0x2EA4, "BotNav::wp_is_connector offset");
static_assert(offsetof(BotNav, target_pos) == 0x2FA4, "BotNav::target_pos offset");
static_assert(offsetof(BotNav, anchor_pos) == 0x2FB0, "BotNav::anchor_pos offset");
static_assert(offsetof(BotNav, stuck_timer) == 0x2FBC, "BotNav::stuck_timer offset");
static_assert(offsetof(BotNav, fail_count) == 0x2FDC, "BotNav::fail_count offset");
static_assert(offsetof(BotNav, reject_idx) == 0x2FE0, "BotNav::reject_idx offset");
static_assert(offsetof(BotNav, in_goal_core) == 0x3088, "BotNav::in_goal_core offset");
static_assert(offsetof(BotNav, move_active) == 0x3089, "BotNav::move_active offset");
static_assert(offsetof(BotNav, fallback_goal) == 0x32B8, "BotNav::fallback_goal offset");
static_assert(offsetof(BotNav, override_active) == 0x35E0, "BotNav::override_active offset");
static_assert(offsetof(BotNav, search_start_tick) == 0x35F8, "BotNav::search_start_tick offset");
static_assert(offsetof(BotNav, near_target_flag) == 0x362D, "BotNav::near_target_flag offset");
static_assert(sizeof(BotMoveOut) == 0x14, "BotMoveOut size");
static_assert(sizeof(CandidateEntry) == STRIDE_CANDIDATE_ENTRY, "v0.5 CandidateEntry size must be 0x48");

// Exact 0x90-byte CombatContext contract shared with v0.5 Hook E trampoline
#pragma pack(push, 8)
struct CombatContext {
    int32_t     bot_idx;            // +0x00
    union {
        int32_t team;               // +0x04
        int32_t bot_team;           // +0x04
    };
    int32_t     clip;               // +0x08
    int32_t     reserve;            // +0x0C
    uint8_t     move_active;        // +0x10
    uint8_t     has_any_ammo;       // +0x11
    uint8_t     visible;            // +0x12
    uint8_t     origin_known;       // +0x13
    float       dt;                 // +0x14
    float       dist;               // +0x18
    float       nav_yaw;            // +0x1C
    float       nav_fwd;            // +0x20
    float       cur_yaw;            // +0x24
    float       cur_pitch;          // +0x28
    Vec3        bot_eye_pos;        // +0x2C..+0x37
    Vec3        muzzle_pos;         // +0x38..+0x43
    Vec3        target_real_pos;    // +0x44..+0x4F
    const Vec3* bot_pos;            // +0x50
    uintptr_t   bot_soldier;        // +0x58
    BotMoveOut* move_out;           // +0x60
    uintptr_t   active_weapon;      // +0x68
    uintptr_t   target_health_comp; // +0x70
    uintptr_t   combat_state;       // +0x78 (SC710 + bot_idx * 0x710)
    uintptr_t   bot_player;         // +0x80
    uint64_t    reserved1;          // +0x88
};
#pragma pack(pop)
static_assert(sizeof(CombatContext) == 0x90, "CombatContext size");
static_assert(offsetof(CombatContext, muzzle_pos) == 0x38, "muzzle_pos offset");
static_assert(offsetof(CombatContext, active_weapon) == 0x68, "active_weapon offset");
static_assert(offsetof(CombatContext, target_health_comp) == 0x70, "target_health_comp offset");
static_assert(offsetof(CombatContext, combat_state) == 0x78, "combat_state offset");

} // namespace bf1
