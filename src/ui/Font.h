#ifndef UI_FONT_H
#define UI_FONT_H

#include <nds.h>

// Crisp 5x7 ASCII bitmap font with drop shadow, scaling, and word-wrapping (zero external files).
namespace Font {
    int  width(const char* text, int scale = 1);
    void draw(u16* fb, const char* text, int x, int y, u32 rgb, int scale = 1, bool shadow = true);
    void drawCentered(u16* fb, const char* text, int cx, int y, u32 rgb, int scale = 1, bool shadow = true);
    void drawWrappedCentered(u16* fb, const char* text, int cx, int yStart, int maxWidth, u32 rgb);
}

#endif
