#include "video/Renderer3D.h"
#include "video/VramLayout.h"
#include "video/AtlasGen.h"
#include "world/Block.h"

namespace {
    u8 s_skyR = 16, s_skyG = 23, s_skyB = 31;
    float s_farP = 48.0f;
}

void Renderer3D::init() {
    VramLayout::initAll();
    videoSetMode(MODE_5_3D | DISPLAY_BG3_ACTIVE);

    glInit();
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_ANTIALIAS);
    glDisable(GL_ANTIALIAS);   // Crisp pixel-art blocks, matches DS LCE target
    glEnable(GL_BLEND);
    glEnable(GL_FOG);

    GFX_CLEAR_COLOR = RGB15(s_skyR, s_skyG, s_skyB) | BIT(15) | (31u << 16) | (63u << 24);
    glClearDepth(0x7FFF);
    glViewport(0, 0, 255, 191);

    setupProjection(20);
}

void Renderer3D::setupProjection(int renderDistBlocks, bool underwater, int fovDeg) {
    if (renderDistBlocks < 8) renderDistBlocks = 8;
    // Keep nearP small enough that near-plane corners (1.54 * 0.13 = 0.20b) stay strictly inside Player::HALF_W (0.30b),
    // preventing X-ray wall/pillar clipping when pressing or sneaking flush against blocks!
    const float nearP = 0.13f;
    // Keep farP >= 48 so world-space clouds (Y=74) & sun/moon never clip against the far plane!
    const float farP  = (renderDistBlocks + 16.0f > 48.0f) ? ((float)renderDistBlocks + 16.0f) : 48.0f;
    s_farP = farP;

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(fovDeg, 256.0f / 192.0f, nearP, farP);

    // Exact non-linear 15-bit DS hardware depth calculation:
    // depth15(d) = 0x7FFF * far * (d - near) / (d * (far - near))
    auto depth15 = [&](float d) -> int {
        if (d <= nearP) return 0;
        if (d >= farP)  return 0x7FFF;
        float z = (farP * (d - nearP)) / (d * (farP - nearP));
        int v = (int)(z * 32767.0f);
        if (v < 0) v = 0;
        if (v > 0x7FFF) v = 0x7FFF;
        return v;
    };

    // Underwater: smooth deep aquatic blue mist (1.5..14.0 blk).
    // Air: smooth atmospheric voxel horizon mist (starts ~25%, blends 100% into sky by ~78% of render distance -> zero chunk edge!)
    const float fogStart = underwater ? 1.5f  : ((float)renderDistBlocks * 0.25f);
    const float fogEnd   = underwater ? 14.0f : ((float)renderDistBlocks * 0.78f);
    const int dStart = depth15(fogStart);
    const int dEnd   = depth15(fogEnd > fogStart + 2.0f ? fogEnd : fogStart + 2.0f);
    const int span   = (dEnd > dStart) ? (dEnd - dStart) : 64;

    // Pick finest glFogShift (0..10) whose 32 steps (32 * (0x400 >> shift)) still cover [dStart, dEnd]
    int shift = 10;
    while (shift > 0 && (32 * (0x400 >> shift)) < span) shift--;

    glFogShift(shift);
    glFogColor(s_skyR, s_skyG, s_skyB, 31);
    const int stepDepth = (0x400 >> shift);
    for (int i = 0; i < 32; i++) {
        const int curD = dStart + i * stepDepth;
        int dens = 0;
        if (curD >= dEnd) {
            dens = 127;
        } else if (curD > dStart) {
            // Invert 15-bit depth back to exact linear world distance in blocks!
            const float z = (float)curD / 32767.0f;
            const float denom = farP - z * (farP - nearP);
            const float worldD = (denom > 0.001f) ? ((nearP * farP) / denom) : farP;
            float t = (worldD - fogStart) / (fogEnd - fogStart);
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            dens = (int)(t * 127.0f + 0.5f);
        }
        glFogDensity(i, dens);
    }
    glFogDensity(31, 127);
    glFogOffset((u16)dStart);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

void Renderer3D::beginFrame(u8 skyR, u8 skyG, u8 skyB) {
    s_skyR = skyR;
    s_skyG = skyG;
    s_skyB = skyB;
    // Enable rear-plane fog bit (BIT 15) so translucent far water over clear sky smoothly fades into horizon fog!
    GFX_CLEAR_COLOR = RGB15(skyR, skyG, skyB) | BIT(15) | (31u << 16) | (63u << 24);
    glFogColor(skyR, skyG, skyB, 31);
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FOG | POLY_ID(0));
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

void Renderer3D::drawSky(fx::fx32 camX, fx::fx32 camY, fx::fx32 camZ, int yawBrads, int pitchBrads, uint32_t worldTime, int skyScale, uint8_t dimension) {
    if (dimension != 0) return;   // Nether has no sun/moon/clouds

    glBindTexture(0, 0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glRotateXi((s16)pitchBrads);
    glRotateYi((s16)yawBrads);

    // 1. Sun & Moon orbit at distance (farP - 6) so they are ALWAYS behind all terrain & never clip!
    const int skyR = (int)(s_farP - 6.0f);
    glPolyFmt(POLY_ALPHA(30) | POLY_CULL_NONE | POLY_ID(55));
    glPushMatrix();
    // worldTime 6000 = noon (overhead +Y), 18000 = midnight (moon overhead +Y)
    const int orbitBrads = (int)(((worldTime + 18000u) % 24000u) * 32768u / 24000u);
    glRotateZi((s16)orbitBrads);

    // Sun quad at +Y = skyR (only draw while above/near horizon — never underneath the world!)
    if (worldTime < 13500u || worldTime > 22500u) {
        glPushMatrix();
        glTranslate3f32(0, fx::fromInt(skyR), 0);
        glColor(RGB15(31, 30, 20));
        glBegin(GL_QUADS);
        glVertex3v16(-12288, 0, -12288);
        glVertex3v16( 12288, 0, -12288);
        glVertex3v16( 12288, 0,  12288);
        glVertex3v16(-12288, 0,  12288);
        glEnd();
        glPopMatrix(1);
    }

    // Moon quad at -Y = -skyR (only draw during dusk/night/dawn — never shining up through the ocean floor at noon!)
    if (worldTime > 11500u && worldTime < 23800u) {
        glPushMatrix();
        glTranslate3f32(0, fx::fromInt(-skyR), 0);
        glColor(RGB15(25, 27, 31));
        glBegin(GL_QUADS);
        glVertex3v16(-10240, 0, -10240);
        glVertex3v16( 10240, 0, -10240);
        glVertex3v16( 10240, 0,  10240);
        glVertex3v16(-10240, 0,  10240);
        glEnd();
        glPopMatrix(1);
    }

    // Twinkling stars on the night dome (only when skyScale <= 10)
    if (skyScale <= 10) {
        const int sb = 16 + (10 - skyScale) * 2;
        glColor(RGB15(fx::minVal(31, sb), fx::minVal(31, sb), 31));
        static const int8_t STARS[12][3] = {
            {-22,-18,-12}, {18,-20,-10}, {-14,-22,16}, {20,-16,18},
            {-24,-14,6},   {10,-24,-18}, {-8,-24,-20}, {24,-14,-6},
            {-18,-18,20},  {16,-20,8},   {4,-26,12},   {-12,-22,-16}
        };
        for (int i = 0; i < 12; i++) {
            glPushMatrix();
            glTranslate3f32(fx::fromInt(STARS[i][0]), fx::fromInt(STARS[i][1]), fx::fromInt(STARS[i][2]));
            glBegin(GL_QUADS);
            glVertex3v16(-1200, 0, -1200);
            glVertex3v16( 1200, 0, -1200);
            glVertex3v16( 1200, 0,  1200);
            glVertex3v16(-1200, 0,  1200);
            glEnd();
            glPopMatrix(1);
        }
    }
    glPopMatrix(1);

    // 2. High-altitude world-space drifting voxel clouds (Y >= 74, smooth sub-pixel drift & soft horizon alpha fade!)
    const int cr = 10 + (skyScale * 21) / 15;
    const int cg = 11 + (skyScale * 20) / 15;
    const int cb = 14 + (skyScale * 17) / 15;
    const fx::fx32 cloudWorldY = fx::maxVal(fx::fromInt(74), camY + fx::fromInt(20));
    const fx::fx32 relY = cloudWorldY - camY;
    // Continuous sub-pixel drift along -X (~0.23 blocks/sec, wraps cleanly every 16 blocks)
    const fx::fx32 driftX = (fx::fx32)((worldTime * 48u) & 0x3FFFFFFFu);
    const fx::fx32 sampleX = camX + driftX;
    const int baseCellX = fx::floorToInt(sampleX) >> 4;   // 16-block cloud cells
    const int baseCellZ = fx::floorToInt(camZ) >> 4;

    for (int dz = -2; dz <= 2; dz++) {
        for (int dx = -2; dx <= 2; dx++) {
            const int cellX = baseCellX + dx;
            const int cellZ = baseCellZ + dz;
            const uint32_t h = ((uint32_t)cellX * 73856093u) ^ ((uint32_t)cellZ * 19349663u);
            if ((h & 3u) != 0) continue;   // ~25% density -> ~6-8 clean fluffy clouds overhead

            const fx::fx32 wx = fx::fromInt((cellX << 4) + 8) - sampleX;
            const fx::fx32 wz = fx::fromInt((cellZ << 4) + 8) - camZ;

            // Octagonal horizontal distance in blocks for smooth alpha fade before farP (zero clipping!)
            const int ax = fx::abs(wx) >> 12;
            const int az = fx::abs(wz) >> 12;
            const int dist = (ax > az) ? (ax + (az >> 1)) : (az + (ax >> 1));
            if (dist >= 28) continue;
            int alpha = 21;
            if (dist > 12) {
                alpha = (21 * (28 - dist)) / 16;
            }
            if (alpha <= 2) continue;

            // Varied crisp rectangular voxel cloud footprints (safe inside v16 [-32768..32767])
            const v16 hw = (v16)((h & 4u) ? 18432 : 14336);   // 4.5 or 3.5 blocks half-width
            const v16 hd = (v16)((h & 8u) ? 12288 : 8192);    // 3.0 or 2.0 blocks half-depth

            glPolyFmt(POLY_ALPHA(alpha) | POLY_CULL_NONE | POLY_ID(56));
            glColor(RGB15(cr, cg, cb));
            glPushMatrix();
            glTranslate3f32(wx, relY, wz);
            glBegin(GL_QUADS);
            glVertex3v16(-hw, 0, -hd);
            glVertex3v16( hw, 0, -hd);
            glVertex3v16( hw, 0,  hd);
            glVertex3v16(-hw, 0,  hd);
            glEnd();
            glPopMatrix(1);
        }
    }

    glPopMatrix(1);
}

void Renderer3D::applyCamera(fx::fx32 eyeX, fx::fx32 eyeY, fx::fx32 eyeZ, int yawBrads, int pitchBrads, int hurtRollBrads) {
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    // Standard FPS camera with optional BlockCraftDS hurt camera roll
    if (hurtRollBrads != 0) glRotateZi((s16)hurtRollBrads);
    glRotateXi((s16)pitchBrads);
    glRotateYi((s16)yawBrads);
    glTranslate3f32(-eyeX, -eyeY, -eyeZ);
}

void Renderer3D::drawSelectionWireframe(int bx, int by, int bz) {
    // Draw a subtle dark outline box around the targeted block (no texture)
    glBindTexture(0, 0);
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(60));
    glPushMatrix();
    glTranslate3f32(fx::fromInt(bx), fx::fromInt(by), fx::fromInt(bz));

    // Slightly expanded by ~0.008 blocks (32 in Q12) to avoid z-fighting
    const v16 lo = (v16)(-32);
    const v16 hi = (v16)(4096 + 32);
    const v16 t  = (v16)(110);   // thin ribbon thickness

    glColor3b(25, 25, 25);
    glBegin(GL_QUADS);
    // Top face 4 thin border edges
    glVertex3v16(lo, hi, lo); glVertex3v16(hi, hi, lo); glVertex3v16(hi, hi, (v16)(lo + t)); glVertex3v16(lo, hi, (v16)(lo + t));
    glVertex3v16(lo, hi, (v16)(hi - t)); glVertex3v16(hi, hi, (v16)(hi - t)); glVertex3v16(hi, hi, hi); glVertex3v16(lo, hi, hi);
    glVertex3v16(lo, hi, lo); glVertex3v16((v16)(lo + t), hi, lo); glVertex3v16((v16)(lo + t), hi, hi); glVertex3v16(lo, hi, hi);
    glVertex3v16((v16)(hi - t), hi, lo); glVertex3v16(hi, hi, lo); glVertex3v16(hi, hi, hi); glVertex3v16((v16)(hi - t), hi, hi);
    // Front (+Z) & Back (-Z) thin vertical corner posts
    glVertex3v16(lo, lo, hi); glVertex3v16((v16)(lo + t), lo, hi); glVertex3v16((v16)(lo + t), hi, hi); glVertex3v16(lo, hi, hi);
    glVertex3v16((v16)(hi - t), lo, hi); glVertex3v16(hi, lo, hi); glVertex3v16(hi, hi, hi); glVertex3v16((v16)(hi - t), hi, hi);
    glVertex3v16(lo, lo, lo); glVertex3v16((v16)(lo + t), lo, lo); glVertex3v16((v16)(lo + t), hi, lo); glVertex3v16(lo, hi, lo);
    glVertex3v16((v16)(hi - t), lo, lo); glVertex3v16(hi, lo, lo); glVertex3v16(hi, hi, lo); glVertex3v16((v16)(hi - t), hi, lo);
    glEnd();

    glPopMatrix(1);
}

void Renderer3D::drawBlockBreakCracks(int bx, int by, int bz, int stage0_9) {
    if (stage0_9 < 0) return;
    if (stage0_9 > 9) stage0_9 = 9;

    // built-in CC0 10-stage mining cracks in terrain.png row 15, cols 0..9 (0 extra VRAM!)
    glBindTexture(0, Atlas::textureId());
    glPolyFmt(POLY_ALPHA(22) | POLY_CULL_BACK | POLY_FOG | POLY_ID(61));
    glPushMatrix();
    glTranslate3f32(fx::fromInt(bx), fx::fromInt(by), fx::fromInt(bz));

    const uint16_t tile = (uint16_t)(Atlas::T_DESTROY_0 + stage0_9);
    const int u0 = (tile & 15) * 16;
    const int v0 = (tile >> 4) * 16;
    const t16 tu0 = (t16)(inttot16(u0) + 1);
    const t16 tv0 = (t16)(inttot16(v0) + 1);
    const t16 tu1 = (t16)(inttot16(u0 + 16) - 1);
    const t16 tv1 = (t16)(inttot16(v0 + 16) - 1);

    // Inflate by ~0.006 blocks (24 in Q12) so crack overlay never Z-fights with block faces
    const v16 lo = (v16)(-24);
    const v16 hi = (v16)(4096 + 24);
    glColor(RGB15(8, 8, 8));
    auto face = [&](v16 ax, v16 ay, v16 az, v16 bx2, v16 by2, v16 bz2,
                    v16 cx, v16 cy, v16 cz, v16 dx, v16 dy, v16 dz) {
        glBegin(GL_QUADS);
        glTexCoord2t16(tu0, tv1); glVertex3v16(ax,  ay,  az);
        glTexCoord2t16(tu1, tv1); glVertex3v16(bx2, by2, bz2);
        glTexCoord2t16(tu1, tv0); glVertex3v16(cx,  cy,  cz);
        glTexCoord2t16(tu0, tv0); glVertex3v16(dx,  dy,  dz);
        glEnd();
    };
    face(lo, hi, hi,  hi, hi, hi,  hi, hi, lo,  lo, hi, lo);   // +Y
    face(lo, lo, lo,  hi, lo, lo,  hi, lo, hi,  lo, lo, hi);   // -Y
    face(lo, lo, hi,  hi, lo, hi,  hi, hi, hi,  lo, hi, hi);   // +Z
    face(hi, lo, lo,  lo, lo, lo,  lo, hi, lo,  hi, hi, lo);   // -Z
    face(hi, lo, hi,  hi, lo, lo,  hi, hi, lo,  hi, hi, hi);   // +X
    face(lo, lo, lo,  lo, lo, hi,  lo, hi, hi,  lo, hi, lo);   // -X
    glPopMatrix(1);
}

void Renderer3D::drawFirstPersonHeld(uint8_t itemId, int swingTimer, int equipTimer, int walkBobPhase,
                                     int lightLevel15, int bowCharge, bool swordBlock, int eatTimer) {
    // Authentic BlockCraftDS first-person hand / 3D block / tool / charging bow / sword block / eating renderer
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    // Natural figure-8 BlockCraftDS walk bobbing (fixed-point sinLerp / cosLerp)
    const int bobX = (cosLerp((s16)walkBobPhase) * 42) >> 12;
    const int bobY = -fx::abs((sinLerp((s16)walkBobPhase) * 46) >> 12);

    // Smooth equip raise when switching hotbar slots (equipTimer counts down 8 -> 0)
    const int equipDropY = -(equipTimer * 165);

    // Bow charge pull-back + subtle tremble at full draw
    const int bowPullZ = (itemId == ITM_BOW && bowCharge > 0) ? (bowCharge * 22) : 0;
    const int bowJitter = (itemId == ITM_BOW && bowCharge >= 16) ? (((bowCharge & 1) ? 28 : -28)) : 0;

    // Sword blocking pose (defensive raised tilt across right-center) & Food eating bob
    const int blkOffX = swordBlock ? -340 : 0;
    const int blkOffY = swordBlock ?  240 : 0;
    const int blkOffZ = swordBlock ?  120 : 0;
    const int blkRotY = swordBlock ? fx::degToBrads(48) : 0;
    const int blkRotZ = swordBlock ? fx::degToBrads(38) : 0;
    const int eatOffX = (eatTimer > 0) ? -320 : 0;
    const int eatOffY = (eatTimer > 0) ? (220 + ((eatTimer & 2) ? 140 : -90)) : 0;

    // Authentic BlockCraftDS swing curve: fast punch forward/left + wrist roll, smooth recovery
    // Approximation of sin(sqrt(p)*PI) & sin(p*p*PI) using integer LUT for swingTimer 10..1
    static const int16_t SWING_ARC[11] = { 0, 1280, 2480, 3420, 3980, 4096, 3780, 3120, 2180, 1140, 260 };
    static const int16_t SWING_ROT[11] = { 0,  420, 1200, 2240, 3260, 3920, 4096, 3600, 2500, 1200, 220 };
    const int sIdx = fx::clamp(swingTimer, 0, 10);
    const int sArc = SWING_ARC[sIdx];   // 0..4096
    const int sRot = SWING_ROT[sIdx];   // 0..4096

    const int swingOffX = -(sArc * 560) >> 12;
    const int swingOffY =  (sArc * 190) >> 12;
    const int swingOffZ = -(sArc * 360) >> 12;
    const int swingRotX = -(sRot * 5800) >> 12;
    const int swingRotY =  (sArc * 3600) >> 12;
    const int swingRotZ =  (sRot * 2800) >> 12;

    const int shade = 10 + ((fx::clamp(lightLevel15, 0, 15) * 21) / 15);
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(58));

    if (itemId == BLK_AIR) {
        // Compact, authentic BlockCraftDS-proportioned 3D Steve right arm using built-in CC0 char.png
        const int cTex = Atlas::charTextureId();
        glBindTexture(0, cTex >= 0 ? cTex : 0);
        glTranslate3f32(1520 + bobX + swingOffX, -1300 + bobY + equipDropY + swingOffY, -1920 + swingOffZ);
        glRotateYi((s16)(fx::degToBrads(44) + swingRotY));
        glRotateXi((s16)(fx::degToBrads(-36) + swingRotX));
        glRotateZi((s16)(fx::degToBrads(-18) + swingRotZ));

        const v16 w = 205, h = 720, d = 205;
        auto armQuad = [&](int u0, int v0, int u1, int v1, int mult,
                           v16 ax, v16 ay, v16 az, v16 bx, v16 by, v16 bz,
                           v16 cx, v16 cy, v16 cz, v16 dx, v16 dy, v16 dz) {
            const int c = fx::clamp((shade * mult) / 31, 5, 31);
            glColor(RGB15(c, c, c));
            glBegin(GL_QUADS);
            glTexCoord2t16(inttot16(u0), inttot16(v1)); glVertex3v16(ax, ay, az);
            glTexCoord2t16(inttot16(u1), inttot16(v1)); glVertex3v16(bx, by, bz);
            glTexCoord2t16(inttot16(u1), inttot16(v0)); glVertex3v16(cx, cy, cz);
            glTexCoord2t16(inttot16(u0), inttot16(v0)); glVertex3v16(dx, dy, dz);
            glEnd();
        };
        // In char.png (64x64): arm side/front is x=40..56, y=20..32 (top=20 sleeve, bottom=32 fist), fist end=(48..52,16..20)
        // Note: on screen arm extends forward-upward, so top (+Y) is the fist end (skin) and bottom (-Y) is the cyan sleeve!
        armQuad(48, 16, 52, 20, 31,  -w,  h,  d,   w,  h,  d,   w,  h, -d,  -w,  h, -d);  // Fist end (+Y)
        armQuad(44, 32, 48, 20, 27,  -w, -h,  d,   w, -h,  d,   w,  h,  d,  -w,  h,  d);  // Outer face (+Z)
        armQuad(40, 32, 44, 20, 29,  -w, -h, -d,  -w, -h,  d,  -w,  h,  d,  -w,  h, -d);  // Inner face (-X, facing camera)
        armQuad(48, 32, 52, 20, 24,   w, -h,  d,   w, -h, -d,   w,  h, -d,   w,  h,  d);  // Right side (+X)
        armQuad(52, 32, 56, 20, 22,   w, -h, -d,  -w, -h, -d,  -w,  h, -d,   w,  h, -d);  // Back (-Z)
    } else if (Blocks::isPlaceable(itemId) && itemId != BLK_TORCH && itemId != BLK_RAIL &&
               itemId != BLK_LADDER && itemId != BLK_DOOR && itemId != BLK_BED && itemId != BLK_COBWEB &&
               itemId != BLK_TALL_GRASS && itemId != BLK_FLOWER_YELLOW && itemId != BLK_FLOWER_RED) {
        // Textured 3D mini-block using original terrain.png at classic BlockCraftDS 45-degree angle!
        glBindTexture(0, Atlas::textureId());
        glTranslate3f32(1420 + bobX + swingOffX, -1200 + bobY + equipDropY + swingOffY, -1880 + swingOffZ);
        glRotateYi((s16)(fx::degToBrads(45) + swingRotY));
        glRotateXi((s16)(fx::degToBrads(12) + swingRotX));
        glRotateZi((s16)swingRotZ);

        const ItemInfo& inf = Blocks::info(itemId);
        const v16 s = 365;
        auto faceQuad = [&](uint16_t tile, int mult,
                            v16 ax, v16 ay, v16 az, v16 bx, v16 by, v16 bz,
                            v16 cx, v16 cy, v16 cz, v16 dx, v16 dy, v16 dz) {
            const int idx = (int)(tile & 0xFFu);
            const int u0 = (idx & 15) * 16, v0 = (idx >> 4) * 16;
            const int u1 = u0 + 16, v1 = v0 + 16;
            int r = fx::clamp((shade * mult) / 31, 4, 31);
            glColor(RGB15(r, r, r));
            glBegin(GL_QUADS);
            glTexCoord2t16(inttot16(u0), inttot16(v1)); glVertex3v16(ax, ay, az);
            glTexCoord2t16(inttot16(u1), inttot16(v1)); glVertex3v16(bx, by, bz);
            glTexCoord2t16(inttot16(u1), inttot16(v0)); glVertex3v16(cx, cy, cz);
            glTexCoord2t16(inttot16(u0), inttot16(v0)); glVertex3v16(dx, dy, dz);
            glEnd();
        };
        faceQuad(inf.tileTop,  31, -s, s, s,   s, s, s,   s, s, -s,  -s, s, -s);
        faceQuad(inf.tileSide, 25, -s, -s, s,  s, -s, s,  s, s, s,   -s, s, s);
        faceQuad(inf.tileSide, 21, -s, -s, -s, -s, -s, s, -s, s, s,  -s, s, -s);
    } else {
        // Textured built-in CC0 tool / item / torch / charging bow from items.png or terrain.png
        const uint16_t tile = Blocks::info(itemId).tileSide;
        glBindTexture(0, Atlas::isItemsTile(tile) ? Atlas::itemsTextureId() : Atlas::textureId());
        glTranslate3f32(1380 + bobX + swingOffX + bowJitter + blkOffX + eatOffX,
                        -1120 + bobY + equipDropY + swingOffY + (bowPullZ >> 2) + blkOffY + eatOffY,
                        -1840 + swingOffZ + bowPullZ + blkOffZ);
        glRotateYi((s16)(fx::degToBrads(-28) + swingRotY + blkRotY));
        glRotateXi((s16)(fx::degToBrads(-12) + swingRotX));
        glRotateZi((s16)(fx::degToBrads(10) + swingRotZ + blkRotZ));

        const int idx = (int)(tile & 0xFFu);
        const int u0 = (idx & 15) * 16, v0 = (idx >> 4) * 16;
        const int u1 = u0 + 16, v1 = v0 + 16;
        const int c = (itemId == BLK_TORCH) ? 31 : fx::clamp(shade, 7, 31);
        const v16 s = 460;
        const v16 thick = 28;
        // Draw crisp front + subtle offset back layer to give authentic BlockCraftDS item thickness
        glColor(RGB15(c, c, c));
        glBegin(GL_QUADS);
        glTexCoord2t16(inttot16(u0), inttot16(v1)); glVertex3v16(-s, -s, thick);
        glTexCoord2t16(inttot16(u1), inttot16(v1)); glVertex3v16( s, -s, thick);
        glTexCoord2t16(inttot16(u1), inttot16(v0)); glVertex3v16( s,  s, thick);
        glTexCoord2t16(inttot16(u0), inttot16(v0)); glVertex3v16(-s,  s, thick);
        glEnd();
        const int cBack = fx::maxVal(4, c - 6);
        glColor(RGB15(cBack, cBack, cBack));
        glBegin(GL_QUADS);
        glTexCoord2t16(inttot16(u0), inttot16(v1)); glVertex3v16(-s, -s, -thick);
        glTexCoord2t16(inttot16(u1), inttot16(v1)); glVertex3v16( s, -s, -thick);
        glTexCoord2t16(inttot16(u1), inttot16(v0)); glVertex3v16( s,  s, -thick);
        glTexCoord2t16(inttot16(u0), inttot16(v0)); glVertex3v16(-s,  s, -thick);
        glEnd();
    }

    glPopMatrix(1);
}

void Renderer3D::drawUnderwaterOverlay(uint32_t worldTime) {
    // Classic subtle full-screen translucent water shimmer right in front of the camera (POLY_ID 59 != water 20)
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glBindTexture(0, Atlas::waterTextureId());
    glPolyFmt(POLY_ALPHA(7) | POLY_CULL_NONE | POLY_ID(59));

    // Tile 4x3 across the screen instead of stretching 1x1 so underwater clarity stays sharp and natural
    const int u0 = (int)((worldTime >> 2) & 15u);
    const int v0 = (int)((worldTime >> 3) & 15u);
    const int u1 = u0 + 64;
    const int v1 = v0 + 48;

    glTranslate3f32(0, 0, -1400);   // ~0.34 blocks in front of near=0.28
    glColor(RGB15(8, 16, 31));
    glBegin(GL_QUADS);
    glTexCoord2t16(inttot16(u0), inttot16(v1)); glVertex3v16(-2000, -1600, 0);
    glTexCoord2t16(inttot16(u1), inttot16(v1)); glVertex3v16( 2000, -1600, 0);
    glTexCoord2t16(inttot16(u1), inttot16(v0)); glVertex3v16( 2000,  1600, 0);
    glTexCoord2t16(inttot16(u0), inttot16(v0)); glVertex3v16(-2000,  1600, 0);
    glEnd();
    glPopMatrix(1);
}

void Renderer3D::drawDeathOverlay(int deathTicks) {
    // Classic BlockCraftDS smooth crimson-red translucent screen tint on death (ramps up over ~0.4s!)
    const int alpha = fx::clamp(2 + deathTicks, 2, 15);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glBindTexture(0, 0);
    glPolyFmt(POLY_ALPHA(alpha) | POLY_CULL_NONE | POLY_ID(62));
    glTranslate3f32(0, 0, -1350);   // directly in front of camera near plane
    glColor(RGB15(24, 2, 2));
    glBegin(GL_QUADS);
    glVertex3v16(-2000, -1600, 0);
    glVertex3v16( 2000, -1600, 0);
    glVertex3v16( 2000,  1600, 0);
    glVertex3v16(-2000,  1600, 0);
    glEnd();
    glPopMatrix(1);
}

void Renderer3D::endFrame() {
    glFlush(0);
}
