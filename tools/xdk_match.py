#!/usr/bin/env python3
"""Find a reference title's XDK-library functions in this XBE by byte signature.

SSX 3 (XDK 5558) needed hand-written hooks on a few XDK library functions
(XAPI media check, D3D PGRAPH interrupt handler, DirectSound effects-image
download, D3D gamma ramp, BlockOnTime, CRT exp). NBA Street V3 links
XDK 5233: same library sources, other addresses. This builds a signature from
the reference function's first instructions -- absolute addresses (image and
contiguous range), rel32 branch/call targets and stack-frame sizes wildcarded --
and searches the target XBE's code sections for it, shortening the signature
until something matches.

    tools/xdk_match.py REF.xbe TARGET.xbe 0x00183EBB[=name] ...

Prints, per reference address, the target candidates with how many leading
instructions matched. A match is a lead to confirm in the disassembly, not
proof.
"""
import re
import sys
from pathlib import Path

import capstone

sys.path.insert(0, str(Path(__file__).resolve().parent))
from jt_audit import Xbe  # noqa: E402


def is_addr(v):
    return 0x00010000 <= v < 0x00800000 or 0x80000000 <= v < 0x84000000 or 0xFD000000 <= v


def signature(xbe, md, va, n_insns):
    md.detail = True
    code = xbe.bytes_at(va, 16 * n_insns)
    pat, count = [], 0
    for ins in md.disasm(code, va):
        raw = bytearray(ins.bytes)
        mask = [True] * len(raw)
        # rel8/rel32 branches and calls: wildcard the displacement.
        if ins.group(capstone.CS_GRP_JUMP) or ins.group(capstone.CS_GRP_CALL):
            if ins.bytes[0] in (0xE8, 0xE9) or (ins.bytes[0] == 0x0F and 0x80 <= ins.bytes[1] <= 0x8F):
                for i in range(len(raw) - 4, len(raw)):
                    mask[i] = False
        # any 4-byte little-endian word that reads as an address
        for i in range(len(raw) - 3):
            v = int.from_bytes(raw[i:i + 4], "little")
            if is_addr(v):
                for k in range(i, i + 4):
                    mask[k] = False
        # sub esp, imm32 (frame size changes between versions)
        if ins.mnemonic == "sub" and ins.op_str.startswith("esp,") and len(raw) == 6:
            for i in range(2, 6):
                mask[i] = False
        pat.extend(re.escape(bytes([b])) if m else b"." for b, m in zip(raw, mask))
        count += 1
        if count >= n_insns or ins.mnemonic == "ret":
            break
    return b"".join(pat), count


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    ref, tgt = Xbe(sys.argv[1]), Xbe(sys.argv[2])
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    for arg in sys.argv[3:]:
        va_s, _, name = arg.partition("=")
        va = int(va_s, 16)
        found = None
        for n in (48, 32, 24, 16, 12, 8):
            sig, got = signature(ref, md, va, n)
            hits = []
            rx = re.compile(sig, re.S)
            for sname, sva, vsize, raw, rsize, _f in tgt.sections:
                if not tgt.is_code(sva):
                    continue
                blob = tgt.data[raw:raw + rsize]
                hits += [sva + m.start() for m in rx.finditer(blob)]
            if hits:
                found = (got, hits)
                break
        label = f"{va:08X}{' ' + name if name else ''}"
        if not found:
            print(f"{label}: no match down to 8 instructions")
        else:
            got, hits = found
            more = f" (+{len(hits) - 6} more)" if len(hits) > 6 else ""
            print(f"{label}: {got} insns match at " + " ".join(f"{h:08X}" for h in hits[:6]) + more)
    return 0


if __name__ == "__main__":
    sys.exit(main())
