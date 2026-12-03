/**
 * NBA Street V3 (STREETV3NX) - hand-written replacements and wrappers of
 * lifted guest functions.
 *
 * Every sub_XXXXXXXX defined here replaces the generated body: scripts/regen.sh
 * runs the lift with --exclude-manual src/streetv3_overrides.c, which skips
 * generating any function this file defines, so direct calls link to these.
 * A wrapper that still wants the original calls sub_XXXXXXXX_gen (the lift
 * keeps the body under that name when this file declares it extern).
 *
 * Re-run `scripts/regen.sh lift` after adding or removing an override.
 *
 * This file includes recomp_types.h rather than declaring the registers itself:
 * the registers are thread-local (or CPU registers with XBOX_GUEST_REGS), and a
 * plain `extern uint32_t g_eax` names the TLS template, not the running
 * thread's copy.
 *
 * Ported from NBASV2NX (src/nbasv2_overrides.c, NBA Street Vol. 2, XDK 5233),
 * whose hooks came from SSX3NX (XDK 5558). V3 links XDK 5849: every address
 * below was found with tools/xdk_match.py (analysis/xdk_match_v2_v3.txt) and
 * then compared instruction by instruction with the Vol. 2 original
 * (tools/re/dis.py, side by side): identical apart from absolute addresses
 * and call targets. PORTING_PLAN.md section 4.
 *
 * Not here on purpose:
 *  - XAPI media check: no XAPI caller of XcVerifyPKCS1Signature exists at 5849
 *    (its only caller is XNET, 0x00373FEC); confirm at first boot.
 *  - D3D BlockOnTime (sub_003570C0): no hook, main.c mirrors its fence
 *    (xbox_Nv2aMirrorFence(0x00362518, 0x2C, 0x30)).
 *  - Menu A/B: main.c (userfe.cfg rewritten and redirected; V3's file has the
 *    same +ABUTTON / +BBUTTON lines as Vol. 2's).
 *  - XGetVideoStandard (0x0021257F) / XGetVideoFlags (0x00212183): the kernel
 *    answers NTSC from RECOMP_AV_REGION; no hook needed.
 *  - Xbox Live (XNET / XONLINE / XVOICE): lifted and left to run; "no network"
 *    is answered at the kernel boundary (PhyGetLinkState: no link). Hooks go
 *    here only if a function fails to lift or hangs at run time.
 *  - The 16:9 camera: D3DXMatrixPerspectiveFovLH is at 0x0030BE4B; its game
 *    caller is found at bring-up (PORTING_PLAN.md P2 notes).
 */
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/win32_compat.h"
#endif
#include "log.h"
#include "recomp_types.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * sub_00301F88 - CRT fmod(double, double), replaced natively (Vol. 2:
 * sub_001D0F38, 13 instructions; SSX 3: sub_00212C18).
 *
 * Like every CRT transcendental it reaches the hand-written dispatcher
 * (`mov edx, 0x448E10` = the ctrandisp2 table, `jmp 0x00306CA7` -> a computed
 * `jmp [ebx]` into shared tails). On SSX 3 the lifted path came back with the
 * caller's ebx replaced by stale stack data, which broke a state machine that
 * keeps 0 in ebx across a loop. cdecl, two doubles on the stack, result on
 * the x87 stack.
 */
static double arg_double(uint32_t va)
{
    union { uint32_t u[2]; double d; } v;
    v.u[0] = MEM32(va);
    v.u[1] = MEM32(va + 4);
    return v.d;
}

void sub_00301F88(void)
{
    double r = fmod(arg_double(g_esp + 4), arg_double(g_esp + 12));
    g_fp_top = (g_fp_top + 7) & 7;
    g_fp_stack[g_fp_top] = r;
    g_esp += 4;
}

/*
 * sub_003678B9 - DirectSound effects-image download (XDK DSOUND; Vol. 2:
 * sub_0021DB9A, SSX 3: sub_0025BD81; 48 instructions, same object layout).
 * thiscall. After copying the image it posts command 3 to the GP DSP at
 * *(*(*(this+8)+0x10)) + 0x810 and spins until the DSP clears it. The DSP is
 * a stub, so the toolkit's DSP ack clears it -- this registers the word from
 * the object itself rather than a fixed address.
 */
extern void sub_003678B9_gen(void);
extern int xbox_DspAckAdd(uint32_t va);

void sub_003678B9(void)
{
    uint32_t p = g_ecx;
    if (p) p = MEM32(p + 8);
    if (p) p = MEM32(p + 0x10);
    if (p) p = MEM32(p);
    if (p)
        xbox_DspAckAdd(p + 0x810);
    sub_003678B9_gen();
}

/*
 * sub_00359CFD - D3D gamma-ramp upload (SetGammaRamp's hardware half; Vol. 2:
 * sub_00207D42, SSX 3: sub_00239B76; byte-identical but for addresses).
 * 256 R, then G, then B bytes at [esp+4], written through the NV2A's VGA
 * palette port (+0x6813C9), which the MMIO model does not keep. Hand the ramp
 * to the presenter (toolkit fb_gamma.c), then run the original. thiscall,
 * ret 4.
 */
extern void sub_00359CFD_gen(void);
extern void xbox_FramebufferSetGammaRamp(const uint8_t *r, const uint8_t *g, const uint8_t *b);

void sub_00359CFD(void)
{
    uint32_t ramp = MEM32(g_esp + 4);
    if (ramp) {
        const uint8_t *p = (const uint8_t *)XBOX_PTR(ramp);
        xbox_FramebufferSetGammaRamp(p, p + 256, p + 512);
    }
    sub_00359CFD_gen();
}

/*
 * sub_0035B1D0 - D3D's PGRAPH interrupt handler (Vol. 2: sub_0020A1C0, SSX 3:
 * sub_0023BA20; 48 instructions), wrapped so a software-method trap is seen
 * exactly once. thiscall (ecx = miniport). The handler acknowledges by writing
 * PGRAPH_INTR back with the value it read -- write-1-to-clear on hardware, a
 * no-op on RAM-backed registers -- and the DPC re-runs it for as long as
 * PMC_INTR_0 bit 12 stays set. On SSX 3 one flip trap became thousands of
 * flips. The toolkit takes the trap down the moment the handler returns.
 */
extern void sub_0035B1D0_gen(void);
extern void xbox_Nv2aSwmHandled(void);

void sub_0035B1D0(void)
{
    sub_0035B1D0_gen();
    xbox_Nv2aSwmHandled();
}

/*
 * sub_002B1370 - EA stream ("STRM", 0x4D525453) reader: take the next chunk
 * (Vol. 2: sub_001D9CD0; the whole function is identical, walk at 0x002B13E6).
 * cdecl, one argument, the reader: [r] = STRM, [r+4] = its chunk id, [r+8] =
 * bytes still queued for it, [r+0xC] = its current chunk. Returns the current
 * chunk (eax), clears its id ([chunk+4] &= 0xFFFFFF; the low 24 bits are the
 * size), takes the size off [r+8] under the stream lock and, when bytes are
 * still queued, walks the ring to the next chunk with its id ([chunk] == -1
 * wraps to [STRM+0x40], else chunk += size) with no bound, no lock and no
 * yield. The ring buffer is [STRM+0x3C] .. [STRM+0x44].
 *
 * Vol. 2 (boots 24 and 36): leaving the attract-mode demo and leaving a
 * pick-up game hung the GAME thread in that walk for good -- [r+8] said data
 * was queued that the ring no longer held (the stream torn down under its
 * reader), once with [r+8] gone negative. A real console would spin the same
 * way on that state; the same engine code is here, so the guard is too.
 *
 * Wrapped: before the original runs, the same walk is done read-only, bounded
 * by the ring. A chunk that is not reachable is first given ~50 ms (a writer
 * part-way through appending it); a count the ring cannot hold (negative or
 * larger than the ring) is a torn-down stream at once. Then [r+8] is set to
 * the current chunk's size, so the original consumes that chunk, finds
 * nothing queued, skips the walk and the stream reads as finished.
 */
extern void sub_002B1370_gen(void);

#define STRM_MAGIC 0x4D525453u

/* 1: a chunk with id `want` is reachable from `p` the way the original walks
 * (match first, then -1 = wrap, else += size); `skip` (the chunk being
 * consumed) never matches -- the original has cleared its id by then.
 * 0: the walk leaves the ring, meets a zero size or runs too long. */
static int strm_reachable(uint32_t s, uint32_t p, uint32_t want, uint32_t skip, uint32_t *where)
{
    uint32_t lo = MEM32(s + 0x3C), hi = MEM32(s + 0x44), wrap = MEM32(s + 0x40);
    int steps;
    *where = p;
    if (!lo || hi <= lo || hi - lo > 0x04000000u || wrap < lo || wrap >= hi)
        return 0;
    for (steps = 0; steps < 200000; steps++) {
        uint32_t h, sz;
        *where = p;
        if (p < lo || p > hi - 8)
            return 0;
        h = MEM32(p + 4);
        if (p != skip && (h & 0xFF000000u) == want)
            return 1;
        if (MEM32(p) == 0xFFFFFFFFu) {
            p = wrap;
            continue;
        }
        sz = h & 0x00FFFFFFu;
        if (!sz)
            return 0;
        p += sz;
    }
    return 0;
}

void sub_002B1370(void)
{
    uint32_t r = MEM32(g_esp + 4), s;
    if (r && (s = MEM32(r)) != 0 && MEM32(s) == STRM_MAGIC && MEM32(r + 8) != 0) {
        uint32_t cur = MEM32(r + 0xC);
        uint32_t lo = MEM32(s + 0x3C), hi = MEM32(s + 0x44);
        if (cur) {                      /* the original reads [cur+4] either way */
            uint32_t size = MEM32(cur + 4) & 0x00FFFFFFu;
            uint32_t want = MEM32(r + 4) << 24, where = 0;
            uint32_t queued = MEM32(r + 8);
            int tries = 0;
            if ((int32_t)queued < 0 || (hi > lo && queued > hi - lo))
                tries = 50;             /* not a count this ring can hold */
            for (; (int32_t)(MEM32(r + 8) - size) > 0 && tries < 50; tries++) {
                if (strm_reachable(s, cur + size, want, cur, &where))
                    break;
                Sleep(1);
            }
            if (tries == 50) {
                static int said;
                if (said < 8) {
                    said++;
                    log_msg(LOG_WARN, "STREAM",
                            "reader %08X (STRM %08X, id %u): %u bytes queued but no chunk of its id in the ring "
                            "(current %08X size %X, walk left at %08X; ring %08X..%08X wrap %08X) -- stream ended "
                            "instead of spinning (from %08X)",
                            r, s, MEM32(r + 4) & 0xFF, MEM32(r + 8), cur, size, where, lo, hi,
                            MEM32(s + 0x40), MEM32(g_esp));
                }
                ST32(r + 8, size);
            }
        }
    }
    sub_002B1370_gen();
}

/*
 * XAPI controller API (XDK 5849 inputapi), wrapped for diagnostics. Each was
 * compared with Vol. 2's (XDK 5233) instruction by instruction; the 5849 order
 * and sizes also match FIFA Street 2's symbols (street2-nx game.toml):
 *   sub_003A1BF1 XGetDevices(type)                      stdcall, ret 4
 *   sub_003A1F65 XGetDeviceChanges(type, &ins, &rem)    stdcall, ret 12
 *   sub_003A1FD2 XInputOpen(type, port, slot, polling)  stdcall, ret 16
 *   sub_003A2028 XInputClose(handle)                    stdcall, ret 4 (the
 *                3-instruction body matched six places; this one sits right
 *                after XInputOpen and before GetCapabilities, as in Vol. 2)
 *   sub_003A2034 XInputGetCapabilities(handle, caps)    stdcall, ret 8
 *   sub_003A220C XInputGetState(handle, state)          stdcall, ret 8: 0x57
 *                if the device has bit 0x10, 0x48F with no device or a
 *                removed one, else dwPacketNumber + the gamepad bytes
 *   sub_003A227F XInputSetState(handle, feedback)       stdcall, ret 8: async;
 *                feedback dwStatus (+0) stays ERROR_IO_PENDING (997) until the
 *                USB transfer completes, hEvent (+4) is signalled then.
 * [XINPUT] lines (RECOMP_XINPUT_LOG=1): every open/close/device change, a
 * GetState line when its result or the buttons change, and every 5 s the
 * GetState calls per handle and their caller. Always on, at warn: GetState
 * failing for over a second (Vol. 2: how lost controls show up). The
 * originals run unchanged (sub_X_gen). If the emulated USB pad misbehaves,
 * these five are where an HLE pad (street2-nx's design) would go.
 */
extern void sub_003A1BF1_gen(void);
extern void sub_003A1F65_gen(void);
extern void sub_003A1FD2_gen(void);
extern void sub_003A2028_gen(void);
extern void sub_003A2034_gen(void);
extern void sub_003A220C_gen(void);
extern void sub_003A227F_gen(void);

static int xin_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_XINPUT_LOG");
        on = e && *e && *e != '0';
    }
    return on;
}

/* STREETV3NX_MENU_AB (default 1) and not STREETV3NX_PS2_CONTROLS=1: the
 * pad-level menu A/B swap in XInputGetState below. */
static int menu_ab_pad_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("STREETV3NX_MENU_AB"), *p = getenv("STREETV3NX_PS2_CONTROLS");
        on = !(e && e[0] == '0') && !(p && p[0] == '1');
        fprintf(stderr, "[MENU-AB] pad: %s\n", on ? "A/B swapped while a menu is up (Switch A = confirm)"
                                               : "off, Xbox positions everywhere");
    }
    return on;
}

static int xin_lines;
#define XIN_LOG(...) do { if (xin_lines < 4000) { xin_lines++; fprintf(stderr, __VA_ARGS__); } } while (0)

void sub_003A1FD2(void)                 /* XInputOpen */
{
    uint32_t ra = MEM32(g_esp), type = MEM32(g_esp + 4), port = MEM32(g_esp + 8),
             slot = MEM32(g_esp + 12), poll = MEM32(g_esp + 16);
    sub_003A1FD2_gen();
    if (xin_on())
        XIN_LOG("[XINPUT] XInputOpen(type %08X, port %u, slot %u, polling %08X) -> handle %08X (from %08X, %lu ms)\n",
                type, port, slot, poll, g_eax, ra, (unsigned long)GetTickCount());
}

void sub_003A2028(void)                 /* XInputClose */
{
    uint32_t ra = MEM32(g_esp), h = MEM32(g_esp + 4);
    sub_003A2028_gen();
    if (xin_on())
        XIN_LOG("[XINPUT] XInputClose(%08X) (from %08X, %lu ms)\n", h, ra,
                (unsigned long)GetTickCount());
}

void sub_003A2034(void)                 /* XInputGetCapabilities */
{
    uint32_t ra = MEM32(g_esp), h = MEM32(g_esp + 4), caps = MEM32(g_esp + 8);
    sub_003A2034_gen();
    if (xin_on())
        XIN_LOG("[XINPUT] XInputGetCapabilities(%08X) -> %u subtype %02X (from %08X, %lu ms)\n", h,
                g_eax, caps && g_eax == 0 ? MEM8(caps) : 0, ra, (unsigned long)GetTickCount());
}

/* Every call while a previous feedback is still pending, and the first 40:
 * a rumble that never completes leaves dwStatus at 997 and its event unset. */
void sub_003A227F(void)                 /* XInputSetState */
{
    static unsigned calls;
    uint32_t ra = MEM32(g_esp), h = MEM32(g_esp + 4), fb = MEM32(g_esp + 8);
    uint32_t before = fb ? MEM32(fb) : 0;
    sub_003A227F_gen();
    calls++;
    if (xin_on() && (calls <= 40 || before == 997))
        XIN_LOG("[XINPUT] XInputSetState(%08X, fb %08X: status %u -> %u, event %08X, motors %04X %04X) -> %u "
                "(call %u, from %08X, %lu ms)\n", h, fb, before, fb ? MEM32(fb) : 0,
                fb ? MEM32(fb + 4) : 0, fb ? MEM16(fb + 66) : 0, fb ? MEM16(fb + 68) : 0, g_eax,
                calls, ra, (unsigned long)GetTickCount());
}

void sub_003A1F65(void)                 /* XGetDeviceChanges */
{
    uint32_t ra = MEM32(g_esp), type = MEM32(g_esp + 4), pins = MEM32(g_esp + 8),
             prem = MEM32(g_esp + 12);
    sub_003A1F65_gen();
    if (xin_on()) {
        uint32_t ins = pins ? MEM32(pins) : 0, rem = prem ? MEM32(prem) : 0;
        if (g_eax || ins || rem)
            XIN_LOG("[XINPUT] XGetDeviceChanges(type %08X) -> %u, insertions %08X removals %08X (from %08X, %lu ms)\n",
                    type, g_eax, ins, rem, ra, (unsigned long)GetTickCount());
    }
}

void sub_003A1BF1(void)                 /* XGetDevices */
{
    static uint32_t last_type, last_ret = 0xFFFFFFFFu;
    uint32_t ra = MEM32(g_esp), type = MEM32(g_esp + 4);
    sub_003A1BF1_gen();
    if (xin_on() && (type != last_type || g_eax != last_ret)) {
        last_type = type;
        last_ret = g_eax;
        XIN_LOG("[XINPUT] XGetDevices(type %08X) -> %08X (from %08X, %lu ms)\n", type, g_eax, ra,
                (unsigned long)GetTickCount());
    }
}

void sub_003A220C(void)                 /* XInputGetState */
{
    static struct { uint32_t h, ra, n, ret; uint8_t pad[10]; } s[8];
    static unsigned long last_sum;
    uint32_t ra = MEM32(g_esp), h = MEM32(g_esp + 4), st = MEM32(g_esp + 8);
    unsigned long now;
    int i;
    sub_003A220C_gen();
    {
        static uint32_t bad_since, bad_ret, said;
        uint32_t t = GetTickCount();
        if (g_eax != 0) {
            if (!bad_since) { bad_since = t ? t : 1; bad_ret = g_eax; }
            else if (!said && t - bad_since > 1000u) {
                said = 1;
                log_msg(LOG_WARN, "XINPUT", "XInputGetState(%08X) has failed for %u ms (-> %u, from %08X)",
                        h, t - bad_since, bad_ret, ra);
            }
        } else if (bad_since) {
            if (said)
                log_msg(LOG_WARN, "XINPUT", "XInputGetState works again after %u ms", t - bad_since);
            bad_since = said = 0;
        }
    }
    /* Menu A/B on the pad (STREETV3NX_MENU_AB, default on; off with
     * STREETV3NX_PS2_CONTROLS=1): the pad is laid out by position (Switch A
     * = Xbox B), and V3's frontend reads A / B itself -- a swapped
     * userfe.cfg changed nothing. While a menu is up (vkr_backend.c
     * streetv3_MenuContext: a menu A / B prompt drawn, or few draws) the
     * Xbox A and B analog bytes trade places (XINPUT_STATE +6 / +7), so
     * Switch A confirms and B goes back; in a match they stay by position.
     * The mode only changes while both are up, so a held button never turns
     * into the other one's release. */
    if (g_eax == 0 && st && menu_ab_pad_on()) {
        static int swap = -1;
#if defined(STREETV3_VULKAN)
        extern int streetv3_MenuContext(void);
#else
#define streetv3_MenuContext() 1        /* no renderer to tell: menus */
#endif
        uint8_t a = MEM8(st + 6), b = MEM8(st + 7);
        if (swap < 0 || (!a && !b))
            swap = streetv3_MenuContext();
        if (swap) {
            ST8(st + 6, b);
            ST8(st + 7, a);
        }
    }
    if (!xin_on())
        return;
    for (i = 0; i < 8 && s[i].h && s[i].h != h; i++)
        ;
    if (i < 8) {
        /* XINPUT_STATE: dwPacketNumber, then wButtons, bAnalogButtons[8]
         * (A B X Y Black White LT RT) and the four thumb SHORTs. A line per
         * change of the buttons (the sticks are printed, not compared). */
        uint8_t pad[10] = { 0 };
        int16_t th[4] = { 0 };
        if (g_eax == 0 && st) {
            for (int k = 0; k < 10; k++)
                pad[k] = MEM8(st + 4 + k);
            for (int k = 0; k < 4; k++)
                th[k] = (int16_t)(MEM8(st + 14 + 2 * k) | MEM8(st + 15 + 2 * k) << 8);
        }
        if (!s[i].h || s[i].ret != g_eax || memcmp(s[i].pad, pad, 10) || s[i].ra != ra)
            XIN_LOG("[XINPUT] XInputGetState(%08X) -> %u packet %u buttons %02X%02X analog %02X %02X %02X %02X"
                    " black %02X white %02X LT %02X RT %02X sticks %d,%d %d,%d (from %08X)\n",
                    h, g_eax, g_eax == 0 && st ? MEM32(st) : 0, pad[1], pad[0], pad[2], pad[3],
                    pad[4], pad[5], pad[6], pad[7], pad[8], pad[9], th[0], th[1], th[2], th[3], ra);
        s[i].h = h;
        s[i].ra = ra;
        s[i].ret = g_eax;
        memcpy(s[i].pad, pad, 10);
        s[i].n++;
    }
    now = (unsigned long)GetTickCount();
    if (now - last_sum >= 5000) {
        char line[300], *p = line;
        p += snprintf(p, sizeof line, "[XINPUT] GetState in the last 5 s:");
        for (i = 0; i < 8 && s[i].h; i++) {
            p += snprintf(p, sizeof line - (size_t)(p - line), " handle %08X x%u (from %08X, last %u)",
                          s[i].h, s[i].n, s[i].ra, s[i].ret);
            s[i].n = 0;
        }
        if (last_sum)
            XIN_LOG("%s\n", line);
        last_sum = now;
    }
}

/* The calling guest thread's call chain, best effort: words on its stack that
 * point just past a call instruction in the title's code. Used by the
 * indirect-call failure report (recomp_manual.c). */
void streetv3_LogGuestChain(const char *tag)
{
    char buf[512];
    size_t len = 0;
    uint32_t sp = g_esp, a;
    int found = 0;
    buf[0] = 0;
    for (a = sp; a < sp + 0x800 && found < 16; a += 4) {
        uint32_t v = MEM32(a);
        if (v < 0x00011006u || !RECOMP_ICALL_IS_CODE(v))
            continue;
        if (MEM8(v - 5) == 0xE8 || MEM8(v - 2) == 0xFF || MEM8(v - 3) == 0xFF || MEM8(v - 6) == 0xFF) {
            int w = snprintf(buf + len, sizeof buf - len, " %08X", v);
            if (w < 0 || (size_t)w >= sizeof buf - len)
                break;
            len += (size_t)w;
            found++;
        }
    }
    log_msg(LOG_WARN, tag, "  guest call chain (esp %08X):%s", sp, buf);
}

/*
 * sub_002239F0 - the game camera's projection setup (thiscall, ecx = camera,
 * four stack args: fov in degrees, y scale, zn, zf; ret 0x10). The only caller
 * of D3DXMatrixPerspectiveFovLH (0x0030BE4B). It asks for aspect 1.0 and
 * shapes the matrix itself:
 *   m00 (cam+0x40) *= cam+0x140, m11 (cam+0x54) *= cam+0x144 * arg2,
 * then builds its culling planes from the same field of view, t = tan(fov/2):
 *   left  atan(-t * cam+0x180), right atan(t * cam+0x184),
 *   top   atan(t * cam+0x188 / arg2), bottom from cam+0x18C,
 * stored as (tan, sin(pi/2 - a)) pairs at cam+0x160..0x17C.
 * The same function as NBA Street Vol. 2's sub_0019FB90, with the culling
 * block 8 bytes further on (Vol. 2: factors 0x178..0x184, pairs 0x158..0x174):
 * read in V3's own disassembly, not copied.
 *
 * Widescreen (RECOMP_WIDESCREEN, main.c -> RECOMP_ASPECT): for this one call
 * the horizontal factors are made 4:3 / aspect narrower -- m00 smaller (a
 * wider view: players and court keep their shape) and the left / right
 * culling planes wider by the same amount (nothing culled at the new edges)
 * -- and put back afterwards. Everything else that reads cam+0x140 keeps the
 * 4:3 value: the renderer narrows 2D by exactly that factor (vkr.c
 * squeeze2d), so anything the game projects to the screen itself (markers
 * over players) still lines up with the 3D. [PROJ]: the first 4 argument sets
 * of up to 16 cameras.
 */
extern void sub_002239F0_gen(void);
extern float streetv3_Aspect(void);

static float cam_f(uint32_t a)
{
    uint32_t b = MEM32(a);
    float f;
    memcpy(&f, &b, 4);
    return f;
}

static void cam_set(uint32_t a, float f)
{
    uint32_t b;
    memcpy(&b, &f, 4);
    ST32(a, b);
}

/*
 * Camera scale factors that are not finite (P2 boot 4: the pick-up game's
 * camera 80E18C80 arrived with NaN at +0x140/+0x144/+0x180..+0x18C; the
 * scoreboard drew, the court stayed black). sub_00223EB0 computes them from
 * the viewport rectangle over the size the camera's target object reports
 * (cam+0x28, vtable slot 2, called at 0x00223F11); a target size of 0 gives
 * 0 or 0/0. Each non-finite factor is set to 1.0 -- the value sub_00223EB0
 * itself stores for a full-screen or empty viewport (0x00224050 /
 * 0x002241DF) -- persistently, since the renderer reads them later too.
 * [CAMFIX] logs the first 8 repairs with the target object, its slot-2
 * method, the viewport and the guest call chain, to find the real source.
 *
 * Finite but impossible factors count too (2026-11-30 log: camera 80E28980
 * arrived with x/y 0.0 and cull 0, 0, NaN, 1.46e13). The source:
 * the caller at 0x001E757F creates the camera (0x001E7534, sub_002269C0) and
 * sets its projection at once, before anything has written its viewport
 * (+0x118..: -65536, 0x55555555, 0x0 -- uninitialised memory). The real set
 * comes 1.2 s later from 0x001E7746 (factors 1.0) during the load screen, so
 * this was transient -- but a factor of 0 or 1e13 is never one the game
 * means: sub_00223EB0 stores 1.0 for an empty viewport, and a real factor is
 * viewport / target size. Outside 1/64..64 -> 1.0.
 */
static int cam_factor_ok(float v)
{
    float a = fabsf(v);
    return isfinite(v) && a >= (1.0f / 64.0f) && a <= 64.0f;
}

static void cam_repair(uint32_t cam)
{
    static const uint16_t offs[6] = { 0x140, 0x144, 0x180, 0x184, 0x188, 0x18C };
    static int said;
    int i, bad = 0;

    for (i = 0; i < 6; i++)
        if (!cam_factor_ok(cam_f(cam + offs[i])))
            bad |= 1 << i;
    if (!bad)
        return;
    if (said < 8) {
        uint32_t tgt = MEM32(cam + 0x28u);
        uint32_t vt = (tgt >= 0x10000u) ? MEM32(tgt) : 0u;
        uint32_t m2 = (vt >= 0x10000u) ? MEM32(vt + 8u) : 0u;
        said++;
        log_msg(LOG_WARN, "CAMFIX", "camera %08X: bad factors (mask %02X) set to 1.0 | target %08X"
                " vtbl %08X slot2 %08X | viewport %d,%d %dx%d z %.3f..%.3f (from %08X)",
                cam, bad, tgt, vt, m2,
                (int32_t)MEM32(cam + 0x118u), (int32_t)MEM32(cam + 0x11Cu),
                (int32_t)MEM32(cam + 0x120u), (int32_t)MEM32(cam + 0x124u),
                cam_f(cam + 0x128u), cam_f(cam + 0x12Cu), MEM32(g_esp));
        streetv3_LogGuestChain("CAMFIX");
    }
    for (i = 0; i < 6; i++)
        if (bad & (1 << i))
            cam_set(cam + offs[i], 1.0f);
}

void sub_002239F0(void)
{
    uint32_t cam = g_ecx;
    float k = (4.0f / 3.0f) / streetv3_Aspect();
    float k140, k180, k184;
    float fov = cam_f(g_esp + 4), a2f = cam_f(g_esp + 8);
    float znf = cam_f(g_esp + 12), zff = cam_f(g_esp + 16);
    if (cam >= 0x10000u)
        cam_repair(cam);
    /* A camera set up from uninitialised memory (Vol. 2: NaN / -1.7e38
     * arguments) is neither logged nor widened. */
    if (!isfinite(fov) || !isfinite(a2f) || !isfinite(znf) || !isfinite(zff)
        || fov <= 0.0f || fov >= 180.0f || a2f <= 0.0f || cam < 0x10000u) {
        sub_002239F0_gen();
        return;
    }
    {
        static struct { uint32_t cam, a1, a2, n; } seen[16];
        uint32_t a1 = MEM32(g_esp + 4), a2 = MEM32(g_esp + 8);
        int i;
        for (i = 0; i < 16 && seen[i].cam && seen[i].cam != cam; i++)
            ;
        if (i < 16 && seen[i].n < 4 && (!seen[i].cam || seen[i].a1 != a1 || seen[i].a2 != a2)) {
            seen[i].cam = cam;
            seen[i].a1 = a1;
            seen[i].a2 = a2;
            seen[i].n++;
            log_msg(LOG_WARN, "PROJ", "camera %08X: fov %.3f, y %.3f, zn %.2f zf %.1f | x %.4f y %.4f |"
                    " cull %.4f %.4f %.4f %.4f | widened x%.3f (from %08X)",
                    cam, fov, a2f, znf, zff, cam_f(cam + 0x140), cam_f(cam + 0x144),
                    cam_f(cam + 0x180), cam_f(cam + 0x184), cam_f(cam + 0x188), cam_f(cam + 0x18C),
                    1.0f / k, MEM32(g_esp));
        }
    }
    if (k > 0.99f) {
        sub_002239F0_gen();
        return;
    }
    k140 = cam_f(cam + 0x140);
    k180 = cam_f(cam + 0x180);
    k184 = cam_f(cam + 0x184);
    cam_set(cam + 0x140, k140 * k);
    cam_set(cam + 0x180, k180 / k);
    cam_set(cam + 0x184, k184 / k);
    sub_002239F0_gen();
    cam_set(cam + 0x140, k140);
    cam_set(cam + 0x180, k180);
    cam_set(cam + 0x184, k184);
}

/*
 * sub_001B4320 - a quad's horizontal view test (stdcall-like thiscall:
 * ecx = the scene, four stack args, ret 0x10): arg1 the view matrix, arg2
 * t = tan(half the horizontal fov), arg3 / arg4 the quad's corners. The four
 * corners go to camera space (sub_001AC7D0); the quad is drawn when one lies
 * within |x| <= t * z, or an edge crosses that wedge. Its only caller,
 * sub_001EA0C0, runs it over a list of background quads (the arena's
 * scenery; popping at the screen edges in 16:9) with t read from the global
 * game camera (sub_001E4380 -> 0x0046F5B0, +0x10).
 *
 * That t is tan(fov / 2) of the camera's own 45-degree fov, set by the
 * camera object (0x001D70EA / 0x001CE4CC) and never widened: neither by the
 * projection widening above (sub_002239F0 changes the matrix and the
 * camera's culling planes, not the object's +0x10), nor even by the game's
 * own 16:9 mode (sub_001CE450 widens the fov it passes, but stores tan of the
 * unwidened one). So in widescreen these quads were culled at the 4:3 edge
 * while the screen showed a third more on each side.
 *
 * Widescreen: t is made aspect / (4:3) wider for the call, exactly the
 * factor the projection gets (1.333 at 16:9). The argument slot is the
 * caller's push for this call only. RECOMP_WIDE_CULL=0: as the game had it.
 */
extern void sub_001B4320_gen(void);

void sub_001B4320(void)
{
    /* RECOMP_WIDE_CULL: 0 = off, 1 (default) = the whole 16:9 view (x1.333,
     * exactly the visible frustum), or a factor between 1 and that (1.22:
     * fewer draws in a match, scenery at the very edges culled early). */
    static int on = -1;
    static float lim;
    float w = streetv3_Aspect() / (4.0f / 3.0f);
    if (on < 0) {
        const char *e = getenv("RECOMP_WIDE_CULL");
        double f = e ? atof(e) : 1.0;
        on = !(e && *e == '0');
        lim = f > 1.0 && f < 4.0 ? (float)f : 0.0f;
    }
    if (lim > 1.0f && w > lim)
        w = lim;
    if (on && w > 1.01f) {
        float t = cam_f(g_esp + 8);
        if (isfinite(t) && t > 0.0f && t < 100.0f)
            cam_set(g_esp + 8, t * w);
    }
    sub_001B4320_gen();
}

/*
 * D3D pushbuffer KickOff (sub_00356EE0) and KickOffAndWait (sub_00356F90),
 * XDK 5849 D3D section (Vol. 2: sub_00205620 / sub_00205700, same design).
 * Both thiscall (ecx = the device, 0x00362518's object), no stack arguments,
 * plain ret.
 *
 * The originals set bit 16 of PFB+0x100410 (regs = [[0x362518]+0x1C28]) after
 * an sfence and spin until it clears. On RAM-backed registers only the
 * toolkit's ack thread clears it, and that thread sleeps 1 ms at a time once
 * kicks are more than 2 ms apart: every kick stalled ~1 ms (slow gameplay).
 * Here: a full barrier (what the sfence and the round trip gave -- pushbuffer
 * words visible before the PUT store) and no bit, no spin. Everything else as
 * the original, from V3's disassembly (0x00356EE0..0x00356FFA):
 *   KickOff, not in the 0x2000 state: PUT = (flags & 4 ? [dev+0x770] : [dev])
 *   & 0x0FFFFFFF to [[dev+0x1C20]+0x40]; if [0x362070], call sub_00353B80 until
 *   it returns 0 and set flag 0x2000. In the 0x2000 state: [dev+0x1C20] =
 *   0x362020, PUT and GET = [dev] & 0x0FFFFFFF, *[dev+0x30] = [dev+0x2C] - 2,
 *   [dev+0x1DE4] = [dev+0x2478].
 *   KickOffAndWait: the first half, always draining; nothing in 0x2000 state.
 * Guest-ABI rules (P2 boot 5 crashed on the first version, which broke them):
 * each call into lifted code pushes a guest return address first, the
 * override pops its own on return (g_esp += 4), and eax/ecx/edx are left as
 * the original leaves them. STREETV3NX_KICK_SPIN=1 restores the spin.
 */
extern void sub_00353B80(void);

static int kick_spin(void)
{
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("SSX3NX_KICK_SPIN");
        if (!e) e = getenv("STREETV3NX_KICK_SPIN");
        v = e && e[0] == '1';
    }
    return v;
}

/* The flush: barrier, or the original's set-and-spin under KICK_SPIN. */
static void kick_flush(void)
{
    uint32_t regs = MEM32(MEM32(0x00362518u) + 0x1C28u);
#if defined(_MSC_VER)
    MemoryBarrier();
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
    if (kick_spin()) {
        ST32(regs + 0x100410u, MEM32(regs + 0x100410u) | 0x10000u);
        while (MEM32(regs + 0x100410u) & 0x10000u)
            RECOMP_LOOP_YIELD();
    }
    g_eax = regs;
}

/* sub_00353B80 until it returns 0 (thiscall on ecx as the caller left it). */
static void kick_drain(uint32_t ecx, uint32_t ret_va)
{
    do {
        RECOMP_LOOP_YIELD();
        g_ecx = ecx;
        PUSH32(g_esp, ret_va);
        sub_00353B80();
    } while (g_eax != 0u);
}

void sub_00356EE0(void)
{
    uint32_t dev = g_ecx;
    uint32_t flags = MEM32(dev + 8u);
    uint32_t put = (flags & 4u) ? MEM32(dev + 0x770u) : MEM32(dev);

    if ((flags & 0x2000u) == 0u) {
        uint32_t dma;
        kick_flush();
        dma = MEM32(dev + 0x1C20u);
        put &= 0x0FFFFFFFu;
        ST32(dma + 0x40u, put);
        g_ecx = dma;
        g_edx = put;
        g_eax = MEM32(0x00362070u);
        if (g_eax != 0u) {
            kick_drain(dma, 0x00356F49u);
            ST32(dev + 8u, MEM32(dev + 8u) | 0x2000u);
        }
    } else {
        uint32_t dma = 0x00362020u;     /* 0x362060 - 0x40 */
        uint32_t p = MEM32(dev) & 0x0FFFFFFFu;
        ST32(dev + 0x1C20u, dma);
        ST32(dma + 0x40u, p);
        ST32(dma + 0x44u, p);
        g_eax = MEM32(dev + 0x2Cu) - 2u;
        g_ecx = MEM32(dev + 0x30u);
        ST32(g_ecx, g_eax);
        g_edx = MEM32(dev + 0x2478u);
        ST32(dev + 0x1DE4u, g_edx);
    }
    g_esp += 4;
}

void sub_00356F90(void)
{
    uint32_t dev = g_ecx;
    uint32_t flags = MEM32(dev + 8u);
    uint32_t put = (flags & 4u) ? MEM32(dev + 0x770u) : MEM32(dev);

    g_eax = flags;
    if ((flags & 0x2000u) == 0u) {
        uint32_t dma;
        kick_flush();
        dma = MEM32(dev + 0x1C20u);
        ST32(dma + 0x40u, put & 0x0FFFFFFFu);
        kick_drain(dma, 0x00356FF5u);
    }
    g_esp += 4;
}

/* =========================================================================
 * Create Look / V3 Store item previews: the video decoder's inner loops
 * ========================================================================= */
/*
 * The item previews in Create Look and the V3 Store are short video clips
 * decoded on the CPU by an MPEG-style macroblock decoder (sub_0024C18D ->
 * sub_0024CAE7: a bit reader, 16x16 / 8x8 blocks in 16.16 fixed point, an
 * IDCT, clamped through a 512-byte table at 0x476530). Lifted, its byte
 * loops keep every x86 register in a global and work out flags per
 * instruction: the GAME thread sat at 94% in guest code, [HOTPC] in
 * sub_0024C79E / C80E / C87E / C9AA, 2-15 FPS for half a minute while six
 * clips played (STREETV3NX_hUkWAp.log). These are the same leaves in C:
 * the same stores, in the same order, the same registers on return.
 * STREETV3NX_NATIVE_VIDEO=0: the lifted code.
 */
extern void sub_0024C6EA_gen(void);
extern void sub_0024C727_gen(void);
extern void sub_0024C749_gen(void);
extern void sub_0024C79E_gen(void);
extern void sub_0024C80E_gen(void);
extern void sub_0024C87E_gen(void);
extern void sub_0024C9AA_gen(void);

static int native_video(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("STREETV3NX_NATIVE_VIDEO");
        on = !(e && e[0] == '0');
        fprintf(stderr, "[VIDEO] item preview decoder loops: %s (STREETV3NX_NATIVE_VIDEO)\n",
                on ? "native" : "lifted");
    }
    return on;
}

#define MV_BITS  0x00475920u    /* bit buffer, MSB first */
#define MV_AVAIL 0x00474D18u    /* bits in it */
#define MV_PTR   0x00476730u    /* next 16-bit word of the stream */
#define MV_VLC   0x00475820u    /* 64 entries: length in bits 0-7, value in 22-31 */
#define MV_DC    0x00476838u    /* the fill value of sub_0024C749 */
#define MV_CLAMP 0x00476530u    /* 512 bytes */

/* Bit reader: drop CL bits, refill 16 when fewer than 16 are left.
 * Register args: ECX = count. Refill leaves EAX = the shifted word and ECX =
 * the refill shift, as the original. */
static void mv_skip(void)
{
    uint32_t n = g_ecx, avail;
    ST32(MV_BITS, MEM32(MV_BITS) << (n & 31));
    avail = MEM32(MV_AVAIL) - n;
    ST32(MV_AVAIL, avail);
    if ((int32_t)avail < 16) {
        uint32_t p = MEM32(MV_PTR), w = MEM16(p), sh = 16u - avail;
        ST32(MV_AVAIL, avail + 16u);
        w <<= (sh & 31);
        ST32(MV_BITS, MEM32(MV_BITS) | w);
        ST32(MV_PTR, p + 2u);
        g_eax = w;
        g_ecx = sh;
    }
}

void sub_0024C6EA(void)                 /* bit reader skip, ECX = bits; ret */
{
    if (!native_video()) { sub_0024C6EA_gen(); return; }
    mv_skip();
    g_esp += 4;
}

/* One code from the 64-entry table on the top 6 bits: EAX = value (bits
 * 22-31, signed), EDX = the entry, ECX as the skip leaves it. */
void sub_0024C727(void)                 /* read one VLC; ret */
{
    uint32_t ent;
    if (!native_video()) { sub_0024C727_gen(); return; }
    ent = MEM32(MV_VLC + (MEM32(MV_BITS) >> 26) * 4u);
    g_edx = ent;
    g_ecx = ent & 0xFFu;
    mv_skip();
    g_eax = (uint32_t)((int32_t)ent >> 22);
    g_esp += 4;
}

/* Fill an 8x8 block of dwords with [0x476838]: EAX = dst, ECX = row
 * stride in dwords. Leaves EAX past the block, ECX = stride * 4, EDX = 0. */
void sub_0024C749(void)
{
    uint32_t dst = g_eax, st = g_ecx << 2;
    int r, c;
    if (!native_video()) { sub_0024C749_gen(); return; }
    for (r = 0; r < 8; r++, dst += st)
        for (c = 0; c < 8; c++)
            ST32(dst + 4u * c, MEM32(MV_DC));
    g_eax = dst; g_ecx = st; g_edx = 0;
    g_esp += 4;
}

/* 8 rows of 8 bytes (EAX = src, [esp+4] = its stride) into 16.16 dwords
 * ((byte + EDX) << 16) at ECX, `step` bytes a row. */
static void mv_load(uint32_t step)
{
    uint32_t src = g_eax, dst = g_ecx, bias = g_edx, st = MEM32(g_esp + 4);
    int r, c;
    for (r = 0; r < 8; r++, src += st, dst += step)
        for (c = 0; c < 8; c++)
            ST32(dst + 4u * c, (MEM8(src + c) + bias) << 16);
    g_eax = src; g_ecx = dst;
}

void sub_0024C79E(void)                 /* 8x8 into a 16-wide block; cdecl stride */
{
    if (!native_video()) { sub_0024C79E_gen(); return; }
    mv_load(0x40);
    g_esp += 4;
}

void sub_0024C80E(void)                 /* 8x8 into an 8-wide block; cdecl stride */
{
    if (!native_video()) { sub_0024C80E_gen(); return; }
    mv_load(0x20);
    g_esp += 4;
}

/* rows x cols of 16.16 dwords (ECX, `step` bytes a row) to bytes at EAX
 * ([esp+4] = its stride) through the clamp table on the integer part's low
 * 9 bits. Leaves EAX = 0x1FF, ECX past the block, EDX = the last byte. */
static void mv_store(int rows, int cols, uint32_t step)
{
    uint32_t dst = g_eax, src = g_ecx, st = MEM32(g_esp + 4), last = g_edx;
    int r, c;
    for (r = 0; r < rows; r++, src += step, dst += st)
        for (c = 0; c < cols; c++) {
            uint32_t idx = MEM16(src + 4u * c + 2u) & 0x1FFu;
            uint8_t b = MEM8(MV_CLAMP + idx);
            ST8(dst + c, b);
            last = (idx & 0x100u) | b;  /* mov dl, [table]: only DL replaced */
        }
    g_eax = 0x1FF; g_ecx = src; g_edx = last;
}

void sub_0024C87E(void)                 /* 16x16 block out; cdecl stride */
{
    if (!native_video()) { sub_0024C87E_gen(); return; }
    mv_store(16, 16, 0x40);
    g_esp += 4;
}

void sub_0024C9AA(void)                 /* 8x8 block out; cdecl stride */
{
    if (!native_video()) { sub_0024C9AA_gen(); return; }
    mv_store(8, 8, 0x20);
    g_esp += 4;
}

/*
 * The same decoder, second round (STREETV3NX_TnsFIF.log: Create Look still
 * 1-26 FPS with the leaves above native). sub_0024D11B is a second copy of
 * the bit reader (sub_0024C6EA); sub_0024D158 decodes one block's
 * coefficients; sub_0024CFF3 is the 8x8 inverse DCT (eight column passes,
 * sub_0024CD4F, then eight row passes, sub_0024CECD -- the guest code calls
 * those two from nowhere else). Same arithmetic to the bit: 32-bit wrapping
 * adds, the 16.16 multiply rounded by the carry out of bit 15 (imul; shl
 * edx, 16; shr eax, 16; adc eax, edx), the same stores, the same registers
 * on return. STREETV3NX_NATIVE_VIDEO=0: the lifted code.
 */
extern void sub_0024D11B_gen(void);
extern void sub_0024D158_gen(void);
extern void sub_0024CFF3_gen(void);

#define MV_COEF  0x00476838u    /* 64 coefficients (DC = MV_DC) */
#define MV_TMP   0x00476738u    /* the IDCT's column-pass output */
#define MV_QUANT 0x00475120u    /* per position, 64 dwords */
#define MV_ZZ    0x003DFD28u    /* zigzag: position index per step */
#define MV_TAB1  0x00475928u    /* run/level codes on the top 9 bits */
#define MV_TAB2  0x00475420u    /* ... the long ones, after 9 bits, on 8 */
#define MV_TAB3  0x00476130u    /* ... after 6 bits, on 8 */

void sub_0024D11B(void)                 /* bit reader skip (copy of sub_0024C6EA); ret */
{
    if (!native_video()) { sub_0024D11B_gen(); return; }
    mv_skip();
    g_esp += 4;
}

static void mv_skip_n(uint32_t n)
{
    g_ecx = n;
    mv_skip();
}

/* One block's coefficients: DC from the top byte, then run / level codes in
 * zigzag order until the end-of-block code. EAX = the last position + 1. */
void sub_0024D158(void)
{
    uint32_t pos = 1, ent = 0, a;
    if (!native_video()) { sub_0024D158_gen(); return; }
    ST32(MV_COEF, (uint32_t)((int32_t)(int8_t)MEM8(MV_BITS + 3) * (int32_t)MEM32(MV_QUANT)));
    mv_skip_n(8);
    for (a = MV_COEF + 4u; a < MV_COEF + 64u * 4u; a += 4u)
        ST32(a, 0);
    for (;;) {
        uint32_t n, slot;
        ent = MEM32(MV_TAB1 + (MEM32(MV_BITS) >> 23) * 4u);
        n = ent & 0xFFu;
        if ((int32_t)n > 9) {
            if (n & 0x20) {
                if (n & 0x10) {             /* end of block */
                    mv_skip_n(2);
                    g_eax = pos;
                    g_edx = ent;
                    g_esp += 4;
                    return;
                }
                mv_skip_n(6);               /* escape: 16 literal bits */
                ent = MEM32(MV_BITS);
                n = 16;
            } else if (n & 0x10) {
                mv_skip_n(6);
                ent = MEM32(MV_TAB3 + MEM8(MV_BITS + 3) * 4u);
                n = ent & 0xFFu;
            } else {
                mv_skip_n(9);
                ent = MEM32(MV_TAB2 + MEM8(MV_BITS + 3) * 4u);
                n = ent & 0xFFu;
            }
        }
        mv_skip_n(n);
        pos += (ent >> 16) & 0x3Fu;
        slot = MEM32(MV_ZZ + pos * 4u) << 2;
        ST32(MV_COEF + slot, (uint32_t)(((int32_t)ent >> 22) * (int32_t)MEM32(MV_QUANT + slot)));
        pos++;
    }
}

/* (a * c) >> 16, rounded by bit 15, as the guest's imul / adc sequence */
static inline uint32_t mv_fm(uint32_t a, int32_t c)
{
    int64_t p = (int64_t)(int32_t)a * c;
    return (uint32_t)((uint64_t)p >> 16) + (uint32_t)(((uint64_t)p >> 15) & 1u);
}

/* One 8-point pass: src = 8 consecutive dwords, dst every `dstep` bytes.
 * Returns out[3..5] in r[] (the registers the guest pass leaves). */
static void mv_idct8(uint32_t src, uint32_t dst, uint32_t dstep, int dc_shortcut, uint32_t r[3])
{
    uint32_t s[8], o[8];
    uint32_t d53, a17, d17, a35, m, z5, P, Q, R, S, R2, Q2, e0, e1, E, F;
    int k;
    for (k = 0; k < 8; k++)
        s[k] = MEM32(src + 4u * k);
    if (dc_shortcut && !(s[1] | s[2] | s[3] | s[4] | s[5] | s[6] | s[7])) {
        for (k = 0; k < 8; k++)
            ST32(dst + dstep * k, MEM32(src));
        return;                         /* leaves the registers to the caller's next pass */
    }
    d53 = s[5] - s[3];
    a17 = s[7] + s[1];
    d17 = s[1] - s[7];
    a35 = s[5] + s[3];
    m = a17 - a35;
    S = a35 + a17;
    z5 = mv_fm(d17 + d53, 0x61F8);
    P = mv_fm(d53, 0x8A8C) + z5;
    Q = mv_fm(m, 0xB505);
    R = mv_fm(d17, 0x14E7B) - z5;
    S += R;
    R2 = R + Q;
    Q2 = Q + P;
    e0 = s[4] + s[0];
    e1 = s[0] - s[4];
    E = mv_fm(s[2] - s[6], 0xB505);
    F = s[2] + s[6] + E;
    o[0] = S + (e0 + F);
    o[1] = R2 + (e1 + E);
    o[2] = Q2 + (e1 - E);
    o[3] = P + (e0 - F);
    o[4] = (e0 - F) - P;
    o[5] = (e1 - E) - Q2;
    o[6] = (e1 + E) - R2;
    o[7] = (e0 + F) - S;
    for (k = 0; k < 8; k++)
        ST32(dst + dstep * k, o[k]);
    r[0] = o[3]; r[1] = o[4]; r[2] = o[5];
}

/* 8x8 inverse DCT of MV_COEF into the block at [esp+4], [esp+8] dwords a
 * row (cdecl). */
void sub_0024CFF3(void)
{
    uint32_t out, st, r[3] = { g_eax, g_ecx, g_edx };
    int k;
    if (!native_video()) { sub_0024CFF3_gen(); return; }
    out = MEM32(g_esp + 4);
    st = MEM32(g_esp + 8) * 4u;
    for (k = 0; k < 8; k++)
        mv_idct8(MV_COEF + 0x20u * k, MV_TMP + 4u * k, 0x20, 1, r);
    for (k = 0; k < 8; k++)
        mv_idct8(MV_TMP + 0x20u * k, out + st * k, 4, 0, r);
    g_eax = r[0]; g_ecx = r[1]; g_edx = r[2];
    g_esp += 4;
}

/*
 * Create Look / V3 Store thumbnails: EA's median-cut colour quantiser
 * (STREETV3NX_Pm8Uid.log: GAME 61% in these four, under sub_002BE6D9, the
 * per-box split step). Not a decompressor: each step takes a box of 32-bit
 * pixels, gathers its statistics (sub_002BD802: min / max per channel, the
 * 3x3 covariance), finds the principal axis (sub_002BDB6E: 20 power
 * iterations), projects every pixel onto it into a 64-bin histogram
 * (sub_002BDF50, with the bin clamped to 0..63; sub_002BDC81, the unclamped
 * twin for boxes under the caller's limit), and partitions the pixels about
 * the chosen bin (sub_002BE525, two-pointer swap of the pixels and of the
 * 0 / 2 / 4-byte side array). All four are called only from sub_002BE6D9.
 *
 * Calling conventions (from the disassembly):
 *   sub_002BD802  eax = the 0x3C-byte stats out; cdecl args base, labels,
 *                 aux, stride, type, start, count; returns al = trace > 0.
 *   sub_002BDF50  eax = start, ecx = stats; args base, labels, aux, stride,
 *                 type, count, histogram (64 x 32 bytes).
 *   sub_002BDC81  eax = start, ecx = stats, ebx = histogram; args base,
 *                 labels, aux, stride, type, count.
 *   sub_002BE525  ecx = count; args base, labels, aux, stride, type, start,
 *                 the bin threshold, label below, label above; returns the
 *                 number of pixels below.
 * Same operations in the same order on single floats, with FP contraction
 * off (as SSE: no fused multiply-adds), cvtss2si rounding to nearest (the
 * x86 default mode), the x87 normalisation in double. Caller-visible
 * registers as the guest leaves them where the caller reads any.
 * STREETV3NX_NATIVE_UNPACK=0: the lifted code.
 */
extern void sub_002BD802_gen(void);
extern void sub_002BDF50_gen(void);
extern void sub_002BDC81_gen(void);
extern void sub_002BE525_gen(void);

#pragma GCC push_options
#pragma GCC optimize ("fp-contract=off")

static int native_unpack(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("STREETV3NX_NATIVE_UNPACK");
        on = !(e && e[0] == '0');
        fprintf(stderr, "[UNPACK] thumbnail colour quantiser: %s (STREETV3NX_NATIVE_UNPACK)\n",
                on ? "native" : "lifted");
    }
    return on;
}

/* [ebp + off] of the callee's frame, read at entry (g_esp -> return address) */
#define MQ_ARG(off) MEM32(g_esp + (uint32_t)(off) - 4u)
#define MQ_ONE  0x003AA7D0u     /* 1.0f */
#define MQ_BINS 0x003E52A0u     /* 63.0f */

static inline int32_t mq_cvt(float x)   /* cvtss2si, round to nearest even */
{
    if (!(x >= -2147483648.0f && x < 2147483648.0f))
        return (int32_t)0x80000000u;
    return (int32_t)rintf(x);
}

void sub_002BD802(void)                 /* box statistics */
{
    uint32_t out, p, stride, d, e;
    int32_t count, rem, mn0 = 255, mn1 = 255, mn2 = 255, mx0 = 0, mx1 = 0, mx2 = 0;
    float T0 = 0, T1 = 0, T2 = 0, T00 = 0, T01 = 0, T02 = 0, T11 = 0, T12 = 0, T22 = 0;
    float n, inv, c00, c01, c02, c11, c12, c22;
    uint32_t edx;
    int k, j;
    if (!native_unpack()) { sub_002BD802_gen(); return; }
    out = g_eax;
    stride = MQ_ARG(0x14);
    p = stride * MQ_ARG(0x1C) + MQ_ARG(8);
    count = (int32_t)MQ_ARG(0x20);
    for (rem = count; rem > 0; ) {
        int32_t m = rem > 0x80 ? 0x80 : rem;
        float s0 = 0, s1 = 0, s2 = 0, s00 = 0, s01 = 0, s02 = 0, s11 = 0, s12 = 0, s22 = 0;
        rem -= m;
        do {
            int32_t b0 = MEM8(p), b1 = MEM8(p + 1), b2 = MEM8(p + 2);
            float f0 = (float)b0, f1 = (float)b1, f2 = (float)b2;
            p += stride;
            if (mn0 >= b0) mn0 = b0;
            if (mn1 >= b1) mn1 = b1;
            if (mn2 >= b2) mn2 = b2;
            if (mx0 <= b0) mx0 = b0;
            if (mx1 <= b1) mx1 = b1;
            if (mx2 <= b2) mx2 = b2;
            s0 = f0 + s0; s1 = f1 + s1; s2 = f2 + s2;
            s00 = f0 * f0 + s00; s01 = f1 * f0 + s01; s02 = f2 * f0 + s02;
            s11 = f1 * f1 + s11; s12 = f2 * f1 + s12; s22 = f2 * f2 + s22;
        } while (--m);
        T0 += s0; T1 += s1; T2 += s2; T00 += s00; T01 += s01;
        T02 += s02; T11 += s11; T12 += s12; T22 += s22;
    }
    n = (float)count;
    inv = cam_f(MQ_ONE) / (n * n);
    c00 = (n * T00 - T0 * T0) * inv;
    c01 = (n * T01 - T1 * T0) * inv;
    c02 = (n * T02 - T2 * T0) * inv;
    c11 = (n * T11 - T1 * T1) * inv;
    c12 = (n * T12 - T2 * T1) * inv;
    c22 = (n * T22 - T2 * T2) * inv;
    ST32(out + 0x00, mn0); ST32(out + 0x04, mn1); ST32(out + 0x08, mn2);
    ST32(out + 0x0C, mx0); ST32(out + 0x10, mx1); ST32(out + 0x14, mx2);
    cam_set(out + 0x18, c00); cam_set(out + 0x1C, c01); cam_set(out + 0x20, c02);
    cam_set(out + 0x24, c01); cam_set(out + 0x28, c11); cam_set(out + 0x2C, c12);
    cam_set(out + 0x30, c02); cam_set(out + 0x34, c12); cam_set(out + 0x38, c22);
    edx = 0;
    for (k = 0; k < 3; k++) {
        d = out + 0x18 + 0x10u * k;     /* the diagonal: negative -> 0 */
        if (0.0f > cam_f(d))
            ST32(d, 0);
        e = out + 0x18 + 4u * k;        /* a flat channel: its row and column -> 0 */
        edx = MEM32(e - 0x18);
        if (edx == MEM32(e - 0x0C)) {
            for (j = 0; j < 3; j++) {
                ST32(e + 0x0Cu * j, 0);
                ST32(out + 0x18 + 0x0Cu * k + 4u * j, 0);
            }
            edx = e + 0x24;
        }
    }
    g_eax = (cam_f(out + 0x38) + cam_f(out + 0x28)) + cam_f(out + 0x18) > 0.0f;
    g_ecx = out + 0x18;
    g_edx = edx;
    g_esp += 4;
}

/* sub_002BDB6E: the principal axis of the stats' covariance (the guest's
 * leaf, called only by the two binning functions below) */
static void mq_axis(uint32_t st, float v[3])
{
    float C[9], one = cam_f(MQ_ONE);
    int32_t best = (int32_t)(MEM32(st + 0x0C) - MEM32(st));
    int ax = 0, i, it;
    for (i = 1; i < 3; i++) {
        int32_t r = (int32_t)(MEM32(st + 0x0C + 4u * i) - MEM32(st + 4u * i));
        if (r > best) { best = r; ax = i; }
    }
    for (i = 0; i < 9; i++)
        C[i] = cam_f(st + 0x18 + 4u * i);
    v[0] = v[1] = v[2] = 0.0f;
    v[ax] = one;
    for (it = 0; it < 20; it++) {
        float x = (v[2] * C[2] + C[0] * v[0]) + v[1] * C[1];
        float y = (v[2] * C[5] + C[3] * v[0]) + v[1] * C[4];
        float z = (v[2] * C[8] + C[7] * v[1]) + C[6] * v[0];
        double l = sqrt((double)z * z + (double)y * y + (double)x * x);
        float r = (float)((double)one / l);
        v[0] = r * x; v[1] = r * y; v[2] = r * z;
    }
}

/* project the pixels [start, start + count) onto the axis, label each with
 * its bin, accumulate the bins (sum r, g, b; sum of squares; count) */
static uint32_t mq_bin(uint32_t start, int32_t count, uint32_t st, uint32_t hist,
                       int clamp)
{
    uint32_t base = MQ_ARG(8), lab = MQ_ARG(0x0C), stride = MQ_ARG(0x14), p, b = hist;
    int32_t i, end;
    float v[3], lo = 0.0f, hi = 0.0f, sc, off;
    mq_axis(st, v);
    for (i = 0; i < 3; i++) {
        float a = (float)(int32_t)MEM32(st + 4u * i) * v[i];
        float c = (float)(int32_t)MEM32(st + 0x0C + 4u * i) * v[i];
        lo = (c > a ? a : c) + lo;
        hi = (a > c ? a : c) + hi;
    }
    sc = cam_f(MQ_BINS) / (hi - lo);
    off = 0.0f - sc * lo;
    for (i = 0; i < 3; i++)
        v[i] = v[i] * sc;
    for (i = 0; i < 0x200; i++)
        ST32(hist + 4u * i, 0);
    p = stride * start + base;
    end = (int32_t)(start + (uint32_t)count);
    for (i = (int32_t)start; i < end; i++, p += stride) {
        float f0 = (float)MEM8(p), f1 = (float)MEM8(p + 1), f2 = (float)MEM8(p + 2);
        int32_t idx = mq_cvt(((f2 * v[2] + f1 * v[1]) + f0 * v[0]) + off);
        if (clamp) {
            if (idx < 0) idx = 0;
            if (idx > 0x3F) idx = 0x3F;
        }
        ST8(lab + (uint32_t)i, (uint8_t)idx);
        b = hist + ((uint32_t)idx << 5);
        cam_set(b + 0x00, cam_f(b + 0x00) + f0);
        cam_set(b + 0x04, cam_f(b + 0x04) + f1);
        cam_set(b + 0x08, cam_f(b + 0x08) + f2);
        ST32(b + 0x1C, MEM32(b + 0x1C) + 1);
        cam_set(b + 0x18, ((f2 * f2 + f1 * f1) + f0 * f0) + cam_f(b + 0x18));
    }
    return b;
}

void sub_002BDF50(void)                 /* bin a large box, clamped */
{
    if (!native_unpack()) { sub_002BDF50_gen(); return; }
    g_eax = mq_bin(g_eax, (int32_t)MQ_ARG(0x1C), g_ecx, MQ_ARG(0x20), 1);
    g_esp += 4;
}

void sub_002BDC81(void)                 /* bin a small box, unclamped */
{
    if (!native_unpack()) { sub_002BDC81_gen(); return; }
    g_eax = mq_bin(g_eax, (int32_t)MQ_ARG(0x1C), g_ecx, g_ebx, 0);
    g_esp += 4;
}

void sub_002BE525(void)                 /* partition about the threshold bin */
{
    uint32_t base, lab, aux, stride, type, start, s, d;
    int32_t thr, a, c;
    uint8_t la, lb;
    if (!native_unpack()) { sub_002BE525_gen(); return; }
    base = MQ_ARG(8); lab = MQ_ARG(0x0C); aux = MQ_ARG(0x10);
    stride = MQ_ARG(0x14); type = MQ_ARG(0x18); start = MQ_ARG(0x1C);
    thr = (int32_t)MQ_ARG(0x20);
    la = (uint8_t)MQ_ARG(0x24); lb = (uint8_t)MQ_ARG(0x28);
    a = (int32_t)start;
    c = (int32_t)(start + g_ecx - 1);
    s = stride * (uint32_t)a + base;
    d = stride * (uint32_t)c + base;
    if (type != 0 && type != 2 && type != 4)
        goto done;
lo:
    if ((int32_t)MEM8(lab + (uint32_t)a) < thr) {
        ST8(lab + (uint32_t)a, la);
        s += stride; a++;
        if (a >= c) goto hi;
        goto lo;
    }
hi:
    if ((int32_t)MEM8(lab + (uint32_t)c) >= thr) {
        ST8(lab + (uint32_t)c, lb);
        d -= stride; c--;
        if (a >= c) goto next;
        goto hi;
    }
    if (a >= c) goto next;
    if (type == 2) {
        uint16_t t = MEM16(aux + 2u * a);
        ST16(aux + 2u * a, MEM16(aux + 2u * c));
        ST16(aux + 2u * c, t);
    } else if (type == 4) {
        uint32_t t = MEM32(aux + 4u * a);
        ST32(aux + 4u * a, MEM32(aux + 4u * c));
        ST32(aux + 4u * c, t);
    }
    {
        uint32_t t = MEM32(s);
        ST32(s, MEM32(d));
        ST32(d, t);
    }
    ST8(lab + (uint32_t)a, la);
    s += stride; d -= stride;
    ST8(lab + (uint32_t)c, lb);
    a++; c--;
next:
    if (a <= c) goto lo;
done:
    g_eax = (uint32_t)a - start;
    g_ecx = (uint32_t)c;
    g_esp += 4;
}

#pragma GCC pop_options

/*
 * Two GAME-thread math leaves from the match profile (STREETV3NX_Pm8Uid.log:
 * sub_00014FA0 4.1%, sub_0030BD02 3.4% of GAME, both called from all over
 * the animation / scene code). STREETV3NX_NATIVE_MATH=0: the lifted code.
 *
 * sub_00014FA0 - quaternion product, x87 (cdecl: out, p, q; plain ret).
 * Both inputs are copied to locals before the result is written, so out may
 * alias either. Each x87 operation goes through RECOMP_FP_PC exactly as the
 * lifted code does it (24-bit precision control: rounded to float after every
 * step), so the result is bit-identical to the lifted path; it just skips the
 * emulated register stack. Leaves EAX = out, ECX / EDX = q.w / q.z bits, the
 * x87 stack balanced, as the guest does.
 *
 * sub_0030BD02 - 4x4 matrix product, SSE (stdcall: out, a, b; ret 0xC;
 * EAX = out). Row i of out = a[i][0]*b0 + a[i][1]*b1 + a[i][2]*b2 +
 * a[i][3]*b3 in that order (addps chain), all reads before any write, so
 * out may alias a or b. FP contraction off: no fused multiply-adds.
 */
extern void sub_00014FA0_gen(void);
extern void sub_0030BD02_gen(void);

#pragma GCC push_options
#pragma GCC optimize ("fp-contract=off")

static int native_math(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("STREETV3NX_NATIVE_MATH");
        on = !(e && e[0] == '0');
        fprintf(stderr, "[MATH] quaternion / matrix product leaves: %s (STREETV3NX_NATIVE_MATH)\n",
                on ? "native" : "lifted");
    }
    return on;
}

void sub_00014FA0(void)
{
    uint32_t out, pa, qa;
    double p0, p1, p2, p3, q0, q1, q2, q3, A, S, W, X, Y, Z, U;
    float z38, p2s, q1s, q2s, t10, v18;
    if (!native_math()) { sub_00014FA0_gen(); return; }
    out = MEM32(g_esp + 4); pa = MEM32(g_esp + 8); qa = MEM32(g_esp + 12);
    p0 = cam_f(pa); p1 = cam_f(pa + 4); p2 = cam_f(pa + 8); p3 = cam_f(pa + 12);
    q0 = cam_f(qa); q1 = cam_f(qa + 4); q2 = cam_f(qa + 8); q3 = cam_f(qa + 12);
    g_ecx = MEM32(qa + 12);
    g_edx = MEM32(qa + 8);
    A = RECOMP_FP_PC(q3 * p3);
    S = RECOMP_FP_PC(RECOMP_FP_PC(q2 * p2) + RECOMP_FP_PC(q1 * p1));
    S = RECOMP_FP_PC(S + RECOMP_FP_PC(q0 * p0));
    W = RECOMP_FP_PC(A - S);
    X = RECOMP_FP_PC(RECOMP_FP_PC(q2 * p1) - RECOMP_FP_PC(q1 * p2));
    Y = RECOMP_FP_PC(RECOMP_FP_PC(p2 * q0) - RECOMP_FP_PC(q2 * p0));
    Z = RECOMP_FP_PC(RECOMP_FP_PC(q1 * p0) - RECOMP_FP_PC(q0 * p1));
    z38 = (float)Z;
    {
        double p0q3 = RECOMP_FP_PC(p0 * q3), p1q3 = RECOMP_FP_PC(p1 * q3);
        p2s = (float)RECOMP_FP_PC(p2 * q3);
        {
            double q0p3 = RECOMP_FP_PC(q0 * p3);
            q1s = (float)RECOMP_FP_PC(q1 * p3);
            q2s = (float)RECOMP_FP_PC(q2 * p3);
            t10 = (float)RECOMP_FP_PC(q0p3 + p0q3);
        }
        U = RECOMP_FP_PC((double)q1s + p1q3);
    }
    v18 = (float)RECOMP_FP_PC((double)q2s + (double)p2s);
    cam_set(out, (float)RECOMP_FP_PC(X + (double)t10));
    cam_set(out + 4, (float)RECOMP_FP_PC(Y + U));
    cam_set(out + 8, (float)RECOMP_FP_PC((double)v18 + (double)z38));
    cam_set(out + 12, (float)W);
    g_eax = out;
    g_esp += 4;
}

void sub_0030BD02(void)
{
    uint32_t out, a, b;
    float B[16], R[16];
    int i, k;
    if (!native_math()) { sub_0030BD02_gen(); return; }
    out = MEM32(g_esp + 4); a = MEM32(g_esp + 8); b = MEM32(g_esp + 12);
    for (k = 0; k < 16; k++)
        B[k] = cam_f(b + 4u * k);
    for (i = 0; i < 4; i++) {
        float a0 = cam_f(a + 16u * i), a1 = cam_f(a + 16u * i + 4),
              a2 = cam_f(a + 16u * i + 8), a3 = cam_f(a + 16u * i + 12);
        for (k = 0; k < 4; k++) {
            float m0 = a0 * B[k], m1 = a1 * B[4 + k], m2 = a2 * B[8 + k], m3 = a3 * B[12 + k];
            R[4 * i + k] = ((m0 + m1) + m2) + m3;
        }
    }
    for (k = 0; k < 16; k++)
        cam_set(out + 4u * k, R[k]);
    g_eax = out;
    g_ecx = out;
    g_esp += 16;
}

#pragma GCC pop_options

/*
 * Three D3D (XDK 5849) push-buffer writers from the GAME-thread match profile
 * (STREETV3NX.log 2026-12-01 13:13: sub_00357B10 3.1%, sub_00355E90 1.5%,
 * sub_00356790 2.0% self of GAME, ~500 draws a frame). The lifted code moves
 * the index / constant data a dword (or an emulated MMX qword) at a time;
 * here it is one memmove when both ranges are plain RAM. Every guest store,
 * every helper call (with the same arguments and return address) and the
 * registers the guest leaves behind are the lifted path's: the D3D helpers
 * sub_0035D780 (lazy state flush), sub_00357380 (reserve push-buffer space,
 * may kick and wait), sub_00357370 (out of space) and sub_00357000 still run
 * lifted. STREETV3NX_NATIVE_D3D=0: the lifted code.
 *
 * Identified from the disassembly (the method numbers are NV2A Kelvin
 * methods; no 5849 reference XBE here for tools/xdk_match.py):
 *  - sub_00357B10 = D3DDevice_DrawIndexedVertices (stdcall: PrimitiveType,
 *    VertexCount, pIndexData; ret 0xC).
 *  - sub_00355E90 = the vertex-shader constant upload behind
 *    SetVertexShaderConstant (ecx = first register, edx = data, [esp+4] =
 *    dword count; ret 4).
 *  - sub_00356790 = D3DDevice_SetPixelShaderConstant (stdcall: Register,
 *    pConstantData, ConstantCount; ret 0xC).
 */
extern void sub_00357B10_gen(void);
extern void sub_00355E90_gen(void);
extern void sub_00356790_gen(void);
extern void sub_0035D780(void);
extern void sub_00357380(void);
extern void sub_00357370(void);
extern void sub_00357000(void);

static int native_d3d(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("STREETV3NX_NATIVE_D3D");
        on = !(e && e[0] == '0');
        fprintf(stderr, "[D3D] index / shader-constant push-buffer writers: %s (STREETV3NX_NATIVE_D3D)\n",
                on ? "native" : "lifted");
    }
    return on;
}

/* n guest dwords from s to d, ascending like rep movsd / the MMX loops. One
 * memmove when both ranges lie in one fast-RAM window; the guest's own
 * accesses (device range included) otherwise. */
static void d3d_copy32(uint32_t d, uint32_t s, uint32_t n)
{
    uint32_t i;
    if (n == 0u)
        return;
#if defined(XBOX_FAST_RAM)
    {
        uint32_t de = d + 4u * n - 1u, se = s + 4u * n - 1u;
        if (XBOX_IS_FAST_RAM(d) && XBOX_IS_FAST_RAM(de) && !((d ^ de) >> 31)
            && XBOX_IS_FAST_RAM(s) && XBOX_IS_FAST_RAM(se) && !((s ^ se) >> 31)) {
            memmove((void *)xbox_fast_host(d), (const void *)xbox_fast_host(s), 4u * n);
            return;
        }
    }
#endif
    for (i = 0; i < n; i++)
        ST32(d + 4u * i, MEM32(s + 4u * i));
}

/* sub_00357380(dwords): push-buffer space; returns the put pointer. */
static uint32_t d3d_reserve(uint32_t dwords, uint32_t ret_va)
{
    PUSH32(g_esp, dwords);
    PUSH32(g_esp, ret_va);
    sub_00357380();
    return g_eax;
}

/* sub_00357370(): the push buffer is full; returns the new put pointer. */
static uint32_t d3d_full(uint32_t ret_va)
{
    PUSH32(g_esp, ret_va);
    sub_00357370();
    return g_eax;
}

void sub_00357B10(void)
{
    uint32_t sp = g_esp, dev, prim, cnt, src, p, a, n, rem, flags;
    if (!native_d3d()) { sub_00357B10_gen(); return; }
    prim = MEM32(sp + 4); cnt = MEM32(sp + 8); src = MEM32(sp + 12);
    dev = MEM32(0x362518u);
    g_ecx = dev;                                  /* thiscall, arg [dev+0x1C] */
    PUSH32(g_esp, MEM32(dev + 0x1Cu));
    PUSH32(g_esp, 0x00357B2Du);
    sub_0035D780();
    ST32(dev + 8u, MEM32(dev + 8u) | 0x800u);
    p = d3d_reserve(0x209u, 0x00357B43u);
    ST32(p, 0x000417FCu);                         /* SET_BEGIN_END = prim */
    ST32(p + 4u, prim);
    p += 8u;
    a = ((0u - p) >> 2) & 7u;                     /* dwords to a 32-byte line */
    if (cnt >= 2u * a + 0x3Eu) {
        if (a != 0u) {                            /* align: header + a-1 words */
            a--;
            ST32(p, (a << 18) + 0x40001800u);     /* ARRAY_ELEMENT16, no incr. */
            d3d_copy32(p + 4u, src, a);
            src += 4u * a;
            p += 4u * a + 4u;
            cnt -= 2u * a;
        }
        rem = cnt % 0x3FEu;
        n = rem < 0x3Eu ? 0x1FFu : ((((rem >> 1) + 1u) & ~0xFu) - 1u);
        for (;;) {                                /* runs of n = 16k-1 words */
            ST32(p, (n << 18) + 0x40001800u);
            d3d_copy32(p + 4u, src, n);
            src += 4u * n;
            cnt -= 2u * n;
            ST32(dev, p + 4u * n + 4u);
            p = d3d_reserve(0x204u, 0x00357CCEu);
            if (cnt < 0x3FEu)
                break;
            n = 0x1FFu;
        }
    }
    n = cnt >> 1;                                 /* the rest, two per word */
    ST32(p, (n << 18) + 0x40001800u);
    d3d_copy32(p + 4u, src, n);
    src += 4u * n;
    p += 4u * n + 4u;
    if (cnt & 1u) {                               /* odd index: ARRAY_ELEMENT32 */
        ST32(p, 0x00041808u);
        ST32(p + 4u, MEM16(src));
        p += 8u;
    }
    ST32(p, 0x000417FCu);                         /* SET_BEGIN_END = END */
    ST32(p + 4u, 0u);
    p += 8u;
    flags = MEM32(dev + 8u);
    ST32(dev, p);
    ST32(dev + 8u, flags & 0xFFFFE7FFu);
    g_eax = flags;
    g_ecx = dev;
    g_edx = flags & 0xFFFFE7FFu;
    if (flags & 0x1000u) {
        PUSH32(g_esp, 1u);
        PUSH32(g_esp, 0x00357D61u);
        sub_00357000();
    }
    g_esp = sp + 16u;
}

void sub_00355E90(void)
{
    uint32_t sp = g_esp, reg = g_ecx, src = g_edx, n, put;
    if (!native_d3d()) { sub_00355E90_gen(); return; }
    n = MEM32(sp + 4);
    put = MEM32(0x362520u);
    if (put >= MEM32(0x362524u))
        put = d3d_full(0x00355F57u);
    ST32(put, 0x00041EA4u);                       /* SET_TRANSFORM_CONSTANT_LOAD */
    ST32(put + 4u, reg);
    put += 8u;
    g_ecx = 0u;
    while (n >= 0x10u) {                          /* 16 constants per method */
        ST32(put, 0x00400B80u);
        d3d_copy32(put + 4u, src, 16u);
        put += 0x44u;
        n -= 0x10u;
        if (n == 0u)
            goto done;
        src += 0x40u;
        if (n < 0x10u)
            break;
        if (put >= MEM32(0x362524u)) {
            ST32(0x362520u, put);
            put = d3d_full(0x00355F4Bu);
        }
    }
    n = (n << 18) | 0xB80u;                       /* the rest */
    ST32(put, n);
    d3d_copy32(put + 4u, src, n >> 18);
    put += 4u + 4u * (n >> 18);
done:
    ST32(0x362520u, put);
    g_eax = n;
    g_ecx = 0u;
    g_esp = sp + 8u;
}

void sub_00356790(void)
{
    uint32_t sp = g_esp, dev, psd, reg, data, cnt, put, color, m;
    float hi[4], lo[4], sc[4];
    int k;
    if (!native_d3d()) { sub_00356790_gen(); return; }
    reg = MEM32(sp + 4); data = MEM32(sp + 8); cnt = MEM32(sp + 12);
    dev = MEM32(0x362518u);
    psd = MEM32(MEM32(dev + 0x784u) + 8u);        /* the pixel shader's def */
    if (cnt != 0u) {
        for (k = 0; k < 4; k++) {
            hi[k] = cam_f(0x449C60u + 4u * k);    /* 1.0 */
            lo[k] = cam_f(0x4832B0u + 4u * k);    /* 0.0 */
            sc[k] = cam_f(0x449C70u + 4u * k);    /* 255.0 */
        }
        do {
            int32_t c[4];
            for (k = 0; k < 4; k++) {
                float x = cam_f(data + 4u * k);
                x = (x < hi[k]) ? x : hi[k];      /* minps, as XMM_MIN */
                x = (x > lo[k]) ? x : lo[k];      /* maxps, as XMM_MAX */
                x = x * sc[k];
                c[k] = (int32_t)x;                /* cvtss2si as lifted: truncates */
            }
            color = ((uint32_t)c[0] << 16) | ((uint32_t)c[1] << 8) | (uint32_t)c[2]
                  | ((uint32_t)c[3] << 24);
            ST32(dev + reg * 4u + 0x8E4u, color);
            put = MEM32(dev);
            if (put >= MEM32(dev + 4u))
                put = d3d_full(0x0035682Fu);
            m = MEM32(0x449C80u + reg * 4u) ^ MEM32(psd + 0xE4u);
            for (k = 0; k < 8; k++)               /* combiner factor 0, stages 0-7 */
                if (((m >> (4 * k)) & 0xFu) == 0u) {
                    ST32(0x3622A8u + 4u * k, color);
                    ST32(put, 0x00040A60u + 4u * k);
                    ST32(put + 4u, color);
                    put += 8u;
                }
            m = MEM32(0x449C80u + reg * 4u) ^ MEM32(psd + 0xE8u);
            for (k = 0; k < 8; k++)               /* combiner factor 1 */
                if (((m >> (4 * k)) & 0xFu) == 0u) {
                    ST32(0x3622C8u + 4u * k, color);
                    ST32(put, 0x00040A80u + 4u * k);
                    ST32(put + 4u, color);
                    put += 8u;
                }
            m = MEM32(0x449C80u + reg * 4u) ^ MEM32(psd + 0xECu);
            for (k = 0; k < 2; k++)               /* final combiner factors */
                if (((m >> (4 * k)) & 0xFu) == 0u) {
                    ST32(0x36232Cu + 4u * k, color);
                    ST32(put, 0x00041E20u + 4u * k);
                    ST32(put + 4u, color);
                    put += 8u;
                }
            if (reg == 0u) {                      /* c0 also as raw floats */
                ST32(put, 0x000C181Cu);
                ST32(put + 4u, MEM32(data));
                ST32(put + 8u, MEM32(data + 4u));
                ST32(put + 12u, MEM32(data + 8u));
                put += 0x10u;
            }
            ST32(dev, put);
            data += 16u;
            reg++;
        } while (--cnt != 0u);
        g_ecx = data;
    } else
        g_ecx = psd;
    g_eax = 0u;
    g_edx = dev;
    g_esp = sp + 16u;
}

/*
 * XPP gamepad report copy: sub_003A2749 and sub_003A279B (XPP section,
 * thiscall, ecx = the pad's device extension, no stack arguments; the first
 * returns with ret or tail-jumps to 0x00213CD1, the second always
 * tail-jumps there). Both copy the finished interrupt-IN transfer's actual
 * length ([ecx+0x66], what the host controller driver computed from the
 * descriptor, sub_003A54FD) minus the 2-byte header from the 32-byte report
 * buffer at +0x34 into the pad state at +0x14 (room for 0x1E bytes) with
 * rep movsd: a length of at most 0x20 is all that fits.
 *
 * One Switch run froze 7 s at DPC level and then crashed on 0xFD000001: the
 * length came back as ~0xFFFFF126 (X19, X20 = the count still running), so
 * the copy walked the guest's whole address space -- holding the IRQL
 * (OHCI polling and the APU ISR stalled behind it) until it reached the
 * NV2A aperture. The cause was a half-written TD read by the emulated
 * controller (toolkit src/usb/ohci.c, now read twice); this guard makes any
 * impossible length a dropped report (length 0 / 2: nothing copied) instead
 * of a runaway copy.
 */
extern void sub_003A2749_gen(void);
extern void sub_003A279B_gen(void);

static void xpp_report_len_guard(const char *who, int floor2)
{
    uint32_t obj = g_ecx, n = MEM32(obj + 0x66);
    if (n > 0x20u || (floor2 && n < 2u)) {
        static unsigned said;
        if (said++ < 8)
            fprintf(stderr, "[XPP] %s: pad report length %08X impossible (buffer 32): dropped\n", who, n);
        ST32(obj + 0x66, floor2 ? 2u : 0u);
    }
}

void sub_003A2749(void)
{
    xpp_report_len_guard("sub_003A2749", 0);   /* < 2 is the original's own skip */
    sub_003A2749_gen();
}

void sub_003A279B(void)
{
    xpp_report_len_guard("sub_003A279B", 1);   /* no check of its own: < 2 underflows too */
    sub_003A279B_gen();
}

/*
 * The main menu's online entry, greyed out (STREETV3NX_ONLINE_MENU=1: as on
 * the disc). sub_00103D40 is the frontend's gameMode?action=isOnlineAvailable
 * (called from the gameMode command dispatcher, 0x00157D35; cdecl-like, one
 * stack argument = the reply object, ret 4). The disc's answer is a constant
 * 1: push 1; push "onlineAvailable" (0x3C95AC); ecx = the reply;
 * call sub_0020FFD0 (thiscall: name, value -- stored as "%d"; ret 8).
 * f_MAIN_i_Central's script reads onlineAvailable and, when it is 0, dims
 * r_2 (the XBOX LIVE / now "Online" item, switch_text.c) with _alpha and
 * builds its cursor tab array without it -- the game's own unavailable
 * layout: the other items keep their places and indices. No network exists
 * here, so the entry only led to connection errors. This answers 0 the same
 * way.
 */
extern void sub_00103D40_gen(void);
extern void sub_0020FFD0(void);

void sub_00103D40(void)
{
    static int keep = -1;
    uint32_t sp = g_esp;
    if (keep < 0) {
        const char *e = getenv("STREETV3NX_ONLINE_MENU");
        keep = e && e[0] == '1';
        fprintf(stderr, "[ONLINE] main menu online entry: %s (STREETV3NX_ONLINE_MENU)\n",
                keep ? "as on the disc" : "greyed out");
    }
    if (keep) { sub_00103D40_gen(); return; }
    g_ecx = MEM32(sp + 4);
    PUSH32(g_esp, 0u);                      /* value */
    PUSH32(g_esp, 0x003C95ACu);             /* "onlineAvailable" */
    PUSH32(g_esp, 0x00103D50u);             /* return address */
    sub_0020FFD0();
    g_esp = sp + 8u;                        /* ret 4 */
}
