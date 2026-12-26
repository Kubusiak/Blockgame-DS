#include "world/ProjectileManager.h"
#include "world/World.h"
#include "world/Block.h"
#include "world/MobManager.h"
#include "player/Player.h"
#include "player/Inventory.h"
#include "audio/Sfx.h"

namespace {
    struct Arrow {
        bool     active  = false;
        bool     stuck   = false;
        bool     fromMob = false;
        fx::fx32 x = 0, y = 0, z = 0;
        fx::fx32 vx = 0, vy = 0, vz = 0;
        int8_t   damage = 4;
        uint16_t life   = 0;
    };

    Arrow s_arrows[ProjectileManager::MAX_ARROWS];
}

void ProjectileManager::clear() {
    for (int i = 0; i < MAX_ARROWS; i++) s_arrows[i] = Arrow{};
}

void ProjectileManager::spawnArrow(fx::fx32 x, fx::fx32 y, fx::fx32 z,
                                   fx::fx32 dirX, fx::fx32 dirY, fx::fx32 dirZ,
                                   int chargeTicks, bool fromMob) {
    int slot = -1;
    uint16_t oldest = 0;
    for (int i = 0; i < MAX_ARROWS; i++) {
        if (!s_arrows[i].active) { slot = i; break; }
        if (s_arrows[i].life >= oldest) { oldest = s_arrows[i].life; slot = i; }
    }
    if (slot < 0) return;

    const int ch = fx::clamp(chargeTicks, 2, 20);
    // Speed scales from ~0.45 to ~1.55 blocks/tick; damage scales from 3 to 9 (TU5 bow charge!)
    const fx::fx32 spd = fromMob ? 3600 : (1800 + (ch * 230));
    Arrow& a = s_arrows[slot];
    a.active  = true;
    a.stuck   = false;
    a.fromMob = fromMob;
    a.x = x + (dirX >> 2);
    a.y = y + (dirY >> 2);
    a.z = z + (dirZ >> 2);
    a.vx = fx::mul(dirX, spd);
    a.vy = fx::mul(dirY, spd) + (fromMob ? 240 : 120);
    a.vz = fx::mul(dirZ, spd);
    a.damage = fromMob ? 3 : (int8_t)(3 + (ch * 6) / 20);
    a.life = 0;
}

void ProjectileManager::tick(const World& world, Player& player, Inventory& inv) {
    for (int i = 0; i < MAX_ARROWS; i++) {
        Arrow& a = s_arrows[i];
        if (!a.active) continue;
        if (++a.life > 240) { a.active = false; continue; }
        if (a.stuck) continue;

        // Gravity + light air drag
        a.vy -= 190;
        a.vx = (a.vx * 4050) >> 12;
        a.vz = (a.vz * 4050) >> 12;

        // 2 sub-steps per tick so fast arrows never tunnel through mobs, player, or thin walls
        for (int s = 0; s < 2; s++) {
            a.x += (a.vx >> 1);
            a.y += (a.vy >> 1);
            a.z += (a.vz >> 1);

            if (a.fromMob) {
                // Skeleton arrow hitting player!
                if (!player.creative &&
                    fx::abs(a.x - player.x) <= 1650 && fx::abs(a.z - player.z) <= 1650 &&
                    a.y >= player.y && a.y <= player.y + 7300) {
                    player.applyDamage(a.damage, false, &inv, DEATH_SKELETON);
                    a.active = false;
                    break;
                }
            } else {
                bool hitMob = false;
                MobManager::hitPoint(a.x, a.y, a.z, a.damage, hitMob);
                if (hitMob) {
                    a.active = false;
                    break;
                }
            }

            const uint8_t blk = world.getBlock(fx::floorToInt(a.x), fx::floorToInt(a.y), fx::floorToInt(a.z));
            if (Blocks::isSolid(blk)) {
                a.stuck = true;
                a.vx = a.vy = a.vz = 0;
                Sfx::blockPlace(BLK_PLANKS);
                break;
            }
        }
    }
}

void ProjectileManager::drawAll() {
    glBindTexture(0, 0);
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(34));

    for (int i = 0; i < MAX_ARROWS; i++) {
        const Arrow& a = s_arrows[i];
        if (!a.active) continue;
        glPushMatrix();
        glTranslate3f32(a.x, a.y, a.z);
        const v16 len = 1400, w = 130;
        // Shaft (wood brown) + tip (bright steel) + fletching (white)
        glColor(RGB15(20, 14, 7));
        glBegin(GL_QUADS);
        glVertex3v16(-w, -w, -len); glVertex3v16(w, -w, -len); glVertex3v16(w, w, len); glVertex3v16(-w, w, len);
        glVertex3v16(-len, -w, -w); glVertex3v16(len, -w, -w); glVertex3v16(len, w, w); glVertex3v16(-len, w, w);
        glEnd();
        glColor(RGB15(29, 29, 30));
        glBegin(GL_QUADS);
        glVertex3v16(-200, -200, 0); glVertex3v16(200, -200, 0); glVertex3v16(200, 200, 0); glVertex3v16(-200, 200, 0);
        glEnd();
        glPopMatrix(1);
    }
}
