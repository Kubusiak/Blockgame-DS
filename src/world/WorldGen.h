#ifndef WORLD_WORLDGEN_H
#define WORLD_WORLDGEN_H

#include <stdint.h>

class Chunk;
class World;
struct ChestEntity;

// Authentic LCE world size presets (bounded worlds surrounded by ocean + border, or infinite)
enum WorldSize : uint8_t {
    WS_CLASSIC_128 = 0,   // 16 x 16 chunks (128 x 128 blocks, Classic DS LCE)
    WS_MEDIUM_256  = 1,   // 32 x 32 chunks (256 x 256 blocks)
    WS_INFINITE    = 2    // Unbounded
};

enum WorldType : uint8_t {
    WT_DEFAULT   = 0,
    WT_SUPERFLAT = 1
};

enum StructureKind : uint8_t {
    STRUCT_NONE = 0,
    STRUCT_VILLAGE,
    STRUCT_WATCHTOWER,
    STRUCT_SHRINE,
    STRUCT_RUINED_PORTAL
};

struct StructureSite {
    StructureKind kind;
    int16_t       cx, baseY, cz;
    int16_t       radius;
};

namespace WorldGen {
    constexpr int SEA_LEVEL = 42;
    constexpr int MAX_STRUCTURES = 4;

    int  worldHalfLimitBlocks(WorldSize sz);   // 0 = infinite
    bool isInsideWorld(int gx, int gz, WorldSize sz);

    // Pure integer deterministic terrain generator (zero software floats). dimension: 0=Overworld, 1=Nether.
    void generateChunk(Chunk& c, uint32_t seed, WorldSize size, WorldType type, uint8_t dimension = 0);

    // Returns deterministic Overworld structure sites (Village, Watchtower, Shrine, Ruined Portal) for this seed.
    int  getStructures(uint32_t seed, WorldSize size, WorldType type, StructureSite* outSites, int maxSites);

    // Returns the nearest structure kind if (gx, gz) is within its radius (+extraPad), else STRUCT_NONE.
    StructureKind findStructureAt(int gx, int gz, uint32_t seed, WorldSize size, WorldType type, int extraPad = 0, StructureSite* outSite = nullptr);

    // Populates a newly opened structure loot chest deterministically if (bx, by, bz) sits inside a structure!
    void populateStructureChest(int bx, int by, int bz, uint32_t seed, WorldSize size, WorldType type, ChestEntity& chest);

    // Returns deterministic spawn Y for (gx, gz).
    int  estimateSurfaceY(int gx, int gz, uint32_t seed, WorldSize size, WorldType type);
    // Spirals outward from (0, 0) to guarantee a dry-land spawn above sea level inside world bounds.
    void findSafeDrySpawn(uint32_t seed, WorldSize size, WorldType type, int& outX, int& outY, int& outZ);

    // Places an optional starter Bonus Chest + 4 surrounding Torches beside the new-world spawn point.
    void spawnBonusChest(World& world, int sx, int sy, int sz);
}

#endif
