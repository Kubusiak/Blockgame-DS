#ifndef WORLD_WORLDSAVE_H
#define WORLD_WORLDSAVE_H

#include <stddef.h>
#include <stdint.h>
#include "world/WorldGen.h"

class Chunk;
class World;
class Player;
class Inventory;

struct WorldSlotMeta {
    bool      used         = false;
    int       slot         = -1;
    char      name[24]     = {};
    uint32_t  seed         = 0;
    WorldSize worldSize    = WS_CLASSIC_128;
    WorldType worldType    = WT_DEFAULT;
    bool      creative     = false;
    bool      achDisabled  = false;  // permanently true if Creative / Host Privileges / Superflat
    uint32_t  worldTime    = 6000;   // starts at bright morning (0..23999)
    uint8_t   dimension    = 0;      // 0 = Overworld, 1 = Nether
};

// Lightweight SD/DLDI persistence under /mclceds/worlds/w0..w7.
// Uses compact RLE chunk files so only player-modified chunks touch disk (zero extra RAM pool).
namespace WorldSave {
    static constexpr int MAX_SLOTS = 8;

    // Initializes SD root folder (<sdDevice>:/Blockgame/) and all game subfolders (worlds, textures, skins, mods, music, sfx).
    void init(bool fatReady, const char* sdRootPrefix = nullptr);
    bool isAvailable();

    // Builds an absolute SD-root path inside <sdDevice>:/Blockgame/ (e.g. subPath = "textures/terrain.png").
    void buildPath(char* out, size_t cap, const char* subPath = nullptr);

    // Scans w0..w7 and returns count of populated slots into outList[0..MAX_SLOTS-1].
    int  listWorlds(WorldSlotMeta* outList, int maxOut);

    // Allocates a free slot directory (0..MAX_SLOTS-1) and fills default name. Returns -1 if full or no SD.
    int  allocateFreeSlot(WorldType type, WorldSize size, char* outName, int nameCap);

    // Removes a saved world directory and all its chunk files.
    bool deleteSlot(int slot);

    // Saves/loads level.dat (world metadata, player position/angles/health, full 40-slot inventory).
    bool saveLevel(int slot, const char* name, const World& world, const Player& player,
                   const Inventory& inv, int selectedSlot);
    bool loadLevel(int slot, WorldSlotMeta& outMeta, Player& player, Inventory& inv, int& outSelectedSlot);

    // Saves/loads a single 8x128x8 chunk using RLE compression (returns false if chunk not saved on disk).
    bool saveChunk(int slot, const Chunk& chunk, uint8_t dimension = 0);
    bool loadChunk(int slot, Chunk& chunk, uint8_t dimension = 0);

    // Loads saved tamed animals (Dogs, etc.) for a world slot & dimension into MobManager.
    bool loadPets(int slot, uint8_t dimension = 0);
}

#endif
