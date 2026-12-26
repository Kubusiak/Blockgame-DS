#ifndef UI_ACHIEVEMENTS_H
#define UI_ACHIEVEMENTS_H

#include <nds.h>
#include <stdint.h>

enum AchievementId : uint8_t {
    ACH_TAKING_INVENTORY = 0,
    ACH_GETTING_WOOD,
    ACH_BENCHMARKING,
    ACH_TIME_TO_MINE,
    ACH_HOT_TOPIC,
    ACH_ACQUIRE_HARDWARE,
    ACH_BAKE_BREAD,
    ACH_TIME_TO_STRIKE,
    ACH_MONSTER_HUNTER,
    ACH_PORK_CHOP,
    ACH_GETTING_UPGRADE,
    ACH_MOAR_TOOLS,
    ACH_ON_A_RAIL,
    ACH_INTO_THE_NETHER,
    ACH_FREE_DIVER,
    ACH_COUNT
};

struct AchievementInfo {
    const char* name;
    const char* desc;
    uint8_t     iconItemId;
};

// New Nintendo 3DS Edition Achievements system backed by SD persistence (/mclceds/achievements.dat)
// and 60 FPS hardware Main-Screen OAM Toast banners stored in VRAM Bank E (0 B permanent RAM, 0 FPS cost!).
namespace Achievements {
    void init();
    void setWorldAllowed(bool allowed);
    bool isWorldAllowed();

    int  count();
    int  unlockedCount();
    bool isUnlocked(AchievementId id);
    const AchievementInfo& info(int index);

    // Attempt to unlock an achievement (ignored if already unlocked or disabled by Creative/Host/Superflat).
    void unlock(AchievementId id);

    // Track tool categories crafted for MOAR Tools (bit 0=pickaxe, bit 1=sword, bit 2=bow).
    void notifyToolCrafted(uint8_t toolBit);

    // Call once per VBlank to drive both 60 FPS VRAM Bank E hardware OAM systems:
    //   - Achievement Toast banners (OAM slots 0..2, 12 KB VRAM Bank E)
    //   - Waving Low-Battery Mascot when DS battery is low (OAM slot 3, 4 KB VRAM Bank E)
    void updateOam(bool inTitleMenu = false);

    // Hide any active Achievement toast immediately (low-battery mascot remains independent).
    void hideToast();
}

#endif
