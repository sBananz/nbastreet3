import struct,sys
p=sys.argv[1]; tgts=[int(x,16) for x in sys.argv[2:]]
d=open(p,'rb').read(); base=0x10000
u32=lambda o: struct.unpack_from('<I',d,o)[0]
n=u32(0x11C); sa=u32(0x120)-base
for i in range(n):
    fl,va,vs,ra,rs,na=struct.unpack_from('<6I',d,sa+i*56); nm=d[na-base:na-base+12].split(b'\0')[0].decode()
    if not fl&4: continue
    blob=d[ra:ra+rs]
    for k in range(len(blob)-5):
        if blob[k]==0xE8:
            t=(va+k+5+struct.unpack_from('<i',blob,k+1)[0])&0xffffffff
            if t in tgts: print(hex(t),'called from',hex(va+k),nm)
