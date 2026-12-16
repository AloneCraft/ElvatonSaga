"""保存済みW1から読み取った寸法と姿勢を、レベルエディター向けの相対座標に変換する。配置は行わない。"""
import csv, json, math, sys
from pathlib import Path
from collections import Counter
from itertools import product
base=Path(__file__).resolve().parent
project=base.parents[1]
out=base/'Registration'
def read(path):return json.loads(path.read_text(encoding='utf-8-sig'))
obs=read(Path(sys.argv[1]))
town=read(project/'WorldData/W1/towns/TWN-000801.json')
sketch=read(project/'WorldData/W1/sketch.json')
chapter=next(c for c in read(project/'GameData/chapters.json')['chapters'] if c['id']=='ch01')
npc={t['id']:t for t in read(project/'GameData/scenario_minimal.json')['talkers'] if t['id'].startswith('ch01_')}
instances=obs['instances']
def xy(d):return [d['x'],d['y']]
def clean(v):return [round(i,6) for i in v]
def plus(a,b):return [i+j for i,j in zip(a,b)]
def minus(a,b):return [i-j for i,j in zip(a,b)]
def mul(a,b):return [i*j for i,j in zip(a,b)]
def yaw(v,degrees):
 x,y,z=v;t=math.radians(degrees)
 return [x*math.cos(t)-y*math.sin(t),x*math.sin(t)+y*math.cos(t),z]
def relative(pos,frame):return clean(yaw(minus(pos,frame['position_m']),-frame['yaw_deg']))
def world(pos,frame):return plus(frame['position_m'],yaw(pos,frame['yaw_deg']))
def frame(p,r=0):return dict(position_m=clean(p),yaw_deg=r)
def root(name):
 p,r,s=instances[name]['transform']
 assert r[:2]==[0,0]
 return frame(p,r[2])
def write(name,data):
 (out/name).write_text(json.dumps(data,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
def table(name,keys,rows):
 with (out/name).open('w',encoding='utf-8-sig',newline='') as f:
  w=csv.writer(f);w.writerow(keys);w.writerows(rows)
def bounds(points):
 return [clean([fn(a) for a in zip(*points)]) for fn in (min,max)]
def orient(v,roll):return [v[0],v[2],-v[1]] if roll==90 else v
def oriented_box(b,r):return bounds([orient(q,r) for q in product(*zip(*b))])
def span(b):return clean(minus(b[1],b[0]))
def mid(b):return clean(mul(plus(*b),[.5]*3))
def box2(b):return [q[:2] for q in b]
def pad(b,d):return [clean([x+s*d for x in row]) for row,s in zip(b,[-1,1])]
def port(name,kind,p,angle,source='仮',**kw):
 return dict(id=name,kind=kind,position_m=clean(p),yaw_deg=angle,basis=source,**kw)
def area(b,exclusion,decor,contact,ports,**kw):
 return dict(footprint_xy_m=b,exclude_plants_xy_m=exclusion,decoration_xy_m=decor,contact_m=contact,ports=ports,**kw)
def residence(d,w,h):
 x,y=d/2,w/2
 b=[[-x,-y],[x,y]]
 return area(b,pad(b,1),[[[-x+1,-y+1],[x-1,y-1]]],[[i*x,j*y,0] for i,j in product([-1,1],repeat=2)],[
 port('door','entrance',[x,0,.15],0,'FEvsBuildingShape',width_m=1.6,height_m=2.4),
 port('inside','exit',[x-1.5,0,.15],0,'FEvsBuildingShape'),
 port('outside','road',[x+1.5,0,.15],0,'FEvsBuildingShape'),
 port('host','npc',[x-1.5,1.4,.15],0),
 port('approach','event',[x+2.5,0,0],180),
 port('roof','module',[0,0,h],0,'既存壁上端')],keep_clear_xy_m=[[[x-1.5,-.8],[x+1.5,.8]]],wall_size_m=[d,w,h])
special={
'MorningCastleCargo':area([[-12,-15],[12,19]],[[-12,-19],[13.5,19]],[[[5,-14],[11,-7]],[[5,7],[11,14]]],[[12,0,0],[-12,-15,0],[-12,15,0],[12,17,0]],[
 port('gate','entrance',[4,0,2.4],0,'EvsCastle',width_m=5,height_m=5),
 port('inside','exit',[2.5,0,2.4],0),port('steps','road',[12,0,0],0,'EvsCastle',width_m=10),
 port('ramp','road',[12,17,0],0,'EvsCastle',width_m=4),
 port('landing','module',[-7,17,2.4],-90,'EvsCastle'),
 port('cargo','entrance',[-7,15,2.4],90,'EvsCastle',width_m=4,height_m=4),
 port('guard_candidate','npc',[4.5,3,2.4],0),port('arrival','event',[13.5,0,0],180),
 port('gate_lintel','module',[4,0,7.4],0,'実寸')],keep_clear_xy_m=[[[2.5,-6],[13.5,6]],[[-10,15],[12,19]]],body_m=[24,30,14]),
'MorningCart':area([[-1.218,-1.03],[2.498,1.03]],[[-1.5,-1.5],[3,1.5]],[[[-1,-.65],[1,.65]]],[[0,-.88,0],[0,.88,0]],[
 port('drawbar','module',[2.49,0,.5],0),port('shaft','module',[0,0,.625],0,'Blender'),
 port('load','entrance',[-1.22,0,.83],180),port('pull','exit',[2.8,0,0],0),
 port('street','road',[3,0,0],0),port('vendor_candidate','npc',[0,-1.55,0],90),
 port('talk','event',[0,-2.45,0],90)],decoration_note='荷台は既存の魚籠で使用中。空荷版のみ。'),
'MorningFerry':area([[-4.015,-1.6],[4.015,1.6]],[[-4.5,-2],[4.5,2]],[[[-2.2,-1.1],[2.2,1.1]]],[[0,0,0],[-2,0,.024],[2,0,.024]],[
 port('bow','module',[4,0,1.28],0,'Blender'),port('stern','module',[-4,0,1.28],180,'Blender'),
 port('board','entrance',[0,1.6,.9],90),port('leave','exit',[0,-1.6,.9],-90),
 port('boatman','npc',[-1,0,.12],0),port('observe','event',[0,0,0],0,'範囲は章データ参照')],decoration_note='道路は舟体でなく桟橋の陸側に接続。'),
'MorningGable':residence(8,8,4),
'MorningWheel':area([[-.625,-.625],[.625,.625]],[[-.8,-.8],[.8,.8]],[],[[0,0,0]],[port('axle','module',[0,0,0],0,'Blender'),port('clue','event',[0,0,0],0,'視覚演出のみ')],surface='湖面。章進行は山崩れの範囲判定')
}
assets={};asset_rows=[]
for name,obj in sorted(obs['meshes'].items()):
 roll=90 if name=='SM_WoodenPlank_01' else 0
 b=oriented_box(obj['bounds_m'],roll)
 # 底面中心を配置基準にし、機能的な基準があるものは足元、軸または水面を優先する。
 pivot=mid(b);pivot[2]=b[0][2]
 note='外接箱の底面中心'
 if name in special:
  pivot=[0,0,0];note={'MorningCart':'車軸の直下','MorningCastleCargo':'坂を除く城の底面中心','MorningWheel':'車軸中心・浮遊面','MorningGable':'壁の底面中心','MorningFerry':'船底中央'}[name]
 elif any(s in name for s in ('Hornbeam','Elderberry','Grass')):
  pivot=[0,0,0];note='根元の既存原点'
 local=[clean(minus(q,pivot)) for q in b]
 front='基準のみ・正面なし'
 if name in ('MorningCart','MorningGable','MorningCastleCargo'):front='引き手側' if name=='MorningCart' else '入口側'
 if name=='MorningFerry':front='船首と定義した側'
 if roll:front='板を連結して延ばす側。板の長辺はY'
 if name in ('SM_FallenFirTree','SM_MossyLog'):front='幹の長軸の正側'
 info=special.get(name,area(box2(local),pad(box2(local),.1),[],[[0,0,0]],[]))
 if name in ('SM_WoodenPlank_01','SM_WoodenPost','SM_WoodenBox','SM_WoodenBarrelB','MorningBasket','MorningRope'):
  info['ports']=[port('base','module',[0,0,0],0,'配置基準'),port('top','module',[0,0,span(b)[2]],0,'外接箱')]
 if roll:
  info['ports']+=[port('next','module',[.16,0,0],0,'現行の板間隔')]
 if name in ('SM_FallenFirTree','SM_MossyLog'):
  info['ports']=[port('end'+str(i),'module',[v[0],0,span(b)[2]/2],180 if i==0 else 0,'長軸の端') for i,v in enumerate(local)]
 assets[name]=dict(**obj,placement_size_m=span(b),front=front,pivot=note,roll_deg=roll,offset_m=clean([-q for q in pivot]),**info)
 asset_rows.append([name,obj['path'],*span(b),front,note,roll,*assets[name]['offset_m']])
frames={};modules={};bindings=[];poses=[];port_rows=[]
def module(key,anchor,policy,link,info=None):
 frames[key]=anchor
 modules[key]=dict(policy=policy,reference=link,layout=info or {},members=[])
def from_town(offset):
 assert town['yawDeg']==0
 return plus(xy(town['center']),offset)
def point(key,kind,xyz,source):
 entry=port(key,kind,xyz,0,source)
 return entry
module('Castle',root('Morning_Castle'),'fixed','BLD-001651',special['MorningCastleCargo'])
module('Market',root('Morning_Cart'),'fixed','TWN-000801 / ch01_fishmonger',special['MorningCart'])
module('Boat',root('Morning_Ferry'),'fixed','RIV-001642 / ch01.2',special['MorningFerry'])
module('Wheel',root('Morning_Wheel'),'fixed','ch01 / 湖面',special['MorningWheel'])
# 桟橋は現行の板列の中央が基準。陸側を+Xとするので、ワールド+Yを正面とする。
deck=frame([-987.97,-2836.5,19.89],90)
module('Dock',deck,'fixed-group','Boat',area([[-1.05,-1.75],[1.05,1.75]],[[-1.6,-2.1],[2,2.1]],[[[-.7,.7],[.7,1.4]]],[relative(instances['MQ_WoodenPost_'+str(i)]['transform'][0],deck) for i in range(1,7)],[
 port('shore','road',[1.6,0,0],0),port('entry','entrance',[.86,0,.03795],0),
 port('board','exit',[-.9,0,.03795],180),port('post','module',[-.9,1.63,-.68],0,'現行の杭1'),
 port('deckhand','npc',[.2,-.7,.03795],90),port('look','event',[-.8,0,.04],180)],contact_note='杭の原点。泥の深さは配置時に再測定。'))
slide=next(k for k in sketch['landslides'] if k['id']=='SLD-001643')
module('Slide',frame(xy(slide['center'])+[0]),'fixed-region','SLD-001643',dict(radius_m=slide['radiusM']))
module('River',frame(xy(next(k for k in sketch['rivers'] if k['id']=='RIV-001642')['points'][0])+[0]),'scatter','RIV-001642')
module('Town',frame(xy(town['center'])+[0]),'generated','TWN-000801')
for k,g in sorted(obs['town'].items()):
 if k.startswith('EVS_Building_') and k!='EVS_Building_BLD-001651':
  key=k.split('_')[-1]
  q=instances['MorningGable_'+k]['transform']
  d,w,h=mul([8,8,4],q[2])
  assert math.dist(g['actor'][0],q[0])<.001 and abs(g['actor'][1][2]-q[1][2])<.001
  module(key,frame(q[0],q[1][2]),'generated',k,residence(d,w,h))
 elif k.startswith(('EVS_Street_','EVS_Plaza_')):
  module(k,frame(g['center_m']),'generated','TWN-000801',dict(material='M_Paving',approx_extent_m=g['extent_m'],note='外接箱。道の実形は生成器が持つ。'))
 elif k.startswith('EVS_Bridge_'):
  module('Bridge',frame(g['actor'][0],g['actor'][1][2]),'generated',k,dict(material='M_OakDeck'))
barriers={}
for s in sketch['barriers']:
 if 1644<=int(s['id'][4:])<=1650:
  pts=[xy(p) for p in s['points']]
  barriers[s['id']]=s['kind'],pts
  module(s['id'],frame(pts[0]+[0]),'fixed-region',s['id'],dict(radius_m=.8,line_m=[clean(minus(q,pts[0])) for q in pts]))
def nearest(pos,kind):
 choices=[]
 for k,(typ,pts) in barriers.items():
  if typ!=kind:continue
  for i,(a,b) in enumerate(zip(pts,pts[1:])):
   v=minus(b,a)
   t=max(0,min(1,sum(x*y for x,y in zip(minus(pos,a),v))/sum(x*x for x in v)))
   q=plus(a,[t*x for x in v])
   choices.append((math.dist(pos[:2],q),k,i,t))
 return min(choices)
def select(name,obj):
 p,r,s=obj['transform'];mesh=obj['mesh']
 if name.startswith('MorningGable_'):return name.split('_')[-1],'follow-building'
 if name in ('Morning_Castle','Morning_Cart','Morning_Ferry','Morning_Wheel'):return {'Morning_Castle':'Castle','Morning_Cart':'Market','Morning_Ferry':'Boat','Morning_Wheel':'Wheel'}[name],'fixed'
 if mesh in ('SM_WoodenBox','SM_WoodenBarrelB','MorningBasket'):return 'Market','decor'
 if mesh in ('SM_WoodenPost','SM_WoodenPlank_01','MorningRope'):return 'Dock','decor' if mesh=='MorningRope' else 'follow-module'
 if mesh=='SM_IcelandicBoulder' and s[0]>3:return 'Slide','follow-region'
 if mesh in ('SM_IcelandicBoulder','SM_FallenFirTree'):
  dist,key,i,t=nearest(p,'log' if mesh=='SM_FallenFirTree' else 'boulder')
  assert dist<.8,(name,dist)
  return key,'follow-line'
 assert mesh in ('SM_MossyLog','SM_HovsBeachRock')
 return 'River','scatter'
maxerr=0
for name,o in sorted(instances.items()):
 key,policy=select(name,o)
 f=frames[key];m=assets[o['mesh']]
 pos,rotation,scale=o['transform']
 assert not o['collision'] and rotation[:2]==[m['roll_deg'],0]
 factor=orient(scale,m['roll_deg']);factor=list(map(abs,factor))
 offset=mul(m['offset_m'],factor)
 anchor=minus(pos,yaw(offset,rotation[2]))
 loc=relative(anchor,f)
 heading=round(rotation[2]-f['yaw_deg'],6)
 rebuilt=plus(world(loc,f),yaw(offset,heading+f['yaw_deg']))
 maxerr=max(maxerr,math.dist(pos,rebuilt))
 modules[key]['members'].append(dict(label=name,mesh=o['mesh'],policy=policy,position_m=loc,yaw_deg=heading,scale_mesh=scale))
 poses.append([name,key,o['mesh'],policy,*loc,heading,*scale])
 if o['materials'] not in m.setdefault('material_sets',[]):m['material_sets'].append(o['materials'])
for key in modules:
 f=frames[key]
 if key=='Town':continue
 parent={'Dock':'Boat','Wheel':'Slide','Slide':'River'}.get(key,'River' if key.startswith('BAR-') else 'Town')
 modules[key]['parent']=dict(id=parent,position_m=relative(f['position_m'],frames[parent]),yaw_deg=f['yaw_deg']-frames[parent]['yaw_deg'])
# 物語の座標は読み取り専用。ゲームに高さの指定がない点はZを推測しない。
def binding(key,ref,kind,world_xy,source,radius=None):
 f=frames[key]
 v=relative(world_xy+[0],f)[:2]
 assert math.dist(world(v+[0],f)[:2],world_xy)<.00001
 bindings.append(dict(module=key,id=ref,kind=kind,xy_m=v,z_policy='元の地面・床で判定',radius_m=radius,source=source))
for k,t in npc.items():
 assert t['town']==town['id']
 binding({'ch01_guard':'Castle','ch01_fishmonger':'Market','ch01_child':'Bridge','ch01_merchant':'Town'}[k],k,'npc',from_town(xy(t['location'])),'GameData/scenario_minimal.json')
binding('Market','ch01.start','player',from_town(xy(chapter['start'])),'GameData/chapters.json')
for i,s in enumerate(chapter['steps'],1):
 if 'place' not in s:continue
 pos=xy(s['place'])
 binding('Boat' if i==2 else 'Slide','ch01.'+str(i),'event',pos if s.get('world') else from_town(pos),'GameData/chapters.json',s['radiusM'])
for k,mod in modules.items():
 for e in mod['layout'].get('ports',[]):port_rows.append([k,e['id'],e['kind'],*e['position_m'],e['yaw_deg'],e['basis'],e.get('width_m',''),e.get('height_m','')])
for b in bindings:port_rows.append([b['module'],b['id'],b['kind'],*b['xy_m'],'地面取得','指定なし',b['source'],'',''])
assert len(instances)==630 and len(assets)==20 and len(bindings)==8 and maxerr<.00001
assert sum(len(m['members']) for m in modules.values())==630
counts=Counter()
for group,rows in obs['groups'].items():
 for name,count in rows:counts[name]+=count
assert sum(counts.values())==11982
for k,n in counts.items():assets[k]['instanced_count']=n
for k in assets:assets[k]['static_count']=sum(o['mesh']==k for o in instances.values())
materials=[]
for path in sorted(obs['materials']):
 uses=set()
 for k,o in instances.items():
  if path in o['materials']:uses.add(o['mesh'])
 for k,m in modules.items():
  if m['layout'].get('material')==path.split('/')[-1]:uses.add(k)
 if path.endswith('M_Chapter_Banks'):uses.add('Landscape 30区画')
 if path.endswith(('M_VillageStone','M_VillageBeam')):uses.add('生成済み住宅・店13棟')
 if '/Plants/' in path:uses.add('植生の共通材質')
 materials.append([path,' / '.join(sorted(uses)) or '直接の配置参照なし・メッシュ内部の参照は別途確認'])
out.mkdir(exist_ok=True)
table('modules.csv',['親単位','対象','扱い','上位','構成数','接続点数','内訳'],[[k,v['reference'],v['policy'],v.get('parent',{}).get('id',''),len(v['members']),len(v['layout'].get('ports',[])),' / '.join(n+' × '+str(c) for n,c in Counter(a['mesh'] for a in v['members']).items())] for k,v in modules.items()])
write('assets.json',assets)
write('modules.json',modules)
write('bindings.json',bindings)
write('W1.json',dict(unit='m',axes='X north, Y east, Z up',frames=frames,instanced_groups=obs['groups']))
table('assets.csv',['メッシュ','参照','奥行m','幅m','高さm','正面の意味','基準','補正Roll度','補正X','補正Y','補正Z'],asset_rows)
table('materials.csv',['マテリアル','参照先・用途'],materials)
table('ports.csv',['親','名前','種類','X m','Y m','Z m','向きの角度','根拠','幅m','高さm'],port_rows)
table('placements.csv',['ラベル','親','メッシュ','扱い','X m','Y m','Z m','向きの角度','元メッシュ倍率X','元メッシュ倍率Y','元メッシュ倍率Z'],poses)
print('登録数',len(assets),len(modules),len(materials),len(port_rows),'最大位置誤差m',maxerr,Counter(p[3] for p in poses))
