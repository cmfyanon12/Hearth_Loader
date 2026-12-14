/*
 * Hearth Loader - core: start-up, logging, mod discovery and loading.
 * Copyright (c) 2026 ColtonDev. MIT License (see LICENSE).
 */
#include "core.h"

wchar_t g_gameDir[MAX_PATH], g_hearthDir[MAX_PATH], g_modsDir[MAX_PATH], g_cfgRoot[MAX_PATH], g_loaderDir[MAX_PATH];
uint8_t *g_exeBase;
size_t g_exeSize;
ModInfo g_mods[MOD_MAX];
int g_modCount;

wchar_t g_iniPath[MAX_PATH];
wchar_t g_logPath[MAX_PATH];
static HANDLE g_logFile = INVALID_HANDLE_VALUE;
static HANDLE g_console;
static CRITICAL_SECTION g_logLock;
static volatile LONG g_started;

/* ---------------------------------------------------------------- logging */
static void log_write(const wchar_t *line)
{
    EnterCriticalSection(&g_logLock);
    if (g_logFile != INVALID_HANDLE_VALUE) {
        SYSTEMTIME st; GetLocalTime(&st);
        char head[32];
        int hl = _snprintf(head, sizeof head, "%02d:%02d:%02d.%03d ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
        char buf[4096];
        int n = WideCharToMultiByte(CP_UTF8, 0, line, -1, buf, sizeof buf - 3, NULL, NULL);
        if (n > 0) {
            n--;                                   /* drop the terminating zero */
            buf[n++] = '\r'; buf[n++] = '\n';
            DWORD wr;
            WriteFile(g_logFile, head, (DWORD)hl, &wr, NULL);
            WriteFile(g_logFile, buf, (DWORD)n, &wr, NULL);
        }
    }
    if (g_console) {
        DWORD wr;
        WriteConsoleW(g_console, line, (DWORD)wcslen(line), &wr, NULL);
        WriteConsoleW(g_console, L"\r\n", 2, &wr, NULL);
    }
    OutputDebugStringW(line);
    LeaveCriticalSection(&g_logLock);
}

void hlog_raw(const wchar_t *msg)
{
    if (!msg) return;
    /* mods may pass long or multi-line text; write it as given (bounded) */
    wchar_t tmp[2048];
    size_t i = 0;
    for (; msg[i] && i < 2047; i++) tmp[i] = msg[i];
    tmp[i] = 0;
    log_write(tmp);
}

void hlog(const wchar_t *fmt, ...)
{
    wchar_t buf[2048];
    va_list ap; va_start(ap, fmt);
    _vsnwprintf(buf, 2047, fmt, ap);
    va_end(ap);
    buf[2047] = 0;
    log_write(buf);
}

static void open_log(int keep)
{
    wchar_t dir[MAX_PATH], path[MAX_PATH];
    _snwprintf(dir, MAX_PATH - 1, L"%ls\\Logs", g_hearthDir); dir[MAX_PATH - 1] = 0;
    CreateDirectoryW(dir, NULL);
    /* keep the newest `keep - 1` old logs */
    if (keep > 0) {
        wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH - 1, L"%ls\\Hearth-*.log", dir); pat[MAX_PATH - 1] = 0;
        wchar_t names[256][64]; int n = 0;
        WIN32_FIND_DATAW fd;
        HANDLE f = FindFirstFileW(pat, &fd);
        if (f != INVALID_HANDLE_VALUE) {
            do { if (n < 256 && wcslen(fd.cFileName) < 64) wcscpy(names[n++], fd.cFileName); } while (FindNextFileW(f, &fd));
            FindClose(f);
        }
        /* names sort by date (Hearth-YYYYMMDD-HHMMSS) */
        for (int a = 0; a < n; a++) for (int b = a + 1; b < n; b++) if (wcscmp(names[a], names[b]) > 0) {
            wchar_t t[64]; wcscpy(t, names[a]); wcscpy(names[a], names[b]); wcscpy(names[b], t);
        }
        for (int a = 0; a < n - (keep - 1); a++) {
            wchar_t p[MAX_PATH]; _snwprintf(p, MAX_PATH - 1, L"%ls\\%ls", dir, names[a]); p[MAX_PATH - 1] = 0;
            DeleteFileW(p);
        }
    }
    SYSTEMTIME st; GetLocalTime(&st);
    _snwprintf(path, MAX_PATH - 1, L"%ls\\Hearth-%04d%02d%02d-%02d%02d%02d.log", dir,
               st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    path[MAX_PATH - 1] = 0;
    g_logFile = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_logFile != INVALID_HANDLE_VALUE) wcscpy(g_logPath, path);
    if (g_logFile != INVALID_HANDLE_VALUE) { DWORD wr; WriteFile(g_logFile, "\xEF\xBB\xBF", 3, &wr, NULL); }
}

/* ---------------------------------------------------------------- loader ini */
static void ini_default(const wchar_t *sec, const wchar_t *key, const wchar_t *val)
{
    wchar_t cur[64];
    if (!GetPrivateProfileStringW(sec, key, L"", cur, 64, g_iniPath)) WritePrivateProfileStringW(sec, key, val, g_iniPath);
}

static int g_disabledCount;
static wchar_t g_disabled[MOD_MAX][64];
static int g_consoleOn;

static void read_loader_ini(void)
{
    _snwprintf(g_iniPath, MAX_PATH - 1, L"%ls\\HearthLoader.ini", g_hearthDir); g_iniPath[MAX_PATH - 1] = 0;
    /* very early versions kept mods elsewhere; Hearth now has its own folders */
    if (GetPrivateProfileIntW(L"Loader", L"IniVersion", 1, g_iniPath) < 2) {
        WritePrivateProfileStringW(L"Loader", L"ModsFolder", L"HearthLoader\\Mods", g_iniPath);
        WritePrivateProfileStringW(L"Loader", L"ConfigFolder", L"HearthLoader\\Config", g_iniPath);
        WritePrivateProfileStringW(L"Loader", L"IniVersion", L"2", g_iniPath);
    }
    ini_default(L"Loader", L"ModsFolder", L"HearthLoader\\Mods");
    ini_default(L"Loader", L"ConfigFolder", L"HearthLoader\\Config");
    ini_default(L"Loader", L"DisabledMods", L"");
    ini_default(L"Loader", L"LogsToKeep", L"10");
    ini_default(L"Loader", L"Console", L"0");
    ini_default(L"UI", L"SettingsKey", L"F10");
    wchar_t v[512];
    GetPrivateProfileStringW(L"Loader", L"ModsFolder", L"HearthLoader\\Mods", v, 512, g_iniPath);
    _snwprintf(g_modsDir, MAX_PATH - 1, L"%ls\\%ls", g_gameDir, v); g_modsDir[MAX_PATH - 1] = 0;
    GetPrivateProfileStringW(L"Loader", L"ConfigFolder", L"HearthLoader\\Config", v, 512, g_iniPath);
    _snwprintf(g_cfgRoot, MAX_PATH - 1, L"%ls\\%ls", g_gameDir, v); g_cfgRoot[MAX_PATH - 1] = 0;
    /* the "loader folder" handed to mods: Hearth's own */
    wcsncpy(g_loaderDir, g_hearthDir, MAX_PATH - 1);
    GetPrivateProfileStringW(L"Loader", L"DisabledMods", L"", v, 512, g_iniPath);
    for (wchar_t *ctx = NULL, *tok = wcstok_s(v, L",; ", &ctx); tok && g_disabledCount < MOD_MAX; tok = wcstok_s(NULL, L",; ", &ctx))
        wcsncpy(g_disabled[g_disabledCount++], tok, 63);
    g_consoleOn = GetPrivateProfileIntW(L"Loader", L"Console", 0, g_iniPath) != 0;
    GetPrivateProfileStringW(L"UI", L"SettingsKey", L"F10", v, 64, g_iniPath);
    unsigned kv = 0x79;   /* F10 */
    if (!key_parse(v, &kv)) hlog(L"[Menu] SettingsKey=%ls not understood; using F10.", v);
    g_settingsVk = kv & 0xFF; g_settingsMods = (kv >> 8) & 7;
}

/* ---------------------------------------------------------------- mods */
static int is_disabled(const wchar_t *id)
{
    for (int i = 0; i < g_disabledCount; i++) if (!_wcsicmp(g_disabled[i], id)) return 1;
    return 0;
}

int mod_wanted_on(const wchar_t *id) { return !is_disabled(id); }

/* The on/off switch: updates DisabledMods in HearthLoader.ini. A mod can't be
   started or stopped safely mid-game, so this applies on the next start. */
void mod_set_wanted(const wchar_t *id, int on)
{
    int found = -1;
    for (int i = 0; i < g_disabledCount; i++) if (!_wcsicmp(g_disabled[i], id)) found = i;
    if (on && found >= 0) { for (int i = found; i < g_disabledCount - 1; i++) wcscpy(g_disabled[i], g_disabled[i + 1]); g_disabledCount--; }
    else if (!on && found < 0 && g_disabledCount < MOD_MAX) { wcsncpy(g_disabled[g_disabledCount], id, 63); g_disabled[g_disabledCount++][63] = 0; }
    else return;
    wchar_t v[MOD_MAX * 66] = L"";
    for (int i = 0; i < g_disabledCount; i++) { if (i) wcscat(v, L","); wcscat(v, g_disabled[i]); }
    WritePrivateProfileStringW(L"Loader", L"DisabledMods", v, g_iniPath);
    hlog(L"[Hearth] %ls switched %ls (from the next start). DisabledMods=%ls", id, on ? L"on" : L"off", v);
}

static void scan_pattern(const wchar_t *suffix)
{
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH - 1, L"%ls\\*%ls", g_modsDir, suffix); pat[MAX_PATH - 1] = 0;
    size_t sl = wcslen(suffix);
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW(pat, &fd);
    if (f == INVALID_HANDLE_VALUE) return;
    do {
        if (g_modCount >= MOD_MAX) break;
        wchar_t base[MAX_PATH]; wcsncpy(base, fd.cFileName, MAX_PATH - 1); base[MAX_PATH - 1] = 0;
        size_t L = wcslen(base);
        if (L <= sl) continue;
        base[L - sl] = 0;
        ModInfo *m = &g_mods[g_modCount];
        memset(m, 0, sizeof *m);
        _snwprintf(m->ini, MAX_PATH - 1, L"%ls\\%ls", g_modsDir, fd.cFileName);
        _snwprintf(m->dll, MAX_PATH - 1, L"%ls\\%ls.dll", g_modsDir, base);
        GetPrivateProfileStringW(L"Mod", L"Id", base, m->id, 64, m->ini);
        GetPrivateProfileStringW(L"Mod", L"Name", m->id, m->name, 96, m->ini);
        GetPrivateProfileStringW(L"Mod", L"Version", L"", m->version, 32, m->ini);
        GetPrivateProfileStringW(L"Mod", L"Author", L"", m->author, 64, m->ini);
        GetPrivateProfileStringW(L"Mod", L"Depends", L"", m->depends, 256, m->ini);
        GetPrivateProfileStringW(L"Mod", L"Replaces", L"", m->replaces, 256, m->ini);
        GetPrivateProfileStringW(L"Mod", L"Tags", L"", m->tags, 256, m->ini);
        GetPrivateProfileStringW(L"Mod", L"NexusUrl", L"", m->nexusUrl, 256, m->ini);
#if !HEARTH_NEXUS
        GetPrivateProfileStringW(L"Mod", L"ModHoldUrl", L"", m->modholdUrl, 256, m->ini);
#endif
        m->requiredHearth = GetPrivateProfileIntW(L"Mod", L"RequiredHearth", 1, m->ini);
        m->requiredSdk = GetPrivateProfileIntW(L"Mod", L"RequiredSDK", 1, m->ini);
        m->requiredHooks = GetPrivateProfileIntW(L"Mod", L"RequiredHooks", 0, m->ini);
        m->requiredCameraHooks = GetPrivateProfileIntW(L"Mod", L"RequiredCameraHooks", 0, m->ini);
        if (GetFileAttributesW(m->dll) == INVALID_FILE_ATTRIBUTES) { hlog(L"[Hearth] %ls: %ls.dll is missing; skipped.", m->id, base); continue; }
        int dup = 0;                       /* the same mod listed twice */
        for (int i = 0; i < g_modCount; i++) if (!_wcsicmp(g_mods[i].dll, m->dll)) dup = 1;
        if (dup) continue;
        g_modCount++;
    } while (FindNextFileW(f, &fd));
    FindClose(f);
}

static void scan_mods(void)
{
    CreateDirectoryW(g_modsDir, NULL);
    scan_pattern(L".hearth.ini");
    if (!g_modCount) { hlog(L"[Hearth] No mods found in %ls", g_modsDir); return; }
    /* alphabetical by file name */
    for (int a = 0; a < g_modCount; a++) for (int b = a + 1; b < g_modCount; b++)
        if (_wcsicmp(g_mods[a].dll, g_mods[b].dll) > 0) { ModInfo t = g_mods[a]; g_mods[a] = g_mods[b]; g_mods[b] = t; }
}

static ModInfo *find_mod(const wchar_t *id)
{
    for (int i = 0; i < g_modCount; i++) if (!_wcsicmp(g_mods[i].id, id)) return &g_mods[i];
    return NULL;
}

static void load_mod(ModInfo *m, int depth);

static int deps_ok(ModInfo *m, int depth)
{
    wchar_t d[256]; wcsncpy(d, m->depends, 255); d[255] = 0;
    for (wchar_t *ctx = NULL, *tok = wcstok_s(d, L",; ", &ctx); tok; tok = wcstok_s(NULL, L",; ", &ctx)) {
        ModInfo *dep = find_mod(tok);
        if (!dep) { hlog(L"[Hearth] %ls needs %ls, which isn't installed; skipped.", m->id, tok); return 0; }
        if (!dep->loaded && !dep->failed) load_mod(dep, depth + 1);
        if (!dep->loaded) { hlog(L"[Hearth] %ls needs %ls, which didn't load; skipped.", m->id, tok); return 0; }
    }
    return 1;
}

typedef void (*ModInitV1Fn)(const HearthInitV1 *ctx);
typedef void (*ModInitializeFn)(HearthLogFn log);

static void load_mod(ModInfo *m, int depth)
{
    if (m->loaded || m->failed) return;
    if (depth > 16) { m->failed = 1; hlog(L"[Hearth] %ls: dependency loop; skipped.", m->id); return; }
    m->failed = 1;                                          /* until it succeeds; also breaks loops */
    if (is_disabled(m->id)) { m->offAtStart = 1; hlog(L"[Hearth] %ls is switched off (HearthLoader.ini, DisabledMods); skipped.", m->id); return; }
    /* 0.9.26: a mod that another running mod carries inside itself ([Mod] Replaces= in that mod's .hearth.ini) is not started -
       two copies of the same mod in one game conflict. Mods with a Replaces list are started first (HearthStart). */
    for (int i = 0; i < g_modCount; i++) { ModInfo *r = &g_mods[i]; if (r == m || !r->loaded || !r->replaces[0]) continue;
        wchar_t d[256]; wcsncpy(d, r->replaces, 255); d[255] = 0;
        for (wchar_t *ctx = NULL, *tok = wcstok_s(d, L",; ", &ctx); tok; tok = wcstok_s(NULL, L",; ", &ctx))
            if (!_wcsicmp(tok, m->id)) { wcsncpy(m->replacedBy, r->id, 63); m->replacedBy[63] = 0;
                hlog(L"[Hearth] %ls is not started: %ls is on and carries its own copy of it (the two together conflict). Switch %ls off to use the stand-alone %ls.", m->id, r->id, r->id, m->id);
                return; } }
    if (m->requiredHearth > HEARTH_API_VERSION || m->requiredSdk > 1 || m->requiredHooks > 1 || m->requiredCameraHooks > 1) {
        hlog(L"[Hearth] %ls needs a newer Hearth Loader; skipped.", m->id);
        return;
    }
    if (!deps_ok(m, depth)) return;
    static wchar_t cfgDirs[MOD_MAX][MAX_PATH];
    wchar_t *cfg = cfgDirs[m - g_mods];
    _snwprintf(cfg, MAX_PATH - 1, L"%ls\\%ls", g_cfgRoot, m->id); cfg[MAX_PATH - 1] = 0;
    CreateDirectoryW(g_cfgRoot, NULL);
    CreateDirectoryW(cfg, NULL);
    hlog(L"[Hearth] Loading %ls %ls", m->name, m->version);
    settings_set_loading_mod(m->id);
    m->module = LoadLibraryW(m->dll);
    if (!m->module) { hlog(L"[Hearth] %ls could not be loaded (Windows error %lu).", m->id, GetLastError()); settings_set_loading_mod(NULL); return; }
    ModInitV1Fn init = (ModInitV1Fn)(void *)GetProcAddress(m->module, "HearthModInitialize");
    ModInitializeFn old = (ModInitializeFn)(void *)GetProcAddress(m->module, "ModInitialize");
    if (init) {
        static HearthInitV1 ctxs[MOD_MAX];
        HearthInitV1 *ctx = &ctxs[m - g_mods];
        memset(ctx, 0, sizeof *ctx);
        ctx->size = sizeof *ctx; ctx->version = 1; ctx->log = hlog_raw;
        ctx->configDir = cfg; ctx->loaderDir = g_loaderDir;
        init(ctx);
    } else if (old) {
        old(hlog_raw);
    } else {
        hlog(L"[Hearth] %ls has no HearthModInitialize; left loaded but not started.", m->id);
    }
    settings_set_loading_mod(NULL);
    m->failed = 0; m->loaded = 1;
}

/* 0.9.28 (Colton: "can this be instant?"): shown as soon as the game window is there to show it on (was a fixed 15 s) */
static DWORD WINAPI replaced_note(LPVOID p) { for (int i = 0; i < 600 && !hearth_overlay_ready(); i++) Sleep(100); Sleep(700); hearth_notify((const wchar_t *)p, 0); return 0; }
/* ---------------------------------------------------------------- start */
__declspec(dllexport) int HearthStart(const wchar_t *gameDir)
{
    if (InterlockedExchange(&g_started, 1)) return 0;
    InitializeCriticalSection(&g_logLock);
    wcsncpy(g_gameDir, gameDir, MAX_PATH - 1);
    _snwprintf(g_hearthDir, MAX_PATH - 1, L"%ls\\HearthLoader", g_gameDir);
    g_exeBase = (uint8_t *)GetModuleHandleW(NULL);
    {
        IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)g_exeBase;
        IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(g_exeBase + dos->e_lfanew);
        g_exeSize = nt->OptionalHeader.SizeOfImage;
    }
    read_loader_ini();
    open_log(GetPrivateProfileIntW(L"Loader", L"LogsToKeep", 10, g_iniPath));
    if (g_consoleOn && AllocConsole()) {
        SetConsoleTitleW(L"Hearth Loader");
        g_console = GetStdHandle(STD_OUTPUT_HANDLE);
    }
    hlog(L"[Hearth] Hearth Loader " HEARTH_VERSION L" (open source, MIT). Game: %ls", g_gameDir);
    addrlib_init();         /* the Address Library: game things by name, before any mod asks */
    content_init();         /* content packs (HearthLoader\\Content): hooked before the game opens its packages */
#if HEARTH_NEXUS
    hlog(L"[Hearth] CHECK ok: links - Nexus build (Nexus and GitHub buttons only).");
#else
    hlog(L"[Hearth] CHECK ok: links - full build (Nexus, ModHold and GitHub buttons).");
#endif
    hlog(L"[Hearth] Mods: %ls", g_modsDir);
    hlog(L"[Hearth] Settings: %ls", g_cfgRoot);
    notify_init();          /* Hearth's own page (messages and font), before the mods' */
    scan_mods();
    for (int i = 0; i < g_modCount; i++) if (g_mods[i].replaces[0]) load_mod(&g_mods[i], 0);   /* 0.9.26: the mods that carry others first */
    for (int i = 0; i < g_modCount; i++) load_mod(&g_mods[i], 0);
    {   /* 0.9.26 (Colton): say on screen which mods were left off because a running mod carries its own copy of them. No restart is
           needed - they were never started this time. Shown a little later, once the game window is up. */
        static wchar_t msg[700]; int n = 0; const wchar_t *by = NULL; wchar_t list[400] = L"";
        for (int i = 0; i < g_modCount; i++) if (g_mods[i].replacedBy[0]) { ModInfo *r = find_mod(g_mods[i].replacedBy); by = r ? r->name : g_mods[i].replacedBy;
            if (wcslen(list) + wcslen(g_mods[i].name) + 4 < 400) { if (n) wcscat(list, L", "); wcscat(list, g_mods[i].name); } n++; }
        if (n) { _snwprintf(msg, 699, L"Hearth left %d mod%ls off (%ls): %ls is on and has %ls built in. Switch %ls off to use the stand-alone mod%ls.", n, n == 1 ? L"" : L"s", list, by, n == 1 ? L"it" : L"them", by, n == 1 ? L"" : L"s"); msg[699] = 0;
            hlog(L"[Hearth] %ls", msg);
            HANDLE th = CreateThread(NULL, 0, replaced_note, msg, 0, NULL); if (th) CloseHandle(th); } }
    int ok = 0; for (int i = 0; i < g_modCount; i++) ok += g_mods[i].loaded;
    hlog(L"[Hearth] %d of %d mods started. Settings window: %ls.", ok, g_modCount,
         g_settingsVk ? L"see HearthLoader.ini [UI] SettingsKey (F10 by default)" : L"no key set");
    assets_dev_extract(g_iniPath);
    assets_dev_list(g_iniPath);
    ui_start();
    return 1;
}

/* ---- the loader interface (hearth_sdk.h) ---- */
__declspec(dllexport) const void *HearthGetSettingsApi(uint32_t version) { return version == 1 ? (const void *)settings_api() : NULL; }
__declspec(dllexport) const void *HearthGetHooksApi(uint32_t version) { return version == 1 ? hooks_api() : NULL; }
__declspec(dllexport) const void *HearthGetCameraHookHost(uint32_t version) { return version == 1 ? camera_host() : NULL; }
__declspec(dllexport) const void *HearthGetCallHookApi(uint32_t version) { return version == 1 ? call_hook_api() : NULL; }
__declspec(dllexport) const void *HearthGetPatchApi(uint32_t version) { return version == 1 ? patch_api() : NULL; }   /* 0.9.31 */
__declspec(dllexport) const void *HearthGetNotifyApi(uint32_t version) { return version == 1 ? notify_api() : NULL; }
__declspec(dllexport) const void *HearthGetPanelApi(uint32_t version) { return version == 1 ? panel_api() : NULL; }
__declspec(dllexport) const void *HearthGetAddressApi(uint32_t version) { return version == 1 ? address_api() : NULL; }

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(inst);
    return TRUE;
}
