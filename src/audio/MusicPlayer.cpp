#include "audio/MusicPlayer.h"
#include "core/Profiler.h"
#include "world/WorldSave.h"
#include <nds.h>
#include <stdio.h>
#include <string.h>

namespace {
    constexpr int RING_SAMPLES = 16384;              // 32 KB 16-bit ring (~0.74 s at 22050 Hz lossless PCM — zero load stutter!)
    constexpr uint32_t RING_MASK = RING_SAMPLES - 1;
    constexpr int MAX_BLOCK_BYTES = 2048;            // 1024 16-bit samples per MUS2 read (or 512 B for legacy MUS1)
    constexpr int REFILL_MARGIN = 8192;              // refill when < ~0.37 s buffered

    alignas(32) int16_t s_ring[RING_SAMPLES];
    uint8_t s_blockBuf[MAX_BLOCK_BYTES];

    const char* const TRACKS[] = {
        "menu1",   // 0: Another August
        "menu2",   // 1: Emotional Piano Loop
        "calm1",   // 2: Calm Piano 1 (Vaporware)
        "calm2",   // 3: Calm Relax 1
        "calm3",   // 4: Calm Ambient 2
        "calm4"    // 5: Calm Ambient 3 (Overworld + Caves + Ember Realm)
    };
    constexpr int TRACK_COUNT = (int)(sizeof(TRACKS) / sizeof(TRACKS[0]));

    MusicPlayer::Context s_context = MusicPlayer::CTX_MENU;

    bool trackAllowedInContext(int trackIdx, MusicPlayer::Context ctx) {
        if (ctx == MusicPlayer::CTX_MENU)       return (trackIdx == 0 || trackIdx == 1);
        if (ctx == MusicPlayer::CTX_CAVE_EMBER) return (trackIdx == 5);
        return (trackIdx >= 2 && trackIdx <= 5);
    }

    int pickTrackForContext(MusicPlayer::Context ctx, int prevTrack) {
        if (ctx == MusicPlayer::CTX_CAVE_EMBER) return 5;
        const int first = (ctx == MusicPlayer::CTX_MENU) ? 0 : 2;
        const int count = (ctx == MusicPlayer::CTX_MENU) ? 2 : 4;
        int idx = first + (int)((Profiler::nowTicks() >> 4) % (uint32_t)count);
        if (idx == prevTrack && count > 1) idx = first + ((idx - first + 1) % count);
        return idx;
    }

    // Standard IMA-ADPCM step & index tables
    const int16_t IMA_STEP[89] = {
        7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,
        157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,
        1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,
        12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767
    };
    const int8_t IMA_INDEX[16] = { -1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8 };

    bool     s_nitroReady = false;
    bool     s_enabled = true;
    int      s_volume = 96;          // 0..127 DS hardware volume
    int      s_channel = -1;
    FILE*    s_file = nullptr;
    uint16_t s_rate = 22050;
    uint16_t s_blockBytes = 2048;
    bool     s_isRawPcm = true;      // true = MUS2 lossless 16-bit PCM (0 CPU decode!), false = MUS1 IMA-ADPCM
    uint32_t s_blocksLeft = 0;
    uint32_t s_writePos = 0;
    uint32_t s_ticksPerSample = 4194;
    uint32_t s_lastTimer = 0;
    uint64_t s_totalTicks = 0;
    uint32_t s_pauseUntilTicks = 0;
    int      s_lastTrack = -1;
    int      s_curTrack = -1;
    bool     s_eofDraining = false;
    uint32_t s_eofSample = 0;

    inline uint32_t readAudioTimer() {
        uint16_t hi1 = TIMER1_DATA;
        uint16_t lo  = TIMER0_DATA;
        uint16_t hi2 = TIMER1_DATA;
        if (hi1 != hi2) lo = TIMER0_DATA;
        return ((uint32_t)hi2 << 16) | lo;
    }

    void startAudioTimer() {
        TIMER0_CR = 0;
        TIMER1_CR = 0;
        TIMER0_DATA = 0;
        TIMER1_DATA = 0;
        TIMER0_CR = TIMER_ENABLE | ClockDivider_1;
        TIMER1_CR = TIMER_ENABLE | TIMER_CASCADE;
        s_lastTimer = readAudioTimer();
        s_totalTicks = 0;
    }

    int decodeImaBlock(const uint8_t* in, int bytes, uint32_t pos) {
        if (bytes < 5) return 0;
        int pred = (int16_t)(in[0] | (in[1] << 8));
        int idx  = in[2];
        if (idx > 88) idx = 88;
        s_ring[pos++ & RING_MASK] = (int16_t)pred;
        int written = 1;
        for (int i = 4; i < bytes; i++) {
            const int b = in[i];
            for (int h = 0; h < 2; h++) {
                const int code = h ? (b >> 4) : (b & 15);
                const int step = IMA_STEP[idx];
                int diff = ((2 * (code & 7) + 1) * step) >> 3;
                if (code & 8) diff = -diff;
                pred += diff;
                if (pred > 32767) pred = 32767;
                else if (pred < -32768) pred = -32768;
                idx += IMA_INDEX[code];
                if (idx < 0) idx = 0;
                else if (idx > 88) idx = 88;
                s_ring[pos++ & RING_MASK] = (int16_t)pred;
                written++;
            }
        }
        return written;
    }

    bool decodeNextSector() {
        if (!s_file || s_blocksLeft == 0) return false;
        if (s_isRawPcm) {
            // MUS2: Lossless 16-bit PCM straight into ring buffer (zero CPU decoding!)
            const uint32_t samples = (uint32_t)(s_blockBytes >> 1);
            const uint32_t idx = s_writePos & RING_MASK;
            const uint32_t first = (idx + samples <= RING_SAMPLES) ? samples : (RING_SAMPLES - idx);
            if (fread(&s_ring[idx], 2, first, s_file) != first) {
                s_blocksLeft = 0;
                return false;
            }
            if (first < samples) {
                const uint32_t rem = samples - first;
                if (fread(&s_ring[0], 2, rem, s_file) != rem) {
                    s_blocksLeft = 0;
                    return false;
                }
            }
            s_blocksLeft--;
            s_writePos += samples;
            DC_FlushRange(s_ring, sizeof(s_ring));
            return true;
        }
        if (fread(s_blockBuf, 1, s_blockBytes, s_file) != s_blockBytes) {
            s_blocksLeft = 0;
            return false;
        }
        s_blocksLeft--;
        const int n = decodeImaBlock(s_blockBuf, s_blockBytes, s_writePos);
        s_writePos += (uint32_t)n;
        DC_FlushRange(s_ring, sizeof(s_ring));
        return true;
    }

    void fillSilence(int samples) {
        for (int i = 0; i < samples; i++) s_ring[s_writePos++ & RING_MASK] = 0;
        DC_FlushRange(s_ring, sizeof(s_ring));
    }

    bool startNextTrack() {
        if (!s_nitroReady) return false;
        const int idx = pickTrackForContext(s_context, s_lastTrack);
        s_lastTrack = idx;
        s_curTrack = idx;

        // Check <sd>/Blockgame/music/<track>.mus on SD card first, then built-in NitroFS!
        char path[88];
        FILE* f = nullptr;
        if (WorldSave::isAvailable()) {
            char rel[40];
            snprintf(rel, sizeof(rel), "music/%s.mus", TRACKS[idx]);
            WorldSave::buildPath(path, sizeof(path), rel);
            f = fopen(path, "rb");
        }
        if (!f) {
            snprintf(path, sizeof(path), "nitro:/music/%s.mus", TRACKS[idx]);
            f = fopen(path, "rb");
        }
        if (!f) return false;

        uint8_t hdr[512];
        if (fread(hdr, 1, 512, f) != 512) {
            fclose(f);
            return false;
        }
        const bool isMus2 = (memcmp(hdr, "MUS2", 4) == 0);
        const bool isMus1 = (memcmp(hdr, "MUS1", 4) == 0);
        if (!isMus2 && !isMus1) {
            fclose(f);
            return false;
        }

        const uint16_t rate       = (uint16_t)(hdr[4] | (hdr[5] << 8));
        const uint16_t blockBytes = (uint16_t)(hdr[6] | (hdr[7] << 8));
        const uint32_t blockCount = (uint32_t)hdr[8] | ((uint32_t)hdr[9] << 8) |
                                    ((uint32_t)hdr[10] << 16) | ((uint32_t)hdr[11] << 24);
        if (rate < 4000 || rate > 32768 || blockBytes < 32 || blockBytes > MAX_BLOCK_BYTES || blockCount == 0) {
            fclose(f);
            return false;
        }

        s_file = f;
        s_rate = rate;
        s_blockBytes = blockBytes;
        s_isRawPcm = isMus2;
        s_blocksLeft = blockCount;
        s_writePos = 0;
        s_eofDraining = false;
        // Exact DS hardware sample period: ARM7 timer reloads -(0x1000000 / rate), ARM9 bus clock = 2 * 0x1000000
        s_ticksPerSample = 2u * (0x1000000u / (uint32_t)s_rate);

        memset(s_ring, 0, sizeof(s_ring));
        // Pre-fill 10 blocks (~10240 samples = ~0.46 s at 22 kHz) before starting looping hardware DMA channel
        for (int k = 0; k < 10 && s_blocksLeft > 0; k++) decodeNextSector();
        DC_FlushRange(s_ring, sizeof(s_ring));

        startAudioTimer();
        s_channel = soundPlaySample(s_ring, SoundFormat_16Bit, sizeof(s_ring), s_rate, (u8)s_volume, 64, true, 0);
        if (s_channel < 0) {
            fclose(s_file);
            s_file = nullptr;
            return false;
        }
        return true;
    }
}

void MusicPlayer::init(bool nitroReady) {
    s_nitroReady = nitroReady;
    soundEnable();
    // Short 1.5s gentle pause before first track starts
    s_pauseUntilTicks = Profiler::nowTicks() + Profiler::TICKS_PER_MS * 1500u;
}

void MusicPlayer::setEnabled(bool enabled) {
    s_enabled = enabled;
    if (!enabled) stop();
}

void MusicPlayer::setContext(Context ctx) {
    if (ctx == s_context) return;
    s_context = ctx;
    if (s_channel >= 0 && !trackAllowedInContext(s_curTrack, ctx)) {
        stop();
        // Smooth 0.8s pause before starting the new menu / biome track
        s_pauseUntilTicks = Profiler::nowTicks() + Profiler::TICKS_PER_MS * 800u;
    }
}

void MusicPlayer::setVolume(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    s_volume = (percent * 127) / 100;
    if (s_channel >= 0) soundSetVolume(s_channel, (u8)s_volume);
}

bool MusicPlayer::isPlaying() {
    return s_channel >= 0;
}

const char* MusicPlayer::currentTrackName() {
    return (s_curTrack >= 0 && s_curTrack < TRACK_COUNT) ? TRACKS[s_curTrack] : "";
}

void MusicPlayer::stop() {
    if (s_channel >= 0) {
        soundKill(s_channel);
        s_channel = -1;
    }
    if (s_file) {
        fclose(s_file);
        s_file = nullptr;
    }
    s_blocksLeft = 0;
    s_eofDraining = false;
    s_curTrack = -1;
}

void MusicPlayer::update(bool allowPlay) {
    if (!s_nitroReady || !s_enabled || !allowPlay) {
        if (s_channel >= 0) stop();
        return;
    }

    if (s_channel < 0) {
        if ((int32_t)(Profiler::nowTicks() - s_pauseUntilTicks) >= 0) {
            if (!startNextTrack()) {
                // Retry later if file/channel unavailable
                s_pauseUntilTicks = Profiler::nowTicks() + Profiler::TICKS_PER_MS * 10000u;
            }
        }
        return;
    }

    // 64-bit accumulated timer prevents 32-bit overflow at 128.15 s (which previously caused looping!)
    const uint32_t nowTimer = readAudioTimer();
    s_totalTicks += (uint32_t)(nowTimer - s_lastTimer);
    s_lastTimer = nowTimer;
    const uint32_t played = (uint32_t)(s_totalTicks / (uint64_t)s_ticksPerSample);

    if (s_eofDraining) {
        if (played >= s_eofSample) {
            stop();
            // Gentle 12-second pause between tracks (classic LCE pacing)
            s_pauseUntilTicks = Profiler::nowTicks() + Profiler::TICKS_PER_MS * 12000u;
        }
        return;
    }

    // Underrun recovery (e.g. after a long loading screen)
    if (played > s_writePos) {
        s_writePos = played;
        for (int k = 0; k < 2 && s_blocksLeft > 0; k++) decodeNextSector();
        return;
    }

    const uint32_t buffered = s_writePos - played;
    if (buffered < (uint32_t)REFILL_MARGIN) {
        if (!decodeNextSector()) {
            // End of track: pad silence so the looping channel doesn't repeat old audio, then stop cleanly
            s_eofSample = s_writePos + 1024;
            fillSilence(2048);
            s_eofDraining = true;
        }
    }
}
