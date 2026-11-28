#ifndef HS_SDL_H
#define HS_SDL_H

#include "SDL_types.h"
#include "SDL_endian.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define SDL_VERSION_ATLEAST(X, Y, Z) 0

#define SDL_PRINTF_FORMAT_STRING
#define SDL_PRINTF_VARARG_FUNC(fmtargnumber) __attribute__((format(printf, fmtargnumber, fmtargnumber + 1)))

/* Init flags */
#define SDL_INIT_VIDEO     0x00000020u
#define SDL_INIT_AUDIO     0x00000010u
#define SDL_INIT_JOYSTICK  0x00000200u

#define SDL_DISABLE 0
#define SDL_ENABLE  1
#define SDL_IGNORE  0

#define SDL_RELEASED 0
#define SDL_PRESSED  1

/* Video types */
typedef struct SDL_Rect
{
	int x, y, w, h;
} SDL_Rect;

typedef struct SDL_Color
{
	Uint8 r;
	Uint8 g;
	Uint8 b;
	Uint8 a;
} SDL_Color;

#define SDL_PIXELFORMAT_RGB565 1u
#define SDL_PIXELFORMAT_RGB888 2u

typedef struct SDL_PixelFormat
{
	Uint32 format;
	Uint8  BitsPerPixel;
	Uint8  BytesPerPixel;
} SDL_PixelFormat;

typedef struct SDL_Surface
{
	Uint32           flags;
	SDL_PixelFormat *format;
	int              w;
	int              h;
	int              pitch;
	void            *pixels;
} SDL_Surface;

#define SDL_MUSTLOCK(S) (0)

typedef struct SDL_Window   SDL_Window;
typedef struct SDL_Renderer SDL_Renderer;
typedef struct SDL_Texture  SDL_Texture;

#define SDL_WINDOWPOS_CENTERED       0
#define SDL_WINDOW_RESIZABLE         0x0020u
#define SDL_WINDOW_HIDDEN            0x0008u
#define SDL_WINDOW_FULLSCREEN_DESKTOP 0x1001u
#define SDL_TEXTUREACCESS_STREAMING  1

/* Keyboard scancodes */
typedef enum
{
	SDL_SCANCODE_UNKNOWN = 0,
	SDL_SCANCODE_A = 4,
	SDL_SCANCODE_B = 5,
	SDL_SCANCODE_C = 6,
	SDL_SCANCODE_D = 7,
	SDL_SCANCODE_E = 8,
	SDL_SCANCODE_F = 9,
	SDL_SCANCODE_G = 10,
	SDL_SCANCODE_H = 11,
	SDL_SCANCODE_I = 12,
	SDL_SCANCODE_J = 13,
	SDL_SCANCODE_K = 14,
	SDL_SCANCODE_L = 15,
	SDL_SCANCODE_M = 16,
	SDL_SCANCODE_N = 17,
	SDL_SCANCODE_O = 18,
	SDL_SCANCODE_P = 19,
	SDL_SCANCODE_Q = 20,
	SDL_SCANCODE_R = 21,
	SDL_SCANCODE_S = 22,
	SDL_SCANCODE_T = 23,
	SDL_SCANCODE_U = 24,
	SDL_SCANCODE_V = 25,
	SDL_SCANCODE_W = 26,
	SDL_SCANCODE_X = 27,
	SDL_SCANCODE_Y = 28,
	SDL_SCANCODE_Z = 29,
	SDL_SCANCODE_1 = 30,
	SDL_SCANCODE_2 = 31,
	SDL_SCANCODE_3 = 32,
	SDL_SCANCODE_4 = 33,
	SDL_SCANCODE_5 = 34,
	SDL_SCANCODE_6 = 35,
	SDL_SCANCODE_7 = 36,
	SDL_SCANCODE_8 = 37,
	SDL_SCANCODE_9 = 38,
	SDL_SCANCODE_0 = 39,
	SDL_SCANCODE_RETURN = 40,
	SDL_SCANCODE_ESCAPE = 41,
	SDL_SCANCODE_BACKSPACE = 42,
	SDL_SCANCODE_TAB = 43,
	SDL_SCANCODE_SPACE = 44,
	SDL_SCANCODE_MINUS = 45,
	SDL_SCANCODE_EQUALS = 46,
	SDL_SCANCODE_LEFTBRACKET = 47,
	SDL_SCANCODE_RIGHTBRACKET = 48,
	SDL_SCANCODE_BACKSLASH = 49,
	SDL_SCANCODE_SEMICOLON = 51,
	SDL_SCANCODE_GRAVE = 53,
	SDL_SCANCODE_COMMA = 54,
	SDL_SCANCODE_PERIOD = 55,
	SDL_SCANCODE_SLASH = 56,
	SDL_SCANCODE_CAPSLOCK = 57,
	SDL_SCANCODE_F1 = 58,
	SDL_SCANCODE_F2 = 59,
	SDL_SCANCODE_F3 = 60,
	SDL_SCANCODE_F4 = 61,
	SDL_SCANCODE_F5 = 62,
	SDL_SCANCODE_F6 = 63,
	SDL_SCANCODE_F7 = 64,
	SDL_SCANCODE_F8 = 65,
	SDL_SCANCODE_F9 = 66,
	SDL_SCANCODE_F10 = 67,
	SDL_SCANCODE_F11 = 68,
	SDL_SCANCODE_F12 = 69,
	SDL_SCANCODE_SCROLLLOCK = 71,
	SDL_SCANCODE_INSERT = 73,
	SDL_SCANCODE_HOME = 74,
	SDL_SCANCODE_PAGEUP = 75,
	SDL_SCANCODE_DELETE = 76,
	SDL_SCANCODE_END = 77,
	SDL_SCANCODE_PAGEDOWN = 78,
	SDL_SCANCODE_RIGHT = 79,
	SDL_SCANCODE_LEFT = 80,
	SDL_SCANCODE_DOWN = 81,
	SDL_SCANCODE_UP = 82,
	SDL_SCANCODE_NUMLOCKCLEAR = 83,
	SDL_SCANCODE_KP_ENTER = 88,
	SDL_SCANCODE_KP_1 = 89,
	SDL_SCANCODE_KP_2 = 90,
	SDL_SCANCODE_KP_3 = 91,
	SDL_SCANCODE_KP_4 = 92,
	SDL_SCANCODE_KP_5 = 93,
	SDL_SCANCODE_KP_6 = 94,
	SDL_SCANCODE_KP_7 = 95,
	SDL_SCANCODE_KP_8 = 96,
	SDL_SCANCODE_KP_9 = 97,
	SDL_SCANCODE_KP_0 = 98,
	SDL_SCANCODE_LCTRL = 224,
	SDL_SCANCODE_LSHIFT = 225,
	SDL_SCANCODE_LALT = 226,
	SDL_SCANCODE_RCTRL = 228,
	SDL_SCANCODE_RALT = 230,
	SDL_NUM_SCANCODES = 256
} SDL_Scancode;

typedef Sint32 SDL_Keycode;
#define SDLK_d 'd'
#define SDLK_g 'g'
#define SDLK_l 'l'
#define SDLK_o 'o'
#define SDLK_r 'r'
#define SDLK_s 's'
#define SDLK_RIGHTBRACKET ']'

typedef enum
{
	KMOD_NONE  = 0x0000,
	KMOD_SHIFT = 0x0003,
	KMOD_CTRL  = 0x00C0,
	KMOD_ALT   = 0x0300,
	KMOD_GUI   = 0x0C00
} SDL_Keymod;

typedef struct SDL_Keysym
{
	SDL_Scancode scancode;
	SDL_Keycode  sym;
	Uint16       mod;
} SDL_Keysym;

/* Mouse */
#define SDL_BUTTON(X)       (1u << ((X) - 1))
#define SDL_BUTTON_LEFT     1
#define SDL_BUTTON_MIDDLE   2
#define SDL_BUTTON_RIGHT    3
#define SDL_BUTTON_LMASK    SDL_BUTTON(SDL_BUTTON_LEFT)
#define SDL_BUTTON_MMASK    SDL_BUTTON(SDL_BUTTON_MIDDLE)
#define SDL_BUTTON_RMASK    SDL_BUTTON(SDL_BUTTON_RIGHT)

/* Events */
enum
{
	SDL_QUIT = 0x100,
	SDL_WINDOWEVENT = 0x200,
	SDL_KEYDOWN = 0x300,
	SDL_KEYUP = 0x301,
	SDL_TEXTINPUT = 0x303,
	SDL_MOUSEMOTION = 0x400,
	SDL_MOUSEBUTTONDOWN = 0x401,
	SDL_MOUSEBUTTONUP = 0x402,
};

enum
{
	SDL_WINDOWEVENT_RESIZED = 5,
	SDL_WINDOWEVENT_FOCUS_GAINED = 12,
	SDL_WINDOWEVENT_FOCUS_LOST = 13,
};

typedef struct SDL_WindowEvent
{
	Uint32 type;
	Uint8  event;
} SDL_WindowEvent;

typedef struct SDL_KeyboardEvent
{
	Uint32     type;
	Uint8      state;
	Uint8      repeat;
	SDL_Keysym keysym;
} SDL_KeyboardEvent;

typedef struct SDL_TextInputEvent
{
	Uint32 type;
	char   text[32];
} SDL_TextInputEvent;

typedef struct SDL_MouseMotionEvent
{
	Uint32 type;
	Sint32 x, y;
	Sint32 xrel, yrel;
} SDL_MouseMotionEvent;

typedef struct SDL_MouseButtonEvent
{
	Uint32 type;
	Uint8  button;
	Uint8  state;
	Sint32 x, y;
} SDL_MouseButtonEvent;

typedef union SDL_Event
{
	Uint32               type;
	SDL_WindowEvent      window;
	SDL_KeyboardEvent    key;
	SDL_TextInputEvent   text;
	SDL_MouseMotionEvent motion;
	SDL_MouseButtonEvent button;
} SDL_Event;

/* Audio */
typedef Uint32 SDL_AudioDeviceID;
typedef Uint16 SDL_AudioFormat;
typedef void (*SDL_AudioCallback)(void *userdata, Uint8 *stream, int len);

#define AUDIO_S8     0x8008u
#define AUDIO_S16SYS 0x8010u

#define SDL_AUDIO_ALLOW_FREQUENCY_CHANGE 0x00000001
#define SDL_AUDIO_ALLOW_SAMPLES_CHANGE   0x00000008

typedef struct SDL_AudioSpec
{
	int               freq;
	SDL_AudioFormat   format;
	Uint8             channels;
	Uint16            samples;
	SDL_AudioCallback callback;
	void             *userdata;
} SDL_AudioSpec;

typedef struct SDL_AudioCVT
{
	int             needed;
	SDL_AudioFormat src_format;
	SDL_AudioFormat dst_format;
	Uint8          *buf;
	int             len;
	int             len_cvt;
	int             len_mult;
	int             src_rate;
	int             dst_rate;
} SDL_AudioCVT;

/* Joystick */
typedef struct SDL_Joystick SDL_Joystick;

#define SDL_HAT_CENTERED 0x00
#define SDL_HAT_UP       0x01
#define SDL_HAT_RIGHT    0x02
#define SDL_HAT_DOWN     0x04
#define SDL_HAT_LEFT     0x08

/* Logging */
enum
{
	SDL_LOG_CATEGORY_APPLICATION = 0
};

typedef enum
{
	SDL_LOG_PRIORITY_VERBOSE = 1,
	SDL_LOG_PRIORITY_DEBUG,
	SDL_LOG_PRIORITY_INFO,
	SDL_LOG_PRIORITY_WARN,
	SDL_LOG_PRIORITY_ERROR,
	SDL_LOG_PRIORITY_CRITICAL
} SDL_LogPriority;

typedef void (*SDL_LogOutputFunction)(void *userdata, int category, SDL_LogPriority priority, const char *message);

#define SDL_MESSAGEBOX_ERROR 0x00000010u
#define SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE "SDL_MOUSE_RELATIVE_SYSTEM_SCALE"

/* Core & Timing */
int         SDL_Init(Uint32 flags);
int         SDL_InitSubSystem(Uint32 flags);
void        SDL_QuitSubSystem(Uint32 flags);
void        SDL_Quit(void);
const char *SDL_GetError(void);
Uint32      SDL_GetTicks(void);
void        SDL_Delay(Uint32 ms);
char       *SDL_GetBasePath(void);
void        SDL_free(void *mem);
size_t      SDL_strlcpy(char *dst, const char *src, size_t maxlen);
SDL_bool    SDL_SetHint(const char *name, const char *value);

/* Surfaces & Video stubs */
SDL_Surface     *SDL_CreateRGBSurface(Uint32 flags, int width, int height, int depth, Uint32 Rmask, Uint32 Gmask, Uint32 Bmask, Uint32 Amask);
void             SDL_FreeSurface(SDL_Surface *surface);
int              SDL_FillRect(SDL_Surface *dst, const SDL_Rect *rect, Uint32 color);
int              SDL_BlitSurface(SDL_Surface *src, const SDL_Rect *srcrect, SDL_Surface *dst, SDL_Rect *dstrect);
SDL_PixelFormat *SDL_AllocFormat(Uint32 pixel_format);
void             SDL_FreeFormat(SDL_PixelFormat *format);
Uint32           SDL_MapRGB(const SDL_PixelFormat *format, Uint8 r, Uint8 g, Uint8 b);
const char      *SDL_GetPixelFormatName(Uint32 format);

SDL_Window   *SDL_CreateWindow(const char *title, int x, int y, int w, int h, Uint32 flags);
void          SDL_DestroyWindow(SDL_Window *window);
void          SDL_ShowWindow(SDL_Window *window);
int           SDL_GetNumVideoDisplays(void);
int           SDL_GetWindowDisplayIndex(SDL_Window *window);
void          SDL_GetWindowSize(SDL_Window *window, int *w, int *h);
void          SDL_SetWindowSize(SDL_Window *window, int w, int h);
void          SDL_SetWindowPosition(SDL_Window *window, int x, int y);
int           SDL_GetDisplayBounds(int displayIndex, SDL_Rect *rect);
int           SDL_SetWindowFullscreen(SDL_Window *window, Uint32 flags);

SDL_Renderer *SDL_CreateRenderer(SDL_Window *window, int index, Uint32 flags);
void          SDL_DestroyRenderer(SDL_Renderer *renderer);
int           SDL_SetRenderDrawColor(SDL_Renderer *renderer, Uint8 r, Uint8 g, Uint8 b, Uint8 a);
int           SDL_RenderClear(SDL_Renderer *renderer);
int           SDL_RenderCopy(SDL_Renderer *renderer, SDL_Texture *texture, const SDL_Rect *srcrect, const SDL_Rect *dstrect);
void          SDL_RenderPresent(SDL_Renderer *renderer);
int           SDL_RenderFlush(SDL_Renderer *renderer);

SDL_Texture  *SDL_CreateTexture(SDL_Renderer *renderer, Uint32 format, int access, int w, int h);
void          SDL_DestroyTexture(SDL_Texture *texture);
int           SDL_QueryTexture(SDL_Texture *texture, Uint32 *format, int *access, int *w, int *h);
int           SDL_LockTexture(SDL_Texture *texture, const SDL_Rect *rect, void **pixels, int *pitch);
void          SDL_UnlockTexture(SDL_Texture *texture);

/* Input & Events */
int          SDL_PollEvent(SDL_Event *event);
int          SDL_PushEvent(SDL_Event *event);
void         SDL_StartTextInput(void);
void         SDL_StopTextInput(void);
int          SDL_ShowCursor(int toggle);
int          SDL_SetRelativeMouseMode(SDL_bool enabled);
SDL_Scancode SDL_GetScancodeFromName(const char *name);
const char  *SDL_GetScancodeName(SDL_Scancode scancode);

/* Joysticks */
int           SDL_NumJoysticks(void);
SDL_Joystick *SDL_JoystickOpen(int device_index);
void          SDL_JoystickClose(SDL_Joystick *joystick);
const char   *SDL_JoystickName(SDL_Joystick *joystick);
int           SDL_JoystickNumAxes(SDL_Joystick *joystick);
int           SDL_JoystickNumButtons(SDL_Joystick *joystick);
int           SDL_JoystickNumHats(SDL_Joystick *joystick);
void          SDL_JoystickUpdate(void);
int           SDL_JoystickEventState(int state);
Sint16        SDL_JoystickGetAxis(SDL_Joystick *joystick, int axis);
Uint8         SDL_JoystickGetButton(SDL_Joystick *joystick, int button);
Uint8         SDL_JoystickGetHat(SDL_Joystick *joystick, int hat);

/* Audio */
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *device, int iscapture, const SDL_AudioSpec *desired, SDL_AudioSpec *obtained, int allowed_changes);
void              SDL_CloseAudioDevice(SDL_AudioDeviceID dev);
void              SDL_PauseAudioDevice(SDL_AudioDeviceID dev, int pause_on);
void              SDL_LockAudioDevice(SDL_AudioDeviceID dev);
void              SDL_UnlockAudioDevice(SDL_AudioDeviceID dev);
int               SDL_BuildAudioCVT(SDL_AudioCVT *cvt, SDL_AudioFormat src_format, Uint8 src_channels, int src_rate, SDL_AudioFormat dst_format, Uint8 dst_channels, int dst_rate);
int               SDL_ConvertAudio(SDL_AudioCVT *cvt);

/* Logging & MessageBox */
void SDL_LogSetPriority(int category, SDL_LogPriority priority);
void SDL_LogGetOutputFunction(SDL_LogOutputFunction *callback, void **userdata);
void SDL_Log(const char *fmt, ...) SDL_PRINTF_VARARG_FUNC(1);
void SDL_LogDebug(int category, const char *fmt, ...) SDL_PRINTF_VARARG_FUNC(2);
void SDL_LogWarn(int category, const char *fmt, ...) SDL_PRINTF_VARARG_FUNC(2);
void SDL_LogError(int category, const char *fmt, ...) SDL_PRINTF_VARARG_FUNC(2);
int  SDL_ShowSimpleMessageBox(Uint32 flags, const char *title, const char *message, SDL_Window *window);

/* HyperScan platform hooks exposed for OpenTyrian */
void hs_sdl_set_ingame(int ingame);
int  hs_sdl_consume_quicksave_hotkey(void);
int  hs_sdl_consume_quickload_hotkey(void);
int  hs_sdl_has_quicksave_hotkey(void);

#endif /* HS_SDL_H */
