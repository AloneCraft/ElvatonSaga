"""川砂と細砂利の反復可能な色・法線。1画素0.5mm、幅1.024m。"""
from pathlib import Path
import numpy as np
from PIL import Image
import math
root=Path(__file__).resolve().parents[2]/'Work/Scratch/PaintLab/Sediment'
root.mkdir(exist_ok=True)
n=2048
rng=np.random.default_rng(2956)
def noise(size):
    # 境界をまたいで補間し、継ぎ目を消す。
    f=rng.standard_normal((size,size)).astype('f')
    a=np.arange(n)*size/n
    i=a.astype(int)
    t=(a-i).astype('f')
    t=t*t*(3-2*t)
    col=f[:,i]*(1-t)+f[:,(i+1)%size]*t
    return col[i,:]*(1-t[:,None])+col[(i+1)%size,:]*t[:,None]
def save(key):
    grain=noise(n)
    small=noise(775)
    silt=noise(14)*.5+noise(49)*.35+noise(164)*.23
    h=silt*1.3+.17*grain+.22*small
    albedo=np.stack([130+13*silt,112+11*silt,93+10*silt],axis=2)
    albedo+=(grain*18+small*11)[:,:,None]
    palette=np.array([[88,80,76],[103,103,99],[148,131,112],[177,156,128],[119,105,94],[72,70,67],[152,149,142],[194,179,151]],dtype='f')
    for count,rmin,rmax in ([(18000,1.3,4),(900,4,10)] if key=='Sand' else [(31000,1.5,5),(6300,4,12),(840,12,32)]):
        for _ in range(count):
            x,y=rng.integers(n,size=2)
            r=rng.uniform(rmin,rmax)
            b=r*rng.uniform(.46,.98)
            ang=rng.uniform(0,math.pi)
            dx=np.arange(-math.ceil(r*1.4),math.ceil(r*1.4)+1,dtype='f')
            dy=dx[:,None]
            loc=np.ix_((y+dx.astype(int))%n,(x+dx.astype(int))%n)
            c,s=math.cos(ang),math.sin(ang)
            dist=((dx*c+dy*s)/r)**2+((dy*c-dx*s)/b)**2+.08*small[loc]
            inside=np.maximum(0,1-dist)**.44
            shade=np.clip(1.42-dist,0,.52)
            dry=palette[rng.integers(len(palette))]*rng.uniform(.79,1.12)
            weight=np.minimum(inside*3,1)[:,:,None]
            rgb=dry*(.66+.35*inside[:,:,None])+grain[loc][:,:,None]*8
            albedo[loc]=albedo[loc]*(1-weight)*(1-.72*shade[:,:,None])+rgb*weight
            h[loc]=h[loc]*(1-weight[:,:,0])+weight[:,:,0]*(silt[y,x]*1.3+r*inside*.58+.08*grain[loc])
    a,b=[(np.roll(h,1,k)-np.roll(h,-1,k))*.5 for k in (1,0)]
    xyz=np.stack((a,b,np.ones_like(h)),axis=2)
    norm=xyz/np.linalg.norm(xyz,axis=2)[:,:,None]
    for suffix,arr in [('A',albedo),('N',127.5+127.5*norm)]:
        Image.fromarray(np.uint8(np.clip(arr,0,255))).save(root/f'T_Evs{key}_{suffix}.tga')
for key in ('Sand','Gravel'):save(key)
