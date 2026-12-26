#ifndef UI_SKINMANAGER_H
#define UI_SKINMANAGER_H

#include <nds.h>
#include <stdint.h>

struct GameSettings;

// Complete official handheld console TU5 Default Skin Pack (8 Steve skins).
// Stored in NitroFS (nitro:/gfx/skins/skin_0..7.*) -> 0 extra RAM & 0 extra VRAM during gameplay!
namespace SkinManager {
    constexpr int BUILTIN_COUNT = 4;
    constexpr int MAX_CUSTOM    = 8;
    constexpr int MAX_SKINS     = BUILTIN_COUNT + MAX_CUSTOM;

    // Scans /Blockgame/skins/ on SD card for custom BlockCraftDS .png skins (64x64 or 64x32).
    void init();
    void invalidateCache();
    int  count();

    const char* name(int skinId);
    const char* subtitle(int skinId);

    // Loads any built-in or SD custom skin into a 64x64 RGB256 buffer (outPx[4096], outPal[256]).
    bool loadSkinBuffers(int skinId, uint8_t* outPx, uint16_t* outPal);

    // Draw a pixel-accurate front full-body preview (16x32 BlockCraftDS px * scale) from the skin texture.
    void drawFullBody(u16* fb, int centerX, int topY, int scale, int skinId);

    // Draw a crisp square face + hat overlay icon (e.g., 16x16) for buttons and the Skins grid.
    void drawFaceIcon(u16* fb, int dstX, int dstY, int sizePx, int skinId);

    // Persist/restore user preferences on /Blockgame/options.dat.
    void loadSettings(GameSettings& cfg);
    void saveSettings(const GameSettings& cfg);
}

#endif
