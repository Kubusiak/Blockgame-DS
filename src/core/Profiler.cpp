#include "core/Profiler.h"
#include <nds.h>
#include <malloc.h>
#include <unistd.h>

extern "C" {
    extern char __end__[];
    extern char __ewram_end[];
}

namespace {
    uint32_t s_lastSecTicks = 0;
    uint32_t s_frameAcc = 0;
    uint32_t s_tickAcc = 0;
    uint32_t s_fps = 0;
    uint32_t s_tps = 0;
    int      s_lastPolys = 0;
    int      s_lastVerts = 0;
    bool     s_overflow = false;
}

void Profiler::init() {
    TIMER2_DATA = 0;
    TIMER3_DATA = 0;
    TIMER2_CR = TIMER_ENABLE | ClockDivider_1;
    TIMER3_CR = TIMER_ENABLE | TIMER_CASCADE;
    s_lastSecTicks = nowTicks();
}

uint32_t Profiler::nowTicks() {
    uint16_t hi1 = TIMER3_DATA;
    uint16_t lo  = TIMER2_DATA;
    uint16_t hi2 = TIMER3_DATA;
    if (hi1 != hi2) lo = TIMER2_DATA;
    return ((uint32_t)hi2 << 16) | lo;
}

uint32_t Profiler::elapsedMs(uint32_t startTicks) {
    return (nowTicks() - startTicks) / TICKS_PER_MS;
}

void Profiler::onFrameRendered() {
    s_frameAcc++;
    s_lastPolys = (int)GFX_POLYGON_RAM_USAGE;
    s_lastVerts = (int)GFX_VERTEX_RAM_USAGE;
    if (GFX_CONTROL & GL_POLY_OVERFLOW) s_overflow = true;
}

void Profiler::onGameTick() {
    s_tickAcc++;
}

void Profiler::updatePerSecond() {
    const uint32_t now = nowTicks();
    const uint32_t dt = now - s_lastSecTicks;
    if (dt >= TICKS_PER_MS * 1000u) {
        s_fps = (uint32_t)(((uint64_t)s_frameAcc * (TICKS_PER_MS * 1000ull) + (dt >> 1)) / dt);
        s_tps = (uint32_t)(((uint64_t)s_tickAcc  * (TICKS_PER_MS * 1000ull) + (dt >> 1)) / dt);
        s_frameAcc = 0;
        s_tickAcc = 0;
        s_lastSecTicks = now;
    }
}

uint32_t Profiler::fps() { return s_fps; }
uint32_t Profiler::tps() { return s_tps; }
int      Profiler::gpuPolys() { return s_lastPolys; }
int      Profiler::gpuVerts() { return s_lastVerts; }
bool     Profiler::gpuOverflow() { return s_overflow; }
void     Profiler::clearGpuFlags() {
    GFX_CONTROL |= GL_POLY_OVERFLOW | GL_COLOR_UNDERFLOW;
    s_overflow = false;
}

uint32_t Profiler::usedStaticKB() {
    return (uint32_t)((uintptr_t)__end__ - 0x02000000u) >> 10;
}

uint32_t Profiler::freeRamKB() {
    const uintptr_t curBrk = (uintptr_t)sbrk(0);
    const uintptr_t heapTop = (uintptr_t)__ewram_end;
    const size_t unmapped = (heapTop > curBrk) ? (size_t)(heapTop - curBrk) : 0;
    const struct mallinfo mi = mallinfo();
    return (uint32_t)((unmapped + (size_t)mi.fordblks) >> 10);
}
