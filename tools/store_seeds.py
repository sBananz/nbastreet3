#!/usr/bin/env python3
"""Callback addresses written by a store instruction, whatever their first
instruction is (STREETV3NX, boot 3).

fptr_seeds.py --strict wants a prologue at the target. NBA Street V3's pause
crashed on 0x002CB539, a sound-system callback stored by
`mov dword ptr [esi - 0xC], 0x2CB539` that opens with `xorps xmm1, xmm1`: the
skipped call broke the stack. This lists every

    push imm32 | mov dword ptr [..], imm32 | mov reg32, imm32

whose immediate is an unlifted address in a code section right after a
function boundary (ret / ret n / int3 padding), minus the two shapes that are
not callbacks:
  - SEH handler thunks (`mov eax, <FuncInfo>` then jmp __CxxFrameHandler),
    pushed by every C++ prologue and reached only while unwinding;
  - catch funclets (`... [ebp - n]`), which also run only on a throw.
Review each line by hand before seeding (constants that land on a boundary
show up too: V3 0x000C17B0, a D3D register offset).

    tools/store_seeds.py game/default.xbe generated
"""
import re
import struct
import sys
from pathlib import Path

import capstone

CODE = (".text", "D3D", "XGRPH", "DSOUND", "XNET", "XONLINE", "XPP")
STORE = re.compile(r"^(push|mov dword ptr \[[^\]]+\],|mov e[a-z]{2},) (0x[0-9a-f]+)$")
NOT_CALLBACK = re.compile(r"^(mov eax, 0x[34][0-9a-f]{5}$|.*\[ebp - |int3|int1|\(bad\))")


def main():
    xbe = Path(sys.argv[1]).read_bytes()
    gen = Path(sys.argv[2])
    u32 = lambda o: struct.unpack_from("<I", xbe, o)[0]
    base = u32(0x104)
    secs = {}
    for i in range(u32(0x11C)):
        fl, va, vs, ra, rs, na = struct.unpack_from("<6I", xbe, u32(0x120) - base + i * 56)
        nm = xbe[na - base:na - base + 16].split(b"\0")[0].decode()
        secs[nm] = (va, ra, min(vs, rs))
    code = [secs[n] for n in CODE if n in secs]

    def off(v):
        for va, ra, sz in code:
            if va <= v < va + sz:
                return ra + v - va, ra
        return None

    def boundary(o, lo):
        if xbe[o - 1] == 0xCC:
            return True
        p = o
        while p > lo and xbe[p - 1] in (0x90, 0xCC):
            p -= 1
        return xbe[p - 1] == 0xC3 or xbe[p - 3] == 0xC2

    lifted = {int(m, 16) for m in re.findall(r"\{ 0x([0-9A-Fa-f]{8})u,",
                                             (gen / "recomp_dispatch.c").read_text())}
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.skipdata = True
    seen = {}
    for va, ra, sz in code:
        for ins in md.disasm(xbe[ra:ra + sz], va):
            if ins.id == 0:
                continue
            m = STORE.match(f"{ins.mnemonic} {ins.op_str}")
            if not m:
                continue
            t = int(m.group(2), 16)
            if t in lifted or t in seen:
                continue
            o = off(t)
            if not o or not boundary(*o):
                continue
            first = next(md.disasm(xbe[o[0]:o[0] + 16], t), None)
            ft = f"{first.mnemonic} {first.op_str}".strip() if first else "(bad)"
            if NOT_CALLBACK.match(ft):
                continue
            seen[t] = (ins.address, f"{ins.mnemonic} {ins.op_str}", ft)
    for t, (a, s, f) in sorted(seen.items()):
        print(f"  ? {t:08X}  stored at {a:08X} [{s}]  first: {f}")
    print(f"{len(seen)} store-referenced unlifted entries to review")
    return 0


if __name__ == "__main__":
    sys.exit(main())
