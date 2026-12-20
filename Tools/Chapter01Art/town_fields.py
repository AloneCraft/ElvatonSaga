"""既存の地形に接地する村外れの畑と水田。寸法はcm。"""
from functools import lru_cache
from hashlib import sha256
import json
from math import cos, hypot, sin, tau
from random import Random
import re
from statistics import median

TAG='EvsVillageFields'
GEOMETRY_TAG='EvsFieldGeometry_'
PARTS=(('Dry',-101900,-287000,640,440),('Rice',-100370,-287410,590,420))
SOIL='/Game/Evs/Art/Ground/M_EvsFieldSoil'
MUD='/Game/Evs/Art/Ground/M_EvsPaddySoil'
LEAF='/Game/Evs/Art/Ground/M_EvsFieldLeaves'
WATER='/Game/Evs/Art/Ground/M_EvsPaddyWater'


def field_plots(profile=None):
    """保存済みの区画設定を検証し、従来の第1章の設定にも対応する。"""
    if profile is None:
        return [(name, name, x, y, hx, hy, 440+i, 62 if name=='Rice' else 104, 48 if name=='Rice' else 78)
                for i,(name,x,y,hx,hy) in enumerate(PARTS)]
    if not re.fullmatch(r'TWN-[0-9]+', profile['townId']):
        raise ValueError('畑に町IDを指定してください')
    plots = []
    names = set()
    for plot in profile['plots']:
        name, kind = plot['id'], plot['kind']
        if not re.fullmatch(r'[A-Za-z0-9_]+', name) or name.casefold() in names or kind not in ('Dry','Rice'):
            raise ValueError(f'畑の区画IDまたは種類が不正です {name}')
        x,y = plot['centerCm']
        hx,hy = plot['halfCm']
        seed = plot['seed']
        row = plot.get('rowCm',62 if kind=='Rice' else 104)
        plant = plot.get('plantCm',48 if kind=='Rice' else 78)
        if any(type(value) is not int for value in (x,y,hx,hy,seed,row,plant)) or min(hx,hy)<150 or min(row,plant)<=0:
            raise ValueError(f'畑の寸法・間隔を確認してください {name}')
        names.add(name.casefold())
        if any(abs(x-a)<hx+ax and abs(y-b)<hy+ay for _,_,a,b,ax,ay,*_ in plots):
            raise ValueError(f'畑の区画が重なります {name}')
        plots.append((name,kind,x,y,hx,hy,seed,row,plant))
    if not plots:
        raise ValueError('畑の区画を一つ以上指定してください')
    return plots


def field_owner(profile):
    suffix = '' if profile is None else '_'+profile['townId']
    return TAG+suffix, 'Morning_VillageField'+suffix+'_'


def field_reservations(profile):
    return [(x/100, y/100, hx/100+2, hy/100+2) for _,_,x,y,hx,hy,*_ in field_plots(profile)]


def crop_material(u):
    from ground_material import asset, save
    mat=asset('M_EvsFieldLeaves',u.Material,u.MaterialFactoryNew)
    lib,ed=u.EditorAssetLibrary,u.MaterialEditingLibrary
    if lib.get_metadata_tag(mat,TAG)=='2':
        return mat
    ed.delete_all_material_expressions(mat)
    mat.set_editor_property('two_sided',True)
    mat.set_editor_property('shading_model',u.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    color=ed.create_material_expression(mat,u.MaterialExpressionVertexColor,-280,20)
    rough=ed.create_material_expression(mat,u.MaterialExpressionConstant,-210,260)
    rough.set_editor_property('r',.72)
    assert ed.connect_material_property(color,'',u.MaterialProperty.MP_BASE_COLOR)
    assert ed.connect_material_property(rough,'',u.MaterialProperty.MP_ROUGHNESS)
    assert ed.connect_material_property(color,'',u.MaterialProperty.MP_SUBSURFACE_COLOR)
    lib.set_metadata_tag(mat,TAG,'2')
    ed.recompile_material(mat)
    save(mat)
    return mat


def paddy_material(u):
    """浅い田の水。地面の色が透け、深い場所と浅い縁で透明度が変わる。"""
    from ground_material import asset, save

    tools=u.MaterialEditingLibrary
    assets=u.EditorAssetLibrary
    if assets.does_asset_exist(WATER):
        mat=u.load_asset(WATER)
        revision=assets.get_metadata_tag(mat,TAG)
        if revision=='3':
            return mat
        if revision not in ('1','2'):
            raise RuntimeError('水田の材質と同名のアセットがあります')
        tools.delete_all_material_expressions(mat)
    else:
        mat=asset('M_EvsPaddyWater',u.Material,u.MaterialFactoryNew)
    mat.set_editor_property('blend_mode',u.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property('shading_model',u.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property('translucency_lighting_mode',u.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)

    def node(kind,x,y,**settings):
        value=tools.create_material_expression(mat,getattr(u,'MaterialExpression'+kind),x,y)
        for name,data in settings.items():
            value.set_editor_property(name,data)
        return value

    def output(value,key):
        assert tools.connect_material_property(value,'',getattr(u.MaterialProperty,'MP_'+key)),key

    output(node('Constant3Vector',-480,0,constant=u.LinearColor(.018,.031,.024,1.)),'BASE_COLOR')
    output(node('Constant',-480,220,r=.42),'ROUGHNESS')
    output(node('Constant',-480,360,r=.19),'SPECULAR')
    vertex=node('VertexColor',-800,520)
    clarity=node('Multiply',-520,530,const_b=.71)
    assert tools.connect_material_expressions(vertex,'A',clarity,'A')
    output(clarity,'OPACITY')
    wave=node('Custom',-310,760,output_type=u.CustomMaterialOutputType.CMOT_FLOAT3,
              code='float2 p=Position.xy*0.01; return normalize(float3(0.006*sin(9*p.x+4*p.y+Seconds),0.004*sin(11*p.y-2*p.x+0.7*Seconds),1));')
    inputs=[]
    for name in ('Position','Seconds'):
        value=u.CustomInput()
        value.set_editor_property('input_name',name)
        inputs.append(value)
    wave.set_editor_property('inputs',inputs)
    assert tools.connect_material_expressions(node('WorldPosition',-810,720),'',wave,'Position')
    assert tools.connect_material_expressions(node('Time',-810,870),'',wave,'Seconds')
    output(wave,'NORMAL')

    tools.recompile_material(mat)
    assets.set_metadata_tag(mat,TAG,'3')
    save(mat)
    return mat


def suppress_meadow(geometry,layers,excluded,profile=None):
    """畦の内側だけ、草地の自動生成値を下げる。手塗りは後段で合成する。"""
    width,height=geometry['size']
    ox,oy=geometry['origin']
    step=geometry['spacing']
    grass=bytearray(layers['Meadow'])
    for _,_,x,y,hx,hy,*_ in field_plots(profile):
        for row in range(height):
            if abs(100*(oy+step*row)-y)>=hy-62:
                continue
            for col in range(width):
                idx=row*width+col
                if (abs(100*(ox+step*col)-x)<hx-62 and not excluded[idx] and
                        layers['Trail'][idx]<8 and layers['Riverbed'][idx]<10):
                    grass[idx]=0
    return dict(layers,Meadow=bytes(grass))


def owned_actors(actors,profile=None):
    tag,prefix = field_owner(profile)
    other_town = prefix+'TWN-'
    return [a for a in actors if a.actor_has_tag(tag) or
            (a.get_actor_label().startswith(prefix) and (profile is not None or not a.get_actor_label().startswith(other_town)))]


def field_geometry_tag(u, actor, component):
    """移動や形状変更があった畑を再生成で上書きしない。"""
    anchor = (actor.get_actor_location().to_tuple(), actor.get_actor_rotation().to_tuple(),
              actor.get_actor_scale3d().to_tuple(), component.get_world_location().to_tuple(),
              component.get_world_rotation().to_tuple(), component.get_world_scale().to_tuple())
    digest = sha256(json.dumps(anchor).encode('ascii'))
    for index in range(component.get_num_sections()):
        vertices, faces, normals, uv, _ = u.ProceduralMeshLibrary.get_section_from_procedural_mesh(component, index)
        for vectors in vertices,normals,uv:
            digest.update(json.dumps([vector.to_tuple() for vector in vectors],separators=(',',':')).encode('ascii'))
        digest.update(json.dumps(list(faces),separators=(',',':')).encode('ascii'))
    return GEOMETRY_TAG + digest.hexdigest()


def verify(u,actors,profile=None):
    fields=owned_actors(actors,profile)
    specs=field_plots(profile)
    tag,prefix=field_owner(profile)
    if len(fields)!=len(specs):
        raise RuntimeError('畑と水田の配置数が不一致です')
    for name,kind,x,y,*_ in specs:
        actor,=[a for a in fields if a.get_actor_label()==prefix+name]
        v=actor.get_actor_location()
        component,=actor.get_components_by_class(u.ProceduralMeshComponent)
        expected=(MUD,LEAF,WATER) if kind=='Rice' else (SOIL,LEAF)
        materials=tuple(component.get_material(i).get_path_name().split('.')[0] for i in range(component.get_num_sections()))
        if (not actor.actor_has_tag(tag) or abs(v.x-x)>1 or abs(v.y-y)>1 or
                actor.get_actor_enable_collision() or component.get_collision_profile_name()!=u.Name('NoCollision') or
                materials!=expected):
            raise RuntimeError('畑と水田の位置・材質・当たりが不一致です '+name)
        if profile is not None and not actor.actor_has_tag(field_geometry_tag(u,actor,component)):
            raise RuntimeError('手修正された畑のため再生成を停止しました '+name)


def build(u,world,actors,geometry,layers,excluded,profile=None,*,replacing=()):
    from town_foundations import ground_patch_material

    v=u.Vector
    landscape=[a for a in actors if isinstance(a,u.LandscapeProxy)]
    ignore=[a for a in actors if a not in landscape]
    if set(owned_actors(actors,profile)) != set(replacing):
        raise RuntimeError('村の畑の既存配置があります')
    w,h=geometry['size']
    ox,oy=geometry['origin']
    step=geometry['spacing']

    def allowed(x,y):
        i,j=round((x/100-ox)/step),round((y/100-oy)/step)
        if not (0<=i<w and 0<=j<h):
            return False
        k=j*w+i
        return not excluded[k] and layers['Riverbed'][k]<10 and layers['Trail'][k]<8

    @lru_cache
    def floor(x,y):
        answer=u.SystemLibrary.line_trace_single(world,v(x,y,9000),v(x,y,-5000),
            u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
        assert answer and answer.to_tuple()[9] in landscape,(x,y)
        return answer.to_tuple()[4].z

    specs=[]
    for name,kind,x,y,hx,hy,seed,row,plant in field_plots(profile):
        probes=[(x-hx+2*hx*i/14,y-hy+2*hy*j/10) for i in range(15) for j in range(11)]
        if not all(allowed(*point) for point in probes):
            raise RuntimeError('畑の区画が道・川底・配置除外範囲に重なります '+name)
        heights=[floor(*point) for point in probes]
        relief=max(heights)-min(heights)
        if relief>=30:
            raise RuntimeError('畑の区画の高低差が30cm以上あります '+name)
        specs.append((name,kind,x,y,hx,hy,seed,row,plant,relief))

    dry=ground_patch_material(u,SOIL,TAG,'ForestGround',145.,(.53,.37,.24),.91)
    wet=ground_patch_material(u,MUD,TAG,'HeavyMud',165.,(.55,.48,.40),.68)
    leaf=crop_material(u)
    water=paddy_material(u)
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    subs=u.get_engine_subsystem(u.SubobjectDataSubsystem)
    reports=[]
    tag,prefix=field_owner(profile)
    for name,kind,x,y,hx,hy,seed,row,plant,relief in specs:
        rice=kind=='Rice'
        root_z=floor(x,y)
        actor=api.spawn_actor_from_class(u.Actor,v(x,y,root_z))
        actor.set_actor_label(prefix+name)
        folder='第01章' if profile is None else profile['townId']
        actor.set_folder_path('EVS/美術/'+folder+'/畑と水田')
        actor.set_editor_property('tags',[u.Name(tag)])
        actor.set_actor_enable_collision(False)
        parent=subs.k2_gather_subobject_data_for_instance(actor)[0]
        handle,error=subs.add_new_subobject(u.AddNewSubobjectParams(parent_handle=parent,new_class=u.ProceduralMeshComponent))
        component=u.SubobjectDataBlueprintFunctionLibrary.get_object(subs.k2_find_subobject_data_from_handle(handle))
        assert component,str(error)
        component.set_collision_profile_name('NoCollision')

        def section(slot,vertices,indices,colors,material,normals=None):
            if normals is None:
                normals=[v(0,0,1)]*len(vertices)
            uv=[u.Vector2D(p.x*.01,p.y*.01) for p in vertices]
            component.create_mesh_section_linear_color(slot,vertices,indices,normals,uv,[],[],[],colors,[],False,False)
            component.set_material(slot,material)

        nx,ny=32,24
        soil_vertices,soil_colors,indices=[],[],[]
        levels=[]
        for j in range(ny+1):
            for i in range(nx+1):
                a,b=-hx+2*hx*i/nx,-hy+2*hy*j/ny
                border=min(hx-abs(a),hy-abs(b))
                z=floor(x+a,y+b)-root_z
                bank=max(0,1-abs(border-53)/48)*(23 if rice else 5)
                furrow=(3+6*cos(tau*b/104.)) if not rice else 0
                soil_vertices.append(v(a,b,z+3+bank+furrow))
                soil_colors.append(u.LinearColor(1,1,1,max(0,min(1,border/57))))
                if border>100:
                    levels.append(z)
                if i<nx and j<ny:
                    n=j*(nx+1)+i
                    indices.extend((n,n+nx+2,n+1,n,n+nx+1,n+nx+2))
        section(0,soil_vertices,indices,soil_colors,wet if rice else dry)

        rng=Random(seed)
        leaves,leaf_indices,leaf_colors,leaf_normals=[],[],[],[]
        rows=range(-hy+75,hy-65,row)
        count=0
        for b in rows:
            for a in range(-hx+72,hx-70,plant):
                if rng.random() < (.10 if rice else .07):
                    continue
                px,py=a+rng.uniform(-9,9),b+rng.uniform(-8,8)
                ground=floor(x+px,y+py)-root_z+5
                count+=1
                for blade in range(7 if rice else 4):
                    phase=tau*(blade/7+rng.uniform(-.095,.095)) if rice else rng.uniform(0,tau)
                    c,s=cos(phase),sin(phase)
                    height=rng.uniform(20,41) if rice else rng.uniform(18,33)
                    reach=rng.uniform(10,24) if rice else rng.uniform(16,26)
                    half=rng.uniform(.45,.86) if rice else rng.uniform(2.5,4.3)
                    shade=rng.uniform(.75,1.12)
                    base=len(leaves)
                    for t,width in ((0.,.39),(.23,.84),(.49,1.),(.76,.64),(1.,.04)):
                        a0=px+c*reach*t*t
                        b0=py+s*reach*t*t
                        z=ground+height*(1.76*t-.76*t*t)
                        for side in (-1,0,1):
                            leaves.append(v(a0-side*s*half*width,b0+side*c*half*width,z))
                            horizontal,up=1.-.66*t,.27+.62*t
                            across=side*.36*width
                            length=hypot(horizontal,up)
                            leaf_normals.append(v((-c*horizontal-s*across)/length,
                                                  (-s*horizontal+c*across)/length,up/length))
                            vein=1.10 if side==0 else .86
                            leaf_colors.append(u.LinearColor((.028*shade+.034*t)*vein,
                                                             (.083*shade+.075*t)*vein,
                                                             .012+.011*t,1.))
                    for q in range(0,12,3):
                        for side in (0,1):
                            n=base+q+side
                            leaf_indices.extend((n,n+3,n+1,n+1,n+3,n+4))
        section(1,leaves,leaf_indices,leaf_colors,leaf,leaf_normals)

        flooded=0
        if rice:
            water_z=min(median(levels)+7,min(levels)+19)
            sheet,faces,colors=[],[],[]
            for j in range(ny+1):
                for i in range(nx+1):
                    a,b=-hx+2*hx*i/nx,-hy+2*hy*j/ny
                    z=floor(x+a,y+b)-root_z
                    depth=water_z-z-3
                    margin=min(hx-abs(a),hy-abs(b))
                    opacity=max(0,min(1,depth/8))*max(0,min(1,(margin-77)/65))
                    sheet.append(v(a,b,water_z))
                    colors.append(u.LinearColor(1,1,1,opacity))
                    if i<nx and j<ny and depth>-4 and margin>60:
                        n=j*(nx+1)+i
                        faces.extend((n,n+nx+2,n+1,n,n+nx+1,n+nx+2))
            if faces and any(color.a>.2 for color in colors):
                section(2,sheet,faces,colors,water)
                flooded=len(faces)//3
            assert flooded, '水田に浅く水の残る範囲がありません'
        reports.append(dict(plot=name,center_cm=[x,y,root_z],half_cm=[hx,hy],relief_cm=relief,
                            crops=count,triangles=(len(leaf_indices)+len(indices))//3+flooded,
                            water_triangles=flooded))
        if profile is not None:
            actor.set_editor_property('tags',[u.Name(tag),u.Name(field_geometry_tag(u,actor,component))])
    return reports
