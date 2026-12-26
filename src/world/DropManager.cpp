#include "world/DropManager.h"
#include "world/World.h"
#include "world/Block.h"
#include "player/Player.h"
#include "video/AtlasGen.h"
#include "audio/Sfx.h"
#include "ui/Achievements.h"

namespace {
    struct DroppedItem {
        bool      active = false;
        ItemStack stack  = { BLK_AIR, 0, 0, 0 };
        fx::fx32  x = 0, y = 0, z = 0;
        fx::fx32  vx = 0, vy = 0, vz = 0;
        uint16_t  age = 0;
        uint8_t   pickupDelay = 0;
    };

    DroppedItem s_drops[DropManager::MAX_DROPS];
    uint32_t    s_rng = 0x51A7BEEFu;

    uint32_t nextRand() {
        s_rng ^= s_rng << 13;
        s_rng ^= s_rng >> 17;
        s_rng ^= s_rng << 5;
        return s_rng;
    }

    inline u16 litTint(int shade31, uint16_t tile) {
        (void)tile;
        const int c = fx::clamp(shade31, 5, 31);
        return RGB15(c, c, c);
    }

    bool isSolidAt(const World& w, fx::fx32 x, fx::fx32 y, fx::fx32 z) {
        const int bx = fx::floorToInt(x);
        const int by = fx::floorToInt(y);
        const int bz = fx::floorToInt(z);
        const uint8_t b = w.getBlock(bx, by, bz);
        if ((b == BLK_FENCE_GATE || b == BLK_DOOR) && (w.getMeta(bx, by, bz) & 1u)) return false;
        return Blocks::isSolid(b);
    }
}

void DropManager::clear() {
    for (int i = 0; i < MAX_DROPS; i++) s_drops[i] = DroppedItem{};
}

int DropManager::activeCount() {
    int n = 0;
    for (int i = 0; i < MAX_DROPS; i++) if (s_drops[i].active) n++;
    return n;
}

void DropManager::spawn(fx::fx32 x, fx::fx32 y, fx::fx32 z, const ItemStack& stack,
                        bool tossed, fx::fx32 dirX, fx::fx32 dirY, fx::fx32 dirZ) {
    if (stack.empty()) return;

    // 1. Try merging with a nearby identical stackable drop (keeps world tidy & 30 FPS rock-solid!)
    const uint8_t maxS = Blocks::info(stack.id).maxStack;
    if (!tossed && maxS > 1 && Blocks::maxDurability(stack.id) == 0) {
        for (int i = 0; i < MAX_DROPS; i++) {
            DroppedItem& d = s_drops[i];
            if (!d.active) continue;
            if (d.stack.id == stack.id && d.stack.meta == stack.meta && d.stack.count < maxS) {
                if (fx::abs(d.x - x) < 6144 && fx::abs(d.y - y) < 6144 && fx::abs(d.z - z) < 6144) {
                    const int space = maxS - d.stack.count;
                    if (stack.count <= space) {
                        d.stack.count = (uint8_t)(d.stack.count + stack.count);
                        d.age = 0;
                        return;
                    }
                }
            }
        }
    }

    // 2. Pick free slot (or recycle oldest drop if pool is full)
    int slot = -1;
    uint16_t oldest = 0;
    for (int i = 0; i < MAX_DROPS; i++) {
        if (!s_drops[i].active) { slot = i; break; }
        if (s_drops[i].age >= oldest) { oldest = s_drops[i].age; slot = i; }
    }
    if (slot < 0) return;

    DroppedItem& d = s_drops[slot];
    d.active = true;
    d.stack  = stack;
    d.x = x; d.y = y; d.z = z;
    d.age = 0;

    if (tossed) {
        d.vx = (dirX * 920) >> 12;
        d.vy = ((dirY * 720) >> 12) + 460;
        d.vz = (dirZ * 920) >> 12;
        d.pickupDelay = 25;   // 1.25 s before you can re-grab what you threw
    } else {
        // Authentic gentle BlockCraftDS pop-out hop with slight random horizontal scatter
        const int rx = (int)(nextRand() & 511u) - 256;
        const int rz = (int)(nextRand() & 511u) - 256;
        d.vx = rx;
        d.vy = 620 + (int)(nextRand() & 127u);
        d.vz = rz;
        d.pickupDelay = 8;    // 0.4 s pop visibility before magnetic pickup!
    }
}

void DropManager::spawnAtBlock(int bx, int by, int bz, uint8_t itemId, uint8_t count, uint8_t meta) {
    if (itemId == BLK_AIR || count == 0) return;
    ItemStack st = { itemId, count, meta, 0 };
    spawn(fx::fromInt(bx) + fx::HALF, fx::fromInt(by) + 1600, fx::fromInt(bz) + fx::HALF, st, false);
}

bool DropManager::tick(const World& world, const Player& player, Inventory& inv) {
    bool pickedAny = false;
    const fx::fx32 targetY = player.y + 2800;

    for (int i = 0; i < MAX_DROPS; i++) {
        DroppedItem& d = s_drops[i];
        if (!d.active) continue;

        if (++d.age > 6000u || d.y < fx::fromInt(1)) {
            d.active = false;
            continue;
        }
        if (d.pickupDelay > 0) d.pickupDelay--;

        // Despawn if > 36 blocks from player
        const int distX = fx::abs(d.x - player.x) >> 12;
        const int distZ = fx::abs(d.z - player.z) >> 12;
        if (distX > 36 || distZ > 36) {
            d.active = false;
            continue;
        }

        // Magnetic pickup toward player when close & delay expired
        if (d.pickupDelay == 0 && player.health > 0) {
            const fx::fx32 dx = player.x - d.x;
            const fx::fx32 dy = targetY  - d.y;
            const fx::fx32 dz = player.z - d.z;
            const int adx = fx::abs(dx), ady = fx::abs(dy), adz = fx::abs(dz);
            if (adx < 7200 && ady < 6800 && adz < 7200) {
                // Pull smoothly toward player
                d.x += (dx >> 2);
                d.y += (dy >> 2);
                d.z += (dz >> 2);
                if (adx < 3200 && ady < 3600 && adz < 3200) {
                    if (inv.addStack(d.stack)) {
                        if (d.stack.id == BLK_LOG) Achievements::unlock(ACH_GETTING_WOOD);
                        Sfx::itemPickup();
                        d.active = false;
                        pickedAny = true;
                        continue;
                    }
                }
                continue;
            }
        }

        // Gravity & simple solid block collision
        d.vy -= 170;
        if (d.vy < -2400) d.vy = -2400;

        const fx::fx32 nx = d.x + d.vx;
        if (!isSolidAt(world, nx, d.y + 400, d.z)) d.x = nx;
        else d.vx = 0;

        const fx::fx32 nz = d.z + d.vz;
        if (!isSolidAt(world, d.x, d.y + 400, nz)) d.z = nz;
        else d.vz = 0;

        const fx::fx32 ny = d.y + d.vy;
        if (!isSolidAt(world, d.x, ny, d.z)) {
            d.y = ny;
            // Air drag
            d.vx = (d.vx * 3850) >> 12;
            d.vz = (d.vz * 3850) >> 12;
        } else {
            if (d.vy < 0) {
                d.y = fx::fromInt(fx::floorToInt(ny) + 1) + 64;
            }
            d.vy = 0;
            // Ground friction
            d.vx = (d.vx * 2600) >> 12;
            d.vz = (d.vz * 2600) >> 12;
        }
    }
    return pickedAny;
}

void DropManager::drawAll(const World& world) {
    bool any = false;
    for (int i = 0; i < MAX_DROPS; i++) if (s_drops[i].active) { any = true; break; }
    if (!any) return;

    for (int i = 0; i < MAX_DROPS; i++) {
        const DroppedItem& d = s_drops[i];
        if (!d.active) continue;

        const int gx = fx::floorToInt(d.x);
        const int gy = fx::floorToInt(d.y);
        const int gz = fx::floorToInt(d.z);
        const int effSky = (world.getSkyLight(gx, gy, gz) * world.skyLightScale()) / 15;
        const int blkL   = world.getBlockLight(gx, gy, gz);
        const int shade  = 9 + ((fx::maxVal(effSky, blkL) * 22) / 15);

        // Classic BlockCraftDS gentle vertical bob + steady Y spin
        const int phase = (int)(((uint32_t)d.age * 420u + (uint32_t)i * 4096u) & 0x7FFFu);
        const fx::fx32 bob = 700 + ((sinLerp((s16)phase) * 320) >> 12);
        const s16 rotY = (s16)(((uint32_t)d.age * 280u + (uint32_t)i * 2048u) & 0x7FFFu);

        glPushMatrix();
        glTranslate3f32(d.x, d.y + bob, d.z);
        glRotateYi(rotY);

        const ItemInfo& inf = Blocks::info(d.stack.id);
        if (Atlas::isCubeBlock(d.stack.id)) {
            // Spinning 3D mini-cube (0.28 blocks wide) using built-in CC0 terrain.png!
            glBindTexture(0, Atlas::textureId());
            glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FOG | POLY_ID(35));

            const v16 s = 560;
            auto faceQuad = [&](uint16_t tile, int mult,
                                v16 ax, v16 ay, v16 az, v16 bx, v16 by, v16 bz,
                                v16 cx, v16 cy, v16 cz, v16 dx, v16 dy, v16 dz) {
                const int idx = (int)(tile & 0xFFu);
                const int u0 = (idx & 15) * 16, v0 = (idx >> 4) * 16;
                const t16 tu0 = (t16)(inttot16(u0) + 1), tv0 = (t16)(inttot16(v0) + 1);
                const t16 tu1 = (t16)(inttot16(u0 + 16) - 1), tv1 = (t16)(inttot16(v0 + 16) - 1);
                glColor(litTint((shade * mult) / 31, tile));
                glBegin(GL_QUADS);
                glTexCoord2t16(tu0, tv1); glVertex3v16(ax, ay, az);
                glTexCoord2t16(tu1, tv1); glVertex3v16(bx, by, bz);
                glTexCoord2t16(tu1, tv0); glVertex3v16(cx, cy, cz);
                glTexCoord2t16(tu0, tv0); glVertex3v16(dx, dy, dz);
                glEnd();
            };
            faceQuad(inf.tileTop,    31, -s,  s,  s,   s,  s,  s,   s,  s, -s,  -s,  s, -s);   // +Y
            faceQuad(inf.tileBottom, 18, -s, -s, -s,   s, -s, -s,   s, -s,  s,  -s, -s,  s);   // -Y
            faceQuad(inf.tileSide,   26, -s, -s,  s,   s, -s,  s,   s,  s,  s,  -s,  s,  s);   // +Z
            faceQuad(inf.tileSide,   26,  s, -s, -s,  -s, -s, -s,  -s,  s, -s,   s,  s, -s);   // -Z
            faceQuad(inf.tileSide,   21,  s, -s,  s,   s, -s, -s,   s,  s, -s,   s,  s,  s);   // +X
            faceQuad(inf.tileSide,   21, -s, -s, -s,  -s, -s,  s,  -s,  s,  s,  -s,  s, -s);   // -X
        } else {
            // Spinning textured item / tool / plant / torch sprite (double-sided)
            const uint16_t tile = inf.tileSide;
            glBindTexture(0, Atlas::isItemsTile(tile) ? Atlas::itemsTextureId() : Atlas::textureId());
            glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(35));

            const int idx = (int)(tile & 0xFFu);
            const int u0 = (idx & 15) * 16, v0 = (idx >> 4) * 16;
            const t16 tu0 = (t16)(inttot16(u0) + 1), tv0 = (t16)(inttot16(v0) + 1);
            const t16 tu1 = (t16)(inttot16(u0 + 16) - 1), tv1 = (t16)(inttot16(v0 + 16) - 1);
            const v16 s = 820;
            glColor(litTint(shade, tile));
            glBegin(GL_QUADS);
            glTexCoord2t16(tu0, tv1); glVertex3v16(-s, -s, 0);
            glTexCoord2t16(tu1, tv1); glVertex3v16( s, -s, 0);
            glTexCoord2t16(tu1, tv0); glVertex3v16( s,  s, 0);
            glTexCoord2t16(tu0, tv0); glVertex3v16(-s,  s, 0);
            glEnd();
        }
        glPopMatrix(1);
    }
}
