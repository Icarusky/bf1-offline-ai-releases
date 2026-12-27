#!/usr/bin/env python3
"""
BF1 AI Brain v0.4 -> v0.5 无损同步与 ABI 数据驱动化构建前置工具 (v05_port_sync.py)

设计目标与隔离红线：
1. 100% 只读访问 `v04_brain/`（零写入、零回滚、零并发冲突），自动捕获隔壁会话刚落盘的最新资产
   （含 Track A P1 满员换边、Track B 烟幕全栈、Track C Aim Batch C-1 & C-2 `AIM-1..6`）。
2. 每次同步实时计算所有源文件的行数与 SHA-256，落盘记录至 `backups/v05-sync-latest/manifest.json`。
3. 保持 `v05_brain/compat/{bf1_abi.h, bf1_runtime.h, brain_shared.h, p1_team_supply.h}`、
   `v05_brain/include/{v04_runtime.h, v04_shared.h, v04_lethal_diag.h}` 与 `v05_brain/src/v05_runtime.cpp` 专属实现不被覆盖；
   对其余逻辑层源码执行确定性锚点替换，将硬编码 RVA / Stride / Hook O 白名单全部接入 `bf1::Abi()` (`MisakaAbiConfig`)，
   实现未来底座升级免重编热适配。
4. 自动生成 `v05_brain/tests/v05_tests.cpp` 并追加 `V05-ABI-1..4` 运行时 ABI 契约单测（全程堆分配严守 1MB 栈红线）。
"""

from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import sys
from typing import Dict, List, Tuple

SCRIPT_DIR = Path(__file__).resolve().parent
PROJECT_ROOT = SCRIPT_DIR.parent
V04_DIR = PROJECT_ROOT / "v04_brain"
V05_DIR = PROJECT_ROOT / "v05_brain"
SYNC_MANIFEST_PATH = PROJECT_ROOT / "backups" / "v05-sync-latest" / "manifest.json"


# 100% 原样只读复制的头文件与模块源码（无版本特定 RVA 硬编码）
PURE_COPY_REL_PATHS: List[str] = [
    "compat/auto_spot.h",
    "compat/bot_identity.h",
    "compat/brain_core.h",
    "compat/brain_telemetry.h",
    "compat/l1_director.h",
    "compat/l2_shadow_path.h",
    "compat/l3_steering.h",
    "compat/tactical_atlas.h",
    "compat/tactical_phase2.h",
    "compat/targeting_aggro.h",
    "compat/terrain_map.h",
    "include/vu_combat.h",
    "src/vu_combat.cpp",
    "src/l1_director.cpp",
    "src/tactical_phase2.cpp",
    "src/l3_steering.cpp",
    "vehicle/tests/v04_vehicle_tests.cpp",
]


def sha256_and_lines(data: bytes) -> Tuple[str, int]:
    h = hashlib.sha256(data).hexdigest()
    text = data.decode("utf-8", errors="replace")
    lines = text.count("\n") + (0 if text.endswith("\n") or not text else 1)
    return h, lines


def replace_exact(text: str, old: str, new: str, label: str, min_count: int = 1) -> str:
    cnt = text.count(old)
    if cnt < min_count:
        raise RuntimeError(
            f"[v05_port_sync] Anchor missing in {label}: expected >={min_count}x {old!r}, found {cnt}"
        )
    return text.replace(old, new)


def write_if_changed(dst: Path, content_bytes: bytes) -> bool:
    dst.parent.mkdir(parents=True, exist_ok=True)
    if dst.exists() and dst.read_bytes() == content_bytes:
        return False
    dst.write_bytes(content_bytes)
    return True


def patch_terrain_map_cpp(src: str) -> str:
    out = src
    out = replace_exact(
        out,
        "constexpr uintptr_t kRvaExtraLinkBuckets = 0x0744F130ULL;",
        "constexpr uintptr_t kRvaExtraLinkBuckets = RVA_V05_EXTRA_LINK_BUCKETS;",
        "terrain_map.cpp:kRvaExtraLinkBuckets",
    )
    out = replace_exact(
        out,
        "constexpr uintptr_t kRvaExtraLinkPool    = 0x07453130ULL;",
        "constexpr uintptr_t kRvaExtraLinkPool    = RVA_V05_EXTRA_LINK_POOL;",
        "terrain_map.cpp:kRvaExtraLinkPool",
    )
    out = replace_exact(
        out,
        "dinput8_base + kRvaExtraLinkBuckets",
        "dinput8_base + Abi().rva_extra_link_buckets",
        "terrain_map.cpp:Abi().rva_extra_link_buckets",
    )
    out = replace_exact(
        out,
        "dinput8_base + kRvaExtraLinkPool",
        "dinput8_base + Abi().rva_extra_link_pool",
        "terrain_map.cpp:Abi().rva_extra_link_pool",
    )
    return out


def patch_brain_core_cpp(src: str) -> str:
    out = src
    old_wl = (
        "    const bool rva_ok = (ret_rva == 0x000EA754ULL) ||\n"
        "                        (ret_rva == 0x000EA9E2ULL) ||\n"
        "                        (ret_rva == 0x000B2AF8ULL) ||\n"
        "                        (ret_rva == 0x001E7DFFULL);"
    )
    new_wl = (
        "    const auto& wl = Abi().hook_o_ret_whitelist;\n"
        "    const bool rva_ok = (ret_rva == wl[0]) ||\n"
        "                        (ret_rva == wl[1]) ||\n"
        "                        (ret_rva == wl[2]) ||\n"
        "                        (ret_rva == wl[3]);"
    )
    if old_wl not in out:
        old_wl_crlf = old_wl.replace("\n", "\r\n")
        if old_wl_crlf in out:
            out = out.replace(old_wl_crlf, new_wl.replace("\n", "\r\n"))
        else:
            raise RuntimeError("[v05_port_sync] Hook O whitelist anchor missing in brain_core.cpp")
    else:
        out = out.replace(old_wl, new_wl)

    out = replace_exact(
        out,
        "dinput8_base + RVA_TRANSITION_FLAG",
        "dinput8_base + Abi().rva_transition_flag",
        "brain_core.cpp:dinput8_base+RVA_TRANSITION_FLAG",
        min_count=2,
    )
    out = replace_exact(
        out,
        "dinput8_base + RVA_V04_GOAL_COUNT",
        "dinput8_base + Abi().rva_goal_count",
        "brain_core.cpp:RVA_V04_GOAL_COUNT",
    )
    out = replace_exact(
        out,
        "dinput8_base + RVA_V04_GOAL_ARRAY",
        "dinput8_base + Abi().rva_goal_array",
        "brain_core.cpp:RVA_V04_GOAL_ARRAY",
    )
    out = replace_exact(
        out,
        "d8_base + RVA_V04_TICK_GENERATION",
        "d8_base + Abi().rva_tick_generation",
        "brain_core.cpp:RVA_V04_TICK_GENERATION",
        min_count=0,
    )
    out = replace_exact(
        out,
        "d8_base + RVA_TRANSITION_FLAG",
        "d8_base + Abi().rva_transition_flag",
        "brain_core.cpp:d8_base+RVA_TRANSITION_FLAG",
        min_count=0,
    )
    out = replace_exact(
        out,
        "bf1bot_base + RVA_NOW_TICK",
        "bf1bot_base + Abi().rva_global_tick",
        "brain_core.cpp:RVA_NOW_TICK",
    )
    out = replace_exact(
        out,
        "bf1bot_base + RVA_TICK_GENERATION",
        "bf1bot_base + Abi().rva_tick_generation",
        "brain_core.cpp:RVA_TICK_GENERATION",
    )
    out = replace_exact(
        out,
        "RVA_NATIVE_BOT_CAP != 0ULL",
        "Abi().rva_native_bot_cap != 0ULL",
        "brain_core.cpp:RVA_NATIVE_BOT_CAP_chk",
    )
    out = replace_exact(
        out,
        "d8_base + RVA_NATIVE_BOT_CAP",
        "d8_base + Abi().rva_native_bot_cap",
        "brain_core.cpp:RVA_NATIVE_BOT_CAP_val",
    )
    return out


def patch_targeting_aggro_cpp(src: str) -> str:
    out = src
    out = replace_exact(
        out,
        "STRIDE_CANDIDATE_ENTRY",
        "static_cast<size_t>(Abi().candidate_stride)",
        "targeting_aggro.cpp:STRIDE_CANDIDATE_ENTRY",
        min_count=3,
    )
    out = replace_exact(
        out,
        "base + RVA_GENERATION",
        "base + Abi().rva_tick_generation",
        "targeting_aggro.cpp:RVA_GENERATION",
    )
    out = replace_exact(
        out,
        "RVA_GRENADE_STATE_ARRAY != 0ULL",
        "Abi().rva_grenade_state_ptr != 0ULL",
        "targeting_aggro.cpp:RVA_GRENADE_STATE_ARRAY_chk",
    )
    out = replace_exact(
        out,
        "base + RVA_GRENADE_STATE_ARRAY",
        "base + Abi().rva_grenade_state_ptr",
        "targeting_aggro.cpp:RVA_GRENADE_STATE_ARRAY_val",
    )
    out = replace_exact(
        out,
        "base + RVA_WEAPON_ASSET_TABLE",
        "base + Abi().rva_weapon_asset_table",
        "targeting_aggro.cpp:RVA_WEAPON_ASSET_TABLE",
    )
    out = replace_exact(
        out,
        "base + RVA_COMBAT_STATE_ARRAY",
        "base + Abi().rva_sc710_ptr",
        "targeting_aggro.cpp:RVA_COMBAT_STATE_ARRAY",
    )
    out = replace_exact(
        out,
        "base + RVA_ENTITY_COUNT",
        "base + Abi().rva_candidate_count",
        "targeting_aggro.cpp:RVA_ENTITY_COUNT",
        min_count=3,
    )
    out = replace_exact(
        out,
        "base + RVA_CLIENT_PLAYER_PTRS",
        "base + Abi().rva_client_player_ptrs",
        "targeting_aggro.cpp:RVA_CLIENT_PLAYER_PTRS",
        min_count=4,
    )
    out = replace_exact(
        out,
        "base + RVA_CANDIDATE_ARRAY",
        "base + Abi().rva_candidate_array",
        "targeting_aggro.cpp:RVA_CANDIDATE_ARRAY",
        min_count=3,
    )
    out = replace_exact(
        out,
        "base + RVA_FN_GET_SOLDIER_POS",
        "base + Abi().fn_get_soldier_pos",
        "targeting_aggro.cpp:RVA_FN_GET_SOLDIER_POS",
        min_count=2,
    )
    out = replace_exact(
        out,
        "base + RVA_ENTRY_INPUT_ARRAY",
        "base + Abi().rva_entry_input_array",
        "targeting_aggro.cpp:RVA_ENTRY_INPUT_ARRAY",
    )
    return out


def patch_cu_observer_cpp(src: str) -> str:
    out = src
    out = replace_exact(
        out,
        "d8_base + RVA_V04_TICK_GENERATION",
        "d8_base + Abi().rva_tick_generation",
        "v04_cu_observer.cpp:RVA_V04_TICK_GENERATION",
    )
    out = replace_exact(
        out,
        "d8_base + RVA_V04_ENTRY_INPUT_ARRAY",
        "d8_base + Abi().rva_entry_input_array",
        "v04_cu_observer.cpp:RVA_V04_ENTRY_INPUT_ARRAY",
    )
    return out


def patch_p1_team_supply_cpp(src: str) -> str:
    out = src
    repls = [
        ("bf1bot_base + RVA_BF1_EXE_BASE_PTR", "bf1bot_base + Abi().rva_bf1_exe_base", 1),
        ("bf1bot_base + RVA_NOW_TICK", "bf1bot_base + Abi().rva_global_tick", 1),
        ("bf1bot_base + RVA_GAME_MODE", "bf1bot_base + Abi().rva_ops_mode_word", 1),
        ("bf1bot_base + RVA_TRANSITION_FLAG", "bf1bot_base + Abi().rva_transition_flag", 1),
        ("bf1bot_base + RVA_GENERATION", "bf1bot_base + Abi().rva_tick_generation", 1),
        ("bf1bot_base + RVA_BOT_COUNT", "bf1bot_base + Abi().rva_bot_count", 1),
        ("bf1bot_base + RVA_NATIVE_BOT_CAP", "bf1bot_base + Abi().rva_native_bot_cap", 1),
        ("bf1bot_base + RVA_CLIENT_PLAYER_PTRS", "bf1bot_base + Abi().rva_client_player_ptrs", 1),
        ("bf1bot_base + RVA_BOT_TEAM_ARRAY", "bf1bot_base + Abi().rva_bot_team_array", 2),
    ]
    for old, new, min_c in repls:
        out = replace_exact(out, old, new, f"p1_team_supply.cpp:{old}", min_count=min_c)
    return out


def patch_bot_identity_cpp(src: str) -> str:
    out = src
    out = replace_exact(
        out,
        "bf1bot_base + RVA_BF1_EXE_BASE_PTR",
        "bf1bot_base + Abi().rva_bf1_exe_base",
        "bot_identity.cpp:RVA_BF1_EXE_BASE_PTR",
    )
    out = replace_exact(
        out,
        "bf1bot_base + RVA_CLIENT_PLAYER_PTRS",
        "bf1bot_base + Abi().rva_client_player_ptrs",
        "bot_identity.cpp:RVA_CLIENT_PLAYER_PTRS",
    )
    return out


def patch_vehicle_shared_h(src: str) -> str:
    out = src
    repls = [
        ("constexpr uintptr_t V04_RVA_BF1_EXE_BASE           = 0x003F66B0u;", "constexpr uintptr_t V04_RVA_BF1_EXE_BASE           = 0x004EFAB8u;"),
        ("constexpr uintptr_t V04_RVA_GOAL_ARRAY             = 0x00344940u;", "constexpr uintptr_t V04_RVA_GOAL_ARRAY             = 0x003B8EB0u;"),
        ("constexpr uintptr_t V04_RVA_GOAL_COUNT             = 0x075EB79Cu;", "constexpr uintptr_t V04_RVA_GOAL_COUNT             = 0x075C1394u;"),
        ("constexpr uintptr_t V04_RVA_TEAM_GOAL_MASK_FALL    = 0x003463A0u;", "constexpr uintptr_t V04_RVA_TEAM_GOAL_MASK_FALL    = 0x003BA8F0u;"),
        ("constexpr uintptr_t V04_RVA_TEAM1_GOAL_MASK        = 0x003463B0u;", "constexpr uintptr_t V04_RVA_TEAM1_GOAL_MASK        = 0x003BA900u;"),
        ("constexpr uintptr_t V04_RVA_TEAM2_GOAL_MASK        = 0x003463B8u;", "constexpr uintptr_t V04_RVA_TEAM2_GOAL_MASK        = 0x003BA908u;"),
        ("constexpr uintptr_t V04_RVA_CLIENT_PLAYER_PTRS     = 0x075E3DF0u;", "constexpr uintptr_t V04_RVA_CLIENT_PLAYER_PTRS     = 0x075BFB00u;"),
        ("constexpr uintptr_t V04_RVA_BOT_TEAM_ARRAY         = 0x075D3BC0u;", "constexpr uintptr_t V04_RVA_BOT_TEAM_ARRAY         = 0x075BD2D0u;"),
        ("constexpr uintptr_t V04_RVA_CANDIDATE_ARRAY        = 0x078F96E0u;", "constexpr uintptr_t V04_RVA_CANDIDATE_ARRAY        = 0x0791D0D0u;"),
        ("constexpr uintptr_t V04_RVA_CANDIDATE_COUNT        = 0x075E5820u;", "constexpr uintptr_t V04_RVA_CANDIDATE_COUNT        = 0x075C1360u;"),
        ("constexpr uintptr_t V04_RVA_FN_IN_CAPTURE_ZONE     = 0x000CD490u;", "constexpr uintptr_t V04_RVA_FN_IN_CAPTURE_ZONE     = 0x00107B50u;"),
        ("constexpr uintptr_t V04_RVA_FN_IN_ACTIVE_ZONE      = 0x000B21B0u;", "constexpr uintptr_t V04_RVA_FN_IN_ACTIVE_ZONE      = 0x000EC410u;"),
        ("constexpr uintptr_t V04_RVA_FN_CLEAR_VEH_PATH      = 0x00110C20u;", "constexpr uintptr_t V04_RVA_FN_CLEAR_VEH_PATH      = 0x0014DBF0u;"),
        ("constexpr size_t V04_VSTATE_STRIDE                 = 0xDD0u;", "constexpr size_t V04_VSTATE_STRIDE                 = 0xDE0u;"),
        ("constexpr size_t V04_VSTATE_OFF_VEH_MASK           = 0xD00u;", "constexpr size_t V04_VSTATE_OFF_VEH_MASK           = 0xD10u;"),
        ("constexpr size_t V04_VSTATE_OFF_MACRO_PROG_TICK    = 0xD58u;", "constexpr size_t V04_VSTATE_OFF_MACRO_PROG_TICK    = 0xD68u;"),
        ("constexpr size_t V04_VSTATE_OFF_TEMP_OBS_BEGIN     = 0xD68u;", "constexpr size_t V04_VSTATE_OFF_TEMP_OBS_BEGIN     = 0xD78u;"),
        ("constexpr size_t V04_VSTATE_OFF_TEMP_OBS_END       = 0xD70u;", "constexpr size_t V04_VSTATE_OFF_TEMP_OBS_END       = 0xD80u;"),
        ("constexpr size_t V04_VSTATE_OFF_FWD_SPEED          = 0xD80u;", "constexpr size_t V04_VSTATE_OFF_FWD_SPEED          = 0xD90u;"),
        ("constexpr size_t V04_VSTATE_OFF_REV_UNSTUCK_END    = 0xD90u;", "constexpr size_t V04_VSTATE_OFF_REV_UNSTUCK_END    = 0xDA0u;"),
        ("constexpr size_t V04_VSTATE_OFF_BLACKLIST_BEGIN    = 0xD98u;", "constexpr size_t V04_VSTATE_OFF_BLACKLIST_BEGIN    = 0xDA8u;"),
        ("constexpr size_t V04_VSTATE_OFF_BLACKLIST_END      = 0xDA0u;", "constexpr size_t V04_VSTATE_OFF_BLACKLIST_END      = 0xDB0u;"),
        ("constexpr size_t V04_VSTATE_OFF_OUTER_FALLBACK     = 0xDB0u;", "constexpr size_t V04_VSTATE_OFF_OUTER_FALLBACK     = 0xDC0u;"),
        ("constexpr size_t V04_VSTATE_OFF_OUT_OF_ACTIVE_ZONE = 0xDB2u;", "constexpr size_t V04_VSTATE_OFF_OUT_OF_ACTIVE_ZONE = 0xDC2u;"),
        ("constexpr size_t V04_VSTATE_OFF_RELAX_CAP_ZONE     = 0xDC9u;", "constexpr size_t V04_VSTATE_OFF_RELAX_CAP_ZONE     = 0xDD9u;"),
    ]
    for old, new in repls:
        out = replace_exact(out, old, new, f"v04_vehicle_shared.h:{old[:45]}")
    return out


def patch_vehicle_core_cpp(src: str) -> str:
    return replace_exact(
        src,
        "const uintptr_t ce = dinput8_base + V04_RVA_CANDIDATE_ARRAY + static_cast<size_t>(c) * 0x40u;",
        "const uintptr_t ce = dinput8_base + V04_RVA_CANDIDATE_ARRAY + static_cast<size_t>(c) * 0x48u;",
        "v04_vehicle_core.cpp:CandidateEntry_stride",
    )


def patch_vehicle_build_bat(src: str) -> str:
    out = src
    out = replace_exact(out, "bf1_vehicle_brain_v04", "bf1_vehicle_brain_v05", "vehicle/build.bat:dll", min_count=4)
    out = replace_exact(out, "v04_vehicle_tests.exe", "v05_vehicle_tests.exe", "vehicle/build.bat:exe", min_count=3)
    out = replace_exact(out, "V04 Vehicle Brain", "V05 Vehicle Brain", "vehicle/build.bat:label")
    return out


V05_EXTRA_TESTS_BLOCK = """
void TestV05AbiAndRuntimeConfigContracts() {
    // V05-ABI-1: Brain_GetAbiConfig() 导出非空且默认携带 misaka v0.5 实锤真值 ('ABI5', size 0x238)
    bf1::MisakaAbiConfig* cfg = Brain_GetAbiConfig();
    const bool ok_abi_hdr =
        (cfg != nullptr) &&
        (cfg->magic == bf1::MISAKA_ABI_MAGIC) &&
        (cfg->version == bf1::MISAKA_ABI_VERSION) &&
        (cfg->bot_nav_stride == 0x3630U) &&
        (cfg->candidate_stride == 0x48U) &&
        (cfg->combat_state_stride == 0x710U) &&
        (cfg->rva_global_tick == 0x07CFCDA0ULL) &&
        (cfg->rva_botnav_ptr == 0x0109D468ULL) &&
        (cfg->rva_sc710_ptr == 0x00DDF460ULL) &&
        (cfg->rva_candidate_array == 0x0791D0D0ULL);
    Check(ok_abi_hdr, "V05-ABI-1: Brain_GetAbiConfig exports live MisakaAbiConfig ('ABI5', 0x3630/0x48/0x710)");

    // V05-ABI-2: BotNav 全字段统一 +0x08 偏移实锤校验（无中间穿插错位）
    const bool ok_botnav_shift =
        (offsetof(bf1::BotNav, path_state) == 0x2070U) &&
        (offsetof(bf1::BotNav, navmesh_ptr) == 0x2080U) &&
        (offsetof(bf1::BotNav, goal) == 0x2098U) &&
        (offsetof(bf1::BotNav, point_count) == 0x209CU) &&
        (offsetof(bf1::BotNav, cur_wp_idx) == 0x20A0U) &&
        (offsetof(bf1::BotNav, waypoints) == 0x20A4U) &&
        (offsetof(bf1::BotNav, target_pos) == 0x2FA4U) &&
        (offsetof(bf1::BotNav, fail_count) == 0x2FDCU) &&
        (offsetof(bf1::BotNav, in_goal_core) == 0x3088U) &&
        (offsetof(bf1::BotNav, move_active) == 0x3089U) &&
        (offsetof(bf1::BotNav, fallback_goal) == 0x32B8U) &&
        (offsetof(bf1::BotNav, override_active) == 0x35E0U) &&
        (offsetof(bf1::BotNav, near_target_flag) == 0x362DU) &&
        (sizeof(bf1::BotNav) == 0x3630U);
    Check(ok_botnav_shift, "V05-ABI-2: BotNav (+0x08 uniform shift, sizeof == 0x3630) verified across all 13 fields");

    // V05-ABI-3: CandidateEntry (+0x08 tail growth -> 0x48) 核心头字段零偏移退化
    const bool ok_cand_layout =
        (sizeof(bf1::CandidateEntry) == 0x48U) &&
        (offsetof(bf1::CandidateEntry, player) == 0x00U) &&
        (offsetof(bf1::CandidateEntry, soldier) == 0x08U) &&
        (offsetof(bf1::CandidateEntry, pos) == 0x10U) &&
        (offsetof(bf1::CandidateEntry, team) == 0x1CU) &&
        (sizeof(BrainSharedState) == 0x6C0U);
    Check(ok_cand_layout, "V05-ABI-3: CandidateEntry stride == 0x48 & BrainSharedState == 0x6C0 preserved");

    // V05-ABI-4: 免重编运行时热覆写 MisakaAbiConfig::hook_o_ret_whitelist 即刻生效并可无损恢复（堆分配严守 1MB 栈红线）
    {
        auto rt   = std::make_unique<MockRuntime>();
        auto core = std::make_unique<bf1::BrainCore>();
        core->SetRuntime(rt.get());
        auto& st = core->SharedState();
        st.enable        = 1U;
        st.combat_enable = 1U;

        const uint64_t orig_wl0 = cfg->hook_o_ret_whitelist[0];
        const bf1::Vec3 test_pos{100.0f, 0.0f, 100.0f};

        // 默认未覆盖前，模拟未来 v0.6 新返回地址 0x0013BEE0 应记为 miss
        (void)core->EvaluateRetreatZoneAllow(0U, &test_pos, 0x0013BEE0ULL);
        const bool miss_before_hot_cfg = (st.hook_o_ret_miss_count == 1U);

        // 模拟加载器注入期通过 Brain_GetAbiConfig() 热下发新返回地址，无需重编 C++ DLL
        cfg->hook_o_ret_whitelist[0] = 0x0013BEE0ULL;
        (void)core->EvaluateRetreatZoneAllow(0U, &test_pos, 0x0013BEE0ULL);
        const bool hit_after_hot_cfg =
            (st.hook_o_enter_count == 2U) && (st.hook_o_ret_miss_count == 1U);

        // 恢复默认 v0.5 白名单
        cfg->hook_o_ret_whitelist[0] = orig_wl0;
        Check(miss_before_hot_cfg && hit_after_hot_cfg &&
                  (cfg->hook_o_ret_whitelist[0] == bf1::RVA_V05_HOOK_O_RET_0),
              "V05-ABI-4: Runtime MisakaAbiConfig hot-override updates Hook O whitelist without C++ recompile");
    }
}
"""


def patch_v05_tests_cpp(src: str) -> str:
    nl = "\r\n" if "\r\n" in src else "\n"
    norm = src.replace("\r\n", "\n")

    norm = replace_exact(
        norm,
        '    Check(sizeof(bf1::BotNav) == 0x3628, "ABI: BotNav stride == 0x3628");\n'
        '    Check(offsetof(bf1::BotNav, goal) == 0x2090, "ABI: BotNav::goal == 0x2090");\n'
        '    Check(offsetof(bf1::BotNav, target_pos) == 0x2F9C, "ABI: BotNav::target_pos == 0x2F9C");\n'
        '    Check(offsetof(bf1::BotNav, override_active) == 0x35D8, "ABI: BotNav::override_active == 0x35D8");',
        '    Check(sizeof(bf1::BotNav) == 0x3630, "ABI: BotNav stride == 0x3630");\n'
        '    Check(offsetof(bf1::BotNav, goal) == 0x2098, "ABI: BotNav::goal == 0x2098");\n'
        '    Check(offsetof(bf1::BotNav, target_pos) == 0x2FA4, "ABI: BotNav::target_pos == 0x2FA4");\n'
        '    Check(offsetof(bf1::BotNav, override_active) == 0x35E0, "ABI: BotNav::override_active == 0x35E0");\n'
        '    Check(sizeof(bf1::CandidateEntry) == 0x48, "ABI: CandidateEntry stride == 0x48");\n'
        '    Check(sizeof(bf1::MisakaAbiConfig) == 0x238, "ABI: MisakaAbiConfig == 0x238");',
        "v04_tests.cpp:TestAbiContracts",
    )

    norm = replace_exact(
        norm, "0x000EA754ULL", "bf1::RVA_V05_HOOK_O_RET_0", "v04_tests.cpp:HOOK_O_RET_0", min_count=4
    )
    norm = replace_exact(
        norm, "0x000EA9E2ULL", "bf1::RVA_V05_HOOK_O_RET_1", "v04_tests.cpp:HOOK_O_RET_1", min_count=1
    )
    norm = replace_exact(
        norm, "0x001E7DFFULL", "bf1::RVA_V05_HOOK_O_RET_3", "v04_tests.cpp:HOOK_O_RET_3", min_count=1
    )

    # AIM-4 Medic eff_range=95m fixture requires kPhase1FlagRangeExt (idempotent if v04_tests later adds it)
    aim4_missing_p1 = (
        "        InitBrainSharedStateDefaults(*st);\n"
        "        st->enable          = 1U;\n"
        "        st->combat_enable   = 1U;\n"
        "        st->targeting_flags = 0x0FU;\n\n"
        "        auto human_p_buf = std::make_unique<uint8_t[]>(0x2000U);"
    )
    aim4_with_p1 = (
        "        InitBrainSharedStateDefaults(*st);\n"
        "        st->enable          = 1U;\n"
        "        st->combat_enable   = 1U;\n"
        "        st->targeting_flags = 0x0FU;\n"
        "        st->phase1_flags   |= kPhase1FlagRangeExt;\n\n"
        "        auto human_p_buf = std::make_unique<uint8_t[]>(0x2000U);"
    )
    if aim4_missing_p1 in norm:
        norm = norm.replace(aim4_missing_p1, aim4_with_p1, 1)

    norm = replace_exact(
        norm,
        "} // namespace\n\nint main() {",
        V05_EXTRA_TESTS_BLOCK + "\n} // namespace\n\nint main() {",
        "v04_tests.cpp:namespace_close_before_main",
    )

    norm = replace_exact(
        norm,
        '    std::printf("v04_tests: PASS=%d FAIL=%d\\n", g_pass, g_fail);',
        '    TestV05AbiAndRuntimeConfigContracts();\n'
        '    std::printf("v05_tests: PASS=%d FAIL=%d\\n", g_pass, g_fail);',
        "v04_tests.cpp:main_summary_print",
    )

    return norm.replace("\n", nl)


def main() -> int:
    if not V04_DIR.is_dir():
        print(f"[ERROR] v04_brain directory not found: {V04_DIR}", file=sys.stderr)
        return 1

    manifest_records: List[Dict[str, object]] = []
    updated_count = 0

    # 1. Pure byte-for-byte read-only copies
    for rel in PURE_COPY_REL_PATHS:
        src_p = V04_DIR / rel
        dst_p = V05_DIR / rel
        raw = src_p.read_bytes()
        sha, lines = sha256_and_lines(raw)
        changed = write_if_changed(dst_p, raw)
        if changed:
            updated_count += 1
        manifest_records.append({
            "v04_source": f"v04_brain/{rel}",
            "v05_target": f"v05_brain/{rel}",
            "mode": "copy_unchanged",
            "v04_lines": lines,
            "v04_sha256": sha,
            "v05_lines": lines,
            "v05_sha256": sha,
            "updated_on_disk": changed,
        })

    # 2. Deterministically patched files (all wired to runtime bf1::Abi())
    patched_specs = [
        ("src/terrain_map.cpp", "src/terrain_map.cpp", patch_terrain_map_cpp),
        ("src/brain_core.cpp", "src/brain_core.cpp", patch_brain_core_cpp),
        ("src/targeting_aggro.cpp", "src/targeting_aggro.cpp", patch_targeting_aggro_cpp),
        ("src/v04_cu_observer.cpp", "src/v04_cu_observer.cpp", patch_cu_observer_cpp),
        ("src/p1_team_supply.cpp", "src/p1_team_supply.cpp", patch_p1_team_supply_cpp),
        ("src/bot_identity.cpp", "src/bot_identity.cpp", patch_bot_identity_cpp),
        ("tests/v04_tests.cpp", "tests/v05_tests.cpp", patch_v05_tests_cpp),
        ("vehicle/include/v04_vehicle_shared.h", "vehicle/include/v04_vehicle_shared.h", patch_vehicle_shared_h),
        ("vehicle/src/v04_vehicle_core.cpp", "vehicle/src/v04_vehicle_core.cpp", patch_vehicle_core_cpp),
        ("vehicle/build.bat", "vehicle/build.bat", patch_vehicle_build_bat),
    ]

    has_aim_c1 = False
    has_aim_c2 = False
    has_s51 = False
    has_s52 = False
    for src_rel, dst_rel, patch_fn in patched_specs:
        src_p = V04_DIR / src_rel
        dst_p = V05_DIR / dst_rel
        src_raw = src_p.read_bytes()
        src_sha, src_lines = sha256_and_lines(src_raw)
        src_text = src_raw.decode("utf-8")
        if src_rel == "tests/v04_tests.cpp":
            has_aim_c1 = "TestAimBatchC1Behaviors" in src_text
            has_aim_c2 = "TestAimBatchC2Behaviors" in src_text
            has_s51 = "TestStage5S51MaxBots128" in src_text
            has_s52 = "TestStage5S52OpsAutoBalance" in src_text

        dst_text = patch_fn(src_text)
        dst_raw = dst_text.encode("utf-8")
        dst_sha, dst_lines = sha256_and_lines(dst_raw)
        changed = write_if_changed(dst_p, dst_raw)
        if changed:
            updated_count += 1
        manifest_records.append({
            "v04_source": f"v04_brain/{src_rel}",
            "v05_target": f"v05_brain/{dst_rel}",
            "mode": "deterministic_abi_patch",
            "v04_lines": src_lines,
            "v04_sha256": src_sha,
            "v05_lines": dst_lines,
            "v05_sha256": dst_sha,
            "updated_on_disk": changed,
        })

    SYNC_MANIFEST_PATH.parent.mkdir(parents=True, exist_ok=True)
    manifest = {
        "synced_at_utc": datetime.now(timezone.utc).isoformat(),
        "source_root_read_only": "v04_brain",
        "target_root": "v05_brain",
        "vehicle_hooks_included": True,
        "stage5_s53_minimal_vehicle_present": True,
        "track_c_aim_batch_c1_present": has_aim_c1,
        "track_c_aim_batch_c2_present": has_aim_c2,
        "stage5_s51_max_bots_128_present": has_s51,
        "stage5_s52_ops_auto_balance_present": has_s52,
        "total_synced_files": len(manifest_records),
        "updated_files_this_run": updated_count,
        "files": manifest_records,
    }
    SYNC_MANIFEST_PATH.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(
        f"[OK] v05_port_sync: synced {len(manifest_records)} files from read-only v04_brain -> v05_brain "
        f"(updated={updated_count}, AimC1={has_aim_c1}, AimC2={has_aim_c2}, S5-1={has_s51}, S5-2={has_s52}, S5-3-Veh=True, manifest={SYNC_MANIFEST_PATH})"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
