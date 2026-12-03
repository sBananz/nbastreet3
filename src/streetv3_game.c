/**
 * NBA Street V3 (STREETV3NX) - game hooks the shared host code asks for.
 *
 * The Vulkan backend (src/vk/vkr_backend.c) and the dispatcher
 * (src/recomp_manual.c) came from SSX3NX via NBASV2NX, where they read the
 * game's state: whether a match is running, the players' positions for the
 * shadow pass, the widened camera's aspect, the 16:9 menu mode. NBA Street
 * V3's game state is not found yet, so every answer is the neutral one (not
 * in game, no players to shadow). The aspect answers follow RECOMP_ASPECT
 * (main.c: 16:9 by default); the camera wrapper is streetv3_overrides.c
 * sub_002239F0.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* No per-frame performance journal yet (SSX3NX: src/perf.c). */
void streetv3_PerfFlip(void) {}

/* Shape of the output (width / height): RECOMP_ASPECT, which main.c sets
 * from RECOMP_WIDESCREEN (16:9 by default); 4:3 when it is empty. The camera
 * wrapper widens the game's projection by aspect / (4:3), the renderer's
 * target is that much wider (vkr.c vkr_set_aspect). */
static volatile float s_aspect = -1.0f;

float streetv3_Aspect(void)
{
    if (s_aspect < 0.0f) {
        const char *e = getenv("RECOMP_ASPECT");
        double a = e ? atof(e) : 0;
        s_aspect = a > 4.0 / 3.0 + 0.01 ? (float)a : 4.0f / 3.0f;
    }
    return s_aspect;
}

void streetv3_SetAspect(float a)
{
    s_aspect = a > 4.0f / 3.0f + 0.01f ? a : 4.0f / 3.0f;
}

/* Widescreen everywhere -- menus, the match, replays: the widened camera
 * applies to every 3D view, so nothing switches between 4:3 and 16:9. */
int streetv3_WidescreenNow(void)
{
    return streetv3_Aspect() > 4.0f / 3.0f + 0.01f;
}

/* 2D in widescreen (RECOMP_WIDESCREEN_2D; main.c defaults it to stretch):
 *   center -- HUD, menus and text keep their 4:3 shape in the
 *     middle of the frame, lined up with the 3D (the camera wrapper keeps the
 *     game's own screen projection 4:3); passes across the whole screen
 *     (backgrounds, fades, the composite of the 640x576 surfaces) still reach
 *     the edges.
 *   stretch (default) -- every 2D pass drawn across the full 16:9 width (one uniform
 *     horizontal scale: nothing pillarboxed, but 2D a third wider). */
int streetv3_StretchMenus(void)
{
    static int mode = -1;
    if (mode < 0) {
        const char *e = getenv("RECOMP_WIDESCREEN_2D");
        mode = e && (e[0] == 's' || e[0] == 'S' || e[0] == '1');
    }
    return mode && streetv3_WidescreenNow();
}

/* Game state (SSX3NX: the app-state vtable). Unknown: "not in game". */
int streetv3_InGame(void) { return 0; }
int streetv3_InGameMenuUp(void) { return 0; }
volatile int g_streetv3_at_briefing;

/* Player positions for the renderer's shadow-map focus. None known. */
int streetv3_RiderPos(int i, float out[3])
{
    (void)i;
    (void)out;
    return 0;
}

/* Bring-up hook in the indirect-call lookup: a host function to answer a
 * guest address no generated function covers. None. */
void *streetv3_lookup_trace(uint32_t va)
{
    (void)va;
    return NULL;
}

/* Put buf at path only if what is there differs, through path.tmp and a
 * rename: a boot cut short (HOME, power) part way through the write leaves
 * the old file or the new one, never a truncated one for the game to parse.
 * 1 when path now holds buf. Used by main.c (the menu A/B userfe.cfg).
 * (NBASV2NX kept this in button_icons.c, not carried over yet.) */
int streetv3_write_if_changed(const char *path, const void *buf, size_t len)
{
    char tmp[700];
    FILE *f = fopen(path, "rb");
    if (f) {
        int same = 0;
        uint8_t *old = (uint8_t *)malloc(len + 1);
        if (old) {
            size_t got = fread(old, 1, len + 1, f);
            same = got == len && !memcmp(old, buf, len);
            free(old);
        }
        fclose(f);
        if (same)
            return 1;
    }
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    f = fopen(tmp, "wb");
    if (!f)
        return 0;
    if (fwrite(buf, 1, len, f) != len) {
        fclose(f);
        remove(tmp);
        return 0;
    }
    if (fclose(f) != 0) {
        remove(tmp);
        return 0;
    }
    remove(path);                       /* rename does not replace on every host */
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return 0;
    }
    return 1;
}
