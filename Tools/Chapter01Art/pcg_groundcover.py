"""保存済みのPCG樹木と地表の塗装から、当たりなしの林床を作る。単位はm。"""

from collections import defaultdict
from math import cos, floor, hypot, isfinite, sin, tau
from random import Random
from re import fullmatch

from paint_masks import validate
from surface import noise


TAG = 'EvsPcgGroundcover'
PREFIX = 'Morning_PcgGroundcover_'
PATCH_TAG = 'EvsPcgGroundcoverPatch'
PATCH_PREFIX = 'Morning_PcgGroundcoverPatch_'
SETTLEMENT_TAG = 'EvsVillageGroundcover'
SETTLEMENT_PREFIX = 'Morning_VillageGroundcover_'
TILE_M = 64
LAYERS = {'ForestFloor', 'BankGrowth', 'Meadow', 'Riverbed', 'Trail'}


def chapter_reservations(registry):
    from ground_chapter import read
    from river_edge import FIELD_CENTER

    market = read(registry/'W1.json')['frames']['Market']['position_m']
    return [(*FIELD_CENTER, 56), (*market[:2], 26)]


def chapter_patches():
    # 上流の岩列の手前と林の縁。半径の外側5mで徐々に密度を落とす。
    from market_verge import PCG_PATCHES

    return [(-858., -3097., 25.), *PCG_PATCHES]


def patch_candidates(geometry, layers, excluded, patches):
    validate(geometry, layers)
    validate(geometry, {'exclude': excluded})
    width, height = geometry['size']
    ox, oy = geometry['origin']
    spacing = geometry['spacing']
    step = .47
    cells = set()
    for cx, cy, radius in patches:
        for i in range(floor((cx-radius)/step), floor((cx+radius)/step)+1):
            for j in range(floor((cy-radius)/step), floor((cy+radius)/step)+1):
                cells.add((i, j))
    for i, j in sorted(cells):
        random = Random((i*73856093) ^ (j*19349663) ^ 73449)
        x, y = step*(i+random.random()), step*(j+random.random())
        feather = max(min(1., (radius-hypot(x-cx, y-cy))/5) for cx, cy, radius in patches)
        gx, gy = round((x-ox)/spacing), round((y-oy)/spacing)
        if feather <= 0 or not (0 <= gx < width and 0 <= gy < height):
            continue
        k = gy*width+gx
        if excluded[k] or layers['Trail'][k] > 4 or layers['Riverbed'][k] > 12:
            continue
        forest, bank, meadow = (layers[name][k] for name in ('ForestFloor', 'BankGrowth', 'Meadow'))
        cover = max(forest, bank, meadow)/255
        wave = .66+.22*sin(.54*x+.74*y)+.12*cos(1.34*y-.29*x)
        if cover < .27 or random.random() > feather*cover*wave:
            continue
        species = random.random()
        if forest > 118:
            key, size = ('DeadLeaves_10', .13) if species < .63 else ('BeechFern_15', .25)
        elif species < .17 and wave > .68:
            key, size = 'BeechFern_04', .31
        elif species < .72:
            key, size = 'CloverVarieties_02', .19
        elif species < .97:
            key, size = 'DeadLeaves_04', .11
        else:
            key, size = 'HovsBeachRock', .24
        yield key, x, y, size*random.uniform(.72, 1.42), random.uniform(0, 360)


def candidates(geometry, layers, excluded, anchors, reserved=()):
    """座標の種で決める。隣の樹木や別のタイルを変更しても抽選をやり直さない。"""
    validate(geometry, layers)
    validate(geometry, {'exclude': excluded})
    if not LAYERS <= layers.keys() or geometry['spacing'] <= 0:
        raise ValueError('林床に必要な地表の層がありません')
    width, height = geometry['size']
    ox, oy = geometry['origin']
    spacing = geometry['spacing']
    for tx, ty in sorted(set(anchors)):
        random = Random(f'pcg-floor:{round(tx*1000)}:{round(ty*1000)}')
        for rank in range(9):
            angle = random.uniform(0, tau)
            distance = random.uniform(.5, 3.8)
            x, y = tx + cos(angle)*distance, ty + sin(angle)*distance
            yaw, size, gate = random.uniform(0, 360), random.uniform(.20, .37), random.random()
            j, i = round((y-oy)/spacing), round((x-ox)/spacing)
            if not (0 <= i < width and 0 <= j < height):
                continue
            k = j*width+i
            if (excluded[k] or layers['Trail'][k] > 4 or layers['Riverbed'][k] > 12
                    or any(hypot(x-rx, y-ry) < radius for rx, ry, radius in reserved)):
                continue
            forest, bank, meadow = (layers[name][k] for name in ('ForestFloor', 'BankGrowth', 'Meadow'))
            cover = max(forest, round(bank*.66), round(meadow*.40))
            if cover < 42 or gate > cover/255:
                continue
            if rank == 0 and forest >= 135:
                key, size = 'Elderberry_02', size*1.7
            elif rank in (1, 2) or forest > bank and rank in (3, 4):
                key = 'BeechFern_04' if rank % 2 else 'BeechFern_15'
            elif forest > meadow and rank % 2:
                key = 'DeadLeaves_04'
            else:
                key = 'KikuyuGrass_01'
            yield key, x, y, size, yaw


def settlement_candidates(geometry, layers, excluded, profile, reserved=()):
    """既存の塗装に沿って、丈の低い草と小石を村の空き地に足す。"""
    validate(geometry, layers)
    validate(geometry, {'exclude': excluded})
    width, height = geometry['size']
    xmin, ymin = geometry['origin']
    spacing = geometry['spacing']
    step, density, seed, fade = (profile[key] for key in ('stepM', 'density', 'seed', 'edgeFadeM'))
    patches = profile['patches']
    patch_size = profile.get('patchSizeM',2.8)
    if (not patches or not all(map(isfinite,(step,density,fade,patch_size))) or step <= 0
            or fade <= 0 or patch_size <= 0 or not 0 <= density <= 1
            or any(not all(map(isfinite,(x,y,r))) or r <= 0 for x,y,r in patches)):
        raise ValueError('村の補助配置設定が不正です')
    x_min, x_max = xmin-spacing/2, xmin+(width-.5)*spacing
    y_min, y_max = ymin-spacing/2, ymin+(height-.5)*spacing
    cells = {(x,y) for cx,cy,r in patches
             for x in range(floor(max(cx-r,x_min)/step),floor(min(cx+r,x_max)/step)+1)
             for y in range(floor(max(cy-r,y_min)/step),floor(min(cy+r,y_max)/step)+1)}
    for col,row in sorted(cells):
        rng = Random((col*73856093)^(row*19349663)^seed)
        x,y = step*(col+rng.random()),step*(row+rng.random())
        i,j = round((x-xmin)/spacing),round((y-ymin)/spacing)
        if not (0 <= i < width and 0 <= j < height):
            continue
        idx = j*width+i
        meadow = layers['Meadow'][idx]
        if (excluded[idx] or layers['Trail'][idx] > 4 or layers['Riverbed'][idx] or meadow < 74
                or any(abs(x-rx)<hx and abs(y-ry)<hy for rx,ry,hx,hy in reserved)):
            continue
        feather = min(1,max(0,max(r-hypot(x-cx,y-cy) for cx,cy,r in patches))/fade)
        cluster = noise(x/patch_size,y/patch_size,seed)
        if rng.random() >= density*feather*(.2+.8*cluster)*meadow/255:
            continue
        species = rng.random()
        if species < .85:
            key,size = 'KikuyuGrass_01',rng.uniform(.09,.21)
        elif species < .93:
            key,size = 'CloverVarieties_02',rng.uniform(.11,.19)
        else:
            key,size = 'HovsBeachRock',rng.uniform(.026,.10)
        yield key,x,y,size,rng.uniform(0,360)


def settlement_reservations(profile):
    if profile.get('fieldReservations') is not None:
        return tuple(tuple(box) for box in profile['fieldReservations'])
    if profile.get('townId') not in (None,'TWN-000801'):
        return ()
    from town_fields import PARTS
    return tuple((x/100,y/100,hx/100+2,hy/100+2) for _,x,y,hx,hy in PARTS)


def update_settlement(u, world, actors, state, excluded, profile, log, *, verify=False, previous=None):
    reserved = settlement_reservations(profile)
    protected = bytes(a or b for a,b in zip(excluded,state.manual))
    delta = None
    if previous is not None and not verify:
        old_protected = bytes(a or b for a,b in zip(excluded,previous.manual))
        before = placement_tiles(
            settlement_candidates(previous.geometry,previous.applied,old_protected,profile,reserved),
            settlement=profile)
        after = placement_tiles(
            settlement_candidates(state.geometry,state.applied,protected,profile,reserved),
            settlement=profile)
        # 空になった区画も含め、変更があった区画だけ差し替える。
        delta = changed_tiles(before,after)
        if not delta:
            return
    update(u,world,actors,state.geometry,state.applied,protected,reserved,log,verify=verify,settlement=profile,
           tile_delta=delta)


def tree_positions(u, actors, geometry):
    width, height = geometry['size']
    ox, oy = geometry['origin']
    step = geometry['spacing']
    x1, y1 = ox + width*step, oy + height*step
    for actor in actors:
        if actor.get_class().get_name() != 'EvsGeneratedActor' or 'VegetationTile' not in actor.get_actor_label():
            continue
        for component in actor.get_components_by_class(u.InstancedStaticMeshComponent):
            if not component.get_name().startswith('Veg_0'):
                continue
            center, extent, _ = u.SystemLibrary.get_component_bounds(component)
            # コマンドレットでは、保存済みの個体があっても描画境界がゼロになる。
            if (extent.x or extent.y) and (
                center.x+extent.x < 100*(ox-5) or center.x-extent.x > 100*(x1+5)
                or center.y+extent.y < 100*(oy-5) or center.y-extent.y > 100*(y1+5)
            ):
                continue
            for index in range(component.get_instance_count()):
                point = component.get_instance_transform(index, True).translation
                x, y = point.x/100, point.y/100
                if ox-5 <= x <= x1+5 and oy-5 <= y <= y1+5:
                    yield round(x, 3), round(y, 3)


def placement_tiles(points, *, patch=False, settlement=None):
    prefix, _ = placement_identity(patch,settlement)
    tiles = defaultdict(list)
    for point in points:
        _, x, y, _, _ = point
        tiles[f'{prefix}{floor(x/TILE_M)}_{floor(y/TILE_M)}'].append(point)
    return dict(tiles)

def changed_tiles(before, after):
    return {label: after.get(label,[]) for label in before.keys() | after.keys()
            if before.get(label) != after.get(label)}


def placement_identity(patch=False, settlement=None):
    if settlement is not None:
        town_id = settlement.get('townId')
        if town_id is not None:
            if not fullmatch(r'TWN-[0-9]+',town_id):
                raise ValueError('村の補助配置に正しい町IDが必要です')
            return f'{SETTLEMENT_PREFIX}{town_id}_',f'{SETTLEMENT_TAG}_{town_id}'
        return SETTLEMENT_PREFIX,SETTLEMENT_TAG
    return (PATCH_PREFIX,PATCH_TAG) if patch else (PREFIX,TAG)


def saved_actors(u, actors, *, patch=False, settlement=None):
    from forest_floor import fingerprint
    prefix, tag = placement_identity(patch,settlement)
    found = {}
    for actor in actors:
        label = actor.get_actor_label()
        if settlement is not None and settlement.get('townId') is None and label.startswith(prefix+'TWN-'):
            continue
        if not label.startswith(prefix) and not actor.actor_has_tag(tag):
            continue
        if (not label.startswith(prefix) or not actor.actor_has_tag(tag) or label in found
                or actor.get_actor_enable_collision() or not actor.actor_has_tag(fingerprint(u, actor))):
            raise RuntimeError('林床に手編集か重複があります。更新を中止しました '+label)
        for comp in actor.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent):
            if (str(comp.get_collision_profile_name()) != 'NoCollision' or not comp.get_editor_property('visible')
                    or comp.get_editor_property('instance_end_cull_distance') != 5200):
                raise RuntimeError('林床の表示または当たりが変更されています '+label)
        found[label] = actor
    return found


def update(u, world, actors, geometry, layers, excluded, reserved, log, *, verify=False, patches=(), settlement=None,
           tile_delta=None, previous_layers=None):
    from forest_floor import fingerprint, mesh_path, seat_point
    from collections import Counter

    prefix, tag = placement_identity(bool(patches),settlement)
    old = saved_actors(u, actors, patch=bool(patches), settlement=settlement)
    anchors = [] if patches or settlement is not None else list(tree_positions(u, actors, geometry))
    if not patches and settlement is None and not anchors:
        raise RuntimeError('PCGが生成した樹木がありません')
    def layout(weights):
        if settlement is not None:
            return settlement_candidates(geometry,weights,excluded,settlement,reserved)
        if patches:
            return patch_candidates(geometry,weights,excluded,patches)
        return candidates(geometry,weights,excluded,anchors,reserved)

    if previous_layers is not None and not verify:
        before = placement_tiles(layout(previous_layers),patch=bool(patches),settlement=settlement)
        after = placement_tiles(layout(layers),patch=bool(patches),settlement=settlement)
        tile_delta = changed_tiles(before,after)
    if tile_delta is not None:
        if not tile_delta:
            log('植生に変更がある区画はありません')
            return
        old = {label: actor for label,actor in old.items() if label in tile_delta}
        points = (point for tile in tile_delta.values() for point in tile)
    else:
        points = layout(layers)
    groups = defaultdict(list)
    for key, x, y, size, yaw in points:
        groups[floor(x/TILE_M), floor(y/TILE_M), key].append((x, y, size, yaw))
    if not groups and not patches and settlement is None and tile_delta is None and not verify:
        raise RuntimeError('林床を置ける塗装の範囲がありません')
    expected = defaultdict(Counter)
    for (tile_x, tile_y, key), points in groups.items():
        expected[f'{prefix}{tile_x}_{tile_y}'][f'SM_{key}'] = len(points)
    grass_path = (settlement or {}).get('grassMaterial')
    grass_material = u.load_asset(grass_path) if grass_path else None
    if grass_path and not isinstance(grass_material,u.MaterialInterface):
        raise RuntimeError('村の草の材質がありません '+grass_path)
    if verify:
        observed = {
            label: Counter({comp.get_editor_property('static_mesh').get_name(): comp.get_instance_count()
                            for comp in actor.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent)})
            for label, actor in old.items()
        }
        if observed != dict(expected):
            raise RuntimeError('再読込後の林床の種類・個数が異なります')
        if grass_material and any(
            component.get_material(0) != grass_material
            for actor in old.values() for component in actor.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent)
            if component.get_editor_property('static_mesh').get_name() == 'SM_KikuyuGrass_01'
        ):
            raise RuntimeError('再読込後の村の草の材質が異なります')
        instances = sum(sum(counts.values()) for counts in observed.values())
        log(f'植生の再照合 {len(anchors)}本・{len(old)}区画・{instances}個')
        return

    api = u.get_editor_subsystem(u.EditorActorSubsystem)
    subobjects = u.get_engine_subsystem(u.SubobjectDataSubsystem)
    meshes = {}
    actors_by_tile = {}
    spawned = []
    ignore = [actor for actor in actors if not isinstance(actor, u.LandscapeProxy)]
    try:
        for (tile_x, tile_y, key), points in sorted(groups.items()):
            if key not in meshes:
                meshes[key] = u.load_asset(mesh_path(key))
                if not meshes[key]:
                    raise RuntimeError('林床のメッシュがありません '+key)
            label = f'{prefix}{tile_x}_{tile_y}'
            if label not in actors_by_tile:
                origin = u.Vector((tile_x+.5)*TILE_M*100, (tile_y+.5)*TILE_M*100, 0)
                actor = api.spawn_actor_from_class(u.Actor, origin)
                spawned.append(actor)
                actors_by_tile[label] = actor
                actor.set_actor_label('Pending_'+label)
                actor.set_folder_path('EVS/美術/第01章/PCG林床')
                actor.set_actor_enable_collision(False)
            actor = actors_by_tile[label]
            root = subobjects.k2_gather_subobject_data_for_instance(actor)[0]
            handle, error = subobjects.add_new_subobject(u.AddNewSubobjectParams(
                parent_handle=root, new_class=u.HierarchicalInstancedStaticMeshComponent))
            comp = u.SubobjectDataBlueprintFunctionLibrary.get_object(
                subobjects.k2_find_subobject_data_from_handle(handle))
            if not comp:
                raise RuntimeError(str(error))
            comp.set_static_mesh(meshes[key])
            if key=='KikuyuGrass_01' and grass_material:
                comp.set_material(0,grass_material)
                if comp.get_material(0)!=grass_material:
                    raise RuntimeError('村の草の材質を割り当てられません')
            comp.set_collision_profile_name('NoCollision')
            comp.set_cull_distances(3900, 5200)
            transforms = [seat_point(u, world, ignore, meshes[key], key, *point,
                                     height_range_cm=(120000, -20000)) for point in points]
            comp.add_instances(transforms, False, True, False)
            if comp.get_instance_count() != len(points):
                raise RuntimeError('林床の個数が異なります '+label)
        for actor in spawned:
            actor.set_editor_property('tags', [u.Name(tag), u.Name(fingerprint(u, actor))])
    except Exception:
        for actor in spawned:
            if actor:
                api.destroy_actor(actor)
        raise

    for actor in old.values():
        if not api.destroy_actor(actor):
            raise RuntimeError('旧版の林床を置き換えられません')
    for label, actor in actors_by_tile.items():
        actor.set_actor_label(label)
    log(f'植生の配置 {len(anchors)}本・{len(actors_by_tile)}区画・{sum(map(len, groups.values()))}個')
