import os,unreal as u
from pathlib import Path
# 専用のバックグラウンド起動以外で利用中のエディターを閉じない。
here=Path(__file__).resolve().parent
if not __debug__ or here.parent.name!='Scratch' or here.parent.parent.name!='Work' or here!=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve() or '-unattended' not in u.SystemLibrary.get_command_line().lower():
 raise RuntimeError('専用の検証コピーで -unattended を指定してください')
def run():
 for o in actors:
  if u.SystemLibrary.is_valid(o) and o.get_actor_label().startswith('MorningPCG_') and str(o.get_folder_path()).startswith('EVS/美術/第01章'):assert a.destroy_actor(o)
 meshes={}
 for group in sets:
  for k in group:
   path,_,name=k.rpartition('/')
   m=u.load_asset(D+(path+'/' if path else '')+'SM_'+name)
   assert m,k
   meshes[k]=m
 count=collections.Counter()
 nt=0;nc=0
 for o in actors:
  if not u.SystemLibrary.is_valid(o) or not selected(o):continue
  groups=collections.defaultdict(list)
  for c in o.get_components_by_class(u.InstancedStaticMeshComponent):
   if not c.get_name().startswith('Veg_'):continue
   kind=int(c.get_name().split('_')[1])
   for j in range(c.get_instance_count()):
    t=c.get_instance_transform(j,True)
    a1=t.translation
    s=t.scale3d.z/(8 if kind==0 else 1.5 if kind in [2,3] else 1.2)
    k=sets[kind][(int(a1.x*7)^int(a1.y*13))%len(sets[kind])]
    scale=[.524 if k.endswith('04') else .647,1.08,.94,.85,1.48][kind]*s
    t.translation=V(a1.x,a1.y,a1.z-[403,2,13,9,1][kind]*s)
    t.scale3d=V(scale,scale,scale)
    groups[k].append(t);count[k]+=1
   c.modify();c.set_visibility(False)
  if not groups:continue
  x,y=map(int,o.get_actor_label().split('_')[-2:])
  obj=a.spawn_actor_from_class(u.Actor,v((x+.5)*256,(y+.5)*256,0))
  obj.set_actor_label('MorningPCG_'+str(x)+'_'+str(y));obj.set_folder_path('EVS/美術/第01章/植生')
  obj.set_actor_enable_collision(False)
  nt+=1
  for k,ts in groups.items():
   ins=attach(obj)
   ins.set_static_mesh(meshes[k]);ins.set_collision_profile_name('NoCollision')
   ins.add_instances(ts,False,True,False)
   assert ins.get_instance_count()==len(ts)
   nc+=1
  obj.modify()
 log('vegetation totals',nt,nc,count)
 assert nt>0
def apply(save_level=True):
 assert u.load_asset(dest+'MorningCastleCargo')
 land=u.load_asset(dest+'M_Chapter_Banks')
 assert land
 rows=json.load(open(p+'/layout.json',encoding='utf8'))
 names={r[0] for r in rows}
 log('rows',len(rows),len(names))
 assert len(names)==len(rows)
 assert (castle.get_actor_location()-V(-103141.1,-289303.8,1941.726181)).length()<1
 nc=0
 for o in actors:
  label=o.get_actor_label()
  if label in names:
   assert str(o.get_folder_path()).startswith('EVS/美術/第01章')
   assert a.destroy_actor(o)
  elif o==castle or label.startswith(('EVS_Barrier_BAR-00164','EVS_Barrier_BAR-001650','EVS_LandslideBoulders_SLD-001643')):
   for c in o.get_components_by_class(u.PrimitiveComponent if o==castle else u.InstancedStaticMeshComponent):
    c.modify();c.set_visibility(False)
  elif isinstance(o,u.LandscapeProxy):
   for c in o.get_components_by_class(u.LandscapeComponent):
    r,h,_=u.SystemLibrary.get_component_bounds(c)
    if r.x+h.x<-150000 or r.x-h.x>-34000 or r.y+h.y<-363000 or r.y-h.y>-233000:continue
    prev=c.get_editor_property('override_material')
    assert not prev or prev==land,prev
    c.modify();c.set_editor_property('override_material',land);nc+=1
 log('landscape',nc)
 assert nc
 run()
 for name,folder,loc,r,s,path,materials in rows:
  m=u.load_asset(path)
  assert m,path
  o=a.spawn_actor_from_class(u.StaticMeshActor,V(*loc),u.Rotator(*r))
  o.set_actor_label(name);o.set_folder_path(folder)
  c=o.static_mesh_component;c.set_static_mesh(m);c.set_collision_profile_name('NoCollision');o.set_actor_enable_collision(False)
  o.set_actor_scale3d(V(*s))
  for j,mat in enumerate(materials):
   if mat:
    material=u.load_asset(mat)
    assert material,mat
    c.set_material(j,material)
  if name=='Morning_Castle':log('castle',o.get_actor_bounds(False),o.get_actor_rotation(),[str(k.get_editor_property('material_slot_name')) for k in m.static_materials])
 exec(open(p+'/townlib.py',encoding='utf-8-sig').read(),globals())
 globals()['actors']=a.get_all_level_actors()
 town()
 banks()
 if not save_level:return
 if not u.get_editor_subsystem(u.LevelEditorSubsystem).save_current_level():raise RuntimeError('地図の保存失敗')
 log('saved')
def restore_art():
 exec((here/'common.py').read_text(encoding='utf-8-sig'),globals())
 labels={row[0] for row in json.loads((here/'layout.json').read_text(encoding='utf8'))}
 for obj in actors:
  label=obj.get_actor_label()
  if label in labels or label.startswith(('MorningPCG_', 'MorningGable_', 'Morning_Banks')) or str(obj.get_folder_path()).startswith('EVS/美術/第01章'):
   raise RuntimeError('美術を配置済みのため復元を中止 '+label)
 apply(False)

if __name__!='evs_reapply_library':
 try:
  exec((here/'common.py').read_text(encoding='utf-8-sig'),globals())
  apply()
 except Exception:
  import traceback
  u.log_error(traceback.format_exc())
 finally:u.SystemLibrary.execute_console_command(u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world(),'QUIT_EDITOR')
