#include "ui/TitlePanorama.h"
#include "ui/HudOverlay.h"
#include "ui/Font.h"
#include "ui/LceStyle.h"
#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

namespace {
    constexpr int PANO_W = 1024;
    constexpr int PANO_H = 192;

    uint8_t* s_pixels   = nullptr;   // 192 KB true 1:1 1024x192 in-game Day/Night panorama (freed on world start -> 0 B in gameplay!)
    uint16_t s_pal[256];
    u16*     s_frameBuf = nullptr;   // 96 KB RAM backbuffer for atomic VBlank DMA (zero flicker!)
    bool     s_loaded   = false;
    bool     s_panoOk   = false;
    bool     s_isNight  = false;

    const char* const BG_SPLASHES[] = {
        "100% CC0 Assets!",
        "Built by Kubusiak!",
        "4 MB of pure joy!",
        "30 FPS locked!",
        "Now on Nintendo DS!",
        "Dual screen blocks!",
        "Pixels!",
        "Blocky!",
        "Made in C++17!",
        "Open source!",
        "Create & Survive!",
        "Dig deeper!",
        "Voxel power!",
        "Retro handheld!",
        "Zero bloat!",
        "22 kHz Piano!",
        "Explore the caves!",
        "Watch for falls!",
        "Crafting time!",
        "Random splash!"
    };
    constexpr int SPLASH_COUNT = (int)(sizeof(BG_SPLASHES) / sizeof(BG_SPLASHES[0]));

    bool shouldUseNight(PanoramaMode mode) {
        if (mode == PANO_DAY)   return false;
        if (mode == PANO_NIGHT) return true;
        const time_t now = time(nullptr);
        const struct tm* lt = localtime(&now);
        if (!lt) return false;
        return (lt->tm_hour >= 19 || lt->tm_hour < 6);
    }

    bool loadLzAsset(const char* imgPath, const char* palPath, uint8_t** outPx, size_t outSize, uint16_t* outPal) {
        FILE* fpImg = fopen(imgPath, "rb");
        FILE* fpPal = fopen(palPath, "rb");
        if (!fpImg || !fpPal) {
            if (fpImg) fclose(fpImg);
            if (fpPal) fclose(fpPal);
            return false;
        }
        fseek(fpImg, 0, SEEK_END);
        const long imgSize = ftell(fpImg);
        fseek(fpImg, 0, SEEK_SET);

        const size_t palRead = fread(outPal, 2, 256, fpPal);
        fclose(fpPal);

        uint8_t* comp = (imgSize > 0 && imgSize < 256 * 1024) ? (uint8_t*)malloc((size_t)imgSize) : nullptr;
        uint8_t* dst  = (uint8_t*)malloc(outSize);
        bool ok = false;
        if (comp && dst && palRead > 0 && fread(comp, 1, (size_t)imgSize, fpImg) == (size_t)imgSize) {
            swiDecompressLZSSWram(comp, dst);
            for (int i = 0; i < 256; i++) outPal[i] |= BIT(15);
            *outPx = dst;
            ok = true;
        } else {
            if (dst) free(dst);
        }
        fclose(fpImg);
        if (comp) free(comp);
        return ok;
    }

    void drawOutlinedCentered(u16* fb, const char* text, int cx, int y, u32 fillRgb, int scale = 1) {
        static const int8_t OFF[8][2] = { {-1,-1},{0,-1},{1,-1},{-1,0},{1,0},{-1,1},{0,1},{1,1} };
        Font::drawCentered(fb, text, cx, y + scale + 1, 0x0C0C0C, scale, false);
        for (int i = 0; i < 8; i++) {
            Font::drawCentered(fb, text, cx + OFF[i][0] * scale, y + OFF[i][1] * scale, 0x10141C, scale, false);
        }
        Font::drawCentered(fb, text, cx, y, fillRgb, scale, false);
    }

    void drawCircleButtonHint(u16* fb, int x, int y, char letter, const char* label) {
        const u16 w = LceStyle::rgb15(0xFFFFFF);
        static const uint8_t ROWS[13] = { 3, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 5, 3 };
        for (int dy = 0; dy < 13; dy++) {
            const int py = y + dy;
            if ((unsigned)py >= 192u) continue;
            const int hw = ROWS[dy];
            u16* row = fb + py * 256;
            for (int dx = -hw; dx <= hw; dx++) {
                const int px = x + 6 + dx;
                if ((unsigned)px < 256u) row[px] = w;
            }
        }
        char ch[2] = { letter, '\0' };
        Font::draw(fb, ch, x + 4, y + 3, 0x141418, 1, false);
        Font::draw(fb, label, x + 17, y + 3, 0xF4F6FA, 1, true);
    }

    // Simple smooth scrolling voxel-horizon sky backdrop (0 external copyrighted images!)
    void renderSkyBackdrop(u16* dst, int scrollX, bool night) {
        const int sx = scrollX & 511;
        for (int y = 0; y < PANO_H; y++) {
            u16* row = dst + y * 256;
            // Sky gradient
            int r, g, b;
            if (night) {
                r = 2 + (y >> 5);
                g = 3 + (y >> 5);
                b = 8 + (y >> 4);
            } else {
                r = 12 + (y >> 4);
                g = 20 + (y >> 5);
                b = 30;
            }
            if (r > 31) r = 31;
            if (g > 31) g = 31;
            if (b > 31) b = 31;
            const u16 skyC = (u16)(0x8000 | r | (g << 5) | (b << 10));
            for (int x = 0; x < 256; x++) row[x] = skyC;
        }

        // Stars at night or fluffy drifting voxel clouds during day
        if (night) {
            static const uint16_t STAR_POS[18][2] = {
                {24,18},{72,34},{118,14},{168,28},{220,20},{288,36},{340,16},{410,30},{476,22},
                {48,54},{142,48},{256,52},{312,44},{388,58},{448,42},{94,68},{196,64},{366,70}
            };
            const u16 sc = RGB15(28, 29, 31) | BIT(15);
            for (int i = 0; i < 18; i++) {
                const int px = (STAR_POS[i][0] - (sx >> 1)) & 511;
                if (px < 254) {
                    const int py = STAR_POS[i][1];
                    dst[py * 256 + px] = sc;
                    dst[py * 256 + px + 1] = sc;
                }
            }
        } else {
            static const uint16_t CLOUDS[6][3] = {
                {20, 22, 48}, {130, 38, 60}, {245, 18, 44}, {330, 44, 56}, {420, 26, 52}, {485, 50, 38}
            };
            const u16 cHi = RGB15(31, 31, 31) | BIT(15);
            const u16 cLo = RGB15(26, 28, 30) | BIT(15);
            for (int i = 0; i < 6; i++) {
                const int cx = (CLOUDS[i][0] - (sx >> 1)) & 511;
                const int cy = CLOUDS[i][1];
                const int cw = CLOUDS[i][2];
                for (int dx = 0; dx < cw; dx++) {
                    const int px = (cx + dx) & 511;
                    if (px >= 256) continue;
                    for (int dy = 0; dy < 10; dy++) {
                        dst[(cy + dy) * 256 + px] = (dy < 7) ? cHi : cLo;
                    }
                }
            }
        }

        // Layered blocky voxel hills & sea horizon (smooth parallax)
        const u16 hillFar  = night ? (RGB15(4, 7, 10) | BIT(15))   : (RGB15(10, 18, 12) | BIT(15));
        const u16 hillNear = night ? (RGB15(3, 8, 5) | BIT(15))    : (RGB15(8, 20, 7) | BIT(15));
        const u16 hillDirt = night ? (RGB15(5, 4, 3) | BIT(15))    : (RGB15(13, 9, 6) | BIT(15));
        const u16 seaCol   = night ? (RGB15(2, 5, 11) | BIT(15))   : (RGB15(6, 15, 27) | BIT(15));

        for (int x = 0; x < 256; x++) {
            const int wxFar  = (x + (sx >> 1)) & 511;
            const int wxNear = (x + sx) & 511;
            const int hFar   = 118 + (((wxFar >> 4) * 7 + ((wxFar >> 5) * 13)) % 18) - 9;
            const int hNear  = 140 + ((((wxNear >> 3) * 11) ^ ((wxNear >> 4) * 5)) & 15) - 6;

            for (int y = hFar; y < 192; y++) dst[y * 256 + x] = hillFar;
            for (int y = 152; y < 192; y++)  dst[y * 256 + x] = seaCol;
            for (int y = hNear; y < 192; y++) {
                dst[y * 256 + x] = (y < hNear + 6) ? hillNear : hillDirt;
            }
        }
    }
}

bool TitlePanorama::load(PanoramaMode mode) {
    unload();
    s_isNight  = shouldUseNight(mode);
    const char* imgPath = s_isNight ? "nitro:/gfx/pano_night.img.bin" : "nitro:/gfx/pano_day.img.bin";
    const char* palPath = s_isNight ? "nitro:/gfx/pano_night.pal.bin" : "nitro:/gfx/pano_day.pal.bin";
    s_frameBuf = (u16*)malloc(256 * PANO_H * sizeof(u16));
    s_panoOk   = loadLzAsset(imgPath, palPath, &s_pixels, PANO_W * PANO_H, s_pal);
    s_loaded   = (s_frameBuf != nullptr);
    return s_loaded;
}

void TitlePanorama::unload() {
    if (s_pixels)   { free(s_pixels);   s_pixels   = nullptr; }
    if (s_frameBuf) { free(s_frameBuf); s_frameBuf = nullptr; }
    s_panoOk = false;
    s_loaded = false;
}

bool TitlePanorama::isLoaded() {
    return s_loaded;
}

const char* TitlePanorama::pickRandomSplash(uint32_t seed) {
    return BG_SPLASHES[seed % (uint32_t)SPLASH_COUNT];
}

void TitlePanorama::fillNetherBackdrop(u16* dst, int scrollX) {
    if (!dst) return;
    // Clean dark blocky slate backdrop with subtle parallax bricks (0 external copyrighted images!)
    const int sx = (scrollX >> 1) & 31;
    for (int y = 0; y < PANO_H; y++) {
        const int rowShift = ((y >> 4) & 1) ? 16 : 0;
        const bool mortarY = ((y & 15) == 0);
        const int baseR = 6 + (y >> 5);
        const int baseG = 4 + (y >> 6);
        const int baseB = 5 + (y >> 5);
        u16* row = dst + y * 256;
        for (int x = 0; x < 256; x++) {
            const bool mortarX = (((x + sx + rowShift) & 31) == 0);
            const int d = (mortarY || mortarX) ? -2 : ((((x + sx) ^ y) & 3) == 0 ? 1 : 0);
            const int r = (baseR + d) < 1 ? 1 : (baseR + d);
            const int g = (baseG + d) < 1 ? 1 : (baseG + d);
            const int b = (baseB + d) < 1 ? 1 : (baseB + d);
            row[x] = (u16)(0x8000 | r | (g << 5) | (b << 10));
        }
    }
}

void TitlePanorama::renderFrame(int scrollX, int animTick, const char* splashText, bool showPromptBar, bool showBackHint) {
    u16* fb = HudOverlay::buffer();
    if (!fb) return;
    u16* dst = s_frameBuf ? s_frameBuf : fb;

    // 1. Seamless 360-deg scrolling real in-game Day/Night panorama (fallback to procedural sky if NitroFS missing)
    if (s_panoOk && s_pixels) {
        const int sx = scrollX & (PANO_W - 1);
        for (int y = 0; y < PANO_H; y++) {
            const uint8_t* srcRow = s_pixels + y * PANO_W;
            u16* dstRow = dst + y * 256;
            const int firstRun = (PANO_W - sx >= 256) ? 256 : (PANO_W - sx);
            for (int x = 0; x < firstRun; x++) dstRow[x] = s_pal[srcRow[sx + x]];
            for (int x = firstRun; x < 256; x++) dstRow[x] = s_pal[srcRow[x - firstRun]];
        }
    } else {
        renderSkyBackdrop(dst, scrollX, s_isNight);
    }

    // 2. Bold outlined BLOCKCRAFTDS title (placeholder until custom logo is supplied)
    drawOutlinedCentered(dst, "BLOCKCRAFTDS", 128, 36, 0xEAECEF, 3);
    drawOutlinedCentered(dst, "BY KUBUSIAK", 128, 68, 0x98F098, 1);

    // 3. Pulsing yellow Splash Text
    if (splashText && splashText[0]) {
        const int phase = animTick & 31;
        const int dist  = (phase < 16) ? phase : (32 - phase);
        const int yOff  = (dist >= 10) ? -1 : 0;
        const u32 col   = (dist >= 11) ? 0xFFFF88 : ((dist >= 5) ? 0xFFFF30 : 0xFFE810);
        const int len   = (int)strlen(splashText);
        const int scale = (len <= 17) ? 2 : 1;
        const int baseY = (scale == 2) ? 106 : 110;
        Font::drawCentered(dst, splashText, 129, baseY + yOff + 1, 0x3A3400, scale, false);
        Font::drawCentered(dst, splashText, 128, baseY + yOff,     col,      scale, false);
    }

    // 4. Translucent dark bottom bar on Main Menu & sub-pages: "(A) Select" / "(B) Back"
    if (showPromptBar) {
        for (int y = 166; y < 192; y++) {
            u16* row = dst + y * 256;
            for (int x = 0; x < 256; x++) {
                const u16 c = row[x];
                const int r = ((c & 31) * 5) >> 4;
                const int g = (((c >> 5) & 31) * 5) >> 4;
                const int b = (((c >> 10) & 31) * 5) >> 4;
                row[x] = (u16)(0x8000 | r | (g << 5) | (b << 10));
            }
        }
        if (showBackHint) {
            drawCircleButtonHint(dst, 56,  173, 'A', "Select");
            drawCircleButtonHint(dst, 142, 173, 'B', "Back");
        } else {
            drawCircleButtonHint(dst, 94, 173, 'A', "Select");
        }
    }

    // 5. Atomic VBlank DMA into BG3 VRAM -> 0% flicker, 0% tearing!
    if (s_frameBuf) {
        DC_FlushRange(s_frameBuf, 256 * PANO_H * sizeof(u16));
        swiWaitForVBlank();
        dmaCopy(s_frameBuf, fb, 256 * PANO_H * sizeof(u16));
    }
}
