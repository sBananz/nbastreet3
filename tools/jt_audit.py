#!/usr/bin/env python3
"""Jump-table completeness audit: lifted switches against the tables in the XBE.

The lifter turns `jmp [reg*4 + TABLE]` into a compare chain over the arms it
believes belong to the function:

    { uint32_t _jt = MEM32(eax * 4 + 0x5F178); /* switch: 29 entries, 29 targets */
    if (_jt == 0x0005EAFCu) goto loc_0005EAFC;
    ...
    g_seh_ebp = ebp; RECOMP_ITAIL(_jt); return; }

It keeps only the leading entries that fall inside the function's detected
bounds. When the function was ended too early (a constant that looks like a
code address, a table mistaken for padding...), the remaining cases silently
go to RECOMP_ITAIL. If such a case is not itself a lifted function entry the
game hits "[ICALL] Failed to resolve VA" the first time that case runs -- on
SSX 3 that was Back from the Rewards screen (5 of 23 cases lost) and six of
nine shape types in the graphics upload, both found only by playing.

This audit finds them up front, from the XBE bytes alone:

  1. every `switch:` site in the generated C, plus every indexed jump the
     lifter did not recognise at all (`RECOMP_ITAIL(MEM32(r * 4 + T))`);
  2. the `jmp [r*4 + T]` instruction in the XBE (byte search, FF 24 /SIB);
  3. the real case count from the bounds check before it
     (`cmp r, N` + `ja`/`jae`), through a byte index table when there is one
     (`movzx r, byte [r + B]`): count = max(B[0..N]) + 1;
  4. the full table, diffed against the emitted arms.

Missing targets are classified:
  FATAL  not a lifted function entry: the case fails at run time.
  TAIL   a lifted function entry: RECOMP_ITAIL tail-calls it, which is right
         only if that fragment ends in this function's own epilogue.
Tables whose bound could not be decoded are read heuristically (entries that
are code addresses near the jump) and reported as such.

    tools/jt_audit.py game/default.xbe generated/ [--report analysis/jt_audit.txt]

Exit status: 0 = complete, 1 = FATAL cases found, 2 = usage / input error.
"""
import argparse
import re
import struct
import sys
from pathlib import Path

try:
    import capstone
except ImportError:  # pragma: no cover
    capstone = None

FUNC_RE = re.compile(r"^(?:void|RECOMP_\w+\s+void)\s+sub_([0-9A-F]{8})\s*\(void\)\s*$")
LABEL_RE = re.compile(r"^loc_([0-9A-F]{8}): ;")
SWITCH_RE = re.compile(
    r"_jt = MEM32\((?P<expr>[^;]*?)\); /\* switch: (?P<n>\d+) entries, (?P<m>\d+) targets \*/")
ARM_RE = re.compile(r"if \(_jt == 0x([0-9A-F]{8})u\)")
# tools/gen_fixups.py's rewrite of a switch the lifter missed: arms inline.
FIXED_RE = re.compile(r"_jt = MEM32\((?P<expr>[^;]*?)\); if \(_jt == .*/\* gen_fixups:")
LOST_RE = re.compile(r"RECOMP_ITAIL\(MEM32\((?P<expr>[^;]*?\* 4[^;]*?)\)\); return; /\* indirect tail jmp")
DISP_RE = re.compile(r"0x([0-9A-Fa-f]+)\s*$")
BYTE_IDX_RE = re.compile(r"ZX8\(MEM8\(\w+ \+ 0x([0-9A-F]+)\)\)")
PROTO_RE = re.compile(r"\bvoid sub_([0-9A-F]{8})\(void\);")
# How far past its jump a switch arm may lie (bytes).
NEAR = 0x8000


class Xbe:
    def __init__(self, path):
        self.data = Path(path).read_bytes()
        d = self.data
        if d[:4] != b"XBEH":
            raise ValueError(f"{path}: not an XBE")
        self.base = struct.unpack_from("<I", d, 0x104)[0]
        nsec, sec_hdr = struct.unpack_from("<II", d, 0x11C)
        self.sections = []
        for i in range(nsec):
            off = sec_hdr - self.base + i * 0x38
            flags, va, vsize, raw, rsize, name_va = struct.unpack_from("<IIIIII", d, off)
            name_off = name_va - self.base
            name = d[name_off:d.index(b"\0", name_off)].decode("ascii", "replace")
            self.sections.append((name, va, vsize, raw, rsize, flags))
        code = {".text", "D3D", "D3DX", "XGRPH", "DSOUND", "XPP"}
        self.code = [(va, va + vsize) for n, va, vsize, *_ in self.sections if n in code]

    def is_code(self, va):
        return any(lo <= va < hi for lo, hi in self.code)

    def off(self, va):
        for _, sva, vsize, raw, rsize, _f in self.sections:
            if sva <= va < sva + min(vsize, rsize):
                return raw + (va - sva)
        return None

    def u32(self, va):
        o = self.off(va)
        return None if o is None or o + 4 > len(self.data) else struct.unpack_from("<I", self.data, o)[0]

    def u8(self, va):
        o = self.off(va)
        return None if o is None else self.data[o]

    def bytes_at(self, va, n):
        o = self.off(va)
        return b"" if o is None else self.data[o:o + n]

    def find_jmps(self, table):
        """VAs of `jmp dword [reg*4 + table]` (FF 24, SIB scale 4, disp32)."""
        pat = struct.pack("<I", table)
        hits = []
        for _, sva, vsize, raw, rsize, _f in self.sections:
            if not self.is_code(sva):
                continue
            blob = self.data[raw:raw + rsize]
            i = blob.find(pat)
            while i >= 0:
                if i >= 3 and blob[i - 3] == 0xFF and blob[i - 2] == 0x24 \
                        and (blob[i - 1] >> 6) == 2 and (blob[i - 1] & 7) == 5:
                    hits.append(sva + i - 3)
                i = blob.find(pat, i + 1)
        return hits


def decode_before(xbe, md, jmp_va, window=64):
    """Instructions that end exactly at jmp_va, longest clean run first."""
    best = []
    for k in range(window, 1, -1):
        start = jmp_va - k
        code = xbe.bytes_at(start, k + 7)
        insns = []
        for ins in md.disasm(code, start):
            if ins.address >= jmp_va:
                break
            insns.append(ins)
        if insns and insns[-1].address + insns[-1].size == jmp_va and len(insns) > len(best):
            best = insns
    return best


def bound_from(insns):
    """(max index, byte table VA or None) from `cmp r, N; ja` [+ movzx r, byte [r+B]]."""
    byte_tab = None
    for ins in reversed(insns):
        if ins.mnemonic == "movzx" and "byte ptr [" in ins.op_str:
            m = re.search(r"\+ (0x[0-9a-f]+)\]", ins.op_str)
            if m:
                byte_tab = int(m.group(1), 16)
            break
        if ins.mnemonic in ("cmp", "ja", "jae", "jbe", "jb", "sub", "dec", "add", "mov", "and"):
            break
    for i in range(len(insns) - 1, -1, -1):
        ins = insns[i]
        if ins.mnemonic not in ("ja", "jae", "jbe", "jb", "jg", "jge"):
            continue
        for j in range(i - 1, max(-1, i - 4), -1):
            c = insns[j]
            if c.mnemonic == "cmp":
                ops = [o.strip() for o in c.op_str.split(",")]
                if len(ops) == 2 and re.fullmatch(r"(0x[0-9a-f]+|\d+)", ops[1]):
                    n = int(ops[1], 0)
                    if ins.mnemonic in ("jae", "jb", "jge"):
                        n -= 1
                    if 0 <= n < 4096:
                        return n, byte_tab
            if c.mnemonic in ("test", "and"):
                break
        break
    return None, byte_tab


def true_targets(xbe, md, table, jmp_va, c_byte_tab):
    """(targets, how) for the table at `table` used by the jump at jmp_va."""
    insns = decode_before(xbe, md, jmp_va) if md else []
    n, byte_tab = bound_from(insns)
    byte_tab = byte_tab or c_byte_tab
    if n is not None:
        if byte_tab:
            idx = [xbe.u8(byte_tab + i) for i in range(n + 1)]
            if None not in idx:
                count = max(idx) + 1
                return [xbe.u32(table + 4 * i) for i in range(count)], f"bound {n}+1 via byte table {byte_tab:08X}"
        return [xbe.u32(table + 4 * i) for i in range(n + 1)], f"bound {n}+1"
    # Heuristic: code addresses near the jump.
    out = []
    for i in range(512):
        v = xbe.u32(table + 4 * i)
        if v is None or not xbe.is_code(v) or abs(v - jmp_va) > 0x4000:
            break
        out.append(v)
    return out, "heuristic (no bounds check decoded)"


def scan_generated(gen_dir):
    sites = []
    entries = set()
    for path in sorted(Path(gen_dir).glob("*.c")):
        func = None
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        for ln, line in enumerate(lines, 1):
            s = line.strip()
            m = FUNC_RE.match(s)
            if m:
                func = int(m.group(1), 16)
                entries.add(func)
                continue
            m = SWITCH_RE.search(s)
            fixed = None if m else FIXED_RE.search(s)
            lost = None if (m or fixed) else LOST_RE.search(s)
            if not (m or fixed or lost):
                continue
            expr = (m or fixed or lost).group("expr")
            if "* 4" not in expr:
                continue
            d = DISP_RE.search(expr)
            if not d:
                continue
            table = int(d.group(1), 16)
            arms = set()
            if fixed:
                arms = set(int(a, 16) for a in ARM_RE.findall(s))
            elif m:
                for nxt in lines[ln:ln + 2048]:
                    a = ARM_RE.search(nxt)
                    if not a:
                        break
                    arms.add(int(a.group(1), 16))
            prev = lines[ln - 2] if ln >= 2 else ""
            b = BYTE_IDX_RE.search(prev)
            sites.append(dict(file=path.name, line=ln, func=func, table=table, arms=arms,
                              lost=lost is not None, byte_tab=int(b.group(1), 16) if b else None))
    for path in Path(gen_dir).glob("recomp_funcs.h"):
        entries.update(int(h, 16) for h in PROTO_RE.findall(path.read_text(errors="replace")))
    return sites, entries


# "Functions" the finder made out of data (a jump table's bytes decoded as x86)
# that run on into a real function and so carry a copy of its switch. Only an
# entry checked in the disassembly goes here, with why it can never run: no
# call, jump or pointer reaches the fragment's start, and the real function's
# own copy of the switch is complete in the audit.
#
#   NBA Street V3 (STREETV3NX)
DATA_FRAGMENTS = {
    # 0x0015B432..0x0015B448 is sub_0015B3F0's jump table (0x0015B40B,
    # 0x0015B413, ...) then int3 padding; decoded as code it falls into
    # sub_0015B450 (the real owner of `jmp [edx*4+0x15B494]`, 6 of 6 arms
    # emitted). Referenced only by recomp_dispatch.c's table, never by code.
    0x0015B432: "sub_0015B3F0's jump table decoded as code (real switch: sub_0015B450, complete)",
}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("xbe")
    ap.add_argument("gen_dir")
    ap.add_argument("--report", help="write the full report here as well")
    args = ap.parse_args()

    xbe = Xbe(args.xbe)
    md = None
    if capstone:
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    else:
        print("jt_audit: capstone missing, bounds are heuristic", file=sys.stderr)
    sites, entries = scan_generated(args.gen_dir)
    if not sites:
        print("jt_audit: no switch sites in", args.gen_dir, file=sys.stderr)
        return 2

    out = []
    n_fatal = n_tail = n_heur = n_ok = n_lost = n_check = n_noise = 0
    # One jump can be lifted several times: its function plus fragments the
    # lifter split off (odd starts, recomp_stubs_unresolved.c). Report it once,
    # at its first site, with the other copies listed.
    seen = {}
    for s in sites:
        jmps = xbe.find_jmps(s["table"])
        if s["func"] is not None and len(jmps) > 1:
            after = [j for j in jmps if j >= s["func"]]
            jmps = sorted(after)[:1] or jmps[:1]
        if not jmps:
            out.append(f"  ?     {s['file']}:{s['line']} sub_{s['func'] or 0:08X} table {s['table']:08X}: "
                       f"no `jmp [r*4+table]` found in the XBE (not a plain switch)")
            continue
        jmp_va = jmps[0]
        key = (jmp_va, s["table"], frozenset(s["arms"]))
        if key in seen:
            if seen[key] is not None:
                out[seen[key]] += f"\n        same jump, also lifted in sub_{s['func'] or 0:08X} ({s['file']}:{s['line']})"
            continue
        seen[key] = None
        targets, how = true_targets(xbe, md, s["table"], jmp_va, s["byte_tab"])
        targets = [t for t in targets if t is not None]
        if "heuristic" in how:
            n_heur += 1
        # Switch arms sit next to their jump (MSVC emits the arms, then the
        # table, inside the function). A "case" far away means the decoded
        # bound belongs to some other test and the read ran into data.
        lo = (s["func"] if s["func"] is not None else jmp_va) - 0x100
        near = lambda t: lo <= t <= jmp_va + NEAR
        code = set(t for t in targets if xbe.is_code(t))
        far = sorted(t for t in code - s["arms"] if not near(t))
        missing = sorted(t for t in code - s["arms"] if near(t))
        if far:
            how += f"; bound suspect ({len(far)} far / non-code entries ignored)"
        if s["lost"]:
            n_lost += 1
        if not missing:
            n_ok += 1
            seen[key] = len(out) if far else None
            if far:
                n_noise += 1
                out.append(f"  noise {s['file']}:{s['line']} sub_{s['func'] or 0:08X} jmp {jmp_va:08X} "
                           f"table {s['table']:08X}: complete; {how}")
            continue
        fatal = [t for t in missing if t not in entries]
        tail = [t for t in missing if t in entries]
        if s["func"] in DATA_FRAGMENTS:
            # Data the function finder decoded as code: the copy of the switch
            # in it can never run. Listed, not counted (DATA_FRAGMENTS says why).
            out.append(f"  DATA  {s['file']}:{s['line']} sub_{s['func']:08X} jmp {jmp_va:08X} "
                       f"table {s['table']:08X}: {len(fatal)} unlifted case(s) in a misdecoded data "
                       f"fragment, ignored -- {DATA_FRAGMENTS[s['func']]}")
            seen[key] = len(out) - 1
            continue
        # A heuristic read can overrun into unrelated code addresses: only a
        # decoded bound makes a missing case certain.
        sure = "heuristic" not in how and not far
        tag = "FATAL" if fatal and sure else ("TAIL " if not fatal else "CHECK")
        if tag == "FATAL":
            n_fatal += 1
        elif tag == "TAIL ":
            n_tail += 1
        else:
            n_check += 1
        kind = "switch not recognised (indirect tail jmp)" if s["lost"] else \
            f"{len(s['arms'])} of {len(set(targets))} targets emitted"
        entry = (f"  {tag} {s['file']}:{s['line']} sub_{s['func'] or 0:08X} jmp {jmp_va:08X} "
                 f"table {s['table']:08X}: {kind}; {how}")
        if fatal:
            entry += "\n        not lifted entries (fail at run time): " + " ".join(f"{t:08X}" for t in fatal)
        if tail:
            entry += "\n        lifted entries (tail-called):         " + " ".join(f"{t:08X}" for t in tail)
        seen[key] = len(out)
        out.append(entry)

    head = (f"jt_audit: {len(seen)} indexed jumps ({len(sites)} lifted sites; {n_lost} not "
            f"recognised as switches): {n_ok} complete ({n_noise} with a suspect bound), "
            f"{n_fatal} FATAL, {n_tail} TAIL-only, {n_check} to check by hand; "
            f"{n_heur} bounds read heuristically")
    text = head + "\n" + "\n".join(out) + "\n"
    print(text, end="")
    if args.report:
        Path(args.report).parent.mkdir(parents=True, exist_ok=True)
        Path(args.report).write_text(text, encoding="utf-8")
    return 1 if n_fatal else 0


if __name__ == "__main__":
    sys.exit(main())
