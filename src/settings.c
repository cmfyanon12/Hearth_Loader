/*
 * Hearth Loader - settings pages for mods.
 * Copyright (c) 2026 ColtonDev. MIT License (see LICENSE).
 *
 * A mod registers a page of up to 16 settings (on/off, whole number, decimal
 * or key binding; keys are kept as text such as "Shift+F7").
 * Values are kept in <config root>\<page id>\<page id>.ini, [Settings] id=value.
 */
#include "core.h"

Page g_pages[PAGE_MAX];
SRWLOCK g_pagesLock = SRWLOCK_INIT;
static wchar_t g_loadingMod[64];

void settings_set_loading_mod(const wchar_t *modId)
{
    if (modId) { wcsncpy(g_loadingMod, modId, 63); g_loadingMod[63] = 0; }
    else g_loadingMod[0] = 0;
}

static void copy_text(wchar_t *dst, size_t cap, const wchar_t *src, const wchar_t *fallback)
{
    const wchar_t *s = src && src[0] ? src : fallback ? fallback : L"";
    size_t i = 0;
    for (; s[i] && i + 1 < cap; i++) dst[i] = s[i];
    dst[i] = 0;
}

static int id_ok(const wchar_t *id, size_t maxLen)
{
    if (!id || !id[0]) return 0;
    size_t n = 0;
    for (; id[n]; n++) {
        wchar_t c = id[n];
        if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'_' || c == L'-')) return 0;
        if (n >= maxLen) return 0;
    }
    return 1;
}

const wchar_t *settings_loading_mod(void) { return g_loadingMod[0] ? g_loadingMod : NULL; }

static double clamp_value(const Page *p, uint32_t i, double v)
{
    if (!isfinite(v)) v = p->def[i];
    if (p->type[i] == SET_BUTTON) return v > 0 ? floor(v) : 0;      /* a press counter */
    if (p->type[i] == SET_KEY) {              /* vk | mods << 8 */
        unsigned k = v >= 0 && v <= 0x7FF ? (unsigned)v : 0;
        if (!(k & 0xFF)) k = 0;
        return (double)k;
    }
    if (v < p->min[i]) v = p->min[i];
    if (v > p->max[i]) v = p->max[i];
    if (p->type[i] == SET_BOOL) v = v >= 0.5 ? 1 : 0;
    else if (p->type[i] == SET_INT) v = floor(v + 0.5);
    return v;
}

static void format_value(const Page *p, uint32_t i, double v, wchar_t out[48])
{
    if (p->type[i] == SET_KEY) { key_text((unsigned)v, out, 48); return; }
    if (p->type[i] == SET_FLOAT) _snwprintf(out, 47, L"%.6g", v);
    else _snwprintf(out, 47, L"%d", (int)v);
    out[47] = 0;
}

static void save_page(const Page *p)
{
    for (uint32_t i = 0; i < p->count; i++) {
        if (p->type[i] == SET_BUTTON) continue;              /* buttons have nothing to keep */
        wchar_t v[48]; format_value(p, i, p->val[i], v);
        WritePrivateProfileStringW(L"Settings", p->sid[i], v, p->ini);
    }
}

static int reg_page(const HearthPageV1 *pg)
{
    if (!pg || pg->size < offsetof(HearthPageV1, modVersion) || pg->version != 1) return -1;   /* 0.9.31: 0x40 (older SDK) or 0x48 */
    if (!id_ok(pg->id, 47) || pg->count < 1 || pg->count > SET_MAX || !pg->settings) return -1;
    AcquireSRWLockExclusive(&g_pagesLock);
    int slot = -1;
    for (int i = 0; i < PAGE_MAX; i++) {
        if (g_pages[i].used && !_wcsicmp(g_pages[i].id, pg->id)) { ReleaseSRWLockExclusive(&g_pagesLock); return -2; }
        if (!g_pages[i].used && slot < 0) slot = i;
    }
    if (slot < 0) { ReleaseSRWLockExclusive(&g_pagesLock); return -3; }
    Page *p = &g_pages[slot];
    memset(p, 0, sizeof *p);
    copy_text(p->id, 48, pg->id, NULL);
    copy_text(p->title, 64, pg->title, pg->id);
    copy_text(p->subtitle, 64, pg->subtitle, pg->id);
    copy_text(p->owner, 64, g_loadingMod, L"");
    p->modVer[0] = 0;                                            /* 0.9.31: the page's own version, if it sends one */
    if (pg->size >= offsetof(HearthPageV1, modVersion) + sizeof(pg->modVersion) && pg->modVersion && pg->modVersion[0])
        copy_text(p->modVer, 32, pg->modVersion, L"");
    p->count = pg->count;
    p->onApply = pg->onApply; p->user = pg->user;
    for (uint32_t i = 0; i < pg->count; i++) {
        const HearthSettingV1 *s = &pg->settings[i];
        if (s->size < sizeof(HearthSettingV1) || !id_ok(s->id, 31) || s->type < SET_BOOL || s->type > SET_BUTTON) {
            ReleaseSRWLockExclusive(&g_pagesLock); return -1;
        }
        p->type[i] = s->type;
        copy_text(p->sid[i], 32, s->id, NULL);
        copy_text(p->label[i], 64, s->label, s->id);
        /* help text: both lines if given */
        wchar_t h[256] = L"";
        if (s->help && s->help[0]) copy_text(h, 256, s->help, NULL);
        p->choice[i][0] = 0; p->needs[i] = -1; p->needsId[i][0] = 0; p->needsOff[i] = 0; p->section[i][0] = 0; p->lockWhy[i][0] = 0;
        /* help2 may start with tags, joined by ';': "section:Name", "needs:SwitchId", "locked:Reason" (0.9.33),
           then "choices:A|B|C" or a second help line */
        const wchar_t *h2 = s->help2;
        for (int guard = 0; h2 && guard < 5; guard++) {
            wchar_t *dst = NULL; int cap = 0; size_t skip = 0;
            if (!wcsncmp(h2, L"section:", 8)) { dst = p->section[i]; cap = 48; skip = 8; }
            else if (!wcsncmp(h2, L"needs:", 6)) { dst = p->needsId[i]; cap = 32; skip = 6; }
            else if (!wcsncmp(h2, L"locked:", 7)) { dst = p->lockWhy[i]; cap = 128; skip = 7; }
            else break;
            const wchar_t *v = h2 + skip, *e = wcschr(v, L';');
            size_t n = e ? (size_t)(e - v) : wcslen(v);
            if (n >= (size_t)cap) n = (size_t)cap - 1;
            wmemcpy(dst, v, n); dst[n] = 0;
            h2 = e ? e + 1 : NULL;
        }
        if (h2 && !h2[0]) h2 = NULL;
        if (s->type == SET_INT && h2 && !wcsncmp(h2, L"choices:", 8))   /* named buttons, not a second help line */
            copy_text(p->choice[i], 256, h2 + 8, NULL);
        else if (h2 && (!s->help || wcscmp(s->help, h2))) {
            size_t L = wcslen(h);
            if (L && L < 250) { h[L++] = L' '; h[L] = 0; }
            copy_text(h + L, 256 - L, h2, NULL);
        }
        wcscpy(p->help[i], h);
        p->min[i] = s->minValue; p->max[i] = s->maxValue;
        if (p->max[i] < p->min[i]) { double t = p->min[i]; p->min[i] = p->max[i]; p->max[i] = t; }
        if (s->type == SET_KEY) { p->min[i] = 0; p->max[i] = 0x7FF; }
        if (s->type == SET_BUTTON) {      /* button text: shortLabel */
            p->min[i] = 0; p->max[i] = 1e12;
            copy_text(p->btn[i], 32, s->shortLabel, L"Go");
        }
        p->step[i] = s->step > 0 ? s->step : (s->type == SET_FLOAT ? (p->max[i] - p->min[i]) / 100.0 : 1);
        p->def[i] = s->type == SET_BUTTON ? 0 : s->defValue;
        p->def[i] = clamp_value(p, i, p->def[i]);
    }
    for (uint32_t i = 0; i < pg->count; i++)              /* "needs:" names a switch on the same page */
        if (p->needsId[i][0])                              /* 0.9.33: a switch may name itself - it's locked while off */
            for (uint32_t j = 0; j < pg->count; j++)
                if (p->type[j] == SET_BOOL && !_wcsicmp(p->sid[j], p->needsId[i] + (p->needsId[i][0] == L'!'))) {
                    p->needs[i] = (int)j; p->needsOff[i] = p->needsId[i][0] == L'!'; break;
                }
    wchar_t dir[MAX_PATH];
    _snwprintf(dir, MAX_PATH - 1, L"%ls\\%ls", g_cfgRoot, p->id); dir[MAX_PATH - 1] = 0;
    CreateDirectoryW(g_cfgRoot, NULL);
    CreateDirectoryW(dir, NULL);
    _snwprintf(p->ini, MAX_PATH - 1, L"%ls\\%ls.ini", dir, p->id); p->ini[MAX_PATH - 1] = 0;
    for (uint32_t i = 0; i < p->count; i++) {
        wchar_t v[64];
        double val = p->def[i];
        if (p->type[i] == SET_BUTTON) { p->val[i] = 0; continue; }
        if (GetPrivateProfileStringW(L"Settings", p->sid[i], L"\x01", v, 64, p->ini) && v[0] != 1) {
            if (p->type[i] == SET_KEY) {
                unsigned k;
                if (key_parse(v, &k)) val = k;
                else hlog(L"[Settings] %ls: key \"%ls\" not understood; using the default.", p->sid[i], v);
            } else {
                wchar_t *end; double d = wcstod(v, &end);
                if (end != v) val = d;
            }
        } else if (p->type[i] == SET_KEY) val = p->def[i];
        p->val[i] = clamp_value(p, i, val);
    }
    p->used = 1;
    save_page(p);
    ReleaseSRWLockExclusive(&g_pagesLock);
    hlog(L"[Settings] Page \"%ls\" registered (%u settings).", p->title, p->count);
    return slot + 1;
}

static uint32_t page_count(void)
{
    uint32_t n = 0;
    for (int i = 0; i < PAGE_MAX; i++) n += g_pages[i].used;
    return n;
}

/* Index into registered pages (in registration slots). Mods only need this to
   look at pages; the layout is Hearth's own. */
static void *page_record(uint32_t index)
{
    for (int i = 0; i < PAGE_MAX; i++) if (g_pages[i].used && index-- == 0) return &g_pages[i];
    return NULL;
}

static int get_value(uint32_t handle, uint32_t index, double *out)
{
    if (!out || handle < 1 || handle > PAGE_MAX) return -1;
    AcquireSRWLockShared(&g_pagesLock);
    Page *p = &g_pages[handle - 1];
    int r = -1;
    if (p->used && index < p->count) { *out = p->val[index]; r = 0; }
    ReleaseSRWLockShared(&g_pagesLock);
    return r;
}

int settings_commit(uint32_t handle, const double *values, uint32_t count)
{
    if (!values || handle < 1 || handle > PAGE_MAX) return -1;
    AcquireSRWLockExclusive(&g_pagesLock);
    Page *p = &g_pages[handle - 1];
    if (!p->used || count > p->count || count == 0) { ReleaseSRWLockExclusive(&g_pagesLock); return -1; }
    for (uint32_t i = 0; i < count; i++) if (p->type[i] != SET_BUTTON) p->val[i] = clamp_value(p, i, values[i]);
    save_page(p);
    HearthApplyFn fn = p->onApply; void *user = p->user;
    double copy[SET_MAX]; uint32_t n = p->count;
    memcpy(copy, p->val, sizeof copy);
    ReleaseSRWLockExclusive(&g_pagesLock);
    if (fn) fn(user, handle, copy, n);
    return 0;
}

/* the menu's button rows: count a press (no Apply, not saved) */
void settings_press(uint32_t handle, uint32_t index)
{
    if (handle < 1 || handle > PAGE_MAX) return;
    AcquireSRWLockExclusive(&g_pagesLock);
    Page *p = &g_pages[handle - 1];
    if (p->used && index < p->count && p->type[index] == SET_BUTTON) p->val[index] += 1;
    ReleaseSRWLockExclusive(&g_pagesLock);
}

static const HearthSettingsApiV1 k_settingsApi = {
    sizeof(HearthSettingsApiV1), 1, reg_page, page_count, page_record, get_value, settings_commit
};

const HearthSettingsApiV1 *settings_api(void) { return &k_settingsApi; }
