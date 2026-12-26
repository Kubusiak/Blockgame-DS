#include "world/MobManager.h"
#include "world/DropManager.h"
#include "world/ProjectileManager.h"
#include "world/World.h"
#include "world/WorldGen.h"
#include "world/Block.h"
#include "video/AtlasGen.h"
#include "player/Player.h"
#include "player/Inventory.h"
#include "core/Rng.h"
#include "audio/Sfx.h"
#include "ui/Achievements.h"
#include <stdio.h>

namespace {
    Mob      s_mobs[MobManager::MAX_MOBS];
    uint32_t s_spawnTick = 0;
    uint32_t s_rngState  = 0x2468ACE1u;

    uint32_t nextRand() {
        s_rngState ^= s_rngState << 13;
        s_rngState ^= s_rngState >> 17;
        s_rngState ^= s_rngState << 5;
        return s_rngState;
    }

    bool mobCollides(const World& w, fx::fx32 nx, fx::fx32 ny, fx::fx32 nz, bool tall) {
        constexpr fx::fx32 HALF = 1400;   // ~0.34 blocks
        const fx::fx32 height = tall ? 7100 : 3800;
        const int x0 = fx::floorToInt(nx - HALF), x1 = fx::floorToInt(nx + HALF);
        const int y0 = fx::floorToInt(ny),        y1 = fx::floorToInt(ny + height);
        const int z0 = fx::floorToInt(nz - HALF), z1 = fx::floorToInt(nz + HALF);
        for (int y = y0; y <= y1; y++) {
            for (int z = z0; z <= z1; z++) {
                for (int x = x0; x <= x1; x++) {
                    if (Blocks::isSolid(w.getBlock(x, y, z))) return true;
                }
            }
        }
        return false;
    }

    void drawTexQuad(v16 ax, v16 ay, v16 az, v16 bx, v16 by, v16 bz,
                     v16 cx, v16 cy, v16 cz, v16 dx, v16 dy, v16 dz,
                     int u0, int v0, int u1, int v1, u16 col) {
        glColor(col);
        glBegin(GL_QUADS);
        glTexCoord2t16(inttot16(u0), inttot16(v1)); glVertex3v16(ax, ay, az);
        glTexCoord2t16(inttot16(u1), inttot16(v1)); glVertex3v16(bx, by, bz);
        glTexCoord2t16(inttot16(u1), inttot16(v0)); glVertex3v16(cx, cy, cz);
        glTexCoord2t16(inttot16(u0), inttot16(v0)); glVertex3v16(dx, dy, dz);
        glEnd();
    }

    // Draws a textured voxel box using exact BlockCraftDS skin UV rectangles (front = -Z facing forward!)
    void drawUvBox(v16 x0, v16 y0, v16 z0, v16 x1, v16 y1, v16 z1,
                   int fU0, int fV0, int fU1, int fV1,
                   int sU0, int sV0, int sU1, int sV1,
                   int tU0, int tV0, int tU1, int tV1,
                   u16 cTop, u16 cFront, u16 cSide) {
        // Front (-Z)
        drawTexQuad(x1, y0, z0,  x0, y0, z0,  x0, y1, z0,  x1, y1, z0, fU0, fV0, fU1, fV1, cFront);
        // Back (+Z)
        drawTexQuad(x0, y0, z1,  x1, y0, z1,  x1, y1, z1,  x0, y1, z1, sU0, sV0, sU1, sV1, cSide);
        // Top (+Y)
        drawTexQuad(x0, y1, z1,  x1, y1, z1,  x1, y1, z0,  x0, y1, z0, tU0, tV0, tU1, tV1, cTop);
        // Bottom (-Y)
        drawTexQuad(x0, y0, z0,  x1, y0, z0,  x1, y0, z1,  x0, y0, z1, tU0, tV0, tU1, tV1, cSide);
        // Right (+X)
        drawTexQuad(x1, y0, z1,  x1, y0, z0,  x1, y1, z0,  x1, y1, z1, sU0, sV0, sU1, sV1, cSide);
        // Left (-X)
        drawTexQuad(x0, y0, z0,  x0, y0, z1,  x0, y1, z1,  x0, y1, z0, sU0, sV0, sU1, sV1, cSide);
    }

    struct SettlerOffer {
        const char* job;
        uint8_t     reqId;
        uint8_t     reqCnt;
        uint8_t     rewId;
        uint8_t     rewCnt;
        const char* wantText;
        const char* doneText;
    };

    static const SettlerOffer SETTLER_OFFERS[8] = {
        { "MINER",      ITM_COAL,       4, ITM_IRON_INGOT,  1, "Offer: 4 Coal -> 1 Iron",     "Traded 4 Coal -> 1 Iron!"     },
        { "BAKER",      ITM_WHEAT,      3, ITM_BREAD,       2, "Offer: 3 Wheat -> 2 Bread",   "Traded 3 Wheat -> 2 Bread!"   },
        { "FORESTER",   BLK_LOG,        5, BLK_TORCH,       6, "Offer: 5 Wood -> 6 Torches",  "Traded 5 Wood -> 6 Torches!"  },
        { "COOK",       BLK_COBBLE,     8, ITM_PORK_COOKED, 1, "Offer: 8 Cobble -> Meat",     "Traded 8 Cobble -> Meat!"     },
        { "FLETCHER",   BLK_PLANKS,     6, ITM_ARROW,       6, "Offer: 6 Planks -> 6 Arrows", "Traded 6 Planks -> 6 Arrows!" },
        { "JEWELER",    ITM_GOLD_INGOT, 1, ITM_DIAMOND,     1, "Offer: 1 Gold -> 1 Diamond",  "Traded 1 Gold -> 1 Diamond!"  },
        { "BLACKSMITH", ITM_IRON_INGOT, 2, ITM_IRON_PICKAXE, 1, "Offer: 2 Iron -> Iron Pick", "Traded 2 Iron -> Iron Pick!"  },
        { "SCOUT",      BLK_WOOL,       3, ITM_APPLE,       2, "Offer: 3 Wool -> 2 Apples",   "Traded 3 Wool -> 2 Apples!"   }
    };

    inline bool isTallMob(MobType t) {
        return t == MOB_ZOMBIE || t == MOB_PIGMAN || t == MOB_SKELETON || t == MOB_BOOMER ||
               t == MOB_SETTLER || t == MOB_SENTINEL;
    }

    int countMobType(MobType t) {
        int c = 0;
        for (int i = 0; i < MobManager::MAX_MOBS; i++) {
            if (s_mobs[i].active && s_mobs[i].type == t) c++;
        }
        return c;
    }

    uint8_t spawnMobDrop(const Mob& m) {
        uint8_t dropId = BLK_AIR;
        uint8_t dropCnt = 1;
        switch (m.type) {
            case MOB_PIG:
                Achievements::unlock(ACH_PORK_CHOP);
                dropId = ITM_PORK_RAW;
                break;
            case MOB_SHEEP:
                dropId = BLK_WOOL;
                break;
            case MOB_COW:
                dropId = ITM_BEEF_RAW;
                dropCnt = (uint8_t)(1 + (nextRand() & 1u));
                break;
            case MOB_CHICKEN:
                dropId = ((nextRand() & 2u) == 0) ? (uint8_t)ITM_CHICKEN_RAW : (uint8_t)ITM_ARROW;
                dropCnt = 1;
                break;
            case MOB_ZOMBIE:
                Achievements::unlock(ACH_MONSTER_HUNTER);
                dropId = ITM_ROTTEN_FLESH;
                dropCnt = (uint8_t)(1 + (nextRand() & 1u));
                break;
            case MOB_PIGMAN:
                Achievements::unlock(ACH_MONSTER_HUNTER);
                dropId = ITM_GOLD_INGOT;
                break;
            case MOB_SKELETON: {
                Achievements::unlock(ACH_MONSTER_HUNTER);
                const uint32_t r = nextRand() % 5u;
                if (r < 2u) {
                    dropId  = ITM_BONE;
                    dropCnt = (uint8_t)(1 + (nextRand() & 1u));
                } else if (r == 2u) {
                    dropId  = ITM_BOW;
                    dropCnt = 1;
                } else {
                    dropId  = ITM_ARROW;
                    dropCnt = 2;
                }
                break;
            }
            case MOB_SPIDER:
                Achievements::unlock(ACH_MONSTER_HUNTER);
                dropId = BLK_WOOL;
                break;
            case MOB_BOOMER:
                Achievements::unlock(ACH_MONSTER_HUNTER);
                dropId = ((nextRand() & 1u) == 0) ? (uint8_t)BLK_TNT : (uint8_t)ITM_COAL;
                dropCnt = (dropId == ITM_COAL) ? 2 : 1;
                break;
            case MOB_SETTLER:
                dropId = ITM_BREAD;
                dropCnt = 1;
                break;
            case MOB_SENTINEL:
                dropId = ITM_IRON_INGOT;
                dropCnt = (uint8_t)(2 + (nextRand() & 1u));
                break;
            default:
                break;
        }
        if (dropId != BLK_AIR) {
            ItemStack st = { dropId, dropCnt, 0, 0 };
            DropManager::spawn(m.x, m.y + 1800, m.z, st, false);
        }
        return dropId;
    }

    inline u16 litTint(int shade31, bool hurt, bool flashWhite = false) {
        if (flashWhite) return RGB15(31, 31, 31);
        if (hurt) return RGB15(31, 8, 8);
        const int c = fx::clamp(shade31, 5, 31);
        return RGB15(c, c, c);
    }

    void trySpawnOne(const World& world, const Player& player) {
        int slot = -1;
        for (int i = 0; i < MobManager::MAX_MOBS; i++) {
            if (!s_mobs[i].active) { slot = i; break; }
        }
        if (slot < 0) return;

        const int pgx = fx::floorToInt(player.x);
        const int pgz = fx::floorToInt(player.z);
        const int dx = (int)(nextRand() % 29u) - 14;
        const int dz = (int)(nextRand() % 29u) - 14;
        if (dx * dx + dz * dz < 49) return;   // keep >= 7 blocks away from player

        const int gx = pgx + dx;
        const int gz = pgz + dz;
        if (!WorldGen::isInsideWorld(gx, gz, world.worldSize())) return;
        const Chunk* spawnChunk = world.findChunk(gx >> 3, gz >> 3);
        if (!spawnChunk || !spawnChunk->generated() || !spawnChunk->hasOpaque()) return;

        // Scan downward from near player Y to find dry solid ground with 2 air blocks above
        const int startY = fx::clamp(fx::floorToInt(player.y) + 12, 8, Chunk::H - 4);
        int spawnY = -1;
        for (int y = startY; y >= 4; y--) {
            const uint8_t b = world.getBlock(gx, y, gz);
            if (Blocks::isSolid(b) && !Blocks::isLiquid(b) &&
                world.getBlock(gx, y + 1, gz) == BLK_AIR &&
                world.getBlock(gx, y + 2, gz) == BLK_AIR) {
                spawnY = y + 1;
                break;
            }
        }
        if (spawnY < 0) return;

        Mob& m = s_mobs[slot];
        m = Mob{};
        m.active = true;
        m.x = fx::fromInt(gx) + fx::HALF;
        m.y = fx::fromInt(spawnY);
        m.z = fx::fromInt(gz) + fx::HALF;
        m.yawBrads = (int16_t)(nextRand() & 0x7FFFu);
        m.aiTimer  = (uint8_t)(20 + (nextRand() % 40u));

        if (world.dimension() == 1) {
            m.type    = MOB_PIGMAN;
            m.health  = 16;
            m.hostile = false;
        } else {
            // Check if spawn point lies inside or next to a generated Village / Watchtower / Shrine!
            const StructureKind sk = WorldGen::findStructureAt(gx, gz, world.seed(), world.worldSize(), world.worldType(), 4);
            const bool dark = (world.skyLightScale() <= 8) || (world.getSkyLight(gx, spawnY, gz) <= 6);
            if (sk == STRUCT_VILLAGE) {
                if (countMobType(MOB_SENTINEL) < 1 && ((nextRand() % 3u) == 0)) {
                    m.type    = MOB_SENTINEL;
                    m.health  = 40;
                    m.hostile = false;
                } else if (countMobType(MOB_SETTLER) < 3) {
                    m.type    = MOB_SETTLER;
                    m.health  = 12;
                    m.hostile = false;
                    m.tradeId = (uint8_t)(nextRand() & 7u);
                } else if (dark) {
                    m.type    = (nextRand() & 1u) ? MOB_ZOMBIE : MOB_SKELETON;
                    m.health  = 14;
                    m.hostile = true;
                } else {
                    m.type    = MOB_PIG;
                    m.health  = 8;
                    m.hostile = false;
                }
            } else if (sk == STRUCT_WATCHTOWER && ((nextRand() % 3u) != 0)) {
                m.type    = MOB_SKELETON;
                m.health  = 14;
                m.hostile = true;
            } else if (sk == STRUCT_SHRINE && ((nextRand() % 3u) != 0)) {
                m.type    = MOB_SPIDER;
                m.health  = 12;
                m.hostile = true;
            } else if (dark && ((nextRand() % 4u) != 0)) {
                const uint32_t hr = nextRand() & 3u;
                if (hr == 0)      { m.type = MOB_ZOMBIE;   m.health = 14; }
                else if (hr == 1) { m.type = MOB_SKELETON; m.health = 14; }
                else if (hr == 2) { m.type = MOB_SPIDER;   m.health = 12; }
                else              { m.type = MOB_BOOMER;   m.health = 14; }
                m.hostile = true;
            } else {
                const uint32_t pr = nextRand() % 5u;
                if (pr == 0)      { m.type = MOB_PIG;     m.health = 8;  }
                else if (pr == 1) { m.type = MOB_SHEEP;   m.health = 8;  }
                else if (pr == 2) { m.type = MOB_COW;     m.health = 10; }
                else if (pr == 3) { m.type = MOB_CHICKEN; m.health = 4;  }
                else              { m.type = MOB_DOG;     m.health = 8;  }
                m.hostile = false;
            }
        }
    }
}

void MobManager::clear() {
    for (int i = 0; i < MAX_MOBS; i++) s_mobs[i] = Mob{};
    s_spawnTick = 0;
}

int MobManager::activeCount() {
    int n = 0;
    for (int i = 0; i < MAX_MOBS; i++) if (s_mobs[i].active) n++;
    return n;
}

void MobManager::tick(World& world, Player& player, Inventory* inv) {
    if ((++s_spawnTick % 40u) == 0) {
        trySpawnOne(world, player);
    }

    for (int i = 0; i < MAX_MOBS; i++) {
        Mob& m = s_mobs[i];
        if (!m.active) continue;

        if (m.hurtTimer > 0) m.hurtTimer--;
        if (m.attackCd > 0)  m.attackCd--;
        if (m.fleeTimer > 0) m.fleeTimer--;

        // Despawn if > 26 blocks from player or fallen out of world (NEVER despawn a tamed Dog!)
        const int distX = fx::floorToInt(m.x - player.x);
        const int distZ = fx::floorToInt(m.z - player.z);
        const int d2 = distX * distX + distZ * distZ;
        if (m.type == MOB_DOG && m.tamed) {
            if ((!m.sitting && d2 > 16 * 16 && player.onGround) || m.y < fx::fromInt(2)) {
                // Teleport loyal companion safely beside the player!
                m.x = player.x + 2800;
                m.y = player.y + 512;
                m.z = player.z + 2800;
                m.vx = 0; m.vy = 0; m.vz = 0;
            }
        } else if (d2 > 26 * 26 || m.y < fx::fromInt(2)) {
            m.active = false;
            continue;
        }

        const bool tall = isTallMob(m.type);
        bool moving = false;

        if (m.hostile && !player.creative && d2 < 14 * 14) {
            const fx::fx32 dx = player.x - m.x;
            const fx::fx32 dz = player.z - m.z;
            const int adx = fx::abs(dx), adz = fx::abs(dz);
            const int maxD = (adx > adz) ? adx : adz;
            const int dy = fx::abs(fx::floorToInt(player.y - m.y));

            if (maxD > 256) {
                if (adx > adz) m.yawBrads = (dx > 0) ? fx::degToBrads(90) : fx::degToBrads(270);
                else           m.yawBrads = (dz > 0) ? fx::degToBrads(180) : 0;
            }

            if (m.type == MOB_BOOMER) {
                // Boomer fuse: hiss, stop, flash & swell when < 3 blocks; abort if player flees > 5 blocks!
                if (d2 <= 9 && dy <= 2) {
                    if (m.fuseTimer == 0) Sfx::boomerFuse();
                    m.vx = 0; m.vz = 0;
                    if (++m.fuseTimer >= 30) {
                        m.active = false;
                        world.explode(fx::floorToInt(m.x), fx::floorToInt(m.y), fx::floorToInt(m.z), 3, player, inv, true);
                        continue;
                    }
                } else {
                    if (d2 > 25) m.fuseTimer = 0;
                    else if (m.fuseTimer > 0) m.fuseTimer--;
                    if (maxD > 256) {
                        const fx::fx32 spd = 310;
                        m.vx = (dx * spd) / maxD;
                        m.vz = (dz * spd) / maxD;
                        moving = true;
                    }
                }
            } else if (m.type == MOB_SKELETON) {
                // Ranged archer: closes to ~7 blocks, then stops & fires 3D arrows at player!
                if (d2 > 64 && maxD > 256) {
                    const fx::fx32 spd = 310;
                    m.vx = (dx * spd) / maxD;
                    m.vz = (dz * spd) / maxD;
                    moving = true;
                } else {
                    m.vx = 0; m.vz = 0;
                }
                if (d2 <= 144 && dy <= 6 && m.attackCd == 0 && maxD > 256) {
                    m.attackCd = 44;
                    const fx::fx32 dyAim = (player.eyeY() - (m.y + 5600));
                    const int norm = maxD + ((adx < adz ? adx : adz) >> 2);
                    const fx::fx32 aimX = (dx * 4096) / norm;
                    const fx::fx32 aimY = fx::clamp((int)((dyAim * 4096) / norm), -2048, 2048);
                    const fx::fx32 aimZ = (dz * 4096) / norm;
                    ProjectileManager::spawnArrow(m.x, m.y + 5600, m.z, aimX, aimY, aimZ, 12, true);
                    Sfx::uiClick();
                }
            } else {
                // Zombie, Pigman, and fast pouncing Spider!
                if (maxD > 256) {
                    const fx::fx32 spd = (m.type == MOB_SPIDER) ? 450 : 340;
                    m.vx = (dx * spd) / maxD;
                    m.vz = (dz * spd) / maxD;
                    moving = true;
                }
                if (m.type == MOB_SPIDER && d2 <= 16 && d2 >= 3 && m.onGround && m.attackCd == 0) {
                    m.vy = 1350;   // agile Spider pounce!
                    m.onGround = false;
                }
                if (d2 <= 2 && dy <= 1 && m.attackCd == 0) {
                    m.attackCd = 24;
                    const DeathCause dc = (m.type == MOB_SENTINEL) ? DEATH_SENTINEL :
                                          ((m.type == MOB_PIGMAN) ? DEATH_EMBER :
                                          ((m.type == MOB_SPIDER) ? DEATH_SPIDER : DEATH_ZOMBIE));
                    const int dmg = (m.type == MOB_SENTINEL) ? 8 : (m.type == MOB_PIGMAN ? 5 : 3);
                    player.applyDamage(dmg, false, inv, dc);
                    if (m.type == MOB_SENTINEL) player.vy = 1600;   // heavy guardian uppercut!
                }
            }
        } else if (m.type == MOB_SENTINEL) {
            // Stone Sentinel actively hunts & slams hostile monsters near the Village!
            int targetIdx = -1;
            int bestMD2 = 14 * 14;
            for (int j = 0; j < MAX_MOBS; j++) {
                if (j == i || !s_mobs[j].active || !s_mobs[j].hostile || s_mobs[j].type == MOB_SENTINEL) continue;
                const int mdx = fx::floorToInt(s_mobs[j].x - m.x);
                const int mdz = fx::floorToInt(s_mobs[j].z - m.z);
                const int md2 = mdx * mdx + mdz * mdz;
                if (md2 < bestMD2) { bestMD2 = md2; targetIdx = j; }
            }
            if (targetIdx >= 0) {
                Mob& foe = s_mobs[targetIdx];
                const fx::fx32 fdx = foe.x - m.x, fdz = foe.z - m.z;
                const int afx = fx::abs(fdx), afz = fx::abs(fdz);
                const int fMax = (afx > afz) ? afx : afz;
                if (fMax > 256) {
                    m.yawBrads = (afx > afz) ? (fdx > 0 ? fx::degToBrads(90) : fx::degToBrads(270))
                                             : (fdz > 0 ? fx::degToBrads(180) : 0);
                    m.vx = (fdx * 270) / fMax;
                    m.vz = (fdz * 270) / fMax;
                    moving = true;
                }
                if (bestMD2 <= 4 && m.attackCd == 0) {
                    m.attackCd = 28;
                    foe.health = (int8_t)(foe.health - 10);
                    foe.hurtTimer = 10;
                    foe.vy = 2100;   // iconic guardian sky-launch!
                    Sfx::mobHurt(foe.type);
                    if (foe.health <= 0) {
                        foe.active = false;
                        spawnMobDrop(foe);
                    }
                }
            } else {
                // Calm village patrol
                if (m.aiTimer == 0) {
                    m.aiTimer = (uint8_t)(35 + (nextRand() % 50u));
                    if ((nextRand() % 3u) == 0) { m.vx = 0; m.vz = 0; }
                    else {
                        m.yawBrads = (int16_t)(nextRand() & 0x7FFFu);
                        m.vx = (sinLerp(m.yawBrads) * 165) >> 12;
                        m.vz = (-cosLerp(m.yawBrads) * 165) >> 12;
                    }
                } else {
                    m.aiTimer--;
                }
                moving = (fx::abs(m.vx) + fx::abs(m.vz)) > 25;
            }
        } else if (m.type == MOB_DOG && m.tamed) {
            // Tamed Dog AI: sit patiently, or defend player against monsters & trot loyally behind!
            if (m.sitting) {
                m.vx = 0; m.vz = 0;
                const fx::fx32 dx = player.x - m.x, dz = player.z - m.z;
                if (fx::abs(dx) + fx::abs(dz) > 512) {
                    m.yawBrads = (fx::abs(dx) > fx::abs(dz)) ? (dx > 0 ? fx::degToBrads(90) : fx::degToBrads(270))
                                                             : (dz > 0 ? fx::degToBrads(180) : 0);
                }
                moving = false;
            } else {
                // Guard player from nearby hostile non-Boomer monsters!
                int targetIdx = -1;
                int bestMD2 = 10 * 10;
                for (int j = 0; j < MAX_MOBS; j++) {
                    if (j == i || !s_mobs[j].active || !s_mobs[j].hostile || s_mobs[j].type == MOB_BOOMER) continue;
                    const int pdx = fx::floorToInt(s_mobs[j].x - player.x);
                    const int pdz = fx::floorToInt(s_mobs[j].z - player.z);
                    const int md2 = pdx * pdx + pdz * pdz;
                    if (md2 < bestMD2) { bestMD2 = md2; targetIdx = j; }
                }
                if (targetIdx >= 0) {
                    Mob& foe = s_mobs[targetIdx];
                    const fx::fx32 fdx = foe.x - m.x, fdz = foe.z - m.z;
                    const int afx = fx::abs(fdx), afz = fx::abs(fdz);
                    const int fMax = (afx > afz) ? afx : afz;
                    if (fMax > 256) {
                        m.yawBrads = (afx > afz) ? (fdx > 0 ? fx::degToBrads(90) : fx::degToBrads(270))
                                                 : (fdz > 0 ? fx::degToBrads(180) : 0);
                        m.vx = (fdx * 440) / fMax;
                        m.vz = (fdz * 440) / fMax;
                        moving = true;
                    }
                    const int fdxI = fx::floorToInt(fdx), fdzI = fx::floorToInt(fdz);
                    if (fdxI * fdxI + fdzI * fdzI <= 3 && m.attackCd == 0) {
                        m.attackCd = 20;
                        foe.health = (int8_t)(foe.health - 4);
                        foe.hurtTimer = 8;
                        foe.vy = 1100;
                        Sfx::mobHurt(foe.type);
                        if (foe.health <= 0) {
                            foe.active = false;
                            spawnMobDrop(foe);
                        }
                    }
                } else {
                    // Follow player smoothly, stopping comfortably ~2.5 blocks away
                    const fx::fx32 dx = player.x - m.x, dz = player.z - m.z;
                    const int adx = fx::abs(dx), adz = fx::abs(dz);
                    const int maxD = (adx > adz) ? adx : adz;
                    if (maxD > 256) {
                        m.yawBrads = (adx > adz) ? (dx > 0 ? fx::degToBrads(90) : fx::degToBrads(270))
                                                 : (dz > 0 ? fx::degToBrads(180) : 0);
                    }
                    if (d2 > 6 && maxD > 256) {
                        const fx::fx32 spd = (d2 > 36) ? 460 : 350;
                        m.vx = (dx * spd) / maxD;
                        m.vz = (dz * spd) / maxD;
                        moving = true;
                    } else {
                        m.vx = 0; m.vz = 0;
                        moving = false;
                    }
                }
            }
        } else {
            if (m.fuseTimer > 0) m.fuseTimer = 0;
            // Passive / wandering AI (panicked sprint away from player when hit!)
            if (m.fleeTimer > 0) {
                if ((m.fleeTimer & 7u) == 0) {
                    const fx::fx32 fx = m.x - player.x, fz = m.z - player.z;
                    const int afx = fx::abs(fx), afz = fx::abs(fz);
                    const int fMax = (afx > afz) ? afx : afz;
                    if (fMax > 64) {
                        m.yawBrads = (afx > afz) ? (fx > 0 ? fx::degToBrads(90) : fx::degToBrads(270))
                                                 : (fz > 0 ? fx::degToBrads(180) : 0);
                        m.vx = (fx * 420) / fMax;
                        m.vz = (fz * 420) / fMax;
                    }
                }
                moving = true;
            } else if (m.aiTimer == 0) {
                m.aiTimer = (uint8_t)(25 + (nextRand() % 55u));
                if (d2 < 14 * 14 && (nextRand() % 5u) == 0) Sfx::mobSay(m.type);
                if ((nextRand() % 3u) == 0) {
                    m.vx = 0; m.vz = 0;
                } else {
                    m.yawBrads = (int16_t)(nextRand() & 0x7FFFu);
                    const fx::fx32 s = sinLerp(m.yawBrads);
                    const fx::fx32 c = cosLerp(m.yawBrads);
                    const fx::fx32 wSpd = (m.type == MOB_CHICKEN) ? 180 : 220;
                    m.vx = (s * wSpd) >> 12;
                    m.vz = (-c * wSpd) >> 12;
                }
            } else {
                m.aiTimer--;
            }
            moving = (fx::abs(m.vx) + fx::abs(m.vz)) > 30;
        }

        // Gravity (Chickens glide gently downward flapping their wings!)
        m.vy -= 260;
        if (m.type == MOB_CHICKEN && m.vy < -380) m.vy = -380;
        else if (m.vy < -2800) m.vy = -2800;

        // Horizontal movement with auto-step jump over 1-block ledges
        bool blocked = false;
        if (!mobCollides(world, m.x + m.vx, m.y, m.z, tall)) {
            m.x += m.vx;
        } else {
            blocked = true;
        }
        if (!mobCollides(world, m.x, m.y, m.z + m.vz, tall)) {
            m.z += m.vz;
        } else {
            blocked = true;
        }
        if (blocked && m.onGround) {
            m.vy = 1480;   // hop up 1 block
            m.onGround = false;
        }

        // Vertical collision
        if (!mobCollides(world, m.x, m.y + m.vy, m.z, tall)) {
            m.y += m.vy;
            m.onGround = false;
        } else {
            if (m.vy < 0) m.onGround = true;
            m.vy = 0;
        }

        if (moving || (m.type == MOB_CHICKEN && !m.onGround)) {
            m.walkPhase = (int16_t)((m.walkPhase + 2200) & 0x7FFF);
        }
    }
}

uint8_t MobManager::tryAttack(fx::fx32 eyeX, fx::fx32 eyeY, fx::fx32 eyeZ,
                              fx::fx32 dirX, fx::fx32 dirY, fx::fx32 dirZ,
                              int damage, bool& outHitMob, bool isCrit, bool isSprint) {
    outHitMob = false;
    int bestIdx = -1;
    int bestDist = 0x7FFFFFFF;

    for (int i = 0; i < MAX_MOBS; i++) {
        Mob& m = s_mobs[i];
        if (!m.active) continue;
        const fx::fx32 centerY = m.y + (isTallMob(m.type) ? 3600 : 2000);
        const fx::fx32 tx = m.x - eyeX;
        const fx::fx32 ty = centerY - eyeY;
        const fx::fx32 tz = m.z - eyeZ;
        // Dot product along look vector (in Q12)
        const int along = (int)(((int64_t)tx * dirX + (int64_t)ty * dirY + (int64_t)tz * dirZ) >> 12);
        if (along < 1024 || along > fx::fromInt(4)) continue;

        // Perpendicular distance squared from ray
        const int px = tx - fx::mul(dirX, along);
        const int py = ty - fx::mul(dirY, along);
        const int pz = tz - fx::mul(dirZ, along);
        const int p2 = (px >> 6) * (px >> 6) + (py >> 6) * (py >> 6) + (pz >> 6) * (pz >> 6);
        if (p2 < 52 * 52 && along < bestDist) {
            bestDist = along;
            bestIdx = i;
        }
    }

    if (bestIdx < 0) return 0;
    outHitMob = true;
    Mob& m = s_mobs[bestIdx];
    const int finalDmg = isCrit ? ((damage * 3) / 2) : damage;
    m.health = (int8_t)(m.health - finalDmg);
    m.hurtTimer = 8;
    m.vy = isSprint ? 1450 : 1100;
    const int kb = isSprint ? 780 : 420;
    m.vx = (dirX * kb) >> 12;
    m.vz = (dirZ * kb) >> 12;
    Sfx::mobHurt(m.type);
    if (m.type == MOB_PIGMAN || m.type == MOB_SENTINEL) m.hostile = true;
    else if (!m.hostile && (m.type == MOB_PIG || m.type == MOB_SHEEP || m.type == MOB_COW || m.type == MOB_CHICKEN)) {
        m.fleeTimer = 60;   // panic sprint for 3 seconds when struck!
    }
    // Aggro nearby Stone Sentinel if the player attacks a Village Settler!
    if (m.type == MOB_SETTLER) {
        for (int j = 0; j < MAX_MOBS; j++) {
            if (s_mobs[j].active && s_mobs[j].type == MOB_SENTINEL) s_mobs[j].hostile = true;
        }
    }

    if (m.health <= 0) {
        m.active = false;
        return spawnMobDrop(m);
    }
    return 0;
}

bool MobManager::hasWildDogNear(fx::fx32 px, fx::fx32 pz) {
    for (int i = 0; i < MAX_MOBS; i++) {
        const Mob& m = s_mobs[i];
        if (!m.active || m.type != MOB_DOG || m.tamed) continue;
        const int dx = fx::floorToInt(m.x - px);
        const int dz = fx::floorToInt(m.z - pz);
        if (dx * dx + dz * dz <= 10 * 10) return true;
    }
    return false;
}

bool MobManager::tryInteractMob(fx::fx32 eyeX, fx::fx32 eyeY, fx::fx32 eyeZ,
                                fx::fx32 dirX, fx::fx32 dirY, fx::fx32 dirZ,
                                Inventory& inv, int selectedSlot, Player& player,
                                uint8_t& outIcon, char* outTitle, int titleCap,
                                char* outLine1, int line1Cap, char* outLine2, int line2Cap) {
    int bestIdx = -1;
    for (int step = 2; step <= 18; step++) {
        const fx::fx32 px = eyeX + ((dirX * step) >> 2);
        const fx::fx32 py = eyeY + ((dirY * step) >> 2);
        const fx::fx32 pz = eyeZ + ((dirZ * step) >> 2);
        for (int i = 0; i < MAX_MOBS; i++) {
            const Mob& m = s_mobs[i];
            if (!m.active || (m.type != MOB_SETTLER && m.type != MOB_DOG && m.type != MOB_SHEEP)) continue;
            const fx::fx32 maxH = (m.type == MOB_DOG || m.type == MOB_SHEEP) ? 4400 : 7600;
            if (fx::abs(px - m.x) <= 2400 && fx::abs(pz - m.z) <= 2400 &&
                py >= m.y - 400 && py <= m.y + maxH) {
                bestIdx = i;
                break;
            }
        }
        if (bestIdx >= 0) break;
    }
    if (bestIdx < 0) return false;

    Mob& m = s_mobs[bestIdx];
    ItemStack& held = inv.slot(selectedSlot);

    // Shearing Sheep with Shears!
    if (m.type == MOB_SHEEP) {
        if (held.empty() || held.id != ITM_SHEARS) return false;
        const uint8_t woolCnt = (uint8_t)(1 + (nextRand() % 3u));
        ItemStack st = { BLK_WOOL, woolCnt, 0, 0 };
        DropManager::spawn(m.x, m.y + 2400, m.z, st, false);
        if (inv.damageItem(selectedSlot, 1)) Sfx::toolBreak();
        m.vy = 950;
        player.addXp(10);
        Sfx::mobSay(MOB_SHEEP);
        outIcon = BLK_WOOL;
        if (outTitle) snprintf(outTitle, (size_t)titleCap, "SHEARED SHEEP!");
        if (outLine1) snprintf(outLine1, (size_t)line1Cap, "Collected %d Wool cleanly with", (int)woolCnt);
        if (outLine2) snprintf(outLine2, (size_t)line2Cap, "Shears without harming the sheep!");
        return true;
    }

    const fx::fx32 dx = eyeX - m.x, dz = eyeZ - m.z;
    m.yawBrads = (fx::abs(dx) > fx::abs(dz)) ? (dx > 0 ? fx::degToBrads(90) : fx::degToBrads(270))
                                             : (dz > 0 ? fx::degToBrads(180) : 0);

    if (m.type == MOB_DOG) {
        const bool holdingMeat = !held.empty() &&
            (held.id == ITM_PORK_RAW || held.id == ITM_PORK_COOKED ||
             held.id == ITM_BEEF_RAW || held.id == ITM_STEAK ||
             held.id == ITM_CHICKEN_RAW || held.id == ITM_CHICKEN_COOKED ||
             held.id == ITM_ROTTEN_FLESH);
        const bool holdingBone = !held.empty() && (held.id == ITM_BONE);
        if (!m.tamed) {
            if (holdingBone || holdingMeat) {
                held.count = (uint8_t)(held.count - 1);
                if (held.count == 0) held = { 0, 0, 0, 0 };
                m.tamed   = true;
                m.sitting = false;
                m.hostile = false;
                m.health  = 20;
                m.vy      = 1250;   // happy jump!
                player.addXp(25);
                Sfx::craftDone();
                outIcon = holdingBone ? ITM_BONE : ITM_PORK_COOKED;
                if (outTitle) snprintf(outTitle, (size_t)titleCap, "DOG TAMED!");
                if (outLine1) snprintf(outLine1, (size_t)line1Cap, "Your loyal Dog now follows you");
                if (outLine2) snprintf(outLine2, (size_t)line2Cap, "and guards you! [Use] to Sit.");
            } else {
                Sfx::mobSay(MOB_DOG);
                outIcon = ITM_BONE;
                if (outTitle) snprintf(outTitle, (size_t)titleCap, "WILD DOG");
                if (outLine1) snprintf(outLine1, (size_t)line1Cap, "Hold a Bone or Meat and press");
                if (outLine2) snprintf(outLine2, (size_t)line2Cap, "[Use] to tame this loyal Dog!");
            }
            return true;
        }
        // Already tamed: feed to heal if hurt & holding meat, otherwise toggle Sit/Follow!
        if (holdingMeat && m.health < 20) {
            held.count = (uint8_t)(held.count - 1);
            if (held.count == 0) held = { 0, 0, 0, 0 };
            m.health = (int8_t)((m.health + 6 > 20) ? 20 : (m.health + 6));
            m.vy = 900;
            Sfx::craftDone();
            outIcon = ITM_PORK_COOKED;
            if (outTitle) snprintf(outTitle, (size_t)titleCap, "DOG HEALED!");
            if (outLine1) snprintf(outLine1, (size_t)line1Cap, "Health restored (%d/20 HP).", (int)m.health);
            if (outLine2) snprintf(outLine2, (size_t)line2Cap, "Your loyal companion wags its tail!");
            return true;
        }
        m.sitting = !m.sitting;
        m.vx = 0; m.vz = 0;
        Sfx::uiClick();
        outIcon = ITM_PORK_COOKED;
        if (m.sitting) {
            if (outTitle) snprintf(outTitle, (size_t)titleCap, "DOG SITTING");
            if (outLine1) snprintf(outLine1, (size_t)line1Cap, "Your Dog will wait right here.");
            if (outLine2) snprintf(outLine2, (size_t)line2Cap, "Press [Use] again to Follow.");
        } else {
            if (outTitle) snprintf(outTitle, (size_t)titleCap, "DOG FOLLOWING");
            if (outLine1) snprintf(outLine1, (size_t)line1Cap, "Your Dog is trotting beside you");
            if (outLine2) snprintf(outLine2, (size_t)line2Cap, "and will defend you from foes!");
        }
        return true;
    }

    // Village Settler: each Settler rolls their own random profession & barter offer!
    const SettlerOffer& off = SETTLER_OFFERS[m.tradeId & 7u];
    outIcon = off.rewId;
    if (!held.empty() && held.id == off.reqId && held.count >= off.reqCnt) {
        held.count = (uint8_t)(held.count - off.reqCnt);
        if (held.count == 0) held = { 0, 0, 0, 0 };
        inv.addItem(off.rewId, off.rewCnt);
        player.addXp(20);
        Sfx::craftDone();
        if (outTitle) snprintf(outTitle, (size_t)titleCap, "VILLAGE %s", off.job);
        if (outLine1) snprintf(outLine1, (size_t)line1Cap, "%s", off.doneText);
        if (outLine2) snprintf(outLine2, (size_t)line2Cap, "Thank you, traveler! (+20 XP)");
        return true;
    }

    Sfx::uiClick();
    if (outTitle) snprintf(outTitle, (size_t)titleCap, "VILLAGE %s", off.job);
    if (outLine1) snprintf(outLine1, (size_t)line1Cap, "%s", off.wantText);
    if (outLine2) snprintf(outLine2, (size_t)line2Cap, "Hold required item & press [Use]!");
    return true;
}

uint8_t MobManager::hitPoint(fx::fx32 px, fx::fx32 py, fx::fx32 pz, int damage, bool& outHitMob) {
    outHitMob = false;
    for (int i = 0; i < MAX_MOBS; i++) {
        Mob& m = s_mobs[i];
        if (!m.active) continue;
        const fx::fx32 h = isTallMob(m.type) ? 7400 : 4200;
        if (fx::abs(px - m.x) <= 2000 && fx::abs(pz - m.z) <= 2000 && py >= m.y && py <= m.y + h) {
            outHitMob = true;
            m.health = (int8_t)(m.health - damage);
            m.hurtTimer = 8;
            m.vy = 1100;
            Sfx::mobHurt(m.type);
            if (m.type == MOB_PIGMAN || m.type == MOB_SENTINEL) m.hostile = true;
            if (m.health <= 0) {
                m.active = false;
                return spawnMobDrop(m);
            }
            return 0;
        }
    }
    return 0;
}

void MobManager::damageArea(int cx, int cy, int cz, int radiusBlocks, int maxDamage) {
    const int r2 = radiusBlocks * radiusBlocks;
    for (int i = 0; i < MAX_MOBS; i++) {
        Mob& m = s_mobs[i];
        if (!m.active) continue;
        const int dx = fx::floorToInt(m.x) - cx;
        const int dy = fx::floorToInt(m.y) - cy;
        const int dz = fx::floorToInt(m.z) - cz;
        const int d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > r2) continue;
        const int dmg = maxDamage - (maxDamage * d2) / (r2 + 1);
        if (dmg <= 0) continue;
        m.health = (int8_t)(m.health - dmg);
        m.hurtTimer = 10;
        m.vy = 1600;
        Sfx::mobHurt(m.type);
        if (m.health <= 0) m.active = false;
    }
}

namespace {
    constexpr uint32_t PETS_MAGIC = 0x31544550u;   // "PET1"
    constexpr uint16_t PETS_VER   = 1;

    struct SavedPetRec {
        uint8_t  type;
        uint8_t  health;
        uint8_t  sitting;
        uint8_t  dimension;
        int32_t  x, y, z;
        int16_t  yawBrads;
        int16_t  reserved;
    };

    struct SavedPetsHeader {
        uint32_t magic;
        uint16_t version;
        uint16_t count;
    };
}

bool MobManager::saveTamedToFile(const char* path, uint8_t currentDim) {
    if (!path || !path[0]) return false;

    SavedPetRec out[MAX_MOBS * 2];
    int outCount = 0;

    // Preserve any tamed animals saved in other dimensions (e.g. Dogs waiting in Overworld while visiting Ember Realm!)
    FILE* rf = fopen(path, "rb");
    if (rf) {
        SavedPetsHeader hdr;
        if (fread(&hdr, 1, sizeof(hdr), rf) == sizeof(hdr) &&
            hdr.magic == PETS_MAGIC && hdr.version == PETS_VER && hdr.count <= MAX_MOBS * 2) {
            for (int i = 0; i < (int)hdr.count; i++) {
                SavedPetRec rec;
                if (fread(&rec, 1, sizeof(rec), rf) != sizeof(rec)) break;
                if (rec.dimension != currentDim && outCount < MAX_MOBS * 2) {
                    out[outCount++] = rec;
                }
            }
        }
        fclose(rf);
    }

    // Append all currently active tamed animals in the current dimension
    for (int i = 0; i < MAX_MOBS && outCount < MAX_MOBS * 2; i++) {
        const Mob& m = s_mobs[i];
        if (!m.active || !m.tamed) continue;
        SavedPetRec& r = out[outCount++];
        r.type      = (uint8_t)m.type;
        r.health    = (uint8_t)fx::clamp((int)m.health, 1, 20);
        r.sitting   = m.sitting ? 1 : 0;
        r.dimension = currentDim;
        r.x         = m.x;
        r.y         = m.y;
        r.z         = m.z;
        r.yawBrads  = m.yawBrads;
        r.reserved  = 0;
    }

    FILE* wf = fopen(path, "wb");
    if (!wf) return false;
    SavedPetsHeader hdr = { PETS_MAGIC, PETS_VER, (uint16_t)outCount };
    const bool okHdr = (fwrite(&hdr, 1, sizeof(hdr), wf) == sizeof(hdr));
    const bool okRec = (outCount == 0) || (fwrite(out, sizeof(SavedPetRec), (size_t)outCount, wf) == (size_t)outCount);
    fclose(wf);
    return okHdr && okRec;
}

bool MobManager::loadTamedFromFile(const char* path, uint8_t currentDim) {
    if (!path || !path[0]) return false;
    FILE* f = fopen(path, "rb");
    if (!f) return false;

    SavedPetsHeader hdr;
    if (fread(&hdr, 1, sizeof(hdr), f) != sizeof(hdr) ||
        hdr.magic != PETS_MAGIC || hdr.version != PETS_VER || hdr.count > MAX_MOBS * 2) {
        fclose(f);
        return false;
    }

    for (int i = 0; i < (int)hdr.count; i++) {
        SavedPetRec rec;
        if (fread(&rec, 1, sizeof(rec), f) != sizeof(rec)) break;
        if (rec.dimension != currentDim || rec.type >= MOB_COUNT) continue;

        int slot = -1;
        for (int s = 0; s < MAX_MOBS; s++) {
            if (!s_mobs[s].active) { slot = s; break; }
        }
        if (slot < 0) break;

        Mob& m = s_mobs[slot];
        m = Mob{};
        m.active   = true;
        m.type     = (MobType)rec.type;
        m.x        = rec.x;
        m.y        = rec.y;
        m.z        = rec.z;
        m.yawBrads = rec.yawBrads;
        m.health   = (int8_t)fx::clamp((int)rec.health, 1, 20);
        m.tamed    = true;
        m.sitting  = (rec.sitting != 0);
        m.hostile  = false;
        m.onGround = true;
    }
    fclose(f);
    return true;
}

void MobManager::drawAll(const World& world) {
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FOG | POLY_ID(32));

    for (int i = 0; i < MAX_MOBS; i++) {
        const Mob& m = s_mobs[i];
        if (!m.active) continue;

        const int gx = fx::floorToInt(m.x);
        const int feetY = fx::floorToInt(m.y);
        const int gy = feetY + 1;
        const int gz = fx::floorToInt(m.z);
        const Chunk* mc = world.findChunk(gx >> 3, gz >> 3);
        // Only draw a mob if the exact ground chunk & section underneath its feet actually rendered this frame!
        if (!mc || !mc->generated() || !mc->wasSectionDrawn((feetY > 0 ? feetY - 1 : 0) >> 3, world.drawFrameId())) continue;

        const int tex = Atlas::mobTextureId(m.type);
        glBindTexture(0, tex >= 0 ? tex : 0);
        const int effSky = (world.getSkyLight(gx, gy, gz) * world.skyLightScale()) / 15;
        const int blkL   = world.getBlockLight(gx, gy, gz);
        const int shade  = 8 + ((fx::maxVal(effSky, blkL) * 23) / 15);
        const bool hurt  = (m.hurtTimer > 0);
        const bool flash = (m.type == MOB_BOOMER && m.fuseTimer > 0 && ((m.fuseTimer >> 1) & 1) != 0);
        const u16 cTop   = litTint(shade, hurt, flash);
        const u16 cFront = litTint((shade * 28) / 31, hurt, flash);
        const u16 cSide  = litTint((shade * 23) / 31, hurt, flash);
        const int legSwing = (sinLerp(m.walkPhase) * 2600) >> 12;

        glPushMatrix();
        glTranslate3f32(m.x, m.y, m.z);
        glRotateYi((s16)(-m.yawBrads));

        if (m.type == MOB_PIG) {
            drawUvBox(-1300, 1400, -2100, 1300, 3400, 2100,
                      36, 16, 46, 32,   28, 16, 36, 32,   36, 16, 46, 32, cTop, cFront, cSide);
            drawUvBox(-1050, 2300, -3400, 1050, 4100, -1700,
                      8, 8, 16, 16,     0, 8, 8, 16,      8, 0, 16, 8,    cTop, cFront, cSide);
            // Protruding 3D Pig Snout!
            drawUvBox(-540, 2550, -3720, 540, 3180, -3380,
                      17, 17, 21, 20,   16, 17, 17, 20,   17, 16, 21, 17, cTop, cFront, cSide);
            const v16 ls = (v16)(legSwing >> 3);
            drawUvBox(-1100, 0, (v16)(-1800 + ls), -400, 1450, (v16)(-1100 + ls), 4, 20, 8, 26, 0, 20, 4, 26, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox(  400, 0, (v16)(-1800 - ls), 1100, 1450, (v16)(-1100 - ls), 4, 20, 8, 26, 0, 20, 4, 26, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox(-1100, 0, (v16)( 1100 - ls), -400, 1450, (v16)( 1800 - ls), 4, 20, 8, 26, 0, 20, 4, 26, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox(  400, 0, (v16)( 1100 + ls), 1100, 1450, (v16)( 1800 + ls), 4, 20, 8, 26, 0, 20, 4, 26, 4, 16, 8, 20, cTop, cFront, cSide);
        } else if (m.type == MOB_SHEEP) {
            drawUvBox(-1350, 1400, -2100, 1350, 3500, 2100,
                      36, 48, 46, 64,   28, 48, 36, 64,   36, 48, 46, 64, cTop, cFront, cSide);
            drawUvBox(-1000, 2400, -3300, 1000, 4100, -1700,
                      8, 8, 16, 14,     0, 8, 8, 14,      8, 0, 16, 8,    cTop, cFront, cSide);
            const v16 ls = (v16)(legSwing >> 3);
            drawUvBox(-1100, 0, (v16)(-1800 + ls), -400, 1450, (v16)(-1100 + ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 52, 8, 56, cTop, cFront, cSide);
            drawUvBox(  400, 0, (v16)(-1800 - ls), 1100, 1450, (v16)(-1100 - ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 52, 8, 56, cTop, cFront, cSide);
            drawUvBox(-1100, 0, (v16)( 1100 - ls), -400, 1450, (v16)( 1800 - ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 52, 8, 56, cTop, cFront, cSide);
            drawUvBox(  400, 0, (v16)( 1100 + ls), 1100, 1450, (v16)( 1800 + ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 52, 8, 56, cTop, cFront, cSide);
        } else if (m.type == MOB_COW) {
            // Standard BlockCraftDS cow.png (64x32): head (6,6..14,14), horns, broad body (28,14..40,32), 4 tall legs
            drawUvBox(-1550, 2000, -2400, 1550, 4600, 2400,
                      28, 14, 40, 32,   18, 14, 28, 32,   28, 14, 40, 32, cTop, cFront, cSide);
            drawUvBox(-1050, 3200, -3900, 1050, 5200, -2200,
                      6, 6, 14, 14,     0, 6, 6, 14,      6, 0, 14, 6,    cTop, cFront, cSide);
            // Twin horns
            drawUvBox(-1300, 5000, -3200, -1000, 5700, -2800, 22, 0, 24, 3, 22, 0, 24, 3, 22, 0, 24, 3, cTop, cFront, cSide);
            drawUvBox( 1000, 5000, -3200,  1300, 5700, -2800, 22, 0, 24, 3, 22, 0, 24, 3, 22, 0, 24, 3, cTop, cFront, cSide);
            const v16 ls = (v16)(legSwing >> 3);
            drawUvBox(-1300, 0, (v16)(-2100 + ls), -500, 2050, (v16)(-1300 + ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox(  500, 0, (v16)(-2100 - ls), 1300, 2050, (v16)(-1300 - ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox(-1300, 0, (v16)( 1300 - ls), -500, 2050, (v16)( 2100 - ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox(  500, 0, (v16)( 1300 + ls), 1300, 2050, (v16)( 2100 + ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 16, 8, 20, cTop, cFront, cSide);
        } else if (m.type == MOB_CHICKEN) {
            // Standard BlockCraftDS chicken.png (64x32): plump body, head, beak, red wattle, 2 flapping wings, 2 orange legs
            drawUvBox(-850, 900, -1100, 850, 2100, 1100,
                      8, 17, 14, 25,    0, 17, 8, 25,     8, 17, 14, 25,  cTop, cFront, cSide);
            drawUvBox(-550, 1900, -1650, 550, 3150, -750,
                      4, 4, 8, 10,      0, 4, 4, 10,      4, 0, 8, 4,     cTop, cFront, cSide);
            // Yellow beak & red wattle
            drawUvBox(-450, 2300, -2150, 450, 2650, -1600, 14, 2, 18, 4, 14, 2, 18, 4, 14, 0, 18, 2, cTop, cFront, cSide);
            drawUvBox(-250, 1950, -1950, 250, 2350, -1550, 14, 6, 16, 8, 14, 6, 16, 8, 14, 4, 16, 6, cTop, cFront, cSide);
            // Flapping wings
            const v16 wf = (v16)(!m.onGround ? ((legSwing > 0 ? legSwing : -legSwing) >> 2) : 0);
            drawUvBox(-1050, (v16)(1150 + wf), -750, -820, (v16)(1950 + wf), 750, 30, 17, 36, 21, 24, 17, 30, 21, 30, 13, 36, 17, cTop, cFront, cSide);
            drawUvBox(  820, (v16)(1150 + wf), -750, 1050, (v16)(1950 + wf), 750, 30, 17, 36, 21, 24, 17, 30, 21, 30, 13, 36, 17, cTop, cFront, cSide);
            // Two orange legs
            const v16 ls = (v16)(legSwing >> 4);
            drawUvBox(-500, 0, (v16)(-200 + ls), -180, 950, (v16)(200 + ls), 26, 0, 32, 5, 26, 0, 32, 5, 26, 0, 32, 5, cTop, cFront, cSide);
            drawUvBox( 180, 0, (v16)(-200 - ls),  500, 950, (v16)(200 - ls), 26, 0, 32, 5, 26, 0, 32, 5, 26, 0, 32, 5, cTop, cFront, cSide);
        } else if (m.type == MOB_SKELETON) {
            // Standard BlockCraftDS skeleton.png (64x32): slender bone limbs + ribcage + skull + raised archer arms
            const v16 ls = (v16)(legSwing >> 3);
            drawUvBox(-720, 0, (v16)(-260 + ls), -240, 2900, (v16)(260 + ls), 4, 20, 6, 32, 0, 20, 2, 32, 4, 16, 6, 20, cTop, cFront, cSide);
            drawUvBox( 240, 0, (v16)(-260 - ls),  720, 2900, (v16)(260 - ls), 4, 20, 6, 32, 0, 20, 2, 32, 4, 16, 6, 20, cTop, cFront, cSide);
            drawUvBox(-950, 2900, -460, 950, 5600, 460, 20, 20, 28, 32, 16, 20, 20, 32, 20, 16, 28, 20, cTop, cFront, cSide);
            drawUvBox(-1000, 5600, -1000, 1000, 7500, 1000, 8, 8, 16, 16, 0, 8, 8, 16, 8, 0, 16, 8, cTop, cFront, cSide);
            drawUvBox(-1450, 4850, -2350, -980, 5350, 250, 44, 20, 46, 32, 40, 20, 42, 32, 44, 16, 46, 20, cTop, cFront, cSide);
            drawUvBox(  980, 4850, -2350, 1450, 5350, 250, 44, 20, 46, 32, 40, 20, 42, 32, 44, 16, 46, 20, cTop, cFront, cSide);
            // Full-sized Wooden Bow held in Skeleton's aiming right hand!
            glBindTexture(0, 0);
            const u16 bowW = RGB15(18, 12, 6);
            const u16 bowS = RGB15(26, 26, 26);
            drawUvBox(-1340, 3950, -2780, -1100, 6250, -2520, 0,0,1,1, 0,0,1,1, 0,0,1,1, bowW, bowW, bowW);
            drawUvBox(-1280, 4100, -2520, -1160, 6100, -2360, 0,0,1,1, 0,0,1,1, 0,0,1,1, bowS, bowS, bowS);
        } else if (m.type == MOB_SPIDER) {
            // Standard BlockCraftDS spider.png (64x32): wide abdomen, thorax, glowing 8-eye head & 8 splayed legs!
            drawUvBox(-1400, 1100,   600, 1400, 3000,  3100, 12, 12, 24, 20, 0, 12, 12, 20, 12, 0, 24, 12, cTop, cFront, cSide);
            drawUvBox(-900,  1150,  -900,  900, 2550,   650,  6,  6, 12, 12, 0,  6,  6, 12,  6, 0, 12,  6, cTop, cFront, cSide);
            drawUvBox(-1050, 1100, -2650, 1050, 2900,  -850, 40, 12, 48, 20, 32, 12, 40, 20, 40, 4, 48, 12, cTop, cFront, cSide);
            const v16 ls = (v16)(legSwing >> 4);
            static const int16_t LEG_Z[4] = { -700, -100, 500, 1100 };
            for (int k = 0; k < 4; k++) {
                const v16 dz = (v16)((k & 1) ? ls : -ls);
                const v16 z0 = (v16)(LEG_Z[k] - 200 + dz);
                const v16 z1 = (v16)(LEG_Z[k] + 200 + dz);
                drawUvBox(-3100, 0, z0, -900, 1450, z1, 18, 0, 34, 4, 18, 0, 34, 4, 18, 0, 34, 4, cTop, cFront, cSide);
                drawUvBox(  900, 0, (v16)(LEG_Z[k] - 200 - dz), 3100, 1450, (v16)(LEG_Z[k] + 200 - dz), 18, 0, 34, 4, 18, 0, 34, 4, 18, 0, 34, 4, cTop, cFront, cSide);
            }
        } else if (m.type == MOB_BOOMER) {
            // Boomer (64x32): mossy stalker with glowing core & 4 short feet (swells & flashes during fuse!)
            const v16 sw = (v16)(m.fuseTimer * 18);
            const v16 ls = (v16)(legSwing >> 3);
            drawUvBox((v16)(-950 - sw), 1600, (v16)(-550 - sw), (v16)(950 + sw), (v16)(5000 + sw), (v16)(550 + sw),
                      20, 20, 28, 32, 16, 20, 20, 32, 20, 16, 28, 20, cTop, cFront, cSide);
            drawUvBox((v16)(-1000 - sw), (v16)(5000 + sw), (v16)(-1000 - sw), (v16)(1000 + sw), (v16)(7000 + sw * 2), (v16)(1000 + sw),
                      8, 8, 16, 16, 0, 8, 8, 16, 8, 0, 16, 8, cTop, cFront, cSide);
            drawUvBox(-950, 0, (v16)(-1250 + ls), -150, 1650, (v16)(-450 + ls), 4, 20, 8, 26, 0, 20, 4, 26, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox( 150, 0, (v16)(-1250 - ls),  950, 1650, (v16)(-450 - ls), 4, 20, 8, 26, 0, 20, 4, 26, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox(-950, 0, (v16)(  450 - ls), -150, 1650, (v16)( 1250 - ls), 4, 20, 8, 26, 0, 20, 4, 26, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox( 150, 0, (v16)(  450 + ls),  950, 1650, (v16)( 1250 + ls), 4, 20, 8, 26, 0, 20, 4, 26, 4, 16, 8, 20, cTop, cFront, cSide);
        } else if (m.type == MOB_SETTLER) {
            // Village Settler (64x32): cozy craftsman tunic, emerald apron, folded arms, straw cap!
            const v16 ls = (v16)(legSwing >> 3);
            drawUvBox(-860, 0, (v16)(-420 + ls), -100, 2850, (v16)(420 + ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox( 100, 0, (v16)(-420 - ls),  860, 2850, (v16)(420 - ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox(-1020, 2850, -560, 1020, 5600, 560, 20, 20, 28, 32, 16, 20, 20, 32, 20, 16, 28, 20, cTop, cFront, cSide);
            drawUvBox(-1000, 5600, -1000, 1000, 7550, 1000, 8, 8, 16, 16, 0, 8, 8, 16, 8, 0, 16, 8, cTop, cFront, cSide);
            // Relaxed craftsman arms (slightly angled forward)
            drawUvBox(-1620, 3400, -900, -1020, 5400, 350, 44, 20, 48, 32, 40, 20, 44, 32, 44, 16, 48, 20, cTop, cFront, cSide);
            drawUvBox( 1020, 3400, -900,  1620, 5400, 350, 44, 20, 48, 32, 40, 20, 44, 32, 44, 16, 48, 20, cTop, cFront, cSide);
        } else if (m.type == MOB_SENTINEL) {
            // Stone Sentinel / Iron Village Guardian (64x32): towering 2.4-block forged-iron body, broad shoulders & heavy arms!
            const v16 ls = (v16)(legSwing >> 3);
            drawUvBox(-1250, 0, (v16)(-550 + ls), -250, 3700, (v16)(550 + ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox(  250, 0, (v16)(-550 - ls), 1250, 3700, (v16)(550 - ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 16, 8, 20, cTop, cFront, cSide);
            // Broad forged-iron chestplate & narrower waist
            drawUvBox(-1150, 3700, -650, 1150, 4900, 650, 20, 26, 28, 32, 16, 26, 20, 32, 20, 16, 28, 20, cTop, cFront, cSide);
            drawUvBox(-1750, 4900, -950, 1750, 7700, 950, 20, 20, 28, 28, 16, 20, 20, 28, 20, 16, 28, 20, cTop, cFront, cSide);
            // Carved iron head
            drawUvBox(-1050, 7700, -1050, 1050, 9800, 1050, 8, 8, 16, 16, 0, 8, 8, 16, 8, 0, 16, 8, cTop, cFront, cSide);
            // Long swinging guardian pillar arms
            const v16 as = (v16)(-(legSwing >> 3));
            drawUvBox(-2650, 2200, (v16)(-550 + as), -1750, 7500, (v16)(550 + as), 44, 20, 48, 32, 40, 20, 44, 32, 44, 16, 48, 20, cTop, cFront, cSide);
            drawUvBox( 1750, 2200, (v16)(-550 - as),  2650, 7500, (v16)(550 - as), 44, 20, 48, 32, 40, 20, 44, 32, 44, 16, 48, 20, cTop, cFront, cSide);
        } else if (m.type == MOB_DOG) {
            // Loyal Dog (classic 64x32 wolf.png UV layout): fluffy mane, torso, snout, pointed ears, tail & red collar when tamed!
            const v16 sitDrop = m.sitting ? (v16)-480 : (v16)0;
            const v16 ls = m.sitting ? (v16)0 : (v16)(legSwing >> 3);
            // Fluffy upper chest / mane
            drawUvBox(-950, (v16)(1500 + sitDrop), -1650, 950, (v16)(3200 + sitDrop), -300,
                      27, 6, 35, 13, 21, 6, 27, 13, 27, 0, 35, 6, cTop, cFront, cSide);
            // Slender back torso
            drawUvBox(-780, (v16)(1550 + sitDrop), -350, 780, (v16)(2950 + sitDrop), 1750,
                      24, 20, 30, 29, 18, 20, 24, 29, 24, 14, 30, 20, cTop, cFront, cSide);
            // Head + snout + pointed ears
            drawUvBox(-820, (v16)(1950 + sitDrop), -2950, 820, (v16)(3450 + sitDrop), -1550,
                      4, 4, 10, 10, 0, 4, 4, 10, 4, 0, 10, 4, cTop, cFront, cSide);
            drawUvBox(-440, (v16)(1950 + sitDrop), -3750, 440, (v16)(2600 + sitDrop), -2900,
                      4, 14, 7, 17, 0, 14, 4, 17, 4, 10, 7, 14, cTop, cFront, cSide);
            drawUvBox(-780, (v16)(3420 + sitDrop), -2300, -360, (v16)(4050 + sitDrop), -1900,
                      16, 14, 18, 16, 16, 14, 18, 16, 16, 14, 18, 16, cTop, cFront, cSide);
            drawUvBox( 360, (v16)(3420 + sitDrop), -2300,  780, (v16)(4050 + sitDrop), -1900,
                      16, 14, 18, 16, 16, 14, 18, 16, 16, 14, 18, 16, cTop, cFront, cSide);
            // Tail (raised cheerfully higher when tamed!)
            const v16 tailY0 = (v16)((m.tamed ? 2150 : 1550) + sitDrop);
            const v16 tailY1 = (v16)((m.tamed ? 2950 : 2450) + sitDrop);
            drawUvBox(-260, tailY0, 1700, 260, tailY1, 2950,
                      11, 20, 13, 28, 9, 20, 11, 28, 11, 18, 13, 20, cTop, cFront, cSide);
            // Four agile legs
            drawUvBox(-760, 0, (v16)(-1350 + ls), -280, (v16)(1580 + sitDrop), (v16)(-850 + ls), 2, 20, 4, 28, 0, 20, 2, 28, 2, 18, 4, 20, cTop, cFront, cSide);
            drawUvBox( 280, 0, (v16)(-1350 - ls),  760, (v16)(1580 + sitDrop), (v16)(-850 - ls), 2, 20, 4, 28, 0, 20, 2, 28, 2, 18, 4, 20, cTop, cFront, cSide);
            drawUvBox(-660, 0, (v16)(  950 - ls), -180, (v16)(1580 + sitDrop), (v16)(1450 - ls), 2, 20, 4, 28, 0, 20, 2, 28, 2, 18, 4, 20, cTop, cFront, cSide);
            drawUvBox( 180, 0, (v16)(  950 + ls),  660, (v16)(1580 + sitDrop), (v16)(1450 + ls), 2, 20, 4, 28, 0, 20, 2, 28, 2, 18, 4, 20, cTop, cFront, cSide);
            // Bright red collar ring when tamed!
            if (m.tamed) {
                glBindTexture(0, 0);
                const u16 colTop = RGB15(30, 5, 5);
                const u16 colSid = RGB15(24, 3, 3);
                drawUvBox(-980, (v16)(1850 + sitDrop), -1760, 980, (v16)(3260 + sitDrop), -1420,
                          0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, colTop, colTop, colSid);
            }
        } else {
            // Zombie & Ember Pigman (64x32): classic biped skin UVs!
            const v16 ls = (v16)(legSwing >> 3);
            drawUvBox(-900, 0, (v16)(-450 + ls), -100, 2900, (v16)(450 + ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox( 100, 0, (v16)(-450 - ls),  900, 2900, (v16)(450 - ls), 4, 20, 8, 32, 0, 20, 4, 32, 4, 16, 8, 20, cTop, cFront, cSide);
            drawUvBox(-1000, 2900, -550, 1000, 5600, 550, 20, 20, 28, 32, 16, 20, 20, 32, 20, 16, 28, 20, cTop, cFront, cSide);
            drawUvBox(-1000, 5600, -1000, 1000, 7500, 1000, 8, 8, 16, 16, 0, 8, 8, 16, 8, 0, 16, 8, cTop, cFront, cSide);
            drawUvBox(-1700, 4700, -2400, -1000, 5500, 400, 44, 20, 48, 32, 40, 20, 44, 32, 44, 16, 48, 20, cTop, cFront, cSide);
            drawUvBox( 1000, 4700, -2400,  1700, 5500, 400, 44, 20, 48, 32, 40, 20, 44, 32, 44, 16, 48, 20, cTop, cFront, cSide);
        }
        glPopMatrix(1);
    }
}
