"""川岸と川底が重なる場所に低い植生と堆積を置く。寸法はm。"""
from collections import Counter, defaultdict
from math import ceil, cos, floor, radians, sin
from random import Random

from forest_floor import fingerprint, mesh_path, seat_point
from river_edge import FIELD_CENTER
from river_relief import PaintedBar

LABEL = 'Morning_RiverMargin'
TAG = 'EvsRiverMargin'
CULL_START = 2300
CULL_END = 3150
FRAME = dict(position_m=FIELD_CENTER, yaw_deg=-41.34)


def margin_sample(geometry, layers, excluded):
    width, height = geometry['size']
    ox, oy = geometry['origin']
    spacing = geometry['spacing']
    if len(excluded) != width*height:
        raise ValueError('川岸の配置除外範囲の寸法が塗装と異なります')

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
    return sample


def on_waterline(sample,x,y):
    coverage = sample(x,y)
    if coverage is None:
        return False
    bank,bed,wet,trail = coverage
    return bank>.11 and .22<bed<.80 and wet>.14 and trail<.025


def driftwood(geometry, layers, excluded, *, frame=FRAME, profile=None, half_length=25, half_width=25):
    """引き際の岸側に、流れと大きさが異なる朽ちた木片を少数置く。"""
    sample = margin_sample(geometry,layers,excluded)
    cx,cy = frame['position_m'][:2]
    heading = frame['yaw_deg']
    c,s = cos(radians(heading)),sin(radians(heading))
    settings = profile or {}
    seed = settings.get('seed',13021)
    spacing = settings.get('spacingM',4)
    skip = settings.get('skipChance',.17)
    scale = settings.get('woodLengthScale',1.)
    if not 2<=spacing<=12 or not 0<=skip<=1 or not .5<=scale<=1.3:
        raise ValueError('川の堆積物の設定が不正です')

    station_limit = floor(half_length)-5
    for side in (-1,1):
        for station in range(-station_limit,station_limit+1,spacing):
            rng = Random((station*73856093) ^ (side*19349663) ^ seed)
            if rng.random()<skip:
                continue
            along = station + rng.uniform(-1.1,1.1)
            for across in range(1,ceil(half_width)-3):
                lateral = side*(across+rng.uniform(-.42,.42))
                x,y = cx+c*along-s*lateral,cy+s*along+c*lateral
                if not on_waterline(sample,x,y):
                    continue
                length = rng.uniform(.55,1.65)*scale
                yaw = heading + rng.uniform(-28,28)
                dx,dy = .5*length*cos(radians(yaw)),.5*length*sin(radians(yaw))
                # 中心と両端を確認し、既存の道や手塗りをまたぐ木片を避ける。
                if not on_waterline(sample,x-dx,y-dy) or not on_waterline(sample,x+dx,y+dy):
                    continue
                yield 'MossyLog',x,y,length,yaw
                break


def debris(geometry,layers,excluded,*,frame=FRAME,profile=None,half_length=25,half_width=25):
    """木片に引っかかった枝と礫を、水が引いた跡にまとめる。"""
    sample = margin_sample(geometry,layers,excluded)
    for row in driftwood(geometry,layers,excluded,frame=frame,profile=profile,
                         half_length=half_length,half_width=half_width):
        yield row
        _,x,y,_,yaw = row
        rng = Random((round(x*100)*73856093) ^ (round(y*100)*19349663))
        c,s = cos(radians(yaw)),sin(radians(yaw))
        for index in range(rng.randrange(4,10)):
            along = rng.uniform(-.78,.78)
            across = rng.choice((-1,1))*rng.uniform(.22,.73)
            px,py = x+c*along-s*across,y+s*along+c*across
            if not on_waterline(sample,px,py):
                continue
            direction = yaw+rng.uniform(-45,45)
            if index<2:
                length = rng.uniform(.15,.36)
                dx,dy = .5*length*cos(radians(direction)),.5*length*sin(radians(direction))
                if on_waterline(sample,px-dx,py-dy) and on_waterline(sample,px+dx,py+dy):
                    yield 'MossyLog',px,py,length,direction
            else:
                yield 'HovsBeachRock',px,py,rng.uniform(.06,.20),direction


def wrack(geometry,layers,excluded,*,frame=FRAME,profile=None,half_length=25,half_width=25):
    """流木の片側に、引っかかった細枝と砂礫の小さな帯を作る。"""
    density = (profile or {}).get('wrackDensity',0)
    if not 0 <= density <= 2:
        raise ValueError('流木の周りの堆積密度は0～2です')
    if not density:
        return
    sample = margin_sample(geometry,layers,excluded)
    for _,x,y,length,yaw in driftwood(geometry,layers,excluded,frame=frame,profile=profile,
                                       half_length=half_length,half_width=half_width):
        rng = Random(round(x*100)*73856093 ^ round(y*100)*19349663 ^ 2357)
        c,s = cos(radians(yaw)),sin(radians(yaw))
        side = rng.choice((-1,1))
        snag = length*rng.uniform(-.38,.38)
        # 枝は一端を流木に寄せる。細かい礫ほど帯の外側に広がる。
        for i in range(round(density*rng.randint(18,37))):
            choice = rng.random()
            if choice < .17:
                key = 'MossyLog'
                size = rng.uniform(.36,.95)*min(length,1.)
                angle = side*rng.uniform(18,74)
                along = snag+rng.uniform(-.19,.19)+.4*size*cos(radians(angle))
                across = side*.11*length+.4*size*sin(radians(angle))
            else:
                key = rng.choice(('DeadLeaves_04','DeadLeaves_10')) if choice<.37 else 'HovsBeachRock'
                along = snag+rng.gauss(0,.24)*length
                across = side*(.12*length+abs(rng.gauss(0,.22)))
                size = rng.uniform(.14,.34) if key.startswith('Dead') else rng.uniform(.04,.18)/(1+abs(across))
                angle = rng.uniform(-180,180)
            px,py = x+c*along-s*across,y+s*along+c*across
            direction = yaw+angle
            dx,dy = .5*size*cos(radians(direction)),.5*size*sin(radians(direction))
            if all(on_waterline(sample,px+t*dx,py+t*dy) for t in (0,-1,1,-.5,.5)):
                yield key,px,py,size,direction


def seat_wrack(u,world,ignore,mesh,key,x,y,size,yaw):
    """流木の長さを残して枝の断面を細くし、接地面を補正する。"""
    if key!='MossyLog':
        return seat_point(u,world,ignore,mesh,key,x,y,size,yaw)
    bounds=mesh.get_bounds()
    t=seat_point(u,world,ignore,mesh,key,x,y,size,yaw)
    scale=t.scale3d.x
    thin=.20+.15*abs(sin(37*x+53*y))
    pivot=bounds.origin
    base=pivot.z-.69*bounds.box_extent.z
    t.translation += t.rotation.rotate_vector(u.Vector(-pivot.x,-pivot.y*thin,base*(1-thin))*scale)
    t.scale3d=u.Vector(scale,scale*thin,scale*thin)
    return t


def points(geometry, layers, excluded, *, frame=FRAME, with_driftwood=False, debris_profile=None,
           half_length=25, half_width=25):
    sample = margin_sample(geometry,layers,excluded)
    cx, cy = frame['position_m'][:2]
    angle = radians(frame['yaw_deg'])
    c, s = cos(angle), sin(angle)
    seen = set()

    for along in range(1-ceil(half_length), ceil(half_length)):
        for across in range(2-ceil(half_width), ceil(half_width)-1):
            rng = Random((along*73856093) ^ (across*19349663) ^ 47011)
            a = along + rng.uniform(-.48,.48)
            b = across + rng.uniform(-.48,.48)
            patch = .53 + .25*sin(1.12*a+.36*b) + .19*cos(1.38*b-.23*a)
            for _ in range(24):
                local_a = a+rng.gauss(0,.48)
                local_b = b+rng.gauss(0,.34)
                draw, species, amount, yaw = (rng.random() for _ in range(4))
                edge = min(half_length-abs(local_a),half_width-abs(local_b))
                if edge <= 0:
                    continue
                x,y = cx+c*local_a-s*local_b, cy+s*local_a+c*local_b
                footprint = round(x/.24),round(y/.24)
                coverage = sample(x,y)
                if coverage is None or footprint in seen:
                    continue
                bank, bed, wet, trail = coverage
                # 岸と川底が重なる肩の部分に限り、川底の中心には置かない。
                shore = min(1.,(bank-.10)/.34,(bed-.075)/.16,(.79-bed)/.32)
                if trail>.025 or draw >= shore*patch*min(1.,edge/3):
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
    if with_driftwood:
        yield from debris(geometry,layers,excluded,frame=frame,profile=debris_profile,
                          half_length=half_length,half_width=half_width)
        yield from wrack(geometry,layers,excluded,frame=frame,profile=debris_profile,
                         half_length=half_length,half_width=half_width)


def owner(actors, *, label=LABEL, tag=TAG):
    found = [actor for actor in actors if actor.get_actor_label()==label or actor.actor_has_tag(tag)]
    if not found:
        return None
    if len(found)!=1 or found[0].get_actor_label()!=label or not found[0].actor_has_tag(tag):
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


def verify(u, actors, geometry, layers, excluded, *, with_driftwood=False, debris_profile=None, reach=None):
    label, tag = (LABEL,TAG) if reach is None else (reach.label,reach.tag)
    area = {} if reach is None else reach.distribution
    actor = owner(actors,label=label,tag=tag)
    unchanged(u,actor)
    expected = Counter(key for key,*_ in points(geometry,layers,excluded,with_driftwood=with_driftwood,
                                               debris_profile=debris_profile,**area))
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


def seat_batches(u,world,actors,geometry,layers,excluded,placements,*,reach=None,
                 with_driftwood=False,debris_profile=None):
    """ブラシの一時表示と保存で同じ接地位置・枝の太さを使う。"""
    area = {} if reach is None else reach.distribution
    # 第1章の砂州には立体の描画面がある。地域版では既存地形の当たりに接地する。
    bar = PaintedBar(FRAME,geometry,layers,150,75,.16,ridges=True) if reach is None else None
    ignore = [actor for actor in actors if not isinstance(actor,u.LandscapeProxy)]
    batches, meshes = defaultdict(list), {}
    extra = sum(1 for _ in wrack(geometry,layers,excluded,profile=debris_profile,**area)) if with_driftwood else 0
    for index,(key,x,y,size,yaw) in enumerate(placements):
        if key not in meshes:
            meshes[key] = u.load_asset(mesh_path(key))
            if not meshes[key]:
                raise RuntimeError(mesh_path(key))
        seat = seat_wrack if index>=len(placements)-extra else seat_point
        transform = seat(u,world,ignore,meshes[key],key,x,y,size,yaw)
        if bar is not None:
            transform.translation += u.Vector(0,0,bar.height(x,y))
        batches[key].append(transform)
    return meshes,batches


def install(u, world, actors, geometry, layers, excluded, *, replace=False, with_driftwood=False,
            debris_profile=None, reach=None):
    label, tag = (LABEL,TAG) if reach is None else (reach.label,reach.tag)
    area = {} if reach is None else reach.distribution
    options = dict(with_driftwood=with_driftwood,debris_profile=debris_profile)
    previous = owner(actors,label=label,tag=tag)
    if previous and not replace:
        return verify(u,actors,geometry,layers,excluded,reach=reach,**options)
    unchanged(u,previous)
    api = u.get_editor_subsystem(u.EditorActorSubsystem)
    placements = list(points(geometry,layers,excluded,**area,**options))
    if not placements:
        if previous and not api.destroy_actor(previous):
            raise RuntimeError('不要になった川岸の小物を取り除けません')
        return Counter()
    meshes,batches = seat_batches(u,world,actors,geometry,layers,excluded,placements,reach=reach,**options)
    subsystem = u.get_engine_subsystem(u.SubobjectDataSubsystem)
    cx,cy = area.get('frame',FRAME)['position_m'][:2]
    actor = api.spawn_actor_from_class(u.Actor,u.Vector(cx*100,cy*100,0))
    actor.set_actor_enable_collision(False)
    actor.set_folder_path('EVS/美術/第01章/岸辺' if reach is None else 'EVS/美術/地域/岸辺')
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
        actor.set_editor_property('tags',[u.Name(tag),u.Name(fingerprint(u,actor))])
        if previous and not api.destroy_actor(previous):
            raise RuntimeError('川岸の小物を更新できません')
    except Exception:
        api.destroy_actor(actor)
        raise
    actor.set_actor_label(label)
    return verify(u,api.get_all_level_actors(),geometry,layers,excluded,reach=reach,**options)
