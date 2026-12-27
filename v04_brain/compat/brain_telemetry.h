#pragma once

#include <atomic>
#include <cstdint>

namespace bf1 {

enum class TelemetryEvent : uint8_t {
    L1_SOLVE           = 1,
    L1_GOAL_WRITE      = 2,
    L1_DEFEND_REDIRECT = 3,
    L2_SHADOW_HIT      = 4,
    L2_DEADZONE_ADD    = 5,
    L3_LOOKAHEAD       = 6,
    L3_FRIEND_SLIDE    = 7,
    L3_UNSTUCK_L1      = 8,
    L3_UNSTUCK_L2_JUMP = 9,
    L3_UNSTUCK_L3_DZ   = 10,
};

struct TelemetryRecord {
    uint64_t       tick;
    int32_t        bot_idx;
    TelemetryEvent event;
    int32_t        arg0;
    float          farg0;
    float          farg1;
};

class BrainTelemetry {
public:
    static constexpr size_t RING_CAPACITY    = 2048;
    static constexpr size_t PERF_QUEUE_SLOTS = 16;
    static constexpr size_t PERF_LINE_MAX    = 512;

    ~BrainTelemetry() noexcept;

    void Reset() noexcept;
    void Record(uint32_t log_enable, uint64_t tick, int32_t bot_idx,
                TelemetryEvent ev, int32_t arg0 = 0, float farg0 = 0.0f, float farg1 = 0.0f) noexcept;
    void MaybeFlush(uint32_t log_enable, uint64_t frame_ticks) noexcept;
    void SetLogPath(const char* path) noexcept;
    void WritePerfLine(const char* line) noexcept;
    void Shutdown(bool process_terminating = false) noexcept;

private:
    static unsigned long __stdcall AsyncWriterProc(void* param) noexcept;
    void EnsureWriterStarted() noexcept;
    void DrainPerfQueueToDisk() noexcept;

    TelemetryRecord ring_[RING_CAPACITY]{};
    size_t          write_idx_ = 0;
    size_t          read_idx_  = 0;
    size_t          count_     = 0;
    const char*     log_path_  = "reports/brain_telemetry.log";

    // P0-4: 定长无锁 SPSC 异步日志队列，彻底消灭主线程 fopen_s/fprintf/fclose 尖峰
    char                  perf_slots_[PERF_QUEUE_SLOTS][PERF_LINE_MAX]{};
    std::atomic<uint32_t> perf_head_{0U};
    std::atomic<uint32_t> perf_tail_{0U};
    std::atomic<bool>     writer_stop_{false};
    std::atomic<bool>     writer_started_{false};
    void*                 writer_thread_ = nullptr;
    void*                 writer_event_  = nullptr;
};

} // namespace bf1
