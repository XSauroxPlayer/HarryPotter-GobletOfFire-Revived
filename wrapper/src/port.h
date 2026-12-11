#pragma once
#include <windows.h>

/* Folders and files, without a trailing backslash. */
extern char g_game[MAX_PATH];       /* the game folder (gof_f.exe) */
extern char g_ini[MAX_PATH];        /* <game>\GoFRevived.ini: the port's settings */

/* Replaces mod's import of dll!fn; FALSE if mod does not import it. */
BOOL hook_iat(HMODULE mod, const char *dll, const char *fn, void *repl, void **orig);
int ini_int(const char *section, const char *key, int def);
BOOL env_on(const char *name);      /* an environment variable set to something other than 0 */

void registry_init(void);           /* registry.c: the game's registry keys in registry.ini */
void registry_hook(HMODULE mod);
void *registry_proc(const char *name);
void registry_put(const char *key, const char *name, DWORD type, const void *data, DWORD size, BOOL only_new);
BOOL registry_get(const char *key, const char *name, void *data, DWORD size);

/* display.c: the game's window */
enum { MODE_BORDERLESS, MODE_WINDOW };
typedef struct {
    int mode, vsync, max_fps, anisotropy, msaa;
    BOOL ui_43;     /* menus and HUD in a 4:3 box in the middle (else stretched over the width) */
    int width, height;                  /* the game's resolution (its window's client area in window mode) */
} DisplaySettings;
extern DisplaySettings g_display;
void display_init(void);            /* settings and the resolution */
void display_hook(HMODULE mod);     /* the game's window: RegisterClassA, CreateWindowExA */
HWND display_window(void);          /* the game's main window, once made */
void display_frame_limit(void);     /* [display] max_fps: called before each Present */
BOOL display_active(void);          /* the game's window is the foreground window (tests: always) */

void config_init(void);             /* config.c: the game's settings in the registry (registry.ini), before it reads them */

void *d3d9_wrap(void *d3d9);        /* d3d9.c: hooks on the game's IDirect3D9 and its device */
void frames_capture(void *dev9, void *surface9);   /* frames.c: GOF_FRAMES */

/* dinput8.c: the game's DirectInput 8 (keyboard, mouse, XInput pads) */
HRESULT WINAPI port_DirectInput8Create(HINSTANCE inst, DWORD version, REFIID iid, void **out, void *outer);
void input_init(void);
void input_mouse_move(int dx, int dy);  /* tests: movement and buttons as if from the mouse */
void input_mouse_button(int button, BOOL down);
void input_mouse_wheel(int delta);

/* test.c: background test runs (GOF_TEST_BACKGROUND=1, GOF_TEST_MUTE=1, GOF_INPUT=...) */
extern BOOL g_test_background;
void test_init(void);
void test_hook(HMODULE mod);
void test_window(HWND w);           /* the game's main window exists: the test input may start */
BOOL test_key(int vk);              /* a key the test holds down */
extern volatile LONG g_test_pad[8]; /* the test's pad: buttons (XINPUT_GAMEPAD_*), lx, ly, rx, ry, lt, rt; [7] != 0: in use */

void watchdog_init(void);           /* watchdog.c: GOF_WATCHDOG, where the main thread hangs, every exception */
void watchdog_frame(void);
