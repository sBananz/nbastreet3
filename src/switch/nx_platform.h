/*
 * nx_platform.h -- the Nintendo Switch host layer (STREETV3NX).
 *
 * Ported from OpenTrickyNX (port/src/posix/ot_switch_nx.c and the Switch half
 * of ot_posix.c, GPL-3.0-only); the clock code follows flatout2-sw by sp00nz
 * (MIT). See PORTING_PLAN.md §5.3.
 */
#ifndef STREETV3NX_NX_PLATFORM_H
#define STREETV3NX_NX_PLATFORM_H
#if defined(__SWITCH__)
#include <stddef.h>

/* The .nro's folder ("sdmc:/switch/streetv3nx"), without a trailing slash. */
#define STREETV3NX_DEFAULT_DIR "sdmc:/switch/streetv3nx"

void nx_set_args(int argc, char **argv);
/* Log to <nro dir>/STREETV3NX.log (or nxlink), "NBA Street V3 env.txt" into the
 * environment, abort handler, applet-mode check, clocks, the game thread on
 * core 0, romfs. Call first thing in main(). */
void nx_host_init(void);
/* The folder holding the .nro (no trailing slash). */
const char *nx_exe_dir(void);
void nx_display_size(int *w, int *h);
void nx_env_load(void);
void nx_clocks(void);
#endif
#endif
