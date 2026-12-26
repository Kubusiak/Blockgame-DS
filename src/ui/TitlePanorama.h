#ifndef UI_TITLEPANORAMA_H
#define UI_TITLEPANORAMA_H

#include <nds.h>
#include <stdint.h>

enum PanoramaMode : uint8_t {
    PANO_AUTO  = 0,   // Uses DS RTC clock: Day 06:00..18:59, Night 19:00..05:59
    PANO_DAY   = 1,
    PANO_NIGHT = 2
};

// Official TU5 handheld console scrolling title panorama (day/night variants)
// + transparent cracked-stone BlockCraftDS / NINTENDO DS EDITION logo + classic pulsing yellow splash texts
// + scrolling dark crimson Nether bottom-screen backdrop.
// ALL buffers allocated ONLY while on Title Screen and freed in unload() -> 0 B RAM in gameplay!
namespace TitlePanorama {
    bool load(PanoramaMode mode);
    void unload();
    bool isLoaded();

    // Picks a random authentic BlockCraftDS / LCE TU5 yellow splash text
    const char* pickRandomSplash(uint32_t seed);

    // Renders top screen (TU5 panorama + BlockCraftDS DS logo + pulsing splash + optional translucent bottom prompt bar)
    // using an off-screen RAM backbuffer + atomic VBlank DMA (100% flicker-free!).
    void renderFrame(int scrollX, int animTick, const char* splashText, bool showPromptBar, bool showBackHint);

    // Fills a 256x192 bottom-screen buffer with the scrolling warm dark Nether cavern backdrop.
    void fillNetherBackdrop(u16* dst, int scrollX);
}

#endif
