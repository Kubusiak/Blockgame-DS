#ifndef UI_HUDOVERLAY_H
#define UI_HUDOVERLAY_H

#include <nds.h>

class Player;
class World;
struct GameSettings;

enum FieldTipId : uint8_t {
    TIP_HUNGER = 0,
    TIP_LOW_HP,
    TIP_NIGHT,
    TIP_WOOD_CRAFT,
    TIP_VILLAGE,
    TIP_STRUCTURE,
    TIP_CAVE,
    TIP_SWIM,
    TIP_DOG,
    FIELD_TIP_COUNT
};

// Top-screen transparent 16-bit BG3 layer (VRAM Bank B, over 3D BG0):
//   - Crisp crosshair
//   - Hearts, Armor, Hunger, Air & XP bar
//   - Distinct Blockgame Field Guide contextual tip cards (emerald-accented obsidian cards with 3D item icons!)
//   - Toggleable F3 diagnostics overlay (Debug HUD key)
namespace HudOverlay {
    void init();
    void reloadIcons();
    void clear();
    void drawTitleHeader(const char* splashText);
    void drawDeathScreen(const Player& player);
    void resetTips();
    void triggerFieldTip(FieldTipId id, bool enabled);
    void showNoticeCard(uint8_t iconItem, const char* title, const char* line1, const char* line2, int durationTicks = 75);
    void tickTip(bool dismissPressed, bool suppressForDebug);
    bool isTipActive();
    void updateGameplay(const Player& player, const World& world, const GameSettings& cfg, bool forceRedraw = false);
    u16* buffer();
}

#endif
