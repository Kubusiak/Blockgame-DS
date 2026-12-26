#ifndef PLAYER_INVENTORY_H
#define PLAYER_INVENTORY_H

#include <stdint.h>
#include "world/Block.h"

struct ItemStack {
    uint8_t id;
    uint8_t count;
    uint8_t meta;    // block metadata OR low 8 bits of tool durability damage
    uint8_t flags;   // high 8 bits of tool durability damage (for damageable items)

    bool empty() const { return id == BLK_AIR || count == 0; }
    void clear() { id = BLK_AIR; count = 0; meta = 0; flags = 0; }
    uint16_t durabilityUsed() const { return (uint16_t)((uint16_t)meta | ((uint16_t)flags << 8)); }
    void setDurabilityUsed(uint16_t d) { meta = (uint8_t)(d & 0xFFu); flags = (uint8_t)(d >> 8); }
};

class Inventory {
public:
    static constexpr int HOTBAR_SIZE = 9;
    static constexpr int BAG_SIZE    = 27;
    static constexpr int MAIN_SIZE   = HOTBAR_SIZE + BAG_SIZE;   // 36
    static constexpr int ARMOR_BASE  = MAIN_SIZE;                // 36..39
    static constexpr int ARMOR_SIZE  = 4;
    static constexpr int TOTAL_SLOTS = MAIN_SIZE + ARMOR_SIZE;   // 40

    Inventory();
    void clear();
    void populateStarterKit(bool creative);

    const ItemStack& slot(int idx) const { return m_slots[idx]; }
    ItemStack&       slot(int idx)       { return m_slots[idx]; }

    bool addItem(uint8_t id, int count, uint8_t meta = 0);
    bool addStack(const ItemStack& st);
    int  countItem(uint8_t id) const;
    bool consumeItem(uint8_t id, int count);
    void removeOne(int slotIdx);
    // Applies durability wear to a tool/weapon/armor slot; returns true if the item broke!
    bool damageItem(int slotIdx, uint16_t amount = 1);
    // Wears all currently equipped armor slots by 1; returns true if any piece broke!
    bool damageEquippedArmor();
    void swapOrMerge(int fromIdx, int toIdx, int splitMode = 0);   // splitMode: 0=all, 1=one(L), 2=half(R)
    // One-click quick-equip: moves an armor piece directly into its matching armor slot (or unequips back to bag).
    bool quickEquipArmor(int fromIdx);
    int  armorPoints() const;

private:
    ItemStack m_slots[TOTAL_SLOTS];
};

#endif
