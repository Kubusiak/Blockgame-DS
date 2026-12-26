#ifndef WORLD_DROPMANAGER_H
#define WORLD_DROPMANAGER_H

#include <nds.h>
#include <stdint.h>
#include "core/FixedMath.h"
#include "player/Inventory.h"

class World;
class Player;

// Fixed-pool 3D dropped item entity manager for 4 MB Nintendo DS (<1.5 KB RAM, 0 heap allocs, 0 extra VRAM).
// Spawns spinning, gently bobbing 3D mini-blocks / 2D item sprites on block break, mob kill, TNT blast, or Drop.
namespace DropManager {
    static constexpr int MAX_DROPS = 32;

    void clear();

    // Spawn a dropped item stack at a 3D world position (Q12 fixed-point).
    void spawn(fx::fx32 x, fx::fx32 y, fx::fx32 z, const ItemStack& stack,
               bool tossed = false, fx::fx32 dirX = 0, fx::fx32 dirY = 0, fx::fx32 dirZ = 0);

    // Convenience overload for spawning a block/item drop at block coordinates (bx, by, bz).
    void spawnAtBlock(int bx, int by, int bz, uint8_t itemId, uint8_t count = 1, uint8_t meta = 0);

    // Physics, ground settling, magnetic pickup into Inventory. Returns true if player picked up an item!
    bool tick(const World& world, const Player& player, Inventory& inv);

    // Render all active dropped items in 3D (rotating mini-cubes for blocks, textured sprites for items).
    void drawAll(const World& world);

    int activeCount();
}

#endif
