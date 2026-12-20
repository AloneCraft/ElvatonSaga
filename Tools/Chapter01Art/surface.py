"""UE の頂点格子に合わせた地表マスク。地図の座標と距離は m。"""
import math


class Surface:
    def __init__(self, geometry):
        self.geometry = geometry
        self.width, self.height = geometry["size"]
        self.x0, self.y0 = geometry["origin"]
        self.step = geometry["spacing"]
        if self.step <= 0 or min(self.width, self.height) < 1:
            raise ValueError("地形の範囲が不正です")
        self.weights = bytearray(self.width * self.height)

    def stroke(self, points, radius, fade, strength=1., erase=False):
        """連続する線分までの最短距離によって円形ブラシの跡を合成する。"""
        if not points or radius <= 0 or not 0 <= fade <= radius or not 0 <= strength <= 1:
            raise ValueError("ブラシの形または強度が不正です")
        step = self.step
        for (ax, ay), (bx, by) in zip(points, points[1:] or points):
            dx, dy = bx-ax, by-ay
            sq = dx*dx+dy*dy
            left = max(0, math.ceil((min(ax,bx)-radius-self.x0)/step))
            right = min(self.width-1, math.floor((max(ax,bx)+radius-self.x0)/step))
            top = max(0, math.ceil((min(ay,by)-radius-self.y0)/step))
            bottom = min(self.height-1, math.floor((max(ay,by)+radius-self.y0)/step))
            for row in range(top, bottom+1):
                y = self.y0+row*step-ay
                for col in range(left, right+1):
                    x = self.x0+col*step-ax
                    t = min(1.,max(0.,(x*dx+y*dy)/sq)) if sq else 0.
                    inside = radius-math.hypot(x-dx*t, y-dy*t)
                    if inside < 0:
                        continue
                    a = min(1., inside/fade) if fade else 1.
                    level = round(strength*255*a*a*(3-2*a))
                    i = row*self.width+col
                    self.weights[i] = min(self.weights[i],255-level) if erase else max(self.weights[i],level)


def terrain(world):
    step = world["gridSpacingM"]
    size = world["sizeM"]
    if size % step:
        raise ValueError("地図の大きさと格子が一致しません")
    return {"origin": [-size/2]*2, "size": [int(size/step)+1]*2, "spacing": step}


def rivers(geometry, sketch):
    bed = Surface(geometry)
    bank = Surface(geometry)
    for river in sketch["rivers"]:
        path = [(p["x"], p["y"]) for p in river["points"]]
        half = river["widthM"]/2
        bed.stroke(path, half+1, min(half, 3))
        bank.stroke(path, half+6, 5)
    return {"Riverbed": bytes(bed.weights), "RiverMoisture": bytes(bank.weights)}


def region(geometry, bounds):
    """範囲を格子に揃え、全体に対する頂点位置を返す。"""
    x0,y0 = geometry["origin"]
    step = geometry["spacing"]
    w,h = geometry["size"]
    x,y,bx,by = bounds
    a = max(0,math.floor((x-x0)/step))
    b = max(0,math.floor((y-y0)/step))
    right = min(w-1,math.ceil((bx-x0)/step))
    top = min(h-1,math.ceil((by-y0)/step))
    if right<a or top<b:
        raise ValueError("範囲が地図の外です")
    size = [right-a+1,top-b+1]
    return {"origin":[x0+step*a,y0+step*b],"size":size,"spacing":step}, (a,b,*size)


def noise(x,y,seed):
    """世界座標に固定した補間ノイズ。格子の切り出しと生成順に依存しない。"""
    def at(a,b):
        n = (a*0x8da6b343 ^ b*0xd8163841 ^ seed*0xcb1ab31f) & 0xffffffff
        n = ((n ^ (n>>16))*0x45d9f3b) & 0xffffffff
        return (n ^ (n>>16))/4294967295.
    a,b = math.floor(x),math.floor(y)
    u,v = x-a,y-b
    u,v = u*u*(3-2*u), v*v*(3-2*v)
    return (at(a,b)*(1-u)+at(a+1,b)*u)*(1-v)+(at(a,b+1)*(1-u)+at(a+1,b+1)*u)*v


def street_lines(town):
    ox,oy = town["center"]["x"],town["center"]["y"]
    angle = math.radians(town["yawDeg"])
    c,s = math.cos(angle), math.sin(angle)
    for street in town["streets"]:
        yield [(ox+p["x"]*c-p["y"]*s,oy+p["x"]*s+p["y"]*c)
               for p in street["points"]],street["widthM"]


def settlement_meadow(geo, layers, excluded, town, profile):
    """町の半径内で、通行の少ない土に草地の濃淡を重ねる。"""
    density = profile["density"]
    patch_size = profile["patchSizeM"]
    fade_width = profile["edgeFadeM"]
    radius = town["radiusM"]
    if (not all(map(math.isfinite, (density, patch_size, fade_width, radius)))
            or not 0 <= density <= 1 or patch_size <= 0 or not 0 < fade_width <= radius):
        raise ValueError("町の草地設定が不正です")
    cx, cy = town["center"]["x"], town["center"]["y"]
    width, height = geo["size"]
    x0, y0 = geo["origin"]
    step = geo["spacing"]
    grass = bytearray(layers["Meadow"])
    if len(excluded) != width * height or len(grass) != len(excluded):
        raise ValueError("町の地表と除外範囲が一致しません")
    road, bed, forest = (layers[k] for k in ("Trail", "Riverbed", "ForestFloor"))
    seed = profile.get("seed", town["seed"])
    start_col = max(0, math.ceil((cx - radius - x0) / step))
    end_col = min(width, math.floor((cx + radius - x0) / step) + 1)
    start_row = max(0, math.ceil((cy - radius - y0) / step))
    end_row = min(height, math.floor((cy + radius - y0) / step) + 1)
    for row in range(start_row, end_row):
        y = y0 + row * step
        for col in range(start_col, end_col):
            x = x0 + col * step
            i = row * width + col
            if excluded[i] or not grass[i] or road[i] >= 72 or bed[i] or forest[i] >= 105:
                continue
            distance = math.hypot(x - cx, y - cy)
            if distance >= radius:
                continue
            edge = min(1, (radius - distance) / fade_width)
            patch = noise(x / patch_size, y / patch_size, seed)
            strength = density * edge * (1 - road[i] / 72) * (1 - forest[i] / 105)
            grass[i] += round((235 - min(235, grass[i])) * strength * (.35 + .65 * patch))
    return bytes(grass)


def ground_area(world, sketch, bounds, *, trees, streets, buildings, keep_clear, slope=None, edge_fade_m=0,
                settlement=None):
    """任意の地域の地表6層と配置除外を、UEの頂点格子にそろえて作る。"""
    x0,y0,x1,y1 = bounds
    bounds = (x0,y0,x1,y1)
    if not all(map(math.isfinite, bounds)) or x1<x0 or y1<y0:
        raise ValueError("対象範囲が不正です")
    if not math.isfinite(edge_fade_m) or edge_fade_m<0:
        raise ValueError("外周のぼかし幅が不正です")
    geo, rect = region(terrain(world), bounds)
    weights, excluded = ground_layers(geo, sketch, world["seed"], trees, streets, buildings, keep_clear, slope)
    if settlement is not None:
        town, profile = settlement
        weights["Meadow"] = settlement_meadow(geo, weights, excluded, town, profile)
    if edge_fade_m:
        width,height = geo["size"]
        step = geo["spacing"]
        fade = [min(1, min(col,width-1-col,row,height-1-row)*step/edge_fade_m)
                for row in range(height) for col in range(width)]
        weights = {name:bytes(round(weight*alpha) for weight,alpha in zip(values,fade))
                   for name,values in weights.items()}
    return geo, rect, weights, excluded


def ground_layers(geo, sketch, seed, trees, streets, buildings, keep_clear, slope=None):
    """樹木は幹の座標と樹冠半径、建物は中心と外接矩形の半幅、傾斜は度。"""
    water = rivers(geo,sketch)
    canopy, road, clear = (Surface(geo) for _ in range(3))
    for x,y,r in trees:
        canopy.stroke([(x,y)], r, .68*r)
    for points,width in streets:
        road.stroke(points,width*.5+2.4,2.4)
    for rect in buildings:
        x,y,dx,dy = rect[:4]
        angle = math.radians(rect[4] if len(rect)>4 else 0)
        c,s = math.cos(angle),math.sin(angle)
        reach = math.hypot(dx,dy)+2
        if x+reach<clear.x0 or y+reach<clear.y0 or x-reach>clear.x0+(clear.width-1)*clear.step or y-reach>clear.y0+(clear.height-1)*clear.step:
            continue
        _,(a,b,w,h)=region(geo,(x-reach,y-reach,x+reach,y+reach))
        for row in range(b,b+h):
            for col in range(a,a+w):
                px,py=clear.x0+col*clear.step-x,clear.y0+row*clear.step-y
                dist=math.hypot(max(0,abs(px*c+py*s)-dx),max(0,abs(py*c-px*s)-dy))
                i=row*clear.width+col
                clear.weights[i]=max(clear.weights[i],round(255*max(0,1-dist/2)))
    for x,y,r in keep_clear:
        clear.stroke([(x,y)],r+1.5,1.5)
    scree=Surface(geo)
    for slide in sketch.get("landslides",[]):
        center=slide["center"]
        radius=slide["radiusM"]
        scree.stroke([(center["x"],center["y"])],radius,radius*.6)
    for obstruction in sketch.get("barriers",[]):
        if obstruction["kind"]=="boulder":
            scree.stroke([(p["x"],p["y"]) for p in obstruction["points"]],3,2.8,.65)
    bed = water['Riverbed']
    bank = water['RiverMoisture']
    n = len(bed)
    if slope is not None and len(slope)!=n:
        raise ValueError("斜面データの範囲が違います")
    forest,meadow,edge,exclude = (bytearray(n) for _ in range(4))
    for i in range(n):
        row,col = divmod(i,canopy.width)
        x,y = canopy.x0+col*canopy.step,canopy.y0+row*canopy.step
        broad = noise(x/17,y/17,seed)
        patch = noise(x/4,y/4,seed+1)
        shade = canopy.weights[i]/255.
        traffic = max(clear.weights[i],road.weights[i])/255.
        incline = 1 if slope is None else max(0,min(1,(50-slope[i])/22))
        debris=scree.weights[i]/255
        open_ground = (1-traffic)*incline*(1-bed[i]/255.)*(1-debris)
        forest[i] = round(255*shade*open_ground*(.67+.33*patch))
        meadow[i] = round(255*(1-shade)*open_ground*(.27+.45*broad+.28*patch))
        edge[i] = round(bank[i]*open_ground)
        exclude[i] = 1 if traffic>.5 else 0
    # 崩土では砂利を増やすが、川底と同じ濡れを与えない。
    mineral=bytes(max(s,round(b*.38)) for s,b in zip(road.weights,scree.weights))
    return dict(water,ForestFloor=bytes(forest),Meadow=bytes(meadow),
                Trail=mineral,BankGrowth=bytes(edge)),bytes(exclude)
