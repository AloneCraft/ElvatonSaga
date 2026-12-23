# 北オフェーリアの山・湖・川・森・砂地を作り直す。海岸線と南（W1）は変えない。
# 順番: compose.ps1 の後は、その出力を world_plan_mask_base.raw に写してから、これ → make_w2.py。
import json, math, random
N = 2048
B = open('Work/WorldPlan/world_plan_mask_base.raw', 'rb').read()
P = bytearray(B)
rnd = random.Random(1223)
G = {}
def noise(x, y, s):
    def h(a, b):
        k = (a, b, s)
        if k not in G: G[k] = random.Random(a * 374761393 + b * 668265263 + s * 1442695040).random()
        return G[k]
    a, b = math.floor(x), math.floor(y); u, v = x - a, y - b; u = u*u*(3-2*u); v = v*v*(3-2*v)
    p = h(a, b) + (h(a+1, b) - h(a, b)) * u; q = h(a, b+1) + (h(a+1, b+1) - h(a, b+1)) * u
    return p + (q - p) * v
def fbm(x, y, s): return .55*noise(x/70, y/70, s) + .3*noise(x/30, y/30, s+1) + .15*noise(x/11, y/11, s+2)
def keep(x, y):
    if x >= 1024 and y >= 1024: return True                 # 南（W1）
    x, y = x + (fbm(x, y, 900)-.5)*170, y + (fbm(x, y, 910)-.5)*130   # 残す所の境目は、直線にしない
    if 880 <= x and 930 <= y < 1024: return True            # 南北を隔てる山の帯
    if 1420 <= x and 640 <= y < 940: return True            # ベタ・アドル・メモルと湿地、守りの洞窟
    return False
def pt(u, v): return (u*N, v*N)
free = [False] * (N*N)
for y in range(N):
    for x in range(N):
        i = y*N + x
        if B[i] in (1, 10) or keep(x, y): continue
        free[i] = True
        if B[i] in (2, 4, 5, 6, 7): P[i] = 3
def stamp(points, width, fn, seed, warp=34):
    for (ax, ay), (bx, by) in zip(points, points[1:]):
        r = width + warp + 40
        for y in range(max(0, int(min(ay, by)-r)), min(N, int(max(ay, by)+r))):
            for x in range(max(0, int(min(ax, bx)-r)), min(N, int(max(ax, bx)+r))):
                i = y*N + x
                if not free[i]: continue
                wx = x + (fbm(x, y, seed)-.5)*warp*2; wy = y + (fbm(x, y, seed+7)-.5)*warp*2
                dx, dy = bx-ax, by-ay; t = max(0, min(1, ((wx-ax)*dx + (wy-ay)*dy) / (dx*dx + dy*dy)))
                d = math.hypot(wx-ax-t*dx, wy-ay-t*dy) / (width * (.55 + .9*fbm(x, y, seed+13)))
                if d < 1: fn(i, d)
def mountain(i, d): P[i] = 6 if d < .38 else (5 if P[i] != 6 else 6)
def fill(cls):
    def f(i, d):
        if P[i] == 3: P[i] = cls
    return f
# 山脈（u は西から東、v は北から南。0〜1）
ranges = {
 '西の背骨': [(.335,.40),(.355,.50),(.320,.585),(.335,.68),(.300,.765)],
 '北の弓':   [(.395,.325),(.455,.255),(.545,.235),(.625,.275),(.700,.245),(.800,.265)],
 '斜めの嶺': [(.405,.485),(.475,.425),(.565,.405),(.625,.345),(.625,.275)],
 '東の独立峰': [(.865,.245),(.915,.285),(.935,.345)],
 '南西の枝': [(.475,.425),(.480,.505),(.525,.540)],
}
for k, (name, pts) in enumerate(ranges.items()):
    stamp([pt(*p) for p in pts], 58 if name != '南西の枝' else 40, mountain, 100+k*20)
# 湖
def lake(u, v, rx, ry, seed):
    cx, cy = pt(u, v)
    for y in range(int(cy-ry*1.6), int(cy+ry*1.6)):
        for x in range(int(cx-rx*1.6), int(cx+rx*1.6)):
            i = y*N+x
            if free[i] and math.hypot((x-cx)/rx, (y-cy)/ry) < .6 + .8*fbm(x, y, seed): P[i] = 2
lake(.505,.335, 95, 52, 301)      # 弓の内側の大きな湖
lake(.715,.385, 46, 34, 302)
lake(.385,.565, 26, 58, 303)
# 砂地と森
stamp([pt(.66,.355), pt(.80,.345), pt(.86,.39)], 62, fill(7), 400, 50)
for k, pts in enumerate([[(.43,.37),(.47,.375)], [(.56,.30),(.62,.315)], [(.40,.52),(.44,.555)], [(.255,.47),(.285,.52)],
                         [(.58,.455),(.68,.45)], [(.75,.305),(.80,.32)], [(.37,.27),(.385,.23)], [(.87,.41),(.93,.42)]]):
    stamp([pt(*p) for p in pts], 34, fill(4), 500+k*11, 40)
# 島の山と森
for k,(u,v) in enumerate([(.178,.215),(.118,.232),(.312,.235),(.215,.335),(.305,.150)]):
    stamp([pt(u-.008,v-.018),pt(u+.008,v+.018)], 24, mountain, 600+k*11, 16)
for k,(u,v) in enumerate([(.205,.130),(.135,.155),(.218,.365),(.283,.300),(.322,.335),(.135,.300)]):
    stamp([pt(u-.006,v-.008),pt(u+.006,v+.008)], 22, fill(4), 660+k*11, 14)
# 川（始点から終点へ。蛇行させ、海か湖に届いた所で止める）
courses = [
 ('長の川',   [(.505,.355),(.465,.385),(.425,.395),(.385,.430),(.345,.445),(.300,.455),(.215,.470)], 20),
 ('北の川',   [(.515,.335),(.520,.305),(.545,.265),(.575,.215),(.580,.130)], 14),
 ('東の川',   [(.530,.340),(.555,.340),(.615,.385),(.700,.385),(.735,.400),(.775,.420),(.840,.425)], 16),
 ('南谷の川', [(.500,.365),(.530,.420),(.570,.450),(.650,.465),(.720,.450)], 12),
 ('岬の川',   [(.325,.585),(.360,.600),(.385,.585)], 10),
 ('岬の南川', [(.318,.665),(.285,.690),(.240,.700)], 10),
]
rivers = []
for k, (name, pts, w) in enumerate(courses):
    path = []
    for (au, av), (bu, bv) in zip(pts, pts[1:]):
        (ax, ay), (bx, by) = pt(au, av), pt(bu, bv); L = math.hypot(bx-ax, by-ay); n = max(1, int(L/8))
        for s in range(n):
            t = s/n; x, y = ax+(bx-ax)*t, ay+(by-ay)*t; a = math.sin(math.pi*t)
            o = (noise((x+y)/40, (x-y)/40, 700+k)-.5)*44*a
            path.append((x - (by-ay)/L*o, y + (bx-ax)/L*o))
    path.append(pt(*pts[-1]))
    out = []; left = False
    for x, y in path:
        i = int(y)*N+int(x); out.append((x, y))
        if B[i] == 1: break
        if P[i] != 2: left = True
    rivers.append((name, w, out))
    for x, y in out:                                     # 川の谷は、山を切り開く
        for dy in range(-9, 10):
            for dx in range(-9, 10):
                i = (int(y)+dy)*N+int(x)+dx
                if dx*dx+dy*dy <= 81 and free[i] and P[i] in (5, 6): P[i] = 3
    print(name, '終点の分類', B[int(out[-1][1])*N+int(out[-1][0])], P[int(out[-1][1])*N+int(out[-1][0])])
open('Work/WorldPlan/world_plan_mask.raw', 'wb').write(P)
L = json.load(open('Tools/WorldPlan/data/w2_lines_base.json', encoding='utf-8-sig'))
L['rivers'] = L['rivers'] + [[round(c/N, 5) for p in out for c in p] for _, _, out in rivers]
json.dump(L, open('Work/WorldPlan/w2_lines.json', 'w', encoding='utf-8'), ensure_ascii=False)
# make_w2.py が世界の座標で読む（x=北, y=東）
json.dump([{'name': n, 'widthM': w, 'points': [{'x': round((N/2-y)*16128/N), 'y': round((x-N/2)*16128/N)} for x, y in out]} for n, w, out in rivers],
          open('Work/WorldPlan/north_rivers.json', 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
