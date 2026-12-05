/*
 * Hearth Loader - key bindings: key names, text <-> value, and the
 * "waiting for a key" state of the menu's Controls tab.
 * Copyright (c) 2026 ColtonDev. MIT License (see LICENSE).
 *
 * A key value is vk | (modifiers << 8), modifiers 1 = Ctrl, 2 = Shift, 4 = Alt;
 * 0 = no key. In ini files it is written as text: "Ctrl+Shift+F7", "None".
 */
#include "core.h"

typedef struct { UINT vk; const wchar_t *name; } KeyName;
static const KeyName k_names[] = {
    { VK_BACK, L"Backspace" }, { VK_TAB, L"Tab" }, { VK_RETURN, L"Enter" }, { VK_PAUSE, L"Pause" },
    { VK_CAPITAL, L"CapsLock" }, { VK_SPACE, L"Space" }, { VK_PRIOR, L"PageUp" }, { VK_NEXT, L"PageDown" },
    { VK_END, L"End" }, { VK_HOME, L"Home" }, { VK_LEFT, L"Left" }, { VK_UP, L"Up" }, { VK_RIGHT, L"Right" },
    { VK_DOWN, L"Down" }, { VK_INSERT, L"Insert" }, { VK_DELETE, L"Delete" }, { VK_SCROLL, L"ScrollLock" },
    { VK_MULTIPLY, L"Num*" }, { VK_ADD, L"Num+" }, { VK_SUBTRACT, L"Num-" }, { VK_DECIMAL, L"Num." },
    { VK_DIVIDE, L"Num/" }, { VK_OEM_3, L"`" }, { VK_OEM_MINUS, L"-" }, { VK_OEM_PLUS, L"=" },
    { VK_OEM_4, L"[" }, { VK_OEM_6, L"]" }, { VK_OEM_5, L"\\" }, { VK_OEM_1, L";" }, { VK_OEM_7, L"'" },
    { VK_OEM_COMMA, L"," }, { VK_OEM_PERIOD, L"." }, { VK_OEM_2, L"/" },
    { VK_MBUTTON, L"MouseMiddle" }, { VK_XBUTTON1, L"Mouse4" }, { VK_XBUTTON2, L"Mouse5" },
};

static void vk_name(UINT vk, wchar_t *out, int n)
{
    if (vk >= VK_F1 && vk <= VK_F24) { _snwprintf(out, n, L"F%u", vk - VK_F1 + 1); out[n - 1] = 0; return; }
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { _snwprintf(out, n, L"%c", (wchar_t)vk); out[n - 1] = 0; return; }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) { _snwprintf(out, n, L"Num%u", vk - VK_NUMPAD0); out[n - 1] = 0; return; }
    for (size_t i = 0; i < sizeof k_names / sizeof *k_names; i++)
        if (k_names[i].vk == vk) { _snwprintf(out, n, L"%ls", k_names[i].name); out[n - 1] = 0; return; }
    _snwprintf(out, n, L"Key0x%02X", vk); out[n - 1] = 0;
}

void key_text(unsigned value, wchar_t *out, int n)
{
    unsigned vk = value & 0xFF, mods = (value >> 8) & 7;
    if (!vk) { _snwprintf(out, n, L"None"); out[n - 1] = 0; return; }
    wchar_t k[32]; vk_name(vk, k, 32);
    _snwprintf(out, n, L"%ls%ls%ls%ls", mods & 1 ? L"Ctrl+" : L"", mods & 2 ? L"Shift+" : L"", mods & 4 ? L"Alt+" : L"", k);
    out[n - 1] = 0;
}

/* "Ctrl+Shift+F7" / "None" / a plain number. Returns 1 and sets *value if understood. */
int key_parse(const wchar_t *s, unsigned *value)
{
    while (*s == L' ') s++;
    if (!*s || !_wcsicmp(s, L"None")) { *value = 0; return 1; }
    if (*s >= L'0' && *s <= L'9' && s[1]) {            /* a stored number (not the key "5") */
        wchar_t *end; unsigned long v = wcstoul(s, &end, 10);
        if (!*end && v <= 0x7FF) { *value = (unsigned)v; return 1; }
    }
    unsigned mods = 0;
    for (;;) {
        if (!_wcsnicmp(s, L"Ctrl+", 5)) { mods |= 1; s += 5; }
        else if (!_wcsnicmp(s, L"Shift+", 6)) { mods |= 2; s += 6; }
        else if (!_wcsnicmp(s, L"Alt+", 4)) { mods |= 4; s += 4; }
        else break;
    }
    if (!_wcsnicmp(s, L"Key0x", 5)) {
        unsigned long v = wcstoul(s + 5, NULL, 16);
        if (v > 0 && v < 256) { *value = (unsigned)v | mods << 8; return 1; }
        return 0;
    }
    for (UINT v = 1; v < 256; v++) {
        wchar_t n[32]; vk_name(v, n, 32);
        if (!wcsncmp(n, L"Key0x", 5)) continue;
        if (!_wcsicmp(n, s)) { *value = v | mods << 8; return 1; }
    }
    return 0;
}

/* ---- waiting for a key ----
 * g_keyCapture is 1 while the Controls tab waits for a key. After the key is
 * taken, it stays "captured" until that key is let go, so neither the mods
 * nor Hearth's own menu key react to the press that was just bound. */
volatile LONG g_keyCapture;
static volatile LONG g_capHeldVk;

void key_capture_done(unsigned vk)
{
    InterlockedExchange(&g_capHeldVk, (LONG)vk);
    InterlockedExchange(&g_keyCapture, 0);
}

/* a text box in the menu has the keyboard (set by the overlay each frame) */
volatile LONG g_textTyping;
/* the menu is binding a key (Hearth's own menu key keeps working while typing) */
int key_binding_captured(void)
{
    if (g_keyCapture) return 1;
    LONG vk = g_capHeldVk;
    if (!vk) return 0;
    if (GetAsyncKeyState((int)vk) & 0x8000) return 1;
    InterlockedCompareExchange(&g_capHeldVk, 0, vk);
    return 0;
}
/* for mods: ignore your hotkeys while this is 1 (binding a key, or typing) */
int key_input_captured(void)
{
    if (g_textTyping) return 1;
    if (g_keyCapture) return 1;
    LONG vk = g_capHeldVk;
    if (!vk) return 0;
    if (GetAsyncKeyState((int)vk) & 0x8000) return 1;
    InterlockedCompareExchange(&g_capHeldVk, 0, vk);
    return 0;
}

__declspec(dllexport) int HearthInputCaptured(void) { return key_input_captured(); }

/* ---- Hearth's own menu key (HearthLoader.ini [UI] SettingsKey) ---- */
unsigned key_menu_value(void) { return (g_settingsVk & 0xFF) | (g_settingsMods & 7) << 8; }

void key_set_menu(unsigned value)
{
    wchar_t t[48]; key_text(value, t, 48);
    WritePrivateProfileStringW(L"UI", L"SettingsKey", t, g_iniPath);
    g_settingsMods = (value >> 8) & 7;
    g_settingsVk = value & 0xFF;
    hlog(L"[Menu] Menu key set to %ls.", t);
}
