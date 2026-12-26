#ifndef WORLD_WORLD_H
#define WORLD_WORLD_H

#include <nds.h>
#include <stdint.h>
#include "core/FixedMath.h"
#include "world/Chunk.h"
#include "world/WorldGen.h"

class Player;
class Inventory;

struct RayHit {
    bool hit;
    int  bx, by, bz;       // targeted block
    int  px, py, pz;       // adjacent block (for placement)
    uint8_t blockId;
};

// Fixed-pool chunk manager (no heap fragmentation on 4 MB DS).
// Pool holds up to 9x9 active window (81 chunks = 32-block radius) + 3 spare = 84 chunks (~1.38 MB fixed RAM with lazy meta).
class World {
public:
    static constexpr int MAX_RADIUS = 4;     // 1=3x3 (8b), 2=5x5 (16b), 3=7x7 (24b), 4=9x9 (32b)
    static constexpr int POOL_SIZE  = 84;

    World();
    ~World();

    void init(uint32_t seed, WorldSize size, WorldType type, int viewRadius, int saveSlot = -1);
    void setViewRadius(int radius);
    int  viewRadius() const { return m_radius; }
    uint32_t seed() const { return m_seed; }
    WorldSize worldSize() const { return m_size; }
    WorldType worldType() const { return m_type; }
    int  saveSlot() const { return m_saveSlot; }
    void setSaveSlot(int slot) { m_saveSlot = slot; }
    uint32_t worldTime() const { return m_worldTime; }
    void setWorldTime(uint32_t t);
    void tickTime();
    void tickLiquids();
    bool igniteTnt(int gx, int gy, int gz);
    void explode(int cx, int cy, int cz, int radius, Player& player, Inventory* inv = nullptr, bool fromBoomer = false);
    void tickTnt(Player& player, Inventory* inv = nullptr);
    void drawPrimedTnt() const;
    int  skyLightScale() const;
    void skyColor(u8& r, u8& g, u8& b) const;
    uint8_t dimension() const { return m_dimension; }
    void setDimension(uint8_t dim) { m_dimension = dim; }
    bool achievementsDisabled() const { return m_achDisabled; }
    void setAchievementsDisabled(bool d) { m_achDisabled = d; }
    void clearPool();
    void markAllChunksDirty();
    int  saveAllModified();

    // True when player eye is inside an enclosed Overworld cave (0..1 sky light, solid roof overhead)
    bool isEnclosedCave(fx::fx32 camX, fx::fx32 camY, fx::fx32 camZ) const;

    // Recenters window around player, generates missing chunks incrementally, and rebuilds dirty sections within budget.
    void update(fx::fx32 playerX, fx::fx32 playerY, fx::fx32 playerZ, uint32_t budgetMs);

    // Loading progress 0..100 for initial chunk window
    int  loadPercent() const;
    bool isInitialWindowReady() const;

    uint8_t getBlock(int gx, int gy, int gz) const;
    uint8_t getMeta(int gx, int gy, int gz) const;
    int     getSkyLight(int gx, int gy, int gz) const;
    int     getBlockLight(int gx, int gy, int gz) const;
    bool    setBlock(int gx, int gy, int gz, uint8_t id, uint8_t meta = 0);
    void    recomputeBlockLightAround(int gx, int gy, int gz);
    bool    tryIgnitePortal(int gx, int gy, int gz);
    void    buildReturnPortal(int gx, int gy, int gz);

    // Sample top block map color for live bottom-screen minimap (returns 0 if unloaded)
    u16     sampleMapColor(int gx, int gz) const;

    // Fixed-point DDA raycast from eye along look vector up to maxDistBlocks
    RayHit  raycast(fx::fx32 eyeX, fx::fx32 eyeY, fx::fx32 eyeZ,
                    fx::fx32 dirX, fx::fx32 dirY, fx::fx32 dirZ,
                    int maxDistBlocks = 5, bool hitLiquids = false) const;

    void    drawAll(fx::fx32 camX, fx::fx32 camY, fx::fx32 camZ, int yawBrads, int pitchBrads = 0) const;
    void    drawWater(fx::fx32 camY) const;
    uint32_t drawFrameId() const { return m_drawFrameId; }
    uint32_t totalDisplayListKB() const;
    int     loadedChunkCount() const;

    // O(1) direct-mapped chunk lookup (16x16 grid; safe for all active 9x9 chunks!)
    inline Chunk* findChunk(int cx, int cz) {
        if (!m_pool) return nullptr;
        const int8_t idx = m_grid[cz & 15][cx & 15];
        if (idx >= 0) {
            Chunk& c = m_pool[idx];
            if (c.active() && c.cx() == cx && c.cz() == cz) return &c;
        }
        return nullptr;
    }

    inline const Chunk* findChunk(int cx, int cz) const {
        if (!m_pool) return nullptr;
        const int8_t idx = m_grid[cz & 15][cx & 15];
        if (idx >= 0) {
            const Chunk& c = m_pool[idx];
            if (c.active() && c.cx() == cx && c.cz() == cz) return &c;
        }
        return nullptr;
    }

private:
    Chunk*       allocChunkSlot(int cx, int cz, int centerCX, int centerCZ);
    void         queueLiquidAround(int gx, int gy, int gz);

    Chunk*    m_pool = nullptr;    // heap-allocated once at init (84 chunks)
    int8_t    m_grid[16][16];      // 256 B O(1) direct-mapped chunk index table
    uint32_t  m_seed = 0;
    WorldSize m_size = WS_CLASSIC_128;
    WorldType m_type = WT_DEFAULT;
    int       m_radius = 2;
    int       m_saveSlot = -1;
    uint32_t  m_worldTime = 6000;
    int       m_lastSkyScale = 15;
    uint8_t   m_dimension = 0;
    int       m_centerCX = 0;
    int       m_centerCZ = 0;
    int       m_centerSec = 5;
    bool      m_wasUnderground = false;
    bool      m_allClean = false;
    bool      m_achDisabled = false;
    mutable uint32_t m_drawFrameId = 0;
};

#endif
