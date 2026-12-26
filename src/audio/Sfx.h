#ifndef AUDIO_SFX_H
#define AUDIO_SFX_H

#include <stdint.h>

// Original BlockCraftDS 8-bit signed PCM sound effects loaded once from nitro:/sfx/sfx.pak (~88 KB RAM).
// Played non-blocking on Nintendo DS ARM7 hardware channels alongside streaming CC0 music.
namespace Sfx {
    void init(bool nitroOk);
    void setEnabled(bool enabled);
    void update();

    void uiClick();
    void craftDone();
    void blockBreak(uint8_t blockId = 1);
    void blockPlace(uint8_t blockId = 1);
    void mineHit(uint8_t blockId);
    void doorToggle();
    void toolBreak();
    void explode();
    void boomerFuse();
    void itemPickup();
    void eatFood();
    void step(uint8_t blockId);
    void playerHurt();
    void mobHurt(uint8_t mobType);
    void mobSay(uint8_t mobType);
    void splash();
}

#endif
