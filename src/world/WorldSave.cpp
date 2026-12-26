#include "world/WorldSave.h"
#include "world/BlockEntities.h"
#include "world/MobManager.h"
#include "world/Chunk.h"
#include "world/World.h"
#include "player/Player.h"
#include "player/Inventory.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>

namespace {
    constexpr uint32_t LEVEL_MAGIC = 0x3145434Cu;   // "LCE1"
    constexpr uint16_t LEVEL_VER   = 1;
    constexpr uint32_t CHUNK_MAGIC = 0x314B4843u;   // "CHK1"

    bool s_fatReady = false;
    char s_rootDir[32] = "fat:/Blockgame";

    struct LevelFileData {
        uint32_t  magic;
        uint16_t  version;
        uint16_t  flags;
        char      name[24];
        uint32_t  seed;
        uint8_t   worldSize;
        uint8_t   worldType;
        uint8_t   creative;
        uint8_t   selectedSlot;
        int32_t   playerX;
        int32_t   playerY;
        int32_t   playerZ;
        int32_t   yawBrads;
        int32_t   pitchBrads;
        int16_t   health;
        int16_t   armor;
        uint32_t  worldTime;
        uint8_t   dimension;
        uint8_t   reserved[3];
        ItemStack slots[Inventory::TOTAL_SLOTS];
    };

    void ensureDir(const char* path) {
        struct stat st;
        if (stat(path, &st) != 0) {
            mkdir(path, 0777);
        }
    }

    void slotDirPath(int slot, char* out, size_t cap) {
        snprintf(out, cap, "%s/worlds/w%d", s_rootDir, slot);
    }

    void levelFilePath(int slot, char* out, size_t cap) {
        snprintf(out, cap, "%s/worlds/w%d/level.dat", s_rootDir, slot);
    }

    void beFilePath(int slot, char* out, size_t cap) {
        snprintf(out, cap, "%s/worlds/w%d/be.dat", s_rootDir, slot);
    }

    void petsFilePath(int slot, char* out, size_t cap) {
        snprintf(out, cap, "%s/worlds/w%d/pets.dat", s_rootDir, slot);
    }

    void chunkFilePath(int slot, int cx, int cz, uint8_t dim, char* out, size_t cap) {
        // Unsigned hex coordinates keep filenames short (<= 16 chars) and negative-safe on FAT
        const uint16_t ux = (uint16_t)(cx & 0xFFFF);
        const uint16_t uz = (uint16_t)(cz & 0xFFFF);
        snprintf(out, cap, "%s/worlds/w%d/%c%04x%04x.chk", s_rootDir, slot, dim == 0 ? 'c' : 'n', (unsigned)ux, (unsigned)uz);
    }

    void ensureSubDir(const char* sub) {
        char p[64];
        WorldSave::buildPath(p, sizeof(p), sub);
        ensureDir(p);
    }

    void writeReadmeIfMissing() {
        char p[64];
        WorldSave::buildPath(p, sizeof(p), "README.txt");
        struct stat st;
        if (stat(p, &st) == 0) return;
        FILE* f = fopen(p, "wb");
        if (!f) return;
        static const char MSG[] =
            "Blockgame DS - SD Card Folder Structure\r\n"
            "=======================================\r\n\r\n"
            "/Blockgame/worlds/    - Unlimited saved worlds (w0, w1, w2, ...)\r\n"
            "/Blockgame/textures/  - Unzip any Minecraft 26.4 / 1.13..1.21 Resource Pack here!\r\n"
            "                        (e.g. /Blockgame/textures/assets/minecraft/textures/block/...)\r\n"
            "                        OR drop a named pack folder inside /Blockgame/textures/\r\n"
            "                        OR drop classic terrain.png, items.png, pig.png, etc.\r\n"
            "/Blockgame/skins/     - Drop Minecraft player skins (.png, 64x64 or 64x32)\r\n"
            "                        They appear automatically in the Skins menu!\r\n"
            "/Blockgame/music/     - Custom .mus tracks (menu1..2, calm1..4)\r\n"
            "/Blockgame/sfx/       - Custom sfx.pak override\r\n"
            "/Blockgame/mods/      - Mods folder (reserved for future mod support)\r\n";
        fwrite(MSG, 1, sizeof(MSG) - 1, f);
        fclose(f);
    }
}

void WorldSave::buildPath(char* out, size_t cap, const char* subPath) {
    if (!out || cap == 0) return;
    if (!subPath || !subPath[0]) {
        snprintf(out, cap, "%s", s_rootDir);
    } else {
        snprintf(out, cap, "%s/%s", s_rootDir, subPath);
    }
}

void WorldSave::init(bool fatReady, const char* sdRootPrefix) {
    s_fatReady = fatReady;
    if (!s_fatReady) return;

    // Extract pure SD device root (e.g. "fat:/" or "sd:/") even if ROM was launched from a subdirectory!
    if (sdRootPrefix && sdRootPrefix[0]) {
        const char* colon = strchr(sdRootPrefix, ':');
        if (colon) {
            size_t devLen = (size_t)(colon - sdRootPrefix) + 1;
            if (devLen > 12) devLen = 12;
            char dev[16];
            memcpy(dev, sdRootPrefix, devLen);
            dev[devLen] = '\0';
            snprintf(s_rootDir, sizeof(s_rootDir), "%s/Blockgame", dev);
        } else {
            snprintf(s_rootDir, sizeof(s_rootDir), "/Blockgame");
        }
    } else {
        snprintf(s_rootDir, sizeof(s_rootDir), "fat:/Blockgame");
    }

    ensureDir(s_rootDir);
    ensureSubDir("worlds");
    ensureSubDir("textures");
    ensureSubDir("skins");
    ensureSubDir("mods");
    ensureSubDir("music");
    ensureSubDir("sfx");
    writeReadmeIfMissing();
}

bool WorldSave::isAvailable() {
    return s_fatReady;
}

namespace {
    bool parseWorldDirSlot(const char* name, int& outSlot) {
        if (!name || (name[0] != 'w' && name[0] != 'W') || name[1] < '0' || name[1] > '9') return false;
        int val = 0;
        for (int i = 1; name[i]; i++) {
            if (name[i] < '0' || name[i] > '9') return false;
            if (val > 10000000) return false;
            val = val * 10 + (name[i] - '0');
        }
        outSlot = val;
        return true;
    }

    int cmpIntAsc(const void* a, const void* b) {
        const int ia = *(const int*)a;
        const int ib = *(const int*)b;
        return (ia < ib) ? -1 : (ia > ib ? 1 : 0);
    }
}

bool WorldSave::readWorldMeta(int slot, WorldSlotMeta& outMeta) {
    if (!s_fatReady || slot < 0) return false;
    char path[64];
    levelFilePath(slot, path, sizeof(path));
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    LevelFileData d;
    const size_t n = fread(&d, 1, sizeof(d), f);
    fclose(f);
    if (n != sizeof(d) || d.magic != LEVEL_MAGIC || d.version != LEVEL_VER) return false;

    outMeta.used        = true;
    outMeta.slot        = slot;
    memcpy(outMeta.name, d.name, sizeof(outMeta.name));
    outMeta.name[sizeof(outMeta.name) - 1] = '\0';
    outMeta.seed        = d.seed;
    outMeta.worldSize   = (WorldSize)(d.worldSize <= 2 ? d.worldSize : 0);
    outMeta.worldType   = (WorldType)(d.worldType <= 1 ? d.worldType : 0);
    outMeta.creative    = (d.creative != 0);
    outMeta.achDisabled = ((d.flags & 2u) != 0) || outMeta.creative || (outMeta.worldType == WT_SUPERFLAT);
    outMeta.worldTime   = d.worldTime;
    outMeta.dimension   = d.dimension;
    return true;
}

int WorldSave::listWorldSlotIds(int** outIds) {
    if (outIds) *outIds = nullptr;
    if (!s_fatReady || !outIds) return 0;

    char worldsDir[64];
    WorldSave::buildPath(worldsDir, sizeof(worldsDir), "worlds");
    DIR* dir = opendir(worldsDir);
    if (!dir) return 0;

    int* ids = nullptr;
    int count = 0;
    int cap = 0;

    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        int slot = -1;
        if (!parseWorldDirSlot(ent->d_name, slot)) continue;
        // Verify level.dat exists & has valid magic before adding to list
        char lp[64];
        levelFilePath(slot, lp, sizeof(lp));
        FILE* f = fopen(lp, "rb");
        if (!f) continue;
        uint32_t magic = 0;
        uint16_t ver = 0;
        const bool ok = (fread(&magic, 4, 1, f) == 1 && fread(&ver, 2, 1, f) == 1 &&
                         magic == LEVEL_MAGIC && ver == LEVEL_VER);
        fclose(f);
        if (!ok) continue;

        if (count >= cap) {
            const int newCap = (cap == 0) ? 16 : (cap * 2);
            int* grown = (int*)realloc(ids, (size_t)newCap * sizeof(int));
            if (!grown) break;
            ids = grown;
            cap = newCap;
        }
        ids[count++] = slot;
    }
    closedir(dir);

    if (count > 1) {
        qsort(ids, (size_t)count, sizeof(int), cmpIntAsc);
    }
    *outIds = ids;
    return count;
}

int WorldSave::allocateFreeSlot(WorldType type, WorldSize size, char* outName, int nameCap) {
    if (!s_fatReady) return -1;
    ensureDir(s_rootDir);
    ensureSubDir("worlds");

    // Single-pass scan for smallest unused slot ID (supports unlimited saves!)
    uint32_t usedBits[32];   // fast bitmap for slots 0..1023
    memset(usedBits, 0, sizeof(usedBits));
    int maxSlot = -1;

    char worldsDir[64];
    WorldSave::buildPath(worldsDir, sizeof(worldsDir), "worlds");
    DIR* dir = opendir(worldsDir);
    if (dir) {
        struct dirent* ent;
        while ((ent = readdir(dir)) != nullptr) {
            int s = -1;
            if (!parseWorldDirSlot(ent->d_name, s)) continue;
            char lp[64];
            levelFilePath(s, lp, sizeof(lp));
            struct stat st;
            if (stat(lp, &st) != 0) continue;
            if (s < 1024) usedBits[s >> 5] |= (1u << (s & 31));
            if (s > maxSlot) maxSlot = s;
        }
        closedir(dir);
    }

    int freeSlot = -1;
    for (int s = 0; s < 1024; s++) {
        if ((usedBits[s >> 5] & (1u << (s & 31))) == 0) {
            freeSlot = s;
            break;
        }
    }
    if (freeSlot < 0) freeSlot = maxSlot + 1;

    char dirPath[64];
    slotDirPath(freeSlot, dirPath, sizeof(dirPath));
    ensureDir(dirPath);
    if (outName && nameCap > 0) {
        const char* prefix = (type == WT_SUPERFLAT) ? "Flat" :
                             (size == WS_CLASSIC_128 ? "Classic" : "World");
        snprintf(outName, (size_t)nameCap, "%s %d", prefix, freeSlot + 1);
    }
    return freeSlot;
}

bool WorldSave::deleteSlot(int slot) {
    if (!s_fatReady || slot < 0) return false;
    char dirPath[64];
    slotDirPath(slot, dirPath, sizeof(dirPath));

    DIR* dir = opendir(dirPath);
    if (dir) {
        struct dirent* ent;
        char filePath[128];
        while ((ent = readdir(dir)) != nullptr) {
            if (ent->d_name[0] == '.' && (ent->d_name[1] == '\0' || (ent->d_name[1] == '.' && ent->d_name[2] == '\0'))) {
                continue;
            }
            snprintf(filePath, sizeof(filePath), "%.48s/%.48s", dirPath, ent->d_name);
            unlink(filePath);
        }
        closedir(dir);
    }
    rmdir(dirPath);
    return true;
}

bool WorldSave::saveLevel(int slot, const char* name, const World& world, const Player& player,
                          const Inventory& inv, int selectedSlot) {
    if (!s_fatReady || slot < 0) return false;

    char dir[64], path[64];
    slotDirPath(slot, dir, sizeof(dir));
    ensureDir(s_rootDir);
    ensureSubDir("worlds");
    ensureDir(dir);
    levelFilePath(slot, path, sizeof(path));

    LevelFileData d;
    memset(&d, 0, sizeof(d));
    d.magic        = LEVEL_MAGIC;
    d.version      = LEVEL_VER;
    d.flags        = 1u | (world.achievementsDisabled() ? 2u : 0u);   // bit 0: hunger, bit 1: achievements permanently disabled
    if (name && name[0]) {
        strncpy(d.name, name, sizeof(d.name) - 1);
    } else {
        snprintf(d.name, sizeof(d.name), "World %d", slot + 1);
    }
    d.seed         = world.seed();
    d.worldSize    = (uint8_t)world.worldSize();
    d.worldType    = (uint8_t)world.worldType();
    d.creative     = player.creative ? 1 : 0;
    d.selectedSlot = (uint8_t)(selectedSlot & 0x0F);
    d.playerX      = player.x;
    d.playerY      = player.y;
    d.playerZ      = player.z;
    d.yawBrads     = player.yawBrads;
    d.pitchBrads   = player.pitchBrads;
    d.health       = (int16_t)player.health;
    d.armor        = (int16_t)player.armor;
    d.worldTime    = world.worldTime();
    d.dimension    = world.dimension();
    d.reserved[0]  = (uint8_t)fx::clamp(player.hunger, 0, 20);
    for (int i = 0; i < Inventory::TOTAL_SLOTS; i++) {
        d.slots[i] = inv.slot(i);
    }

    FILE* f = fopen(path, "wb");
    if (!f) return false;
    const size_t written = fwrite(&d, 1, sizeof(d), f);
    fclose(f);
    char bePath[64];
    beFilePath(slot, bePath, sizeof(bePath));
    BlockEntities::saveToFile(bePath);
    char petsPath[64];
    petsFilePath(slot, petsPath, sizeof(petsPath));
    MobManager::saveTamedToFile(petsPath, world.dimension());
    return written == sizeof(d);
}

bool WorldSave::loadLevel(int slot, WorldSlotMeta& outMeta, Player& player, Inventory& inv, int& outSelectedSlot) {
    if (!s_fatReady || slot < 0) return false;
    char path[64];
    levelFilePath(slot, path, sizeof(path));
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    LevelFileData d;
    const size_t n = fread(&d, 1, sizeof(d), f);
    fclose(f);
    if (n != sizeof(d) || d.magic != LEVEL_MAGIC || d.version != LEVEL_VER) return false;

    outMeta.used      = true;
    outMeta.slot      = slot;
    memcpy(outMeta.name, d.name, sizeof(outMeta.name));
    outMeta.name[sizeof(outMeta.name) - 1] = '\0';
    outMeta.seed      = d.seed;
    outMeta.worldSize = (WorldSize)(d.worldSize <= 2 ? d.worldSize : 0);
    outMeta.worldType = (WorldType)(d.worldType <= 1 ? d.worldType : 0);
    outMeta.creative    = (d.creative != 0);
    outMeta.achDisabled = ((d.flags & 2u) != 0) || outMeta.creative || (outMeta.worldType == WT_SUPERFLAT);
    outMeta.worldTime   = d.worldTime;
    outMeta.dimension = d.dimension;

    player.x          = d.playerX;
    player.y          = d.playerY;
    player.z          = d.playerZ;
    player.vx = player.vy = player.vz = 0;
    player.yawBrads   = d.yawBrads;
    player.pitchBrads = d.pitchBrads;
    player.health     = d.health;
    player.armor      = d.armor;
    player.hunger     = (d.flags & 1) ? fx::clamp((int)d.reserved[0], 0, 20) : 20;
    player.saturation = 10;
    player.creative   = (d.creative != 0);
    player.flying     = false;
    player.sneaking   = false;
    player.onGround   = false;

    for (int i = 0; i < Inventory::TOTAL_SLOTS; i++) {
        inv.slot(i) = d.slots[i];
    }
    outSelectedSlot = (d.selectedSlot < Inventory::HOTBAR_SIZE) ? d.selectedSlot : 0;
    char bePath[64];
    beFilePath(slot, bePath, sizeof(bePath));
    BlockEntities::loadFromFile(bePath);
    return true;
}

bool WorldSave::loadPets(int slot, uint8_t dimension) {
    if (!s_fatReady || slot < 0) return false;
    char petsPath[64];
    petsFilePath(slot, petsPath, sizeof(petsPath));
    return MobManager::loadTamedFromFile(petsPath, dimension);
}

bool WorldSave::saveChunk(int slot, const Chunk& chunk, uint8_t dimension) {
    if (!s_fatReady || slot < 0) return false;
    char path[80];
    chunkFilePath(slot, chunk.cx(), chunk.cz(), dimension, path, sizeof(path));
    FILE* f = fopen(path, "wb");
    if (!f) return false;

    const uint32_t magic = CHUNK_MAGIC;
    fwrite(&magic, 4, 1, f);

    // RLE encode 8192 blocks: pairs of [runLen (1..255), blockId]
    const uint8_t* blocks = chunk.rawBlocks();
    uint8_t buf[512];
    int bpos = 0;
    constexpr int TOTAL = Chunk::W * Chunk::H * Chunk::D;
    int i = 0;
    while (i < TOTAL) {
        const uint8_t val = blocks[i];
        int run = 1;
        while (i + run < TOTAL && run < 255 && blocks[i + run] == val) run++;
        buf[bpos++] = (uint8_t)run;
        buf[bpos++] = val;
        if (bpos >= (int)sizeof(buf)) {
            fwrite(buf, 1, (size_t)bpos, f);
            bpos = 0;
        }
        i += run;
    }
    if (bpos > 0) fwrite(buf, 1, (size_t)bpos, f);

    // Sparse non-zero metadata bytes (4096 bytes -> write only non-zero [idx16, val8], terminated by 0xFFFF)
    const uint8_t* meta = chunk.rawMetaOrNull();
    constexpr int META_BYTES = TOTAL / 2;
    if (meta) {
        for (int m = 0; m < META_BYTES; m++) {
            if (meta[m] != 0) {
                const uint16_t idx = (uint16_t)m;
                fwrite(&idx, 2, 1, f);
                fwrite(&meta[m], 1, 1, f);
            }
        }
    }
    const uint16_t endTag = 0xFFFFu;
    fwrite(&endTag, 2, 1, f);
    fclose(f);
    return true;
}

bool WorldSave::loadChunk(int slot, Chunk& chunk, uint8_t dimension) {
    if (!s_fatReady || slot < 0) return false;
    char path[80];
    chunkFilePath(slot, chunk.cx(), chunk.cz(), dimension, path, sizeof(path));
    FILE* f = fopen(path, "rb");
    if (!f) return false;

    uint32_t magic = 0;
    if (fread(&magic, 4, 1, f) != 1 || magic != CHUNK_MAGIC) {
        fclose(f);
        return false;
    }

    uint8_t* blocks = chunk.rawBlocks();
    constexpr int TOTAL = Chunk::W * Chunk::H * Chunk::D;
    int pos = 0;
    while (pos < TOTAL) {
        uint8_t pair[2];
        if (fread(pair, 1, 2, f) != 2 || pair[0] == 0) {
            fclose(f);
            return false;
        }
        int run = pair[0];
        if (pos + run > TOTAL) run = TOTAL - pos;
        memset(blocks + pos, pair[1], (size_t)run);
        pos += run;
    }

    constexpr int META_BYTES = TOTAL / 2;
    if (uint8_t* oldMeta = chunk.rawMetaOrNull()) memset(oldMeta, 0, META_BYTES);
    while (true) {
        uint16_t idx = 0xFFFFu;
        if (fread(&idx, 2, 1, f) != 1 || idx == 0xFFFFu) break;
        uint8_t val = 0;
        if (fread(&val, 1, 1, f) != 1) break;
        if (idx < META_BYTES && val != 0) {
            if (uint8_t* meta = chunk.ensureMeta()) meta[idx] = val;
        }
    }
    fclose(f);
    chunk.recomputeHeightAndSky();
    chunk.setGenerated(true);
    chunk.setModified(false);
    chunk.markAllSectionsDirty();
    return true;
}
