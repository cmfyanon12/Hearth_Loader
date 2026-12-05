/*
 * HelloHearth - a small example mod for Hearth Loader (Exanima 0.9.5.2 x64).
 * Free to copy, change and use as the start of your own mod; no credit needed.
 *
 * What it shows:
 *   - starting up (HearthModInitialize) and writing to the Hearth log
 *   - a settings page: a switch, named choices, a button and a key binding
 *   - an on-screen message (Notify)
 *   - a tab of its own in the F10 menu (Panel)
 *   - reading a value from the game safely (your health)
 *
 * Build (MinGW-w64, from this folder, with hearth_sdk.h next to it):
 *   x86_64-w64-mingw32-gcc -O2 -shared -o HelloHearth.dll HelloHearth.c -luser32
 * or, on Windows in MSYS2's UCRT64 shell:
 *   gcc -O2 -shared -o HelloHearth.dll HelloHearth.c -luser32
 * or with Visual Studio's "x64 Native Tools" prompt:
 *   cl /O2 /LD HelloHearth.c user32.lib
 * Then copy HelloHearth.dll and HelloHearth.hearth.ini into Exanima\HearthLoader\Mods.
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include "hearth_sdk.h"

#define MOD_ID L"HelloHearth"

/* ---- what we know about the game (Exanima 0.9.5.2 x64 only) -------------
 * Addresses are offsets from where Exanima.exe sits in memory, so they work
 * wherever Windows loads it. Another game version moves them. */
#define PLAYER_PTR    0x4F0830u   /* [exe + this] -> the player character, or NULL */
#define OFF_HEALTH    0xD58u      /* float: health */
#define OFF_RED       0xD5Cu      /* float: red health (how far health can come back) */
#define OFF_MAXHEALTH 0x103Cu     /* float: maximum health */
#define OFF_BACKREF   0xD40u      /* pointer; its +0x28 points back to the character */

static uint8_t *g_exe;            /* where Exanima.exe is in memory */
static HearthLogFn g_log;
static const HearthSettingsApiV1 *g_settings;
static const HearthNotifyApiV1 *g_notify;
static HearthInputCapturedFn g_inputCaptured;
static int g_page;                /* our settings page handle */

/* ---- small helpers -------------------------------------------------------- */
static void say_log(const wchar_t *fmt, ...)
{
    wchar_t buf[512];
    va_list ap; va_start(ap, fmt);
    _vsnwprintf(buf, 511, fmt, ap); buf[511] = 0;
    va_end(ap);
    wchar_t line[540];
    _snwprintf(line, 539, L"[HelloHearth] %ls", buf); line[539] = 0;
    if (g_log) g_log(line);
}

static void say(int kind, const wchar_t *text)
{
    if (g_notify) g_notify->Notify(text, kind);
    else say_log(L"%ls", text);
}

/* Is it safe to read len bytes at p? Game memory comes and goes (loading,
   menus), and reading a bad address crashes the game, so always check. */
static int readable(const void *p, SIZE_T len)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!p || !VirtualQuery(p, &mbi, sizeof mbi)) return 0;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !mbi.Protect) return 0;
    return (const char *)p + len <= (const char *)mbi.BaseAddress + mbi.RegionSize;
}

/* The player, or NULL while there isn't one (main menu, loading). */
static uint8_t *player(void)
{
    if (!readable(g_exe + PLAYER_PTR, 8)) return NULL;
    uint8_t *c = *(uint8_t *volatile *)(g_exe + PLAYER_PTR);
    if (!c || !readable(c, OFF_MAXHEALTH + 4)) return NULL;
    uint8_t *back = *(uint8_t **)(c + OFF_BACKREF);           /* a quick "is this really a character?" check */
    if (!readable(back, 0x30) || *(uint8_t **)(back + 0x28) != c) return NULL;
    return c;
}

/* "Health 73% (red 90%)", or 0 if there's no player. */
static int health_text(wchar_t *out, int cap, int asPercent)
{
    uint8_t *c = player();
    if (!c) return 0;
    float h = *(volatile float *)(c + OFF_HEALTH), r = *(volatile float *)(c + OFF_RED);
    float mx = *(volatile float *)(c + OFF_MAXHEALTH);
    if (!isfinite(h) || !isfinite(r) || !(mx > 0)) return 0;
    if (asPercent) _snwprintf(out, cap - 1, L"Health %.0f%% (red %.0f%%)", 100 * h / mx, 100 * r / mx);
    else           _snwprintf(out, cap - 1, L"Health %.2f of %.2f (red %.2f)", h, mx, r);
    out[cap - 1] = 0;
    return 1;
}

/* Is Exanima the window in front? (Don't react to keys typed elsewhere.) */
static int game_in_front(void)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

/* ---- settings page -------------------------------------------------------- */
enum { S_ON, S_STYLE, S_SAYHI, S_KEY, S_COUNT };
static const HearthSettingV1 g_defs[S_COUNT] = {
    /* size, type, id (the ini key), label, short label, help, help2, default, min, max, step */
    { sizeof(HearthSettingV1), HEARTH_BOOL, L"Enabled", L"Health key on", NULL,
      L"On: the key below shows your health at the top of the screen.", NULL, 1, 0, 1, 1 },
    { sizeof(HearthSettingV1), HEARTH_INT, L"Style", L"Show health as", NULL,
      L"How the health message is written.", L"choices:Percent|Numbers", 1, 1, 2, 1 },
    { sizeof(HearthSettingV1), HEARTH_BUTTON, L"SayHi", L"Test message", L"Say hello",
      L"Shows a message at once, to check messages work.", NULL, 0, 0, 0, 0 },
    { sizeof(HearthSettingV1), HEARTH_KEY, L"HealthKey", L"Show my health", NULL,
      L"Shows your health at the top of the screen.", NULL, HEARTH_KEY_VALUE(VK_F7, 0), 0, 0, 0 },
};

static double setting(int i)
{
    double v = g_defs[i].defValue;
    if (g_settings && g_page > 0) g_settings->GetValue((uint32_t)g_page, (uint32_t)i, &v);
    return v;
}

/* ---- our own tab in F10 --------------------------------------------------- */
static void draw_tab(void *user, const HearthUiV1 *ui, HearthUiCtx *c)
{
    (void)user;
    wchar_t t[128];
    ui->Text(c, L"Hello from HelloHearth!", HEARTH_TEXT_HEADING);
    ui->Text(c, L"This tab is drawn by the mod itself, every frame while it's open.", HEARTH_TEXT_DIM);
    ui->Space(c, 12);
    if (health_text(t, 128, setting(S_STYLE) < 1.5)) ui->Text(c, t, HEARTH_TEXT_ACCENT);
    else ui->Text(c, L"No character loaded yet.", HEARTH_TEXT_WARNING);
    ui->Space(c, 12);
    if (ui->Button(c, L"Say hello", 1, 1)) say(HEARTH_NOTE_GOOD, L"Hello from the HelloHearth tab!");
    ui->Help(c, L"An example panel. See Hearth-Modding-Guide.txt.");
}

/* ---- our own thread: keys and buttons ------------------------------------- */
static DWORD WINAPI worker(LPVOID unused)
{
    (void)unused;
    int keyWasDown = 0;
    double lastHi = 0;
    for (;;) {
        Sleep(30);

        /* the "Say hello" button: its value goes up by 1 each press */
        double hi = setting(S_SAYHI);
        if (hi > lastHi) say(HEARTH_NOTE_GOOD, L"Hello from HelloHearth!");
        lastHi = hi;

        /* the key: act once when it goes down */
        double kv = setting(S_KEY);
        unsigned vk = HEARTH_KEY_VK(kv), mods = HEARTH_KEY_MODS(kv);
        int down = vk && (GetAsyncKeyState((int)vk) & 0x8000) &&
                   !!(mods & HEARTH_MOD_CTRL) == !!(GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
                   !!(mods & HEARTH_MOD_SHIFT) == !!(GetAsyncKeyState(VK_SHIFT) & 0x8000) &&
                   !!(mods & HEARTH_MOD_ALT) == !!(GetAsyncKeyState(VK_MENU) & 0x8000);
        if (down && !keyWasDown && setting(S_ON) >= 0.5 && game_in_front() &&
            !(g_inputCaptured && g_inputCaptured())) {             /* not while the player is binding a key */
            wchar_t t[128];
            if (health_text(t, 128, setting(S_STYLE) < 1.5)) say(HEARTH_NOTE_INFO, t);
            else say(HEARTH_NOTE_BAD, L"No character loaded yet.");
        }
        keyWasDown = down;
    }
    return 0;
}

/* ---- start-up --------------------------------------------------------------
 * Hearth calls this once, on the game's main thread, before the game has
 * started. Keep it short: find the loader's services, register, start a thread.
 * The player doesn't exist yet - the worker checks for it later. */
__declspec(dllexport) void HearthModInitialize(const HearthInitV1 *ctx)
{
    g_log = ctx->log;
    g_exe = (uint8_t *)GetModuleHandleW(NULL);

    HMODULE core = GetModuleHandleW(L"HearthCore.dll");
    if (!core) { say_log(L"HearthCore.dll not found; not starting."); return; }
    HearthGetApiFn getSettings = (HearthGetApiFn)(void *)GetProcAddress(core, "HearthGetSettingsApi");
    HearthGetApiFn getNotify   = (HearthGetApiFn)(void *)GetProcAddress(core, "HearthGetNotifyApi");
    HearthGetApiFn getPanel    = (HearthGetApiFn)(void *)GetProcAddress(core, "HearthGetPanelApi");
    g_inputCaptured = (HearthInputCapturedFn)(void *)GetProcAddress(core, "HearthInputCaptured");
    g_settings = getSettings ? (const HearthSettingsApiV1 *)getSettings(1) : NULL;
    g_notify   = getNotify ? (const HearthNotifyApiV1 *)getNotify(1) : NULL;
    const HearthPanelApiV1 *panels = getPanel ? (const HearthPanelApiV1 *)getPanel(1) : NULL;

    if (g_settings) {
        HearthPageV1 page = { sizeof(HearthPageV1), 1, MOD_ID, L"Hello Hearth", L"An example mod",
                              S_COUNT, 0, g_defs, NULL, NULL };
        g_page = g_settings->RegisterPage(&page);
        if (g_page <= 0) say_log(L"Could not add the settings page (%d).", g_page);
    }
    if (panels) panels->RegisterPanel(MOD_ID L"Tab", L"Hello tab", draw_tab, NULL);

    HANDLE t = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    if (t) CloseHandle(t);
    say_log(L"Loaded. Settings folder: %ls", ctx->configDir);
}
