#include "video/SubOam.h"

namespace {
    bool s_inited = false;
    u16* s_gfxFrame = nullptr;   // 32x32 16-color (512 B)
    u16* s_gfxArrow = nullptr;   // 16x16 16-color (128 B)
    u16* s_gfxTab   = nullptr;   // 32x8  16-color (128 B)
    u16* s_gfxBadge = nullptr;   // 8x8   16-color ( 32 B)

    // Authentic New Nintendo 3DS Edition positions:
    //   - Top 9-slot Hotbar anchored at y = 1..33 (green selection frame!)
    //   - Parchment Minimap inner area: x = 20..136 (116 px), y = 68..178 (110 px) -> center (78, 123)
    const int HOTBAR_FRAME_Y = 1;
    const int HOTBAR_STRIDE  = 28;
    const int MAP_ARROW_X    = 78 - 8;
    const int MAP_ARROW_Y    = 123 - 8;
    const int SNEAK_BADGE_X  = 236;
    const int SNEAK_BADGE_Y  = 41;

    void loadPalette() {
        SPRITE_PALETTE_SUB[0] = 0;
        SPRITE_PALETTE_SUB[1] = RGB15(2, 6, 2);
        SPRITE_PALETTE_SUB[2] = RGB15(31, 31, 31);
        SPRITE_PALETTE_SUB[3] = RGB15(10, 29, 10);   // New 3DS vibrant green hotbar highlight!
        SPRITE_PALETTE_SUB[4] = RGB15(4, 20, 4);
        SPRITE_PALETTE_SUB[5] = RGB15(10, 31, 10);
        SPRITE_PALETTE_SUB[6] = RGB15(2, 14, 2);
        SPRITE_PALETTE_SUB[7] = RGB15(12, 29, 14);
    }

    void setTilePx(u16* gfx, int widthPx, int x, int y, u8 colorIdx) {
        const int tilesPerRow = widthPx >> 3;
        const int tileIdx = (y >> 3) * tilesPerRow + (x >> 3);
        const int tx = x & 7, ty = y & 7;
        const int hw = tileIdx * 16 + ty * 2 + (tx >> 2);
        const int sh = (tx & 3) * 4;
        gfx[hw] = (u16)((gfx[hw] & ~(0xFu << sh)) | ((u16)(colorIdx & 0xFu) << sh));
    }

    void buildSprites() {
        dmaFillWords(0, s_gfxFrame, 32 * 32 / 2);
        for (int y = 0; y < 32; y++) {
            for (int x = 0; x < 32; x++) {
                const int dL = x, dR = 31 - x, dT = y, dB = 31 - y;
                const int dX = dL < dR ? dL : dR;
                const int dY = dT < dB ? dT : dB;
                const int d  = dX < dY ? dX : dY;
                if (d >= 4) continue;
                if ((dL == 0 || dR == 0) && (dT == 0 || dB == 0)) continue;
                u8 c = (d == 0 || d == 3) ? 1 : (d == 1 ? ((dT == 1 || dL == 1) ? 2 : 3) : ((dT == 2 || dL == 2) ? 3 : 4));
                setTilePx(s_gfxFrame, 32, x, y, c);
            }
        }

        static const char* const ARROW[16] = {
            "................",
            ".......11.......",
            "......1221......",
            "......1221......",
            ".....122221.....",
            ".....122221.....",
            "....12222221....",
            "....12222221....",
            "...1222222221...",
            "...1222112221...",
            "..12211..11221..",
            "..121......121..",
            "..11........11..",
            "................",
            "................",
            "................"
        };
        dmaFillWords(0, s_gfxArrow, 16 * 16 / 2);
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++)
                if (ARROW[y][x] == '1') setTilePx(s_gfxArrow, 16, x, y, 1);
                else if (ARROW[y][x] == '2') setTilePx(s_gfxArrow, 16, x, y, 2);

        dmaFillWords(0, s_gfxTab, 32 * 8 / 2);
        for (int x = 1; x < 31; x++) {
            setTilePx(s_gfxTab, 32, x, 1, 7);
            setTilePx(s_gfxTab, 32, x, 2, 5);
            setTilePx(s_gfxTab, 32, x, 3, 6);
        }

        static const char* const DOT[8] = {
            "..1111..", ".165561.", "16525561", "15555551",
            "15555551", "16555561", ".165561.", "..1111.."
        };
        dmaFillWords(0, s_gfxBadge, 8 * 8 / 2);
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++)
                if (DOT[y][x] >= '1' && DOT[y][x] <= '6') setTilePx(s_gfxBadge, 8, x, y, (u8)(DOT[y][x] - '0'));
    }
}

void SubOam::init() {
    vramSetBankI(VRAM_I_SUB_SPRITE);
    if (!s_inited) {
        oamInit(&oamSub, SpriteMapping_1D_32, false);
        s_gfxFrame = oamAllocateGfx(&oamSub, SpriteSize_32x32, SpriteColorFormat_16Color);
        s_gfxArrow = oamAllocateGfx(&oamSub, SpriteSize_16x16, SpriteColorFormat_16Color);
        s_gfxTab   = oamAllocateGfx(&oamSub, SpriteSize_32x8,  SpriteColorFormat_16Color);
        s_gfxBadge = oamAllocateGfx(&oamSub, SpriteSize_8x8,   SpriteColorFormat_16Color);
        buildSprites();
        s_inited = true;
    }
    loadPalette();
}

void SubOam::enable() {
    init();
    REG_DISPCNT_SUB |= DISPLAY_SPR_ACTIVE | DISPLAY_SPR_1D;
}

void SubOam::updateGameplay(int selectedSlot, int yawBrads, bool minimapOn, bool sneaking) {
    if (!s_inited) init();
    if (selectedSlot < 0) selectedSlot = 0;
    if (selectedSlot > 8) selectedSlot = 8;

    oamSet(&oamSub, 0, selectedSlot * HOTBAR_STRIDE, HOTBAR_FRAME_Y, 0, 0,
           SpriteSize_32x32, SpriteColorFormat_16Color, s_gfxFrame, -1, false, false, false, false, false);

    // Camera yawBrads = 0 faces -Z (North = up on minimap); increasing yaw turns clockwise.
    oamRotateScale(&oamSub, 0, (s16)(-yawBrads), intToFixed(1, 8), intToFixed(1, 8));
    oamSet(&oamSub, 1, MAP_ARROW_X, MAP_ARROW_Y, 0, 0,
           SpriteSize_16x16, SpriteColorFormat_16Color, s_gfxArrow, 0, false, !minimapOn, false, false, false);

    oamSet(&oamSub, 2, 0, 0, 0, 0,
           SpriteSize_32x8, SpriteColorFormat_16Color, s_gfxTab, -1, false, true, false, false, false);

    oamSet(&oamSub, 3, SNEAK_BADGE_X, SNEAK_BADGE_Y, 0, 0,
           SpriteSize_8x8, SpriteColorFormat_16Color, s_gfxBadge, -1, false, !sneaking, false, false, false);

    oamUpdate(&oamSub);
}

void SubOam::hide() {
    if (s_inited) {
        oamClear(&oamSub, 0, 0);
        oamUpdate(&oamSub);
    }
    REG_DISPCNT_SUB &= ~DISPLAY_SPR_ACTIVE;
}
