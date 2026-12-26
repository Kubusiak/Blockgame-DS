// BlockCraftDS — From-Scratch 4 MB Nintendo DS Engine
// Target: Standard Nintendo DS / DS Lite (ARM9 67 MHz no FPU, 4 MB RAM, 656 KB VRAM)

#include <nds.h>
#include <fat.h>
#include <filesystem.h>
#include <stdio.h>
#include <unistd.h>
#include "core/FixedMath.h"
#include "core/Profiler.h"
#include "audio/MusicPlayer.h"
#include "audio/Sfx.h"
#include "video/Renderer3D.h"
#include "video/AtlasGen.h"
#include "video/PngLoader.h"
#include "video/SubOam.h"
#include "world/World.h"
#include "world/WorldSave.h"
#include "world/BlockEntities.h"
#include "world/MobManager.h"
#include "world/ProjectileManager.h"
#include "world/DropManager.h"
#include "world/Block.h"
#include "player/Player.h"
#include "player/Inventory.h"
#include "ui/HudOverlay.h"
#include "ui/StartupSplash.h"
#include "ui/TitlePanorama.h"
#include "ui/SkinManager.h"
#include "ui/Achievements.h"
#include "ui/UiScreens.h"
#include <time.h>

namespace {
    enum AppState : uint8_t {
        STATE_TITLE = 0,
        STATE_LOADING,
        STATE_PLAYING,
        STATE_DEAD
    };

    World        g_world;
    Player       g_player;
    Inventory    g_inv;
    GameSettings g_cfg;

    AppState     g_state = STATE_TITLE;
    int          g_selectedSlot = 0;
    int          g_activeSaveSlot = -1;
    char         g_activeWorldName[24] = "World 1";
    bool         g_loadedFromSave = false;
    bool         g_portalTransfer = false;
    int          g_portalStayTicks = 0;
    int          g_portalCooldown  = 0;
    int          g_panoScroll = 0;
    int          g_netherScroll = 0;
    int          g_panoTickDiv = 0;
    const char*  g_splashText = "Livestreamed!";

    int weaponDamage(uint8_t itemId) {
        switch (itemId) {
            case ITM_WOOD_SWORD:      return 4;
            case ITM_STONE_SWORD:     return 5;
            case ITM_IRON_SWORD:      return 6;
            case ITM_DIAMOND_SWORD:   return 7;
            case ITM_WOOD_AXE:        return 3;
            case ITM_STONE_AXE:       return 4;
            case ITM_IRON_AXE:        return 5;
            case ITM_DIAMOND_AXE:     return 6;
            case ITM_WOOD_PICKAXE:    return 2;
            case ITM_STONE_PICKAXE:   return 3;
            case ITM_IRON_PICKAXE:    return 4;
            case ITM_DIAMOND_PICKAXE: return 5;
            case ITM_IRON_SHOVEL:     return 3;
            case ITM_DIAMOND_SHOVEL:  return 4;
            default:                  return 1;   // bare fist = 1 dmg (craft a sword!)
        }
    }

    uint32_t g_dropRng = 0x9E3779B9u;
    uint32_t nextDropRand() {
        g_dropRng ^= g_dropRng << 13;
        g_dropRng ^= g_dropRng >> 17;
        g_dropRng ^= g_dropRng << 5;
        return g_dropRng;
    }

    bool saveCurrentWorld() {
        if (g_activeSaveSlot < 0 || !WorldSave::isAvailable()) return false;
        MusicPlayer::update(true);
        g_world.saveAllModified();
        MusicPlayer::update(true);
        const bool ok = WorldSave::saveLevel(g_activeSaveSlot, g_activeWorldName, g_world, g_player, g_inv, g_selectedSlot);
        MusicPlayer::update(true);
        return ok;
    }

    void beginDimensionTransfer(uint8_t targetDim) {
        saveCurrentWorld();
        MusicPlayer::setContext(targetDim == 1 ? MusicPlayer::CTX_CAVE_EMBER : MusicPlayer::CTX_OVERWORLD);
        MobManager::clear();
        DropManager::clear();
        g_world.setDimension(targetDim);
        if (g_activeSaveSlot >= 0) WorldSave::loadPets(g_activeSaveSlot, targetDim);
        g_world.clearPool();
        g_portalTransfer = true;
        g_portalStayTicks = 0;
        g_portalCooldown = 100;   // 5 s immunity after arriving

        // Classic 8:1 Overworld <-> Nether coordinate scaling
        int gx = fx::floorToInt(g_player.x);
        int gz = fx::floorToInt(g_player.z);
        if (targetDim == 1) { gx /= 8; gz /= 8; }
        else                { gx *= 8; gz *= 8; }
        const int lim = WorldGen::worldHalfLimitBlocks(g_cfg.worldSize);
        if (lim > 0) {
            gx = fx::clamp(gx, -(lim - 12), lim - 12);
            gz = fx::clamp(gz, -(lim - 12), lim - 12);
        }
        const int gy = (targetDim == 1) ? 31 : WorldGen::estimateSurfaceY(gx, gz, g_cfg.seed, g_cfg.worldSize, g_cfg.worldType);
        g_player.x = fx::fromInt(gx) + fx::HALF;
        g_player.y = fx::fromInt(gy);
        g_player.z = fx::fromInt(gz) + fx::HALF;
        g_player.vx = g_player.vy = g_player.vz = 0;

        g_state = STATE_LOADING;
        UiScreens::showLoading(targetDim == 1 ? "Entering Ember Realm" : "Leaving Ember Realm");
    }

    void enterTitle(bool showPressStart) {
        g_state = STATE_TITLE;
        MusicPlayer::setContext(MusicPlayer::CTX_MENU);
        g_activeSaveSlot = -1;
        g_loadedFromSave = false;
        SubOam::hide();
        Achievements::hideToast();
        MobManager::clear();
        ProjectileManager::clear();
        DropManager::clear();
        g_splashText = TitlePanorama::pickRandomSplash(Profiler::nowTicks() ^ (uint32_t)time(nullptr));
        TitlePanorama::load(g_cfg.panoMode);
        UiScreens::openTitle(g_cfg, showPressStart);
        TitlePanorama::renderFrame(g_panoScroll, g_panoTickDiv >> 1, g_splashText,
                                   !UiScreens::isTitlePressStart(), UiScreens::isTitleSubPage());
    }

    void startNewWorld() {
        TitlePanorama::unload();
        Achievements::hideToast();
        MusicPlayer::setContext(MusicPlayer::CTX_OVERWORLD);
        g_state = STATE_LOADING;
        g_loadedFromSave = false;
        g_portalTransfer = false;
        g_portalStayTicks = 0;
        g_portalCooldown = 0;
        BlockEntities::clear();
        MobManager::clear();
        ProjectileManager::clear();
        DropManager::clear();
        g_activeSaveSlot = WorldSave::allocateFreeSlot(g_cfg.worldType, g_cfg.worldSize, g_activeWorldName, sizeof(g_activeWorldName));
        UiScreens::showLoading("Generating World");
        g_world.init(g_cfg.seed, g_cfg.worldSize, g_cfg.worldType, g_cfg.viewRadius, g_activeSaveSlot);
        // Official New 3DS World Restriction: Achievements permanently disabled in Creative or Superflat!
        const bool noAch = g_cfg.creative || (g_cfg.worldType == WT_SUPERFLAT);
        g_world.setAchievementsDisabled(noAch);
        Achievements::setWorldAllowed(!noAch);
        Renderer3D::setupProjection(g_cfg.viewRadius * 8);
        int sx = 0, sy = 50, sz = 0;
        WorldGen::findSafeDrySpawn(g_cfg.seed, g_cfg.worldSize, g_cfg.worldType, sx, sy, sz);
        g_player.spawn(sx, sy + 1, sz, g_cfg.creative);
        g_inv.populateStarterKit(g_cfg.creative);
        g_selectedSlot = 0;
        HudOverlay::resetTips();
        UiScreens::resetGameplayUi();
    }

    void startSavedWorld(int slot) {
        TitlePanorama::unload();
        Achievements::hideToast();
        MusicPlayer::setContext(MusicPlayer::CTX_OVERWORLD);
        WorldSlotMeta meta;
        if (!WorldSave::loadLevel(slot, meta, g_player, g_inv, g_selectedSlot)) {
            startNewWorld();
            return;
        }
        MusicPlayer::setContext(meta.dimension == 1 ? MusicPlayer::CTX_CAVE_EMBER : MusicPlayer::CTX_OVERWORLD);
        g_state = STATE_LOADING;
        g_loadedFromSave = true;
        g_portalTransfer = false;
        g_portalStayTicks = 0;
        g_portalCooldown = 0;
        MobManager::clear();
        WorldSave::loadPets(slot, meta.dimension);
        ProjectileManager::clear();
        DropManager::clear();
        g_activeSaveSlot = slot;
        snprintf(g_activeWorldName, sizeof(g_activeWorldName), "%s", meta.name);
        g_cfg.seed      = meta.seed;
        g_cfg.worldSize = meta.worldSize;
        g_cfg.worldType = meta.worldType;
        g_cfg.creative  = meta.creative;

        UiScreens::showLoading("Loading World");
        g_world.init(meta.seed, meta.worldSize, meta.worldType, g_cfg.viewRadius, slot);
        g_world.setWorldTime(meta.worldTime);
        g_world.setDimension(meta.dimension);
        g_world.setAchievementsDisabled(meta.achDisabled);
        Achievements::setWorldAllowed(!meta.achDisabled);
        Renderer3D::setupProjection(g_cfg.viewRadius * 8);
        HudOverlay::resetTips();
        UiScreens::resetGameplayUi();
    }
}

int main() {
    Profiler::init();

    // Initialize FAT (SD/DLDI) + NitroFS (packed music inside .nds), restoring SD cwd after nitroFSInit
    char sdRoot[64] = "";
    const bool fatOk = fatInit(10, true);
    if (fatOk) getcwd(sdRoot, sizeof(sdRoot));
    const bool nitroOk = nitroFSInit(nullptr);
    if (fatOk && sdRoot[0]) chdir(sdRoot);

    WorldSave::init(fatOk, sdRoot);
    PngLoader::scanResourcePacks();
    PngLoader::loadSavedResourcePack();
    SkinManager::init();
    Renderer3D::init();
    HudOverlay::init();

    // Show Kubusiak splash (top) + Blockgame CC0 disclaimer (bottom) while loading assets & title world!
    const uint32_t splashT0 = StartupSplash::show(nitroOk);

    SkinManager::loadSettings(g_cfg);
    Atlas::init();
    Atlas::loadPlayerSkin(g_cfg.skinId);
    Achievements::init();
    Sfx::init(nitroOk);
    Sfx::setEnabled(g_cfg.sfxEnabled);
    MusicPlayer::init(nitroOk);
    MusicPlayer::setContext(MusicPlayer::CTX_MENU);
    MusicPlayer::setEnabled(g_cfg.musicEnabled);
    UiScreens::init();

    // Load authentic TU5 Day/Night scrolling panorama + BlockCraftDS DS logo + Nether bottom backdrop behind BlockCraftDS splash!
    g_state = STATE_TITLE;
    g_activeSaveSlot = -1;
    g_loadedFromSave = false;
    g_splashText = TitlePanorama::pickRandomSplash(Profiler::nowTicks() ^ (uint32_t)time(nullptr));
    TitlePanorama::load(g_cfg.panoMode);
    StartupSplash::finish(splashT0, 2600);
    UiScreens::openTitle(g_cfg, true);
    TitlePanorama::renderFrame(g_panoScroll, 0, g_splashText, false, false);

    bool prevTouch = false;
    bool prevTouchJump = false;
    bool prevTouchSneak = false;
    bool draggingCam = false;
    int  lastTouchX = 0, lastTouchY = 0;
    int  swingTimer = 0;
    int  equipTimer = 0;
    int  eatTimer   = 0;
    int  bowCharge  = 0;
    int  autoSaveTicks = 3600;   // Auto-save countdown (3 min @ 20 TPS)
    int  prevSelectedSlot = 0;
    int  walkBobPhase = 0;
    int  stepDistAcc = 0;
    int  underwaterTicks = 0;
    int  deathTicks = 0;
    bool prevInWater = false;
    bool prevEyeInWater = false;
    bool prevInCave = false;
    bool prevBedrockFog = false;
    bool prevSprinting = false;
    // Authentic Survival hold-to-mine state
    bool     mineActive   = false;
    int      mineBX = 0, mineBY = 0, mineBZ = 0;
    uint16_t mineProgress = 0;
    uint16_t mineTotal    = 0;
    int      mineStage    = -1;
    int      mineSfxDiv   = 0;
    uint32_t frameTickAcc = 0;
    uint32_t vblankCounter = 0;
    uint32_t lastLoopTicks = Profiler::nowTicks();
    RayHit   cachedHit = { false, 0, 0, 0, 0, 0, 0, BLK_AIR };
    constexpr uint32_t TICKS_PER_VBLANK = 560190u;   // ~16.715 ms (59.83 Hz DS VBlank)

    while (true) {
        scanKeys();
        const u32 kDown = keysDown();
        const u32 kHeld = keysHeld();

        touchPosition tp = { 0, 0, 0, 0, 0, 0 };
        const bool touchHeld = (kHeld & KEY_TOUCH) != 0;
        if (touchHeld) touchRead(&tp);
        const bool touchDown = touchHeld && !prevTouch;

        Profiler::updatePerSecond();
        Sfx::update();

        if (g_state == STATE_TITLE) {
            MusicPlayer::update(true);
            const TitleAction act = UiScreens::updateTitle(g_cfg, kDown, touchDown, tp.px, tp.py);
            if (act == TA_CREATE_WORLD) {
                startNewWorld();
                prevTouch = touchHeld;
                continue;
            } else if (act == TA_LOAD_WORLD) {
                startSavedWorld(UiScreens::selectedLoadSlot());
                prevTouch = touchHeld;
                continue;
            }
            // Smoothly scroll top TU5 panorama & bottom Nether cavern (double-buffered VBlank DMA -> zero flicker!)
            Achievements::updateOam(true);
            g_panoTickDiv++;
            if ((g_panoTickDiv & 1) == 0) {
                g_panoScroll = (g_panoScroll + 1) & 1023;
                TitlePanorama::renderFrame(g_panoScroll, g_panoTickDiv >> 1, g_splashText,
                                           !UiScreens::isTitlePressStart(), UiScreens::isTitleSubPage());
            } else if ((g_panoTickDiv & 3) == 1) {
                g_netherScroll = (g_netherScroll + 1) & 511;
                if (!UiScreens::animateTitleBottom(g_cfg, g_netherScroll, g_panoTickDiv >> 1)) {
                    swiWaitForVBlank();
                }
            } else {
                swiWaitForVBlank();
            }
            prevTouch = touchHeld;
            continue;
        }

        if (g_state == STATE_LOADING) {
            // Keep music DMA ring buffer topped up every VBlank so audio NEVER loops during loading!
            MusicPlayer::update(true);
            g_world.update(g_player.x, g_player.eyeY(), g_player.z, 10);
            UiScreens::updateLoadingProgress(g_world.loadPercent());
            if (g_world.isInitialWindowReady()) {
                UiScreens::updateLoadingProgress(100);
                if (g_portalTransfer) {
                    const int px = fx::floorToInt(g_player.x);
                    int py = fx::clamp(fx::floorToInt(g_player.y), 26, 44);
                    const int pz = fx::floorToInt(g_player.z);
                    if (g_world.dimension() == 1) {
                        // Land portal platform cleanly on solid Ember Realm cavern floor (above lava Y=24)
                        int fy = 44;
                        while (fy > 25 && g_world.getBlock(px, fy, pz) != BLK_AIR) fy--;
                        while (fy > 25 && g_world.getBlock(px, fy, pz) == BLK_AIR) fy--;
                        py = fx::clamp(fy + 1, 26, 40);
                    }
                    g_world.buildReturnPortal(px, py, pz);
                    g_player.x = fx::fromInt(px) + fx::HALF;
                    g_player.y = fx::fromInt(py);
                    g_player.z = fx::fromInt(pz + 1) + fx::HALF;   // stand safely in front of portal
                    g_portalTransfer = false;
                    if (g_world.dimension() == 1) Achievements::unlock(ACH_INTO_THE_NETHER);
                    saveCurrentWorld();
                } else if (!g_loadedFromSave) {
                    // Land new-world player cleanly on actual generated terrain surface and persist initial level.dat
                    const int px = fx::floorToInt(g_player.x);
                    const int pz = fx::floorToInt(g_player.z);
                    int topY = Chunk::H - 2;
                    while (topY > 2 && !Blocks::isSolid(g_world.getBlock(px, topY, pz))) topY--;
                    g_player.spawn(px, topY + 1, pz, g_cfg.creative);
                    if (g_cfg.bonusChest) {
                        WorldGen::spawnBonusChest(g_world, px, topY + 1, pz);
                    }
                    saveCurrentWorld();
                }

                g_state = STATE_PLAYING;
                prevEyeInWater = false;
                prevInCave     = false;
                prevBedrockFog = false;
                prevSprinting  = false;
                autoSaveTicks  = 3600;
                HudOverlay::updateGameplay(g_player, g_world, g_cfg, true);
                UiScreens::setTab(TAB_MAP, g_world, g_player, g_inv, g_selectedSlot, g_cfg, false);
                lastLoopTicks = Profiler::nowTicks();
                frameTickAcc = 0;
            }
            swiWaitForVBlank();
            prevTouch = touchHeld;
            continue;
        }

        if (g_state == STATE_DEAD) {
            MusicPlayer::update(true);
            if (deathTicks < 60) deathTicks++;
            // Render live 3D death scene with smooth sideways collapse tilt + crimson-red translucent overlay!
            const bool uw = g_player.eyeInWater;
            const bool inCave = !uw && g_world.isEnclosedCave(g_player.x, g_player.eyeY(), g_player.z);
            u8 skyR = 16, skyG = 23, skyB = 31;
            if (uw)          { skyR = 2; skyG = 7; skyB = 16; }
            else if (inCave) { skyR = 2; skyG = 2; skyB = 3;  }
            else             { g_world.skyColor(skyR, skyG, skyB); }

            const int collapseRoll = fx::minVal(deathTicks * 160, 2200);
            const fx::fx32 dropEye = g_player.eyeY() - fx::minVal(deathTicks * 220, 2800);
            Renderer3D::beginFrame(skyR, skyG, skyB);
            if (!uw && !inCave) {
                Renderer3D::drawSky(g_player.x, dropEye, g_player.z, g_player.yawBrads, g_player.pitchBrads,
                                    g_world.worldTime(), g_world.skyLightScale(), g_world.dimension());
            }
            Renderer3D::applyCamera(g_player.x, dropEye, g_player.z, g_player.yawBrads, g_player.pitchBrads, collapseRoll);
            g_world.drawAll(g_player.x, dropEye, g_player.z, g_player.yawBrads, g_player.pitchBrads);
            g_world.drawPrimedTnt();
            MobManager::drawAll(g_world);
            DropManager::drawAll(g_world);
            ProjectileManager::drawAll();
            g_world.drawWater(dropEye);
            Renderer3D::drawDeathOverlay(deathTicks);
            Renderer3D::endFrame();

            // Small anti-accidental-click delay (~0.2s) before accepting Respawn / Title Screen
            if (deathTicks >= 12) {
                const DeathMenuAction dAct = UiScreens::updateDeathMenu(kDown, touchDown, tp.px, tp.py);
                if (dAct == DA_RESPAWN) {
                    const bool fromEmber = (g_world.dimension() != 0);
                    int sx = 0, sy = 50, sz = 0;
                    if (g_player.hasBedSpawn) {
                        sx = g_player.bedSpawnX; sy = g_player.bedSpawnY; sz = g_player.bedSpawnZ;
                        g_player.spawn(sx, sy, sz, false);
                    } else {
                        WorldGen::findSafeDrySpawn(g_cfg.seed, g_cfg.worldSize, g_cfg.worldType, sx, sy, sz);
                        g_player.spawn(sx, sy + 1, sz, false);
                    }
                    g_player.armor = g_inv.armorPoints();
                    prevEyeInWater = false;
                    prevInCave     = false;
                    prevSprinting  = false;
                    Renderer3D::setupProjection(g_cfg.viewRadius * 8, false, 70);
                    HudOverlay::clear();
                    if (fromEmber) {
                        g_world.setDimension(0);
                        g_world.clearPool();
                        MobManager::clear();
                        if (g_activeSaveSlot >= 0) WorldSave::loadPets(g_activeSaveSlot, 0);
                        DropManager::clear();
                        MusicPlayer::setContext(MusicPlayer::CTX_OVERWORLD);
                        UiScreens::showLoading("Respawning");
                        g_state = STATE_LOADING;
                    } else {
                        UiScreens::resetGameplayUi();
                        UiScreens::setTab(TAB_MAP, g_world, g_player, g_inv, g_selectedSlot, g_cfg, false);
                        HudOverlay::updateGameplay(g_player, g_world, g_cfg, true);
                        g_state = STATE_PLAYING;
                        lastLoopTicks = Profiler::nowTicks();
                        frameTickAcc = 0;
                    }
                } else if (dAct == DA_TITLE_SCREEN) {
                    // Respawn cleanly before saving so reopening the world starts alive at spawn!
                    if (g_world.dimension() != 0) {
                        g_world.setDimension(0);
                        MobManager::clear();
                        if (g_activeSaveSlot >= 0) WorldSave::loadPets(g_activeSaveSlot, 0);
                    }
                    int sx = 0, sy = 50, sz = 0;
                    if (g_player.hasBedSpawn) {
                        sx = g_player.bedSpawnX; sy = g_player.bedSpawnY; sz = g_player.bedSpawnZ;
                        g_player.spawn(sx, sy, sz, false);
                    } else {
                        WorldGen::findSafeDrySpawn(g_cfg.seed, g_cfg.worldSize, g_cfg.worldType, sx, sy, sz);
                        g_player.spawn(sx, sy + 1, sz, false);
                    }
                    g_player.armor = g_inv.armorPoints();
                    saveCurrentWorld();
                    g_world.clearPool();
                    MobManager::clear();
                    DropManager::clear();
                    HudOverlay::clear();
                    MusicPlayer::setContext(MusicPlayer::CTX_MENU);
                    g_splashText = TitlePanorama::pickRandomSplash(Profiler::nowTicks() ^ (uint32_t)time(nullptr));
                    TitlePanorama::load(g_cfg.panoMode);
                    UiScreens::openTitle(g_cfg, false);
                    TitlePanorama::renderFrame(g_panoScroll, g_panoTickDiv >> 1, g_splashText, true, false);
                    g_state = STATE_TITLE;
                }
            }
            Achievements::updateOam(false);
            swiWaitForVBlank();
            prevTouch = touchHeld;
            continue;
        }

        // --- STATE_PLAYING ---
        // Split work across alternating VBlanks of the 30 FPS cycle so NEITHER VBlank ever drops:
        //   - Even VBlank (renderFrame):  3D rendering + glFlush(0) + lightweight HUD delta
        //   - Odd  VBlank (!renderFrame): CC0 music ADPCM refill + background chunk streaming + minimap redraw
        vblankCounter++;
        const bool renderFrame = ((vblankCounter & 1u) == 0);
        const bool inMapTab = (UiScreens::currentTab() == TAB_MAP || UiScreens::currentTab() == TAB_DEBUG);

        auto actHeld = [&](ControlAction a) -> bool {
            const uint16_t m = g_cfg.binds[a];
            return (m != 0) && ((kHeld & m) != 0);
        };
        auto actDown = [&](ControlAction a) -> bool {
            const uint16_t m = g_cfg.binds[a];
            return (m != 0) && ((kDown & m) != 0);
        };

        // Quick remappable global hotkeys (only while playing on Map/Debug tab so remapping never conflicts!)
        if (inMapTab && actDown(ACT_DEBUG_HUD)) {
            g_cfg.showDebug = !g_cfg.showDebug;
            UiScreens::markInventoryDirty();
        }
        if (inMapTab && actDown(ACT_PAUSE)) {
            UiScreens::setTab(TAB_MENU, g_world, g_player, g_inv, g_selectedSlot, g_cfg, false);
            prevTouch = touchHeld;
            continue;
        }

        // Handle touch camera drag on the live minimap canvas (scaled by Sensitivity & Invert Y!)
        const bool touchJumpHeld  = inMapTab && touchHeld && UiScreens::isJumpTouchZone(tp.px, tp.py, g_cfg);
        const bool touchJumpDown  = touchJumpHeld && !prevTouchJump;
        const bool touchSneakHeld = inMapTab && touchHeld && UiScreens::isSneakTouchZone(tp.px, tp.py, g_cfg);
        const bool touchSneakDown = touchSneakHeld && !prevTouchSneak;

        const int sensYawTouch   = (g_cfg.sensitivity == 0) ? 64  : (g_cfg.sensitivity == 2 ? 128 : 90);
        const int sensPitchTouch = (g_cfg.sensitivity == 0) ? 54  : (g_cfg.sensitivity == 2 ? 105 : 75);
        const int sensYawBtn     = (g_cfg.sensitivity == 0) ? 155 : (g_cfg.sensitivity == 2 ? 310 : 220);
        const int sensPitchBtn   = (g_cfg.sensitivity == 0) ? 115 : (g_cfg.sensitivity == 2 ? 225 : 160);
        const int ySign          = g_cfg.invertY ? -1 : 1;

        if (touchDown && UiScreens::isMapDragZone(tp.px, tp.py)) {
            draggingCam = true;
            lastTouchX = tp.px;
            lastTouchY = tp.py;
        }
        if (!touchHeld) draggingCam = false;
        if (draggingCam && inMapTab) {
            const int dx = (int)tp.px - lastTouchX;
            const int dy = (int)tp.py - lastTouchY;
            if (dx != 0 || dy != 0) {
                g_player.turn(dx * sensYawTouch, dy * sensPitchTouch * ySign);
                lastTouchX = tp.px;
                lastTouchY = tp.py;
            }
        }

        // Bottom screen New 3DS / LCE UI update (heavy minimap redraws run on Odd VBlanks!)
        const GameplayUiAction uiAct = UiScreens::updateGameplayUi(
            g_world, g_player, g_inv, g_selectedSlot, g_cfg,
            kDown, touchDown && !draggingCam && !touchJumpHeld && !touchSneakHeld, touchHeld, tp.px, tp.py, !renderFrame);

        if (uiAct == GA_EXIT_TO_TITLE) {
            saveCurrentWorld();
            prevEyeInWater = false;
            enterTitle(false);
            prevTouch = touchHeld;
            continue;
        } else if (uiAct == GA_EXIT_NO_SAVE) {
            prevEyeInWater = false;
            enterTitle(false);
            prevTouch = touchHeld;
            continue;
        } else if (uiAct == GA_SAVE_WORLD) {
            if (saveCurrentWorld()) {
                autoSaveTicks = 3600;
                Sfx::craftDone();
                UiScreens::showSaveBanner("World Saved!");
            } else {
                Sfx::uiClick();
                UiScreens::showSaveBanner("No SD (RAM only)");
            }
        } else if (uiAct == GA_TOGGLE_SNEAK) {
            g_player.sneaking = !g_player.sneaking;
            UiScreens::markInventoryDirty();
        } else if (uiAct == GA_DROP_HELD) {
            const ItemStack& held = g_inv.slot(g_selectedSlot);
            if (!held.empty()) {
                fx::fx32 lx, ly, lz;
                g_player.lookDir(lx, ly, lz);
                ItemStack one = held;
                one.count = 1;
                DropManager::spawn(g_player.x, g_player.eyeY() - 500, g_player.z, one, true, lx, ly, lz);
                g_inv.removeOne(g_selectedSlot);
                UiScreens::markInventoryDirty();
            }
        } else if (uiAct == GA_TOGGLE_DEBUG) {
            g_cfg.showDebug = !g_cfg.showDebug;
            UiScreens::markInventoryDirty();
        } else if (uiAct == GA_DEBUG_TOGGLE_MODE) {
            g_player.creative = !g_player.creative;
            g_cfg.creative = g_player.creative;
            if (!g_player.creative) g_player.flying = false;
            // Host Privileges permanently disable Achievements in this world!
            g_world.setAchievementsDisabled(true);
            Achievements::setWorldAllowed(false);
            UiScreens::markInventoryDirty();
        } else if (uiAct == GA_DEBUG_TOGGLE_TIME) {
            const bool isNight = (g_world.worldTime() >= 13000u && g_world.worldTime() <= 23000u);
            g_world.setWorldTime(isNight ? 6000u : 18000u);
            g_world.setAchievementsDisabled(true);
            Achievements::setWorldAllowed(false);
            UiScreens::markInventoryDirty();
        } else if (uiAct == GA_DEBUG_WARP_NETHER) {
            g_world.setAchievementsDisabled(true);
            Achievements::setWorldAllowed(false);
            beginDimensionTransfer(g_world.dimension() == 0 ? 1 : 0);
            prevTouch = touchHeld;
            continue;
        } else if (uiAct == GA_DEBUG_HEAL) {
            g_player.health = 20;
            g_player.hunger = 20;
            g_player.saturation = 10;
            g_world.setAchievementsDisabled(true);
            Achievements::setWorldAllowed(false);
            Sfx::craftDone();
            UiScreens::markInventoryDirty();
        } else if (uiAct == GA_SETTINGS_CHANGED) {
            static bool s_lastGrayFoliage = Atlas::isGrayscaleFoliage();
            SkinManager::saveSettings(g_cfg);
            Sfx::setEnabled(g_cfg.sfxEnabled);
            MusicPlayer::setEnabled(g_cfg.musicEnabled);
            g_world.setViewRadius(g_cfg.viewRadius);
            if (Atlas::isGrayscaleFoliage() != s_lastGrayFoliage) {
                s_lastGrayFoliage = Atlas::isGrayscaleFoliage();
                g_world.markAllChunksDirty();
            }
            const int effDist = prevInCave ? fx::minVal(g_cfg.viewRadius * 8, 18) : (g_cfg.viewRadius * 8);
            Renderer3D::setupProjection(effDist, g_player.eyeInWater, g_player.sprinting ? 78 : 70);
            HudOverlay::updateGameplay(g_player, g_world, g_cfg, true);
            UiScreens::markInventoryDirty();
        }

        // Build abstract movement/jump input & apply smooth 60 Hz camera rotation from remapped actions
        PlayerInput pInput;
        pInput.autoJump = g_cfg.autoJump;
        if (inMapTab) {
            // Smooth 60 Hz camera turning via any remapped Look keys
            if (actHeld(ACT_LOOK_LEFT))  g_player.turn(-sensYawBtn,   0);
            if (actHeld(ACT_LOOK_RIGHT)) g_player.turn( sensYawBtn,   0);
            if (actHeld(ACT_LOOK_UP))    g_player.turn(0, -sensPitchBtn * ySign);
            if (actHeld(ACT_LOOK_DOWN))  g_player.turn(0,  sensPitchBtn * ySign);

            // Remappable Sneak toggle (physical button OR touch SNK button)
            if ((actDown(ACT_SNEAK) || touchSneakDown) && !g_player.flying) {
                g_player.sneaking = !g_player.sneaking;
                if (touchSneakDown) Sfx::uiClick();
                UiScreens::markInventoryDirty();
            }

            // Optional remappable Hotbar cycling & Drop Item
            if (actDown(ACT_NEXT_SLOT)) {
                g_selectedSlot = (g_selectedSlot + 1) % Inventory::HOTBAR_SIZE;
                Sfx::uiClick();
            }
            if (actDown(ACT_PREV_SLOT)) {
                g_selectedSlot = (g_selectedSlot + Inventory::HOTBAR_SIZE - 1) % Inventory::HOTBAR_SIZE;
                Sfx::uiClick();
            }
            if (actDown(ACT_DROP_ITEM)) {
                const ItemStack& held = g_inv.slot(g_selectedSlot);
                if (!held.empty()) {
                    fx::fx32 dlx, dly, dlz;
                    g_player.lookDir(dlx, dly, dlz);
                    ItemStack one = held; one.count = 1;
                    DropManager::spawn(g_player.x, g_player.eyeY() - 500, g_player.z, one, true, dlx, dly, dlz);
                    g_inv.removeOne(g_selectedSlot);
                    UiScreens::markInventoryDirty();
                }
            }

            pInput.fwd         = (int8_t)((actHeld(ACT_WALK_FWD) ? 1 : 0) - (actHeld(ACT_WALK_BACK) ? 1 : 0));
            pInput.strafe      = (int8_t)((actHeld(ACT_STRAFE_RIGHT) ? 1 : 0) - (actHeld(ACT_STRAFE_LEFT) ? 1 : 0));
            pInput.fwdDown     = actDown(ACT_WALK_FWD);
            pInput.jumpHeld    = actHeld(ACT_JUMP) || touchJumpHeld;
            pInput.jumpDown    = actDown(ACT_JUMP) || touchJumpDown;
            pInput.descendHeld = actHeld(ACT_SNEAK) || touchSneakHeld;

            const bool mineDown = actDown(ACT_MINE);
            const bool mineHeld = actHeld(ACT_MINE);
            const bool useDown  = actDown(ACT_USE);
            const bool useHeld  = actHeld(ACT_USE);

            fx::fx32 lx, ly, lz;
            g_player.lookDir(lx, ly, lz);
            if (renderFrame || mineDown || useDown || mineHeld) {
                cachedHit = g_world.raycast(g_player.x, g_player.eyeY(), g_player.z, lx, ly, lz, 5, false);
            }
            const RayHit& hit = cachedHit;

            auto completeBlockBreak = [&](int bx, int by, int bz, uint8_t brokenId) {
                const uint8_t heldId = g_inv.slot(g_selectedSlot).empty() ? (uint8_t)BLK_AIR : g_inv.slot(g_selectedSlot).id;
                if (g_world.setBlock(bx, by, bz, BLK_AIR)) {
                    Sfx::blockBreak(brokenId);
                    if (!g_player.creative) {
                        // Authentic Survival harvest rules: spawn real 3D dropped items in the world!
                        if (Blocks::canHarvest(brokenId, heldId)) {
                            const bool withShears = (heldId == ITM_SHEARS);
                            if (brokenId == BLK_LEAVES) {
                                if (withShears) {
                                    DropManager::spawnAtBlock(bx, by, bz, BLK_LEAVES, 1);
                                } else {
                                    const uint32_t r = nextDropRand() % 20u;
                                    if (r < 3u)      DropManager::spawnAtBlock(bx, by, bz, ITM_APPLE, 1);
                                    else if (r < 6u) DropManager::spawnAtBlock(bx, by, bz, ITM_STICK, 1);
                                }
                            } else if (brokenId == BLK_TALL_GRASS) {
                                if (withShears) {
                                    DropManager::spawnAtBlock(bx, by, bz, BLK_TALL_GRASS, 1);
                                } else if ((nextDropRand() % 3u) == 0) {
                                    DropManager::spawnAtBlock(bx, by, bz, ITM_WHEAT, 1);
                                }
                            } else if (brokenId == BLK_COBWEB && withShears) {
                                DropManager::spawnAtBlock(bx, by, bz, BLK_COBWEB, 1);
                            } else {
                                const uint8_t drop = Blocks::info(brokenId).dropId;
                                if (drop != BLK_AIR) {
                                    const uint8_t dropCnt = (brokenId == BLK_MELON) ? 3 : 1;
                                    DropManager::spawnAtBlock(bx, by, bz, drop, dropCnt);
                                    if (brokenId == BLK_COAL_ORE)    g_player.addXp(18);
                                    if (brokenId == BLK_DIAMOND_ORE) g_player.addXp(55);
                                }
                            }
                        }
                        // Wear held tool (swords take 2 wear when mining blocks, other tools take 1)
                        if (Blocks::hardnessTenths(brokenId) > 0 && Blocks::maxDurability(heldId) > 0) {
                            const uint16_t wear = (Blocks::itemToolKind(heldId) == TOOL_SWORD) ? 2 : 1;
                            if (g_inv.damageItem(g_selectedSlot, wear)) Sfx::toolBreak();
                        }
                    }
                    UiScreens::markInventoryDirty();
                }
            };

            // Mine / Attack button (default R)
            if (mineDown) {
                swingTimer = 10;
                const uint8_t heldId = g_inv.slot(g_selectedSlot).empty() ? (uint8_t)BLK_AIR : g_inv.slot(g_selectedSlot).id;
                const bool isCrit = (!g_player.onGround && g_player.vy < -200 && !g_player.inWater && !g_player.flying);
                bool hitMob = false;
                const uint8_t mobDrop = MobManager::tryAttack(g_player.x, g_player.eyeY(), g_player.z,
                                                              lx, ly, lz, weaponDamage(heldId), hitMob,
                                                              isCrit, g_player.sprinting);
                if (hitMob) {
                    mineActive = false; mineStage = -1; mineProgress = 0;
                    if (!g_player.creative && Blocks::maxDurability(heldId) > 0) {
                        const uint16_t wear = (Blocks::itemToolKind(heldId) == TOOL_SWORD) ? 1 : 2;
                        if (g_inv.damageItem(g_selectedSlot, wear)) Sfx::toolBreak();
                        UiScreens::markInventoryDirty();
                    }
                    if (mobDrop != BLK_AIR) {
                        // DropManager already spawned the mob's 3D item pickup on the ground!
                        g_player.addXp(35);
                    }
                } else if (hit.hit && !Blocks::isUnbreakable(hit.blockId)) {
                    if (g_player.creative) {
                        completeBlockBreak(hit.bx, hit.by, hit.bz, hit.blockId);
                    } else if (hit.blockId == BLK_TNT) {
                        // Classic Beta/LCE: punching TNT primes it!
                        g_world.igniteTnt(hit.bx, hit.by, hit.bz);
                    } else {
                        const uint16_t reqTicks = Blocks::breakTicks(hit.blockId, heldId, g_player.eyeInWater, g_player.onGround);
                        if (reqTicks == 0) {
                            completeBlockBreak(hit.bx, hit.by, hit.bz, hit.blockId);
                        } else {
                            mineActive   = true;
                            mineBX       = hit.bx;
                            mineBY       = hit.by;
                            mineBZ       = hit.bz;
                            mineProgress = 0;
                            mineTotal    = reqTicks;
                            mineStage    = 0;
                            mineSfxDiv   = 0;
                            Sfx::mineHit(hit.blockId);
                        }
                    }
                }
            }
            // Sword Blocking: hold [Use] while holding any Sword -> defensive raise & 50% damage reduction!
            {
                const ItemStack& heldSw = g_inv.slot(g_selectedSlot);
                g_player.blocking = (!heldSw.empty() && Blocks::itemToolKind(heldSw.id) == TOOL_SWORD && useHeld);
            }
            // Chargeable Bow: hold Use (default L) to draw, release to fire 3D arrow!
            {
                const ItemStack& heldBow = g_inv.slot(g_selectedSlot);
                if (!heldBow.empty() && heldBow.id == ITM_BOW) {
                    if (useHeld) {
                        if (bowCharge < 20) bowCharge++;
                    } else if (bowCharge > 0) {
                        if (g_player.creative || g_inv.consumeItem(ITM_ARROW, 1)) {
                            ProjectileManager::spawnArrow(g_player.x, g_player.eyeY(), g_player.z, lx, ly, lz, bowCharge);
                            if (!g_player.creative && g_inv.damageItem(g_selectedSlot, 1)) Sfx::toolBreak();
                            Sfx::craftDone();
                            UiScreens::markInventoryDirty();
                        }
                        bowCharge = 0;
                    }
                } else {
                    bowCharge = 0;
                }
            }
            // Place / Use button (default L) — first check Settler random bartering & Dog taming/sit, then food/buckets/blocks!
            if (useDown) {
                uint8_t nIcon = ITM_IRON_INGOT;
                char nTitle[24] = "", nL1[36] = "", nL2[36] = "";
                if (MobManager::tryInteractMob(g_player.x, g_player.eyeY(), g_player.z,
                                               lx, ly, lz, g_inv, g_selectedSlot, g_player,
                                               nIcon, nTitle, sizeof(nTitle), nL1, sizeof(nL1), nL2, sizeof(nL2))) {
                    swingTimer = 10;
                    HudOverlay::showNoticeCard(nIcon, nTitle, nL1, nL2, 85);
                    UiScreens::markInventoryDirty();
                } else {
                const ItemStack& held = g_inv.slot(g_selectedSlot);
                const uint8_t heldId = held.empty() ? (uint8_t)BLK_AIR : held.id;
                const int hRest = Blocks::foodHunger(heldId);
                if (!g_player.creative && hRest > 0 && g_player.hunger < 20) {
                    const int sRest = Blocks::foodSat(heldId);
                    if (heldId == ITM_PORK_COOKED || heldId == ITM_STEAK) Achievements::unlock(ACH_PORK_CHOP);
                    g_player.eatFood(hRest, sRest);
                    g_inv.removeOne(g_selectedSlot);
                    eatTimer = 12;
                    Sfx::eatFood();
                    UiScreens::markInventoryDirty();
                } else if (heldId == ITM_BUCKET) {
                    // Scoop Water or Lava with Empty Bucket!
                    const RayHit lhit = g_world.raycast(g_player.x, g_player.eyeY(), g_player.z, lx, ly, lz, 5, true);
                    if (lhit.hit && (lhit.blockId == BLK_WATER || lhit.blockId == BLK_LAVA)) {
                        const uint8_t filledId = (lhit.blockId == BLK_WATER) ? (uint8_t)ITM_WATER_BUCKET : (uint8_t)ITM_LAVA_BUCKET;
                        g_world.setBlock(lhit.bx, lhit.by, lhit.bz, BLK_AIR, 0);
                        if (!g_player.creative) {
                            g_inv.removeOne(g_selectedSlot);
                            g_inv.addItem(filledId, 1);
                        }
                        swingTimer = 10;
                        Sfx::splash();
                        UiScreens::markInventoryDirty();
                    }
                } else if (hit.hit && (heldId == ITM_WATER_BUCKET || heldId == ITM_LAVA_BUCKET)) {
                    const uint8_t liqId = (heldId == ITM_WATER_BUCKET) ? (uint8_t)BLK_WATER : (uint8_t)BLK_LAVA;
                    if (g_world.setBlock(hit.px, hit.py, hit.pz, liqId, 0)) {
                        if (!g_player.creative) {
                            g_inv.slot(g_selectedSlot) = { ITM_BUCKET, 1, 0, 0 };
                        }
                        swingTimer = 10;
                        Sfx::splash();
                        UiScreens::markInventoryDirty();
                    }
                } else if (hit.hit && heldId != ITM_BOW) {
                    if (hit.blockId == BLK_CRAFTING_TABLE) {
                        Sfx::uiClick();
                        UiScreens::setTab(TAB_CRAFT, g_world, g_player, g_inv, g_selectedSlot, g_cfg, true);
                    } else if (hit.blockId == BLK_CHEST) {
                        Sfx::uiClick();
                        UiScreens::openChest(g_world, hit.bx, hit.by, hit.bz, g_inv, g_selectedSlot);
                    } else if (hit.blockId == BLK_FURNACE) {
                        Sfx::uiClick();
                        UiScreens::openFurnace(hit.bx, hit.by, hit.bz, g_inv, g_selectedSlot);
                    } else if (hit.blockId == BLK_FENCE_GATE || hit.blockId == BLK_DOOR) {
                        // Toggle open/closed Fence Gate or full 2-block Wooden Door (meta bit 0)
                        const uint8_t m = g_world.getMeta(hit.bx, hit.by, hit.bz) ^ 1u;
                        g_world.setBlock(hit.bx, hit.by, hit.bz, hit.blockId, m);
                        if (hit.blockId == BLK_DOOR) {
                            if (g_world.getBlock(hit.bx, hit.by + 1, hit.bz) == BLK_DOOR)
                                g_world.setBlock(hit.bx, hit.by + 1, hit.bz, BLK_DOOR, m);
                            if (g_world.getBlock(hit.bx, hit.by - 1, hit.bz) == BLK_DOOR)
                                g_world.setBlock(hit.bx, hit.by - 1, hit.bz, BLK_DOOR, m);
                        }
                        Sfx::doorToggle();
                    } else if (hit.blockId == BLK_BED) {
                        // Set personal respawn point & skip night to dawn!
                        g_player.hasBedSpawn = true;
                        g_player.bedSpawnX = hit.bx;
                        g_player.bedSpawnY = hit.by + 1;
                        g_player.bedSpawnZ = hit.bz;
                        const uint32_t wt = g_world.worldTime();
                        if (wt >= 12500u && wt < 23500u) {
                            g_world.setWorldTime(0);
                        }
                        Sfx::craftDone();
                    } else if (heldId == ITM_FLINT_STEEL && hit.blockId == BLK_TNT) {
                        if (g_world.igniteTnt(hit.bx, hit.by, hit.bz)) {
                            swingTimer = 10;
                            if (!g_player.creative && g_inv.damageItem(g_selectedSlot, 1)) Sfx::toolBreak();
                            UiScreens::markInventoryDirty();
                        }
                    } else if (heldId == ITM_FLINT_STEEL && hit.blockId == BLK_OBSIDIAN) {
                        if (g_world.tryIgnitePortal(hit.bx, hit.by, hit.bz)) {
                            swingTimer = 10;
                            if (!g_player.creative && g_inv.damageItem(g_selectedSlot, 1)) Sfx::toolBreak();
                            Sfx::craftDone();
                            UiScreens::markInventoryDirty();
                        }
                    } else if (!held.empty() && Blocks::isPlaceable(heldId) &&
                               !g_player.overlapsBlock(hit.px, hit.py, hit.pz)) {
                        const uint8_t placedId = heldId;
                        if (g_world.setBlock(hit.px, hit.py, hit.pz, placedId, held.meta)) {
                            swingTimer = 10;
                            Sfx::blockPlace(placedId);
                            if (placedId == BLK_RAIL) Achievements::unlock(ACH_ON_A_RAIL);
                            if (!g_player.creative) g_inv.removeOne(g_selectedSlot);
                            UiScreens::markInventoryDirty();
                        }
                    }
                }
                }
            }
        } else {
            mineActive = false; mineStage = -1; mineProgress = 0;
        }

        if (g_selectedSlot != prevSelectedSlot) {
            prevSelectedSlot = g_selectedSlot;
            equipTimer = 8;
        }

        // Fixed 20 TPS physics pacing (3 VBlanks per tick)
        const uint32_t now = Profiler::nowTicks();
        frameTickAcc += (now - lastLoopTicks);
        lastLoopTicks = now;
        int ticks = 0;
        while (frameTickAcc >= TICKS_PER_VBLANK * 3u && ticks < 2) {
            frameTickAcc -= TICKS_PER_VBLANK * 3u;
            if (inMapTab) {
                const fx::fx32 ox = g_player.x, oz = g_player.z;
                PlayerInput tickIn = pInput;
                if (ticks > 0) { tickIn.fwdDown = false; tickIn.jumpDown = false; }
                g_player.tick(g_world, tickIn, &g_inv);
                g_world.tickTime();
                g_world.tickLiquids();
                g_world.tickTnt(g_player, &g_inv);
                MobManager::tick(g_world, g_player, &g_inv);
                ProjectileManager::tick(g_world, g_player, g_inv);
                if (DropManager::tick(g_world, g_player, g_inv)) {
                    UiScreens::markInventoryDirty();
                    if (g_inv.countItem(BLK_LOG) > 0) {
                        HudOverlay::triggerFieldTip(TIP_WOOD_CRAFT, g_cfg.showTips);
                    }
                }
                // Distinct Blockgame Field Guide contextual tips (non-intrusive, max 1 at a time, dismiss with B!)
                if (g_cfg.showTips && g_world.dimension() == 0) {
                    if (!g_player.creative && g_player.hunger <= 17) {
                        HudOverlay::triggerFieldTip(TIP_HUNGER, true);
                    } else if (!g_player.creative && g_player.health <= 8) {
                        HudOverlay::triggerFieldTip(TIP_LOW_HP, true);
                    } else if (g_player.eyeInWater) {
                        HudOverlay::triggerFieldTip(TIP_SWIM, true);
                    } else if (g_world.worldTime() >= 11800u && g_world.worldTime() <= 22500u) {
                        HudOverlay::triggerFieldTip(TIP_NIGHT, true);
                    } else if (g_world.isEnclosedCave(g_player.x, g_player.eyeY(), g_player.z)) {
                        HudOverlay::triggerFieldTip(TIP_CAVE, true);
                    } else if (MobManager::hasWildDogNear(g_player.x, g_player.z)) {
                        HudOverlay::triggerFieldTip(TIP_DOG, true);
                    } else {
                        const StructureKind sk = WorldGen::findStructureAt(
                            fx::floorToInt(g_player.x), fx::floorToInt(g_player.z),
                            g_world.seed(), g_world.worldSize(), g_world.worldType(), 6);
                        if (sk == STRUCT_VILLAGE) {
                            HudOverlay::triggerFieldTip(TIP_VILLAGE, true);
                        } else if (sk != STRUCT_NONE) {
                            HudOverlay::triggerFieldTip(TIP_STRUCTURE, true);
                        }
                    }
                }
                HudOverlay::tickTip((kDown & KEY_B) != 0, g_cfg.showDebug);
                // Advance Survival hold-to-mine progress (20 TPS)
                if (!g_player.creative && actHeld(ACT_MINE) && cachedHit.hit && !Blocks::isUnbreakable(cachedHit.blockId)) {
                    const uint8_t heldId = g_inv.slot(g_selectedSlot).empty() ? (uint8_t)BLK_AIR : g_inv.slot(g_selectedSlot).id;
                    if (!mineActive || cachedHit.bx != mineBX || cachedHit.by != mineBY || cachedHit.bz != mineBZ) {
                        mineActive   = true;
                        mineBX       = cachedHit.bx;
                        mineBY       = cachedHit.by;
                        mineBZ       = cachedHit.bz;
                        mineProgress = 0;
                        mineTotal    = Blocks::breakTicks(cachedHit.blockId, heldId, g_player.eyeInWater, g_player.onGround);
                        mineSfxDiv   = 0;
                    }
                    if (swingTimer == 0) swingTimer = 9;
                    if ((++mineSfxDiv & 3) == 0) Sfx::mineHit(cachedHit.blockId);
                    mineProgress++;
                    if (mineTotal == 0 || mineProgress >= mineTotal) {
                        const uint8_t brokenId = cachedHit.blockId;
                        if (g_world.setBlock(mineBX, mineBY, mineBZ, BLK_AIR)) {
                            Sfx::blockBreak(brokenId);
                            if (Blocks::canHarvest(brokenId, heldId)) {
                                if (brokenId == BLK_LEAVES) {
                                    const uint32_t r = nextDropRand() % 20u;
                                    if (r < 3u)      DropManager::spawnAtBlock(mineBX, mineBY, mineBZ, ITM_APPLE, 1);
                                    else if (r < 6u) DropManager::spawnAtBlock(mineBX, mineBY, mineBZ, ITM_STICK, 1);
                                } else if (brokenId == BLK_TALL_GRASS) {
                                    if ((nextDropRand() % 3u) == 0) DropManager::spawnAtBlock(mineBX, mineBY, mineBZ, ITM_WHEAT, 1);
                                } else {
                                    const uint8_t drop = Blocks::info(brokenId).dropId;
                                    if (drop != BLK_AIR) {
                                        const uint8_t dropCnt = (brokenId == BLK_MELON) ? 3 : 1;
                                        DropManager::spawnAtBlock(mineBX, mineBY, mineBZ, drop, dropCnt);
                                        if (brokenId == BLK_COAL_ORE)    g_player.addXp(18);
                                        if (brokenId == BLK_DIAMOND_ORE) g_player.addXp(55);
                                    }
                                }
                            }
                            if (Blocks::hardnessTenths(brokenId) > 0 && Blocks::maxDurability(heldId) > 0) {
                                const uint16_t wear = (Blocks::itemToolKind(heldId) == TOOL_SWORD) ? 2 : 1;
                                if (g_inv.damageItem(g_selectedSlot, wear)) Sfx::toolBreak();
                            }
                            UiScreens::markInventoryDirty();
                        }
                        mineActive = false; mineStage = -1; mineProgress = 0;
                    } else {
                        mineStage = (int)((uint32_t)mineProgress * 10u / (uint32_t)mineTotal);
                        if (mineStage > 9) mineStage = 9;
                    }
                } else {
                    mineActive = false; mineStage = -1; mineProgress = 0;
                }
                if (swingTimer > 0) swingTimer--;
                if (equipTimer > 0) equipTimer--;
                if (eatTimer > 0) {
                    eatTimer--;
                    if (eatTimer == 6) Sfx::eatFood();   // second crisp munch sound!
                }
                // Periodic Auto-Save Countdown (every 3 minutes when SD card is available)
                if (WorldSave::isAvailable() && g_activeSaveSlot >= 0) {
                    if (--autoSaveTicks <= 0) {
                        autoSaveTicks = 3600;
                        if (saveCurrentWorld()) {
                            HudOverlay::showNoticeCard(BLK_CHEST, "AUTO-SAVED", "World progress & companions", "saved safely to SD card!", 50);
                        }
                    }
                }
                if (g_player.inWater && !prevInWater) Sfx::splash();
                prevInWater = g_player.inWater;
                if (g_player.eyeInWater && !g_player.creative) {
                    if (++underwaterTicks >= 600) Achievements::unlock(ACH_FREE_DIVER);   // 30 s underwater!
                } else {
                    underwaterTicks = 0;
                }
                const int moved = fx::abs(g_player.x - ox) + fx::abs(g_player.z - oz);
                if (moved > 32 && g_player.onGround) {
                    walkBobPhase = (walkBobPhase + 2100) & 0x7FFF;
                    stepDistAcc += moved;
                    if (stepDistAcc >= 6400) {
                        stepDistAcc = 0;
                        const uint8_t under = g_world.getBlock(fx::floorToInt(g_player.x),
                                                               fx::floorToInt(g_player.y) - 1,
                                                               fx::floorToInt(g_player.z));
                        if (under != BLK_AIR) Sfx::step(under);
                    }
                }
                // Respawn cleanly if survival player health hits 0 (respecting No Damage & Keep Inventory debug flags)
                if (g_cfg.noDamage) {
                    if (!g_world.achievementsDisabled()) {
                        g_world.setAchievementsDisabled(true);
                        Achievements::setWorldAllowed(false);
                    }
                    if (g_player.health < 20) g_player.health = 20;
                }
                if (!g_player.creative && !g_cfg.noDamage && g_player.health <= 0) {
                    if (!g_cfg.keepInventory) {
                        // Scatter dropped items at death location before clearing!
                        for (int s = 0; s < Inventory::TOTAL_SLOTS; s++) {
                            if (!g_inv.slot(s).empty()) {
                                DropManager::spawn(g_player.x, g_player.y + 1800, g_player.z, g_inv.slot(s), false);
                            }
                        }
                        g_inv.clear();
                    }
                    g_player.armor = g_inv.armorPoints();
                    deathTicks = 0;
                    mineActive = false; mineStage = -1; mineProgress = 0;
                    bowCharge = 0;
                    HudOverlay::drawDeathScreen(g_player);
                    UiScreens::openDeathMenu(g_cfg.keepInventory);
                    g_state = STATE_DEAD;
                    break;
                }
                // Nether Portal standing detection (1.5s = 30 ticks)
                if (g_portalCooldown > 0) g_portalCooldown--;
                const uint8_t feetBlk = g_world.getBlock(fx::floorToInt(g_player.x), fx::floorToInt(g_player.y), fx::floorToInt(g_player.z));
                if (feetBlk == BLK_PORTAL && g_portalCooldown == 0) {
                    if (++g_portalStayTicks >= 30) {
                        beginDimensionTransfer(g_world.dimension() == 0 ? 1 : 0);
                        break;
                    }
                } else {
                    g_portalStayTicks = 0;
                }
            }
            if (BlockEntities::tickFurnaces() && UiScreens::currentTab() == TAB_FURNACE) {
                UiScreens::markInventoryDirty();
            }
            Profiler::onGameTick();
            ticks++;
        }
        if (g_state != STATE_PLAYING) { prevTouch = touchHeld; continue; }

        if (renderFrame) {
            // Even VBlank: dedicated to fast 3D submission + glFlush(0) (~3-5 ms -> rock-solid 30 FPS!)
            const bool uw = g_player.eyeInWater;
            const bool sp = g_player.sprinting;
            const bool inCave = !uw && g_world.isEnclosedCave(g_player.x, g_player.eyeY(), g_player.z);
            const bool bedrockFog = (!uw && g_world.dimension() == 0 && g_player.y < fx::fromInt(13));
            if (uw != prevEyeInWater || sp != prevSprinting || inCave != prevInCave || bedrockFog != prevBedrockFog) {
                prevEyeInWater = uw;
                prevSprinting  = sp;
                prevInCave     = inCave;
                prevBedrockFog = bedrockFog;
                // Bedrock depth fog (13b) & cave fog (18b) keep 100% of visible stone walls within DS GPU polygon cap!
                int effDist = g_cfg.viewRadius * 8;
                if (bedrockFog)  effDist = fx::minVal(effDist, 13);
                else if (inCave) effDist = fx::minVal(effDist, 18);
                Renderer3D::setupProjection(effDist, uw, sp ? 78 : 70);
            }
            u8 skyR = 16, skyG = 23, skyB = 31;
            if (uw) {
                skyR = 2; skyG = 7; skyB = 16;   // deep rich aquatic underwater fog & void
            } else if (inCave || bedrockFog) {
                skyR = 2; skyG = 2; skyB = 3;    // dark subterranean cave & bedrock mist
            } else {
                g_world.skyColor(skyR, skyG, skyB);
            }
            Renderer3D::beginFrame(skyR, skyG, skyB);
            if (!uw && !inCave) {
                Renderer3D::drawSky(g_player.x, g_player.eyeY(), g_player.z, g_player.yawBrads, g_player.pitchBrads, g_world.worldTime(), g_world.skyLightScale(), g_world.dimension());
            }
            const int hurtRoll = (g_player.hurtTimer > 0) ? (g_player.hurtTimer * 95) : 0;
            Renderer3D::applyCamera(g_player.x, g_player.eyeY(), g_player.z, g_player.yawBrads, g_player.pitchBrads, hurtRoll);
            g_world.drawAll(g_player.x, g_player.eyeY(), g_player.z, g_player.yawBrads, g_player.pitchBrads);
            g_world.drawPrimedTnt();
            MobManager::drawAll(g_world);
            DropManager::drawAll(g_world);
            ProjectileManager::drawAll();
            if (inMapTab && cachedHit.hit) {
                if (mineActive && mineStage >= 0) {
                    Renderer3D::drawBlockBreakCracks(mineBX, mineBY, mineBZ, mineStage);
                }
                Renderer3D::drawSelectionWireframe(cachedHit.bx, cachedHit.by, cachedHit.bz);
            }
            // Draw translucent water AFTER opaque terrain, seabed & entities so POLY_TRANS_SET_DEPTH blends cleanly!
            g_world.drawWater(g_player.eyeY());
            const int px = fx::floorToInt(g_player.x);
            const int py = fx::floorToInt(g_player.eyeY());
            const int pz = fx::floorToInt(g_player.z);
            const int effSky = (g_world.getSkyLight(px, py, pz) * g_world.skyLightScale()) / 15;
            const int blkL   = g_world.getBlockLight(px, py, pz);
            const uint8_t heldId = g_inv.slot(g_selectedSlot).empty() ? (uint8_t)BLK_AIR : g_inv.slot(g_selectedSlot).id;
            Renderer3D::drawFirstPersonHeld(heldId, swingTimer, equipTimer, walkBobPhase, fx::maxVal(effSky, blkL),
                                            bowCharge, g_player.blocking, eatTimer);
            if (uw) {
                Renderer3D::drawUnderwaterOverlay(g_world.worldTime());
            }
            Renderer3D::endFrame();
            Profiler::onFrameRendered();
        } else {
            // Odd VBlank: dedicated to background music PCM refill & fast incremental chunk streaming (4 ms cap -> locked 30 FPS!)
            {
                static int caveHold = 0;
                if (g_world.dimension() == 1) {
                    caveHold = 60;
                    MusicPlayer::setContext(MusicPlayer::CTX_CAVE_EMBER);
                } else {
                    const int ex = fx::floorToInt(g_player.x);
                    const int ey = fx::floorToInt(g_player.eyeY());
                    const int ez = fx::floorToInt(g_player.z);
                    const bool inCave = (ey < 36 && g_world.getSkyLight(ex, ey, ez) <= 2);
                    if (inCave) { if (caveHold < 60) caveHold++; }
                    else        { if (caveHold > 0)  caveHold--; }
                    MusicPlayer::setContext(caveHold >= 45 ? MusicPlayer::CTX_CAVE_EMBER : MusicPlayer::CTX_OVERWORLD);
                }
            }
            MusicPlayer::update(true);
            g_world.update(g_player.x, g_player.eyeY(), g_player.z, prevInCave ? 6 : 4);
            HudOverlay::updateGameplay(g_player, g_world, g_cfg, false);
        }

        // Drive 60 FPS VRAM Bank E hardware OAM Achievement Toasts & Low-Battery Buddy (0 CPU/FPS impact!)
        Achievements::updateOam(false);
        swiWaitForVBlank();
        prevTouch = touchHeld;
        prevTouchJump = touchJumpHeld;
        prevTouchSneak = touchSneakHeld;
    }

    return 0;
}
