/*
 * Hearth Loader - settings hotkey and the fallback settings window.
 * The settings menu is normally drawn inside the game (overlay.c); this plain
 * window is used only if that can't start.
 * Copyright (c) 2026 ColtonDev. MIT License (see LICENSE).
 *
 * A plain Windows window over the game listing every mod's settings page.
 * Mods that keep their settings only in their own ini file (no page) get a
 * simple text editor for that file instead.
 */
#include "core.h"

UINT g_settingsVk = VK_F10, g_settingsMods;

static HWND g_gameWnd, g_wnd, g_list, g_help, g_status, g_hint, g_btnApply, g_btnDefaults, g_btnClose, g_iniEdit, g_info;
static DWORD g_gameThread;
static HHOOK g_hook;
static HFONT g_font, g_fontBold, g_mono;
static UINT g_msgCursor;
static int g_cursorShown;

enum { ID_LIST = 100, ID_APPLY, ID_DEFAULTS, ID_CLOSE, ID_INI, ID_ROW = 200 };
#define WM_HEARTH_TOGGLE (WM_APP + 0x41)

/* list entries */
enum { ENT_INFO, ENT_PAGE, ENT_INI };
typedef struct { int kind, index; wchar_t ini[MAX_PATH]; } Entry;
static Entry g_ent[PAGE_MAX + MOD_MAX + 1];
static int g_entN, g_sel = -1;

/* the page being edited */
static int g_pageIdx = -1;
static double g_edit[SET_MAX];
static HWND g_rowLabel[SET_MAX], g_rowCtl[SET_MAX], g_rowEdit[SET_MAX];

/* ---------------------------------------------------------------- game window, cursor */
typedef struct { DWORD pid; HWND best; long area; } FindCtx;
static BOOL CALLBACK find_cb(HWND w, LPARAM lp)
{
    FindCtx *c = (FindCtx *)lp;
    DWORD pid; GetWindowThreadProcessId(w, &pid);
    if (pid != c->pid || !IsWindowVisible(w) || w == g_wnd || GetWindow(w, GW_OWNER)) return TRUE;
    wchar_t cls[64]; GetClassNameW(w, cls, 64);
    if (!wcsncmp(cls, L"Hearth", 6) || !wcsncmp(cls, L"Lazer", 5) || !wcscmp(cls, L"ConsoleWindowClass")) return TRUE;
    RECT r; GetClientRect(w, &r);
    long a = (r.right - r.left) * (long)(r.bottom - r.top);
    if (a > c->area) { c->area = a; c->best = w; }
    return TRUE;
}

/* Runs on the game's thread: show or restore its mouse cursor. */
static LRESULT CALLBACK getmsg_hook(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION && wp == PM_REMOVE) {
        MSG *m = (MSG *)lp;
        if (m->message == g_msgCursor && m->hwnd == g_gameWnd) {
            if (m->wParam) { int n = 0; while (ShowCursor(TRUE) < 0 && n < 50) n++; g_cursorShown += n + 1; }
            else { while (g_cursorShown > 0) { ShowCursor(FALSE); g_cursorShown--; } }
            m->message = WM_NULL;
        }
    }
    return CallNextHookEx(g_hook, code, wp, lp);
}

static int game_setup(void)
{
    if (g_gameWnd && IsWindow(g_gameWnd)) return 1;
    FindCtx c = { GetCurrentProcessId(), NULL, 0 };
    EnumWindows(find_cb, (LPARAM)&c);
    if (!c.best || c.area < 200 * 200) return 0;
    g_gameWnd = c.best;
    g_gameThread = GetWindowThreadProcessId(g_gameWnd, NULL);
    if (!g_msgCursor) g_msgCursor = RegisterWindowMessageW(L"HearthLoaderCursor");
    if (!g_hook) g_hook = SetWindowsHookExW(WH_GETMESSAGE, getmsg_hook, NULL, g_gameThread);
    hlog(L"[Hearth] Game window found.");
    overlay_attach_input(g_gameWnd);
    return 1;
}

static void game_cursor(int show)
{
    if (!g_gameWnd || !g_hook) return;
    if (show) ClipCursor(NULL);
    PostMessageW(g_gameWnd, g_msgCursor, (WPARAM)show, 0);
}

/* ---------------------------------------------------------------- helpers */
static void set_font(HWND w, HFONT f) { SendMessageW(w, WM_SETFONT, (WPARAM)f, TRUE); }

static void status(const wchar_t *fmt, ...)
{
    wchar_t b[300]; va_list ap; va_start(ap, fmt); _vsnwprintf(b, 299, fmt, ap); va_end(ap); b[299] = 0;
    SetWindowTextW(g_status, b);
}

static void fmt_val(int pi, int i, double v, wchar_t out[48])
{
    if (g_pages[pi].type[i] == SET_KEY) { key_text((unsigned)v, out, 48); return; }
    if (g_pages[pi].type[i] == SET_FLOAT) _snwprintf(out, 47, L"%.4g", v);
    else _snwprintf(out, 47, L"%d", (int)v);
    out[47] = 0;
}

static int steps_of(int pi, int i)
{
    const Page *p = &g_pages[pi];
    double n = (p->max[i] - p->min[i]) / (p->step[i] > 0 ? p->step[i] : 1);
    int s = (int)(n + 0.5);
    return s < 1 ? 1 : s > 1000 ? 1000 : s;
}
static double pos_to_val(int pi, int i, int pos)
{
    const Page *p = &g_pages[pi];
    int s = steps_of(pi, i);
    double v = p->min[i] + (p->max[i] - p->min[i]) * pos / s;
    if (p->type[i] == SET_INT) v = floor(v + 0.5);
    return v;
}
static int val_to_pos(int pi, int i, double v)
{
    const Page *p = &g_pages[pi];
    int s = steps_of(pi, i);
    if (p->max[i] <= p->min[i]) return 0;
    int pos = (int)((v - p->min[i]) / (p->max[i] - p->min[i]) * s + 0.5);
    return pos < 0 ? 0 : pos > s ? s : pos;
}

static void show_help(int row)
{
    if (g_pageIdx < 0 || row < 0 || row >= (int)g_pages[g_pageIdx].count) return;
    const Page *p = &g_pages[g_pageIdx];
    wchar_t b[400], lo[48], hi[48], df[48];
    fmt_val(g_pageIdx, row, p->min[row], lo); fmt_val(g_pageIdx, row, p->max[row], hi); fmt_val(g_pageIdx, row, p->def[row], df);
    if (p->type[row] == SET_BUTTON)
        _snwprintf(b, 399, L"%ls\r\n%ls", p->label[row], p->help[row]);
    else if (p->type[row] == SET_KEY)
        _snwprintf(b, 399, L"%ls\r\n%ls\r\nType a key such as F7, Shift+F7, Ctrl+M or None. Default: %ls.", p->label[row], p->help[row], df);
    else if (p->type[row] == SET_BOOL)
        _snwprintf(b, 399, L"%ls\r\n%ls\r\nDefault: %ls", p->label[row], p->help[row], p->def[row] >= 0.5 ? L"on" : L"off");
    else
        _snwprintf(b, 399, L"%ls\r\n%ls\r\nRange %ls to %ls, default %ls.", p->label[row], p->help[row], lo, hi, df);
    b[399] = 0;
    SetWindowTextW(g_help, b);
}

static void clear_right(void)
{
    for (int i = 0; i < SET_MAX; i++) {
        if (g_rowLabel[i]) DestroyWindow(g_rowLabel[i]);
        if (g_rowCtl[i]) DestroyWindow(g_rowCtl[i]);
        if (g_rowEdit[i]) DestroyWindow(g_rowEdit[i]);
        g_rowLabel[i] = g_rowCtl[i] = g_rowEdit[i] = NULL;
    }
    ShowWindow(g_iniEdit, SW_HIDE);
    ShowWindow(g_info, SW_HIDE);
    g_pageIdx = -1;
    SetWindowTextW(g_help, L"");
}

static void layout(void)
{
    RECT rc; GetClientRect(g_wnd, &rc);
    int W = rc.right, H = rc.bottom, m = 10, lw = 210, bh = 28;
    MoveWindow(g_list, m, m, lw, H - 2 * m - bh - 8, TRUE);
    int x = m + lw + m, w = W - x - m;
    MoveWindow(g_iniEdit, x, m, w, H - 2 * m - 90 - bh - 8, TRUE);
    MoveWindow(g_info, x, m, w, H - 2 * m - 90 - bh - 8, TRUE);
    MoveWindow(g_help, x, H - m - bh - 8 - 82, w, 78, TRUE);
    MoveWindow(g_hint, m, H - m - bh, 380, bh, TRUE);
    MoveWindow(g_status, m + 390, H - m - bh, W - (m + 390) - 3 * 110 - m, bh, TRUE);
    MoveWindow(g_btnApply, W - m - 3 * 108, H - m - bh, 100, bh, TRUE);
    MoveWindow(g_btnDefaults, W - m - 2 * 108, H - m - bh, 100, bh, TRUE);
    MoveWindow(g_btnClose, W - m - 108, H - m - bh, 100, bh, TRUE);
    if (g_pageIdx >= 0) {
        int y = m, rowH = 30, lblW = w - 320;
        for (uint32_t i = 0; i < g_pages[g_pageIdx].count; i++, y += rowH) {
            MoveWindow(g_rowLabel[i], x, y + 5, lblW, 22, TRUE);
            if (g_pages[g_pageIdx].type[i] == SET_BOOL) MoveWindow(g_rowCtl[i], x + lblW + 10, y + 3, 100, 24, TRUE);
            else if (g_pages[g_pageIdx].type[i] == SET_BUTTON) MoveWindow(g_rowCtl[i], x + lblW + 4, y + 2, 200, 26, TRUE);
            else if (g_pages[g_pageIdx].type[i] == SET_KEY) MoveWindow(g_rowEdit[i], x + lblW + 4, y + 3, 200, 24, TRUE);
            else {
                MoveWindow(g_rowCtl[i], x + lblW + 4, y + 2, 220, 26, TRUE);
                MoveWindow(g_rowEdit[i], x + lblW + 228, y + 3, 80, 24, TRUE);
            }
        }
    }
}

static void show_page(int pi)
{
    clear_right();
    g_pageIdx = pi;
    AcquireSRWLockShared(&g_pagesLock);
    Page *p = &g_pages[pi];
    memcpy(g_edit, p->val, sizeof g_edit);
    HINSTANCE hi = (HINSTANCE)GetWindowLongPtrW(g_wnd, GWLP_HINSTANCE);
    for (uint32_t i = 0; i < p->count; i++) {
        g_rowLabel[i] = CreateWindowExW(0, L"STATIC", p->label[i], WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP | SS_ENDELLIPSIS | SS_NOTIFY,
                                        0, 0, 0, 0, g_wnd, (HMENU)(INT_PTR)(ID_ROW + i * 3), hi, NULL);
        set_font(g_rowLabel[i], g_font);
        if (p->type[i] == SET_BUTTON) {
            g_rowCtl[i] = CreateWindowExW(0, L"BUTTON", p->btn[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                          0, 0, 0, 0, g_wnd, (HMENU)(INT_PTR)(ID_ROW + i * 3 + 1), hi, NULL);
            set_font(g_rowCtl[i], g_font);
            continue;
        } else if (p->type[i] == SET_BOOL) {
            g_rowCtl[i] = CreateWindowExW(0, L"BUTTON", L"On", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_NOTIFY,
                                          0, 0, 0, 0, g_wnd, (HMENU)(INT_PTR)(ID_ROW + i * 3 + 1), hi, NULL);
            SendMessageW(g_rowCtl[i], BM_SETCHECK, g_edit[i] >= 0.5 ? BST_CHECKED : BST_UNCHECKED, 0);
        } else if (p->type[i] == SET_KEY) {
            wchar_t v[48]; fmt_val(pi, i, g_edit[i], v);
            g_rowEdit[i] = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", v, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                           0, 0, 0, 0, g_wnd, (HMENU)(INT_PTR)(ID_ROW + i * 3 + 2), hi, NULL);
            set_font(g_rowEdit[i], g_font);
            continue;
        } else {
            g_rowCtl[i] = CreateWindowExW(0, TRACKBAR_CLASSW, NULL, WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS,
                                          0, 0, 0, 0, g_wnd, (HMENU)(INT_PTR)(ID_ROW + i * 3 + 1), hi, NULL);
            SendMessageW(g_rowCtl[i], TBM_SETRANGEMIN, FALSE, 0);
            SendMessageW(g_rowCtl[i], TBM_SETRANGEMAX, FALSE, steps_of(pi, i));
            SendMessageW(g_rowCtl[i], TBM_SETPOS, TRUE, val_to_pos(pi, i, g_edit[i]));
            wchar_t v[48]; fmt_val(pi, i, g_edit[i], v);
            g_rowEdit[i] = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", v, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                           0, 0, 0, 0, g_wnd, (HMENU)(INT_PTR)(ID_ROW + i * 3 + 2), hi, NULL);
            set_font(g_rowEdit[i], g_font);
        }
        set_font(g_rowCtl[i], g_font);
    }
    ReleaseSRWLockShared(&g_pagesLock);
    EnableWindow(g_btnApply, TRUE); EnableWindow(g_btnDefaults, TRUE);
    SetWindowTextW(g_btnApply, L"Apply");
    layout();
    if (p->count) show_help(0);
    status(L"%ls", p->subtitle);
}

static wchar_t *read_text_file(const wchar_t *path)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD sz = GetFileSize(f, NULL), rd = 0;
    if (sz > (1u << 20)) { CloseHandle(f); return NULL; }
    char *raw = malloc(sz + 2); raw[0] = 0;
    ReadFile(f, raw, sz, &rd, NULL); CloseHandle(f);
    raw[rd] = raw[rd + 1] = 0;
    wchar_t *w;
    if (rd >= 2 && (uint8_t)raw[0] == 0xFF && (uint8_t)raw[1] == 0xFE) { w = malloc(rd + 2); memcpy(w, raw + 2, rd); w[(rd - 2) / 2] = 0; }
    else {
        int utf8 = rd >= 3 && (uint8_t)raw[0] == 0xEF && (uint8_t)raw[1] == 0xBB && (uint8_t)raw[2] == 0xBF;
        const char *s = raw + (utf8 ? 3 : 0);
        int n = MultiByteToWideChar(utf8 ? CP_UTF8 : CP_ACP, 0, s, -1, NULL, 0);
        w = malloc((size_t)(n + 1) * 2);
        MultiByteToWideChar(utf8 ? CP_UTF8 : CP_ACP, 0, s, -1, w, n);
    }
    free(raw);
    return w;
}

static void show_ini(int e)
{
    clear_right();
    wchar_t *t = read_text_file(g_ent[e].ini);
    SetWindowTextW(g_iniEdit, t ? t : L"");
    free(t);
    ShowWindow(g_iniEdit, SW_SHOW);
    SetWindowTextW(g_btnApply, L"Save file");
    EnableWindow(g_btnApply, TRUE); EnableWindow(g_btnDefaults, FALSE);
    SetWindowTextW(g_help, L"This mod keeps its settings in its own file, shown here. Edit the values after the = signs and press Save file.\r\nMost mods read the file when the game starts, so restart the game to apply changes.");
    status(L"%ls", g_ent[e].ini);
    layout();
}

static void show_info(void)
{
    clear_right();
    static wchar_t b[8192];
    int n = _snwprintf(b, 8191, L"Hearth Loader " HEARTH_VERSION L" - open source (MIT)\r\n\r\nMods folder: %ls\r\nSettings folder: %ls\r\n\r\n", g_modsDir, g_cfgRoot);
    for (int i = 0; i < g_modCount && n < 7800; i++) {
        const ModInfo *m = &g_mods[i];
        n += _snwprintf(b + n, 8191 - n, L"%ls %ls%ls%ls  -  %ls\r\n", m->name, m->version, m->author[0] ? L"  by " : L"", m->author,
                        m->loaded ? L"running" : m->replacedBy[0] ? L"built into another mod that is on" : L"not started (see the log)");
    }
    if (!g_modCount) n += _snwprintf(b + n, 8191 - n, L"No mods found. Put each mod's .dll and .hearth.ini in the mods folder.\r\n");
    _snwprintf(b + n, 8191 - n, L"\r\nLog files: HearthLoader\\Logs. Loader options: HearthLoader\\HearthLoader.ini.");
    b[8191] = 0;
    SetWindowTextW(g_info, b);
    ShowWindow(g_info, SW_SHOW);
    EnableWindow(g_btnApply, FALSE); EnableWindow(g_btnDefaults, FALSE);
    SetWindowTextW(g_btnApply, L"Apply");
    SetWindowTextW(g_help, L"Pick a mod on the left to change its settings.");
    status(L"");
    layout();
}

static void rebuild_list(void)
{
    SendMessageW(g_list, LB_RESETCONTENT, 0, 0);
    g_entN = 0;
    g_ent[g_entN].kind = ENT_INFO; g_entN++;
    SendMessageW(g_list, LB_ADDSTRING, 0, (LPARAM)L"Loaded mods");
    AcquireSRWLockShared(&g_pagesLock);
    for (int i = 0; i < PAGE_MAX; i++) if (g_pages[i].used) {
        g_ent[g_entN].kind = ENT_PAGE; g_ent[g_entN].index = i; g_entN++;
        SendMessageW(g_list, LB_ADDSTRING, 0, (LPARAM)g_pages[i].title);
    }
    /* mods without a page that have their own settings file */
    for (int m = 0; m < g_modCount; m++) {
        if (!g_mods[m].loaded) continue;
        int hasPage = 0;
        for (int i = 0; i < PAGE_MAX; i++) if (g_pages[i].used && (!_wcsicmp(g_pages[i].owner, g_mods[m].id) || !_wcsicmp(g_pages[i].id, g_mods[m].id))) hasPage = 1;
        if (hasPage) continue;
        wchar_t ini[MAX_PATH];
        _snwprintf(ini, MAX_PATH - 1, L"%ls\\%ls\\%ls.ini", g_cfgRoot, g_mods[m].id, g_mods[m].id); ini[MAX_PATH - 1] = 0;
        if (GetFileAttributesW(ini) == INVALID_FILE_ATTRIBUTES) continue;
        g_ent[g_entN].kind = ENT_INI; g_ent[g_entN].index = m; wcscpy(g_ent[g_entN].ini, ini); g_entN++;
        wchar_t t[160]; _snwprintf(t, 159, L"%ls (file)", g_mods[m].name); t[159] = 0;
        SendMessageW(g_list, LB_ADDSTRING, 0, (LPARAM)t);
    }
    ReleaseSRWLockShared(&g_pagesLock);
}

static void select_entry(int e)
{
    if (e < 0 || e >= g_entN) return;
    g_sel = e;
    SendMessageW(g_list, LB_SETCURSEL, e, 0);
    if (g_ent[e].kind == ENT_INFO) show_info();
    else if (g_ent[e].kind == ENT_PAGE) show_page(g_ent[e].index);
    else show_ini(e);
}

static void apply(void)
{
    if (g_sel < 0) return;
    if (g_ent[g_sel].kind == ENT_INI) {
        int n = GetWindowTextLengthW(g_iniEdit);
        wchar_t *w = malloc((size_t)(n + 1) * 2);
        GetWindowTextW(g_iniEdit, w, n + 1);
        int bytes = WideCharToMultiByte(CP_ACP, 0, w, -1, NULL, 0, NULL, NULL);
        char *a = malloc((size_t)bytes);
        WideCharToMultiByte(CP_ACP, 0, w, -1, a, bytes, NULL, NULL);
        HANDLE f = CreateFileW(g_ent[g_sel].ini, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD wr = 0; int ok = f != INVALID_HANDLE_VALUE && WriteFile(f, a, (DWORD)(bytes - 1), &wr, NULL);
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        free(w); free(a);
        status(ok ? L"Saved. Restart the game to apply." : L"Could not save the file.");
        hlog(L"[Hearth] Settings file %ls %ls from the settings window.", g_ent[g_sel].ini, ok ? L"saved" : L"NOT saved");
        return;
    }
    if (g_pageIdx < 0) return;
    for (uint32_t i = 0; i < g_pages[g_pageIdx].count; i++) if (g_rowEdit[i]) {   /* take typed values */
        wchar_t t[48]; GetWindowTextW(g_rowEdit[i], t, 48);
        wchar_t *end; double d = wcstod(t, &end);
        if (end != t) g_edit[i] = d;
    }
    int rc = settings_commit((uint32_t)g_pageIdx + 1, g_edit, g_pages[g_pageIdx].count);
    show_page(g_pageIdx);
    status(rc == 0 ? L"Applied and saved." : L"Could not apply these settings.");
    hlog(L"[Settings] Page \"%ls\" %ls.", g_pages[g_pageIdx].title, rc == 0 ? L"applied and saved" : L"NOT applied");
}

static void defaults(void)
{
    if (g_pageIdx < 0) return;
    Page *p = &g_pages[g_pageIdx];
    for (uint32_t i = 0; i < p->count; i++) {
        g_edit[i] = p->def[i];
        if (p->type[i] == SET_BOOL) SendMessageW(g_rowCtl[i], BM_SETCHECK, g_edit[i] >= 0.5 ? BST_CHECKED : BST_UNCHECKED, 0);
        else if (p->type[i] == SET_KEY) { wchar_t v[48]; fmt_val(g_pageIdx, i, g_edit[i], v); SetWindowTextW(g_rowEdit[i], v); }
        else { SendMessageW(g_rowCtl[i], TBM_SETPOS, TRUE, val_to_pos(g_pageIdx, i, g_edit[i])); wchar_t v[48]; fmt_val(g_pageIdx, i, g_edit[i], v); SetWindowTextW(g_rowEdit[i], v); }
    }
    status(L"Defaults filled in. Press Apply to keep them.");
}

static void hide_window(void)
{
    ShowWindow(g_wnd, SW_HIDE);
    game_cursor(0);
    if (g_gameWnd) SetForegroundWindow(g_gameWnd);
}

static LRESULT CALLBACK wnd_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        HINSTANCE hi = ((CREATESTRUCTW *)lp)->hInstance;
        g_wnd = w;
        g_font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        g_fontBold = CreateFontW(-15, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        g_mono = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");
        g_list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", NULL, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                                 0, 0, 0, 0, w, (HMENU)(INT_PTR)ID_LIST, hi, NULL);
        g_help = CreateWindowExW(WS_EX_CLIENTEDGE, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, w, NULL, hi, NULL);
        g_status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP | SS_ENDELLIPSIS | SS_CENTERIMAGE, 0, 0, 0, 0, w, NULL, hi, NULL);
        g_hint = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP | SS_CENTERIMAGE,
                                 0, 0, 0, 0, w, NULL, hi, NULL);
        g_btnApply = CreateWindowExW(0, L"BUTTON", L"Apply", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 0, 0, 0, 0, w, (HMENU)(INT_PTR)ID_APPLY, hi, NULL);
        g_btnDefaults = CreateWindowExW(0, L"BUTTON", L"Defaults", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, w, (HMENU)(INT_PTR)ID_DEFAULTS, hi, NULL);
        g_btnClose = CreateWindowExW(0, L"BUTTON", L"Close", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, w, (HMENU)(INT_PTR)ID_CLOSE, hi, NULL);
        g_iniEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_TABSTOP | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_WANTRETURN,
                                    0, 0, 0, 0, w, (HMENU)(INT_PTR)ID_INI, hi, NULL);
        g_info = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                                 0, 0, 0, 0, w, NULL, hi, NULL);
        for (HWND c = GetWindow(w, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) set_font(c, g_font);
        set_font(g_iniEdit, g_mono); set_font(g_hint, g_fontBold);
        layout();
        return 0;
    }
    case WM_SIZE: layout(); return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO *)lp)->ptMinTrackSize.x = 760; ((MINMAXINFO *)lp)->ptMinTrackSize.y = 560; return 0;
    case WM_CTLCOLORSTATIC:
        if ((HWND)lp == g_hint) { SetTextColor((HDC)wp, RGB(200, 0, 0)); SetBkMode((HDC)wp, TRANSPARENT); return (LRESULT)GetSysColorBrush(COLOR_BTNFACE); }
        if ((HWND)lp == g_help) { SetBkColor((HDC)wp, GetSysColor(COLOR_WINDOW)); return (LRESULT)GetSysColorBrush(COLOR_WINDOW); }
        break;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_ARROW)); return TRUE; }
        break;
    case WM_HSCROLL:
        for (int i = 0; g_pageIdx >= 0 && i < (int)g_pages[g_pageIdx].count; i++) if ((HWND)lp == g_rowCtl[i]) {
            int pos = (int)SendMessageW(g_rowCtl[i], TBM_GETPOS, 0, 0);
            g_edit[i] = pos_to_val(g_pageIdx, i, pos);
            wchar_t v[48]; fmt_val(g_pageIdx, i, g_edit[i], v); SetWindowTextW(g_rowEdit[i], v);
            show_help(i);
        }
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == ID_LIST && code == LBN_SELCHANGE) { select_entry((int)SendMessageW(g_list, LB_GETCURSEL, 0, 0)); return 0; }
        if (id == ID_APPLY) { apply(); return 0; }
        if (id == ID_DEFAULTS) { defaults(); return 0; }
        if (id == ID_CLOSE) { hide_window(); return 0; }
        if (id >= ID_ROW && id < ID_ROW + 3 * SET_MAX && g_pageIdx >= 0) {
            int row = (id - ID_ROW) / 3, part = (id - ID_ROW) % 3;
            if (row >= (int)g_pages[g_pageIdx].count) return 0;
            if (part == 1 && g_pages[g_pageIdx].type[row] == SET_BUTTON && code == BN_CLICKED) {
                settings_press((uint32_t)g_pageIdx + 1, (uint32_t)row);
                show_help(row);
            } else if (part == 1 && g_pages[g_pageIdx].type[row] == SET_BOOL && (code == BN_CLICKED || code == BN_SETFOCUS)) {
                g_edit[row] = SendMessageW(g_rowCtl[row], BM_GETCHECK, 0, 0) == BST_CHECKED ? 1 : 0;
                show_help(row);
            } else if (part == 2 && (code == EN_SETFOCUS)) show_help(row);
            else if (part == 2 && code == EN_KILLFOCUS) {
                wchar_t t[48]; GetWindowTextW(g_rowEdit[row], t, 48);
                const Page *p = &g_pages[g_pageIdx];
                if (p->type[row] == SET_KEY) {
                    unsigned k;
                    if (key_parse(t, &k)) g_edit[row] = k; else status(L"\"%ls\" isn't a key name; kept the old key.", t);
                    wchar_t v[48]; fmt_val(g_pageIdx, row, g_edit[row], v); SetWindowTextW(g_rowEdit[row], v);
                    return 0;
                }
                wchar_t *end; double d = wcstod(t, &end);
                if (end != t && isfinite(d)) {
                    if (d < p->min[row]) d = p->min[row];
                    if (d > p->max[row]) d = p->max[row];
                    if (p->type[row] == SET_INT) d = floor(d + 0.5);
                    g_edit[row] = d;
                }
                wchar_t v[48]; fmt_val(g_pageIdx, row, g_edit[row], v); SetWindowTextW(g_rowEdit[row], v);
                SendMessageW(g_rowCtl[row], TBM_SETPOS, TRUE, val_to_pos(g_pageIdx, row, g_edit[row]));
            } else if (part == 0 && code == STN_CLICKED) show_help(row);
        }
        break;
    }
    case WM_HEARTH_TOGGLE:
        if (IsWindowVisible(w)) { hide_window(); return 0; }
        game_setup();
        rebuild_list();
        if (g_gameWnd) {
            RECT gr, wr; GetWindowRect(g_gameWnd, &gr); GetWindowRect(w, &wr);
            int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
            SetWindowPos(w, HWND_TOPMOST, gr.left + ((gr.right - gr.left) - ww) / 2, gr.top + ((gr.bottom - gr.top) - wh) / 2, 0, 0, SWP_NOSIZE);
        }
        select_entry(g_sel >= 0 && g_sel < g_entN ? g_sel : (g_entN > 1 ? 1 : 0));
        game_cursor(1);
        ShowWindow(w, SW_SHOW);
        SetForegroundWindow(w);
        SetFocus(g_list);
        return 0;
    case WM_CLOSE: hide_window(); return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

static int key_down(UINT vk) { return (GetAsyncKeyState((int)vk) & 0x8000) != 0; }

static DWORD WINAPI ui_thread(LPVOID unused)
{
    (void)unused;
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    HINSTANCE hi = NULL;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void *)&wnd_proc, &hi);
    WNDCLASSEXW wc; memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc; wc.lpfnWndProc = wnd_proc; wc.hInstance = hi;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"HearthSettings";
    RegisterClassExW(&wc);
    CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"Hearth Loader - mod settings",
                    WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME, CW_USEDEFAULT, CW_USEDEFAULT, 900, 640, NULL, NULL, hi, NULL);
    if (!g_wnd) { hlog(L"[Hearth] Could not create the settings window (error %lu).", GetLastError()); return 0; }
    int prev = 0;
    ULONGLONG nextFind = 0;
    for (;;) {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE && IsWindowVisible(g_wnd) && GetForegroundWindow() == g_wnd) { hide_window(); continue; }
            if (!IsDialogMessageW(g_wnd, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
        }
        Sleep(15);
        ULONGLONG t = GetTickCount64();
        if (t >= nextFind) { if (game_setup()) overlay_poll(g_gameWnd); nextFind = t + 1000; }
        if (!g_settingsVk) continue;
        int mods = (key_down(VK_CONTROL) ? 1 : 0) | (key_down(VK_SHIFT) ? 2 : 0) | (key_down(VK_MENU) ? 4 : 0);
        int down = key_down(g_settingsVk) && mods == (int)g_settingsMods;
        if (key_binding_captured()) { prev = down; continue; }   /* the menu is binding a key */
        if (down && !prev) {
            HWND fg = GetForegroundWindow();
            if (fg && fg == g_gameWnd && overlay_active()) { if (!overlay_screen_locked()) InterlockedExchange(&g_menuOpen, !g_menuOpen); }   /* in-game menu (0.9.31: not over a locked screen) */
            else if (fg && (fg == g_wnd || fg == g_gameWnd)) PostMessageW(g_wnd, WM_HEARTH_TOGGLE, 0, 0);        /* fallback window */
        }
        prev = down;
    }
}

void ui_start(void)
{
    overlay_hold_mouse_setup();
    HANDLE t = CreateThread(NULL, 0, ui_thread, NULL, 0, NULL);
    if (t) CloseHandle(t);
}
