"""城前に、地形と街道の高さに合わせた敷石を配置する。"""
from math import sin
from random import Random

from ground_chapter import absolute,read
from market_paving import MATERIAL as STREET_MATERIAL

LABEL = 'Morning_CastleApproach'
TAG = 'EvsCastleApproach'
MATERIAL = '/Game/Evs/Art/Ground/M_EvsCastleApproach'
FOLDER = 'EVS/美術/第01章/サイナス城'


def stones(front, half_width):
    rng=Random(165104)
    start=front+.12
    row=0
    while start<front+15:
        length=rng.uniform(.32,.62)
        distance=start-front
        width=half_width*.92-(half_width*.47)*min(1,distance/9)
        width+=.35*sin(distance*1.17)
        cross=-width-.21*(row%2)
        while cross<width:
            across=rng.uniform(.39,.84)
            x,y=start+length*.5,cross+across*.5
            chance=rng.random()
            gap=rng.uniform(.035,.075)
            bevel=rng.uniform(.032,.093)
            tint=rng.uniform(.75,1.10)
            worn=max(.09,.99-.035*distance-.44*(abs(y)/width)**3)
            if abs(y)<width and chance<worn:
                a,b=length*.5-gap*.5,across*.5-gap*.5
                outline=[(-a,-b+bevel),(-a+bevel,-b),(a-bevel,-b),(a,-b+bevel),
                         (a,b-bevel),(a-bevel,b),(-a+bevel,b),(-a,b-bevel)]
                yield x,y,outline,tint
            cross+=across
        start+=length
        row+=1


def surface(u):
    from ground_material import save
    ed=u.MaterialEditingLibrary
    library=u.EditorAssetLibrary
    material=u.load_asset(MATERIAL) if library.does_asset_exist(MATERIAL) else None
    if material:
        if library.get_metadata_tag(material,TAG)!='1':
            raise RuntimeError('城前の敷石と同名の材質があります')
        return material
    material=library.duplicate_asset(STREET_MATERIAL,MATERIAL)
    if not material:
        raise RuntimeError('城前の敷石材質を作れません')
    base=ed.get_material_property_input_node(material,u.MaterialProperty.MP_BASE_COLOR)
    material.set_editor_property('blend_mode',u.BlendMode.BLEND_OPAQUE)
    vertex=ed.create_material_expression(material,u.MaterialExpressionVertexColor,-280,2130)
    factor=ed.create_material_expression(material,u.MaterialExpressionMultiply,20,2130)
    if not base or not ed.connect_material_expressions(base,'',factor,'A'):
        raise RuntimeError('既存の敷石の色を接続できません')
    if not ed.connect_material_expressions(vertex,'',factor,'B'):
        raise RuntimeError(('城前の頂点色を接続できません',list(ed.get_material_expression_output_names(vertex))))
    if not ed.connect_material_property(factor,'',u.MaterialProperty.MP_BASE_COLOR):
        raise RuntimeError('城前の色を接続できません')
    library.set_metadata_tag(material,TAG,'1')
    ed.recompile_material(material)
    save(material)
    return material


def build(u,world,actors,registry,log,*,verify=False):
    frame=read(registry/'W1.json')['frames']['Castle']
    module=read(registry/'modules.json')['Castle']
    assert module['reference']=='BLD-001651'
    port,=[p for p in module['layout']['ports'] if p['id']=='steps']
    front,side,_=port['position_m']
    assert side==0 and port['width_m']==10
    castle,=[a for a in actors if a.get_actor_label()=='Morning_Castle']
    assert (castle.get_actor_location()-u.Vector(*(v*100 for v in frame['position_m']))).length()<.1
    origin=castle.get_actor_location()
    old=[a for a in actors if a.get_actor_label()==LABEL or a.actor_has_tag(TAG)]
    if old:
        assert len(old)==1 and old[0].get_actor_label()==LABEL and old[0].actor_has_tag(TAG)
        assert (old[0].get_actor_location()-origin).length()<.1
        assert not old[0].get_actor_enable_collision() and str(old[0].get_folder_path())==FOLDER
        comp,=old[0].get_components_by_class(u.ProceduralMeshComponent)
        assert comp.get_num_sections()==1 and comp.get_material(0).get_path_name().split('.')[0]==MATERIAL
        assert str(comp.get_collision_profile_name())=='NoCollision'
    if verify:
        if not old:
            raise RuntimeError('城前の敷石がありません')
        log('城前の敷石を再確認',old[0].get_actor_location())
        return
    # 見た目を支えるLandscapeと既存の街路のみ。石段やNPCの範囲には広げない。
    allowed=[a for a in actors if isinstance(a,u.LandscapeProxy) or
             a.get_actor_label().startswith(('EVS_Street_','EVS_Plaza_','EVS_Road_'))]
    ignore=[a for a in actors if a not in allowed]
    V=u.Vector
    def point(s,d):
        x,y=absolute(frame,(s,d))
        hit=u.SystemLibrary.line_trace_single(world,V(x*100,y*100,6200),V(x*100,y*100,-5000),
            u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
        if not hit or hit.to_tuple()[9] not in allowed:
            raise RuntimeError(('城前の地面なし',x,y))
        return hit.to_tuple()[4]
    vertices,triangles,normals,coords,colors=[],[],[],[],[]
    count=0
    for x,y,outline,shade in stones(front,port['width_m']*.5):
        ring=[point(x+dx,y+dy) for dx,dy in outline]
        if max(p.z for p in ring)-min(p.z for p in ring)>23:
            continue
        n=len(ring)
        k=len(vertices)
        for i,p in enumerate(ring):
            q=ring[(i+1)%n]
            r=ring[(i-1)%n]
            a,b=q-p,r-p
            normal=V(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x)
            normal=normal/max(normal.length(),.001)
            if normal.z<0:
                normal=-normal
            vertices.append(p-origin+V(0,0,1.1+i%3*.16))
            normals.append(normal)
            coords.append(u.Vector2D(p.x*.01,p.y*.01))
            colors.append(u.LinearColor(shade,shade*.98,shade*.925,1))
        for i in range(1,n-1):
            triangles.extend((k,k+i+1,k+i))
        count+=1
    if count<80:
        raise RuntimeError('城前の敷石の範囲が不足しています')
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    ss=u.get_engine_subsystem(u.SubobjectDataSubsystem)
    actor=api.spawn_actor_from_class(u.Actor,origin)
    actor.set_actor_label('Pending_'+LABEL)
    actor.set_folder_path(FOLDER)
    actor.set_actor_enable_collision(False)
    try:
        root=ss.k2_gather_subobject_data_for_instance(actor)[0]
        handle,error=ss.add_new_subobject(u.AddNewSubobjectParams(parent_handle=root,new_class=u.ProceduralMeshComponent))
        found=ss.k2_find_subobject_data_from_handle(handle)
        comp=u.SubobjectDataBlueprintFunctionLibrary.get_object(found)
        if not comp:
            raise RuntimeError(str(error))
        comp.set_collision_profile_name('NoCollision')
        comp.create_mesh_section_linear_color(0,vertices,triangles,normals,coords,[],[],[],colors,[],False,False)
        comp.set_material(0,surface(u))
        comp.set_editor_property('cast_shadow',False)
        actor.set_editor_property('tags',[u.Name(TAG)])
        if old and not api.destroy_actor(old[0]):
            raise RuntimeError('旧敷石を置き換えられません')
        actor.set_actor_label(LABEL)
    except Exception:
        api.destroy_actor(actor)
        raise
    log('城前の敷石',count,'三角形',len(triangles)//3)
    return dict(stones=count, triangles=len(triangles)//3)
