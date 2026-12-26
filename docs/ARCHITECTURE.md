# Architecture — BlockCraftDS (4 MB Nintendo DS Engine)

## Hardware Target
- **CPU:** ARM946E-S @ 67 MHz (**no FPU** — Q12 fixed-point in hot loops; Thumb `-mthumb` + `-O2`)
- **Main RAM:** **4 MB** (`3,584 KB` ARM9 EWRAM `0x02000000–0x02380000`, `512 KB` ARM7/IPC/BIOS)
- **3D GPU:** Nintendo DS hardware 3D (`2,048` polygons / `6,144` vertices per frame, 15-bit depth, hardware linear fog)
- **Screens:** Dual `256 × 192` (Top = 3D + transparent BG3 HUD; Bottom = 16-bit 2D UI + Bank I hardware OAM)

## VRAM Bank Map
| Bank | Size | Mapping | Usage |
|---|---:|---|---|
| **A** | 128 KB | `VRAM_A_TEXTURE` | 3D block & item texture atlases (`256×256` `GL_RGB256`, 64 KB each) |
| **D** | 128 KB | `VRAM_D_TEXTURE` | Player skin (`64×64`) & 12 mob textures + repeating water/sand tiles |
| **F + G** | 32 KB | `VRAM_F/G_TEX_PALETTE` | 3D texture palettes |
| **B** | 128 KB | `VRAM_B_MAIN_BG_0x06000000` | Top-screen transparent 16-bit BG3 overlay (HUD, Field Guide, Death Screen, Debug) |
| **C** | 128 KB | `VRAM_C_SUB_BG` | Bottom-screen 16-bit 2D UI framebuffer (`256×192`, zero-flicker VBlank DMA) |
| **E** | 64 KB | `VRAM_E_MAIN_SPRITE` | Top-screen hardware OAM (Achievement toasts & low-battery indicator) |
| **I** | 16 KB | `VRAM_I_SUB_SPRITE` | Bottom-screen 60 FPS hardware OAM (hotbar selection frame, 360° map arrow) |

## Block & Chunk Memory Model
- **Block IDs (`uint8_t`, 0..255) + Lazy 4-bit Metadata (`uint8_t` nibble):**
  - Metadata is allocated lazily only for chunks containing rotated/stateful blocks, saving RAM across empty/flat chunks.
- **Chunk Dimensions (`8 × 128 × 8`):**
  - Fixed O(1) chunk grid (`9×9` up to Far 32-block render distance), zero heap fragmentation.
  - Hardware GPU display lists built incrementally per `8`-block vertical section within a strict per-frame millisecond budget, paired with greedy-meshed water & seabed passes.
- **Persistence (`/Blockgame/worlds/w<N>/`):**
  - Unlimited world slots via dynamic directory scan (`level.dat`, RLE-compressed `.chk` chunks, `be.dat` chests/furnaces, and dimension-aware `pets.dat` for tamed companions).
- **Audio Engine:**
  - Lossless 22,050 Hz 16-bit PCM (`MUS2`) streaming music ring buffer fed on VBlank alongside non-blocking 8-bit ARM7 hardware SFX channels (`sfx.pak`).
