# W1 を右下に置いた 16,128m の世界 W2 のデータを作る。W1 は読むだけ。何度でも作り直せる。
import json, os, struct, glob, math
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
for name, x, y, rad in (('アドル', 5115, 1965, 100), ('メモル', 4792, 886, 60), ('ベタ', 6036, 2162, 60)):   # DEC-413
    t = {k: ([] if isinstance(v, list) else v) for k, v in base.items()}
    t.update(id=f'TWN-{serial:06d}', name=name, center={'x': x + DX, 'y': y + DY}, radiusM=rad, seed=serial); save(f'{DST}/towns/{t["id"]}.json', t); serial += 1
sk = load(f'{DST}/sketch.json')              # 北の川（north_terrain.py が作る）
for r in load('Work/WorldPlan/north_rivers.json'):
    sk['rivers'].append({'id': f'RIV-{serial:06d}', 'name': r['name'], 'widthM': r['widthM'], 'depthM': 2, 'points': r['points']}); serial += 1
save(f'{DST}/sketch.json', sk)
w.update(worldId='W2', name='W2', sizeM=16128, nextSerial=serial); save(f'{DST}/world.json', w)
P = bytearray(open('Work/WorldPlan/world_plan_mask.raw', 'rb').read()); S1 = open(f'{SRC}/terrain_mask.evsmask', 'rb').read()[16:]
same = all(P[(1024 + i) * 2048 + 1024:(1024 + i) * 2048 + 2048] == S1[i * 1024:(i + 1) * 1024] for i in range(1024)); print('右下は W1 の分類と同じ', same); assert same
P = P.replace(b'\x0a', b'\x03')                  # 雪は、いまの道具に分類が無いので平地にする
assert max(P) <= 9
with open(f'{DST}/terrain_mask.evsmask', 'wb') as f: f.write(b'EVSMASK1' + struct.pack('<II', 2048, 2048) + P)
print('分類', sorted(Counter(P).items())); print('町', len(glob.glob(f'{DST}/towns/*.json')))
