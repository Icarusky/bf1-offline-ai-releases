#include "terrain_map.h"
#include "bf1_runtime.h"

#include <algorithm>
#include <cmath>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace bf1 {

namespace {

constexpr int32_t kNavLayers    = 6;
constexpr int64_t kMaxNavCells  = 0xF42400LL; // 16,000,000 (.nav 加载器硬上限)

static bool SehReadHeaderRaw(const void* navmesh_ptr, NavMeshHeader* out) noexcept {
#if defined(_WIN32)
    __try {
        const auto* b = reinterpret_cast<const uint8_t*>(navmesh_ptr);
        const float   ox   = *reinterpret_cast<const float*>(b + 0x20);
        const float   oz   = *reinterpret_cast<const float*>(b + 0x24);
        const float   cs   = *reinterpret_cast<const float*>(b + 0x28);
        const int32_t w    = *reinterpret_cast<const int32_t*>(b + 0x2C);
        const int32_t h    = *reinterpret_cast<const int32_t*>(b + 0x30);
        const uintptr_t hp = *reinterpret_cast<const uintptr_t*>(b + 0x38);
        const uintptr_t fp = *reinterpret_cast<const uintptr_t*>(b + 0x40);
        const uintptr_t cp = *reinterpret_cast<const uintptr_t*>(b + 0x48);
        const int32_t st   = *reinterpret_cast<const int32_t*>(b + 0x58);
        const uint32_t nid = *reinterpret_cast<const uint32_t*>(b + 0x70);
        const uintptr_t bp = *reinterpret_cast<const uintptr_t*>(b + 0x78);

        if (w <= 0 || h <= 0 || static_cast<int64_t>(w) * static_cast<int64_t>(h) >= kMaxNavCells) {
            return false;
        }
        if (!std::isfinite(ox) || !std::isfinite(oz) || !std::isfinite(cs) || cs <= 0.0f || cs > 100.0f) {
            return false;
        }
        if (!IsValidUserPtr(hp) || !IsValidUserPtr(fp) || !IsValidUserPtr(cp)) {
            return false;
        }
        // 在生产环境 nav->state == 2 表示完整就绪；离线单测可传 2
        if (st != 2) {
            return false;
        }
        out->raw_ptr      = navmesh_ptr;
        out->origin_x     = ox;
        out->origin_z     = oz;
        out->cell_size    = cs;
        out->width        = w;
        out->height       = h;
        out->heights      = reinterpret_cast<const float*>(hp);
        out->flags        = reinterpret_cast<const uint8_t*>(fp);
        out->conn         = reinterpret_cast<const uint8_t*>(cp);
        out->blocked_conn = IsValidUserPtr(bp) ? reinterpret_cast<const uint8_t*>(bp) : nullptr;
        out->state        = st;
        out->nav_id       = nid;
        out->valid        = true;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    (void)navmesh_ptr;
    (void)out;
    return false;
#endif
}

static bool SehSampleCellRaw(const NavMeshHeader* hdr, int32_t cell_idx, float ref_y, NavCellSample* out) noexcept {
#if defined(_WIN32)
    __try {
        const int32_t base_node = cell_idx * kNavLayers;
        int32_t best_layer = -1;
        float   best_dy    = 1e9f;
        float   best_y     = 0.0f;

        for (int32_t l = 0; l < kNavLayers; ++l) {
            const int32_t nid = base_node + l;
            if ((hdr->flags[nid] & 1U) == 0U) {
                continue;
            }
            const float hy = hdr->heights[nid];
            const float dy = std::fabs(hy - ref_y);
            if (dy < best_dy) {
                best_dy    = dy;
                best_layer = l;
                best_y     = hy;
            }
        }
        if (best_layer < 0 || best_dy > 2.5f) {
            return false;
        }

        const int32_t best_nid = base_node + best_layer;
        const uint8_t cm       = hdr->conn[best_nid];

        bool has_upper = false;
        for (int32_t l = 0; l < kNavLayers; ++l) {
            if (l == best_layer) continue;
            const int32_t nid = base_node + l;
            if ((hdr->flags[nid] & 1U) != 0U && (hdr->heights[nid] - best_y) >= 2.2f) {
                has_upper = true;
                break;
            }
        }

        out->valid     = true;
        out->walkable  = ((hdr->flags[best_nid] & 3U) == 1U) && (cm != 0U);
        out->near_wall = (cm != 0xFFU);
        out->has_upper = has_upper;
        out->conn_mask = cm;
        out->height    = best_y;
        out->node_id   = best_nid;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    (void)hdr;
    (void)cell_idx;
    (void)ref_y;
    (void)out;
    return false;
#endif
}

static bool SehSampleCellSlopeRaw(const NavMeshHeader* hdr,
                                  int32_t cell_idx,
                                  float ref_y,
                                  float max_dy,
                                  int32_t min_pc,
                                  NavCellSample* out) noexcept {
#if defined(_WIN32)
    __try {
        const int32_t base_node = cell_idx * kNavLayers;
        int32_t best_layer = -1;
        float   best_dy    = 1e9f;
        float   best_y     = 0.0f;

        for (int32_t l = 0; l < kNavLayers; ++l) {
            const int32_t nid = base_node + l;
            if ((hdr->flags[nid] & 3U) != 1U) {
                continue;
            }
            const uint8_t cm = hdr->conn[nid];
            int32_t pc = 0;
            for (int32_t b = 0; b < 8; ++b) {
                pc += ((cm >> b) & 1U);
            }
            if (pc < min_pc) {
                continue;
            }
            const float hy = hdr->heights[nid];
            if (!std::isfinite(hy)) {
                continue;
            }
            const float dy = std::fabs(hy - ref_y);
            if (dy < best_dy) {
                best_dy    = dy;
                best_layer = l;
                best_y     = hy;
            }
        }
        if (best_layer < 0 || best_dy > max_dy) {
            return false;
        }

        const int32_t best_nid = base_node + best_layer;
        const uint8_t cm       = hdr->conn[best_nid];

        bool has_upper = false;
        for (int32_t l = 0; l < kNavLayers; ++l) {
            if (l == best_layer) continue;
            const int32_t nid = base_node + l;
            if ((hdr->flags[nid] & 1U) != 0U && (hdr->heights[nid] - best_y) >= 2.2f) {
                has_upper = true;
                break;
            }
        }

        out->valid     = true;
        out->walkable  = true;
        out->near_wall = (cm != 0xFFU);
        out->has_upper = has_upper;
        out->conn_mask = cm;
        out->height    = best_y;
        out->node_id   = best_nid;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    (void)hdr;
    (void)cell_idx;
    (void)ref_y;
    (void)max_dy;
    (void)min_pc;
    (void)out;
    return false;
#endif
}

static bool SehIsNodeNearWallRaw(const NavMeshHeader* hdr, int32_t node_idx) noexcept {
#if defined(_WIN32)
    __try {
        const uint8_t fl = hdr->flags[node_idx];
        if ((fl & 3U) != 1U) {
            return false; // 危险格或不可走格不衰减
        }
        return (hdr->conn[node_idx] != 0xFFU);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    (void)hdr;
    (void)node_idx;
    return false;
#endif
}

} // namespace

bool TerrainMap::ReadHeader(const void* navmesh_ptr, NavMeshHeader& out) noexcept {
    out = NavMeshHeader{};
    if (!IsValidUserPtr(navmesh_ptr)) {
        return false;
    }
    return SehReadHeaderRaw(navmesh_ptr, &out);
}

NavCellSample TerrainMap::SampleAt(const NavMeshHeader& hdr, float x, float y, float z) noexcept {
    NavCellSample out{};
    if (!hdr.valid || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
        return out;
    }
    const int32_t col = static_cast<int32_t>(std::floor((x - hdr.origin_x) / hdr.cell_size));
    const int32_t row = static_cast<int32_t>(std::floor((z - hdr.origin_z) / hdr.cell_size));
    if (col < 0 || col >= hdr.width || row < 0 || row >= hdr.height) {
        return out;
    }
    const int32_t cell_idx = row * hdr.width + col;
    (void)SehSampleCellRaw(&hdr, cell_idx, y, &out);
    return out;
}

bool TerrainMap::HasWalkableLine2D(const NavMeshHeader& hdr, const Vec3& start, const Vec3& end) noexcept {
    if (!hdr.valid) {
        return true; // 离线单测无 navmesh 时默认放行
    }
    const float dx = end.x - start.x;
    const float dz = end.z - start.z;
    const float dist = std::sqrt(dx * dx + dz * dz);
    if (dist < 0.35f) {
        return true;
    }
    int32_t steps = static_cast<int32_t>(std::ceil(dist / 0.65f));
    if (steps < 2) steps = 2;
    if (steps > 48) steps = 48;

    float prev_y = start.y;
    for (int32_t s = 1; s <= steps; ++s) {
        const float t = static_cast<float>(s) / static_cast<float>(steps);
        const float px = start.x + dx * t;
        const float pz = start.z + dz * t;
        const NavCellSample smp = SampleAt(hdr, px, prev_y, pz);
        if (!smp.valid || !smp.walkable) {
            return false;
        }
        if (std::fabs(smp.height - prev_y) > 1.35f) {
            return false;
        }
        prev_y = smp.height;
    }
    return true;
}

bool TerrainMap::IsNodeNearWall(const NavMeshHeader& hdr, int32_t node_idx) noexcept {
    if (!hdr.valid || node_idx < 0) {
        return false;
    }
    const int64_t max_nodes = static_cast<int64_t>(hdr.width) * static_cast<int64_t>(hdr.height) * kNavLayers;
    if (static_cast<int64_t>(node_idx) >= max_nodes) {
        return false;
    }
    return SehIsNodeNearWallRaw(&hdr, node_idx);
}

bool TerrainMap::ProjectToWalkableTps(const NavMeshHeader& hdr,
                                      const Vec3& cand,
                                      bool prefer_wall_cover,
                                      bool prefer_upper_layer,
                                      Vec3& out_pos) noexcept {
    if (!hdr.valid) {
        out_pos = cand;
        return false;
    }
    // 围绕 cand 以 1.5m 步长采样 5x5 局部网格，挑综合评分最高的可走 .nav 格
    float best_score = -1e9f;
    Vec3  best_pos   = cand;
    bool  found      = false;

    for (int32_t dz = -2; dz <= 2; ++dz) {
        for (int32_t dx = -2; dx <= 2; ++dx) {
            const float px = cand.x + static_cast<float>(dx) * 1.5f;
            const float pz = cand.z + static_cast<float>(dz) * 1.5f;
            const NavCellSample smp = SampleAt(hdr, px, cand.y, pz);
            if (!smp.valid || !smp.walkable) {
                continue;
            }
            const float d_off = std::sqrt(static_cast<float>(dx * dx + dz * dz)) * 1.5f;
            float score = -d_off * 0.45f;
            if (prefer_wall_cover && smp.near_wall) {
                score += 2.2f;
            }
            if (prefer_upper_layer && smp.has_upper) {
                score += 3.0f;
            }
            if (score > best_score) {
                best_score = score;
                best_pos   = Vec3{px, smp.height, pz};
                found      = true;
            }
        }
    }
    if (!found && hdr.cell_size > 0.05f) {
        // Wave 2C (专题 D): 山地大坡度兜底搜索 (7x7 步长 2.0m, max_dy=9.5f, (flags&3)==1 && pc>=3)
        for (int32_t dz = -3; dz <= 3; ++dz) {
            for (int32_t dx = -3; dx <= 3; ++dx) {
                const float px = cand.x + static_cast<float>(dx) * 2.0f;
                const float pz = cand.z + static_cast<float>(dz) * 2.0f;
                const int32_t col = static_cast<int32_t>(std::floor((px - hdr.origin_x) / hdr.cell_size));
                const int32_t row = static_cast<int32_t>(std::floor((pz - hdr.origin_z) / hdr.cell_size));
                if (col < 0 || col >= hdr.width || row < 0 || row >= hdr.height) {
                    continue;
                }
                NavCellSample smp{};
                if (!SehSampleCellSlopeRaw(&hdr, row * hdr.width + col, cand.y, 9.5f, 3, &smp) ||
                    !smp.valid || !smp.walkable) {
                    continue;
                }
                const float d_off = std::sqrt(static_cast<float>(dx * dx + dz * dz)) * 2.0f;
                const float dy    = std::fabs(smp.height - cand.y);
                float score = -d_off * 0.45f - dy * 0.15f;
                if (prefer_wall_cover && smp.near_wall) {
                    score += 2.2f;
                }
                if (prefer_upper_layer && smp.has_upper) {
                    score += 3.0f;
                }
                if (score > best_score) {
                    best_score = score;
                    best_pos   = Vec3{px, smp.height, pz};
                    found      = true;
                }
            }
        }
    }
    if (found) {
        out_pos = best_pos;
    }
    return found;
}

bool TerrainMap::FindNearbyCover(const NavMeshHeader& hdr,
                                 const Vec3& bot_pos,
                                 const Vec3& threat_pos,
                                 float min_r,
                                 float max_r,
                                 Vec3& out_cover) noexcept {
    if (!hdr.valid || max_r <= min_r) {
        return false;
    }
    // 8 方向与 .nav conn 位掩码严格对齐 (GS2 §1.3: 0x180228B60)
    static constexpr float kDirX[8] = { 1.0f,  0.7071f,  0.0f, -0.7071f, -1.0f, -0.7071f,  0.0f,  0.7071f };
    static constexpr float kDirZ[8] = { 0.0f,  0.7071f,  1.0f,  0.7071f,  0.0f, -0.7071f, -1.0f, -0.7071f };

    float tx = threat_pos.x - bot_pos.x;
    float tz = threat_pos.z - bot_pos.z;
    const float tlen = std::sqrt(tx * tx + tz * tz);
    if (tlen < 1.0f) {
        return false;
    }
    tx /= tlen;
    tz /= tlen;

    // 红队 P0-4：仅当脚下本身已紧贴「面向敌人的」墙体掩体时早退；若背靠墙正面暴露则继续找新掩体
    const NavCellSample self_smp = SampleAt(hdr, bot_pos.x, bot_pos.y, bot_pos.z);
    if (self_smp.valid && self_smp.near_wall && HasShieldFacingThreat(self_smp, bot_pos, threat_pos)) {
        return false;
    }

    // 沿 12 个方位角 × 2 个半径环 (min_r+1m, max_r-1m) 快速筛选一步可达的横向/微退掩体
    float best_score = -1e9f;
    Vec3  best_pos{};
    bool  found = false;

    const float radii[2] = { min_r + 1.0f, (min_r + max_r) * 0.65f };
    for (int32_t ri = 0; ri < 2; ++ri) {
        const float r = radii[ri];
        if (r > max_r) continue;
        for (int32_t ai = 0; ai < 12; ++ai) {
            const float ang = static_cast<float>(ai) * (6.2831853f / 12.0f);
            const float ux = std::cos(ang);
            const float uz = std::sin(ang);
            // 红队 P0-4：严格限制横向或背离威胁 (dot(move, to_threat) in [-0.75, 0.0])，绝不迎敌斜前插
            const float dot_t = ux * tx + uz * tz;
            if (dot_t > 0.0f || dot_t < -0.75f) {
                continue;
            }
            const float cx = bot_pos.x + ux * r;
            const float cz = bot_pos.z + uz * r;
            const NavCellSample smp = SampleAt(hdr, cx, bot_pos.y, cz);
            if (!smp.valid || !smp.walkable || !smp.near_wall) {
                continue;
            }
            // 红队 P0-4：防二楼窗台坠楼，高差严格限制 <= 0.6m
            if (std::fabs(smp.height - bot_pos.y) > 0.6f) {
                continue;
            }
            // 检查该格的受阻方向 (~conn_mask) 是否至少有一个面向敌方来向 (能挡住敌方视线/火力)
            const uint8_t blocked = static_cast<uint8_t>(~smp.conn_mask);
            float best_shield = -1.0f;
            for (int32_t d = 0; d < 8; ++d) {
                if ((blocked & (1U << d)) != 0U) {
                    const float align = kDirX[d] * tx + kDirZ[d] * tz;
                    if (align > best_shield) {
                        best_shield = align;
                    }
                }
            }
            if (best_shield < 0.35f) {
                continue; // 墙体背对敌人，挡不住正面火力
            }
            const Vec3 cand_pos{cx, smp.height, cz};
            if (!HasWalkableLine2D(hdr, bot_pos, cand_pos)) {
                continue; // 中间隔墙无法一步切入
            }
            const float score = best_shield * 3.0f - r * 0.35f;
            if (score > best_score) {
                best_score = score;
                best_pos   = cand_pos;
                found      = true;
            }
        }
    }

    if (found) {
        out_cover = best_pos;
    }
    return found;
}

bool TerrainMap::HasShieldFacingThreat(const NavCellSample& smp,
                                       const Vec3& bot_pos,
                                       const Vec3& threat_pos) noexcept {
    if (!smp.valid || !smp.near_wall) {
        return false;
    }
    float tx = threat_pos.x - bot_pos.x;
    float tz = threat_pos.z - bot_pos.z;
    const float tlen = std::sqrt(tx * tx + tz * tz);
    if (tlen < 0.5f) {
        return false;
    }
    tx /= tlen;
    tz /= tlen;
    static constexpr float kDirX[8] = { 1.0f,  0.7071f,  0.0f, -0.7071f, -1.0f, -0.7071f,  0.0f,  0.7071f };
    static constexpr float kDirZ[8] = { 0.0f,  0.7071f,  1.0f,  0.7071f,  0.0f, -0.7071f, -1.0f, -0.7071f };
    const uint8_t blocked = static_cast<uint8_t>(~smp.conn_mask);
    for (int32_t d = 0; d < 8; ++d) {
        if ((blocked & (1U << d)) != 0U) {
            if ((kDirX[d] * tx + kDirZ[d] * tz) >= 0.35f) {
                return true;
            }
        }
    }
    return false;
}

bool TerrainMap::IsNarrowCorridor(const NavCellSample& smp) noexcept {
    if (!smp.valid) {
        return false;
    }
    const uint8_t blocked = static_cast<uint8_t>(~smp.conn_mask);
    int32_t cnt = 0;
    for (int32_t d = 0; d < 8; ++d) {
        if ((blocked & (1U << d)) != 0U) {
            ++cnt;
        }
    }
    return (cnt >= 5);
}

namespace {

inline int32_t Popcount8(uint8_t m) noexcept {
    int32_t c = 0;
    for (int32_t b = 0; b < 8; ++b) {
        c += static_cast<int32_t>((m >> b) & 1U);
    }
    return c;
}

inline bool FindClosestLayerHeight(const NavMeshHeader& hdr,
                                   int32_t gx,
                                   int32_t gz,
                                   float ref_y,
                                   float max_dy,
                                   float& out_h,
                                   int32_t& out_node) noexcept {
    if (gx < 0 || gx >= hdr.width || gz < 0 || gz >= hdr.height) {
        return false;
    }
    const int32_t base = (gz * hdr.width + gx) * 6;
    float best_dy = max_dy + 1.0f;
    int32_t best_n = -1;
    float best_h = 0.0f;
    for (int32_t l = 0; l < 6; ++l) {
        const int32_t idx = base + l;
        if ((hdr.flags[idx] & 1U) == 0U) {
            continue;
        }
        const float h = hdr.heights[idx];
        if (!std::isfinite(h)) {
            continue;
        }
        const float dy = std::fabs(h - ref_y);
        if (dy <= max_dy && dy < best_dy) {
            best_dy = dy;
            best_h = h;
            best_n = idx;
        }
    }
    if (best_n < 0) {
        return false;
    }
    out_h = best_h;
    out_node = best_n;
    return true;
}

#if defined(_WIN32)
// 反汇编 0x180044C58..0x180044DD6 实锤的 v0.4 原生 extra_link (扶梯/跳点/跨层连边) 全局哈希池布局：
//   buckets: int32_t[4096] @ dinput8_base + 0x0744F130 (1-based: 0=空, >0 则首下标 = val - 1)
//   pool   : 0x30B stride  @ dinput8_base + 0x07453130:
//              +0x00 const void* navmesh_ptr
//              +0x08 int32_t     from_node
//              +0x0C int32_t     to_node
//              +0x10 int32_t     next_idx (0-based: >=0 继续, <0 结束)
constexpr uintptr_t kRvaExtraLinkBuckets = RVA_V05_EXTRA_LINK_BUCKETS;
constexpr uintptr_t kRvaExtraLinkPool    = RVA_V05_EXTRA_LINK_POOL;
constexpr int32_t   kExtraLinkBucketCnt  = 4096;
constexpr int32_t   kMaxExtractedLinks   = 4096;

struct SemBuildScratch {
    std::vector<uint8_t>      vis;
    std::vector<int32_t>      bfs_q;
    std::vector<int32_t>      comp_nodes;
    std::vector<NavExtraLink> links;
};

int32_t SehCollectNativeExtraLinks(uintptr_t dinput8_base,
                                   const void* target_nav_ptr,
                                   int32_t total_nodes,
                                   NavExtraLink* out_buf,
                                   int32_t max_out) noexcept {
    if (!IsValidUserPtr(dinput8_base) || target_nav_ptr == nullptr || out_buf == nullptr || max_out <= 0) {
        return 0;
    }
    __try {
        const auto* buckets = reinterpret_cast<const int32_t*>(dinput8_base + Abi().rva_extra_link_buckets);
        const auto* pool    = reinterpret_cast<const uint8_t*>(dinput8_base + Abi().rva_extra_link_pool);
        if (!IsValidUserPtr(reinterpret_cast<uintptr_t>(buckets)) ||
            !IsValidUserPtr(reinterpret_cast<uintptr_t>(pool))) {
            return 0;
        }
        int32_t cnt = 0;
        for (int32_t b = 0; b < kExtraLinkBucketCnt && cnt < max_out; ++b) {
            int32_t e = buckets[b] - 1;
            int32_t chain_guard = 0;
            while (e >= 0 && e < 65536 && chain_guard < 512 && cnt < max_out) {
                ++chain_guard;
                const uint8_t* rec = pool + static_cast<size_t>(e) * 0x30U;
                const void* rec_nav = *reinterpret_cast<const void* const*>(rec + 0x00U);
                const int32_t fn    = *reinterpret_cast<const int32_t*>(rec + 0x08U);
                const int32_t tn    = *reinterpret_cast<const int32_t*>(rec + 0x0CU);
                const int32_t nxt   = *reinterpret_cast<const int32_t*>(rec + 0x10U);
                if (rec_nav == target_nav_ptr &&
                    fn >= 0 && fn < total_nodes &&
                    tn >= 0 && tn < total_nodes && fn != tn) {
                    out_buf[cnt++] = NavExtraLink{fn, tn};
                }
                if (nxt == e) break;
                e = nxt;
            }
        }
        return cnt;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// 与原生 0x18025CFB0 (0x18003D040 8向表) 逐位严格一致的 (dx, dz)
static constexpr int32_t kNav8Dx[8] = {  1,  1,  0, -1, -1, -1,  0,  1 };
static constexpr int32_t kNav8Dz[8] = {  0,  1,  1,  1,  0, -1, -1, -1 };

inline int32_t FindDirectedStepNeighbor(const NavMeshHeader& hdr,
                                        int32_t gx,
                                        int32_t gz,
                                        int32_t u_idx,
                                        float u_y,
                                        int32_t dir,
                                        float max_up,
                                        float max_down) noexcept {
    const uint8_t bit = static_cast<uint8_t>(1U << dir);
    if ((hdr.conn[u_idx] & bit) == 0U) return -1;
    if (hdr.blocked_conn != nullptr && (hdr.blocked_conn[u_idx] & bit) != 0U) return -1;
    const int32_t nx = gx + kNav8Dx[dir];
    const int32_t nz = gz + kNav8Dz[dir];
    if (nx < 0 || nx >= hdr.width || nz < 0 || nz >= hdr.height) return -1;
    const int32_t nbase = (nz * hdr.width + nx) * 6;
    int32_t best_v = -1;
    float best_ady = 1e9f;
    for (int32_t l = 0; l < 6; ++l) {
        const int32_t v = nbase + l;
        const uint8_t fl = hdr.flags[v];
        if ((fl & 1U) == 0U) continue;
        const float vy = hdr.heights[v];
        if (!std::isfinite(vy)) continue;
        const float dy = vy - u_y;
        if (dy > max_up || dy < -max_down) continue;
        const float ady = std::fabs(dy);
        if (ady < best_ady) {
            best_ady = ady;
            best_v   = v;
        }
    }
    return best_v;
}

bool SehBuildSemanticMap(const NavMeshHeader& hdr,
                         std::vector<uint8_t>& out_sem,
                         SemBuildScratch& sc,
                         int32_t link_cnt) noexcept {
    __try {
        const int32_t w = hdr.width;
        const int32_t h = hdr.height;
        const int32_t total = w * h * 6;
        if (w <= 0 || h <= 0 || total <= 0 || total > 4000000 ||
            hdr.heights == nullptr || hdr.flags == nullptr || hdr.conn == nullptr) {
            return false;
        }
        out_sem.assign(static_cast<size_t>(total), 0U);

        // Pass 1: 单格贴墙 / 室内顶棚 / 候选二楼高台
        int32_t upper_candidates = 0;
        int32_t total_l0_walkable = 0;
        for (int32_t gz = 0; gz < h; ++gz) {
            for (int32_t gx = 0; gx < w; ++gx) {
                const int32_t base = (gz * w + gx) * 6;
                float min_y = 1e9f;
                float max_y = -1e9f;
                int32_t cnt = 0;
                for (int32_t l = 0; l < 6; ++l) {
                    const int32_t idx = base + l;
                    if ((hdr.flags[idx] & 1U) == 0U) continue;
                    const float y = hdr.heights[idx];
                    if (!std::isfinite(y)) continue;
                    if (y < min_y) min_y = y;
                    if (y > max_y) max_y = y;
                    ++cnt;
                }
                if (cnt == 0) continue;
                for (int32_t l = 0; l < 6; ++l) {
                    const int32_t idx = base + l;
                    if ((hdr.flags[idx] & 1U) == 0U) continue;
                    const float y = hdr.heights[idx];
                    if (!std::isfinite(y)) continue;
                    uint8_t bits = 0U;
                    if (hdr.conn[idx] != 0xFFU) {
                        bits |= kSemWallCover;
                    }
                    if (max_y >= y + 2.4f) {
                        bits |= kSemRoofedIndoor;
                    }
                    // 真实 BF1 .nav 多层格 100% 按高度降序存储 (L0=二楼/屋顶最高层, L1/L2=一楼地面)，
                    // 严禁写死 l >= 1！必须与层下标顺序解耦，只要同 XZ 存在 >=2 层且高出底层 >=2.4m 即标候选二楼。
                    if (cnt >= 2 && y >= min_y + 2.4f) {
                        bits |= kSemUpperFloor;
                        ++upper_candidates;
                    } else {
                        ++total_l0_walkable;
                    }
                    out_sem[static_cast<size_t>(idx)] = bits;
                }
            }
        }

        // Pass 2: 近墙阴影带 (1格不蹭墙) + 严格多层隔离的战壕凹槽 (排室内叠层与建筑楼梯)
        const int32_t step1 = (hdr.cell_size <= 1.2f) ? 2 : 1;
        const int32_t step2 = step1 * 2;
        static constexpr int32_t kAxisDx[4] = { 1, 0, 1,  1 };
        static constexpr int32_t kAxisDz[4] = { 0, 1, 1, -1 };

        for (int32_t gz = 0; gz < h; ++gz) {
            for (int32_t gx = 0; gx < w; ++gx) {
                const int32_t base = (gz * w + gx) * 6;
                for (int32_t l = 0; l < 6; ++l) {
                    const int32_t idx = base + l;
                    if ((hdr.flags[idx] & 1U) == 0U) continue;
                    const float y = hdr.heights[idx];
                    if (!std::isfinite(y)) continue;
                    uint8_t bits = out_sem[static_cast<size_t>(idx)];

                    // 2a. 近墙 1 格阴影带（自身不贴墙但 8 邻存在同层贴墙格）
                    if ((bits & kSemWallCover) == 0U) {
                        bool adj_wall = false;
                        for (int32_t dz = -1; dz <= 1 && !adj_wall; ++dz) {
                            for (int32_t dx = -1; dx <= 1; ++dx) {
                                if (dx == 0 && dz == 0) continue;
                                float nh = 0.0f;
                                int32_t nn = -1;
                                if (FindClosestLayerHeight(hdr, gx + dx, gz + dz, y, 1.2f, nh, nn)) {
                                    if ((out_sem[static_cast<size_t>(nn)] & kSemWallCover) != 0U) {
                                        adj_wall = true;
                                        break;
                                    }
                                }
                            }
                        }
                        if (adj_wall) {
                            bits |= kSemNearCover;
                        }
                    }

                    // 2b. 战壕/反斜面凹槽：Stage 4 Wave 2B (专题 B)
                    //     1) 严格排除室内叠层与二楼（含 <0.8m 精细网格室内楼梯间）；
                    //     2) 轴解耦判定：仅当当前轴双侧突起 (min_rim=0.55m, 壕壁差<=1.75m) 且其正交轴非陡峭悬崖/楼梯 (|hp_perp-hn_perp|<=1.80m) 时标为战壕，解除跨轴 is_stair_slope 对斜坡战壕的连坐误杀；
                    //     3) >=1.5m 主网格对 45° 对角轴 (a=2,3) 开放 step2 检测宽斜战壕。
                    if ((bits & (kSemRoofedIndoor | kSemUpperFloor)) == 0U &&
                        !(hdr.cell_size < 0.8f && (bits & kSemRoofedIndoor) != 0U)) {
                        bool axis_ok[4] = {false, false, false, false};
                        float axis_hp[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                        float axis_hn[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                        bool any_steep_stair = false;
                        int32_t raised_dirs = 0;
                        for (int32_t a = 0; a < 4; ++a) {
                            float hp = 0.0f, hn = 0.0f;
                            int32_t np = -1, nn = -1;
                            const bool okp1 = FindClosestLayerHeight(hdr, gx + kAxisDx[a] * step1, gz + kAxisDz[a] * step1, y, 2.5f, hp, np);
                            const bool okn1 = FindClosestLayerHeight(hdr, gx - kAxisDx[a] * step1, gz - kAxisDz[a] * step1, y, 2.5f, hn, nn);
                            if (okp1 && okn1) {
                                axis_ok[a] = true;
                                axis_hp[a] = hp;
                                axis_hn[a] = hn;
                                if (std::fabs(hp - hn) > 1.80f &&
                                    ((hp - y > 0.55f && y - hn > 0.45f) || (hn - y > 0.55f && y - hp > 0.45f))) {
                                    any_steep_stair = true;
                                }
                            }
                            if (a < 2) {
                                if (okp1 && hp - y >= 0.70f) ++raised_dirs;
                                if (okn1 && hn - y >= 0.70f) ++raised_dirs;
                            }
                        }
                        bool has_opposing_rim = false;
                        for (int32_t a = 0; a < 4 && !has_opposing_rim; ++a) {
                            const int32_t a_perp = (a < 2) ? (1 - a) : (5 - a);
                            const bool perp_steep = axis_ok[a_perp] && (std::fabs(axis_hp[a_perp] - axis_hn[a_perp]) > 1.80f);
                            if (perp_steep) {
                                continue;
                            }
                            if (axis_ok[a] &&
                                axis_hp[a] - y >= 0.55f && axis_hn[a] - y >= 0.55f &&
                                std::fabs(axis_hp[a] - axis_hn[a]) <= 1.75f) {
                                has_opposing_rim = true;
                            }
                            if (!has_opposing_rim && (a < 2 || hdr.cell_size >= 1.5f)) {
                                float hp2 = 0.0f, hn2 = 0.0f;
                                int32_t np2 = -1, nn2 = -1;
                                const bool okp2 = FindClosestLayerHeight(hdr, gx + kAxisDx[a] * step2, gz + kAxisDz[a] * step2, y, 3.0f, hp2, np2);
                                const bool okn2 = FindClosestLayerHeight(hdr, gx - kAxisDx[a] * step2, gz - kAxisDz[a] * step2, y, 3.0f, hn2, nn2);
                                if (okp2 && okn2 &&
                                    hp2 - y >= 0.65f && hn2 - y >= 0.65f &&
                                    std::fabs(hp2 - hn2) <= 1.75f) {
                                    has_opposing_rim = true;
                                }
                            }
                        }
                        if (has_opposing_rim || (!any_steep_stair && raised_dirs >= 3)) {
                            bits |= kSemTrenchDip;
                        }
                    }

                    out_sem[static_cast<size_t>(idx)] = bits;
                }
            }
        }

        // Pass 2.5 (Stage 3 修复 #4): 离线地面连通可达性校验 —— 彻底过滤无楼梯/无扶梯的悬空二楼与屋顶孤岛！
        // 仅保留从真实地面主网顺着 8 向连通边（含楼梯/斜坡）或有向 extra_link（如流血宴厅扶梯）可步行抵达的 kSemUpperFloor。
        if (upper_candidates > 0) {
            constexpr uint8_t kVisL0Seen  = 0x01U;
            constexpr uint8_t kVisReached = 0x02U;
            constexpr uint8_t kVisHasLink = 0x04U;
            sc.vis.assign(static_cast<size_t>(total), 0U);
            sc.bfs_q.clear();
            if (sc.bfs_q.capacity() < static_cast<size_t>(total / 3 + 64)) {
                sc.bfs_q.reserve(static_cast<size_t>(total / 3 + 64));
            }
            for (int32_t li = 0; li < link_cnt; ++li) {
                const int32_t fn = sc.links[static_cast<size_t>(li)].from_node;
                if (fn >= 0 && fn < total) {
                    sc.vis[static_cast<size_t>(fn)] |= kVisHasLink;
                }
            }

            const float max_up_ortho = std::min(1.80f, 0.72f * hdr.cell_size + 0.45f);
            const float max_up_diag  = std::min(1.90f, 0.98f * hdr.cell_size + 0.45f);
            constexpr float kMaxDownStep = 2.10f;
            const int32_t min_ground_comp = std::max(32, total_l0_walkable / 45);
            const int32_t chk_rad = std::max(4, static_cast<int32_t>(std::ceil(6.5f / std::max(0.25f, hdr.cell_size))));

            // Step A: 筛选真实底层地面连通分量（排除实心立柱无一楼或三层阁楼导致的 L0/L1 悬空屋顶误当种子！）
            for (int32_t s_idx = 0; s_idx < total; ++s_idx) {
                if ((hdr.flags[s_idx] & 1U) == 0U) continue;
                const uint8_t sb = out_sem[static_cast<size_t>(s_idx)];
                if ((sb & kSemUpperFloor) != 0U) continue;
                if ((sc.vis[static_cast<size_t>(s_idx)] & kVisL0Seen) != 0U) continue;
                const float sy = hdr.heights[s_idx];
                if (!std::isfinite(sy)) continue;

                sc.comp_nodes.clear();
                sc.vis[static_cast<size_t>(s_idx)] |= kVisL0Seen;
                sc.comp_nodes.push_back(s_idx);

                for (size_t qi = 0; qi < sc.comp_nodes.size(); ++qi) {
                    const int32_t u = sc.comp_nodes[qi];
                    const float uy = hdr.heights[u];
                    const int32_t ucell = u / 6;
                    const int32_t ugz = ucell / w;
                    const int32_t ugx = ucell - ugz * w;
                    for (int32_t d = 0; d < 8; ++d) {
                        const float mup = ((d & 1) != 0) ? max_up_diag : max_up_ortho;
                        const int32_t v = FindDirectedStepNeighbor(hdr, ugx, ugz, u, uy, d, mup, mup + 0.15f);
                        if (v < 0) continue;
                        // 地面种子分量要求双向可走（防止单向跳楼边把屋顶并入地面种子块）
                        const uint8_t rev_bit = static_cast<uint8_t>(1U << ((d + 4) & 7));
                        if ((hdr.conn[v] & rev_bit) == 0U) continue;
                        const uint8_t vb = out_sem[static_cast<size_t>(v)];
                        if ((vb & kSemUpperFloor) != 0U) continue;
                        if ((sc.vis[static_cast<size_t>(v)] & kVisL0Seen) != 0U) continue;
                        sc.vis[static_cast<size_t>(v)] |= kVisL0Seen;
                        sc.comp_nodes.push_back(v);
                    }
                }

                bool valid_seed_comp = (static_cast<int32_t>(sc.comp_nodes.size()) >= min_ground_comp);
                if (!valid_seed_comp && !sc.comp_nodes.empty()) {
                    // 小连通块：按真实世界半径 >=6.5m (适配 0.5m 子网格！) 检查周围是否存在更低 (>=2.2m) 的底层街道；
                    // 严禁用 kSemRoofedIndoor 豁免（三层建筑中二楼悬空阁楼上方仍有三楼屋顶，曾导致 0.5m 子网格阁楼误当一楼种子）！
                    bool elevated_island = false;
                    const size_t step_chk = std::max<size_t>(1U, sc.comp_nodes.size() / 24U);
                    for (size_t ci = 0; ci < sc.comp_nodes.size() && !elevated_island; ci += step_chk) {
                        const int32_t u = sc.comp_nodes[ci];
                        const float uy = hdr.heights[u];
                        const int32_t ucell = u / 6;
                        const int32_t ugz = ucell / w;
                        const int32_t ugx = ucell - ugz * w;
                        for (int32_t dz = -chk_rad; dz <= chk_rad && !elevated_island; ++dz) {
                            const int32_t nz = ugz + dz;
                            if (nz < 0 || nz >= h) continue;
                            for (int32_t dx = -chk_rad; dx <= chk_rad && !elevated_island; ++dx) {
                                const int32_t nx = ugx + dx;
                                if (nx < 0 || nx >= w) continue;
                                const int32_t nb0 = (nz * w + nx) * 6;
                                for (int32_t nl = 0; nl < 6; ++nl) {
                                    const int32_t nidx = nb0 + nl;
                                    if ((hdr.flags[nidx] & 1U) != 0U && std::isfinite(hdr.heights[nidx]) &&
                                        (uy - hdr.heights[nidx]) >= 2.2f) {
                                        elevated_island = true;
                                        break;
                                    }
                                }
                            }
                        }
                    }
                    if (!elevated_island) {
                        valid_seed_comp = true;
                    }
                }

                if (valid_seed_comp) {
                    for (int32_t u : sc.comp_nodes) {
                        sc.vis[static_cast<size_t>(u)] |= kVisReached;
                        sc.bfs_q.push_back(u);
                    }
                }
            }

            // Step B: 从全部真实地面种子沿有向 8 邻边 (含楼梯/斜坡) + extra_link (扶梯) 正向洪水扩展
            for (size_t qi = 0; qi < sc.bfs_q.size(); ++qi) {
                const int32_t u = sc.bfs_q[qi];
                const float uy = hdr.heights[u];
                const int32_t ucell = u / 6;
                const int32_t ugz = ucell / w;
                const int32_t ugx = ucell - ugz * w;

                for (int32_t d = 0; d < 8; ++d) {
                    const float mup = ((d & 1) != 0) ? max_up_diag : max_up_ortho;
                    const int32_t v = FindDirectedStepNeighbor(hdr, ugx, ugz, u, uy, d, mup, kMaxDownStep);
                    if (v < 0) continue;
                    if ((sc.vis[static_cast<size_t>(v)] & kVisReached) == 0U) {
                        sc.vis[static_cast<size_t>(v)] |= kVisReached;
                        sc.bfs_q.push_back(v);
                    }
                }

                if ((sc.vis[static_cast<size_t>(u)] & kVisHasLink) != 0U) {
                    auto it = std::lower_bound(
                        sc.links.begin(), sc.links.begin() + link_cnt, u,
                        [](const NavExtraLink& a, int32_t key) noexcept { return a.from_node < key; });
                    while (it != sc.links.begin() + link_cnt && it->from_node == u) {
                        const int32_t v = it->to_node;
                        if (v >= 0 && v < total && (hdr.flags[v] & 1U) != 0U &&
                            (sc.vis[static_cast<size_t>(v)] & kVisReached) == 0U) {
                            sc.vis[static_cast<size_t>(v)] |= kVisReached;
                            sc.bfs_q.push_back(v);
                        }
                        ++it;
                    }
                }
            }

            // Step C: 剥离所有无法从地面步行/爬梯抵达的悬空 kSemUpperFloor 孤岛标记
            for (int32_t idx = 0; idx < total; ++idx) {
                if ((out_sem[static_cast<size_t>(idx)] & kSemUpperFloor) != 0U &&
                    (sc.vis[static_cast<size_t>(idx)] & kVisReached) == 0U) {
                    out_sem[static_cast<size_t>(idx)] = static_cast<uint8_t>(out_sem[static_cast<size_t>(idx)] & ~kSemUpperFloor);
                }
            }
        }

        // Pass 3: 开阔暴露区（自身无任何掩体/室内/二楼/战壕属性，且半径 2 格内同层无墙/无室内/无战壕；与层号顺序解耦）
        constexpr uint8_t kCoverMask = kSemWallCover | kSemRoofedIndoor | kSemTrenchDip;
        for (int32_t gz = 0; gz < h; ++gz) {
            for (int32_t gx = 0; gx < w; ++gx) {
                const int32_t base = (gz * w + gx) * 6;
                float cell_min_y = 1e9f;
                for (int32_t l = 0; l < 6; ++l) {
                    const int32_t idx = base + l;
                    if ((hdr.flags[idx] & 1U) == 0U) continue;
                    const float hy = hdr.heights[idx];
                    if (std::isfinite(hy) && hy < cell_min_y) cell_min_y = hy;
                }
                if (cell_min_y > 1e8f) continue;
                for (int32_t l = 0; l < 6; ++l) {
                    const int32_t idx = base + l;
                    if ((hdr.flags[idx] & 1U) == 0U) continue;
                    if (out_sem[static_cast<size_t>(idx)] != 0U) continue;
                    const float y = hdr.heights[idx];
                    if (!std::isfinite(y) || y > cell_min_y + 0.5f) continue;
                    bool near_any_cover = false;
                    for (int32_t dz = -2; dz <= 2 && !near_any_cover; ++dz) {
                        for (int32_t dx = -2; dx <= 2; ++dx) {
                            if (dx == 0 && dz == 0) continue;
                            float nh = 0.0f;
                            int32_t nn = -1;
                            if (FindClosestLayerHeight(hdr, gx + dx, gz + dz, y, 1.5f, nh, nn)) {
                                if ((out_sem[static_cast<size_t>(nn)] & kCoverMask) != 0U) {
                                    near_any_cover = true;
                                    break;
                                }
                            }
                        }
                    }
                    if (!near_any_cover) {
                        out_sem[static_cast<size_t>(idx)] = kSemOpenExposed;
                    }
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_sem.clear();
        return false;
    }
}
#endif

// Stage 4.4: 基于纯 .nav 体素几何验证候选上层格是否属于“真多层建筑二楼”，解耦过滤山坡/土丘/露天高台/弹坑土坎
bool HasTrueUpperBuildingSupport(const NavMeshHeader& hdr,
                                 const std::vector<uint8_t>& sem_ref,
                                 int32_t gx,
                                 int32_t gz,
                                 float upper_y) noexcept {
    const int32_t w = hdr.width;
    const int32_t h = hdr.height;
    auto has_indoor_floor_below = [&](int32_t cx, int32_t cz, float ref_y) noexcept -> bool {
        if (cx < 0 || cx >= w || cz < 0 || cz >= h) return false;
        const int32_t base = (cz * w + cx) * 6;
        for (int32_t l = 0; l < 6; ++l) {
            const int32_t idx = base + l;
            if (static_cast<size_t>(idx) >= sem_ref.size()) continue;
            if ((sem_ref[static_cast<size_t>(idx)] & kSemRoofedIndoor) == 0U) continue;
            if ((hdr.flags[idx] & 3U) != 1U) continue;
            if (Popcount8(hdr.conn[idx]) < 3) continue;
            const float ly = hdr.heights[idx];
            if (!std::isfinite(ly)) continue;
            const float story_h = ref_y - ly;
            if (story_h >= 2.5f && story_h <= 9.0f) {
                return true;
            }
        }
        return false;
    };

    // 1) 正下方同 XZ 必须存在真室内顶棚可走下层且建筑层高差在 [2.5m, 9.0m]
    if (!has_indoor_floor_below(gx, gz, upper_y)) {
        return false;
    }

    // 2) 紧邻 1 格内必须至少存在 1 个平齐上层邻格 (|dy| <= 0.85m) 且其下方同样具备真室内顶棚分层，
    //    彻底排除单格悬挑、露天斜坡、弹坑土坎与窄桥孤柱
    for (int32_t dz = -1; dz <= 1; ++dz) {
        const int32_t nz = gz + dz;
        if (nz < 0 || nz >= h) continue;
        for (int32_t dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dz == 0) continue;
            const int32_t nx = gx + dx;
            if (nx < 0 || nx >= w) continue;
            const int32_t nbase = (nz * w + nx) * 6;
            for (int32_t nl = 0; nl < 6; ++nl) {
                const int32_t nidx = nbase + nl;
                if (static_cast<size_t>(nidx) >= sem_ref.size()) continue;
                if ((sem_ref[static_cast<size_t>(nidx)] & kSemUpperFloor) == 0U) continue;
                if ((hdr.flags[nidx] & 3U) != 1U) continue;
                const float nwy = hdr.heights[nidx];
                if (!std::isfinite(nwy) || std::fabs(nwy - upper_y) > 0.85f) continue;
                if (has_indoor_floor_below(nx, nz, nwy)) {
                    return true;
                }
            }
        }
    }
    return false;
}

} // namespace

const NavSemanticMap::Slot* NavSemanticMap::FindReadySlot(uint32_t nav_id) const noexcept {
    if (nav_id == 0U) return nullptr;
    const int32_t n = active_slots_.load(std::memory_order_acquire);
    for (int32_t s = 0; s < n && s < kMaxSlots; ++s) {
        if (slots_[s].ready_nav_id.load(std::memory_order_acquire) == nav_id) {
            return &slots_[s];
        }
    }
    return nullptr;
}

void NavSemanticMap::Reset() noexcept {
    amiens_cd_active_.store(false, std::memory_order_release);
    amiens_bridge_relay_mask_.store(0ULL, std::memory_order_release);
    amiens_window_cnt_ = 0;
    for (int32_t w = 0; w < kMaxAmiensWindowCands; ++w) {
        amiens_windows_[w] = AmiensWindowCandidate{};
    }
    for (int32_t g = 0; g < MAX_GOALS; ++g) {
        amiens_cd_goal_cache_[g] = 0U;
        amiens_cd_goal_pos_[g]   = Vec3{};
    }
    active_slots_.store(0, std::memory_order_release);
    for (int32_t s = 0; s < kMaxSlots; ++s) {
        slots_[s].ready_nav_id.store(0U, std::memory_order_release);
        slots_[s].amiens_aux_ready.store(false, std::memory_order_release);
        slots_[s].built_nav_id      = 0U;
        slots_[s].built_width       = 0;
        slots_[s].built_height      = 0;
        slots_[s].built_hdr         = NavMeshHeader{};
        slots_[s].sem.clear();
        slots_[s].built_links.clear();
        slots_[s].amiens_aux.clear();
        slots_[s].amiens_node_cluster.clear();
        slots_[s].amiens_main_1f.clear();
        slots_[s].amiens_portal_cnt = 0;
        slots_[s].amiens_built      = false;
        slots_[s].amiens_bridged    = false;
        for (int32_t g = 0; g < MAX_GOALS; ++g) {
            slots_[s].upper_goal_cache[g]  = 0U;
            slots_[s].indoor_goal_cache[g] = 0U;
            slots_[s].indoor_goal_nodes[g] = 0;
            slots_[s].indoor_goal_ref_y[g] = 0.0f;
            slots_[s].indoor_goal_rt[g]    = nullptr;
        }
    }
    next_evict_ = 0;
}

void NavSemanticMap::BuildIfNeeded(const NavMeshHeader& hdr,
                                   uintptr_t dinput8_base,
                                   const NavExtraLink* extra_links,
                                   int32_t extra_link_cnt) noexcept {
    if (!hdr.valid || hdr.nav_id == 0U || hdr.width <= 0 || hdr.height <= 0) {
        return;
    }
    for (int32_t s = 0; s < kMaxSlots; ++s) {
        if (slots_[s].built_nav_id == hdr.nav_id &&
            slots_[s].built_width == hdr.width &&
            slots_[s].built_height == hdr.height &&
            !slots_[s].sem.empty()) {
            slots_[s].built_hdr = hdr;
            return;
        }
    }
    // 优先使用空槽，否则轮换最旧槽
    int32_t target_slot = -1;
    for (int32_t s = 0; s < kMaxSlots; ++s) {
        if (slots_[s].built_nav_id == 0U) {
            target_slot = s;
            break;
        }
    }
    if (target_slot < 0) {
        target_slot = next_evict_ % kMaxSlots;
        next_evict_ = (next_evict_ + 1) % kMaxSlots;
    }
    Slot& sl = slots_[target_slot];
    sl.ready_nav_id.store(0U, std::memory_order_release);
    sl.amiens_aux_ready.store(false, std::memory_order_release);
    sl.amiens_built      = false;
    sl.amiens_bridged    = false;
    sl.amiens_portal_cnt = 0;
    sl.amiens_aux.clear();
    sl.amiens_node_cluster.clear();
    sl.amiens_main_1f.clear();
    std::vector<uint8_t> tmp;
#if defined(_WIN32)
    SemBuildScratch sc{};
    const int32_t total_nodes = hdr.width * hdr.height * 6;
    sc.links.resize(static_cast<size_t>(kMaxExtractedLinks));
    int32_t lcnt = SehCollectNativeExtraLinks(dinput8_base, hdr.raw_ptr, total_nodes, sc.links.data(), kMaxExtractedLinks);
    if (extra_links != nullptr && extra_link_cnt > 0) {
        for (int32_t i = 0; i < extra_link_cnt && lcnt < kMaxExtractedLinks; ++i) {
            if (extra_links[i].from_node >= 0 && extra_links[i].from_node < total_nodes &&
                extra_links[i].to_node >= 0 && extra_links[i].to_node < total_nodes) {
                sc.links[static_cast<size_t>(lcnt++)] = extra_links[i];
            }
        }
    }
    if (lcnt > 1) {
        std::sort(sc.links.begin(), sc.links.begin() + lcnt,
                  [](const NavExtraLink& a, const NavExtraLink& b) noexcept {
                      return (a.from_node != b.from_node) ? (a.from_node < b.from_node) : (a.to_node < b.to_node);
                  });
    }
    if (!SehBuildSemanticMap(hdr, tmp, sc, lcnt)) {
        return;
    }
    if (amiens_cd_active_.load(std::memory_order_acquire)) {
        sl.built_links.assign(sc.links.begin(), sc.links.begin() + lcnt);
    }
#else
    (void)dinput8_base;
    (void)extra_links;
    (void)extra_link_cnt;
    return;
#endif
    sl.sem.swap(tmp);
    sl.built_hdr    = hdr;
    sl.built_nav_id = hdr.nav_id;
    sl.built_width  = hdr.width;
    sl.built_height = hdr.height;
    for (int32_t g = 0; g < MAX_GOALS; ++g) {
        sl.upper_goal_cache[g]  = 0U;
        sl.indoor_goal_cache[g] = 0U;
        sl.indoor_goal_nodes[g] = 0;
        sl.indoor_goal_ref_y[g] = 0.0f;
        sl.indoor_goal_rt[g]    = nullptr;
    }
    if (amiens_cd_active_.load(std::memory_order_acquire)) {
        BuildAmiensVerifiedUpper(sl);
        for (int32_t g = 0; g < MAX_GOALS; ++g) {
            amiens_cd_goal_cache_[g] = 0U;
        }
    }
    sl.ready_nav_id.store(hdr.nav_id, std::memory_order_release);
    const int32_t cur_act = active_slots_.load(std::memory_order_relaxed);
    if (target_slot + 1 > cur_act) {
        active_slots_.store(target_slot + 1, std::memory_order_release);
    }
}

uint8_t NavSemanticMap::QueryNode(uint32_t nav_id, int32_t node_idx) const noexcept {
    if (nav_id == 0U || node_idx < 0) {
        return 0U;
    }
    const Slot* sl = FindReadySlot(nav_id);
    if (sl == nullptr) {
        return 0U;
    }
    const size_t uidx = static_cast<size_t>(node_idx);
    if (uidx >= sl->sem.size()) {
        return 0U;
    }
    return sl->sem[uidx];
}

uint8_t NavSemanticMap::QueryAt(const NavMeshHeader& hdr, float x, float y, float z) const noexcept {
    if (!hdr.valid || hdr.nav_id == 0U) {
        return 0U;
    }
    const Slot* sl = FindReadySlot(hdr.nav_id);
    if (sl == nullptr) {
        return 0U;
    }
    const NavCellSample smp = TerrainMap::SampleAt(hdr, x, y, z);
    if (!smp.valid || !smp.walkable || smp.node_id < 0) {
        return 0U;
    }
    const size_t uidx = static_cast<size_t>(smp.node_id);
    return (uidx < sl->sem.size()) ? sl->sem[uidx] : 0U;
}

bool NavSemanticMap::ResolveHeaderForPoint(const void* preferred_nav_ptr,
                                           float x,
                                           float z,
                                           NavMeshHeader& out_hdr) const noexcept {
    const int32_t n_act = active_slots_.load(std::memory_order_acquire);
    // 1. 零 SEH 快速匹配该 Bot 自身 navmesh_ptr 对应的已缓存槽，且验证该槽覆盖 (x, z)
    if (preferred_nav_ptr != nullptr) {
        bool matched_cached_ptr = false;
        for (int32_t s = 0; s < n_act && s < kMaxSlots; ++s) {
            const uint32_t rid = slots_[s].ready_nav_id.load(std::memory_order_acquire);
            if (rid != 0U && slots_[s].built_hdr.valid && slots_[s].built_hdr.raw_ptr == preferred_nav_ptr) {
                matched_cached_ptr = true;
                if (slots_[s].built_hdr.CoversXZ(x, z)) {
                    out_hdr = slots_[s].built_hdr;
                    return true;
                }
                break;
            }
        }
        if (!matched_cached_ptr) {
            NavMeshHeader direct_hdr{};
            if (TerrainMap::ReadHeader(preferred_nav_ptr, direct_hdr) && direct_hdr.CoversXZ(x, z)) {
                out_hdr = direct_hdr;
                return true;
            }
        }
    }

    // 2. 若 preferred_nav_ptr 为局部建筑 0.5m 子网格且未覆盖室外 (x, z)，从活跃槽中挑选覆盖 (x, z) 且面积最大的主地图网格
    float best_span = -1.0f;
    bool found = false;
    for (int32_t s = 0; s < n_act && s < kMaxSlots; ++s) {
        const uint32_t rid = slots_[s].ready_nav_id.load(std::memory_order_acquire);
        if (rid == 0U || !slots_[s].built_hdr.valid) continue;
        const NavMeshHeader& cand = slots_[s].built_hdr;
        if (!cand.CoversXZ(x, z)) continue;
        const float span = static_cast<float>(cand.width) * cand.cell_size *
                           static_cast<float>(cand.height) * cand.cell_size;
        if (span > best_span) {
            best_span = span;
            out_hdr   = cand;
            found     = true;
        }
    }
    return found;
}

uint8_t NavSemanticMap::QueryBestAt(const void* preferred_nav_ptr, float x, float y, float z) const noexcept {
    const int32_t n_act = active_slots_.load(std::memory_order_acquire);
    if (n_act <= 0) return 0U;
    // 1. 优先尝试 Bot 自身所属网格（若在覆盖范围内且采样合法）
    if (preferred_nav_ptr != nullptr) {
        for (int32_t s = 0; s < n_act && s < kMaxSlots; ++s) {
            const uint32_t rid = slots_[s].ready_nav_id.load(std::memory_order_acquire);
            if (rid != 0U && slots_[s].built_hdr.valid && slots_[s].built_hdr.raw_ptr == preferred_nav_ptr &&
                slots_[s].built_hdr.CoversXZ(x, z)) {
                const NavCellSample smp = TerrainMap::SampleAt(slots_[s].built_hdr, x, y, z);
                if (smp.valid && smp.walkable && smp.node_id >= 0 &&
                    static_cast<size_t>(smp.node_id) < slots_[s].sem.size()) {
                    return slots_[s].sem[static_cast<size_t>(smp.node_id)];
                }
            }
        }
    }
    // 2. 回退在活跃缓存槽中选择覆盖 (x, z) 且面积最大的主地图网格（仅扫描 2~3 个活跃槽，零空槽浪费！）
    int32_t best_slot = -1;
    float best_area = -1.0f;
    for (int32_t s = 0; s < n_act && s < kMaxSlots; ++s) {
        const Slot& sl = slots_[s];
        const uint32_t rid = sl.ready_nav_id.load(std::memory_order_acquire);
        if (rid == 0U || !sl.built_hdr.valid || !sl.built_hdr.CoversXZ(x, z)) continue;
        const float area = static_cast<float>(sl.built_hdr.width) * sl.built_hdr.cell_size *
                           static_cast<float>(sl.built_hdr.height) * sl.built_hdr.cell_size;
        if (area > best_area) {
            best_area = area;
            best_slot = s;
        }
    }
    if (best_slot >= 0) {
        const Slot& sl = slots_[best_slot];
        const NavCellSample smp = TerrainMap::SampleAt(sl.built_hdr, x, y, z);
        if (smp.valid && smp.walkable && smp.node_id >= 0 &&
            static_cast<size_t>(smp.node_id) < sl.sem.size()) {
            return sl.sem[static_cast<size_t>(smp.node_id)];
        }
    }
    return 0U;
}

bool NavSemanticMap::FindBestSemanticTps(const NavMeshHeader& hdr,
                                         const Vec3& goal_pos,
                                         const Vec3& hint_pos,
                                         bool want_upper,
                                         Vec3& out_pos,
                                         bool& out_is_upper,
                                         float max_upper_radius,
                                         float max_ground_r,
                                         bool prefer_roofed_indoor) const noexcept {
    out_is_upper = false;
    if (!hdr.valid || hdr.nav_id == 0U || hdr.cell_size <= 0.05f) {
        return false;
    }
    const Slot* sl = FindReadySlot(hdr.nav_id);
    if (sl == nullptr) {
        return false;
    }
    const std::vector<uint8_t>& sem_ref = sl->sem;
    const float clamped_up_r = std::isfinite(max_upper_radius)
                                   ? std::min(55.0f, std::max(18.0f, max_upper_radius))
                                   : 48.0f;
    const float ground_r = (std::isfinite(max_ground_r) && max_ground_r > 0.0f) ? max_ground_r : 20.0f;
    const float r_max = want_upper ? clamped_up_r : ground_r;
    const float r_min = (!want_upper && prefer_roofed_indoor) ? 0.0f : 4.0f;
    const int32_t r_cells = static_cast<int32_t>(std::ceil(r_max / hdr.cell_size));
    const int32_t stride = (hdr.cell_size < 0.8f) ? 4 : 1;
    const int32_t cgx = static_cast<int32_t>(std::floor((goal_pos.x - hdr.origin_x) / hdr.cell_size));
    const int32_t cgz = static_cast<int32_t>(std::floor((goal_pos.z - hdr.origin_z) / hdr.cell_size));

    float best_score = 1e9f;
    Vec3 best_pos{};
    bool best_upper = false;

    for (int32_t dz = -r_cells; dz <= r_cells; dz += stride) {
        const int32_t gz = cgz + dz;
        if (gz < 0 || gz >= hdr.height) continue;
        for (int32_t dx = -r_cells; dx <= r_cells; dx += stride) {
            const int32_t gx = cgx + dx;
            if (gx < 0 || gx >= hdr.width) continue;
            const float wx = hdr.origin_x + (static_cast<float>(gx) + 0.5f) * hdr.cell_size;
            const float wz = hdr.origin_z + (static_cast<float>(gz) + 0.5f) * hdr.cell_size;
            const float dgx = wx - goal_pos.x;
            const float dgz = wz - goal_pos.z;
            const float dg2 = dgx * dgx + dgz * dgz;
            if (dg2 < r_min * r_min || dg2 > r_max * r_max) continue;

            const int32_t base = (gz * hdr.width + gx) * 6;
            for (int32_t l = 0; l < 6; ++l) {
                const int32_t idx = base + l;
                if (static_cast<size_t>(idx) >= sem_ref.size()) continue;
                const uint8_t s = sem_ref[static_cast<size_t>(idx)];
                if (want_upper) {
                    if ((s & kSemUpperFloor) == 0U) continue;
                } else {
                    if ((s & (kSemNearCover | kSemTrenchDip | kSemRoofedIndoor)) == 0U) continue;
                }
                if ((hdr.flags[idx] & 1U) == 0U) continue;
                const uint8_t cm = hdr.conn[idx];
                const int32_t pc = Popcount8(cm);
                // 已经过离线地面连通性认证的二楼走廊/窄阳台：细网格要求 pc >= 3，粗网格窄回廊 pc == 2 需具掩体/室内属性；
                // 地堡室内优先模式允许室内门洞/掩体格 pc >= 3
                const int32_t min_pc = want_upper
                                           ? ((hdr.cell_size < 0.8f) ? 3 : 2)
                                           : ((prefer_roofed_indoor && (s & kSemRoofedIndoor) != 0U) ? 3 : 4);
                if (pc < min_pc) continue;
                if (want_upper && pc == 2 && (s & (kSemWallCover | kSemNearCover | kSemRoofedIndoor)) == 0U) continue;
                const float wy = hdr.heights[idx];
                if (!std::isfinite(wy)) continue;
                // Stage 4.4: 候选二楼必须通过真多层建筑几何校验（同格及 1 格邻域具 kSemRoofedIndoor 下层且层高差 2.5..9.0m）
                if (want_upper && !HasTrueUpperBuildingSupport(hdr, sem_ref, gx, gz, wy)) continue;
                // Wave 2C (专题 C): 32..45m 解锁有掩体/室内属性 (pc>=3) 且 wy >= goal_pos.y + 2.40f 的标准二楼走廊环，
                // 无掩体野坡矮土包仍保持 >= +5.5f 拦截；专题 D: prefer_roofed_indoor 放宽下沉高差至 [-12.0, +4.5m]
                if (want_upper) {
                    if (wy < goal_pos.y + 1.15f || wy > goal_pos.y + 26.0f) continue;
                    if (dg2 > 32.0f * 32.0f) {
                        const bool covered_gallery =
                            (dg2 <= 45.0f * 45.0f) &&
                            ((s & (kSemWallCover | kSemNearCover | kSemRoofedIndoor)) != 0U) &&
                            (pc >= 3);
                        const float min_outer_dy = covered_gallery ? 2.40f : 5.50f;
                        if (wy < goal_pos.y + min_outer_dy) continue;
                    }
                } else {
                    if (prefer_roofed_indoor) {
                        if (wy < goal_pos.y - 12.0f || wy > goal_pos.y + 4.5f) continue;
                    } else {
                        if (std::fabs(wy - goal_pos.y) > 4.5f) continue;
                    }
                }

                const float dhx = wx - hint_pos.x;
                const float dhz = wz - hint_pos.z;
                const float dist_hint = std::sqrt(dhx * dhx + dhz * dhz);
                const bool high_catwalk_mode = want_upper && (clamped_up_r >= 44.0f);
                float score = high_catwalk_mode ? (0.30f * dist_hint) : dist_hint;
                if (want_upper) {
                    // 偏好贴近栏杆/窗口边（既有遮挡又有视野）；高空回廊优先平坦宽通道 (pc>=4, +5.5..+8.0m)，避开窄斜屋脊 (pc<=3 或 >+8.2m)
                    if ((s & (kSemWallCover | kSemNearCover)) != 0U) score -= 4.0f;
                    const float rel_y = wy - goal_pos.y;
                    if (high_catwalk_mode) {
                        if (pc <= 3 && rel_y >= 5.5f) score += 12.0f;
                        if (rel_y > 8.2f) score += (rel_y - 8.2f) * 8.0f;
                    }
                    score -= high_catwalk_mode
                                 ? std::min(14.0f, std::min(rel_y, 7.8f) * 1.80f)
                                 : std::min(6.0f, rel_y * 0.65f);
                } else {
                    if (prefer_roofed_indoor && (s & kSemRoofedIndoor) != 0U) {
                        score -= 8.5f;
                        if ((s & kSemNearCover) != 0U) score -= 2.5f;
                    } else if ((s & kSemTrenchDip) != 0U) {
                        score -= 3.0f;
                    } else if ((s & kSemNearCover) != 0U) {
                        score -= 2.0f;
                    }
                }
                if (score < best_score) {
                    best_score = score;
                    best_pos = Vec3{wx, wy, wz};
                    best_upper = want_upper;
                }
            }
        }
    }

    if (best_score < 1e8f) {
        out_pos = best_pos;
        out_is_upper = best_upper;
        return true;
    }
    return false;
}

bool NavSemanticMap::HasReachableUpperNearGoal(const NavMeshHeader& hdr,
                                               int32_t goal_id,
                                               const Vec3& goal_pos,
                                               float min_r,
                                               float max_r,
                                               int32_t min_nodes) const noexcept {
    if (!hdr.valid || hdr.nav_id == 0U || hdr.cell_size <= 0.05f ||
        !std::isfinite(goal_pos.x) || !std::isfinite(goal_pos.y) || !std::isfinite(goal_pos.z)) {
        return false;
    }
    const Slot* sl = FindReadySlot(hdr.nav_id);
    if (sl == nullptr) {
        return false;
    }
    const bool use_cache = (goal_id >= 0 && goal_id < MAX_GOALS &&
                            std::fabs(min_r - 6.0f) < 1e-3f &&
                            std::fabs(max_r - 45.0f) < 1e-3f &&
                            min_nodes == 10);
    if (use_cache && sl->upper_goal_cache[goal_id] != 0U) {
        const Vec3& cp = sl->upper_goal_pos[goal_id];
        const float dx = cp.x - goal_pos.x;
        const float dy = cp.y - goal_pos.y;
        const float dz = cp.z - goal_pos.z;
        if ((dx * dx + dy * dy + dz * dz) <= 1.0f) {
            return sl->upper_goal_cache[goal_id] == 2U;
        }
    }

    const std::vector<uint8_t>& sem_ref = sl->sem;
    const float r_lo2 = (min_r > 0.0f) ? (min_r * min_r) : 0.0f;
    const float r_hi  = (max_r > min_r) ? max_r : 45.0f;
    const float r_hi2 = r_hi * r_hi;
    const int32_t r_cells = static_cast<int32_t>(std::ceil(r_hi / hdr.cell_size));
    const int32_t stride  = (hdr.cell_size < 0.8f) ? 2 : 1;
    const int32_t cgx = static_cast<int32_t>(std::floor((goal_pos.x - hdr.origin_x) / hdr.cell_size));
    const int32_t cgz = static_cast<int32_t>(std::floor((goal_pos.z - hdr.origin_z) / hdr.cell_size));

    int32_t cnt = 0;
    for (int32_t dz = -r_cells; dz <= r_cells && cnt < min_nodes; dz += stride) {
        const int32_t gz = cgz + dz;
        if (gz < 0 || gz >= hdr.height) continue;
        for (int32_t dx = -r_cells; dx <= r_cells && cnt < min_nodes; dx += stride) {
            const int32_t gx = cgx + dx;
            if (gx < 0 || gx >= hdr.width) continue;
            const float wx = hdr.origin_x + (static_cast<float>(gx) + 0.5f) * hdr.cell_size;
            const float wz = hdr.origin_z + (static_cast<float>(gz) + 0.5f) * hdr.cell_size;
            const float dgx = wx - goal_pos.x;
            const float dgz = wz - goal_pos.z;
            const float dg2 = dgx * dgx + dgz * dgz;
            if (dg2 < r_lo2 || dg2 > r_hi2) continue;

            const int32_t base = (gz * hdr.width + gx) * 6;
            const int32_t min_upper_pc = (hdr.cell_size < 0.8f) ? 3 : 2;
            for (int32_t l = 0; l < 6; ++l) {
                const int32_t idx = base + l;
                if (static_cast<size_t>(idx) >= sem_ref.size()) continue;
                const uint8_t s = sem_ref[static_cast<size_t>(idx)];
                if ((s & kSemUpperFloor) == 0U) continue;
                if ((hdr.flags[idx] & 3U) != 1U) continue;
                const int32_t pc = Popcount8(hdr.conn[idx]);
                if (pc < min_upper_pc) continue;
                if (pc == 2 && (s & (kSemWallCover | kSemNearCover | kSemRoofedIndoor)) == 0U) continue;
                const float wy = hdr.heights[idx];
                if (!std::isfinite(wy)) continue;
                if (wy >= goal_pos.y + 2.5f && wy <= goal_pos.y + 12.0f &&
                    HasTrueUpperBuildingSupport(hdr, sem_ref, gx, gz, wy)) {
                    ++cnt;
                    if (cnt >= min_nodes) break;
                }
            }
        }
    }

    const bool has_upper = (cnt >= min_nodes);
    if (use_cache) {
        sl->upper_goal_pos[goal_id]   = goal_pos;
        sl->upper_goal_cache[goal_id] = has_upper ? 2U : 1U;
    }
    return has_upper;
}

bool NavSemanticMap::FindIndoorCaptureAnchor(const NavMeshHeader& hdr,
                                             int32_t goal_id,
                                             const Vec3& goal_pos,
                                             const IBf1Runtime* rt,
                                             int32_t& out_indoor_nodes,
                                             float& out_indoor_ref_y,
                                             float scan_radius,
                                             int32_t min_nodes) const noexcept {
    out_indoor_nodes = 0;
    out_indoor_ref_y = goal_pos.y;
    if (rt == nullptr || !hdr.valid || hdr.nav_id == 0U || hdr.cell_size <= 0.05f ||
        goal_id < 0 || goal_id >= MAX_GOALS ||
        !std::isfinite(goal_pos.x) || !std::isfinite(goal_pos.y) || !std::isfinite(goal_pos.z)) {
        return false;
    }
    const Slot* sl = FindReadySlot(hdr.nav_id);
    if (sl == nullptr) {
        return false;
    }
    const bool use_cache = (std::fabs(scan_radius - 18.0f) < 1e-3f && min_nodes == 8);
    if (use_cache && sl->indoor_goal_cache[goal_id] != 0U && sl->indoor_goal_rt[goal_id] == static_cast<const void*>(rt)) {
        const Vec3& cp = sl->indoor_goal_pos[goal_id];
        const float dx = cp.x - goal_pos.x;
        const float dy = cp.y - goal_pos.y;
        const float dz = cp.z - goal_pos.z;
        if ((dx * dx + dy * dy + dz * dz) <= 1.0f) {
            out_indoor_nodes = sl->indoor_goal_nodes[goal_id];
            out_indoor_ref_y = sl->indoor_goal_ref_y[goal_id];
            return sl->indoor_goal_cache[goal_id] == 2U;
        }
    }

    const std::vector<uint8_t>& sem_ref = sl->sem;
    const float r_hi  = (scan_radius > 1.0f) ? scan_radius : 18.0f;
    const float r_hi2 = r_hi * r_hi;
    const int32_t r_cells = static_cast<int32_t>(std::ceil(r_hi / hdr.cell_size));
    const int32_t stride  = (hdr.cell_size < 0.8f) ? 2 : 1;
    const int32_t cgx = static_cast<int32_t>(std::floor((goal_pos.x - hdr.origin_x) / hdr.cell_size));
    const int32_t cgz = static_cast<int32_t>(std::floor((goal_pos.z - hdr.origin_z) / hdr.cell_size));

    int32_t indoor_cnt = 0;
    double  sum_y      = 0.0;
    for (int32_t dz = -r_cells; dz <= r_cells; dz += stride) {
        const int32_t gz = cgz + dz;
        if (gz < 0 || gz >= hdr.height) continue;
        for (int32_t dx = -r_cells; dx <= r_cells; dx += stride) {
            const int32_t gx = cgx + dx;
            if (gx < 0 || gx >= hdr.width) continue;
            const float wx = hdr.origin_x + (static_cast<float>(gx) + 0.5f) * hdr.cell_size;
            const float wz = hdr.origin_z + (static_cast<float>(gz) + 0.5f) * hdr.cell_size;
            const float dgx = wx - goal_pos.x;
            const float dgz = wz - goal_pos.z;
            if ((dgx * dgx + dgz * dgz) > r_hi2) continue;

            const int32_t base = (gz * hdr.width + gx) * 6;
            for (int32_t l = 0; l < 6; ++l) {
                const int32_t idx = base + l;
                if (static_cast<size_t>(idx) >= sem_ref.size()) continue;
                if ((sem_ref[static_cast<size_t>(idx)] & kSemRoofedIndoor) == 0U) continue;
                if ((hdr.flags[idx] & 3U) != 1U) continue;
                if (Popcount8(hdr.conn[idx]) < 3) continue;
                const float wy = hdr.heights[idx];
                if (!std::isfinite(wy)) continue;
                if (wy < goal_pos.y - 12.0f || wy > goal_pos.y + 6.0f) continue;
                const Vec3 node_pos{wx, wy, wz};
                if (!rt->IsPointInGoalCaptureZone(goal_id, node_pos)) continue;
                sum_y += static_cast<double>(wy);
                ++indoor_cnt;
            }
        }
    }

    out_indoor_nodes = indoor_cnt;
    const bool ok = (indoor_cnt >= min_nodes);
    out_indoor_ref_y = ok ? static_cast<float>(sum_y / static_cast<double>(indoor_cnt)) : goal_pos.y;
    if (use_cache) {
        sl->indoor_goal_pos[goal_id]   = goal_pos;
        sl->indoor_goal_nodes[goal_id] = out_indoor_nodes;
        sl->indoor_goal_ref_y[goal_id] = out_indoor_ref_y;
        sl->indoor_goal_rt[goal_id]    = static_cast<const void*>(rt);
        sl->indoor_goal_cache[goal_id] = ok ? 2U : 1U;
    }
    return ok;
}

namespace {

// 亚眠 C/D 实测旗心与跨铁轨桥楼走廊核心街区盒 (X in [-72, +86], Z in [-86, +26]，留 1m 兼容 C 旗 46m 边缘)
constexpr float kAmiensFlagCX      = -26.60f;
constexpr float kAmiensFlagCZ      = -38.93f;
constexpr float kAmiensFlagDX      =  37.40f;
constexpr float kAmiensFlagDZ      = -38.93f;
constexpr float kAmiensCdBoxMinX   = -73.0f;
constexpr float kAmiensCdBoxMaxX   =  86.0f;
constexpr float kAmiensCdBoxMinZ   = -86.0f;
constexpr float kAmiensCdBoxMaxZ   =  26.0f;
// 原生 SelectLayer @ 0x180019270 硬高度步进上限
constexpr float kAmiensStepOrtho   = 0.90f;
constexpr float kAmiensStepDiag    = 1.269f;

struct AmiensRawBuildParams {
    const NavMeshHeader* hdr            = nullptr;
    const uint8_t*       sem            = nullptr;
    const NavExtraLink*  links          = nullptr;
    int32_t              link_cnt       = 0;
    const NavMeshHeader* main_hdr       = nullptr;
    const uint8_t*       main_1f        = nullptr;
    uint8_t*             vis            = nullptr;
    int32_t*             bfs_q          = nullptr;
    int32_t*             comp_q         = nullptr;
    int32_t*             parent_node    = nullptr;
    int32_t*             entry_node     = nullptr;
    float*               seed_y         = nullptr;
    uint32_t*            portal_mask    = nullptr;
    uint8_t*             out_aux        = nullptr;
    uint16_t*            out_cluster    = nullptr;
    uint8_t*             out_main_1f    = nullptr;
    AmiensStairPortal*   out_portals    = nullptr;
    int32_t              max_portals    = 0;
    int32_t*             out_portal_cnt = nullptr;
};

#if defined(_WIN32)
bool SehBuildAmiensUpperRaw(const AmiensRawBuildParams* p) noexcept {
    if (p == nullptr || p->hdr == nullptr || p->sem == nullptr ||
        p->out_aux == nullptr || p->out_cluster == nullptr ||
        p->out_portals == nullptr || p->out_portal_cnt == nullptr) {
        return false;
    }
    __try {
        const NavMeshHeader& hdr = *p->hdr;
        const int32_t w = hdr.width;
        const int32_t h = hdr.height;
        const int32_t total = w * h * 6;
        if (w <= 0 || h <= 0 || total <= 0 || total > 4000000 ||
            hdr.heights == nullptr || hdr.flags == nullptr || hdr.conn == nullptr) {
            return false;
        }

        for (int32_t i = 0; i < total; ++i) {
            p->vis[i]         = 0U;
            p->parent_node[i] = -1;
            p->entry_node[i]  = -1;
            p->seed_y[i]      = 0.0f;
            p->portal_mask[i] = 0U;
            p->out_aux[i]     = 0U;
            p->out_cluster[i] = 0U;
            if (p->out_main_1f != nullptr) {
                p->out_main_1f[i] = 0U;
            }
        }
        *p->out_portal_cnt = 0;

        // 预标 extra_link 起点以加速 BFS 扩展
        constexpr uint8_t kVisSeedSeen = 0x01U;
        constexpr uint8_t kVisReached  = 0x02U;
        constexpr uint8_t kVisHasLink  = 0x04U;
        constexpr uint8_t kVisBackRamp = 0x08U;
        constexpr uint8_t kVisCluster  = 0x10U;
        for (int32_t li = 0; li < p->link_cnt; ++li) {
            const int32_t fn = p->links[li].from_node;
            if (fn >= 0 && fn < total) {
                p->vis[fn] |= kVisHasLink;
            }
        }

        int32_t q_len = 0;
        Vec3    doorway_grp_anchor[32]{};
        Vec3    doorway_grp_1f[32]{};
        float   doorway_grp_best_score[32]{};
        int32_t doorway_grp_cnt = 0;
        const bool cross_mesh_mode = (p->main_hdr != nullptr && p->main_1f != nullptr && hdr.cell_size <= 0.60f);

        if (cross_mesh_mode) {
            // 跨网格桥接模式：仅从与 2.0m 主街 1F 主连通分量满足 XZ <= 2.60m && |dy| <= 0.90m 的真实门口/楼梯口播种；
            // Wave 1.3: doorway_grp_1f 必须落在 0.5m 子网格自身可走 1F 格（优先同格重叠 2.0m 主街且高连通），
            // 确保 Bot 走向 entry_1f 时引擎自动将 nav->navmesh_ptr 切入 0.5m 建筑子网格并触发 Stage 2 上二楼！
            const NavMeshHeader& mhdr = *p->main_hdr;
            const int32_t mw = mhdr.width;
            const int32_t mh = mhdr.height;
            for (int32_t gz = 0; gz < h; ++gz) {
                const float wz = hdr.origin_z + (static_cast<float>(gz) + 0.5f) * hdr.cell_size;
                if (wz < kAmiensCdBoxMinZ - 20.0f || wz > kAmiensCdBoxMaxZ + 20.0f) continue;
                for (int32_t gx = 0; gx < w; ++gx) {
                    const float wx = hdr.origin_x + (static_cast<float>(gx) + 0.5f) * hdr.cell_size;
                    if (wx < kAmiensCdBoxMinX - 20.0f || wx > kAmiensCdBoxMaxX + 20.0f) continue;
                    const int32_t base = (gz * w + gx) * 6;
                    const int32_t mgx0 = static_cast<int32_t>(std::floor((wx - mhdr.origin_x) / mhdr.cell_size));
                    const int32_t mgz0 = static_cast<int32_t>(std::floor((wz - mhdr.origin_z) / mhdr.cell_size));

                    for (int32_t l = 0; l < 6; ++l) {
                        const int32_t u = base + l;
                        if ((hdr.flags[u] & 3U) != 1U || hdr.conn[u] == 0U) continue;
                        if ((p->sem[u] & kSemUpperFloor) != 0U) continue;
                        const float uy = hdr.heights[u];
                        if (!std::isfinite(uy)) continue;

                        float best_d2 = 2.60f * 2.60f + 1e-4f;
                        Vec3 best_mpos{};
                        bool matched_1f = false;
                        bool in_same_main_cell = false;
                        for (int32_t mdz = -2; mdz <= 2; ++mdz) {
                            const int32_t mgz = mgz0 + mdz;
                            if (mgz < 0 || mgz >= mh) continue;
                            const float mwz = mhdr.origin_z + (static_cast<float>(mgz) + 0.5f) * mhdr.cell_size;
                            for (int32_t mdx = -2; mdx <= 2; ++mdx) {
                                const int32_t mgx = mgx0 + mdx;
                                if (mgx < 0 || mgx >= mw) continue;
                                const float mwx = mhdr.origin_x + (static_cast<float>(mgx) + 0.5f) * mhdr.cell_size;
                                const float dx = mwx - wx;
                                const float dz = mwz - wz;
                                const float d2 = dx * dx + dz * dz;
                                if (d2 > 2.60f * 2.60f) continue;
                                const int32_t mbase = (mgz * mw + mgx) * 6;
                                for (int32_t ml = 0; ml < 6; ++ml) {
                                    const int32_t mn = mbase + ml;
                                    if (p->main_1f[mn] == 0U) continue;
                                    if ((mhdr.flags[mn] & 3U) != 1U || mhdr.conn[mn] == 0U) continue;
                                    const float my = mhdr.heights[mn];
                                    if (!std::isfinite(my) || std::fabs(my - uy) > 0.90f) continue;
                                    if (mdx == 0 && mdz == 0) {
                                        in_same_main_cell = true;
                                    }
                                    if (d2 < best_d2) {
                                        best_d2   = d2;
                                        best_mpos = Vec3{mwx, my, mwz};
                                        matched_1f = true;
                                    }
                                }
                            }
                        }
                        if (!matched_1f) continue;

                        const Vec3 sub_entry{wx, uy, wz};
                        const int32_t sub_pc = Popcount8(hdr.conn[u]);
                        const float cand_score = best_d2
                            - (in_same_main_cell ? 2.0f : 0.0f)
                            - ((sub_pc >= 4) ? 0.8f : ((sub_pc >= 3) ? 0.3f : 0.0f));

                        int32_t grp = -1;
                        for (int32_t g = 0; g < doorway_grp_cnt; ++g) {
                            const float gx_d = doorway_grp_anchor[g].x - best_mpos.x;
                            const float gz_d = doorway_grp_anchor[g].z - best_mpos.z;
                            if ((gx_d * gx_d + gz_d * gz_d) <= 3.5f * 3.5f &&
                                std::fabs(doorway_grp_anchor[g].y - best_mpos.y) <= 0.85f) {
                                grp = g;
                                break;
                            }
                        }
                        if (grp < 0) {
                            if (doorway_grp_cnt < 32) {
                                grp = doorway_grp_cnt++;
                                doorway_grp_anchor[grp]     = best_mpos;
                                doorway_grp_1f[grp]         = sub_entry;
                                doorway_grp_best_score[grp] = cand_score;
                            } else {
                                float nearest_g2 = 1e18f;
                                grp = 0;
                                for (int32_t g = 0; g < 32; ++g) {
                                    const float gx_d = doorway_grp_anchor[g].x - best_mpos.x;
                                    const float gz_d = doorway_grp_anchor[g].z - best_mpos.z;
                                    const float g2 = gx_d * gx_d + gz_d * gz_d;
                                    if (g2 < nearest_g2) {
                                        nearest_g2 = g2;
                                        grp = g;
                                    }
                                }
                                if (cand_score < doorway_grp_best_score[grp]) {
                                    doorway_grp_best_score[grp] = cand_score;
                                    doorway_grp_1f[grp]         = sub_entry;
                                }
                            }
                        } else if (cand_score < doorway_grp_best_score[grp]) {
                            doorway_grp_best_score[grp] = cand_score;
                            doorway_grp_1f[grp]         = sub_entry;
                        }
                        p->vis[u]         |= kVisReached;
                        p->seed_y[u]       = uy;
                        p->entry_node[u]   = u;
                        p->portal_mask[u] |= (1U << static_cast<uint32_t>(grp));
                        p->bfs_q[q_len++]  = u;
                    }
                }
            }
        } else {
            // 单网格/主网格模式：按严格 SelectLayer (0.90m / 1.269m) 双向连通筛选真实 1F 地面种子连通分量
            int32_t l0_walkable = 0;
            for (int32_t i = 0; i < total; ++i) {
                if ((hdr.flags[i] & 1U) != 0U && (p->sem[i] & kSemUpperFloor) == 0U) {
                    ++l0_walkable;
                }
            }
            const int32_t min_ground_comp = std::max(24, l0_walkable / 45);
            const int32_t chk_rad = std::max(4, static_cast<int32_t>(std::ceil(6.5f / std::max(0.25f, hdr.cell_size))));

            for (int32_t s_idx = 0; s_idx < total; ++s_idx) {
                if ((hdr.flags[s_idx] & 3U) != 1U || hdr.conn[s_idx] == 0U) continue;
                if ((p->sem[s_idx] & kSemUpperFloor) != 0U) continue;
                if ((p->vis[s_idx] & kVisSeedSeen) != 0U) continue;
                const float sy = hdr.heights[s_idx];
                if (!std::isfinite(sy)) continue;

                int32_t comp_len = 0;
                p->vis[s_idx] |= kVisSeedSeen;
                p->comp_q[comp_len++] = s_idx;

                for (int32_t qi = 0; qi < comp_len; ++qi) {
                    const int32_t u = p->comp_q[qi];
                    const float uy = hdr.heights[u];
                    const int32_t ucell = u / 6;
                    const int32_t ugz = ucell / w;
                    const int32_t ugx = ucell - ugz * w;
                    for (int32_t d = 0; d < 8; ++d) {
                        const float lim = ((d & 1) != 0) ? kAmiensStepDiag : kAmiensStepOrtho;
                        const int32_t v = FindDirectedStepNeighbor(hdr, ugx, ugz, u, uy, d, lim, lim);
                        if (v < 0 || (hdr.flags[v] & 3U) != 1U) continue;
                        const uint8_t rev_bit = static_cast<uint8_t>(1U << ((d + 4) & 7));
                        if ((hdr.conn[v] & rev_bit) == 0U) continue;
                        if ((p->sem[v] & kSemUpperFloor) != 0U) continue;
                        if ((p->vis[v] & kVisSeedSeen) != 0U) continue;
                        p->vis[v] |= kVisSeedSeen;
                        p->comp_q[comp_len++] = v;
                    }
                }

                bool valid_seed = (comp_len >= min_ground_comp);
                if (!valid_seed && comp_len > 0) {
                    bool elevated_island = false;
                    const int32_t step_chk = std::max(1, comp_len / 24);
                    for (int32_t ci = 0; ci < comp_len && !elevated_island; ci += step_chk) {
                        const int32_t u = p->comp_q[ci];
                        const float uy = hdr.heights[u];
                        const int32_t ucell = u / 6;
                        const int32_t ugz = ucell / w;
                        const int32_t ugx = ucell - ugz * w;
                        for (int32_t dz = -chk_rad; dz <= chk_rad && !elevated_island; ++dz) {
                            const int32_t nz = ugz + dz;
                            if (nz < 0 || nz >= h) continue;
                            for (int32_t dx = -chk_rad; dx <= chk_rad && !elevated_island; ++dx) {
                                const int32_t nx = ugx + dx;
                                if (nx < 0 || nx >= w) continue;
                                const int32_t nb0 = (nz * w + nx) * 6;
                                for (int32_t nl = 0; nl < 6; ++nl) {
                                    const int32_t nidx = nb0 + nl;
                                    if ((hdr.flags[nidx] & 1U) != 0U && std::isfinite(hdr.heights[nidx]) &&
                                        (uy - hdr.heights[nidx]) >= 2.2f) {
                                        elevated_island = true;
                                        break;
                                    }
                                }
                            }
                        }
                    }
                    if (!elevated_island) {
                        valid_seed = true;
                    }
                }

                if (valid_seed) {
                    for (int32_t ci = 0; ci < comp_len; ++ci) {
                        const int32_t u = p->comp_q[ci];
                        if (p->out_main_1f != nullptr) {
                            p->out_main_1f[u] = 1U;
                        }
                        p->vis[u]        |= kVisReached;
                        p->seed_y[u]      = hdr.heights[u];
                        p->entry_node[u]  = u;
                        p->bfs_q[q_len++] = u;
                    }
                }
            }
        }

        // 正向严格 SelectLayer (0.90m / 1.269m) + 单向 extra_link (from -> to) 洪水 BFS
        for (int32_t qi = 0; qi < q_len; ++qi) {
            const int32_t u = p->bfs_q[qi];
            const float uy = hdr.heights[u];
            const int32_t ucell = u / 6;
            const int32_t ugz = ucell / w;
            const int32_t ugx = ucell - ugz * w;

            for (int32_t d = 0; d < 8; ++d) {
                const float lim = ((d & 1) != 0) ? kAmiensStepDiag : kAmiensStepOrtho;
                const int32_t v = FindDirectedStepNeighbor(hdr, ugx, ugz, u, uy, d, lim, lim);
                if (v < 0) continue;
                if ((p->vis[v] & kVisReached) == 0U) {
                    p->vis[v]        |= kVisReached;
                    p->parent_node[v] = u;
                    p->seed_y[v]      = p->seed_y[u];
                    p->portal_mask[v] = p->portal_mask[u];
                    if (!cross_mesh_mode) {
                        const float vy = hdr.heights[v];
                        p->entry_node[v] = (std::isfinite(vy) && vy <= p->seed_y[u] + 0.45f && (p->sem[v] & kSemUpperFloor) == 0U)
                                               ? v
                                               : p->entry_node[u];
                    } else {
                        p->entry_node[v] = p->entry_node[u];
                    }
                    p->bfs_q[q_len++] = v;
                } else {
                    p->portal_mask[v] |= p->portal_mask[u];
                }
            }

            if ((p->vis[u] & kVisHasLink) != 0U && p->links != nullptr && p->link_cnt > 0) {
                int32_t lo = 0;
                int32_t hi = p->link_cnt;
                while (lo < hi) {
                    const int32_t mid = lo + ((hi - lo) >> 1);
                    if (p->links[mid].from_node < u) lo = mid + 1;
                    else hi = mid;
                }
                for (int32_t li = lo; li < p->link_cnt && p->links[li].from_node == u; ++li) {
                    const int32_t v = p->links[li].to_node;
                    if (v < 0 || v >= total || (hdr.flags[v] & 1U) == 0U || !std::isfinite(hdr.heights[v])) continue;
                    if ((p->vis[v] & kVisReached) == 0U) {
                        p->vis[v]        |= kVisReached;
                        p->parent_node[v] = u;
                        p->seed_y[v]      = p->seed_y[u];
                        p->portal_mask[v] = p->portal_mask[u];
                        p->entry_node[v]  = p->entry_node[u];
                        p->bfs_q[q_len++] = v;
                    } else {
                        p->portal_mask[v] |= p->portal_mask[u];
                    }
                }
            }
        }

        // Patch B: 去死角与收敛窗高 dh in [+2.8m, +6.5m]
        // Pass 1: 二楼走廊主干连通度门槛提高至 Popcount8(conn) >= 4 (细网格) / >= 3 (粗网格)
        constexpr float kAmiensMinDh = 2.80f;
        constexpr float kAmiensMaxDh = 6.50f;
        const int32_t trunk_min_conn = (hdr.cell_size <= 0.60f) ? 4 : 3;
        for (int32_t qi = 0; qi < q_len; ++qi) {
            const int32_t u = p->bfs_q[qi];
            if ((hdr.flags[u] & 3U) != 1U) continue;
            const uint8_t cm = hdr.conn[u];
            if (Popcount8(cm) < trunk_min_conn) continue;
            if (hdr.cell_size > 0.60f) {
                if ((p->sem[u] & kSemUpperFloor) == 0U) continue;
                if ((p->sem[u] & (kSemWallCover | kSemNearCover | kSemRoofedIndoor)) == 0U) continue;
            }
            const int32_t ucell = u / 6;
            const int32_t ugz = ucell / w;
            const int32_t ugx = ucell - ugz * w;
            const float wx = hdr.origin_x + (static_cast<float>(ugx) + 0.5f) * hdr.cell_size;
            const float wz = hdr.origin_z + (static_cast<float>(ugz) + 0.5f) * hdr.cell_size;
            if (wx < kAmiensCdBoxMinX || wx > kAmiensCdBoxMaxX ||
                wz < kAmiensCdBoxMinZ || wz > kAmiensCdBoxMaxZ) {
                continue;
            }
            const float wy = hdr.heights[u];
            if (!std::isfinite(wy)) continue;

            float ref_1f = p->seed_y[u];
            const int32_t cbase = ucell * 6;
            float cell_min_y = 1e9f;
            int32_t cell_layers = 0;
            for (int32_t l = 0; l < 6; ++l) {
                const int32_t nidx = cbase + l;
                if ((hdr.flags[nidx] & 1U) != 0U && std::isfinite(hdr.heights[nidx])) {
                    if (hdr.heights[nidx] < cell_min_y) cell_min_y = hdr.heights[nidx];
                    ++cell_layers;
                }
            }
            if (cell_layers >= 2 && (wy - cell_min_y) >= 2.20f) {
                ref_1f = std::min(ref_1f, cell_min_y);
            }
            const float net_dh = wy - ref_1f;
            if (net_dh < kAmiensMinDh || net_dh > kAmiensMaxDh) continue;

            int32_t flat_cnt = 0;
            int32_t steep_up = 0;
            int32_t steep_dn = 0;
            for (int32_t d = 0; d < 8; ++d) {
                const float lim = ((d & 1) != 0) ? kAmiensStepDiag : kAmiensStepOrtho;
                const int32_t v = FindDirectedStepNeighbor(hdr, ugx, ugz, u, wy, d, lim, lim);
                if (v < 0) continue;
                const float step_dist = hdr.cell_size * (((d & 1) != 0) ? 1.41421356f : 1.0f);
                const float slope = (hdr.heights[v] - wy) / std::max(0.20f, step_dist);
                if (std::fabs(slope) <= 0.35f) {
                    ++flat_cnt;
                } else if (slope > 0.35f) {
                    ++steep_up;
                } else {
                    ++steep_dn;
                }
            }
            if (flat_cnt < trunk_min_conn || (steep_up > 0 && steep_dn > 0)) continue;

            p->out_aux[u] |= kAmiensUpperCorridor;
        }

        // Pass 2 (仅细网格): 保留临窗格 (Popcount8(conn) == 3 且紧邻 >= 4 主干格)，彻底剔除 pc == 2 死角凹槽
        if (hdr.cell_size <= 0.60f) {
            int32_t win_add_cnt = 0;
            for (int32_t qi = 0; qi < q_len; ++qi) {
                const int32_t u = p->bfs_q[qi];
                if ((p->out_aux[u] & kAmiensUpperCorridor) != 0U) continue;
                if ((hdr.flags[u] & 3U) != 1U) continue;
                const uint8_t cm = hdr.conn[u];
                if (Popcount8(cm) != 3 || cm == 0xFFU) continue;
                const int32_t ucell = u / 6;
                const int32_t ugz = ucell / w;
                const int32_t ugx = ucell - ugz * w;
                const float wx = hdr.origin_x + (static_cast<float>(ugx) + 0.5f) * hdr.cell_size;
                const float wz = hdr.origin_z + (static_cast<float>(ugz) + 0.5f) * hdr.cell_size;
                if (wx < kAmiensCdBoxMinX || wx > kAmiensCdBoxMaxX ||
                    wz < kAmiensCdBoxMinZ || wz > kAmiensCdBoxMaxZ) {
                    continue;
                }
                const float wy = hdr.heights[u];
                if (!std::isfinite(wy)) continue;

                float ref_1f = p->seed_y[u];
                const int32_t cbase = ucell * 6;
                float cell_min_y = 1e9f;
                int32_t cell_layers = 0;
                for (int32_t l = 0; l < 6; ++l) {
                    const int32_t nidx = cbase + l;
                    if ((hdr.flags[nidx] & 1U) != 0U && std::isfinite(hdr.heights[nidx])) {
                        if (hdr.heights[nidx] < cell_min_y) cell_min_y = hdr.heights[nidx];
                        ++cell_layers;
                    }
                }
                if (cell_layers >= 2 && (wy - cell_min_y) >= 2.20f) {
                    ref_1f = std::min(ref_1f, cell_min_y);
                }
                const float net_dh = wy - ref_1f;
                if (net_dh < kAmiensMinDh || net_dh > kAmiensMaxDh) continue;

                bool adj_trunk = false;
                int32_t flat_cnt = 0;
                for (int32_t d = 0; d < 8; ++d) {
                    const float lim = ((d & 1) != 0) ? kAmiensStepDiag : kAmiensStepOrtho;
                    const int32_t v = FindDirectedStepNeighbor(hdr, ugx, ugz, u, wy, d, lim, lim);
                    if (v < 0) continue;
                    const float step_dist = hdr.cell_size * (((d & 1) != 0) ? 1.41421356f : 1.0f);
                    if (std::fabs((hdr.heights[v] - wy) / std::max(0.20f, step_dist)) <= 0.35f) {
                        ++flat_cnt;
                        if ((p->out_aux[v] & kAmiensUpperCorridor) != 0U && Popcount8(hdr.conn[v]) >= 4) {
                            adj_trunk = true;
                        }
                    }
                }
                if (adj_trunk && flat_cnt >= 3) {
                    p->comp_q[win_add_cnt++] = u;
                }
            }
            for (int32_t i = 0; i < win_add_cnt; ++i) {
                p->out_aux[p->comp_q[i]] |= kAmiensUpperCorridor;
            }
        }

        // 聚类可达二楼连通块并登记每簇关联的 1F 楼梯入口 AmiensStairPortal (最多 32 个)
        uint16_t next_cid = 0U;
        int32_t portal_cnt = 0;
        const int32_t min_cluster_nodes = (hdr.cell_size <= 0.60f) ? 4 : 2;

        for (int32_t qi = 0; qi < q_len; ++qi) {
            const int32_t start_u = p->bfs_q[qi];
            if ((p->out_aux[start_u] & kAmiensUpperCorridor) == 0U) continue;
            if ((p->vis[start_u] & kVisCluster) != 0U) continue;

            int32_t clen = 0;
            p->vis[start_u] |= kVisCluster;
            p->comp_q[clen++] = start_u;
            uint32_t union_pmask = p->portal_mask[start_u];

            for (int32_t ci = 0; ci < clen; ++ci) {
                const int32_t u = p->comp_q[ci];
                union_pmask |= p->portal_mask[u];
                const float uy = hdr.heights[u];
                const int32_t ucell = u / 6;
                const int32_t ugz = ucell / w;
                const int32_t ugx = ucell - ugz * w;
                for (int32_t d = 0; d < 8; ++d) {
                    const float lim = ((d & 1) != 0) ? kAmiensStepDiag : kAmiensStepOrtho;
                    const int32_t v = FindDirectedStepNeighbor(hdr, ugx, ugz, u, uy, d, lim, lim);
                    if (v >= 0 && (p->out_aux[v] & kAmiensUpperCorridor) != 0U && (p->vis[v] & kVisCluster) == 0U) {
                        p->vis[v] |= kVisCluster;
                        p->comp_q[clen++] = v;
                    }
                }
            }

            if (clen < min_cluster_nodes || (cross_mesh_mode && union_pmask == 0U)) {
                for (int32_t ci = 0; ci < clen; ++ci) {
                    p->out_aux[p->comp_q[ci]] = 0U;
                }
                continue;
            }

            if (next_cid < 65000U) {
                ++next_cid;
            }
            for (int32_t ci = 0; ci < clen; ++ci) {
                p->out_cluster[p->comp_q[ci]] = next_cid;
            }

            if (cross_mesh_mode) {
                // Patch B: 统计本簇独立楼梯入口数与最大跨距，标记双出口贯通簇 CorridorTransitCluster (distinct_portals >= 2 && portal_span >= 14.0m)
                int32_t distinct_portals = 0;
                int32_t grp_indices[32]{};
                for (int32_t g = 0; g < doorway_grp_cnt; ++g) {
                    if ((union_pmask & (1U << static_cast<uint32_t>(g))) != 0U) {
                        grp_indices[distinct_portals++] = g;
                    }
                }
                float max_portal_span2 = 0.0f;
                for (int32_t a = 0; a < distinct_portals; ++a) {
                    const Vec3 pa = doorway_grp_1f[grp_indices[a]];
                    for (int32_t b = a + 1; b < distinct_portals; ++b) {
                        const Vec3 pb = doorway_grp_1f[grp_indices[b]];
                        const float dx = pa.x - pb.x;
                        const float dz = pa.z - pb.z;
                        const float d2 = dx * dx + dz * dz;
                        if (d2 > max_portal_span2) {
                            max_portal_span2 = d2;
                        }
                    }
                }
                const bool is_transit_cluster = (distinct_portals >= 2 && max_portal_span2 >= (14.0f * 14.0f));
                if (is_transit_cluster) {
                    for (int32_t ci = 0; ci < clen; ++ci) {
                        p->out_aux[p->comp_q[ci]] |= kAmiensTransitCluster;
                    }
                }

                int32_t added_for_cluster = 0;
                for (int32_t g = 0; g < doorway_grp_cnt; ++g) {
                    if ((union_pmask & (1U << static_cast<uint32_t>(g))) == 0U) continue;
                    Vec3 e1f = doorway_grp_1f[g];
                    const Vec3 anchor = doorway_grp_anchor[g];
                    Vec3 best_2f{};
                    float best_d2 = 1e18f;
                    for (int32_t ci = 0; ci < clen; ++ci) {
                        const int32_t u = p->comp_q[ci];
                        const int32_t uc = u / 6;
                        const int32_t uz = uc / w;
                        const int32_t ux = uc - uz * w;
                        const float wx = hdr.origin_x + (static_cast<float>(ux) + 0.5f) * hdr.cell_size;
                        const float wz = hdr.origin_z + (static_cast<float>(uz) + 0.5f) * hdr.cell_size;
                        const float d2 = (wx - e1f.x) * (wx - e1f.x) + (wz - e1f.z) * (wz - e1f.z);
                        if (d2 < best_d2) {
                            best_d2 = d2;
                            best_2f = Vec3{wx, hdr.heights[u], wz};
                        }
                    }
                    // Patch B: 将 doorway_grp_1f 从 2.0m 室外门槛向 0.5m 室内/楼梯坡脚内推 1.0~1.5m，根除门外死等
                    float in_dx = best_2f.x - anchor.x;
                    float in_dz = best_2f.z - anchor.z;
                    const float in_len = std::sqrt(in_dx * in_dx + in_dz * in_dz);
                    if (in_len > 0.5f) {
                        in_dx /= in_len;
                        in_dz /= in_len;
                        float best_push_score = 1e9f;
                        Vec3 pushed_e1f = e1f;
                        const uint32_t gbit = (1U << static_cast<uint32_t>(g));
                        for (int32_t qi2 = 0; qi2 < q_len; ++qi2) {
                            const int32_t nu = p->bfs_q[qi2];
                            if ((p->portal_mask[nu] & gbit) == 0U) continue;
                            if ((p->sem[nu] & kSemUpperFloor) != 0U) continue;
                            if ((hdr.flags[nu] & 3U) != 1U || Popcount8(hdr.conn[nu]) < 3) continue;
                            const float ny = hdr.heights[nu];
                            if (!std::isfinite(ny) || ny < anchor.y - 0.20f || ny > anchor.y + 0.90f) continue;
                            const int32_t nc = nu / 6;
                            const int32_t nz = nc / w;
                            const int32_t nx = nc - nz * w;
                            const float nwx = hdr.origin_x + (static_cast<float>(nx) + 0.5f) * hdr.cell_size;
                            const float nwz = hdr.origin_z + (static_cast<float>(nz) + 0.5f) * hdr.cell_size;
                            const float ox = nwx - anchor.x;
                            const float oz = nwz - anchor.z;
                            const float od = std::sqrt(ox * ox + oz * oz);
                            if (od < 0.95f || od > 1.85f) continue;
                            const float proj = ox * in_dx + oz * in_dz;
                            if (proj < 0.55f) continue;
                            const float push_score = std::fabs(od - 1.25f) - 0.35f * (proj / od) -
                                                     ((ny > anchor.y + 0.12f) ? 0.25f : 0.0f);
                            if (push_score < best_push_score) {
                                best_push_score = push_score;
                                pushed_e1f = Vec3{nwx, ny, nwz};
                            }
                        }
                        if (best_push_score < 1e8f) {
                            e1f = pushed_e1f;
                        }
                    }

                    if (portal_cnt < p->max_portals) {
                        p->out_portals[portal_cnt++] = AmiensStairPortal{e1f, best_2f, hdr.nav_id, next_cid, true, is_transit_cluster};
                        ++added_for_cluster;
                    } else if (added_for_cluster == 0 && p->max_portals > 0) {
                        // 保底每簇至少保留 1 个楼梯口（替换某多入口簇的次入口）
                        for (int32_t r = p->max_portals - 1; r >= 1; --r) {
                            if (p->out_portals[r].cluster_id == p->out_portals[r - 1].cluster_id) {
                                p->out_portals[r] = AmiensStairPortal{e1f, best_2f, hdr.nav_id, next_cid, true, is_transit_cluster};
                                added_for_cluster = 1;
                                break;
                            }
                        }
                    }
                }
            } else if (portal_cnt < p->max_portals) {
                const int32_t rep_u = p->comp_q[0];
                const int32_t en_u  = (p->entry_node[rep_u] >= 0) ? p->entry_node[rep_u] : rep_u;
                const int32_t ec    = en_u / 6;
                const int32_t ez    = ec / w;
                const int32_t ex    = ec - ez * w;
                const Vec3 e1f{
                    hdr.origin_x + (static_cast<float>(ex) + 0.5f) * hdr.cell_size,
                    hdr.heights[en_u],
                    hdr.origin_z + (static_cast<float>(ez) + 0.5f) * hdr.cell_size
                };
                const int32_t tc = rep_u / 6;
                const int32_t tz = tc / w;
                const int32_t tx = tc - tz * w;
                const Vec3 t2f{
                    hdr.origin_x + (static_cast<float>(tx) + 0.5f) * hdr.cell_size,
                    hdr.heights[rep_u],
                    hdr.origin_z + (static_cast<float>(tz) + 0.5f) * hdr.cell_size
                };
                p->out_portals[portal_cnt++] = AmiensStairPortal{e1f, t2f, hdr.nav_id, next_cid, (hdr.cell_size > 0.60f), false};
            }
        }
        *p->out_portal_cnt = portal_cnt;

        // 反向回溯真实通往二楼的爬升阶梯格，置 kAmiensStairRamp；并对临街/临铁轨窗台叠加 kAmiensUpperWindow
        static constexpr float kDir8X[8] = { 1.0f,  0.7071f,  0.0f, -0.7071f, -1.0f, -0.7071f,  0.0f,  0.7071f };
        static constexpr float kDir8Z[8] = { 0.0f,  0.7071f,  1.0f,  0.7071f,  0.0f, -0.7071f, -1.0f, -0.7071f };

        int32_t back_len = 0;
        for (int32_t qi = 0; qi < q_len; ++qi) {
            const int32_t u = p->bfs_q[qi];
            if ((p->out_aux[u] & kAmiensUpperCorridor) == 0U) continue;
            p->comp_q[back_len++] = u;

            const int32_t ucell = u / 6;
            const int32_t ugz = ucell / w;
            const int32_t ugx = ucell - ugz * w;
            const float wx = hdr.origin_x + (static_cast<float>(ugx) + 0.5f) * hdr.cell_size;
            const float wz = hdr.origin_z + (static_cast<float>(ugz) + 0.5f) * hdr.cell_size;
            const float wy = hdr.heights[u];

            // Patch B: 仅自身真正贴墙/窗 (conn != 0xFF) 的节点才允许标为候选窗，禁止把墙位传染给走廊正中内廊格
            const uint8_t blocked = static_cast<uint8_t>(~hdr.conn[u]);
            if (blocked != 0U) {
                float tcx = kAmiensFlagCX - wx;
                float tcz = kAmiensFlagCZ - wz;
                const float tcl = std::sqrt(tcx * tcx + tcz * tcz);
                if (tcl > 1.0f) { tcx /= tcl; tcz /= tcl; }

                float tdx = kAmiensFlagDX - wx;
                float tdz = kAmiensFlagDZ - wz;
                const float tdl = std::sqrt(tdx * tdx + tdz * tdz);
                if (tdl > 1.0f) { tdx /= tdl; tdz /= tdl; }

                float trx = 0.0f;
                float trz = 0.0f;
                if (wz < -55.0f) {
                    trz = 1.0f;
                } else if (wz > -20.0f) {
                    trz = -1.0f;
                } else {
                    trx = (wx < 5.4f) ? 1.0f : -1.0f;
                }

                bool faces_cd_or_rail = false;
                for (int32_t d = 0; d < 8; ++d) {
                    if ((blocked & (1U << d)) == 0U) continue;
                    const float dx = kDir8X[d];
                    const float dz = kDir8Z[d];
                    if ((tcl > 1.0f && (dx * tcx + dz * tcz) >= 0.35f) ||
                        (tdl > 1.0f && (dx * tdx + dz * tdz) >= 0.35f) ||
                        ((dx * trx + dz * trz) >= 0.35f)) {
                        faces_cd_or_rail = true;
                        break;
                    }
                }
                if (faces_cd_or_rail) {
                    p->out_aux[u] |= kAmiensUpperWindow;
                }
            }
        }

        for (int32_t bi = 0; bi < back_len; ++bi) {
            const int32_t cur = p->comp_q[bi];
            const int32_t par = p->parent_node[cur];
            if (par < 0 || par >= total) continue;
            if ((p->out_aux[par] & kAmiensUpperCorridor) == 0U) {
                const float dy_step = hdr.heights[cur] - hdr.heights[par];
                if (dy_step > 0.06f || hdr.heights[par] > p->seed_y[par] + 0.25f) {
                    p->out_aux[par] |= kAmiensStairRamp;
                }
            }
            if ((p->vis[par] & kVisBackRamp) == 0U) {
                p->vis[par] |= kVisBackRamp;
                p->comp_q[back_len++] = par;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
#endif

} // namespace

extern "C" {
V04_AMIENS_DIAG_EXPORT V04AmiensDiag g_v04_amiens_diag{
    0x35344D41U, 1U, 0U, 0U,
    0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U
};
}

void ResetV04AmiensDiag() noexcept {
    g_v04_amiens_diag = V04AmiensDiag{
        0x35344D41U, 1U, 0U, 0U,
        0U, 0U, 0U, 0U,
        0U, 0U, 0U, 0U,
        0U, 0U, 0U, 0U,
        0U, 0U, 0U, 0U
    };
}

void NavSemanticMap::SyncAmiensDiagTopology() const noexcept {
    const int32_t n_act = active_slots_.load(std::memory_order_acquire);
    uint32_t built_cnt = 0U;
    uint32_t portals = 0U;
    uint32_t corridors = 0U;
    uint32_t windows = 0U;
    for (int32_t s = 0; s < n_act && s < kMaxSlots; ++s) {
        const Slot& sl = slots_[s];
        if (sl.ready_nav_id.load(std::memory_order_acquire) == 0U || !sl.built_hdr.valid) {
            continue;
        }
        ++built_cnt;
        if (!sl.amiens_aux_ready.load(std::memory_order_acquire)) {
            continue;
        }
        for (int32_t p = 0; p < sl.amiens_portal_cnt && p < kMaxAmiensPortals; ++p) {
            if (sl.amiens_portals[p].bridged_1f) {
                ++portals;
            }
        }
        const size_t n_aux = sl.amiens_aux.size();
        for (size_t i = 0; i < n_aux; ++i) {
            const uint8_t a = sl.amiens_aux[i];
            if ((a & kAmiensUpperCorridor) != 0U) ++corridors;
            if ((a & kAmiensUpperWindow) != 0U) ++windows;
        }
    }
    uint32_t cd_goals = 0U;
    for (int32_t g = 0; g < MAX_GOALS; ++g) {
        if (amiens_cd_goal_cache_[g] == 2U) {
            ++cd_goals;
        }
    }
    g_v04_amiens_diag.built_slots       = built_cnt;
    g_v04_amiens_diag.bridged_portals   = portals;
    g_v04_amiens_diag.corridor_nodes    = corridors;
    g_v04_amiens_diag.window_nodes      = windows;
    g_v04_amiens_diag.cd_goal_has_upper = cd_goals;
}

void NavSemanticMap::SetAmiensCdActive(bool active) noexcept {
    const bool prev = amiens_cd_active_.exchange(active, std::memory_order_acq_rel);
    if (prev != active) {
        for (int32_t g = 0; g < MAX_GOALS; ++g) {
            amiens_cd_goal_cache_[g] = 0U;
        }
    }
}

bool NavSemanticMap::HasFineBuildingSubmesh(float max_cell_size) const noexcept {
    const int32_t n = active_slots_.load(std::memory_order_acquire);
    for (int32_t s = 0; s < n && s < kMaxSlots; ++s) {
        if (slots_[s].ready_nav_id.load(std::memory_order_acquire) != 0U &&
            slots_[s].built_hdr.valid &&
            slots_[s].built_hdr.cell_size > 0.05f &&
            slots_[s].built_hdr.cell_size <= max_cell_size) {
            return true;
        }
    }
    return false;
}

int32_t NavSemanticMap::GetBuiltSlotCount() const noexcept {
    const int32_t n = active_slots_.load(std::memory_order_acquire);
    int32_t cnt = 0;
    for (int32_t s = 0; s < n && s < kMaxSlots; ++s) {
        if (slots_[s].ready_nav_id.load(std::memory_order_acquire) != 0U && slots_[s].built_hdr.valid) {
            ++cnt;
        }
    }
    return cnt;
}

uint8_t NavSemanticMap::QueryAmiensAuxNode(uint32_t nav_id, int32_t node_idx) const noexcept {
    if (!amiens_cd_active_.load(std::memory_order_acquire) || nav_id == 0U || node_idx < 0) {
        return 0U;
    }
    const Slot* sl = FindReadySlot(nav_id);
    if (sl == nullptr || !sl->amiens_aux_ready.load(std::memory_order_acquire)) {
        return 0U;
    }
    const size_t uidx = static_cast<size_t>(node_idx);
    return (uidx < sl->amiens_aux.size()) ? sl->amiens_aux[uidx] : 0U;
}

void NavSemanticMap::BuildAmiensVerifiedUpper(Slot& sl) noexcept {
#if defined(_WIN32)
    if (!sl.built_hdr.valid || sl.sem.empty()) {
        return;
    }
    const NavMeshHeader& hdr = sl.built_hdr;
    const size_t total = sl.sem.size();
    if (sl.amiens_aux.size() != total) {
        sl.amiens_aux.assign(total, 0U);
    }
    if (sl.amiens_node_cluster.size() != total) {
        sl.amiens_node_cluster.assign(total, 0U);
    }
    if (hdr.cell_size > 0.60f && sl.amiens_main_1f.size() != total) {
        sl.amiens_main_1f.assign(total, 0U);
    }

    const float max_x = hdr.origin_x + static_cast<float>(hdr.width) * hdr.cell_size;
    const float max_z = hdr.origin_z + static_cast<float>(hdr.height) * hdr.cell_size;
    if (max_x < kAmiensCdBoxMinX - 20.0f || hdr.origin_x > kAmiensCdBoxMaxX + 20.0f ||
        max_z < kAmiensCdBoxMinZ - 20.0f || hdr.origin_z > kAmiensCdBoxMaxZ + 20.0f) {
        sl.amiens_portal_cnt = 0;
        sl.amiens_built      = true;
        sl.amiens_bridged    = true;
        sl.amiens_aux_ready.store(true, std::memory_order_release);
        return;
    }

    std::vector<uint8_t>  vis(total, 0U);
    std::vector<int32_t>  bfs_q(total, 0);
    std::vector<int32_t>  comp_q(total, 0);
    std::vector<int32_t>  parent_node(total, -1);
    std::vector<int32_t>  entry_node(total, -1);
    std::vector<float>    seed_y(total, 0.0f);
    std::vector<uint32_t> portal_mask(total, 0U);
    std::vector<uint8_t>  tmp_aux(total, 0U);
    std::vector<uint16_t> tmp_cluster(total, 0U);

    AmiensStairPortal tmp_portals[kMaxAmiensPortals]{};
    int32_t tmp_portal_cnt = 0;

    AmiensRawBuildParams params{};
    params.hdr            = &hdr;
    params.sem            = sl.sem.data();
    params.links          = sl.built_links.empty() ? nullptr : sl.built_links.data();
    params.link_cnt       = static_cast<int32_t>(sl.built_links.size());
    params.main_hdr       = nullptr;
    params.main_1f        = nullptr;
    params.vis            = vis.data();
    params.bfs_q          = bfs_q.data();
    params.comp_q         = comp_q.data();
    params.parent_node    = parent_node.data();
    params.entry_node     = entry_node.data();
    params.seed_y         = seed_y.data();
    params.portal_mask    = portal_mask.data();
    params.out_aux        = tmp_aux.data();
    params.out_cluster    = tmp_cluster.data();
    params.out_main_1f    = (hdr.cell_size > 0.60f) ? sl.amiens_main_1f.data() : nullptr;
    params.out_portals    = tmp_portals;
    params.max_portals    = kMaxAmiensPortals;
    params.out_portal_cnt = &tmp_portal_cnt;

    if (SehBuildAmiensUpperRaw(&params)) {
        std::copy(tmp_aux.begin(), tmp_aux.end(), sl.amiens_aux.begin());
        std::copy(tmp_cluster.begin(), tmp_cluster.end(), sl.amiens_node_cluster.begin());
        for (int32_t i = 0; i < tmp_portal_cnt && i < kMaxAmiensPortals; ++i) {
            sl.amiens_portals[i] = tmp_portals[i];
        }
        sl.amiens_portal_cnt = tmp_portal_cnt;
        sl.amiens_built      = true;
        sl.amiens_bridged    = (hdr.cell_size > 0.60f);
        sl.amiens_aux_ready.store(true, std::memory_order_release);
        SyncAmiensDiagTopology();
    }
#else
    (void)sl;
#endif
}

void NavSemanticMap::BridgeAmiensCrossMeshPortals() noexcept {
#if defined(_WIN32)
    if (!amiens_cd_active_.load(std::memory_order_acquire)) {
        return;
    }
    const int32_t n_act = active_slots_.load(std::memory_order_acquire);
    const Slot* main_slot = nullptr;
    float best_main_area = -1.0f;

    // 1. 确保全部已挂载网格均完成基础 BuildAmiensVerifiedUpper，并定位面积最大的 2.0m 室外主网格
    for (int32_t s = 0; s < n_act && s < kMaxSlots; ++s) {
        Slot& sl = slots_[s];
        if (sl.ready_nav_id.load(std::memory_order_acquire) == 0U || !sl.built_hdr.valid || sl.sem.empty()) {
            continue;
        }
        if (!sl.amiens_built) {
            BuildAmiensVerifiedUpper(sl);
        }
        if (sl.built_hdr.cell_size > 0.60f && !sl.amiens_main_1f.empty()) {
            const float area = static_cast<float>(sl.built_hdr.width) * sl.built_hdr.cell_size *
                               static_cast<float>(sl.built_hdr.height) * sl.built_hdr.cell_size;
            if (area > best_main_area) {
                best_main_area = area;
                main_slot = &sl;
            }
        }
    }

    if (main_slot == nullptr || main_slot->amiens_main_1f.empty()) {
        for (int32_t g = 0; g < MAX_GOALS; ++g) {
            amiens_cd_goal_cache_[g] = 0U;
        }
        return;
    }

    // 2. 对所有 cell_size <= 0.60f 细子网格，用 2.0m 主街 1F 主连通分量 (XZ<=2.60m, |dy|<=0.90m) 重新精确桥接并剔除悬空孤岛簇
    for (int32_t s = 0; s < n_act && s < kMaxSlots; ++s) {
        Slot& sl = slots_[s];
        if (sl.ready_nav_id.load(std::memory_order_acquire) == 0U || !sl.built_hdr.valid || sl.sem.empty()) {
            continue;
        }
        if (sl.built_hdr.cell_size > 0.60f || sl.amiens_bridged) {
            continue;
        }
        const NavMeshHeader& hdr = sl.built_hdr;
        const size_t total = sl.sem.size();
        if (sl.amiens_aux.size() != total) {
            sl.amiens_aux.assign(total, 0U);
        }
        if (sl.amiens_node_cluster.size() != total) {
            sl.amiens_node_cluster.assign(total, 0U);
        }

        std::vector<uint8_t>  vis(total, 0U);
        std::vector<int32_t>  bfs_q(total, 0);
        std::vector<int32_t>  comp_q(total, 0);
        std::vector<int32_t>  parent_node(total, -1);
        std::vector<int32_t>  entry_node(total, -1);
        std::vector<float>    seed_y(total, 0.0f);
        std::vector<uint32_t> portal_mask(total, 0U);
        std::vector<uint8_t>  tmp_aux(total, 0U);
        std::vector<uint16_t> tmp_cluster(total, 0U);
        AmiensStairPortal     tmp_portals[kMaxAmiensPortals]{};
        int32_t               tmp_portal_cnt = 0;

        AmiensRawBuildParams params{};
        params.hdr            = &hdr;
        params.sem            = sl.sem.data();
        params.links          = sl.built_links.empty() ? nullptr : sl.built_links.data();
        params.link_cnt       = static_cast<int32_t>(sl.built_links.size());
        params.main_hdr       = &main_slot->built_hdr;
        params.main_1f        = main_slot->amiens_main_1f.data();
        params.vis            = vis.data();
        params.bfs_q          = bfs_q.data();
        params.comp_q         = comp_q.data();
        params.parent_node    = parent_node.data();
        params.entry_node     = entry_node.data();
        params.seed_y         = seed_y.data();
        params.portal_mask    = portal_mask.data();
        params.out_aux        = tmp_aux.data();
        params.out_cluster    = tmp_cluster.data();
        params.out_main_1f    = nullptr;
        params.out_portals    = tmp_portals;
        params.max_portals    = kMaxAmiensPortals;
        params.out_portal_cnt = &tmp_portal_cnt;

        if (SehBuildAmiensUpperRaw(&params)) {
            // 原地写入已预分配数组，绝不触发重分配，保证 OnEdgeCost 并发读取 0 UAF
            std::copy(tmp_aux.begin(), tmp_aux.end(), sl.amiens_aux.begin());
            std::copy(tmp_cluster.begin(), tmp_cluster.end(), sl.amiens_node_cluster.begin());
            for (int32_t i = 0; i < tmp_portal_cnt && i < kMaxAmiensPortals; ++i) {
                sl.amiens_portals[i] = tmp_portals[i];
            }
            sl.amiens_portal_cnt = tmp_portal_cnt;
            sl.amiens_bridged    = true;
            sl.amiens_aux_ready.store(true, std::memory_order_release);
        }
    }

    for (int32_t g = 0; g < MAX_GOALS; ++g) {
        amiens_cd_goal_cache_[g] = 0U;
    }
    RebuildAmiensWindowCandidates();
    SyncAmiensDiagTopology();
#endif
}

void NavSemanticMap::RebuildAmiensWindowCandidates() noexcept {
    amiens_window_cnt_ = 0;
    if (!amiens_cd_active_.load(std::memory_order_acquire)) {
        return;
    }

    // Patch B: 内置融合 v0.3 maps/amiens.tac.json C/D 核心圈 8 个高价值二楼窗坐标
    struct CuratedAmiensWin {
        float x, y, z;
        bool  has_aim;
        float aim_dx, aim_dz;
    };
    static constexpr CuratedAmiensWin kCuratedWins[8] = {
        { -6.35f, 68.02f, -24.95f, true,  -0.398f, -0.917f }, // 玩家 F7 亲录 C-D 桥楼黄金窗 (北廊)
        { 15.40f, 71.83f, -24.93f, false,  0.0f,    0.0f   }, // 北廊
        { 31.40f, 71.99f, -14.93f, false,  0.0f,    0.0f   }, // 北廊
        {-24.00f, 69.20f, -16.00f, false,  0.0f,    0.0f   }, // 北廊
        {-12.60f, 68.00f, -60.93f, false,  0.0f,    0.0f   }, // 南廊
        { 25.40f, 68.00f, -62.93f, false,  0.0f,    0.0f   }, // 南廊
        { 47.40f, 71.63f, -62.93f, false,  0.0f,    0.0f   }, // 南廊
        {-34.60f, 67.91f, -66.93f, false,  0.0f,    0.0f   }  // 南廊
    };

    const int32_t n_act = active_slots_.load(std::memory_order_acquire);

    // 1. 优先将 8 个 v0.3 精选窗吸附至最近的可达 2F 走廊格（优先 0.5m 细网格），确保携带合法 nav_id / cluster_id / entry_1f
    for (int32_t ci = 0; ci < 8 && amiens_window_cnt_ < kMaxAmiensWindowCands; ++ci) {
        const CuratedAmiensWin& cw = kCuratedWins[ci];
        uint32_t best_nav_id = 0U;
        int32_t  best_node   = -1;
        uint16_t best_cid    = 0U;
        Vec3     best_pos{};
        float    best_d2     = 1e9f;
        int32_t  best_slot   = -1;

        for (int32_t pass = 0; pass < 2 && best_node < 0; ++pass) {
            for (int32_t s = 0; s < n_act && s < kMaxSlots; ++s) {
                const Slot& sl = slots_[s];
                const uint32_t rid = sl.ready_nav_id.load(std::memory_order_acquire);
                if (rid == 0U || !sl.amiens_aux_ready.load(std::memory_order_acquire) ||
                    !sl.built_hdr.valid || sl.amiens_portal_cnt <= 0) {
                    continue;
                }
                const NavMeshHeader& hdr = sl.built_hdr;
                const bool is_fine = (hdr.cell_size <= 0.60f);
                if ((pass == 0 && !is_fine) || (pass == 1 && is_fine)) continue;
                if (!hdr.CoversXZ(cw.x, cw.z)) continue;

                const int32_t r_cells = static_cast<int32_t>(std::ceil(5.0f / hdr.cell_size));
                const int32_t cgx = static_cast<int32_t>(std::floor((cw.x - hdr.origin_x) / hdr.cell_size));
                const int32_t cgz = static_cast<int32_t>(std::floor((cw.z - hdr.origin_z) / hdr.cell_size));
                for (int32_t dz = -r_cells; dz <= r_cells; ++dz) {
                    const int32_t gz = cgz + dz;
                    if (gz < 0 || gz >= hdr.height) continue;
                    const float wz = hdr.origin_z + (static_cast<float>(gz) + 0.5f) * hdr.cell_size;
                    for (int32_t dx = -r_cells; dx <= r_cells; ++dx) {
                        const int32_t gx = cgx + dx;
                        if (gx < 0 || gx >= hdr.width) continue;
                        const float wx = hdr.origin_x + (static_cast<float>(gx) + 0.5f) * hdr.cell_size;
                        const float d2 = (wx - cw.x) * (wx - cw.x) + (wz - cw.z) * (wz - cw.z);
                        if (d2 > 5.0f * 5.0f || d2 >= best_d2) continue;
                        const int32_t base = (gz * hdr.width + gx) * 6;
                        for (int32_t l = 0; l < 6; ++l) {
                            const int32_t idx = base + l;
                            const size_t uidx = static_cast<size_t>(idx);
                            if (uidx >= sl.amiens_aux.size() || uidx >= sl.amiens_node_cluster.size()) continue;
                            if ((sl.amiens_aux[uidx] & (kAmiensUpperCorridor | kAmiensUpperWindow)) == 0U) continue;
                            const uint16_t cid = sl.amiens_node_cluster[uidx];
                            if (cid == 0U) continue;
                            float wy = cw.y;
#if defined(_WIN32)
                            __try {
                                if ((hdr.flags[idx] & 3U) != 1U || hdr.conn[idx] == 0U) continue;
                                wy = hdr.heights[idx];
                            } __except (EXCEPTION_EXECUTE_HANDLER) {
                                continue;
                            }
#endif
                            if (!std::isfinite(wy) || std::fabs(wy - cw.y) > 2.6f) continue;
                            best_d2     = d2;
                            best_nav_id = rid;
                            best_node   = idx;
                            best_cid    = cid;
                            best_pos    = Vec3{wx, wy, wz};
                            best_slot   = s;
                        }
                    }
                }
            }
        }
        if (best_node >= 0 && best_slot >= 0) {
            slots_[best_slot].amiens_aux[static_cast<size_t>(best_node)] |= kAmiensUpperWindow;
            AmiensWindowCandidate cand{};
            cand.nav_id          = best_nav_id;
            cand.node_idx        = best_node;
            cand.cluster_id      = best_cid;
            cand.los_flags       = 0U;
            cand.pos             = best_pos;
            cand.is_curated      = true;
            cand.has_curated_aim = cw.has_aim;
            cand.curated_aim_yaw = cw.has_aim ? -std::atan2(cw.aim_dx, cw.aim_dz) : 0.0f;
            amiens_windows_[amiens_window_cnt_++] = cand;
        }
    }

    // 2. 补充 0.5m 细网格中的 kAmiensUpperWindow 候选点（按 >= 3.2m 去重，限额 kMaxAmiensWindowCands 供开局 1.5s 分帧射线验真）
    for (int32_t s = 0; s < n_act && s < kMaxSlots && amiens_window_cnt_ < kMaxAmiensWindowCands; ++s) {
        const Slot& sl = slots_[s];
        const uint32_t rid = sl.ready_nav_id.load(std::memory_order_acquire);
        if (rid == 0U || !sl.amiens_aux_ready.load(std::memory_order_acquire) ||
            !sl.built_hdr.valid || sl.amiens_portal_cnt <= 0 || sl.built_hdr.cell_size > 0.60f) {
            continue;
        }
        const NavMeshHeader& hdr = sl.built_hdr;
        const int32_t stride = 2;
        for (int32_t gz = 0; gz < hdr.height && amiens_window_cnt_ < kMaxAmiensWindowCands; gz += stride) {
            const float wz = hdr.origin_z + (static_cast<float>(gz) + 0.5f) * hdr.cell_size;
            if (wz < kAmiensCdBoxMinZ || wz > kAmiensCdBoxMaxZ) continue;
            for (int32_t gx = 0; gx < hdr.width && amiens_window_cnt_ < kMaxAmiensWindowCands; gx += stride) {
                const float wx = hdr.origin_x + (static_cast<float>(gx) + 0.5f) * hdr.cell_size;
                if (wx < kAmiensCdBoxMinX || wx > kAmiensCdBoxMaxX) continue;
                const int32_t base = (gz * hdr.width + gx) * 6;
                for (int32_t l = 0; l < 6; ++l) {
                    const int32_t idx = base + l;
                    const size_t uidx = static_cast<size_t>(idx);
                    if (uidx >= sl.amiens_aux.size() || uidx >= sl.amiens_node_cluster.size()) continue;
                    if ((sl.amiens_aux[uidx] & kAmiensUpperWindow) == 0U) continue;
                    const uint16_t cid = sl.amiens_node_cluster[uidx];
                    if (cid == 0U) continue;
                    float wy = 0.0f;
#if defined(_WIN32)
                    __try {
                        if ((hdr.flags[idx] & 3U) != 1U || Popcount8(hdr.conn[idx]) < 3) continue;
                        wy = hdr.heights[idx];
                    } __except (EXCEPTION_EXECUTE_HANDLER) {
                        continue;
                    }
#endif
                    if (!std::isfinite(wy)) continue;
                    bool dup = false;
                    for (int32_t k = 0; k < amiens_window_cnt_; ++k) {
                        const float ddx = amiens_windows_[k].pos.x - wx;
                        const float ddz = amiens_windows_[k].pos.z - wz;
                        if ((ddx * ddx + ddz * ddz) < 3.2f * 3.2f && std::fabs(amiens_windows_[k].pos.y - wy) < 2.0f) {
                            dup = true;
                            break;
                        }
                    }
                    if (dup) continue;
                    AmiensWindowCandidate cand{};
                    cand.nav_id     = rid;
                    cand.node_idx   = idx;
                    cand.cluster_id = cid;
                    cand.los_flags  = 0U;
                    cand.pos        = Vec3{wx, wy, wz};
                    amiens_windows_[amiens_window_cnt_++] = cand;
                    break;
                }
            }
        }
    }
}

bool NavSemanticMap::GetNextUnverifiedAmiensWindow(AmiensWindowCandidate& out_cand) const noexcept {
    if (!amiens_cd_active_.load(std::memory_order_acquire)) {
        return false;
    }
    for (int32_t i = 0; i < amiens_window_cnt_; ++i) {
        if ((amiens_windows_[i].los_flags & kAmiensWindowChecked) == 0U) {
            out_cand = amiens_windows_[i];
            return true;
        }
    }
    return false;
}

void NavSemanticMap::CommitAmiensWindowLos(uint32_t nav_id,
                                           int32_t node_idx,
                                           bool los_flag,
                                           bool los_duel,
                                           const Vec3& duel_target,
                                           bool has_duel_target) noexcept {
    if (!amiens_cd_active_.load(std::memory_order_acquire) || nav_id == 0U || node_idx < 0) {
        return;
    }
    uint8_t flags = kAmiensWindowChecked;
    if (los_flag) flags |= kAmiensWindowLosFlag;
    if (los_duel) flags |= kAmiensWindowLosDuel;

    Vec3 cand_pos{};
    bool found_cand = false;
    for (int32_t i = 0; i < amiens_window_cnt_; ++i) {
        if (amiens_windows_[i].nav_id == nav_id && amiens_windows_[i].node_idx == node_idx) {
            amiens_windows_[i].los_flags       = flags;
            amiens_windows_[i].duel_target     = duel_target;
            amiens_windows_[i].has_duel_target = has_duel_target && los_duel;
            cand_pos   = amiens_windows_[i].pos;
            found_cand = true;
            break;
        }
    }

    const int32_t n_act = active_slots_.load(std::memory_order_acquire);
    for (int32_t s = 0; s < n_act && s < kMaxSlots; ++s) {
        Slot& sl = slots_[s];
        if (sl.ready_nav_id.load(std::memory_order_acquire) != nav_id || !sl.built_hdr.valid) {
            continue;
        }
        const size_t uidx = static_cast<size_t>(node_idx);
        if (uidx < sl.amiens_aux.size()) {
            uint8_t a = sl.amiens_aux[uidx];
            a |= flags;
            if (!los_flag && !los_duel) {
                a &= static_cast<uint8_t>(~kAmiensUpperWindow);
            }
            sl.amiens_aux[uidx] = a;
        }
        // 将同窗台 1.8m 内邻格同步写入验真位，批量剔除实心墙假窗
        if (found_cand) {
            const NavMeshHeader& hdr = sl.built_hdr;
            const int32_t rad = static_cast<int32_t>(std::ceil(1.8f / std::max(0.25f, hdr.cell_size)));
            const int32_t cgx = static_cast<int32_t>(std::floor((cand_pos.x - hdr.origin_x) / hdr.cell_size));
            const int32_t cgz = static_cast<int32_t>(std::floor((cand_pos.z - hdr.origin_z) / hdr.cell_size));
            for (int32_t dz = -rad; dz <= rad; ++dz) {
                const int32_t gz = cgz + dz;
                if (gz < 0 || gz >= hdr.height) continue;
                for (int32_t dx = -rad; dx <= rad; ++dx) {
                    const int32_t gx = cgx + dx;
                    if (gx < 0 || gx >= hdr.width) continue;
                    const int32_t base = (gz * hdr.width + gx) * 6;
                    for (int32_t l = 0; l < 6; ++l) {
                        const size_t ni = static_cast<size_t>(base + l);
                        if (ni >= sl.amiens_aux.size()) continue;
                        if ((sl.amiens_aux[ni] & kAmiensUpperWindow) == 0U) continue;
                        uint8_t na = sl.amiens_aux[ni];
                        na |= flags;
                        if (!los_flag && !los_duel) {
                            na &= static_cast<uint8_t>(~kAmiensUpperWindow);
                        }
                        sl.amiens_aux[ni] = na;
                    }
                }
            }
        }
        break;
    }
}

bool NavSemanticMap::FindAmiensTransitBridge(const Vec3& bot_pos,
                                             const Vec3& goal_pos,
                                             const Vec3* active_entries,
                                             int32_t active_entry_cnt,
                                             Vec3& out_entry_src,
                                             Vec3& out_top_dst,
                                             uint32_t& out_upper_nav_id) const noexcept {
    if (!amiens_cd_active_.load(std::memory_order_acquire) ||
        !std::isfinite(bot_pos.x) || !std::isfinite(goal_pos.x)) {
        return false;
    }
    const int32_t n_act = active_slots_.load(std::memory_order_acquire);
    float    best_score = 1e9f;
    Vec3     best_src{};
    Vec3     best_dst{};
    uint32_t best_nav_id = 0U;

    for (int32_t s = 0; s < n_act && s < kMaxSlots; ++s) {
        const Slot& sl = slots_[s];
        const uint32_t rid = sl.ready_nav_id.load(std::memory_order_acquire);
        if (rid == 0U || !sl.amiens_aux_ready.load(std::memory_order_acquire) ||
            !sl.built_hdr.valid || sl.built_hdr.cell_size > 0.60f || sl.amiens_portal_cnt < 2) {
            continue;
        }
        for (int32_t i = 0; i < sl.amiens_portal_cnt; ++i) {
            const AmiensStairPortal& p_src = sl.amiens_portals[i];
            if (!p_src.bridged_1f || !p_src.transit_cluster) continue;
            const float d_bot_src = std::hypot(p_src.entry_1f.x - bot_pos.x, p_src.entry_1f.z - bot_pos.z);
            if (d_bot_src > 48.0f) continue;
            const float d_src_goal = std::hypot(p_src.entry_1f.x - goal_pos.x, p_src.entry_1f.z - goal_pos.z);

            int32_t portal_load = 0;
            if (active_entries != nullptr && active_entry_cnt > 0) {
                for (int32_t k = 0; k < active_entry_cnt; ++k) {
                    const float lx = active_entries[k].x - p_src.entry_1f.x;
                    const float lz = active_entries[k].z - p_src.entry_1f.z;
                    if ((lx * lx + lz * lz) <= 4.0f * 4.0f) {
                        ++portal_load;
                    }
                }
            }

            for (int32_t j = 0; j < sl.amiens_portal_cnt; ++j) {
                if (j == i) continue;
                const AmiensStairPortal& p_dst = sl.amiens_portals[j];
                if (!p_dst.bridged_1f || p_dst.cluster_id != p_src.cluster_id) continue;
                const float span = std::hypot(p_dst.top_2f.x - p_src.entry_1f.x, p_dst.top_2f.z - p_src.entry_1f.z);
                if (span < 14.0f) continue;
                const float d_dst_goal = std::hypot(p_dst.top_2f.x - goal_pos.x, p_dst.top_2f.z - goal_pos.z);
                if (d_dst_goal + 8.0f >= d_src_goal) continue;

                const float score = d_bot_src + d_dst_goal + 6.0f * static_cast<float>(portal_load);
                if (score < best_score) {
                    best_score  = score;
                    best_src    = p_src.entry_1f;
                    best_dst    = p_dst.top_2f;
                    best_nav_id = rid;
                }
            }
        }
    }

    if (best_nav_id == 0U || best_score >= 1e8f) {
        return false;
    }
    out_entry_src    = best_src;
    out_top_dst      = best_dst;
    out_upper_nav_id = best_nav_id;
    return true;
}

bool NavSemanticMap::GoalHasAmiensCdUpper(int32_t goal_id, const Vec3& goal_pos) const noexcept {
    if (!amiens_cd_active_.load(std::memory_order_acquire) ||
        !std::isfinite(goal_pos.x) || !std::isfinite(goal_pos.y) || !std::isfinite(goal_pos.z)) {
        return false;
    }
    if (goal_pos.x < kAmiensCdBoxMinX || goal_pos.x > kAmiensCdBoxMaxX ||
        goal_pos.z < kAmiensCdBoxMinZ || goal_pos.z > kAmiensCdBoxMaxZ) {
        return false;
    }
    if (goal_id >= 0 && goal_id < MAX_GOALS && amiens_cd_goal_cache_[goal_id] != 0U) {
        const Vec3& cp = amiens_cd_goal_pos_[goal_id];
        const float dx = cp.x - goal_pos.x;
        const float dy = cp.y - goal_pos.y;
        const float dz = cp.z - goal_pos.z;
        if ((dx * dx + dy * dy + dz * dz) <= 1.0f) {
            return (amiens_cd_goal_cache_[goal_id] == 2U);
        }
    }

    const int32_t n_act = active_slots_.load(std::memory_order_acquire);
    int32_t upper_cnt = 0;
    for (int32_t s = 0; s < n_act && s < kMaxSlots && upper_cnt < 6; ++s) {
        const Slot& sl = slots_[s];
        if (sl.ready_nav_id.load(std::memory_order_acquire) == 0U ||
            !sl.amiens_aux_ready.load(std::memory_order_acquire) ||
            !sl.built_hdr.valid || sl.amiens_portal_cnt <= 0) {
            continue;
        }
        const NavMeshHeader& hdr = sl.built_hdr;
        const int32_t r_cells = static_cast<int32_t>(std::ceil(46.0f / hdr.cell_size));
        const int32_t stride  = (hdr.cell_size <= 0.60f) ? 2 : 1;
        const int32_t cgx     = static_cast<int32_t>(std::floor((goal_pos.x - hdr.origin_x) / hdr.cell_size));
        const int32_t cgz     = static_cast<int32_t>(std::floor((goal_pos.z - hdr.origin_z) / hdr.cell_size));
        for (int32_t dz = -r_cells; dz <= r_cells && upper_cnt < 6; dz += stride) {
            const int32_t gz = cgz + dz;
            if (gz < 0 || gz >= hdr.height) continue;
            for (int32_t dx = -r_cells; dx <= r_cells && upper_cnt < 6; dx += stride) {
                const int32_t gx = cgx + dx;
                if (gx < 0 || gx >= hdr.width) continue;
                const float wx = hdr.origin_x + (static_cast<float>(gx) + 0.5f) * hdr.cell_size;
                const float wz = hdr.origin_z + (static_cast<float>(gz) + 0.5f) * hdr.cell_size;
                const float d2 = (wx - goal_pos.x) * (wx - goal_pos.x) + (wz - goal_pos.z) * (wz - goal_pos.z);
                if (d2 < 6.0f * 6.0f || d2 > 46.0f * 46.0f) continue;
                const int32_t base = (gz * hdr.width + gx) * 6;
                for (int32_t l = 0; l < 6; ++l) {
                    const size_t uidx = static_cast<size_t>(base + l);
                    if (uidx < sl.amiens_aux.size() &&
                        (sl.amiens_aux[uidx] & (kAmiensUpperCorridor | kAmiensUpperWindow)) != 0U) {
                        ++upper_cnt;
                        break;
                    }
                }
            }
        }
    }

    const bool ok = (upper_cnt >= 6);
    if (goal_id >= 0 && goal_id < MAX_GOALS) {
        amiens_cd_goal_pos_[goal_id]   = goal_pos;
        amiens_cd_goal_cache_[goal_id] = ok ? 2U : 1U;
        uint32_t cd_goals = 0U;
        for (int32_t g = 0; g < MAX_GOALS; ++g) {
            if (amiens_cd_goal_cache_[g] == 2U) {
                ++cd_goals;
            }
        }
        g_v04_amiens_diag.cd_goal_has_upper = cd_goals;
    }
    return ok;
}

bool NavSemanticMap::FindAmiensCdUpperTps(const Vec3& goal_pos,
                                          const Vec3& bot_pos,
                                          const Vec3& hint_pos,
                                          bool want_window,
                                          const Vec3* occupied_tps,
                                          int32_t occupied_cnt,
                                          Vec3& out_tps_pos,
                                          Vec3& out_entry_1f,
                                          uint32_t& out_upper_nav_id,
                                          bool* out_has_aim_yaw,
                                          float* out_aim_yaw,
                                          const Vec3* active_entries,
                                          int32_t active_entry_cnt,
                                          bool prefer_duel_aim) const noexcept {
    if (!amiens_cd_active_.load(std::memory_order_acquire) ||
        !std::isfinite(goal_pos.x) || !std::isfinite(goal_pos.y) || !std::isfinite(goal_pos.z)) {
        return false;
    }
    const int32_t n_act = active_slots_.load(std::memory_order_acquire);
    float    best_fine_score    = 1e9f;
    Vec3     best_fine_tps{};
    Vec3     best_fine_entry{};
    uint32_t best_fine_nav_id   = 0U;
    bool     best_fine_has_aim  = false;
    float    best_fine_aim_yaw  = 0.0f;
    float    best_coarse_score  = 1e9f;
    Vec3     best_coarse_tps{};
    Vec3     best_coarse_entry{};
    uint32_t best_coarse_nav_id = 0U;

    auto find_best_portal_for_cluster = [&](const Slot& sl, uint16_t cid, Vec3& out_e1f, float& out_eff_d) noexcept -> bool {
        float best_ed = 1e9f;
        bool found = false;
        for (int32_t pi = 0; pi < sl.amiens_portal_cnt; ++pi) {
            const AmiensStairPortal& pt = sl.amiens_portals[pi];
            if (pt.cluster_id != cid) continue;
            const float edx = pt.entry_1f.x - bot_pos.x;
            const float edz = pt.entry_1f.z - bot_pos.z;
            const float ed  = std::sqrt(edx * edx + edz * edz);
            int32_t portal_load = 0;
            if (active_entries != nullptr && active_entry_cnt > 0) {
                for (int32_t k = 0; k < active_entry_cnt; ++k) {
                    const float lx = active_entries[k].x - pt.entry_1f.x;
                    const float lz = active_entries[k].z - pt.entry_1f.z;
                    if ((lx * lx + lz * lz) <= 4.0f * 4.0f) {
                        ++portal_load;
                    }
                }
            }
            const float eff_ed = ed + 6.0f * static_cast<float>(portal_load);
            if (eff_ed < best_ed) {
                best_ed = eff_ed;
                out_e1f = pt.entry_1f;
                found   = true;
            }
        }
        out_eff_d = best_ed;
        return found;
    };

    // Patch B: 优先从已合并的 v0.3 精选窗 + 射线验真窗候选池挑选高价值架枪真窗
    if (want_window && amiens_window_cnt_ > 0) {
        for (int32_t wi = 0; wi < amiens_window_cnt_; ++wi) {
            const AmiensWindowCandidate& wc = amiens_windows_[wi];
            if (wc.nav_id == 0U || wc.cluster_id == 0U) continue;
            const bool checked = ((wc.los_flags & kAmiensWindowChecked) != 0U);
            const bool los_ok  = ((wc.los_flags & (kAmiensWindowLosFlag | kAmiensWindowLosDuel)) != 0U);
            if (checked && !los_ok) continue; // 100% 剔除已验真不通视的实心墙假窗

            const float dgx = wc.pos.x - goal_pos.x;
            const float dgz = wc.pos.z - goal_pos.z;
            const float dg2 = dgx * dgx + dgz * dgz;
            if (dg2 < 6.0f * 6.0f || dg2 > 48.0f * 48.0f) continue;
            const float dy = wc.pos.y - goal_pos.y;
            if (dy < 2.80f || dy > 6.50f) continue;

            const Slot* sl = FindReadySlot(wc.nav_id);
            if (sl == nullptr || sl->amiens_portal_cnt <= 0) continue;
            Vec3 cand_entry{};
            float eff_entry_d = 1e9f;
            if (!find_best_portal_for_cluster(*sl, wc.cluster_id, cand_entry, eff_entry_d)) continue;

            const float dhx = wc.pos.x - hint_pos.x;
            const float dhz = wc.pos.z - hint_pos.z;
            float score = 0.45f * std::sqrt(dhx * dhx + dhz * dhz) + 0.14f * eff_entry_d;
            if (wc.is_curated) {
                score -= 5.0f;
            }
            if ((wc.los_flags & kAmiensWindowLosFlag) != 0U && (wc.los_flags & kAmiensWindowLosDuel) != 0U) {
                score -= 11.0f;
            } else if (los_ok) {
                score -= 7.5f;
            } else {
                score -= 2.5f; // 开局前 1.5s 尚未验真候选保底保留
            }
            if (occupied_tps != nullptr && occupied_cnt > 0) {
                for (int32_t oi = 0; oi < occupied_cnt; ++oi) {
                    const float ox = wc.pos.x - occupied_tps[oi].x;
                    const float oz = wc.pos.z - occupied_tps[oi].z;
                    if ((ox * ox + oz * oz) < 4.5f * 4.5f) {
                        score += 18.0f;
                    }
                }
            }
            if (score < best_fine_score) {
                best_fine_score  = score;
                best_fine_tps    = wc.pos;
                best_fine_entry  = cand_entry;
                best_fine_nav_id = wc.nav_id;
                if (prefer_duel_aim && wc.has_duel_target) {
                    const float fx = wc.duel_target.x - wc.pos.x;
                    const float fz = wc.duel_target.z - wc.pos.z;
                    if ((fx * fx + fz * fz) > 1e-4f) {
                        best_fine_has_aim = true;
                        best_fine_aim_yaw = -std::atan2(fx, fz);
                    }
                } else if (wc.has_curated_aim) {
                    best_fine_has_aim = true;
                    best_fine_aim_yaw = wc.curated_aim_yaw;
                } else {
                    best_fine_has_aim = false;
                }
            }
        }
    }

    for (int32_t s = 0; s < n_act && s < kMaxSlots; ++s) {
        const Slot& sl = slots_[s];
        const uint32_t rid = sl.ready_nav_id.load(std::memory_order_acquire);
        if (rid == 0U || !sl.amiens_aux_ready.load(std::memory_order_acquire) ||
            !sl.built_hdr.valid || sl.amiens_portal_cnt <= 0) {
            continue;
        }
        const NavMeshHeader& hdr = sl.built_hdr;
        const float max_x = hdr.origin_x + static_cast<float>(hdr.width) * hdr.cell_size;
        const float max_z = hdr.origin_z + static_cast<float>(hdr.height) * hdr.cell_size;
        if (max_x < goal_pos.x - 46.0f || hdr.origin_x > goal_pos.x + 46.0f ||
            max_z < goal_pos.z - 46.0f || hdr.origin_z > goal_pos.z + 46.0f) {
            continue;
        }

        const bool is_fine_mesh = (hdr.cell_size <= 0.60f);
        const int32_t r_cells   = static_cast<int32_t>(std::ceil(46.0f / hdr.cell_size));
        const int32_t stride    = is_fine_mesh ? 2 : 1;
        const int32_t cgx       = static_cast<int32_t>(std::floor((goal_pos.x - hdr.origin_x) / hdr.cell_size));
        const int32_t cgz       = static_cast<int32_t>(std::floor((goal_pos.z - hdr.origin_z) / hdr.cell_size));

        for (int32_t dz = -r_cells; dz <= r_cells; dz += stride) {
            const int32_t gz = cgz + dz;
            if (gz < 0 || gz >= hdr.height) continue;
            const float wz = hdr.origin_z + (static_cast<float>(gz) + 0.5f) * hdr.cell_size;
            const float dgz = wz - goal_pos.z;
            for (int32_t dx = -r_cells; dx <= r_cells; dx += stride) {
                const int32_t gx = cgx + dx;
                if (gx < 0 || gx >= hdr.width) continue;
                const float wx = hdr.origin_x + (static_cast<float>(gx) + 0.5f) * hdr.cell_size;
                const float dgx = wx - goal_pos.x;
                const float dg2 = dgx * dgx + dgz * dgz;
                if (dg2 < 6.0f * 6.0f || dg2 > 46.0f * 46.0f) continue;

                const int32_t base = (gz * hdr.width + gx) * 6;
                for (int32_t l = 0; l < 6; ++l) {
                    const int32_t idx = base + l;
                    const size_t uidx = static_cast<size_t>(idx);
                    if (uidx >= sl.amiens_aux.size() || uidx >= sl.amiens_node_cluster.size()) continue;
                    const uint8_t aux = sl.amiens_aux[uidx];
                    if ((aux & (kAmiensUpperCorridor | kAmiensUpperWindow)) == 0U) continue;
                    // Patch B: 突击/医疗穿廊严禁进入单楼梯盲房，仅允许双出口贯通簇 CorridorTransitCluster
                    if (!want_window && is_fine_mesh && (aux & kAmiensTransitCluster) == 0U) continue;
                    // Patch B: 已验真不通视的假窗直接剔除
                    if (want_window && (aux & kAmiensWindowChecked) != 0U &&
                        (aux & (kAmiensWindowLosFlag | kAmiensWindowLosDuel)) == 0U) {
                        continue;
                    }
                    const uint16_t cid = sl.amiens_node_cluster[uidx];
                    if (cid == 0U) continue;

                    float wy = goal_pos.y + 4.0f;
                    int32_t pc = 4;
#if defined(_WIN32)
                    __try {
                        if ((hdr.flags[idx] & 3U) != 1U) continue;
                        pc = Popcount8(hdr.conn[idx]);
                        wy = hdr.heights[idx];
                    } __except (EXCEPTION_EXECUTE_HANDLER) {
                        continue;
                    }
#endif
                    const int32_t min_pc = want_window ? 3 : 4;
                    if (pc < min_pc || !std::isfinite(wy) || wy < goal_pos.y + 2.80f || wy > goal_pos.y + 6.50f) {
                        continue;
                    }

                    Vec3 cand_entry{};
                    float best_entry_d = 1e9f;
                    if (!find_best_portal_for_cluster(sl, cid, cand_entry, best_entry_d)) continue;

                    const float dhx = wx - hint_pos.x;
                    const float dhz = wz - hint_pos.z;
                    float score = 0.50f * std::sqrt(dhx * dhx + dhz * dhz) + 0.16f * best_entry_d;
                    if (want_window) {
                        if ((aux & kAmiensWindowLosFlag) != 0U && (aux & kAmiensWindowLosDuel) != 0U) {
                            score -= 10.0f;
                        } else if ((aux & (kAmiensWindowLosFlag | kAmiensWindowLosDuel)) != 0U) {
                            score -= 7.0f;
                        } else if ((aux & kAmiensUpperWindow) != 0U) {
                            score -= 3.5f;
                        }
                        if (dg2 >= 12.0f * 12.0f && dg2 <= 38.0f * 38.0f) {
                            score -= 2.0f;
                        }
                    } else {
                        if (pc >= 5) {
                            score -= 3.5f;
                        }
                        if (wx >= -34.0f && wx <= 45.0f && wz >= -58.0f && wz <= -16.0f) {
                            score -= 3.0f;
                        }
                    }

                    // 防叠罗汉互斥：同队已占窗位 < 4.5m 施加 +18.0f 排斥分，沿二楼长廊均匀铺开
                    if (occupied_tps != nullptr && occupied_cnt > 0) {
                        for (int32_t oi = 0; oi < occupied_cnt; ++oi) {
                            const float ox = wx - occupied_tps[oi].x;
                            const float oz = wz - occupied_tps[oi].z;
                            if ((ox * ox + oz * oz) < 4.5f * 4.5f) {
                                score += 18.0f;
                            }
                        }
                    }

                    if (is_fine_mesh) {
                        if (score < best_fine_score) {
                            best_fine_score   = score;
                            best_fine_tps     = Vec3{wx, wy, wz};
                            best_fine_entry   = cand_entry;
                            best_fine_nav_id  = rid;
                            best_fine_has_aim = false;
                        }
                    } else {
                        if (score < best_coarse_score) {
                            best_coarse_score  = score;
                            best_coarse_tps    = Vec3{wx, wy, wz};
                            best_coarse_entry  = cand_entry;
                            best_coarse_nav_id = rid;
                        }
                    }
                }
            }
        }
    }

    // Wave 1.4: 严格优先 CD_0.5m (cell_size <= 0.60f) 室内/跨桥二楼走廊与窗口；仅在无 0.5m 候选时回退 MAIN_2.0m SelectLayer 二楼走廊
    const bool     use_fine    = (best_fine_nav_id != 0U && best_fine_score < 1e8f);
    const uint32_t best_nav_id = use_fine ? best_fine_nav_id : best_coarse_nav_id;
    const float    best_score  = use_fine ? best_fine_score  : best_coarse_score;
    const Vec3     best_tps    = use_fine ? best_fine_tps    : best_coarse_tps;
    const Vec3     best_entry  = use_fine ? best_fine_entry  : best_coarse_entry;

    if (best_nav_id == 0U || best_score >= 1e8f) {
        return false;
    }
    out_tps_pos      = best_tps;
    out_entry_1f     = best_entry;
    out_upper_nav_id = best_nav_id;
    if (out_has_aim_yaw != nullptr && out_aim_yaw != nullptr) {
        if (want_window) {
            if (use_fine && best_fine_has_aim) {
                *out_has_aim_yaw = true;
                *out_aim_yaw     = best_fine_aim_yaw;
            } else if (prefer_duel_aim) {
                // 对射槽位：南北跨铁轨对射 (Z ≈ -25 <-> Z ≈ -61)
                const float opp_z = (best_tps.z > -42.0f) ? -61.0f : -25.0f;
                const float opp_x = (best_tps.x < 5.4f) ? 20.0f : -12.0f;
                const float fx = opp_x - best_tps.x;
                const float fz = opp_z - best_tps.z;
                if ((fx * fx + fz * fz) > 1e-4f) {
                    *out_has_aim_yaw = true;
                    *out_aim_yaw     = -std::atan2(fx, fz);
                }
            } else {
                const float fx = goal_pos.x - best_tps.x;
                const float fz = goal_pos.z - best_tps.z;
                if ((fx * fx + fz * fz) > 1e-4f) {
                    *out_has_aim_yaw = true;
                    *out_aim_yaw     = -std::atan2(fx, fz);
                }
            }
        }
    }
    return true;
}

bool NavSemanticMap::ValidateAmiensUpperTps(const Vec3& tps_pos,
                                            const Vec3& goal_pos,
                                            Vec3& out_safe_pos,
                                            uint32_t preferred_upper_nav_id) const noexcept {
    if (!amiens_cd_active_.load(std::memory_order_acquire) ||
        !std::isfinite(tps_pos.x) || !std::isfinite(tps_pos.y) || !std::isfinite(tps_pos.z) ||
        !std::isfinite(goal_pos.x) || !std::isfinite(goal_pos.y) || !std::isfinite(goal_pos.z)) {
        return false;
    }
    const float dx = tps_pos.x - goal_pos.x;
    const float dz = tps_pos.z - goal_pos.z;
    if ((dx * dx + dz * dz) > 56.0f * 56.0f || tps_pos.y < goal_pos.y + 2.2f) {
        return false;
    }

    auto try_validate_slot = [&](const Slot& sl) noexcept -> bool {
        if (sl.ready_nav_id.load(std::memory_order_acquire) == 0U ||
            !sl.amiens_aux_ready.load(std::memory_order_acquire) ||
            !sl.built_hdr.valid || !sl.built_hdr.CoversXZ(tps_pos.x, tps_pos.z)) {
            return false;
        }
        const NavCellSample smp = TerrainMap::SampleAt(sl.built_hdr, tps_pos.x, tps_pos.y, tps_pos.z);
        if (!smp.valid || !smp.walkable || smp.conn_mask == 0U ||
            std::fabs(smp.height - tps_pos.y) > 2.0f || smp.node_id < 0) {
            return false;
        }
        const size_t uidx = static_cast<size_t>(smp.node_id);
        if (uidx >= sl.amiens_aux.size() ||
            (sl.amiens_aux[uidx] & (kAmiensUpperCorridor | kAmiensUpperWindow)) == 0U) {
            return false;
        }
        out_safe_pos = Vec3{tps_pos.x, smp.height, tps_pos.z};
        return true;
    };

    if (preferred_upper_nav_id != 0U) {
        const Slot* pref = FindReadySlot(preferred_upper_nav_id);
        if (pref != nullptr && try_validate_slot(*pref)) {
            return true;
        }
    }
    const int32_t n_act = active_slots_.load(std::memory_order_acquire);
    for (int32_t pass = 0; pass < 2; ++pass) {
        for (int32_t s = 0; s < n_act && s < kMaxSlots; ++s) {
            const Slot& sl = slots_[s];
            const bool is_fine = (sl.built_hdr.cell_size <= 0.60f);
            if ((pass == 0 && !is_fine) || (pass == 1 && is_fine)) continue;
            if (try_validate_slot(sl)) {
                return true;
            }
        }
    }
    return false;
}

} // namespace bf1
