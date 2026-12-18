"""川辺の実際の幹を基準にした林床。座標と寸法はm。"""
from bank_vegetation import form,is_bank_tree,reshape
from collections import defaultdict
from math import sin,cos,hypot
from random import Random

def stems(u,actors):
    parent,=[a for a in actors if a.get_actor_label()=='Morning_MeadowAndShingle']
    points=[]
    for comp in parent.get_components_by_class(u.InstancedStaticMeshComponent):
        if not is_bank_tree(comp.get_editor_property('static_mesh').get_name()):continue
        for i in range(comp.get_instance_count()):
            p=comp.get_instance_transform(i,True).translation
            points.append((round(p.x/100,3),round(p.y/100,3)))
    return sorted(points)

def clusters(geo,layers,trees):
    w,h=geo['size']
    ox,oy=geo['origin']
    def weight(x,y):
        i,j=round((x-ox)/geo['spacing']),round((y-oy)/geo['spacing'])
        if not(0<=i<w and 0<=j<h):return 0
        k=j*w+i
        if layers['Trail'][k]>4 or layers['Riverbed'][k]>16:return 0
        return min(1.,max(layers['ForestFloor'][k],layers['BankGrowth'][k],layers['Meadow'][k]*1.48)/255)
    for cx,cy in trees:
        r=Random((round(cx*100)*73856093)^(round(cy*100)*19349663))
        for j in range(30):
            angle=r.uniform(0,6.2831853)
            radius=r.uniform(.28,3.85)
            a,b=cx+radius*cos(angle),cy+radius*sin(angle)
            key=r.choice(['BeechFern_04','BeechFern_15','KikuyuGrass_01','CloverVarieties_02','DeadLeaves_04','DeadLeaves_10'])
            if j<3:key=r.choice(['Elderberry_02','Elderberry_05'])
            if j<6 and j>=3:key='DeadLeaves_10'
            for i in range(2 if j<3 else 11):
                x,y=r.gauss(a,.35),r.gauss(b,.29)
                size,yaw,chance=r.uniform(.64,1.23),r.uniform(0,360),r.random()
                if chance>=weight(x,y) or hypot(x-cx,y-cy)<.20:continue
                if key.startswith('Elder'):size*=.53
                elif key.startswith('Beech'):size*=.31
                elif key.startswith('Dead'):size*=.088
                elif key.startswith('Kikuyu'):size*=.18
                else:size*=.085
                yield key,x,y,size,yaw
        for j in range(3):
            a=r.uniform(0,6.2831853)
            length=r.uniform(.58,1.58)
            x,y=cx+length*cos(a),cy+length*sin(a)
            yaw=r.uniform(0,360)
            if weight(x,y)>.38 and j==0:
                yield 'MossyLog',x,y,length,yaw
            elif weight(x,y)>.31:
                yield 'HovsBeachRock',x,y,length*.38,yaw

def fingerprint(u,actor):
    """手で動かされた林床を消さないように配置を記録する。"""
    from hashlib import sha256
    rows=[]
    for c in actor.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent):
        mesh=c.get_editor_property('static_mesh').get_path_name()
        for i in range(c.get_instance_count()):
            t=c.get_instance_transform(i,True)
            rows.append((mesh,*(round(v*100) for v in t.translation.to_tuple()),
                         *(round(v*10000) for v in t.rotation.to_tuple()+t.scale3d.to_tuple())))
    return 'EvsLayout_'+sha256(repr(sorted(rows)).encode()).hexdigest()

LABELS=('Morning_ForestLitter','Morning_ForestBrush')
KEYS={'BeechFern_04','BeechFern_15','CloverVarieties_02','KikuyuGrass_01',
      'DeadLeaves_04','DeadLeaves_10','MossyLog','HovsBeachRock','Elderberry_02','Elderberry_05'}

def mesh_path(key):
    if key not in KEYS:raise ValueError('未登録の林床 '+key)
    return '/Game/Evs/Art/Quixel/'+('' if key in ('MossyLog','HovsBeachRock') else 'Plants/')+'SM_'+key

def rows(u,actors,record=None):
    for label in LABELS:
        a,=[o for o in actors if o.get_actor_label()==label]
        if a.get_actor_enable_collision() or not a.actor_has_tag('EvsForestGenerated'):
            raise RuntimeError('林床の所有者が異なります '+label)
        if record is not None and not a.actor_has_tag('EvsForestState_'+record['digest']):
            raise RuntimeError('地図と林床の記録が別の版です')
        for comp in a.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent):
            mesh=comp.get_editor_property('static_mesh')
            key=mesh.get_name().removeprefix('SM_')
            if mesh.get_path_name()!=mesh_path(key)+'.SM_'+key:raise RuntimeError('手動のメッシュ変更 '+key)
            if str(comp.get_collision_profile_name())!='NoCollision' or not comp.get_editor_property('visible'):
                raise RuntimeError('林床の設定が変更されています')
            for i in range(comp.get_instance_count()):
                t=comp.get_instance_transform(i,True)
                yield [key,*t.translation.to_tuple(),*t.rotation.to_tuple(),*t.scale3d.to_tuple()]

def require_history(u,previous):
    if not previous:return
    if len(previous)!=len(LABELS) or {a.get_actor_label() for a in previous}!=set(LABELS):
        raise RuntimeError('林床の片方が欠けているか、重複しています')
    for a in previous:
        if any(str(tag).startswith('EvsForestState_') for tag in a.get_editor_property('tags')):
            raise RuntimeError('林床の個体記録が必要です。地図と同時に退避した章の記録を指定してください')
        if not a.actor_has_tag('EvsForestGenerated') or not a.actor_has_tag(fingerprint(u,a)):
            raise RuntimeError('林床に手修正があります。置換を中止')

def checkpoint(u,actors,record):
    from forest_edits import observe
    return observe(record,rows(u,actors,record))

def seat_point(u,world,ignore,mesh,key,x,y,size,yaw,*,height_range_cm=(9000,-5000)):
    V=u.Vector
    top,bottom=height_range_cm
    hit=u.SystemLibrary.line_trace_single(world,V(x*100,y*100,top),V(x*100,y*100,bottom),u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
    if not hit or not isinstance(hit.to_tuple()[9],u.LandscapeProxy):raise RuntimeError((x,y))
    p,normal=hit.to_tuple()[4],hit.to_tuple()[6]
    bounds=mesh.get_bounds()
    e=bounds.box_extent
    ground=key.startswith('Dead') or key in ('MossyLog','HovsBeachRock')
    scale=50*size/(max(e.x,e.y) if ground else e.z)
    if ground:
        rot=u.MathLibrary.make_rot_from_zx(normal,V(cos(yaw*.0174533),sin(yaw*.0174533),0))
        base=bounds.origin.z-e.z
        depth=.48*e.z if key=='HovsBeachRock' else .31*e.z if key=='MossyLog' else 0
        p=p-normal*((base+depth)*scale-.35)
    else:
        rot=u.Rotator(yaw=yaw)
        p.z-=scale*(bounds.origin.z-.93*e.z)+.65
    return reshape(u,u.Transform(p,rot,V(scale,scale,scale)),mesh,form(key,x,y))

def install(u,world,actors,geo,layers,log,persist=False,history=None):
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    V=u.Vector
    trees=stems(u,actors)
    log('幹',len(trees),trees)
    if not trees:raise RuntimeError('基準木なし')
    ignore=[o for o in actors if not isinstance(o,u.LandscapeProxy)]
    meshes={}
    batches=defaultdict(list)
    from forest_edits import plan,stamp
    previous=[o for o in actors if o.get_actor_label() in LABELS]
    tracking=history is not None
    if tracking and not persist:raise RuntimeError('配置記録には保存が必要です')
    record=history.get('forest') if tracking else None
    if record is not None and previous:record=checkpoint(u,actors,record)
    if record is not None and not previous and '-evsfreshworld' not in u.SystemLibrary.get_command_line().lower().split():
        raise RuntimeError('記録があるのに林床がありません。新しい地図への復元か確認してください')
    candidates,manual,removed=plan(record,clusters(geo,layers,trees))
    ids=defaultdict(list)
    for uid,(key,x,y,size,yaw) in candidates.items():
        ids[key].append(uid)
        if key not in meshes:
            asset=mesh_path(key)
            mesh=u.load_asset(asset)
            if not mesh:raise RuntimeError(asset)
            meshes[key]=mesh
            log(key,mesh.get_bounds().origin.to_tuple(),mesh.get_bounds().box_extent.to_tuple())
        batches[key].append(seat_point(u,world,ignore,meshes[key],key,x,y,size,yaw))
    for key,*values in manual:
        if key not in meshes:
            meshes[key]=u.load_asset(mesh_path(key))
            if not meshes[key]:raise RuntimeError(key)
        tr=u.Transform()
        tr.translation=V(*values[:3])
        tr.rotation=u.Quat(*values[3:7])
        tr.scale3d=V(*values[7:])
        batches[key].append(tr)
    ss=u.get_engine_subsystem(u.SubobjectDataSubsystem)
    labels=LABELS
    if previous:
        if not persist or len({a.get_actor_label() for a in previous})!=len(previous) or any(not a.actor_has_tag('EvsForestGenerated') for a in previous):
            raise RuntimeError('林床に同名の別配置があります')
        if record is None:require_history(u,previous)
        for a in previous:
            if not api.destroy_actor(a):raise RuntimeError('林床の更新失敗')
    result=[]
    for wood in (False,True):
        obj=api.spawn_actor_from_class(u.Actor,V(-92100,-299763,1730),transient=not persist)
        obj.set_actor_label(labels[int(wood)])
        if persist:
            obj.set_editor_property('tags',[u.Name('EvsForestGenerated')])
            obj.set_folder_path('EVS/美術/第01章/林床')
        obj.set_actor_enable_collision(False)
        for key,batch in batches.items():
            if (key in ('MossyLog','HovsBeachRock') or key.startswith('Elder'))!=wood:continue
            root=ss.k2_gather_subobject_data_for_instance(obj)[0]
            handle,err=ss.add_new_subobject(u.AddNewSubobjectParams(parent_handle=root,new_class=u.HierarchicalInstancedStaticMeshComponent))
            comp=u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
            if not comp:raise RuntimeError(str(err))
            comp.set_static_mesh(meshes[key])
            comp.set_collision_profile_name('NoCollision')
            comp.add_instances(batch,False,True,False)
            if comp.get_instance_count()!=len(batch):raise RuntimeError(key)
            log('林床',key,len(batch))
        if persist:obj.set_editor_property('tags',[u.Name('EvsForestGenerated'),u.Name(fingerprint(u,obj))])
        result.append(obj)
    if tracking:
        from forest_edits import signature
        from collections import Counter
        stored=defaultdict(list)
        for row in rows(u,result):stored[row[0]].append(row)
        auto={}
        extra=[]
        for key,batch in batches.items():
            if len(stored[key])!=len(batch):raise RuntimeError(key)
            auto.update(zip(ids[key],stored[key]))
            extra.extend(stored[key][len(ids[key]):])
        if Counter(map(signature,manual))!=Counter(map(signature,extra)):
            raise RuntimeError('手配置の復元が一致しません')
        snapshot=stamp(auto,removed,extra)
        for obj in result:
            obj.set_editor_property('tags',list(obj.get_editor_property('tags'))+[u.Name('EvsForestState_'+snapshot['digest'])])
        history['forest']=snapshot
        log('林床の自動・削除・手配置',len(auto),len(removed),len(extra))
    return result

def verify(u,actors,geo,layers,log,record=None):
    from collections import Counter
    trees=stems(u,actors)
    expected=Counter('SM_'+key for key,*_ in clusters(geo,layers,trees))
    if record is not None:
        from forest_edits import matches,plan
        selected,extra,_=plan(record,clusters(geo,layers,trees))
        if set(selected)!=set(record['auto']) or not matches(record,rows(u,actors,record)):
            raise RuntimeError('林床の生成点または手配置が不一致')
        expected=Counter('SM_'+row[0] for row in list(selected.values())+extra)
    elif not expected:raise RuntimeError('林床の基準がありません')
    actual=Counter()
    for label in ('Morning_ForestLitter','Morning_ForestBrush'):
        a,=[o for o in actors if o.get_actor_label()==label]
        if not a.actor_has_tag('EvsForestGenerated') or a.get_actor_enable_collision():raise RuntimeError(label)
        digest=fingerprint(u,a)
        log(label,digest)
        if not a.actor_has_tag(digest):raise RuntimeError('林床の配置差分 '+label)
        for comp in a.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent):
            if str(comp.get_collision_profile_name())!='NoCollision' or not comp.get_editor_property('visible'):raise RuntimeError(label)
            actual[comp.get_editor_property('static_mesh').get_name()]+=comp.get_instance_count()
    if actual!=expected:raise RuntimeError((actual,expected))
    log('林床の再照合',sum(actual.values()),dict(actual))
