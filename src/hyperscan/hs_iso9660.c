#include "hs_iso9660.h"
#include "hs_cd.h"
#include "hs_irq.h"
#include "hs_audio.h"
#include "hs_input.h"

#include <string.h>
#include <unistd.h>

#define ISO_MAX_FILES    140
#define ISO_MAX_HANDLES  12
#define ISO_NAME_MAX     32

#define RA_SECTORS       32u /* 64 KB read-ahead buffer for raw quickload mode */
#define RA_BYTES         (RA_SECTORS * HS_CD_SECTOR_SIZE)

/* 16 KB read-ahead buffer for BIOS iso_read() mode (in uncached KSEG1 .bss) */
#define BIOS_RA_BYTES    16384u
#define BIOS_BULK_CHUNK  16384u

/* =========================================================================
 * HyperScan BIOS ISO9660 / CDServo callbacks (real hardware + MAME + Flick)
 * Restore r28 (_gp) immediately after every BIOS call, and suspend HS_IRQ_SPU
 * during each call so OPL2 synthesis never preempts real CD-DSP interrupts.
 * Note: BIOS iso_open() only allows ONE open handle at a time and mutates
 * its path string to uppercase in place, so we always pass a stack copy and
 * multiplex up to ISO_MAX_HANDLES virtual handles over the single BIOS fd.
 * ========================================================================= */
static void bios_iso_init(void)
{
	hs_input_wait_idle(30u);
	hs_audio_irq_suspend();
	((void (*)(void))0xA0000890u)();
	__asm__ volatile("la r28, _gp");
	hs_audio_irq_resume();
}

static int bios_iso_open(char *path)
{
	hs_input_wait_idle(30u);
	hs_audio_irq_suspend();
	int ret = ((int (*)(char *))0xA000089Cu)(path);
	__asm__ volatile("la r28, _gp");
	hs_audio_irq_resume();
	return ret;
}

static int bios_iso_read(int fd, void *buf, uint32_t len)
{
	hs_input_wait_idle(30u);
	hs_dcache_invalidate_range(buf, len);
	hs_audio_irq_suspend();
	int ret = ((int (*)(int, void *, uint32_t))0xA00008A8u)(fd, buf, len);
	__asm__ volatile("la r28, _gp");
	hs_audio_irq_resume();
	if (ret > 0)
		hs_dcache_invalidate_range(buf, (size_t)ret);
	return ret;
}

static int bios_iso_lseek(int fd, long offset, int whence)
{
	hs_input_wait_idle(30u);
	hs_audio_irq_suspend();
	int ret = ((int (*)(int, long, int))0xA00008B4u)(fd, offset, whence);
	__asm__ volatile("la r28, _gp");
	hs_audio_irq_resume();
	return ret;
}

static int bios_iso_close(int fd)
{
	hs_input_wait_idle(30u);
	hs_audio_irq_suspend();
	int ret = ((int (*)(int))0xA00008C0u)(fd);
	__asm__ volatile("la r28, _gp");
	hs_audio_irq_resume();
	return ret;
}

typedef struct
{
	char     name[ISO_NAME_MAX];
	uint32_t lba;
	uint32_t size;
} iso_entry_t;

typedef struct
{
	int      used;
	int      index; /* raw mode index, or BIOS size-cache index */
	uint32_t pos;
} iso_handle_t;

static iso_entry_t  s_entries[ISO_MAX_FILES];
static int          s_num_entries = 0;
static int          s_mounted = 0;
static int          s_use_bios = 0;
static iso_handle_t s_handles[ISO_MAX_HANDLES];

/* Raw-mode read-ahead buffer (shared as BIOS read-ahead buffer when s_use_bios) */
static uint8_t  s_ra_buf[RA_BYTES] __attribute__((aligned(4)));
static uint32_t s_ra_lba = 0;
static uint32_t s_ra_have = 0;

/* BIOS-mode active handle & read-ahead state */
static int      s_bios_fd = -1;
static int      s_bios_entry = -1;
static uint32_t s_bios_pos = 0;
static int      s_bios_ra_entry = -1;
static uint32_t s_bios_ra_off = 0;
static uint32_t s_bios_ra_have = 0;

static uint32_t rd_u32_le(const uint8_t *p)
{
	return (uint32_t)p[0] |
	       ((uint32_t)p[1] << 8) |
	       ((uint32_t)p[2] << 16) |
	       ((uint32_t)p[3] << 24);
}

static char upcase(char c)
{
	if (c >= 'a' && c <= 'z')
		return (char)(c - 'a' + 'A');
	return c;
}

static void extract_upper_basename(const char *path, char out[ISO_NAME_MAX])
{
	const char *base = path;
	for (const char *p = path; *p; p++)
	{
		if (*p == '/' || *p == '\\' || *p == ':')
			base = p + 1;
	}
	int i = 0;
	for (; base[i] && i < ISO_NAME_MAX - 1; i++)
		out[i] = upcase(base[i]);
	out[i] = '\0';
}

static const char *strict_iso_alias(const char *uname)
{
	/* Strict ISO9660 (-iso-level 3 -r without -relaxed-filenames) replaces
	 * non-D-char symbols (# $ % ' ( ) @ ^ ~) with '_' plus a deterministic
	 * ASCII-sorted collision suffix for NEWSH*.SHP. */
	static const struct { const char *orig; const char *iso; } k_aliases[] = {
		{ "NEWSH#.SHP",  "NEWSH_0.SHP" },
		{ "NEWSH$.SHP",  "NEWSH_1.SHP" },
		{ "NEWSH%.SHP",  "NEWSH_2.SHP" },
		{ "NEWSH'.SHP",  "NEWSH_3.SHP" },
		{ "NEWSH(.SHP",  "NEWSH_4.SHP" },
		{ "NEWSH@.SHP",  "NEWSH_5.SHP" },
		{ "NEWSH^.SHP",  "NEWSH_6.SHP" },
		{ "NEWSH~.SHP",  "NEWSH_7.SHP" },
		{ "SHAPES).DAT", "SHAPES_.DAT" },
	};
	for (unsigned i = 0; i < sizeof(k_aliases) / sizeof(k_aliases[0]); i++)
	{
		if (strcmp(uname, k_aliases[i].orig) == 0)
			return k_aliases[i].iso;
	}
	return NULL;
}

static int match_basename(const char *path, const char *stored)
{
	char base[ISO_NAME_MAX];
	extract_upper_basename(path, base);
	if (strcmp(base, stored) == 0)
		return 1;
	const char *alias = strict_iso_alias(base);
	return alias != NULL && strcmp(alias, stored) == 0;
}

/* =========================================================================
 * BIOS CDServo ISO9660 Backend
 * ========================================================================= */
void hs_iso_release_bios(void)
{
	if (s_use_bios && s_bios_fd >= 0)
	{
		bios_iso_close(s_bios_fd);
		s_bios_fd = -1;
		s_bios_entry = -1;
		s_bios_pos = 0;
	}
}

static int bios_select_entry(int entry_idx)
{
	if (s_bios_fd >= 0 && s_bios_entry == entry_idx)
		return 0;

	hs_iso_release_bios();

	char namebuf[ISO_NAME_MAX];
	strncpy(namebuf, s_entries[entry_idx].name, sizeof(namebuf) - 1);
	namebuf[sizeof(namebuf) - 1] = '\0';

	int fd = bios_iso_open(namebuf);
	if (fd < 0)
		return -1;

	s_bios_fd = fd;
	s_bios_entry = entry_idx;
	s_bios_pos = 0;
	return 0;
}

static int bios_mount(void)
{
	/* BIOS already mounted the disc to boot HYPER.EXE — test TYRIAN.SHP first
	 * without calling iso_init() (avoids unnecessary 3s laser recalibration). */
	char probe[ISO_NAME_MAX];
	strcpy(probe, "TYRIAN.SHP");
	int fd = bios_iso_open(probe);
	if (fd < 0)
	{
		bios_iso_init();
		strcpy(probe, "TYRIAN.SHP");
		fd = bios_iso_open(probe);
	}
	if (fd < 0)
		return -1;

	int sz = bios_iso_lseek(fd, 0, SEEK_END);
	bios_iso_close(fd);
	if (sz <= 0)
		return -1;

	/* Seed cache with TYRIAN.SHP */
	strcpy(s_entries[0].name, "TYRIAN.SHP");
	s_entries[0].lba = 0;
	s_entries[0].size = (uint32_t)sz;
	s_num_entries = 1;

	s_bios_fd = -1;
	s_bios_entry = -1;
	s_bios_pos = 0;
	s_bios_ra_entry = -1;
	s_bios_ra_off = 0;
	s_bios_ra_have = 0;
	s_use_bios = 1;
	s_mounted = 1;
	return 0;
}

static int bios_find_or_probe_entry(const char *path)
{
	char uname[ISO_NAME_MAX];
	extract_upper_basename(path, uname);
	if (uname[0] == '\0')
		return -1;

	const char *alias = strict_iso_alias(uname);

	for (int i = 0; i < s_num_entries; i++)
	{
		if (strcmp(s_entries[i].name, uname) == 0 ||
		    (alias != NULL && strcmp(s_entries[i].name, alias) == 0))
			return i;
	}

	/* Probe via BIOS iso_open() and cache its exact size.
	 * Try the strict ISO9660 alias first (matches official strict-ISO9660 discs
	 * with zero failed BIOS probes), falling back to raw uname for relaxed ISOs. */
	hs_iso_release_bios();
	const char *open_name = (alias != NULL) ? alias : uname;
	char namebuf[ISO_NAME_MAX];
	strcpy(namebuf, open_name);
	int fd = bios_iso_open(namebuf);
	if (fd < 0 && alias != NULL)
	{
		open_name = uname;
		strcpy(namebuf, uname);
		fd = bios_iso_open(namebuf);
	}
	if (fd < 0)
		return -1;

	int sz = bios_iso_lseek(fd, 0, SEEK_END);
	if (sz < 0)
	{
		bios_iso_close(fd);
		return -1;
	}
	bios_iso_lseek(fd, 0, SEEK_SET);

	int idx;
	if (s_num_entries < ISO_MAX_FILES)
	{
		idx = s_num_entries++;
	}
	else
	{
		/* Table full: overwrite last entry (should never happen with 85 disc files). */
		idx = ISO_MAX_FILES - 1;
	}

	strcpy(s_entries[idx].name, open_name);
	s_entries[idx].lba = 0;
	s_entries[idx].size = (uint32_t)sz;

	/* Keep this file active in BIOS so the immediate next read needs no reopen! */
	s_bios_fd = fd;
	s_bios_entry = idx;
	s_bios_pos = 0;
	return idx;
}

static int bios_read_at(int entry_idx, uint32_t pos, void *dst, uint32_t len)
{
	if (bios_select_entry(entry_idx) != 0)
		return -1;

	if (s_bios_pos != pos)
	{
		int s = bios_iso_lseek(s_bios_fd, (long)pos, SEEK_SET);
		if (s < 0)
			return -1;
		s_bios_pos = (uint32_t)s;
	}

	uint8_t *out = (uint8_t *)dst;
	uint32_t total = 0;
	while (total < len)
	{
		uint32_t chunk = len - total;
		if (chunk > BIOS_BULK_CHUNK)
			chunk = BIOS_BULK_CHUNK;
		int got = bios_iso_read(s_bios_fd, out + total, chunk);
		if (got <= 0)
			break;
		s_bios_pos += (uint32_t)got;
		total += (uint32_t)got;
		if ((uint32_t)got < chunk)
			break;
	}
	return (int)total;
}

/* =========================================================================
 * Raw CD-DSP ISO9660 Fallback (for emulator --quickload without BIOS)
 * ========================================================================= */
static int parse_dir_sectors(uint32_t dir_lba, uint32_t dir_size)
{
	uint8_t sec[HS_CD_SECTOR_SIZE] __attribute__((aligned(4)));
	uint32_t sectors = (dir_size + HS_CD_SECTOR_SIZE - 1u) / HS_CD_SECTOR_SIZE;

	for (uint32_t s = 0; s < sectors; s++)
	{
		if (hs_cd_read(dir_lba + s, sec, 1u) != 0)
			return -1;

		uint32_t off = 0;
		while (off < HS_CD_SECTOR_SIZE)
		{
			uint8_t rec_len = sec[off];
			if (rec_len == 0)
				break;
			if (off + rec_len > HS_CD_SECTOR_SIZE)
				break;

			uint8_t flags = sec[off + 25];
			uint8_t name_len = sec[off + 32];
			const char *name_ptr = (const char *)(sec + off + 33);

			/* Skip directories (flags bit 1) and '.' / '..' entries */
			if ((flags & 0x02u) == 0 && name_len > 0 &&
			    !(name_len == 1 && (name_ptr[0] == 0 || name_ptr[0] == 1)))
			{
				if (s_num_entries < ISO_MAX_FILES)
				{
					iso_entry_t *e = &s_entries[s_num_entries];
					int n = 0;
					for (uint8_t k = 0; k < name_len && n < ISO_NAME_MAX - 1; k++)
					{
						if (name_ptr[k] == ';')
							break;
						e->name[n++] = upcase(name_ptr[k]);
					}
					if (n > 0 && e->name[n - 1] == '.')
						n--;
					e->name[n] = '\0';
					e->lba  = rd_u32_le(sec + off + 2);
					e->size = rd_u32_le(sec + off + 10);
					if (n > 0)
						s_num_entries++;
				}
			}

			off += rec_len;
		}
	}

	return 0;
}

static int raw_mount(void)
{
	uint8_t pvd[HS_CD_SECTOR_SIZE] __attribute__((aligned(4)));

	/* Scan Volume Descriptors starting at LBA 16 for Primary Volume Descriptor (type 1) */
	for (uint32_t lba = 16u; lba < 32u; lba++)
	{
		if (hs_cd_read(lba, pvd, 1u) != 0)
			return -1;
		if (memcmp(pvd + 1, "CD001", 5) != 0)
			return -1;
		if (pvd[0] == 1u)
		{
			uint32_t root_lba  = rd_u32_le(pvd + 156 + 2);
			uint32_t root_size = rd_u32_le(pvd + 156 + 10);
			if (parse_dir_sectors(root_lba, root_size) != 0)
				return -1;
			s_use_bios = 0;
			s_mounted = 1;
			return 0;
		}
		if (pvd[0] == 255u)
			break;
	}

	return -1;
}

/* =========================================================================
 * Public API
 * ========================================================================= */
int hs_iso_mount(void)
{
	s_mounted = 0;
	s_use_bios = 0;
	s_num_entries = 0;
	s_ra_have = 0;
	s_bios_fd = -1;
	s_bios_entry = -1;
	s_bios_pos = 0;
	s_bios_ra_entry = -1;
	s_bios_ra_off = 0;
	s_bios_ra_have = 0;
	for (int i = 0; i < ISO_MAX_HANDLES; i++)
		s_handles[i].used = 0;

	if (hs_irq_has_bios())
		return bios_mount();

	return raw_mount();
}

int hs_iso_file_count(void)
{
	return s_num_entries;
}

int hs_iso_open(const char *path)
{
	if (!s_mounted || !path)
		return -1;

	int found = -1;
	if (s_use_bios)
	{
		found = bios_find_or_probe_entry(path);
	}
	else
	{
		for (int i = 0; i < s_num_entries; i++)
		{
			if (match_basename(path, s_entries[i].name))
			{
				found = i;
				break;
			}
		}
	}
	if (found < 0)
		return -1;

	for (int h = 0; h < ISO_MAX_HANDLES; h++)
	{
		if (!s_handles[h].used)
		{
			s_handles[h].used  = 1;
			s_handles[h].index = found;
			s_handles[h].pos   = 0;
			return h;
		}
	}
	return -1;
}

int hs_iso_close(int handle)
{
	if (handle < 0 || handle >= ISO_MAX_HANDLES || !s_handles[handle].used)
		return -1;

	int idx = s_handles[handle].index;
	s_handles[handle].used = 0;

	if (s_use_bios && s_bios_entry == idx)
	{
		int still_open = 0;
		for (int h = 0; h < ISO_MAX_HANDLES; h++)
		{
			if (s_handles[h].used && s_handles[h].index == idx)
			{
				still_open = 1;
				break;
			}
		}
		if (!still_open)
			hs_iso_release_bios();
	}
	return 0;
}

static int ra_fill(uint32_t lba, uint32_t limit_lba, uint32_t need_sectors)
{
	if (s_ra_have && lba >= s_ra_lba && lba < s_ra_lba + s_ra_have)
		return 0;

	uint32_t avail = (limit_lba > lba) ? (limit_lba - lba) : 0u;
	uint32_t want = need_sectors;
	if (want < 8u)
		want = 8u;
	if (want > avail)
		want = avail;
	if (want > RA_SECTORS)
		want = RA_SECTORS;
	if (want == 0u)
		return -1;

	s_ra_have = 0;
	if (hs_cd_read(lba, s_ra_buf, want) != 0)
		return -1;

	s_ra_lba = lba;
	s_ra_have = want;
	return 0;
}

int hs_iso_read(int handle, void *buf, uint32_t len)
{
	if (handle < 0 || handle >= ISO_MAX_HANDLES || !s_handles[handle].used)
		return -1;

	iso_handle_t *fh = &s_handles[handle];
	const iso_entry_t *e = &s_entries[fh->index];

	if (fh->pos >= e->size)
		return 0;

	uint32_t remain = e->size - fh->pos;
	if (len > remain)
		len = remain;

	uint8_t *dst = (uint8_t *)buf;
	uint32_t done = 0;

	if (s_use_bios)
	{
		while (done < len)
		{
			uint32_t left = len - done;

			/* 1. Serve from 32 KB read-ahead cache if hit */
			if (s_bios_ra_entry == fh->index && s_bios_ra_have > 0u &&
			    fh->pos >= s_bios_ra_off && fh->pos < s_bios_ra_off + s_bios_ra_have)
			{
				uint32_t coff = fh->pos - s_bios_ra_off;
				uint32_t cavail = s_bios_ra_have - coff;
				uint32_t chunk = (left < cavail) ? left : cavail;
				memcpy(dst + done, s_ra_buf + coff, chunk);
				fh->pos += chunk;
				done += chunk;
				continue;
			}

			/* 2. Direct bulk transfer for large reads (>= 16 KB) */
			if (left >= 16384u)
			{
				int got = bios_read_at(fh->index, fh->pos, dst + done, left);
				if (got <= 0)
					return done ? (int)done : -1;
				fh->pos += (uint32_t)got;
				done += (uint32_t)got;
				continue;
			}

			/* 3. Refill 32 KB read-ahead cache at fh->pos */
			uint32_t want = e->size - fh->pos;
			if (want > BIOS_RA_BYTES)
				want = BIOS_RA_BYTES;
			s_bios_ra_have = 0;
			int got = bios_read_at(fh->index, fh->pos, s_ra_buf, want);
			if (got <= 0)
				return done ? (int)done : -1;
			s_bios_ra_entry = fh->index;
			s_bios_ra_off = fh->pos;
			s_bios_ra_have = (uint32_t)got;
		}
		return (int)done;
	}

	/* Raw quickload fallback */
	uint32_t file_sectors = (e->size + HS_CD_SECTOR_SIZE - 1u) / HS_CD_SECTOR_SIZE;
	uint32_t limit_lba = e->lba + file_sectors;

	while (done < len)
	{
		uint32_t left = len - done;
		uint32_t lba  = e->lba + (fh->pos / HS_CD_SECTOR_SIZE);
		uint32_t off  = fh->pos % HS_CD_SECTOR_SIZE;

		if (off == 0 && left >= HS_CD_SECTOR_SIZE &&
		    !(s_ra_have && lba >= s_ra_lba && lba < s_ra_lba + s_ra_have))
		{
			uint32_t secs = left / HS_CD_SECTOR_SIZE;
			if (hs_cd_read(lba, dst + done, secs) != 0)
				return done ? (int)done : -1;
			uint32_t bytes = secs * HS_CD_SECTOR_SIZE;
			fh->pos += bytes;
			done += bytes;
			continue;
		}

		uint32_t need = (off + left + HS_CD_SECTOR_SIZE - 1u) / HS_CD_SECTOR_SIZE;
		if (ra_fill(lba, limit_lba, need) != 0)
			return done ? (int)done : -1;

		uint32_t cache_off = (lba - s_ra_lba) * HS_CD_SECTOR_SIZE + off;
		uint32_t cache_avail = s_ra_have * HS_CD_SECTOR_SIZE - cache_off;
		uint32_t chunk = (left < cache_avail) ? left : cache_avail;

		memcpy(dst + done, s_ra_buf + cache_off, chunk);
		fh->pos += chunk;
		done += chunk;
	}

	return (int)done;
}

long hs_iso_lseek(int handle, long offset, int whence)
{
	if (handle < 0 || handle >= ISO_MAX_HANDLES || !s_handles[handle].used)
		return -1;

	iso_handle_t *fh = &s_handles[handle];
	const iso_entry_t *e = &s_entries[fh->index];
	long base = 0;

	switch (whence)
	{
	case SEEK_SET: base = 0; break;
	case SEEK_CUR: base = (long)fh->pos; break;
	case SEEK_END: base = (long)e->size; break;
	default: return -1;
	}

	long next = base + offset;
	if (next < 0)
		return -1;
	if ((uint32_t)next > e->size)
		next = (long)e->size;

	fh->pos = (uint32_t)next;
	return next;
}

uint32_t hs_iso_size(int handle)
{
	if (handle < 0 || handle >= ISO_MAX_HANDLES || !s_handles[handle].used)
		return 0;
	return s_entries[s_handles[handle].index].size;
}
