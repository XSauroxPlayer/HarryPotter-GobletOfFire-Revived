/* Harry Potter and the Goblet of Fire Revived: the port's d3d9.dll.

   gof_f.exe (EA UK 2005, RenderWare on Direct3D 9) imports d3d9.dll, so Windows loads this DLL from the game folder
   before the game's code runs. It
   - hands the game Windows' own Direct3D 9, with hooks on its device (d3d9.c): vsync, frame limit, test frames;
   - gives the game a window of the monitor's size without a border (display.c): the game believes it is in a
     window, the only mode in which it takes any resolution and shape (its full screen is 4:3 only);
   - is the game's DirectInput 8 (dinput8.c): keyboard, mouse and XInput pads, nothing recorded in the registry;
   - keeps every registry key the game reads or writes in registry.ini (registry.c) and writes its settings there
     before it reads them (config.c): resolution, language;
   - keeps the saved games in the game folder (Save), not in AppData;
   - with GOF_TEST_BACKGROUND / GOF_TEST_MUTE / GOF_INPUT runs the game for tests on a PC someone is using (test.c).
   Nothing is written outside the game folder. */
#include "port.h"
#include "log.h"
#include <shlwapi.h>
#include <psapi.h>
#include <shlobj.h>
#include <mmsystem.h>
#include <stdlib.h>
#include <stdio.h>
#include <intrin.h>

char g_game[MAX_PATH];
char g_ini[MAX_PATH];

int ini_int(const char *section, const char *key, int def)
{
    return GetPrivateProfileIntA(section, key, def, g_ini);
}

BOOL env_on(const char *name)
{
    char v[8];
    return GetEnvironmentVariableA(name, v, sizeof v) && v[0] && v[0] != '0';
}

BOOL hook_iat(HMODULE mod, const char *dll, const char *fn, void *repl, void **orig)
{
    BYTE *base = (BYTE *)mod;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return FALSE;
    BOOL done = FALSE;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress); d->Name; d++) {
        if (lstrcmpiA((char *)base + d->Name, dll)) continue;
        /* the unpacked exe's import table has no name list of its own: its FirstThunk was filled from the names */
        IMAGE_THUNK_DATA *names = (IMAGE_THUNK_DATA *)(base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        IMAGE_THUNK_DATA *addrs = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        if (!d->OriginalFirstThunk) {
            /* bound already: find the function by its address */
            HMODULE m = GetModuleHandleA(dll);
            FARPROC f = m ? GetProcAddress(m, fn) : NULL;
            for (; f && addrs->u1.Function; addrs++) {
                if (addrs->u1.Function != (ULONG_PTR)f) continue;
                DWORD old;
                VirtualProtect(&addrs->u1.Function, sizeof(void *), PAGE_READWRITE, &old);
                if (orig && !done) *orig = (void *)addrs->u1.Function;
                addrs->u1.Function = (ULONG_PTR)repl;
                VirtualProtect(&addrs->u1.Function, sizeof(void *), old, &old);
                done = TRUE;
            }
            continue;
        }
        for (; names->u1.AddressOfData; names++, addrs++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
            if (lstrcmpA((char *)ibn->Name, fn)) continue;
            DWORD old;
            VirtualProtect(&addrs->u1.Function, sizeof(void *), PAGE_READWRITE, &old);
            if (orig && !done) *orig = (void *)addrs->u1.Function;
            addrs->u1.Function = (ULONG_PTR)repl;
            VirtualProtect(&addrs->u1.Function, sizeof(void *), old, &old);
            done = TRUE;
        }
    }
    return done;
}

/* ---- d3d9.dll ---- */

static HMODULE g_sys_d3d9;

static FARPROC sys_d3d9(const char *name)
{
    if (!g_sys_d3d9) {
        char path[MAX_PATH];
        GetSystemDirectoryA(path, MAX_PATH);
        lstrcatA(path, "\\d3d9.dll");
        g_sys_d3d9 = LoadLibraryA(path);
        if (!g_sys_d3d9) log_line("cannot load %s", path);
    }
    return g_sys_d3d9 ? GetProcAddress(g_sys_d3d9, name) : NULL;
}

void *WINAPI Direct3DCreate9(UINT sdk)
{
    void *(WINAPI *f)(UINT) = (void *)sys_d3d9("Direct3DCreate9");
    void *d3d = f ? f(sdk) : NULL;
    log_line("Direct3DCreate9(%u) = %p", sdk, d3d);
    return d3d ? d3d9_wrap(d3d) : NULL;
}

HRESULT WINAPI Direct3DCreate9Ex(UINT sdk, void **out)
{
    HRESULT (WINAPI *f)(UINT, void **) = (void *)sys_d3d9("Direct3DCreate9Ex");
    return f ? f(sdk, out) : E_NOTIMPL;
}

/* D3DPERF_*: PIX markers, for Windows' own */
int WINAPI D3DPERF_BeginEvent(DWORD col, LPCWSTR name)
{
    int (WINAPI *f)(DWORD, LPCWSTR) = (void *)sys_d3d9("D3DPERF_BeginEvent");
    return f ? f(col, name) : -1;
}
int WINAPI D3DPERF_EndEvent(void)
{
    int (WINAPI *f)(void) = (void *)sys_d3d9("D3DPERF_EndEvent");
    return f ? f() : -1;
}
DWORD WINAPI D3DPERF_GetStatus(void)
{
    DWORD (WINAPI *f)(void) = (void *)sys_d3d9("D3DPERF_GetStatus");
    return f ? f() : 0;
}
BOOL WINAPI D3DPERF_QueryRepeatFrame(void)
{
    BOOL (WINAPI *f)(void) = (void *)sys_d3d9("D3DPERF_QueryRepeatFrame");
    return f ? f() : FALSE;
}
void WINAPI D3DPERF_SetMarker(DWORD col, LPCWSTR name)
{
    void (WINAPI *f)(DWORD, LPCWSTR) = (void *)sys_d3d9("D3DPERF_SetMarker");
    if (f) f(col, name);
}
void WINAPI D3DPERF_SetOptions(DWORD options)
{
    void (WINAPI *f)(DWORD) = (void *)sys_d3d9("D3DPERF_SetOptions");
    if (f) f(options);
}
void WINAPI D3DPERF_SetRegion(DWORD col, LPCWSTR name)
{
    void (WINAPI *f)(DWORD, LPCWSTR) = (void *)sys_d3d9("D3DPERF_SetRegion");
    if (f) f(col, name);
}

/* ---- files ---- */

/* The saved games: the game asks for CSIDL_LOCAL_APPDATA (FUN_00453560) and adds "\Electronic Arts" and "\Harry
   Potter and the Goblet of Fire" (one use each, patched in patch_exe): <game>\Save. */
static HRESULT WINAPI my_SHGetFolderPathA(HWND hwnd, int csidl, HANDLE token, DWORD flags, LPSTR path)
{
    log_line("files: SHGetFolderPathA(%#x): the game folder", csidl);
    lstrcpynA(path, g_game, MAX_PATH);
    return S_OK;
}

static HANDLE WINAPI my_CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp,
                                    DWORD flags, HANDLE tmpl)
{
    HANDLE h = CreateFileA(name, access, share, sa, disp, flags, tmpl);
    log_trace("file %s %s%s => %s", name, access & GENERIC_WRITE ? "write" : "read",
              disp == CREATE_ALWAYS || disp == CREATE_NEW ? " (new)" : "", h == INVALID_HANDLE_VALUE ? "failed" : "ok");
    return h;
}

/* ---- patches to gof_f.exe ---- */

/* Replaces len bytes at va when they are `old` (the exe the port knows). */
static BOOL patch(DWORD va, const void *old, const void *new_bytes, SIZE_T len, const char *what)
{
    BYTE *p = (BYTE *)(UINT_PTR)va;
    if (memcmp(p, old, len)) {
        log_line("patch: %s: unexpected bytes at %08lx, not patched", what, va);
        return FALSE;
    }
    DWORD prot;
    VirtualProtect(p, len, PAGE_EXECUTE_READWRITE, &prot);
    memcpy(p, new_bytes, len);
    VirtualProtect(p, len, prot, &prot);
    FlushInstructionCache(GetCurrentProcess(), p, len);
    log_debug("patch: %s", what);
    return TRUE;
}

/* The disc's languages (French, German, Italian, Spanish, Portuguese_Portugal) come from a resource that FUN_00425d20
   (block in eax) appends to a std::list at DAT_0092bed4 (count DAT_0092bed8); the front end then asks for one of them
   at every start, from the first. The language chosen in GoFRevived.ini is already the game's (registry Language,
   read into the buffer at 0x75b468): we leave only that one in the list, so the game goes on in it. */
typedef struct LangNode { struct LangNode *next, *prev; DWORD pad; union { char text[16]; char *ptr; }; DWORD size, cap; } LangNode;

static void __cdecl keep_chosen_language(void)
{
    LangNode *head = *(LangNode **)0x92bed4;
    DWORD *count = (DWORD *)0x92bed8;
    const char *chosen = (const char *)0x75b468;
    if (!head || *count < 2) return;
    for (LangNode *n = head->next; n != head; n = n->next) {
        if (strcmp(n->cap >= 16 ? n->ptr : n->text, chosen)) continue;
        head->next = head->prev = n;    /* the other nodes are left allocated: a few bytes, once */
        n->next = n->prev = head;
        *count = 1;
        log_line("language: %s only", chosen);
        return;
    }
    log_line("language: %s is not on the disc: the game asks", chosen);
}

static __declspec(naked) void sku_languages(void)
{
    __asm {
        mov ecx, 0x425d20
        call ecx
        jmp keep_chosen_language
    }
}

/* The game's stream reader (FUN_00626239: movies and sound, "STRM") checks a stream's byte count and takes its
   packet pointer without the lock its loading thread updates both under (FUN_00625ae0: count, then pointer). On
   the single core machines of 2005 the threads hardly ever met there; on today's they run at the same time, and the
   game now and then crashes (a null packet, at 0x62626b) or loops for ever (0x6262bd), mostly while movies play.
   Its two callers come here: the reader runs inside the stream's lock (STRM+8; the reader takes it again inside,
   which a critical section allows). */
static DWORD __cdecl locked_stream_read(int *handle)
{
    DWORD (__cdecl *read)(int *) = (DWORD (__cdecl *)(int *))0x626239;
    int *strm = handle ? (int *)handle[0] : NULL;
    if (!strm || strm[0] != 0x4d525453) return read(handle);
    EnterCriticalSection((CRITICAL_SECTION *)(strm + 2));
    DWORD r = read(handle);
    LeaveCriticalSection((CRITICAL_SECTION *)(strm + 2));
    return r;
}

/* Points the call at va (to `from`) to `to`. */
static void patch_call(DWORD va, DWORD from, void *to, const char *what)
{
    BYTE old[5] = { 0xe8 }, mine[5] = { 0xe8 };
    *(DWORD *)(old + 1) = from - (va + 5);
    *(DWORD *)(mine + 1) = (DWORD)(UINT_PTR)to - (va + 5);
    patch(va, old, mine, 5, what);
}

static void patch_exe(HMODULE exe)
{
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((BYTE *)exe + ((IMAGE_DOS_HEADER *)exe)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != 0x00564544 || (UINT_PTR)exe != 0x400000) {
        log_line("patch: gof_f.exe with time stamp %08lx is not the one the port knows: no patches",
                 nt->FileHeader.TimeDateStamp);
        return;
    }
    /* the game's full screen flag (DAT_00759774) starts at 1 and only a Width in the registry sets it again: 0 makes
       the game read its window's settings and open a windowed device (display.c) */
    patch(0x759774, "\1", "\0", 1, "window mode");
    /* the windowed device's back buffer (DAT_0075f274 x DAT_0075f278, read by FUN_0048f6f0, which also takes their
       ratio as the picture's aspect): 640 x 480 in the exe, our resolution here */
    DWORD w = 640, h = 480;
    patch(0x75f274, &w, &g_display.width, 4, "resolution: width");
    patch(0x75f278, &h, &g_display.height, 4, "resolution: height");
    /* the saved games' folder: "<game>\Electronic Arts\Harry Potter and the Goblet of Fire" -> "<game>\Save" */
    patch_call(0x42e39f, 0x425d20, sku_languages, "language: the chosen one only");
    patch_call(0x4c9852, 0x626239, locked_stream_read, "streams: read in the lock (1)");
    patch_call(0x6268d4, 0x626239, locked_stream_read, "streams: read in the lock (2)");
    patch(0x730a54, "\\Electronic Arts", "\0", 2, "saves: no \\Electronic Arts");
    patch(0x730a2c, "\\Harry Potter and the Goblet of Fire", "\\Save\0", 6, "saves: \\Save");
}

/* ---- modules of the game folder ---- */

static HMODULE g_hooked[64];
static int g_nhooked;
static CRITICAL_SECTION g_mod_lock;

static BOOL in_game_folder(HMODULE mod)
{
    char path[MAX_PATH];
    if (!GetModuleFileNameA(mod, path, MAX_PATH)) return FALSE;
    int n = lstrlenA(g_game);
    return !_strnicmp(path, g_game, n) && path[n] == '\\';
}

static void hook_new_modules(void);

static HMODULE WINAPI my_LoadLibraryA(LPCSTR name)
{
    HMODULE m = LoadLibraryA(name);
    if (m) hook_new_modules();
    else log_debug("LoadLibraryA(%s) failed: %lu", name, GetLastError());
    return m;
}

static FARPROC WINAPI my_GetProcAddress(HMODULE mod, LPCSTR name)
{
    FARPROC f = GetProcAddress(mod, name);
    if (!f || (UINT_PTR)name < 0x10000) return f;
    void *ours = registry_proc(name);
    if (!ours && !lstrcmpA(name, "SHGetFolderPathA")) ours = my_SHGetFolderPathA;
    if (!ours && !lstrcmpA(name, "DirectInput8Create")) ours = port_DirectInput8Create;
    if (!ours && !lstrcmpA(name, "LoadLibraryA")) ours = my_LoadLibraryA;
    log_trace("GetProcAddress %s%s", name, ours ? " (ours)" : "");
    return ours ? (FARPROC)ours : f;
}

/* who ends the game, for the log */
static void WINAPI my_ExitProcess(UINT code)
{
    log_line("ExitProcess(%u) called from %p", code, _ReturnAddress());
    log_close();
    ExitProcess(code);
}

static BOOL WINAPI my_TerminateProcess(HANDLE p, UINT code)
{
    if (p == GetCurrentProcess() || GetProcessId(p) == GetCurrentProcessId()) {
        log_line("TerminateProcess(self, %u) called from %p", code, _ReturnAddress());
        log_close();
    }
    return TerminateProcess(p, code);
}

static void hook_module(HMODULE mod)
{
    registry_hook(mod);
    hook_iat(mod, "kernel32.dll", "LoadLibraryA", my_LoadLibraryA, NULL);
    hook_iat(mod, "kernel32.dll", "GetProcAddress", my_GetProcAddress, NULL);
    hook_iat(mod, "kernel32.dll", "ExitProcess", my_ExitProcess, NULL);
    hook_iat(mod, "kernel32.dll", "TerminateProcess", my_TerminateProcess, NULL);
    hook_iat(mod, "kernel32.dll", "CreateFileA", my_CreateFileA, NULL);
    hook_iat(mod, "shell32.dll", "SHGetFolderPathA", my_SHGetFolderPathA, NULL);
    hook_iat(mod, "dinput8.dll", "DirectInput8Create", port_DirectInput8Create, NULL);
    display_hook(mod);
    test_hook(mod);
}

/* Every module of the game folder not hooked yet (ours aside): gof_f.exe, MSVCR71.DLL. */
static void hook_new_modules(void)
{
    HMODULE mods[512], self = NULL;
    DWORD need;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)hook_new_modules, &self);
    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &need)) return;
    EnterCriticalSection(&g_mod_lock);
    for (DWORD i = 0; i < need / sizeof *mods && i < ARRAYSIZE(mods); i++) {
        BOOL seen = mods[i] == self;
        for (int j = 0; j < g_nhooked && !seen; j++) seen = g_hooked[j] == mods[i];
        if (seen || !in_game_folder(mods[i]) || g_nhooked == ARRAYSIZE(g_hooked)) continue;
        g_hooked[g_nhooked++] = mods[i];
        char path[MAX_PATH];
        GetModuleFileNameA(mods[i], path, MAX_PATH);
        hook_module(mods[i]);
        log_debug("hooked %s", path + lstrlenA(g_game) + 1);
    }
    LeaveCriticalSection(&g_mod_lock);
}

/* ---- start-up ---- */

static void init(void)
{
    GetModuleFileNameA(NULL, g_game, MAX_PATH);
    *strrchr(g_game, '\\') = 0;
    wsprintfA(g_ini, "%s\\GoFRevived.ini", g_game);

    g_log_level = ini_int("port", "log", 1);
    char env[16];
    if (GetEnvironmentVariableA("GOF_LOG_LEVEL", env, sizeof env)) g_log_level = atoi(env);
    if (g_log_level > 0) {
        char path[MAX_PATH];
        wsprintfA(path, "%s\\GoFRevived.log", g_game);
        log_open(path);
    }
    HMODULE exe = GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((BYTE *)exe + ((IMAGE_DOS_HEADER *)exe)->e_lfanew);
    log_line("Harry Potter and the Goblet of Fire Revived: game %s, exe time stamp %08lx", g_game,
             nt->FileHeader.TimeDateStamp);
    log_line("command line: %ls", GetCommandLineW());

    InitializeCriticalSection(&g_mod_lock);
    /* real pixels: the monitor's own size, and no scaling of the window by Windows */
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    timeBeginPeriod(1);
    registry_init();
    test_init();
    display_init();
    config_init();
    input_init();
    watchdog_init();
    patch_exe(exe);
    hook_new_modules();
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        init();
    } else if (reason == DLL_PROCESS_DETACH) {
        log_line("exit");
        log_close();
    }
    return TRUE;
}
