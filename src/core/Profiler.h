#ifndef CORE_PROFILER_H
#define CORE_PROFILER_H

#include <stdint.h>

// Hardware timer (timers 2+3 cascaded @ 33.514 MHz) & DS 4 MB RAM / GPU telemetry.
namespace Profiler {
    constexpr uint32_t TICKS_PER_MS = 33514u;

    void     init();
    uint32_t nowTicks();
    uint32_t elapsedMs(uint32_t startTicks);

    void     onFrameRendered();
    void     onGameTick();
    void     updatePerSecond();

    uint32_t fps();
    uint32_t tps();
    uint32_t freeRamKB();
    uint32_t usedStaticKB();
    int      gpuPolys();
    int      gpuVerts();
    bool     gpuOverflow();
    void     clearGpuFlags();
}

#endif
