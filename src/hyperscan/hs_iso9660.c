#include "hs_iso9660.h"
#include "hs_cd.h"

#include <string.h>
#include <unistd.h>

#define ISO_MAX_FILES    140
#define ISO_MAX_HANDLES  12
#define ISO_NAME_MAX     32

#define RA_SECTORS       32u /* 64 KB read-ahead buffer */
#define RA_BYTES         (RA_SECTORS * HS_CD_SECTOR_SIZE)

typedef struct
{
	char     name[ISO_NAME_MAX];
	uint32_t lba;
	uint32_t size;
} iso_entry_t;

typedef struct
{
	int      used;
	int      index;
	uint32_t pos;
} iso_handle_t;

static iso_entry_t  s_entries[ISO_MAX_FILES];
static int          s_num_entries = 0;
static int          s_mounted = 0;
static iso_handle_t s_handles[ISO_MAX_HANDLES];

static uint8_t  s_ra_buf[RA_BYTES] __attribute__((aligned(4)));
static uint32_t s_ra_lba = 0;
static uint32_t s_ra_have = 0;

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

static int match_basename(const char *path, const char *stored)
{
	const char *base = path;
	for (const char *p = path; *p; p++)
	{
		if (*p == '/' || *p == '\\' || *p == ':')
			base = p + 1;
	}
	int i = 0;
	for (; i < ISO_NAME_MAX - 1; i++)
	{
		char a = upcase(base[i]);
		char b = upcase(stored[i]);
		if (a != b)
			return 0;
		if (a == '\0')
			return 1;
	}
	return 1;
}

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
					/* Strip trailing dot if ISO level 1 added one for extensionless files */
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

int hs_iso_mount(void)
{
	uint8_t pvd[HS_CD_SECTOR_SIZE] __attribute__((aligned(4)));

	s_mounted = 0;
	s_num_entries = 0;
	s_ra_have = 0;
	for (int i = 0; i < ISO_MAX_HANDLES; i++)
		s_handles[i].used = 0;

	/* Scan Volume Descriptors starting at LBA 16 for Primary Volume Descriptor (type 1) */
	for (uint32_t lba = 16u; lba < 32u; lba++)
	{
		if (hs_cd_read(lba, pvd, 1u) != 0)
			return -1;
		if (memcmp(pvd + 1, "CD001", 5) != 0)
			return -1;
		if (pvd[0] == 1u)
		{
			/* Root directory record starts at offset 156 in PVD */
			uint32_t root_lba  = rd_u32_le(pvd + 156 + 2);
			uint32_t root_size = rd_u32_le(pvd + 156 + 10);
			if (parse_dir_sectors(root_lba, root_size) != 0)
				return -1;
			s_mounted = 1;
			return 0;
		}
		if (pvd[0] == 255u)
			break;
	}

	return -1;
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
	for (int i = 0; i < s_num_entries; i++)
	{
		if (match_basename(path, s_entries[i].name))
		{
			found = i;
			break;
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
	s_handles[handle].used = 0;
	return 0;
}

static int ra_fill(uint32_t lba, uint32_t limit_lba, uint32_t need_sectors)
{
	if (s_ra_have && lba >= s_ra_lba && lba < s_ra_lba + s_ra_have)
		return 0;

	uint32_t avail = (limit_lba > lba) ? (limit_lba - lba) : 0u;
	uint32_t want = need_sectors;
	/* For small reads, fetch at least 8 sectors (16 KB) up to file end to avoid seek chatter. */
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
	uint32_t file_sectors = (e->size + HS_CD_SECTOR_SIZE - 1u) / HS_CD_SECTOR_SIZE;
	uint32_t limit_lba = e->lba + file_sectors;

	while (done < len)
	{
		uint32_t left = len - done;
		uint32_t lba  = e->lba + (fh->pos / HS_CD_SECTOR_SIZE);
		uint32_t off  = fh->pos % HS_CD_SECTOR_SIZE;

		/* Direct bulk transfer for large sector-aligned reads not already cached */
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
