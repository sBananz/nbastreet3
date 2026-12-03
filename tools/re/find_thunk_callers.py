import struct,sys,capstone
p=sys.argv[1]; want=[int(x) for x in sys.argv[2:]]
d=open(p,'rb').read(); base=0x10000
def u32(o): return struct.unpack_from('<I',d,o)[0]
thunk=u32(0x158)^0x5B6D40B6  # retail key
secs=[]
n=u32(0x11C); sa=u32(0x120)-base
for i in range(n):
    fl,va,vs,ra,rs,na=struct.unpack_from('<6I',d,sa+i*56); secs.append((va,vs,ra,rs,d[na-base:na-base+12].split(b'\0')[0].decode()))
def v2o(v):
    for va,vs,ra,rs,_ in secs:
        if va<=v<va+rs: return ra+v-va
slots={}
o=v2o(thunk); i=0
while True:
    x=u32(o+4*i)
    if x==0: break
    slots[x&0x7fffffff]=thunk+4*i; i+=1
print('thunk',hex(thunk),'entries',i)
for w in want:
    s=slots.get(w); print('ordinal',w,'slot',hex(s) if s else None)
    if not s: continue
    pat=b'\xff\x15'+struct.pack('<I',s)
    for va,vs,ra,rs,nm in secs:
        blob=d[ra:ra+rs]; k=blob.find(pat)
        while k>=0:
            print('  call at',hex(va+k),nm); k=blob.find(pat,k+1)
