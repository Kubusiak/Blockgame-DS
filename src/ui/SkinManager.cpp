#include "ui/SkinManager.h"
#include "ui/UiScreens.h"
#include "world/WorldSave.h"
#include "video/PngLoader.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>

namespace {
    const char* const BUILTIN_NAMES[SkinManager::BUILTIN_COUNT] = {
        "Explorer",
        "Miner",
        "Knight",
        "Scout"
    };

    struct CustomSkinEntry {
        char name[16];       // display name (filename without .png)
        char path[96];       // full SD path /Blockgame/skins/<file>.png
    };

    CustomSkinEntry s_custom[SkinManager::MAX_CUSTOM];
    int s_customCount = 0;

    // Single shared 4 KB cache slot for skin preview rendering (zero heap allocs!)
    alignas(4) uint8_t  s_skinPx[64 * 64];
    alignas(4) uint16_t s_skinPal[256];
    int s_cachedId = -1;

    bool hasPngExt(const char* fn) {
        const size_t n = strlen(fn);
        return (n > 4 && strcasecmp(fn + n - 4, ".png") == 0);
    }

    bool ensureSkinLoaded(int skinId) {
        const int total = SkinManager::count();
        if (skinId < 0 || skinId >= total) skinId = 0;
        if (s_cachedId == skinId) return true;
        if (!SkinManager::loadSkinBuffers(skinId, s_skinPx, s_skinPal)) return false;
        for (int i = 0; i < 256; i++) s_skinPal[i] |= BIT(15);
        s_cachedId = skinId;
        return true;
    }

    void blitPart(u16* fb, int dstX, int dstY, int srcX, int srcY, int w, int h, int scale, bool mirrorX, bool skipZero) {
        for (int sy = 0; sy < h; sy++) {
            const uint8_t* row = s_skinPx + (srcY + sy) * 64 + srcX;
            for (int sx = 0; sx < w; sx++) {
                const uint8_t idx = row[mirrorX ? (w - 1 - sx) : sx];
                if (skipZero && idx == 0) continue;
                const u16 col = s_skinPal[idx];
                const int bx = dstX + sx * scale;
                const int by = dstY + sy * scale;
                for (int dy = 0; dy < scale; dy++) {
                    const int py = by + dy;
                    if ((unsigned)py >= 192u) continue;
                    u16* out = fb + py * 256;
                    for (int dx = 0; dx < scale; dx++) {
                        const int px = bx + dx;
                        if ((unsigned)px < 256u) out[px] = col;
                    }
                }
            }
        }
    }

    struct SavedOptionsFile {
        uint32_t magic;         // "OPT1"
        uint8_t  skinId;
        uint8_t  panoMode;
        uint8_t  musicEnabled;
        uint8_t  showPrompts;
        uint8_t  showMinimap;
        uint8_t  viewRadius;
        uint8_t  controlScheme; // 0=Stylus, 1=ABXY (A), 2=ABXY (B)
        uint8_t  autoJump;      // 0=OFF, 1=ON
        uint8_t  sensitivityP1; // 0=default(Medium), 1=Low, 2=Medium, 3=High
        uint8_t  invertY;       // 0=OFF, 1=ON
        uint8_t  sfxMode;       // 0=default(ON), 1=ON, 2=OFF
        uint8_t  tipsMode;      // 0=default(ON), 1=ON, 2=OFF
    };
    constexpr uint32_t OPT_MAGIC = 0x3154504Fu;

    struct SavedControlsFile {
        uint32_t magic;            // "CTL1"
        uint8_t  scheme;
        uint8_t  count;
        uint16_t pad;
        uint16_t binds[ACT_COUNT];
    };
    constexpr uint32_t CTL_MAGIC = 0x314C5443u;
}

void SkinManager::init() {
    s_customCount = 0;
    s_cachedId = -1;
    if (!WorldSave::isAvailable()) return;

    char skinsDir[64];
    WorldSave::buildPath(skinsDir, sizeof(skinsDir), "skins");
    DIR* dir = opendir(skinsDir);
    if (!dir) return;
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr && s_customCount < MAX_CUSTOM) {
        if (ent->d_name[0] == '.') continue;
        if (!hasPngExt(ent->d_name)) continue;

        CustomSkinEntry& e = s_custom[s_customCount++];
        snprintf(e.path, sizeof(e.path), "%.48s/%.44s", skinsDir, ent->d_name);
        // Strip .png extension and cap to 15 chars for clean UI display
        size_t baseLen = strlen(ent->d_name) - 4;
        if (baseLen >= sizeof(e.name)) baseLen = sizeof(e.name) - 1;
        memcpy(e.name, ent->d_name, baseLen);
        e.name[baseLen] = '\0';
    }
    closedir(dir);
}

void SkinManager::invalidateCache() {
    s_cachedId = -1;
}

int SkinManager::count() {
    return BUILTIN_COUNT + s_customCount;
}

const char* SkinManager::name(int skinId) {
    if (skinId >= 0 && skinId < BUILTIN_COUNT) return BUILTIN_NAMES[skinId];
    const int ci = skinId - BUILTIN_COUNT;
    if (ci >= 0 && ci < s_customCount) return s_custom[ci].name;
    return BUILTIN_NAMES[0];
}

const char* SkinManager::subtitle(int skinId) {
    if (skinId >= BUILTIN_COUNT && skinId < BUILTIN_COUNT + s_customCount) return "SD Custom Skin";
    return "";
}

bool SkinManager::loadSkinBuffers(int skinId, uint8_t* outPx, uint16_t* outPal) {
    if (!outPx || !outPal) return false;
    const int total = count();
    if (skinId < 0 || skinId >= total) skinId = 0;

    // 1. Custom SD skin (/Blockgame/skins/*.png)
    if (skinId >= BUILTIN_COUNT) {
        const int ci = skinId - BUILTIN_COUNT;
        if (PngLoader::loadToRgb256(s_custom[ci].path, 64, 64, outPx, outPal, true)) {
            return true;
        }
        skinId = 0;
    }

    // 2. Optional active Resource Pack override for default slot 0 (char.png or pack player skin)
    if (skinId == 0 && WorldSave::isAvailable()) {
        char charPng[160];
        char sheetDir[96];
        if (PngLoader::getActiveSheetDir(sheetDir, sizeof(sheetDir))) {
            snprintf(charPng, sizeof(charPng), "%.96s/char.png", sheetDir);
            if (PngLoader::loadToRgb256(charPng, 64, 64, outPx, outPal, true)) {
                return true;
            }
        }
        char packRoot[128];
        if (PngLoader::findResourcePackRoot(packRoot, sizeof(packRoot))) {
            snprintf(charPng, sizeof(charPng), "%.96s/entity/player/wide/steve.png", packRoot);
            if (PngLoader::loadToRgb256(charPng, 64, 64, outPx, outPal, true)) return true;
            snprintf(charPng, sizeof(charPng), "%.96s/entity/steve.png", packRoot);
            if (PngLoader::loadToRgb256(charPng, 64, 64, outPx, outPal, true)) return true;
        }
    }

    // 3. Built-in CC0 NitroFS skin
    char pImg[64], pPal[64];
    snprintf(pImg, sizeof(pImg), "nitro:/gfx/skins/skin_%d.img.bin", skinId);
    snprintf(pPal, sizeof(pPal), "nitro:/gfx/skins/skin_%d.pal.bin", skinId);
    FILE* fImg = fopen(pImg, "rb");
    FILE* fPal = fopen(pPal, "rb");
    if (!fImg || !fPal) {
        if (fImg) fclose(fImg);
        if (fPal) fclose(fPal);
        fImg = fopen("nitro:/gfx/char.img.bin", "rb");
        fPal = fopen("nitro:/gfx/char.pal.bin", "rb");
        if (!fImg || !fPal) {
            if (fImg) fclose(fImg);
            if (fPal) fclose(fPal);
            return false;
        }
    }
    const size_t n1 = fread(outPx,  1, 64 * 64, fImg);
    const size_t n2 = fread(outPal, 2, 256, fPal);
    fclose(fImg);
    fclose(fPal);
    return (n1 == 64 * 64 && n2 > 0);
}

void SkinManager::drawFullBody(u16* fb, int centerX, int topY, int scale, int skinId) {
    if (!fb || scale <= 0 || !ensureSkinLoaded(skinId)) return;

    // Subtle shadow footprint underneath feet
    const int footY = topY + 32 * scale;
    for (int y = footY; y < footY + 3 && y < 192; y++) {
        for (int x = centerX - 6 * scale; x < centerX + 6 * scale; x++) {
            if ((unsigned)x < 256u) {
                const u16 bg = fb[y * 256 + x];
                const int r = (bg & 31) >> 1;
                const int g = ((bg >> 5) & 31) >> 1;
                const int b = ((bg >> 10) & 31) >> 1;
                fb[y * 256 + x] = (u16)(0x8000 | r | (g << 5) | (b << 10));
            }
        }
    }

    // Standard BlockCraftDS 64x32 / 64x64 skin UV front layout (total 16x32 BlockCraftDS px)
    // Head: (8..15, 8..15) + Hat/Helmet overlay: (40..47, 8..15)
    blitPart(fb, centerX - 4 * scale, topY, 8,  8, 8, 8, scale, false, true);
    blitPart(fb, centerX - 4 * scale, topY, 40, 8, 8, 8, scale, false, true);

    // Torso: (20..27, 20..31)
    blitPart(fb, centerX - 4 * scale, topY + 8 * scale, 20, 20, 8, 12, scale, false, true);

    // Right arm (viewer's left) & Left arm (viewer's right, mirrored for classic 64x32 skins)
    blitPart(fb, centerX - 8 * scale, topY + 8 * scale, 44, 20, 4, 12, scale, false, true);
    blitPart(fb, centerX + 4 * scale, topY + 8 * scale, 44, 20, 4, 12, scale, true,  true);

    // Right leg & Left leg
    blitPart(fb, centerX - 4 * scale, topY + 20 * scale, 4, 20, 4, 12, scale, false, true);
    blitPart(fb, centerX,             topY + 20 * scale, 4, 20, 4, 12, scale, true,  true);
}

void SkinManager::drawFaceIcon(u16* fb, int dstX, int dstY, int sizePx, int skinId) {
    if (!fb || sizePx <= 0 || !ensureSkinLoaded(skinId)) return;

    for (int y = 0; y < sizePx; y++) {
        const int py = dstY + y;
        if ((unsigned)py >= 192u) continue;
        const int sy = (y * 8) / sizePx;
        const uint8_t* baseRow = s_skinPx + (8 + sy) * 64 + 8;
        const uint8_t* hatRow  = s_skinPx + (8 + sy) * 64 + 40;
        u16* out = fb + py * 256;
        for (int x = 0; x < sizePx; x++) {
            const int px = dstX + x;
            if ((unsigned)px >= 256u) continue;
            const int sx = (x * 8) / sizePx;
            uint8_t idx = hatRow[sx];
            if (idx == 0) idx = baseRow[sx];
            if (idx != 0) out[px] = s_skinPal[idx];
        }
    }
}

void SkinManager::loadSettings(GameSettings& cfg) {
    Controls::applyPreset(cfg, cfg.controlScheme);
    if (!WorldSave::isAvailable()) return;
    char optPath[64];
    WorldSave::buildPath(optPath, sizeof(optPath), "options.dat");
    FILE* f = fopen(optPath, "rb");
    if (f) {
        SavedOptionsFile d;
        const size_t n = fread(&d, 1, sizeof(d), f);
        fclose(f);
        if (n == sizeof(d) && d.magic == OPT_MAGIC) {
            cfg.skinId        = (d.skinId < (uint8_t)count()) ? (int)d.skinId : 0;
            cfg.panoMode      = (d.panoMode <= 2) ? (PanoramaMode)d.panoMode : PANO_AUTO;
            cfg.musicEnabled  = (d.musicEnabled != 0);
            cfg.showPrompts   = (d.showPrompts != 0);
            cfg.showMinimap   = (d.showMinimap != 0);
            if (d.viewRadius >= 1 && d.viewRadius <= 4) cfg.viewRadius = d.viewRadius;
            cfg.controlScheme = (d.controlScheme <= 2) ? (ControlScheme)d.controlScheme : CTRL_STYLUS;
            cfg.autoJump      = (d.autoJump != 0);
            cfg.sensitivity   = (d.sensitivityP1 >= 1 && d.sensitivityP1 <= 3) ? (uint8_t)(d.sensitivityP1 - 1) : 1;
            cfg.invertY       = (d.invertY != 0);
            cfg.sfxEnabled    = (d.sfxMode != 2);
            cfg.showTips      = (d.tipsMode != 2);
            Controls::applyPreset(cfg, cfg.controlScheme);
        }
    }

    char ctlPath[64];
    WorldSave::buildPath(ctlPath, sizeof(ctlPath), "controls.dat");
    FILE* fc = fopen(ctlPath, "rb");
    if (fc) {
        SavedControlsFile c;
        const size_t n = fread(&c, 1, sizeof(c), fc);
        fclose(fc);
        if (n == sizeof(c) && c.magic == CTL_MAGIC && c.count == ACT_COUNT) {
            if (c.scheme <= 2) cfg.controlScheme = (ControlScheme)c.scheme;
            for (int i = 0; i < ACT_COUNT; i++) cfg.binds[i] = c.binds[i];
        }
    }
}

void SkinManager::saveSettings(const GameSettings& cfg) {
    if (!WorldSave::isAvailable()) return;
    SavedOptionsFile d;
    memset(&d, 0, sizeof(d));
    d.magic         = OPT_MAGIC;
    d.skinId        = (uint8_t)((cfg.skinId >= 0 && cfg.skinId < count()) ? cfg.skinId : 0);
    d.panoMode      = (uint8_t)cfg.panoMode;
    d.musicEnabled  = cfg.musicEnabled ? 1 : 0;
    d.showPrompts   = cfg.showPrompts  ? 1 : 0;
    d.showMinimap   = cfg.showMinimap  ? 1 : 0;
    d.viewRadius    = (uint8_t)cfg.viewRadius;
    d.controlScheme = (uint8_t)cfg.controlScheme;
    d.autoJump      = cfg.autoJump ? 1 : 0;
    d.sensitivityP1 = (uint8_t)((cfg.sensitivity <= 2 ? cfg.sensitivity : 1) + 1);
    d.invertY       = cfg.invertY ? 1 : 0;
    d.sfxMode       = cfg.sfxEnabled ? 1 : 2;
    d.tipsMode      = cfg.showTips   ? 1 : 2;
    char optPath[64];
    WorldSave::buildPath(optPath, sizeof(optPath), "options.dat");
    FILE* f = fopen(optPath, "wb");
    if (f) {
        fwrite(&d, 1, sizeof(d), f);
        fclose(f);
    }

    SavedControlsFile c;
    memset(&c, 0, sizeof(c));
    c.magic  = CTL_MAGIC;
    c.scheme = (uint8_t)cfg.controlScheme;
    c.count  = ACT_COUNT;
    for (int i = 0; i < ACT_COUNT; i++) c.binds[i] = cfg.binds[i];
    char ctlPath[64];
    WorldSave::buildPath(ctlPath, sizeof(ctlPath), "controls.dat");
    FILE* fc = fopen(ctlPath, "wb");
    if (fc) {
        fwrite(&c, 1, sizeof(c), fc);
        fclose(fc);
    }
}
