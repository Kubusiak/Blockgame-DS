#include "ui/UiScreens.h"
#include "audio/MusicPlayer.h"
#include "audio/Sfx.h"
#include "ui/Font.h"
#include "ui/LceStyle.h"
#include "ui/Recipes.h"
#include "ui/HudOverlay.h"
#include "ui/SkinManager.h"
#include "ui/Achievements.h"
#include "video/AtlasGen.h"
#include "video/PngLoader.h"
#include "video/SubOam.h"
#include "world/World.h"
#include "world/WorldSave.h"
#include "world/BlockEntities.h"
#include "world/DropManager.h"
#include "world/Block.h"
#include "player/Player.h"
#include "player/Inventory.h"
#include "core/Profiler.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

namespace {
    // Single 96 KB 16-bit sub-screen back buffer (zero flicker DMA present after VBlank)
    alignas(4) u16 s_subBack[256 * 192];
    int s_subBgId = -1;

    // Title / Press START / Main Menu / Select World / Create / Options / TU5 Skins / Achievements / Manual
    enum TitlePage : uint8_t { TP_PRESS_START = 0, TP_MAIN, TP_SELECT_WORLD, TP_CREATE, TP_OPTIONS, TP_SKINS, TP_ACHIEVEMENTS, TP_MANUAL };
    enum OptionsPage : uint8_t { OPT_HUB = 0, OPT_CONTROLS, OPT_MAPPING, OPT_GRAPHICS, OPT_PACKS, OPT_SOUND, OPT_CREDITS };

    TitlePage   s_titlePage = TP_PRESS_START;
    OptionsPage s_optPage   = OPT_HUB;
    int  s_optSel           = 0;
    int  s_packSel          = 0;
    int  s_packScroll       = 0;
    int  s_mapSel           = 0;
    int  s_mapScroll        = 0;
    bool s_remapActive      = false;
    bool s_remapWaitRelease = false;
    int  s_titleSel         = 0;
    int s_skinSel  = 0;
    int s_achSel   = 0;
    int s_achScroll = 0;
    int s_netherScroll = 0;
    int s_titleAnimTick = 0;

    // Unlimited saved world slots: dynamic ID array while on Title Menu (freed during gameplay -> 0 B permanent RAM!)
    int*          s_worldSlotIds = nullptr;
    WorldSlotMeta s_visWorlds[4];
    int           s_visScrollCached = -1;
    int           s_savedCount = 0;
    int           s_worldListSel = 0;
    int           s_worldListScroll = 0;
    bool          s_confirmDelete = false;
    char          s_saveBanner[28] = "";

    void releaseWorldList() {
        if (s_worldSlotIds) {
            free(s_worldSlotIds);
            s_worldSlotIds = nullptr;
        }
        s_savedCount = 0;
        s_visScrollCached = -1;
    }

    void syncVisibleWorlds(bool force = false) {
        if (!force && s_visScrollCached == s_worldListScroll) return;
        s_visScrollCached = s_worldListScroll;
        for (int row = 0; row < 4; row++) {
            const int idx = s_worldListScroll + row;
            s_visWorlds[row] = WorldSlotMeta{};
            if (idx >= 0 && idx < s_savedCount && s_worldSlotIds) {
                WorldSave::readWorldMeta(s_worldSlotIds[idx], s_visWorlds[row]);
            }
        }
    }

    void refreshWorldList() {
        releaseWorldList();
        s_savedCount = WorldSave::listWorldSlotIds(&s_worldSlotIds);
        if (s_worldListSel >= s_savedCount) s_worldListSel = s_savedCount > 0 ? s_savedCount - 1 : 0;
        if (s_worldListSel < 0) s_worldListSel = 0;
        if (s_worldListScroll > s_worldListSel) s_worldListScroll = s_worldListSel;
        if (s_worldListSel >= s_worldListScroll + 4) s_worldListScroll = s_worldListSel - 3;
        if (s_worldListScroll < 0) s_worldListScroll = 0;
        s_confirmDelete = false;
        syncVisibleWorlds(true);
    }

    // Loading screen state
    int s_loadPct = -1;
    uint32_t s_tipIdx = 0;

    // Gameplay bottom-screen state
    BottomTab s_tab = TAB_MAP;
    bool s_usingTable = false;
    bool s_invDirty = true;
    bool s_mapDirty = true;
    int  s_lastMapCX = 0x7FFF, s_lastMapCZ = 0x7FFF, s_lastMapCY = 0x7FFF;
    int  s_invSelected = -1;
    int  s_craftGroup = CG_STRUCTURES;
    int  s_craftSelRecipe = -1;
    int  s_creativeCat = 0;
    int  s_pauseSel = 0;
    bool s_confirmNoSaveExit = false;
    int  s_deathSel = 0;
    bool s_deathKeepInv = false;
    int  s_lastTooltipId = -1;
    ChestEntity*   s_activeChest   = nullptr;
    FurnaceEntity* s_activeFurnace = nullptr;

    const char* const LCE_TIPS[] = {
        "Welcome to Blockgame DS - built from scratch for 4 MB Nintendo DS!",
        "Tap the top tabs to switch between Map, Inventory, 7-Tab Crafting and Menu.",
        "Drag your stylus across the live minimap to look around smoothly.",
        "Hold R to mine blocks and press L to place blocks or use a Workbench.",
        "In Creative Mode, double-tap A to toggle Flying! Hold A to ascend and B to descend.",
        "Hold L while tapping an Inventory slot to move 1 item, or hold R to split half!",
        "In Crafting, press L and R to cycle through all 7 crafting categories.",
        "Classic 128x128 World Size creates a cozy bounded island adventure!",
        "Press SELECT anytime to toggle live FPS, TPS, Free RAM and GPU diagnostics.",
        "Crouch with B to safely build bridges without falling off edges!",
        "Craft a Workbench from 4 Oak Wood Planks to unlock tools and armor.",
        "100% CC0 textures, sounds and soundtrack — see CREDITS_CC0.md!"
    };
    constexpr int TIP_COUNT = (int)(sizeof(LCE_TIPS) / sizeof(LCE_TIPS[0]));

    void presentSub(bool enableOam) {
        DC_FlushRange(s_subBack, 256 * 192 * 2);
        swiWaitForVBlank();
        if (s_subBgId < 0) {
            videoSetModeSub(MODE_5_2D | DISPLAY_BG3_ACTIVE);
            vramSetBankC(VRAM_C_SUB_BG);
            s_subBgId = bgInitSub(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
        } else {
            videoSetModeSub(MODE_5_2D | DISPLAY_BG3_ACTIVE);
        }
        BG_PALETTE_SUB[0] = 0;
        dmaCopy(s_subBack, bgGetGfxPtr(s_subBgId), 256 * 192 * 2);
        if (enableOam) SubOam::enable();
        else SubOam::hide();
    }

    // Crisp 16x16 icons for the Nintendo DS Edition Main Menu buttons (matching reference layout!)
    void drawGlobeIcon(u16* fb, int x0, int y0) {
        // 14x14 pixelated BlockCraftDS Earth globe (blue ocean, green continents, black outline)
        static const char* const ART[14] = {
            "....kkkkkk....",
            "..kkbbggbbkk..",
            ".kbbbggggbbbk.",
            ".kbbggggggbbk.",
            "kbbbggggbbbbbk",
            "kbbbbggbbbggbk",
            "kbbbbbbbbggggk",
            "kbbgbbbbggggbk",
            "kbbggbbbbggbbk",
            "kbbgggbbbbbbbk",
            ".kbbggbbbbbbk.",
            ".kbbbbbbbbbbk.",
            "..kkbbbbbbkk..",
            "....kkkkkk...."
        };
        const u16 ck = LceStyle::rgb15(0x101418);
        const u16 cb = LceStyle::rgb15(0x2878E0);
        const u16 cg = LceStyle::rgb15(0x4CB838);
        for (int y = 0; y < 14; y++) {
            for (int x = 0; x < 14; x++) {
                const char ch = ART[y][x];
                if (ch == '.') continue;
                fb[(y0 + 1 + y) * 256 + (x0 + 1 + x)] = (ch == 'k') ? ck : (ch == 'g' ? cg : cb);
            }
        }
    }

    void drawGearIcon(u16* fb, int x0, int y0) {
        // 14x14 pixelated stone gear icon for Options
        static const char* const ART[14] = {
            ".....kkkk.....",
            "..kk.kggk.kk..",
            ".kggkkggkkggk.",
            ".kggggggggggk.",
            "..kggkkkkggk..",
            "kkggk....kggkk",
            "kgggk....kgggk",
            "kgggk....kgggk",
            "kkggk....kggkk",
            "..kggkkkkggk..",
            ".kggggggggggk.",
            ".kggkkggkkggk.",
            "..kk.kggk.kk..",
            ".....kkkk....."
        };
        const u16 ck = LceStyle::rgb15(0x14161A);
        const u16 cg = LceStyle::rgb15(0xB4B8C0);
        for (int y = 0; y < 14; y++) {
            for (int x = 0; x < 14; x++) {
                const char ch = ART[y][x];
                if (ch == '.') continue;
                fb[(y0 + 1 + y) * 256 + (x0 + 1 + x)] = (ch == 'k') ? ck : cg;
            }
        }
    }

    void drawTrophyIcon(u16* fb, int x0, int y0) {
        // 14x14 pixelated gold trophy icon for Achievements (matches New 3DS reference!)
        static const char* const ART[14] = {
            "..kkkkkkkkkk..",
            ".kggggggggggk.",
            "kgykggggggkygk",
            "kgykggggggkygk",
            "kgykggyyggkygk",
            ".kk.kggggk.kk.",
            "....kggggk....",
            ".....kggk.....",
            ".....kggk.....",
            "....kggggk....",
            "...kggggggk...",
            "..kggggggggk..",
            "..kkkkkkkkkk..",
            ".............."
        };
        const u16 ck = LceStyle::rgb15(0x141418);
        const u16 cg = LceStyle::rgb15(0xF8D020);
        const u16 cy = LceStyle::rgb15(0xFFF688);
        for (int y = 0; y < 14; y++) {
            for (int x = 0; x < 14; x++) {
                const char ch = ART[y][x];
                if (ch == '.') continue;
                fb[(y0 + 1 + y) * 256 + (x0 + 1 + x)] = (ch == 'k') ? ck : (ch == 'y' ? cy : cg);
            }
        }
    }

    void drawManualIcon(u16* fb, int x0, int y0) {
        // 14x14 pixelated folded page / manual icon (matches New 3DS reference!)
        static const char* const ART[14] = {
            "....kkkkkkk...",
            "...kwwwwwwwk..",
            "..kwwwwwkwwk..",
            "..kwkkkwwwwwk.",
            ".kwwwwwwwwwwk.",
            ".kwkkkkkwwwwk.",
            ".kwwwwwwwwwwk.",
            "kwwkkkkkwwwwk.",
            "kwwwwwwwwwwk..",
            "kwwkkkkkwwwk..",
            "kwwwwwwwwwk...",
            ".kwwwwwwwk....",
            "..kkkkkkk.....",
            ".............."
        };
        const u16 ck = LceStyle::rgb15(0x141418);
        const u16 cw = LceStyle::rgb15(0xECEEF2);
        for (int y = 0; y < 14; y++) {
            for (int x = 0; x < 14; x++) {
                const char ch = ART[y][x];
                if (ch == '.') continue;
                fb[(y0 + 1 + y) * 256 + (x0 + 1 + x)] = (ch == 'k') ? ck : cw;
            }
        }
    }

    void drawDsIcon(u16* fb, int x0, int y0) {
        // 14x14 pixelated Nintendo DS handheld icon for Controls
        static const char* const ART[14] = {
            ".kkkkkkkkkkkk.",
            "kddddddddddddk",
            "kdkbbbbbbbbkdk",
            "kdkbbbbbbbbkdk",
            "kdkbbbbbbbbkdk",
            "kddddddddddddk",
            ".kkkkkkkkkkkk.",
            "kddddddddddddk",
            "kdydggggggkrdk",
            "kyydggggggrkdk",
            "kdydggggggkrdk",
            "kddddddddddddk",
            ".kkkkkkkkkkkk.",
            ".............."
        };
        const u16 ck = LceStyle::rgb15(0x14161A);
        const u16 cd = LceStyle::rgb15(0x464A54);
        const u16 cb = LceStyle::rgb15(0x5CA8F8);
        const u16 cg = LceStyle::rgb15(0x68C858);
        const u16 cy = LceStyle::rgb15(0xF0D850);
        const u16 cr = LceStyle::rgb15(0xE85858);
        for (int y = 0; y < 14; y++) {
            for (int x = 0; x < 14; x++) {
                const char ch = ART[y][x];
                if (ch == '.') continue;
                u16 c = ck;
                if (ch == 'd') c = cd;
                else if (ch == 'b') c = cb;
                else if (ch == 'g') c = cg;
                else if (ch == 'y') c = cy;
                else if (ch == 'r') c = cr;
                fb[(y0 + 1 + y) * 256 + (x0 + 1 + x)] = c;
            }
        }
    }

    void drawMonitorIcon(u16* fb, int x0, int y0) {
        // 14x14 pixelated monitor icon for Graphics
        static const char* const ART[14] = {
            "..............",
            ".kkkkkkkkkkkk.",
            "kbbbbbbbbbbbbk",
            "kbbwbbbbbbbbbk",
            "kbbwwbbbbbbbbk",
            "kbbbbbbbbbbbbk",
            "kbbbbbbbbbbbbk",
            "kbbbbbbbbbbbbk",
            ".kkkkkkkkkkkk.",
            ".....kkkk.....",
            ".....kddk.....",
            "...kkkkkkkk...",
            "...kddddddk...",
            ".............."
        };
        const u16 ck = LceStyle::rgb15(0x14161A);
        const u16 cb = LceStyle::rgb15(0x4A68D8);
        const u16 cw = LceStyle::rgb15(0x98C8FF);
        const u16 cd = LceStyle::rgb15(0x646874);
        for (int y = 0; y < 14; y++) {
            for (int x = 0; x < 14; x++) {
                const char ch = ART[y][x];
                if (ch == '.') continue;
                fb[(y0 + 1 + y) * 256 + (x0 + 1 + x)] = (ch == 'k') ? ck : (ch == 'b' ? cb : (ch == 'w' ? cw : cd));
            }
        }
    }

    void drawSpeakerIcon(u16* fb, int x0, int y0) {
        // 14x14 pixelated speaker icon for Sound
        static const char* const ART[14] = {
            "..............",
            "......kk......",
            ".....kook.....",
            "....koook..k..",
            ".kkkoooook..k.",
            ".koooooook.k.k",
            ".koooooook.k.k",
            ".koooooook.k.k",
            ".kkkoooook..k.",
            "....koook..k..",
            ".....kook.....",
            "......kk......",
            "..............",
            ".............."
        };
        const u16 ck = LceStyle::rgb15(0x14161A);
        const u16 co = LceStyle::rgb15(0xD89848);
        for (int y = 0; y < 14; y++) {
            for (int x = 0; x < 14; x++) {
                const char ch = ART[y][x];
                if (ch == '.') continue;
                fb[(y0 + 1 + y) * 256 + (x0 + 1 + x)] = (ch == 'k') ? ck : co;
            }
        }
    }

    void drawLightButton(u16* fb, int x, int y, int w, int h, const char* label, bool selected) {
        LceStyle::drawRaisedBox(fb, x, y, w, h, 0xC6C8CC, 0xECEEF0, 0x7A7E84, 0x16181C);
        if (selected) {
            const u16 yHi = LceStyle::rgb15(0xFFF688);
            const u16 yLo = LceStyle::rgb15(0xE8D448);
            LceStyle::fillRect(fb, x - 1, y - 1, x + w + 1, y + 1, yHi);
            LceStyle::fillRect(fb, x - 1, y + h - 1, x + w + 1, y + h + 1, yLo);
            LceStyle::fillRect(fb, x - 1, y - 1, x + 1, y + h + 1, yHi);
            LceStyle::fillRect(fb, x + w - 1, y - 1, x + w + 1, y + h + 1, yLo);
        }
        const int ty = y + (h - 7) / 2;
        Font::drawCentered(fb, label, x + w / 2 + 1, ty + 1, 0xE6E8EC, 1, false);
        Font::drawCentered(fb, label, x + w / 2,     ty,     0x26282C, 1, false);
    }

    void drawOptionsHeader(u16* fb, const char* title, int iconKind) {
        LceStyle::fillRect(fb, 0, 0, 256, 22, LceStyle::rgb15(0xDCDEDF));
        LceStyle::fillRect(fb, 0, 21, 256, 23, LceStyle::rgb15(0x14161A));
        if (iconKind == 0)      drawGearIcon(fb, 6, 3);
        else if (iconKind == 1) drawDsIcon(fb, 6, 3);
        else if (iconKind == 2) drawMonitorIcon(fb, 6, 3);
        else if (iconKind == 3) drawSpeakerIcon(fb, 6, 3);
        else if (iconKind == 5) Atlas::drawItemIcon(fb, 6, 3, 16, BLK_GRASS);
        else                    drawManualIcon(fb, 6, 3);
        Font::drawCentered(fb, title, 128, 7, 0x26282C, 1, false);
        // Subtle touch-back button on right end of header
        LceStyle::drawRaisedBox(fb, 218, 3, 34, 15, 0xC2C4C8, 0xECEEF0, 0x7A7E84, 0x26282C);
        Font::drawCentered(fb, "Back", 235, 7, 0x26282C, 1, false);
    }

    void drawToggleSwitch(u16* fb, int x, int y, bool on, bool focused) {
        const u16 brd = LceStyle::rgb15(focused ? 0xFFF688 : 0x101216);
        LceStyle::fillRect(fb, x - 1, y - 1, x + 39, y + 17, brd);
        LceStyle::fillRect(fb, x, y, x + 38, y + 16, LceStyle::rgb15(on ? 0x4ED828 : 0x363A42));
        if (on) {
            // Vertical white 'I' on green left half + raised white knob on right half
            LceStyle::fillRect(fb, x + 8, y + 4, x + 10, y + 12, LceStyle::rgb15(0xFFFFFF));
            LceStyle::drawRaisedBox(fb, x + 20, y + 1, 17, 14, 0xE4E6EA, 0xFFFFFF, 0x90949C, 0x181A1E);
        } else {
            // Raised white knob on left half + small hollow square on dark right half
            LceStyle::drawRaisedBox(fb, x + 1, y + 1, 17, 14, 0xE4E6EA, 0xFFFFFF, 0x90949C, 0x181A1E);
            LceStyle::fillRect(fb, x + 26, y + 5, x + 32, y + 11, LceStyle::rgb15(0xB8BCC4));
            LceStyle::fillRect(fb, x + 28, y + 7, x + 30, y + 9,  LceStyle::rgb15(0x363A42));
        }
    }

    void drawGreenSlider(u16* fb, int x, int y, int w, int val012, bool focused) {
        const int fillW = (val012 <= 0) ? 10 : (val012 == 1 ? (w / 2) : (w - 4));
        const int thumbX = (val012 <= 0) ? x : (val012 == 1 ? (x + w / 2 - 4) : (x + w - 8));
        LceStyle::fillRect(fb, x, y + 3, x + w, y + 11, LceStyle::rgb15(0x141618));
        LceStyle::fillRect(fb, x + 1, y + 4, x + w - 1, y + 10, LceStyle::rgb15(0x484C54));
        LceStyle::fillRect(fb, x + 1, y + 4, x + 1 + fillW, y + 10, LceStyle::rgb15(0x54DC2A));
        LceStyle::drawRaisedBox(fb, thumbX, y, 8, 14, 0xDCDEDF, 0xFFFFFF, 0x7A7E84,
                                focused ? 0xFFF688 : 0x101216);
    }

    void drawOptHubButton(u16* fb, int x, int y, int w, int h, const char* label, int iconKind, bool selected) {
        LceStyle::drawRaisedBox(fb, x, y, w, h, 0xC6C8CC, 0xECEEF0, 0x7A7E84, 0x16181C);
        if (selected) {
            const u16 yHi = LceStyle::rgb15(0xFFF688);
            const u16 yLo = LceStyle::rgb15(0xE8D448);
            LceStyle::fillRect(fb, x - 1, y - 1, x + w + 1, y + 1, yHi);
            LceStyle::fillRect(fb, x - 1, y + h - 1, x + w + 1, y + h + 1, yLo);
            LceStyle::fillRect(fb, x - 1, y - 1, x + 1, y + h + 1, yHi);
            LceStyle::fillRect(fb, x + w - 1, y - 1, x + w + 1, y + h + 1, yLo);
        }
        const int ix = x + 6;
        const int iy = y + (h - 16) / 2;
        if (iconKind == 0)      drawDsIcon(fb, ix, iy);
        else if (iconKind == 1) drawMonitorIcon(fb, ix, iy);
        else if (iconKind == 2) drawSpeakerIcon(fb, ix, iy);
        else if (iconKind == 4) Atlas::drawItemIcon(fb, ix, iy, 16, BLK_GRASS);
        else                    drawManualIcon(fb, ix, iy);
        const int ty = y + (h - 7) / 2;
        Font::draw(fb, label, x + 28, ty + 1, 0xE6E8EC, 1, false);
        Font::draw(fb, label, x + 27, ty,     0x26282C, 1, false);
    }

    // Shared scrollable New 3DS Achievements viewer (used in both Main Menu & Pause Menu!)
    void drawAchievementsPanel(u16* fb, bool inGame, bool achDisabled) {
        if (inGame) LceStyle::drawTopNavTabs(fb, TAB_MENU);
        const int topY = inGame ? 26 : 6;
        LceStyle::drawRaisedBox(fb, 6, topY, 244, inGame ? 162 : 180, 0x282B34, 0x5E6474, 0x16181E);

        char hdr[40];
        snprintf(hdr, sizeof(hdr), "ACHIEVEMENTS (%d/%d)", Achievements::unlockedCount(), Achievements::count());
        Font::draw(fb, hdr, 14, topY + 6, 0xFFFF55, 1, true);
        if (inGame && achDisabled) {
            Font::draw(fb, "OFF", 224, topY + 6, 0xFF6868, 1, true);
        }

        const int visibleRows = inGame ? 4 : 5;
        if (s_achSel < s_achScroll) s_achScroll = s_achSel;
        if (s_achSel >= s_achScroll + visibleRows) s_achScroll = s_achSel - visibleRows + 1;
        if (s_achScroll < 0) s_achScroll = 0;

        for (int r = 0; r < visibleRows; r++) {
            const int idx = s_achScroll + r;
            if (idx >= Achievements::count()) break;
            const int ry = topY + 18 + r * 22;
            const bool sel = (idx == s_achSel);
            const bool unl = Achievements::isUnlocked((AchievementId)idx);
            const AchievementInfo& inf = Achievements::info(idx);
            LceStyle::drawRaisedBox(fb, 12, ry, 232, 20,
                                    unl ? (sel ? 0x4E6E46 : 0x364D34) : (sel ? 0x484E60 : 0x2E313B),
                                    sel ? 0xFFF688 : (unl ? 0x72A86A : 0x525666),
                                    0x181A20,
                                    sel ? 0xFFF278 : 0x101216);
            Atlas::drawItemIcon(fb, 16, ry + 2, 16, inf.iconItemId);
            Font::draw(fb, inf.name, 36, ry + 6, unl ? 0xFFFF70 : (sel ? 0xFFFFFF : 0xB0B6C4), 1, true);
            const char* tag = unl ? "DONE" : "LOCK";
            Font::draw(fb, tag, 238 - Font::width(tag), ry + 6, unl ? 0x78FF80 : 0x787E8C, 1, true);
        }

        // Wrapped 2-line description box for highlighted achievement (never overflows box borders!)
        const int descY = topY + 18 + visibleRows * 22 + 3;
        const int descH = inGame ? 30 : 32;
        const AchievementInfo& cur = Achievements::info(s_achSel);
        LceStyle::drawRecessedBox(fb, 12, descY, 178, descH, 0x1E2028, 0x121418, 0x4E5260);
        if (Font::width(cur.desc, 1) <= 166) {
            Font::drawCentered(fb, cur.desc, 101, descY + (descH - 8) / 2, 0xE0E6F0, 1, true);
        } else {
            Font::drawWrappedCentered(fb, cur.desc, 101, descY + 5, 166, 0xE0E6F0);
        }
        LceStyle::drawButton(fb, 194, descY, 50, descH, "Back", LceStyle::BTN_NORMAL);
    }

    // Authentic New 3DS / Nintendo DS Edition light-gray beveled button with icon & yellow focus outline!
    void drawDsMenuButton(u16* fb, int x, int y, int w, int h, const char* label, int iconKind, int skinId, bool selected) {
        // Light-gray beveled surface matching uploaded reference
        LceStyle::drawRaisedBox(fb, x, y, w, h, 0xC6C8CC, 0xECEEF0, 0x7A7E84, 0x16181C);
        if (selected) {
            // Crisp 2px bright yellow selection border (just like Play in the reference!)
            const u16 yHi = LceStyle::rgb15(0xFFF688);
            const u16 yLo = LceStyle::rgb15(0xE8D448);
            LceStyle::fillRect(fb, x - 1, y - 1, x + w + 1, y + 1, yHi);
            LceStyle::fillRect(fb, x - 1, y + h - 1, x + w + 1, y + h + 1, yLo);
            LceStyle::fillRect(fb, x - 1, y - 1, x + 1, y + h + 1, yHi);
            LceStyle::fillRect(fb, x + w - 1, y - 1, x + w + 1, y + h + 1, yLo);
        }

        const int ix = x + 6;
        const int iy = y + (h - 16) / 2;
        if (iconKind == 0) {
            drawGlobeIcon(fb, ix, iy);
        } else if (iconKind == 1) {
            drawGearIcon(fb, ix, iy);
        } else if (iconKind == 2) {
            LceStyle::fillRect(fb, ix - 1, iy - 1, ix + 17, iy + 17, LceStyle::rgb15(0x14161A));
            SkinManager::drawFaceIcon(fb, ix, iy, 16, skinId);
        } else if (iconKind == 3) {
            drawTrophyIcon(fb, ix, iy);
        } else {
            drawManualIcon(fb, ix, iy);
        }

        const int ty = y + (h - 7) / 2;
        Font::draw(fb, label, x + 28, ty + 1, 0xE6E8EC, 1, false);
        Font::draw(fb, label, x + 27, ty,     0x2A2D32, 1, false);
    }

    // --- Title / Create / Options / TU5 Skins Rendering ---
    const char* worldSizeLabel(WorldSize s) {
        return s == WS_CLASSIC_128 ? "Classic (128x128)" : (s == WS_MEDIUM_256 ? "Medium (256x256)" : "Infinite");
    }

    const char* renderDistLabel(int r) {
        if (r <= 1) return "Tiny (12 blk)";
        if (r == 2) return "Short (16 blk)";
        if (r == 3) return "Normal (24 blk)";
        return "Far (32 blk)";
    }

    const char* controlSchemeLabel(ControlScheme s) {
        if (s == CTRL_ABXY_A) return "ABXY (A)";
        if (s == CTRL_ABXY_B) return "ABXY (B)";
        return "Stylus";
    }

    const char* sensitivityLabel(uint8_t s) {
        if (s == 0) return "Low";
        if (s == 2) return "High";
        return "Medium";
    }

    // --- Shared handheld-style Options & Button Mapping Screen (Title + In-Game Pause!) ---
    void drawOptionsScreen(const GameSettings& cfg) {
        LceStyle::fillRect(s_subBack, 0, 23, 256, 192, LceStyle::rgb15(0x282A2E));

        if (s_optPage == OPT_HUB) {
            drawOptionsHeader(s_subBack, "Options", 0);
            drawOptHubButton(s_subBack, 14, 28,  228, 22, "Controls",       0, s_optSel == 0);
            drawOptHubButton(s_subBack, 14, 54,  228, 22, "Graphics",       1, s_optSel == 1);
            drawOptHubButton(s_subBack, 14, 80,  228, 22, "Resource Packs", 4, s_optSel == 2);
            drawOptHubButton(s_subBack, 14, 106, 228, 22, "Sound",          2, s_optSel == 3);
            drawOptHubButton(s_subBack, 14, 132, 228, 22, "Credits",        3, s_optSel == 4);
            drawLightButton (s_subBack, 68, 160, 120, 22, "Back",              s_optSel == 5);
        } else if (s_optPage == OPT_CONTROLS) {
            drawOptionsHeader(s_subBack, "Controls", 1);
            char camBuf[32];
            snprintf(camBuf, sizeof(camBuf), "Camera: %s", controlSchemeLabel(cfg.controlScheme));
            drawLightButton(s_subBack, 14, 30, 228, 22, camBuf, s_optSel == 0);

            Font::draw(s_subBack, "Sensitivity", 16, 60, s_optSel == 1 ? 0xFFFF88 : 0xF0F2F6);
            const char* sTxt = sensitivityLabel(cfg.sensitivity);
            Font::draw(s_subBack, sTxt, 240 - Font::width(sTxt), 60, 0xFFFF78);
            drawGreenSlider(s_subBack, 16, 72, 224, cfg.sensitivity, s_optSel == 1);

            Font::draw(s_subBack, "Invert Y", 16, 98, s_optSel == 2 ? 0xFFFF88 : 0xF0F2F6);
            drawToggleSwitch(s_subBack, 200, 94, cfg.invertY, s_optSel == 2);

            Font::draw(s_subBack, "Auto-Jump", 16, 124, s_optSel == 3 ? 0xFFFF88 : 0xF0F2F6);
            drawToggleSwitch(s_subBack, 200, 120, cfg.autoJump, s_optSel == 3);

            drawLightButton(s_subBack, 14, 154, 228, 24, "Button Mapping", s_optSel == 4);
        } else if (s_optPage == OPT_MAPPING) {
            drawOptionsHeader(s_subBack, "Button Mapping", 1);
            char camBuf[32];
            snprintf(camBuf, sizeof(camBuf), "Camera: %s", controlSchemeLabel(cfg.controlScheme));
            LceStyle::drawRaisedBox(s_subBack, 16, 26, 224, 18, 0x529A38, 0x82CE60, 0x2E5C20, 0x101410);
            Font::drawCentered(s_subBack, camBuf, 128, 31, 0xFFFFFF, 1, true);

            // Scrollable dark binding table (6 visible rows x 16px = 96px, y = 48..144)
            LceStyle::drawRecessedBox(s_subBack, 12, 47, 204, 100, 0x121418, 0x0A0C0E, 0x585C66);
            if (s_mapSel < s_mapScroll) s_mapScroll = s_mapSel;
            if (s_mapSel >= s_mapScroll + 6) s_mapScroll = s_mapSel - 5;
            if (s_mapScroll < 0) s_mapScroll = 0;
            if (s_mapScroll > ACT_COUNT - 6) s_mapScroll = ACT_COUNT - 6;

            for (int r = 0; r < 6; r++) {
                const int idx = s_mapScroll + r;
                if (idx >= ACT_COUNT) break;
                const int ry = 49 + r * 16;
                const bool sel = (idx == s_mapSel);
                if (sel) {
                    LceStyle::fillRect(s_subBack, 14, ry, 214, ry + 15, LceStyle::rgb15(0x364462));
                }
                Font::draw(s_subBack, Controls::actionName((ControlAction)idx), 18, ry + 4,
                           sel ? 0xFFFFFF : 0xDCDFE6, 1, false);
                const char* kn = Controls::keyName(cfg.binds[idx]);
                const u32 kc = (cfg.binds[idx] == 0) ? 0x888E98 : (sel ? 0xFFFF60 : 0xE8E078);
                Font::draw(s_subBack, kn, 210 - Font::width(kn), ry + 4, kc, 1, false);
            }

            // Right scrollbar Up/Down buttons
            drawLightButton(s_subBack, 220, 47, 24, 48, "^", false);
            drawLightButton(s_subBack, 220, 99, 24, 48, "v", false);

            Font::drawCentered(s_subBack, "Tap or press A to remap", 128, 151, 0xC8CED8);
            drawLightButton(s_subBack, 14,  164, 110, 22, "Defaults", false);
            drawLightButton(s_subBack, 132, 164, 110, 22, "Done",     false);

            // Remap Capture Modal Overlay!
            if (s_remapActive) {
                LceStyle::drawRaisedBox(s_subBack, 20, 40, 216, 116, 0x262932, 0x8A90A2, 0x121418, 0xFFF688);
                Font::drawCentered(s_subBack, "Press a button for:", 128, 50, 0xE4E8F0);
                Font::drawCentered(s_subBack, Controls::actionName((ControlAction)s_mapSel), 128, 66, 0xFFFF60, 1, true);
                char curK[32];
                snprintf(curK, sizeof(curK), "Current: %s", Controls::keyName(cfg.binds[s_mapSel]));
                Font::drawCentered(s_subBack, curK, 128, 84, 0x98D8FF);
                Font::drawCentered(s_subBack, "Used buttons swap cleanly", 128, 100, 0xB8C0CC);
                drawLightButton(s_subBack, 32,  122, 88, 22, "Unbind", false);
                drawLightButton(s_subBack, 136, 122, 88, 22, "Cancel", false);
            }
        } else if (s_optPage == OPT_GRAPHICS) {
            drawOptionsHeader(s_subBack, "Graphics", 2);
            char rdBuf[32], skyBuf[32];
            const char* pName = (cfg.panoMode == PANO_AUTO) ? "Auto" : (cfg.panoMode == PANO_DAY ? "Day" : "Night");
            snprintf(rdBuf,  sizeof(rdBuf),  "Render: %s", renderDistLabel(cfg.viewRadius));
            snprintf(skyBuf, sizeof(skyBuf), "Sky Theme: %s", pName);
            drawLightButton(s_subBack, 14, 30, 228, 22, rdBuf,  s_optSel == 0);
            drawLightButton(s_subBack, 14, 56, 228, 22, skyBuf, s_optSel == 1);
            Font::draw(s_subBack, "Button Hints", 16, 87, s_optSel == 2 ? 0xFFFF88 : 0xF0F2F6);
            drawToggleSwitch(s_subBack, 200, 83, cfg.showPrompts, s_optSel == 2);
            Font::draw(s_subBack, "Live Minimap", 16, 111, s_optSel == 3 ? 0xFFFF88 : 0xF0F2F6);
            drawToggleSwitch(s_subBack, 200, 107, cfg.showMinimap, s_optSel == 3);
            Font::draw(s_subBack, "Field Guide Tips", 16, 135, s_optSel == 4 ? 0xFFFF88 : 0xF0F2F6);
            drawToggleSwitch(s_subBack, 200, 131, cfg.showTips, s_optSel == 4);
            drawLightButton(s_subBack, 68, 160, 120, 22, "Back", s_optSel == 5);
        } else if (s_optPage == OPT_PACKS) {
            drawOptionsHeader(s_subBack, "Resource Packs", 5);
            const int cnt = PngLoader::resourcePackCount();
            const int act = PngLoader::activeResourcePackIndex();
            if (s_packSel >= cnt) s_packSel = (cnt > 0) ? (cnt - 1) : 0;
            if (s_packSel < 0) s_packSel = 0;
            if (s_packSel < s_packScroll) s_packScroll = s_packSel;
            if (s_packSel >= s_packScroll + 4) s_packScroll = s_packSel - 3;
            if (s_packScroll < 0) s_packScroll = 0;

            const bool hasScroll = (cnt > 4);
            const int rowW = hasScroll ? 212 : 232;
            for (int r = 0; r < 4; r++) {
                const int idx = s_packScroll + r;
                const int ry = 28 + r * 26;
                if (idx < cnt) {
                    const bool sel = (idx == s_packSel);
                    const bool isAct = (idx == act);
                    LceStyle::drawRaisedBox(s_subBack, 12, ry, rowW, 24,
                                            isAct ? (sel ? 0x426C48 : 0x325238) : (sel ? 0x526288 : 0x343842),
                                            sel ? 0xFFF688 : (isAct ? 0x72C07A : 0x5C6270),
                                            0x1A1C22,
                                            sel ? 0xFFF278 : 0x101216);
                    char shortName[24];
                    snprintf(shortName, sizeof(shortName), "%.22s", PngLoader::resourcePackName(idx));
                    Font::draw(s_subBack, shortName, 18, ry + 3, sel ? 0xFFFF88 : 0xFFFFFF, 1, true);
                    Font::draw(s_subBack, PngLoader::resourcePackSubtitle(idx), 18, ry + 13, 0xB8C4D4, 1, false);
                    if (isAct) {
                        const char* tag = "ACTIVE";
                        Font::draw(s_subBack, tag, 12 + rowW - 6 - Font::width(tag), ry + 4, 0x78FF88, 1, true);
                    }
                } else {
                    LceStyle::drawRecessedBox(s_subBack, 12, ry, rowW, 24, 0x22252C, 0x16181E, 0x3A3E48);
                }
            }
            if (hasScroll) {
                LceStyle::drawButton(s_subBack, 228, 28, 16, 48, "^", s_packScroll > 0 ? LceStyle::BTN_NORMAL : LceStyle::BTN_DISABLED);
                LceStyle::drawButton(s_subBack, 228, 82, 16, 48, "v", (s_packScroll + 4 < cnt) ? LceStyle::BTN_NORMAL : LceStyle::BTN_DISABLED);
            }

            Font::drawCentered(s_subBack, cnt > 1 ? "Tap pack + Apply   (/Blockgame/textures/)"
                                                  : "Drop packs in /Blockgame/textures/",
                               128, 138, 0xB8C4D4);

            const bool alreadyAct = (s_packSel == act);
            LceStyle::drawButton(s_subBack, 12,  154, 92, 24, alreadyAct ? "Active" : "Apply",
                                 alreadyAct ? LceStyle::BTN_NORMAL : LceStyle::BTN_GREEN);
            LceStyle::drawButton(s_subBack, 110, 154, 72, 24, "Refresh", LceStyle::BTN_NORMAL);
            LceStyle::drawButton(s_subBack, 188, 154, 56, 24, "Back",    LceStyle::BTN_NORMAL);
        } else if (s_optPage == OPT_SOUND) {
            drawOptionsHeader(s_subBack, "Sound", 3);
            Font::draw(s_subBack, "Music (CC0)", 16, 40, s_optSel == 0 ? 0xFFFF88 : 0xF0F2F6);
            drawToggleSwitch(s_subBack, 200, 36, cfg.musicEnabled, s_optSel == 0);
            Font::draw(s_subBack, "Sound Effects", 16, 68, s_optSel == 1 ? 0xFFFF88 : 0xF0F2F6);
            drawToggleSwitch(s_subBack, 200, 64, cfg.sfxEnabled, s_optSel == 1);
            LceStyle::drawRecessedBox(s_subBack, 14, 96, 228, 46, 0x1E2026, 0x121418, 0x525662);
            Font::drawCentered(s_subBack, "22 kHz Lossless PCM (CC0)", 128, 105, 0xA8C8FF);
            Font::drawCentered(s_subBack, "Custom audio: /Blockgame/music/", 128, 121, 0xC8CED8);
            drawLightButton(s_subBack, 68, 154, 120, 24, "Back", s_optSel == 2);
        } else {
            drawOptionsHeader(s_subBack, "Credits", 4);
            LceStyle::drawRecessedBox(s_subBack, 14, 30, 228, 116, 0x1E2026, 0x121418, 0x525662);
            Font::drawCentered(s_subBack, "BLOCKGAME DS", 128, 39, 0xFFFF55);
            Font::drawCentered(s_subBack, "by Kubusiak",  128, 52, 0x80FF90);
            Font::drawCentered(s_subBack, "4 MB Nintendo DS Engine", 128, 70, 0xE0E4EC);
            Font::drawCentered(s_subBack, "Built with BlocksDS 2.1.0", 128, 83, 0xC8D0DC);
            Font::drawCentered(s_subBack, "100% CC0 Textures, SFX & Music", 128, 100, 0xA8C8FF);
            Font::drawCentered(s_subBack, "See CREDITS_CC0.md on GitHub", 128, 116, 0xB8C0CC);
            drawLightButton(s_subBack, 68, 154, 120, 24, "Back", true);
        }
        presentSub(false);
    }

    // Returns true when exiting OPT_HUB back to caller (Title Main Menu or In-Game Pause Menu)
    bool updateOptionsScreen(GameSettings& cfg, u32 keysDown, bool touchDown, int tx, int ty, bool& outChanged) {
        outChanged = false;

        // 1. Active Button Remap Capture Modal
        if (s_optPage == OPT_MAPPING && s_remapActive) {
            if (s_remapWaitRelease) {
                if ((keysHeld() & 0x0FFF) == 0 && !touchDown) s_remapWaitRelease = false;
                return false;
            }
            if (touchDown) {
                if (tx >= 32 && tx <= 120 && ty >= 122 && ty <= 144) {
                    // Unbind
                    Controls::bindOrSwap(cfg, (ControlAction)s_mapSel, 0);
                    SkinManager::saveSettings(cfg);
                    Sfx::uiClick();
                    s_remapActive = false;
                    outChanged = true;
                    drawOptionsScreen(cfg);
                    return false;
                }
                if (tx >= 136 && tx <= 224 && ty >= 122 && ty <= 144) {
                    // Cancel
                    Sfx::uiClick();
                    s_remapActive = false;
                    drawOptionsScreen(cfg);
                    return false;
                }
            }
            constexpr u32 BINDABLE_MASK = KEY_A | KEY_B | KEY_SELECT | KEY_START |
                                          KEY_RIGHT | KEY_LEFT | KEY_UP | KEY_DOWN |
                                          KEY_R | KEY_L | KEY_X | KEY_Y;
            const u32 pressed = keysDown & BINDABLE_MASK;
            if (pressed != 0) {
                const uint16_t dsKey = (uint16_t)(pressed & (~pressed + 1u));
                Controls::bindOrSwap(cfg, (ControlAction)s_mapSel, dsKey);
                SkinManager::saveSettings(cfg);
                Sfx::craftDone();
                s_remapActive = false;
                outChanged = true;
                drawOptionsScreen(cfg);
            }
            return false;
        }

        // Header Back button tap (x=218..252, y=0..22)
        const bool headerBack = touchDown && (tx >= 216 && ty <= 22);
        bool redraw = false;

        if (s_optPage == OPT_HUB) {
            if (keysDown & KEY_UP)   { s_optSel = (s_optSel + 5) % 6; redraw = true; }
            if (keysDown & KEY_DOWN) { s_optSel = (s_optSel + 1) % 6; redraw = true; }
            if ((keysDown & KEY_B) || headerBack) { Sfx::uiClick(); return true; }
            int act = (keysDown & KEY_A) ? s_optSel : -1;
            if (touchDown) {
                if (tx >= 14 && tx <= 242) {
                    if (ty >= 28 && ty <= 50)        act = 0;
                    else if (ty >= 54 && ty <= 76)   act = 1;
                    else if (ty >= 80 && ty <= 102)  act = 2;
                    else if (ty >= 106 && ty <= 128) act = 3;
                    else if (ty >= 132 && ty <= 154) act = 4;
                    else if (ty >= 160 && ty <= 182) act = 5;
                }
            }
            if (act == 5) { Sfx::uiClick(); return true; }
            if (act >= 0) {
                Sfx::uiClick();
                s_optSel = 0;
                if (act == 0)      s_optPage = OPT_CONTROLS;
                else if (act == 1) s_optPage = OPT_GRAPHICS;
                else if (act == 2) {
                    PngLoader::scanResourcePacks();
                    s_packSel = PngLoader::activeResourcePackIndex();
                    s_packScroll = (s_packSel >= 4) ? (s_packSel - 3) : 0;
                    s_optPage = OPT_PACKS;
                }
                else if (act == 3) s_optPage = OPT_SOUND;
                else if (act == 4) s_optPage = OPT_CREDITS;
                redraw = true;
            }
        } else if (s_optPage == OPT_PACKS) {
            const int cnt = PngLoader::resourcePackCount();
            auto applySelectedPack = [&]() {
                if (s_packSel < 0 || s_packSel >= cnt) return;
                if (s_packSel == PngLoader::activeResourcePackIndex()) { Sfx::uiClick(); return; }
                // Show crisp modal while decoding PNGs into VRAM Bank D
                LceStyle::drawRaisedBox(s_subBack, 28, 72, 200, 44, 0x222630, 0x7A849A, 0x101216, 0xFFF688);
                Font::drawCentered(s_subBack, "Applying Resource Pack...", 128, 84, 0xFFFF70, 1, true);
                Font::drawCentered(s_subBack, PngLoader::resourcePackName(s_packSel), 128, 99, 0xE0E6F0, 1, false);
                presentSub(false);

                PngLoader::setActiveResourcePack(s_packSel);
                PngLoader::saveActiveResourcePack();
                SkinManager::invalidateCache();
                Atlas::reload(cfg.skinId);
                HudOverlay::reloadIcons();
                Sfx::craftDone();
                outChanged = true;
                redraw = true;
            };

            if ((keysDown & KEY_UP) && cnt > 0)   { s_packSel = (s_packSel + cnt - 1) % cnt; Sfx::uiClick(); redraw = true; }
            if ((keysDown & KEY_DOWN) && cnt > 0) { s_packSel = (s_packSel + 1) % cnt; Sfx::uiClick(); redraw = true; }
            if ((keysDown & KEY_B) || headerBack) { Sfx::uiClick(); s_optPage = OPT_HUB; s_optSel = 2; redraw = true; }
            else if (keysDown & KEY_A)            { applySelectedPack(); }
            if (touchDown) {
                const bool hasScroll = (cnt > 4);
                const int listRight = hasScroll ? 224 : 244;
                if (hasScroll && tx >= 226 && tx <= 246 && ty >= 28 && ty <= 130) {
                    if (ty < 78 && s_packScroll > 0) {
                        s_packScroll--;
                        if (s_packSel >= s_packScroll + 4) s_packSel = s_packScroll + 3;
                        Sfx::uiClick(); redraw = true;
                    } else if (ty >= 80 && s_packScroll + 4 < cnt) {
                        s_packScroll++;
                        if (s_packSel < s_packScroll) s_packSel = s_packScroll;
                        Sfx::uiClick(); redraw = true;
                    }
                } else if (tx >= 12 && tx <= listRight && ty >= 28 && ty <= 130) {
                    const int row = (ty - 28) / 26;
                    const int idx = s_packScroll + row;
                    if (row >= 0 && row < 4 && idx < cnt) {
                        if (idx == s_packSel) {
                            applySelectedPack();
                        } else {
                            s_packSel = idx;
                            Sfx::uiClick();
                            redraw = true;
                        }
                    }
                } else if (ty >= 154 && ty <= 178) {
                    if (tx >= 12 && tx <= 104)       { applySelectedPack(); }
                    else if (tx >= 110 && tx <= 182) {
                        PngLoader::scanResourcePacks();
                        s_packSel = PngLoader::activeResourcePackIndex();
                        s_packScroll = (s_packSel >= 4) ? (s_packSel - 3) : 0;
                        Sfx::uiClick(); redraw = true;
                    } else if (tx >= 188 && tx <= 244) {
                        Sfx::uiClick(); s_optPage = OPT_HUB; s_optSel = 2; redraw = true;
                    }
                }
            }
        } else if (s_optPage == OPT_CONTROLS) {
            if (keysDown & KEY_UP)   { s_optSel = (s_optSel + 4) % 5; redraw = true; }
            if (keysDown & KEY_DOWN) { s_optSel = (s_optSel + 1) % 5; redraw = true; }
            if ((keysDown & KEY_B) || headerBack) { Sfx::uiClick(); s_optPage = OPT_HUB; s_optSel = 0; redraw = true; }
            if (s_optSel == 1 && (keysDown & KEY_LEFT) && cfg.sensitivity > 0)  { cfg.sensitivity--; SkinManager::saveSettings(cfg); Sfx::uiClick(); outChanged = true; redraw = true; }
            if (s_optSel == 1 && (keysDown & KEY_RIGHT) && cfg.sensitivity < 2) { cfg.sensitivity++; SkinManager::saveSettings(cfg); Sfx::uiClick(); outChanged = true; redraw = true; }

            int act = (keysDown & KEY_A) ? s_optSel : -1;
            if (touchDown) {
                if (tx >= 14 && tx <= 242) {
                    if (ty >= 30 && ty <= 52)       act = 0;
                    else if (ty >= 60 && ty <= 88) {
                        cfg.sensitivity = (tx < 95) ? 0 : (tx < 165 ? 1 : 2);
                        SkinManager::saveSettings(cfg); Sfx::uiClick(); s_optSel = 1; outChanged = true; redraw = true;
                    }
                    else if (ty >= 92 && ty <= 114) act = 2;
                    else if (ty >= 118 && ty <= 140) act = 3;
                    else if (ty >= 154 && ty <= 178) act = 4;
                }
            }
            if (act == 0) {
                Controls::applyPreset(cfg, (ControlScheme)(((int)cfg.controlScheme + 1) % 3));
                SkinManager::saveSettings(cfg); Sfx::uiClick(); s_optSel = 0; outChanged = true; redraw = true;
            } else if (act == 1) {
                cfg.sensitivity = (uint8_t)((cfg.sensitivity + 1) % 3);
                SkinManager::saveSettings(cfg); Sfx::uiClick(); outChanged = true; redraw = true;
            } else if (act == 2) {
                cfg.invertY = !cfg.invertY;
                SkinManager::saveSettings(cfg); Sfx::uiClick(); s_optSel = 2; outChanged = true; redraw = true;
            } else if (act == 3) {
                cfg.autoJump = !cfg.autoJump;
                SkinManager::saveSettings(cfg); Sfx::uiClick(); s_optSel = 3; outChanged = true; redraw = true;
            } else if (act == 4) {
                Sfx::uiClick();
                s_optPage = OPT_MAPPING; s_mapSel = 0; s_mapScroll = 0; s_remapActive = false;
                redraw = true;
            }
        } else if (s_optPage == OPT_MAPPING) {
            if (keysDown & KEY_UP)   { s_mapSel = (s_mapSel + ACT_COUNT - 1) % ACT_COUNT; redraw = true; }
            if (keysDown & KEY_DOWN) { s_mapSel = (s_mapSel + 1) % ACT_COUNT; redraw = true; }
            if ((keysDown & KEY_B) || headerBack) {
                Sfx::uiClick(); s_optPage = OPT_CONTROLS; s_optSel = 4; redraw = true;
            } else if (keysDown & KEY_A) {
                Sfx::uiClick(); s_remapActive = true; s_remapWaitRelease = true; redraw = true;
            }
            if (touchDown) {
                if (tx >= 16 && tx <= 240 && ty >= 26 && ty <= 44) {
                    Controls::applyPreset(cfg, (ControlScheme)(((int)cfg.controlScheme + 1) % 3));
                    SkinManager::saveSettings(cfg); Sfx::uiClick(); outChanged = true; redraw = true;
                } else if (tx >= 12 && tx <= 216 && ty >= 48 && ty <= 145) {
                    const int row = (ty - 49) / 16;
                    const int idx = s_mapScroll + row;
                    if (row >= 0 && row < 6 && idx < ACT_COUNT) {
                        Sfx::uiClick();
                        s_mapSel = idx;
                        s_remapActive = true;
                        s_remapWaitRelease = true;
                        redraw = true;
                    }
                } else if (tx >= 220 && tx <= 244 && ty >= 47 && ty <= 95) {
                    if (s_mapScroll > 0) { s_mapScroll--; if (s_mapSel >= s_mapScroll + 6) s_mapSel = s_mapScroll + 5; Sfx::uiClick(); redraw = true; }
                } else if (tx >= 220 && tx <= 244 && ty >= 99 && ty <= 147) {
                    if (s_mapScroll < ACT_COUNT - 6) { s_mapScroll++; if (s_mapSel < s_mapScroll) s_mapSel = s_mapScroll; Sfx::uiClick(); redraw = true; }
                } else if (tx >= 14 && tx <= 124 && ty >= 164 && ty <= 186) {
                    Controls::applyPreset(cfg, cfg.controlScheme);
                    SkinManager::saveSettings(cfg); Sfx::craftDone(); outChanged = true; redraw = true;
                } else if (tx >= 132 && tx <= 242 && ty >= 164 && ty <= 186) {
                    Sfx::uiClick(); s_optPage = OPT_CONTROLS; s_optSel = 4; redraw = true;
                }
            }
        } else if (s_optPage == OPT_GRAPHICS) {
            if (keysDown & KEY_UP)   { s_optSel = (s_optSel + 5) % 6; redraw = true; }
            if (keysDown & KEY_DOWN) { s_optSel = (s_optSel + 1) % 6; redraw = true; }
            if ((keysDown & KEY_B) || headerBack) { Sfx::uiClick(); s_optPage = OPT_HUB; s_optSel = 1; redraw = true; }
            int act = (keysDown & KEY_A) ? s_optSel : -1;
            if (touchDown && tx >= 14 && tx <= 242) {
                if (ty >= 30 && ty <= 52)        act = 0;
                else if (ty >= 56 && ty <= 78)   act = 1;
                else if (ty >= 82 && ty <= 104)  act = 2;
                else if (ty >= 106 && ty <= 128) act = 3;
                else if (ty >= 130 && ty <= 152) act = 4;
                else if (ty >= 158 && ty <= 184) act = 5;
            }
            if (act == 0) { cfg.viewRadius = (cfg.viewRadius % 4) + 1; SkinManager::saveSettings(cfg); Sfx::uiClick(); s_optSel = 0; outChanged = true; redraw = true; }
            else if (act == 1) { cfg.panoMode = (PanoramaMode)(((int)cfg.panoMode + 1) % 3); if (s_titlePage == TP_OPTIONS) TitlePanorama::load(cfg.panoMode); SkinManager::saveSettings(cfg); Sfx::uiClick(); s_optSel = 1; outChanged = true; redraw = true; }
            else if (act == 2) { cfg.showPrompts = !cfg.showPrompts; SkinManager::saveSettings(cfg); Sfx::uiClick(); s_optSel = 2; outChanged = true; redraw = true; }
            else if (act == 3) { cfg.showMinimap = !cfg.showMinimap; SkinManager::saveSettings(cfg); Sfx::uiClick(); s_optSel = 3; outChanged = true; redraw = true; }
            else if (act == 4) { cfg.showTips = !cfg.showTips; SkinManager::saveSettings(cfg); Sfx::uiClick(); s_optSel = 4; outChanged = true; redraw = true; }
            else if (act == 5) { Sfx::uiClick(); s_optPage = OPT_HUB; s_optSel = 1; redraw = true; }
        } else if (s_optPage == OPT_SOUND) {
            if (keysDown & KEY_UP)   { s_optSel = (s_optSel + 2) % 3; redraw = true; }
            if (keysDown & KEY_DOWN) { s_optSel = (s_optSel + 1) % 3; redraw = true; }
            if ((keysDown & KEY_B) || headerBack) { Sfx::uiClick(); s_optPage = OPT_HUB; s_optSel = 3; redraw = true; }
            int act = (keysDown & KEY_A) ? s_optSel : -1;
            if (touchDown && tx >= 14 && tx <= 242) {
                if (ty >= 34 && ty <= 56)        act = 0;
                else if (ty >= 62 && ty <= 84)   act = 1;
                else if (ty >= 154 && ty <= 178) act = 2;
            }
            if (act == 0) { cfg.musicEnabled = !cfg.musicEnabled; MusicPlayer::setEnabled(cfg.musicEnabled); SkinManager::saveSettings(cfg); Sfx::uiClick(); s_optSel = 0; outChanged = true; redraw = true; }
            else if (act == 1) { cfg.sfxEnabled = !cfg.sfxEnabled; Sfx::setEnabled(cfg.sfxEnabled); SkinManager::saveSettings(cfg); if (cfg.sfxEnabled) Sfx::uiClick(); s_optSel = 1; outChanged = true; redraw = true; }
            else if (act == 2) { Sfx::uiClick(); s_optPage = OPT_HUB; s_optSel = 3; redraw = true; }
        } else {
            if ((keysDown & (KEY_B | KEY_A)) || headerBack || (touchDown && ty >= 154)) {
                Sfx::uiClick(); s_optPage = OPT_HUB; s_optSel = 4; redraw = true;
            }
        }

        if (redraw) drawOptionsScreen(cfg);
        return false;
    }

    void drawTitleScreen(const GameSettings& cfg) {
        TitlePanorama::fillNetherBackdrop(s_subBack, s_netherScroll);

        if (s_titlePage == TP_PRESS_START) {
            // Step 1: Iconic full-bleed Nether cavern + centered pulsing "Press START Button"
            const int pulse = (s_titleAnimTick >> 2) & 15;
            const u32 col = (pulse < 8) ? 0xFFFFFF : 0xC4C8D0;
            Font::drawCentered(s_subBack, "Press START Button", 128, 92, col, 2, true);
        } else if (s_titlePage == TP_MAIN) {
            // Step 2: Authentic New Nintendo 3DS Edition 5-button Main Menu (matches reference!)
            SkinManager::drawFullBody(s_subBack, 44, 30, 4, cfg.skinId);
            Font::drawCentered(s_subBack, SkinManager::name(cfg.skinId), 44, 168, 0xD8DCE4, 1, true);

            drawDsMenuButton(s_subBack, 88, 26,  160, 24, "Play",         0, cfg.skinId, s_titleSel == 0);
            drawDsMenuButton(s_subBack, 88, 54,  160, 24, "Options",      1, cfg.skinId, s_titleSel == 1);
            drawDsMenuButton(s_subBack, 88, 82,  160, 24, "Skins",        2, cfg.skinId, s_titleSel == 2);
            drawDsMenuButton(s_subBack, 88, 110, 160, 24, "Achievements", 3, cfg.skinId, s_titleSel == 3);
            drawDsMenuButton(s_subBack, 88, 138, 160, 24, "Manual",       4, cfg.skinId, s_titleSel == 4);
        } else if (s_titlePage == TP_ACHIEVEMENTS) {
            drawAchievementsPanel(s_subBack, false, false);
        } else if (s_titlePage == TP_MANUAL) {
            LceStyle::drawRaisedBox(s_subBack, 8, 6, 240, 180, 0x282B34, 0x5E6474, 0x16181E);
            Font::drawCentered(s_subBack, "BLOCKGAME DS MANUAL", 128, 13, 0xFFFF55);
            Font::draw(s_subBack, "Stylus: D-Pad Move, Map Look",   16, 28, 0xEAECEE);
            Font::draw(s_subBack, "        A:Jump/Fly  B:Sneak",    16, 39, 0xC8D2E0);
            Font::draw(s_subBack, "ABXY(A): D-Pad Move, ABXY Look", 16, 52, 0xEAECEE);
            Font::draw(s_subBack, "        Touch buttons: Jump/Snk",16, 63, 0xC8D2E0);
            Font::draw(s_subBack, "ABXY(B): Up/Dn Walk, L/R Turn",  16, 76, 0xEAECEE);
            Font::draw(s_subBack, "        X/B:Pitch A:Jump Y:Snk", 16, 87, 0xC8D2E0);
            Font::draw(s_subBack, "R: Mine/Hit   L: Place/Use/Bow", 16, 102, 0x98FF98);
            Font::draw(s_subBack, "2x UP: Sprint  SELECT: FPS/RAM", 16, 114, 0xFFD878);
            Font::draw(s_subBack, "Change scheme in Options/Pause", 16, 128, 0x98D8FF);
            Font::drawCentered(s_subBack, "Blockgame by Kubusiak (CC0)", 128, 146, 0xA8C8FF);
            LceStyle::drawButton(s_subBack, 78, 162, 100, 20, "Back", LceStyle::BTN_FOCUSED);
        } else if (s_titlePage == TP_SKINS) {
            // Built-in CC0 Skins + custom /Blockgame/skins/*.png (scrolling 2x4 grid, up to 12 skins!)
            const int skinCnt = SkinManager::count();
            if (s_skinSel >= skinCnt) s_skinSel = 0;
            SkinManager::drawFullBody(s_subBack, 44, 22, 4, s_skinSel);
            Font::drawCentered(s_subBack, SkinManager::name(s_skinSel), 44, 158, 0xFFFF60, 1, true);
            const char* sub = SkinManager::subtitle(s_skinSel);
            if (sub && sub[0]) {
                Font::drawCentered(s_subBack, sub, 44, 169, 0xB8C4D4, 1, true);
            }
            if (s_skinSel == cfg.skinId) {
                Font::drawCentered(s_subBack, "[Equipped]", 44, (sub && sub[0]) ? 180 : 171, 0x70FF80, 1, true);
            }

            char hdr[32];
            snprintf(hdr, sizeof(hdr), "SKINS (%d/%d)", s_skinSel + 1, skinCnt);
            Font::draw(s_subBack, hdr, 90, 8, 0xFFFF55, 1, true);

            const int pageStart = (s_skinSel / 8) * 8;
            for (int slot = 0; slot < 8; slot++) {
                const int i = pageStart + slot;
                if (i >= skinCnt) break;
                const int col = slot & 1;
                const int row = slot >> 1;
                const int bx = 88 + col * 82;
                const int by = 22 + row * 33;
                const bool focused  = (i == s_skinSel);
                const bool equipped = (i == cfg.skinId);
                LceStyle::drawRaisedBox(s_subBack, bx, by, 78, 29,
                                        equipped ? 0x3A5E3E : (focused ? 0x5A6478 : 0x323640),
                                        focused ? 0xFFF688 : 0x626878,
                                        0x1A1C22,
                                        focused ? 0xFFF278 : 0x101216);
                LceStyle::fillRect(s_subBack, bx + 4, by + 4, bx + 24, by + 24, LceStyle::rgb15(0x101216));
                SkinManager::drawFaceIcon(s_subBack, bx + 5, by + 5, 18, i);
                char shortName[9];
                snprintf(shortName, sizeof(shortName), "%.8s", SkinManager::name(i));
                Font::draw(s_subBack, shortName, bx + 27, by + 11,
                           focused ? 0xFFFF88 : (equipped ? 0xA8FFB0 : 0xEAECEE), 1, true);
            }

            LceStyle::drawButton(s_subBack, 88,  158, 92, 24,
                                 (s_skinSel == cfg.skinId) ? "Equipped" : "Select Skin",
                                 (s_skinSel == cfg.skinId) ? LceStyle::BTN_NORMAL : LceStyle::BTN_GREEN);
            LceStyle::drawButton(s_subBack, 186, 158, 62, 24, "Back", LceStyle::BTN_NORMAL);
        } else if (s_titlePage == TP_SELECT_WORLD) {
            syncVisibleWorlds();
            LceStyle::drawRaisedBox(s_subBack, 8, 6, 240, 162, 0x2E313A, 0x5E6474, 0x1A1C22);
            char hdr[32];
            if (s_savedCount > 0) snprintf(hdr, sizeof(hdr), "SELECT WORLD (%d)", s_savedCount);
            else                  snprintf(hdr, sizeof(hdr), "SELECT WORLD");
            Font::draw(s_subBack, hdr, 16, 12, 0xFFFF55);
            char rHdr[24];
            if (s_savedCount > 0) snprintf(rHdr, sizeof(rHdr), "%d/%d", s_worldListSel + 1, s_savedCount);
            else                  snprintf(rHdr, sizeof(rHdr), "%s", WorldSave::isAvailable() ? "SD OK" : "RAM Only");
            Font::draw(s_subBack, rHdr, 240 - Font::width(rHdr), 12, WorldSave::isAvailable() ? 0x80FF80 : 0xFFB040);

            if (s_savedCount == 0) {
                LceStyle::drawRecessedBox(s_subBack, 16, 26, 224, 102, 0x22252C, 0x141518, 0x525662);
                Font::drawCentered(s_subBack, WorldSave::isAvailable() ? "No saved worlds yet" : "SD / DLDI unavailable", 128, 56, 0xD0D6E0);
                Font::drawCentered(s_subBack, "Tap 'New' to create a world!", 128, 76, 0x98C8FF);
            } else {
                const bool hasScroll = (s_savedCount > 4);
                const int rowW = hasScroll ? 206 : 224;
                for (int row = 0; row < 4; row++) {
                    const int idx = s_worldListScroll + row;
                    const int ry = 26 + row * 26;
                    if (idx < s_savedCount) {
                        const WorldSlotMeta& m = s_visWorlds[row];
                        const bool sel = (idx == s_worldListSel);
                        LceStyle::drawRaisedBox(s_subBack, 16, ry, rowW, 23,
                                                sel ? 0x5A6A98 : 0x3D414C,
                                                sel ? 0xFFF6A8 : 0x626776,
                                                sel ? 0x2E3858 : 0x20222A);
                        Font::draw(s_subBack, m.name, 22, ry + 7, sel ? 0xFFFF88 : 0xFFFFFF);
                        char tag[24];
                        const char* sz = (m.worldType == WT_SUPERFLAT) ? "Flat" :
                                         (m.worldSize == WS_CLASSIC_128 ? "128" : (m.worldSize == WS_MEDIUM_256 ? "256" : "Inf"));
                        snprintf(tag, sizeof(tag), "%s %s", m.creative ? "Crea" : "Surv", sz);
                        Font::draw(s_subBack, tag, 16 + rowW - 6 - Font::width(tag), ry + 7, 0xC8D2E0);
                    } else {
                        LceStyle::drawRecessedBox(s_subBack, 16, ry, rowW, 23, 0x252830, 0x181A20, 0x3E424D);
                    }
                }
                if (hasScroll) {
                    // Touch Up / Down scroll arrows + proportional scrollbar thumb for unlimited worlds!
                    LceStyle::drawButton(s_subBack, 226, 26, 16, 16, "^", s_worldListScroll > 0 ? LceStyle::BTN_NORMAL : LceStyle::BTN_DISABLED);
                    LceStyle::drawButton(s_subBack, 226, 111, 16, 16, "v", (s_worldListScroll + 4 < s_savedCount) ? LceStyle::BTN_NORMAL : LceStyle::BTN_DISABLED);
                    LceStyle::drawRecessedBox(s_subBack, 228, 44, 12, 65, 0x1A1C22, 0x101216, 0x464B58);
                    const int maxScr = s_savedCount - 4;
                    const int trackH = 61;
                    int thumbH = (trackH * 4) / s_savedCount;
                    if (thumbH < 10) thumbH = 10;
                    const int thumbY = 46 + (maxScr > 0 ? ((trackH - thumbH) * s_worldListScroll) / maxScr : 0);
                    LceStyle::fillRect(s_subBack, 230, thumbY, 238, thumbY + thumbH, LceStyle::rgb15(0x88A0D0));
                }
            }

            const bool hasSel = (s_savedCount > 0);
            LceStyle::drawButton(s_subBack, 16,  136, 70, 24, "Load",  hasSel ? LceStyle::BTN_GREEN : LceStyle::BTN_DISABLED);
            LceStyle::drawButton(s_subBack, 90,  136, 56, 24, "New",   LceStyle::BTN_FOCUSED);
            LceStyle::drawButton(s_subBack, 150, 136, 46, 24, s_confirmDelete ? "Sure?" : "Del",
                                 hasSel ? LceStyle::BTN_DANGER : LceStyle::BTN_DISABLED);
            LceStyle::drawButton(s_subBack, 200, 136, 40, 24, "Back",  LceStyle::BTN_NORMAL);
            Font::drawCentered(s_subBack, s_savedCount > 4 ? "A:Load X:New Y:Del L/R:Page" : "A:Load  X:New  Y:Del  B:Back", 128, 174, 0xD0D6E0);
        } else if (s_titlePage == TP_CREATE) {
            LceStyle::drawRaisedBox(s_subBack, 10, 6, 236, 164, 0x2E313A, 0x5E6474, 0x1A1C22);
            Font::drawCentered(s_subBack, "CREATE NEW WORLD", 128, 14, 0xFFFF55);
            char b0[36], b1[36], b2[36], b3[36];
            snprintf(b0, sizeof(b0), "Mode: %s", cfg.creative ? "Creative" : "Survival");
            snprintf(b1, sizeof(b1), "Size: %s", worldSizeLabel(cfg.worldSize));
            snprintf(b2, sizeof(b2), "Type: %s", cfg.worldType == WT_SUPERFLAT ? "Superflat" : "Default");
            snprintf(b3, sizeof(b3), "Bonus Chest: %s", cfg.bonusChest ? "ON" : "OFF");

            LceStyle::drawButton(s_subBack, 24, 30,  208, 22, b0, s_titleSel == 0 ? LceStyle::BTN_FOCUSED : LceStyle::BTN_NORMAL);
            LceStyle::drawButton(s_subBack, 24, 56,  208, 22, b1, s_titleSel == 1 ? LceStyle::BTN_FOCUSED : LceStyle::BTN_NORMAL);
            LceStyle::drawButton(s_subBack, 24, 82,  208, 22, b2, s_titleSel == 2 ? LceStyle::BTN_FOCUSED : LceStyle::BTN_NORMAL);
            LceStyle::drawButton(s_subBack, 24, 108, 208, 22, b3, s_titleSel == 3 ? LceStyle::BTN_FOCUSED : LceStyle::BTN_NORMAL);
            LceStyle::drawButton(s_subBack, 24, 138, 132, 24, "Create & Play", s_titleSel == 4 ? LceStyle::BTN_FOCUSED : LceStyle::BTN_GREEN);
            LceStyle::drawButton(s_subBack, 164, 138, 68, 24, "Back", s_titleSel == 5 ? LceStyle::BTN_FOCUSED : LceStyle::BTN_NORMAL);
            Font::drawCentered(s_subBack, "A: Change   B: Back", 128, 176, 0xD0D6E0);
        } else {
            drawOptionsScreen(cfg);
            return;
        }
        presentSub(false);
    }

    // Draws a 24x24 built-in CC0 icon + stack count + authentic green->yellow->red durability bar!
    void drawSlotItem(u16* fb, int sx, int sy, const ItemStack& st) {
        if (st.empty()) return;
        Atlas::drawItemIcon(fb, sx, sy, 24, st.id);
        LceStyle::drawItemCount(fb, sx, sy, st.count);
        const uint16_t maxD = Blocks::maxDurability(st.id);
        const uint16_t used = st.durabilityUsed();
        if (maxD > 0 && used > 0) {
            const uint32_t rem = (used < maxD) ? (uint32_t)(maxD - used) : 0u;
            int barW = (int)((rem * 20u + maxD - 1u) / (uint32_t)maxD);
            if (barW < 1 && rem > 0) barW = 1;
            if (barW > 20) barW = 20;
            u32 col = 0x3CE840;   // bright BlockCraftDS green
            if (rem * 4u < maxD)      col = 0xF03830;   // critical red
            else if (rem * 2u < maxD) col = 0xF4D030;   // worn yellow
            LceStyle::fillRect(fb, sx + 2, sy + 20, sx + 22, sy + 23, LceStyle::rgb15(0x101214));
            if (barW > 0) {
                LceStyle::fillRect(fb, sx + 2, sy + 20, sx + 2 + barW, sy + 22, LceStyle::rgb15(col));
            }
        }
    }

    // --- Shared Bottom Hotbar (anchored at y = 158..191 across Map & Inv!) ---
    void drawAnchoredHotbar(u16* fb, const Inventory& inv, bool drawStaticGold, int selectedSlot) {
        LceStyle::drawRaisedBox(fb, 1, 159, 254, 32, 0x8B8B8B, 0xD0D0D0, 0x4A4A4A, 0x181818);
        for (int i = 0; i < Inventory::HOTBAR_SIZE; i++) {
            const int sx = 4 + i * 28;
            LceStyle::drawRecessedBox(fb, sx - 1, 161, 26, 26, 0x5E5E5E, 0x373737, 0xC6C6C6);
            drawSlotItem(fb, sx, 162, inv.slot(i));
        }
        if (drawStaticGold && selectedSlot >= 0 && selectedSlot < Inventory::HOTBAR_SIZE) {
            LceStyle::drawSelectionBorder(fb, 4 + selectedSlot * 28, 162, 0xFFF6A8, 0xF8C830);
        }
    }

    // (Hotbar tooltip replaced by New 3DS live coordinate banner on TAB_MAP)

    // --- TAB 0: Authentic New Nintendo 3DS Edition Bottom Screen ---
    // Top: 9-Slot Hotbar (y=2..32) | Middle: Dark Coordinate Banner (y=36..54)
    // Lower Left: Torn Parchment Live Minimap | Lower Right: 3 Big Icon Buttons (Chest / Craft / Pause)
    void drawTopHotbar3ds(u16* fb, const Inventory& inv) {
        LceStyle::fillRect(fb, 0, 0, 256, 35, LceStyle::rgb15(0x8C8E92));
        LceStyle::fillRect(fb, 0, 34, 256, 35, LceStyle::rgb15(0x525458));
        for (int i = 0; i < Inventory::HOTBAR_SIZE; i++) {
            const int sx = 4 + i * 28;
            LceStyle::drawRecessedBox(fb, sx - 1, 3, 26, 26, 0x808286, 0x4C4E52, 0xC6C8CC);
            drawSlotItem(fb, sx, 4, inv.slot(i));
        }
    }

    void drawCoordBanner(u16* fb, const Player& player) {
        LceStyle::fillRect(fb, 0, 36, 256, 54, LceStyle::rgb15(0x282A2E));
        char coord[40];
        snprintf(coord, sizeof(coord), "X: %d, Y: %d, Z: %d",
                 fx::floorToInt(player.x), fx::floorToInt(player.y), fx::floorToInt(player.z));
        Font::drawCentered(fb, coord, 128, 42, 0xF4F6FA, 1, true);
        s_lastMapCY = fx::floorToInt(player.y);
    }

    void drawParchmentFrame(u16* fb) {
        const u16 pBase = LceStyle::rgb15(0xD4BF90);
        const u16 pMid  = LceStyle::rgb15(0xBEA676);
        const u16 pDark = LceStyle::rgb15(0x9C865A);
        LceStyle::fillRect(fb, 14, 62, 142, 184, pBase);
        LceStyle::fillRect(fb, 15, 63, 141, 183, pMid);
        LceStyle::fillRect(fb, 18, 66, 138, 180, pBase);
        static const uint8_t NOTCH[16] = { 0,2,1,0,2,0,1,2,0,1,2,0,1,0,2,1 };
        const u16 bg = LceStyle::rgb15(0x8A8A8E);
        for (int i = 0; i < 16; i++) {
            const int x = 14 + i * 8;
            const int n = NOTCH[i];
            if (n > 0) {
                LceStyle::fillRect(fb, x, 62, x + 4, 62 + n, bg);
                LceStyle::fillRect(fb, x + 2, 184 - n, x + 6, 184, bg);
            }
            const int y = 62 + (i * 122) / 16;
            if (n > 0) {
                LceStyle::fillRect(fb, 14, y, 14 + n, y + 4, bg);
                LceStyle::fillRect(fb, 142 - n, y + 2, 142, y + 6, bg);
            }
        }
        LceStyle::fillRect(fb, 19, 67, 137, 179, pDark);
    }

    void drawMinimapCanvas(u16* fb, const World& world, const Player& player, bool enabled) {
        // Inner parchment map canvas: x = 20..135 (58 cells * 2px = 116 px), y = 68..177 (55 cells * 2px = 110 px)
        const u16 parch = LceStyle::rgb15(0xC8B484);
        if (!enabled) {
            LceStyle::fillRect(fb, 20, 68, 136, 178, parch);
            Font::drawCentered(fb, "Drag to Look", 78, 118, 0x4A3E28, 1, false);
            return;
        }
        const int pgx = fx::floorToInt(player.x);
        const int pgz = fx::floorToInt(player.z);
        const int startGX = pgx - 29;
        const int startGZ = pgz - 27;
        for (int cz = 0; cz < 55; cz++) {
            const int gz = startGZ + cz;
            const int chunkZ = gz >> 3;
            const int lz = gz & 7;
            u16* row0 = fb + (68 + cz * 2) * 256 + 20;
            u16* row1 = row0 + 256;

            int cachedCX = 0x7FFFFFFF;
            const Chunk* c = nullptr;
            for (int cx = 0; cx < 58; cx++) {
                const int gx = startGX + cx;
                const int chunkX = gx >> 3;
                if (chunkX != cachedCX) {
                    cachedCX = chunkX;
                    c = world.findChunk(chunkX, chunkZ);
                    if (c && !c->generated()) c = nullptr;
                }
                u16 col = parch;
                if (c) {
                    const int lx = gx & 7;
                    int top = c->columnTop(lx, lz);
                    if (world.dimension() == 1) {
                        top = 44;
                        while (top > 1 && c->getBlock(lx, top, lz) != BLK_AIR) top--;
                        while (top > 1 && c->getBlock(lx, top, lz) == BLK_AIR) top--;
                    }
                    const uint8_t id = c->getBlock(lx, top, lz);
                    u16 base = Blocks::info(id).mapColor;
                    const int northTop = (world.dimension() == 0 && lz > 0) ? c->columnTop(lx, lz - 1) : top;
                    int r = base & 31, g = (base >> 5) & 31, b = (base >> 10) & 31;
                    if (top > northTop) {
                        r = fx::minVal(31, r + 3); g = fx::minVal(31, g + 3); b = fx::minVal(31, b + 3);
                    } else if (top < northTop) {
                        r = fx::maxVal(0, r - 3);  g = fx::maxVal(0, g - 3);  b = fx::maxVal(0, b - 3);
                    }
                    col = (u16)(0x8000 | r | (g << 5) | (b << 10));
                }
                row0[cx * 2] = col; row0[cx * 2 + 1] = col;
                row1[cx * 2] = col; row1[cx * 2 + 1] = col;
            }
        }
        s_lastMapCX = pgx;
        s_lastMapCZ = pgz;
        s_mapDirty = false;
    }

    void drawMapTab(const World& world, const Player& player, const Inventory& inv, int selectedSlot, const GameSettings& cfg) {
        LceStyle::fillRect(s_subBack, 0, 0, 256, 192, LceStyle::rgb15(0x8A8A8E));
        drawTopHotbar3ds(s_subBack, inv);
        drawCoordBanner(s_subBack, player);
        drawParchmentFrame(s_subBack);
        drawMinimapCanvas(s_subBack, world, player, cfg.showMinimap);

        if (Controls::usesTouchControls(cfg)) {
            // Compact right-hand buttons + dedicated Touch JUMP & SNEAK buttons when Jump/Sneak unbound!
            LceStyle::drawRaisedBox(s_subBack, 152, 60, 94, 26, 0xC6C8CC, 0xECEEF0, 0x7A7E84, 0x16181C);
            LceStyle::fillRect(s_subBack, 188, 62, 210, 84, LceStyle::rgb15(0x14161A));
            Atlas::drawTileIcon(s_subBack, 189, 63, 20, Atlas::T_CHEST_FRONT);

            LceStyle::drawRaisedBox(s_subBack, 152, 90, 94, 26, 0xC6C8CC, 0xECEEF0, 0x7A7E84, 0x16181C);
            LceStyle::fillRect(s_subBack, 188, 92, 210, 114, LceStyle::rgb15(0x14161A));
            Atlas::drawTileIcon(s_subBack, 189, 93, 20, Atlas::T_CRAFT_TOP);

            LceStyle::drawRaisedBox(s_subBack, 152, 120, 94, 26, 0xC6C8CC, 0xECEEF0, 0x7A7E84, 0x16181C);
            LceStyle::fillRect(s_subBack, 192, 125, 197, 141, LceStyle::rgb15(0x7C7E84));
            LceStyle::fillRect(s_subBack, 201, 125, 206, 141, LceStyle::rgb15(0x7C7E84));

            LceStyle::drawButton(s_subBack, 152, 152, 45, 30, "JMP", LceStyle::BTN_GREEN);
            LceStyle::drawButton(s_subBack, 201, 152, 45, 30, "SNK",
                                 player.sneaking ? LceStyle::BTN_FOCUSED : LceStyle::BTN_NORMAL);
        } else {
            // 3 Big New Nintendo 3DS Edition Icon Buttons on the right (Chest / Craft / Pause ||)
            LceStyle::drawRaisedBox(s_subBack, 152, 60, 94, 36, 0xC6C8CC, 0xECEEF0, 0x7A7E84, 0x16181C);
            LceStyle::fillRect(s_subBack, 186, 65, 212, 91, LceStyle::rgb15(0x14161A));
            Atlas::drawTileIcon(s_subBack, 187, 66, 24, Atlas::T_CHEST_FRONT);

            LceStyle::drawRaisedBox(s_subBack, 152, 102, 94, 36, 0xC6C8CC, 0xECEEF0, 0x7A7E84, 0x16181C);
            LceStyle::fillRect(s_subBack, 186, 107, 212, 133, LceStyle::rgb15(0x14161A));
            Atlas::drawTileIcon(s_subBack, 187, 108, 24, Atlas::T_CRAFT_TOP);

            LceStyle::drawRaisedBox(s_subBack, 152, 144, 94, 36, 0xC6C8CC, 0xECEEF0, 0x7A7E84, 0x16181C);
            LceStyle::fillRect(s_subBack, 191, 152, 197, 172, LceStyle::rgb15(0x7C7E84));
            LceStyle::fillRect(s_subBack, 201, 152, 207, 172, LceStyle::rgb15(0x7C7E84));
        }

        presentSub(true);
        SubOam::updateGameplay(selectedSlot, player.yawBrads, cfg.showMinimap, player.sneaking);
        s_invDirty = false;
    }

    // --- Creative Mode 5-Category Catalog (up to 27 items per tab) ---
    const uint8_t CREA_BLOCKS[] = {
        BLK_GRASS, BLK_DIRT, BLK_STONE, BLK_COBBLE, BLK_STONE_BRICKS, BLK_MOSSY_BRICKS, BLK_CRACKED_BRICKS,
        BLK_PLANKS, BLK_LOG, BLK_LEAVES, BLK_SAND, BLK_SANDSTONE, BLK_BRICKS, BLK_GLASS, BLK_SNOW, BLK_CLAY,
        BLK_OBSIDIAN, BLK_NETHERRACK, BLK_GLOWSTONE, BLK_WOOL, BLK_COAL_ORE, BLK_IRON_ORE, BLK_GOLD_ORE,
        BLK_DIAMOND_ORE, BLK_SPONGE, BLK_MELON, BLK_BEDROCK, 0
    };
    const uint8_t CREA_DECOR[] = {
        BLK_CRAFTING_TABLE, BLK_FURNACE, BLK_CHEST, BLK_TORCH, BLK_BOOKSHELF, BLK_LADDER, BLK_VINES,
        BLK_COBWEB, BLK_FENCE, BLK_FENCE_GATE, BLK_GLASS_PANE, BLK_IRON_BARS, BLK_DOOR, BLK_BED, BLK_RAIL,
        BLK_WATER, BLK_LAVA, BLK_TNT, BLK_MUSHROOM_RED, BLK_MUSHROOM_BROWN, BLK_MUSHROOM_STEM,
        BLK_TALL_GRASS, BLK_FLOWER_YELLOW, BLK_FLOWER_RED, 0
    };
    const uint8_t CREA_TOOLS[] = {
        ITM_WOOD_PICKAXE, ITM_STONE_PICKAXE, ITM_IRON_PICKAXE, ITM_DIAMOND_PICKAXE,
        ITM_WOOD_AXE, ITM_STONE_AXE, ITM_IRON_AXE, ITM_DIAMOND_AXE,
        ITM_WOOD_SHOVEL, ITM_STONE_SHOVEL, ITM_IRON_SHOVEL, ITM_DIAMOND_SHOVEL,
        ITM_WOOD_SWORD, ITM_STONE_SWORD, ITM_IRON_SWORD, ITM_DIAMOND_SWORD,
        ITM_WOOD_HOE, ITM_IRON_HOE, ITM_SHEARS, ITM_BOW, ITM_ARROW, ITM_FLINT_STEEL, 0
    };
    const uint8_t CREA_ARMOR[] = {
        ITM_HELM_CHAIN, ITM_CHEST_CHAIN, ITM_LEGS_CHAIN, ITM_BOOTS_CHAIN,
        ITM_HELM_IRON, ITM_CHEST_IRON, ITM_LEGS_IRON, ITM_BOOTS_IRON,
        ITM_HELM_DIAMOND, ITM_CHEST_DIAMOND, ITM_LEGS_DIAMOND, ITM_BOOTS_DIAMOND, 0
    };
    const uint8_t CREA_MISC[] = {
        ITM_STICK, ITM_COAL, ITM_IRON_INGOT, ITM_GOLD_INGOT, ITM_DIAMOND, ITM_REDSTONE, ITM_VOID_PEARL,
        ITM_BUCKET, ITM_WATER_BUCKET, ITM_LAVA_BUCKET, ITM_MINECART,
        ITM_WHEAT, ITM_BREAD, ITM_APPLE, ITM_MELON_SLICE, ITM_PORK_RAW, ITM_PORK_COOKED,
        ITM_BEEF_RAW, ITM_STEAK, ITM_CHICKEN_RAW, ITM_CHICKEN_COOKED, ITM_ROTTEN_FLESH, ITM_BONE, 0
    };

    const uint8_t* creativeCatalog(int cat, int& outCount) {
        const uint8_t* arr = CREA_BLOCKS;
        if (cat == 1)      arr = CREA_DECOR;
        else if (cat == 2) arr = CREA_TOOLS;
        else if (cat == 3) arr = CREA_ARMOR;
        else if (cat == 4) arr = CREA_MISC;
        int n = 0;
        while (arr[n] != 0) n++;
        outCount = n;
        return arr;
    }

    void formatItemLabel(char* out, size_t outSize, uint8_t id) {
        if (id == BLK_AIR) { out[0] = '\0'; return; }
        const int fh = Blocks::foodHunger(id);
        if (fh > 0) {
            snprintf(out, outSize, "%s (+%d Food)", Blocks::info(id).name, fh);
        } else {
            snprintf(out, outSize, "%s", Blocks::info(id).name);
        }
    }

    // --- TAB 1: Unified Inventory (or Creative Catalog in Creative Mode) ---
    void drawInvTab(const Player& player, const Inventory& inv, int selectedSlot) {
        LceStyle::drawTopNavTabs(s_subBack, TAB_INV);

        if (player.creative) {
            static const char* const CAT_NAMES[5] = { "Blocks", "Decor", "Tools", "Armor", "Items" };
            for (int c = 0; c < 5; c++) {
                const bool act = (c == s_creativeCat);
                LceStyle::drawRaisedBox(s_subBack, 3 + c * 50, 26, 48, 18,
                                        act ? 0x5A6A98 : 0x3D414C,
                                        act ? 0xFFF6A8 : 0x626776,
                                        act ? 0x2E3858 : 0x20222A);
                Font::drawCentered(s_subBack, CAT_NAMES[c], 27 + c * 50, 31, act ? 0xFFFF88 : 0xE0E4EC);
            }

            int cnt = 0;
            const uint8_t* cat = creativeCatalog(s_creativeCat, cnt);
            for (int i = 0; i < 27; i++) {
                const int sx = 4 + (i % 9) * 28;
                const int sy = 48 + (i / 9) * 28;
                LceStyle::drawRecessedBox(s_subBack, sx - 1, sy - 1, 26, 26,
                                          i < cnt ? 0x565A64 : 0x31343B, 0x26282E, i < cnt ? 0x9CA0AE : 0x4E525C);
                if (i < cnt) {
                    Atlas::drawItemIcon(s_subBack, sx, sy, 24, cat[i]);
                }
            }

            char tip[32];
            const ItemStack& heldSt = inv.slot(selectedSlot);
            if (!heldSt.empty()) {
                formatItemLabel(tip, sizeof(tip), heldSt.id);
                Font::draw(s_subBack, tip, 6, 138, 0xFFFF88);
            } else {
                Font::draw(s_subBack, "Tap item -> Hotbar", 6, 138, 0xC8D2E0);
            }
            LceStyle::drawButton(s_subBack, 184, 134, 68, 20, "Clear Bar", LceStyle::BTN_DANGER);
            drawAnchoredHotbar(s_subBack, inv, true, selectedSlot);
            presentSub(false);
            s_invDirty = false;
            return;
        }

        // Survival: 27 Bag slots (3 rows x 9, y = 28..111)
        for (int i = Inventory::HOTBAR_SIZE; i < Inventory::MAIN_SIZE; i++) {
            const int idx = i - Inventory::HOTBAR_SIZE;
            const int sx = 4 + (idx % 9) * 28;
            const int sy = 28 + (idx / 9) * 28;
            LceStyle::drawRecessedBox(s_subBack, sx - 1, sy - 1, 26, 26, 0x565A64, 0x26282E, 0x9CA0AE);
            drawSlotItem(s_subBack, sx, sy, inv.slot(i));
        }

        // 4 Armor slots (y = 119)
        static const char* const ATAG[4] = { "H", "C", "L", "B" };
        for (int a = 0; a < 4; a++) {
            const int sx = 4 + a * 28;
            LceStyle::drawRecessedBox(s_subBack, sx - 1, 118, 26, 26, 0x4C5262, 0x222530, 0x8E96AA);
            const ItemStack& st = inv.slot(Inventory::ARMOR_BASE + a);
            if (st.empty()) {
                Font::drawCentered(s_subBack, ATAG[a], sx + 12, 127, 0x7A7E8A);
            } else {
                drawSlotItem(s_subBack, sx, 119, st);
            }
        }

        const bool hasSel = s_invSelected >= 0 && !inv.slot(s_invSelected).empty();
        LceStyle::drawButton(s_subBack, 120, 119, 56, 24, "Drop", hasSel ? LceStyle::BTN_DANGER : LceStyle::BTN_DISABLED);
        LceStyle::drawRecessedBox(s_subBack, 180, 119, 72, 24, 0x262930, 0x141518, 0x585C66);
        Font::drawCentered(s_subBack, "L:1 R:1/2", 216, 122, 0xD0D6E0);
        Font::drawCentered(s_subBack, "X:Equip",   216, 132, 0xA8E0A8);

        const uint8_t infoId = hasSel ? inv.slot(s_invSelected).id : inv.slot(selectedSlot).id;
        if (infoId != BLK_AIR) {
            char infoBuf[40];
            formatItemLabel(infoBuf, sizeof(infoBuf), infoId);
            Font::draw(s_subBack, infoBuf, 6, 149, hasSel ? 0xFFFF88 : 0xD0D8E4);
        } else {
            Font::draw(s_subBack, "Hotbar", 6, 149, 0xC0C6D2);
        }
        drawAnchoredHotbar(s_subBack, inv, true, selectedSlot);

        // Highlight swap-selected slot in bright cyan-white
        if (s_invSelected >= 0 && s_invSelected < Inventory::TOTAL_SLOTS) {
            int sx = 0, sy = 0;
            if (s_invSelected < 9) { sx = 4 + s_invSelected * 28; sy = 162; }
            else if (s_invSelected < 36) { sx = 4 + ((s_invSelected - 9) % 9) * 28; sy = 28 + ((s_invSelected - 9) / 9) * 28; }
            else { sx = 4 + (s_invSelected - 36) * 28; sy = 119; }
            LceStyle::drawSelectionBorder(s_subBack, sx, sy, 0xFFFFFF, 0x80E8FF);
        }

        presentSub(false);
        s_invDirty = false;
    }

    // --- TAB 2: Official 7-Tab LCE Console Crafting ---
    int gatherGroupRecipes(int group, int* outList, int maxOut) {
        int n = 0;
        for (int i = 0; i < Recipes::count() && n < maxOut; i++) {
            if (Recipes::at(i).group == group) outList[n++] = i;
        }
        return n;
    }

    void drawCraftTab(const Inventory& inv) {
        LceStyle::drawTopNavTabs(s_subBack, TAB_CRAFT);

        // 7 LCE Category Tabs (y = 25..45) with L/R indicators
        Font::drawCentered(s_subBack, "L", 6, 32, 0xC8CED8);
        Font::drawCentered(s_subBack, "R", 250, 32, 0xC8CED8);
        for (int g = 0; g < CG_COUNT; g++) {
            const int tx = 12 + g * 33;
            const bool act = (g == s_craftGroup);
            LceStyle::drawRaisedBox(s_subBack, tx, act ? 25 : 26, 33, act ? 21 : 20,
                                    act ? 0xA8AEBC : 0x545864, act ? 0xFFF6A8 : 0x7A7E8C, act ? 0x585C66 : 0x30333A);
            if (g == CG_STRUCTURES)      Atlas::drawItemIcon(s_subBack, tx + 8, act ? 27 : 28, 16, BLK_PLANKS);
            else if (g == CG_MECHANISMS) Atlas::drawItemIcon(s_subBack, tx + 8, act ? 27 : 28, 16, BLK_TNT);
            else                         Atlas::drawTileIcon(s_subBack, tx + 8, act ? 27 : 28, 16, Recipes::groupIconTile(g));
        }

        // Category title & 2x2 / 3x3 mode
        const char* gname = Recipes::groupName(s_craftGroup);
        Font::draw(s_subBack, gname, 8, 49, 0xFFFF55);
        Font::draw(s_subBack, s_usingTable ? "[3x3 Table]" : "[2x2 Hand]",
                   16 + Font::width(gname), 49, s_usingTable ? 0x80FF80 : 0xB8C4D4);

        int list[16];
        const int cnt = gatherGroupRecipes(s_craftGroup, list, 16);
        int selVis = -1;
        for (int i = 0; i < cnt; i++) if (list[i] == s_craftSelRecipe) { selVis = i; break; }
        if (selVis < 0 && cnt > 0) { selVis = 0; s_craftSelRecipe = list[0]; }

        // 2x8 Recipe Grid (y = 60..115)
        for (int s = 0; s < 16; s++) {
            const int sx = 16 + (s % 8) * 28;
            const int sy = 60 + (s / 8) * 28;
            if (s < cnt) {
                const LceRecipe& r = Recipes::at(list[s]);
                const bool needTbl = r.requiresTable && !s_usingTable;
                const bool ok = Recipes::canCraft(inv, list[s], s_usingTable);
                LceStyle::drawRecessedBox(s_subBack, sx - 1, sy - 1, 26, 26,
                                          ok ? 0x6E8270 : (needTbl ? 0x383E52 : 0x45474E),
                                          0x202226, ok ? 0xC6D8C6 : 0x787C86);
                Atlas::drawItemIcon(s_subBack, sx, sy, 24, r.resultId);
                LceStyle::drawItemCount(s_subBack, sx, sy, r.resultCount);
                const u16 pip = ok ? LceStyle::rgb15(0x58F060) : (needTbl ? LceStyle::rgb15(0xF8B830) : LceStyle::rgb15(0xD84848));
                LceStyle::fillRect(s_subBack, sx + 20, sy + 1, sx + 23, sy + 4, pip);
            } else {
                LceStyle::drawRecessedBox(s_subBack, sx - 1, sy - 1, 26, 26, 0x31343B, 0x202226, 0x4E525C);
            }
        }
        if (selVis >= 0) {
            LceStyle::drawSelectionBorder(s_subBack, 16 + (selVis % 8) * 28, 60 + (selVis / 8) * 28, 0xFFF6A8, 0xF8C830);
        }

        // LCE Detail & 1-Click Craft Panel (y = 118..189)
        LceStyle::drawRecessedBox(s_subBack, 4, 118, 248, 72, 0x262930, 0x141518, 0x626674);
        if (s_craftSelRecipe >= 0 && s_craftSelRecipe < Recipes::count()) {
            const LceRecipe& r = Recipes::at(s_craftSelRecipe);
            const bool needTbl = r.requiresTable && !s_usingTable;
            const bool ok = Recipes::canCraft(inv, s_craftSelRecipe, s_usingTable);

            char title[40];
            if (r.resultCount > 1) snprintf(title, sizeof(title), "%s x%d", Blocks::info(r.resultId).name, r.resultCount);
            else snprintf(title, sizeof(title), "%s", Blocks::info(r.resultId).name);
            Font::draw(s_subBack, title, 10, 122, 0xFFFFFF);

            const char* st = ok ? "Ready" : (needTbl ? "Need Table" : "Missing");
            Font::draw(s_subBack, st, 246 - Font::width(st), 122, ok ? 0x80FF80 : (needTbl ? 0xFFD050 : 0xFF6868));
            LceStyle::fillRect(s_subBack, 10, 132, 246, 133, LceStyle::rgb15(0x444854));

            int col = 0;
            for (int k = 0; k < 3; k++) {
                if (r.ing[k].itemId == 0 || r.ing[k].count == 0) continue;
                const int have = inv.countItem(r.ing[k].itemId);
                const int need = r.ing[k].count;
                const bool enough = have >= need;
                const int ix = 12 + col * 48;
                LceStyle::drawRecessedBox(s_subBack, ix - 1, 136, 26, 26, enough ? 0x4E5C50 : 0x5C3A3C);
                Atlas::drawItemIcon(s_subBack, ix, 137, 24, r.ing[k].itemId);
                char q[16];
                snprintf(q, sizeof(q), "%d/%d", have > 99 ? 99 : have, need);
                Font::drawCentered(s_subBack, q, ix + 12, 166, enough ? 0x80FF80 : 0xFF6868);
                col++;
            }

            LceStyle::drawButton(s_subBack, 176, 138, 70, 26, "CRAFT", ok ? LceStyle::BTN_GREEN : LceStyle::BTN_DISABLED);
            Font::drawCentered(s_subBack, "A:Craft B:Exit", 206, 172, 0xA8B0BC);
        }

        presentSub(false);
        s_invDirty = false;
    }

    // --- TAB 3: LCE Pause & Settings Menu (with full handheld-style Options, Debug & Achievements!) ---
    void drawMenuTab(const Player& player, const GameSettings& cfg) {
        (void)player;
        (void)cfg;
        LceStyle::drawTopNavTabs(s_subBack, TAB_MENU);

        const char* saveLabel = s_saveBanner[0] ? s_saveBanner : "Save Game";

        LceStyle::drawButton(s_subBack, 28,  30,  200, 24, "Resume Game", s_pauseSel == 0 ? LceStyle::BTN_FOCUSED : LceStyle::BTN_GREEN);
        LceStyle::drawButton(s_subBack, 28,  58,  200, 24, saveLabel,     s_pauseSel == 1 ? LceStyle::BTN_FOCUSED : (s_saveBanner[0] ? LceStyle::BTN_GREEN : LceStyle::BTN_NORMAL));
        LceStyle::drawButton(s_subBack, 28,  86,  200, 24, "Options",     s_pauseSel == 2 ? LceStyle::BTN_FOCUSED : LceStyle::BTN_NORMAL);
        LceStyle::drawButton(s_subBack, 28,  114, 96,  24, "Debug",       s_pauseSel == 3 ? LceStyle::BTN_FOCUSED : LceStyle::BTN_NORMAL);
        LceStyle::drawButton(s_subBack, 132, 114, 96,  24, "Achieve.",    LceStyle::BTN_NORMAL);
        LceStyle::drawButton(s_subBack, 28,  146, 116, 26, "Save & Exit", s_pauseSel == 4 ? LceStyle::BTN_FOCUSED : LceStyle::BTN_GREEN);
        LceStyle::drawButton(s_subBack, 150, 146, 78,  26, s_confirmNoSaveExit ? "Sure?" : "Exit",
                             s_pauseSel == 5 ? LceStyle::BTN_FOCUSED : LceStyle::BTN_DANGER);

        presentSub(false);
        s_invDirty = false;
    }

    void onRecipeCraftedAchievement(uint8_t resultId) {
        if (resultId == BLK_CRAFTING_TABLE) Achievements::unlock(ACH_BENCHMARKING);
        else if (resultId == ITM_WOOD_PICKAXE) {
            Achievements::unlock(ACH_TIME_TO_MINE);
            Achievements::notifyToolCrafted(1);
        } else if (resultId == ITM_STONE_PICKAXE || resultId == ITM_IRON_PICKAXE || resultId == ITM_DIAMOND_PICKAXE) {
            Achievements::unlock(ACH_GETTING_UPGRADE);
            Achievements::notifyToolCrafted(1);
        } else if (resultId == BLK_FURNACE) {
            Achievements::unlock(ACH_HOT_TOPIC);
        } else if (resultId == ITM_BREAD) {
            Achievements::unlock(ACH_BAKE_BREAD);
        } else if (resultId == ITM_WOOD_SWORD) {
            Achievements::unlock(ACH_TIME_TO_STRIKE);
            Achievements::notifyToolCrafted(2);
        } else if (resultId == ITM_STONE_SWORD || resultId == ITM_IRON_SWORD || resultId == ITM_DIAMOND_SWORD) {
            Achievements::notifyToolCrafted(2);
        } else if (Blocks::itemToolKind(resultId) == TOOL_SHOVEL) {
            Achievements::notifyToolCrafted(4);
        } else if (Blocks::itemToolKind(resultId) == TOOL_AXE) {
            Achievements::notifyToolCrafted(8);
        } else if (Blocks::itemToolKind(resultId) == TOOL_HOE) {
            Achievements::notifyToolCrafted(16);
        }
    }

    // --- TAB 4: LCE Chest Panel (18 chest slots + anchored 9-slot hotbar) ---
    void drawChestTab(const Inventory& inv, int selectedSlot) {
        LceStyle::drawTopNavTabs(s_subBack, TAB_INV);
        LceStyle::drawRaisedBox(s_subBack, 2, 26, 252, 128, 0x363A44, 0x6A7080, 0x1E2028);
        Font::draw(s_subBack, "CHEST", 8, 32, 0xFFFF55);
        Font::draw(s_subBack, "X:TakeAll   B:Close", 122, 32, 0xC8CED8);

        if (s_activeChest) {
            for (int i = 0; i < ChestEntity::SLOTS; i++) {
                const int sx = 4 + (i % 9) * 28;
                const int sy = 48 + (i / 9) * 32;
                LceStyle::drawRecessedBox(s_subBack, sx - 1, sy - 1, 26, 26, 0x565A64, 0x24262C, 0x9CA0AE);
                drawSlotItem(s_subBack, sx, sy, s_activeChest->items[i]);
            }
        }
        Font::draw(s_subBack, "Hotbar (tap to deposit)", 8, 142, 0xB8C4D4);
        drawAnchoredHotbar(s_subBack, inv, true, selectedSlot);
        presentSub(false);
        s_invDirty = false;
    }

    // --- TAB 5: LCE Working Furnace Panel (Input / Fuel / Fire + Arrow / Output + Hotbar) ---
    void drawFurnaceTab(const Inventory& inv, int selectedSlot) {
        LceStyle::drawTopNavTabs(s_subBack, TAB_CRAFT);
        LceStyle::drawRaisedBox(s_subBack, 2, 26, 252, 128, 0x363A44, 0x6A7080, 0x1E2028);
        Font::draw(s_subBack, "FURNACE", 8, 32, 0xFFFF55);
        Font::draw(s_subBack, "X:QuickMove  B:Close", 118, 32, 0xC8CED8);

        if (s_activeFurnace) {
            // Input slot (x=60, y=50)
            Font::drawCentered(s_subBack, "In", 72, 40, 0xD0D6E0);
            LceStyle::drawRecessedBox(s_subBack, 59, 49, 26, 26, 0x565A64, 0x24262C, 0x9CA0AE);
            if (!s_activeFurnace->input.empty()) {
                Atlas::drawItemIcon(s_subBack, 60, 50, 24, s_activeFurnace->input.id);
                LceStyle::drawItemCount(s_subBack, 60, 50, s_activeFurnace->input.count);
            }

            // Burn gauge bar (x=60, y=80..88)
            LceStyle::fillRect(s_subBack, 59, 80, 85, 88, LceStyle::rgb15(0x1C1E24));
            if (s_activeFurnace->burnTime > 0 && s_activeFurnace->burnMax > 0) {
                const int bw = (int)((uint32_t)s_activeFurnace->burnTime * 24u / (uint32_t)s_activeFurnace->burnMax);
                LceStyle::fillRect(s_subBack, 60, 81, 60 + bw, 87, LceStyle::rgb15(0xFF8820));
            }

            // Fuel slot (x=60, y=94)
            LceStyle::drawRecessedBox(s_subBack, 59, 93, 26, 26, 0x565A64, 0x24262C, 0x9CA0AE);
            if (!s_activeFurnace->fuel.empty()) {
                Atlas::drawItemIcon(s_subBack, 60, 94, 24, s_activeFurnace->fuel.id);
                LceStyle::drawItemCount(s_subBack, 60, 94, s_activeFurnace->fuel.count);
            }
            Font::drawCentered(s_subBack, "Fuel", 72, 122, 0xD0D6E0);

            // Progress arrow bar (x=102..154, y=72..84)
            LceStyle::fillRect(s_subBack, 102, 72, 154, 84, LceStyle::rgb15(0x1C1E24));
            const int pw = (int)((uint32_t)s_activeFurnace->cookTime * 50u / (uint32_t)FurnaceEntity::COOK_TICKS);
            if (pw > 0) {
                LceStyle::fillRect(s_subBack, 103, 73, 103 + pw, 83, LceStyle::rgb15(0x78F060));
            }
            Font::drawCentered(s_subBack, ">>>", 128, 74, 0xFFFFFF);

            // Output slot (x=170, y=68)
            Font::drawCentered(s_subBack, "Out", 182, 58, 0x80FF80);
            LceStyle::drawRecessedBox(s_subBack, 169, 67, 26, 26, 0x5A6E5C, 0x24262C, 0xA8C6AA);
            if (!s_activeFurnace->output.empty()) {
                Atlas::drawItemIcon(s_subBack, 170, 68, 24, s_activeFurnace->output.id);
                LceStyle::drawItemCount(s_subBack, 170, 68, s_activeFurnace->output.count);
            }
        }
        Font::draw(s_subBack, "Ore/Pork/Sand/Cobble + Fuel", 8, 142, 0xB8C4D4);
        drawAnchoredHotbar(s_subBack, inv, true, selectedSlot);
        presentSub(false);
        s_invDirty = false;
    }

    // --- TAB 6: developer Debug Menu (live non-pausing bottom screen!) ---
    void drawDebugTab(const World& world, const Player& player, const GameSettings& cfg) {
        LceStyle::drawTopNavTabs(s_subBack, TAB_MENU);
        LceStyle::drawRaisedBox(s_subBack, 4, 26, 248, 162, 0x262932, 0x5E6474, 0x16181E);
        Font::drawCentered(s_subBack, "DEBUG OPTIONS", 128, 32, 0xFFFF55);

        const bool isNight = (world.worldTime() >= 13000u && world.worldTime() <= 23000u);
        char d0[24], d1[24], d2[24], d3[24], d4[24], d5[24];
        snprintf(d0, sizeof(d0), "Mode: %s",       player.creative ? "Creative" : "Survival");
        snprintf(d1, sizeof(d1), "Time: %s",       isNight ? "Night" : "Day");
        snprintf(d2, sizeof(d2), "NoDmg: %s",      (cfg.noDamage || player.creative) ? "ON" : "OFF");
        snprintf(d3, sizeof(d3), "FPS/XYZ: %s",    cfg.showDebug ? "ON" : "OFF");
        snprintf(d4, sizeof(d4), "KeepInv: %s",    cfg.keepInventory ? "ON" : "OFF");
        snprintf(d5, sizeof(d5), "Warp: %s",       world.dimension() == 0 ? "Ember" : "Overwld");

        // 2-column grid (left x=10..124, right x=132..246)
        LceStyle::drawButton(s_subBack, 10,  46, 114, 24, d0, player.creative ? LceStyle::BTN_FOCUSED : LceStyle::BTN_NORMAL);
        LceStyle::drawButton(s_subBack, 132, 46, 114, 24, d1, LceStyle::BTN_NORMAL);
        LceStyle::drawButton(s_subBack, 10,  74, 114, 24, d2, (cfg.noDamage || player.creative) ? LceStyle::BTN_GREEN : LceStyle::BTN_NORMAL);
        LceStyle::drawButton(s_subBack, 132, 74, 114, 24, d3, cfg.showDebug ? LceStyle::BTN_GREEN : LceStyle::BTN_NORMAL);
        LceStyle::drawButton(s_subBack, 10, 102, 114, 24, d4, cfg.keepInventory ? LceStyle::BTN_GREEN : LceStyle::BTN_NORMAL);
        LceStyle::drawButton(s_subBack, 132,102, 114, 24, d5, LceStyle::BTN_NORMAL);
        LceStyle::drawButton(s_subBack, 10, 130, 114, 24, "Heal 20 HP", LceStyle::BTN_NORMAL);
        LceStyle::drawButton(s_subBack, 132,130, 114, 24, "Done", LceStyle::BTN_GREEN);
        Font::drawCentered(s_subBack, "Game stays live   B: Back", 128, 166, 0xB8C4D4);

        presentSub(false);
        s_invDirty = false;
    }

    int hitTestInvSlot(int tx, int ty) {
        if (ty >= 160 && ty <= 187 && tx >= 4) {
            const int c = (tx - 4) / 28;
            if (c >= 0 && c < 9) return c;
        }
        if (ty >= 26 && ty < 112 && tx >= 4) {
            const int r = (ty - 28) / 28;
            const int c = (tx - 4) / 28;
            if (r >= 0 && r < 3 && c >= 0 && c < 9) return 9 + r * 9 + c;
        }
        if (ty >= 117 && ty <= 144 && tx >= 4) {
            const int c = (tx - 4) / 28;
            if (c >= 0 && c < 4) return Inventory::ARMOR_BASE + c;
        }
        return -1;
    }
}

void UiScreens::init() {
    SubOam::init();
}

void UiScreens::openTitle(const GameSettings& cfg, bool startAtPressStart) {
    s_titlePage = startAtPressStart ? TP_PRESS_START : TP_MAIN;
    s_titleSel = 0;
    s_skinSel  = cfg.skinId;
    s_saveBanner[0] = '\0';
    refreshWorldList();
    drawTitleScreen(cfg);
}

bool UiScreens::isTitlePressStart() {
    return s_titlePage == TP_PRESS_START;
}

bool UiScreens::isTitleSubPage() {
    return s_titlePage != TP_PRESS_START && s_titlePage != TP_MAIN;
}

bool UiScreens::animateTitleBottom(const GameSettings& cfg, int netherScroll, int animTick) {
    s_netherScroll = netherScroll;
    s_titleAnimTick = animTick;
    if (s_titlePage == TP_PRESS_START || s_titlePage == TP_MAIN) {
        drawTitleScreen(cfg);
        return true;
    }
    return false;
}

int UiScreens::selectedLoadSlot() {
    if (s_worldListSel >= 0 && s_worldListSel < s_savedCount && s_worldSlotIds) {
        return s_worldSlotIds[s_worldListSel];
    }
    return -1;
}

void UiScreens::showSaveBanner(const char* msg) {
    if (msg) {
        strncpy(s_saveBanner, msg, sizeof(s_saveBanner) - 1);
        s_saveBanner[sizeof(s_saveBanner) - 1] = '\0';
    } else {
        s_saveBanner[0] = '\0';
    }
    s_invDirty = true;
}

TitleAction UiScreens::updateTitle(GameSettings& cfg, u32 keysDown, bool touchDown, int tx, int ty) {
    bool redraw = false;

    // Step 1: "Press START Button" screen (accepts START, A, or touching bottom screen)
    if (s_titlePage == TP_PRESS_START) {
        if ((keysDown & (KEY_START | KEY_A)) || touchDown) {
            Sfx::uiClick();
            s_titlePage = TP_MAIN;
            s_titleSel = 0;
            drawTitleScreen(cfg);
        }
        return TA_NONE;
    }

    // Achievements screen on Title Menu
    if (s_titlePage == TP_ACHIEVEMENTS) {
        if (keysDown & KEY_UP)   { s_achSel = (s_achSel + Achievements::count() - 1) % Achievements::count(); redraw = true; }
        if (keysDown & KEY_DOWN) { s_achSel = (s_achSel + 1) % Achievements::count(); redraw = true; }
        if (keysDown & KEY_B) {
            Sfx::uiClick();
            s_titlePage = TP_MAIN; s_titleSel = 3;
            drawTitleScreen(cfg);
            return TA_NONE;
        }
        if (touchDown) {
            if (tx >= 194 && tx <= 244 && ty >= 137 && ty <= 174) {
                Sfx::uiClick();
                s_titlePage = TP_MAIN; s_titleSel = 3;
                redraw = true;
            } else if (tx >= 12 && tx <= 244 && ty >= 24 && ty <= 134) {
                const int r = (ty - 24) / 22;
                const int idx = s_achScroll + r;
                if (r >= 0 && r < 5 && idx < Achievements::count()) {
                    Sfx::uiClick();
                    s_achSel = idx;
                    redraw = true;
                }
            }
        }
        if (redraw) drawTitleScreen(cfg);
        return TA_NONE;
    }

    // Manual screen on Title Menu
    if (s_titlePage == TP_MANUAL) {
        if ((keysDown & (KEY_B | KEY_A)) || (touchDown && ty >= 158)) {
            Sfx::uiClick();
            s_titlePage = TP_MAIN; s_titleSel = 4;
            drawTitleScreen(cfg);
        }
        return TA_NONE;
    }

    // Skins Selector (4 built-in CC0 + up to 8 custom SD /Blockgame/skins/*.png)
    if (s_titlePage == TP_SKINS) {
        const int skinCnt = SkinManager::count();
        if (keysDown & KEY_LEFT)  { const int n = s_skinSel ^ 1; if (n < skinCnt) { s_skinSel = n; redraw = true; } }
        if (keysDown & KEY_RIGHT) { const int n = s_skinSel ^ 1; if (n < skinCnt) { s_skinSel = n; redraw = true; } }
        if (keysDown & KEY_UP)    { s_skinSel = (s_skinSel + skinCnt - 2) % skinCnt; redraw = true; }
        if (keysDown & KEY_DOWN)  { s_skinSel = (s_skinSel + 2) % skinCnt; redraw = true; }
        if (keysDown & KEY_B) {
            Sfx::uiClick();
            s_titlePage = TP_MAIN; s_titleSel = 2;
            drawTitleScreen(cfg);
            return TA_NONE;
        }
        if (keysDown & KEY_A) {
            cfg.skinId = s_skinSel;
            Atlas::loadPlayerSkin(cfg.skinId);
            SkinManager::saveSettings(cfg);
            Sfx::craftDone();
            redraw = true;
        }
        if (touchDown) {
            if (tx >= 88 && tx <= 248 && ty >= 22 && ty <= 152) {
                const int col = (tx >= 170) ? 1 : 0;
                const int row = (ty - 22) / 33;
                const int pageStart = (s_skinSel / 8) * 8;
                const int idx = pageStart + row * 2 + col;
                if (row >= 0 && row < 4 && idx < skinCnt) {
                    if (idx == s_skinSel) {
                        cfg.skinId = s_skinSel;
                        Atlas::loadPlayerSkin(cfg.skinId);
                        SkinManager::saveSettings(cfg);
                        Sfx::craftDone();
                    } else {
                        Sfx::uiClick();
                        s_skinSel = idx;
                    }
                    redraw = true;
                }
            } else if (ty >= 158 && ty <= 182) {
                if (tx >= 88 && tx <= 180) {
                    cfg.skinId = s_skinSel;
                    Atlas::loadPlayerSkin(cfg.skinId);
                    SkinManager::saveSettings(cfg);
                    Sfx::craftDone();
                    redraw = true;
                } else if (tx >= 186 && tx <= 248) {
                    Sfx::uiClick();
                    s_titlePage = TP_MAIN; s_titleSel = 2;
                    redraw = true;
                }
            }
        }
        if (redraw) drawTitleScreen(cfg);
        return TA_NONE;
    }

    if (s_titlePage == TP_SELECT_WORLD) {
        auto clampScroll = [&]() {
            if (s_worldListSel < s_worldListScroll) s_worldListScroll = s_worldListSel;
            if (s_worldListSel >= s_worldListScroll + 4) s_worldListScroll = s_worldListSel - 3;
            const int maxScr = s_savedCount > 4 ? (s_savedCount - 4) : 0;
            if (s_worldListScroll < 0) s_worldListScroll = 0;
            if (s_worldListScroll > maxScr) s_worldListScroll = maxScr;
        };
        if ((keysDown & KEY_UP) && s_savedCount > 0) {
            s_worldListSel = (s_worldListSel + s_savedCount - 1) % s_savedCount;
            clampScroll();
            s_confirmDelete = false;
            redraw = true;
        }
        if ((keysDown & KEY_DOWN) && s_savedCount > 0) {
            s_worldListSel = (s_worldListSel + 1) % s_savedCount;
            clampScroll();
            s_confirmDelete = false;
            redraw = true;
        }
        if ((keysDown & KEY_L) && s_savedCount > 4) {
            Sfx::uiClick();
            s_worldListSel = (s_worldListSel >= 4) ? (s_worldListSel - 4) : 0;
            clampScroll();
            s_confirmDelete = false;
            redraw = true;
        }
        if ((keysDown & KEY_R) && s_savedCount > 4) {
            Sfx::uiClick();
            s_worldListSel = (s_worldListSel + 4 < s_savedCount) ? (s_worldListSel + 4) : (s_savedCount - 1);
            clampScroll();
            s_confirmDelete = false;
            redraw = true;
        }
        if (keysDown & KEY_B) {
            Sfx::uiClick();
            s_titlePage = TP_MAIN; s_titleSel = 0; s_confirmDelete = false;
            drawTitleScreen(cfg);
            return TA_NONE;
        }
        if ((keysDown & KEY_A) && s_savedCount > 0) {
            Sfx::uiClick();
            return TA_LOAD_WORLD;
        }
        if (keysDown & KEY_X) {
            Sfx::uiClick();
            s_titlePage = TP_CREATE; s_titleSel = 0; s_confirmDelete = false;
            drawTitleScreen(cfg);
            return TA_NONE;
        }
        if ((keysDown & KEY_Y) && s_savedCount > 0 && s_worldSlotIds) {
            Sfx::uiClick();
            if (s_confirmDelete) {
                WorldSave::deleteSlot(s_worldSlotIds[s_worldListSel]);
                refreshWorldList();
            } else {
                s_confirmDelete = true;
            }
            redraw = true;
        }
        if (touchDown) {
            const bool hasScroll = (s_savedCount > 4);
            const int listRight = hasScroll ? 222 : 240;
            if (hasScroll && tx >= 224 && tx <= 246 && ty >= 24 && ty <= 130) {
                const int maxScr = s_savedCount - 4;
                if (ty <= 42 && s_worldListScroll > 0) {
                    Sfx::uiClick();
                    s_worldListScroll--;
                    if (s_worldListSel >= s_worldListScroll + 4) s_worldListSel = s_worldListScroll + 3;
                    s_confirmDelete = false;
                    redraw = true;
                } else if (ty >= 109 && s_worldListScroll < maxScr) {
                    Sfx::uiClick();
                    s_worldListScroll++;
                    if (s_worldListSel < s_worldListScroll) s_worldListSel = s_worldListScroll;
                    s_confirmDelete = false;
                    redraw = true;
                } else if (ty > 42 && ty < 109) {
                    Sfx::uiClick();
                    s_worldListScroll = ((ty - 44) * maxScr) / 64;
                    if (s_worldListScroll < 0) s_worldListScroll = 0;
                    if (s_worldListScroll > maxScr) s_worldListScroll = maxScr;
                    s_worldListSel = s_worldListScroll;
                    s_confirmDelete = false;
                    redraw = true;
                }
            } else if (tx >= 16 && tx <= listRight && ty >= 26 && ty <= 127 && s_savedCount > 0) {
                const int row = (ty - 26) / 26;
                const int idx = s_worldListScroll + row;
                if (idx >= 0 && idx < s_savedCount) {
                    Sfx::uiClick();
                    if (idx == s_worldListSel && !s_confirmDelete) return TA_LOAD_WORLD;
                    s_worldListSel = idx;
                    s_confirmDelete = false;
                    redraw = true;
                }
            } else if (ty >= 136 && ty <= 160) {
                if (tx >= 16 && tx <= 86 && s_savedCount > 0) {
                    Sfx::uiClick();
                    return TA_LOAD_WORLD;
                } else if (tx >= 90 && tx <= 146) {
                    Sfx::uiClick();
                    s_titlePage = TP_CREATE; s_titleSel = 0; s_confirmDelete = false;
                    redraw = true;
                } else if (tx >= 150 && tx <= 196 && s_savedCount > 0 && s_worldSlotIds) {
                    Sfx::uiClick();
                    if (s_confirmDelete) {
                        WorldSave::deleteSlot(s_worldSlotIds[s_worldListSel]);
                        refreshWorldList();
                    } else {
                        s_confirmDelete = true;
                    }
                    redraw = true;
                } else if (tx >= 200 && tx <= 240) {
                    Sfx::uiClick();
                    s_titlePage = TP_MAIN; s_titleSel = 0; s_confirmDelete = false;
                    redraw = true;
                }
            }
        }
        if (redraw) drawTitleScreen(cfg);
        return TA_NONE;
    }

    // handheld-style Options Hub & Sub-pages on Title Menu
    if (s_titlePage == TP_OPTIONS) {
        bool changed = false;
        if (updateOptionsScreen(cfg, keysDown, touchDown, tx, ty, changed)) {
            s_titlePage = TP_MAIN;
            s_titleSel = 1;
            drawTitleScreen(cfg);
        }
        return TA_NONE;
    }

    const int maxSel = (s_titlePage == TP_MAIN) ? 5 : 6;

    if (keysDown & KEY_UP)   { s_titleSel = (s_titleSel + maxSel - 1) % maxSel; redraw = true; }
    if (keysDown & KEY_DOWN) { s_titleSel = (s_titleSel + 1) % maxSel; redraw = true; }

    int activated = -1;
    if (keysDown & KEY_A) activated = s_titleSel;
    if ((keysDown & KEY_B) && s_titlePage != TP_MAIN) {
        Sfx::uiClick();
        s_titlePage = TP_MAIN; s_titleSel = 0; redraw = true;
    }

    if (touchDown) {
        if (s_titlePage == TP_MAIN) {
            if (tx >= 88 && tx <= 248) {
                if (ty >= 26 && ty <= 50)        activated = 0;
                else if (ty >= 54 && ty <= 78)   activated = 1;
                else if (ty >= 82 && ty <= 106)  activated = 2;
                else if (ty >= 110 && ty <= 134) activated = 3;
                else if (ty >= 138 && ty <= 162) activated = 4;
            } else if (tx >= 8 && tx <= 82 && ty >= 26 && ty <= 170) {
                activated = 2;   // tapping character on left opens Skins!
            }
        } else if (s_titlePage == TP_CREATE) {
            if (tx >= 24 && tx <= 232) {
                if (ty >= 30 && ty <= 52) activated = 0;
                else if (ty >= 56 && ty <= 78) activated = 1;
                else if (ty >= 82 && ty <= 104) activated = 2;
                else if (ty >= 108 && ty <= 130) activated = 3;
                else if (ty >= 138 && ty <= 162) activated = (tx <= 156) ? 4 : 5;
            }
        }
    }

    if (activated >= 0) {
        Sfx::uiClick();
        s_titleSel = activated;
        if (s_titlePage == TP_MAIN) {
            if (activated == 0) { refreshWorldList(); s_titlePage = TP_SELECT_WORLD; redraw = true; }
            if (activated == 1) { s_titlePage = TP_OPTIONS; s_optPage = OPT_HUB; s_optSel = 0; s_remapActive = false; redraw = true; }
            if (activated == 2) { s_skinSel = cfg.skinId; s_titlePage = TP_SKINS; redraw = true; }
            if (activated == 3) { s_achSel = 0; s_achScroll = 0; s_titlePage = TP_ACHIEVEMENTS; redraw = true; }
            if (activated == 4) { s_titlePage = TP_MANUAL; redraw = true; }
        } else if (s_titlePage == TP_CREATE) {
            if (activated == 0) cfg.creative = !cfg.creative;
            else if (activated == 1) cfg.worldSize = (WorldSize)(((int)cfg.worldSize + 1) % 3);
            else if (activated == 2) cfg.worldType = (cfg.worldType == WT_DEFAULT) ? WT_SUPERFLAT : WT_DEFAULT;
            else if (activated == 3) cfg.bonusChest = !cfg.bonusChest;
            else if (activated == 4) {
                cfg.seed = Profiler::nowTicks() ^ ((uint32_t)time(nullptr) * 2654435761u) ^ 0xA5A55A5Au;
                return TA_CREATE_WORLD;
            }
            else if (activated == 5) { s_titlePage = TP_SELECT_WORLD; s_titleSel = 0; }
            redraw = true;
        }
    }

    if (redraw) drawTitleScreen(cfg);
    return TA_NONE;
}

void UiScreens::showLoading(const char* title) {
    releaseWorldList();
    SubOam::hide();
    // Top screen LCE Loading Card (drawn directly onto BG3 Bank B)
    u16* top = HudOverlay::buffer();
    if (top) {
        LceStyle::fillBackdrop(top);
        LceStyle::drawRaisedBox(top, 18, 42, 220, 108, 0x2B2E36, 0x6E7382, 0x181A1F);
        Font::drawCentered(top, title, 128, 58, 0xFFFFFF);
        Font::drawCentered(top, "Building Terrain...", 128, 82, 0xC8CED8);
    }
    s_loadPct = -1;
    updateLoadingProgress(0);

    // Bottom screen LCE Loading Tip Card
    LceStyle::fillBackdrop(s_subBack);
    LceStyle::drawRaisedBox(s_subBack, 16, 44, 224, 104, 0x2B2E36, 0x6E7382, 0x181A1F);
    Font::drawCentered(s_subBack, "TIP", 128, 56, 0xFFFF55);
    LceStyle::fillRect(s_subBack, 48, 68, 208, 69, LceStyle::rgb15(0x585D6A));
    const int idx = (int)((Profiler::nowTicks() + (++s_tipIdx) * 5u) % (uint32_t)TIP_COUNT);
    Font::drawWrappedCentered(s_subBack, LCE_TIPS[idx], 128, 78, 198, 0xF0F0F0);
    presentSub(false);
}

void UiScreens::updateLoadingProgress(int percent) {
    percent = fx::clamp(percent, 0, 100);
    if (percent == s_loadPct) return;
    s_loadPct = percent;
    u16* top = HudOverlay::buffer();
    if (!top) return;

    const int bx = 38, by = 108, bw = 180, bh = 12;
    LceStyle::fillRect(top, bx, by, bx + bw, by + bh, LceStyle::rgb15(0x101214));
    LceStyle::fillRect(top, bx + 1, by + 1, bx + bw - 1, by + bh - 1, LceStyle::rgb15(0x383C44));
    const int fillW = (percent * (bw - 4)) / 100;
    if (fillW > 0) {
        LceStyle::fillRect(top, bx + 2, by + 2, bx + 2 + fillW, by + 4,      LceStyle::rgb15(0x98FF78));
        LceStyle::fillRect(top, bx + 2, by + 4, bx + 2 + fillW, by + bh - 4, LceStyle::rgb15(0x52D63E));
        LceStyle::fillRect(top, bx + 2, by + bh - 4, bx + 2 + fillW, by + bh - 2, LceStyle::rgb15(0x2E8C24));
    }
    LceStyle::fillRect(top, 96, by + bh + 5, 160, by + bh + 16, LceStyle::rgb15(0x2B2E36));
    char pct[12];
    snprintf(pct, sizeof(pct), "%d%%", percent);
    Font::drawCentered(top, pct, 128, by + bh + 6, 0xD8DCE4);
}

void UiScreens::resetGameplayUi() {
    s_tab = TAB_MAP;
    s_usingTable = false;
    s_invDirty = true;
    s_mapDirty = true;
    s_invSelected = -1;
    s_craftGroup = CG_STRUCTURES;
    s_craftSelRecipe = -1;
    s_pauseSel = 0;
    s_confirmNoSaveExit = false;
    s_lastMapCX = 0x7FFF;
    s_lastTooltipId = -1;
}

BottomTab UiScreens::currentTab() { return s_tab; }
void UiScreens::markInventoryDirty() { s_invDirty = true; s_mapDirty = true; }

bool UiScreens::isMapDragZone(int tx, int ty) {
    return s_tab == TAB_MAP && tx >= 12 && tx <= 144 && ty >= 60 && ty <= 186;
}

bool UiScreens::isJumpTouchZone(int tx, int ty, const GameSettings& cfg) {
    return s_tab == TAB_MAP && Controls::usesTouchControls(cfg) && tx >= 152 && tx <= 197 && ty >= 152 && ty <= 182;
}

bool UiScreens::isSneakTouchZone(int tx, int ty, const GameSettings& cfg) {
    return s_tab == TAB_MAP && Controls::usesTouchControls(cfg) && tx >= 201 && tx <= 246 && ty >= 152 && ty <= 182;
}

void UiScreens::setTab(BottomTab tab, const World& world, const Player& player, const Inventory& inv,
                       int selectedSlot, const GameSettings& cfg, bool craftingTable) {
    s_tab = tab;
    s_usingTable = craftingTable;
    s_invSelected = -1;
    s_pauseSel = 0;
    s_confirmNoSaveExit = false;
    if (tab == TAB_MAP)           drawMapTab(world, player, inv, selectedSlot, cfg);
    else if (tab == TAB_INV)      { Achievements::unlock(ACH_TAKING_INVENTORY); drawInvTab(player, inv, selectedSlot); }
    else if (tab == TAB_CRAFT)    drawCraftTab(inv);
    else if (tab == TAB_CHEST)    drawChestTab(inv, selectedSlot);
    else if (tab == TAB_FURNACE)  drawFurnaceTab(inv, selectedSlot);
    else if (tab == TAB_DEBUG)    drawDebugTab(world, player, cfg);
    else if (tab == TAB_ACHIEVEMENTS) { drawAchievementsPanel(s_subBack, true, world.achievementsDisabled()); presentSub(false); s_invDirty = false; }
    else if (tab == TAB_OPTIONS)  { s_optPage = OPT_HUB; s_optSel = 0; s_remapActive = false; drawOptionsScreen(cfg); s_invDirty = false; }
    else                          drawMenuTab(player, cfg);
}

void UiScreens::openChest(const World& world, int bx, int by, int bz, const Inventory& inv, int selectedSlot) {
    bool created = false;
    s_activeChest = BlockEntities::getOrCreateChest(bx, by, bz, &created);
    if (!s_activeChest) return;
    if (created && world.dimension() == 0) {
        WorldGen::populateStructureChest(bx, by, bz, world.seed(), world.worldSize(), world.worldType(), *s_activeChest);
    }
    s_tab = TAB_CHEST;
    drawChestTab(inv, selectedSlot);
}

void UiScreens::openFurnace(int bx, int by, int bz, const Inventory& inv, int selectedSlot) {
    s_activeFurnace = BlockEntities::getOrCreateFurnace(bx, by, bz);
    if (!s_activeFurnace) return;
    s_tab = TAB_FURNACE;
    drawFurnaceTab(inv, selectedSlot);
}

GameplayUiAction UiScreens::updateGameplayUi(const World& world, Player& player, Inventory& inv,
                                             int& selectedSlot, GameSettings& cfg,
                                             u32 keysDown, bool touchDown, bool touchHeld, int tx, int ty,
                                             bool allowMapRedraw) {
    (void)touchHeld;

    // 1. Unified Top Tab Bar (y 0..23) on secondary tabs (TAB_MAP has Hotbar; TAB_OPTIONS has its own header!)
    if (s_tab != TAB_MAP && s_tab != TAB_OPTIONS && touchDown && ty <= 23) {
        const BottomTab target = (BottomTab)(tx / 64);
        if (target != s_tab) {
            Sfx::uiClick();
            setTab(target, world, player, inv, selectedSlot, cfg, false);
            return GA_NONE;
        } else {
            Sfx::uiClick();
            setTab(TAB_MAP, world, player, inv, selectedSlot, cfg, false);
            return GA_NONE;
        }
    }

    // 2. Per-Tab Input & Live Updates
    if (s_tab == TAB_MAP) {
        // Refresh parchment minimap & coordinate banner on non-render VBlanks when player moves
        const int pgx = fx::floorToInt(player.x), pgy = fx::floorToInt(player.y), pgz = fx::floorToInt(player.z);
        if (s_invDirty) {
            drawMapTab(world, player, inv, selectedSlot, cfg);
        } else if (allowMapRedraw) {
            if (cfg.showMinimap && (s_mapDirty || pgx != s_lastMapCX || pgz != s_lastMapCZ)) {
                drawMinimapCanvas((u16*)bgGetGfxPtr(s_subBgId), world, player, true);
                drawCoordBanner((u16*)bgGetGfxPtr(s_subBgId), player);
            } else if (pgy != s_lastMapCY) {
                drawCoordBanner((u16*)bgGetGfxPtr(s_subBgId), player);
            }
        }

        // Keep Bank I hardware OAM sprites updated at 60 FPS (zero framebuffer redraws!)
        SubOam::updateGameplay(selectedSlot, player.yawBrads, cfg.showMinimap, player.sneaking);

        if (touchDown) {
            // Top 9-slot New 3DS Hotbar tap (y = 0..34)
            if (ty <= 34 && tx >= 2 && tx <= 253) {
                const int slot = fx::clamp((tx - 2) / 28, 0, 8);
                if (slot != selectedSlot) {
                    Sfx::uiClick();
                    selectedSlot = slot;
                    SubOam::updateGameplay(selectedSlot, player.yawBrads, cfg.showMinimap, player.sneaking);
                }
                return GA_NONE;
            }
            // Right 3 New 3DS Icon Buttons (Chest -> Inv, Craft Table -> Craft, Pause || -> Menu)
            if (tx >= 152 && tx <= 246) {
                if (Controls::usesTouchControls(cfg)) {
                    if (ty >= 60 && ty <= 86) {
                        Sfx::uiClick();
                        setTab(TAB_INV, world, player, inv, selectedSlot, cfg, false);
                        return GA_NONE;
                    }
                    if (ty >= 90 && ty <= 116) {
                        Sfx::uiClick();
                        setTab(TAB_CRAFT, world, player, inv, selectedSlot, cfg, false);
                        return GA_NONE;
                    }
                    if (ty >= 120 && ty <= 146) {
                        Sfx::uiClick();
                        setTab(TAB_MENU, world, player, inv, selectedSlot, cfg, false);
                        return GA_NONE;
                    }
                } else {
                    if (ty >= 60 && ty <= 96) {
                        Sfx::uiClick();
                        setTab(TAB_INV, world, player, inv, selectedSlot, cfg, false);
                        return GA_NONE;
                    }
                    if (ty >= 102 && ty <= 138) {
                        Sfx::uiClick();
                        setTab(TAB_CRAFT, world, player, inv, selectedSlot, cfg, false);
                        return GA_NONE;
                    }
                    if (ty >= 144 && ty <= 180) {
                        Sfx::uiClick();
                        setTab(TAB_MENU, world, player, inv, selectedSlot, cfg, false);
                        return GA_NONE;
                    }
                }
            }
        }
        return GA_NONE;
    }

    if (s_tab == TAB_INV) {
        if (keysDown & KEY_B) {
            setTab(TAB_MAP, world, player, inv, selectedSlot, cfg, false);
            return GA_NONE;
        }
        if (player.creative) {
            bool redraw = false;
            if (keysDown & KEY_L) { Sfx::uiClick(); s_creativeCat = (s_creativeCat + 4) % 5; redraw = true; }
            if (keysDown & KEY_R) { Sfx::uiClick(); s_creativeCat = (s_creativeCat + 1) % 5; redraw = true; }
            if (touchDown) {
                if (ty >= 26 && ty <= 44 && tx >= 3 && tx < 253) {
                    const int c = (tx - 3) / 50;
                    if (c >= 0 && c < 5 && c != s_creativeCat) { Sfx::uiClick(); s_creativeCat = c; redraw = true; }
                } else if (ty >= 48 && ty < 132 && tx >= 4) {
                    const int r = (ty - 48) / 28;
                    const int c = (tx - 4) / 28;
                    const int idx = r * 9 + c;
                    int cnt = 0;
                    const uint8_t* cat = creativeCatalog(s_creativeCat, cnt);
                    if (r >= 0 && r < 3 && c >= 0 && c < 9 && idx < cnt) {
                        const uint8_t id = cat[idx];
                        inv.slot(selectedSlot) = { id, Blocks::info(id).maxStack, 0, 0 };
                        Sfx::uiClick();
                        redraw = true;
                    }
                } else if (tx >= 184 && tx <= 252 && ty >= 134 && ty <= 154) {
                    for (int i = 0; i < Inventory::HOTBAR_SIZE; i++) inv.slot(i).clear();
                    Sfx::uiClick();
                    redraw = true;
                } else if (ty >= 160 && ty <= 187 && tx >= 4) {
                    const int c = (tx - 4) / 28;
                    if (c >= 0 && c < 9) { selectedSlot = c; Sfx::uiClick(); redraw = true; }
                }
            }
            if (redraw) drawInvTab(player, inv, selectedSlot);
            return GA_NONE;
        }
        if (keysDown & KEY_X) {
            const int src = (s_invSelected >= 0) ? s_invSelected : selectedSlot;
            if (inv.quickEquipArmor(src)) {
                Sfx::uiClick();
                if (src == s_invSelected) s_invSelected = -1;
                player.armor = inv.armorPoints();
                drawInvTab(player, inv, selectedSlot);
            }
            return GA_NONE;
        }
        if (touchDown) {
            if (tx >= 120 && tx <= 176 && ty >= 119 && ty <= 143 && s_invSelected >= 0) {
                if (!inv.slot(s_invSelected).empty()) {
                    fx::fx32 lx, ly, lz;
                    player.lookDir(lx, ly, lz);
                    DropManager::spawn(player.x, player.eyeY() - 500, player.z, inv.slot(s_invSelected), true, lx, ly, lz);
                    inv.slot(s_invSelected).clear();
                }
                s_invSelected = -1;
                player.armor = inv.armorPoints();
                Sfx::uiClick();
                drawInvTab(player, inv, selectedSlot);
                return GA_NONE;
            }
            const int tapped = hitTestInvSlot(tx, ty);
            if (tapped >= 0) {
                Sfx::uiClick();
                if (s_invSelected < 0) {
                    if (!inv.slot(tapped).empty()) s_invSelected = tapped;
                } else if (tapped == s_invSelected) {
                    // Double-tapping an armor piece quick-equips it!
                    inv.quickEquipArmor(tapped);
                    s_invSelected = -1;
                    player.armor = inv.armorPoints();
                } else {
                    const u32 held = keysHeld();
                    const int split = (held & KEY_L) ? 1 : ((held & KEY_R) ? 2 : 0);
                    inv.swapOrMerge(s_invSelected, tapped, split);
                    if (split == 0 || inv.slot(s_invSelected).empty()) s_invSelected = -1;
                    player.armor = inv.armorPoints();
                }
                drawInvTab(player, inv, selectedSlot);
            }
        }
        return GA_NONE;
    }

    if (s_tab == TAB_CRAFT) {
        if (keysDown & KEY_B) {
            setTab(TAB_MAP, world, player, inv, selectedSlot, cfg, false);
            return GA_NONE;
        }
        bool redraw = false;
        if (keysDown & KEY_L) { s_craftGroup = (s_craftGroup + CG_COUNT - 1) % CG_COUNT; s_craftSelRecipe = -1; redraw = true; }
        if (keysDown & KEY_R) { s_craftGroup = (s_craftGroup + 1) % CG_COUNT; s_craftSelRecipe = -1; redraw = true; }

        int list[16];
        const int cnt = gatherGroupRecipes(s_craftGroup, list, 16);
        int selVis = 0;
        for (int i = 0; i < cnt; i++) if (list[i] == s_craftSelRecipe) { selVis = i; break; }

        if (cnt > 0) {
            if ((keysDown & KEY_LEFT)  && selVis > 0)       { s_craftSelRecipe = list[selVis - 1]; redraw = true; }
            if ((keysDown & KEY_RIGHT) && selVis + 1 < cnt) { s_craftSelRecipe = list[selVis + 1]; redraw = true; }
            if ((keysDown & KEY_UP)    && selVis >= 8)      { s_craftSelRecipe = list[selVis - 8]; redraw = true; }
            if ((keysDown & KEY_DOWN)  && selVis + 8 < cnt) { s_craftSelRecipe = list[selVis + 8]; redraw = true; }
        }
        if ((keysDown & KEY_A) && Recipes::craft(inv, s_craftSelRecipe, s_usingTable)) {
            Sfx::craftDone();
            onRecipeCraftedAchievement(Recipes::at(s_craftSelRecipe).resultId);
            redraw = true;
        }

        if (touchDown) {
            if (ty >= 25 && ty <= 46) {
                if (tx < 12)       { Sfx::uiClick(); s_craftGroup = (s_craftGroup + CG_COUNT - 1) % CG_COUNT; s_craftSelRecipe = -1; redraw = true; }
                else if (tx >= 243){ Sfx::uiClick(); s_craftGroup = (s_craftGroup + 1) % CG_COUNT; s_craftSelRecipe = -1; redraw = true; }
                else {
                    const int g = (tx - 12) / 33;
                    if (g >= 0 && g < CG_COUNT && g != s_craftGroup) { Sfx::uiClick(); s_craftGroup = g; s_craftSelRecipe = -1; redraw = true; }
                }
            } else if (ty >= 60 && ty < 116 && tx >= 16 && tx < 240) {
                const int slot = ((ty - 60) / 28) * 8 + ((tx - 16) / 28);
                if (slot >= 0 && slot < cnt) {
                    if (list[slot] == s_craftSelRecipe && Recipes::craft(inv, s_craftSelRecipe, s_usingTable)) {
                        Sfx::craftDone();
                        onRecipeCraftedAchievement(Recipes::at(s_craftSelRecipe).resultId);
                        redraw = true;
                    }
                    else { Sfx::uiClick(); s_craftSelRecipe = list[slot]; redraw = true; }
                }
            } else if (tx >= 176 && tx <= 246 && ty >= 138 && ty <= 164) {
                if (Recipes::craft(inv, s_craftSelRecipe, s_usingTable)) {
                    Sfx::craftDone();
                    onRecipeCraftedAchievement(Recipes::at(s_craftSelRecipe).resultId);
                    redraw = true;
                }
            }
        }

        if (redraw) drawCraftTab(inv);
        return GA_NONE;
    }

    if (s_tab == TAB_CHEST) {
        if (keysDown & KEY_B) {
            setTab(TAB_MAP, world, player, inv, selectedSlot, cfg, false);
            return GA_NONE;
        }
        bool redraw = false;
        if ((keysDown & KEY_X) && s_activeChest) {
            // Quick-move: take all chest items into inventory
            for (int i = 0; i < ChestEntity::SLOTS; i++) {
                ItemStack& cs = s_activeChest->items[i];
                if (!cs.empty() && inv.addItem(cs.id, cs.count, cs.meta)) {
                    cs.clear();
                    redraw = true;
                }
            }
            if (redraw) Sfx::uiClick();
        }
        if (touchDown && s_activeChest) {
            // Tap chest slot (18 slots: 2 rows x 9 at y=48, 80)
            if (ty >= 46 && ty <= 106 && tx >= 4) {
                const int r = (ty >= 78) ? 1 : 0;
                const int c = (tx - 4) / 28;
                if (c >= 0 && c < 9) {
                    ItemStack& cs = s_activeChest->items[r * 9 + c];
                    if (!cs.empty() && inv.addItem(cs.id, cs.count, cs.meta)) {
                        cs.clear();
                        Sfx::uiClick();
                        redraw = true;
                    }
                }
            } else if (ty >= 160 && ty <= 187 && tx >= 4) {
                // Tap hotbar slot -> deposit into first matching or empty chest slot
                const int c = (tx - 4) / 28;
                if (c >= 0 && c < 9 && !inv.slot(c).empty()) {
                    ItemStack& hs = inv.slot(c);
                    for (int i = 0; i < ChestEntity::SLOTS; i++) {
                        ItemStack& cs = s_activeChest->items[i];
                        if (cs.empty()) {
                            cs = hs; hs.clear(); Sfx::uiClick(); redraw = true; break;
                        } else if (cs.id == hs.id && cs.meta == hs.meta && cs.count + hs.count <= Blocks::info(cs.id).maxStack) {
                            cs.count = (uint8_t)(cs.count + hs.count);
                            hs.clear(); Sfx::uiClick(); redraw = true; break;
                        }
                    }
                }
            }
        }
        if (redraw) drawChestTab(inv, selectedSlot);
        return GA_NONE;
    }

    if (s_tab == TAB_FURNACE) {
        if (keysDown & KEY_B) {
            setTab(TAB_MAP, world, player, inv, selectedSlot, cfg, false);
            return GA_NONE;
        }
        bool redraw = s_invDirty;
        if ((keysDown & KEY_X) && s_activeFurnace) {
            // Quick-move: take Output first, otherwise auto-load first smeltable or fuel from Hotbar
            if (!s_activeFurnace->output.empty()) {
                const uint8_t outId = s_activeFurnace->output.id;
                if (inv.addItem(outId, s_activeFurnace->output.count)) {
                    s_activeFurnace->output.clear(); Sfx::craftDone(); redraw = true;
                    if (outId == ITM_IRON_INGOT)  Achievements::unlock(ACH_ACQUIRE_HARDWARE);
                    if (outId == ITM_PORK_COOKED) Achievements::unlock(ACH_PORK_CHOP);
                }
            } else {
                for (int c = 0; c < Inventory::HOTBAR_SIZE; c++) {
                    ItemStack& hs = inv.slot(c);
                    if (hs.empty()) continue;
                    if (BlockEntities::smeltResult(hs.id) != BLK_AIR) {
                        if (s_activeFurnace->input.empty()) {
                            s_activeFurnace->input = hs; hs.clear(); Sfx::uiClick(); redraw = true; break;
                        } else if (s_activeFurnace->input.id == hs.id && s_activeFurnace->input.count + hs.count <= 64) {
                            s_activeFurnace->input.count = (uint8_t)(s_activeFurnace->input.count + hs.count);
                            hs.clear(); Sfx::uiClick(); redraw = true; break;
                        }
                    } else if (BlockEntities::fuelTicks(hs.id) > 0) {
                        if (s_activeFurnace->fuel.empty()) {
                            s_activeFurnace->fuel = hs; hs.clear(); Sfx::uiClick(); redraw = true; break;
                        } else if (s_activeFurnace->fuel.id == hs.id && s_activeFurnace->fuel.count + hs.count <= 64) {
                            s_activeFurnace->fuel.count = (uint8_t)(s_activeFurnace->fuel.count + hs.count);
                            hs.clear(); Sfx::uiClick(); redraw = true; break;
                        }
                    }
                }
            }
        }
        if (touchDown && s_activeFurnace) {
            // Tap Input (59..85, 49..75) -> withdraw
            if (tx >= 59 && tx <= 85 && ty >= 49 && ty <= 75 && !s_activeFurnace->input.empty()) {
                if (inv.addItem(s_activeFurnace->input.id, s_activeFurnace->input.count)) {
                    s_activeFurnace->input.clear(); Sfx::uiClick(); redraw = true;
                }
            }
            // Tap Fuel (59..85, 93..119) -> withdraw
            else if (tx >= 59 && tx <= 85 && ty >= 93 && ty <= 119 && !s_activeFurnace->fuel.empty()) {
                if (inv.addItem(s_activeFurnace->fuel.id, s_activeFurnace->fuel.count)) {
                    s_activeFurnace->fuel.clear(); Sfx::uiClick(); redraw = true;
                }
            }
            // Tap Output (169..195, 67..93) -> collect smelted items!
            else if (tx >= 169 && tx <= 195 && ty >= 67 && ty <= 93 && !s_activeFurnace->output.empty()) {
                const uint8_t outId = s_activeFurnace->output.id;
                if (inv.addItem(outId, s_activeFurnace->output.count)) {
                    s_activeFurnace->output.clear(); Sfx::craftDone(); redraw = true;
                    if (outId == ITM_IRON_INGOT)  Achievements::unlock(ACH_ACQUIRE_HARDWARE);
                    if (outId == ITM_PORK_COOKED) Achievements::unlock(ACH_PORK_CHOP);
                }
            }
            // Tap Hotbar -> smart-insert into Input (smeltable) or Fuel (burnable)
            else if (ty >= 160 && ty <= 187 && tx >= 4) {
                const int c = (tx - 4) / 28;
                if (c >= 0 && c < 9 && !inv.slot(c).empty()) {
                    ItemStack& hs = inv.slot(c);
                    if (BlockEntities::smeltResult(hs.id) != BLK_AIR) {
                        if (s_activeFurnace->input.empty()) {
                            s_activeFurnace->input = hs; hs.clear(); Sfx::uiClick(); redraw = true;
                        } else if (s_activeFurnace->input.id == hs.id && s_activeFurnace->input.count + hs.count <= 64) {
                            s_activeFurnace->input.count = (uint8_t)(s_activeFurnace->input.count + hs.count);
                            hs.clear(); Sfx::uiClick(); redraw = true;
                        }
                    } else if (BlockEntities::fuelTicks(hs.id) > 0) {
                        if (s_activeFurnace->fuel.empty()) {
                            s_activeFurnace->fuel = hs; hs.clear(); Sfx::uiClick(); redraw = true;
                        } else if (s_activeFurnace->fuel.id == hs.id && s_activeFurnace->fuel.count + hs.count <= 64) {
                            s_activeFurnace->fuel.count = (uint8_t)(s_activeFurnace->fuel.count + hs.count);
                            hs.clear(); Sfx::uiClick(); redraw = true;
                        }
                    }
                }
            }
        }
        if (redraw) drawFurnaceTab(inv, selectedSlot);
        return GA_NONE;
    }

    if (s_tab == TAB_DEBUG) {
        if (s_invDirty) drawDebugTab(world, player, cfg);
        if (keysDown & KEY_B) {
            Sfx::uiClick();
            setTab(TAB_MAP, world, player, inv, selectedSlot, cfg, false);
            return GA_NONE;
        }
        if (touchDown) {
            const bool leftCol  = (tx >= 10 && tx <= 124);
            const bool rightCol = (tx >= 132 && tx <= 246);
            if (ty >= 46 && ty <= 70) {
                if (leftCol)  { Sfx::uiClick(); return GA_DEBUG_TOGGLE_MODE; }
                if (rightCol) { Sfx::uiClick(); return GA_DEBUG_TOGGLE_TIME; }
            } else if (ty >= 74 && ty <= 98) {
                if (leftCol && !player.creative) {
                    Sfx::uiClick(); cfg.noDamage = !cfg.noDamage; drawDebugTab(world, player, cfg); return GA_NONE;
                }
                if (rightCol) { Sfx::uiClick(); cfg.showDebug = !cfg.showDebug; drawDebugTab(world, player, cfg); return GA_NONE; }
            } else if (ty >= 102 && ty <= 126) {
                if (leftCol)  { Sfx::uiClick(); cfg.keepInventory = !cfg.keepInventory; drawDebugTab(world, player, cfg); return GA_NONE; }
                if (rightCol) { Sfx::uiClick(); return GA_DEBUG_WARP_NETHER; }
            } else if (ty >= 130 && ty <= 154) {
                if (leftCol)  { Sfx::uiClick(); return GA_DEBUG_HEAL; }
                if (rightCol) { Sfx::uiClick(); setTab(TAB_MAP, world, player, inv, selectedSlot, cfg, false); return GA_NONE; }
            }
        }
        return GA_NONE;
    }

    if (s_tab == TAB_ACHIEVEMENTS) {
        bool r = false;
        if (keysDown & KEY_UP)   { s_achSel = (s_achSel + Achievements::count() - 1) % Achievements::count(); r = true; }
        if (keysDown & KEY_DOWN) { s_achSel = (s_achSel + 1) % Achievements::count(); r = true; }
        if (keysDown & KEY_B) {
            Sfx::uiClick();
            setTab(TAB_MENU, world, player, inv, selectedSlot, cfg, false);
            return GA_NONE;
        }
        if (touchDown) {
            if (tx >= 194 && tx <= 244 && ty >= 135 && ty <= 172) {
                Sfx::uiClick();
                setTab(TAB_MENU, world, player, inv, selectedSlot, cfg, false);
                return GA_NONE;
            } else if (tx >= 12 && tx <= 244 && ty >= 44 && ty <= 132) {
                const int row = (ty - 44) / 22;
                const int idx = s_achScroll + row;
                if (row >= 0 && row < 4 && idx < Achievements::count()) {
                    Sfx::uiClick();
                    s_achSel = idx;
                    r = true;
                }
            }
        }
        if (r) { drawAchievementsPanel(s_subBack, true, world.achievementsDisabled()); presentSub(false); }
        return GA_NONE;
    }

    if (s_tab == TAB_OPTIONS) {
        bool changed = false;
        if (updateOptionsScreen(cfg, keysDown, touchDown, tx, ty, changed)) {
            setTab(TAB_MENU, world, player, inv, selectedSlot, cfg, false);
            return changed ? GA_SETTINGS_CHANGED : GA_NONE;
        }
        return changed ? GA_SETTINGS_CHANGED : GA_NONE;
    }

    // TAB_MENU (Pause & Settings)
    if (s_invDirty) {
        drawMenuTab(player, cfg);
    }
    if (keysDown & (KEY_B | KEY_START)) {
        s_saveBanner[0] = '\0';
        setTab(TAB_MAP, world, player, inv, selectedSlot, cfg, false);
        return GA_NONE;
    }
    bool redraw = false;
    if (keysDown & KEY_UP)   { s_pauseSel = (s_pauseSel + 5) % 6; s_saveBanner[0] = '\0'; s_confirmNoSaveExit = false; redraw = true; }
    if (keysDown & KEY_DOWN) { s_pauseSel = (s_pauseSel + 1) % 6; s_saveBanner[0] = '\0'; s_confirmNoSaveExit = false; redraw = true; }
    int act = (keysDown & KEY_A) ? (s_pauseSel == 5 ? 6 : s_pauseSel) : -1;
    if (touchDown && tx >= 28 && tx <= 228) {
        if (ty >= 30 && ty <= 54)        act = 0;
        else if (ty >= 58 && ty <= 82)   act = 1;
        else if (ty >= 86 && ty <= 110)  act = 2;
        else if (ty >= 114 && ty <= 138) act = (tx < 128) ? 3 : 5;
        else if (ty >= 146 && ty <= 172) act = (tx < 147) ? 4 : 6;
    }
    if (act == 0) { s_saveBanner[0] = '\0'; s_confirmNoSaveExit = false; setTab(TAB_MAP, world, player, inv, selectedSlot, cfg, false); return GA_NONE; }
    if (act == 1) { s_pauseSel = 1; s_confirmNoSaveExit = false; return GA_SAVE_WORLD; }
    if (act == 2) { Sfx::uiClick(); s_saveBanner[0] = '\0'; s_confirmNoSaveExit = false; setTab(TAB_OPTIONS, world, player, inv, selectedSlot, cfg, false); return GA_NONE; }
    if (act == 3) { Sfx::uiClick(); s_saveBanner[0] = '\0'; s_confirmNoSaveExit = false; setTab(TAB_DEBUG, world, player, inv, selectedSlot, cfg, false); return GA_NONE; }
    if (act == 5) { Sfx::uiClick(); s_saveBanner[0] = '\0'; s_confirmNoSaveExit = false; s_achSel = 0; s_achScroll = 0; setTab(TAB_ACHIEVEMENTS, world, player, inv, selectedSlot, cfg, false); return GA_NONE; }
    if (act == 4) { s_saveBanner[0] = '\0'; s_confirmNoSaveExit = false; return GA_EXIT_TO_TITLE; }
    if (act == 6) {
        Sfx::uiClick();
        s_pauseSel = 5;
        if (s_confirmNoSaveExit) {
            s_saveBanner[0] = '\0';
            s_confirmNoSaveExit = false;
            return GA_EXIT_NO_SAVE;
        }
        s_confirmNoSaveExit = true;
        redraw = true;
    }
    if (redraw) drawMenuTab(player, cfg);
    return GA_NONE;
}

// --- Per-Action Control Presets, Key Naming & Swap Remapper ---
void Controls::applyPreset(GameSettings& cfg, ControlScheme scheme) {
    cfg.controlScheme = scheme;
    for (int i = 0; i < ACT_COUNT; i++) cfg.binds[i] = 0;
    cfg.binds[ACT_WALK_FWD]  = KEY_UP;
    cfg.binds[ACT_WALK_BACK] = KEY_DOWN;
    cfg.binds[ACT_MINE]      = KEY_R;
    cfg.binds[ACT_USE]       = KEY_L;
    cfg.binds[ACT_PAUSE]     = KEY_START;
    cfg.binds[ACT_DEBUG_HUD] = KEY_SELECT;

    if (scheme == CTRL_STYLUS) {
        cfg.binds[ACT_STRAFE_LEFT]  = KEY_LEFT;
        cfg.binds[ACT_STRAFE_RIGHT] = KEY_RIGHT;
        cfg.binds[ACT_JUMP]         = KEY_A;
        cfg.binds[ACT_SNEAK]        = KEY_B;
        cfg.binds[ACT_LOOK_UP]      = KEY_X;
        cfg.binds[ACT_LOOK_DOWN]    = KEY_Y;
    } else if (scheme == CTRL_ABXY_A) {
        cfg.binds[ACT_STRAFE_LEFT]  = KEY_LEFT;
        cfg.binds[ACT_STRAFE_RIGHT] = KEY_RIGHT;
        cfg.binds[ACT_LOOK_UP]      = KEY_X;
        cfg.binds[ACT_LOOK_DOWN]    = KEY_B;
        cfg.binds[ACT_LOOK_LEFT]    = KEY_Y;
        cfg.binds[ACT_LOOK_RIGHT]   = KEY_A;
    } else {
        // CTRL_ABXY_B: D-Pad Left/Right turns, X/B pitches, A jumps, Y sneaks
        cfg.binds[ACT_JUMP]       = KEY_A;
        cfg.binds[ACT_SNEAK]      = KEY_Y;
        cfg.binds[ACT_LOOK_UP]    = KEY_X;
        cfg.binds[ACT_LOOK_DOWN]  = KEY_B;
        cfg.binds[ACT_LOOK_LEFT]  = KEY_LEFT;
        cfg.binds[ACT_LOOK_RIGHT] = KEY_RIGHT;
    }
}

void Controls::bindOrSwap(GameSettings& cfg, ControlAction action, uint16_t dsKey) {
    if (action >= ACT_COUNT) return;
    if (dsKey != 0) {
        for (int i = 0; i < ACT_COUNT; i++) {
            if (i != (int)action && cfg.binds[i] == dsKey) {
                cfg.binds[i] = cfg.binds[action];
                break;
            }
        }
    }
    cfg.binds[action] = dsKey;
}

const char* Controls::actionName(ControlAction action) {
    static const char* const NAMES[ACT_COUNT] = {
        "Walk Forward",
        "Walk Backward",
        "Strafe Left",
        "Strafe Right",
        "Jump / Fly",
        "Sneak / Fly Dn",
        "Mine / Attack",
        "Place / Use",
        "Look Up",
        "Look Down",
        "Look Left",
        "Look Right",
        "Next Slot",
        "Prev Slot",
        "Drop Item",
        "Pause",
        "Debug HUD"
    };
    return (action < ACT_COUNT) ? NAMES[action] : "?";
}

const char* Controls::keyName(uint16_t dsKey) {
    switch (dsKey) {
        case KEY_UP:     return "D-Up";
        case KEY_DOWN:   return "D-Down";
        case KEY_LEFT:   return "D-Left";
        case KEY_RIGHT:  return "D-Right";
        case KEY_A:      return "A";
        case KEY_B:      return "B";
        case KEY_X:      return "X";
        case KEY_Y:      return "Y";
        case KEY_L:      return "L";
        case KEY_R:      return "R";
        case KEY_START:  return "START";
        case KEY_SELECT: return "SELECT";
        default:         return "--";
    }
}

const char* Controls::shortKeyName(uint16_t dsKey) {
    switch (dsKey) {
        case KEY_UP:     return "Up";
        case KEY_DOWN:   return "Dn";
        case KEY_LEFT:   return "Lt";
        case KEY_RIGHT:  return "Rt";
        case KEY_A:      return "A";
        case KEY_B:      return "B";
        case KEY_X:      return "X";
        case KEY_Y:      return "Y";
        case KEY_L:      return "L";
        case KEY_R:      return "R";
        case KEY_START:  return "ST";
        case KEY_SELECT: return "SL";
        default:         return "--";
    }
}

bool Controls::usesTouchControls(const GameSettings& cfg) {
    return (cfg.binds[ACT_JUMP] == 0 || cfg.binds[ACT_SNEAK] == 0);
}

namespace {
    void drawDeathMenuScreen() {
        // Dark crimson-tinted background matching the red death overlay on the top screen
        for (int y = 0; y < 192; y++) {
            const int r = 9 - (y >> 5);
            const int g = 2 - (y >> 7);
            const int b = 2 - (y >> 7);
            const u16 c = (u16)(0x8000 | (r < 2 ? 2 : r) | ((g < 1 ? 1 : g) << 5) | ((b < 1 ? 1 : b) << 10));
            u16* row = s_subBack + y * 256;
            for (int x = 0; x < 256; x++) row[x] = c;
        }
        // Subtle crimson frame header
        LceStyle::fillRect(s_subBack, 0, 0, 256, 26, LceStyle::rgb15(0x360C0C));
        LceStyle::fillRect(s_subBack, 0, 25, 256, 26, LceStyle::rgb15(0x782020));
        Font::drawCentered(s_subBack, "YOU DIED!", 128, 9, 0xFF8888, 1, true);

        // Two classic BlockCraftDS stone-gray buttons: Respawn & Title Screen
        auto drawStoneBtn = [&](int y, const char* label, bool sel) {
            const u32 fill = sel ? 0x8A92A0 : 0x72767E;
            const u32 hi   = sel ? 0xC6CEDC : 0xA2A6AE;
            const u32 lo   = sel ? 0x484E58 : 0x3C3E44;
            const u32 out  = sel ? 0xFFFF66 : 0x101216;
            LceStyle::drawRaisedBox(s_subBack, 28, y, 200, 32, fill, hi, lo, out);
            Font::drawCentered(s_subBack, label, 128, y + 12, sel ? 0xFFFF88 : 0xFFFFFF, 1, true);
        };
        drawStoneBtn(62,  "Respawn",      s_deathSel == 0);
        drawStoneBtn(106, "Title Screen", s_deathSel == 1);

        const char* tip = s_deathKeepInv ? "Keep Inventory is enabled" : "Items dropped at death spot";
        Font::drawCentered(s_subBack, tip, 128, 162, 0xD09090, 1, true);
        Font::drawCentered(s_subBack, "Tap or press A to confirm", 128, 176, 0x9E7474, 1, false);
        presentSub(false);
    }
}

void UiScreens::openDeathMenu(bool keepInventory) {
    s_deathSel = 0;
    s_deathKeepInv = keepInventory;
    drawDeathMenuScreen();
}

DeathMenuAction UiScreens::updateDeathMenu(u32 keysDown, bool touchDown, int tx, int ty) {
    if (keysDown & (KEY_UP | KEY_DOWN)) {
        s_deathSel ^= 1;
        Sfx::uiClick();
        drawDeathMenuScreen();
        return DA_NONE;
    }
    if (keysDown & KEY_A) {
        Sfx::uiClick();
        return (s_deathSel == 0) ? DA_RESPAWN : DA_TITLE_SCREEN;
    }
    if (touchDown && tx >= 28 && tx <= 228) {
        if (ty >= 62 && ty <= 94) {
            s_deathSel = 0;
            drawDeathMenuScreen();
            Sfx::uiClick();
            return DA_RESPAWN;
        }
        if (ty >= 106 && ty <= 138) {
            s_deathSel = 1;
            drawDeathMenuScreen();
            Sfx::uiClick();
            return DA_TITLE_SCREEN;
        }
    }
    return DA_NONE;
}
