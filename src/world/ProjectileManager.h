#ifndef WORLD_PROJECTILEMANAGER_H
#define WORLD_PROJECTILEMANAGER_H

#include <nds.h>
#include <stdint.h>
#include "core/FixedMath.h"

class World;
class Player;
class Inventory;

// Lightweight fixed-pool TU5 3D arrow physics (max 8 active arrows, <320 B RAM, zero heap allocs).
namespace ProjectileManager {
    static constexpr int MAX_ARROWS = 8;

    void clear();
    void spawnArrow(fx::fx32 x, fx::fx32 y, fx::fx32 z,
                    fx::fx32 dirX, fx::fx32 dirY, fx::fx32 dirZ,
                    int chargeTicks, bool fromMob = false);
    void tick(const World& world, Player& player, Inventory& inv);
    void drawAll();
}

#endif
