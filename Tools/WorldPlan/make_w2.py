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
w = load(f'{SRC}/world.json'); serial = w['nextSerial']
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
north = load('Tools/WorldPlan/data/w2_north.json')   # 北の手で決めた値（DEC-413・431〜434）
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
sk = load(f'{DST}/sketch.json')              # 北の川（north_terrain.py が作る）
for v in load('Work/WorldPlan/north_rivers.json'):
    q, far = thin(v['points']); print(f'川 {v["name"]}：折れ点 {len(v["points"])} → {len(q)}、ずれは最大 {far:.0f}m')
    sk['rivers'].append({'id': f'RIV-{serial:06d}', 'name': v['name'], 'widthM': v['widthM'], 'depthM': 2, 'points': q}); serial += 1
save(f'{DST}/sketch.json', sk)
used = set()
def new(prefix, o):                          # 番号は w2_north.json の no。並びの順で付けると、足したときに宝箱を開けた記録などとずれる
    assert o['no'] >= serial and o['no'] not in used, f'番号 {o["no"]} が重なっている'
    used.add(o['no']); return f'{prefix}-{o["no"]:06d}'
bare = lambda o: {k: v for k, v in o.items() if k != 'no'}
num = lambda v: int(v) if v == int(v) else v
names = {load(p)['name']: load(p)['id'] for p in glob.glob(f'{SRC}/towns/*.json')}
idof = lambda name: town[name]['id'] if name in town else names[name]       # 北の町か、南の町
con = {}
for x in north['roads']:
    con[x['key']] = new('CON', x)
    c = {'id': con[x['key']], 'fromTown': idof(x['from']), 'toTown': idof(x['to']) if 'to' in x else '', 'widthM': x['widthM'],
         'waypoints': x['waypoints'], 'hasBridgeAt': False, 'bridgeAt': {'x': 0, 'y': 0}}
    if 'toPoint' in x: c.update(hasToPoint=True, toPoint=x['toPoint'])      # 洞窟の口・舟着き場で終わる道（DEC-437）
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
        'chests': [{'id': new('CHS', c), 'center': at(c), 'items': c['items']} for c in n['chests']],
        'enemyGroups': [{'id': new('ENM', g), 'unitType': g['unitType'], 'count': g['count'], 'center': at(g), 'spreadM': 6} for g in n['enemyGroups']],
        'gimmicks': n['gimmicks'], 'bHasExitTo': bool(to), 'exitToX': to['x'] if to else 0, 'exitToY': to['y'] if to else 0})
    if n.get('twoWay'): dg['dungeons'][-1]['bExitTwoWay'] = True         # 両口（DEC-437）
save(f'{DST}/enemies.json', e); save(f'{DST}/chests.json', ch); save(f'{DST}/dungeons.json', dg)
serial = max(used) + 1
p = north['pending']; print('まだ入れていない物：峠', len(p['passes']), '・浅瀬', len(p['fords']))
w.update(worldId='W2', name='W2', sizeM=16128, nextSerial=serial); save(f'{DST}/world.json', w)
P = bytearray(open('Work/WorldPlan/world_plan_mask.raw', 'rb').read()); S1 = open(f'{SRC}/terrain_mask.evsmask', 'rb').read()[16:]
same = all(P[(1024 + i) * 2048 + 1024:(1024 + i) * 2048 + 2048] == S1[i * 1024:(i + 1) * 1024] for i in range(1024)); print('右下は W1 の分類と同じ', same); assert same
P = np.frombuffer(P, 'u1').reshape(2048, 2048).copy(); P[P == 10] = 3     # 雪は、いまの道具に分類が無いので平地にする
assert P.max() <= 9
# ゲームは表をゆがめて読む。そのまま書くと、海岸や山が最大 200m ずれて、町や道と合わない（DEC-438）。
# 先に「出来てほしい地形」G を作り（南は W1 のゲームの地形、北は地図のまま）、ゆがみを打ち消した表を書く。
C = 16128 / 2048; X, Y = warp.pixels(2048, C); G = P.copy()
for z in north['clearMountain']:                    # 道を通すために、山を平地にする所。海岸線は変えない
    way = [(p['x'], p['y']) for p in z['points']]
    for (ax, ay), (bx, by) in zip(way, way[1:]):
        k = np.clip(((X - ax) * (bx - ax) + (Y - ay) * (by - ay)) / ((bx - ax) ** 2 + (by - ay) ** 2), 0, 1)
        G[(np.hypot(X - ax - k * (bx - ax), Y - ay - k * (by - ay)) <= z['halfWidthM']) & ((G == 5) | (G == 6))] = 3
q = np.s_[1024:, 1024:]; x, y = X[q], Y[q]; dx, dy = warp.offset(x - DX, y - DY, w['seed'])
f = np.clip(np.minimum(-x, y) / 400, 0, 1)          # W1 の北と西の端では、つなぎ目がずれないよう 400m かけて弱める
G[q] = warp.read(np.frombuffer(S1, 'u1').reshape(1024, 1024), C, x - DX + dx * f, y - DY + dy * f)
px, py, e = warp.inverse(X, Y, w['seed']); print(f'ゆがみの打ち消しの残り {e:.2f}m'); assert e < .5
P = warp.read(G, C, px, py)
dx, dy = warp.offset(X, Y, w['seed']); print(f'出来る地形と違う画素 {(warp.read(P, C, X + dx, Y + dy) != G).mean() * 100:.2f}%')
with open(f'{DST}/terrain_mask.evsmask', 'wb') as f: f.write(b'EVSMASK1' + struct.pack('<II', 2048, 2048) + P.tobytes())
print('分類', sorted(Counter(P.ravel().tolist()).items())); print('町', len(glob.glob(f'{DST}/towns/*.json')))
