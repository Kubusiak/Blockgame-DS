#ifndef CORE_FIXEDMATH_H
#define CORE_FIXEDMATH_H

#include <nds.h>
#include <nds/arm9/math.h>
#include <nds/arm9/trig_lut.h>
#include <stdint.h>

// Zero-float Q12 fixed-point math for ARM946E-S (67 MHz, no FPU).
// 1.0 == 4096 (1 << 12), matching libnds v16/f32 and sinLerp/cosLerp directly.
namespace fx {
    using fx32 = int32_t;

    constexpr int  SHIFT = 12;
    constexpr fx32 ONE   = 1 << SHIFT;          // 4096
    constexpr fx32 HALF  = 1 << (SHIFT - 1);    // 2048

    constexpr inline fx32 fromInt(int v)       { return (fx32)v << SHIFT; }
    constexpr inline int  floorToInt(fx32 v)   { return v >> SHIFT; }
    constexpr inline fx32 frac(fx32 v)         { return v & (ONE - 1); }
    constexpr inline fx32 abs(fx32 v)          { return v < 0 ? -v : v; }

    template <typename T>
    constexpr inline T clamp(T v, T lo, T hi)  { return v < lo ? lo : (v > hi ? hi : v); }

    template <typename T>
    constexpr inline T minVal(T a, T b)        { return a < b ? a : b; }

    template <typename T>
    constexpr inline T maxVal(T a, T b)        { return a > b ? a : b; }

    inline fx32 mul(fx32 a, fx32 b) {
        return (fx32)(((int64_t)a * (int64_t)b) >> SHIFT);
    }

    // Uses Nintendo DS hardware 64-bit divider (divf32)
    inline fx32 div(fx32 a, fx32 b) {
        if (b == 0) return 0;
        return divf32(a, b);
    }

    // Angle in libnds binary degrees (0..32767 = 0..360 deg). Returns Q12 [-4096, 4096].
    inline fx32 sinBrads(int brads) { return (fx32)sinLerp((s16)(brads & 0x7FFF)); }
    inline fx32 cosBrads(int brads) { return (fx32)cosLerp((s16)(brads & 0x7FFF)); }

    constexpr inline int degToBrads(int deg) { return (deg * 32768) / 360; }

    struct Vec3 {
        fx32 x, y, z;
    };
}

#endif
