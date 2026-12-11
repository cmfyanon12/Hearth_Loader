/*
 * Hearth Loader - winmm.dll stand-in.
 * Copyright (c) 2026 ColtonDev. MIT License (see LICENSE).
 *
 * Exanima loads winmm.dll from its own folder before the system copy, so this
 * DLL is loaded into the game at start-up. It:
 *   1. passes every winmm function through to the real system winmm.dll;
 *   2. in Exanima.exe only, puts a short jump at the game's entry point, so that
 *      when Windows starts the game, HearthLoader\HearthCore.dll is loaded and
 *      mods are started on the main thread, outside the loader lock and before
 *      any game code runs. The entry point is then restored and the game starts.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <wchar.h>
#include "winmm_names.h"

void *g_winmm_fn[WINMM_COUNT];

static HMODULE g_sysWinmm;
static uint8_t *g_entry;
static uint8_t g_saved[12];
static wchar_t g_gameDir[MAX_PATH];

static void dbg(const wchar_t *s) { OutputDebugStringW(L"[Hearth winmm] "); OutputDebugStringW(s); OutputDebugStringW(L"\n"); }

/* Called for a winmm function the system DLL doesn't have. */
static UINT WINAPI missing_fn(void) { return 0; }

static void load_system_winmm(void)
{
    wchar_t path[MAX_PATH];
    UINT n = GetSystemDirectoryW(path, MAX_PATH - 12);
    if (!n || n >= MAX_PATH - 12) return;
    wcscat(path, L"\\winmm.dll");
    g_sysWinmm = LoadLibraryW(path);
    for (int i = 0; i < WINMM_COUNT; i++) {
        void *f = g_sysWinmm ? (void *)GetProcAddress(g_sysWinmm, k_winmm_names[i]) : NULL;
        g_winmm_fn[i] = f ? f : (void *)missing_fn;
    }
    if (!g_sysWinmm) dbg(L"could not load the system winmm.dll");
}

typedef int (*HearthStartFn)(const wchar_t *gameDir);
typedef DWORD (WINAPI *EntryFn)(void *);

/* Runs in place of the game's entry point. */
static DWORD WINAPI entry_gate(void *arg)
{
    /* 0.9.31: each step checked. Without the game's own entry code back, calling it would only land here again, over and
       over, until the game crashed - so then say so and stop. */
    DWORD old, tmp; int back = 0;
    if (VirtualProtect(g_entry, sizeof g_saved, PAGE_EXECUTE_READWRITE, &old)) {
        memcpy(g_entry, g_saved, sizeof g_saved);
        back = !memcmp(g_entry, g_saved, sizeof g_saved);
        if (!VirtualProtect(g_entry, sizeof g_saved, old, &tmp)) dbg(L"the game's entry code is back, but its memory protection couldn't be restored");
        if (!FlushInstructionCache(GetCurrentProcess(), g_entry, sizeof g_saved)) dbg(L"the instruction cache flush after restoring the entry code failed");
    }
    if (!back) {
        typedef int (WINAPI *MsgFn)(HWND, LPCWSTR, LPCWSTR, UINT);
        HMODULE u = LoadLibraryW(L"user32.dll");
        MsgFn msg = u ? (MsgFn)(void *)GetProcAddress(u, "MessageBoxW") : NULL;
        dbg(L"couldn't put the game's entry code back; stopping");
        if (msg) msg(NULL, L"Hearth Loader couldn't put the game's start-up code back, so the game can't start.\n\n"
                           L"Try again. To play without mods, remove winmm.dll from the Exanima folder.", L"Hearth Loader", MB_ICONERROR);
        ExitProcess(1);
    }
    wchar_t core[MAX_PATH];
    _snwprintf(core, MAX_PATH - 1, L"%ls\\HearthLoader\\HearthCore.dll", g_gameDir); core[MAX_PATH - 1] = 0;
    HMODULE h = LoadLibraryW(core);
    HearthStartFn start = h ? (HearthStartFn)(void *)GetProcAddress(h, "HearthStart") : NULL;
    if (start) start(g_gameDir);
    else dbg(L"HearthLoader\\HearthCore.dll not found; starting the game without mods");
    return ((EntryFn)(void *)g_entry)(arg);
}

static void install_gate(void)
{
    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    wchar_t *slash = wcsrchr(exe, L'\\');
    if (!slash || _wcsicmp(slash + 1, L"Exanima.exe") != 0) return;   /* other programs: pass-through only */
    *slash = 0;
    wcsncpy(g_gameDir, exe, MAX_PATH - 1);
    uint8_t *base = (uint8_t *)GetModuleHandleW(NULL);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + dos->e_lfanew);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return;
    g_entry = base + nt->OptionalHeader.AddressOfEntryPoint;
    DWORD old, tmp;
    if (!VirtualProtect(g_entry, sizeof g_saved, PAGE_EXECUTE_READWRITE, &old)) { dbg(L"the game's entry code couldn't be made writable; starting without mods"); return; }
    memcpy(g_saved, g_entry, sizeof g_saved);
    uint64_t target = (uint64_t)(uintptr_t)&entry_gate;
    uint8_t gate[sizeof g_saved];
    memcpy(gate, g_saved, sizeof gate);
    gate[0] = 0x48; gate[1] = 0xB8;                       /* mov rax, imm64 */
    memcpy(gate + 2, &target, 8);
    gate[10] = 0xFF; gate[11] = 0xE0;                     /* jmp rax */
    memcpy(g_entry, gate, sizeof gate);
    if (memcmp(g_entry, gate, sizeof gate)) {             /* 0.9.31: didn't take - put the original back, start without mods */
        memcpy(g_entry, g_saved, sizeof g_saved);
        dbg(L"the gate didn't read back as written; starting without mods");
    }
    if (!VirtualProtect(g_entry, sizeof g_saved, old, &tmp)) dbg(L"the entry code's memory protection couldn't be restored");
    if (!FlushInstructionCache(GetCurrentProcess(), g_entry, sizeof g_saved)) dbg(L"the instruction cache flush after writing the gate failed");
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        load_system_winmm();
        install_gate();
    }
    return TRUE;
}
