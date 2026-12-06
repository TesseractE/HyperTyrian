#ifndef HS_NAME_ENTRY_H
#define HS_NAME_ENTRY_H

#include <stdbool.h>
#include <stddef.h>

typedef struct
{
	const char *title;        /* Optional top screen title (NULL for Save Game modal overlay) */
	const char *subtitle;     /* Optional subtitle under title (NULL for Save Game modal) */
	const char *prompt;       /* Dialog header left text (e.g. "Enter your name:") */
	const char *right_info;   /* Dialog header right text (e.g. "SCORE: 48200" or levelName) */
	const char *initial_text; /* Initial text to prefill (e.g. last Arcade name, or "" for blank save) */
	size_t      max_len;      /* Max characters (14 for Save Game, 16 for High Score) */
	bool        is_highscore; /* true: full High Score backdrop + fade-in + music check */
	bool        fade_in;      /* true: fade palette in on first rendered frame */
} hs_name_entry_opts_t;

/*
 * Native Mattel HyperScan Vertical Tumbler (slot-wheel) name entry dialog.
 * Writes the trimmed, null-terminated result into out_buf (capacity out_size).
 * Returns true if confirmed (START), false if cancelled (BLUE).
 */
bool hs_name_entry(const hs_name_entry_opts_t *opts, char *out_buf, size_t out_size);

/* Synchronize hs_sdl button/dpad edge state and flush queued SDL events after modal dialogs. */
void hs_sdl_sync_buttons(void);

#endif /* HS_NAME_ENTRY_H */
