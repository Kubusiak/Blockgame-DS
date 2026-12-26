#ifndef UI_UISCREENS_H
#define UI_UISCREENS_H

#include <nds.h>
#include <stdint.h>
#include "world/WorldGen.h"
#include "ui/TitlePanorama.h"

class World;
class Player;
class Inventory;

enum ControlScheme : uint8_t {
    CTRL_STYLUS = 0,   // D-Pad Move + Stylus Drag Look (X/Y Pitch, A Jump, B Sneak)
    CTRL_ABXY_A = 1,   // D-Pad Move + ABXY Camera Look (Touch Jump/Sneak + Auto-Jump)
    CTRL_ABXY_B = 2    // D-Pad Walk/Turn + X/B Pitch (A Jump, Y Sneak)
};

enum ControlAction : uint8_t {
    ACT_WALK_FWD = 0,
    ACT_WALK_BACK,
    ACT_STRAFE_LEFT,
    ACT_STRAFE_RIGHT,
    ACT_JUMP,
    ACT_SNEAK,
    ACT_MINE,
    ACT_USE,
    ACT_LOOK_UP,
    ACT_LOOK_DOWN,
    ACT_LOOK_LEFT,
    ACT_LOOK_RIGHT,
    ACT_NEXT_SLOT,
    ACT_PREV_SLOT,
    ACT_DROP_ITEM,
    ACT_PAUSE,
    ACT_DEBUG_HUD,
    ACT_COUNT
};

struct GameSettings {
    bool          creative       = false;
    bool          bonusChest     = false;
    WorldSize     worldSize      = WS_CLASSIC_128;
    WorldType     worldType      = WT_DEFAULT;
    int           viewRadius     = 4;       // 1=Tiny(12b), 2=Short(16b), 3=Normal(24b), 4=Far(32b)
    bool          showPrompts    = true;
    bool          showMinimap    = true;
    bool          showTips       = true;
    bool          showDebug      = false;
    bool          noDamage       = false;
    bool          keepInventory  = true;
    bool          musicEnabled   = true;
    bool          sfxEnabled     = true;
    PanoramaMode  panoMode       = PANO_AUTO;
    ControlScheme controlScheme  = CTRL_STYLUS;
    uint8_t       sensitivity    = 1;       // 0=Low, 1=Medium, 2=High
    bool          invertY        = false;
    bool          autoJump       = false;
    uint16_t      binds[ACT_COUNT] = {
        KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT,
        KEY_A, KEY_B, KEY_R, KEY_L,
        KEY_X, KEY_Y, 0, 0,
        0, 0, 0, KEY_START, KEY_SELECT
    };
    int           skinId         = 0;       // 0..3 built-in CC0 + up to 8 SD custom skins
    uint32_t      seed           = 17078082u;
};

namespace Controls {
    void        applyPreset(GameSettings& cfg, ControlScheme scheme);
    void        bindOrSwap(GameSettings& cfg, ControlAction action, uint16_t dsKey);
    const char* actionName(ControlAction action);
    const char* keyName(uint16_t dsKey);
    const char* shortKeyName(uint16_t dsKey);
    bool        usesTouchControls(const GameSettings& cfg);
}

enum BottomTab : uint8_t {
    TAB_MAP     = 0,
    TAB_INV     = 1,
    TAB_CRAFT   = 2,
    TAB_MENU    = 3,
    TAB_CHEST   = 4,
    TAB_FURNACE = 5,
    TAB_DEBUG   = 6,
    TAB_ACHIEVEMENTS = 7,
    TAB_OPTIONS = 8
};

enum TitleAction : uint8_t {
    TA_NONE = 0,
    TA_CREATE_WORLD,
    TA_LOAD_WORLD
};

enum DeathMenuAction : uint8_t {
    DA_NONE = 0,
    DA_RESPAWN,
    DA_TITLE_SCREEN
};

enum GameplayUiAction : uint8_t {
    GA_NONE = 0,
    GA_DROP_HELD,
    GA_TOGGLE_SNEAK,
    GA_TOGGLE_DEBUG,
    GA_DEBUG_TOGGLE_MODE,
    GA_DEBUG_TOGGLE_TIME,
    GA_DEBUG_WARP_NETHER,
    GA_DEBUG_HEAL,
    GA_SETTINGS_CHANGED,
    GA_SAVE_WORLD,
    GA_EXIT_TO_TITLE,
    GA_EXIT_NO_SAVE
};

namespace UiScreens {
    void init();

    // --- Title / Press START / Main Menu / Select World / Create / Options / TU5 Skins ---
    void openTitle(const GameSettings& cfg, bool startAtPressStart = true);
    TitleAction updateTitle(GameSettings& cfg, u32 keysDown, bool touchDown, int tx, int ty);
    bool animateTitleBottom(const GameSettings& cfg, int netherScroll, int animTick);
    bool isTitlePressStart();
    bool isTitleSubPage();
    int  selectedLoadSlot();

    // --- LCE Loading Screen (Top progress bar + Bottom LCE Tip) ---
    void showLoading(const char* title);
    void updateLoadingProgress(int percent);
    void showSaveBanner(const char* msg);

    // --- Unified In-Game New 3DS / LCE Bottom Screen ---
    void resetGameplayUi();
    BottomTab currentTab();
    void setTab(BottomTab tab, const World& world, const Player& player, const Inventory& inv,
                int selectedSlot, const GameSettings& cfg, bool craftingTable = false);
    void openChest(const World& world, int bx, int by, int bz, const Inventory& inv, int selectedSlot);
    void openFurnace(int bx, int by, int bz, const Inventory& inv, int selectedSlot);

    // Returns true if touch coordinate is inside the live map / camera drag canvas on TAB_MAP
    bool isMapDragZone(int tx, int ty);
    // Returns true if touch coordinate hits the on-screen Jump or Sneak buttons in ABXY (A) mode
    bool isJumpTouchZone(int tx, int ty, const GameSettings& cfg);
    bool isSneakTouchZone(int tx, int ty, const GameSettings& cfg);

    // Call each frame while in STATE_PLAYING; redraws only dirty elements & updates Bank I OAM
    GameplayUiAction updateGameplayUi(const World& world, Player& player, Inventory& inv,
                                      int& selectedSlot, GameSettings& cfg,
                                      u32 keysDown, bool touchDown, bool touchHeld, int tx, int ty,
                                      bool allowMapRedraw = true);

    // --- Death Screen Bottom Menu ("Respawn" & "Title Screen") ---
    void openDeathMenu(bool keepInventory);
    DeathMenuAction updateDeathMenu(u32 keysDown, bool touchDown, int tx, int ty);

    // Marks hotbar/map/inventory dirty when blocks are broken/placed
    void markInventoryDirty();
}

#endif
