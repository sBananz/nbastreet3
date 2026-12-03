/*
 * button_icons.c -- Nintendo Switch button prompts for NBA Street V3
 * (STREETV3NX_BUTTON_ICONS, default 1; 0 = the Xbox icons).
 *
 * V3 draws its prompts from 32x32 DXT3 shapes (SHPX type 0x61) that every
 * frontend screen carries in its own atlas: fe\anims.viv / animsbh.viv (the
 * menus: f_MAIN_*, f_CMN_i_ControlsXBOX, popup, ...), ovl.viv / ovlbh.viv
 * (pause and in-match overlays: f_PAUS_*, f_POVL_*) and hud.viv (the match
 * HUD: ButtonA / B / X / Back.xsh). The archives hold the GameCube and PS2
 * icons too; the APT screens pick the Xbox ones. Each shape becomes a texture
 * of its own, uploaded unswizzled (DXT), so the guest's bytes are the file's.
 *
 * Instead of rewriting ~100 RefPack-compressed archives (Vol. 2 patches one
 * palettised atlas in fe\xacommon.bin; V3 has no such file), the renderer
 * asks here when it creates a 32x32 DXT3 texture (vkr_backend.c): its level
 * 0 (1024 bytes) is hashed (FNV-1a 64) and looked up among the 25 Xbox icons
 * measured from the NTSC disc (tools: scratch scan of the five archives,
 * 2026-11-30). A match is decoded and repainted as the Switch button that
 * presses it, in the same drawing as SSX3NX / NBASV2NX (strokes, a dark round
 * button, white letter); anything else is left alone. One hash per new small
 * texture, nothing per frame.
 *
 * Labels follow this port's controls:
 *   menus (anims / ovl)  STREETV3NX_MENU_AB (default on) exchanges A and B in
 *                        the menus, so the A / B icons -- confirm / back --
 *                        read A / B. X / Y are by position (Xbox X = Switch Y,
 *                        Y = X). STREETV3NX_ICONS_MENU_AB=0 or MENU_AB=0: by
 *                        position (A icon = B, B = A).
 *   match HUD (hud.viv)  by position: the pad is laid out that way in a match
 *                        (Xbox A = Switch B = pass, B = Switch A = shoot).
 *   STREETV3NX_PS2_CONTROLS=1: by label everywhere (A B X Y).
 *   Back, Start          -, +
 *   Black, White         L, R -- drawn as a rounded shoulder button (the
 *                        Controller Layout's TURBO row: L and R are turbo).
 *                        White drawn in the bottom prompt bar is the menus'
 *                        Help prompt: L+R there (streetv3_IconPaintBar).
 *   Help (White ring)    L+R with shoulder turbo (the default: any two of L /
 *                        R / ZL / ZR press White), else R.
 *   hud.viv ButtonLR     L+R (the Gamebreaker) either way.
 * The Controller Layout screen shares its A / B icons with the popups and the
 * pause menu (the same bytes), so it reads the menus' way.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* ── Drawing (after SSX3NX / NBASV2NX button_icons.c) ──────────────────── */

typedef struct { float x0, y0, x1, y1; } Seg;
#define MAXSEG 40
typedef struct { Seg s[MAXSEG]; int n; float aspect; } Glyph;

static void g_line(Glyph *g, float x0, float y0, float x1, float y1)
{
    if (g->n < MAXSEG) {
        Seg *s = &g->s[g->n++];
        s->x0 = x0; s->y0 = y0; s->x1 = x1; s->y1 = y1;
    }
}

static void g_bowl(Glyph *g, float x, float cy, float r, float xr)
{
    int i, n = 10;
    float px, py = cy - r;
    g_line(g, x, cy - r, xr, cy - r);
    px = xr;
    for (i = 1; i <= n; i++) {
        float a = -1.5707963f + 3.1415927f * i / n;
        float qx = xr + r * cosf(a), qy = cy + r * sinf(a);
        g_line(g, px, py, qx, qy);
        px = qx; py = qy;
    }
    g_line(g, px, py, x, cy + r);
}

static void glyph_make(Glyph *g, char c)
{
    memset(g, 0, sizeof *g);
    g->aspect = 0.78f;
    switch (c) {
    case 'A':
        g_line(g, 0.0f, 1.0f, 0.5f, 0.0f);
        g_line(g, 0.5f, 0.0f, 1.0f, 1.0f);
        g_line(g, 0.2f, 0.66f, 0.8f, 0.66f);
        g->aspect = 0.86f;
        break;
    case 'B':
        g_line(g, 0.0f, 0.0f, 0.0f, 1.0f);
        g_bowl(g, 0.0f, 0.235f, 0.235f, 0.58f);
        g_bowl(g, 0.0f, 0.74f, 0.26f, 0.64f);
        break;
    case 'X':
        g_line(g, 0.0f, 0.0f, 1.0f, 1.0f);
        g_line(g, 1.0f, 0.0f, 0.0f, 1.0f);
        g->aspect = 0.84f;
        break;
    case 'Y':
        g_line(g, 0.0f, 0.0f, 0.5f, 0.52f);
        g_line(g, 1.0f, 0.0f, 0.5f, 0.52f);
        g_line(g, 0.5f, 0.52f, 0.5f, 1.0f);
        g->aspect = 0.86f;
        break;
    case '+':
        g_line(g, 0.5f, 0.0f, 0.5f, 1.0f);
        g_line(g, 0.0f, 0.5f, 1.0f, 0.5f);
        g->aspect = 1.0f;
        break;
    case '-':
        g_line(g, 0.0f, 0.5f, 1.0f, 0.5f);
        g->aspect = 1.0f;
        break;
    case 'L':                           /* after NBASV2NX button_icons.c */
        g_line(g, 0.0f, 0.0f, 0.0f, 1.0f);
        g_line(g, 0.0f, 1.0f, 0.95f, 1.0f);
        g->aspect = 0.66f;
        break;
    case 'R':
        g_line(g, 0.0f, 0.0f, 0.0f, 1.0f);
        g_bowl(g, 0.0f, 0.26f, 0.26f, 0.6f);
        g_line(g, 0.45f, 0.52f, 1.0f, 1.0f);
        break;
    }
}

static float seg_dist(float px, float py, const Seg *s)
{
    float dx = s->x1 - s->x0, dy = s->y1 - s->y0;
    float l2 = dx * dx + dy * dy, t = 0.0f;
    if (l2 > 0.0f) {
        t = ((px - s->x0) * dx + (py - s->y0) * dy) / l2;
        t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    }
    dx = s->x0 + t * dx - px;
    dy = s->y0 + t * dy - py;
    return sqrtf(dx * dx + dy * dy);
}

/* One letter, centred at (cx, cy), h tall, strokes `stroke` wide. */
typedef struct { Glyph g; float x, y, w, h, stroke; } Letter;

static void letter_make(Letter *l, char c, float cx, float cy, float h, float stroke)
{
    glyph_make(&l->g, c);
    l->h = h;
    l->w = h * l->g.aspect;
    l->x = cx - l->w * 0.5f;
    l->y = cy - h * 0.5f;
    l->stroke = stroke;
}

static int letter_hit(const Letter *l, float px, float py)
{
    float half = l->stroke * 0.5f;
    float ix = l->x + half, iy = l->y + half;
    float iw = l->w - l->stroke, ih = l->h - l->stroke;
    int k;
    if (iw < 0.01f) iw = 0.01f;
    if (ih < 0.01f) ih = 0.01f;
    for (k = 0; k < l->g.n; k++) {
        const Seg *s = &l->g.s[k];
        Seg p = { ix + s->x0 * iw, iy + s->y0 * ih, ix + s->x1 * iw, iy + s->y1 * ih };
        if (seg_dist(px, py, &p) <= half)
            return 1;
    }
    return 0;
}

/* ── The icons ─────────────────────────────────────────────────────────── */

enum { K_A, K_B, K_X, K_Y, K_BACK, K_START, K_BLACK, K_WHITE, K_LR, K_HELP, K_COUNT };

static const struct { uint64_t fnv; uint8_t kind, hud; } s_icons[] = {
    /* menus and overlays (anims.viv, ovl.viv; the bh copies are the same) */
    { 0xFA3669A7279FDD63ull, K_A, 0 },  /* ControlsXBOX, PAUS_0140, POVL, popup */
    { 0x5D9655C5DEBA470Bull, K_A, 0 },  /* LIBRARY, OVL_0600, SC_Final */
    { 0x64312D3E0798D63Bull, K_A, 0 },  /* OVL_0601, REP_RepUpdate, SC_congratulations */
    { 0x1B279B48B7AB4840ull, K_A, 0 },  /* MAIN_0300 / 0400 */
    { 0x1CC3BD1F9CCAE294ull, K_A, 0 },  /* PAUS_0130 */
    { 0x5F24C8E547947487ull, K_A, 0 },  /* PAUS_0130 */
    { 0x7E91EF8D92FC271Dull, K_B, 0 },  /* ControlsXBOX, POVL, popup */
    { 0x8EAEAE6E387214D7ull, K_B, 0 },  /* LIBRARY */
    { 0x4CEFA0B2BD9AD8D3ull, K_B, 0 },  /* MAIN_0300 / 0400 */
    { 0xAA79DB4EFC56FD69ull, K_X, 0 },  /* ControlsXBOX, popup */
    { 0xC52920BE347A006Dull, K_X, 0 },  /* LIBRARY */
    { 0xD89FF450124FE866ull, K_X, 0 },  /* MAIN_0300 / 0400 */
    { 0xDB7520391A84DADCull, K_X, 0 },  /* POVL_ControlsXBOX */
    { 0xDBF5379566357A1Full, K_Y, 0 },  /* ControlsXBOX, POVL, popup */
    { 0x8837B2B30C839479ull, K_Y, 0 },  /* LIBRARY */
    { 0x7F4297A121CF6DDBull, K_BACK, 0 },   /* ControlsXBOX, LIBRARY */
    { 0x877770EEEF9494E8ull, K_BACK, 0 },   /* MAIN_0300 / 0400 */
    { 0x512D2BB1F7573617ull, K_START, 0 },  /* SM_Skills */
    { 0x2639FF375B878DA2ull, K_START, 0 },  /* ControlsXBOX, POVL, popup */
    { 0xD9D3258BD335B278ull, K_START, 0 },  /* LIBRARY */
    { 0xC1A131D0B4DAD5FBull, K_START, 0 },  /* MAIN_0300 / 0400 */
    /* White and Black (scratch scan of the same archives, 2026-12-01: every
     * 32x32 DXT3 shape not above, decoded and looked at). The white ring is
     * the menus' Help prompt; the glossy white button and the dark square
     * stand beside the Controller Layout / popup text. */
    { 0xB49E15994B2AD97Bull, K_HELP, 0 },   /* MAIN_0300 / 0400, PAUS_0130, LIBRARY: Help */
    { 0x8C8677825766EB62ull, K_WHITE, 0 },  /* ControlsXBOX, LIBRARY */
    { 0xB5B2E0B82D5BA66Bull, K_WHITE, 0 },  /* POVL_ControlsXBOX */
    { 0xF644203B1F5F67DBull, K_BLACK, 0 },  /* ControlsXBOX, CT_0100, popup, LIBRARY */
    /* The glossy black ball (the Help page's right column, 5th row): drawn
     * as the Switch minus button, by request (2026-12-03). */
    { 0xFC033D42E0237BAAull, K_BACK, 0 },   /* LIBRARY, popup, POVL_ControlsXBOX */
    /* the match HUD (hud.viv) */
    { 0x51268C9D76A3C9E3ull, K_A, 1 },      /* ButtonA.xsh */
    { 0xA594613A11E5091Aull, K_B, 1 },      /* ButtonB.xsh */
    { 0x379671A357C5A35Eull, K_X, 1 },      /* ButtonX.xsh */
    { 0xECD181AB8836D9B3ull, K_BACK, 1 },   /* ButtonBack.xsh */
    { 0x117B021566473B3Dull, K_LR, 1 },     /* ButtonLR.xsh, the XBOX shape */
};
#define NICONS ((int)(sizeof s_icons / sizeof s_icons[0]))

static int env_is(const char *name, char v, int dflt)
{
    const char *e = getenv(name);
    return e && *e ? e[0] == v : dflt;
}

static int s_on = -1;
static const char *s_label[2][K_COUNT];     /* [hud][kind] */
static unsigned s_done;

static void labels_init(void)
{
    int ps2 = env_is("STREETV3NX_PS2_CONTROLS", '1', 0);
    int menu_ab = !ps2 && !env_is("STREETV3NX_MENU_AB", '0', 0)
                  && !env_is("STREETV3NX_ICONS_MENU_AB", '0', 0);
    /* main.c defaults SSX3NX_SHOULDER_TURBO to 1 (toolkit xinput_device.c);
     * env.txt STREETV3NX_SHOULDER_TURBO=0 is mirrored onto it. */
    int turbo = !env_is("SSX3NX_SHOULDER_TURBO", '0', 0)
                && !env_is("STREETV3NX_SHOULDER_TURBO", '0', 0);
    int hud;
    s_on = !env_is("STREETV3NX_BUTTON_ICONS", '0', 0);
    for (hud = 0; hud < 2; hud++) {
        int ab = ps2 || (!hud && menu_ab);      /* A icon reads A */
        s_label[hud][K_A] = ab ? "A" : "B";
        s_label[hud][K_B] = ab ? "B" : "A";
        s_label[hud][K_X] = ps2 ? "X" : "Y";
        s_label[hud][K_Y] = ps2 ? "Y" : "X";
        s_label[hud][K_BACK] = "-";
        s_label[hud][K_START] = "+";
        s_label[hud][K_BLACK] = "L";
        s_label[hud][K_WHITE] = "R";
        s_label[hud][K_HELP] = turbo ? "L+R" : "R";
        s_label[hud][K_LR] = "L+R";
    }
    fprintf(stderr, "[ICONS] Switch button prompts %s (menus: A icon = %s, match HUD: A icon = %s,"
            " Help = %s, Black / White = %s / %s)\n",
            s_on ? "on" : "off (STREETV3NX_BUTTON_ICONS=0)", s_label[0][K_A], s_label[1][K_A],
            s_label[0][K_HELP], s_label[0][K_BLACK], s_label[0][K_WHITE]);
}

static uint64_t fnv64(const uint8_t *p, size_t n)
{
    uint64_t h = 0xCBF29CE484222325ull;
    size_t i;
    for (i = 0; i < n; i++)
        h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}

/* A Switch shoulder-button prompt ("L", "R", "L+R"), as NBASV2NX draws its
 * L / R tiles: a dark rounded rectangle with a light rim and white letters,
 * a '+' between them smaller. The Xbox Black / White art is a round button
 * (or a ring) whose top and bottom would show past a flatter shape, so the
 * original is cleared and the badge drawn over the whole width of its
 * opaque box, 0.7 of that high, centred on it. */
#define MAXTXT 4
static void shoulder_paint(uint32_t *px, int w, int h, const char *label)
{
    const int SS = 4;
    Letter L[MAXTXT];
    int x, y, i, n = (int)strlen(label), x0 = w, y0 = h, x1 = -1, y1 = -1;
    float cx, cy, hw, hh, rr, rim, th, stroke, tw = 0.0f, gap, tx;
    if (n > MAXTXT)
        n = MAXTXT;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
            if ((px[y * w + x] >> 24) >= 200) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
    if (x1 < x0 + 8 || y1 < y0 + 8)
        return;
    hw = (float)(x1 - x0 + 1) * 0.5f;
    cx = x0 + hw;
    cy = y0 + (float)(y1 - y0 + 1) * 0.5f;
    hh = hw * 0.70f;
    rr = hh * 0.55f;
    rim = hh < 7.0f ? 1.1f : 1.4f;
    th = 2.0f * hh * (n > 2 ? 0.50f : 0.62f);
    stroke = th * (n > 2 ? 0.20f : 0.22f);
    if (stroke < 1.5f) stroke = 1.5f;
    gap = th * 0.14f;
    for (i = 0; i < n; i++) {
        float lh = (label[i] == '+' && n > 1) ? th * 0.62f : th;
        letter_make(&L[i], label[i], 0.0f, cy, lh, label[i] == '+' ? stroke * 0.85f : stroke);
        tw += L[i].w + (i ? gap : 0.0f);
    }
    tx = cx - tw * 0.5f;
    for (i = 0; i < n; i++) {
        L[i].x = tx;
        tx += L[i].w + gap;
    }
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            float g = 0.0f, a = 0.0f;
            int sx, sy;
            for (sy = 0; sy < SS; sy++)
                for (sx = 0; sx < SS; sx++) {
                    float qx = x + (sx + 0.5f) / SS, qy = y + (sy + 0.5f) / SS;
                    float ex = fabsf(qx - cx) - (hw - 0.25f - rr), ey = fabsf(qy - cy) - (hh - rr);
                    float ox = ex > 0.0f ? ex : 0.0f, oy = ey > 0.0f ? ey : 0.0f;
                    float in = ex > ey ? ex : ey, d, c;
                    int hit = 0;
                    d = sqrtf(ox * ox + oy * oy) + (in < 0.0f ? in : 0.0f) - rr;
                    if (d > 0.0f)
                        continue;
                    for (i = 0; i < n && !hit; i++)
                        hit = letter_hit(&L[i], qx, qy);
                    if (hit)
                        c = 250.0f;
                    else if (d > -rim)
                        c = 128.0f;                                     /* light rim */
                    else
                        c = 78.0f - 36.0f * ((qy - (cy - hh)) / (2.0f * hh)); /* dark body */
                    g += c;
                    a += 1.0f;
                }
            if (a > 0.0f) {
                uint32_t v = (uint32_t)(g / a + 0.5f);
                px[y * w + x] = ((uint32_t)(255.0f * a / (SS * SS) + 0.5f) << 24) | (v << 16) | (v << 8) | v;
            } else
                px[y * w + x] = 0u;
        }
}

/* Repaint one 32x32 icon (ARGB, A in the top byte) in place. The original's
 * opaque disc gives the place: its box's top-left corner and the smaller
 * side (the drop shadow only reaches right / down). Outside the new disc the
 * original stays (its dark outline and shadow); inside, a dark Switch button
 * with a light rim and the white label, 4x4 supersampled and blended over
 * the edge. */
static void icon_paint(uint32_t *px, int w, int h, const char *label)
{
    const int SS = 4;
    int x, y, x0 = w, y0 = h, x1 = -1, y1 = -1;
    float cx, cy, r, rim, th, stroke;
    Letter L;
    if (label[0] == 'L' || label[0] == 'R') {
        shoulder_paint(px, w, h, label);
        return;
    }
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
            if ((px[y * w + x] >> 24) >= 200) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
    if (x1 < x0 + 8 || y1 < y0 + 8)
        return;
    r = (float)((x1 - x0 < y1 - y0 ? x1 - x0 : y1 - y0) + 1) * 0.5f;
    cx = x0 + r;
    cy = y0 + r;
    r -= 0.25f;
    rim = r < 10.0f ? 1.1f : 1.4f;
    th = 2.0f * r * (label[0] == '+' || label[0] == '-' ? 0.44f : 0.52f);
    stroke = th * 0.22f;
    if (stroke < 1.7f) stroke = 1.7f;
    letter_make(&L, label[0], cx, cy, th, stroke);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            float g = 0.0f, a = 0.0f;
            int sx, sy;
            for (sy = 0; sy < SS; sy++)
                for (sx = 0; sx < SS; sx++) {
                    float qx = x + (sx + 0.5f) / SS, qy = y + (sy + 0.5f) / SS;
                    float d = sqrtf((qx - cx) * (qx - cx) + (qy - cy) * (qy - cy)) - r, c;
                    if (d > 0.0f)
                        continue;
                    if (letter_hit(&L, qx, qy))
                        c = 250.0f;
                    else if (d > -rim)
                        c = 128.0f;                                     /* light rim */
                    else
                        c = 78.0f - 36.0f * ((qy - (cy - r)) / (2.0f * r)); /* dark body */
                    g += c;
                    a += 1.0f;
                }
            if (a > 0.0f) {
                uint32_t o = px[y * w + x];
                float cov = a / (SS * SS), v = g / a;
                float oa = (float)(o >> 24);
                float orr = (float)((o >> 16) & 0xFF), og = (float)((o >> 8) & 0xFF), ob = (float)(o & 0xFF);
                float na = 255.0f * cov + oa * (1.0f - cov);
                uint32_t R = (uint32_t)(v * cov + orr * (1.0f - cov) + 0.5f);
                uint32_t G = (uint32_t)(v * cov + og * (1.0f - cov) + 0.5f);
                uint32_t B = (uint32_t)(v * cov + ob * (1.0f - cov) + 0.5f);
                px[y * w + x] = ((uint32_t)(na + 0.5f) << 24) | (R << 16) | (G << 8) | B;
            }
        }
}

/* The renderer's question for a new texture: dxt = its DXT kind and level 0
 * (w x h). 1 when it is an Xbox prompt icon (and BUTTON_ICONS is on); then
 * streetv3_IconPaint repaints its decoded pixels. */
int streetv3_IconMatch(const void *dxt, int kind, uint32_t w, uint32_t h)
{
    uint64_t f;
    int i;
    if (s_on < 0)
        labels_init();
    if (!s_on || kind != 3 || w != 32 || h != 32 || !dxt)
        return -1;
    f = fnv64((const uint8_t *)dxt, 32 * 32);   /* DXT3: one byte a texel */
    for (i = 0; i < NICONS; i++)
        if (s_icons[i].fnv == f)
            return i;
    return -1;
}

/* 1 for the menus' A / B prompt (not the match HUD's): seeing one drawn is
 * how the renderer tells a menu or pause screen from the match
 * (vkr_backend.c streetv3_MenuContext, for the pad-level menu A/B swap). */
int streetv3_IconIsMenuAB(int icon)
{
    return icon >= 0 && icon < NICONS && !s_icons[icon].hud && s_icons[icon].kind <= 1;
}

void streetv3_IconPaint(int icon, uint32_t *argb, uint32_t w, uint32_t h)
{
    if (icon < 0 || icon >= NICONS)
        return;
    icon_paint(argb, (int)w, (int)h, s_label[s_icons[icon].hud][s_icons[icon].kind]);
    if (s_done++ < 32)
        fprintf(stderr, "[ICONS] prompt %016llX (%s, %s) -> Switch %s\n",
                (unsigned long long)s_icons[icon].fnv,
                (const char *[]){ "A", "B", "X", "Y", "Back", "Start", "Black", "White",
                                  "Black+White", "Help" }[s_icons[icon].kind],
                s_icons[icon].hud ? "match HUD" : "menus", s_label[s_icons[icon].hud][s_icons[icon].kind]);
}

/* The White button (the glossy ball, 8C86 / B5B2) is one texture for two
 * jobs: the bottom prompt bar's Help (L+R with shoulder turbo) and, on the
 * Help / Controller Layout pages, the White button itself (R). The renderer
 * asks this for a 32x32 prompt it draws in the bottom band of the screen
 * and then draws a second copy painted by streetv3_IconPaintBar. */
int streetv3_IconBarVariant(int icon)
{
    return icon >= 0 && icon < NICONS && !s_icons[icon].hud && s_icons[icon].kind == K_WHITE;
}

void streetv3_IconPaintBar(int icon, uint32_t *argb, uint32_t w, uint32_t h)
{
    static unsigned said;
    if (!streetv3_IconBarVariant(icon))
        return;
    icon_paint(argb, (int)w, (int)h, s_label[0][K_HELP]);
    if (said++ < 4)
        fprintf(stderr, "[ICONS] prompt %016llX (White, menus) in the prompt bar -> Switch %s (Help)\n",
                (unsigned long long)s_icons[icon].fnv, s_label[0][K_HELP]);
}

/* ── The controller picture (Controller Layout, pause Controls) ───────────
 *
 * The frontend's Controller Layout screen (fe\anims.viv
 * f_CMN_i_ControlsXBOX, shape 20) and the pause menu's controls page
 * (fe\ovl.viv f_POVL_i_ControlsXBOX, shape 20) draw the Xbox controller "S"
 * from a 256x256 DXT3 texture each, with a soft glow round it (white on the
 * frontend, gold in the pause menu). The renderer asks here when it creates
 * a 256x256 DXT3 texture (vkr_backend.c): level 0 (65536 bytes) hashed
 * (FNV-1a 64) against the two measured from the NTSC disc. A match becomes a
 * Pro Controller from a picture (assets/pro_controller.png, built in; or
 * <RECOMP_SYSTEM_DIR>/icons/pro_controller.png, any size framed like it).
 *
 * The screens' callout lines point at fixed places in the picture, so the
 * picture is warped to them (a thin-plate spline, as NBASV2NX): the left
 * stick, D-pad and right stick land on the Xbox ones, X Y A B on the Xbox
 * Y X B A (the face buttons by position, as the pad reads them), ZL / ZR on
 * the top edge, plus the grips and sides so it fills the same outline. The
 * glow is drawn again round the new outline in the original's own colour
 * and strength (measured from the decoded texture). Black / White and Back /
 * Start have no Pro Controller part where the Xbox has them.
 * STREETV3NX_PRO_CONTROLLER=0: the Xbox picture. */

/* Source points: pro_controller.png at 880 x 656. */
static const float k_pro_src[][2] = {
    { 235, 222 }, { 323, 316 }, { 515, 316 },              /* left stick, D-pad, right stick */
    { 617, 177 }, { 566, 222 }, { 670, 222 }, { 617, 267 }, /* X Y A B */
    { 255,  45 }, { 625,  45 },                            /* ZL, ZR */
    { 195, 505 }, { 690, 505 },                            /* grips */
    { 100, 300 }, { 783, 300 },                            /* sides */
};
#define PAD_NP ((int)(sizeof k_pro_src / sizeof k_pro_src[0]))
/* Destination: the texels of each Xbox part (Xbox Y X B A for Pro X Y A B). */
static const struct { uint64_t fnv; const char *where; float dst[PAD_NP][2]; } k_pads[] = {
    { 0x6EFC1D55CECEBA49ull, "Controller Layout",
      { { 68, 100 }, { 99, 137 }, { 156, 135 },
        { 185, 87 }, { 169, 101 }, { 199, 101 }, { 184, 116 },
        { 70, 61 }, { 186, 61 }, { 43, 203 }, { 207, 203 }, { 34, 130 }, { 224, 130 } } },
    { 0xAA517A7ECE0E6B05ull, "pause Controls",
      { { 60, 90 }, { 95, 130 }, { 161, 128 },
        { 197, 72 }, { 179, 89 }, { 213, 89 }, { 197, 107 },
        { 60, 42 }, { 196, 42 }, { 32, 210 }, { 227, 210 }, { 15, 133 }, { 244, 133 } } },
};
#define NPADS ((int)(sizeof k_pads / sizeof k_pads[0]))
static uint32_t *s_pad_px[NPADS];             /* finished pictures, ARGB */
static int s_pad_on = -1;

static float tps_u(float r2) { return r2 > 0.0f ? 0.5f * r2 * logf(r2) : 0.0f; }

/* n x n augmented (n + 1 columns) by Gauss-Jordan with pivoting. */
static int solve(double *m, int n)
{
    int c, r, k;
    for (c = 0; c < n; c++) {
        int p = c;
        for (r = c + 1; r < n; r++)
            if (fabs(m[r * (n + 1) + c]) > fabs(m[p * (n + 1) + c])) p = r;
        if (fabs(m[p * (n + 1) + c]) < 1e-12) return 0;
        if (p != c)
            for (k = 0; k <= n; k++) {
                double t = m[c * (n + 1) + k]; m[c * (n + 1) + k] = m[p * (n + 1) + k]; m[p * (n + 1) + k] = t;
            }
        for (r = 0; r < n; r++)
            if (r != c) {
                double f = m[r * (n + 1) + c] / m[c * (n + 1) + c];
                for (k = c; k <= n; k++) m[r * (n + 1) + k] -= f * m[c * (n + 1) + k];
            }
    }
    for (r = 0; r < n; r++) m[r * (n + 1) + n] /= m[r * (n + 1) + r];
    return 1;
}

#if defined(STREETV3NX_HAVE_PNG)
#include <png.h>
extern const unsigned char streetv3_pro_png[];
extern const unsigned int streetv3_pro_png_len;

/* The picture as straight RGBA (malloc'd): the SD card's, else built in. */
static uint8_t *pro_load(int *w, int *h)
{
    char path[700];
    const char *sys = getenv("RECOMP_SYSTEM_DIR");
    png_image im;
    uint8_t *px;
    int i;
    for (i = 0; i < 2; i++) {
        memset(&im, 0, sizeof im);
        im.version = PNG_IMAGE_VERSION;
        if (i == 0) {
            if (!sys || !*sys) continue;
            snprintf(path, sizeof path, "%s/icons/pro_controller.png", sys);
            if (!png_image_begin_read_from_file(&im, path)) continue;
        } else {
            if (!streetv3_pro_png_len
                || !png_image_begin_read_from_memory(&im, streetv3_pro_png, streetv3_pro_png_len))
                return NULL;
            snprintf(path, sizeof path, "built-in");
        }
        im.format = PNG_FORMAT_RGBA;
        px = (uint8_t *)malloc(PNG_IMAGE_SIZE(im));
        if (px && png_image_finish_read(&im, NULL, px, 0, NULL) && im.width >= 64 && im.height >= 64) {
            *w = (int)im.width; *h = (int)im.height;
            fprintf(stderr, "[ICONS] Pro Controller picture: %s (%dx%d)\n", path, *w, *h);
            return px;
        }
        free(px);
        png_image_free(&im);
    }
    return NULL;
}
#else
static uint8_t *pro_load(int *w, int *h) { (void)w; (void)h; return NULL; }
#endif

/* Build pad p's picture over orig (the decoded Xbox one, ARGB 256x256). */
static uint32_t *pad_build(int p, const uint32_t *orig)
{
    enum { N = PAD_NP + 3, G = 257 };
    static double mx[N * (N + 1)], my[N * (N + 1)];
    static float mapu[G * G], mapv[G * G];
    static float body[256 * 256][4];            /* straight rgb, alpha 0..1 */
    static float tmp[256 * 256], blur[256 * 256];
    const float (*d)[2] = k_pads[p].dst;
    uint8_t *src;
    uint32_t *out;
    int w, h, i, j, x, y;
    float sx, sy, gcol[3] = { 0, 0, 0 }, gw = 0, peak = 0;

    if (!(src = pro_load(&w, &h)))
        return NULL;
    sx = (float)w / 880.0f; sy = (float)h / 656.0f;

    /* The spline from texels to picture pixels. */
    memset(mx, 0, sizeof mx); memset(my, 0, sizeof my);
    for (i = 0; i < PAD_NP; i++) {
        for (j = 0; j < PAD_NP; j++) {
            float dx = d[i][0] - d[j][0], dy = d[i][1] - d[j][1];
            mx[i * (N + 1) + j] = my[i * (N + 1) + j] = tps_u(dx * dx + dy * dy);
        }
        mx[i * (N + 1) + PAD_NP] = my[i * (N + 1) + PAD_NP] = 1;
        mx[i * (N + 1) + PAD_NP + 1] = my[i * (N + 1) + PAD_NP + 1] = d[i][0];
        mx[i * (N + 1) + PAD_NP + 2] = my[i * (N + 1) + PAD_NP + 2] = d[i][1];
        mx[PAD_NP * (N + 1) + i] = my[PAD_NP * (N + 1) + i] = 1;
        mx[(PAD_NP + 1) * (N + 1) + i] = my[(PAD_NP + 1) * (N + 1) + i] = d[i][0];
        mx[(PAD_NP + 2) * (N + 1) + i] = my[(PAD_NP + 2) * (N + 1) + i] = d[i][1];
        mx[i * (N + 1) + N] = k_pro_src[i][0] * sx;
        my[i * (N + 1) + N] = k_pro_src[i][1] * sy;
    }
    if (!solve(mx, N) || !solve(my, N)) { free(src); return NULL; }
    /* Evaluated at the texel corners; the smooth map is interpolated between. */
    for (y = 0; y < G; y++)
        for (x = 0; x < G; x++) {
            double su = mx[PAD_NP * (N + 1) + N] + mx[(PAD_NP + 1) * (N + 1) + N] * x
                      + mx[(PAD_NP + 2) * (N + 1) + N] * y;
            double sv = my[PAD_NP * (N + 1) + N] + my[(PAD_NP + 1) * (N + 1) + N] * x
                      + my[(PAD_NP + 2) * (N + 1) + N] * y;
            int k;
            for (k = 0; k < PAD_NP; k++) {
                float dx = x - d[k][0], dy = y - d[k][1], uu = tps_u(dx * dx + dy * dy);
                su += mx[k * (N + 1) + N] * uu;
                sv += my[k * (N + 1) + N] * uu;
            }
            mapu[y * G + x] = (float)su; mapv[y * G + x] = (float)sv;
        }

    /* Warp: 4 x 4 bilinear samples a texel, colour weighted by alpha. */
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++) {
            const float *u0 = &mapu[y * G + x], *v0 = &mapv[y * G + x];
            float acc[4] = { 0, 0, 0, 0 };
            int ssx, ssy, c;
            for (ssy = 0; ssy < 4; ssy++)
                for (ssx = 0; ssx < 4; ssx++) {
                    float fx = (ssx + 0.5f) / 4, fy = (ssy + 0.5f) / 4;
                    float u = (u0[0] * (1 - fx) + u0[1] * fx) * (1 - fy) + (u0[G] * (1 - fx) + u0[G + 1] * fx) * fy - 0.5f;
                    float v = (v0[0] * (1 - fx) + v0[1] * fx) * (1 - fy) + (v0[G] * (1 - fx) + v0[G + 1] * fx) * fy - 0.5f;
                    int iu = (int)floorf(u), iv = (int)floorf(v);
                    float fu = u - iu, fv = v - iv;
                    for (c = 0; c < 4; c++) {
                        int qx = iu + (c & 1), qy = iv + (c >> 1);
                        float wgt = ((c & 1) ? fu : 1 - fu) * ((c >> 1) ? fv : 1 - fv), a;
                        const uint8_t *s;
                        if (qx < 0 || qy < 0 || qx >= w || qy >= h) continue;
                        s = src + ((size_t)qy * w + qx) * 4;
                        a = s[3] * wgt;
                        acc[0] += s[0] * a; acc[1] += s[1] * a; acc[2] += s[2] * a; acc[3] += a;
                    }
                }
            {
                float *b = body[y * 256 + x];
                if (acc[3] > 0) { b[0] = acc[0] / acc[3]; b[1] = acc[1] / acc[3]; b[2] = acc[2] / acc[3]; }
                else b[0] = b[1] = b[2] = 0;
                b[3] = acc[3] / (16.0f * 255.0f);
            }
        }
    free(src);

    /* The original glow: colour (alpha-weighted) and strength (a high
     * percentile, by histogram) of its half-transparent texels. */
    {
        static unsigned hist[256];
        unsigned n = 0, k, run = 0;
        memset(hist, 0, sizeof hist);
        for (i = 0; i < 256 * 256; i++) {
            unsigned a = orig[i] >> 24;
            if (a > 16 && a < 170) {
                gcol[0] += (float)((orig[i] >> 16) & 255) * a;
                gcol[1] += (float)((orig[i] >> 8) & 255) * a;
                gcol[2] += (float)(orig[i] & 255) * a;
                gw += a; hist[a]++; n++;
            }
        }
        if (gw > 0) { gcol[0] /= gw; gcol[1] /= gw; gcol[2] /= gw; }
        for (k = 0; k < 256 && n; k++) {
            run += hist[k];
            if (run >= n * 9 / 10) { peak = k / 255.0f; break; }
        }
    }

    /* Glow alpha: the new outline blurred (Gaussian, sigma 3), doubled. */
    {
        float kern[17], ks = 0;
        for (i = 0; i < 17; i++) { kern[i] = expf(-(float)((i - 8) * (i - 8)) / 18.0f); ks += kern[i]; }
        for (i = 0; i < 17; i++) kern[i] /= ks;
        for (y = 0; y < 256; y++)
            for (x = 0; x < 256; x++) {
                float s = 0;
                for (i = -8; i <= 8; i++) {
                    int xx = x + i;
                    if (xx >= 0 && xx < 256) s += body[y * 256 + xx][3] * kern[i + 8];
                }
                tmp[y * 256 + x] = s;
            }
        for (y = 0; y < 256; y++)
            for (x = 0; x < 256; x++) {
                float s = 0;
                for (i = -8; i <= 8; i++) {
                    int yy = y + i;
                    if (yy >= 0 && yy < 256) s += tmp[yy * 256 + x] * kern[i + 8];
                }
                blur[y * 256 + x] = s;
            }
    }

    if (!(out = (uint32_t *)malloc(256 * 256 * 4)))
        return NULL;
    for (i = 0; i < 256 * 256; i++) {
        float a = body[i][3], g = blur[i] * 2.0f, ta, c[3];
        int k;
        g = (g > 1 ? 1 : g) * peak;
        ta = a + g * (1 - a);
        if (ta <= 0.002f) { out[i] = 0; continue; }
        for (k = 0; k < 3; k++) {
            c[k] = (body[i][k] * a + gcol[k] * g * (1 - a)) / ta;
            if (c[k] > 255) c[k] = 255;
        }
        out[i] = (uint32_t)(ta * 255.0f + 0.5f) << 24 | (uint32_t)(c[0] + 0.5f) << 16
               | (uint32_t)(c[1] + 0.5f) << 8 | (uint32_t)(c[2] + 0.5f);
    }
    fprintf(stderr, "[ICONS] controller picture (%s) -> Pro Controller (glow %.0f,%.0f,%.0f at %.2f)\n",
            k_pads[p].where, gcol[0], gcol[1], gcol[2], peak);
    return out;
}

/* The renderer's question for a new 256x256 DXT3 texture: its index when it
 * is one of the Xbox controller pictures (and PRO_CONTROLLER is on), else -1. */
int streetv3_PadMatch(const void *dxt, int kind, uint32_t w, uint32_t h)
{
    uint64_t f;
    int i;
    if (s_pad_on < 0) {
        const char *e = getenv("STREETV3NX_PRO_CONTROLLER");
        s_pad_on = !(e && e[0] == '0');
#if !defined(STREETV3NX_HAVE_PNG)
        s_pad_on = 0;
#endif
        fprintf(stderr, "[ICONS] Pro Controller picture %s\n",
                s_pad_on ? "on" : "off (STREETV3NX_PRO_CONTROLLER=0 or no PNG support)");
    }
    if (!s_pad_on || kind != 3 || w != 256 || h != 256 || !dxt)
        return -1;
    f = fnv64((const uint8_t *)dxt, 256 * 256);
    for (i = 0; i < NPADS; i++)
        if (k_pads[i].fnv == f)
            return i;
    return -1;
}

/* Repaint argb (the decoded Xbox picture, 256x256) as the Pro Controller.
 * 1 when repainted; built once a picture, then copied. */
int streetv3_PadPaint(int pad, uint32_t *argb)
{
    if (pad < 0 || pad >= NPADS)
        return 0;
    if (!s_pad_px[pad] && !(s_pad_px[pad] = pad_build(pad, argb))) {
        s_pad_on = 0;                           /* no picture: the Xbox one from now on */
        return 0;
    }
    memcpy(argb, s_pad_px[pad], 256 * 256 * 4);
    return 1;
}
