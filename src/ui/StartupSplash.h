#ifndef UI_STARTUPSPLASH_H
#define UI_STARTUPSPLASH_H

#include <stdint.h>

// Classic BlockCraftDS Studios boot splash screen (top: compressed built-in CC0 logo,
// bottom: legal disclaimer & credits rendered in BlockCraftDS pixel font).
namespace StartupSplash {
    // Draws the BlockCraftDS logo on the top screen and the BlockCraftDS-font disclaimer on the bottom screen.
    // Returns the start tick (from Profiler::nowTicks()) so background init can overlap the splash!
    uint32_t show(bool nitroOk);

    // Waits until minimum display time has elapsed (or user presses A/START/Touch after 1s) and cleans up.
    void finish(uint32_t startTicks, uint32_t minDurationMs = 2600);
}

#endif
