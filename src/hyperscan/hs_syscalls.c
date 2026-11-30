#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <reent.h>

#include "hs_iso9660.h"
#include "hs_memmap.h"
#include "hs_ramcache.h"
#include "hs_usb.h"

extern char _end[];

#define FD_ISO_BASE    3
#define FD_SAVE_BASE   32
#define FD_CACHE_BASE  64

#define UART_DATA     (*(volatile unsigned int *)0x88150000u)
#define UART_STATUS   (*(volatile unsigned int *)0x88150010u)
#define UART_TX_BUSY  0x00000020u

#define CON_MAGIC     (*(volatile unsigned int *)(HS_CON_BASE))
#define CON_TOTAL     (*(volatile unsigned int *)(HS_CON_BASE + 4u))
#define CON_TEXT      ((volatile unsigned char *)(HS_CON_BASE + 16u))

static unsigned int s_heap_brk = 0;
static unsigned int s_heap_hi = 0;

static void con_putc(char c)
{
	if (CON_MAGIC != 0xC04501E1u)
	{
		CON_MAGIC = 0xC04501E1u;
		CON_TOTAL = 0;
	}
	CON_TEXT[CON_TOTAL % (HS_CON_SIZE - 16u)] = (unsigned char)c;
	CON_TOTAL = CON_TOTAL + 1u;
}

void hs_uart_putc(char ch)
{
	con_putc(ch);

	unsigned int spins = 50000u;
	while ((UART_STATUS & UART_TX_BUSY) && --spins) { }
	if (ch == '\n')
	{
		UART_DATA = '\r';
		spins = 50000u;
		while ((UART_STATUS & UART_TX_BUSY) && --spins) { }
		UART_DATA = '\n';
	}
	else
	{
		UART_DATA = (unsigned char)ch;
	}
}

void hs_uart_puts(const char *s)
{
	if (!s)
		return;
	while (*s)
		hs_uart_putc(*s++);
}

void hs_uart_puthex(unsigned int v)
{
	static const char hex[] = "0123456789ABCDEF";
	hs_uart_puts("0x");
	for (int i = 28; i >= 0; i -= 4)
		hs_uart_putc(hex[(v >> i) & 0xFu]);
}

static int is_tty(int fd)
{
	return fd >= 0 && fd < FD_ISO_BASE;
}

static int is_save_fd(int fd)
{
	return fd >= FD_SAVE_BASE && fd < FD_CACHE_BASE;
}

static int is_cache_fd(int fd)
{
	return fd >= FD_CACHE_BASE;
}

int isatty(int fd)
{
	return is_tty(fd);
}

int _isatty(int fd)
{
	return is_tty(fd);
}

int _isatty_r(struct _reent *r, int fd)
{
	(void)r;
	return is_tty(fd);
}

int _open_r(struct _reent *r, const char *name, int flags, int mode)
{
	(void)mode;
	int for_write = (flags & (O_WRONLY | O_RDWR)) != 0;

	if (!name)
	{
		r->_errno = EINVAL;
		return -1;
	}

	/* Route /save/... to USB/RAM save filesystem */
	if (strncmp(name, "/save/", 6) == 0)
	{
		int h = hs_savefs_open(name + 6, for_write);
		if (h < 0)
		{
			r->_errno = ENOENT;
			return -1;
		}
		return h + FD_SAVE_BASE;
	}

	if (for_write)
	{
		r->_errno = EROFS;
		return -1;
	}

	int ch = hs_ramcache_open(name);
	if (ch >= 0)
		return ch + FD_CACHE_BASE;

#ifdef HS_USB_ASSETS_TEST
	int h = hs_usbassets_open(name);
#else
	int h = hs_iso_open(name);
#endif
	if (h < 0)
	{
		r->_errno = ENOENT;
		return -1;
	}
	return h + FD_ISO_BASE;
}

int _close_r(struct _reent *r, int fd)
{
	(void)r;
	if (is_tty(fd))
		return 0;
	if (is_cache_fd(fd))
		return hs_ramcache_close(fd - FD_CACHE_BASE);
	if (is_save_fd(fd))
		return hs_savefs_close(fd - FD_SAVE_BASE);
#ifdef HS_USB_ASSETS_TEST
	return hs_usbassets_close(fd - FD_ISO_BASE);
#else
	return hs_iso_close(fd - FD_ISO_BASE);
#endif
}

_ssize_t _read_r(struct _reent *r, int fd, void *buf, size_t nbytes)
{
	(void)r;
	if (is_tty(fd))
		return 0;
	if (is_cache_fd(fd))
		return (_ssize_t)hs_ramcache_read(fd - FD_CACHE_BASE, buf, (uint32_t)nbytes);
	if (is_save_fd(fd))
		return (_ssize_t)hs_savefs_read(fd - FD_SAVE_BASE, buf, (uint32_t)nbytes);
#ifdef HS_USB_ASSETS_TEST
	return (_ssize_t)hs_usbassets_read(fd - FD_ISO_BASE, buf, (uint32_t)nbytes);
#else
	return (_ssize_t)hs_iso_read(fd - FD_ISO_BASE, buf, (uint32_t)nbytes);
#endif
}

_ssize_t _write_r(struct _reent *r, int fd, const void *buf, size_t nbytes)
{
	if (is_save_fd(fd))
		return (_ssize_t)hs_savefs_write(fd - FD_SAVE_BASE, buf, (uint32_t)nbytes);

	if (!is_tty(fd))
	{
		r->_errno = EBADF;
		return -1;
	}

	const char *p = (const char *)buf;
	for (size_t i = 0; i < nbytes; i++)
		hs_uart_putc(p[i]);
	return (_ssize_t)nbytes;
}

_off_t _lseek_r(struct _reent *r, int fd, _off_t offset, int whence)
{
	(void)r;
	if (is_tty(fd))
		return (_off_t)-1;
	if (is_cache_fd(fd))
		return (_off_t)hs_ramcache_lseek(fd - FD_CACHE_BASE, (long)offset, whence);
	if (is_save_fd(fd))
		return (_off_t)hs_savefs_lseek(fd - FD_SAVE_BASE, (long)offset, whence);
#ifdef HS_USB_ASSETS_TEST
	return (_off_t)hs_usbassets_lseek(fd - FD_ISO_BASE, (long)offset, whence);
#else
	return (_off_t)hs_iso_lseek(fd - FD_ISO_BASE, (long)offset, whence);
#endif
}

int _fstat_r(struct _reent *r, int fd, struct stat *st)
{
	(void)r;
	memset(st, 0, sizeof(*st));
	if (is_tty(fd))
	{
		st->st_mode = S_IFCHR;
		return 0;
	}
	st->st_mode = S_IFREG;
	st->st_blksize = 2048;
	if (is_cache_fd(fd))
		st->st_size = (off_t)hs_ramcache_size(fd - FD_CACHE_BASE);
	else if (is_save_fd(fd))
		st->st_size = (off_t)hs_savefs_size(fd - FD_SAVE_BASE);
	else
#ifdef HS_USB_ASSETS_TEST
		st->st_size = (off_t)hs_usbassets_size(fd - FD_ISO_BASE);
#else
		st->st_size = (off_t)hs_iso_size(fd - FD_ISO_BASE);
#endif
	return 0;
}

void *_sbrk_r(struct _reent *r, ptrdiff_t incr)
{
	if (s_heap_brk == 0)
		s_heap_brk = ((unsigned int)(uintptr_t)_end + 7u) & ~7u;

	unsigned int prev = s_heap_brk;
	if (incr > 0 && (unsigned int)incr > (HS_HEAP_END - s_heap_brk))
	{
		r->_errno = ENOMEM;
		return (void *)-1;
	}

	s_heap_brk += (unsigned int)incr;
	if (s_heap_brk > s_heap_hi)
		s_heap_hi = s_heap_brk;
	return (void *)(uintptr_t)prev;
}

unsigned int hs_heap_used(void)
{
	unsigned int base = ((unsigned int)(uintptr_t)_end + 7u) & ~7u;
	return (s_heap_brk ? s_heap_brk : base) - base;
}

unsigned int hs_heap_free(void)
{
	unsigned int brk = s_heap_brk ? s_heap_brk : (((unsigned int)(uintptr_t)_end + 7u) & ~7u);
	return HS_HEAP_END - brk;
}

void _exit(int status)
{
	hs_uart_puts("\n[HS EXIT] code=");
	hs_uart_puthex((unsigned int)status);
	hs_uart_puts("\n");
	for (;;) { }
}

int _kill_r(struct _reent *r, int pid, int sig)
{
	(void)pid;
	(void)sig;
	r->_errno = EINVAL;
	return -1;
}

int _getpid_r(struct _reent *r)
{
	(void)r;
	return 1;
}

int mkdir(const char *path, mode_t mode)
{
	(void)path;
	(void)mode;
	return 0;
}

#include <sys/time.h>
#include "hs_timer.h"

int _gettimeofday(struct timeval *tv, void *tz)
{
	(void)tz;
	if (tv)
	{
		uint32_t ms = hs_timer_ms();
		tv->tv_sec  = (time_t)(ms / 1000u);
		tv->tv_usec = (suseconds_t)((ms % 1000u) * 1000u);
	}
	return 0;
}

int gettimeofday(struct timeval *tv, void *tz)
{
	return _gettimeofday(tv, tz);
}
