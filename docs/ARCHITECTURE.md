# Architecture — Minecraft: Legacy Console Edition DS (4 MB RAM)

## Hardware Target
- **CPU:** ARM946E-S @ 67 MHz (**no FPU** — Q12 fixed-point in hot loops; Thumb `-mthumb` + `-O2`/`-Os`)
- **Main RAM:** **4 MB** (`3,584 KB` ARM9 EWRAM `0x02000000–0x02380000`, `512 KB` ARM7/IPC/BIOS)
- **3D GPU:** Nintendo DS hardware 3D (~2,048 polygons / ~6,144 vertices per frame, 15-bit depth, hardware fog)
- **Screens:** Dual `256 × 192` (Top = 3D + transparent BG3 HUD; Bottom = 16-bit 2D UI + Bank I hardware OAM)

## VRAM Bank Map (All 9 Banks Accounted For)
| Bank | Size | Mapping | Usage |
|---|---:|---|---|
| **A** | 128 KB | `VRAM_A_TEXTURE` | 3D block/item atlas (`256×256` `GL_RGB256` = 64 KB) + sky/particles |
| **D** | 128 KB | `VRAM_D_TEXTURE` | Future entity/mob/armor textures |
| **F + G** | 32 KB | `VRAM_F/G_TEX_PALETTE` | 3D texture palettes |
| **B** | 128 KB | `VRAM_B_MAIN_BG_0x06000000` | Top-screen transparent 16-bit BG3 overlay (HUD, LCE prompts, F3) |
| **C** | 128 KB | `VRAM_C_SUB_BG` | Bottom-screen 16-bit 2D UI framebuffer (`256×192`, rows `192..255` scratch) |
| **I** | 16 KB | `VRAM_I_SUB_SPRITE` | Bottom-screen 60 FPS hardware OAM (hotbar frame, 360° map arrow, badges) |
| **E** | 64 KB | Reserved | Future top-screen hardware OAM HUD (`VRAM_E_MAIN_SPRITE`) or 8-bit overlay to free Bank B for +128 KB 3D textures |
| **H** | 32 KB | Reserved | Future bottom-screen secondary 2D layer / ext palettes |

## Block & Chunk Memory Model
- **Block IDs (`uint8_t`, 0..255) + 4-bit Metadata (`uint8_t` nibble):**
  - Variants (wool colors, wood types, slabs, dyes, orientations) are folded into **metadata from Day 1**, keeping >210 IDs free for TU3/TU4 and TU5+.
- **Chunk Dimensions (`8 × 128 × 8`):**
  - `blocks[8192]` (8 KB) + `meta[4096]` (4 KB) + `light[8192]` (8 KB) = **20 KB** per chunk.
  - Preallocated fixed chunk pool (`5×5` active window + spare = **28 chunks = 560 KB**), zero heap fragmentation.
  - Hardware GPU display lists built incrementally per chunk (`16`-block vertical sections) within a strict per-frame time budget.

## Roadmap
1. **Milestone 1 (Core Playable Engine + LCE/3DS UI):** Fixed-point 3D engine, chunks + GPU display lists, deterministic terrain + Classic LCE bounded world, player physics + Survival/Creative fly, LCE Title Screen, LCE Loading Tips, Top HUD + Button Prompts, New 3DS Bottom Screen (`Map / Inv / 7-tab Craft / Menu`) + Bank I OAM.
2. **Milestone 2 (Persistence + World Systems):** DLDI/FatFs world saves (`/mclceds/worlds/`), dynamic lighting (torches, day/night cycle), fluids (water/lava), caves & structures, furnaces & chests.
3. **Milestone 3 (TU3/TU4 Complete):** Nether dimension (8:1 portals), mobs (passive + hostile), redstone & pistons, sound/music streaming.
4. **Milestone 4 (TU5 Expansion):** Full Creative tabbed block menu, sprint, hunger bar, stackable food, bow charge, TU5 blocks (Stone Bricks, Glass Panes, Iron Bars, Fence Gates, Melons).
