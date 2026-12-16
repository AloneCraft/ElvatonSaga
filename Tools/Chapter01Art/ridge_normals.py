"""地形の見た目だけに使う広域法線。高さは実際のLandscapeから採る。"""
from math import sqrt
import struct

N=256
STEP=1200.
X0,Y0=-220000.,-420000.

def encode(h,n):
    def z(i,j):return h[max(0,min(n-1,j))*n+max(0,min(n-1,i))]
    def channel(v):return max(0,min(255,round(127.5*(1+v))))
    data=bytearray(struct.pack('<BBBHHBHHHHBB',0,0,2,0,0,0,0,0,n,n,24,32))
    for j in range(n):
        for i in range(n):
            x=sum(w*(z(i-1,j+d)-z(i+1,j+d)) for w,d in [(1,-1),(2,0),(1,1)])/(8*STEP)
            y=sum(w*(z(i+d,j-1)-z(i+d,j+1)) for w,d in [(1,-1),(2,0),(1,1)])/(8*STEP)
            m=1/sqrt(1+x*x+y*y)
            data.extend((channel(m),channel(y*m),channel(x*m)))
    return data

def bake(u,world,lab,log):
    from ground_material import LIB,DEST
    name='T_EvsRidgeWorld_N'
    if LIB.does_asset_exist(DEST+name):raise RuntimeError('同名資産あり')
    V=u.Vector
    actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
    # 地形より上にある建物や立木を含めず、地形の高さだけを読む。
    ignore=[o for o in actors if not isinstance(o,u.LandscapeProxy) and o.get_actor_enable_collision()]
    h=[]
    missing=0
    for j in range(N):
        for i in range(N):
            x,y=X0+i*STEP,Y0+j*STEP
            hit=u.SystemLibrary.line_trace_single(world,V(x,y,150000),V(x,y,-85000),u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
            if not hit:
                missing+=1
                h.append(0.)
                continue
            if not isinstance(hit.to_tuple()[9],u.LandscapeProxy):raise RuntimeError((x,y,hit.to_tuple()[9]))
            h.append(hit.to_tuple()[4].z)
    log('高さ測定',len(h),'地図外',missing,'最小最大',min(h),max(h))
    if missing>N*N*.25:raise RuntimeError('高さの有効範囲不足')
    path=lab/(name+'.tga')
    path.write_bytes(encode(h,N))
    task=u.AssetImportTask()
    for k,v in dict(filename=str(path),destination_path=DEST.rstrip('/'),automated=True,save=False,replace_existing=False).items():task.set_editor_property(k,v)
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex=LIB.load_asset(DEST+name)
    if not tex:raise RuntimeError(name)
    tex.set_editor_property('srgb',False)
    tex.set_editor_property('compression_settings',u.TextureCompressionSettings.TC_NORMALMAP)
    tex.set_editor_property('address_x',u.TextureAddress.TA_CLAMP)
    tex.set_editor_property('address_y',u.TextureAddress.TA_CLAMP)
    return tex
