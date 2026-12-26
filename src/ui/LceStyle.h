#ifndef UI_LCESTYLE_H
#define UI_LCESTYLE_H

#include <nds.h>

// Shared Legacy Console Edition / New Nintendo 3DS Edition UI drawing primitives.
namespace LceStyle {
    enum BtnStyle { BTN_NORMAL = 0, BTN_FOCUSED, BTN_DISABLED, BTN_GREEN, BTN_DANGER };

    inline u16 rgb15(u32 rgb) {
        return (u16)(0x8000 | ((rgb >> 19) & 31) | (((rgb >> 11) & 31) << 5) | (((rgb >> 3) & 31) << 10));
    }

    void fillRect(u16* fb, int x0, int y0, int x1, int y1, u16 col);
    void fillBackdrop(u16* fb);
    void drawRaisedBox(u16* fb, int x, int y, int w, int h, u32 fillRgb, u32 hiRgb, u32 shRgb, u32 borderRgb = 0x141518);
    void drawRecessedBox(u16* fb, int x, int y, int w, int h, u32 fillRgb, u32 shRgb = 0x202226, u32 hiRgb = 0x8A8E9A);
    void drawButton(u16* fb, int x, int y, int w, int h, const char* label, BtnStyle style);
    void drawTopNavTabs(u16* fb, int activeTab);   // 0=Map, 1=Inv, 2=Craft, 3=Menu
    void drawSelectionBorder(u16* fb, int sx, int sy, u32 hiRgb, u32 mainRgb);
    void drawItemCount(u16* fb, int slotX, int slotY, int count);
}

#endif
