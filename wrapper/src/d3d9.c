/* Windows' own Direct3D 9, with hooks.

   gof_f.exe (FUN_0048f6f0) makes one IDirect3D9 and one device, windowed (display.c), a back buffer of its window's
   client size. Its methods are hooked in their vtables (shared by every object of the class, and only the game uses
   Direct3D 9 in this process):
   - IDirect3D9::CreateDevice and IDirect3DDevice9::Reset: [display] vsync picks the presentation interval;
     [display] antialiasing asks multisampling of the back buffer when the card has it;
   - Present: [display] max_fps, the test frames (frames.c), the watchdog;
   - SetSamplerState: [display] anisotropy turns the game's linear filtering of textures into anisotropic. */
#include "port.h"
#include "log.h"
#define COBJMACROS
#include <d3d9.h>
#include <math.h>

enum { D3D9_CREATE_DEVICE = 16 };
enum { DEV_RESET = 16, DEV_PRESENT = 17, DEV_SET_SAMPLER_STATE = 69 };

static HRESULT (WINAPI *real_CreateDevice)(IDirect3D9 *, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS *,
                                           IDirect3DDevice9 **);
static HRESULT (WINAPI *real_Reset)(IDirect3DDevice9 *, D3DPRESENT_PARAMETERS *);
static HRESULT (WINAPI *real_Present)(IDirect3DDevice9 *, const RECT *, const RECT *, HWND, const RGNDATA *);
static HRESULT (WINAPI *real_SetSamplerState)(IDirect3DDevice9 *, DWORD, D3DSAMPLERSTATETYPE, DWORD);

static IDirect3D9 *g_d3d;
static DWORD g_max_aniso;

static const char *module_of(const void *a)
{
    HMODULE m;
    char name[MAX_PATH];
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)a, &m) || !GetModuleFileNameA(m, name, MAX_PATH))
        return "?";
    return fmt("%s+%lx", strrchr(name, '\\') ? strrchr(name, '\\') + 1 : name, (DWORD)((BYTE *)a - (BYTE *)m));
}

static void hook_slot(void *obj, int slot, void *ours, void **real)
{
    void **vtbl = *(void ***)obj;
    log_debug("d3d9: object %p vtable %p, slot %d %p %s", obj, vtbl, slot, vtbl[slot], module_of(vtbl[slot]));
    if (vtbl[slot] == ours) return;
    DWORD old;
    VirtualProtect(&vtbl[slot], sizeof *vtbl, PAGE_READWRITE, &old);
    /* Hooked before and the slot changed since: something hooked it over ours and calls ours as its original (Windows'
       apphelp.dll does on a copy of the game's first runs). Taking its hook as our real would make the two call each
       other until the stack runs out: ours goes back in front, still calling Direct3D's own function. */
    if (!*real) *real = vtbl[slot];
    else log_line("d3d9: slot %d hooked over ours by %s: ours back", slot, module_of(vtbl[slot]));
    vtbl[slot] = ours;
    VirtualProtect(&vtbl[slot], sizeof *vtbl, old, &old);
}

static const char *fmt_pp(const D3DPRESENT_PARAMETERS *p)
{
    return fmt("%ux%u fmt %u x%u, ms %u/%lu, swap %u, window %p, windowed %d, depth %d/%u, flags %lx, refresh %u, "
               "interval %x", p->BackBufferWidth, p->BackBufferHeight, p->BackBufferFormat, p->BackBufferCount,
               p->MultiSampleType, p->MultiSampleQuality, p->SwapEffect, p->hDeviceWindow, p->Windowed,
               p->EnableAutoDepthStencil, p->AutoDepthStencilFormat, p->Flags, p->FullScreen_RefreshRateInHz,
               p->PresentationInterval);
}

/* Our changes to the game's presentation parameters. */
static void adjust(D3DPRESENT_PARAMETERS *p)
{
    if (!p->Windowed) {                 /* never a display mode change: the game asked for its full screen */
        log_line("d3d9: the game asks for full screen %ux%u: windowed instead", p->BackBufferWidth, p->BackBufferHeight);
        p->Windowed = TRUE;
        p->FullScreen_RefreshRateInHz = 0;
        p->BackBufferWidth = g_display.width;
        p->BackBufferHeight = g_display.height;
    }
    p->PresentationInterval = g_display.vsync ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
    if (g_display.msaa >= 2 && p->SwapEffect == D3DSWAPEFFECT_DISCARD && !(p->Flags & D3DPRESENTFLAG_LOCKABLE_BACKBUFFER)) {
        D3DMULTISAMPLE_TYPE ms = (D3DMULTISAMPLE_TYPE)min(g_display.msaa, 16);
        DWORD q = 0;
        while (ms >= 2 && (FAILED(IDirect3D9_CheckDeviceMultiSampleType(g_d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL,
                                                                         p->BackBufferFormat, p->Windowed, ms, &q)) ||
                           (p->EnableAutoDepthStencil &&
                            FAILED(IDirect3D9_CheckDeviceMultiSampleType(g_d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL,
                                                                         p->AutoDepthStencilFormat, p->Windowed, ms, &q)))))
            ms--;
        if (ms >= 2) {
            p->MultiSampleType = ms;
            p->MultiSampleQuality = 0;
        }
    }
}

static HRESULT WINAPI my_Reset(IDirect3DDevice9 *dev, D3DPRESENT_PARAMETERS *p)
{
    log_line("d3d9: Reset %s", fmt_pp(p));
    D3DPRESENT_PARAMETERS mine = *p;
    adjust(&mine);
    HRESULT hr = real_Reset(dev, &mine);
    if (FAILED(hr) && mine.MultiSampleType) {
        mine.MultiSampleType = D3DMULTISAMPLE_NONE;
        hr = real_Reset(dev, &mine);
    }
    if (FAILED(hr)) log_line("d3d9: Reset failed: %08lx", hr);
    p->BackBufferWidth = mine.BackBufferWidth;
    p->BackBufferHeight = mine.BackBufferHeight;
    p->BackBufferFormat = mine.BackBufferFormat;
    p->BackBufferCount = mine.BackBufferCount;
    return hr;
}


/* GOF_DRAWSTATS=1: once every 5 s, the draws of one frame by kind and vertex format, with the x range of the
   pre-transformed (screen space) vertices: a probe for how the game draws its 2D. */
static BOOL g_stats;
static HRESULT (WINAPI *real_SetFVF)(IDirect3DDevice9 *, DWORD);
static HRESULT (WINAPI *real_SetVertexDeclaration)(IDirect3DDevice9 *, IDirect3DVertexDeclaration9 *);
static HRESULT (WINAPI *real_SetVertexShader)(IDirect3DDevice9 *, IDirect3DVertexShader9 *);
static HRESULT (WINAPI *real_DrawPrimitive)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, UINT);
static HRESULT (WINAPI *real_DrawIndexedPrimitive)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
static HRESULT (WINAPI *real_DrawPrimitiveUP)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, const void *, UINT);
static HRESULT (WINAPI *real_DrawIndexedPrimitiveUP)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, UINT, UINT,
                                                     const void *, D3DFORMAT, const void *, UINT);
static DWORD g_fvf;
static BOOL g_decl_t;
static void *g_vs;
static float g_vsc[96][4];
static HRESULT (WINAPI *real_SetVertexShaderConstantF)(IDirect3DDevice9 *, UINT, const float *, UINT);
static struct { char kind; DWORD fvf; BOOL decl_t; void *vs; UINT stride, calls, prims; float x0, x1, c[96][4]; } g_st[64];
static int g_nst;

static void stat(char kind, UINT prims, const void *v, UINT stride, UINT nv)
{
    int i;
    for (i = 0; i < g_nst; i++)
        if (g_st[i].kind == kind && g_st[i].fvf == g_fvf && g_st[i].decl_t == g_decl_t && g_st[i].vs == g_vs &&
            g_st[i].stride == stride) break;
    if (i == g_nst) {
        if (g_nst == ARRAYSIZE(g_st)) return;
        g_nst++;
        g_st[i].kind = kind; g_st[i].fvf = g_fvf; g_st[i].decl_t = g_decl_t; g_st[i].vs = g_vs; g_st[i].stride = stride;
        g_st[i].calls = g_st[i].prims = 0; g_st[i].x0 = 1e9f; g_st[i].x1 = -1e9f;
        memcpy(g_st[i].c, g_vsc, sizeof g_vsc);
    }
    g_st[i].calls++;
    g_st[i].prims += prims;
    if (v && ((g_fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW || g_decl_t))
        for (UINT n = 0; n < nv; n++) {
            float x = *(const float *)((const BYTE *)v + n * stride);
            if (x < g_st[i].x0) g_st[i].x0 = x;
            if (x > g_st[i].x1) g_st[i].x1 = x;
        }
}

static void stats_frame(void)
{
    static DWORD last;
    DWORD now = GetTickCount();
    if (now - last >= 5000) {
        last = now;
        log_line("draws: ---- frame");
        for (int i = 0; i < g_nst; i++)
        {
            log_line("draws: %c vs %p stride %u: %u calls, %u prims", g_st[i].kind, g_st[i].vs, g_st[i].stride,
                     g_st[i].calls, g_st[i].prims);
            for (int r = 0, shown = 0; r < 96 && shown < 14; r++)
                if (g_st[i].c[r][0] || g_st[i].c[r][1] || g_st[i].c[r][2] || g_st[i].c[r][3]) shown++,
                log_line("draws:    c%d %g %g %g %g", r, g_st[i].c[r][0], g_st[i].c[r][1], g_st[i].c[r][2], g_st[i].c[r][3]);
        }
    }
    g_nst = 0;
}

static HRESULT WINAPI my_SetFVF(IDirect3DDevice9 *d, DWORD f) { g_fvf = f; g_decl_t = FALSE; return real_SetFVF(d, f); }
static HRESULT WINAPI my_SetVertexDeclaration(IDirect3DDevice9 *d, IDirect3DVertexDeclaration9 *decl)
{
    D3DVERTEXELEMENT9 e[MAXD3DDECLLENGTH + 1];
    UINT n = ARRAYSIZE(e);
    g_fvf = 0;
    g_decl_t = FALSE;
    if (decl && SUCCEEDED(IDirect3DVertexDeclaration9_GetDeclaration(decl, e, &n)))
        for (UINT i = 0; i < n && e[i].Stream != 0xff; i++)
            if (e[i].Usage == D3DDECLUSAGE_POSITIONT) g_decl_t = TRUE;
    return real_SetVertexDeclaration(d, decl);
}
static HRESULT WINAPI my_SetVertexShader(IDirect3DDevice9 *d, IDirect3DVertexShader9 *vs)
{
    g_vs = vs;
    return real_SetVertexShader(d, vs);
}
static HRESULT WINAPI my_SetVertexShaderConstantF(IDirect3DDevice9 *d, UINT r, const float *c, UINT n)
{
    for (UINT i = 0; i < n; i++)
        if (r + i < 96) memcpy(g_vsc[r + i], c + i * 4, 16);
    return real_SetVertexShaderConstantF(d, r, c, n);
}
static HRESULT WINAPI my_DrawPrimitive(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, UINT first, UINT n)
{
    stat('P', n, NULL, 0, 0);
    return real_DrawPrimitive(d, t, first, n);
}
static HRESULT WINAPI my_DrawIndexedPrimitive(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, INT base, UINT min, UINT nv,
                                              UINT start, UINT n)
{
    stat('I', n, NULL, 0, 0);
    return real_DrawIndexedPrimitive(d, t, base, min, nv, start, n);
}
static UINT vertices(D3DPRIMITIVETYPE t, UINT n)
{
    return t == D3DPT_TRIANGLELIST ? n * 3 : t == D3DPT_TRIANGLESTRIP || t == D3DPT_TRIANGLEFAN ? n + 2 :
           t == D3DPT_LINELIST ? n * 2 : t == D3DPT_LINESTRIP ? n + 1 : n;
}
static HRESULT WINAPI my_DrawPrimitiveUP(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, UINT n, const void *v, UINT stride)
{
    stat('U', n, v, stride, vertices(t, n));
    return real_DrawPrimitiveUP(d, t, n, v, stride);
}
static HRESULT WINAPI my_DrawIndexedPrimitiveUP(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, UINT min, UINT nv, UINT n,
                                                const void *idx, D3DFORMAT f, const void *v, UINT stride)
{
    stat('X', n, (const BYTE *)v + min * stride, stride, nv);
    return real_DrawIndexedPrimitiveUP(d, t, min, nv, n, idx, f, v, stride);
}

/* The 2D (menus, HUD, texts) is drawn in pixels with an orthographic matrix in c49..c52: x' = x * 2/w - 1,
   y' = 1 - y * 2/h. The front end lays its 4:3 screens out over the whole width; [display] ui=4:3 narrows that
   matrix to a 4:3 box in the middle. */
static HRESULT (WINAPI *real_SetVertexShaderConstantF2)(IDirect3DDevice9 *, UINT, const float *, UINT);
static float g_ui_k;    /* 4:3 over the back buffer's aspect: < 1 when the UI is narrowed */
static UINT g_bbw, g_bbh;

static HRESULT WINAPI my_SetVertexShaderConstantF2(IDirect3DDevice9 *d, UINT r, const float *c, UINT n)
{
    if (g_ui_k > 0 && r <= 49 && r + n >= 51) {
        const float *m = c + (49 - r) * 4;
        if (fabsf(m[0] * g_bbw - 2) < 0.01f && m[1] == 0 && m[2] == 0 && m[3] == -1 &&
            fabsf(m[5] * g_bbh + 2) < 0.01f && m[7] == 1) {
            float mine[96 * 4];
            if (n > 96) return real_SetVertexShaderConstantF2(d, r, c, n);
            memcpy(mine, c, n * 16);
            mine[(49 - r) * 4 + 0] *= g_ui_k;
            mine[(49 - r) * 4 + 3] *= g_ui_k;
            return real_SetVertexShaderConstantF2(d, r, mine, n);
        }
    }
    return real_SetVertexShaderConstantF2(d, r, c, n);
}

static HRESULT WINAPI my_Present(IDirect3DDevice9 *dev, const RECT *src, const RECT *dst, HWND wnd, const RGNDATA *dirty)
{
    static DWORD frames, last;
    watchdog_frame();
    IDirect3DSurface9 *bb = NULL;
    if (g_test_background && SUCCEEDED(IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) {
        frames_capture(dev, bb);
        IDirect3DSurface9_Release(bb);
    }
    if (g_stats) stats_frame();
    display_frame_limit();
    HRESULT hr = real_Present(dev, src, dst, wnd, dirty);
    frames++;
    DWORD now = GetTickCount();
    if (!last) last = now;
    if (now - last >= 10000) {
        log_debug("d3d9: %.1f frames a second", frames * 1000.0 / (now - last));
        frames = 0;
        last = now;
    }
    if (FAILED(hr)) log_once("d3d9: Present failed: %08lx", hr);
    return hr;
}

static HRESULT WINAPI my_SetSamplerState(IDirect3DDevice9 *dev, DWORD s, D3DSAMPLERSTATETYPE t, DWORD v)
{
    if (g_max_aniso > 1 && t == D3DSAMP_MINFILTER && v == D3DTEXF_LINEAR) {
        real_SetSamplerState(dev, s, D3DSAMP_MAXANISOTROPY, g_max_aniso);
        v = D3DTEXF_ANISOTROPIC;
    }
    return real_SetSamplerState(dev, s, t, v);
}

static HRESULT WINAPI my_CreateDevice(IDirect3D9 *d3d, UINT adapter, D3DDEVTYPE type, HWND focus, DWORD flags,
                                      D3DPRESENT_PARAMETERS *p, IDirect3DDevice9 **out)
{
    log_line("d3d9: CreateDevice adapter %u type %u focus %p flags %lx: %s", adapter, type, focus, flags, fmt_pp(p));
    D3DPRESENT_PARAMETERS mine = *p;
    adjust(&mine);
    HRESULT hr = real_CreateDevice(d3d, adapter, type, focus, flags, &mine, out);
    if (FAILED(hr) && mine.MultiSampleType) {
        log_line("d3d9: no device with antialiasing (%08lx): without", hr);
        mine.MultiSampleType = D3DMULTISAMPLE_NONE;
        hr = real_CreateDevice(d3d, adapter, type, focus, flags, &mine, out);
    }
    log_line("d3d9: CreateDevice => %08lx: %s", hr, fmt_pp(&mine));
    if (SUCCEEDED(hr) && *out) {
        IDirect3DDevice9 *dev = *out;
        D3DCAPS9 caps;
        g_max_aniso = 0;
        if (g_display.anisotropy > 1 && SUCCEEDED(IDirect3DDevice9_GetDeviceCaps(dev, &caps)) &&
            (caps.TextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC))
            g_max_aniso = min((DWORD)g_display.anisotropy, caps.MaxAnisotropy);
        hook_slot(dev, DEV_RESET, my_Reset, (void **)&real_Reset);
        hook_slot(dev, DEV_PRESENT, my_Present, (void **)&real_Present);
        hook_slot(dev, DEV_SET_SAMPLER_STATE, my_SetSamplerState, (void **)&real_SetSamplerState);
        g_bbw = mine.BackBufferWidth;
        g_bbh = mine.BackBufferHeight;
        g_ui_k = g_display.ui_43 && g_bbw * 3 > g_bbh * 4 ? (4.0f / 3) / ((float)g_bbw / g_bbh) : 0;
        if (g_ui_k) hook_slot(dev, 94, my_SetVertexShaderConstantF2, (void **)&real_SetVertexShaderConstantF2);
        if ((g_stats = env_on("GOF_DRAWSTATS"))) {
            hook_slot(dev, 81, my_DrawPrimitive, (void **)&real_DrawPrimitive);
            hook_slot(dev, 82, my_DrawIndexedPrimitive, (void **)&real_DrawIndexedPrimitive);
            hook_slot(dev, 83, my_DrawPrimitiveUP, (void **)&real_DrawPrimitiveUP);
            hook_slot(dev, 84, my_DrawIndexedPrimitiveUP, (void **)&real_DrawIndexedPrimitiveUP);
            hook_slot(dev, 87, my_SetVertexDeclaration, (void **)&real_SetVertexDeclaration);
            hook_slot(dev, 89, my_SetFVF, (void **)&real_SetFVF);
            hook_slot(dev, 92, my_SetVertexShader, (void **)&real_SetVertexShader);
            hook_slot(dev, 94, my_SetVertexShaderConstantF, (void **)&real_SetVertexShaderConstantF);
        }
        D3DADAPTER_IDENTIFIER9 id;
        if (SUCCEEDED(IDirect3D9_GetAdapterIdentifier(d3d, adapter, 0, &id)))
            log_line("d3d9: %s (driver %s), anisotropy %lu", id.Description, id.Driver, g_max_aniso);
    }
    p->BackBufferWidth = mine.BackBufferWidth;
    p->BackBufferHeight = mine.BackBufferHeight;
    p->BackBufferFormat = mine.BackBufferFormat;
    p->BackBufferCount = mine.BackBufferCount;
    return hr;
}

void *d3d9_wrap(void *d3d9)
{
    g_d3d = d3d9;
    hook_slot(d3d9, D3D9_CREATE_DEVICE, my_CreateDevice, (void **)&real_CreateDevice);
    return d3d9;
}
