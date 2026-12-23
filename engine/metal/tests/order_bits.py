import struct,sys,collections
def rd(f):
    b=open(f,"rb").read(); i=0; r=collections.OrderedDict()
    while i<len(b):
        n,=struct.unpack_from("<I",b,i); k=b[i+4:i+4+n].decode(); i+=4+n; c,=struct.unpack_from("<I",b,i); i+=4; r[k]=(b[i:i+4*c],struct.unpack_from(f"<{c}f",b,i)); i+=4*c
    return r
a,b=map(rd,sys.argv[1:3]); g=collections.OrderedDict()
for k in a:
    d=sum(a[k][0][4*i:4*i+4]!=b[k][0][4*i:4*i+4] for i in range(len(a[k][1]))); s=sum(x*x for x in a[k][1])**.5
    e=(sum((x-y)**2 for x,y in zip(a[k][1],b[k][1]))**.5)/s if s else 0
    t=" ".join(k.split()[:3]); g.setdefault(t,[]).append((d,len(a[k][1]),e))
for t,v in g.items(): print(f"{t:28s} 다른 값 {sum(x[0] for x in v):5d} / {sum(x[1] for x in v):5d}   상대 차이 최대 {max(x[2] for x in v):.1e}")
