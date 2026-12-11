/* The game's DirectInput 8: ours, for the keyboard, the mouse and the pads.

   gof_f.exe (FUN_006282ac) calls DirectInput8Create for IDirectInput8A and EnumDevices(DI8DEVCLASS_ALL); its
   callback (FUN_0062819d) makes a device for the first mouse (type 0x12), the first keyboard (0x13) and every
   joystick or pad (0x14..0x18), each with SetDataFormat, SetCooperativeLevel(window, exclusive | foreground) and
   Acquire. Each frame it reads them whole with GetDeviceState: the keyboard's 256 keys (FUN_00628914), the mouse
   (DIMOUSESTATE2), the pads after Poll (DIJOYSTATE2: X/Y/Z, Rx/Ry/Rz, sliders, POVs and buttons, FUN_006290e6).
   A pad's buttons mean what the game's table for its product GUID says (FUN_0044fbb0: Software\EA Games\Harry
   Potter and the Goblet of Fire\Controllers in the registry, else the table in the exe at 0x75eb10).

   Windows' DirectInput records every program that uses it in the registry
   (HKCU\System\CurrentControlSet\Control\MediaProperties\PrivateProperties\DirectInput) and knows nothing of the
   triggers of today's pads. Here:
   - the keyboard: GetAsyncKeyState, only while the game's window is the foreground window (tests: test_key);
   - the mouse: Raw Input caught in the game's window procedure (only while it has the focus);
   - the pads: XInput (Xbox and compatible pads, up to 4), each shown as the PlayStation 2 USB adapter of the
     game's table ({88660925-0000-0000-0000-504944564944}: Tr Ci Cr Sq L2 R2 L1 R1 St Se L3 R3). Y triangle,
     B circle, A cross, X square, LT L2, RT R2, LB L1, RB R1, Start, Back select, the sticks' clicks L3 R3; the left
     stick X/Y, the right stick Z/Rz, the d-pad the POV. Tests drive pad 0 through g_test_pad. */
#define DIRECTINPUT_VERSION 0x0800
#include "port.h"
#include "log.h"
#include <dinput.h>
#include <xinput.h>
#include <stdlib.h>

enum { KIND_KEYBOARD, KIND_MOUSE, KIND_PAD };
#define MAX_PADS 4

typedef struct {
    IDirectInputDevice8A iface;
    LONG ref;
    int kind, pad;                  /* pad: XInput user index */
    BOOL acquired;
    DIMOUSESTATE2 mouse;            /* the mouse: movement since the last read */
} Device;

static CRITICAL_SECTION g_lock;
static Device *g_mouse;
static HWND g_hwnd;
static WNDPROC g_prev_proc;
static BYTE g_dik_vk[256];          /* DIK_* -> virtual key */
static DWORD (WINAPI *p_XInputGetState)(DWORD, XINPUT_STATE *);

/* {88660925-0000-0000-0000-504944564944}: VID 0925 PID 8866 */
static const GUID PAD_PRODUCT = { 0x88660925, 0, 0, { 0, 0, 'P', 'I', 'D', 'V', 'I', 'D' } };
/* our pads' instances: {474f4600+n-...} */
static GUID pad_instance(int n) { GUID g = { 0x474f4600 + n, 0x6f47, 0x4652, { 'R', 'e', 'v', 'i', 'v', 'e', 'd', 0 } }; return g; }

static int pad_of(REFGUID g)
{
    for (int i = 0; i < MAX_PADS; i++) {
        GUID p = pad_instance(i);
        if (IsEqualGUID(g, &p)) return i;
    }
    return -1;
}

/* ---- the mouse: Raw Input ---- */

void input_mouse_move(int dx, int dy)
{
    EnterCriticalSection(&g_lock);
    if (g_mouse && g_mouse->acquired) {
        g_mouse->mouse.lX += dx;
        g_mouse->mouse.lY += dy;
    }
    LeaveCriticalSection(&g_lock);
}

void input_mouse_button(int button, BOOL down)
{
    EnterCriticalSection(&g_lock);
    if (g_mouse && g_mouse->acquired && button >= 0 && button < 8) g_mouse->mouse.rgbButtons[button] = down ? 0x80 : 0;
    LeaveCriticalSection(&g_lock);
}

void input_mouse_wheel(int delta)
{
    EnterCriticalSection(&g_lock);
    if (g_mouse && g_mouse->acquired) g_mouse->mouse.lZ += delta;
    LeaveCriticalSection(&g_lock);
}

static void raw_input(HRAWINPUT h)
{
    RAWINPUT ri;
    UINT size = sizeof ri;
    if (g_test_background) return;
    if (GetRawInputData(h, RID_INPUT, &ri, &size, sizeof ri.header) == (UINT)-1 || ri.header.dwType != RIM_TYPEMOUSE)
        return;
    const RAWMOUSE *m = &ri.data.mouse;
    if (m->usFlags & MOUSE_MOVE_ABSOLUTE) {
        /* remote desktops and tablets: positions in 0..65535 of the screen (or the virtual desktop) */
        static LONG lx = -1, ly = -1;
        BOOL virt = (m->usFlags & MOUSE_VIRTUAL_DESKTOP) != 0;
        int w = GetSystemMetrics(virt ? SM_CXVIRTUALSCREEN : SM_CXSCREEN);
        int hgt = GetSystemMetrics(virt ? SM_CYVIRTUALSCREEN : SM_CYSCREEN);
        LONG x = MulDiv(m->lLastX, w, 65535), y = MulDiv(m->lLastY, hgt, 65535);
        if (lx >= 0) input_mouse_move(x - lx, y - ly);
        lx = x;
        ly = y;
    } else input_mouse_move(m->lLastX, m->lLastY);
    static const USHORT down[5] = { RI_MOUSE_BUTTON_1_DOWN, RI_MOUSE_BUTTON_2_DOWN, RI_MOUSE_BUTTON_3_DOWN,
                                    RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_5_DOWN };
    for (int i = 0; i < 5; i++) {
        if (m->usButtonFlags & down[i]) input_mouse_button(i, TRUE);
        if (m->usButtonFlags & (down[i] << 1)) input_mouse_button(i, FALSE);
    }
    if (m->usButtonFlags & RI_MOUSE_WHEEL) input_mouse_wheel((SHORT)m->usButtonData);
}

static LRESULT CALLBACK input_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_INPUT) raw_input((HRAWINPUT)lp);
    return CallWindowProcA(g_prev_proc, w, msg, wp, lp);
}

static void watch_window(HWND w)
{
    if (!w || w == g_hwnd) return;
    if (g_hwnd && g_prev_proc && (WNDPROC)GetWindowLongPtrA(g_hwnd, GWLP_WNDPROC) == input_proc)
        SetWindowLongPtrA(g_hwnd, GWLP_WNDPROC, (LONG_PTR)g_prev_proc);
    g_hwnd = w;
    g_prev_proc = (WNDPROC)SetWindowLongPtrA(w, GWLP_WNDPROC, (LONG_PTR)input_proc);
    RAWINPUTDEVICE rid = { 1, 2, 0, w };    /* generic desktop, mouse: only while the window has the focus */
    if (!RegisterRawInputDevices(&rid, 1, sizeof rid)) log_line("input: RegisterRawInputDevices failed: %lu", GetLastError());
    log_line("input: the mouse is read from window %p", w);
}

/* ---- the pads: XInput ---- */

static BOOL pad_state(int n, XINPUT_GAMEPAD *g)
{
    ZeroMemory(g, sizeof *g);
    if (g_test_background) {            /* tests: only the test's pad, never the pads of the person at the PC */
        if (n != 0 || !g_test_pad[7]) return FALSE;
        g->wButtons = (WORD)g_test_pad[0];
        g->sThumbLX = (SHORT)g_test_pad[1];
        g->sThumbLY = (SHORT)g_test_pad[2];
        g->sThumbRX = (SHORT)g_test_pad[3];
        g->sThumbRY = (SHORT)g_test_pad[4];
        g->bLeftTrigger = (BYTE)g_test_pad[5];
        g->bRightTrigger = (BYTE)g_test_pad[6];
        return TRUE;
    }
    XINPUT_STATE s;
    if (n < 0 || !p_XInputGetState || p_XInputGetState(n, &s) != ERROR_SUCCESS) return FALSE;
    *g = s.Gamepad;
    return TRUE;
}

static BOOL pad_connected(int n)
{
    XINPUT_GAMEPAD g;
    return pad_state(n, &g);
}

/* XInput's -32768..32767 (up positive) -> DirectInput's 0..65535 (down positive), with a dead zone */
static LONG axis(SHORT v, BOOL flip, int dead)
{
    int x = flip ? -(int)v - 1 : v;
    if (x > -dead && x < dead) x = 0;
    return (LONG)(x + 32768) > 65535 ? 65535 : (LONG)(x + 32768);
}

/* pad n's state as DIJOYSTATE2 (n < 0: at rest) */
static void pad_read(int n, DIJOYSTATE2 *js)
{
    XINPUT_GAMEPAD g;
    ZeroMemory(js, sizeof *js);
    for (int i = 0; i < 4; i++) js->rgdwPOV[i] = (DWORD)-1;
    js->lX = js->lY = js->lZ = js->lRz = js->lRx = js->lRy = 32767;
    if (!pad_state(n, &g)) return;
    js->lX = axis(g.sThumbLX, FALSE, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
    js->lY = axis(g.sThumbLY, TRUE, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
    js->lZ = axis(g.sThumbRX, FALSE, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
    js->lRz = axis(g.sThumbRY, TRUE, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
    static const WORD buttons[12] = {
        XINPUT_GAMEPAD_Y, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_X, 0, 0, XINPUT_GAMEPAD_LEFT_SHOULDER,
        XINPUT_GAMEPAD_RIGHT_SHOULDER, XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_LEFT_THUMB,
        XINPUT_GAMEPAD_RIGHT_THUMB,
    };
    for (int i = 0; i < 12; i++) js->rgbButtons[i] = (g.wButtons & buttons[i]) ? 0x80 : 0;
    js->rgbButtons[4] = g.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ? 0x80 : 0;
    js->rgbButtons[5] = g.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ? 0x80 : 0;
    BOOL up = (g.wButtons & XINPUT_GAMEPAD_DPAD_UP) != 0, down = (g.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) != 0;
    BOOL left = (g.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) != 0, right = (g.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT) != 0;
    int dx = right - left, dy = down - up;
    if (dx || dy) {
        static const DWORD pov[3][3] = { { 31500, 27000, 22500 }, { 0, (DWORD)-1, 18000 }, { 4500, 9000, 13500 } };
        js->rgdwPOV[0] = pov[dx + 1][dy + 1];
    }
}

/* ---- the keyboard ---- */

static void keyboard_read(BYTE *keys)
{
    ZeroMemory(keys, 256);
    BOOL active = display_active();
    for (int dik = 1; dik < 256; dik++) {
        int vk = g_dik_vk[dik];
        if (!vk) continue;
        BOOL down = g_test_background ? test_key(vk) : active && (GetAsyncKeyState(vk) & 0x8000);
        if (down) keys[dik] = 0x80;
    }
}

static void keyboard_map(void)
{
    for (int dik = 1; dik < 256; dik++) {
        UINT sc = dik & 0x7f, ext = dik & 0x80;
        UINT vk = MapVirtualKeyW(ext ? 0xe000 | sc : sc, MAPVK_VSC_TO_VK_EX);
        g_dik_vk[dik] = (BYTE)vk;
    }
    /* keys whose scan codes Windows maps otherwise */
    g_dik_vk[DIK_NUMLOCK] = VK_NUMLOCK;
    g_dik_vk[DIK_PAUSE] = VK_PAUSE;
    g_dik_vk[DIK_LWIN] = 0;             /* never the game's */
    g_dik_vk[DIK_RWIN] = 0;
    g_dik_vk[DIK_APPS] = 0;
}

/* ---- IDirectInputDevice8A ---- */

#define DEV(This) ((Device *)(This))
static const char *kind_name(int k) { return k == KIND_KEYBOARD ? "keyboard" : k == KIND_MOUSE ? "mouse" : "pad"; }

static HRESULT WINAPI dev_QueryInterface(IDirectInputDevice8A *This, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDirectInputDevice8A)) {
        *out = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI dev_AddRef(IDirectInputDevice8A *This) { return InterlockedIncrement(&DEV(This)->ref); }

static ULONG WINAPI dev_Release(IDirectInputDevice8A *This)
{
    LONG r = InterlockedDecrement(&DEV(This)->ref);
    if (!r) {
        EnterCriticalSection(&g_lock);
        if (g_mouse == DEV(This)) g_mouse = NULL;
        LeaveCriticalSection(&g_lock);
        free(This);
    }
    return r;
}

static DWORD dev_type(int kind)
{
    return kind == KIND_KEYBOARD ? DI8DEVTYPE_KEYBOARD | (DI8DEVTYPEKEYBOARD_PCENH << 8)
         : kind == KIND_MOUSE ? DI8DEVTYPE_MOUSE | (DI8DEVTYPEMOUSE_UNKNOWN << 8)
         : DI8DEVTYPE_GAMEPAD | (DI8DEVTYPEGAMEPAD_STANDARD << 8) | DIDEVTYPE_HID;
}

static HRESULT WINAPI dev_GetCapabilities(IDirectInputDevice8A *This, LPDIDEVCAPS c)
{
    if (!c || c->dwSize < sizeof(DIDEVCAPS_DX3)) return DIERR_INVALIDPARAM;
    DWORD size = c->dwSize;
    ZeroMemory(c, size);
    c->dwSize = size;
    c->dwFlags = DIDC_ATTACHED;
    c->dwDevType = dev_type(DEV(This)->kind);
    switch (DEV(This)->kind) {
    case KIND_KEYBOARD: c->dwButtons = 128; break;
    case KIND_MOUSE: c->dwAxes = 3; c->dwButtons = 5; break;
    default: c->dwAxes = 4; c->dwButtons = 12; c->dwPOVs = 1; break;
    }
    return DI_OK;
}

static HRESULT WINAPI dev_EnumObjects(IDirectInputDevice8A *This, LPDIENUMDEVICEOBJECTSCALLBACKA cb, void *ctx, DWORD f)
{
    return DI_OK;
}

static HRESULT WINAPI dev_GetProperty(IDirectInputDevice8A *This, REFGUID g, LPDIPROPHEADER p)
{
    if ((ULONG_PTR)g == 4 /* DIPROP_RANGE */ && DEV(This)->kind == KIND_PAD) {
        ((DIPROPRANGE *)p)->lMin = 0;
        ((DIPROPRANGE *)p)->lMax = 65535;
        return DI_OK;
    }
    return DIERR_UNSUPPORTED;
}

static HRESULT WINAPI dev_SetProperty(IDirectInputDevice8A *This, REFGUID g, LPCDIPROPHEADER p)
{
    log_debug("input: %s SetProperty %u", kind_name(DEV(This)->kind), (unsigned)(ULONG_PTR)g);
    return DI_OK;
}

static HRESULT WINAPI dev_Acquire(IDirectInputDevice8A *This)
{
    Device *d = DEV(This);
    if (d->kind == KIND_PAD && !pad_connected(d->pad)) return DIERR_UNPLUGGED;
    EnterCriticalSection(&g_lock);
    BOOL was = d->acquired;
    d->acquired = TRUE;
    if (d->kind == KIND_MOUSE) g_mouse = d;
    LeaveCriticalSection(&g_lock);
    if (!was) log_debug("input: %s acquired", kind_name(d->kind));
    return was ? S_FALSE : DI_OK;
}

static HRESULT WINAPI dev_Unacquire(IDirectInputDevice8A *This)
{
    EnterCriticalSection(&g_lock);
    BOOL was = DEV(This)->acquired;
    DEV(This)->acquired = FALSE;
    ZeroMemory(&DEV(This)->mouse, sizeof DEV(This)->mouse);
    LeaveCriticalSection(&g_lock);
    if (was) log_debug("input: %s unacquired", kind_name(DEV(This)->kind));
    return was ? DI_OK : DI_NOEFFECT;
}

static HRESULT WINAPI dev_GetDeviceState(IDirectInputDevice8A *This, DWORD size, void *data)
{
    Device *d = DEV(This);
    if (!d->acquired) return DIERR_NOTACQUIRED;
    ZeroMemory(data, size);
    switch (d->kind) {
    case KIND_KEYBOARD: {
        BYTE keys[256];
        keyboard_read(keys);
        memcpy(data, keys, min(size, sizeof keys));
        break;
    }
    case KIND_MOUSE:
        EnterCriticalSection(&g_lock);
        if (!display_active()) ZeroMemory(&d->mouse, sizeof d->mouse);
        memcpy(data, &d->mouse, min(size, sizeof d->mouse));
        d->mouse.lX = d->mouse.lY = d->mouse.lZ = 0;    /* relative axes: the movement since the last read */
        LeaveCriticalSection(&g_lock);
        break;
    default: {
        if (!pad_connected(d->pad)) {
            d->acquired = FALSE;
            return DIERR_INPUTLOST;
        }
        DIJOYSTATE2 js;
        pad_read(display_active() ? d->pad : -1, &js);  /* in the background the pad rests (pad -1: none) */
        memcpy(data, &js, min(size, sizeof js));
        break;
    }
    }
    return DI_OK;
}

static HRESULT WINAPI dev_GetDeviceData(IDirectInputDevice8A *This, DWORD size, LPDIDEVICEOBJECTDATA out, LPDWORD n,
                                        DWORD flags)
{
    if (n) *n = 0;
    return DEV(This)->acquired ? DI_OK : DIERR_NOTACQUIRED;
}

static HRESULT WINAPI dev_SetDataFormat(IDirectInputDevice8A *This, LPCDIDATAFORMAT f)
{
    log_debug("input: %s data format %lu bytes, %lu objects", kind_name(DEV(This)->kind), f ? f->dwDataSize : 0,
              f ? f->dwNumObjs : 0);
    return DI_OK;
}

static HRESULT WINAPI dev_SetEventNotification(IDirectInputDevice8A *This, HANDLE e) { return DI_OK; }

static HRESULT WINAPI dev_SetCooperativeLevel(IDirectInputDevice8A *This, HWND hwnd, DWORD flags)
{
    log_debug("input: %s cooperative level %lx, window %p", kind_name(DEV(This)->kind), flags, hwnd);
    if (DEV(This)->kind == KIND_MOUSE) watch_window(hwnd);
    return DI_OK;
}

static void device_info(int kind, int pad, LPDIDEVICEINSTANCEA i)
{
    DWORD size = i->dwSize;
    ZeroMemory(i, size);
    i->dwSize = size;
    i->dwDevType = dev_type(kind);
    if (kind == KIND_KEYBOARD) {
        i->guidInstance = i->guidProduct = GUID_SysKeyboard;
        lstrcpyA(i->tszInstanceName, "Keyboard");
        lstrcpyA(i->tszProductName, "Keyboard");
    } else if (kind == KIND_MOUSE) {
        i->guidInstance = i->guidProduct = GUID_SysMouse;
        lstrcpyA(i->tszInstanceName, "Mouse");
        lstrcpyA(i->tszProductName, "Mouse");
    } else {
        i->guidInstance = pad_instance(pad);
        i->guidProduct = PAD_PRODUCT;
        wsprintfA(i->tszInstanceName, "XInput pad %d", pad + 1);
        lstrcpyA(i->tszProductName, "XInput pad");
        if (size >= sizeof(DIDEVICEINSTANCEA)) {
            i->wUsagePage = 1;          /* generic desktop, game pad */
            i->wUsage = 5;
        }
    }
}

static HRESULT WINAPI dev_GetDeviceInfo(IDirectInputDevice8A *This, LPDIDEVICEINSTANCEA i)
{
    if (!i || i->dwSize < sizeof(DIDEVICEINSTANCE_DX3A)) return DIERR_INVALIDPARAM;
    device_info(DEV(This)->kind, DEV(This)->pad, i);
    return DI_OK;
}

static HRESULT WINAPI dev_Poll(IDirectInputDevice8A *This)
{
    Device *d = DEV(This);
    if (!d->acquired) return DIERR_NOTACQUIRED;
    if (d->kind == KIND_PAD && !pad_connected(d->pad)) {
        d->acquired = FALSE;
        return DIERR_INPUTLOST;
    }
    return DI_NOEFFECT;
}

#define DEV_UNSUPPORTED(name, ...) \
    static HRESULT WINAPI dev_##name(IDirectInputDevice8A *This, __VA_ARGS__) { return DIERR_UNSUPPORTED; }
DEV_UNSUPPORTED(GetObjectInfo, LPDIDEVICEOBJECTINSTANCEA o, DWORD obj, DWORD how)
DEV_UNSUPPORTED(RunControlPanel, HWND h, DWORD f)
DEV_UNSUPPORTED(Initialize, HINSTANCE i, DWORD v, REFGUID g)
DEV_UNSUPPORTED(CreateEffect, REFGUID g, LPCDIEFFECT e, LPDIRECTINPUTEFFECT *out, LPUNKNOWN o)
DEV_UNSUPPORTED(EnumEffects, LPDIENUMEFFECTSCALLBACKA cb, void *ctx, DWORD t)
DEV_UNSUPPORTED(GetEffectInfo, LPDIEFFECTINFOA e, REFGUID g)
DEV_UNSUPPORTED(GetForceFeedbackState, LPDWORD s)
DEV_UNSUPPORTED(SendForceFeedbackCommand, DWORD f)
DEV_UNSUPPORTED(EnumCreatedEffectObjects, LPDIENUMCREATEDEFFECTOBJECTSCALLBACK cb, void *ctx, DWORD f)
DEV_UNSUPPORTED(Escape, LPDIEFFESCAPE e)
DEV_UNSUPPORTED(SendDeviceData, DWORD size, LPCDIDEVICEOBJECTDATA d, LPDWORD n, DWORD f)
DEV_UNSUPPORTED(EnumEffectsInFile, LPCSTR file, LPDIENUMEFFECTSINFILECALLBACK cb, void *ctx, DWORD f)
DEV_UNSUPPORTED(WriteEffectToFile, LPCSTR file, DWORD n, LPDIFILEEFFECT e, DWORD f)
DEV_UNSUPPORTED(BuildActionMap, LPDIACTIONFORMATA f, LPCSTR user, DWORD flags)
DEV_UNSUPPORTED(SetActionMap, LPDIACTIONFORMATA f, LPCSTR user, DWORD flags)
DEV_UNSUPPORTED(GetImageInfo, LPDIDEVICEIMAGEINFOHEADERA h)

static const void *const dev_vtbl[] = {
    dev_QueryInterface, dev_AddRef, dev_Release, dev_GetCapabilities, dev_EnumObjects, dev_GetProperty,
    dev_SetProperty, dev_Acquire, dev_Unacquire, dev_GetDeviceState, dev_GetDeviceData, dev_SetDataFormat,
    dev_SetEventNotification, dev_SetCooperativeLevel, dev_GetObjectInfo, dev_GetDeviceInfo, dev_RunControlPanel,
    dev_Initialize, dev_CreateEffect, dev_EnumEffects, dev_GetEffectInfo, dev_GetForceFeedbackState,
    dev_SendForceFeedbackCommand, dev_EnumCreatedEffectObjects, dev_Escape, dev_Poll, dev_SendDeviceData,
    dev_EnumEffectsInFile, dev_WriteEffectToFile, dev_BuildActionMap, dev_SetActionMap, dev_GetImageInfo,
};

/* ---- IDirectInput8A ---- */

typedef struct { IDirectInput8A iface; LONG ref; } DInput;

static HRESULT WINAPI di_QueryInterface(IDirectInput8A *This, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDirectInput8A)) {
        *out = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI di_AddRef(IDirectInput8A *This) { return InterlockedIncrement(&((DInput *)This)->ref); }

static ULONG WINAPI di_Release(IDirectInput8A *This)
{
    LONG r = InterlockedDecrement(&((DInput *)This)->ref);
    if (!r) free(This);
    return r;
}

static HRESULT WINAPI di_CreateDevice(IDirectInput8A *This, REFGUID g, LPDIRECTINPUTDEVICE8A *out, LPUNKNOWN outer)
{
    if (!out) return E_POINTER;
    *out = NULL;
    int kind, pad = -1;
    if (IsEqualGUID(g, &GUID_SysKeyboard)) kind = KIND_KEYBOARD;
    else if (IsEqualGUID(g, &GUID_SysMouse)) kind = KIND_MOUSE;
    else if ((pad = pad_of(g)) >= 0) kind = KIND_PAD;
    else {
        log_line("input: CreateDevice %s: not a device of ours", fmt_guid(g));
        return DIERR_DEVICENOTREG;
    }
    Device *d = calloc(1, sizeof *d);
    d->iface.lpVtbl = (IDirectInputDevice8AVtbl *)dev_vtbl;
    d->ref = 1;
    d->kind = kind;
    d->pad = pad;
    *out = &d->iface;
    log_line("input: %s %d created", kind_name(kind), pad + 1);
    return DI_OK;
}

static HRESULT WINAPI di_EnumDevices(IDirectInput8A *This, DWORD type, LPDIENUMDEVICESCALLBACKA cb, void *ctx, DWORD f)
{
    DIDEVICEINSTANCEA i;
    BOOL all = type == DI8DEVCLASS_ALL, pads = all || type == DI8DEVCLASS_GAMECTRL || type == DI8DEVTYPE_GAMEPAD ||
              type == DI8DEVTYPE_JOYSTICK;
    int npads = 0;
    log_debug("input: EnumDevices type %lu flags %lx", type, f);
    if (all || type == DI8DEVCLASS_POINTER || type == DI8DEVTYPE_MOUSE) {
        i.dwSize = sizeof i;
        device_info(KIND_MOUSE, -1, &i);
        if (cb(&i, ctx) == DIENUM_STOP) return DI_OK;
    }
    if (all || type == DI8DEVCLASS_KEYBOARD || type == DI8DEVTYPE_KEYBOARD) {
        i.dwSize = sizeof i;
        device_info(KIND_KEYBOARD, -1, &i);
        if (cb(&i, ctx) == DIENUM_STOP) return DI_OK;
    }
    for (int n = 0; pads && n < MAX_PADS; n++) {
        if (!pad_connected(n)) continue;
        i.dwSize = sizeof i;
        device_info(KIND_PAD, n, &i);
        npads++;
        if (cb(&i, ctx) == DIENUM_STOP) break;
    }
    if (pads) log_line("input: %d pad(s) listed", npads);
    return DI_OK;
}

static HRESULT WINAPI di_GetDeviceStatus(IDirectInput8A *This, REFGUID g)
{
    int pad = pad_of(g);
    if (pad >= 0) return pad_connected(pad) ? DI_OK : DI_NOTATTACHED;
    return IsEqualGUID(g, &GUID_SysMouse) || IsEqualGUID(g, &GUID_SysKeyboard) ? DI_OK : DI_NOTATTACHED;
}

static HRESULT WINAPI di_RunControlPanel(IDirectInput8A *This, HWND h, DWORD f) { return DIERR_UNSUPPORTED; }
static HRESULT WINAPI di_Initialize(IDirectInput8A *This, HINSTANCE i, DWORD v) { return DI_OK; }
static HRESULT WINAPI di_FindDevice(IDirectInput8A *This, REFGUID g, LPCSTR name, LPGUID out) { return DIERR_DEVICENOTREG; }
static HRESULT WINAPI di_EnumDevicesBySemantics(IDirectInput8A *This, LPCSTR user, LPDIACTIONFORMATA f,
                                                LPDIENUMDEVICESBYSEMANTICSCBA cb, void *ctx, DWORD flags)
{
    return DI_OK;
}
static HRESULT WINAPI di_ConfigureDevices(IDirectInput8A *This, LPDICONFIGUREDEVICESCALLBACK cb,
                                          LPDICONFIGUREDEVICESPARAMSA p, DWORD flags, void *data)
{
    return DIERR_UNSUPPORTED;
}

static const void *const di_vtbl[] = {
    di_QueryInterface, di_AddRef, di_Release, di_CreateDevice, di_EnumDevices, di_GetDeviceStatus,
    di_RunControlPanel, di_Initialize, di_FindDevice, di_EnumDevicesBySemantics, di_ConfigureDevices,
};

HRESULT WINAPI port_DirectInput8Create(HINSTANCE inst, DWORD version, REFIID iid, void **out, void *outer)
{
    if (!out) return E_POINTER;
    if (!IsEqualIID(iid, &IID_IDirectInput8A)) {
        log_line("input: DirectInput8Create for %s: not supported", fmt_guid(iid));
        *out = NULL;
        return DIERR_NOINTERFACE;
    }
    if (!p_XInputGetState) {
        HMODULE x = LoadLibraryA("xinput1_4.dll");
        if (!x) x = LoadLibraryA("xinput9_1_0.dll");
        if (x) p_XInputGetState = (void *)GetProcAddress(x, "XInputGetState");
        log_line("input: XInput %s", p_XInputGetState ? "ready" : "missing");
    }
    DInput *d = calloc(1, sizeof *d);
    d->iface.lpVtbl = (IDirectInput8AVtbl *)di_vtbl;
    d->ref = 1;
    *out = &d->iface;
    log_line("input: DirectInput8Create %lx: the port's keyboard, mouse and pads", version);
    return DI_OK;
}

void input_init(void)
{
    InitializeCriticalSection(&g_lock);
    keyboard_map();
}
