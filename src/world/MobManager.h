#ifndef WORLD_MOBMANAGER_H
#define WORLD_MOBMANAGER_H

#include <nds.h>
#include <stdint.h>
#include "core/FixedMath.h"

class World;
class Player;
class Inventory;

enum MobType : uint8_t {
    MOB_PIG = 0,
    MOB_SHEEP,
    MOB_ZOMBIE,
    MOB_PIGMAN,
    MOB_COW,
    MOB_CHICKEN,
    MOB_SKELETON,
    MOB_SPIDER,
    MOB_BOOMER,
    MOB_SETTLER,
    MOB_SENTINEL,
    MOB_DOG,
    MOB_COUNT
};

struct Mob {
    bool     active = false;
    MobType  type   = MOB_PIG;
    fx::fx32 x = 0, y = 0, z = 0;
    fx::fx32 vx = 0, vy = 0, vz = 0;
    int16_t  yawBrads   = 0;
    int16_t  walkPhase  = 0;
    int8_t   health     = 10;
    uint8_t  hurtTimer  = 0;
    uint8_t  aiTimer    = 0;
    uint8_t  attackCd   = 0;
    uint8_t  fuseTimer  = 0;   // Boomer fuse countdown (>0 = hissing, swelling & flashing!)
    uint8_t  fleeTimer  = 0;   // >0: passive animal panicking & fleeing after being hit!
    uint8_t  tradeId    = 0;   // Random per-Settler profession & trade offer (0..7)
    bool     onGround   = false;
    bool     hostile    = false;
    bool     tamed      = false;   // Tamed loyal Dog (wears red collar, follows & defends player!)
    bool     sitting    = false;   // Tamed Dog sitting in place
};

// Fixed-pool 4 MB-friendly mob manager (max 12 mobs, ~0.6 KB RAM, zero heap allocations).
namespace MobManager {
    static constexpr int MAX_MOBS = 12;

    void clear();
    void tick(World& world, Player& player, Inventory* inv = nullptr);
    void drawAll(const World& world);

    // Ray-checks mobs in front of player; returns dropped ItemId (>0) if a mob was killed, else 0.
    // Supports TU5 critical hits (1.5x damage while falling) and sprint knockback (2x launch).
    uint8_t tryAttack(fx::fx32 eyeX, fx::fx32 eyeY, fx::fx32 eyeZ,
                      fx::fx32 dirX, fx::fx32 dirY, fx::fx32 dirZ,
                      int damage, bool& outHitMob, bool isCrit = false, bool isSprint = false);

    // Interactive Village Settler random bartering & Dog taming/feeding/sit toggle on [Use]!
    // Returns true if player interacted with a Settler or Dog (fills title, line1, line2 & iconItem for HUD card).
    bool tryInteractMob(fx::fx32 eyeX, fx::fx32 eyeY, fx::fx32 eyeZ,
                        fx::fx32 dirX, fx::fx32 dirY, fx::fx32 dirZ,
                        Inventory& inv, int selectedSlot, Player& player,
                        uint8_t& outIcon, char* outTitle, int titleCap,
                        char* outLine1, int line1Cap, char* outLine2, int line2Cap);

    // True if a wild (untamed) Dog is currently within 10 blocks of player (for Field Guide tip!)
    bool hasWildDogNear(fx::fx32 px, fx::fx32 pz);

    // Point collision check for TU5 3D arrows
    uint8_t hitPoint(fx::fx32 px, fx::fx32 py, fx::fx32 pz, int damage, bool& outHitMob);

    // Explosion area damage for TNT
    void damageArea(int cx, int cy, int cz, int radiusBlocks, int maxDamage);

    // Persistent SD card save/load for all tamed animals (Dogs, etc.), dimension-aware!
    bool saveTamedToFile(const char* path, uint8_t currentDim);
    bool loadTamedFromFile(const char* path, uint8_t currentDim);

    int activeCount();
}

#endif
