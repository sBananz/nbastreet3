#!/usr/bin/env python3
"""Function entries reached only through a stored pointer, found statically.

The first Switch boot died on three `[ICALL] Failed to resolve VA` targets, all
the same shape: a function that starts right after another one's `ret` (or tail
`jmp`) plus padding, whose address the game only ever *stores* --

  0x00180C50  `mov [esp+0xC], 0x180C50` in sub_00180C70 (a callback record
              handed to sub_001A9ED0); the detector folded it into the
              preceding sub_00180C30 (`ret 4; nop`), so it had no dispatch
              entry. The failed callback sent the game down its error path
              to XLaunchNewImage -> HalReturnToFirmware(2).
  0x0022559D  XPP, directly after `ret 0xC` of sub_00225422.
  0x002269B3  XPP, directly after `ret 8` of sub_00226765.

Nothing calls such an address, so the call-graph detector never sees it and only
a run reveals it -- one boot per target. This sweep finds the whole class up
front: every 32-bit immediate in the code and every aligned dword in the data
sections that points into code at a *function boundary* (preceded by ret /
ret n / jmp, optionally followed by nop/int3 padding) and is not a lifted entry
in generated/recomp_dispatch.c. Requiring the boundary keeps data that merely
looks like a code address out; the disassembler re-checks every seed again
(mid-instruction guard) before it uses it.

  fptr_seeds.py game/default.xbe generated [--seeds analysis/icall_seeds.json]

Without --seeds it only lists. With it, new entries are merged into the seed
file (entries already there, including run-observed ones, are kept).

The full list (~1 270) is too noisy to seed: round constants that happen to
land after a `ret`. --strict keeps only entries a game stores *as a callback*:
the reference is a code instruction `push imm32` or `mov dword ptr [..], imm32`
and the target opens with a function prologue (push ebp/ebx/esi/edi, push -1,
sub esp, SEH `mov eax, fs:[0]`, or an argument load from [esp+n]). That shape
is what every runtime miss had (0x001580C0: `push 0x1580C0; call 0x1A6F10`,
called every frame after the splash -- 9 408 failed ICALLs, black screen); on
NBA it leaves 22 entries, all callback registrations, and those are seeded.
A reference from a data section counts too when it is a slot of a function
pointer table -- a neighbouring dword is a lifted entry (vtables: 0x000EAE60
is in >100 of them; sixth boot, 4 FPS): 69 more C++ methods on NBA.
"""
import argparse, json, re, struct, sys
from pathlib import Path

import capstone
from capstone import x86

# XNET / XONLINE: NBA Street V3 (XDK 5849) links Xbox Live code; a sweep over
# Vol. 2's section list never looked at it.
CODE = (".text", "D3D", "D3DX", "XGRPH", "DSOUND", "XNET", "XONLINE", "XPP")
DATA = (".rdata", ".data", ".rodata")


def sections(xbe):
    base = struct.unpack_from("<I", xbe, 0x104)[0]
    n = struct.unpack_from("<I", xbe, 0x11C)[0]
    sh = struct.unpack_from("<I", xbe, 0x120)[0] - base
    out = {}
    for i in range(n):
        _, va, vs, ra, rs, name = struct.unpack_from("<IIIIII", xbe, sh + i * 56)
        nm = xbe[name - base:xbe.index(b"\0", name - base)].decode()
        out[nm] = (va, min(vs, rs), ra)
    return out


def at_boundary(xbe, off, lo):
    """Bytes before `off` end a function: ret / ret n / jmp, then 0x90/0xCC pad.
    Any int3 right before `off` is a boundary on its own: MSVC emits 0xCC only
    between functions, and after a call that never returns there is no ret at
    all (NBA Street V3 0x00248DDD: `call 0x24BD06; int3`, the movie player's
    per-frame callback -- 542 000 failed ICALLs, first boot)."""
    p = off
    if p > lo and xbe[p - 1] == 0xCC:
        return True
    while p > lo and xbe[p - 1] in (0x90, 0xCC):
        p -= 1
    return (xbe[p - 1] == 0xC3
            or (p - 3 >= lo and xbe[p - 3] == 0xC2)
            or (p - 5 >= lo and xbe[p - 5] == 0xE9)
            or (p - 2 >= lo and xbe[p - 2] == 0xEB and p < off))


def decodes(md, xbe, off, va, n=6):
    k = 0
    for ins in md.disasm(xbe[off:off + 64], va):
        if ins.mnemonic in ("int3", "hlt") and k == 0:
            return False
        k += 1
        if k >= n or ins.mnemonic.startswith(("ret", "jmp")):
            return True
    return False


# `push ecx` reserves one local (0x001AF710, a menu callback: seventh boot).
# `push dword ptr [esp + n]`: an argument forwarder (V3 0x00248DDD).
PROLOGUE = re.compile(r"^(push (ebp|ebx|ecx|esi|edi|-1)$|sub esp, |push dword ptr \[esp \+ |"
                      r"mov eax, dword ptr fs:\[0\]$|"
                      r"mov e[acd]x, dword ptr \[esp \+ )")


def strict_ok(md, xbe, code_off, tgt, site, data_dword, lifted, slot_sites=()):
    """Opens with a prologue (or is a `jmp` thunk to a lifted function), and
    is stored either by a push/mov-imm instruction or as a slot of a
    function-pointer table (a lifted entry within four dwords)."""
    loc, s_loc = code_off(tgt), code_off(site)
    if not loc:
        return False
    t = next(md.disasm(xbe[loc[0]:loc[0] + 16], tgt), None)
    if not t:
        return False
    thunk = (t.mnemonic == "jmp" and t.op_str.startswith("0x")
             and int(t.op_str, 16) in lifted)     # 0x001B6A20: jmp 0x1B1DE0
    # A slot of a table inside a code section (XPP's device-class records,
    # V3 first boot: 0x003A1C5E `xor eax, eax`, 0x003A31AE `mov ax, [..]`,
    # 0x003A2749 `mov eax, ecx`) needs no prologue when the target follows a
    # ret / ret n directly, with no padding: that is where the compiler put
    # the next function, and a table holding the address of that exact byte
    # is not a coincidence.
    in_code_table = site in slot_sites and loc and (
        xbe[loc[0] - 1] == 0xC3 or xbe[loc[0] - 3] == 0xC2)
    if in_code_table:
        return True
    if not thunk and not PROLOGUE.match("%s %s" % (t.mnemonic, t.op_str)):
        return False
    if not s_loc or site in slot_sites:
        # 0x000EAE60 sits in >100 vtables in .rdata; 0x001AF010 and
        # 0x001AEE00 in a callback table in .data (sixth boot, 4 FPS);
        # 0x001A2A50 (frontend text) in a .data record whose nearest
        # function pointer is two dwords away (seventh boot).
        return any(data_dword(site + d) in lifted for d in (-16, -12, -8, -4, 4, 8, 12, 16))
    s = next(md.disasm(xbe[s_loc[0]:s_loc[0] + 16], site), None)
    if not s:
        return False
    st = "%s %s" % (s.mnemonic, s.op_str)
    # `mov reg, imm32` too: V3 0x002CBC84 (`mov eax, 0x2CBC84`, then stored to
    # [0x447074] after a compare) -- an installed handler pair.
    return st.startswith("push 0x") or (st.startswith("mov dword ptr [")
                                        and st.endswith("0x%x" % tgt)) or         (re.match(r"^mov e[a-d]x|^mov e[sd]i", st) is not None and st.endswith(", 0x%x" % tgt))


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("xbe", type=Path)
    ap.add_argument("gen", type=Path)
    ap.add_argument("--seeds", type=Path)
    ap.add_argument("--strict", action="store_true",
                    help="only callback stores of prologue-led functions")
    ap.add_argument("--functions", type=Path,
                    default=Path(__file__).resolve().parents[2] / "xboxrecomp-streetv3nx/tools/disasm/output/functions.json",
                    help="the toolkit's disasm functions.json: a table slot inside a code section counts "
                         "only where no detected function covers it")
    a = ap.parse_args()

    xbe = a.xbe.read_bytes()
    secs = sections(xbe)
    code = [(nm, *secs[nm]) for nm in CODE if nm in secs]

    def code_off(v):
        for nm, va, size, ra in code:
            if va <= v < va + size:
                return ra + v - va, ra, nm
        return None

    disp = (a.gen / "recomp_dispatch.c").read_text()
    lifted = {int(m, 16) for m in re.findall(r"\{ 0x([0-9A-Fa-f]{8})u,", disp)}

    refs = {}  # target -> first referencing site
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    md.skipdata = True
    jt_bases = set()   # tables of `jmp [reg*4 + table]`: switch arms, not callbacks
    for nm, va, size, ra in code:
        for ins in md.disasm(xbe[ra:ra + size], va):
            if ins.id == 0:  # skipdata
                continue
            if ins.mnemonic == "jmp":
                for op in ins.operands:
                    if op.type == x86.X86_OP_MEM and op.mem.scale == 4 and op.mem.index != 0:
                        jt_bases.add(op.mem.disp & 0xFFFFFFFF)
            if ins.mnemonic.startswith(("call", "j")):
                continue  # direct branches: the detector already follows them
            for op in ins.operands:
                if op.type == x86.X86_OP_IMM and op.size == 4:
                    refs.setdefault(op.imm & 0xFFFFFFFF, ins.address)
    for nm in DATA:
        if nm not in secs:
            continue
        va, size, ra = secs[nm]
        for i in range(0, size - 3, 4):
            refs.setdefault(struct.unpack_from("<I", xbe, ra + i)[0], va + i)
    # Function-pointer tables inside code sections (XPP's at 0x003A0DD0..: V3
    # 0x003A1C5E / 0x003A31AE, first boot). Aligned dwords of a code section are
    # mostly instruction bytes, so they count only as table slots (the strict
    # neighbour rule), never as instructions.
    slot_sites = set()
    covered = []
    if a.functions.exists():
        covered = sorted((int(f["start"], 16), int(f["end"], 16))
                         for f in json.loads(a.functions.read_text(encoding="utf-8")))
    import bisect
    cstarts = [c[0] for c in covered]

    def in_function(v):
        i = bisect.bisect_right(cstarts, v) - 1
        return i >= 0 and covered[i][0] <= v < covered[i][1]

    # Every dword of a switch table (from its base while the entries stay code
    # addresses below the table, as MSVC lays them out): never a callback slot.
    jt_slots = set()
    for b in jt_bases:
        loc = code_off(b)
        if not loc:
            continue
        k = 0
        while k < 1024:
            p = loc[0] + 4 * k
            v = struct.unpack_from("<I", xbe, p)[0]
            if not (b - 0x10000 <= v < b and code_off(v)):
                break
            jt_slots.add(b + 4 * k)
            k += 1
    for nm, va, size, ra in code:
        if not covered:
            break
        for i in range((-va) & 3, size - 3, 4):
            v = struct.unpack_from("<I", xbe, ra + i)[0]
            if v not in refs and not in_function(va + i) and (va + i) not in jt_slots:
                refs[v] = va + i
                slot_sites.add(va + i)

    def data_dword(v):
        for nm, va, size, ra in code:
            if va <= v <= va + size - 4:
                return struct.unpack_from("<I", xbe, ra + v - va)[0]
        for nm in DATA:
            if nm in secs:
                va, size, ra = secs[nm]
                if va <= v <= va + size - 4:
                    return struct.unpack_from("<I", xbe, ra + v - va)[0]
        return None

    md.detail = False
    found = []
    for tgt, site in sorted(refs.items()):
        if tgt in lifted:
            continue
        loc = code_off(tgt)
        if not loc:
            continue
        off, lo, nm = loc
        if at_boundary(xbe, off, lo) and decodes(md, xbe, off, tgt):
            if a.strict and not strict_ok(md, xbe, code_off, tgt, site,
                                          data_dword, lifted, slot_sites):
                continue
            found.append((tgt, site, nm))

    for tgt, site, nm in found:
        print("  + %08X  [%s]  stored at %08X" % (tgt, nm, site))
    print("%d pointer-only entries not in the lift" % len(found))

    if a.seeds:
        seeds = json.loads(a.seeds.read_text()) if a.seeds.exists() else []
        have = {e["start"].lower() for e in seeds if isinstance(e, dict)}
        added = 0
        for tgt, site, nm in found:
            key = "0x%08X" % tgt
            if key.lower() in have:
                continue
            seeds.append({"start": key,
                          "note": "fptr_seeds%s: address stored at 0x%08X, "
                                  "function boundary in %s"
                                  % (" --strict" if a.strict else "", site, nm)})
            added += 1
        a.seeds.parent.mkdir(parents=True, exist_ok=True)
        a.seeds.write_text(json.dumps(seeds, indent=1) + "\n")
        print("seeds: %d (+%d) -> %s" % (len(seeds), added, a.seeds))


if __name__ == "__main__":
    sys.exit(main())
