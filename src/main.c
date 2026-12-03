/**
 * NBA Street V3 (STREETV3NX) - recompiled game entry point.
 *
 * Hosts the lifted game code (generated/, from scripts/regen.sh):
 *
 *   1. load the original XBE (game/default.xbe, your own rip)
 *   2. map the Xbox memory layout and the XBE's sections at their VAs
 *   3. bring up the emulated APU, the kernel replacement and the thunk table
 *   4. point file I/O at the game folder, the emulated hard disk at the
 *      system folder
 *   5. call the game's entry point
 *
 * Derived from SSX3-recomp's src/main.c (the SSX3NX port), with the SSX 3
 * game hooks (journal, PS2 controls, intro-movie poke, lens flare, autonav,
 * thread dumps) left out. What stays is title-independent, apart from the
 * XBE constants below.
 *
 * Copied from NBASV2NX's src/main.c (NBA Street Vol. 2), which took it from
 * SSX3NX. Comments that tell a boot's story ("nineteenth boot", ...) are
 * Vol. 2's history, kept because the reason still holds for this engine.
 *
 * XBE (tools.xbe_parser game/default.xbe):
 *   Title:        NBA STREET V3
 *   Title ID:     0x45410058 (EA #0x0058), NTSC ("North America"), version 1
 *   XDK:          5849 (XAPILIB, XGRAPHC, XBOXKRNL, LIBCPMT, LIBCMT, D3D8,
 *                 DSOUND, XONLINES, XVOICE)
 *   Built:        2005-01-08 (debug path
 *                 C:\SV3_XBOX_NTSC\build\xbox-release-dvd\street\streetz.exe)
 *   Base addr:    0x00010000, image 0x004937A0
 *   Entry point:  0x00212419
 *   Sections:     16 (.text XGRPH D3D DSOUND XNET XONLINE XPP .rdata .data
 *                 .rodata DOLBY XON_RD .data1 $$XTIMAGE $$XSIMAGE .XTLID)
 *   Kernel imports: 149
 */

#ifndef _WIN32
#define _GNU_SOURCE
#endif
#include "log.h"
#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#include <xinput.h>
#else
#include "platform/win32_compat.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

#include <xbox/xboxrecomp.h>

#ifdef STREETV3_VULKAN
#include "vkr_backend.h"
#endif

/* ── Guest register state (defined in xbox_memory_layout.c) ──────────────
 * RECOMP_TLS is not optional: the runtime defines these thread-local, and a
 * plain extern of a __declspec(thread) variable names the image's TLS
 * template, not the calling thread's copy. With XBOX_GUEST_REGS (Switch) the
 * registers are CPU registers instead (xbox_guest_regs.h). */
#ifndef XBOX_GUEST_REGS_IN_CPU
extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp;
extern RECOMP_TLS uint32_t g_ebx, g_esi, g_edi;
#endif
extern ptrdiff_t g_xbox_mem_offset;

/* ── XBE constants ─────────────────────────────────────────────────────── */

#define SV3_ENTRY_POINT  0x00212419u   /* XBE entry point VA */
#define SV3_GAME_DIR     "game"
#define SV3_TITLE        "NBA Street V3"

/* D3D's device pointer (D3D__pDevice). BlockOnTime (sub_003570C0; Vol. 2's
 * sub_00205820 matched 16 instructions by tools/xdk_match.py, checked in the
 * disassembly) loads it from [0x00362518] and spins until the GPU's completed
 * time, *[device+0x30], catches up with the submitted one at device+0x2C:
 * the same offsets at XDK 5849 as at 5233 and 5558. */
#define SV3_D3D_DEVICE   0x00362518u
#define SV3_D3D_SUBMIT   0x2C
#define SV3_D3D_DONE     0x30

static BOOL load_xbe(const char *path, void **out_data, size_t *out_size);
extern void xbe_entry_point(void);   /* generated */

static void session_end(void)
{
    log_drain();
}

typedef struct MCPXAPUState MCPXAPUState;
extern MCPXAPUState *mcpx_apu_init_standalone(uint8_t *ram_ptr);
extern MCPXAPUState *g_apu_state;

#define GUEST_RAM(a) (((a) >= 0x10000 && (a) < 0x04000000) || ((a) >= 0x80000000u && (a) < 0x84000000u))

/* The stack's return addresses: words inside the code sections, innermost
 * first. A scan, not a frame walk (FPO frames have no ebp chain). */
void print_guest_stack(void)
{
    if (g_xbox_mem_offset && g_esp && GUEST_RAM(g_esp)) {
        const uint32_t *sp = (const uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp);
        int shown = 0, i;
        fprintf(stderr, "  guest stack (return addresses, innermost first):\n");
        for (i = 0; i < 256 && shown < 24; i++) {
            uint32_t v = sp[i];
            if (v > g_xbox_code_lo && v < g_xbox_code_hi) {
                fprintf(stderr, "    [esp+%-4d] 0x%08X\n", i * 4, v);
                shown++;
            }
        }
        if (!shown) {
            extern volatile uint32_t g_icall_trace[16];
            extern volatile uint32_t g_icall_trace_idx;
            uint32_t k;
            fprintf(stderr, "    (no return addresses in range)\n  recent ICALL targets:");
            for (k = 0; k < 16; k++)
                fprintf(stderr, " %08X", g_icall_trace[(g_icall_trace_idx + k) & 15]);
            fprintf(stderr, "\n");
        }
    }
}

/* For reports from files that cannot see the thread-local registers
 * (recomp_manual.c). */
void print_guest_regs_and_stack(void)
{
    fprintf(stderr, "  eax=0x%08X ecx=0x%08X edx=0x%08X ebx=0x%08X esi=0x%08X edi=0x%08X esp=0x%08X\n",
            g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_esp);
    print_guest_stack();
}

static void report_crash_regs(uint32_t fault_va)
{
    fprintf(stderr, "  Xbox regs: eax=0x%08X ecx=0x%08X edx=0x%08X esp=0x%08X\n", g_eax, g_ecx, g_edx, g_esp);
    fprintf(stderr, "  Xbox regs: ebx=0x%08X esi=0x%08X edi=0x%08X\n", g_ebx, g_esi, g_edi);
    fprintf(stderr, "  Xbox VA of fault: 0x%08X\n", fault_va);
    print_guest_stack();
}

#ifdef _WIN32
/* ── Windows: device registers fault into a vectored handler ─────────── */
extern bool apu_hook_handle_mmio(PCONTEXT ctx, uintptr_t fault_addr, uint32_t fault_xbox_va, int is_write);
#define APU_TRAP_BASE 0xFE800000u
#define APU_TRAP_END  0xFE880000u

static LONG CALLBACK veh_handler(PEXCEPTION_POINTERS ep)
{
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        uintptr_t fault_addr = ep->ExceptionRecord->ExceptionInformation[1];
        uint32_t xbox_va = (uint32_t)(fault_addr - (uintptr_t)g_xbox_mem_offset);
        extern int xbox_OhciOwnsAddress(uint32_t xbox_va);
        extern int xbox_OhciHandleMmio(void *ctx, uint32_t xbox_va);

        if (fault_addr >= 0xFD000000 && fault_addr < 0xFE000000)
            return EXCEPTION_CONTINUE_SEARCH;
        if (xbox_OhciOwnsAddress(xbox_va) && xbox_OhciHandleMmio(ep->ContextRecord, xbox_va))
            return EXCEPTION_CONTINUE_EXECUTION;
        if (xbox_va >= APU_TRAP_BASE && xbox_va < APU_TRAP_END
                && apu_hook_handle_mmio(ep->ContextRecord, fault_addr, xbox_va,
                                        ep->ExceptionRecord->ExceptionInformation[0] ? 1 : 0))
            return EXCEPTION_CONTINUE_EXECUTION;

        fprintf(stderr, "[CRASH] Access violation at RIP=0x%llX, fault addr=0x%llX (%s)\n",
                (unsigned long long)ep->ContextRecord->Rip, (unsigned long long)fault_addr,
                ep->ExceptionRecord->ExceptionInformation[0] ? "write" : "read");
        {
            char buf[sizeof(SYMBOL_INFO) + 256];
            SYMBOL_INFO *sym = (SYMBOL_INFO *)buf;
            DWORD64 disp = 0;
            memset(buf, 0, sizeof buf);
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymFromAddr(GetCurrentProcess(), ep->ContextRecord->Rip, &disp, sym))
                fprintf(stderr, "  in %s+0x%llX\n", sym->Name, (unsigned long long)disp);
        }
        report_crash_regs(xbox_va);
        fflush(stderr);
        session_end();
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void install_crash_handler(void)
{
    SymSetOptions(SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME);
    SymInitialize(GetCurrentProcess(), NULL, TRUE);
    AddVectoredExceptionHandler(1, veh_handler);
}
static void ac97_arm(void) {}

#elif defined(__EMSCRIPTEN__) || defined(__SWITCH__)
/* ── Switch (and web): the page map, XBOX_PAGEMAP -- no faults ─────────
 * Every guest 8/16/32-bit access to the MCPX span (0xFE800000-0xFEFFFFFF)
 * arrives here from the checked accessors in recomp_types.h; what no device
 * owns is plain memory, as natively. */
#include <unistd.h>

extern uint64_t mcpx_apu_mmio_read(MCPXAPUState *d, uint64_t addr, unsigned int size);
extern void mcpx_apu_mmio_write(MCPXAPUState *d, uint64_t addr, uint64_t val, unsigned int size);
extern int xbox_OhciMmioAccess(uint32_t xbox_va, int is_write, uint64_t *val, int size);
extern int xbox_OhciOwnsAddress(uint32_t xbox_va);
extern void *xbox_GuestToHost(uint32_t va);

#define APU_MMIO_BASE 0xFE800000u
#define APU_MMIO_END  0xFE830000u   /* the toolkit's APU_TRAP_BYTES */
#define AC97_BASE     0xFEC00000u

uint32_t xbox_mmio_read(uint32_t va, int size)
{
    uint8_t *p;
    uint64_t v = 0;
    if (g_apu_state && va >= APU_MMIO_BASE && va < APU_MMIO_END)
        return (uint32_t)mcpx_apu_mmio_read(g_apu_state, va - APU_MMIO_BASE, (unsigned)size);
    if (xbox_OhciOwnsAddress(va)) {
        xbox_OhciMmioAccess(va, 0, &v, size);
        return (uint32_t)v;
    }
    p = (uint8_t *)xbox_GuestToHost(va);
    return size == 1 ? *(volatile uint8_t *)p : size == 2 ? *(volatile uint16_t *)p : *(volatile uint32_t *)p;
}

void xbox_mmio_write(uint32_t va, uint32_t val, int size)
{
    uint8_t *p;
    uint64_t v = val;
    if (g_apu_state && va >= APU_MMIO_BASE && va < APU_MMIO_END) {
        mcpx_apu_mmio_write(g_apu_state, va - APU_MMIO_BASE, val, (unsigned)size);
        return;
    }
    if (xbox_OhciOwnsAddress(va)) {
        xbox_OhciMmioAccess(va, 1, &v, size);
        return;
    }
    p = (uint8_t *)xbox_GuestToHost(va);
    if (size == 1)      *(volatile uint8_t *)p = (uint8_t)val;
    else if (size == 2) *(volatile uint16_t *)p = (uint16_t)val;
    else                *(volatile uint32_t *)p = val;
    /* AC'97 bus-master reset (RR, bit 1 of each channel's control byte): the
     * XDK sets it and waits for the controller to clear it. */
    if (va >= AC97_BASE && va < AC97_BASE + 0x1000u) {
        uint32_t off;
        for (off = 0x10B; off < 0x180; off += 0x10) {
            volatile uint8_t *r = (volatile uint8_t *)xbox_GuestToHost(AC97_BASE + off);
            if (*r & 0x02)
                *r = (uint8_t)(*r & ~0x02);
        }
    }
}

static void ac97_arm(void) {}
static void install_crash_handler(void) {}

#else
/* ── Linux / macOS: trapped device pages, SIGSEGV + instruction stepping ── */
#include <signal.h>
#include <execinfo.h>
#include <unistd.h>
#include <sys/mman.h>
#include "mmio_posix.h"

extern uint64_t mcpx_apu_mmio_read(MCPXAPUState *d, uint64_t addr, unsigned int size);
extern void mcpx_apu_mmio_write(MCPXAPUState *d, uint64_t addr, uint64_t val, unsigned int size);
extern int xbox_OhciMmioAccess(uint32_t xbox_va, int is_write, uint64_t *val, int size);
extern int xbox_OhciOwnsAddress(uint32_t xbox_va);

#define APU_MMIO_BASE 0xFE800000u
#define APU_MMIO_END  0xFE880000u
#define AC97_BASE     0xFEC00000u

static uint32_t mmio_va(uintptr_t host) { return (uint32_t)(host - (uintptr_t)g_xbox_mem_offset); }

static uint64_t mmio_read(uintptr_t host, int size)
{
    uint32_t va = mmio_va(host);
    uint64_t v = 0;
    if (va >= APU_MMIO_BASE && va < APU_MMIO_END)
        return mcpx_apu_mmio_read(g_apu_state, va - APU_MMIO_BASE, size);
    xbox_OhciMmioAccess(va, 0, &v, size);
    return v;
}

static void mmio_write(uintptr_t host, uint64_t val, int size)
{
    uint32_t va = mmio_va(host);
    if (va >= APU_MMIO_BASE && va < APU_MMIO_END)
        mcpx_apu_mmio_write(g_apu_state, va - APU_MMIO_BASE, val, size);
    else
        xbox_OhciMmioAccess(va, 1, &val, size);
}

static int mmio_owned(uint32_t va)
{
    return (g_apu_state && va >= APU_MMIO_BASE && va < APU_MMIO_END) || xbox_OhciOwnsAddress(va);
}

static size_t ac97_len;

static void ac97_arm(void)
{
    long pg = sysconf(_SC_PAGESIZE);
    void *p = (void *)((uintptr_t)g_xbox_mem_offset + AC97_BASE);
    ac97_len = pg > 0x1000 ? (size_t)pg : 0x1000;
    if (mprotect(p, ac97_len, PROT_READ) != 0) {
        fprintf(stderr, "  AC97: mprotect failed; a channel reset will spin\n");
        ac97_len = 0;
    }
}

static void ac97_wr(uintptr_t addr, uint64_t val, int size) { memcpy((void *)addr, &val, (size_t)size); }

static int ac97_write(void *uc, uintptr_t fault, uint32_t *insn)
{
    void *page = (void *)((uintptr_t)g_xbox_mem_offset + AC97_BASE);
    uint32_t off;
    int ok;
    mprotect(page, ac97_len, PROT_READ | PROT_WRITE);
    ok = mmio_posix_step(uc, fault, NULL, ac97_wr, insn);
    for (off = 0x10B; off < 0x180; off += 0x10) {
        volatile uint8_t *r = (volatile uint8_t *)((char *)page + off);
        if (*r & 0x02)
            *r = (uint8_t)(*r & ~0x02);
    }
    mprotect(page, ac97_len, PROT_READ);
    return ok;
}

static void segv_handler(int sig, siginfo_t *si, void *uc)
{
    void *bt[32];
    uintptr_t fault = (uintptr_t)si->si_addr;
    uint32_t insn = 0;
    int n;
    if (sig == SIGSEGV && ac97_len && g_xbox_mem_offset && mmio_va(fault) >= AC97_BASE
            && mmio_va(fault) < AC97_BASE + ac97_len && ac97_write(uc, fault, &insn))
        return;
    if (sig == SIGSEGV && g_xbox_mem_offset && mmio_owned(mmio_va(fault))
            && mmio_posix_step(uc, fault, mmio_read, mmio_write, &insn))
        return;
    fprintf(stderr, "[CRASH] signal %d, fault addr=%p, insn %08X\n", sig, (void *)fault, insn);
    report_crash_regs((uint32_t)(fault - (uintptr_t)g_xbox_mem_offset));
    n = backtrace(bt, 32);
    backtrace_symbols_fd(bt, n, 2);
    session_end();
    _exit(139);
}

static void install_crash_handler(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = segv_handler;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
}
#endif

/* ── The game folder ───────────────────────────────────────────────────
 * RECOMP_GAME_DIR, else "game" in the working directory, else "game" next to
 * the program or one level up. On the Switch nx_host_init() has already set
 * RECOMP_GAME_DIR to <nro folder>/game unless env.txt names another. */
static char s_game_dir[512], s_game_xbe[560];

#if !defined(_WIN32)
#include <sys/stat.h>   /* mkdir */
#include <strings.h>    /* strcasecmp */
/* Nintendo-style A = confirm / B = back in the menus only
 * (STREETV3NX_MENU_AB, default 1; 0 = Xbox positions everywhere).
 *
 * The game binds its pad from scripts: cscripts/userfe.cfg for the frontend
 * (+ABUTTON -> A_BUTTON_PRESS ADVANCE_PRESS, +BBUTTON -> CANCEL_PRESS) and
 * usrgame1-3.cfg for matches (the three controller configurations). The pad
 * is laid out by position, so Switch B (bottom) is the Xbox A and Switch A
 * (right) the Xbox B: on the court Switch A shoots and Switch B passes, as
 * on the Xbox, but in the menus Switch B confirmed. A copy of userfe.cfg with
 * the ABUTTON and BBUTTON bindings exchanged is written to
 * <RECOMP_SYSTEM_DIR>/override/userfe.cfg at start, and the game's open of
 * cscripts/userfe.cfg is redirected to it (g_xbox_path_redirect): the menus
 * take Switch A as confirm and Switch B as back, the match scripts are
 * untouched. The rip itself is never changed. Off with
 * STREETV3NX_PS2_CONTROLS=1, which already exchanges the buttons everywhere. */
extern void (*g_xbox_path_redirect)(const char *xbox_path, char *host_path_buf, DWORD buf_size);
static char s_fe_override[640], s_icons_override[640], s_text_override[640];

/* Serves the port's patched copies in place of the disc's files: the menu
 * A/B bindings (above), the Switch button prompt atlas (button_icons.c) and
 * the English frontend text with "Nintendo Switch" for "Xbox"
 * (switch_text.c: fe/locale.viv, the memory-card messages). */
static void streetv3_path_redirect(const char *xbox_path, char *host, DWORD n)
{
    static const struct { const char *tail; const char *with; } k[] = {
        { "/cscripts/userfe.cfg", s_fe_override },
        { "/fe/xacommon.bin",     s_icons_override },
        { "/fe/locale.viv",       s_text_override },
    };
    /* Compared by the last two path parts, case-blind and with either
     * separator: the menus kept the Xbox A/B (physical B confirmed) though
     * the swapped copy was written -- the open never matched the old exact
     * "/cscripts/userfe.cfg" tail (a relative or double-separated path). */
    char norm[640];
    size_t l, i;
    static unsigned said;
    (void)xbox_path;
    snprintf(norm, sizeof norm, "/%s", host);
    for (l = 0; norm[l]; l++)
        if (norm[l] == '\\') norm[l] = '/';
    /* collapse "//" so a doubled separator still matches */
    {
        char *r = norm, *w = norm;
        for (; *r; r++)
            if (!(*r == '/' && w > norm && w[-1] == '/'))
                *w++ = *r;
        *w = 0;
    }
    l = strlen(norm);
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        size_t t = strlen(k[i].tail);
        if (k[i].with[0] && l >= t && !strcasecmp(norm + l - t, k[i].tail)
            && strlen(k[i].with) < n && strcasecmp(host, k[i].with)) {
            if (said++ < 8)
                fprintf(stderr, "[MENU-AB] the game opened %s: served %s\n", host, k[i].with);
            strcpy(host, k[i].with);
            return;
        }
    }
}

#if defined(STREETV3NX_HAVE_ICONS)
extern void streetv3_ButtonIconsInit(const char *game_dir, const char *dir, char *out, size_t n);

static void streetv3_icons_init(const char *game_dir)
{
    const char *sys = getenv("RECOMP_SYSTEM_DIR");
    streetv3_ButtonIconsInit(game_dir, sys && *sys ? sys : game_dir,
                           s_icons_override, sizeof s_icons_override);
    if (s_icons_override[0])
        g_xbox_path_redirect = streetv3_path_redirect;
}

#endif /* STREETV3NX_HAVE_ICONS */

#if !defined(_WIN32)
extern void streetv3_SwitchTextInit(const char *game_dir, const char *dir, char *out, size_t n);

static void streetv3_text_init(const char *game_dir)
{
    const char *sys = getenv("RECOMP_SYSTEM_DIR");
    char dir[600];
    snprintf(dir, sizeof dir, "%s", sys && *sys ? sys : game_dir);
    {   /* <dir>/override, as the other copies */
        char od[640];
        snprintf(od, sizeof od, "%s/override", dir);
        mkdir(od, 0755);
    }
    streetv3_SwitchTextInit(game_dir, dir, s_text_override, sizeof s_text_override);
    if (s_text_override[0])
        g_xbox_path_redirect = streetv3_path_redirect;
}

#endif


static void streetv3_menu_ab_init(const char *game_dir)
{
    const char *e = getenv("STREETV3NX_MENU_AB"), *ps2 = getenv("STREETV3NX_PS2_CONTROLS");
    const char *sys = getenv("RECOMP_SYSTEM_DIR");
    extern int streetv3_write_if_changed(const char *path, const void *buf, size_t len);
    char src[640], dir[600];
    static char outbuf[64 * 1024];
    size_t outlen = 0;
    FILE *in;
    int swapped = 0;
    if ((e && e[0] == '0') || (ps2 && ps2[0] == '1')) {
        fprintf(stderr, "[MENU-AB] off: menus keep the Xbox positions\n");
        return;
    }
    /* The A/B swap is now made on the pad while a menu is up
     * (streetv3_overrides.c XInputGetState): V3's frontend reads A / B
     * itself, and a swapped userfe.cfg was served for two builds and
     * changed nothing (STREETV3NX_fyxmEO / _xRCjLB logs). The game's own
     * userfe.cfg is used again, so no binding the frontend does honour is
     * swapped twice. STREETV3NX_MENU_AB_CFG=1: the swapped copy as well. */
    {
        const char *c = getenv("STREETV3NX_MENU_AB_CFG");
        if (!(c && c[0] == '1'))
            return;
    }
    snprintf(src, sizeof src, "%s/cscripts/userfe.cfg", game_dir);
    snprintf(dir, sizeof dir, "%s/override", sys && *sys ? sys : game_dir);
    in = fopen(src, "r");
    if (!in) {
        fprintf(stderr, "[MENU-AB] %s not found: menus keep the Xbox positions\n", src);
        return;
    }
    mkdir(dir, 0755);
    snprintf(s_fe_override, sizeof s_fe_override, "%s/userfe.cfg", dir);
    /* The action lists of "bindaction +ABUTTON" / "+BBUTTON" (and the -
     * pair) trade places; each function name stays on its own line.
     * userfe.cfg is "the internal game function list": swapping only the
     * names (the first version) left every line where it was, and in the
     * game Switch B still confirmed though this copy was served
     * (STREETV3NX_fyxmEO.log). Swapping what each line binds holds whether
     * the game keys a binding by its name or by its place in the file. */
    {
        static char lines[256][1024];
        int nl = 0, i, at[4] = { -1, -1, -1, -1 };   /* +A -A +B -B */
        size_t rhs[4] = { 0, 0, 0, 0 };
        while (nl < 256 && fgets(lines[nl], sizeof lines[0], in)) {
            char *p = lines[nl];
            while (*p == ' ' || *p == '\t') p++;
            if (!strncmp(p, "bindaction", 10) && (p[10] == ' ' || p[10] == '\t')) {
                char *q = p + 10;
                while (*q == ' ' || *q == '\t') q++;
                if ((q[0] == '+' || q[0] == '-') && (q[1] == 'A' || q[1] == 'B')
                    && !strncmp(q + 2, "BUTTON", 6) && (q[8] == ' ' || q[8] == '\t')) {
                    int k = (q[1] == 'B') * 2 + (q[0] == '-');
                    if (at[k] < 0) {
                        at[k] = nl;
                        rhs[k] = (size_t)(q + 8 - lines[nl]);
                        swapped++;
                    }
                }
            }
            nl++;
        }
        if (nl == 256 && !feof(in))
            swapped = -1000;
        for (i = 0; i < 2 && swapped == 4; i++) {
            char t[1024];
            char *la = lines[at[i]] + rhs[i], *lb = lines[at[i + 2]] + rhs[i + 2];
            snprintf(t, sizeof t, "%s", la);
            snprintf(la, sizeof lines[0] - rhs[i], "%s", lb);
            snprintf(lb, sizeof lines[0] - rhs[i + 2], "%s", t);
        }
        for (i = 0; i < nl && swapped >= 0; i++) {
            size_t l = strlen(lines[i]);
            if (outlen + l > sizeof outbuf) { swapped = -1000; break; }
            memcpy(outbuf + outlen, lines[i], l);
            outlen += l;
        }
    }
    fclose(in);
    if (swapped != 4) {
        fprintf(stderr, "[MENU-AB] userfe.cfg has %d A/B bindings, not 4: left as it is\n", swapped);
        s_fe_override[0] = 0;
        return;
    }
    /* Only when it changed, through a temporary file and a rename: a boot cut
     * short mid-write never leaves the game a truncated script (thirty-first
     * boot, first-boot freeze audit). */
    if (!streetv3_write_if_changed(s_fe_override, outbuf, outlen)) {
        fprintf(stderr, "[MENU-AB] cannot write %s: menus keep the Xbox positions\n", s_fe_override);
        s_fe_override[0] = 0;
        return;
    }
    g_xbox_path_redirect = streetv3_path_redirect;
    fprintf(stderr, "[MENU-AB] menus: Switch A = confirm, Switch B = back (%s)\n", s_fe_override);
}
#endif

static int find_game_dir(char *tried, size_t tried_size)
{
    char cand[4][512];
    int n = 0, i;
    const char *env = getenv("RECOMP_GAME_DIR");
    if (env && *env)
        snprintf(cand[n++], sizeof cand[0], "%s", env);
    snprintf(cand[n++], sizeof cand[0], "%s", SV3_GAME_DIR);
#ifdef _WIN32
    {
        char exe[512], *slash;
        DWORD len = GetModuleFileNameA(NULL, exe, sizeof exe);
        if (len && len < sizeof exe && (slash = strrchr(exe, '\\')) != NULL) {
            *slash = 0;
            snprintf(cand[n++], sizeof cand[0], "%s\\%s", exe, SV3_GAME_DIR);
            if ((slash = strrchr(exe, '\\')) != NULL) {
                *slash = 0;
                snprintf(cand[n++], sizeof cand[0], "%s\\%s", exe, SV3_GAME_DIR);
            }
        }
    }
#endif
    tried[0] = 0;
    for (i = 0; i < n; i++) {
        FILE *f;
        snprintf(s_game_xbe, sizeof s_game_xbe, "%s/default.xbe", cand[i]);
        if ((f = fopen(s_game_xbe, "rb")) != NULL) {
            fclose(f);
            snprintf(s_game_dir, sizeof s_game_dir, "%s", cand[i]);
            return 1;
        }
        snprintf(tried + strlen(tried), tried_size - strlen(tried), "  %s\n", cand[i]);
    }
    return 0;
}

/* ── WinMain ───────────────────────────────────────────────────────────── */

#ifndef _WIN32
#define WINAPI
typedef void *HINSTANCE;
#define _putenv_s(n, v) setenv((n), (v), 1)
int recomp_dispatch_init(void);
#endif

static void default_env(const char *name, const char *value)
{
    if (!getenv(name))
        _putenv_s(name, value);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
    void *xbe_data = NULL;
    size_t xbe_size = 0;
    (void)hInstance;
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    /* Runtime options every XDK title on this toolkit needs (SSX3NX's set,
     * none of them SSX 3 specific). Only when not already set, so env.txt /
     * the environment can still override them.
     *   RECOMP_TITLE_KEVENTS  XAPI's timer thread and D3D build KEVENTs by
     *                         hand; without host events behind them every
     *                         wait fails at once.
     *   RECOMP_VBLANK         D3D waits on its vblank event between
     *                         AvSetDisplayMode steps and for flips.
     *   RECOMP_AC97_READY     DirectSoundCreate probes the AC'97 codec and
     *                         fails when it is not ready.
     *   RECOMP_FB_WINDOW / RECOMP_PB_EXEC
     *                         show the guest framebuffer, execute the
     *                         pushbuffer into it: the only path from the
     *                         game's own D3D to the screen.
     *   RECOMP_D3D_PRESENT    (Windows) present through a D3D11 swap chain.
     *   RECOMP_USB            emulated OHCI host + gamepad: XAPI enumerates
     *                         it and polls reports from the host pads.
     *   RECOMP_GUEST_LOCK     one guest thread runs guest code at a time, as
     *                         on the Xbox's single CPU.
     *   RECOMP_NV2A_ACK_THREAD the GPU executor runs asynchronously. */
    default_env("RECOMP_TITLE_KEVENTS", "1");
    default_env("RECOMP_VBLANK", "1");
    default_env("RECOMP_AC97_READY", "1");
    default_env("RECOMP_FB_WINDOW", "1");
    default_env("RECOMP_PB_EXEC", "1");
    default_env("RECOMP_D3D_PRESENT", "1");
    default_env("RECOMP_USB", "1");
    default_env("RECOMP_GUEST_LOCK", "1");
    /* Priority-aware guest CPU hand-off: a thread the game raised with
     * SetThreadPriority (XAPI 0x001CB1FA -> KeSetBasePriorityThread) and the
     * interrupt path take the guest CPU before lower-priority waiters, as a
     * ready higher-priority thread preempts on the Xbox (thirty-second boot:
     * the audio thread waited behind the main thread). The bridge now gives
     * the priority to the thread whose handle was passed, not the caller.
     * RECOMP_PRIO_LOCK=0 for first-come hand-off; RECOMP_PRIO_TRACE=1 logs. */
    default_env("RECOMP_PRIO_LOCK", "1");
    default_env("RECOMP_NV2A_ACK_THREAD", "1");
    /* Freed contiguous memory is reused (100 ms after the free; the first
     * 64 KB, the USB stack's, never). Without it the 64 MB arena -- a bump
     * allocator -- ran out during Team Select (nineteenth boot): every
     * MmAllocateContiguousMemory returned NULL, the game wrote through it,
     * and the pad state read back as garbage (buttons 0555 / 8F9B) that
     * confirmed each menu by itself. Contiguous arena only: the general heap
     * keeps its placement (RECOMP_HEAP_RECLAIM, which moves both, cost SSX 3
     * its controls). RECOMP_CONTIG_RECLAIM=0 for the old bump allocator. */
    default_env("RECOMP_CONTIG_RECLAIM", "1");
    /* This is the NTSC (North America, game region 1) build. Vol. 2's PAL
     * build sent the console to the dashboard unless XGetVideoStandard said
     * PAL-I; V3's XGetVideoStandard is sub_0021257F (17 instructions match
     * Vol. 2's sub_001C9459) and the game init that checks it is not found
     * yet, so the kernel reports what the disc expects: an NTSC-M console,
     * 60 Hz, 480-line modes. No 50 Hz pacing (Vol. 2's PAL frame-count
     * problems do not apply: the game's own rate is 60). */
    default_env("RECOMP_AV_REGION", "ntsc");
    default_env("RECOMP_VBLANK_HZ", "60");
    /* The bring-up diagnostics ([PAD], [APU-BINS], the apu_vNNN_K.wav dumps,
     * [USB] stats, [APU-VOICE], [XINPUT]) are off since a whole pick-up match
     * plays (twenty-first boot): the .wav dumps were written to the SD card
     * from the APU thread itself (192 KB each, a hitch in the sound every
     * time), and [APU-VOICE] decoded statistics for every voice the game
     * started. env.txt turns any of them back on (RECOMP_PAD_LOG=1,
     * RECOMP_APU_BINS=1, RECOMP_APU_DUMP=8, RECOMP_USB_STATS=1,
     * RECOMP_APU_VOICE_LOG=1, RECOMP_XINPUT_LOG=1). */
    default_env("RECOMP_APU_VOICE_LOG", "0");
#if defined(__SWITCH__)
    /* No RECOMP_RES default: unset, the renderer picks the handheld / docked
     * profile (vkr.c vkr_profile_res: RECOMP_HANDHELD_RES, default 480;
     * RECOMP_DOCKED_RES, default 720 -- the 1280x720 swapchain, VI scales it
     * to 1080p). A RECOMP_RES in env.txt overrides both. */
#else
    default_env("RECOMP_RES", "1080");
#endif
    /* RECOMP_WIDESCREEN -> RECOMP_ASPECT (width / height), read by the camera
     * wrapper (streetv3_overrides.c sub_002239F0), the renderer (vkr.c: a target
     * that wide) and the presenter: "1" (default) = 16:9, "W:H" = that,
     * "0" = the original 4:3, pillarboxed. */
    {
        const char *ws = getenv("RECOMP_WIDESCREEN");
        double a = 0;
        if (!ws || !*ws)
            ws = "1";
        if (strchr(ws, ':')) {
            double w = atof(ws), h = atof(strchr(ws, ':') + 1);
            a = h > 0 ? w / h : 0;
        } else if (*ws != '0') {
            a = 16.0 / 9.0;
        }
        if (a > 4.0 / 3.0 + 0.01 && a < 8.0) {
            char buf[32];
            snprintf(buf, sizeof buf, "%.4f", a);
            _putenv_s("RECOMP_ASPECT", buf);
            fprintf(stderr, "[BOOT] widescreen: aspect %.4f (%s)\n", a, ws);
        } else {
            _putenv_s("RECOMP_ASPECT", "");
            fprintf(stderr, "[BOOT] widescreen off: 4:3\n");
        }
    }
    /* 2D in widescreen (streetv3_game.c streetv3_StretchMenus): stretch by default
     * -- menus, frames and HUD at one uniform scale across the full width.
     * Centred 4:3 left the menus' full-screen panels and the frame drawn over
     * them on different scales (doubled / split backgrounds, twenty-second
     * boot). The 3D keeps its shape either way (the widened camera). */
    default_env("RECOMP_WIDESCREEN_2D", "stretch");

#ifndef _WIN32
    /* SDL's controllers (toolkit xinput_device.c), opened on the main thread
     * before the guest polls them; as many emulated pads as are connected,
     * so a second controller gives a second player. */
    {
        extern void xbox_InputInit(void);
        extern BOOL xbox_InputIsConnected(DWORD port);
        DWORD i;
        int pads = 0;
        xbox_InputInit();
        for (i = 0; i < 4; i++)
            pads += xbox_InputIsConnected(i) ? 1 : 0;
        fprintf(stderr, "[BOOT] %d controller(s) found\n", pads);
        if (pads > 1 && !getenv("RECOMP_USB_PADS")) {
            char n[4];
            snprintf(n, sizeof n, "%d", pads);
            _putenv_s("RECOMP_USB_PADS", n);
        }
    }
#endif

    printf("=== " SV3_TITLE " - Static Recompilation ===\n");
    install_crash_handler();

    /* Step 1: load the XBE */
    {
        char tried[2200], msg[2600];
        if (!find_game_dir(tried, sizeof tried)) {
            snprintf(msg, sizeof msg,
                     SV3_TITLE "'s default.xbe was not found. Looked in:\n%s\n"
                     "Put your own rip of the disc (default.xbe and its folders) in a\n"
                     "folder named 'game' next to the program, or set RECOMP_GAME_DIR\n"
                     "to the folder that holds default.xbe.", tried);
            fprintf(stderr, "%s\n", msg);
            MessageBoxA(NULL, msg, SV3_TITLE, MB_ICONERROR);
            return 1;
        }
        if (log_pump_start()) {
            extern void (*volatile xbox_before_exit)(void);
            xbox_before_exit = session_end;
        }
    }
    if (!load_xbe(s_game_xbe, &xbe_data, &xbe_size)) {
        MessageBoxA(NULL, "default.xbe could not be read.", SV3_TITLE, MB_ICONERROR);
        return 1;
    }
    printf("XBE loaded: %zu bytes from %s\n", xbe_size, s_game_dir);

    /* Step 2: Xbox memory layout */
    if (!xbox_MemoryLayoutInit(xbe_data, xbe_size)) {
        MessageBoxA(NULL, "Failed to initialize the Xbox memory layout.", SV3_TITLE, MB_ICONERROR);
        free(xbe_data);
        return 1;
    }
    g_xbox_mem_offset = xbox_GetMemoryOffset();
    printf("Xbox memory mapped. Offset: 0x%llX\n", (unsigned long long)g_xbox_mem_offset);

    /* Physically low memory for MmAllocateContiguousMemoryEx calls with a
     * ceiling. D3D 5849 puts its visibility-test report slots below 16 MB
     * (GET_REPORT's offset is 24 bits; 0x00353BE0 -> 0x00217960 ->
     * HighestAcceptable 0x00FFFFFF), and a page the arena placed higher left
     * the second match load polling GetVisibilityTestResult forever (P2 boot
     * 4). This only asks: the toolkit carves the pool from the arena at the
     * first such allocation, after the USB stack's pages (P2 boot 6: a pool
     * at the window's base moved XPP's HCCA into the image's range and the
     * pad died). 256 KB = 16384 tests. */
    xbox_ContiguousReserveLow(256u * 1024u);

    /* The emulated APU walks guest RAM for voice buffers. Gated on the same
     * variable that routes its registers: the two halves are useless apart. */
    if (getenv("RECOMP_AC97_READY")) {
        g_apu_state = mcpx_apu_init_standalone((uint8_t *)xbox_GetMemoryBase());
        fprintf(stderr, "[BOOT] emulated APU %s\n", g_apu_state ? "up" : "FAILED to initialise");
        ac97_arm();
    }

    /* Step 3: kernel */
    xbox_kernel_init();

    /* Step 4: file I/O -> the game folder; RECOMP_SYSTEM_DIR holds the
     * emulated hard disk's partition images (on the Switch: beside the .nro). */
    {
        extern void xbox_path_init(const char *game_dir, const char *save_dir);
        const char *sys = getenv("RECOMP_SYSTEM_DIR");
        xbox_path_init(s_game_dir, sys && *sys ? sys : NULL);
    }
#if !defined(_WIN32)
    streetv3_menu_ab_init(s_game_dir);
#endif
#if defined(__SWITCH__)
    /* PS2 shoulders on by default (toolkit xinput_device.c); env.txt
     * STREETV3NX_SHOULDER_TURBO=0 keeps L/R as Black/White. */
    setenv("SSX3NX_SHOULDER_TURBO", "1", 0);
    /* Xbox-style square stick range on by default (toolkit xinput_device.c:
     * Switch diagonals read ~0.71 per axis and set off uncommanded jukes);
     * env.txt STREETV3NX_STICK_SQUARE=0 keeps the Switch's circle. */
    setenv("SSX3NX_STICK_SQUARE", "1", 0);
#endif
#if !defined(_WIN32) && defined(STREETV3NX_HAVE_ICONS)
    /* Switch button prompts and console text: not carried over yet (V3's
     * button atlas and console strings have to be found first). */
    streetv3_icons_init(s_game_dir);      /* after the controls: its labels follow them */
#endif
#if !defined(_WIN32)
    /* "Nintendo Switch" for "Xbox" in the memory-card messages
     * (switch_text.c; STREETV3NX_SWITCH_TEXT=0 keeps the disc's text). */
    streetv3_text_init(s_game_dir);
#endif

    /* Step 5: kernel thunk table */
    xbox_kernel_bridge_init();

    /* USB host controllers (src/usb/ohci.c): inert unless RECOMP_USB is set. */
    {
        extern void xbox_OhciInit(void);
        xbox_OhciInit();
    }

    g_esp = XBOX_STACK_TOP;

    /* Mirror D3D's GPU fence so BlockOnTime terminates once the executor has
     * run the submitted work. */
    xbox_Nv2aMirrorFence(SV3_D3D_DEVICE, SV3_D3D_SUBMIT, SV3_D3D_DONE);

#ifdef STREETV3_VULKAN
    {
        /* Vulkan (NVK on the Switch) by default; RECOMP_GPU=sw keeps the
         * software rasteriser, also the fallback without a Vulkan device. */
        const char *gpu = getenv("RECOMP_GPU");
        if (!(gpu && (!strcmp(gpu, "sw") || !strcmp(gpu, "0"))) && !vkr_backend_install())
            fprintf(stderr, "[VKR] unavailable, software rasteriser stays\n");
    }
#endif

    printf("Entry point: 0x%08X  ESP: 0x%08X\n", SV3_ENTRY_POINT, g_esp);

    /* Flat dispatch table: one lookup per indirect call instead of a binary
     * search. Optional: the search still works if this fails. */
    if (!recomp_dispatch_init())
        fprintf(stderr, "[BOOT] flat dispatch unavailable; indirect calls use the binary search\n");

    /* Hang watchdog (RECOMP_WATCHDOG_SECS); must be armed from this thread. */
    xbox_WatchdogStart();

    printf("\nStarting game...\n");
    fflush(stdout);
    xbe_entry_point();

    printf("\nGame returned. Cleaning up...\n");
    xbox_kernel_shutdown();
    xbox_MemoryLayoutShutdown();
    free(xbe_data);
    return 0;
}

static BOOL load_xbe(const char *path, void **out_data, size_t *out_size)
{
    FILE *f = fopen(path, "rb");
    long size;
    void *data;
    if (!f) {
        fprintf(stderr, "Cannot open XBE: %s\n", path);
        return FALSE;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0 || (data = malloc((size_t)size)) == NULL) {
        fclose(f);
        return FALSE;
    }
    if (fread(data, 1, (size_t)size, f) != (size_t)size) {
        free(data);
        fclose(f);
        return FALSE;
    }
    fclose(f);
    *out_data = data;
    *out_size = (size_t)size;
    return TRUE;
}

#if defined(__SWITCH__)
#include "switch/nx_platform.h"
#ifdef XBOX_GUEST_REGS_IN_CPU
/* The guest registers live in w19-w26 (xbox_guest_regs.h): WinMain starts
 * with them zeroed, like the __thread copies did. */
static void *nx_winmain_entry(void *unused)
{
    (void)unused;
    return (void *)(intptr_t)WinMain(NULL, NULL, NULL, 0);
}
#endif
#endif

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
#if defined(__SWITCH__)
    /* Log, "NBA Street V3 env.txt", clocks, game/ and the partition
     * images beside the .nro (src/switch/nx_platform.c). exit(), not
     * _exit(): libnx tears down and hbmenu comes back. */
    {
        int rc;
        nx_set_args(argc, argv);
        nx_host_init();
#ifdef XBOX_GUEST_REGS_IN_CPU
        rc = (int)(intptr_t)xbox_guest_regs_call(nx_winmain_entry, NULL);
#else
        rc = WinMain(NULL, NULL, NULL, 0);
#endif
        printf("[STREETV3NX] WinMain returned %d\n", rc);
        fflush(NULL);
        exit(rc);
    }
#endif
#ifdef _WIN32
    return WinMain(GetModuleHandle(NULL), NULL, GetCommandLineA(), SW_SHOW);
#else
    return WinMain(NULL, NULL, NULL, 0);
#endif
}
