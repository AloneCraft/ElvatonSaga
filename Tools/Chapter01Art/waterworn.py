"""流れで角が取れた川石。単位はm、glTFの上はY。外部ライブラリ不要。"""
from math import sin, cos, pi, sqrt, atan2, hypot
import json
import struct
from pathlib import Path


def unit(p):
    return tuple(a/sqrt(sum(b*b for b in p)) for a in p)


def surface(k,depth=4):
    # 正八面体の辺を共有して分割。極点に隙間ができないようにする。
    points=[(1,0,0),(0,0,1),(-1,0,0),(0,0,-1),(0,1,0),(0,-1,0)]
    triangles=[t for i in range(4) for t in [(4,(i+1)%4,i),(5,i,(i+1)%4)]]
    for _ in range(depth):
        edges={}
        def midpoint(i,j):
            key=tuple(sorted((i,j)))
            if key not in edges:
                edges[key]=len(points)
                points.append(unit(tuple(a+b for a,b in zip(points[i],points[j]))))
            return edges[key]
        finer=[]
        for i,j,l in triangles:
            a,b,c=midpoint(i,j),midpoint(j,l),midpoint(l,i)
            finer.extend(((i,a,c),(a,j,b),(c,b,l),(a,b,c)))
        triangles=finer
    coords=[]
    for x,y,z in points:
        q=1/(abs(x)**(2.5+k*.36)+abs(y)**(2.5+k*.36)+abs(z)**(2.5+k*.36))**(1/(2.5+k*.36))
        grain=.021*sin(6*x+4*z+k)*cos(3*y+2*k)+.009*sin(10*y+7*z)*cos(9*x-k)+.004*sin(19*z+17*x+3*y)
        r=q*(1+grain+.056*sin(3*z+k*2)*cos(x*2+.4))
        coords.append((.5*x*r, (.19+.047*k)*y*r+.034*x*z+.024*x,(.41-.044*k)*z*r*(1+.14*x)))
    normals=[[0.,0.,0.] for _ in coords]
    for t in triangles:
        a,b,c=[coords[i] for i in t]
        v,w=[tuple(j-i for i,j in zip(a,p)) for p in (b,c)]
        cross=[v[j]*w[l]-v[l]*w[j] for j,l in ((1,2),(2,0),(0,1))]
        if sum(i*j for i,j in zip(a,cross))<=0:raise ValueError(t)
        for idx in t:
            for i in range(3):
                normals[idx][i]+=cross[i]
    # 上面から側面まで角度に応じて展開。特異点は埋まる底の頂点に限定する。
    uv=[]
    for x,y,z in points:
        t=hypot(x,z)
        radius=.215*atan2(t,y)
        f=radius/t if t else 0.
        uv.append((.46+k*.035+x*f,.51+z*f*.88))
    return coords,list(map(unit,normals)),uv,triangles


def write_glb(path,pos,norm,uv,tri):
    binary=bytearray()
    views=[]
    fields=[]
    for data,dim,ty in [(pos,3,'f'),(norm,3,'f'),(uv,2,'f'),([(i,) for t in tri for i in t],1,'H')]:
        raw=b''.join(struct.pack('<'+str(dim)+ty,*p) for p in data)
        fields.append(dict(bufferView=len(views),componentType=5126 if ty=='f' else 5123,
                           count=len(data),type={3:'VEC3',2:'VEC2',1:'SCALAR'}[dim]))
        views.append(dict(buffer=0,byteOffset=len(binary),byteLength=len(raw)))
        binary.extend(raw)
    fields[0].update(min=list(map(min,zip(*pos))),max=list(map(max,zip(*pos))))
    doc=dict(asset=dict(version='2.0'),scene=0,scenes=[dict(nodes=[0])],
             nodes=[dict(mesh=0,name=path.stem)],buffers=[dict(byteLength=len(binary))],
             materials=[dict(name="RiverStone")],bufferViews=views,accessors=fields,meshes=[dict(name=path.stem,primitives=[
                dict(attributes=dict(POSITION=0,NORMAL=1,TEXCOORD_0=2),indices=3,material=0)])])
    meta=json.dumps(doc,separators=(',',':')).encode()
    meta+=b' '*(-len(meta)%4)
    path.write_bytes(struct.pack('<4sIII4s',b'glTF',2,28+len(meta)+len(binary),len(meta),b'JSON')+
                     meta+struct.pack('<I4s',len(binary),b'BIN\0')+binary)
    print(path.name,len(tri),len(pos),path.stat().st_size)


def write(path,k,depth=4):
    write_glb(path,*surface(k,depth))


if __name__=='__main__':
    folder=Path(__file__).resolve().parents[2]/'Work/Scratch/PaintLab/Sediment'
    for i in range(3):
        write(folder/f'SM_EvsWaterworn_v2_{i}.glb',i)
    write(folder/'SM_EvsGrit_0.glb',1,1)
