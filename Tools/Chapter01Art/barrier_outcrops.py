"""既存の岩列のうち、川岸の作り込み範囲外を作り直す。位置・寸法はm。"""

from collections import Counter, defaultdict
from dataclasses import dataclass
from itertools import pairwise
from math import atan2, ceil, cos, degrees, hypot, radians, sin
from random import Random

from bank_stone import in_core, nearest
from forest_floor import fingerprint
from ground_chapter import read


LABEL = 'Morning_BarrierOutcrops'
TAG = 'EvsBarrierOutcrops'
BIG = 'SM_IcelandicBoulder'
LOW = 'SM_HovsBeachRock'
LIMIT = .8


@dataclass(frozen=True)
class Rock:
    mesh: str
    x: float
    y: float
    axis: float
    roll: float
    width: float
    length: float
    height: float
    exposure: float


def reach(x, y, axis, span, line):
    """長辺の標本とその間の最大距離を、線までの上限として返す。"""
    offsets = [span*(index/48-.5) for index in range(49)]
    return max(nearest(x+cos(axis)*q, y+sin(axis)*q, line)[0] for q in offsets) + span/96


def fit(line, label, mesh, x, y, axis, tangent, roll, width, length, height, exposure):
    for _ in range(6):
        tilt = radians(roll)
        span = abs(cos(tilt))*length + abs(sin(tilt))*height
        fitted = min(width, 2*(.793-reach(x,y,axis,span,line)))
        if fitted >= .17:
            return Rock(mesh,x,y,axis,roll,fitted,length,height,exposure)
        # 折れ角や終点では、薄い板状に押しつぶさず、長さと傾きを減らす。
        axis = tangent
        length *= .72
        roll *= .65
    raise RuntimeError(f'岩を障害物の幅に収められません {label}')


def line_sections(line):
    base = 0.
    for (ax, ay), (x, y) in pairwise(line):
        dx, dy = x-ax, y-ay
        length = hypot(dx,dy)
        if length:
            yield base,ax,ay,dx/length,dy/length,length
            base += length


def distance_on_line(sections, x, y):
    def addressed(section):
        base, ax, ay, ux, uy, length = section
        along = max(0.,min(length,(x-ax)*ux+(y-ay)*uy))
        return hypot(x-ax-along*ux,y-ay-along*uy),base+along
    return min(map(addressed,sections))[1]


def connections(line, placed):
    """大きな空白だけを中型の岩で埋め、通行できそうに見える隙間を減らす。"""
    sections = list(line_sections(line))
    intervals = []
    for rock in placed:
        center = distance_on_line(sections,rock.x,rock.y)
        # 外接箱の左右端は、実際には尖っている箇所があるので短く見積もる。
        half_length = .35*rock.length
        intervals.append((center-half_length,center+half_length))
    end = min(intervals)[0]
    for start, finish in sorted(intervals):
        gap = start-end
        if .94 < gap <= 6:
            count = ceil(gap/1.7)
            for index in range(count):
                station = end+gap*(index+.5)/count
                base, ax, ay, ux, uy, _ = next(s for s in reversed(sections) if s[0]<=station)
                x,y = ax+(station-base)*ux,ay+(station-base)*uy
                if in_core(x,y):
                    continue
                angle = atan2(uy,ux)
                random = Random(f'barrier-link:{round(station*100)}')
                roll = random.uniform(-30,30)
                flip = random.choice((0,radians(180)))
                yield fit(line,f'補間 {station:.2f}',BIG,x,y,angle+flip,angle,roll,
                          random.uniform(.78,1.12),min(2.12,gap/count+.36),random.uniform(.66,1.12),
                          random.uniform(.48,.84))
        end = max(end,finish)


def rocks(line, anchors):
    placed = []
    for label, x, y in sorted(anchors):
        distance, center_x, center_y, tangent = nearest(x, y, line)
        if distance > LIMIT:
            raise RuntimeError(f'元の岩が登録線の外にあります {label}')
        random = Random(f'barrier-relief:{label}')
        shift = random.uniform(-.56, .56)
        _, nx, ny, heading = nearest(center_x+cos(tangent)*shift, center_y+sin(tangent)*shift, line)
        wave = .5 + .5*sin(.16*nx - .08*ny + .88*sin(.23*ny))
        large = random.random() < .47+.34*wave
        options = [(BIG if large else LOW, nx, ny, heading, 1 if large else 0)]
        if large and random.random() < .56:
            q = random.choice((-1, 1))*random.uniform(.66, 1.15)
            _, ax, ay, angle = nearest(nx+cos(heading)*q, ny+sin(heading)*q, line)
            options.append((LOW, ax, ay, angle, -1))
        for mesh, px, py, angle, size in options:
            axis = angle + radians(random.uniform(-12, 12)) + random.choice((0, radians(180)))
            width = random.uniform(.86, 1.34) if size == 1 else random.uniform(.44, .96)
            length = random.uniform(1.64, 3.15) if size == 1 else random.uniform(.78, 1.85)
            height = random.uniform(.77, 1.42) if size == 1 else random.uniform(.41, .83)
            if size < 0:
                length *= .59
                height *= .45
            roll = random.uniform(-46, 46)
            exposure = random.uniform(.68, 1.44) if size == 1 else random.uniform(.23, .60)
            if size < 0:
                exposure *= .55
            placed.append(fit(line,label,mesh,px,py,axis,angle,roll,width,length,height,exposure))
    if placed:
        yield from placed
        yield from connections(line,placed)


def inputs(u, actors, registry):
    definition = read(registry/'modules.json')['BAR-001644']
    frame = read(registry/'W1.json')['frames']['BAR-001644']
    if frame['yaw_deg'] != 0 or definition['layout']['radius_m'] != LIMIT:
        raise RuntimeError('登録線または幅が変わりました')
    x0, y0, _ = frame['position_m']
    line = [(x+x0, y+y0) for x, y in definition['layout']['line_m']]
    names = {row['label'] for row in definition['members'] if row['policy'] == 'follow-line'}
    source = {}
    anchors = []
    for actor in actors:
        label = actor.get_actor_label()
        if label not in names:
            continue
        if (label in source or not isinstance(actor, u.StaticMeshActor) or actor.get_actor_enable_collision()
                or str(actor.static_mesh_component.get_collision_profile_name()) != 'NoCollision'
                or not str(actor.get_folder_path()).startswith('EVS/美術/第01章')):
            raise RuntimeError(f'元の装飾の状態が異なります {label}')
        source[label] = actor
        center, _ = actor.get_actor_bounds(False)
        x, y = center.x/100, center.y/100
        if not in_core(x, y):
            anchors.append((label, x, y))
    if source.keys() != names or not anchors:
        raise RuntimeError('登録した岩列の一部が見つかりません')
    exterior = [source[label] for label, _, _ in anchors]
    return line, anchors, exterior


def owner(u, actors):
    found = [a for a in actors if a.get_actor_label() == LABEL or a.actor_has_tag(TAG)]
    if not found:
        return None
    if len(found) != 1:
        raise RuntimeError('岩列の装飾が重複しています')
    actor = found[0]
    if (actor.get_actor_label() != LABEL or actor.get_actor_enable_collision() or not actor.actor_has_tag(TAG)
            or not actor.actor_has_tag(fingerprint(u, actor))):
        raise RuntimeError('岩列の装飾が手修正されています')
    return actor


def verify(u, actors, registry, log):
    line, anchors, exterior = inputs(u, actors, registry)
    actor = owner(u, actors)
    if actor is None or any(a.static_mesh_component.get_editor_property('visible') for a in exterior):
        raise RuntimeError('岩列の新旧の表示が異なります')
    expected = Counter(rock.mesh for rock in rocks(line, anchors))
    counts = Counter()
    furthest = 0.
    heights = []
    for comp in actor.get_components_by_class(u.HierarchicalInstancedStaticMeshComponent):
        mesh = comp.get_editor_property('static_mesh')
        if (not mesh or mesh.get_name() not in expected or not comp.get_editor_property('visible')
                or str(comp.get_collision_profile_name()) != 'NoCollision'):
            raise RuntimeError('岩の形状・当たり・表示が異なります')
        bounds = mesh.get_bounds()
        e = bounds.box_extent
        counts[mesh.get_name()] += comp.get_instance_count()
        for index in range(comp.get_instance_count()):
            transform = comp.get_instance_transform(index, True)
            center = u.MathLibrary.transform_location(transform, bounds.origin)
            ax, ay, az = (u.MathLibrary.transform_location(transform, bounds.origin+q)-center
                          for q in (u.Vector(e.x,0,0),u.Vector(0,e.y,0),u.Vector(0,0,e.z)))
            if abs(ax.z) > .01:
                raise RuntimeError('岩の短辺が水平ではありません')
            long_axis = max((ay+az,ay-az),key=lambda v:hypot(v.x,v.y))
            along = atan2(long_axis.y,long_axis.x)
            middle = reach(center.x/100,center.y/100,along,2*hypot(long_axis.x,long_axis.y)/100,line)
            furthest = max(furthest,middle+hypot(ax.x,ax.y)/100)
            heights.append(2*(abs(ay.z)+abs(az.z))/100)
    if expected != counts or furthest > LIMIT:
        raise RuntimeError(f'岩の個数か幅が一致しません {counts} {furthest:.4f}m')
    log(f'岩列の再照合 旧{len(anchors)}個・新{sum(counts.values())}個・線から最大{furthest:.4f}m')
    return dict(source=len(anchors), counts=dict(counts), width_m=furthest, heights_m=[min(heights),max(heights)])


def install(u, world, actors, registry, log):
    line, anchors, exterior = inputs(u, actors, registry)
    previous = owner(u, actors)
    if previous:
        verify(u, actors, registry, log)
        return
    if any(not a.static_mesh_component.get_editor_property('visible') for a in exterior):
        raise RuntimeError('岩列に手動の非表示設定があります')
    ignore = [actor for actor in actors if not isinstance(actor,u.LandscapeProxy)]
    batches = defaultdict(list)
    meshes = {}
    for rock in rocks(line, anchors):
        if rock.mesh not in meshes:
            meshes[rock.mesh] = u.load_asset('/Game/Evs/Art/Quixel/'+rock.mesh)
        mesh = meshes[rock.mesh]
        if mesh is None:
            raise RuntimeError(f'岩の資産が見つかりません {rock.mesh}')
        x,y = rock.x*100,rock.y*100
        hit = u.SystemLibrary.line_trace_single(world,u.Vector(x,y,90000),u.Vector(x,y,-10000),
              u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
        if not hit or not isinstance(hit.to_tuple()[9],u.LandscapeProxy):
            raise RuntimeError(f'岩の足元の地表が見つかりません {rock.x} {rock.y}')
        return_point = hit.to_tuple()[4]
        bounds = mesh.get_bounds()
        half = bounds.box_extent
        scale = u.Vector(50*rock.width/half.x,50*rock.length/half.y,50*rock.height/half.z)
        direction = u.Rotator(roll=rock.roll,yaw=degrees(rock.axis)-90)
        tilt = radians(rock.roll)
        total_height = abs(sin(tilt))*rock.length + abs(cos(tilt))*rock.height
        return_point.z += 100*(min(rock.exposure,total_height*.72)-total_height*.5)
        offset = u.MathLibrary.transform_location(u.Transform(u.Vector(),direction,scale),bounds.origin)
        batches[rock.mesh].append(u.Transform(return_point-offset,direction,scale))
    editor = u.get_editor_subsystem(u.EditorActorSubsystem)
    actor = editor.spawn_actor_from_class(u.Actor,u.Vector(-85000,-310000,2000))
    actor.set_actor_label(LABEL)
    actor.set_folder_path('EVS/美術/第01章/岩列')
    actor.set_actor_enable_collision(False)
    subobjects = u.get_engine_subsystem(u.SubobjectDataSubsystem)
    hidden = []
    try:
        for key, transforms in sorted(batches.items()):
            root = subobjects.k2_gather_subobject_data_for_instance(actor)[0]
            handle, error = subobjects.add_new_subobject(u.AddNewSubobjectParams(
                parent_handle=root,new_class=u.HierarchicalInstancedStaticMeshComponent))
            comp = u.SubobjectDataBlueprintFunctionLibrary.get_object(subobjects.k2_find_subobject_data_from_handle(handle))
            if comp is None:
                raise RuntimeError(str(error))
            comp.set_static_mesh(meshes[key])
            comp.set_collision_profile_name('NoCollision')
            comp.add_instances(transforms,False,True,False)
        for old in exterior:
            comp = old.static_mesh_component
            comp.modify()
            comp.set_visibility(False)
            hidden.append(comp)
        actor.set_editor_property('tags',[u.Name(TAG),u.Name(fingerprint(u,actor))])
        return verify(u,[*actors,actor],registry,log)
    except Exception:
        for comp in hidden:
            comp.set_visibility(True)
        editor.destroy_actor(actor)
        raise
