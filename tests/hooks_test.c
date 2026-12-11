/*
 * Hearth Loader - tests for the hook manager (src/hooks.c), outside the game.
 * Copyright (c) 2026 ColtonDev. MIT License (see LICENSE).
 *
 * Builds hooks.c straight in, with a fake "Exanima.exe": a block of real machine code (functions, CALL instructions - one
 * of them with its 4-byte target straddling a cache line - and pointer slots) that the hook manager patches while real
 * threads run through it. Windows' VirtualProtect / FlushInstructionCache can be made to fail, and a write can be made not
 * to take, to check each failure is reported and handled. Run with tests/run_hook_tests.sh.
 *
 *   hooks_test.exe            all the checks, then the stress test
 *   hooks_test.exe quick      a shorter stress test
 */
#include "../src/core.h"

/* ---- failure injection (must come before hooks.c) ---- */
static int g_rwxCalls, g_failRwxAt;          /* VirtualProtect calls asking for PAGE_EXECUTE_READWRITE; fail the n-th */
static int g_restoreCalls, g_failRestoreAt;  /* the other VirtualProtect calls (putting protection back); fail the n-th */
static int g_failFlush;                      /* FlushInstructionCache reports failure */
static int g_writes, g_corruptAt;            /* write_code writes; the n-th doesn't take */
static BOOL WINAPI test_VirtualProtect(LPVOID a, SIZE_T n, DWORD p, PDWORD old)
{
    if (p == PAGE_EXECUTE_READWRITE) { if (++g_rwxCalls == g_failRwxAt) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; } }
    else if (++g_restoreCalls == g_failRestoreAt) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    return VirtualProtect(a, n, p, old);
}
static BOOL WINAPI test_Flush(HANDLE h, LPCVOID a, SIZE_T n) { if (g_failFlush) { SetLastError(ERROR_GEN_FAILURE); return FALSE; } return FlushInstructionCache(h, a, n); }
#define VirtualProtect test_VirtualProtect
#define FlushInstructionCache test_Flush
#define CW_AFTER_WRITE(at, len) do { if (++g_writes == g_corruptAt) ((volatile uint8_t *)(at))[0] ^= 0x5A; } while (0)
static void inject_reset(void) { g_rwxCalls = g_failRwxAt = g_restoreCalls = g_failRestoreAt = g_failFlush = g_writes = g_corruptAt = 0; }

/* ---- what hooks.c needs from the rest of the loader ---- */
uint8_t *g_exeBase; size_t g_exeSize;
static wchar_t g_lastLog[512]; static volatile LONG g_logLines;
static int g_verbose;
void hlog(const wchar_t *fmt, ...)
{
    va_list ap; va_start(ap, fmt); _vsnwprintf(g_lastLog, 511, fmt, ap); va_end(ap); g_lastLog[511] = 0;
    InterlockedIncrement(&g_logLines);
    if (g_verbose) wprintf(L"    log: %ls\n", g_lastLog);
}
void hlog_raw(const wchar_t *msg) { hlog(L"%ls", msg); }
static uint32_t g_camRva[7], g_camTargetRva, g_navSlotRva, g_navTargetRva;
uint32_t addr_rva(const char *name)
{
    static const char *const sites[7] = { "site.Cam.CombatFacing", "site.Cam.MovementA", "site.Cam.MovementB", "site.Cam.WalkForce",
                                          "site.Cam.PhysicalForward", "site.Cam.HeadQueueRecursive", "site.Cam.HeadQueueTop" };
    for (int i = 0; i < 7; i++) if (!strcmp(name, sites[i])) return g_camRva[i];
    if (!strncmp(name, "fn.Cam.", 7)) return g_camTargetRva;
    if (!strcmp(name, "slot.TNavCameraControl.Update")) return g_navSlotRva;
    if (!strcmp(name, "fn.NavCamera.Update")) return g_navTargetRva;
    return 0;
}

#include "../src/hooks.c"

/* ---- the fake game ---- */
#define EXE_SIZE 0x10000
enum { F_ONE = 0x100, F_TWO = 0x120,                   /* mov eax, 1 / 2; ret */
       CALLER_X = 0x339, SITE_X = 0x33D,               /* SITE_X + 1 .. + 4 straddles the cache line at 0x340 */
       CALLER_A = 0x3FF, SITE_A = 0x403,               /* SITE_A + 1 is 4-byte aligned */
       CAM_BASE = 0x600,                               /* 7 camera CALL sites, 16 bytes apart, each calling F_ONE */
       SLOT_P = 0x8000, SLOT_NAV = 0x8008 };           /* pointer slots (read-only page), holding F_TWO / F_ONE */
typedef uint64_t (*Fn)(void);
static uint8_t *X(uint32_t rva) { return g_exeBase + rva; }
static void put_caller(uint8_t *at, uint32_t target)  /* sub rsp,28h; call target; add rsp,28h; ret */
{
    static const uint8_t pre[4] = { 0x48, 0x83, 0xEC, 0x28 }, post[5] = { 0x48, 0x83, 0xC4, 0x28, 0xC3 };
    memcpy(at, pre, 4); at[4] = 0xE8; int32_t rel = (int32_t)((g_exeBase + target) - (at + 9)); memcpy(at + 5, &rel, 4); memcpy(at + 9, post, 5);
}
static void fake_game(void)
{
    g_exeBase = VirtualAlloc(NULL, EXE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE); g_exeSize = EXE_SIZE;
    memset(g_exeBase, 0xCC, 0x8000);
    static const uint8_t one[8] = { 0xB8, 1, 0, 0, 0, 0xC3, 0xCC, 0xCC }, two[8] = { 0xB8, 2, 0, 0, 0, 0xC3, 0xCC, 0xCC };
    memcpy(X(F_ONE), one, 8); memcpy(X(F_TWO), two, 8);
    put_caller(X(CALLER_X), F_ONE); put_caller(X(CALLER_A), F_ONE);
    for (int i = 0; i < 7; i++) { put_caller(X(CAM_BASE + 16 * i), F_ONE); g_camRva[i] = CAM_BASE + 16 * i + 4; }
    g_camTargetRva = F_ONE; g_navSlotRva = SLOT_NAV; g_navTargetRva = F_ONE;
    *(uint64_t *)X(SLOT_P) = (uint64_t)(uintptr_t)X(F_TWO); *(uint64_t *)X(SLOT_NAV) = (uint64_t)(uintptr_t)X(F_ONE);
    DWORD old;
    VirtualProtect(g_exeBase, 0x8000, PAGE_EXECUTE_READ, &old);            /* like the game's code */
    VirtualProtect(g_exeBase + 0x8000, 0x8000, PAGE_READONLY, &old);       /* like its read-only data */
    FlushInstructionCache(GetCurrentProcess(), g_exeBase, EXE_SIZE);
}
static uint64_t call_x(void) { return ((Fn)(void *)X(CALLER_X))(); }
static uint64_t call_a(void) { return ((Fn)(void *)X(CALLER_A))(); }
static uint64_t call_p(void) { return ((Fn)*(void *volatile *)X(SLOT_P))(); }
static DWORD prot_of(void *p) { MEMORY_BASIC_INFORMATION m; return VirtualQuery(p, &m, sizeof m) ? m.Protect : 0; }

/* ---- the "mods" ---- */
static Fn next_a, next_b, next_c, next_pa, next_pb, next_ax, next_bx;
static uint64_t hook_a(void) { return 100 + next_a(); }
static uint64_t hook_b(void) { return 1000 + next_b(); }
static uint64_t hook_c(void) { return 10000 + next_c(); }
static uint64_t hook_pa(void) { return 100 + next_pa(); }
static uint64_t hook_pb(void) { return 1000 + next_pb(); }
static uint64_t hook_ax(void) { return 100 + next_ax(); }     /* for the stress test */
static uint64_t hook_bx(void) { return 1000 + next_bx(); }
static uint64_t hook_cam(void) { return 7; }
static Fn next_n;
static uint64_t hook_n(void) { return 5 + next_n(); }        /* never installed successfully: its stub is new */

/* ---- checks ---- */
static int g_pass, g_fail;
#define CHECK(cond, ...) do { if (cond) g_pass++; else { g_fail++; wprintf(L"  FAIL (line %d): ", __LINE__); wprintf(__VA_ARGS__); wprintf(L"\n"); } } while (0)
static HookResult R(void) { HookResult r; memset(&r, 0, sizeof r); r.size = sizeof r; return r; }
static int records(void) { int n = 0; for (int i = 0; i < g_hookCap; i++) n += HREC(i).used; return n; }
static int site_original(uint32_t site, uint32_t target) { uint8_t *p = X(site); return p[0] == 0xE8 && p + 5 + *(int32_t *)(p + 1) == X(target); }
static int stubs_total(void) { return g_stubPages ? (g_stubPages - 1) * STUBS_PER_PAGE + g_stubUsed : 0; }

static void test_call_basic(void)
{
    wprintf(L"CALL hooks: install, repeat, remove\n");
    HookResult r = R();
    CHECK(call_x() == 1, L"game call before: %llu", call_x());
    CHECK(call_install(L"ModA", X(SITE_X), X(F_ONE), (void *)hook_a, (void **)&next_a, &r) == 0 && r.handle && r.state == 1, L"install");
    CHECK(call_x() == 101, L"through hook A: %llu", call_x());
    uint32_t h = r.handle; HookResult r2 = R();
    CHECK(call_install(L"ModA", X(SITE_X), X(F_ONE), (void *)hook_a, (void **)&next_a, &r2) == 0 && r2.handle == h && (r2.flags & HK_FLAG_ALREADY), L"repeat gives the same hook");
    CHECK(records() == 1, L"one record: %d", records());
    CHECK(prot_of(g_stubPage[0]) == PAGE_EXECUTE_READ, L"stub page is read+execute: %lx", prot_of(g_stubPage[0]));
    CHECK(prot_of(X(SITE_X)) == PAGE_EXECUTE_READ, L"game code protection put back: %lx", prot_of(X(SITE_X)));
    CHECK(remove_hook(L"ModB", h) == HK_ERR_NOTFOUND, L"another mod can't remove it");
    CHECK(remove_hook(L"ModA", h) == 0 && call_x() == 1 && site_original(SITE_X, F_ONE) && records() == 0, L"removed and put back");
    CHECK(remove_hook(L"ModA", h) == HK_ERR_NOTFOUND, L"removing twice");
    HookResult r3 = R();
    CHECK(call_install(L"ModA", X(SITE_X), X(F_TWO), (void *)hook_a, (void **)&next_a, &r3) == HK_ERR_MISMATCH && call_x() == 1, L"wrong expected target refused");
}

static void test_call_chain(void)
{
    wprintf(L"CALL hooks: shared call, removal from the top, the middle and the bottom\n");
    HookResult ra = R(), rb = R(), rc = R();
    call_install(L"ModA", X(SITE_A), X(F_ONE), (void *)hook_a, (void **)&next_a, &ra);
    CHECK(call_install(L"ModB", X(SITE_A), X(F_ONE), (void *)hook_b, (void **)&next_b, &rb) == 0 && (rb.flags & HK_FLAG_SHARED), L"B shares the call");
    CHECK(call_install(L"ModC", X(SITE_A), X(F_ONE), (void *)hook_c, (void **)&next_c, &rc) == 0, L"C shares the call");
    CHECK(call_a() == 11101, L"C -> B -> A -> game: %llu", call_a());
    CHECK(remove_hook(L"ModB", rb.handle) == 0 && call_a() == 10101, L"B out of the middle: %llu", call_a());
    CHECK(remove_hook(L"ModC", rc.handle) == 0 && call_a() == 101, L"C off the top: %llu", call_a());
    rb = R(); call_install(L"ModB", X(SITE_A), X(F_ONE), (void *)hook_b, (void **)&next_b, &rb);
    CHECK(call_a() == 1101, L"B back on top: %llu", call_a());
    CHECK(remove_hook(L"ModA", ra.handle) == 0 && call_a() == 1001, L"A out from under B: %llu", call_a());
    HookResult rd = R();
    CHECK(call_install(L"ModA", X(SITE_A), X(F_ONE), (void *)hook_a, (void **)&next_a, &rd) == 0 && call_a() == 101 + 1000, L"A on top of B again: %llu", call_a());
    CHECK(remove_hook(L"ModB", rb.handle) == 0 && remove_hook(L"ModA", rd.handle) == 0, L"both out");
    CHECK(call_a() == 1 && site_original(SITE_A, F_ONE) && records() == 0, L"call put back, no records left");
}

static void test_pointer(void)
{
    wprintf(L"Pointer hooks: install, share, remove from the middle, refusals\n");
    PtrHookRequest q; memset(&q, 0, sizeof q); q.size = sizeof q; q.version = 1;
    q.slot = (void **)X(SLOT_P); q.expected = X(F_TWO); q.replacement = (void *)hook_pa; q.next = (void **)&next_pa;
    q.sigLen = 6; memcpy(q.sig, X(F_TWO), 6);
    HookResult ra = R(), rb = R(), rx = R();
    CHECK(install_pointer(L"ModA", &q, &ra) == 0 && call_p() == 102, L"A: %llu", call_p());
    CHECK(prot_of(X(SLOT_P)) == PAGE_READONLY, L"slot protection put back: %lx", prot_of(X(SLOT_P)));
    PtrHookRequest q2 = q; q2.replacement = (void *)hook_pb; q2.next = (void **)&next_pb;
    CHECK(install_pointer(L"ModB", &q2, &rb) == 0 && (rb.flags & HK_FLAG_SHARED) && call_p() == 1102, L"B shares: %llu", call_p());
    PtrHookRequest q3 = q; q3.replacement = (void *)hook_c; q3.next = NULL;
    CHECK(install_pointer(L"ModC", &q3, &rx) == HK_ERR_CONFLICT, L"a mod that doesn't share is refused");
    CHECK(remove_hook(L"ModA", ra.handle) == 0 && call_p() == 1002, L"A out from under B: %llu", call_p());
    CHECK(remove_hook(L"ModB", rb.handle) == 0 && call_p() == 2 && records() == 0, L"B out: %llu", call_p());
    PtrHookRequest q4 = q; q4.expected = X(F_ONE); rx = R();
    CHECK(install_pointer(L"ModA", &q4, &rx) == HK_ERR_MISMATCH, L"wrong expected pointer");
    PtrHookRequest q5 = q; q5.sig[0] ^= 1; rx = R();
    CHECK(install_pointer(L"ModA", &q5, &rx) == HK_ERR_MISMATCH && call_p() == 2, L"wrong code signature");
}

static void test_release_owner(void)
{
    wprintf(L"Release all: newest first, and hooks that can't be put back keep their handles\n");
    HookResult r1 = R(), r2 = R();
    call_install(L"ModA", X(SITE_X), X(F_ONE), (void *)hook_a, (void **)&next_a, &r1);
    call_install(L"ModA", X(SITE_A), X(F_ONE), (void *)hook_ax, (void **)&next_ax, &r2);
    /* someone patches SITE_X behind Hearth's back: that hook can't be taken out */
    int32_t saved = *(int32_t *)X(SITE_X + 1), other = (int32_t)(X(F_TWO) - X(SITE_X + 5));
    DWORD old; VirtualProtect(X(SITE_X), 8, PAGE_EXECUTE_READWRITE, &old); memcpy(X(SITE_X + 1), &other, 4); VirtualProtect(X(SITE_X), 8, old, &old);
    ReleaseResult rr; memset(&rr, 0, sizeof rr); rr.size = sizeof rr;
    CHECK(release_owner(L"ModA", &rr) == HK_ERR_CHANGED && rr.released == 1 && rr.remaining == 1, L"released %u, remaining %u", rr.released, rr.remaining);
    HookResult q = R();
    CHECK(query_hook(L"ModA", r1.handle, &q) == 0 && q.handle == r1.handle, L"the one left keeps its handle (it used to be renumbered)");
    CHECK(call_a() == 1 && site_original(SITE_A, F_ONE), L"the other is out");
    VirtualProtect(X(SITE_X), 8, PAGE_EXECUTE_READWRITE, &old); memcpy(X(SITE_X + 1), &saved, 4); VirtualProtect(X(SITE_X), 8, old, &old);
    CHECK(remove_hook(L"ModA", r1.handle) == 0 && call_x() == 1 && records() == 0, L"once the code is back, it comes out by its old handle");
}

static void test_failures(void)
{
    wprintf(L"Failures: protection change, write that doesn't take, protection not put back, cache flush\n");
    HookResult r = R();
    /* the stub for hook_b already exists (test_call_chain), so the only writes below are the CALL itself */
    inject_reset(); g_failRwxAt = 1; Fn keep = next_b;
    CHECK(call_install(L"ModB", X(SITE_X), X(F_ONE), (void *)hook_b, (void **)&next_b, &r) == HK_ERR_PROTECT, L"protection change fails -> HK_ERR_PROTECT");
    CHECK(site_original(SITE_X, F_ONE) && records() == 0 && next_b == keep && call_x() == 1, L"... nothing changed, *next given back");
    inject_reset(); g_corruptAt = 1; r = R();
    CHECK(call_install(L"ModB", X(SITE_X), X(F_ONE), (void *)hook_b, (void **)&next_b, &r) == HK_ERR_VERIFY, L"write doesn't take -> HK_ERR_VERIFY");
    CHECK(site_original(SITE_X, F_ONE) && records() == 0 && call_x() == 1 && prot_of(X(SITE_X)) == PAGE_EXECUTE_READ, L"... original bytes back, protection back");
    inject_reset(); g_failRestoreAt = 1; r = R();
    CHECK(call_install(L"ModB", X(SITE_X), X(F_ONE), (void *)hook_b, (void **)&next_b, &r) == 0 && (r.flags & HK_FLAG_PROTECT_KEPT) && call_x() == 1001, L"protection not put back -> installed, flag 8");
    CHECK(prot_of(X(SITE_X)) == PAGE_EXECUTE_READWRITE, L"... and the page really is left writable: %lx", prot_of(X(SITE_X)));
    { DWORD old; VirtualProtect(X(SITE_X), 8, PAGE_EXECUTE_READ, &old); }
    inject_reset(); g_corruptAt = 1;
    CHECK(remove_hook(L"ModB", r.handle) == HK_ERR_VERIFY && call_x() == 1001 && records() == 1, L"removal's write doesn't take -> still installed, still works");
    inject_reset(); g_failFlush = 1;
    CHECK(remove_hook(L"ModB", r.handle) == 0 && call_x() == 1 && records() == 0, L"flush reported failed on removal -> still removed");
    inject_reset(); g_failFlush = 1; r = R();
    CHECK(call_install(L"ModB", X(SITE_X), X(F_ONE), (void *)hook_b, (void **)&next_b, &r) == 0 && (r.flags & HK_FLAG_FLUSH_FAILED), L"flush reported failed -> installed, flag 16");
    inject_reset();
    remove_hook(L"ModB", r.handle);
    /* a new stub whose write fails isn't kept */
    int before = stubs_total(); inject_reset(); g_corruptAt = 1; r = R();
    CHECK(call_install(L"ModN", X(SITE_X), X(F_ONE), (void *)hook_n, (void **)&next_n, &r) == HK_ERR_TRAMPOLINE && stubs_total() == before && site_original(SITE_X, F_ONE), L"failed stub write -> HK_ERR_TRAMPOLINE, no stub used");
    inject_reset(); r = R();
    CHECK(call_install(L"ModN", X(SITE_X), X(F_ONE), (void *)hook_n, (void **)&next_n, &r) == 0 && call_x() == 6 && stubs_total() == before + 1, L"... and the next try writes it fine");
    remove_hook(L"ModN", r.handle);
    /* pointer hook: protection change fails */
    PtrHookRequest q; memset(&q, 0, sizeof q); q.size = sizeof q; q.version = 1;
    q.slot = (void **)X(SLOT_P); q.expected = X(F_TWO); q.replacement = (void *)hook_pa; q.next = (void **)&next_pa;
    inject_reset(); keep = next_pa; g_failRwxAt = 1; r = R();
    int rcp = install_pointer(L"ModA", &q, &r);
    CHECK(rcp == HK_ERR_PROTECT && call_p() == 2 && next_pa == keep && records() == 0, L"pointer: protection change fails -> nothing changed (rc %d, call %llu, next kept %d, records %d)",
          rcp, call_p(), next_pa == keep, records());
    inject_reset();
}

static void test_stub_reuse(void)
{
    wprintf(L"Stubs: shared for the same target, so install/remove cycles don't use them up\n");
    int before = stubs_total();
    LARGE_INTEGER f, t0, t1; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0);
    for (int i = 0; i < 300; i++) { HookResult r = R(); call_install(L"ModA", X(SITE_A), X(F_ONE), (void *)hook_a, (void **)&next_a, &r); remove_hook(L"ModA", r.handle); }
    QueryPerformanceCounter(&t1);
    wprintf(L"  one CALL patch (install or remove, threads paused) takes about %.2f ms here\n", (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)f.QuadPart / 600.0);
    CHECK(stubs_total() == before, L"300 cycles, stubs %d -> %d", before, stubs_total());
    CHECK(call_a() == 1 && records() == 0, L"left clean");
}

static void test_camera(void)
{
    wprintf(L"Camera hooks: all-or-nothing set, another mod refused, release all\n");
    CHECK(cam_begin(L"Cam1") == 0, L"begin");
    PtrHookRequest q; memset(&q, 0, sizeof q); q.size = sizeof q; q.version = 1;
    q.slot = (void **)X(SLOT_NAV); q.expected = X(F_ONE); q.replacement = (void *)hook_cam;
    HookResult r = R();
    CHECK(install_pointer(L"Cam1", &q, &r) == 0, L"nav slot");
    int ok = 1; for (int i = 0; i < 7; i++) { r = R(); ok &= cam_install(L"Cam1", X(g_camRva[i]), (void *)hook_cam, &r) == 0; }
    CHECK(ok && cam_commit(L"Cam1") == 0, L"7 calls + commit");
    CHECK(((Fn)(void *)X(CAM_BASE))() == 7, L"a camera call goes to the mod");
    r = R();
    CHECK(cam_install(L"Cam2", X(g_camRva[0]), (void *)hook_a, &r) == HK_ERR_CONFLICT && cam_begin(L"Cam2") == HK_ERR_GAME, L"another camera mod refused");
    r = R();
    CHECK(call_install(L"ModA", X(g_camRva[0]), X(F_ONE), (void *)hook_a, (void **)&next_a, &r) == HK_ERR_CONFLICT, L"a call hook can't share a camera call");
    ReleaseResult rr; memset(&rr, 0, sizeof rr); rr.size = sizeof rr;
    CHECK(release_owner(L"Cam1", &rr) == 0 && rr.released == 8 && records() == 0 && ((Fn)(void *)X(CAM_BASE))() == 1, L"released %u", rr.released);
}

/* ---- stress: threads run the patched calls while hooks go in and out ---- */
static volatile LONG g_stop, g_bad, g_stale; static volatile LONG64 g_runs;
/* A result is: 1 (game only), 101 (A), 1001 (B), 1101 (one over the other) - or, rarely, "stale": a thread that was already
   inside a hook while the stack was rearranged followed the old link once, so a hook ran twice for that call (still made only
   of the hooks' +100 / +1000 and the game's 1). Anything else would be real corruption (a torn CALL lands somewhere random -
   usually a crash, which ends the test). */
static void classify(uint64_t v)
{
    if (v == 1 || v == 101 || v == 1001 || v == 1101) return;
    uint64_t r = v - 1;
    if (v >= 1 && v < 100000 && r % 100 == 0) { InterlockedIncrement(&g_stale); return; }
    InterlockedIncrement(&g_bad);
}
static DWORD WINAPI runner(LPVOID p)
{
    (void)p; LONG64 n = 0;
    while (!g_stop) { classify(call_x()); classify(call_a()); n++; }
    InterlockedAdd64(&g_runs, n);
    return 0;
}
static DWORD WINAPI patcher(LPVOID p)    /* one "mod" installing and removing its hooks on both calls, over and over */
{
    int mod = (int)(intptr_t)p;
    const wchar_t *owner = mod ? L"StressB" : L"StressA";
    void *fn = mod ? (void *)hook_bx : (void *)hook_ax; void **nx = mod ? (void **)&next_bx : (void **)&next_ax;
    void *fn2 = mod ? (void *)hook_b : (void *)hook_a; void **nx2 = mod ? (void **)&next_b : (void **)&next_a;
    while (!g_stop) {
        HookResult r1 = R(), r2 = R();
        int e1 = call_install(owner, X(SITE_X), X(F_ONE), fn, nx, &r1);
        int e2 = call_install(owner, X(SITE_A), X(F_ONE), fn2, nx2, &r2);
        if (!e1) remove_hook(owner, r1.handle);
        if (!e2) remove_hook(owner, r2.handle);
    }
    return 0;
}
static void stress(int seconds)
{
    wprintf(L"Stress (%d s, freezing %ls): 6 threads run both calls (one straddles a cache line), 2 \"mods\" install and remove hooks on them\n", seconds, HOOKS_FREEZE ? L"on" : L"OFF");
    g_stop = 0; g_bad = 0; g_stale = 0; g_runs = 0;
    HANDLE run[6], pat[2];
    for (int i = 0; i < 6; i++) run[i] = CreateThread(NULL, 0, runner, NULL, 0, NULL);
    LARGE_INTEGER f, t0, t1; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0);
    LONG logs0 = g_logLines;
    for (int i = 0; i < 2; i++) pat[i] = CreateThread(NULL, 0, patcher, (LPVOID)(intptr_t)i, 0, NULL);
    Sleep((DWORD)seconds * 1000);
    g_stop = 1;
    WaitForMultipleObjects(2, pat, TRUE, INFINITE); WaitForMultipleObjects(6, run, TRUE, INFINITE);
    QueryPerformanceCounter(&t1);
    for (int i = 0; i < 6; i++) CloseHandle(run[i]);
    for (int i = 0; i < 2; i++) CloseHandle(pat[i]);
    LONG logs = g_logLines - logs0;      /* every install / remove logs one line */
    double secs = (double)(t1.QuadPart - t0.QuadPart) / (double)f.QuadPart;
    wprintf(L"  %lld rounds of both calls, about %ld hook changes (%.0f per second); %ld stale-link results, %ld wrong results\n",
            (long long)g_runs, (long)logs, logs / secs, (long)g_stale, (long)g_bad);
    CHECK(g_bad == 0, L"%ld wrong results while hooks changed", (long)g_bad);
    CHECK(records() == 0 && site_original(SITE_X, F_ONE) && site_original(SITE_A, F_ONE) && call_x() == 1 && call_a() == 1, L"everything put back afterwards (records %d)", records());
}

static void test_patch(void)
{
    wprintf(L"Code patches (0.9.31): check, write, refuse overlaps, put back\n");
    static const uint8_t movOne[5] = { 0xB8, 1, 0, 0, 0 }, wrong[5] = { 0xB8, 9, 0, 0, 0 }; uint32_t three = 3, four = 4;
    int n0 = records(); HookResult r = R(), r2 = R(), r3 = R(), r4 = R(), r5 = R();
    CHECK(patch_install(L"ModP", X(F_ONE), wrong, 5, 1, &three, 4, &r) == HK_ERR_MISMATCH && call_x() == 1, L"code that isn't what's expected: refused");
    CHECK(patch_install(L"ModP", X(F_ONE), movOne, 5, 1, &three, 4, &r) == 0 && r.handle && call_x() == 3, L"F_ONE returns 3: %llu", call_x());
    CHECK(prot_of(X(F_ONE)) == PAGE_EXECUTE_READ, L"protection put back: %lx", prot_of(X(F_ONE)));
    CHECK(patch_install(L"ModP", X(F_ONE), X(F_ONE), 5, 1, &three, 4, &r2) == 0 && r2.handle == r.handle && (r2.flags & HK_FLAG_ALREADY), L"the same patch again: the same handle");
    CHECK(patch_install(L"ModQ", X(F_ONE), X(F_ONE), 5, 2, &four, 1, &r3) == HK_ERR_CONFLICT && call_x() == 3, L"another mod's patch over it: refused");
    uint8_t *siteA = X(SITE_A); int32_t rel; memcpy(&rel, siteA + 1, 4);
    CHECK(patch_install(L"ModQ", siteA, siteA, 5, 1, &rel, 4, &r4) == 0, L"a patch on a call's target bytes (the same bytes back)");
    CHECK(call_install(L"ModA", X(SITE_A), X(F_ONE), (void *)hook_a, (void **)&next_a, &r5) == HK_ERR_CONFLICT && call_a() == 3, L"a CALL hook over that patch: refused");
    CHECK(remove_hook(L"ModQ", r4.handle) == 0, L"that patch out");
    CHECK(call_install(L"ModA", X(SITE_A), X(F_ONE), (void *)hook_a, (void **)&next_a, &r5) == 0 && call_a() == 103, L"now the CALL hook goes in: %llu", call_a());
    HookResult r6 = R();
    CHECK(patch_install(L"ModQ", siteA, siteA, 5, 1, &rel, 4, &r6) == HK_ERR_CONFLICT, L"a patch over a CALL hook: refused");
    remove_hook(L"ModA", r5.handle);
    inject_reset(); g_failRwxAt = 1; HookResult r7 = R();
    CHECK(patch_install(L"ModQ", X(F_TWO), X(F_TWO), 5, 1, &four, 4, &r7) == HK_ERR_PROTECT && ((Fn)(void *)X(F_TWO))() == 2, L"protection failure: nothing written");
    inject_reset();
    CHECK(remove_hook(L"ModQ", r.handle) == HK_ERR_NOTFOUND, L"another mod can't take it out");
    CHECK(remove_hook(L"ModP", r.handle) == 0 && call_x() == 1 && !memcmp(X(F_ONE), movOne, 5), L"taken out: the original bytes back");
    HookResult r8 = R(), r9 = R(); ReleaseResult rr; memset(&rr, 0, sizeof rr); rr.size = sizeof rr;
    patch_install(L"ModP", X(F_ONE), movOne, 5, 1, &three, 4, &r8); patch_install(L"ModP", X(F_TWO), X(F_TWO), 5, 1, &four, 4, &r9);
    CHECK(call_x() == 3 && ((Fn)(void *)X(F_TWO))() == 4, L"two patches in");
    CHECK(release_owner(L"ModP", &rr) == 0 && rr.released == 2 && call_x() == 1 && ((Fn)(void *)X(F_TWO))() == 2 && records() == n0, L"release all: both put back");
}

static void test_grow(void){
    wprintf(L"The hook table grows past 128 records (0.9.31)\n");
    static void *nx[300]; int ok = 1, n0 = records();
    for (int round = 0; round < 2; round++) {
        int cap0 = g_hookCap;
        for (int i = 0; i < 300 && ok; i++) {
            wchar_t ow[16]; _snwprintf(ow, 15, L"Grow%03d", i); ow[15] = 0;
            PtrHookRequest q; memset(&q, 0, sizeof q); q.size = sizeof q; q.version = 1; q.slot = (void **)X(SLOT_P); q.expected = X(F_TWO);
            q.replacement = (void *)(uintptr_t)(0x7FF000000000ull + 16u * (unsigned)i); q.next = &nx[i];   /* never called: only kept track of */
            HookResult r = R(); if (install_pointer(ow, &q, &r) != 0 || !r.handle) ok = 0;
        }
        CHECK(ok && records() == n0 + 300, L"round %d: 300 sharing hooks on one slot (%d records)", round + 1, records());
        CHECK(g_hookCap >= 300 + n0 && (round == 0 || g_hookCap == cap0), L"round %d: room for %d records (was %d)", round + 1, g_hookCap, cap0);
        CHECK(*(void **)X(SLOT_P) == (void *)(uintptr_t)(0x7FF000000000ull + 16u * 299u) && nx[0] == X(F_TWO) && nx[299] == (void *)(uintptr_t)(0x7FF000000000ull + 16u * 298u),
              L"round %d: the newest on top, each pointing at the one below", round + 1);
        HookResult rm = R(); wchar_t mid[16]; _snwprintf(mid, 15, L"Grow%03d", 200); mid[15] = 0;
        ReleaseResult rr; memset(&rr, 0, sizeof rr); rr.size = sizeof rr;
        CHECK(release_owner(mid, &rr) == 0 && rr.released == 1 && nx[201] == (void *)(uintptr_t)(0x7FF000000000ull + 16u * 199u), L"round %d: one out of the middle (in the second block)", round + 1);
        for (int i = 299; i >= 0; i--) { if (i == 200) continue; wchar_t ow[16]; _snwprintf(ow, 15, L"Grow%03d", i); ow[15] = 0;
            memset(&rr, 0, sizeof rr); rr.size = sizeof rr; if (release_owner(ow, &rr) != 0 || rr.released != 1) ok = 0; }
        (void)rm;
        CHECK(ok && records() == n0 && call_p() == 2, L"round %d: all out, the game's pointer back (%d records, call %llu)", round + 1, records(), call_p());
    }
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    int quick = argc > 1 && !strcmp(argv[1], "quick");
    g_verbose = argc > 1 && !strcmp(argv[1], "verbose");
    fake_game();
    wprintf(L"Hearth hook manager tests (freezing threads for CALL patches: %ls)\n", HOOKS_FREEZE ? L"on" : L"OFF");
    wprintf(L"  fake game at %p; the straddling call's target bytes start at offset %u in their cache line\n", (void *)g_exeBase, (unsigned)(((uintptr_t)X(SITE_X + 1)) & 63));
    test_call_basic();
    test_call_chain();
    test_pointer();
    test_release_owner();
    test_failures();
    test_stub_reuse();
    test_camera();
    test_patch();
    test_grow();
    stress(quick ? 3 : 15);
    wprintf(L"\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
