#ifndef WORLD_CHUNK_H
#define WORLD_CHUNK_H

#include <nds.h>
#include <stdint.h>
#include "world/Block.h"

class World;

// Compact 8 x 128 x 8 chunk (~20.1 KB fixed RAM) with 16 vertical 8-block sections
// so every local vertex coordinate lies in [-4, +4] (fits DS hardware v16 4.12 fixed-point directly!).
class Chunk {
public:
    static constexpr int W = 8;
    static constexpr int H = 128;
    static constexpr int D = 8;
    static constexpr int SEC_H = 8;
    static constexpr int SECTIONS = H / SEC_H;   // 16

    Chunk();
    ~Chunk();

    void reset(int cx, int cz);
    void freeDisplayLists();

    int cx() const { return m_cx; }
    int cz() const { return m_cz; }
    bool active() const { return m_active; }
    bool generated() const { return m_generated; }
    void setGenerated(bool g) { m_generated = g; }
    bool modified() const { return m_modified; }
    void setModified(bool m) { m_modified = m; }

    uint8_t*       rawBlocks()       { return m_blocks; }
    const uint8_t* rawBlocks() const { return m_blocks; }
    uint8_t*       rawMetaOrNull()       { return m_meta; }
    const uint8_t* rawMetaOrNull() const { return m_meta; }
    uint8_t*       ensureMeta();

    inline uint8_t getBlock(int x, int y, int z) const {
        if ((unsigned)x >= W || (unsigned)y >= H || (unsigned)z >= D) return BLK_AIR;
        return m_blocks[(y << 6) | (z << 3) | x];
    }

    inline void setBlockRaw(int x, int y, int z, uint8_t id) {
        if ((unsigned)x >= W || (unsigned)y >= H || (unsigned)z >= D) return;
        m_blocks[(y << 6) | (z << 3) | x] = id;
    }

    inline uint8_t getMeta(int x, int y, int z) const {
        if (!m_meta || (unsigned)x >= W || (unsigned)y >= H || (unsigned)z >= D) return 0;
        const int idx = (y << 6) | (z << 3) | x;
        const uint8_t b = m_meta[idx >> 1];
        return (idx & 1) ? (b >> 4) : (b & 0x0F);
    }

    void setMetaRaw(int x, int y, int z, uint8_t v);

    inline uint8_t getSkyLight(int x, int y, int z) const {
        if ((unsigned)x >= W || (unsigned)y >= H || (unsigned)z >= D) return 15;
        return m_light[(y << 6) | (z << 3) | x] >> 4;
    }

    inline uint8_t getBlockLight(int x, int y, int z) const {
        if ((unsigned)x >= W || (unsigned)y >= H || (unsigned)z >= D) return 0;
        return m_light[(y << 6) | (z << 3) | x] & 0x0F;
    }

    inline void setBlockLightRaw(int x, int y, int z, uint8_t v) {
        if ((unsigned)x >= W || (unsigned)y >= H || (unsigned)z >= D) return;
        const int idx = (y << 6) | (z << 3) | x;
        m_light[idx] = (uint8_t)((m_light[idx] & 0xF0) | (v & 0x0F));
    }

    inline uint8_t columnTop(int x, int z) const {
        return m_topY[(z << 3) | x];
    }
    int minSurfSec() const { return m_minSurfSec; }
    int maxSec()     const { return m_maxSec; }

    void recomputeHeightAndSky();
    void clearBlockLight();
    void markAllSectionsDirty() {
        const int topS = (m_maxSec < SECTIONS) ? m_maxSec : (SECTIONS - 1);
        m_dirtyMask = (uint16_t)((1u << (topS + 1)) - 1u);
    }
    void markSurfaceSectionsDirty() {
        const int topS = (m_maxSec < SECTIONS) ? m_maxSec : (SECTIONS - 1);
        const int loS  = (m_minSurfSec > 0) ? (m_minSurfSec - 1) : 0;
        for (int s = loS; s <= topS; s++) m_dirtyMask |= (uint16_t)(1u << s);
    }
    void markSectionDirty(int sec) {
        if (sec >= 0 && sec < SECTIONS) m_dirtyMask |= (uint16_t)(1u << sec);
    }
    bool hasDirtySection(int minSec = 0, int maxSec = SECTIONS - 1) const {
        if (minSec > maxSec) return false;
        const uint16_t mask = (uint16_t)(((1u << (maxSec - minSec + 1)) - 1u) << minSec);
        return (m_dirtyMask & mask) != 0;
    }
    bool hasOpaque() const { return m_opaqueMask != 0; }
    bool hasSeabed() const { return m_dlSeabed != nullptr && m_dlSeabedQuads > 0; }
    bool hasWater()  const { return m_waterMask != 0; }

    // Rebuilds at most one dirty 8x8x8 section in [minSec..maxSec] (nearest to preferSec first!). Returns true if work was done.
    bool rebuildNextDirtySection(const World& world, int minSec = 0, int maxSec = SECTIONS - 1, int preferSec = SECTIONS - 1);

    // Draws built opaque, greedy seabed, or water sections in [minSection..maxSection], prioritized around camSec!
    // Pass `skipMask` (e.g. already-drawn eye-level band) to avoid double-drawing in multi-pass priority rendering.
    void drawOpaque(int& polyBudget, int camSec, int minSection, int maxSection, uint32_t frameId,
                    uint16_t skipMask = 0, bool skipFloatingRoofs = true) const;
    void drawSeabed(int& polyBudget, uint32_t frameId) const;
    void drawWater(int& polyBudget, int camSec, int minSection = 0, int maxSection = SECTIONS - 1) const;

    // True if section `sec` (or `sec-1`) was actually submitted to GPU on `frameId` (prevents floating mobs!)
    bool wasSectionDrawn(int sec, uint32_t frameId) const {
        if (m_lastDrawFrame != frameId) return false;
        if (sec < 0 || sec >= SECTIONS) return false;
        if (m_drawnSecMask & (1u << sec)) return true;
        if (sec > 0 && (m_drawnSecMask & (1u << (sec - 1)))) return true;
        return false;
    }

    uint32_t displayListBytes() const;

private:
    int m_cx = 0, m_cz = 0;
    bool m_active = false;
    bool m_generated = false;
    bool m_modified = false;
    uint8_t m_minSurfSec = 0;
    uint8_t m_maxSec = SECTIONS - 1;
    uint16_t m_dirtyMask = 0;
    uint16_t m_opaqueMask = 0;
    uint16_t m_waterMask = 0;
    mutable uint32_t m_lastDrawFrame = 0;
    mutable uint16_t m_drawnSecMask = 0;

    uint8_t  m_blocks[W * H * D];        // 8,192 B
    uint8_t* m_meta = nullptr;           // 4,096 B lazy-allocated only when non-zero metadata is set (saves >330 KB on 9x9!)
    uint8_t  m_light[W * H * D];         // 8,192 B (high nibble sky, low nibble block)
    uint8_t  m_topY[W * D];              //    64 B

    u32*     m_dlOpaque[SECTIONS];
    u32*     m_dlWater[SECTIONS];
    u32*     m_dlSeabed = nullptr;
    uint16_t m_dlOpaqueQuads[SECTIONS];
    uint16_t m_dlWaterQuads[SECTIONS];
    uint16_t m_dlSeabedQuads = 0;
    uint32_t m_dlBytes = 0;
};

#endif
