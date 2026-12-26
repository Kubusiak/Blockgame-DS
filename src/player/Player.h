#ifndef PLAYER_PLAYER_H
#define PLAYER_PLAYER_H

#include <nds.h>
#include "core/FixedMath.h"

class World;
class Inventory;

struct PlayerInput {
    int8_t fwd         = 0;     // -1 backward, 0 idle, +1 forward
    int8_t strafe      = 0;     // -1 left, 0 idle, +1 right
    bool   fwdDown     = false; // rising edge of forward (double-tap sprint)
    bool   jumpHeld    = false; // jump / swim up / fly ascend / climb up
    bool   jumpDown    = false; // rising edge of jump (double-tap creative fly)
    bool   descendHeld = false; // fly descend
    bool   autoJump    = false; // auto-hop 1-block ledges while walking
};

enum DeathCause : uint8_t {
    DEATH_GENERIC = 0,
    DEATH_FALL,
    DEATH_DROWN,
    DEATH_LAVA,
    DEATH_FIRE,
    DEATH_STARVE,
    DEATH_ZOMBIE,
    DEATH_SKELETON,
    DEATH_SPIDER,
    DEATH_BOOMER,
    DEATH_EMBER,
    DEATH_SENTINEL,
    DEATH_EXPLOSION
};

// Fixed-point player physics & camera (zero floats in hot tick loop).
class Player {
public:
    fx::fx32 x = 0, y = fx::fromInt(52), z = 0;
    fx::fx32 vx = 0, vy = 0, vz = 0;
    int yawBrads = 0;        // 0 = looking -Z (North), +90 deg = +X (East)
    int pitchBrads = 0;      // clamped [-85 deg, +85 deg]
    int health     = 20;     // 0..20 (10 hearts)
    int armor      = 0;      // 0..20
    int hunger     = 20;     // 0..20 (TU5 10 shanks)
    int saturation = 10;     // hidden food buffer
    int air        = 300;    // 0..300 ticks (15s underwater breath -> 10 bubbles)
    int xpLevel    = 0;      // TU5/New 3DS XP level
    int xpProgress = 0;      // 0..100 toward next level
    int hurtTimer  = 0;      // >0: red flash & camera tilt after damage
    int invulnTicks= 0;      // >0: 0.5s damage invulnerability frames
    int fireTicks  = 0;      // >0: burning from lava
    bool hasBedSpawn = false;
    int  bedSpawnX = 0, bedSpawnY = 50, bedSpawnZ = 0;
    bool onGround   = false;
    bool inWater    = false;
    bool inLava     = false;
    bool inWeb      = false;
    bool eyeInWater = false;
    bool sneaking   = false;
    bool sprinting  = false;
    bool blocking   = false;
    bool creative   = false;
    bool flying     = false;
    DeathCause lastDeathCause = DEATH_GENERIC;

    void spawn(int gx, int gy, int gz, bool isCreative);
    void eatFood(int hungerRestore, int satRestore);
    void addXp(int amount);
    int  score() const { return xpLevel * 100 + xpProgress; }
    const char* deathMessage() const;
    bool applyDamage(int amount, bool bypassArmor, Inventory* inv = nullptr, DeathCause cause = DEATH_GENERIC);
    void turn(int deltaYawBrads, int deltaPitchBrads);
    void tick(const World& world, const PlayerInput& input, Inventory* inv = nullptr);

    fx::fx32 eyeY() const { return y + (sneaking ? 5600 : 6635); }   // 1.37 vs 1.62 blocks in Q12
    void lookDir(fx::fx32& dx, fx::fx32& dy, fx::fx32& dz) const;
    bool overlapsBlock(int bx, int by, int bz) const;

private:
    bool collides(const World& world, fx::fx32 nx, fx::fx32 ny, fx::fx32 nz) const;
    int  m_jumpTapTimer   = 0;
    int  m_sprintTapTimer = 0;
    int  m_exhaustion     = 0;
    int  m_regenTimer     = 0;
    int  m_fireDmgTimer   = 0;
    int  m_drownTimer     = 0;
    fx::fx32 m_fallStartY = 0;
    bool m_falling        = false;
};

#endif
