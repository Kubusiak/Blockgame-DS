#ifndef VIDEO_VRAMLAYOUT_H
#define VIDEO_VRAMLAYOUT_H

#include <nds.h>

// Authoritative Nintendo DS VRAM Bank Allocation (656 KB total):
//   Bank A (128 KB) -> 3D Textures (terrain & item atlas)
//   Bank D (128 KB) -> 3D Textures (entities / future mobs & armor)
//   Bank F ( 16 KB) -> 3D Texture Palettes (slot 0)
//   Bank G ( 16 KB) -> 3D Texture Palettes (slot 1)
//   Bank B (128 KB) -> Top-screen transparent 16-bit BG3 HUD / LCE Prompts / F3 overlay
//   Bank C (128 KB) -> Bottom-screen 16-bit 2D UI framebuffer (New 3DS / LCE)
//   Bank I ( 16 KB) -> Bottom-screen 60 FPS hardware OAM sprites (selector, 360 deg map arrow, badges)
//   Bank E ( 64 KB) -> Top-screen 60 FPS hardware OAM sprites (BlockCraftDS Achievement Get! toasts)
//   Bank H ( 32 KB) -> Reserved (future Sub BG ext / secondary layer)
namespace VramLayout {
    inline void initAll() {
        vramSetBankA(VRAM_A_TEXTURE);
        vramSetBankD(VRAM_D_TEXTURE);
        vramSetBankF(VRAM_F_TEX_PALETTE);
        vramSetBankG(VRAM_G_TEX_PALETTE);
        vramSetBankB(VRAM_B_MAIN_BG_0x06000000);
        vramSetBankC(VRAM_C_SUB_BG);
        vramSetBankE(VRAM_E_MAIN_SPRITE);
        vramSetBankI(VRAM_I_SUB_SPRITE);
    }
}

#endif
