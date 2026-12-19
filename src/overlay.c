/*
 * Hearth Loader - in-game settings menu (F10 by default).
 * Copyright (c) 2026 ColtonDev. MIT License (see LICENSE).
 *
 * The menu is drawn inside the game with OpenGL, right before each finished
 * frame is shown. Exanima calls wglSwapBuffers through a pointer it keeps at
 * Exanima.exe+0x498900; Hearth puts its own function in that pointer, draws
 * the menu when it is open, then calls the original. While the menu is open,
 * the game window's mouse and keyboard messages go to the menu instead.
 *
 * Drawing uses only OpenGL 3.2 core features (the game's context), saves every
 * piece of OpenGL state it touches and restores it afterwards.
 */
#include "core.h"
#include <mmsystem.h>
#include <shellapi.h>

/* ---------------------------------------------------------------- OpenGL */
typedef char GLchar; typedef unsigned int GLenum, GLuint, GLbitfield; typedef int GLint, GLsizei;
typedef float GLfloat; typedef unsigned char GLboolean; typedef ptrdiff_t GLsizeiptr, GLintptr;
#define GL_ONE 1
#define GL_TRIANGLES 0x0004
#define GL_FRONT_AND_BACK 0x0408
#define GL_POLYGON_MODE 0x0B40
#define GL_FILL 0x1B02
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_CULL_FACE 0x0B44
#define GL_DEPTH_TEST 0x0B71
#define GL_STENCIL_TEST 0x0B90
#define GL_VIEWPORT 0x0BA2
#define GL_BLEND 0x0BE2
#define GL_SCISSOR_BOX 0x0C10
#define GL_SCISSOR_TEST 0x0C11
#define GL_COLOR_WRITEMASK 0x0C23
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_TEXTURE_2D 0x0DE1
#define GL_UNSIGNED_BYTE 0x1401
#define GL_FLOAT 0x1406
#define GL_RED 0x1903
#define GL_LINEAR 0x2601
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_FUNC_ADD 0x8006
#define GL_BLEND_EQUATION_RGB 0x8009
#define GL_TEXTURE_BINDING_2D 0x8069
#define GL_BLEND_DST_RGB 0x80C8
#define GL_BLEND_SRC_RGB 0x80C9
#define GL_BLEND_DST_ALPHA 0x80CA
#define GL_BLEND_SRC_ALPHA 0x80CB
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_R8 0x8229
#define GL_BGRA 0x80E1
#define GL_RGBA8 0x8058
#define GL_TEXTURE0 0x84C0
#define GL_ACTIVE_TEXTURE 0x84E0
#define GL_VERTEX_ARRAY_BINDING 0x85B5
#define GL_BLEND_EQUATION_ALPHA 0x883D
#define GL_ARRAY_BUFFER 0x8892
#define GL_ARRAY_BUFFER_BINDING 0x8894
#define GL_STREAM_DRAW 0x88E0
#define GL_PIXEL_UNPACK_BUFFER 0x88EC
#define GL_PIXEL_UNPACK_BUFFER_BINDING 0x88EF
#define GL_SAMPLER_BINDING 0x8919
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_CURRENT_PROGRAM 0x8B8D
#define GL_DRAW_FRAMEBUFFER_BINDING 0x8CA6
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_FRAMEBUFFER_SRGB 0x8DB9

#define GLF(ret, name, args) typedef ret (WINAPI *PFN_##name) args; static PFN_##name p_##name;
GLF(void, glEnable, (GLenum)) GLF(void, glDisable, (GLenum)) GLF(GLboolean, glIsEnabled, (GLenum))
GLF(void, glGetIntegerv, (GLenum, GLint *)) GLF(void, glGetBooleanv, (GLenum, GLboolean *))
GLF(void, glViewport, (GLint, GLint, GLsizei, GLsizei)) GLF(void, glScissor, (GLint, GLint, GLsizei, GLsizei))
GLF(void, glColorMask, (GLboolean, GLboolean, GLboolean, GLboolean))
GLF(void, glGenTextures, (GLsizei, GLuint *)) GLF(void, glBindTexture, (GLenum, GLuint))
GLF(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *))
GLF(void, glTexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *))
GLF(void, glTexParameteri, (GLenum, GLenum, GLint)) GLF(void, glPixelStorei, (GLenum, GLint))
GLF(void, glDrawArrays, (GLenum, GLint, GLsizei)) GLF(void, glDeleteTextures, (GLsizei, const GLuint *))
GLF(void, glBlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum)) GLF(void, glBlendEquationSeparate, (GLenum, GLenum))
GLF(GLuint, glCreateShader, (GLenum)) GLF(void, glShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *))
GLF(void, glCompileShader, (GLuint)) GLF(void, glGetShaderiv, (GLuint, GLenum, GLint *))
GLF(GLuint, glCreateProgram, (void)) GLF(void, glAttachShader, (GLuint, GLuint)) GLF(void, glLinkProgram, (GLuint))
GLF(void, glGetProgramiv, (GLuint, GLenum, GLint *)) GLF(void, glUseProgram, (GLuint))
GLF(void, glBindAttribLocation, (GLuint, GLuint, const GLchar *)) GLF(void, glBindFragDataLocation, (GLuint, GLuint, const GLchar *))
GLF(GLint, glGetUniformLocation, (GLuint, const GLchar *)) GLF(void, glUniform2f, (GLint, GLfloat, GLfloat)) GLF(void, glUniform1i, (GLint, GLint))
GLF(void, glGenVertexArrays, (GLsizei, GLuint *)) GLF(void, glBindVertexArray, (GLuint))
GLF(void, glGenBuffers, (GLsizei, GLuint *)) GLF(void, glBindBuffer, (GLenum, GLuint))
GLF(void, glBufferData, (GLenum, GLsizeiptr, const void *, GLenum))
GLF(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *)) GLF(void, glEnableVertexAttribArray, (GLuint))
GLF(void, glPolygonMode, (GLenum, GLenum)) GLF(void, glActiveTexture, (GLenum)) GLF(void, glBindFramebuffer, (GLenum, GLuint)) GLF(void, glBindSampler, (GLuint, GLuint))

static int load_gl(void)
{
    HMODULE gl = GetModuleHandleW(L"opengl32.dll");
    if (!gl) return 0;
    typedef PROC (WINAPI *GetProc)(LPCSTR);
    GetProc wglGet = (GetProc)(void *)GetProcAddress(gl, "wglGetProcAddress");
#define LOAD(name) do { void *f = wglGet ? (void *)wglGet(#name) : NULL; \
        if (!f || f == (void *)1 || f == (void *)2 || f == (void *)3 || f == (void *)-1) f = (void *)GetProcAddress(gl, #name); \
        p_##name = (PFN_##name)f; } while (0)
    LOAD(glEnable); LOAD(glDisable); LOAD(glIsEnabled); LOAD(glGetIntegerv); LOAD(glGetBooleanv); LOAD(glViewport); LOAD(glScissor);
    LOAD(glColorMask); LOAD(glGenTextures); LOAD(glBindTexture); LOAD(glTexImage2D); LOAD(glTexSubImage2D); LOAD(glTexParameteri); LOAD(glPixelStorei);
    LOAD(glDrawArrays); LOAD(glDeleteTextures); LOAD(glBlendFuncSeparate); LOAD(glBlendEquationSeparate);
    LOAD(glCreateShader); LOAD(glShaderSource); LOAD(glCompileShader); LOAD(glGetShaderiv); LOAD(glCreateProgram); LOAD(glAttachShader);
    LOAD(glLinkProgram); LOAD(glGetProgramiv); LOAD(glUseProgram); LOAD(glBindAttribLocation); LOAD(glBindFragDataLocation);
    LOAD(glGetUniformLocation); LOAD(glUniform2f); LOAD(glUniform1i); LOAD(glGenVertexArrays); LOAD(glBindVertexArray);
    LOAD(glGenBuffers); LOAD(glBindBuffer); LOAD(glBufferData); LOAD(glVertexAttribPointer); LOAD(glEnableVertexAttribArray);
    LOAD(glPolygonMode); LOAD(glActiveTexture); LOAD(glBindFramebuffer); LOAD(glBindSampler);
#undef LOAD
    return p_glEnable && p_glGetIntegerv && p_glTexImage2D && p_glDrawArrays && p_glCreateShader && p_glCreateProgram &&
           p_glUseProgram && p_glGenVertexArrays && p_glBindVertexArray && p_glGenBuffers && p_glBufferData &&
           p_glVertexAttribPointer && p_glActiveTexture && p_glBlendFuncSeparate && p_glBindFramebuffer && p_glGetUniformLocation;
}

/* ---------------------------------------------------------------- shared state with the input side */
volatile LONG g_menuOpen;            /* set by the hotkey thread / input */
static volatile LONG g_wheel;        /* mouse wheel notches since last frame */
static volatile LONG g_escape;       /* Esc pressed */
static HWND g_ovWnd;                 /* game window */
/* keys typed while the menu is open: characters, or 0xE000 | virtual key */
#define KEYQ 128
static volatile LONG g_keyQ[KEYQ];
static volatile LONG g_keyHead, g_keyTail;
static void key_push(LONG k)
{
    LONG h = g_keyHead, n = (h + 1) % KEYQ;
    if (n == g_keyTail) return;               /* full: drop */
    g_keyQ[h] = k; InterlockedExchange(&g_keyHead, n);
}
static int key_pop(LONG *k)
{
    LONG t = g_keyTail;
    if (t == g_keyHead) return 0;
    *k = g_keyQ[t]; InterlockedExchange(&g_keyTail, (t + 1) % KEYQ);
    return 1;
}

/* mod panels (HearthGetPanelApi) */
#define PANEL_MAX 16
typedef struct { int used; wchar_t id[48], title[64], owner[64]; HearthPanelDrawFn draw; void *user; int scroll; float vscroll, contentH; int screen;
                 int styled; HearthScreenStyle st; } Panel;   /* 0.9.29: a screen with a look of its own (RegisterScreenEx) */
static Panel g_panels[PANEL_MAX];
static SRWLOCK g_panelLock = SRWLOCK_INIT;
static wchar_t g_openPanel[48];             /* Open(id) asks for this tab */
static volatile LONG g_openPanelReq;
static volatile LONG g_shownPanel = -1;     /* panel index of the tab on screen, -1 if none */
static volatile LONG g_screen = -1;         /* a full-screen panel is showing instead of the menu */
/* For mods that draw their own windows over the game (Hearth 0.9.6+): 1 while
   the F10 menu or a full-screen panel (such as a full map) is showing. */
__declspec(dllexport) int HearthMenuOpen(void) { return g_menuOpen || g_screen >= 0; }
/* 0 = closed, 1 = the F10 menu, 2 = a full-screen panel such as the full map (Hearth 0.9.8+) */
__declspec(dllexport) int HearthMenuState(void) { return g_screen >= 0 ? 2 : g_menuOpen ? 1 : 0; }

/* ---- controller-style navigation (Hearth 0.9.8+) -----------------------------
 * HearthMenuNav(action) moves a highlight through the menu: the tab list, then
 * the tab's settings, mods, keys or a mod panel's controls. The highlight shows
 * from the first call and hides again when the mouse moves. OK and Back return 0
 * while it isn't showing, so a controller can click with the pointer instead. */
enum { NAV_UP, NAV_DOWN, NAV_LEFT, NAV_RIGHT, NAV_OK, NAV_BACK, NAV_TAB_PREV, NAV_TAB_NEXT, NAV_N };
static volatile LONG g_navReq[NAV_N];
static volatile LONG g_navOn;          /* the highlight is showing */
static int g_nav[NAV_N];               /* this frame's presses, used up as they're handled */
static int g_navZone;                  /* 0 = the tab list, 1 = the tab's content */
static int g_navItem;                  /* the highlighted item in the content */
static int g_navListEdit;              /* in a list: up/down move its selection */
static int g_inScreen;                 /* drawing a full-screen panel: no highlight there */
static int g_clearCanvas;              /* 0.9.29: drawing a HEARTH_SCREEN_CLEAR_CANVAS screen - its canvases have no background or frame */
static float g_navMx = -1, g_navMy = -1;
__declspec(dllexport) int HearthMenuNav(int action)
{
    if (action < 0 || action >= NAV_N || !g_menuOpen || g_screen >= 0) return 0;
    if ((action == NAV_OK || action == NAV_BACK) && !g_navOn) return 0;
    InterlockedIncrement(&g_navReq[action]);
    return 1;
}
#define NAVC(a) (g_navOn && g_navZone == 1 ? g_nav[a] : 0)   /* a press meant for the content */

static int g_overlayActive;          /* swap hook working: menu is drawn in game */

/* ---------------------------------------------------------------- resources */
typedef struct { float x, y, u, v, r, g, b, a; } Vtx;
#define VMAX 60000
static Vtx g_v[VMAX];
static float g_alphaMul = 1.0f;        /* 0.9.29: every colour's alpha is multiplied by this (a screen fading in) */
static Vtx g_snapV[VMAX]; static int g_snapVn, g_snapSegN; static float g_snapFade;   /* 0.9.29: the last frame of a fading screen, to fade out */
static ULONGLONG g_screenOpenT, g_fadeOutT0, g_fadeOutMs;
static int g_vn;
/* draw ranges: the batch switches texture where a canvas picture sits */
#define SEG_MAX 16
typedef struct { int start; GLuint tex; int mode; } Seg;
static Seg g_seg[SEG_MAX]; static int g_segN; static Seg g_snapSeg[SEG_MAX];
#define CANVAS_MAX 4
static GLuint g_canvasTex[CANVAS_MAX]; static int g_canvasN;
/* what each canvas texture last held, so an unchanged picture isn't sent to the graphics card again (0.9.30) */
typedef struct { const void *panel; const uint32_t *px; int w, h; uint32_t serial; } CanvasLast;
static CanvasLast g_canvasLast[CANVAS_MAX];
static int g_cvSkipLogged, g_cvSubLogged;
static GLuint g_prog, g_vao, g_vbo, g_tex;
static GLint g_uScreen, g_uTex, g_uMode;
static HGLRC g_ctx;
static int g_resOk, g_resFailed;

#define ATLAS_W 1024
#define ATLAS_H 1024
typedef struct { float u0, v0, u1, v1; int w, h, adv; } Glyph;
typedef struct { Glyph g[96]; int lineH, ascent; } Font;
enum { F_BODY, F_SMALL, F_TITLE, F_HEAD, F_COUNT };
static Font g_fonts[F_COUNT];
static float g_whiteU, g_whiteV;
static float g_scale = 1, g_bakedScale = 0;
static int g_bakedGame = -1;

/* The game's own text font, fontbase24r.rfi in its packages: 1024x1024, one
   byte per pixel, run-length packed (a byte of 64 or more repeats the next
   byte, that value - 61 times; a smaller one copies the next value + 1 bytes).
   A 16x16 grid of 64-pixel cells in character order, each stored upside down.
   Decoded once; NULL if it can't be read. */
static const uint8_t *game_font(void)
{
    static uint8_t *img; static int tried;
    if (tried) return img;
    tried = 1;
    uint32_t sz = 0;
    uint8_t *d = asset_read("fontbase24r.rfi", &sz, NULL, 0);
    if (!d) { hlog(L"[Menu] The game's font wasn't found; using Windows fonts."); return NULL; }
    const uint32_t *h = (const uint32_t *)d;
    if (sz > 32 && h[0] == 0x1D2D3DC6u && h[1] == 1024 && h[2] == 1024 && h[7] == 1024u * 1024u && (img = malloc(1024 * 1024))) {
        size_t o = 0, i = 32;
        while (i < sz && o < 1024u * 1024u) {
            uint8_t c = d[i++];
            if (c >= 64) { size_t n = c - 61u; if (i >= sz || o + n > 1024u * 1024u) break; memset(img + o, d[i++], n); o += n; }
            else { size_t n = c + 1u; if (i + n > sz || o + n > 1024u * 1024u) break; memcpy(img + o, d + i, n); i += n; o += n; }
        }
        if (o != 1024u * 1024u) { free(img); img = NULL; }
    }
    free(d);
    hlog(img ? L"[Menu] Using the game's own font." : L"[Menu] The game's font is in an unexpected format; using Windows fonts.");
    return img;
}
/* pixel (x, y) of character c's cell, upright (y down) */
static inline int gf_px(const uint8_t *img, int c, int x, int y)
{
    if (x < 0 || y < 0 || x > 63 || y > 63) return 0;
    return img[(size_t)((c / 16) * 64 + 63 - y) * 1024 + (c % 16) * 64 + x];
}
/* Bakes the four menu fonts from the game's font into the atlas (from row ay).
   Each letter's width comes from its own pixels; sizes match the cap height of
   the Windows fonts they replace. Returns 0 if the font isn't available. */
static int bake_game_fonts(uint8_t *atlas, int ay, float s)
{
    const uint8_t *img = game_font();
    if (!img) return 0;
    int l[96], r[96], t[96], b[96];
    int top = 64, bottom = -1;
    for (int c = 33; c < 127; c++) {
        int i = c - 32; l[i] = 64; r[i] = -1; t[i] = 64; b[i] = -1;
        for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++)
            if (gf_px(img, c, x, y) > 24) {
                if (x < l[i]) l[i] = x;
                if (x > r[i]) r[i] = x;
                if (y < t[i]) t[i] = y;
                if (y > b[i]) b[i] = y;
            }
        if (r[i] >= l[i] && (isalnum(c) || strchr("()[]{}|/\\", c))) { if (t[i] < top) top = t[i]; if (b[i] > bottom) bottom = b[i]; }
    }
    int H_ = 'H' - 32;
    if (r[H_] < l[H_] || bottom < top) return 0;
    float capH = (float)(b[H_] - t[H_] + 1);
    static const struct { int px; float boost; } spec[F_COUNT] = { { 19, 1.25f }, { 16, 1.35f }, { 30, 1.15f }, { 20, 1.25f } };
    int ax = 6, rowH = 0;
    for (int f = 0; f < F_COUNT; f++) {
        float h = spec[f].px * s; if (h < 9) h = 9; if (h > 100) h = 100;
        float k = 0.70f * h / capH;                        /* native pixels -> screen pixels */
        int gh = (int)ceilf((bottom - top + 1) * k) + 2;
        int lineH = (int)ceilf(h * 1.33f); if (lineH < gh) lineH = gh;
        int yoff = (lineH - gh) / 2 + 1;
        g_fonts[f].lineH = lineH; g_fonts[f].ascent = yoff + (int)((b[H_] - top + 1) * k);
        float gap = fmaxf(1.0f, capH * k * 0.14f);
        for (int c = 32; c < 128; c++) {
            int i = c - 32, cc = c == 127 ? '?' : c;
            Glyph *g = &g_fonts[f].g[i];
            int ii = cc - 32;
            if (cc == ' ' || r[ii] < l[ii]) {               /* space (or a blank cell) */
                memset(g, 0, sizeof *g); g->adv = (int)(capH * k * 0.36f + 0.5f); continue;
            }
            float nw = (float)(r[ii] - l[ii] + 1);
            int w = (int)ceilf(nw * k) + 2;
            if (ax + w + 2 > ATLAS_W) { ax = 0; ay += rowH + 2; rowH = 0; }
            if (ay + lineH + 2 > ATLAS_H) return 0;
            for (int y = 0; y < lineH; y++) for (int x = 0; x < w; x++) {
                int acc = 0;
                for (int sy = 0; sy < 4; sy++) for (int sx = 0; sx < 4; sx++) {   /* 4x4 samples: a clean shrink */
                    float u = l[ii] + ((x - 1) + (sx + 0.5f) / 4) / k, v = top + ((y - yoff) + (sy + 0.5f) / 4) / k;
                    acc += gf_px(img, cc, (int)floorf(u), (int)floorf(v));
                }
                int val = (int)(acc / 16 * spec[f].boost);
                atlas[(ay + y) * ATLAS_W + ax + x] = (uint8_t)(val > 255 ? 255 : val);
            }
            g->u0 = (float)ax / ATLAS_W; g->v0 = (float)ay / ATLAS_H;
            g->u1 = (float)(ax + w) / ATLAS_W; g->v1 = (float)(ay + lineH) / ATLAS_H;
            g->w = w; g->h = lineH; g->adv = (int)(nw * k + gap + 0.5f);
            ax += w + 2; if (lineH > rowH) rowH = lineH;
        }
        ax = 0; ay += rowH + 4; rowH = 0;
    }
    return 1;
}

static void bake_fonts(float s, int useGame)
{
    static uint8_t atlas[ATLAS_W * ATLAS_H];
    memset(atlas, 0, sizeof atlas);
    /* a solid white block for flat shapes */
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) atlas[y * ATLAS_W + x] = 255;
    g_whiteU = 2.0f / ATLAS_W; g_whiteV = 2.0f / ATLAS_H;
    g_bakedGame = useGame && bake_game_fonts(atlas, 6, s);
    if (g_bakedGame) goto upload;
    HDC dc = CreateCompatibleDC(NULL);
    BITMAPINFO bi; memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = 128; bi.bmiHeader.biHeight = -128;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    uint32_t *px = NULL;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    SetTextColor(dc, RGB(255, 255, 255)); SetBkColor(dc, RGB(0, 0, 0)); SetBkMode(dc, OPAQUE);
    static const struct { int px, weight; const wchar_t *face; } spec[F_COUNT] = {
        { 19, FW_NORMAL, L"Segoe UI" }, { 16, FW_NORMAL, L"Segoe UI" }, { 30, FW_BOLD, L"Georgia" }, { 20, FW_SEMIBOLD, L"Segoe UI" } };
    int ax = 6, ay = 0, rowH = 0;
    for (int f = 0; f < F_COUNT; f++) {
        int h = (int)(spec[f].px * s + 0.5f);
        if (h < 9) h = 9;
        if (h > 100) h = 100;
        HFONT font = CreateFontW(-h, 0, 0, 0, spec[f].weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, spec[f].face);
        HGDIOBJ of = SelectObject(dc, font);
        TEXTMETRICW tm; GetTextMetricsW(dc, &tm);
        g_fonts[f].lineH = tm.tmHeight; g_fonts[f].ascent = tm.tmAscent;
        for (int c = 32; c < 128; c++) {
            wchar_t ch = (wchar_t)(c == 127 ? L'?' : c);
            SIZE sz; GetTextExtentPoint32W(dc, &ch, 1, &sz);
            int w = sz.cx + 2, gh = tm.tmHeight;
            if (w > 126) w = 126;
            if (gh > 126) gh = 126;
            RECT r = { 0, 0, 128, 128 };
            ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &r, L"", 0, NULL);
            TextOutW(dc, 1, 0, &ch, 1);
            GdiFlush();
            if (ax + w + 2 > ATLAS_W) { ax = 0; ay += rowH + 2; rowH = 0; }
            if (ay + gh + 2 > ATLAS_H) break;
            for (int y = 0; y < gh; y++) for (int x = 0; x < w; x++) {
                uint32_t p = px[y * 128 + x];
                uint8_t r8 = (uint8_t)((p >> 16) & 255), g8 = (uint8_t)((p >> 8) & 255), b8 = (uint8_t)(p & 255);
                atlas[(ay + y) * ATLAS_W + ax + x] = (uint8_t)((r8 + g8 + b8) / 3);
            }
            Glyph *g = &g_fonts[f].g[c - 32];
            g->u0 = (float)ax / ATLAS_W; g->v0 = (float)ay / ATLAS_H;
            g->u1 = (float)(ax + w) / ATLAS_W; g->v1 = (float)(ay + gh) / ATLAS_H;
            g->w = w; g->h = gh; g->adv = sz.cx;
            ax += w + 2; if (gh > rowH) rowH = gh;
        }
        SelectObject(dc, of); DeleteObject(font);
        ax = 0; ay += rowH + 4; rowH = 0;
    }
    SelectObject(dc, oldBmp); DeleteObject(bmp); DeleteDC(dc);
upload:
    if (!g_tex) p_glGenTextures(1, &g_tex);
    p_glBindTexture(GL_TEXTURE_2D, g_tex);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    p_glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, ATLAS_W, ATLAS_H, 0, GL_RED, GL_UNSIGNED_BYTE, atlas);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    g_bakedScale = s;
}

static const char *k_vs =
    "#version 150\n"
    "in vec2 aPos; in vec2 aUV; in vec4 aCol;\n"
    "uniform vec2 uScreen;\n"
    "out vec2 vUV; out vec4 vCol;\n"
    "void main(){ vUV=aUV; vCol=aCol; gl_Position=vec4(aPos.x/uScreen.x*2.0-1.0, 1.0-aPos.y/uScreen.y*2.0, 0.0, 1.0); }\n";
static const char *k_fs =
    "#version 150\n"
    "in vec2 vUV; in vec4 vCol; uniform sampler2D uTex; uniform int uMode; out vec4 oCol;\n"
    "void main(){ vec4 t=texture(uTex,vUV);\n"
    "  oCol = uMode==1 ? vec4(t.rgb, t.a*vCol.a) : vec4(vCol.rgb, vCol.a*t.r); }\n";

static GLuint compile(GLenum type, const char *src)
{
    GLuint s = p_glCreateShader(type);
    p_glShaderSource(s, 1, &src, NULL);
    p_glCompileShader(s);
    GLint ok = 0; p_glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    return ok ? s : 0;
}

static int make_resources(void)
{
    if (!load_gl()) { hlog(L"[Menu] OpenGL functions unavailable; using the plain settings window instead."); return 0; }
    GLuint vs = compile(GL_VERTEX_SHADER, k_vs), fs = compile(GL_FRAGMENT_SHADER, k_fs);
    if (!vs || !fs) { hlog(L"[Menu] Shader compile failed; using the plain settings window instead."); return 0; }
    g_prog = p_glCreateProgram();
    p_glAttachShader(g_prog, vs); p_glAttachShader(g_prog, fs);
    p_glBindAttribLocation(g_prog, 0, "aPos"); p_glBindAttribLocation(g_prog, 1, "aUV"); p_glBindAttribLocation(g_prog, 2, "aCol");
    if (p_glBindFragDataLocation) p_glBindFragDataLocation(g_prog, 0, "oCol");
    p_glLinkProgram(g_prog);
    GLint ok = 0; p_glGetProgramiv(g_prog, GL_LINK_STATUS, &ok);
    if (!ok) { hlog(L"[Menu] Shader link failed; using the plain settings window instead."); return 0; }
    g_uScreen = p_glGetUniformLocation(g_prog, "uScreen");
    g_uTex = p_glGetUniformLocation(g_prog, "uTex");
    g_uMode = p_glGetUniformLocation(g_prog, "uMode");
    p_glGenVertexArrays(1, &g_vao);
    p_glGenBuffers(1, &g_vbo);
    p_glBindVertexArray(g_vao);
    p_glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    p_glEnableVertexAttribArray(0); p_glEnableVertexAttribArray(1); p_glEnableVertexAttribArray(2);
    p_glVertexAttribPointer(0, 2, GL_FLOAT, 0, sizeof(Vtx), (void *)0);
    p_glVertexAttribPointer(1, 2, GL_FLOAT, 0, sizeof(Vtx), (void *)8);
    p_glVertexAttribPointer(2, 4, GL_FLOAT, 0, sizeof(Vtx), (void *)16);
    return 1;
}

/* ---------------------------------------------------------------- drawing primitives */
typedef struct { float r, g, b, a; } Col;
static Col C(uint32_t rgb, float a) { Col c = { ((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f, a }; return c; }

static float g_clipX0 = -1e9f, g_clipY0 = -1e9f, g_clipX1 = 1e9f, g_clipY1 = 1e9f;

static void quad_uv(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, Col c)
{
    /* software clip (keeps the GL state simple) */
    if (x1 <= g_clipX0 || x0 >= g_clipX1 || y1 <= g_clipY0 || y0 >= g_clipY1) return;
    if (x0 < g_clipX0) { u0 += (u1 - u0) * (g_clipX0 - x0) / (x1 - x0); x0 = g_clipX0; }
    if (x1 > g_clipX1) { u1 -= (u1 - u0) * (x1 - g_clipX1) / (x1 - x0); x1 = g_clipX1; }
    if (y0 < g_clipY0) { v0 += (v1 - v0) * (g_clipY0 - y0) / (y1 - y0); y0 = g_clipY0; }
    if (y1 > g_clipY1) { v1 -= (v1 - v0) * (y1 - g_clipY1) / (y1 - y0); y1 = g_clipY1; }
    if (g_vn + 6 > VMAX) return;
    c.a *= g_alphaMul;
    Vtx a = { x0, y0, u0, v0, c.r, c.g, c.b, c.a }, b = { x1, y0, u1, v0, c.r, c.g, c.b, c.a };
    Vtx d = { x0, y1, u0, v1, c.r, c.g, c.b, c.a }, e = { x1, y1, u1, v1, c.r, c.g, c.b, c.a };
    g_v[g_vn++] = a; g_v[g_vn++] = b; g_v[g_vn++] = d;
    g_v[g_vn++] = b; g_v[g_vn++] = e; g_v[g_vn++] = d;
}
static void rect(float x0, float y0, float x1, float y1, Col c) { quad_uv(x0, y0, x1, y1, g_whiteU, g_whiteV, g_whiteU, g_whiteV, c); }
static void frame(float x0, float y0, float x1, float y1, float t, Col c)
{
    rect(x0, y0, x1, y0 + t, c); rect(x0, y1 - t, x1, y1, c);
    rect(x0, y0 + t, x0 + t, y1 - t, c); rect(x1 - t, y0 + t, x1, y1 - t, c);
}
static void tri(float ax, float ay, float bx, float by, float cx, float cy, Col c)
{
    if (g_vn + 3 > VMAX) return;
    c.a *= g_alphaMul;
    Vtx a = { ax, ay, g_whiteU, g_whiteV, c.r, c.g, c.b, c.a }, b = { bx, by, g_whiteU, g_whiteV, c.r, c.g, c.b, c.a }, d = { cx, cy, g_whiteU, g_whiteV, c.r, c.g, c.b, c.a };
    g_v[g_vn++] = a; g_v[g_vn++] = b; g_v[g_vn++] = d;
}
static void disc(float cx, float cy, float r, Col c)
{
    const int n = 20;
    for (int i = 0; i < n; i++) {
        float a0 = 6.2831853f * i / n, a1 = 6.2831853f * (i + 1) / n;
        tri(cx, cy, cx + cosf(a0) * r, cy + sinf(a0) * r, cx + cosf(a1) * r, cy + sinf(a1) * r, c);
    }
}

static void line(float x0, float y0, float x1, float y1, float t, Col c)
{
    float dx = x1 - x0, dy = y1 - y0, L = sqrtf(dx * dx + dy * dy);
    if (L <= 0) return;
    float nx = -dy / L * t / 2, ny = dx / L * t / 2;
    tri(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, c);
    tri(x0 + nx, y0 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, c);
}

/* 0.9.31: dark parchment, a darker one (was dark brown, 0x17120E; first parchment 0x3A3122 was too light) - Colton's choice */
static const uint32_t COL_PANEL = 0x2A2318, COL_PANEL2 = 0x342B1F, COL_GOLD = 0xB8925A, COL_GOLD_DIM = 0x7E6340,
                      COL_TEXT = 0xECE0C4, COL_TEXT_DIM = 0xAE9E80, COL_ACCENT = 0xD9A441, COL_RED = 0xC0392B;
/* ---- 0.9.31 look: shading, soft shadows and round shapes. These are all trimmed to the clip area, so nothing
   pokes out of a scrolling list (tri/disc above are not trimmed). ---- */
static Col col_lerp(Col a, Col b, float t) { Col c = { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t }; return c; }
static void vtx_push(float x, float y, Col c) { Vtx v = { x, y, g_whiteU, g_whiteV, c.r, c.g, c.b, c.a * g_alphaMul }; g_v[g_vn++] = v; }
static void rect4(float x0, float y0, float x1, float y1, Col tl, Col tr, Col bl, Col br)   /* shaded corner to corner */
{
    if (x1 <= x0 || y1 <= y0) return;
    float cx0 = fmaxf(x0, g_clipX0), cy0 = fmaxf(y0, g_clipY0), cx1 = fminf(x1, g_clipX1), cy1 = fminf(y1, g_clipY1);
    if (cx1 <= cx0 || cy1 <= cy0 || g_vn + 6 > VMAX) return;
    float u0 = (cx0 - x0) / (x1 - x0), u1 = (cx1 - x0) / (x1 - x0), v0 = (cy0 - y0) / (y1 - y0), v1 = (cy1 - y0) / (y1 - y0);
    Col L0 = col_lerp(tl, bl, v0), R0 = col_lerp(tr, br, v0), L1 = col_lerp(tl, bl, v1), R1 = col_lerp(tr, br, v1);
    Col a = col_lerp(L0, R0, u0), b = col_lerp(L0, R0, u1), d = col_lerp(L1, R1, u0), e = col_lerp(L1, R1, u1);
    vtx_push(cx0, cy0, a); vtx_push(cx1, cy0, b); vtx_push(cx0, cy1, d);
    vtx_push(cx1, cy0, b); vtx_push(cx1, cy1, e); vtx_push(cx0, cy1, d);
}
static void rect_v(float x0, float y0, float x1, float y1, Col top, Col bot) { rect4(x0, y0, x1, y1, top, top, bot, bot); }
static void rect_h(float x0, float y0, float x1, float y1, Col left, Col right) { rect4(x0, y0, x1, y1, left, right, left, right); }
static float clip_d(int e, float x, float y)   /* how far inside clip edge e a point is */
{
    return e == 0 ? x - g_clipX0 : e == 1 ? g_clipX1 - x : e == 2 ? y - g_clipY0 : g_clipY1 - y;
}
static void tri_c(float ax, float ay, float bx, float by, float cx, float cy, Col c)   /* a triangle trimmed to the clip area */
{
    float pt[10][2] = { { ax, ay }, { bx, by }, { cx, cy } }, q[10][2]; int n = 3;
    for (int e = 0; e < 4 && n > 0; e++) {
        int m = 0;
        for (int i = 0; i < n; i++) {
            const float *P = pt[i], *Q = pt[(i + 1) % n];
            float dp = clip_d(e, P[0], P[1]), dq = clip_d(e, Q[0], Q[1]);
            if (dp >= 0) { q[m][0] = P[0]; q[m][1] = P[1]; m++; }
            if ((dp >= 0) != (dq >= 0)) { float t = dp / (dp - dq); q[m][0] = P[0] + (Q[0] - P[0]) * t; q[m][1] = P[1] + (Q[1] - P[1]) * t; m++; }
        }
        n = m; memcpy(pt, q, sizeof(float) * 2 * (size_t)m);
    }
    for (int i = 1; i + 1 < n; i++) {
        if (g_vn + 3 > VMAX) return;
        vtx_push(pt[0][0], pt[0][1], c); vtx_push(pt[i][0], pt[i][1], c); vtx_push(pt[i + 1][0], pt[i + 1][1], c);
    }
}
static void arc_c(float cx, float cy, float r, float a0, float a1, Col c)   /* a filled slice of a circle, a0..a1 in turns */
{
    int n = (int)(24 * (a1 - a0)) + 2;
    for (int i = 0; i < n; i++) {
        float p0 = 6.2831853f * (a0 + (a1 - a0) * i / n), p1 = 6.2831853f * (a0 + (a1 - a0) * (i + 1) / n);
        tri_c(cx, cy, cx + cosf(p0) * r, cy + sinf(p0) * r, cx + cosf(p1) * r, cy + sinf(p1) * r, c);
    }
}
static void disc_c(float cx, float cy, float r, Col c) { arc_c(cx, cy, r, 0, 1, c); }
static void pill_v(float x0, float y0, float x1, float y1, Col c)  /* round ends top/bottom */
{
    float r = (x1 - x0) / 2;
    if (y1 - y0 <= 2 * r) { disc_c((x0 + x1) / 2, (y0 + y1) / 2, fminf(r, (y1 - y0) / 2), c); return; }
    rect(x0, y0 + r, x1, y1 - r, c);
    arc_c(x0 + r, y0 + r, r, 0.5f, 1.0f, c);
    arc_c(x0 + r, y1 - r, r, 0.0f, 0.5f, c);
}
static void soft_shadow(float x0, float y0, float x1, float y1, float r, float a)   /* a soft dark edge around a box */
{
    const int n = 8;
    for (int i = 0; i < n; i++) {
        float d0 = r * i / n, d1 = r * (i + 1) / n, f = 1 - (float)i / n;
        Col c = C(0x000000, a * f * f);
        rect(x0 - d1, y0 - d1, x1 + d1, y0 - d0, c); rect(x0 - d1, y1 + d0, x1 + d1, y1 + d1, c);
        rect(x0 - d1, y0 - d0, x0 - d0, y1 + d0, c); rect(x1 + d0, y0 - d0, x1 + d1, y1 + d0, c);
    }
}
static void ring_gem(float cx, float cy, float r)   /* the little gold rings on the window's corners (as on the banners) */
{
    disc_c(cx, cy, r, C(0xB8925A, 1));
    disc_c(cx, cy, r * 0.62f, C(0x1C1711, 1));
    disc_c(cx, cy, r * 0.34f, C(0xD9B577, 1));
}
static void diamond(float cx, float cy, float r, Col c)
{
    tri_c(cx - r, cy, cx, cy - r, cx + r, cy, c);
    tri_c(cx - r, cy, cx + r, cy, cx, cy + r, c);
}
static void divider(float x0, float x1, float y, float t, Col c)   /* a gold line fading out at both ends, a small diamond in the middle */
{
    float s = g_scale, mid = (x0 + x1) / 2, gap = 10 * s;
    Col z = c; z.a = 0;
    rect_h(x0, y, mid - gap, y + t, z, c);
    rect_h(mid + gap, y, x1, y + t, c, z);
    diamond(mid, y + t / 2, 4.5f * s, c);
}
static void inset_shade(float x0, float y0, float x1, float y1)   /* makes a box look set into the window */
{
    float s = g_scale;
    rect_v(x0 + 1, y0 + 1, x1 - 1, fminf(y1 - 1, y0 + 1 + 8 * s), C(0x000000, 0.32f), C(0x000000, 0));
    rect_h(x0 + 1, y0 + 1, fminf(x1 - 1, x0 + 1 + 5 * s), y1 - 1, C(0x000000, 0.20f), C(0x000000, 0));
}
/* a button's face: shaded top to bottom, lighter under the mouse, pushed in while held */
static void button_face(float x0, float y0, float x1, float y1, int over, int down, int primary)
{
    float s = g_scale;
    uint32_t t, b;
    if (primary) { t = down ? 0xB7883A : over ? 0xF2C674 : 0xE2B055; b = down ? 0xDDAA52 : over ? 0xCC9946 : 0xB98A3B; }
    else         { t = down ? 0x2B2319 : over ? 0x57493A : 0x47392B; b = down ? 0x3A3022 : over ? 0x413527 : 0x30271C; }
    rect_v(x0, y0, x1, y1, C(t, 1), C(b, 1));
    if (!down) rect(x0 + 1, y0 + 1, x1 - 1, y0 + 1 + fmaxf(1, 1 * s), C(0xFFF4D8, primary ? 0.25f : 0.08f));   /* light along the top */
}
/* the on/off switch (square, as Colton prefers). 0.9.33: t = 0 (off) .. 1 (on), so it can slide */
static uint32_t mix_rgb(uint32_t a, uint32_t b, float t)
{
    if (t <= 0) return a;
    if (t >= 1) return b;
    uint32_t r = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        float ca = (float)((a >> sh) & 255), cb = (float)((b >> sh) & 255);
        r |= (uint32_t)(ca + (cb - ca) * t + 0.5f) << sh;
    }
    return r;
}
static void draw_switch_t(float x0, float y0, float w, float h, float t)
{
    float s = g_scale, x1 = x0 + w;
    rect(x0, y0, x1, y0 + h, C(mix_rgb(0x1E1912, 0x8C6A2C, t), 1));
    frame(x0, y0, x1, y0 + h, 1, C(mix_rgb(COL_GOLD_DIM, COL_ACCENT, t), 1));
    float kx = (x0 + 3 * s) + ((x1 - h + 3 * s) - (x0 + 3 * s)) * t;
    rect(kx, y0 + 3 * s, kx + h - 6 * s, y0 + h - 3 * s, C(mix_rgb(0x8A7A62, 0xF5DEA0, t), 1));
}
static void draw_switch(float x0, float y0, float w, float h, int on, int over)
{
    (void)over;
    draw_switch_t(x0, y0, w, h, on ? 1.f : 0.f);
}

/* 0.9.31: the menu's fonts have the plain English letters only. Accented letters (Latin-1) show as their plain
   letter, curly quotes and long dashes as straight ones; anything else as '?'. */
static int glyph_of(int c)
{
    static const char up[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPs", lo[] = "aaaaaaaceeeeiiiidnooooo/ouuuuypy";
    if (c >= 32 && c <= 126) return c;
    if (c >= 0xC0 && c <= 0xDF) return up[c - 0xC0];
    if (c >= 0xE0 && c <= 0xFF) return lo[c - 0xE0];
    if (c == 0xA0 || c == L'\t') return ' ';
    if (c == 0x2018 || c == 0x2019 || c == 0x201A || c == 0xB4) return '\'';
    if (c == 0x201C || c == 0x201D || c == 0x201E || c == 0xAB || c == 0xBB) return '"';
    if (c == 0x2010 || c == 0x2011 || c == 0x2012 || c == 0x2013 || c == 0x2014 || c == 0x2015 || c == 0x2212) return '-';
    if (c == 0x2026 || c == 0xB7 || c == 0x2022) return '.';
    return '?';
}
static float text_w(int f, const wchar_t *s)
{
    float w = 0;
    for (; *s; s++) { int c = glyph_of(*s); w += g_fonts[f].g[c - 32].adv; }
    return w;
}
static float text(int f, float x, float y, const wchar_t *s, Col col)
{
    for (; *s; s++) {
        int c = glyph_of(*s);
        const Glyph *g = &g_fonts[f].g[c - 32];
        if (c != ' ') quad_uv(floorf(x), floorf(y), floorf(x) + g->w, floorf(y) + g->h, g->u0, g->v0, g->u1, g->v1, col);
        x += g->adv;
    }
    return x;
}
/* text cut with "..." to fit */
static void text_fit(int f, float x, float y, float maxW, const wchar_t *s, Col col)
{
    if (text_w(f, s) <= maxW) { text(f, x, y, s, col); return; }
    wchar_t buf[256]; size_t n = wcslen(s); if (n > 250) n = 250;
    wcsncpy(buf, s, n); buf[n] = 0;
    while (n > 0) { buf[n] = 0; wcscat(buf, L"..."); if (text_w(f, buf) <= maxW) break; buf[--n] = 0; }
    text(f, x, y, buf, col);
}
/* word-wrapped text; returns the height used */
static float text_wrap(int f, float x, float y, float maxW, const wchar_t *s, Col col, int maxLines)
{
    float lh = (float)g_fonts[f].lineH;
    int lines = 0;
    const wchar_t *p = s;
    while (*p && lines < maxLines) {
        const wchar_t *lineStart = p, *lastSpace = NULL;
        float w = 0;
        const wchar_t *q = p;
        while (*q && *q != L'\n') {
            int c = glyph_of(*q);
            float cw = g_fonts[f].g[c - 32].adv;
            if (w + cw > maxW && q > lineStart) break;
            if (*q == L' ') lastSpace = q;
            w += cw; q++;
        }
        const wchar_t *end = (*q && *q != L'\n' && lastSpace) ? lastSpace : q;
        wchar_t buf[512]; size_t n = (size_t)(end - lineStart); if (n > 511) n = 511;
        wcsncpy(buf, lineStart, n); buf[n] = 0;
        text(f, x, y + lines * lh, buf, col);
        lines++;
        p = end;
        while (*p == L' ') p++;
        if (*p == L'\n') p++;
    }
    return lines * lh;
}

/* ---------------------------------------------------------------- the menu */

typedef struct { int kind, index; wchar_t label[96]; wchar_t ini[MAX_PATH]; wchar_t ver[32]; int mod, own; } Tab;   /* mod: g_mods index, -2 = Hearth itself, -1 = none; own: the mod's own card (shows its tags) */
enum { TAB_INFO, TAB_PAGE, TAB_FILE, TAB_PANEL, TAB_KEYS };
static Tab g_tabs[PAGE_MAX + PANEL_MAX + MOD_MAX + 2];
static int g_tabN, g_tab;
static double g_val[SET_MAX];
/* 0.9.33: what the open page last saw of the mod's own values (so a change the mod makes shows at once), each
   switch's knob position (it slides) and when a row was last changed by the mod (it flashes) */
static double g_seenVal[SET_MAX]; static float g_knob[SET_MAX]; static ULONGLONG g_flashAt[SET_MAX];
static int g_valPage = -1, g_dirty, g_focusRow = -1, g_dragRow = -1;
static wchar_t g_status[160];
static ULONGLONG g_statusUntil;

/* Keybinds tab: which key is waiting to be bound (page -1 = Hearth's menu key) */
static volatile LONG g_capResult;    /* from the window: 0x10000 | value = bound, 0x20000 = cancelled */
static int g_capPage = -2, g_capIndex, g_keysHover = -2, g_keysHoverIdx;

static int page_has_other(const Page *p)
{
    for (uint32_t i = 0; i < p->count; i++) if (p->type[i] != SET_KEY) return 1;
    return 0;
}
static int first_plain_row(const Page *p)
{
    for (uint32_t i = 0; i < p->count; i++) if (p->type[i] != SET_KEY) return (int)i;
    return -1;
}

static void set_status(const wchar_t *s) { wcsncpy(g_status, s, 159); g_status[159] = 0; g_statusUntil = GetTickCount64() + 4000; }

/* Tabs after the fixed ones are listed by name (0.9.8+): a mod's pages and tabs end up together. */
static int tab_cmp(const void *a, const void *b) { return _wcsicmp(((const Tab *)a)->label, ((const Tab *)b)->label); }
static void build_tabs(void)
{
    int oldKind = g_tabN > 0 && g_tab < g_tabN ? g_tabs[g_tab].kind : -1, oldIndex = oldKind >= 0 ? g_tabs[g_tab].index : -1;
    g_tabN = 0;
    Tab *t = &g_tabs[g_tabN++]; t->kind = TAB_INFO; wcscpy(t->label, L"Mods");
    t = &g_tabs[g_tabN++]; t->kind = TAB_KEYS; wcscpy(t->label, L"Keybinds");
    AcquireSRWLockShared(&g_pagesLock);
    for (int i = 0; i < PAGE_MAX; i++) if (g_pages[i].used && page_has_other(&g_pages[i])) {
        t = &g_tabs[g_tabN++]; t->kind = TAB_PAGE; t->index = i; wcsncpy(t->label, g_pages[i].title, 95); t->label[95] = 0;
    }
    AcquireSRWLockShared(&g_panelLock);
    for (int i = 0; i < PANEL_MAX; i++) if (g_panels[i].used && !g_panels[i].screen) {
        t = &g_tabs[g_tabN++]; t->kind = TAB_PANEL; t->index = i; wcsncpy(t->label, g_panels[i].title, 95); t->label[95] = 0;
    }
    ReleaseSRWLockShared(&g_panelLock);
    for (int m = 0; m < g_modCount; m++) {
        if (!g_mods[m].loaded) continue;
        int has = 0;
        for (int i = 0; i < PAGE_MAX; i++) if (g_pages[i].used && (!_wcsicmp(g_pages[i].owner, g_mods[m].id) || !_wcsicmp(g_pages[i].id, g_mods[m].id))) has = 1;
        for (int i = 0; i < PANEL_MAX; i++) if (g_panels[i].used && !_wcsicmp(g_panels[i].owner, g_mods[m].id)) has = 1;
        if (has) continue;
        wchar_t ini[MAX_PATH];
        _snwprintf(ini, MAX_PATH - 1, L"%ls\\%ls\\%ls.ini", g_cfgRoot, g_mods[m].id, g_mods[m].id); ini[MAX_PATH - 1] = 0;
        if (GetFileAttributesW(ini) == INVALID_FILE_ATTRIBUTES) continue;
        t = &g_tabs[g_tabN++]; t->kind = TAB_FILE; t->index = m; wcsncpy(t->label, g_mods[m].name, 95); t->label[95] = 0; wcscpy(t->ini, ini);
    }
    ReleaseSRWLockShared(&g_pagesLock);
    int first = 2;                                     /* Mods, Keybinds */
    if (g_tabN > first && g_tabs[first].kind == TAB_PAGE && !wcscmp(g_tabs[first].label, L"Hearth Loader")) first++;
    AcquireSRWLockShared(&g_pagesLock); AcquireSRWLockShared(&g_panelLock);
    for (int i = 0; i < g_tabN; i++) {                 /* 0.9.31: the version under each mod's name in the sidebar */
        Tab *tb = &g_tabs[i]; const wchar_t *owner = NULL, *pid = NULL;
        tb->ver[0] = 0; tb->mod = -1;
        if (tb->kind == TAB_PAGE) { owner = g_pages[tb->index].owner; pid = g_pages[tb->index].id; }
        else if (tb->kind == TAB_PANEL) owner = g_panels[tb->index].owner;
        else if (tb->kind == TAB_FILE) { wcsncpy(tb->ver, g_mods[tb->index].version, 31); tb->ver[31] = 0; tb->mod = tb->index; continue; }
        else continue;
        if (pid && !wcscmp(pid, L"HearthLoader")) { wcsncpy(tb->ver, HEARTH_VERSION, 31); tb->ver[31] = 0; tb->mod = -2; continue; }
        /* 0.9.31: the card belongs to the mod that registered it (its state and tags); its version is, in order:
           the version the page sent (HearthPageV1.modVersion), the version of the installed mod the page is named
           after (a copy built into another mod - the Delve's Durability, say), else its mod's own version */
        int om = -1, pm = -1;
        for (int m = 0; m < g_modCount; m++) {
            if (om < 0 && owner && owner[0] && !_wcsicmp(owner, g_mods[m].id)) om = m;
            if (pm < 0 && pid && pid[0] && !_wcsicmp(pid, g_mods[m].id)) pm = m;
        }
        tb->mod = om >= 0 ? om : pm;
        const wchar_t *v = tb->kind == TAB_PAGE && g_pages[tb->index].modVer[0] ? g_pages[tb->index].modVer
                         : pm >= 0 ? g_mods[pm].version : om >= 0 ? g_mods[om].version : L"";
        wcsncpy(tb->ver, v, 31); tb->ver[31] = 0;
    }
    ReleaseSRWLockShared(&g_panelLock); ReleaseSRWLockShared(&g_pagesLock);
    /* 0.9.31: a mod's tags go on its own card only - not on the pages of mods built into it (the Delve's Durability,
       Enemies, ...). Its own card: the page named after it (its id or its name), else its first card. */
    for (int i = 0; i < g_tabN; i++) {
        Tab *tb = &g_tabs[i]; tb->own = 0;
        if (tb->mod < 0 || tb->mod >= g_modCount) continue;
        const ModInfo *m = &g_mods[tb->mod];
        if (tb->kind == TAB_FILE || !_wcsicmp(tb->label, m->name) || !_wcsicmp(tb->label, m->id)
            || (tb->kind == TAB_PAGE && !_wcsicmp(g_pages[tb->index].id, m->id))) tb->own = 1;
    }
    for (int m = 0; m < g_modCount; m++) {
        int has = 0, firstT = -1;
        for (int i = 0; i < g_tabN; i++) if (g_tabs[i].mod == m) { if (g_tabs[i].own) has = 1; if (firstT < 0) firstT = i; }
        if (!has && firstT >= 0) g_tabs[firstT].own = 1;
    }
    if (g_tabN - first > 1) qsort(&g_tabs[first], (size_t)(g_tabN - first), sizeof(Tab), tab_cmp);
    if (oldKind >= 0)                                   /* keep the same tab selected */
        for (int i = 0; i < g_tabN; i++) if (g_tabs[i].kind == oldKind && (oldKind == TAB_INFO || oldKind == TAB_KEYS || g_tabs[i].index == oldIndex)) { g_tab = i; break; }
    if (g_tab >= g_tabN) g_tab = 0;
}

static void load_values(int pi)
{
    AcquireSRWLockShared(&g_pagesLock);
    memcpy(g_val, g_pages[pi].val, sizeof g_val);
    ReleaseSRWLockShared(&g_pagesLock);
    memcpy(g_seenVal, g_val, sizeof g_seenVal);
    for (int i = 0; i < SET_MAX; i++) { g_knob[i] = g_val[i] >= 0.5 ? 1.f : 0.f; g_flashAt[i] = 0; }
    g_valPage = pi; g_dirty = 0; g_focusRow = first_plain_row(&g_pages[pi]);
}

static void apply_page(void);
static void select_tab(int t)
{
    if (t < 0 || t >= g_tabN) return;
    if (g_dirty && g_valPage >= 0) apply_page();       /* never lose a change */
    g_tab = t;
    g_navItem = 0; g_navListEdit = 0;
    g_capPage = -2; InterlockedExchange(&g_keyCapture, 0);
    if (g_tabs[t].kind == TAB_PAGE) load_values(g_tabs[t].index);
    else { g_valPage = -1; g_focusRow = -1; }
}

static double snap(int pi, int i, double v)
{
    const Page *p = &g_pages[pi];
    if (v < p->min[i]) v = p->min[i];
    if (v > p->max[i]) v = p->max[i];
    if (p->step[i] > 0 && p->type[i] != SET_BOOL) v = p->min[i] + floor((v - p->min[i]) / p->step[i] + 0.5) * p->step[i];
    if (p->type[i] == SET_INT) v = floor(v + 0.5);
    if (v > p->max[i]) v = p->max[i];
    return v;
}

static void fmt(int pi, int i, double v, wchar_t out[48])
{
    if (g_pages[pi].type[i] == SET_FLOAT) _snwprintf(out, 47, L"%.3g", v); else _snwprintf(out, 47, L"%d", (int)v);
    out[47] = 0;
}

/* input for this frame */
typedef struct { float mx, my; int down, pressed, released; int wheel; LONG keys[64]; int nkeys; int rdown, rpressed; } Input;
/* "no mouse here": draws a control without letting it react (e.g. rows scrolled out of the visible area) */
static const Input g_noInput = { -1e9f, -1e9f, 0, 0, 0, 0, { 0 }, 0, 0, 0 };
/* a row greyed out until the switch it needs is on (by the values being edited) */
#define ROW_OFF(p, i) ((p)->needs[i] >= 0 && ((p)->needsOff[i] ? g_val[(p)->needs[i]] >= 0.5 : g_val[(p)->needs[i]] < 0.5))
/* 0.9.33: the mod's reason a row is locked - its own "locked:" text for a switch that locks itself, or that of the
   locked switch a row needs (turning that one on isn't up to the player either); NULL = none given */
static const wchar_t *lock_reason(const Page *p, int i)
{
    int j = p->needs[i];
    if (j < 0) return NULL;
    if (j == i) return p->lockWhy[i][0] ? p->lockWhy[i] : NULL;
    if (p->needs[j] == j && ROW_OFF(p, j) && p->lockWhy[j][0]) return p->lockWhy[j];
    return NULL;
}
/* clicks follow the same clip as drawing, so rows scrolled out of view can't be pressed */
static int hit(const Input *in, float x0, float y0, float x1, float y1)
{
    return in->mx >= x0 && in->mx < x1 && in->my >= y0 && in->my < y1 &&
           in->mx >= g_clipX0 && in->mx < g_clipX1 && in->my >= g_clipY0 && in->my < g_clipY1;
}

static int button(const Input *in, float x0, float y0, float x1, float y1, const wchar_t *label, int primary, int enabled)
{
    int over = enabled && hit(in, x0, y0, x1, y1), down = over && in->down;
    if (!enabled) rect(x0, y0, x1, y1, C(COL_PANEL2, 0.6f));
    else button_face(x0, y0, x1, y1, over, down, primary);
    frame(x0, y0, x1, y1, 1, C(primary ? 0xF0C878 : over ? COL_GOLD : COL_GOLD_DIM, enabled ? 1 : 0.4f));
    float tw = text_w(F_BODY, label), dy = down ? g_scale : 0;
    text(F_BODY, (x0 + x1 - tw) / 2, (y0 + y1 - g_fonts[F_BODY].lineH) / 2 + dy,
         label, primary && enabled ? C(0x1A120A, 1) : C(COL_TEXT, enabled ? 1 : 0.4f));
    return over && in->pressed;
}

/* ---- 0.9.31: tags and folders ---------------------------------------------------------------- */
/* tag i of a "A, B; C" list (trimmed); 0 when there is no tag i */
static int tag_at(const wchar_t *tags, int i, wchar_t *out, int cap)
{
    int k = 0; const wchar_t *p = tags;
    while (p && *p) {
        while (*p == L' ' || *p == L'\t' || *p == L',' || *p == L';') p++;
        if (!*p) break;
        const wchar_t *e = p; while (*e && *e != L',' && *e != L';') e++;
        const wchar_t *t = e; while (t > p && (t[-1] == L' ' || t[-1] == L'\t')) t--;
        if (k == i) { int n = (int)(t - p); if (n > cap - 1) n = cap - 1; wmemcpy(out, p, (size_t)n); out[n] = 0; return n > 0; }
        k++; p = e;
    }
    return 0;
}
/* a tag without the filter row's count, e.g. "Experimental (2)" -> "Experimental" */
static void tag_base(const wchar_t *t, wchar_t *out, int cap)
{
    int n = (int)wcslen(t); if (n > cap - 1) n = cap - 1;
    wmemcpy(out, t, (size_t)n); out[n] = 0;
    if (n > 3 && out[n - 1] == L')') {
        int k = n - 2; while (k > 0 && out[k] >= L'0' && out[k] <= L'9') k--;
        if (k < n - 2 && k >= 1 && out[k] == L'(' && out[k - 1] == L' ') out[k - 1] = 0;
    }
}
static int tag_is(const wchar_t *t, const wchar_t *name) { wchar_t b[96]; tag_base(t, b, 96); return !_wcsicmp(b, name); }
static int tag_is_warning(const wchar_t *t) { return tag_is(t, L"Experimental"); }   /* red */
static int tag_is_notice(const wchar_t *t)  { return tag_is(t, L"Early Access"); }   /* amber */
static int mod_has_tag(const ModInfo *m, const wchar_t *tag)
{
    wchar_t t[64];
    for (int i = 0; tag_at(m->tags, i, t, 64); i++) if (!_wcsicmp(t, tag)) return 1;
    return 0;
}
/* 0.9.31: what each kind of tag means - shown as a tooltip over the chip */
static const Input *g_tipIn;            /* this frame's input (set by draw_menu), for hovering chips */
static wchar_t g_tip[240]; static float g_tipX, g_tipY;
static const wchar_t *tag_desc(const wchar_t *t)
{
    static const struct { const wchar_t *tag, *desc; } k[] = {
        { L"Experimental", L"Experimental: still being worked on. Expect rough edges, and things may change." },
        { L"Early Access", L"Early Access: playable, but still growing. New parts are added over time, and things may change between versions." },
    };
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) if (tag_is(t, k[i].tag)) return k[i].desc;
    return NULL;
}
static void tag_tip(const wchar_t *t, float x, float y1)
{
    const wchar_t *d = tag_desc(t);
    wchar_t own[240];
    if (!d) {                           /* a tag the loader doesn't know: the mod's author made it up (shown in full here) */
        wchar_t base[96]; tag_base(t, base, 96);
        _snwprintf(own, 239, L"%ls: a label from the mod's author.", base); own[239] = 0; d = own;
    }
    wcsncpy(g_tip, d, 239); g_tip[239] = 0; g_tipX = x; g_tipY = y1;
}
static void draw_tip(float W, float H)
{
    if (!g_tip[0]) return;
    float s = g_scale, maxW = 340 * s, pad = 9 * s;
    float tw = fminf(text_w(F_SMALL, g_tip), maxW), lines = 1;
    if (text_w(F_SMALL, g_tip) > maxW) lines = ceilf(text_w(F_SMALL, g_tip) / maxW) + 1;
    float w = tw + 2 * pad, h = lines * g_fonts[F_SMALL].lineH + 2 * pad;
    float x = g_tipX, y = g_tipY + 6 * s;
    if (x + w > W - 4 * s) x = W - 4 * s - w;
    if (y + h > H - 4 * s) y = g_tipY - h - 30 * s;
    if (x < 4 * s) x = 4 * s;
    rect(x + 3 * s, y + 3 * s, x + w + 3 * s, y + h + 3 * s, C(0x000000, 0.35f));      /* shadow */
    rect_v(x, y, x + w, y + h, C(0x2A2218, 0.97f), C(0x18130E, 0.97f));
    frame(x, y, x + w, y + h, 1, C(COL_GOLD, 0.9f));
    text_wrap(F_SMALL, x + pad, y + pad, tw + 1, g_tip, C(COL_TEXT, 1), 6);
}

/* one tag chip; returns its width. sel: drawn as picked (the filter row) */
static float tag_chip_w(int f, const wchar_t *t, float maxW)   /* a chip's width: its text, but no more than maxW */
{
    float w = text_w(f, t) + 12 * g_scale;
    return maxW > 0 && w > maxW ? maxW : w;
}
static float tag_chip(int f, float x, float y, const wchar_t *t, int sel, int over, float maxW)
{
    float s = g_scale, padX = 6 * s, h = g_fonts[f].lineH + 2 * s, w = tag_chip_w(f, t, maxW);
    int warn = tag_is_warning(t), note = !warn && tag_is_notice(t);
    uint32_t bg;
    uint32_t bd = warn ? 0xC0633F : note ? 0xC9993A : sel ? COL_ACCENT : COL_GOLD_DIM;
    if (g_tipIn && hit(g_tipIn, x, y, x + w, y + h)) { over = 1; tag_tip(t, g_tipIn->mx, y + h); }
    if (warn)      bg = sel ? 0x8A3A26 : over ? 0x5E2B1F : 0x4A2219;
    else if (note) bg = sel ? 0x7A5C22 : over ? 0x54411C : 0x3E3016;
    else           bg = sel ? 0x4A3E2B : over ? 0x3A3124 : 0x262017;
    float a = (warn || note) && !sel && !over ? 0.62f : 1;    /* 0.9.31: the two tags are a bit see-through (solid when hovered or picked) */
    rect(x, y, x + w, y + h, C(bg, a * (warn || note ? 0.85f : 1)));
    frame(x, y, x + w, y + h, 1, C(bd, (sel || warn || note || over ? 1 : 0.7f) * a));
    text_fit(f, x + padX, y + 1 * s, w - 2 * padX + 1, t, C(warn ? 0xF0A080 : note ? 0xF0CF7C : sel ? COL_TEXT : COL_TEXT_DIM, a < 1 ? 0.8f : 1));
    return w;
}
/* 0.9.31: a mod's tags, wrapping onto more lines when they don't fit before maxX (never dropped) */
static float tag_step(int f) { return g_fonts[f].lineH + 2 * g_scale + 4 * g_scale; }   /* one line of chips */
static int tag_lines(int f, float width, const wchar_t *tags)    /* how many lines the tags need in this width (0: none) */
{
    float s = g_scale, x = 0; int lines = 0; wchar_t t[64];
    for (int i = 0; tag_at(tags, i, t, 64); i++) {
        float w = tag_chip_w(f, t, width);
        if (!lines) lines = 1;
        else if (x > 0 && x + w > width) { lines++; x = 0; }
        x += w + 5 * s;
    }
    return lines;
}
static int tag_row(int f, float x, float y, float maxX, const wchar_t *tags)   /* returns the lines used */
{
    float s = g_scale, x0 = x; int lines = 0; wchar_t t[64];
    for (int i = 0; tag_at(tags, i, t, 64); i++) {
        float w = tag_chip_w(f, t, maxX - x0);
        if (!lines) lines = 1;
        else if (x > x0 && x + w > maxX) { lines++; x = x0; y += tag_step(f); }
        x += tag_chip(f, x, y, t, 0, 0, maxX - x0) + 5 * s;
    }
    return lines;
}
/* the mod's own folder (HearthLoader\Config\<id> - its settings and data); if it has none, the Mods folder with its DLL picked */
static void open_mod_folder(int m)
{
    if (m < 0 || m >= g_modCount) return;
    wchar_t dir[MAX_PATH]; _snwprintf(dir, MAX_PATH - 1, L"%ls\\%ls", g_cfgRoot, g_mods[m].id); dir[MAX_PATH - 1] = 0;
    DWORD a = GetFileAttributesW(dir);
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) {
        ShellExecuteW(NULL, L"open", dir, NULL, NULL, SW_SHOWNORMAL);
        set_status(L"Opened its folder (its settings and data).");
    } else {
        wchar_t arg[MAX_PATH + 16]; _snwprintf(arg, MAX_PATH + 15, L"/select,\"%ls\"", g_mods[m].dll); arg[MAX_PATH + 15] = 0;
        ShellExecuteW(NULL, L"open", L"explorer.exe", arg, NULL, SW_SHOWNORMAL);
        set_status(L"It has no folder of its own yet - opened the Mods folder instead.");
    }
}
static void open_hearth_log(void)
{
    if (g_logPath[0]) { ShellExecuteW(NULL, L"open", L"notepad.exe", g_logPath, NULL, SW_SHOWNORMAL); set_status(L"Opened this run's log."); }
    else set_status(L"There's no log file for this run.");
}
static void open_hearth_folder(void)
{
    ShellExecuteW(NULL, L"open", g_hearthDir, NULL, NULL, SW_SHOWNORMAL);
    set_status(L"Opened Hearth's folder (Config, Logs and Mods).");
}
/* 0.9.31: links. ColtonDev's mods link to his pages unless a mod names its own ([Mod] NexusUrl= / ModHoldUrl=). */
#define HEARTH_GITHUB_URL  L"https://github.com/cmfyanon12/Hearth_Loader"
#define COLTON_NEXUS_URL   L"https://www.nexusmods.com/profile/ColtonDev/mods?gameId=3497"
#if !HEARTH_NEXUS
#define COLTON_MODHOLD_URL L"https://modholdmods.com/g/exanima/mods"
#endif
static void open_url(const wchar_t *url)
{
    if (!url || wcsncmp(url, L"https://", 8)) { set_status(L"That link isn't a web address."); return; }
    ShellExecuteW(NULL, L"open", url, NULL, NULL, SW_SHOWNORMAL);
    set_status(L"Opened in your web browser.");
}
static const wchar_t *mod_link(const ModInfo *m, int nexus)
{
#if HEARTH_NEXUS
    if (!nexus) return NULL;                       /* the Nexus build has no ModHold button */
    if (m->nexusUrl[0]) return m->nexusUrl;
    if (!_wcsicmp(m->author, L"ColtonDev")) return COLTON_NEXUS_URL;
    return NULL;
#else
    const wchar_t *own = nexus ? m->nexusUrl : m->modholdUrl;
    if (own[0]) return own;
    if (!_wcsicmp(m->author, L"ColtonDev")) return nexus ? COLTON_NEXUS_URL : COLTON_MODHOLD_URL;
    return NULL;
#endif
}
/* GitHub's cat, simplified: a light disc with the cat's head, ears and tail in the button's colour */
static void github_icon(float cx, float cy, float r, uint32_t bgCol)
{
    disc(cx, cy, r, C(COL_TEXT, 1));
    Col d = C(bgCol, 1);
    disc(cx, cy - 0.05f * r, 0.50f * r, d);                                              /* head */
    tri(cx - 0.48f * r, cy - 0.20f * r, cx - 0.42f * r, cy - 0.66f * r, cx - 0.12f * r, cy - 0.42f * r, d);   /* ears */
    tri(cx + 0.48f * r, cy - 0.20f * r, cx + 0.42f * r, cy - 0.66f * r, cx + 0.12f * r, cy - 0.42f * r, d);
    rect(cx - 0.20f * r, cy + 0.30f * r, cx + 0.20f * r, cy + 0.92f * r, d);             /* neck */
    line(cx - 0.20f * r, cy + 0.55f * r, cx - 0.62f * r, cy + 0.40f * r, 0.12f * r, d);  /* tail */
}

/* a small button at the right end of a page's title line; returns 1 when clicked */
static int head_button_ex(const Input *in, float *xRight, float y, const wchar_t *label, int icon)
{
    float s = g_scale, h = g_fonts[F_HEAD].lineH - 2 * s, iw = icon ? h * 0.62f + 6 * s : 0;
    float w = text_w(F_SMALL, label) + 24 * s + iw;
    float x1 = *xRight, x0 = x1 - w;
    int over = hit(in, x0, y, x1, y + h), down = over && in->down;
    uint32_t bg = down ? 0x332A1E : over ? 0x4C4130 : 0x3B3022;          /* the face's middle colour (the icon's cut-outs) */
    button_face(x0, y, x1, y + h, over, down, 0);
    frame(x0, y, x1, y + h, 1, C(over ? COL_GOLD : COL_GOLD_DIM, 1));
    float dy = down ? s : 0;
    if (icon == 1) github_icon(x0 + 12 * s + h * 0.31f, y + h / 2 + dy, h * 0.31f, bg);
    text(F_SMALL, x0 + 12 * s + iw, y + (h - g_fonts[F_SMALL].lineH) / 2 + dy, label, C(COL_TEXT, 1));
    *xRight = x0 - 8 * s;
    return over && in->pressed;
}
static int head_button(const Input *in, float *xRight, float y, const wchar_t *label) { return head_button_ex(in, xRight, y, label, 0); }
/* a mod's link buttons (left of the others on its title line) */
static void mod_link_buttons(const Input *in, float *xr, float y, int mi)
{
    if (mi < 0 || mi >= g_modCount) return;
    const wchar_t *nx = mod_link(&g_mods[mi], 1);
    if (nx && head_button(in, xr, y, L"Nexus")) open_url(nx);
#if !HEARTH_NEXUS
    const wchar_t *mh = mod_link(&g_mods[mi], 0);
    if (mh && head_button(in, xr, y, L"ModHold")) open_url(mh);
#endif
}

/* 0.9.31: mod cards (the sidebar and the Mods tab) - a parchment card with a thin gold edge; mods get a strip down the
   left in their state's colour (running, off, didn't start). sel: picked (brighter edge); over: under the mouse. */
static uint32_t mod_state_col(const ModInfo *m)
{
    if (m->loaded) return mod_wanted_on(m->id) ? 0x7DA85B : COL_ACCENT;   /* running / off after restart */
    if (m->replacedBy[0] || m->offAtStart) return 0x5E5444;               /* off */
    return COL_RED;                                                       /* didn't start */
}
static void mod_card(float x0, float y0, float x1, float y1, int sel, int over, int stripe, uint32_t stripeCol)
{
    float s = g_scale;
    if (sel) for (int k = 1; k <= 3; k++)                                                    /* a soft gold glow round the picked card */
        frame(x0 - k * s, y0 - k * s, x1 + k * s, y1 + k * s, s, C(COL_GOLD, 0.16f / k));
    rect_v(x0, y0, x1, y1, C(sel ? 0x43382A : over ? 0x352C20 : 0x2B241A, 1), C(sel ? 0x33291D : over ? 0x292118 : 0x201A13, 1));
    rect(x0 + 1, y0 + 1, x1 - 1, y0 + 2 * s, C(0xFFF0D0, sel ? 0.08f : 0.04f));           /* a faint light along the top */
    frame(x0, y0, x1, y1, sel ? fmaxf(1.5f, 1.5f * s) : 1, C(sel ? COL_GOLD : COL_GOLD_DIM, sel ? 1 : over ? 0.8f : 0.5f));
    if (stripe) rect_v(x0 + 1, y0 + 1, x0 + 4 * s, y1 - 1, C(stripeCol, sel ? 1 : 0.9f), C(stripeCol, sel ? 0.75f : 0.6f));
}

static void apply_page(void)
{
    if (g_valPage < 0) return;
    int keep = g_focusRow;
    int rc = settings_commit((uint32_t)g_valPage + 1, g_val, g_pages[g_valPage].count);
    load_values(g_valPage);
    g_focusRow = keep;
    set_status(rc == 0 ? L"Saved." : L"Could not save these settings.");
    hlog(L"[Settings] Page \"%ls\" %ls from the menu.", g_pages[g_valPage].title, rc == 0 ? L"saved" : L"NOT saved");
}

/* ---------------------------------------------------------------- controls for mod panels */
struct HearthUiCtx {
    float x0, x1, y, y1;          /* content area; y = next row */
    float rowY, rowH, lineX;      /* current row, for SameLine */
    int sameLine, keysTaken;
    int nSlider, wheelUsed;       /* slider ordinal this frame; the mod's content used the wheel */
    int nCanvas;                  /* canvas ordinal this frame */
    int nNav, navFound;           /* controls the highlight can land on; the highlighted one was drawn */
    float navY0, navY1;           /* where it was drawn (to scroll it into view) */
    const Input *in;
    Panel *panel;
    wchar_t help[600];
};
static float g_s(void) { return g_scale; }

/* places an item w x h; full = take the rest of the line */
static void ui_place(HearthUiCtx *c, float w, float h, int full, float *x, float *y, float *wOut)
{
    float s = g_s();
    if (c->sameLine && c->rowH > 0) { *x = c->lineX + 10 * s; *y = c->rowY; if (h > c->rowH) c->rowH = h; }
    else { *x = c->x0; *y = c->y; c->rowY = *y; c->rowH = h; }
    if (full || *x + w > c->x1) w = c->x1 - *x;
    if (w < 0) w = 0;
    *wOut = w;
    c->lineX = *x + w;
    c->y = c->rowY + c->rowH + 8 * s;
    c->sameLine = 0;
}

/* A control the highlight can land on: returns 1 (and draws the highlight) if it's this one. */
static int nav_here(HearthUiCtx *c, float x0, float y0, float x1, float y1)
{
    int me = c->nNav++;
    if (!g_navOn || g_navZone != 1 || g_inScreen || me != g_navItem) return 0;
    float s = g_s();
    frame(x0 - 3 * s, y0 - 3 * s, x1 + 3 * s, y1 + 3 * s, (g_navListEdit ? 3 : 2) * s, C(0xF0C060, 1));
    c->navY0 = y0; c->navY1 = y1; c->navFound = 1;
    return 1;
}

static void ui_text_fn(HearthUiCtx *c, const wchar_t *text, int style)
{
    if (!c || !text) return;
    int f = style == HEARTH_TEXT_HEADING ? F_HEAD : F_BODY;
    Col col = style == HEARTH_TEXT_DIM ? C(COL_TEXT_DIM, 1) : style == HEARTH_TEXT_ACCENT ? C(COL_ACCENT, 1) :
              style == HEARTH_TEXT_WARNING ? C(0xE05A4A, 1) : C(COL_TEXT, 1);
    float s = g_s(), x, y, w;
    if (c->sameLine && c->rowH > 0) {
        float tw = text_w(f, text);
        ui_place(c, tw, (float)g_fonts[f].lineH, 0, &x, &y, &w);
        text_fit(f, x, y + (c->rowH - g_fonts[f].lineH) / 2, w, text, col);
        return;
    }
    /* measure wrapped height by drawing into the clip-free path once */
    x = c->x0; y = c->y;
    float h = text_wrap(f, x, y, c->x1 - c->x0, text, col, 12);
    c->rowY = y; c->rowH = h; c->lineX = c->x1; c->sameLine = 0;
    c->y = y + h + 6 * s;
}

static int ui_button_fn(HearthUiCtx *c, const wchar_t *label, int primary, int enabled)
{
    if (!c || !label) return 0;
    float s = g_s(), x, y, w;
    ui_place(c, text_w(F_BODY, label) + 40 * s, 36 * s, 0, &x, &y, &w);
    int r = button(c->in, x, y, x + w, y + 36 * s, label, primary, enabled);
    if (enabled && nav_here(c, x, y, x + w, y + 36 * s) && g_nav[NAV_OK]) { g_nav[NAV_OK] = 0; r = 1; }
    return r;
}

static int ui_choice_fn(HearthUiCtx *c, const wchar_t *const *opts, int count, int *sel)
{
    if (!c || !opts || count <= 0 || !sel) return 0;
    float s = g_s(), x, y, w, h = 34 * s;
    ui_place(c, 0, h, 1, &x, &y, &w);
    float seg = w / count;
    int changed = 0;
    for (int i = 0; i < count; i++) {
        float a = x + seg * i, b = x + seg * (i + 1) - (i < count - 1 ? 4 * s : 0);
        int on = *sel == i, over = hit(c->in, a, y, b, y + h);
        rect(a, y, b, y + h, on ? C(0x4A3E2B, 1) : over ? C(0x3A3124, 1) : C(0x262017, 1));
        frame(a, y, b, y + h, 1, C(on ? COL_ACCENT : COL_GOLD_DIM, 1));
        text_fit(F_SMALL, a + 10 * s, y + (h - g_fonts[F_SMALL].lineH) / 2, b - a - 20 * s, opts[i], on ? C(COL_TEXT, 1) : C(COL_TEXT_DIM, 1));
        if (over && c->in->pressed && !on) { *sel = i; changed = 1; }
    }
    if (nav_here(c, x, y, x + w, y + h)) {
        int old = *sel;
        if (g_nav[NAV_LEFT])  { *sel = *sel > 0 ? *sel - 1 : 0; g_nav[NAV_LEFT] = 0; }
        if (g_nav[NAV_RIGHT]) { *sel = *sel < count - 1 ? *sel + 1 : count - 1; g_nav[NAV_RIGHT] = 0; }
        if (g_nav[NAV_OK])    { *sel = (*sel + 1) % count; g_nav[NAV_OK] = 0; }
        if (*sel != old) changed = 1;
    }
    return changed;
}

static int ui_search_fn(HearthUiCtx *c, wchar_t *buf, int cap, const wchar_t *placeholder)
{
    if (!c || !buf || cap < 2) return 0;
    float s = g_s(), x, y, w, h = 36 * s;
    ui_place(c, 0, h, 1, &x, &y, &w);
    int changed = 0;
    if (!c->keysTaken) {           /* the first search box on screen gets the typing */
        c->keysTaken = 1;
        for (int i = 0; i < c->in->nkeys; i++) {
            LONG k = c->in->keys[i];
            size_t n = wcslen(buf);
            if (k == 8) { if (n) { buf[n - 1] = 0; changed = 1; } }
            else if (k == 0x7F || k == (0xE000 | VK_DELETE)) { if (n) { buf[0] = 0; changed = 1; } }
            else if (k >= 32 && k < 0xE000 && (int)n < cap - 1) { buf[n] = (wchar_t)k; buf[n + 1] = 0; changed = 1; }
        }
    }
    rect(x, y, x + w, y + h, C(0x1E1912, 1));
    frame(x, y, x + w, y + h, 1, C(COL_ACCENT, 1));
    float ty = y + (h - g_fonts[F_BODY].lineH) / 2;
    if (buf[0]) {
        float ex = x + 12 * s + text_w(F_BODY, buf);
        text_fit(F_BODY, x + 12 * s, ty, w - 24 * s, buf, C(COL_TEXT, 1));
        if ((GetTickCount64() / 500) % 2 && ex < x + w - 10 * s) rect(ex + 1, ty + 2 * s, ex + 3, ty + g_fonts[F_BODY].lineH - 2 * s, C(COL_TEXT, 1));
    } else {
        if ((GetTickCount64() / 500) % 2) rect(x + 12 * s, ty + 2 * s, x + 12 * s + 2, ty + g_fonts[F_BODY].lineH - 2 * s, C(COL_TEXT, 1));
        if (placeholder) text_fit(F_BODY, x + 18 * s, ty, w - 30 * s, placeholder, C(COL_TEXT_DIM, 0.8f));
    }
    return changed;
}

static int ui_list_fn(HearthUiCtx *c, int rows, HearthRowTextFn rowText, void *user, int *sel, int spaceBelow)
{
    if (!c || !rowText || !sel) return 0;
    float s = g_s(), x = c->x0, y = c->y, w = c->x1 - c->x0;
    float h = c->y1 - y - spaceBelow * s;
    if (h < 60 * s) h = 60 * s;
    c->rowY = y; c->rowH = h; c->lineX = c->x1; c->sameLine = 0; c->y = y + h + 8 * s;
    rect(x, y, x + w, y + h, C(0x1E1912, 0.95f));
    frame(x, y, x + w, y + h, 1, C(COL_GOLD_DIM, 0.9f));
    float rh = g_fonts[F_BODY].lineH + 10 * s, inner = h - 8 * s;
    int visible = (int)(inner / rh); if (visible < 1) visible = 1;
    int *scroll = &c->panel->scroll, activated = 0;
    if (*sel >= rows) *sel = rows - 1;
    /* keyboard: up/down/page/home/end move, Enter activates */
    for (int i = 0; i < c->in->nkeys; i++) {
        LONG k = c->in->keys[i];
        int old = *sel;
        if (k == (0xE000 | VK_DOWN)) *sel = *sel < 0 ? 0 : *sel + 1;
        else if (k == (0xE000 | VK_UP)) *sel = *sel <= 0 ? 0 : *sel - 1;
        else if (k == (0xE000 | VK_NEXT)) *sel += visible;
        else if (k == (0xE000 | VK_PRIOR)) *sel -= visible;
        else if (k == (0xE000 | VK_HOME)) *sel = 0;
        else if (k == (0xE000 | VK_END)) *sel = rows - 1;
        else if (k == 13 && *sel >= 0 && *sel < rows) activated = 1;
        if (*sel >= rows) *sel = rows - 1;
        if (*sel < 0 && rows) *sel = old < 0 ? -1 : 0;
        if (*sel != old && *sel >= 0) {
            if (*sel < *scroll) *scroll = *sel;
            if (*sel >= *scroll + visible) *scroll = *sel - visible + 1;
        }
    }
    /* the highlight: OK steps into the list, then up/down move in it, OK opens the row, Back steps out */
    if (nav_here(c, x, y, x + w, y + h)) {
        if (!g_navListEdit) { if (g_nav[NAV_OK]) { g_navListEdit = 1; g_nav[NAV_OK] = 0; if (*sel < 0 && rows) *sel = 0; } }
        else {
            int old = *sel;
            *sel += g_nav[NAV_DOWN] - g_nav[NAV_UP]; g_nav[NAV_DOWN] = g_nav[NAV_UP] = 0;
            if (*sel >= rows) *sel = rows - 1;
            if (*sel < 0) *sel = rows ? 0 : -1;
            if (*sel != old && *sel >= 0) {
                if (*sel < *scroll) *scroll = *sel;
                if (*sel >= *scroll + visible) *scroll = *sel - visible + 1;
            }
            if (g_nav[NAV_OK] && *sel >= 0) { activated = 1; g_nav[NAV_OK] = 0; }
        }
    }
    if (hit(c->in, x, y, x + w, y + h) && c->in->wheel) { *scroll -= c->in->wheel * 3; c->wheelUsed = 1; }
    if (*scroll > rows - visible) *scroll = rows - visible;
    if (*scroll < 0) *scroll = 0;
    float sbW = rows > visible ? 10 * s : 0;
    float ox0 = g_clipX0, oy0 = g_clipY0, ox1 = g_clipX1, oy1 = g_clipY1;
    g_clipX0 = x + 1; g_clipY0 = y + 1; g_clipX1 = x + w - 1; g_clipY1 = y + h - 1;
    static ULONGLONG lastClick; static int lastRow = -1;
    for (int r = *scroll; r < rows && r - *scroll < visible; r++) {
        float ry0 = y + 4 * s + (r - *scroll) * rh, ry1 = ry0 + rh;
        int over = hit(c->in, x, ry0, x + w - sbW, ry1);
        if (r == *sel) { rect(x + 4 * s, ry0, x + w - 4 * s - sbW, ry1, C(0x4A3E2B, 1)); rect(x + 4 * s, ry0, x + 7 * s, ry1, C(COL_ACCENT, 1)); }
        else if (over) rect(x + 4 * s, ry0, x + w - 4 * s - sbW, ry1, C(0x372F22, 1));
        const wchar_t *t = rowText(user, r);
        if (t) text_fit(F_BODY, x + 14 * s, ry0 + (rh - g_fonts[F_BODY].lineH) / 2, w - 28 * s - sbW, t, r == *sel ? C(COL_TEXT, 1) : C(0xD8CCB0, 1));
        if (over && c->in->pressed) {
            ULONGLONG now = GetTickCount64();
            if (lastRow == r && now - lastClick < GetDoubleClickTime()) activated = 1;
            lastClick = now; lastRow = r; *sel = r;
        }
    }
    if (sbW > 0) {
        float tx0 = x + w - sbW - 2 * s, tx1 = x + w - 3 * s, th = h - 8 * s;
        rect(tx0, y + 4 * s, tx1, y + 4 * s + th, C(0x3D3326, 1));
        float f0 = (float)*scroll / rows, f1 = (float)(*scroll + visible) / rows;
        rect(tx0, y + 4 * s + th * f0, tx1, y + 4 * s + th * f1, C(COL_GOLD_DIM, 1));
        if (c->in->down && hit(c->in, tx0 - 4 * s, y, tx1 + 4 * s, y + h)) {
            float u = (c->in->my - y - 4 * s) / th; if (u < 0) u = 0; if (u > 1) u = 1;
            *scroll = (int)(u * rows - visible / 2.0f);
            if (*scroll > rows - visible) *scroll = rows - visible;
            if (*scroll < 0) *scroll = 0;
        }
    }
    if (!rows) text(F_BODY, x + 14 * s, y + 12 * s, L"Nothing to show.", C(COL_TEXT_DIM, 1));
    g_clipX0 = ox0; g_clipY0 = oy0; g_clipX1 = ox1; g_clipY1 = oy1;
    return activated && *sel >= 0 && *sel < rows;
}

static void ui_sameline_fn(HearthUiCtx *c) { if (c) c->sameLine = 1; }
static void ui_space_fn(HearthUiCtx *c, int px) { if (c) { c->y += px * g_s(); c->sameLine = 0; } }
static void ui_help_fn(HearthUiCtx *c, const wchar_t *t) { if (c && t) { wcsncpy(c->help, t, 599); c->help[599] = 0; } }

/* a labelled number: [label]  [-] ====o==== [+]  value
 * The bar being dragged is remembered by panel + its place on the panel, not by
 * the value's address: a mod may reuse one temporary for every row. */
static const void *g_uiDragPanel; static int g_uiDragN = -1;
static int ui_slider_fn(HearthUiCtx *c, const wchar_t *label, double *v, double mn, double mx, double step, const wchar_t *fmt)
{
    if (!c || !v || !(mx > mn)) return 0;
    float s = g_s(), x, y, w, h = 34 * s;
    ui_place(c, 0, h, 1, &x, &y, &w);
    const Input *in = c->in;
    float mid = y + h / 2, labW = w * 0.38f, bsz = 26 * s, valW = 90 * s;
    if (label) text_fit(F_BODY, x + 4 * s, mid - g_fonts[F_BODY].lineH / 2.f, labW - 12 * s, label, C(COL_TEXT, 1));
    float m0 = x + labW, m1 = m0 + bsz, p1 = x + w - valW - 8 * s, p0 = p1 - bsz, t0 = m1 + 10 * s, t1 = p0 - 10 * s;
    double st = step > 0 ? step : (mx - mn) / 100.0, old = *v, nv = *v;
    if (!isfinite(nv)) nv = mn;
    if (button(in, m0, mid - bsz / 2, m1, mid + bsz / 2, L"-", 0, 1)) nv -= st;
    if (button(in, p0, mid - bsz / 2, p1, mid + bsz / 2, L"+", 0, 1)) nv += st;
    int me = c->nSlider++, mine = g_uiDragPanel == c->panel && g_uiDragN == me;
    if (!in->down && mine) { g_uiDragPanel = NULL; g_uiDragN = -1; mine = 0; }
    if (in->pressed && t1 > t0 && hit(in, t0 - 8 * s, mid - 14 * s, t1 + 8 * s, mid + 14 * s)) { g_uiDragPanel = c->panel; g_uiDragN = me; mine = 1; }
    if (mine && in->down && t1 > t0) {
        float u = (in->mx - t0) / (t1 - t0); if (u < 0) u = 0; if (u > 1) u = 1;
        nv = mn + (mx - mn) * u;
    }
    /* the wheel changes the value only over the bar itself; anywhere else it scrolls the panel */
    if (in->wheel && g_uiDragN < 0 && t1 > t0 && hit(in, t0 - 8 * s, y, t1 + 8 * s, y + h)) { nv += in->wheel * st; c->wheelUsed = 1; }
    if (nav_here(c, x, y, x + w, y + h)) {
        nv += (g_nav[NAV_RIGHT] - g_nav[NAV_LEFT]) * st; g_nav[NAV_RIGHT] = g_nav[NAV_LEFT] = 0;
    }
    nv = mn + floor((nv - mn) / st + 0.5) * st;
    if (nv < mn) nv = mn;
    if (nv > mx) nv = mx;
    *v = nv;
    float f = (float)((nv - mn) / (mx - mn));
    rect(t0, mid - 2 * s, t1, mid + 2 * s, C(0x4A4033, 1));
    rect(t0, mid - 2 * s, t0 + (t1 - t0) * f, mid + 2 * s, C(COL_ACCENT, 1));
    float kx = t0 + (t1 - t0) * f;
    rect(kx - 6 * s, mid - 11 * s, kx + 6 * s, mid + 11 * s, C(0xF5DEA0, 1));
    frame(kx - 6 * s, mid - 11 * s, kx + 6 * s, mid + 11 * s, 1, C(0x3A2E1E, 1));
    wchar_t val[48];
    _snwprintf(val, 47, fmt && fmt[0] ? fmt : L"%.2f", nv); val[47] = 0;
    text_fit(F_BODY, x + w - valW + 4 * s, mid - g_fonts[F_BODY].lineH / 2.f, valW - 4 * s, val, C(nv != old ? COL_ACCENT : COL_TEXT, 1));
    return nv != old;
}

/* a picture the mod draws: fills the width and the height left minus spaceBelow */
static const void *g_cvDragPanel; static int g_cvDragN = -1; static float g_cvLastX, g_cvLastY;
static int ui_canvas_fn(HearthUiCtx *c, const uint32_t *px, int pw, int ph, int spaceBelow, HearthCanvasIo *io)
{
    if (!c) return 0;
    float s = g_s(), x = c->x0, y = c->y, w = c->x1 - c->x0;
    float h = c->y1 - y - spaceBelow * s;
    if (h < 80 * s) h = 80 * s;
    c->rowY = y; c->rowH = h; c->lineX = c->x1; c->sameLine = 0; c->y = y + h + 8 * s;
    const Input *in = c->in;
    int me = c->nCanvas++;
    if (!g_clearCanvas) rect(x, y, x + w, y + h, C(0x1E1912, 1));   /* 0.9.29: a HEARTH_SCREEN_CLEAR_CANVAS screen - none */
    if (px && pw > 0 && ph > 0 && pw <= 4096 && ph <= 4096 && g_canvasN < CANVAS_MAX && g_segN + 2 <= SEG_MAX) {
        int slot = g_canvasN++;
        GLuint *t = &g_canvasTex[slot];
        CanvasLast *last = &g_canvasLast[slot];
        uint32_t serial = (io && io->size >= sizeof(HearthCanvasIo)) ? io->serial : 0;
        if (!*t) {
            memset(last, 0, sizeof *last);
            p_glGenTextures(1, t);
            p_glBindTexture(GL_TEXTURE_2D, *t);
            p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        p_glBindTexture(GL_TEXTURE_2D, *t);
        int sameSize = last->w == pw && last->h == ph;
        int unchanged = serial && sameSize && last->serial == serial && last->px == px && last->panel == c->panel;
        if (!unchanged) {
            p_glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            p_glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            if (sameSize && p_glTexSubImage2D) {
                p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, pw, ph, GL_BGRA, GL_UNSIGNED_BYTE, px);
                if (!g_cvSubLogged) { g_cvSubLogged = 1; hlog(L"[Menu] Canvas self-check: same-size pictures are updated in place."); }
            } else {
                p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, pw, ph, 0, GL_BGRA, GL_UNSIGNED_BYTE, px);
            }
            last->panel = c->panel; last->px = px; last->w = pw; last->h = ph; last->serial = serial;
        } else if (!g_cvSkipLogged) { g_cvSkipLogged = 1; hlog(L"[Menu] Canvas self-check: unchanged picture skipped (a mod uses the 0.9.30 serial)."); }
        g_seg[g_segN].start = g_vn; g_seg[g_segN].tex = *t; g_seg[g_segN].mode = 1; g_segN++;
        quad_uv(x + 1, y + 1, x + w - 1, y + h - 1, 0, 0, 1, 1, C(0xFFFFFF, 1));
        g_seg[g_segN].start = g_vn; g_seg[g_segN].tex = g_tex; g_seg[g_segN].mode = 0; g_segN++;
    }
    if (!g_clearCanvas) frame(x, y, x + w, y + h, 1, C(COL_GOLD_DIM, 0.9f));
    int over = hit(in, x + 1, y + 1, x + w - 1, y + h - 1);
    int mine = g_cvDragPanel == c->panel && g_cvDragN == me;
    if (mine && !in->down) { g_cvDragPanel = NULL; g_cvDragN = -1; mine = 0; }
    float ddx = 0, ddy = 0;
    if (in->pressed && over) { g_cvDragPanel = c->panel; g_cvDragN = me; g_cvLastX = in->mx; g_cvLastY = in->my; }
    else if (mine && in->down) { ddx = in->mx - g_cvLastX; ddy = in->my - g_cvLastY; g_cvLastX = in->mx; g_cvLastY = in->my; }
    if (over && in->wheel) c->wheelUsed = 1;
    if (io && io->size >= HEARTH_CANVAS_IO_V1_SIZE) {   /* 0.9.30: older mods pass the smaller pre-0.9.30 size */
        io->width = (int)(w - 2); io->height = (int)(h - 2);
        io->mouseX = in->mx - x - 1; io->mouseY = in->my - y - 1;
        io->hover = over;
        io->wheel = over ? in->wheel : 0;
        io->down = (over || mine) && in->down;
        io->pressed = over && in->pressed;
        io->released = mine == 0 && in->released && over;
        io->rightPressed = over && in->rpressed;
        io->dragX = ddx; io->dragY = ddy;
    }
    return 1;
}

static const HearthUiV1 k_ui = { sizeof(HearthUiV1), 3, ui_text_fn, ui_button_fn, ui_choice_fn, ui_search_fn, ui_list_fn,
                                 ui_sameline_fn, ui_space_fn, ui_help_fn, ui_slider_fn, ui_canvas_fn };

/* ---- panel API (registration from mods, any thread) ---- */
static int panel_register_impl(const wchar_t *id, const wchar_t *title, HearthPanelDrawFn draw, void *user, int screen, const HearthScreenStyle *style)
{
    if (!id || !id[0] || !draw) return -1;
    AcquireSRWLockExclusive(&g_panelLock);
    int slot = -1;
    for (int i = 0; i < PANEL_MAX; i++) {
        if (g_panels[i].used && !_wcsicmp(g_panels[i].id, id)) { ReleaseSRWLockExclusive(&g_panelLock); return -2; }
        if (!g_panels[i].used && slot < 0) slot = i;
    }
    if (slot < 0) { ReleaseSRWLockExclusive(&g_panelLock); return -3; }
    Panel *p = &g_panels[slot];
    memset(p, 0, sizeof *p);
    wcsncpy(p->id, id, 47); wcsncpy(p->title, title && title[0] ? title : id, 63);
    const wchar_t *owner = settings_loading_mod();
    if (owner) wcsncpy(p->owner, owner, 63);
    p->draw = draw; p->user = user; p->screen = screen; p->used = 1;
    if (screen && style && style->size >= sizeof(uint32_t) + 4 * sizeof(float)) {   /* 0.9.29: what the mod gave (older, shorter styles: the rest 0) */
        size_t n = style->size < sizeof(HearthScreenStyle) ? style->size : sizeof(HearthScreenStyle);
        memcpy(&p->st, style, n); p->st.size = sizeof(HearthScreenStyle); p->styled = 1; }
    ReleaseSRWLockExclusive(&g_panelLock);
    hlog(screen ? L"[Menu] Screen \"%ls\" added (opened by its mod)." : L"[Menu] Panel \"%ls\" added to the menu.", p->title);
    return slot + 1;
}
static int panel_register(const wchar_t *id, const wchar_t *title, HearthPanelDrawFn draw, void *user)
{ return panel_register_impl(id, title, draw, user, 0, NULL); }
static int screen_register(const wchar_t *id, const wchar_t *title, HearthPanelDrawFn draw, void *user)
{ return panel_register_impl(id, title, draw, user, 1, NULL); }
static int screen_register_ex(const wchar_t *id, const wchar_t *title, HearthPanelDrawFn draw, void *user, const HearthScreenStyle *style)   /* 0.9.29 */
{
    int r = panel_register_impl(id, title, draw, user, 1, style);
    if (r > 0 && style) { const HearthScreenStyle *s2 = &g_panels[r - 1].st;
        hlog(L"[Menu] Screen \"%ls\": its own look - %.0f%% x %.0f%% of the window, background %.2f, game behind darkened %.2f, fades over %.2f s%ls%ls.", title && title[0] ? title : id,
             (s2->width > 0 ? s2->width : 1) * 100, (s2->height > 0 ? s2->height : 1) * 100, s2->backAlpha, s2->dimAlpha, s2->fadeSeconds,
             s2->flags & HEARTH_SCREEN_CLEAR_CANVAS ? L", see-through pictures" : L"", s2->flags & HEARTH_SCREEN_NO_TITLE ? L", no title line" : L""); }
    return r;
}
static int panel_open(const wchar_t *id)
{
    if (!id || !overlay_active()) return 0;
    wcsncpy(g_openPanel, id, 47); g_openPanel[47] = 0;
    InterlockedExchange(&g_openPanelReq, 1);
    InterlockedExchange(&g_menuOpen, 1);
    return 1;
}
static int panel_is_open(const wchar_t *id)
{
    LONG i = g_shownPanel;
    return id && g_menuOpen && i >= 0 && i < PANEL_MAX && g_panels[i].used && !_wcsicmp(g_panels[i].id, id);
}
static void panel_close(void) { InterlockedExchange(&g_menuOpen, 0); }
/* 0.9.31: version 4 - HEARTH_SCREEN_LOCKED and HEARTH_SCREEN_NO_FRAME */
static const HearthPanelApiV1 k_panelApi = { sizeof(HearthPanelApiV1), 4, panel_register, panel_open, panel_is_open, panel_close, screen_register, screen_register_ex };
/* 0.9.31: a locked screen (HEARTH_SCREEN_LOCKED) is showing, or asked to open - Esc and F10 leave it alone; only its mod closes it */
int overlay_screen_locked(void)
{
    if (!g_menuOpen) return 0;
    LONG i = g_screen;
    if (g_openPanelReq && g_openPanel[0]) {                         /* asked to open, not shown yet */
        for (int k = 0; k < PANEL_MAX; k++) if (g_panels[k].used && g_panels[k].screen && !_wcsicmp(g_panels[k].id, g_openPanel)) { i = k; break; } }
    return i >= 0 && i < PANEL_MAX && g_panels[i].used && g_panels[i].styled && (g_panels[i].st.flags & HEARTH_SCREEN_LOCKED);
}
const void *panel_api(void) { return &k_panelApi; }

/* A scrolling area: wheel + a scrollbar that only appears when the content
 * is taller than the view. Returns the width the bar takes (0 if hidden). */
static float *g_sbDrag; static float g_sbGrab;
static float scroll_area(const Input *in, float x0, float y0, float x1, float y1, float contentH, float *scroll, float step)
{
    float s = g_scale, viewH = y1 - y0, maxS = contentH - viewH;
    if (maxS < 0) maxS = 0;
    if (in->wheel && hit(in, x0, y0, x1, y1)) *scroll -= in->wheel * step;
    if (*scroll > maxS) *scroll = maxS;
    if (*scroll < 0) *scroll = 0;
    if (maxS <= 0) { if (g_sbDrag == scroll) g_sbDrag = NULL; return 0; }
    float bw = 10 * s, bx0 = x1 - bw;
    float th = fmaxf(30 * s, viewH * viewH / contentH), ty = y0 + (viewH - th) * (*scroll / maxS);
    if (in->pressed && hit(in, bx0 - 4 * s, y0, x1, y1)) {
        g_sbDrag = scroll;
        g_sbGrab = in->my >= ty && in->my < ty + th ? in->my - ty : th / 2;
    }
    if (!in->down && g_sbDrag == scroll) g_sbDrag = NULL;
    if (g_sbDrag == scroll && viewH > th) {
        *scroll = (in->my - g_sbGrab - y0) / (viewH - th) * maxS;
        if (*scroll > maxS) *scroll = maxS;
        if (*scroll < 0) *scroll = 0;
        ty = y0 + (viewH - th) * (*scroll / maxS);
    }
    int overThumb = hit(in, bx0 - 4 * s, ty, x1, ty + th);
    pill_v(bx0 + 1.5f * s, y0, x1 - 1.5f * s, y1, C(0x16120D, 0.9f));                    /* the track */
    pill_v(bx0 + 2.5f * s, ty + 1 * s, x1 - 2.5f * s, ty + th - 1 * s, C(g_sbDrag == scroll ? COL_ACCENT : overThumb ? COL_GOLD : COL_GOLD_DIM, 1));
    return bw + 8 * s;
}

/* ---- Keybinds tab (was "Controls" before 0.9.32): every key binding in one place ---- */
typedef struct { int page, idx; } KeyRef;   /* page -1 = Hearth's menu key; idx -1 = group heading */

static unsigned keyref_value(KeyRef k) { return k.page < 0 ? key_menu_value() : (unsigned)g_pages[k.page].val[k.idx]; }
static void keyref_name(KeyRef k, wchar_t *out, int n)
{
    if (k.page < 0) _snwprintf(out, n, L"Hearth Loader: open/close this menu");
    else _snwprintf(out, n, L"%ls: %ls", g_pages[k.page].title, g_pages[k.page].label[k.idx]);
    out[n - 1] = 0;
}

static void commit_key(int pi, int idx, unsigned v)
{
    double vals[SET_MAX]; uint32_t n;
    AcquireSRWLockShared(&g_pagesLock);
    n = g_pages[pi].count; memcpy(vals, g_pages[pi].val, sizeof vals);
    ReleaseSRWLockShared(&g_pagesLock);
    vals[idx] = v;
    settings_commit((uint32_t)pi + 1, vals, n);
}

static void bind_key(KeyRef k, unsigned v)
{
    wchar_t me[128], kt[48], msg[300];
    keyref_name(k, me, 128); key_text(v, kt, 48);
    if (!v && k.page < 0) { set_status(L"The menu needs a key, so that one can't be cleared."); return; }
    if (v && k.page >= 0 && key_menu_value() == v) {
        _snwprintf(msg, 299, L"%ls opens this menu. Pick another key, or change the menu key first.", kt); msg[299] = 0;
        set_status(msg); return;
    }
    _snwprintf(msg, 299, L"%ls is now %ls.", me, kt);
    if (v) for (int pi = 0; pi < PAGE_MAX; pi++) {
        if (!g_pages[pi].used) continue;
        for (uint32_t i = 0; i < g_pages[pi].count; i++) {
            if (g_pages[pi].type[i] != SET_KEY || (pi == k.page && (int)i == k.idx)) continue;
            if ((unsigned)g_pages[pi].val[i] != v) continue;
            commit_key(pi, (int)i, 0);
            wchar_t other[128]; KeyRef o = { pi, (int)i }; keyref_name(o, other, 128);
            _snwprintf(msg, 299, L"%ls is now %ls (taken from %ls, which has no key now).", me, kt, other);
        }
    }
    msg[299] = 0;
    if (k.page < 0) key_set_menu(v); else commit_key(k.page, k.idx, v);
    set_status(msg);
}

static void keys_defaults(void)
{
    for (int pi = 0; pi < PAGE_MAX; pi++) {
        if (!g_pages[pi].used) continue;
        double vals[SET_MAX]; uint32_t n; int any = 0;
        AcquireSRWLockShared(&g_pagesLock);
        n = g_pages[pi].count; memcpy(vals, g_pages[pi].val, sizeof vals);
        for (uint32_t i = 0; i < n; i++) if (g_pages[pi].type[i] == SET_KEY) { vals[i] = g_pages[pi].def[i]; any = 1; }
        ReleaseSRWLockShared(&g_pagesLock);
        if (any) settings_commit((uint32_t)pi + 1, vals, n);
    }
    key_set_menu(0x79);   /* F10 */
    set_status(L"All keys are back to their defaults.");
}

static void draw_keys(const Input *inp, float rx0, float ry0, float rx1, float ry1, const wchar_t **help, wchar_t *helpBuf)
{
    float s = g_scale;
    Input in = *inp;
    /* a key arrived from the window */
    LONG r = InterlockedExchange(&g_capResult, 0);
    if (r && g_capPage >= -1) {
        KeyRef k = { g_capPage, g_capIndex };
        g_capPage = -2;
        if (r == 0x20000) set_status(L"Cancelled; the key wasn't changed.");
        else bind_key(k, (unsigned)(r & 0xFFFF));
    }
    if (g_capPage >= -1 && in.pressed) {   /* a click anywhere cancels */
        g_capPage = -2; key_capture_done(VK_LBUTTON);
        set_status(L"Cancelled; the key wasn't changed.");
        in.pressed = 0;
    }
    float y = ry0;
    text(F_HEAD, rx0, y, L"Keybinds", C(COL_TEXT, 1)); y += g_fonts[F_HEAD].lineH + 4 * s;
    text_fit(F_SMALL, rx0, y, rx1 - rx0, L"Click a key, then press the new one (Ctrl, Shift and Alt can be held). Esc cancels, Backspace clears.", C(COL_TEXT_DIM, 1));
    y += g_fonts[F_SMALL].lineH + 10 * s;

    /* the rows: headings and keys */
    static KeyRef rows[2 + PAGE_MAX * (SET_MAX + 1)];
    int n = 0;
    rows[n++] = (KeyRef){ -1, -1 };
    rows[n++] = (KeyRef){ -1, 0 };
    AcquireSRWLockShared(&g_pagesLock);
    for (int pi = 0; pi < PAGE_MAX; pi++) {
        if (!g_pages[pi].used) continue;
        int head = 0;
        for (uint32_t i = 0; i < g_pages[pi].count; i++) if (g_pages[pi].type[i] == SET_KEY) {
            if (!head) { rows[n++] = (KeyRef){ pi, -1 }; head = 1; }
            rows[n++] = (KeyRef){ pi, (int)i };
        }
    }
    ReleaseSRWLockShared(&g_pagesLock);

    float headH = 30 * s, rowH = 40 * s, contentH = 0;
    for (int i = 0; i < n; i++) contentH += rows[i].idx < 0 ? headH : rowH;
    float vy0 = y, vy1 = ry1;
    static float scroll;
    int navRow = -1;
    if (g_navOn && g_navZone == 1 && g_capPage < -1) {   /* the highlight: up/down pick a key, OK starts changing it */
        int nk = 0, want = g_navItem + g_nav[NAV_DOWN] - g_nav[NAV_UP];
        for (int i = 0; i < n; i++) if (rows[i].idx >= 0) nk++;
        if (want >= nk) want = nk - 1;
        if (want < 0) want = 0;
        g_navItem = want;
        float ry = 0;
        for (int i = 0, k = 0; i < n; i++) {
            if (rows[i].idx >= 0 && k++ == want) { navRow = i; break; }
            ry += rows[i].idx < 0 ? headH : rowH;
        }
        if (navRow >= 0) {
            if (ry < scroll) scroll = ry;
            if (ry + rowH > scroll + (vy1 - vy0)) scroll = ry + rowH - (vy1 - vy0);
            if (g_nav[NAV_OK]) {
                KeyRef k = rows[navRow];
                g_capPage = k.page; g_capIndex = k.idx;
                InterlockedExchange(&g_capResult, 0);
                InterlockedExchange(&g_keyCapture, 1);
                wchar_t nm[128], m[200]; keyref_name(k, nm, 128);
                _snwprintf(m, 199, L"Press the new key for %ls.", nm); m[199] = 0; set_status(m);
            }
        }
    }
    float sb = scroll_area(&in, rx0, vy0, rx1, vy1, contentH, &scroll, rowH);
    float xe = rx1 - sb, boxW = fminf(230 * s, (xe - rx0) * 0.4f);
    float ox0 = g_clipX0, oy0 = g_clipY0, ox1 = g_clipX1, oy1 = g_clipY1;
    g_clipY0 = vy0; g_clipY1 = vy1;
    int inView = hit(&in, rx0, vy0, xe, vy1);
    g_keysHover = -2;
    float yy = vy0 - scroll;
    for (int i = 0; i < n; i++) {
        KeyRef k = rows[i];
        if (k.idx < 0) {
            const wchar_t *title = k.page < 0 ? L"Hearth Loader" : g_pages[k.page].title;
            text(F_SMALL, rx0 + 4 * s, yy + headH - g_fonts[F_SMALL].lineH - 4 * s, title, C(COL_GOLD, 1));
            rect(rx0, yy + headH - 2 * s, xe, yy + headH - 1 * s, C(COL_GOLD_DIM, 0.6f));
            yy += headH; continue;
        }
        float y0 = yy + 2 * s, y1 = yy + rowH - 2 * s, mid = (y0 + y1) / 2;
        yy += rowH;
        if (y1 < vy0 || y0 > vy1) continue;
        int capturing = g_capPage == k.page && g_capIndex == k.idx && g_capPage >= -1;
        int over = inView && hit(&in, rx0, y0, xe, y1);
        if (over || capturing) rect(rx0, y0, xe, y1, C(capturing ? 0x41362A : 0x352D21, 1));
        if (i == navRow) frame(rx0, y0, xe, y1, 2 * s, C(0xF0C060, 1));
        if (over) { g_keysHover = k.page; g_keysHoverIdx = k.idx; }
        const wchar_t *label = k.page < 0 ? L"Open/close this menu" : g_pages[k.page].label[k.idx];
        text_fit(F_BODY, rx0 + 10 * s, mid - g_fonts[F_BODY].lineH / 2.f, xe - rx0 - boxW - 30 * s, label, C(COL_TEXT, 1));
        unsigned v = keyref_value(k);
        int clash = 0;
        if (v) {
            if (k.page >= 0 && key_menu_value() == v) clash = 1;
            for (int j = 0; j < n && !clash; j++)
                if (rows[j].idx >= 0 && rows[j].page >= 0 && !(rows[j].page == k.page && rows[j].idx == k.idx) && keyref_value(rows[j]) == v) clash = 1;
        }
        float bx1 = xe - 8 * s, bx0 = bx1 - boxW, by0 = mid - 15 * s, by1 = mid + 15 * s;
        int overBox = inView && hit(&in, bx0, by0, bx1, by1);
        rect(bx0, by0, bx1, by1, C(capturing ? 0x4A3E2B : overBox ? 0x4C4130 : 0x3D3326, 1));
        frame(bx0, by0, bx1, by1, capturing ? 2 * s : 1, C(capturing ? COL_ACCENT : COL_GOLD_DIM, 1));
        wchar_t kt[48];
        if (capturing) wcscpy(kt, L"Press a key...");
        else key_text(v, kt, 48);
        float a = capturing ? 0.55f + 0.45f * (float)fabs(sin(GetTickCount64() / 250.0)) : 1;
        Col kc = capturing ? C(COL_ACCENT, a) : clash ? C(0xE05A4A, 1) : v ? C(COL_TEXT, 1) : C(COL_TEXT_DIM, 1);
        text_fit(F_BODY, bx0 + (boxW - fminf(text_w(F_BODY, kt), boxW - 16 * s)) / 2, mid - g_fonts[F_BODY].lineH / 2.f, boxW - 16 * s, kt, kc);
        if (overBox && in.pressed && !capturing) {
            g_capPage = k.page; g_capIndex = k.idx;
            InterlockedExchange(&g_capResult, 0);
            InterlockedExchange(&g_keyCapture, 1);
            wchar_t nm[128], m[200]; keyref_name(k, nm, 128);
            _snwprintf(m, 199, L"Press the new key for %ls.", nm); m[199] = 0; set_status(m);
        }
    }
    g_clipX0 = ox0; g_clipY0 = oy0; g_clipX1 = ox1; g_clipY1 = oy1;
    if (navRow >= 0) { g_keysHover = rows[navRow].page; g_keysHoverIdx = rows[navRow].idx; }

    /* help box */
    int hp = g_capPage >= -1 ? g_capPage : g_keysHover, hi = g_capPage >= -1 ? g_capIndex : g_keysHoverIdx;
    if (hp >= -1) {
        KeyRef k = { hp, hi };
        wchar_t nm[128], df[48], cur[48]; keyref_name(k, nm, 128);
        key_text(hp < 0 ? 0x79 : (unsigned)g_pages[hp].def[hi], df, 48);
        key_text(keyref_value(k), cur, 48);
        const wchar_t *h = hp < 0 ? L"Opens and closes this menu (also set in HearthLoader.ini, [UI] SettingsKey)." : g_pages[hp].help[hi];
        if (g_capPage >= -1)
            _snwprintf(helpBuf, 599, L"%ls\nPress the new key now. Esc or a click cancels, Backspace or Delete leaves it with no key.", nm);
        else
            _snwprintf(helpBuf, 599, L"%ls\n%ls\nNow %ls, default %ls. Click the key box to change it.", nm, h, cur, df);
        helpBuf[599] = 0;
        *help = helpBuf;
    } else *help = L"Every mod's keys in one place. A key shown in red is also used by something else.";
}

/* ---------------------------------------------------------------- on-screen messages
 * Mods (and Hearth) report things with Notify: a short line drawn at the top
 * of the game window for a few seconds. "Hearth Loader" in the F10 menu turns
 * the messages on or off. 0.9.31 (Colton: "make sure nothing plays any chimes
 * whatsoever"): no sounds at all - the kind only picks the message's colour. */
enum { NOTE_INFO = 0, NOTE_GOOD = 1, NOTE_BAD = 2, NOTE_SILENT = 0x100, NOTE_LOG_ONLY = 0x200 };
typedef struct { wchar_t text[200]; int kind; ULONGLONG start, until; } Toast;
#define TOAST_MAX 5
static Toast g_toasts[TOAST_MAX];
static int g_toastN;
static SRWLOCK g_toastLock = SRWLOCK_INIT;
enum { HS_MESSAGES, HS_SECONDS, HS_FONT, HS_COUNT };   /* 0.9.31: the Sounds switch is gone (no sounds) */
static const HearthSettingV1 k_hearthSettings[HS_COUNT] = {
    { sizeof(HearthSettingV1), HEARTH_BOOL, L"Messages", L"On-screen messages", NULL,
      L"On: mods show a short message at the top of the screen when something happens.", NULL, 1, 0, 1, 1 },
    { sizeof(HearthSettingV1), HEARTH_FLOAT, L"MessageSeconds", L"Message time (seconds)", NULL,
      L"How long each message stays on screen.", NULL, 4, 1.5, 12, 0.5 },
    { sizeof(HearthSettingV1), HEARTH_BOOL, L"GameFont", L"Game font", NULL,
      L"On: Hearth's menus and messages use Exanima's own lettering. Off: a plain Windows font, which some find easier to read.", NULL, 1, 0, 1, 1 },
};
static int g_hearthPage;   /* settings handle, 0 = none */

static double hearth_setting(int i)
{
    double v = k_hearthSettings[i].defValue;
    if (g_hearthPage) settings_api()->GetValue((uint32_t)g_hearthPage, (uint32_t)i, &v);
    return v;
}

void notify_init(void)
{
    static HearthPageV1 pg;
    memset(&pg, 0, sizeof pg);
    pg.size = sizeof pg; pg.version = 1;
    pg.id = L"HearthLoader"; pg.title = L"Hearth Loader"; pg.subtitle = L"Messages and font";
    pg.count = HS_COUNT; pg.settings = k_hearthSettings;
    settings_set_loading_mod(NULL);
    int h = settings_api()->RegisterPage(&pg);
    g_hearthPage = h > 0 ? h : 0;
}

static void notify(const wchar_t *text, int kind)
{
    if (!text || !text[0]) return;
    hlog(L"[Message] %ls", text);
    if (kind & NOTE_LOG_ONLY) return;
    int k = kind & 0xFF;
    if (hearth_setting(HS_MESSAGES) < 0.5) return;
    ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_toastLock);
    if (g_toastN == TOAST_MAX) { memmove(g_toasts, g_toasts + 1, sizeof(Toast) * (TOAST_MAX - 1)); g_toastN--; }
    Toast *t = &g_toasts[g_toastN++];
    wcsncpy(t->text, text, 199); t->text[199] = 0;
    t->kind = k; t->start = now;
    t->until = now + (ULONGLONG)(hearth_setting(HS_SECONDS) * 1000.0);
    ReleaseSRWLockExclusive(&g_toastLock);
}

static int toasts_active(void)
{
    ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_toastLock);
    int j = 0;
    for (int i = 0; i < g_toastN; i++) if (g_toasts[i].until > now) g_toasts[j++] = g_toasts[i];
    g_toastN = j;
    ReleaseSRWLockExclusive(&g_toastLock);
    return j > 0;
}

/* A mod's bar at the top of the window (Hearth 0.9.8+): messages start below it. */
static volatile LONG g_toastTop;
__declspec(dllexport) void HearthSetMessageTop(int pixels) { InterlockedExchange(&g_toastTop, pixels > 0 && pixels < 2000 ? pixels : 0); }
static void draw_toasts(float W, float H)
{
    (void)H;
    float s = g_scale, y = fmaxf(64 * s, (float)g_toastTop + 10 * s);
    ULONGLONG now = GetTickCount64();
    Toast copy[TOAST_MAX]; int n;
    AcquireSRWLockShared(&g_toastLock);
    n = g_toastN; memcpy(copy, g_toasts, sizeof(Toast) * (size_t)n);
    ReleaseSRWLockShared(&g_toastLock);
    for (int i = 0; i < n; i++) {
        Toast *t = &copy[i];
        if (t->until <= now) continue;
        float a = 1.f;
        ULONGLONG left = t->until - now, age = now - t->start;
        if (left < 500) a = left / 500.f;
        if (age < 150) a *= age / 150.f;
        float maxW = W * 0.6f, pad = 14 * s, lh = g_fonts[F_BODY].lineH;
        float tw = text_w(F_BODY, t->text);
        float w = (tw < maxW ? tw : maxW) + 2 * pad + 6 * s, h = lh + 2 * 8 * s;
        float x0 = floorf((W - w) / 2), y0 = y;
        uint32_t edge = t->kind == NOTE_BAD ? 0xD0463A : t->kind == NOTE_GOOD ? 0x7FBF5A : COL_ACCENT;
        rect(x0, y0, x0 + w, y0 + h, C(COL_PANEL, 0.92f * a));
        frame(x0, y0, x0 + w, y0 + h, 1, C(COL_GOLD_DIM, 0.9f * a));
        rect(x0, y0, x0 + 4 * s, y0 + h, C(edge, a));
        text_fit(F_BODY, x0 + pad + 6 * s, y0 + 8 * s, maxW, t->text, C(COL_TEXT, a));
        y += h + 8 * s;
    }
}

typedef struct { uint32_t size, version; void (*Notify)(const wchar_t *text, int kind); } NotifyApiV1;
static const NotifyApiV1 k_notifyApi = { sizeof(NotifyApiV1), 1, notify };
const void *notify_api(void) { return &k_notifyApi; }
void hearth_notify(const wchar_t *text, int kind) { notify(text, kind); }
int hearth_overlay_ready(void) { return g_ovWnd != NULL; }   /* 0.9.28: the game window is known - messages can be seen */

/* a mod's panel drawn into a rectangle (a menu tab, or a full screen) */
static void panel_body(Panel *pn, int idx, const Input *in, float rx0, float ry0, float rx1, float ry1, int title, wchar_t *helpBuf)
{
    float s = g_scale;
    static HearthUiCtx ctx;
    memset(&ctx, 0, sizeof ctx);
    if (title) text(F_HEAD, rx0, ry0, pn->title, C(COL_TEXT, 1));
    float vy0 = title ? ry0 + g_fonts[F_HEAD].lineH + 10 * s : ry0, vy1 = ry1;
    /* content taller than the view scrolls, like the settings pages (sized from last frame) */
    float sbw = pn->contentH > vy1 - vy0 + 2 * s ? 18 * s : 0;
    if (pn->vscroll > 0 && pn->contentH <= vy1 - vy0 + 2 * s) pn->vscroll = 0;
    ctx.x0 = rx0; ctx.x1 = rx1 - sbw; ctx.y = vy0 - pn->vscroll; ctx.y1 = vy1; ctx.in = in; ctx.panel = pn;
    float top = ctx.y;
    InterlockedExchange(&g_shownPanel, idx);
    float ocy0 = g_clipY0, ocy1 = g_clipY1;
    g_clipY0 = vy0 - 2 * s; g_clipY1 = vy1;
    if (pn->used && pn->draw) pn->draw(pn->user, &k_ui, &ctx);
    g_clipY0 = ocy0; g_clipY1 = ocy1;
    InterlockedExchange(&g_textTyping, ctx.keysTaken);
    pn->contentH = ctx.y - 8 * s - top;
    if (!g_inScreen && g_navOn && g_navZone == 1) {
        int n = ctx.nNav;
        if (!g_navListEdit) { g_navItem += g_nav[NAV_DOWN] - g_nav[NAV_UP]; g_nav[NAV_DOWN] = g_nav[NAV_UP] = 0; }
        if (g_navItem >= n) g_navItem = n - 1;
        if (g_navItem < 0) g_navItem = 0;
        if (!n) g_navListEdit = 0;
        if (ctx.navFound) {                    /* keep it in view (next frame) */
            if (ctx.navY0 < vy0) pn->vscroll -= vy0 - ctx.navY0 + 8 * s;
            else if (ctx.navY1 > vy1) pn->vscroll += ctx.navY1 - vy1 + 8 * s;
            if (pn->vscroll < 0) pn->vscroll = 0;
        }
    }
    Input sin = *in;
    if (ctx.wheelUsed) sin.wheel = 0;
    scroll_area(&sin, rx0, vy0, rx1, vy1, pn->contentH, &pn->vscroll, 40 * s);
    if (helpBuf) { wcsncpy(helpBuf, ctx.help[0] ? ctx.help : L"", 599); helpBuf[599] = 0; }
}

/* a mod's full-screen panel (e.g. a map): the window minus a margin, title and close */
static void close_cross(const Input *in, float cx1, float cy0, float cs, int *pressed)
{
    float s = g_scale;
    int over = hit(in, cx1 - cs, cy0, cx1, cy0 + cs), down = over && in->down;
    if (over) rect_v(cx1 - cs, cy0, cx1, cy0 + cs, C(down ? 0x5E2519 : 0x8E3D2D, 1), C(down ? 0x7A3427 : 0x672B1F, 1));   /* red under the mouse */
    else button_face(cx1 - cs, cy0, cx1, cy0 + cs, 0, 0, 0);
    frame(cx1 - cs, cy0, cx1, cy0 + cs, 1, C(over ? 0xD27A5E : COL_GOLD_DIM, 1));
    float m = 9 * s;
    line(cx1 - cs + m, cy0 + m, cx1 - m, cy0 + cs - m, 2.2f * s, C(COL_TEXT, 1));
    line(cx1 - cs + m, cy0 + cs - m, cx1 - m, cy0 + m, 2.2f * s, C(COL_TEXT, 1));
    *pressed = over && in->pressed;
}
static void draw_screen(float W, float H, const Input *in)
{
    float s = g_scale;
    InterlockedExchange(&g_textTyping, 0);
    LONG i = g_screen;
    if (i < 0 || i >= PANEL_MAX || !g_panels[i].used) { InterlockedExchange(&g_menuOpen, 0); return; }
    Panel *pn = &g_panels[i];
    const HearthScreenStyle *st = pn->styled ? &pn->st : NULL;     /* 0.9.29: RegisterScreenEx - a look of its own */
    float dim = st && st->dimAlpha != 0 ? fminf(fmaxf(st->dimAlpha, 0), 1) : 0.55f, back = st && st->backAlpha != 0 ? fminf(fmaxf(st->backAlpha, 0), 1) : 0.97f;
    int noTitle = st && (st->flags & HEARTH_SCREEN_NO_TITLE);
    int locked = st && (st->flags & HEARTH_SCREEN_LOCKED), noFrame = st && (st->flags & HEARTH_SCREEN_NO_FRAME);   /* 0.9.31 */
    if (dim > 0) rect(0, 0, W, H, C(0x000000, dim));
    float m = fmaxf(12 * s, 2), px = m, py = m, pw = W - 2 * m, ph = H - 2 * m, pad = 16 * s;
    if (st) { float fw = st->width > 0 ? fminf(fmaxf(st->width, 0.2f), 1) : 1, fh = st->height > 0 ? fminf(fmaxf(st->height, 0.2f), 1) : 1;
              pw = (W - 2 * m) * fw; ph = (H - 2 * m) * fh; px = (W - pw) * 0.5f; py = (H - ph) * 0.5f; }
    if (!noFrame) {
        if (back > 0) rect(px, py, px + pw, py + ph, C(st && st->backColor ? st->backColor : COL_PANEL, back));
        frame(px, py, px + pw, py + ph, fmaxf(2, 2 * s), C(COL_GOLD, 1));
        frame(px + 6 * s, py + 6 * s, px + pw - 6 * s, py + ph - 6 * s, 1, C(COL_GOLD_DIM, 0.8f));
    }
    float hy = py + pad, cs = 30 * s;
    int closed = 0;
    if (!noTitle) {
        text(F_TITLE, px + pad, hy, pn->title, C(COL_TEXT, 1));
        if (!locked) close_cross(in, px + pw - pad, hy, cs, &closed);
        if (closed) { InterlockedExchange(&g_menuOpen, 0); return; }
    }
    float top = noTitle ? py + pad : hy + fmaxf(g_fonts[F_TITLE].lineH, cs) + 10 * s;
    if (!noTitle) rect(px + pad, top - 5 * s, px + pw - pad, top - 4 * s, C(COL_GOLD_DIM, 1));
    g_inScreen = 1; g_clearCanvas = st && (st->flags & HEARTH_SCREEN_CLEAR_CANVAS);
    panel_body(pn, i, in, px + pad, noTitle ? top : top + 4 * s, px + pw - pad, py + ph - pad, 0, NULL);
    g_inScreen = 0; g_clearCanvas = 0;
    if (noTitle && !locked) {                                       /* the cross over the content, top right */
        close_cross(in, px + pw - pad, hy, cs, &closed);
        if (closed) { InterlockedExchange(&g_menuOpen, 0); return; }
    }
}

/* This frame's navigation presses; the tab list's share is handled here. */
static void nav_frame(const Input *in)
{
    static ULONGLONG last;
    ULONGLONG now = GetTickCount64();
    if (now - last > 500) { g_navZone = 0; g_navListEdit = 0; InterlockedExchange(&g_navOn, 0); }   /* the menu just opened */
    last = now;
    int any = 0;
    for (int i = 0; i < NAV_N; i++) { g_nav[i] = (int)InterlockedExchange(&g_navReq[i], 0); any |= g_nav[i]; }
    if (any) {
        if (!g_navOn) g_nav[NAV_UP] = g_nav[NAV_DOWN] = g_nav[NAV_LEFT] = g_nav[NAV_RIGHT] = 0;   /* the first press just shows it */
        InterlockedExchange(&g_navOn, 1);
        g_navMx = in->mx; g_navMy = in->my;
    } else if (g_navOn && (fabsf(in->mx - g_navMx) > 4 || fabsf(in->my - g_navMy) > 4 || in->pressed)) {
        InterlockedExchange(&g_navOn, 0); g_navListEdit = 0;                 /* the mouse took over */
    }
    if (!g_navOn || g_tabN <= 0) { memset(g_nav, 0, sizeof g_nav); return; }
    for (int k = 0; k < g_nav[NAV_TAB_PREV]; k++) select_tab(g_tab > 0 ? g_tab - 1 : g_tabN - 1);
    for (int k = 0; k < g_nav[NAV_TAB_NEXT]; k++) select_tab((g_tab + 1) % g_tabN);
    if (g_navZone == 0) {
        int t = g_tab + g_nav[NAV_DOWN] - g_nav[NAV_UP];
        if (t < 0) t = 0;
        if (t >= g_tabN) t = g_tabN - 1;
        if (t != g_tab) select_tab(t);
        if (g_nav[NAV_RIGHT] || g_nav[NAV_OK]) { g_navZone = 1; g_navItem = 0; g_navListEdit = 0; }
        if (g_nav[NAV_BACK]) InterlockedExchange(&g_menuOpen, 0);
        memset(g_nav, 0, sizeof g_nav);
    } else if (g_nav[NAV_BACK]) {
        if (g_navListEdit) g_navListEdit = 0; else g_navZone = 0;
        g_nav[NAV_BACK] = 0;
    }
}

/* 0.9.31 look: how long the menu takes to build each frame - logged once, after 300 frames with the menu open */
static void menu_perf(double ms, int verts)
{
    static int n; static double sum, worst; static int vmax;
    if (n < 0) return;
    sum += ms; if (ms > worst) worst = ms; if (verts > vmax) vmax = verts;
    if (++n >= 300) {
        hlog(L"[Menu] CHECK %ls: building the menu takes %.2f ms a frame on average (worst %.2f ms), %d points drawn.",
             sum / n < 2.0 ? L"ok" : L"SLOW", sum / n, worst, vmax);
        n = -1;
    }
}
static void draw_menu(float W, float H, const Input *in)
{
    float s = g_scale;
    g_tipIn = in; g_tip[0] = 0;
    nav_frame(in);
    InterlockedExchange(&g_textTyping, 0);     /* a panel with a text box sets it again below */
    /* dim the game */
    rect(0, 0, W, H, C(0x000000, 0.45f));
    float pw = fminf(1180 * s, W - 40), ph = fminf(760 * s, H - 40);
    float px = floorf((W - pw) / 2), py = floorf((H - ph) / 2);
    soft_shadow(px, py, px + pw, py + ph, 26 * s, 0.45f);                                   /* 0.9.31 look */
    rect_v(px, py, px + pw, py + ph, C(0x302719, 0.97f), C(0x221C13, 0.97f));
    frame(px, py, px + pw, py + ph, fmaxf(2, 2 * s), C(COL_GOLD, 1));
    frame(px + 6 * s, py + 6 * s, px + pw - 6 * s, py + ph - 6 * s, 1, C(COL_GOLD_DIM, 0.8f));
    ring_gem(px + 1, py + 1, 6 * s); ring_gem(px + pw - 1, py + 1, 6 * s);
    ring_gem(px + 1, py + ph - 1, 6 * s); ring_gem(px + pw - 1, py + ph - 1, 6 * s);
    float pad = 22 * s;
    /* header */
    float hy = py + pad;
    float tx = text(F_SMALL, px + pad, hy, L"H E A R T H   L O A D E R", C(COL_GOLD, 1));
    (void)tx;
    text(F_TITLE, px + pad, hy + g_fonts[F_SMALL].lineH + 2 * s, L"Mod settings", C(COL_TEXT, 1));
    /* close cross */
    float cs = 30 * s, cx1 = px + pw - pad, cy0 = hy;
    int pressX = 0;
    close_cross(in, cx1, cy0, cs, &pressX);
    if (pressX) { InterlockedExchange(&g_menuOpen, 0); return; }
    float top = hy + g_fonts[F_SMALL].lineH + g_fonts[F_TITLE].lineH + 18 * s;
    divider(px + pad, px + pw - pad, top - 8 * s, fmaxf(1, s), C(COL_GOLD_DIM, 1));

    /* footer: help box + buttons */
    float footH = 132 * s, fy = py + ph - pad - footH;
    float bw = 130 * s, bh = 38 * s, by = py + ph - pad - bh;
    /* left: tabs */
    float lx0 = px + pad, lx1 = lx0 + 270 * s, ly0 = top, ly1 = fy - 12 * s;
    rect(lx0, ly0, lx1, ly1, C(0x1E1912, 0.9f));
    inset_shade(lx0, ly0, lx1, ly1);
    frame(lx0, ly0, lx1, ly1, 1, C(COL_GOLD_DIM, 0.8f));
    /* 0.9.31: cards - the name and its version, its tags below; tall enough for both lines in the game's fonts */
    float tabH = 6 * s + g_fonts[F_BODY].lineH + 3 * s + (g_fonts[F_SMALL].lineH + 2 * s) + 8 * s + 6 * s;
    float tabHS = 9 * s + g_fonts[F_BODY].lineH + 9 * s + 6 * s;      /* 0.9.32: the Mods and Keybinds cards (no version or tags) */
    /* 0.9.31: a card whose tags need more than one line is taller (the width leaves room for the scrollbar) */
    static float tabY[sizeof g_tabs / sizeof g_tabs[0] + 1], tabHt[sizeof g_tabs / sizeof g_tabs[0]];
    {
        float tagW = (lx1 - 4 * s - 18 * s - 2 * s - 6 * s) - (lx0 + 6 * s + 14 * s), yy = 0;
        for (int i = 0; i < g_tabN; i++) {
            const Tab *tb = &g_tabs[i];
            const wchar_t *tt = tb->mod >= 0 && tb->mod < g_modCount && tb->own ? g_mods[tb->mod].tags : tb->mod == -2 ? HEARTH_TAGS : L"";
            int nl = tb->ver[0] ? tag_lines(F_SMALL, tagW, tt) : 0;
            if (tb->kind == TAB_INFO || tb->kind == TAB_KEYS) tabHt[i] = tabHS;   /* 0.9.32: Mods and Keybinds: one line, shorter */
            else tabHt[i] = tabH + (nl > 1 ? (nl - 1) * tag_step(F_SMALL) : 0);
            tabY[i] = yy; yy += tabHt[i];
        }
        tabY[g_tabN] = yy;
    }
    {   /* the tab list scrolls (wheel, or drag its scrollbar) once there are more tabs than fit */
        static float tabScroll;
        float vy0 = ly0 + 4 * s, vy1 = ly1 - 4 * s;
        if (g_navOn && g_navZone == 0 && g_tab >= 0 && g_tab < g_tabN) {
            float ty = tabY[g_tab];
            if (ty < tabScroll) tabScroll = ty;
            if (ty + tabHt[g_tab] > tabScroll + (vy1 - vy0)) tabScroll = ty + tabHt[g_tab] - (vy1 - vy0);
        }
        float sb = scroll_area(in, lx0, vy0, lx1 - 2 * s, vy1, tabY[g_tabN], &tabScroll, tabH);
        float ox0 = g_clipX0, oy0 = g_clipY0, ox1 = g_clipX1, oy1 = g_clipY1;
        g_clipY0 = vy0; g_clipY1 = vy1;
        int inList = hit(in, lx0, vy0, lx1 - sb, vy1);
        for (int i = 0; i < g_tabN; i++) {
            float y0 = vy0 - tabScroll + tabY[i] + 2 * s, y1 = y0 + tabHt[i] - 6 * s;
            if (y1 < vy0 || y0 > vy1) continue;
            float tx1 = lx1 - 4 * s - sb, cx0 = lx0 + 6 * s, cx1 = tx1 - 2 * s;
            int sel = i == g_tab, over = inList && hit(in, cx0, y0, cx1, y1);
            const Tab *tb = &g_tabs[i];
            const ModInfo *tm = tb->mod >= 0 && tb->mod < g_modCount ? &g_mods[tb->mod] : NULL;
            mod_card(cx0, y0, cx1, y1, sel, over, tm != NULL, tm ? mod_state_col(tm) : 0);
            const wchar_t *suffix = tb->kind == TAB_FILE ? L"  (file)" : L"";
            wchar_t lab[128]; _snwprintf(lab, 127, L"%ls%ls", tb->label, suffix); lab[127] = 0;
            Col nameCol = sel ? C(COL_TEXT, 1) : C(COL_TEXT_DIM, 1);
            float nx = cx0 + (tm ? 14 : 12) * s;
            if (tb->ver[0]) {           /* name and version on top; tags (or the state) below */
                float vw = text_w(F_SMALL, tb->ver), ty = y0 + 6 * s;
                text_fit(F_BODY, nx, ty, cx1 - 10 * s - vw - 8 * s - nx, lab, nameCol);
                text(F_SMALL, cx1 - 8 * s - vw, ty + 2 * s, tb->ver, sel ? C(COL_GOLD, 1) : C(COL_TEXT_DIM, 0.75f));
                float ly = ty + g_fonts[F_BODY].lineH + 3 * s;
                const wchar_t *ttags = tm ? (tb->own ? tm->tags : NULL) : tb->mod == -2 ? HEARTH_TAGS : NULL;
                if (ttags && ttags[0]) tag_row(F_SMALL, nx, ly, cx1 - 6 * s, ttags);
                else if (tm) text(F_SMALL, nx, ly + 1 * s, tm->loaded ? L"Running" : L"Off", C(COL_TEXT_DIM, 0.6f));
            } else
                text_fit(F_BODY, nx, (y0 + y1 - g_fonts[F_BODY].lineH) / 2, cx1 - nx - 8 * s, lab, nameCol);
            if (sel && g_navOn && g_navZone == 0) frame(cx0 - 2 * s, y0 - 2 * s, cx1 + 2 * s, y1 + 2 * s, 2 * s, C(0xF0C060, 1));
            if (over && in->pressed && !sel) select_tab(i);
        }
        g_clipX0 = ox0; g_clipY0 = oy0; g_clipX1 = ox1; g_clipY1 = oy1;
    }

    /* right: content */
    float rx0 = lx1 + 16 * s, rx1 = px + pw - pad, ry0 = top, ry1 = fy - 12 * s;
    const wchar_t *help = L"";
    static wchar_t helpBuf[600];
    Tab *t = &g_tabs[g_tab];
    if (t->kind != TAB_PANEL) InterlockedExchange(&g_shownPanel, -1);
    if (t->kind == TAB_INFO) {
        float y = ry0;
        text(F_HEAD, rx0, y, L"Hearth Loader " HEARTH_VERSION, C(COL_TEXT, 1));
        {   /* 0.9.31: the log and Hearth's folder */
            float xr = rx1;
            if (head_button(in, &xr, y, L"Open data folder")) open_hearth_folder();
            if (head_button(in, &xr, y, L"Open log")) open_hearth_log();
            if (head_button_ex(in, &xr, y, L"GitHub", 1)) open_url(HEARTH_GITHUB_URL);
        }
        y += g_fonts[F_HEAD].lineH + 6 * s;
        y += text_wrap(F_SMALL, rx0, y, rx1 - rx0, L"Open source (MIT). Mods load from HearthLoader\\Mods. Switch a mod off or on here; it takes effect the next time you start the game.", C(COL_TEXT_DIM, 1), 3);
        y += 8 * s;
        static wchar_t filter[64];                      /* 0.9.31: show only the mods with this tag ("" = all) */
        {
            static wchar_t all[32][64]; int na = 0, cnt[32] = { 0 };
            for (int i = 0; i < g_modCount; i++) {
                wchar_t tg[64];
                for (int k = 0; tag_at(g_mods[i].tags, k, tg, 64); k++) {
                    int f = -1;
                    for (int q = 0; q < na; q++) if (!_wcsicmp(all[q], tg)) f = q;
                    if (f < 0 && na < 32) { wcscpy(all[na], tg); f = na++; }
                    if (f >= 0) cnt[f]++;
                }
            }
            if (na) {
                float x0 = rx0, h = g_fonts[F_SMALL].lineH + 2 * s;
                text(F_SMALL, x0, y + 1 * s, L"Show:", C(COL_TEXT_DIM, 1)); x0 += text_w(F_SMALL, L"Show:") + 8 * s;
                float x = x0, rowW = rx1 - x0;
                int found = !filter[0];
                for (int q = -1; q < na; q++) {
                    wchar_t lab[96];
                    if (q < 0) wcscpy(lab, L"All"); else { _snwprintf(lab, 95, L"%ls (%d)", all[q], cnt[q]); lab[95] = 0; }
                    if (q >= 0 && !_wcsicmp(all[q], filter)) found = 1;
                    float w = tag_chip_w(F_SMALL, lab, rowW);
                    if (x > x0 && x + w > rx1) { x = x0; y += h + 5 * s; }      /* next line */
                    int sel = q < 0 ? !filter[0] : !_wcsicmp(filter, all[q]), over = hit(in, x, y, x + w, y + h);
                    tag_chip(F_SMALL, x, y, lab, sel, over, rowW);
                    if (over && in->pressed) { if (q < 0 || sel) filter[0] = 0; else wcscpy(filter, all[q]); }
                    x += w + 5 * s;
                }
                if (!found) filter[0] = 0;
                y += h + 8 * s;
            } else filter[0] = 0;
        }
        /* one row per mod: master switch, name and version, state */
        static float scroll;
        float rowH = 8 * s + g_fonts[F_BODY].lineH + 4 * s + (g_fonts[F_SMALL].lineH + 2 * s) + 9 * s + 6 * s, vy0 = y, vy1 = ry1;  /* 0.9.31: cards */
        int order[MOD_MAX], no = 0;                     /* rows in name order (mods still load in file order) */
        for (int i = 0; i < g_modCount && no < MOD_MAX; i++) {
            if (filter[0] && !mod_has_tag(&g_mods[i], filter)) continue;
            int j = no++;
            while (j > 0 && _wcsicmp(g_mods[order[j - 1]].name, g_mods[i].name) > 0) { order[j] = order[j - 1]; j--; }
            order[j] = i;
        }
        /* 0.9.31: a row whose tags need more than one line is taller (width: as drawn below, leaving room for the scrollbar) */
        float rowY[MOD_MAX + 1], rowHt[MOD_MAX];
        {
            float yy = 0;
            for (int r = 0; r < no; r++) {
                const ModInfo *m = &g_mods[order[r]];
                wchar_t stb[128]; const wchar_t *st;      /* the longest state this row can show */
                if (m->loaded) st = L"Off after restart";
                else if (m->replacedBy[0]) {
                    const wchar_t *nm = m->replacedBy;
                    for (int q = 0; q < g_modCount; q++) if (!_wcsicmp(g_mods[q].id, m->replacedBy)) nm = g_mods[q].name;
                    _snwprintf(stb, 127, L"Off - built into %ls", nm); stb[127] = 0; st = stb;
                } else if (m->offAtStart) st = L"On after restart";
                else st = L"Didn't start - see the log";
                float nx = rx0 + 16 * s + 58 * s + 16 * s, tagMax = rx1 - 18 * s - 14 * s - text_w(F_SMALL, st) - 12 * s;
                int nl = tag_lines(F_SMALL, tagMax - nx, m->tags);
                rowY[r] = yy; rowHt[r] = rowH + (nl > 1 ? (nl - 1) * tag_step(F_SMALL) : 0); yy += rowHt[r];
            }
            rowY[no] = yy;
        }
        int navMod = -1;
        if (g_navOn && g_navZone == 1 && no > 0) {
            g_navItem += g_nav[NAV_DOWN] - g_nav[NAV_UP];
            if (g_navItem >= no) g_navItem = no - 1;
            if (g_navItem < 0) g_navItem = 0;
            navMod = g_navItem;
            float my0 = rowY[navMod];
            if (my0 < scroll) scroll = my0;
            if (my0 + rowHt[navMod] > scroll + (vy1 - vy0)) scroll = my0 + rowHt[navMod] - (vy1 - vy0);
            if (g_nav[NAV_OK] || g_nav[NAV_LEFT] || g_nav[NAV_RIGHT]) {
                const ModInfo *m = &g_mods[order[navMod]];
                if (m->replacedBy[0] && !m->loaded) {                  /* 0.9.27: built into a running mod - its switch is off and locked */
                    wchar_t msg[260]; _snwprintf(msg, 259, L"%ls is off: another mod that is on has it built in. Switch that mod off to use this one.", m->name); msg[259] = 0; set_status(msg);
                } else {
                int want = !mod_wanted_on(m->id);
                mod_set_wanted(m->id, want);
                wchar_t msg[200]; _snwprintf(msg, 199, L"%ls will be %ls the next time you start the game.", m->name, want ? L"on" : L"off"); msg[199] = 0;
                set_status(msg); }
            }
        }
        float sb = scroll_area((Input *)in, rx0, vy0, rx1, vy1, rowY[no], &scroll, rowH);
        float xe = rx1 - sb;
        float ox0 = g_clipX0, oy0 = g_clipY0, ox1 = g_clipX1, oy1 = g_clipY1;
        g_clipY0 = vy0; g_clipY1 = vy1;
        int inView = hit(in, rx0, vy0, xe, vy1);
        static int hoverMod = -1; hoverMod = -1;
        for (int r = 0; r < no; r++) {
            int i = order[r];
            const ModInfo *m = &g_mods[i];
            float y0 = vy0 - scroll + rowY[r] + 3 * s, y1 = y0 + rowHt[r] - 6 * s, mid = y0 + (rowH - 6 * s) / 2;
            if (y1 < vy0 || y0 > vy1) continue;
            int over = inView && hit(in, rx0, y0, xe, y1);
            if (over) hoverMod = i;
            if (r == navMod) hoverMod = i;
            mod_card(rx0, y0, xe - 2 * s, y1, r == navMod, over, 1, mod_state_col(m));
            if (r == navMod) frame(rx0 - 2 * s, y0 - 2 * s, xe, y1 + 2 * s, 2 * s, C(0xF0C060, 1));
            int builtIn = m->replacedBy[0] && !m->loaded;          /* 0.9.27 (Colton): a mod left off because a running mod has it built in - its switch shows OFF and can't be turned */
            int want = builtIn ? 0 : mod_wanted_on(m->id);
            /* the switch, as on the settings pages */
            float sw = 58 * s, sh = 26 * s, sx0 = rx0 + 16 * s, sx1 = sx0 + sw, sy0 = mid - sh / 2;
            draw_switch(sx0, sy0, sw, sh, want, inView && hit(in, sx0, sy0, sx1, sy0 + sh));
            if (builtIn && inView && hit(in, sx0, sy0, sx1, sy0 + sh) && in->pressed) {
                wchar_t msg[260]; _snwprintf(msg, 259, L"%ls is off: another mod that is on has it built in. Switch that mod off to use this one.", m->name); msg[259] = 0; set_status(msg);
            } else if (inView && hit(in, sx0, sy0, sx1, sy0 + sh) && in->pressed) {
                mod_set_wanted(m->id, !want); want = !want;
                wchar_t msg[200]; _snwprintf(msg, 199, L"%ls will be %ls the next time you start the game.", m->name, want ? L"on" : L"off"); msg[199] = 0;
                set_status(msg);
            } else if (over && in->pressed) {               /* 0.9.31: the card (not its switch) opens the mod's settings, as in the sidebar */
                int to = -1;
                for (int k = 0; k < g_tabN; k++) if (g_tabs[k].mod == i && g_tabs[k].own) { to = k; break; }     /* its own card first */
                if (to < 0) for (int k = 0; k < g_tabN; k++) if (g_tabs[k].mod == i) { to = k; break; }
                if (to >= 0) select_tab(to);
                else { wchar_t msg[200]; _snwprintf(msg, 199, L"%ls has no settings to change.", m->name); msg[199] = 0; set_status(msg); }
            }
            /* state */
            const wchar_t *state; uint32_t sc;
            if (m->loaded) { state = want ? L"Running" : L"Off after restart"; sc = want ? 0x6BBF59 : COL_ACCENT; }
            else if (m->replacedBy[0]) { static wchar_t rb[MOD_MAX][96]; wchar_t *t = rb[m - g_mods]; { const wchar_t *nm = m->replacedBy; for (int q = 0; q < g_modCount; q++) if (!_wcsicmp(g_mods[q].id, m->replacedBy)) nm = g_mods[q].name; _snwprintf(t, 95, L"Off - built into %ls", nm); t[95] = 0; }   /* 0.9.27: its name, not its file name (Colton's screenshot) */ state = t; sc = COL_TEXT_DIM; }   /* 0.9.26 */
            else if (m->offAtStart) { state = want ? L"On after restart" : L"Off"; sc = want ? COL_ACCENT : COL_TEXT_DIM; }
            else { state = L"Didn't start - see the log"; sc = COL_RED; }
            /* the card: name on top with its version on the right, tags below with the state on the right */
            float ty = y0 + 8 * s, ly = ty + g_fonts[F_BODY].lineH + 4 * s, nx = sx1 + 16 * s, ce = xe - 14 * s;
            float vw = text_w(F_SMALL, m->version), stW = text_w(F_SMALL, state);
            text_fit(F_BODY, nx, ty, ce - vw - 12 * s - nx, m->name, C(want || m->loaded ? COL_TEXT : COL_TEXT_DIM, 1));
            text(F_SMALL, ce - vw, ty + 2 * s, m->version, C(COL_TEXT_DIM, 0.8f));
            text(F_SMALL, ce - stW, ly + 1 * s, state, C(sc, 1));
            if (m->tags[0]) tag_row(F_SMALL, nx, ly, ce - stW - 12 * s, m->tags);
            else if (m->author[0]) {
                wchar_t by[80]; _snwprintf(by, 79, L"by %ls", m->author); by[79] = 0;
                text_fit(F_SMALL, nx, ly + 1 * s, ce - stW - 12 * s - nx, by, C(COL_TEXT_DIM, 0.6f));
            }
        }
        g_clipX0 = ox0; g_clipY0 = oy0; g_clipX1 = ox1; g_clipY1 = oy1;
        if (hoverMod >= 0) {
            const ModInfo *m = &g_mods[hoverMod];
            _snwprintf(helpBuf, 599, L"%ls %ls by %ls (%ls).%ls%ls%ls Click the card to open its settings. The switch turns the whole mod on or off; mods can't start or stop mid-game, so it applies the next time you start the game. Its settings are kept either way.",
                       m->name, m->version, m->author[0] ? m->author : L"unknown", m->id,
                       m->tags[0] ? L" Tags: " : L"", m->tags, mod_has_tag(m, L"Experimental") ? L". Experimental: still being worked on - expect rough edges." : m->tags[0] ? L"." : L"");
            helpBuf[599] = 0; help = helpBuf;
        } else help = L"Switch mods on or off on the left of each row (applies when you next start the game). Pick a mod in the list on the left to change its settings.";
    } else if (t->kind == TAB_FILE) {
        float y = ry0;
        text(F_HEAD, rx0, y, t->label, C(COL_TEXT, 1));
        {
            float xr = rx1;
            if (head_button(in, &xr, y, L"Open folder")) open_mod_folder(t->mod);
            mod_link_buttons(in, &xr, y, t->mod);
        }
        y += g_fonts[F_HEAD].lineH + 8 * s;
        y += text_wrap(F_BODY, rx0, y, rx1 - rx0, L"This mod keeps its settings in its own file. Open it, change the values after the = signs and save; most mods read the file when the game starts.", C(COL_TEXT_DIM, 1), 4) + 12 * s;
        int navOpen = g_navOn && g_navZone == 1;
        if (navOpen) frame(rx0 - 3 * s, y - 3 * s, rx0 + 223 * s, y + 41 * s, 2 * s, C(0xF0C060, 1));
        if (button(in, rx0, y, rx0 + 220 * s, y + 38 * s, L"Open settings file", 1, 1) || (navOpen && g_nav[NAV_OK])) {
            ShellExecuteW(NULL, L"open", L"notepad.exe", t->ini, NULL, SW_SHOWNORMAL);
            set_status(L"Opened in Notepad. Restart the game after saving.");
        }
        y += 54 * s;
        text_fit(F_SMALL, rx0, y, rx1 - rx0, t->ini, C(COL_TEXT_DIM, 1));
        help = L"Tip: the game keeps running while this menu is open.";
    } else if (t->kind == TAB_KEYS) {
        draw_keys(in, rx0, ry0, rx1, ry1, &help, helpBuf);
    } else if (t->kind == TAB_PANEL) {
        panel_body(&g_panels[t->index], t->index, in, rx0, ry0, rx1, ry1, 1, helpBuf);
        help = helpBuf;
        {   /* 0.9.31: open its folder, and its tags, on the title line */
            float xr = rx1;
            if (t->mod >= 0 && head_button(in, &xr, ry0, L"Open folder")) open_mod_folder(t->mod);
            mod_link_buttons(in, &xr, ry0, t->mod);
        }
    } else if (g_valPage >= 0) {
        const Page *p = &g_pages[g_valPage];
        const float rx1_outer = rx1;
        /* 0.9.33: a value the mod changed itself (Commit) shows on the open page at once - unless you're in the middle
           of changing something here (that's saved first, then the page reloads) */
        static ULONGLONG lastFrame; ULONGLONG nowT = GetTickCount64();
        float dt = lastFrame ? (float)(nowT - lastFrame) / 1000.f : 0.f; if (dt > 0.1f) dt = 0.1f; lastFrame = nowT;
        if (!g_dirty && g_dragRow < 0)
            for (uint32_t i = 0; i < p->count; i++) {
                double pv = p->val[i];
                if (pv == g_seenVal[i]) continue;
                g_seenVal[i] = pv;
                if (p->type[i] == SET_KEY || p->type[i] == SET_BUTTON || g_val[i] == pv) continue;
                g_val[i] = pv; g_flashAt[i] = nowT;
            }
        float y = ry0;
        text(F_HEAD, rx0, y, p->title, C(COL_TEXT, 1));
        /* 0.9.31: the page's subtitle (the mod's tagline) is no longer shown - Colton */
        {   /* 0.9.31: open its folder (Hearth's own page: the log and Hearth's folder), and its tags */
            float xr = rx1;
            if (t->mod == -2) {
                if (head_button(in, &xr, y, L"Open data folder")) open_hearth_folder();
                if (head_button(in, &xr, y, L"Open log")) open_hearth_log();
                if (head_button_ex(in, &xr, y, L"GitHub", 1)) open_url(HEARTH_GITHUB_URL);
            } else if (t->mod >= 0) {
                if (head_button(in, &xr, y, L"Open folder")) open_mod_folder(t->mod);
                mod_link_buttons(in, &xr, y, t->mod);
            }
        }
        y += g_fonts[F_HEAD].lineH + 10 * s;
        float rowH = 40 * s, vy0 = y, vy1 = ry1, secH = 40 * s;
        /* each row's top within the page: rows with a heading get room for it above */
        float rowTop[SET_MAX], contentH = 0;
        for (uint32_t i = 0; i < p->count; i++) {
            if (p->type[i] == SET_KEY) { rowTop[i] = contentH; continue; }
            if (p->section[i][0]) contentH += secH;
            rowTop[i] = contentH; contentH += rowH;
        }
        static float pageScroll; static int scrollPage = -1;
        if (scrollPage != g_valPage) { pageScroll = 0; scrollPage = g_valPage; }
        if (g_navOn && g_navZone == 1) {            /* the highlight: up/down pick a row, left/right/OK change it */
            int list[SET_MAX], nr = 0, cur = -1;
            for (uint32_t i = 0; i < p->count; i++) if (p->type[i] != SET_KEY && !ROW_OFF(p, i)) { if ((int)i == g_focusRow) cur = nr; list[nr++] = (int)i; }
            if (nr) {
                if (cur < 0) cur = 0;
                cur += g_nav[NAV_DOWN] - g_nav[NAV_UP];
                if (cur >= nr) cur = nr - 1;
                if (cur < 0) cur = 0;
                g_focusRow = list[cur];
                float fy = rowTop[g_focusRow] - (p->section[g_focusRow][0] ? secH : 0);
                if (fy < pageScroll) pageScroll = fy;
                if (rowTop[g_focusRow] + rowH > pageScroll + (vy1 - vy0)) pageScroll = rowTop[g_focusRow] + rowH - (vy1 - vy0);
                int i = g_focusRow, dir = g_nav[NAV_RIGHT] - g_nav[NAV_LEFT], ok = g_nav[NAV_OK];
                double old = g_val[i];
                if (p->type[i] == SET_BUTTON) { if (ok) settings_press((uint32_t)g_valPage + 1, (uint32_t)i); }
                else if (p->type[i] == SET_BOOL) {
                    if (dir > 0) g_val[i] = 1;
                    if (dir < 0) g_val[i] = 0;
                    if (ok) g_val[i] = g_val[i] >= 0.5 ? 0 : 1;
                } else if (p->type[i] == SET_INT && p->choice[i][0]) {
                    int cnt = (int)(p->max[i] - p->min[i]) + 1, k = (int)(g_val[i] - p->min[i] + 0.5) + dir;
                    if (ok) k = (k + 1) % (cnt > 0 ? cnt : 1);
                    if (k < 0) k = 0;
                    if (k >= cnt) k = cnt - 1;
                    g_val[i] = p->min[i] + k;
                } else if (dir) g_val[i] = snap(g_valPage, i, g_val[i] + dir * (p->step[i] > 0 ? p->step[i] : 1));
                if (g_val[i] != old) g_dirty = 1;
            }
        }
        /* the wheel scrolls the page unless the pointer is on a slider's bar (there it changes the value) */
        Input wheelIn = *in;
        float barX0, barX1;
        {
            float sbGuess = contentH > vy1 - vy0 ? 18 * s : 0, rxi = rx1_outer - sbGuess;
            float cw = fminf(360 * s, (rxi - rx0) * 0.5f), c0 = rxi - cw;
            barX0 = c0 + 26 * s + 10 * s - 8 * s; barX1 = rxi - 70 * s - 8 * s - 26 * s - 10 * s + 8 * s;
            for (uint32_t i = 0; i < p->count; i++) {
                if (p->type[i] == SET_KEY) continue;
                float yy = vy0 - pageScroll + rowTop[i];
                if ((p->type[i] == SET_INT || p->type[i] == SET_FLOAT) && in->my >= yy && in->my < yy + rowH && in->mx >= barX0 && in->mx < barX1) wheelIn.wheel = 0;
            }
        }
        float sbw = scroll_area(&wheelIn, rx0, vy0, rx1, vy1, contentH, &pageScroll, rowH);
        float ocy0 = g_clipY0, ocy1 = g_clipY1;
        g_clipY0 = vy0; g_clipY1 = vy1;
        int inView = hit(in, rx0, vy0, rx1 - sbw, vy1);
        float rx1 = rx1_outer - sbw;     /* rows end before the scrollbar */
        float ctlW = fminf(360 * s, (rx1 - rx0) * 0.5f), cx0 = rx1 - ctlW;
        if (!in->down) g_dragRow = -1;
        uint32_t vi = 0;
        const Input *inAll = in; int inViewAll = inView;
        for (uint32_t i = 0; i < p->count; i++) {
            in = inAll; inView = inViewAll;
            if (p->type[i] == SET_KEY) continue;   /* keys are on the Keybinds tab */
            float y0 = vy0 - pageScroll + rowTop[i], y1 = y0 + rowH - 4 * s, mid = (y0 + y1) / 2;
            (void)vi;
            if (p->section[i][0] && y0 > vy0 - secH && y0 - secH < vy1) {      /* heading and divider line */
                float hy = y0 - secH;
                text(F_SMALL, rx0 + 10 * s, hy + secH - 10 * s - g_fonts[F_SMALL].lineH, p->section[i], C(COL_ACCENT, 1));
                float lx0 = rx0 + 10 * s + text_w(F_SMALL, p->section[i]) + 12 * s;
                float ly = hy + secH - 10 * s - g_fonts[F_SMALL].lineH / 2.f;
                diamond(lx0 + 3 * s, ly + 0.5f * s, 3 * s, C(COL_GOLD_DIM, 1));
                rect_h(lx0 + 10 * s, ly, rx1 - 10 * s, ly + fmaxf(1, s), C(COL_GOLD_DIM, 1), C(COL_GOLD_DIM, 0));
            }
            if (y1 < vy0 || y0 > vy1) continue;
            int off = ROW_OFF(p, i);
            if (off) {                              /* shown, but it takes no clicks until its switch is on */
                if (inView && hit(in, rx0, y0, rx1, y1) && in->pressed) {
                    g_focusRow = (int)i;
                    /* 0.9.33: clicking it says why it's locked (and the row flashes) */
                    wchar_t why[240]; const wchar_t *r = lock_reason(p, (int)i);
                    if (r) _snwprintf(why, 239, L"\"%ls\" is locked: %ls.", p->label[i], r);
                    else if (p->needs[i] == (int)i) _snwprintf(why, 239, L"\"%ls\" is locked by %ls right now.", p->label[i], p->title);
                    else _snwprintf(why, 239, p->needsOff[i] ? L"\"%ls\" is locked: turn off \"%ls\" first." : L"\"%ls\" is locked: turn on \"%ls\" first.",
                                    p->label[i], p->label[p->needs[i]]);
                    why[239] = 0;
                    set_status(why); g_flashAt[i] = nowT;
                }
                in = &g_noInput; inView = 0;
            }
            int over = inView && hit(in, rx0, y0, rx1, y1);
            if ((int)i == g_focusRow) { rect_h(rx0, y0, rx1, y1, C(0x4A3D2C, 1), C(0x372D21, 1)); rect_v(rx0, y0, rx0 + 3 * s, y1, C(COL_ACCENT, 1), C(COL_ACCENT, 0.6f)); }
            if ((int)i == g_focusRow && g_navOn && g_navZone == 1) frame(rx0, y0, rx1, y1, 2 * s, C(0xF0C060, 1));
            else if (over && (int)i != g_focusRow) rect_h(rx0, y0, rx1, y1, C(0x3A3124, 1), C(0x2E271D, 1));
            if (g_flashAt[i] && nowT - g_flashAt[i] < 900) {      /* 0.9.33: the mod changed this row itself - a short flash */
                float a = 1.f - (float)(nowT - g_flashAt[i]) / 900.f;
                rect(rx0, y0, rx1, y1, C(0xB0483A, 0.45f * a * a));
                rect_v(rx0, y0, rx0 + 3 * s, y1, C(0xE06A50, a), C(0xE06A50, 0.6f * a));
            }
            if (over && in->pressed) g_focusRow = (int)i;
            text_fit(F_BODY, rx0 + 10 * s, mid - g_fonts[F_BODY].lineH / 2.f, cx0 - rx0 - 20 * s, p->label[i],
                     off ? C(COL_TEXT_DIM, 0.55f) : p->type[i] != SET_BUTTON && g_val[i] != p->val[i] ? C(COL_ACCENT, 1) : C(COL_TEXT, 1));
            if (p->type[i] == SET_BUTTON) {
                /* acts at once: no Apply */
                float bh = 30 * s, bx1 = rx1 - 10 * s, bx0 = fmaxf(cx0, bx1 - fmaxf(140 * s, text_w(F_BODY, p->btn[i]) + 40 * s));
                if (button(inView ? in : &g_noInput, bx0, mid - bh / 2, bx1, mid + bh / 2, p->btn[i], 1, 1)) {
                    settings_press((uint32_t)g_valPage + 1, i);
                    g_focusRow = (int)i;
                }
            } else if (p->type[i] == SET_BOOL) {
                /* switch */
                float sw = 58 * s, sh = 26 * s, sx1 = rx1 - 10 * s, sx0 = sx1 - sw, sy0 = mid - sh / 2;
                int on = g_val[i] >= 0.5;
                {   /* 0.9.33: the knob slides to where the value is */
                    float tgt = on ? 1.f : 0.f, k = dt * 14.f; if (k > 1) k = 1;
                    g_knob[i] += (tgt - g_knob[i]) * k;
                    if (fabsf(tgt - g_knob[i]) < 0.01f) g_knob[i] = tgt;
                    draw_switch_t(sx0, sy0, sw, sh, g_knob[i]);
                    (void)over;
                }
                text(F_SMALL, sx0 - text_w(F_SMALL, on ? L"On" : L"Off") - 10 * s, mid - g_fonts[F_SMALL].lineH / 2.f, on ? L"On" : L"Off", C(COL_TEXT_DIM, 1));
                if (over && in->pressed) { g_val[i] = on ? 0 : 1; g_dirty = 1; }
            } else if (p->type[i] == SET_INT && p->choice[i][0]) {
                /* named choices: one button per value, or "< value >" when they don't fit */
                wchar_t opts[32][32]; int nopt = 0;
                for (const wchar_t *q = p->choice[i]; *q && nopt < 32; nopt++) {
                    int k = 0; while (*q && *q != L'|' && k < 31) opts[nopt][k++] = *q++;
                    opts[nopt][k] = 0; while (*q && *q != L'|') q++; if (*q == L'|') q++;
                }
                int cnt = (int)(p->max[i] - p->min[i]) + 1; if (cnt > nopt) cnt = nopt;
                float gap = 4 * s, segW = (rx1 - 10 * s - cx0 - gap * (cnt - 1)) / (cnt > 0 ? cnt : 1), bh = 30 * s;
                float widest = 0;
                for (int k = 0; k < cnt; k++) { float tw = text_w(F_SMALL, opts[k]); if (tw > widest) widest = tw; }
                int cur = (int)(g_val[i] - p->min[i] + 0.5);
                if (cnt > 0 && widest + 12 * s > segW) {
                    /* too many to show: arrows either side of the current one */
                    float aw = 30 * s, a0 = cx0, a1 = a0 + aw, b1 = rx1 - 10 * s, b0 = b1 - aw, by0 = mid - bh / 2;
                    int step = 0;
                    if (button(inView ? in : &g_noInput, a0, by0, a1, by0 + bh, L"<", 0, 1)) step = -1;
                    if (button(inView ? in : &g_noInput, b0, by0, b1, by0 + bh, L">", 0, 1)) step = 1;
                    float m0 = a1 + gap, m1 = b0 - gap;
                    int ov = inView && hit(in, m0, by0, m1, by0 + bh);
                    rect_v(m0, by0, m1, by0 + bh, C(0x55472F, 1), C(0x40352A, 1));
                    frame(m0, by0, m1, by0 + bh, 1, C(COL_ACCENT, 1));
                    if (cur < 0) cur = 0;
                    if (cur >= cnt) cur = cnt - 1;
                    wchar_t lab[64]; _snwprintf(lab, 63, L"%ls   (%d of %d)", opts[cur], cur + 1, cnt); lab[63] = 0;
                    float tw = fminf(text_w(F_SMALL, lab), m1 - m0 - 8 * s);
                    text_fit(F_SMALL, (m0 + m1 - tw) / 2, mid - g_fonts[F_SMALL].lineH / 2.f, m1 - m0 - 8 * s, lab, C(COL_TEXT, 1));
                    if (ov && in->pressed) step = 1;
                    if (step) { cur = (cur + step + cnt) % cnt; g_val[i] = p->min[i] + cur; g_dirty = 1; g_focusRow = (int)i; }
                } else {
                    for (int k = 0; k < cnt; k++) {
                        float a = cx0 + k * (segW + gap), b = a + segW;
                        int on = cur == k, ov = inView && hit(in, a, mid - bh / 2, b, mid + bh / 2);
                        rect_v(a, mid - bh / 2, b, mid + bh / 2, on ? C(0x58492F, 1) : ov ? C(0x41372A, 1) : C(0x2B241A, 1), on ? C(0x40352A, 1) : ov ? C(0x332A1F, 1) : C(0x201A13, 1));
                        frame(a, mid - bh / 2, b, mid + bh / 2, 1, C(on ? COL_ACCENT : COL_GOLD_DIM, 1));
                        float tw = fminf(text_w(F_SMALL, opts[k]), b - a - 8 * s);
                        text_fit(F_SMALL, (a + b - tw) / 2, mid - g_fonts[F_SMALL].lineH / 2.f, b - a - 8 * s, opts[k], on ? C(COL_TEXT, 1) : C(COL_TEXT_DIM, 1));
                        if (ov && in->pressed) { g_val[i] = p->min[i] + k; g_dirty = 1; g_focusRow = (int)i; }
                    }
                }
            } else {
                /* - [slider] + value */
                float bsz = 26 * s, valW = 70 * s;
                float mx0 = cx0, mx1 = mx0 + bsz, plx1 = rx1 - valW - 8 * s, plx0 = plx1 - bsz;
                float tx0 = mx1 + 10 * s, tx1 = plx0 - 10 * s, by0 = mid - bsz / 2;
                if (button(inView ? in : &g_noInput, mx0, by0, mx1, by0 + bsz, L"-", 0, 1)) { g_val[i] = snap(g_valPage, i, g_val[i] - (p->step[i] > 0 ? p->step[i] : 1)); g_dirty = 1; g_focusRow = (int)i; }
                if (button(inView ? in : &g_noInput, plx0, by0, plx1, by0 + bsz, L"+", 0, 1)) { g_val[i] = snap(g_valPage, i, g_val[i] + (p->step[i] > 0 ? p->step[i] : 1)); g_dirty = 1; g_focusRow = (int)i; }
                rect(tx0, mid - 2 * s, tx1, mid + 2 * s, C(0x4A4033, 1));          /* square slider, as Colton prefers */
                double range = p->max[i] - p->min[i];
                float f = range > 0 ? (float)((g_val[i] - p->min[i]) / range) : 0;
                rect(tx0, mid - 2 * s, tx0 + (tx1 - tx0) * f, mid + 2 * s, C(COL_ACCENT, 1));
                float kx = tx0 + (tx1 - tx0) * f;
                rect(kx - 6 * s, mid - 11 * s, kx + 6 * s, mid + 11 * s, C(0xF5DEA0, 1));
                frame(kx - 6 * s, mid - 11 * s, kx + 6 * s, mid + 11 * s, 1, C(0x3A2E1E, 1));
                if (in->pressed && inView && hit(in, tx0 - 8 * s, mid - 14 * s, tx1 + 8 * s, mid + 14 * s)) { g_dragRow = (int)i; g_focusRow = (int)i; }
                if (g_dragRow == (int)i && in->down && tx1 > tx0) {
                    float u = (in->mx - tx0) / (tx1 - tx0); if (u < 0) u = 0; if (u > 1) u = 1;
                    double nv = snap(g_valPage, i, p->min[i] + range * u);
                    if (nv != g_val[i]) { g_val[i] = nv; g_dirty = 1; }
                }
                if (over && in->wheel && g_dragRow < 0 && in->mx >= tx0 - 8 * s && in->mx < tx1 + 8 * s) {
                    g_val[i] = snap(g_valPage, i, g_val[i] + in->wheel * (p->step[i] > 0 ? p->step[i] : 1)); g_dirty = 1; g_focusRow = (int)i;
                }
                wchar_t v[48]; fmt(g_valPage, i, g_val[i], v);
                text(F_BODY, rx1 - valW + (valW - text_w(F_BODY, v)) - 4 * s, mid - g_fonts[F_BODY].lineH / 2.f, v, C(COL_TEXT, 1));
            }
            if (off) rect(cx0 - 4 * s, y0, rx1, y1, C(0x1E1912, 0.7f));     /* greyed out */
        }
        in = inAll; inView = inViewAll;
        g_clipY0 = ocy0; g_clipY1 = ocy1;
        if (g_focusRow >= 0 && g_focusRow < (int)p->count && p->type[g_focusRow] != SET_KEY) {
            wchar_t lo[48], hi[48], df[48];
            fmt(g_valPage, g_focusRow, p->min[g_focusRow], lo); fmt(g_valPage, g_focusRow, p->max[g_focusRow], hi); fmt(g_valPage, g_focusRow, p->def[g_focusRow], df);
            if (p->type[g_focusRow] == SET_BUTTON)
                _snwprintf(helpBuf, 599, L"%ls\n%ls", p->label[g_focusRow], p->help[g_focusRow]);
            else if (p->type[g_focusRow] == SET_BOOL)
                _snwprintf(helpBuf, 599, L"%ls\n%ls\nDefault: %ls.", p->label[g_focusRow], p->help[g_focusRow], p->def[g_focusRow] >= 0.5 ? L"on" : L"off");
            else if (p->type[g_focusRow] == SET_INT && p->choice[g_focusRow][0]) {
                wchar_t dn[32] = L""; int want = (int)(p->def[g_focusRow] - p->min[g_focusRow] + 0.5), k = 0;
                for (const wchar_t *q = p->choice[g_focusRow]; *q; q++) {
                    if (*q == L'|') { if (k == want) break; k++; dn[0] = 0; continue; }
                    if (k == want) { size_t L = wcslen(dn); if (L < 31) { dn[L] = *q; dn[L + 1] = 0; } }
                }
                _snwprintf(helpBuf, 599, L"%ls\n%ls\nDefault: %ls.", p->label[g_focusRow], p->help[g_focusRow], dn);
            }
            else
                _snwprintf(helpBuf, 599, L"%ls\n%ls\nFrom %ls to %ls, default %ls.", p->label[g_focusRow], p->help[g_focusRow], lo, hi, df);
            helpBuf[599] = 0;
            if (ROW_OFF(p, g_focusRow)) {       /* say what unlocks it */
                size_t L = wcslen(helpBuf);
                const wchar_t *r = lock_reason(p, g_focusRow);
                if (r) _snwprintf(helpBuf + L, 599 - L, L"\nLocked: %ls.", r);                      /* 0.9.33: the mod's reason */
                else if (p->needs[g_focusRow] == g_focusRow) _snwprintf(helpBuf + L, 599 - L, L"\nLocked by %ls right now.", p->title);   /* 0.9.33: a switch that locks itself */
                else _snwprintf(helpBuf + L, 599 - L, p->needsOff[g_focusRow] ? L"\nTurn off \"%ls\" to change this." : L"\nTurn on \"%ls\" to change this.", p->label[p->needs[g_focusRow]]);
                helpBuf[599] = 0;
            }
            help = helpBuf;
        }
    }

    /* help box */
    float hx1 = px + pw - pad - 3 * (bw + 10 * s) - 6 * s;
    rect(px + pad, fy, hx1, py + ph - pad, C(0x1E1912, 0.9f));
    inset_shade(px + pad, fy, hx1, py + ph - pad);
    frame(px + pad, fy, hx1, py + ph - pad, 1, C(COL_GOLD_DIM, 0.8f));
    text_wrap(F_SMALL, px + pad + 12 * s, fy + 10 * s, hx1 - px - pad - 24 * s, help, C(COL_TEXT, 1), 6);
    /* status above the buttons */
    float bx = px + pw - pad - 3 * bw - 20 * s;
    if (g_status[0] && GetTickCount64() < g_statusUntil) {      /* 0.9.33: wraps onto as many lines as fit above the buttons */
        int lines = (int)((by - fy - 12 * s) / g_fonts[F_SMALL].lineH); if (lines < 1) lines = 1;
        text_wrap(F_SMALL, bx, fy + 8 * s, 3 * bw + 20 * s, g_status, C(COL_ACCENT, 1), lines);
    }
    if (t->kind == TAB_KEYS) {
        if (button(in, bx + bw + 10 * s, by, bx + 2 * bw + 10 * s, by + bh, L"Defaults", 0, g_capPage < -1)) keys_defaults();
    }
    if (t->kind == TAB_PAGE) {   /* changes save by themselves; Defaults resets the page */
        if (g_dirty && !in->down && g_dragRow < 0) apply_page();   /* once the mouse is let go */
        if (button(in, bx + bw + 10 * s, by, bx + 2 * bw + 10 * s, by + bh, L"Defaults", 0, 1)) {
            const Page *p = &g_pages[g_valPage];
            for (uint32_t i = 0; i < p->count; i++) if (p->type[i] != SET_KEY && p->type[i] != SET_BUTTON) g_val[i] = p->def[i];
            g_dirty = 1; apply_page(); set_status(L"This page is back to its defaults. (Keys: see Keybinds.)");
        }
    }
    if (button(in, bx + 2 * bw + 20 * s, by, bx + 3 * bw + 20 * s, by + bh, L"Close", 0, 1)) InterlockedExchange(&g_menuOpen, 0);
    draw_tip(W, H);                     /* 0.9.31: a tag's tooltip, over everything */
    g_tipIn = NULL;
}

static void draw_cursor(float x, float y)
{
    float s = g_scale * 1.1f;
    tri(x - 1.5f * s, y - 2.5f * s, x - 1.5f * s, y + 19 * s, x + 14 * s, y + 13.5f * s, C(0x000000, 0.9f));
    tri(x, y, x, y + 15 * s, x + 10.5f * s, y + 11 * s, C(0xFFF4D6, 1));
}

/* ---------------------------------------------------------------- per-frame */
static int g_wasOpen;

static void render_frame(HDC dc, int menu)
{
    HWND w = WindowFromDC(dc);
    if (!w) w = g_ovWnd;
    RECT rc; if (!w || !GetClientRect(w, &rc) || rc.right < 64 || rc.bottom < 64) return;
    float W = (float)rc.right, H = (float)rc.bottom;
    static HGLRC (WINAPI *getCtx)(void);
    if (!getCtx) { HMODULE gl = GetModuleHandleW(L"opengl32.dll"); if (gl) getCtx = (HGLRC (WINAPI *)(void))(void *)GetProcAddress(gl, "wglGetCurrentContext"); }
    HGLRC ctx = getCtx ? getCtx() : NULL;
    if (ctx != g_ctx) { g_ctx = ctx; g_resOk = 0; g_tex = 0; g_bakedScale = 0;
        memset(g_canvasTex, 0, sizeof g_canvasTex); memset(g_canvasLast, 0, sizeof g_canvasLast); }   /* 0.9.30: new context - canvas pictures re-sent */
    if (g_resFailed) return;
    if (!p_glGetIntegerv && !load_gl()) { g_resFailed = 1; g_overlayActive = 0; hlog(L"[Menu] OpenGL functions unavailable; using the plain settings window instead."); return; }
    float s = H / 1080.0f; if (s < 0.7f) s = 0.7f; if (s > 2.2f) s = 2.2f;
    g_scale = s;

    /* --- save the game's state, before Hearth touches anything --- */
    GLint prog, vao, abuf, atex, tex2d, samp = 0, fbo, vp[4], sc[4], bsr, bdr, bsa, bda, beqr, beqa, unpackBuf, unpackAlign, unpackRow;
    GLboolean cmask[4];
    p_glGetIntegerv(GL_CURRENT_PROGRAM, &prog); p_glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao); p_glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &abuf);
    p_glGetIntegerv(GL_ACTIVE_TEXTURE, &atex);
    p_glActiveTexture(GL_TEXTURE0);
    p_glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex2d);
    if (p_glBindSampler) p_glGetIntegerv(GL_SAMPLER_BINDING, &samp);
    p_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo); p_glGetIntegerv(GL_VIEWPORT, vp); p_glGetIntegerv(GL_SCISSOR_BOX, sc);
    p_glGetIntegerv(GL_BLEND_SRC_RGB, &bsr); p_glGetIntegerv(GL_BLEND_DST_RGB, &bdr); p_glGetIntegerv(GL_BLEND_SRC_ALPHA, &bsa); p_glGetIntegerv(GL_BLEND_DST_ALPHA, &bda);
    p_glGetIntegerv(GL_BLEND_EQUATION_RGB, &beqr); p_glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &beqa);
    p_glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuf); p_glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpackAlign); p_glGetIntegerv(GL_UNPACK_ROW_LENGTH, &unpackRow);
    p_glGetBooleanv(GL_COLOR_WRITEMASK, cmask);
    GLint polyMode[2] = { GL_FILL, GL_FILL };
    if (p_glPolygonMode) p_glGetIntegerv(GL_POLYGON_MODE, polyMode);
    GLboolean eBlend = p_glIsEnabled(GL_BLEND), eDepth = p_glIsEnabled(GL_DEPTH_TEST), eCull = p_glIsEnabled(GL_CULL_FACE),
              eScis = p_glIsEnabled(GL_SCISSOR_TEST), eSten = p_glIsEnabled(GL_STENCIL_TEST), eSrgb = p_glIsEnabled(GL_FRAMEBUFFER_SRGB);

    /* --- our resources (created only after the game's state is saved) --- */
    int resOk = g_resOk;
    if (!resOk) {
        if (make_resources()) resOk = g_resOk = 1;
        else { g_resFailed = 1; g_overlayActive = 0; }
    }

    /* --- our state --- */
    p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    p_glViewport(0, 0, (GLsizei)W, (GLsizei)H);
    p_glDisable(GL_DEPTH_TEST); p_glDisable(GL_CULL_FACE); p_glDisable(GL_SCISSOR_TEST); p_glDisable(GL_STENCIL_TEST); p_glDisable(GL_FRAMEBUFFER_SRGB);
    p_glEnable(GL_BLEND);
    if (p_glBlendEquationSeparate) p_glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
    p_glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    p_glColorMask(1, 1, 1, 1);
    if (p_glPolygonMode) p_glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    p_glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    if (p_glBindSampler) p_glBindSampler(0, 0);
    {
        static ULONGLONG fontCheck; static int wantGame = 1;
        ULONGLONG now = GetTickCount64();
        if (now - fontCheck > 500) { fontCheck = now; wantGame = hearth_setting(HS_FONT) >= 0.5; }
        /* g_bakedGame is 0 when the game font was asked for but isn't available: don't retry every frame */
        if (resOk && (g_bakedScale != s || (wantGame != g_bakedGame && !(wantGame && game_font() == NULL))))
            bake_fonts(s, wantGame);
    }

    /* --- input --- */
    static int prevDown;
    Input in; memset(&in, 0, sizeof in);
    if (!menu) goto draw;
    POINT pt; GetCursorPos(&pt); ScreenToClient(w, &pt);
    in.mx = (float)pt.x; in.my = (float)pt.y;
    in.down = (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0;
    in.pressed = in.down && !prevDown; in.released = !in.down && prevDown;
    prevDown = in.down;
    {   static int prevR;
        in.rdown = (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_LBUTTON : VK_RBUTTON) & 0x8000) != 0;
        in.rpressed = in.rdown && !prevR; prevR = in.rdown; }
    in.wheel = (int)InterlockedExchange(&g_wheel, 0);
    { LONG k; while (in.nkeys < 64 && key_pop(&k)) in.keys[in.nkeys++] = k; }
    LONG openReq = InterlockedExchange(&g_openPanelReq, 0);
    if (!g_wasOpen || openReq) {
        build_tabs();
        int want = -1;
        InterlockedExchange(&g_screen, -1);
        if (g_openPanel[0]) {           /* a full-screen panel opens on its own, without the menu */
            for (int i = 0; i < PANEL_MAX; i++)
                if (g_panels[i].used && g_panels[i].screen && !_wcsicmp(g_panels[i].id, g_openPanel)) { InterlockedExchange(&g_screen, i); g_screenOpenT = GetTickCount64(); }
        }
        if (g_openPanel[0]) {
            for (int i = 0; i < g_tabN; i++)
                if (g_tabs[i].kind == TAB_PANEL && !_wcsicmp(g_panels[g_tabs[i].index].id, g_openPanel)) want = i;
            g_openPanel[0] = 0;
        }
        select_tab(want >= 0 ? want : g_tab);
        if (!g_wasOpen) { in.pressed = 0; while (key_pop(&(LONG){0})) {} in.nkeys = 0; }
    }
    g_wasOpen = 1;
    ClipCursor(NULL);       /* Hearth's own import: not held back */

    /* --- draw --- */
draw:
    g_vn = 0; g_segN = 0; g_canvasN = 0;
    if (!resOk) goto restore;
    if (menu) {
        g_fadeOutMs = 0;                                            /* 0.9.29: (re)opened - no fade out */
        if (g_screen >= 0) {
            LONG si = g_screen; const Panel *sp = si >= 0 && si < PANEL_MAX ? &g_panels[si] : NULL;
            float fs = sp && sp->styled ? sp->st.fadeSeconds : 0;
            if (fs > 0.01f && fs < 5) {                             /* 0.9.29: a screen that fades - in from when it opened; its frame kept for the fade out */
                float f = (float)(GetTickCount64() - g_screenOpenT) / (fs * 1000.0f); if (f > 1) f = 1; if (f < 0) f = 0;
                g_alphaMul = f * f * (3 - 2 * f);
            }
            draw_screen(W, H, &in);
            g_alphaMul = 1.0f;
            if (fs > 0.01f && fs < 5) { memcpy(g_snapV, g_v, (size_t)g_vn * sizeof(Vtx)); g_snapVn = g_vn; memcpy(g_snapSeg, g_seg, sizeof g_seg); g_snapSegN = g_segN; g_snapFade = fs; }
            else g_snapVn = 0;
        } else {
            g_snapVn = 0;
            LARGE_INTEGER q0, q1, qf; QueryPerformanceCounter(&q0);
            draw_menu(W, H, &in);
            QueryPerformanceCounter(&q1); QueryPerformanceFrequency(&qf);
            menu_perf((double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)qf.QuadPart, g_vn);
        }
    } else if (g_fadeOutMs && g_snapVn > 0) {                       /* 0.9.29: the screen just closed - its last frame, fading out */
        ULONGLONG e = GetTickCount64() - g_fadeOutT0;
        if (e >= g_fadeOutMs) { g_fadeOutMs = 0; g_snapVn = 0; }
        else { float f = 1.0f - (float)e / (float)g_fadeOutMs; f = f * f * (3 - 2 * f);
            memcpy(g_v, g_snapV, (size_t)g_snapVn * sizeof(Vtx)); g_vn = g_snapVn; memcpy(g_seg, g_snapSeg, sizeof g_seg); g_segN = g_snapSegN;
            for (int i = 0; i < g_vn; i++) g_v[i].a *= f; }
    }
    draw_toasts(W, H);
    if (menu) draw_cursor(in.mx, in.my);
    p_glUseProgram(g_prog);
    p_glUniform2f(g_uScreen, W, H);
    p_glUniform1i(g_uTex, 0);
    p_glBindVertexArray(g_vao);
    p_glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(g_vn * sizeof(Vtx)), g_v, GL_STREAM_DRAW);
    {   /* the batch, in ranges: the font/shape atlas, and any canvas pictures in between */
        int from = 0; GLuint tex = g_tex; int mode = 0;
        for (int i = 0; i <= g_segN; i++) {
            int to = i < g_segN ? g_seg[i].start : g_vn;
            if (to > from) {
                p_glBindTexture(GL_TEXTURE_2D, tex);
                if (g_uMode >= 0) p_glUniform1i(g_uMode, mode);
                p_glDrawArrays(GL_TRIANGLES, from, to - from);
            }
            if (i < g_segN) { from = to; tex = g_seg[i].tex; mode = g_seg[i].mode; }
        }
    }

    /* --- restore the game's state --- */
restore:
    p_glBindVertexArray((GLuint)vao); p_glBindBuffer(GL_ARRAY_BUFFER, (GLuint)abuf); p_glUseProgram((GLuint)prog);
    p_glBindTexture(GL_TEXTURE_2D, (GLuint)tex2d);
    if (p_glBindSampler) p_glBindSampler(0, (GLuint)samp);
    p_glActiveTexture((GLenum)atex);
    p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)fbo);
    p_glViewport(vp[0], vp[1], vp[2], vp[3]); p_glScissor(sc[0], sc[1], sc[2], sc[3]);
    p_glBlendFuncSeparate((GLenum)bsr, (GLenum)bdr, (GLenum)bsa, (GLenum)bda);
    if (p_glBlendEquationSeparate) p_glBlendEquationSeparate((GLenum)beqr, (GLenum)beqa);
    p_glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)unpackBuf); p_glPixelStorei(GL_UNPACK_ALIGNMENT, unpackAlign); p_glPixelStorei(GL_UNPACK_ROW_LENGTH, unpackRow);
    p_glColorMask(cmask[0], cmask[1], cmask[2], cmask[3]);
    if (p_glPolygonMode) p_glPolygonMode(GL_FRONT_AND_BACK, (GLenum)polyMode[0]);
    if (eBlend) p_glEnable(GL_BLEND); else p_glDisable(GL_BLEND);
    if (eDepth) p_glEnable(GL_DEPTH_TEST); else p_glDisable(GL_DEPTH_TEST);
    if (eCull) p_glEnable(GL_CULL_FACE); else p_glDisable(GL_CULL_FACE);
    if (eScis) p_glEnable(GL_SCISSOR_TEST); else p_glDisable(GL_SCISSOR_TEST);
    if (eSten) p_glEnable(GL_STENCIL_TEST); else p_glDisable(GL_STENCIL_TEST);
    if (eSrgb) p_glEnable(GL_FRAMEBUFFER_SRGB); else p_glDisable(GL_FRAMEBUFFER_SRGB);
}

/* ---------------------------------------------------------------- the swap hook */
/* the game's pointer to wglSwapBuffers: "var.Gl.SwapBuffersPtr" in the Address Library (0x498900 on 0.9.5.2) */
typedef BOOL (WINAPI *SwapFn)(HDC);
void overlay_mouse_menu_closed(void);
static SwapFn g_origSwap;

static BOOL WINAPI hearth_swap(HDC dc)
{
    if (!g_menuOpen && g_wasOpen && g_snapVn > 0 && g_snapFade > 0.01f) { g_fadeOutT0 = GetTickCount64(); g_fadeOutMs = (ULONGLONG)(g_snapFade * 1000.0f); }   /* 0.9.29: a fading screen closed */
    if (g_menuOpen) render_frame(dc, 1);
    else {
        if (toasts_active() || g_fadeOutMs) render_frame(dc, 0);
    }
    if (!g_menuOpen && g_wasOpen) {
        g_wasOpen = 0; InterlockedExchange(&g_shownPanel, -1); InterlockedExchange(&g_screen, -1); overlay_mouse_menu_closed(); InterlockedExchange(&g_textTyping, 0);
        if (g_keyCapture) { g_capPage = -2; key_capture_done(0); }   /* closed while waiting for a key */
    }
    return g_origSwap ? g_origSwap(dc) : FALSE;
}

/* Called about once a second from the hotkey thread: (re)points the game's
   swap pointer at Hearth once the game has set it up. */
void overlay_poll(HWND gameWnd)
{
    g_ovWnd = gameWnd;
    if (g_resFailed) return;
    static uint32_t swapRva; static int asked;
    if (!asked) { asked = 1; swapRva = addr_rva("var.Gl.SwapBuffersPtr"); if (!swapRva) hlog(L"[Menu] The game's swap pointer isn't known in this version: no in-game menu."); }
    if (!swapRva || g_exeSize < swapRva + 8) return;
    void *volatile *slot = (void *volatile *)(g_exeBase + swapRva);
    void *cur = *slot;
    if (!cur || cur == (void *)hearth_swap) return;
    /* only take over a pointer that points into a loaded module (OpenGL or a
       mod that took it over before us, which we then call on) */
    HMODULE owner = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)cur, &owner)) return;
    g_origSwap = (SwapFn)cur;
    if (InterlockedCompareExchangePointer(slot, (void *)hearth_swap, cur) == cur) {
        int first = !g_overlayActive;
        g_overlayActive = 1;
        wchar_t mod[MAX_PATH] = L"?"; GetModuleFileNameW(owner, mod, MAX_PATH);
        const wchar_t *base = wcsrchr(mod, L'\\');
        hlog(L"[Menu] In-game menu %ls (frames from %ls).", first ? L"ready" : L"re-attached", base ? base + 1 : mod);
        if (first) { const wchar_t *n = addrlib_notice(); if (n) notify(n, NOTE_BAD); }
    }
}

int overlay_active(void) { return g_overlayActive && !g_resFailed; }

/* While the menu is open the game window's input goes to the menu. */
static WNDPROC g_oldProc;
static LRESULT CALLBACK hearth_wndproc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (g_menuOpen && g_keyCapture) {   /* Keybinds tab: waiting for the key to bind */
        UINT vk = 0;
        switch (msg) {
        case WM_KEYDOWN: case WM_SYSKEYDOWN: vk = (UINT)wp; break;
        case WM_MBUTTONDOWN: vk = VK_MBUTTON; break;
        case WM_XBUTTONDOWN: vk = GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2; break;
        case WM_KEYUP: case WM_SYSKEYUP: case WM_CHAR: case WM_SYSCHAR: case WM_MBUTTONUP: case WM_XBUTTONUP:
            return msg == WM_XBUTTONUP ? TRUE : 0;
        }
        if (vk) {
            if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU || vk == VK_LCONTROL || vk == VK_RCONTROL ||
                vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_LMENU || vk == VK_RMENU || vk == VK_LWIN || vk == VK_RWIN)
                return 0;   /* a modifier on its own: wait for the main key */
            LONG r;
            if (vk == VK_ESCAPE) r = 0x20000;                               /* cancel */
            else if (vk == VK_BACK || vk == VK_DELETE) r = 0x10000;         /* no key */
            else {
                unsigned mods = (GetKeyState(VK_CONTROL) < 0 ? 1 : 0) | (GetKeyState(VK_SHIFT) < 0 ? 2 : 0) | (GetKeyState(VK_MENU) < 0 ? 4 : 0);
                r = 0x10000 | (LONG)(vk | mods << 8);
            }
            InterlockedExchange(&g_capResult, r);
            key_capture_done(vk);
            return msg == WM_XBUTTONDOWN ? TRUE : 0;
        }
    }
    if (g_menuOpen) {
        switch (msg) {
        case WM_MOUSEWHEEL: InterlockedExchangeAdd(&g_wheel, GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1 : -1); return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) { if (!overlay_screen_locked()) InterlockedExchange(&g_menuOpen, 0); }   /* 0.9.31: not a locked screen */
            else if (wp == VK_UP || wp == VK_DOWN || wp == VK_PRIOR || wp == VK_NEXT || wp == VK_HOME || wp == VK_END || wp == VK_DELETE)
                key_push(0xE000 | (LONG)wp);
            return 0;
        case WM_CHAR: {
            unsigned c = (unsigned)wp & 0xFF;
            if (c >= 128) { char a = (char)c; wchar_t wc = 0; MultiByteToWideChar(CP_ACP, 0, &a, 1, &wc, 1); key_push(wc); }
            else if (c >= 32 || c == 8 || c == 13 || c == 0x7F) key_push((LONG)c);
            return 0;
        }
        case WM_INPUT: case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK: case WM_MBUTTONDOWN: case WM_MBUTTONUP:
        case WM_XBUTTONDOWN: case WM_XBUTTONUP: case WM_MOUSEHWHEEL: case WM_KEYUP:
        case WM_SYSKEYDOWN: case WM_SYSKEYUP: case WM_SYSCHAR:
            return 0;
        }
    }
    return CallWindowProcA(g_oldProc, w, msg, wp, lp);
}

void overlay_attach_input(HWND gameWnd)
{
    if (g_oldProc || !gameWnd) return;
    g_oldProc = (WNDPROC)SetWindowLongPtrA(gameWnd, GWLP_WNDPROC, (LONG_PTR)hearth_wndproc);
    if (!g_oldProc) hlog(L"[Menu] Could not take the game window's input (error %lu).", GetLastError());
}

/* ---- keeping the mouse free while the menu is open ----
 * The game (and some mods) re-centre and confine the mouse every frame with
 * SetCursorPos and ClipCursor. While the menu is open those calls are held
 * back, so the menu's cursor can move. Done by pointing their import-table
 * entries at the functions below, in the game and in each loaded mod. */
typedef BOOL (WINAPI *SetCursorPosFn)(int, int);
typedef BOOL (WINAPI *ClipCursorFn)(const RECT *);
static SetCursorPosFn g_realSetCursorPos;
static ClipCursorFn g_realClipCursor;
typedef BOOL (WINAPI *GetCursorPosFn)(POINT *);
static GetCursorPosFn g_realGetCursorPos;
/* Where the game/mods last put the cursor. Mouse-look (e.g. a first-person
 * mod) reads the cursor, turns the camera by its distance from that spot and
 * snaps it back. While the menu is open the snap-back is held, so they are
 * shown the frozen spot instead of the real cursor: no movement, no spin. */
static volatile LONG g_lastSetX, g_lastSetY, g_haveLastSet;
static volatile LONG g_frozenX, g_frozenY, g_haveFrozen;
static BOOL WINAPI hold_SetCursorPos(int x, int y)
{
    InterlockedExchange(&g_lastSetX, x); InterlockedExchange(&g_lastSetY, y);
    InterlockedExchange(&g_haveLastSet, 1);
    return g_menuOpen ? TRUE : g_realSetCursorPos(x, y);
}
static BOOL WINAPI hold_GetCursorPos(POINT *pt)
{
    if (!g_menuOpen) { InterlockedExchange(&g_haveFrozen, 0); return g_realGetCursorPos(pt); }
    if (!pt) return FALSE;
    if (!g_haveFrozen) {
        POINT r = {0, 0};
        if (g_haveLastSet) { r.x = g_lastSetX; r.y = g_lastSetY; } else g_realGetCursorPos(&r);
        g_frozenX = r.x; g_frozenY = r.y; InterlockedExchange(&g_haveFrozen, 1);
    }
    pt->x = g_frozenX; pt->y = g_frozenY;
    return TRUE;
}
/* Menu closed: put the cursor back where mouse-look expects it, so the view
 * doesn't jump by however far the menu cursor travelled. */
void overlay_mouse_menu_closed(void)
{
    if (g_haveFrozen && g_realSetCursorPos) g_realSetCursorPos(g_frozenX, g_frozenY);
    InterlockedExchange(&g_haveFrozen, 0);
}
static BOOL WINAPI hold_ClipCursor(const RECT *r) { return g_realClipCursor(g_menuOpen ? NULL : r); }

static int iat_patch(HMODULE mod, const char *dll, const char *fn, void *repl)
{
    uint8_t *b = (uint8_t *)mod;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)b;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(b + dos->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dd->VirtualAddress) return 0;
    int n = 0;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd->VirtualAddress); d->Name; d++) {
        if (_stricmp((const char *)(b + d->Name), dll)) continue;
        IMAGE_THUNK_DATA64 *names = (IMAGE_THUNK_DATA64 *)(b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        IMAGE_THUNK_DATA64 *iat = (IMAGE_THUNK_DATA64 *)(b + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, iat++) {
            if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal)) continue;
            IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(b + names->u1.AddressOfData);
            if (strcmp((const char *)ibn->Name, fn)) continue;
            DWORD old;
            if (VirtualProtect(&iat->u1.Function, 8, PAGE_READWRITE, &old)) {
                iat->u1.Function = (ULONGLONG)(uintptr_t)repl;
                VirtualProtect(&iat->u1.Function, 8, old, &old);
                n++;
            }
        }
    }
    return n;
}

/* 0.9.25 (Colton: "disable attacking while in the map"): the game also reads the mouse buttons directly (GetAsyncKeyState), so a
   click on the full map - or anywhere in the menu - still swung your weapon. While the menu or a screen is open the GAME is told
   the mouse buttons are up (only the game's own import is redirected: mods and Hearth itself still see the real buttons). */
typedef SHORT (WINAPI *GetAsyncKeyStateFn)(int);
static GetAsyncKeyStateFn g_realGetAsyncKeyState;
static SHORT WINAPI hold_GetAsyncKeyState(int vk)
{
    if (g_menuOpen && (vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON || vk == VK_XBUTTON1 || vk == VK_XBUTTON2)) return 0;
    return g_realGetAsyncKeyState(vk);
}
void overlay_hold_mouse_setup(void)
{
    HMODULE u = GetModuleHandleW(L"user32.dll");
    g_realSetCursorPos = (SetCursorPosFn)(void *)GetProcAddress(u, "SetCursorPos");
    g_realClipCursor = (ClipCursorFn)(void *)GetProcAddress(u, "ClipCursor");
    g_realGetCursorPos = (GetCursorPosFn)(void *)GetProcAddress(u, "GetCursorPos");
    if (!g_realSetCursorPos || !g_realClipCursor || !g_realGetCursorPos) return;
    int n = 0;
    HMODULE mods[MOD_MAX + 1]; int mc = 0;
    mods[mc++] = (HMODULE)g_exeBase;
    for (int i = 0; i < g_modCount; i++) if (g_mods[i].module) mods[mc++] = g_mods[i].module;
    for (int i = 0; i < mc; i++) {
        n += iat_patch(mods[i], "user32.dll", "SetCursorPos", (void *)hold_SetCursorPos);
        n += iat_patch(mods[i], "user32.dll", "ClipCursor", (void *)hold_ClipCursor);
        n += iat_patch(mods[i], "user32.dll", "GetCursorPos", (void *)hold_GetCursorPos);
    }
    hlog(L"[Menu] Mouse is freed while the menu is open (%d import(s) redirected).", n);
    g_realGetAsyncKeyState = (GetAsyncKeyStateFn)(void *)GetProcAddress(u, "GetAsyncKeyState");
    if (g_realGetAsyncKeyState) { int k = iat_patch((HMODULE)g_exeBase, "user32.dll", "GetAsyncKeyState", (void *)hold_GetAsyncKeyState);
        hlog(L"[Menu] CHECK %ls: the game's mouse buttons are held up while the menu or a screen (the full map) is open (%d import redirected).", k ? L"ok" : L"FAIL", k); }
}
