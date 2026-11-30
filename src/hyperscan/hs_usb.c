#include "hs_usb.h"
#include "hs_irq.h"
#include "hs_audio.h"
#include "hs_cd.h"
#include "hs_input.h"
#include "hs_iso9660.h"
#include "hs_timer.h"

#include "hyperscan/fatfs/ff.h"
#include "hyperscan/fatfs/diskio.h"

#include <string.h>
#include <unistd.h>

typedef volatile unsigned int vu32;

#define P_CLK_PLLAU_CONF  (*(vu32 *)0x882100BCu)
#define P_INT_MASK_CTRL1  (*(vu32 *)0x880A0020u)
#define C_PLLU_CLK_EN     0x00000004u
#define C_INT_USB_DIS     0x00040000u

/* BIOS USB host callbacks (from score-sdk hyperscan.h).
 * Restore r28 (_gp) immediately after each BIOS call. */
static int bios_usbh_init(void)
{
	int ret = ((int (*)(void))0xA000092Cu)();
	__asm__ volatile("la r28, _gp");
	return ret;
}

static int bios_usbh_luninit(int lun)
{
	int ret = ((int (*)(int))0xA0000938u)(lun);
	__asm__ volatile("la r28, _gp");
	return ret;
}

static int bios_usbh_readsector(uint32_t block, uint32_t count, uint8_t *buf, int lun)
{
	int ret = ((int (*)(uint32_t, uint32_t, uint8_t *, int))0xA0000950u)(block, count, buf, lun);
	__asm__ volatile("la r28, _gp");
	return ret;
}

static int bios_usbh_writesector(uint32_t block, uint32_t count, uint8_t *buf, int lun)
{
	int ret = ((int (*)(uint32_t, uint32_t, uint8_t *, int))0xA000095Cu)(block, count, buf, lun);
	__asm__ volatile("la r28, _gp");
	return ret;
}

/* 16-byte-aligned bounce buffer (8 sectors = 4 KB, ~5 ms per USB xfer).
 * On real SPG290 silicon 0xA0xxxxxx is cached write-through: CPU reads after OHCI
 * DMA writes MUST invalidate D-cache lines covering s_usb_dma_buf, and CPU writes
 * before OHCI DMA reads MUST drain the BIU write buffer. */
#define USB_CHUNK_SECTORS  8u
#define USB_SECTOR_BYTES   512u
static uint8_t s_usb_dma_buf[USB_CHUNK_SECTORS * USB_SECTOR_BYTES] __attribute__((aligned(16)));

static bool s_usb_ready = false;
static FATFS s_fatfs;

/* FatFs diskio glue (replaces the blocking SDK diskio.c). */
static int usb_probe_hw(void)
{
	/* Guard against quickload without BIOS loaded in low SDRAM. */
	if (!hs_irq_has_bios() || *(const volatile uint32_t *)0xA000092Cu == 0u)
		return -1;

	/* Let any in-flight BIOS I2C gamepad scan finish before touching OHCI USB. */
	hs_input_wait_idle(30u);

	/* Enable USB PLL clock and unmask USB IRQ in SPG290.
	 * Keep CR0.IE enabled and BIOS vectors active so real USB host IRQs fire! */
	P_CLK_PLLAU_CONF |= C_PLLU_CLK_EN;
	P_INT_MASK_CTRL1 &= ~C_INT_USB_DIS;

	hs_iso_release_bios();
	hs_audio_irq_suspend();

	int rc = -1;
#ifdef HS_USB_ASSETS_TEST
	/* When launched from USBLoaderCD, BIOS OHCI + LUN 0 are ALREADY initialized.
	 * Re-calling bios_usbh_init() immediately can hang some flash drives at 20%!
	 * Probe sector 0 first; only perform a full OHCI reset if the live check fails. */
	hs_dcache_invalidate_range(s_usb_dma_buf, USB_SECTOR_BYTES);
	if (bios_usbh_readsector(0u, 1u, s_usb_dma_buf, 0) == 0)
	{
		hs_dcache_invalidate_range(s_usb_dma_buf, USB_SECTOR_BYTES);
		rc = 0;
	}
#endif
	if (rc != 0)
	{
		rc = bios_usbh_init();
		if (rc == 0)
			rc = bios_usbh_luninit(0);
	}

	hs_audio_irq_resume();
	return rc;
}

DSTATUS disk_status(BYTE pdrv)
{
	(void)pdrv;
	return s_usb_ready ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv)
{
	(void)pdrv;
	/* Bounded probe (3 attempts max with settle delay) — NEVER hang if no USB stick! */
	for (int attempt = 0; attempt < 3; attempt++)
	{
		if (usb_probe_hw() == 0)
		{
			s_usb_ready = true;
			return 0;
		}
		hs_timer_delay_ms(60u);
	}
	s_usb_ready = false;
	return STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
	(void)pdrv;
	if (!s_usb_ready)
		return RES_NOTRDY;

	/* Never let BIOS OHCI USB collide with an in-flight BIOS I2C gamepad scan! */
	hs_input_wait_idle(30u);
	hs_iso_release_bios();

	uint32_t cur = (uint32_t)sector;
	uint32_t rem = (uint32_t)count;
	uint8_t *dst = (uint8_t *)buff;

	while (rem > 0u)
	{
		uint32_t n = (rem > USB_CHUNK_SECTORS) ? USB_CHUNK_SECTORS : rem;
		uint32_t bytes = n * USB_SECTOR_BYTES;
		int rc = -1;

		for (int attempt = 0; attempt < 3; attempt++)
		{
			hs_dcache_invalidate_range(s_usb_dma_buf, bytes);
			hs_audio_irq_suspend();
			rc = bios_usbh_readsector(cur, n, s_usb_dma_buf, 0);
			hs_audio_irq_resume();
			hs_dcache_invalidate_range(s_usb_dma_buf, bytes);
			if (rc == 0)
				break;
			hs_timer_delay_ms(10u);
		}

		if (rc != 0)
			return RES_ERROR;

		memcpy(dst, s_usb_dma_buf, bytes);
		dst += bytes;
		cur += n;
		rem -= n;
	}

	return RES_OK;
}

DRESULT disk_write(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
	(void)pdrv;
	if (!s_usb_ready)
		return RES_NOTRDY;

	/* Never let BIOS OHCI USB collide with an in-flight BIOS I2C gamepad scan! */
	hs_input_wait_idle(30u);
	hs_iso_release_bios();

	uint32_t cur = (uint32_t)sector;
	uint32_t rem = (uint32_t)count;
	const uint8_t *src = (const uint8_t *)buff;

	while (rem > 0u)
	{
		uint32_t n = (rem > USB_CHUNK_SECTORS) ? USB_CHUNK_SECTORS : rem;
		uint32_t bytes = n * USB_SECTOR_BYTES;
		memcpy(s_usb_dma_buf, src, bytes);
		hs_cache_wb_drain();

		int rc = -1;
		for (int attempt = 0; attempt < 3; attempt++)
		{
			hs_audio_irq_suspend();
			rc = bios_usbh_writesector(cur, n, s_usb_dma_buf, 0);
			hs_audio_irq_resume();
			if (rc == 0)
				break;
			hs_timer_delay_ms(10u);
		}

		if (rc != 0)
			return RES_ERROR;

		src += bytes;
		cur += n;
		rem -= n;
	}

	return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
	(void)pdrv;
	(void)cmd;
	(void)buff;
	return RES_OK;
}

/* =========================================================================
 * Virtual Save Filesystem (RAM-backed + USB FAT32 persistence)
 *
 * Supports up to 4 small save/config files (max 16 KB each):
 *   TYRIAN.SAV    (~4.5 KB)
 *   OPENTYR.CFG   (~2 KB)
 *   HYPRRFID.DAT  (~1 KB)
 *   (spare slot)
 * ========================================================================= */
#define SAVE_MAX_FILES    4
#define SAVE_MAX_BYTES    16384u
#define SAVE_MAX_HANDLES  4

typedef struct
{
	char     name[16];     /* 8.3 uppercase FAT name */
	bool     exists;
	bool     dirty;
	bool     synced;
	uint32_t synced_size;
	uint32_t synced_hash;
	uint32_t size;
	uint8_t  data[SAVE_MAX_BYTES];
} save_slot_t;

typedef struct
{
	bool     used;
	int      slot;
	bool     for_write;
	uint32_t pos;
} save_handle_t;

static save_slot_t   s_slots[SAVE_MAX_FILES];
static save_handle_t s_handles[SAVE_MAX_HANDLES];
static bool s_usb_mounted = false;
static bool s_defer_flush = false;

static uint32_t hash_bytes(const uint8_t *buf, uint32_t len)
{
	uint32_t h = 2166136261u;
	for (uint32_t i = 0; i < len; i++)
	{
		h ^= buf[i];
		h *= 16777619u;
	}
	return h;
}

static char upc(char c)
{
	return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

/* Map OpenTyrian user filenames to clean 8.3 FAT names (FF_USE_LFN == 0). */
static void normalize_save_name(const char *path, char out[16])
{
	const char *base = path;
	for (const char *p = path; *p; p++)
	{
		if (*p == '/' || *p == '\\' || *p == ':')
			base = p + 1;
	}

	/* Map long OpenTyrian config filename to 8.3 */
	if (strcasecmp(base, "opentyrian.cfg") == 0)
	{
		strcpy(out, "OPENTYR.CFG");
		return;
	}
	if (strcasecmp(base, "tyrian.sav") == 0)
	{
		strcpy(out, "TYRIAN.SAV");
		return;
	}
	if (strcasecmp(base, "hyprrfid.dat") == 0)
	{
		strcpy(out, "HYPRRFID.DAT");
		return;
	}

	int n = 0;
	for (int i = 0; base[i] && n < 12; i++)
		out[n++] = upc(base[i]);
	out[n] = '\0';
}

static int find_or_alloc_slot(const char *fatname, bool create)
{
	for (int i = 0; i < SAVE_MAX_FILES; i++)
	{
		if (s_slots[i].name[0] != '\0' && strcmp(s_slots[i].name, fatname) == 0)
			return i;
	}
	if (!create)
		return -1;
	for (int i = 0; i < SAVE_MAX_FILES; i++)
	{
		if (s_slots[i].name[0] == '\0')
		{
			strncpy(s_slots[i].name, fatname, sizeof(s_slots[i].name) - 1);
			s_slots[i].name[sizeof(s_slots[i].name) - 1] = '\0';
			s_slots[i].exists = false;
			s_slots[i].dirty = false;
			s_slots[i].synced = false;
			s_slots[i].synced_size = 0;
			s_slots[i].synced_hash = 0;
			s_slots[i].size = 0;
			return i;
		}
	}
	return -1;
}

static bool usb_load_file_to_slot(int slot_idx)
{
	if (!s_usb_mounted || slot_idx < 0 || slot_idx >= SAVE_MAX_FILES)
		return false;

	save_slot_t *s = &s_slots[slot_idx];
	FIL f;
	if (f_open(&f, s->name, FA_READ) != FR_OK)
		return false;

	UINT br = 0;
	FRESULT fr = f_read(&f, s->data, SAVE_MAX_BYTES, &br);
	f_close(&f);

	if (fr != FR_OK)
		return false;

	s->size = (uint32_t)br;
	s->exists = true;
	s->dirty = false;
	s->synced = true;
	s->synced_size = s->size;
	s->synced_hash = hash_bytes(s->data, s->size);
	return true;
}

static bool usb_flush_slot(int slot_idx)
{
	if (!s_usb_mounted || slot_idx < 0 || slot_idx >= SAVE_MAX_FILES)
		return false;

	save_slot_t *s = &s_slots[slot_idx];
	if (!s->exists)
		return false;

	uint32_t cur_hash = hash_bytes(s->data, s->size);
	if (s->synced && s->synced_size == s->size && s->synced_hash == cur_hash)
	{
		s->dirty = false;
		return true;
	}

	FIL f;
	if (f_open(&f, s->name, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
	{
		s_usb_mounted = false;
		s_usb_ready = false;
		return false;
	}

	UINT bw = 0;
	FRESULT fr = f_write(&f, s->data, (UINT)s->size, &bw);
	FRESULT fc = f_close(&f);

	if (fr != FR_OK || fc != FR_OK || bw != (UINT)s->size)
	{
		hs_audio_resync();
		s_usb_mounted = false;
		s_usb_ready = false;
		return false;
	}

	/* Unconditionally re-align DAC DMA phase after FAT32 USB writes (same as RFID read)
	 * so multi-sector flash writes can never leave audio out of phase. */
	hs_audio_resync();

	s->dirty = false;
	s->synced = true;
	s->synced_size = s->size;
	s->synced_hash = cur_hash;
	return true;
}

bool hs_usb_retry_mount(void)
{
	s_usb_mounted = false;
	s_usb_ready = false;

	/* Quick non-blocking check + mount of FAT32 USB stick (drive "0:"). */
	FRESULT fr = f_mount(&s_fatfs, "0:", 1);
	if (fr == FR_OK)
	{
		s_usb_mounted = true;
		/* Pre-load existing save files if not already dirty in RAM */
		static const char *const k_known[] = { "TYRIAN.SAV", "OPENTYR.CFG", "HYPRRFID.DAT" };
		for (int i = 0; i < 3; i++)
		{
			int idx = find_or_alloc_slot(k_known[i], true);
			if (idx >= 0 && !s_slots[idx].dirty)
				usb_load_file_to_slot(idx);
		}
		return true;
	}
	return false;
}

void hs_usb_init(void)
{
	memset(s_slots, 0, sizeof(s_slots));
	memset(s_handles, 0, sizeof(s_handles));
	s_usb_mounted = false;
	s_usb_ready = false;
	s_defer_flush = false;

	hs_usb_retry_mount();
}

void hs_usb_set_defer_flush(bool defer)
{
	s_defer_flush = defer;
}

bool hs_usb_available(void)
{
	return s_usb_mounted;
}

bool hs_usb_sync_all(void)
{
	if (!s_usb_mounted && !hs_usb_retry_mount())
		return false;

	bool ok = true;
	for (int i = 0; i < SAVE_MAX_FILES; i++)
	{
		if (s_slots[i].exists && s_slots[i].dirty)
		{
			if (!usb_flush_slot(i))
				ok = false;
		}
	}
	return ok;
}

int hs_savefs_open(const char *path, int for_write)
{
	if (!path)
		return -1;

	char fatname[16];
	normalize_save_name(path, fatname);

	int slot = find_or_alloc_slot(fatname, true);
	if (slot < 0)
		return -1;

	if (!for_write)
	{
		if (!s_slots[slot].exists)
		{
			if (!usb_load_file_to_slot(slot))
				return -1;
		}
	}
	else
	{
		s_slots[slot].exists = true;
		s_slots[slot].size = 0;
		s_slots[slot].dirty = true;
	}

	for (int h = 0; h < SAVE_MAX_HANDLES; h++)
	{
		if (!s_handles[h].used)
		{
			s_handles[h].used = true;
			s_handles[h].slot = slot;
			s_handles[h].for_write = (for_write != 0);
			s_handles[h].pos = 0;
			return h;
		}
	}
	return -1;
}

int hs_savefs_close(int handle)
{
	if (handle < 0 || handle >= SAVE_MAX_HANDLES || !s_handles[handle].used)
		return -1;

	int slot = s_handles[handle].slot;
	bool was_write = s_handles[handle].for_write;
	s_handles[handle].used = false;

	if (was_write && s_usb_mounted && !s_defer_flush)
		usb_flush_slot(slot);

	return 0;
}

int hs_savefs_read(int handle, void *buf, uint32_t len)
{
	if (handle < 0 || handle >= SAVE_MAX_HANDLES || !s_handles[handle].used)
		return -1;

	save_handle_t *fh = &s_handles[handle];
	save_slot_t *s = &s_slots[fh->slot];

	if (fh->pos >= s->size)
		return 0;

	uint32_t avail = s->size - fh->pos;
	if (len > avail)
		len = avail;

	memcpy(buf, s->data + fh->pos, len);
	fh->pos += len;
	return (int)len;
}

int hs_savefs_write(int handle, const void *buf, uint32_t len)
{
	if (handle < 0 || handle >= SAVE_MAX_HANDLES || !s_handles[handle].used)
		return -1;

	save_handle_t *fh = &s_handles[handle];
	save_slot_t *s = &s_slots[fh->slot];

	if (fh->pos >= SAVE_MAX_BYTES)
		return 0;

	uint32_t space = SAVE_MAX_BYTES - fh->pos;
	if (len > space)
		len = space;

	memcpy(s->data + fh->pos, buf, len);
	fh->pos += len;
	if (fh->pos > s->size)
		s->size = fh->pos;
	s->exists = true;
	s->dirty = true;
	return (int)len;
}

long hs_savefs_lseek(int handle, long offset, int whence)
{
	if (handle < 0 || handle >= SAVE_MAX_HANDLES || !s_handles[handle].used)
		return -1;

	save_handle_t *fh = &s_handles[handle];
	save_slot_t *s = &s_slots[fh->slot];
	long base = 0;

	switch (whence)
	{
	case SEEK_SET: base = 0; break;
	case SEEK_CUR: base = (long)fh->pos; break;
	case SEEK_END: base = (long)s->size; break;
	default: return -1;
	}

	long next = base + offset;
	if (next < 0)
		return -1;
	if ((uint32_t)next > SAVE_MAX_BYTES)
		next = (long)SAVE_MAX_BYTES;

	fh->pos = (uint32_t)next;
	return next;
}

uint32_t hs_savefs_size(int handle)
{
	if (handle < 0 || handle >= SAVE_MAX_HANDLES || !s_handles[handle].used)
		return 0;
	return s_slots[s_handles[handle].slot].size;
}

#ifdef HS_USB_ASSETS_TEST
/* =========================================================================
 * USB-Only Test Build Asset Reader (FAT32 via FatFs)
 * Searches /apps/HYPRTYR/<FILE>, /TYRIAN/<FILE>, and /<FILE> on drive 0:.
 * Uses a 32 KB read-ahead buffer so tiny fread() calls don't thrash USB.
 * ========================================================================= */
#define USB_ASSET_HANDLES  12
#define USB_RA_BYTES       32768u

typedef struct
{
	bool     used;
	FIL      fil;
	uint32_t size;
	uint32_t pos;
} usb_asset_t;

static usb_asset_t s_uassets[USB_ASSET_HANDLES];
static uint8_t     s_ura_buf[USB_RA_BYTES] __attribute__((aligned(4)));
static int         s_ura_handle = -1;
static uint32_t    s_ura_off = 0;
static uint32_t    s_ura_have = 0;

static void extract_upper_83(const char *path, char out[16])
{
	const char *base = path;
	for (const char *p = path; *p; p++)
	{
		if (*p == '/' || *p == '\\' || *p == ':')
			base = p + 1;
	}
	int i = 0;
	for (; base[i] && i < 15; i++)
		out[i] = upc(base[i]);
	out[i] = '\0';
}

int hs_usbassets_open(const char *path)
{
	if (!s_usb_mounted || !path)
		return -1;

	char uname[16];
	extract_upper_83(path, uname);
	if (uname[0] == '\0')
		return -1;

	int h = -1;
	for (int i = 0; i < USB_ASSET_HANDLES; i++)
	{
		if (!s_uassets[i].used)
		{
			h = i;
			break;
		}
	}
	if (h < 0)
		return -1;

	static const char *const k_dirs[] = { "/APPS/HYPRTYR/", "/TYRIAN/", "/" };
	char full[48];
	bool opened = false;
	for (int d = 0; d < 3; d++)
	{
		strcpy(full, k_dirs[d]);
		strcat(full, uname);
		if (f_open(&s_uassets[h].fil, full, FA_READ) == FR_OK)
		{
			opened = true;
			break;
		}
	}
	if (!opened)
		return -1;

	s_uassets[h].used = true;
	s_uassets[h].size = (uint32_t)f_size(&s_uassets[h].fil);
	s_uassets[h].pos  = 0;
	if (s_ura_handle == h)
		s_ura_have = 0;
	return h;
}

int hs_usbassets_close(int handle)
{
	if (handle < 0 || handle >= USB_ASSET_HANDLES || !s_uassets[handle].used)
		return -1;
	f_close(&s_uassets[handle].fil);
	s_uassets[handle].used = false;
	if (s_ura_handle == handle)
	{
		s_ura_handle = -1;
		s_ura_have = 0;
	}
	return 0;
}

int hs_usbassets_read(int handle, void *buf, uint32_t len)
{
	if (handle < 0 || handle >= USB_ASSET_HANDLES || !s_uassets[handle].used)
		return -1;

	usb_asset_t *ua = &s_uassets[handle];
	if (ua->pos >= ua->size)
		return 0;

	uint32_t remain = ua->size - ua->pos;
	if (len > remain)
		len = remain;

	uint8_t *dst = (uint8_t *)buf;
	uint32_t done = 0;

	while (done < len)
	{
		uint32_t left = len - done;

		if (s_ura_handle == handle && s_ura_have > 0u &&
		    ua->pos >= s_ura_off && ua->pos < s_ura_off + s_ura_have)
		{
			uint32_t coff = ua->pos - s_ura_off;
			uint32_t cavail = s_ura_have - coff;
			uint32_t chunk = (left < cavail) ? left : cavail;
			memcpy(dst + done, s_ura_buf + coff, chunk);
			ua->pos += chunk;
			done += chunk;
			continue;
		}

		if (f_tell(&ua->fil) != ua->pos)
		{
			if (f_lseek(&ua->fil, ua->pos) != FR_OK)
				return done ? (int)done : -1;
		}

		if (left >= 16384u)
		{
			UINT br = 0;
			if (f_read(&ua->fil, dst + done, (UINT)left, &br) != FR_OK || br == 0)
				return done ? (int)done : -1;
			ua->pos += (uint32_t)br;
			done += (uint32_t)br;
			continue;
		}

		uint32_t want = ua->size - ua->pos;
		if (want > USB_RA_BYTES)
			want = USB_RA_BYTES;
		UINT br = 0;
		s_ura_have = 0;
		if (f_read(&ua->fil, s_ura_buf, (UINT)want, &br) != FR_OK || br == 0)
			return done ? (int)done : -1;
		s_ura_handle = handle;
		s_ura_off = ua->pos;
		s_ura_have = (uint32_t)br;
	}

	return (int)done;
}

long hs_usbassets_lseek(int handle, long offset, int whence)
{
	if (handle < 0 || handle >= USB_ASSET_HANDLES || !s_uassets[handle].used)
		return -1;

	usb_asset_t *ua = &s_uassets[handle];
	long base = 0;
	switch (whence)
	{
	case SEEK_SET: base = 0; break;
	case SEEK_CUR: base = (long)ua->pos; break;
	case SEEK_END: base = (long)ua->size; break;
	default: return -1;
	}

	long next = base + offset;
	if (next < 0)
		return -1;
	if ((uint32_t)next > ua->size)
		next = (long)ua->size;
	ua->pos = (uint32_t)next;
	return next;
}

uint32_t hs_usbassets_size(int handle)
{
	if (handle < 0 || handle >= USB_ASSET_HANDLES || !s_uassets[handle].used)
		return 0;
	return s_uassets[handle].size;
}
#endif /* HS_USB_ASSETS_TEST */
