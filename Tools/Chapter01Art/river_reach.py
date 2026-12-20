"""意味データの川筋から、堆積物を配置する区間の座標と所有名を得る。"""

from dataclasses import dataclass
from math import atan2, degrees, hypot, isfinite
from re import fullmatch
from collections import Counter


@dataclass(frozen=True)
class RiverReach:
    region_id: str
    center: tuple[float, float]
    yaw: float
    half_length: float
    half_width: float

    @property
    def label(self):
        return 'Evs_RiverMargin_' + self.region_id

    @property
    def tag(self):
        return 'EvsRiverMarginRegion_' + self.region_id

    @property
    def distribution(self):
        return dict(frame=dict(position_m=self.center,yaw_deg=self.yaw),
                    half_length=self.half_length,half_width=self.half_width)


def resolve(sketch, region_id, river_id, distance_m, length_m):
    """川筋の先頭から測った距離を使う。いったん短い区間に分けると曲がりにも対応できる。"""
    if not fullmatch(r'[A-Za-z0-9_-]{1,48}',region_id):
        raise ValueError('川岸の区間IDが不正です')
    if not isfinite(distance_m) or distance_m < 0 or not 12 <= length_m <= 100:
        raise ValueError('川筋に沿った距離か区間の長さが不正です')
    matches = [river for river in sketch['rivers'] if river['id']==river_id]
    if len(matches)!=1 or not matches[0].get('dry'):
        raise ValueError('干上がった川を一つ指定してください')
    river, = matches
    width = river['widthM']
    if not isfinite(width) or width <= 0:
        raise ValueError('川の幅が不正です')
    points = river['points']
    remaining = distance_m
    for start,end in zip(points,points[1:]):
        dx,dy = end['x']-start['x'],end['y']-start['y']
        length = hypot(dx,dy)
        if not length:
            continue
        if remaining <= length:
            t = remaining/length
            center = start['x']+dx*t,start['y']+dy*t
            return RiverReach(region_id,center,degrees(atan2(dy,dx)),length_m/2,width/2+7)
        remaining -= length
    raise ValueError('区間の中心が川筋の外にあります')


def synchronize(u, world, sketch, records, state, excluded, *, previous=None,
                previous_excluded=None, verify_only=False, export_only=False):
    """塗装と一緒に記録した川区間を照合し、必要な区間だけを更新する。"""
    if not records:
        return {}
    import river_margin
    import river_stone_bars

    ids = [key.casefold() for key in records]
    if len(ids) != len(set(ids)):
        raise ValueError('川岸の区間IDが重複しています')
    api = u.get_editor_subsystem(u.EditorActorSubsystem)
    actors = api.get_all_level_actors()
    mask = river_margin.mask(excluded,state.manual)
    old_mask = (river_margin.mask(previous_excluded if previous_excluded is not None else excluded,
                                  previous.manual) if previous is not None else None)
    planned = []
    for key, record in records.items():
        reach = resolve(sketch,key,record['river'],record['distance_m'],record['length_m'])
        options = dict(with_driftwood=True,debris_profile=record['profile'])
        after = list(river_margin.points(state.geometry,state.applied,mask,**reach.distribution,**options))
        if previous is None:
            river_margin.unchanged(u,river_margin.owner(actors,label=reach.label,tag=reach.tag))
            changed = True
        else:
            river_margin.verify(u,actors,previous.geometry,previous.applied,old_mask,reach=reach,**options)
            before = list(river_margin.points(previous.geometry,previous.applied,old_mask,
                                              **reach.distribution,**options))
            changed = before != after
        stone_changed = False
        if 'stone_bars' in record:
            wet_stones = record.get('wet_stones',False)
            actor = river_stone_bars.owner(u,actors,reach=reach)
            if previous is not None or verify_only:
                # 再読込後の地形へのトレースは、保存時と同じ結果になるとは限らない。
                saved_state = previous if previous is not None else state
                river_stone_bars.update_surface(u,actor,saved_state.geometry,saved_state.applied,
                                                record['stone_bars'],enabled=wet_stones,verify=True)
            if previous is None:
                stone_changed = True
            else:
                before_stones = list(river_stone_bars.deposits(previous.geometry,previous.applied,
                                                             old_mask,reach=reach))
                after_stones = list(river_stone_bars.deposits(state.geometry,state.applied,mask,reach=reach))
                stone_changed = before_stones != after_stones
                if not stone_changed and wet_stones and previous.applied['RiverMoisture']!=state.applied['RiverMoisture']:
                    from river_stone_surface import changed as wetness_changed
                    stone_changed = actor is not None and wetness_changed(u,actor,state.geometry,state.applied)
        if verify_only:
            actual = river_margin.verify(u,actors,state.geometry,state.applied,mask,reach=reach,**options)
            if dict(actual) != record['counts']:
                raise RuntimeError('川岸の配置数が保存記録と一致しません '+key)
        planned.append((key,record,reach,options,changed,stone_changed,Counter(p[0] for p in after)))

    updated = {}
    for key, record, reach, options, changed, stone_changed, counts in planned:
        if changed and not (verify_only or export_only):
            counts = river_margin.install(u,world,api.get_all_level_actors(),state.geometry,state.applied,
                                           mask,replace=True,reach=reach,**options)
        updated[key] = dict(record,counts=dict(counts))
        if stone_changed and not (verify_only or export_only):
            updated[key]['stone_bars'] = river_stone_bars.update(
                u,world,api.get_all_level_actors(),state.geometry,state.applied,mask,u.log,
                reach=reach,wet_stones=record.get('wet_stones',False))
    return updated
