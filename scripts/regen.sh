#!/usr/bin/env bash
# STREETV3NX -- regenerate everything derived from the XBE: analysis and the
# lifted C in generated/. Nothing it writes is in git (it is the game's code),
# so run this after cloning and whenever an override is added to
# src/streetv3_overrides.c (the lift skips the bodies that file defines).
#
#   scripts/regen.sh            # all steps
#   scripts/regen.sh lift       # only the C lift (after adding an override)
#   scripts/regen.sh analyze    # only the analysis (parse, disasm, func_id, abi): no lift
#
# XBE defaults to game/default.xbe in this repo. The parse step writes
# default_analysis.json beside the XBE (inside game/, which git ignores).
#
# TK is the toolkit checkout: the streetv3nx worktree of xboxrecomp
# (../xboxrecomp-streetv3nx), so its tools/*/output never mixes with SSX 3's.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TK="${TK:-$(dirname "$HERE")/xboxrecomp-streetv3nx}"
PY="${PY:-/ucrt64/bin/python}"
XBE="$(realpath "${XBE:-$HERE/game/default.xbe}")"
ANALYSIS="$(dirname "$XBE")/default_analysis.json"
GEN="$HERE/generated"
# NBA Street V3 (XDK 5849) code sections besides .text: D3D, XGRPH, DSOUND,
# XNET, XONLINE, XPP. No separate D3DX section (linked into .text at 5849).
# Never disassembled: DOLBY (DSP56300 microcode for the audio chip, not x86),
# XON_RD (XONLINE's read-only data), $$XTIMAGE/$$XSIMAGE/.XTLID (images, ids).
# XNET/XONLINE are lifted although the Switch build has no Xbox Live: the
# game calls XNetStartup / XOnline* at boot and from the online menus, and an
# unlifted callee is a silent empty stub (Vol. 2 lesson: 85 such stubs).
SECTIONS=(--text-only --extra-sections D3D,XGRPH,DSOUND,XNET,XONLINE,XPP)
# Entry points only reached through function pointers, measured at run time
# ([ICALL] Failed to resolve VA ...). Add a boot's with (from $TK):
#   python -m tools.seed_from_log STREETV3NX.log game/default.xbe \
#       --functions tools/disasm/output/functions.json --seeds analysis/icall_seeds.json
# tools/fptr_seeds.py lists static candidates of the same shape; after a lift,
#   python tools/fptr_seeds.py game/default.xbe generated --strict --seeds analysis/icall_seeds.json
# adds the callback registrations among them (then regen again).
SEEDS=()
[ -s "$HERE/analysis/icall_seeds.json" ] && SEEDS=(--seed-functions "$HERE/analysis/icall_seeds.json")

cd "$TK"
if [ "${1:-all}" = all ]; then
    "$PY" -m tools.xbe_parser "$XBE" --json "$ANALYSIS" > /dev/null
    "$PY" -m tools.disasm "$XBE" "${SECTIONS[@]}" ${SEEDS[@]+"${SEEDS[@]}"}
    "$PY" -m tools.func_id "$XBE"
    "$PY" -m tools.abi_analysis "$XBE"
fi
if [ "${1:-all}" = analyze ]; then
    "$PY" -m tools.xbe_parser "$XBE" --json "$ANALYSIS" > /dev/null
    "$PY" -m tools.disasm "$XBE" "${SECTIONS[@]}" ${SEEDS[@]+"${SEEDS[@]}"}
    "$PY" -m tools.func_id "$XBE"
    "$PY" -m tools.abi_analysis "$XBE"
    echo "analysis done (toolkit tools/*/output); no lift"
    exit 0
fi
mkdir -p "$GEN"
rm -f "$GEN"/recomp_*.c
"$PY" -m tools.recomp "$XBE" --all --split 250 --game-name "NBA Street V3" \
    --gen-dir "$GEN" \
    --exclude-manual "$HERE/src/streetv3_overrides.c"
# Stores through MEMn become explicit STn(addr, value): the page-map build
# (Switch, XBOX_PAGEMAP) checks device addresses on every access and needs
# MEMn to be an rvalue. Same meaning natively.
"$PY" "$HERE/tools/explicit_stores.py" "$GEN"/*.c
# Fix-ups at fixed guest addresses, from the audit below or from runs.
"$PY" "$HERE/tools/gen_fixups.py" "$GEN"/*.c
# Jump-table completeness: every switch the lift emitted, against the table
# in the XBE (tools/jt_audit.py; non-zero exit when cases are missing).
"$PY" "$HERE/tools/jt_audit.py" "$XBE" "$GEN" --report "$HERE/analysis/jt_audit.txt" || {
    echo "jt_audit: truncated jump tables found (analysis/jt_audit.txt)"
    if [ "${JT_STRICT:-0}" = 1 ]; then exit 1; fi; }
