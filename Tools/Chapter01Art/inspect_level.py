"""UEの保存状態を読み取る。レベル、メッシュ、ゲームの正本は変更しない。"""
import unreal as u,os,json,traceback
from pathlib import Path
p=Path(__file__).resolve().parent
if p.parent.name!='Scratch' or p!=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve() or '-unattended' not in u.SystemLibrary.get_command_line().lower():raise RuntimeError('検証用プロジェクトだけで実行してください')
world=u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world()
def xyz(v):return [round(t/100,6) for t in v.to_tuple()]
def ref(o):return o.get_path_name().split('.')[0] if o else None
def xf(t):
 r=t.rotation.rotator()
 return [xyz(t.translation),[round(k,6) for k in [r.roll,r.pitch,r.yaw]],[round(k,7) for k in t.scale3d.to_tuple()]]
try:
 assert 'L_EvsWorld_W1' in world.get_path_name()
 data=dict(meshes={},instances={},town={},groups={},materials=[])
 for path in u.EditorAssetLibrary.list_assets('/Game/Evs/Art',recursive=True):
  obj=u.load_asset(path)
  if isinstance(obj,u.MaterialInterface):data['materials'].append(ref(obj))
  if not isinstance(obj,u.StaticMesh):continue
  b=obj.get_bounding_box()
  data['meshes'][obj.get_name()]=dict(path=ref(obj),bounds_m=[xyz(b.min),xyz(b.max)],slots=[str(s.get_editor_property('material_slot_name')) for s in obj.static_materials],sockets=None)
 for o in u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors():
  key=o.get_actor_label()
  if key.startswith(('EVS_Bridge_TWN-000801','EVS_Street_TWN-000801','EVS_Plaza_TWN-000801','EVS_Building_')):
   r,h=o.get_actor_bounds(False)
   if -111000<r.x<-94000 and -290000<r.y<-274000:
    data['town'][key]=dict(actor=xf(o.get_actor_transform()),center_m=xyz(r),extent_m=xyz(h))
  if not str(o.get_folder_path()).startswith('EVS/美術/第01章'):continue
  for mc in o.get_components_by_class(u.StaticMeshComponent):
   if mc.static_mesh and mc.static_mesh.get_name() in data['meshes']:
    data['meshes'][mc.static_mesh.get_name()]['sockets']=[str(n) for n in mc.get_all_socket_names()]
  if isinstance(o,u.StaticMeshActor):
   c=o.static_mesh_component
   data['instances'][key]=dict(mesh=c.static_mesh.get_name(),transform=xf(o.get_actor_transform()),materials=[ref(m) for m in c.get_materials()],collision=o.get_actor_enable_collision())
  else:
   data['groups'][key]=[[c.static_mesh.get_name(),c.get_instance_count()] for c in o.get_components_by_class(u.InstancedStaticMeshComponent)]
 (p/'observed.json').write_text(json.dumps(data,ensure_ascii=False),encoding='utf8')
except:u.log_error(traceback.format_exc())
finally:u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
