#!/usr/bin/env python3
"""Show a branch site in context: its containing detected function (from the
toolkit's functions.json) and the instructions around it, decoded from that
function's start (so the boundaries are the lifter's).

    tools/re/site_ctx.py game/default.xbe functions.json 0xSITE [0xSITE ...]
"""
import bisect
import json
import struct
import sys
from pathlib import Path

import capstone

xbe = Path(sys.argv[1]).read_bytes()
funcs = sorted((int(f["start"], 16), int(f["end"], 16), f.get("detection_method", "?"))
               for f in json.loads(Path(sys.argv[2]).read_text(encoding="utf-8")))
starts = [f[0] for f in funcs]
u32 = lambda o: struct.unpack_from("<I", xbe, o)[0]
base = u32(0x104)
secs = []
for i in range(u32(0x11C)):
    fl, va, vs, ra, rs, na = struct.unpack_from("<6I", xbe, u32(0x120) - base + i * 56)
    secs.append((va, ra, rs))


def at(va, n):
    for sva, ra, rs in secs:
        if sva <= va < sva + rs:
            o = ra + va - sva
            return xbe[o:min(o + n, ra + rs)]
    return b""


md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
for arg in sys.argv[3:]:
    site = int(arg, 16)
    i = bisect.bisect_right(starts, site) - 1
    fs, fe, how = funcs[i] if i >= 0 else (site - 0x30, site + 0x10, "-")
    print(f"=== site {site:08X} in sub_{fs:08X}..{fe:08X} ({how}, {fe - fs} bytes)")
    rows = [(ins.address, f"{ins.mnemonic} {ins.op_str}") for ins in md.disasm(at(fs, fe - fs), fs)]
    k = next((j for j, r in enumerate(rows) if r[0] >= site), len(rows) - 1)
    for addr, txt in rows[max(0, k - 8):k + 4]:
        print(f"  {'>' if addr == site else ' '} {addr:08X} {txt}")
