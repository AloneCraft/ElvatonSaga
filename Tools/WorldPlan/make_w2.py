# W1 を右下に置いた 16,128m の世界 W2 のデータを作る。W1 は読むだけ。何度でも作り直せる。
import json, os, struct, glob, math
import numpy as np
import terrain_warp as warp
from collections import Counter
SRC, DST = 'WorldData/W1', 'WorldData/W2'
DX, DY = -4032, 4032          # x が北、y が東。W1 の中心を、W2 の右下 4 分の 1 の中心へ移す
def load(p): return json.load(open(p, encoding='utf-8-sig'))
def save(p, d):
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, 'w', encoding='utf-8', newline='\n') as f: json.dump(d, f, ensure_ascii=False, indent=2); f.write('\n')
def shift(o):
    if isinstance(o, dict):
        if set(o) == {'x', 'y'}: return {'x': round(o['x'] + DX, 4), 'y': round(o['y'] + DY, 4)}
        o = {k: shift(v) for k, v in o.items()}
        if o.get('bHasExitTo'): o['exitToX'] += DX; o['exitToY'] += DY   # 坑道の出口（DEC-333）
        return o
    if isinstance(o, list): return [shift(v) for v in o]
    return o
w = load(f'{SRC}/world.json')
serial = 1883                 # 北の番号の始まり。W1 の番号が進んでもずらさない（北は 1883〜2000。W1 はその後、2001 から使っている。DEC-471）
for n in ('sketch', 'chests', 'enemies', 'dungeons', 'protect'): save(f'{DST}/{n}.json', shift(load(f'{SRC}/{n}.json')))
r = load(f'{SRC}/roads.json')
for c in r['connections']:
    c['waypoints'] = shift(c['waypoints'])
    if c.get('hasBridgeAt'): c['bridgeAt'] = shift(c['bridgeAt'])
save(f'{DST}/roads.json', r)
d = load(f'{SRC}/dungeons.json')
extra = {k for x in d['dungeons'] for k in x if 'exit' in k.lower()}; print('出口の先の項目', extra)
for n in ('start', 'terrain'): save(f'{DST}/{n}.json', load(f'{SRC}/{n}.json'))
for p in glob.glob(f'{SRC}/towns/*.json'):       # 町の中の座標は、町の中心からのずれなので動かさない
    t = load(p); t['center'] = shift(t['center']); save(f'{DST}/towns/' + os.path.basename(p), t)
base = load(f'{SRC}/towns/TWN-000006.json')
north = load('Tools/WorldPlan/data/w2_north.json')   # 北の手で決めた値（DEC-413・459〜462）
town = {}
for n in north['towns']:
    t = {k: ([] if isinstance(v, list) else v) for k, v in base.items()}
    t.update(id=f'TWN-{serial:06d}', name=n['name'], center=n['center'], radiusM=n['radiusM'], seed=serial, buildingQuota=n['buildingQuota']); town[n['name']] = t; serial += 1
def thin(pts, most=32):                      # 川の折れ点は 32 点まで（EvsWorldDocOps::Validate）。形がいちばん変わらない点から抜く
    def off(a, p, b):
        vx, vy = b['x'] - a['x'], b['y'] - a['y']; q = vx * vx + vy * vy
        t = max(0, min(1, ((p['x'] - a['x']) * vx + (p['y'] - a['y']) * vy) / q)) if q else 0
        return math.hypot(p['x'] - a['x'] - vx * t, p['y'] - a['y'] - vy * t)
    keep = {0, len(pts) - 1}
    while len(keep) < min(most, len(pts)):   # 残す点の間で、線からいちばん離れた点を足していく
        k = sorted(keep); keep.add(max(((off(pts[a], pts[i], pts[b]), -i) for a, b in zip(k, k[1:]) for i in range(a + 1, b)))[1] * -1)
    k = sorted(keep); far = max([off(pts[a], pts[i], pts[b]) for a, b in zip(k, k[1:]) for i in range(a + 1, b)], default=0)
    return [pts[i] for i in k], far
P = bytearray(open('Work/WorldPlan/world_plan_mask.raw', 'rb').read()); S1 = open(f'{SRC}/terrain_mask.evsmask', 'rb').read()[16:]
same = all(P[(1024 + i) * 2048 + 1024:(1024 + i) * 2048 + 2048] == S1[i * 1024:(i + 1) * 1024] for i in range(1024)); print('右下は W1 の分類と同じ', same); assert same
P = np.frombuffer(P, 'u1').reshape(2048, 2048).copy(); P[P == 10] = 3     # 雪は、いまの道具に分類が無いので平地にする
assert P.max() <= 9
C = 16128 / 2048; X, Y = warp.pixels(2048, C); G = P.copy()             # G は、出来てほしい北の地形（地図のまま）
north_side = (X > 0) | (Y < 0)              # W1 を置いた右下の外
def near(way, r):                           # 折れ線から r m 以内の画素
    hit = np.zeros(G.shape, bool)
    for (ax, ay), (bx, by) in zip(way, way[1:]):
        i0, i1 = sorted(int(np.clip((8064 - v) / C, 0, 2047)) for v in (max(ax, bx) + r + C, min(ax, bx) - r - C)); j0, j1 = sorted(int(np.clip((v + 8064) / C, 0, 2047)) for v in (min(ay, by) - r - C, max(ay, by) + r + C))
        s = np.s_[i0:i1 + 1, j0:j1 + 1]; x, y = X[s], Y[s]; q = (bx - ax) ** 2 + (by - ay) ** 2
        k = np.clip(((x - ax) * (bx - ax) + (y - ay) * (by - ay)) / q, 0, 1) if q else 0
        hit[s] |= np.hypot(x - ax - k * (bx - ax), y - ay - k * (by - ay)) <= r
    return hit & north_side
xy = lambda pts: [(p['x'], p['y']) for p in pts]
def flatten(way, r): G[near(way, r) & ((G == 5) | (G == 6))] = 3        # 山を平地にする。海岸線は変えない
for z in north['clearMountain']: flatten(xy(z['points']), z['halfWidthM'])
rivers = load('Work/WorldPlan/north_rivers.json')
at = lambda x, y: (int(np.clip((8064 - x) / C, 0, 2047)), int(np.clip((y + 8064) / C, 0, 2047)))
def to_sea(pts):                            # 海へ届いたら、そこで終える。入り江を渡って陸へ上がる川は、水面が海の高さのまま陸を深く掘る
    for i, (a, b) in enumerate(zip(pts, pts[1:])):
        n = max(1, int(math.hypot(b['x'] - a['x'], b['y'] - a['y']) / 8)); run = 0
        for k in range(n + 1):
            x, y = a['x'] + (b['x'] - a['x']) * k / n, a['y'] + (b['y'] - a['y']) * k / n; run = run + 1 if G[at(x, y)] == 1 else 0
            if run == 4: return pts[:i + 1] + [{'x': round(x), 'y': round(y)}]
    return pts
for v in rivers: v['points'] = to_sea(v['points'])
for v in rivers: flatten(xy(v['points']), 75)                           # 川の谷。山を貫くと、川床を深く掘ることになる
for v in rivers:                                                       # 川の始まりは、いちばん近い湖か山（検査 CHK-12）
    a = v['points'][0]; d = np.hypot(X - a['x'], Y - a['y'])
    def inner(m, n):                        # 縁から n 画素より内側
        for _ in range(n): m = m & np.roll(m, 1, 0) & np.roll(m, -1, 0) & np.roll(m, 1, 1) & np.roll(m, -1, 1)
        return m
    d = np.where(inner(G == 2, 2) | inner((G == 5) | (G == 6), 2) & north_side, d, np.inf); i = np.unravel_index(d.argmin(), d.shape)
    print(f'川 {v["name"]} の始まりを {d[i]:.0f}m 動かした'); assert d[i] < 400
    if d[i] > 8: v['points'].insert(0, {'x': round(float(X[i])), 'y': round(float(Y[i]))})
sk = load(f'{DST}/sketch.json')              # 北の川（north_terrain.py が作る）
for v in rivers:
    q, far = thin(v['points']); print(f'川 {v["name"]}：折れ点 {len(v["points"])} → {len(q)}、ずれは最大 {far:.0f}m')
    sk['rivers'].append({'id': f'RIV-{serial:06d}', 'name': v['name'], 'widthM': v['widthM'], 'depthM': 2, 'points': q}); serial += 1
used = set()
def new(prefix, o):                          # 番号は w2_north.json の no。並びの順で付けると、足したときに宝箱を開けた記録などとずれる
    assert o['no'] >= serial and o['no'] not in used, f'番号 {o["no"]} が重なっている'
    used.add(o['no']); return f'{prefix}-{o["no"]:06d}'
bare = lambda o: {k: v for k, v in o.items() if k != 'no'}
for f in north['fords']: next(v for v in sk['rivers'] if v['name'] == f['river']).setdefault('fords', []).append({k: v for k, v in f.items() if k != 'river'})   # 浅瀬（DEC-468）
sk['passes'] = sk.get('passes', []) + [{'id': new('PAS', p), **bare(p)} for p in north['passes']]                                                             # 峠（DEC-468）
save(f'{DST}/sketch.json', sk)
num = lambda v: int(v) if v == int(v) else v
names = {load(p)['name']: load(p)['id'] for p in glob.glob(f'{SRC}/towns/*.json')}
idof = lambda name: town[name]['id'] if name in town else names[name]       # 北の町か、南の町
con = {}
for x in north['dropWaypoints']:             # 南の道のうち、W2 だけ折れ点を消す所
    w1 = next(c for c in r['connections'] if c['id'] == x['road'])['waypoints']; w1.remove(x['at'])
for x in north['roads']:
    con[x['key']] = new('CON', x)
    c = {'id': con[x['key']], 'fromTown': idof(x['from']), 'toTown': idof(x['to']) if 'to' in x else '', 'widthM': x['widthM'],
         'waypoints': x['waypoints'], 'hasBridgeAt': False, 'bridgeAt': {'x': 0, 'y': 0}}
    if 'toPoint' in x: c.update(hasToPoint=True, toPoint=x['toPoint'])      # 洞窟の口・舟着き場で終わる道（DEC-465）
    r['connections'].append(c)
save(f'{DST}/roads.json', r)
for n in north['towns']:
    t = town[n['name']]
    t['gates'] = [{'id': new('GAT', g), 'connectionId': con[g['road']], 'angleDeg': g['angleDeg'], 'angleFixed': True} for g in n['gates']]
    t['buildings'] = [{'id': new('BLD', b), 'name': b['name'], 'type': b['type'], 'placement': 'Manual', 'localPos': {'x': b['x'], 'y': b['y']}, 'localYawDeg': b['yawDeg'],
                       'streetId': '', 'worldPos': {'x': 0, 'y': 0}, 'worldYawDeg': 0} for b in n['buildings']]
    save(f'{DST}/towns/{t["id"]}.json', t)
e, ch, dg = (load(f'{DST}/{n}.json') for n in ('enemies', 'chests', 'dungeons'))
e['groups'] += [{'id': new('ENM', g), **bare(g)} for g in north['enemies']]
ch['chests'] += [{'id': new('CHS', c), **bare(c)} for c in north['chests']]
CELL = 8
for n in north['dungeons']:
    rows = n['rows']; row = next(i for i, l in enumerate(rows) if 'E' in l); col = rows[row].index('E')
    ox, oy = num(n['entrance']['x'] + (row + .5) * CELL), num(n['entrance']['y'] - (col + .5) * CELL)     # 並びの北西の角
    at = lambda c: {'x': num(ox - (c['row'] + .5) * CELL), 'y': num(oy + (c['col'] + .5) * CELL)}
    to = n.get('exitTo')
    dg['dungeons'].append({'id': new('DGN', n), 'key': n['key'], 'name': n['name'], 'kind': n['kind'], 'tier': n['tier'],
        'layout': {'id': n['key'], 'width': len(rows[0]), 'height': len(rows), 'cellM': CELL, 'originM': {'x': ox, 'y': oy}, 'seed': 0, 'generatorVersion': 1, 'rows': rows},
        'chests': [{'id': new('CHS', c), 'center': at(c), 'items': c['items'], **({'openFlag': c['openFlag']} if 'openFlag' in c else {})} for c in n['chests']],
        'enemyGroups': [{'id': new('ENM', g), 'unitType': g['unitType'], 'count': g['count'], 'center': at(g), 'spreadM': 6} for g in n['enemyGroups']],
        'gimmicks': n['gimmicks'], 'bHasExitTo': bool(to), 'exitToX': to['x'] if to else 0, 'exitToY': to['y'] if to else 0})
    if n.get('twoWay'): dg['dungeons'][-1]['bEnterFromExit'] = True         # 両口（DEC-465）
save(f'{DST}/enemies.json', e); save(f'{DST}/chests.json', ch); save(f'{DST}/dungeons.json', dg)
assert max(used) <= 2000, '北の番号が 2000 を越えた。2001 からは W1 が使う'
print('峠', len(sk['passes']), '・浅瀬', len(north['fords']))
w.update(worldId='W2', name='W2', sizeM=16128, nextSerial=max(w['nextSerial'], max(used) + 1)); save(f'{DST}/world.json', w)
# ゲームは表をゆがめて読む。起伏のノイズの原点を W1 の中心に合わせると、南は W1 と同じ地形になる（DEC-467）。
# 北は、そのまま書くと海岸や山が最大 200m ずれるので、ゆがみを打ち消した表を書く（DEC-466）。南との境から 400m は、つなぎ目がずれないよう弱める。
info = load(f'{DST}/terrain.json'); info['noiseOriginM'] = {'x': DX, 'y': DY}; save(f'{DST}/terrain.json', info)
px, py, e = warp.inverse(X - DX, Y - DY, w['seed']); print(f'ゆがみの打ち消しの残り {e:.2f}m'); assert e < .5
f = np.clip(np.hypot(np.maximum(X, 0), np.maximum(-Y, 0)) / 400, 0, 1); T = warp.read(G, C, X + (px + DX - X) * f, Y + (py + DY - Y) * f)
T[1024:, 1024:] = np.frombuffer(S1, 'u1').reshape(1024, 1024); P = T
dx, dy = warp.offset(X - DX, Y - DY, w['seed']); far = np.hypot(np.maximum(X, 0), np.maximum(-Y, 0)) > 650
print(f'出来る地形と違う画素（境から 650m より北と西） {(warp.read(P, C, X + dx, Y + dy) != G)[far].mean() * 100:.2f}%')
with open(f'{DST}/terrain_mask.evsmask', 'wb') as f: f.write(b'EVSMASK1' + struct.pack('<II', 2048, 2048) + P.tobytes())
print('分類', sorted(Counter(P.ravel().tolist()).items())); print('町', len(glob.glob(f'{DST}/towns/*.json')))
