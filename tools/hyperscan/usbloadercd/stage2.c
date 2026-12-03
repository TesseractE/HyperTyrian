#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "hyperscan/fatfs/ff.h"
#include "hyperscan/fatfs/diskio.h"

typedef volatile uint32_t vu32;

/* Target application load/entry addresses (HyperScan standard HYPER.EXE) */
#define APP_LOAD_ADDR   0xA00901FCu
#define APP_ENTRY_ADDR  0xA0091000u
#define APP_MAX_BYTES   (0xA0BF0000u - APP_LOAD_ADDR)

/* Framebuffers in high SDRAM (above Stage 2 stack, out of app's way) */
#define FB_W            320
#define FB_H            240
#define FB0_ADDR        0xA0EB0000u
#define FB1_ADDR        0xA0ED5800u
#define FB2_ADDR        0xA0EFB000u

/* SPG290 registers */
#define P_PPU_CONTROL      (*(vu32 *)0x88010000u)
#define P_PPU_IRQ_CTRL     (*(vu32 *)0x88010080u)
#define P_PPU_IRQ_ACK      (*(vu32 *)0x88010084u)
#define P_PPU_FB1          (*(vu32 *)0x880100C4u)
#define P_PPU_FB2          (*(vu32 *)0x880100C8u)
#define P_PPU_FB3          (*(vu32 *)0x880100CCu)
#define P_TV_MODE_CTRL     (*(vu32 *)0x88030000u)
#define P_TV_FADE_SETUP    (*(vu32 *)0x8803000Cu)
#define P_TV_INT_CTRL      (*(vu32 *)0x88030040u)
#define P_TV_VIDEODAC_CTRL (*(vu32 *)0x88030050u)
#define P_TV_BUFFER_SA1    (*(vu32 *)0x88070000u)
#define P_TV_BUFFER_SA2    (*(vu32 *)0x88070004u)
#define P_TV_BUFFER_SA3    (*(vu32 *)0x88070008u)
#define P_MIU_PPU_SA1      (*(vu32 *)0x88070044u)
#define P_MIU_PPU_SA2      (*(vu32 *)0x88070048u)
#define P_MIU_PPU_SA3      (*(vu32 *)0x88070064u)
#define P_PTR_SETTING      (*(vu32 *)0x88090004u)
#define P_TV_BUFFER_SEL    (*(vu32 *)0x88090020u)
#define P_P2T_SETTING      (*(vu32 *)0x8809003Cu)
#define P_HW4_SETTING      (*(vu32 *)0x88090058u)
#define P_INT_MASK_CTRL1   (*(vu32 *)0x880A0020u)
#define P_TV_CLK_CONF      (*(vu32 *)0x88210030u)
#define P_I2C_CLK_CONF     (*(vu32 *)0x88210094u)
#define P_CLK_PLLAU_CONF   (*(vu32 *)0x882100BCu)

/* I2C controller registers (real BIOS uses slave 0xA8, rate 0x258) */
#define P_I2C_MODE_CTRL    (*(vu32 *)0x88130020u)
#define P_I2C_INT_STATUS   (*(vu32 *)0x88130024u)
#define P_I2C_RATE_SETUP   (*(vu32 *)0x88130028u)
#define P_I2C_SLAVE_ADDR   (*(vu32 *)0x8813002Cu)
#define P_I2C_DATA_ADDR    (*(vu32 *)0x88130030u)
#define P_I2C_RX_DATA      (*(vu32 *)0x88130038u)
#define P_DEV_IFACE_SEL    (*(vu32 *)0x88200000u)
#define P_I2C_IFACE_SEL    (*(vu32 *)0x88200004u)
#define P_TFT_GPIO_DATA    (*(vu32 *)0x88200014u)
#define P_TFT_GPIO_OUTEN   (*(vu32 *)0x88200018u)
#define P_TFT_GPIO_PULLUP  (*(vu32 *)0x8820001Cu)
#define P_TFT_GPIO_PULLDN  (*(vu32 *)0x88200020u)

#define UART_DATA          (*(vu32 *)0x88150000u)
#define UART_STATUS        (*(vu32 *)0x88150010u)

#define CR_SETTLE          "nop\n\tnop\n\tnop\n\tnop\n\tnop"

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
	return (uint16_t)(((uint16_t)(r & 0xF8u) << 8) |
	                  ((uint16_t)(g & 0xFCu) << 3) |
	                  ((uint16_t)(b >> 3)));
}

static void cache_sync_all(void)
{
	__asm__ __volatile__(
		"cache 0x1A, [r0, 0]\n\t" CR_SETTLE "\n\t"
		"cache 0x1F, [r0, 0]\n\t" CR_SETTLE "\n\t"
		"cache 0x1A, [r0, 0]\n\t" CR_SETTLE "\n\t"
		"cache 0x10, [r0, 0]\n\t" CR_SETTLE "\n\t"
		"cache 0x1A, [r0, 0]\n\t" CR_SETTLE
		: : : "memory"
	);
}

static void irq_enable(void)
{
	unsigned int psr;
	__asm__ __volatile__("mfcr %0, cr0" : "=r"(psr));
	psr |= 1u;
	__asm__ __volatile__("mtcr %0, cr0\n\t" CR_SETTLE : : "r"(psr));
}

static void uputc(char c)
{
	unsigned int spins = 50000u;
	while ((UART_STATUS & 0x20u) && --spins) { }
	UART_DATA = (unsigned char)c;
}

static void uputs(const char *s)
{
	while (*s)
	{
		if (*s == '\n') uputc('\r');
		uputc(*s++);
	}
}

/* =========================================================================
 * 5x7 ASCII Font & 320x240 Double-Buffered UI
 * ========================================================================= */
static const uint8_t s_font5x7[96][5] = {
	{0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
	{0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
	{0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x14,0x08,0x3E,0x08,0x14},{0x08,0x08,0x3E,0x08,0x08},
	{0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
	{0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
	{0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
	{0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
	{0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},
	{0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
	{0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x49,0x49,0x7A},
	{0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
	{0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
	{0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
	{0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},
	{0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},{0x00,0x7F,0x41,0x41,0x00},
	{0x02,0x04,0x08,0x10,0x20},{0x00,0x41,0x41,0x7F,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40},
	{0x00,0x01,0x02,0x04,0x00},{0x20,0x54,0x54,0x54,0x78},{0x7F,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x20},
	{0x38,0x44,0x44,0x48,0x7F},{0x38,0x54,0x54,0x54,0x18},{0x08,0x7E,0x09,0x01,0x02},{0x0C,0x52,0x52,0x52,0x3E},
	{0x7F,0x08,0x04,0x04,0x78},{0x00,0x44,0x7D,0x40,0x00},{0x20,0x40,0x44,0x3D,0x00},{0x7F,0x10,0x28,0x44,0x00},
	{0x00,0x41,0x7F,0x40,0x00},{0x7C,0x04,0x18,0x04,0x78},{0x7C,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
	{0x7C,0x14,0x14,0x14,0x08},{0x08,0x14,0x14,0x18,0x7C},{0x7C,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},
	{0x04,0x3F,0x44,0x40,0x20},{0x3C,0x40,0x40,0x20,0x7C},{0x1C,0x20,0x40,0x20,0x1C},{0x3C,0x40,0x30,0x40,0x3C},
	{0x44,0x28,0x10,0x28,0x44},{0x0C,0x50,0x50,0x50,0x3C},{0x44,0x64,0x54,0x4C,0x44},{0x00,0x08,0x36,0x41,0x00},
	{0x00,0x00,0x7F,0x00,0x00},{0x00,0x41,0x36,0x08,0x00},{0x10,0x08,0x08,0x10,0x08},{0x00,0x00,0x00,0x00,0x00},
};

static uint16_t *const s_fbs[3] = { (uint16_t *)FB0_ADDR, (uint16_t *)FB1_ADDR, (uint16_t *)FB2_ADDR };
static uint32_t s_back = 1;

static void video_init(void)
{
	/* Mask PPU VBlank (src 10), TV VBlank (src 8), and I2C (src 24) */
	P_INT_MASK_CTRL1 |= (1u << 10) | (1u << 8) | (1u << 24);

	P_PPU_IRQ_CTRL  = 0;
	P_PPU_IRQ_ACK   = 0x07u;
	P_TV_INT_CTRL   = 0;
	P_PPU_CONTROL   = 0;
	P_PTR_SETTING   = 0;
	P_P2T_SETTING   = 0;
	P_HW4_SETTING   = 0;
	P_TV_FADE_SETUP = 0;

	P_PPU_FB1     = FB0_ADDR;
	P_PPU_FB2     = FB1_ADDR;
	P_PPU_FB3     = FB2_ADDR;
	P_MIU_PPU_SA1 = FB0_ADDR;
	P_MIU_PPU_SA2 = FB1_ADDR;
	P_MIU_PPU_SA3 = FB2_ADDR;
	for (volatile unsigned int w = 0; w < 50000u; w++) { }

	P_TV_CLK_CONF      = 3u;
	P_TV_VIDEODAC_CTRL = 0;
	P_TV_MODE_CTRL     = 0x1101u; /* 320x240 QVGA RGB565 NTSC */
	P_TV_BUFFER_SA1    = FB0_ADDR;
	P_TV_BUFFER_SA2    = FB1_ADDR;
	P_TV_BUFFER_SA3    = FB2_ADDR;

	memset(s_fbs[0], 0, FB_W * FB_H * 2);
	memset(s_fbs[1], 0, FB_W * FB_H * 2);
	memset(s_fbs[2], 0, FB_W * FB_H * 2);

	s_back = 1;
	P_TV_BUFFER_SEL = 0;
	P_TV_FADE_SETUP = 0;
}

static void fb_clear(uint16_t col)
{
	uint16_t *fb = s_fbs[s_back];
	for (int i = 0; i < FB_W * FB_H; i++)
		fb[i] = col;
}

static void fb_rect(int x, int y, int w, int h, uint16_t col)
{
	uint16_t *fb = s_fbs[s_back];
	for (int yy = y; yy < y + h; yy++)
	{
		if (yy < 0 || yy >= FB_H) continue;
		for (int xx = x; xx < x + w; xx++)
		{
			if (xx < 0 || xx >= FB_W) continue;
			fb[yy * FB_W + xx] = col;
		}
	}
}

static void fb_box(int x, int y, int w, int h, uint16_t border, uint16_t fill)
{
	fb_rect(x, y, w, h, border);
	fb_rect(x + 1, y + 1, w - 2, h - 2, fill);
}

static void fb_text(int x, int y, const char *s, uint16_t fg, uint16_t bg)
{
	uint16_t *fb = s_fbs[s_back];
	while (*s && x <= FB_W - 6)
	{
		unsigned char ch = (unsigned char)*s++;
		if (ch < 32 || ch > 127) ch = '?';
		const uint8_t *g = s_font5x7[ch - 32];
		for (int r = 0; r < 7; r++)
		{
			int py = y + r;
			if (py < 0 || py >= FB_H) continue;
			uint16_t *d = fb + py * FB_W + x;
			uint8_t m = (uint8_t)(1u << r);
			d[0] = (g[0] & m) ? fg : bg;
			d[1] = (g[1] & m) ? fg : bg;
			d[2] = (g[2] & m) ? fg : bg;
			d[3] = (g[3] & m) ? fg : bg;
			d[4] = (g[4] & m) ? fg : bg;
			d[5] = bg;
		}
		x += 6;
	}
}

static void fb_center(int y, const char *s, uint16_t fg, uint16_t bg)
{
	int len = (int)strlen(s);
	int x = (FB_W - len * 6) / 2;
	if (x < 4) x = 4;
	fb_text(x, y, s, fg, bg);
}

static void fb_present(void)
{
	P_TV_BUFFER_SEL = s_back;
	s_back ^= 1u;
}

/* =========================================================================
 * Real-Hardware BIOS USB Host FatFs Disk I/O (with IRQs enabled!)
 * ========================================================================= */
static int bios_usbh_init(void)
{
	int r = ((int (*)(void))0xA000092Cu)();
	__asm__ volatile("la r28, _gp");
	return r;
}
static int bios_usbh_luninit(int lun)
{
	int r = ((int (*)(int))0xA0000938u)(lun);
	__asm__ volatile("la r28, _gp");
	return r;
}
static int bios_usbh_readsector(uint32_t blk, uint32_t cnt, uint8_t *buf, int lun)
{
	int r = ((int (*)(uint32_t, uint32_t, uint8_t *, int))0xA0000950u)(blk, cnt, buf, lun);
	__asm__ volatile("la r28, _gp");
	return r;
}
static int bios_usbh_writesector(uint32_t blk, uint32_t cnt, uint8_t *buf, int lun)
{
	int r = ((int (*)(uint32_t, uint32_t, uint8_t *, int))0xA000095Cu)(blk, cnt, buf, lun);
	__asm__ volatile("la r28, _gp");
	return r;
}

static bool s_usb_ok = false;

DSTATUS disk_status(BYTE pdrv) { (void)pdrv; return s_usb_ok ? 0 : STA_NOINIT; }

DSTATUS disk_initialize(BYTE pdrv)
{
	(void)pdrv;
	P_CLK_PLLAU_CONF |= 0x00000004u;
	P_INT_MASK_CTRL1 &= ~0x00040000u; /* Unmask USB IRQ */

	for (int attempt = 0; attempt < 2; attempt++)
	{
		if (bios_usbh_init() == 0 && bios_usbh_luninit(0) == 0)
		{
			s_usb_ok = true;
			return 0;
		}
	}
	s_usb_ok = false;
	return STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
	(void)pdrv;
	if (!s_usb_ok) return RES_NOTRDY;
	return (bios_usbh_readsector((uint32_t)sector, (uint32_t)count, buff, 0) == 0) ? RES_OK : RES_ERROR;
}

DRESULT disk_write(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
	(void)pdrv;
	if (!s_usb_ok) return RES_NOTRDY;
	return (bios_usbh_writesector((uint32_t)sector, (uint32_t)count, buff, 0) == 0) ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) { (void)pdrv; (void)cmd; (void)buff; return RES_OK; }

/* =========================================================================
 * Real-Hardware BIOS-Exact I2C Controller Driver (0xA8 + byte-4 checksum)
 * ========================================================================= */
#define BTN_START  0x0002u
#define BTN_LT     0x0020u
#define BTN_RT     0x0040u
#define BTN_YELLOW 0x2000u
#define BTN_RED    0x4000u
#define BTN_GREEN  0x8000u

static bool s_clear_dev_sel = false;
static uint8_t s_bad_streak = 0;

static void pad_init(void)
{
	P_I2C_CLK_CONF   = 3u;
	P_I2C_IFACE_SEL |= 1u;
	P_I2C_RATE_SETUP = 0x258u;
	P_I2C_SLAVE_ADDR = 0xA8u;
	P_I2C_INT_STATUS = 1u;
	P_TFT_GPIO_OUTEN  = 0x000FFFFFu;
	P_TFT_GPIO_PULLUP = 0x000FFFFFu;
	P_TFT_GPIO_PULLDN = 0u;
	P_TFT_GPIO_DATA   = 0u;
}

static int i2c_read_byte(unsigned int reg, uint8_t *out)
{
	unsigned int spins = 300000u;
	P_I2C_INT_STATUS = 1u;
	P_I2C_DATA_ADDR  = reg;
	P_I2C_MODE_CTRL  = 0x41u;
	while ((P_I2C_INT_STATUS & 1u) == 0u)
	{
		if (--spins == 0u)
		{
			P_I2C_INT_STATUS = 1u;
			return -1;
		}
	}
	P_I2C_INT_STATUS = 1u;
	*out = (uint8_t)(P_I2C_RX_DATA & 0xFFu);
	return 0;
}

static bool pad_read_once(uint8_t raw[5])
{
	uint32_t saved_dev = 0;
	if (s_clear_dev_sel)
	{
		saved_dev = P_DEV_IFACE_SEL;
		P_DEV_IFACE_SEL = saved_dev & 0x01000000u;
	}
	P_I2C_SLAVE_ADDR  = 0xA8u;
	P_TFT_GPIO_PULLUP = 0x000FFFFFu;
	P_TFT_GPIO_PULLDN = 0u;
	P_TFT_GPIO_OUTEN  = 0x000FFFFFu;
	P_TFT_GPIO_DATA  |= 1u;
	for (volatile unsigned int d = 0; d < 80u; d++) { }

	bool ok = true;
	for (unsigned int i = 0; i < 5u; i++)
	{
		if (i2c_read_byte(i, &raw[i]) < 0)
		{
			ok = false;
			break;
		}
	}

	P_TFT_GPIO_DATA &= ~1u;
	if (s_clear_dev_sel)
		P_DEV_IFACE_SEL = saved_dev;

	if (!ok) return false;
	if (raw[0] == 0xFF && raw[1] == 0xFF && raw[2] == 0xFF && raw[3] == 0xFF) return false;
	if (raw[0] == 0x00 && raw[1] == 0x00 && raw[2] == 0x00 && raw[3] == 0x00 && raw[4] == 0x00) return false;
	uint32_t sum = ((uint32_t)raw[0] + raw[1] + raw[2] + raw[3]) * 4u;
	return (raw[4] & 0xFCu) == (sum & 0xFCu);
}

static bool pad_poll(uint16_t *btns, int *dy)
{
	uint8_t raw[5];
	bool ok = pad_read_once(raw);
	if (!ok)
	{
		if (++s_bad_streak >= 3u)
		{
			s_clear_dev_sel = !s_clear_dev_sel;
			s_bad_streak = 0;
			ok = pad_read_once(raw);
		}
	}
	if (!ok)
	{
		*btns = 0;
		*dy = 0;
		return false;
	}
	s_bad_streak = 0;
	*btns = (uint16_t)raw[0] | ((uint16_t)raw[1] << 8);
	int y = 0x7F - (int)raw[2];
	*dy = (y < -40) ? -1 : ((y > 40) ? 1 : 0);
	return true;
}

/* =========================================================================
 * App Discovery, UI, and Loader
 * ========================================================================= */
#define MAX_APPS 16

typedef struct
{
	char label[24];
	char path[48];
} app_entry_t;

static FATFS s_fs;
static app_entry_t s_apps[MAX_APPS];
static int s_app_count = 0;

static void draw_header(const char *subtitle)
{
	uint16_t bg = rgb565(8, 14, 28);
	fb_clear(bg);
	fb_box(14, 18, FB_W - 28, FB_H - 36, rgb565(80, 140, 210), rgb565(12, 20, 38));
	fb_center(26, "HYPERSCAN USB LOADER CD", rgb565(255, 220, 90), rgb565(12, 20, 38));
	if (subtitle)
		fb_center(38, subtitle, rgb565(150, 190, 235), rgb565(12, 20, 38));
	fb_rect(22, 50, FB_W - 44, 1, rgb565(60, 100, 160));
}

static void draw_loading_bar(const char *label, uint32_t done, uint32_t total)
{
	draw_header("LOADING EXECUTABLE FROM USB...");
	uint16_t panel = rgb565(12, 20, 38);
	fb_center(86, label, rgb565(255, 240, 160), panel);

	int pct = (total > 0) ? (int)((done * 100u) / total) : 0;
	if (pct > 100) pct = 100;

	const int bx = 60, by = 112, bw = 200, bh = 16;
	fb_box(bx, by, bw, bh, rgb565(120, 175, 230), rgb565(16, 26, 46));
	int fw = ((bw - 4) * pct) / 100;
	if (fw > 0)
	{
		fb_rect(bx + 2, by + 2, fw, 5, rgb565(90, 225, 255));
		fb_rect(bx + 2, by + 7, fw, bh - 9, rgb565(40, 145, 220));
	}
	fb_present();
}

static int scan_usb_apps(void)
{
	s_app_count = 0;
	s_usb_ok = false;

	if (f_mount(&s_fs, "0:", 1) != FR_OK)
		return -1;

	/* 1. Scan /APPS/<dir>/HYPER.EXE */
	DIR dir;
	FILINFO fno;
	if (f_opendir(&dir, "/APPS") == FR_OK)
	{
		for (;;)
		{
			if (f_readdir(&dir, &fno) != FR_OK || fno.fname[0] == '\0')
				break;
			if ((fno.fattrib & AM_DIR) && s_app_count < MAX_APPS)
			{
				char full[48];
				strcpy(full, "/APPS/");
				strncat(full, fno.fname, 16);
				strcat(full, "/HYPER.EXE");
				FIL testf;
				if (f_open(&testf, full, FA_READ) == FR_OK)
				{
					f_close(&testf);
					strncpy(s_apps[s_app_count].label, fno.fname, 23);
					s_apps[s_app_count].label[23] = '\0';
					strcpy(s_apps[s_app_count].path, full);
					s_app_count++;
				}
			}
		}
		f_closedir(&dir);
	}

	/* 2. Also check /HYPER.EXE on USB root */
	if (s_app_count < MAX_APPS)
	{
		FIL testf;
		if (f_open(&testf, "/HYPER.EXE", FA_READ) == FR_OK)
		{
			f_close(&testf);
			strcpy(s_apps[s_app_count].label, "ROOT:/HYPER.EXE");
			strcpy(s_apps[s_app_count].path, "/HYPER.EXE");
			s_app_count++;
		}
	}

	return s_app_count;
}

static void launch_app(const app_entry_t *app)
{
	FIL fil;
	if (f_open(&fil, app->path, FA_READ) != FR_OK)
	{
		draw_header("ERROR OPENING EXECUTABLE!");
		fb_center(110, app->path, rgb565(255, 100, 100), rgb565(12, 20, 38));
		fb_present();
		for (volatile unsigned int d = 0; d < 8000000u; d++) { }
		return;
	}

	uint32_t sz = (uint32_t)f_size(&fil);
	if (sz == 0 || sz > APP_MAX_BYTES)
	{
		f_close(&fil);
		draw_header("INVALID EXECUTABLE SIZE!");
		fb_present();
		for (volatile unsigned int d = 0; d < 8000000u; d++) { }
		return;
	}

	uputs("[USBLDR] Loading "); uputs(app->path); uputs("\n");

	uint8_t *dst = (uint8_t *)APP_LOAD_ADDR;
	uint32_t done = 0;
	draw_loading_bar(app->label, 0, sz);

	while (done < sz)
	{
		uint32_t chunk = sz - done;
		if (chunk > 32768u) chunk = 32768u;
		UINT br = 0;
		if (f_read(&fil, dst + done, (UINT)chunk, &br) != FR_OK || br == 0)
		{
			f_close(&fil);
			draw_header("USB READ ERROR!");
			fb_present();
			for (volatile unsigned int d = 0; d < 8000000u; d++) { }
			return;
		}
		done += (uint32_t)br;
		draw_loading_bar(app->label, done, sz);
	}

	f_close(&fil);
	f_mount(NULL, "0:", 0);

	uputs("[USBLDR] Jumping to 0xA0091000...\n");
	cache_sync_all();

	void (*entry)(void) = (void (*)(void))APP_ENTRY_ADDR;
	entry();
	for (;;) { }
}

static void draw_menu(int sel)
{
	draw_header("SELECT APP ON USB DRIVE");
	uint16_t panel = rgb565(12, 20, 38);

	if (s_app_count == 0)
	{
		fb_center(94, "NO APPS FOUND ON USB DRIVE!", rgb565(255, 120, 100), panel);
		fb_center(114, "PUT HYPER.EXE IN /APPS/HYPRTYR/", rgb565(200, 215, 235), panel);
		fb_center(130, "OR ON THE USB ROOT DIRECTORY", rgb565(200, 215, 235), panel);
		fb_center(156, "PRESS YELLOW TO RESCAN USB", rgb565(255, 225, 110), panel);
	}
	else
	{
		int visible = (s_app_count < 9) ? s_app_count : 9;
		for (int i = 0; i < visible; i++)
		{
			int y = 62 + i * 14;
			bool cur = (i == sel);
			uint16_t rowbg = cur ? rgb565(35, 75, 130) : panel;
			uint16_t rowfg = cur ? rgb565(140, 255, 150) : rgb565(220, 230, 245);
			fb_rect(28, y - 2, FB_W - 56, 12, rowbg);
			fb_text(34, y, cur ? ">" : " ", rgb565(255, 230, 90), rowbg);
			fb_text(46, y, s_apps[i].label, rowfg, rowbg);
		}
	}

	fb_rect(22, 192, FB_W - 44, 1, rgb565(60, 100, 160));
	fb_center(200, "UP/DN: SELECT  GREEN/START: RUN  YELLOW: RESCAN", rgb565(160, 200, 240), panel);
	fb_present();
}

int main(void)
{
	/* Disable watchdog & ensure BIOS USB/Timer IRQs are enabled */
	*(vu32 *)0x88170008u = 0xA0000005u;
	*(vu32 *)0x88170000u &= ~0x80000000u;
	*(vu32 *)0x88170008u = 0xA0000005u;

	irq_enable();
	video_init();
	pad_init();

	uputs("\n[USBLDR] HyperScan USBLoaderCD ready\n");

	int sel = 0;
	for (;;)
	{
		draw_header("MOUNTING FAT32 USB DRIVE...");
		fb_center(106, "WAITING FOR FAT32 USB DRIVE", rgb565(220, 235, 255), rgb565(12, 20, 38));
		fb_center(124, "(REQUIRES 5V Y-CABLE OR POWERED HUB)", rgb565(170, 195, 225), rgb565(12, 20, 38));
		fb_present();

		int n = scan_usb_apps();
		if (n >= 0)
			break;

		/* Retry every ~1s */
		for (volatile unsigned int w = 0; w < 4000000u; w++) { }
	}

	draw_menu(sel);

	uint16_t prev_btns = 0;
	int prev_dy = 0;

	for (;;)
	{
		uint16_t btns = 0;
		int dy = 0;
		if (pad_poll(&btns, &dy))
		{
			uint16_t pressed = (uint16_t)(btns & ~prev_btns);
			bool dirty = false;

			if (s_app_count > 0)
			{
				if ((dy > 0 && prev_dy <= 0) || (pressed & BTN_RT))
				{
					sel = (sel + 1) % s_app_count;
					dirty = true;
				}
				else if ((dy < 0 && prev_dy >= 0) || (pressed & BTN_LT))
				{
					sel = (sel + s_app_count - 1) % s_app_count;
					dirty = true;
				}
				if (pressed & (BTN_GREEN | BTN_START))
				{
					launch_app(&s_apps[sel]);
					dirty = true;
				}
			}

			if (pressed & BTN_YELLOW)
			{
				draw_header("RESCANNING USB DRIVE...");
				fb_present();
				scan_usb_apps();
				if (sel >= s_app_count) sel = 0;
				dirty = true;
			}

			prev_btns = btns;
			prev_dy = dy;

			if (dirty)
				draw_menu(sel);
		}

		for (volatile unsigned int w = 0; w < 80000u; w++) { }
	}
}
