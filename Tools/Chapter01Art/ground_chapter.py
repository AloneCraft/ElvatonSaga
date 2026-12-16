"""第1章の登録データを使って塗装範囲と植生除外領域を求める。"""
from pathlib import Path
import json
import math

from surface import terrain, region, ground_layers, street_lines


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
    geo,rect=region(terrain(world),bounds)
    layers,exclusion=ground_layers(geo,sketch,world["seed"],trees,street_lines(town),buildings,points,slope)
    if full:
        # 章の適用端では既存材質に寄せ、四角い切れ目を作らない。
        w,h=geo["size"]
        edge=[min(1,min(i%w,w-1-i%w,i//w,h-1-i//w)*geo["spacing"]/32) for i in range(w*h)]
        for name in layers:
            layers[name]=bytes(round(a*v) for a,v in zip(edge,layers[name]))
    return geo,rect,layers,exclusion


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
