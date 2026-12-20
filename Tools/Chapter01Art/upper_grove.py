"""上流の岩列の奥に、塗装に従う木立と根元の下草を作る。座標と寸法はm。"""

from collections import defaultdict
from dataclasses import dataclass
from math import ceil, cos, floor, hypot, sin, tau
from random import Random

from bank_vegetation import BEECH_ASSET_ROOT
from forest_floor import fingerprint, mesh_path, seat_point
from grove_leaf import available as leaf_materials_available, dress as dress_leaves
from surface import noise


LABEL = 'Morning_UpperGrove'
TAG = 'EvsUpperGrove'
PATCHES = ((-840., -3105., 11., 6), (-837., -3119., 10., 5), (-836., -3094., 8., 4))
TREES = ('SM_Beech_Tree_a', 'SM_Beech_Tree_c')
UNDERSTORY = ('Elderberry_02','Elderberry_05','BeechFern_04','BeechFern_15','DeadLeaves_10')
LAYERS = ('Meadow','ForestFloor','BankGrowth','Trail','Riverbed')
FLOOR_REACH = 4.65


@dataclass(frozen=True)
class Grove:
    label: str
    tag: str
    patches: tuple
    folder: str
    seed: str
    floor_detail: bool = True
    tree_cull_cm: tuple = (8500,11000)
    reserved: tuple = ()
    open_ground: tuple = ()
    shrub_cull_cm: tuple = (2600,3900)


UPSTREAM = Grove(LABEL,TAG,PATCHES,'EVS/美術/第01章/上流の木立','upper-grove')
FAR_BANK = Grove(
    'Morning_FarBankGrove','EvsFarBankGrove',
    ((-939.,-3024.,10.,5),(-951.,-3020.,12.,6),(-945.,-3040.,12.,6),(-954.,-3053.,11.,5)),
    'EVS/美術/第01章/対岸の木立','far-bank-grove',False)
MARKET_RISE = Grove(
    'Morning_MarketRiseGrove','EvsMarketRiseGrove',
    ((-925.,-2874.,14.,7),(-920.,-2857.,18.,11),(-943.,-2851.,14.,6),(-905.,-2839.,16.,8),
     (-901.,-2864.,16.,7)),
    'EVS/美術/第01章/市場奥の丘','market-rise-grove',False,(16000,21500),
    ((-915.562,-2862.438,9.),))
MARKET_RISE_GROUND = Grove(
    'Morning_MarketRiseGround','EvsMarketRiseGround',
    ((-947.,-2868.,17.,0),(-940.,-2884.,15.,0),(-921.,-2890.,13.,0),
     (-905.,-2888.,13.,0),(-931.,-2850.,13.,0)),
    'EVS/美術/第01章/市場奥の丘','market-rise-ground',False,
    reserved=MARKET_RISE.reserved,open_ground=(.95,2.6,37823),shrub_cull_cm=(14500,19500))
GROVES = {'upper_grove':UPSTREAM,'far_bank_grove':FAR_BANK,'market_rise_grove':MARKET_RISE,
          'market_rise_ground':MARKET_RISE_GROUND}


def active(u,actors,saved):
    return {key:bool(owner(u,actors,grove=grove)) or saved.get(key,False)
            for key,grove in GROVES.items()}


def mesh_for(key):
    return BEECH_ASSET_ROOT+key if key in TREES else mesh_path(key)


def barrier_lines(lab):
    from ground_chapter import read

    barriers = read(lab/'WorldData/W1/sketch.json')['barriers']
    return [tuple((point['x'],point['y']) for point in line['points']) for line in barriers]


def inputs(lab, registry, geometry):
    from ground_chapter import chapter

    geo,_,_,excluded = chapter(lab,registry,[])
    if geo != geometry:
        raise RuntimeError('上流の木立と地表の範囲が一致しません')
    return excluded,barrier_lines(lab)


def affected(geometry, before, after, *, grove=UPSTREAM):
    width,height = geometry['size']
    ox,oy = geometry['origin']
    spacing = geometry['spacing']
    for x,y,radius,_ in grove.patches:
        border = radius+FLOOR_REACH+spacing
        left = max(0,floor((x-border-ox)/spacing))
        right = min(width,ceil((x+border-ox)/spacing)+1)
        low = max(0,floor((y-border-oy)/spacing))
        high = min(height,ceil((y+border-oy)/spacing)+1)
        for key in before if grove.open_ground else LAYERS:
            if before[key] != after[key]:
                for row in range(low,high):
                    span = slice(row*width+left,row*width+right)
                    if before[key][span] != after[key][span]:
                        return True
    return False


def floor_patches(x,y,allowed,seat):
    rng = Random(f'upper-grove-ground-{x:.3f}:{y:.3f}')
    for _ in range(13):
        direction = rng.uniform(0,tau)
        distance = rng.uniform(.65,3.75)
        cx,cy = x+cos(direction)*distance,y+sin(direction)*distance
        # 幹の周りの落ち葉を下地にし、葉のかたまりと葉が低い部分を混ぜる。
        leaves = rng.choice(('DeadLeaves_04','DeadLeaves_10'))
        size,yaw = rng.uniform(.55,1.15),rng.uniform(0,360)
        if allowed(cx,cy,1.45) and seat(cx,cy,.77):
            yield leaves,cx,cy,size,yaw
        patch = rng.choice(('BeechFern_04','BeechFern_15','CloverVarieties_02'))
        for j in range(6):
            bearing = rng.uniform(0,tau)
            reach = rng.uniform(.2,.9)
            a,b = cx+cos(bearing)*reach,cy+sin(bearing)*reach
            key = patch if j<3 else 'CloverVarieties_02'
            size = rng.uniform(.32,.64) if key.startswith('BeechFern') else rng.uniform(.13,.32)
            yaw = rng.uniform(0,360)
            if allowed(a,b,1.55) and seat(a,b,.79):
                yield key,a,b,size,yaw


def open_ground(patches, options, allowed, seat):
    """土が見える間を残し、遠くから読める低木と足元の細部を重ねる。"""
    fine_step, shrub_step, seed = options
    for step in (fine_step, shrub_step):
        shrub = step == shrub_step
        cells = {(i,j) for cx,cy,radius,_ in patches
                 for i in range(floor((cx-radius)/step),ceil((cx+radius)/step))
                 for j in range(floor((cy-radius)/step),ceil((cy+radius)/step))}
        for i,j in sorted(cells):
            rng = Random((i*73856093)^(j*19349663)^seed^(int(shrub)*9137))
            x,y = step*(i+rng.random()),step*(j+rng.random())
            fade = min(1.,max(radius-hypot(x-cx,y-cy) for cx,cy,radius,_ in patches)/5.)
            group = noise(x/3.9,y/3.9,seed)
            if fade <= 0 or rng.random() >= fade*(.19+.76*group):
                continue
            if not allowed(x,y,1.9 if shrub else 1.35) or not seat(x,y,.76):
                continue
            kind = rng.random()
            if shrub:
                key = 'Elderberry_02' if kind<.55 else 'Elderberry_05'
                size = rng.uniform(.36,.78)
            elif kind<.22:
                key,size = 'HovsBeachRock',rng.uniform(.06,.18)
            elif kind<.40:
                key,size = 'DeadLeaves_04',rng.uniform(.16,.39)
            else:
                key,size = 'KikuyuGrass_01',rng.uniform(.15,.29)
            yield key,x,y,size,rng.uniform(0,360)


def plants(geometry, layers, excluded, existing, barrier_distance, seat, *, grove=UPSTREAM):
    width,height = geometry['size']
    ox,oy = geometry['origin']
    spacing = geometry['spacing']

    def allowed(x,y,clearance):
        i,j = round((x-ox)/spacing),round((y-oy)/spacing)
        if not (0 <= i < width and 0 <= j < height):
            return False
        k = j*width+i
        return (not excluded[k] and layers['Trail'][k] < 8 and layers['Riverbed'][k] < 16
                and max(layers[key][k] for key in ('Meadow','BankGrowth','ForestFloor')) >= 90
                and all(hypot(x-rx,y-ry)>=radius for rx,ry,radius in grove.reserved)
                and barrier_distance(x,y) >= clearance)

    points = list(existing)
    if grove.open_ground:
        yield from open_ground(grove.patches,grove.open_ground,allowed,seat)
    for index,(cx,cy,radius,count) in enumerate(grove.patches):
        if not count:
            continue
        r = Random(f'{grove.seed}-{index}')
        planted = 0
        for _ in range(95):
            angle = r.uniform(0,tau)
            distance = radius*r.random()**.65
            x,y = cx+cos(angle)*distance,cy+sin(angle)*distance
            size,yaw = r.uniform(8.,12.8 if grove.floor_detail else 16.),r.uniform(0,360)
            if (not allowed(x,y,2.45) or any(hypot(x-a,y-b) < 4.0 for a,b in points)
                    or not seat(x,y,0.86)):
                continue
            key = TREES[planted % len(TREES)]
            points.append((x,y))
            yield key,x,y,size,yaw
            planted += 1
            shrubs = Random(f'{grove.seed}-floor-{x:.3f}:{y:.3f}')
            for j in range(18 if grove.floor_detail else 3):
                angle = shrubs.uniform(0,tau)
                distance = shrubs.uniform(.75,3.3)
                a,b = x+cos(angle)*distance,y+sin(angle)*distance
                key = UNDERSTORY[j % len(UNDERSTORY)]
                size = shrubs.uniform(.64,1.10) if j % len(UNDERSTORY) < 2 else shrubs.uniform(.23,.43)
                if allowed(a,b,1.35) and seat(a,b,0.77):
                    yield key,a,b,size,shrubs.uniform(0,360)
            if grove.floor_detail:
                yield from floor_patches(x,y,allowed,seat)
            if planted == count:
                break


def owner(u, actors, *, grove=UPSTREAM):
    matches = [actor for actor in actors if actor.actor_has_tag(grove.tag) or actor.get_actor_label()==grove.label]
    if len(matches)>1:
        raise RuntimeError('上流の木立が重複しています')
    if not matches:
        return None
    actor = matches[0]
    if (actor.get_actor_label()!=grove.label or not actor.actor_has_tag(grove.tag) or actor.get_actor_enable_collision()
            or not actor.actor_has_tag(fingerprint(u,actor))):
        raise RuntimeError('上流の木立に手編集があるため置き換えません')
    return actor


def layout(u,world,actors,geometry,layers,excluded,barriers,*,grove=UPSTREAM):
    from bank_stone import nearest
    from forest_floor import stems
    from pcg_groundcover import tree_positions

    existing = list(tree_positions(u,actors,geometry))+stems(u,actors)
    V = u.Vector

    def seat(x,y,up):
        hit = u.SystemLibrary.line_trace_single(world,V(x*100,y*100,9000),V(x*100,y*100,-5000),
                u.TraceTypeQuery.ECC_VISIBILITY,True,[],u.DrawDebugTrace.NONE,True)
        return hit and isinstance(hit.to_tuple()[9],u.LandscapeProxy) and hit.to_tuple()[7].z >= up

    def barrier_distance(x,y):
        return min((nearest(x,y,line)[0] for line in barriers),default=float('inf'))

    return tuple(plants(geometry,layers,excluded,existing,barrier_distance,seat,grove=grove))


def protected(excluded,state,grove):
    return bytes(a or b for a,b in zip(excluded,state.manual)) if grove.open_ground else excluded


def update(u,world,actors,geometry,layers,excluded,barriers,log,*,verify=False,grove=UPSTREAM):
    old = owner(u,actors,grove=grove)
    groups = defaultdict(list)
    for key,x,y,size,yaw in layout(u,world,actors,geometry,layers,excluded,barriers,grove=grove):
        groups[key].append((x,y,size,yaw))
    expected = {key if key in TREES else 'SM_'+key:len(points) for key,points in groups.items()}
    use_leaf_materials = leaf_materials_available(u)
    if verify:
        components = old.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent) if old else []
        got = {item.get_editor_property('static_mesh').get_name():item.get_instance_count() for item in components}
        if got!=expected or any(str(item.get_collision_profile_name())!='NoCollision' for item in components):
            raise RuntimeError('上流の木立と塗装が一致しません')
        if any((item.get_editor_property('instance_start_cull_distance'),
                item.get_editor_property('instance_end_cull_distance'))!=grove.tree_cull_cm
               for item in components if item.get_editor_property('static_mesh').get_name() in TREES):
            raise RuntimeError('木立の表示距離が一致しません '+grove.label)
        if grove.open_ground and any(
            (item.get_editor_property('instance_start_cull_distance'),
             item.get_editor_property('instance_end_cull_distance'))!=grove.shrub_cull_cm
            for item in components if item.get_editor_property('static_mesh').get_name().startswith('SM_Elderberry')
        ):
            raise RuntimeError('低木の表示距離が一致しません '+grove.label)
        if old and use_leaf_materials:
            dress_leaves(u,old,verify=True)
        log(grove.folder.rsplit('/',1)[-1]+'を照合',expected)
        return expected
    api = u.get_editor_subsystem(u.EditorActorSubsystem)
    if not groups:
        if old and not api.destroy_actor(old):
            raise RuntimeError('古い木立を消去できません')
        log(grove.folder.rsplit('/',1)[-1]+'を配置',expected)
        return expected
    ss = u.get_engine_subsystem(u.SubobjectDataSubsystem)
    x,y,_,_=grove.patches[0]
    actor = api.spawn_actor_from_class(u.Actor,u.Vector(x*100,y*100,0))
    actor.set_actor_label('Pending_'+grove.label)
    actor.set_folder_path(grove.folder)
    actor.set_actor_enable_collision(False)
    ignore = [item for item in actors if not isinstance(item,u.LandscapeProxy)]
    try:
        for key,points in sorted(groups.items()):
            tree = key in TREES
            mesh = u.load_asset(mesh_for(key))
            if not mesh:
                raise RuntimeError('木立のメッシュなし '+key)
            root = ss.k2_gather_subobject_data_for_instance(actor)[0]
            handle,error = ss.add_new_subobject(u.AddNewSubobjectParams(
                parent_handle=root,new_class=u.HierarchicalInstancedStaticMeshComponent))
            component = u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
            if not component:
                raise RuntimeError(str(error))
            component.set_static_mesh(mesh)
            component.set_collision_profile_name('NoCollision')
            if tree:
                component.set_cull_distances(*grove.tree_cull_cm)
            elif key.startswith('Elderberry'):
                component.set_cull_distances(*grove.shrub_cull_cm)
            else:
                component.set_cull_distances(2600,3900)
            poses = [seat_point(u,world,ignore,mesh,key,*point) for point in points]
            component.add_instances(poses,False,True,False)
            if component.get_instance_count()!=len(points):
                raise RuntimeError('上流の木立の個数が一致しません')
        if use_leaf_materials:
            dress_leaves(u,actor)
        actor.set_editor_property('tags',[u.Name(grove.tag),u.Name(fingerprint(u,actor))])
    except Exception:
        api.destroy_actor(actor)
        raise
    if old and not api.destroy_actor(old):
        api.destroy_actor(actor)
        raise RuntimeError('古い木立を置き換えられません')
    actor.set_actor_label(grove.label)
    log(grove.folder.rsplit('/',1)[-1]+'を配置',expected)
    return expected
