#ifndef VIDEO_ATLASGEN_H
#define VIDEO_ATLASGEN_H

#include <nds.h>
#include <stdint.h>

// Built-in CC0 texture sheets loaded from NitroFS (grit 8-bit indexed + palette):
//   - terrain.img.bin (256x256, 64 KB) -> VRAM Bank A (0..64 KB)
//   - items.img.bin   (256x256, 64 KB) -> VRAM Bank A (64..128 KB)
//   - char.img.bin    (64x64,    4 KB) -> VRAM Bank D
// Tile IDs 0..255 reference terrain.png (row*16 + col); IDs with ITEMS_SHEET (0x100) reference items.png.
namespace Atlas {
    static constexpr uint16_t ITEMS_SHEET = 0x100u;

    enum Tile : uint16_t {
        // --- terrain.png (row * 16 + col) ---
        T_GRASS_TOP      = 0 * 16 + 0,   // grayscale -> tinted grass green!
        T_STONE          = 0 * 16 + 1,
        T_DIRT           = 0 * 16 + 2,
        T_GRASS_SIDE     = 0 * 16 + 3,
        T_PLANKS         = 0 * 16 + 4,
        T_BRICKS         = 0 * 16 + 7,
        T_TNT_SIDE       = 0 * 16 + 8,
        T_TNT_TOP        = 0 * 16 + 9,
        T_TNT_BOTTOM     = 0 * 16 + 10,
        T_COBWEB         = 0 * 16 + 11,
        T_FLOWER_RED     = 0 * 16 + 12,
        T_FLOWER_YELLOW  = 0 * 16 + 13,

        T_COBBLE         = 1 * 16 + 0,
        T_BEDROCK        = 1 * 16 + 1,
        T_SAND           = 1 * 16 + 2,
        T_LOG_SIDE       = 1 * 16 + 4,
        T_LOG_TOP        = 1 * 16 + 5,
        T_CHEST_TOP      = 1 * 16 + 9,
        T_CHEST_SIDE     = 1 * 16 + 10,
        T_CHEST_FRONT    = 1 * 16 + 11,

        T_GOLD_ORE       = 2 * 16 + 0,
        T_IRON_ORE       = 2 * 16 + 1,
        T_COAL_ORE       = 2 * 16 + 2,
        T_BOOKSHELF      = 2 * 16 + 3,
        T_OBSIDIAN       = 2 * 16 + 5,
        T_TALL_GRASS     = 2 * 16 + 7,   // grayscale -> tinted grass green!
        T_CRAFT_TOP      = 2 * 16 + 11,
        T_FURNACE_FRONT  = 2 * 16 + 12,
        T_FURNACE_SIDE   = 2 * 16 + 13,

        T_SPONGE         = 3 * 16 + 0,
        T_GLASS          = 3 * 16 + 1,
        T_DIAMOND_ORE    = 3 * 16 + 2,
        T_LEAVES         = 3 * 16 + 4,   // grayscale -> tinted foliage green!
        T_CRAFT_SIDE     = 3 * 16 + 11,
        T_FURNACE_TOP    = 3 * 16 + 14,

        T_WOOL_WHITE     = 4 * 16 + 0,
        T_IRON_BARS      = 4 * 16 + 1,   // metal grate tile (spawner bars)
        T_SNOW           = 4 * 16 + 2,
        T_CLAY           = 4 * 16 + 8,
        T_STONE_BRICKS   = 0 * 16 + 5,   // chiseled stone slab / brick tile
        T_MELON_SIDE     = 6 * 16 + 10,  // mossy/melon green tile
        T_MELON_TOP      = 6 * 16 + 6,   // pumpkin/melon stem top
        T_VINES          = 3 * 16 + 4,   // foliage green vines

        T_TORCH          = 5 * 16 + 0,
        T_DOOR_BLOCK     = 5 * 16 + 1,
        T_LADDER         = 5 * 16 + 3,

        T_MOSSY_BRICKS   = 6 * 16 + 4,
        T_CRACKED_BRICKS = 6 * 16 + 5,
        T_NETHERRACK     = 6 * 16 + 7,
        T_GLOWSTONE      = 6 * 16 + 9,
        T_MUSHROOM_RED   = 7 * 16 + 13,
        T_MUSHROOM_BROWN = 7 * 16 + 14,
        T_MUSHROOM_STEM  = 8 * 16 + 13,

        T_RAIL           = 8 * 16 + 0,
        T_SANDSTONE_TOP  = 11 * 16 + 0,
        T_SANDSTONE_SIDE = 12 * 16 + 0,
        T_PORTAL         = 12 * 16 + 1,   // purple swirl / wool tile tinted vibrant portal violet
        T_WATER          = 12 * 16 + 13,
        T_LAVA           = 14 * 16 + 13,
        T_DESTROY_0      = 15 * 16 + 0,   // 10 built-in CC0 block break crack stages (15*16 + 0..9)

        // --- items.png (ITEMS_SHEET | (row * 16 + col)) ---
        T_HELM_CHAIN     = ITEMS_SHEET | (0 * 16 + 1),
        T_HELM_IRON      = ITEMS_SHEET | (0 * 16 + 2),
        T_HELM_DIAMOND   = ITEMS_SHEET | (0 * 16 + 3),
        T_FLINT_STEEL    = ITEMS_SHEET | (0 * 16 + 5),
        T_COAL_ITEM      = ITEMS_SHEET | (0 * 16 + 7),
        T_APPLE          = ITEMS_SHEET | (0 * 16 + 10),

        T_CHEST_CHAIN    = ITEMS_SHEET | (1 * 16 + 1),
        T_CHEST_IRON     = ITEMS_SHEET | (1 * 16 + 2),
        T_CHEST_DIAMOND  = ITEMS_SHEET | (1 * 16 + 3),
        T_BOW            = ITEMS_SHEET | (1 * 16 + 5),
        T_IRON_INGOT     = ITEMS_SHEET | (1 * 16 + 7),
        T_WHEAT          = ITEMS_SHEET | (1 * 16 + 9),
        T_BONE           = ITEMS_SHEET | (1 * 16 + 12),

        T_LEGS_CHAIN     = ITEMS_SHEET | (2 * 16 + 1),
        T_LEGS_IRON      = ITEMS_SHEET | (2 * 16 + 2),
        T_LEGS_DIAMOND   = ITEMS_SHEET | (2 * 16 + 3),
        T_ARROW          = ITEMS_SHEET | (2 * 16 + 5),
        T_GOLD_INGOT     = ITEMS_SHEET | (2 * 16 + 7),
        T_BREAD          = ITEMS_SHEET | (2 * 16 + 9),
        T_DOOR           = ITEMS_SHEET | (2 * 16 + 11),
        T_BED            = ITEMS_SHEET | (2 * 16 + 13),

        T_BOOTS_CHAIN    = ITEMS_SHEET | (3 * 16 + 1),
        T_BOOTS_IRON     = ITEMS_SHEET | (3 * 16 + 2),
        T_BOOTS_DIAMOND  = ITEMS_SHEET | (3 * 16 + 3),
        T_STICK          = ITEMS_SHEET | (3 * 16 + 5),
        T_DIAMOND_ITEM   = ITEMS_SHEET | (3 * 16 + 7),
        T_REDSTONE_DUST  = ITEMS_SHEET | (3 * 16 + 8),

        T_SWORD_WOOD     = ITEMS_SHEET | (4 * 16 + 0),
        T_SWORD_STONE    = ITEMS_SHEET | (4 * 16 + 1),
        T_SWORD_IRON     = ITEMS_SHEET | (4 * 16 + 2),
        T_SWORD_DIAMOND  = ITEMS_SHEET | (4 * 16 + 3),
        T_BUCKET_EMPTY   = ITEMS_SHEET | (4 * 16 + 10),
        T_BUCKET_WATER   = ITEMS_SHEET | (4 * 16 + 11),
        T_BUCKET_LAVA    = ITEMS_SHEET | (4 * 16 + 12),

        T_SHOVEL_WOOD    = ITEMS_SHEET | (5 * 16 + 0),
        T_SHOVEL_STONE   = ITEMS_SHEET | (5 * 16 + 1),
        T_SHOVEL_IRON    = ITEMS_SHEET | (5 * 16 + 2),
        T_SHOVEL_DIAMOND = ITEMS_SHEET | (5 * 16 + 3),
        T_PORK_RAW       = ITEMS_SHEET | (5 * 16 + 7),
        T_PORK_COOKED    = ITEMS_SHEET | (5 * 16 + 8),
        T_ROTTEN_FLESH   = ITEMS_SHEET | (5 * 16 + 11),
        T_MELON_SLICE    = ITEMS_SHEET | (5 * 16 + 12),
        T_SHEARS         = ITEMS_SHEET | (5 * 16 + 13),

        T_PICKAXE_WOOD   = ITEMS_SHEET | (6 * 16 + 0),
        T_PICKAXE_STONE  = ITEMS_SHEET | (6 * 16 + 1),
        T_PICKAXE_IRON   = ITEMS_SHEET | (6 * 16 + 2),
        T_PICKAXE_DIAMOND= ITEMS_SHEET | (6 * 16 + 3),
        T_BEEF_RAW       = ITEMS_SHEET | (6 * 16 + 9),
        T_STEAK          = ITEMS_SHEET | (6 * 16 + 10),
        T_VOID_PEARL     = ITEMS_SHEET | (6 * 16 + 11),

        T_AXE_WOOD       = ITEMS_SHEET | (7 * 16 + 0),
        T_AXE_STONE      = ITEMS_SHEET | (7 * 16 + 1),
        T_AXE_IRON       = ITEMS_SHEET | (7 * 16 + 2),
        T_AXE_DIAMOND    = ITEMS_SHEET | (7 * 16 + 3),
        T_CHICKEN_RAW    = ITEMS_SHEET | (7 * 16 + 9),
        T_CHICKEN_COOKED = ITEMS_SHEET | (7 * 16 + 10),

        T_HOE_WOOD       = ITEMS_SHEET | (8 * 16 + 0),
        T_HOE_STONE      = ITEMS_SHEET | (8 * 16 + 1),
        T_HOE_IRON       = ITEMS_SHEET | (8 * 16 + 2),
        T_HOE_DIAMOND    = ITEMS_SHEET | (8 * 16 + 3),
        T_MINECART       = ITEMS_SHEET | (8 * 16 + 7),
        T_FENCE          = T_PLANKS
    };

    bool init();
    bool reload(int skinId);           // hot-reloads active Resource Pack into VRAM Bank D (0 VRAM leak!)
    bool loadPlayerSkin(int skinId);   // replaces char texture in-place in VRAM Bank D (0 extra VRAM!)
    int  textureId();                  // terrain.png GL texture ID
    int  waterTextureId();             // dedicated 16x16 repeating built-in CC0 water texture ID
    int  sandTextureId();              // dedicated 16x16 repeating sand texture ID for greedy ocean floor!
    int  itemsTextureId();             // items.png GL texture ID
    int  charTextureId();              // active player TU5 skin (64x64) GL texture ID
    int  mobTextureId(uint8_t mobType);// 0=pig, 1=sheep, 2=zombie, 3=pigzombie
    bool isGrayscaleFoliage();         // true if loaded terrain.png uses grayscale BlockCraftDS grass/leaves

    inline bool isItemsTile(uint16_t tileId) { return (tileId & ITEMS_SHEET) != 0; }
    inline bool isGrassTintTile(uint16_t tileId) { return tileId == T_GRASS_TOP || tileId == T_LEAVES || tileId == T_TALL_GRASS; }

    // Draw a 16x16 built-in CC0 tile scaled to sizePx x sizePx into a 256-wide 16-bit framebuffer.
    void drawTileIcon(u16* fb, int dstX, int dstY, int sizePx, uint16_t tileId);

    // Returns true for full 3D solid/cube blocks rendered as isometric cubes in UI and 3D world drops.
    bool isCubeBlock(uint8_t itemId);

    // Draw an authentic BlockCraftDS UI icon: isometric 3D textured cube for blocks, crisp 2D sprite for items/tools!
    void drawItemIcon(u16* fb, int dstX, int dstY, int sizePx, uint8_t itemId);
}

#endif
