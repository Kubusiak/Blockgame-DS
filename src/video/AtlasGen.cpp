#include "video/AtlasGen.h"
#include "video/PngLoader.h"
#include "ui/SkinManager.h"
#include "world/Block.h"
#include "world/WorldSave.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
    // Active texture sheets (loaded from /Blockgame/textures/*.png on SD or built-in CC0 NitroFS)
    alignas(4) uint8_t  s_terrainPx[256 * 256];
    alignas(4) uint16_t s_terrainPal[256];

    alignas(4) uint8_t  s_itemsPx[256 * 256];
    alignas(4) uint16_t s_itemsPal[256];

    int  s_terrainTexId = -1;
    int  s_waterTexId   = -1;
    int  s_sandTexId    = -1;
    int  s_itemsTexId   = -1;
    int  s_charTexId    = -1;
    int  s_mobTexId[12] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
    bool s_grayscaleFoliage = false;

    bool loadBin(const char* path, void* dst, size_t bytes) {
        FILE* fp = fopen(path, "rb");
        if (!fp) return false;
        const size_t n = fread(dst, 1, bytes, fp);
        fclose(fp);
        return n == bytes;
    }

    // Priority: 1) active pack <dir>/<name>.png  2) active pack <dir>/<name>.img.bin+.pal.bin  3) nitro:/gfx/<name>.*
    bool loadSheetWithSdOverride(const char* name, int w, int h,
                                 uint8_t* outPx, uint16_t* outPal,
                                 bool allowTransparent, bool* outGrayTile0 = nullptr) {
        const size_t bytes = (size_t)w * (size_t)h;
        char sheetDir[96];
        if (PngLoader::getActiveSheetDir(sheetDir, sizeof(sheetDir))) {
            char pPng[140], pImg[140], pPal[140];
            snprintf(pPng, sizeof(pPng), "%.96s/%s.png", sheetDir, name);
            if (PngLoader::loadToRgb256(pPng, w, h, outPx, outPal, allowTransparent, outGrayTile0)) {
                return true;
            }
            snprintf(pImg, sizeof(pImg), "%.96s/%s.img.bin", sheetDir, name);
            snprintf(pPal, sizeof(pPal), "%.96s/%s.pal.bin", sheetDir, name);
            if (loadBin(pImg, outPx, bytes) && loadBin(pPal, outPal, 256 * sizeof(uint16_t))) {
                if (outGrayTile0) *outGrayTile0 = false;
                return true;
            }
        }
        char nImg[80], nPal[80];
        snprintf(nImg, sizeof(nImg), "nitro:/gfx/%s.img.bin", name);
        snprintf(nPal, sizeof(nPal), "nitro:/gfx/%s.pal.bin", name);
        if (outGrayTile0) *outGrayTile0 = false;
        return loadBin(nImg, outPx, bytes) && loadBin(nPal, outPal, 256 * sizeof(uint16_t));
    }

    void freeLoadedTextures() {
        if (s_waterTexId >= 0 && s_waterTexId != s_terrainTexId) glDeleteTextures(1, &s_waterTexId);
        if (s_sandTexId  >= 0 && s_sandTexId  != s_terrainTexId) glDeleteTextures(1, &s_sandTexId);
        if (s_terrainTexId >= 0) glDeleteTextures(1, &s_terrainTexId);
        if (s_itemsTexId   >= 0) glDeleteTextures(1, &s_itemsTexId);
        if (s_charTexId    >= 0) glDeleteTextures(1, &s_charTexId);
        s_terrainTexId = s_waterTexId = s_sandTexId = s_itemsTexId = s_charTexId = -1;
        for (int i = 0; i < 12; i++) {
            if (s_mobTexId[i] >= 0) {
                glDeleteTextures(1, &s_mobTexId[i]);
                s_mobTexId[i] = -1;
            }
        }
    }

    int uploadTex(const uint8_t* pixels, const uint16_t* pal, int sizeX, int sizeY) {
        const size_t pxBytes = (size_t)(8 << sizeX) * (size_t)(8 << sizeY);
        DC_FlushRange(pixels, pxBytes);
        DC_FlushRange(pal, 256 * sizeof(uint16_t));
        int id = -1;
        glGenTextures(1, &id);
        glBindTexture(0, id);
        if (!glTexImage2D(0, 0, GL_RGB256, sizeX, sizeY, 0,
                          TEXGEN_TEXCOORD | GL_TEXTURE_COLOR0_TRANSPARENT, pixels)) {
            return -1;
        }
        glColorTableEXT(0, 0, 256, 0, 0, pal);
        return id;
    }

    inline u16 tintRgb15(u16 c, int tr, int tg, int tb) {
        const int r = ((c & 31) * tr) >> 5;
        const int g = (((c >> 5) & 31) * tg) >> 5;
        const int b = (((c >> 10) & 31) * tb) >> 5;
        return (u16)(0x8000 | r | (g << 5) | (b << 10));
    }

    // --- 26.4 / 1.13..1.21 / classic Resource Pack Atlas Compositor ---
    // Unpacks individual block/*.png, item/*.png, entity/*.png into our 256x256 DS atlas at boot (0 extra permanent RAM!)
    enum TileFx : uint8_t {
        FX_NONE       = 0,
        FX_STRIP      = 1,   // animated vertical strip (e.g. water_still.png 16x512 -> crop top square!)
        FX_GREEN_GRAY = 2,   // tint lush green if source tile is grayscale (grass_block_top, oak_leaves, short_grass)
        FX_WATER_GRAY = 4,   // tint ocean blue if source tile is grayscale (water_still.png in MC 1.13..26.4!)
        FX_GRASS_SIDE = 8    // composite grass_block_side_overlay.png tinted green on top!
    };

    struct PackTileEntry {
        uint8_t     tileIdx;
        uint8_t     fx;
        const char* nameModern;   // MC 1.13..26.4 filename (without .png)
        const char* nameLegacy;   // MC 1.6..1.12 / Bedrock / alternate alias (optional)
    };

    void expandRgb256ToRgba(const uint8_t* px, const uint16_t* pal, int w, int h, uint8_t* outRgba) {
        const size_t n = (size_t)w * (size_t)h;
        for (size_t i = 0; i < n; i++) {
            const uint8_t pi = px[i];
            if (pi == 0) {
                outRgba[i * 4 + 0] = 0; outRgba[i * 4 + 1] = 0;
                outRgba[i * 4 + 2] = 0; outRgba[i * 4 + 3] = 0;
            } else {
                const uint16_t c = pal[pi];
                outRgba[i * 4 + 0] = (uint8_t)((c & 31) << 3);
                outRgba[i * 4 + 1] = (uint8_t)(((c >> 5) & 31) << 3);
                outRgba[i * 4 + 2] = (uint8_t)(((c >> 10) & 31) << 3);
                outRgba[i * 4 + 3] = 255;
            }
        }
    }

    bool isRgbaTileGrayscale(const uint8_t* tile16) {
        int chroma = 0, cnt = 0;
        for (int i = 0; i < 256; i++) {
            if (tile16[i * 4 + 3] < 128) continue;
            const int r = tile16[i * 4], g = tile16[i * 4 + 1], b = tile16[i * 4 + 2];
            chroma += (r >= g ? r - g : g - r) + (g >= b ? g - b : b - g);
            cnt++;
        }
        return (cnt > 0 && (chroma / cnt) <= 12);
    }

    void tintRgbaTile(uint8_t* tile16, int tr, int tg, int tb) {
        for (int i = 0; i < 256; i++) {
            if (tile16[i * 4 + 3] < 128) continue;
            tile16[i * 4 + 0] = (uint8_t)((tile16[i * 4 + 0] * tr) / 255);
            tile16[i * 4 + 1] = (uint8_t)((tile16[i * 4 + 1] * tg) / 255);
            tile16[i * 4 + 2] = (uint8_t)((tile16[i * 4 + 2] * tb) / 255);
        }
    }

    void blitTile16(uint8_t* atlasRgba, uint8_t tileIdx, const uint8_t* tile16) {
        const int bx = (tileIdx & 15) * 16;
        const int by = (tileIdx >> 4) * 16;
        for (int y = 0; y < 16; y++) {
            memcpy(atlasRgba + ((by + y) * 256 + bx) * 4, tile16 + y * 16 * 4, 16 * 4);
        }
    }

    bool loadPackTile(const char* packRoot, const char* dir1, const char* dir2,
                      const char* name1, const char* name2, uint8_t* outTile16, bool cropStrip) {
        const char* dirs[2]  = { dir1, dir2 };
        const char* names[2] = { name1, name2 };
        char p[160];
        for (int n = 0; n < 2; n++) {
            if (!names[n] || !names[n][0]) continue;
            for (int d = 0; d < 2; d++) {
                if (!dirs[d]) continue;
                snprintf(p, sizeof(p), "%.96s/%s/%s.png", packRoot, dirs[d], names[n]);
                if (PngLoader::decodeToRgba(p, 16, 16, outTile16, cropStrip, false)) return true;
            }
        }
        return false;
    }

    bool composeTerrainFromPack(const char* packRoot, uint8_t* px, uint16_t* pal) {
        uint8_t* canvas = (uint8_t*)malloc(256 * 256 * 4);
        if (!canvas) return false;
        // Start from built-in CC0 atlas so any missing block in a partial pack falls back cleanly!
        expandRgb256ToRgba(px, pal, 256, 256, canvas);

        static const PackTileEntry BLOCKS[] = {
            { (uint8_t)Atlas::T_GRASS_TOP,      FX_GREEN_GRAY, "grass_block_top",        "grass_top" },
            { (uint8_t)Atlas::T_STONE,          FX_NONE,       "stone",                  nullptr },
            { (uint8_t)Atlas::T_DIRT,           FX_NONE,       "dirt",                   nullptr },
            { (uint8_t)Atlas::T_GRASS_SIDE,     FX_GRASS_SIDE, "grass_block_side",       "grass_side" },
            { (uint8_t)Atlas::T_PLANKS,         FX_NONE,       "oak_planks",             "planks_oak" },
            { (uint8_t)Atlas::T_STONE_BRICKS,   FX_NONE,       "stone_bricks",           "stonebrick" },
            { (uint8_t)Atlas::T_BRICKS,         FX_NONE,       "bricks",                 "brick" },
            { (uint8_t)Atlas::T_TNT_SIDE,       FX_NONE,       "tnt_side",               nullptr },
            { (uint8_t)Atlas::T_TNT_TOP,        FX_NONE,       "tnt_top",                nullptr },
            { (uint8_t)Atlas::T_TNT_BOTTOM,     FX_NONE,       "tnt_bottom",             nullptr },
            { (uint8_t)Atlas::T_FLOWER_RED,     FX_NONE,       "poppy",                  "flower_rose" },
            { (uint8_t)Atlas::T_FLOWER_YELLOW,  FX_NONE,       "dandelion",              "flower_dandelion" },
            { (uint8_t)Atlas::T_COBBLE,         FX_NONE,       "cobblestone",            nullptr },
            { (uint8_t)Atlas::T_BEDROCK,        FX_NONE,       "bedrock",                nullptr },
            { (uint8_t)Atlas::T_SAND,           FX_NONE,       "sand",                   nullptr },
            { (uint8_t)Atlas::T_LOG_SIDE,       FX_NONE,       "oak_log",                "log_oak" },
            { (uint8_t)Atlas::T_LOG_TOP,        FX_NONE,       "oak_log_top",            "log_oak_top" },
            { (uint8_t)Atlas::T_GOLD_ORE,       FX_NONE,       "gold_ore",               nullptr },
            { (uint8_t)Atlas::T_IRON_ORE,       FX_NONE,       "iron_ore",               nullptr },
            { (uint8_t)Atlas::T_COAL_ORE,       FX_NONE,       "coal_ore",               nullptr },
            { (uint8_t)Atlas::T_BOOKSHELF,      FX_NONE,       "bookshelf",              nullptr },
            { (uint8_t)Atlas::T_OBSIDIAN,       FX_NONE,       "obsidian",               nullptr },
            { (uint8_t)Atlas::T_TALL_GRASS,     FX_GREEN_GRAY, "short_grass",            "grass" },
            { (uint8_t)Atlas::T_CRAFT_TOP,      FX_NONE,       "crafting_table_top",     nullptr },
            { (uint8_t)Atlas::T_CRAFT_SIDE,     FX_NONE,       "crafting_table_front",   "crafting_table_side" },
            { (uint8_t)Atlas::T_FURNACE_FRONT,  FX_NONE,       "furnace_front",          "furnace_front_off" },
            { (uint8_t)Atlas::T_FURNACE_SIDE,   FX_NONE,       "furnace_side",           nullptr },
            { (uint8_t)Atlas::T_FURNACE_TOP,    FX_NONE,       "furnace_top",            nullptr },
            { (uint8_t)Atlas::T_GLASS,          FX_NONE,       "glass",                  nullptr },
            { (uint8_t)Atlas::T_DIAMOND_ORE,    FX_NONE,       "diamond_ore",            nullptr },
            { (uint8_t)Atlas::T_LEAVES,         FX_GREEN_GRAY, "oak_leaves",             "leaves_oak" },
            { (uint8_t)Atlas::T_WOOL_WHITE,     FX_NONE,       "white_wool",             "wool_colored_white" },
            { (uint8_t)Atlas::T_IRON_BARS,      FX_NONE,       "iron_bars",              nullptr },
            { (uint8_t)Atlas::T_SNOW,           FX_NONE,       "snow",                   nullptr },
            { (uint8_t)Atlas::T_CLAY,           FX_NONE,       "clay",                   nullptr },
            { (uint8_t)Atlas::T_MELON_SIDE,     FX_NONE,       "melon_side",             nullptr },
            { (uint8_t)Atlas::T_MELON_TOP,      FX_NONE,       "melon_top",              nullptr },
            { (uint8_t)Atlas::T_COBWEB,         FX_NONE,       "cobweb",                 "web" },
            { (uint8_t)Atlas::T_SPONGE,         FX_NONE,       "sponge",                 nullptr },
            { (uint8_t)Atlas::T_MOSSY_BRICKS,   FX_NONE,       "mossy_stone_bricks",     "stonebrick_mossy" },
            { (uint8_t)Atlas::T_CRACKED_BRICKS, FX_NONE,       "cracked_stone_bricks",   "stonebrick_cracked" },
            { (uint8_t)Atlas::T_MUSHROOM_RED,   FX_NONE,       "red_mushroom_block",     "mushroom_block_skin_red" },
            { (uint8_t)Atlas::T_MUSHROOM_BROWN, FX_NONE,       "brown_mushroom_block",   "mushroom_block_skin_brown" },
            { (uint8_t)Atlas::T_MUSHROOM_STEM,  FX_NONE,       "mushroom_stem",          "mushroom_block_skin_stem" },
            { (uint8_t)Atlas::T_TORCH,          FX_NONE,       "torch",                  "torch_on" },
            { (uint8_t)Atlas::T_DOOR_BLOCK,     FX_NONE,       "oak_door_top",           "door_wood_upper" },
            { (uint8_t)Atlas::T_LADDER,         FX_NONE,       "ladder",                 nullptr },
            { (uint8_t)Atlas::T_NETHERRACK,     FX_NONE,       "netherrack",             "brimstone" },
            { (uint8_t)Atlas::T_GLOWSTONE,      FX_NONE,       "glowstone",              nullptr },
            { (uint8_t)Atlas::T_RAIL,           FX_NONE,       "rail",                   "rail_normal" },
            { (uint8_t)Atlas::T_SANDSTONE_TOP,  FX_NONE,       "sandstone_top",          nullptr },
            { (uint8_t)Atlas::T_SANDSTONE_SIDE, FX_NONE,       "sandstone",              "sandstone_normal" },
            { (uint8_t)Atlas::T_PORTAL,         FX_STRIP,      "nether_portal",          "portal" },
            { (uint8_t)Atlas::T_WATER,          (uint8_t)(FX_STRIP | FX_WATER_GRAY), "water_still", nullptr },
            { (uint8_t)Atlas::T_LAVA,           FX_STRIP,      "lava_still",             nullptr },
            { (uint8_t)(Atlas::T_DESTROY_0 + 0), FX_NONE,      "destroy_stage_0",        nullptr },
            { (uint8_t)(Atlas::T_DESTROY_0 + 1), FX_NONE,      "destroy_stage_1",        nullptr },
            { (uint8_t)(Atlas::T_DESTROY_0 + 2), FX_NONE,      "destroy_stage_2",        nullptr },
            { (uint8_t)(Atlas::T_DESTROY_0 + 3), FX_NONE,      "destroy_stage_3",        nullptr },
            { (uint8_t)(Atlas::T_DESTROY_0 + 4), FX_NONE,      "destroy_stage_4",        nullptr },
            { (uint8_t)(Atlas::T_DESTROY_0 + 5), FX_NONE,      "destroy_stage_5",        nullptr },
            { (uint8_t)(Atlas::T_DESTROY_0 + 6), FX_NONE,      "destroy_stage_6",        nullptr },
            { (uint8_t)(Atlas::T_DESTROY_0 + 7), FX_NONE,      "destroy_stage_7",        nullptr },
            { (uint8_t)(Atlas::T_DESTROY_0 + 8), FX_NONE,      "destroy_stage_8",        nullptr },
            { (uint8_t)(Atlas::T_DESTROY_0 + 9), FX_NONE,      "destroy_stage_9",        nullptr }
        };

        uint8_t tile[16 * 16 * 4];
        uint8_t ovl[16 * 16 * 4];
        int loaded = 0;

        for (size_t i = 0; i < sizeof(BLOCKS) / sizeof(BLOCKS[0]); i++) {
            const PackTileEntry& e = BLOCKS[i];
            const bool strip = (e.fx & FX_STRIP) != 0;
            bool ok = loadPackTile(packRoot, "block", "blocks", e.nameModern, e.nameLegacy, tile, strip);
            if (!ok && e.tileIdx == (uint8_t)Atlas::T_TALL_GRASS) {
                ok = loadPackTile(packRoot, "block", "blocks", "tallgrass", nullptr, tile, false);
            }
            if (!ok) continue;

            if ((e.fx & FX_GREEN_GRAY) && isRgbaTileGrayscale(tile)) {
                tintRgbaTile(tile, 145, 215, 95);
            }
            if ((e.fx & FX_WATER_GRAY) && isRgbaTileGrayscale(tile)) {
                tintRgbaTile(tile, 63, 128, 232);
            }
            if (e.fx & FX_GRASS_SIDE) {
                if (loadPackTile(packRoot, "block", "blocks", "grass_block_side_overlay", "grass_side_overlay", ovl, false)) {
                    if (isRgbaTileGrayscale(ovl)) tintRgbaTile(ovl, 145, 215, 95);
                    for (int p = 0; p < 256; p++) {
                        if (ovl[p * 4 + 3] >= 128) {
                            tile[p * 4 + 0] = ovl[p * 4 + 0];
                            tile[p * 4 + 1] = ovl[p * 4 + 1];
                            tile[p * 4 + 2] = ovl[p * 4 + 2];
                            tile[p * 4 + 3] = 255;
                        }
                    }
                }
            }
            blitTile16(canvas, e.tileIdx, tile);
            loaded++;
        }

        // Chest faces from entity/chest/normal.png (MC 1.15..26.4!) if block/chest_*.png wasn't provided
        {
            char cp[160];
            snprintf(cp, sizeof(cp), "%.96s/entity/chest/normal.png", packRoot);
            uint8_t* ch64 = (uint8_t*)malloc(64 * 64 * 4);
            if (ch64) {
                if (PngLoader::decodeToRgba(cp, 64, 64, ch64, false, false)) {
                    // Extract 14x14 chest faces (top lid: 14,0; front: 42,33; side: 14,33) scaled cleanly to 16x16
                    auto extractBox = [&](int sx0, int sy0, uint8_t dstTile) {
                        for (int y = 0; y < 16; y++) {
                            const int sy = sy0 + (y * 14) / 16;
                            for (int x = 0; x < 16; x++) {
                                const int sx = sx0 + (x * 14) / 16;
                                memcpy(tile + (y * 16 + x) * 4, ch64 + (sy * 64 + sx) * 4, 4);
                            }
                        }
                        blitTile16(canvas, dstTile, tile);
                    };
                    extractBox(14, 0,  (uint8_t)Atlas::T_CHEST_TOP);
                    extractBox(14, 33, (uint8_t)Atlas::T_CHEST_SIDE);
                    extractBox(42, 33, (uint8_t)Atlas::T_CHEST_FRONT);
                    loaded++;
                }
                free(ch64);
            }
        }

        bool ok = false;
        if (loaded > 0) {
            ok = PngLoader::quantizeRgbaToRgb256(canvas, 256, 256, px, pal, true);
        }
        free(canvas);
        return ok;
    }

    bool composeItemsFromPack(const char* packRoot, uint8_t* px, uint16_t* pal) {
        uint8_t* canvas = (uint8_t*)malloc(256 * 256 * 4);
        if (!canvas) return false;
        expandRgb256ToRgba(px, pal, 256, 256, canvas);

        static const PackTileEntry ITEMS[] = {
            { (uint8_t)(Atlas::T_HELM_IRON      & 0xFF), 0, "iron_helmet",       nullptr },
            { (uint8_t)(Atlas::T_HELM_DIAMOND   & 0xFF), 0, "diamond_helmet",    nullptr },
            { (uint8_t)(Atlas::T_FLINT_STEEL    & 0xFF), 0, "flint_and_steel",   nullptr },
            { (uint8_t)(Atlas::T_COAL_ITEM      & 0xFF), 0, "coal",              nullptr },
            { (uint8_t)(Atlas::T_APPLE          & 0xFF), 0, "apple",             nullptr },
            { (uint8_t)(Atlas::T_CHEST_IRON     & 0xFF), 0, "iron_chestplate",   nullptr },
            { (uint8_t)(Atlas::T_CHEST_DIAMOND  & 0xFF), 0, "diamond_chestplate",nullptr },
            { (uint8_t)(Atlas::T_BOW            & 0xFF), 0, "bow",               "bow_standby" },
            { (uint8_t)(Atlas::T_IRON_INGOT     & 0xFF), 0, "iron_ingot",        nullptr },
            { (uint8_t)(Atlas::T_WHEAT          & 0xFF), 0, "wheat",             nullptr },
            { (uint8_t)(Atlas::T_BONE           & 0xFF), 0, "bone",              nullptr },
            { (uint8_t)(Atlas::T_LEGS_IRON      & 0xFF), 0, "iron_leggings",     nullptr },
            { (uint8_t)(Atlas::T_LEGS_DIAMOND   & 0xFF), 0, "diamond_leggings",  nullptr },
            { (uint8_t)(Atlas::T_ARROW          & 0xFF), 0, "arrow",             nullptr },
            { (uint8_t)(Atlas::T_GOLD_INGOT     & 0xFF), 0, "gold_ingot",        nullptr },
            { (uint8_t)(Atlas::T_BREAD          & 0xFF), 0, "bread",             nullptr },
            { (uint8_t)(Atlas::T_DOOR           & 0xFF), 0, "oak_door",          "door_wood" },
            { (uint8_t)(Atlas::T_BED            & 0xFF), 0, "red_bed",           "bed" },
            { (uint8_t)(Atlas::T_BOOTS_IRON     & 0xFF), 0, "iron_boots",        nullptr },
            { (uint8_t)(Atlas::T_BOOTS_DIAMOND  & 0xFF), 0, "diamond_boots",     nullptr },
            { (uint8_t)(Atlas::T_STICK          & 0xFF), 0, "stick",             nullptr },
            { (uint8_t)(Atlas::T_DIAMOND_ITEM   & 0xFF), 0, "diamond",           nullptr },
            { (uint8_t)(Atlas::T_REDSTONE_DUST  & 0xFF), 0, "redstone",          "redstone_dust" },
            { (uint8_t)(Atlas::T_SWORD_WOOD     & 0xFF), 0, "wooden_sword",      "wood_sword" },
            { (uint8_t)(Atlas::T_SWORD_STONE    & 0xFF), 0, "stone_sword",       nullptr },
            { (uint8_t)(Atlas::T_SWORD_IRON     & 0xFF), 0, "iron_sword",        nullptr },
            { (uint8_t)(Atlas::T_SWORD_DIAMOND  & 0xFF), 0, "diamond_sword",     nullptr },
            { (uint8_t)(Atlas::T_BUCKET_EMPTY   & 0xFF), 0, "bucket",            "bucket_empty" },
            { (uint8_t)(Atlas::T_BUCKET_WATER   & 0xFF), 0, "water_bucket",      "bucket_water" },
            { (uint8_t)(Atlas::T_BUCKET_LAVA    & 0xFF), 0, "lava_bucket",       "bucket_lava" },
            { (uint8_t)(Atlas::T_SHOVEL_WOOD    & 0xFF), 0, "wooden_shovel",     "wood_shovel" },
            { (uint8_t)(Atlas::T_SHOVEL_STONE   & 0xFF), 0, "stone_shovel",      nullptr },
            { (uint8_t)(Atlas::T_SHOVEL_IRON    & 0xFF), 0, "iron_shovel",       nullptr },
            { (uint8_t)(Atlas::T_SHOVEL_DIAMOND & 0xFF), 0, "diamond_shovel",    nullptr },
            { (uint8_t)(Atlas::T_PORK_RAW       & 0xFF), 0, "porkchop",          "porkchop_raw" },
            { (uint8_t)(Atlas::T_PORK_COOKED    & 0xFF), 0, "cooked_porkchop",   "porkchop_cooked" },
            { (uint8_t)(Atlas::T_MELON_SLICE    & 0xFF), 0, "melon_slice",       "melon" },
            { (uint8_t)(Atlas::T_PICKAXE_WOOD   & 0xFF), 0, "wooden_pickaxe",    "wood_pickaxe" },
            { (uint8_t)(Atlas::T_PICKAXE_STONE  & 0xFF), 0, "stone_pickaxe",     nullptr },
            { (uint8_t)(Atlas::T_PICKAXE_IRON   & 0xFF), 0, "iron_pickaxe",      nullptr },
            { (uint8_t)(Atlas::T_PICKAXE_DIAMOND& 0xFF), 0, "diamond_pickaxe",   nullptr },
            { (uint8_t)(Atlas::T_AXE_WOOD       & 0xFF), 0, "wooden_axe",        "wood_axe" },
            { (uint8_t)(Atlas::T_AXE_STONE      & 0xFF), 0, "stone_axe",         nullptr },
            { (uint8_t)(Atlas::T_AXE_IRON       & 0xFF), 0, "iron_axe",          nullptr },
            { (uint8_t)(Atlas::T_AXE_DIAMOND    & 0xFF), 0, "diamond_axe",       nullptr },
            { (uint8_t)(Atlas::T_HOE_WOOD       & 0xFF), 0, "wooden_hoe",        "wood_hoe" },
            { (uint8_t)(Atlas::T_HOE_STONE      & 0xFF), 0, "stone_hoe",         nullptr },
            { (uint8_t)(Atlas::T_HOE_IRON       & 0xFF), 0, "iron_hoe",          nullptr },
            { (uint8_t)(Atlas::T_HOE_DIAMOND    & 0xFF), 0, "diamond_hoe",       nullptr },
            { (uint8_t)(Atlas::T_HELM_CHAIN     & 0xFF), 0, "chainmail_helmet",     nullptr },
            { (uint8_t)(Atlas::T_CHEST_CHAIN    & 0xFF), 0, "chainmail_chestplate", nullptr },
            { (uint8_t)(Atlas::T_LEGS_CHAIN     & 0xFF), 0, "chainmail_leggings",   nullptr },
            { (uint8_t)(Atlas::T_BOOTS_CHAIN    & 0xFF), 0, "chainmail_boots",      nullptr },
            { (uint8_t)(Atlas::T_SHEARS         & 0xFF), 0, "shears",               nullptr },
            { (uint8_t)(Atlas::T_BEEF_RAW       & 0xFF), 0, "beef",                 "beef_raw" },
            { (uint8_t)(Atlas::T_STEAK          & 0xFF), 0, "cooked_beef",          "beef_cooked" },
            { (uint8_t)(Atlas::T_CHICKEN_RAW    & 0xFF), 0, "chicken",              "chicken_raw" },
            { (uint8_t)(Atlas::T_CHICKEN_COOKED & 0xFF), 0, "cooked_chicken",       "chicken_cooked" },
            { (uint8_t)(Atlas::T_ROTTEN_FLESH   & 0xFF), 0, "rotten_flesh",         nullptr },
            { (uint8_t)(Atlas::T_VOID_PEARL     & 0xFF), 0, "ender_pearl",          "void_pearl" },
            { (uint8_t)(Atlas::T_MINECART       & 0xFF), 0, "minecart",             "minecart_normal" }
        };

        uint8_t tile[16 * 16 * 4];
        int loaded = 0;
        for (size_t i = 0; i < sizeof(ITEMS) / sizeof(ITEMS[0]); i++) {
            if (loadPackTile(packRoot, "item", "items", ITEMS[i].nameModern, ITEMS[i].nameLegacy, tile, false)) {
                blitTile16(canvas, ITEMS[i].tileIdx, tile);
                loaded++;
            }
        }

        bool ok = false;
        if (loaded > 0) {
            ok = PngLoader::quantizeRgbaToRgb256(canvas, 256, 256, px, pal, true);
        }
        free(canvas);
        return ok;
    }

    bool loadMobFromPack(const char* packRoot, int mobIdx, uint8_t* outPx, uint16_t* outPal) {
        char p1[160], p2[160];
        if (mobIdx == 0) {
            // Pig: MC 1.21.5/26.4 temperate_pig.png -> fallback entity/pig/pig.png
            snprintf(p1, sizeof(p1), "%.96s/entity/pig/temperate_pig.png", packRoot);
            if (PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false)) return true;
            snprintf(p1, sizeof(p1), "%.96s/entity/pig/pig.png", packRoot);
            return PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false);
        }
        if (mobIdx == 1) {
            // Sheep: stitch entity/sheep/sheep.png (top 64x32) + sheep_wool.png / sheep_fur.png (bottom 64x32) into 64x64!
            uint8_t* s64 = (uint8_t*)malloc(64 * 64 * 4);
            if (!s64) return false;
            snprintf(p1, sizeof(p1), "%.96s/entity/sheep/sheep.png", packRoot);
            if (!PngLoader::decodeToRgba(p1, 64, 32, s64, false, false)) { free(s64); return false; }
            snprintf(p2, sizeof(p2), "%.96s/entity/sheep/sheep_wool.png", packRoot);
            bool hasWool = PngLoader::decodeToRgba(p2, 64, 32, s64 + 64 * 32 * 4, false, false);
            if (!hasWool) {
                snprintf(p2, sizeof(p2), "%.96s/entity/sheep/sheep_fur.png", packRoot);
                hasWool = PngLoader::decodeToRgba(p2, 64, 32, s64 + 64 * 32 * 4, false, false);
            }
            if (!hasWool) memcpy(s64 + 64 * 32 * 4, s64, 64 * 32 * 4);
            // Make sure transparent pixels in sheep_wool fall back to crisp wool white (opaque!)
            for (int i = 0; i < 64 * 64; i++) {
                if (s64[i * 4 + 3] < 128) {
                    s64[i * 4 + 0] = 235; s64[i * 4 + 1] = 235; s64[i * 4 + 2] = 235; s64[i * 4 + 3] = 255;
                }
            }
            const bool ok = PngLoader::quantizeRgbaToRgb256(s64, 64, 64, outPx, outPal, false);
            free(s64);
            return ok;
        }
        if (mobIdx == 2) {
            snprintf(p1, sizeof(p1), "%.96s/entity/zombie/zombie.png", packRoot);
            return PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false);
        }
        if (mobIdx == 3) {
            // Ember Mob / Zombified Piglin
            snprintf(p1, sizeof(p1), "%.96s/entity/piglin/zombified_piglin.png", packRoot);
            if (PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false)) return true;
            snprintf(p1, sizeof(p1), "%.96s/entity/zombie_pigman.png", packRoot);
            return PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false);
        }
        if (mobIdx == 4) {
            // Cow: MC 1.21.5/26.4 temperate_cow.png -> fallback entity/cow/cow.png
            snprintf(p1, sizeof(p1), "%.96s/entity/cow/temperate_cow.png", packRoot);
            if (PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false)) return true;
            snprintf(p1, sizeof(p1), "%.96s/entity/cow/cow.png", packRoot);
            return PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false);
        }
        if (mobIdx == 5) {
            // Chicken: MC 1.21.5/26.4 temperate_chicken.png -> fallback entity/chicken.png
            snprintf(p1, sizeof(p1), "%.96s/entity/chicken/temperate_chicken.png", packRoot);
            if (PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false)) return true;
            snprintf(p1, sizeof(p1), "%.96s/entity/chicken.png", packRoot);
            return PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false);
        }
        if (mobIdx == 6) {
            snprintf(p1, sizeof(p1), "%.96s/entity/skeleton/skeleton.png", packRoot);
            return PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false);
        }
        if (mobIdx == 7) {
            snprintf(p1, sizeof(p1), "%.96s/entity/spider/spider.png", packRoot);
            return PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false);
        }
        if (mobIdx == 8) {
            snprintf(p1, sizeof(p1), "%.96s/entity/creeper/creeper.png", packRoot);
            return PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false);
        }
        if (mobIdx == 9) {
            snprintf(p1, sizeof(p1), "%.96s/entity/villager/villager.png", packRoot);
            return PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false);
        }
        if (mobIdx == 10) {
            snprintf(p1, sizeof(p1), "%.96s/entity/iron_golem/iron_golem.png", packRoot);
            return PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false);
        }
        snprintf(p1, sizeof(p1), "%.96s/entity/wolf/wolf.png", packRoot);
        return PngLoader::loadToRgb256(p1, 64, 32, outPx, outPal, false);
    }
}

bool Atlas::init() {
    freeLoadedTextures();
    memset(s_terrainPx,  0, sizeof(s_terrainPx));
    memset(s_terrainPal, 0, sizeof(s_terrainPal));
    memset(s_itemsPx,    0, sizeof(s_itemsPx));
    memset(s_itemsPal,   0, sizeof(s_itemsPal));

    s_grayscaleFoliage = false;
    const bool okT = loadSheetWithSdOverride("terrain", 256, 256, s_terrainPx, s_terrainPal, true, &s_grayscaleFoliage);
    const bool okI = loadSheetWithSdOverride("items",   256, 256, s_itemsPx,   s_itemsPal,   true);

    // If an unpacked 26.4 / 1.13..1.21 / classic resource pack exists in /Blockgame/textures/, composite it!
    char packRoot[128] = "";
    const bool hasPack = PngLoader::findResourcePackRoot(packRoot, sizeof(packRoot));
    if (hasPack) {
        if (okT && composeTerrainFromPack(packRoot, s_terrainPx, s_terrainPal)) {
            s_grayscaleFoliage = false;   // already biome-tinted on the RGBA canvas!
        }
        if (okI) {
            composeItemsFromPack(packRoot, s_itemsPx, s_itemsPal);
        }
    }

    if (okT) {
        // Also detect grayscale tile (0,0) if loaded from classic single-sheet terrain.png/.img.bin
        if (!s_grayscaleFoliage && !hasPack) {
            int chroma = 0, cnt = 0;
            for (int y = 0; y < 16; y++) {
                for (int x = 0; x < 16; x++) {
                    const uint8_t pi = s_terrainPx[y * 256 + x];
                    if (pi == 0) continue;
                    const u16 c = s_terrainPal[pi];
                    const int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
                    chroma += (r >= g ? r - g : g - r) + (g >= b ? g - b : b - g);
                    cnt++;
                }
            }
            if (cnt > 0 && (chroma / cnt) <= 1) s_grayscaleFoliage = true;
        }
        s_terrainTexId = uploadTex(s_terrainPx, s_terrainPal, TEXTURE_SIZE_256, TEXTURE_SIZE_256);

        // Extract 16x16 T_WATER tile into a dedicated repeating texture (256 B VRAM!)
        alignas(4) uint8_t waterPx[16 * 16];
        const int wx = (T_WATER & 15) * 16;
        const int wy = (T_WATER >> 4) * 16;
        for (int y = 0; y < 16; y++) {
            memcpy(waterPx + y * 16, s_terrainPx + (wy + y) * 256 + wx, 16);
        }
        DC_FlushRange(waterPx, sizeof(waterPx));
        DC_FlushRange(s_terrainPal, sizeof(s_terrainPal));
        glGenTextures(1, &s_waterTexId);
        glBindTexture(0, s_waterTexId);
        if (glTexImage2D(0, 0, GL_RGB256, TEXTURE_SIZE_16, TEXTURE_SIZE_16, 0,
                         TEXGEN_TEXCOORD | GL_TEXTURE_WRAP_S | GL_TEXTURE_WRAP_T, waterPx)) {
            glColorTableEXT(0, 0, 256, 0, 0, s_terrainPal);
        } else {
            s_waterTexId = s_terrainTexId;
        }

        // Extract 16x16 T_SAND tile into a dedicated repeating texture (256 B VRAM!) for greedy ocean floors!
        alignas(4) uint8_t sandPx[16 * 16];
        const int sx = (T_SAND & 15) * 16;
        const int sy = (T_SAND >> 4) * 16;
        for (int y = 0; y < 16; y++) {
            memcpy(sandPx + y * 16, s_terrainPx + (sy + y) * 256 + sx, 16);
        }
        DC_FlushRange(sandPx, sizeof(sandPx));
        glGenTextures(1, &s_sandTexId);
        glBindTexture(0, s_sandTexId);
        if (glTexImage2D(0, 0, GL_RGB256, TEXTURE_SIZE_16, TEXTURE_SIZE_16, 0,
                         TEXGEN_TEXCOORD | GL_TEXTURE_WRAP_S | GL_TEXTURE_WRAP_T, sandPx)) {
            glColorTableEXT(0, 0, 256, 0, 0, s_terrainPal);
        } else {
            s_sandTexId = s_terrainTexId;
        }
    }
    if (okI) s_itemsTexId   = uploadTex(s_itemsPx,   s_itemsPal,   TEXTURE_SIZE_256, TEXTURE_SIZE_256);

    // Load 64x64 / 64x32 entity skins into VRAM Bank D using one shared 4 KB scratch buffer!
    alignas(4) static uint8_t  entPx[64 * 64];
    alignas(4) static uint16_t entPal[256];
    loadPlayerSkin(0);

    static const char* const MOB_NAME[12] = {
        "pig", "sheep", "zombie", "pigzombie",
        "cow", "chicken", "skeleton", "spider", "boomer",
        "settler", "sentinel", "dog"
    };
    static const int MOB_H_PX[12] = { 32, 64, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32 };
    static const int MOB_H_GL[12] = {
        TEXTURE_SIZE_32, TEXTURE_SIZE_64, TEXTURE_SIZE_32, TEXTURE_SIZE_32,
        TEXTURE_SIZE_32, TEXTURE_SIZE_32, TEXTURE_SIZE_32, TEXTURE_SIZE_32, TEXTURE_SIZE_32,
        TEXTURE_SIZE_32, TEXTURE_SIZE_32, TEXTURE_SIZE_32
    };

    for (int i = 0; i < 12; i++) {
        bool mobOk = hasPack && loadMobFromPack(packRoot, i, entPx, entPal);
        if (!mobOk) mobOk = loadSheetWithSdOverride(MOB_NAME[i], 64, MOB_H_PX[i], entPx, entPal, false);
        if (mobOk) s_mobTexId[i] = uploadTex(entPx, entPal, TEXTURE_SIZE_64, MOB_H_GL[i]);
    }

    return okT && okI && s_terrainTexId >= 0 && s_itemsTexId >= 0;
}

bool Atlas::reload(int skinId) {
    const bool ok = init();
    loadPlayerSkin(skinId);
    return ok;
}

bool Atlas::loadPlayerSkin(int skinId) {
    alignas(4) static uint8_t  skinPx[64 * 64];
    alignas(4) static uint16_t skinPal[256];

    if (!SkinManager::loadSkinBuffers(skinId, skinPx, skinPal)) return false;

    if (s_charTexId >= 0) {
        glDeleteTextures(1, &s_charTexId);
        s_charTexId = -1;
    }
    s_charTexId = uploadTex(skinPx, skinPal, TEXTURE_SIZE_64, TEXTURE_SIZE_64);
    return s_charTexId >= 0;
}

int  Atlas::textureId()      { return s_terrainTexId; }
int  Atlas::waterTextureId() { return s_waterTexId >= 0 ? s_waterTexId : s_terrainTexId; }
int  Atlas::sandTextureId()  { return s_sandTexId  >= 0 ? s_sandTexId  : s_terrainTexId; }
int  Atlas::itemsTextureId() { return s_itemsTexId; }
int  Atlas::charTextureId()  { return s_charTexId; }
int  Atlas::mobTextureId(uint8_t mobType) { return mobType < 12 ? s_mobTexId[mobType] : -1; }
bool Atlas::isGrayscaleFoliage() { return s_grayscaleFoliage; }

void Atlas::drawTileIcon(u16* fb, int dstX, int dstY, int sizePx, uint16_t tileId) {
    if (!fb || sizePx <= 0) return;

    const bool isItem = isItemsTile(tileId);
    const uint8_t*  pxSheet  = isItem ? s_itemsPx  : s_terrainPx;
    const uint16_t* palSheet = isItem ? s_itemsPal : s_terrainPal;

    const int idx16 = (int)(tileId & 0xFFu);
    const int baseX = (idx16 & 15) * 16;
    const int baseY = (idx16 >> 4) * 16;

    for (int y = 0; y < sizePx; y++) {
        const int py = dstY + y;
        if ((unsigned)py >= 192u) continue;
        const int sy = (y * 16) / sizePx;
        const uint8_t* srcRow = pxSheet + (baseY + sy) * 256 + baseX;
        u16* dstRow = fb + py * 256;
        for (int x = 0; x < sizePx; x++) {
            const int px = dstX + x;
            if ((unsigned)px >= 256u) continue;
            const uint8_t idx = srcRow[(x * 16) / sizePx];
            if (idx == 0) continue;
            u16 c = palSheet[idx] | BIT(15);
            if (!isItem && s_grayscaleFoliage && isGrassTintTile(tileId)) c = tintRgb15(c, 19, 30, 15);
            dstRow[px] = c;
        }
    }
}

bool Atlas::isCubeBlock(uint8_t itemId) {
    if (!Blocks::isPlaceable(itemId)) return false;
    switch (itemId) {
        case BLK_TORCH:
        case BLK_LADDER:
        case BLK_RAIL:
        case BLK_DOOR:
        case BLK_BED:
        case BLK_VINES:
        case BLK_TALL_GRASS:
        case BLK_FLOWER_YELLOW:
        case BLK_FLOWER_RED:
        case BLK_IRON_BARS:
        case BLK_GLASS_PANE:
        case BLK_COBWEB:
            return false;
        default:
            return true;
    }
}

void Atlas::drawItemIcon(u16* fb, int dstX, int dstY, int sizePx, uint8_t itemId) {
    if (!fb || sizePx <= 0 || itemId == BLK_AIR) return;

    const ItemInfo& inf = Blocks::info(itemId);
    if (!isCubeBlock(itemId)) {
        drawTileIcon(fb, dstX, dstY, sizePx, inf.tileSide);
        return;
    }

    // Authentic BlockCraftDS isometric 3D block preview sampled directly from built-in CC0 terrain.png!
    // Top face = 100% brightness | Left face = 80% | Right face = 62%
    const int hw = (sizePx >= 22) ? 10 : ((sizePx >= 16) ? 7 : (sizePx * 5 / 12));
    const int hh = hw / 2;          // 5 for 24px, 3 for 16px
    const int sideH = hh * 2 + 1;   // 11 for 24px, 7 for 16px
    const int cx = dstX + sizePx / 2;
    const int topY = dstY + (sizePx - (hh * 2 + sideH)) / 2;

    const uint16_t tTop = inf.tileTop;
    // Show authentic front face on Left and side face on Right for Furnace/Chest/Crafting Table
    const uint16_t tLeft  = inf.tileSide;
    const uint16_t tRight = (itemId == BLK_FURNACE) ? (uint16_t)T_FURNACE_SIDE :
                            ((itemId == BLK_CHEST)  ? (uint16_t)T_CHEST_SIDE   : inf.tileSide);

    auto sampleTile = [&](uint16_t tileId, int u, int v, int shade32) -> u16 {
        const int idx16 = (int)(tileId & 0xFFu);
        const int bx = (idx16 & 15) * 16 + (u & 15);
        const int by = (idx16 >> 4) * 16 + (v & 15);
        const uint8_t pi = s_terrainPx[by * 256 + bx];
        if (pi == 0) return 0;
        u16 c = s_terrainPal[pi] | BIT(15);
        if (s_grayscaleFoliage && isGrassTintTile(tileId)) c = tintRgb15(c, 19, 30, 15);
        if (tileId == T_PORTAL)                            c = tintRgb15(c, 26, 10, 31);
        if (shade32 < 32)                                  c = tintRgb15(c, shade32, shade32, shade32);
        return c;
    };

    // 1. Top Diamond Face (100% brightness)
    const int diamH = hh * 2;
    const int den = hw * 2;
    for (int dy = 0; dy <= diamH; dy++) {
        const int py = topY + dy;
        if ((unsigned)py >= 192u) continue;
        // Horizontal span of diamond at row dy
        const int span = (dy <= hh) ? ((dy * hw) / hh) : (((diamH - dy) * hw) / hh);
        u16* row = fb + py * 256;
        for (int dx = -span; dx < span; dx++) {
            const int px = cx + dx;
            if ((unsigned)px >= 256u) continue;
            int u = ((dy * 2 + dx) * 16) / den;
            int v = ((dy * 2 - dx) * 16) / den;
            if (u < 0) u = 0; else if (u > 15) u = 15;
            if (v < 0) v = 0; else if (v > 15) v = 15;
            const u16 c = sampleTile(tTop, u, v, 32);
            if (c != 0) row[px] = c;
        }
    }

    // 2. Left Side Parallelogram (80% brightness = 26/32)
    for (int lx = 0; lx < hw; lx++) {
        const int px = (cx - hw) + lx;
        if ((unsigned)px >= 256u) continue;
        const int yStart = topY + hh + (lx * hh) / hw;
        const int u = (lx * 16) / hw;
        for (int ly = 0; ly < sideH; ly++) {
            const int py = yStart + ly;
            if ((unsigned)py >= 192u) continue;
            const int v = (ly * 16) / sideH;
            const u16 c = sampleTile(tLeft, u, v, 26);
            if (c != 0) fb[py * 256 + px] = c;
        }
    }

    // 3. Right Side Parallelogram (62% brightness = 20/32)
    for (int rx = 0; rx < hw; rx++) {
        const int px = cx + rx;
        if ((unsigned)px >= 256u) continue;
        const int yStart = topY + diamH - ((rx + 1) * hh) / hw;
        const int u = (rx * 16) / hw;
        for (int ly = 0; ly < sideH; ly++) {
            const int py = yStart + ly;
            if ((unsigned)py >= 192u) continue;
            const int v = (ly * 16) / sideH;
            const u16 c = sampleTile(tRight, u, v, 20);
            if (c != 0) fb[py * 256 + px] = c;
        }
    }
}
