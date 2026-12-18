"""川岸の林縁に、低い落ち葉の溜まりと折れ枝を配置する。単位は m。"""

from collections import Counter, defaultdict
from math import cos, hypot, sin, tau
from random import Random

from bank_vegetation import reshape
from forest_floor import fingerprint, mesh_path, seat_point, stems
from river_edge import FIELD_CENTER


LABEL = 'Morning_ForestLitterDetail'
TAG = 'EvsForestLitterDetail'
CULL_START_CM = 1800
CULL_END_CM = 2450


def points(geometry, layers, trees):
    width, height = geometry['size']
    ox, oy = geometry['origin']
    spacing = geometry['spacing']
    cx, cy = FIELD_CENTER
    occupied = set()

    def index(x, y):
        i, j = round((x-ox)/spacing), round((y-oy)/spacing)
        return j*width+i if 0 <= i < width and 0 <= j < height else None

    def cell(x, y):
        return round(x/.21), round(y/.21)

    for tx, ty in sorted(trees):
        if hypot(tx-cx, ty-cy) > 39:
            continue
        random = Random((round(tx*1000) * 73856093) ^ (round(ty*1000) * 19349663) ^ 28403)
        for patch in range(6):
            angle = random.uniform(0, tau)
            distance = random.uniform(.85, 4.8)
            ax, ay = tx + cos(angle)*distance, ty + sin(angle)*distance
            for member in range(12):
                x, y = random.gauss(ax, .57), random.gauss(ay, .34)
                size, yaw = random.uniform(.13, .29), random.uniform(0, 360)
                twig = member == 0 and patch in (0, 3)
                leaf = 'DeadLeaves_04' if random.random() < .61 else 'DeadLeaves_10'
                dx, dy = x-cx, y-cy
                if max(abs(.7508*dx-.6605*dy), abs(.6605*dx+.7508*dy)) >= 25:
                    continue
                k = index(x, y)
                if k is None:
                    continue
                if (layers['Trail'][k] > 4 or layers['Riverbed'][k] > 12
                        or max(layers['ForestFloor'][k], layers['BankGrowth'][k]) < 73
                        or hypot(x-tx, y-ty) < .42):
                    continue
                footprint = cell(x, y)
                if footprint in occupied:
                    continue
                occupied.add(footprint)
                yield ('MossyLog' if twig else leaf), x, y, size*(2.4 if twig else 1), yaw

    # 川底と川岸の重みが混じる斜面の裾。林の幹から遠い帯にも低い堆積を残す。
    for j in range(-24, 25):
        for i in range(-24, 25):
            random = Random((i*73856093) ^ (j*19349663) ^ 911034)
            along, across = i + random.uniform(-.33, .33), j + random.uniform(-.33, .33)
            x = cx + .7508*along + .6605*across
            y = cy - .6605*along + .7508*across
            k = index(x, y)
            if k is None:
                continue
            bank, bed = layers['BankGrowth'][k], layers['Riverbed'][k]
            if bank < 112 or not 12 <= bed <= 160:
                continue
            patch = .52 + .25*sin(.81*along+.38*across) + .17*cos(2.1*across)
            if random.random() > patch * min(1., (bank-94)/64):
                continue
            for _ in range(10):
                px, py = random.gauss(x, .44), random.gauss(y, .32)
                leaf = 'DeadLeaves_04' if random.random() < .64 else 'DeadLeaves_10'
                size, yaw = random.uniform(.16, .31), random.uniform(0, 360)
                dx, dy = px-cx, py-cy
                if max(abs(.7508*dx-.6605*dy), abs(.6605*dx+.7508*dy)) >= 25:
                    continue
                local = index(px, py)
                if (local is None or layers['Trail'][local] > 4 or layers['Riverbed'][local] > 160
                        or layers['BankGrowth'][local] < 112 or cell(px, py) in occupied):
                    continue
                occupied.add(cell(px, py))
                yield leaf, px, py, size, yaw


def saved_actor(actors):
    owners = [actor for actor in actors if actor.get_actor_label() == LABEL or actor.actor_has_tag(TAG)]
    if not owners:
        return None
    if len(owners) != 1 or owners[0].get_actor_label() != LABEL or not owners[0].actor_has_tag(TAG):
        raise RuntimeError('林床の細部の名前か所有者が変わりました')
    return owners[0]


def components(u, actor):
    return actor.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent)


def require_unedited(u, actor):
    if not actor:
        return
    settings_changed = any(
        str(comp.get_collision_profile_name()) != 'NoCollision'
        or not comp.get_editor_property('visible')
        or comp.get_editor_property('instance_start_cull_distance') != CULL_START_CM
        or comp.get_editor_property('instance_end_cull_distance') != CULL_END_CM
        for comp in components(u, actor)
    )
    if (settings_changed or actor.get_actor_enable_collision()
            or not actor.actor_has_tag(fingerprint(u, actor))):
        raise RuntimeError('林床の細部に手修正があります。別アクターに退避してください')


def verify(u, actors, geometry, layers, log):
    actor = saved_actor(actors)
    expected = Counter('SM_'+key for key, *_ in points(geometry, layers, stems(u, actors)))
    if not actor or not expected:
        raise RuntimeError('林床の細部を確認できません')
    require_unedited(u, actor)
    actual = Counter()
    for comp in components(u, actor):
        mesh = comp.get_editor_property('static_mesh')
        key = mesh.get_name()
        if mesh.get_path_name() != mesh_path(key.removeprefix('SM_'))+'.'+key:
            raise RuntimeError('林床の細部の設定が変わりました '+key)
        actual[key] += comp.get_instance_count()
    if actual != expected:
        raise RuntimeError(('林床の細部の配置不一致', actual, expected))
    log('林床の落ち葉と折れ枝', sum(actual.values()), dict(actual))
    return actual


def install(u, world, actors, geometry, layers, log):
    previous = saved_actor(actors)
    require_unedited(u, previous)
    rows = list(points(geometry, layers, stems(u, actors)))
    if not rows:
        raise RuntimeError('選んだ範囲に地表と樹木の重なりがありません')
    meshes, batches = {}, defaultdict(list)
    ignore = [actor for actor in actors if not isinstance(actor, u.LandscapeProxy)]
    for key, x, y, size, yaw in rows:
        if key not in meshes:
            meshes[key] = u.load_asset(mesh_path(key))
            if not meshes[key]:
                raise RuntimeError(mesh_path(key))
        mesh = meshes[key]
        transform = seat_point(u, world, ignore, mesh, key, x, y, size, yaw)
        # 接地点を固定し、葉の反りを抑えて地面に沿わせる。
        batches[key].append(reshape(u, transform, mesh, (1., .56 if key.startswith('Dead') else .78)))
    api = u.get_editor_subsystem(u.EditorActorSubsystem)
    ss = u.get_engine_subsystem(u.SubobjectDataSubsystem)
    obj = api.spawn_actor_from_class(u.Actor, u.Vector(FIELD_CENTER[0]*100, FIELD_CENTER[1]*100, 0))
    obj.set_actor_enable_collision(False)
    obj.set_folder_path('EVS/美術/第01章/林床')
    try:
        for key, transforms in batches.items():
            root = ss.k2_gather_subobject_data_for_instance(obj)[0]
            handle, error = ss.add_new_subobject(u.AddNewSubobjectParams(
                parent_handle=root, new_class=u.HierarchicalInstancedStaticMeshComponent))
            comp = u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
            if not comp:
                raise RuntimeError(str(error))
            comp.set_static_mesh(meshes[key])
            comp.set_collision_profile_name('NoCollision')
            comp.set_cull_distances(CULL_START_CM, CULL_END_CM)
            comp.add_instances(transforms, False, True, False)
            if comp.get_instance_count() != len(transforms):
                raise RuntimeError(key)
        obj.set_editor_property('tags', [u.Name(TAG), u.Name(fingerprint(u, obj))])
        if previous and not api.destroy_actor(previous):
            raise RuntimeError('林床の細部を更新できません')
    except Exception:
        api.destroy_actor(obj)
        raise
    obj.set_actor_label(LABEL)
    return verify(u, api.get_all_level_actors(), geometry, layers, log)
