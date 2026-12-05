/*
 * Hearth Loader - reading the game's own asset packages (.rpk).
 * Copyright (c) 2026 ColtonDev. MIT License (see LICENSE).
 *
 * Format as documented by the Exanima Modding Toolkit wiki
 * (exanimamodding.codeberg.page): u32 magic 0xAFBF0C01, u32 table size in
 * bytes, then 32-byte entries { char name[16], u32 offset, u32 size, u32 pad[2] },
 * then the data; offsets count from the end of the table.
 */
#include "core.h"

#define RPK_MAGIC 0xAFBF0C01u

/* Finds `name` in one package; returns a malloc'd copy of the asset or NULL. */
static uint8_t *rpk_read(const wchar_t *pak, const char *name, uint32_t *sizeOut)
{
    HANDLE f = CreateFileW(pak, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    uint32_t hdr[2]; DWORD rd = 0; uint8_t *out = NULL;
    if (ReadFile(f, hdr, 8, &rd, NULL) && rd == 8 && hdr[0] == RPK_MAGIC && hdr[1] % 32 == 0 && hdr[1] < (64u << 20)) {
        uint8_t *table = malloc(hdr[1]);
        if (table && ReadFile(f, table, hdr[1], &rd, NULL) && rd == hdr[1]) {
            for (uint32_t i = 0; i < hdr[1] / 32; i++) {
                const uint8_t *e = table + i * 32;
                char n[17]; memcpy(n, e, 16); n[16] = 0;
                if (_stricmp(n, name)) continue;
                uint32_t off = *(const uint32_t *)(e + 16), sz = *(const uint32_t *)(e + 20);
                if (sz == 0 || sz > (256u << 20)) break;
                LARGE_INTEGER pos; pos.QuadPart = 8 + (LONGLONG)hdr[1] + off;
                out = malloc(sz);
                if (out && SetFilePointerEx(f, pos, NULL, FILE_BEGIN) && ReadFile(f, out, sz, &rd, NULL) && rd == sz) *sizeOut = sz;
                else { free(out); out = NULL; }
                break;
            }
        }
        free(table);
    }
    CloseHandle(f);
    return out;
}

/* Looks through every .rpk in the game folder. */
uint8_t *asset_read(const char *name, uint32_t *sizeOut, wchar_t *foundIn, size_t foundCap)
{
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH - 1, L"%ls\\*.rpk", g_gameDir); pat[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    uint8_t *data = NULL;
    do {
        wchar_t p[MAX_PATH]; _snwprintf(p, MAX_PATH - 1, L"%ls\\%ls", g_gameDir, fd.cFileName); p[MAX_PATH - 1] = 0;
        data = rpk_read(p, name, sizeOut);
        if (data && foundIn) { wcsncpy(foundIn, fd.cFileName, foundCap - 1); foundIn[foundCap - 1] = 0; }
    } while (!data && FindNextFileW(h, &fd));
    FindClose(h);
    return data;
}

/* Developer aid: HearthLoader.ini [Dev] ExtractAssets=a.rfi,b.rfi copies those
   assets from the player's own game packages to HearthLoader\Cache. */
void assets_dev_extract(const wchar_t *iniPath)
{
    wchar_t list[1024];
    if (!GetPrivateProfileStringW(L"Dev", L"ExtractAssets", L"", list, 1024, iniPath) || !list[0]) return;
    wchar_t dir[MAX_PATH]; _snwprintf(dir, MAX_PATH - 1, L"%ls\\Cache", g_hearthDir); dir[MAX_PATH - 1] = 0;
    CreateDirectoryW(dir, NULL);
    for (wchar_t *ctx = NULL, *tok = wcstok_s(list, L",; ", &ctx); tok; tok = wcstok_s(NULL, L",; ", &ctx)) {
        char name[64]; WideCharToMultiByte(CP_ACP, 0, tok, -1, name, sizeof name, NULL, NULL);
        uint32_t sz = 0; wchar_t from[MAX_PATH] = L"";
        uint8_t *d = asset_read(name, &sz, from, MAX_PATH);
        if (!d) { hlog(L"[Assets] %ls not found in the game's packages.", tok); continue; }
        wchar_t out[MAX_PATH]; _snwprintf(out, MAX_PATH - 1, L"%ls\\%ls", dir, tok); out[MAX_PATH - 1] = 0;
        HANDLE f = CreateFileW(out, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD wr = 0;
        if (f != INVALID_HANDLE_VALUE) { WriteFile(f, d, sz, &wr, NULL); CloseHandle(f); }
        hlog(L"[Assets] %ls (%u bytes, from %ls) copied to HearthLoader\\Cache.", tok, sz, from);
        free(d);
    }
}

/* Developer aid: HearthLoader.ini [Dev] ListAssets=1 writes the name and size of
   every asset in the game's packages to HearthLoader\Cache\assets.txt. Only the
   packages' tables are read. */
void assets_dev_list(const wchar_t *iniPath)
{
    if (!GetPrivateProfileIntW(L"Dev", L"ListAssets", 0, iniPath)) return;
    wchar_t dir[MAX_PATH]; _snwprintf(dir, MAX_PATH - 1, L"%ls\\Cache", g_hearthDir); dir[MAX_PATH - 1] = 0;
    CreateDirectoryW(dir, NULL);
    wchar_t out[MAX_PATH]; _snwprintf(out, MAX_PATH - 1, L"%ls\\assets.txt", dir); out[MAX_PATH - 1] = 0;
    HANDLE o = CreateFileW(out, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (o == INVALID_HANDLE_VALUE) return;
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH - 1, L"%ls\\*.rpk", g_gameDir); pat[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW fd; int total = 0;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            wchar_t pth[MAX_PATH]; _snwprintf(pth, MAX_PATH - 1, L"%ls\\%ls", g_gameDir, fd.cFileName); pth[MAX_PATH - 1] = 0;
            HANDLE f = CreateFileW(pth, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            if (f == INVALID_HANDLE_VALUE) continue;
            uint32_t hdr[2]; DWORD rd = 0;
            if (ReadFile(f, hdr, 8, &rd, NULL) && rd == 8 && hdr[0] == RPK_MAGIC && hdr[1] % 32 == 0 && hdr[1] < (64u << 20)) {
                uint8_t *table = malloc(hdr[1]);
                if (table && ReadFile(f, table, hdr[1], &rd, NULL) && rd == hdr[1]) {
                    for (uint32_t i = 0; i < hdr[1] / 32; i++) {
                        const uint8_t *e = table + i * 32;
                        char n[17]; memcpy(n, e, 16); n[16] = 0;
                        char line[160]; DWORD wr = 0;
                        int len = _snprintf(line, sizeof line - 1, "%ls\t%s\t%u\r\n", fd.cFileName, n, *(const uint32_t *)(e + 20));
                        if (len > 0) WriteFile(o, line, (DWORD)len, &wr, NULL);
                        total++;
                    }
                }
                free(table);
            }
            CloseHandle(f);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    CloseHandle(o);
    hlog(L"[Assets] %d asset names written to HearthLoader\\Cache\\assets.txt.", total);
}
