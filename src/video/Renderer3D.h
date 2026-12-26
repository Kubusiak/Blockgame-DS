#ifndef VIDEO_RENDERER3D_H
#define VIDEO_RENDERER3D_H

#include <nds.h>
#include "core/FixedMath.h"

namespace Renderer3D {
    void init();
    void setupProjection(int renderDistBlocks, bool underwater = false, int fovDeg = 70);
    void beginFrame(u8 skyR, u8 skyG, u8 skyB);
    void drawSky(fx::fx32 camX, fx::fx32 camY, fx::fx32 camZ, int yawBrads, int pitchBrads, uint32_t worldTime, int skyScale, uint8_t dimension);
    void applyCamera(fx::fx32 eyeX, fx::fx32 eyeY, fx::fx32 eyeZ, int yawBrads, int pitchBrads, int hurtRollBrads = 0);
    void drawSelectionWireframe(int bx, int by, int bz);
    void drawBlockBreakCracks(int bx, int by, int bz, int stage0_9);
    void drawFirstPersonHeld(uint8_t itemId, int swingTimer, int equipTimer, int walkBobPhase,
                             int lightLevel15, int bowCharge = 0, bool swordBlock = false, int eatTimer = 0);
    void drawUnderwaterOverlay(uint32_t worldTime);
    void drawDeathOverlay(int deathTicks);
    void endFrame();
}

#endif
