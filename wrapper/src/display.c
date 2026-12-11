/* The game's window.

   gof_f.exe has two modes (WinMain FUN_00407b90, device set-up FUN_0048f6f0):
   - full screen when GameSettings\Width is not 0: Width x Width*3/4, a display mode of that size (4:3 only);
   - a window otherwise: CreateWindowExA(WS_OVERLAPPEDWINDOW, PosX, PosY, SizeX, SizeY), RenderWare opened at its
     client area's size, a windowed device with a back buffer of that size. Any size, any shape.
   config.c always asks for the window (Width 0) of our size. Here:
   [display] mode=borderless (default): the window has no border and covers the monitor; the game draws at the
   monitor's resolution. No display mode change, Alt+Tab is instant.
   [display] mode=window: a normal window whose client area is width x height (default 5/6 of the monitor).
   The device set-up moves the window to the monitor's corner at the back buffer's size (SetWindowPos): our window
   procedure keeps its own place instead. In borderless mode the cursor is hidden over the window, as in the game's
   own full screen (its window class has no cursor there).
   Tests in the background (test.c): a framed window (GOF_TEST_FULLSCREEN=1: borderless over the monitor) behind the
   others, never activated. */
#include "port.h"
#include "log.h"

DisplaySettings g_display;

static HWND g_wnd;
static WNDPROC g_wndproc;
static const char CLASS[] = "GobletOfFireMainWndClass";

static RECT monitor_rect(HWND w, BOOL work)
{
    MONITORINFO mi = { sizeof mi };
    HMONITOR m = w ? MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY) : MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    GetMonitorInfoA(m, &mi);
    return work ? mi.rcWork : mi.rcMonitor;
}

static BOOL borderless(void) { return g_display.mode == MODE_BORDERLESS; }

static DWORD window_style(void)
{
    return borderless() ? WS_POPUP : WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
}

/* The window's outer rectangle: the monitor, or a frame around width x height in the middle of the work area. */
static RECT window_rect(HWND w)
{
    if (borderless()) return monitor_rect(w, FALSE);
    RECT work = monitor_rect(w, TRUE), r = { 0, 0, g_display.width, g_display.height };
    AdjustWindowRectEx(&r, window_style(), FALSE, 0);
    int ow = r.right - r.left, oh = r.bottom - r.top;
    int x = work.left + max(0, (int)(work.right - work.left - ow) / 2), y = work.top + max(0, (int)(work.bottom - work.top - oh) / 2);
    SetRect(&r, x, y, x + ow, y + oh);
    return r;
}

BOOL display_active(void)
{
    return g_test_background || (g_wnd && GetForegroundWindow() == g_wnd);
}

static LRESULT CALLBACK wndproc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_WINDOWPOSCHANGING: {        /* the game moves its window to the monitor's corner: ours instead */
        WINDOWPOS *p = (WINDOWPOS *)lp;
        RECT r = window_rect(w);
        if (borderless()) {
            p->x = r.left;
            p->y = r.top;
            p->cx = r.right - r.left;
            p->cy = r.bottom - r.top;
            p->flags &= ~(SWP_NOMOVE | SWP_NOSIZE);
        } else if (!(p->flags & SWP_NOSIZE)) {     /* in a window: moves are the player's, sizes ours */
            p->cx = r.right - r.left;
            p->cy = r.bottom - r.top;
            if (!(p->flags & SWP_NOMOVE)) {
                p->x = r.left;
                p->y = r.top;
            }
        }
        break;
    }
    case WM_SETCURSOR:
        if (borderless() && LOWORD(lp) == HTCLIENT) {
            SetCursor(NULL);
            return TRUE;
        }
        break;
    case WM_ERASEBKGND: {
        RECT c;
        GetClientRect(w, &c);
        FillRect((HDC)wp, &c, GetStockObject(BLACK_BRUSH));
        return 1;
    }
    case WM_DESTROY:
        log_line("display: the game's window is destroyed");
        g_wnd = NULL;
        break;
    }
    return CallWindowProcA(g_wndproc, w, msg, wp, lp);
}

static HWND WINAPI my_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR name, DWORD style, int x, int y, int w, int h,
                                      HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    BOOL ours = HIWORD(cls) && !lstrcmpA(cls, CLASS);
    if (ours) {
        RECT r = window_rect(NULL);
        style = window_style();
        ex &= ~(WS_EX_TOPMOST | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE);
        if (g_test_background) ex |= WS_EX_NOACTIVATE;
        x = r.left;
        y = r.top;
        w = r.right - r.left;
        h = r.bottom - r.top;
    }
    HWND hwnd = CreateWindowExA(ex, cls, name, style, x, y, w, h, parent, menu, inst, param);
    if (ours && hwnd) {
        g_wnd = hwnd;
        g_wndproc = (WNDPROC)SetWindowLongPtrA(hwnd, GWLP_WNDPROC, (LONG_PTR)wndproc);
        RECT c;
        GetClientRect(hwnd, &c);
        log_line("display: window %p %s, %dx%d at %d,%d, client %ldx%ld", hwnd, borderless() ? "borderless" : "framed",
                 w, h, x, y, c.right, c.bottom);
        test_window(hwnd);
    }
    return hwnd;
}

/* The game's window class: a black background and the game's icon. */
static ATOM WINAPI my_RegisterClassA(const WNDCLASSA *wc)
{
    WNDCLASSA c = *wc;
    if (HIWORD(c.lpszClassName) && !lstrcmpA(c.lpszClassName, CLASS)) {
        c.hbrBackground = GetStockObject(BLACK_BRUSH);
        if (!c.hIcon) c.hIcon = LoadIconA(GetModuleHandleA(NULL), MAKEINTRESOURCEA(1));
    }
    return RegisterClassA(&c);
}

void display_hook(HMODULE mod)
{
    hook_iat(mod, "user32.dll", "CreateWindowExA", my_CreateWindowExA, NULL);
    hook_iat(mod, "user32.dll", "RegisterClassA", my_RegisterClassA, NULL);
}

HWND display_window(void) { return g_wnd; }

/* [display] max_fps: a waitable high-resolution timer before each Present. */
void display_frame_limit(void)
{
    static LARGE_INTEGER freq, next;
    static HANDLE timer;
    if (g_display.max_fps <= 0) return;
    if (!freq.QuadPart) {
        QueryPerformanceFrequency(&freq);
        timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    }
    LONGLONG period = freq.QuadPart / g_display.max_fps;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (!next.QuadPart || now.QuadPart - next.QuadPart > period * 4) next = now;
    LONGLONG wait = next.QuadPart - now.QuadPart;
    if (wait > 0) {
        if (timer) {
            LARGE_INTEGER due;
            due.QuadPart = -(wait * 10000000 / freq.QuadPart);
            SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE);
            WaitForSingleObject(timer, INFINITE);
        } else Sleep((DWORD)(wait * 1000 / freq.QuadPart));
    }
    next.QuadPart += period;
}

/* Settings, and the resolution. */
void display_init(void)
{
    char mode[32];
    GetPrivateProfileStringA("display", "mode", "borderless", mode, sizeof mode, g_ini);
    g_display.mode = !lstrcmpiA(mode, "window") ? MODE_WINDOW : MODE_BORDERLESS;
    g_display.vsync = ini_int("display", "vsync", 1);
    g_display.max_fps = ini_int("display", "max_fps", 60);
    g_display.anisotropy = ini_int("display", "anisotropy", 16);
    g_display.msaa = ini_int("display", "antialiasing", 0);
    char ui[32];
    GetPrivateProfileStringA("display", "ui", "4:3", ui, sizeof ui, g_ini);
    g_display.ui_43 = lstrcmpiA(ui, "stretch") != 0;

    RECT m = monitor_rect(NULL, FALSE), work = monitor_rect(NULL, TRUE);
    int mw = m.right - m.left, mh = m.bottom - m.top;
    int w = ini_int("display", "width", 0), h = ini_int("display", "height", 0);
    if (g_test_background && !env_on("GOF_TEST_FULLSCREEN")) g_display.mode = MODE_WINDOW;   /* tests: a window */
    if (borderless()) {
        w = mw;
        h = mh;
    } else if (w < 640 || h < 480) {
        w = (work.right - work.left) * 5 / 6;
        h = (work.bottom - work.top) * 5 / 6;
    }
    g_display.width = w & ~1;
    g_display.height = h & ~1;
    log_line("display: monitor %dx%d, mode %s, resolution %dx%d, vsync %d, max_fps %d, anisotropy %d, antialiasing %d, ui %s",
             mw, mh, borderless() ? "borderless" : "window", g_display.width, g_display.height, g_display.vsync,
             g_display.max_fps, g_display.anisotropy, g_display.msaa, g_display.ui_43 ? "4:3" : "stretch");
}
