#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# One-time setup of the toolkit next to this repo, the way the work was done:
#
#   <parent>/xboxrecomp-streetv3nx  sp00nznet/xboxrecomp at XBOXRECOMP_BASE
#                                 + patches/xboxrecomp-local.patch  (SSX3-recomp's changes)
#                                 + patches/xboxrecomp-switch.patch (the Switch layer and
#                                   NBA Street V3's changes)
#   <parent>/<this repo>          with your own rip in game/ (default.xbe + its folders)
#
# TK=<folder> puts the toolkit elsewhere (the builder uses build/xboxrecomp).
# Its own folder name, not xboxrecomp: SSX3NX's toolkit has the same Switch
# layer without V3's changes, and the two must not be mixed up.
# Also creates <toolkit>/.venv with capstone (on Windows, MSYS2's Python with
# pacman's capstone is used instead). Safe to re-run: a toolkit that already
# has the changes is never touched.
set -euo pipefail

XBOXRECOMP_BASE=193e299               # v0.13.1 "Cut Short"
XBOXRECOMP_URL=${XBOXRECOMP_URL:-https://github.com/sp00nznet/xboxrecomp.git}

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PARENT="$(dirname "$HERE")"
TK="${TK:-$PARENT/xboxrecomp-streetv3nx}"
LOCAL="$HERE/patches/xboxrecomp-local.patch"
SWITCH="$HERE/patches/xboxrecomp-switch.patch"

CLONED=0
if [ ! -d "$TK/.git" ] && [ ! -f "$TK/.git" ]; then
    git clone "$XBOXRECOMP_URL" "$TK"
    CLONED=1
fi
# Never move an existing toolkit: one that already has the changes (applied,
# or committed on a branch, as in development) is left as it is. Only a clone
# made just now, or a clean checkout of the base commit, is patched.
at_base=0
[ "$(git -C "$TK" rev-parse HEAD)" = "$(git -C "$TK" rev-parse "$XBOXRECOMP_BASE^{commit}")" ] && at_base=1
clean=0
[ -z "$(git -C "$TK" status --porcelain --untracked-files=no)" ] && clean=1
upgraded=0
if git -C "$TK" apply --reverse --check "$SWITCH" 2>/dev/null; then
    echo "toolkit: already has the NBA Street V3 and Switch changes"
    upgraded=1
else
    # A toolkit set up by an earlier release (the zip extracted over the old
    # folder): take that release's Switch patch back out and put this one in.
    for OLD in "$HERE"/patches/previous/xboxrecomp-switch-*.patch; do
        [ -f "$OLD" ] || continue
        if git -C "$TK" apply --reverse --check "$OLD" 2>/dev/null; then
            git -C "$TK" apply --reverse "$OLD"
            git -C "$TK" apply "$SWITCH"
            echo "toolkit: updated from $(basename "$OLD" .patch) to this release's Switch patch"
            upgraded=1
            break
        fi
    done
fi
if [ "$upgraded" = 1 ]; then
    :
elif git -C "$TK" apply --reverse --check "$LOCAL" 2>/dev/null; then
    git -C "$TK" apply "$SWITCH"
    echo "toolkit: Switch patch applied on top of the local patch"
elif [ "$clean" = 1 ] && { [ "$CLONED" = 1 ] || [ "$at_base" = 1 ]; }; then
    git -C "$TK" checkout -q "$XBOXRECOMP_BASE"
    git -C "$TK" apply "$LOCAL"
    # the Switch layer on top (page-mapped guest memory, NVK, audout...)
    git -C "$TK" apply "$SWITCH"
    echo "toolkit: $XBOXRECOMP_BASE + local and Switch patches applied"
else
    echo "toolkit at $TK has other changes and lacks the NBA Street V3 / Switch ones; left alone." >&2
    echo "Delete that folder and run this again for a fresh one." >&2
    exit 1
fi

# Windows (MSYS2): the UCRT64 Python with pacman's capstone does the work
# (build_switch.sh passes it to regen.sh as PY), no venv.
case "$(uname -s)" in MINGW*|MSYS*) PY="${PY:-${MINGW_PREFIX:-/ucrt64}/bin/python.exe}" ;; esac
if [ -n "${PY:-}" ]; then
    if "$PY" -c "import capstone" 2>/dev/null; then echo "capstone ok ($PY)"; exit 0; fi
    echo "$PY has no capstone: pacman -S mingw-w64-ucrt-x86_64-python-capstone" >&2
    exit 1
fi

# Python venv with capstone. Where there is no pip and no ensurepip, the
# fallback makes a pip-less venv and unzips the official wheel into it after
# checking its hash.
if ! "$TK/.venv/bin/python" -c "import capstone" 2>/dev/null; then
    if python3 -m venv "$TK/.venv" 2>/dev/null && "$TK/.venv/bin/python" -m pip --version >/dev/null 2>&1; then
        "$TK/.venv/bin/python" -m pip install -q capstone==5.0.9
    else
        rm -rf "$TK/.venv"
        python3 -m venv --without-pip "$TK/.venv"
        WHL=capstone-5.0.9-py3-none-manylinux_2_17_x86_64.manylinux2014_x86_64.whl
        SHA=273fd8d747d2e35c88f91450be51a603ecfaafb00d96d9f315dcb8689c86193e
        TMP="$(mktemp -d)"
        curl -sSL -o "$TMP/$WHL" "https://files.pythonhosted.org/packages/d1/39/17747862222bb062e86b501f1f148d5ff589b77908b080d30f7f085cbfb7/$WHL"
        echo "$SHA  $TMP/$WHL" | sha256sum -c -
        SP="$("$TK/.venv/bin/python" -c "import sysconfig; print(sysconfig.get_paths()['purelib'])")"
        python3 -m zipfile -e "$TMP/$WHL" "$SP"
        rm -rf "$TMP"
    fi
fi
"$TK/.venv/bin/python" -c "import capstone; print('capstone ok')"
