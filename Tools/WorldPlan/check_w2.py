# 出来た WorldData/W2 の確かめ。UE の読み込みの検査（EvsWorldDocOps::Validate）の主な決まりと、北の置き場所を見る。
# 誤りがあれば 1 で終わる。UE の代わりではない（坂の急さ、町の自動の建物、見た目は見ない）。
import json, math, glob, sys
import numpy as np
import terrain_warp as warp
from collections import deque, Counter
D = 'WorldData/W2'
load = lambda p: json.load(open(p, encoding='utf-8-sig'))
bad = []
def ok(c, m):
    if not c: bad.append(m)
W, SK, R, E, CH, DG, PR = (load(f'{D}/{n}.json') for n in ('world', 'sketch', 'roads', 'enemies', 'chests', 'dungeons', 'protect'))
T = [load(p) for p in sorted(glob.glob(f'{D}/towns/*.json'))]; town = {t['id']: t for t in T}
north = load('Tools/WorldPlan/data/w2_north.json'); first = min(x['no'] for x in north['roads'])
N, HALF = 2048, W['sizeM'] / 2; S = W['sizeM'] / N
M = np.frombuffer(open(f'{D}/terrain_mask.evsmask', 'rb').read()[16:], 'u1').reshape(N, N)
X, Y = warp.pixels(N, S); o = load(f'{D}/terrain.json')['noiseOriginM']; dx, dy = warp.offset(X - o['x'], Y - o['y'], W['seed']); M = warp.read(M, S, X + dx, Y + dy).tobytes()     # ゲームと同じく、ゆがめた位置で読む（DEC-466）
SEA, LAKE, PLAIN, FOREST, MOUNT, PEAK, SAND = 1, 2, 3, 4, 5, 6, 7
cls = lambda x, y: M[int((HALF - x) / S) * N + int((y + HALF) / S)]
# ---- 番号
ids = Counter()
for i in ([x['id'] for k in ('mountains', 'forests', 'rivers', 'landslides', 'barriers', 'passes') for x in SK.get(k, [])] + [x['id'] for k in ('connections', 'bridges') for x in R[k]]
          + [x['id'] for x in E['groups'] + CH['chests'] + PR['areas']] + [t['id'] for t in T] + [x['id'] for t in T for k in ('gates', 'streets', 'buildings') for x in t[k]]
          + [i for d in DG['dungeons'] for i in [d['id']] + [x['id'] for x in d['chests'] + d['enemyGroups']]]): ids[i] += 1
for i, n in ids.items(): ok(n == 1, f'番号が重なる {i}')
ok(W['nextSerial'] > max(int(i.rsplit('-', 1)[1]) for i in ids if i.rsplit('-', 1)[1].isdigit()), 'nextSerial が小さい')
# ---- 品と敵の名前が実際にあるか
text = lambda p: open(p, encoding='utf-8-sig').read()
IT, UT = text('GameData/items.json'), text('GameData/unit_types.json')
UTL = json.loads(UT)['types']
for c in CH['chests'] + [c for d in DG['dungeons'] for c in d['chests']]:
    ok(c['items'], f'{c["id"]} が空')
    for l in c['items']: ok(f'"{l["item"]}"' in IT and 1 <= l['count'] <= 99, f'{c["id"]} の品 {l}')
for g in E['groups'] + [g for d in DG['dungeons'] for g in d['enemyGroups']]: ok(f'"{g["unitType"]}"' in UT and g['count'] > 0, f'{g["id"]} の敵 {g["unitType"]}')
# ---- 川・町
for r in SK['rivers']: ok(6 <= r['widthM'] <= 60 and 2 <= len(r['points']) <= 32, f'{r["id"]} の形')
SIZE = {'House': (8, 7), 'Shop': (10, 8), 'Inn': (14, 10), 'Temple': (16, 22), 'Hall': (18, 14), 'Castle': (38, 24), 'GrandStair': (16, 18)}
MARK = ('Castle', 'GrandStair')
def rect(b):
    w, d = SIZE[b['type']]; a = math.radians(b['localYawDeg']); f = (math.cos(a), math.sin(a)); g = (-f[1], f[0]); c = b['localPos']
    return [(c['x'] + f[0] * i * d / 2 + g[0] * j * w / 2, c['y'] + f[1] * i * d / 2 + g[1] * j * w / 2) for i, j in ((1, 1), (1, -1), (-1, -1), (-1, 1))]
def psd(p, a, b):
    vx, vy = b[0] - a[0], b[1] - a[1]; q = vx * vx + vy * vy; t = max(0, min(1, ((p[0] - a[0]) * vx + (p[1] - a[1]) * vy) / q)) if q else 0
    return math.dist(p, (a[0] + vx * t, a[1] + vy * t))
def inside(p, Q): return len({(b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0]) > 0 for a, b in zip(Q, Q[1:] + Q[:1])}) == 1
def gap(A, B):                              # 2 つの凸の形の間。重なれば 0
    ea, eb = list(zip(A, A[1:] + A[:1])), list(zip(B, B[1:] + B[:1]))
    cr = lambda a, b, c: (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
    if any(inside(p, B) for p in A) or any(inside(p, A) for p in B) or any(cr(*e, f[0]) * cr(*e, f[1]) < 0 and cr(*f, e[0]) * cr(*f, e[1]) < 0 for e in ea for f in eb): return 0
    return min([psd(p, *e) for p in A for e in eb] + [psd(p, *e) for p in B for e in ea])
for r in SK['rivers']:                      # 浅瀬（DEC-468）
    q = [(v['x'], v['y']) for v in r['points']]
    for f in r.get('fords', []):
        ok(not r.get('dry') and 6 <= f['lengthM'] <= 60 and .05 <= f['waterDepthM'] <= .4, f'{f["name"]} の値')
        ok(min(psd((f['at']['x'], f['at']['y']), *e) for e in zip(q, q[1:])) <= r['widthM'] / 2 + 5, f'{f["name"]} が川から離れている')
for p in SK.get('passes', []):              # 峠（DEC-468）。坂は UE の検査 CHK-13 が見る
    q = [(v['x'], v['y']) for v in p['points']]
    ok(4 <= p['widthM'] <= 30 and 2 <= len(q) <= 32 and max(abs(v) for a in q for v in a) <= HALF, f'{p["name"]} の形')
    ok(all(cls(*e) not in (SEA, LAKE) for e in (q[0], q[-1])), f'{p["name"]} の端が水の中')
cid = {c['id']: c for c in R['connections']}
isnorth = lambda t: t['name'] in {n['name'] for n in north['towns']}
for t in T:
    c, r = t['center'], t['radiusM']
    ok(60 <= r <= 400 and max(abs(c['x']), abs(c['y'])) + r + 100 <= HALF, f'{t["name"]} の半径か位置'); ok(sum(t['buildingQuota'].values()) <= 120, f'{t["name"]} の建物の合計')
    for k, n in Counter(b['type'] for b in t['buildings'] if b['type'] not in MARK).items(): ok(n <= t['buildingQuota'].get(k, 0), f'{t["name"]} の {k} が割り当てより多い')
    seen = set()
    for g in t['gates']:
        x = cid.get(g['connectionId']); ok(x and t['id'] in (x['fromTown'], x['toTown']) and g['connectionId'] not in seen, f'{g["id"]} の門の道'); seen.add(g['connectionId'])
    if not isnorth(t): continue
    near = [(dx, dy) for dx in range(-int(r + 20), int(r + 21), 6) for dy in range(-int(r + 20), int(r + 21), 6) if math.hypot(dx, dy) <= r + 20]
    ok(all(cls(c['x'] + a, c['y'] + b) not in (SEA, LAKE, PEAK) for a, b in near), f'{t["name"]} の円 +20m に水か高い山')
    plaza = min(30, max(14, r * .14)); Q = [rect(b) for b in t['buildings']]
    gates = [g['angleDeg'] for g in t['gates']]
    for i, (b, q) in enumerate(zip(t['buildings'], Q)):
        dot = [(0, 0), (.01, 0), (0, .01)]
        ok(gap(q, dot) > plaza, f'{b["name"]} が広場にかかる'); ok(max(math.hypot(*p) for p in q) <= r, f'{b["name"]} が町の円の外')
        for g in gates:
            u = (math.cos(math.radians(g)), math.sin(math.radians(g))); line = [(u[0] * plaza, u[1] * plaza), (u[0] * r, u[1] * r), (u[0] * r + .01, u[1] * r + .01)]
            ok(gap(q, line) > (4 + r * .04) / 2, f'{b["name"]} が門 {g} 度の通りにかかる')
        for q2 in Q[:i]: ok(gap(q, q2) > 1, f'{b["name"]} がほかの建物と重なる')
    for a in range(len(gates)):
        for b in range(a): ok(abs((gates[a] - gates[b] + 180) % 360 - 180) >= 30, f'{t["name"]} の門が近すぎる')
# ---- 道
pair = set()
for c in R['connections']:
    q = c.get('toPoint') if c.get('hasToPoint') else None           # 点で終わる道（DEC-465）
    ok(c.get('trail') or len(c['waypoints']) <= 8, f'{c["id"]} の折れ点が 8 点を超える')
    k = frozenset((c['fromTown'], (q['x'], q['y']) if q else c['toTown'])); ok(c['fromTown'] in town and (c['toTown'] == '' if q else c['toTown'] in town) and len(k) == 2 and k not in pair, f'{c["id"]} の端'); pair.add(k)
    if q and c['fromTown'] in town: f = town[c['fromTown']]; ok(math.dist((q['x'], q['y']), (f['center']['x'], f['center']['y'])) > f['radiusM'] and max(abs(q['x']), abs(q['y'])) <= HALF, f'{c["id"]} の終わりの点')
    ok(len(c['waypoints']) <= (256 if c.get('trail') else 8), f'{c["id"]} の折れ点が多い')
gate = lambda t, a: (t['center']['x'] + t['radiusM'] * math.cos(math.radians(a)), t['center']['y'] + t['radiusM'] * math.sin(math.radians(a)))
CUT = [(p['widthM'] / 2, [(v['x'], v['y']) for v in p['points']]) for p in SK.get('passes', [])]
cut = lambda q: any(psd(q, *e) <= h for h, l in CUT for e in zip(l, l[1:]))        # 峠・割れ目の床の上は、高い山の分類でも平らに削ってある（DEC-468・471）
def walk(name, pts, sides):                 # 6m ごとに、中心と両脇 5m を見る
    total = high = 0
    for a, b in zip(pts, pts[1:]):
        n = max(1, int(math.dist(a, b) / 6)); total += math.dist(a, b); s = (-(b[1] - a[1]) / math.dist(a, b), (b[0] - a[0]) / math.dist(a, b))
        for i in range(n + 1):
            p = (a[0] + (b[0] - a[0]) * i / n, a[1] + (b[1] - a[1]) * i / n)
            for o in sides:
                q = (p[0] + s[0] * o, p[1] + s[1] * o); ok(cls(*q) not in ((SEA, LAKE) if cut(q) else (SEA, LAKE, PEAK)), f'{name} が水か高い山を踏む {tuple(round(v) for v in p)}')
            high += cls(*p) == MOUNT
            for r in SK['rivers']:
                q = [(v['x'], v['y']) for v in r['points']]
                if not r.get('dry') and min(psd(p, *e) for e in zip(q, q[1:])) < r['widthM'] / 2 + 3: ok(False, f'{name} が川 {r["name"]} にかかる')
    print(f'道 {name}：{total:.0f}m、うち山の分類 {high * 6}m')
for c in R['connections']:
    if int(c['id'][4:]) < first: continue
    a, way, q = town[c['fromTown']], [(p['x'], p['y']) for p in c['waypoints']], c.get('toPoint')
    b = None if q else town[c['toTown']]; end = (q['x'], q['y']) if q else (b['center']['x'], b['center']['y'])
    def side(t, toward):                    # 門の位置。番号の付いた門が無い町（サーラ）は、相手の方を向く門が自動で付く
        g = next((g['angleDeg'] for g in t['gates'] if g['connectionId'] == c['id']), None); return gate(t, math.degrees(math.atan2(toward[1] - t['center']['y'], toward[0] - t['center']['x'])) if g is None else g)
    # 舟着き場の道は水ぎわで終わるので、中心線の両脇は見ない
    walk(f'{a["name"]}→{b["name"] if b else end}', [side(a, end)] + way + [side(b, (a['center']['x'], a['center']['y'])) if b else end], (0,) if q and any(cls(q['x'] + d, q['y']) in (SEA, LAKE) for d in (-24, 24)) else (-5, 0, 5))
# ---- 野の群れと宝箱
for x in E['groups'] + CH['chests']:
    if int(x['id'][4:]) < first: continue
    c = (x['center']['x'], x['center']['y']); ok(cls(*c) in (PLAIN, FOREST, SAND, MOUNT), f'{x["id"]} が水か高い山')
    for t in T: ok(math.dist(c, (t['center']['x'], t['center']['y'])) > t['radiusM'] + (40 if 'unitType' in x else 0), f'{x["id"]} が {t["name"]} に近い')
# ---- 洞窟
box = []
for d in DG['dungeons']:
    l = d['layout']; rows = l['rows']; o = l['originM']; H, V = len(rows), len(rows[0]); cell = lambda c, r: rows[r][c] if 0 <= r < H and 0 <= c < V else '#'
    ok(H == l['height'] and all(len(r) == l['width'] for r in rows) and set(''.join(rows)) <= set('#.+EX'), f'{d["key"]} の並びの形')
    find = lambda ch: [(c, r) for r in range(H) for c in range(V) if rows[r][c] == ch]
    en, ex = find('E'), find('X'); ok(len(en) == 1 and ex and (en[0][0] in (0, V - 1) or en[0][1] in (0, H - 1)), f'{d["key"]} の入口か出口')
    def reach(shut=()):
        s = set(en); q = deque(en)
        while q:
            c, r = q.popleft()
            for v in ((c + 1, r), (c - 1, r), (c, r + 1), (c, r - 1)):
                if v not in s and v not in shut and cell(*v) != '#': s.add(v); q.append(v)
        return s
    ok(set(ex) <= reach(), f'{d["key"]} の出口へ届かない')
    b = (o['x'] - H * l['cellM'], o['x'], o['y'], o['y'] + V * l['cellM']); ok(max(map(abs, b)) <= HALF, f'{d["key"]} が世界の外')
    if int(d['id'][4:]) >= first:
        ok(len(reach()) == sum(ch != '#' for r in rows for ch in r), f'{d["key"]} に届かないマスがある')
        door = {(g['col'], g['row']) for g in d['gimmicks'] if g['kind'] == 'door'}; sw = {(g['col'], g['row']) for g in d['gimmicks'] if g['kind'] == 'switch'}
        ok(all(cell(*p) == '+' for p in door) and all(cell(*p) in '.+' for p in sw), f'{d["key"]} の仕掛けのマス')
        n = next((n for n in north['dungeons'] if n['key'] == d['key']), None)      # 無ければ、W1 から写した坑道（DEC-482）。扉は横道だけなので、出口は開いたまま
        # 解く：届くスイッチ・岩のある洞窟の板で扉を開け、手に入れたカギで鍵穴（隣に立てば開く）を開ける。ゲームの EvsDungeonGimmick::Solvable と同じ順（DEC-485）
        G = d['gimmicks']; pos = lambda g: (g['col'], g['row']); shut = {g['id']: pos(g) for g in G if g['kind'] in ('door', 'lock')}; rock = any(g['kind'] == 'rock' for g in G); opened = []
        at_ = lambda x: (int((x['center']['y'] - o['y']) // l['cellM']), int((o['x'] - x['center']['x']) // l['cellM']))
        ok(all(cell(*pos(g)) == '+' for g in G if g['kind'] == 'lock') and all(cell(*pos(g)) == '.' for g in G if g['kind'] in ('rock', 'plate')), f'{d["key"]} の鍵穴・岩・板のマス')
        while True:
            s = reach(set(shut.values())); held = {i['item'] for c in d['chests'] if at_(c) in s for i in c['items']}
            go = {g['target'] for g in G if (g['kind'] == 'switch' or g['kind'] == 'plate' and rock) and pos(g) in s} \
                | {g['id'] for g in G if g['kind'] == 'lock' and g['item'] in held and any((g['col'] + a, g['row'] + b_) in s for a, b_ in ((0, 1), (0, -1), (1, 0), (-1, 0)))}
            go &= set(shut)
            if not go: break
            for k in go: del shut[k]
            opened.append(sorted(go))
        if n: ok(not shut and set(ex) <= s, f'{d["key"]} の仕掛けが解けない：{sorted(shut)}')
        if n and n['no'] in (1919, 1925): ok(not door or not set(ex) & reach(door), f'{d["key"]} の扉を開けずに奥へ行ける')     # 手形と鐘の洞窟は、扉が横道にある（手引き 56）
        for g in G:     # 岩は、板の並びへ押せること：岩の両どなりの、板と反対の側に立てる
            if g['kind'] == 'rock' and n:
                p = next(pos(q) for q in G if q['kind'] == 'plate' and (q['col'] == g['col'] or q['row'] == g['row'])); dx_, dy_ = (p[0] > g['col']) - (p[0] < g['col']), (p[1] > g['row']) - (p[1] < g['row'])
                ok(cell(g['col'] - dx_, g['row'] - dy_) in ('.', '+'), f'{d["key"]} の岩を押せない')
        for c in d['chests']:
            if 'openFlag' in c: ok(any(t.get('defeatFlag') == c['openFlag'] for g in d['enemyGroups'] for t in UTL if t['id'] == g['unitType']), f'{d["key"]} の {c["id"]} を開ける敵がいない')
        for x in d['chests'] + d['enemyGroups']:
            c = (int((x['center']['y'] - o['y']) // l['cellM']), int((o['x'] - x['center']['x']) // l['cellM'])); ok(cell(*c) == '.' and c not in sw, f'{d["key"]} の {x["id"]} が部屋の床でない')
        ok(all(cls(x, y) not in (SEA, LAKE) for x in range(int(b[0]) + 4, int(b[1]), 8) for y in range(int(b[2]) + 4, int(b[3]), 8)), f'{d["key"]} が水にかかる')
        e = (o['x'] - (en[0][1] + .5) * l['cellM'], o['y'] + (en[0][0] + .5) * l['cellM'])
        ok(not n or e == (n['entrance']['x'], n['entrance']['y']), f'{d["key"]} の入口 {e}')
        if n and d['bHasExitTo']: ok(cls(d['exitToX'], d['exitToY']) in (PLAIN, FOREST, SAND), f'{d["key"]} の出口の先が歩けない')
        if d.get('bEnterFromExit'):            # 両口（DEC-465）：入ったときに立つマスと、外の口の位置
            c, r = ex[0]; near = [(c + a, r + b_) for a, b_ in ((0, 1), (0, -1), (1, 0), (-1, 0)) if cell(c + a, r + b_) in ('.', '+')]
            ok(d['bHasExitTo'] and near and near[0] not in door | sw and not (b[0] <= d['exitToX'] <= b[1] and b[2] <= d['exitToY'] <= b[3]), f'{d["key"]} の両口')
        for k, v in box: ok(b[1] < v[0] or v[1] < b[0] or b[3] < v[2] or v[3] < b[2], f'{d["key"]} が {k} と重なる')
        for t in T:
            c, r = t['center'], t['radiusM']; ok(math.hypot(max(b[0] - c['x'], 0, c['x'] - b[1]), max(b[2] - c['y'], 0, c['y'] - b[3])) > r, f'{d["key"]} が {t["name"]} と重なる')
    box.append((d['key'], b))
print(f'町 {len(T)}・道 {len(R["connections"])}・洞窟 {len(DG["dungeons"])}・野の群れ {len(E["groups"])}・野の宝箱 {len(CH["chests"])}・番号 {len(ids)}')
for m in dict.fromkeys(bad): print('誤り：' + m)
print('誤り', len(set(bad))); sys.exit(bool(bad))
