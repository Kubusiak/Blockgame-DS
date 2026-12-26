#ifndef CORE_RNG_H
#define CORE_RNG_H

#include <stdint.h>

// Deterministic integer RNG & spatial hashes (no libc rand() in world generation).
class Rng {
public:
    explicit Rng(uint32_t seed = 0x12345678u) : m_state(seed ? seed : 0x9E3779B9u) {}

    void seed(uint32_t s) { m_state = s ? s : 0x9E3779B9u; }

    uint32_t nextU32() {
        uint32_t x = m_state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        m_state = x;
        return x;
    }

    int nextInt(int bound) {
        if (bound <= 1) return 0;
        return (int)(nextU32() % (uint32_t)bound);
    }

    static inline uint32_t hash2D(int x, int z, uint32_t seed) {
        uint32_t h = (uint32_t)x * 374761393u ^ (uint32_t)z * 668265263u ^ seed * 1442695041u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return h ^ (h >> 16);
    }

    static inline uint32_t hash3D(int x, int y, int z, uint32_t seed) {
        uint32_t h = (uint32_t)x * 374761393u ^ (uint32_t)y * 2246822519u ^ (uint32_t)z * 668265263u ^ seed;
        h = (h ^ (h >> 13)) * 1274126177u;
        return h ^ (h >> 16);
    }

private:
    uint32_t m_state;
};

#endif
