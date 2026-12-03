"""vtable_seeds.py XBE FUNCTIONS_JSON -- method entries the function detector missed.

The twentieth boot (first match) failed on `[ICALL] Failed to resolve VA` for
0x001777A0 / 0x001778C0 (slots 21/22 of the vtables at 0x0024E4F0 and
0x0024E8D8, folded into sub_00177760) and 0x00053A60 (slot 7 of 0x0027A188).
fptr_seeds.py looks for pointers the code *stores*; a vtable entry is only ever
*read*, so it cannot see these.

This scans every run of three or more dwords that point into an executable
section, keeps the runs where at least half the entries are already function
starts (a vtable or a callback table, not a stray run of code-looking data),
and prints the entries that are not function starts but begin right after
padding or a `ret` -- the shape of a function the detector glued onto the one
before it. Check each in the disassembly, then add the real ones to
analysis/icall_seeds.json with "observed": true and re-run scripts/regen.sh.

    python tools/vtable_seeds.py game/default.xbe \
        /c/xboxrecomp-streetv3nx/tools/disasm/output/functions.json

Known false positive: 0x0001140C (nop padding before sub_00011410).
"""
import collections
import json
import struct
import sys


def main():
    xbe = open(sys.argv[1], 'rb').read()
    starts = {int(f['start'], 16) for f in json.load(open(sys.argv[2]))}
    base = struct.unpack_from('<I', xbe, 0x104)[0]
    nsec, sh = struct.unpack_from('<II', xbe, 0x11C)
    secs = []
    for i in range(nsec):
        fl, sva, _vs, raw, rs = struct.unpack_from('<IIIII', xbe, sh - base + i * 56)
        secs.append((fl, sva, rs, raw))
    text = [(sva, sva + rs, raw) for fl, sva, rs, raw in secs if fl & 4]

    def off(v):
        for a, b, r in text:
            if a <= v < b:
                return r + v - a
        return None

    found = collections.defaultdict(list)
    for _fl, sva, rs, raw in secs:
        blob = xbe[raw:raw + rs]
        q = 0
        while q + 4 <= len(blob):
            if off(struct.unpack_from('<I', blob, q)[0]) is None:
                q += 4
                continue
            r = q
            while r + 4 <= len(blob) and off(struct.unpack_from('<I', blob, r)[0]) is not None:
                r += 4
            vals = [struct.unpack_from('<I', blob, k)[0] for k in range(q, r, 4)]
            if len(vals) >= 3 and sum(v in starts for v in vals) * 2 >= len(vals):
                for i, v in enumerate(vals):
                    if v in starts:
                        continue
                    o = off(v)
                    prev = xbe[o - 1]
                    # A switch's byte index table (values < 0x20) at the end
                    # of the previous function, then a 16-aligned start: the
                    # detector decodes the table as code and runs on into the
                    # entry (NBASV2NX v1.1.1: three menu-screen methods never
                    # lifted, the buttons stopped once one was called).
                    after_index = (v % 16 == 0 and xbe[o] != 0
                                   and all(b < 0x20 for b in xbe[o - 8:o]))
                    if prev in (0x90, 0xCC, 0xC3) or (prev == 0 and xbe[o - 3] == 0xC2) or after_index:
                        found[v].append(sva + q + 4 * i)
            q = r
    for v in sorted(found):
        refs = ' '.join(f'{a:08X}' for a in found[v][:4])
        print(f"{v:08X}  table refs {refs}{' ...' if len(found[v]) > 4 else ''}")
    print(f"{len(found)} candidates")


if __name__ == '__main__':
    main()
