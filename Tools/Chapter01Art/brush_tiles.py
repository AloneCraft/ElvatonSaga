"""手塗り部分の補助配置。検証用の地図でのみUEに反映する。"""
from collections import Counter,defaultdict
from hashlib import sha256
from pathlib import Path
from bank_vegetation import is_bank_tree
from forest_floor import fingerprint,mesh_path,seat_point
from paint_details import Occupied,SIDE,build

OWNER='EvsBrushDetail'
PREFIX='Morning_PaintTile_'

def name(block):
    return PREFIX+str(block[0])+'_'+str(block[1])

def source_tag(points):
    return 'EvsBrushInput_'+sha256(repr(points).encode()).hexdigest()

def occupied(u,actors):
    def positions():
        for actor in actors:
            if actor.get_actor_label() not in ('Morning_ForestBrush','Morning_RiverEdgeGravel',
                                              'Morning_MeadowAndShingle','Morning_RiverEdgePlants'):continue
            for c in actor.get_components_by_class(u.InstancedStaticMeshComponent):
                key=c.get_editor_property('static_mesh').get_name()
                if not is_bank_tree(key) and not key.startswith(('SM_Elderberry','SM_HovsBeachRock','SM_MossyLog')):continue
                for i in range(c.get_instance_count()):
                    p=c.get_instance_transform(i,True).translation
                    yield p.x/100,p.y/100
    return Occupied(positions())

def existing(u,actors):
    result={}
    for obj in actors:
        label=obj.get_actor_label()
        if not label.startswith(PREFIX):continue
        if not obj.actor_has_tag(OWNER) or obj.get_actor_enable_collision() or label in result:
            raise RuntimeError('同名の配置か当たりの変更 '+label)
        if not obj.actor_has_tag(fingerprint(u,obj)):raise RuntimeError('直接編集された区画 '+label)
        for c in obj.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent):
            if str(c.get_collision_profile_name())!='NoCollision' or not c.get_editor_property('visible'):
                raise RuntimeError('区画の表示か当たりの変更 '+label)
        result[label]=obj
    return result

def check(u,actors,desired):
    actual=existing(u,actors)
    if actual.keys()!={name(k) for k in desired}:raise RuntimeError('手塗り区画の不一致')
    for block,points in desired.items():
        obj=actual[name(block)]
        totals=Counter()
        for c in obj.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent):
            totals[c.get_editor_property('static_mesh').get_name()]+=c.get_instance_count()
        if totals!=Counter('SM_'+p[0] for p in points) or not obj.actor_has_tag(source_tag(points)):
            raise RuntimeError('区画と地表の不一致 '+name(block))
    return actual


def seat_batches(u,world,actors,desired,*,height_range_cm=(9000,-5000),resolve_mesh=mesh_path):
    ignore=[a for a in actors if not isinstance(a,u.LandscapeProxy)]
    prepared={}
    meshes={}
    for block,points in desired.items():
        batches=defaultdict(list)
        for key,x,y,size,yaw in points:
            if key not in meshes:
                meshes[key]=u.load_asset(resolve_mesh(key))
                if not meshes[key]:raise RuntimeError(key)
            batches[key].append(seat_point(u,world,ignore,meshes[key],key,x,y,size,yaw,height_range_cm=height_range_cm))
        prepared[block]=[(meshes[key],transforms) for key,transforms in batches.items()]
    return prepared


def sync(u,world,actors,geo,desired,log,verify=False,force=False):
    root=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
    if root.parts[-3:]!=('Work','Scratch','PaintLab') or world.get_name()!='L_EvsWorld_W1':
        raise RuntimeError('検証用のW1専用')
    if verify:
        check(u,actors,desired)
        return
    old=existing(u,actors)
    fresh={k:p for k,p in desired.items() if force or name(k) not in old or not old[name(k)].actor_has_tag(source_tag(p))}
    keep={name(k) for k in desired.keys()-fresh.keys()}
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    ss=u.get_engine_subsystem(u.SubobjectDataSubsystem)
    prepared=seat_batches(u,world,actors,fresh)
    born=[]
    try:
        for block,batches in prepared.items():
            xy=[(v+(SIDE*k+(SIDE-1)*.5)*geo['spacing'])*100 for k,v in zip(block,geo['origin'])]
            a=api.spawn_actor_from_class(u.Actor,u.Vector(*xy,0))
            born.append((block,a))
            a.set_actor_enable_collision(False)
            a.set_folder_path('EVS/美術/第01章/手塗り')
            for mesh,things in batches:
                root_node=ss.k2_gather_subobject_data_for_instance(a)[0]
                handle,err=ss.add_new_subobject(u.AddNewSubobjectParams(parent_handle=root_node,new_class=u.HierarchicalInstancedStaticMeshComponent))
                comp=u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
                if not comp:raise RuntimeError(str(err))
                comp.set_static_mesh(mesh)
                comp.set_collision_profile_name('NoCollision')
                comp.add_instances(things,False,True,False)
                if comp.get_instance_count()!=len(things):raise RuntimeError(mesh.get_name())
            a.set_editor_property('tags',[u.Name(OWNER),u.Name(source_tag(desired[block])),u.Name(fingerprint(u,a))])
    except Exception:
        for _,obj in born:
            if not api.destroy_actor(obj):raise RuntimeError('作成途中の区画が残っています')
        raise
    for label,obj in old.items():
        if label not in keep and not api.destroy_actor(obj):raise RuntimeError('区画更新失敗 '+label)
    for block,obj in born:obj.set_actor_label(name(block))
    check(u,api.get_all_level_actors(),desired)
    log('手塗り区画の保持・作成・撤去',len(keep),len(born),len(old)-len(keep))

def update(u,world,actors,state,excluded,log,verify=False,force=False):
    desired=build(state,excluded,occupied(u,actors))
    sync(u,world,actors,state.geometry,desired,log,verify,force)
    log('塗装に応じた補助配置',len(desired),sum(map(len,desired.values())))
    return desired
