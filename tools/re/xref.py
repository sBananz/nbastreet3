import struct,sys,capstone
p=sys.argv[1]; tgt=int(sys.argv[2],16)
d=open(p,'rb').read(); base=0x10000
u32=lambda o: struct.unpack_from('<I',d,o)[0]
n=u32(0x11C); sa=u32(0x120)-base
for i in range(n):
    fl,va,vs,ra,rs,na=struct.unpack_from('<6I',d,sa+i*56); nm=d[na-base:na-base+12].split(b'\0')[0].decode()
    blob=d[ra:ra+rs]; k=blob.find(struct.pack('<I',tgt))
    while k>=0:
        # find containing insn start: try offsets 1..3 back
        print(nm, 'ref at', hex(va+k), blob[max(0,k-3):k+4].hex()); k=blob.find(struct.pack('<I',tgt),k+1)
