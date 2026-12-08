/*
 * Hearth Loader - managed hooks for mods.
 * Copyright (c) 2026 ColtonDev. MIT License (see LICENSE).
 *
 * Mods don't patch the game directly; they ask the loader, which checks that
 * the game code is what the mod expects, refuses clashes between mods, keeps a
 * record so everything can be put back, and reports the result.
 *
 * Two kinds of hook:
 *  - pointer hooks: swap a function pointer stored in the game (for example a
 *    method slot in one of its class tables), after checking the slot holds the
 *    expected pointer and that the code it points to starts with the expected
 *    bytes;
 *  - camera CALL hooks: redirect one of a fixed set of known CALL instructions
 *    in the game's camera, movement and head-rendering code to the mod. Mods
 *    usually live more than 2 GB away from the game, beyond a CALL's reach, so
 *    the CALL goes to a small jump placed next to the game, which jumps on to
 *    the mod.
 */
#include "core.h"

/* ---- request/result layouts used by mods ---- */
typedef struct {
    uint32_t size, version;     /* >= 0x38, 1 */
    void   **slot;              /* where the pointer lives */
    void    *expected;          /* what it must hold now */
    void    *replacement;       /* what to put there */
    uint64_t sigLen;            /* 0..8 bytes to check at `expected` */
    uint8_t  sig[8];
    void   **next;              /* 0.9.10+: optional; set = share the slot, filled with what to call on */
} PtrHookRequest;

typedef struct {
    uint32_t size;              /* caller sets (0x20) */
    uint32_t handle;            /* nonzero when installed */
    uint32_t state;             /* 1 = installed and active */
    uint32_t win32;             /* Windows error, if any */
    uint32_t flags;             /* 0 = clean; 2 = already managed for this mod */
    uint32_t reserved[3];
} HookResult;

typedef struct {
    uint32_t size;              /* caller sets (0x10) */
    uint32_t released;          /* hooks put back */
    uint32_t remaining;         /* hooks that could not be put back */
    uint32_t win32;
} ReleaseResult;

enum { HK_ERR_ARGS = -1, HK_ERR_MISMATCH = -3, HK_ERR_CONFLICT = -4, HK_ERR_CHANGED = -5, HK_ERR_PROTECT = -6,
       HK_ERR_NOTFOUND = -7, HK_ERR_GAME = -10, HK_ERR_UNKNOWN_SITE = -20, HK_ERR_TRAMPOLINE = -23, HK_ERR_INCOMPLETE = -30 };

/* ---- records ---- */
enum { KIND_PTR = 1, KIND_CALL = 2 };
typedef struct {
    int      used, kind;
    uint32_t handle;
    wchar_t  owner[64];
    uint8_t *addr;              /* pointer slot, or the CALL instruction */
    uint64_t orig;              /* original pointer, or original rel32 */
    uint64_t repl;              /* new pointer, or the mod's target */
    uint8_t *tramp;             /* CALL: the jump next to the game */
    int      chain;             /* CALL put in through the general call-hook service (can be chained);
                                   PTR put in with a `next` (shares the slot) */
    void   **nextVar;           /* PTR chained: the mod's variable holding what it calls on */
} HookRec;

#define HOOK_MAX 128
static HookRec g_hooks[HOOK_MAX];
static uint32_t g_nextHandle = 1;
static CRITICAL_SECTION g_hookLock;
static volatile LONG g_lockInit;

static void lock(void)
{
    if (!InterlockedCompareExchange(&g_lockInit, 1, 0)) InitializeCriticalSection(&g_hookLock), InterlockedExchange(&g_lockInit, 2);
    while (g_lockInit != 2) Sleep(0);
    EnterCriticalSection(&g_hookLock);
}
static void unlock(void) { LeaveCriticalSection(&g_hookLock); }

static void owner_copy(wchar_t dst[64], const wchar_t *owner)
{
    size_t i = 0;
    if (owner) for (; owner[i] && i < 63; i++) dst[i] = owner[i];
    dst[i] = 0;
}

static int in_exe(const void *p, size_t len)
{
    const uint8_t *b = p;
    return b >= g_exeBase && b + len <= g_exeBase + g_exeSize;
}

static int readable(const void *p, size_t len)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!p || !VirtualQuery(p, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT) return 0;
    if (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return 0;
    return (const uint8_t *)p + len <= (const uint8_t *)mbi.BaseAddress + mbi.RegionSize;
}

static int write_code(void *at, const void *src, size_t len, DWORD *err)
{
    DWORD old;
    if (!VirtualProtect(at, len, PAGE_EXECUTE_READWRITE, &old)) { *err = GetLastError(); return 0; }
    if (len == 8 && ((uintptr_t)at & 7) == 0) InterlockedExchange64((volatile LONG64 *)at, *(const LONG64 *)src);
    else if (len == 4 && ((uintptr_t)at & 3) == 0) InterlockedExchange((volatile LONG *)at, *(const LONG *)src);
    else memcpy(at, src, len);
    VirtualProtect(at, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, len);
    return 1;
}

static HookRec *find_handle(uint32_t h)
{
    for (int i = 0; i < HOOK_MAX; i++) if (g_hooks[i].used && g_hooks[i].handle == h) return &g_hooks[i];
    return NULL;
}
static HookRec *find_addr(const uint8_t *addr)
{
    for (int i = 0; i < HOOK_MAX; i++) if (g_hooks[i].used && g_hooks[i].addr == addr) return &g_hooks[i];
    return NULL;
}
static HookRec *new_rec(void)
{
    for (int i = 0; i < HOOK_MAX; i++) if (!g_hooks[i].used) { memset(&g_hooks[i], 0, sizeof g_hooks[i]); return &g_hooks[i]; }
    return NULL;
}

static void result_clear(HookResult *r)
{
    if (!r) return;
    uint32_t sz = r->size >= sizeof *r ? (uint32_t)sizeof *r : r->size;
    if (sz > 4) memset((uint8_t *)r + 4, 0, sz - 4);
}

/* ---------------------------------------------------------------- pointer hooks */
static int install_pointer(const wchar_t *owner, const PtrHookRequest *rq, HookResult *res)
{
    result_clear(res);
    if (!owner || !owner[0] || !rq || rq->size < sizeof *rq || rq->version != 1 || !res || res->size < 0x14) return HK_ERR_ARGS;
    uint8_t *slot = (uint8_t *)rq->slot;
    if (((uintptr_t)slot & 7) || !in_exe(slot, 8) || !readable(slot, 8) || rq->sigLen > 8) return HK_ERR_ARGS;
    lock();
    void *cur = *(void *volatile *)slot;
    /* hooks already on this slot: the top one is the one the slot points to */
    HookRec *top = NULL; int nOn = 0, allShare = 1;
    for (int i = 0; i < HOOK_MAX; i++)
        if (g_hooks[i].used && g_hooks[i].kind == KIND_PTR && g_hooks[i].addr == slot) {
            nOn++; if (!g_hooks[i].chain) allShare = 0;
            if (g_hooks[i].repl == (uint64_t)(uintptr_t)cur) top = &g_hooks[i];
            if (!_wcsicmp(g_hooks[i].owner, owner) && g_hooks[i].repl == (uint64_t)(uintptr_t)rq->replacement) {
                res->handle = g_hooks[i].handle; res->state = 1; res->flags = 2;
                if (rq->next && g_hooks[i].chain) *rq->next = (void *)(uintptr_t)g_hooks[i].orig;
                unlock(); return 0;
            }
        }
    if (nOn) {
        HookRec *bottom = NULL;
        for (int i = 0; i < HOOK_MAX; i++)
            if (g_hooks[i].used && g_hooks[i].kind == KIND_PTR && g_hooks[i].addr == slot && (!bottom || g_hooks[i].handle < bottom->handle)) bottom = &g_hooks[i];
        if (!rq->next || !allShare || !top || !bottom || bottom->orig != (uint64_t)(uintptr_t)rq->expected) {
            const wchar_t *who = top ? top->owner : (bottom ? bottom->owner : L"another mod");
            unlock();
            hlog(L"[Hooks] Refused pointer hook for %ls: %ls already manages that slot%ls.", owner, who,
                 rq->next ? L" and doesn't share it" : L" (sharing needs a `next`)");
            return HK_ERR_CONFLICT;
        }
    } else if (cur != rq->expected) { unlock(); hlog(L"[Hooks] Refused pointer hook for %ls: the game holds a different pointer (game version?).", owner); return HK_ERR_MISMATCH; }
    if (rq->sigLen && (!readable(rq->expected, (size_t)rq->sigLen) || memcmp(rq->expected, rq->sig, (size_t)rq->sigLen))) {
        unlock(); hlog(L"[Hooks] Refused pointer hook for %ls: the target code doesn't match (game version?).", owner); return HK_ERR_MISMATCH;
    }
    HookRec *r = new_rec();
    if (!r) { unlock(); return HK_ERR_ARGS; }
    if (rq->next) *rq->next = cur;                     /* the game's function, or the mod below ours */
    DWORD err = 0;
    uint64_t nv = (uint64_t)(uintptr_t)rq->replacement;
    if (!write_code(slot, &nv, 8, &err)) { unlock(); res->win32 = err; return HK_ERR_PROTECT; }
    r->used = 1; r->kind = KIND_PTR; r->handle = g_nextHandle++; owner_copy(r->owner, owner);
    r->addr = slot; r->orig = (uint64_t)(uintptr_t)cur; r->repl = nv;
    r->chain = rq->next != NULL; r->nextVar = rq->next;
    res->handle = r->handle; res->state = 1;
    if (nOn) res->flags |= 4;                          /* 4 = shares the slot with other mods */
    unlock();
    if (nOn) hlog(L"[Hooks] Pointer hook for %ls goes in front of %d other mod(s) on the same slot.", owner, nOn);
    hlog(L"[Hooks] Installed pointer hook for owner:");
    hlog(L"%ls", owner);
    return 0;
}

static int remove_locked(HookRec *r, DWORD *err)
{
    if (r->kind == KIND_PTR) {
        if (*(volatile uint64_t *)r->addr != r->repl) {
            /* not on top: if a sharing mod sits above, point it past us */
            HookRec *above = NULL;
            for (int i = 0; i < HOOK_MAX; i++)
                if (g_hooks[i].used && &g_hooks[i] != r && g_hooks[i].kind == KIND_PTR && g_hooks[i].addr == r->addr && g_hooks[i].orig == r->repl) above = &g_hooks[i];
            if (!above || !above->chain || !above->nextVar || !r->chain) return HK_ERR_CHANGED;   /* someone else changed it since */
            above->orig = r->orig;
            *(void *volatile *)above->nextVar = (void *)(uintptr_t)r->orig;
        } else if (!write_code(r->addr, &r->orig, 8, err)) return HK_ERR_PROTECT;
    } else {
        int32_t curRel = *(volatile int32_t *)(r->addr + 1);
        uint8_t *curTarget = r->addr + 5 + curRel;
        if (r->addr[0] != 0xE8 || curTarget != r->tramp) return HK_ERR_CHANGED;
        int32_t orig = (int32_t)r->orig;
        if (!write_code(r->addr + 1, &orig, 4, err)) return HK_ERR_PROTECT;
    }
    r->used = 0;
    return 0;
}

static int remove_hook(const wchar_t *owner, uint32_t handle)
{
    if (!owner) return HK_ERR_ARGS;
    lock();
    HookRec *r = find_handle(handle);
    if (!r || _wcsicmp(r->owner, owner)) { unlock(); return HK_ERR_NOTFOUND; }
    DWORD err = 0;
    int rc = remove_locked(r, &err);
    unlock();
    if (rc) hlog(L"[Hooks] Could not remove hook %u for %ls (code %d).", handle, owner, rc);
    return rc;
}

static int release_owner(const wchar_t *owner, ReleaseResult *res)
{
    if (!owner || !res || res->size < 0x10) return HK_ERR_ARGS;
    res->released = res->remaining = res->win32 = 0;
    lock();
    for (;;) {             /* newest first */
        HookRec *last = NULL;
        for (int i = 0; i < HOOK_MAX; i++)
            if (g_hooks[i].used && !_wcsicmp(g_hooks[i].owner, owner) && g_hooks[i].handle != 0xFFFFFFFFu &&
                (!last || g_hooks[i].handle > last->handle)) last = &g_hooks[i];
        if (!last) break;
        DWORD err = 0;
        if (remove_locked(last, &err) == 0) res->released++;
        else { res->remaining++; if (err) res->win32 = err; last->handle = 0xFFFFFFFFu; /* skip it this round */ }
    }
    for (int i = 0; i < HOOK_MAX; i++) if (g_hooks[i].used && g_hooks[i].handle == 0xFFFFFFFFu) g_hooks[i].handle = g_nextHandle++;
    unlock();
    hlog(L"[Hooks] Released %u hook(s) for %ls; %u could not be put back.", res->released, owner, res->remaining);
    return res->remaining ? HK_ERR_CHANGED : 0;
}

static int query_hook(const wchar_t *owner, uint32_t handle, HookResult *res)
{
    if (!owner || !res || res->size < 0x14) return HK_ERR_ARGS;
    result_clear(res);
    lock();
    HookRec *r = find_handle(handle);
    int ok = r && !_wcsicmp(r->owner, owner);
    if (ok) { res->handle = r->handle; res->state = 1; }
    unlock();
    return ok ? 0 : HK_ERR_NOTFOUND;
}

static int not_supported(void) { return HK_ERR_ARGS; }

typedef struct {
    uint32_t size, version;
    int (*InstallPointer)(const wchar_t *owner, const PtrHookRequest *req, HookResult *res);
    int (*Remove)(const wchar_t *owner, uint32_t handle);
    int (*ReleaseOwner)(const wchar_t *owner, ReleaseResult *res);
    int (*Query)(const wchar_t *owner, uint32_t handle, HookResult *res);
    int (*Reserved)(void);
} HooksApiV1;

static const HooksApiV1 k_hooksApi = { sizeof(HooksApiV1), 1, install_pointer, remove_hook, release_owner, query_hook, not_supported };
const void *hooks_api(void) { return &k_hooksApi; }

/* ---------------------------------------------------------------- camera CALL hooks */
/* The game's camera-related CALL instructions mods may take over (Exanima
   0.9.5.2 x64, offsets from the start of Exanima.exe), what each calls
   originally, and the navigation method slot that goes with them. */
/* Where they are comes from the Address Library (by name), so a game update that only moves code
   doesn't break them; the checks below still make sure each is the code expected. */
typedef struct { uint32_t site, target; const wchar_t *name; const char *siteName, *targetName; } CamSite;
static CamSite k_camSites[] = {
    { 0, 0, L"Combat facing",        "site.Cam.CombatFacing",       "fn.Cam.CombatFacing" },
    { 0, 0, L"Movement A",           "site.Cam.MovementA",          "fn.Cam.MovementA" },
    { 0, 0, L"Movement B",           "site.Cam.MovementB",          "fn.Cam.MovementB" },
    { 0, 0, L"Walk force",           "site.Cam.WalkForce",          "fn.Cam.WalkForce" },
    { 0, 0, L"Physical forward",     "site.Cam.PhysicalForward",    "fn.Cam.PhysicalForward" },
    { 0, 0, L"Head queue recursive", "site.Cam.HeadQueueRecursive", "fn.Cam.HeadQueue" },
    { 0, 0, L"Head queue top-level", "site.Cam.HeadQueueTop",       "fn.Cam.HeadQueue" },
};
#define CAM_SITES (int)(sizeof k_camSites / sizeof k_camSites[0])
static uint32_t g_navSlot, g_navTarget;
#define NAV_SLOT   g_navSlot
#define NAV_TARGET g_navTarget
static void cam_addresses(void)                     /* once: from the Address Library */
{
    static int done; if (done) return; done = 1;
    for (int i = 0; i < CAM_SITES; i++) { k_camSites[i].site = addr_rva(k_camSites[i].siteName); k_camSites[i].target = addr_rva(k_camSites[i].targetName); }
    g_navSlot = addr_rva("slot.TNavCameraControl.Update"); g_navTarget = addr_rva("fn.NavCamera.Update");
}

static uint8_t *g_trampPage;
static int g_trampUsed;

/* Finds a free page within reach of a 32-bit CALL from the game's code. */
static uint8_t *alloc_near_exe(void)
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t gran = si.dwAllocationGranularity ? si.dwAllocationGranularity : 0x10000;
    uintptr_t lo = (uintptr_t)g_exeBase > 0x70000000u ? (uintptr_t)g_exeBase - 0x70000000u : 0x10000;
    uintptr_t hi = (uintptr_t)g_exeBase + g_exeSize + 0x70000000u;
    /* below the game first, then above */
    for (uintptr_t a = ((uintptr_t)g_exeBase - gran) & ~(gran - 1); a > lo; a -= gran) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((void *)a, &mbi, sizeof mbi)) continue;
        if (mbi.State != MEM_FREE) { a = ((uintptr_t)mbi.AllocationBase & ~(gran - 1)); if (a <= lo) break; continue; }
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (p) return p;
    }
    for (uintptr_t a = ((uintptr_t)g_exeBase + g_exeSize + gran) & ~(gran - 1); a < hi; a += gran) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((void *)a, &mbi, sizeof mbi)) continue;
        if (mbi.State != MEM_FREE) { a = ((uintptr_t)mbi.BaseAddress + mbi.RegionSize + gran - 1) & ~(gran - 1); a -= gran; continue; }
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (p) return p;
    }
    return NULL;
}

static uint8_t *make_trampoline(uint64_t target)
{
    if (!g_trampPage) g_trampPage = alloc_near_exe();
    if (!g_trampPage || g_trampUsed >= 0x1000 / 16) return NULL;
    uint8_t *t = g_trampPage + 16 * g_trampUsed++;
    t[0] = 0xFF; t[1] = 0x25; t[2] = t[3] = t[4] = t[5] = 0;      /* jmp qword [rip+0] */
    memcpy(t + 6, &target, 8);
    t[14] = t[15] = 0xCC;
    FlushInstructionCache(GetCurrentProcess(), t, 16);
    return t;
}

static const CamSite *cam_site(const uint8_t *site)
{
    cam_addresses();
    for (int i = 0; i < CAM_SITES; i++) if (g_exeBase + k_camSites[i].site == site) return &k_camSites[i];
    return NULL;
}

static int site_is_original(const CamSite *s)
{
    if (!s->site || !s->target) return 0;
    uint8_t *p = g_exeBase + s->site;
    return p[0] == 0xE8 && p + 5 + *(int32_t *)(p + 1) == g_exeBase + s->target;
}

static int cam_begin(const wchar_t *owner)
{
    if (!owner || !owner[0]) return HK_ERR_ARGS;
    cam_addresses();
    if (!NAV_SLOT || !NAV_TARGET || g_exeSize < NAV_SLOT + 8) { hlog(L"[CameraHooks] %ls: the navigation slot isn't known in this game version.", owner); return HK_ERR_GAME; }
    lock();
    int bad = 0;
    for (int i = 0; i < CAM_SITES; i++) {
        HookRec *r = find_addr(g_exeBase + k_camSites[i].site);
        if (r ? _wcsicmp(r->owner, owner) != 0 : !site_is_original(&k_camSites[i])) {
            hlog(L"[CameraHooks] %ls: unexpected code or another mod at \"%ls\".", owner, k_camSites[i].name); bad++;
        }
    }
    HookRec *nr = find_addr(g_exeBase + NAV_SLOT);
    if (nr ? _wcsicmp(nr->owner, owner) != 0 : *(uint8_t **)(g_exeBase + NAV_SLOT) != g_exeBase + NAV_TARGET) {
        hlog(L"[CameraHooks] %ls: the navigation slot isn't what this game version should have.", owner); bad++;
    }
    unlock();
    if (bad) return HK_ERR_GAME;
    hlog(L"[CameraHooks] %ls: all %d camera CALL sites and the navigation slot checked.", owner, CAM_SITES);
    return 0;
}

static int cam_install(const wchar_t *owner, uint8_t *site, void *target, HookResult *res)
{
    result_clear(res);
    if (!owner || !owner[0] || !res || res->size < 0x14 || !target) return HK_ERR_ARGS;
    const CamSite *s = cam_site(site);
    if (!s) { hlog(L"[CameraHooks] %ls asked for a CALL site Hearth doesn't manage; refused.", owner); return HK_ERR_UNKNOWN_SITE; }
    lock();
    HookRec *ex = find_addr(site);
    if (ex) {
        int same = !_wcsicmp(ex->owner, owner) && ex->repl == (uint64_t)(uintptr_t)target;
        if (same) { res->handle = ex->handle; res->state = 1; res->flags = 2; unlock(); return 0; }
        unlock();
        hlog(L"[CameraHooks] Refused \"%ls\" for %ls: %ls already manages it.", s->name, owner, ex->owner);
        return HK_ERR_CONFLICT;
    }
    if (!site_is_original(s)) { unlock(); hlog(L"[CameraHooks] Refused \"%ls\" for %ls: unexpected game code.", s->name, owner); return HK_ERR_MISMATCH; }
    uint8_t *t = make_trampoline((uint64_t)(uintptr_t)target);
    if (!t) { unlock(); res->win32 = GetLastError(); return HK_ERR_TRAMPOLINE; }
    int64_t rel = (int64_t)(t - (site + 5));
    if (rel < INT32_MIN || rel > INT32_MAX) { unlock(); return HK_ERR_TRAMPOLINE; }
    HookRec *r = new_rec();
    if (!r) { unlock(); return HK_ERR_ARGS; }
    int32_t orig = *(int32_t *)(site + 1), nrel = (int32_t)rel;
    DWORD err = 0;
    if (!write_code(site + 1, &nrel, 4, &err)) { unlock(); res->win32 = err; return HK_ERR_PROTECT; }
    r->used = 1; r->kind = KIND_CALL; r->handle = g_nextHandle++; owner_copy(r->owner, owner);
    r->addr = site; r->orig = (uint64_t)(uint32_t)orig; r->repl = (uint64_t)(uintptr_t)target; r->tramp = t;
    res->handle = r->handle; res->state = 1;
    unlock();
    hlog(L"[CameraHooks] \"%ls\" now goes to %ls.", s->name, owner);
    return 0;
}

static int cam_commit(const wchar_t *owner)
{
    if (!owner) return HK_ERR_ARGS;
    lock();
    int calls = 0, nav = 0;
    for (int i = 0; i < HOOK_MAX; i++) {
        HookRec *r = &g_hooks[i];
        if (!r->used || _wcsicmp(r->owner, owner)) continue;
        if (r->kind == KIND_CALL && cam_site(r->addr)) calls++;
        if (r->kind == KIND_PTR && r->addr == g_exeBase + NAV_SLOT) nav = 1;
    }
    unlock();
    hlog(L"[CameraHooks] %ls: %d of %d camera hooks in place.", owner, calls + nav, CAM_SITES + 1);
    return (calls == CAM_SITES && nav) ? 0 : HK_ERR_INCOMPLETE;
}

typedef struct {
    uint32_t size, version;
    int (*Begin)(const wchar_t *owner);
    int (*InstallCall)(const wchar_t *owner, uint8_t *site, void *target, HookResult *res);
    int (*Commit)(const wchar_t *owner);
} CameraHostV1;

static const CameraHostV1 k_cameraHost = { sizeof(CameraHostV1), 1, cam_begin, cam_install, cam_commit };
const void *camera_host(void) { return &k_cameraHost; }

/* ---------------------------------------------------------------- general CALL hooks (chainable)
 * Any mod can redirect one of the game's CALL instructions to its own
 * function. Hearth checks the instruction calls what the mod expects; if
 * another mod already redirected it (through this service), the new hook is
 * put in front and told whom to call next, so both work. Undone newest-first
 * by Remove/ReleaseOwner. */
static HookRec *top_at(const uint8_t *site)
{
    HookRec *t = NULL;
    for (int i = 0; i < HOOK_MAX; i++)
        if (g_hooks[i].used && g_hooks[i].addr == site && (!t || g_hooks[i].handle > t->handle)) t = &g_hooks[i];
    return t;
}

static int call_install(const wchar_t *owner, uint8_t *site, void *expected, void *replacement, void **next, HookResult *res)
{
    if (res) result_clear(res);
    if (!owner || !owner[0] || !site || !expected || !replacement || !next || !res || res->size < 0x14) return HK_ERR_ARGS;
    if (!in_exe(site, 5) || !in_exe(expected, 1)) return HK_ERR_ARGS;
    lock();
    HookRec *top = top_at(site);
    void *callNext;
    if (top) {
        if (!_wcsicmp(top->owner, owner) && top->repl == (uint64_t)(uintptr_t)replacement) {
            res->handle = top->handle; res->state = 1; res->flags = 2; unlock(); return 0;
        }
        for (int i = 0; i < HOOK_MAX; i++)
            if (g_hooks[i].used && g_hooks[i].addr == site && !g_hooks[i].chain) {
                unlock(); hlog(L"[Hooks] Refused call hook for %ls: %ls manages that call and can't share it.", owner, g_hooks[i].owner);
                return HK_ERR_CONFLICT;
            }
        if (site[0] != 0xE8 || site + 5 + *(int32_t *)(site + 1) != top->tramp) {
            unlock(); hlog(L"[Hooks] Refused call hook for %ls: the call was changed outside Hearth.", owner); return HK_ERR_CHANGED;
        }
        /* the chain must start at the function this mod expects */
        HookRec *first = NULL;
        for (int i = 0; i < HOOK_MAX; i++)
            if (g_hooks[i].used && g_hooks[i].addr == site && (!first || g_hooks[i].handle < first->handle)) first = &g_hooks[i];
        if (!first || site + 5 + (int32_t)first->orig != (uint8_t *)expected) {
            unlock(); hlog(L"[Hooks] Refused call hook for %ls: that call doesn't go where expected (game version?).", owner); return HK_ERR_MISMATCH;
        }
        callNext = (void *)(uintptr_t)top->repl;
    } else {
        if (site[0] != 0xE8 || site + 5 + *(int32_t *)(site + 1) != (uint8_t *)expected) {
            unlock(); hlog(L"[Hooks] Refused call hook for %ls: unexpected game code (game version?).", owner); return HK_ERR_MISMATCH;
        }
        callNext = expected;
    }
    uint8_t *t = make_trampoline((uint64_t)(uintptr_t)replacement);
    if (!t) { unlock(); res->win32 = GetLastError(); return HK_ERR_TRAMPOLINE; }
    int64_t rel = (int64_t)(t - (site + 5));
    if (rel < INT32_MIN || rel > INT32_MAX) { unlock(); return HK_ERR_TRAMPOLINE; }
    HookRec *r = new_rec();
    if (!r) { unlock(); return HK_ERR_ARGS; }
    int32_t prev = *(int32_t *)(site + 1), nrel = (int32_t)rel;
    *next = callNext;              /* set before the game can reach the new hook */
    DWORD err = 0;
    if (!write_code(site + 1, &nrel, 4, &err)) { unlock(); res->win32 = err; return HK_ERR_PROTECT; }
    r->used = 1; r->kind = KIND_CALL; r->chain = 1; r->handle = g_nextHandle++; owner_copy(r->owner, owner);
    r->addr = site; r->orig = (uint64_t)(uint32_t)prev; r->repl = (uint64_t)(uintptr_t)replacement; r->tramp = t;
    res->handle = r->handle; res->state = 1;
    unlock();
    hlog(L"[Hooks] Call at Exanima.exe+%llX now goes to %ls%ls.", (unsigned long long)(site - g_exeBase), owner, top ? L" (shared with another mod)" : L"");
    return 0;
}

typedef struct {
    uint32_t size, version;
    int (*Install)(const wchar_t *owner, uint8_t *site, void *expected, void *replacement, void **next, HookResult *res);
} CallHookApiV1;
static const CallHookApiV1 k_callApi = { sizeof(CallHookApiV1), 1, call_install };
const void *call_hook_api(void) { return &k_callApi; }
