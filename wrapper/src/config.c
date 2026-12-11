/* The game's settings, written to its registry keys (registry.ini, registry.c) before gof_f.exe reads them.

   - HKCU\Software\EA Games\Harry Potter and the Goblet of Fire\GameSettings (DWORDs, read by FUN_00405f20):
     Width 0: the game's window mode, the only one that takes any resolution (display.c). BitDepth 32.
     The other values there (ShadowLOD, MaxFarClip, CullDistance, ParticleRate...) are left to the player.
   - HKCU\Software\Electronic Arts\EAUK\Harry Potter and the Goblet of Fire\GameSettings (strings, FUN_00405900):
     SizeX / SizeY / PosX / PosY, the window's place (display.c places it anyway), Maximized / Minimized false.
   - HKLM\SOFTWARE\Electronic Arts\Harry Potter and the Goblet of Fire\Language (FUN_00425b40): the installer's
     language, which picks the texts, the voices and the movies: [game] language of GoFRevived.ini (Italian, French,
     German, Spanish, Portuguese; auto = Windows' language, else Italian). */
#include "port.h"
#include "log.h"
#include <stdio.h>

#define NUMBERS "HKCU\\Software\\EA Games\\Harry Potter and the Goblet of Fire\\GameSettings"
#define STRINGS "HKCU\\Software\\Electronic Arts\\EAUK\\Harry Potter and the Goblet of Fire\\GameSettings"
#define INSTALL "HKLM\\SOFTWARE\\Electronic Arts\\Harry Potter and the Goblet of Fire"

static void put_dword(const char *key, const char *name, DWORD v, BOOL only_new)
{
    registry_put(key, name, REG_DWORD, &v, sizeof v, only_new);
}

static void put_string(const char *key, const char *name, const char *v, BOOL only_new)
{
    registry_put(key, name, REG_SZ, v, lstrlenA(v) + 1, only_new);
}

/* The voiced languages of the European DVD (speech.big: audio\<language>\...). */
static const struct { const char *name; LANGID primary; } LANGUAGES[] = {
    { "Italian", LANG_ITALIAN }, { "French", LANG_FRENCH }, { "German", LANG_GERMAN }, { "Spanish", LANG_SPANISH },
    { "Portuguese", LANG_PORTUGUESE },
};

static const char *language(void)
{
    char v[32];
    GetPrivateProfileStringA("game", "language", "auto", v, sizeof v, g_ini);
    for (int i = 0; i < ARRAYSIZE(LANGUAGES); i++)
        if (!lstrcmpiA(v, LANGUAGES[i].name)) return LANGUAGES[i].name;
    LANGID ui = PRIMARYLANGID(GetUserDefaultUILanguage());
    for (int i = 0; i < ARRAYSIZE(LANGUAGES); i++)
        if (ui == LANGUAGES[i].primary) return LANGUAGES[i].name;
    return LANGUAGES[0].name;
}

void config_init(void)
{
    char n[16];
    put_dword(NUMBERS, "Width", 0, FALSE);
    put_dword(NUMBERS, "BitDepth", 32, FALSE);
    sprintf(n, "%d", g_display.width);
    put_string(STRINGS, "SizeX", n, FALSE);
    sprintf(n, "%d", g_display.height);
    put_string(STRINGS, "SizeY", n, FALSE);
    put_string(STRINGS, "PosX", "0", FALSE);
    put_string(STRINGS, "PosY", "0", FALSE);
    put_string(STRINGS, "Maximized", "false", FALSE);
    put_string(STRINGS, "Minimized", "false", FALSE);
    const char *lang = language();
    put_string(INSTALL, "Language", lang, FALSE);
    log_line("config: window %dx%d, language %s", g_display.width, g_display.height, lang);
}
