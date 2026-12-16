"""川岸で通行止めの列を自然な露岩に見せる。平面はm、UEへの入力はcm。"""
from math import hypot,atan2,degrees,sin,cos,radians
from random import Random

def nearest(x,y,line):
    def project(a,b):
        dx,dy=b[0]-a[0],b[1]-a[1]
        n=hypot(dx,dy)
        if n==0:return (float('inf'),0,0,0)
        t=max(0,min(1,((x-a[0])*dx+(y-a[1])*dy)/(n*n)))
        px,py=a[0]+t*dx,a[1]+t*dy
        return hypot(x-px,y-py),px,py,atan2(dy,dx)
    return min(project(a,b) for a,b in zip(line,line[1:]))

def design(line,anchors,rubble):
    for key,x,y in sorted(anchors):
        d,cx,cy,a=nearest(x,y,line)
        if d>.8:raise RuntimeError((key,d))
        r=Random(key)
        wave=.5+.5*sin(.53*cx-.27*cy+1.25*sin(.62*cy))
        height=.74+.94*wave+r.uniform(-.15,.34)
        yield key,cx,cy,a,r.choice([0,180]),r.uniform(-41,41),r.uniform(1.24,1.39),r.uniform(2.48,3.52),height,r.uniform(.12,.34)
        if rubble:
            for i in range(r.randint(4,9)):
                q=r.uniform(-1.28,1.28)
                _,px,py,b=nearest(cx+q*cos(a),cy+q*sin(a),line)
                side=r.choice([-1,1])*r.uniform(.21,.46)
                yield key,px-side*sin(b),py+side*cos(b),b,r.choice([0,180]),r.uniform(-80,80),r.uniform(.29,.57),r.uniform(.56,1.48),r.uniform(.31,.89),r.uniform(.22,.42)

def preview(u,world,actors,registry,log,rubble,grouped=False,persist=False):
    if persist and (not grouped or rubble):raise RuntimeError('保存対象は大岩の一括配置のみ')
    from ground_chapter import read
    data=read(registry/'modules.json')['BAR-001644']
    anchor=read(registry/'W1.json')['frames']['BAR-001644']
    if anchor['yaw_deg']!=0 or data['layout']['radius_m']!=.8:raise RuntimeError('登録の変更')
    ox,oy,_=anchor['position_m']
    line=[(x+ox,y+oy) for x,y in data['layout']['line_m']]
    names={o['label'] for o in data['members'] if o['policy']=='follow-line'}
    V=u.Vector
    anchors=[]
    for obj in actors:
        key=obj.get_actor_label()
        if key not in names:continue
        pos,_=obj.get_actor_bounds(False)
        x,y=pos.x/100,pos.y/100
        s=.7508*(x+921)-.6605*(y+2997.633)
        d=.6605*(x+921)+.7508*(y+2997.633)
        if not (-54<s<96 and abs(d)<26):continue
        if obj.get_actor_enable_collision() or not str(obj.get_folder_path()).startswith('EVS/美術/第01章'):raise RuntimeError(key)
        anchors.append((key,x,y))
        if persist:obj.static_mesh_component.modify()
        obj.static_mesh_component.set_visibility(False)
    log('元の岩',len(anchors))
    if not anchors:raise RuntimeError('岩の取得失敗')
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    ignore=[o for o in actors if not isinstance(o,u.LandscapeProxy)]
    parts=[]
    transforms=[]
    far=0
    for key,x,y,a,flip,roll,width,length,height,sink in design(line,anchors,rubble):
        hit=u.SystemLibrary.line_trace_single(world,V(x*100,y*100,9000),V(x*100,y*100,-5000),u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
        if not hit or not isinstance(hit.to_tuple()[9],u.LandscapeProxy):raise RuntimeError(key)
        p=hit.to_tuple()[4]
        name='IcelandicBoulder' if width>1 else 'HovsBeachRock'
        mesh=u.load_asset('/Game/Evs/Art/Quixel/SM_'+name)
        bounds=mesh.get_bounds()
        e=bounds.box_extent
        h=abs(sin(radians(roll)))
        c=abs(cos(radians(roll)))
        # 旋回後の外接箱の長辺と高さ。短辺は常に登録線の法線上にある。
        span=c*length+h*height
        high=h*length+c*height
        # 登録線の折れ曲がりと端では、岩を線からはみ出さない幅に収める。
        # 線までの距離は移動量以下しか変わらないので、標本間隔の半分を加える。
        reach=max(nearest(x+cos(a)*q,y+sin(a)*q,line)[0]
                  for q in (span*(i/64-.5) for i in range(65)))+span/128
        width=min(width,2*(.795-reach))
        if width<.1:raise RuntimeError((key,reach))
        far=max(far,reach+width/2)
        scale=V(50*width/e.x,50*length/e.y,50*height/e.z)
        rot=u.Rotator(roll=roll,yaw=degrees(a)-90+flip)
        p.z+=high*100*(.5-sink)
        origin=u.MathLibrary.transform_location(u.Transform(V(),rot,scale),bounds.origin)
        if grouped:
            # 斜めに倒すと長辺の分だけ背が高くなる。稜線が突出する個体ほど深く埋める。
            p.z-=100*max(0,high*(1-sink)-(.39+.68*height))
            transforms.append(u.Transform(p-origin,rot,scale))
            continue
        obj=api.spawn_actor_from_class(u.StaticMeshActor,p-origin,rot,transient=True)
        obj.set_actor_enable_collision(False)
        obj.static_mesh_component.set_collision_profile_name('NoCollision')
        obj.static_mesh_component.set_static_mesh(mesh)
        obj.set_actor_scale3d(scale)
        parts.append(obj)
    if grouped:
        from forest_floor import fingerprint
        label='Morning_RiverOutcrop'
        old=[o for o in actors if o.get_actor_label()==label]
        if old:
            if len(old)!=1 or not persist or not old[0].actor_has_tag('EvsOutcropGenerated') or not old[0].actor_has_tag(fingerprint(u,old[0])):raise RuntimeError('露岩に手修正または同名の配置あり')
            if not api.destroy_actor(old[0]):raise RuntimeError(label)
        obj=api.spawn_actor_from_class(u.Actor,V(-92100,-299763,1730),transient=not persist)
        obj.set_actor_label(label)
        obj.set_actor_enable_collision(False)
        ss=u.get_engine_subsystem(u.SubobjectDataSubsystem)
        root=ss.k2_gather_subobject_data_for_instance(obj)[0]
        handle,err=ss.add_new_subobject(u.AddNewSubobjectParams(parent_handle=root,new_class=u.HierarchicalInstancedStaticMeshComponent))
        comp=u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
        if not comp:raise RuntimeError(str(err))
        comp.set_static_mesh(mesh)
        comp.set_collision_profile_name('NoCollision')
        comp.add_instances(transforms,False,True,False)
        if comp.get_instance_count()!=len(anchors):raise RuntimeError('岩の数')
        obj.set_editor_property('tags',[u.Name('EvsOutcropGenerated'),u.Name(fingerprint(u,obj))])
        if persist:obj.set_folder_path('EVS/美術/第01章/岸辺')
        parts.append(obj)
    log('岩の総数と横幅の検査',len(transforms) or len(parts),far)
    if far>.8:raise RuntimeError(far)
    return parts




def verify(u,actors,registry,log):
    from forest_floor import fingerprint
    from ground_chapter import read
    data=read(registry/'modules.json')['BAR-001644']
    ox,oy,_=read(registry/'W1.json')['frames']['BAR-001644']['position_m']
    line=[(x+ox,y+oy) for x,y in data['layout']['line_m']]
    obj,=[o for o in actors if o.get_actor_label()=='Morning_RiverOutcrop']
    if obj.get_actor_enable_collision() or not obj.actor_has_tag('EvsOutcropGenerated') or not obj.actor_has_tag(fingerprint(u,obj)):raise RuntimeError('露岩が変更されています')
    comp,=obj.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent)
    if str(comp.get_collision_profile_name())!='NoCollision' or not comp.get_editor_property('visible'):raise RuntimeError('露岩の当たりと表示')
    mesh=comp.get_editor_property('static_mesh')
    if mesh.get_name()!='SM_IcelandicBoulder':raise RuntimeError('露岩の形状')
    names={o['label'] for o in data['members'] if o['policy']=='follow-line'}
    count=0
    for o in actors:
        if o.get_actor_label() not in names:continue
        center,_=o.get_actor_bounds(False)
        x,y=center.x/100+921,center.y/100+2997.633
        if -54<.7508*x-.6605*y<96 and abs(.6605*x+.7508*y)<26:
            if o.static_mesh_component.get_editor_property('visible') or o.get_actor_enable_collision():raise RuntimeError(o.get_actor_label())
            count+=1
    if not count or count!=comp.get_instance_count():raise RuntimeError('非表示岩と表示岩の数の不一致')
    box=mesh.get_bounds()
    e=box.box_extent
    maximum=0
    for i in range(count):
        transform=comp.get_instance_transform(i,True)
        point=lambda x,y,z:u.MathLibrary.transform_location(transform,box.origin+u.Vector(x,y,z))
        center=point(0,0,0)
        ax,ay,az=point(e.x,0,0)-center,point(0,e.y,0)-center,point(0,0,e.z)-center
        if abs(ax.z)>.01:raise RuntimeError('短辺が水平でない')
        v=max((ay+az,ay-az),key=lambda t:hypot(t.x,t.y))
        for j in range(65):
            p=center+v*(j/32-1)
            maximum=max(maximum,nearest(p.x/100,p.y/100,line)[0]+(hypot(ax.x,ax.y)+hypot(v.x,v.y)/64)/100)
    if maximum>.8:raise RuntimeError(('露岩の幅',maximum))
    log('露岩の再照合',count,maximum,fingerprint(u,obj))
