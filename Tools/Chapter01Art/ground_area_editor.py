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
    lab, actors, land = _landscape(u,world,previous['area']['world'])
    destination = Path(destination)
    if destination.exists():
        raise FileExistsError(destination)
    state = PaintState.restore(previous['data'])
    edited = capture_paint(_editor(land,lab,read_only=True),previous['rect'],state)
    record = dict(previous,data=edited.export())
    settlement = previous.get('settlement_groundcover')
    fields = previous.get('settlement_fields')
    if fields is not None:
        from town_fields import verify
        verify(u,actors,fields)
    reaches = previous.get('river_reaches')
    if settlement is not None or reaches:
        excluded = unpack(previous['excluded'])
    if settlement is not None:
        from pcg_groundcover import update_settlement
        update_settlement(u,world,actors,state,excluded,settlement,u.log,verify=True)
    if reaches:
        from ground_chapter import read
        from river_reach import synchronize
        sketch = read(lab/'WorldData'/previous['area']['world']/'sketch.json')
        record['river_reaches'] = synchronize(u,world,sketch,reaches,edited,
                                               excluded,previous=state)
    if settlement is not None:
        actors = u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
        update_settlement(u,world,actors,edited,excluded,settlement,u.log,previous=state)
    with destination.open('x',encoding='utf8') as stream:
        json.dump(record,stream,ensure_ascii=False,indent=2)
    return record


def apply_river_reach(u, world, sketch, previous, region_id, *, river_id=None, distance_m=None,
                      length_m=None, debris_blueprint=None, stone_bars=None, wet_stones=None,
                      wrack_density=None):
    """現在の地表を読み、指定した川区間の小物と再適用の記録を更新する。"""
    import river_margin
    import river_stone_bars
    from river_reach import resolve
    from river_debris_blueprint import WOODLAND, debris_profile

    lab,actors,land = _landscape(u,world,previous['area']['world'])
    reaches = dict(previous.get('river_reaches',{}))
    if any(key != region_id and key.casefold() == region_id.casefold() for key in reaches):
        raise ValueError('川岸の区間IDが重複しています')
    prior = reaches.get(region_id)
    coordinates = river_id,distance_m,length_m
    if any(value is not None for value in coordinates):
        if any(value is None for value in coordinates):
            raise ValueError('川ID、川筋に沿った距離、区間の長さを一緒に指定してください')
    elif prior is not None:
        river_id,distance_m,length_m = prior['river'],prior['distance_m'],prior['length_m']
    else:
        raise ValueError('新しい川の区間には配置範囲が必要です')
    reach = resolve(sketch,region_id,river_id,distance_m,length_m)
    if prior is not None and debris_blueprint is None:
        blueprint = prior['blueprint']
        profile = prior['profile']
    else:
        blueprint = debris_blueprint or WOODLAND
        profile = debris_profile(u,blueprint)
    # 枝と小石の量は区間ごとに保持し、流木の子Blueprintを替えても引き継ぐ。
    if wrack_density is None and prior is not None:
        wrack_density = prior['profile'].get('wrackDensity')
    if wrack_density is not None:
        if not 0 <= wrack_density <= 2:
            raise ValueError('流木の周りの堆積密度は0～2です')
        profile = dict(profile,wrackDensity=wrack_density)

    state = PaintState.restore(previous['data'])
    edited = capture_paint(_editor(land,lab,read_only=True),previous['rect'],state)
    excluded = river_margin.mask(unpack(previous['excluded']),edited.manual)
    had_stones = prior is not None and 'stone_bars' in prior
    with_stones = had_stones if stone_bars is None else stone_bars
    with_wet_stones = prior.get('wet_stones',False) if prior is not None and wet_stones is None else wet_stones
    if wet_stones is True and not with_stones:
        raise ValueError('丸石の湿りには川底の礫の配置が必要です')
    old_stones = river_stone_bars.owner(u,actors,reach=reach) if had_stones or with_stones else None
    if had_stones and prior.get('wet_stones'):
        river_stone_bars.update_surface(u,old_stones,state.geometry,state.applied,prior['stone_bars'],
                                         verify=True,enabled=True)
    counts = river_margin.install(u,world,actors,edited.geometry,edited.applied,excluded,
                                   replace=True,with_driftwood=True,debris_profile=profile,reach=reach)
    reaches[region_id] = dict(river=river_id,distance_m=distance_m,length_m=length_m,
                              blueprint=blueprint,profile=profile,counts=dict(counts))
    if had_stones or with_stones:
        surface_only = (had_stones and with_stones and edited==state and wet_stones is not None and
                        (river_id,distance_m,length_m)==(prior['river'],prior['distance_m'],prior['length_m']))
        if surface_only:
            stones = river_stone_bars.update_surface(u,old_stones,edited.geometry,edited.applied,
                                                     prior['stone_bars'],enabled=with_wet_stones)
        else:
            stones = river_stone_bars.update(u,world,actors,edited.geometry,edited.applied,excluded,u.log,
                                            reach=reach,enabled=with_stones,wet_stones=with_wet_stones)
        if with_stones:
            reaches[region_id]['stone_bars'] = stones
            if with_wet_stones:
                reaches[region_id]['wet_stones'] = True
    return dict(previous,data=edited.export(),river_reaches=reaches)


def apply_town(u, world, world_data, sketch, town, bounds, *, previous=None, rebuilt=False,
               extra_streets=(), keep_clear=(), meadow_profile=None, meadow_blueprint=None, groundcover=None,
               field_profile=None, field_blueprint=None):
    """地域の地表を更新し、呼び出し側がレベルと対で保存する記録を返す。"""
    lab, actors, land = _landscape(u,world,world_data['worldId'])
    bounds = tuple(bounds)
    identity = {'world':world_data['worldId'], 'town':town['id'], 'bounds':list(bounds)}
    if rebuilt and previous is None:
        raise RuntimeError('作り直した地域には保存済みの塗装記録が必要です')
    if previous is not None and previous['area'] != identity:
        raise RuntimeError('保存した塗装は別の地域に属しています')
    previous_cover = previous.get('settlement_groundcover') if previous is not None else None
    cover = groundcover if groundcover is not None else previous_cover
    previous_fields = previous.get('settlement_fields') if previous is not None else None
    previous_blueprint = previous.get('field_blueprint') if previous is not None else None
    if field_profile is not None and field_blueprint is not None:
        raise ValueError('区画の設定値とBlueprintは同時に指定できません')
    if field_profile is None:
        explicit_blueprint = field_blueprint is not None
        field_blueprint = field_blueprint or previous_blueprint
        if field_blueprint is not None and (explicit_blueprint or not rebuilt):
            from settlement_blueprint import field_profile as blueprint_fields
            field_profile = blueprint_fields(u,field_blueprint,town)
    fields = field_profile if field_profile is not None else previous_fields
    old_fields = []
    if fields is not None:
        import town_fields
        if fields.get('townId') != town['id']:
            raise ValueError('畑の設定は同じ町IDで登録してください')
        reservations = town_fields.field_reservations(fields)
        if not rebuilt and previous_fields is not None:
            town_fields.verify(u,actors,previous_fields)
            old_fields = town_fields.owned_actors(actors,previous_fields)
        if cover is not None:
            cover = dict(cover,fieldReservations=[list(box) for box in reservations])
    if cover is not None and cover.get('townId') != town['id']:
        raise ValueError('草や小石の設定は同じ町IDで登録してください')
    if meadow_blueprint is not None and meadow_profile is not None:
        raise ValueError('草地の数値とBlueprintは同時に指定できません')
    if meadow_blueprint is None and meadow_profile is None and previous is not None:
        meadow_blueprint = previous.get('meadow_blueprint')
        if rebuilt or meadow_blueprint is None:
            meadow_profile = previous.get('meadow_profile')
    if meadow_blueprint is not None and meadow_profile is None:
        from settlement_blueprint import meadow_profile as blueprint_settings
        meadow_profile = blueprint_settings(u,meadow_blueprint,town)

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
        buildings=building_boxes,keep_clear=keep_clear,slope=slopes,edge_fade_m=12,
        settlement=(town,meadow_profile) if meadow_profile is not None else None)
    if fields is not None:
        weights = town_fields.suppress_meadow(geo,weights,excluded,fields)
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

    reaches = previous.get('river_reaches') if previous is not None else None
    if reaches:
        from river_reach import synchronize
        prior = None if rebuilt else old
        synchronize(u,world,sketch,reaches,state,excluded,previous=prior,
                    previous_excluded=old_excluded,export_only=True)
    if previous_cover is not None and not rebuilt:
        from pcg_groundcover import update_settlement
        update_settlement(u,world,actors,old,old_excluded,previous_cover,u.log,verify=True)

    apply_checked(editor,rect,before,state)
    record = dict(area=identity,rect=rect,data=state.export(),excluded=pack(excluded),
                  trees=len(trees),protected_boxes=len(building_boxes),components=len(components))
    if fields is not None:
        if rebuilt or previous_fields != fields or not old_fields:
            api = u.get_editor_subsystem(u.EditorActorSubsystem)
            before_fields = set(town_fields.owned_actors(actors,fields))
            try:
                report = town_fields.build(u,world,actors,geo,state.applied,excluded,fields,replacing=old_fields)
                created = [a for a in town_fields.owned_actors(api.get_all_level_actors(),fields) if a not in before_fields]
                town_fields.verify(u,created,fields)
            except Exception:
                for actor in town_fields.owned_actors(api.get_all_level_actors(),fields):
                    if actor not in before_fields:
                        api.destroy_actor(actor)
                apply_checked(editor,rect,state.applied,PaintState.start(geo,before))
                raise
            for actor in old_fields:
                if not api.destroy_actor(actor):
                    raise RuntimeError('以前の畑の配置を取り除けませんでした')
            town_fields.verify(u,api.get_all_level_actors(),fields)
            record['field_report'] = report
        else:
            record['field_report'] = previous.get('field_report',[])
        record['settlement_fields'] = fields
        if field_blueprint is not None:
            record['field_blueprint'] = field_blueprint
    for item in components:
        if not item.get_editor_property('override_material'):
            item.modify()
            item.set_editor_property('override_material',ridge)
    if meadow_profile is not None:
        record['meadow_profile'] = dict(meadow_profile)
    if meadow_blueprint is not None:
        record['meadow_blueprint'] = meadow_blueprint
    if reaches:
        record['river_reaches'] = synchronize(u,world,sketch,reaches,state,excluded,
                                               previous=prior,previous_excluded=old_excluded)
    if cover is not None:
        from pcg_groundcover import update_settlement
        actors = u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
        update_settlement(u,world,actors,state,excluded,cover,u.log)
        record['settlement_groundcover'] = cover
    return record
