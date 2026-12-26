#include "player/Player.h"
#include "player/Inventory.h"
#include "world/World.h"
#include "world/Block.h"
#include "audio/Sfx.h"

namespace {
    // Player AABB in Q12: half-width 0.30 (1228), height 1.80 (7372)
    constexpr fx::fx32 HALF_W   = 1228;
    constexpr fx::fx32 HEIGHT   = 7372;
    constexpr int MAX_PITCH     = fx::degToBrads(85);
}

void Player::spawn(int gx, int gy, int gz, bool isCreative) {
    x = fx::fromInt(gx) + fx::HALF;
    y = fx::fromInt(gy) + 256;
    z = fx::fromInt(gz) + fx::HALF;
    vx = vy = vz = 0;
    yawBrads = 0;
    pitchBrads = fx::degToBrads(10);
    health = 20;
    armor = 0;
    hunger = 20;
    saturation = 10;
    air = 300;
    xpLevel = 0;
    xpProgress = 0;
    hurtTimer = 0;
    invulnTicks = 20;
    fireTicks = 0;
    onGround = false;
    inWater = false;
    inLava = false;
    inWeb = false;
    eyeInWater = false;
    sneaking = false;
    sprinting = false;
    blocking = false;
    creative = isCreative;
    flying = false;
    lastDeathCause = DEATH_GENERIC;
    m_jumpTapTimer = 0;
    m_sprintTapTimer = 0;
    m_exhaustion = 0;
    m_regenTimer = 0;
    m_fireDmgTimer = 0;
    m_drownTimer = 0;
    m_fallStartY = y;
    m_falling = false;
}

void Player::eatFood(int hungerRestore, int satRestore) {
    hunger = fx::minVal(20, hunger + hungerRestore);
    saturation = fx::minVal(hunger, saturation + satRestore);
}

void Player::addXp(int amount) {
    if (amount <= 0) return;
    xpProgress += amount;
    while (xpProgress >= 100) {
        xpProgress -= 100;
        xpLevel++;
    }
}

const char* Player::deathMessage() const {
    switch (lastDeathCause) {
        case DEATH_FALL:      return "You fell from a high place";
        case DEATH_DROWN:     return "You drowned";
        case DEATH_LAVA:      return "You tried to swim in lava";
        case DEATH_FIRE:      return "You went up in flames";
        case DEATH_STARVE:    return "You starved to death";
        case DEATH_ZOMBIE:    return "You were slain by a Zombie";
        case DEATH_SKELETON:  return "You were shot by a Skeleton";
        case DEATH_SPIDER:    return "You were slain by a Spider";
        case DEATH_BOOMER:    return "You were blown up by a Boomer";
        case DEATH_EMBER:     return "You were slain by an Ember Walker";
        case DEATH_SENTINEL:  return "You were crushed by a Stone Sentinel";
        case DEATH_EXPLOSION: return "You blew up";
        default:              return "You died";
    }
}

bool Player::applyDamage(int amount, bool bypassArmor, Inventory* inv, DeathCause cause) {
    if (creative || amount <= 0 || invulnTicks > 0 || health <= 0) return false;
    lastDeathCause = cause;
    int dmg = amount;
    if (!bypassArmor && blocking) {
        // Sword Blocking reduces incoming melee/projectile/explosion damage by 50%!
        dmg = (dmg + 1) / 2;
    }
    if (!bypassArmor && armor > 0) {
        // Authentic BlockCraftDS armor formula: 4% reduction per armor point (up to 80% at 20 pts)
        const int keepPct = 100 - armor * 4;
        dmg = (dmg * keepPct + 50) / 100;
        if (dmg < 1) dmg = 1;
        if (inv) {
            if (inv->damageEquippedArmor()) Sfx::toolBreak();
            armor = inv->armorPoints();
        }
    }
    health = fx::maxVal(0, health - dmg);
    hurtTimer = 10;
    invulnTicks = 10;   // 0.5 s i-frames
    Sfx::playerHurt();
    return true;
}

void Player::turn(int deltaYawBrads, int deltaPitchBrads) {
    yawBrads = (yawBrads + deltaYawBrads) & 0x7FFF;
    pitchBrads = fx::clamp(pitchBrads + deltaPitchBrads, -MAX_PITCH, MAX_PITCH);
}

void Player::lookDir(fx::fx32& dx, fx::fx32& dy, fx::fx32& dz) const {
    // Matches Renderer3D::applyCamera (glRotateXi(pitch), glRotateYi(yaw)):
    // Forward vector is (sin(yaw)*cos(pitch), -sin(pitch), -cos(yaw)*cos(pitch))
    const fx::fx32 cp = fx::cosBrads(pitchBrads);
    const fx::fx32 sp = fx::sinBrads(pitchBrads);
    const fx::fx32 sy = fx::sinBrads(yawBrads);
    const fx::fx32 cy = fx::cosBrads(yawBrads);
    dx =  fx::mul(sy, cp);
    dy = -sp;
    dz = -fx::mul(cy, cp);
}

bool Player::collides(const World& world, fx::fx32 nx, fx::fx32 ny, fx::fx32 nz) const {
    const int minX = fx::floorToInt(nx - HALF_W);
    const int maxX = fx::floorToInt(nx + HALF_W);
    const int minY = fx::floorToInt(ny);
    const int maxY = fx::floorToInt(ny + HEIGHT - 64);
    const int minZ = fx::floorToInt(nz - HALF_W);
    const int maxZ = fx::floorToInt(nz + HALF_W);

    for (int by = minY; by <= maxY; by++) {
        for (int bz = minZ; bz <= maxZ; bz++) {
            for (int bx = minX; bx <= maxX; bx++) {
                const uint8_t b = world.getBlock(bx, by, bz);
                if ((b == BLK_FENCE_GATE || b == BLK_DOOR) && (world.getMeta(bx, by, bz) & 1u)) continue;   // open gate/door
                if (Blocks::isSolid(b)) return true;
            }
        }
    }
    return false;
}

bool Player::overlapsBlock(int bx, int by, int bz) const {
    const fx::fx32 bMinX = fx::fromInt(bx),     bMaxX = fx::fromInt(bx + 1);
    const fx::fx32 bMinY = fx::fromInt(by),     bMaxY = fx::fromInt(by + 1);
    const fx::fx32 bMinZ = fx::fromInt(bz),     bMaxZ = fx::fromInt(bz + 1);
    return (x + HALF_W > bMinX) && (x - HALF_W < bMaxX) &&
           (y + HEIGHT > bMinY) && (y < bMaxY) &&
           (z + HALF_W > bMinZ) && (z - HALF_W < bMaxZ);
}

void Player::tick(const World& world, const PlayerInput& in, Inventory* inv) {
    if (m_jumpTapTimer > 0) m_jumpTapTimer--;
    if (m_sprintTapTimer > 0) m_sprintTapTimer--;
    if (hurtTimer > 0) hurtTimer--;
    if (invulnTicks > 0) invulnTicks--;

    // Creative double-tap Jump toggles Fly
    if (creative && in.jumpDown) {
        if (m_jumpTapTimer > 0) {
            flying = !flying;
            vy = 0;
            m_jumpTapTimer = 0;
        } else {
            m_jumpTapTimer = 7;   // ~0.35 s at 20 TPS
        }
    }

    // TU5 Sprint: double-tap Forward (requires hunger > 6 in Survival, cancels on stop/sneak/water)
    if (in.fwdDown) {
        if (m_sprintTapTimer > 0 && !sneaking && !inWater && (creative || hunger > 6)) {
            sprinting = true;
            m_sprintTapTimer = 0;
        } else {
            m_sprintTapTimer = 7;
        }
    }
    if (in.fwd <= 0 || sneaking || inWater || (!creative && hunger <= 6)) {
        sprinting = false;
    }

    // Check water & lava immersion at feet, waist, and eye level (matched to exact 0.875 water surface!)
    const fx::fx32 eyFx = eyeY();
    const int ex = fx::floorToInt(x), ey = fx::floorToInt(eyFx), ez = fx::floorToInt(z);
    const uint8_t waistBlk = world.getBlock(ex, fx::floorToInt(y + 2048), ez);
    const uint8_t eyeBlk   = world.getBlock(ex, ey, ez);
    const uint8_t feetBlk  = world.getBlock(ex, fx::floorToInt(y + 512), ez);
    inWater = (waistBlk == BLK_WATER || eyeBlk == BLK_WATER || feetBlk == BLK_WATER);
    inLava  = (waistBlk == BLK_LAVA  || eyeBlk == BLK_LAVA  || feetBlk == BLK_LAVA);
    inWeb   = (waistBlk == BLK_COBWEB || feetBlk == BLK_COBWEB || eyeBlk == BLK_COBWEB);
    const bool inAnyLiquid = inWater || inLava;
    if (eyeBlk == BLK_WATER) {
        const bool waterAbove = (world.getBlock(ex, ey + 1, ez) == BLK_WATER);
        eyeInWater = waterAbove || ((eyFx & 4095) < 3584);
    } else {
        eyeInWater = false;
    }
    const bool onClimbable = (waistBlk == BLK_LADDER || feetBlk == BLK_LADDER ||
                              waistBlk == BLK_VINES  || feetBlk == BLK_VINES);

    // Lava & Fire burning damage (Water immediately extinguishes fire!)
    if (inWater || creative) {
        fireTicks = 0;
        m_fireDmgTimer = 0;
    } else if (inLava) {
        fireTicks = 80;
        if (++m_fireDmgTimer >= 10) {
            m_fireDmgTimer = 0;
            applyDamage(4, false, inv, DEATH_LAVA);
        }
    } else if (fireTicks > 0) {
        fireTicks--;
        if (++m_fireDmgTimer >= 20) {
            m_fireDmgTimer = 0;
            applyDamage(1, false, inv, DEATH_FIRE);
        }
    } else {
        m_fireDmgTimer = 0;
    }

    // Underwater breath / drowning (Survival only; bypasses armor)
    if (eyeInWater && !creative) {
        if (air > 0) {
            air--;
            m_drownTimer = 0;
        } else {
            if (++m_drownTimer >= 20) {
                m_drownTimer = 0;
                applyDamage(2, true, inv, DEATH_DROWN);
            }
        }
    } else {
        air = 300;
        m_drownTimer = 0;
    }

    // TU5 Hunger exhaustion, natural HP regen (hunger >= 18), and starvation (hunger == 0)
    if (!creative) {
        if (sprinting) m_exhaustion += 4;
        else if ((in.fwd != 0 || in.strafe != 0) && !sneaking) m_exhaustion += 1;

        if (m_exhaustion >= 360) {
            m_exhaustion -= 360;
            if (saturation > 0) saturation--;
            else if (hunger > 0) hunger--;
        }

        if (hunger >= 18 && health > 0 && health < 20) {
            if (++m_regenTimer >= 80) {
                m_regenTimer = 0;
                health++;
                m_exhaustion += 120;
            }
        } else if (hunger == 0 && health > 2) {
            if (++m_regenTimer >= 80) {
                m_regenTimer = 0;
                applyDamage(1, true, inv, DEATH_STARVE);
            }
        } else {
            m_regenTimer = 0;
        }
    }

    // Horizontal movement input (20 TPS -> walk ~4.3 blk/s, sprint ~5.6 blk/s, Creative sprint-fly 2300!)
    const int fwd = in.fwd;
    const int strafe = in.strafe;

    fx::fx32 speed = flying ? (sprinting ? 2300 : 1500)
                            : ((sneaking || blocking) ? 440 : (inLava ? 340 : (inWater ? 520 : (sprinting ? 1280 : 920))));
    if (inWeb && !flying) speed = speed / 3;
    const fx::fx32 sy = fx::sinBrads(yawBrads);
    const fx::fx32 cy = fx::cosBrads(yawBrads);

    // Forward = (+sin, -cos), Right = (+cos, +sin)
    fx::fx32 moveX = fx::mul(sy * fwd + cy * strafe, speed);
    fx::fx32 moveZ = fx::mul(-cy * fwd + sy * strafe, speed);
    if (fwd != 0 && strafe != 0) {
        moveX = (moveX * 2896) >> 12;   // 1/sqrt(2)
        moveZ = (moveZ * 2896) >> 12;
    }

    vx = moveX;
    vz = moveZ;

    // Reset fall distance safely in water, cobwebs, climbables, or creative flight (MLG water bucket works!)
    if (flying || inWater || inWeb || onClimbable) {
        m_falling = false;
        m_fallStartY = y;
    }

    // Optional Auto-Jump: smoothly hop up 1-block solid ledges while walking
    bool autoHop = false;
    if (in.autoJump && onGround && !sneaking && !flying && !inAnyLiquid && (fwd != 0 || strafe != 0)) {
        const bool blockedX = (vx != 0) && collides(world, x + vx, y, z);
        const bool blockedZ = (vz != 0) && collides(world, x, y, z + vz);
        if ((blockedX || blockedZ) &&
            !collides(world, x, y + fx::ONE + 256, z) &&
            !collides(world, x + vx, y + fx::ONE + 256, z + vz)) {
            autoHop = true;
        }
    }

    // Vertical physics (gravity, jump, water/lava swim, vine/ladder climb, creative fly)
    if (flying) {
        vy = 0;
        if (in.jumpHeld)    vy =  1150;
        if (in.descendHeld) vy = -1150;
    } else if (onClimbable) {
        vy = (in.jumpHeld || in.fwd > 0) ? 680 : (sneaking ? 0 : -400);
    } else if (inAnyLiquid) {
        vy -= 90;   // gentle liquid sink
        if (vy < -600) vy = -600;
        if (in.jumpHeld) vy = inLava ? 480 : 720;   // swim upward
    } else {
        vy -= 328;   // ~0.08 blocks/tick^2 (BlockCraftDS gravity)
        if (inWeb && vy < -150) vy = -150;
        else if (vy < -4800) vy = -4800;
        if ((in.jumpHeld || autoHop) && onGround) {
            vy = 1720;   // ~0.42 blocks/tick (clears 1.25 blocks)
            onGround = false;
            if (!creative) m_exhaustion += sprinting ? 35 : 10;
        }
    }

    // Move Y first & track fall apex for authentic Survival fall damage
    const fx::fx32 ny = y + vy;
    if (!collides(world, x, ny, z)) {
        if (vy < 0 && !flying && !inWater && !onClimbable) {
            if (!m_falling) { m_falling = true; m_fallStartY = y; }
            else if (y > m_fallStartY) m_fallStartY = y;
        } else if (vy >= 0) {
            m_falling = false;
            m_fallStartY = ny;
        }
        y = ny;
        onGround = false;
    } else {
        if (vy < 0) {
            onGround = true;
            if (flying) flying = false;
            y = fx::fromInt(fx::floorToInt(ny) + 1);
            // Authentic BlockCraftDS fall damage: > 3 blocks deals (fallBlocks - 3) half-hearts!
            if (m_falling && !creative && !inWater) {
                const int fallBlocks = (m_fallStartY - y) >> 12;
                if (fallBlocks > 3) {
                    applyDamage(fallBlocks - 3, true, inv, DEATH_FALL);
                }
            }
            m_falling = false;
            m_fallStartY = y;
        }
        vy = 0;
    }

    // Move X (with Sneak ledge-guard & LCE world border)
    const fx::fx32 nx = x + vx;
    const int lim = WorldGen::worldHalfLimitBlocks(world.worldSize());
    const bool inBoundsX = (lim <= 0) || (nx > fx::fromInt(-lim + 2) && nx < fx::fromInt(lim - 2));
    if (inBoundsX && !collides(world, nx, y, z)) {
        if (!sneaking || !onGround || collides(world, nx, y - 512, z)) {
            x = nx;
        }
    }

    // Move Z (with Sneak ledge-guard & LCE world border)
    const fx::fx32 nz = z + vz;
    const bool inBoundsZ = (lim <= 0) || (nz > fx::fromInt(-lim + 2) && nz < fx::fromInt(lim - 2));
    if (inBoundsZ && !collides(world, x, y, nz)) {
        if (!sneaking || !onGround || collides(world, x, y - 512, nz)) {
            z = nz;
        }
    }

    // Keep player above void
    if (y < fx::fromInt(2)) {
        y = fx::fromInt(56);
        vy = 0;
        m_falling = false;
        m_fallStartY = y;
    }
}
