#ifndef WORLD_BLOCKENTITIES_H
#define WORLD_BLOCKENTITIES_H

#include <stdint.h>
#include "player/Inventory.h"

struct ChestEntity {
    static constexpr int SLOTS = 18;
    bool      used = false;
    int16_t   x = 0, y = 0, z = 0;
    ItemStack items[SLOTS];
};

struct FurnaceEntity {
    static constexpr uint16_t COOK_TICKS = 100;   // 5 seconds at 20 TPS
    bool      used = false;
    int16_t   x = 0, y = 0, z = 0;
    ItemStack input;
    ItemStack fuel;
    ItemStack output;
    uint16_t  burnTime = 0;
    uint16_t  burnMax  = 0;
    uint16_t  cookTime = 0;
};

// Fixed-size pool of interactive chests (16) and furnaces (8) — total ~1.4 KB RAM, zero heap allocations.
namespace BlockEntities {
    static constexpr int MAX_CHESTS   = 16;
    static constexpr int MAX_FURNACES = 8;

    void clear();
    ChestEntity*   getOrCreateChest(int x, int y, int z, bool* outCreated = nullptr);
    FurnaceEntity* getOrCreateFurnace(int x, int y, int z);
    void           removeAt(int x, int y, int z);

    // Returns output item id if inputId can be smelted, else BLK_AIR.
    uint8_t smeltResult(uint8_t inputId);
    // Returns burn duration in ticks if fuelId can fuel a furnace, else 0.
    uint16_t fuelTicks(uint8_t fuelId);

    // Advances all active furnaces by 1 tick (20 TPS). Returns true if any furnace state changed.
    bool tickFurnaces();

    // Persistence helpers (called by WorldSave)
    bool saveToFile(const char* path);
    bool loadFromFile(const char* path);
}

#endif
