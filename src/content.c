/* Hearth content: new and replaced game content, without changing any game file.
 *
 * The game keeps its content in packages (Resource.rpk, Objlib.rpk, CharExt.rpk ...): a sorted list of named
 * entries, then the data. In memory each package is a library object (TPackageLibrary, TCachedTextureLib -
 * read from the file when asked; TMemBlockLibrary - the whole package held in memory). Every library has a
 * method that reads its list ("Update") and one that gives an entry's data ("Read").
 *
 * Content packs live in HearthLoader\Content\<pack>\ :
 *   <Package>\<entry name>   one file per entry (the name as the game knows it, e.g. "hair hula01")
 *   <Package>.rpk            a package in the game's own format (entries taken from it)
 * When the game reads a package's list, Hearth adds the packs' entries for that package (or, for a name the
 * package already has, replaces it); when the game asks for one of them, Hearth hands over the pack's data.
 * The game's files are only ever read by the game itself.
 */
#include "core.h"

#define CE_MAX 8192
typedef struct {
    char     pkg[40];            /* package, lower case ("charext") */
    char     name[16];           /* entry, lower case, as the game stores it */
    wchar_t  pack[64];           /* the content pack it came from */
    wchar_t  file[MAX_PATH];     /* where the data is */
    uint32_t off, size, fmt;
    uint8_t *mem;                /* loaded (for libraries that hand out pointers) */
    uint8_t  replaced, added;
} CEnt;
static CEnt *g_ce; static int g_cn;
static CRITICAL_SECTION g_clock; static int g_clockInit;
static int g_logReads;            /* HearthLoader.ini [Content] LogReads=1: every entry the game reads, logged (for finding where things are) */
static volatile LONG g_readsLogged;
static void lower(char *s);
/* ---- new items (a pack's Items.txt) ----
   "New name = Template name" or "New name = Template name, factory FactoryName": a new library item made from a
   copy of an existing one (the template's record in the game's item database, Resource\objdb.rdb), with its own
   name (at most 15 letters) and, if given, its own weapon recipe (a Factories entry - the pack can add one).
   Hearth adds them to the database as the game reads it, after the game's own items (new ids, in pack order). */
#define IT_MAX 256
typedef struct { char name[16], tmpl[32], factory[16]; wchar_t pack[64]; int nst; uint8_t stK[16]; int32_t stV[16]; } ItemDef;
/* stats a line can set ("..., impact 200, value 900"): where they are in the record's parts (a record is a row of
   parts {u32 kind, u32 length}: 0x100000 the object - value; 0x4000 a weapon (104 bytes: made from a recipe) -
   weight, balance, impact, thrust, slash, crush, pierce, quality, wear; 0x1000 clothing/armour - impact, slash,
   crush, pierce (protection), encumbrance, quality, wear) */
enum { ST_VALUE, ST_WEIGHT, ST_BALANCE, ST_IMPACT, ST_THRUST, ST_SLASH, ST_CRUSH, ST_PIERCE, ST_QUALITY, ST_WEAR, ST_ENC, ST_N };
static const char *const k_stName[ST_N] = { "value", "weight", "balance", "impact", "thrust", "slash", "crush", "pierce", "quality", "wear", "encumbrance" };
static ItemDef g_it[IT_MAX]; static int g_itN; 
static void items_merge(void *out, uint32_t len);
static int g_strDone; static void strings_predict(uint8_t *lib); static void strings_merge(void *out, uint32_t len);
static char g_dump[512];            /* HearthLoader.ini [Content] Dump=objdb.rdb,objstrings.rdb: copies of those entries, as the game reads them, to HearthLoader\Cache\Dump (for study) */
static void dump_entry(const char *name16, const uint8_t *data, uint32_t size)
{
    if (!g_dump[0] || !data || !size) return;
    char nm[17] = { 0 }; memcpy(nm, name16, 16);
    char list[520]; snprintf(list, sizeof list, ",%s,", g_dump); lower(list);
    char key[24]; snprintf(key, sizeof key, ",%s,", nm); if (!strstr(list, key)) return;
    wchar_t d[MAX_PATH], f[MAX_PATH]; _snwprintf(d, MAX_PATH - 1, L"%ls\\Cache", g_hearthDir); d[MAX_PATH - 1] = 0; CreateDirectoryW(d, NULL);
    _snwprintf(d, MAX_PATH - 1, L"%ls\\Cache\\Dump", g_hearthDir); d[MAX_PATH - 1] = 0; CreateDirectoryW(d, NULL);
    _snwprintf(f, MAX_PATH - 1, L"%ls\\%hs", d, nm); f[MAX_PATH - 1] = 0;
    if (GetFileAttributesW(f) != INVALID_FILE_ATTRIBUTES) return;            /* once */
    HANDLE h = CreateFileW(f, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD w = 0; WriteFile(h, data, size, &w, NULL); CloseHandle(h);
    hlog(L"[Content] Dump: %hs copied to Cache\\Dump (%u bytes).", nm, size);
}

static void lower(char *s) { for (; *s; s++) if (*s >= 'A' && *s <= 'Z') *s += 32; }

static CEnt *ce_new(const wchar_t *pack, const char *pkg, const char *name, const wchar_t *file, uint32_t off, uint32_t size, uint32_t fmt)
{
    if (strlen(name) > 15 || !name[0]) { hlog(L"[Content] %ls: entry \"%hs\" skipped - names are at most 15 letters.", pack, name); return NULL; }
    char p[40], n[16]; strncpy(p, pkg, 39); p[39] = 0; lower(p); strncpy(n, name, 15); n[15] = 0; lower(n);
    for (int i = 0; i < g_cn; i++)                               /* the same entry in two packs: the later pack wins */
        if (!strcmp(g_ce[i].pkg, p) && !strcmp(g_ce[i].name, n)) {
            hlog(L"[Content] %hs\\%hs: in %ls and %ls - %ls's is used.", p, n, g_ce[i].pack, pack, pack);
            g_cn--; memmove(&g_ce[i], &g_ce[i + 1], sizeof(CEnt) * (size_t)(g_cn - i)); break;
        }
    if (g_cn >= CE_MAX) return NULL;
    CEnt *e = &g_ce[g_cn++]; memset(e, 0, sizeof *e);
    strcpy(e->pkg, p); strcpy(e->name, n); wcsncpy(e->pack, pack, 63);
    wcsncpy(e->file, file, MAX_PATH - 1); e->off = off; e->size = size; e->fmt = fmt;
    return e;
}

static void scan_rpk(const wchar_t *pack, const wchar_t *path, const char *pkg)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    uint32_t hdr[2]; DWORD rd = 0; int n = 0;
    LARGE_INTEGER fs; GetFileSizeEx(f, &fs);
    if (ReadFile(f, hdr, 8, &rd, NULL) && rd == 8 && hdr[0] == 0xAFBF0C01u && hdr[1] % 32 == 0 && hdr[1] < (16u << 20) && 8 + (LONGLONG)hdr[1] <= fs.QuadPart) {
        uint8_t *dir = (uint8_t *)malloc(hdr[1]);
        if (dir && ReadFile(f, dir, hdr[1], &rd, NULL) && rd == hdr[1])
            for (uint32_t k = 0; k < hdr[1] / 32; k++) {
                const uint8_t *r = dir + 32 * k; char nm[17] = { 0 }; memcpy(nm, r, 16);
                uint32_t pos = *(const uint32_t *)(r + 16), sz = *(const uint32_t *)(r + 20), fmt = *(const uint32_t *)(r + 24);
                if (8 + (LONGLONG)hdr[1] + pos + sz > fs.QuadPart) { hlog(L"[Content] %ls: %ls entry \"%hs\" runs past the file's end - skipped.", pack, path, nm); continue; }
                if (ce_new(pack, pkg, nm, path, 8 + hdr[1] + pos, sz, fmt)) n++;
            }
        free(dir);
    } else hlog(L"[Content] %ls: %ls isn't a package in the game's format - skipped.", pack, path);
    CloseHandle(f);
    hlog(L"[Content] %ls: %d entr%ls for %hs (from %hs.rpk).", pack, n, n == 1 ? L"y" : L"ies", pkg, pkg);
}

static void scan_dir(const wchar_t *pack, const wchar_t *dir, const char *pkg)
{
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH - 1, L"%ls\\*", dir); pat[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd); int n = 0;
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (fd.nFileSizeHigh || fd.nFileSizeLow > (256u << 20)) continue;
        char nm[64]; if (!WideCharToMultiByte(CP_ACP, 0, fd.cFileName, -1, nm, sizeof nm, NULL, NULL)) continue;
        wchar_t full[MAX_PATH]; _snwprintf(full, MAX_PATH - 1, L"%ls\\%ls", dir, fd.cFileName); full[MAX_PATH - 1] = 0;
        if (ce_new(pack, pkg, nm, full, 0, fd.nFileSizeLow, 0)) n++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    hlog(L"[Content] %ls: %d entr%ls for %hs.", pack, n, n == 1 ? L"y" : L"ies", pkg);
}

static void scan_items(const wchar_t *pack, const wchar_t *path)
{
    FILE *f = _wfopen(path, L"r"); if (!f) return;
    char ln[256]; int n = 0, line = 0;
    while (fgets(ln, sizeof ln, f)) {
        line++;
        char *c = strchr(ln, '#'); if (c) *c = 0;
        char *eq = strchr(ln, '='); if (!eq) continue;
        *eq = 0; char *a = ln, *b = eq + 1, *fac = NULL;
        char *rest = strchr(b, ','); if (rest) *rest++ = 0;
        #define TRIM(x) do { while (*x == ' ' || *x == '\t') x++; size_t L_ = strlen(x); while (L_ && (x[L_ - 1] == ' ' || x[L_ - 1] == '\t' || x[L_ - 1] == '\r' || x[L_ - 1] == '\n')) x[--L_] = 0; } while (0)
        TRIM(a); TRIM(b);
        int nst = 0, bad = 0; uint8_t stK[16]; int32_t stV[16]; char facBuf[64] = "";
        while (rest && *rest) {                                       /* ", factory Name", ", impact 200" ... */
            char *nx = strchr(rest, ','); if (nx) *nx++ = 0;
            char *kv = rest; TRIM(kv); rest = nx;
            if (!kv[0]) continue;
            char key[32] = "", val[64] = ""; if (sscanf(kv, "%31s %63s", key, val) != 2) { bad = 1; continue; }
            if (!_stricmp(key, "factory") || !_stricmp(key, "recipe")) { strncpy(facBuf, val, 63); continue; }
            int k = 0; while (k < ST_N && _stricmp(key, k_stName[k])) k++;
            if (k == ST_N || nst >= 16) { hlog(L"[Content] %ls: Items.txt line %d - \"%hs\" isn't a stat Hearth knows - left out.", pack, line, key); continue; }
            long v = strtol(val, NULL, 0); long mx = k == ST_VALUE ? 65535 : 255;
            if (v < 0 || v > mx) { hlog(L"[Content] %ls: Items.txt line %d - %hs %ld is out of range (0-%ld) - left out.", pack, line, key, v, mx); continue; }
            stK[nst] = (uint8_t)k; stV[nst] = (int32_t)v; nst++;
        }
        (void)bad; if (facBuf[0]) fac = facBuf;
        if (!a[0] || !b[0]) continue;
        if (strlen(a) > 15 || strlen(b) > 31 || (fac && strlen(fac) > 15)) { hlog(L"[Content] %ls: Items.txt line %d - a name is too long (at most 15 letters) - skipped.", pack, line); continue; }
        if (g_itN >= IT_MAX) break;
        ItemDef *d = &g_it[g_itN++]; memset(d, 0, sizeof *d);
        strcpy(d->name, a); strcpy(d->tmpl, b); if (fac && fac[0]) strcpy(d->factory, fac); wcsncpy(d->pack, pack, 63);
        d->nst = nst; memcpy(d->stK, stK, (size_t)nst); memcpy(d->stV, stV, sizeof(int32_t) * (size_t)nst); n++;
    }
    fclose(f);
    hlog(L"[Content] %ls: %d new item(s) in Items.txt.", pack, n);
}
static void content_scan(void)
{
    wchar_t root[MAX_PATH], pat[MAX_PATH]; _snwprintf(root, MAX_PATH - 1, L"%ls\\Content", g_hearthDir); root[MAX_PATH - 1] = 0;
    CreateDirectoryW(root, NULL);
    _snwprintf(pat, MAX_PATH - 1, L"%ls\\*", root); pat[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd); int packs = 0;
    if (h == INVALID_HANDLE_VALUE) return;
    do {                                                          /* packs in name order (FindFirstFile on NTFS) */
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.' || fd.cFileName[0] == L'_') continue;   /* "_name": switched off */
        packs++;
        wchar_t pdir[MAX_PATH], ipat[MAX_PATH]; _snwprintf(pdir, MAX_PATH - 1, L"%ls\\%ls", root, fd.cFileName); pdir[MAX_PATH - 1] = 0;
        _snwprintf(ipat, MAX_PATH - 1, L"%ls\\*", pdir); ipat[MAX_PATH - 1] = 0;
        WIN32_FIND_DATAW id; HANDLE h2 = FindFirstFileW(ipat, &id);
        if (h2 == INVALID_HANDLE_VALUE) continue;
        do {
            if (id.cFileName[0] == L'.') continue;
            char pkg[40]; if (!WideCharToMultiByte(CP_ACP, 0, id.cFileName, -1, pkg, sizeof pkg, NULL, NULL)) continue;
            wchar_t full[MAX_PATH]; _snwprintf(full, MAX_PATH - 1, L"%ls\\%ls", pdir, id.cFileName); full[MAX_PATH - 1] = 0;
            if (id.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) scan_dir(fd.cFileName, full, pkg);
            else if (!_stricmp(pkg, "Items.txt")) scan_items(fd.cFileName, full);
            else { char *dot = strrchr(pkg, '.'); if (dot && !_stricmp(dot, ".rpk")) { *dot = 0; scan_rpk(fd.cFileName, full, pkg); } }
        } while (FindNextFileW(h2, &id));
        FindClose(h2);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    hlog(L"[Content] %d content pack(s), %d entr%ls, %d new item(s).", packs, g_cn, g_cn == 1 ? L"y" : L"ies", g_itN);
}

/* ---- the game's libraries ---- */
typedef struct { uint8_t name[16]; uint32_t pos, size, fmt, flags; } LibEnt;
static char (*g_addEntry)(void *lib, const char *name, int32_t *index);
static void (*g_dynSetlen)(void *arr, int64_t len);

static void lib_pkg(uint8_t *lib, char out[40])                  /* its package, from its file name: "C:\..\CharExt.rpk" -> "charext" */
{
    out[0] = 0;
    const char *src = *(const char **)(lib + 0x18);
    if (!src || IsBadReadPtr(src, 4)) return;
    const char *b = src; for (const char *p = src; *p && p - src < 1024; p++) if (*p == '\\' || *p == '/') b = p + 1;
    int i = 0; while (b[i] && b[i] != '.' && i < 39) { out[i] = b[i]; i++; } out[i] = 0; lower(out);
}
static CEnt *find_ce(const char *pkg, const uint8_t *name16)
{
    char n[17] = { 0 }; memcpy(n, name16, 16);
    for (int i = 0; i < g_cn; i++) if (!strcmp(g_ce[i].pkg, pkg) && !strcmp(g_ce[i].name, n)) return &g_ce[i];
    return NULL;
}
static int ce_read(CEnt *e, uint8_t *dst)                        /* the entry's bytes, from its pack */
{
    if (e->mem) { memcpy(dst, e->mem, e->size); return 1; }
    HANDLE f = CreateFileW(e->file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER at; at.QuadPart = e->off; DWORD rd = 0;
    int ok = SetFilePointerEx(f, at, NULL, FILE_BEGIN) && ReadFile(f, dst, e->size, &rd, NULL) && rd == e->size;
    CloseHandle(f);
    return ok;
}

/* the library read its list: add / replace the packs' entries */
static int g_libsSeen;
static void overlay(uint8_t *lib, const wchar_t *kind, int inMemory)
{
    char pkg[40]; lib_pkg(lib, pkg);
    int32_t count = *(int32_t *)(lib + 8);
    if (g_libsSeen++ < 64) hlog(L"[Content] The game opened %hs (%ls, %d entries).", pkg[0] ? pkg : "?", kind, count);
    if (!pkg[0] || !g_cn) return;
    int added = 0, replaced = 0, bad = 0;
    EnterCriticalSection(&g_clock);
    for (int i = 0; i < g_cn; i++) {
        CEnt *e = &g_ce[i]; if (strcmp(e->pkg, pkg)) continue;
        if (inMemory && !e->mem) {                                /* this library hands out pointers: the data held in memory */
            e->mem = (uint8_t *)malloc(e->size ? e->size : 1);
            if (!e->mem || !ce_read(e, e->mem)) { free(e->mem); e->mem = NULL; bad++; hlog(L"[Content] %ls: %hs\\%hs couldn't be read - left out.", e->pack, e->pkg, e->name); continue; }
        }
        int32_t idx = -1; char isNew = g_addEntry(lib, e->name, &idx);
        if (idx < 0 || idx >= *(int32_t *)(lib + 8)) { bad++; continue; }
        LibEnt *r = (LibEnt *)(*(uint8_t **)(lib + 0x10)) + idx;
        r->size = e->size; if (isNew || e->fmt) r->fmt = e->fmt;
        if (isNew) { e->added = 1; added++; } else { e->replaced = 1; replaced++; }
    }
    LeaveCriticalSection(&g_clock);
    if (added || replaced || bad) hlog(L"[Content] %hs: %d added, %d replaced%ls.", pkg, added, replaced, bad ? L" (some left out - see above)" : L"");
}

static char (*g_pkUpdNext)(void *), (*g_ctUpdNext)(void *), (*g_mbUpdNext)(void *);
static char pk_update(void *lib) { char r = g_pkUpdNext(lib); if (r) overlay((uint8_t *)lib, L"read from its file", 0); return r; }
static char ct_update(void *lib) { char r = g_ctUpdNext(lib); if (r) overlay((uint8_t *)lib, L"textures, read from its file", 0); return r; }
static char mb_update(void *lib) { char r = g_mbUpdNext(lib); if (r) overlay((uint8_t *)lib, L"held in memory", 1); return r; }

/* the game asks for an entry's data */
static char (*g_pkReadNext)(void *, int32_t, void *), (*g_ctReadNext)(void *, int32_t, void *), (*g_mbReadNext)(void *, int32_t, void *);
static void log_read(uint8_t *lib, int32_t idx, const wchar_t *kind)
{
    if (!g_logReads || idx < 0 || idx >= *(int32_t *)(lib + 8) || InterlockedIncrement(&g_readsLogged) > 4000) return;
    char pkg[40]; lib_pkg(lib, pkg); const LibEnt *r = (const LibEnt *)(*(uint8_t **)(lib + 0x10)) + idx; char nm[17] = { 0 }; memcpy(nm, r->name, 16);
    hlog(L"[Content] read %hs\\%hs (%u bytes, format %u, %ls)", pkg, nm, r->size, r->fmt, kind);
}
static CEnt *ours(uint8_t *lib, int32_t idx)
{
    if (!g_cn || idx < 0 || idx >= *(int32_t *)(lib + 8)) return NULL;
    char pkg[40]; lib_pkg(lib, pkg); if (!pkg[0]) return NULL;
    return find_ce(pkg, ((LibEnt *)(*(uint8_t **)(lib + 0x10)) + idx)->name);
}
static char file_read(char (*next)(void *, int32_t, void *), void *lib, int32_t idx, void *out)   /* out: a byte array the game owns */
{
    log_read((uint8_t *)lib, idx, L"file");
    CEnt *e = ours((uint8_t *)lib, idx);
    if (!e) {
        char r = next(lib, idx, out);
        if (r && idx >= 0 && idx < *(int32_t *)((uint8_t *)lib + 8)) {                          /* (always: free slots for Item Adder too) */
            const LibEnt *le = (const LibEnt *)(*(uint8_t **)((uint8_t *)lib + 0x10)) + idx;
            if (!memcmp(le->name, "objdb.rdb", 10)) { char pkg[40]; lib_pkg((uint8_t *)lib, pkg); if (!strcmp(pkg, "resource")) { if (!g_strDone) strings_predict((uint8_t *)lib); items_merge(out, le->size); } }
            if (!memcmp(le->name, "objstrings.rdb", 15)) { char pkg[40]; lib_pkg((uint8_t *)lib, pkg); if (!strcmp(pkg, "resource")) strings_merge(out, le->size); }
        }
        if (r && g_dump[0] && idx >= 0 && idx < *(int32_t *)((uint8_t *)lib + 8)) { const LibEnt *le = (const LibEnt *)(*(uint8_t **)((uint8_t *)lib + 0x10)) + idx; dump_entry((const char *)le->name, *(uint8_t **)out, le->size); }
        return r;
    }
    g_dynSetlen(out, e->size);
    uint8_t *dst = *(uint8_t **)out;
    if (e->size && (!dst || !ce_read(e, dst))) { hlog(L"[Content] %ls: %hs\\%hs couldn't be read.", e->pack, e->pkg, e->name); return 0; }
    static int said; if (said++ < 32) hlog(L"[Content] %hs\\%hs given from %ls (%u bytes).", e->pkg, e->name, e->pack, e->size);
    return 1;
}
/* the item database as the game reads it: 0xDBAC0D09, u32 index bytes ((count + 1) * 16), the index
   {u32 id, u32 kind, u32 offset, u32 size} sorted by id (+ one spare), then the records (offsets from their start).
   A record: u32 0x10000000, u32 0x20, char name[16], ... */
/* Item ids stay the same from run to run (a save keeps an item by its id): Content\ItemIds.txt remembers each pack
   item's id ("0x590|pack|name|template|recipe"). A remembered item whose pack is gone is still added - as a plain copy
   of its template, with its name - so a save that carries it still loads; Hearth says which pack to put back. */
typedef struct { uint32_t id; char pack[64], name[16], tmpl[32], fac[16]; int used; } KnownIt;
static KnownIt *g_kn; static int g_knN, g_knLoaded, g_knDirty;
static void known_path(wchar_t out[MAX_PATH]) { _snwprintf(out, MAX_PATH - 1, L"%ls\\Content\\ItemIds.txt", g_hearthDir); out[MAX_PATH - 1] = 0; }
static void known_load(void)
{
    if (g_knLoaded) return;
    g_knLoaded = 1; g_kn = (KnownIt *)calloc(1024, sizeof(KnownIt)); if (!g_kn) return;
    wchar_t p[MAX_PATH]; known_path(p); FILE *f = _wfopen(p, L"r"); if (!f) return;
    char ln[256];
    while (fgets(ln, sizeof ln, f) && g_knN < 1024) {
        if (ln[0] == '#') continue;
        char *fld[5] = { 0 }; int nf = 0; char *c = ln; fld[nf++] = c;
        while (*c && nf < 5) { if (*c == '|') { *c = 0; fld[nf++] = c + 1; } c++; }
        for (int i = 0; i < nf; i++) { size_t L = strlen(fld[i]); while (L && (fld[i][L - 1] == '\n' || fld[i][L - 1] == '\r')) fld[i][--L] = 0; }
        if (nf < 4) continue;
        KnownIt *k = &g_kn[g_knN]; memset(k, 0, sizeof *k);
        k->id = (uint32_t)strtoul(fld[0], NULL, 0); if (!k->id) continue;
        strncpy(k->pack, fld[1], 63); strncpy(k->name, fld[2], 15); strncpy(k->tmpl, fld[3], 31); if (nf > 4) strncpy(k->fac, fld[4], 15);
        g_knN++;
    }
    fclose(f);
}
static void known_save(void)
{
    if (!g_knDirty || !g_kn) return;
    wchar_t p[MAX_PATH]; known_path(p); FILE *f = _wfopen(p, L"w"); if (!f) return;
    fprintf(f, "# Hearth content: the id each pack item has (so saves keep finding it). Keep this file; don't edit ids.\n");
    for (int i = 0; i < g_knN; i++) fprintf(f, "0x%X|%s|%s|%s|%s\n", g_kn[i].id, g_kn[i].pack, g_kn[i].name, g_kn[i].tmpl, g_kn[i].fac);
    fclose(f); g_knDirty = 0;
}
typedef struct { uint32_t id, t; const char *name, *fac, *tmpl; const wchar_t *pack; int orphan; const ItemDef *def; } ItAdd;
static int itadd_cmp(const void *a, const void *b) { uint32_t x = ((const ItAdd *)a)->id, y = ((const ItAdd *)b)->id; return x < y ? -1 : x > y; }

/* the item database as the game reads it: 0xDBAC0D09, u32 index bytes ((count + 1) * 16), the index
   {u32 id, u32 kind, u32 offset, u32 size} sorted by id (+ one spare), then the records (offsets from their start).
   A record: u32 0x10000000, u32 0x20, char name[16], ... */
/* 0.9.24: shown names. An item's object part keeps two numbers counted from 1 into Resource\objstrings.rdb (data+20 the
   name the game shows, data+24 the word in its description). objstrings.rdb: 0xAFBF0C02, u32 index bytes ((count + 1)
   * 16), index {u32 0, u32 uses, u32 off, u32 len}, the last one filler, then the texts. The game reads objdb.rdb
   first, so the count is taken from the package file then; the custom names are added when objstrings.rdb is read. */
#define NM_MAX IT_MAX
static int g_strN = -1, g_nmN; static char g_nm[NM_MAX][16];
static void strings_predict(uint8_t *lib)
{
    g_strN = -1;
    const char *src = *(const char **)(lib + 0x18); if (!src || IsBadReadPtr(src, 4)) return;
    HANDLE f = CreateFileA(src, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    uint32_t hdr[2]; DWORD rd = 0;
    if (ReadFile(f, hdr, 8, &rd, NULL) && rd == 8 && hdr[0] == 0xAFBF0C01u && hdr[1] % 32 == 0 && hdr[1] < (16u << 20)) {
        uint8_t *dir = (uint8_t *)malloc(hdr[1]);
        if (dir && ReadFile(f, dir, hdr[1], &rd, NULL) && rd == hdr[1])
            for (uint32_t k = 0; k < hdr[1] / 32; k++) {
                const uint8_t *r = dir + 32 * k; if (memcmp(r, "objstrings.rdb", 15)) continue;
                LARGE_INTEGER at; at.QuadPart = 8 + (LONGLONG)hdr[1] + *(const uint32_t *)(r + 16);
                uint32_t h2[2];
                if (SetFilePointerEx(f, at, NULL, FILE_BEGIN) && ReadFile(f, h2, 8, &rd, NULL) && rd == 8 && h2[0] == 0xAFBF0C02u && h2[1] >= 16 && h2[1] % 16 == 0)
                    g_strN = (int)(h2[1] / 16) - 1;
                break;
            }
        free(dir);
    }
    CloseHandle(f);
}
static void strings_merge(void *out, uint32_t len)
{
    g_strDone = 1;
    uint8_t *d = *(uint8_t **)out; if (!d || len < 24 || !g_nmN) return;
    uint32_t ib = *(uint32_t *)(d + 4);
    if (*(uint32_t *)d != 0xAFBF0C02u || ib < 16 || ib % 16 || 8 + (uint64_t)ib > len) { hlog(L"[Content] CHECK FAIL: objstrings.rdb isn't in the expected form - custom item names not added (items show their template's name)."); return; }
    int nAct = (int)(ib / 16) - 1;
    if (nAct != g_strN) hlog(L"[Content] CHECK FAIL: the item names list has %d texts, %d were expected - custom names may show wrong.", nAct, g_strN);
    int base = nAct > g_strN ? nAct : g_strN, nTot = base + g_nmN;
    uint32_t blen = len - 8 - ib, add = 0; for (int i = 0; i < g_nmN; i++) add += (uint32_t)strlen(g_nm[i]);
    uint32_t nib = (uint32_t)(nTot + 1) * 16, nlen = 8 + nib + blen + add;
    uint8_t *nb = (uint8_t *)calloc(1, nlen); if (!nb) return;
    *(uint32_t *)nb = 0xAFBF0C02u; *(uint32_t *)(nb + 4) = nib;
    memcpy(nb + 8, d + 8, (size_t)nAct * 16);                              /* the game's own texts (filler entry left out) */
    for (int i = nAct; i < base; i++) { uint32_t *e = (uint32_t *)(nb + 8 + 16 * i); e[2] = blen; }   /* empty, if fewer than expected */
    uint32_t at = blen;
    for (int i = 0; i < g_nmN; i++) { uint32_t *e = (uint32_t *)(nb + 8 + 16 * (base + i)); uint32_t l = (uint32_t)strlen(g_nm[i]); e[1] = 1; e[2] = at; e[3] = l; memcpy(nb + 8 + nib + at, g_nm[i], l); at += l; }
    memcpy(nb + 8 + nib, d + 8 + ib, blen);
    g_dynSetlen(out, nlen);
    uint8_t *dst = *(uint8_t **)out;
    if (dst) memcpy(dst, nb, nlen);
    free(nb);
    int good = 0; if (dst) for (int i = 0; i < g_nmN; i++) { const uint32_t *e = (const uint32_t *)(dst + 8 + 16 * (g_strN + i)); if (g_strN >= 0 && g_strN + i < nTot && e[3] == strlen(g_nm[i]) && !memcmp(dst + 8 + nib + e[2], g_nm[i], e[3])) good++; }
    hlog(L"[Content] CHECK %ls: %d of %d custom item name(s) are in the game's item names (texts %d-%d).", good == g_nmN ? L"ok" : L"FAIL", good, g_nmN, g_strN + 1, g_strN + g_nmN);
}
static void items_merge(void *out, uint32_t len)
{
    g_nmN = 0;
    uint8_t *d = *(uint8_t **)out; if (!d) return;
    if (len < 8 || *(uint32_t *)d != 0xDBAC0D09u) { hlog(L"[Content] Items: the item database isn't in the expected form - no new items."); return; }
    uint32_t isz = *(uint32_t *)(d + 4); if (isz % 16 || isz < 32 || 8 + (int64_t)isz > len) { hlog(L"[Content] Items: the item database's list doesn't fit - no new items."); return; }
    uint32_t n = isz / 16 - 1; const uint32_t *ix = (const uint32_t *)(d + 8); const uint8_t *blob = d + 8 + isz; uint32_t blen = (uint32_t)(len - 8 - isz);
    uint32_t gameMax = 0; for (uint32_t i = 0; i < n; i++) if (ix[4 * i] > gameMax && !(ix[4 * i] & 0xC0000000u)) gameMax = ix[4 * i];
    known_load();
    uint32_t knMax = 0; for (int i = 0; i < g_knN; i++) { g_kn[i].used = 0; if (g_kn[i].id > knMax) knMax = g_kn[i].id; }
    #define FIND_TMPL(nm, out_) do { out_ = 0xFFFFFFFFu; for (uint32_t i_ = 0; i_ < n; i_++) { uint32_t o_ = ix[4 * i_ + 2], z_ = ix[4 * i_ + 3]; if (z_ < 24 || o_ + z_ > blen) continue; char t_[17] = { 0 }; memcpy(t_, blob + o_ + 8, 16); if (!_stricmp(t_, nm)) { out_ = i_; break; } } } while (0)
    ItAdd add[IT_MAX + 1024]; uint32_t tI[IT_MAX + 1024]; int na = 0; uint32_t addBytes = 0; int orphans = 0;
    for (int k = 0; k < g_itN; k++) {
        uint32_t ti, dup; FIND_TMPL(g_it[k].tmpl, ti); FIND_TMPL(g_it[k].name, dup);
        if (dup != 0xFFFFFFFFu) { hlog(L"[Content] %ls: item \"%hs\" - the game already has an item with that name - skipped.", g_it[k].pack, g_it[k].name); continue; }
        if (ti == 0xFFFFFFFFu) { hlog(L"[Content] %ls: item \"%hs\" - no game item called \"%hs\" to copy - skipped.", g_it[k].pack, g_it[k].name, g_it[k].tmpl); continue; }
        char pk[64]; WideCharToMultiByte(CP_ACP, 0, g_it[k].pack, -1, pk, sizeof pk, NULL, NULL);
        KnownIt *kn = NULL; for (int i = 0; i < g_knN; i++) if (!_stricmp(g_kn[i].pack, pk) && !_stricmp(g_kn[i].name, g_it[k].name)) { kn = &g_kn[i]; break; }
        if (kn && kn->id <= gameMax) { hlog(L"[Content] %ls: item \"%hs\" had id 0x%X, which the game now uses itself (a game update?) - it gets a new id; saves that carry it may lose it.", g_it[k].pack, g_it[k].name, kn->id); kn->id = 0; }
        if (!kn && g_knN < 1024) { kn = &g_kn[g_knN++]; memset(kn, 0, sizeof *kn); strcpy(kn->pack, pk); strcpy(kn->name, g_it[k].name); }
        if (!kn) continue;
        if (!kn->id) { uint32_t m = gameMax > knMax ? gameMax : knMax; kn->id = ++m; knMax = m; g_knDirty = 1; }
        if (strcmp(kn->tmpl, g_it[k].tmpl) || strcmp(kn->fac, g_it[k].factory)) { strncpy(kn->tmpl, g_it[k].tmpl, 31); strncpy(kn->fac, g_it[k].factory, 15); g_knDirty = 1; }
        kn->used = 1;
        add[na] = (ItAdd){ kn->id, ix[4 * ti + 1], g_it[k].name, g_it[k].factory, g_it[k].tmpl, g_it[k].pack, 0, &g_it[k] }; tI[na] = ti; addBytes += ix[4 * ti + 3]; na++;
    }
    static wchar_t wpk[1024][64];
    for (int i = 0; i < g_knN; i++) {                                    /* remembered items whose pack is gone: kept, so saves load */
        KnownIt *kn = &g_kn[i]; if (kn->used || !kn->id) continue;
        uint32_t ti, dup; FIND_TMPL(kn->tmpl, ti); FIND_TMPL(kn->name, dup);
        if (ti == 0xFFFFFFFFu || dup != 0xFFFFFFFFu || kn->id <= gameMax) { hlog(L"[Content] Item %hs (id 0x%X, from %hs) can't be kept: its pack is gone and its template isn't there.", kn->name, kn->id, kn->pack); continue; }
        MultiByteToWideChar(CP_ACP, 0, kn->pack, -1, wpk[i], 64);
        add[na] = (ItAdd){ kn->id, ix[4 * ti + 1], kn->name, "", kn->tmpl, wpk[i], 1, NULL }; tI[na] = ti; addBytes += ix[4 * ti + 3]; na++; orphans++;
    }
    known_save();
    /* free slots for items made while the game runs (Item Adder): blank records ("## FREE SLOT H", like the game's own
       free slots) with room after each for the biggest record - filled in place later, so the list never has to grow */
    uint32_t cap = 0, spareN = 0, freeTi = 0xFFFFFFFFu;   /* 0.9.22: none - the game builds more data for each item at start, so an item filled in later can't be used ("unable to resolve item") */
    for (uint32_t i = 0; i < n; i++) { if (ix[4 * i + 3] > cap && ix[4 * i + 3] <= 4096) cap = ix[4 * i + 3];
        if (freeTi == 0xFFFFFFFFu && ix[4 * i + 3] >= 32 && ix[4 * i + 2] + 32 <= blen && !memcmp(blob + ix[4 * i + 2] + 8, "## FREE SLOT ##", 15)) freeTi = i; }
    cap = (cap + 15) & ~15u; if (freeTi == 0xFFFFFFFFu || cap < 64) spareN = 0;
    if (!na && !spareN) return;
    /* sort by id (the database is searched by id), templates with them */
    for (int a = 1; a < na; a++) for (int b = a; b > 0 && add[b - 1].id > add[b].id; b--) { ItAdd t = add[b]; add[b] = add[b - 1]; add[b - 1] = t; uint32_t u = tI[b]; tI[b] = tI[b - 1]; tI[b - 1] = u; }
    uint32_t idTop = gameMax; for (int k = 0; k < na; k++) if (add[k].id > idTop) idTop = add[k].id; for (int i = 0; i < g_knN; i++) if (g_kn[i].id > idTop) idTop = g_kn[i].id;
    uint32_t nisz = (n + na + spareN + 1) * 16; int64_t nlen = 8 + (int64_t)nisz + blen + addBytes + (int64_t)spareN * cap;
    uint8_t *nb = (uint8_t *)malloc((size_t)nlen); if (!nb) return;
    memset(nb, 0, 8 + nisz);
    *(uint32_t *)nb = 0xDBAC0D09u; *(uint32_t *)(nb + 4) = nisz;
    memcpy(nb + 8, ix, (size_t)n * 16);                                   /* the game's own items, as they were */
    memcpy(nb + 8 + nisz, blob, blen);
    uint32_t *nix = (uint32_t *)(nb + 8); uint8_t *nblob = nb + 8 + nisz; uint32_t at = blen, j = n;
    for (int k = 0; k < na; k++) {
        const uint32_t *t = &ix[4 * tI[k]]; uint32_t sz = t[3];
        uint8_t *r = nblob + at; memcpy(r, blob + t[2], sz);
        memset(r + 8, 0, 16); memcpy(r + 8, add[k].name, strlen(add[k].name));
        int facOk = 1;
        if (add[k].fac && add[k].fac[0]) {                               /* the recipe: "@Name" in the record, replaced in its own room */
            facOk = 0;
            for (uint32_t p = 24; p + 2 < sz; p++) if (r[p] == '@' && r[p + 1] >= 'A' && r[p + 1] <= 'z') {
                uint32_t L = 0; while (p + 1 + L < sz && r[p + 1 + L]) L++;
                uint32_t space = L; while (p + 1 + space < sz && !r[p + 1 + space] && space < 15) space++;
                if (strlen(add[k].fac) <= space) { memset(r + p + 1, 0, space); memcpy(r + p + 1, add[k].fac, strlen(add[k].fac)); facOk = 1; }
                break;
            }
        }
        int stOk = 0, stMiss = 0;
        if (add[k].def && add[k].def->nst) {                             /* the line's stats, into the record's parts */
            const ItemDef *df = add[k].def;
            for (int q = 0; q < df->nst; q++) {
                int kk = df->stK[q], done = 0; int32_t v = df->stV[q];
                for (uint32_t o = 0; o + 8 <= sz; ) {
                    uint32_t sig = *(uint32_t *)(r + o), l = *(uint32_t *)(r + o + 4); if (l < 8 || o + l > sz) break;
                    uint8_t *c = r + o + 8; uint32_t cl = l - 8;
                    if (sig == 0x100000u && kk == ST_VALUE && cl >= 32) { *(uint16_t *)(c + 30) = (uint16_t)v; done = 1; }
                    if (sig == 0x4000u && cl == 96) {
                        static const int8_t wOff[ST_N] = { -1, 48, 49, 50, 51, 55, 56, 57, 12, 13, -1 };
                        if (wOff[kk] >= 0) { c[wOff[kk]] = (uint8_t)v; done = 1; }
                    }
                    if (sig == 0x1000u && cl >= 436) {
                        static const int16_t aOff[ST_N] = { -1, -1, -1, 416, -1, 417, 418, 419, 432, 433, 421 };
                        if (aOff[kk] >= 0 && !done) { c[aOff[kk]] = (uint8_t)v; done = 1; }
                    }
                    o += l;
                }
                if (done) stOk++; else stMiss++;
            }
        }
        /* 0.9.24: its own shown name (the description word stays the template's) */
        if (!add[k].orphan && g_strN >= 0 && !g_strDone && g_nmN < NM_MAX) {
            for (uint32_t o = 0; o + 8 <= sz; ) { uint32_t sig = *(uint32_t *)(r + o), l = *(uint32_t *)(r + o + 4); if (l < 8 || o + l > sz) break;
                if (sig == 0x100000u && l - 8 >= 32) { *(uint32_t *)(r + o + 8 + 20) = (uint32_t)(g_strN + 1 + g_nmN); strncpy(g_nm[g_nmN], add[k].name, 15); g_nm[g_nmN][15] = 0; g_nmN++; break; }
                o += l; }
        }
        nix[4 * j] = add[k].id; nix[4 * j + 1] = add[k].t; nix[4 * j + 2] = at; nix[4 * j + 3] = sz; j++; at += sz;
        if (add[k].orphan) hlog(L"[Content] Item %hs (library id 0x%X) kept as a plain copy of %hs: its pack %ls is gone - put it back to have the item as it was.", add[k].name, add[k].id, add[k].tmpl, add[k].pack);
        else hlog(L"[Content] Item %hs (library id 0x%X) added from %ls - a copy of %hs%hs%hs%ls; %d stat(s) set%ls.", add[k].name, add[k].id, add[k].pack, add[k].tmpl,
                  add[k].fac[0] ? ", recipe " : "", add[k].fac, facOk ? L"" : L" (its recipe couldn't be changed - the template's is kept)",
                  stOk, stMiss ? L" (some don't apply to this kind of item - left out)" : L"");
    }
    for (uint32_t q = 0; q < spareN; q++) {
        uint8_t *r = nblob + at; memset(r, 0, cap); memcpy(r, blob + ix[4 * freeTi + 2], 32);
        memset(r + 8, 0, 16); memcpy(r + 8, "## FREE SLOT H", 14);
        nix[4 * j] = idTop + 1 + q; nix[4 * j + 1] = 0x10000000u; nix[4 * j + 2] = at; nix[4 * j + 3] = 32; j++; at += cap;
    }
    if (spareN) hlog(L"[Content] %u free item slots kept for items made in game (ids 0x%X-0x%X, %u bytes each).", spareN, idTop + 1, idTop + spareN, cap);
    g_dynSetlen(out, nlen);
    uint8_t *dst = *(uint8_t **)out;
    if (dst) memcpy(dst, nb, (size_t)nlen);
    if (g_nmN || g_strN < 0) hlog(L"[Content] %d custom item(s) get their own shown name (the game's item names list has %d texts).", g_nmN, g_strN);
    free(nb);
    hlog(L"[Content] CHECK ok: item database: %u game items + %d new%ls + %u free slots.", n, na, orphans ? L" (some kept from packs that are gone)" : L"", spareN);
    if (orphans) { wchar_t m[200]; _snwprintf(m, 199, L"%d item(s) from content packs that are gone were kept as plain copies (see the log)", orphans); m[199] = 0; hearth_notify(m, 2); }
}
static char pk_read(void *lib, int32_t idx, void *out) { return file_read(g_pkReadNext, lib, idx, out); }
static char ct_read(void *lib, int32_t idx, void *out) { return file_read(g_ctReadNext, lib, idx, out); }
static char mb_read(void *lib, int32_t idx, void *out)          /* out: { pointer, size } into memory */
{
    log_read((uint8_t *)lib, idx, L"memory");
    CEnt *e = ours((uint8_t *)lib, idx);
    if (!e || !e->mem) return g_mbReadNext(lib, idx, out);
    *(uint8_t **)out = e->mem; *(uint32_t *)((uint8_t *)out + 8) = e->size;
    static int said; if (said++ < 32) hlog(L"[Content] %hs\\%hs given from %ls (%u bytes, in memory).", e->pkg, e->name, e->pack, e->size);
    return e->size != 0;
}

static int slot_hook(const char *vmtName, uint32_t off, const char *expName, void *repl, void **next)
{
    uint8_t *vmt = (uint8_t *)address_get(vmtName), *exp = (uint8_t *)address_get(expName);
    if (!vmt || !exp) return 0;
    typedef int (*InstallFn)(const wchar_t *, const void *, void *);
    struct { uint32_t size, version; void **slot; void *expected, *replacement; uint64_t sigLen; uint8_t sig[8]; void **next; } rq;
    memset(&rq, 0, sizeof rq); rq.size = sizeof rq; rq.version = 1; rq.slot = (void **)(vmt + off); rq.expected = exp; rq.replacement = repl; rq.next = next;
    uint32_t res[8] = { 0x20 };
    const struct { uint32_t size, version; InstallFn InstallPointer; } *api = hooks_api();
    return api->InstallPointer(L"Hearth content", &rq, res) == 0;
}

void content_init(void)
{
    if (!g_clockInit) { InitializeCriticalSection(&g_clock); g_clockInit = 1; }
    g_ce = (CEnt *)calloc(CE_MAX, sizeof(CEnt)); if (!g_ce) return;
    { wchar_t w[512]; GetPrivateProfileStringW(L"Content", L"Dump", L"", w, 511, g_iniPath); WideCharToMultiByte(CP_ACP, 0, w, -1, g_dump, sizeof g_dump, NULL, NULL); if (g_dump[0]) hlog(L"[Content] Dump: %hs (copies to Cache\\Dump).", g_dump); }
    { g_logReads = GetPrivateProfileIntW(L"Content", L"LogReads", 0, g_iniPath); if (g_logReads) hlog(L"[Content] LogReads=1: every entry the game reads is logged (the first 4000)."); }
    g_addEntry = (char (*)(void *, const char *, int32_t *))address_get("fn.TDataLibrary.AddEntry");
    g_dynSetlen = (void (*)(void *, int64_t))address_get("fn.DynSetlen");
    if (!g_addEntry || !g_dynSetlen) { hlog(L"[Content] The game's content functions aren't known in this game version - content packs are off."); return; }
    int ok = 0;
    ok += slot_hook("vmt.TPackageLibrary", 0xF0, "fn.TPackageLibrary.Update", (void *)pk_update, (void **)&g_pkUpdNext);
    ok += slot_hook("vmt.TPackageLibrary", 0xD0, "fn.TPackageLibrary.Read", (void *)pk_read, (void **)&g_pkReadNext);
    ok += slot_hook("vmt.TCachedTextureLib", 0xF0, "fn.TPackageLibrary.Update", (void *)ct_update, (void **)&g_ctUpdNext);
    ok += slot_hook("vmt.TCachedTextureLib", 0xD0, "fn.TPackageLibrary.Read", (void *)ct_read, (void **)&g_ctReadNext);
    ok += slot_hook("vmt.TMemBlockLibrary", 0xF0, "fn.TMemBlockLibrary.Update", (void *)mb_update, (void **)&g_mbUpdNext);
    ok += slot_hook("vmt.TMemBlockLibrary", 0xD0, "fn.TMemBlockLibrary.Read", (void *)mb_read, (void **)&g_mbReadNext);
    hlog(L"[Content] CHECK %ls: %d of 6 package hooks in.", ok == 6 ? L"ok" : L"FAIL", ok);
    if (ok == 6) content_scan();
}
