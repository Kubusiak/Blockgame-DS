#include "audio/Sfx.h"
#include "world/Block.h"
#include "world/WorldSave.h"
#include "world/MobManager.h"
#include <nds.h>
#include <stdio.h>
#include <stdlib.h>

namespace {
    constexpr uint32_t SFX_MAGIC = 0x31584653u;   // "SFX1"

    enum ClipIdx : uint8_t {
        C_UI_CLICK = 0,
        C_CLICK,
        C_DIG_GRASS1,
        C_DIG_GRASS2,
        C_DIG_WOOD1,
        C_DIG_WOOD2,
        C_DIG_STONE1,
        C_DIG_STONE2,
        C_STEP_GRASS1,
        C_STEP_GRASS2,
        C_STEP_WOOD1,
        C_STEP_WOOD2,
        C_STEP_STONE1,
        C_STEP_STONE2,
        C_STEP_SAND1,
        C_STEP_SNOW1,
        C_HURT_PLAYER1,
        C_HURT_PLAYER2,
        C_PIG_SAY,
        C_PIG_HURT,
        C_SHEEP_SAY,
        C_SHEEP_HURT,
        C_ZOMBIE_SAY,
        C_ZOMBIE_HURT,
        C_PIGZOMBIE_SAY,
        C_PIGZOMBIE_HURT,
        C_SPLASH,
        C_DOOR_OPEN,
        C_COUNT
    };

    struct ClipEntry {
        uint32_t offset;
        uint32_t size;
        uint32_t rate;
    };

    uint8_t*  s_pakBuf = nullptr;
    uint32_t  s_pakLen = 0;
    uint32_t  s_clipCount = 0;
    ClipEntry s_entries[C_COUNT];
    uint32_t  s_alt = 0;
    bool      s_enabled = true;

    void playClip(uint8_t idx, uint8_t volume = 110, int rateJitter = 0) {
        if (!s_enabled || !s_pakBuf || idx >= s_clipCount) return;
        const ClipEntry& e = s_entries[idx];
        if (e.offset + e.size > s_pakLen || e.size == 0) return;
        int freq = (int)e.rate + rateJitter;
        if (freq < 4000) freq = 4000;
        soundPlaySample(s_pakBuf + e.offset, SoundFormat_8Bit, e.size, (u16)freq, volume, 64, false, 0);
    }

    int jitter() {
        s_alt = s_alt * 1664525u + 1013904223u;
        return (int)((s_alt >> 24) % 900u) - 450;
    }

    bool isWoodLike(uint8_t id) {
        return id == BLK_PLANKS || id == BLK_LOG || id == BLK_CRAFTING_TABLE ||
               id == BLK_CHEST || id == BLK_BOOKSHELF || id == BLK_FENCE ||
               id == BLK_DOOR || id == BLK_LADDER || id == BLK_BED || id == BLK_TORCH;
    }

    bool isGrassLike(uint8_t id) {
        return id == BLK_GRASS || id == BLK_DIRT || id == BLK_LEAVES || id == BLK_WOOL;
    }
}

void Sfx::init(bool nitroOk) {
    if (s_pakBuf) return;
    // Check <sd>/Blockgame/sfx/sfx.pak on SD card first, then fall back to built-in NitroFS!
    FILE* fp = nullptr;
    if (WorldSave::isAvailable()) {
        char p[80];
        WorldSave::buildPath(p, sizeof(p), "sfx/sfx.pak");
        fp = fopen(p, "rb");
    }
    if (!fp && nitroOk) fp = fopen("nitro:/sfx/sfx.pak", "rb");
    if (!fp) return;

    fseek(fp, 0, SEEK_END);
    const long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 16 || sz > 256 * 1024) {
        fclose(fp);
        return;
    }

    uint8_t* buf = (uint8_t*)malloc((size_t)sz);
    if (!buf) {
        fclose(fp);
        return;
    }
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) {
        free(buf);
        fclose(fp);
        return;
    }
    fclose(fp);

    const uint32_t* hdr = (const uint32_t*)buf;
    if (hdr[0] != SFX_MAGIC || hdr[1] == 0 || hdr[1] > C_COUNT) {
        free(buf);
        return;
    }
    s_clipCount = hdr[1];
    const ClipEntry* tab = (const ClipEntry*)(buf + 8);
    for (uint32_t i = 0; i < s_clipCount; i++) {
        s_entries[i] = tab[i];
    }
    s_pakBuf = buf;
    s_pakLen = (uint32_t)sz;
    DC_FlushRange(s_pakBuf, s_pakLen);
    soundEnable();
}

void Sfx::setEnabled(bool enabled) {
    s_enabled = enabled;
}

void Sfx::update() {
    // Hardware one-shot PCM channels auto-stop on ARM7 — zero CPU overhead!
}

void Sfx::uiClick() {
    playClip(C_UI_CLICK, 108, 0);
}

void Sfx::craftDone() {
    playClip(C_CLICK, 118, 900);
}

void Sfx::blockBreak(uint8_t blockId) {
    const uint8_t v = (uint8_t)(++s_alt & 1u);
    if (isWoodLike(blockId))       playClip((uint8_t)(C_DIG_WOOD1 + v),  116, jitter());
    else if (isGrassLike(blockId)) playClip((uint8_t)(C_DIG_GRASS1 + v), 116, jitter());
    else if (blockId == BLK_SAND)  playClip(C_STEP_SAND1,                118, jitter());
    else if (blockId == BLK_SNOW)  playClip(C_STEP_SNOW1,                118, jitter());
    else                           playClip((uint8_t)(C_DIG_STONE1 + v), 116, jitter());
}

void Sfx::blockPlace(uint8_t blockId) {
    const uint8_t v = (uint8_t)(++s_alt & 1u);
    if (isWoodLike(blockId))       playClip((uint8_t)(C_DIG_WOOD1 + v),  104, -600);
    else if (isGrassLike(blockId)) playClip((uint8_t)(C_DIG_GRASS1 + v), 104, -600);
    else if (blockId == BLK_SAND)  playClip(C_STEP_SAND1,                104, -500);
    else if (blockId == BLK_SNOW)  playClip(C_STEP_SNOW1,                104, -500);
    else                           playClip((uint8_t)(C_DIG_STONE1 + v), 104, -600);
}

void Sfx::mineHit(uint8_t blockId) {
    const uint8_t v = (uint8_t)(++s_alt & 1u);
    if (isWoodLike(blockId))       playClip((uint8_t)(C_STEP_WOOD1 + v),  72, jitter() + 300);
    else if (isGrassLike(blockId)) playClip((uint8_t)(C_STEP_GRASS1 + v), 72, jitter() + 300);
    else if (blockId == BLK_SAND)  playClip(C_STEP_SAND1,                 72, jitter() + 300);
    else if (blockId == BLK_SNOW)  playClip(C_STEP_SNOW1,                 72, jitter() + 300);
    else                           playClip((uint8_t)(C_STEP_STONE1 + v), 76, jitter() + 300);
}

void Sfx::doorToggle() {
    playClip(C_DOOR_OPEN, 114, jitter());
}

void Sfx::toolBreak() {
    playClip(C_DIG_WOOD1, 125, -1800);
    playClip(C_DIG_STONE1, 118, 1200);
}

void Sfx::explode() {
    // Punchy low-pitched layered blast using existing sfx.pak samples (0 extra RAM!)
    playClip(C_DIG_STONE1, 127, -3800);
    playClip(C_SPLASH,     122, -3200);
}

void Sfx::boomerFuse() {
    // Tense high-pitched sizzle warning before Boomer detonation!
    playClip(C_SPLASH, 118, 3600);
}

void Sfx::itemPickup() {
    // Crisp high-pitched BlockCraftDS "pop" pickup sound using existing sfx.pak (0 extra RAM!)
    playClip(C_CLICK, 108, 2800 + (jitter() >> 1));
}

void Sfx::eatFood() {
    // Crisp munching crunch SFX when eating food
    playClip((uint8_t)(C_DIG_GRASS1 + (++s_alt & 1u)), 112, 2200 + jitter());
}

void Sfx::step(uint8_t blockId) {
    const uint8_t v = (uint8_t)(++s_alt & 1u);
    if (blockId == BLK_SAND || blockId == BLK_SANDSTONE) playClip(C_STEP_SAND1, 68, jitter());
    else if (blockId == BLK_SNOW)                        playClip(C_STEP_SNOW1, 68, jitter());
    else if (isWoodLike(blockId))                        playClip((uint8_t)(C_STEP_WOOD1 + v), 68, jitter());
    else if (isGrassLike(blockId))                       playClip((uint8_t)(C_STEP_GRASS1 + v), 68, jitter());
    else                                                 playClip((uint8_t)(C_STEP_STONE1 + v), 68, jitter());
}

void Sfx::playerHurt() {
    playClip((uint8_t)(C_HURT_PLAYER1 + (++s_alt & 1u)), 122, jitter());
}

void Sfx::mobHurt(uint8_t mobType) {
    switch (mobType) {
        case MOB_PIG:      playClip(C_PIG_HURT,       114, jitter()); break;
        case MOB_SHEEP:    playClip(C_SHEEP_HURT,     114, jitter()); break;
        case MOB_COW:      playClip(C_PIG_HURT,       114, -2200 + jitter()); break;
        case MOB_CHICKEN:  playClip(C_SHEEP_HURT,     106,  3200 + jitter()); break;
        case MOB_SKELETON: playClip(C_DIG_STONE1,     112,  1400 + jitter()); break;
        case MOB_SPIDER:   playClip(C_ZOMBIE_HURT,    108,  2400 + jitter()); break;
        case MOB_BOOMER:   playClip(C_DIG_GRASS1,     116, -800 + jitter()); break;
        case MOB_SETTLER:  playClip(C_HURT_PLAYER1,   108, -800 + jitter()); break;
        case MOB_SENTINEL: playClip(C_DIG_STONE1,     118, -2400 + jitter()); break;
        case MOB_DOG:      playClip(C_PIG_HURT,       112,  2600 + jitter()); break;
        case MOB_ZOMBIE:   playClip(C_ZOMBIE_HURT,    114, jitter()); break;
        default:           playClip(C_PIGZOMBIE_HURT, 114, jitter()); break;
    }
}

void Sfx::mobSay(uint8_t mobType) {
    switch (mobType) {
        case MOB_PIG:      playClip(C_PIG_SAY,       78, jitter()); break;
        case MOB_SHEEP:    playClip(C_SHEEP_SAY,     78, jitter()); break;
        case MOB_COW:      playClip(C_PIG_SAY,       82, -2400 + jitter()); break;
        case MOB_CHICKEN:  playClip(C_SHEEP_SAY,     72,  3400 + jitter()); break;
        case MOB_SKELETON: playClip(C_STEP_STONE1,   76,  1800 + jitter()); break;
        case MOB_SPIDER:   playClip(C_ZOMBIE_SAY,    72,  2600 + jitter()); break;
        case MOB_BOOMER:   break;   // Boomers stay silently stealthy until fusing!
        case MOB_SETTLER:  playClip(C_SHEEP_SAY,      76, -1200 + jitter()); break;
        case MOB_SENTINEL: playClip(C_STEP_STONE1,    84, -2200 + jitter()); break;
        case MOB_DOG:      playClip(C_PIG_SAY,        86,  2800 + jitter()); break;
        case MOB_ZOMBIE:   playClip(C_ZOMBIE_SAY,    82, jitter()); break;
        default:           playClip(C_PIGZOMBIE_SAY, 82, jitter()); break;
    }
}

void Sfx::splash() {
    playClip(C_SPLASH, 108, jitter());
}
