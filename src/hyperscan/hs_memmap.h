#ifndef HS_MEMMAP_H
#define HS_MEMMAP_H

/*
 * 16 MB SDRAM layout (0xA0000000 - 0xA1000000, uncached KSEG1):
 *   0xA0000000 .. 0xA00901FC : BIOS + USB/ISO firmware callbacks (untouched)
 *   0xA00901FC .. 0xA0091000 : Exception vector table (.exception_vec)
 *   0xA0091000 .. _end       : HYPER.EXE .text, .rodata, .data, .bss
 *   _end       .. 0xA0EA0000 : Heap (_sbrk_r stops here)
 *   0xA0EA0000 .. 0xA0EB0000 : 64 KB debug trace & console ring buffer
 *   0xA0EB0000 .. 0xA0F20800 : 3 x 320x240x16bpp RGB565 framebuffers (450 KB)
 *   0xA0F20800 .. 0xA0FFFFF0 : Stack (~894 KB, grows downward from 0xA0FFFFF0)
 */

#define HS_RAM_BASE        0xA0000000u
#define HS_RAM_TOP         0xA1000000u

#define HS_HEAP_END        0xA0EA0000u
#define HS_TRACE_BASE      0xA0EA0000u
#define HS_CON_BASE        (HS_TRACE_BASE + 0x1000u)
#define HS_CON_SIZE        0x4000u

#define HS_FB_W            320u
#define HS_FB_H            240u
#define HS_FB_BYTES        (HS_FB_W * HS_FB_H * 2u) /* 153600 bytes */
#define HS_FB_STRIDE       0x30000u                  /* 192 KB (64 KB aligned) */
#define HS_FB_BASE         0xA0EC0000u
#define HS_FB0             (HS_FB_BASE)
#define HS_FB1             (HS_FB_BASE + HS_FB_STRIDE)
#define HS_FB2             (HS_FB_BASE + 2u * HS_FB_STRIDE)

#define HS_STACK_TOP       0xA0FFFFF0u

#endif /* HS_MEMMAP_H */
