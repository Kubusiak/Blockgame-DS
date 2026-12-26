#include "ui/HudOverlay.h"
#include "ui/UiScreens.h"
#include "audio/MusicPlayer.h"
#include "ui/Font.h"
#include "ui/LceStyle.h"
#include "video/AtlasGen.h"
#include "video/PngLoader.h"
#include "world/WorldSave.h"
#include "player/Player.h"
#include "world/World.h"
#include "world/Block.h"
#include "world/MobManager.h"
#include "core/Profiler.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
    int  s_bgId = -1;
    int  s_lastHealth = -1;
    int  s_lastArmor  = -1;
    int  s_lastHunger = -1;
    int  s_lastAir    = -1;
    int  s_lastXpLvl  = -1;
    int  s_lastXpProg = -1;
    bool s_lastEyeWat = false;
    bool s_lastCreative = false;
    bool s_lastPrompts  = false;
    bool s_lastSneak    = false;
    bool s_lastSprint   = false;
    bool s_lastFly      = false;
    bool s_lastFire     = false;
    bool s_lastHurt     = false;
    bool s_lastDebug    = false;
    uint16_t s_lastMineKey = 0xFFFF;
    uint16_t s_lastUseKey  = 0xFFFF;
    int  s_lastX = 0x7FFF, s_lastY = 0x7FFF, s_lastZ = 0x7FFF;
    uint32_t s_lastFps = 0xFFFF;
    bool s_crosshairDrawn = false;

    // Distinct Blockgame "Field Guide" contextual tip card state (0 extra VRAM, ~160 B RAM!)
    struct TipDef {
        uint8_t     iconId;
        const char* title;
        const char* line1;
        const char* line2;
    };
    const TipDef FIELD_TIPS[FIELD_TIP_COUNT] = {
        { ITM_BREAD,          "HUNGER LOW",      "Below 9 shanks, hearts stop", "healing. Eat food with Use!" },
        { ITM_APPLE,          "LOW HEALTH",      "Craft armor & eat food to",   "heal your hearts quickly."   },
        { BLK_TORCH,          "NIGHT FALLING",   "Monsters roam after dusk!",   "Place torches or use a Bed." },
        { BLK_CRAFTING_TABLE, "CRAFTING GUIDE",  "Tap the Workbench button to", "craft planks, tools & gear." },
        { BLK_DOOR,           "VILLAGE FOUND",   "Press Use on Settlers to",    "trade! Sentinels guard town."},
        { BLK_CHEST,          "ANCIENT RUIN",    "Search inside this ruin for", "chests with rare treasure!"  },
        { ITM_IRON_PICKAXE,   "DEEP CAVERNS",    "Bring torches underground.",  "Mine Iron, Coal & Diamonds!" },
        { ITM_WATER_BUCKET,   "DIVING DEEP",     "Watch your air bubbles!",     "Hold Jump to swim back up."  },
        { ITM_BONE,           "WILD DOG",        "Use a Bone or Meat on a Dog", "to tame a loyal companion!"  }
    };

    uint16_t s_seenTipMask  = 0;
    bool     s_tipActive    = false;
    bool     s_tipIsGuide   = false;
    bool     s_tipDrawn     = false;
    int      s_tipTicks     = 0;
    int      s_tipMaxTicks  = 180;
    uint8_t  s_tipIcon      = 0;
    char     s_tipTitle[24] = "";
    char     s_tipLine1[36] = "";
    char     s_tipLine2[36] = "";

    void drawFieldTipCard(u16* fb) {
        if (!fb || !s_tipActive) return;
        // Clear any top-right status pill (Sneaking/Sprinting/Flying) so its right edge never peeks out beside the card!
        for (int y = 28; y < 42; y++) {
            memset(fb + y * 256 + 188, 0, (256 - 188) * sizeof(u16));
        }
        // Distinct Blockgame Field Guide card: warm dark obsidian body, emerald border & left accent ribbon + 3D icon!
        const int x0 = 12, y0 = 20, x1 = 244, y1 = 76;
        LceStyle::fillRect(fb, x0, y0, x1, y1, LceStyle::rgb15(0x161C22));
        const u16 bdr = LceStyle::rgb15(s_tipIsGuide ? 0x3EC870 : 0xF0C848);
        const u16 rib = LceStyle::rgb15(s_tipIsGuide ? 0x2CA85A : 0xD8A830);
        LceStyle::fillRect(fb, x0, y0, x1, y0 + 1, bdr);
        LceStyle::fillRect(fb, x0, y1 - 1, x1, y1, bdr);
        LceStyle::fillRect(fb, x0, y0, x0 + 4, y1, rib);
        LceStyle::fillRect(fb, x1 - 1, y0, x1, y1, bdr);
        // Recessed 24x24 icon badge on left
        LceStyle::fillRect(fb, x0 + 8, y0 + 8, x0 + 34, y0 + 34, LceStyle::rgb15(0x0E1216));
        LceStyle::fillRect(fb, x0 + 9, y0 + 9, x0 + 33, y0 + 33, LceStyle::rgb15(0x222A32));
        Atlas::drawItemIcon(fb, x0 + 11, y0 + 11, 20, s_tipIcon);

        const bool isDogCard = (!s_tipIsGuide && (strncmp(s_tipTitle, "DOG", 3) == 0 || strncmp(s_tipTitle, "WILD", 4) == 0));
        const char* badge = s_tipIsGuide ? "FIELD GUIDE" : (isDogCard ? "COMPANION" : "BARTER");
        Font::draw(fb, s_tipTitle, x0 + 40, y0 + 5, s_tipIsGuide ? 0x88FFB0 : 0xFFE866, 1, true);
        Font::draw(fb, badge, x1 - Font::width(badge, 1) - 6, y0 + 5, 0x7A9688, 1, false);
        LceStyle::fillRect(fb, x0 + 40, y0 + 15, x1 - 6, y0 + 16, LceStyle::rgb15(0x28363E));

        Font::draw(fb, s_tipLine1, x0 + 40, y0 + 19, 0xF4F6FA, 1, false);
        Font::draw(fb, s_tipLine2, x0 + 40, y0 + 30, 0xCFD8E0, 1, false);

        if (s_tipIsGuide) {
            Font::draw(fb, "[B] Dismiss", x0 + 40, y0 + 42, 0x90D8A8, 1, false);
        }
        const int barW = (s_tipMaxTicks > 0) ? ((x1 - x0 - 8) * s_tipTicks) / s_tipMaxTicks : 0;
        LceStyle::fillRect(fb, x0 + 5, y1 - 4, x1 - 3, y1 - 2, LceStyle::rgb15(0x0E1418));
        if (barW > 0) LceStyle::fillRect(fb, x0 + 5, y1 - 4, x0 + 5 + barW, y1 - 2, bdr);
        s_tipDrawn = true;
    }

    // built-in CC0 9x9 HUD icon sheet (128x32, 4 KB) loaded from nitro:/gfx/hud_icons.img.bin
    alignas(4) uint8_t  s_hudPx[128 * 32];
    alignas(4) uint16_t s_hudPal[256];
    bool s_hudIconsReady = false;

    enum HudIconSlot : uint8_t {
        HI_HEART_EMPTY = 0,
        HI_HEART_FULL  = 1,
        HI_HEART_HALF  = 2,
        HI_ARMOR_EMPTY = 3,
        HI_ARMOR_HALF  = 4,
        HI_ARMOR_FULL  = 5,
        HI_BUBBLE_FULL = 6,
        HI_BUBBLE_POP  = 7,
        HI_FOOD_EMPTY  = 8,   // row 1 col 0
        HI_FOOD_FULL   = 9,   // row 1 col 1
        HI_FOOD_HALF   = 10   // row 1 col 2
    };

    void loadHudIcons() {
        if (s_hudIconsReady) return;
        // First load built-in NitroFS icons as base (so partial packs never have missing HUD sprites!)
        FILE* fImg = fopen("nitro:/gfx/hud_icons.img.bin", "rb");
        FILE* fPal = fopen("nitro:/gfx/hud_icons.pal.bin", "rb");
        if (fImg && fPal) {
            const size_t n1 = fread(s_hudPx,  1, sizeof(s_hudPx),  fImg);
            const size_t n2 = fread(s_hudPal, 2, 256, fPal);
            if (n1 == sizeof(s_hudPx) && n2 > 0) {
                for (int i = 0; i < 256; i++) s_hudPal[i] |= BIT(15);
                s_hudIconsReady = true;
            }
        }
        if (fImg) fclose(fImg);
        if (fPal) fclose(fPal);

        if (!WorldSave::isAvailable()) return;

        // 1. Direct hud_icons.png override inside active Resource Pack
        char sheetDir[96];
        if (PngLoader::getActiveSheetDir(sheetDir, sizeof(sheetDir))) {
            char pPng[140];
            snprintf(pPng, sizeof(pPng), "%.96s/hud_icons.png", sheetDir);
            if (PngLoader::loadToRgb256(pPng, 128, 32, s_hudPx, s_hudPal, true)) {
                for (int i = 0; i < 256; i++) s_hudPal[i] |= BIT(15);
                s_hudIconsReady = true;
                return;
            }
        }

        // 2. 26.4 individual HUD sprites: gui/sprites/hud/*.png!
        char packRoot[128];
        if (PngLoader::findResourcePackRoot(packRoot, sizeof(packRoot))) {
            uint8_t* canvas = (uint8_t*)calloc(128 * 32 * 4, 1);
            if (canvas) {
                // Seed from built-in icons
                for (int i = 0; i < 128 * 32; i++) {
                    const uint8_t pi = s_hudPx[i];
                    if (pi != 0) {
                        const uint16_t c = s_hudPal[pi];
                        canvas[i * 4 + 0] = (uint8_t)((c & 31) << 3);
                        canvas[i * 4 + 1] = (uint8_t)(((c >> 5) & 31) << 3);
                        canvas[i * 4 + 2] = (uint8_t)(((c >> 10) & 31) << 3);
                        canvas[i * 4 + 3] = 255;
                    }
                }
                static const struct { HudIconSlot slot; const char* rel; bool overlayOnPrev; } HUD_MAP[] = {
                    { HI_HEART_EMPTY, "gui/sprites/hud/heart/container.png", false },
                    { HI_HEART_FULL,  "gui/sprites/hud/heart/full.png",      true  },
                    { HI_HEART_HALF,  "gui/sprites/hud/heart/half.png",      true  },
                    { HI_ARMOR_EMPTY, "gui/sprites/hud/armor_empty.png",     false },
                    { HI_ARMOR_HALF,  "gui/sprites/hud/armor_half.png",      false },
                    { HI_ARMOR_FULL,  "gui/sprites/hud/armor_full.png",      false },
                    { HI_BUBBLE_FULL, "gui/sprites/hud/air.png",             false },
                    { HI_BUBBLE_POP,  "gui/sprites/hud/air_bursting.png",    false },
                    { HI_FOOD_EMPTY,  "gui/sprites/hud/food_empty.png",      false },
                    { HI_FOOD_FULL,   "gui/sprites/hud/food_full.png",       true  },
                    { HI_FOOD_HALF,   "gui/sprites/hud/food_half.png",       true  }
                };
                uint8_t sp[9 * 9 * 4];
                uint8_t heartBg[9 * 9 * 4];
                uint8_t foodBg[9 * 9 * 4];
                bool hasHeartBg = false, hasFoodBg = false;
                int loaded = 0;
                char spPath[180];
                for (size_t i = 0; i < sizeof(HUD_MAP) / sizeof(HUD_MAP[0]); i++) {
                    snprintf(spPath, sizeof(spPath), "%.96s/%s", packRoot, HUD_MAP[i].rel);
                    if (!PngLoader::decodeToRgba(spPath, 9, 9, sp, false, false)) continue;
                    if (HUD_MAP[i].slot == HI_HEART_EMPTY) { memcpy(heartBg, sp, sizeof(sp)); hasHeartBg = true; }
                    if (HUD_MAP[i].slot == HI_FOOD_EMPTY)  { memcpy(foodBg,  sp, sizeof(sp)); hasFoodBg  = true; }

                    const int sx = ((int)HUD_MAP[i].slot & 7) * 16;
                    const int sy = ((int)HUD_MAP[i].slot >> 3) * 16;
                    const uint8_t* bg = nullptr;
                    if (HUD_MAP[i].overlayOnPrev) {
                        if ((HUD_MAP[i].slot == HI_HEART_FULL || HUD_MAP[i].slot == HI_HEART_HALF) && hasHeartBg) bg = heartBg;
                        if ((HUD_MAP[i].slot == HI_FOOD_FULL  || HUD_MAP[i].slot == HI_FOOD_HALF)  && hasFoodBg)  bg = foodBg;
                    }
                    for (int y = 0; y < 9; y++) {
                        for (int x = 0; x < 9; x++) {
                            const uint8_t* srcP = sp + (y * 9 + x) * 4;
                            uint8_t* dstP = canvas + ((sy + y) * 128 + (sx + x)) * 4;
                            if (srcP[3] >= 128) {
                                memcpy(dstP, srcP, 4);
                            } else if (bg && bg[(y * 9 + x) * 4 + 3] >= 128) {
                                memcpy(dstP, bg + (y * 9 + x) * 4, 4);
                            } else {
                                dstP[0] = dstP[1] = dstP[2] = dstP[3] = 0;
                            }
                        }
                    }
                    loaded++;
                }
                if (loaded > 0 && PngLoader::quantizeRgbaToRgb256(canvas, 128, 32, s_hudPx, s_hudPal, true)) {
                    for (int i = 0; i < 256; i++) s_hudPal[i] |= BIT(15);
                    s_hudIconsReady = true;
                }
                free(canvas);
            }
        }
    }

    void blitHudIcon(u16* fb, int dstX, int dstY, HudIconSlot slot) {
        if (!s_hudIconsReady) return;
        const int sx = ((int)slot & 7) * 16;
        const int sy = ((int)slot >> 3) * 16;
        for (int y = 0; y < 9; y++) {
            const int py = dstY + y;
            if ((unsigned)py >= 192u) continue;
            const uint8_t* src = s_hudPx + (sy + y) * 128 + sx;
            u16* dst = fb + py * 256 + dstX;
            for (int x = 0; x < 9; x++) {
                const uint8_t idx = src[x];
                if (idx != 0) dst[x] = s_hudPal[idx];
            }
        }
    }

    void clearRect(u16* fb, int x0, int y0, int x1, int y1) {
        for (int y = y0; y < y1; y++) {
            u16* row = fb + y * 256;
            for (int x = x0; x < x1; x++) row[x] = 0;
        }
    }

    void drawCrosshair(u16* fb) {
        const u16 w = LceStyle::rgb15(0xFFFFFF);
        const u16 k = LceStyle::rgb15(0x181818);
        const int cx = 128, cy = 96;
        for (int d = -5; d <= 5; d++) {
            fb[(cy + 1) * 256 + (cx + d + 1)] = k;
            fb[(cy + d + 1) * 256 + (cx + 1)] = k;
        }
        for (int d = -5; d <= 5; d++) {
            fb[cy * 256 + (cx + d)] = w;
            fb[(cy + d) * 256 + cx] = w;
        }
    }

    void drawPromptPill(u16* fb, int xRight, int y, const char* keyTxt, const char* actTxt, u32 pillRgb) {
        const int actW  = Font::width(actTxt, 1);
        const int keyW  = Font::width(keyTxt, 1);
        const int pillW = (keyW < 10 ? 10 : keyW) + 6;
        const int x0 = xRight - (pillW + 4 + actW);
        LceStyle::fillRect(fb, x0 - 2, y - 1, xRight + 2, y + 10, LceStyle::rgb15(0x181B22));
        LceStyle::fillRect(fb, x0, y, x0 + pillW, y + 9, LceStyle::rgb15(0x101216));
        LceStyle::fillRect(fb, x0 + 1, y + 1, x0 + pillW - 1, y + 8, LceStyle::rgb15(pillRgb));
        Font::drawCentered(fb, keyTxt, x0 + pillW / 2, y + 1, 0xFFFFFF);
        Font::draw(fb, actTxt, x0 + pillW + 4, y + 1, 0xF0F2F6);
    }
}

void HudOverlay::init() {
    videoSetMode(MODE_5_3D | DISPLAY_BG3_ACTIVE);
    vramSetBankB(VRAM_B_MAIN_BG_0x06000000);
    s_bgId = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    bgSetPriority(s_bgId, 0);
    bgSetPriority(0, 1);
    loadHudIcons();
    clear();
}

void HudOverlay::reloadIcons() {
    s_hudIconsReady = false;
    loadHudIcons();
    s_lastHealth = -1;
    s_lastArmor  = -1;
    s_lastHunger = -1;
    s_lastAir    = -1;
}

u16* HudOverlay::buffer() {
    return (s_bgId >= 0) ? (u16*)bgGetGfxPtr(s_bgId) : nullptr;
}

void HudOverlay::clear() {
    if (s_bgId < 0) return;
    dmaFillWords(0, bgGetGfxPtr(s_bgId), 256 * 192 * 2);
    s_lastHealth = -1;
    s_lastArmor  = -1;
    s_lastHunger = -1;
    s_lastAir    = -1;
    s_lastXpLvl  = -1;
    s_lastXpProg = -1;
    s_lastEyeWat = false;
    s_lastDebug  = false;
    s_lastPrompts = false;
    s_lastSneak   = false;
    s_lastSprint  = false;
    s_lastFly     = false;
    s_lastFire    = false;
    s_lastHurt    = false;
    s_lastMineKey = 0xFFFF;
    s_lastUseKey  = 0xFFFF;
    s_crosshairDrawn = false;
    s_tipDrawn = false;
}

void HudOverlay::resetTips() {
    s_seenTipMask = 0;
    s_tipActive   = false;
    s_tipDrawn    = false;
    s_tipTicks    = 0;
}

void HudOverlay::triggerFieldTip(FieldTipId id, bool enabled) {
    if (!enabled || id >= FIELD_TIP_COUNT) return;
    if (s_seenTipMask & (1u << id)) return;
    if (s_tipActive) return;
    s_seenTipMask |= (uint16_t)(1u << id);
    const TipDef& t = FIELD_TIPS[id];
    s_tipIcon     = t.iconId;
    snprintf(s_tipTitle, sizeof(s_tipTitle), "%s", t.title);
    snprintf(s_tipLine1, sizeof(s_tipLine1), "%s", t.line1);
    snprintf(s_tipLine2, sizeof(s_tipLine2), "%s", t.line2);
    s_tipIsGuide  = true;
    s_tipMaxTicks = 180;   // 9 seconds at 20 TPS
    s_tipTicks    = 180;
    s_tipActive   = true;
    s_tipDrawn    = false;
}

void HudOverlay::showNoticeCard(uint8_t iconItem, const char* title, const char* line1, const char* line2, int durationTicks) {
    s_tipIcon     = iconItem;
    snprintf(s_tipTitle, sizeof(s_tipTitle), "%s", title ? title : "");
    snprintf(s_tipLine1, sizeof(s_tipLine1), "%s", line1 ? line1 : "");
    snprintf(s_tipLine2, sizeof(s_tipLine2), "%s", line2 ? line2 : "");
    s_tipIsGuide  = false;
    s_tipMaxTicks = durationTicks > 10 ? durationTicks : 60;
    s_tipTicks    = s_tipMaxTicks;
    s_tipActive   = true;
    s_tipDrawn    = false;
}

bool HudOverlay::isTipActive() {
    return s_tipActive;
}

void HudOverlay::tickTip(bool dismissPressed, bool suppressForDebug) {
    u16* fb = buffer();
    if (!fb) return;
    if (!s_tipActive) {
        if (s_tipDrawn) {
            clearRect(fb, 11, 19, 245, 77);
            s_tipDrawn = false;
        }
        return;
    }
    if (dismissPressed || --s_tipTicks <= 0) {
        s_tipActive = false;
        if (s_tipDrawn) {
            clearRect(fb, 11, 19, 256, 77);
            s_lastSneak = !s_lastSneak;
            s_tipDrawn = false;
        }
        return;
    }
    if (suppressForDebug) {
        if (s_tipDrawn) {
            clearRect(fb, 11, 19, 245, 77);
            s_tipDrawn = false;
        }
        return;
    }
    if (!s_tipDrawn) {
        drawFieldTipCard(fb);
    } else if ((s_tipTicks & 3) == 0) {
        const int x0 = 12, x1 = 244, y1 = 76;
        const u16 bdr = LceStyle::rgb15(s_tipIsGuide ? 0x3EC870 : 0xF0C848);
        const int barW = (s_tipMaxTicks > 0) ? ((x1 - x0 - 8) * s_tipTicks) / s_tipMaxTicks : 0;
        LceStyle::fillRect(fb, x0 + 5, y1 - 4, x1 - 3, y1 - 2, LceStyle::rgb15(0x0E1418));
        if (barW > 0) LceStyle::fillRect(fb, x0 + 5, y1 - 4, x0 + 5 + barW, y1 - 2, bdr);
    }
}

void HudOverlay::drawTitleHeader(const char* splashText) {
    if (s_bgId < 0) init();
    clear();
    u16* fb = buffer();

    LceStyle::drawRaisedBox(fb, 18, 20, 220, 62, 0x262932, 0x6E7484, 0x16181E, 0x101216);
    Font::drawCentered(fb, "BLOCKGAME", 128, 30, 0xFFFFFF, 3, true);
    Font::drawCentered(fb, "VOXEL SANDBOX DS", 128, 58, 0xD8E0EC, 1, true);
    Font::drawCentered(fb, "by Kubusiak  (CC0)", 128, 69, 0x80E890, 1, true);

    if (splashText && splashText[0]) {
        Font::drawCentered(fb, splashText, 128, 92, 0xFFFF55, 1, true);
    }
    Font::draw(fb, "Blockgame DS Engine (4MB)", 6, 180, 0xE8ECF4, 1, true);
}

void HudOverlay::drawDeathScreen(const Player& player) {
    if (s_bgId < 0) init();
    clear();
    u16* fb = buffer();
    if (!fb) return;

    // Big bold outlined "You Died!" header floating over the live crimson-tinted 3D death scene!
    static const int8_t OFF[8][2] = { {-1,-1},{0,-1},{1,-1},{-1,0},{1,0},{-1,1},{0,1},{1,1} };
    Font::drawCentered(fb, "You Died!", 128, 52, 0x180404, 2, false);
    for (int i = 0; i < 8; i++) {
        Font::drawCentered(fb, "You Died!", 128 + OFF[i][0] * 2, 50 + OFF[i][1] * 2, 0x240606, 2, false);
    }
    Font::drawCentered(fb, "You Died!", 128, 50, 0xFFFFFF, 2, false);

    // Exact cause of death right underneath (matching reference screenshot!)
    const char* msg = player.deathMessage();
    Font::drawCentered(fb, msg, 129, 83, 0x1A0404, 1, false);
    Font::drawCentered(fb, msg, 128, 82, 0xF4ECEC, 1, false);

    // Score: <N> in white + classic BlockCraftDS yellow digits!
    char numBuf[16];
    snprintf(numBuf, sizeof(numBuf), "%d", player.score());
    const int labelW = Font::width("Score: ", 1);
    const int numW   = Font::width(numBuf, 1);
    const int x0     = 128 - (labelW + numW) / 2;
    Font::draw(fb, "Score: ", x0 + 1, 103, 0x1A0404, 1, false);
    Font::draw(fb, "Score: ", x0,     102, 0xF4ECEC, 1, false);
    Font::draw(fb, numBuf,    x0 + labelW + 1, 103, 0x3A2E00, 1, false);
    Font::draw(fb, numBuf,    x0 + labelW,     102, 0xFFFF55, 1, false);

    DC_FlushRange(fb, 256 * 192 * sizeof(u16));
}

void HudOverlay::updateGameplay(const Player& player, const World& world, const GameSettings& cfg, bool forceRedraw) {
    const bool showPrompts = cfg.showPrompts;
    const bool showDebug   = cfg.showDebug;
    if (s_bgId < 0) init();
    if (!s_hudIconsReady) loadHudIcons();
    u16* fb = buffer();

    if (forceRedraw) clear();
    if (!s_crosshairDrawn) {
        drawCrosshair(fb);
        s_crosshairDrawn = true;
    }

    // 1. Authentic New Nintendo 3DS Edition Top HUD:
    //    Topmost: Segmented XP Bar (y=1..5) + green level number centered
    //    Top-Left: 10 Hearts (y=7) | Top-Right: 10 Hunger Shanks (y=7) + Air Bubbles below (y=18)
    //    Bottom-Left: 10 Armor icons (y=179)
    const int airFull = (player.air + 29) / 30;   // 0..10
    const bool hurtNow = (player.hurtTimer > 0);
    if (forceRedraw || player.health != s_lastHealth || player.armor != s_lastArmor ||
        player.hunger != s_lastHunger || player.creative != s_lastCreative ||
        player.eyeInWater != s_lastEyeWat || airFull != s_lastAir || hurtNow != s_lastHurt ||
        player.xpLevel != s_lastXpLvl || player.xpProgress != s_lastXpProg) {
        clearRect(fb, 2, 0, 254, s_tipActive ? 19 : 30);
        clearRect(fb, 2, 176, 110, 192);
        if (!player.creative) {
            // Top XP Bar (x=6..249, y=1..5, segmented every 16px, authentic bright BlockCraftDS XP green!)
            LceStyle::fillRect(fb, 6, 1, 250, 5, LceStyle::rgb15(0x101412));
            LceStyle::fillRect(fb, 7, 2, 249, 4, LceStyle::rgb15(0x28342A));
            const int xpW = (player.xpProgress * 242) / 100;
            if (xpW > 0) {
                LceStyle::fillRect(fb, 7, 2, 7 + xpW, 3, LceStyle::rgb15(0x98FF58));
                LceStyle::fillRect(fb, 7, 3, 7 + xpW, 4, LceStyle::rgb15(0x52C828));
            }
            for (int sx = 23; sx < 248; sx += 16) {
                LceStyle::fillRect(fb, sx, 2, sx + 1, 4, LceStyle::rgb15(0x161C18));
            }
            if (player.xpLevel > 0) {
                char lv[12];
                snprintf(lv, sizeof(lv), "%d", player.xpLevel);
                Font::drawCentered(fb, lv, 128, 7, 0x80FF20, 1, true);
            }

            if (hurtNow) {
                LceStyle::fillRect(fb, 4, 6, 98, 17, LceStyle::rgb15(0xB82020));
            }
            // Top-Left: 10 Hearts (y=7)
            for (int i = 0; i < 10; i++) {
                const HudIconSlot hSlot = (i * 2 + 1 < player.health) ? HI_HEART_FULL :
                                          ((i * 2 + 1 == player.health) ? HI_HEART_HALF : HI_HEART_EMPTY);
                blitHudIcon(fb, 6 + i * 9, 7, hSlot);
            }
            // Top-Right: 10 TU5 Hunger Shanks (right-to-left at y=7)
            for (int i = 0; i < 10; i++) {
                const HudIconSlot fSlot = (i * 2 + 1 < player.hunger) ? HI_FOOD_FULL :
                                          ((i * 2 + 1 == player.hunger) ? HI_FOOD_HALF : HI_FOOD_EMPTY);
                blitHudIcon(fb, 241 - i * 9, 7, fSlot);
            }
            // Air Bubbles right underneath Hunger when submerged (y=18) — skip while Field Guide card covers y=20..76!
            if (player.eyeInWater && !s_tipActive) {
                const bool popping = (player.air > 0) && ((player.air % 30) < 6);
                for (int i = 0; i < airFull && i < 10; i++) {
                    const bool isLast = (i == airFull - 1) && popping;
                    blitHudIcon(fb, 241 - i * 9, 18, isLast ? HI_BUBBLE_POP : HI_BUBBLE_FULL);
                }
            }
            // Bottom-Left: 10 Armor icons (matching New 3DS Edition!)
            if (player.armor > 0) {
                for (int i = 0; i < 10; i++) {
                    const HudIconSlot aSlot = (i * 2 + 1 < player.armor) ? HI_ARMOR_FULL :
                                              ((i * 2 + 1 == player.armor) ? HI_ARMOR_HALF : HI_ARMOR_EMPTY);
                    blitHudIcon(fb, 6 + i * 9, 179, aSlot);
                }
            }
        }
        s_lastHealth   = player.health;
        s_lastArmor    = player.armor;
        s_lastHunger   = player.hunger;
        s_lastAir      = airFull;
        s_lastXpLvl    = player.xpLevel;
        s_lastXpProg   = player.xpProgress;
        s_lastEyeWat   = player.eyeInWater;
        s_lastCreative = player.creative;
        s_lastHurt     = hurtNow;
    }

    // 2. Optional LCE Button Prompts (bottom-right, showing actual remapped Mine / Use keys!)
    const uint16_t mineKey = cfg.binds[ACT_MINE];
    const uint16_t useKey  = cfg.binds[ACT_USE];
    if (forceRedraw || showPrompts != s_lastPrompts || mineKey != s_lastMineKey || useKey != s_lastUseKey) {
        clearRect(fb, 174, 164, 256, 192);
        if (showPrompts) {
            if (mineKey != 0) drawPromptPill(fb, 252, 166, Controls::shortKeyName(mineKey), "Mine", 0x3A78C8);
            if (useKey  != 0) drawPromptPill(fb, 252, 178, Controls::shortKeyName(useKey),  "Use",  0x4A9A48);
        }
        s_lastPrompts = showPrompts;
        s_lastMineKey = mineKey;
        s_lastUseKey  = useKey;
    }

    // 3. Status badge (Burning / Flying / Sprinting / Sneaking) at y=28 top-right (below Hunger & Bubbles)
    const bool onFire = (player.fireTicks > 0);
    if (!s_tipActive && (forceRedraw || player.sneaking != s_lastSneak || player.sprinting != s_lastSprint ||
        player.flying != s_lastFly || onFire != s_lastFire)) {
        clearRect(fb, 188, 28, 256, 42);
        if (onFire) {
            LceStyle::fillRect(fb, 196, 29, 254, 40, LceStyle::rgb15(0xB82A14));
            Font::drawCentered(fb, "BURNING!", 225, 31, 0xFFE060);
        } else if (player.flying) {
            LceStyle::fillRect(fb, 204, 29, 254, 40, LceStyle::rgb15(0x1E3458));
            Font::drawCentered(fb, "Flying", 229, 31, 0x80E0FF);
        } else if (player.sprinting) {
            LceStyle::fillRect(fb, 194, 29, 254, 40, LceStyle::rgb15(0x4A3818));
            Font::drawCentered(fb, "Sprinting", 224, 31, 0xFFD860);
        } else if (player.sneaking) {
            LceStyle::fillRect(fb, 194, 29, 254, 40, LceStyle::rgb15(0x1C3A20));
            Font::drawCentered(fb, "Sneaking", 224, 31, 0x90FF90);
        }
        s_lastSneak  = player.sneaking;
        s_lastSprint = player.sprinting;
        s_lastFly    = player.flying;
        s_lastFire   = onFire;
    }

    // 4. Toggleable F3 Diagnostics Overlay (SELECT) neatly below Hearts (y=18..68)
    const int px = fx::floorToInt(player.x);
    const int py = fx::floorToInt(player.y);
    const int pz = fx::floorToInt(player.z);
    const uint32_t fps = Profiler::fps();

    if (showDebug) {
        if (forceRedraw || !s_lastDebug || px != s_lastX || py != s_lastY || pz != s_lastZ || fps != s_lastFps) {
            clearRect(fb, 0, 18, 188, 68);
            LceStyle::fillRect(fb, 2, 18, 186, 65, LceStyle::rgb15(0x161820));
            char l1[48], l2[48], l3[48], l4[48];
            snprintf(l1, sizeof(l1), "BG DS %luFPS %luTPS", (unsigned long)fps, (unsigned long)Profiler::tps());
            snprintf(l2, sizeof(l2), "RAM:%luK DL:%luK P:%d",
                     (unsigned long)Profiler::freeRamKB(),
                     (unsigned long)world.totalDisplayListKB(),
                     Profiler::gpuPolys());
            snprintf(l3, sizeof(l3), "XYZ:%d %d %d %s M:%d",
                     px, py, pz, world.dimension() ? "EMB" : "OVW", MobManager::activeCount());
            const char* trk = MusicPlayer::currentTrackName();
            const uint32_t wt = world.worldTime();
            const int hrs = (int)(((wt / 1000u) + 6u) % 24u);
            const int mins = (int)(((wt % 1000u) * 60u) / 1000u);
            snprintf(l4, sizeof(l4), "%02d:%02d  Mus:%s", hrs, mins, (trk && trk[0]) ? trk : "idle");
            Font::draw(fb, l1, 5, 20, 0xFFFFFF);
            Font::draw(fb, l2, 5, 31, 0x90FF90);
            Font::draw(fb, l3, 5, 42, 0xD8DCE4);
            Font::draw(fb, l4, 5, 53, 0xA8C8FF);
            s_lastX = px; s_lastY = py; s_lastZ = pz; s_lastFps = fps;
            s_lastDebug = true;
        }
    } else if (s_lastDebug) {
        clearRect(fb, 0, 18, 188, 68);
        s_lastDebug = false;
    }
}
