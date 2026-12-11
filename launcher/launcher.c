/* HarryPotterGobletOfFire.exe: asks the language and the display mode, then starts gof_f.exe, the game's own program,
   from the same folder.

   The choice is written to GoFRevived.ini, next to this program ([game] language, [display] mode); the port's
   d3d9.dll applies it when gof_f.exe starts. [launcher] ask=0 ("don't ask again") starts the game at once; holding
   Shift while starting shows the choice again. Nothing goes outside the game folder or to the registry. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <string.h>
#include "resource.h"

/* The disc's voiced languages, as GoFRevived.ini names them; radio button IDC_ITALIAN + n. */
static const struct { const WCHAR *name; LANGID primary; } LANGUAGES[] = {
    { L"Italian", LANG_ITALIAN }, { L"French", LANG_FRENCH }, { L"German", LANG_GERMAN }, { L"Spanish", LANG_SPANISH },
    { L"Portuguese", LANG_PORTUGUESE },
};

static WCHAR g_dir[MAX_PATH], g_ini[MAX_PATH];

/* The window's texts: in Italian when Italian is chosen, else in English. */
static void set_texts(HWND d, BOOL it)
{
    static const struct { int id; const WCHAR *it, *en; } texts[] = {
        { IDC_LANG_GROUP, L"Lingua (testi e voci)", L"Language (texts and voices)" },
        { IDC_MODE_GROUP, L"Schermo", L"Display" },
        { IDC_FULLSCREEN, L"Schermo intero", L"Full screen" },
        { IDC_WINDOW, L"Finestra", L"Window" },
        { IDC_DONT_ASK, L"Non chiedere più (tieni premuto Maiusc all'avvio per vedere di nuovo questa finestra)",
          L"Don't ask again (hold Shift while starting to see this window again)" },
        { IDOK, L"Gioca", L"Play" },
        { IDCANCEL, L"Esci", L"Quit" },
    };
    for (int i = 0; i < ARRAYSIZE(texts); i++) SetDlgItemTextW(d, texts[i].id, it ? texts[i].it : texts[i].en);
    SetWindowTextW(d, it ? L"Harry Potter e il Calice di Fuoco" : L"Harry Potter and the Goblet of Fire");
}

/* The ini's language (auto: Windows' language, else Italian), as an index in LANGUAGES. */
static int ini_language(void)
{
    WCHAR v[32];
    GetPrivateProfileStringW(L"game", L"language", L"auto", v, ARRAYSIZE(v), g_ini);
    for (int i = 0; i < ARRAYSIZE(LANGUAGES); i++)
        if (!lstrcmpiW(v, LANGUAGES[i].name)) return i;
    LANGID ui = PRIMARYLANGID(GetUserDefaultUILanguage());
    for (int i = 0; i < ARRAYSIZE(LANGUAGES); i++)
        if (ui == LANGUAGES[i].primary) return i;
    return 0;
}

static int checked_language(HWND d)
{
    for (int i = 0; i < ARRAYSIZE(LANGUAGES); i++)
        if (IsDlgButtonChecked(d, IDC_ITALIAN + i) == BST_CHECKED) return i;
    return 0;
}

static INT_PTR CALLBACK choice_proc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG: {
        int lang = ini_language();
        CheckRadioButton(d, IDC_ITALIAN, IDC_PORTUGUESE, IDC_ITALIAN + lang);
        WCHAR v[32];
        GetPrivateProfileStringW(L"display", L"mode", L"borderless", v, ARRAYSIZE(v), g_ini);
        CheckRadioButton(d, IDC_FULLSCREEN, IDC_WINDOW, !lstrcmpiW(v, L"window") ? IDC_WINDOW : IDC_FULLSCREEN);
        set_texts(d, lang == 0);
        HICON icon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_GAME));
        if (icon) {
            SendMessageW(d, WM_SETICON, ICON_BIG, (LPARAM)icon);
            SendMessageW(d, WM_SETICON, ICON_SMALL, (LPARAM)icon);
        }
        SetForegroundWindow(d);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_ITALIAN: case IDC_FRENCH: case IDC_GERMAN: case IDC_SPANISH: case IDC_PORTUGUESE:
            set_texts(d, checked_language(d) == 0);
            return TRUE;
        case IDOK:
            WritePrivateProfileStringW(L"game", L"language", LANGUAGES[checked_language(d)].name, g_ini);
            WritePrivateProfileStringW(L"display", L"mode",
                                       IsDlgButtonChecked(d, IDC_WINDOW) == BST_CHECKED ? L"window" : L"borderless", g_ini);
            WritePrivateProfileStringW(L"launcher", L"ask",
                                       IsDlgButtonChecked(d, IDC_DONT_ASK) == BST_CHECKED ? L"0" : L"1", g_ini);
            EndDialog(d, IDOK);
            return TRUE;
        case IDCANCEL:
            EndDialog(d, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show)
{
    (void)prev; (void)cmd;
    GetModuleFileNameW(NULL, g_dir, MAX_PATH);
    *wcsrchr(g_dir, L'\\') = 0;
    wsprintfW(g_ini, L"%s\\GoFRevived.ini", g_dir);

    BOOL ask = GetPrivateProfileIntW(L"launcher", L"ask", 1, g_ini) || GetKeyState(VK_SHIFT) < 0;
    if (ask && DialogBoxW(inst, MAKEINTRESOURCEW(IDD_CHOICE), NULL, choice_proc) != IDOK) return 0;

    WCHAR exe[MAX_PATH], line[MAX_PATH + 2];
    wsprintfW(exe, L"%s\\gof_f.exe", g_dir);
    wsprintfW(line, L"\"%s\"", exe);
    STARTUPINFOW si = { sizeof si };
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = (WORD)show;
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(exe, line, NULL, NULL, FALSE, 0, NULL, g_dir, &si, &pi)) {
        WCHAR msg[MAX_PATH + 64];
        wsprintfW(msg, L"Cannot start %s (error %lu).", exe, GetLastError());
        MessageBoxW(NULL, msg, L"Harry Potter", MB_ICONERROR);
        return 1;
    }
    /* The game's window comes a second or two later, when this program is gone: Windows would keep it behind
       whatever is in front by then. The click on Play lets this program give the game the foreground. */
    AllowSetForegroundWindow(pi.dwProcessId);
    WaitForInputIdle(pi.hProcess, 10000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
