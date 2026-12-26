# Guide: Resource Packs, Skins & SD Card Folders (`Blockgame DS`)

On first boot, `Blockgame DS` automatically creates a `/Blockgame/` folder at the **root of your SD card** for worlds, settings, custom **Minecraft 26.4 / 1.13–1.21 Resource Packs**, classic texture sheets, player skins, custom music, sound effects, and mods.

All `.png` files are decoded natively on the Nintendo DS (4 MB RAM, **0 bytes** of extra permanent RAM overhead) — **no PC conversion tools required**.

---

## 1. SD Card Folder Structure

After launching `Blockgame.nds` once, the following layout is created at your SD card root (`fat:/Blockgame/` or `sd:/Blockgame/`):

```text
<SD card root>/
└── Blockgame/
    ├── README.txt          # Quick reference of all paths
    ├── options.dat         # Saved game settings
    ├── achievements.dat    # Unlocked achievements progress
    ├── worlds/             # Unlimited saved worlds (w0, w1, w2, ...)
    ├── textures/           # Resource Packs (26.4 / 1.13–1.21 / 1.6–1.12 / classic)
    ├── skins/              # Custom player skins (.png, 64x64 or 64x32)
    ├── music/              # Custom music tracks (.mus)
    ├── sfx/                # Custom sound effects pack (sfx.pak)
    └── mods/               # Reserved folder for future mod support
```

> **Using melonDS?**
> Enable DLDI SD folder sync in melonDS (`Config → Emu Settings → DLDI → Sync SD image to folder`). Place your files directly inside your configured virtual SD folder (for example `sd_card/Blockgame/textures/`).

---

## 2. How to Add a Minecraft 26.4 (or 1.13–1.21) Resource Pack

### Step-by-step:
1. Download any Minecraft Resource Pack (e.g. a **26.4**, **1.21**, or **Faithful** pack).
2. **Extract the `.zip` archive** on your PC (`Blockgame DS` loads unpacked folders and `.png` files directly, not compressed `.zip` archives).
3. Copy the extracted pack folder into **`/Blockgame/textures/`** on your SD card.
4. Launch `Blockgame.nds` — the pack is detected and composited automatically during the startup splash screen.

### Supported folder layouts (pick any one):

**Option A — drop the extracted pack folder (recommended):**
```text
/Blockgame/textures/MyPack26.4/
└── assets/
    └── minecraft/
        └── textures/
            ├── block/
            ├── item/
            ├── entity/
            └── gui/sprites/hud/
```

**Option B — extract pack contents directly into `textures/`:**
```text
/Blockgame/textures/
└── assets/
    └── minecraft/
        └── textures/
            ├── block/
            ├── item/
            ├── entity/
            └── gui/sprites/hud/
```

**Option C — bare texture folders:**
```text
/Blockgame/textures/
├── block/
├── item/
├── entity/
└── gui/sprites/hud/
```

> **Note:** Newer Minecraft 26.4 blocks and items that do not exist in `Blockgame` (e.g. copper, cherry wood, amethyst, sculk) are **automatically ignored**. If a partial pack is missing a texture that `Blockgame` uses, that individual tile cleanly falls back to the built-in CC0 texture.

### What is loaded automatically from a 26.4 Resource Pack?
| Category | Path inside pack | Supported features |
|---|---|---|
| **Blocks** | `block/*.png` (and legacy `blocks/*.png`) | All in-game blocks + 10-stage mining cracks (`destroy_stage_0..9`), automatic biome tinting for grayscale grass/leaves/short grass (`grass_block_top`, `oak_leaves`, `short_grass`), automatic `grass_block_side_overlay` compositing, first-frame cropping & tinting for animated water/lava/portal strips (`water_still`, `lava_still`, `nether_portal`), and chest faces extracted from `entity/chest/normal.png`. |
| **Items** | `item/*.png` (and legacy `items/*.png`) | Swords, pickaxes, shovels, axes, hoes, armor pieces, food, bone, ingots/gems, buckets, bow, arrow, flint & steel, door, bed, minecart. |
| **Mobs** | `entity/...` | Pig (`entity/pig/temperate_pig.png` or `pig.png`), Sheep (`entity/sheep/sheep.png` + `sheep_wool.png` / `sheep_fur.png` stitched into `64×64`), Cow (`entity/cow/temperate_cow.png` or `cow.png`), Chicken (`entity/chicken/temperate_chicken.png` or `chicken.png`), Dog (`entity/wolf/wolf.png`), Settler (`entity/villager/villager.png`), Sentinel (`entity/iron_golem/iron_golem.png`), Zombie (`entity/zombie/zombie.png`), Skeleton (`entity/skeleton/skeleton.png`), Spider (`entity/spider/spider.png`), Boomer (`entity/creeper/creeper.png` compatibility slot), Ember Pigman (`entity/piglin/zombified_piglin.png` or `zombie_pigman.png`). |
| **Player** | `entity/player/wide/steve.png` (or `entity/steve.png`) | Overrides the default skin in slot 0. |
| **HUD** | `gui/sprites/hud/...` | Hearts (`heart/container.png`, `full.png`, `half.png`), hunger (`food_*.png`), armor (`armor_*.png`), and underwater air bubbles (`air.png`, `air_bursting.png`). |

---

## 3. Classic Single-Sheet Texture Packs (Beta / 1.0–1.4.7 / LCE)

If you have a classic single-sheet pack, drop the `.png` files directly into `/Blockgame/textures/`:

- `/Blockgame/textures/terrain.png` (`256×256` — grayscale grass/leaves are auto-detected and tinted green)
- `/Blockgame/textures/items.png` (`256×256`)
- `/Blockgame/textures/hud_icons.png` (`128×32`)
- `/Blockgame/textures/char.png` (`64×64` or `64×32`)
- `/Blockgame/textures/pig.png` (`64×32`), `sheep.png` (`64×64`), `cow.png` (`64×32`), `chicken.png` (`64×32`), `dog.png` (`64×32`), `settler.png` (`64×32`), `sentinel.png` (`64×32`), `zombie.png` (`64×32`), `skeleton.png` (`64×32`), `spider.png` (`64×32`), `boomer.png` (`64×32`), `pigzombie.png` (`64×32`)

---

## 4. How to Add Custom Player Skins

1. Drop any Minecraft player skin **`.png`** (`64×64` or classic `64×32`) into:
   ```text
   /Blockgame/skins/
   ```
   Example: `/Blockgame/skins/MySkin.png`
2. Launch the game and go to **Main Menu → Skins**.
3. Up to **8 custom SD skins** appear automatically alongside the 4 built-in skins with full-body preview, face icon, and 3D first-person hand support.

---

## 5. Custom Music & Sound Effects (Optional)

- **Music (`/Blockgame/music/`):** override any built-in track with a `MUS2` file (22,050 Hz, 16-bit mono PCM):
  - Main Menu: `menu1.mus`, `menu2.mus`
  - Overworld: `calm1.mus`, `calm2.mus`, `calm3.mus`, `calm4.mus`
  - Caves & Ember Realm: `calm4.mus`
- **Sound Effects (`/Blockgame/sfx/`):** place a custom `sfx.pak` to override built-in SFX.

---

## 6. FAQ

- **Will HD `32×32` or `64×64` packs (like Faithful) work?**
  Yes! The built-in `PngLoader` automatically downscales each tile to `16×16` during boot. Oversized files above `512×512` (or `384 KB` per PNG) are safely skipped to stay within the 4 MB DS RAM limit.
- **How do I disable a pack and return to the default CC0 textures?**
  Remove or move the pack folder out of `/Blockgame/textures/`.
- **Does the game modify my original resource pack files?**
  No — files in `/Blockgame/textures/` and `/Blockgame/skins/` are opened strictly read-only.
