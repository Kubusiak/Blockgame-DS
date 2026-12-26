#ifndef VIDEO_SUBOAM_H
#define VIDEO_SUBOAM_H

#include <nds.h>

// Bottom-screen 60 FPS hardware OAM sprites mapped into VRAM Bank I (16 KB, VRAM_I_SUB_SPRITE).
namespace SubOam {
    void init();
    void enable();
    void updateGameplay(int selectedSlot, int yawBrads, bool minimapOn, bool sneaking);
    void hide();
}

#endif
