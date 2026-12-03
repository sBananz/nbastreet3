#!/usr/bin/env python3
"""Classify the lift's empty "not detected" stubs and propose seeds (STREETV3NX).

NBA Street Vol. 2, eighteenth boot: 112 of 279 unresolved call targets were
empty stubs (`g_esp += 4; /* not detected */`) and ~85 of them were real code
reached by tail jumps -- every such jump returned at once, skipping the code
(menus that ignored A/B). This does statically what that boot found:

  for every empty stub in generated/recomp_stubs_unresolved.c
    - who reaches it: rel32/rel8 call and jmp sites in the XBE's code sections
    - where it is: inside an executable section or not
    - what it decodes as: up to 12 instructions, stopping at ret/jmp, flagging
      int3/invalid bytes (data decoded as code)
  and classifies it:
    SEED   real code: decodes cleanly to a ret/jmp, reached by a branch from a
           lifted function -> written to --seeds (unless already there)
    DATA   decodes into garbage / padding / not in code: the "callers" are
           themselves misdecoded data (left out on purpose, as Vol. 2 did)
    CHECK  anything else: read it in the disassembly

    tools/stub_seeds.py game/default.xbe generated [--seeds analysis/icall_seeds.json] [--write]

Without --write it only prints. Each seed's note says why it is one.
"""
import argparse
import json
import re
import struct
import sys
from pathlib import Path

import capstone

STUB = re.compile(r"^void sub_([0-9A-F]{8})\(void\) \{.*not detected \*/ \}$", re.M)


class Xbe:
    def __init__(self, path):
        self.d = Path(path).read_bytes()
        u32 = lambda o: struct.unpack_from("<I", self.d, o)[0]
        base = u32(0x104)
        self.secs = []
        n, sa = u32(0x11C), u32(0x120) - base
        for i in range(n):
            fl, va, vs, ra, rs, na = struct.unpack_from("<6I", self.d, sa + i * 56)
            name = self.d[na - base:na - base + 16].split(b"\0")[0].decode()
            self.secs.append((name, va, vs, ra, rs, fl))

    def sec(self, va):
        for s in self.secs:
            if s[1] <= va < s[1] + s[4]:
                return s
        return None

    def code_secs(self, names):
        return [s for s in self.secs if s[0] in names]

    def bytes_at(self, va, n):
        s = self.sec(va)
        if not s:
            return b""
        o = s[3] + va - s[1]
        return self.d[o:min(o + n, s[3] + s[4])]


def branch_sites(xbe, secs, targets):
    """rel32 call/jmp/jcc and rel8 jmp/jcc whose destination is in targets."""
    hits = {t: [] for t in targets}
    for name, va, vs, ra, rs, fl in secs:
        blob = xbe.d[ra:ra + rs]
        for k in range(len(blob) - 5):
            b = blob[k]
            if b in (0xE8, 0xE9):
                t = (va + k + 5 + struct.unpack_from("<i", blob, k + 1)[0]) & 0xFFFFFFFF
                if t in hits:
                    hits[t].append((va + k, "call" if b == 0xE8 else "jmp"))
            elif b == 0x0F and 0x80 <= blob[k + 1] <= 0x8F and k + 6 <= len(blob):
                t = (va + k + 6 + struct.unpack_from("<i", blob, k + 2)[0]) & 0xFFFFFFFF
                if t in hits:
                    hits[t].append((va + k, "jcc"))
            elif b == 0xEB or 0x70 <= b <= 0x7F:
                t = (va + k + 2 + struct.unpack_from("<b", blob, k + 1)[0]) & 0xFFFFFFFF
                if t in hits:
                    hits[t].append((va + k, "jmp8" if b == 0xEB else "jcc8"))
    return hits


def decode(xbe, md, va):
    out, ok, end = [], True, None
    for ins in md.disasm(xbe.bytes_at(va, 96), va):
        out.append(f"{ins.mnemonic} {ins.op_str}".strip())
        if ins.mnemonic in ("int3", "hlt", "(bad)") or ins.mnemonic.startswith("in") and ins.mnemonic in ("in", "ins", "insb", "insd"):
            ok = False
            break
        if ins.mnemonic in ("ret", "jmp") or ins.mnemonic.startswith("ret"):
            end = ins.mnemonic
            break
        if len(out) >= 12:
            break
    if not out:
        ok = False
    return out, ok, end


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("xbe")
    ap.add_argument("gen_dir")
    ap.add_argument("--seeds")
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--sections", default=".text,XGRPH,D3D,DSOUND,XNET,XONLINE,XPP")
    ap.add_argument("--functions", default=None,
                    help="the toolkit's tools/disasm/output/functions.json (branch sites must be real "
                         "instructions of a detected function)")
    a = ap.parse_args()

    xbe = Xbe(a.xbe)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    names = a.sections.split(",")
    text = (Path(a.gen_dir) / "recomp_stubs_unresolved.c").read_text(encoding="utf-8")
    stubs = sorted(int(m.group(1), 16) for m in STUB.finditer(text))
    hits = branch_sites(xbe, xbe.code_secs(names), set(stubs))
    # A byte that looks like a branch counts only if it is an instruction of a
    # detected function, reached by decoding that function from its start: a
    # jump table's bytes inside a function decode as jcc8 too.
    if a.functions:
        funcs = sorted((int(f["start"], 16), int(f["end"], 16))
                       for f in json.loads(Path(a.functions).read_text(encoding="utf-8")))
        starts = [f[0] for f in funcs]
        import bisect

        def genuine(site):
            i = bisect.bisect_right(starts, site) - 1
            if i < 0 or not (funcs[i][0] <= site < funcs[i][1]):
                return False
            fs, fe = funcs[i]
            for ins in md.disasm(xbe.bytes_at(fs, fe - fs), fs):
                if ins.address == site:
                    return True
                if ins.address > site:
                    return False
            return False
        hits = {t: [h for h in hs if genuine(h[0])] for t, hs in hits.items()}

    have = set()
    seeds = []
    if a.seeds and Path(a.seeds).exists():
        seeds = json.loads(Path(a.seeds).read_text(encoding="utf-8") or "[]")
        have = {int(s["start"], 16) for s in seeds}

    new = []
    counts = {"SEED": 0, "DATA": 0, "CHECK": 0}
    for va in stubs:
        s = xbe.sec(va)
        in_code = bool(s and s[0] in names)
        ins, ok, end = decode(xbe, md, va)
        refs = hits.get(va, [])
        if not in_code or not ok:
            tag = "DATA"
        elif end and refs:
            tag = "SEED"
        else:
            tag = "CHECK"
        counts[tag] += 1
        rs = " ".join(f"{k}@{r:08X}" for r, k in refs[:6]) or "no branch site"
        print(f"{tag:5} {va:08X} [{s[0] if s else '-'}] refs: {rs}")
        print(f"        {' ; '.join(ins[:8])}")
        if tag == "SEED" and va not in have:
            kinds = sorted({k for _, k in refs})
            new.append({
                "start": f"0x{va:08X}",
                "note": (f"Empty 'not detected' stub in the first lift, reached by {'/'.join(kinds)} from "
                         f"{', '.join(f'0x{r:08X}' for r, _ in refs[:4])}; decodes as code ending in {end} "
                         f"(tools/stub_seeds.py; Vol. 2 eighteenth-boot class: tail jumps that skipped code)."),
            })
    print(f"stub_seeds: {len(stubs)} empty stubs: {counts['SEED']} SEED ({len(new)} new), "
          f"{counts['DATA']} DATA, {counts['CHECK']} CHECK")
    if a.write and a.seeds and new:
        seeds.extend(new)
        Path(a.seeds).write_text(json.dumps(seeds, indent=1) + "\n", encoding="utf-8")
        print(f"stub_seeds: {len(new)} seeds added to {a.seeds}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
