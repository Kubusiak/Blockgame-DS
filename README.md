![BlockCraftDS Banner](docs/banner.png)

# BlockCraftDS

A from-scratch, native **C++17 voxel sandbox engine** built for the **standard Nintendo DS / DS Lite (4 MB Main RAM, ARM9 67 MHz without FPU, 656 KB VRAM)** using **BlocksDS 2.1.0**, featuring **100% CC0 Public Domain** built-in assets.

---

## Highlights
- **30 FPS / 20 TPS on 4 MB Nintendo DS hardware:** Far (`32`-block) render distance, linear DS hardware horizon fog, greedy-meshed seabed & underwater rendering, high-altitude drifting clouds, real in-game 360° Day/Night menu panoramas, and sculpted **Ember Realm** volcanic caverns.
- **Unlimited Saved Worlds & Persistent Companions:** Unlimited world saves on SD card (`/Blockgame/worlds/w0, w1, ...`) with scrollable world picker, plus dimension-aware persistence for tamed animals (`pets.dat`), chests, and furnaces.
- **Procedural Structures & Seed-Based Worlds:** Default & **seed-driven Superflat** worlds (`Classic 128×128`, `Medium 256×256`, `Infinite`) featuring **Villages** (cottages, well, garden, lamp posts), **Watchtowers**, **Ancient Shrines**, and **Ruined Portals** — each with deterministic loot chests.
- **Living Mobs, Trading & Loyal Companions:**
  - **Passive & Companions:** Pigs, Sheep, Cows, Chickens, and **Tameable Dogs** (tame with a **Bone** or **Meat** — dogs wear a red collar, follow you, defend you from monsters, heal with meat, and toggle Sit/Follow on `[Use]`).
  - **Village Mobs:** **Settlers** (8 randomized professions & barter offers on `[Use]`) and **Stone Sentinels** (village guardians that hunt hostile monsters).
  - **Hostile Mobs:** Zombies, Skeletons (archers dropping **Bones**, Arrows & Bows), Spiders, Boomers (fuse & explosion), and Ember Walkers.
- **Survival Gameplay & Dual-Screen UI:**
  - Full tool/tier mining rules, 10-stage break cracks, durability, 3D dropped items, smelting Furnace, 7-tab Crafting Workbench, persistent Chests, XP bar, Crimson "You Died!" screen with death causes & Respawn, contextual **Field Guide** tip cards, and VRAM Bank E Achievement toasts.
  - Bottom-screen parchment minimap + anchored 9-slot OAM hotbar (VRAM Bank I) + touch Inventory & Pause menus.
- **Full SD Card Modding & Resource Pack Support (`/Blockgame/`):**
  - Drop unpacked **26.4 / 1.13–1.21 / 1.6–1.12 Resource Packs** (or classic `terrain.png`/`items.png` texture sheets) directly into `/Blockgame/textures/` — decoded natively on DS with **0 B permanent RAM overhead**!
  - Drop custom **`.png` player skins** (`64×64` or `64×32`) into `/Blockgame/skins/` and select them live in the **Skins** menu.
  - 👉 **Full step-by-step guide:** [docs/RESOURCE_PACKS.md](docs/RESOURCE_PACKS.md)

---

## Controls
Configure **Controls** anytime in **Options → Controls** (from Title or Pause Menu), including **Sensitivity (Low/Medium/High)**, **Invert Y**, **Auto-Jump**, **3 Camera Presets**, and full **per-action Button Mapping** (17 remappable actions with automatic conflict swap & Unbind, saved to `/Blockgame/controls.dat`):
- **Stylus (Default):** D-Pad Move & Strafe (2× Up = Sprint), Touch Drag on Minimap (+ `X`/`Y`) to Look, `A` Jump / 2× `A` Fly, `B` Sneak.
- **ABXY (A):** D-Pad Move & Strafe, `X`/`B`/`Y`/`A` Look Up/Down/Left/Right, bottom-screen `JMP`/`SNK` touch buttons (+ Touch Drag Look).
- **ABXY (B):** D-Pad Up/Down Walk, D-Pad Left/Right Turn, `X`/`B` Look Up/Down, `A` Jump/Fly, `Y` Sneak (+ Touch Drag Look).
- **Default Shared Actions (all remappable):** Hold **R** to Mine / Attack Mob, **L** to Place / Use / Trade / Tame / Eat / Charge Bow, **START** Pause Menu, **SELECT** FPS/TPS/RAM Debug Overlay.

---

## Building from Source
`BlockCraftDS` is built with **[BlocksDS](https://blocksds.skylyrac.net/)** and the **[Wonderful Toolchain](https://wonderful.asie.pl/)** (works on Linux, macOS, and Windows via MSYS2 / WSL).

1. Install **Wonderful Toolchain** and the **BlocksDS** SDK (`wf-pacman -S blocksds-toolchain blocksds-docs`).
2. Clone this repository and open a Wonderful Toolchain shell:
   ```sh
   git clone https://github.com/Kubusiak/Blockgame-DS.git
   cd Blockgame-DS
   make -j$(nproc)
   make size
   ```
3. Run the resulting `.nds` ROM on a real **Nintendo DS / DS Lite / DSi / 3DS** (via flashcart or TWiLight Menu++) or in an emulator such as **melonDS** (DS 4 MB mode with DLDI SD folder sync enabled).

---

## Documentation & Credits
- **Resource Packs, Skins & SD Card Guide:** [docs/RESOURCE_PACKS.md](docs/RESOURCE_PACKS.md)
- **Engine Architecture:** [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- **CC0 Asset Credits & Licenses:** [CREDITS_CC0.md](CREDITS_CC0.md)
