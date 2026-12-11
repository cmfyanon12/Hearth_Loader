# Hearth Loader's hook manager: guarantees and limits

This is the engineering reference for `src/hooks.c` (Hearth Loader 0.9.31). It describes what the code does today, so mod
developers can rely on guarantees instead of assumptions. If the code and this page ever disagree, the code wins and this
page is out of date.

## What a hook is here

Mods never patch the game themselves. They ask Hearth, which checks the game code first, refuses clashes, keeps a record of
every change, and can put everything back. There are three services:

| Service | What it changes | How |
|---|---|---|
| Pointer hooks (`HearthGetHooksApi`) | a function pointer the game keeps (for example a class-table slot) | one aligned 8-byte store |
| CALL hooks (`HearthGetCallHookApi`) | the target of one `CALL rel32` (E8) instruction | the 4-byte target is rewritten so the CALL goes to a jump stub next to the game, which jumps to the mod |
| Camera hooks (`HearthGetCameraHookHost`) | a fixed set of 7 camera CALLs plus the navigation slot | as above, all-or-nothing, one owner |
| Code patches (`HearthGetPatchApi`, 0.9.31) | up to 16 bytes of the game's code (an immediate, a displacement, one instruction for another of the same length) | checked against the bytes the mod expects, written with the game's other threads paused |

Every change is made while holding one lock (`g_hookLock`), so hook operations from different threads never interleave.

## Ownership and conflicts

- **Every hook has an owner** (the mod id passed in) and a handle. Only the owner can remove it by handle (`Remove`); another
  mod gets `HK_ERR_NOTFOUND` (-7).
- **Installing the same hook twice** (same owner, same place, same replacement) returns the existing handle with flag 2
  (`already installed`); nothing changes.
- **Sharing a place.**
  - **Pointer hooks** share a slot only if every mod on it passed a `next` variable.
  - **CALL hooks** installed through `HearthGetCallHookApi` always share.
  - A new hook goes on top. Hearth fills its `*next` with what it must call on: the mod below, or the game's function. Flag 4
    (`shared`) is set when other mods were already there.
- **Refused:**
  - a slot or call held by a mod that doesn't share (`HK_ERR_CONFLICT`, -4);
  - code that isn't what the mod expects (`HK_ERR_MISMATCH`, -3);
  - a call changed behind Hearth's back (`HK_ERR_CHANGED`, -5).
- **Camera hooks** belong to one mod at a time: `Begin` refuses if another mod holds any of them.
- **Code patches** (0.9.31) don't share: one mod per byte. A patch that overlaps any other hook or patch is refused, and so is a
  pointer or CALL hook over a code patch (`HK_ERR_CONFLICT`). The same patch asked for again by the same mod returns its handle
  (flag 2).

## Removal

- **`Remove(owner, handle)`** takes out one hook. **`ReleaseOwner(owner)`** takes out all of a mod's hooks, newest first, and
  reports how many came out and how many couldn't.
- **The record is only dropped once the game's memory is back** the way that hook found it. On any failure the hook stays
  recorded and in place, and keeps working.
- **A code patch comes out** by putting the original bytes back, with the other threads paused as when it went in, and only if
  the patch's own bytes are still there (`HK_ERR_CHANGED` otherwise).
- **Any order works in a shared stack**, for pointer hooks and (from 0.9.31) CALL hooks. Removing a hook from under another
  mod points that mod's `*next` past it; the game's code isn't touched. Removing the top hook puts the previous target back.
- **A hook that can't be removed keeps its handle** (0.9.31; before, `ReleaseOwner` gave such hooks new handles the mod
  didn't know). It can be removed later by that handle.
- **Mods are never unloaded.** Hearth doesn't call `FreeLibrary` on them, so a mod's hook function stays valid for the whole
  session, even after its hook is removed.
- **Hearth doesn't undo hooks when the game exits.** Rewriting code while the process is being torn down is riskier than
  leaving it. The game's files are never changed, so nothing persists.

## Jump stubs (CALL hooks) and their lifetime

A CALL can only reach about +-2 GB, and mods usually load further away, so each CALL hook goes to a 16-byte stub placed near
Exanima.exe (`jmp qword [rip+0]` followed by the target address).

- **A stub is written completely, and read back, before any CALL is pointed at it.** A thread can never enter a half-written
  stub.
- **Stubs are never changed and never freed.** A thread that went through a CALL just before its hook was removed can always
  finish going through the stub, and a removed hook's stub still jumps to that mod's function, which is still loaded.
- **A stub for the same target is shared**, so removing and re-installing the same hook doesn't use up stubs. The tests run
  300 cycles with no growth.
- **Stub pages are read-and-execute.** They're made writable only for the moment a new stub is written (before 0.9.31 they
  were writable and executable all the time).
- **There are up to 16 pages of 256 stubs.** Before 0.9.31 there was one page. A stub only counts as used once it has been
  written and checked; if writing one fails, the slot is reused.

## Writing into the game's memory

Every write goes through `write_code`, and each step is checked:

1. **Make the memory writable.** If this fails, nothing is written: `HK_ERR_PROTECT` (-6), with the Windows error in
   `win32`.
2. **Write and read back.**
   - An aligned 8- or 4-byte write is one atomic store.
   - If the bytes don't read back as written, the original bytes are put back and checked, and the result is
     `HK_ERR_VERIFY` (-8). If even the original doesn't read back, the log says that code is in an unknown state.
3. **Put the old protection back.** This is always attempted. If it fails, a good write is kept: the hook works, the result
   gets flag 8 (`protection not put back`) and the log says so. The page stays writable. Undoing a working hook over this
   would cause more harm than leaving it.
4. **Flush the instruction cache.** If Windows reports the flush as failed, the result gets flag 16 and the log says so. On
   x86-64 the flush doesn't fail in practice.

Partial writes don't exist here. Each write is one store or one small copy into memory that was just made writable; a fault
during it would crash the game, not fail quietly.

The same checks were added to the start-up gate in `winmm_proxy.c`. If the game's own entry code can't be put back, Hearth
now shows a message and exits. Before, it would have jumped back into the gate over and over until the game crashed.

## Threads: when it's safe to install and remove hooks

Mods install hooks at start-up (in `HearthModInitialize`) or later from their own threads while the game is running. Several
mods do the latter. Removal currently only happens as an all-or-nothing rollback at start-up (Combat, First Person), but it's
supported at any time.

- **Pointer hooks are safe at any time.** The slot is 8-byte aligned and swapped in one atomic store, so another thread sees
  either the old pointer or the new one.
- **CALL hooks and code patches pause the process's other threads for the write (0.9.31).**
  - The 4-byte target sits inside an instruction, at any alignment. If those 4 bytes straddle a 64-byte cache line, another
    core running that CALL at the same moment can fetch a half-written target and jump somewhere random.
  - The tests show this is real. Without the pause, the stress test crashes within seconds every time; with it, 15 seconds
    and 63,500 hook changes ran with no wrong result.
  - How it works: Hearth walks this process's threads (`NtGetNextThread`), suspends each one, and waits until it has really
    stopped (`GetThreadContext`). It walks again until no new thread appears, writes, then resumes them all.
  - A suspended thread always stops on an instruction boundary, so none can be inside the 4 rewritten bytes. A code patch can
    cover more than one instruction, and a thread stopped between two of them would be inside it. Both are checked: if one is, the threads are let go and it tries again, up to 3 times, then gives up with `HK_ERR_BUSY` (-9) and
    changes nothing.
  - While other threads are paused, Hearth only calls `VirtualProtect`, makes the write and flushes. It doesn't log,
    allocate or take any lock a paused thread could be holding (heap, loader lock, Hearth's log), so this can't deadlock on
    them. Logging happens after the threads are resumed.
  - Cost: about 0.02 ms per CALL patch in the tests. The Toolhelp thread snapshot it replaced cost about 50 ms on a busy PC
    and is still the fallback if `NtGetNextThread` is missing.
- **Stub pages and jump-stub writes don't need the pause.** A new stub isn't reachable until a CALL points at it.

## Remaining limits

- **A thread already inside a stack can follow an old link once.** If the stack of shared hooks is rearranged while a thread
  is inside it, that thread may have already read an old `*next` and follow it once: one hook can run twice, or be skipped,
  for that single call. The stress test sees this a few times in billions of calls. It never jumps anywhere invalid, because
  everything in the chain stays loaded. Mods with hook functions that must run exactly once per call shouldn't install or
  remove shared hooks while the game is busy with that call.
- **Mods that patch memory themselves bypass all of this.** Hearth can't stop a mod from doing it, or coordinate with its writes
  or its protection changes. Ours don't from 0.9.31: the Delve (0.97.99) puts its class-table swaps through pointer hooks, and
  Hearth Trader (1.0.31) its code changes through the code patch service. Both still do it themselves on an older Hearth that
  hasn't got those. If one changes protection on a page while Hearth is
  writing to the same page, either side can be left with the wrong protection.
- **Threads beyond 1024 aren't paused.** The pause handles up to 1024 other threads (Exanima uses far fewer). Any beyond that
  aren't paused, and the log says so.
- **Threads started from outside the process during the pause are missed.** A thread created in the process from outside
  (another program injecting one) between the last walk and the write isn't paused. Threads created by the process's own
  threads are caught, because those threads are already paused.
- **There are up to 4096 hooks and patches in total** across all mods (`HK_ERR_FULL`, -11, when full). The table grows in blocks
  of 128 records that never move, so a record stays where it is while its hook is in; only the first block is there from the
  start. Before 0.9.31 there was a fixed 128. The workspace's mods use about 45 hooks, plus Trader's 30 or so code patches.
- **The thread walk uses an undocumented Windows function.** `NtGetNextThread` isn't in the Windows SDK, but it has existed
  unchanged since Windows Vista. If it's ever missing, Hearth falls back to the slower Toolhelp snapshot.

## Results and error codes (summary)

| Code | Meaning |
|---|---|
| 0 | done |
| -1 `HK_ERR_ARGS` | bad arguments |
| -3 `HK_ERR_MISMATCH` | the game code / pointer isn't what the mod expects (game version?) |
| -4 `HK_ERR_CONFLICT` | another mod holds it and doesn't share |
| -5 `HK_ERR_CHANGED` | changed behind Hearth's back; not touched |
| -6 `HK_ERR_PROTECT` | the memory couldn't be made writable; nothing changed |
| -7 `HK_ERR_NOTFOUND` | no such hook for this owner |
| -8 `HK_ERR_VERIFY` | the write didn't read back; the original bytes were put back (0.9.31) |
| -9 `HK_ERR_BUSY` | a thread kept stopping inside the instruction; nothing changed (0.9.31) |
| -10 `HK_ERR_GAME` | camera: this game version doesn't match |
| -11 `HK_ERR_FULL` | the hook table is full (0.9.31; was reported as -1) |
| -20 `HK_ERR_UNKNOWN_SITE` | camera: not one of the managed calls |
| -23 `HK_ERR_TRAMPOLINE` | no room for a jump stub near the game, or writing it failed |
| -30 `HK_ERR_INCOMPLETE` | camera: not all hooks are in place |

Result flags (`HearthHookResult.flags`):

| Flag | Meaning |
|---|---|
| 2 | already installed for you |
| 4 | shares the place with other mods (CALL hooks report it too from 0.9.31) |
| 8 | installed, but the memory's protection couldn't be put back (0.9.31) |
| 16 | installed, but Windows reported the instruction cache flush as failed (0.9.31) |

## Compiler warnings

The loader builds with `-Wall -Wextra` and no warnings switched off. `-Wformat` and `-Wcast-function-type` were switched off
before 0.9.31; with them back on, the code needed no changes: Windows function pointers already go through `(void *)`, the
cast GCC accepts. Three unrelated warnings were fixed at the same time.

One limit: GCC's `-Wformat` only checks narrow (`char`) format strings. Hearth's log functions take wide strings (`%ls`,
`%hs`), and GCC has no way to check those, so they rely on review.

## Tests

`tests/hooks_test.c` builds `hooks.c` into a test program with a fake game. That's a block of real machine code with
functions, CALL instructions (one with its target straddling a cache line) and pointer slots. Real threads run through it
while hooks are installed and removed. Run it with `tests/run_hook_tests.sh` (MinGW-w64).

It covers:
- install, repeat, conflicts and mismatches;
- shared calls and slots, with removal from the top, the middle and the bottom;
- `ReleaseOwner` with a hook that can't be put back;
- forced failures of each write step: protection change, a write that doesn't take, protection not put back, a failed flush,
  and a failed stub write;
- stub reuse;
- the camera set;
- code patches: checked, refused over another patch or hook (both ways), a failed write that changes nothing, put back by Remove
  and ReleaseOwner;
- the table growing past 128 records (300 hooks on one shared slot, one out of the middle, all out, and again with no growth);
- a stress test. The script also builds a copy without the thread pause and runs its stress test, to show the risk the pause
  removes.

What it doesn't cover: the real game, real mods, Windows refusing requests for reasons the test can't fake, and other
programs injecting threads. Hearth's behaviour in the game still needs testing there.
