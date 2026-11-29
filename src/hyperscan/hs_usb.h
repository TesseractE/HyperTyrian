#ifndef HS_USB_H
#define HS_USB_H

#include <stdbool.h>
#include <stdint.h>

/*
 * HyperScan USB Save Storage + RAM Fallback Backing Store
 *
 * The USB port is used EXCLUSIVELY for reading/writing persistent save files
 * (TYRIAN.SAV, TYRIAN.CFG, HYPRRFID.DAT) to an external FAT32 flash drive.
 * All game code and data load from the CD/DVD.
 *
 * When no USB flash drive is connected (or in emulators without USB host emulation),
 * all save files seamlessly operate in working RAM without blocking or hanging.
 */

void hs_usb_init(void);
bool hs_usb_available(void);
bool hs_usb_retry_mount(void);

/* Virtual save filesystem used by hs_syscalls.c for /save/<filename> */
int  hs_savefs_open(const char *path, int for_write);
int  hs_savefs_close(int handle);
int  hs_savefs_read(int handle, void *buf, uint32_t len);
int  hs_savefs_write(int handle, const void *buf, uint32_t len);
long hs_savefs_lseek(int handle, long offset, int whence);
uint32_t hs_savefs_size(int handle);

/* Explicit USB sync (flushes all dirty RAM save buffers to USB if mounted). */
bool hs_usb_sync_all(void);

/* Defer synchronous USB flush on close (used for auto-backup LAST LEVEL at mission start). */
void hs_usb_set_defer_flush(bool defer);

#ifdef HS_USB_ASSETS_TEST
/* Optional USB-only test build: read Tyrian 2000 data files from FAT32 USB
 * (/apps/HYPRTYR/, /TYRIAN/, or /) so testers can iterate without burning CD-Rs. */
int      hs_usbassets_open(const char *path);
int      hs_usbassets_close(int handle);
int      hs_usbassets_read(int handle, void *buf, uint32_t len);
long     hs_usbassets_lseek(int handle, long offset, int whence);
uint32_t hs_usbassets_size(int handle);
#endif

#endif /* HS_USB_H */
