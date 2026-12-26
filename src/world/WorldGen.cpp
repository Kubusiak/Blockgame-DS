#include "world/WorldGen.h"
#include "world/World.h"
#include "world/Chunk.h"
#include "world/Block.h"
#include "world/BlockEntities.h"
#include "core/Rng.h"

namespace {
    // Smooth integer 2D value noise in Q8 [0..256] on a power-of-two lattice step (shift = log2(step))
    int valueNoise2D(int x, int z, int shift, uint32_t seed) {
        const int gx = x >> shift;
        const int gz = z >> shift;
        const int mask = (1 << shift) - 1;
        const int fx = ((x & mask) << 8) >> shift;   // 0..255
        const int fz = ((z & mask) << 8) >> shift;
        // Smoothstep: t*t*(3 - 2*t) in Q8
        const int sx = (fx * fx * (768 - 2 * fx)) >> 16;
        const int sz = (fz * fz * (768 - 2 * fz)) >> 16;

        const int v00 = (int)(Rng::hash2D(gx,     gz,     seed) & 0xFFu);
        const int v10 = (int)(Rng::hash2D(gx + 1, gz,     seed) & 0xFFu);
        const int v01 = (int)(Rng::hash2D(gx,     gz + 1, seed) & 0xFFu);
        const int v11 = (int)(Rng::hash2D(gx + 1, gz + 1, seed) & 0xFFu);

        const int a = v00 + (((v10 - v00) * sx) >> 8);
        const int b = v01 + (((v11 - v01) * sx) >> 8);
        return a + (((b - a) * sz) >> 8);
    }

    // Fast integer 3D value noise in Q8 [0..255] for underground caves & Nether caverns
    int valueNoise3D(int x, int y, int z, int shift, uint32_t seed) {
        const int gx = x >> shift, gy = y >> shift, gz = z >> shift;
        const int mask = (1 << shift) - 1;
        const int fx = ((x & mask) << 8) >> shift;
        const int fy = ((y & mask) << 8) >> shift;
        const int fz = ((z & mask) << 8) >> shift;

        auto h = [&](int ix, int iy, int iz) -> int {
            return (int)(Rng::hash3D(ix, iy, iz, seed) & 0xFFu);
        };
        const int c000 = h(gx, gy, gz),     c100 = h(gx + 1, gy, gz);
        const int c010 = h(gx, gy + 1, gz), c110 = h(gx + 1, gy + 1, gz);
        const int c001 = h(gx, gy, gz + 1), c101 = h(gx + 1, gy, gz + 1);
        const int c011 = h(gx, gy + 1, gz + 1), c111 = h(gx + 1, gy + 1, gz + 1);

        const int x00 = c000 + (((c100 - c000) * fx) >> 8);
        const int x10 = c010 + (((c110 - c010) * fx) >> 8);
        const int x01 = c001 + (((c101 - c001) * fx) >> 8);
        const int x11 = c011 + (((c111 - c011) * fx) >> 8);
        const int y0  = x00  + (((x10 - x00) * fy) >> 8);
        const int y1  = x01  + (((x11 - x01) * fy) >> 8);
        return y0 + (((y1 - y0) * fz) >> 8);
    }

    int columnHeight(int gx, int gz, uint32_t seed, WorldSize size, WorldType type) {
        if (type == WT_SUPERFLAT) return 44;

        // 3-octave integer fBm terrain (64, 32, 16 block scales)
        const int n0 = valueNoise2D(gx, gz, 6, seed ^ 0x1A2B3C4Du) - 128;   // -128..127
        const int n1 = valueNoise2D(gx, gz, 5, seed ^ 0x5E6F7A8Bu) - 128;
        const int n2 = valueNoise2D(gx, gz, 4, seed ^ 0x9C0D1E2Fu) - 128;
        int h = WorldGen::SEA_LEVEL + 4 + ((n0 * 14 + n1 * 7 + n2 * 3) >> 7);

        // Classic LCE bounded world gently slopes into an ocean ring at the world edge!
        const int lim = WorldGen::worldHalfLimitBlocks(size);
        if (lim > 0) {
            const int ax = gx < 0 ? -gx : gx;
            const int az = gz < 0 ? -gz : gz;
            const int edge = ax > az ? ax : az;
            const int margin = lim - edge;
            if (margin < 16) {
                if (margin <= 0) return WorldGen::SEA_LEVEL - 8;
                const int oceanH = WorldGen::SEA_LEVEL - 8;
                h = oceanH + ((h - oceanH) * margin) / 16;
            }
        }

        if (h < 12) h = 12;
        if (h > 96) h = 96;
        return h;
    }

    int columnTemp(int gx, int gz, uint32_t seed) {
        return valueNoise2D(gx + 1000, gz - 1000, 7, seed ^ 0x77119933u);   // 0..255 (low = cold, high = desert)
    }

    // Cached deterministic Overworld structure sites per (seed, size, type) -> O(1) lookup, 64 bytes RAM!
    uint32_t      s_structSeed  = 0xFFFFFFFFu;
    WorldSize     s_structSize  = WS_CLASSIC_128;
    WorldType     s_structType  = WT_DEFAULT;
    StructureSite s_sites[WorldGen::MAX_STRUCTURES];
    int           s_siteCount   = 0;

    inline int floorDiv64(int v) {
        return (v >= 0) ? (v >> 6) : -(((-v) + 63) >> 6);
    }

    // Seed-driven deterministic 64x64-region structure placement for Superflat worlds!
    // Works seamlessly across Classic (128x128), Medium (256x256), AND truly Infinite Superflat worlds (O(1), 0 B RAM).
    bool superflatRegionSite(int rx, int rz, uint32_t seed, WorldSize size, StructureSite& out) {
        const uint32_t h1 = Rng::hash2D(rx, rz, seed ^ 0x53555046u);
        const uint32_t h2 = Rng::hash2D(rx * 31 + 7, rz * 17 - 13, seed ^ 0x2F8A1C6Du);

        // ~72% of 64x64 regions spawn a landmark (Villages most common, just like classic Superflat!)
        if ((h1 % 100u) >= 72u) return false;

        StructureKind kind = STRUCT_VILLAGE;
        int16_t rad = 11;
        const uint32_t tr = (h1 >> 8) % 20u;
        if (tr < 9u)       { kind = STRUCT_VILLAGE;       rad = 11; }   // 45% Village
        else if (tr < 13u) { kind = STRUCT_WATCHTOWER;    rad = 4;  }   // 20% Watchtower
        else if (tr < 17u) { kind = STRUCT_SHRINE;        rad = 4;  }   // 20% Ancient Shrine
        else               { kind = STRUCT_RUINED_PORTAL; rad = 3;  }   // 15% Ruined Portal

        // Safe 14-block margin inside 64x64 region -> structures from adjacent regions NEVER collide!
        int cx = rx * 64 + 14 + (int)(h2 % 36u);
        int cz = rz * 64 + 14 + (int)((h2 >> 10) % 36u);

        // Never place a structure right on top of player spawn (0, 45, 0)
        if (cx * cx + cz * cz < 18 * 18) {
            if (rx >= 0) cx = rx * 64 + 24 + (int)(h2 % 24u);
            else         cx = rx * 64 + 14 + (int)(h2 % 24u);
        }

        if (!WorldGen::isInsideWorld(cx - rad, cz - rad, size) ||
            !WorldGen::isInsideWorld(cx + rad, cz + rad, size)) {
            return false;
        }

        out = { kind, (int16_t)cx, 44, (int16_t)cz, rad };
        return true;
    }

    void ensureStructures(uint32_t seed, WorldSize size, WorldType type) {
        if (type == WT_SUPERFLAT) return;   // Superflat uses O(1) region-grid placement per seed!
        if (s_siteCount > 0 && s_structSeed == seed && s_structSize == size && s_structType == type) return;
        s_structSeed = seed;
        s_structSize = size;
        s_structType = type;
        s_siteCount  = 0;

        int spX = 0, spY = 46, spZ = 0;
        WorldGen::findSafeDrySpawn(seed, size, type, spX, spY, spZ);

        const int lim = WorldGen::worldHalfLimitBlocks(size);
        const int bound = (lim > 0) ? (lim - 14) : 80;

        auto farFromOthers = [&](int x, int z, int minGap) -> bool {
            const int dsx = x - spX, dsz = z - spZ;
            if (dsx * dsx + dsz * dsz < 14 * 14) return false;
            for (int i = 0; i < s_siteCount; i++) {
                const int dx = x - s_sites[i].cx;
                const int dz = z - s_sites[i].cz;
                if (dx * dx + dz * dz < minGap * minGap) return false;
            }
            return true;
        };

        auto placeInQuadrant = [&](StructureKind kind, int16_t rad, int qx, int qz, int minGap, int minH, int maxH) {
            if (s_siteCount >= WorldGen::MAX_STRUCTURES) return;
            int bestX = 0, bestZ = 0, bestH = 0, bestScore = 999999;
            // Scan candidate grid points in target quadrant (or full map fallback) for flattest dry terrain
            for (int pass = 0; pass < 2 && bestScore == 999999; pass++) {
                for (int r = 16; r <= bound; r += 6) {
                    for (int gz = -r; gz <= r; gz += 6) {
                        for (int gx = -r; gx <= r; gx += 6) {
                            if (gx != -r && gx != r && gz != -r && gz != r) continue;
                            if (gx < -bound || gx > bound || gz < -bound || gz > bound) continue;
                            if (pass == 0 && (gx * qx < 0 || gz * qz < 0)) continue;
                            if (!farFromOthers(gx, gz, pass == 0 ? minGap : 16)) continue;
                            const int h = columnHeight(gx, gz, seed, size, type);
                            if (h < minH || h > maxH) continue;
                            // Flatness score across 4 corners
                            const int h1 = columnHeight(gx - rad, gz, seed, size, type);
                            const int h2 = columnHeight(gx + rad, gz, seed, size, type);
                            const int h3 = columnHeight(gx, gz - rad, seed, size, type);
                            const int h4 = columnHeight(gx, gz + rad, seed, size, type);
                            auto ab = [](int v) { return v < 0 ? -v : v; };
                            const int slope = ab(h - h1) + ab(h - h2) + ab(h - h3) + ab(h - h4);
                            const int distPen = (r >> 2);
                            const int score = slope * 6 + distPen + (int)(Rng::hash2D(gx, gz, seed ^ (uint32_t)kind) & 7u);
                            if (score < bestScore) {
                                bestScore = score;
                                bestX = gx; bestZ = gz; bestH = h;
                            }
                        }
                    }
                }
            }
            if (bestScore < 999999) {
                s_sites[s_siteCount++] = { kind, (int16_t)bestX, (int16_t)bestH, (int16_t)bestZ, rad };
            }
        };

        // Deterministically rotate quadrants per seed so every world feels fresh & unique!
        const uint32_t rot = Rng::hash2D((int)(seed & 0xFFFFu), (int)(seed >> 16), 0x53545255u) & 3u;
        static const int8_t Q[4][2] = { {1, -1}, {-1, -1}, {-1, 1}, {1, 1} };
        placeInQuadrant(STRUCT_VILLAGE,       11, Q[(0 + rot) & 3][0], Q[(0 + rot) & 3][1], 24, WorldGen::SEA_LEVEL + 2, 58);
        placeInQuadrant(STRUCT_WATCHTOWER,     4, Q[(1 + rot) & 3][0], Q[(1 + rot) & 3][1], 22, WorldGen::SEA_LEVEL + 2, 64);
        placeInQuadrant(STRUCT_SHRINE,         4, Q[(2 + rot) & 3][0], Q[(2 + rot) & 3][1], 20, WorldGen::SEA_LEVEL + 1, 60);
        placeInQuadrant(STRUCT_RUINED_PORTAL,  3, Q[(3 + rot) & 3][0], Q[(3 + rot) & 3][1], 18, WorldGen::SEA_LEVEL + 1, 62);
    }

    // Stamps one cozy 6x6 timber cottage at local offset (ox..ox+5, oz..oz+5) relative to village center
    void stampCottageCol(Chunk& c, int lx, int lz, int bx, int bz, int baseY, int doorSide, int kind) {
        // Foundation fill down to solid ground + cobblestone floor at baseY
        for (int y = baseY - 1; y >= 32; y--) {
            if (Blocks::isSolid(c.getBlock(lx, y, lz))) break;
            c.setBlockRaw(lx, y, lz, BLK_COBBLE);
        }
        c.setBlockRaw(lx, baseY, lz, BLK_COBBLE);
        for (int y = baseY + 1; y <= baseY + 10; y++) {
            if (y < Chunk::H - 1) c.setBlockRaw(lx, y, lz, BLK_AIR);
        }

        const bool edgeX = (bx == 0 || bx == 5);
        const bool edgeZ = (bz == 0 || bz == 5);
        const bool corner = edgeX && edgeZ;
        const bool wall   = edgeX || edgeZ;

        // Walls (y = baseY+1 .. baseY+3)
        if (wall) {
            const bool isDoor = (doorSide == 0 && bz == 5 && bx == 2) ||
                                (doorSide == 1 && bz == 0 && bx == 2);
            const bool isWin  = !corner && !isDoor && ((bx == 2 || bx == 3) || (bz == 2 || bz == 3));
            for (int dy = 1; dy <= 3; dy++) {
                uint8_t blk = (kind == 1 && dy == 1) ? (uint8_t)BLK_COBBLE : (uint8_t)BLK_PLANKS;
                if (corner) blk = BLK_LOG;
                else if (isDoor && dy <= 2) blk = BLK_DOOR;
                else if (isWin && dy == 2)  blk = BLK_GLASS;
                c.setBlockRaw(lx, baseY + dy, lz, blk);
            }
        } else {
            // Interior furnishings!
            if (kind == 0) {
                if (bx == 1 && bz == 1) c.setBlockRaw(lx, baseY + 1, lz, BLK_CRAFTING_TABLE);
                if (bx == 4 && bz == 1) c.setBlockRaw(lx, baseY + 1, lz, BLK_CHEST);
                if (bx == 2 && bz == 1) c.setBlockRaw(lx, baseY + 2, lz, BLK_TORCH);
            } else if (kind == 1) {
                if (bx == 1 && bz == 1) c.setBlockRaw(lx, baseY + 1, lz, BLK_FURNACE);
                if (bx == 4 && bz == 1) c.setBlockRaw(lx, baseY + 1, lz, BLK_CHEST);
                if (bx == 3 && bz == 1) c.setBlockRaw(lx, baseY + 2, lz, BLK_TORCH);
            } else {
                if (bx == 1 && bz == 4) c.setBlockRaw(lx, baseY + 1, lz, BLK_BED);
                if (bx == 4 && bz == 4) c.setBlockRaw(lx, baseY + 1, lz, BLK_BOOKSHELF);
                if (bx == 2 && bz == 4) c.setBlockRaw(lx, baseY + 2, lz, BLK_TORCH);
            }
        }

        // Solid timber ceiling at baseY+4 + stepped pitched roof crown at baseY+5 (zero diagonal corner gaps!)
        c.setBlockRaw(lx, baseY + 4, lz, corner ? (uint8_t)BLK_LOG : (uint8_t)BLK_PLANKS);
        if (!wall) {
            c.setBlockRaw(lx, baseY + 5, lz, BLK_PLANKS);
        }
    }

    void stampStructureInChunk(Chunk& c, const StructureSite& s, uint32_t seed) {
        const int baseGX = c.cx() * Chunk::W;
        const int baseGZ = c.cz() * Chunk::D;
        if (baseGX + Chunk::W - 1 < s.cx - s.radius || baseGX > s.cx + s.radius ||
            baseGZ + Chunk::D - 1 < s.cz - s.radius || baseGZ > s.cz + s.radius) return;

        const int by = s.baseY;
        const uint32_t vRot = (s.kind == STRUCT_VILLAGE) ? (Rng::hash2D(s.cx, s.cz, seed ^ 0x76696C6Cu) & 3u) : 0u;
        for (int lz = 0; lz < Chunk::D; lz++) {
            const int gz = baseGZ + lz;
            const int dz = gz - s.cz;
            if (dz < -s.radius || dz > s.radius) continue;
            for (int lx = 0; lx < Chunk::W; lx++) {
                const int gx = baseGX + lx;
                const int dx = gx - s.cx;
                if (dx < -s.radius || dx > s.radius) continue;

                if (s.kind == STRUCT_VILLAGE) {
                        // Gentle terrain leveling pad ([-10..+10])
                        if (dx >= -10 && dx <= 10 && dz >= -10 && dz <= 10) {
                            for (int y = by - 1; y >= 32; y--) {
                                if (Blocks::isSolid(c.getBlock(lx, y, lz))) break;
                                c.setBlockRaw(lx, y, lz, BLK_DIRT);
                            }
                            c.setBlockRaw(lx, by, lz, BLK_GRASS);
                            for (int y = by + 1; y <= by + 12 && y < Chunk::H - 1; y++) {
                                c.setBlockRaw(lx, y, lz, BLK_AIR);
                            }
                        }

                        // Cobblestone cross paths & central plaza
                        const bool onPath  = (dx >= -10 && dx <= 10 && dz >= -1 && dz <= 1) ||
                                             (dz >= -10 && dz <= 10 && dx >= -1 && dx <= 1);
                        const bool onPlaza = (dx >= -3 && dx <= 3 && dz >= -3 && dz <= 3);
                        if (onPath || onPlaza) {
                            c.setBlockRaw(lx, by, lz, BLK_COBBLE);
                        }

                        // Central Village Well (-1..+1)
                        if (dx >= -1 && dx <= 1 && dz >= -1 && dz <= 1) {
                            if (dx == 0 && dz == 0) {
                                c.setBlockRaw(lx, by - 2, lz, BLK_COBBLE);
                                c.setBlockRaw(lx, by - 1, lz, BLK_WATER);
                                c.setBlockRaw(lx, by,     lz, BLK_WATER);
                                c.setBlockRaw(lx, by + 1, lz, BLK_WATER);
                            } else {
                                c.setBlockRaw(lx, by + 1, lz, BLK_COBBLE);
                                if ((dx == -1 || dx == 1) && (dz == -1 || dz == 1)) {
                                    c.setBlockRaw(lx, by + 2, lz, BLK_LOG);
                                    c.setBlockRaw(lx, by + 3, lz, BLK_LOG);
                                }
                            }
                            c.setBlockRaw(lx, by + 4, lz, BLK_PLANKS);
                        }
                        // Cozy Village Lamp Posts on plaza corners
                        if ((dx == -3 && dz == -3) || (dx == 3 && dz == 3)) {
                            c.setBlockRaw(lx, by + 1, lz, BLK_LOG);
                            c.setBlockRaw(lx, by + 2, lz, BLK_LOG);
                            c.setBlockRaw(lx, by + 3, lz, BLK_LOG);
                            c.setBlockRaw(lx, by + 4, lz, BLK_TORCH);
                        }

                        // 3 Timber Cottages + 1 Fenced Garden Plot (corner layout varied per village & seed!)
                        int slot = -1, bx = 0, bz = 0, doorSide = 0;
                        if (dx >= -9 && dx <= -4 && dz >= -9 && dz <= -4)      { slot = 0; bx = dx + 9; bz = dz + 9; doorSide = 0; }
                        else if (dx >= 4 && dx <= 9 && dz >= -9 && dz <= -4)   { slot = 1; bx = dx - 4; bz = dz + 9; doorSide = 0; }
                        else if (dx >= 4 && dx <= 9 && dz >= 4 && dz <= 9)     { slot = 2; bx = dx - 4; bz = dz - 4; doorSide = 1; }
                        else if (dx >= -9 && dx <= -4 && dz >= 4 && dz <= 9)   { slot = 3; bx = dx + 9; bz = dz - 4; doorSide = 1; }

                        if (slot >= 0) {
                            const int role = (slot + (int)vRot) & 3;
                            if (role < 3) {
                                stampCottageCol(c, lx, lz, bx, bz, by, doorSide, role);
                            } else {
                                const bool border = (bx == 0 || bx == 5 || bz == 0 || bz == 5);
                                const bool gateZ  = (doorSide == 0) ? (bz == 5) : (bz == 0);
                                if (border) {
                                    c.setBlockRaw(lx, by + 1, lz, (gateZ && bx == 2) ? (uint8_t)BLK_FENCE_GATE : (uint8_t)BLK_FENCE);
                                } else if (bx == 2 && bz >= 1 && bz <= 4) {
                                    c.setBlockRaw(lx, by, lz, BLK_WATER);
                                } else {
                                    c.setBlockRaw(lx, by, lz, BLK_DIRT);
                                    c.setBlockRaw(lx, by + 1, lz, ((bx + bz) & 1) ? (uint8_t)BLK_TALL_GRASS : (uint8_t)BLK_FLOWER_YELLOW);
                                }
                            }
                        }
                    } else if (s.kind == STRUCT_WATCHTOWER) {
                        // 7x7 Stone Brick & Cobblestone Watchtower (height 12)
                        for (int y = by - 1; y >= 32; y--) {
                            if (Blocks::isSolid(c.getBlock(lx, y, lz))) break;
                            c.setBlockRaw(lx, y, lz, BLK_COBBLE);
                        }
                        for (int y = by; y <= by + 14 && y < Chunk::H - 1; y++) c.setBlockRaw(lx, y, lz, BLK_AIR);
                        if (dx >= -2 && dx <= 2 && dz >= -2 && dz <= 2) {
                            c.setBlockRaw(lx, by, lz, BLK_COBBLE);
                            const bool wall = (dx == -2 || dx == 2 || dz == -2 || dz == 2);
                            const bool corn = (dx == -2 || dx == 2) && (dz == -2 || dz == 2);
                            for (int dy = 1; dy <= 9; dy++) {
                                if (wall) {
                                    const bool door = (dz == 2 && dx == 0 && dy <= 2);
                                    const bool slit = !corn && (dy == 3 || dy == 7) && (dx == 0 || dz == 0);
                                    if (door) c.setBlockRaw(lx, by + dy, lz, BLK_DOOR);
                                    else if (slit) c.setBlockRaw(lx, by + dy, lz, BLK_GLASS);
                                    else c.setBlockRaw(lx, by + dy, lz, corn ? (uint8_t)BLK_STONE_BRICKS : (uint8_t)BLK_COBBLE);
                                } else {
                                    if (dy == 5 && !(dx == 1 && dz == -1)) c.setBlockRaw(lx, by + dy, lz, BLK_PLANKS);
                                    if (dx == 1 && dz == -1) c.setBlockRaw(lx, by + dy, lz, BLK_LADDER);
                                }
                            }
                            if (dx == -1 && dz == -1) {
                                c.setBlockRaw(lx, by + 2, lz, BLK_TORCH);
                                c.setBlockRaw(lx, by + 6, lz, BLK_TORCH);
                            }
                        }
                        // Overhanging battlement roof deck (dx,dz in -3..3)
                        if (dx >= -3 && dx <= 3 && dz >= -3 && dz <= 3) {
                            c.setBlockRaw(lx, by + 10, lz, (dx == 1 && dz == -1) ? (uint8_t)BLK_LADDER : (uint8_t)BLK_PLANKS);
                            const bool rim = (dx == -3 || dx == 3 || dz == -3 || dz == 3);
                            const bool corn3 = (dx == -3 || dx == 3) && (dz == -3 || dz == 3);
                            if (rim && (((dx + dz) & 1) == 0 || corn3)) {
                                c.setBlockRaw(lx, by + 11, lz, BLK_STONE_BRICKS);
                                if (corn3) c.setBlockRaw(lx, by + 12, lz, BLK_TORCH);
                            }
                            if (dx == 0 && dz == 0) c.setBlockRaw(lx, by + 11, lz, BLK_CHEST);
                        }
                    } else if (s.kind == STRUCT_SHRINE) {
                        // 7x7 Ancient Stepped Sandstone Shrine with Gold Ore altar & Treasure Chest
                        for (int y = by - 1; y >= 32; y--) {
                            if (Blocks::isSolid(c.getBlock(lx, y, lz))) break;
                            c.setBlockRaw(lx, y, lz, BLK_SANDSTONE);
                        }
                        for (int y = by; y <= by + 9 && y < Chunk::H - 1; y++) c.setBlockRaw(lx, y, lz, BLK_AIR);
                        if (dx >= -3 && dx <= 3 && dz >= -3 && dz <= 3) c.setBlockRaw(lx, by, lz, BLK_SANDSTONE);
                        if (dx >= -2 && dx <= 2 && dz >= -2 && dz <= 2) {
                            c.setBlockRaw(lx, by + 1, lz, BLK_SANDSTONE);
                            const bool corn = (dx == -2 || dx == 2) && (dz == -2 || dz == 2);
                            if (corn) {
                                for (int dy = 2; dy <= 4; dy++) c.setBlockRaw(lx, by + dy, lz, BLK_SANDSTONE);
                            }
                            c.setBlockRaw(lx, by + 5, lz, BLK_SANDSTONE);
                            if (dx == 0 && dz == -1) c.setBlockRaw(lx, by + 2, lz, BLK_GOLD_ORE);
                            if (dx == 0 && dz == 0)  c.setBlockRaw(lx, by + 2, lz, BLK_CHEST);
                            if ((dx == -1 || dx == 1) && dz == -1) c.setBlockRaw(lx, by + 2, lz, BLK_TORCH);
                        }
                        if (dx >= -1 && dx <= 1 && dz >= -1 && dz <= 1) c.setBlockRaw(lx, by + 6, lz, BLK_SANDSTONE);
                        if (dx == 0 && dz == 0) c.setBlockRaw(lx, by + 7, lz, BLK_SANDSTONE);
                    } else if (s.kind == STRUCT_RUINED_PORTAL) {
                        // Weathered Ruined Ember Gateway (Netherrack base + partial Obsidian frame + Treasure Chest)
                        for (int y = by - 1; y >= 32; y--) {
                            if (Blocks::isSolid(c.getBlock(lx, y, lz))) break;
                            c.setBlockRaw(lx, y, lz, BLK_COBBLE);
                        }
                        for (int y = by + 1; y <= by + 7 && y < Chunk::H - 1; y++) c.setBlockRaw(lx, y, lz, BLK_AIR);
                        if (dx * dx + dz * dz <= 9) {
                            c.setBlockRaw(lx, by, lz, ((dx + dz) & 1) ? (uint8_t)BLK_NETHERRACK : (uint8_t)BLK_COBBLE);
                        }
                        // Partial 4x5 Obsidian frame along dz == 0 (dx in -1..2)
                        if (dz == 0 && dx >= -1 && dx <= 2) {
                            c.setBlockRaw(lx, by + 1, lz, BLK_OBSIDIAN);
                            if (dx == -1) {
                                c.setBlockRaw(lx, by + 2, lz, BLK_OBSIDIAN);
                                c.setBlockRaw(lx, by + 3, lz, BLK_OBSIDIAN);
                                c.setBlockRaw(lx, by + 4, lz, BLK_OBSIDIAN);
                                c.setBlockRaw(lx, by + 5, lz, BLK_OBSIDIAN);
                            } else if (dx == 2) {
                                c.setBlockRaw(lx, by + 2, lz, BLK_OBSIDIAN);
                                c.setBlockRaw(lx, by + 3, lz, BLK_OBSIDIAN);
                            } else if (dx == 0) {
                                c.setBlockRaw(lx, by + 5, lz, BLK_OBSIDIAN);
                            }
                        }
                        if (dx == -2 && dz == 1) c.setBlockRaw(lx, by + 1, lz, BLK_GOLD_ORE);
                        if (dx == 0  && dz == 2) c.setBlockRaw(lx, by + 1, lz, BLK_CHEST);
                        if (dx == 1  && dz == 1) c.setBlockRaw(lx, by + 1, lz, BLK_TORCH);
                    }
            }
        }
    }

    void applyStructuresToChunk(Chunk& c, uint32_t seed, WorldSize size, WorldType type) {
        if (type == WT_SUPERFLAT) {
            const int baseGX = c.cx() * Chunk::W;
            const int baseGZ = c.cz() * Chunk::D;
            const int rx0 = floorDiv64(baseGX - 12);
            const int rx1 = floorDiv64(baseGX + Chunk::W + 12);
            const int rz0 = floorDiv64(baseGZ - 12);
            const int rz1 = floorDiv64(baseGZ + Chunk::D + 12);
            for (int rz = rz0; rz <= rz1; rz++) {
                for (int rx = rx0; rx <= rx1; rx++) {
                    StructureSite site;
                    if (superflatRegionSite(rx, rz, seed, size, site)) {
                        stampStructureInChunk(c, site, seed);
                    }
                }
            }
            return;
        }
        ensureStructures(seed, size, type);
        for (int i = 0; i < s_siteCount; i++) {
            stampStructureInChunk(c, s_sites[i], seed);
        }
    }

    void placeOakTree(Chunk& c, int lx, int baseY, int lz, uint32_t h) {
        const int trunkH = 4 + (int)(h & 1u);
        if (baseY + trunkH + 2 >= Chunk::H) return;
        for (int y = 0; y < trunkH; y++) {
            c.setBlockRaw(lx, baseY + y, lz, BLK_LOG);
        }
        for (int dy = trunkH - 2; dy <= trunkH + 1; dy++) {
            const int r = (dy >= trunkH) ? 1 : 2;
            for (int dz = -r; dz <= r; dz++) {
                for (int dx = -r; dx <= r; dx++) {
                    if (dx == 0 && dz == 0 && dy < trunkH) continue;
                    if (r == 2 && (dx == -2 || dx == 2) && (dz == -2 || dz == 2) && ((h + (uint32_t)dy) & 1u)) continue;
                    const int tx = lx + dx, tz = lz + dz;
                    if (tx >= 0 && tx < Chunk::W && tz >= 0 && tz < Chunk::D) {
                        if (c.getBlock(tx, baseY + dy, tz) == BLK_AIR) {
                            c.setBlockRaw(tx, baseY + dy, tz, BLK_LEAVES);
                        }
                    }
                }
            }
        }
    }
}

int WorldGen::worldHalfLimitBlocks(WorldSize sz) {
    if (sz == WS_CLASSIC_128) return 64;
    if (sz == WS_MEDIUM_256)  return 128;
    return 0;
}

bool WorldGen::isInsideWorld(int gx, int gz, WorldSize sz) {
    const int lim = worldHalfLimitBlocks(sz);
    if (lim <= 0) return true;
    return gx >= -lim && gx < lim && gz >= -lim && gz < lim;
}

int WorldGen::getStructures(uint32_t seed, WorldSize size, WorldType type, StructureSite* outSites, int maxSites) {
    if (type == WT_SUPERFLAT) {
        int n = 0;
        for (int rz = -1; rz <= 0 && n < maxSites; rz++) {
            for (int rx = -1; rx <= 0 && n < maxSites; rx++) {
                StructureSite site;
                if (superflatRegionSite(rx, rz, seed, size, site)) outSites[n++] = site;
            }
        }
        return n;
    }
    ensureStructures(seed, size, type);
    const int n = (s_siteCount < maxSites) ? s_siteCount : maxSites;
    for (int i = 0; i < n; i++) outSites[i] = s_sites[i];
    return n;
}

StructureKind WorldGen::findStructureAt(int gx, int gz, uint32_t seed, WorldSize size, WorldType type, int extraPad, StructureSite* outSite) {
    if (type == WT_SUPERFLAT) {
        const int pad = 12 + extraPad;
        const int rx0 = floorDiv64(gx - pad);
        const int rx1 = floorDiv64(gx + pad);
        const int rz0 = floorDiv64(gz - pad);
        const int rz1 = floorDiv64(gz + pad);
        for (int rz = rz0; rz <= rz1; rz++) {
            for (int rx = rx0; rx <= rx1; rx++) {
                StructureSite s;
                if (!superflatRegionSite(rx, rz, seed, size, s)) continue;
                const int r = s.radius + extraPad;
                const int dx = gx - s.cx;
                const int dz = gz - s.cz;
                if (dx >= -r && dx <= r && dz >= -r && dz <= r) {
                    if (outSite) *outSite = s;
                    return s.kind;
                }
            }
        }
        return STRUCT_NONE;
    }
    ensureStructures(seed, size, type);
    for (int i = 0; i < s_siteCount; i++) {
        const int r = s_sites[i].radius + extraPad;
        const int dx = gx - s_sites[i].cx;
        const int dz = gz - s_sites[i].cz;
        if (dx >= -r && dx <= r && dz >= -r && dz <= r) {
            if (outSite) *outSite = s_sites[i];
            return s_sites[i].kind;
        }
    }
    return STRUCT_NONE;
}

void WorldGen::populateStructureChest(int bx, int by, int bz, uint32_t seed, WorldSize size, WorldType type, ChestEntity& chest) {
    (void)by;
    const StructureKind k = findStructureAt(bx, bz, seed, size, type, 1);
    if (k == STRUCT_NONE) return;
    auto put = [&](int slot, uint8_t id, uint8_t cnt) {
        if (slot >= 0 && slot < ChestEntity::SLOTS) {
            chest.items[slot] = { id, cnt, 0, 0 };
        }
    };
    if (k == STRUCT_VILLAGE) {
        put(0, ITM_BREAD, 4);
        put(1, ITM_APPLE, 3);
        put(2, ITM_IRON_INGOT, 3);
        put(3, ITM_WHEAT, 6);
        put(4, ITM_COAL, 6);
        put(5, BLK_TORCH, 8);
    } else if (k == STRUCT_WATCHTOWER) {
        put(0, ITM_BOW, 1);
        put(1, ITM_ARROW, 12);
        put(2, ITM_IRON_SWORD, 1);
        put(3, ITM_BREAD, 3);
        put(4, ITM_BONE, 4);
        put(5, BLK_TORCH, 6);
    } else if (k == STRUCT_SHRINE) {
        put(0, ITM_GOLD_INGOT, 4);
        put(1, ITM_DIAMOND, 2);
        put(2, ITM_IRON_INGOT, 4);
        put(3, ITM_BREAD, 4);
        put(4, BLK_TORCH, 6);
    } else if (k == STRUCT_RUINED_PORTAL) {
        put(0, BLK_OBSIDIAN, 5);
        put(1, ITM_FLINT_STEEL, 1);
        put(2, ITM_GOLD_INGOT, 2);
        put(3, ITM_IRON_PICKAXE, 1);
        put(4, ITM_PORK_COOKED, 3);
    }
}

int WorldGen::estimateSurfaceY(int gx, int gz, uint32_t seed, WorldSize size, WorldType type) {
    int h = columnHeight(gx, gz, seed, size, type);
    if (h < SEA_LEVEL) h = SEA_LEVEL;
    return h + 1;
}

void WorldGen::findSafeDrySpawn(uint32_t seed, WorldSize size, WorldType type, int& outX, int& outY, int& outZ) {
    if (type == WT_SUPERFLAT) {
        outX = 0; outY = 45; outZ = 0;
        return;
    }
    const int lim = worldHalfLimitBlocks(size);
    const int maxR = (lim > 0) ? (lim - 12) : 96;
    for (int r = 0; r <= maxR; r += 4) {
        for (int dz = -r; dz <= r; dz += 4) {
            for (int dx = -r; dx <= r; dx += 4) {
                if (dx != -r && dx != r && dz != -r && dz != r) continue;
                const int h = columnHeight(dx, dz, seed, size, type);
                if (h >= SEA_LEVEL + 2) {
                    outX = dx; outY = h + 1; outZ = dz;
                    return;
                }
            }
        }
    }
    outX = 0; outZ = 0; outY = estimateSurfaceY(0, 0, seed, size, type);
}

void WorldGen::spawnBonusChest(World& world, int sx, int sy, int sz) {
    const int cx = sx + 2;
    const int cz = sz;
    int cy = sy;
    while (cy > 4 && !Blocks::isSolid(world.getBlock(cx, cy - 1, cz))) cy--;
    while (cy < Chunk::H - 3 && Blocks::isSolid(world.getBlock(cx, cy, cz))) cy++;

    world.setBlock(cx, cy, cz, BLK_CHEST);
    ChestEntity* ch = BlockEntities::getOrCreateChest(cx, cy, cz);
    if (ch) {
        ch->items[0] = { ITM_WOOD_PICKAXE, 1, 0, 0 };
        ch->items[1] = { ITM_WOOD_AXE,     1, 0, 0 };
        ch->items[2] = { BLK_LOG,          6, 0, 0 };
        ch->items[3] = { BLK_PLANKS,       8, 0, 0 };
        ch->items[4] = { ITM_STICK,        6, 0, 0 };
        ch->items[5] = { ITM_BREAD,        3, 0, 0 };
        ch->items[6] = { ITM_APPLE,        3, 0, 0 };
        ch->items[7] = { BLK_TORCH,        4, 0, 0 };
    }
    static const int8_t TOFF[4][2] = { {1,0}, {-1,0}, {0,1}, {0,-1} };
    for (int i = 0; i < 4; i++) {
        const int tx = cx + TOFF[i][0], tz = cz + TOFF[i][1];
        if (world.getBlock(tx, cy, tz) == BLK_AIR && Blocks::isSolid(world.getBlock(tx, cy - 1, tz))) {
            world.setBlock(tx, cy, tz, BLK_TORCH);
        }
    }
}

void WorldGen::generateChunk(Chunk& c, uint32_t seed, WorldSize size, WorldType type, uint8_t dimension) {
    const int baseGX = c.cx() * Chunk::W;
    const int baseGZ = c.cz() * Chunk::D;

    // --- Dimension 1: Dramatic Volcanic Ember Realm (or console-style Flat Ember Realm in Superflat worlds!) ---
    if (dimension == 1) {
        if (type == WT_SUPERFLAT) {
            for (int lz = 0; lz < Chunk::D; lz++) {
                for (int lx = 0; lx < Chunk::W; lx++) {
                    c.setBlockRaw(lx, 0, lz, BLK_BEDROCK);
                    for (int y = 1; y <= 30; y++) c.setBlockRaw(lx, y, lz, BLK_NETHERRACK);
                    c.setBlockRaw(lx, 63, lz, BLK_BEDROCK);
                }
            }
            c.recomputeHeightAndSky();
            c.setGenerated(true);
            c.markAllSectionsDirty();
            return;
        }
        for (int lz = 0; lz < Chunk::D; lz++) {
            for (int lx = 0; lx < Chunk::W; lx++) {
                const int gx = baseGX + lx;
                const int gz = baseGZ + lz;
                c.setBlockRaw(lx, 0, lz, BLK_BEDROCK);
                c.setBlockRaw(lx, 63, lz, BLK_BEDROCK);

                // Smooth volcanic floor (~65% solid netherrack hills Y=25..38 + ~35% glowing lava lakes at Y=24)
                const int nFloor = valueNoise2D(gx, gz, 5, seed ^ 0x6E657431u) - 128;
                const int nDet   = valueNoise2D(gx, gz, 4, seed ^ 0x6E657434u) - 128;
                int floorH = 29 + ((nFloor * 11 + nDet * 4) >> 7);
                if (floorH < 19) floorH = 19;
                if (floorH > 40) floorH = 40;

                int ceilH = 55 + ((valueNoise2D(gx, gz, 5, seed ^ 0x6E657432u) - 128) >> 4);
                if (ceilH < 48) ceilH = 48;
                if (ceilH > 61) ceilH = 61;

                // Sparse dramatic stone/netherrack pillars using smooth 2D column noise (clean & poly-friendly on DS!)
                const int pNoise = valueNoise2D(gx, gz, 4, seed ^ 0x6E657433u);
                const bool pillar = (pNoise > 218) && (floorH >= 24);

                for (int y = 1; y < 63; y++) {
                    if (y <= floorH || y >= ceilH || pillar) {
                        c.setBlockRaw(lx, y, lz, BLK_NETHERRACK);
                    } else if (y <= 24) {
                        c.setBlockRaw(lx, y, lz, BLK_LAVA);
                    }
                }
                // Hanging Glowstone stalactites on Ember Realm ceiling for warm golden lighting!
                const uint32_t gh = Rng::hash2D(gx >> 1, gz >> 1, seed ^ 0x474C4F57u);
                if (!pillar && (gh & 0x1Fu) == 0 && ceilH > 44 && ceilH < 61) {
                    c.setBlockRaw(lx, ceilH - 1, lz, BLK_GLOWSTONE);
                    if ((gh & 0x20u) && ceilH > 46) c.setBlockRaw(lx, ceilH - 2, lz, BLK_GLOWSTONE);
                }
            }
        }
        applyStructuresToChunk(c, seed, size, type);
        c.recomputeHeightAndSky();
        c.setGenerated(true);
        c.markAllSectionsDirty();
        return;
    }

    if (type == WT_SUPERFLAT) {
        for (int lz = 0; lz < Chunk::D; lz++) {
            for (int lx = 0; lx < Chunk::W; lx++) {
                c.setBlockRaw(lx, 0, lz, BLK_BEDROCK);
                for (int y = 1; y <= 40; y++) c.setBlockRaw(lx, y, lz, BLK_STONE);
                c.setBlockRaw(lx, 41, lz, BLK_DIRT);
                c.setBlockRaw(lx, 42, lz, BLK_DIRT);
                c.setBlockRaw(lx, 43, lz, BLK_DIRT);
                c.setBlockRaw(lx, 44, lz, BLK_GRASS);
            }
        }
        applyStructuresToChunk(c, seed, size, type);
        c.recomputeHeightAndSky();
        c.setGenerated(true);
        c.markAllSectionsDirty();
        return;
    }

    int surfY[Chunk::W][Chunk::D];
    bool isGrass[Chunk::W][Chunk::D];
    int maxCaveY = 0;

    for (int lz = 0; lz < Chunk::D; lz++) {
        for (int lx = 0; lx < Chunk::W; lx++) {
            const int gx = baseGX + lx;
            const int gz = baseGZ + lz;
            const int h = columnHeight(gx, gz, seed, size, type);
            surfY[lx][lz] = h;
            isGrass[lx][lz] = false;
            if (h >= SEA_LEVEL && h - 5 > maxCaveY) maxCaveY = h - 5;
        }
    }

    // Evaluate 3D cave noise once per 2x2x2 super-voxel (4x4 horizontal grid -> 4x faster on 67 MHz ARM9!)
    uint8_t caveGrid[4][4][44];
    const int caveMaxIdx = (maxCaveY >= 5) ? (((maxCaveY < 92 ? maxCaveY : 92) - 5) >> 1) + 1 : 0;
    for (int cz2 = 0; cz2 < 4; cz2++) {
        const int gz2 = baseGZ + (cz2 << 1);
        for (int cx2 = 0; cx2 < 4; cx2++) {
            const int gx2 = baseGX + (cx2 << 1);
            for (int cy2 = 0; cy2 < caveMaxIdx; cy2++) {
                const int gy2 = 4 + (cy2 << 1);
                caveGrid[cz2][cx2][cy2] = (uint8_t)(valueNoise3D(gx2, gy2 << 1, gz2, 3, seed ^ 0x43415645u) > 196 ? 1 : 0);
            }
        }
    }

    for (int lz = 0; lz < Chunk::D; lz++) {
        for (int lx = 0; lx < Chunk::W; lx++) {
            const int gx = baseGX + lx;
            const int gz = baseGZ + lz;
            const int h = surfY[lx][lz];
            const int temp = columnTemp(gx, gz, seed);
            const bool desert = (temp > 188);
            const bool snowy  = (temp < 64) || (h >= 64);

            // Bedrock floor (y = 0..2)
            c.setBlockRaw(lx, 0, lz, BLK_BEDROCK);
            if ((Rng::hash2D(gx, gz, seed ^ 0x1111u) & 1u) != 0) c.setBlockRaw(lx, 1, lz, BLK_BEDROCK);

            // Underground stone + deterministic ores + cached 2x2x2 3D caves (y = 5 .. stoneTop - 2)
            const int stoneTop = h - 3;
            const uint8_t* caveCol = caveGrid[lz >> 1][lx >> 1];
            for (int y = 1; y <= stoneTop; y++) {
                if (c.getBlock(lx, y, lz) == BLK_BEDROCK) continue;
                if (y >= 5 && y <= stoneTop - 2 && h >= SEA_LEVEL && y < 92) {
                    if (caveCol[(y - 5) >> 1]) {
                        c.setBlockRaw(lx, y, lz, (y <= 8) ? BLK_LAVA : BLK_AIR);
                        continue;
                    }
                }
                uint8_t b = BLK_STONE;
                const uint32_t oh = Rng::hash3D(gx, y, gz, seed ^ 0x4F524553u);
                if (y <= 15 && (oh & 0x1FFu) == 0)      b = BLK_DIAMOND_ORE;
                else if (y <= 28 && (oh & 0xFFu) == 1)  b = BLK_GOLD_ORE;
                else if (y <= 54 && (oh & 0x7Fu) == 2)  b = BLK_IRON_ORE;
                else if ((oh & 0x3Fu) == 3)             b = BLK_COAL_ORE;
                c.setBlockRaw(lx, y, lz, b);
            }

            // Subsurface & top soil
            const bool beach = (h <= SEA_LEVEL + 1);
            for (int y = stoneTop + 1; y < h; y++) {
                if (y <= 0) continue;
                c.setBlockRaw(lx, y, lz, (desert || beach) ? (y == stoneTop + 1 ? BLK_SANDSTONE : BLK_SAND) : BLK_DIRT);
            }

            if (h < SEA_LEVEL) {
                // Natural 4x4 seabed clay deposits (instead of single-block noise -> clean look & 1-quad greedy sand ocean floors!)
                c.setBlockRaw(lx, h, lz, (h <= SEA_LEVEL - 4 && (Rng::hash2D(gx >> 2, gz >> 2, seed) & 15u) == 0) ? BLK_CLAY : BLK_SAND);
                for (int y = h + 1; y <= SEA_LEVEL; y++) c.setBlockRaw(lx, y, lz, BLK_WATER);
            } else if (desert || beach) {
                c.setBlockRaw(lx, h, lz, BLK_SAND);
            } else if (snowy) {
                c.setBlockRaw(lx, h, lz, BLK_SNOW);
            } else {
                c.setBlockRaw(lx, h, lz, BLK_GRASS);
                isGrass[lx][lz] = true;
            }
        }
    }

    // Place deterministic Oak Trees safely inside the chunk interior (lx,lz in 2..5) so canopies never clip chunk edges
    for (int t = 0; t < 2; t++) {
        const uint32_t th = Rng::hash2D(c.cx() * 3 + t, c.cz() * 5 - t, seed ^ 0x54524545u);
        if ((th % 5u) != 0) continue;
        const int lx = 2 + (int)((th >> 4) & 3u);
        const int lz = 2 + (int)((th >> 8) & 3u);
        if (isGrass[lx][lz]) {
            placeOakTree(c, lx, surfY[lx][lz] + 1, lz, th);
        }
    }

    // Scatter lush Tall Grass & Wildflowers on open grass blocks (keeps DL RAM & poly budget crisp at 30 FPS!)
    for (int lz = 0; lz < Chunk::D; lz++) {
        for (int lx = 0; lx < Chunk::W; lx++) {
            if (!isGrass[lx][lz]) continue;
            const int py = surfY[lx][lz] + 1;
            if (py >= Chunk::H - 2 || c.getBlock(lx, py, lz) != BLK_AIR) continue;
            const uint32_t fh = Rng::hash2D(baseGX + lx, baseGZ + lz, seed ^ 0x464C4F57u);
            const uint32_t m = fh & 63u;
            if (m < 4u)       c.setBlockRaw(lx, py, lz, BLK_TALL_GRASS);
            else if (m == 4u) c.setBlockRaw(lx, py, lz, BLK_FLOWER_YELLOW);
            else if (m == 5u) c.setBlockRaw(lx, py, lz, BLK_FLOWER_RED);
        }
    }

    applyStructuresToChunk(c, seed, size, type);
    c.recomputeHeightAndSky();
    c.setGenerated(true);
    c.markAllSectionsDirty();
}
