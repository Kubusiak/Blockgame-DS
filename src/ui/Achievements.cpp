#include "ui/Achievements.h"
#include "ui/Font.h"
#include "ui/LceStyle.h"
#include "video/AtlasGen.h"
#include "world/Block.h"
#include "world/WorldSave.h"
#include "audio/Sfx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
    const AchievementInfo ACH_TABLE[ACH_COUNT] = {
        { "Pack Check",      "Open your backpack.",                BLK_CHEST          },
        { "Lumberjack",      "Chop a tree and gather logs.",       BLK_LOG            },
        { "Craftsman",       "Build a Workbench.",                 BLK_CRAFTING_TABLE },
        { "Stonebreaker",    "Craft your first Wooden Pickaxe.",   ITM_WOOD_PICKAXE   },
        { "Forge Master",    "Construct a Stone Furnace.",         BLK_FURNACE        },
        { "First Smelt",     "Smelt an Iron Ingot in a Furnace.",  ITM_IRON_INGOT     },
        { "Village Baker",   "Bake Bread from Wheat.",             ITM_BREAD          },
        { "Blade Ready",     "Craft a Wooden Sword.",              ITM_WOOD_SWORD     },
        { "Night Watch",     "Defeat a hostile creature.",         ITM_IRON_SWORD     },
        { "Campfire Roast",  "Cook and eat a Porkchop.",           ITM_PORK_COOKED    },
        { "Heavy Duty",      "Upgrade to a Stone Pickaxe.",        ITM_STONE_PICKAXE  },
        { "Master Builder",  "Craft Pickaxe, Shovel, Axe & Hoe.",  ITM_IRON_AXE       },
        { "Track Layer",     "Craft and place Railway Tracks.",    BLK_RAIL           },
        { "Ember Explorer",  "Ignite a portal to Ember Realm.",    BLK_OBSIDIAN       },
        { "Breath Holder",   "Stay underwater for 30 seconds.",    BLK_WATER          }
    };

    constexpr uint32_t ACH_MAGIC = 0x31484341u;   // "ACH1"
    struct AchSaveData {
        uint32_t magic;
        uint32_t unlockedMask;
        uint8_t  toolMask;
        uint8_t  reserved[7];
    };

    uint32_t s_unlockedMask = 0;
    uint8_t  s_toolMask     = 0;
    bool     s_worldAllowed = true;

    // VRAM Bank E (64 KB) Main-Screen Hardware OAM:
    //   - OAM slots 0..2: 3 x 64x32 direct-color bitmap sprites (12 KB VRAM) for Achievement Toast
    //   - OAM slot  3:    2 x 32x32 direct-color bitmap frames  ( 4 KB VRAM) for Waving Low-Battery Buddy!
    bool s_oamReady = false;
    u16* s_toastGfx[3] = { nullptr, nullptr, nullptr };
    u16* s_batGfx[2]   = { nullptr, nullptr };
    bool s_batReady    = false;
    bool s_batteryLow  = false;
    int  s_batPollDiv  = 0;
    int  s_batAnimTick = 0;

    // 4-slot toast queue
    uint8_t s_queue[4];
    int     s_qHead = 0, s_qTail = 0;
    bool    s_active = false;
    int     s_timer  = 0;
    constexpr int SLIDE_IN_FRAMES  = 18;
    constexpr int HOLD_FRAMES      = 190;
    constexpr int SLIDE_OUT_FRAMES = 18;
    constexpr int TOTAL_FRAMES     = SLIDE_IN_FRAMES + HOLD_FRAMES + SLIDE_OUT_FRAMES;

    void saveFile() {
        if (!WorldSave::isAvailable()) return;
        AchSaveData d;
        memset(&d, 0, sizeof(d));
        d.magic        = ACH_MAGIC;
        d.unlockedMask = s_unlockedMask;
        d.toolMask     = s_toolMask;
        char p[64];
        WorldSave::buildPath(p, sizeof(p), "achievements.dat");
        FILE* f = fopen(p, "wb");
        if (!f) return;
        fwrite(&d, 1, sizeof(d), f);
        fclose(f);
    }

    void loadFile() {
        if (!WorldSave::isAvailable()) return;
        char p[64];
        WorldSave::buildPath(p, sizeof(p), "achievements.dat");
        FILE* f = fopen(p, "rb");
        if (!f) return;
        AchSaveData d;
        const size_t n = fread(&d, 1, sizeof(d), f);
        fclose(f);
        if (n == sizeof(d) && d.magic == ACH_MAGIC) {
            s_unlockedMask = d.unlockedMask;
            s_toolMask     = d.toolMask;
        }
    }

    void loadBatteryBuddyToVramE() {
        if (s_batReady || !s_batGfx[0] || !s_batGfx[1]) return;
        FILE* fImg = fopen("nitro:/gfx/battery_buddy.img.bin", "rb");
        FILE* fPal = fopen("nitro:/gfx/battery_buddy.pal.bin", "rb");
        if (!fImg || !fPal) {
            if (fImg) fclose(fImg);
            if (fPal) fclose(fPal);
            return;
        }
        uint8_t  px[32 * 64];
        uint16_t pal[256];
        const size_t n1 = fread(px, 1, sizeof(px), fImg);
        const size_t n2 = fread(pal, 2, 256, fPal);
        fclose(fImg);
        fclose(fPal);
        if (n1 != sizeof(px) || n2 == 0) return;

        for (int f = 0; f < 2; f++) {
            u16* dst = s_batGfx[f];
            const uint8_t* src = px + f * (32 * 32);
            for (int i = 0; i < 32 * 32; i++) {
                const uint8_t idx = src[i];
                dst[i] = (idx == 0) ? 0 : (u16)(pal[idx] | BIT(15));
            }
        }
        s_batReady = true;
    }

    void initMainOam() {
        if (s_oamReady) return;
        vramSetBankE(VRAM_E_MAIN_SPRITE);
        oamInit(&oamMain, SpriteMapping_Bmp_1D_128, false);
        for (int i = 0; i < 3; i++) {
            s_toastGfx[i] = oamAllocateGfx(&oamMain, SpriteSize_64x32, SpriteColorFormat_Bmp);
        }
        s_batGfx[0] = oamAllocateGfx(&oamMain, SpriteSize_32x32, SpriteColorFormat_Bmp);
        s_batGfx[1] = oamAllocateGfx(&oamMain, SpriteSize_32x32, SpriteColorFormat_Bmp);
        s_oamReady = (s_toastGfx[0] && s_toastGfx[1] && s_toastGfx[2]);
        loadBatteryBuddyToVramE();
    }

    // Renders the 192x32 BlockCraftDS "Achievement get!" banner into a temporary scratch strip,
    // copies the 3x 64x32 slices directly into VRAM Bank E, and frees scratch immediately (0 B permanent RAM!).
    void uploadToastToVramE(AchievementId id) {
        initMainOam();
        if (!s_oamReady) return;

        u16* tmp = (u16*)calloc(256 * 32, sizeof(u16));
        if (!tmp) return;

        // Authentic dark rounded BlockCraftDS Achievement toast (matches uploaded reference!)
        const int w = 188, h = 30;
        LceStyle::drawRaisedBox(tmp, 2, 1, w, h, 0x242428, 0x56565E, 0x303036, 0x0C0C0E);
        // Round the 4 outer corners to transparent (0x0000) for authentic rounded-pill feel
        tmp[1 * 256 + 2] = 0;           tmp[1 * 256 + (2 + w - 1)] = 0;
        tmp[(1 + h - 1) * 256 + 2] = 0; tmp[(1 + h - 1) * 256 + (2 + w - 1)] = 0;

        // CC0 16x16 item or isometric 3D block icon on the left
        const AchievementInfo& inf = ACH_TABLE[id];
        Atlas::drawItemIcon(tmp, 10, 8, 16, inf.iconItemId);

        // Line 1: Golden yellow "Trophy Unlocked!" + Line 2: White milestone title
        Font::draw(tmp, "Trophy Unlocked!", 31, 6,  0xFFFF40, 1, true);
        Font::draw(tmp, inf.name,           31, 17, 0xFFFFFF, 1, true);

        DC_FlushRange(tmp, 256 * 32 * sizeof(u16));
        // Copy 3 linear 64x32 slices into VRAM Bank E (SpriteMapping_Bmp_1D_128)
        for (int s = 0; s < 3; s++) {
            u16* dst = s_toastGfx[s];
            for (int y = 0; y < 32; y++) {
                memcpy(dst + y * 64, tmp + y * 256 + s * 64, 64 * sizeof(u16));
            }
        }
        free(tmp);
    }

    void positionToastSprites(int x, int y, bool hide) {
        if (!s_oamReady) return;
        for (int s = 0; s < 3; s++) {
            // Note: palette_alpha = 15 is REQUIRED on DS hardware for opaque SpriteColorFormat_Bmp!
            oamSet(&oamMain, s, x + s * 64, y, 0, 15,
                   SpriteSize_64x32, SpriteColorFormat_Bmp, s_toastGfx[s],
                   -1, false, hide, false, false, false);
        }
        oamUpdate(&oamMain);
    }
}

void Achievements::init() {
    loadFile();
    initMainOam();
    hideToast();
}

void Achievements::setWorldAllowed(bool allowed) {
    s_worldAllowed = allowed;
}

bool Achievements::isWorldAllowed() {
    return s_worldAllowed;
}

int Achievements::count() {
    return (int)ACH_COUNT;
}

int Achievements::unlockedCount() {
    int n = 0;
    for (int i = 0; i < (int)ACH_COUNT; i++) {
        if (s_unlockedMask & (1u << i)) n++;
    }
    return n;
}

bool Achievements::isUnlocked(AchievementId id) {
    if ((unsigned)id >= (unsigned)ACH_COUNT) return false;
    return (s_unlockedMask & (1u << (unsigned)id)) != 0;
}

const AchievementInfo& Achievements::info(int index) {
    if (index < 0 || index >= (int)ACH_COUNT) index = 0;
    return ACH_TABLE[index];
}

void Achievements::unlock(AchievementId id) {
    if (!s_worldAllowed) return;
    if ((unsigned)id >= (unsigned)ACH_COUNT) return;
    const uint32_t bit = 1u << (unsigned)id;
    if (s_unlockedMask & bit) return;

    s_unlockedMask |= bit;
    saveFile();
    Sfx::craftDone();

    const int next = (s_qTail + 1) & 3;
    if (next != s_qHead) {
        s_queue[s_qTail] = (uint8_t)id;
        s_qTail = next;
    }
}

void Achievements::notifyToolCrafted(uint8_t toolBit) {
    if (!s_worldAllowed) return;
    s_toolMask |= toolBit;
    // Pickaxe (1) + Shovel (4) + Axe (8) + Hoe (16) = 0x1D (exact BlockCraftDS MOAR Tools!)
    if ((s_toolMask & 0x1Du) == 0x1Du) {
        unlock(ACH_MOAR_TOOLS);
    }
}

void Achievements::updateOam(bool inTitleMenu) {
    // 1. Poll real Nintendo DS / DSi hardware battery level once every ~2 seconds (zero CPU overhead!)
    if (s_batReady && (s_batPollDiv == 0)) {
        const u32 val = getBatteryLevel();
        const unsigned int lvl = val & BATTERY_LEVEL_MASK;
        const bool charging = (val & BATTERY_CHARGER_CONNECTED) != 0;
        s_batteryLow = (!charging) && (lvl <= BATTERY_LEVEL_DS_LOW);
    }
    if (++s_batPollDiv >= 120) s_batPollDiv = 0;

    // 2. Drive Achievement Toast (OAM slots 0..2, gameplay only)
    if (!inTitleMenu) {
        if (!s_active && s_qHead != s_qTail) {
            const AchievementId id = (AchievementId)s_queue[s_qHead];
            s_qHead = (s_qHead + 1) & 3;
            uploadToastToVramE(id);
            s_active = true;
            s_timer  = 0;
        }
        if (s_active) {
            int y = 4;
            if (s_timer < SLIDE_IN_FRAMES) {
                y = -32 + (s_timer * 36) / SLIDE_IN_FRAMES;
            } else if (s_timer >= SLIDE_IN_FRAMES + HOLD_FRAMES) {
                const int t = s_timer - (SLIDE_IN_FRAMES + HOLD_FRAMES);
                y = 4 - (t * 38) / SLIDE_OUT_FRAMES;
            }
            for (int s = 0; s < 3; s++) {
                oamSet(&oamMain, s, 62 + s * 64, y, 0, 15,
                       SpriteSize_64x32, SpriteColorFormat_Bmp, s_toastGfx[s],
                       -1, false, false, false, false, false);
            }
            if (++s_timer >= TOTAL_FRAMES) {
                s_active = false;
                for (int s = 0; s < 3; s++) {
                    oamSet(&oamMain, s, 62 + s * 64, -32, 0, 15,
                           SpriteSize_64x32, SpriteColorFormat_Bmp, s_toastGfx[s],
                           -1, false, true, false, false, false);
                }
            }
        }
    }

    // 3. Drive Waving Low-Battery Buddy (OAM slot 3 in free VRAM Bank E!)
    if (s_batReady) {
        if (s_batteryLow) {
            s_batAnimTick++;
            const int frame = (s_batAnimTick >> 4) & 1;   // cheerful ~4 Hz arm wave!
            const int bx = inTitleMenu ? 220 : 6;
            const int by = inTitleMenu ? 132 : 146;
            oamSet(&oamMain, 3, bx, by, 0, 15,
                   SpriteSize_32x32, SpriteColorFormat_Bmp, s_batGfx[frame],
                   -1, false, false, false, false, false);
        } else {
            oamSet(&oamMain, 3, 220, 132, 0, 15,
                   SpriteSize_32x32, SpriteColorFormat_Bmp, s_batGfx[0],
                   -1, false, true, false, false, false);
        }
    }

    const bool anyVisible = (!inTitleMenu && s_active) || (s_batReady && s_batteryLow);
    if (anyVisible) {
        REG_DISPCNT |= DISPLAY_SPR_ACTIVE | DISPLAY_SPR_1D_BMP;
        oamUpdate(&oamMain);
    } else if (s_oamReady) {
        oamUpdate(&oamMain);
        REG_DISPCNT &= ~DISPLAY_SPR_ACTIVE;
    }
}

void Achievements::hideToast() {
    s_active = false;
    s_qHead = s_qTail = 0;
    if (s_oamReady) {
        positionToastSprites(62, -32, true);
    }
    if (!s_batteryLow) {
        REG_DISPCNT &= ~DISPLAY_SPR_ACTIVE;
    }
}
