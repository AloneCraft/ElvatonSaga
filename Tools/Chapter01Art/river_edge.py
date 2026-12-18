"""川の方向に沿う50m四方の堆積と林床。座標はm、植生と礫は異なる乱数列。"""
from bank_vegetation import form,reshape
from math import cos,sin,radians,floor
from random import Random

GRADE='EvsRiverGraded'
FIELD_CENTER=(-921.,-2997.633)

def exposure(x,y):
    # 礫の半分が見える位置を基準に、砂に埋まる深さを川筋と局所の粒ごとに変える。
    return .51+.15*sin(1.9*x+2.1*y)+.12*cos(31*x-47*y)

def groups(geo,layers,frame,graded=False,*,identify=False,plants=None):
    ox,oy=geo['origin']
    width,height=geo['size']
    x0,y0=frame['position_m'][:2]
    c,s=cos(radians(frame['yaw_deg'])),sin(radians(frame['yaw_deg']))
    def sample(a,b,weights=layers):
        x,y=x0+c*a-s*b,y0+s*a+c*b
        i,j=(x-ox)/geo['spacing'],(y-oy)/geo['spacing']
        p,q=floor(i),floor(j)
        if not (0<=p<width-1 and 0<=q<height-1):raise ValueError((x,y))
        u,v=i-p,j-q
        k=q*width+p
        def value(key):
            m=weights[key]
            # 明示的な消去と道路は最寄り標本を優先する。
            if key!='Trail' and m[round(j)*width+round(i)]==0:return 0.
            return ((m[k]*(1-u)+m[k+1]*u)*(1-v)+(m[k+width]*(1-u)+m[k+width+1]*u)*v)/255
        return x,y,value
    rng=Random(7119)
    for _ in range(1080):
        a,b=rng.uniform(-25,25),rng.choice((-1,1))*rng.uniform(5,24)
        species=rng.choices(['KikuyuGrass_01','CloverVarieties_02','BeechFern_04','BeechFern_15','DeadLeaves_04','DeadLeaves_10','Elderberry_02','Elderberry_05'],[32,18,11,13,8,9,5,4])[0]
        bush=species.startswith('Elder')
        scale=rng.uniform(.48,1.12) if bush else rng.uniform(.85,1.83)
        for _ in range(3 if bush else 17):
            t,d=rng.gauss(a,.71),rng.gauss(b,.45)
            yaw,size,gate=rng.random()*360,scale*rng.uniform(.63,1.27),rng.random()
            if max(abs(t),abs(d))>=25:continue
            x,y,f=sample(t,d,layers if plants is None else plants)
            if f('Trail')>.035 or f('Riverbed')>.13:continue
            wet=f('BankGrowth')
            cover=max(wet,f('ForestFloor'),f('Meadow')*.78)
            if gate>=cover*min(1,25-max(abs(t),abs(d))):continue
            if bush and abs(d)<8:continue
            if species.startswith('Clover'):size*=.43
            if species.startswith('BeechFern'):size*=.87
            yield 'Quixel/Plants/SM_'+species,x,y,size,yaw,1.
    rng=Random(1675)
    for _ in range(685):
        a,b=rng.uniform(-24,24),rng.uniform(-8.3,8.3)
        # 石の密集部の間には砂地を残す。大きい石ほど岸寄りに置く。
        bend=b+.8*sin(.41*a)+.22*sin(1.3*a+b)
        if abs(bend)<.83 or sin(1.7*bend+.21*a)<-.31:continue
        for i in range(40):
            t,d=rng.gauss(a,.74),rng.gauss(b,.22)
            size=.011+.083*rng.random()**3
            yaw,flat,index=rng.uniform(0,360),rng.uniform(.44,.92),rng.randrange(3)
            if i<6:size*=3.45
            if i==0 and abs(b)>4:size+=.22
            if max(abs(t),abs(d))>=25:continue
            x,y,f=sample(t,d)
            if f('Trail')>.03 or f('Riverbed')<.48:continue
            if size>.19 and index==2 and i==0:
                yield 'Quixel/SM_HovsBeachRock',x,y,size/1.31,yaw,flat
            else:
                if size>.19:size=.14+.39*(size-.19)
                name='SM_EvsGrit_0' if size<.038 else 'SM_EvsWaterworn_v2_'+str(index)
                yield 'Ground/Sediment/'+name+'/StaticMeshes/'+name,x,y,size,yaw,flat
    # 細長い砂利溜まり。流れの中心を横切らず、裾を細かくする。
    rng=Random(207)
    for _ in range(132):
        a,b=rng.uniform(-20,20),rng.choice((-1,1))*rng.uniform(1.1,5.9)
        for _ in range(90):
            along=rng.gauss(0,.77)
            side=rng.gauss(0,.16)
            t,d=a+along,b+side+.26*sin(.85*along+a)
            size=rng.uniform(.016,.087)/(1+3.1*abs(side)+.41*abs(along))
            yaw=rng.uniform(0,360)
            if max(abs(t),abs(d))>=25:continue
            x,y,f=sample(t,d)
            if f('Trail')>.03 or f('Riverbed')<.57:continue
            name='SM_EvsGrit_0' if size<.035 else 'SM_EvsWaterworn_v2_'+str(int(yaw)%3)
            yield 'Ground/Sediment/'+name+'/StaticMeshes/'+name,x,y,size,yaw,.66

    if not graded:return
    # 流れが引いた筋に沿う砂混じりの細粒。中心の砂と岸の植生は空ける。
    rng=Random(93147)
    key=('Near/' if identify else '')+'Ground/Sediment/SM_EvsGrit_0/StaticMeshes/SM_EvsGrit_0'
    for _ in range(460):
        a=rng.uniform(-23,23)
        lane=rng.choice((-1,1))*rng.uniform(.62,6.1)
        spread=rng.uniform(.035,.16)
        for _ in range(32):
            t=a+rng.gauss(0,.51)
            margin=rng.gauss(0,1)
            d=lane-.8*sin(.41*t)+.12*sin(2.3*t+lane)+spread*margin
            size=(.007+.023*rng.random()**1.5)/(1+.28*abs(margin))
            yaw,flat=rng.uniform(0,360),rng.uniform(.49,.98)
            if abs(t)>24.8 or abs(d+.8*sin(.41*t))<.48:continue
            x,y,f=sample(t,d)
            if f('Trail')>.03 or f('Riverbed')<.57:continue
            yield key,x,y,size,yaw,flat

def place(u,world,actors,geo,layers,log,persist=False,*,comparison=False,gravel_only=False,plants=None):
    graded='-evsgradededge' in u.SystemLibrary.get_command_line().lower().split()
    if comparison and (persist or not graded):
        raise RuntimeError('比較版の保存は禁止です')
    if gravel_only and not persist:
        raise RuntimeError('砂利だけの置換には保存用の地図が必要です')
    from river_relief import PaintedBar
    from collections import defaultdict
    frame=dict(position_m=FIELD_CENTER,yaw_deg=-41.34)
    bar=PaintedBar(frame,geo,layers,150,75,.16,ridges=True)
    V=u.Vector
    batches=defaultdict(list)
    meshes={}
    ignore=[a for a in actors if not isinstance(a,u.LandscapeProxy)]
    for batch,x,y,size,yaw,flat in groups(geo,layers,frame,graded,identify=True,plants=plants):
        if (comparison or gravel_only) and 'Plants/' in batch:continue
        key=batch.removeprefix('Near/')
        if key not in meshes:
            meshes[key]=u.load_asset('/Game/Evs/Art/'+key)
            if not meshes[key]:raise RuntimeError(key)
        hit=u.SystemLibrary.line_trace_single(world,V(x*100,y*100,9000),V(x*100,y*100,-5000),u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
        if not hit or not isinstance(hit.to_tuple()[9],u.LandscapeProxy):raise RuntimeError((x,y))
        p=hit.to_tuple()[4]
        p.z+=bar.height(x,y)
        if 'KikuyuGrass' in key:
            # 葉先までの高さを約6～22cmに収める。斜面では根を土中へ入れる。
            bounds=meshes[key].get_bounds()
            size=min(.81,size*.59)
            flat=min(1.,(6.+16.*(yaw%23)/23.)/(2*size*bounds.box_extent.z))
            p.z-=1.1+size*flat*(bounds.origin.z-bounds.box_extent.z)
        elif 'Elderberry' in key:
            bounds=meshes[key].get_bounds()
            size*=50/bounds.box_extent.z
            p.z-=size*(bounds.origin.z-.89*bounds.box_extent.z)
        elif 'HovsBeach' in key:p.z-=42*size*flat
        elif 'Plants/' in key:p.z-=.75*size
        elif graded and 'Sediment/' in key:
            # 以降で地面の法線とメッシュの中心を使って接地させる。
            bounds=meshes[key].get_bounds()
            p=p+hit.to_tuple()[6]*((bounds.box_extent.z*(2*exposure(x,y)-1)-bounds.origin.z)*size*flat)
        else:p.z+=3.5*size
        rot=u.Rotator(yaw=yaw)
        if 'DeadLeaves' in key or 'Sediment/' in key:
            normal=hit.to_tuple()[6]
            rot=u.MathLibrary.make_rot_from_zx(normal,V(cos(radians(yaw)),sin(radians(yaw)),0))
        ratio=.71+.46*((yaw*13.71)%1) if 'Sediment/' in key else 1.
        transform=u.Transform(p,rot,V(size,size*ratio,size*flat))
        batches[batch].append(reshape(u,transform,meshes[key],form(key,x,y)))
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    ss=u.get_engine_subsystem(u.SubobjectDataSubsystem)
    tag_id='EvsRiverEdgeGenerated'
    previous=[o for o in actors if o.get_actor_label() in ('Morning_RiverEdgeGravel','Morning_RiverEdgePlants')]
    if gravel_only and len(previous)!=2:
        raise RuntimeError('既存の砂利と植生が揃った地図が必要です')
    if comparison:
        if len(previous)!=2 or any(not o.actor_has_tag(tag_id) or o.actor_has_tag(GRADE) for o in previous):
            raise RuntimeError('保存済みの従来版が必要です')
    elif previous:
        if not persist or len(set(o.get_actor_label() for o in previous))!=len(previous) or any(not o.actor_has_tag(tag_id) for o in previous):
            raise RuntimeError('川岸に同名の別配置があります')
        for o in previous:
            if gravel_only and o.get_actor_label()!='Morning_RiverEdgeGravel':continue
            if not api.destroy_actor(o):raise RuntimeError('川岸の更新失敗')
    result=[]
    for tag in (('Gravel',) if comparison or gravel_only else ('Gravel','Plants')):
        label='Preview_GradedEdge' if comparison else 'Morning_RiverEdge'+tag
        a=api.spawn_actor_from_class(u.Actor,V(-92100,-299763,1730),transient=not persist)
        a.set_actor_label(label)
        if persist:
            a.set_editor_property('tags',[u.Name(tag_id)]+([u.Name(GRADE)] if graded else []))
            a.set_folder_path('EVS/美術/第01章/岸辺')
        a.set_actor_enable_collision(False)
        for batch,items in batches.items():
            key=batch.removeprefix('Near/')
            if ('Plants/' in key)!=(tag=='Plants'):continue
            root=ss.k2_gather_subobject_data_for_instance(a)[0]
            handle,err=ss.add_new_subobject(u.AddNewSubobjectParams(parent_handle=root,new_class=u.HierarchicalInstancedStaticMeshComponent))
            comp=u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
            if not comp:raise RuntimeError(str(err))
            comp.set_static_mesh(meshes[key])
            comp.set_collision_profile_name('NoCollision')
            if batch.startswith('Near/'):comp.set_cull_distances(900,1250)
            comp.add_instances(items,False,True,False)
            if comp.get_instance_count()!=len(items):raise RuntimeError(key)
            log(tag,batch,len(items))
        result.append(a)
    return result

def verify(u,actors,geo,layers,log,*,expect_graded=False,plants=None):
    from collections import Counter
    gravel,=[a for a in actors if a.get_actor_label()=='Morning_RiverEdgeGravel']
    graded=gravel.actor_has_tag(GRADE)
    if expect_graded and not graded:
        raise RuntimeError('川底の細砂利を復元できません')
    expected=Counter((key.split('/')[-1],key.startswith('Near/')) for key,*_ in groups(
        geo,layers,dict(position_m=FIELD_CENTER,yaw_deg=-41.34),graded,identify=True,plants=plants))
    observed=Counter()
    for label in ('Morning_RiverEdgeGravel','Morning_RiverEdgePlants'):
        a,=[o for o in actors if o.get_actor_label()==label]
        if not a.actor_has_tag('EvsRiverEdgeGenerated') or a.get_actor_enable_collision():raise RuntimeError(label)
        for c in a.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent):
            if str(c.get_collision_profile_name())!='NoCollision' or not c.get_editor_property('visible'):raise RuntimeError(label)
            key=c.get_editor_property('static_mesh').get_name()
            near=key=='SM_EvsGrit_0' and c.get_editor_property('instance_end_cull_distance')==1250
            observed[key,near]+=c.get_instance_count()
    if expected!=observed:raise RuntimeError((expected,observed))
    log('川岸の再照合',sum(observed.values()),dict(observed))
