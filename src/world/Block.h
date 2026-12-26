#ifndef WORLD_BLOCK_H
#define WORLD_BLOCK_H

#include <nds.h>
#include <stdint.h>

// Clean LCE Block & Item registry designed for 4 MB Nintendo DS:
//   - Placeable blocks: IDs 0..127 (with 4-bit metadata folding variants like wool/wood/slabs/orientations)
//   - Non-placeable items/tools/food/armor: IDs 128..255
// Leaves >90 free block IDs and >100 free item IDs for full TU3/TU4 + TU5 expansion without ever widening to uint16_t!
enum ItemId : uint8_t {
    // --- Placeable Blocks (0..127) ---
    BLK_AIR = 0,
    BLK_STONE,
    BLK_GRASS,
    BLK_DIRT,
    BLK_COBBLE,
    BLK_PLANKS,
    BLK_BEDROCK,
    BLK_WATER,
    BLK_SAND,
    BLK_SANDSTONE,
    BLK_LOG,
    BLK_LEAVES,
    BLK_GLASS,
    BLK_COAL_ORE,
    BLK_IRON_ORE,
    BLK_GOLD_ORE,
    BLK_DIAMOND_ORE,
    BLK_BRICKS,
    BLK_CRAFTING_TABLE,
    BLK_FURNACE,
    BLK_CHEST,
    BLK_SNOW,
    BLK_CLAY,
    BLK_OBSIDIAN,
    BLK_GLOWSTONE,
    BLK_NETHERRACK,
    BLK_TNT,
    BLK_BOOKSHELF,
    BLK_WOOL,           // 4-bit meta = 16 colors!
    BLK_TORCH,
    BLK_LADDER,
    BLK_FENCE,
    BLK_DOOR,
    BLK_BED,
    BLK_RAIL,
    BLK_LAVA,
    BLK_PORTAL,
    // --- TU5 Blocks ---
    BLK_STONE_BRICKS,
    BLK_GLASS_PANE,
    BLK_IRON_BARS,
    BLK_FENCE_GATE,
    BLK_MELON,
    BLK_VINES,
    BLK_TALL_GRASS,
    BLK_FLOWER_YELLOW,
    BLK_FLOWER_RED,
    BLK_MOSSY_BRICKS,
    BLK_CRACKED_BRICKS,
    BLK_COBWEB,
    BLK_SPONGE,
    BLK_MUSHROOM_RED,
    BLK_MUSHROOM_BROWN,
    BLK_MUSHROOM_STEM,

    // --- Non-placeable Items (128..255) ---
    ITM_STICK = 128,
    ITM_COAL,
    ITM_IRON_INGOT,
    ITM_GOLD_INGOT,
    ITM_DIAMOND,
    ITM_WOOD_PICKAXE,
    ITM_STONE_PICKAXE,
    ITM_IRON_PICKAXE,
    ITM_DIAMOND_PICKAXE,
    ITM_WOOD_SWORD,
    ITM_STONE_SWORD,
    ITM_IRON_SWORD,
    ITM_DIAMOND_SWORD,
    ITM_BREAD,
    ITM_APPLE,
    ITM_HELM_IRON,
    ITM_CHEST_IRON,
    ITM_LEGS_IRON,
    ITM_BOOTS_IRON,
    ITM_REDSTONE,
    ITM_MINECART,
    ITM_FLINT_STEEL,
    // --- TU5 Items ---
    ITM_BOW,
    ITM_ARROW,
    ITM_MELON_SLICE,
    // --- Full Survival Tools, Food, Buckets & Diamond Armor ---
    ITM_WOOD_SHOVEL,
    ITM_STONE_SHOVEL,
    ITM_IRON_SHOVEL,
    ITM_DIAMOND_SHOVEL,
    ITM_WOOD_AXE,
    ITM_STONE_AXE,
    ITM_IRON_AXE,
    ITM_DIAMOND_AXE,
    ITM_WOOD_HOE,
    ITM_STONE_HOE,
    ITM_IRON_HOE,
    ITM_DIAMOND_HOE,
    ITM_PORK_RAW,
    ITM_PORK_COOKED,
    ITM_BUCKET,
    ITM_WATER_BUCKET,
    ITM_LAVA_BUCKET,
    ITM_HELM_DIAMOND,
    ITM_CHEST_DIAMOND,
    ITM_LEGS_DIAMOND,
    ITM_BOOTS_DIAMOND,
    ITM_WHEAT,
    ITM_BONE,
    ITM_SHEARS,
    ITM_BEEF_RAW,
    ITM_STEAK,
    ITM_CHICKEN_RAW,
    ITM_CHICKEN_COOKED,
    ITM_ROTTEN_FLESH,
    ITM_VOID_PEARL,
    ITM_HELM_CHAIN,
    ITM_CHEST_CHAIN,
    ITM_LEGS_CHAIN,
    ITM_BOOTS_CHAIN
};

enum ToolKind : uint8_t {
    TOOL_NONE = 0,
    TOOL_PICKAXE,
    TOOL_SHOVEL,
    TOOL_AXE,
    TOOL_SWORD,
    TOOL_HOE,
    TOOL_SHEARS
};

enum BlockFlags : uint8_t {
    BF_NONE        = 0,
    BF_SOLID       = 1 << 0,   // collides with player/mobs
    BF_OPAQUE      = 1 << 1,   // hides neighbor faces & blocks sky light
    BF_TRANSPARENT = 1 << 2,   // cutout or translucent (leaves, glass, water)
    BF_LIQUID      = 1 << 3,   // water/lava
    BF_UNBREAKABLE = 1 << 4,   // bedrock
    BF_LIGHT       = 1 << 5,   // emits light (torch, glowstone)
    BF_INTERACT    = 1 << 6    // right-click/use opens UI (crafting table, furnace, chest)
};

struct ItemInfo {
    const char* name;
    uint16_t tileTop;
    uint16_t tileSide;
    uint16_t tileBottom;
    uint8_t  flags;
    uint8_t  dropId;
    uint8_t  maxStack;
    u16      mapColor;
};

namespace Blocks {
    const ItemInfo& info(uint8_t id);
    inline bool isPlaceable(uint8_t id)   { return id > BLK_AIR && id < 128; }
    inline bool isSolid(uint8_t id)       { return (info(id).flags & BF_SOLID) != 0; }
    inline bool isOpaque(uint8_t id)      { return (info(id).flags & BF_OPAQUE) != 0; }
    inline bool isLiquid(uint8_t id)      { return (info(id).flags & BF_LIQUID) != 0; }
    inline bool isUnbreakable(uint8_t id) { return (info(id).flags & BF_UNBREAKABLE) != 0; }
    inline bool isInteractable(uint8_t id){ return (info(id).flags & BF_INTERACT) != 0; }

    // Authentic BlockCraftDS Survival mining, tool & durability rules (zero floats, pure integer!)
    uint16_t hardnessTenths(uint8_t blockId);   // 0=instant, 5=0.5s dirt, 15=1.5s stone, 30=3.0s ore, 500=50s obsidian
    ToolKind preferredTool(uint8_t blockId);
    uint8_t  requiredTier(uint8_t blockId);     // 0=any, 1=wood+, 2=stone+, 3=iron+, 4=diamond
    ToolKind itemToolKind(uint8_t itemId);
    uint8_t  itemToolTier(uint8_t itemId);      // 0=none, 1=wood, 2=stone, 3=iron, 4=diamond
    uint16_t maxDurability(uint8_t itemId);     // 0=non-damageable, >0=tool/weapon/armor max uses
    bool     canHarvest(uint8_t blockId, uint8_t heldItemId);
    // Returns ticks (at 20 TPS) required to break blockId with heldItemId (min 1 tick; 0 for instant blocks).
    uint16_t breakTicks(uint8_t blockId, uint8_t heldItemId, bool inWater, bool onGround);
    // Food nutrition table (0 = not edible)
    int      foodHunger(uint8_t itemId);
    int      foodSat(uint8_t itemId);
}

#endif
