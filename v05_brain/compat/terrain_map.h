#pragma once

#include <atomic>
#include <cstdint>
#include <vector>
#include "bf1_abi.h"

namespace bf1 {

class IBf1Runtime;

// M1 空间底座：直接零开销 O(1) 读取 bf1bot.dll 原生 .nav 6-layer 体素网格 (GS2 实锤布局)
// nav 结构体 (0x80B):
//   +0x20 origin_x (f32), +0x24 origin_z (f32), +0x28 cell_size (f32)
//   +0x2C width (i32),    +0x30 height (i32)
//   +0x38 float* heights  (width * height * 6)
//   +0x40 uint8_t* flags  (bit0=walkable, bit1=hazard)
//   +0x48 uint8_t* conn   (8向可通行位掩码: 0xFF=全通, !=0xFF=贴墙/边)
//   +0x50 uint8_t* vault_drop_mask
//   +0x58 int32_t state   (== 2 表示已就绪)
//   +0x70 uint32_t nav_id
struct NavMeshHeader {
    const void*    raw_ptr      = nullptr;
    float          origin_x     = 0.0f;
    float          origin_z     = 0.0f;
    float          cell_size    = 0.0f;
    int32_t        width        = 0;
    int32_t        height       = 0;
    const float*   heights      = nullptr;
    const uint8_t* flags        = nullptr;
    const uint8_t* conn         = nullptr;
    const uint8_t* blocked_conn = nullptr; // +0x78 动态阻断边掩码（可为空）
    int32_t        state        = 0;
    uint32_t       nav_id       = 0;
    bool           valid        = false;

    inline bool CoversXZ(float x, float z) const noexcept {
        if (!valid || cell_size <= 0.0f || width <= 0 || height <= 0) return false;
        return (x >= origin_x) && (x < origin_x + static_cast<float>(width) * cell_size) &&
               (z >= origin_z) && (z < origin_z + static_cast<float>(height) * cell_size);
    }
};

struct NavExtraLink {
    int32_t from_node = -1;
    int32_t to_node   = -1;
};

struct NavCellSample {
    bool    valid       = false;
    bool    walkable    = false;
    bool    near_wall   = false;
    bool    has_upper   = false; // 该 XZ 格存在高出当前层 >= 2.2m 的二楼/高台
    uint8_t conn_mask   = 0xFF;  // 8 向可通行位掩码 (~conn_mask 即墙体方位)
    float   height      = 0.0f;
    int32_t node_id     = -1;
};

// Stage 3 精简架构底座: 切图一次性预计算的 .nav 体素语义位图（每可走节点 1 字节，运行时 O(1) 无锁查表）
constexpr uint8_t kSemWallCover    = 0x01U; // conn != 0xFF 自身贴墙
constexpr uint8_t kSemNearCover    = 0x02U; // conn == 0xFF 但 1 格内紧邻贴墙（不蹭墙的安全阴影带）
constexpr uint8_t kSemRoofedIndoor = 0x04U; // 同 XZ 存在 >= +2.4m 上层（室内/拱廊/桥下）
constexpr uint8_t kSemUpperFloor   = 0x08U; // layer >= 1 且高出本 XZ 底层 >= +2.4m（二楼阳台/高台）
constexpr uint8_t kSemTrenchDip    = 0x10U; // 战壕/反斜面凹槽（严格排除室内叠层与建筑楼梯坡道）
constexpr uint8_t kSemOpenExposed  = 0x20U; // 半径 2 格内无墙/无室内/无战壕的开阔暴露区

// S4.5-Amiens: 亚眠 (MP_Amiens) 征服模式特供 C/D 二楼走廊与临街/桥楼架枪窗位辅助位图（非征服亚眠 0 分配、0 触发）
constexpr uint8_t kAmiensUpperCorridor  = 0x01U; // 二楼穿插走廊主干 (pc >= 4 或邻接主干的临窗格)
constexpr uint8_t kAmiensUpperWindow    = 0x02U; // 二楼临街/临铁轨架枪窗台
constexpr uint8_t kAmiensStairRamp      = 0x04U; // 1F<->2F 楼梯斜坡格
constexpr uint8_t kAmiensTransitCluster = 0x08U; // 双出口贯通走廊簇 (distinct_portals >= 2 && portal_span >= 14.0m)
constexpr uint8_t kAmiensWindowChecked  = 0x10U; // 主线程 BotRaycastClear 已完成物理视线验真
constexpr uint8_t kAmiensWindowLosFlag  = 0x20U; // LOS_FLAG: 物理通视 C/D 旗占点圈
constexpr uint8_t kAmiensWindowLosDuel  = 0x40U; // LOS_DUEL: 物理通视对面二楼窗线

struct AmiensStairPortal {
    Vec3     entry_1f{};
    Vec3     top_2f{};
    uint32_t upper_nav_id    = 0U;
    uint16_t cluster_id      = 0U;
    bool     bridged_1f      = false;
    bool     transit_cluster = false;
};

struct AmiensWindowCandidate {
    uint32_t nav_id          = 0U;
    int32_t  node_idx        = -1;
    uint16_t cluster_id      = 0U;
    uint8_t  los_flags       = 0U; // kAmiensWindowChecked | kAmiensWindowLosFlag | kAmiensWindowLosDuel
    Vec3     pos{};
    Vec3     duel_target{};
    bool     has_duel_target = false;
    bool     is_curated      = false; // v0.3 maps/amiens.tac.json C/D 精选窗
    bool     has_curated_aim = false;
    float    curated_aim_yaw = 0.0f;
};

// Wave 1.3: 独立只读 PE64 导出结构体（0 字节改动 BrainSharedState 0x6C0，非亚眠零逻辑影响）
struct alignas(8) V04AmiensDiag {
    uint32_t magic;                 // +0x00: 0x35344D41u ("AM45")
    uint32_t version;               // +0x04: 1u
    uint32_t amiens_active;         // +0x08: 0/1 当前是否锁住亚眠
    uint32_t lock_source;           // +0x0C: 0=none, 1=native, 2=fingerprint
    uint32_t built_slots;           // +0x10: NavSemanticMap 已构建槽数
    uint32_t bridged_portals;       // +0x14: 已桥接楼梯入口数
    uint32_t corridor_nodes;        // +0x18: kAmiensUpperCorridor 节点数
    uint32_t window_nodes;          // +0x1C: kAmiensUpperWindow 节点数
    uint32_t cd_goal_has_upper;     // +0x20: 命中 C/D 二楼的旗点数
    uint32_t stage1_guides;         // +0x24: ResolveAmiensActiveNavTarget 导向 entry_1f 次数
    uint32_t stage2_triggers;       // +0x28: stage2_clear 切向 2F 触发次数
    uint32_t cur_nav_match_cnt;     // +0x2C: cur_nav_id == route.upper_nav_id 命中次数
    uint32_t wait_submesh_at_entry; // +0x30: 距 entry_1f <= 4m 仍未切入子网格次数
    uint32_t fail_drops;            // +0x34: 亚眠 2F TPS 因 fail_count>=1 或无路超时降级次数
    uint32_t breaker_trips;         // +0x38: 单旗二楼熔断触发次数
    uint32_t arrived_2f_cnt;        // +0x3C: 实机判达二楼次数
    uint32_t live_bots_y_above_672; // +0x40: 当前帧存活 Bot 中 y >= 67.2f 人数
    uint32_t last_entry_dist_cm;    // +0x44: 最近一次距 entry_1f 水平距离 (cm)
    uint32_t last_active_nav_id;    // +0x48: 最近一次 Bot 当前 nav_id
    uint32_t last_target_nav_id;    // +0x4C: 最近一次目标 2F upper_nav_id
};
static_assert(sizeof(V04AmiensDiag) == 0x50, "V04AmiensDiag size must be 0x50");

#if defined(_WIN32) && defined(BRAIN_BUILD_DLL)
#define V04_AMIENS_DIAG_EXPORT __declspec(dllexport)
#else
#define V04_AMIENS_DIAG_EXPORT
#endif

extern "C" V04_AMIENS_DIAG_EXPORT V04AmiensDiag g_v04_amiens_diag;
void ResetV04AmiensDiag() noexcept;

class NavSemanticMap {
public:
    static constexpr int32_t kMaxSlots             = 16; // 兼容亚眠(3+网格)及全图多子网格建筑，彻底杜绝 2 槽驱逐导致的每帧全图 BFS 重建掉帧风暴！
    static constexpr int32_t kMaxAmiensPortals     = 32;
    static constexpr int32_t kMaxAmiensWindowCands = 96;

    void Reset() noexcept;

    // 仅主线程每帧调用：当 hdr.nav_id 未在 2 槽缓存命中时一次性离线扫描构建 (<8ms)，
    // 含地面连通可达性过滤（8向连通楼梯坡道 + 原生 extra_link 扶梯），原子 release 发布给 A* 线程只读
    void BuildIfNeeded(const NavMeshHeader& hdr,
                       uintptr_t dinput8_base = 0ULL,
                       const NavExtraLink* extra_links = nullptr,
                       int32_t extra_link_cnt = 0) noexcept;

    // 线程安全无锁 O(1) 查表（供 Hook D 寻路线程与主线程共用）
    uint8_t QueryNode(uint32_t nav_id, int32_t node_idx) const noexcept;
    uint8_t QueryAt(const NavMeshHeader& hdr, float x, float y, float z) const noexcept;

    // 双网格安全查询：优先按 preferred_nav_ptr 所在网格查 (x,y,z)，越界/子网格未覆盖时自动回退 2 槽中覆盖该坐标的主地图网格
    uint8_t QueryBestAt(const void* preferred_nav_ptr, float x, float y, float z) const noexcept;
    bool    ResolveHeaderForPoint(const void* preferred_nav_ptr, float x, float z, NavMeshHeader& out_hdr) const noexcept;

    bool IsReady(uint32_t nav_id) const noexcept {
        if (nav_id == 0U) return false;
        const int32_t n = active_slots_.load(std::memory_order_acquire);
        for (int32_t s = 0; s < n && s < kMaxSlots; ++s) {
            if (slots_[s].ready_nav_id.load(std::memory_order_acquire) == nav_id) {
                return true;
            }
        }
        return false;
    }

    // 零 SEH O(active_slots) 指针命中检查（用于主线程预热跳过已构建网格，以及 A* 线程免 SEH 读 Header + 语义数组）
    bool HasRawPtr(const void* raw_ptr) const noexcept {
        if (raw_ptr == nullptr) return false;
        const int32_t n = active_slots_.load(std::memory_order_acquire);
        for (int32_t s = 0; s < n && s < kMaxSlots; ++s) {
            if (slots_[s].ready_nav_id.load(std::memory_order_acquire) != 0U &&
                slots_[s].built_hdr.raw_ptr == raw_ptr) {
                return true;
            }
        }
        return false;
    }

    bool GetHeaderByRawPtr(const void* raw_ptr,
                           NavMeshHeader& out_hdr,
                           const uint8_t** out_sem_ptr = nullptr,
                           size_t* out_sem_size = nullptr,
                           const uint8_t** out_amiens_aux_ptr = nullptr) const noexcept {
        if (raw_ptr == nullptr) return false;
        const int32_t n = active_slots_.load(std::memory_order_acquire);
        for (int32_t s = 0; s < n && s < kMaxSlots; ++s) {
            if (slots_[s].ready_nav_id.load(std::memory_order_acquire) != 0U &&
                slots_[s].built_hdr.valid &&
                slots_[s].built_hdr.raw_ptr == raw_ptr) {
                out_hdr = slots_[s].built_hdr;
                if (out_sem_ptr != nullptr && out_sem_size != nullptr) {
                    *out_sem_ptr  = slots_[s].sem.data();
                    *out_sem_size = slots_[s].sem.size();
                }
                if (out_amiens_aux_ptr != nullptr) {
                    if (amiens_cd_active_.load(std::memory_order_acquire) &&
                        slots_[s].amiens_aux_ready.load(std::memory_order_acquire) &&
                        slots_[s].amiens_aux.size() == slots_[s].sem.size()) {
                        *out_amiens_aux_ptr = slots_[s].amiens_aux.data();
                    } else {
                        *out_amiens_aux_ptr = nullptr;
                    }
                }
                return true;
            }
        }
        return false;
    }

    // 在据点周围优先检索语义合法的二楼高台 (want_upper=true) 或近墙/战壕/室内侧翼掩体格
    bool FindBestSemanticTps(const NavMeshHeader& hdr,
                             const Vec3& goal_pos,
                             const Vec3& hint_pos,
                             bool want_upper,
                             Vec3& out_pos,
                             bool& out_is_upper,
                             float max_upper_radius = 48.0f,
                             float max_ground_r = 20.0f,
                             bool prefer_roofed_indoor = false) const noexcept;

    // Wave 2C (专题 C): 探测旗点周边 [min_r, max_r] 是否存在 >= min_nodes 个地面/扶梯可达的 kSemUpperFloor 节点（按 slot+goal 缓存）
    bool HasReachableUpperNearGoal(const NavMeshHeader& hdr,
                                   int32_t goal_id,
                                   const Vec3& goal_pos,
                                   float min_r = 6.0f,
                                   float max_r = 45.0f,
                                   int32_t min_nodes = 10) const noexcept;

    // Wave 2C (专题 D): 扫描旗点周边 [0, scan_radius] 全部 6 层可走节点，统计同时满足 kSemRoofedIndoor 且
    // rt->IsPointInGoalCaptureZone(goal_id, node_pos) 的室内占领节点数及质心层高 indoor_ref_y
    bool FindIndoorCaptureAnchor(const NavMeshHeader& hdr,
                                 int32_t goal_id,
                                 const Vec3& goal_pos,
                                 const IBf1Runtime* rt,
                                 int32_t& out_indoor_nodes,
                                 float& out_indoor_ref_y,
                                 float scan_radius = 18.0f,
                                 int32_t min_nodes = 8) const noexcept;

    // S4.5-Amiens: 亚眠 C/D 二楼总闸与跨子网格楼梯桥接/多窗分散选点/O(1)跨表校验接口
    bool IsAmiensCdActive() const noexcept {
        return amiens_cd_active_.load(std::memory_order_acquire);
    }
    void    SetAmiensCdActive(bool active) noexcept;
    bool    HasFineBuildingSubmesh(float max_cell_size = 0.60f) const noexcept;
    int32_t GetBuiltSlotCount() const noexcept;
    uint8_t QueryAmiensAuxNode(uint32_t nav_id, int32_t node_idx) const noexcept;
    void    BridgeAmiensCrossMeshPortals() noexcept;
    bool    GoalHasAmiensCdUpper(int32_t goal_id, const Vec3& goal_pos) const noexcept;
    bool    FindAmiensCdUpperTps(const Vec3& goal_pos,
                                 const Vec3& bot_pos,
                                 const Vec3& hint_pos,
                                 bool want_window,
                                 const Vec3* occupied_tps,
                                 int32_t occupied_cnt,
                                 Vec3& out_tps_pos,
                                 Vec3& out_entry_1f,
                                 uint32_t& out_upper_nav_id,
                                 bool* out_has_aim_yaw = nullptr,
                                 float* out_aim_yaw = nullptr,
                                 const Vec3* active_entries = nullptr,
                                 int32_t active_entry_cnt = 0,
                                 bool prefer_duel_aim = false) const noexcept;
    bool    FindAmiensTransitBridge(const Vec3& bot_pos,
                                    const Vec3& goal_pos,
                                    const Vec3* active_entries,
                                    int32_t active_entry_cnt,
                                    Vec3& out_entry_src,
                                    Vec3& out_top_dst,
                                    uint32_t& out_upper_nav_id) const noexcept;
    bool    GetNextUnverifiedAmiensWindow(AmiensWindowCandidate& out_cand) const noexcept;
    void    CommitAmiensWindowLos(uint32_t nav_id,
                                  int32_t node_idx,
                                  bool los_flag,
                                  bool los_duel,
                                  const Vec3& duel_target,
                                  bool has_duel_target) noexcept;
    void    SetAmiensBridgeRelayMask(uint64_t mask) const noexcept {
        amiens_bridge_relay_mask_.store(mask, std::memory_order_release);
    }
    uint64_t GetAmiensBridgeRelayMask() const noexcept {
        return amiens_bridge_relay_mask_.load(std::memory_order_acquire);
    }
    bool    ValidateAmiensUpperTps(const Vec3& tps_pos,
                                   const Vec3& goal_pos,
                                   Vec3& out_safe_pos,
                                   uint32_t preferred_upper_nav_id = 0U) const noexcept;
    void    SyncAmiensDiagTopology() const noexcept;

private:
    struct Slot {
        std::atomic<uint32_t>     ready_nav_id{0U};
        uint32_t                  built_nav_id = 0U;
        int32_t                   built_width  = 0;
        int32_t                   built_height = 0;
        NavMeshHeader             built_hdr{};
        std::vector<uint8_t>      sem;
        std::vector<NavExtraLink> built_links;
        std::vector<uint8_t>      amiens_aux;
        std::vector<uint16_t>     amiens_node_cluster;
        std::vector<uint8_t>      amiens_main_1f;
        AmiensStairPortal         amiens_portals[kMaxAmiensPortals]{};
        int32_t                   amiens_portal_cnt = 0;
        bool                      amiens_built      = false;
        bool                      amiens_bridged    = false;
        std::atomic<bool>         amiens_aux_ready{false};
        mutable uint8_t           upper_goal_cache[MAX_GOALS]{};
        mutable Vec3              upper_goal_pos[MAX_GOALS]{};
        mutable uint8_t           indoor_goal_cache[MAX_GOALS]{};
        mutable int32_t           indoor_goal_nodes[MAX_GOALS]{};
        mutable float             indoor_goal_ref_y[MAX_GOALS]{};
        mutable Vec3              indoor_goal_pos[MAX_GOALS]{};
        mutable const void*       indoor_goal_rt[MAX_GOALS]{};
    };
    const Slot* FindReadySlot(uint32_t nav_id) const noexcept;
    void        BuildAmiensVerifiedUpper(Slot& sl) noexcept;
    void        RebuildAmiensWindowCandidates() noexcept;

    Slot                  slots_[kMaxSlots]{};
    std::atomic<int32_t>  active_slots_{0};
    int32_t               next_evict_ = 0;
    std::atomic<bool>     amiens_cd_active_{false};
    mutable std::atomic<uint64_t> amiens_bridge_relay_mask_{0ULL};
    mutable uint8_t       amiens_cd_goal_cache_[MAX_GOALS]{};
    mutable Vec3          amiens_cd_goal_pos_[MAX_GOALS]{};
    AmiensWindowCandidate amiens_windows_[kMaxAmiensWindowCands]{};
    int32_t               amiens_window_cnt_ = 0;
};

class TerrainMap {
public:
    // 从任意合法 BotNav::navmesh_ptr 安全解析只读视图（带 SEH + 指针/维度护栏）
    static bool ReadHeader(const void* navmesh_ptr, NavMeshHeader& out) noexcept;

    // 严格 O(1) 查询世界坐标 (x, y, z) 对应的 .nav 网格层、贴墙掩码与二楼信息
    static NavCellSample SampleAt(const NavMeshHeader& hdr, float x, float y, float z) noexcept;

    // 零射线预算 .nav 2D 防无视遮挡前瞻检查（沿 start -> end 做最多 5 步采样，遇不可走格或剧烈高差返回 false）
    static bool HasWalkableLine2D(const NavMeshHeader& hdr, const Vec3& start, const Vec3& end) noexcept;

    // 精确判断航点是否为真正的门/梯子/连接器（修复 GS2 实锤的细网格 0.16m 全路径误标死结！）
    // 原生 wp_node_flags (+0xC34) 为 int16_t: >= 0 为真实 extra_link，-1/-2 为普通网格点
    static inline bool IsTrueConnectorWaypoint(const BotNav& nav, int32_t wp_idx) noexcept {
        if (wp_idx < 0 || wp_idx >= MAX_WAYPOINTS) {
            return false;
        }
        const int16_t flag = static_cast<int16_t>(nav.wp_node_flags[wp_idx]);
        return (flag >= 0);
    }

    // 读取某邻接节点的贴墙标志（供 Hook D 衰减原生 1.5x 贴墙惩罚、打破中轴单线排队）
    static bool IsNodeNearWall(const NavMeshHeader& hdr, int32_t node_idx) noexcept;

    // M2: 在候选点周围将盲极坐标投影到最近的合法可走 .nav 格（优先贴墙掩体 / 二楼高台）
    static bool ProjectToWalkableTps(const NavMeshHeader& hdr,
                                     const Vec3& cand,
                                     bool prefer_wall_cover,
                                     bool prefer_upper_layer,
                                     Vec3& out_pos) noexcept;

    // M2: 为中远距开阔地遇敌寻找 3.0~9.0m 内一步可达的横向/微退贴墙掩体（严格拒绝背身长跑或迎敌送死）
    static bool FindNearbyCover(const NavMeshHeader& hdr,
                                const Vec3& bot_pos,
                                const Vec3& threat_pos,
                                float min_r,
                                float max_r,
                                Vec3& out_cover) noexcept;

    // Phase 1 (P0-4): 校验当前格 ~conn_mask 是否有面向威胁源的真实遮挡边 (>= 0.35)
    static bool HasShieldFacingThreat(const NavCellSample& smp,
                                      const Vec3& bot_pos,
                                      const Vec3& threat_pos) noexcept;

    // Phase 1 (P0-4): 窄廊检测（8 方向受阻 >= 5 边时禁蹲/禁架枪，防堵死通道）
    static bool IsNarrowCorridor(const NavCellSample& smp) noexcept;
};

} // namespace bf1
