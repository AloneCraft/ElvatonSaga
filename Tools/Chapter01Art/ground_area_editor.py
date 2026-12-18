"""検証コピーの指定地域に、実際の街路と樹木を使って地表を適用する。"""

from itertools import chain
import json
import math
from pathlib import Path

from ground_apply import apply_checked, measure, plan
from ground_checkpoint import capture_paint
from ground_editor import GroundEditor
from paint_masks import PaintState, pack, unpack
from surface import ground_area, region, street_lines, terrain


def _landscape(u, world, world_id):
    lab = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
    if lab.parts[-3:] != ('Work','Scratch','PaintLab'):
        raise RuntimeError('検証コピー専用です')
    if world.get_name() != 'L_EvsWorld_' + world_id:
        raise RuntimeError('地図と世界データが一致しません')
    api = u.get_editor_subsystem(u.EditorActorSubsystem)
    actors = api.get_all_level_actors()
    land, = [a for a in actors if isinstance(a,u.Landscape)]
    return lab, actors, land


def _editor(land, lab, *, read_only=False):
    base = next(layer for layer in land.get_edit_layers_bp()
                if layer.get_class().get_name()=='LandscapeEditLayer')
    return GroundEditor(land,lab/'Ground.dll',str(base.get_name_bp()),read_only=read_only)


def terrain_slopes(u, world, geometry):
    """既存の当たりを照会し、地面が隠れた点は植生を生成しない角度にする。"""
    ox, oy = geometry['origin']
    width, height = geometry['size']
    step = geometry['spacing']
    slopes = []
    terrain_hits = 0
    for row in range(height):
        y = (oy + row * step) * 100
        for col in range(width):
            x = (ox + col * step) * 100
            hit = u.SystemLibrary.line_trace_single(
                world, u.Vector(x, y, 90000), u.Vector(x, y, -10000),
                u.TraceTypeQuery.ECC_VISIBILITY, True, [], u.DrawDebugTrace.NONE, True)
            parts = hit.to_tuple() if hit else None
            if parts and isinstance(parts[9], u.LandscapeProxy):
                slopes.append(math.degrees(math.acos(max(-1., min(1., parts[7].z)))))
                terrain_hits += 1
            else:
                slopes.append(90.)
    if not terrain_hits:
        raise RuntimeError('対象範囲の地形法線を取得できません')
    return slopes


def save_town_paint(u, world, previous, destination):
    """標準ブラシの加筆を読み取り、再適用に使える地域の記録を別名で保存する。"""
    lab, _, land = _landscape(u,world,previous['area']['world'])
    state = PaintState.restore(previous['data'])
    edited = capture_paint(_editor(land,lab,read_only=True),previous['rect'],state)
    record = dict(previous,data=edited.export())
    with Path(destination).open('x',encoding='utf8') as stream:
        json.dump(record,stream,ensure_ascii=False,indent=2)
    return record


def apply_town(u, world, world_data, sketch, town, bounds, *, previous=None, rebuilt=False,
               extra_streets=(), keep_clear=()):
    """地域の地表を更新し、呼び出し側がレベルと対で保存する記録を返す。"""
    lab, actors, land = _landscape(u,world,world_data['worldId'])
    bounds = tuple(bounds)
    identity = {'world':world_data['worldId'], 'town':town['id'], 'bounds':list(bounds)}
    if rebuilt and previous is None:
        raise RuntimeError('作り直した地域には保存済みの塗装記録が必要です')
    if previous is not None and previous['area'] != identity:
        raise RuntimeError('保存した塗装は別の地域に属しています')

    grid = terrain(world_data)
    location = land.get_actor_location()
    scale = land.get_actor_scale3d()
    if ([location.x/100,location.y/100] != grid['origin']
            or scale.x != grid['spacing']*100 or scale.y != scale.x
            or max(abs(value) for value in land.get_actor_rotation().to_tuple()) > 1e-5):
        raise RuntimeError('UEの地形の位置と格子が世界データと異なります')

    x0,y0,x1,y1 = bounds

    def overlaps(center,extent,pad=0):
        return (center.x+extent.x >= (x0-pad)*100 and center.x-extent.x <= (x1+pad)*100
                and center.y+extent.y >= (y0-pad)*100 and center.y-extent.y <= (y1+pad)*100)

    building_boxes = []
    trees = []
    for actor in actors:
        if actor.get_class().get_name() != 'EvsGeneratedActor':
            continue
        label = actor.get_actor_label()
        if label.startswith(('EVS_Building_','EVS_Plaza_','EVS_Bridge_')):
            center,extent = actor.get_actor_bounds(True)
            if extent.x > 0 and extent.y > 0 and overlaps(center,extent,2):
                building_boxes.append((center.x/100,center.y/100,extent.x/100,extent.y/100))
        if 'VegetationTile' not in label:
            continue
        for component in actor.get_components_by_class(u.InstancedStaticMeshComponent):
            if not component.get_name().startswith('Veg_0'):
                continue
            center,extent,_ = u.SystemLibrary.get_component_bounds(component)
            if not overlaps(center,extent,12):
                continue
            for index in range(component.get_instance_count()):
                transform = component.get_instance_transform(index,True)
                x,y = transform.translation.x/100,transform.translation.y/100
                if x0-12 <= x <= x1+12 and y0-12 <= y <= y1+12:
                    trees.append((x,y,max(4.,min(12.,transform.scale3d.z))))
    geometry, rect = region(grid, bounds)
    slopes = terrain_slopes(u, world, geometry)
    geo,rect,weights,excluded = ground_area(
        world_data,sketch,bounds,trees=trees,streets=chain(street_lines(town),extra_streets),
        buildings=building_boxes,keep_clear=keep_clear,slope=slopes,edge_fade_m=12)
    if previous is not None and tuple(previous['rect']) != tuple(rect):
        raise RuntimeError('前回の塗装範囲を再投影する必要があります')
    ridge = u.load_asset('/Game/Evs/Art/Ground/M_EvsGroundRidge')
    if not ridge:
        raise RuntimeError('地表材質が見つかりません')
    components = [item for item in land.get_components_by_class(u.LandscapeComponent)
                  if overlaps(*u.SystemLibrary.get_component_bounds(item)[:2])]
    if not components or any(c.get_editor_property('override_material') not in (None,ridge) for c in components):
        raise RuntimeError('地域の既存の地表材質を保護するため中断しました')

    editor = _editor(land,lab)
    for name in weights:
        editor.register(name)
    before = measure(editor,rect,weights)
    old = PaintState.restore(previous['data']) if previous is not None else None
    old_excluded = unpack(previous['excluded']) if previous is not None else None
    state,conflicts = plan(geo,before,weights,excluded,old,rebuilt,previous_excluded=old_excluded)
    if conflicts:
        raise RuntimeError(('既存の筆跡と新しい配置除外が重なります',conflicts))

    apply_checked(editor,rect,before,state)
    for item in components:
        if not item.get_editor_property('override_material'):
            item.modify()
            item.set_editor_property('override_material',ridge)
    return dict(area=identity,rect=rect,data=state.export(),excluded=pack(excluded),
                trees=len(trees),protected_boxes=len(building_boxes),components=len(components))
