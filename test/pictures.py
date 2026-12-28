# turns the pictures a PC run leaves (host_present() in host_posix.c: window, and the video behind it) into PPMs
import sys,glob,os
import numpy as np
def shown(e,trc,prim):   # as the shader in nx/screen.c does
    if trc not in (16,18) and prim!=9: return e
    if trc==16: p=e**(1/78.84375); l=10000/203*(np.maximum(p-.8359375,0)/(18.8515625-18.6875*p))**(1/.1593017578125)
    elif trc==18: l=np.where(e<.5,e*e/3,(np.exp((e-.55991073)/.17883277)+.28466892)/12); l=1000/203*(l@np.array([.2627,.678,.0593]))[...,None]**.2*l
    else: l=e**2.2
    if prim==9: l=np.maximum(l@np.array([[1.6605,-.5876,-.0728],[-.1246,1.1329,-.0083],[-.0182,-.1006,1.1187]]).T,0)
    if trc in (16,18):
        x=l.max(-1,keepdims=True); s=np.maximum((x-.6)/.4,0); h=(1000/203-.6)/.4; l=np.where(s>0,l*(.6+.4*s*(1+s/h/h)/(1+s))/np.maximum(x,1e-9),l)
    return np.minimum(l,1)**(1/2.2)
for f in glob.glob(sys.argv[1]+'/*.raw'):
    b=open(f,'rb').read(); n=b.find(b'\n'); h=list(map(int,b[:n].split())); w,H=h[:2]; at=n+1
    if len(b)<at+w*H*4: os.remove(f); continue   # the run ended while it was written
    win=np.frombuffer(b,np.uint8,w*H*4,at).reshape(H,w,4); out=win[:,:,2::-1].astype(np.int32)
    if len(h)>2:
        at+=w*H*4; vw,vh,l,t,r,d,full,space,trc,prim,turned=h[2:]
        if len(b)<at+vw*vh*3//2: os.remove(f); continue
        y=np.frombuffer(b,np.uint8,vw*vh,at).reshape(vh,vw).astype(np.float32); c=np.frombuffer(b,np.uint8,vw*vh//2,at+vw*vh).reshape(vh//2,vw//2,2).astype(np.float32)-128
        y,c=(np.rot90(p,-turned) for p in (y,c)); vh,vw=y.shape
        xs=np.arange(max(l,0),min(r,w)); ys=np.arange(max(t,0),min(d,H)); px=(xs-l)*vw//(r-l); py=(ys-t)*vh//(d-t)
        y=y[py][:,px]; c=c[py//2][:,px//2]
        if not full: y=(y-16)*255/219; c=c*255/224
        kr,kb=(.2627,.0593) if space in (9,10) else (.2126,.0722) if space==1 else (.299,.114); kg=1-kr-kb; u,v=c[...,0],c[...,1]
        rgb=np.stack([y+2*(1-kr)*v, y-2*kb*(1-kb)/kg*u-2*kr*(1-kr)/kg*v, y+2*(1-kb)*u],2).clip(0,255)
        rgb=shown(rgb/255,trc,prim)*255
        box=np.s_[ys[0]:ys[-1]+1,xs[0]:xs[-1]+1]; out[box]+=(rgb*(255-win[box][...,3:].astype(np.float32))/255).astype(np.int32)
    with open(f[:-3]+'ppm','wb') as o: o.write(b'P6\n%d %d\n255\n'%(w,H)); o.write(out.clip(0,255).astype(np.uint8).tobytes())
    t=os.path.getmtime(f); os.utime(f[:-3]+'ppm',(t,t)); os.remove(f)   # keeps when it was shown
