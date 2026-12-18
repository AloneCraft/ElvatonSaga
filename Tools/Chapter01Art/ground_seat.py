"""作り直したW1で第1章の装飾を既存の地形に接地させる。単位はcm。"""
def outcrops(u,actors,registry,log):
    import math
    from ground_chapter import read
    rows=read(registry/'modules.json')['BAR-001644']['members']
    indexed={r['label']:r for r in rows if r['mesh']=='SM_IcelandicBoulder' and r['policy']=='follow-line'}
    heights=[]
    for obj in actors:
        name=obj.get_actor_label()
        if name not in indexed:continue
        p=obj.get_actor_location()
        s=.7508*(p.x/100+921)-.6605*(p.y/100+2997.633)
        d=.6605*(p.x/100+921)+.7508*(p.y/100+2997.633)
        if not (-40<s<112 and abs(d)<25):continue
        if obj.get_actor_enable_collision() or not str(obj.get_folder_path()).startswith('EVS/美術/第01章'):
            raise RuntimeError(name)
        c,b=obj.get_actor_bounds(False)
        old=obj.get_actor_scale3d()
        # 高い岩が数個ずつまとまり、低く崩れた部分を挟む。登録時の値を参照して再適用を安定させる。
        level=.5+.5*math.sin(.36*s+.93*math.sin(.73*s))
        scale=indexed[name]['scale_mesh'][2]*(.41+.84*level**1.7)
        obj.modify()
        obj.set_actor_scale3d(u.Vector(old.x,old.y,scale))
        nc,nb=obj.get_actor_bounds(False)
        p.z+=(c.z-b.z)-(nc.z-nb.z)
        obj.set_actor_location(p,False,False)
        nc,nb=obj.get_actor_bounds(False)
        if max(abs(c.x-nc.x),abs(c.y-nc.y),abs(b.x-nb.x),abs(b.y-nb.y),abs(c.z-b.z-nc.z+nb.z))>.1:
            raise RuntimeError(('岩の位置が変化',name))
        heights.append(2*nb.z)
    if not heights:raise RuntimeError('登録した岩の列がありません')
    log('岩の列の底面と幅を保持',len(heights),'高さcm',min(heights),max(heights))

def seat(u,world,actors,log):
    from pathlib import Path
    from ground_chapter import read

    V=u.Vector
    decor={o.get_actor_label():o for o in actors if isinstance(o,u.StaticMeshActor)
           and str(o.get_folder_path()).startswith('EVS/美術/第01章')}
    ignore=[o for o in actors if not isinstance(o,u.LandscapeProxy)]
    def height(x,y):
        hit=u.SystemLibrary.line_trace_single(world,V(x,y,9000),V(x,y,-5000),
            u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
        if not hit or not isinstance(hit.to_tuple()[9],u.LandscapeProxy):
            raise RuntimeError(('地形なし',x,y))
        return hit.to_tuple()[4].z
    def shift(o,dz):
        if o.get_actor_enable_collision():
            raise RuntimeError(('当たりのある物体',o.get_actor_label()))
        p=o.get_actor_location()
        p.z+=dz
        o.modify()
        if not o.set_actor_location(p,False,False):raise RuntimeError(o.get_actor_label())
    ferry=decor['Morning_Ferry']
    p=ferry.get_actor_location()
    dz=height(p.x,p.y)-5.-p.z
    # 山崩れの大岩は背面だけ先に地形へ当たり、川底側の下面が浮いて見える。
    # 登録どおりの岩だけ、比較撮影で採用した高さに下げる。手移動した岩は保持する。
    slide_label='MQ_IcelandicBoulder_474'
    slide=decor.get(slide_label)
    if slide:
        original,=[row for row in read(Path(__file__).with_name('layout.json')) if row[0]==slide_label]
        location,rotation,scale=slide.get_actor_location(),slide.get_actor_rotation(),slide.get_actor_scale3d()
        angles=(rotation.roll,rotation.pitch,rotation.yaw)
        mesh=slide.static_mesh_component.get_editor_property('static_mesh')
        if (mesh and mesh.get_path_name()==original[5] and (location-V(*original[2])).length()<.1
                and max(abs(a-b) for a,b in zip(angles,original[3]))<.01
                and (scale-V(*original[4])).length()<.001):
            shift(slide,-130.)
            log('山崩れの大岩を130cm下げる',slide_label)
    moves=[]
    for key,o in decor.items():
        if key.startswith(('MQ_WoodenPost_','MQ_WoodenPlank_01_','Morning_Rope')) or o==ferry:
            shift(o,dz)
            continue
        if key==slide_label:
            continue
        if not key.startswith(('MQ_HovsBeachRock_','MQ_IcelandicBoulder_','MQ_FallenFirTree_','MQ_MossyLog_')):continue
        center,extent=o.get_actor_bounds(False)
        floor=height(center.x,center.y)
        base=center.z-extent.z
        # 保持している埋まりや山崩れの積み重ねを崩さず、浮いた部品だけを落とす。
        if base>floor+2:
            delta=floor-base-.25*extent.z
            shift(o,delta)
            moves.append(delta)
    log('舟・桟橋の上下移動cm',dz,'接地した岩と倒木',len(moves),'最大移動cm',min(moves,default=0))

def shore(u,actors,log):
    """既存の岸辺の白く見える草を置換し、地上の反射光を確保する。"""
    clover=u.load_asset('/Game/Evs/Art/Quixel/Plants/SM_CloverVarieties_02')
    if not clover:raise RuntimeError('クローバーがありません')
    for o in actors:
        if o.get_actor_label()=='Morning_Banks01':
            for comp in o.get_components_by_class(u.InstancedStaticMeshComponent):
                if comp.get_editor_property('static_mesh').get_name()=='SM_KikuyuGrass_01':
                    comp.modify()
                    comp.set_static_mesh(clover)
                    log('岸の草をクローバーに変更',comp.get_instance_count())
        if o.get_actor_label()=='EVS_Sun' and isinstance(o,u.DirectionalLight):
            o.modify()
            o.set_actor_rotation(u.Rotator(pitch=-29,yaw=64),False)
            log('朝の日射',o.get_actor_rotation())
        if o.get_actor_label()=='EVS_SkyLight' and isinstance(o,u.SkyLight):
            sky=o.get_component_by_class(u.SkyLightComponent)
            sky.modify()
            sky.set_mobility(u.ComponentMobility.MOVABLE)
            sky.set_intensity(2.5)
            sky.recapture_sky()
            log('天空光',sky.get_editor_property('intensity'))
