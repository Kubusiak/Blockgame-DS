#include "world/World.h"
#include "world/WorldSave.h"
#include "world/BlockEntities.h"
#include "world/MobManager.h"
#include "world/DropManager.h"
#include "player/Player.h"
#include "audio/Sfx.h"
#include "core/Profiler.h"
#include "video/AtlasGen.h"
#include <new>
#include <string.h>

namespace {
    // Lightweight fixed liquid & falling-sand simulation ring queues (zero heap allocs)
    constexpr int LIQ_Q_CAP = 128;
    struct LiqNode { int16_t x, y, z; };
    LiqNode s_liqQ[LIQ_Q_CAP];
    int s_liqHead = 0, s_liqTail = 0;
    uint32_t s_liqTickDiv = 0;

    constexpr int SAND_Q_CAP = 64;
    LiqNode s_sandQ[SAND_Q_CAP];
    int s_sandHead = 0, s_sandTail = 0;

    constexpr int MAX_PRIMED_TNT = 4;
    struct PrimedTnt {
        bool     active = false;
        fx::fx32 x = 0, y = 0, z = 0;
        fx::fx32 vy = 0;
        int      fuse = 0;
    };
    PrimedTnt s_tnt[MAX_PRIMED_TNT];

    void pushLiq(int x, int y, int z) {
        const int next = (s_liqTail + 1) & (LIQ_Q_CAP - 1);
        if (next == s_liqHead) return;
        s_liqQ[s_liqTail] = { (int16_t)x, (int16_t)y, (int16_t)z };
        s_liqTail = next;
    }

    void pushSand(int x, int y, int z) {
        const int next = (s_sandTail + 1) & (SAND_Q_CAP - 1);
        if (next == s_sandHead) return;
        s_sandQ[s_sandTail] = { (int16_t)x, (int16_t)y, (int16_t)z };
        s_sandTail = next;
    }

    struct VisChunk {
        const Chunk* c;
        uint8_t      minSec;
        uint8_t      maxSec;
        int16_t      sideKey;
    };
    VisChunk s_vis[81];
    int s_visCount = 0;
}

World::World() {
    memset(m_grid, -1, sizeof(m_grid));
}

World::~World() {
    delete[] m_pool;
    m_pool = nullptr;
}

void World::init(uint32_t seed, WorldSize size, WorldType type, int viewRadius, int saveSlot) {
    m_seed = seed;
    m_size = size;
    m_type = type;
    m_radius = fx::clamp(viewRadius, 1, MAX_RADIUS);
    m_saveSlot = saveSlot;
    m_worldTime = 6000;
    m_lastSkyScale = 15;
    m_dimension = 0;
    m_centerCX = 0;
    m_centerCZ = 0;

    if (!m_pool) {
        m_pool = new (std::nothrow) Chunk[POOL_SIZE];
    }
    clearPool();
}

void World::clearPool() {
    s_liqHead = s_liqTail = 0;
    s_sandHead = s_sandTail = 0;
    for (int i = 0; i < MAX_PRIMED_TNT; i++) s_tnt[i].active = false;
    memset(m_grid, -1, sizeof(m_grid));
    m_allClean = false;
    if (m_pool) {
        for (int i = 0; i < POOL_SIZE; i++) {
            m_pool[i].freeDisplayLists();
            m_pool[i].reset(0x7FFF, 0x7FFF);
            m_pool[i].setGenerated(false);
            m_pool[i].setModified(false);
        }
    }
}

void World::queueLiquidAround(int gx, int gy, int gz) {
    static const int OFF[7][3] = { {0,0,0},{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
    for (int i = 0; i < 7; i++) {
        const int nx = gx + OFF[i][0], ny = gy + OFF[i][1], nz = gz + OFF[i][2];
        if (getBlock(nx, ny, nz) == BLK_WATER) pushLiq(nx, ny, nz);
    }
}

void World::tickLiquids() {
    // Step falling Sand blocks (10 Hz) so beaches/caves collapse realistically!
    if ((s_liqTickDiv & 1u) == 0) {
        int sBudget = 6;
        while (s_sandHead != s_sandTail && sBudget-- > 0) {
            const LiqNode n = s_sandQ[s_sandHead];
            s_sandHead = (s_sandHead + 1) & (SAND_Q_CAP - 1);
            if (getBlock(n.x, n.y, n.z) != BLK_SAND || n.y <= 1) continue;
            const uint8_t below = getBlock(n.x, n.y - 1, n.z);
            if (below == BLK_AIR || Blocks::isLiquid(below)) {
                setBlock(n.x, n.y, n.z, BLK_AIR, 0);
                setBlock(n.x, n.y - 1, n.z, BLK_SAND, 0);
                pushSand(n.x, n.y - 1, n.z);
                if (getBlock(n.x, n.y + 1, n.z) == BLK_SAND) pushSand(n.x, n.y + 1, n.z);
            }
        }
    }

    if ((++s_liqTickDiv & 3u) != 0) return;   // 5 Hz authentic BlockCraftDS water flow rate
    int budget = 8;
    while (s_liqHead != s_liqTail && budget-- > 0) {
        const LiqNode n = s_liqQ[s_liqHead];
        s_liqHead = (s_liqHead + 1) & (LIQ_Q_CAP - 1);
        if (getBlock(n.x, n.y, n.z) != BLK_WATER) continue;
        const uint8_t lvl = getMeta(n.x, n.y, n.z);

        // 1. Flow straight down first
        if (n.y > 1 && getBlock(n.x, n.y - 1, n.z) == BLK_AIR) {
            if (setBlock(n.x, n.y - 1, n.z, BLK_WATER, 1)) {
                pushLiq(n.x, n.y - 1, n.z);
            }
            continue;
        }
        // 2. Spread horizontally if resting on a solid block and level < 7
        if (lvl < 7 && (n.y <= 1 || Blocks::isSolid(getBlock(n.x, n.y - 1, n.z)))) {
            static const int HD[4][2] = { {1,0},{-1,0},{0,1},{0,-1} };
            for (int d = 0; d < 4; d++) {
                const int nx = n.x + HD[d][0], nz = n.z + HD[d][1];
                if (getBlock(nx, n.y, nz) == BLK_AIR) {
                    if (setBlock(nx, n.y, nz, BLK_WATER, (uint8_t)(lvl + 1))) {
                        pushLiq(nx, n.y, nz);
                    }
                }
            }
        }
    }
}

bool World::igniteTnt(int gx, int gy, int gz) {
    if (getBlock(gx, gy, gz) != BLK_TNT) return false;
    int slot = -1;
    for (int i = 0; i < MAX_PRIMED_TNT; i++) {
        if (!s_tnt[i].active) { slot = i; break; }
    }
    if (slot < 0) return false;
    setBlock(gx, gy, gz, BLK_AIR, 0);
    s_tnt[slot].active = true;
    s_tnt[slot].x = fx::fromInt(gx) + fx::HALF;
    s_tnt[slot].y = fx::fromInt(gy);
    s_tnt[slot].z = fx::fromInt(gz) + fx::HALF;
    s_tnt[slot].vy = 900;   // authentic little TNT ignition hop!
    s_tnt[slot].fuse = 50;  // 2.5 seconds at 20 TPS
    Sfx::craftDone();
    return true;
}

void World::explode(int cx, int cy, int cz, int radius, Player& player, Inventory* inv, bool fromBoomer) {
    Sfx::explode();
    const bool inWater = (getBlock(cx, cy, cz) == BLK_WATER);
    const int r2 = radius * radius + 1;
    if (!inWater) {
        for (int dy = -radius; dy <= radius; dy++) {
            for (int dz = -radius; dz <= radius; dz++) {
                for (int dx = -radius; dx <= radius; dx++) {
                    if (dx * dx + dy * dy + dz * dz > r2) continue;
                    const int bx = cx + dx, by = cy + dy, bz = cz + dz;
                    const uint8_t b = getBlock(bx, by, bz);
                    if (b == BLK_AIR || b == BLK_BEDROCK || b == BLK_OBSIDIAN || b == BLK_PORTAL || Blocks::isLiquid(b)) continue;
                    if (b == BLK_TNT) {
                        igniteTnt(bx, by, bz);   // chain reaction!
                    } else {
                        setBlock(bx, by, bz, BLK_AIR, 0);
                        const uint8_t dropId = Blocks::info(b).dropId;
                        if (dropId != BLK_AIR && (((bx * 31 + by * 17 + bz * 13) & 3) == 0)) {
                            DropManager::spawnAtBlock(bx, by, bz, dropId, 1);
                        }
                    }
                }
            }
        }
    }
    const int dmgR = radius + 2;
    MobManager::damageArea(cx, cy, cz, dmgR, 16);
    const int pdx = fx::floorToInt(player.x) - cx;
    const int pdy = fx::floorToInt(player.y) - cy;
    const int pdz = fx::floorToInt(player.z) - cz;
    const int pd2 = pdx * pdx + pdy * pdy + pdz * pdz;
    if (pd2 <= dmgR * dmgR) {
        const int dmg = 14 - (14 * pd2) / (dmgR * dmgR + 1);
        if (dmg > 0) player.applyDamage(dmg, false, inv, fromBoomer ? DEATH_BOOMER : DEATH_EXPLOSION);
    }
}

void World::tickTnt(Player& player, Inventory* inv) {
    for (int i = 0; i < MAX_PRIMED_TNT; i++) {
        PrimedTnt& t = s_tnt[i];
        if (!t.active) continue;
        t.vy -= 260;
        if (t.vy < -2400) t.vy = -2400;
        const fx::fx32 ny = t.y + t.vy;
        const int gx = fx::floorToInt(t.x);
        const int gz = fx::floorToInt(t.z);
        if (!Blocks::isSolid(getBlock(gx, fx::floorToInt(ny), gz))) {
            t.y = ny;
        } else {
            if (t.vy < 0) t.y = fx::fromInt(fx::floorToInt(ny) + 1);
            t.vy = 0;
        }
        if (--t.fuse > 0) continue;

        t.active = false;
        explode(fx::floorToInt(t.x), fx::floorToInt(t.y), fx::floorToInt(t.z), 3, player, inv);
    }
}

void World::drawPrimedTnt() const {
    bool any = false;
    for (int i = 0; i < MAX_PRIMED_TNT; i++) if (s_tnt[i].active) { any = true; break; }
    if (!any) return;

    glBindTexture(0, Atlas::textureId());
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FOG | POLY_ID(34));
    for (int i = 0; i < MAX_PRIMED_TNT; i++) {
        const PrimedTnt& t = s_tnt[i];
        if (!t.active) continue;
        const bool flash = ((t.fuse >> 2) & 1) != 0;
        const u16 col = flash ? RGB15(31, 31, 31) : RGB15(28, 22, 22);
        const int uS = (Atlas::T_TNT_SIDE & 15) * 16, vS = (Atlas::T_TNT_SIDE >> 4) * 16;
        const int uT = (Atlas::T_TNT_TOP  & 15) * 16, vT = (Atlas::T_TNT_TOP  >> 4) * 16;
        const v16 s = (t.fuse < 8) ? (v16)(2200 + (8 - t.fuse) * 55) : (v16)2048;

        glPushMatrix();
        glTranslate3f32(t.x, t.y + 2048, t.z);
        if (flash) glBindTexture(0, 0);
        else       glBindTexture(0, Atlas::textureId());
        glColor(col);
        auto quad = [&](v16 ax, v16 ay, v16 az, v16 bx, v16 by, v16 bz,
                        v16 cx, v16 cy, v16 cz, v16 dx, v16 dy, v16 dz, int u0, int v0) {
            glBegin(GL_QUADS);
            glTexCoord2t16(inttot16(u0),      inttot16(v0 + 16)); glVertex3v16(ax, ay, az);
            glTexCoord2t16(inttot16(u0 + 16), inttot16(v0 + 16)); glVertex3v16(bx, by, bz);
            glTexCoord2t16(inttot16(u0 + 16), inttot16(v0));      glVertex3v16(cx, cy, cz);
            glTexCoord2t16(inttot16(u0),      inttot16(v0));      glVertex3v16(dx, dy, dz);
            glEnd();
        };
        quad(-s, s, s,   s, s, s,   s, s,-s,  -s, s,-s, uT, vT);
        quad(-s,-s, s,   s,-s, s,   s, s, s,  -s, s, s, uS, vS);
        quad( s,-s,-s,  -s,-s,-s,  -s, s,-s,   s, s,-s, uS, vS);
        quad( s,-s, s,   s,-s,-s,   s, s,-s,   s, s, s, uS, vS);
        quad(-s,-s,-s,  -s,-s, s,  -s, s, s,  -s, s,-s, uS, vS);
        glPopMatrix(1);
    }
}

int World::saveAllModified() {
    if (!m_pool || m_saveSlot < 0 || !WorldSave::isAvailable()) return 0;
    int saved = 0;
    for (int i = 0; i < POOL_SIZE; i++) {
        if (m_pool[i].active() && m_pool[i].generated() && m_pool[i].modified()) {
            if (WorldSave::saveChunk(m_saveSlot, m_pool[i], m_dimension)) {
                m_pool[i].setModified(false);
                saved++;
            }
        }
    }
    return saved;
}

void World::setViewRadius(int radius) {
    const int nr = fx::clamp(radius, 1, MAX_RADIUS);
    if (nr != m_radius) {
        m_radius = nr;
        m_allClean = false;
    }
}

void World::markAllChunksDirty() {
    m_allClean = false;
    if (!m_pool) return;
    for (int i = 0; i < POOL_SIZE; i++) {
        if (m_pool[i].generated()) {
            m_pool[i].markAllSectionsDirty();
        }
    }
}

void World::setWorldTime(uint32_t t) {
    m_worldTime = t % 24000u;
    const int sc = skyLightScale();
    if (sc != m_lastSkyScale) {
        m_lastSkyScale = sc;
        m_allClean = false;
        if (m_pool) {
            for (int i = 0; i < POOL_SIZE; i++) {
                if (m_pool[i].active() && m_pool[i].generated()) m_pool[i].markAllSectionsDirty();
            }
        }
    }
}

void World::tickTime() {
    m_worldTime = (m_worldTime + 1u) % 24000u;
    const int sc = skyLightScale();
    if (sc != m_lastSkyScale) {
        m_lastSkyScale = sc;
        m_allClean = false;
        if (m_pool) {
            for (int i = 0; i < POOL_SIZE; i++) {
                if (m_pool[i].active() && m_pool[i].generated()) m_pool[i].markAllSectionsDirty();
            }
        }
    }
}

int World::skyLightScale() const {
    if (m_dimension == 1) return 6;   // Nether dim crimson ambient
    const uint32_t t = m_worldTime;
    // Day: 1000..11500 -> 15; Sunset: 11500..13500 -> 15..4; Night: 13500..22500 -> 4; Dawn: 22500..1000 -> 4..15
    if (t >= 1000u && t <= 11500u) return 15;
    if (t > 11500u && t < 13500u)  return 15 - (int)(((t - 11500u) * 11u) / 2000u);
    if (t >= 13500u && t <= 22500u) return 4;
    const uint32_t dt = (t > 22500u) ? (t - 22500u) : (t + 1500u);   // 0..2500
    return 4 + (int)((dt * 11u) / 2500u);
}

void World::skyColor(u8& r, u8& g, u8& b) const {
    if (m_dimension == 1) { r = 10; g = 2; b = 2; return; }
    auto lerp5 = [](int a, int c, uint32_t num, uint32_t den) -> u8 {
        return (u8)(a + ((c - a) * (int)num) / (int)den);
    };
    const uint32_t t = m_worldTime;
    if (t >= 1000u && t <= 11500u) {
        r = 16; g = 23; b = 31;
    } else if (t > 11500u && t < 12500u) {
        // Golden sunset glow
        r = lerp5(16, 26, t - 11500u, 1000u);
        g = lerp5(23, 14, t - 11500u, 1000u);
        b = lerp5(31, 10, t - 11500u, 1000u);
    } else if (t >= 12500u && t < 13500u) {
        // Dusk to deep night
        r = lerp5(26, 2, t - 12500u, 1000u);
        g = lerp5(14, 3, t - 12500u, 1000u);
        b = lerp5(10, 7, t - 12500u, 1000u);
    } else if (t >= 13500u && t <= 22500u) {
        r = 2; g = 3; b = 7;
    } else if (t > 22500u && t < 23500u) {
        // Dawn rose
        r = lerp5(2, 24, t - 22500u, 1000u);
        g = lerp5(3, 15, t - 22500u, 1000u);
        b = lerp5(7, 13, t - 22500u, 1000u);
    } else {
        // Sunrise to bright day (23500..24000 & 0..1000 -> 1500 ticks)
        const uint32_t dt = (t >= 23500u) ? (t - 23500u) : (t + 500u);
        r = lerp5(24, 16, dt, 1500u);
        g = lerp5(15, 23, dt, 1500u);
        b = lerp5(13, 31, dt, 1500u);
    }
}

Chunk* World::allocChunkSlot(int cx, int cz, int centerCX, int centerCZ) {
    if (!m_pool) return nullptr;
    // Prefer unused/uninitialized slot first, otherwise evict farthest chunk from player
    int best = -1;
    int bestDist = -1;
    for (int i = 0; i < POOL_SIZE; i++) {
        if (!m_pool[i].generated()) { best = i; break; }
        const int dx = m_pool[i].cx() - centerCX;
        const int dz = m_pool[i].cz() - centerCZ;
        const int d2 = dx * dx + dz * dz;
        if (d2 > bestDist) { bestDist = d2; best = i; }
    }
    if (best < 0) return nullptr;
    if (m_pool[best].active()) {
        if (m_saveSlot >= 0 && m_pool[best].generated() && m_pool[best].modified()) {
            WorldSave::saveChunk(m_saveSlot, m_pool[best], m_dimension);
        }
        int8_t& oldEntry = m_grid[m_pool[best].cz() & 15][m_pool[best].cx() & 15];
        if (oldEntry == best) oldEntry = -1;
    }
    m_pool[best].reset(cx, cz);
    m_grid[cz & 15][cx & 15] = (int8_t)best;
    m_allClean = false;
    return &m_pool[best];
}

bool World::isEnclosedCave(fx::fx32 camX, fx::fx32 camY, fx::fx32 camZ) const {
    if (m_dimension != 0) return false;
    const int gx = fx::floorToInt(camX);
    const int gy = fx::floorToInt(camY);
    const int gz = fx::floorToInt(camZ);
    if (gy >= 45) return false;
    if (getSkyLight(gx, gy, gz) > 3) return false;
    // Confirm there is actual solid stone/dirt ceiling above (not just under a tree canopy!)
    for (int y = gy + 1; y < Chunk::H - 1 && y <= gy + 24; y++) {
        const uint8_t b = getBlock(gx, y, gz);
        if (Blocks::isOpaque(b) && b != BLK_LOG) return true;
    }
    return false;
}

void World::update(fx::fx32 playerX, fx::fx32 playerY, fx::fx32 playerZ, uint32_t budgetMs) {
    if (!m_pool) return;
    const int gx = fx::floorToInt(playerX);
    const int gy = fx::floorToInt(playerY);
    const int gz = fx::floorToInt(playerZ);
    const int pcx = gx >> 3;
    const int pcz = gz >> 3;
    const int camSec = fx::clamp(gy >> 3, 0, Chunk::SECTIONS - 1);
    const int eyeSky = getSkyLight(gx, gy, gz);
    // Start pre-meshing caves early when descending into cave mouths/mines (gy < 40 OR dim skylight < 45)!
    const bool underground = (m_dimension == 0 && (gy < 40 || (gy < 45 && eyeSky <= 8)));

    if (m_allClean && pcx == m_centerCX && pcz == m_centerCZ &&
        underground == m_wasUnderground && (!underground || camSec == m_centerSec)) {
        return;
    }
    m_allClean = false;

    const uint32_t t0 = Profiler::nowTicks();
    m_centerCX = pcx;
    m_centerCZ = pcz;
    m_centerSec = camSec;
    m_wasUnderground = underground;

    // When deep underground on 4 MB DS, free invisible outer-ring (r==4) display lists first so cave DLs NEVER run out of heap!
    if (underground && m_radius >= 4) {
        for (int i = 0; i < POOL_SIZE; i++) {
            Chunk& c = m_pool[i];
            if (!c.generated() || c.displayListBytes() == 0) continue;
            const int adx = fx::abs(c.cx() - pcx);
            const int adz = fx::abs(c.cz() - pcz);
            if (adx >= 4 || adz >= 4) {
                c.freeDisplayLists();
                c.markAllSectionsDirty();
            }
        }
    }

    // Ring-by-ring progressive streaming: generate AND mesh inner rings first, then expand smoothly up to Far (32b).
    // Underground: 2-pass cave streaming -> FIRST mesh eye band [camSec-1..camSec+1] for r=0..2 (fast on 67 MHz DS!),
    // THEN fill remaining cave sections [0..camSec+2] up to r=3!
    const int activeMaxR = underground ? fx::minVal(m_radius, 3) : m_radius;
    for (int r = 0; r <= activeMaxR; r++) {
        // Step A: Generate any missing chunks in ring r
        for (int dz = -r; dz <= r; dz++) {
            for (int dx = -r; dx <= r; dx++) {
                if (fx::abs(dx) != r && fx::abs(dz) != r) continue;
                const int cx = pcx + dx;
                const int cz = pcz + dz;
                Chunk* c = findChunk(cx, cz);
                if (!c) {
                    c = allocChunkSlot(cx, cz, pcx, pcz);
                    if (!c) return;
                }
                if (!c->generated()) {
                    const bool loaded = (m_saveSlot >= 0) && WorldSave::loadChunk(m_saveSlot, *c, m_dimension);
                    if (!loaded) {
                        WorldGen::generateChunk(*c, m_seed, m_size, m_type, m_dimension);
                    }
                    static const int NB[4][2] = { {1,0}, {-1,0}, {0,1}, {0,-1} };
                    for (int k = 0; k < 4; k++) {
                        Chunk* n = findChunk(cx + NB[k][0], cz + NB[k][1]);
                        if (n && n->generated()) {
                            if (m_dimension == 0 && !underground && r >= 3) n->markSurfaceSectionsDirty();
                            else                                            n->markAllSectionsDirty();
                        }
                    }
                    if (Profiler::elapsedMs(t0) >= budgetMs) return;
                }
            }
        }

        // Step B: Mesh dirty sections in ring r
        for (int dz = -r; dz <= r; dz++) {
            for (int dx = -r; dx <= r; dx++) {
                if (fx::abs(dx) != r && fx::abs(dz) != r) continue;
                Chunk* c = findChunk(pcx + dx, pcz + dz);
                if (!c || !c->generated()) continue;

                int minSec = 0;
                int maxSec = c->maxSec();
                int prefSec = fx::clamp(camSec, 0, maxSec);
                if (m_dimension == 0) {
                    if (underground) {
                        // Pass 1 underground: eye-level band [camSec-1..camSec+1] FIRST across r=0..2 so tunnel walls appear instantly!
                        if (r <= 2) {
                            minSec = fx::maxVal(0, camSec - 1);
                            maxSec = fx::minVal(c->maxSec(), camSec + 1);
                            prefSec = fx::clamp(camSec, minSec, maxSec);
                        } else {
                            continue;
                        }
                    } else {
                        // Above ground: finish eye-level walls/ground BEFORE upper roofs & deep underground stone!
                        minSec = fx::maxVal(0, c->minSurfSec() - 1);
                        prefSec = fx::clamp(camSec, minSec, maxSec);
                    }
                }
                while (c->hasDirtySection(minSec, maxSec)) {
                    c->rebuildNextDirtySection(*this, minSec, maxSec, prefSec);
                    if (Profiler::elapsedMs(t0) >= budgetMs) return;
                }
            }
        }
    }

    // Step B2 (underground): now fill remaining deeper/higher cave sections [0..camSec+2] across r=0..3!
    if (m_dimension == 0 && underground) {
        for (int r = 0; r <= activeMaxR; r++) {
            for (int dz = -r; dz <= r; dz++) {
                for (int dx = -r; dx <= r; dx++) {
                    if (fx::abs(dx) != r && fx::abs(dz) != r) continue;
                    Chunk* c = findChunk(pcx + dx, pcz + dz);
                    if (!c || !c->generated()) continue;
                    const int maxS = fx::minVal(c->maxSec(), camSec + 2);
                    const int prefS = fx::clamp(camSec, 0, maxS);
                    while (c->hasDirtySection(0, maxS)) {
                        c->rebuildNextDirtySection(*this, 0, maxS, prefS);
                        if (Profiler::elapsedMs(t0) >= budgetMs) return;
                    }
                }
            }
        }
    }

    // Step C (above ground): after ALL visible surface & seabed rings are 100% meshed, fill deep cave sections for r<=2!
    if (m_dimension == 0 && !underground) {
        const int caveR = (m_radius < 2) ? m_radius : 2;
        for (int r = 0; r <= caveR; r++) {
            for (int dz = -r; dz <= r; dz++) {
                for (int dx = -r; dx <= r; dx++) {
                    if (fx::abs(dx) != r && fx::abs(dz) != r) continue;
                    Chunk* c = findChunk(pcx + dx, pcz + dz);
                    if (!c || !c->generated()) continue;
                    const int maxDeep = c->minSurfSec() - 2;
                    if (maxDeep < 0) continue;
                    while (c->hasDirtySection(0, maxDeep)) {
                        c->rebuildNextDirtySection(*this, 0, maxDeep, maxDeep);
                        if (Profiler::elapsedMs(t0) >= budgetMs) return;
                    }
                }
            }
        }
    }
    m_allClean = true;
}

int World::loadPercent() const {
    // Progress of the initial playable window (up to 5x5 = 16b radius) matching Step B's exact minSec -> smooth 0..100%!
    const int initR = (m_radius < 2) ? m_radius : 2;
    int score = 0, total = 0;
    for (int dz = -initR; dz <= initR; dz++) {
        for (int dx = -initR; dx <= initR; dx++) {
            total += 2;
            const Chunk* c = findChunk(m_centerCX + dx, m_centerCZ + dz);
            if (!c || !c->generated()) continue;
            const int minSec = (m_dimension == 0 && !m_wasUnderground)
                             ? fx::maxVal(0, c->minSurfSec() - 1) : 0;
            score += c->hasDirtySection(minSec) ? 1 : 2;
        }
    }
    return total > 0 ? (score * 100) / total : 100;
}

bool World::isInitialWindowReady() const {
    // Ready to reveal 3D the instant inner 5x5 surface/ground sections are meshed (rings 3..4 & deep caves stream behind fog!)
    const int initR = (m_radius < 2) ? m_radius : 2;
    for (int dz = -initR; dz <= initR; dz++) {
        for (int dx = -initR; dx <= initR; dx++) {
            const Chunk* c = findChunk(m_centerCX + dx, m_centerCZ + dz);
            if (!c || !c->generated()) return false;
            const int minSec = (m_dimension == 0 && !m_wasUnderground)
                             ? fx::maxVal(0, c->minSurfSec() - 1) : 0;
            if (c->hasDirtySection(minSec)) return false;
        }
    }
    return true;
}

uint8_t World::getBlock(int gx, int gy, int gz) const {
    if (gy < 0 || gy >= Chunk::H) return BLK_AIR;
    const Chunk* c = findChunk(gx >> 3, gz >> 3);
    if (!c || !c->generated()) return BLK_STONE;   // treat unloaded as solid to hide chunk edges
    return c->getBlock(gx & 7, gy, gz & 7);
}

uint8_t World::getMeta(int gx, int gy, int gz) const {
    if (gy < 0 || gy >= Chunk::H) return 0;
    const Chunk* c = findChunk(gx >> 3, gz >> 3);
    if (!c || !c->generated()) return 0;
    return c->getMeta(gx & 7, gy, gz & 7);
}

int World::getSkyLight(int gx, int gy, int gz) const {
    if (gy >= Chunk::H) return 15;
    if (gy < 0) return 0;
    const Chunk* c = findChunk(gx >> 3, gz >> 3);
    if (!c || !c->generated()) return 15;
    return c->getSkyLight(gx & 7, gy, gz & 7);
}

int World::getBlockLight(int gx, int gy, int gz) const {
    if (gy < 0 || gy >= Chunk::H) return 0;
    const Chunk* c = findChunk(gx >> 3, gz >> 3);
    if (!c || !c->generated()) return 0;
    return c->getBlockLight(gx & 7, gy, gz & 7);
}

void World::recomputeBlockLightAround(int gx, int gy, int gz) {
    if (!m_pool) return;
    // Small fixed static BFS queue (zero heap alloc): propagates torch/glowstone light across chunk borders
    static int16_t qx[768], qy[768], qz[768];
    static uint8_t ql[768];
    int head = 0, tail = 0;

    // 1. Clear block light in a 3x3 chunk neighborhood & seed all emitters inside it
    const int baseCX = gx >> 3, baseCZ = gz >> 3;
    const int minY = fx::maxVal(1, gy - 15);
    const int maxY = fx::minVal(Chunk::H - 2, gy + 15);

    for (int dz = -1; dz <= 1; dz++) {
        for (int dx = -1; dx <= 1; dx++) {
            Chunk* c = findChunk(baseCX + dx, baseCZ + dz);
            if (!c || !c->generated()) continue;
            const int cGX = c->cx() * Chunk::W;
            const int cGZ = c->cz() * Chunk::D;
            for (int y = minY; y <= maxY; y++) {
                for (int z = 0; z < Chunk::D; z++) {
                    for (int x = 0; x < Chunk::W; x++) {
                        const uint8_t id = c->getBlock(x, y, z);
                        uint8_t emit = 0;
                        if (Blocks::info(id).flags & BF_LIGHT) {
                            emit = (id == BLK_TORCH) ? 14 : 15;
                        }
                        c->setBlockLightRaw(x, y, z, emit);
                        if (emit > 1 && tail < 768) {
                            qx[tail] = (int16_t)(cGX + x);
                            qy[tail] = (int16_t)y;
                            qz[tail] = (int16_t)(cGZ + z);
                            ql[tail] = emit;
                            tail++;
                        }
                    }
                }
            }
            for (int sec = (minY >> 3); sec <= (maxY >> 3); sec++) c->markSectionDirty(sec);
        }
    }

    // 2. 6-connected BFS flood fill
    static const int DIRS[6][3] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
    while (head < tail) {
        const int x = qx[head], y = qy[head], z = qz[head];
        const uint8_t lv = ql[head];
        head++;
        if (lv <= 1) continue;
        const uint8_t nextLv = (uint8_t)(lv - 1);

        for (int d = 0; d < 6; d++) {
            const int nx = x + DIRS[d][0];
            const int ny = y + DIRS[d][1];
            const int nz = z + DIRS[d][2];
            if (ny < minY || ny > maxY) continue;
            Chunk* nc = findChunk(nx >> 3, nz >> 3);
            if (!nc || !nc->generated()) continue;
            const int lx = nx & 7, lz = nz & 7;
            const uint8_t nid = nc->getBlock(lx, ny, lz);
            if (Blocks::isOpaque(nid)) continue;
            if (nc->getBlockLight(lx, ny, lz) < nextLv) {
                nc->setBlockLightRaw(lx, ny, lz, nextLv);
                if (tail < 768) {
                    qx[tail] = (int16_t)nx;
                    qy[tail] = (int16_t)ny;
                    qz[tail] = (int16_t)nz;
                    ql[tail] = nextLv;
                    tail++;
                }
            }
        }
    }
}

bool World::setBlock(int gx, int gy, int gz, uint8_t id, uint8_t meta) {
    if (gy <= 0 || gy >= Chunk::H - 1) return false;
    if (!WorldGen::isInsideWorld(gx, gz, m_size)) return false;
    const int cx = gx >> 3, cz = gz >> 3;
    const int lx = gx & 7,  lz = gz & 7;
    Chunk* c = findChunk(cx, cz);
    if (!c || !c->generated()) return false;

    const uint8_t oldId = c->getBlock(lx, gy, lz);
    const bool hadLight = (Blocks::info(oldId).flags & BF_LIGHT) != 0;
    const bool hasLight = (Blocks::info(id).flags & BF_LIGHT) != 0;

    c->setBlockRaw(lx, gy, lz, id);
    c->setMetaRaw(lx, gy, lz, meta);
    c->setModified(true);
    c->recomputeHeightAndSky();

    if (oldId == BLK_CHEST || oldId == BLK_FURNACE) {
        if (id != oldId) BlockEntities::removeAt(gx, gy, gz);
    }
    if (hadLight || hasLight || c->getBlockLight(lx, gy, lz) > 0) {
        recomputeBlockLightAround(gx, gy, gz);
    }
    if (id != BLK_WATER) {
        queueLiquidAround(gx, gy, gz);
    }
    if (id == BLK_SAND) {
        pushSand(gx, gy, gz);
    } else if (id == BLK_AIR && gy + 1 < Chunk::H - 1 && getBlock(gx, gy + 1, gz) == BLK_SAND) {
        pushSand(gx, gy + 1, gz);
    }

    const int sec = gy >> 3;
    c->markSectionDirty(sec);
    if ((gy & 7) == 0 && sec > 0) c->markSectionDirty(sec - 1);
    if ((gy & 7) == 7 && sec + 1 < Chunk::SECTIONS) c->markSectionDirty(sec + 1);

    // Also mark adjacent chunk section dirty if editing on a chunk boundary
    if (lx == 0) { if (Chunk* n = findChunk(cx - 1, cz)) n->markSectionDirty(sec); }
    if (lx == 7) { if (Chunk* n = findChunk(cx + 1, cz)) n->markSectionDirty(sec); }
    if (lz == 0) { if (Chunk* n = findChunk(cx, cz - 1)) n->markSectionDirty(sec); }
    if (lz == 7) { if (Chunk* n = findChunk(cx, cz + 1)) n->markSectionDirty(sec); }
    m_allClean = false;
    return true;
}

bool World::tryIgnitePortal(int gx, int gy, int gz) {
    // Check standard 4x5 Obsidian frame (2x3 interior) standing on (gx, gy, gz) along X or Z axis
    for (int axis = 0; axis < 2; axis++) {
        const int dx = (axis == 0) ? 1 : 0;
        const int dz = (axis == 0) ? 0 : 1;
        // Try both horizontal alignments where (gx,gy,gz) is left or right bottom inner obsidian block
        for (int shift = 0; shift <= 1; shift++) {
            const int ox = gx - dx * shift;
            const int oz = gz - dz * shift;
            bool ok = true;
            // Bottom & top bars (2 inner obsidian blocks at y and y+4)
            for (int i = 0; i < 2; i++) {
                if (getBlock(ox + dx * i, gy,     oz + dz * i) != BLK_OBSIDIAN) ok = false;
                if (getBlock(ox + dx * i, gy + 4, oz + dz * i) != BLK_OBSIDIAN) ok = false;
            }
            // Left (-1) & right (+2) vertical obsidian pillars (y+1..y+3)
            for (int j = 1; j <= 3; j++) {
                if (getBlock(ox - dx,     gy + j, oz - dz)     != BLK_OBSIDIAN) ok = false;
                if (getBlock(ox + dx * 2, gy + j, oz + dz * 2) != BLK_OBSIDIAN) ok = false;
            }
            // Interior 2x3 must be air
            for (int j = 1; j <= 3 && ok; j++) {
                for (int i = 0; i < 2; i++) {
                    if (getBlock(ox + dx * i, gy + j, oz + dz * i) != BLK_AIR) ok = false;
                }
            }
            if (ok) {
                for (int j = 1; j <= 3; j++) {
                    for (int i = 0; i < 2; i++) {
                        setBlock(ox + dx * i, gy + j, oz + dz * i, BLK_PORTAL, 0);
                    }
                }
                return true;
            }
        }
    }
    return false;
}

void World::buildReturnPortal(int gx, int gy, int gz) {
    // Carve safe landing platform + complete 4x5 obsidian portal frame around (gx, gy, gz)
    for (int dz = -2; dz <= 2; dz++) {
        for (int dx = -2; dx <= 3; dx++) {
            setBlock(gx + dx, gy - 1, gz + dz, BLK_OBSIDIAN, 0);
            for (int dy = 0; dy <= 4; dy++) {
                setBlock(gx + dx, gy + dy, gz + dz, BLK_AIR, 0);
            }
        }
    }
    for (int x = -1; x <= 2; x++) {
        setBlock(gx + x, gy - 1, gz, BLK_OBSIDIAN, 0);
        setBlock(gx + x, gy + 3, gz, BLK_OBSIDIAN, 0);
    }
    for (int y = 0; y <= 2; y++) {
        setBlock(gx - 1, gy + y, gz, BLK_OBSIDIAN, 0);
        setBlock(gx + 2, gy + y, gz, BLK_OBSIDIAN, 0);
        setBlock(gx + 0, gy + y, gz, BLK_PORTAL, 0);
        setBlock(gx + 1, gy + y, gz, BLK_PORTAL, 0);
    }
    // Immediately rebuild the dirty portal chunks so the return platform & portal are 100% visible on frame 1!
    for (int dz = -1; dz <= 1; dz++) {
        for (int dx = -1; dx <= 1; dx++) {
            Chunk* c = findChunk((gx >> 3) + dx, (gz >> 3) + dz);
            if (!c || !c->generated()) continue;
            while (c->hasDirtySection(0)) c->rebuildNextDirtySection(*this, 0);
        }
    }
}

u16 World::sampleMapColor(int gx, int gz) const {
    const Chunk* c = findChunk(gx >> 3, gz >> 3);
    if (!c || !c->generated()) return 0;
    const int lx = gx & 7, lz = gz & 7;
    int top = c->columnTop(lx, lz);
    if (m_dimension == 1) {
        // Scan inside the Ember Realm cavern (below ceiling) to show lava lakes, netherrack ridges & portals!
        top = 44;
        while (top > 1 && c->getBlock(lx, top, lz) != BLK_AIR) top--;
        while (top > 1 && c->getBlock(lx, top, lz) == BLK_AIR) top--;
    }
    const uint8_t id = c->getBlock(lx, top, lz);
    u16 col = Blocks::info(id).mapColor;
    // Subtle height-based topographic shading (classic LCE map look)
    const int northTop = (m_dimension == 0 && lz > 0) ? c->columnTop(lx, lz - 1) : top;
    int r = col & 31, g = (col >> 5) & 31, b = (col >> 10) & 31;
    if (top > northTop) {
        r = fx::minVal(31, r + 3); g = fx::minVal(31, g + 3); b = fx::minVal(31, b + 3);
    } else if (top < northTop) {
        r = fx::maxVal(0, r - 3);  g = fx::maxVal(0, g - 3);  b = fx::maxVal(0, b - 3);
    }
    return (u16)(0x8000 | r | (g << 5) | (b << 10));
}

RayHit World::raycast(fx::fx32 eyeX, fx::fx32 eyeY, fx::fx32 eyeZ,
                      fx::fx32 dirX, fx::fx32 dirY, fx::fx32 dirZ,
                      int maxDistBlocks, bool hitLiquids) const {
    RayHit res = { false, 0, 0, 0, 0, 0, 0, BLK_AIR };
    // Fine fixed-point stepping (step = 1/16 block = 256 in Q12) up to maxDistBlocks
    const int steps = maxDistBlocks * 16;
    const fx::fx32 sx = dirX >> 4;
    const fx::fx32 sy = dirY >> 4;
    const fx::fx32 sz = dirZ >> 4;

    fx::fx32 px = eyeX, py = eyeY, pz = eyeZ;
    int prevBX = fx::floorToInt(px);
    int prevBY = fx::floorToInt(py);
    int prevBZ = fx::floorToInt(pz);

    for (int i = 0; i < steps; i++) {
        px += sx; py += sy; pz += sz;
        const int bx = fx::floorToInt(px);
        const int by = fx::floorToInt(py);
        const int bz = fx::floorToInt(pz);
        if (bx == prevBX && by == prevBY && bz == prevBZ) continue;
        const uint8_t b = getBlock(bx, by, bz);
        if (b != BLK_AIR && (hitLiquids || !Blocks::isLiquid(b))) {
            res.hit = true;
            res.bx = bx; res.by = by; res.bz = bz;
            res.px = prevBX; res.py = prevBY; res.pz = prevBZ;
            res.blockId = b;
            return res;
        }
        prevBX = bx; prevBY = by; prevBZ = bz;
    }
    return res;
}

void World::drawAll(fx::fx32 camX, fx::fx32 camY, fx::fx32 camZ, int yawBrads, int pitchBrads) const {
    if (!m_pool) return;
    const uint32_t frameId = ++m_drawFrameId;
    const int camGX  = fx::floorToInt(camX);
    const int camGY  = fx::floorToInt(camY);
    const int camGZ  = fx::floorToInt(camZ);
    const int pcx    = camGX >> 3;
    const int pcz    = camGZ >> 3;
    const int camSec = fx::clamp(camGY >> 3, 0, Chunk::SECTIONS - 1);

    // 2D horizontal basis vectors in Q12 for exact pitch-aware camera-to-chunk frustum culling (yaw 0 = -Z, +90 deg = +X)
    const int fwdX   = fx::sinBrads(yawBrads);
    const int fwdZ   = -fx::cosBrads(yawBrads);
    const int rightX = fx::cosBrads(yawBrads);
    const int rightZ = fx::sinBrads(yawBrads);
    const int absPitch = fx::abs(pitchBrads);
    const int behindPad = 7 + (absPitch >> 9);   // expands smoothly from 7b (level) to ~15b (looking straight down/up!)
    const int eyeSky = getSkyLight(camGX, camGY, camGZ);
    const bool openSkyAbove = (m_dimension == 0 && camGY >= 42 && eyeSky >= 12);
    const bool inCave       = isEnclosedCave(camX, camY, camZ);

    // Pitch-aware block-space frustum test: keeps full 3x3 ring inside enclosed caves OR when pitched steeply!
    // Culls strictly behind-camera chunks at level pitch above ground to save ~500 polygons/frame.
    auto inFrustum = [&](int dx, int dz, int& outSideBlk) -> bool {
        if (dx == 0 && dz == 0) { outSideBlk = 0; return true; }
        if ((inCave || absPitch > 2600) && fx::abs(dx) <= 1 && fx::abs(dz) <= 1) {
            outSideBlk = 0;
            return true;
        }
        const int cxBlk = (pcx + dx) * 8 + 4 - camGX;
        const int czBlk = (pcz + dz) * 8 + 4 - camGZ;
        const int fBlk  = (cxBlk * fwdX + czBlk * fwdZ) >> 12;
        if (fBlk < -behindPad) return false;
        const int sBlk  = fx::abs((cxBlk * rightX + czBlk * rightZ) >> 12);
        const int fPos  = (fBlk > 0) ? fBlk : 0;
        const int maxSide = fPos + (fPos >> 1) + 9;   // 1.5*fPos + 9 blocks (> 94 deg sprint FOV + chunk diagonal)
        if (sBlk > maxSide) return false;
        outSideBlk = sBlk;
        return true;
    };

    // Collect all visible chunks ordered near-to-far (and center-of-view first within each ring!)
    // Cached in s_vis[] so World::drawWater() can render translucent water AFTER opaque mobs/drops/items!
    int visCount = 0;

    for (int r = 0; r <= m_radius; r++) {
        const int ringStart = visCount;
        for (int dz = -r; dz <= r; dz++) {
            for (int dx = -r; dx <= r; dx++) {
                if (fx::abs(dx) != r && fx::abs(dz) != r) continue;
                int sBlk = 0;
                if (!inFrustum(dx, dz, sBlk)) continue;
                const Chunk* c = findChunk(pcx + dx, pcz + dz);
                if (!c || !c->generated()) continue;
                if (!c->hasOpaque() && !c->hasSeabed() && !c->hasWater()) continue;

                // Open sky: skip deeply buried sealed caves (>16b below lowest solid surface) across ALL rings so
                // hills/cliffs never starve of polygons! Underground in a cave: skip invisible surface trees above roof!
                const int minSec = openSkyAbove ? fx::maxVal(0, c->minSurfSec() - 2) : 0;
                const int maxSec = inCave ? fx::minVal(c->maxSec(), camSec + 2) : c->maxSec();
                if (visCount < 81) {
                    s_vis[visCount++] = { c, (uint8_t)minSec, (uint8_t)maxSec, (int16_t)sBlk };
                }
            }
        }
        // Small insertion sort within ring r so chunks directly under crosshair (smallest sideKey) ALWAYS draw first!
        for (int i = ringStart + 1; i < visCount; i++) {
            const VisChunk key = s_vis[i];
            int j = i - 1;
            while (j >= ringStart && s_vis[j].sideKey > key.sideKey) {
                s_vis[j + 1] = s_vis[j];
                j--;
            }
            s_vis[j + 1] = key;
        }
    }
    s_visCount = visCount;

    glBindTexture(0, Atlas::textureId());

    // Hardware Nintendo DS GX limit is 6,144 vertices (= 1,536 independent quads)!
    // Inside a cave: NEVER reserve polygons for invisible surface ocean/seabed (+206 extra quads for cave walls!).
    bool anySeabed = false, anyWater = false;
    if (!inCave) {
        for (int i = 0; i < visCount; i++) {
            if (s_vis[i].c->hasSeabed()) anySeabed = true;
            if (s_vis[i].c->hasWater())  anyWater  = true;
        }
    } else {
        for (int i = 0; i < visCount; i++) {
            if (s_vis[i].c->hasWater()) { anyWater = true; break; }
        }
    }
    const int seabedReserve = (!inCave && anySeabed) ? 140 : 0;
    const int waterReserve  = anyWater ? (inCave ? 24 : 90) : 0;
    int opaqueBudget = 1440 - seabedReserve - waterReserve;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FOG | POLY_ID(0));

    if (inCave) {
        // 3-Tier Cave Rendering:
        //   Tier 1: Exact eye-level section (camSec) across ALL visible chunks FIRST (zero missing tunnel walls!)
        //   Tier 2: Immediate floor & ceiling (camSec-1, camSec+1) across visible chunks NEXT
        //   Tier 3: Remaining cave sections (skipFloatingRoofs = false so ceilings NEVER get dropped!)
        const uint16_t eyeBit = (uint16_t)(1u << camSec);
        for (int i = 0; i < visCount && opaqueBudget > 0; i++) {
            if (!s_vis[i].c->hasOpaque()) continue;
            if (camSec >= (int)s_vis[i].minSec && camSec <= (int)s_vis[i].maxSec) {
                s_vis[i].c->drawOpaque(opaqueBudget, camSec, camSec, camSec, frameId, 0, false);
            }
        }
        const int bandLo = fx::maxVal(0, camSec - 1);
        const int bandHi = fx::minVal(Chunk::SECTIONS - 1, camSec + 1);
        const uint16_t bandMask = (uint16_t)(((1u << (bandHi - bandLo + 1)) - 1u) << bandLo);
        for (int i = 0; i < visCount && opaqueBudget > 0; i++) {
            if (!s_vis[i].c->hasOpaque()) continue;
            const int lo = fx::maxVal((int)s_vis[i].minSec, bandLo);
            const int hi = fx::minVal((int)s_vis[i].maxSec, bandHi);
            if (lo <= hi) {
                s_vis[i].c->drawOpaque(opaqueBudget, camSec, lo, hi, frameId, eyeBit, false);
            }
        }
        for (int i = 0; i < visCount && opaqueBudget > 0; i++) {
            if (!s_vis[i].c->hasOpaque()) continue;
            s_vis[i].c->drawOpaque(opaqueBudget, camSec, s_vis[i].minSec, s_vis[i].maxSec, frameId, bandMask, false);
        }
    } else {
        // Pass 1A: Eye-level vertical band [camSec-1 .. camSec+1] across ALL visible chunks FIRST!
        // Guarantees terrain, walls, hills, and cave mouths directly in front of the player NEVER drop or float!
        const int bandLo = fx::maxVal(0, camSec - 1);
        const int bandHi = fx::minVal(Chunk::SECTIONS - 1, camSec + 1);
        const uint16_t bandMask = (uint16_t)(((1u << (bandHi - bandLo + 1)) - 1u) << bandLo);
        for (int i = 0; i < visCount && opaqueBudget > 0; i++) {
            if (!s_vis[i].c->hasOpaque()) continue;
            const int lo = fx::maxVal((int)s_vis[i].minSec, bandLo);
            const int hi = fx::minVal((int)s_vis[i].maxSec, bandHi);
            if (lo <= hi) {
                s_vis[i].c->drawOpaque(opaqueBudget, camSec, lo, hi, frameId, 0, true);
            }
        }

        // Pass 1B: Remaining vertical sections (tall treetops, deep cliffs, cave ceilings/floors) with remaining budget!
        for (int i = 0; i < visCount && opaqueBudget > 0; i++) {
            if (!s_vis[i].c->hasOpaque()) continue;
            s_vis[i].c->drawOpaque(opaqueBudget, camSec, s_vis[i].minSec, s_vis[i].maxSec, frameId, bandMask, true);
        }
    }

    // Pass 1C: Dedicated opaque greedy-meshed ocean floor (skipped when deep inside enclosed cave!)
    int seabedBudget = inCave ? 0 : (seabedReserve + opaqueBudget);
    bool seabedBound = false;
    for (int i = 0; i < visCount && seabedBudget > 0; i++) {
        if (!s_vis[i].c->hasSeabed()) continue;
        if (!seabedBound) {
            glBindTexture(0, Atlas::sandTextureId());
            glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FOG | POLY_RENDER_FAR_POLYS | POLY_ID(0));
            seabedBound = true;
        }
        s_vis[i].c->drawSeabed(seabedBudget, frameId);
    }

    // Pass 1D: 4-quad hollow outer deep-ocean floor skirt beyond the loaded chunk window (Y=34.95).
    // POLY_RENDER_FAR_POLYS ensures DS hardware clips instead of dropping strips extending past farP!
    if (m_dimension == 0 && openSkyAbove && seabedBound) {
        const int innerB = m_radius * 8 - 4;   // overlaps loaded edge cleanly so zero gap
        const int outerB = innerB + 28;        // extends past far horizon under outer water
        const int skySc = skyLightScale();
        // Match exact deep underwater sand brightness at Y=34 (skyLight=2 under 8 blocks of water)
        const int effSky = (2 * skySc) / 15;
        const int lv = 5 + ((effSky * 26) / 15);
        const int sr = fx::clamp((24 * lv) / 31, 2, 31);
        const int sg = fx::clamp((23 * lv) / 31, 2, 31);
        const int sb = fx::clamp((17 * lv) / 31, 2, 31);

        glBindTexture(0, 0);
        glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FOG | POLY_RENDER_FAR_POLYS | POLY_ID(0));
        glColor(RGB15(sr, sg, sb));

        // Draw 4 strips in local coords scaled 8x so half-extents up to 63 blocks fit safely inside signed v16 [-32768..32767]!
        auto emitStrip = [&](int cxB, int czB, int hxB, int hzB) {
            glPushMatrix();
            glTranslate3f32(fx::fromInt(cxB), fx::fromInt(34) + 3900, fx::fromInt(czB));
            glScalef32(fx::fromInt(8), fx::ONE, fx::fromInt(8));
            const v16 sx = (v16)(hxB << 9);
            const v16 sz = (v16)(hzB << 9);
            glBegin(GL_QUADS);
            glVertex3v16(-sx, 0,  sz);
            glVertex3v16( sx, 0,  sz);
            glVertex3v16( sx, 0, -sz);
            glVertex3v16(-sx, 0, -sz);
            glEnd();
            glPopMatrix(1);
        };
        const int baseX = pcx * 8 + 4;
        const int baseZ = pcz * 8 + 4;
        const int bandHalf = (outerB - innerB) >> 1;
        const int midOff   = innerB + bandHalf;
        // North (-Z) & South (+Z) full-width outer strips
        emitStrip(baseX, baseZ - midOff, outerB, bandHalf);
        emitStrip(baseX, baseZ + midOff, outerB, bandHalf);
        // West (-X) & East (+X) side strips filling between North & South
        emitStrip(baseX - midOff, baseZ, bandHalf, innerB);
        emitStrip(baseX + midOff, baseZ, bandHalf, innerB);
    }
}

void World::drawWater(fx::fx32 camY) const {
    if (!m_pool || s_visCount <= 0) return;
    const int camSec = fx::clamp(fx::floorToInt(camY) >> 3, 0, Chunk::SECTIONS - 1);

    // Pass 2: Translucent greedy-meshed water with POLY_TRANS_SET_DEPTH!
    // Updating hardware depth on water prevents DS post-process fog from reading the deep seabed's depth
    // (which previously falsely fogged near water to flat sky-blue!) and fades the ocean seamlessly into horizon mist!
    int waterBudget = 90;
    bool waterBound = false;
    for (int i = 0; i < s_visCount && waterBudget > 0; i++) {
        if (!s_vis[i].c->hasWater()) continue;
        if (!waterBound) {
            glBindTexture(0, Atlas::waterTextureId());
            glPolyFmt(POLY_ALPHA(22) | POLY_CULL_NONE | POLY_FOG | POLY_TRANS_SET_DEPTH | POLY_RENDER_FAR_POLYS | POLY_ID(20));
            waterBound = true;
        }
        s_vis[i].c->drawWater(waterBudget, camSec, s_vis[i].minSec, s_vis[i].maxSec);
    }
}

uint32_t World::totalDisplayListKB() const {
    if (!m_pool) return 0;
    uint32_t total = 0;
    for (int i = 0; i < POOL_SIZE; i++) total += m_pool[i].displayListBytes();
    return total >> 10;
}

int World::loadedChunkCount() const {
    if (!m_pool) return 0;
    int n = 0;
    for (int i = 0; i < POOL_SIZE; i++) if (m_pool[i].generated()) n++;
    return n;
}
