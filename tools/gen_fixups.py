#!/usr/bin/env python3
"""Fix-ups of the lifted C at fixed guest addresses (STREETV3NX).

The counterpart of SSX 3's tools/gen_guards.py: each entry is found by the
jump-table audit (tools/jt_audit.py, analysis/jt_audit.txt) or in a run, and
says why it is needed. scripts/regen.sh runs this after the lift, before the
audit, so the audit reports what is still open. Idempotent.

    tools/gen_fixups.py generated/*.c
"""
import re
import sys
from pathlib import Path

MARK = "/* gen_fixups:"

# One-arm switches that fall through to the next instruction.
#
# `jmp [r*4 + TABLE]` whose table holds a single target -- the instruction
# straight after the 7-byte jmp -- indexed through a byte table that is all
# zeros. The lifter wants two arms before it calls a jump a switch, so it
# emitted `RECOMP_ITAIL(MEM32(r * 4 + TABLE))`, and the arm (lifted, but
# unlabelled, right below) is no function entry: "[ICALL] Failed to resolve
# VA". The fix gives the arm its label and jumps to it.
#
#   (table VA, arm VA, where)
#
# NBA Street V3: empty until the first lift's jt_audit.txt lists a FATAL of
# this shape. (Vol. 2's entry, table 0x000A1038, was at a Vol. 2 address:
# never copy addresses between XBEs.)
ONE_ARM = [
]


def fix_one_arm(text, table, arm, where):
    pat = re.compile(
        r"^(?P<ind>[ \t]*)g_seh_ebp = ebp; RECOMP_ITAIL\(MEM32\((?P<idx>\w+) \* 4 \+ 0x%X\)\); return;"
        r" /\* indirect tail jmp \*/\n(?P<blank>\s*\n)(?P<next>[ \t]*\S)" % table, re.M)
    label = f"loc_{arm:08X}"

    def repl(m):
        ind = m.group("ind")
        return (f"{ind}{{ uint32_t _jt = MEM32({m.group('idx')} * 4 + 0x{table:X});"
                f" if (_jt == 0x{arm:08X}u) goto {label};"
                f" g_seh_ebp = ebp; RECOMP_ITAIL(_jt); return; }}"
                f" {MARK} one-arm switch, {where} */\n"
                f"{m.group('blank')}{label}: ;\n{m.group('next')}")
    return pat.subn(repl, text)


def main(paths):
    total = 0
    for p in map(Path, paths):
        text = p.read_text(encoding="utf-8")
        if MARK in text and "one-arm switch" in text:
            continue  # already applied
        n_file = 0
        for table, arm, where in ONE_ARM:
            text, n = fix_one_arm(text, table, arm, where)
            n_file += n
        if n_file:
            p.write_text(text, encoding="utf-8")
            print(f"gen_fixups: {p.name}: {n_file} fix-up(s)")
            total += n_file
    print(f"gen_fixups: {total} applied")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
