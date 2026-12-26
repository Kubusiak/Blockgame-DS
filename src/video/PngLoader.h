#ifndef VIDEO_PNGLOADER_H
#define VIDEO_PNGLOADER_H

#include <stddef.h>
#include <stdint.h>

namespace PngLoader {
    // Decodes any standard PNG (RGBA/RGB/Indexed/Gray, 1/2/4/8-bit, all 5 filters, zlib/DEFLATE)
    // from SD card directly into a Nintendo DS GL_RGB256 buffer (outPx[dstW*dstH], outPal[256]).
    // - Palette index 0 is ALWAYS reserved for 0x7C1F (hardware transparent).
    // - Classic 64x32 BlockCraftDS skins into 64x64 target are placed cleanly into top half (y=0..31).
    // - If outIsGrayscaleTile0 != nullptr, sets true if top-left 16x16 tile is grayscale (BlockCraftDS grass/leaves).
    // - Zero permanent RAM: all temporary buffers are freed before returning.
    bool loadToRgb256(const char* path, int dstW, int dstH,
                      uint8_t* outPx, uint16_t* outPal,
                      bool allowTransparent, bool* outIsGrayscaleTile0 = nullptr);

    // Decodes a PNG into an RGBA8888 buffer (dstW * dstH * 4 bytes) for resource-pack atlas compositing.
    // - If cropTopSquare is true and srcH > srcW (animated BlockCraftDS strip e.g. 16x512 water_still.png),
    //   extracts the top srcW x srcW frame cleanly before scaling to dstW x dstH!
    // - If cropTopHalf is true and srcW == 64 && srcH == 64 && dstW == 64 && dstH == 32 (modern 64x64 zombie/piglin),
    //   extracts the top 64x32 half cleanly without squishing!
    bool decodeToRgba(const char* path, int dstW, int dstH, uint8_t* outRgba,
                      bool cropTopSquare = false, bool cropTopHalf = false);

    // Quantizes an RGBA8888 canvas (w * h * 4 bytes) into a DS GL_RGB256 buffer (pal[0] = 0x7C1F).
    bool quantizeRgbaToRgb256(const uint8_t* rgba, int w, int h,
                              uint8_t* outPx, uint16_t* outPal, bool allowTransparent);

    // Resource Pack discovery & runtime selection (/Blockgame/textures/).
    // Index 0 is ALWAYS "Default" (built-in CC0 textures). Up to 15 custom packs from SD.
    constexpr int MAX_RESOURCE_PACKS = 16;
    void        scanResourcePacks();
    void        loadSavedResourcePack();
    void        saveActiveResourcePack();
    int         resourcePackCount();
    int         activeResourcePackIndex();
    bool        setActiveResourcePack(int idx);
    const char* resourcePackName(int idx);
    const char* resourcePackSubtitle(int idx);

    // Returns the active pack's folder containing block/, item/, entity/, gui/ (false if Default or classic-sheet-only).
    bool findResourcePackRoot(char* outTexRoot, size_t cap);

    // Returns the active pack's directory for single-sheet overrides like terrain.png/items.png/hud_icons.png (false if Default).
    bool getActiveSheetDir(char* outDir, size_t cap);
}

#endif
