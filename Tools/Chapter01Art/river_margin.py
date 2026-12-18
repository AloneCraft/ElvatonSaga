"""川岸と川底が重なる場所に低い植生と堆積を置く。寸法はm。"""
from collections import Counter, defaultdict
from math import cos, floor, radians, sin
from random import Random

from forest_floor import fingerprint, mesh_path, seat_point
from river_edge import FIELD_CENTER
from river_relief import PaintedBar

LABEL = 'Morning_RiverMargin'
TAG = 'EvsRiverMargin'
CULL_START = 2300
CULL_END = 3150
FRAME = dict(position_m=FIELD_CENTER, yaw_deg=-41.34)


def points(geometry, layers, excluded, *, frame=FRAME):
    width, height = geometry['size']
    ox, oy = geometry['origin']
    spacing = geometry['spacing']
    if len(excluded) != width*height:
        raise ValueError('川岸の配置除外範囲の寸法が塗装と異なります')
    cx, cy = frame['position_m'][:2]
    angle = radians(frame['yaw_deg'])
    c, s = cos(angle), sin(angle)
    seen = set()

    def sample(x, y):
        u, v = (x-ox)/spacing, (y-oy)/spacing
        col, row = floor(u), floor(v)
        if not (0 <= col < width-1 and 0 <= row < height-1):
            return None
        nearest = round(v)*width+round(u)
        if excluded[nearest] or layers['Trail'][nearest] > 3:
            return None
        fx, fy = u-col, v-row
        idx = row*width+col
        corners = (idx, idx+1, idx+width, idx+width+1)
        weights = ((1-fx)*(1-fy), fx*(1-fy), (1-fx)*fy, fx*fy)
        return tuple(sum(layers[key][i]*w for i,w in zip(corners,weights))/255
                     for key in ('BankGrowth','Riverbed','RiverMoisture','Trail'))

    for along in range(-24, 25):
        for across in range(-23, 24):
            rng = Random((along*73856093) ^ (across*19349663) ^ 47011)
            a = along + rng.uniform(-.48,.48)
            b = across + rng.uniform(-.48,.48)
            patch = .53 + .25*sin(1.12*a+.36*b) + .19*cos(1.38*b-.23*a)
            for _ in range(24):
                local_a = a+rng.gauss(0,.48)
                local_b = b+rng.gauss(0,.34)
                draw, species, amount, yaw = (rng.random() for _ in range(4))
                distance = max(abs(local_a),abs(local_b))
                if distance >= 25:
                    continue
                x,y = cx+c*local_a-s*local_b, cy+s*local_a+c*local_b
                footprint = round(x/.24),round(y/.24)
                coverage = sample(x,y)
                if coverage is None or footprint in seen:
                    continue
                bank, bed, wet, trail = coverage
                # 岸と川底が重なる肩の部分に限り、川底の中心には置かない。
                shore = min(1.,(bank-.10)/.34,(bed-.075)/.16,(.79-bed)/.32)
                if trail>.025 or draw >= shore*patch*min(1.,(25-distance)/3):
                    continue
                if species < .56 and bed < .67 and bank > .19 and wet > .12:
                    key = 'KikuyuGrass_01' if species < .40 else 'CloverVarieties_02'
                    size = (.095+.132*amount)*(.54+.46*min(1.,bank+wet))
                elif species < .84:
                    key = 'DeadLeaves_04' if species < .40 else 'DeadLeaves_10'
                    size = .14+.18*amount
                else:
                    key = 'HovsBeachRock'
                    size = .046+.118*amount
                seen.add(footprint)
                yield key,x,y,size,yaw*360


def owner(actors):
    found = [actor for actor in actors if actor.get_actor_label()==LABEL or actor.actor_has_tag(TAG)]
    if not found:
        return None
    if len(found)!=1 or found[0].get_actor_label()!=LABEL or not found[0].actor_has_tag(TAG):
        raise RuntimeError('川岸の小物の所有者が不一致です')
    return found[0]


def mask(excluded, manual):
    return bytes(a or b for a,b in zip(excluded,manual,strict=True))


def unchanged(u, actor):
    if actor and (actor.get_actor_enable_collision() or not actor.actor_has_tag(fingerprint(u,actor))
                  or any(str(component.get_collision_profile_name())!='NoCollision'
                         or not component.get_editor_property('visible')
                         or component.get_editor_property('instance_start_cull_distance')!=CULL_START
                         or component.get_editor_property('instance_end_cull_distance')!=CULL_END
                         for component in actor.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent))):
        raise RuntimeError('川岸の小物に手修正があります。手配置用のアクターへ移してください')


def verify(u, actors, geometry, layers, excluded):
    actor = owner(actors)
    unchanged(u,actor)
    expected = Counter(key for key,*_ in points(geometry,layers,excluded))
    if not expected:
        if actor:
            raise RuntimeError('配置対象外に川岸の小物が残っています')
        return expected
    if not actor:
        raise RuntimeError('川岸の小物の配置がありません')
    actual = Counter()
    for component in actor.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent):
        mesh = component.get_editor_property('static_mesh')
        key = mesh.get_name().removeprefix('SM_')
        if mesh.get_path_name()!=mesh_path(key)+'.SM_'+key:
            raise RuntimeError('川岸の小物の設定が異なります '+key)
        actual[key] += component.get_instance_count()
    if actual!=expected:
        raise RuntimeError(('川岸の小物の数が異なります',expected,actual))
    return actual


def install(u, world, actors, geometry, layers, excluded, *, replace=False):
    previous = owner(actors)
    if previous and not replace:
        return verify(u,actors,geometry,layers,excluded)
    unchanged(u,previous)
    api = u.get_editor_subsystem(u.EditorActorSubsystem)
    placements = list(points(geometry,layers,excluded))
    if not placements:
        if previous and not api.destroy_actor(previous):
            raise RuntimeError('不要になった川岸の小物を取り除けません')
        return Counter()
    bar = PaintedBar(FRAME,geometry,layers,150,75,.16,ridges=True)
    ignore = [actor for actor in actors if not isinstance(actor,u.LandscapeProxy)]
    batches, meshes = defaultdict(list), {}
    for key,x,y,size,yaw in placements:
        if key not in meshes:
            meshes[key] = u.load_asset(mesh_path(key))
            if not meshes[key]:
                raise RuntimeError(mesh_path(key))
        transform = seat_point(u,world,ignore,meshes[key],key,x,y,size,yaw)
        transform.translation += u.Vector(0,0,bar.height(x,y))
        batches[key].append(transform)
    subsystem = u.get_engine_subsystem(u.SubobjectDataSubsystem)
    actor = api.spawn_actor_from_class(u.Actor,u.Vector(FIELD_CENTER[0]*100,FIELD_CENTER[1]*100,0))
    actor.set_actor_enable_collision(False)
    actor.set_folder_path('EVS/美術/第01章/岸辺')
    try:
        root = subsystem.k2_gather_subobject_data_for_instance(actor)[0]
        for key,transforms in batches.items():
            handle,error = subsystem.add_new_subobject(u.AddNewSubobjectParams(
                parent_handle=root,new_class=u.HierarchicalInstancedStaticMeshComponent))
            component = u.SubobjectDataBlueprintFunctionLibrary.get_object(subsystem.k2_find_subobject_data_from_handle(handle))
            if not component:
                raise RuntimeError(str(error))
            component.set_static_mesh(meshes[key])
            component.set_collision_profile_name('NoCollision')
            component.set_cull_distances(CULL_START,CULL_END)
            component.add_instances(transforms,False,True,False)
            if component.get_instance_count()!=len(transforms):
                raise RuntimeError('川岸の小物の配置数が異なります '+key)
        actor.set_editor_property('tags',[u.Name(TAG),u.Name(fingerprint(u,actor))])
        if previous and not api.destroy_actor(previous):
            raise RuntimeError('川岸の小物を更新できません')
    except Exception:
        api.destroy_actor(actor)
        raise
    actor.set_actor_label(LABEL)
    return verify(u,api.get_all_level_actors(),geometry,layers,excluded)
