#ifndef HS_INPUT_H
#define HS_INPUT_H

#include <stdint.h>
#include <stdbool.h>

/* HyperScan controller button bitmasks (raw[0] | (raw[1] << 8)) */
#define HS_BTN_BLUE    0x0001u
#define HS_BTN_START   0x0002u
#define HS_BTN_SELECT  0x0004u
#define HS_BTN_LS      0x0008u
#define HS_BTN_RS      0x0010u
#define HS_BTN_LT      0x0020u
#define HS_BTN_RT      0x0040u
#define HS_BTN_YELLOW  0x2000u
#define HS_BTN_RED     0x4000u
#define HS_BTN_GREEN   0x8000u

#define HS_DPAD_UP     0x01u
#define HS_DPAD_DOWN   0x02u
#define HS_DPAD_LEFT   0x04u
#define HS_DPAD_RIGHT  0x08u

typedef struct
{
	uint16_t buttons;
	uint16_t pressed;
	uint16_t released;
	uint8_t  dpad;
	uint8_t  dpad_pressed;
	int16_t  ax;      /* -128..+127, right positive */
	int16_t  ay;      /* -128..+127, down positive */
	uint8_t  raw[5];
	bool     ok;
} hs_pad_t;

int hs_input_init(void);
int hs_input_poll(void);
bool hs_input_is_idle(void);
void hs_input_wait_idle(uint32_t max_ms);
const hs_pad_t *hs_input_pad(int idx);

/* Check during startup if Red + Green are held on Controller 1 for Christmas mode. */
bool hs_input_check_xmas_boot(void);
bool hs_input_sample_xmas_boot(void);
bool hs_input_xmas_boot_latched(void);

#endif /* HS_INPUT_H */
