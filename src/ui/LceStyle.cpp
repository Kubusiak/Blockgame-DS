#include "ui/LceStyle.h"
#include "ui/Font.h"
#include "core/Rng.h"
#include <stdio.h>

void LceStyle::fillRect(u16* fb, int x0, int y0, int x1, int y1, u16 col) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > 256) x1 = 256;
    if (y1 > 192) y1 = 192;
    for (int y = y0; y < y1; y++) {
        u16* row = fb + y * 256;
        for (int x = x0; x < x1; x++) row[x] = col;
    }
}

void LceStyle::fillBackdrop(u16* fb) {
    // Subtle dark textured LCE slate-dirt tiled backdrop (16x16 texels scaled 2x2)
    for (int y = 0; y < 192; y++) {
        u16* row = fb + y * 256;
        const int ty = (y >> 1) & 15;
        for (int x = 0; x < 256; x++) {
            const int tx = (x >> 1) & 15;
            const uint32_t h = Rng::hash2D(tx, ty, 0x4C4345u) & 3u;
            const int v = 5 + (int)h;   // dark rich charcoal-brown
            row[x] = (u16)(0x8000 | (v + 1) | (v << 5) | (v << 10));
        }
    }
}

void LceStyle::drawRaisedBox(u16* fb, int x, int y, int w, int h, u32 fillRgb, u32 hiRgb, u32 shRgb, u32 borderRgb) {
    fillRect(fb, x, y, x + w, y + h, rgb15(borderRgb));
    fillRect(fb, x + 1, y + 1, x + w - 1, y + h - 1, rgb15(fillRgb));
    fillRect(fb, x + 1, y + 1, x + w - 2, y + 2, rgb15(hiRgb));
    fillRect(fb, x + 1, y + 1, x + 2, y + h - 2, rgb15(hiRgb));
    fillRect(fb, x + 2, y + h - 2, x + w - 1, y + h - 1, rgb15(shRgb));
    fillRect(fb, x + w - 2, y + 2, x + w - 1, y + h - 1, rgb15(shRgb));
}

void LceStyle::drawRecessedBox(u16* fb, int x, int y, int w, int h, u32 fillRgb, u32 shRgb, u32 hiRgb) {
    fillRect(fb, x, y, x + w, y + h, rgb15(fillRgb));
    fillRect(fb, x, y, x + w - 1, y + 1, rgb15(shRgb));
    fillRect(fb, x, y, x + 1, y + h - 1, rgb15(shRgb));
    fillRect(fb, x + 1, y + h - 1, x + w, y + h, rgb15(hiRgb));
    fillRect(fb, x + w - 1, y + 1, x + w, y + h, rgb15(hiRgb));
}

void LceStyle::drawButton(u16* fb, int x, int y, int w, int h, const char* label, BtnStyle style) {
    u32 fill = 0x747884, hi = 0xA8ACB8, sh = 0x484B54, txt = 0xFFFFFF;
    if (style == BTN_FOCUSED) {
        fill = 0x6278A8; hi = 0xFFF6A8; sh = 0x38486E; txt = 0xFFFF80;
    } else if (style == BTN_DISABLED) {
        fill = 0x4A4E58; hi = 0x666A74; sh = 0x2E3038; txt = 0x90949E;
    } else if (style == BTN_GREEN) {
        fill = 0x3C8E42; hi = 0x84E88A; sh = 0x225426; txt = 0xFFFFFF;
    } else if (style == BTN_DANGER) {
        fill = 0x9C4242; hi = 0xE08080; sh = 0x582020; txt = 0xFFFFFF;
    }
    drawRaisedBox(fb, x, y, w, h, fill, hi, sh);
    Font::drawCentered(fb, label, x + w / 2, y + (h - 7) / 2, txt);
}

void LceStyle::drawTopNavTabs(u16* fb, int activeTab) {
    static const char* const NAMES[4] = { "Map", "Inv", "Craft", "Menu" };
    fillRect(fb, 0, 0, 256, 24, rgb15(0x202226));
    drawRaisedBox(fb, 0, 23, 256, 169, 0x3A3D45, 0x585C66, 0x222429);
    for (int i = 0; i < 4; i++) {
        const int x = i * 64;
        if (i == activeTab) {
            drawRaisedBox(fb, x, 0, 64, 24, 0xC6C6C6, 0xFFFFFF, 0x707070, 0x181818);
            fillRect(fb, x + 1, 22, x + 63, 24, rgb15(0xC6C6C6));
            if (i != 0) fillRect(fb, x + 16, 20, x + 48, 22, rgb15(0x52E05A));
            Font::drawCentered(fb, NAMES[i], x + 32, 7, 0xFFFFFF);
        } else {
            drawRaisedBox(fb, x, 2, 64, 22, 0x6E7078, 0x9498A2, 0x45474F, 0x181818);
            Font::drawCentered(fb, NAMES[i], x + 32, 8, 0xE0E0E0);
        }
    }
}

void LceStyle::drawSelectionBorder(u16* fb, int sx, int sy, u32 hiRgb, u32 mainRgb) {
    const u16 dark = rgb15(0x141518);
    const u16 hi   = rgb15(hiRgb);
    const u16 col  = rgb15(mainRgb);
    const int x0 = sx - 2, y0 = sy - 2, x1 = sx + 26, y1 = sy + 26;
    fillRect(fb, x0 - 1, y0 - 1, x1 + 1, y0, dark);
    fillRect(fb, x0 - 1, y1,     x1 + 1, y1 + 1, dark);
    fillRect(fb, x0 - 1, y0,     x0,     y1, dark);
    fillRect(fb, x1,     y0,     x1 + 1, y1, dark);
    fillRect(fb, x0, y0, x1, y0 + 2, hi);
    fillRect(fb, x0, y0, x0 + 2, y1, hi);
    fillRect(fb, x0, y1 - 2, x1, y1, col);
    fillRect(fb, x1 - 2, y0, x1, y1, col);
}

void LceStyle::drawItemCount(u16* fb, int slotX, int slotY, int count) {
    if (count <= 1) return;
    char buf[12];
    snprintf(buf, sizeof(buf), "%d", count);
    const int w = Font::width(buf, 1);
    Font::draw(fb, buf, slotX + 24 - w, slotY + 17, 0xFFFFFF, 1, true);
}
