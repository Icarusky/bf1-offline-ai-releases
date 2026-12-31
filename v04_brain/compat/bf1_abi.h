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
// 容量与步长常量（v0.4 DINPUT8.dll 5161504 Alpha）
// ============================================================================
constexpr uintptr_t BF1BOT_DEFAULT_BASE    = 0x180000000ULL;
constexpr int32_t MAX_BOTS                 = 128;  // Stage 5 (S5-1): 安全扩容 79 -> 128（覆盖 90~128 人大局，BrainSharedState 0x6C0 零变更）
constexpr int32_t MAX_WAYPOINTS            = 256;
constexpr int32_t MAX_GOALS                = 32;
constexpr int32_t BOT_RANK_MIN             = 1;
constexpr int32_t BOT_RANK_MAX             = 150;
constexpr int32_t BOT_RANK_DEFAULT         = 50;

constexpr size_t STRIDE_BOT_NAV            = 0x3628; // v0.4 实锤
constexpr size_t STRIDE_GOAL_ENTRY         = 0x38;   // v0.4 实锤 (0x1800ECB33)
constexpr size_t STRIDE_ENTRY_INPUT        = 0x1000; // v0.4 实锤
constexpr size_t STRIDE_COMBAT_STATE       = 0x710;  // v0.4 SC710 实锤
constexpr size_t STRIDE_CANDIDATE_ENTRY    = 0x40;   // v0.4 实锤
constexpr size_t STRIDE_DOOR_TRANSIT       = 0x68;   // v0.4 实锤 (0x1800BC84D)
constexpr size_t STRIDE_SNIPER_CACHE       = 0x10;   // v0.4 实锤 (0x1800EFA33)
constexpr size_t STRIDE_GRENADE_STATE      = 0x48;   // v0.4 实锤 (0x1800F6C35)
constexpr size_t STRIDE_SUPPORT_TASK       = 0x4C0;  // v0.4 SupportState 实锤 (0x00A34A68 二级指针, 0x1800F1D5C)
constexpr size_t STRIDE_SUPPORT_STATE      = 0x4C0;
constexpr size_t STRIDE_ARMOR_RESPONSE     = 0x458;  // v0.4 ArmorResponse 实锤 (0x0730B190 二级指针, 0x180102DC2)
constexpr size_t STRIDE_VEHICLE_ENTRY      = 0x140;
constexpr size_t STRIDE_VEHICLE_APPROACH   = 0x940;
constexpr size_t STRIDE_DOT_ENTRY          = 0x40;
constexpr size_t STRIDE_DOOR_ENTRY         = 0xB0;
constexpr size_t STRIDE_BOT_TICK_SNAP      = 0x30;
constexpr size_t STRIDE_BOT_POS_CACHE      = 0x58;
constexpr size_t STRIDE_SPECIAL_COMBAT     = 0x70;
constexpr size_t STRIDE_BOT_RANK           = 0x0C;

constexpr uint32_t MAX_VEHICLE_ENTRIES     = 512U;
constexpr uint32_t MAX_DOOR_ENTRIES        = 512U;
constexpr uint32_t MAX_DOT_ENTRIES         = 64U;
constexpr uint32_t MAX_P1_BOT_ROSTER       = 255U;
constexpr uint64_t PLAYER_SUPPLY_LOCK_TICKS= 0x1E1ULL;

// ============================================================================
// BF1 本体 (bf1_server.exe) 实锤虚表、函数与结构体偏移
// ============================================================================
constexpr uintptr_t OFF_BF1_SOLDIER_VTABLE   = 0x2C6C608ULL; // bf1_server.exe 实锤 (0x1800B356B)
constexpr uintptr_t OFF_BF1_SOLDIER_VT_OLD   = 0x2C6F538ULL; // 旧 BF1OFFLINE.exe 兜底
constexpr uintptr_t OFF_BF1_WEAPONS_COMP_VT  = 0x2C69858ULL; // bf1_server.exe 实锤 (0x1800B3481)
constexpr uintptr_t OFF_BF1_CSW_VTABLE       = 0x2C6E6B8ULL; // bf1_server.exe 实锤 (0x1800B34B0)
constexpr uintptr_t OFF_BF1_SPOTTING_COMP_VT = 0x2CB9E58ULL; // bf1_server.exe 活进程 46/46 + 1.0s 倒计时实锤
constexpr uintptr_t OFF_BF1_BIPOD_VTABLE     = 0x2CC19B0ULL; // bf1_server.exe 实锤 (0x1801065CD)
constexpr uintptr_t OFF_BF1_BIPOD_TYPE_INFO  = 0x2CC19B0ULL;
constexpr uintptr_t OFF_BF1_WF_VTABLE        = 0x2DFBCC8ULL; // bf1_server.exe 110/110 实锤
constexpr uintptr_t OFF_BF1_WF_VTABLE_LEGACY = 0x2DFE890ULL; // legacy BF1OFFLINE.exe
constexpr uintptr_t OFF_BF1_GAME_CONTEXT_PTR = 0x39C62E0ULL; // bf1_server.exe 实锤 (0x18009DBFC)
constexpr uintptr_t OFF_BF1_LOCAL_PLAYER_MGR = 0x39C62E8ULL; // bf1_server.exe 实锤 (0x1800BC83D)
constexpr uintptr_t OFF_BF1_SWITCH_MSG_VTABLE= 0x2B41910ULL; // bf1_server.exe 实锤 (0x18009DBDB)
constexpr uintptr_t OFF_BF1_FN_INPUT_BOOL1   = 0x0CD69A0ULL; // bf1_server.exe 实锤 (0x1800F2D40)
constexpr uintptr_t OFF_BF1_FN_INPUT_BOOL2   = 0x0CDBE30ULL; // bf1_server.exe 实锤 (0x1800F2D67)
constexpr uintptr_t OFF_BF1_FN_SET_CONCEPT_A = 0x0CDC080ULL; // EntryInputState::SetAnalogConcept (0x18019A5C3)
constexpr uintptr_t OFF_BF1_FN_SET_CONCEPT_D = 0x0CDBE30ULL; // EntryInputState::SetDigitalConcept (0x18019A65A)
constexpr uintptr_t OFF_BF1_FN_GET_CUR_WEAP  = 0x1386300ULL; // WeaponsComp::GetCurrentWeapon (0x1800B3491)

// 尚未在 bf1_server.exe 中单独核实的高级引擎函数（置 0ULL，调用端均带 !=0 护栏）
constexpr uintptr_t OFF_BF1_SERVER_PLAYER_MGR      = 0x03A06CF0ULL; // bf1_server.exe 实锤 (0x18009DE8F)
constexpr uintptr_t OFF_BF1_SERVER_PLAYER_VTABLE   = 0x02B49810ULL; // bf1_server.exe 活进程实锤
constexpr uintptr_t OFF_BF1_FN_GET_LOCAL_PLAYER    = 0ULL;
constexpr uintptr_t OFF_BF1_FN_SET_PLAYER_TEAM     = 0x01580730ULL; // bf1_server.exe 实锤 (0x18009DE83)
constexpr uintptr_t OFF_BF1_FN_SET_PLAYER_SQUAD    = 0x01580600ULL; // bf1_server.exe 实锤 (0x18009E0AE)
constexpr uintptr_t OFF_BF1_FN_CLIENT_SET_TEAM_ID  = 0x00D56200ULL; // bf1_server.exe 实锤 (0x1415808BC)
constexpr uintptr_t OFF_BF1_FN_ENTER_VEHICLE       = 0x00D48D60ULL; // bf1_server.exe 实锤 (0x18014AD7B): bool(ServerPlayer*, Vehicle*, uint32_t seat)
constexpr uintptr_t OFF_BF1_FN_EXIT_VEHICLE        = 0x00D4E140ULL; // bf1_server.exe 实锤 (0x18014AE4F): bool(ServerPlayer*, uint32_t zero, uint8_t force)
constexpr uintptr_t OFF_BF1_FN_NATIVE_ACTIVE_SPOT  = 0ULL;
constexpr uintptr_t OFF_BF1_FN_NATIVE_SPOT_BODY    = 0ULL;
constexpr uintptr_t OFF_BF1_FN_QUERY_COMPONENT     = 0ULL;
constexpr uintptr_t OFF_BF1_FN_QUERY_COMP_BODY     = 0ULL;
constexpr uintptr_t OFF_BF1_FN_VEH_GET_HEALTH      = 0ULL;
constexpr uintptr_t OFF_BF1_FN_VEH_GET_HEALTH_BODY = 0ULL;
constexpr uintptr_t OFF_BF1_SPOTTING_TYPEINFO_PTR  = 0ULL;
constexpr uintptr_t OFF_BF1_SPOTTING_TYPEINFO_VAL  = 0ULL;
constexpr uintptr_t OFF_BF1_FN_WEAPON_READY        = 0x1AE2430ULL; // bf1_server.exe 实锤 (0x1800F6155)
constexpr uintptr_t OFF_BF1_FN_SET_ZOOM_LEVEL      = 0x14279F0ULL; // bf1_server.exe 实锤
constexpr uintptr_t OFF_BF1_FN_SET_PREF_ZOOM       = 0x1427A00ULL; // bf1_server.exe 实锤
constexpr uintptr_t OFF_BF1_FN_OPEN_DOOR_POS       = 0x1609E20ULL; // bf1_server.exe 实锤 (0x1800BD82C)
constexpr uintptr_t OFF_BF1_FN_OPEN_DOOR_NEG       = 0x160A880ULL; // bf1_server.exe 实锤 (0x1800BD831)
constexpr uint32_t  OFF_BF1_SQUAD_OFF_VAR          = 0x0347F988U; // bf1_server.exe 实锤 (0x180099DB0)
constexpr uint32_t  OFF_BF1_ENTRY_SUB_OFF_VAR      = 0x34A5320U; // bf1_server.exe 实锤 (0x18019A938, 实测=0x110)

// Wave 3 (Hook P): Frostbite 步兵复活实体枚举、变换矩阵与三步部署提交偏移 (w3_selectspawn_tail_evidence.txt 实锤)
constexpr uintptr_t OFF_BF1_ALT_SPAWN_TYPEINFO     = 0x03E317D0ULL; // 0x1801ed374 AlternativeSpawnEntity TypeInfo*
constexpr uintptr_t OFF_BF1_ALT_SPAWN_VTABLE       = 0x02B537A8ULL; // 0x18013c637 AlternativeSpawnEntity 唯一合法虚表
constexpr uintptr_t OFF_BF1_CAPTURE_POINT_VTABLE   = 0x02CBD8F0ULL; // 0x18012ecd8 CapturePointEntity 唯一合法虚表
constexpr uintptr_t OFF_BF1_FN_ITER_INIT           = 0x00B14590ULL; // 0x1801ed37e Frostbite EntityIterator 初始化
constexpr uintptr_t OFF_BF1_FN_ITER_NEXT           = 0x00D356F0ULL; // 0x1801ed3f0 Frostbite EntityIterator 步进 (sp = node - 0x90)
constexpr uintptr_t OFF_BF1_FN_GET_ENTITY_TRANSFORM= 0x00AFE650ULL; // 0x18012f4ab 提取 *(sp + 0x28) 空间组件 4x4 变换矩阵
constexpr uintptr_t OFF_BF1_FN_GET_SPAWN_PARENT    = 0x0157CBD0ULL; // 0x18012ecbe 引擎底层反查父实体指针
constexpr uint32_t  OFF_BF1_DEPLOY_SUB_OFF_VAR     = 0x034A7158U;   // 0x1800ad75e ClientPlayer 部署子对象偏移 ([0x1DE0, 0x4000])
constexpr uintptr_t OFF_BF1_FN_SELECT_SPAWN_ENTITY = 0x0158F3F0ULL; // 0x1800ad798 bool(cp + deploy_off, sp_ptr) 绑定复活实体
constexpr uintptr_t OFF_BF1_FN_TRIGGER_DEPLOY      = 0x01590DB0ULL; // 0x1800ad810 int32(cp + deploy_off, 1) 触发部署 (0=成功)
constexpr uintptr_t OFF_BF1_FN_DEPLOY_ON_SQUADMATE = 0x01590AA0ULL; // 0x180158290 int32(cp + deploy_off, mate_cp) 小队跟随复活

constexpr uint32_t SWITCH_MSG_TYPE_HASH            = 0xC67D277BU;
constexpr uint32_t SWITCH_MSG_ACTION_HASH          = 0x94F923A5U;
constexpr uint32_t OFF_SWITCH_MSG_SERVER_CONN      = 0x30U;        // 0x18009DC23: *(msg + 0x30) ServerConnection*
constexpr uint32_t OFF_SWITCH_MSG_TARGET_TEAM      = 0x48U;

// Sparta SwitchTeamResponseMessage 异步解锁前端换边按钮协议 (PID=27564 0x18009DC28..0x18009DF7E 实锤)
constexpr uintptr_t OFF_BF1_SWITCH_RESP_VTABLE     = 0x02CF8180ULL;// 0x18009DF4E: SwitchTeamResponseMessage vtable
constexpr uintptr_t OFF_BF1_FN_CONN_GET_PLAYER     = 0x00DA46F0ULL;// 0x18009DC38: ServerPlayer*(ServerConnection*, uint32_t zero)
constexpr uintptr_t OFF_BF1_FN_CONN_SEND_MSG       = 0x00DA64A0ULL;// 0x18009DF5A: bool(ServerConnection*, fb::Message*)
constexpr uintptr_t OFF_BF1_FN_MSG_CTOR            = 0x00E4FAD0ULL;// 0x18009DEE8: void(fb::Message*, uint32_t cat, uint32_t type, uint32_t flags)
constexpr uintptr_t OFF_BF1_FN_MSG_DTOR            = 0x00E4FF10ULL;// 0x18009DF74: void(fb::Message*)
constexpr uint32_t  SWITCH_RESP_CAT_HASH           = 0x802AE469U;  // 0x18009DEF9
constexpr uint32_t  SWITCH_RESP_ACT_HASH           = 0xCAD89984U;  // 0x18009DF06
constexpr uint32_t  OFF_SWITCH_RESP_STATUS         = 0x4CU;        // 0x18009DF40: int32 (-1=成功, 4=满员/失败)
constexpr uint32_t  OFF_SWITCH_RESP_TEAM           = 0x50U;        // 0x18009DF47: uint32 final_team (1/2)

// 引擎内对象字段偏移
constexpr uint32_t OFF_CP_UID                = 0x38U;
constexpr uint32_t OFF_CP_TEAM               = 0x1C34U;
constexpr uint32_t OFF_CP_SLOT_ID            = 0x1D08U;
constexpr uint32_t OFF_CP_SOLDIER            = 0x1D18U;
constexpr uint32_t OFF_CP_ENTRY_ID           = 0x1D30U; // bf1_server.exe 实锤 (0x18014AD8B): 当前载具座位号
constexpr uint32_t OFF_CP_SOLDIER_LIVE       = 0x1D38U; // 载具内为 attached VehicleEntity*
constexpr uint32_t OFF_CP_ATTACHED_CTRL      = 0x1D58U;
constexpr uint32_t OFF_VEH_ENTRY_BEGIN       = 0x1C0U;  // VehicleEntity 座位组件数组 begin (ServerEntryComponent**)
constexpr uint32_t OFF_VEH_ENTRY_END         = 0x1C8U;  // VehicleEntity 座位组件数组 end
constexpr uint32_t OFF_ENTRY_OCCUPANT        = 0xA8U;   // ServerEntryComponent 占座 ServerPlayer*
// ClientVehicleEntity -> VehicleEntityData -> AssetName (0x1800B3BEE / 0x1800B3BFA 实锤)
constexpr uint32_t OFF_VEH_ENTITY_DATA       = 0x30U;
constexpr uint32_t OFF_VEH_DATA_ASSET_NAME   = 0x1D8U;
constexpr uint32_t OFF_CP_DEPLOY_READY       = 0x1DC0U;
constexpr uint32_t OFF_SQUAD_ID_REL          = 0x34U;
constexpr uint32_t OFF_SOLDIER_FWD           = 0x60U;
constexpr uint32_t OFF_SOLDIER_TEAM          = 0x154U;
constexpr uint32_t OFF_SOLDIER_HEALTH_COMP   = 0x210U;
constexpr uint32_t OFF_HEALTH_COMP_HP        = 0x20U;
// OFF_SOLDIER_POSE 伪偏移已清理；v0.4 统一走原生 RVA_V04_FN_GET_BOT_POSE (0x000FC450) / SET_BOT_POSE (0x000FE780)
constexpr uint32_t OFF_SOLDIER_WEAPONS_COMP  = 0x8E0U;
constexpr uint32_t OFF_WCOMP_VEC_BEGIN       = 0x7C0U;
constexpr uint32_t OFF_WCOMP_VEC_END         = 0x7C8U;
constexpr uint32_t OFF_CSW_CLIENT_WEAPON     = 0x288U;
constexpr uint32_t OFF_CW_WEAPON_FIRING      = 0x2F0U;
constexpr uint32_t OFF_WF_FIRING_DATA        = 0x130U;
constexpr uint32_t OFF_WF_CLIP               = 0x220U; // bf1_server.exe 活进程 5/5 实锤
constexpr uint32_t OFF_WF_RESERVE            = 0x224U; // bf1_server.exe 活进程 5/5 实锤
constexpr uint32_t OFF_WFD_FIRING_FUNC_DATA  = 0x10U;
constexpr uint32_t OFF_FFD_INITIAL_SPEED     = 0xA0U;
constexpr uint32_t OFF_FFD_PROJ_DATA         = 0xE0U;
constexpr uint32_t OFF_PROJ_GRAVITY          = 0x140U;
constexpr uint32_t OFF_ASSET_NAME_PTR        = 0x10U;

constexpr uint32_t OFF_CAP_OWNER             = 0x180U; // v0.4 实锤 (0x1800CD500)
constexpr uint32_t OFF_CAP_PROGRESS          = 0x2ECU;
constexpr uint32_t OFF_CAP_FLAGS             = 0x2FCU; // v0.4 实锤 (0x1800CD510)

// Wave 3 (Hook P): AlternativeSpawnEntity & CapturePointEntityData 实锤字段偏移与 +0x139 真实极性
constexpr uintptr_t OFF_ALT_SPAWN_NODE_OFFSET      = 0x90ULL; // 0x1801ed3fc: lea rbx, [rax - 0x90]
constexpr uint32_t  OFF_ALT_SPAWN_TRANSFORM_COMP   = 0x28U;   // 0x18012f49d: 空间变换组件指针
constexpr uint32_t  OFF_ALT_SPAWN_DATA             = 0x30U;   // 0x18013c66c: AlternativeSpawnEntityData*
constexpr uint32_t  OFF_ALT_SPAWN_TEAM             = 0x188U;  // 0x18013c64a: int32 teamId (1/2)
constexpr uint32_t  OFF_ALT_SPAWN_ENABLED          = 0x2BCU;  // 0x18013c65d: uint8 运行时激活标志 (!= 0)
constexpr uint32_t  OFF_ALT_SPAWN_DATA_LOCAL_POS   = 0x50U;   // 0x18012f479: Vec3 局部偏移
constexpr uint32_t  OFF_ALT_SPAWN_DATA_USEABLE     = 0x17DU;  // 0x18013c679: uint8 蓝图可用标志 (!= 0)
constexpr uint32_t  OFF_ALT_SPAWN_DATA_SPECIAL     = 0x1A9U;  // 0x18013c686: uint8 特殊/非标准刷点排斥位 (常规步兵必须 == 0)
constexpr uint32_t  OFF_CAP_ENTITY_DATA            = 0x30U;   // 0x18013c6ca: CapturePointEntityData*
constexpr uint32_t  OFF_CAP_HQ_ACTIVE              = 0x1B0U;  // 0x18012f153: 基地锚点 CP 激活标志
// +0x139 真实物理极性 (0x18013c6d5 / 0x18012eebc / 0x180131325 四函数交叉实锤，绝不可搞反!):
//   *(uint8_t*)(cp_data + 0x139) != 0 => 常规可争夺旗点 (Capturable Flag)
//   parent_cp == 0 或 *(uint8_t*)(cp_data + 0x139) == 0 => 不可夺取老家大本营 (Uncapturable HQ Base)
constexpr uint32_t  OFF_CAP_DATA_IS_CAPTURABLE     = 0x139U;
constexpr uint32_t  OFF_CAND_ALIVE                 = 0x20U;   // 0x18013e370: CandidateEntry+0x20 uint8 alive
constexpr uint32_t  OFF_WORLD_LOAD_STATE           = 0x28U;   // 0x1801ed366: ClientGameWorld+0x28 uint32 (<= 3 有效)

constexpr uint32_t OFF_ENTRY_YAW_FLAG        = 0x4D0U;
constexpr uint32_t OFF_ENTRY_YAW_MASK        = 0x4DCU;
constexpr uint32_t OFF_ENTRY_YAW_VAL         = 0x4F0U;
constexpr uint32_t OFF_ENTRY_PITCH_VAL       = 0x4F4U;

// ============================================================================
// v0.4 SC710 (CombatState, stride 0x710) 实锤偏移
// ============================================================================
constexpr uint32_t OFF_CS_TARGET_PLAYER      = 0x4D8U;
constexpr uint32_t OFF_CS_TARGET_SOLDIER     = 0x4E0U;
constexpr uint32_t OFF_CS_CONTACT_SEC        = 0x4E8U;
constexpr uint32_t OFF_CS_YAW_DIFF_VALID     = 0x4FCU;
constexpr uint32_t OFF_CS_SEEN_TICK          = 0x528U;
constexpr uint32_t OFF_CS_LAST_FIRE          = 0x530U;
constexpr uint32_t OFF_CS_VISIBLE            = 0x550U; // 0x1800EB738 / 0x18019A470 实锤
constexpr uint32_t OFF_COMBAT_VISIBLE        = OFF_CS_VISIBLE;
constexpr uint32_t OFF_CS_ADS_TIMER          = 0x5F8U;
constexpr uint32_t OFF_CS_EFFECTIVE_MOVING   = 0x620U;
constexpr uint32_t OFF_CS_MOVE_ACTIVE_OUT    = 0x621U;
constexpr uint32_t OFF_CS_LAST_KNOWN_POS     = 0x678U; // v0.4 实锤 target last_known_pos (替代 v0.3 +0x180)
constexpr uint32_t OFF_CS_BONE_AIM_POS       = 0x6C8U;
constexpr uint32_t OFF_CS_CONTACT_ROUNDS     = 0x6D8U;
constexpr uint32_t OFF_CS_LAST_FIRE_TICK     = 0x6F0U;
constexpr uint32_t OFF_CS_SHOT_CLEAR         = 0x708U;
constexpr uint32_t OFF_CS_RESIDUAL_QWORD     = 0x000U;
constexpr uint32_t OFF_CS_RESIDUAL_FLAG      = 0x4FCU;

// v0.4 SupportState (RVA 0x00A34A68 二级指针, stride 0x4C0, 0x1800F1D5C / 0x1800F370A / 0x1800F406D 实锤)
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

// v0.4 ArmorResponse (RVA 0x0730B190 二级指针, stride 0x458, 0x180102DC2 / 0x1801037BD 实锤)
constexpr uint32_t OFF_ARMOR_TARGET_VEH        = 0x08U;
constexpr uint32_t OFF_ARMOR_TARGET            = 0x18U;
constexpr uint32_t OFF_ARMOR_SCAN_NEXT         = 0x90U;
constexpr uint32_t OFF_ARMOR_EQUIPPED_TICK     = 0xA0U;
constexpr uint32_t OFF_ARMOR_SWITCH_CD         = 0xA8U;
constexpr uint32_t OFF_ARMOR_NEED_SWITCHBACK   = 0x3E9U;
constexpr uint32_t OFF_ARMOR_HAND_GRENADE_ACT  = 0x3ECU;
constexpr uint32_t OFF_ARMOR_ACTION            = 0x450U;

// DoorTransit (v0.4 RVA 0x07636B30, stride 0x68)
constexpr uint32_t OFF_DT_SOLDIER            = 0x00U;
constexpr uint32_t OFF_DT_DOOR_ENTITY        = 0x08U; // != 0 即激活
constexpr uint32_t OFF_DT_PHASE              = 0x1CU; // uint32: 1=RPC开门, 2=穿门

// v0.4 DoorArray (RVA 0x013B06C0 二级指针, count @ 0x075EAF98, stride 0xC0, 0x1800BCAA0..0x1800BD843 实锤)
constexpr size_t   STRIDE_V04_DOOR_ENTRY     = 0xC0;
constexpr uint32_t OFF_V04_DOOR_ENTITY       = 0x00U;
constexpr uint32_t OFF_V04_DOOR_POS_X        = 0x18U;
constexpr uint32_t OFF_V04_DOOR_POS_Z        = 0x20U;
constexpr uint32_t OFF_V04_DOOR_POS_Y        = 0x78U;
constexpr uint32_t OFF_V04_DOOR_NEXT_TICK    = 0xA8U;
constexpr uint32_t OFF_V04_DOOR_VALID        = 0xB8U;
constexpr uint32_t OFF_V04_DOOR_ENT_STATE    = 0xF0U;  // 1=closed, 2/3=open
constexpr uint32_t OFF_V04_DOOR_ENT_INTERACT = 0x151U; // !=0 可交互
constexpr uint32_t OFF_V04_DOOR_ENT_LOCKED   = 0x154U; // ==1 锁定/损坏不可开

// v0.4 DotSnapshot (RVA 0x07929220, count @ 0x07AFDB40, Refresh @ 0x0010B740, stride 0x40, 0x18010B740 实锤)
constexpr uint32_t OFF_DOT_POS               = 0x18U; // Vec3 (+0x18..+0x23)
constexpr uint32_t OFF_DOT_RADIUS            = 0x24U; // float
constexpr uint32_t OFF_DOT_SUPPRESSION       = 0x28U; // uint32 (2=毒气云, 其他=燃烧弹/火海/信号弹火焰)
constexpr uint32_t OFF_DOT_DAMAGE            = 0x2CU; // uint32 (>0 持续伤害)
constexpr uint32_t OFF_DOT_INFINITE          = 0x38U; // uint8

// GetGrenadeInfo (0x000F6270) 输出缓冲区偏移 (0x30 bytes)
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
// v0.4 DINPUT8.dll 实锤 RVA
// ============================================================================
constexpr uintptr_t RVA_V04_BF1_EXE_BASE         = 0x003F66B0ULL;
constexpr uintptr_t RVA_V04_GLOBAL_TICK          = 0x07AFDB38ULL;
constexpr uintptr_t RVA_V04_TICK_GENERATION      = 0x079052D8ULL;
constexpr uintptr_t RVA_V04_BOT_COUNT            = 0x074AF338ULL;
constexpr uintptr_t RVA_V04_BOT_TEAM_ARRAY       = 0x075D3BC0ULL; // v0.4 实锤 (0x1800AF23A)
constexpr uintptr_t RVA_V04_CLIENT_PLAYER_PTRS   = 0x075E3DF0ULL;
constexpr uintptr_t RVA_V04_BOT_CLASS_ARRAY      = 0x078F0DB0ULL; // int32_t[bot_idx]
constexpr uintptr_t RVA_V04_SNIPER_CACHE_ARRAY   = 0x07C55D20ULL; // stride 0x10, +0x08 == 3
constexpr uintptr_t RVA_V04_BOTNAV_PTR           = 0x00B13000ULL; // 二级指针, stride 0x3628
constexpr uintptr_t RVA_V04_SC710_PTR            = 0x009831F0ULL; // 二级指针, stride 0x710
constexpr uintptr_t RVA_V04_GRENADE_STATE_PTR    = 0x072FFAF0ULL; // 二级指针, stride 0x48 (0x1800F6C57 实锤)
constexpr uintptr_t RVA_V04_ENTRY_INPUT_ARRAY    = 0x0764C520ULL; // stride 0x1000
constexpr uintptr_t RVA_V04_CANDIDATE_ARRAY      = 0x078F96E0ULL; // stride 0x40
constexpr uintptr_t RVA_V04_CANDIDATE_COUNT      = 0x075E5820ULL;
constexpr uintptr_t RVA_V04_WEAPON_ASSET_TABLE   = 0x07B86F70ULL; // bot_idx*16*8
constexpr uintptr_t RVA_V04_DOOR_TRANSIT_ARRAY   = 0x07636B30ULL; // stride 0x68
constexpr uintptr_t RVA_V04_SUPPORT_TASK_ARRAY   = 0x07B758C0ULL; // legacy sub-table (stride 0x70)
constexpr uintptr_t RVA_V04_SUPPORT_STATE_PTR    = 0x00A34A68ULL; // 二级指针, stride 0x4C0 (0x1800F1D66 实锤)
constexpr uintptr_t RVA_V04_ARMOR_RESPONSE_PTR   = 0x0730B190ULL; // 二级指针, stride 0x458 (0x180102DD6 实锤)
constexpr uintptr_t RVA_V04_VEHICLE_APPROACH_PTR = 0x009831E8ULL; // 二级指针, stride 0x940 (0x18012262E 实锤)
constexpr uintptr_t RVA_V04_SMOKE_BOOST_FLAG     = 0x074AF340ULL; // uint8_t[bot_idx] (0x1800F72E4 实锤)
constexpr uintptr_t RVA_V04_BOT_RANK_TABLE       = 0x074AF450ULL; // stride 0x0C, +0x00 int32 rank (0x1800A1986 实锤)
constexpr uintptr_t RVA_V04_DOOR_COUNT           = 0x075EAF98ULL; // uint32_t (0x1800BCAA0 实锤)
constexpr uintptr_t RVA_V04_DOOR_ARRAY_PTR       = 0x013B06C0ULL; // 二级指针, stride 0xC0 (0x1800BCAC8 实锤)
constexpr uintptr_t RVA_V04_FN_DOOR_CHOOSE_DIR   = 0x000BA0B0ULL; // bool __fastcall(door_entry, float, const Vec3*) 正反门向判定
constexpr uintptr_t RVA_V04_DOT_COUNT            = 0x07AFDB40ULL; // uint32_t (0x18010B76E 实锤)
constexpr uintptr_t RVA_V04_DOT_SNAPSHOT         = 0x07929220ULL; // DotEntry[], stride 0x40 (0x18010B7BF 实锤)
constexpr uintptr_t RVA_V04_BOT_RAY_BUDGET_ARR   = 0x07904EE0ULL;
constexpr uintptr_t RVA_V04_GLOBAL_RAY_BUDGET    = 0x079375D8ULL;
constexpr uintptr_t RVA_V04_GOAL_COUNT           = 0x075EB79CULL;
constexpr uintptr_t RVA_V04_GOAL_ARRAY           = 0x00344940ULL;
constexpr uintptr_t RVA_V04_TEAM_GOAL_MASK_FALL  = 0x003463A0ULL; // fallback mask (0x1800C2975 实锤)
constexpr uintptr_t RVA_V04_TEAM1_GOAL_MASK      = 0x003463B0ULL; // Team 1 mask (0x1800C2993 实锤)
constexpr uintptr_t RVA_V04_TEAM2_GOAL_MASK      = 0x003463B8ULL; // Team 2 mask (0x1800C2993 实锤)

constexpr uintptr_t RVA_V04_FN_SAFE_READ_U8      = 0x001CC1B0ULL;
constexpr uintptr_t RVA_V04_FN_SAFE_READ_PTR64   = 0x001CC230ULL;
constexpr uintptr_t RVA_V04_FN_SAFE_READ_I32     = 0x001E6F00ULL;
constexpr uintptr_t RVA_V04_FN_SAFE_READ_F32     = 0x001E71D0ULL;
constexpr uintptr_t RVA_V04_FN_SAFE_READ_VEC3    = 0x001E7E60ULL;
constexpr uintptr_t RVA_V04_FN_BOT_RAYCAST_CLEAR = 0x000E8E30ULL;
constexpr uintptr_t RVA_V04_FN_GET_SOLDIER_POS   = 0x000B3540ULL;
constexpr uintptr_t RVA_V04_FN_SET_BIPOD_INPUT   = 0x001064E0ULL;
constexpr uintptr_t RVA_V04_FN_GET_BIPOD_STATE   = 0x001065A0ULL;
constexpr uintptr_t RVA_V04_FN_GET_GRENADE_INFO  = 0x000F6270ULL;
constexpr uintptr_t RVA_V04_FN_GET_BOT_POSE      = 0x000FC450ULL; // int32_t(soldier, bot_idx) -> 0/1/2/-1 (0x1800FC450 实锤)
constexpr uintptr_t RVA_V04_FN_SET_BOT_POSE      = 0x000FE780ULL; // uint8_t(soldier, bot_idx, pose) (0x1800FFF69 实锤)
constexpr uintptr_t RVA_V04_FN_REFRESH_DOT_SNAP  = 0x0010B740ULL; // void __fastcall RefreshDotSnap(void) (0x18010B740 实锤)

// Stage 4A: v0.4 实锤行动模式 (g_OpsSectorMgr / 区域判定 / 撤退槽) 与兵种/载具偏移常量
constexpr uintptr_t RVA_V04_OPS_SECTOR_MGR_PTR   = 0x009831D8ULL;
constexpr uintptr_t RVA_V04_OPS_MODE_WORD        = 0x07BB4E24ULL;
constexpr uintptr_t RVA_V04_CLASS_TABLE          = 0x078F0DB0ULL;
constexpr uintptr_t RVA_BF1_WORLD_PTR            = 0x039C62E8ULL;
constexpr uintptr_t RVA_V04_FN_GET_RETREAT_SLOT  = 0x00127360ULL;
constexpr uintptr_t RVA_V04_FN_POINT_IN_POLYS    = 0x001274F0ULL;
constexpr uintptr_t RVA_V04_FN_IN_ACTIVE_ZONE    = 0x000B21B0ULL;
constexpr uintptr_t RVA_V04_FN_IN_CAPTURE_ZONE   = 0x000CD490ULL; // bool(CapturePointEntity*, const Vec3*) 原生真实占领区判定
constexpr uint32_t  OFF_OPSMGR_WORLD             = 0x0008U;
constexpr uint32_t  OFF_OPSMGR_DEF_TEAM          = 0x0810U;
constexpr uint32_t  OFF_OPSMGR_CURR_POLY_CNT     = 0x081CU;
constexpr uint32_t  OFF_OPSMGR_PREV_POLY_CNT     = 0x0820U;
constexpr uint32_t  OFF_OPSMGR_CURR_POLYS        = 0x0830U;
constexpr uint32_t  OFF_OPSMGR_PREV_POLYS        = 0x8970U;
constexpr uint32_t  OFF_OPSMGR_RETREAT_ACTIVE    = 0x082CU; // 0x1800ad46e: 撤退激活位
constexpr uint32_t  OFF_OPSMGR_BYPASS_POLY       = 0x082DU; // 0x1801306ea: 过渡旁路位
constexpr uint32_t  OFF_CP_VEH_ATTACH            = 0x1D38U;

// Wave 3 (Hook P): v0.4 DINPUT8.dll 部署/复活管线实锤 RVA 与核心校验函数
constexpr uintptr_t RVA_V04_BOT_SPAWN_EPOCH        = 0x0764B920ULL; // uint32_t[254] (0x1800acc53, 新兵落地自增)
constexpr uintptr_t RVA_V04_LAST_SPAWN_SOLDIER     = 0x07AB2CD0ULL; // uintptr_t[254] (0x1800acc33)
constexpr uintptr_t RVA_V04_LAST_CHOSEN_SPAWN_ENT  = 0x075C5D80ULL; // uintptr_t[254] (0x1800ad850)
constexpr uintptr_t RVA_V04_LAST_DEPLOY_SUBMIT_TICK= 0x0764B110ULL; // uint64_t[254] (0x1800ad86c)
constexpr uintptr_t RVA_V04_NEXT_DEPLOY_TICK       = 0x07936AB0ULL; // uint64_t[254] (0x1800acf61)
constexpr uintptr_t RVA_V04_BOT_LOADOUT_READY      = 0x07B7C7F0ULL; // uint8_t[254] (0x1800acf7a)
constexpr uintptr_t RVA_V04_NEXT_SPAWNGROUP_TICK   = 0x07B864F0ULL; // uint64_t[254] (0x1800acfdc)
constexpr uintptr_t RVA_V04_SPAWN_CP_CACHE_BLOCK   = 0x0793E7A0ULL; // 0x1920B 缓存块 (0x18012f640)
constexpr uintptr_t RVA_V04_SPAWN_PARENT_HASH      = 0x075CFD80ULL; // stride 0x18 x 256 (0x18012ec0e)
constexpr uintptr_t RVA_V04_PENDING_VEH_SPAWN_REQ  = 0x07922AD0ULL; // stride 0x68 (0x1800ad01f)
constexpr uintptr_t RVA_V04_PRECACHE_SPAWN_PTR     = 0x00A34A70ULL; // 二级指针, stride 0x70 (0x180172ffd)
constexpr uintptr_t RVA_V04_FN_GET_PLAYER_SQUAD_ID = 0x00099DA0ULL; // int32_t(uintptr_t cp)
constexpr uintptr_t RVA_V04_FN_GET_SPAWN_PARENT_CP = 0x0012EB30ULL; // uintptr_t(uintptr_t sp) (0x18012eb30)
constexpr uintptr_t RVA_V04_FN_GET_PARENT_CP       = RVA_V04_FN_GET_SPAWN_PARENT_CP;
constexpr uintptr_t RVA_V04_FN_GET_SPAWN_POS_SNAP  = 0x0012ED30ULL; // uint8_t(uintptr_t sp, Vec3* out) (慎用: 旗点坍缩到旗杆)
constexpr uintptr_t RVA_V04_FN_IS_HQ_SPAWN_VALID   = 0x0012EE20ULL; // uint8_t(uintptr_t sp) (0x18012ee20)
constexpr uintptr_t RVA_V04_FN_IS_HQ_VALID         = RVA_V04_FN_IS_HQ_SPAWN_VALID;
constexpr uintptr_t RVA_V04_FN_GET_SPAWN_EXACT_POS = 0x0012F430ULL; // uint8_t(uintptr_t sp, Vec3* out) (0x18012f430, 真单出口坐标)
constexpr uintptr_t RVA_V04_FN_IS_SPAWN_VALID_TEAM = 0x0013C5D0ULL; // uint8_t(uintptr_t sp, int32_t team) (0x18013c5d0)
constexpr uintptr_t RVA_V04_FN_IS_SPAWN_VALID      = RVA_V04_FN_IS_SPAWN_VALID_TEAM;
constexpr uintptr_t RVA_V04_FN_IS_SPAWN_BLOCKED    = 0x001570C0ULL; // uint8_t(uintptr_t sp, int32_t team) (0x1801570c0: 0=畅通, 1=阻塞/孤岛)
constexpr uintptr_t RVA_V04_FN_IS_SPAWN_UNSAFE     = RVA_V04_FN_IS_SPAWN_BLOCKED;

// brain/src/*.cpp 兼容别名（全部指向 v0.4 实锤 RVA；未定位项为 0ULL 并由调用方护栏拦截）
constexpr uintptr_t RVA_BF1_EXE_BASE_PTR         = RVA_V04_BF1_EXE_BASE;
constexpr uintptr_t RVA_NOW_TICK                 = RVA_V04_GLOBAL_TICK;
constexpr uintptr_t RVA_GENERATION               = RVA_V04_TICK_GENERATION;
constexpr uintptr_t RVA_TICK_GENERATION          = RVA_V04_TICK_GENERATION;
constexpr uintptr_t RVA_BOT_COUNT                = RVA_V04_BOT_COUNT;
constexpr uintptr_t RVA_BOT_TEAM_ARRAY           = RVA_V04_BOT_TEAM_ARRAY;
constexpr uintptr_t RVA_CLIENT_PLAYER_PTRS       = RVA_V04_CLIENT_PLAYER_PTRS;
constexpr uintptr_t RVA_CANDIDATE_ARRAY          = RVA_V04_CANDIDATE_ARRAY;
constexpr uintptr_t RVA_ENTITY_COUNT             = RVA_V04_CANDIDATE_COUNT;
constexpr uintptr_t RVA_WEAPON_ASSET_TABLE       = RVA_V04_WEAPON_ASSET_TABLE;
constexpr uintptr_t RVA_ENTRY_INPUT_ARRAY        = RVA_V04_ENTRY_INPUT_ARRAY;
constexpr uintptr_t RVA_COMBAT_STATE_ARRAY       = RVA_V04_SC710_PTR;
constexpr uintptr_t RVA_GRENADE_STATE_ARRAY      = RVA_V04_GRENADE_STATE_PTR;
constexpr uintptr_t RVA_GOAL_COUNT               = RVA_V04_GOAL_COUNT;
constexpr uintptr_t RVA_GOAL_ARRAY               = RVA_V04_GOAL_ARRAY;
constexpr uintptr_t RVA_TEAM1_GOAL_MASK          = RVA_V04_TEAM1_GOAL_MASK;
constexpr uintptr_t RVA_TEAM2_GOAL_MASK          = RVA_V04_TEAM2_GOAL_MASK;
constexpr uintptr_t RVA_FN_GET_SOLDIER_POS       = RVA_V04_FN_GET_SOLDIER_POS;
constexpr uintptr_t RVA_FN_GET_ACTIVE_WEAPON     = 0ULL; // v0.4 走 WeaponsComp+GetCurrentWeapon
constexpr uintptr_t RVA_VEHICLE_COUNT            = 0ULL;
constexpr uintptr_t RVA_VEHICLE_ARRAY            = 0ULL;
constexpr uintptr_t RVA_VEHICLE_APPROACH_ARRAY   = 0ULL;
constexpr uintptr_t RVA_HUMAN_ONLINE_ID          = 0ULL;
constexpr uintptr_t RVA_GAME_MODE                = RVA_V04_OPS_MODE_WORD; // 0x07BB4E24ULL (mode==2 Operations)
constexpr uintptr_t RVA_TRANSITION_FLAG          = 0x075E45F8ULL;         // v0.4 实锤 (0x18009DB5C)
constexpr uintptr_t RVA_NATIVE_BOT_CAP           = 0x075D27B0ULL;         // v0.4 实锤 (0x1800AF4FE)
constexpr uintptr_t RVA_BOT_RANK_TABLE           = 0ULL;
constexpr uintptr_t RVA_DOT_COUNT                = 0ULL;
constexpr uintptr_t RVA_DOT_SNAPSHOT             = 0ULL;

// Concept IDs（引擎内常量，v0.3/v0.4 完全一致）
constexpr uint32_t CONCEPT_JUMP_VAULT            = 0x3CA9660AU;
constexpr uint32_t CONCEPT_GRENADE_THROW         = 0x5BABCC60U;
constexpr uint32_t CONCEPT_WEAPON_SLOT_0         = 0x33EBBC13U;
constexpr uint32_t CONCEPT_WEAPON_SLOT_1         = 0x33EBBC10U;
constexpr uint32_t CONCEPT_WEAPON_SLOT_2         = 0x33EBBC11U;
constexpr uint32_t CONCEPT_WEAPON_SLOT_5         = 0x33EBBC17U;

// ============================================================================
// 精确内存映射结构体
// ============================================================================
#pragma pack(push, 1)

// v0.4 BotNav (BOTNAV_PTR @ 0x00B13000 -> BotNav[MAX_BOTS], stride = 0x3628)
// v0.4 在原 v0.3 BotNav 前新增 0x2068B 扩展工作区，原有字段整体平移 +0x2068
struct BotNav {
    uint8_t  _v04_pre_pad[0x2068];          // +0x0000..+0x2067 (v0.4 扩展 A* 工作区)
    void*    path_state;                    // +0x2068 (0x1800E0F21 实锤)
    uint8_t  search_started;                // +0x2070 (0x1800DE5C4 实锤)
    uint8_t  _pad2071[0x07];                // +0x2071..+0x2077
    void*    navmesh_ptr;                   // +0x2078
    uint8_t  _pad2080[0x10];                // +0x2080..+0x208F
    int32_t  goal;                          // +0x2090 (0x1800ECB18 实锤)
    int32_t  point_count;                   // +0x2094 (0x180198CAA 实锤)
    int32_t  cur_wp_idx;                    // +0x2098 (0x180198C9E 实锤)
    Vec3     waypoints[MAX_WAYPOINTS];      // +0x209C..+0x2C9B (0x180198C8B 实锤)
    uint16_t wp_node_flags[MAX_WAYPOINTS];  // +0x2C9C..+0x2E9B
    uint8_t  wp_is_connector[MAX_WAYPOINTS];// +0x2E9C..+0x2F9B
    Vec3     target_pos;                    // +0x2F9C..+0x2FA7
    Vec3     anchor_pos;                    // +0x2FA8..+0x2FB3 (0x180198CDA 实锤)
    float    stuck_timer;                   // +0x2FB4..+0x2FB7 (0x180198CD2 实锤)
    uint64_t next_replan_tick;              // +0x2FB8..+0x2FBF (0x1800DE4D2 实锤)
    uint8_t  _v04_pad2FC0[0x14];            // +0x2FC0..+0x2FD3 (v0.4 新增时间戳/计时器，严禁覆写！)
    uint32_t fail_count;                    // +0x2FD4..+0x2FD7 (0x1800DE66C 实锤)
    uint32_t reject_idx;                    // +0x2FD8..+0x2FDB (0x1800E25E0 实锤)
    uint8_t  _pad2FDC[0x64];                // +0x2FDC..+0x303F (8 x Vec3 rejected pos + pad)
    uint64_t reject_until_tick[8];          // +0x3040..+0x307F
    uint8_t  in_goal_core;                  // +0x3080 (0x1800DE833 实锤)
    uint8_t  move_active;                   // +0x3081 (0x1800E3253 实锤)
    uint8_t  _pad3082[0x02];                // +0x3082..+0x3083
    uint8_t  progress_init;                 // +0x3084 (0x1800DE9DD 实锤)
    uint8_t  _pad3085[0x22B];               // +0x3085..+0x32AF
    int32_t  fallback_goal;                 // +0x32B0 (0x1800DE75D 实锤)
    uint8_t  _pad32B4[0x324];               // +0x32B4..+0x35D7
    uint8_t  override_active;               // +0x35D8 (0x180198FEA 实锤)
    uint8_t  defender_counterattack;        // +0x35D9
    uint8_t  _pad35DA[0x02];                // +0x35DA..+0x35DB
    int32_t  override_goal;                 // +0x35DC
    uint8_t  _pad35E0[0x10];                // +0x35E0..+0x35EF
    uint64_t search_start_tick;             // +0x35F0
    uint8_t  _pad35F8[0x2D];                // +0x35F8..+0x3624
    uint8_t  near_target_flag;              // +0x3625
    uint8_t  _pad3626[0x02];                // +0x3626..+0x3627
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
    uint8_t   _pad20[0x20];// +0x20..+0x3F
};

struct GoalEntry {
    uintptr_t capture_point_ptr; // +0x00
    Vec3      pos;               // +0x08..+0x13
    uint8_t   _pad14[0x24];      // +0x14..+0x37
};

#pragma pack(pop)

static_assert(sizeof(BotNav) == STRIDE_BOT_NAV, "v0.4 BotNav size must be 0x3628");
static_assert(offsetof(BotNav, path_state) == 0x2068, "BotNav::path_state offset");
static_assert(offsetof(BotNav, search_started) == 0x2070, "BotNav::search_started offset");
static_assert(offsetof(BotNav, navmesh_ptr) == 0x2078, "BotNav::navmesh_ptr offset");
static_assert(offsetof(BotNav, goal) == 0x2090, "BotNav::goal offset");
static_assert(offsetof(BotNav, point_count) == 0x2094, "BotNav::point_count offset");
static_assert(offsetof(BotNav, cur_wp_idx) == 0x2098, "BotNav::cur_wp_idx offset");
static_assert(offsetof(BotNav, waypoints) == 0x209C, "BotNav::waypoints offset");
static_assert(offsetof(BotNav, wp_is_connector) == 0x2E9C, "BotNav::wp_is_connector offset");
static_assert(offsetof(BotNav, target_pos) == 0x2F9C, "BotNav::target_pos offset");
static_assert(offsetof(BotNav, anchor_pos) == 0x2FA8, "BotNav::anchor_pos offset");
static_assert(offsetof(BotNav, stuck_timer) == 0x2FB4, "BotNav::stuck_timer offset");
static_assert(offsetof(BotNav, fail_count) == 0x2FD4, "BotNav::fail_count offset");
static_assert(offsetof(BotNav, reject_idx) == 0x2FD8, "BotNav::reject_idx offset");
static_assert(offsetof(BotNav, in_goal_core) == 0x3080, "BotNav::in_goal_core offset");
static_assert(offsetof(BotNav, move_active) == 0x3081, "BotNav::move_active offset");
static_assert(offsetof(BotNav, fallback_goal) == 0x32B0, "BotNav::fallback_goal offset");
static_assert(offsetof(BotNav, override_active) == 0x35D8, "BotNav::override_active offset");
static_assert(offsetof(BotNav, search_start_tick) == 0x35F0, "BotNav::search_start_tick offset");
static_assert(sizeof(BotMoveOut) == 0x14, "BotMoveOut size");
static_assert(sizeof(CandidateEntry) == STRIDE_CANDIDATE_ENTRY, "CandidateEntry size");

// Exact 0x90-byte CombatContext contract shared with v0.4 Hook E trampoline
#pragma pack(push, 8)
struct CombatContext {
    int32_t     bot_idx;            // +0x00
    union {
        int32_t team;               // +0x04 (brain_core.cpp / vu_combat.cpp 兼容名)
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
    uintptr_t   bot_player;         // +0x80 (brain_core.cpp 兼容字段)
    uint64_t    reserved1;          // +0x88
};
#pragma pack(pop)
static_assert(sizeof(CombatContext) == 0x90, "CombatContext size");
static_assert(offsetof(CombatContext, muzzle_pos) == 0x38, "muzzle_pos offset");
static_assert(offsetof(CombatContext, active_weapon) == 0x68, "active_weapon offset");
static_assert(offsetof(CombatContext, target_health_comp) == 0x70, "target_health_comp offset");
static_assert(offsetof(CombatContext, combat_state) == 0x78, "combat_state offset");

} // namespace bf1
