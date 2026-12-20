"""流れに沿う礫の溜まりを既存の川底の塗装から作る。"""

from collections import defaultdict
from hashlib import sha256
from math import ceil, cos, floor, radians, sin
from random import Random

from forest_floor import fingerprint


LABEL = 'Morning_RiverStoneBars'
TAG = 'EvsRiverStoneBars'
CENTER = (-804.0, -3101.4)
FLOW = (0.7508, -0.6605)
HALF_SIZE = 24.8
LAYERS = ('Riverbed', 'RiverMoisture', 'Trail')
ART = '/Game/Evs/Art/'
MESHES = {
    label: ART+f'Ground/Sediment/{label}/StaticMeshes/{label}'
    for label in ('SM_EvsWaterworn_v2_0','SM_EvsWaterworn_v2_1','SM_EvsWaterworn_v2_2')
}
MESHES['SM_HovsBeachRock'] = ART+'Quixel/SM_HovsBeachRock'


def deposits(geometry, layers, excluded, *, reach=None):
    ox, oy = geometry['origin']
    width, height = geometry['size']
    spacing = geometry['spacing']
    beds, trails = layers['Riverbed'], layers['Trail']
    wet = layers['RiverMoisture']
    if reach is None:
        rng = Random(451987)
        cx, cy = CENTER
        fx, fy = FLOW
        yaw_base, side_scale, segments = -41.35, 1., 11
        starts = (-22.5+4.4*segment for segment in range(segments))
    else:
        seed = int.from_bytes(sha256(reach.region_id.casefold().encode('ascii')).digest()[:8],'big')
        rng = Random(seed)
        cx, cy = reach.center
        angle = radians(reach.yaw)
        fx, fy = cos(angle), sin(angle)
        yaw_base, side_scale = reach.yaw, (reach.half_width-7)/7
        segments = max(2,round(2*reach.half_length/4.4))
        step = 2*reach.half_length/segments
        starts = ((segment+.5)*step-reach.half_length for segment in range(segments))
    starts = tuple(starts)
    for lane, side in enumerate((-6.0, -3.1, 1.9, 4.9, 7.0, -1.05, .68)):
        fine = lane>=5
        for start in starts:
            along = start+rng.uniform(-1.55, 1.55)
            across = side*side_scale+rng.uniform(-.58, .58)
            if rng.random()<(.34 if fine else .19):
                continue
            length = rng.uniform(1.1, 2.65)
            spread = rng.uniform(.33, .86)
            for index in range(rng.randrange(42, 78)):
                s, t = rng.gauss(0, .67), rng.gauss(0, .61)
                if s*s+t*t>3.6:
                    continue
                a = along+s*length
                b = across+t*spread+.7*sin(a*.34+lane*.64)
                x, y = cx+fx*a-fy*b, cy+fy*a+fx*b
                near_core = max(0., 1.-.32*(s*s+t*t))
                chance = rng.random()
                rocky = not fine and index<4 and near_core>.56 and rng.random()<.57
                label = 'SM_HovsBeachRock' if rocky else 'SM_EvsWaterworn_v2_'+str(rng.randrange(3))
                diameter = (rng.uniform(29,56) if rocky else 6+31*rng.random()**2.75)*(.65+.35*near_core)
                if fine:
                    diameter *= .65
                yaw = yaw_base+rng.gauss(0,30) if rng.random()<.68 else rng.uniform(-180,180)
                thickness, exposed = rng.uniform(.64,1.08), rng.uniform(.53,.82)
                gx, gy = round((x-ox)/spacing), round((y-oy)/spacing)
                inside = (max(abs(x-cx),abs(y-cy))<HALF_SIZE if reach is None else
                          abs(a)<reach.half_length and abs(b)<reach.half_width-7)
                if not (inside and 0<=gx<width and 0<=gy<height):
                    continue
                pixel = gy*width+gx
                if beds[pixel]<150 or trails[pixel]>10 or excluded[pixel]:
                    continue
                if chance>(.58+.42*near_core)*(.82+.18*wet[pixel]/255):
                    continue
                yield label, x, y, diameter, yaw, thickness, exposed


def placed(u, world, geometry, layers, excluded, *, reach=None):
    batches = defaultdict(list)
    meshes = {name:u.load_asset(path) for name,path in MESHES.items()}
    if not all(meshes.values()):
        raise RuntimeError('川底の礫のメッシュがありません')
    V = u.Vector
    for name, x, y, diameter, yaw, thickness, exposed in deposits(geometry,layers,excluded,reach=reach):
        hit = u.SystemLibrary.line_trace_single(
            world,V(x*100,y*100,9000),V(x*100,y*100,-5000),u.TraceTypeQuery.ECC_VISIBILITY,
            True,[],u.DrawDebugTrace.NONE,True)
        if not hit:
            continue
        parts = hit.to_tuple()
        normal = parts[6]
        if not isinstance(parts[9],u.LandscapeProxy) or normal.z<.86:
            continue
        bounds = meshes[name].get_bounds()
        size = diameter/(2*max(bounds.box_extent.x,bounds.box_extent.y))
        flat_size = min(size*thickness,24./(2*bounds.box_extent.z*exposed))
        bottom = bounds.origin.z-bounds.box_extent.z
        sink = bottom+2*bounds.box_extent.z*(1-exposed)
        origin = parts[4]-normal*(flat_size*sink)
        rotation = u.MathLibrary.make_rot_from_zx(normal,V(cos(radians(yaw)),sin(radians(yaw)),0))
        batches[name].append(u.Transform(origin,rotation,V(size,size,flat_size)))
    return meshes,batches


def exclusion(lab, registry, geometry):
    from ground_chapter import chapter

    actual,_,_,excluded = chapter(lab,registry,[])
    if actual!=geometry:
        raise RuntimeError('川底の礫と地表の範囲が一致しません')
    return excluded


def affected(geometry, before, after):
    width,height = geometry['size']
    ox,oy = geometry['origin']
    spacing = geometry['spacing']
    cx,cy = CENTER
    border = HALF_SIZE+spacing*.5
    left = max(0, floor((cx-border-ox)/spacing))
    right = min(width, ceil((cx+border-ox)/spacing)+1)
    low = max(0, floor((cy-border-oy)/spacing))
    high = min(height, ceil((cy+border-oy)/spacing)+1)
    for key in LAYERS:
        if before[key]!=after[key]:
            for row in range(low,high):
                span = slice(row*width+left,row*width+right)
                if before[key][span]!=after[key][span]:
                    return True
    return False


def owner(u, actors, *, reach=None):
    suffix = '_'+reach.region_id if reach is not None else ''
    label, tag = LABEL+suffix, TAG+suffix
    matches = [actor for actor in actors if actor.actor_has_tag(tag) or actor.get_actor_label()==label]
    if len(matches)>1:
        raise RuntimeError('川底の礫が重複しています')
    old = matches[0] if matches else None
    if old and (old.get_actor_label()!=label or not old.actor_has_tag(tag)
                or old.get_actor_enable_collision() or not old.actor_has_tag(fingerprint(u,old))):
        raise RuntimeError('川底の礫に手編集があるため置き換えません')
    return old


def update_surface(u, actor, geometry, layers, expected, *, enabled, verify=False):
    """材質だけを切り替える場合、保存済みの礫の変換は変更しない。"""
    import river_stone_surface

    components = actor.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent) if actor else []
    actual = {part.get_editor_property('static_mesh').get_name():part.get_instance_count() for part in components}
    if actual!=expected or any(str(part.get_collision_profile_name())!='NoCollision' for part in components):
        raise RuntimeError('保存した礫の内訳が一致しません')
    rounded = [part for part in components if part.get_editor_property('static_mesh').get_name().startswith('SM_EvsWaterworn')]
    if enabled and rounded:
        surface = river_stone_surface.material(u,verify=verify)
        for part in rounded:
            river_stone_surface.apply(u,part,geometry,layers,surface=surface,verify=verify)
    elif not enabled and not verify:
        for part in rounded:
            part.set_num_custom_data_floats(0)
            part.set_material(0,part.get_editor_property('static_mesh').get_material(0))
    return actual


def update(u, world, actors, geometry, layers, excluded, log, *, verify=False, reach=None, enabled=True, wet_stones=False):
    old = owner(u,actors,reach=reach)
    meshes,batches = placed(u,world,geometry,layers,excluded,reach=reach) if enabled else ({},{})
    expected = {name:len(values) for name,values in batches.items()}
    wet = wet_stones and any(name.startswith('SM_EvsWaterworn') for name in batches)
    if wet:
        import river_stone_surface
        surface = river_stone_surface.material(u,verify=verify)
    if verify:
        components = old.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent) if old else []
        actual = {item.get_editor_property('static_mesh').get_name():item.get_instance_count() for item in components}
        if actual!=expected or any(str(item.get_collision_profile_name())!='NoCollision' for item in components):
            raise RuntimeError('川底の礫の塗装と配置が一致しません')
        if wet:
            for component in components:
                mesh = component.get_editor_property('static_mesh')
                if mesh.get_name().startswith('SM_EvsWaterworn'):
                    river_stone_surface.apply(u,component,geometry,layers,verify=True,surface=surface)
        log(f'川底の礫の溜まりを照合 {actual}')
        return actual
    api = u.get_editor_subsystem(u.EditorActorSubsystem)
    if not batches:
        if old and not api.destroy_actor(old):
            raise RuntimeError('古い礫を消去できません')
        return expected
    ss = u.get_engine_subsystem(u.SubobjectDataSubsystem)
    suffix = '_'+reach.region_id if reach is not None else ''
    label, tag = LABEL+suffix, TAG+suffix
    center = reach.center if reach is not None else CENTER
    actor = api.spawn_actor_from_class(u.Actor,u.Vector(*(v*100 for v in center),0))
    actor.set_actor_label('Pending_'+label)
    actor.set_folder_path('EVS/美術/川底' if reach is not None else 'EVS/美術/第01章/川底')
    actor.set_actor_enable_collision(False)
    try:
        for name,values in sorted(batches.items()):
            root = ss.k2_gather_subobject_data_for_instance(actor)[0]
            handle,error = ss.add_new_subobject(u.AddNewSubobjectParams(
                parent_handle=root,new_class=u.HierarchicalInstancedStaticMeshComponent))
            component = u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
            if not component:
                raise RuntimeError(str(error))
            component.set_static_mesh(meshes[name])
            component.set_collision_profile_name('NoCollision')
            component.set_cull_distances(3500,5300)
            component.add_instances(values,False,True,False)
            if component.get_instance_count()!=len(values):
                raise RuntimeError('川底の礫を配置できません '+name)
            if wet and name.startswith('SM_EvsWaterworn'):
                river_stone_surface.apply(u,component,geometry,layers,surface=surface)
        actor.set_editor_property('tags',[u.Name(tag),u.Name(fingerprint(u,actor))])
    except Exception:
        api.destroy_actor(actor)
        raise
    if old and not api.destroy_actor(old):
        api.destroy_actor(actor)
        raise RuntimeError('川底の礫を置き換えられません')
    actor.set_actor_label(label)
    log(f'川底の礫の溜まりを配置 {expected}')
    return expected
