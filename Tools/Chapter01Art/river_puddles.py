"""干上がった川に浅く残った水面を作る。寸法と座標はcm。"""

from functools import lru_cache
from math import cos, sin, tau
from random import Random
from statistics import median


LABEL = 'Morning_RiverPuddles'
TAG = 'EvsRiverPuddles'
MATERIAL = '/Game/Evs/Art/Ground/M_EvsRiverPuddles'
REGIONS = (
    ('Gravel', -80400, -310140, 1780, 1160),
    ('Woodland', -92100, -299763, 1650, 1140),
    ('Ferry', -98860, -283940, 1700, 870),
)


def basins(geometry, layers, excluded, height):
    width, count_y = geometry['size']
    ox, oy = geometry['origin']
    spacing = geometry['spacing']
    bed, damp, road = (layers[key] for key in ('Riverbed','RiverMoisture','Trail'))
    rng = Random(819690)
    angles = [(cos(i*tau/20),sin(i*tau/20)) for i in range(20)]
    for name, xc, yc, half_x, half_y in REGIONS:
        candidates = []
        for x in range(xc-half_x,xc+half_x,115):
            for y in range(yc-half_y,yc+half_y,115):
                i,j = round((x*.01-ox)/spacing),round((y*.01-oy)/spacing)
                if not (0<=i<width and 0<=j<count_y):
                    continue
                index = j*width+i
                if bed[index]<142 or road[index]>14 or excluded[index]:
                    continue
                z = height(x,y)
                if z is None:
                    continue
                ring = [height(round(x+140*c),round(y+140*s)) for c,s in angles[::2]]
                if any(v is None for v in ring):
                    continue
                rise = median(v-z for v in ring)
                if rise < -.8 or min(ring)-z < -10.0 or max(ring)-z > 37.0:
                    continue
                level = z+min(9.8,max(4.5,rise+3.8))
                if sum(v>level for v in ring)<2:
                    continue
                score = min(12,rise)+.03*damp[index]+rng.uniform(-2.2,2.2)
                candidates.append((score,x,y,z,level))
        selected = []
        for _,x,y,z,level in sorted(candidates,reverse=True):
            if any((x-a)**2+(y-b)**2<490**2 for a,b in selected):
                continue
            outline = []
            yaw = rng.uniform(-.8,.8)
            eccentricity = rng.uniform(.58,.83)
            span = rng.uniform(112,210)
            for k,(c,s) in enumerate(angles):
                theta = k*tau/len(angles)
                radius = span*(1+.13*cos(3*theta+.7)+.09*sin(7*theta+yaw))
                dx,dy = radius*(c*cos(yaw)-s*eccentricity*sin(yaw)),radius*(c*sin(yaw)+s*eccentricity*cos(yaw))
                outline.append((x+dx,y+dy))
            selected.append((x,y))
            yield name,x,y,level,level-z,outline
            if len(selected)>=3:
                break


def create_material(u):
    from ground_material import asset, save

    lib = u.EditorAssetLibrary
    ed = u.MaterialEditingLibrary
    material = None
    if lib.does_asset_exist(MATERIAL):
        material = u.load_asset(MATERIAL)
        revision = lib.get_metadata_tag(material,TAG)
        if revision=='3':
            return material
        if revision not in ('1','2'):
            raise RuntimeError('水たまりと同名の既存材質があります')
        ed.delete_all_material_expressions(material)
    else:
        material = asset('M_EvsRiverPuddles',u.Material,u.MaterialFactoryNew)
    material.set_editor_property('blend_mode',u.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('shading_model',u.MaterialShadingModel.MSM_DEFAULT_LIT)
    material.set_editor_property('translucency_lighting_mode',u.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)

    def node(kind,x,y,**values):
        item = ed.create_material_expression(material,getattr(u,'MaterialExpression'+kind),x,y)
        for key,value in values.items():
            item.set_editor_property(key,value)
        return item

    def link(source,target,pin='',output=''):
        if not ed.connect_material_expressions(source,output,target,pin):
            raise RuntimeError((source.get_name(),target.get_name(),pin))
        return target

    def prop(source,key):
        if not ed.connect_material_property(source,'',getattr(u.MaterialProperty,'MP_'+key)):
            raise RuntimeError(key)

    fresnel = node('Fresnel',-500,100,exponent=3.9,base_reflect_fraction=.027)
    base = node('Constant3Vector',-730,-340,constant=u.LinearColor(.031,.042,.038,1))
    sky = node('Constant3Vector',-520,-260,constant=u.LinearColor(.052,.071,.074,1))
    reflection = link(fresnel,node('Multiply',-260,-250),'A')
    link(sky,reflection,'B')
    prop(base,'BASE_COLOR')
    prop(reflection,'EMISSIVE_COLOR')
    prop(node('Constant',-730,-510,r=.29),'ROUGHNESS')
    prop(node('Constant',-520,-510,r=.52),'SPECULAR')

    edge = node('VertexColor',-540,370)
    view = link(fresnel,node('Multiply',-280,100,const_b=.31),'A')
    opacity = link(view,node('Add',-70,100,const_b=.30),'A')
    fade = node('DepthFade',160,200,fade_distance_default=9.5)
    weight = link(opacity,node('Multiply',-70,300),'A')
    feather = node('Power',-300,400,const_exponent=1.7)
    link(edge,feather,'Base','A')
    link(feather,weight,'B')
    link(weight,fade,'Opacity')
    prop(fade,'OPACITY')

    wave = node('Custom',-250,560,output_type=u.CustomMaterialOutputType.CMOT_FLOAT3,
                code='float2 p=WorldXY.xy*0.01; return normalize(float3(0.018*sin(12.0*p.x+3.3*p.y+0.95*Seconds),0.013*sin(9.0*p.y-4.0*p.x+0.73*Seconds),1.0));')
    names = []
    for name in ('WorldXY','Seconds'):
        item = u.CustomInput()
        item.set_editor_property('input_name',name)
        names.append(item)
    wave.set_editor_property('inputs',names)
    link(node('WorldPosition',-570,540),wave,'WorldXY')
    link(node('Time',-570,720),wave,'Seconds')
    prop(wave,'NORMAL')
    lib.set_metadata_tag(material,TAG,'3')
    ed.recompile_material(material)
    save(material)
    return material


def verify(u,actors,log,*,required=True):
    owners = [actor for actor in actors if actor.actor_has_tag(TAG) or actor.get_actor_label()==LABEL]
    if not owners and not required:
        return False
    if len(owners)!=1:
        raise RuntimeError('水たまりの配置数が一致しません')
    actor = owners[0]
    components = actor.get_components_by_class(u.ProceduralMeshComponent)
    if (actor.get_actor_label()!=LABEL or not actor.actor_has_tag(TAG)
            or actor.get_actor_enable_collision() or len(components)!=1):
        raise RuntimeError('水たまりの設定が異なります')
    comp = components[0]
    material = comp.get_material(0)
    if (str(comp.get_collision_profile_name())!='NoCollision' or comp.get_num_sections()!=1
            or not material or material.get_path_name().split('.')[0]!=MATERIAL):
        raise RuntimeError('水面の材質または当たりが異なります')
    log('川底の水たまりを再確認')
    return True


def build(u,world,actors,geometry,layers,excluded,log):
    if verify(u,actors,log,required=False):
        create_material(u)
        return
    V = u.Vector
    ignore = [actor for actor in actors if not isinstance(actor,u.LandscapeProxy)]

    @lru_cache(maxsize=None)
    def height(x,y):
        hit = u.SystemLibrary.line_trace_single(world,V(x,y,9000),V(x,y,-5000),u.TraceTypeQuery.ECC_VISIBILITY,
            True,ignore,u.DrawDebugTrace.NONE,True)
        if hit and isinstance(hit.to_tuple()[9],u.LandscapeProxy):
            return hit.to_tuple()[4].z
        return None

    spots = list(basins(geometry,layers,excluded,height))
    if len(spots)<4:
        raise RuntimeError('川底のくぼみが必要な数だけ見つかりません')
    vertices,normals,uvs,colors,triangles = [],[],[],[],[]
    for _,x,y,z,_,outline in spots:
        start = len(vertices)
        vertices.append(V(x,y,z))
        colors.append(u.LinearColor(1,1,1,1))
        count = len(outline)
        for ratio,alpha in ((.63,.99),(1.,0.)):
            for a,b in outline:
                vertices.append(V(x+(a-x)*ratio,y+(b-y)*ratio,z))
                colors.append(u.LinearColor(1,1,1,alpha))
        normals.extend([V(0,0,1)]*(1+2*count))
        uvs.extend([u.Vector2D(v.x*.01,v.y*.01) for v in vertices[start:]])
        for i in range(count):
            a,b = start+1+i,start+1+(i+1)%count
            triangles.extend((start,b,a,a,b+count,a+count,a,b,b+count))
    material = create_material(u)
    api = u.get_editor_subsystem(u.EditorActorSubsystem)
    ss = u.get_engine_subsystem(u.SubobjectDataSubsystem)
    actor = api.spawn_actor_from_class(u.Actor,V(0,0,0))
    actor.set_actor_label(LABEL)
    actor.set_folder_path('EVS/美術/第01章/川底')
    actor.set_actor_enable_collision(False)
    try:
        root = ss.k2_gather_subobject_data_for_instance(actor)[0]
        handle,error = ss.add_new_subobject(u.AddNewSubobjectParams(parent_handle=root,new_class=u.ProceduralMeshComponent))
        comp = u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
        if comp is None:
            raise RuntimeError(str(error))
        comp.set_collision_profile_name('NoCollision')
        comp.create_mesh_section_linear_color(0,vertices,triangles,normals,uvs,[],[],[],colors,[],False,False)
        comp.set_material(0,material)
        comp.set_editor_property('cast_shadow',False)
        comp.set_editor_property('translucency_sort_priority',-1)
        actor.set_editor_property('tags',[u.Name(TAG)])
    except Exception:
        api.destroy_actor(actor)
        raise
    result = [{'area':name,'x':x,'y':y,'level':z,'depth_cm':round(depth,2),
               'diameter_cm':round(2*max(((a-x)**2+(b-y)**2)**.5 for a,b in outline),1)}
              for name,x,y,z,depth,outline in spots]
    log('川底の水たまり',result)
    return result
