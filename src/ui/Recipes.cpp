#include "ui/Recipes.h"
#include "video/AtlasGen.h"

namespace {
    const char* const GROUP_NAMES[CG_COUNT] = {
        "Structures",
        "Tools & Weapons",
        "Food",
        "Armour",
        "Mechanisms",
        "Transport",
        "Decorations"
    };

    const uint16_t GROUP_ICONS[CG_COUNT] = {
        Atlas::T_PLANKS,
        Atlas::T_PICKAXE_IRON,
        Atlas::T_BREAD,
        Atlas::T_CHEST_IRON,
        Atlas::T_TNT_SIDE,
        Atlas::T_MINECART,
        Atlas::T_TORCH
    };

    const LceRecipe TABLE[] = {
        // 1. Structures
        { CG_STRUCTURES, BLK_PLANKS,     4, false, { {BLK_LOG, 1},    {0, 0}, {0, 0} } },
        { CG_STRUCTURES, ITM_STICK,      4, false, { {BLK_PLANKS, 2}, {0, 0}, {0, 0} } },
        { CG_STRUCTURES, BLK_SANDSTONE,  1, false, { {BLK_SAND, 4},   {0, 0}, {0, 0} } },
        { CG_STRUCTURES, BLK_BRICKS,     1, false, { {BLK_CLAY, 4},   {0, 0}, {0, 0} } },
        { CG_STRUCTURES, BLK_DOOR,       1, true,  { {BLK_PLANKS, 6}, {0, 0}, {0, 0} } },
        { CG_STRUCTURES, BLK_LADDER,     2, true,  { {ITM_STICK, 7},  {0, 0}, {0, 0} } },
        { CG_STRUCTURES, BLK_FENCE,        2, true,  { {ITM_STICK, 6},  {0, 0}, {0, 0} } },
        { CG_STRUCTURES, BLK_FENCE_GATE,   1, true,  { {BLK_PLANKS, 2}, {ITM_STICK, 4}, {0, 0} } },
        { CG_STRUCTURES, BLK_STONE_BRICKS, 4, true,  { {BLK_STONE, 4},  {0, 0}, {0, 0} } },
        { CG_STRUCTURES, BLK_MOSSY_BRICKS, 1, false, { {BLK_STONE_BRICKS, 1}, {BLK_VINES, 1}, {0, 0} } },
        { CG_STRUCTURES, BLK_GLASS_PANE,   16, true, { {BLK_GLASS, 6},  {0, 0}, {0, 0} } },
        { CG_STRUCTURES, BLK_IRON_BARS,    16, true, { {ITM_IRON_INGOT, 6}, {0, 0}, {0, 0} } },
        { CG_STRUCTURES, BLK_BOOKSHELF,    1, true,  { {BLK_PLANKS, 6}, {BLK_LOG, 3}, {0, 0} } },

        // 2. Tools & Weapons (Pickaxes, Shovels, Axes, Swords, Hoes, Bow, Bucket, Flint & Steel)
        { CG_TOOLS, ITM_WOOD_PICKAXE,    1, true,  { {BLK_PLANKS, 3}, {ITM_STICK, 2}, {0, 0} } },
        { CG_TOOLS, ITM_STONE_PICKAXE,   1, true,  { {BLK_COBBLE, 3}, {ITM_STICK, 2}, {0, 0} } },
        { CG_TOOLS, ITM_IRON_PICKAXE,    1, true,  { {ITM_IRON_INGOT, 3}, {ITM_STICK, 2}, {0, 0} } },
        { CG_TOOLS, ITM_DIAMOND_PICKAXE, 1, true,  { {ITM_DIAMOND, 3},    {ITM_STICK, 2}, {0, 0} } },
        { CG_TOOLS, ITM_WOOD_AXE,        1, true,  { {BLK_PLANKS, 3}, {ITM_STICK, 2}, {0, 0} } },
        { CG_TOOLS, ITM_STONE_AXE,       1, true,  { {BLK_COBBLE, 3}, {ITM_STICK, 2}, {0, 0} } },
        { CG_TOOLS, ITM_IRON_AXE,        1, true,  { {ITM_IRON_INGOT, 3}, {ITM_STICK, 2}, {0, 0} } },
        { CG_TOOLS, ITM_DIAMOND_AXE,     1, true,  { {ITM_DIAMOND, 3},    {ITM_STICK, 2}, {0, 0} } },
        { CG_TOOLS, ITM_WOOD_SHOVEL,     1, true,  { {BLK_PLANKS, 1}, {ITM_STICK, 2}, {0, 0} } },
        { CG_TOOLS, ITM_STONE_SHOVEL,    1, true,  { {BLK_COBBLE, 1}, {ITM_STICK, 2}, {0, 0} } },
        { CG_TOOLS, ITM_IRON_SHOVEL,     1, true,  { {ITM_IRON_INGOT, 1}, {ITM_STICK, 2}, {0, 0} } },
        { CG_TOOLS, ITM_DIAMOND_SHOVEL,  1, true,  { {ITM_DIAMOND, 1},    {ITM_STICK, 2}, {0, 0} } },
        { CG_TOOLS, ITM_WOOD_SWORD,      1, true,  { {BLK_PLANKS, 2}, {ITM_STICK, 1}, {0, 0} } },
        { CG_TOOLS, ITM_STONE_SWORD,     1, true,  { {BLK_COBBLE, 2}, {ITM_STICK, 1}, {0, 0} } },
        { CG_TOOLS, ITM_IRON_SWORD,      1, true,  { {ITM_IRON_INGOT, 2}, {ITM_STICK, 1}, {0, 0} } },
        { CG_TOOLS, ITM_DIAMOND_SWORD,   1, true,  { {ITM_DIAMOND, 2},    {ITM_STICK, 1}, {0, 0} } },
        { CG_TOOLS, ITM_SHEARS,          1, false, { {ITM_IRON_INGOT, 2}, {0, 0}, {0, 0} } },

        // 3. Food (plus Hoes)
        { CG_FOOD,  ITM_BREAD,           1, true,  { {ITM_WHEAT, 3}, {0, 0}, {0, 0} } },
        { CG_FOOD,  ITM_APPLE,           1, false, { {BLK_LEAVES, 4}, {0, 0}, {0, 0} } },
        { CG_FOOD,  BLK_MELON,           1, true,  { {ITM_MELON_SLICE, 4}, {0, 0}, {0, 0} } },
        { CG_FOOD,  ITM_WOOD_HOE,        1, true,  { {BLK_PLANKS, 2}, {ITM_STICK, 2}, {0, 0} } },
        { CG_FOOD,  ITM_STONE_HOE,       1, true,  { {BLK_COBBLE, 2}, {ITM_STICK, 2}, {0, 0} } },
        { CG_FOOD,  ITM_IRON_HOE,        1, true,  { {ITM_IRON_INGOT, 2}, {ITM_STICK, 2}, {0, 0} } },
        { CG_FOOD,  ITM_DIAMOND_HOE,     1, true,  { {ITM_DIAMOND, 2},    {ITM_STICK, 2}, {0, 0} } },

        // 4. Armour (Chain, Iron & Diamond sets + Bow/Arrows)
        { CG_ARMOUR, ITM_HELM_CHAIN,     1, true,  { {BLK_IRON_BARS, 5}, {0, 0}, {0, 0} } },
        { CG_ARMOUR, ITM_CHEST_CHAIN,    1, true,  { {BLK_IRON_BARS, 8}, {0, 0}, {0, 0} } },
        { CG_ARMOUR, ITM_LEGS_CHAIN,     1, true,  { {BLK_IRON_BARS, 7}, {0, 0}, {0, 0} } },
        { CG_ARMOUR, ITM_BOOTS_CHAIN,    1, true,  { {BLK_IRON_BARS, 4}, {0, 0}, {0, 0} } },
        { CG_ARMOUR, ITM_HELM_IRON,      1, true,  { {ITM_IRON_INGOT, 5}, {0, 0}, {0, 0} } },
        { CG_ARMOUR, ITM_CHEST_IRON,     1, true,  { {ITM_IRON_INGOT, 8}, {0, 0}, {0, 0} } },
        { CG_ARMOUR, ITM_LEGS_IRON,      1, true,  { {ITM_IRON_INGOT, 7}, {0, 0}, {0, 0} } },
        { CG_ARMOUR, ITM_BOOTS_IRON,     1, true,  { {ITM_IRON_INGOT, 4}, {0, 0}, {0, 0} } },
        { CG_ARMOUR, ITM_HELM_DIAMOND,   1, true,  { {ITM_DIAMOND, 5}, {0, 0}, {0, 0} } },
        { CG_ARMOUR, ITM_CHEST_DIAMOND,  1, true,  { {ITM_DIAMOND, 8}, {0, 0}, {0, 0} } },
        { CG_ARMOUR, ITM_LEGS_DIAMOND,   1, true,  { {ITM_DIAMOND, 7}, {0, 0}, {0, 0} } },
        { CG_ARMOUR, ITM_BOOTS_DIAMOND,  1, true,  { {ITM_DIAMOND, 4}, {0, 0}, {0, 0} } },
        { CG_ARMOUR, ITM_BOW,            1, true,  { {ITM_STICK, 3}, {BLK_WOOL, 1}, {0, 0} } },
        { CG_ARMOUR, ITM_ARROW,          4, true,  { {ITM_STICK, 1}, {BLK_COBBLE, 1}, {0, 0} } },

        // 5. Mechanisms
        { CG_MECHANISMS, BLK_TNT,        1, true,  { {BLK_SAND, 4}, {ITM_COAL, 5}, {0, 0} } },
        { CG_MECHANISMS, ITM_REDSTONE,   4, false, { {BLK_STONE, 2}, {ITM_COAL, 1}, {0, 0} } },
        { CG_MECHANISMS, ITM_BUCKET,     1, true,  { {ITM_IRON_INGOT, 3}, {0, 0}, {0, 0} } },
        { CG_MECHANISMS, ITM_FLINT_STEEL,1, false, { {ITM_IRON_INGOT, 1}, {BLK_COBBLE, 1}, {0, 0} } },

        // 6. Transport
        { CG_TRANSPORT, BLK_RAIL,        16, true, { {ITM_IRON_INGOT, 6}, {ITM_STICK, 1}, {0, 0} } },
        { CG_TRANSPORT, ITM_MINECART,     1, true, { {ITM_IRON_INGOT, 5}, {0, 0}, {0, 0} } },

        // 7. Decorations
        { CG_DECORATIONS, BLK_TORCH,          4, false, { {ITM_COAL, 1},   {ITM_STICK, 1}, {0, 0} } },
        { CG_DECORATIONS, BLK_CRAFTING_TABLE, 1, false, { {BLK_PLANKS, 4}, {0, 0}, {0, 0} } },
        { CG_DECORATIONS, BLK_FURNACE,        1, true,  { {BLK_COBBLE, 8}, {0, 0}, {0, 0} } },
        { CG_DECORATIONS, BLK_CHEST,          1, true,  { {BLK_PLANKS, 8}, {0, 0}, {0, 0} } },
        { CG_DECORATIONS, BLK_BED,            1, true,  { {BLK_WOOL, 3},   {BLK_PLANKS, 3}, {0, 0} } },
        { CG_DECORATIONS, BLK_GLOWSTONE,      1, false, { {BLK_TORCH, 4},  {BLK_GLASS, 1}, {0, 0} } },
    };
}

int Recipes::count() { return (int)(sizeof(TABLE) / sizeof(TABLE[0])); }
const LceRecipe& Recipes::at(int idx) { return TABLE[idx]; }
const char* Recipes::groupName(int group) { return GROUP_NAMES[group % CG_COUNT]; }
uint16_t Recipes::groupIconTile(int group) { return GROUP_ICONS[group % CG_COUNT]; }

bool Recipes::canCraft(const Inventory& inv, int idx, bool usingTable) {
    if (idx < 0 || idx >= count()) return false;
    const LceRecipe& r = TABLE[idx];
    if (r.requiresTable && !usingTable) return false;
    for (int i = 0; i < 3; i++) {
        if (r.ing[i].itemId != 0 && r.ing[i].count > 0) {
            if (inv.countItem(r.ing[i].itemId) < r.ing[i].count) return false;
        }
    }
    return true;
}

bool Recipes::craft(Inventory& inv, int idx, bool usingTable) {
    if (!canCraft(inv, idx, usingTable)) return false;
    const LceRecipe& r = TABLE[idx];
    for (int i = 0; i < 3; i++) {
        if (r.ing[i].itemId != 0 && r.ing[i].count > 0) {
            inv.consumeItem(r.ing[i].itemId, r.ing[i].count);
        }
    }
    inv.addItem(r.resultId, r.resultCount);
    return true;
}
