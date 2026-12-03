import struct,sys,capstone
p=sys.argv[1]; va0=int(sys.argv[2],16); n=int(sys.argv[3])
d=open(p,'rb').read(); base=0x10000
u32=lambda o: struct.unpack_from('<I',d,o)[0]
ns=u32(0x11C); sa=u32(0x120)-base
for i in range(ns):
    fl,va,vs,ra,rs,na=struct.unpack_from('<6I',d,sa+i*56)
    if va<=va0<va+rs: off=ra+va0-va
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32)
for k,ins in enumerate(md.disasm(d[off:off+16*n],va0)):
    if k>=n: break
    print(f'{ins.address:08X} {ins.mnemonic} {ins.op_str}')
