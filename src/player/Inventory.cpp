#include "player/Inventory.h"

Inventory::Inventory() { clear(); }

void Inventory::clear() {
    for (int i = 0; i < TOTAL_SLOTS; i++) m_slots[i].clear();
}

void Inventory::populateStarterKit(bool creative) {
    (void)creative;
    // Authentic BlockCraftDS: both Survival and Creative start with an empty inventory.
    // In Creative mode, open the Inv tab to pick any block/item from the Creative catalog!
    clear();
}

bool Inventory::addItem(uint8_t id, int count, uint8_t meta) {
    if (id == BLK_AIR || count <= 0) return false;
    const int maxS = Blocks::info(id).maxStack;

    // 1. Top up existing matching stacks first
    for (int i = 0; i < MAIN_SIZE && count > 0; i++) {
        if (m_slots[i].id == id && m_slots[i].meta == meta && m_slots[i].count < maxS) {
            const int space = maxS - m_slots[i].count;
            const int take = count < space ? count : space;
            m_slots[i].count = (uint8_t)(m_slots[i].count + take);
            count -= take;
        }
    }
    // 2. Fill empty slots
    for (int i = 0; i < MAIN_SIZE && count > 0; i++) {
        if (m_slots[i].empty()) {
            const int take = count < maxS ? count : maxS;
            m_slots[i] = { id, (uint8_t)take, meta, 0 };
            count -= take;
        }
    }
    return count == 0;
}

bool Inventory::addStack(const ItemStack& st) {
    if (st.empty()) return false;
    if (Blocks::maxDurability(st.id) == 0) {
        return addItem(st.id, st.count, st.meta);
    }
    // Preserve full 16-bit tool/armor durability when picking up a dropped tool
    for (int i = 0; i < MAIN_SIZE; i++) {
        if (m_slots[i].empty()) {
            m_slots[i] = st;
            return true;
        }
    }
    return false;
}

int Inventory::countItem(uint8_t id) const {
    int total = 0;
    for (int i = 0; i < MAIN_SIZE; i++) {
        if (!m_slots[i].empty() && m_slots[i].id == id) total += m_slots[i].count;
    }
    return total;
}

bool Inventory::consumeItem(uint8_t id, int count) {
    if (countItem(id) < count) return false;
    for (int i = 0; i < MAIN_SIZE && count > 0; i++) {
        if (!m_slots[i].empty() && m_slots[i].id == id) {
            const int take = count < m_slots[i].count ? count : m_slots[i].count;
            m_slots[i].count = (uint8_t)(m_slots[i].count - take);
            if (m_slots[i].count == 0) m_slots[i].clear();
            count -= take;
        }
    }
    return true;
}

void Inventory::removeOne(int slotIdx) {
    if (slotIdx < 0 || slotIdx >= TOTAL_SLOTS || m_slots[slotIdx].empty()) return;
    if (--m_slots[slotIdx].count == 0) m_slots[slotIdx].clear();
}

bool Inventory::damageItem(int slotIdx, uint16_t amount) {
    if (slotIdx < 0 || slotIdx >= TOTAL_SLOTS || m_slots[slotIdx].empty() || amount == 0) return false;
    ItemStack& st = m_slots[slotIdx];
    const uint16_t maxD = Blocks::maxDurability(st.id);
    if (maxD == 0) return false;
    const uint32_t nextD = (uint32_t)st.durabilityUsed() + (uint32_t)amount;
    if (nextD >= maxD) {
        st.clear();
        return true;
    }
    st.setDurabilityUsed((uint16_t)nextD);
    return false;
}

bool Inventory::damageEquippedArmor() {
    bool broke = false;
    for (int a = 0; a < ARMOR_SIZE; a++) {
        if (damageItem(ARMOR_BASE + a, 1)) broke = true;
    }
    return broke;
}

static bool fitsArmorSlot(uint8_t id, int armorSlot) {
    if (armorSlot == 0) return id == ITM_HELM_CHAIN  || id == ITM_HELM_IRON  || id == ITM_HELM_DIAMOND;
    if (armorSlot == 1) return id == ITM_CHEST_CHAIN || id == ITM_CHEST_IRON || id == ITM_CHEST_DIAMOND;
    if (armorSlot == 2) return id == ITM_LEGS_CHAIN  || id == ITM_LEGS_IRON  || id == ITM_LEGS_DIAMOND;
    if (armorSlot == 3) return id == ITM_BOOTS_CHAIN || id == ITM_BOOTS_IRON || id == ITM_BOOTS_DIAMOND;
    return false;
}

void Inventory::swapOrMerge(int fromIdx, int toIdx, int splitMode) {
    if (fromIdx < 0 || fromIdx >= TOTAL_SLOTS || toIdx < 0 || toIdx >= TOTAL_SLOTS || fromIdx == toIdx) return;
    ItemStack& a = m_slots[fromIdx];
    ItemStack& b = m_slots[toIdx];
    if (a.empty()) return;

    // Enforce armor slot rules
    if (toIdx >= ARMOR_BASE && !fitsArmorSlot(a.id, toIdx - ARMOR_BASE)) return;
    if (fromIdx >= ARMOR_BASE && !b.empty() && !fitsArmorSlot(b.id, fromIdx - ARMOR_BASE)) return;

    const int maxS = Blocks::info(a.id).maxStack;

    // Partial split (L = 1, R = half) into empty or matching stack
    if (splitMode > 0 && a.count > 1 && (b.empty() || (b.id == a.id && b.meta == a.meta && b.count < maxS))) {
        int move = (splitMode == 1) ? 1 : ((a.count + 1) / 2);
        const int cap = b.empty() ? maxS : (maxS - b.count);
        if (move > cap) move = cap;
        if (move > 0) {
            if (b.empty()) b = { a.id, (uint8_t)move, a.meta, 0 };
            else b.count = (uint8_t)(b.count + move);
            a.count = (uint8_t)(a.count - move);
            if (a.count == 0) a.clear();
            return;
        }
    }

    // Merge identical stackables
    if (!b.empty() && b.id == a.id && b.meta == a.meta && b.count < maxS) {
        const int space = maxS - b.count;
        const int take = a.count < space ? a.count : space;
        b.count = (uint8_t)(b.count + take);
        a.count = (uint8_t)(a.count - take);
        if (a.count == 0) a.clear();
        return;
    }

    // Swap
    const ItemStack tmp = a;
    a = b;
    b = tmp;
}

bool Inventory::quickEquipArmor(int fromIdx) {
    if (fromIdx < 0 || fromIdx >= TOTAL_SLOTS || m_slots[fromIdx].empty()) return false;
    if (fromIdx >= ARMOR_BASE) {
        // Unequip back to first empty bag/hotbar slot
        for (int i = 0; i < MAIN_SIZE; i++) {
            if (m_slots[i].empty()) {
                m_slots[i] = m_slots[fromIdx];
                m_slots[fromIdx].clear();
                return true;
            }
        }
        return false;
    }
    for (int a = 0; a < ARMOR_SIZE; a++) {
        if (fitsArmorSlot(m_slots[fromIdx].id, a)) {
            swapOrMerge(fromIdx, ARMOR_BASE + a, 0);
            return true;
        }
    }
    return false;
}

int Inventory::armorPoints() const {
    int pts = 0;
    if (m_slots[ARMOR_BASE + 0].id == ITM_HELM_CHAIN)        pts += 2;
    else if (m_slots[ARMOR_BASE + 0].id == ITM_HELM_IRON)    pts += 2;
    else if (m_slots[ARMOR_BASE + 0].id == ITM_HELM_DIAMOND) pts += 3;
    if (m_slots[ARMOR_BASE + 1].id == ITM_CHEST_CHAIN)       pts += 5;
    else if (m_slots[ARMOR_BASE + 1].id == ITM_CHEST_IRON)   pts += 6;
    else if (m_slots[ARMOR_BASE + 1].id == ITM_CHEST_DIAMOND)pts += 8;
    if (m_slots[ARMOR_BASE + 2].id == ITM_LEGS_CHAIN)        pts += 4;
    else if (m_slots[ARMOR_BASE + 2].id == ITM_LEGS_IRON)    pts += 5;
    else if (m_slots[ARMOR_BASE + 2].id == ITM_LEGS_DIAMOND) pts += 6;
    if (m_slots[ARMOR_BASE + 3].id == ITM_BOOTS_CHAIN)       pts += 1;
    else if (m_slots[ARMOR_BASE + 3].id == ITM_BOOTS_IRON)   pts += 2;
    else if (m_slots[ARMOR_BASE + 3].id == ITM_BOOTS_DIAMOND)pts += 3;
    return pts;
}
