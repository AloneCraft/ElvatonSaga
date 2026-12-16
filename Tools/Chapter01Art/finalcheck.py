import os,unreal as u
from pathlib import Path
# 専用のバックグラウンド起動以外で利用中のエディターを閉じない。
here=Path(__file__).resolve().parent
if not __debug__ or here.parent.name!='Scratch' or here.parent.parent.name!='Work' or here!=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve() or '-unattended' not in u.SystemLibrary.get_command_line().lower():
 raise RuntimeError('専用の検証コピーで -unattended を指定してください')
def run(integrated=False):
 source=collections.Counter();destcount=collections.Counter()
 wrong=[];coords=[];target=[]
 for o in actors:
  if selected(o):
   for c in o.get_components_by_class(u.InstancedStaticMeshComponent):
    kind=int(c.get_name().split('_')[1]);n=c.get_instance_count()
    if c.is_visible() or (c.get_collision_enabled()!=u.CollisionEnabled.NO_COLLISION)!=(kind in [0,2,3]):wrong.append(c.get_name())
    source[kind]+=n
    for i in range(n):
     t=c.get_instance_transform(i,True)
     coords.append((kind,round(t.translation.x),round(t.translation.y)))
  if o.get_actor_label().startswith('MorningPCG_'):
   for c in o.get_components_by_class(u.InstancedStaticMeshComponent):
    name=c.static_mesh.get_name()[3:];kind=next(i for i,row in enumerate(sets) if any(k.split('/')[-1]==name for k in row))
    n=c.get_instance_count();destcount[kind]+=n
    if not c.is_visible() or c.get_collision_enabled()!=u.CollisionEnabled.NO_COLLISION:wrong.append(c.get_name())
    for i in range(n):
     t=c.get_instance_transform(i,True)
     target.append((kind,round(t.translation.x),round(t.translation.y)))
 log('veg verify',source,destcount,'wrong',len(wrong),'matching',sorted(coords)==sorted(target))
 assert not wrong and sorted(coords)==sorted(target)
 rows=json.load(open(p+'/layout.json',encoding='utf8'))
 items={r[0]:r for r in rows}
 visible=[o for o in actors if o.get_actor_label() in items]
 log('actors',len(visible),len(actors),len(set(o.get_actor_label() for o in visible)))
 assert len(visible)==len(items)==len(set(o.get_actor_label() for o in visible))
 for o in visible:
  assert not o.get_actor_enable_collision()
  label=o.get_actor_label()
  delta=o.get_actor_location()-V(*items[label][2])
  if integrated and (label=='Morning_Ferry' or label.startswith(('MQ_WoodenPost_','MQ_WoodenPlank_01_','Morning_Rope','MQ_HovsBeachRock_','MQ_IcelandicBoulder_','MQ_FallenFirTree_','MQ_MossyLog_'))):
   # 高さだけを地形に合わせる装飾。平面位置は固定。
   assert math.hypot(delta.x,delta.y)<.5,label
  else:assert delta.length()<.5,label
 log('ramp', [round(ground(-1048.411,-2893.038+11.5-i)-19.41726,3) for i in range(22)])
 views['Cargo']=((-1058,-2890,25),(-1046,-2899,23))
 views['Stair']=((-1031.4,-2879,21.1),(-1031.4,-2893,24))
 gables=[o for o in actors if o.get_actor_label().startswith('MorningGable_')]
 log('gables',len(gables))
 assert len(gables)==13 and all(not o.get_actor_enable_collision() for o in gables)
 log('town materials',collections.Counter(c.get_material(0).get_name() for o in actors if o.get_actor_label().startswith(('EVS_Street_TWN-000801','EVS_Bridge_TWN-000801','EVS_Plaza_TWN-000801','EVS_Building_')) for c in o.get_components_by_class(u.DynamicMeshComponent) if c.get_material(0)))
 views['Village']=((-1051,-2844,27),(-1045,-2812,22))
 views['Bridge']=((-1021,-2781,29),(-1003,-2793,21))
 clumps=[o for o in actors if o.get_actor_label()=='Morning_Banks01']
 assert len(clumps)==1
 assert sum(c.get_instance_count() for c in clumps[0].get_components_by_class(u.InstancedStaticMeshComponent))==1301
 log('banks verified',len(clumps))
 if integrated:
  heights=[round(ground(-1031.411,-2893.038+11.5-i)-19.41726,3) for i in range(8)]
  log('stairs',heights)
  assert all(abs(v-.3*(i+1))<.01 for i,v in enumerate(heights)),heights
  return
 views['Cargo']=((-1064,-2890,25),(-1046,-2899,23))
 views['FerryPath']=((-1004,-2846,23),(-989,-2839,20))
 finish('After')
import os,unreal as u
def verify():
 exec((here/'common.py').read_text(encoding='utf-8-sig'),globals())
 run(True)

if __name__!='evs_verify_library':
 try:
  exec((here/'common.py').read_text(encoding='utf-8-sig'),globals())
  run()
 except Exception:
  import traceback
  u.log_error(traceback.format_exc())
  u.SystemLibrary.execute_console_command(u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world(),'QUIT_EDITOR')
