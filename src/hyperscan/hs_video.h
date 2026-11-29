#ifndef HYPERSCAN_VIDEO_H
#define HYPERSCAN_VIDEO_H

#include <stdint.h>

#define HS_VIDEO_W 320
#define HS_VIDEO_H 240

/* Vertical offset where Tyrian's 320x200 frame is placed (rows 20..219). */
#define HS_GAME_Y_OFF 20

void hs_video_init(void);
void hs_video_clear(uint16_t rgb565);
void hs_video_set_palette_entry(uint8_t idx, uint8_t r, uint8_t g, uint8_t b);
void hs_video_blit_vga(const uint8_t *src_320x200);
void hs_video_present(void);
uint32_t hs_video_vblanks(void);
void hs_video_wait_vblank(void);

/* Bottom 20px hardware status/toast bar (rows 220..239), drawn directly in RGB565. */
void hs_video_toast(const char *msg, uint16_t color565, uint32_t duration_ms);
void hs_video_set_status(const char *msg, uint16_t color565);
void hs_video_draw_text(uint16_t *fb, int x, int y, const char *s, uint16_t fg, uint16_t bg);
void hs_boot_progress(int pct, const char *step, uint16_t step_color);
uint16_t *hs_video_backbuf(void);

static inline uint16_t hs_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
	return (uint16_t)(((uint16_t)(r & 0xF8u) << 8) |
	                  ((uint16_t)(g & 0xFCu) << 3) |
	                  ((uint16_t)(b >> 3)));
}

#endif /* HS_VIDEO_H */
