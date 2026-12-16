"""木製小物の木目と編み目を周期的な高さ場から作る。単位はメートル。"""
from pathlib import Path
import numpy as np
from PIL import Image

root=Path(__file__).resolve().parents[2]/'Work/Scratch/PaintLab/Sediment'


def surface(kind,w,h):
    rng=np.random.default_rng(3531)
    y,x=np.indices((h,w),dtype='f')
    y/=h
    x/=w
    tau=np.float32(2*np.pi)
    def noise(cols,rows,u=x,v=y):
        field=rng.standard_normal((rows,cols),dtype='f')
        i,j=np.floor(u*cols).astype('i'),np.floor(v*rows).astype('i')
        fx,fy=(u*cols-i).astype('f'),(v*rows-j).astype('f')
        fx*=fx*(3-2*fx)
        fy*=fy*(3-2*fy)
        def row(k):
            return field[k%rows,i%cols]*(1-fx)+field[k%rows,(i+1)%cols]*fx
        return row(j)*(1-fy)+row(j+1)*fy
    if kind=='Plank':
        # 2m×1m。節の周囲で木の繊維を曲げる。
        v=y+.009*noise(4,6)+.0018*noise(10,31)
        knot=np.zeros_like(v)
        for a,b in [(.22,.16),(.62,.71),(.88,.42),(.41,.94)]:
            dx=(x-a+.5)%1-.5
            dy=(y-b+.5)%1-.5
            d=(dx/.031)**2+(dy/.036)**2
            v-=dy*.93*np.exp(-d*.42)
            knot+=np.exp(-d*2.8)*(.9+.42*np.cos(np.sqrt(d)*38))
        grain=noise(12,490,x,v)
        pores=noise(90,900,x,v)
        rings=np.sin(tau*(v*70+.34*noise(5,19)))
        splits=np.maximum(0,noise(7,420,x,v)-1.42)
        fade=noise(4,32,x,v)
        mottling=noise(35,83)
        height=.062*grain+.043*pores+.052*rings-.31*splits-.20*knot+.06*mottling
        color=(123,98,74)
        value=10*grain+8*pores+7*rings-42*splits-58*knot+9*fade+6*mottling+5*noise(w,h)
    else:
        # 32cm四方の編み目。経緯の交点で上下を交互に入れ替える。
        u=x*16+.036*noise(5,7)
        v=y*26+.042*noise(8,7)
        top=np.cos(np.pi*u)*np.cos(np.pi*v)
        warp=np.sqrt(np.maximum(0,1-(((u+.5)%1-.5)/.32)**2))
        weft=np.sqrt(np.maximum(0,1-(((v+.5)%1-.5)/.48)**2))
        fibre=np.where(top>0,noise(300,11),noise(11,360))
        height=np.maximum(warp+.58*top,weft-.58*top)*.88+.04*fibre
        color=(121,88,50)
        value=46*(height-.86)+8*fibre+7*noise(16,26)+4*noise(w,h)
    rgb=np.stack([value+c for c in color],axis=2)
    a,b=[(np.roll(height,1,k)-np.roll(height,-1,k))*.5 for k in (1,0)]
    normal=np.stack((a,b,np.ones_like(a)),axis=2)
    normal/=np.linalg.norm(normal,axis=2,keepdims=True)
    for suffix,arr in [('A',rgb),('N',127.5+127.5*normal)]:
        path=root/f'T_Evs{kind}_{suffix}.tga'
        Image.fromarray(np.uint8(np.clip(arr,0,255))).save(path)
        print(path.name,path.stat().st_size)


if __name__=='__main__':
    root.mkdir(exist_ok=True,parents=True)
    surface('Plank',2048,1024)
    surface('Wicker',512,512)
