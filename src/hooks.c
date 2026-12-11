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
 *
 * What it guarantees (and what it doesn't) is written up in docs/HOOKS.md.
 */
#include "core.h"
#include <tlhelp32.h>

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
    uint32_t flags;             /* 0 = clean; 2 = already managed for this mod; 4 = shares the slot / call with other mods;
                                   8 = installed, but the memory's protection couldn't be put back (0.9.31);
                                   16 = installed, but Windows reported the instruction cache flush as failed (0.9.31) */
    uint32_t reserved[3];
} HookResult;

typedef struct {
    uint32_t size;              /* caller sets (0x10) */
    uint32_t released;          /* hooks put back */
    uint32_t remaining;         /* hooks that could not be put back */
    uint32_t win32;
} ReleaseResult;

enum { HK_ERR_ARGS = -1, HK_ERR_MISMATCH = -3, HK_ERR_CONFLICT = -4, HK_ERR_CHANGED = -5, HK_ERR_PROTECT = -6,
       HK_ERR_NOTFOUND = -7, HK_ERR_GAME = -10, HK_ERR_UNKNOWN_SITE = -20, HK_ERR_TRAMPOLINE = -23, HK_ERR_INCOMPLETE = -30,
       /* 0.9.31 */
       HK_ERR_VERIFY = -8,      /* the bytes didn't read back as written; the original bytes were put back */
       HK_ERR_BUSY = -9,        /* a game thread kept standing inside the instruction; nothing was changed */
       HK_ERR_FULL = -11 };     /* the hook table is full */
enum { HK_FLAG_ALREADY = 2, HK_FLAG_SHARED = 4, HK_FLAG_PROTECT_KEPT = 8, HK_FLAG_FLUSH_FAILED = 16 };

/* ---- records ---- */
enum { KIND_PTR = 1, KIND_CALL = 2, KIND_PATCH = 3 };   /* KIND_PATCH (0.9.31): a few bytes of the game's code (HearthGetPatchApi) */
#define PATCH_MAX_LEN 16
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
    void   **nextVar;           /* chained: the mod's variable holding what it calls on (CALL ones too from 0.9.31) */
    uint64_t next;              /* CALL chained (0.9.31): what Hearth put in *nextVar - the game's function or the mod below */
    uint32_t plen;              /* PATCH (0.9.31): how many bytes at addr; what was there, and what was put there */
    uint8_t  pOrig[PATCH_MAX_LEN], pNew[PATCH_MAX_LEN];
} HookRec;

/* 0.9.31: the table grows. Records come in blocks of 128 that never move once made, so a record's address stays good for as
   long as its hook is in (the first block is built in; more are made only when it's full), up to 32 blocks: 4096 hooks. It
   was a fixed 128 (the workspace's mods use about 45). */
#define HOOK_BLOCK  128
#define HOOK_BLOCKS 32
#define HOOK_MAX    (HOOK_BLOCK * HOOK_BLOCKS)          /* the most there can be */
static HookRec g_hooks0[HOOK_BLOCK];
static HookRec *g_hookBlock[HOOK_BLOCKS] = { g_hooks0 };
static int g_hookCap = HOOK_BLOCK;                      /* records there are room for now (changed under g_hookLock) */
#define HREC(i) (g_hookBlock[(i) / HOOK_BLOCK][(i) % HOOK_BLOCK])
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

/* ---- writing into the game's memory (0.9.31: every step checked) ----
 * 1. The protection change: if it fails, nothing is written (CW_ERR_PROTECT).
 * 2. The write, then a read-back. If the bytes aren't what was written, the original bytes are put back and checked
 *    (CW_ERR_VERIFY; CW_ERR_STUCK if even that didn't read back - the memory's state is then unknown).
 * 3. The old protection is always put back after a successful change. If that fails, a good write is kept (the hook works)
 *    and HK_FLAG_PROTECT_KEPT is set in *warn - the page stays writable.
 * 4. The instruction cache flush. Windows reporting a failure sets HK_FLAG_FLUSH_FAILED in *warn (on x86-64 it doesn't fail).
 * Aligned 8- and 4-byte writes are single atomic stores. Never logs, allocates or takes a lock: it can run while the game's
 * other threads are paused (see freeze_others). The callers hold g_hookLock, so Hearth never changes the same page's
 * protection from two threads at once. */
enum { CW_OK = 0, CW_ERR_PROTECT = 1, CW_ERR_VERIFY = 2, CW_ERR_STUCK = 3, CW_ERR_BUSY = 4 };
#ifndef CW_AFTER_WRITE
#define CW_AFTER_WRITE(at, len) ((void)0)          /* the hook tests use it to simulate a write that didn't take */
#endif
static void store(void *at, const void *src, size_t len)
{
    if (len == 8 && ((uintptr_t)at & 7) == 0) InterlockedExchange64((volatile LONG64 *)at, *(const LONG64 *)src);
    else if (len == 4 && ((uintptr_t)at & 3) == 0) InterlockedExchange((volatile LONG *)at, *(const LONG *)src);
    else memcpy(at, src, len);
}
static int write_code(void *at, const void *src, size_t len, DWORD *err, uint32_t *warn)
{
    uint8_t before[16]; DWORD old = 0, tmp = 0;
    if (!at || !src || !len || len > sizeof before) { *err = ERROR_INVALID_PARAMETER; return CW_ERR_PROTECT; }
    if (!VirtualProtect(at, len, PAGE_EXECUTE_READWRITE, &old)) { *err = GetLastError(); return CW_ERR_PROTECT; }
    memcpy(before, at, len);
    store(at, src, len);
    CW_AFTER_WRITE(at, len);
    int rc = CW_OK;
    if (memcmp(at, src, len)) {                         /* didn't take: put the original back */
        store(at, before, len);
        rc = memcmp(at, before, len) ? CW_ERR_STUCK : CW_ERR_VERIFY;
        *err = ERROR_WRITE_FAULT;
    }
    if (!VirtualProtect(at, len, old, &tmp)) { *warn |= HK_FLAG_PROTECT_KEPT; if (!*err) *err = GetLastError(); }
    if (!FlushInstructionCache(GetCurrentProcess(), at, len)) { *warn |= HK_FLAG_FLUSH_FAILED; if (!*err) *err = GetLastError(); }
    return rc;
}
static int hk_error(int cw) { return cw == CW_OK ? 0 : cw == CW_ERR_PROTECT ? HK_ERR_PROTECT : cw == CW_ERR_BUSY ? HK_ERR_BUSY : HK_ERR_VERIFY; }

/* ---- pausing the game's other threads around a CALL patch (0.9.31) ----
 * A CALL hook rewrites the 4-byte target inside one CALL instruction (E8 rel32). Another core running that instruction at the
 * same moment could fetch a half-written target if those 4 bytes straddle a cache line, so the process's other threads are
 * paused for the write. A paused thread always stops on an instruction boundary, so none can be inside the rewritten bytes
 * (checked anyway: if one is, they're let go and it's tried again, up to 3 times - HK_ERR_BUSY). Threads that start while
 * pausing are caught by taking the thread list again until a pass finds none new.
 * While they're paused this thread must not log, allocate or take any lock another thread could hold (the heap, the loader
 * lock, Hearth's log), so between freeze_others and thaw_others only VirtualProtect, the write and the flush run.
 * Pointer hooks don't need this: their 8-byte aligned pointer is swapped in one atomic store. */
#define FREEZE_MAX 1024
typedef struct { HANDLE h[FREEZE_MAX]; DWORD id[FREEZE_MAX]; uintptr_t rip[FREEZE_MAX]; int n, missed; } Frozen;
static Frozen g_fz;                                     /* used under g_hookLock only */
static int frozen_has(const Frozen *f, DWORD id) { for (int i = 0; i < f->n; i++) if (f->id[i] == id) return 1; return 0; }
/* pause the thread behind h (ours to keep if it returns 1) */
static int freeze_one(Frozen *f, HANDLE h, DWORD id)
{
    if (f->n >= FREEZE_MAX) { f->missed++; return 0; }
    if (SuspendThread(h) == (DWORD)-1) return 0;        /* it ended meanwhile */
    CONTEXT c __attribute__((aligned(16))); memset(&c, 0, sizeof c); c.ContextFlags = CONTEXT_CONTROL;
    /* GetThreadContext only returns once the thread has really stopped (SuspendThread alone doesn't wait) */
    f->rip[f->n] = GetThreadContext(h, &c) ? (uintptr_t)c.Rip : 0;
    f->h[f->n] = h; f->id[f->n] = id; f->n++;
    return 1;
}
/* The process's threads, walked with ntdll's NtGetNextThread (Vista and later; not in the Windows SDK but stable): it goes
   through this process's threads only, takes microseconds and allocates nothing. The Toolhelp snapshot it replaced (still the
   fallback) lists every thread on the computer - about 50 ms on a busy PC, per patch. */
typedef LONG (NTAPI *NtGetNextThreadFn)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);
static void freeze_others(Frozen *f)
{
    static NtGetNextThreadFn ngt; static int looked;
    if (!looked) { looked = 1; HMODULE nt = GetModuleHandleW(L"ntdll.dll"); ngt = nt ? (NtGetNextThreadFn)(void *)GetProcAddress(nt, "NtGetNextThread") : NULL; }
    f->n = 0; f->missed = 0;
    DWORD me = GetCurrentThreadId(), pid = GetCurrentProcessId();
    const ACCESS_MASK acc = THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION;
    for (int pass = 0; pass < 4; pass++) {             /* again until a pass finds nobody new (a thread started meanwhile) */
        int added = 0;
        if (ngt) {
            HANDLE cur = NULL, nxt = NULL; int keep = 0;
            while (ngt(GetCurrentProcess(), cur, acc, 0, 0, &nxt) == 0) {
                if (cur && !keep) CloseHandle(cur);     /* the walk needs the previous handle until it has the next */
                cur = nxt; keep = 0;
                DWORD id = GetThreadId(cur);
                if (id && id != me && !frozen_has(f, id) && freeze_one(f, cur, id)) { keep = 1; added++; }
            }
            if (cur && !keep) CloseHandle(cur);
        } else {
            HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            if (snap == INVALID_HANDLE_VALUE) break;
            THREADENTRY32 te; te.dwSize = sizeof te;
            if (Thread32First(snap, &te)) do {
                if (te.th32OwnerProcessID == pid && te.th32ThreadID != me && !frozen_has(f, te.th32ThreadID)) {
                    HANDLE h = OpenThread(acc, FALSE, te.th32ThreadID);
                    if (h) { if (freeze_one(f, h, te.th32ThreadID)) added++; else CloseHandle(h); }
                }
                te.dwSize = sizeof te;
            } while (Thread32Next(snap, &te));
            CloseHandle(snap);
        }
        if (!added) break;                              /* nobody new: everyone else is paused */
    }
}
static void thaw_others(Frozen *f)
{
    for (int i = 0; i < f->n; i++) { ResumeThread(f->h[i]); CloseHandle(f->h[i]); }
    f->n = 0;
}
static int frozen_inside(const Frozen *f, const uint8_t *lo, const uint8_t *hi)   /* a paused thread's next instruction strictly inside (lo, hi) */
{
    for (int i = 0; i < f->n; i++) if (f->rip[i] > (uintptr_t)lo && f->rip[i] < (uintptr_t)hi) return 1;
    return 0;
}
#ifndef HOOKS_NO_FREEZE                                 /* the hook tests can build without it, for comparison */
#define HOOKS_FREEZE 1
#else
#define HOOKS_FREEZE 0
#endif
static int g_lastFrozen, g_lastMissed;                  /* the last patch_call's paused / not-paused thread counts (read under g_hookLock) */
/* rewrite the target of the CALL at `site` (E8 rel32) with the other threads paused */
static int patch_call(uint8_t *site, int32_t rel, DWORD *err, uint32_t *warn)
{
    for (int attempt = 0; attempt < 3; attempt++) {
        if (HOOKS_FREEZE) freeze_others(&g_fz);
        if (HOOKS_FREEZE && frozen_inside(&g_fz, site, site + 5)) { thaw_others(&g_fz); Sleep(1); continue; }
        int rc = write_code(site + 1, &rel, 4, err, warn);
        g_lastFrozen = g_fz.n; g_lastMissed = g_fz.missed;
        if (HOOKS_FREEZE) thaw_others(&g_fz);
        return rc;
    }
    *err = ERROR_BUSY;
    return CW_ERR_BUSY;
}
/* 0.9.31: write `len` bytes of the game's code at `at` (a code patch, or putting one back) with the other threads paused, as
   patch_call. A paused thread stands at an instruction boundary; one standing strictly inside the bytes (they cover more than
   one instruction) would run on into half of the new ones, so then they're let go and it tries again. */
static int patch_bytes(uint8_t *at, const uint8_t *bytes, uint32_t len, DWORD *err, uint32_t *warn)
{
    for (int attempt = 0; attempt < 3; attempt++) {
        if (HOOKS_FREEZE) freeze_others(&g_fz);
        if (HOOKS_FREEZE && frozen_inside(&g_fz, at, at + len)) { thaw_others(&g_fz); Sleep(1); continue; }
        int rc = write_code(at, bytes, len, err, warn);
        g_lastFrozen = g_fz.n; g_lastMissed = g_fz.missed;
        if (HOOKS_FREEZE) thaw_others(&g_fz);
        return rc;
    }
    *err = ERROR_BUSY;
    return CW_ERR_BUSY;
}
static void log_write_notes(const wchar_t *what, const wchar_t *owner, uint32_t warn, DWORD err, int missed)   /* after unlock: never while threads are paused */
{
    if (warn & HK_FLAG_PROTECT_KEPT) hlog(L"[Hooks] %ls for %ls: done, but the memory's protection couldn't be put back (Windows error %lu) - it stays writable.", what, owner, err);
    if (warn & HK_FLAG_FLUSH_FAILED) hlog(L"[Hooks] %ls for %ls: done, but Windows reported the instruction cache flush as failed (error %lu).", what, owner, err);
    if (missed) hlog(L"[Hooks] %ls for %ls: %d thread(s) couldn't be paused for the change (more than %d threads).", what, owner, missed, FREEZE_MAX);
}
static void log_write_error(const wchar_t *what, const wchar_t *owner, int cw, DWORD err)
{
    if (cw == CW_ERR_PROTECT) hlog(L"[Hooks] %ls for %ls failed: the memory couldn't be made writable (Windows error %lu); nothing was changed.", what, owner, err);
    else if (cw == CW_ERR_VERIFY) hlog(L"[Hooks] %ls for %ls failed: the bytes didn't read back as written; the original bytes were put back.", what, owner);
    else if (cw == CW_ERR_STUCK) hlog(L"[Hooks] %ls for %ls failed: the bytes didn't read back as written, and putting the original back didn't read back either - that code is in an unknown state.", what, owner);
    else if (cw == CW_ERR_BUSY) hlog(L"[Hooks] %ls for %ls failed: a game thread kept stopping inside that instruction; nothing was changed.", what, owner);
}

static HookRec *find_handle(uint32_t h)
{
    for (int i = 0; i < g_hookCap; i++) if (HREC(i).used && HREC(i).handle == h) return &HREC(i);
    return NULL;
}
static HookRec *find_addr(const uint8_t *addr)
{
    for (int i = 0; i < g_hookCap; i++) if (HREC(i).used && HREC(i).addr == addr) return &HREC(i);
    return NULL;
}
static HookRec *new_rec(void)                           /* g_hookLock held; never while threads are paused (it may allocate) */
{
    for (int i = 0; i < g_hookCap; i++) if (!HREC(i).used) { memset(&HREC(i), 0, sizeof HREC(i)); return &HREC(i); }
    if (g_hookCap >= HOOK_MAX) return NULL;
    HookRec *b = (HookRec *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(HookRec) * HOOK_BLOCK);   /* never freed: records don't move */
    if (!b) return NULL;
    g_hookBlock[g_hookCap / HOOK_BLOCK] = b; g_hookCap += HOOK_BLOCK;
    return &b[0];
}
/* 0.9.31: the first record whose bytes overlap [a, a + len) - a pointer slot is 8 bytes, a CALL 5, a code patch its own length.
   onlyPatches: code patches only (what pointer and CALL hooks must keep clear of; they have their own rules among themselves). */
static HookRec *overlapping(const uint8_t *a, size_t len, int onlyPatches)
{
    for (int i = 0; i < g_hookCap; i++) {
        HookRec *h = &HREC(i); if (!h->used || (onlyPatches && h->kind != KIND_PATCH)) continue;
        size_t n = h->kind == KIND_PTR ? 8 : h->kind == KIND_CALL ? 5 : h->plen;
        if (h->addr < a + len && a < h->addr + n) return h;
    }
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
    {   HookRec *pt = overlapping(slot, 8, 1);             /* 0.9.31: not over another mod's code patch */
        if (pt) { wchar_t who[64]; memcpy(who, pt->owner, sizeof who); unlock(); hlog(L"[Hooks] Refused pointer hook for %ls: %ls has a code patch there.", owner, who); return HK_ERR_CONFLICT; } }
    void *cur = *(void *volatile *)slot;
    /* hooks already on this slot: the top one is the one the slot points to */
    HookRec *top = NULL; int nOn = 0, allShare = 1;
    for (int i = 0; i < g_hookCap; i++)
        if (HREC(i).used && HREC(i).kind == KIND_PTR && HREC(i).addr == slot) {
            nOn++; if (!HREC(i).chain) allShare = 0;
            if (HREC(i).repl == (uint64_t)(uintptr_t)cur) top = &HREC(i);
            if (!_wcsicmp(HREC(i).owner, owner) && HREC(i).repl == (uint64_t)(uintptr_t)rq->replacement) {
                res->handle = HREC(i).handle; res->state = 1; res->flags = 2;
                if (rq->next && HREC(i).chain) *rq->next = (void *)(uintptr_t)HREC(i).orig;
                unlock(); return 0;
            }
        }
    if (nOn) {
        HookRec *bottom = NULL;
        for (int i = 0; i < g_hookCap; i++)
            if (HREC(i).used && HREC(i).kind == KIND_PTR && HREC(i).addr == slot && (!bottom || HREC(i).handle < bottom->handle)) bottom = &HREC(i);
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
    if (!r) { unlock(); hlog(L"[Hooks] Refused pointer hook for %ls: the hook table is full (%d hooks).", owner, HOOK_MAX); return HK_ERR_FULL; }
    void *prevNext = rq->next ? *rq->next : NULL;
    if (rq->next) *rq->next = cur;                     /* the game's function, or the mod below ours - set before the game can reach the hook */
    DWORD err = 0; uint32_t warn = 0;
    uint64_t nv = (uint64_t)(uintptr_t)rq->replacement;
    int cw = write_code(slot, &nv, 8, &err, &warn);
    if (cw != CW_OK) { if (rq->next) *rq->next = prevNext; unlock(); res->win32 = err; log_write_error(L"Pointer hook", owner, cw, err); return hk_error(cw); }
    r->used = 1; r->kind = KIND_PTR; r->handle = g_nextHandle++; owner_copy(r->owner, owner);
    r->addr = slot; r->orig = (uint64_t)(uintptr_t)cur; r->repl = nv;
    r->chain = rq->next != NULL; r->nextVar = rq->next;
    res->handle = r->handle; res->state = 1; res->win32 = err;
    if (nOn) res->flags |= HK_FLAG_SHARED;             /* shares the slot with other mods */
    res->flags |= warn;
    unlock();
    log_write_notes(L"Pointer hook", owner, warn, err, 0);
    if (nOn) hlog(L"[Hooks] Pointer hook for %ls goes in front of %d other mod(s) on the same slot.", owner, nOn);
    hlog(L"[Hooks] Installed pointer hook for owner:");
    hlog(L"%ls", owner);
    return 0;
}

/* Takes one hook out (g_hookLock held). The record is only dropped once the game's memory is back the way the hook found it
   (or, in a shared stack, the mod above has been pointed past it); on any failure the hook stays recorded and in place.
   *cw: the write's outcome (CW_...), *warn: HK_FLAG_ notes, *missed: threads that couldn't be paused. */
static int remove_locked(HookRec *r, DWORD *err, uint32_t *warn, int *cw, int *missed)
{
    *cw = CW_OK; *missed = 0;
    if (r->kind == KIND_PTR) {
        if (*(volatile uint64_t *)r->addr != r->repl) {
            /* not on top: if a sharing mod sits above, point it past us */
            HookRec *above = NULL;
            for (int i = 0; i < g_hookCap; i++)
                if (HREC(i).used && &HREC(i) != r && HREC(i).kind == KIND_PTR && HREC(i).addr == r->addr && HREC(i).orig == r->repl) above = &HREC(i);
            if (!above || !above->chain || !above->nextVar || !r->chain) return HK_ERR_CHANGED;   /* someone else changed it since */
            above->orig = r->orig;
            *(void *volatile *)above->nextVar = (void *)(uintptr_t)r->orig;
        } else if ((*cw = write_code(r->addr, &r->orig, 8, err, warn)) != CW_OK) return hk_error(*cw);
    } else if (r->kind == KIND_PATCH) {                 /* 0.9.31: the original bytes back, if ours are still there */
        if (memcmp(r->addr, r->pNew, r->plen)) return HK_ERR_CHANGED;
        *cw = patch_bytes(r->addr, r->pOrig, r->plen, err, warn);
        *missed = g_lastMissed;
        if (*cw != CW_OK) return hk_error(*cw);
    } else {
        if (r->addr[0] != 0xE8) return HK_ERR_CHANGED;
        uint8_t *curTarget = r->addr + 5 + *(volatile int32_t *)(r->addr + 1);
        if (curTarget != r->tramp) {
            /* 0.9.31: not on top of a shared call: point the mod above past us (its CALL is untouched - it still goes to the top's stub) */
            HookRec *above = NULL;
            for (int i = 0; i < g_hookCap; i++)
                if (HREC(i).used && &HREC(i) != r && HREC(i).kind == KIND_CALL && HREC(i).addr == r->addr && r->addr + 5 + (int32_t)HREC(i).orig == r->tramp) above = &HREC(i);
            if (!above || !above->chain || !above->nextVar || !r->chain) return HK_ERR_CHANGED;   /* someone else changed it since */
            above->orig = r->orig; above->next = r->next;
            *(void *volatile *)above->nextVar = (void *)(uintptr_t)r->next;
        } else {
            *cw = patch_call(r->addr, (int32_t)r->orig, err, warn);
            *missed = g_lastMissed;
            if (*cw != CW_OK) return hk_error(*cw);
        }
    }
    r->used = 0;                                        /* its stub stays: a thread may still be passing through it */
    return 0;
}

static int remove_hook(const wchar_t *owner, uint32_t handle)
{
    if (!owner) return HK_ERR_ARGS;
    lock();
    HookRec *r = find_handle(handle);
    if (!r || _wcsicmp(r->owner, owner)) { unlock(); return HK_ERR_NOTFOUND; }
    DWORD err = 0; uint32_t warn = 0; int cw = CW_OK, missed = 0;
    int rc = remove_locked(r, &err, &warn, &cw, &missed);
    unlock();
    if (cw != CW_OK) log_write_error(L"Removing a hook", owner, cw, err);
    log_write_notes(L"Removing a hook", owner, warn, err, missed);
    if (rc) hlog(L"[Hooks] Could not remove hook %u for %ls (code %d); it stays in place.", handle, owner, rc);
    return rc;
}

static int release_owner(const wchar_t *owner, ReleaseResult *res)
{
    if (!owner || !res || res->size < 0x10) return HK_ERR_ARGS;
    res->released = res->remaining = res->win32 = 0;
    unsigned char skip[HOOK_MAX] = { 0 };               /* 0.9.31: hooks that couldn't be taken out keep their handles (they were renumbered) */
    int cwFail = CW_OK, missed = 0; uint32_t warnAll = 0; DWORD errFail = 0;
    lock();
    for (;;) {             /* newest first */
        int li = -1;
        for (int i = 0; i < g_hookCap; i++)
            if (HREC(i).used && !skip[i] && !_wcsicmp(HREC(i).owner, owner) && (li < 0 || HREC(i).handle > HREC(li).handle)) li = i;
        if (li < 0) break;
        DWORD err = 0; uint32_t warn = 0; int cw = CW_OK, m = 0;
        if (remove_locked(&HREC(li), &err, &warn, &cw, &m) == 0) res->released++;
        else { res->remaining++; if (err) res->win32 = err; skip[li] = 1; if (cw != CW_OK) { cwFail = cw; errFail = err; } }
        warnAll |= warn; missed += m;
    }
    unlock();
    if (cwFail != CW_OK) log_write_error(L"Releasing hooks", owner, cwFail, errFail);
    log_write_notes(L"Releasing hooks", owner, warnAll, res->win32, missed);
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

/* ---- the jump stubs next to the game (CALL hooks) ----
 * A CALL reaches +-2 GB, mods usually live further away, so a CALL hook goes to a 16-byte stub near Exanima.exe that jumps on
 * to the mod (jmp qword [rip+0]; target). 0.9.31:
 *  - a stub is written completely (and checked) before any CALL is pointed at it;
 *  - stubs are never changed or freed - a thread that entered one just before its hook was removed can always finish going
 *    through it, and a removed hook's stub keeps jumping to its mod (mods are never unloaded);
 *  - a stub for the same target is shared, so removing and installing the same hook again doesn't use up stubs;
 *  - the pages are read-and-execute, made writable only while a new stub is written into them (they were writable all along);
 *  - up to STUB_PAGES pages (256 stubs each); one page was the limit before. */
#define STUB_PAGES 16
#define STUBS_PER_PAGE (0x1000 / 16)
static uint8_t *g_stubPage[STUB_PAGES];
static int g_stubPages, g_stubUsed;                     /* g_stubUsed: stubs written in the last page */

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
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READ);
        if (p) return p;
    }
    for (uintptr_t a = ((uintptr_t)g_exeBase + g_exeSize + gran) & ~(gran - 1); a < hi; a += gran) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((void *)a, &mbi, sizeof mbi)) continue;
        if (mbi.State != MEM_FREE) { a = ((uintptr_t)mbi.BaseAddress + mbi.RegionSize + gran - 1) & ~(gran - 1); a -= gran; continue; }
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READ);
        if (p) return p;
    }
    return NULL;
}

static uint64_t stub_target(const uint8_t *t) { uint64_t v; memcpy(&v, t + 6, 8); return v; }
/* The stub that jumps to `target`: an existing one, or a new one written (and checked) into a free slot. NULL if there's no
   room near the game or the write failed (*err, *cw). Not reachable by any CALL until the caller points one at it. */
static uint8_t *stub_get(uint64_t target, DWORD *err, uint32_t *warn, int *cw)
{
    *cw = CW_OK;
    for (int p = 0; p < g_stubPages; p++) {
        int n = p == g_stubPages - 1 ? g_stubUsed : STUBS_PER_PAGE;
        for (int k = 0; k < n; k++) if (stub_target(g_stubPage[p] + 16 * k) == target) return g_stubPage[p] + 16 * k;
    }
    if (!g_stubPages || g_stubUsed >= STUBS_PER_PAGE) {
        if (g_stubPages >= STUB_PAGES) { *err = ERROR_NOT_ENOUGH_MEMORY; return NULL; }
        uint8_t *pg = alloc_near_exe();
        if (!pg) { *err = GetLastError(); return NULL; }
        g_stubPage[g_stubPages++] = pg; g_stubUsed = 0;
    }
    uint8_t *t = g_stubPage[g_stubPages - 1] + 16 * g_stubUsed;
    uint8_t code[16] = { 0xFF, 0x25, 0, 0, 0, 0 };     /* jmp qword [rip+0] */
    memcpy(code + 6, &target, 8);
    code[14] = code[15] = 0xCC;
    if ((*cw = write_code(t, code, 16, err, warn)) != CW_OK) return NULL;
    g_stubUsed++;                                       /* only a stub that was written counts */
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
    {   HookRec *pt = overlapping(site, 5, 1);             /* 0.9.31: not over a code patch */
        if (pt) { wchar_t who[64]; memcpy(who, pt->owner, sizeof who); unlock(); hlog(L"[CameraHooks] Refused \"%ls\" for %ls: %ls has a code patch on that call.", s->name, owner, who); return HK_ERR_CONFLICT; } }
    HookRec *ex = find_addr(site);
    if (ex) {
        int same = !_wcsicmp(ex->owner, owner) && ex->repl == (uint64_t)(uintptr_t)target;
        if (same) { res->handle = ex->handle; res->state = 1; res->flags = 2; unlock(); return 0; }
        unlock();
        hlog(L"[CameraHooks] Refused \"%ls\" for %ls: %ls already manages it.", s->name, owner, ex->owner);
        return HK_ERR_CONFLICT;
    }
    if (!site_is_original(s)) { unlock(); hlog(L"[CameraHooks] Refused \"%ls\" for %ls: unexpected game code.", s->name, owner); return HK_ERR_MISMATCH; }
    HookRec *r = new_rec();
    if (!r) { unlock(); hlog(L"[CameraHooks] Refused \"%ls\" for %ls: the hook table is full (%d hooks).", s->name, owner, HOOK_MAX); return HK_ERR_FULL; }
    DWORD err = 0; uint32_t warn = 0; int cw = CW_OK;
    uint8_t *t = stub_get((uint64_t)(uintptr_t)target, &err, &warn, &cw);
    if (!t) { unlock(); res->win32 = err; if (cw != CW_OK) log_write_error(L"A camera hook's jump stub", owner, cw, err); else hlog(L"[CameraHooks] Refused \"%ls\" for %ls: no room for a jump stub near the game.", s->name, owner); return HK_ERR_TRAMPOLINE; }
    int64_t rel = (int64_t)(t - (site + 5));
    if (rel < INT32_MIN || rel > INT32_MAX) { unlock(); return HK_ERR_TRAMPOLINE; }
    int32_t orig = *(int32_t *)(site + 1), nrel = (int32_t)rel;
    cw = patch_call(site, nrel, &err, &warn);
    int missed = g_lastMissed;
    if (cw != CW_OK) { unlock(); res->win32 = err; log_write_error(L"A camera hook", owner, cw, err); return hk_error(cw); }
    r->used = 1; r->kind = KIND_CALL; r->handle = g_nextHandle++; owner_copy(r->owner, owner);
    r->addr = site; r->orig = (uint64_t)(uint32_t)orig; r->repl = (uint64_t)(uintptr_t)target; r->tramp = t;
    res->handle = r->handle; res->state = 1; res->win32 = err; res->flags |= warn;
    unlock();
    log_write_notes(L"A camera hook", owner, warn, err, missed);
    hlog(L"[CameraHooks] \"%ls\" now goes to %ls.", s->name, owner);
    return 0;
}

static int cam_commit(const wchar_t *owner)
{
    if (!owner) return HK_ERR_ARGS;
    lock();
    int calls = 0, nav = 0;
    for (int i = 0; i < g_hookCap; i++) {
        HookRec *r = &HREC(i);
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
    for (int i = 0; i < g_hookCap; i++)
        if (HREC(i).used && HREC(i).addr == site && (!t || HREC(i).handle > t->handle)) t = &HREC(i);
    return t;
}

static int call_install(const wchar_t *owner, uint8_t *site, void *expected, void *replacement, void **next, HookResult *res)
{
    if (res) result_clear(res);
    if (!owner || !owner[0] || !site || !expected || !replacement || !next || !res || res->size < 0x14) return HK_ERR_ARGS;
    if (!in_exe(site, 5) || !in_exe(expected, 1)) return HK_ERR_ARGS;
    lock();
    {   HookRec *pt = overlapping(site, 5, 1);             /* 0.9.31: not over a code patch */
        if (pt) { wchar_t who[64]; memcpy(who, pt->owner, sizeof who); unlock(); hlog(L"[Hooks] Refused call hook for %ls: %ls has a code patch on that call.", owner, who); return HK_ERR_CONFLICT; } }
    HookRec *top = top_at(site);
    void *callNext;
    if (top) {
        if (!_wcsicmp(top->owner, owner) && top->repl == (uint64_t)(uintptr_t)replacement) {
            res->handle = top->handle; res->state = 1; res->flags = 2; unlock(); return 0;
        }
        for (int i = 0; i < g_hookCap; i++)
            if (HREC(i).used && HREC(i).addr == site && !HREC(i).chain) {
                unlock(); hlog(L"[Hooks] Refused call hook for %ls: %ls manages that call and can't share it.", owner, HREC(i).owner);
                return HK_ERR_CONFLICT;
            }
        if (site[0] != 0xE8 || site + 5 + *(int32_t *)(site + 1) != top->tramp) {
            unlock(); hlog(L"[Hooks] Refused call hook for %ls: the call was changed outside Hearth.", owner); return HK_ERR_CHANGED;
        }
        /* the chain must start at the function this mod expects */
        HookRec *first = NULL;
        for (int i = 0; i < g_hookCap; i++)
            if (HREC(i).used && HREC(i).addr == site && (!first || HREC(i).handle < first->handle)) first = &HREC(i);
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
    HookRec *r = new_rec();
    if (!r) { unlock(); hlog(L"[Hooks] Refused call hook for %ls: the hook table is full (%d hooks).", owner, HOOK_MAX); return HK_ERR_FULL; }
    DWORD err = 0; uint32_t warn = 0; int cw = CW_OK;
    uint8_t *t = stub_get((uint64_t)(uintptr_t)replacement, &err, &warn, &cw);
    if (!t) { unlock(); res->win32 = err; if (cw != CW_OK) log_write_error(L"A call hook's jump stub", owner, cw, err); else hlog(L"[Hooks] Refused call hook for %ls: no room for a jump stub near the game.", owner); return HK_ERR_TRAMPOLINE; }
    int64_t rel = (int64_t)(t - (site + 5));
    if (rel < INT32_MIN || rel > INT32_MAX) { unlock(); return HK_ERR_TRAMPOLINE; }
    int32_t prev = *(int32_t *)(site + 1), nrel = (int32_t)rel;
    void *prevNext = *next;
    *next = callNext;              /* set before the game can reach the new hook */
    cw = patch_call(site, nrel, &err, &warn);
    int missed = g_lastMissed;
    if (cw != CW_OK) { *next = prevNext; unlock(); res->win32 = err; log_write_error(L"A call hook", owner, cw, err); return hk_error(cw); }
    r->used = 1; r->kind = KIND_CALL; r->chain = 1; r->handle = g_nextHandle++; owner_copy(r->owner, owner);
    r->addr = site; r->orig = (uint64_t)(uint32_t)prev; r->repl = (uint64_t)(uintptr_t)replacement; r->tramp = t;
    r->nextVar = next; r->next = (uint64_t)(uintptr_t)callNext;   /* 0.9.31: so it can be taken out from under another mod */
    res->handle = r->handle; res->state = 1; res->win32 = err; res->flags |= warn;
    if (top) res->flags |= HK_FLAG_SHARED;
    unlock();
    log_write_notes(L"A call hook", owner, warn, err, missed);
    hlog(L"[Hooks] Call at Exanima.exe+%llX now goes to %ls%ls.", (unsigned long long)(site - g_exeBase), owner, top ? L" (shared with another mod)" : L"");
    return 0;
}

typedef struct {
    uint32_t size, version;
    int (*Install)(const wchar_t *owner, uint8_t *site, void *expected, void *replacement, void **next, HookResult *res);
} CallHookApiV1;
static const CallHookApiV1 k_callApi = { sizeof(CallHookApiV1), 1, call_install };
const void *call_hook_api(void) { return &k_callApi; }

/* ---------------------------------------------------------------- code patches (0.9.31)
 * For a change that isn't a CALL's target or a pointer: a few bytes of the game's code - an immediate, a displacement, one
 * instruction swapped for another of the same length. Hearth checks the code at `at` is what the mod expects (expectLen bytes
 * against `expect`), refuses a patch that overlaps any other mod's hook or patch, writes `len` bytes (1..16) at at + offset
 * with the game's other threads paused (as for CALL hooks), and keeps the original bytes: Remove / ReleaseOwner put them back
 * (only if the patch's bytes are still there). Patches don't share: one mod per byte. The same patch asked for again by the
 * same mod returns its handle (flag 2). Before this, a mod that wanted such a change had to make it itself (VirtualProtect),
 * outside Hearth's checks and records. */
static int patch_install(const wchar_t *owner, uint8_t *at, const void *expect, uint32_t expectLen, uint32_t offset, const void *bytes, uint32_t len, HookResult *res)
{
    if (res) result_clear(res);
    if (!owner || !owner[0] || !at || !bytes || !len || len > PATCH_MAX_LEN || !res || res->size < 0x14 || (expectLen && !expect)) return HK_ERR_ARGS;
    uint8_t *p = at + offset;
    if ((expectLen && !in_exe(at, expectLen)) || !in_exe(p, len) || !readable(p, len) || (expectLen && !readable(expect, expectLen))) return HK_ERR_ARGS;
    lock();
    for (int i = 0; i < g_hookCap; i++) {
        HookRec *h = &HREC(i);
        if (h->used && h->kind == KIND_PATCH && h->addr == p && h->plen == len && !_wcsicmp(h->owner, owner) && !memcmp(h->pNew, bytes, len) && !memcmp(p, bytes, len)) {
            res->handle = h->handle; res->state = 1; res->flags = HK_FLAG_ALREADY; unlock(); return 0; }
    }
    HookRec *o = overlapping(p, len, 0);
    if (o) {
        wchar_t who[64]; memcpy(who, o->owner, sizeof who); unlock();
        hlog(L"[Hooks] Refused code patch for %ls at Exanima.exe+%llX: it overlaps a hook or patch of %ls.", owner, (unsigned long long)(p - g_exeBase), who);
        return HK_ERR_CONFLICT;
    }
    if (expectLen && memcmp(at, expect, expectLen)) {
        unlock(); hlog(L"[Hooks] Refused code patch for %ls at Exanima.exe+%llX: the game code isn't what was expected (game version?).", owner, (unsigned long long)(at - g_exeBase));
        return HK_ERR_MISMATCH;
    }
    HookRec *r = new_rec();
    if (!r) { unlock(); hlog(L"[Hooks] Refused code patch for %ls: the hook table is full (%d hooks).", owner, HOOK_MAX); return HK_ERR_FULL; }
    uint8_t orig[PATCH_MAX_LEN]; memcpy(orig, p, len);
    DWORD err = 0; uint32_t warn = 0;
    int cw = patch_bytes(p, (const uint8_t *)bytes, len, &err, &warn);
    int missed = g_lastMissed;
    if (cw != CW_OK) { unlock(); res->win32 = err; log_write_error(L"A code patch", owner, cw, err); return hk_error(cw); }
    r->used = 1; r->kind = KIND_PATCH; r->handle = g_nextHandle++; owner_copy(r->owner, owner);
    r->addr = p; r->plen = len; memcpy(r->pOrig, orig, len); memcpy(r->pNew, bytes, len);
    res->handle = r->handle; res->state = 1; res->win32 = err; res->flags |= warn;
    unlock();
    log_write_notes(L"A code patch", owner, warn, err, missed);
    hlog(L"[Hooks] Code patch for %ls: %u byte(s) at Exanima.exe+%llX.", owner, len, (unsigned long long)(p - g_exeBase));
    return 0;
}

typedef struct {
    uint32_t size, version;
    int (*Patch)(const wchar_t *owner, uint8_t *at, const void *expect, uint32_t expectLen, uint32_t offset, const void *bytes, uint32_t len, HookResult *res);
} PatchApiV1;
static const PatchApiV1 k_patchApi = { sizeof(PatchApiV1), 1, patch_install };
const void *patch_api(void) { return &k_patchApi; }