"""家並みの形に沿って、壁際の踏み土と低い小物を地形に接地させる。"""

from collections import defaultdict
from math import ceil, cos, radians, sin
from random import Random

LABEL = 'Morning_TownFoundations'
TAG = 'EvsTownFoundations'
MATERIAL = '/Game/Evs/Art/Ground/M_EvsTownFoundations'
FOLDER = 'EVS/美術/第01章/家並み'
ROADS = ('EVS_Street_', 'EVS_Plaza_', 'EVS_Road_', 'EVS_Bridge_')


def walls(half_x, half_y, seed):
    """家の全周を分割する。各壁の中央には出入口の余白を確保する。"""
    rng = Random(seed)
    for axis, along, across in ((0,half_x,half_y),(1,half_y,half_x)):
        for outward in (-1,1):
            for first, last in ((-along,-160),(160,along)):
                if last-first < 28:
                    continue
                count = ceil((last-first)/75)
                stops = [(first+(last-first)*i/count,rng.uniform(63,112)) for i in range(count+1)]
                for (start,w0),(end,w1) in zip(stops,stops[1:]):
                    def xy(a,b):
                        return (a,outward*(across+b)) if axis==0 else (outward*(across+b),a)

                    quad = (xy(start,1),xy(end,1),xy(end,w1),xy(start,w0))
                    place = xy(rng.uniform(start,end),rng.uniform(25,min(w0,w1)*.8))
                    draw = rng.random()
                    if draw < .24:
                        item = ('HovsBeachRock', rng.uniform(.045,.105))
                    elif draw < .37:
                        item = ('CloverVarieties_02', rng.uniform(.11,.23))
                    elif draw < .52:
                        item = ('DeadLeaves_04', rng.uniform(.15,.30))
                    else:
                        item = None
                    yield quad, place, item, rng.uniform(0,360)


def surface(u):
    return ground_patch_material(u,MATERIAL,TAG,'ForestGround',188.,(.55,.44,.32),.89)


def ground_patch_material(u,path,tag,texture_name,period,color,rough):
    from ground_material import asset, save

    ed = u.MaterialEditingLibrary
    lib = u.EditorAssetLibrary
    if lib.does_asset_exist(path):
        mat = u.load_asset(path)
        if lib.get_metadata_tag(mat,tag)!='1':
            raise RuntimeError('地表の材質と同名の素材があります')
        return mat
    mat = asset(path.rsplit('/',1)[-1],u.Material,u.MaterialFactoryNew)
    mat.set_editor_property('blend_mode',u.BlendMode.BLEND_MASKED)
    mat.set_editor_property('two_sided',True)

    def node(kind,x,y,**props):
        item=ed.create_material_expression(mat,getattr(u,'MaterialExpression'+kind),x,y)
        for name,value in props.items():
            item.set_editor_property(name,value)
        return item

    def link(a,b,pin='',output=''):
        if not ed.connect_material_expressions(a,output,b,pin):
            raise RuntimeError((a.get_name(),b.get_name(),pin))

    pos=node('WorldPosition',-1100,0)
    xy=node('ComponentMask',-950,0,r=True,g=True,b=False,a=False)
    uv=node('Multiply',-800,0,const_b=1/period)
    link(pos,xy)
    link(xy,uv,'A')
    def sample(suffix,y):
        texture=u.load_asset(f'/Game/Evs/Art/Quixel/T_{texture_name}_{suffix}')
        mode='NORMAL' if suffix=='N' else 'COLOR'
        if texture.get_editor_property('virtual_texture_streaming'):
            mode='VIRTUAL_'+mode
        value=node('TextureSample',-650,y,texture=texture,sampler_type=getattr(u.MaterialSamplerType,'SAMPLERTYPE_'+mode))
        link(uv,value,'UVs')
        return value
    albedo=sample('A',0)
    normal=sample('N',270)
    shaded=node('Multiply',-385,0)
    tint=node('Constant3Vector',-650,-230,constant=u.LinearColor(*color,1.))
    link(albedo,shaded,'A','RGB')
    link(tint,shaded,'B')
    opacity=node('VertexColor',-650,710)
    dither=node('MaterialFunctionCall',-330,700)
    function=u.load_asset('/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA')
    assert function and dither.set_material_function(function)
    link(opacity,dither,'Alpha Threshold','A')
    roughness=node('Constant',-340,450,r=rough)
    for source,channel,prop in [(shaded,'','BASE_COLOR'),(normal,'RGB','NORMAL'),
                                (roughness,'','ROUGHNESS'),(dither,'','OPACITY_MASK')]:
        assert ed.connect_material_property(source,channel,getattr(u.MaterialProperty,'MP_'+prop))
    lib.set_metadata_tag(mat,tag,'1')
    ed.recompile_material(mat)
    save(mat)
    return mat


def build(u,world,actors,log,*,verify=False):
    from forest_floor import mesh_path, seat_point

    old=[actor for actor in actors if actor.get_actor_label()==LABEL or actor.actor_has_tag(TAG)]
    if old or verify:
        actor,=old
        assert actor.get_actor_label()==LABEL and actor.actor_has_tag(TAG) and not actor.get_actor_enable_collision()
        mesh,=actor.get_components_by_class(u.ProceduralMeshComponent)
        assert mesh.get_num_sections()==1 and mesh.get_material(0).get_path_name().split('.')[0]==MATERIAL
        assert all(str(comp.get_collision_profile_name())=='NoCollision'
                   for comp in actor.get_components_by_class(u.PrimitiveComponent))
        log('建物の足元を照合',actor.get_actor_label())
        return
    homes=[a for a in actors if a.get_actor_label().startswith('MorningGable_EVS_Building_') and
           str(a.get_folder_path())==FOLDER]
    assert homes
    source={a.get_actor_label():a for a in actors}
    ignore=[a for a in actors if not isinstance(a,u.LandscapeProxy) and not a.get_actor_label().startswith(ROADS)]
    ground_only=[a for a in actors if not isinstance(a,u.LandscapeProxy)]
    v=u.Vector
    origin=homes[0].get_actor_location()
    vertices,triangles,normals,coords,colors=[],[],[],[],[]
    batches=defaultdict(list)
    foundations={}

    def hit(x,y):
        value=u.SystemLibrary.line_trace_single(world,v(x,y,9200),v(x,y,-5000),
                u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
        return value.to_tuple() if value and isinstance(value.to_tuple()[9],u.LandscapeProxy) else None

    for roof in sorted(homes,key=lambda actor:actor.get_actor_label()):
        label=roof.get_actor_label().removeprefix('MorningGable_')
        wall=source[label]
        center=wall.get_actor_location()
        facing=wall.get_actor_rotation()
        scale=roof.get_actor_scale3d()
        assert (center-roof.get_actor_location()).length()<1
        assert .3<scale.x<4 and .3<scale.y<4
        sections=0
        angle=radians(facing.yaw)
        def point(pair):
            x,y=pair
            return center.x+x*cos(angle)-y*sin(angle),center.y+x*sin(angle)+y*cos(angle)
        for quad, place, item, yaw in walls(scale.x*400,scale.y*400,label):
            hits=[hit(*point(corner)) for corner in quad]
            if not all(hits):
                continue
            p=[sample[4] for sample in hits]
            if max(s.z for s in p)-min(s.z for s in p)>34:
                continue
            k=len(vertices)
            edge,diagonal=p[1]-p[0],p[2]-p[0]
            ccw=edge.x*diagonal.y-edge.y*diagonal.x>0
            winding=((0,2,1),(0,3,2)) if ccw else ((0,1,2),(0,2,3))
            for tri in winding:
                triangles.extend(k+i for i in tri)
            for j,s in enumerate(p):
                height=3.0 if j<2 else 1.8
                vertices.append(s-origin+v(0,0,height))
                normals.append(v(0,0,1))
                coords.append(u.Vector2D(s.x*.01,s.y*.01))
                colors.append(u.LinearColor(1,1,1,.98 if j<2 else 0.))
            sections+=1
            x,y=point(place)
            if item and hit(x,y):
                key,size=item
                element=u.load_asset(mesh_path(key))
                pose=seat_point(u,world,ground_only,element,key,x/100,y/100,size,yaw)
                batches[element].append(pose)
        if sections:
            foundations[label]=sections
    assert foundations and triangles
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    ss=u.get_engine_subsystem(u.SubobjectDataSubsystem)
    actor=api.spawn_actor_from_class(u.Actor,origin)
    actor.set_actor_label('Pending_'+LABEL)
    actor.set_folder_path(FOLDER)
    actor.set_actor_enable_collision(False)

    def component(kind):
        root=ss.k2_gather_subobject_data_for_instance(actor)[0]
        handle,error=ss.add_new_subobject(u.AddNewSubobjectParams(parent_handle=root,new_class=kind))
        found=u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
        if not found:
            raise RuntimeError(str(error))
        found.set_collision_profile_name('NoCollision')
        return found

    try:
        soil=component(u.ProceduralMeshComponent)
        soil.create_mesh_section_linear_color(0,vertices,triangles,normals,coords,[],[],[],colors,[],False,False)
        soil.set_material(0,surface(u))
        soil.set_editor_property('cast_shadow',False)
        for asset,placements in batches.items():
            inst=component(u.HierarchicalInstancedStaticMeshComponent)
            inst.set_static_mesh(asset)
            inst.set_cull_distances(1500,2350)
            inst.add_instances(placements,False,True,False)
            assert inst.get_instance_count()==len(placements)
        actor.set_editor_property('tags',[u.Name(TAG)])
        actor.set_actor_label(LABEL)
    except Exception:
        api.destroy_actor(actor)
        raise
    result=dict(houses=foundations, triangles=len(triangles)//3,
                props={mesh.get_name():len(poses) for mesh,poses in batches.items()})
    log('建物の足元',result)
    return result
