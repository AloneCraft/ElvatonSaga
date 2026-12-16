"""登録表から位置、姿勢、接続点を復元し、UEで読み取った配置と照合する。ファイルは変更しない。"""
import json, math, sys, csv
from pathlib import Path
if not __debug__:raise RuntimeError('検査には通常のPythonを使用してください')
base=Path(__file__).resolve().parent
reg=base/'Registration'
def load(path):return json.loads(path.read_text(encoding='utf-8-sig'))
def to_world(f,q):
 t=math.radians(f['yaw_deg']);x,y,z=f['position_m'];a,b,c=q
 return [x+a*math.cos(t)-b*math.sin(t),y+a*math.sin(t)+b*math.cos(t),z+c]
def angle(a,b):return abs((a-b+180)%360-180)
obs=load(Path(sys.argv[1]))
mods=load(reg/'modules.json')
frames=load(reg/'W1.json')['frames']
meshes=load(reg/'assets.json')
bindings=load(reg/'bindings.json')
legacy=load(base/'layout.json')
assert len(legacy)==617
seen=set()
errors=[]
assert set(mods)==set(frames)
for k,m in mods.items():
 f=frames[k]
 if 'parent' in m:
  a=m['parent'];owner=frames[a['id']]
  assert math.dist(to_world(owner,a['position_m']),f['position_m'])<1e-5
  assert angle(owner['yaw_deg']+a['yaw_deg'],f['yaw_deg'])<1e-5
 for item in m['members']:
  label=item['label']
  assert label not in seen
  seen.add(label)
  obj=obs['instances'][label];p,rot,s=obj['transform']
  asset=meshes[item['mesh']]
  assert obj['mesh']==item['mesh'] and not obj['collision']
  assert s==item['scale_mesh'] and all(v>0 for v in s)
  assert rot[:2]==[asset['roll_deg'],0]
  assert angle(rot[2],f['yaw_deg']+item['yaw_deg'])<1e-5
  if asset['roll_deg']==90:s=[s[0],s[2],s[1]]
  offsets=[v*w for v,w in zip(asset['offset_m'],s)]
  anchor=to_world(f,item['position_m'])
  guess=to_world(dict(position_m=anchor,yaw_deg=rot[2]),offsets)
  errors.append(math.dist(p,guess))
  assert errors[-1]<1e-5,label
  assert obj['materials'] in asset['material_sets']
 assert len({a['id'] for a in m['layout'].get('ports',[])})==len(m['layout'].get('ports',[]))
assert seen==set(obs['instances'])
for label,folder,loc,r,s,path,mats in legacy:
 o=obs['instances'][label]
 assert path.split('.')[-1]==o['mesh'],label
 assert math.dist([v/100 for v in loc],o['transform'][0])<1e-5,label
 assert all(angle(x,y)<1e-4 for x,y in zip(r,o['transform'][1])),label
 assert math.dist(s,o['transform'][2])<1e-5,label
assert all((base.parents[1]/'Content'/(o['path'][6:]+'.uasset')).is_file() for o in meshes.values())
assert sum(o['instanced_count'] for o in meshes.values() if 'instanced_count' in o)==11982
assert len({b['id'] for b in bindings})==8
assert all(b['module'] in mods for b in bindings)
assert len(list(csv.DictReader((reg/'materials.csv').open(encoding='utf-8-sig'))))==len(obs['materials'])
castle={p['id']:p for p in mods['Castle']['layout']['ports']}
assert math.dist(to_world(frames['Castle'],castle['steps']['position_m']),[-1031.411,-2881.038,19.417262])<.001
assert math.dist(to_world(frames['Castle'],castle['landing']['position_m']),[-1048.411,-2900.038,21.817262])<.001
for k,m in mods.items():
 if k.startswith('BLD-'):
  home=m['layout']
  ports={p['id']:p for p in home['ports']}
  assert math.isclose(math.dist(ports['outside']['position_m'],ports['inside']['position_m']),3)
  assert math.isclose(home['wall_size_m'][0]/2,ports['door']['position_m'][0])
print('照合成功。静的配置',len(seen),'件、配置表',len(legacy),'件、最大位置差',round(max(errors)*1000,6),'mm')
print('家13棟の出入口、城の階段と坂、対象アセット、親の座標、姿勢、縮尺、材質を照合')
