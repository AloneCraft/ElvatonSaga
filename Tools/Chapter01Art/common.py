import unreal as u,os
p=os.path.dirname(__file__)
a=u.get_editor_subsystem(u.EditorActorSubsystem)
world=u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world()
import traceback,math
V=u.Vector
def v(x,y,z):return V(x*100,y*100,z*100)
def log(*args):
 with open(p+'/results.txt','a',encoding='utf8') as f:print(*args,file=f)
# 検証用に複製したプロジェクトでのみ実行する。
import hashlib
from pathlib import Path
root=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
assert root==Path(p).resolve() and root.parent.name=='Scratch' and root.parent.parent.name=='Work'
for file,digest in [('sketch.json','9B35106B1F7B9A63AAAF515D6667776B137E0EAE935FF4C073D8907C1DF1CE62'),('towns/TWN-000801.json','3113941A440D51A1A64FC26C2D27411CB17F6973482CC6034BE3A61C0FBA5FD0')]:
 assert hashlib.sha256((root/'WorldData'/'W1'/file).read_bytes()).hexdigest().upper() in ([digest,'4D98E0C86E4E7F6554565BEBA36FF2E5A8ED2395071E2CCB9B7449D87E8474BC'] if file=='sketch.json' else [digest]),'下絵または町が変わっています。配置を再確認してください。'
assert 'L_EvsWorld_W1' in world.get_path_name()
actors=a.get_all_level_actors()
castle=next(o for o in actors if 'BLD-001651' in o.get_actor_label())
def ground(x,y):
 hit=u.SystemLibrary.line_trace_single(world,v(x,y,65),v(x,y,-5),u.TraceTypeQuery.ECC_VISIBILITY,True,[],u.DrawDebugTrace.NONE,True)
 if hit:
  return hit.to_tuple()[4].z/100
 return 0
dest='/Game/Evs/Art/Morning/'
out=os.path.abspath(p+'/../../Screens/Chapter01Recheck')
os.makedirs(out,exist_ok=True)
views=dict(Castle=((-1019,-2855,31),(-1031.4,-2889,25)),Ferry=((-994,-2832,24),(-988.6,-2839.4,20)),Cart=((-1035.6,-2830.2,22),(-1039.3,-2833.4,20.45)),Wheel=((-736,-3157,20),(-733.05,-3159.4,18)),River=((-927,-2943,36),(-908,-3008,18)),Slide=((-802,-3091,42),(-760,-3137,23)))
def shot(stage):
 cam=a.spawn_actor_from_class(u.SceneCapture2D,V(),transient=True)
 try:
  c=cam.capture_component2d
  rt=u.RenderingLibrary.create_render_target2d(world,1200,720,u.TextureRenderTargetFormat.RTF_RGBA8)
  for k,val in dict(texture_target=rt,capture_every_frame=False,capture_on_movement=False,capture_source=u.SceneCaptureSource.SCS_FINAL_COLOR_LDR,fov_angle=64.).items():c.set_editor_property(k,val)
  for key,(eye,target) in views.items():
   cam.set_actor_location_and_rotation(v(*eye),u.MathLibrary.find_look_at_rotation(v(*eye),v(*target)),False,False)
   c.capture_scene()
   u.RenderingLibrary.export_render_target(world,rt,out,key+stage+'.png')
 finally:a.destroy_actor(cam)
import collections,random,json
def tile(o):return 'VegetationTile' in o.get_actor_label()
def inside(t):
 x,y=t.translation.x/100,t.translation.y/100
 return -1340<x<-490 and -3500<y<-2480

D='/Game/Evs/Art/Quixel/'
sets=[['Plants/EuropeanHornbeam_Forest_04','Plants/EuropeanHornbeam_Forest_06'],['Plants/Elderberry_02','Plants/Elderberry_05'],['HovsBeachRock'],['MossyLog'],['Plants/KikuyuGrass_01']]
def selected(o):
 if not tile(o):return False
 x,y=map(int,o.get_actor_label().split('_')[-2:])
 return -6<=x<=-2 and -14<=y<=-10
def sunshine():
 for o in actors:
  if isinstance(o,u.DirectionalLight):o.set_actor_rotation(u.Rotator(pitch=-38,yaw=-123),False)
def attach(o):
 ss=u.get_engine_subsystem(u.SubobjectDataSubsystem)
 root=ss.k2_gather_subobject_data_for_instance(o)[0]
 par=u.AddNewSubobjectParams(parent_handle=root,new_class=u.HierarchicalInstancedStaticMeshComponent)
 handle,err=ss.add_new_subobject(par)
 if str(err):log('add component',str(err))
 return u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
views.update(Approach=((-1035,-2867,21.5),(-1031,-2890,23)),Bank=((-928,-2990,21),(-913,-3004,18)),Path=((-1014,-2836,22),(-989,-2839,20)))
def finish(stage):
 sunshine()
 steps=[]
 def tick(dt):
  steps.append(dt)
  if len(steps) not in [50,185]:return
  try:
   shot('Warm' if len(steps)==50 else stage)
   if len(steps)==185:log(stage,'frame ms editor',sum(steps[-100:])*10,'stairs',[round(ground(-1031.411,-2893.038+11.5-i)-19.41726,3) for i in range(8)])
  except:log(traceback.format_exc())
  if len(steps)==185:
   u.unregister_slate_post_tick_callback(h)
   u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
 h=u.register_slate_post_tick_callback(tick)
