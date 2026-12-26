#ifndef AUDIO_MUSICPLAYER_H
#define AUDIO_MUSICPLAYER_H

#include <stdint.h>

// Lightweight NitroFS streaming music player for standard 4 MB Nintendo DS.
// Streams 512-byte IMA-ADPCM blocks ("MUS1" @ 8000 Hz mono) into an 8 KB 16-bit PCM ring buffer
// on a single looping libnds hardware channel (Timers 0+1 track playback position; Timers 2+3 stay free for Profiler).
namespace MusicPlayer {
    enum Context : uint8_t {
        CTX_MENU       = 0,   // Title / Menu: menu1 (Another August), menu2 (Emotional Piano Loop)
        CTX_OVERWORLD  = 1,   // Overworld: calm1..calm4
        CTX_CAVE_EMBER = 2    // Caves & Ember Realm: calm4 (Calm Ambient 3)
    };

    void init(bool nitroReady);
    void setEnabled(bool enabled);
    void setContext(Context ctx);
    void setVolume(int percent);   // 0..100
    bool isPlaying();
    const char* currentTrackName();

    // Call once per main-loop iteration; decodes at most 1 sector (~0.2 ms) when ring buffer needs refill.
    void update(bool allowPlay);
    void stop();
}

#endif
