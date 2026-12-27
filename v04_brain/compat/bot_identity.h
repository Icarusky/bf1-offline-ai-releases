#pragma once

#include <atomic>
#include <cstdint>
#include "bf1_abi.h"
#include "bf1_runtime.h"

namespace bf1 {

// 原生 C++ 换图自动改名 + [PRO] 战排标签模块
// 严格执行原地安全覆写（<= orig_len，绝不替换 Player+0x18 堆指针，100% 杜绝退局 0xc0000005 崩溃）
// 使用独立低优先级一次性后台线程扫描 ClientPlayer（扫完 63 人约 1.5s 即退出），主线程 0 扫描开销
class BotIdentityManager {
public:
    ~BotIdentityManager() noexcept;
    void Reset() noexcept;

    // 供 BrainCore::OnFrameTick 每帧调用（仅每 60t 轻量检测一次；优先走 ClientPlayerManager O(N) 快路径，兜底低优先级后台线程）
    void OnFrameTick(IBf1Runtime& rt,
                     uintptr_t bf1bot_base,
                     uint64_t now_tick,
                     uint32_t difficulty_preset = 2U) noexcept;

    // v2.1.1 Hook W 源头改名入口（纯无状态线程安全：不触碰共享成员，在 SetPlayerName 与 UDP 广播前直接生成 <=15B 唯一短名）
    int32_t FormatCreateBotName(int32_t bot_idx_1based,
                                uint32_t difficulty_preset,
                                uint32_t cur_gen,
                                bool enabled,
                                char* out_buf,
                                size_t out_cap,
                                uint32_t total_bots_hint = 0U) const noexcept;

    // 离线单测接口：生成指定 bot 的最终显示名（确保 1..15B 纯 ASCII、0..253 槽 0 重名，Lv.140+ 自动挂 [PRO]）
    static void BuildSafeDisplayName(int32_t bot_idx,
                                     int32_t rank,
                                     uint32_t round_seed,
                                     char* out_buf,
                                     size_t out_cap) noexcept;

    // 离线单测接口：直接验证原地改名容量门控（短原名/非 BF1Bot_ 绝不越界覆写）
    static bool TrySafeRenamePlayerForTest(uintptr_t player_va,
                                           const char* want_name,
                                           uint8_t* io_orig_cap,
                                           bool* out_wrote) noexcept;

    // 自定义名称库接口（data/bot_names.txt）：供单测注入/清空文本，以及实机由 DLL 相对路径热重载
    static size_t LoadCustomNamesFromTextForTest(const char* utf8_text) noexcept;
    static void   ClearCustomNamesForTest() noexcept;
    static size_t GetLoadedCustomNameCount() noexcept;

private:
    uint64_t last_check_tick_      = 0ULL;
    uint64_t last_bg_scan_tick_    = 0ULL;
    uint32_t round_seed_           = 20261207U;
    uint32_t last_preset_          = 0xFFFFFFFFU;
    uint32_t last_gen_for_seed_    = 0xFFFFFFFFU;
    uint32_t last_custom_pool_gen_ = 0xFFFFFFFFU;
    bool     round_seeded_         = false;
    std::atomic<bool> scan_stop_{false};
    std::atomic<bool> scan_running_{false};
    void*     scan_thread_         = nullptr;
    uintptr_t cached_bf1_base_     = 0ULL;
    size_t    cached_bf1_img_size_ = 0x0A000000ULL;
    uint64_t  server_vt_           = 0ULL;
    std::atomic<uint64_t> discovered_client_vt_{0ULL};
    int32_t   cached_bot_count_    = 0;
    int32_t   built_bot_count_     = 0;
    int32_t   target_active_bots_  = 0;
    int32_t   client_renamed_cnt_  = 0;
    uint8_t   client_done_[MAX_BOTS]{};
    uint8_t   orig_buf_cap_[MAX_BOTS]{};
    uintptr_t server_player_va_[MAX_BOTS]{};
    uintptr_t client_player_va_[MAX_BOTS]{};
    uint64_t  assigned_persona_id_[MAX_BOTS]{};
    char      assigned_names_[MAX_BOTS][16]{};

    void StopScanThread(uint32_t wait_ms) noexcept;
    bool TryFastResolveViaClientPlayerMgr(int32_t bot_count, int32_t& io_confirmed_clients) noexcept;
    void RunClientScanLoop() noexcept;
    static unsigned long __stdcall ClientScanThreadProc(void* param) noexcept;
};

} // namespace bf1
