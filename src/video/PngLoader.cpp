#include "video/PngLoader.h"
#include "world/WorldSave.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>

namespace {
    // --- Minimal RFC 1951 DEFLATE decompressor (stored + fixed + dynamic Huffman) ---
    struct BitReader {
        const uint8_t* data;
        size_t         len;
        size_t         bytePos;
        uint32_t       bitBuf;
        int            bitCnt;

        void init(const uint8_t* d, size_t n) {
            data = d; len = n; bytePos = 0; bitBuf = 0; bitCnt = 0;
        }
        bool ensure(int n) {
            while (bitCnt < n) {
                if (bytePos >= len) return false;
                bitBuf |= (uint32_t)data[bytePos++] << bitCnt;
                bitCnt += 8;
            }
            return true;
        }
        uint32_t readBits(int n) {
            if (n == 0) return 0;
            if (!ensure(n)) return 0;
            const uint32_t v = bitBuf & ((1u << n) - 1u);
            bitBuf >>= n;
            bitCnt -= n;
            return v;
        }
        void alignByte() {
            const int drop = bitCnt & 7;
            bitBuf >>= drop;
            bitCnt -= drop;
        }
    };

    struct HuffTable {
        uint16_t count[16];
        uint16_t symbol[288];
    };

    bool buildHuff(HuffTable& t, const uint8_t* lengths, int numSyms) {
        memset(t.count, 0, sizeof(t.count));
        for (int i = 0; i < numSyms; i++) {
            if (lengths[i] > 15) return false;
            t.count[lengths[i]]++;
        }
        if (t.count[0] == numSyms) return true;
        uint16_t offs[16];
        offs[0] = 0;
        uint16_t sum = 0;
        for (int bits = 1; bits <= 15; bits++) {
            offs[bits] = sum;
            sum = (uint16_t)(sum + t.count[bits]);
        }
        for (int sym = 0; sym < numSyms; sym++) {
            const uint8_t l = lengths[sym];
            if (l != 0) t.symbol[offs[l]++] = (uint16_t)sym;
        }
        return true;
    }

    int decodeHuff(BitReader& br, const HuffTable& t) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= 15; len++) {
            if (!br.ensure(1)) return -1;
            code |= (int)(br.bitBuf & 1u);
            br.bitBuf >>= 1;
            br.bitCnt--;
            const int cnt = t.count[len];
            if (code - cnt < first) {
                return t.symbol[index + (code - first)];
            }
            index += cnt;
            first = (first + cnt) << 1;
            code <<= 1;
        }
        return -1;
    }

    bool inflateZlib(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t dstCap, size_t& outLen) {
        if (srcLen < 6) return false;
        const uint8_t cmf = src[0], flg = src[1];
        if ((cmf & 0x0F) != 8) return false;
        if ((((uint32_t)cmf << 8) | flg) % 31 != 0) return false;
        size_t hdr = 2;
        if (flg & 0x20) hdr += 4;
        if (hdr >= srcLen) return false;

        BitReader br;
        br.init(src + hdr, srcLen - hdr);
        outLen = 0;

        static const uint16_t LEN_BASE[29] = {
            3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
            35,43,51,59,67,83,99,115,131,163,195,227,258
        };
        static const uint8_t LEN_EXTRA[29] = {
            0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,
            3,3,3,3,4,4,4,4,5,5,5,5,0
        };
        static const uint16_t DIST_BASE[30] = {
            1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,
            257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
        };
        static const uint8_t DIST_EXTRA[30] = {
            0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,
            7,7,8,8,9,9,10,10,11,11,12,12,13,13
        };
        static const uint8_t CL_ORDER[19] = {
            16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
        };

        HuffTable litTable, distTable, clTable;
        uint8_t lengths[320];

        uint32_t bfinal = 0;
        while (!bfinal) {
            if (!br.ensure(3)) return false;
            bfinal = br.readBits(1);
            const uint32_t btype = br.readBits(2);

            if (btype == 0) {
                br.alignByte();
                const uint32_t len  = br.readBits(16);
                const uint32_t nlen = br.readBits(16);
                if ((len ^ 0xFFFFu) != nlen) return false;
                if (outLen + len > dstCap) return false;
                for (uint32_t i = 0; i < len; i++) {
                    if (!br.ensure(8)) return false;
                    dst[outLen++] = (uint8_t)br.readBits(8);
                }
            } else if (btype == 1 || btype == 2) {
                if (btype == 1) {
                    for (int i = 0;   i <= 143; i++) lengths[i] = 8;
                    for (int i = 144; i <= 255; i++) lengths[i] = 9;
                    for (int i = 256; i <= 279; i++) lengths[i] = 7;
                    for (int i = 280; i <= 287; i++) lengths[i] = 8;
                    buildHuff(litTable, lengths, 288);
                    for (int i = 0; i < 32; i++) lengths[i] = 5;
                    buildHuff(distTable, lengths, 32);
                } else {
                    const int hlit  = (int)br.readBits(5) + 257;
                    const int hdist = (int)br.readBits(5) + 1;
                    const int hclen = (int)br.readBits(4) + 4;
                    if (hlit > 286 || hdist > 30) return false;
                    uint8_t clLens[19];
                    memset(clLens, 0, sizeof(clLens));
                    for (int i = 0; i < hclen; i++) clLens[CL_ORDER[i]] = (uint8_t)br.readBits(3);
                    if (!buildHuff(clTable, clLens, 19)) return false;

                    int idx = 0;
                    const int total = hlit + hdist;
                    while (idx < total) {
                        const int sym = decodeHuff(br, clTable);
                        if (sym < 0) return false;
                        if (sym < 16) {
                            lengths[idx++] = (uint8_t)sym;
                        } else if (sym == 16) {
                            if (idx == 0) return false;
                            const int rep = (int)br.readBits(2) + 3;
                            const uint8_t prev = lengths[idx - 1];
                            if (idx + rep > total) return false;
                            for (int r = 0; r < rep; r++) lengths[idx++] = prev;
                        } else if (sym == 17) {
                            const int rep = (int)br.readBits(3) + 3;
                            if (idx + rep > total) return false;
                            for (int r = 0; r < rep; r++) lengths[idx++] = 0;
                        } else if (sym == 18) {
                            const int rep = (int)br.readBits(7) + 11;
                            if (idx + rep > total) return false;
                            for (int r = 0; r < rep; r++) lengths[idx++] = 0;
                        } else {
                            return false;
                        }
                    }
                    if (!buildHuff(litTable, lengths, hlit)) return false;
                    if (!buildHuff(distTable, lengths + hlit, hdist)) return false;
                }

                for (;;) {
                    const int sym = decodeHuff(br, litTable);
                    if (sym < 0) return false;
                    if (sym < 256) {
                        if (outLen >= dstCap) return false;
                        dst[outLen++] = (uint8_t)sym;
                    } else if (sym == 256) {
                        break;
                    } else {
                        const int li = sym - 257;
                        if (li < 0 || li >= 29) return false;
                        const size_t copyLen = LEN_BASE[li] + br.readBits(LEN_EXTRA[li]);
                        const int di = decodeHuff(br, distTable);
                        if (di < 0 || di >= 30) return false;
                        const size_t dist = DIST_BASE[di] + br.readBits(DIST_EXTRA[di]);
                        if (dist == 0 || dist > outLen || outLen + copyLen > dstCap) return false;
                        for (size_t k = 0; k < copyLen; k++) {
                            dst[outLen] = dst[outLen - dist];
                            outLen++;
                        }
                    }
                }
            } else {
                return false;
            }
        }
        return true;
    }

    inline uint32_t readBE32(const uint8_t* p) {
        return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
    }

    inline uint8_t paeth(int a, int b, int c) {
        const int p = a + b - c;
        const int pa = p >= a ? (p - a) : (a - p);
        const int pb = p >= b ? (p - b) : (b - p);
        const int pc = p >= c ? (p - c) : (c - p);
        if (pa <= pb && pa <= pc) return (uint8_t)a;
        return (uint8_t)(pb <= pc ? b : c);
    }

    inline uint16_t toRgb15(uint8_t r, uint8_t g, uint8_t b) {
        return (uint16_t)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
    }

    struct DecodedPng {
        int      w = 0, h = 0, bd = 0, ct = 0;
        size_t   stride = 0;
        uint8_t* raw = nullptr;
        uint8_t  plte[256 * 3];
        uint8_t  trns[256];
        int      plteCount = 0;
        int      trnsCount = 0;

        void freeRaw() { if (raw) { free(raw); raw = nullptr; } }

        void sample(int sx, int sy, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) const {
            const uint8_t* row = raw + (size_t)sy * (stride + 1) + 1;
            a = 255;
            if (ct == 6) {
                r = row[sx * 4]; g = row[sx * 4 + 1]; b = row[sx * 4 + 2]; a = row[sx * 4 + 3];
            } else if (ct == 2) {
                r = row[sx * 3]; g = row[sx * 3 + 1]; b = row[sx * 3 + 2];
            } else if (ct == 4) {
                r = g = b = row[sx * 2]; a = row[sx * 2 + 1];
            } else if (ct == 0) {
                uint8_t v = 0;
                if (bd == 8) {
                    v = row[sx];
                } else {
                    const int ppb = 8 / bd;
                    const int shift = 8 - bd * ((sx % ppb) + 1);
                    const int mask = (1 << bd) - 1;
                    v = (uint8_t)(((row[sx / ppb] >> shift) & mask) * (255 / mask));
                }
                r = g = b = v;
            } else {
                int pi = 0;
                if (bd == 8) {
                    pi = row[sx];
                } else {
                    const int ppb = 8 / bd;
                    const int shift = 8 - bd * ((sx % ppb) + 1);
                    const int mask = (1 << bd) - 1;
                    pi = (row[sx / ppb] >> shift) & mask;
                }
                if (pi < plteCount) {
                    r = plte[pi * 3]; g = plte[pi * 3 + 1]; b = plte[pi * 3 + 2];
                } else {
                    r = g = b = 0;
                }
                if (pi < trnsCount) a = trns[pi];
            }
        }
    };

    bool decodePngRaw(const char* path, DecodedPng& out) {
        FILE* f = fopen(path, "rb");
        if (!f) return false;

        fseek(f, 0, SEEK_END);
        const long fsz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (fsz < 33 || fsz > 384 * 1024) { fclose(f); return false; }

        uint8_t* fileBuf = (uint8_t*)malloc((size_t)fsz);
        if (!fileBuf) { fclose(f); return false; }
        if (fread(fileBuf, 1, (size_t)fsz, f) != (size_t)fsz) {
            free(fileBuf); fclose(f); return false;
        }
        fclose(f);

        static const uint8_t SIG[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
        if (memcmp(fileBuf, SIG, 8) != 0) { free(fileBuf); return false; }

        int interlace = 0;
        memset(out.plte, 0, sizeof(out.plte));
        memset(out.trns, 255, sizeof(out.trns));
        out.plteCount = 0; out.trnsCount = 0;

        size_t pos = 8;
        size_t idatTotal = 0;
        while (pos + 12 <= (size_t)fsz) {
            const uint32_t clen = readBE32(fileBuf + pos);
            const uint8_t* ctyp = fileBuf + pos + 4;
            const uint8_t* cdat = fileBuf + pos + 8;
            if (pos + 12 + clen > (size_t)fsz) break;

            if (memcmp(ctyp, "IHDR", 4) == 0 && clen >= 13) {
                out.w = (int)readBE32(cdat);
                out.h = (int)readBE32(cdat + 4);
                out.bd = cdat[8];
                out.ct = cdat[9];
                interlace = cdat[12];
            } else if (memcmp(ctyp, "PLTE", 4) == 0) {
                out.plteCount = (int)(clen / 3);
                if (out.plteCount > 256) out.plteCount = 256;
                memcpy(out.plte, cdat, (size_t)out.plteCount * 3);
            } else if (memcmp(ctyp, "tRNS", 4) == 0) {
                out.trnsCount = (int)clen;
                if (out.trnsCount > 256) out.trnsCount = 256;
                memcpy(out.trns, cdat, (size_t)out.trnsCount);
            } else if (memcmp(ctyp, "IDAT", 4) == 0) {
                idatTotal += clen;
            } else if (memcmp(ctyp, "IEND", 4) == 0) {
                break;
            }
            pos += 12 + clen;
        }

        // Allow tall animated strips (e.g. 16x1024 water_still.png / lava_still.png!) up to 2048px tall
        if (out.w <= 0 || out.h <= 0 || out.w > 512 || out.h > 2048 || interlace != 0 || idatTotal == 0) {
            free(fileBuf); return false;
        }
        if (out.bd != 1 && out.bd != 2 && out.bd != 4 && out.bd != 8) { free(fileBuf); return false; }
        int ch = 0;
        switch (out.ct) {
            case 0: ch = 1; break;
            case 2: ch = 3; break;
            case 3: ch = 1; break;
            case 4: ch = 2; break;
            case 6: ch = 4; break;
            default: free(fileBuf); return false;
        }

        uint8_t* idatBuf = (uint8_t*)malloc(idatTotal);
        if (!idatBuf) { free(fileBuf); return false; }
        size_t idatOff = 0;
        pos = 8;
        while (pos + 12 <= (size_t)fsz) {
            const uint32_t clen = readBE32(fileBuf + pos);
            if (pos + 12 + clen > (size_t)fsz) break;
            if (memcmp(fileBuf + pos + 4, "IDAT", 4) == 0) {
                memcpy(idatBuf + idatOff, fileBuf + pos + 8, clen);
                idatOff += clen;
            } else if (memcmp(fileBuf + pos + 4, "IEND", 4) == 0) {
                break;
            }
            pos += 12 + clen;
        }
        free(fileBuf);

        out.stride = ((size_t)out.w * (size_t)ch * (size_t)out.bd + 7) / 8;
        const size_t rawSize = (size_t)out.h * (out.stride + 1);
        if (rawSize > 1024 * 1024) { free(idatBuf); return false; }

        out.raw = (uint8_t*)malloc(rawSize);
        if (!out.raw) { free(idatBuf); return false; }
        size_t outLen = 0;
        const bool infOk = inflateZlib(idatBuf, idatTotal, out.raw, rawSize, outLen);
        free(idatBuf);
        if (!infOk || outLen < rawSize) { out.freeRaw(); return false; }

        const size_t bpp = ((size_t)ch * (size_t)out.bd + 7) / 8;
        for (int y = 0; y < out.h; y++) {
            uint8_t* row = out.raw + (size_t)y * (out.stride + 1) + 1;
            const uint8_t flt = row[-1];
            const uint8_t* prev = (y > 0) ? (out.raw + (size_t)(y - 1) * (out.stride + 1) + 1) : nullptr;
            if (flt == 1) {
                for (size_t i = bpp; i < out.stride; i++) row[i] = (uint8_t)(row[i] + row[i - bpp]);
            } else if (flt == 2 && prev) {
                for (size_t i = 0; i < out.stride; i++) row[i] = (uint8_t)(row[i] + prev[i]);
            } else if (flt == 3) {
                for (size_t i = 0; i < out.stride; i++) {
                    const int a = (i >= bpp) ? row[i - bpp] : 0;
                    const int b = prev ? prev[i] : 0;
                    row[i] = (uint8_t)(row[i] + ((a + b) >> 1));
                }
            } else if (flt == 4) {
                for (size_t i = 0; i < out.stride; i++) {
                    const int a = (i >= bpp) ? row[i - bpp] : 0;
                    const int b = prev ? prev[i] : 0;
                    const int c = (prev && i >= bpp) ? prev[i - bpp] : 0;
                    row[i] = (uint8_t)(row[i] + paeth(a, b, c));
                }
            }
        }
        return true;
    }

    bool dirExists(const char* path) {
        struct stat st;
        return (stat(path, &st) == 0 && S_ISDIR(st.st_mode));
    }

    bool looksLikeTexRoot(const char* root) {
        char sub[128];
        snprintf(sub, sizeof(sub), "%.96s/block", root);
        if (dirExists(sub)) return true;
        snprintf(sub, sizeof(sub), "%.96s/blocks", root);
        if (dirExists(sub)) return true;
        snprintf(sub, sizeof(sub), "%.96s/item", root);
        if (dirExists(sub)) return true;
        snprintf(sub, sizeof(sub), "%.96s/items", root);
        if (dirExists(sub)) return true;
        return false;
    }
}

bool PngLoader::quantizeRgbaToRgb256(const uint8_t* rgba, int w, int h,
                                     uint8_t* outPx, uint16_t* outPal, bool allowTransparent) {
    if (!rgba || !outPx || !outPal || w <= 0 || h <= 0) return false;
    uint16_t* hist = (uint16_t*)calloc(32768, sizeof(uint16_t));
    if (!hist) return false;

    const size_t total = (size_t)w * (size_t)h;
    for (size_t i = 0; i < total; i++) {
        const uint8_t r = rgba[i * 4], g = rgba[i * 4 + 1], b = rgba[i * 4 + 2], a = rgba[i * 4 + 3];
        if (allowTransparent && (a < 128 || (r == 255 && g == 0 && b == 255))) continue;
        const uint16_t c15 = toRgb15(r, g, b);
        if (hist[c15] < 65535) hist[c15]++;
    }

    memset(outPal, 0, 256 * sizeof(uint16_t));
    outPal[0] = 0x7C1F;

    int uniqueCnt = 0;
    for (int c = 0; c < 32768; c++) if (hist[c] > 0) uniqueCnt++;

    int palUsed = 1;
    if (uniqueCnt <= 255) {
        for (int c = 0; c < 32768 && palUsed < 256; c++) {
            if (hist[c] > 0) {
                outPal[palUsed] = (uint16_t)c;
                hist[c] = (uint16_t)palUsed;
                palUsed++;
            }
        }
    } else {
        uint16_t topFreq[256];
        memset(topFreq, 0, sizeof(topFreq));
        for (int c = 0; c < 32768; c++) {
            const uint16_t fcnt = hist[c];
            if (fcnt == 0) continue;
            if (palUsed < 256) {
                outPal[palUsed] = (uint16_t)c;
                topFreq[palUsed] = fcnt;
                palUsed++;
            } else {
                int minI = 1;
                uint16_t minF = topFreq[1];
                for (int i = 2; i < 256; i++) {
                    if (topFreq[i] < minF) { minF = topFreq[i]; minI = i; }
                }
                if (fcnt > minF) {
                    outPal[minI] = (uint16_t)c;
                    topFreq[minI] = fcnt;
                }
            }
        }
        for (int c = 0; c < 32768; c++) {
            if (hist[c] == 0) continue;
            const int r0 = c & 31, g0 = (c >> 5) & 31, b0 = (c >> 10) & 31;
            int bestI = 1, bestD = 0x7FFFFFFF;
            for (int i = 1; i < palUsed; i++) {
                const uint16_t pc = outPal[i];
                const int dr = (pc & 31) - r0;
                const int dg = ((pc >> 5) & 31) - g0;
                const int db = ((pc >> 10) & 31) - b0;
                const int d = dr * dr + dg * dg + db * db;
                if (d < bestD) { bestD = d; bestI = i; if (d == 0) break; }
            }
            hist[c] = (uint16_t)bestI;
        }
    }

    for (size_t i = 0; i < total; i++) {
        const uint8_t r = rgba[i * 4], g = rgba[i * 4 + 1], b = rgba[i * 4 + 2], a = rgba[i * 4 + 3];
        if (allowTransparent && (a < 128 || (r == 255 && g == 0 && b == 255))) {
            outPx[i] = 0;
        } else {
            const uint16_t idx = hist[toRgb15(r, g, b)];
            outPx[i] = (uint8_t)(idx > 0 ? idx : 1);
        }
    }

    free(hist);
    return true;
}

bool PngLoader::decodeToRgba(const char* path, int dstW, int dstH, uint8_t* outRgba,
                             bool cropTopSquare, bool cropTopHalf) {
    if (!path || !outRgba || dstW <= 0 || dstH <= 0) return false;
    DecodedPng png;
    if (!decodePngRaw(path, png)) return false;

    const int srcW = png.w;
    int srcH = png.h;
    if (cropTopSquare && srcH > srcW) srcH = srcW;
    if (cropTopHalf && srcW == dstW && srcH == dstH * 2) srcH = dstH;

    const bool skinPadHalf = (dstW == 64 && dstH == 64 && srcW == 64 && srcH == 32);
    const int activeH = skinPadHalf ? 32 : dstH;
    memset(outRgba, 0, (size_t)dstW * (size_t)dstH * 4);

    for (int dy = 0; dy < activeH; dy++) {
        const int sy = (dy * srcH) / activeH;
        uint8_t* row = outRgba + (size_t)dy * (size_t)dstW * 4;
        for (int dx = 0; dx < dstW; dx++) {
            const int sx = (dx * srcW) / dstW;
            png.sample(sx, sy, row[dx * 4], row[dx * 4 + 1], row[dx * 4 + 2], row[dx * 4 + 3]);
        }
    }
    png.freeRaw();
    return true;
}

bool PngLoader::loadToRgb256(const char* path, int dstW, int dstH,
                             uint8_t* outPx, uint16_t* outPal,
                             bool allowTransparent, bool* outIsGrayscaleTile0) {
    if (!path || !outPx || !outPal || dstW <= 0 || dstH <= 0) return false;
    const size_t rgbaBytes = (size_t)dstW * (size_t)dstH * 4;
    uint8_t* rgba = (uint8_t*)malloc(rgbaBytes);
    if (!rgba) return false;

    const bool cropHalf = (dstW == 64 && dstH == 32);
    if (!decodeToRgba(path, dstW, dstH, rgba, false, cropHalf)) {
        free(rgba);
        return false;
    }

    if (outIsGrayscaleTile0) {
        int chromaSum = 0, cnt = 0;
        const int limX = dstW < 16 ? dstW : 16;
        const int limY = dstH < 16 ? dstH : 16;
        for (int y = 0; y < limY; y++) {
            for (int x = 0; x < limX; x++) {
                const uint8_t* p = rgba + ((size_t)y * (size_t)dstW + (size_t)x) * 4;
                if (allowTransparent && (p[3] < 128 || (p[0] == 255 && p[1] == 0 && p[2] == 255))) continue;
                const int drg = p[0] >= p[1] ? (p[0] - p[1]) : (p[1] - p[0]);
                const int dgb = p[1] >= p[2] ? (p[1] - p[2]) : (p[2] - p[1]);
                chromaSum += drg + dgb;
                cnt++;
            }
        }
        *outIsGrayscaleTile0 = (cnt > 0 && (chromaSum / cnt) <= 10);
    }

    const bool ok = quantizeRgbaToRgb256(rgba, dstW, dstH, outPx, outPal, allowTransparent);
    free(rgba);
    return ok;
}

    bool fileExists(const char* path) {
        struct stat st;
        return (stat(path, &st) == 0 && S_ISREG(st.st_mode));
    }

    bool looksLikeClassicSheetDir(const char* dir) {
        char cand[128];
        snprintf(cand, sizeof(cand), "%.96s/terrain.png", dir);
        if (fileExists(cand)) return true;
        snprintf(cand, sizeof(cand), "%.96s/items.png", dir);
        if (fileExists(cand)) return true;
        snprintf(cand, sizeof(cand), "%.96s/terrain.img.bin", dir);
        if (fileExists(cand)) return true;
        snprintf(cand, sizeof(cand), "%.96s/hud_icons.png", dir);
        if (fileExists(cand)) return true;
        return false;
    }

    bool findAssetsTexSubdir(const char* parentDir, char* outTexRoot, size_t cap) {
        char assetsDir[112];
        snprintf(assetsDir, sizeof(assetsDir), "%.96s/assets", parentDir);
        DIR* ad = opendir(assetsDir);
        if (!ad) return false;
        struct dirent* ae;
        while ((ae = readdir(ad)) != nullptr) {
            if (ae->d_name[0] == '.') continue;
            char cand[160];
            snprintf(cand, sizeof(cand), "%.96s/%.32s/textures", assetsDir, ae->d_name);
            if (looksLikeTexRoot(cand)) {
                closedir(ad);
                snprintf(outTexRoot, cap, "%s", cand);
                return true;
            }
        }
        closedir(ad);
        return false;
    }

    struct PackEntry {
        char name[28];
        char texRoot[128];    // folder with block/, item/, entity/, gui/ (empty if classic-only or Default)
        char sheetDir[96];    // folder with loose terrain.png/items.png/etc. (empty if Default)
        uint8_t kind;         // 0=Built-in Default, 1=26.4/Folder Pack, 2=Classic Sheet Pack
    };

    PackEntry s_packs[PngLoader::MAX_RESOURCE_PACKS];
    int       s_packCount = 0;
    int       s_activePack = 0;
    bool      s_packsScanned = false;

    void addPackEntry(const char* name, const char* texRoot, const char* sheetDir, uint8_t kind) {
        if (s_packCount >= PngLoader::MAX_RESOURCE_PACKS) return;
        PackEntry& e = s_packs[s_packCount++];
        snprintf(e.name, sizeof(e.name), "%s", name);
        snprintf(e.texRoot, sizeof(e.texRoot), "%s", texRoot ? texRoot : "");
        snprintf(e.sheetDir, sizeof(e.sheetDir), "%s", sheetDir ? sheetDir : "");
        e.kind = kind;
    }

void PngLoader::scanResourcePacks() {
    char prevName[28] = "";
    if (s_packsScanned && s_activePack >= 0 && s_activePack < s_packCount) {
        snprintf(prevName, sizeof(prevName), "%s", s_packs[s_activePack].name);
    }

    s_packCount = 0;
    addPackEntry("Default", "", "", 0);
    s_packsScanned = true;

    if (WorldSave::isAvailable()) {
        char base[64];
        WorldSave::buildPath(base, sizeof(base), "textures");

        // 1. Loose pack directly inside /Blockgame/textures/ (assets/<ns>/textures, textures/, block/+item/, or terrain.png)
        char rootTexRoot[128] = "";
        bool rootHasFolderPack = false;
        if (findAssetsTexSubdir(base, rootTexRoot, sizeof(rootTexRoot))) {
            rootHasFolderPack = true;
        } else {
            char cand[128];
            snprintf(cand, sizeof(cand), "%.56s/textures", base);
            if (looksLikeTexRoot(cand)) {
                snprintf(rootTexRoot, sizeof(rootTexRoot), "%s", cand);
                rootHasFolderPack = true;
            } else if (looksLikeTexRoot(base)) {
                snprintf(rootTexRoot, sizeof(rootTexRoot), "%s", base);
                rootHasFolderPack = true;
            }
        }
        const bool rootHasClassic = looksLikeClassicSheetDir(base);
        if (rootHasFolderPack || rootHasClassic) {
            addPackEntry("Custom (textures/)", rootHasFolderPack ? rootTexRoot : "", base,
                         rootHasFolderPack ? 1 : 2);
        }

        // 2. Named pack subfolders inside /Blockgame/textures/<PackName>/
        DIR* dir = opendir(base);
        if (dir) {
            struct dirent* ent;
            while ((ent = readdir(dir)) != nullptr && s_packCount < MAX_RESOURCE_PACKS) {
                if (ent->d_name[0] == '.') continue;
                // Skip structural folders belonging to a loose pack in textures/
                if (strcmp(ent->d_name, "assets") == 0 || strcmp(ent->d_name, "block") == 0 ||
                    strcmp(ent->d_name, "blocks") == 0 || strcmp(ent->d_name, "item") == 0 ||
                    strcmp(ent->d_name, "items") == 0  || strcmp(ent->d_name, "entity") == 0 ||
                    strcmp(ent->d_name, "gui") == 0    || strcmp(ent->d_name, "textures") == 0) {
                    continue;
                }
                char sub[96];
                snprintf(sub, sizeof(sub), "%.56s/%.32s", base, ent->d_name);
                if (!dirExists(sub)) continue;

                char subTexRoot[128] = "";
                bool hasFolder = false;
                if (findAssetsTexSubdir(sub, subTexRoot, sizeof(subTexRoot))) {
                    hasFolder = true;
                } else {
                    char cand[128];
                    snprintf(cand, sizeof(cand), "%.88s/textures", sub);
                    if (looksLikeTexRoot(cand)) {
                        snprintf(subTexRoot, sizeof(subTexRoot), "%s", cand);
                        hasFolder = true;
                    } else if (looksLikeTexRoot(sub)) {
                        snprintf(subTexRoot, sizeof(subTexRoot), "%s", sub);
                        hasFolder = true;
                    }
                }
                const bool hasClassic = looksLikeClassicSheetDir(sub);
                if (hasFolder || hasClassic) {
                    char label[28];
                    snprintf(label, sizeof(label), "%.27s", ent->d_name);
                    addPackEntry(label, hasFolder ? subTexRoot : "", sub, hasFolder ? 1 : 2);
                }
            }
            closedir(dir);
        }
    }

    // Preserve active selection across refresh if still present
    s_activePack = 0;
    if (prevName[0]) {
        for (int i = 0; i < s_packCount; i++) {
            if (strcmp(s_packs[i].name, prevName) == 0) {
                s_activePack = i;
                break;
            }
        }
    }
}

void PngLoader::loadSavedResourcePack() {
    if (!s_packsScanned) scanResourcePacks();
    if (!WorldSave::isAvailable()) { s_activePack = 0; return; }

    char path[64];
    WorldSave::buildPath(path, sizeof(path), "resourcepack.txt");
    FILE* f = fopen(path, "rb");
    if (!f) {
        // First time (no explicit choice saved yet): auto-activate first found pack for seamless plug-and-play!
        s_activePack = (s_packCount > 1) ? 1 : 0;
        return;
    }
    char saved[32] = "";
    const size_t n = fread(saved, 1, sizeof(saved) - 1, f);
    fclose(f);
    saved[n] = '\0';
    // Strip trailing CR/LF
    while (n > 0) {
        const size_t len = strlen(saved);
        if (len > 0 && (saved[len - 1] == '\n' || saved[len - 1] == '\r')) saved[len - 1] = '\0';
        else break;
    }
    s_activePack = 0;
    for (int i = 0; i < s_packCount; i++) {
        if (strcmp(s_packs[i].name, saved) == 0) {
            s_activePack = i;
            break;
        }
    }
}

void PngLoader::saveActiveResourcePack() {
    if (!WorldSave::isAvailable() || s_activePack < 0 || s_activePack >= s_packCount) return;
    char path[64];
    WorldSave::buildPath(path, sizeof(path), "resourcepack.txt");
    FILE* f = fopen(path, "wb");
    if (f) {
        fwrite(s_packs[s_activePack].name, 1, strlen(s_packs[s_activePack].name), f);
        fclose(f);
    }
}

int PngLoader::resourcePackCount() {
    if (!s_packsScanned) scanResourcePacks();
    return s_packCount;
}

int PngLoader::activeResourcePackIndex() {
    if (!s_packsScanned) scanResourcePacks();
    return s_activePack;
}

bool PngLoader::setActiveResourcePack(int idx) {
    if (!s_packsScanned) scanResourcePacks();
    if (idx < 0 || idx >= s_packCount) return false;
    s_activePack = idx;
    return true;
}

const char* PngLoader::resourcePackName(int idx) {
    if (!s_packsScanned) scanResourcePacks();
    return (idx >= 0 && idx < s_packCount) ? s_packs[idx].name : "Default";
}

const char* PngLoader::resourcePackSubtitle(int idx) {
    if (!s_packsScanned) scanResourcePacks();
    if (idx < 0 || idx >= s_packCount || s_packs[idx].kind == 0) return "Built-in CC0 Textures";
    return (s_packs[idx].kind == 1) ? "26.4 / Folder Pack" : "Classic Texture Sheet";
}

bool PngLoader::findResourcePackRoot(char* outTexRoot, size_t cap) {
    if (!outTexRoot || cap < 32 || !WorldSave::isAvailable()) return false;
    if (!s_packsScanned) scanResourcePacks();
    if (s_activePack <= 0 || s_activePack >= s_packCount) return false;
    if (s_packs[s_activePack].texRoot[0] == '\0') return false;
    snprintf(outTexRoot, cap, "%s", s_packs[s_activePack].texRoot);
    return true;
}

bool PngLoader::getActiveSheetDir(char* outDir, size_t cap) {
    if (!outDir || cap < 32 || !WorldSave::isAvailable()) return false;
    if (!s_packsScanned) scanResourcePacks();
    if (s_activePack <= 0 || s_activePack >= s_packCount) return false;
    if (s_packs[s_activePack].sheetDir[0] == '\0') return false;
    snprintf(outDir, cap, "%s", s_packs[s_activePack].sheetDir);
    return true;
}
