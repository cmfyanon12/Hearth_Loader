/*
 * Hearth Loader - core shared declarations.
 * Copyright (c) 2026 ColtonDev. MIT License (see LICENSE).
 *
 * Shared declarations for the loader's parts.
 */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

#define HEARTH_VERSION L"0.9.33"
#define HEARTH_TAGS    L"Experimental, Early Access"   /* 0.9.31: the loader's own tags in the F10 menu */
/* 0.9.31: which site this build is for. 0 = the GitHub/ModHold build (Nexus, ModHold and GitHub link buttons).
   1 = the Nexus build: no ModHold button, and the word isn't in the DLL at all. "./build.sh nexus" sets it. */
#ifndef HEARTH_NEXUS
#define HEARTH_NEXUS 0
#endif

/* ---- logging (core.c) ---- */
void hlog(const wchar_t *fmt, ...);
void hlog_raw(const wchar_t *msg);          /* the log function handed to mods */

/* ---- paths (core.c) ---- */
extern wchar_t g_gameDir[MAX_PATH], g_hearthDir[MAX_PATH], g_modsDir[MAX_PATH], g_cfgRoot[MAX_PATH], g_loaderDir[MAX_PATH];
extern uint8_t *g_exeBase;
extern size_t g_exeSize;

/* ---- the mod interface (public header) ---- */
#include "hearth_sdk.h"
enum { SET_BOOL = HEARTH_BOOL, SET_INT = HEARTH_INT, SET_FLOAT = HEARTH_FLOAT, SET_KEY = HEARTH_KEY, SET_BUTTON = HEARTH_BUTTON };
void settings_press(uint32_t handle, uint32_t index);

#define PAGE_MAX 32
#define SET_MAX  64
typedef struct {
    int      used;
    wchar_t  id[48], title[64], subtitle[64], owner[64];
    wchar_t  modVer[32];             /* 0.9.31: HearthPageV1.modVersion - the version for its card ("" = its mod's) */
    uint32_t count;
    uint32_t type[SET_MAX];
    wchar_t  sid[SET_MAX][32], label[SET_MAX][64], help[SET_MAX][256], btn[SET_MAX][32];
    wchar_t  choice[SET_MAX][256];   /* an INT shown as named buttons: "A|B|C" for min, min+1, ... */
    int      needs[SET_MAX];         /* greyed out until this BOOL setting is on (-1 = always usable) */
    wchar_t  needsId[SET_MAX][32];
    uint8_t  needsOff[SET_MAX];      /* "needs:!Id": greyed out while that switch is ON instead */
    wchar_t  section[SET_MAX][48];   /* a heading and divider line drawn above this row */
    wchar_t  lockWhy[SET_MAX][128];  /* 0.9.33 "locked:<reason>": why a switch that locks itself is locked */
    double   def[SET_MAX], min[SET_MAX], max[SET_MAX], step[SET_MAX], val[SET_MAX];
    HearthApplyFn onApply;
    void    *user;
    wchar_t  ini[MAX_PATH];
} Page;

extern Page g_pages[PAGE_MAX];
extern SRWLOCK g_pagesLock;
const HearthSettingsApiV1 *settings_api(void);
int  settings_commit(uint32_t handle, const double *values, uint32_t count);
void settings_set_loading_mod(const wchar_t *modId);

/* ---- hooks (hooks.c) ---- */
const void *hooks_api(void);
const void *camera_host(void);
const void *call_hook_api(void);
const void *patch_api(void);                 /* 0.9.31: code patches (hooks.c) */
const void *notify_api(void);
void addrlib_init(void);
uint32_t addr_rva(const char *name);      /* Hearth Address Library: a game thing by name, 0 = not known in this version */
const wchar_t *addrlib_notice(void);
const void *address_api(void);
void *address_get(const char *name);
void content_init(void);
void notify_init(void);
void hearth_notify(const wchar_t *text, int kind);
int hearth_overlay_ready(void);
void hooks_shutdown_report(void);

/* ---- UI (ui.c: hotkey, fallback window; overlay.c: in-game menu) ---- */
void ui_start(void);
extern volatile LONG g_menuOpen;
void overlay_poll(HWND gameWnd);
void overlay_attach_input(HWND gameWnd);
void overlay_hold_mouse_setup(void);
int  overlay_active(void);
int  overlay_screen_locked(void);   /* 0.9.31: a HEARTH_SCREEN_LOCKED screen is up - Esc and F10 leave it be */
const void *panel_api(void);
const wchar_t *settings_loading_mod(void);
extern UINT g_settingsVk, g_settingsMods;
extern wchar_t g_iniPath[MAX_PATH];                 /* HearthLoader.ini */
extern wchar_t g_logPath[MAX_PATH];                 /* 0.9.31: this run's log file (empty if it couldn't be made) */
/* keys.c */
void key_text(unsigned value, wchar_t *out, int n);
int  key_parse(const wchar_t *s, unsigned *value);
extern volatile LONG g_keyCapture;
void key_capture_done(unsigned vk);
int  key_input_captured(void);
int  key_binding_captured(void);
extern volatile LONG g_textTyping;
unsigned key_menu_value(void);
void key_set_menu(unsigned value);

/* ---- game asset packages (assets.c) ---- */
uint8_t *asset_read(const char *name, uint32_t *sizeOut, wchar_t *foundIn, size_t foundCap);
void assets_dev_extract(const wchar_t *iniPath);
void assets_dev_list(const wchar_t *iniPath);

/* ---- mods (core.c) ---- */
#define MOD_MAX 64
typedef struct {
    wchar_t id[64], name[96], version[32], author[64], dll[MAX_PATH], ini[MAX_PATH];
    wchar_t depends[256];
    wchar_t replaces[256];            /* 0.9.26: [Mod] Replaces= - mods this one carries inside itself; they are not started while this one is on */
    wchar_t replacedBy[64];           /* 0.9.26: the id of the running mod that carries this one (so it was not started) */
    wchar_t tags[256];                /* 0.9.31: [Mod] Tags= - the mod's own labels for the menu, any text, e.g. "Experimental, Early Access, Maps" */
    wchar_t nexusUrl[256], modholdUrl[256];   /* 0.9.31: [Mod] NexusUrl= / ModHoldUrl= - its pages, for the menu's link buttons */
    int requiredSdk, requiredHooks, requiredCameraHooks, requiredHearth;
    int loaded, failed, offAtStart;   /* offAtStart: switched off (DisabledMods) when the game started */
    HMODULE module;
} ModInfo;
extern ModInfo g_mods[MOD_MAX];
int  mod_wanted_on(const wchar_t *id);               /* the switch in the menu: on unless in DisabledMods */
void mod_set_wanted(const wchar_t *id, int on);      /* saves DisabledMods; takes effect on the next start */
extern int g_modCount;
