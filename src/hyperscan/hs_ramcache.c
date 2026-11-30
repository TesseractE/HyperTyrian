#include "hs_ramcache.h"
#include "hs_audio.h"
#include "hs_iso9660.h"
#include "hs_timer.h"
#include "hs_usb.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern unsigned int hs_heap_free(void);

#define CACHE_MAX_FILES       96
#define CACHE_MAX_HANDLES     16
#define CACHE_BUDGET_BYTES    (6u * 1024u * 1024u) /* 6 MB SDRAM cache cap */
#define CACHE_MAX_FILE_BYTES  (1024u * 1024u)      /* skip >1 MB (e.g. tyrend.anm 3.2 MB) */
#define CACHE_HEAP_RESERVE    (2u * 1024u * 1024u) /* always keep >= 2 MB heap free */
#define BG_QUEUE_MAX          64
#define BG_CHUNK_BYTES        8192u                /* 8 KB per background tick (~8-12 ms) */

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

/* Background preloader state */
static char     s_bg_queue[BG_QUEUE_MAX][20];
static int      s_bg_head = 0;
static int      s_bg_tail = 0;

/* In-progress incremental background file load */
static bool     s_bg_active = false;
static char     s_bg_name[20];
static int      s_bg_backing_fd = -1;
static uint8_t *s_bg_buf = NULL;
static uint32_t s_bg_size = 0;
static uint32_t s_bg_pos = 0;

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
	/* Only cache assets opened repeatedly or mid-level/per-episode; skip one-shot
	 * boot files (TYRIAN.SHP, TYRIAN.SND, VOICES.SND, TYRIAN.HDT, PALETTE.DAT)
	 * that OpenTyrian already decodes into RAM once at startup, and skip TYREND.ANM. */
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

static void bg_abort_current(void)
{
	if (!s_bg_active)
		return;
	if (s_bg_backing_fd >= 0)
		backing_close(s_bg_backing_fd);
	if (s_bg_buf)
		free(s_bg_buf);
	s_bg_backing_fd = -1;
	s_bg_buf = NULL;
	s_bg_size = 0;
	s_bg_pos = 0;
	s_bg_name[0] = '\0';
	s_bg_active = false;
}

static int bg_finish_current(void)
{
	if (!s_bg_active)
		return -1;

	while (s_bg_pos < s_bg_size)
	{
		uint32_t rem = s_bg_size - s_bg_pos;
		int got = backing_read(s_bg_backing_fd, s_bg_buf + s_bg_pos, rem);
		if (got <= 0)
		{
			bg_abort_current();
			return -1;
		}
		s_bg_pos += (uint32_t)got;
	}

	backing_close(s_bg_backing_fd);
	s_bg_backing_fd = -1;

	uint8_t *buf = s_bg_buf;
	uint32_t sz  = s_bg_size;
	char norm[20];
	strcpy(norm, s_bg_name);

	s_bg_buf = NULL;
	s_bg_size = 0;
	s_bg_pos = 0;
	s_bg_name[0] = '\0';
	s_bg_active = false;

	return commit_entry(norm, buf, sz);
}

static int load_whole_to_cache(const char *orig_name, const char *norm)
{
	int existing = find_entry(norm);
	if (existing >= 0)
		return existing;

	if (!is_cacheable_name(norm))
		return -1;

	/* If this exact file is already mid-preload in background, finish it now! */
	if (s_bg_active && strcmp(s_bg_name, norm) == 0)
		return bg_finish_current();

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

static void queue_push(const char *filename)
{
	char norm[20];
	normalize_name(filename, norm);
	if (norm[0] == '\0')
		return;
	if (find_entry(norm) >= 0)
		return;
	if (s_bg_active && strcmp(s_bg_name, norm) == 0)
		return;

	for (int i = s_bg_head; i != s_bg_tail; i = (i + 1) % BG_QUEUE_MAX)
	{
		if (strcmp(s_bg_queue[i], norm) == 0)
			return;
	}

	int next = (s_bg_tail + 1) % BG_QUEUE_MAX;
	if (next == s_bg_head)
		return; /* queue full */
	strcpy(s_bg_queue[s_bg_tail], norm);
	s_bg_tail = next;
}

void hs_ramcache_init(void)
{
	bg_abort_current();
	s_bg_head = 0;
	s_bg_tail = 0;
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

void hs_ramcache_queue_episode(unsigned int episode_num)
{
	/* Shared music, pictures, and background tilesets first */
	queue_push("MUSIC.MUS");
	queue_push("TYRIAN.PIC");

	if (episode_num >= 1u && episode_num <= 5u)
	{
		char fname[20];
		snprintf(fname, sizeof(fname), "TYRIAN%u.LVL", episode_num);
		queue_push(fname);
		snprintf(fname, sizeof(fname), "LEVELS%u.DAT", episode_num);
		queue_push(fname);
		snprintf(fname, sizeof(fname), "CUBETXT%u.DAT", episode_num);
		queue_push(fname);
	}

	static const char *const k_shapes[] = {
		"SHAPESW.DAT", "SHAPESX.DAT", "SHAPESY.DAT", "SHAPESZ.DAT", "SHAPES).DAT"
	};
	for (unsigned int i = 0; i < sizeof(k_shapes) / sizeof(k_shapes[0]); i++)
		queue_push(k_shapes[i]);

	/* All 39 enemy & boss sprite sheets (~1.4 MB total) so mid-level enemy/boss
	 * spawns NEVER hit USB/CD during gameplay! */
	static const char k_newsh_chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUV$#%'(@^~";
	for (unsigned int i = 0; k_newsh_chars[i] != '\0'; i++)
	{
		char fname[20];
		snprintf(fname, sizeof(fname), "NEWSH%c.SHP", k_newsh_chars[i]);
		queue_push(fname);
	}
}

void hs_ramcache_bg_tick(void)
{
	static uint32_t s_last_bg_ms = 0;

	if (!s_bg_active && s_bg_head == s_bg_tail)
		return;

	uint32_t now = hs_timer_ms();
	if ((uint32_t)(now - s_last_bg_ms) < 40u)
		return;

	/* Only perform a small 8 KB read during the safe post-audio-ISR window
	 * (<= 48 ms after last fill start, leaving >= 45 ms before next 93 ms DAC flip)
	 * so menu music stays completely smooth and glitch-free! */
	uint32_t since_isr = hs_audio_ms_since_isr();
	if (since_isr > 48u)
		return;

	s_last_bg_ms = now;

	if (!s_bg_active)
	{
		while (s_bg_head != s_bg_tail)
		{
			char norm[20];
			strcpy(norm, s_bg_queue[s_bg_head]);
			s_bg_head = (s_bg_head + 1) % BG_QUEUE_MAX;

			if (find_entry(norm) >= 0)
				continue;

			int fd = backing_open(norm);
			if (fd < 0)
				continue;

			uint32_t sz = backing_size(fd);
			if (!can_cache_size(sz))
			{
				backing_close(fd);
				continue;
			}

			uint8_t *buf = (uint8_t *)malloc(sz);
			if (!buf)
			{
				backing_close(fd);
				return;
			}

			s_bg_backing_fd = fd;
			s_bg_buf = buf;
			s_bg_size = sz;
			s_bg_pos = 0;
			strcpy(s_bg_name, norm);
			s_bg_active = true;
			break;
		}
		if (!s_bg_active)
			return;
	}

	uint32_t rem = s_bg_size - s_bg_pos;
	uint32_t chunk = (rem > BG_CHUNK_BYTES) ? BG_CHUNK_BYTES : rem;
	int got = backing_read(s_bg_backing_fd, s_bg_buf + s_bg_pos, chunk);
	if (got <= 0)
	{
		bg_abort_current();
		return;
	}
	s_bg_pos += (uint32_t)got;

	if (s_bg_pos >= s_bg_size)
	{
		backing_close(s_bg_backing_fd);
		s_bg_backing_fd = -1;
		uint8_t *buf = s_bg_buf;
		uint32_t sz  = s_bg_size;
		char norm[20];
		strcpy(norm, s_bg_name);

		s_bg_buf = NULL;
		s_bg_size = 0;
		s_bg_pos = 0;
		s_bg_name[0] = '\0';
		s_bg_active = false;

		commit_entry(norm, buf, sz);
	}
}

void hs_ramcache_finish_queue(void)
{
	bool did_io = false;

	if (s_bg_active)
	{
		bg_finish_current();
		did_io = true;
	}

	while (s_bg_head != s_bg_tail)
	{
		char norm[20];
		strcpy(norm, s_bg_queue[s_bg_head]);
		s_bg_head = (s_bg_head + 1) % BG_QUEUE_MAX;

		if (find_entry(norm) >= 0)
			continue;

		if (load_whole_to_cache(norm, norm) >= 0)
			did_io = true;
	}

	if (did_io)
	{
		printf("[HS] SDRAM asset cache ready: %d files, %u KB used (%u KB heap free)\n",
		       s_entry_count,
		       (unsigned)(s_used_bytes / 1024u),
		       (unsigned)(hs_heap_free() / 1024u));
		/* Unconditionally re-align DAC phase before launching level gameplay. */
		hs_audio_resync();
	}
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
	if (idx < 0 && s_bg_active && strcmp(s_bg_name, norm) == 0)
		idx = bg_finish_current();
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
