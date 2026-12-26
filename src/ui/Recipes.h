#ifndef UI_RECIPES_H
#define UI_RECIPES_H

#include <stdint.h>
#include "world/Block.h"
#include "player/Inventory.h"

// Official 7 Legacy Console Edition (LCE) Crafting Groups
enum LceCraftGroup : uint8_t {
    CG_STRUCTURES = 0,
    CG_TOOLS,
    CG_FOOD,
    CG_ARMOUR,
    CG_MECHANISMS,
    CG_TRANSPORT,
    CG_DECORATIONS,
    CG_COUNT
};

struct RecipeIng {
    uint8_t itemId;
    uint8_t count;
};

struct LceRecipe {
    uint8_t       group;
    uint8_t       resultId;
    uint8_t       resultCount;
    bool          requiresTable;
    RecipeIng     ing[3];
};

namespace Recipes {
    int              count();
    const LceRecipe& at(int idx);
    const char*      groupName(int group);
    uint16_t         groupIconTile(int group);
    bool             canCraft(const Inventory& inv, int idx, bool usingTable);
    bool             craft(Inventory& inv, int idx, bool usingTable);
}

#endif
