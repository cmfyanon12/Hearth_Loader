/* Hearth Address Library - game things by name, inspired by Skyrim's Address Library for SKSE.
   Mods (and Hearth itself) ask for "fn.FadeTo" or "slot.TCharCreation.Draw" instead of a fixed number.
   One table per game version lives in HearthLoader\AddressLibrary\<version>.txt. On a version Hearth
   doesn't have a table for, it finds every name again from its recipe (class name, then a code pattern)
   in one sweep through a copy of the game's code, and writes the table it made - marked UNVERIFIED -
   for next time and for sending in. A name it can't find only switches off what needs it. */
#include "core.h"
#include <stdio.h>
#include <ctype.h>

#define AMAX 2048
typedef struct {
    char     name[80];
    uint32_t hint;            /* where it is on the version the recipe was made on */
    char     how[600];        /* the recipe */
    uint32_t rva;             /* the answer, 0 = not found */
    uint8_t  state;           /* 0 not looked, 1 from the table, 2 found where it was, 3 found moved, 4 not found */
    uint8_t  warned;
    uint8_t  value;           /* "value": the function the found (class) slot holds */
    int32_t  plus;            /* "+0xNN": a field of what was found */
} AEnt;
static AEnt   g_a[AMAX];
static int    g_an;
static wchar_t g_ver[64];
static char g_gameText[32];       /* the game's own version text, e.g. "V 0.9.5.2g" (for logs and send-ins) */
static int    g_status;       /* 1 a verified table, 2 an earlier generated (unverified) table, 3 made now (unverified), 0 not started */
static int    g_found, g_missing;
static uint8_t *g_text; static uint32_t g_textVa, g_textSz;   /* a copy of the game's code from the file (never patched) */
static uint8_t *g_img;  static uint32_t g_imgSz;              /* the whole file, for class names in the data sections */
typedef struct { uint32_t va, sz, raw; } Sec;
static Sec g_secs[16]; static int g_nsec;
static CRITICAL_SECTION g_alock; static int g_alockInit;
static int g_noticeShown;

/* recipes for Hearth's own names (made and checked by the recipe maker against Exanima 0.9.5.2 x64) */
static const char *const k_builtin[] = {
    "site.Cam.CombatFacing\t0xC2D14\tpattern 90 48 8B 4D F8 E8 ?? ?? ?? ?? 48 8B 45 F8 48 8B 40 28 83 B8 F4 0D 00 00 01 @5",
    "fn.Cam.CombatFacing\t0xACC60\tpattern 53 57 56 41 54 48 8D 64 24 C8 48 89 CB 48 8B 43 28 @0",
    "site.Cam.MovementA\t0xC1EF9\tpattern E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 45 F8 48 8B 58 28 @5",
    "fn.Cam.MovementA\t0xAA080\tpattern 48 8D 64 24 D8 48 8B 05 ?? ?? ?? ?? 48 3B 05 ?? ?? ?? ?? @0",
    "site.Cam.MovementB\t0xC2068\tpattern 0F 1F 00 48 8B 4D F8 E8 ?? ?? ?? ?? E9 ?? ?? ?? ?? 66 90 48 8B 4D F8 @7",
    "fn.Cam.MovementB\t0xBFEA0\tpattern 53 57 56 41 54 48 8D A4 24 28 FF FF FF 66 0F 7F B4 24 B0 00 00 00 @0",
    "site.Cam.WalkForce\t0x16C9D3\tpattern 48 8D 55 BC 48 8B 4D F8 E8 ?? ?? ?? ?? E9 ?? ?? ?? ?? 48 8B 45 F8 @8",
    "fn.Cam.WalkForce\t0x163EF0\tpattern 53 48 8D 64 24 90 66 0F 7F 74 24 50 66 44 0F 7F 44 24 60 48 89 CB 48 8B 02 @0",
    "site.Cam.PhysicalForward\t0x16D7D2\tpattern F3 0F 59 97 10 04 00 00 49 8D 4C 24 24 E8 ?? ?? ?? ?? 90 48 8B 45 F8 @13",
    "fn.Cam.PhysicalForward\t0x193D0\tpattern F3 0F 7E 01 F3 0F 10 49 08 0F 16 C1 F3 0F 7E 0A F3 0F 10 5A 08 @0",
    "site.Cam.HeadQueueRecursive\t0x55F72\tpattern 48 8B 45 F8 48 8B 80 20 01 00 00 8B 55 EC 48 8B 14 D0 48 8B 4D F0 E8 ?? ?? ?? ?? 3B 5D EC 7F DC 90 48 89 E9 E8 ?? ?? ?? ?? 48 8B 5D B8 @22",
    "site.Cam.HeadQueueTop\t0x55FDE\tpattern 48 89 D9 E8 ?? ?? ?? ?? 45 39 EC 7F E8 @3",
    "fn.Cam.HeadQueue\t0x55960\tpattern 55 48 89 E5 48 8D 64 24 80 48 89 5D B8 48 89 75 C0 48 89 4D F0 48 89 55 F8 48 C7 45 C8 00 00 00 00 @0",
    "slot.TNavCameraControl.Update\t0x3040A0\tslot TNavCameraControl 0x140",
    "fn.NavCamera.Update\t0x94720\tpattern 53 48 8D 64 24 A0 66 0F 7F 74 24 40 66 44 0F 7F 44 24 50 48 89 CB 0F 28 F1 @0",
    "var.Gl.SwapBuffersPtr\t0x498900\tpattern 48 8B 0D ?? ?? ?? ?? 48 8D 15 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 89 05 ?? ?? ?? ?? 48 89 D9 48 8D 15 ?? ?? ?? ?? E8 ?? ?? ?? ?? @19 rip 3 7",
};

static AEnt *find_name(const char *name)
{
    for (int i = 0; i < g_an; i++) if (!strcmp(g_a[i].name, name)) return &g_a[i];
    return NULL;
}

static AEnt *add_recipe(const char *name, uint32_t hint, const char *how)
{
    AEnt *e = find_name(name);
    if (!e) { if (g_an >= AMAX) return NULL; e = &g_a[g_an++]; memset(e, 0, sizeof *e); strncpy(e->name, name, sizeof e->name - 1); }
    e->hint = hint;
    if (how) {
        strncpy(e->how, how, sizeof e->how - 1);
        e->value = 0; e->plus = 0;
        for (;;) {                                   /* modifiers at the end: "+0xNN", "value" */
            char *sp = strrchr(e->how, ' '); if (!sp) break;
            if (!strcmp(sp + 1, "value")) { e->value = 1; *sp = 0; }
            else if (!strncmp(sp + 1, "+0x", 3)) { e->plus += (int32_t)strtol(sp + 2, NULL, 16); *sp = 0; }
            else break;
        }
    }
    return e;
}

/* ---- the game file ---- */
static uint32_t crc32_buf(const uint8_t *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1))); }
    return ~c;
}

static int read_game_file(void)
{
    wchar_t path[MAX_PATH]; GetModuleFileNameW(NULL, path, MAX_PATH);
#ifdef ADDR_TEST
    extern wchar_t g_testExe[MAX_PATH]; wcscpy(path, g_testExe);
#endif
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER sz; GetFileSizeEx(f, &sz);
    if (sz.QuadPart <= 0 || sz.QuadPart > (256 << 20)) { CloseHandle(f); return 0; }
    g_imgSz = (uint32_t)sz.QuadPart; g_img = (uint8_t *)malloc(g_imgSz);
    DWORD got = 0; int ok = g_img && ReadFile(f, g_img, g_imgSz, &got, NULL) && got == g_imgSz;
    CloseHandle(f);
    if (!ok) return 0;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)g_img;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || (uint32_t)dos->e_lfanew + sizeof(IMAGE_NT_HEADERS64) > g_imgSz) return 0;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(g_img + dos->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections && g_nsec < 16; i++) {
        g_secs[g_nsec].va = s[i].VirtualAddress; g_secs[g_nsec].sz = s[i].Misc.VirtualSize; g_secs[g_nsec].raw = s[i].PointerToRawData;
        if (s[i].SizeOfRawData < g_secs[g_nsec].sz) g_secs[g_nsec].sz = s[i].SizeOfRawData;
        if (!memcmp(s[i].Name, ".text", 5)) { g_textVa = s[i].VirtualAddress; g_textSz = g_secs[g_nsec].sz; g_text = g_img + s[i].PointerToRawData; }
        g_nsec++;
    }
    if (!g_text || g_text + g_textSz > g_img + g_imgSz) return 0;
    _snwprintf(g_ver, 63, L"EX-%08X-%08X", nt->OptionalHeader.SizeOfImage, crc32_buf(g_text, g_textSz));
    for (int i = 0; i < g_nsec && !g_gameText[0]; i++) {              /* the version text the title shows: "V 0.9..." in the data */
        if (g_secs[i].va == g_textVa) continue;
        const uint8_t *b = g_img + g_secs[i].raw; uint32_t n = g_secs[i].sz;
        if (g_secs[i].raw + n > g_imgSz || n < 8) continue;
        for (uint32_t k = 1; k + 8 < n; k++) {
            if (b[k] != 'V' || b[k + 1] != ' ' || b[k + 2] < '0' || b[k + 2] > '9' || b[k + 3] != '.' || b[k - 1] != 0) continue;
            uint32_t e = k + 2; while (e < n && e - k < 24 && ((b[e] >= '0' && b[e] <= '9') || b[e] == '.' || (b[e] >= 'a' && b[e] <= 'z'))) e++;
            if (e < n && b[e] == 0 && e - k >= 7) { memcpy(g_gameText, b + k, e - k); g_gameText[e - k] = 0; break; }
        }
    }
    return 1;
}

static const uint8_t *file_at(uint32_t rva, uint32_t n)       /* the file's bytes at an rva (data sections included) */
{
    for (int i = 0; i < g_nsec; i++)
        if (rva >= g_secs[i].va && rva + n <= g_secs[i].va + g_secs[i].sz && g_secs[i].raw) return g_img + g_secs[i].raw + (rva - g_secs[i].va);
    return NULL;
}

/* ---- classes, by the name the game stores with each method table (size, -size, ..., -> shortstring) ---- */
static uint32_t class_vmt(const char *cls)
{
    size_t ln = strlen(cls); if (!ln || ln > 255) return 0;
    uint64_t base = 0x100000000ull;
    { IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)g_img; base = ((IMAGE_NT_HEADERS64 *)(g_img + dos->e_lfanew))->OptionalHeader.ImageBase; }
    for (int i = 0; i < g_nsec; i++) {
        if (g_secs[i].va == g_textVa || !g_secs[i].raw) continue;
        for (uint32_t r = g_secs[i].va; r + 0x20 <= g_secs[i].va + g_secs[i].sz; r += 8) {
            const uint64_t *q = (const uint64_t *)file_at(r, 0x20); if (!q) break;
            if (!(q[0] > 0 && q[0] < 0x100000 && q[0] + q[1] == 0)) continue;
            if (q[3] < base || q[3] >= base + g_exeSize) continue;
            const uint8_t *nm = file_at((uint32_t)(q[3] - base), (uint32_t)ln + 1);
            if (nm && nm[0] == ln && !memcmp(nm + 1, cls, ln)) return r;
        }
    }
    return 0;
}

static uint64_t image_base(void) { IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)g_img; return ((IMAGE_NT_HEADERS64 *)(g_img + dos->e_lfanew))->OptionalHeader.ImageBase; }
static uint32_t apply_mods(const AEnt *e, uint32_t r)
{
    if (!r) return 0;
    if (e->value) {
        const uint64_t *q = (const uint64_t *)file_at(r, 8); uint64_t b = image_base();
        if (!q || *q < b || *q >= b + g_exeSize) return 0;
        r = (uint32_t)(*q - b);
    }
    return r + (uint32_t)e->plus;
}
static uint32_t holder_of(uint32_t target)           /* "holds NAME": the one data slot that points at it */
{
    uint64_t want = image_base() + target; uint32_t hit = 0; int n = 0;
    for (int i = 0; i < g_nsec; i++) {
        if (g_secs[i].va == g_textVa || !g_secs[i].raw) continue;
        for (uint32_t r = g_secs[i].va; r + 8 <= g_secs[i].va + g_secs[i].sz; r += 8) {
            const uint64_t *q = (const uint64_t *)file_at(r, 8);
            if (q && *q == want) { hit = r; n++; }
        }
    }
    return n == 1 ? hit : 0;
}
static AEnt *find_name(const char *name);

/* ---- patterns ---- */
typedef struct { uint8_t b[256]; uint8_t m[256]; int n, first; } Pat;   /* m: 1 = must match */
static int parse_pat(const char **sp, Pat *p)
{
    const char *s = *sp; p->n = 0; p->first = -1;
    for (;;) {
        while (*s == ' ') s++;
        if (s[0] == '?' && s[1] == '?') { if (p->n >= 256) return 0; p->m[p->n] = 0; p->b[p->n++] = 0; s += 2; continue; }
        if (isxdigit((unsigned char)s[0]) && isxdigit((unsigned char)s[1]) && (s[2] == ' ' || s[2] == 0)) {
            unsigned v = 0;
            if (p->n >= 256) return 0;
            sscanf(s, "%2x", &v);
            if (p->first < 0) p->first = p->n;
            p->m[p->n] = 1; p->b[p->n++] = (uint8_t)v; s += 2; continue;
        }
        break;
    }
    *sp = s; return p->n > 0 && p->first >= 0;
}
static int pat_at(const Pat *p, uint32_t off)
{
    if (off + (uint32_t)p->n > g_textSz) return 0;
    for (int i = 0; i < p->n; i++) if (p->m[i] && g_text[off + i] != p->b[i]) return 0;
    return 1;
}

/* how: "class X" | "slot X 0xoff" | "pattern .. @off [call | rip dispoff len]"; returns the rva or 0.
   For patterns, *needSweep is set instead (the sweep finds them all at once) unless the hint already fits. */
typedef struct { Pat p; int off; int follow; int dispOff, len; int hits; uint32_t at; int nth, of; } PatJob;   /* nth/of: "nth N/M" - the Nth of exactly M places */
static int parse_job(const char *how, PatJob *j)
{
    const char *s = how + 8;                         /* after "pattern " */
    memset(j, 0, sizeof *j);
    if (!parse_pat(&s, &j->p)) return 0;
    while (*s == ' ') s++;
    if (*s != '@') return 0;
    j->off = atoi(s + 1); while (*s && *s != ' ') s++; while (*s == ' ') s++;
    if (!strncmp(s, "call", 4)) j->follow = 1;
    else if (!strncmp(s, "rip", 3)) { j->follow = 2; sscanf(s + 3, "%d %d", &j->dispOff, &j->len); }
    else if (!strncmp(s, "field", 5)) { j->follow = 3; if (sscanf(s + 5, "%d %d", &j->dispOff, &j->len) != 2 || (j->len != 1 && j->len != 4)) return 0; }   /* a struct field: the displacement in that instruction */
    {   const char *n = strstr(s, "nth ");                 /* a pattern that fits a set number of places on purpose: "nth 2/3" */
        if (n && (sscanf(n + 4, "%d/%d", &j->nth, &j->of) != 2 || j->nth < 1 || j->of < j->nth || j->of > 64)) return 0; }
    return 1;
}
static uint32_t job_answer(const PatJob *j, uint32_t matchOff)
{
    uint32_t a = matchOff + (uint32_t)j->off;                 /* offset in .text */
    if (a + 8 > g_textSz) return 0;
    if (j->follow == 1) { if (g_text[a] != 0xE8) return 0; return g_textVa + a + 5 + *(const int32_t *)(g_text + a + 1); }
    if (j->follow == 2) return g_textVa + a + (uint32_t)j->len + *(const int32_t *)(g_text + a + j->dispOff);
    if (j->follow == 3) {                                      /* a field offset, not an address: kept as the number */
        int32_t v = j->len == 4 ? *(const int32_t *)(g_text + a + j->dispOff) : (int32_t)(int8_t)g_text[a + j->dispOff];
        return v > 0 && v < 0x100000 ? (uint32_t)v : 0;
    }
    return g_textVa + a;
}

/* every pattern recipe in one pass through the code (indexed by each pattern's first fixed byte) */
static void sweep(AEnt **ents, PatJob *jobs, int n)
{
    if (n <= 0) return;
    int head[256]; int *next = (int *)malloc(sizeof(int) * n);
    if (!next) return;
    for (int i = 0; i < 256; i++) head[i] = -1;
    for (int i = 0; i < n; i++) { uint8_t fb = jobs[i].p.b[jobs[i].p.first]; next[i] = head[fb]; head[fb] = i; }
    for (uint32_t o = 0; o < g_textSz; o++)
        for (int i = head[g_text[o]]; i >= 0; i = next[i]) {
            int st = (int)o - jobs[i].p.first; if (st < 0) continue;
            if (pat_at(&jobs[i].p, (uint32_t)st)) { jobs[i].hits++; if (jobs[i].hits == (jobs[i].nth ? jobs[i].nth : 1)) jobs[i].at = (uint32_t)st; }
        }
    free(next);
    for (int i = 0; i < n; i++) {
        AEnt *e = ents[i];
        int want = jobs[i].of ? jobs[i].of : 1;            /* every pattern must fit exactly as many places as it says (1 unless "nth N/M") */
        uint32_t r = jobs[i].hits == want ? apply_mods(e, job_answer(&jobs[i], jobs[i].at)) : 0;
        if (jobs[i].hits && jobs[i].hits != want) hlog(L"[Address] %hs: its pattern fits %d places (%d expected) - not used.", e->name, jobs[i].hits, want);
        e->rva = r; e->state = r ? (r == e->hint ? 2 : 3) : 4;
    }
}

static void resolve_one(AEnt *e, PatJob *job, int *isJob)
{
    *isJob = 0;
    if (!strncmp(e->how, "class ", 6)) { e->rva = apply_mods(e, class_vmt(e->how + 6)); }
    else if (!strncmp(e->how, "slot ", 5)) {
        char cls[128] = { 0 }; unsigned off = 0;
        if (sscanf(e->how + 5, "%127s %x", cls, &off) == 2) { uint32_t v = class_vmt(cls); e->rva = apply_mods(e, v ? v + off : 0); }
    }
    else if (!strncmp(e->how, "holds ", 6)) {          /* after the others (it needs the name it points at) */
        AEnt *t = find_name(e->how + 6); e->rva = t && t->rva ? apply_mods(e, holder_of(t->rva)) : 0;
    }
    else if (!strncmp(e->how, "pattern ", 8) && parse_job(e->how, job)) { *isJob = 1; return; }
    else e->rva = 0;
    e->state = e->rva ? (e->rva == e->hint ? 2 : 3) : 4;
}

static void resolve_all(void)
{
    PatJob *jobs = (PatJob *)calloc(AMAX, sizeof(PatJob)); AEnt **ents = (AEnt **)calloc(AMAX, sizeof(AEnt *)); int nj = 0;
    if (!jobs || !ents) { free(jobs); free(ents); return; }
    for (int i = 0; i < g_an; i++) {
        if (g_a[i].state || !strncmp(g_a[i].how, "holds ", 6)) continue;
        int isJob; resolve_one(&g_a[i], &jobs[nj], &isJob);
        if (isJob) ents[nj++] = &g_a[i];
    }
    sweep(ents, jobs, nj);
    for (int i = 0; i < g_an; i++) if (!g_a[i].state && !strncmp(g_a[i].how, "holds ", 6)) { int isJob; resolve_one(&g_a[i], &jobs[0], &isJob); }
    free(jobs); free(ents);
}

/* ---- the table files ---- */
static void lib_dir(wchar_t *out) { _snwprintf(out, MAX_PATH - 1, L"%ls\\AddressLibrary", g_hearthDir); out[MAX_PATH - 1] = 0; }

static void load_recipes_file(void)                          /* recipes.txt: name<TAB>hint<TAB>how (for the mods' names) */
{
    wchar_t d[MAX_PATH], p[MAX_PATH]; lib_dir(d); _snwprintf(p, MAX_PATH - 1, L"%ls\\recipes.txt", d);
    FILE *f = _wfopen(p, L"r"); if (!f) return;
    char ln[1024]; int n = 0;
    while (fgets(ln, sizeof ln, f)) {
        if (ln[0] == '#' || ln[0] == '\n' || ln[0] == '\r') continue;
        char *t1 = strchr(ln, '\t'); if (!t1) continue; *t1++ = 0;
        char *t2 = strchr(t1, '\t'); if (!t2) continue; *t2++ = 0;
        size_t l = strlen(t2); while (l && (t2[l - 1] == '\n' || t2[l - 1] == '\r')) t2[--l] = 0;
        if (add_recipe(ln, (uint32_t)strtoul(t1, NULL, 16), t2)) n++;
    }
    fclose(f);
    hlog(L"[Address] recipes.txt: %d recipes.", n);
}

static int load_table(void)                                  /* <version>.txt: name = 0xrva; "# verified" on top if checked */
{
    wchar_t d[MAX_PATH], p[MAX_PATH]; lib_dir(d); _snwprintf(p, MAX_PATH - 1, L"%ls\\%ls.txt", d, g_ver);
    FILE *f = _wfopen(p, L"r"); if (!f) return 0;
    char ln[512]; int n = 0, verified = 0;
    while (fgets(ln, sizeof ln, f)) {
        if (!strncmp(ln, "# verified", 10)) verified = 1;
        if (ln[0] == '#') continue;
        char nm[96]; unsigned v;
        if (sscanf(ln, " %95[^= ] = %x", nm, &v) == 2) {
            AEnt *e = find_name(nm); if (!e) e = add_recipe(nm, 0, NULL);
            if (e) { e->rva = v; e->state = v ? 1 : 4; n++; }
        }
    }
    fclose(f);
    g_status = verified ? 1 : 2;
    hlog(L"[Address] Exanima version %ls: %ls table, %d names.", g_ver, verified ? L"a verified" : L"an earlier generated (UNVERIFIED)", n);
    return 1;
}

static void write_table(void)
{
    wchar_t d[MAX_PATH], p[MAX_PATH]; lib_dir(d); CreateDirectoryW(d, NULL);
    _snwprintf(p, MAX_PATH - 1, L"%ls\\%ls.txt", d, g_ver);
    FILE *f = _wfopen(p, L"w"); if (!f) return;
    fprintf(f, "# Hearth Address Library - Exanima version %ls%s%s\n", g_ver, g_gameText[0] ? " - the game says " : "", g_gameText);
    fprintf(f, "# generated by Hearth " "%ls" " - UNVERIFIED: please send this file in, so it can be checked and shipped.\n", HEARTH_VERSION);
    for (int i = 0; i < g_an; i++) fprintf(f, "%s = 0x%X\n", g_a[i].name, g_a[i].state == 4 ? 0 : g_a[i].rva);
    fclose(f);
}

/* ---- start ---- */
void addrlib_init(void)
{
    if (!g_alockInit) { InitializeCriticalSection(&g_alock); g_alockInit = 1; }
    if (!read_game_file()) { hlog(L"[Address] Couldn't read Exanima.exe - every name falls back to the usual place."); g_status = 0; }
    else hlog(L"[Address] The game says it is %hs (fingerprint %ls).", g_gameText[0] ? g_gameText : "(no version text found)", g_ver);
    for (size_t i = 0; i < sizeof k_builtin / sizeof k_builtin[0]; i++) {
        char b[1024]; strncpy(b, k_builtin[i], sizeof b - 1); b[sizeof b - 1] = 0;
        char *t1 = strchr(b, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL; if (!t2) continue;
        *t1++ = 0; *t2++ = 0; add_recipe(b, (uint32_t)strtoul(t1, NULL, 16), t2);
    }
    if (!g_text) { for (int i = 0; i < g_an; i++) { g_a[i].rva = g_a[i].hint; g_a[i].state = 2; } return; }
    load_recipes_file();
    ULONGLONG t0 = GetTickCount64();
    if (!load_table()) {
        resolve_all();
        g_status = 3;
        write_table();
        hlog(L"[Address] Exanima version %ls is new to Hearth: names found again in %llu ms - table written (UNVERIFIED).", g_ver, GetTickCount64() - t0);
    } else resolve_all();                                    /* names the table doesn't have (a mod's newer recipes) */
    for (int i = 0; i < g_an; i++) {                         /* "X#2": a second way to find X - both must agree, or X isn't used */
        size_t l = strlen(g_a[i].name);
        if (l < 3 || strcmp(g_a[i].name + l - 2, "#2")) continue;
        char base[80]; memcpy(base, g_a[i].name, l - 2); base[l - 2] = 0;
        AEnt *b = find_name(base); if (!b) continue;
        if (b->rva && g_a[i].rva && b->rva != g_a[i].rva) {
            hlog(L"[Address] %hs: its two recipes disagree (0x%X, 0x%X) - not used.", base, b->rva, g_a[i].rva);
            b->rva = 0; b->state = 4;
        } else if (b->rva && !g_a[i].rva) hlog(L"[Address] %hs: only one of its two recipes found it (0x%X) - used, unchecked.", base, b->rva);
        else if (!b->rva && g_a[i].rva) {
            b->rva = g_a[i].rva; b->state = b->rva == b->hint ? 2 : 3;
            hlog(L"[Address] %hs: found by its second recipe only (0x%X) - used, unchecked.", base, b->rva);
        }
    }
    int usual = 0, moved = 0, tab = 0; g_found = g_missing = 0;
    for (int i = 0; i < g_an; i++) {
        AEnt *e = &g_a[i];
        if (e->state == 4) { g_missing++; hlog(L"[Address] %hs: not found in this game version.", e->name); continue; }
        g_found++; if (e->state == 1) tab++; else if (e->state == 2) usual++; else { moved++; hlog(L"[Address] %hs: moved, 0x%X -> 0x%X.", e->name, e->hint, e->rva); }
    }
    hlog(L"[Address] %d of %d names (%d from the table, %d found at the usual place, %d moved, %d missing).", g_found, g_an, tab, usual, moved, g_missing);
    /* self-check: Hearth's own names against where they are on 0.9.5.2 */
    int same = 0, own = (int)(sizeof k_builtin / sizeof k_builtin[0]);
    for (int i = 0; i < own; i++) { char nm[96]; sscanf(k_builtin[i], "%95[^\t]", nm); AEnt *e = find_name(nm); if (e && e->rva && e->rva == e->hint) same++; }
    hlog(L"[Address] CHECK %ls: %d of %d of Hearth's own names where Exanima 0.9.5.2 has them.", same == own ? L"ok" : L"(another game version?)", same, own);
}

/* Hearth's own use: the rva, or 0 */
uint32_t addr_rva(const char *name)
{
    AEnt *e = find_name(name);
    if (!e) { hlog(L"[Address] \"%hs\": no such name (a typo?).", name); return 0; }
    if (!e->rva && !e->warned) { e->warned = 1; hlog(L"[Address] \"%hs\" isn't known in this game version - what needs it is off.", name); }
    return e->rva;
}

/* shown once, when the in-game menu is first there */
const wchar_t *addrlib_notice(void)
{
    static wchar_t msg[256];
    if (g_noticeShown || (g_status != 2 && g_status != 3)) return NULL;
    g_noticeShown = 1;
    _snwprintf(msg, 255, L"Unknown Exanima version: Hearth found %d of %d game things. Please send in HearthLoader\\AddressLibrary\\%ls.txt", g_found, g_an, g_ver);
    return msg;
}

/* ---- the API for mods (HearthGetAddressApi(1)) ---- */
static void *api_get(const char *name)
{
    if (!name) return NULL;
    EnterCriticalSection(&g_alock);
    AEnt *e = find_name(name); uint32_t r = 0;
    if (!e) hlog(L"[Address] A mod asked for \"%hs\": no such name (a typo, or a recipe the mod didn't add).", name);
    else { r = e->rva; if (!r && !e->warned) { e->warned = 1; hlog(L"[Address] \"%hs\" isn't known in this game version.", name); } }
    LeaveCriticalSection(&g_alock);
    return r ? g_exeBase + r : NULL;
}
static int api_need(const char *const *names, void **out, int n, const wchar_t *feature)
{
    int all = 1;
    for (int i = 0; i < n; i++) { void *a = api_get(names[i]); if (out) out[i] = a; if (!a) all = 0; }
    if (!all) hlog(L"[Address] %ls is off: a game thing it needs isn't known in this version.", feature ? feature : L"A feature");
    return all;
}
static const wchar_t *api_version(void) { return g_ver; }
static int api_status(void) { return g_status; }
static int api_add(const char *name, uint32_t hint, const char *how)   /* a mod brings a recipe Hearth doesn't have yet */
{
    if (!name || !how) return 0;
    EnterCriticalSection(&g_alock);
    AEnt *e = find_name(name);
    if (e && e->state) { LeaveCriticalSection(&g_alock); return e->rva != 0; }   /* the table (or an earlier mod) already has it */
    e = add_recipe(name, hint, how);
    int ok = 0;
    if (e && g_text) {
        PatJob j; int isJob; resolve_one(e, &j, &isJob);
        if (isJob) { AEnt *one[1] = { e }; sweep(one, &j, 1); }
        ok = e->rva != 0;
        if (e->state == 3) hlog(L"[Address] %hs: moved, 0x%X -> 0x%X.", e->name, e->hint, e->rva);
        if (e->state == 4) hlog(L"[Address] %hs: not found in this game version.", e->name);
    } else if (e) { e->rva = hint; e->state = 2; ok = 1; }
    LeaveCriticalSection(&g_alock);
    return ok;
}
typedef struct {
    uint32_t size, version;
    void *(*Get)(const char *name);
    int (*Need)(const char *const *names, void **out, int n, const wchar_t *feature);
    const wchar_t *(*Version)(void);
    int (*Status)(void);
    int (*Add)(const char *name, uint32_t hint, const char *how);
} AddressApiV1;
static const AddressApiV1 k_addrApi = { sizeof(AddressApiV1), 1, api_get, api_need, api_version, api_status, api_add };
const void *address_api(void) { return &k_addrApi; }

/* Hearth's own use: where a name is, or NULL (no log when it isn't known) */
void *address_get(const char *name) { AEnt *e = find_name(name); return e && e->rva ? (void *)(g_exeBase + e->rva) : NULL; }
