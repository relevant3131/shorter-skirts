"""Positions, weights and texture coordinates of a loose .zdd (RSC8), and positions written back. Layout: vicerpf docs/FORMAT.md, Models."""
import struct,numpy as np
AX={0:(2,1,0),1:(2,0,1),2:(0,1,2)}           # which axis the fields A, B, C hold
FIN={0x26:('<i2',2),0x10:('<f4',2)}
class Zdd:
    def __init__(s,b):
        assert b[:4]==b'RSC8';a,c=struct.unpack_from('<II',b,8);s.virt=a&0x7FFFFFF0;s.phys=c&0xFFFFFFF0;s.head=bytes(b[:16]);s.d=bytearray(b[16:]);assert len(s.d)==s.virt+s.phys,(len(s.d),s.virt,s.phys)
        s.geos=s.find()
    def u(s,o,f='<I'): return struct.unpack_from(f,s.d,o)[0]
    def p(s,o):
        q=s.u(o,'<Q');h=q>>28<<28
        if h==0x50000000 and q-h<s.virt: return q-h
        if h==0x60000000 and q-h<s.phys: return s.virt+q-h
    def find(s):
        """every (level, model, geometry) as the vertex data's place in the physical block"""
        out=[];seen=set()
        for o in range(0,s.virt-0x70,16):
            for lv in range(4):
                L=s.p(o+0x50+8*lv)
                if L is None or L>=s.virt-16: break
                n=s.u(L+8,'<H');ms=s.p(L)
                if ms is None or not 0<n<64 or ms+8*n>s.virt: break
                got=[]
                for i in range(n):
                    m=s.p(ms+8*i)
                    if m is None or m+0x38>s.virt: break
                    gp,gn=s.p(m+8),s.u(m+0x10,'<H')
                    if gp is None or not 0<gn<200 or s.u(m+0x36,'<H')!=gn: break
                    for k in range(gn):
                        g=s.p(gp+8*k);vb=g is not None and g+0x48<s.virt and s.p(g+8)
                        if not vb or vb+0x48>s.virt: got=None;break
                        vd,dc=s.p(vb+0x18),s.p(vb+0x40)
                        if vd is None or vd<s.virt or dc is None or dc+0x138>s.virt: got=None;break
                        got.append((lv,i,k,g,vb,vd,dc,m))
                    if got is None: break
                else:
                    for x in got:
                        if x[5] not in seen: seen.add(x[5]);out.append(x)
                    continue
                break
        return out
    def slot(s,dc,k): return s.u(dc+4*k),s.d[dc+0xD0+k],s.d[dc+0x104+k]
    def count(s,g):
        _,_,_,_,vb,vd,dc,_=g;st,sz,_=s.slot(dc,0);ends=[s.slot(dc,k)[0] for k in range(1,52) if s.slot(dc,k)[1]]
        return s.u(dc+0x138)>>10
    def positions(s,g):
        _,_,_,_,vb,vd,dc,_=g;st,sz,ty=s.slot(dc,0);n=s.count(g)
        if (sz,ty)==(12,6): return np.frombuffer(s.d,'<f4',3*n,vd+st).reshape(-1,3).astype(float)
        assert (sz,ty)==(8,0x10),(sz,ty)
        q=np.frombuffer(s.d,'<u8',n,vd+st);f=np.stack([(q>>np.uint64(8))&np.uint64(0xFFFFFF),((q>>np.uint64(32))&np.uint64(0xFFFF))<<np.uint64(8)|(q&np.uint64(255)),q>>np.uint64(48)],1).astype(float)
        o=np.frombuffer(s.d,'<f4',3,vd+0x60);k=np.frombuffer(s.d,'<f4',3,vd+0x70);v=np.empty((n,3));ax=AX[s.u(vd+0x6C)]
        for i in range(3): v[:,ax[i]]=f[:,i]*k[i]+o[i]
        return v
    def put(s,g,v):
        """new positions, inside the old box: the quantizing and every bound stay as they are"""
        _,_,_,_,vb,vd,dc,_=g;st,sz,ty=s.slot(dc,0);n=len(v)
        if (sz,ty)==(12,6): s.d[vd+st:vd+st+12*n]=v.astype('<f4').tobytes();return
        o=np.frombuffer(s.d,'<f4',3,vd+0x60).astype(float);k=np.frombuffer(s.d,'<f4',3,vd+0x70).astype(float);ax=AX[s.u(vd+0x6C)];mx=(2**24-1,2**24-1,65535);f=[]
        for i in range(3):
            r=np.round((v[:,ax[i]]-o[i])/k[i]) if k[i] else np.zeros(n);assert not k[i] or r.min()*k[i]>=-.008 and (r.max()-mx[i])*k[i]<=.008,('outside',i,r.min()*k[i],(r.max()-mx[i])*k[i]);f.append(np.clip(r,0,mx[i]).astype('u8'))
        q=f[0]<<np.uint64(8)|(f[1]>>np.uint64(8))<<np.uint64(32)|f[1]&np.uint64(255)|f[2]<<np.uint64(48);s.d[vd+st:vd+st+8*n]=q.astype('<u8').tobytes()
    def uv(s,g,k=0):
        _,_,_,_,vb,vd,dc,_=g;st,sz,ty=s.slot(dc,28+k)
        if not sz: return None
        t,c=FIN[ty];a=np.frombuffer(s.d,t,c*s.count(g),vd+st).reshape(-1,2).astype(float);return a/8192 if ty==0x26 else a
    def bytes(s): return s.head+bytes(s.d)
