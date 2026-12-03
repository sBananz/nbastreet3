/*
 * switch_text.c -- "Xbox" in NBA Street V3's on-screen text becomes "Nintendo
 * Switch" (STREETV3NX_SWITCH_TEXT, default 1; 0 = the disc's text).
 *
 * The UI text is fe/locale.viv: an EA BIGF archive of 39 ".loc" string
 * tables (frontend, court, overlay, events, help, memory card, credits,
 * movies; American / British / French / German / Japanese). Of the offline
 * text only the memory-card tables (mcamer / mcfren / mcgrmn / mcjpn.loc;
 * British English uses mcamer) name the console: the no-space, saving and
 * deleting messages (strings 8, 13, 17, 22) and the save device, "Xbox hard
 * disk" (26). The rest are Xbox Live / online strings (the service's own
 * name, unreachable here) and identifiers the code looks things up by; none
 * of those is touched, nor default.xbe.
 *
 * One exception: the main menu's online entry. Its label
 * (KtMAINCENTRAL_XBOXLIVE, string 1039 of the frontend tables feamer /
 * febrit / fefren / fegrmn / fejpn.loc, next to 1038 PLAY ONLINE; 1043 is
 * the same text) reads "XBOX LIVE(TM)" in English and an untranslated
 * "DO NOT TRANSLATE..." placeholder in the others; it becomes "ONLINE"
 * ("EN LIGNE" in French). The entry itself is greyed out by the game's own
 * script when isOnlineAvailable says no (streetv3_overrides.c
 * sub_00103D40).
 *
 * BIGF: "BIGF", u32 LE archive size, u32 BE entry count, u32 BE header
 *   length, then per entry u32 BE offset, u32 BE size, NUL-terminated name;
 *   the bytes up to the first entry are kept as they are. Entries follow in
 *   order, each at a multiple of 0x40, zero-filled between.
 * .loc: "LOCH" (0x14 bytes; +0x10 = the LOCL offset), "LOCI", then "LOCL":
 *   u32 size (from "LOCL"), u32, u32 count, count x u32 offset (from
 *   "LOCL"), the UTF-16LE strings in order, each followed by two 0 chars (an
 *   empty one by one), padded to 4; then "LOCT" and the rest, kept.
 * Checked on the NTSC disc: all 39 tables rebuild byte-identically with
 * these rules.
 *
 * A replaced string changes its table's LOCL and size and moves the later
 * entries; names and the header keep their length. Nothing can overflow: the
 * whole archive is rebuilt, parsed again and compared string by string with
 * the disc's (every string equal except the replaced ones) before it is
 * written. The disc is never written: the copy goes to <system dir>/
 * override/locale.viv (only when it changes) and the game's open of
 * fe/locale.viv is redirected to it (main.c).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put_be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void put_le32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

/* ---- the replacements --------------------------------------------------- */

/* The save device (string 26) by table, UTF-8. */
static const struct { const char *table, *device; } k_device[] = {
    { "mcamer.loc", "System\xC2\xA0memory" },                      /* "System memory" */
    { "mcfren.loc", "M\xC3\xA9moire\xC2\xA0" "de la console" },     /* "Mémoire de la console" */
    { "mcgrmn.loc", "Systemspeicher" },
    { "mcjpn.loc",  "Nintendo Switch \xE6\x9C\xAC\xE4\xBD\x93" },  /* "Nintendo Switch 本体": glyphs the
                                                                     * table already uses */
};
#define DEVICE_STR 26u
static const unsigned k_msg[] = { 8, 13, 17, 22 };   /* "Xbox" -> "Nintendo Switch" inside */

/* The frontend tables' online-entry label (see the top). */
static const unsigned k_online[] = { 1039, 1043 };

static int is_fe_table(const char *name)
{
    return !strncmp(name, "fe", 2) && strlen(name) > 4 && !strcmp(name + strlen(name) - 4, ".loc");
}

/* UTF-8 -> UTF-16LE (BMP). Returns chars written, -1 if it does not fit. */
static int utf16(const char *s, uint8_t *out, int cap)
{
    int n = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        uint32_t c;
        if (*p < 0x80) c = *p++;
        else if ((*p & 0xE0) == 0xC0) { c = (uint32_t)(*p & 0x1F) << 6 | (p[1] & 0x3F); p += 2; }
        else { c = (uint32_t)(*p & 0x0F) << 12 | (uint32_t)(p[1] & 0x3F) << 6 | (p[2] & 0x3F); p += 3; }
        if (n >= cap) return -1;
        out[2 * n] = (uint8_t)c; out[2 * n + 1] = (uint8_t)(c >> 8);
        n++;
    }
    return n;
}

/* ---- .loc ---------------------------------------------------------------- */

typedef struct { uint32_t locl, lsize, cnt; } Loc;

static int loc_open(const uint8_t *m, uint32_t size, Loc *l)
{
    if (size < 0x14 || memcmp(m, "LOCH", 4)) return 0;
    l->locl = le32(m + 0x10);
    if (l->locl > size - 16 || memcmp(m + l->locl, "LOCL", 4)) return 0;
    l->lsize = le32(m + l->locl + 4);
    l->cnt = le32(m + l->locl + 12);
    if (l->lsize > size - l->locl || l->cnt > 100000 || 16 + 4ull * l->cnt > l->lsize) return 0;
    return 1;
}

/* String k: its UTF-16LE chars and count, or NULL. */
static const uint8_t *loc_str(const uint8_t *m, const Loc *l, uint32_t k, uint32_t *n)
{
    const uint8_t *L = m + l->locl;
    uint32_t o = le32(L + 16 + 4 * k), q;
    if (o >= l->lsize) return NULL;
    for (q = o; q + 1 < l->lsize; q += 2)
        if (!L[q] && !L[q + 1]) { *n = (q - o) / 2; return L + o; }
    return NULL;
}

static int u16_eq_ascii(const uint8_t *u, uint32_t n, uint32_t at, const char *a)
{
    uint32_t i, t = (uint32_t)strlen(a);
    if (at + t > n) return 0;
    for (i = 0; i < t; i++)
        if (u[2 * (at + i)] != (uint8_t)a[i] || u[2 * (at + i) + 1]) return 0;
    return 1;
}

/* The new text of string k of table `name` into out (UTF-16LE, *n chars), or
 * 0 if it stays. */
static int replacement(const char *name, uint32_t k, const uint8_t *u, uint32_t n, uint8_t *out, int cap,
                       uint32_t *nout)
{
    uint32_t i, w = 0;
    int has = 0, j;
    if (is_fe_table(name)) {
        int r;
        for (j = 0; j < (int)(sizeof k_online / sizeof k_online[0]); j++)
            if (k_online[j] == k) break;
        if (j == (int)(sizeof k_online / sizeof k_online[0]))
            return 0;
        if (!u16_eq_ascii(u, n, 0, "XBOX LIVE") && !u16_eq_ascii(u, n, 0, "DO NOT TRANSLATE"))
            return 0;                               /* not the text this expects */
        r = utf16(!strcmp(name, "fefren.loc") ? "EN LIGNE" : "ONLINE", out, cap);
        if (r < 0) return 0;
        *nout = (uint32_t)r;
        return 1;
    }
    for (i = 0; i < n; i++)
        if (u16_eq_ascii(u, n, i, "Xbox")) has = 1;
    if (!has)                                       /* only strings that still say Xbox */
        return 0;
    if (k == DEVICE_STR) {
        for (j = 0; j < (int)(sizeof k_device / sizeof k_device[0]); j++)
            if (!strcmp(name, k_device[j].table)) {
                int r = utf16(k_device[j].device, out, cap);
                if (r < 0) return 0;
                *nout = (uint32_t)r;
                return 1;
            }
        return 0;
    }
    for (j = 0; j < (int)(sizeof k_msg / sizeof k_msg[0]); j++)
        if (k_msg[j] == k) break;
    if (j == (int)(sizeof k_msg / sizeof k_msg[0]))
        return 0;
    for (i = 0; i < n; ) {
        if (u16_eq_ascii(u, n, i, "Xbox")) {
            int r = utf16("Nintendo Switch", out + 2 * w, cap - (int)w);
            if (r < 0) return 0;
            w += (uint32_t)r;
            i += 4;
        } else {
            if ((int)w >= cap) return 0;
            out[2 * w] = u[2 * i]; out[2 * w + 1] = u[2 * i + 1];
            w++; i++;
        }
    }
    *nout = w;
    return 1;
}

static int is_mc_table(const char *name)
{
    return !strncmp(name, "mc", 2) && strlen(name) > 4 && !strcmp(name + strlen(name) - 4, ".loc");
}

/* The tables this rebuilds: memory card and frontend. */
static int is_text_table(const char *name)
{
    return is_mc_table(name) || is_fe_table(name);
}

/* Rebuild table m (size) with its replacements into out; returns the new
 * size (0 on failure) and the count replaced in *done. */
static uint32_t loc_rebuild(const char *name, const uint8_t *m, uint32_t size, uint8_t *out, uint32_t cap,
                            int *done)
{
    static uint8_t buf[2 * 4096];
    Loc l;
    uint32_t k, w, head, tail;
    *done = 0;
    if (!loc_open(m, size, &l)) return 0;
    head = 16 + 4 * l.cnt;
    if (l.locl + head > cap) return 0;
    memcpy(out, m, l.locl);                         /* LOCH, LOCI */
    memcpy(out + l.locl, "LOCL", 4);
    w = head;
    for (k = 0; k < l.cnt; k++) {
        uint32_t n, nn;
        const uint8_t *u = loc_str(m, &l, k, &n), *src = u;
        if (!u) return 0;
        if (replacement(name, k, u, n, buf, (int)(sizeof buf / 2), &nn)) {
            src = buf; n = nn; (*done)++;
        }
        if (l.locl + w + 2 * n + 8 > cap) return 0;
        put_le32(out + l.locl + 16 + 4 * k, w);
        memcpy(out + l.locl + w, src, 2 * n);
        w += 2 * n;
        memset(out + l.locl + w, 0, n ? 4 : 2);
        w += n ? 4 : 2;
    }
    while (w % 4) out[l.locl + w++] = 0;
    put_le32(out + l.locl + 4, w);
    put_le32(out + l.locl + 8, le32(m + l.locl + 8));
    put_le32(out + l.locl + 12, l.cnt);
    tail = size - (l.locl + l.lsize);               /* LOCT and the rest */
    if (l.locl + w + tail > cap) return 0;
    memcpy(out + l.locl + w, m + l.locl + l.lsize, tail);
    return l.locl + w + tail;
}

/* ---- BIGF ---------------------------------------------------------------- */

#define MAXENT 128
typedef struct { const char *name; uint32_t dir_at, off, size; } Ent;

static int bigf_dir(const uint8_t *b, size_t len, Ent *e)
{
    uint32_t n, i, p = 16;
    if (len < 16 || memcmp(b, "BIGF", 4) || le32(b + 4) != len) return -1;
    n = be32(b + 8);
    if (n == 0 || n > MAXENT) return -1;
    for (i = 0; i < n; i++) {
        const uint8_t *z;
        if (p + 9 > len) return -1;
        e[i].dir_at = p;
        e[i].off = be32(b + p);
        e[i].size = be32(b + p + 4);
        e[i].name = (const char *)b + p + 8;
        z = memchr(b + p + 8, 0, len - (p + 8));
        if (!z) return -1;
        p = (uint32_t)(z - b) + 1;
        if (e[i].off > len || e[i].size > len - e[i].off) return -1;
        if (i && e[i].off < e[i - 1].off + e[i - 1].size) return -1;   /* in order, no overlap */
    }
    if (e[0].off < p) return -1;
    return (int)n;
}

/* Patch an archive image. *out malloc'd; returns the count replaced (0 =
 * nothing to do, *out NULL), -1 on a layout this does not understand or a
 * failed self-check. */
int streetv3_switch_text_patch(const uint8_t *b, size_t len, uint8_t **out, size_t *outlen)
{
    static Ent s[MAXENT], t[MAXENT];
    uint8_t *o;
    size_t cap, w;
    int n, i, total = 0;

    *out = NULL; *outlen = 0;
    if ((n = bigf_dir(b, len, s)) < 0) return -1;
    cap = len + 64 * 1024;
    if (!(o = (uint8_t *)calloc(1, cap))) return -1;
    memcpy(o, b, s[0].off);                         /* header, directory, its tail */
    w = s[0].off;
    for (i = 0; i < n; i++) {
        uint32_t sz;
        int done = 0;
        w = (w + 0x3F) & ~(size_t)0x3F;
        if (is_text_table(s[i].name)) {
            sz = loc_rebuild(s[i].name, b + s[i].off, s[i].size, o + w, (uint32_t)(cap - w), &done);
            if (!sz) { free(o); return -1; }
            total += done;
        } else {
            if (w + s[i].size > cap) { free(o); return -1; }
            memcpy(o + w, b + s[i].off, s[i].size);
            sz = s[i].size;
        }
        put_be32(o + s[i].dir_at, (uint32_t)w);
        put_be32(o + s[i].dir_at + 4, sz);
        w += sz;
    }
    if (!total) { free(o); return 0; }
    put_le32(o + 4, (uint32_t)w);

    /* Self-check: parse the result, compare every string with the disc's;
     * only the replaced ones may differ. */
    if (bigf_dir(o, w, t) != n) { free(o); return -1; }
    for (i = 0; i < n; i++) {
        Loc a, c;
        uint32_t k;
        if (strcmp(s[i].name, t[i].name)) { free(o); return -1; }
        if (!is_text_table(s[i].name)) {
            if (s[i].size != t[i].size || memcmp(b + s[i].off, o + t[i].off, s[i].size)) { free(o); return -1; }
            continue;
        }
        if (!loc_open(b + s[i].off, s[i].size, &a) || !loc_open(o + t[i].off, t[i].size, &c)
            || a.cnt != c.cnt || a.locl != c.locl || memcmp(b + s[i].off, o + t[i].off, a.locl)) {
            free(o); return -1;
        }
        for (k = 0; k < a.cnt; k++) {
            static uint8_t want[2 * 4096];
            uint32_t na, nc, nw;
            const uint8_t *ua = loc_str(b + s[i].off, &a, k, &na), *uc = loc_str(o + t[i].off, &c, k, &nc);
            if (!ua || !uc) { free(o); return -1; }
            if (replacement(s[i].name, k, ua, na, want, (int)(sizeof want / 2), &nw)) {
                if (nc != nw || memcmp(uc, want, 2 * nw)) { free(o); return -1; }
            } else if (na != nc || memcmp(ua, uc, 2 * na)) {
                free(o); return -1;
            }
        }
    }
    *out = o;
    *outlen = w;
    return total;
}

#ifdef SWITCH_TEXT_TEST
/* PC check against the rip: switch_text_test <fe/locale.viv> [out] */
int main(int argc, char **argv)
{
    FILE *f;
    long len;
    uint8_t *b, *o;
    size_t olen;
    int r;
    if (argc < 2 || !(f = fopen(argv[1], "rb"))) { fprintf(stderr, "usage: %s locale.viv [out]\n", argv[0]); return 2; }
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    b = (uint8_t *)malloc((size_t)len);
    if (fread(b, 1, (size_t)len, f) != (size_t)len) return 2;
    fclose(f);
    r = streetv3_switch_text_patch(b, (size_t)len, &o, &olen);
    printf("replaced %d string(s): %ld -> %zu bytes\n", r, len, olen);
    if (r > 0 && argc > 2 && (f = fopen(argv[2], "wb"))) { fwrite(o, 1, olen, f); fclose(f); }
    return r > 0 ? 0 : 1;
}
#else
/* Write <dir>/override/locale.viv, patched; its path in out (empty when the
 * disc's text stays). */
void streetv3_SwitchTextInit(const char *game_dir, const char *dir, char *out, size_t n)
{
    extern int streetv3_write_if_changed(const char *path, const void *buf, size_t len);
    const char *e = getenv("STREETV3NX_SWITCH_TEXT");
    char src[640];
    FILE *f;
    long len;
    uint8_t *b, *o = NULL;
    size_t olen = 0;
    int r;
    out[0] = 0;
    if (e && e[0] == '0') {
        fprintf(stderr, "[SWTEXT] off: the disc's text\n");
        return;
    }
    snprintf(src, sizeof src, "%s/fe/locale.viv", game_dir);
    if (!(f = fopen(src, "rb"))) { fprintf(stderr, "[SWTEXT] %s not found: the disc's text\n", src); return; }
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    b = len > 0 && len < (8 << 20) ? (uint8_t *)malloc((size_t)len) : NULL;
    if (!b || fread(b, 1, (size_t)len, f) != (size_t)len) {
        fclose(f); free(b);
        fprintf(stderr, "[SWTEXT] cannot read %s: the disc's text\n", src);
        return;
    }
    fclose(f);
    r = streetv3_switch_text_patch(b, (size_t)len, &o, &olen);
    free(b);
    if (r <= 0) {
        fprintf(stderr, "[SWTEXT] %s: %s: the disc's text\n", src,
                r < 0 ? "not the layout this patches (or the check failed)" : "nothing to replace");
        return;
    }
    snprintf(out, n, "%s/override/locale.viv", dir);
    if (!streetv3_write_if_changed(out, o, olen)) {
        fprintf(stderr, "[SWTEXT] cannot write %s: the disc's text\n", out);
        out[0] = 0;
    } else
        fprintf(stderr, "[SWTEXT] \"Xbox\" -> \"Nintendo Switch\", \"Xbox Live\" -> \"Online\":"
                " %d string(s): %s\n", r, out);
    free(o);
}
#endif
