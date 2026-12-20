"""章の見せ場に地形ペイントを参照する小さな群落と小石の帯を作る。"""
from bank_vegetation import BEECH_ASSET_ROOT,BEECH_TREES,beech_clear_of_bank_camera,fit_tree,form,reshape
import math
import random
from collections import Counter,defaultdict
from ground_chapter import absolute,read


def bank_tree_turn(key, x, y):
    # 林縁の個体を座標で識別し、枝が通常カメラの正面を覆う向きを避ける。
    if key.endswith('/SM_EuropeanHornbeam_Forest_06') and math.hypot(x + 919.448, y + 2981.740) < .04:
        return 235.
    return 0.


def verify_beech(u,actors,log):
    owner,=[actor for actor in actors if actor.get_actor_label()=='Morning_MeadowAndShingle']
    if owner.get_actor_enable_collision():raise RuntimeError('林縁に装飾の当たりがあります')
    counts=Counter()
    for component in owner.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent):
        mesh=component.get_editor_property('static_mesh')
        name=mesh.get_name()
        beech=name in BEECH_TREES.values()
        if not beech and name not in BEECH_TREES:continue
        if str(component.get_collision_profile_name())!='NoCollision':
            raise RuntimeError('樹木の当たりが変わりました '+name)
        if beech and mesh.get_path_name().split('.',1)[0]!=BEECH_ASSET_ROOT+name:
            raise RuntimeError('旧素材を参照しています '+name)
        for index in range(component.get_instance_count()):
            p=component.get_instance_transform(index,True).translation
            if beech_clear_of_bank_camera(p.x/100,p.y/100)!=beech:
                raise RuntimeError('林縁の樹木の選択が異なります '+name)
            counts[name]+=1
    log('林縁の樹木の再照合',sum(counts.values()),dict(counts))


def grouped(geo,layers,registry,riparian=False,fines=False,graded=False,patches=False,*,plants=None):
    rng=random.Random(31912)
    frames=read(registry/'W1.json')['frames']
    modules=read(registry/'modules.json')
    plant_layers=layers if plants is None else plants
    def sample(x,y,layer,weights):
        col,row=[round((a-o)/geo['spacing']) for a,o in zip((x,y),geo['origin'])]
        w,h=geo['size']
        return weights[layer][row*w+col]/255 if 0<=col<w and 0<=row<h else 0
    def weight(x,y,layer):
        return sample(x,y,layer,layers)
    def plant_weight(x,y,layer):
        return sample(x,y,layer,plant_layers)
    def occupied(x,y):
        for name in ('Boat','Dock'):
            frame=frames[name]
            a,b=frame['position_m'][:2]
            r=math.radians(frame['yaw_deg'])
            u=(x-a)*math.cos(r)+(y-b)*math.sin(r)
            v=(y-b)*math.cos(r)-(x-a)*math.sin(r)
            (x0,y0),(x1,y1)=modules[name]['layout']['exclude_plants_xy_m']
            if x0-.12<u<x1+.12 and y0-.12<v<y1+.12:return True
        return False
    # 冒頭カメラの移動区間のすぐ下では葉先を抑え、レンズの前に空間を残す。
    first=read(registry.parent/'morning_shots.json')['sequences'][0]['shots'][0]
    route=[absolute(frames[first['anchor']],k[1][:2]) for k in first['keys']]
    def near_lens(x,y):
        return min(math.hypot(x-px,y-py) for px,py in route)
    plants='Quixel/Plants/SM_'
    for i in range(125):
        cx,cy=absolute(frames['Market'],(rng.uniform(-12,-5.5),rng.uniform(-1,5)))
        for j in range(12):
            x,y=rng.gauss(cx,.28),rng.gauss(cy,.22)
            # 塗り分けを調べる前に全候補の乱数を消費し、他の区画を動かさない。
            kind=rng.choice(['BeechFern_04','BeechFern_15','CloverVarieties_02','CloverVarieties_02'])
            h=rng.uniform(.64,1.63)
            yaw=rng.uniform(0,360)
            if plant_weight(x,y,'Trail')>.1 or plant_weight(x,y,'Meadow')<.24:continue
            if near_lens(x,y)<.61:h=min(h,.5)
            yield plants+kind,x,y,h,yaw,1
    # 市場側の草丈には高低差を付ける。手で草地を消した場所は空けておく。
    for dx,dy,scale in [(-8.46,2.81,1.6),(-8.32,3.49,1.44),(-8.09,3.16,1.92),(-7.76,3.55,2.15)]:
        x,y=absolute(frames['Market'],(dx,dy))
        if plant_weight(x,y,'Meadow')>.24 and plant_weight(x,y,'Trail')<.1:
            yield plants+'BeechFern_15',x,y,scale,91,1
    for i in range(550):
        sx,sy=rng.uniform(-8,8),rng.uniform(-6,6)
        for j in range(34):
            x,y=absolute(frames['Boat'],(rng.gauss(sx,.31),rng.gauss(sy,.13)))
            key='SM_EvsWaterworn_v2_'+str(rng.randrange(3))
            size,yaw=.008+.09*rng.random()**3,rng.uniform(0,360)
            if occupied(x,y) or weight(x,y,'Riverbed')<.34 or weight(x,y,'Trail')>.1:continue
            yield 'Ground/Sediment/'+key+'/StaticMeshes/'+key,x,y,size,yaw,.72
    if not riparian:return
    from river_gravel import bars,seams,shoals
    from itertools import chain
    def bank(s,d):
        return -921+.7508*s+.6605*d,-2997.633-.6605*s+.7508*d
    for seed,project in [(815,bank),(264,lambda s,d:absolute(frames['Boat'],(s,d)))]:
        for s,d,size in chain(bars(seed),seams(seed) if fines else (),shoals(seed) if graded else ()):
            x,y=project(s,d)
            if occupied(x,y) or weight(x,y,'Riverbed')<.34 or weight(x,y,'Trail')>.1:continue
            code=(int(10000*s)*73856093)^(int(10000*d)*19349663)
            if patches:
                # 流路を横断する大きな堆積の偏り。細粒だけを間引き、元の大石は保持する。
                edge=d+.46*math.sin(1.25*s)+.14*math.cos(2.2*s+d)
                level=.52+.33*math.sin(edge*3.7+.73*math.cos(s*2))+.23*math.sin(s*2.6-d*1.53)
                if size<.046 and (code%997)/997>max(.09,level):continue
            key='SM_EvsGrit_0' if size<=(.043 if graded else .027) else 'SM_EvsWaterworn_v2_'+str(code%3)
            mesh='Ground/Sediment/'+key+'/StaticMeshes/'+key
            if size>(.054 if graded else .027) and code%5>=3 and (code//5)%3==0:
                mesh='Quixel/SM_HovsBeachRock'
                size/=1.31
            yield mesh,x,y,size,code%360,.65+.02*(code%19)
    # 林縁に低い群落を残し、街道と川の中は空ける。寸法は実メッシュの高さで換算する。
    rng=random.Random(837)
    for side in (-1,1):
        for i in range(360):
            s,d=rng.uniform(-25,25),side*rng.uniform(6.4,25)
            for j in range(11):
                x,y=bank(rng.gauss(s,.58),rng.gauss(d,.46))
                kind=rng.choice(['BeechFern_04','BeechFern_15','CloverVarieties_02'])
                size,yaw=rng.uniform(.65,1.82),rng.uniform(0,360)
                if plant_weight(x,y,'Trail')>.06 or plant_weight(x,y,'Riverbed')>.28:continue
                if max(plant_weight(x,y,k) for k in ('Meadow','BankGrowth','ForestFloor'))<.26:continue
                yield plants+kind,x,y,size,yaw,1
        for i in range(160):
            s,d=rng.uniform(-25,25),side*rng.uniform(8,25)
            x,y=bank(s,d)
            if i<50 and abs(d)>12:
                kind=rng.choice(['EuropeanHornbeam_Forest_04','EuropeanHornbeam_Forest_06'])
                height=rng.uniform(10,22)
            else:
                kind=rng.choice(['Elderberry_02','Elderberry_05'])
                height=rng.uniform(.5,1.5)
            yaw=rng.uniform(0,360)
            if plant_weight(x,y,'Trail')>.02 or plant_weight(x,y,'Riverbed')>.12:continue
            if max(plant_weight(x,y,k) for k in ('Meadow','BankGrowth','ForestFloor'))<.3:continue
            yield plants+kind,x,y,height,yaw,1


def place(u,lab,world,actors,geo,layers,registry,log,*,plants=None):
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    V=u.Vector
    ignore=[o for o in actors if not isinstance(o,u.LandscapeProxy)]
    groups=defaultdict(list)
    heights={}
    riparian='-evsriparian' in u.SystemLibrary.get_command_line().lower().split()
    bars=[]
    if '-evspaintedbars' in u.SystemLibrary.get_command_line().lower().split():
        from river_relief import PaintedBar,relief
        boat=read(registry/'W1.json')['frames']['Boat']
        factor=2 if '-evscoarsesand' in u.SystemLibrary.get_command_line().lower().split() else 1
        bars=[PaintedBar(dict(position_m=(-921,-2997.633),yaw_deg=-41.34),geo,layers,300//factor,150//factor,.08*factor,ridges=True),
              PaintedBar(boat,geo,layers,200//factor,125//factor,.08*factor)]
    def floor(x,y):
        hit=u.SystemLibrary.line_trace_single(world,V(x*100,y*100,9000),V(x*100,y*100,-5000),
            u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
        if not hit or not isinstance(hit.to_tuple()[9],u.LandscapeProxy):raise RuntimeError(('地形なし',x,y))
        return hit.to_tuple()[4]
    fines='-evsgravelbands' in u.SystemLibrary.get_command_line().lower().split()
    graded='-evsgradedgrit' in u.SystemLibrary.get_command_line().lower().split()
    patches='-evspockets' in u.SystemLibrary.get_command_line().lower().split()
    for key,x,y,scale,yaw,zscale in grouped(geo,layers,registry,riparian,fines,graded,patches,plants=plants):
        yaw+=bank_tree_turn(key,x,y)
        p=floor(x,y)
        if bars:p.z+=max(bar.height(x,y) for bar in bars)
        if 'EuropeanHornbeam_' in key or 'Elderberry_' in key:
            if key not in heights:
                b=u.load_asset('/Game/Evs/Art/'+key).get_bounds()
                heights[key]=(2*b.box_extent.z,b.origin.z-b.box_extent.z)
            h,base=heights[key]
            scale=scale*100/h
            p.z-=scale*(base+.055*h)
        else:
            p.z+=scale*(3.5 if key.startswith('Ground/') else -42 if key.endswith('HovsBeachRock') else -.8)
        if graded and key.startswith('Ground/'):
            # 保持した水平位置から傾きと扁平率を決め、塗り直しで周囲の向きを変えない。
            code=(int(x*10000)*73856093)^(int(y*10000)*19349663)
            tilt=u.Rotator(yaw=yaw,pitch=code%41-20,roll=(code//41)%35-17)
            shape=V(scale,scale*(.64+.01*((code//1435)%49)),scale*zscale*(.84+.01*((code//70315)%68)))
            groups[key].append(u.Transform(p,tilt,shape))
        else:
            groups[key].append(u.Transform(p,u.Rotator(yaw=yaw),V(scale,scale,scale*zscale)))
    alternate_trees=[]
    if '-evsbeechbank' in u.SystemLibrary.get_command_line().lower().split():
        for key,transforms in groups.items():
            beech=BEECH_TREES.get(key.rsplit('/',1)[-1])
            if beech is None:continue
            nearby,distant=[],[]
            for transform in transforms:
                p=transform.translation
                (distant if beech_clear_of_bank_camera(p.x/100,p.y/100) else nearby).append(transform)
            if not distant:continue
            source=u.load_asset('/Game/Evs/Art/'+key)
            mesh=u.load_asset(BEECH_ASSET_ROOT+beech)
            if not source or not mesh:raise RuntimeError('林縁の樹木素材がありません '+key)
            before,after=source.get_bounds(),mesh.get_bounds()
            for transform in distant:
                fit_tree(u,transform,before,after)
            groups[key]=nearby
            alternate_trees.append((beech,mesh,distant))
            log('林縁のブナ',beech,len(distant),'視界のため既存の樹木を保持',len(nearby))
    label='Morning_MeadowAndShingle'
    folder='EVS/美術/第01章/岸辺'
    old=[o for o in actors if o.get_actor_label()==label]
    if len(old)>1 or any(str(o.get_folder_path())!=folder for o in old):raise RuntimeError('同名の別配置')
    if old:
        # 砂州でも地面を再照会する。破棄済みの群落をUEの除外リストに残さない。
        ignore.remove(old[0])
        if not api.destroy_actor(old[0]):raise RuntimeError(label)
    if not groups and not bars:return
    actor=api.spawn_actor_from_class(u.Actor,V(-102000,-283000,1700))
    actor.set_actor_label(label)
    actor.set_folder_path(folder)
    actor.set_actor_enable_collision(False)
    ss=u.get_engine_subsystem(u.SubobjectDataSubsystem)
    meshes=[(key,u.load_asset('/Game/Evs/Art/'+key),transforms)
            for key,transforms in groups.items() if transforms]+alternate_trees
    for key,mesh,transforms in meshes:
        root=ss.k2_gather_subobject_data_for_instance(actor)[0]
        handle,err=ss.add_new_subobject(u.AddNewSubobjectParams(parent_handle=root,new_class=u.HierarchicalInstancedStaticMeshComponent))
        comp=u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
        if not comp or not mesh:raise RuntimeError((key,str(err)))
        comp.set_static_mesh(mesh)
        comp.set_collision_profile_name('NoCollision')
        if key.startswith('Quixel/Plants/'):
            transforms=[reshape(u,t,mesh,form(key,t.translation.x/100,t.translation.y/100)) for t in transforms]
        comp.add_instances(transforms,False,True,False)
        if comp.get_instance_count()!=len(transforms):raise RuntimeError(key)
        log('群落',key,len(transforms))
    if bars:
        from ground_material import FERRY_SANDBAR,LIB,build,recently_exposed_sandbar
        fade_banks='-evsfeatheredbanks' in u.SystemLibrary.get_command_line().lower().split()
        for index,bar in enumerate(bars):
            if max(bar.values)<=0:continue
            # 湿った筋は山崩れ側の砂州にだけ適用する。
            feathered=fade_banks and index==0
            mat=None
            if index==0:
                mat=recently_exposed_sandbar() if feathered else u.load_asset('/Game/Evs/Art/Ground/M_EvsSandbarBanks')
            elif LIB.does_asset_exist('/Game/Evs/Art/Ground/'+FERRY_SANDBAR):
                # 地図の再生成では渡し場の保存済み材質を使い、試作用の材質を作り直さない。
                mat=u.load_asset('/Game/Evs/Art/Ground/'+FERRY_SANDBAR)
            if not mat:
                mat=build(river_study=True,deposit=True,banks=index==0)
            sections,triangles=relief(u,actor,floor,mat,bar,feathered=feathered)
            if sections!=1:raise RuntimeError('砂州を作成できません')
            log('ペイント連動の砂州',bar.x,bar.y,triangles,'三角形')
    actor.modify()
    if '-evsleaf' in u.SystemLibrary.get_command_line().lower():
        from ground_material import asset,save
        ed=u.MaterialEditingLibrary
        mat=asset('M_EvsClover',u.Material,u.MaterialFactoryNew)
        ed.delete_all_material_expressions(mat)
        mat.set_editor_property('two_sided',True)
        mat.set_editor_property('shading_model',u.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
        for i,suffix in enumerate(('BC','N')):
            tex=u.load_asset('/Game/Evs/Art/Quixel/Plants/T_CloverVarieties_01_'+suffix)
            sample=ed.create_material_expression(mat,u.MaterialExpressionTextureSample,-900,300*i)
            sample.set_editor_property('texture',tex)
            prefix='VIRTUAL_' if tex.get_editor_property('virtual_texture_streaming') else ''
            sample.set_editor_property('sampler_type',getattr(u.MaterialSamplerType,'SAMPLERTYPE_'+prefix+('NORMAL' if i else 'COLOR')))
            if i:
                if not ed.connect_material_property(sample,'RGB',u.MaterialProperty.MP_NORMAL):raise RuntimeError('法線')
            else:
                for j,(prop,color) in enumerate([(u.MaterialProperty.MP_BASE_COLOR,(.32,.49,.29)),(u.MaterialProperty.MP_SUBSURFACE_COLOR,(.09,.16,.07))]):
                    tint=ed.create_material_expression(mat,u.MaterialExpressionConstant3Vector,-800,-250-210*j)
                    tint.set_editor_property('constant',u.LinearColor(*color,1))
                    mult=ed.create_material_expression(mat,u.MaterialExpressionMultiply,-300,-220*j)
                    if not (ed.connect_material_expressions(sample,'RGB',mult,'A') and ed.connect_material_expressions(tint,'',mult,'B') and ed.connect_material_property(mult,'',prop)):raise RuntimeError('葉の色')
        for j,(prop,value) in enumerate([(u.MaterialProperty.MP_ROUGHNESS,.78),(u.MaterialProperty.MP_SPECULAR,.18)]):
            n=ed.create_material_expression(mat,u.MaterialExpressionConstant,-290,290+j*180)
            n.set_editor_property('r',value)
            if not ed.connect_material_property(n,'',prop):raise RuntimeError('葉の反射')
        ed.recompile_material(mat)
        save(mat)
        mesh=u.load_asset('/Game/Evs/Art/Quixel/Plants/SM_CloverVarieties_02')
        for i in range(len(mesh.static_materials)):mesh.set_material(i,mat)
        save(mesh)
        log('葉の材質',mat.get_path_name())
