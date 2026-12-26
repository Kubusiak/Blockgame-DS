#include "ui/StartupSplash.h"
#include "ui/HudOverlay.h"
#include "ui/Font.h"
#include "ui/LceStyle.h"
#include "core/Profiler.h"
#include "video/SubOam.h"
#include <nds.h>

namespace {
    void drawAuthorSplashTop(u16* topFb) {
        if (!topFb) return;
        const u16 white = RGB15(31, 31, 31) | BIT(15);
        for (int i = 0; i < 256 * 192; i++) topFb[i] = white;

        // Clean bold "Kubusiak" splash screen (placeholder until custom logo is added)
        Font::drawCentered(topFb, "Kubusiak", 129, 75, 0xC8CDD6, 3, false);
        Font::drawCentered(topFb, "Kubusiak", 128, 74, 0x202634, 3, false);
        LceStyle::fillRect(topFb, 64, 104, 192, 106, LceStyle::rgb15(0x4A9A48));
        Font::drawCentered(topFb, "PRESENTS", 128, 114, 0x626A78, 1, false);
    }

    void drawInfoBottom() {
        videoSetModeSub(MODE_5_2D | DISPLAY_BG3_ACTIVE);
        vramSetBankC(VRAM_C_SUB_BG);
        const int bgId = bgInitSub(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
        u16* fb = (u16*)bgGetGfxPtr(bgId);
        if (!fb) return;

        LceStyle::fillBackdrop(fb);
        LceStyle::drawRaisedBox(fb, 10, 10, 236, 172, 0x242730, 0x5E6474, 0x15171D);

        Font::drawCentered(fb, "BLOCKGAME", 128, 22, 0xFFFFFF, 2, true);
        Font::drawCentered(fb, "Nintendo DS Edition", 128, 42, 0x80E890, 1, true);
        LceStyle::fillRect(fb, 28, 54, 228, 55, LceStyle::rgb15(0x525868));

        Font::drawWrappedCentered(fb,
            "From-scratch 3D voxel sandbox engine built for standard 4 MB Nintendo DS hardware.",
            128, 66, 212, 0xF4F6FA);

        Font::drawWrappedCentered(fb,
            "100% CC0 Public Domain textures, sound effects, and soundtrack. See CREDITS_CC0.md.",
            128, 106, 212, 0xFFD870);

        Font::drawCentered(fb, "Loading Engine...", 128, 160, 0x98C8FF, 1, true);
    }
}

uint32_t StartupSplash::show(bool nitroOk) {
    (void)nitroOk;
    SubOam::hide();
    drawAuthorSplashTop(HudOverlay::buffer());
    drawInfoBottom();
    swiWaitForVBlank();
    return Profiler::nowTicks();
}

void StartupSplash::finish(uint32_t startTicks, uint32_t minDurationMs) {
    while (Profiler::elapsedMs(startTicks) < minDurationMs) {
        scanKeys();
        const u32 kd = keysDown();
        if (Profiler::elapsedMs(startTicks) >= 1100u && (kd & (KEY_A | KEY_START | KEY_TOUCH))) {
            break;
        }
        swiWaitForVBlank();
    }
}
