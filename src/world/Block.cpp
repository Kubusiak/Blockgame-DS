#include "world/Block.h"
#include "video/AtlasGen.h"

namespace {
    constexpr inline u16 mrgb(int r, int g, int b) {
        return (u16)(0x8000 | (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
    }

    const ItemInfo EMPTY_INFO = { "", 0, 0, 0, BF_NONE, BLK_AIR, 64, mrgb(64, 68, 76) };

    const ItemInfo BLOCK_TABLE[] = {
        // 0: AIR
        { "",                0, 0, 0, BF_NONE, BLK_AIR, 64, mrgb(64, 68, 76) },
        // 1: STONE
        { "Stone",           Atlas::T_STONE, Atlas::T_STONE, Atlas::T_STONE, BF_SOLID | BF_OPAQUE, BLK_COBBLE, 64, mrgb(122, 122, 126) },
        // 2: GRASS
        { "Grass Block",     Atlas::T_GRASS_TOP, Atlas::T_GRASS_SIDE, Atlas::T_DIRT, BF_SOLID | BF_OPAQUE, BLK_DIRT, 64, mrgb(96, 172, 66) },
        // 3: DIRT
        { "Dirt",            Atlas::T_DIRT, Atlas::T_DIRT, Atlas::T_DIRT, BF_SOLID | BF_OPAQUE, BLK_DIRT, 64, mrgb(134, 96, 67) },
        // 4: COBBLE
        { "Cobblestone",     Atlas::T_COBBLE, Atlas::T_COBBLE, Atlas::T_COBBLE, BF_SOLID | BF_OPAQUE, BLK_COBBLE, 64, mrgb(108, 108, 112) },
        // 5: PLANKS
        { "Oak Wood Planks", Atlas::T_PLANKS, Atlas::T_PLANKS, Atlas::T_PLANKS, BF_SOLID | BF_OPAQUE, BLK_PLANKS, 64, mrgb(164, 130, 82) },
        // 6: BEDROCK
        { "Bedrock",         Atlas::T_BEDROCK, Atlas::T_BEDROCK, Atlas::T_BEDROCK, BF_SOLID | BF_OPAQUE | BF_UNBREAKABLE, BLK_AIR, 64, mrgb(48, 48, 52) },
        // 7: WATER
        { "Water",           Atlas::T_WATER, Atlas::T_WATER, Atlas::T_WATER, BF_TRANSPARENT | BF_LIQUID, BLK_AIR, 64, mrgb(48, 102, 218) },
        // 8: SAND
        { "Sand",            Atlas::T_SAND, Atlas::T_SAND, Atlas::T_SAND, BF_SOLID | BF_OPAQUE, BLK_SAND, 64, mrgb(220, 210, 158) },
        // 9: SANDSTONE
        { "Sandstone",       Atlas::T_SANDSTONE_TOP, Atlas::T_SANDSTONE_SIDE, Atlas::T_SANDSTONE_TOP, BF_SOLID | BF_OPAQUE, BLK_SANDSTONE, 64, mrgb(212, 200, 146) },
        // 10: LOG
        { "Oak Wood",        Atlas::T_LOG_TOP, Atlas::T_LOG_SIDE, Atlas::T_LOG_TOP, BF_SOLID | BF_OPAQUE, BLK_LOG, 64, mrgb(98, 76, 48) },
        // 11: LEAVES
        { "Oak Leaves",      Atlas::T_LEAVES, Atlas::T_LEAVES, Atlas::T_LEAVES, BF_SOLID | BF_TRANSPARENT, BLK_LEAVES, 64, mrgb(56, 136, 42) },
        // 12: GLASS
        { "Glass",           Atlas::T_GLASS, Atlas::T_GLASS, Atlas::T_GLASS, BF_SOLID | BF_TRANSPARENT, BLK_AIR, 64, mrgb(196, 232, 244) },
        // 13: COAL_ORE
        { "Coal Ore",        Atlas::T_COAL_ORE, Atlas::T_COAL_ORE, Atlas::T_COAL_ORE, BF_SOLID | BF_OPAQUE, ITM_COAL, 64, mrgb(96, 96, 100) },
        // 14: IRON_ORE
        { "Iron Ore",        Atlas::T_IRON_ORE, Atlas::T_IRON_ORE, Atlas::T_IRON_ORE, BF_SOLID | BF_OPAQUE, BLK_IRON_ORE, 64, mrgb(138, 132, 128) },
        // 15: GOLD_ORE
        { "Gold Ore",        Atlas::T_GOLD_ORE, Atlas::T_GOLD_ORE, Atlas::T_GOLD_ORE, BF_SOLID | BF_OPAQUE, BLK_GOLD_ORE, 64, mrgb(168, 158, 104) },
        // 16: DIAMOND_ORE
        { "Diamond Ore",     Atlas::T_DIAMOND_ORE, Atlas::T_DIAMOND_ORE, Atlas::T_DIAMOND_ORE, BF_SOLID | BF_OPAQUE, ITM_DIAMOND, 64, mrgb(104, 168, 168) },
        // 17: BRICKS
        { "Bricks",          Atlas::T_BRICKS, Atlas::T_BRICKS, Atlas::T_BRICKS, BF_SOLID | BF_OPAQUE, BLK_BRICKS, 64, mrgb(156, 76, 58) },
        // 18: CRAFTING_TABLE
        { "Workbench",       Atlas::T_CRAFT_TOP, Atlas::T_CRAFT_SIDE, Atlas::T_PLANKS, BF_SOLID | BF_OPAQUE | BF_INTERACT, BLK_CRAFTING_TABLE, 64, mrgb(148, 108, 66) },
        // 19: FURNACE
        { "Furnace",         Atlas::T_FURNACE_TOP, Atlas::T_FURNACE_FRONT, Atlas::T_FURNACE_TOP, BF_SOLID | BF_OPAQUE | BF_INTERACT, BLK_FURNACE, 64, mrgb(112, 112, 118) },
        // 20: CHEST
        { "Chest",           Atlas::T_CHEST_TOP, Atlas::T_CHEST_FRONT, Atlas::T_CHEST_TOP, BF_SOLID | BF_OPAQUE | BF_INTERACT, BLK_CHEST, 64, mrgb(154, 112, 54) },
        // 21: SNOW
        { "Snow Block",      Atlas::T_SNOW, Atlas::T_SNOW, Atlas::T_SNOW, BF_SOLID | BF_OPAQUE, BLK_SNOW, 64, mrgb(236, 242, 248) },
        // 22: CLAY
        { "Clay",            Atlas::T_CLAY, Atlas::T_CLAY, Atlas::T_CLAY, BF_SOLID | BF_OPAQUE, BLK_CLAY, 64, mrgb(154, 162, 176) },
        // 23: OBSIDIAN
        { "Obsidian",        Atlas::T_OBSIDIAN, Atlas::T_OBSIDIAN, Atlas::T_OBSIDIAN, BF_SOLID | BF_OPAQUE, BLK_OBSIDIAN, 64, mrgb(36, 26, 54) },
        // 24: GLOWSTONE
        { "Sunstone",        Atlas::T_GLOWSTONE, Atlas::T_GLOWSTONE, Atlas::T_GLOWSTONE, BF_SOLID | BF_OPAQUE | BF_LIGHT, BLK_GLOWSTONE, 64, mrgb(242, 212, 110) },
        // 25: NETHERRACK
        { "Brimstone",       Atlas::T_NETHERRACK, Atlas::T_NETHERRACK, Atlas::T_NETHERRACK, BF_SOLID | BF_OPAQUE, BLK_NETHERRACK, 64, mrgb(124, 54, 52) },
        // 26: TNT
        { "TNT",             Atlas::T_TNT_TOP, Atlas::T_TNT_SIDE, Atlas::T_TNT_BOTTOM, BF_SOLID | BF_OPAQUE, BLK_TNT, 64, mrgb(212, 48, 40) },
        // 27: BOOKSHELF
        { "Bookshelf",       Atlas::T_PLANKS, Atlas::T_BOOKSHELF, Atlas::T_PLANKS, BF_SOLID | BF_OPAQUE, BLK_BOOKSHELF, 64, mrgb(142, 108, 72) },
        // 28: WOOL
        { "Wool",            Atlas::T_WOOL_WHITE, Atlas::T_WOOL_WHITE, Atlas::T_WOOL_WHITE, BF_SOLID | BF_OPAQUE, BLK_WOOL, 64, mrgb(228, 228, 232) },
        // 29: TORCH
        { "Torch",           Atlas::T_TORCH, Atlas::T_TORCH, Atlas::T_TORCH, BF_TRANSPARENT | BF_LIGHT, BLK_TORCH, 64, mrgb(244, 214, 96) },
        // 30: LADDER
        { "Ladder",          Atlas::T_LADDER, Atlas::T_LADDER, Atlas::T_LADDER, BF_TRANSPARENT, BLK_LADDER, 64, mrgb(154, 120, 74) },
        // 31: FENCE
        { "Fence",           Atlas::T_FENCE, Atlas::T_FENCE, Atlas::T_FENCE, BF_SOLID | BF_TRANSPARENT, BLK_FENCE, 64, mrgb(156, 122, 76) },
        // 32: DOOR
        { "Wooden Door",     Atlas::T_DOOR, Atlas::T_DOOR, Atlas::T_DOOR, BF_SOLID | BF_TRANSPARENT | BF_INTERACT, BLK_DOOR, 1, mrgb(148, 108, 62) },
        // 33: BED
        { "Bed",             Atlas::T_BED, Atlas::T_BED, Atlas::T_BED, BF_SOLID | BF_TRANSPARENT | BF_INTERACT, BLK_BED, 1, mrgb(206, 52, 48) },
        // 34: RAIL
        { "Rail",            Atlas::T_RAIL, Atlas::T_RAIL, Atlas::T_RAIL, BF_TRANSPARENT, BLK_RAIL, 64, mrgb(168, 168, 174) },
        // 35: LAVA
        { "Lava",            Atlas::T_LAVA, Atlas::T_LAVA, Atlas::T_LAVA, BF_TRANSPARENT | BF_LIQUID | BF_LIGHT, BLK_AIR, 64, mrgb(240, 112, 24) },
        // 36: PORTAL
        { "Ember Portal",    Atlas::T_PORTAL, Atlas::T_PORTAL, Atlas::T_PORTAL, BF_TRANSPARENT | BF_LIGHT | BF_UNBREAKABLE, BLK_AIR, 64, mrgb(142, 48, 226) },
        // 37: STONE_BRICKS (TU5)
        { "Stone Bricks",    Atlas::T_STONE_BRICKS, Atlas::T_STONE_BRICKS, Atlas::T_STONE_BRICKS, BF_SOLID | BF_OPAQUE, BLK_STONE_BRICKS, 64, mrgb(120, 120, 124) },
        // 38: GLASS_PANE (TU5)
        { "Glass Pane",      Atlas::T_GLASS, Atlas::T_GLASS, Atlas::T_GLASS, BF_SOLID | BF_TRANSPARENT, BLK_AIR, 64, mrgb(196, 232, 244) },
        // 39: IRON_BARS (TU5)
        { "Iron Bars",       Atlas::T_IRON_BARS, Atlas::T_IRON_BARS, Atlas::T_IRON_BARS, BF_SOLID | BF_TRANSPARENT, BLK_IRON_BARS, 64, mrgb(148, 152, 160) },
        // 40: FENCE_GATE (TU5)
        { "Fence Gate",      Atlas::T_PLANKS, Atlas::T_PLANKS, Atlas::T_PLANKS, BF_SOLID | BF_TRANSPARENT | BF_INTERACT, BLK_FENCE_GATE, 64, mrgb(160, 126, 78) },
        // 41: MELON (TU5)
        { "Melon",           Atlas::T_MELON_TOP, Atlas::T_MELON_SIDE, Atlas::T_MELON_TOP, BF_SOLID | BF_OPAQUE, ITM_MELON_SLICE, 64, mrgb(112, 178, 52) },
        // 42: VINES (TU5)
        { "Vines",           Atlas::T_VINES, Atlas::T_VINES, Atlas::T_VINES, BF_TRANSPARENT, BLK_VINES, 64, mrgb(54, 134, 42) },
        // 43: TALL_GRASS
        { "Tall Grass",      Atlas::T_TALL_GRASS, Atlas::T_TALL_GRASS, Atlas::T_TALL_GRASS, BF_TRANSPARENT, BLK_AIR, 64, mrgb(82, 162, 54) },
        // 44: FLOWER_YELLOW
        { "Dandelion",       Atlas::T_FLOWER_YELLOW, Atlas::T_FLOWER_YELLOW, Atlas::T_FLOWER_YELLOW, BF_TRANSPARENT, BLK_FLOWER_YELLOW, 64, mrgb(232, 224, 62) },
        // 45: FLOWER_RED
        { "Rose",            Atlas::T_FLOWER_RED, Atlas::T_FLOWER_RED, Atlas::T_FLOWER_RED, BF_TRANSPARENT, BLK_FLOWER_RED, 64, mrgb(220, 44, 44) },
        // 46: MOSSY_BRICKS
        { "Mossy Bricks",    Atlas::T_MOSSY_BRICKS, Atlas::T_MOSSY_BRICKS, Atlas::T_MOSSY_BRICKS, BF_SOLID | BF_OPAQUE, BLK_MOSSY_BRICKS, 64, mrgb(96, 128, 92) },
        // 47: CRACKED_BRICKS
        { "Cracked Bricks",  Atlas::T_CRACKED_BRICKS, Atlas::T_CRACKED_BRICKS, Atlas::T_CRACKED_BRICKS, BF_SOLID | BF_OPAQUE, BLK_CRACKED_BRICKS, 64, mrgb(112, 112, 116) },
        // 48: COBWEB
        { "Cobweb",          Atlas::T_COBWEB, Atlas::T_COBWEB, Atlas::T_COBWEB, BF_TRANSPARENT, BLK_WOOL, 64, mrgb(220, 224, 230) },
        // 49: SPONGE
        { "Sponge",          Atlas::T_SPONGE, Atlas::T_SPONGE, Atlas::T_SPONGE, BF_SOLID | BF_OPAQUE, BLK_SPONGE, 64, mrgb(218, 206, 78) },
        // 50: MUSHROOM_RED
        { "Red Shroom",      Atlas::T_MUSHROOM_RED, Atlas::T_MUSHROOM_RED, Atlas::T_MUSHROOM_STEM, BF_SOLID | BF_OPAQUE, BLK_MUSHROOM_RED, 64, mrgb(198, 42, 38) },
        // 51: MUSHROOM_BROWN
        { "Brown Shroom",    Atlas::T_MUSHROOM_BROWN, Atlas::T_MUSHROOM_BROWN, Atlas::T_MUSHROOM_STEM, BF_SOLID | BF_OPAQUE, BLK_MUSHROOM_BROWN, 64, mrgb(148, 110, 74) },
        // 52: MUSHROOM_STEM
        { "Shroom Stem",     Atlas::T_MUSHROOM_STEM, Atlas::T_MUSHROOM_STEM, Atlas::T_MUSHROOM_STEM, BF_SOLID | BF_OPAQUE, BLK_MUSHROOM_STEM, 64, mrgb(216, 210, 194) },
    };

    const ItemInfo ITEM_TABLE[] = {
        // 128..
        { "Stick",           Atlas::T_STICK,           Atlas::T_STICK,           Atlas::T_STICK,           BF_NONE, ITM_STICK,           64, 0 },
        { "Coal",            Atlas::T_COAL_ITEM,       Atlas::T_COAL_ITEM,       Atlas::T_COAL_ITEM,       BF_NONE, ITM_COAL,            64, 0 },
        { "Iron Ingot",      Atlas::T_IRON_INGOT,      Atlas::T_IRON_INGOT,      Atlas::T_IRON_INGOT,      BF_NONE, ITM_IRON_INGOT,      64, 0 },
        { "Gold Ingot",      Atlas::T_GOLD_INGOT,      Atlas::T_GOLD_INGOT,      Atlas::T_GOLD_INGOT,      BF_NONE, ITM_GOLD_INGOT,      64, 0 },
        { "Diamond",         Atlas::T_DIAMOND_ITEM,    Atlas::T_DIAMOND_ITEM,    Atlas::T_DIAMOND_ITEM,    BF_NONE, ITM_DIAMOND,         64, 0 },
        { "Wooden Pickaxe",  Atlas::T_PICKAXE_WOOD,    Atlas::T_PICKAXE_WOOD,    Atlas::T_PICKAXE_WOOD,    BF_NONE, ITM_WOOD_PICKAXE,     1, 0 },
        { "Stone Pickaxe",   Atlas::T_PICKAXE_STONE,   Atlas::T_PICKAXE_STONE,   Atlas::T_PICKAXE_STONE,   BF_NONE, ITM_STONE_PICKAXE,    1, 0 },
        { "Iron Pickaxe",    Atlas::T_PICKAXE_IRON,    Atlas::T_PICKAXE_IRON,    Atlas::T_PICKAXE_IRON,    BF_NONE, ITM_IRON_PICKAXE,     1, 0 },
        { "Diamond Pickaxe", Atlas::T_PICKAXE_DIAMOND, Atlas::T_PICKAXE_DIAMOND, Atlas::T_PICKAXE_DIAMOND, BF_NONE, ITM_DIAMOND_PICKAXE,  1, 0 },
        { "Wooden Sword",    Atlas::T_SWORD_WOOD,      Atlas::T_SWORD_WOOD,      Atlas::T_SWORD_WOOD,      BF_NONE, ITM_WOOD_SWORD,       1, 0 },
        { "Stone Sword",     Atlas::T_SWORD_STONE,     Atlas::T_SWORD_STONE,     Atlas::T_SWORD_STONE,     BF_NONE, ITM_STONE_SWORD,      1, 0 },
        { "Iron Sword",      Atlas::T_SWORD_IRON,      Atlas::T_SWORD_IRON,      Atlas::T_SWORD_IRON,      BF_NONE, ITM_IRON_SWORD,       1, 0 },
        { "Diamond Sword",   Atlas::T_SWORD_DIAMOND,   Atlas::T_SWORD_DIAMOND,   Atlas::T_SWORD_DIAMOND,   BF_NONE, ITM_DIAMOND_SWORD,    1, 0 },
        { "Bread",           Atlas::T_BREAD,           Atlas::T_BREAD,           Atlas::T_BREAD,           BF_NONE, ITM_BREAD,           64, 0 },
        { "Apple",           Atlas::T_APPLE,           Atlas::T_APPLE,           Atlas::T_APPLE,           BF_NONE, ITM_APPLE,           64, 0 },
        { "Iron Helmet",     Atlas::T_HELM_IRON,       Atlas::T_HELM_IRON,       Atlas::T_HELM_IRON,       BF_NONE, ITM_HELM_IRON,        1, 0 },
        { "Iron Chestplate", Atlas::T_CHEST_IRON,      Atlas::T_CHEST_IRON,      Atlas::T_CHEST_IRON,      BF_NONE, ITM_CHEST_IRON,       1, 0 },
        { "Iron Leggings",   Atlas::T_LEGS_IRON,       Atlas::T_LEGS_IRON,       Atlas::T_LEGS_IRON,       BF_NONE, ITM_LEGS_IRON,        1, 0 },
        { "Iron Boots",      Atlas::T_BOOTS_IRON,      Atlas::T_BOOTS_IRON,      Atlas::T_BOOTS_IRON,      BF_NONE, ITM_BOOTS_IRON,       1, 0 },
        { "Ruby Dust",       Atlas::T_REDSTONE_DUST,   Atlas::T_REDSTONE_DUST,   Atlas::T_REDSTONE_DUST,   BF_NONE, ITM_REDSTONE,        64, 0 },
        { "Minecart",        Atlas::T_MINECART,        Atlas::T_MINECART,        Atlas::T_MINECART,        BF_NONE, ITM_MINECART,         1, 0 },
        { "Flint & Steel",   Atlas::T_FLINT_STEEL,     Atlas::T_FLINT_STEEL,     Atlas::T_FLINT_STEEL,     BF_NONE, ITM_FLINT_STEEL,      1, 0 },
        { "Bow",             Atlas::T_BOW,             Atlas::T_BOW,             Atlas::T_BOW,             BF_NONE, ITM_BOW,             1, 0 },
        { "Arrow",           Atlas::T_ARROW,           Atlas::T_ARROW,           Atlas::T_ARROW,           BF_NONE, ITM_ARROW,          64, 0 },
        { "Melon Slice",     Atlas::T_MELON_SLICE,     Atlas::T_MELON_SLICE,     Atlas::T_MELON_SLICE,     BF_NONE, ITM_MELON_SLICE,    64, 0 },
        { "Wooden Shovel",   Atlas::T_SHOVEL_WOOD,     Atlas::T_SHOVEL_WOOD,     Atlas::T_SHOVEL_WOOD,     BF_NONE, ITM_WOOD_SHOVEL,     1, 0 },
        { "Stone Shovel",    Atlas::T_SHOVEL_STONE,    Atlas::T_SHOVEL_STONE,    Atlas::T_SHOVEL_STONE,    BF_NONE, ITM_STONE_SHOVEL,    1, 0 },
        { "Iron Shovel",     Atlas::T_SHOVEL_IRON,     Atlas::T_SHOVEL_IRON,     Atlas::T_SHOVEL_IRON,     BF_NONE, ITM_IRON_SHOVEL,     1, 0 },
        { "Diamond Shovel",  Atlas::T_SHOVEL_DIAMOND,  Atlas::T_SHOVEL_DIAMOND,  Atlas::T_SHOVEL_DIAMOND,  BF_NONE, ITM_DIAMOND_SHOVEL,  1, 0 },
        { "Wooden Axe",      Atlas::T_AXE_WOOD,        Atlas::T_AXE_WOOD,        Atlas::T_AXE_WOOD,        BF_NONE, ITM_WOOD_AXE,        1, 0 },
        { "Stone Axe",       Atlas::T_AXE_STONE,       Atlas::T_AXE_STONE,       Atlas::T_AXE_STONE,       BF_NONE, ITM_STONE_AXE,       1, 0 },
        { "Iron Axe",        Atlas::T_AXE_IRON,        Atlas::T_AXE_IRON,        Atlas::T_AXE_IRON,        BF_NONE, ITM_IRON_AXE,        1, 0 },
        { "Diamond Axe",     Atlas::T_AXE_DIAMOND,     Atlas::T_AXE_DIAMOND,     Atlas::T_AXE_DIAMOND,     BF_NONE, ITM_DIAMOND_AXE,     1, 0 },
        { "Wooden Hoe",      Atlas::T_HOE_WOOD,        Atlas::T_HOE_WOOD,        Atlas::T_HOE_WOOD,        BF_NONE, ITM_WOOD_HOE,        1, 0 },
        { "Stone Hoe",       Atlas::T_HOE_STONE,       Atlas::T_HOE_STONE,       Atlas::T_HOE_STONE,       BF_NONE, ITM_STONE_HOE,       1, 0 },
        { "Iron Hoe",        Atlas::T_HOE_IRON,        Atlas::T_HOE_IRON,        Atlas::T_HOE_IRON,        BF_NONE, ITM_IRON_HOE,        1, 0 },
        { "Diamond Hoe",     Atlas::T_HOE_DIAMOND,     Atlas::T_HOE_DIAMOND,     Atlas::T_HOE_DIAMOND,     BF_NONE, ITM_DIAMOND_HOE,     1, 0 },
        { "Raw Porkchop",    Atlas::T_PORK_RAW,        Atlas::T_PORK_RAW,        Atlas::T_PORK_RAW,        BF_NONE, ITM_PORK_RAW,       64, 0 },
        { "Cooked Porkchop", Atlas::T_PORK_COOKED,     Atlas::T_PORK_COOKED,     Atlas::T_PORK_COOKED,     BF_NONE, ITM_PORK_COOKED,    64, 0 },
        { "Bucket",          Atlas::T_BUCKET_EMPTY,    Atlas::T_BUCKET_EMPTY,    Atlas::T_BUCKET_EMPTY,    BF_NONE, ITM_BUCKET,         16, 0 },
        { "Water Bucket",    Atlas::T_BUCKET_WATER,    Atlas::T_BUCKET_WATER,    Atlas::T_BUCKET_WATER,    BF_NONE, ITM_WATER_BUCKET,    1, 0 },
        { "Lava Bucket",     Atlas::T_BUCKET_LAVA,     Atlas::T_BUCKET_LAVA,     Atlas::T_BUCKET_LAVA,     BF_NONE, ITM_LAVA_BUCKET,     1, 0 },
        { "Diamond Helmet",  Atlas::T_HELM_DIAMOND,    Atlas::T_HELM_DIAMOND,    Atlas::T_HELM_DIAMOND,    BF_NONE, ITM_HELM_DIAMOND,    1, 0 },
        { "Diamond Chest",   Atlas::T_CHEST_DIAMOND,   Atlas::T_CHEST_DIAMOND,   Atlas::T_CHEST_DIAMOND,   BF_NONE, ITM_CHEST_DIAMOND,   1, 0 },
        { "Diamond Legs",    Atlas::T_LEGS_DIAMOND,    Atlas::T_LEGS_DIAMOND,    Atlas::T_LEGS_DIAMOND,    BF_NONE, ITM_LEGS_DIAMOND,    1, 0 },
        { "Diamond Boots",   Atlas::T_BOOTS_DIAMOND,   Atlas::T_BOOTS_DIAMOND,   Atlas::T_BOOTS_DIAMOND,   BF_NONE, ITM_BOOTS_DIAMOND,   1, 0 },
        { "Wheat",           Atlas::T_WHEAT,           Atlas::T_WHEAT,           Atlas::T_WHEAT,           BF_NONE, ITM_WHEAT,          64, 0 },
        { "Bone",            Atlas::T_BONE,            Atlas::T_BONE,            Atlas::T_BONE,            BF_NONE, ITM_BONE,           64, 0 },
        { "Shears",          Atlas::T_SHEARS,          Atlas::T_SHEARS,          Atlas::T_SHEARS,          BF_NONE, ITM_SHEARS,          1, 0 },
        { "Raw Beef",        Atlas::T_BEEF_RAW,        Atlas::T_BEEF_RAW,        Atlas::T_BEEF_RAW,        BF_NONE, ITM_BEEF_RAW,       64, 0 },
        { "Steak",           Atlas::T_STEAK,           Atlas::T_STEAK,           Atlas::T_STEAK,           BF_NONE, ITM_STEAK,          64, 0 },
        { "Raw Chicken",     Atlas::T_CHICKEN_RAW,     Atlas::T_CHICKEN_RAW,     Atlas::T_CHICKEN_RAW,     BF_NONE, ITM_CHICKEN_RAW,    64, 0 },
        { "Cooked Chicken",  Atlas::T_CHICKEN_COOKED,  Atlas::T_CHICKEN_COOKED,  Atlas::T_CHICKEN_COOKED,  BF_NONE, ITM_CHICKEN_COOKED, 64, 0 },
        { "Rotten Flesh",    Atlas::T_ROTTEN_FLESH,    Atlas::T_ROTTEN_FLESH,    Atlas::T_ROTTEN_FLESH,    BF_NONE, ITM_ROTTEN_FLESH,   64, 0 },
        { "Void Pearl",      Atlas::T_VOID_PEARL,      Atlas::T_VOID_PEARL,      Atlas::T_VOID_PEARL,      BF_NONE, ITM_VOID_PEARL,     16, 0 },
        { "Chain Helmet",    Atlas::T_HELM_CHAIN,      Atlas::T_HELM_CHAIN,      Atlas::T_HELM_CHAIN,      BF_NONE, ITM_HELM_CHAIN,      1, 0 },
        { "Chain Chest",     Atlas::T_CHEST_CHAIN,     Atlas::T_CHEST_CHAIN,     Atlas::T_CHEST_CHAIN,     BF_NONE, ITM_CHEST_CHAIN,     1, 0 },
        { "Chain Legs",      Atlas::T_LEGS_CHAIN,      Atlas::T_LEGS_CHAIN,      Atlas::T_LEGS_CHAIN,      BF_NONE, ITM_LEGS_CHAIN,      1, 0 },
        { "Chain Boots",     Atlas::T_BOOTS_CHAIN,     Atlas::T_BOOTS_CHAIN,     Atlas::T_BOOTS_CHAIN,     BF_NONE, ITM_BOOTS_CHAIN,     1, 0 },
    };

    constexpr int BLOCK_COUNT = (int)(sizeof(BLOCK_TABLE) / sizeof(BLOCK_TABLE[0]));
    constexpr int ITEM_COUNT  = (int)(sizeof(ITEM_TABLE) / sizeof(ITEM_TABLE[0]));
}

const ItemInfo& Blocks::info(uint8_t id) {
    if (id < BLOCK_COUNT) return BLOCK_TABLE[id];
    if (id >= 128 && (id - 128) < ITEM_COUNT) return ITEM_TABLE[id - 128];
    return EMPTY_INFO;
}

uint16_t Blocks::hardnessTenths(uint8_t blockId) {
    switch (blockId) {
        case BLK_TORCH:
        case BLK_TNT:
        case BLK_TALL_GRASS:
        case BLK_FLOWER_YELLOW:
        case BLK_FLOWER_RED:     return 0;    // instant break!
        case BLK_LEAVES:
        case BLK_VINES:
        case BLK_MUSHROOM_RED:
        case BLK_MUSHROOM_BROWN:
        case BLK_MUSHROOM_STEM:
        case BLK_BED:            return 2;    // 0.2
        case BLK_GLASS:
        case BLK_GLASS_PANE:
        case BLK_GLOWSTONE:      return 3;    // 0.3
        case BLK_NETHERRACK:
        case BLK_LADDER:         return 4;    // 0.4
        case BLK_DIRT:
        case BLK_SAND:
        case BLK_SNOW:           return 5;    // 0.5
        case BLK_GRASS:
        case BLK_SPONGE:
        case BLK_CLAY:           return 6;    // 0.6
        case BLK_RAIL:           return 7;    // 0.7
        case BLK_SANDSTONE:
        case BLK_WOOL:           return 8;    // 0.8
        case BLK_MELON:          return 10;   // 1.0
        case BLK_STONE:
        case BLK_STONE_BRICKS:
        case BLK_MOSSY_BRICKS:
        case BLK_CRACKED_BRICKS:
        case BLK_BOOKSHELF:      return 15;   // 1.5
        case BLK_COBBLE:
        case BLK_PLANKS:
        case BLK_LOG:
        case BLK_BRICKS:
        case BLK_FENCE:
        case BLK_FENCE_GATE:     return 20;   // 2.0
        case BLK_CRAFTING_TABLE:
        case BLK_CHEST:          return 25;   // 2.5
        case BLK_COAL_ORE:
        case BLK_IRON_ORE:
        case BLK_GOLD_ORE:
        case BLK_DIAMOND_ORE:
        case BLK_DOOR:           return 30;   // 3.0
        case BLK_FURNACE:        return 35;   // 3.5
        case BLK_COBWEB:         return 40;   // 4.0 (cut rapidly by Sword or Shears!)
        case BLK_IRON_BARS:      return 50;   // 5.0
        case BLK_OBSIDIAN:       return 500;  // 50.0 (9.4 s with Diamond Pickaxe!)
        default:                 return 10;
    }
}

ToolKind Blocks::preferredTool(uint8_t blockId) {
    switch (blockId) {
        case BLK_STONE:
        case BLK_COBBLE:
        case BLK_SANDSTONE:
        case BLK_COAL_ORE:
        case BLK_IRON_ORE:
        case BLK_GOLD_ORE:
        case BLK_DIAMOND_ORE:
        case BLK_BRICKS:
        case BLK_FURNACE:
        case BLK_OBSIDIAN:
        case BLK_NETHERRACK:
        case BLK_RAIL:
        case BLK_STONE_BRICKS:
        case BLK_MOSSY_BRICKS:
        case BLK_CRACKED_BRICKS:
        case BLK_IRON_BARS:      return TOOL_PICKAXE;

        case BLK_GRASS:
        case BLK_DIRT:
        case BLK_SAND:
        case BLK_SNOW:
        case BLK_CLAY:           return TOOL_SHOVEL;

        case BLK_PLANKS:
        case BLK_LOG:
        case BLK_CRAFTING_TABLE:
        case BLK_CHEST:
        case BLK_BOOKSHELF:
        case BLK_LADDER:
        case BLK_FENCE:
        case BLK_FENCE_GATE:
        case BLK_DOOR:
        case BLK_MELON:
        case BLK_MUSHROOM_RED:
        case BLK_MUSHROOM_BROWN:
        case BLK_MUSHROOM_STEM:  return TOOL_AXE;

        case BLK_LEAVES:
        case BLK_VINES:
        case BLK_WOOL:
        case BLK_COBWEB:         return TOOL_SHEARS;

        default:                 return TOOL_NONE;
    }
}

uint8_t Blocks::requiredTier(uint8_t blockId) {
    switch (blockId) {
        case BLK_STONE:
        case BLK_COBBLE:
        case BLK_SANDSTONE:
        case BLK_COAL_ORE:
        case BLK_BRICKS:
        case BLK_FURNACE:
        case BLK_NETHERRACK:
        case BLK_STONE_BRICKS:
        case BLK_MOSSY_BRICKS:
        case BLK_CRACKED_BRICKS:
        case BLK_IRON_BARS:      return 1;   // Wood Pickaxe+
        case BLK_IRON_ORE:       return 2;   // Stone Pickaxe+
        case BLK_GOLD_ORE:
        case BLK_DIAMOND_ORE:    return 3;   // Iron Pickaxe+
        case BLK_OBSIDIAN:       return 4;   // Diamond Pickaxe ONLY!
        default:                 return 0;   // Harvestable by hand
    }
}

ToolKind Blocks::itemToolKind(uint8_t itemId) {
    switch (itemId) {
        case ITM_WOOD_PICKAXE:
        case ITM_STONE_PICKAXE:
        case ITM_IRON_PICKAXE:
        case ITM_DIAMOND_PICKAXE: return TOOL_PICKAXE;

        case ITM_WOOD_SHOVEL:
        case ITM_STONE_SHOVEL:
        case ITM_IRON_SHOVEL:
        case ITM_DIAMOND_SHOVEL:  return TOOL_SHOVEL;

        case ITM_WOOD_AXE:
        case ITM_STONE_AXE:
        case ITM_IRON_AXE:
        case ITM_DIAMOND_AXE:     return TOOL_AXE;

        case ITM_WOOD_SWORD:
        case ITM_STONE_SWORD:
        case ITM_IRON_SWORD:
        case ITM_DIAMOND_SWORD:   return TOOL_SWORD;

        case ITM_WOOD_HOE:
        case ITM_STONE_HOE:
        case ITM_IRON_HOE:
        case ITM_DIAMOND_HOE:     return TOOL_HOE;

        case ITM_SHEARS:          return TOOL_SHEARS;

        default:                  return TOOL_NONE;
    }
}

uint8_t Blocks::itemToolTier(uint8_t itemId) {
    switch (itemId) {
        case ITM_WOOD_PICKAXE:
        case ITM_WOOD_SHOVEL:
        case ITM_WOOD_AXE:
        case ITM_WOOD_SWORD:
        case ITM_WOOD_HOE:        return 1;

        case ITM_STONE_PICKAXE:
        case ITM_STONE_SHOVEL:
        case ITM_STONE_AXE:
        case ITM_STONE_SWORD:
        case ITM_STONE_HOE:       return 2;

        case ITM_IRON_PICKAXE:
        case ITM_IRON_SHOVEL:
        case ITM_IRON_AXE:
        case ITM_IRON_SWORD:
        case ITM_IRON_HOE:        return 3;

        case ITM_DIAMOND_PICKAXE:
        case ITM_DIAMOND_SHOVEL:
        case ITM_DIAMOND_AXE:
        case ITM_DIAMOND_SWORD:
        case ITM_DIAMOND_HOE:     return 4;

        default:                  return 0;
    }
}

uint16_t Blocks::maxDurability(uint8_t itemId) {
    switch (itemId) {
        case ITM_WOOD_PICKAXE:
        case ITM_WOOD_SHOVEL:
        case ITM_WOOD_AXE:
        case ITM_WOOD_SWORD:
        case ITM_WOOD_HOE:        return 59;

        case ITM_STONE_PICKAXE:
        case ITM_STONE_SHOVEL:
        case ITM_STONE_AXE:
        case ITM_STONE_SWORD:
        case ITM_STONE_HOE:       return 131;

        case ITM_IRON_PICKAXE:
        case ITM_IRON_SHOVEL:
        case ITM_IRON_AXE:
        case ITM_IRON_SWORD:
        case ITM_IRON_HOE:        return 250;

        case ITM_DIAMOND_PICKAXE:
        case ITM_DIAMOND_SHOVEL:
        case ITM_DIAMOND_AXE:
        case ITM_DIAMOND_SWORD:
        case ITM_DIAMOND_HOE:     return 1561;

        case ITM_FLINT_STEEL:     return 64;
        case ITM_SHEARS:          return 238;
        case ITM_BOW:             return 384;

        case ITM_HELM_CHAIN:      return 165;
        case ITM_CHEST_CHAIN:     return 240;
        case ITM_LEGS_CHAIN:      return 225;
        case ITM_BOOTS_CHAIN:     return 195;

        case ITM_HELM_IRON:       return 165;
        case ITM_CHEST_IRON:      return 240;
        case ITM_LEGS_IRON:       return 225;
        case ITM_BOOTS_IRON:      return 195;

        case ITM_HELM_DIAMOND:    return 363;
        case ITM_CHEST_DIAMOND:   return 528;
        case ITM_LEGS_DIAMOND:    return 495;
        case ITM_BOOTS_DIAMOND:   return 429;

        default:                  return 0;
    }
}

bool Blocks::canHarvest(uint8_t blockId, uint8_t heldItemId) {
    const uint8_t req = requiredTier(blockId);
    if (req == 0) return true;
    return (itemToolKind(heldItemId) == preferredTool(blockId)) && (itemToolTier(heldItemId) >= req);
}

uint16_t Blocks::breakTicks(uint8_t blockId, uint8_t heldItemId, bool inWater, bool onGround) {
    const uint16_t h10 = hardnessTenths(blockId);
    if (h10 == 0) return 0;

    // Authentic BlockCraftDS formula:
    //   harvestable   -> ticks (20 TPS) = h10 * 3 / speedMult
    //   unharvestable -> ticks (20 TPS) = h10 * 10 / speedMult
    const bool harvest = canHarvest(blockId, heldItemId);
    const ToolKind pref = preferredTool(blockId);
    const ToolKind held = itemToolKind(heldItemId);

    int speedMult = 1;
    if (held == TOOL_SHEARS && (blockId == BLK_LEAVES || blockId == BLK_VINES || blockId == BLK_WOOL || blockId == BLK_COBWEB)) {
        speedMult = 10;
    } else if (held == TOOL_SWORD && blockId == BLK_COBWEB) {
        speedMult = 12;
    } else if (pref != TOOL_NONE && held == pref) {
        const uint8_t tier = itemToolTier(heldItemId);
        if (held == TOOL_SWORD) speedMult = 3;
        else if (tier == 1) speedMult = 2;
        else if (tier == 2) speedMult = 4;
        else if (tier == 3) speedMult = 6;
        else if (tier >= 4) speedMult = 8;
    }

    uint32_t ticks = (uint32_t)h10 * (harvest ? 3u : 10u);
    ticks = (ticks + (uint32_t)speedMult - 1u) / (uint32_t)speedMult;

    if (inWater)   ticks *= 3u;
    if (!onGround) ticks *= 2u;
    if (ticks < 2u) ticks = 2u;
    if (ticks > 12000u) ticks = 12000u;
    return (uint16_t)ticks;
}

int Blocks::foodHunger(uint8_t itemId) {
    switch (itemId) {
        case ITM_STEAK:
        case ITM_PORK_COOKED:    return 8;
        case ITM_CHICKEN_COOKED: return 6;
        case ITM_BREAD:          return 5;
        case ITM_APPLE:
        case ITM_ROTTEN_FLESH:   return 4;
        case ITM_PORK_RAW:
        case ITM_BEEF_RAW:       return 3;
        case ITM_CHICKEN_RAW:
        case ITM_MELON_SLICE:    return 2;
        default:                 return 0;
    }
}

int Blocks::foodSat(uint8_t itemId) {
    switch (itemId) {
        case ITM_STEAK:
        case ITM_PORK_COOKED:    return 10;
        case ITM_CHICKEN_COOKED: return 7;
        case ITM_BREAD:          return 6;
        case ITM_APPLE:
        case ITM_PORK_RAW:
        case ITM_BEEF_RAW:       return 3;
        case ITM_CHICKEN_RAW:
        case ITM_MELON_SLICE:
        case ITM_ROTTEN_FLESH:   return 1;
        default:                 return 0;
    }
}
