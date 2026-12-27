#pragma once

#include <cstdint>
#include "bf1_abi.h"
#include "l2_shadow_path.h"

namespace bf1 {

constexpr uint32_t TAC_ATLAS_MAGIC   = 0x31434154U; // 'TAC1'
constexpr uint16_t TAC_ATLAS_VERSION = 3U;          // v3: TacLane 含 pts_y[32] 3D高度过滤 (向后兼容 v1/v2)
constexpr int32_t  TAC_MAX_NODES     = 64;
constexpr int32_t  TAC_MAX_BANS      = 32;
constexpr int32_t  TAC_MAX_LANES     = 16;
constexpr int32_t  TAC_MAX_LANE_PTS  = 32;
constexpr int32_t  TAC_V2_LANE_PTS   = 24;

#pragma pack(push, 1)
struct TacHeader {
    uint32_t magic;       // 'TAC1'
    uint16_t version;     // 1, 2, or 3 (backward compatible)
    uint16_t node_count;  // <= 64
    uint16_t ban_count;   // <= 32
    uint16_t lane_count;  // <= 16 (0 in v1)
    float    fp_x[2];     // 2 个锚点旗点 X 坐标指纹 (容差 15m)
    float    fp_z[2];     // 2 个锚点旗点 Z 坐标指纹
};

struct TacNode {
    float    x, y, z;
    uint8_t  kind;        // 1=2FWindow, 2=SniperOverlook, 3=MgNest
    uint8_t  class_mask;  // bit0=Assault, bit1=Medic, bit2=Support, bit3=Recon
    uint8_t  capacity;    // 最大同时驻留人数 (默认 1~2)
    uint8_t  radius_m;    // 有效吸附半径
    int8_t   aim_dx;      // 量化理想朝向 X (-127..127)
    int8_t   aim_dz;      // 量化理想朝向 Z (-127..127)
    uint16_t flags;       // bit0=ray_verified
    float    score;       // 优先级权重 [0.1..5.0]
    uint8_t  team_mask;   // 0/3=双方通用, 1=仅Team1, 2=仅Team2 (向后兼容旧版全0)
    uint8_t  reserved[3];
};

struct TacBanZone {
    float x, y, z;
    float radius;
    float penalty;
};

struct TacLaneV2 {
    uint8_t  pt_count;                 // 2..24
    uint8_t  class_mask;               // bit0..3=class, bit4..5=team_mask
    uint8_t  half_width_m;             // 走廊半宽
    uint8_t  bias_x100;                // 走廊外相对软惩罚 * 100
    float    pts_x[TAC_V2_LANE_PTS];
    float    pts_z[TAC_V2_LANE_PTS];
};

struct TacLane {
    uint8_t  pt_count;                 // 2..32
    uint8_t  class_mask;               // bit0..3=class, bit4..5=team_mask
    uint8_t  half_width_m;             // 走廊半宽 (室内默认 4m, 室外默认 5~7m)
    uint8_t  bias_x100;                // 走廊外相对软惩罚 * 100 (默认 28 => +0.28x)
    float    pts_x[TAC_MAX_LANE_PTS];  // 路标点 X
    float    pts_y[TAC_MAX_LANE_PTS];  // 路标点 Y (0 表示无高度约束)
    float    pts_z[TAC_MAX_LANE_PTS];  // 路标点 Z
};
#pragma pack(pop)

static_assert(sizeof(TacHeader) == 28, "TacHeader must be 28 bytes");
static_assert(sizeof(TacNode) == 28, "TacNode must be 28 bytes");
static_assert(sizeof(TacBanZone) == 20, "TacBanZone must be 20 bytes");
static_assert(sizeof(TacLaneV2) == 196, "TacLaneV2 must be 196 bytes");
static_assert(sizeof(TacLane) == 388, "TacLane must be 388 bytes");

// ============================================================================
// TacticalAtlas: Tier-2 轻量数据驱动地图战术图谱 (.tac.bin)
//   - 换图时按双旗点坐标指纹 O(1) 自动匹配加载 maps/*.tac.bin (<0.1ms)
//   - 自动将静态坏点注入 L2ShadowPath，为 Support/Recon 提供经验证的 2F/架枪高点
//   - 找不到图谱或路径失败时 100% 无缝回退 Tier-1 通用 .nav，绝不破坏正常走线
// ============================================================================
class TacticalAtlas {
public:
    void Reset() noexcept;

    // 离线单测/内置装载入口：从内存缓冲区解析 .tac.bin 并校验是否匹配当前旗点指纹
    bool LoadFromMemory(const uint8_t* data, size_t size, const Vec3* goal_positions, int32_t goal_cnt) noexcept;

    // 生产环境：自动扫描 maps/*.tac.bin 按当前旗点指纹匹配并装填（找不到则回退内置最小静态坏点）
    bool SyncForGoals(const Vec3* goal_positions, int32_t goal_cnt, L2ShadowPath& l2) noexcept;

    // 为 Support/Recon 在目标旗点 12..62m 内匹配未被占满且符合阵营的黄金架枪/二楼窗口位
    bool SelectBestNode(int32_t bot_class,
                        const Vec3& bot_pos,
                        const Vec3& goal_pos,
                        const Vec3* occupied_tps,
                        int32_t occupied_cnt,
                        Vec3& out_pos,
                        bool& out_is_high_vantage,
                        bool* out_has_aim_yaw = nullptr,
                        float* out_aim_yaw = nullptr,
                        int32_t team = 0) const noexcept;

    // 查询 Hook D 热门突击/绕后走廊相对软惩罚（支持 3D 高度隔离、室内收窄半宽、贴墙防蹭墙、阵营过滤）
    float QueryLaneOutsidePenalty(int32_t bot_class,
                                  float wx,
                                  float wy,
                                  float wz,
                                  int32_t team = 0,
                                  bool indoor_fine_grid = false,
                                  bool near_wall = false) const noexcept;

    bool     IsLoaded() const noexcept { return loaded_; }
    int32_t  NodeCount() const noexcept { return node_count_; }
    int32_t  BanCount() const noexcept { return ban_count_; }
    int32_t  LaneCount() const noexcept { return lane_count_; }
    uint32_t FingerprintHash() const noexcept { return loaded_fp_hash_; }

private:
    struct LaneBBox {
        float min_x, max_x, min_z, max_z;
    };
    struct LaneSegPrecomp {
        float ax, az;
        float vx, vz;
        float inv_len2;
        float min_x, max_x, min_z, max_z;
    };

    bool       loaded_ = false;
    uint32_t   loaded_fp_hash_ = 0U;
    int32_t    node_count_ = 0;
    int32_t    ban_count_  = 0;
    int32_t    lane_count_ = 0;
    TacNode    nodes_[TAC_MAX_NODES]{};
    TacBanZone bans_[TAC_MAX_BANS]{};
    TacLane    lanes_[TAC_MAX_LANES]{};
    LaneBBox   lane_bbox_[TAC_MAX_LANES]{};
    LaneSegPrecomp lane_segs_[TAC_MAX_LANES][TAC_MAX_LANE_PTS - 1]{};

    static bool MatchesFingerprint(const TacHeader& hdr, const Vec3* goal_positions, int32_t goal_cnt) noexcept;
    static uint32_t ComputeGoalsHash(const Vec3* goal_positions, int32_t goal_cnt) noexcept;
    void RebuildLaneBBoxes() noexcept;
    void ApplyBansToL2(L2ShadowPath& l2) const noexcept;
};

} // namespace bf1
