#include "world/Chunk.h"
#include "world/World.h"
#include "video/AtlasGen.h"
#include "core/FixedMath.h"
#include <stdlib.h>
#include <string.h>

namespace {
    // Shared scratch buffer for building one 8x8x8 section display list before allocating exact trimmed size.
    // Worst-case quad takes 16 words -> 384 quads = 6,144 words (24 KB), static once for all chunks!
    constexpr int SCRATCH_MAX_WORDS = 6144;
    u32 s_scratch[SCRATCH_MAX_WORDS];

    class DlBuilder {
    public:
        void begin() {
            m_len = 1;   // word 0 holds total command word count
            m_quads = 0;
            m_started = false;
        }

        // Emits one textured, shaded quad in local section coords [-4..+4] (x,y,z in 0..8 -> shifted by -4).
        void emitQuad(int x0, int y0, int z0,
                      int x1, int y1, int z1,
                      int x2, int y2, int z2,
                      int x3, int y3, int z3,
                      uint8_t tile, u16 rgb15) {
            if (m_len + 18 >= SCRATCH_MAX_WORDS) return;
            if (!m_started) {
                s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_BEGIN, FIFO_NOP, FIFO_NOP, FIFO_NOP);
                s_scratch[m_len++] = GL_QUADS;
                m_started = true;
            }

            const int u0 = (tile & 15) * 16;
            const int v0 = (tile >> 4) * 16;
            const int u1 = u0 + 16;
            const int v1 = v0 + 16;

            // Inset UVs by 1/16 texel to prevent DS hardware neighbor-tile edge bleeding
            const t16 tu0 = (t16)(inttot16(u0) + 1);
            const t16 tv0 = (t16)(inttot16(v0) + 1);
            const t16 tu1 = (t16)(inttot16(u1) - 1);
            const t16 tv1 = (t16)(inttot16(v1) - 1);

            const u32 uv0 = TEXTURE_PACK(tu0, tv1);
            const u32 uv1 = TEXTURE_PACK(tu1, tv1);
            const u32 uv2 = TEXTURE_PACK(tu1, tv0);
            const u32 uv3 = TEXTURE_PACK(tu0, tv0);

            // Micro-seal section boundaries (0 and 8) by ±20 in Q12 (~0.005 blocks) so adjacent 8x8x8 sections
            // transformed by separate glTranslate3f32 matrices NEVER open 1-pixel fixed-point sky cracks on walls/roofs!
            auto toV16 = [](int c) -> v16 {
                int v = (c - 4) << 12;
                if (c == 0)      v -= 20;
                else if (c == 8) v += 20;
                return (v16)v;
            };
            const v16 vx0 = toV16(x0), vy0 = toV16(y0), vz0 = toV16(z0);
            const v16 vx1 = toV16(x1), vy1 = toV16(y1), vz1 = toV16(z1);
            const v16 vx2 = toV16(x2), vy2 = toV16(y2), vz2 = toV16(z2);
            const v16 vx3 = toV16(x3), vy3 = toV16(y3), vz3 = toV16(z3);

            // Command packet 1: COLOR, TEX_COORD(v0), VERTEX16(v0), TEX_COORD(v1)
            s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_COLOR, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_TEX_COORD);
            s_scratch[m_len++] = (u32)rgb15;
            s_scratch[m_len++] = uv0;
            s_scratch[m_len++] = VERTEX_PACK(vx0, vy0);
            s_scratch[m_len++] = (u32)(u16)vz0;
            s_scratch[m_len++] = uv1;

            // Command packet 2: VERTEX16(v1), TEX_COORD(v2), VERTEX16(v2), TEX_COORD(v3)
            s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_TEX_COORD);
            s_scratch[m_len++] = VERTEX_PACK(vx1, vy1);
            s_scratch[m_len++] = (u32)(u16)vz1;
            s_scratch[m_len++] = uv2;
            s_scratch[m_len++] = VERTEX_PACK(vx2, vy2);
            s_scratch[m_len++] = (u32)(u16)vz2;
            s_scratch[m_len++] = uv3;

            // Command packet 3: VERTEX16(v3)
            s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_NOP, FIFO_NOP, FIFO_NOP);
            s_scratch[m_len++] = VERTEX_PACK(vx3, vy3);
            s_scratch[m_len++] = (u32)(u16)vz3;

            m_quads++;
        }

        // Emits a greedy-merged horizontal water surface quad using the 16x16 repeating water texture!
        void emitWaterTopQuad(int x0, int z0, int x1, int z1, v16 vy, u16 rgb15) {
            if (m_len + 18 >= SCRATCH_MAX_WORDS) return;
            if (!m_started) {
                s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_BEGIN, FIFO_NOP, FIFO_NOP, FIFO_NOP);
                s_scratch[m_len++] = GL_QUADS;
                m_started = true;
            }
            const t16 tu1 = inttot16((x1 - x0) * 16);
            const t16 tv1 = inttot16((z1 - z0) * 16);
            const u32 uv0 = TEXTURE_PACK(0,   tv1);
            const u32 uv1 = TEXTURE_PACK(tu1, tv1);
            const u32 uv2 = TEXTURE_PACK(tu1, 0);
            const u32 uv3 = TEXTURE_PACK(0,   0);

            const v16 vx0 = (v16)((x0 - 4) << 12), vx1 = (v16)((x1 - 4) << 12);
            const v16 vz0 = (v16)((z0 - 4) << 12), vz1 = (v16)((z1 - 4) << 12);

            s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_COLOR, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_TEX_COORD);
            s_scratch[m_len++] = (u32)rgb15;
            s_scratch[m_len++] = uv0;
            s_scratch[m_len++] = VERTEX_PACK(vx0, vy);
            s_scratch[m_len++] = (u32)(u16)vz1;
            s_scratch[m_len++] = uv1;

            s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_TEX_COORD);
            s_scratch[m_len++] = VERTEX_PACK(vx1, vy);
            s_scratch[m_len++] = (u32)(u16)vz1;
            s_scratch[m_len++] = uv2;
            s_scratch[m_len++] = VERTEX_PACK(vx1, vy);
            s_scratch[m_len++] = (u32)(u16)vz0;
            s_scratch[m_len++] = uv3;

            s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_NOP, FIFO_NOP, FIFO_NOP);
            s_scratch[m_len++] = VERTEX_PACK(vx0, vy);
            s_scratch[m_len++] = (u32)(u16)vz0;
            m_quads++;
        }

        // Emits a greedy-merged submerged seabed sand quad with crisp 1:1 repeating UVs and a 0.006-block
        // micro-overlap skirt (±24 in Q12) so fixed-point T-junction cracks are mathematically impossible!
        void emitSeabedTopQuad(int x0, int z0, int x1, int z1, int yTop, u16 rgb15) {
            if (m_len + 18 >= SCRATCH_MAX_WORDS) return;
            if (!m_started) {
                s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_BEGIN, FIFO_NOP, FIFO_NOP, FIFO_NOP);
                s_scratch[m_len++] = GL_QUADS;
                m_started = true;
            }
            const t16 tu1 = inttot16((x1 - x0) * 16);
            const t16 tv1 = inttot16((z1 - z0) * 16);
            const u32 uv0 = TEXTURE_PACK(0,   tv1);
            const u32 uv1 = TEXTURE_PACK(tu1, tv1);
            const u32 uv2 = TEXTURE_PACK(tu1, 0);
            const u32 uv3 = TEXTURE_PACK(0,   0);

            const v16 vy  = (v16)((yTop - 4) << 12);
            const v16 vx0 = (v16)(((x0 - 4) << 12) - 64);
            const v16 vx1 = (v16)(((x1 - 4) << 12) + 64);
            const v16 vz0 = (v16)(((z0 - 4) << 12) - 64);
            const v16 vz1 = (v16)(((z1 - 4) << 12) + 64);

            s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_COLOR, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_TEX_COORD);
            s_scratch[m_len++] = (u32)rgb15;
            s_scratch[m_len++] = uv0;
            s_scratch[m_len++] = VERTEX_PACK(vx0, vy);
            s_scratch[m_len++] = (u32)(u16)vz1;
            s_scratch[m_len++] = uv1;

            s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_TEX_COORD);
            s_scratch[m_len++] = VERTEX_PACK(vx1, vy);
            s_scratch[m_len++] = (u32)(u16)vz1;
            s_scratch[m_len++] = uv2;
            s_scratch[m_len++] = VERTEX_PACK(vx1, vy);
            s_scratch[m_len++] = (u32)(u16)vz0;
            s_scratch[m_len++] = uv3;

            s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_NOP, FIFO_NOP, FIFO_NOP);
            s_scratch[m_len++] = VERTEX_PACK(vx0, vy);
            s_scratch[m_len++] = (u32)(u16)vz0;
            m_quads++;
        }

        // Emits one vertical side quad for flowing/exposed water edges using repeating 16x16 water UVs
        void emitWaterSideQuad(v16 ax, v16 ay, v16 az, v16 bx, v16 by, v16 bz,
                               v16 cx, v16 cy, v16 cz, v16 dx, v16 dy, v16 dz, u16 rgb15) {
            if (m_len + 18 >= SCRATCH_MAX_WORDS) return;
            if (!m_started) {
                s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_BEGIN, FIFO_NOP, FIFO_NOP, FIFO_NOP);
                s_scratch[m_len++] = GL_QUADS;
                m_started = true;
            }
            const u32 uv0 = TEXTURE_PACK(0, inttot16(16));
            const u32 uv1 = TEXTURE_PACK(inttot16(16), inttot16(16));
            const u32 uv2 = TEXTURE_PACK(inttot16(16), 0);
            const u32 uv3 = TEXTURE_PACK(0, 0);

            s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_COLOR, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_TEX_COORD);
            s_scratch[m_len++] = (u32)rgb15;
            s_scratch[m_len++] = uv0;
            s_scratch[m_len++] = VERTEX_PACK(ax, ay);
            s_scratch[m_len++] = (u32)(u16)az;
            s_scratch[m_len++] = uv1;

            s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_TEX_COORD);
            s_scratch[m_len++] = VERTEX_PACK(bx, by);
            s_scratch[m_len++] = (u32)(u16)bz;
            s_scratch[m_len++] = uv2;
            s_scratch[m_len++] = VERTEX_PACK(cx, cy);
            s_scratch[m_len++] = (u32)(u16)cz;
            s_scratch[m_len++] = uv3;

            s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_NOP, FIFO_NOP, FIFO_NOP);
            s_scratch[m_len++] = VERTEX_PACK(dx, dy);
            s_scratch[m_len++] = (u32)(u16)dz;
            m_quads++;
        }

        // Emits a thin 3D torch post centered inside local block (lx, ly, lz)
        void emitTorch(int lx, int ly, int lz, uint8_t tile) {
            if (m_len + 96 >= SCRATCH_MAX_WORDS) return;
            if (!m_started) {
                s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_BEGIN, FIFO_NOP, FIFO_NOP, FIFO_NOP);
                s_scratch[m_len++] = GL_QUADS;
                m_started = true;
            }
            const int u0 = (tile & 15) * 16 + 6;
            const int v0 = (tile >> 4) * 16 + 4;
            const int u1 = u0 + 4;
            const int v1 = v0 + 12;
            // Inset UVs by 1/16 texel to prevent DS hardware neighbor-tile edge bleeding
            const t16 tu0 = (t16)(inttot16(u0) + 1);
            const t16 tv0 = (t16)(inttot16(v0) + 1);
            const t16 tu1 = (t16)(inttot16(u1) - 1);
            const t16 tv1 = (t16)(inttot16(v1) - 1);

            const u32 uv0 = TEXTURE_PACK(tu0, tv1);
            const u32 uv1 = TEXTURE_PACK(tu1, tv1);
            const u32 uv2 = TEXTURE_PACK(tu1, tv0);
            const u32 uv3 = TEXTURE_PACK(tu0, tv0);

            const v16 x0 = (v16)(((lx - 4) << 12) + 1664);
            const v16 x1 = (v16)(((lx - 4) << 12) + 2432);
            const v16 y0 = (v16)(((ly - 4) << 12));
            const v16 y1 = (v16)(((ly - 4) << 12) + 2816);
            const v16 z0 = (v16)(((lz - 4) << 12) + 1664);
            const v16 z1 = (v16)(((lz - 4) << 12) + 2432);

            auto rawQuad = [&](v16 ax, v16 ay, v16 az, v16 bx, v16 by, v16 bz,
                               v16 cx, v16 cy, v16 cz, v16 dx, v16 dy, v16 dz, u16 col) {
                s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_COLOR, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_TEX_COORD);
                s_scratch[m_len++] = (u32)col;
                s_scratch[m_len++] = uv0;
                s_scratch[m_len++] = VERTEX_PACK(ax, ay);
                s_scratch[m_len++] = (u32)(u16)az;
                s_scratch[m_len++] = uv1;
                s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_TEX_COORD);
                s_scratch[m_len++] = VERTEX_PACK(bx, by);
                s_scratch[m_len++] = (u32)(u16)bz;
                s_scratch[m_len++] = uv2;
                s_scratch[m_len++] = VERTEX_PACK(cx, cy);
                s_scratch[m_len++] = (u32)(u16)cz;
                s_scratch[m_len++] = uv3;
                s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_NOP, FIFO_NOP, FIFO_NOP);
                s_scratch[m_len++] = VERTEX_PACK(dx, dy);
                s_scratch[m_len++] = (u32)(u16)dz;
                m_quads++;
            };
            const u16 glow = RGB15(31, 29, 24);
            rawQuad(x0, y0, z1,  x1, y0, z1,  x1, y1, z1,  x0, y1, z1, glow); // +Z
            rawQuad(x1, y0, z0,  x0, y0, z0,  x0, y1, z0,  x1, y1, z0, glow); // -Z
            rawQuad(x1, y0, z1,  x1, y0, z0,  x1, y1, z0,  x1, y1, z1, glow); // +X
            rawQuad(x0, y0, z0,  x0, y0, z1,  x0, y1, z1,  x0, y1, z0, glow); // -X
            rawQuad(x0, y1, z1,  x1, y1, z1,  x1, y1, z0,  x0, y1, z0, RGB15(31, 30, 18)); // flame top
        }

        // Crossed 3D X-plant (Tall Grass, Dandelion, Rose) — 4 crisp cutout quads (both faces visible under backface culling)
        void emitCrossPlant(int lx, int ly, int lz, uint8_t tile, u16 col) {
            if (m_len + 64 >= SCRATCH_MAX_WORDS) return;
            if (!m_started) {
                s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_BEGIN, FIFO_NOP, FIFO_NOP, FIFO_NOP);
                s_scratch[m_len++] = GL_QUADS;
                m_started = true;
            }
            const int u0 = (tile & 15) * 16;
            const int v0 = (tile >> 4) * 16;
            const t16 tu0 = (t16)(inttot16(u0) + 1);
            const t16 tv0 = (t16)(inttot16(v0) + 1);
            const t16 tu1 = (t16)(inttot16(u0 + 16) - 1);
            const t16 tv1 = (t16)(inttot16(v0 + 16) - 1);

            const u32 uv0 = TEXTURE_PACK(tu0, tv1);
            const u32 uv1 = TEXTURE_PACK(tu1, tv1);
            const u32 uv2 = TEXTURE_PACK(tu1, tv0);
            const u32 uv3 = TEXTURE_PACK(tu0, tv0);

            const v16 x0 = (v16)(((lx - 4) << 12) + 512);
            const v16 x1 = (v16)(((lx - 4) << 12) + 3584);
            const v16 y0 = (v16)(((ly - 4) << 12));
            const v16 y1 = (v16)(((ly - 4) << 12) + 3686);
            const v16 z0 = (v16)(((lz - 4) << 12) + 512);
            const v16 z1 = (v16)(((lz - 4) << 12) + 3584);

            auto rawQuad = [&](v16 ax, v16 ay, v16 az, v16 bx, v16 by, v16 bz,
                               v16 cx, v16 cy, v16 cz, v16 dx, v16 dy, v16 dz) {
                s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_COLOR, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_TEX_COORD);
                s_scratch[m_len++] = (u32)col;
                s_scratch[m_len++] = uv0;
                s_scratch[m_len++] = VERTEX_PACK(ax, ay);
                s_scratch[m_len++] = (u32)(u16)az;
                s_scratch[m_len++] = uv1;
                s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_TEX_COORD);
                s_scratch[m_len++] = VERTEX_PACK(bx, by);
                s_scratch[m_len++] = (u32)(u16)bz;
                s_scratch[m_len++] = uv2;
                s_scratch[m_len++] = VERTEX_PACK(cx, cy);
                s_scratch[m_len++] = (u32)(u16)cz;
                s_scratch[m_len++] = uv3;
                s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_VERTEX16, FIFO_NOP, FIFO_NOP, FIFO_NOP);
                s_scratch[m_len++] = VERTEX_PACK(dx, dy);
                s_scratch[m_len++] = (u32)(u16)dz;
                m_quads++;
            };
            // Diagonal 1 (both sides)
            rawQuad(x0, y0, z0,  x1, y0, z1,  x1, y1, z1,  x0, y1, z0);
            rawQuad(x1, y0, z1,  x0, y0, z0,  x0, y1, z0,  x1, y1, z1);
            // Diagonal 2 (both sides)
            rawQuad(x0, y0, z1,  x1, y0, z0,  x1, y1, z0,  x0, y1, z1);
            rawQuad(x1, y0, z0,  x0, y0, z1,  x0, y1, z1,  x1, y1, z0);
        }

        u32* finish(uint16_t& outQuads, uint32_t& outBytes) {
            outQuads = (uint16_t)m_quads;
            outBytes = 0;
            if (!m_started || m_quads == 0) return nullptr;
            if (m_len + 1 < SCRATCH_MAX_WORDS) {
                s_scratch[m_len++] = FIFO_COMMAND_PACK(FIFO_END, FIFO_NOP, FIFO_NOP, FIFO_NOP);
            }
            s_scratch[0] = (u32)(m_len - 1);
            const uint32_t bytes = (uint32_t)m_len * 4u;
            u32* buf = (u32*)malloc(bytes);
            if (!buf) return nullptr;
            memcpy(buf, s_scratch, bytes);
            // Flush ARM9 write-back D-cache to Main RAM so hardware DMA glCallList reads exact commands on real DS!
            DC_FlushRange(buf, bytes);
            outBytes = bytes;
            return buf;
        }

    private:
        int m_len = 1;
        int m_quads = 0;
        bool m_started = false;
    };

    inline u16 shadeColor(int baseShade31, int skyLight15, int blockLight15, int skyScale15, uint16_t tile = 0xFFFF, bool isEmber = false) {
        if (isEmber) {
            // Warm volcanic cavern lighting in Ember Realm (never pitch black despite bedrock roof!)
            const int bestL = (blockLight15 > 10) ? blockLight15 : 10;
            const int lv = 6 + ((bestL * 25) / 15);
            int r = fx::minVal(31, (baseShade31 * lv) / 31 + 3);
            int g = (baseShade31 * lv) / 31;
            int b = fx::maxVal(3,  (baseShade31 * lv) / 31 - 2);
            if (tile == Atlas::T_LAVA || tile == Atlas::T_GLOWSTONE) { r = 31; g = 30; b = 26; }
            if (tile == Atlas::T_PORTAL) { r = 29; g = 18; b = 31; }
            return RGB15(fx::clamp(r, 4, 31), fx::clamp(g, 3, 31), fx::clamp(b, 3, 31));
        }
        // Scale sky light by time-of-day (4 at night .. 15 at noon), combine with warm torch/glowstone block light
        const int effSky = (skyLight15 * skyScale15) / 15;
        const int bestL  = (blockLight15 > effSky) ? blockLight15 : effSky;
        const int lv = 5 + ((bestL * 26) / 15);
        int r = (baseShade31 * lv) / 31;
        int g = r;
        int b = r;
        if (blockLight15 > effSky && blockLight15 > 0) {
            // Subtle warm golden glow from torches & glowstone
            const int w = (blockLight15 - effSky);
            r = fx::minVal(31, r + (w >> 2) + 1);
            g = fx::minVal(31, g + (w >> 3));
            b = fx::maxVal(3,  b - (w >> 2));
        } else if (skyScale15 <= 7 && effSky > 0) {
            // Subtle cool moonlight blue tint at night
            r = fx::maxVal(3, r - 1);
            b = fx::minVal(31, b + 2);
        }
        // Auto-tint grayscale grass/leaves when a voxel-style grayscale terrain.png is loaded from SD!
        if (Atlas::isGrayscaleFoliage() && Atlas::isGrassTintTile(tile)) {
            r = (r * 19) >> 5;
            g = (g * 30) >> 5;
            b = (b * 15) >> 5;
        }
        r = fx::clamp(r, 3, 31);
        g = fx::clamp(g, 3, 31);
        b = fx::clamp(b, 3, 31);
        return RGB15(r, g, b);
    }

    bool shouldEmitFace(uint8_t selfId, uint8_t nbId) {
        if (nbId == BLK_AIR) return true;
        if (selfId == BLK_WATER)  return nbId != BLK_WATER && !Blocks::isOpaque(nbId);
        if (selfId == BLK_PORTAL) return nbId != BLK_PORTAL && !Blocks::isOpaque(nbId);
        if (selfId == BLK_LAVA)   return nbId != BLK_LAVA && !Blocks::isOpaque(nbId);
        // Cull internal trunk faces completely buried inside solid leaves (saves quads per tree)
        if (selfId == BLK_LOG && nbId == BLK_LEAVES) return false;
        if (Blocks::isOpaque(selfId)) return !Blocks::isOpaque(nbId);
        // Transparent blocks (leaves, glass): cull shared internal faces between identical blocks!
        // Eliminates dark Z-fighting seam lines and cuts tree canopy quads by ~5.7x so canopies never drop!
        if ((selfId == BLK_GLASS || selfId == BLK_LEAVES) && nbId == selfId) return false;
        return !Blocks::isOpaque(nbId);
    }
}

Chunk::Chunk() {
    for (int s = 0; s < SECTIONS; s++) {
        m_dlOpaque[s] = nullptr;
        m_dlWater[s] = nullptr;
        m_dlOpaqueQuads[s] = 0;
        m_dlWaterQuads[s] = 0;
    }
    m_dlSeabed = nullptr;
    m_dlSeabedQuads = 0;
}

Chunk::~Chunk() {
    freeDisplayLists();
    if (m_meta) { free(m_meta); m_meta = nullptr; }
}

uint8_t* Chunk::ensureMeta() {
    if (!m_meta) {
        m_meta = (uint8_t*)calloc((W * H * D) / 2, 1);
    }
    return m_meta;
}

void Chunk::setMetaRaw(int x, int y, int z, uint8_t v) {
    if ((unsigned)x >= W || (unsigned)y >= H || (unsigned)z >= D) return;
    if (v == 0 && !m_meta) return;
    uint8_t* meta = ensureMeta();
    if (!meta) return;
    const int idx = (y << 6) | (z << 3) | x;
    uint8_t& b = meta[idx >> 1];
    if (idx & 1) b = (uint8_t)((b & 0x0F) | ((v & 0x0F) << 4));
    else         b = (uint8_t)((b & 0xF0) | (v & 0x0F));
}

void Chunk::freeDisplayLists() {
    for (int s = 0; s < SECTIONS; s++) {
        if (m_dlOpaque[s]) { free(m_dlOpaque[s]); m_dlOpaque[s] = nullptr; }
        if (m_dlWater[s])  { free(m_dlWater[s]);  m_dlWater[s]  = nullptr; }
        m_dlOpaqueQuads[s] = 0;
        m_dlWaterQuads[s] = 0;
    }
    if (m_dlSeabed) { free(m_dlSeabed); m_dlSeabed = nullptr; }
    m_dlSeabedQuads = 0;
    m_opaqueMask = 0;
    m_waterMask = 0;
    m_dlBytes = 0;
}

void Chunk::reset(int cx, int cz) {
    freeDisplayLists();
    if (m_meta) { free(m_meta); m_meta = nullptr; }
    m_cx = cx;
    m_cz = cz;
    m_active = true;
    m_generated = false;
    m_modified = false;
    m_dirtyMask = 0;
    memset(m_blocks, 0, sizeof(m_blocks));
    memset(m_light, 0xF0, sizeof(m_light));
    memset(m_topY, 0, sizeof(m_topY));
}

void Chunk::recomputeHeightAndSky() {
    uint8_t minSolidTop = H - 1;
    uint8_t maxTop = 1;
    for (int z = 0; z < D; z++) {
        for (int x = 0; x < W; x++) {
            uint8_t top = 0;
            uint8_t solidTop = 0;
            int sky = 15;
            for (int y = H - 1; y >= 0; y--) {
                const int idx = (y << 6) | (z << 3) | x;
                const uint8_t id = m_blocks[idx];
                if (id != BLK_AIR && top == 0) top = (uint8_t)y;
                if (id != BLK_AIR && id != BLK_WATER && solidTop == 0) solidTop = (uint8_t)y;
                if (Blocks::isOpaque(id)) {
                    sky = 0;
                } else if (id == BLK_WATER || id == BLK_LEAVES) {
                    if (sky > 2) sky -= 2;
                }
                const uint8_t oldBlk = m_light[idx] & 0x0F;
                const uint8_t emit = (Blocks::info(id).flags & BF_LIGHT) ? (id == BLK_TORCH ? 14 : 15) : 0;
                const uint8_t blk = (emit > oldBlk) ? emit : oldBlk;
                m_light[idx] = (uint8_t)((sky << 4) | blk);
            }
            m_topY[(z << 3) | x] = top;
            if (solidTop < minSolidTop) minSolidTop = solidTop;
            if (top > maxTop) maxTop = top;
        }
    }
    m_minSurfSec = (uint8_t)(minSolidTop >> 3);
    int mx = (int)(maxTop >> 3) + 1;
    if (mx >= SECTIONS) mx = SECTIONS - 1;
    m_maxSec = (uint8_t)mx;
}

void Chunk::clearBlockLight() {
    constexpr int TOTAL = W * H * D;
    for (int i = 0; i < TOTAL; i++) {
        m_light[i] &= 0xF0;
    }
}

bool Chunk::rebuildNextDirtySection(const World& world, int minSec, int maxSec, int preferSec) {
    if (!m_dirtyMask || !m_generated) return false;
    if (minSec < 0) minSec = 0;
    if (maxSec >= SECTIONS) maxSec = SECTIONS - 1;
    if (minSec > maxSec) return false;

    // Pick dirty section in [minSec..maxSec] closest to preferSec (surface when above ground, camSec when in caves!)
    int sec = -1;
    int bestDist = 999;
    for (int s = maxSec; s >= minSec; s--) {
        if (!(m_dirtyMask & (1u << s))) continue;
        int d = s - preferSec;
        if (d < 0) d = -d;
        if (d < bestDist) {
            bestDist = d;
            sec = s;
        }
    }
    if (sec < 0) return false;
    m_dirtyMask &= (uint16_t)~(1u << sec);

    // Free old lists for this section
    if (m_dlOpaque[sec]) {
        m_dlBytes -= (m_dlOpaque[sec][0] + 1) * 4u;
        free(m_dlOpaque[sec]);
        m_dlOpaque[sec] = nullptr;
        m_dlOpaqueQuads[sec] = 0;
    }
    if (m_dlWater[sec]) {
        m_dlBytes -= (m_dlWater[sec][0] + 1) * 4u;
        free(m_dlWater[sec]);
        m_dlWater[sec] = nullptr;
        m_dlWaterQuads[sec] = 0;
    }
    constexpr int SEABED_SEC = 4;   // Y = 32..39 (ocean floor band)
    if (sec == SEABED_SEC && m_dlSeabed) {
        m_dlBytes -= (m_dlSeabed[0] + 1) * 4u;
        free(m_dlSeabed);
        m_dlSeabed = nullptr;
        m_dlSeabedQuads = 0;
    }

    const int baseY = sec * SEC_H;
    // Pre-fetch all 4 adjacent chunks once in O(1) -> zero World lookups in the inner 512-voxel loop!
    const Chunk* cPX = world.findChunk(m_cx + 1, m_cz); if (cPX && !cPX->generated()) cPX = nullptr;
    const Chunk* cNX = world.findChunk(m_cx - 1, m_cz); if (cNX && !cNX->generated()) cNX = nullptr;
    const Chunk* cPZ = world.findChunk(m_cx, m_cz + 1); if (cPZ && !cPZ->generated()) cPZ = nullptr;
    const Chunk* cNZ = world.findChunk(m_cx, m_cz - 1); if (cNZ && !cNZ->generated()) cNZ = nullptr;

    auto sampleNeighbor = [&](int lx, int gy, int lz) -> uint8_t {
        if ((unsigned)gy >= H) return (uint8_t)BLK_AIR;
        if (lx < 0)  return cNX ? cNX->m_blocks[(gy << 6) | (lz << 3) | 7] : (uint8_t)BLK_STONE;
        if (lx >= W) return cPX ? cPX->m_blocks[(gy << 6) | (lz << 3) | 0] : (uint8_t)BLK_STONE;
        if (lz < 0)  return cNZ ? cNZ->m_blocks[(gy << 6) | (7 << 3) | lx] : (uint8_t)BLK_STONE;
        if (lz >= D) return cPZ ? cPZ->m_blocks[(gy << 6) | (0 << 3) | lx] : (uint8_t)BLK_STONE;
        return m_blocks[(gy << 6) | (lz << 3) | lx];
    };
    auto sampleSky = [&](int lx, int gy, int lz) -> int {
        if (gy >= H) return 15;
        if (gy < 0)  return 0;
        if (lx < 0)  return cNX ? (cNX->m_light[(gy << 6) | (lz << 3) | 7] >> 4) : 15;
        if (lx >= W) return cPX ? (cPX->m_light[(gy << 6) | (lz << 3) | 0] >> 4) : 15;
        if (lz < 0)  return cNZ ? (cNZ->m_light[(gy << 6) | (7 << 3) | lx] >> 4) : 15;
        if (lz >= D) return cPZ ? (cPZ->m_light[(gy << 6) | (0 << 3) | lx] >> 4) : 15;
        return m_light[(gy << 6) | (lz << 3) | lx] >> 4;
    };
    auto sampleBlk = [&](int lx, int gy, int lz) -> int {
        if (gy >= H || gy < 0) return 0;
        if (lx < 0)  return cNX ? (cNX->m_light[(gy << 6) | (lz << 3) | 7] & 0x0F) : 0;
        if (lx >= W) return cPX ? (cPX->m_light[(gy << 6) | (lz << 3) | 0] & 0x0F) : 0;
        if (lz < 0)  return cNZ ? (cNZ->m_light[(gy << 6) | (7 << 3) | lx] & 0x0F) : 0;
        if (lz >= D) return cPZ ? (cPZ->m_light[(gy << 6) | (0 << 3) | lx] & 0x0F) : 0;
        return m_light[(gy << 6) | (lz << 3) | lx] & 0x0F;
    };
    const int skyScale = world.skyLightScale();
    const bool isEmber = (world.dimension() == 1);

    // Pass 0: opaque, cutout & portal blocks (terrain.png)
    const bool greedySeabedSec = (!isEmber && sec == SEABED_SEC);
    {
        DlBuilder b;
        b.begin();
        for (int ly = 0; ly < SEC_H; ly++) {
            const int gy = baseY + ly;
            // In Ember Realm, skip exterior roof face above Y=62 (never seen from inside cavern -> saves 64 quads/chunk!)
            if (isEmber && gy >= 63) continue;

            for (int lz = 0; lz < D; lz++) {
                for (int lx = 0; lx < W; lx++) {
                    const uint8_t id = m_blocks[(gy << 6) | (lz << 3) | lx];
                    if (id == BLK_AIR || id == BLK_WATER) continue;

                    const ItemInfo& inf = Blocks::info(id);
                    if (id == BLK_TORCH) {
                        b.emitTorch(lx, ly, lz, (uint8_t)(inf.tileSide & 0xFFu));
                        continue;
                    }
                    if (id == BLK_TALL_GRASS || id == BLK_FLOWER_YELLOW || id == BLK_FLOWER_RED || id == BLK_COBWEB) {
                        const u16 pCol = shadeColor(29, sampleSky(lx, gy, lz), sampleBlk(lx, gy, lz), skyScale, inf.tileSide, isEmber);
                        b.emitCrossPlant(lx, ly, lz, (uint8_t)(inf.tileSide & 0xFFu), pCol);
                        continue;
                    }
                    // Skip solid body for open Fence Gates & Doors (so they visibly open when toggled!)
                    if ((id == BLK_FENCE_GATE || id == BLK_DOOR) && (getMeta(lx, gy, lz) & 1u)) {
                        continue;
                    }

                    const int x0 = lx, x1 = lx + 1;
                    const int y0 = ly, y1 = ly + 1;
                    const int z0 = lz, z1 = lz + 1;
                    const uint16_t tTop = (id == BLK_DOOR) ? (uint16_t)Atlas::T_DOOR_BLOCK : inf.tileTop;
                    const uint16_t tSid = (id == BLK_DOOR) ? (uint16_t)Atlas::T_DOOR_BLOCK : inf.tileSide;
                    const uint16_t tBot = (id == BLK_DOOR) ? (uint16_t)Atlas::T_DOOR_BLOCK : inf.tileBottom;

                    // +Y (Top) — submerged sand/clay in SEABED_SEC is greedy-meshed in Pass 0B using repeating seabed texture!
                    const uint8_t nbUp = sampleNeighbor(lx, gy + 1, lz);
                    if (!(greedySeabedSec && (id == BLK_SAND || id == BLK_CLAY) && nbUp == BLK_WATER) && shouldEmitFace(id, nbUp)) {
                        const u16 col = shadeColor(31, sampleSky(lx, gy + 1, lz), sampleBlk(lx, gy + 1, lz), skyScale, tTop, isEmber);
                        b.emitQuad(x0, y1, z1,  x1, y1, z1,  x1, y1, z0,  x0, y1, z0, (uint8_t)(tTop & 0xFFu), col);
                    }
                    // -Y (Bottom)
                    if (gy > 0 && shouldEmitFace(id, sampleNeighbor(lx, gy - 1, lz))) {
                        const u16 col = shadeColor(17, sampleSky(lx, gy - 1, lz), sampleBlk(lx, gy - 1, lz), skyScale, tBot, isEmber);
                        b.emitQuad(x0, y0, z0,  x1, y0, z0,  x1, y0, z1,  x0, y0, z1, (uint8_t)(tBot & 0xFFu), col);
                    }
                    // +Z (South)
                    if (shouldEmitFace(id, sampleNeighbor(lx, gy, lz + 1))) {
                        const u16 col = shadeColor(25, sampleSky(lx, gy, lz + 1), sampleBlk(lx, gy, lz + 1), skyScale, tSid, isEmber);
                        b.emitQuad(x0, y0, z1,  x1, y0, z1,  x1, y1, z1,  x0, y1, z1, (uint8_t)(tSid & 0xFFu), col);
                    }
                    // -Z (North)
                    if (shouldEmitFace(id, sampleNeighbor(lx, gy, lz - 1))) {
                        const u16 col = shadeColor(25, sampleSky(lx, gy, lz - 1), sampleBlk(lx, gy, lz - 1), skyScale, tSid, isEmber);
                        b.emitQuad(x1, y0, z0,  x0, y0, z0,  x0, y1, z0,  x1, y1, z0, (uint8_t)(tSid & 0xFFu), col);
                    }
                    // +X (East)
                    if (shouldEmitFace(id, sampleNeighbor(lx + 1, gy, lz))) {
                        const u16 col = shadeColor(21, sampleSky(lx + 1, gy, lz), sampleBlk(lx + 1, gy, lz), skyScale, tSid, isEmber);
                        b.emitQuad(x1, y0, z1,  x1, y0, z0,  x1, y1, z0,  x1, y1, z1, (uint8_t)(tSid & 0xFFu), col);
                    }
                    // -X (West)
                    if (shouldEmitFace(id, sampleNeighbor(lx - 1, gy, lz))) {
                        const u16 col = shadeColor(21, sampleSky(lx - 1, gy, lz), sampleBlk(lx - 1, gy, lz), skyScale, tSid, isEmber);
                        b.emitQuad(x0, y0, z0,  x0, y0, z1,  x0, y1, z1,  x0, y1, z0, (uint8_t)(tSid & 0xFFu), col);
                    }
                }
            }
        }
        uint16_t quads = 0;
        uint32_t bytes = 0;
        m_dlOpaque[sec] = b.finish(quads, bytes);
        m_dlOpaqueQuads[sec] = m_dlOpaque[sec] ? quads : 0;
        if (m_dlOpaque[sec] && quads > 0) m_opaqueMask |= (uint16_t)(1u << sec);
        else {
            m_opaqueMask &= (uint16_t)~(1u << sec);
            // If malloc failed under 4 MB RAM pressure, keep section dirty so it retries once outer DLs are freed!
            if (quads > 0 && !m_dlOpaque[sec]) m_dirtyMask |= (uint16_t)(1u << sec);
        }
        m_dlBytes += bytes;
    }

    // Pass 0B: Greedy-meshed submerged ocean floor sand (dedicated repeating 16x16 sand texture -> 8x8 seabed = 1 quad!)
    if (greedySeabedSec) {
        DlBuilder b;
        b.begin();
        for (int ly = 0; ly < SEC_H; ly++) {
            const int gy = baseY + ly;
            uint16_t sandMask[D][W];
            memset(sandMask, 0, sizeof(sandMask));
            bool hasSand = false;

            for (int lz = 0; lz < D; lz++) {
                for (int lx = 0; lx < W; lx++) {
                    const uint8_t bid = m_blocks[(gy << 6) | (lz << 3) | lx];
                    if (bid != BLK_SAND && bid != BLK_CLAY) continue;
                    if (sampleNeighbor(lx, gy + 1, lz) != BLK_WATER) continue;
                    u16 col = shadeColor(31, sampleSky(lx, gy + 1, lz), sampleBlk(lx, gy + 1, lz), skyScale, Atlas::T_SAND, false);
                    if (bid == BLK_CLAY) {
                        // Subtle cool clay-gray tint so submerged clay patches stay distinct AND never leave opaque-budget holes!
                        const int r = ((col & 31) * 23) >> 5;
                        const int g = (((col >> 5) & 31) * 25) >> 5;
                        const int bl = (((col >> 10) & 31) * 29) >> 5;
                        col = RGB15(fx::clamp(r, 2, 31), fx::clamp(g, 2, 31), fx::clamp(bl, 2, 31));
                    }
                    sandMask[lz][lx] = (uint16_t)(0x8000u | col);
                    hasSand = true;
                }
            }

            if (hasSand) {
                for (int z0 = 0; z0 < D; z0++) {
                    for (int x0 = 0; x0 < W; x0++) {
                        const uint16_t c = sandMask[z0][x0];
                        if (!c) continue;
                        int x1 = x0 + 1;
                        while (x1 < W && sandMask[z0][x1] == c) x1++;
                        int z1 = z0 + 1;
                        while (z1 < D) {
                            bool ok = true;
                            for (int x = x0; x < x1; x++) {
                                if (sandMask[z1][x] != c) { ok = false; break; }
                            }
                            if (!ok) break;
                            z1++;
                        }
                        for (int zz = z0; zz < z1; zz++) {
                            for (int xx = x0; xx < x1; xx++) sandMask[zz][xx] = 0;
                        }
                        b.emitSeabedTopQuad(x0, z0, x1, z1, ly + 1, (u16)(c & 0x7FFFu));
                    }
                }
            }
        }
        uint16_t quads = 0;
        uint32_t bytes = 0;
        m_dlSeabed = b.finish(quads, bytes);
        m_dlSeabedQuads = quads;
        m_dlBytes += bytes;
    }

    // Pass 1: Greedy-meshed translucent water (dedicated 16x16 repeating water texture -> 8x8 ocean = 1 quad!)
    {
        DlBuilder b;
        b.begin();
        for (int ly = 0; ly < SEC_H; ly++) {
            const int gy = baseY + ly;
            uint16_t topMask[D][W];
            memset(topMask, 0, sizeof(topMask));
            bool hasTop = false;

            const v16 vyBot  = (v16)((ly - 4) << 12);
            const v16 vySurf = (v16)(((ly - 4) << 12) + 3584);   // 7/8 block (0.875) authentic BlockCraftDS water surface

            for (int lz = 0; lz < D; lz++) {
                for (int lx = 0; lx < W; lx++) {
                    if (m_blocks[(gy << 6) | (lz << 3) | lx] != BLK_WATER) continue;

                    const uint8_t above = sampleNeighbor(lx, gy + 1, lz);
                    if (shouldEmitFace(BLK_WATER, above)) {
                        const u16 col = shadeColor(31, sampleSky(lx, gy + 1, lz), sampleBlk(lx, gy + 1, lz), skyScale, Atlas::T_WATER);
                        topMask[lz][lx] = (uint16_t)(0x8000u | col);
                        hasTop = true;
                    }

                    // Exposed vertical water side faces (waterfalls / flowing edges)
                    const v16 vyTop = (above == BLK_WATER) ? (v16)((ly + 1 - 4) << 12) : vySurf;
                    const v16 vx0 = (v16)((lx - 4) << 12), vx1 = (v16)((lx + 1 - 4) << 12);
                    const v16 vz0 = (v16)((lz - 4) << 12), vz1 = (v16)((lz + 1 - 4) << 12);

                    if (shouldEmitFace(BLK_WATER, sampleNeighbor(lx, gy, lz + 1))) {
                        const u16 col = shadeColor(25, sampleSky(lx, gy, lz + 1), sampleBlk(lx, gy, lz + 1), skyScale, Atlas::T_WATER);
                        b.emitWaterSideQuad(vx0, vyBot, vz1,  vx1, vyBot, vz1,  vx1, vyTop, vz1,  vx0, vyTop, vz1, col);
                    }
                    if (shouldEmitFace(BLK_WATER, sampleNeighbor(lx, gy, lz - 1))) {
                        const u16 col = shadeColor(25, sampleSky(lx, gy, lz - 1), sampleBlk(lx, gy, lz - 1), skyScale, Atlas::T_WATER);
                        b.emitWaterSideQuad(vx1, vyBot, vz0,  vx0, vyBot, vz0,  vx0, vyTop, vz0,  vx1, vyTop, vz0, col);
                    }
                    if (shouldEmitFace(BLK_WATER, sampleNeighbor(lx + 1, gy, lz))) {
                        const u16 col = shadeColor(21, sampleSky(lx + 1, gy, lz), sampleBlk(lx + 1, gy, lz), skyScale, Atlas::T_WATER);
                        b.emitWaterSideQuad(vx1, vyBot, vz1,  vx1, vyBot, vz0,  vx1, vyTop, vz0,  vx1, vyTop, vz1, col);
                    }
                    if (shouldEmitFace(BLK_WATER, sampleNeighbor(lx - 1, gy, lz))) {
                        const u16 col = shadeColor(21, sampleSky(lx - 1, gy, lz), sampleBlk(lx - 1, gy, lz), skyScale, Atlas::T_WATER);
                        b.emitWaterSideQuad(vx0, vyBot, vz0,  vx0, vyBot, vz1,  vx0, vyTop, vz1,  vx0, vyTop, vz0, col);
                    }
                }
            }

            if (hasTop) {
                for (int z0 = 0; z0 < D; z0++) {
                    for (int x0 = 0; x0 < W; x0++) {
                        const uint16_t c = topMask[z0][x0];
                        if (!c) continue;
                        int x1 = x0 + 1;
                        while (x1 < W && topMask[z0][x1] == c) x1++;
                        int z1 = z0 + 1;
                        while (z1 < D) {
                            bool ok = true;
                            for (int x = x0; x < x1; x++) {
                                if (topMask[z1][x] != c) { ok = false; break; }
                            }
                            if (!ok) break;
                            z1++;
                        }
                        for (int zz = z0; zz < z1; zz++) {
                            for (int xx = x0; xx < x1; xx++) topMask[zz][xx] = 0;
                        }
                        b.emitWaterTopQuad(x0, z0, x1, z1, vySurf, (u16)(c & 0x7FFFu));
                    }
                }
            }
        }
        uint16_t quads = 0;
        uint32_t bytes = 0;
        m_dlWater[sec] = b.finish(quads, bytes);
        m_dlWaterQuads[sec] = quads;
        if (m_dlWater[sec] && quads > 0) m_waterMask |= (uint16_t)(1u << sec);
        else                             m_waterMask &= (uint16_t)~(1u << sec);
        m_dlBytes += bytes;
    }
    return true;
}

void Chunk::drawOpaque(int& polyBudget, int camSec, int minSection, int maxSection,
                       uint32_t frameId, uint16_t skipMask, bool skipFloatingRoofs) const {
    if (!m_opaqueMask || polyBudget <= 0) return;
    const int topS = fx::minVal((int)m_maxSec, maxSection);
    if (minSection > topS) return;
    if (m_lastDrawFrame != frameId) {
        m_lastDrawFrame = frameId;
        m_drawnSecMask  = 0;
    }
    const fx::fx32 tx = fx::fromInt(m_cx * W + 4);
    const fx::fx32 tz = fx::fromInt(m_cz * D + 4);
    auto emitSec = [&](int s) {
        if (s < minSection || s > topS) return;
        const uint16_t bit = (uint16_t)(1u << s);
        if (skipMask & bit) return;
        if (!(m_opaqueMask & bit)) return;
        // Above ground: never draw an upper roof or treetop floating if the wall below was skipped!
        // Underground in caves: ALWAYS allow ceilings & upper cavern rock to draw freely!
        if (skipFloatingRoofs && s > camSec && (m_opaqueMask & (1u << (s - 1))) && !(m_drawnSecMask & (1u << (s - 1)))) return;
        const int q = (int)m_dlOpaqueQuads[s];
        if (polyBudget < q) return;
        glPushMatrix();
        glTranslate3f32(tx, fx::fromInt(s * SEC_H + 4), tz);
        glCallList(m_dlOpaque[s]);
        glPopMatrix(1);
        polyBudget -= q;
        m_drawnSecMask |= bit;
    };
    const int center = fx::clamp(camSec, minSection, topS);
    emitSec(center);
    for (int d = 1; d < SECTIONS; d++) {
        const int hi = center + d;
        const int lo = center - d;
        if (hi > topS && lo < minSection) break;
        emitSec(hi);
        emitSec(lo);
    }
}

void Chunk::drawSeabed(int& polyBudget, uint32_t frameId) const {
    if (!m_dlSeabed || m_dlSeabedQuads == 0 || polyBudget < (int)m_dlSeabedQuads) return;
    if (m_lastDrawFrame != frameId) {
        m_lastDrawFrame = frameId;
        m_drawnSecMask  = 0;
    }
    glPushMatrix();
    glTranslate3f32(fx::fromInt(m_cx * W + 4), fx::fromInt(4 * SEC_H + 4), fx::fromInt(m_cz * D + 4));
    glCallList(m_dlSeabed);
    glPopMatrix(1);
    polyBudget -= (int)m_dlSeabedQuads;
    m_drawnSecMask |= (uint16_t)(1u << 4);
}

void Chunk::drawWater(int& polyBudget, int camSec, int minSection, int maxSection) const {
    if (!m_waterMask || polyBudget <= 0) return;
    const int topS = fx::minVal((int)m_maxSec, maxSection);
    if (minSection > topS) return;
    const fx::fx32 tx = fx::fromInt(m_cx * W + 4);
    const fx::fx32 tz = fx::fromInt(m_cz * D + 4);
    auto emitSec = [&](int s) {
        if (s < minSection || s > topS) return;
        if (!(m_waterMask & (1u << s))) return;
        const int q = (int)m_dlWaterQuads[s];
        if (polyBudget < q) return;
        glPushMatrix();
        glTranslate3f32(tx, fx::fromInt(s * SEC_H + 4), tz);
        glCallList(m_dlWater[s]);
        glPopMatrix(1);
        polyBudget -= q;
    };
    const int center = fx::clamp(camSec, minSection, topS);
    emitSec(center);
    for (int d = 1; d < SECTIONS; d++) {
        const int hi = center + d;
        const int lo = center - d;
        if (hi > topS && lo < minSection) break;
        emitSec(hi);
        emitSec(lo);
    }
}

uint32_t Chunk::displayListBytes() const {
    return m_dlBytes;
}
