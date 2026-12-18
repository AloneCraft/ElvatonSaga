"""第1章の登録データを使って塗装範囲と植生除外領域を求める。"""
from pathlib import Path
import json
import math

from market_verge import meadow, rise_meadow
from surface import ground_area, street_lines


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def absolute(frame, xy):
    angle = math.radians(frame["yaw_deg"])
    c,s = math.cos(angle),math.sin(angle)
    x,y = xy
    a,b = frame["position_m"][:2]
    return a+x*c-y*s, b+x*s+y*c


def clearances(registry):
    frames = read(registry/"W1.json")["frames"]
    buildings, points = [], []
    for key,module in read(registry/"modules.json").items():
        layout=module["layout"]
        boxes=list(layout.get("keep_clear_xy_m",[]))
        if layout.get("exclude_plants_xy_m"):
            boxes.append(layout["exclude_plants_xy_m"])
        if key.startswith(("EVS_Street_TWN-000801_ACCESS","EVS_Plaza_")):
            dx,dy=layout["approx_extent_m"][:2]
            boxes.append([[-dx,-dy],[dx,dy]])
        for (a,b),(c,d) in boxes:
            frame=frames[key]
            x,y=absolute(frame,((a+c)/2,(b+d)/2))
            buildings.append((x,y,(c-a)/2,(d-b)/2,frame["yaw_deg"]))
    for entry in read(registry/"bindings.json"):
        x,y=absolute(frames[entry["module"]],entry["xy_m"])
        # イベントの発火範囲全体を更地にせず、調査地点だけを空ける。
        points.append((x,y,1.6 if entry['kind']!='event' else 2.0))
    return buildings,points


def ground_sketch(sketch):
    """地形上の高台は残し、地表の崩土判定からだけ外す。"""
    landslides = [row for row in sketch.get('landslides',[])
                  if row['id']!='SLD-001655' or row['boulders']!=0]
    return dict(sketch,landslides=landslides)


def chapter(root,registry,trees,bounds=None,slope=None):
    data=Path(root)/"WorldData"/"W1"
    town=read(data/"towns"/"TWN-000801.json")
    world=read(data/"world.json")
    sketch=read(data/"sketch.json")
    buildings,points=clearances(registry)
    full = bounds is None
    if full:
        coords=[(town["center"]["x"],town["center"]["y"])]
        for river in sketch["rivers"]:
            if river["id"] in town["riverCrossings"]:
                coords.extend((p["x"],p["y"]) for p in river["points"])
        coords.extend((s["center"]["x"],s["center"]["y"]) for s in sketch["landslides"])
        x,y=zip(*coords)
        pad=town["radiusM"]+40
        bounds=(min(x)-pad,min(y)-pad,max(x)+pad,max(y)+pad)
    geo, rect, layers, excluded = ground_area(
        world, ground_sketch(sketch), bounds, trees=trees, streets=street_lines(town),
        buildings=buildings, keep_clear=points, slope=slope, edge_fade_m=32 if full else 0)
    market = read(registry/'W1.json')['frames']['Market']['position_m']
    layers['Meadow'] = meadow(geo, layers, excluded, market, world['seed'])
    if full:
        layers['Meadow'] = rise_meadow(geo,layers,excluded,world['seed'])
    return geo, rect, layers, excluded


def shingle_boxes(registry,spacing):
    """舟と桟橋の下を空ける。地形の重みを補間する4頂点分を各軸に含める。"""
    frames=read(registry/'W1.json')['frames']
    modules=read(registry/'modules.json')
    for k in ('Boat','Dock'):
        frame=frames[k]
        (a,b),(x,y)=modules[k]['layout']['exclude_plants_xy_m']
        center=absolute(frame,((a+x)*.5,(b+y)*.5))
        t=math.radians(frame['yaw_deg'])
        c,s=math.cos(t),math.sin(t)
        pad=spacing*(abs(c)+abs(s))
        yield center,(c,s),((x-a)*.5+pad,(y-b)*.5+pad)
