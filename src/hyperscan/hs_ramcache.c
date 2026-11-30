#include "hs_ramcache.h"
#include "hs_audio.h"
#include "hs_input.h"
#include "hs_iso9660.h"
#include "hs_usb.h"
#include "hs_video.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern unsigned int hs_heap_free(void);
extern void hs_load_progress(const char *heading, int pct, const char *step, uint16_t step_color, int reset_bg);

#define CACHE_MAX_FILES       96
#define CACHE_MAX_HANDLES     16
#define CACHE_BUDGET_BYTES    (6u * 1024u * 1024u) /* 6 MB SDRAM cache cap */
#define CACHE_MAX_FILE_BYTES  (1024u * 1024u)      /* skip >1 MB (e.g. tyrend.anm 3.2 MB) */
#define CACHE_HEAP_RESERVE    (2u * 1024u * 1024u) /* always keep >= 2 MB heap free */

typedef struct
{
	char     name[20]; /* normalized uppercase basename */
	uint8_t *data;
	uint32_t size;
} cache_entry_t;

typedef struct
{
	bool     used;
	int      entry;
	uint32_t pos;
} cache_handle_t;

static cache_entry_t  s_entries[CACHE_MAX_FILES];
static int            s_entry_count = 0;
static uint32_t       s_used_bytes = 0;
static cache_handle_t s_handles[CACHE_MAX_HANDLES];

/* Backing store helpers (CD ISO9660 or USB Test build) */
static int backing_open(const char *name)
{
#ifdef HS_USB_ASSETS_TEST
	return hs_usbassets_open(name);
#else
	return hs_iso_open(name);
#endif
}

static int backing_close(int h)
{
#ifdef HS_USB_ASSETS_TEST
	return hs_usbassets_close(h);
#else
	return hs_iso_close(h);
#endif
}

static int backing_read(int h, void *dst, uint32_t len)
{
#ifdef HS_USB_ASSETS_TEST
	return hs_usbassets_read(h, dst, len);
#else
	return hs_iso_read(h, dst, len);
#endif
}

static uint32_t backing_size(int h)
{
#ifdef HS_USB_ASSETS_TEST
	return hs_usbassets_size(h);
#else
	return hs_iso_size(h);
#endif
}

static char upc(char c)
{
	return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

static void normalize_name(const char *path, char out[20])
{
	const char *base = path ? path : "";
	for (const char *p = base; *p; p++)
	{
		if (*p == '/' || *p == '\\' || *p == ':')
			base = p + 1;
	}
	int n = 0;
	for (int i = 0; base[i] && n < 19; i++)
		out[n++] = upc(base[i]);
	out[n] = '\0';
}

static int find_entry(const char *norm)
{
	for (int i = 0; i < s_entry_count; i++)
	{
		if (strcmp(s_entries[i].name, norm) == 0)
			return i;
	}
	return -1;
}

static bool is_cacheable_name(const char *norm)
{
	if (strcmp(norm, "MUSIC.MUS") == 0 || strcmp(norm, "TYRIAN.PIC") == 0)
		return true;
	if (strncmp(norm, "NEWSH", 5) == 0)
		return true;
	if (strncmp(norm, "SHAPES", 6) == 0)
		return true;
	if (strncmp(norm, "LEVELS", 6) == 0 || strncmp(norm, "CUBETXT", 7) == 0)
		return true;
	if (strncmp(norm, "DEMO.", 5) == 0)
		return true;
	if (strncmp(norm, "TYRIAN", 6) == 0 && strstr(norm, ".LVL") != NULL)
		return true;
	return false;
}

static bool can_cache_size(uint32_t sz)
{
	if (sz == 0u || sz > CACHE_MAX_FILE_BYTES)
		return false;
	if (s_entry_count >= CACHE_MAX_FILES)
		return false;
	if (s_used_bytes + sz > CACHE_BUDGET_BYTES)
		return false;
	if (hs_heap_free() < sz + CACHE_HEAP_RESERVE)
		return false;
	return true;
}

static int commit_entry(const char *norm, uint8_t *buf, uint32_t sz)
{
	int existing = find_entry(norm);
	if (existing >= 0)
	{
		free(buf);
		return existing;
	}
	if (s_entry_count >= CACHE_MAX_FILES)
	{
		free(buf);
		return -1;
	}
	int idx = s_entry_count++;
	strncpy(s_entries[idx].name, norm, sizeof(s_entries[idx].name) - 1);
	s_entries[idx].name[sizeof(s_entries[idx].name) - 1] = '\0';
	s_entries[idx].data = buf;
	s_entries[idx].size = sz;
	s_used_bytes += sz;
	return idx;
}

static int load_whole_to_cache(const char *orig_name, const char *norm)
{
	int existing = find_entry(norm);
	if (existing >= 0)
		return existing;

	if (!is_cacheable_name(norm))
		return -1;

	int fd = backing_open(orig_name);
	if (fd < 0)
		return -1;

	uint32_t sz = backing_size(fd);
	if (!can_cache_size(sz))
	{
		backing_close(fd);
		return -1;
	}

	uint8_t *buf = (uint8_t *)malloc(sz);
	if (!buf)
	{
		backing_close(fd);
		return -1;
	}

	uint32_t pos = 0;
	while (pos < sz)
	{
		int got = backing_read(fd, buf + pos, sz - pos);
		if (got <= 0)
		{
			free(buf);
			backing_close(fd);
			return -1;
		}
		pos += (uint32_t)got;
	}

	backing_close(fd);
	return commit_entry(norm, buf, sz);
}

void hs_ramcache_init(void)
{
	memset(s_handles, 0, sizeof(s_handles));
}

void hs_ramcache_preload_file(const char *name)
{
	if (!name)
		return;
	char norm[20];
	normalize_name(name, norm);
	if (norm[0] == '\0' || find_entry(norm) >= 0)
		return;
	load_whole_to_cache(name, norm);
}

void hs_ramcache_preload_episode_ui(unsigned int episode_num)
{
	char list[64][20];
	int count = 0;

	#define ADD_FILE(fn) do { \
		char _n[20]; \
		normalize_name((fn), _n); \
		if (_n[0] != '\0' && find_entry(_n) < 0 && count < 64) { \
			strcpy(list[count++], _n); \
		} \
	} while (0)

	ADD_FILE("MUSIC.MUS");
	ADD_FILE("TYRIAN.PIC");

	if (episode_num >= 1u && episode_num <= 5u)
	{
		char fname[20];
		snprintf(fname, sizeof(fname), "TYRIAN%u.LVL", episode_num);
		ADD_FILE(fname);
		snprintf(fname, sizeof(fname), "LEVELS%u.DAT", episode_num);
		ADD_FILE(fname);
		snprintf(fname, sizeof(fname), "CUBETXT%u.DAT", episode_num);
		ADD_FILE(fname);
	}

	static const char *const k_shapes[] = {
		"SHAPESW.DAT", "SHAPESX.DAT", "SHAPESY.DAT", "SHAPESZ.DAT", "SHAPES).DAT"
	};
	for (unsigned int i = 0; i < sizeof(k_shapes) / sizeof(k_shapes[0]); i++)
		ADD_FILE(k_shapes[i]);

	static const char k_newsh_chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUV$#%'(@^~";
	for (unsigned int i = 0; k_newsh_chars[i] != '\0'; i++)
	{
		char fname[20];
		snprintf(fname, sizeof(fname), "NEWSH%c.SHP", k_newsh_chars[i]);
		ADD_FILE(fname);
	}
	#undef ADD_FILE

	if (count == 0)
		return; /* Already cached in SDRAM — zero delay! */

	char heading[32];
	if (episode_num >= 1u && episode_num <= 5u)
		snprintf(heading, sizeof(heading), "LOADING EPISODE %u...", episode_num);
	else
		snprintf(heading, sizeof(heading), "LOADING EPISODE...");

	/* Pause audio cleanly & wait for BIOS I2C idle so caching has ZERO burbles
	 * and ZERO BIOS I2C/USB collisions! */
	hs_audio_pause(1);
	hs_input_wait_idle(30u);

	uint16_t step_col = hs_rgb565(180, 195, 215);
	hs_load_progress(heading, 0, "CACHING EPISODE TO RAM...", step_col, 1);

	for (int i = 0; i < count; i++)
	{
		const char *label = "CACHING SPRITES...";
		if (strncmp(list[i], "MUSIC", 5) == 0 || strncmp(list[i], "TYRIAN", 6) == 0 ||
		    strncmp(list[i], "LEVELS", 6) == 0 || strncmp(list[i], "CUBETXT", 7) == 0)
			label = "CACHING MAPS & MUSIC...";
		else if (strncmp(list[i], "SHAPES", 6) == 0)
			label = "CACHING TILESETS...";

		int pct = ((i + 1) * 100) / count;
		load_whole_to_cache(list[i], list[i]);
		hs_load_progress(heading, pct, label, step_col, 0);
	}

	hs_load_progress(heading, 100, "EPISODE CACHED IN RAM!", hs_rgb565(120, 255, 140), 0);
	printf("[HS] SDRAM asset cache ready: %d files, %u KB used (%u KB heap free)\n",
	       s_entry_count,
	       (unsigned)(s_used_bytes / 1024u),
	       (unsigned)(hs_heap_free() / 1024u));

	/* Clear progress screen, re-align hardware DAC DMA phase, and resume audio cleanly. */
	hs_video_clear(0x0000u);
	hs_audio_resync();
	hs_audio_pause(0);
}

int hs_ramcache_open(const char *name)
{
	if (!name)
		return -1;

	char norm[20];
	normalize_name(name, norm);
	if (norm[0] == '\0')
		return -1;

	int idx = find_entry(norm);
	if (idx < 0)
		return -1;

	for (int i = 0; i < CACHE_MAX_HANDLES; i++)
	{
		if (!s_handles[i].used)
		{
			s_handles[i].used  = true;
			s_handles[i].entry = idx;
			s_handles[i].pos   = 0;
			return i;
		}
	}
	return -1;
}

int hs_ramcache_close(int handle)
{
	if (handle < 0 || handle >= CACHE_MAX_HANDLES || !s_handles[handle].used)
		return -1;
	s_handles[handle].used = false;
	return 0;
}

int hs_ramcache_read(int handle, void *dst, uint32_t len)
{
	if (handle < 0 || handle >= CACHE_MAX_HANDLES || !s_handles[handle].used || !dst)
		return -1;

	cache_handle_t *h = &s_handles[handle];
	const cache_entry_t *e = &s_entries[h->entry];

	if (h->pos >= e->size)
		return 0;

	uint32_t avail = e->size - h->pos;
	if (len > avail)
		len = avail;

	memcpy(dst, e->data + h->pos, len);
	h->pos += len;
	return (int)len;
}

long hs_ramcache_lseek(int handle, long offset, int whence)
{
	if (handle < 0 || handle >= CACHE_MAX_HANDLES || !s_handles[handle].used)
		return -1;

	cache_handle_t *h = &s_handles[handle];
	const cache_entry_t *e = &s_entries[h->entry];
	long base = 0;

	if (whence == SEEK_SET)
		base = 0;
	else if (whence == SEEK_CUR)
		base = (long)h->pos;
	else if (whence == SEEK_END)
		base = (long)e->size;
	else
		return -1;

	long np = base + offset;
	if (np < 0)
		return -1;
	if ((uint32_t)np > e->size)
		np = (long)e->size;

	h->pos = (uint32_t)np;
	return np;
}

uint32_t hs_ramcache_size(int handle)
{
	if (handle < 0 || handle >= CACHE_MAX_HANDLES || !s_handles[handle].used)
		return 0;
	return s_entries[s_handles[handle].entry].size;
}
