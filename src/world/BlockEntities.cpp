#include "world/BlockEntities.h"
#include "world/Block.h"
#include <stdio.h>
#include <string.h>

namespace {
    constexpr uint32_t BE_MAGIC = 0x3145424Cu;   // "LBE1"
    ChestEntity   s_chests[BlockEntities::MAX_CHESTS];
    FurnaceEntity s_furnaces[BlockEntities::MAX_FURNACES];
}

void BlockEntities::clear() {
    for (int i = 0; i < MAX_CHESTS; i++) s_chests[i] = ChestEntity{};
    for (int i = 0; i < MAX_FURNACES; i++) s_furnaces[i] = FurnaceEntity{};
}

ChestEntity* BlockEntities::getOrCreateChest(int x, int y, int z, bool* outCreated) {
    if (outCreated) *outCreated = false;
    int freeIdx = -1;
    for (int i = 0; i < MAX_CHESTS; i++) {
        if (s_chests[i].used && s_chests[i].x == x && s_chests[i].y == y && s_chests[i].z == z) {
            return &s_chests[i];
        }
        if (!s_chests[i].used && freeIdx < 0) freeIdx = i;
    }
    if (freeIdx < 0) return nullptr;
    s_chests[freeIdx] = ChestEntity{};
    s_chests[freeIdx].used = true;
    s_chests[freeIdx].x = (int16_t)x;
    s_chests[freeIdx].y = (int16_t)y;
    s_chests[freeIdx].z = (int16_t)z;
    if (outCreated) *outCreated = true;
    return &s_chests[freeIdx];
}

FurnaceEntity* BlockEntities::getOrCreateFurnace(int x, int y, int z) {
    int freeIdx = -1;
    for (int i = 0; i < MAX_FURNACES; i++) {
        if (s_furnaces[i].used && s_furnaces[i].x == x && s_furnaces[i].y == y && s_furnaces[i].z == z) {
            return &s_furnaces[i];
        }
        if (!s_furnaces[i].used && freeIdx < 0) freeIdx = i;
    }
    if (freeIdx < 0) return nullptr;
    s_furnaces[freeIdx] = FurnaceEntity{};
    s_furnaces[freeIdx].used = true;
    s_furnaces[freeIdx].x = (int16_t)x;
    s_furnaces[freeIdx].y = (int16_t)y;
    s_furnaces[freeIdx].z = (int16_t)z;
    return &s_furnaces[freeIdx];
}

void BlockEntities::removeAt(int x, int y, int z) {
    for (int i = 0; i < MAX_CHESTS; i++) {
        if (s_chests[i].used && s_chests[i].x == x && s_chests[i].y == y && s_chests[i].z == z) {
            s_chests[i].used = false;
        }
    }
    for (int i = 0; i < MAX_FURNACES; i++) {
        if (s_furnaces[i].used && s_furnaces[i].x == x && s_furnaces[i].y == y && s_furnaces[i].z == z) {
            s_furnaces[i].used = false;
        }
    }
}

uint8_t BlockEntities::smeltResult(uint8_t inputId) {
    switch (inputId) {
        case BLK_IRON_ORE:     return ITM_IRON_INGOT;
        case BLK_GOLD_ORE:     return ITM_GOLD_INGOT;
        case BLK_SAND:         return BLK_GLASS;
        case BLK_COBBLE:       return BLK_STONE;
        case BLK_STONE_BRICKS: return BLK_CRACKED_BRICKS;
        case BLK_LOG:          return ITM_COAL;
        case BLK_CLAY:         return BLK_BRICKS;
        case ITM_PORK_RAW:     return ITM_PORK_COOKED;
        case ITM_BEEF_RAW:     return ITM_STEAK;
        case ITM_CHICKEN_RAW:  return ITM_CHICKEN_COOKED;
        default:               return BLK_AIR;
    }
}

uint16_t BlockEntities::fuelTicks(uint8_t fuelId) {
    switch (fuelId) {
        case ITM_LAVA_BUCKET: return 4000;
        case ITM_COAL:        return 800;
        case BLK_PLANKS:      return 150;
        case BLK_LOG:         return 150;
        case ITM_STICK:       return 50;
        default:              return 0;
    }
}

bool BlockEntities::tickFurnaces() {
    bool changed = false;
    for (int i = 0; i < MAX_FURNACES; i++) {
        FurnaceEntity& f = s_furnaces[i];
        if (!f.used) continue;

        const uint8_t res = f.input.empty() ? (uint8_t)BLK_AIR : smeltResult(f.input.id);
        const bool canOutput = (res != BLK_AIR) &&
                               (f.output.empty() || (f.output.id == res && f.output.count < Blocks::info(res).maxStack));

        if (f.burnTime > 0) {
            f.burnTime--;
            changed = true;
        }
        if (f.burnTime == 0 && canOutput && !f.fuel.empty()) {
            const uint16_t ft = fuelTicks(f.fuel.id);
            if (ft > 0) {
                f.burnTime = ft;
                f.burnMax  = ft;
                if (f.fuel.count > 1) f.fuel.count--;
                else f.fuel.clear();
                changed = true;
            }
        }
        if (f.burnTime > 0 && canOutput) {
            f.cookTime++;
            changed = true;
            if (f.cookTime >= FurnaceEntity::COOK_TICKS) {
                f.cookTime = 0;
                if (f.input.count > 1) f.input.count--;
                else f.input.clear();
                if (f.output.empty()) {
                    f.output.id = res; f.output.count = 1; f.output.meta = 0; f.output.flags = 0;
                } else {
                    f.output.count++;
                }
            }
        } else if (f.cookTime > 0) {
            f.cookTime = 0;
            changed = true;
        }
    }
    return changed;
}

bool BlockEntities::saveToFile(const char* path) {
    FILE* fp = fopen(path, "wb");
    if (!fp) return false;
    const uint32_t magic = BE_MAGIC;
    fwrite(&magic, 4, 1, fp);
    fwrite(s_chests, sizeof(s_chests), 1, fp);
    fwrite(s_furnaces, sizeof(s_furnaces), 1, fp);
    fclose(fp);
    return true;
}

bool BlockEntities::loadFromFile(const char* path) {
    clear();
    FILE* fp = fopen(path, "rb");
    if (!fp) return false;
    uint32_t magic = 0;
    if (fread(&magic, 4, 1, fp) != 1 || magic != BE_MAGIC) {
        fclose(fp);
        return false;
    }
    const bool ok = (fread(s_chests, sizeof(s_chests), 1, fp) == 1) &&
                    (fread(s_furnaces, sizeof(s_furnaces), 1, fp) == 1);
    fclose(fp);
    if (!ok) clear();
    return ok;
}
